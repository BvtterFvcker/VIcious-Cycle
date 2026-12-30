// The title's alias pool on the host: its resources' host copies share
// memory where the title has them share physical pages.
//
// The title's render targets, the other textures its passes write and its
// pass-lifetime buffers lie in one reservation, the alias pool, whose
// address pages show few physical pages: resources whose passes do not
// overlap are given the same pages. A drive as a Series S had 1,739 MiB of
// addresses over 360 MiB of pages. A host copy of memory of its own for
// each resource holds what the addresses come to, not what the pages do:
// 1,072 MiB for the 530 resources used in one run, 1,645 for all 644.
//
// Here the pool's resources are placed in one heap, and two of them
// overlap in it only if the title has them share a physical page. That
// restriction is what makes the title's own records enough: the title
// takes a resource into use by a barrier from the undefined layout, with
// the discard flag or a clear behind it for a texture, and at that barrier
// puts every resource that shares a page with it back to undefined
// (barriers.cpp passes them unchanged), which is what D3D12 asks of
// resources that share memory. Two resources the title does not have
// share get no such barriers between them, however far apart their passes
// are, so they never overlap here. The title's pages cannot be followed
// page by page: it gives a resource pages that are not next to each
// other, and a placed resource is one range of its heap. So the layer
// packs them itself under the restriction, which comes to some 640 MiB for
// the 644.
//
// The members are the title's objects at addresses in the pool
// (poolheap_member, at the resource module's `create_at_address`;
// poolheap_gone at their end). The title places the pool and creates every
// object of it before any is used, at start-up and again at a frame reset,
// where it frees the reservation and takes a new one.
//
// The layout of a reservation is made at the first host copy asked for in
// it (poolheap_texture, poolheap_buffer): each member's size and alignment
// from the device, the physical pages under it from `vicious_hle`
// (`regions_pool_pages`), the members' places (poolpack.h) such that a pair
// overlaps by no more than the bytes it has in common in the title's memory,
// and a heap of what that comes to. A host whose heaps hold one kind of
// resource gets a heap for targets, one for other textures and one for
// buffers; the targets' heap is asked to stay resident first
// (D3D12_RESIDENCY_PRIORITY_HIGH: what a frame draws into is the last
// memory to page out). A member made after the layout, or whose
// description is not the one laid out, gets memory of its own as before
// (counted).
//
// A placed resource holds its heap (private data), so a layout whose
// reservation the title freed is dropped here and its heap goes with the
// last resource in it.
//
// A run draws with some 470 of the 644 members, nearly the same ones each
// time (poolused.h keeps them in a file, and brings a list for the first run).
// Where one of them names at least half of the members, a layout places those
// alone; any other member waits
// (Waiting) and gets its place when its host copy is first asked for: in a
// heap that is there where the same bound of overlap leaves it room, else in
// a heap more of 4 MiB or its own size. `VICIOUS_ALIAS_USED=0`, and the
// checks, lay all members out.
//
// Sharing is for a card that has no room for a host copy each
// (`cardmem_share_pool`); with room, nothing here is used.
//
// `VICIOUS_ALIAS_SHARE` (`cardmem_alias_mode`): `1` and the automatic rule
// are as above. `report` and `verify` share nothing: the layout of each
// reservation is still made at its first host copy, without heaps, and
// poolheap_line says every 20 s what it would hold, by class (targets,
// other textures, buffers) and with the textures alone. `verify` also
// keeps the page-sharing pairs of each layout (Layout::peers) and checks,
// in the order lists are submitted, the title's barriers on the members
// (poolheap_submitted): a member taken from a defined layout after a peer
// that shares its heap bytes was taken into use from UNDEFINED since its
// own last such barrier would have found the peer's bytes (must be zero), a
// member used under an earlier placement of the pool than the current one
// (must be zero), with the first 8 described. `textures` shares the
// textures' host copies only (buffers keep zeroed memory of their own: the
// one class whose bytes the title's CPU can read back) and runs the same
// checks on the texture pairs.
//
// The checks key a list's barriers by the host list's number
// (`HostList::id`), not its address: a submission moves the host list out
// of the title's list (the list module's `detach`). `verify` also makes the
// textures' shared heaps for real (shadow heaps, what `textures` would
// hold) and has poolheap_bytes.cpp mirror each texture's host copy into its
// place there behind the lists, as sharing would leave the bytes, and
// compare a sample against the host copy byte for byte. The hand-overs (a
// texture taken into use over bytes a peer held) are counted, and each
// judged at the outgoing member's next barrier.
//
// Lock order: the state's lock is taken under a texture's own lock (the
// resource module's `hosted`); a buffer's copy asks for its place with no
// lock of the shadow module's held. Under it only the reservations' lock
// (the regions module's) is taken, and `vicious_hle`'s table of pages is
// asked without waiting for it. A place is fixed per member and nothing is
// reserved by asking: a copy made and let go unused (another thread's was
// stored first) leaves nothing behind.

#include "gpu/commands/poolheap.h"

#include <intrin.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <atomic>
#include <mutex>
#include <sstream>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>

#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpuresource.h"
#include "core/paths.h"
#include "gpu/commands/poolpack.h"
#include "gpu/commands/poolused.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::commands {

using resource::Com;

namespace {

constexpr std::string_view TARGET = "vicious_gpu::poolheap";

constexpr size_t PAGE = 64 << 10;

uint64_t next_multiple(uint64_t v, uint64_t m) { return m == 0 ? v : (v + m - 1) / m * m; }

// A title object at an address of the pool.
struct Member {
    // The object (several may be made at one address; the last is the
    // member).
    size_t object = 0;
    // The end of its title memory.
    size_t end = 0;
    // Its host copy's description (a buffer's: its bytes on 64 KiB), and
    // the formats a texture's host copy is made castable to (the format
    // views' casts).
    D3D12_RESOURCE_DESC desc{};
    std::vector<uint32_t> casts;
};

// Where a member's host copy lies.
struct Place {
    size_t heap = 0;
    uint64_t offset = 0;
    D3D12_RESOURCE_DESC desc{};
};

// A member the layout has no place for until its host copy is asked for: its
// number among the layout's, its size and alignment in pages, the kind of its
// heap, and the most pages it may overlap each other member by.
struct Waiting {
    uint32_t item = 0, pages = 0, alignment = 0;
    size_t kind = 0;
    D3D12_RESOURCE_DESC desc{};
    std::vector<uint32_t> allowed;
};

// What lies in a heap of the layout: its size and alignment in pages, its
// kind, and the members' places.
struct Room {
    uint32_t pages = 0, alignment = 0;
    size_t kind = 0;
    std::vector<PoolSpot> there;
};

using Peers = std::unordered_map<size_t, std::vector<size_t>>;

// A reservation's layout.
struct Layout {
    std::pair<size_t, size_t> range;
    // Which placement of the pool it is of (`regions_pool_placements`).
    uint64_t placement = 0;
    // None under `report` and `verify` (a layout to count, not to place).
    std::vector<Com<ID3D12Heap>> heaps;
    std::unordered_map<size_t, Place> places;
    // The members without a place yet, by address, and (where there are any)
    // the heaps' rooms, beside `heaps`.
    std::unordered_map<size_t, Waiting> waiting;
    std::vector<Room> rooms;
    std::array<D3D12_HEAP_FLAGS, 3> flags{};
    // By class (targets, other textures, buffers): members, and the bytes
    // of a host copy of its own each.
    std::array<std::array<uint64_t, 2>, 3> classes{};
    // The bytes of its heaps (made, or that would be).
    uint64_t held = 0;
    // Under `report` / `verify`: the bytes of the heaps the textures alone
    // would take (what `textures` holds); under `textures`, `held`.
    uint64_t held_textures = 0;
    // Under `verify` / `textures`: each member's address, the members whose
    // heap bytes it overlaps.
    Peers peers;
    // Under `verify` / `textures`: the same for the textures alone, packed
    // as `textures` packs them (what the texture checks follow).
    Peers tex_peers;
    // Under `verify`: the textures' shared heaps made for real, by class,
    // with nothing of the title's in them (the shadow heaps), and each
    // texture's class and offset there (poolheap_bytes.cpp).
    bool has_shadow = false;
    std::vector<Com<ID3D12Heap>> shadow_heaps;
    std::unordered_map<size_t, std::pair<size_t, uint64_t>> shadow_places;
};

// What the checks keep of a member.
struct Track {
    size_t object = 0;
    // The clock at its last barrier into use (from UNDEFINED; for a buffer,
    // one with no access before).
    uint64_t activated = 0;
    // The clock when a peer was last taken into use, and which (all
    // classes, as `1` packs them).
    uint64_t taken = 0;
    size_t taken_by = 0;
    // The same for the texture peers as `textures` packs them.
    uint64_t taken_tex = 0;
    size_t taken_tex_by = 0;
    // A peer was taken into use over its bytes since its last barrier into
    // use (a hand-over away from it), not yet judged by its next barrier.
    bool handed = false;
    // The frame and the queue type of its last barrier.
    uint64_t frame = 0;
    uint8_t queue = 0;
};

struct Event {
    size_t object = 0;
    uint8_t kind = 0;
    // A texture's layout after the barrier (0 for a buffer), and its host
    // copy where the barrier reader had it (`verify`'s byte compares).
    uint32_t after = 0;
    resource::HostRef copy;
};
constexpr uint8_t TEX_ACTIVATE = 0, TEX_ACTIVATE_DISCARD = 1, TEX_KEPT = 2, BUF_FRESH = 3, BUF_KEPT = 4;

struct State;

// Since the start.
constexpr size_t LAID_OUT = 0, PLACED_TEXTURES = 1, PLACED_BUFFERS = 2,
                 // A host copy asked for at a pool address that the layout
                 // does not have (made after it), and one whose description
                 // is not the one laid out.
                 LATE = 3, UNLIKE = 4,
                 // The pages could not be asked without waiting; a heap was
                 // refused; a placement was refused (the caller then makes
                 // the copy on its own).
                 BUSY = 5, NO_HEAP = 6, REFUSED = 7,
                 // `report` / `verify`: host copies that would have been
                 // placed, textures and buffers; `textures`: buffers' copies
                 // given memory of their own.
                 WOULD_TEXTURES = 8, WOULD_BUFFERS = 9, BUFFERS_OWN = 10,
                 // At a frame reset: heaps of the new
                 // layout placed in an old layout's heap, and made new while
                 // an old one was there (none big enough).
                 REUSED = 11, NOT_REUSED = 12,
                 // Members that waited for their first use and were placed
                 // then; heaps made for them, and those heaps' bytes.
                 PLACED_LATE = 13, LATE_HEAPS = 14, LATE_BYTES = 15, COUNTS = 16;
std::atomic<uint64_t> COUNT[COUNTS];
// Of the layout made last: members, the bytes of a host copy each, the
// heaps' bytes.
std::atomic<uint64_t> LAST[3];

// The checks' counts since the start.
constexpr size_t
    // Barriers on members applied, in submission order; of them into use.
    EVENTS = 0,
    ACTIVATIONS = 1,
    // A texture taken from a defined layout after a texture peer that
    // overlaps it (as `textures` packs them) was taken into use since its
    // own last barrier into use: with sharing it would have found the
    // peer's bytes, a shared copy used while its other owner wrote. Must be
    // zero.
    USED_AFTER_HANDED = 2,
    // The same for a buffer (a barrier with an access before it, after a
    // peer was taken into use since the buffer's last barrier with none).
    // Must be zero for `1`; buffers are not shared under `textures`.
    BUF_KEPT_AFTER_PEER = 3,
    // A member named under an earlier placement of the pool than the
    // current one: a host copy that would keep the old sharing. Must be
    // zero.
    OLD_PLACEMENT = 4,
    // A barrier on a member no layout has (made after it, or never asked a
    // host copy): nothing would be shared, informative.
    NOT_LAID_OUT = 5,
    // A target or depth texture taken into use from UNDEFINED without the
    // discard flag: picture hazard only (a clear may follow), informative.
    NO_DISCARD = 6,
    // A member named on one queue type in a frame where an overlapping peer
    // was named on the other: the title's fences may order them,
    // informative.
    OTHER_QUEUE = 7,
    // Members still alive in a layout dropped for a new placement or a
    // freed reservation, informative.
    DROPPED_WITH_LIVE = 8,
    // Lists whose events were dropped (more than 8,192 lists held).
    LISTS_DROPPED = 9,
    // A texture used from a defined layout that never had a barrier into
    // use while a texture peer was taken into use over its bytes: a barrier
    // missing at a hand-over. Must be zero.
    BARRIER_MISSING = 10,
    // Hand-overs: a texture taken into use over bytes a texture peer had
    // been taken into use on; and of them, those judged at the outgoing
    // member's next barrier (into use again: clean; from a defined layout:
    // counted above).
    HANDOVERS = 11, HANDOVERS_JUDGED = 12,
    // A texture taken from a defined layout after a peer of any class (as
    // `1` packs them) was taken into use since its last barrier into use:
    // informative under `verify` (the figure for `1`).
    TEX_KEPT_ALL = 13,
    // Lists submitted whose barriers on members were applied.
    LISTS_APPLIED = 14, CHECKS = 15;
std::atomic<uint64_t> CHECK[CHECKS];
// Offenders described so far (the first 8).
std::atomic<uint64_t> SAID{0};

std::string describe(const D3D12_RESOURCE_DESC& d) {
    if (d.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) return std::format("buffer {} KB", d.Width >> 10);
    return std::format("texture {}x{}x{} format {} mips {} flags {:#x}", d.Width, d.Height, d.DepthOrArraySize,
                       int32_t(d.Format), d.MipLevels, uint32_t(d.Flags));
}

struct State {
    // By address.
    std::map<size_t, Member> members;
    std::vector<Layout> layouts;
    // Reservations (with their placement) no heap could be made for: not
    // tried again.
    std::vector<std::tuple<size_t, size_t, uint64_t>> refused;
    // The members' objects, to their addresses (for the checks).
    std::unordered_map<size_t, size_t> by_object;
    // The checks' record of each member, by address.
    std::unordered_map<size_t, Track> track;
    // Barriers into use applied so far (the checks' clock).
    uint64_t clock = 0;

