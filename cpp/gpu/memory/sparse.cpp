// Reserved buffers mapped where they are used: ray tracing's structure
// memory and positions' pool (tiled resources tier 1), and the buffers of
// streamed geometry (tier 2). A buffer is cut in chunks; a span of it in
// use holds its chunks, each a run of tiles from `heaps.cpp`, mapped at the
// next submission. A chunk no span holds is unmapped after 2 s idle (0.5 s
// while the card is over Windows' figure, step 8.7s).
//
// Also the memory saver's choice (`memory_saver`): on by default with up to
// 32 GiB of RAM installed.

#include <deque>
#include <map>
#include <set>

#include "gpu/memory/shared.h"

#include "core/steps.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::sparse";
constexpr uint64_t TILE = D3D12_TILED_RESOURCE_TILE_SIZE_IN_BYTES;
constexpr uint64_t IDLE_US = 2'000'000;
// While the card is over Windows' figure: chunks unmapped after 0.5 s idle
// (step 8.7s, VICIOUS_SPARSE_PRESSURE_IDLE), so their memory goes back to the
// card before Windows pages something else out.
constexpr uint64_t PRESSURE_IDLE_US = 500'000;

uint64_t idle_us() {
    static const bool on = vicious::core::step_on("8.7s", "VICIOUS_SPARSE_PRESSURE_IDLE",
                                                  "idle sparse chunks unmapped after 0.5 s over Windows' figure");
    if (!on) return IDLE_US;
    // The card's figures read at most every 50 ms.
    static std::atomic<uint64_t> looked_ms{0};
    static std::atomic<bool> over{false};
    const uint64_t now = ms_since_start();
    if (now >= looked_ms.load(std::memory_order_relaxed) + 50) {
        looked_ms.store(now, std::memory_order_relaxed);
        const std::optional<Figures> f = figures();
        over.store(f && f->budget != 0 && f->used > f->budget, std::memory_order_relaxed);
    }
    return over.load(std::memory_order_relaxed) ? PRESSURE_IDLE_US : IDLE_US;
}
constexpr size_t CLASSES = 3;  // positions, structures, geometry

Pool class_pool(size_t c) { return c == 2 ? Pool::Geometry : Pool::RayTracing; }
int class_tier(size_t c) { return c == 2 ? D3D12_TILED_RESOURCES_TIER_2 : D3D12_TILED_RESOURCES_TIER_1; }

uint64_t now_us() {
    static const auto start = std::chrono::steady_clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
}

struct Chunk {
    uint32_t users = 0;
    void* tiles = nullptr;  // heaps.cpp tiles
    bool mapped = false;
    std::optional<uint64_t> idle_at;
};

struct Entry {
    ID3D12Resource* resource = nullptr;
    uint64_t chunk = 0, width = 0;
    size_t cls = 0;
    std::map<uint32_t, Chunk> chunks;
    bool dead = false;
};

struct Registry {
    std::map<uint64_t, Entry> buffers;
    uint64_t next = 0;
    std::set<std::pair<uint64_t, uint32_t>> to_map;
    std::deque<std::tuple<uint64_t, uint64_t, uint32_t>> idle;
    std::vector<uint64_t> dead;
};

std::mutex g_lock;
Registry g_r;
std::atomic<bool> g_pending{false};
std::atomic<int32_t> g_tier{-1};
std::atomic<uint64_t> g_buffers[CLASSES], g_reserved[CLASSES], g_held[CLASSES], g_mapped[CLASSES], g_whole[CLASSES],
    g_refused[CLASSES], g_maps[CLASSES], g_unmaps[CLASSES];

