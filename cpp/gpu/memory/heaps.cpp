// Heaps of 128 MiB the layer places its buffers of up to 32 MiB in, by kind
// (card, upload, read-back, shared), so a small buffer does not cost a
// committed resource of its own. A buffer is a piece cut on 64 KiB from the
// fullest heap with room; the piece goes back when the host lets the buffer
// go (a private-data object of the buffer's, `Piece`). An empty heap is let
// go once another empty one of its kind is kept.
//
// `VICIOUS_HEAP_AHEAD=report` counts the makes of heaps by kind and thread;
// `=1` also makes the next heap ahead on a worker when a kind's free room
// falls under its line (its use over a second, 48 MB to two heaps) with
// fewer empty heaps than its spares, one making of a kind at a time.

#include <cctype>
#include <condition_variable>
#include <map>
#include <thread>

#include "gpu/memory/shared.h"

#include "core/steps.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::heaps";
constexpr uint64_t HEAP = 128ull << 20;
constexpr uint64_t MOST = 32ull << 20;
constexpr uint64_t STEP = 64ull << 10;

// The heap kinds: HeapKind's four, and two of the card's memory only
// heaps_buffer and vicious_gpu_heaps_tiles route to (step 8.7s): ray
// tracing's structure slabs and tiles in heaps of 4 MiB, streamed geometry's
// tiles in heaps of their own, so that neither pins the heaps of the buffers
// a frame makes and lets go.
constexpr size_t KINDS = 6;
constexpr size_t CARD_RT = size_t(HeapKind::CardRt), CARD_GEOMETRY = size_t(HeapKind::CardGeometry);
constexpr uint64_t RT_HEAP = 4ull << 20;
constexpr uint64_t SMALL_CARD_HEAP = 32ull << 20;
constexpr uint64_t SMALL_CARD = 10ull << 30;

bool on_card(size_t kind) { return kind == size_t(HeapKind::Card) || kind == CARD_RT || kind == CARD_GEOMETRY; }
Place place_of_kind(size_t kind) { return on_card(kind) ? Place::Card : Place::Pc; }

// The card's heaps of placed buffers: 32 MiB where Windows gives this program
// under 10 GiB of the card (step 8.7s, VICIOUS_SMALL_CARD_HEAPS), else 128
// MiB. A heap goes back only when every piece of it is free, and a frame's
// buffers come and go a few megabytes at a time: a smaller heap empties
// sooner (its largest buffer, MOST, still fits). Decided once Windows' figure
// is known; a heap keeps the size it was made with.
uint64_t card_heap_bytes() {
    static std::atomic<uint64_t> known{0};
    const uint64_t k = known.load(std::memory_order_relaxed);
    if (k != 0) return k;
    if (!vicious::core::step_on("8.7s", "VICIOUS_SMALL_CARD_HEAPS", "card heaps of 32 MiB under 10 GiB of the card")) {
        known.store(HEAP, std::memory_order_relaxed);
        return HEAP;
    }
    const std::optional<Figures> f = figures();
    if (!f || f->budget == 0) return HEAP;  // not known yet: asked again
    const uint64_t size = f->budget < SMALL_CARD ? SMALL_CARD_HEAP : HEAP;
    if (known.exchange(size, std::memory_order_relaxed) == 0)
        logf(Level::Info, TARGET,
             "card heaps of placed buffers (VICIOUS_SMALL_CARD_HEAPS): {} MiB each (Windows gives this program {} MiB "
             "of the card); ray tracing's structures in heaps of {} MiB, streamed geometry in heaps of {} MiB "
             "(VICIOUS_RT_GEOMETRY_HEAPS)",
             size >> 20, f->budget >> 20, RT_HEAP >> 20, (size == SMALL_CARD_HEAP ? 16 : 32));
    return size;
}

uint64_t heap_bytes(size_t kind) {
    if (kind == size_t(HeapKind::Card)) return card_heap_bytes();
    if (kind == CARD_RT) return RT_HEAP;
    if (kind == CARD_GEOMETRY) return (card_heap_bytes() == SMALL_CARD_HEAP ? 16ull : 32ull) << 20;
    return HEAP;
}

bool own_heaps_on() {
    static const bool on = vicious::core::step_on("8.7s", "VICIOUS_RT_GEOMETRY_HEAPS",
                                                  "ray tracing and streamed geometry in heaps of their own");
    return on;
}

struct Heap {
    ID3D12Heap* heap = nullptr;
    std::map<uint64_t, uint64_t> free;  // at -> length
    uint64_t free_bytes = 0;
    // Asked of the host's residency at high (it holds ray-tracing structures).
    bool high = false;
    uint64_t size = HEAP;  // its bytes (heap_bytes of its kind when made)
    bool empty() const { return free_bytes == size; }
};

struct HeapPool {
    std::vector<std::optional<Heap>> heaps;
    bool refused = false;
    // VICIOUS_HEAP_RETRY: no heap made before this (ms since the start)
    // after the host had no memory for one; buffers of the kind are
    // committed meanwhile.
    uint64_t cool_until = 0;
};

std::mutex g_pools_lock;
HeapPool g_pools[KINDS];
std::atomic<uint64_t> g_count[4];  // placed, given back, untagged, released

// ---- ahead (`VICIOUS_HEAP_AHEAD`) ----

constexpr uint64_t AHEAD_LOW = 48ull << 20;
constexpr uint64_t LEAD_MS = 1'000;
constexpr uint64_t GREW_TWICE_MS = 60'000;
constexpr uint64_t WARM_MS = 150'000;
constexpr size_t A_FRAME = 0, A_TITLE = 2, A_LAYER = 4, A_AHEAD = 6, A_REFUSED = 8, A_WANTED = 9, A_FOUGHT = 10,
                 A_HELD = 11, A_JOINED = 12, A_JOIN_GAVE_UP = 14, A_N = 15;
constexpr uint64_t FIGHT_S = 10, HOLD_S = 30;

uint64_t ms_now() { return ms_since_start(); }
uint8_t ahead_mode();

