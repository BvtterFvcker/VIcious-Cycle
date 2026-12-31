// Reserved buffers mapped where they are used: ray tracing's structure
// memory and positions' pool (tiled resources tier 1), and the buffers of
// streamed geometry (tier 2). A buffer is cut in chunks; a span of it in
// use holds its chunks, each a run of tiles from `heaps.cpp`, mapped at the
// next submission. A chunk no span holds is unmapped after 2 s idle (0.5 s
// while the card is over Windows' figure, step 8.7s).
//
// Also the memory saver's choice (`memory_saver`): on by default with up to
// 32 GiB of RAM installed.

#include <condition_variable>
#include <deque>
#include <map>
#include <set>
#include <tuple>

#include "gpu/letgo.h"
#include "gpu/memory/shared.h"

#include "core/steps.h"
#include "core/tally.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::sparse";
constexpr uint64_t TILE = D3D12_TILED_RESOURCE_TILE_SIZE_IN_BYTES;
// How long a chunk nothing holds stays mapped, by the card's room: while there
// is some it waits for its next user (a chunk unmapped has its send go behind
// the compute queue's work, and the next use maps one again); past where the
// card is full its memory goes back before Windows pages something else out
// (step 8.7s, VICIOUS_SPARSE_PRESSURE_IDLE).
constexpr uint64_t IDLE_US = 2'000'000, ROOMY_IDLE_US = 20'000'000, PRESSURE_IDLE_US = 500'000;
constexpr uint64_t ROOMY = 512ull << 20;
// The most chunks unmapped by one send.
constexpr size_t UNMAPS_A_SEND = 16;

uint64_t idle_us() {
    static const bool on = vicious::core::step_on("8.7s", "VICIOUS_SPARSE_PRESSURE_IDLE",
                                                  "idle sparse chunks unmapped after 0.5 s where the card is full");
    // The card's figures read at most every 50 ms.
    static std::atomic<uint64_t> looked_ms{0};
    static std::atomic<uint64_t> idle{IDLE_US};
    const uint64_t now = ms_since_start();
    if (now >= looked_ms.load(std::memory_order_relaxed) + 50) {
        looked_ms.store(now, std::memory_order_relaxed);
        const std::optional<Figures> f = figures();
        idle.store(!f                               ? IDLE_US
                   : f->used > f->full()            ? (on ? PRESSURE_IDLE_US : IDLE_US)
                   : f->used + ROOMY <= f->target() ? ROOMY_IDLE_US
                                                    : IDLE_US,
                   std::memory_order_relaxed);
    }
    return idle.load(std::memory_order_relaxed);
}
constexpr size_t CLASSES = 3;  // positions, structures, geometry

Pool class_pool(size_t c) { return c == 2 ? Pool::Geometry : Pool::RayTracing; }
int class_tier(size_t c) { return c == 2 ? D3D12_TILED_RESOURCES_TIER_2 : D3D12_TILED_RESOURCES_TIER_1; }

// VICIOUS_GEOMETRY_WHOLE (off unless 1 or on): on a card with at least
// GEOMETRY_WHOLE_BYTES of its own memory, the buffers of streamed geometry's
// pieces are made whole in card memory instead of reserved and tile-mapped,
// so no tile mapping on the graphics queue holds the copy queue's uploads of
// pieces behind it. Costs card memory, so only where there is plenty: 14 GiB,
// so 16 GB cards whose driver keeps a few dozen MiB back qualify while 8-12 GB
// cards keep tile mapping. Said once, the first time it applies.
constexpr uint64_t GEOMETRY_WHOLE_BYTES = 14ull << 30;

bool geometry_whole() {
    static const bool asked = [] {
        const std::string v = env("VICIOUS_GEOMETRY_WHOLE");
        return v == "1" || v == "on";
    }();
    if (!asked) return false;
    const uint64_t own = card_own_bytes();
    if (own < GEOMETRY_WHOLE_BYTES) return false;
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Info, TARGET,
             "streamed geometry buffers made whole in card memory, not tile-mapped: the card has {} MB of its own, "
             "14 GiB or more (VICIOUS_GEOMETRY_WHOLE)",
             own >> 20);
    });
    return true;
}

