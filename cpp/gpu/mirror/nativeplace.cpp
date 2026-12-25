// Title memory in place (Hydrogen phase 8.1b.4a, VICIOUS_NATIVE_PLACE).
//
// The title's physical pages live in sections xmem makes (one file mapping
// each, most committed whole). A section can be opened on the host as a heap
// of the PC's memory, and a buffer placed in it at a page's offset is the
// title's memory itself: what the CPU writes there the card reads, what
// shaders write there the CPU reads, as on the console. Such a copy is
// shaped as the copy of memory the GPU owns (Shadow::owned), so nothing is
// copied up, refreshed, compared, merged or copied back for it; where the
// card's own memory is meant (owned_only) it counts as the title's, as the
// copy it replaces did.
//
// What is placed:
// - The title's graphics heap (nativeplace_fed), where the card has no memory
//   of its own: no feed, the card reads the heap where the title writes it. A
//   card with its own memory would read it over the bus (one drive: half
//   its frames over 101 ms; over 32 ms with the heap in the card's memory,
//   fed), so there it is fed.
// - A title buffer whose copy would live in the PC's memory anyway (under
//   CARD_LEAST, or a big one the card has no room for): only the copies go.
//   A big one the card has room for keeps its copy on the card (heavy reads:
//   one run's skinning took 50.5 ms a frame from the PC's memory, 4.5 ms
//   from the card's). Buffer objects keep their copies on the card (about
//   1.5 uploads a frame, nothing to win).
//
// Switches, read at each copy made:
// - VICIOUS_NATIVE_PLACE: on (default) as above; all, every title buffer
//   that can be; off, copies and the feed for all.
// - VICIOUS_NATIVE_PLACE_MB: the most bytes of sections open as heaps
//   (default 2048). An open section's pages stay resident for the card
//   whether or not buffers cover them, so the bound keeps the PC's memory
//   in hand; past it a buffer is copied as before.
//
// A buffer is placed on 64 KiB, so its title address must sit on a 64 KiB
// line of its page (the rest are counted and copied as before). The title
// may later show other pages at the same addresses: xmem says so (under its
// lock, watch_remapped), the copies in place there are marked and the
// descriptor stage is told at once (it keeps views until told), and the
// copies are made again at their next ask. Tiles are never mapped onto a
// heap opened here (no tile path reaches these heaps).

#include "bridge/hle.h"
#include "gpu/mirror/shadow.h"

#include <atomic>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

// Where xmem is not linked (a test that links the GPU side alone)
// its answer falls back to "not shown": every buffer is copied as before.
// Where it is (the game), the linker takes xmem's own.
extern "C" int32_t vicious_gpu_xmem_shown_from_none(uintptr_t, size_t, uint64_t*, uint64_t*, uint64_t*, void**) {
    return 0;
}
#pragma comment(linker, "/alternatename:vicious_hle_xmem_shown_from=vicious_gpu_xmem_shown_from_none")

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::nativeplace";
constexpr auto RELAXED = std::memory_order_relaxed;
constexpr uint64_t LINE = 0x10000;
// Tries at xmem's table while a mapping call holds it (a yield between).
constexpr int BUSY_TRIES = 8;

uint64_t round64k(uint64_t n) { return (n + LINE - 1) & ~(LINE - 1); }

// A section opened as a host heap, kept while a buffer placed in it lives.
struct Opened {
    HANDLE handle = nullptr;
    Com<ID3D12Heap> heap;
    uint64_t bytes = 0;
    D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE;
    ~Opened();
};

std::mutex opened_lock_;
// By section serial (no two sections share one).
std::unordered_map<uint64_t, std::weak_ptr<Opened>> opened_;
std::atomic<uint64_t> opened_bytes_{0};

Opened::~Opened() {
    heap = Com<ID3D12Heap>();
    if (handle) CloseHandle(handle);
    opened_bytes_.fetch_sub(bytes, RELAXED);
}

