// Host copies of memory the GPU owns (shadow_owned_copy), placed in heaps
// shared by many (`VICIOUS_OWNED_SLABS`, on unless 0), after the title's
// alias pool and the copy slabs' standing card pieces, before a committed
// buffer of its own.
//
// A committed buffer is a call into the kernel, 1 to 3 ms on the render
// thread that binds the view asking for it; a frame reset makes hundreds of
// them in one frame and the world's entry thousands. Placing a buffer in a
// heap made already takes microseconds. The copy slabs' stock covers most
// small copies; what it misses (a class's stock run dry, a window's copy)
// lands here instead of the kernel.
//
// A copy goes at the next free offset of the heap made last, and a range is
// never placed twice: a heap is zeroed when it is made (no
// CREATE_NOT_ZEROED), so a copy starts zeroed, as a committed buffer did.
// When a copy does not fit, a new heap is made and the last one is let go:
// each placed buffer holds its heap (poolheap_hold), so a heap goes with the
// last copy in it, once the card is done with that copy. A copy larger than
// LARGEST is committed as before, and so is one whose heap or placement the
// host refuses, or whose heap the card's memory target refuses.
//
// What heaps keep: a copy that lives on keeps its whole heap, with the ranges
// of copies gone before it. So the bytes of the copies alive and of the
// heaps they keep are counted, and a heap is made only while the heaps kept,
// with it, stay within twice the copies alive and SLACK. Past that a copy is
// committed on its own until copies are let go.
//
// Reuse (step 8.7s, VICIOUS_COPY_SLAB_REUSE, on unless 0): bump-only heaps
// strand the ranges of copies gone while one copy lives on (51 MiB alive in
// 144 MiB of heaps on an 8 GB card). With it a copy takes a range of a heap
// of 4 MiB (8 MiB on a card Windows gives 10 GiB or more), and the range goes
// back to its heap when the copy's buffer is destroyed (a tag kept in the
// buffer's private data: no list, view or retire holds it any more) and the
// submissions sent by then have finished. A range given back is free again
// for the next copy that fits, the best-filled heap first; it starts zeroed
// as a committed buffer did, by a copy from a standing zeroed buffer on the
// copy queue ahead of the next submission's lists (ownedslab_take_zeros);
// never-used ranges are zero from the heap's making. A heap with no copy in
// it goes when another empty one is kept, when the card is over Windows'
// figure, or after 10 s.
//
// Pages (VICIOUS_TIGHT_ALIGNMENT, on unless 0): D3D12 places a buffer on
// 64 KiB, so a copy of a few KiB took a whole 64 KiB range. Where the device
// takes tight alignment (feature tier 1 or more, and every buffer from 4 KiB
// to 60 KiB wide asks for an alignment that divides 4 KiB and no bytes past
// its width), a copy whose title bytes and 4 KiB more fit under 64 KiB is a
// buffer of that size on 4 KiB, placed on 4 KiB in heaps of page ranges of
// their own; larger copies stay on 64 KiB in the other heaps. The 4 KiB more
// is the room a typed view may reach past its last element (host_views'
// VIEW_SLACK). A page heap leaves its last 64 KiB unused: a constant buffer
// view reaches up to 64 KiB from where it starts, so one in the last page
// range stays inside the heap.

#include "gpu/mirror/shadow.h"

#include <algorithm>
#include <map>
#include <vector>

#include "core/steps.h"

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::ownedslab";
// The host memory pool the heaps are counted in (hostmem: copies).
constexpr size_t POOL_COPIES = 2;

// The bytes of a heap.
constexpr uint64_t HEAP = 16ull << 20;
// The largest copy placed: one heap holds 16 of them at least.
constexpr uint64_t LARGEST = 1ull << 20;
// A buffer's placement alignment.
constexpr uint64_t ALIGN = 1ull << 16;
// What the heaps kept may hold past twice the copies alive.
constexpr uint64_t SLACK = 64ull << 20;
// On a card whose budget is under TIGHT_UNDER (an 8 GB card), so that fewer
// heaps are kept for copies gone when the card's memory is short
// (VICIOUS_OWNED_TIGHT=0: SLACK on every card).
constexpr uint64_t TIGHT_SLACK = 16ull << 20;
constexpr uint64_t TIGHT_UNDER = 10ull << 30;

static_assert(LARGEST <= HEAP / 16);

