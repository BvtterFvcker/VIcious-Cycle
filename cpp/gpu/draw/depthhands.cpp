// Flat ground's far-map and its twin: who carries baskets between them for nothing.
//
// Big beast says "now spells scratch far-map", and trail carries all far-map holds into twin before head spell. But
// some spells of the tribe scratch each dot all over again, whatever lay there, and some more never touch stamp ground
// at all. So basket waits at trail (`HostList::twin_in`) till who comes next is known: spell that lays all anew lets
// basket fall, spell that leaves stamp ground alone lets it wait on, any other gets it first, as ever.
// Where big beast grabs far-map home and basket still waits, nobody scratched: both walks fall.
//
// VICIOUS_DEPTH_HOLD=0: each basket walks at once. =2: calls out each spell that comes while baskets wait, one time,
// with its packs and far-maps its nests of second table point at.
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <format>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>

#include "bridge/gpuhost.h"
#include "gpu/draw/draw.h"
#include "gpu/draw/drawlist.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::draw {

namespace {

// Eight grunt words a nest.
constexpr uint32_t DWORDS = 8;

// What stones say of what spell scratches.
enum class Bound {
    // Nothing: whole of its packs.
    None,
    // First two grunt words: how far each way.
    Size,
    // Fourth grunt word: which slice, on top of pack's own.
    Slice,
};

struct Spell {
    std::string_view hash;
    // Stone table its nests lie in.
    uint32_t table;
    // Nests it scratches far-maps thru.
    std::array<uint32_t, 2> nests;
    uint32_t many;
    // Dots each way one pack lays all over; 0: just some.
    uint32_t dots;
    Bound bound;
    // Nest of those stones.
    uint32_t stones;
    // Nest it drinks a far-map thru; NOBODY: none.
    uint32_t drinks;
};
constexpr uint32_t NOBODY = UINT32_MAX;
constexpr Spell SPELLS[] = {
    {"f0c91b4d2578f5bf", 1, {2, 6}, 2, 8, Bound::None, 0, NOBODY},
    {"53bf43a0abccda0e", 1, {1, 0}, 1, 8, Bound::Size, 2, NOBODY},
    {"bad01f53f53248e5", 1, {5, 0}, 1, 0, Bound::None, 0, NOBODY},
    // Shadow map laid from half as many dots: each hunter two by two.
    {"ec982aaadc623a49", 0, {1, 0}, 1, 32, Bound::Slice, 2, 0},
    // Tallies of coming paint strokes emptied: no weave at all.
    {"9146291b38ea9ce1", 0, {0, 0}, 0, 0, Bound::None, 0, NOBODY},
};

// What next spell does to stamp ground (or, of far-map without one, to farness).
enum Does : int32_t { MakeIt = 0, Drop = 1, Stays = 2 };

bool stamps(uint32_t format) {
    return (format >= DXGI_FORMAT_R8_TYPELESS && format <= DXGI_FORMAT_R8_SINT) || format == DXGI_FORMAT_X24_TYPELESS_G8_UINT ||
           format == DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
}

bool covers(const State& state, const Spell& s, const std::array<uint32_t, 3>& groups, uint32_t width, uint32_t height) {
    if (!s.dots || uint64_t(groups[0]) * s.dots < width || uint64_t(groups[1]) * s.dots < height || !groups[2]) return false;
    if (s.bound == Bound::None) return true;
    const auto stones = state.table_view(true, s.table, s.stones * DWORDS);
    uint32_t said[4] = {};
    const size_t bytes = s.bound == Bound::Size ? 8 : 16;
    if (!stones || stones->kind != descriptor::ViewKind::Constant || stones->b < bytes) return false;
    const auto from = mirror::pieces_readable_unwritten(stones->a, mirror::PieceReader::Constants);
    if (!from ||
        !mirror::read_title(reinterpret_cast<const uint8_t*>(uintptr_t(*from)), reinterpret_cast<uint8_t*>(said), bytes))
        return false;
    return s.bound == Bound::Size ? said[0] >= width && said[1] >= height : said[3] == 0;
}

// Far-map twin that nest's view points at, if any.
const resource::Made* pointed(const std::optional<descriptor::View>& view) {
    if (!view || (view->kind != descriptor::ViewKind::Unordered && view->kind != descriptor::ViewKind::Shader)) return nullptr;
    const void* const r = reinterpret_cast<const void*>(uintptr_t(view->a));
    if (!resource::resource_is_resource(r)) return nullptr;
    const resource::Made* const made = resource::resource_host_side(static_cast<const Object*>(r));
    return made && made->twin && made->host ? made : nullptr;
}

void call_out(const State& state, std::string_view hash, const std::array<uint32_t, 3>& groups) {
    static std::mutex lock;
    static std::set<std::string, std::less<>> named;
    {
        std::lock_guard hold(lock);
        if (named.size() >= 256 || !named.emplace(hash).second) return;
    }
    std::string nests;
    for (uint32_t table = 0; table < 2; table++)
        for (uint32_t nest = 0; nest < 16; nest++) {
            const auto view = state.table_view(true, table, nest * DWORDS);
            const resource::Made* const made = pointed(view);
            if (!made) continue;
            const D3D12_RESOURCE_DESC d = made->host->texture->GetDesc();
            nests += std::format(" {}.{}={} format {} of {}x{} levels {} slices {} {}", table, nest,
                                 view->kind == descriptor::ViewKind::Unordered ? "written" : "read",
                                 view->flags & 1 ? view->words[0] : 0, d.Width, d.Height, d.MipLevels, d.DepthOrArraySize,
                                 made->twin->through ? "two planes" : "one plane");
        }
    logf(Level::Debug, "vicious_gpu::host", "depth copies: {} comes while one waits, {}x{}x{} groups;{}", hash, groups[0],
         groups[1], groups[2], nests.empty() ? " no depth picture in its first entries" : nests);
}

// Why spell that could lay all anew gets its basket all same: what its stones said.
void call_short(const State& state, const Spell& s, bool own) {
    static std::atomic<uint64_t> times{0};
    const uint64_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
    if (!std::has_single_bit(n)) return;
    const auto stones = state.table_view(true, s.table, s.stones * DWORDS);
    const auto from = stones && stones->kind == descriptor::ViewKind::Constant
                          ? mirror::pieces_readable_unwritten(stones->a, mirror::PieceReader::Constants)
                          : std::nullopt;
    uint32_t said[4] = {};
    const bool read =
        from && mirror::read_title(reinterpret_cast<const uint8_t*>(uintptr_t(*from)), reinterpret_cast<uint8_t*>(said), 16);
    logf(Level::Debug, "vicious_gpu::host",
         "depth copies: {} gets its copy, {} times so far; constants {} of {} bytes {}: {:#x} {:#x} {:#x} {:#x}; reads the same "
         "picture: {}",
         s.hash, n, stones ? uint32_t(stones->kind) : 0, stones ? stones->b : 0, read ? "read" : "not readable", said[0],
         said[1], said[2], said[3], own);
}

}  // Namespace