int32_t tier(ID3D12Device* device) {
    int32_t known = g_tier.load(std::memory_order_relaxed);
    if (known >= 0) return known;
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    int32_t t = SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof options))
                    ? int32_t(options.TiledResourcesTier)
                    : 0;
    if (t >= D3D12_TILED_RESOURCES_TIER_1 && env_set("VICIOUS_RT_WHOLE")) {
        logf(Level::Info, TARGET,
             "VICIOUS_RT_WHOLE: ray tracing's structure memory and positions' pool are made whole although the host "
             "device has tiled resources tier={}",
             t);
        g_tier.store(0, std::memory_order_relaxed);
        return 0;
    }
    g_tier.store(t, std::memory_order_relaxed);
    if (t < D3D12_TILED_RESOURCES_TIER_1)
        logf(Level::Warn, TARGET,
             "no tiled resources on the host device: ray tracing's structure memory and positions' pool and the buffers "
             "of streamed geometry are made whole tier={}",
             t);
    else
        logf(Level::Info, TARGET,
             "tiled resources on the host device: ray tracing's structure memory and positions' pool are reserved "
             "buffers, mapped where they are used; the buffers of streamed geometry too from tier 2 tier={}",
             t);
    return t;
}

void release_span(uint64_t id, uint32_t first, uint32_t last) {
    auto it = g_r.buffers.find(id);
    if (it == g_r.buffers.end()) return;
    Entry& e = it->second;
    uint64_t now = now_us();
    for (uint32_t c = first; c <= last; c++) {
        auto k = e.chunks.find(c);
        if (k == e.chunks.end()) continue;
        if (k->second.users) k->second.users--;
        if (k->second.users > 0) continue;
        if (k->second.mapped) {
            k->second.idle_at = now;
            g_r.idle.emplace_back(now, id, c);
            g_pending.store(true, std::memory_order_release);
        } else {
            vicious_gpu_heaps_tiles_drop(k->second.tiles);
            e.chunks.erase(k);
            g_r.to_map.erase({id, c});
            g_held[e.cls].fetch_sub(e.chunk, std::memory_order_relaxed);
        }
        if (c == UINT32_MAX) break;
    }
}

struct Op {
    ID3D12Resource* resource;  // referenced
    uint32_t tile, tiles;
    ID3D12Heap* heap;  // borrowed from tiles that live past the call; null: unmap
    uint32_t heap_tile;
};

void update(ID3D12CommandQueue* queue, std::vector<Op>& ops) {
    auto key = [](const Op& o) { return std::pair{size_t(o.resource), size_t(o.heap)}; };
    std::stable_sort(ops.begin(), ops.end(), [&](const Op& a, const Op& b) { return key(a) < key(b); });
    for (size_t i = 0; i < ops.size();) {
        size_t j = i;
        while (j < ops.size() && key(ops[j]) == key(ops[i])) j++;
        std::vector<D3D12_TILED_RESOURCE_COORDINATE> coords;
        std::vector<D3D12_TILE_REGION_SIZE> sizes;
        std::vector<D3D12_TILE_RANGE_FLAGS> flags;
        std::vector<UINT> offsets, counts;
        for (size_t k = i; k < j; k++) {
            coords.push_back({ops[k].tile, 0, 0, 0});
            D3D12_TILE_REGION_SIZE size{};
            size.NumTiles = ops[k].tiles;
            sizes.push_back(size);
            flags.push_back(ops[k].heap ? D3D12_TILE_RANGE_FLAG_NONE : D3D12_TILE_RANGE_FLAG_NULL);
            offsets.push_back(ops[k].heap ? ops[k].heap_tile : 0);
            counts.push_back(ops[k].tiles);
        }
        UINT n = UINT(j - i);
        queue->UpdateTileMappings(ops[i].resource, n, coords.data(), sizes.data(), ops[i].heap, n, flags.data(),
                                  offsets.data(), counts.data(), D3D12_TILE_MAPPING_FLAG_NONE);
        i = j;
    }
}

struct Sending {
    std::vector<Op>* ops;
};
void update_on(void* queue, void* ctx) {
    update(static_cast<ID3D12CommandQueue*>(queue), *static_cast<Sending*>(ctx)->ops);
}

// What a submission must keep alive until the card is past it.
struct Retired {
    std::vector<ID3D12Resource*> resources;
    std::vector<void*> tiles;
};
void retired_drop(void* ctx) {
    auto* r = static_cast<Retired*>(ctx);
    for (void* t : r->tiles) vicious_gpu_heaps_tiles_drop(t);
    for (auto* res : r->resources) res->Release();
    delete r;
}

}  // namespace

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