// A page: the place and size step of copies on pages.
constexpr uint64_t PAGE = 4ull << 10;
// The room past a copy's title bytes on pages: host_views' VIEW_SLACK.
constexpr uint64_t VIEW_ROOM = 4ull << 10;
// What a constant buffer view may reach from its start: a page heap's tail
// kept unused.
constexpr uint64_t VIEW_REACH = 64ull << 10;

std::atomic<uint64_t> LIVE{0}, KEPT{0};
std::atomic<uint64_t> PLACED{0}, HEAPS_MADE{0}, PAST_BOUND{0}, REFUSED{0};

uint64_t round_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

// A heap's share of the bytes kept, given back when the last copy in it and
// its turn as the heap placed in are over.
struct Book {
    ~Book() { KEPT.fetch_sub(HEAP, std::memory_order_relaxed); }
};

// A copy's place: kept with the copy, it counts the copy's bytes alive and
// its heap kept until the copy is let go.
struct Place {
    std::shared_ptr<Book> book;
    uint64_t bytes = 0;
    ~Place() { LIVE.fetch_sub(bytes, std::memory_order_relaxed); }
};

// Where in a heap whose next free offset is `next` a buffer of `bytes`
// (64 KiB rounded) goes; nothing if it does not fit.
std::optional<std::pair<uint64_t, uint64_t>> fit(uint64_t next, uint64_t bytes) {
    const uint64_t at = round_up(next, ALIGN);
    if (at > HEAP || bytes > HEAP - at) return std::nullopt;
    return std::pair{at, at + bytes};
}

// SLACK, or TIGHT_SLACK on a card whose budget is under TIGHT_UNDER (known
// once the card's figures are).
uint64_t slack() {
    static std::atomic<int> tight{-1};
    int t = tight.load(std::memory_order_relaxed);
    if (t < 0) {
        vicious_gpu_figures f{};
        if (vicious_gpu_cardmem_figures(&f) == 0) return SLACK;
        const bool tight_on = env("VICIOUS_OWNED_TIGHT") != "0";
        t = tight_on && f.budget < TIGHT_UNDER ? 1 : 0;
        tight.store(t, std::memory_order_relaxed);
        logf(Level::Info, TARGET, "host copies of memory the GPU owns: heaps kept within twice the copies alive and {} MiB "
             "(budget {} MB; VICIOUS_OWNED_TIGHT on={}: {} MiB under {} GB)", (t ? TIGHT_SLACK : SLACK) >> 20,
             f.budget >> 20, tight_on, TIGHT_SLACK >> 20, TIGHT_UNDER >> 30);
    }
    return t ? TIGHT_SLACK : SLACK;
}

// Whether one more heap may be made for a copy of `bytes`.
bool may_grow(uint64_t bytes) {
    const uint64_t live = LIVE.load(std::memory_order_relaxed);
    const uint64_t kept = KEPT.load(std::memory_order_relaxed);
    return kept + HEAP <= (live + bytes) * 2 + slack();
}

struct Now {
    Com<ID3D12Heap> heap;
    uint64_t next = 0;
    std::shared_ptr<Book> book;
};

std::mutex LOCK;
std::optional<Now> NOW;

bool on() {
    static const bool yes = [] {
        std::string v = env("VICIOUS_OWNED_SLABS");
        std::erase_if(v, [](unsigned char c) { return std::isspace(c) != 0; });
        const bool y = v != "0";
        logf(Level::Info, TARGET,
             "host copies of memory the GPU owns placed in shared heaps of {} MiB, each copy up to {} KiB, the heaps "
             "kept within twice the copies alive and {} MiB (VICIOUS_OWNED_SLABS) on={}",
             HEAP >> 20, LARGEST >> 10, SLACK >> 20, y);
        return y;
    }();
    return yes;
}

