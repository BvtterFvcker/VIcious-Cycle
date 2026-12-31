// Heaps of 32 MiB (the card's of 128 MiB from 10 GiB up) the layer places its
// buffers of up to 32 MiB in, by kind (card, upload, read-back, shared), so a
// small buffer does not cost a committed resource of its own. A buffer is a piece cut on 64 KiB from the
// fullest heap with room; the piece goes back when the host lets the buffer
// go (a private-data object of the buffer's, `Piece`). An empty heap is let
// go once another empty one of its kind is kept.
//
// `VICIOUS_HEAP_AHEAD=report` counts the makes of heaps by kind and thread;
// `=1` also makes the next heap ahead on a worker when a kind's free room
// falls under its line (its use over a second, 48 MB at least, 128 MB for
// upload memory, 256 MB at most) with fewer empty heaps than its spares, one
// making of a kind at a time.

#include <condition_variable>
#include <initializer_list>
#include <map>
#include <tuple>

#include "bridge/gpupresent.h"
#include "core/commit.h"
#include "core/pc.h"
#include "core/text.h"
#include "gpu/memory/shared.h"

#include "core/steps.h"
#include "core/tally.h"

// (third_party\d3d12ma\shim.cpp's: hollow cave of hides held while fire spirit is fat goes home after so long.)
extern "C" uint64_t vicious_d3d12ma_stock_old(uint64_t ms);

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::heaps";
// (Marks of the caves told in every moon; the other mark sleeps in most.)
constexpr std::string_view CAVES_TOLD = "vicious_gpu::cardroom";
constexpr uint64_t HEAP = 128ull << 20;
constexpr uint64_t MOST = 32ull << 20;
constexpr uint64_t STEP = 64ull << 10;

// Meat pile clans: HeapKind's four, and two of fire spirit's cave just heaps_buffer and vicious_gpu_heaps_tiles route
// to (step 8.7s): spear of light tracing's hut slabs and mosaic pieces in meat piles of 4 MiB, streamed shape
// stones's mosaic pieces in meat piles of their own, so that neither pins meat piles of baskets sunrise knaps and
// waves on trot.
constexpr size_t KINDS = 7;
constexpr size_t CARD_RT = size_t(HeapKind::CardRt), CARD_GEOMETRY = size_t(HeapKind::CardGeometry), PC_GEOMETRY = size_t(HeapKind::PcGeometry);
// Clans whose next cave digger digs before anybody stands in rain.
bool dug_ahead(size_t kind) { return kind != CARD_RT; }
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

// The PC's heaps of placed buffers: 32 MiB. Windows maps every page of a new one for the card before its maker
// goes on, and no other thread gets memory for the card meanwhile: a heap of
// 128 MiB made while the game streamed held whole frames up for 150 to 300 ms.
uint64_t pc_heap_bytes() { return SMALL_CARD_HEAP; }

uint64_t heap_bytes(size_t kind) {
    if (kind == size_t(HeapKind::Card)) return card_heap_bytes();
    if (kind == CARD_RT) return RT_HEAP;
    if (kind == CARD_GEOMETRY) return (card_heap_bytes() == SMALL_CARD_HEAP ? 16ull : 32ull) << 20;
    if (kind == PC_GEOMETRY) return 16ull << 20;
    return pc_heap_bytes();
}

bool own_heaps_on() {
    static const bool on = vicious::core::step_on("8.7s", "VICIOUS_RT_GEOMETRY_HEAPS",
                                                  "ray tracing and streamed geometry in heaps of their own");
    return on;
}

// Shape stones over river when fire spirit is full (VICIOUS_STEP_F8=0: never).
bool far_geometry() {
    static const bool on = vicious::core::step_on("F8");
    return on;
}
// Shape stones carried over river since dawn, those that sit there now, those that walked home (each: stones, pebbles);
// and how many stood at river while other bank had no dry ground.
std::atomic<uint64_t> g_far_pieces[2], g_far_now[2], g_far_home[2], g_far_shut{0};

struct Heap {
    ID3D12Heap* heap = nullptr;
    std::map<uint64_t, uint64_t> free;  // at -> length
    uint64_t free_bytes = 0;
    // Asked of the host's residency at high (it holds ray-tracing structures).
    bool high = false;
    uint64_t size = HEAP;  // its bytes (heap_bytes of its kind when made)
    uint64_t empty_ms = 0;  // since when it is empty (ms_now)
    bool empty() const { return free_bytes == size; }
};

struct HeapPool {
    std::vector<std::optional<Heap>> heaps;
    bool refused = false;
    // No heap made before this (ms since the start)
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
#ifdef VICIOUS_DIAGNOSTICS
constexpr uint64_t WARM_MS = 150'000;
#endif
constexpr size_t A_FRAME = 0, A_TITLE = 2, A_LAYER = 4, A_AHEAD = 6, A_REFUSED = 8, A_WANTED = 9, A_FOUGHT = 10,
                 A_HELD = 11, A_JOINED = 12, A_JOIN_GAVE_UP = 14, A_N = 15;
constexpr uint64_t FIGHT_S = 10, HOLD_S = 30;

uint64_t ms_now() { return ms_since_start(); }
uint8_t ahead_mode();

// A heap the host has no memory for
// (E_OUTOFMEMORY) stops the kind's heaps for 1 s, not for the run: a card
// short of memory for a moment refused one heap of 128 MB, and every buffer
// of the kind was committed from then on. Any other refusal still ends the
// kind's heaps.
constexpr uint64_t HEAP_RETRY_MS = 1'000;
std::atomic<uint64_t> g_heap_retries{0};

// Whether the kind's heaps are stopped (refused, or cooling after no memory).
// Under g_pools_lock.
bool stopped(const HeapPool& pool) { return pool.refused || (pool.cool_until != 0 && ms_now() < pool.cool_until); }

// As fire spirit's cave in swing within one meat pile of where fire spirit fat
// for us (Figures::full), no fire spirit meat pile knapped up trail and up trail digger (each 100 blinks) letting gos
// those hollow for EMPTY_KEPT_MS; past it each hollow one trots in one breath. Past it Holes drags cave of ours out
// to sky law cave, that fire spirit next sun sniffs over bus. (One that sunrise empties and one behind one stuffs one
// more sun stays as that rock room: knapping it price in meats 7 to 45 blinks.)
constexpr uint64_t EMPTY_KEPT_MS = 3'000;
// (Past that mark too one hollow cave of each clan is held this long: sent home in same breath it was dug anew in next.)
constexpr uint64_t EMPTY_KEPT_FAT_MS = 1'000;
bool holds_one() {
    static const bool on = core::step_on("C5");
    return on;
}
// Lay by up trail digger from fire spirit's figures: in swing + one meat pile past where fire spirit fat for us
// (Figures::full), and in swing past it.
std::atomic<bool> g_card_near{false}, g_card_over{false};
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
    return kind == size_t(HeapKind::Card) && g_card_near.load(std::memory_order_relaxed);
}
// Whether the PC is short of memory (vicious_gpu_ram_short), as the ahead
// worker saw it last. Then heaps in the PC's memory that have been empty for
// EMPTY_KEPT_MS go, one of each kind stays (ram_look), and none is made ahead
// while an empty one is there.
std::atomic<bool> g_pc_short{false};
void ahead_start();
#ifdef VICIOUS_DIAGNOSTICS
void ahead_line(bool exit);
#endif