    std::optional<size_t> apply(const Event& e, uint64_t frame, uint8_t queue, uint64_t current);
};

std::mutex STATE_LOCK;
std::optional<State> STATE;

// The barriers of the title call being read (barriers.cpp's read).
thread_local std::vector<Event> PENDING;

// The barriers on members of each list, in recorded order, by list number.
std::mutex LISTS_LOCK;
std::optional<std::unordered_map<uint64_t, std::vector<Event>>> LISTS;

AliasMode alias_mode() { return AliasMode(vicious_gpu_cardmem_alias_mode()); }
// By the card's budget, or by a placement's need.
bool share_pool() { return vicious_gpu_cardmem_share_pool() != 0 || vicious_gpu_cardmem_share_by_need(0) != 0; }

const char* mode_name(AliasMode m) {
    switch (m) {
        case AliasMode::On: return "On";
        case AliasMode::Off: return "Off";
        case AliasMode::Report: return "Report";
        case AliasMode::Verify: return "Verify";
        case AliasMode::Textures: return "Textures";
        case AliasMode::Buffers: return "Buffers";
        default: return "Auto";
    }
}

// Whether the checks run (`verify`, `textures`).
bool checks_on(AliasMode mode) { return mode == AliasMode::Verify || mode == AliasMode::Textures; }

std::optional<std::pair<size_t, size_t>> pool_range_of(size_t address) {
    size_t start = 0, end = 0;
    if (vicious_gpu_regions_pool_range_of(address, &start, &end) == 0) return std::nullopt;
    return std::make_pair(start, end);
}

std::vector<std::pair<size_t, size_t>> pool_ranges() {
    std::vector<std::pair<size_t, size_t>> out;
    vicious_gpu_regions_pool_ranges(
        [](void* ctx, size_t a, size_t b) { static_cast<std::vector<std::pair<size_t, size_t>>*>(ctx)->emplace_back(a, b); },
        &out);
    return out;
}

bool same(const D3D12_RESOURCE_DESC& a, const D3D12_RESOURCE_DESC& b) {
    return a.Dimension == b.Dimension && a.Width == b.Width && a.Height == b.Height &&
           a.DepthOrArraySize == b.DepthOrArraySize && a.MipLevels == b.MipLevels && a.Format == b.Format &&
           a.SampleDesc.Count == b.SampleDesc.Count && a.SampleDesc.Quality == b.SampleDesc.Quality &&
           a.Flags == b.Flags;
}

// Which heap a resource of `desc` goes in on a host whose heaps hold one
// kind: targets, other textures, buffers.
size_t kind_of(const D3D12_RESOURCE_DESC& desc) {
    if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) return 2;
    if ((desc.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) != 0) return 0;
    return 1;
}

// NotNeeded: a placement that does not share by its need: its members get
// memory of their own.
enum class Why { Busy, NoHeap, NotNeeded };

// VICIOUS_ALIAS_OWN (DXGI format numbers by commas or spaces; unset or
// none: no format): members of these formats get memory of their own,
// overlapping no other member, where the pool is shared. The one to name is
// 26 (R11G11B10_FLOAT): the colour copy of the scene the water reads in the
// next frame; shared with another member it takes that one's texels at its
// edge, dots along waterlines. Every member of the format leaves the sharing
// (more of the card's memory).
const std::vector<int32_t>& own_formats() {
    static const std::vector<int32_t> named = [] {
        std::vector<int32_t> out;
        const std::string v = env("VICIOUS_ALIAS_OWN");
        size_t i = 0;
        while (i < v.size()) {
            while (i < v.size() && (v[i] == ',' || v[i] == ' ' || v[i] == '\t')) ++i;
            size_t j = i;
            while (j < v.size() && v[j] != ',' && v[j] != ' ' && v[j] != '\t') ++j;
            int32_t n = 0;
            const auto [end, ec] = std::from_chars(v.data() + i, v.data() + j, n);
            if (j > i && ec == std::errc() && end == v.data() + j) out.push_back(n);
            i = j;
        }
        if (!out.empty()) {
            std::string list;
            for (int32_t n : out) list += (list.empty() ? "" : ", ") + std::to_string(n);
            logf(Level::Info, TARGET,
                 "alias pool (VICIOUS_ALIAS_OWN): members of format(s) {} with memory of their own, overlapping no "
                 "other member",
                 list);
        }
        return out;
    }();
    return named;
}

bool own_format(DXGI_FORMAT format) {
    const auto& named = own_formats();
    return !named.empty() && std::find(named.begin(), named.end(), int32_t(format)) != named.end();
}

struct One {
    size_t address;
    D3D12_RESOURCE_DESC desc;
    uint64_t size;
    uint64_t alignment;
    size_t heap;
    // Its bytes in the title's memory, and its piece of each page under it:
    // (page, from, to), offsets in the page.
    uint64_t bytes;
    std::vector<std::tuple<std::array<size_t, 2>, size_t, size_t>> spans;
    // The first of those pages, by its number among the layout's.
    uint64_t first_page = UINT64_MAX;
};

using Placed = std::vector<std::vector<std::tuple<uint64_t, uint64_t, size_t>>>;

// The most host bytes two members that have `common` bytes in common in the
// title's memory may overlap by: those bytes scaled to each one's host size,
// the smaller of the two.
uint64_t allowed_overlap(uint64_t common, uint64_t bytes_a, uint64_t size_a, uint64_t bytes_b, uint64_t size_b) {
    const auto scaled = [&](uint64_t bytes, uint64_t size) {
        const uint64_t c = std::min(common, bytes);
        const uint64_t d = std::max<uint64_t>(bytes, 1);
        // c * size / d without overflow: c <= d.
        uint64_t high = 0;
        const uint64_t low = _umul128(c, size, &high);
        uint64_t rest = 0;
        return _udiv128(high, low, d, &rest);
    };
    return std::min(scaled(bytes_a, size_a), scaled(bytes_b, size_b));
}

// The bytes members `i` and `j` have in common in the title's memory, at
// i * members + j.
using Common = std::vector<uint64_t>;

// The members that must lie apart from all others: a packed float target
// (R11G11B10_FLOAT, drawn into and written unordered) of half another one's
// width and height, what the title traces its reflections and light into at
// half the render size, and its bloom's steps. What the water's reflections
// show depends on what lies over their target in the heap, which is not what
// lies there in the console's memory: thin red edges on the water at night.
// The title says nothing that tells that target from its likes.
std::vector<bool> half_packed_targets(const std::vector<One>& ones) {
    constexpr D3D12_RESOURCE_FLAGS USE =
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    const auto target = [](const D3D12_RESOURCE_DESC& d) {
        return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.Format == DXGI_FORMAT_R11G11B10_FLOAT &&
               (d.Flags & USE) == USE && d.MipLevels == 1 && d.DepthOrArraySize == 1;
    };
    std::vector<bool> out;
    for (const One& one : ones)
        out.push_back(target(one.desc) && std::any_of(ones.begin(), ones.end(), [&](const One& o) {
                          return target(o.desc) && o.desc.Width == 2 * one.desc.Width &&
                                 o.desc.Height == 2 * one.desc.Height;
                      }));
    return out;
}