// The copies in place alive, by title start, for remaps; the longest one's
// bytes (a remap looks back that far); the remaps told so far.
std::mutex alive_lock_;
std::multimap<uint64_t, Shadow*> alive_;
uint64_t longest_ = 0;
std::atomic<uint64_t> remaps_{0};

// Counts for the line.
enum : size_t {
    MADE,
    BYTES,
    OFF_LINE,
    AT_END,
    NOT_SHOWN,
    BUSY,
    OVER_CAP,
    HEAP_REFUSED,
    BUFFER_REFUSED,
    CARD_KEPT,
    REMAPPED,
    HEAPS,
    N
};
std::atomic<uint64_t> counts_[N];

// The graphics heap: 0 not asked, 1 in place, 2 fed (heapfeed).
std::atomic<uint8_t> graphics_heap_{0};

struct Mode {
    uint8_t kind;  // 0 off, 1 on, 2 all
    uint64_t cap;
};

Mode mode() {
    std::string v = env("VICIOUS_NATIVE_PLACE");
    uint8_t kind = (v == "off" || v == "0") ? 0 : v == "all" ? 2 : 1;
    uint64_t mb = 2048;
    std::string m = env("VICIOUS_NATIVE_PLACE_MB");
    if (!m.empty()) {
        char* end = nullptr;
        unsigned long long n = std::strtoull(m.c_str(), &end, 10);
        if (end && *end == '\0') mb = n;
    }
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Info, TARGET,
             "title memory in place: VICIOUS_NATIVE_PLACE={} ({}), sections open as heaps up to {} MB "
             "(VICIOUS_NATIVE_PLACE_MB)",
             kind == 0 ? "off" : kind == 2 ? "all" : "on",
             kind == 0   ? "every title buffer copied and the graphics heap fed, as before"
             : kind == 2 ? "the graphics heap and every title buffer one section shows, in place"
                         : "title buffers whose copy would be in the PC's memory, in place (the graphics heap too where "
                           "the card has no memory of its own); the rest on the card",
             mb);
    });
    return {kind, mb << 20};
}

// Whether the card has no memory of its own but uses the PC's.
bool shares_memory() {
    static const bool shares = [] {
        D3D12_FEATURE_DATA_ARCHITECTURE a{};
        return SUCCEEDED(host_device()->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE, &a, sizeof(a))) && a.UMA;
    }();
    return shares;
}

uint64_t add(size_t i, uint64_t n = 1) { return counts_[i].fetch_add(n, RELAXED) + n; }

// The section with `serial` as a host heap, opened at its first buffer (the
// handle is taken over). Null with why set.
std::shared_ptr<Opened> open(uint64_t serial, HANDLE handle, uint64_t bytes, uint64_t cap, const char*& why) {
    std::lock_guard g(opened_lock_);
    if (auto it = opened_.find(serial); it != opened_.end()) {
        if (auto held = it->second.lock()) {
            CloseHandle(handle);
            return held;
        }
    }
    if (opened_bytes_.load(RELAXED) + bytes > cap) {
        CloseHandle(handle);
        add(OVER_CAP);
        why = "its section would pass VICIOUS_NATIVE_PLACE_MB";
        return {};
    }
    ID3D12Device3* raw = nullptr;
    if (FAILED(host_device()->QueryInterface(IID_PPV_ARGS(&raw)))) {
        CloseHandle(handle);
        add(HEAP_REFUSED);
        why = "the device cannot open sections";
        return {};
    }
    Com<ID3D12Device3> device3(raw);
    ID3D12Heap* heap = nullptr;
    HRESULT hr = device3->OpenExistingHeapFromFileMapping(handle, IID_PPV_ARGS(&heap));
    if (FAILED(hr)) {
        CloseHandle(handle);
        add(HEAP_REFUSED);
        why = "the device refused to open its section as a heap";
        static std::atomic<uint32_t> said{0};
        if (said.fetch_add(1, RELAXED) < 4)
            logf(Level::Warn, TARGET, "title memory in place: a section of {} MB was not opened as a heap error={:#x}",
                 bytes >> 20, uint32_t(hr));
        return {};
    }
    auto made = std::make_shared<Opened>();
    made->handle = handle;
    made->heap = Com<ID3D12Heap>(heap);
    const D3D12_HEAP_DESC desc = heap->GetDesc();
    made->bytes = desc.SizeInBytes;
    opened_bytes_.fetch_add(made->bytes, RELAXED);
    // A heap shared across adapters takes only resources made so.
    if (desc.Flags & D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER) made->flags = D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER;
    if (add(HEAPS) <= 4)
        logf(Level::Info, TARGET,
             "title memory in place: a section of {} MB open as a heap (type {}, page {}, pool {}, flags {:#x}); {} MB "
             "open",
             desc.SizeInBytes >> 20, uint32_t(desc.Properties.Type), uint32_t(desc.Properties.CPUPageProperty),
             uint32_t(desc.Properties.MemoryPoolPreference), uint32_t(desc.Flags),
             opened_bytes_.load(RELAXED) >> 20);
    for (auto it = opened_.begin(); it != opened_.end();) it = it->second.expired() ? opened_.erase(it) : std::next(it);
    opened_[serial] = made;
    return made;
}