// Upload heaps made ahead: at the start, and the most of the PC's memory they
// take in all; half of both on a PC with under 20 GB.
bool small_pc() {
    static const bool is = [] {
        MEMORYSTATUSEX m{.dwLength = sizeof m};
        return core::memory_status(&m) && m.ullTotalPhys < 20ull << 30;
    }();
    return is;
}
uint64_t upload_stock() { return (small_pc() ? 256ull : 512ull) << 20; }
uint64_t upload_most() { return 2 * upload_stock(); }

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
// What was left to the worker (ahead_leave), under g_wake_lock.
std::vector<std::function<void()>> g_left;
// (Hollow caves on way to hole digger, same knot: who is refused floor hands them over himself.)
std::vector<std::pair<ID3D12Heap*, uint64_t>> g_going;
std::atomic<uint64_t> g_prestock{0}, g_prestock_ns{0};

uint64_t held_bytes(const HeapPool& pool) {
    uint64_t n = 0;
    for (auto& h : pool.heaps)
        if (h) n += h->size;
    return n;
}
#ifdef VICIOUS_DIAGNOSTICS
bool warm() { return ms_now() > WARM_MS; }
#endif

void note_held([[maybe_unused]] const HeapPool& pool, [[maybe_unused]] size_t k) {
#ifdef VICIOUS_DIAGNOSTICS
    if (ahead_mode() == 0) return;
    uint64_t n = 0;
    for (auto& h : pool.heaps) n += h.has_value();
    g_held[k].store(n, std::memory_order_relaxed);
    raise_to(g_held_max[k], n);
    if (warm()) raise_to(g_held_max_play[k], n);
#endif
}

using Clock = std::chrono::steady_clock;
uint64_t ns_since(Clock::time_point began) {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - began).count());
}

void make_span([[maybe_unused]] size_t k, [[maybe_unused]] uint64_t from) {
#ifdef VICIOUS_DIAGNOSTICS
    uint64_t now = frame_now();
    uint64_t frames = (now > from ? now - from : 0) + 1;
    for (auto& w : g_play) {
        if (warm()) w[k][0].fetch_add(1, std::memory_order_relaxed);
        w[k][1].fetch_add(frames, std::memory_order_relaxed);
        if (frames >= 2) w[k][2].fetch_add(1, std::memory_order_relaxed);
    }
#endif
}

