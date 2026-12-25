// The memory the layer takes on the host device, by pool: what each pool
// holds now, in every build, for a log line (`second`) and the performance
// panel.
//
// A pool is a purpose (`Pool`); the maker of a resource names it. Each
// count says where the memory lies (`Place`, from the heap's properties):
// the card's own memory (DEFAULT, GPU_UPLOAD, a custom heap in pool L1) or
// the PC's (UPLOAD, READBACK, the custom write-back heap).
//
// What is counted: a committed resource (a buffer's width on 64 KiB, a
// texture's allocation size); a heap used whole by one maker (its size); a
// piece of a heap of `heaps.cpp` (its length; the heaps themselves are
// counted apart and what pieces do not take of them is free space); the
// placed textures (the allocator's own counts, read when the account is
// read). A count ends when the host destroys the object: a private-data
// object of the resource's or heap's (`Tag`) gives it back on release.

#include <algorithm>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <unordered_map>

#include "bridge/gpumips.h"
#include "core/readerslock.h"
#include "gpu/memory/shared.h"

namespace vicious::gpu::memory {

static_assert(size_t(Pool::ReadBack) == VICIOUS_GPU_POOL_READ_BACK, "gpumem.h's read-back pool");

namespace {

constexpr std::string_view TARGET = "vicious_gpu::hostmem";

const char* const NAMES[POOLS] = {
    "streamed textures", "texture objects", "title memory copies", "fed graphics heap", "geometry pieces",
    "ray tracing",       "bind scratch, tables", "frame generation", "sharpening", "upload, staging",
    "read-backs",        "diagnostics",     "alias pool, shared",
};

std::atomic<uint64_t> g_bytes[POOLS][2];
std::atomic<uint64_t> g_heaps[2];
std::atomic<uint64_t> g_in_heaps[2];
std::atomic<uint64_t> g_untagged{0};

void add(size_t pool, size_t place, uint64_t bytes) { g_bytes[pool][place].fetch_add(bytes, std::memory_order_relaxed); }
void sub(size_t pool, size_t place, uint64_t bytes) { g_bytes[pool][place].fetch_sub(bytes, std::memory_order_relaxed); }

// {2b7e41c9-d305-4a86-b1f2-6c0e93a5d71b}
constexpr GUID KEY = {0x2b7e41c9, 0xd305, 0x4a86, {0xb1, 0xf2, 0x6c, 0x0e, 0x93, 0xa5, 0xd7, 0x1b}};

// The private-data object that gives a count back when the host lets the
// object go.
struct Tag final : IUnknown {
    std::atomic<uint32_t> refs{1};
    size_t pool, place;
    uint64_t bytes;
    Tag(size_t pool, size_t place, uint64_t bytes) : pool(pool), place(place), bytes(bytes) {}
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
            sub(pool, place, bytes);
            delete this;
        }
        return left;
    }
};

void tag(ID3D12Object* object, Pool pool, Place place, uint64_t bytes) {
    auto* t = new Tag(size_t(pool), size_t(place), bytes);
    add(size_t(pool), size_t(place), bytes);
    HRESULT hr = object->SetPrivateDataInterface(KEY, t);
    t->Release();  // the object holds it now, or nobody does
    if (FAILED(hr)) {
        // Released already, and its count with it: counted as untagged.
        if (g_untagged.fetch_add(1, std::memory_order_relaxed) == 0)
            logf(Level::Warn, TARGET,
                 "memory account: a host object takes no private data and is not counted (said once; counted) "
                 "error={:#x} pool={} bytes={}",
                 uint32_t(hr), NAMES[size_t(pool)], bytes);
    }
}

std::atomic<uint64_t> g_title_wc_heap{0};

// The title's write-combined heap: in use, size, largest allocation.
bool title_wc_heap_use(uint64_t out[3]) {
    uint64_t allocator = g_title_wc_heap.load(std::memory_order_relaxed);
    if (allocator == 0) return false;
    const size_t at[3] = {88, 48, 128};
    for (int i = 0; i < 3; i++) out[i] = *reinterpret_cast<const volatile uint64_t*>(allocator + at[i]);
    return true;
}