// Whether two members are targets of bright colour in two formats: each shows
// the other's bits in the part they share (red and blue edges along water).
bool bright_pair(const D3D12_RESOURCE_DESC& a, const D3D12_RESOURCE_DESC& b) {
    const auto bright = [](const D3D12_RESOURCE_DESC& d) {
        return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
               (d.Flags & (D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) != 0 &&
               (d.Format == DXGI_FORMAT_R11G11B10_FLOAT || d.Format == DXGI_FORMAT_R16G16B16A16_FLOAT ||
                d.Format == DXGI_FORMAT_R32G32B32A32_FLOAT);
    };
    return a.Format != b.Format && bright(a) && bright(b);
}

// The most pages members `i` and `j` may overlap by (`apart`:
// half_packed_targets).
uint32_t allowed_pages(const std::vector<One>& ones, const Common& common, const std::vector<bool>& apart, size_t i,
                       size_t j) {
    const uint64_t bytes = common[i * ones.size() + j];
    if (bytes == 0 || apart[i] || apart[j] || bright_pair(ones[i].desc, ones[j].desc)) return 0;
    return uint32_t(allowed_overlap(bytes, ones[i].bytes, ones[i].size, ones[j].bytes, ones[j].size) / PAGE);
}

// The members `keep` says, each placed in its heap where it overlaps others
// by no more than the bytes they have in common in the title's memory, and
// those that must lie apart by nothing (poolpack.h finds the places). Each
// heap's (from, to, member), and each member's offset.
template <typename K>
std::pair<Placed, std::vector<uint64_t>> pack(const std::vector<One>& ones, const Common& common, size_t heaps_n,
                                              K keep) {
    // The last packings: a frame reset asks for the same one again.
    struct Known {
        std::vector<PoolItem> items;
        std::vector<uint32_t> allowed, places;
    };
    static std::mutex lock;
    static std::vector<Known> known;
    const std::vector<bool> apart = half_packed_targets(ones);
    Placed placed(heaps_n);
    std::vector<uint64_t> offsets(ones.size(), 0);
    for (size_t heap = 0; heap < heaps_n; heap++) {
        std::vector<size_t> here;
        for (size_t i = 0; i < ones.size(); i++)
            if (ones[i].heap == heap && keep(i)) here.push_back(i);
        Known k;
        for (const size_t i : here)
            k.items.push_back({uint32_t(next_multiple(ones[i].size, PAGE) / PAGE), uint32_t(ones[i].alignment / PAGE),
                               ones[i].first_page});
        for (const size_t i : here)
            for (const size_t j : here) k.allowed.push_back(allowed_pages(ones, common, apart, i, j));
        {
            std::lock_guard g(lock);
            const auto same = std::find_if(known.begin(), known.end(), [&](const Known& o) {
                return o.items == k.items && o.allowed == k.allowed;
            });
            if (same != known.end()) {
                k.places = same->places;
            } else {
                k.places = pool_pack(k.items, k.allowed);
                if (known.size() >= 4) known.erase(known.begin());
                known.push_back(k);
            }
        }
        for (size_t n = 0; n < here.size(); n++) {
            offsets[here[n]] = uint64_t(k.places[n]) * PAGE;
            placed[heap].emplace_back(offsets[here[n]], offsets[here[n]] + ones[here[n]].size, here[n]);
        }
    }
    return {std::move(placed), std::move(offsets)};
}

// A heap's size and alignment for what is placed in it.
std::pair<uint64_t, uint64_t> heap_size(const std::vector<One>& ones,
                                        const std::vector<std::tuple<uint64_t, uint64_t, size_t>>& there) {
    uint64_t top = 0;
    uint64_t alignment = 0;
    for (const auto& [from, to, i] : there) {
        top = std::max(top, to);
        alignment = std::max(alignment, ones[i].alignment);
    }
    if (there.empty()) alignment = PAGE;
    top = next_multiple(std::max<uint64_t>(top, PAGE), PAGE);
    return {next_multiple(top, alignment), alignment};
}

// Makes a heap of `size` bytes in `flags`, named, counted with the alias
// pool's memory; a target heap (RT_DS) is asked to stay resident first.
Com<ID3D12Heap> make_heap(ID3D12Device* device, uint64_t size, uint64_t alignment, D3D12_HEAP_FLAGS flags,
                          HRESULT& hr) {
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = size;
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    desc.Alignment = alignment;
    desc.Flags = flags;
    Com<ID3D12Heap> heap;
    hr = vicious_gpu_card_asked(size, [&] { return device->CreateHeap(&desc, IID_PPV_ARGS(heap.put())); });
    if (FAILED(hr)) return {};
    return heap;
}

// How long a full card keeps a heap of the pool. In a layout: longest. Its
// members are the title's render targets and depth buffers, and left at the
// system's default they are what a card short of memory moves to the PC's
// memory first, the wait for the card then at about 100 ms a frame on a card
// of 8 GB. A heap no layout has any more goes first.
void heap_rank(ID3D12Heap* heap, bool in_layout) {
    vicious_gpu_card_rank(heap, in_layout ? VICIOUS_GPU_CARD_DRAWN : VICIOUS_GPU_CARD_READ);
}

// ---- the members used (poolused.h) ----

constexpr uint64_t LATE_HEAP = 4 << 20;

std::mutex USED_LOCK;

std::optional<std::filesystem::path> used_file() {
    const auto cache = core::cache_folder();
    if (!cache) return std::nullopt;
    return *cache / "pipelines" / "pool-used.txt";
}

// The list (under USED_LOCK), read from its file the first time.
PoolUsed& used_list() {
    static PoolUsed list = [] {
        const auto file = used_file();
        std::ifstream in;
        if (file) in.open(*file, std::ios::binary);
        std::ostringstream text;
        if (in) text << in.rdbuf();
        return PoolUsed::read(text.str());
    }();
    return list;
}

// Whether a layout goes by the list (VICIOUS_ALIAS_USED, on unless `0`).
bool used_on() {
    static const bool ON = env("VICIOUS_ALIAS_USED") != "0";
    return ON;
}

PoolKey used_key(size_t at, const D3D12_RESOURCE_DESC& d) {
    return {at,
            {d.Width, d.Height, d.DepthOrArraySize, d.MipLevels, uint64_t(uint32_t(d.Format)), uint64_t(uint32_t(d.Flags))}};
}

// Writes the list, if a member was added since: a new file put in place of the
// old one. The list itself is free meanwhile: the title's threads note in it.
void used_write() {
    static std::mutex files;
    std::lock_guard one(files);
    const auto file = used_file();
    if (!file) return;
    std::optional<std::string> text;
    {
        std::lock_guard g(USED_LOCK);
        text = used_list().text();
    }
    if (!text) return;
    std::error_code ec;
    std::filesystem::create_directories(file->parent_path(), ec);
    auto fresh = *file;
    fresh.replace_extension("tmp");
    {
        std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
        out << *text;
        if (!out.flush()) return;
    }
    std::filesystem::rename(fresh, *file, ec);
}

// The member at `at` of the reservation is used: noted, and written with the
// others of the next ten seconds by a thread of its own, or at the exit.
void used_note(size_t at, const D3D12_RESOURCE_DESC& desc) {
    static std::atomic<bool> waits{false};
    static std::once_flag exits;
    {
        std::lock_guard g(USED_LOCK);
        used_list().note(used_key(at, desc));
    }
    std::call_once(exits, [] { vicious_gpu_on_exit([] { used_write(); }); });
    if (waits.exchange(true, std::memory_order_relaxed)) return;
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(10));
        waits.store(false, std::memory_order_relaxed);
        used_write();
    }).detach();
}

// At a frame reset the title frees
// the pool's reservation and makes every member again in a new one. The old
// layout's heaps stay as long as any host copy placed in them lives, and
// one copy still held anywhere keeps a whole heap: the card would hold the
// old heaps beside the new ones, about 1 GB more after each reset. So
// the new layout is placed in the old layout's heaps where they are
// big enough, and a reset makes no second set of heaps.

// ---- what still holds an old layout's heap ----
//
// Each host copy placed in a heap of the
// pool holds the heap through a record of its own (its private data, let go
// when the host destroys the copy), which notes the copy's description and
// title address. The heaps of layouts that go (not taken by the next) are
// noted with the moment they went, and each heap tells when it is destroyed.
// The lines 3, 15 and 45 s after a frame reset (poolheap_reset_line) say of
// each such heap whether it is gone, and if not, which host copies placed
// in it are still alive (or none: then something holds the heap itself).

// {4C2E8B17-93A5-4F0D-B6E1-2D7A90C3F548}: a heap's id (8 bytes).
const GUID HEAP_ID_KEY = {0x4c2e8b17, 0x93a5, 0x4f0d, {0xb6, 0xe1, 0x2d, 0x7a, 0x90, 0xc3, 0xf5, 0x48}};
// {9D1F6A20-5B7C-4E38-8F42-C06B3E1D7A95}: an object let go when the heap is.
const GUID HEAP_GONE_KEY = {0x9d1f6a20, 0x5b7c, 0x4e38, {0x8f, 0x42, 0xc0, 0x6b, 0x3e, 0x1d, 0x7a, 0x95}};

std::atomic<uint64_t> HEAP_IDS{0};
uint64_t now_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

// The title address of the host copy being placed on this thread (place).
thread_local size_t PLACING_AT = 0;

struct Hold;
struct Dropped {
    uint64_t id = 0, bytes = 0, at = 0;
};
std::mutex HOLDS_LOCK;
std::unordered_set<Hold*> HOLDS;
std::unordered_set<uint64_t> GONE;
std::vector<Dropped> DROPPED;

// An IUnknown of our own that only counts references.
template <typename Self>
class Counted : public IUnknown {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (riid == __uuidof(IUnknown)) {
            *out = static_cast<IUnknown*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return refs_.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = refs_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (n == 0) static_cast<Self*>(this)->gone();
        return n;
    }

private:
    std::atomic<ULONG> refs_{1};
};

// A placed host copy's hold of its heap.
struct Hold final : Counted<Hold> {
    Com<ID3D12Heap> heap;
    uint64_t heap_id = 0;
    D3D12_RESOURCE_DESC desc{};
    size_t address = 0;
    uint64_t made = 0;
    void gone() {
        {
            std::lock_guard g(HOLDS_LOCK);
            HOLDS.erase(this);
        }
        delete this;
    }
};

// Told when its heap is destroyed.
struct HeapGone final : Counted<HeapGone> {
    uint64_t id = 0;
    void gone() {
        {
            std::lock_guard g(HOLDS_LOCK);
            GONE.insert(id);
        }
        delete this;
    }
};

uint64_t heap_id(ID3D12Heap* heap) {
    uint64_t id = 0;
    UINT size = sizeof id;
    if (!heap || FAILED(heap->GetPrivateData(HEAP_ID_KEY, &size, &id)) || size != sizeof id) return 0;
    return id;
}

// A heap made for a layout gets its id and is told when it goes.
void heap_noted(ID3D12Heap* heap) {
    if (!heap) return;
    const uint64_t id = HEAP_IDS.fetch_add(1, std::memory_order_relaxed) + 1;
    if (FAILED(heap->SetPrivateData(HEAP_ID_KEY, sizeof id, &id))) return;
    auto* g = new HeapGone;
    g->id = id;
    (void)heap->SetPrivateDataInterface(HEAP_GONE_KEY, g);
    g->Release();
}

// The heaps of layouts that went and that no new layout took.
void heaps_dropped(const std::vector<std::pair<uint64_t, uint64_t>>& heaps) {
    if (heaps.empty()) return;
    const uint64_t at = now_ms();
    std::lock_guard g(HOLDS_LOCK);
    for (const auto& [id, bytes] : heaps) {
        if (id == 0) continue;
        if (DROPPED.size() >= 16) DROPPED.erase(DROPPED.begin());
        DROPPED.push_back({id, bytes, at});
    }
}

