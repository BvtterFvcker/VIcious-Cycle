// Host copies of memory the GPU owns (shadow_owned_copy), placed in heaps
// shared by many, after the title's alias pool and the copy slabs' standing
// card pieces, before a committed buffer of its own.
//
// A committed buffer is a call into the kernel, 1 to 3 ms on the render
// thread that binds the view asking for it; a frame reset makes hundreds of
// them in one frame and the world's entry thousands. Placing a buffer in a
// heap made already takes microseconds. The copy slabs' stock covers most
// small copies; what it misses (a class's stock run dry, a window's copy)
// lands here instead of the kernel.
//
// A copy takes a range of a heap of 4 MiB (8 MiB on a card Windows gives
// 10 GiB or more), and the range goes back to its heap when the copy's buffer
// is destroyed (a tag kept in the buffer's private data: no list, view or
// retire holds it any more) and the submissions sent by then have finished. A
// range given back is free again for the next copy that fits, the best-filled
// heap first; it starts zeroed as a committed buffer does, by a copy from a
// standing zeroed buffer on the copy queue ahead of the next submission's
// lists (ownedslab_take_zeros); never-used ranges are zero from the heap's
// making (no CREATE_NOT_ZEROED). Each placed buffer holds its heap
// (poolheap_hold). A heap with no copy in it goes when another empty one is
// kept, when the card is over Windows' figure, or after 10 s. A copy larger
// than LARGEST is committed on its own, and so is one whose heap or placement
// the host refuses, or whose heap the card's memory target refuses.
//
// What heaps keep: a copy that lives on keeps its whole heap. So the bytes of
// the copies alive and of the heaps they keep are counted, and a heap is made
// only while the heaps kept, with it, stay within twice the copies alive and
// SLACK. Past that a copy is committed on its own until copies are let go.
//
// Pages: D3D12 places a buffer on 64 KiB, so a copy of a few KiB took a whole
// 64 KiB range. Where the device takes tight alignment (feature tier 1 or
// more, and every buffer from 4 KiB to 60 KiB wide asks for an alignment that
// divides 4 KiB and no bytes past its width), a copy whose title bytes and
// 4 KiB more fit under 64 KiB is a buffer of that size on 4 KiB, placed on
// 4 KiB in heaps of page ranges of their own; larger copies stay on 64 KiB in
// the other heaps. The 4 KiB more is the room a typed view may reach past its
// last element (host_views' VIEW_SLACK). A page heap leaves its last 64 KiB
// unused: a constant buffer view reaches up to 64 KiB from where it starts,
// so one in the last page range stays inside the heap.
#include "gpu/mirror/shadow.h"

#include "core/steps.h"
#include "gpu/memory/shared.h"

#include <algorithm>
#include <map>
#include <vector>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::ownedslab";
// The host memory pool the heaps are counted in (hostmem: copies).
constexpr size_t POOL_COPIES = 2;

// What one heap more counts for when it is asked whether it may be made.
constexpr uint64_t HEAP = 16ull << 20;
// The largest copy placed.
constexpr uint64_t LARGEST = 1ull << 20;
// A buffer's placement alignment.
constexpr uint64_t ALIGN = 1ull << 16;
// What the heaps kept may hold past twice the copies alive.
constexpr uint64_t SLACK = 64ull << 20;
// On a card whose budget is under TIGHT_UNDER (an 8 GB card), so that fewer
// heaps are kept for copies gone when the card's memory is short.
constexpr uint64_t TIGHT_SLACK = 16ull << 20;
constexpr uint64_t TIGHT_UNDER = 10ull << 30;

// Leaf: plant and bigness step of twins on leafs. (Finer step where fire pit plants on that one too.)
constexpr uint64_t PAGE = 4ull << 10, FINE = 256;
std::atomic<uint64_t> STEP{PAGE};
// (Less hollow room than this in all leaf caves of a kind: next one is dug by other hunter, before who paints needs it.)
constexpr uint64_t LEAVES_LOW = 1ull << 20;
bool small_first() {
    static const bool on = core::step_on("C6");
    return on;
}
// Room past twin's big beast pebbles on leafs: host_views' VIEW_SLACK.
constexpr uint64_t VIEW_ROOM = 4ull << 10;
// What a constant buffer view may reach from its start: a page heap's tail
// kept unused.
constexpr uint64_t VIEW_REACH = 64ull << 10;

std::atomic<uint64_t> LIVE{0}, KEPT{0};
std::atomic<uint64_t> PLACED{0}, HEAPS_MADE{0}, PAST_BOUND{0}, REFUSED{0};

