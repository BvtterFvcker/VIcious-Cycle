// The card memory of depth textures' colour twins, shared among them.
//
// The console lets a shader write a depth texture; the host does not, so each
// depth texture the title makes for both has a colour twin the shaders write
// (resource_host.cpp). There are some 350 of them, nearly all lamps' shadow
// maps, and a frame writes some 30; yet each held its memory all the time: 350
// MiB at the console's shadow sizes, 1,260 MiB at the largest.
//
// A twin holds something only while its texture is in the unordered access
// layout: the title's barrier into it copies the texture into the twin (or
// says that nothing in it counts), the one out of it copies the twin back, and
// a shader may write only between the two. So here a twin is a reserved
// texture, made at once with all its views, and has memory from the submission
// whose lists take its texture into that layout (or from its making, where the
// title made the texture in it) until all of it has left the layout again. Then
// it keeps the memory for as long as nobody else needs it: a use soon after
// finds it mapped.
//
// Memory passes from one twin to another only when the last submission that
// used the first has finished, and a while after: so the same few twins of
// every frame keep theirs. A copy fills a twin before anything reads it, or
// the title declared its contents undefined; the last user's texels are never
// looked at.

#include "gpu/memory/twinroom.h"

#include <algorithm>
#include <format>
#include <optional>
#include <utility>

#include "core/looks.h"
#include "core/steps.h"
#include "gpu/memory/shared.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::twins";
constexpr uint64_t TILE = D3D12_TILED_RESOURCE_TILE_SIZE_IN_BYTES;
constexpr uint32_t HEAP_TILES = 256;  // 16 MiB
// How mammoth long twin out of swing hoards cave from others, and how mammoth long till it trots home to fire spirit: long
// while there is room, for walk there and back is dear too; short when fire spirit is near its brim.
constexpr uint64_t KEEPS_MS = 250, IDLE_MS = 10'000, IDLE_TIGHT_MS = 3000;
// Most twins whose cave trots home in one hurl.
constexpr size_t BACK_A_SEND = 8;
// Hollow caves given to sky law in one hurl, and blinks past which walk home was dear.
constexpr size_t CAVES_A_SEND = 2;
constexpr uint64_t BACK_US = 500;
// Between two such hurls no fewer blinks than these: one sunrise has many hurls.
constexpr uint64_t BACK_EVERY_MS = 16;

struct Heap {
    ID3D12Heap* heap = nullptr;  // null: a place free for the next
    std::vector<uint64_t> taken;  // a bit a tile
    uint32_t tiles = 0, free = 0;

    bool is_taken(uint32_t t) const { return (taken[t >> 6] >> (t & 63) & 1) != 0; }
    void set(uint32_t at, uint32_t count, bool on) {
        for (uint32_t t = at; t < at + count; t++) {
            if (on)
                taken[t >> 6] |= 1ull << (t & 63);
            else
                taken[t >> 6] &= ~(1ull << (t & 63));
        }
        free += on ? 0u - count : count;
    }
};

std::mutex g_lock;
std::vector<Heap> g_heaps;
std::vector<TwinRoom*> g_rooms;
std::vector<TwinRoom*> g_wanted;
std::atomic<uint64_t> g_bytes{0};
std::atomic<uint64_t> g_whole{0};  // tiles all the twins would take

}  // namespace

struct TwinRooms {
    using Run = TwinRoom::Run;