// VICIOUS_HEAP_RETRY (on unless `0`): a heap the host has no memory for
// (E_OUTOFMEMORY) stops the kind's heaps for 1 s, not for the run: a card
// short of memory for a moment refused one heap of 128 MB, and every buffer
// of the kind was committed from then on. Any other refusal still ends the
// kind's heaps. Off: any refusal ends them.
constexpr uint64_t HEAP_RETRY_MS = 1'000;
std::atomic<uint64_t> g_heap_retries{0};

bool heap_retry_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_HEAP_RETRY") != "0";
        logf(Level::Info, TARGET,
             "heaps of placed buffers: a heap the card has no memory for is tried again after {} ms, not given up "
             "for the run (VICIOUS_HEAP_RETRY) on={}",
             HEAP_RETRY_MS, v);
        return v;
    }();
    return on;
}

// Whether the kind's heaps are stopped (refused, or cooling after no memory).
// Under g_pools_lock.
bool stopped(const HeapPool& pool) { return pool.refused || (pool.cool_until != 0 && ms_now() < pool.cool_until); }

// VICIOUS_CARD_HEAP_TRIM (on unless `0`): while the card's memory in use is
// within one heap of Windows' figure for this program, or over it, no empty
// card heap is kept as a spare and none is made ahead; the ahead worker
// releases the spares already kept (every 100 ms, `ahead_worker`). Over that
// figure Windows moves memory of ours out to system memory, which the card
// then reads over the bus; a spare heap is 128 MB of it doing nothing.
bool trim_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_CARD_HEAP_TRIM") != "0";
        logf(Level::Info, TARGET,
             "card heaps of placed buffers near or over Windows' figure (VICIOUS_CARD_HEAP_TRIM): no empty heap kept "
             "or made ahead, spares released by the ahead worker on={}",
             v);
        return v;
    }();
    return on;
}
// Set by the ahead worker from the card's figures: in use + one heap > Windows' figure.
std::atomic<bool> g_card_over{false};
// Empty card heaps released by the trim, card heaps not made ahead for it,
// the worker's looks that found the card near or over: since the last 5 s
// line [0] and the whole run [1].
constexpr size_t T_RELEASED = 0, T_REFUSED = 1, T_LOOKS = 2;
std::atomic<uint64_t> g_trim[2][3];
void trim_add(size_t i) {
    g_trim[0][i].fetch_add(1, std::memory_order_relaxed);
    g_trim[1][i].fetch_add(1, std::memory_order_relaxed);
}
bool card_trimmed(size_t kind) {
    return kind == size_t(HeapKind::Card) && trim_on() && g_card_over.load(std::memory_order_relaxed);
}
void ahead_start();
void ahead_line(bool exit);

uint64_t upload_bound() {
    static const uint64_t b = [] {
        uint64_t mb = 1024;
        std::string v = env("VICIOUS_HEAP_AHEAD_UPLOAD_MB");
        try {
            if (!v.empty()) mb = std::stoull(v);
        } catch (...) {
        }
        return std::clamp<uint64_t>(mb, 256, 8192) << 20;
    }();
    return b;
}

size_t upload_stock() {
    static const size_t n = [] {
        size_t s = 4;
        std::string v = env("VICIOUS_HEAP_AHEAD_UPLOAD_HEAPS");
        try {
            if (!v.empty()) s = std::stoull(v);
        } catch (...) {
        }
        return std::min<size_t>(s, 64);
    }();
    return n;
}

std::atomic<uint64_t> g_held[KINDS], g_held_max[KINDS], g_held_max_play[KINDS], g_idle_max[KINDS];
std::atomic<uint64_t> g_play[2][KINDS][3];
std::atomic<uint64_t> g_cut[KINDS], g_rate[KINDS], g_rate_peak[KINDS];
std::mutex g_grew_lock;
uint64_t g_grew[KINDS][2];
std::mutex g_making_lock;
bool g_making[KINDS];
std::condition_variable g_made_cv;
std::mutex g_last_ahead_lock;
struct LastAhead {
    size_t heap;
    uint64_t at, hold_until;
} g_last_ahead[KINDS];
std::atomic<uint64_t> g_ahead_counts[2][KINDS][A_N];
std::atomic<uint64_t> g_ahead_longest[2];
thread_local bool t_ahead_worker = false;
std::atomic<bool> g_want[KINDS];
std::mutex g_wake_lock;
bool g_woken = false;
std::condition_variable g_wake;
std::atomic<uint64_t> g_prestock{0}, g_prestock_ns{0};

uint64_t held_bytes(const HeapPool& pool) {
    uint64_t n = 0;
    for (auto& h : pool.heaps)
        if (h) n += h->size;
    return n;
}
bool warm() { return ms_now() > WARM_MS; }

void note_held(const HeapPool& pool, size_t k) {
    if (ahead_mode() == 0) return;
    uint64_t n = 0;
    for (auto& h : pool.heaps) n += h.has_value();
    g_held[k].store(n, std::memory_order_relaxed);
    uint64_t was = g_held_max[k].load(std::memory_order_relaxed);
    while (n > was && !g_held_max[k].compare_exchange_weak(was, n, std::memory_order_relaxed)) {
    }
    if (warm()) {
        was = g_held_max_play[k].load(std::memory_order_relaxed);
        while (n > was && !g_held_max_play[k].compare_exchange_weak(was, n, std::memory_order_relaxed)) {
        }
    }
}

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (v > was && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}

void make_span(size_t k, uint64_t from) {
    uint64_t now = frame_now();
    uint64_t frames = (now > from ? now - from : 0) + 1;
    for (auto& w : g_play) {
        if (warm()) w[k][0].fetch_add(1, std::memory_order_relaxed);
        w[k][1].fetch_add(frames, std::memory_order_relaxed);
        if (frames >= 2) w[k][2].fetch_add(1, std::memory_order_relaxed);
    }
}

uint64_t line_of(size_t k) {
    return std::clamp<uint64_t>(g_rate[k].load(std::memory_order_relaxed) * LEAD_MS / 1000, AHEAD_LOW, 2 * HEAP);
}

size_t spares(size_t k) {
    uint64_t a, b;
    {
        std::lock_guard hold(g_grew_lock);
        a = g_grew[k][0];
        b = g_grew[k][1];
    }
    uint64_t now = ms_now(), low = std::min(a, b);
    bool twice = a != 0 && b != 0 && (now > low ? now - low : 0) < GREW_TWICE_MS;
    return twice || g_rate[k].load(std::memory_order_relaxed) * LEAD_MS / 1000 > HEAP ? 2 : 1;
}