std::string hold_text(const Hold& h, uint64_t now) {
    const D3D12_RESOURCE_DESC& d = h.desc;
    const uint64_t age = now > h.made ? (now - h.made) / 1000 : 0;
    if (d.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
        return std::format("buffer {} KB at {:#x} (placed {} s ago)", d.Width >> 10, h.address, age);
    return std::format("texture {}x{}x{} format {} mips {} flags {:#x} at {:#x} (placed {} s ago)", d.Width, d.Height,
                       d.DepthOrArraySize, int32_t(d.Format), d.MipLevels, uint32_t(d.Flags), h.address, age);
}

// Each old layout's heap: gone, or what still holds it (said at the lines
// after a frame reset; a heap said gone is not said again).
void holds_lines() {
    std::vector<std::string> lines;
    {
        std::lock_guard g(HOLDS_LOCK);
        const uint64_t now = now_ms();
        for (auto it = DROPPED.begin(); it != DROPPED.end();) {
            const uint64_t ago = now > it->at ? (now - it->at) / 1000 : 0;
            if (GONE.contains(it->id)) {
                lines.push_back(std::format("alias pool: an old layout's heap ({} MB, let go {} s ago) is gone", it->bytes >> 20, ago));
                GONE.erase(it->id);
                it = DROPPED.erase(it);
                continue;
            }
            uint64_t textures = 0, buffers = 0, bytes = 0;
            std::string first;
            size_t said = 0;
            for (const Hold* h : HOLDS) {
                if (h->heap_id != it->id) continue;
                const bool buffer = h->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
                (buffer ? buffers : textures)++;
                if (buffer) bytes += h->desc.Width;
                if (said < 8) {
                    first += (said ? "; " : "") + hold_text(*h, now);
                    ++said;
                }
            }
            if (textures + buffers == 0)
                lines.push_back(std::format(
                    "alias pool: an old layout's heap ({} MB, let go {} s ago) is still alive with no host copy placed "
                    "in it alive: something holds the heap itself",
                    it->bytes >> 20, ago));
            else
                lines.push_back(std::format(
                    "alias pool: an old layout's heap ({} MB, let go {} s ago) is still alive, held by host copies "
                    "placed in it that are still alive: {} textures, {} buffers ({} KB); the first: {}",
                    it->bytes >> 20, ago, textures, buffers, bytes >> 10, first));
            ++it;
        }
    }
    for (const std::string& l : lines) logf(Level::Info, TARGET, "{}", l);
}

// ---- letting a replaced layout's heaps go ----
//
// VICIOUS_ALIAS_LET_GO (on unless `0`): a layout the title replaced (it
// placed the pool again at a frame reset, or freed the reservation) keeps
// its heaps while any host copy placed in them lives. The title releases
// its members before it places the pool again, but a view slot keeps the
// host resource it shows until something makes the slot again, and the
// title need not write it again. The heaps of such a layout that the new
// layout did not take are kept here, and a submission has the slots that
// still show a copy placed in them let go (every flight landed first):
// buffer view slots made again from their records, the others made null
// for what reads them next (descriptor_slots_placed_in,
// descriptor_remake_placed_in). The heaps go with the last copy placed in
// them. Looked at first at once, then after each of LET_GO_AGAIN_MS (the last
// 45 s after the first); then left to what still holds them, with a line.
bool let_go_on() {
    static const bool ON = [] {
        const bool on = env("VICIOUS_ALIAS_LET_GO") != "0";
        logf(Level::Info, TARGET,
             "alias pool: at a frame reset the view slots that still show a host copy in the old layout's heaps let "
             "go of it, so the old heaps go (VICIOUS_ALIAS_LET_GO) on={}",
             on);
        return on;
    }();
    return ON;
}

// {8E0B2F64-6C1D-4E57-9A33-51D0C7A4E2B9}: a placed copy's hold of its heap
// (the heap itself, or a Hold that holds it).
const GUID PLACED_HOLD_KEY = {0x8e0b2f64, 0x6c1d, 0x4e57, {0x9a, 0x33, 0x51, 0xd0, 0xc7, 0xa4, 0xe2, 0xb9}};

// (Most copies go with the flights they were in: five looks in the first 2 s.)
constexpr uint64_t LET_GO_AGAIN_MS[] = {100, 150, 250, 500, 1'000, 2'000, 3'000, 5'000, 8'000, 10'000, 15'000};

// A layout the title replaced: its heaps no new layout took.
struct Replaced {
    std::vector<Com<ID3D12Heap>> heaps;
    uint64_t bytes = 0;
    // The view slots that let go of a copy in them, the looks made, and when
    // the next is due (ms).
    uint64_t slots = 0, looks = 0, due = 0;
};
std::mutex REPLACED_LOCK;
std::vector<Replaced> REPLACED;
// The earliest look due (UINT64_MAX: none): what a submission goes by with
// no lock.
std::atomic<uint64_t> REPLACED_DUE{UINT64_MAX};

// A heap's references now.
uint64_t references(ID3D12Heap* heap) {
    heap->AddRef();
    return heap->Release();
}

// How many copies are placed in `r`'s heaps: each holds its heap once,
// beside the reference kept here.
uint64_t left_in(const Replaced& r) {
    uint64_t n = 0;
    for (const Com<ID3D12Heap>& h : r.heaps) {
        if (!h) continue;
        const uint64_t refs = references(h.get());
        n += refs > 1 ? refs - 1 : 0;
    }
    return n;
}

// Under REPLACED_LOCK.
void publish_due() {
    uint64_t due = UINT64_MAX;
    for (const Replaced& r : REPLACED) due = std::min(due, r.due);
    REPLACED_DUE.store(due, std::memory_order_relaxed);
}

// The heaps of a layout the title replaced, looked at by the next
// submission.
void replaced_add(std::vector<Com<ID3D12Heap>> heaps) {
    std::erase_if(heaps, [](const Com<ID3D12Heap>& h) { return !h; });
    if (heaps.empty()) return;
    Replaced r;
    for (const Com<ID3D12Heap>& h : heaps) {
        r.bytes += h->GetDesc().SizeInBytes;
        heap_rank(h.get(), false);
    }
    r.heaps = std::move(heaps);
    std::lock_guard g(REPLACED_LOCK);
    REPLACED.push_back(std::move(r));
    publish_due();
}

// Lets the heaps of replaced layouts that ended go, with their lines: with
// nothing placed in them (`left` 0) they are freed here.
void replaced_ended(std::vector<std::pair<Replaced, uint64_t>> ended) {
    for (auto& [r, left] : ended) {
        logf(Level::Info, TARGET,
             "alias pool: a layout the title replaced, {} MB: {} view slots let go of what they showed there in {} "
             "look(s), {} host copies still placed in it: {}",
             r.bytes >> 20, r.slots, r.looks, left,
             left == 0 ? "freed" : "not freed, they hold it; not looked at again");
        r.heaps.clear();
    }
}

// Takes from `spare` the smallest heap of `flags` that holds `size` bytes
// at `alignment`: none if no heap there does.
Com<ID3D12Heap> take_spare(std::vector<Com<ID3D12Heap>>& spare, uint64_t size, uint64_t alignment,
                           D3D12_HEAP_FLAGS flags) {
    size_t best = spare.size();
    uint64_t best_size = 0;
    for (size_t i = 0; i < spare.size(); i++) {
        if (!spare[i]) continue;
        const D3D12_HEAP_DESC d = spare[i]->GetDesc();
        if (d.Properties.Type != D3D12_HEAP_TYPE_DEFAULT || d.Flags != flags || d.SizeInBytes < size) continue;
        if (d.Alignment < alignment) continue;
        if (best == spare.size() || d.SizeInBytes < best_size) {
            best = i;
            best_size = d.SizeInBytes;
        }
    }
    if (best == spare.size()) return {};
    Com<ID3D12Heap> heap = std::move(spare[best]);
    spare.erase(spare.begin() + ptrdiff_t(best));
    return heap;
}

// Lets go of the old heaps in `spare` (and in `replaced`, which may hold them
// too) with nothing placed in them any more, before a new one is made: a heap
// made while the card is full lands in the PC's memory, and every target in it
// stays slow.
void unused_go(std::vector<Com<ID3D12Heap>>& spare, std::vector<Com<ID3D12Heap>>& replaced) {
    std::erase_if(spare, [&](const Com<ID3D12Heap>& h) {
        const auto same = [&](const Com<ID3D12Heap>& x) { return x.get() == h.get(); };
        const uint64_t ours = 1 + uint64_t(std::count_if(replaced.begin(), replaced.end(), same));
        if (references(h.get()) > ours) return false;
        std::erase_if(replaced, same);
        return true;
    });
}

// The layout of reservation `range`, the pool's `placement`th, for
// `members` (the header). `plan_only` (`report`, `verify`): no heap is
// made, and the heaps of the textures alone are worked out too. `buffers`
// false (`textures`): buffers are left out of the layout. `peers`: each
// member's overlapping members are kept (the checks). `shadow_heaps`
// (`verify`): the textures' heaps are made, empty, for poolheap_bytes.cpp.
// `spare`: heaps of layouts that went, taken before any is made (`replaced`:
// those of them kept for their view slots to let go).
std::variant<Layout, Why> lay_out(const std::map<size_t, Member>& members, std::pair<size_t, size_t> range,
                                  uint64_t placement, bool plan_only, bool buffers, bool peers, bool shadow_heaps,
                                  std::vector<Com<ID3D12Heap>>& spare, std::vector<Com<ID3D12Heap>>& replaced,
                                  bool by_need) {
    ID3D12Device* device = resource::host_device();
    if (!device) return Why::NoHeap;
    std::optional<std::vector<mirror::MappedPage>> pages = mirror::regions_pool_pages(range.first, range.second);
    if (!pages) return Why::Busy;
    // (The pages come in address order.)
    auto under = [&](size_t from, size_t to, auto&& f) {
        size_t lo = from & ~(PAGE - 1);
        auto first = std::partition_point(pages->begin(), pages->end(),
                                          [&](const mirror::MappedPage& p) { return p.at < lo; });
        for (auto it = first; it != pages->end() && it->at < to; ++it) f(it->page);
    };
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    const bool one_heap =
        SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof options)) &&
        options.ResourceHeapTier >= D3D12_RESOURCE_HEAP_TIER_2;
    std::vector<One> ones;
    std::map<std::array<size_t, 2>, uint64_t> page_numbers;
    const bool buffers_only = alias_mode() == AliasMode::Buffers;
    for (auto it = members.lower_bound(range.first); it != members.end() && it->first < range.second; ++it) {
        const auto& [address, m] = *it;
        // `textures`: buffers keep memory of their own, outside the layout.
        if (!buffers && m.desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) continue;
        // `buffers`: textures keep memory of their own, outside the layout.
        if (buffers_only && m.desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) continue;
        // One the title gave no pages has no memory of the pool's.
        bool any = false;
        under(address, m.end, [&](const std::array<size_t, 2>&) { any = true; });
        if (!any) continue;
        uint64_t size, alignment;
        if (m.desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
            size = next_multiple(m.desc.Width, PAGE);
            alignment = PAGE;
        } else {
            uint64_t room[2], castable[2] = {};
            if (vicious_gpu_host_room(&m.desc, nullptr, 0, room) == 0) continue;
            // What it takes made castable, where the host says: no less than
            // that.
            if (!m.casts.empty()) vicious_gpu_host_room(&m.desc, m.casts.data(), m.casts.size(), castable);
            size = std::max(room[0], castable[0]);
            alignment = std::max({room[1], castable[1], uint64_t(PAGE)});
        }
        One one{address, m.desc, size, alignment, one_heap ? 0 : kind_of(m.desc), uint64_t(m.end - address), {}};
        {
            const size_t lo = address & ~(PAGE - 1);
            auto first = std::partition_point(pages->begin(), pages->end(),
                                              [&](const mirror::MappedPage& p) { return p.at < lo; });
            for (auto p = first; p != pages->end() && p->at < m.end; ++p)
                one.spans.emplace_back(p->page, std::max(address, p->at) - p->at, std::min(m.end, p->at + PAGE) - p->at);
            for (const auto& [page, from, to] : one.spans) {
                const uint64_t number = page_numbers.emplace(page, page_numbers.size()).first->second;
                one.first_page = std::min(one.first_page, number);
            }
        }
        ones.push_back(std::move(one));
    }
    // By need: a placement on a card that does not share
    // by its budget shares if its members would take too much of it with
    // memory of their own each.
    if (by_need) {
        uint64_t own = 0;
        for (const One& o : ones) own += o.size;
        if (vicious_gpu_cardmem_share_by_need(own) == 0) return Why::NotNeeded;
    }
    // Two members that share a page of the title's memory mostly share only
    // part of their bytes there, and the title goes on reading the rest of
    // each (kept across its UNDEFINED barriers, as the console's memory keeps
    // them). Let a pair's host copies overlap anywhere and the one put to use
    // writes over bytes of the other's the title still reads: blue, red or
    // purple lines along water edges and silhouettes over water. Each pair
    // overlaps on the host by no more than the bytes it has in common in the
    // title's memory, scaled to the host's size. The page-level checks of
    // `verify` and `textures` cannot see it: they judge sharing a page, as
    // this layout did.
    Common common(ones.size() * ones.size(), 0);
    {
        std::map<std::array<size_t, 2>, std::vector<std::tuple<size_t, size_t, size_t>>> on_page;
        for (size_t i = 0; i < ones.size(); i++)
            if (!own_format(ones[i].desc.Format))
                for (const auto& [page, from, to] : ones[i].spans) on_page[page].emplace_back(i, from, to);
        for (const auto& [page, there] : on_page)
            for (const auto& [i, a0, a1] : there)
                for (const auto& [j, b0, b1] : there)
                    if (i != j && std::min(a1, b1) > std::max(a0, b0))
                        common[i * ones.size() + j] += std::min(a1, b1) - std::max(a0, b0);
    }
    // The members no earlier run used wait for their first use.
    std::vector<bool> waits(ones.size(), false);
    size_t known = 0;
    if (used_on() && !plan_only && !peers) {
        std::lock_guard g(USED_LOCK);
        const PoolUsed& list = used_list();
        // Too few of the file's: a list of other settings, or of a run that
        // ended early. Then by the list the program brings; too few of that
        // too, and all are laid out.
        for (const bool brought : {false, true}) {
            known = 0;
            for (size_t i = 0; i < ones.size(); i++) {
                const PoolKey key = used_key(ones[i].address - range.first, ones[i].desc);
                waits[i] = !(brought ? PoolUsed::first(key) : list.has(key));
                known += waits[i] ? 0 : 1;
            }
            if (known * 2 >= ones.size()) break;
            waits.assign(ones.size(), false);
            known = 0;
        }
    }
    const auto packing = std::chrono::steady_clock::now();
    const size_t heaps_n = one_heap ? 1 : 3;
    auto [placed, offsets] = pack(ones, common, heaps_n, [&](size_t i) { return !waits[i]; });
    const auto packed = std::chrono::steady_clock::now();
    const D3D12_HEAP_FLAGS flags[3] = {
        one_heap ? D3D12_HEAP_FLAG_NONE : D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES,
        one_heap ? D3D12_HEAP_FLAG_NONE : D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES,
        one_heap ? D3D12_HEAP_FLAG_NONE : D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS,
    };
    Layout layout;
    layout.range = range;
    layout.placement = placement;
    uint64_t held = 0;
    for (size_t n = 0; n < placed.size(); n++) {
        auto [size, alignment] = heap_size(ones, placed[n]);
        // `report` / `verify`: what the heap would take, none made.
        if (plan_only) {
            held += size;
            continue;
        }
        HRESULT hr = S_OK;
        // An old layout's heap first: counted, named and asked resident when
        // it was made.
        const bool had_spare = !spare.empty();
        Com<ID3D12Heap> heap = take_spare(spare, size, alignment, flags[n]);
        const bool reused = bool(heap);
        if (!reused) unused_go(spare, replaced);
        uint64_t heap_bytes = size;
        if (reused) {
            heap_bytes = heap->GetDesc().SizeInBytes;
            COUNT[REUSED].fetch_add(1, std::memory_order_relaxed);
            logf(Level::Info, TARGET,
                 "alias pool: {:#x}+{:#x} heap {} placed in the old layout's heap of {} MB ({} MB needed): no second "
                 "heap at this reset",
                 range.first, range.second - range.first, n, heap_bytes >> 20, size >> 20);
        } else {
            heap = make_heap(device, size, alignment, flags[n], hr);
            if (!heap) {
                logf(Level::Warn, TARGET,
                     "alias pool: no heap for its host copies: each gets memory of its own error=Some({:#x}) bytes={}",
                     uint32_t(hr), size);
                return Why::NoHeap;
            }
            if (had_spare) {
                COUNT[NOT_REUSED].fetch_add(1, std::memory_order_relaxed);
                logf(Level::Info, TARGET,
                     "alias pool: {:#x}+{:#x} heap {} made new ({} MB): no old layout's heap was big enough",
                     range.first, range.second - range.first, n, size >> 20);
            }
            vicious_gpu_hostmem_heap(12, heap.get());  // Pool::AliasPool
            heap_noted(heap.get());
        }
        heap_rank(heap.get(), true);
        resource::name_host(heap.get(), [&] {
            return std::format("the alias pool {:#x}+{:#x}, heap {}", range.first, range.second - range.first, n);
        });
        held += heap_bytes;
        if (known != 0) {
            Room room{uint32_t(heap_bytes / PAGE), uint32_t(heap->GetDesc().Alignment / PAGE), n, {}};
            for (const auto& [from, to, i] : placed[n])
                room.there.push_back({uint32_t(from / PAGE), uint32_t(next_multiple(to, PAGE) / PAGE), uint32_t(i)});
            layout.rooms.push_back(std::move(room));
        }
        layout.heaps.push_back(std::move(heap));
    }
    uint64_t own = 0;
    for (const One& o : ones) own += o.size;
    COUNT[LAID_OUT].fetch_add(1, std::memory_order_relaxed);
    LAST[0].store(ones.size(), std::memory_order_relaxed);
    LAST[1].store(own, std::memory_order_relaxed);
    LAST[2].store(held, std::memory_order_relaxed);
    size_t in_range = 0;
    for (auto it = members.lower_bound(range.first); it != members.end() && it->first < range.second; ++it) in_range++;
    logf(Level::Info, TARGET,
         "alias pool: {:#x}+{:#x} laid out on the host: {} members of {} with pages under them, {} MB with memory of "
         "its own each, {} MB in {} heap(s) (places found in {} ms), members overlapping only by what the title has "
         "them share",
         range.first, range.second - range.first, ones.size(), in_range, own >> 20, held >> 20, layout.heaps.size(),
         std::chrono::duration_cast<std::chrono::milliseconds>(packed - packing).count());
    if (known != 0) {
        uint64_t left = 0;
        const std::vector<bool> apart = half_packed_targets(ones);
        std::copy(std::begin(flags), std::end(flags), layout.flags.begin());
        for (size_t i = 0; i < ones.size(); i++) {
            if (!waits[i]) continue;
            left += ones[i].size;
            Waiting w{uint32_t(i),  uint32_t(next_multiple(ones[i].size, PAGE) / PAGE),
                      uint32_t(ones[i].alignment / PAGE), ones[i].heap, ones[i].desc, {}};
            w.allowed.reserve(ones.size());
            for (size_t j = 0; j < ones.size(); j++) w.allowed.push_back(allowed_pages(ones, common, apart, i, j));
            layout.waiting.emplace(ones[i].address, std::move(w));
        }
        logf(Level::Info, TARGET,
             "alias pool: the {} members a run is known to use are laid out (VICIOUS_ALIAS_USED), {} others ({} MB with "
             "memory of their own each) get a place when first asked for",
             known, ones.size() - known, left >> 20);
    }
    for (size_t i = 0; i < ones.size(); i++)
        if (!waits[i]) layout.places[ones[i].address] = Place{ones[i].heap, offsets[i], ones[i].desc};
    for (const One& o : ones) {
        size_t c = kind_of(o.desc);
        layout.classes[c][0] += 1;
        layout.classes[c][1] += o.size;
    }
    // The textures alone, as `textures` packs them (it leaves the buffers
    // out of the layout, which is the same packing).
    std::optional<std::pair<Placed, std::vector<uint64_t>>> textures_pack;
    if (plan_only)
        textures_pack = pack(ones, common, heaps_n,
                             [&](size_t i) { return ones[i].desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER; });
    uint64_t held_textures = 0;
    if (textures_pack) {
        for (const auto& t : textures_pack->first)
            if (!t.empty()) held_textures += heap_size(ones, t).first;
    } else if (!buffers) {
        held_textures = held;
    }
    auto overlaps_of = [&](const Placed& p) {
        Peers overlaps;
        for (const auto& there : p)
            for (const auto& [a0, a1, i] : there)
                for (const auto& [b0, b1, j] : there)
                    if (i != j && a0 < b1 && b0 < a1) overlaps[ones[i].address].push_back(ones[j].address);
        return overlaps;
    };
    if (peers) layout.peers = overlaps_of(placed);
    if (textures_pack && peers)
        layout.tex_peers = overlaps_of(textures_pack->first);
    else if (!textures_pack && peers && !buffers)
        layout.tex_peers = layout.peers;
    // `verify`: the textures' heaps made for real, empty, for the byte
    // compares (poolheap_bytes.cpp): what `textures` holds on the card.
    if (textures_pack && shadow_heaps) {
        bool all = true;
        const Placed& textures = textures_pack->first;
        for (size_t n = 0; n < textures.size(); n++) {
            if (textures[n].empty()) {
                layout.shadow_heaps.emplace_back();
                continue;
            }
            auto [size, alignment] = heap_size(ones, textures[n]);
            HRESULT hr = S_OK;
            Com<ID3D12Heap> heap = make_heap(device, size, alignment, flags[n], hr);
            if (heap) {
                vicious_gpu_hostmem_heap(12, heap.get());
                resource::name_host(heap.get(), [&] {
                    return std::format("the alias pool's shadow heap (verify) {:#x}+{:#x}, heap {}", range.first,
                                       range.second - range.first, n);
                });
                poolheap_bytes_shadow_heap_made(size);
                layout.shadow_heaps.push_back(std::move(heap));
            } else {
                all = false;
                layout.shadow_heaps.emplace_back();
            }
        }
        if (!all) poolheap_bytes_shadow_heap_refused();
        for (const auto& there : textures)
            for (const auto& [from, to, i] : there)
                layout.shadow_places[ones[i].address] = {ones[i].heap, textures_pack->second[i]};
        layout.has_shadow = true;
    }
    layout.held = held;
    layout.held_textures = held_textures;
    return layout;
}