Com<ID3D12Heap> make() {
    ID3D12Device* device = host_device();
    if (!device) return {};
    if (!vicious_gpu_cardmem_may_grow(HEAP)) {
        REFUSED.fetch_add(1, std::memory_order_relaxed);
        return {};
    }
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = HEAP;
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    desc.Alignment = 0;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    ID3D12Heap* raw = nullptr;
    const HRESULT hr = device->CreateHeap(&desc, IID_PPV_ARGS(&raw));
    if (FAILED(hr) || !raw) {
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET,
                 "host copies: no heap to place them in: each is made on its own (said once) error={:#010x}",
                 uint32_t(hr));
        });
        return {};
    }
    Com<ID3D12Heap> heap(raw);
    const std::string text = "host copies of memory the GPU owns";
    vicious_gpu_name(heap.get(), text.data(), text.size());
    vicious_gpu_hostmem_heap(POOL_COPIES, heap.get());
    HEAPS_MADE.fetch_add(1, std::memory_order_relaxed);
    logf(Level::Debug, TARGET, "host copies: a heap made for copies of memory the GPU owns (alive {} MiB, kept {} MiB)",
         LIVE.load(std::memory_order_relaxed) >> 20, (KEPT.load(std::memory_order_relaxed) + HEAP) >> 20);
    return heap;
}

// ---- reuse (step 8.7s) ----

std::atomic<uint64_t> REUSED{0}, ZEROS_SENT{0}, ZERO_BYTES{0}, HEAPS_GONE{0}, ON_PAGES{0}, PAGE_BYTES_SAVED{0};

bool card_tight() {
    vicious_gpu_figures f{};
    return vicious_gpu_cardmem_figures(&f) != 0 && f.budget < TIGHT_UNDER;
}

bool over_figure() {
    vicious_gpu_figures f{};
    return vicious_gpu_cardmem_figures(&f) != 0 && f.budget != 0 && f.used > f.budget;
}

bool reuse_on() {
    static const bool reuse =
        on() && vicious::core::step_on("8.7s", "VICIOUS_COPY_SLAB_REUSE",
                                       "host copies' heap ranges reused once their copy is gone, zeroed on the copy queue");
    return reuse;
}

struct ReuseHeap {
    uint64_t id = 0;
    Com<ID3D12Heap> heap;
    uint64_t size = 0;      // the bytes copies may take
    uint64_t capacity = 0;  // the heap's bytes (a page heap's last 64 KiB unused)
    bool pages = false;     // copies on pages, made with tight alignment
    uint64_t zeroed_hwm = 0;  // below it every range was used once
    std::map<uint64_t, uint64_t> free;  // used once and given back: offset -> length
    uint64_t live = 0;
    uint64_t free_bytes = 0;
    uint64_t empty_since_ms = 0;  // 0: a copy lives in it
    bool empty() const { return live == 0; }

    std::optional<uint64_t> candidate(uint64_t bytes) const {
        if (size - zeroed_hwm >= bytes) return zeroed_hwm;
        for (const auto& [at, len] : free)
            if (len >= bytes) return at;
        return std::nullopt;
    }
    // Whether the range taken needs zeroing.
    bool take(uint64_t at, uint64_t bytes) {
        const bool needs_zero = at < zeroed_hwm;
        if (needs_zero) {
            const auto it = free.find(at);
            const uint64_t len = it->second;
            free.erase(it);
            if (len > bytes) free.emplace(at + bytes, len - bytes);
        } else {
            zeroed_hwm += bytes;
        }
        empty_since_ms = 0;
        live += bytes;
        free_bytes -= bytes;
        return needs_zero;
    }
    void give(uint64_t at, uint64_t bytes) {
        uint64_t len = bytes;
        auto next = free.lower_bound(at);
        if (next != free.begin()) {
            auto prev = std::prev(next);
            if (prev->first + prev->second == at) {
                at = prev->first;
                len += prev->second;
                free.erase(prev);
            }
        }
        if (auto after = free.find(at + len); after != free.end()) {
            len += after->second;
            free.erase(after);
        }
        free.emplace(at, len);
        live -= bytes;
        free_bytes += bytes;
        if (live == 0) empty_since_ms = std::max<uint64_t>(1, uint64_t(GetTickCount64()));
    }
};

std::mutex REUSE_LOCK;
std::vector<ReuseHeap> REUSE_HEAPS;
uint64_t NEXT_HEAP_ID = 1;