void note_grown(size_t k) {
    std::lock_guard hold(g_grew_lock);
    g_grew[k][0] = g_grew[k][1];
    g_grew[k][1] = std::max<uint64_t>(ms_now(), 1);
}

bool short_of_room(const HeapPool& pool, size_t k) {
    uint64_t free = 0;
    size_t empty = 0;
    for (auto& h : pool.heaps)
        if (h) {
            free += h->free_bytes;
            empty += h->empty();
        }
    return free < line_of(k) && empty < spares(k);
}

void ahead_add(size_t k, size_t at, uint64_t n) {
    for (auto& w : g_ahead_counts) w[k][at].fetch_add(n, std::memory_order_relaxed);
}

// One making of a kind at a time while it lives (`kind` 4: none held).
struct Making {
    size_t kind = 4;
    Making() = default;
    explicit Making(size_t k) : kind(k) {}
    Making(Making&& o) noexcept : kind(o.kind) { o.kind = 4; }
    Making& operator=(Making&& o) noexcept {
        std::swap(kind, o.kind);
        return *this;
    }
    ~Making() {
        if (kind < 4) {
            {
                std::lock_guard hold(g_making_lock);
                g_making[kind] = false;
            }
            g_made_cv.notify_all();
        }
    }
};

// The turn to make a heap of `k`: held, given up after a second (made
// anyway, `kind` 4), or none when another made one meanwhile.
std::optional<Making> making_turn(size_t k) {
    std::unique_lock m(g_making_lock);
    if (!g_making[k]) {
        g_making[k] = true;
        return Making(k);
    }
    auto began = std::chrono::steady_clock::now();
    while (g_making[k] && std::chrono::steady_clock::now() - began < std::chrono::seconds(1))
        g_made_cv.wait_for(m, std::chrono::milliseconds(50));
    uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - began).count());
    if (!t_ahead_worker) {
        ahead_add(k, A_JOINED, 1);
        ahead_add(k, A_JOINED + 1, ns);
    }
    if (g_making[k]) {
        ahead_add(k, A_JOIN_GAVE_UP, 1);
        return Making();
    }
    return std::nullopt;
}

void ahead_made_on_demand(size_t k, uint64_t ns) {
    if (t_ahead_worker) return;
    size_t at;
    if (vicious_gpu_frame_thread())
        at = A_FRAME;
    else {
        PWSTR desc = nullptr;
        bool named = SUCCEEDED(GetThreadDescription(GetCurrentThread(), &desc)) && desc && desc[0];
        if (desc) LocalFree(desc);
        at = named ? A_LAYER : A_TITLE;
    }
    ahead_add(k, at, 1);
    ahead_add(k, at + 1, ns);
    for (auto& l : g_ahead_longest) fetch_max(l, ns);
}

void ahead_want(size_t k) {
    if (g_want[k].exchange(true, std::memory_order_relaxed)) return;
    ahead_add(k, A_WANTED, 1);
    ahead_start();
    {
        std::lock_guard hold(g_wake_lock);
        g_woken = true;
    }
    g_wake.notify_one();
}

// VICIOUS_HEAP_NOT_ZEROED (default on; 0 off): heaps of placed buffers made
// with D3D12_HEAP_FLAG_CREATE_NOT_ZEROED, so their making does not clear
// 128 MiB each (the making's time is VICIOUS_HOST_STALL's pieces' heap).
// A placed buffer never started zeroed (the heap's memory is handed out
// again), so no taker reads bytes it did not write; only the first pieces of
// a fresh heap held zeros before.
std::atomic<bool> g_not_zeroed_refused{false};
bool not_zeroed() {
    static const bool on = [] {
        bool yes = env("VICIOUS_HEAP_NOT_ZEROED") != "0";
        logf(Level::Info, TARGET,
             "heaps of placed buffers: {} (VICIOUS_HEAP_NOT_ZEROED{})",
             yes ? "made without zeroing" : "zeroed at their making", yes ? "=0 zeroes them" : "=0");
        return yes;
    }();
    return on && !g_not_zeroed_refused.load(std::memory_order_relaxed);
}

D3D12_HEAP_DESC heap_desc(size_t kind) {
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = heap_bytes(kind);
    switch (HeapKind(kind)) {
    case HeapKind::Card:
    case HeapKind::CardRt:
    case HeapKind::CardGeometry:
        desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
        break;
    case HeapKind::Upload:
        desc.Properties.Type = D3D12_HEAP_TYPE_UPLOAD;
        break;
    case HeapKind::ReadBack:
        desc.Properties.Type = D3D12_HEAP_TYPE_READBACK;
        break;
    case HeapKind::Shared:
        desc.Properties.Type = D3D12_HEAP_TYPE_CUSTOM;
        desc.Properties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK;
        desc.Properties.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
        break;
    }
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    if (not_zeroed()) desc.Flags |= D3D12_HEAP_FLAG_CREATE_NOT_ZEROED;
    return desc;
}

// A heap of desc: made without zeroing where heap_desc asked for it (the
// pieces' takers write every byte they read later, the top of heaps.cpp);
// where the host refuses the flag, made zeroed and the flag left off from
// then on (said once).
HRESULT create_with(ID3D12Device* device, D3D12_HEAP_DESC& desc, ID3D12Heap** heap) {
    HRESULT hr = device->CreateHeap(&desc, IID_PPV_ARGS(heap));
    if (SUCCEEDED(hr) || !(desc.Flags & D3D12_HEAP_FLAG_CREATE_NOT_ZEROED)) return hr;
    g_not_zeroed_refused.store(true, std::memory_order_relaxed);
    logf(Level::Warn, TARGET,
         "heaps of placed buffers: the host refused a heap made without zeroing; heaps are zeroed from now on "
         "error={:#010x}",
         uint32_t(hr));
    desc.Flags &= ~D3D12_HEAP_FLAG_CREATE_NOT_ZEROED;
    *heap = nullptr;
    return device->CreateHeap(&desc, IID_PPV_ARGS(heap));
}

// ---- the PC's heaps for the RAM keeper (`memman`) ----

