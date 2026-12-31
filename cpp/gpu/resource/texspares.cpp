// Flat rock. As herd gallops, two thousand pup skins breath hack and as many thrown on fire, and one stone cutter
// hacks them all, one at tail of other. Most of few shapes: skin just thrown skin one behind hunter grunts for for.
//
// Nobody wears stranger's painting: skin wanders in on rock when tail hunt that sniffed it over, and who grabs it
// paints it full belly before he points at it, as he with raw one. Rock grabs no cave: what lies that rock lies in
// caves that rock, trots head when cave wanted, and empty paw laid down from cave half hide hollow or emptied. Three
// breaths, next sun fire. VICIOUS_TEXTURE_SPARES 0: each skin trots on fire in one breath
#include "gpu/resource/texspares.h"

#include <algorithm>
#include <atomic>
#include <mutex>

#include "bridge/gpumem.h"
#include "core/steps.h"
#include "gpu/host/host.h"
#include "gpu/resource/texrock.h"

extern "C" {
int vicious_d3d12ma_heap_of(ID3D12Resource* texture, ID3D12Heap** heap, uint64_t* bytes);
bool vicious_d3d12ma_emptied(ID3D12Heap* heap);
uint64_t vicious_d3d12ma_taken_of(ID3D12Heap* heap, int* of);
void vicious_d3d12ma_way_on(uint64_t (*give)(ID3D12Heap* const* heaps, uint32_t n, int of, uint64_t wanted));
}