uint64_t line_of(size_t k) {
    // (A frame of streaming takes more than 48 MB of upload memory.)
    // (Shape stones: one cave of theirs; over river two, that is all that ever waits there.)
    if (k == CARD_GEOMETRY) return heap_bytes(k);
    if (k == PC_GEOMETRY) return 2 * heap_bytes(k);
    const uint64_t low = k == size_t(HeapKind::Upload) ? HEAP : AHEAD_LOW;
    return std::clamp<uint64_t>(g_rate[k].load(std::memory_order_relaxed) * LEAD_MS / 1000, low, 2 * HEAP);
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

// Hollow meat piles of clan to up trail, in pebbles: as many as `spares`; of Camp's pup meat piles what as many of
// 128 MiB clutch for carry up cave, of 64 MiB for other two clans, of that two grabs few megabytes.
uint64_t spare_size(size_t k) { return on_card(k) || k == PC_GEOMETRY ? heap_bytes(k) : k == size_t(HeapKind::Upload) ? HEAP : HEAP / 2; }
uint64_t spare_bytes(size_t k) { return (k == PC_GEOMETRY ? 2 : k == CARD_GEOMETRY ? 1 : spares(k)) * spare_size(k); }

void note_grown(size_t k) {
    std::lock_guard hold(g_grew_lock);
    g_grew[k][0] = g_grew[k][1];
    g_grew[k][1] = std::max<uint64_t>(ms_now(), 1);
}

bool short_of_room(const HeapPool& pool, size_t k) {
    uint64_t free = 0, empty = 0;
    for (auto& h : pool.heaps)
        if (h) {
            free += h->free_bytes;
            if (h->empty()) empty += h->size;
        }
    if (!on_card(k) && empty != 0 && g_pc_short.load(std::memory_order_relaxed)) return false;
    return free < line_of(k) && empty < spare_bytes(k);
}

void ahead_add(size_t k, size_t at, uint64_t n) {
    for (auto& w : g_ahead_counts) w[k][at].fetch_add(n, std::memory_order_relaxed);
}

// One making of a kind at a time while it lives (`kind` KINDS: none held).
struct Making {
    size_t kind = KINDS;
    Making() = default;
    explicit Making(size_t k) : kind(k) {}
    Making(Making&& o) noexcept : kind(o.kind) { o.kind = KINDS; }
    Making& operator=(Making&& o) noexcept {
        std::swap(kind, o.kind);
        return *this;
    }
    ~Making() {
        if (kind < KINDS) {
            {
                std::lock_guard hold(g_making_lock);
                g_making[kind] = false;
            }
            g_made_cv.notify_all();
        }
    }
};

// The turn to make a heap of `k` where no other thread has it. Under
// g_making_lock.
std::optional<Making> making_free(size_t k) {
    if (std::exchange(g_making[k], true)) return std::nullopt;
    return Making(k);
}

// The turn to make a heap of `k`: held, given up after a second (made
// anyway, `kind` KINDS), or none when another made one meanwhile.
std::optional<Making> making_turn(size_t k) {
    std::unique_lock m(g_making_lock);
    if (auto turn = making_free(k)) return turn;
    const auto began = Clock::now();
    while (g_making[k] && Clock::now() - began < std::chrono::seconds(1))
        g_made_cv.wait_for(m, std::chrono::milliseconds(50));
    const uint64_t ns = ns_since(began);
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
    for (auto& l : g_ahead_longest) raise_to(l, ns);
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

// Heaps of placed buffers are made
// with D3D12_HEAP_FLAG_CREATE_NOT_ZEROED where the host takes it, so their making does not clear
// 128 MiB each (the making's time is VICIOUS_HOST_STALL's pieces' heap).
// A placed buffer never started zeroed (the heap's memory is handed out
// again), so no taker reads bytes it did not write; only the first pieces of
// a fresh heap held zeros before.
std::atomic<bool> g_not_zeroed_refused{false};
bool not_zeroed() { return !g_not_zeroed_refused.load(std::memory_order_relaxed); }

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
    case HeapKind::PcGeometry:
        desc.Properties.Type = D3D12_HEAP_TYPE_CUSTOM;
        desc.Properties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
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
HRESULT create_with_(ID3D12Device* device, D3D12_HEAP_DESC& desc, ID3D12Heap** heap) {
    HRESULT hr = device->CreateHeap(&desc, IID_PPV_ARGS(heap));
    if (SUCCEEDED(hr) || !(desc.Flags & D3D12_HEAP_FLAG_CREATE_NOT_ZEROED)) return hr;
    // (Cave full today is not cave that never takes dirty hides. Cave fallen in: nothing to ask.)
    if (vicious_gpu_card_no_memory(hr) != 0 || hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_HUNG ||
        hr == DXGI_ERROR_DEVICE_RESET)
        return hr;
    const HRESULT first = hr;
    desc.Flags &= ~D3D12_HEAP_FLAG_CREATE_NOT_ZEROED;
    *heap = nullptr;
    hr = device->CreateHeap(&desc, IID_PPV_ARGS(heap));
    if (SUCCEEDED(hr) && !g_not_zeroed_refused.exchange(true, std::memory_order_relaxed))
        logf(Level::Warn, TARGET,
             "heaps of placed buffers: the host refused a heap made without zeroing; heaps are zeroed from now on "
             "error={:#010x}",
             uint32_t(first));
    return hr;
}

// create_with_, its slow makings said in measuring runs (VICIOUS_FREEZE_LOOK).
HRESULT create_with(ID3D12Device* device, D3D12_HEAP_DESC& desc, ID3D12Heap** heap) {
    static const bool say = !env("VICIOUS_FREEZE_LOOK").empty();
    if (!say) return create_with_(device, desc, heap);
    const auto began = std::chrono::steady_clock::now();
    const HRESULT hr = create_with_(device, desc, heap);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    if (ms >= 5.0)
        logf(Level::Info, "vicious_gpu::host", "a heap of placed buffers ({}, {} MiB) took {:.1f} ms to make, {}",
             desc.Properties.Type == D3D12_HEAP_TYPE_DEFAULT    ? "card"
             : desc.Properties.Type == D3D12_HEAP_TYPE_UPLOAD   ? "upload"
             : desc.Properties.Type == D3D12_HEAP_TYPE_READBACK ? "read-back"
                                                                : "shared",
             desc.SizeInBytes >> 20, ms, t_ahead_worker ? "ahead" : "on demand");
    return hr;
}

// A new heap of `kind` (counted and named), or null and why. `needed`: a
// buffer waits for it, so where the card has no memory what stands unused is
// given back and it is tried once more.
ID3D12Heap* create_heap(ID3D12Device* device, size_t kind, const char* name_text, bool needed = false,
                        HRESULT* why = nullptr) {
    D3D12_HEAP_DESC desc = heap_desc(kind);
    const uint64_t bytes = desc.SizeInBytes;
    ID3D12Heap* heap = nullptr;
    const auto make = [&] { return create_with(device, desc, &heap); };
    Stall timed(STALL_PIECES_HEAP, bytes);
    const HRESULT hr = needed ? vicious_gpu_card_asked(bytes, make) : make();
    timed.end();
    if (why) *why = hr;
    if (FAILED(hr) || !heap) return nullptr;
    static constexpr std::string_view WHAT = "heap of placed buffers", FILE = __FILE__;
    vicious_gpu_made_at(WHAT.data(), WHAT.size(), FILE.data(), FILE.size(), __LINE__, bytes);
    heap_of_pieces(place_of_kind(kind), bytes);
    name(heap, name_text);
    return heap;
}

// Puts a heap made whole into its pool (under the lock): its number there.
size_t keep_whole(HeapPool& pool, size_t kind, ID3D12Heap* made) {
    Heap h;
    h.heap = made;
    h.size = made->GetDesc().SizeInBytes;
    h.free[0] = h.size;
    h.free_bytes = h.size;
    h.empty_ms = ms_now();
    const size_t number = size_t(std::find(pool.heaps.begin(), pool.heaps.end(), std::nullopt) - pool.heaps.begin());
    if (number == pool.heaps.size()) pool.heaps.emplace_back();
    pool.heaps[number] = std::move(h);
    note_held(pool, kind);
    return number;
}

struct Took {
    ID3D12Heap* heap;  // referenced
    size_t number;
    uint64_t at;
};

// `dig`: new cave where none has room; else just what caves that stand hold.
std::optional<Took> take(ID3D12Device* device, size_t kind, uint64_t len, bool dig = true) {
    // (meat piles knapped up trail of head four clans just.)
    const bool ahead2 = dug_ahead(kind) && ahead_mode() == 2;
    const bool ahead_any = dug_ahead(kind) && ahead_mode() != 0;
    for (;;) {
        if (ahead2) ahead_start();
        {
            std::unique_lock pools(g_pools_lock);
            HeapPool& pool = g_pools[kind];
            size_t best = SIZE_MAX;
            uint64_t best_free = UINT64_MAX, at = 0, n = 0;
            for (size_t i = 0; i < pool.heaps.size(); i++) {
                auto& h = pool.heaps[i];
                // (Only a fuller one than the best so far is of use.)
                if (!h || h->free_bytes < len || h->free_bytes >= best_free) continue;
                for (auto [a, l] : h->free)
                    if (l >= len) {
                        best = i;
                        best_free = h->free_bytes;
                        at = a;
                        n = l;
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
            if (!dig || stopped(pool)) return std::nullopt;
        }
        // (The heaps of tiles too: several threads short of room at once share
        // the next one.)
        std::optional<Making> making;
        if (ahead2 || kind >= 4) {
            making = making_turn(kind);
            if (!making) continue;  // another made one: take again
        }
        if (ahead2) {
            g_cut[kind].fetch_add(len, std::memory_order_relaxed);
            note_grown(kind);
        }
        const auto began = Clock::now();
        const uint64_t frame = frame_now();
        HRESULT hr = S_OK;
        ID3D12Heap* heap = create_heap(device, kind,
                                       kind == CARD_RT         ? "a heap of placed buffers (ray tracing)"
                                       : kind == CARD_GEOMETRY ? "a heap of placed buffers (streamed geometry)"
                                                               : "a heap of placed buffers",
                                       true, &hr);
        if (ahead_any) {
            ahead_made_on_demand(kind, ns_since(began));
            make_span(kind, frame);
        }
        if (!heap) {
            std::lock_guard pools(g_pools_lock);
            if (vicious_gpu_card_no_memory(hr) != 0) {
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
        std::lock_guard pools(g_pools_lock);
        const size_t number = keep_whole(g_pools[kind], kind, heap);
        Heap& h = *g_pools[kind].heaps[number];
        h.free.clear();
        if (h.size > len) h.free[len] = h.size - len;
        h.free_bytes = h.size - len;
        heap->AddRef();
        return Took{heap, number, 0};
    }
}

bool let_go_later(ID3D12Heap* heap, uint64_t bytes);
// (Pits let go one behind other: whoever digs one just then stands at same knot. So after each he leaves knot to others
// for as long as he had it, two blinks at most.)
void leave_gap(Clock::time_point began, bool more) {
    static const bool on = core::step_on("F1");
    const auto took = Clock::now() - began;
    if (!on || !t_ahead_worker || !more || took < std::chrono::microseconds(100)) return;
    precise_sleep(uint64_t(std::chrono::nanoseconds(std::min<Clock::duration>(took, std::chrono::milliseconds(2))).count()));
}
// Pebbles handed over.
uint64_t let_go_now() {
    std::vector<std::pair<ID3D12Heap*, uint64_t>> going;
    {
        std::lock_guard hold(g_wake_lock);
        going.swap(g_going);
    }
    uint64_t sum = 0;
    for (size_t i = 0; i < going.size(); i++) {
        const auto began = Clock::now();
        going[i].first->Release();
        sum += going[i].second;
        leave_gap(began, i + 1 < going.size());
    }
    return sum;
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
        // In pebbles of other hollow meat piles. (Of Camp's pup meat piles two times what knapped up trail, so empty
        // paw wave on trot and knapped one more sun in turn.)
        uint64_t keep = ahead_mode() == 2 && dug_ahead(kind) ? spare_bytes(kind) : h.size;
        if (!on_card(kind)) keep = std::max(keep, spare_size(kind)) * 2;
        if (ahead_mode() == 2 && kind == size_t(HeapKind::Upload) && held_bytes(pool) <= upload_most()) keep = UINT64_MAX;
        const bool trimmed = on_card(kind) && g_card_over.load(std::memory_order_relaxed);
        if (trimmed) keep = holds_one() ? h.size : 0;
        if (h.empty()) {
            h.empty_ms = ms_now();
            uint64_t others = 0;
            for (size_t i = 0; i < pool.heaps.size(); i++)
                if (i != number && pool.heaps[i] && pool.heaps[i]->empty()) others += pool.heaps[i]->size;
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
        // (Hole digger can hold who gives cave back for tens of blinks: other hunter hands it over.)
        if (!holds_one() || !let_go_later(released, released_bytes)) released->Release();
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
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override { return only_unknown(this, iid, out); }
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
// textures and other buffers out before the structures every trace walks.
void structures_resident(ID3D12Device* device, size_t kind, size_t number, ID3D12Heap* heap) {
    if (!device || !heap) return;
    {
        std::lock_guard pools(g_pools_lock);
        auto& slots = g_pools[kind].heaps;
        if (number >= slots.size() || !slots[number] || slots[number]->heap != heap || slots[number]->high) return;
        slots[number]->high = true;
    }
    vicious_gpu_card_rank(heap, VICIOUS_GPU_CARD_DRAWN);
}

// ---- the ahead worker ----

void upload_prestock() {
    const uint64_t size = heap_bytes(size_t(HeapKind::Upload));
    const uint64_t want = upload_stock() / size;
    ID3D12Device* device = host_device();
    if (!device) return;
    for (uint64_t i = 0; i < want; i++) {
        uint64_t held;
        {
            std::lock_guard pools(g_pools_lock);
            held = held_bytes(g_pools[size_t(HeapKind::Upload)]);
        }
        if (held / size >= want || held + size > upload_most() || vicious_gpu_ram_short() != 0) break;
        std::optional<Making> making;
        {
            std::lock_guard m(g_making_lock);
            making = making_free(size_t(HeapKind::Upload));
        }
        if (!making) break;
        const auto began = Clock::now();
        ID3D12Heap* heap = create_heap(device, size_t(HeapKind::Upload), "a heap of placed buffers (upload, stocked at start)");
        if (!heap) break;
        g_prestock.fetch_add(1, std::memory_order_relaxed);
        g_prestock_ns.fetch_add(ns_since(began), std::memory_order_relaxed);
        std::lock_guard pools(g_pools_lock);
        keep_whole(g_pools[size_t(HeapKind::Upload)], size_t(HeapKind::Upload), heap);
    }
}

bool ahead_make(size_t kind) {
    // (Other bank under water: no cave dug there.)
    if (kind == PC_GEOMETRY && vicious_gpu_ram_left(heap_bytes(kind)) == 0) return false;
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
    uint64_t held = 0;
    {
        std::unique_lock pools(g_pools_lock);
        HeapPool& pool = g_pools[kind];
        if (stopped(pool)) return false;
        held = held_bytes(pool);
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
    // (Cave for shape stones past target is dug all same, by hunter who then stands there: so digger digs it before him,
    // up to brim. With trim awake hollow one would go home at once: there river's caves wait.)
    const bool stones = far_geometry() && kind == CARD_GEOMETRY && !g_card_near.load(std::memory_order_relaxed);
    if (on_card(kind) && !(stones ? may_keep_ready(heap_bytes(kind)) : may_grow(heap_bytes(kind)))) {
        ahead_add(kind, A_REFUSED, 1);
        return false;
    }
    if (card_trimmed(kind)) {
        ahead_add(kind, A_REFUSED, 1);
        trim_add(T_REFUSED);
        return false;
    }
    if (kind == size_t(HeapKind::Upload) && held + heap_bytes(kind) > upload_most()) return false;
    std::optional<Making> making;
    {
        std::lock_guard m(g_making_lock);
        making = making_free(kind);
    }
    if (!making) return false;
    note_grown(kind);
    ID3D12Device* device = host_device();
    if (!device) return false;
    const auto began = Clock::now();
    const uint64_t from = frame_now();
    ID3D12Heap* heap = create_heap(device, kind, "a heap of placed buffers (made ahead)");
    make_span(kind, from);
    if (!heap) return false;
    ahead_add(kind, A_AHEAD, 1);
    ahead_add(kind, A_AHEAD + 1, ns_since(began));
    {
        std::lock_guard hold(g_last_ahead_lock);
        g_last_ahead[kind] = {size_t(heap), now, 0};
    }
    std::lock_guard pools(g_pools_lock);
    keep_whole(g_pools[kind], kind, heap);
    return true;
}

// Releases the heaps of `kinds` empty since `before` (ms_now) or earlier, all
// but `stay` empty ones of a kind, at most `most` of a kind: how many and their
// bytes.
std::pair<uint64_t, uint64_t> release_empty(std::initializer_list<size_t> kinds, uint64_t before, size_t stay = 0,
                                            size_t most = SIZE_MAX) {
    std::vector<std::tuple<ID3D12Heap*, uint64_t, size_t>> gone;
    {
        std::lock_guard pools(g_pools_lock);
        for (const size_t kind : kinds) {
            HeapPool& pool = g_pools[kind];
            const size_t had = gone.size();
            const size_t empty = size_t(
                std::count_if(pool.heaps.begin(), pool.heaps.end(), [](const auto& h) { return h && h->empty(); }));
            size_t go = empty > stay ? std::min(empty - stay, most) : 0;
            for (auto& h : pool.heaps)
                if (go != 0 && h && h->empty() && h->empty_ms <= before) {
                    gone.emplace_back(h->heap, h->size, kind);
                    h.reset();
                    go -= 1;
                }
            if (gone.size() != had) note_held(pool, kind);
        }
    }
    uint64_t sum = 0;
    for (size_t i = 0; i < gone.size(); i++) {
        const auto [heap, bytes, kind] = gone[i];
        heap_of_pieces_gone(place_of_kind(kind), bytes);
        g_count[3].fetch_add(1, std::memory_order_relaxed);
        const auto began = Clock::now();
        heap->Release();
        sum += bytes;
        leave_gap(began, i + 1 < gone.size());
    }
    return {gone.size(), sum};
}

// The heaps that hold ray tracing's structures are ranked anew: what the system
// moved out of the card while it was over its figure comes back for them first.
void rank_again() {
    std::vector<void*> heaps;
    {
        std::lock_guard pools(g_pools_lock);
        for (auto& pool : g_pools)
            for (auto& h : pool.heaps)
                if (h && h->high) {
                    h->heap->AddRef();
                    heaps.push_back(h->heap);
                }
    }
    vicious_gpu_card_ranks(heaps.data(), heaps.size(), VICIOUS_GPU_CARD_DRAWN);
    for (void* h : heaps) static_cast<ID3D12Heap*>(h)->Release();
}

// Where fire spirit stands against fat mark, notched down for `put_back` and `ahead_make`,
// and hollow fire spirit meat piles released.
void trim_look() {
    const std::optional<Figures> f = figures();
    const bool near_it = f && f->used + card_heap_bytes() > f->full();
    const bool over = f && f->used > f->full();
    g_card_near.store(near_it, std::memory_order_relaxed);
    // The same once the game is in front again: behind another window what it
    // has on the card may be moved out.
    static bool was_front = true;
    const bool front = game_in_front(), back = front && !std::exchange(was_front, front);
    if ((g_card_over.exchange(over, std::memory_order_relaxed) || back) && !over) {
        rank_again();
        card_event(VICIOUS_GPU_CARD_ROOM_AGAIN);
    }
    if (!near_it) return;
    // (Fire spirit almost full: caves over river dug now, before first piece asks.)
    if (far_geometry() && ahead_mode() == 2) g_want[PC_GEOMETRY].store(true, std::memory_order_relaxed);
    trim_add(T_LOOKS);
    const uint64_t now = ms_now(), kept = !over ? EMPTY_KEPT_MS : holds_one() ? EMPTY_KEPT_FAT_MS : 0;
    if (holds_one()) vicious_d3d12ma_stock_old(kept);
    const uint64_t n =
        release_empty({size_t(HeapKind::Card), CARD_RT, CARD_GEOMETRY}, now > kept ? now - kept : 0).first;
    for (auto& window : g_trim) window[T_RELEASED].fetch_add(n, std::memory_order_relaxed);
}

// Windows is close to refusing memory with less than this left to promise (RAM
// and page file together) at three looks a second apart: a page file that is
// growing is over it again by then.
constexpr uint64_t ALMOST_OUT = 3ull << 29;

// Tells the player in the corner of the picture, at most every ten minutes: the
// title waits some seconds for memory Windows refuses and ends without it.
// Called by the ahead worker (ram_look), and on a thread of its own when
// Windows refuses some (core::on_no_memory).
void say_almost_out() {
    static std::atomic<uint64_t> next{0};
    const uint64_t now = GetTickCount64();
    uint64_t at = next.load(std::memory_order_relaxed);
    MEMORYSTATUSEX m{.dwLength = sizeof m};
    // (Refused with much left to promise: for another reason.)
    if (now < at || !core::memory_status(&m) || m.ullAvailPageFile > 2 * ALMOST_OUT) return;
    if (!next.compare_exchange_strong(at, now + 600'000, std::memory_order_relaxed)) return;
    vicious_gpu_note_warning("Windows is almost out of memory", "Close other programs.");
    logf(Level::Warn, TARGET, "Windows is almost out of memory: {} MB of RAM free, {} MB left to promise",
         m.ullAvailPhys >> 20, m.ullAvailPageFile >> 20);
}

// While the PC is short of memory: the empty heaps in it are released, one of
// a kind at each look, so no thread that asks the system for memory meanwhile
// waits for all of them, and one of a kind stays, for the next buffers.
void ram_look() {
    static uint64_t gave = 0;  // since the PC was last short of it
    static uint64_t next_look = 0;
    static uint32_t looks = 0;  // that found Windows almost out, in a row
    const bool is_short = vicious_gpu_ram_short() != 0;
    if (g_pc_short.exchange(is_short, std::memory_order_relaxed) && !is_short) {
        logf(Level::Info, TARGET, "the PC has memory again: {} MB of empty heaps went back meanwhile", gave >> 20);
        gave = 0;
    }
    if (!is_short) {
        looks = 0;
        return;
    }
    const uint64_t now = ms_now();
    if (now >= next_look) {
        next_look = now + 1'000;
        MEMORYSTATUSEX m{.dwLength = sizeof m};
        looks = core::memory_status(&m) && m.ullAvailPageFile < ALMOST_OUT ? looks + 1 : 0;
        if (looks == 3) say_almost_out();
    }
    for (const HeapKind kind : {HeapKind::Upload, HeapKind::ReadBack, HeapKind::Shared, HeapKind::PcGeometry}) {
        // (Shape stones keep no hollow cave over river while fire spirit has room for them.
        // Fire spirit near full: two wait dug there, else trim asks for them anew at each squint.)
        const size_t stay = kind != HeapKind::PcGeometry ? 1 : g_card_near.load(std::memory_order_relaxed) ? 2 : 0;
        const auto [n, bytes] =
            release_empty({size_t(kind)}, now > EMPTY_KEPT_MS ? now - EMPTY_KEPT_MS : 0, stay, 1);
        if (n == 0) continue;
        if (gave == 0)
            log(Level::Info, TARGET, "the PC has little memory left: empty heaps in it go back, all but one of a kind");
        gave += bytes;
        // (Else ahead_make would take it for a heap made for nothing and make
        // none of the kind for HOLD_S.)
        std::lock_guard hold(g_last_ahead_lock);
        g_last_ahead[size_t(kind)] = {};
    }
}

// Hollow caves over river, dug for shape stones: filled in one by one when fire spirit has had room this long. And what
// crossed river each way is told, no more than twice a minute, and only when somebody crossed.
constexpr uint64_t RIVER_DRY_MS = 30'000, RIVER_TOLD_MS = 30'000;
void river_look() {
    const uint64_t now = ms_now();
    static uint64_t roomy_since = 0, told = 0, seen[4] = {};
    if (!far_geometry() || !may_keep_ready(heap_bytes(CARD_GEOMETRY))) {
        roomy_since = 0;
    } else if (roomy_since == 0) {
        roomy_since = std::max<uint64_t>(now, 1);
    } else if (now - roomy_since >= RIVER_DRY_MS) {
        release_empty({PC_GEOMETRY}, now > EMPTY_KEPT_MS ? now - EMPTY_KEPT_MS : 0, 0, 1);
    }
    if (now < told + RIVER_TOLD_MS) return;
    // Caves dug while hunter stood there: how many, how long.
    const auto stood = [](size_t kind) {
        uint64_t n = 0, ns = 0;
        for (const size_t i : {A_FRAME, A_TITLE, A_LAYER}) {
            n += g_ahead_counts[1][kind][i].load(std::memory_order_relaxed);
            ns += g_ahead_counts[1][kind][i + 1].load(std::memory_order_relaxed);
        }
        return std::pair{n, double(ns) / 1e6};
    };
    const auto [here, here_ms] = stood(CARD_GEOMETRY);
    const auto [over, over_ms] = stood(PC_GEOMETRY);
    const uint64_t is[4] = {g_far_pieces[0].load(std::memory_order_relaxed), g_far_home[0].load(std::memory_order_relaxed),
                            g_far_shut.load(std::memory_order_relaxed), here + over};
    if (std::equal(is, is + 4, seen)) return;
    std::copy(is, is + 4, seen);
    told = now;
    logf(Level::Info, CAVES_TOLD,
         "streamed geometry on a full card: laid in the PC's memory since the start {} pieces "
         "({} MB), brought back to the card {} ({} MB), there now {} ({} MB); left on the card as the PC was short of memory {}; heaps for it made while a thread waited: on "
         "the card {} ({:.1f} ms), in the PC's memory {} ({:.1f} ms)",
         is[0], g_far_pieces[1].load(std::memory_order_relaxed) >> 20, is[1],
         g_far_home[1].load(std::memory_order_relaxed) >> 20, g_far_now[0].load(std::memory_order_relaxed),
         g_far_now[1].load(std::memory_order_relaxed) >> 20, is[2], here, here_ms, over, over_ms);
}

// (How hollow caves stand, clan by clan: twice a hundred breaths.)
void hollow_line() {
    static uint64_t next = GetTickCount64() + 30'000;
    if (GetTickCount64() < next) return;
    next = GetTickCount64() + 30'000;
    uint64_t k[7][3];
    vicious_gpu_heaps_kinds(k);
    const size_t card = size_t(HeapKind::Card);
    logf(Level::Info, CAVES_TOLD, "card heaps, MB free of MB held: buffers {} of {} in {}, ray tracing {} of {} in {}, streamed geometry {} of {} in {}",
         k[card][2] >> 20, k[card][1] >> 20, k[card][0], k[CARD_RT][2] >> 20, k[CARD_RT][1] >> 20, k[CARD_RT][0],
         k[CARD_GEOMETRY][2] >> 20, k[CARD_GEOMETRY][1] >> 20, k[CARD_GEOMETRY][0]);
}

void ahead_worker() {
    t_ahead_worker = true;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    core::on_no_memory(&say_almost_out);
    upload_prestock();
    auto last = std::chrono::steady_clock::now();
    uint64_t last_cut[KINDS] = {};
    for (;;) {
        std::vector<std::function<void()>> left;
        {
            std::unique_lock woken(g_wake_lock);
            if (!g_woken) g_wake.wait_for(woken, std::chrono::milliseconds(100));
            g_woken = false;
            left.swap(g_left);
        }
        let_go_now();
        for (const auto& f : left) f();
        trim_look();
        ram_look();
        river_look();
        hollow_line();
        auto now = std::chrono::steady_clock::now();
        double dt = std::max(std::chrono::duration<double>(now - last).count(), 0.01);
        last = now;
        for (size_t k = 0; k < KINDS; k++) {
            uint64_t cut = g_cut[k].load(std::memory_order_relaxed);
            uint64_t now_rate = uint64_t(double(cut > last_cut[k] ? cut - last_cut[k] : 0) / dt);
            last_cut[k] = cut;
            uint64_t r = g_rate[k].load(std::memory_order_relaxed);
            r = std::max(now_rate, r - r / 10);
            g_rate[k].store(r, std::memory_order_relaxed);
            raise_to(g_rate_peak[k], r);
        }
        for (size_t kind = 0; kind < KINDS; kind++) {
            if (!dug_ahead(kind)) continue;
            bool asked = g_want[kind].exchange(false, std::memory_order_relaxed);
            // (Caves over river only when one asks for them: one stone that crossed is no reason to dig forever.)
            bool used = kind != PC_GEOMETRY && g_cut[kind].load(std::memory_order_relaxed) != 0;
            if (asked || used)
                for (int i = 0; i < 2; i++)
                    if (!ahead_make(kind)) break;
        }
    }
}

#ifdef VICIOUS_DIAGNOSTICS
void ahead_exit() { ahead_line(true); }
#endif

uint8_t ahead_mode() {
    static const uint8_t m = [] {
        const std::string v = core::trimmed(env("VICIOUS_HEAP_AHEAD"));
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
            logf(Level::Info, TARGET, "VICIOUS_HEAP_AHEAD={}: makes of heaps of placed buffers counted by kind and thread{}",
                 mode == 1 ? "report" : "1", more);
#ifdef VICIOUS_DIAGNOSTICS
            on_exit(ahead_exit);
#endif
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

// (Tally sticks of hole digger: counted build tells them, hunters' own build has no ear for them.)
#ifdef VICIOUS_DIAGNOSTICS
void ahead_line(bool exit) {
    size_t w = exit ? 1 : 0;
    auto get = [&](std::atomic<uint64_t>& a) {
        return exit ? a.load(std::memory_order_relaxed) : a.exchange(0, std::memory_order_relaxed);
    };
    static const char* const NAMES[KINDS] = {"card", "upload", "read-back", "shared", "ray tracing", "streamed geometry",
                                             "streamed geometry in the PC's memory"};
    uint64_t idle_now[KINDS] = {};
    {
        std::lock_guard pools(g_pools_lock);
        for (size_t k = 0; k < KINDS; k++)
            for (auto& h : g_pools[k].heaps)
                if (h) idle_now[k] += h->free_bytes;
    }
    for (size_t k = 0; k < KINDS; k++) raise_to(g_idle_max[k], idle_now[k]);
    std::string parts;
    auto ms = [](uint64_t ns) { return double(ns) / 1e6; };
    auto mib = [](uint64_t b) { return double(b) / 1048576.0; };
    for (size_t k = 0; k < KINDS; k++) {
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
         "heap ahead (VICIOUS_HEAP_AHEAD={}) {}: {}; longest on demand {:.3f} ms; upload heaps stocked "
         "at start {} ({:.1f} ms), kept while held is at most {} MB; card near or over Windows' figure: "
         "worker looks that found it {}, empty card heaps released {}, card heaps not made "
         "ahead {}, now {}; pieces of streamed geometry laid in the PC's memory since the start {} ({} MB)",
         ahead_mode() == 2 ? "1" : "report", exit ? "at exit, the whole run" : "the last 5 s",
         parts.empty() ? std::string("none made") : parts, double(longest) / 1e6, g_prestock.load(std::memory_order_relaxed),
         double(g_prestock_ns.load(std::memory_order_relaxed)) / 1e6, upload_most() >> 20,
         get(g_trim[w][T_LOOKS]), get(g_trim[w][T_RELEASED]), get(g_trim[w][T_REFUSED]),
         g_card_near.load(std::memory_order_relaxed) ? "near or over" : "under",
         g_far_pieces[0].load(std::memory_order_relaxed), g_far_pieces[1].load(std::memory_order_relaxed) >> 20);
}
#endif

bool let_go_later(ID3D12Heap* heap, uint64_t bytes) {
    if (ahead_mode() != 2) return false;
    ahead_start();
    {
        std::lock_guard hold(g_wake_lock);
        g_going.emplace_back(heap, bytes);
        g_woken = true;
    }
    g_wake.notify_one();
    return true;
}

}  // namespace

bool ahead_leave(std::function<void()> f) {
    if (ahead_mode() != 2) return false;
    ahead_start();
    {
        std::lock_guard hold(g_wake_lock);
        g_left.push_back(std::move(f));
        g_woken = true;
    }
    g_wake.notify_one();
    return true;
}

uint64_t heaps_give_back() {
    return let_go_now() + release_empty({size_t(HeapKind::Card), size_t(HeapKind::Upload), size_t(HeapKind::ReadBack),
                          size_t(HeapKind::Shared), CARD_RT, CARD_GEOMETRY, PC_GEOMETRY},
                         UINT64_MAX)
        .second;
}

ID3D12Resource* heaps_buffer(ID3D12Device* device, HeapKind kind, Pool pool, uint64_t size, D3D12_RESOURCE_STATES state,
                             D3D12_RESOURCE_FLAGS flags) {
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
    static core::Tally tally;
    const auto from = core::Tally::Clock::now();
    Stall timed(STALL_PIECES_PLACED, len);
    HRESULT hr = device->CreatePlacedResource(took->heap, took->at, &desc, state, nullptr, IID_PPV_ARGS(&buffer));
    timed.end();
    tally.done(TARGET, "buffers made in heaps", from);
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
    // The buffer holds the piece from here; where it does not take it, both go.
    piece(pool, place_of_kind(size_t(kind)), len);
    auto* p = new Piece(pool, size_t(kind), took->number, took->at, len);
    const HRESULT held = buffer->SetPrivateDataInterface(KEY, p);
    if (FAILED(held)) {
        g_count[2].fetch_add(1, std::memory_order_relaxed);
        release(buffer);
    }
    p->Release();
    if (!buffer) return nullptr;
    g_count[0].fetch_add(1, std::memory_order_relaxed);
    return buffer;
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

void* vicious_gpu_heaps_tiles(void* device, size_t pool, uint64_t len) {
    size_t kind = size_t(HeapKind::Card);
    if (len == 0 || len % STEP != 0 || len > MOST) return nullptr;
    // Tiles of chunks that never move: ray tracing's and streamed geometry's
    // in heaps of their own (step 8.7s).
    if (own_heaps_on()) {
        if (Pool(pool) == Pool::RayTracing && len <= RT_HEAP && RT_HEAP % len == 0) kind = CARD_RT;
        else if (Pool(pool) == Pool::Geometry && len <= heap_bytes(CARD_GEOMETRY) && heap_bytes(CARD_GEOMETRY) % len == 0)
            kind = CARD_GEOMETRY;
    }
    std::optional<Took> took;
    // (Fire spirit full to teeth: room in caves that stand first, then over river, where caves wait dug. New cave on
    // fire spirit now pushes other hide out, and hunter stands for that long.)
    if (kind == CARD_GEOMETRY && far_geometry() && !may_keep_ready(heap_bytes(kind))) {
        took = take(static_cast<ID3D12Device*>(device), kind, len, false);
        if (!took) {
            // (PC short of cave too: only room in caves that stand over there, no new one.)
            const bool wet = vicious_gpu_ram_left(heap_bytes(PC_GEOMETRY)) == 0;
            took = take(static_cast<ID3D12Device*>(device), PC_GEOMETRY, len, !wet);
            if (took) {
                kind = PC_GEOMETRY;
                g_far_pieces[0].fetch_add(1, std::memory_order_relaxed);
                g_far_pieces[1].fetch_add(len, std::memory_order_relaxed);
                g_far_now[0].fetch_add(1, std::memory_order_relaxed);
                g_far_now[1].fetch_add(len, std::memory_order_relaxed);
            } else if (wet) {
                g_far_shut.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
    if (!took) took = take(static_cast<ID3D12Device*>(device), kind, len);
    if (!took) return nullptr;
    piece(Pool(pool), place_of_kind(kind), len);
    return new Tiles{took->heap, took->number, took->at, len, kind, Pool(pool)};
}

void vicious_gpu_heaps_kinds(uint64_t out[7][3]) {
    static_assert(KINDS == 7, "gpumem.h's kinds");
    std::lock_guard pools(g_pools_lock);
    for (size_t k = 0; k < KINDS; ++k) {
        out[k][0] = out[k][1] = out[k][2] = 0;
        for (auto& h : g_pools[k].heaps)
            if (h) out[k][0]++, out[k][1] += h->size, out[k][2] += h->free_bytes;
    }
}

void* vicious_gpu_heaps_tiles_heap(const void* tiles) { return static_cast<const Tiles*>(tiles)->heap; }

int32_t vicious_gpu_heaps_tiles_far(const void* tiles) { return static_cast<const Tiles*>(tiles)->kind == PC_GEOMETRY ? 1 : 0; }

// Bed on fire spirit for shape stone that sleeps over river: only in caves that stand. No bed: digger is asked for one
// more cave, when it fits under what fire spirit may eat, and this hunter walks on.
void* vicious_gpu_heaps_tiles_home(void* device, uint64_t len) {
    const uint64_t cave = heap_bytes(CARD_GEOMETRY);
    if (len == 0 || len % STEP != 0 || len > cave || cave % len != 0) return nullptr;
    const bool room = may_grow(cave);
    // (No digger awake: this hunter digs.)
    auto took = take(static_cast<ID3D12Device*>(device), CARD_GEOMETRY, len, room && ahead_mode() != 2);
    if (!took) {
        if (room) ahead_want(CARD_GEOMETRY);
        return nullptr;
    }
    piece(Pool::Geometry, place_of_kind(CARD_GEOMETRY), len);
    return new Tiles{took->heap, took->number, took->at, len, CARD_GEOMETRY, Pool::Geometry};
}

void vicious_gpu_heaps_far_home(uint64_t pieces, uint64_t bytes) {
    g_far_home[0].fetch_add(pieces, std::memory_order_relaxed);
    g_far_home[1].fetch_add(bytes, std::memory_order_relaxed);
}

uint64_t vicious_gpu_heaps_far_waiting(void) {
    return !far_geometry() ? 0 : g_far_now[1].load(std::memory_order_relaxed);
}

// (No more than four caves of them at a time: hides kept for later make room for that much.)
uint64_t vicious_gpu_heaps_far_asks(void) { return std::min<uint64_t>(vicious_gpu_heaps_far_waiting(), 64ull << 20); }

void vicious_gpu_heaps_tiles_structures(void* device, const void* tiles) {
    const auto* t = static_cast<const Tiles*>(tiles);
    structures_resident(static_cast<ID3D12Device*>(device), t->kind, t->number, t->heap);
}
uint64_t vicious_gpu_heaps_tiles_at(const void* tiles) { return static_cast<const Tiles*>(tiles)->at; }

void vicious_gpu_heaps_tiles_drop(void* tiles) {
    auto* t = static_cast<Tiles*>(tiles);
    piece_back(t->pool, place_of_kind(t->kind), t->len);
    if (t->kind == PC_GEOMETRY) {
        g_far_now[0].fetch_sub(1, std::memory_order_relaxed);
        g_far_now[1].fetch_sub(t->len, std::memory_order_relaxed);
    }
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

void vicious_gpu_heaps_ahead_report(void) {
#ifdef VICIOUS_DIAGNOSTICS
    if (ahead_mode() != 0) ahead_line(false);
#endif
}

}  // extern "C"