// A buffer of `size` bytes at `offset` of the heap.
ID3D12Resource* place(const Opened& heap, uint64_t offset, uint64_t size) {
    if (offset % LINE != 0 || offset > heap.bytes || size > heap.bytes - offset) return nullptr;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | heap.flags;
    ID3D12Resource* buffer = nullptr;
    HRESULT hr = host_device()->CreatePlacedResource(heap.heap.get(), offset, &desc, D3D12_RESOURCE_STATE_COMMON,
                                                     nullptr, IID_PPV_ARGS(&buffer));
    if (FAILED(hr)) {
        static std::atomic<uint32_t> said{0};
        if (said.fetch_add(1, RELAXED) < 4)
            logf(Level::Warn, TARGET,
                 "title memory in place: no buffer placed in an opened section error={:#x} offset={:#x} size={}",
                 uint32_t(hr), offset, size);
        return nullptr;
    }
    return buffer;
}

// Where [start, start + len) lies: its section opened as a heap and the
// offset there, or none with why set (counted).
struct Found {
    std::shared_ptr<Opened> heap;
    uint64_t offset = 0;
};

std::optional<Found> find(uint64_t start, uint64_t len, uint64_t size, uint64_t cap, const char*& why) {
    if (start % LINE != 0) {
        add(OFF_LINE);
        why = "its start is off a 64 KiB line";
        return std::nullopt;
    }
    uint64_t serial = 0, bytes = 0, offset = 0;
    void* handle = nullptr;
    int32_t shown = -1;
    for (int i = 0; i < BUSY_TRIES && shown == -1; ++i) {
        if (i > 0) std::this_thread::yield();
        shown = vicious_hle_xmem_shown_from(uintptr_t(start), size_t(len), &serial, &bytes, &offset, &handle);
    }
    if (shown != 1) {
        add(shown == -1 ? BUSY : NOT_SHOWN);
        why = shown == -1   ? "xmem's table was busy"
              : shown == -2 ? "its views leave a gap"
              : shown == -3 ? "its views show pages of several sections"
              : shown == -4 ? "its views show its section's pages out of order"
              : shown == -5 ? "its section is the alias pool's or not committed whole"
                            : "no view shows its start";
        return std::nullopt;
    }
    // The buffer's 64 KiB width must lie in the section.
    if (offset % LINE != 0 || offset + size > bytes) {
        CloseHandle(static_cast<HANDLE>(handle));
        add(offset % LINE != 0 ? OFF_LINE : AT_END);
        why = offset % LINE != 0 ? "its place in its section is off a 64 KiB line" : "it reaches its section's end";
        return std::nullopt;
    }
    std::shared_ptr<Opened> heap = open(serial, static_cast<HANDLE>(handle), bytes, cap, why);
    if (!heap) return std::nullopt;
    return Found{std::move(heap), offset};
}