// ---- memory saver ----

// The rule for `kib` of installed RAM: the saver up to 32 GiB, the warning
// below it (0: not known, neither).
int32_t vicious_gpu_memory_saver_policy(uint64_t kib, int32_t warn) {
    constexpr uint64_t LIMIT = 32ull * 1024 * 1024;
    return warn ? (kib >= 1 && kib < LIMIT) : (kib >= 1 && kib <= LIMIT);
}

static int32_t saver_policy(int32_t warn) {
    static const uint64_t kib = [] {
        ULONGLONG k = 0;
        return GetPhysicallyInstalledSystemMemory(&k) ? uint64_t(k) : uint64_t(0);
    }();
    return vicious_gpu_memory_saver_policy(kib, warn);
}
static std::atomic<bool> g_saver{false};
// `choice`: 0 off, 1 on, -1 automatic.
void vicious_gpu_memory_saver_set(int32_t choice) {
    g_saver.store(choice < 0 ? saver_policy(0) != 0 : choice != 0, std::memory_order_relaxed);
}
int32_t vicious_gpu_memory_saver_enabled(void) { return g_saver.load(std::memory_order_relaxed) ? 1 : 0; }

// ---- reserved buffers ----

void vicious_gpu_sparse_whole(size_t cls) { g_whole[cls].fetch_add(1, std::memory_order_relaxed); }

// A reserved buffer of `size` in chunks of `chunk`: its id, resource
// (referenced) and width; 0 for none.
int32_t vicious_gpu_sparse_new(uint64_t size, uint64_t chunk, int32_t state, size_t cls, uint64_t* id, void** resource,
                               uint64_t* width_out) {
    ID3D12Device* device = host_device();
    if (!device || tier(device) < class_tier(cls) || chunk == 0 || chunk % TILE != 0) return 0;
    // Rounded up to whole chunks; a size that would pass 64 bits is refused.
    const uint64_t at_least = std::max<uint64_t>(size, 1);
    if (at_least > UINT64_MAX - (chunk - 1)) return 0;
    uint64_t width = (at_least + chunk - 1) / chunk * chunk;
    if (width / chunk > UINT32_MAX) return 0;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = width;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ID3D12Resource* made = nullptr;
    HRESULT hr = device->CreateReservedResource(&desc, D3D12_RESOURCE_STATES(state), nullptr, IID_PPV_ARGS(&made));
    if (FAILED(hr) || !made) {
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET, "a reserved buffer could not be made: made whole instead (said once) error={:#x} size={}",
                 uint32_t(hr), size);
        });
        return 0;
    }
    {
        std::lock_guard hold(g_lock);
        *id = g_r.next++;
        Entry e;
        e.resource = made;
        made->AddRef();
        e.chunk = chunk;
        e.width = width;
        e.cls = cls;
        g_r.buffers.emplace(*id, std::move(e));
    }
    g_buffers[cls].fetch_add(1, std::memory_order_relaxed);
    g_reserved[cls].fetch_add(width, std::memory_order_relaxed);
    *resource = made;
    *width_out = width;
    return 1;
}

// The buffer's owner let go of it: what is unmapped goes now, the rest at
// the next submission.
void vicious_gpu_sparse_drop(uint64_t id) {
    ID3D12Resource* ended = nullptr;
    {
        std::lock_guard hold(g_lock);
        auto it = g_r.buffers.find(id);
        if (it == g_r.buffers.end()) return;
        Entry& e = it->second;
        uint64_t freed = 0;
        for (auto k = e.chunks.begin(); k != e.chunks.end();) {
            if (k->second.mapped) {
                ++k;
                continue;
            }
            vicious_gpu_heaps_tiles_drop(k->second.tiles);
            k = e.chunks.erase(k);
            freed++;
        }
        g_held[e.cls].fetch_sub(freed * e.chunk, std::memory_order_relaxed);
        if (e.chunks.empty()) {
            g_reserved[e.cls].fetch_sub(e.width, std::memory_order_relaxed);
            g_buffers[e.cls].fetch_sub(1, std::memory_order_relaxed);
            ended = e.resource;
            g_r.buffers.erase(it);
        } else {
            e.dead = true;
            g_r.dead.push_back(id);
            g_pending.store(true, std::memory_order_release);
        }
    }
    if (ended) vicious_gpu_retire_resource(ended);
}