uint64_t round_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

// SLACK, or TIGHT_SLACK on a card whose budget is under TIGHT_UNDER (known
// once the card's figures are).
uint64_t slack() {
    static std::atomic<int> tight{-1};
    int t = tight.load(std::memory_order_relaxed);
    if (t < 0) {
        vicious_gpu_figures f{};
        if (vicious_gpu_cardmem_figures(&f) == 0) return SLACK;
        t = f.budget < TIGHT_UNDER ? 1 : 0;
        tight.store(t, std::memory_order_relaxed);
        logf(Level::Info, TARGET, "host copies of memory the GPU owns: heaps kept within twice the copies alive and {} MiB "
             "(budget {} MB; {} MiB under {} GB)", (t ? TIGHT_SLACK : SLACK) >> 20, f.budget >> 20, TIGHT_SLACK >> 20,
             TIGHT_UNDER >> 30);
    }
    return t ? TIGHT_SLACK : SLACK;
}

// If so one more meat pile knapped for twin of `bytes`.
bool may_grow(uint64_t bytes, uint64_t capacity) {
    const uint64_t live = LIVE.load(std::memory_order_relaxed);
    const uint64_t kept = KEPT.load(std::memory_order_relaxed);
    return kept + (small_first() ? capacity : HEAP) <= (live + bytes) * 2 + slack();
}

std::atomic<uint64_t> REUSED{0}, ZEROS_SENT{0}, ZERO_BYTES{0}, HEAPS_GONE{0}, ON_PAGES{0}, PAGE_BYTES_SAVED{0};

bool card_tight() {
    vicious_gpu_figures f{};
    return vicious_gpu_cardmem_figures(&f) != 0 && f.budget < TIGHT_UNDER;
}

bool over_figure() {
    vicious_gpu_figures f{};
    return vicious_gpu_cardmem_figures(&f) != 0 && f.budget != 0 && f.used > f.budget;
}