// The copy over `buffer` (its reference taken over), registered for remaps;
// `remaps` is the count read before xmem was asked.
ShadowRef made(ID3D12Resource* buffer, uint64_t start, uint64_t len, std::shared_ptr<Opened> heap, uint64_t remaps) {
    ShadowRef s(shadow_new(buffer, nullptr, buffer->GetGPUVirtualAddress(), start, len), true);
    s->watched.store(NOT_WATCHED, RELAXED);
    s->owned = true;
    s->in_place = true;
    s->place_hold = std::move(heap);
    bool missed = false;
    {
        std::lock_guard g(alive_lock_);
        alive_.emplace(start, s.get());
        longest_ = std::max(longest_, len);
        // A remap between the look at xmem and here did not find this copy:
        // it may show the pages that were there. Made again at its next ask.
        missed = remaps_.load(std::memory_order_relaxed) != remaps;
        if (missed) s->place_gone.store(true, std::memory_order_release);
    }
    // A view made of it while it was being made sees this and is not kept.
    if (missed) vicious_gpu_stage_changed(start, start + len);
    add(MADE);
    add(BYTES, len);
    return s;
}

void name(ID3D12Resource* buffer, const std::string& text) { vicious_gpu_name(buffer, text.data(), text.size()); }

}  // namespace

ShadowRef nativeplace_copy(uint64_t start, uint64_t len) {
    const Mode m = mode();
    if (m.kind == 0 || len == 0 || !vicious_gpu_host_present()) return {};
    const uint64_t size = round64k(len);
    // As card_for: what it would put on the card stays there.
    const bool big =
        m.kind == 1 && size >= CARD_LEAST && size < (uint64_t(1) << 30) && vicious_gpu_host_card_ready();
    if (big && vicious_gpu_cardmem_may_place(size)) {
        add(CARD_KEPT);
        return {};
    }
    // A remap told from here on may not have met this copy (made).
    const uint64_t remaps = remaps_.load(std::memory_order_acquire);
    const char* why = "";
    std::optional<Found> f = find(start, len, size, m.cap, why);
    if (!f) return {};
    ID3D12Resource* buffer = place(*f->heap, f->offset, size);
    if (!buffer) {
        add(BUFFER_REFUSED);
        return {};
    }
    name(buffer, std::format("title memory {:#x}+{:#x}, in place", start, len));
    ShadowRef s = made(buffer, start, len, std::move(f->heap), remaps);
    if (big) {
        // The card had no room for it: it is read over the bus.
        vicious_gpu_cardmem_copy_refused(size);
        s->place.refused(PLACE_WHY_LINE, size);
    }
    return s;
}

ShadowRef nativeplace_fed(uint64_t start, uint64_t len) {
    const Mode m = mode();
    if (m.kind == 0 || len == 0 || !vicious_gpu_host_present()) return {};
    const uint64_t size = round64k(len);
    const uint64_t remaps = remaps_.load(std::memory_order_acquire);
    const char* why = "the card has memory of its own";
    std::optional<Found> f;
    if (m.kind == 2 || shares_memory()) f = find(start, len, size, m.cap, why);
    ID3D12Resource* buffer = nullptr;
    if (f) {
        buffer = place(*f->heap, f->offset, size);
        if (!buffer) {
            add(BUFFER_REFUSED);
            why = "no buffer could be placed over it";
        }
    }
    if (!buffer) {
        if (graphics_heap_.exchange(2, RELAXED) != 2)
            logf(Level::Info, TARGET, "the title's graphics heap {:#x}+{:#x} is not in place, it is fed: {}",
                 start, len, why);
        return {};
    }
    name(buffer, std::format("the title's graphics heap {:#x}+{:#x}, in place", start, len));
    // Its element lines (Shadow::on_element) are placed in the same section:
    // the lead is the heap's offset there.
    auto lines = std::make_unique<Lines>();
    lines->heap = Com<ID3D12Heap>(f->heap->heap.get(), true);
    lines->bytes = size;
    lines->lead = f->offset;
    const uint64_t section = f->heap->bytes;
    ShadowRef s = made(buffer, start, len, std::move(f->heap), remaps);
    s->fed = true;
    s->lines = std::move(lines);
    graphics_heap_.store(1, RELAXED);
    logf(Level::Info, TARGET,
         "the title's graphics heap {:#x}+{:#x} in place: a buffer at {:#x} of its section of {} MB, opened as a heap",
         start, len, s->lines->lead, section >> 20);
    return s;
}