// Holds the chunks under `at`..`at + len`: their first and last; 0 when
// past the end or no heap memory was had.
int32_t vicious_gpu_sparse_span(uint64_t id, uint64_t at, uint64_t len, uint32_t* first_out, uint32_t* last_out) {
    ID3D12Device* device = host_device();
    if (!device) return 0;
    std::lock_guard hold(g_lock);
    auto it = g_r.buffers.find(id);
    if (it == g_r.buffers.end()) return 0;
    Entry& e = it->second;
    if (at >= e.width) return 0;
    // An oversized span covers the rest of the buffer, never wraps to an
    // earlier chunk.
    const uint64_t span = std::max<uint64_t>(len, 1);
    uint64_t end = span > e.width - at ? e.width : at + span;
    uint32_t first = uint32_t(at / e.chunk), last = uint32_t((end - 1) / e.chunk);
    for (uint32_t c = first; c <= last; c++) {
        auto k = e.chunks.find(c);
        if (k != e.chunks.end()) {
            k->second.users++;
            k->second.idle_at.reset();
            continue;
        }
        void* tiles = vicious_gpu_heaps_tiles(device, size_t(HeapKind::Card), size_t(class_pool(e.cls)), e.chunk);
        if (!tiles) {
            if (c > first) release_span(id, first, c - 1);
            g_refused[e.cls].fetch_add(1, std::memory_order_relaxed);
            static std::once_flag said;
            std::call_once(said, [&] {
                logf(Level::Warn, TARGET,
                     "no heap memory for a chunk of a reserved buffer: what would use it is refused (said once, "
                     "counted) bytes={}",
                     e.chunk);
            });
            return 0;
        }
        // (class 1: ray-tracing structures)
        if (e.cls == 1) vicious_gpu_heaps_tiles_structures(device, tiles);
        Chunk ch;
        ch.users = 1;
        ch.tiles = tiles;
        e.chunks.emplace(c, ch);
        g_r.to_map.insert({id, c});
        g_held[e.cls].fetch_add(e.chunk, std::memory_order_relaxed);
    }
    if (!g_r.to_map.empty()) g_pending.store(true, std::memory_order_release);
    *first_out = first;
    *last_out = last;
    return 1;
}

void vicious_gpu_sparse_release(uint64_t id, uint32_t first, uint32_t last) {
    std::lock_guard hold(g_lock);
    release_span(id, first, last);
}