constexpr uint64_t EVERY_MS = 30'000;
std::atomic<uint64_t> g_written{0};
std::atomic<bool> g_over{false};
// Hydrogen phase 8.7b.10: the title's last frame reset (a render scale or
// mode change makes its targets again), in ms since the start (0: none yet),
// and how many of the lines after it are written (`AFTER_RESET`).
constexpr uint64_t AFTER_RESET[] = {3'000, 15'000, 45'000};
std::atomic<uint64_t> g_reset_at{0};
std::atomic<uint32_t> g_reset_lines{0};

uint64_t mb(uint64_t b) { return b >> 20; }

void line(const uint64_t* groups, bool passed, Level level = Level::Debug, std::string_view when = {}) {
    if (!enabled(level, TARGET)) return;
    vicious_gpu_account a = account_now();
    uint64_t kept = 0;
    vicious_gpu_mips_kept(0, &kept);
    auto list = [&](Place place) {
        std::string text;
        for (auto [p, b] : largest(a, place)) {
            if (!text.empty()) text += ", ";
            if (p == Pool::Streamed)
                text += std::format("{} {} (kept mip textures {})", pool_name(p), mb(b), mb(kept));
            else
                text += std::format("{} {}", pool_name(p), mb(b));
        }
        return text;
    };
    uint64_t card = total(a, Place::Card);
    std::string system = "the system reports no figures";
    if (groups) {
        // groups: own [budget, use, ..], shared [budget, use, ..]
        system = std::format(
            "the system's count: the card's own memory in use {} of a budget of {}, the PC's shared with the card in "
            "use {} of {}; on the card and in no pool (the runtime's and the driver's, DLSS's, the swap chain, "
            "pipelines, descriptor heaps): {}",
            mb(groups[1]), mb(groups[0]), mb(groups[5]), mb(groups[4]), (int64_t(groups[1]) - int64_t(card)) / (1 << 20));
    }
    std::string wc;
    uint64_t use[3];
    if (title_wc_heap_use(use) && use[1] > 0) {
        uint64_t c[4];
        double r[4];
        std::string committed = wcdemand_figures(c, r)
                                    ? std::format(", committed for it {} (at most {}), {} pages committed for an access "
                                                  "outside an allocation, {} commits refused, {:.1} commits ({:.3} ms) and "
                                                  "{:.1} decommits ({:.3} ms) a frame",
                                                  mb(c[0]), mb(c[1]), c[2], c[3], r[0], r[1], r[2], r[3])
                                    : std::string(", committed whole");
        wc = std::format("; the title's write-combined heap: {} of {} handed out, its largest allocation {}{}", mb(use[0]),
                         mb(use[1]), mb(use[2]), committed);
    }
    uint64_t untagged = g_untagged.load(std::memory_order_relaxed);
    std::string not_counted = untagged ? std::format("; {} objects not counted (they took no private data)", untagged) : "";
    logf(level, TARGET,
         "the layer's memory on the host device, MB{}: on the card {}: {}; free in the layer's heaps there {} (of it in "
         "the streamed textures' heaps {}); in the PC's memory {}: {}; free in the layer's heaps there {}; {}{}{}{}",
         passed ? std::string(", as the card's use passes its budget") : std::string(when), mb(card), list(Place::Card), mb(a.free[0]),
         mb(a.streamed_free), mb(total(a, Place::Pc)), list(Place::Pc), mb(a.free[1]), system, wc, not_counted,
         card_line(a, kept));
}

}  // namespace

bool spawn(const char* name, void (*f)()) {
    try {
        std::thread([name, f] {
            std::wstring wide(name, name + std::strlen(name));
            SetThreadDescription(GetCurrentThread(), wide.c_str());
            f();
        }).detach();
        return true;
    } catch (...) {
        return false;
    }
}

const char* pool_name(Pool pool) { return NAMES[size_t(pool)]; }

Place place_of(const D3D12_HEAP_PROPERTIES& heap) {
    switch (heap.Type) {
    case D3D12_HEAP_TYPE_DEFAULT:
    case D3D12_HEAP_TYPE_GPU_UPLOAD:
        return Place::Card;
    case D3D12_HEAP_TYPE_CUSTOM:
        return heap.MemoryPoolPreference == D3D12_MEMORY_POOL_L1 ? Place::Card : Place::Pc;
    default:
        return Place::Pc;
    }
}

void committed(Pool pool, const D3D12_HEAP_PROPERTIES& heap, ID3D12Resource* resource) {
    D3D12_RESOURCE_DESC desc = resource->GetDesc();
    uint64_t bytes;
    if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
        bytes = (desc.Width + 0xFFFF) & ~uint64_t(0xFFFF);
    } else {
        uint64_t room[2];
        if (vicious_gpu_host_room(&desc, nullptr, 0, room) == 0) return;
        bytes = room[0];
    }
    tag(resource, pool, place_of(heap), bytes);
}

void heap(Pool pool, ID3D12Heap* h) {
    D3D12_HEAP_DESC desc = h->GetDesc();
    tag(h, pool, place_of(desc.Properties), desc.SizeInBytes);
}