    static void open_all(TwinRoom& r) {
        std::fill(r.open.begin(), r.open.end(), uint8_t(1));
        r.opens = uint32_t(r.open.size());
    }
    static void want(TwinRoom& r) {
        if (r.wanted || !r.runs.empty()) return;
        r.wanted = true;
        g_wanted.push_back(&r);
    }
    // The title's six words: the first mip or a subresource's number (all:
    // every one), and the counts of mips, slices and planes.
    static void turn(TwinRoom& r, const std::array<uint32_t, 6>& sub, bool into) {
        const auto one = [&](size_t s) {
            if (s >= r.open.size() || (r.open[s] != 0) == into) return;
            r.open[s] = into ? 1 : 0;
            r.opens += into ? 1u : ~0u;
        };
        if (sub[1] == 0) {
            if (sub[0] == UINT32_MAX)
                for (size_t s = 0; s < r.open.size(); s++) one(s);
            else
                one(sub[0]);
            return;
        }
        for (uint32_t z = sub[2]; z < sub[2] + std::max(sub[3], 1u) && z < r.slices; z++)
            for (uint32_t m = sub[0]; m < sub[0] + sub[1] && m < r.mips; m++) one(size_t(z) * r.mips + m);
    }
    static void free(TwinRoom& r) {
        for (const Run& run : r.runs) g_heaps[run.heap].set(run.at, run.count, false);
        r.runs.clear();
    }
    static bool idle(const TwinRoom& r, uint64_t done, uint64_t now, uint64_t for_ms) {
        return !r.runs.empty() && r.opens == 0 && r.submission <= done && r.at_ms + for_ms <= now;
    }
    // What is shouted at magic row with no knot held: things of its own hand, for twin may die meanwhile.
    struct Work {
        struct One {
            ID3D12Resource* texture = nullptr;  // Counted
            uint32_t tiles = 0;
            std::vector<Run> runs;  // Empty paw: its cave went home
        };
        std::vector<One> all;
        std::vector<ID3D12Heap*> heaps;  // By nest
        size_t maps = 0, unmaps = 0;
    };
    static void shout(Work& w, const TwinRoom& r) {
        r.texture->AddRef();
        w.all.push_back({r.texture, r.tiles, r.runs});
        (r.runs.empty() ? w.unmaps : w.maps)++;
    }
    static void unmap(ID3D12CommandQueue* queue, const Work::One& r) {
        const D3D12_TILED_RESOURCE_COORDINATE from{};
        D3D12_TILE_REGION_SIZE size{};
        size.NumTiles = r.tiles;
        const D3D12_TILE_RANGE_FLAGS none = D3D12_TILE_RANGE_FLAG_NULL;
        const UINT at = 0, count = r.tiles;
        queue->UpdateTileMappings(r.texture, 1, &from, &size, nullptr, 1, &none, &at, &count,
                                  D3D12_TILE_MAPPING_FLAG_NONE);
    }
    // One shout for each meat pile: mosaic pieces of others passed over.
    static void map(ID3D12CommandQueue* queue, const Work::One& r, const std::vector<ID3D12Heap*>& caves) {
        const D3D12_TILED_RESOURCE_COORDINATE from{};
        D3D12_TILE_REGION_SIZE size{};
        size.NumTiles = r.tiles;
        std::vector<D3D12_TILE_RANGE_FLAGS> flags;
        std::vector<UINT> at, count;
        std::vector<uint32_t> heaps;
        for (const Run& run : r.runs)
            if (std::find(heaps.begin(), heaps.end(), run.heap) == heaps.end()) heaps.push_back(run.heap);
        for (uint32_t h : heaps) {
            flags.clear(), at.clear(), count.clear();
            for (const Run& run : r.runs) {
                flags.push_back(run.heap == h ? D3D12_TILE_RANGE_FLAG_NONE : D3D12_TILE_RANGE_FLAG_SKIP);
                at.push_back(run.heap == h ? run.at : 0);
                count.push_back(run.count);
            }
            queue->UpdateTileMappings(r.texture, 1, &from, &size, caves[h], UINT(flags.size()), flags.data(), at.data(),
                                      count.data(), D3D12_TILE_MAPPING_FLAG_NONE);
        }
    }
    // (Caves let go stand head in it, so that what they give up is free for those that take.)
    static void work(void* queue, void* ctx) {
        auto* q = static_cast<ID3D12CommandQueue*>(queue);
        const Work& w = *static_cast<const Work*>(ctx);
        for (const Work::One& r : w.all)
            if (r.runs.empty()) unmap(q, r);
        for (const Work::One& r : w.all)
            if (!r.runs.empty()) map(q, r, w.heaps);
    }
    static uint64_t free_tiles() {
        uint64_t n = 0;
        for (const Heap& h : g_heaps)
            if (h.heap) n += h.free;
        return n;
    }
    // One heap more, made with no lock held (a twin's tiles may lie in several,
    // and a small one empties sooner): where the card has no
    // memory, what stands unused is let go first, twins among it.
    static std::optional<Heap> made() {
        ID3D12Device* device = host_device();
        if (!device) return std::nullopt;
        Heap h;
        h.tiles = h.free = HEAP_TILES;
        h.taken.assign(h.tiles / 64, 0);
        D3D12_HEAP_DESC d{};
        d.SizeInBytes = h.tiles * TILE;
        d.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
        d.Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
        d.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
        const HRESULT hr = vicious_gpu_card_asked(
            d.SizeInBytes, [&] { return device->CreateHeap(&d, IID_PPV_ARGS(&h.heap)); });
        if (FAILED(hr) || !h.heap) {
            logf(Level::Warn, TARGET, "no memory for the depth textures' twins error={:#010x} MiB={}", uint32_t(hr),
                 d.SizeInBytes >> 20);
            return std::nullopt;
        }
        vicious_gpu_card_rank(h.heap, VICIOUS_GPU_CARD_DRAWN);
        name(h.heap, "depth twins' shared memory");
        return h;
    }
    static void add(Heap&& h) {
        g_bytes.fetch_add(h.tiles * TILE, std::memory_order_relaxed);
        const auto place = std::find_if(g_heaps.begin(), g_heaps.end(), [](const Heap& at) { return !at.heap; });
        if (place != g_heaps.end())
            *place = std::move(h);
        else
            g_heaps.push_back(std::move(h));
        static core::Look GREW;
        GREW.seen(TARGET, "the depth textures' twins were given another piece of the card", [] {
            return std::format(" ({} MiB for {} twins, {} MiB if each had its own)",
                               g_bytes.load(std::memory_order_relaxed) >> 20, g_rooms.size(),
                               g_whole.load(std::memory_order_relaxed) * TILE >> 20);
        });
    }
    // `r`'s tiles, from the first heaps that have some free: so the last ones
    // empty.
    static void take(TwinRoom& r) {
        uint32_t left = r.tiles;
        for (uint32_t h = 0; h < g_heaps.size() && left != 0; h++) {
            Heap& heap = g_heaps[h];
            if (!heap.heap) continue;
            for (uint32_t t = 0; t < heap.tiles && left != 0 && heap.free != 0;) {
                if ((t & 63) == 0 && heap.taken[t >> 6] == UINT64_MAX) {
                    t += 64;
                    continue;
                }
                if (heap.is_taken(t)) {
                    t++;
                    continue;
                }
                uint32_t n = 1;
                while (n < left && t + n < heap.tiles && !heap.is_taken(t + n)) n++;
                heap.set(t, n, true);
                r.runs.push_back({h, t, n});
                left -= n;
                t += n;
            }
        }
    }