// A range given back (under REUSE_LOCK); the heaps let go come back to be
// dropped outside the lock.
void give_range(uint64_t heap_id, uint64_t at, uint64_t bytes, std::vector<Com<ID3D12Heap>>& gone) {
    const auto it = std::find_if(REUSE_HEAPS.begin(), REUSE_HEAPS.end(), [&](const ReuseHeap& h) { return h.id == heap_id; });
    if (it == REUSE_HEAPS.end()) return;
    it->give(at, bytes);
    LIVE.fetch_sub(bytes, std::memory_order_relaxed);
    if (!it->empty()) return;
    const bool pages = it->pages;
    const bool other_empty = std::any_of(REUSE_HEAPS.begin(), REUSE_HEAPS.end(), [&](const ReuseHeap& h) {
        return h.id != heap_id && h.pages == pages && h.empty();
    });
    if (other_empty || over_figure()) {
        gone.push_back(std::move(it->heap));
        KEPT.fetch_sub(it->capacity, std::memory_order_relaxed);
        HEAPS_GONE.fetch_add(1, std::memory_order_relaxed);
        REUSE_HEAPS.erase(it);
    }
}

// The range a copy's buffer holds, given back once the buffer is destroyed
// and the submissions sent by then have finished.
struct SlabRange {
    uint64_t heap_id = 0;
    uint64_t at = 0;
    uint64_t bytes = 0;
};

void range_back(void* ctx) {
    std::unique_ptr<SlabRange> r(static_cast<SlabRange*>(ctx));
    std::vector<Com<ID3D12Heap>> gone;
    {
        std::lock_guard g(REUSE_LOCK);
        give_range(r->heap_id, r->at, r->bytes, gone);
    }
}

// The tag kept in the buffer's private data: its last release (the buffer
// destroyed) gives the range back through the host's retire.
struct RangeTag final : IUnknown {
    std::atomic<ULONG> refs{1};
    SlabRange range;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown)) {
            AddRef();
            *out = static_cast<IUnknown*>(this);
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return refs.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (left == 0) {
            auto* r = new SlabRange(range);
            delete this;
            vicious_gpu_retire_with(range_back, r);
        }
        return left;
    }
};

// {5a916b22-1939-4f86-a8da-561be265cd85}: the range tag's private data key.
constexpr GUID RANGE_TAG = {0x5a916b22, 0x1939, 0x4f86, {0xa8, 0xda, 0x56, 0x1b, 0xe2, 0x65, 0xcd, 0x85}};

// The zero fills waiting for the next submission, and the standing zeroed
// buffer they copy from (a committed buffer starts zeroed; nothing writes it).
std::mutex ZERO_LOCK;
std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> ZEROS;
std::atomic<bool> ZEROS_WAITING{false};

ID3D12Resource* zero_source() {
    static ID3D12Resource* const source = [] {
        auto* r = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer(POOL_COPIES, LARGEST));
        if (r) {
            const std::string text = "zeros for reused host copies";
            vicious_gpu_name(r, text.data(), text.size());
        }
        return r;
    }();
    return source;
}

Com<ID3D12Heap> make_sized(uint64_t capacity) {
    ID3D12Device* device = host_device();
    if (!device) return {};
    if (!vicious_gpu_cardmem_may_grow(capacity)) {
        REFUSED.fetch_add(1, std::memory_order_relaxed);
        return {};
    }
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = capacity;
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    ID3D12Heap* raw = nullptr;
    if (FAILED(device->CreateHeap(&desc, IID_PPV_ARGS(&raw))) || !raw) return {};
    Com<ID3D12Heap> heap(raw);
    const std::string text = "host copies of memory the GPU owns (ranges reused)";
    vicious_gpu_name(heap.get(), text.data(), text.size());
    vicious_gpu_hostmem_heap(POOL_COPIES, heap.get());
    HEAPS_MADE.fetch_add(1, std::memory_order_relaxed);
    return heap;
}