// The place of a member of `layout` that waited for its first use (the
// header): in a heap that is there, else in one more. None if the host refuses
// that heap.
std::optional<Place> place_late(Layout& layout, const Waiting& w) {
    std::optional<Place> out;
    for (size_t h = 0; h < layout.rooms.size() && !out; h++) {
        Room& room = layout.rooms[h];
        if (room.kind != w.kind || room.alignment < w.alignment) continue;
        if (const auto at = pool_fit(room.there, w.pages, w.alignment, w.allowed, room.pages)) {
            room.there.push_back({*at, *at + w.pages, w.item});
            out = Place{h, uint64_t(*at) * PAGE, w.desc};
        }
    }
    if (!out) {
        ID3D12Device* device = resource::host_device();
        if (!device) return std::nullopt;
        const uint64_t alignment = uint64_t(w.alignment) * PAGE;
        const uint64_t size = next_multiple(std::max(LATE_HEAP, uint64_t(w.pages) * PAGE), alignment);
        HRESULT hr = S_OK;
        Com<ID3D12Heap> heap = make_heap(device, size, alignment, layout.flags[w.kind], hr);
        if (!heap) return std::nullopt;
        vicious_gpu_hostmem_heap(12, heap.get());  // Pool::AliasPool
        heap_noted(heap.get());
        heap_rank(heap.get(), true);
        resource::name_host(heap.get(), [&] {
            return std::format("the alias pool {:#x}+{:#x}, late heap {}", layout.range.first,
                               layout.range.second - layout.range.first, layout.heaps.size());
        });
        out = Place{layout.heaps.size(), 0, w.desc};
        layout.rooms.push_back({uint32_t(size / PAGE), w.alignment, w.kind, {{0, w.pages, w.item}}});
        layout.heaps.push_back(std::move(heap));
        layout.held += size;
        COUNT[LATE_HEAPS].fetch_add(1, std::memory_order_relaxed);
        COUNT[LATE_BYTES].fetch_add(size, std::memory_order_relaxed);
    }
    COUNT[PLACED_LATE].fetch_add(1, std::memory_order_relaxed);
    return out;
}

// The card has room again after it was over the system's figure: the layouts'
// heaps are ranked anew, so that what was moved out of them comes back first.
void rank_again(uint32_t event) {
    if (event != VICIOUS_GPU_CARD_ROOM_AGAIN) return;
    std::vector<Com<ID3D12Heap>> heaps;
    {
        std::lock_guard g(STATE_LOCK);
        if (!STATE) return;
        for (const Layout& l : STATE->layouts)
            for (const Com<ID3D12Heap>& h : l.heaps)
                if (h) heaps.push_back(h);
    }
    for (const Com<ID3D12Heap>& h : heaps) heap_rank(h.get(), true);
}