void heap_of_pieces(Place place, uint64_t bytes) { g_heaps[size_t(place)].fetch_add(bytes, std::memory_order_relaxed); }
void heap_of_pieces_gone(Place place, uint64_t bytes) {
    g_heaps[size_t(place)].fetch_sub(bytes, std::memory_order_relaxed);
}
void piece(Pool pool, Place place, uint64_t bytes) {
    add(size_t(pool), size_t(place), bytes);
    g_in_heaps[size_t(place)].fetch_add(bytes, std::memory_order_relaxed);
}
void piece_back(Pool pool, Place place, uint64_t bytes) {
    sub(size_t(pool), size_t(place), bytes);
    g_in_heaps[size_t(place)].fetch_sub(bytes, std::memory_order_relaxed);
}

vicious_gpu_account account_now() {
    vicious_gpu_account a{};
    for (size_t p = 0; p < POOLS; p++)
        for (size_t i = 0; i < 2; i++) a.pools[p][i] = g_bytes[p][i].load(std::memory_order_relaxed);
    for (size_t i = 0; i < 2; i++) {
        uint64_t heaps = g_heaps[i].load(std::memory_order_relaxed), in = g_in_heaps[i].load(std::memory_order_relaxed);
        a.free[i] = heaps > in ? heaps - in : 0;
    }
    uint64_t heaps = 0, taken = 0;
    texheap_bytes(heaps, taken);
    a.streamed_free = heaps > taken ? heaps - taken : 0;
    a.pools[size_t(Pool::Streamed)][size_t(Place::Card)] += taken;
    a.free[size_t(Place::Card)] += a.streamed_free;
    return a;
}

uint64_t total(const vicious_gpu_account& a, Place place) {
    uint64_t sum = a.free[size_t(place)];
    for (size_t p = 0; p < POOLS; p++) sum += a.pools[p][size_t(place)];
    return sum;
}

std::vector<std::pair<Pool, uint64_t>> largest(const vicious_gpu_account& a, Place place) {
    std::vector<std::pair<Pool, uint64_t>> pools;
    for (size_t p = 0; p < POOLS; p++)
        if (uint64_t b = a.pools[p][size_t(place)]) pools.emplace_back(Pool(p), b);
    std::stable_sort(pools.begin(), pools.end(), [](auto& x, auto& y) { return x.second > y.second; });
    return pools;
}

// ---- what a description takes ----

namespace {

// Every field of a description and the formats it is castable to.
struct RoomKey {
    std::array<uint64_t, 6> words{};
    std::vector<uint32_t> casts;
    bool operator==(const RoomKey&) const = default;
};
struct RoomHash {
    size_t operator()(const RoomKey& k) const {
        uint64_t h = 0xcbf29ce484222325;
        const auto mix = [&h](uint64_t w) {
            h = (h ^ w) * 0x9e3779b97f4a7c15;
            h ^= h >> 32;
        };
        for (uint64_t w : k.words) mix(w);
        for (uint32_t f : k.casts) mix(f);
        return size_t(h);
    }
};

// The answers so far, their size and alignment. Past ROOMS_MOST they start
// over: an answer is handed out as a copy, so none is missed. The host is
// asked with the lock let go.
constexpr size_t ROOMS_MOST = 16'384;
core::ReadersLock g_rooms_lock;
std::unordered_map<RoomKey, std::array<uint64_t, 2>, RoomHash> g_rooms;

D3D12_RESOURCE_ALLOCATION_INFO ask_room(ID3D12Device* device, const D3D12_RESOURCE_DESC& d,
                                        const std::vector<uint32_t>& casts) {
    if (casts.empty()) return device->GetResourceAllocationInfo(0, 1, &d);
    ID3D12Device12* device12 = nullptr;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&device12))) || !device12) return {};
    const D3D12_RESOURCE_DESC1 d1{d.Dimension, d.Alignment,  d.Width,  d.Height, d.DepthOrArraySize, d.MipLevels,
                                  d.Format,    d.SampleDesc, d.Layout, d.Flags,  {}};
    std::vector<DXGI_FORMAT> formats;
    for (uint32_t f : casts) formats.push_back(DXGI_FORMAT(f));
    // One description, its one list of `count` formats.
    const UINT32 count = UINT32(formats.size());
    const DXGI_FORMAT* list = formats.data();
    const D3D12_RESOURCE_ALLOCATION_INFO info = device12->GetResourceAllocationInfo3(0, 1, &d1, &count, &list, nullptr);
    device12->Release();
    return info;
}

}  // namespace

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