void State::depth_hands(const HostList& list, std::string_view hash, const std::array<uint32_t, 3>& groups) const {
    static const bool calls = env("VICIOUS_DEPTH_HOLD") == "2";
    if (calls) call_out(*this, hash, groups);
    const auto s = std::find_if(std::begin(SPELLS), std::end(SPELLS), [&](const Spell& e) { return e.hash == hash; });
    if (s == std::end(SPELLS)) return;
    if (!s->many) {
        vicious_gpu_hostlist_twin_held(list.host, nullptr, Stays);
        return;
    }
    const resource::Made* const drunk = s->drinks == NOBODY ? nullptr : pointed(table_view(true, s->table, s->drinks * DWORDS));
    struct Found {
        const resource::Twin* twin = nullptr;
        int32_t does = Stays;
    };
    std::array<Found, 2> found;
    auto settle = [&] {
        // (Spell known whole: far-maps it no names are no business of it.)
        vicious_gpu_hostlist_twin_held(list.host, nullptr, Stays);
        if (drunk) vicious_gpu_hostlist_twin_held(list.host, drunk->twin.get(), MakeIt);
        for (const Found& f : found)
            if (f.twin) vicious_gpu_hostlist_twin_held(list.host, f.twin, f.does);
    };
    for (const uint32_t nest : std::span(s->nests).first(s->many)) {
        const auto view = table_view(true, s->table, nest * DWORDS);
        // (Nest that howls no weave: unknown which ground. All as ever.)
        if (!view || view->kind != descriptor::ViewKind::Unordered || !(view->flags & 1)) return;
        const void* const r = reinterpret_cast<const void*>(uintptr_t(view->a));
        if (!resource::resource_is_resource(r)) return;
        const resource::Made* const made = resource::resource_host_side(static_cast<const Object*>(r));
        if (!made || !made->twin || !made->host) continue;
        const resource::Twin* const twin = made->twin.get();
        Found& f = !found[0].twin || found[0].twin == twin ? found[0] : found[1];
        f.twin = twin;
        // Basket holds stamp ground where twin has two, else farness.
        const bool two = bool(twin->through);
        if (two != stamps(view->words[0])) {
            if (!two) f.does = MakeIt;
            continue;
        }
        const D3D12_RESOURCE_DESC d = made->host->texture->GetDesc();
        const bool own = drunk && drunk->twin.get() == twin;
        f.does = !own && covers(*this, *s, groups, uint32_t(d.Width), d.Height) ? Drop : MakeIt;
        if (calls && f.does == MakeIt) call_short(*this, *s, own);
    }
    settle();
}

}  // Namespace vicious::gpu::draw