std::optional<std::pair<Com<ID3D12Heap>, uint64_t>> place(size_t address, const D3D12_RESOURCE_DESC& desc) {
    std::optional<std::pair<size_t, size_t>> range = pool_range_of(address);
    if (!range) return std::nullopt;
    const AliasMode mode = alias_mode();
    // `report` / `verify`: laid out and counted, never placed.
    const bool planning = mode == AliasMode::Report || mode == AliasMode::Verify;
    // (One that may still share by its need is laid out to find out.)
    const bool by_need = !planning && !share_pool();
    if (by_need && vicious_gpu_cardmem_may_share_by_need() == 0) return std::nullopt;
    const uint64_t placement = vicious_gpu_regions_pool_placements();
    std::lock_guard g(STATE_LOCK);
    if (!STATE) return std::nullopt;
    State& s = *STATE;
    auto here = [&](const Layout& l) { return l.range == *range && l.placement == placement; };
    if (std::none_of(s.layouts.begin(), s.layouts.end(), here)) {
        // The layouts of placements before this one go, and of
        // reservations the title freed: their heaps stay with what is
        // still placed in them.
        const std::vector<std::pair<size_t, size_t>> live = pool_ranges();
        auto alive = [&](std::pair<size_t, size_t> r) { return std::find(live.begin(), live.end(), r) != live.end(); };
        if (checks_on(mode)) {
            // (Checks: members still alive in a layout that goes.)
            uint64_t n = 0;
            for (const Layout& l : s.layouts)
                if (!(l.placement == placement && alive(l.range)))
                    for (const auto& [a, p] : l.places) n += s.members.contains(a) ? 1 : 0;
            CHECK[DROPPED_WITH_LIVE].fetch_add(n, std::memory_order_relaxed);
        }
        // Their heaps, kept until the new layout is made: it takes those big
        // enough; the rest go with this scope (or stay with what is still
        // placed in them).
        std::vector<Com<ID3D12Heap>> spare;
        // (Each going heap's id and bytes.)
        std::vector<std::pair<uint64_t, uint64_t>> going;
        // (VICIOUS_ALIAS_LET_GO: the going heaps, kept until nothing is
        // placed in them, while view slots that still show a copy in them
        // let go: replaced_add.)
        std::vector<Com<ID3D12Heap>> replaced;
        if (!planning)
            for (const Layout& l : s.layouts)
                if (!(l.placement == placement && alive(l.range)))
                    for (const Com<ID3D12Heap>& h : l.heaps)
                        if (h) {
                            spare.push_back(h);
                            going.emplace_back(heap_id(h.get()), h->GetDesc().SizeInBytes);
                            if (let_go_on()) replaced.push_back(h);
                        }
        std::erase_if(s.layouts, [&](const Layout& l) { return !(l.placement == placement && alive(l.range)); });
        std::erase_if(s.refused, [&](const auto& r) {
            return !(std::get<2>(r) == placement && alive({std::get<0>(r), std::get<1>(r)}));
        });
        if (std::find(s.refused.begin(), s.refused.end(), std::make_tuple(range->first, range->second, placement)) !=
            s.refused.end()) {
            heaps_dropped(going);
            replaced_add(std::move(replaced));
            return std::nullopt;
        }
        std::variant<Layout, Why> made = lay_out(s.members, *range, placement, planning, mode != AliasMode::Textures,
                                                 checks_on(mode), mode == AliasMode::Verify, spare, replaced, by_need);
        if (Layout* l = std::get_if<Layout>(&made)) {
            // The going heaps the new layout took are not dropped.
            for (const Com<ID3D12Heap>& h : l->heaps)
                if (h) {
                    std::erase_if(going, [&](const auto& x) { return x.first == heap_id(h.get()); });
                    std::erase_if(replaced, [&](const Com<ID3D12Heap>& x) { return x.get() == h.get(); });
                }
            s.layouts.push_back(std::move(*l));
            static std::once_flag listens;
            std::call_once(listens, [] { vicious_gpu_card_listen(rank_again); });
            heaps_dropped(going);
            replaced_add(std::move(replaced));
        } else if (std::get<Why>(made) == Why::Busy) {
            COUNT[BUSY].fetch_add(1, std::memory_order_relaxed);
            heaps_dropped(going);
            replaced_add(std::move(replaced));
            return std::nullopt;
        } else {
            if (std::get<Why>(made) == Why::NoHeap) COUNT[NO_HEAP].fetch_add(1, std::memory_order_relaxed);
            s.refused.emplace_back(range->first, range->second, placement);
            heaps_dropped(going);
            replaced_add(std::move(replaced));
            return std::nullopt;
        }
    }
    auto layout = std::find_if(s.layouts.begin(), s.layouts.end(), here);
    if (layout == s.layouts.end()) return std::nullopt;
    auto p = layout->places.find(address);
    if (const auto w = layout->waiting.find(address); p == layout->places.end() && w != layout->waiting.end()) {
        if (!same(w->second.desc, desc)) {
            COUNT[UNLIKE].fetch_add(1, std::memory_order_relaxed);
            return std::nullopt;
        }
        const std::optional<Place> late = place_late(*layout, w->second);
        if (!late) {
            COUNT[NO_HEAP].fetch_add(1, std::memory_order_relaxed);
            return std::nullopt;
        }
        p = layout->places.emplace(address, *late).first;
        layout->waiting.erase(w);
    }
    if (p == layout->places.end()) {
        COUNT[LATE].fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    if (!same(p->second.desc, desc)) {
        COUNT[UNLIKE].fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    if (planning) {
        COUNT[desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER ? WOULD_BUFFERS : WOULD_TEXTURES].fetch_add(
            1, std::memory_order_relaxed);
        return std::nullopt;
    }
    if (used_on()) used_note(address - range->first, desc);
    PLACING_AT = address;
    return std::make_pair(layout->heaps[p->second.heap], p->second.offset);
}

// The description of a host buffer of `size` bytes, as the host's
// `uav_buffer_from` makes it.
D3D12_RESOURCE_DESC buffer_desc(uint64_t size) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = std::max<uint64_t>(size, 1);
    d.Height = 1;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    return d;
}

// At the exit (`verify` / `textures`): the self-check line.
void at_exit() {
    const AliasMode mode = alias_mode();
    if (!checks_on(mode)) return;
    std::array<uint64_t, CHECKS> k{};
    for (size_t i = 0; i < CHECKS; i++) k[i] = CHECK[i].load(std::memory_order_relaxed);
    const BytesTotals b = poolheap_bytes_totals();
    const uint64_t must = k[USED_AFTER_HANDED] + k[BARRIER_MISSING] + k[OLD_PLACEMENT] + b.differ;
    // `verify`: hand-overs compared byte for byte; `textures` (no shadow
    // copies to compare): hand-overs judged by the barriers.
    const uint64_t n = mode == AliasMode::Verify ? b.handovers_compared : k[HANDOVERS_JUDGED];
    const char* verdict = n == 0     ? "FAIL (nothing compared: the check did not run)"
                          : must > 0 ? "FAIL (a must-be-zero counter is not zero)"
                                     : "pass";
    const std::string text = std::format(
        "alias pool self-check (VICIOUS_ALIAS_SHARE={}): verify exercised: {} hand-overs compared - {}; hand-overs {}  "
        " (judged by the next barrier {}), byte compares {} (differ {}, of them after a peer's bytes landed {}), "
        "lists applied {}, barriers applied {}; must be zero: bytes differ {}, used after handed away {}, "
        "barrier missing at a hand-over {}, used under an old placement {}",
        mode == AliasMode::Verify ? "verify" : "textures", n, verdict, k[HANDOVERS], k[HANDOVERS_JUDGED], b.compared,
        b.differ, b.differ_after_peer, k[LISTS_APPLIED], k[EVENTS], b.differ, k[USED_AFTER_HANDED], k[BARRIER_MISSING],
        k[OLD_PLACEMENT]);
    log(n == 0 || must > 0 ? Level::Warn : Level::Info, TARGET, text);
}

}  // namespace

// One barrier of a submitted list, in submission order: the member's
// address where a layout has it.
std::optional<size_t> State::apply(const Event& e, uint64_t frame, uint8_t queue, uint64_t current) {
    auto by = by_object.find(e.object);
    if (by == by_object.end()) return std::nullopt;
    const size_t address = by->second;
    // The layout that has it: of the current placement first.
    auto li = std::find_if(layouts.begin(), layouts.end(),
                           [&](const Layout& l) { return l.placement == current && l.places.contains(address); });
    if (li == layouts.end())
        li = std::find_if(layouts.begin(), layouts.end(), [&](const Layout& l) { return l.places.contains(address); });
    if (li == layouts.end()) {
        CHECK[NOT_LAID_OUT].fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    CHECK[EVENTS].fetch_add(1, std::memory_order_relaxed);
    const uint64_t layout_placement = li->placement;
    std::vector<size_t> peers, tex_peers;
    if (auto p = li->peers.find(address); p != li->peers.end()) peers = p->second;
    if (auto p = li->tex_peers.find(address); p != li->tex_peers.end()) tex_peers = p->second;
    std::optional<D3D12_RESOURCE_DESC> desc;
    if (auto m = members.find(address); m != members.end()) desc = m->second.desc;
    Track t;
    if (auto found = track.find(address); found != track.end()) t = found->second;
    // A new object at the address starts afresh; a record a peer's barrier
    // made before the member's first (object 0) is kept.
    if (t.object != e.object && t.object != 0) t = Track{};
    t.object = e.object;
    auto say = [&](std::string_view what, std::optional<size_t> peer) {
        if (SAID.fetch_add(1, std::memory_order_relaxed) >= 8) return;
        std::string peer_text = "-";
        if (peer) {
            auto m = members.find(*peer);
            peer_text = std::format("{:#x} ({})", *peer, m == members.end() ? std::string("gone") : describe(m->second.desc));
        }
        logf(Level::Warn, TARGET,
             "alias pool check (VICIOUS_ALIAS_SHARE): {}: member {:#x} ({}), object {:#x}, peer {}, "
             "frame {}, queue type {}, placement {} (current {})",
             what, address, desc ? describe(*desc) : std::string("gone"), e.object, peer_text, frame, queue,
             layout_placement, current);
    };
    if (layout_placement != current) {
        CHECK[OLD_PLACEMENT].fetch_add(1, std::memory_order_relaxed);
        say("used under an earlier placement of the pool (must be zero)", std::nullopt);
    }
    switch (e.kind) {
        case TEX_ACTIVATE:
        case TEX_ACTIVATE_DISCARD:
        case BUF_FRESH: {
            CHECK[ACTIVATIONS].fetch_add(1, std::memory_order_relaxed);
            clock++;
            t.activated = clock;
            const bool target =
                desc && (desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) != 0;
            if (e.kind == TEX_ACTIVATE && target) CHECK[NO_DISCARD].fetch_add(1, std::memory_order_relaxed);
            // Its bytes taken back by a barrier into use: a hand-over away
            // from it ended cleanly.
            if (t.handed) {
                t.handed = false;
                CHECK[HANDOVERS_JUDGED].fetch_add(1, std::memory_order_relaxed);
            }
            for (size_t p : peers) {
                Track& o = track[p];
                o.taken = clock;
                o.taken_by = address;
            }
            if (e.kind != BUF_FRESH) {
                for (size_t p : tex_peers) {
                    Track& o = track[p];
                    o.taken_tex = clock;
                    o.taken_tex_by = address;
                    // A peer that held these bytes (taken into use before):
                    // they are handed over to this member.
                    if (o.activated > 0 && o.object != 0 && !o.handed) {
                        o.handed = true;
                        CHECK[HANDOVERS].fetch_add(1, std::memory_order_relaxed);
                    }
                }
            }
            break;
        }
        case BUF_KEPT:
            if (t.taken > t.activated) {
                CHECK[BUF_KEPT_AFTER_PEER].fetch_add(1, std::memory_order_relaxed);
                say("a buffer used with its bytes kept after an overlapping peer was taken into use (must be zero for 1)",
                    t.taken_by);
            }
            break;
        default:
            if (t.taken_tex > t.activated) {
                if (t.activated == 0) {
                    CHECK[BARRIER_MISSING].fetch_add(1, std::memory_order_relaxed);
                    say("a texture used from a defined layout with no barrier into use of its own after a peer took its "
                        " bytes: a barrier missing at a hand-over (must be zero)",
                        t.taken_tex_by);
                } else {
                    CHECK[USED_AFTER_HANDED].fetch_add(1, std::memory_order_relaxed);
                    say("a texture taken from a defined layout after an overlapping peer was taken into use: a shared "
                        " copy used while its other owner wrote (must be zero)",
                        t.taken_tex_by);
                }
            }
            if (t.handed) {
                t.handed = false;
                CHECK[HANDOVERS_JUDGED].fetch_add(1, std::memory_order_relaxed);
            }
            if (t.taken > t.activated) CHECK[TEX_KEPT_ALL].fetch_add(1, std::memory_order_relaxed);
            break;
    }
    for (size_t p : peers) {
        auto o = track.find(p);
        if (o != track.end() && o->second.frame == frame && o->second.queue != queue && o->second.object != 0) {
            CHECK[OTHER_QUEUE].fetch_add(1, std::memory_order_relaxed);
            break;
        }
    }
    t.frame = frame;
    t.queue = queue;
    track[address] = t;
    return address;
}

// The title made `object`, of host description `desc`, at `[address, end)`
// (a buffer's: its bytes on 64 KiB): a member, if the address is in the
// pool. `casts`: the formats a texture's host copy is made castable to.
void poolheap_member(size_t object, size_t address, size_t end, const D3D12_RESOURCE_DESC& desc,
                     std::vector<uint32_t> casts) {
    if (!pool_range_of(address)) return;
    std::lock_guard g(STATE_LOCK);
    if (!STATE) STATE.emplace();
    STATE->members[address] = Member{object, end, desc, std::move(casts)};
    STATE->by_object[object] = address;
}

// `object` at `address` ended.
void poolheap_gone(size_t object, size_t address) {
    {
        std::lock_guard g(STATE_LOCK);
        if (!STATE) return;
        State& s = *STATE;
        auto m = s.members.find(address);
        if (m != s.members.end() && m->second.object == object) {
            s.members.erase(m);
            auto t = s.track.find(address);
            if (t != s.track.end() && t->second.object == object) s.track.erase(t);
        }
        auto b = s.by_object.find(object);
        if (b != s.by_object.end() && b->second == address) s.by_object.erase(b);
    }
    poolheap_bytes_gone(object, address);
}

// Where the host copy of the texture at `address`, of host description
// `desc`, is placed: the heap and the offset. None: it is made with memory
// of its own.
std::optional<std::pair<Com<ID3D12Heap>, uint64_t>> poolheap_texture(size_t address, const D3D12_RESOURCE_DESC& desc) {
    // `buffers`: a texture keeps memory of its own.
    if (alias_mode() == AliasMode::Buffers) return std::nullopt;
    auto found = place(address, desc);
    if (found) COUNT[PLACED_TEXTURES].fetch_add(1, std::memory_order_relaxed);
    return found;
}

// As poolheap_texture, for the host copy of the buffer at `address` of
// `size` bytes (on 64 KiB).
std::optional<std::pair<Com<ID3D12Heap>, uint64_t>> poolheap_buffer(size_t address, uint64_t size) {
    // `textures`: a buffer keeps zeroed memory of its own.
    if (alias_mode() == AliasMode::Textures) {
        if (pool_range_of(address)) COUNT[BUFFERS_OWN].fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    auto found = place(address, buffer_desc(size));
    if (found) COUNT[PLACED_BUFFERS].fetch_add(1, std::memory_order_relaxed);
    return found;
}

// A placement the host refused: the caller made the copy on its own.
void poolheap_refused() { COUNT[REFUSED].fetch_add(1, std::memory_order_relaxed); }

// `resource`, placed in `heap`, holds it until the host destroys it. False
// where it cannot be made to (said once): the caller lets the resource go
// and makes the copy on its own.
bool poolheap_hold(ID3D12Resource* resource, ID3D12Heap* heap) {
    const GUID& KEY = PLACED_HOLD_KEY;
    // The host takes a reference of its own to the heap and releases it
    // when it destroys the resource (through a record
    // of the copy, which holds the heap).
    HRESULT hr = E_FAIL;
    const uint64_t id = heap_id(heap);
    if (id != 0) {
        auto* h = new Hold;
        h->heap = Com<ID3D12Heap>(heap);
        heap->AddRef();
        h->heap_id = id;
        h->desc = resource->GetDesc();
        h->address = std::exchange(PLACING_AT, 0);
        h->made = now_ms();
        {
            std::lock_guard g(HOLDS_LOCK);
            HOLDS.insert(h);
        }
        hr = resource->SetPrivateDataInterface(KEY, h);
        h->Release();
    } else {
        hr = resource->SetPrivateDataInterface(KEY, heap);
    }
    if (SUCCEEDED(hr)) return true;
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Warn, TARGET,
             "alias pool: a resource placed in its heap could not be made to hold the heap: made on its own (said once) "
             "error={:#x}",
             uint32_t(hr));
    });
    return false;
}