constexpr uint64_t QUIET_MS = 120'000;
std::atomic<uint64_t> g_pc_made{0}, g_remade{0};
std::atomic<uint64_t> g_made_at[KINDS], g_freed_at[KINDS];

uint64_t ram_ms() { return ms_since_start() + 1; }

void ram_made(size_t kind) {
    if (kind == size_t(HeapKind::Card)) return;
    uint64_t now = ram_ms();
    g_pc_made.fetch_add(1, std::memory_order_relaxed);
    g_made_at[kind].store(now, std::memory_order_relaxed);
    uint64_t freed = g_freed_at[kind].load(std::memory_order_relaxed);
    if (freed != 0 && now - freed < 60'000) g_remade.fetch_add(1, std::memory_order_relaxed);
}

std::vector<std::pair<size_t, size_t>> ram_extras() {
    std::vector<std::pair<size_t, size_t>> out;
    if (ahead_mode() != 0) return out;
    uint64_t now = ram_ms();
    for (size_t kind = 1; kind < 4; kind++) {
        uint64_t made = g_made_at[kind].load(std::memory_order_relaxed);
        if (made != 0 && now - made < QUIET_MS) continue;
        bool first = true;
        for (size_t i = 0; i < g_pools[kind].heaps.size(); i++) {
            auto& h = g_pools[kind].heaps[i];
            if (!h || !h->empty()) continue;
            if (first)
                first = false;
            else
                out.emplace_back(kind, i);
        }
    }
    return out;
}

// A new heap of `kind` (counted and named), or null.
ID3D12Heap* create_heap(ID3D12Device* device, size_t kind, const char* name_text) {
    D3D12_HEAP_DESC desc = heap_desc(kind);
    const uint64_t bytes = desc.SizeInBytes;
    ID3D12Heap* heap = nullptr;
    Stall timed(STALL_PIECES_HEAP, bytes);
    HRESULT hr = create_with(device, desc, &heap);
    timed.end();
    if (FAILED(hr) || !heap) return nullptr;
    static constexpr std::string_view WHAT = "heap of placed buffers", FILE = __FILE__;
    vicious_gpu_made_at(WHAT.data(), WHAT.size(), FILE.data(), FILE.size(), __LINE__, bytes);
    heap_of_pieces(place_of_kind(kind), bytes);
    if (!on_card(kind)) ram_made(kind);
    name(heap, name_text);
    return heap;
}

// Puts a heap made whole into its pool (under the lock).
void keep_whole(HeapPool& pool, size_t kind, ID3D12Heap* made) {
    Heap h;
    h.heap = made;
    h.size = made->GetDesc().SizeInBytes;
    h.free[0] = h.size;
    h.free_bytes = h.size;
    bool put = false;
    for (auto& slot : pool.heaps)
        if (!slot) {
            slot = std::move(h);
            put = true;
            break;
        }
    if (!put) pool.heaps.push_back(std::move(h));
    note_held(pool, kind);
}

struct Took {
    ID3D12Heap* heap;  // referenced
    size_t number;
    uint64_t at;
};

std::optional<Took> take(ID3D12Device* device, size_t kind, uint64_t len) {
    // (The heaps made ahead are of the first four kinds only.)
    const bool ahead2 = kind < 4 && ahead_mode() == 2;
    const bool ahead_any = kind < 4 && ahead_mode() != 0;
    for (;;) {
        if (ahead2) ahead_start();
        {
            std::unique_lock pools(g_pools_lock);
            HeapPool& pool = g_pools[kind];
            size_t best = SIZE_MAX;
            uint64_t best_free = UINT64_MAX, at = 0, n = 0;
            for (size_t i = 0; i < pool.heaps.size(); i++) {
                auto& h = pool.heaps[i];
                if (!h) continue;
                for (auto [a, l] : h->free)
                    if (l >= len) {
                        if (h->free_bytes < best_free) {
                            best = i;
                            best_free = h->free_bytes;
                            at = a;
                            n = l;
                        }
                        break;
                    }
            }
            if (best != SIZE_MAX) {
                Heap& h = *pool.heaps[best];
                h.free.erase(at);
                if (n > len) h.free[at + len] = n - len;
                h.free_bytes -= len;
                h.heap->AddRef();
                Took got{h.heap, best, at};
                bool low = false;
                if (ahead2) {
                    g_cut[kind].fetch_add(len, std::memory_order_relaxed);
                    low = short_of_room(pool, kind);
                }
                pools.unlock();
                if (low) ahead_want(kind);
                return got;
            }
            if (stopped(pool)) return std::nullopt;
        }
        std::optional<Making> making;
        if (ahead2) {
            making = making_turn(kind);
            if (!making) continue;  // another made one: take again
            g_cut[kind].fetch_add(len, std::memory_order_relaxed);
            note_grown(kind);
        }
        auto began = std::chrono::steady_clock::now();
        uint64_t frame = frame_now();
        D3D12_HEAP_DESC desc = heap_desc(kind);
        const uint64_t bytes = desc.SizeInBytes;
        ID3D12Heap* heap = nullptr;
        Stall timed(STALL_PIECES_HEAP, bytes);
        HRESULT hr = create_with(device, desc, &heap);
        timed.end();
        if (ahead_any) {
            ahead_made_on_demand(kind, uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                    std::chrono::steady_clock::now() - began)
                                                    .count()));
            make_span(kind, frame);
        }
        if (FAILED(hr) || !heap) {
            std::lock_guard pools(g_pools_lock);
            if (hr == E_OUTOFMEMORY && heap_retry_on()) {
                g_pools[kind].cool_until = ms_now() + HEAP_RETRY_MS;
                const uint64_t n = g_heap_retries.fetch_add(1, std::memory_order_relaxed) + 1;
                if (n <= 8 || n % 64 == 0)
                    logf(Level::Warn, TARGET,
                         "no heap for placed buffers (the card has no memory for one): buffers of this kind are "
                         "committed for {} ms, then a heap is tried again kind={} (time {} of the run)",
                         HEAP_RETRY_MS, kind, n);
                return std::nullopt;
            }
            if (!g_pools[kind].refused) {
                g_pools[kind].refused = true;
                logf(Level::Warn, TARGET,
                     "no heap for placed buffers: buffers of this kind are committed from now on kind={}", kind);
            }
            return std::nullopt;
        }
        static constexpr std::string_view WHAT = "heap of placed buffers", FILE = __FILE__;
        vicious_gpu_made_at(WHAT.data(), WHAT.size(), FILE.data(), FILE.size(), __LINE__, bytes);
        heap_of_pieces(place_of_kind(kind), bytes);
        if (!on_card(kind)) ram_made(kind);
        name(heap, kind == CARD_RT         ? "a heap of placed buffers (ray tracing)"
                   : kind == CARD_GEOMETRY ? "a heap of placed buffers (streamed geometry)"
                                           : "a heap of placed buffers");
        Heap h;
        h.heap = heap;
        h.size = bytes;
        if (bytes > len) h.free[len] = bytes - len;
        h.free_bytes = bytes - len;
        std::lock_guard pools(g_pools_lock);
        HeapPool& pool = g_pools[kind];
        size_t number = pool.heaps.size();
        for (size_t i = 0; i < pool.heaps.size(); i++)
            if (!pool.heaps[i]) {
                number = i;
                break;
            }
        if (number == pool.heaps.size())
            pool.heaps.push_back(std::move(h));
        else
            pool.heaps[number] = std::move(h);
        note_held(pool, kind);
        heap->AddRef();
        return Took{heap, number, 0};
    }
}