// Whether the device places buffers under 64 KiB on pages: asked once the
// device is there (VICIOUS_TIGHT_ALIGNMENT, on unless 0).
bool tight_on() {
    static std::atomic<int> state{-1};
    const int s = state.load(std::memory_order_acquire);
    if (s >= 0) return s != 0;
    ID3D12Device* device = host_device();
    if (!device) return false;
    static std::once_flag asked;
    std::call_once(asked, [&] {
        const bool wanted = env("VICIOUS_TIGHT_ALIGNMENT") != "0";
        // D3D12_FEATURE_D3D12_TIGHT_ALIGNMENT and its one-word tier, and
        // D3D12_RESOURCE_FLAG_USE_TIGHT_ALIGNMENT: newer than the Windows
        // SDK's headers, taken by the runtime shipped beside the executable.
        constexpr auto FEATURE_TIGHT_ALIGNMENT = D3D12_FEATURE(54);
        constexpr auto USE_TIGHT_ALIGNMENT = D3D12_RESOURCE_FLAGS(0x400);
        uint32_t tier = 0;
        const bool supported =
            wanted && SUCCEEDED(device->CheckFeatureSupport(FEATURE_TIGHT_ALIGNMENT, &tier, sizeof tier)) && tier >= 1;
        // The tier says the flag is taken, not what it gives: every width a
        // page range holds must ask for a place on 4 KiB and no more bytes.
        uint64_t align = 0, over = 0;
        if (supported) {
            for (uint64_t width = PAGE; width < ALIGN; width += PAGE) {
                D3D12_RESOURCE_DESC d{};
                d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                d.Width = width;
                d.Height = 1;
                d.DepthOrArraySize = 1;
                d.MipLevels = 1;
                d.SampleDesc.Count = 1;
                d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | USE_TIGHT_ALIGNMENT;
                const D3D12_RESOURCE_ALLOCATION_INFO info = device->GetResourceAllocationInfo(0, 1, &d);
                align = std::max<uint64_t>(align, info.Alignment);
                if (info.SizeInBytes == UINT64_MAX) over = UINT64_MAX;
                else over = std::max<uint64_t>(over, info.SizeInBytes > width ? info.SizeInBytes - width : 0);
            }
        }
        const bool on = supported && align != 0 && PAGE % align == 0 && over == 0;
        logf(Level::Info, TARGET,
             "host copies of memory the GPU owns: under 64 KiB placed on 4 KiB with tight alignment "
             "(VICIOUS_TIGHT_ALIGNMENT) on={} wanted={} tier={} alignment={} bytes past the width={}",
             on, wanted, tier, align, over);
        state.store(on ? 1 : 0, std::memory_order_release);
    });
    return state.load(std::memory_order_acquire) == 1;
}

std::optional<OwnedPlace> reuse_place(uint64_t size) {
    // A size off 64 KiB is a copy on pages (ownedslab_grain).
    const bool pages = size % ALIGN != 0;
    const uint64_t bytes = pages ? round_up(size, PAGE) : round_up(size, ALIGN);
    if (!zero_source()) return std::nullopt;
    const uint64_t capacity = card_tight() ? (4ull << 20) : (8ull << 20);
    const auto place = [&]() -> std::optional<OwnedPlace> {
        ReuseHeap* best = nullptr;
        uint64_t at = 0;
        for (auto& h : REUSE_HEAPS) {
            if (h.pages != pages) continue;
            if (h.free_bytes < bytes || (best && h.free_bytes >= best->free_bytes)) continue;
            if (const auto c = h.candidate(bytes)) {
                best = &h;
                at = *c;
            }
        }
        if (!best) return std::nullopt;
        OwnedPlace out;
        out.needs_zero = best->take(at, bytes);
        out.heap = best->heap;
        out.offset = at;
        out.heap_id = best->id;
        out.bytes = bytes;
        out.pages = pages;
        LIVE.fetch_add(bytes, std::memory_order_relaxed);
        PLACED.fetch_add(1, std::memory_order_relaxed);
        if (out.needs_zero) REUSED.fetch_add(1, std::memory_order_relaxed);
        if (pages) {
            ON_PAGES.fetch_add(1, std::memory_order_relaxed);
            PAGE_BYTES_SAVED.fetch_add(ALIGN - bytes, std::memory_order_relaxed);
        }
        return out;
    };
    std::unique_lock g(REUSE_LOCK);
    if (auto hit = place()) return hit;
    if (!may_grow(bytes)) {
        PAST_BOUND.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    g.unlock();
    Com<ID3D12Heap> heap = make_sized(capacity);
    if (!heap) return std::nullopt;
    g.lock();
    if (auto hit = place()) return hit;  // another thread's heap fits it (this one dropped)
    KEPT.fetch_add(capacity, std::memory_order_relaxed);
    ReuseHeap h;
    h.id = NEXT_HEAP_ID++;
    h.heap = std::move(heap);
    h.capacity = capacity;
    h.pages = pages;
    h.size = pages ? capacity - VIEW_REACH : capacity;
    h.free_bytes = h.size;
    REUSE_HEAPS.push_back(std::move(h));
    return place();
}

}  // namespace

uint64_t ownedslab_grain(uint64_t len) {
    const uint64_t on_64k = round_up(len, ALIGN);
    if (len == 0 || !on() || !reuse_on() || !tight_on()) return on_64k;
    const uint64_t paged = round_up(len + VIEW_ROOM, PAGE);
    return paged < ALIGN ? paged : on_64k;
}