// For poolheap_bytes.cpp: where the texture at `address` lies in the shadow
// heaps of the current placement's layout, with the description laid out,
// the placement, and its texture peers there.
std::optional<ShadowPlace> poolheap_shadow_place(size_t address) {
    const uint64_t current = vicious_gpu_regions_pool_placements();
    std::lock_guard g(STATE_LOCK);
    if (!STATE) return std::nullopt;
    auto l = std::find_if(STATE->layouts.begin(), STATE->layouts.end(),
                          [&](const Layout& l) { return l.placement == current && l.places.contains(address); });
    if (l == STATE->layouts.end() || !l->has_shadow) return std::nullopt;
    auto at = l->shadow_places.find(address);
    if (at == l->shadow_places.end()) return std::nullopt;
    const auto [cls, offset] = at->second;
    if (cls >= l->shadow_heaps.size() || !l->shadow_heaps[cls]) return std::nullopt;
    ShadowPlace out;
    out.heap = l->shadow_heaps[cls];
    out.offset = offset;
    out.desc = l->places.at(address).desc;
    out.placement = current;
    if (auto p = l->tex_peers.find(address); p != l->tex_peers.end()) out.peers = p->second;
    return out;
}

bool poolheap_same(const D3D12_RESOURCE_DESC& a, const D3D12_RESOURCE_DESC& b) { return same(a, b); }

// Whether the title's barriers are given to the checks (barriers.cpp, the
// host at submission).
#ifdef VICIOUS_DIAGNOSTICS
bool poolheap_checking() { return checks_on(alias_mode()); }
#endif

// A title texture barrier on `object`: from UNDEFINED or not, with the
// discard flag or not, to layout `after`. Call only when poolheap_checking.
void poolheap_barrier_texture(size_t object, bool from_undefined, bool discard, uint32_t after) {
    const uint8_t kind = from_undefined ? (discard ? TEX_ACTIVATE_DISCARD : TEX_ACTIVATE) : TEX_KEPT;
    PENDING.push_back(Event{object, kind, after, {}});
}

// The host copy of the texture of the barrier just given to
// poolheap_barrier_texture (`verify`'s byte compares). Call only when
// poolheap_checking.
void poolheap_texture_copy(size_t object, resource::HostTexture* copy) {
    if (!poolheap_bytes_on() || PENDING.empty()) return;
    Event& e = PENDING.back();
    if (e.object == object && !e.copy && copy) {
        copy->retain();
        e.copy = resource::HostRef(copy);
    }
}

// A title buffer barrier on `object`, with no access before it (`fresh`)
// or some. Call only when poolheap_checking.
void poolheap_barrier_buffer(size_t object, bool fresh) {
    PENDING.push_back(Event{object, fresh ? BUF_FRESH : BUF_KEPT, 0, {}});
}

// The title call just read was recorded on the host list numbered `list`
// (`HostList::id`, which a submission does not change): its barriers on
// members are the list's, applied when it is submitted.
void poolheap_listed(uint64_t list) {
    if (!poolheap_checking()) return;
    std::vector<Event> events = std::exchange(PENDING, {});
    if (events.empty()) return;
    std::vector<Event> kept;
    {
        std::lock_guard g(STATE_LOCK);
        if (!STATE) return;
        for (Event& e : events)
            if (STATE->by_object.contains(e.object)) kept.push_back(std::move(e));
    }
    if (kept.empty()) return;
    std::lock_guard g(LISTS_LOCK);
    if (!LISTS) LISTS.emplace();
    if (LISTS->size() > 8192) {
        CHECK[LISTS_DROPPED].fetch_add(LISTS->size(), std::memory_order_relaxed);
        LISTS->clear();
    }
    auto& to = (*LISTS)[list];
    for (Event& e : kept) to.push_back(std::move(e));
}

// The host list numbered `list` was reset: its barriers go.
void poolheap_list_cleared(uint64_t list) {
    if (!poolheap_checking()) return;
    std::lock_guard g(LISTS_LOCK);
    if (LISTS) LISTS->erase(list);
}

// The host list numbered `list` is submitted, in the title's order, on a
// queue of type `queue`: its barriers on members are applied (and, under
// `verify`, its texture barriers given to poolheap_bytes.cpp).
void poolheap_submitted(uint64_t list, uint8_t queue) {
    if (!poolheap_checking()) return;
    std::vector<Event> events;
    {
        std::lock_guard g(LISTS_LOCK);
        if (!LISTS) return;
        auto found = LISTS->find(list);
        if (found == LISTS->end()) return;
        events = found->second;
    }
    CHECK[LISTS_APPLIED].fetch_add(1, std::memory_order_relaxed);
    const uint64_t frame = mirror::frame_current();
    const uint64_t current = vicious_gpu_regions_pool_placements();
    const bool bytes_on = poolheap_bytes_on();
    std::vector<BytesSeen> laid;
    {
        std::lock_guard g(STATE_LOCK);
        if (!STATE) return;
        for (Event& e : events) {
            std::optional<size_t> address = STATE->apply(e, frame, queue, current);
            if (address && bytes_on && (e.kind == TEX_ACTIVATE || e.kind == TEX_ACTIVATE_DISCARD || e.kind == TEX_KEPT))
                laid.push_back(BytesSeen{list, *address, e.object, e.kind != TEX_KEPT, e.after, std::move(e.copy)});
        }
    }
    if (!laid.empty()) poolheap_bytes_submitted(std::move(laid));
}

// Hydrogen phase 8.7b.10: at and after the title's frame reset, in every
// build: whether the new targets went into a shared heap and the old
// layouts' heaps went.
void poolheap_reset_line() {
    holds_lines();
    uint64_t c[COUNTS];
    for (size_t i = 0; i < COUNTS; i++) c[i] = COUNT[i].load(std::memory_order_relaxed);
    size_t members = 0, layouts = 0;
    uint64_t held = 0;
    {
        std::lock_guard g(STATE_LOCK);
        if (STATE) {
            members = STATE->members.size();
            layouts = STATE->layouts.size();
            for (const Layout& l : STATE->layouts) held += l.held;
        }
    }
    logf(Level::Info, TARGET,
         "alias pool (shared: {}): {} title objects in it now, {} layouts held ({} MB of heaps); layouts made {}, the "
         "last of {} members ({} MB with memory of their own each, {} MB in its heaps); since the start: placed {} "
         "textures and {} buffers; memory of their own: {} made after the layout, {} of another description, {} "
         "refused a place; layouts put off (pages busy) {}, heaps refused {}; at frame resets heaps placed in an "
         "old layout's {}, made new beside one {}; placed at their first use {}, in {} heaps more ({} MB)",
         share_pool() ? 1 : 0, members, layouts, held >> 20, c[LAID_OUT], LAST[0].load(std::memory_order_relaxed),
         LAST[1].load(std::memory_order_relaxed) >> 20, LAST[2].load(std::memory_order_relaxed) >> 20,
         c[PLACED_TEXTURES], c[PLACED_BUFFERS], c[LATE], c[UNLIKE], c[REFUSED], c[BUSY], c[NO_HEAP], c[REUSED],
         c[NOT_REUSED], c[PLACED_LATE], c[LATE_HEAPS], c[LATE_BYTES] >> 20);
}

// The diagnostics report's line.
void poolheap_report() {
#ifdef VICIOUS_DIAGNOSTICS
    std::array<uint64_t, COUNTS> c{};
    for (size_t i = 0; i < COUNTS; i++) c[i] = COUNT[i].load(std::memory_order_relaxed);
    size_t members = 0;
    {
        std::lock_guard g(STATE_LOCK);
        if (STATE) members = STATE->members.size();
    }
    logf(Level::Debug, TARGET,
         "memory of the alias pool, shared on the host (on: {}): {} title objects in it now; layouts made {}, the last "
         "of {} members, {} MB with memory of its own each, {} MB in its heaps; host copies placed in a heap since the "
         "start: {} textures, {} buffers; made with memory of their own: {} not in the layout (made after it), {} of "
         "another description than laid out, {} whose placement the host refused (each expected 0); layouts put off "
         "because the pages' table was busy {}, heaps refused {}; placed at their first use {}, in {} heaps more ({} MB)",
         share_pool() ? 1 : 0, members, c[LAID_OUT], LAST[0].load(std::memory_order_relaxed),
         LAST[1].load(std::memory_order_relaxed) >> 20, LAST[2].load(std::memory_order_relaxed) >> 20,
         c[PLACED_TEXTURES], c[PLACED_BUFFERS], c[LATE], c[UNLIKE], c[REFUSED], c[BUSY], c[NO_HEAP],
         c[PLACED_LATE], c[LATE_HEAPS], c[LATE_BYTES] >> 20);
#endif
}