void put_back(size_t kind, size_t number, uint64_t at, uint64_t len) {
    ID3D12Heap* released = nullptr;
    uint64_t released_bytes = 0;
    {
        std::lock_guard pools(g_pools_lock);
        HeapPool& pool = g_pools[kind];
        if (number >= pool.heaps.size() || !pool.heaps[number]) return;
        Heap& h = *pool.heaps[number];
        h.free_bytes += len;
        auto after = h.free.lower_bound(at);
        if (after != h.free.begin()) {
            auto before = std::prev(after);
            if (before->first + before->second == at) {
                at = before->first;
                len += before->second;
                h.free.erase(before);
            }
        }
        auto next = h.free.find(at + len);
        if (next != h.free.end()) {
            len += next->second;
            h.free.erase(next);
        }
        h.free[at] = len;
        size_t keep = ahead_mode() == 2 && kind < 4 ? spares(kind) : 1;
        if (ahead_mode() == 2 && kind == size_t(HeapKind::Upload) && held_bytes(pool) <= upload_bound()) keep = SIZE_MAX;
        const bool trimmed = card_trimmed(kind);
        if (trimmed) keep = 0;
        if (h.empty()) {
            size_t others = 0;
            for (size_t i = 0; i < pool.heaps.size(); i++)
                if (i != number && pool.heaps[i] && pool.heaps[i]->empty()) others++;
            if (others >= keep) {
                released = h.heap;
                released_bytes = h.size;
                pool.heaps[number].reset();
                if (trimmed) trim_add(T_RELEASED);
            }
        }
    }
    if (released) {
        heap_of_pieces_gone(place_of_kind(kind), released_bytes);
        g_count[3].fetch_add(1, std::memory_order_relaxed);
        released->Release();
    }
}

void give(size_t kind, size_t number, uint64_t at, uint64_t len) {
    put_back(kind, number, at, len);
    g_count[1].fetch_add(1, std::memory_order_relaxed);
}

// {8f3a2c51-6d0b-4e7a-9c14-5b2e71d8a6f3}
constexpr GUID KEY = {0x8f3a2c51, 0x6d0b, 0x4e7a, {0x9c, 0x14, 0x5b, 0x2e, 0x71, 0xd8, 0xa6, 0xf3}};

// The private-data object that gives a buffer's piece back with it.
struct Piece final : IUnknown {
    std::atomic<uint32_t> refs{1};
    Pool pool;
    size_t kind, number;
    uint64_t at, len;
    Piece(Pool pool, size_t kind, size_t number, uint64_t at, uint64_t len)
        : pool(pool), kind(kind), number(number), at(at), len(len) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown)) {
            AddRef();
            *out = this;
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return refs.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG STDMETHODCALLTYPE Release() override {
        uint32_t left = refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (left == 0) {
            piece_back(pool, place_of_kind(kind), len);
            give(kind, number, at, len);
            delete this;
        }
        return left;
    }
};

struct Tiles {
    ID3D12Heap* heap;
    size_t number;
    uint64_t at, len;
    size_t kind;
    Pool pool;
};

// The heap `number` of `kind` (`heap`) holds ray-tracing structures: asked of
// the host's residency at high, once, so that a card short of memory pages
// textures and other buffers out before the structures every trace walks
// (`VICIOUS_RT_RESIDENCY=0`: left normal).
void structures_resident(ID3D12Device* device, size_t kind, size_t number, ID3D12Heap* heap) {
    static const bool ON = [] {
        std::string v = env("VICIOUS_RT_RESIDENCY");
        std::erase_if(v, [](unsigned char c) { return std::isspace(c) != 0; });
        const bool on = v != "0";
        logf(Level::Info, TARGET, "ray-tracing structures' heaps resident first (VICIOUS_RT_RESIDENCY) on={}", on);
        return on;
    }();
    if (!ON || !device || !heap) return;
    {
        std::lock_guard pools(g_pools_lock);
        auto& slots = g_pools[kind].heaps;
        if (number >= slots.size() || !slots[number] || slots[number]->heap != heap || slots[number]->high) return;
        slots[number]->high = true;
    }
    ID3D12Device1* device1 = nullptr;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&device1))) || !device1) return;
    ID3D12Pageable* pageable = heap;
    const D3D12_RESIDENCY_PRIORITY high = D3D12_RESIDENCY_PRIORITY_HIGH;
    device1->SetResidencyPriority(1, &pageable, &high);
    device1->Release();
}

// ---- the ahead worker ----