bool ownedslab_bind(OwnedPlace& placed, ID3D12Resource* buffer) {
    if (placed.heap_id == 0) return true;  // bump placement: the copy keeps its place
    auto* tag = new RangeTag;
    tag->range = SlabRange{placed.heap_id, placed.offset, placed.bytes};
    const HRESULT hr = buffer->SetPrivateDataInterface(RANGE_TAG, tag);
    // The buffer's private data holds the tag now; refused, this release was
    // its last and gave the range back (after the submissions sent).
    tag->Release();
    placed.heap_id = 0;
    if (FAILED(hr)) return false;
    if (placed.needs_zero) {
        buffer->AddRef();
        std::lock_guard g(ZERO_LOCK);
        ZEROS.emplace_back(Com<ID3D12Resource>(buffer), placed.bytes);
        ZEROS_WAITING.store(true, std::memory_order_release);
    }
    return true;
}

void ownedslab_unplace(OwnedPlace& placed) {
    if (placed.heap_id == 0) return;
    std::vector<Com<ID3D12Heap>> gone;
    {
        std::lock_guard g(REUSE_LOCK);
        give_range(placed.heap_id, placed.offset, placed.bytes, gone);
    }
    placed.heap_id = 0;
}

bool ownedslab_zeros_waiting() { return ZEROS_WAITING.load(std::memory_order_acquire); }

std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> ownedslab_take_zeros(ID3D12Resource** source) {
    std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> out;
    {
        std::lock_guard g(ZERO_LOCK);
        ZEROS_WAITING.store(false, std::memory_order_release);
        out.swap(ZEROS);
    }
    *source = zero_source();
    ZEROS_SENT.fetch_add(out.size(), std::memory_order_relaxed);
    for (const auto& z : out) ZERO_BYTES.fetch_add(z.second, std::memory_order_relaxed);
    return out;
}

// VICIOUS_SLAB_MAKE_UNLOCKED (on unless `0`): a new heap is made with the
// lock let go, so a placement that fits in the heap placed in does not wait
// for the driver's heap creation.
static bool make_unlocked() {
    static const bool on = [] {
        const bool v = env("VICIOUS_SLAB_MAKE_UNLOCKED") != "0";
        logf(Level::Info, TARGET,
             "host copies: a shared heap is made outside the lock (VICIOUS_SLAB_MAKE_UNLOCKED) on={}", v);
        return v;
    }();
    return on;
}

// VICIOUS_RELEASE_AFTER_LOCKS (on unless `0`): the heap let go for a new one
// is dropped after the lock: it can be its last reference, whose release
// waits in the driver while other placements wait on the lock.
static bool drop_after_lock() {
    static const bool on = [] {
        const bool v = env("VICIOUS_RELEASE_AFTER_LOCKS") != "0";
        logf(Level::Info, TARGET,
             "host copies: a shared heap let go is dropped after the lock, not under it (VICIOUS_RELEASE_AFTER_LOCKS) "
             "on={}",
             v);
        return v;
    }();
    return on;
}