struct ReuseHeap {
    uint64_t id = 0;
    Com<ID3D12Heap> heap;
    uint64_t size = 0;      // Pebbles twins grab
    uint64_t capacity = 0;  // Meat pile's pebbles (leaf meat pile's tail 64 KiB unused)
    bool pages = false;     // Twins on leafs, knapped with tight straight footing
    bool uploaded = false;  // (Those that come and go; those that stay lie in other caves)
    uint64_t zeroed_hwm = 0;  // Down hill it each stretch swung one time
    std::map<uint64_t, uint64_t> free;  // Swung one time and tossed home: step count -> length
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

// Stretch tossed home (under REUSE_LOCK); meat piles wave on trot wander in home to let fall out of cave knot.
// (`over`: fire spirit past figure, asked before knot.)
void give_range(uint64_t heap_id, uint64_t at, uint64_t bytes, bool over, std::vector<Com<ID3D12Heap>>& gone) {
    const auto it = std::find_if(REUSE_HEAPS.begin(), REUSE_HEAPS.end(), [&](const ReuseHeap& h) { return h.id == heap_id; });
    if (it == REUSE_HEAPS.end()) return;
    it->give(at, bytes);
    LIVE.fetch_sub(bytes, std::memory_order_relaxed);
    if (!it->empty()) return;
    const bool pages = it->pages, uploaded = it->uploaded;
    const bool other_empty = std::any_of(REUSE_HEAPS.begin(), REUSE_HEAPS.end(), [&](const ReuseHeap& h) {
        return h.id != heap_id && h.pages == pages && h.uploaded == uploaded && h.empty();
    });
    if (other_empty || over) {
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
    const bool over = over_figure();
    {
        std::lock_guard g(REUSE_LOCK);
        give_range(r->heap_id, r->at, r->bytes, over, gone);
    }
}

// The tag kept in the buffer's private data: its last release (the buffer
// destroyed) gives the range back through the host's retire.
struct RangeTag final : IUnknown {
    std::atomic<ULONG> refs{1};
    SlabRange range;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override { return only_unknown(this, iid, out); }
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

// (Leaf cave refused by mark of fire spirit: each small one took whole hide of sixty four then, and that eats more.)
Com<ID3D12Heap> make_sized(uint64_t capacity, bool pages) {
    ID3D12Device* device = host_device();
    if (!device) return {};
    if (!(pages && small_first()) && !vicious_gpu_cardmem_may_grow(capacity)) {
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
    const std::string text = "host copies of memory the GPU owns";
    vicious_gpu_name(heap.get(), text.data(), text.size());
    vicious_gpu_hostmem_heap(POOL_COPIES, heap.get());
    HEAPS_MADE.fetch_add(1, std::memory_order_relaxed);
    return heap;
}

// Whether the device places buffers under 64 KiB on pages: asked once the
// device is there.
bool tight_on() {
    static std::atomic<int> state{-1};
    const int s = state.load(std::memory_order_acquire);
    if (s >= 0) return s != 0;
    ID3D12Device* device = host_device();
    if (!device) return false;
    static std::once_flag asked;
    std::call_once(asked, [&] {
        // D3D12_FEATURE_D3D12_TIGHT_ALIGNMENT and its one-word tier, and
        // D3D12_RESOURCE_FLAG_USE_TIGHT_ALIGNMENT: newer than the Windows
        // SDK's headers, taken by the runtime shipped beside the executable.
        constexpr auto FEATURE_TIGHT_ALIGNMENT = D3D12_FEATURE(54);
        constexpr auto USE_TIGHT_ALIGNMENT = D3D12_RESOURCE_FLAGS(0x400);
        uint32_t tier = 0;
        const bool supported =
            SUCCEEDED(device->CheckFeatureSupport(FEATURE_TIGHT_ALIGNMENT, &tier, sizeof tier)) && tier >= 1;
        // Tier howls out feather grabbed, not what it tosses: each width leaf stretch clutches must grunt for for
        // plant on 4 KiB and no more pebbles.
        uint64_t align = 0, over = 0, over_fine = 0;
        if (supported) {
            for (uint64_t width = small_first() ? FINE : PAGE; width < ALIGN; width += small_first() ? FINE : PAGE) {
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
                uint64_t& past = width % PAGE == 0 ? over : over_fine;
                if (info.SizeInBytes == UINT64_MAX) past = UINT64_MAX;
                else past = std::max<uint64_t>(past, info.SizeInBytes > width ? info.SizeInBytes - width : 0);
            }
        }
        const bool on = supported && align != 0 && PAGE % align == 0 && over == 0;
        if (on && small_first() && FINE % align == 0 && over_fine == 0) STEP.store(FINE, std::memory_order_relaxed);
        logf(Level::Info, TARGET,
             "host copies of memory the GPU owns: under 64 KiB placed on {} bytes with tight alignment "
             "on={} tier={} alignment={} bytes past the width={}",
             STEP.load(std::memory_order_relaxed), on, tier, align, over);
        state.store(on ? 1 : 0, std::memory_order_release);
    });
    return state.load(std::memory_order_acquire) == 1;
}

uint64_t leaf_step() { return STEP.load(std::memory_order_relaxed); }

// Fresh cave among others (under REUSE_LOCK).
void cave_in(Com<ID3D12Heap> heap, uint64_t capacity, bool pages, bool uploaded, bool ahead) {
    KEPT.fetch_add(capacity, std::memory_order_relaxed);
    ReuseHeap h;
    h.id = NEXT_HEAP_ID++;
    h.heap = std::move(heap);
    h.capacity = capacity;
    h.pages = pages;
    h.uploaded = uploaded;
    h.size = pages ? capacity - VIEW_REACH : capacity;
    h.free_bytes = h.size;
    if (ahead) h.empty_since_ms = std::max<uint64_t>(1, GetTickCount64());
    REUSE_HEAPS.push_back(std::move(h));
}

// Next leaf cave dug by other hunter, one of each kind at a time.
void dig_next(uint64_t capacity, bool uploaded) {
    static std::atomic<bool> digs[2];
    if (digs[uploaded].exchange(true, std::memory_order_acq_rel)) return;
    const bool left = memory::ahead_leave([capacity, uploaded] {
        if (Com<ID3D12Heap> heap = over_figure() ? Com<ID3D12Heap>() : make_sized(capacity, true)) {
            std::lock_guard g(REUSE_LOCK);
            cave_in(std::move(heap), capacity, true, uploaded, true);
        }
        digs[uploaded].store(false, std::memory_order_release);
    });
    if (!left) digs[uploaded].store(false, std::memory_order_release);
}

}  // namespace

std::optional<OwnedPlace> ownedslab_place(uint64_t size, bool uploaded) {
    if (size == 0 || size > LARGEST) return std::nullopt;
    // A size off 64 KiB is a copy on pages (ownedslab_grain).
    const bool pages = size % ALIGN != 0;
    const uint64_t bytes = pages ? round_up(size, leaf_step()) : round_up(size, ALIGN);
    uploaded = uploaded && small_first();
    if (!zero_source()) return std::nullopt;
    const uint64_t capacity = card_tight() ? (4ull << 20) : (8ull << 20);
    const auto place = [&]() -> std::optional<OwnedPlace> {
        ReuseHeap* best = nullptr;
        uint64_t at = 0;
        for (auto& h : REUSE_HEAPS) {
            if (h.pages != pages || h.uploaded != uploaded) continue;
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
    if (auto hit = place()) {
        uint64_t hollow = 0;
        if (pages)
            for (const auto& h : REUSE_HEAPS) hollow += h.pages && h.uploaded == uploaded ? h.free_bytes : 0;
        const bool low = pages && small_first() && hollow < LEAVES_LOW && may_grow(0, capacity);
        g.unlock();
        if (low) dig_next(capacity, uploaded);
        return hit;
    }
    if (!may_grow(bytes, capacity)) {
        PAST_BOUND.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    g.unlock();
    Com<ID3D12Heap> heap = make_sized(capacity, pages);
    if (!heap) return std::nullopt;
    g.lock();
    if (auto hit = place()) return hit;  // Other hunter's meat pile fits it (this one let fall)
    cave_in(std::move(heap), capacity, pages, uploaded, false);
    return place();
}

uint64_t ownedslab_grain(uint64_t len) {
    const uint64_t on_64k = round_up(len, ALIGN);
    if (len == 0 || !tight_on()) return on_64k;
    const uint64_t paged = round_up(len + VIEW_ROOM, leaf_step());
    return paged < ALIGN ? paged : on_64k;
}

bool ownedslab_bind(OwnedPlace& placed, ID3D12Resource* buffer) {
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
    const bool over = over_figure();
    {
        std::lock_guard g(REUSE_LOCK);
        give_range(placed.heap_id, placed.offset, placed.bytes, over, gone);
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

void ownedslab_line() {
    // Heaps with no copy in them for 10 s go.
    // (Leaf cave dug ahead stays, if its likes are near full: else it goes and is dug again, on and on.)
    std::vector<Com<ID3D12Heap>> gone;
    const bool stays = small_first() && !over_figure();
    {
        std::lock_guard g(REUSE_LOCK);
        const uint64_t now = GetTickCount64();
        for (size_t i = REUSE_HEAPS.size(); i-- > 0;) {
            const ReuseHeap& h = REUSE_HEAPS[i];
            if (!h.empty() || h.empty_since_ms == 0 || now < h.empty_since_ms + 10'000) continue;
            if (stays && h.pages) {
                uint64_t hollow = 0;
                for (const ReuseHeap& o : REUSE_HEAPS) hollow += &o != &h && o.pages && o.uploaded == h.uploaded ? o.free_bytes : 0;
                if (hollow < LEAVES_LOW) continue;
            }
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
             "owned slabs, ranges reused the last 5 s: {} reused, {} zero fills sent "
             "({:.1f} MiB since the start), {} empty heaps let go; on 4 KiB pages {} "
             "placed, {:.1f} MiB under 64 KiB ranges since the start",
             reused - last_reused, zeros - last_zeros, double(ZERO_BYTES.load(std::memory_order_relaxed)) / 1048576.0,
             heaps_gone - last_gone, pages - last_pages,
             double(PAGE_BYTES_SAVED.load(std::memory_order_relaxed)) / 1048576.0);
    last_reused = reused;
    last_zeros = zeros;
    last_gone = heaps_gone;
    last_pages = pages;
    static uint64_t last_placed = 0, last_heaps = 0, last_past = 0, last_refused = 0;
    const uint64_t placed = PLACED.load(std::memory_order_relaxed), heaps = HEAPS_MADE.load(std::memory_order_relaxed);
    const uint64_t past = PAST_BOUND.load(std::memory_order_relaxed), refused = REFUSED.load(std::memory_order_relaxed);
    if (placed == last_placed && heaps == last_heaps && past == last_past && refused == last_refused) return;
    logf(Level::Info, TARGET,
         "owned slabs the last 5 s: copies placed in shared heaps {}, heaps made {}; committed on "
         "their own: past the kept bound {}, the card's target refused a heap {}; now alive {} MiB in {} MiB of heaps",
         placed - last_placed, heaps - last_heaps, past - last_past, refused - last_refused,
         LIVE.load(std::memory_order_relaxed) >> 20, KEPT.load(std::memory_order_relaxed) >> 20);
    last_placed = placed;
    last_heaps = heaps;
    last_past = past;
    last_refused = refused;
}

}  // namespace vicious::gpu::mirror