ID3D12Resource* nativeplace_place(const Shadow* s, uint64_t offset, uint64_t size) {
    const auto* heap = static_cast<const Opened*>(s->place_hold.get());
    if (!heap) return nullptr;
    ID3D12Resource* buffer = place(*heap, offset, size);
    if (buffer) name(buffer, std::format("title memory in place from {:#x} of its section, on an element line", offset));
    return buffer;
}

void nativeplace_remapped(size_t at, size_t len) {
    if (len == 0) return;
    const uint64_t from = uint64_t(at), to = uint64_t(at) + len;
    std::vector<std::pair<uint64_t, uint64_t>> met;
    {
        std::lock_guard g(alive_lock_);
        remaps_.fetch_add(1, std::memory_order_release);
        if (alive_.empty()) return;
        // Every copy whose bytes reach into [from, to): none starts more than
        // the longest copy's bytes before it.
        auto it = alive_.lower_bound(from > longest_ ? from - longest_ : 0);
        for (; it != alive_.end() && it->first < to; ++it) {
            Shadow* s = it->second;
            if (s->start + s->len <= from) continue;
            if (!s->place_gone.exchange(true, std::memory_order_acq_rel)) {
                add(REMAPPED);
                met.emplace_back(s->start, s->start + s->len);
                // The graphics heap stands for the run (the feed keeps it):
                // said, as its views would show the pages that were there.
                if (s->fed)
                    logf(Level::Warn, TARGET,
                         "the title's graphics heap in place: the title mapped other pages over {:#x}+{:#x} of it",
                         from, len);
            }
        }
    }
    // The descriptor stage keeps views until it is told: told now, so that
    // none keeps reading the pages that were there.
    for (auto [s, e] : met) vicious_gpu_stage_changed(s, e);
}

void nativeplace_forget(Shadow* s) {
    std::lock_guard g(alive_lock_);
    auto [from, to] = alive_.equal_range(s->start);
    for (auto it = from; it != to; ++it)
        if (it->second == s) {
            alive_.erase(it);
            break;
        }
    if (alive_.empty()) longest_ = 0;
}

void nativeplace_line() {
    if (counts_[MADE].load(RELAXED) + counts_[CARD_KEPT].load(RELAXED) + counts_[OFF_LINE].load(RELAXED) +
            counts_[NOT_SHOWN].load(RELAXED) ==
        0)
        return;
    size_t alive = 0;
    {
        std::lock_guard g(alive_lock_);
        alive = alive_.size();
    }
    auto c = [](size_t i) { return counts_[i].load(RELAXED); };
    const uint8_t heap = graphics_heap_.load(RELAXED);
    logf(Level::Info, TARGET,
         "title memory in place: the graphics heap {}; {} buffers placed in their own memory since the start ({} MB), "
         "{} alive, no copies; {} sections open as heaps, {} MB; copied as before: {} off a 64 KiB line, {} at a "
         "section's end, {} not one section's, {} while xmem was busy, {} over VICIOUS_NATIVE_PLACE_MB, {} heap "
         "refused, {} buffer refused; {} left on the card; {} made again after a remap",
         heap == 1 ? "in place" : heap == 2 ? "fed" : "not asked", c(MADE), c(BYTES) >> 20, alive, c(HEAPS),
         opened_bytes_.load(RELAXED) >> 20, c(OFF_LINE), c(AT_END), c(NOT_SHOWN), c(BUSY), c(OVER_CAP),
         c(HEAP_REFUSED), c(BUFFER_REFUSED), c(CARD_KEPT), c(REMAPPED));
}

}  // namespace vicious::gpu::mirror