uint64_t now_us() {
    static const auto start = std::chrono::steady_clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
}

struct Chunk {
    uint32_t users = 0;
    void* tiles = nullptr;  // heaps.cpp tiles; null while they are made and where none were had
    // One of its users has its tiles made, with g_lock let go.
    bool making = false;
    bool mapped = false;
    // The mapping has run once the card is past this submission.
    uint64_t runs_with = 0;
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

// Protects the registry only: tiles are made and dropped with it let go (a
// heap's making and its end are driver calls, and each submission takes it).
std::mutex g_lock;
// Signalled when the tiles of chunks were made, or could not be.
std::condition_variable g_tiles_made;
Registry g_r;
std::atomic<bool> g_pending{false};
// Lumps carried over river, till fire spirit has moved their pegs: whose, from where to where, with which offering.
struct Moving {
    const ID3D12Resource* resource;
    uint64_t from, to, runs_with;
};
std::vector<Moving> g_moving;  // g_lock
std::atomic<bool> g_any_moving{false};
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

// Lets chunks first to last go, under g_lock: tiles of a chunk never mapped
// that nothing holds any more go to `gone`, which the caller drops after it.
void release_span(uint64_t id, uint32_t first, uint32_t last, std::vector<void*>& gone) {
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
            if (k->second.tiles) {
                gone.push_back(k->second.tiles);
                g_r.to_map.erase({id, c});
                g_held[e.cls].fetch_sub(e.chunk, std::memory_order_relaxed);
            }
            e.chunks.erase(k);
        }
        if (c == UINT32_MAX) break;
    }
}

void drop_tiles(const std::vector<void*>& gone) {
    for (void* t : gone) vicious_gpu_heaps_tiles_drop(t);
}

struct Op {
    ID3D12Resource* resource;  // referenced
    uint32_t tile, tiles;
    ID3D12Heap* heap;  // borrowed from tiles that live past the call; null: unmap
    uint32_t heap_tile;
};