std::optional<OwnedPlace> ownedslab_place(uint64_t size) {
    if (size == 0 || size > LARGEST || !on()) return std::nullopt;
    if (reuse_on()) return reuse_place(size);
    const uint64_t bytes = round_up(size, ALIGN);  // (ownedslab_grain gives pages only with reuse)
    // (Declared before the lock: dropped after it, VICIOUS_RELEASE_AFTER_LOCKS.)
    std::optional<Now> let_go, let_go_too;
    std::unique_lock g(LOCK);
    if (NOW) {
        if (const auto f = fit(NOW->next, bytes)) {
            NOW->next = f->second;
            LIVE.fetch_add(bytes, std::memory_order_relaxed);
            PLACED.fetch_add(1, std::memory_order_relaxed);
            auto place = std::make_shared<Place>();
            place->book = NOW->book;
            place->bytes = bytes;
            return OwnedPlace{NOW->heap, f->first, std::move(place)};
        }
    }
    // The last heap is let go here: the copies in it hold it.
    if (drop_after_lock()) let_go = std::move(NOW);
    NOW.reset();
    if (!may_grow(bytes)) {
        PAST_BOUND.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    Com<ID3D12Heap> heap;
    if (make_unlocked()) {
        // VICIOUS_SLAB_MAKE_UNLOCKED: the heap is made with the lock let go
        // (a driver call other placements need not wait for); one another
        // thread made meanwhile is let go for it (its copies hold it).
        g.unlock();
        heap = make();
        g.lock();
        if (NOW && drop_after_lock()) let_go_too = std::move(NOW);
        NOW.reset();
    } else {
        heap = make();
    }
    if (!heap) return std::nullopt;
    KEPT.fetch_add(HEAP, std::memory_order_relaxed);
    auto book = std::make_shared<Book>();
    LIVE.fetch_add(bytes, std::memory_order_relaxed);
    PLACED.fetch_add(1, std::memory_order_relaxed);
    auto place = std::make_shared<Place>();
    place->book = book;
    place->bytes = bytes;
    NOW = Now{heap, bytes, std::move(book)};
    return OwnedPlace{std::move(heap), 0, std::move(place)};
}

void ownedslab_line() {
    if (!on()) return;
    if (reuse_on()) {
        // Heaps with no copy in them for 10 s go.
        std::vector<Com<ID3D12Heap>> gone;
        {
            std::lock_guard g(REUSE_LOCK);
            const uint64_t now = GetTickCount64();
            for (size_t i = REUSE_HEAPS.size(); i-- > 0;) {
                const ReuseHeap& h = REUSE_HEAPS[i];
                if (!h.empty() || h.empty_since_ms == 0 || now < h.empty_since_ms + 10'000) continue;
                gone.push_back(REUSE_HEAPS[i].heap);
                KEPT.fetch_sub(h.capacity, std::memory_order_relaxed);
                HEAPS_GONE.fetch_add(1, std::memory_order_relaxed);
                REUSE_HEAPS.erase(REUSE_HEAPS.begin() + ptrdiff_t(i));
            }
        }
        static uint64_t last_reused = 0, last_zeros = 0, last_gone = 0, last_pages = 0;
        const uint64_t reused = REUSED.load(std::memory_order_relaxed), zeros = ZEROS_SENT.load(std::memory_order_relaxed);
        const uint64_t heaps_gone = HEAPS_GONE.load(std::memory_order_relaxed);
        const uint64_t pages = ON_PAGES.load(std::memory_order_relaxed);
        if (reused != last_reused || zeros != last_zeros || heaps_gone != last_gone || pages != last_pages)
            logf(Level::Info, TARGET,
                 "owned slabs, ranges reused (VICIOUS_COPY_SLAB_REUSE) the last 5 s: {} reused, {} zero fills sent "
                 "({:.1f} MiB since the start), {} empty heaps let go; on 4 KiB pages (VICIOUS_TIGHT_ALIGNMENT) {} "
                 "placed, {:.1f} MiB under 64 KiB ranges since the start",
                 reused - last_reused, zeros - last_zeros, double(ZERO_BYTES.load(std::memory_order_relaxed)) / 1048576.0,
                 heaps_gone - last_gone, pages - last_pages,
                 double(PAGE_BYTES_SAVED.load(std::memory_order_relaxed)) / 1048576.0);
        last_reused = reused;
        last_zeros = zeros;
        last_gone = heaps_gone;
        last_pages = pages;
    }
    static uint64_t last_placed = 0, last_heaps = 0, last_past = 0, last_refused = 0;
    const uint64_t placed = PLACED.load(std::memory_order_relaxed), heaps = HEAPS_MADE.load(std::memory_order_relaxed);
    const uint64_t past = PAST_BOUND.load(std::memory_order_relaxed), refused = REFUSED.load(std::memory_order_relaxed);
    if (placed == last_placed && heaps == last_heaps && past == last_past && refused == last_refused) return;
    logf(Level::Info, TARGET,
         "owned slabs (VICIOUS_OWNED_SLABS) the last 5 s: copies placed in shared heaps {}, heaps made {}; committed on "
         "their own: past the kept bound {}, the card's target refused a heap {}; now alive {} MiB in {} MiB of heaps",
         placed - last_placed, heaps - last_heaps, past - last_past, refused - last_refused,
         LIVE.load(std::memory_order_relaxed) >> 20, KEPT.load(std::memory_order_relaxed) >> 20);
    last_placed = placed;
    last_heaps = heaps;
    last_past = past;
    last_refused = refused;
}

}  // namespace vicious::gpu::mirror