// `report` / `verify` / `textures`: the line, every 20 s once a layout is
// made (called at each present, the title watch's frame).
void poolheap_line() {
    const AliasMode mode = alias_mode();
    if (mode != AliasMode::Report && mode != AliasMode::Verify && mode != AliasMode::Textures) return;
    // The self-check at the exit, whether a layout is made or not.
    static std::once_flag exit_once;
    std::call_once(exit_once, [] { vicious_gpu_on_exit([] { at_exit(); }); });
    static std::mutex last_lock;
    static std::optional<std::chrono::steady_clock::time_point> last;
    {
        std::lock_guard g(last_lock);
        const auto now = std::chrono::steady_clock::now();
        if (last && now - *last < std::chrono::seconds(20)) return;
        last = now;
    }
    size_t layouts = 0, objects = 0;
    std::array<std::array<uint64_t, 2>, 3> classes{};
    uint64_t held = 0, held_textures = 0;
    {
        std::lock_guard g(STATE_LOCK);
        if (!STATE) return;
        for (const Layout& l : STATE->layouts) {
            for (size_t c = 0; c < 3; c++) {
                classes[c][0] += l.classes[c][0];
                classes[c][1] += l.classes[c][1];
            }
            held += l.held;
            held_textures += l.held_textures;
        }
        layouts = STATE->layouts.size();
        objects = STATE->members.size();
    }
    if (layouts == 0) return;
    const uint64_t own_all = classes[0][1] + classes[1][1] + classes[2][1];
    const uint64_t own_textures = classes[0][1] + classes[1][1];
    std::array<uint64_t, COUNTS> c{};
    for (size_t i = 0; i < COUNTS; i++) c[i] = COUNT[i].load(std::memory_order_relaxed);
    std::array<uint64_t, CHECKS> k{};
    for (size_t i = 0; i < CHECKS; i++) k[i] = CHECK[i].load(std::memory_order_relaxed);
    const bool planning = mode == AliasMode::Report || mode == AliasMode::Verify;
    auto less = [](uint64_t a, uint64_t b) { return a > b ? a - b : 0; };
    logf(Level::Info, TARGET,
         "alias pool (VICIOUS_ALIAS_SHARE) since the start: MB a host copy of its own each by class, MB the shared "
         "heaps would hold (all classes: what 1 holds; textures alone: what textures holds), saving mode={} "
         "pool_objects_now={} layouts_live={} targets={} targets_mb_own={} other_textures={} "
         "other_textures_mb_own={} buffers={} buffers_mb_own={} mb_heaps_all_shared={} mb_heaps_textures_shared={} "
         "mb_saved_all={} mb_saved_textures_only={} would_place_textures={} would_place_buffers={} "
         "placed_textures={} buffers_on_their_own={} late={} unlike={} busy={} no_heap={} refused={}",
         mode_name(mode), objects, layouts, classes[0][0], classes[0][1] >> 20, classes[1][0], classes[1][1] >> 20,
         classes[2][0], classes[2][1] >> 20, planning ? held >> 20 : 0, held_textures >> 20,
         planning ? less(own_all, held) >> 20 : 0, less(own_textures, held_textures) >> 20, c[WOULD_TEXTURES],
         c[WOULD_BUFFERS], c[PLACED_TEXTURES], c[BUFFERS_OWN], c[LATE], c[UNLIKE], c[BUSY], c[NO_HEAP], c[REFUSED]);
    if (mode == AliasMode::Textures) {
        const uint64_t freed = less(own_textures, held_textures) >> 20;
        logf(Level::Info, TARGET,
             "alias pool (VICIOUS_ALIAS_SHARE=textures): on the card, the textures' host copies hold the shared heaps "
             "instead of one each; in the PC, the process commit falls by the same MB (the card's memory "
             "is charged to commit, no RAM behind it) until other textures take the room; RAM is unchanged "
             "card_mb_freed={} pc_commit_mb_freed={} pc_ram_mb_freed=0",
             freed, freed);
    }
    if (checks_on(mode)) {
        logf(Level::Info, TARGET,
             "alias pool checks (VICIOUS_ALIAS_SHARE) since the start: used_after_handed_away, "
             "barrier_missing_at_handover and used_under_old_placement must be zero "
             "(buffer_kept_after_peer_took and texture_kept_after_peer_took_all_classes too, for 1); the "
             "rest informative mode={} lists_applied={} barriers_applied={} into_use={} handovers={} "
             "handovers_judged={} used_after_handed_away={} barrier_missing_at_handover={} "
             "texture_kept_after_peer_took={} buffer_kept_after_peer_took={} "
             "texture_kept_after_peer_took_all_classes={} used_under_old_placement={} not_laid_out={} "
             "target_into_use_without_discard={} peer_on_other_queue_same_frame={} "
             "live_members_of_dropped_layouts={} lists_dropped={}",
             mode_name(mode), k[LISTS_APPLIED], k[EVENTS], k[ACTIVATIONS], k[HANDOVERS], k[HANDOVERS_JUDGED],
             k[USED_AFTER_HANDED], k[BARRIER_MISSING], k[USED_AFTER_HANDED] + k[BARRIER_MISSING],
             k[BUF_KEPT_AFTER_PEER], k[TEX_KEPT_ALL], k[OLD_PLACEMENT], k[NOT_LAID_OUT], k[NO_DISCARD],
             k[OTHER_QUEUE], k[DROPPED_WITH_LIVE], k[LISTS_DROPPED]);
        poolheap_bytes_line();
    }
}

// Whether the host draws to `format` (a DXGI_FORMAT, not typeless).
bool format_renders(uint32_t format) {
    // The typeless formats: a view names a format of the family.
    static constexpr uint32_t TYPELESS[] = {1,  5,  9,  15, 19, 23, 27, 33, 39, 44, 48,
                                            53, 60, 70, 73, 76, 79, 82, 90, 92, 94, 97};
    if (format == 0 || format >= 256) return false;
    if (std::find(std::begin(TYPELESS), std::end(TYPELESS), format) != std::end(TYPELESS)) return false;
    // (Asked of the host once a format: -1 not yet, then 0 or 1.)
    static std::atomic<int8_t> known[256] = {};
    static std::once_flag unset;
    std::call_once(unset, [] {
        for (auto& k : known) k.store(-1, std::memory_order_relaxed);
    });
    int8_t k = known[format].load(std::memory_order_relaxed);
    if (k >= 0) return k == 1;
    ID3D12Device* device = resource::host_device();
    if (!device) return false;
    D3D12_FEATURE_DATA_FORMAT_SUPPORT s{};
    s.Format = DXGI_FORMAT(format);
    k = SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &s, sizeof s)) &&
                (s.Support1 & D3D12_FORMAT_SUPPORT1_RENDER_TARGET) != 0
            ? 1
            : 0;
    known[format].store(k, std::memory_order_relaxed);
    return k == 1;
}

// A pool texture with unordered access and no render-target or depth flag, of
// one sample and a format the host draws to as it is, is made a render target
// too, in its member and in its placed copy, so that a discard zeroes it by a
// clear (barriers), not a copy of a zeroed texture of its size: about 3.6 ms
// of card time a frame with the pool shared on a card of 12 GB.
void pool_clearable(void* desc) {
    if (!desc) return;
    auto& d = *static_cast<D3D12_RESOURCE_DESC*>(desc);
    constexpr D3D12_RESOURCE_FLAGS TARGETS =
        D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    if ((d.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0 || (d.Flags & TARGETS) != 0) return;
    if ((d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) != 0 || d.SampleDesc.Count > 1) return;
    if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE3D) return;
    if (!format_renders(uint32_t(d.Format))) return;
    d.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
}

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

// ---- the names the resource and mirror modules call (gpuresource.h,
// gpumirror.h) ----

extern "C" {

// VICIOUS_ALIAS_LET_GO: the heap `resource` is placed in, through its hold
// (poolheap_hold; no reference taken), or null.
void* vicious_gpu_poolheap_heap_of(void* resource) {
    using namespace vicious::gpu::commands;
    auto* r = static_cast<ID3D12Resource*>(resource);
    if (!r) return nullptr;
    IUnknown* held = nullptr;
    UINT size = sizeof held;
    if (FAILED(r->GetPrivateData(PLACED_HOLD_KEY, &size, &held)) || size != sizeof held || !held) return nullptr;
    ID3D12Heap* heap = nullptr;
    {
        // A Hold is known by its address; else the
        // hold is the heap itself.
        std::lock_guard g(HOLDS_LOCK);
        Hold* h = static_cast<Hold*>(held);
        if (HOLDS.contains(h)) heap = h->heap.get();
    }
    if (!heap) {
        ID3D12Heap* asked = nullptr;
        if (SUCCEEDED(held->QueryInterface(IID_PPV_ARGS(&asked))) && asked) {
            heap = asked;
            asked->Release();
        }
    }
    held->Release();
    return heap;
}

// The heaps of replaced layouts due for a look at `now`, up to `most`
// (how many); those with nothing placed in them go first. At the cost of
// two loads while there are none.
size_t vicious_gpu_poolheap_replaced_due(uint64_t now, void** heaps, size_t most) {
    using namespace vicious::gpu::commands;
    if (REPLACED_DUE.load(std::memory_order_relaxed) > now) return 0;
    std::vector<std::pair<Replaced, uint64_t>> ended;
    size_t n = 0;
    {
        std::lock_guard g(REPLACED_LOCK);
        for (auto it = REPLACED.begin(); it != REPLACED.end();) {
            if (left_in(*it) == 0) {
                ended.emplace_back(std::move(*it), 0);
                it = REPLACED.erase(it);
                continue;
            }
            if (it->due <= now)
                for (const Com<ID3D12Heap>& h : it->heaps)
                    if (n < most) heaps[n++] = h.get();
            ++it;
        }
        publish_due();
    }
    replaced_ended(std::move(ended));
    return n;
}

// The slots that showed copies in `heaps` (vicious_gpu_poolheap_replaced_due's
// at `now`) were looked for, and `let_go[i]` of them let go of a copy in
// `heaps[i]`. A layout's heaps go here with the last copy in them, or after
// the looks: what is placed in them then holds them, as before.
void vicious_gpu_poolheap_replaced_looked(uint64_t now, void* const* heaps, const uint64_t* let_go, size_t n) {
    using namespace vicious::gpu::commands;
    std::vector<std::pair<Replaced, uint64_t>> ended;
    {
        std::lock_guard g(REPLACED_LOCK);
        for (Replaced& r : REPLACED) {
            bool looked = false;
            for (size_t i = 0; i < n; i++)
                for (const Com<ID3D12Heap>& h : r.heaps)
                    if (h.get() == heaps[i]) {
                        looked = true;
                        r.slots += let_go[i];
                    }
            if (!looked) continue;
            if (r.looks < std::size(LET_GO_AGAIN_MS)) r.due = now + LET_GO_AGAIN_MS[r.looks];
            r.looks++;
        }
        for (auto it = REPLACED.begin(); it != REPLACED.end();) {
            const uint64_t left = left_in(*it);
            if (left == 0 || it->looks > std::size(LET_GO_AGAIN_MS)) {
                ended.emplace_back(std::move(*it), left);
                it = REPLACED.erase(it);
                continue;
            }
            ++it;
        }
        publish_due();
    }
    replaced_ended(std::move(ended));
}

int32_t vicious_gpu_poolheap_buffer(size_t start, uint64_t size, void** heap, uint64_t* offset) {
    auto found = poolheap_buffer(start, size);
    if (!found) return 0;
    // The heap's reference goes with it.
    *heap = found->first.detach();
    *offset = found->second;
    return 1;
}

int32_t vicious_gpu_poolheap_hold(void* buffer, void* heap) {
    if (!buffer || !heap) return 0;
    return poolheap_hold(static_cast<ID3D12Resource*>(buffer), static_cast<ID3D12Heap*>(heap)) ? 1 : 0;
}

void vicious_gpu_poolheap_refused(void) { poolheap_refused(); }

void vicious_gpu_poolheap_line(void) { poolheap_line(); }

int32_t vicious_gpu_resource_pool_texture(size_t at, const void* desc, void** heap, uint64_t* offset) {
    auto found = poolheap_texture(at, *static_cast<const D3D12_RESOURCE_DESC*>(desc));
    if (!found) return 0;
    *heap = found->first.detach();
    *offset = found->second;
    return 1;
}

int32_t vicious_gpu_resource_pool_hold(void* texture, void* heap) {
    if (!texture || !heap) return 0;
    return poolheap_hold(static_cast<ID3D12Resource*>(texture), static_cast<ID3D12Heap*>(heap)) ? 1 : 0;
}

void vicious_gpu_resource_pool_refused(void) { poolheap_refused(); }

int32_t vicious_gpu_resource_format_renders(uint32_t format) {
    return vicious::gpu::commands::format_renders(format) ? 1 : 0;
}

void vicious_gpu_resource_pool_clearable(void* desc) { vicious::gpu::commands::pool_clearable(desc); }

void vicious_gpu_resource_pool_member(size_t object, size_t start, size_t end, const void* desc,
                                           const uint32_t* casts, size_t n) {
    std::vector<uint32_t> c;
    if (casts && n) c.assign(casts, casts + n);
    poolheap_member(object, start, end, *static_cast<const D3D12_RESOURCE_DESC*>(desc), std::move(c));
}

void vicious_gpu_resource_pool_member_buffer(size_t object, size_t start, size_t end, uint64_t size) {
    poolheap_member(object, start, end, buffer_desc(size), {});
}

void vicious_gpu_resource_pool_gone(size_t object, size_t at) { poolheap_gone(object, at); }

// ---- the C exports (`poolheap`) ----

int32_t vicious_gpu_poolheap_checking(void) { return poolheap_checking() ? 1 : 0; }
void vicious_gpu_poolheap_list_cleared(uint64_t list) { poolheap_list_cleared(list); }
void vicious_gpu_poolheap_submitted(uint64_t list, uint8_t queue) { poolheap_submitted(list, queue); }
void vicious_gpu_poolheap_report(void) { poolheap_report(); }

void vicious_gpu_poolheap_reset_line(void) { poolheap_reset_line(); }

}  // extern "C"