    // Each half minute: caves handed out and home, and longest walk.
    static void tell(size_t maps, size_t unmaps, uint64_t us) {
        static uint64_t n[4] = {}, said = 0;
        n[0] += maps, n[1] += unmaps, n[2] += us, n[3] = std::max(n[3], us);
        const uint64_t now = ms_since_start();
        if (now - said < 30'000) return;
        said = now;
        logf(Level::Info, "vicious_gpu::twinroom", "twins of depth pictures, the last 30 s: {} given their memory, {} gave it back, "
             "{:.1f} ms in all, the longest submission {:.2f} ms", n[0], n[1], double(n[2]) / 1000, double(n[3]) / 1000);
        for (uint64_t& v : n) v = 0;
    }

    static void send(uint64_t number) {
        std::vector<ID3D12Heap*> gone;
        std::unique_lock hold(g_lock);
        const uint64_t now = ms_since_start(), done = finished();
        while (!g_wanted.empty()) {
            uint64_t need = 0, have = free_tiles();
            for (const TwinRoom* r : g_wanted) need += r->tiles;
            for (const TwinRoom* r : g_rooms)
                if (need > have && idle(*r, done, now, KEEPS_MS)) have += r->tiles;
            if (need <= have) break;
            hold.unlock();
            std::optional<Heap> h = made();
            hold.lock();
            if (!h) break;
            add(std::move(*h));
        }
        Work w;
        std::vector<TwinRoom*> spare;  // out of use, the longest first
        size_t next = 0;
        if (!g_wanted.empty()) {
            for (TwinRoom* o : g_rooms)
                if (idle(*o, done, now, KEEPS_MS)) spare.push_back(o);
            std::sort(spare.begin(), spare.end(),
                      [](const TwinRoom* a, const TwinRoom* b) { return a->at_ms < b->at_ms; });
        }
        for (TwinRoom* r : std::exchange(g_wanted, {})) {
            while (free_tiles() < r->tiles && next < spare.size()) {
                free(*spare[next]);
                shout(w, *spare[next++]);
            }
            if (free_tiles() < r->tiles) {
                // It stays asked for: the next submission tries again.
                g_wanted.push_back(r);
                continue;
            }
            take(*r);
            r->wanted = false;
            r->submission = std::max(r->submission, number);
            r->at_ms = now;
            shout(w, *r);
        }
        // Cave out of swing for mammoth long trots home, longest out head. Not in offering that hands caves out: that one
        // has toil enough. No sooner than BACK_EVERY_MS behind last lot, and after lot that was dear half as many, till
        // cheap again.
        static size_t few = BACK_A_SEND;
        static uint64_t back_ms = 0;
        const bool turn = w.maps == 0 && now - back_ms >= BACK_EVERY_MS, lot = turn && w.unmaps == 0;
        if (turn) {
            const uint64_t rests = vicious_gpu_cardmem_may_grow(HEAP_TILES * TILE) != 0 ? IDLE_MS : IDLE_TIGHT_MS;
            std::vector<TwinRoom*> out;
            for (TwinRoom* r : g_rooms)
                if (idle(*r, done, now, rests)) out.push_back(r);
            const size_t n = std::min(out.size(), few);
            std::partial_sort(out.begin(), out.begin() + ptrdiff_t(n), out.end(),
                              [](const TwinRoom* a, const TwinRoom* b) { return a->at_ms < b->at_ms; });
            for (size_t i = 0; i < n; i++) {
                free(*out[i]);
                shout(w, *out[i]);
            }
            // (Two hollow caves a time: sky law sweeps each as it takes it home.)
            for (Heap& h : g_heaps) {
                if (gone.size() >= CAVES_A_SEND) break;
                if (!h.heap || h.free != h.tiles) continue;
                g_bytes.fetch_sub(h.tiles * TILE, std::memory_order_relaxed);
                gone.push_back(std::exchange(h.heap, nullptr));
            }
            if (!w.all.empty() || !gone.empty()) back_ms = now;
        }
        if (w.maps != 0)
            for (const Heap& h : g_heaps) w.heaps.push_back(h.heap);
        hold.unlock();
        if (!w.all.empty()) {
            const auto dawn = std::chrono::steady_clock::now();
            vicious_gpu_tiles_send(0, work, &w);
            const uint64_t us = uint64_t(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - dawn).count());
            if (lot) few = us > BACK_US ? std::max<size_t>(few / 2, 1) : std::min(few + 1, BACK_A_SEND);
            tell(w.maps, w.unmaps, us);
        }
        // (At tail of unmappings, that trot with this offering.)
        const auto drop = [](void* p) { static_cast<ID3D12Object*>(p)->Release(); };
        for (const Work::One& r : w.all) vicious_gpu_retire_with(drop, static_cast<ID3D12Object*>(r.texture));
        for (ID3D12Heap* h : gone) vicious_gpu_retire_with(drop, static_cast<ID3D12Object*>(h));
    }