void upload_prestock() {
    uint64_t want = upload_stock();
    ID3D12Device* device = host_device();
    if (!device) return;
    for (uint64_t i = 0; i < want; i++) {
        uint64_t held;
        {
            std::lock_guard pools(g_pools_lock);
            held = held_bytes(g_pools[size_t(HeapKind::Upload)]);
        }
        if (held / HEAP >= want || held + HEAP > upload_bound()) break;
        Making making;
        {
            std::lock_guard m(g_making_lock);
            if (g_making[size_t(HeapKind::Upload)]) break;
            g_making[size_t(HeapKind::Upload)] = true;
            making = Making(size_t(HeapKind::Upload));
        }
        auto began = std::chrono::steady_clock::now();
        ID3D12Heap* heap = create_heap(device, size_t(HeapKind::Upload), "a heap of placed buffers (upload, stocked at start)");
        if (!heap) break;
        g_prestock.fetch_add(1, std::memory_order_relaxed);
        g_prestock_ns.fetch_add(uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - began).count()),
                                std::memory_order_relaxed);
        std::lock_guard pools(g_pools_lock);
        keep_whole(g_pools[size_t(HeapKind::Upload)], size_t(HeapKind::Upload), heap);
    }
}

bool ahead_make(size_t kind) {
    uint64_t now = ms_now();
    LastAhead last;
    {
        std::lock_guard hold(g_last_ahead_lock);
        last = g_last_ahead[kind];
    }
    if (last.hold_until > now) {
        ahead_add(kind, A_HELD, 1);
        return false;
    }
    {
        std::unique_lock pools(g_pools_lock);
        HeapPool& pool = g_pools[kind];
        if (stopped(pool)) return false;
        if (last.heap != 0 && now - last.at < FIGHT_S * 1000) {
            bool still = false;
            for (auto& h : pool.heaps)
                if (h && size_t(h->heap) == last.heap) still = true;
            if (!still) {
                pools.unlock();
                ahead_add(kind, A_FOUGHT, 1);
                {
                    std::lock_guard hold(g_last_ahead_lock);
                    g_last_ahead[kind] = {0, now, now + HOLD_S * 1000};
                }
                static std::once_flag said;
                std::call_once(said, [] {
                    logf(Level::Info, TARGET,
                         "VICIOUS_HEAP_AHEAD: a heap made ahead was released again while empty within {} s (RAM "
                         "release of spares); that kind is not made ahead for {} s at a time (said once)",
                         FIGHT_S, HOLD_S);
                });
                return false;
            }
        }
        if (!short_of_room(pool, kind)) return false;
    }
    if (kind == size_t(HeapKind::Card) && !may_grow(heap_bytes(kind))) {
        ahead_add(kind, A_REFUSED, 1);
        return false;
    }
    if (card_trimmed(kind)) {
        ahead_add(kind, A_REFUSED, 1);
        trim_add(T_REFUSED);
        return false;
    }
    if (kind == size_t(HeapKind::Upload) &&
        g_held[size_t(HeapKind::Upload)].load(std::memory_order_relaxed) * HEAP + HEAP > upload_bound())
        return false;
    Making making;
    {
        std::lock_guard m(g_making_lock);
        if (g_making[kind]) return false;
        g_making[kind] = true;
        making = Making(kind);
    }
    note_grown(kind);
    ID3D12Device* device = host_device();
    if (!device) return false;
    auto began = std::chrono::steady_clock::now();
    uint64_t from = frame_now();
    D3D12_HEAP_DESC desc = heap_desc(kind);
    const uint64_t bytes = desc.SizeInBytes;
    ID3D12Heap* heap = nullptr;
    Stall timed(STALL_PIECES_HEAP, bytes);
    HRESULT hr = create_with(device, desc, &heap);
    timed.end();
    make_span(kind, from);
    if (FAILED(hr) || !heap) return false;
    ahead_add(kind, A_AHEAD, 1);
    ahead_add(kind, A_AHEAD + 1,
              uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - began).count()));
    static constexpr std::string_view WHAT = "heap of placed buffers", FILE = __FILE__;
    vicious_gpu_made_at(WHAT.data(), WHAT.size(), FILE.data(), FILE.size(), __LINE__, bytes);
    heap_of_pieces(place_of_kind(kind), bytes);
    if (!on_card(kind)) ram_made(kind);
    name(heap, "a heap of placed buffers (made ahead)");
    {
        std::lock_guard hold(g_last_ahead_lock);
        g_last_ahead[kind] = {size_t(heap), now, 0};
    }
    std::lock_guard pools(g_pools_lock);
    keep_whole(g_pools[kind], kind, heap);
    return true;
}

// VICIOUS_CARD_HEAP_TRIM: whether the card is within one heap of Windows'
// figure (or over it), noted for `put_back` and `ahead_make`; while it is,
// the empty card heaps kept are released.
void trim_look() {
    if (!trim_on()) return;
    const std::optional<Figures> f = figures();
    const bool over = f && f->system != 0 && f->used + card_heap_bytes() > f->system;
    g_card_over.store(over, std::memory_order_relaxed);
    if (!over) return;
    trim_add(T_LOOKS);
    std::vector<std::pair<ID3D12Heap*, uint64_t>> gone;
    {
        std::lock_guard pools(g_pools_lock);
        for (size_t kind : {size_t(HeapKind::Card), CARD_RT, CARD_GEOMETRY}) {
            HeapPool& pool = g_pools[kind];
            const size_t before = gone.size();
            for (auto& h : pool.heaps)
                if (h && h->empty()) {
                    gone.emplace_back(h->heap, h->size);
                    h.reset();
                }
            if (gone.size() != before) note_held(pool, kind);
        }
    }
    for (auto [heap, bytes] : gone) {
        heap_of_pieces_gone(Place::Card, bytes);
        g_count[3].fetch_add(1, std::memory_order_relaxed);
        trim_add(T_RELEASED);
        heap->Release();
    }
}

void ahead_worker() {
    t_ahead_worker = true;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    upload_prestock();
    auto last = std::chrono::steady_clock::now();
    uint64_t last_cut[4] = {};
    for (;;) {
        {
            std::unique_lock woken(g_wake_lock);
            if (!g_woken) g_wake.wait_for(woken, std::chrono::milliseconds(100));
            g_woken = false;
        }
        trim_look();
        auto now = std::chrono::steady_clock::now();
        double dt = std::max(std::chrono::duration<double>(now - last).count(), 0.01);
        last = now;
        for (size_t k = 0; k < 4; k++) {
            uint64_t cut = g_cut[k].load(std::memory_order_relaxed);
            uint64_t now_rate = uint64_t(double(cut > last_cut[k] ? cut - last_cut[k] : 0) / dt);
            last_cut[k] = cut;
            uint64_t r = g_rate[k].load(std::memory_order_relaxed);
            r = std::max(now_rate, r - r / 10);
            g_rate[k].store(r, std::memory_order_relaxed);
            fetch_max(g_rate_peak[k], r);
        }
        for (size_t kind = 0; kind < 4; kind++) {
            bool asked = g_want[kind].exchange(false, std::memory_order_relaxed);
            bool used = g_cut[kind].load(std::memory_order_relaxed) != 0;
            if (asked || used)
                for (int i = 0; i < 2; i++)
                    if (!ahead_make(kind)) break;
        }
    }
}