namespace vicious::gpu::resource {
namespace {

constexpr std::string_view TARGET = "vicious_gpu::texspares";
constexpr auto RELAXED = std::memory_order_relaxed;

constexpr uint64_t MOST = 64ull << 20, MOST_SHORT = 16ull << 20, LARGEST = 8ull << 20, GIVES = 4ull << 20;
constexpr size_t MANY = 2048, GIVES_MANY = 64;
constexpr uint64_t RESTS_MS = 3'000;

RockShape shape_of(const D3D12_RESOURCE_DESC& d) {
    return {d.Width, uint64_t(d.Height) << 32 | uint64_t(d.DepthOrArraySize) << 16 | d.MipLevels,
            uint64_t(d.Format) << 32 | uint64_t(d.Dimension), d.Alignment};
}

std::atomic<uint64_t> g_bytes{0};

using Skins = Rock<TexSpare>;
// (One rock for whole tribe, and knot of it. No moon let loose: tail skins thrown as night falls.)
struct TheRock {
    std::mutex knot;
    Skins skins;
};
TheRock& the_rock() {
    static TheRock* const one = new TheRock;
    return *one;
}
// (What done to it, under knot; what wandered in asleep trots on fire out of cave.)
template <typename F>
auto on_rock(F&& what) {
    TheRock& rock = the_rock();
    std::lock_guard g(rock.knot);
    auto got = what(rock.skins);
    g_bytes.store(rock.skins.bytes, RELAXED);
    return got;
}

std::atomic<uint64_t> g_tossed{0}, g_laid{0}, g_taken{0}, g_hollow{0}, g_swept{0}, g_worn{0}, g_said_ms{0};

bool on() {
    static const bool wanted = env("VICIOUS_TEXTURE_SPARES") != "0" && core::step_on("C7");
    return wanted;
}

// (Squinted at four sun times breath, no more.)
bool short_of_cave(uint64_t now) {
    static std::atomic<uint64_t> looked{0};
    static std::atomic<bool> was{false};
    if (now - looked.load(RELAXED) >= 250) {
        looked.store(now, RELAXED);
        vicious_gpu_figures f{};
        was.store(vicious_gpu_cardmem_figures(&f) != 0 && f.used > vicious_gpu_cardmem_target(&f), RELAXED);
    }
    return was.load(RELAXED);
}

// (Cave wanted: one that leaves hole of `wanted`, or head few of this clan asleep, or all from these caves. How much.)
uint64_t give(ID3D12Heap* const* caves, uint32_t n, int of, uint64_t wanted) {
    if (wanted) {
        const auto one = on_rock([&](Skins& r) { return r.hole(of, wanted); });
        return one ? one->bytes : 0;
    }
    const auto gone = on_rock([&](Skins& r) {
        return n == 0 ? r.give(of, GIVES, GIVES_MANY) : r.from(reinterpret_cast<const void* const*>(caves), n);
    });
    uint64_t bytes = 0;
    for (const auto& g : gone) bytes += g.bytes;
    return bytes;
}

void lay(const RockShape& shape, uint64_t bytes, int32_t mood, Com<ID3D12Resource> skin) {
    ID3D12Heap* cave = nullptr;
    uint64_t in_cave = 0;
    const int kind = vicious_d3d12ma_heap_of(skin.get(), &cave, &in_cave);
    if (kind < 0 || kind > 2 || !cave) return;
    if (vicious_d3d12ma_emptied(cave)) {
        g_swept.fetch_add(1, RELAXED);
        return;
    }
    int of = -1;
    const uint64_t full = vicious_d3d12ma_taken_of(cave, &of);
    if (full < vicious_gpu_texheap_block() / 4 * 3) {
        g_hollow.fetch_add(1, RELAXED);
        return;
    }
    static std::once_flag way;
    std::call_once(way, [] { vicious_d3d12ma_way_on(&give); });
    const uint64_t now = GetTickCount64(), most = short_of_cave(now) ? MOST_SHORT : MOST;
    const auto gone = on_rock([&](Skins& r) {
        r.put({shape, TexSpare{std::move(skin), bytes, mood}, in_cave, cave, of, now});
        return r.over(now, most, MANY, RESTS_MS);
    });
    g_laid.fetch_add(1, RELAXED);
    if (uint64_t said = g_said_ms.load(RELAXED); now - said >= 30'000 && g_said_ms.compare_exchange_strong(said, now, RELAXED) && said != 0)
        logf(Level::Info, TARGET, "streamed textures used again by shape: {} let go, {} of them kept a moment, {} taken for the next; not kept: "
                   "in a heap under three quarters full {}, in one being emptied {}; still held by somebody {}; {:.1f} MB rest now",
                   g_tossed.load(RELAXED), g_laid.load(RELAXED), g_taken.load(RELAXED), g_hollow.load(RELAXED), g_swept.load(RELAXED),
                   g_worn.load(RELAXED), double(g_bytes.load(RELAXED)) / 1048576.0);
}

// (Clutched by tail hunts that sniff it; when they over it falls, and falls on rock.)
struct Falls {
    RockShape shape{};
    uint64_t bytes = 0;
    int32_t mood = 0;
    Com<ID3D12Resource> skin;
    Falls(const RockShape& s, uint64_t b, int32_t m, Com<ID3D12Resource> k) : shape(s), bytes(b), mood(m), skin(std::move(k)) {}
    Falls(Falls&&) noexcept = default;
    Falls& operator=(Falls&&) noexcept = default;
    ~Falls() {
        if (skin) lay(shape, bytes, mood, std::move(skin));
    }
};

}  // Namespace

uint64_t texspares_bytes() { return g_bytes.load(RELAXED); }

bool texspares_fits(const D3D12_RESOURCE_DESC& d, uint64_t bytes) {
    return on() && bytes <= LARGEST && d.Flags == D3D12_RESOURCE_FLAG_NONE && d.SampleDesc.Count == 1 &&
           d.Layout == D3D12_TEXTURE_LAYOUT_UNKNOWN && d.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER;
}

void texspares_toss(const D3D12_RESOURCE_DESC& desc, uint64_t bytes, int32_t mood, Com<ID3D12Resource> skin) {
    g_tossed.fetch_add(1, RELAXED);
    host::retire_as(host::Retiring::PlacedTexture, bytes, Falls(shape_of(desc), bytes, mood, std::move(skin)));
}

void texspares_in(ID3D12Heap* const* caves, size_t n, uint64_t* bytes) {
    std::fill(bytes, bytes + n, 0);
    if (g_bytes.load(RELAXED) == 0) return;
    on_rock([&](Skins& r) {
        for (const auto& [_, l] : r.all)
            if (const auto at = std::find(caves, caves + n, l.cave); at != caves + n) bytes[at - caves] += l.bytes;
        return 0;
    });
}

void texspares_rest() {
    if (g_bytes.load(RELAXED) == 0) return;
    const uint64_t now = GetTickCount64(), most = short_of_cave(now) ? MOST_SHORT : MOST;
    const auto gone = on_rock([&](Skins& r) { return r.over(now, most, MANY, RESTS_MS); });
}

std::optional<TexSpare> texspares_take(const D3D12_RESOURCE_DESC& desc) {
    if (!on()) return std::nullopt;
    auto got = on_rock([&](Skins& r) { return r.take(shape_of(desc)); });
    if (!got) return std::nullopt;
    // (Broom came to its cave betwixt, or somebody still clutches it: on fire with it.)
    if (vicious_d3d12ma_emptied(static_cast<ID3D12Heap*>(const_cast<void*>(got->cave)))) return std::nullopt;
    got->it.skin->AddRef();
    if (got->it.skin->Release() != 1) {
        g_worn.fetch_add(1, RELAXED);
        return std::nullopt;
    }
    g_taken.fetch_add(1, RELAXED);
    return std::move(got->it);
}

}  // Namespace vicious::gpu::resource