    static void turns(const std::vector<TwinTurn>& list, uint64_t number) {
        if (list.empty()) return;
        std::lock_guard hold(g_lock);
        const uint64_t now = ms_since_start();
        for (const TwinTurn& t : list) {
            TwinRoom& r = *t.room;
            turn(r, t.sub, t.into);
            r.submission = number;
            r.at_ms = now;
            if (t.into) want(r);
        }
    }
};

TwinRoom::~TwinRoom() {
    {
        std::lock_guard hold(g_lock);
        TwinRooms::free(*this);
        std::erase(g_rooms, this);
        if (wanted) std::erase(g_wanted, this);
        g_whole.fetch_sub(tiles, std::memory_order_relaxed);
    }
    if (texture) texture->Release();
}

bool twinroom_on() {
    static const bool on = [] {
        if (!core::step_on("F9")) return false;
        ID3D12Device* device = host_device();
        D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
        if (!device || FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof options)) ||
            options.TiledResourcesTier < D3D12_TILED_RESOURCES_TIER_2) {
            logf(Level::Info, TARGET, "the card has no tiled textures; each depth texture's twin has its own memory");
            return false;
        }
        return true;
    }();
    return on;
}

bool twinroom_any() { return g_whole.load(std::memory_order_relaxed) != 0; }

std::shared_ptr<TwinRoom> twinroom_make(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, bool open,
                                        ID3D12Resource** texture) {
    *texture = nullptr;
    D3D12_RESOURCE_DESC d = desc;
    d.Alignment = 0;
    d.Layout = D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE;
    ID3D12Resource* made = nullptr;
    const HRESULT hr =
        device->CreateReservedResource(&d, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&made));
    if (FAILED(hr) || !made) {
        static core::Look REFUSED;
        REFUSED.seen(TARGET, "a twin could not share memory and has its own", [&] {
            return std::format(" (error {:#010x}, {}x{}x{} format {} levels {})", uint32_t(hr), d.Width, d.Height,
                               d.DepthOrArraySize, uint32_t(d.Format), d.MipLevels);
        });
        return nullptr;
    }
    UINT tiles = 0;
    device->GetResourceTiling(made, &tiles, nullptr, nullptr, nullptr, 0, nullptr);
    if (tiles == 0) {
        made->Release();
        return nullptr;
    }
    auto r = std::make_shared<TwinRoom>();
    r->texture = made;
    r->tiles = tiles;
    r->mips = std::max<uint32_t>(made->GetDesc().MipLevels, 1);
    r->slices = std::max<uint32_t>(d.DepthOrArraySize, 1);
    r->open.assign(size_t(r->mips) * r->slices, 0);
    made->AddRef();
    *texture = made;
    std::lock_guard hold(g_lock);
    g_rooms.push_back(r.get());
    g_whole.fetch_add(tiles, std::memory_order_relaxed);
    if (open) {
        TwinRooms::open_all(*r);
        r->at_ms = ms_since_start();
        TwinRooms::want(*r);
    }
    return r;
}

void twinroom_turns(const std::vector<TwinTurn>& turns, uint64_t number) { TwinRooms::turns(turns, number); }
void twinroom_send(uint64_t number) { TwinRooms::send(number); }
uint64_t twinroom_bytes() { return g_bytes.load(std::memory_order_relaxed); }

}  // namespace vicious::gpu::memory