// Before a submission: maps what was asked, unmaps what idled, ends what
// was let go.
void vicious_gpu_sparse_send(void) {
    if (!g_pending.load(std::memory_order_acquire)) return;
    uint64_t now = now_us();
    std::vector<Op> maps, unmaps;
    bool geometry = false;
    auto* retired = new Retired;
    {
        std::lock_guard hold(g_lock);
        auto to_map = std::move(g_r.to_map);
        g_r.to_map.clear();
        for (auto [id, c] : to_map) {
            auto it = g_r.buffers.find(id);
            if (it == g_r.buffers.end()) continue;
            Entry& e = it->second;
            auto k = e.chunks.find(c);
            if (k == e.chunks.end() || k->second.mapped) continue;
            k->second.mapped = true;
            geometry = geometry || e.cls == 2;
            uint32_t tiles = uint32_t(e.chunk / TILE);
            e.resource->AddRef();
            maps.push_back({e.resource, c * tiles, tiles, static_cast<ID3D12Heap*>(vicious_gpu_heaps_tiles_heap(k->second.tiles)),
                            uint32_t(vicious_gpu_heaps_tiles_at(k->second.tiles) / TILE)});
            g_mapped[e.cls].fetch_add(1, std::memory_order_relaxed);
            g_maps[e.cls].fetch_add(1, std::memory_order_relaxed);
        }
        const uint64_t idle_for = g_r.idle.empty() ? IDLE_US : idle_us();
        while (!g_r.idle.empty()) {
            auto [at, id, c] = g_r.idle.front();
            if (at + idle_for > now) break;
            g_r.idle.pop_front();
            auto it = g_r.buffers.find(id);
            if (it == g_r.buffers.end() || it->second.dead) continue;
            Entry& e = it->second;
            auto k = e.chunks.find(c);
            if (k == e.chunks.end() || !k->second.mapped || k->second.users != 0 || k->second.idle_at != at) continue;
            uint32_t tiles = uint32_t(e.chunk / TILE);
            e.resource->AddRef();
            unmaps.push_back({e.resource, c * tiles, tiles, nullptr, 0});
            retired->tiles.push_back(k->second.tiles);
            e.chunks.erase(k);
            g_mapped[e.cls].fetch_sub(1, std::memory_order_relaxed);
            g_unmaps[e.cls].fetch_add(1, std::memory_order_relaxed);
            g_held[e.cls].fetch_sub(e.chunk, std::memory_order_relaxed);
        }
        auto dead = std::move(g_r.dead);
        g_r.dead.clear();
        for (uint64_t id : dead) {
            auto it = g_r.buffers.find(id);
            if (it == g_r.buffers.end()) continue;
            Entry e = std::move(it->second);
            g_r.buffers.erase(it);
            uint32_t tiles = uint32_t(e.chunk / TILE);
            for (auto& [c, k] : e.chunks) {
                e.resource->AddRef();
                unmaps.push_back({e.resource, c * tiles, tiles, nullptr, 0});
                retired->tiles.push_back(k.tiles);
                g_mapped[e.cls].fetch_sub(1, std::memory_order_relaxed);
                g_unmaps[e.cls].fetch_add(1, std::memory_order_relaxed);
                g_held[e.cls].fetch_sub(e.chunk, std::memory_order_relaxed);
            }
            g_reserved[e.cls].fetch_sub(e.width, std::memory_order_relaxed);
            g_buffers[e.cls].fetch_sub(1, std::memory_order_relaxed);
            retired->resources.push_back(e.resource);
        }
        g_pending.store(!g_r.to_map.empty() || !g_r.idle.empty() || !g_r.dead.empty(), std::memory_order_release);
    }
    if (!unmaps.empty()) {
        Sending s{&unmaps};
        vicious_gpu_tiles_send(1, update_on, &s);
    }
    if (!maps.empty()) {
        Sending s{&maps};
        vicious_gpu_tiles_send(0, update_on, &s);
    }
    for (auto& o : maps) o.resource->Release();
    for (auto& o : unmaps) o.resource->Release();
    if (geometry) vicious_gpu_geometry_tiles_sent();
    if (!retired->tiles.empty() || !retired->resources.empty())
        vicious_gpu_retire_with(retired_drop, retired);
    else
        delete retired;
}

// tier, buffers, reserved, held, mapped, whole, refused, maps, unmaps.
void vicious_gpu_sparse_counts(size_t cls, uint64_t out[9]) {
    out[0] = uint64_t(std::max(g_tier.load(std::memory_order_relaxed), 0));
    out[1] = g_buffers[cls].load(std::memory_order_relaxed);
    out[2] = g_reserved[cls].load(std::memory_order_relaxed);
    out[3] = g_held[cls].load(std::memory_order_relaxed);
    out[4] = g_mapped[cls].load(std::memory_order_relaxed);
    out[5] = g_whole[cls].load(std::memory_order_relaxed);
    out[6] = g_refused[cls].load(std::memory_order_relaxed);
    out[7] = g_maps[cls].exchange(0, std::memory_order_relaxed);
    out[8] = g_unmaps[cls].exchange(0, std::memory_order_relaxed);
}

}  // extern "C"