void ahead_exit() { ahead_line(true); }

uint8_t ahead_mode() {
    static const uint8_t m = [] {
        std::string v = env("VICIOUS_HEAP_AHEAD");
        while (!v.empty() && isspace(uint8_t(v.back()))) v.pop_back();
        while (!v.empty() && isspace(uint8_t(v.front()))) v.erase(v.begin());
        uint8_t mode = v == "report" ? 1 : v == "1" ? 2 : 0;
        if (mode != 0) {
            ms_now();  // the clock of "after warm" starts here
            std::string more;
            if (mode == 2)
                more = std::format(
                    "; the next heap made ahead on a worker when a kind's free room falls under its line (its use over "
                    "{} ms, {} MB to two heaps) with fewer empty heaps than its spares (two for a kind that grew twice "
                    "in a minute); one making of a kind at a time (card heaps under the card target)",
                    LEAD_MS, AHEAD_LOW >> 20);
            logf(Level::Info, TARGET, "VICIOUS_HEAP_AHEAD={}: makes of {} MiB heaps of placed buffers counted by kind and thread{}",
                 mode == 1 ? "report" : "1", HEAP >> 20, more);
            on_exit(ahead_exit);
        }
        return mode;
    }();
    return m;
}

void ahead_start() {
    static std::once_flag started;
    std::call_once(started, [] {
        if (!spawn("vicious-heap-ahead", ahead_worker))
            log(Level::Warn, TARGET, "VICIOUS_HEAP_AHEAD: no worker thread; heaps are made on demand as today");
    });
}

void ahead_line(bool exit) {
    size_t w = exit ? 1 : 0;
    auto get = [&](std::atomic<uint64_t>& a) {
        return exit ? a.load(std::memory_order_relaxed) : a.exchange(0, std::memory_order_relaxed);
    };
    static const char* const NAMES[4] = {"card", "upload", "read-back", "shared"};
    uint64_t idle_now[4] = {};
    {
        std::lock_guard pools(g_pools_lock);
        for (size_t k = 0; k < 4; k++)
            for (auto& h : g_pools[k].heaps)
                if (h) idle_now[k] += h->free_bytes;
    }
    for (size_t k = 0; k < 4; k++) fetch_max(g_idle_max[k], idle_now[k]);
    std::string parts;
    auto ms = [](uint64_t ns) { return double(ns) / 1e6; };
    auto mib = [](uint64_t b) { return double(b) / 1048576.0; };
    for (size_t k = 0; k < 4; k++) {
        uint64_t c[A_N];
        bool any = false;
        for (size_t i = 0; i < A_N; i++) {
            c[i] = get(g_ahead_counts[w][k][i]);
            any = any || c[i] != 0;
        }
        if (!any) continue;
        if (!parts.empty()) parts += "; ";
        parts += std::format(
            "{}: on demand on frame threads {} ({:.1f} ms), title threads {} ({:.1f} ms), layer threads {} ({:.1f} ms); "
            "made ahead {} ({:.1f} ms), refused by the card target {}, asked ahead {}, released again while empty within "
            "{} s (then held {} s) {}, asks skipped while held {}; takes that waited for another making of the kind {} "
            "({:.1f} ms; gave up after 1 s and made their own {}); use rate now {:.0f} MB/s (peak {:.0f}), line {} MB, "
            "spares kept {}; heaps held now {} (high-water {}, after warm {}), idle in them now {:.0f} MB (most {:.0f} "
            "MB); made after warm {} (aim 0 for upload), frames a make overlapped {}, makes over 2+ frames {}",
            NAMES[k], c[A_FRAME], ms(c[A_FRAME + 1]), c[A_TITLE], ms(c[A_TITLE + 1]), c[A_LAYER], ms(c[A_LAYER + 1]),
            c[A_AHEAD], ms(c[A_AHEAD + 1]), c[A_REFUSED], c[A_WANTED], FIGHT_S, HOLD_S, c[A_FOUGHT], c[A_HELD],
            c[A_JOINED], ms(c[A_JOINED + 1]), c[A_JOIN_GAVE_UP], mib(g_rate[k].load(std::memory_order_relaxed)),
            mib(g_rate_peak[k].load(std::memory_order_relaxed)), line_of(k) >> 20, spares(k),
            g_held[k].load(std::memory_order_relaxed), g_held_max[k].load(std::memory_order_relaxed),
            g_held_max_play[k].load(std::memory_order_relaxed), mib(idle_now[k]),
            mib(g_idle_max[k].load(std::memory_order_relaxed)), get(g_play[w][k][0]), get(g_play[w][k][1]),
            get(g_play[w][k][2]));
    }
    uint64_t longest = get(g_ahead_longest[w]);
    logf(Level::Info, TARGET,
         "heap ahead (VICIOUS_HEAP_AHEAD={}) {}: heaps of {} MiB {}; longest on demand {:.3f} ms; upload heaps stocked "
         "at start {} ({:.1f} ms), kept while held is at most {} MB; card near or over Windows' figure "
         "(VICIOUS_CARD_HEAP_TRIM={}): worker looks that found it {}, empty card heaps released {}, card heaps not made "
         "ahead {}, now {}",
         ahead_mode() == 2 ? "1" : "report", exit ? "at exit, the whole run" : "the last 5 s", HEAP >> 20,
         parts.empty() ? std::string("none made") : parts, double(longest) / 1e6, g_prestock.load(std::memory_order_relaxed),
         double(g_prestock_ns.load(std::memory_order_relaxed)) / 1e6, upload_bound() >> 20, trim_on() ? "1" : "0",
         get(g_trim[w][T_LOOKS]), get(g_trim[w][T_RELEASED]), get(g_trim[w][T_REFUSED]),
         g_card_over.load(std::memory_order_relaxed) ? "near or over" : "under");
}

}  // namespace