int32_t vicious_gpu_host_room(const void* desc, const uint32_t* casts, size_t count, uint64_t out[2]) {
    out[0] = out[1] = 0;
    const auto& d = *static_cast<const D3D12_RESOURCE_DESC*>(desc);
    RoomKey key;
    key.words = {uint64_t(d.Dimension) | uint64_t(d.Layout) << 32,
                 d.Alignment,
                 d.Width,
                 uint64_t(d.Height) | uint64_t(d.DepthOrArraySize) << 32 | uint64_t(d.MipLevels) << 48,
                 uint64_t(uint32_t(d.Format)) | uint64_t(uint32_t(d.Flags)) << 32,
                 uint64_t(d.SampleDesc.Count) | uint64_t(d.SampleDesc.Quality) << 32};
    if (count != 0) key.casts.assign(casts, casts + count);
    {
        std::shared_lock g(g_rooms_lock);
        if (const auto it = g_rooms.find(key); it != g_rooms.end()) {
            out[0] = it->second[0];
            out[1] = it->second[1];
            return 1;
        }
    }
    ID3D12Device* device = host_device();
    if (!device) return 0;
    const D3D12_RESOURCE_ALLOCATION_INFO info = ask_room(device, d, key.casts);
    // (Not kept: a host whose device is lost answers so too.)
    if (info.SizeInBytes == UINT64_MAX || info.SizeInBytes == 0 || info.Alignment == 0) return 0;
    out[0] = info.SizeInBytes;
    out[1] = info.Alignment;
    std::unique_lock g(g_rooms_lock);
    if (g_rooms.size() >= ROOMS_MOST) g_rooms.clear();
    g_rooms.insert_or_assign(std::move(key), std::array<uint64_t, 2>{out[0], out[1]});
    return 1;
}

const char* vicious_gpu_hostmem_pool_name(size_t pool, size_t* len) {
    const char* n = pool_name(Pool(pool));
    *len = std::strlen(n);
    return n;
}

void vicious_gpu_hostmem_committed(size_t pool, const void* heap_properties, void* resource) {
    committed(Pool(pool), *static_cast<const D3D12_HEAP_PROPERTIES*>(heap_properties),
              static_cast<ID3D12Resource*>(resource));
}

void vicious_gpu_hostmem_heap(size_t pool, void* h) { heap(Pool(pool), static_cast<ID3D12Heap*>(h)); }
void vicious_gpu_hostmem_card_heap(size_t pool, void* h) {
    auto* made = static_cast<ID3D12Heap*>(h);
    tag(made, Pool(pool), Place::Card, made->GetDesc().SizeInBytes);
}

void vicious_gpu_hostmem_now(vicious_gpu_account* out) { *out = account_now(); }

uint64_t vicious_gpu_hostmem_total(const vicious_gpu_account* a, size_t place) { return total(*a, Place(place)); }

size_t vicious_gpu_hostmem_largest(const vicious_gpu_account* a, size_t place, size_t pools[13], uint64_t bytes[13]) {
    auto l = largest(*a, Place(place));
    for (size_t i = 0; i < l.size(); i++) {
        pools[i] = size_t(l[i].first);
        bytes[i] = l[i].second;
    }
    return l.size();
}

void vicious_gpu_hostmem_title_wc_heap(size_t allocator) {
    g_title_wc_heap.store(allocator, std::memory_order_relaxed);
}

// Hydrogen phase 8.7b.10: the title's frame reset is about to make its
// targets again: the memory now, before them, and the lines after it.
void vicious_gpu_hostmem_frame_reset(void) {
    uint64_t groups[8];
    const bool have = vicious_gpu_video_memory_groups(groups) != 0;
    line(have ? groups : nullptr, false, Level::Info, ", at the title's frame reset (before its targets are made again)");
    g_reset_lines.store(0, std::memory_order_relaxed);
    g_reset_at.store(std::max<uint64_t>(ms_since_start(), 1), std::memory_order_relaxed);
}

// Once a second from the host: the line every 30 s, and at once when the
// card's use first passes its budget.
int32_t vicious_gpu_hostmem_second(void) {
    int32_t wrote_reset = 0;
    ramacct_second();
    uint64_t now = ms_since_start();
    uint64_t groups[8];
    bool have = vicious_gpu_video_memory_groups(groups) != 0;
    // Hydrogen phase 8.7b.10: the memory 3, 15 and 45 s after the title's
    // frame reset, in every build: which pool holds what the old targets had.
    if (const uint64_t at = g_reset_at.load(std::memory_order_relaxed); at != 0) {
        const uint32_t n = g_reset_lines.load(std::memory_order_relaxed);
        if (n < std::size(AFTER_RESET) && now >= at + AFTER_RESET[n]) {
            g_reset_lines.store(n + 1, std::memory_order_relaxed);
            line(have ? groups : nullptr, false, Level::Info,
                 std::format(", {} s after the title's frame reset", AFTER_RESET[n] / 1000));
            wrote_reset = 1;
        }
    }
    bool over = have && groups[1] > groups[0];
    bool passed = over && !g_over.exchange(true, std::memory_order_relaxed);
    if (!passed && now < g_written.load(std::memory_order_relaxed) + EVERY_MS) return wrote_reset;
    g_written.store(now, std::memory_order_relaxed);
    line(have ? groups : nullptr, passed);
    return wrote_reset;
}

}  // extern "C"