// One call for each buffer and heap; tiles that go on from the ones before
// them, in the buffer and in the heap (an unmapping has no heap), in one
// region with them.
void update(ID3D12CommandQueue* queue, std::vector<Op>& ops) {
    auto key = [](const Op& o) { return std::pair{size_t(o.resource), size_t(o.heap)}; };
    std::stable_sort(ops.begin(), ops.end(), [&](const Op& a, const Op& b) {
        return std::tuple{key(a), a.tile} < std::tuple{key(b), b.tile};
    });
    std::vector<D3D12_TILED_RESOURCE_COORDINATE> coords;
    std::vector<D3D12_TILE_REGION_SIZE> sizes;
    std::vector<D3D12_TILE_RANGE_FLAGS> flags;
    std::vector<UINT> offsets, counts;
    for (size_t i = 0; i < ops.size();) {
        size_t j = i;
        while (j < ops.size() && key(ops[j]) == key(ops[i])) j++;
        coords.clear(), sizes.clear(), flags.clear(), offsets.clear(), counts.clear();
        for (size_t k = i; k < j; k++) {
            if (k != i && ops[k].tile == coords.back().X + counts.back() &&
                (!ops[k].heap || ops[k].heap_tile == offsets.back() + counts.back())) {
                counts.back() += ops[k].tiles;
                sizes.back().NumTiles = counts.back();
                continue;
            }
            coords.push_back({ops[k].tile, 0, 0, 0});
            D3D12_TILE_REGION_SIZE size{};
            size.NumTiles = ops[k].tiles;
            sizes.push_back(size);
            flags.push_back(ops[k].heap ? D3D12_TILE_RANGE_FLAG_NONE : D3D12_TILE_RANGE_FLAG_NULL);
            offsets.push_back(ops[k].heap ? ops[k].heap_tile : 0);
            counts.push_back(ops[k].tiles);
        }
        const UINT n = UINT(coords.size());
        // (What these calls cost the thread that submits.)
        static core::Tally tally;
        const auto from = core::Tally::Clock::now();
        queue->UpdateTileMappings(ops[i].resource, n, coords.data(), sizes.data(), ops[i].heap, n, flags.data(),
                                  offsets.data(), counts.data(), D3D12_TILE_MAPPING_FLAG_NONE);
        tally.done(TARGET, "tile mappings", from, n);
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
namespace letgo = vicious::gpu::letgo;

extern "C" {

// ---- memory saver ----

// Rule for `kib` of installed RAM: saver up to 32 GiB (0: not smelled, none).
int32_t vicious_gpu_memory_saver_policy(uint64_t kib) {
    constexpr uint64_t LIMIT = 32ull * 1024 * 1024;
    return kib >= 1 && kib <= LIMIT;
}

static int32_t saver_policy() {
    static const uint64_t kib = [] {
        ULONGLONG k = 0;
        return GetPhysicallyInstalledSystemMemory(&k) ? uint64_t(k) : uint64_t(0);
    }();
    return vicious_gpu_memory_saver_policy(kib);
}
static std::atomic<bool> g_saver{false};
// `choice`: 0 off, 1 on, -1 automatic.
void vicious_gpu_memory_saver_set(int32_t choice) {
    g_saver.store(choice < 0 ? saver_policy() != 0 : choice != 0, std::memory_order_relaxed);
}
int32_t vicious_gpu_memory_saver_enabled(void) { return g_saver.load(std::memory_order_relaxed) ? 1 : 0; }

// ---- reserved buffers ----

void vicious_gpu_sparse_whole(size_t cls) { g_whole[cls].fetch_add(1, std::memory_order_relaxed); }

// A reserved buffer of `size` in chunks of `chunk`: its id, resource
// (referenced) and width; 0 for none.
int32_t vicious_gpu_sparse_new(uint64_t size, uint64_t chunk, int32_t state, size_t cls, uint64_t* id, void** resource,
                               uint64_t* width_out) {
    ID3D12Device* device = host_device();
    // VICIOUS_GEOMETRY_WHOLE: the caller makes it whole.
    if (cls == 2 && device && geometry_whole()) return 0;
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
    std::vector<void*> gone;
    {
        std::lock_guard hold(g_lock);
        auto it = g_r.buffers.find(id);
        if (it == g_r.buffers.end()) return;
        Entry& e = it->second;
        for (auto k = e.chunks.begin(); k != e.chunks.end();) {
            if (k->second.mapped) {
                ++k;
                continue;
            }
            gone.push_back(k->second.tiles);
            k = e.chunks.erase(k);
        }
        g_held[e.cls].fetch_sub(gone.size() * e.chunk, std::memory_order_relaxed);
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
    drop_tiles(gone);
    if (ended) vicious_gpu_retire_resource(ended);
}

// Holds the chunks under `at`..`at + len`: their first and last; 0 when
// past the end or no heap memory was had. The caller keeps the buffer
// (vicious_gpu_sparse_drop) for the call.
//
// Tiles are made with the lock let go, by the first to hold a chunk; another
// that comes to hold it meanwhile waits for them here, as its bytes must be
// mapped by its next submission.
int32_t vicious_gpu_sparse_span(uint64_t id, uint64_t at, uint64_t len, uint32_t* first_out, uint32_t* last_out) {
    ID3D12Device* device = host_device();
    if (!device) return 0;
    std::unique_lock hold(g_lock);
    auto it = g_r.buffers.find(id);
    if (it == g_r.buffers.end()) return 0;
    Entry& e = it->second;
    if (at >= e.width) return 0;
    // An oversized span covers the rest of the buffer, never wraps to an
    // earlier chunk.
    const uint64_t span = std::max<uint64_t>(len, 1);
    uint64_t end = span > e.width - at ? e.width : at + span;
    uint32_t first = uint32_t(at / e.chunk), last = uint32_t((end - 1) / e.chunk);
    // (A held chunk and its buffer's entry stay where they are while the lock
    // is let go.)
    std::vector<Chunk*> make;
    std::vector<uint32_t> make_at;
    for (uint32_t c = first; c <= last; c++) {
        Chunk& k = e.chunks[c];
        k.users++;
        k.idle_at.reset();
        if (k.tiles || k.making) continue;
        k.making = true;
        make.push_back(&k);
        make_at.push_back(c);
    }
    if (!make.empty()) {
        hold.unlock();
        std::vector<void*> tiles(make.size(), nullptr);
        for (void*& t : tiles) {
            t = vicious_gpu_heaps_tiles(device, size_t(class_pool(e.cls)), e.chunk);
            if (!t) break;
            // (class 1: ray-tracing structures)
            if (e.cls == 1) vicious_gpu_heaps_tiles_structures(device, t);
        }
        hold.lock();
        for (size_t i = 0; i < make.size(); i++) {
            make[i]->making = false;
            make[i]->tiles = tiles[i];
            if (!tiles[i]) continue;
            g_r.to_map.insert({id, make_at[i]});
            g_held[e.cls].fetch_add(e.chunk, std::memory_order_relaxed);
        }
        g_pending.store(true, std::memory_order_release);
        g_tiles_made.notify_all();
    }
    bool whole = true;
    for (uint32_t c = first; c <= last && whole; c++) {
        Chunk& k = e.chunks.find(c)->second;
        g_tiles_made.wait(hold, [&] { return !k.making; });
        whole = k.tiles != nullptr;
    }
    if (!whole) {
        std::vector<void*> gone;
        release_span(id, first, last, gone);
        hold.unlock();
        drop_tiles(gone);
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
    *first_out = first;
    *last_out = last;
    return 1;
}

// Whether the card has run the mappings of the chunks `first` to `last`, held
// by the caller: another queue may write them then.
int32_t vicious_gpu_sparse_settled(uint64_t id, uint32_t first, uint32_t last) {
    const uint64_t finished = vicious_gpu_finished();
    std::lock_guard hold(g_lock);
    auto it = g_r.buffers.find(id);
    if (it == g_r.buffers.end()) return 0;
    for (uint32_t c = first; c <= last; c++) {
        auto k = it->second.chunks.find(c);
        if (k == it->second.chunks.end() || !k->second.mapped || k->second.runs_with > finished) return 0;
    }
    return 1;
}

void vicious_gpu_sparse_release(uint64_t id, uint32_t first, uint32_t last) {
    std::vector<void*> gone;
    {
        std::lock_guard hold(g_lock);
        release_span(id, first, last, gone);
    }
    drop_tiles(gone);
}

// Before a submission: maps what was asked, unmaps what idled, ends what
// was let go.
void vicious_gpu_sparse_send(void) {
    if (!g_pending.load(std::memory_order_acquire)) return;
    uint64_t now = now_us();
    // (Called while a submission is made: the next one runs behind it.)
    const uint64_t runs_with = vicious_gpu_started() + 1;
    std::vector<Op> maps, unmaps;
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
            k->second.runs_with = runs_with;
            uint32_t tiles = uint32_t(e.chunk / TILE);
            e.resource->AddRef();
            maps.push_back({e.resource, c * tiles, tiles, static_cast<ID3D12Heap*>(vicious_gpu_heaps_tiles_heap(k->second.tiles)),
                            uint32_t(vicious_gpu_heaps_tiles_at(k->second.tiles) / TILE)});
            g_mapped[e.cls].fetch_add(1, std::memory_order_relaxed);
            g_maps[e.cls].fetch_add(1, std::memory_order_relaxed);
        }
        const uint64_t idle_for = g_r.idle.empty() ? IDLE_US : idle_us();
        while (!g_r.idle.empty() && unmaps.size() < UNMAPS_A_SEND) {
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
            if (letgo::on())
                letgo::gone(e.resource->GetGPUVirtualAddress() + uint64_t(c) * e.chunk, e.chunk, "tiles idle for a while");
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
                if (letgo::on())
                    letgo::gone(e.resource->GetGPUVirtualAddress() + uint64_t(c) * e.chunk, e.chunk, "tiles of an ended buffer");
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
    if (!retired->tiles.empty() || !retired->resources.empty())
        vicious_gpu_retire_with(retired_drop, retired);
    else
        delete retired;
}

// Is any of `at`..`at + len` of `resource` on its way over river: pebbles for it go behind it on same waiting row.
int32_t vicious_gpu_sparse_on_the_way(const void* resource, uint64_t at, uint64_t len) {
    if (!g_any_moving.load(std::memory_order_acquire)) return 0;
    const uint64_t finished = vicious_gpu_finished();
    std::lock_guard hold(g_lock);
    std::erase_if(g_moving, [&](const Moving& m) { return m.runs_with <= finished; });
    if (g_moving.empty()) g_any_moving.store(false, std::memory_order_release);
    return std::any_of(g_moving.begin(), g_moving.end(),
                       [&](const Moving& m) { return m.resource == resource && at < m.to && m.from < at + len; });
}

// Ahead of offering `number`, behind sparse_send: shape stones that were laid over river while fire spirit was full come
// home, those most hunters hold first. Four bags in one walk, one walk in twenty heartbeats' time, five times slower while
// no bed is free. Stones lie under same mark before and after, only peg below is moved.
void vicious_gpu_sparse_home(uint64_t number) {
    constexpr uint64_t EVERY_US = 50'000, FULL_US = 250'000, MOST = 4ull << 20;
    // (Only he who offers comes here, one at a time.)
    static uint64_t next = 0;
    static bool never = false;
    static uint32_t failed = 0;
    if (never || vicious_gpu_heaps_far_waiting() == 0) return;
    const uint64_t now = now_us();
    if (now < next) return;
    next = now + FULL_US;
    ID3D12Device* device = host_device();
    if (!device) return;
    struct Far {
        uint32_t users, chunk;
        uint64_t id, len;
        void* old;
        ID3D12Resource* resource = nullptr;
        void* tiles = nullptr;
    };
    std::vector<Far> far_ones;
    {
        std::lock_guard hold(g_lock);
        for (const auto& [id, e] : g_r.buffers) {
            if (e.cls != 2 || e.dead) continue;
            for (const auto& [c, k] : e.chunks)
                if (k.mapped && k.users != 0 && k.tiles && vicious_gpu_heaps_tiles_far(k.tiles) != 0)
                    far_ones.push_back({k.users, c, id, e.chunk, k.tiles, e.resource});
        }
        std::sort(far_ones.begin(), far_ones.end(), [](const Far& a, const Far& b) {
            return std::tuple{b.users, a.id, a.chunk} < std::tuple{a.users, b.id, b.chunk};
        });
        size_t n = 0;
        for (uint64_t bytes = 0; n < far_ones.size(); n++) {
            bytes += far_ones[n].len;
            if (n != 0 && bytes > MOST) break;
        }
        far_ones.resize(n);
        for (Far& f : far_ones) f.resource->AddRef();
    }
    if (far_ones.empty()) return;
    auto* retired = new Retired;
    for (Far& f : far_ones) retired->resources.push_back(f.resource);
    size_t beds = 0;
    while (beds < far_ones.size() && (far_ones[beds].tiles = vicious_gpu_heaps_tiles_home(device, far_ones[beds].len)) != nullptr) beds++;
    far_ones.resize(beds);
    // (New beds are looked at thru one long hide per cave, from first bed to last.)
    struct Hide {
        void* heap;
        uint64_t from, to;
        ID3D12Resource* buffer = nullptr;
    };
    std::vector<Hide> hides;
    const auto bed = [](const Far& f) { return std::pair{vicious_gpu_heaps_tiles_heap(f.tiles), vicious_gpu_heaps_tiles_at(f.tiles)}; };
    for (const Far& f : far_ones) {
        const auto [heap, at] = bed(f);
        auto h = std::find_if(hides.begin(), hides.end(), [&](const Hide& o) { return o.heap == heap; });
        if (h == hides.end())
            hides.push_back({heap, at, at + f.len});
        else
            h->from = std::min(h->from, at), h->to = std::max(h->to, at + f.len);
    }
    bool carried = beds != 0;
    for (Hide& h : hides) {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = h.to - h.from;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        carried = carried && SUCCEEDED(device->CreatePlacedResource(static_cast<ID3D12Heap*>(h.heap), h.from, &desc, D3D12_RESOURCE_STATE_COMMON,
                                                                    nullptr, IID_PPV_ARGS(&h.buffer)));
        if (h.buffer) retired->resources.push_back(h.buffer);
    }
    std::vector<vicious_gpu_copy_up> copies;
    if (carried) {
        for (const Far& f : far_ones) {
            const auto [heap, at] = bed(f);
            const Hide& h = *std::find_if(hides.begin(), hides.end(), [&](const Hide& o) { return o.heap == heap; });
            copies.push_back({0, h.buffer, f.resource, uint64_t(f.chunk) * f.len, at - h.from, f.len});
        }
        carried = vicious_gpu_host_tiles_home(number, copies.data(), copies.size()) != 0;
    }
    // (One stumble is no wall: eight in row are.)
    if (beds != 0 && !carried && ++failed == 8) {
        never = true;
        logf(Level::Warn, TARGET, "streamed geometry in the PC's memory cannot be moved on this device: it stays there until the title lets it go");
    }
    if (!carried) {
        for (const Far& f : far_ones) retired->tiles.push_back(f.tiles);
        vicious_gpu_retire_with(retired_drop, retired);
        return;
    }
    failed = 0;
    std::vector<Op> maps;
    uint64_t bytes = 0;
    {
        const uint64_t runs_with = vicious_gpu_started() + 1;
        std::lock_guard hold(g_lock);
        for (const Far& f : far_ones) {
            auto it = g_r.buffers.find(f.id);
            Chunk* k = nullptr;
            if (it != g_r.buffers.end() && !it->second.dead)
                if (auto at = it->second.chunks.find(f.chunk); at != it->second.chunks.end()) k = &at->second;
            // (Someone let it go meanwhile: bed goes back.)
            if (!k || !k->mapped || k->tiles != f.old) {
                retired->tiles.push_back(f.tiles);
                continue;
            }
            const uint32_t tiles = uint32_t(f.len / TILE);
            k->tiles = f.tiles;
            k->runs_with = runs_with;
            retired->tiles.push_back(f.old);
            const auto [heap, at] = bed(f);
            maps.push_back({f.resource, f.chunk * tiles, tiles, static_cast<ID3D12Heap*>(heap), uint32_t(at / TILE)});
            g_moving.push_back({f.resource, uint64_t(f.chunk) * f.len, (uint64_t(f.chunk) + 1) * f.len, runs_with});
            bytes += f.len;
        }
        if (!g_moving.empty()) g_any_moving.store(true, std::memory_order_release);
    }
    const size_t n = maps.size();
    if (n != 0) {
        Sending s{&maps};
        vicious_gpu_tiles_send(0, update_on, &s);
        vicious_gpu_heaps_far_home(n, bytes);
    }
    vicious_gpu_retire_with(retired_drop, retired);
    next = now + EVERY_US;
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