ID3D12Resource* heaps_buffer(ID3D12Device* device, HeapKind kind, Pool pool, uint64_t size, D3D12_RESOURCE_STATES state,
                             D3D12_RESOURCE_FLAGS flags, const char*, size_t, uint32_t) {
    uint64_t len = (std::max<uint64_t>(size, 1) + STEP - 1) / STEP * STEP;
    if (len > MOST) return nullptr;
    // Ray tracing's structure slabs (a long-lived occupant each) go to heaps
    // of their own (step 8.7s).
    if (kind == HeapKind::Card && pool == Pool::RayTracing && len == RT_HEAP &&
        state == D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE && own_heaps_on())
        kind = HeapKind::CardRt;
    auto took = take(device, size_t(kind), len);
    if (!took) return nullptr;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = std::max<uint64_t>(size, 1);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    ID3D12Resource* buffer = nullptr;
    Stall timed(STALL_PIECES_PLACED, len);
    HRESULT hr = device->CreatePlacedResource(took->heap, took->at, &desc, state, nullptr, IID_PPV_ARGS(&buffer));
    timed.end();
    if (SUCCEEDED(hr) && buffer && state == D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE)
        structures_resident(device, size_t(kind), took->number, took->heap);
    took->heap->Release();
    if (FAILED(hr) || !buffer) {
        give(size_t(kind), took->number, took->at, len);
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET,
                 "a buffer could not be placed in a heap of ours: committed instead (said once) error={:#x} size={} "
                 "kind={}",
                 uint32_t(hr), size, size_t(kind));
        });
        return nullptr;
    }
    auto* p = new Piece(pool, size_t(kind), took->number, took->at, len);
    if (FAILED(buffer->SetPrivateDataInterface(KEY, p))) {
        // The piece stays out of its heap for the run: counted.
        g_count[2].fetch_add(1, std::memory_order_relaxed);
    } else {
        p->Release();
    }
    piece(pool, place_of_kind(size_t(kind)), len);
    g_count[0].fetch_add(1, std::memory_order_relaxed);
    return buffer;
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

void* vicious_gpu_heaps_tiles(void* device, size_t kind, size_t pool, uint64_t len) {
    if (len == 0 || len % STEP != 0 || len > MOST) return nullptr;
    // Tiles of chunks that never move: ray tracing's and streamed geometry's
    // in heaps of their own (step 8.7s).
    if (kind == size_t(HeapKind::Card) && own_heaps_on()) {
        if (Pool(pool) == Pool::RayTracing && len <= RT_HEAP && RT_HEAP % len == 0) kind = CARD_RT;
        else if (Pool(pool) == Pool::Geometry && len <= heap_bytes(CARD_GEOMETRY) && heap_bytes(CARD_GEOMETRY) % len == 0)
            kind = CARD_GEOMETRY;
    }
    auto took = take(static_cast<ID3D12Device*>(device), kind, len);
    if (!took) return nullptr;
    piece(Pool(pool), place_of_kind(kind), len);
    return new Tiles{took->heap, took->number, took->at, len, kind, Pool(pool)};
}

void* vicious_gpu_heaps_tiles_heap(const void* tiles) { return static_cast<const Tiles*>(tiles)->heap; }

void vicious_gpu_heaps_tiles_structures(void* device, const void* tiles) {
    const auto* t = static_cast<const Tiles*>(tiles);
    structures_resident(static_cast<ID3D12Device*>(device), t->kind, t->number, t->heap);
}
uint64_t vicious_gpu_heaps_tiles_at(const void* tiles) { return static_cast<const Tiles*>(tiles)->at; }

void vicious_gpu_heaps_tiles_drop(void* tiles) {
    auto* t = static_cast<Tiles*>(tiles);
    piece_back(t->pool, place_of_kind(t->kind), t->len);
    put_back(t->kind, t->number, t->at, t->len);
    release(t->heap);
    delete t;
}

void vicious_gpu_heaps_counts(uint64_t out[5]) {
    uint64_t heaps = 0;
    {
        std::lock_guard pools(g_pools_lock);
        for (auto& p : g_pools)
            for (auto& h : p.heaps) heaps += h.has_value();
    }
    out[0] = g_count[0].load(std::memory_order_relaxed);
    out[1] = g_count[1].load(std::memory_order_relaxed);
    out[2] = g_count[2].load(std::memory_order_relaxed);
    out[3] = heaps;
    out[4] = g_count[3].load(std::memory_order_relaxed);
}

void vicious_gpu_heaps_ram_pc_made(uint64_t out[2]) {
    out[0] = g_pc_made.load(std::memory_order_relaxed) * HEAP;
    out[1] = g_remade.load(std::memory_order_relaxed);
}

int32_t vicious_gpu_heaps_ram_spare_pc(uint64_t* bytes) {
    std::unique_lock pools(g_pools_lock, std::try_to_lock);
    if (!pools.owns_lock()) return 0;
    *bytes = ram_extras().size() * HEAP;
    return 1;
}

int32_t vicious_gpu_heaps_ram_release_spare_pc(uint64_t out[2]) {
    std::vector<std::pair<size_t, ID3D12Heap*>> taken;
    {
        std::unique_lock pools(g_pools_lock, std::try_to_lock);
        if (!pools.owns_lock()) return 0;
        for (auto [k, i] : ram_extras()) {
            auto& h = g_pools[k].heaps[i];
            if (!h) continue;
            taken.emplace_back(k, h->heap);
            h.reset();
        }
    }
    uint64_t now = ram_ms();
    for (auto [k, heap] : taken) {
        g_freed_at[k].store(now, std::memory_order_relaxed);
        heap_of_pieces_gone(Place::Pc, HEAP);
        g_count[3].fetch_add(1, std::memory_order_relaxed);
        heap->Release();
    }
    out[0] = taken.size() * HEAP;
    out[1] = taken.size();
    return 1;
}

void vicious_gpu_heaps_ahead_report(void) {
    if (ahead_mode() != 0) ahead_line(false);
}

}  // extern "C"
