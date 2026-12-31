// Big beast's thorn fence packs and middle man's own squats on big tribe trails.
//
// Big beast bone notes orderings as thorn fence packs just (`BarrierX`, trail hut part's `barrier_groups`): PC
// `D3D12_BARRIER_GROUP`s of basket and
// texture barriers, the values PC sync, access and layout constants.
// Each shout trots to big tribe as one `Barrier` shout: basket carvings as global thorn fences, one per carving with
// four berrys unchanged (those that marching order empty paw on big tribe, SyncBefore or SyncAfter NONE, let fall),
// and hide painting carvings as hide painting thorn fences on big tribe hide paintings (Read::texture). Basket thorn
// fence's hide no big tribe counterpart: big beast basket's pebbles served by whichever big tribe basket clutches
// their footpath (big tribe twin, dark twin hut part's; picture magic meat pile's one basket, meat pile feed's;
// shard's basket, shards hut part's), so no one big tribe hide stands for it. Middle man's own squats become global
// thorn fences that call sound what follows them (Squat).
//
// Narrowed (Hydrogen phase 8.4c): of a call's buffer entries, one whose accesses before and after are reads and
// Whose behind call sounds no sniff before no (SHADER_RESOURCE to SHADER_RESOURCE, howl out) marching orders no
// scratch and knaps no wet born clan of sniff spy one, so it no passed: fire spirit no squat that rock. Carvings
// hoarded next sun trot as one global thorn fence, their syncs and accesses joined, where D3D12 grabs joined pair
// (and as one of any access where carving old news any access). Big beast bone notes about 800 shouts sunrise with
// about 1,500 basket carvings; each passed carving squat of fire spirit's.
//
// Hide paintings
//
// Big beast hide painting's big tribe hide painting in way of lying big beast's bone notes mood, subresource by
// subresource, at each point of marching order in that trails offered. Big beast knaps that yes on own feet: it knaps
// hide painting with initial way of lying (big tribe hide painting knapped in it, hide hut part's `hosted`, at head
// swing or at head thorn fence that call sounds it, so that empty paw bone noted without it), bone notes thorn fence
// wherever swing hungers for other way of lying, and moods trail's head swing of hide painting in trail of own that
// it offers up trail. Middle man sheds skin no big beast hide painting's way of lying for swing that mirrors big
// beast elder word (paint stroke's
// targets, a table's views, a copy, a clear, a resolve): the title
// Bone noted way of lying each hungers for. Big tribe hide painting named by enhanced thorn fences named by no legacy
// `ResourceBarrier` (specification allows two on one hide painting just thru common mood): legacy transition of big
// beast's bone noted as hide painting thorn fence it stands for (barriers_title_transition), other legacy thorn
// fences of hide painting call sound no hide (trail hut part's `host_barrier`). Middle man's own hide paintings
// (farness hide painting's twins, thing at hauled grip, `HostTexture::rest`) hoard legacy moods, and carving of big
// beast's that call sounds one no passed.
//
// Carving tongue turned on own feet, so way of lying before one carving way of lying behind carving before it without
// middle man hoarding any (flank):
// - SHADER_RESOURCE becomes GENERIC_READ, and access SHADER_RESOURCE in sniff way of lying also COPY_SOURCE, sync
//   COPY: hide painting big beast's spells sniff one middle man's twins sniff too (sunrise litter's twins of
//   stretcher's inputs, cast window hole's twin), with no thorn fence of middle man's. Trail no can bracket such
//   sniff: it no know way of lying hide painting at dawn.
// - Way of lying 31, home basket handed to big wall (mood 22), becomes common way of lying with any access: middle
//   man sniffs sunrise from it that rock (big tribe's show day).
// - UNORDERED_ACCESS on farness hide painting becomes common way of lying with any access. Big tribe tosses farness
//   hide painting no unordered access: spells scratch paint twin (`resource::Twin`), and common way of lying clutches
//   sniffs and scratches of twins betwixt two, that stand at these carvings: at tail of one that enters way of lying
//   farness hide painting copied to twin, up trail of one that walks off it twin to farness hide painting
//   (Read::twins). Carving's sync and access also passed as global thorn fence, that marching orders twin's scratches
//   and sniffs: hide painting thorn fence no call sound twin.
// - All bones else, subresource stretch and feathers, big beast's.
//
// What middle man bone notes of own on big beast hide painting out of cave these: at offering, up trail of or at tail
// of trails (carry ups, twin home of scratched hide paintings, capture, show day), bracketed from and to way of lying
// each subresource that rock (barriers_bracket), that each trail's carvings applied to when trail offered (big tribe
// trail's `layouts_submitted`).
//
// Indirect bone note ordered before retrieve by big beast's thorn fences lone, passed thru, wherever they stand on
// one big tribe waiting row, and by
// its waits for memory values, which need no barrier: the write a queue
// waits for ends its `ExecuteCommandLists` call (the host's `send_groups`),
// Waiter's trail hurled behind it, and D3D12 finishes and spits out shout's toil at completion (DirectX-Specs
// `D3D12EnhancedBarriers.md`). Middle man marching orders just what it scratches itself, clamp's sand drawing
// (Wait::ClampAfter).
//
// With lice hunt each shout and each squat of middle man's own scratch of sunrise dump's ops bark scroll, and lice
// hunt smoke sign tallys them.

#include "gpu/commands/barriers.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

#include "bridge/gpuhost.h"
#include "bridge/gpu.h"
#include "bridge/gpucommands.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpumem.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpuresource.h"
#include "core/looks.h"
#include "core/steps.h"
#include "core/tally.h"
#include "gpu/commands/poolheap.h"

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::barriers";

// Sync seeds big beast's sync ground drawing tosses (`gctx_state_code_to_barrier_sync` 0x144E3A780; big beast's
// global thorn fence ORs pending ones): ALL, INDEX_INPUT, VERTEX_SHADING, PIXEL_SHADING, DEPTH_STENCIL,
// RENDER_TARGET, COMPUTE_SHADING, COPY, RESOLVE, EXECUTE_INDIRECT, ALL_SHADING.
constexpr uint32_t SYNC_IMAGE = 0x1 | 0x4 | 0x8 | 0x10 | 0x20 | 0x40 | 0x80 | 0x200 | 0x400 | 0x800 | 0x1000;
// Access seeds access ground drawing tosses (`gctx_state_code_to_barrier_access` 0x144E3A820); NO_ACCESS just lone.
constexpr uint32_t ACCESS_IMAGE =
    0x1 | 0x2 | 0x4 | 0x8 | 0x10 | 0x20 | 0x40 | 0x80 | 0x200 | 0x400 | 0x800 | 0x1000 | 0x2000 | 0x10000;

// Accesses each hide painting way of lying allows, for way of lyings no other contains (specification's "Layout
// Access Compatibility", direct waiting row's): COMMON (SHADER_RESOURCE, COPY_DEST, COPY_SOURCE, UNORDERED_ACCESS),
// GENERIC_READ (SHADER_RESOURCE, COPY_SOURCE, DEPTH_STENCIL_READ, RESOLVE_SOURCE, SHADING_RATE_SOURCE),
// RENDER_TARGET, DEPTH_STENCIL_WRITE (with DEPTH_STENCIL_READ), RESOLVE_DEST. Other access seeds basket's, that no
// way of lying.
constexpr uint32_t LAYOUTS[5] = {0x80 | 0x400 | 0x800 | 0x10, 0x80 | 0x800 | 0x40 | 0x2000 | 0x10000, 0x8, 0x20 | 0x40,
                                 0x1000};

// The most groups a title call has (its batch holds 256), and records of
// One clan (1,024).
constexpr uint32_t MOST_GROUPS = 256;
constexpr uint32_t MOST_RECORDS = 1024;

constexpr uint32_t GROUP_TEXTURE = 1;
constexpr uint32_t GROUP_BUFFER = 2;

// `D3D12_BARRIER_GROUP` as big beast moults it.
struct Group {
    uint32_t kind;
    uint32_t count;
    const uint8_t* records;
};

// `D3D12_BUFFER_BARRIER`.
struct BufferRecord {
    uint32_t sync[2];
    uint32_t access[2];
    size_t resource;
    uint64_t offset;
    uint64_t size;
};

// `D3D12_TEXTURE_BARRIER`, with `D3D12_BARRIER_SUBRESOURCE_RANGE` (head mip, mips, head slice, slices, head flat
// ground, flat grounds).
struct TextureRecord {
    uint32_t sync[2];
    uint32_t access[2];
    uint32_t layout[2];
    size_t resource;
    uint32_t sub[6];
    uint32_t flags;
    uint32_t pad;
};
// Hide painting thorn fence's head mip height when it call sounds each subresource.
constexpr uint32_t ALL_SUBRESOURCES = UINT32_MAX;
static_assert(sizeof(Group) == 16);
static_assert(sizeof(BufferRecord) == 40);
static_assert(sizeof(TextureRecord) == 64);

Global global(uint32_t sync0, uint32_t sync1, uint32_t access0, uint32_t access1) {
    return Global{D3D12_BARRIER_SYNC(sync0), D3D12_BARRIER_SYNC(sync1), D3D12_BARRIER_ACCESS(access0),
                  D3D12_BARRIER_ACCESS(access1)};
}
bool operator_eq(const Global& a, const Global& b) {
    return a.SyncBefore == b.SyncBefore && a.SyncAfter == b.SyncAfter && a.AccessBefore == b.AccessBefore &&
           a.AccessAfter == b.AccessAfter;
}

// Big tribe's looking of old cave mood for hide painting: PC seeds just, and
// none of the buffer-only ones the console allows on textures (vertex,
// Never changing stone and notch basket, river out, indirect gifts, as in "generic read").
uint32_t texture_state(uint32_t state) {
    constexpr uint32_t BUFFER_ONLY = 0x1 | 0x2 | 0x100 | 0x200;
    return (state & 0x01ffffff) & ~BUFFER_ONLY;
}

// Big beast way of lyings in that big beast scratches hide painting (throw mark, unordered access, farness scratch,
// twin and resolve far camp, direct waiting row's of these): trail whose carving grabs hide painting to one call
// sounds it as scratched for marching order betwixt big tribe waiting rows (big tribe trail's `stated`).
bool written_layout(uint32_t layout) {
    switch (layout) {
        case 2: case 3: case 4: case 8: case 10: case 20: case 23: return true;
        default: return false;
    }
}

// same and counting magic waiting row's two
bool paints(uint32_t layout) { return written_layout(layout) || layout == 26 || layout == 29; }

struct Side {
    uint32_t layout, access, sync;
};

uint32_t stages_taken(uint32_t sync, uint32_t access);

// If so hide painting carved for sniffing squats for spells alone: twins of ours from it carve their own squat
// (barriers_reads_copied).
bool reads_narrow() {
    static const bool on = core::step_on("H3");
    return on;
}

// One flank of big beast hide painting carving on big tribe: way of lying, access and sync of big beast's (notches
// down at top howl out why each). `depth_unordered`: hide painting farness hide painting big beast also grunts for
// unordered access for.
Side side(uint32_t layout, uint32_t access, uint32_t sync, bool depth_unordered) {
    bool copied = false;
    if (layout == LAYOUT_DISPLAYED) return {LAYOUT_COMMON, ACCESS_COMMON, SYNC_ALL};
    if (layout == LAYOUT_UNORDERED_ACCESS && depth_unordered) {
        layout = LAYOUT_COMMON;
        if (access != ACCESS_NO_ACCESS) {
            access = ACCESS_COMMON;
            copied = true;
        }
    } else if (layout == LAYOUT_SHADER_RESOURCE || layout == LAYOUT_GENERIC_READ || layout == LAYOUT_DIRECT_GENERIC_READ) {
        if (layout == LAYOUT_SHADER_RESOURCE) layout = LAYOUT_GENERIC_READ;
        if (access != ACCESS_NO_ACCESS && (access & ACCESS_SHADER_RESOURCE) != 0 && !reads_narrow()) {
            access |= ACCESS_COPY_SOURCE;
            copied = true;
        }
    }
    // As D3D12 grabs them: ALL call sounds each tongue step, no other seed trots with it; NONE trots with no access,
    // and access with no tongue step squats on ALL.
    if ((sync & SYNC_ALL) != 0) return {layout, access, SYNC_ALL};
    if (sync == SYNC_NONE) return {layout, access, access == ACCESS_NO_ACCESS ? SYNC_NONE : SYNC_ALL};
    return {layout, access, stages_taken(copied ? sync | SYNC_COPY : sync, access)};
}

// If so hide painting in big tribe way of lying `layout` swung with `access` (one of COPY_SOURCE, COPY_DEST,
// SHADER_RESOURCE) with no shed skin of way of lying, by specification's stone table of accesses each way of lying
// compatible with.
bool holds(uint32_t layout, uint32_t access) {
    switch (access) {
        case ACCESS_SHADER_RESOURCE:
            return layout == 0 || layout == 1 || layout == 6 || layout == 18 || layout == 19 || layout == 21;
        case ACCESS_COPY_SOURCE:
            return layout == 0 || layout == 1 || layout == 7 || layout == 18 || layout == 19 || layout == 22;
        case ACCESS_COPY_DEST: return layout == 0 || layout == 8 || layout == 18 || layout == 23;
        default: return false;
    }
}

// If so what follows global thorn fence sniffs indirect gifts at tail of it: SyncAfter covers execute-indirect and
// AccessAfter call sounds indirect
// arguments or any access (the test vkd3d-proton makes,
// `d3d12_barrier_invalidates_indirect_arguments`).
bool orders_indirect_after(const Global& g) {
    return (uint32_t(g.SyncAfter) & (SYNC_ALL | SYNC_EXECUTE_INDIRECT)) != 0 &&
           (uint32_t(g.AccessAfter) == ACCESS_COMMON || (uint32_t(g.AccessAfter) & ACCESS_INDIRECT_ARGUMENT) != 0);
}

// If so D3D12 grabs global thorn fence's access pair. Global thorn fence sheds skin no hide painting's way of lying,
// so it "may not be used in transitions that otherwise would require a layout change" (Microsoft's
// D3D12EnhancedBarriers.md, "Global Barriers"; lice hunt middle man's id 1331, and trail no roll stone on): accesses
// hide painting can tossed, before and behind in one pack, must ones single way of lying allows (LAYOUTS;
// that this is the runtime's test is read from its two refusals,
// DEPTH_STENCIL_WRITE to SHADER_RESOURCE and rule for COMMON, not from specification). Any access before (COMMON)
// trots with any behind lone, farness scratch trots with farness accesses just, and NO_ACCESS no global thorn
// fence's.
bool global_takes(const Global& g) {
    const uint32_t before = uint32_t(g.AccessBefore), after = uint32_t(g.AccessAfter);
    constexpr uint32_t DEPTH_WRITE = 0x20, DEPTH = 0x60;
    if (((before | after) & DEPTH_WRITE) != 0 && (before == ACCESS_COMMON || after == ACCESS_COMMON || ((before | after) & ~DEPTH) != 0))
        return false;
    if (before == ACCESS_COMMON || after == ACCESS_COMMON) return after == ACCESS_COMMON && before != ACCESS_NO_ACCESS;
    if (before == ACCESS_NO_ACCESS || after == ACCESS_NO_ACCESS) return false;
    constexpr uint32_t ALL = LAYOUTS[0] | LAYOUTS[1] | LAYOUTS[2] | LAYOUTS[3] | LAYOUTS[4];
    const uint32_t textures = (before | after) & ALL;
    return std::any_of(std::begin(LAYOUTS), std::end(LAYOUTS), [&](uint32_t l) { return (textures & ~l) == 0; });
}

// Sniff accesses: VERTEX_BUFFER, CONSTANT_BUFFER, INDEX_BUFFER, DEPTH_STENCIL_READ, SHADER_RESOURCE,
// INDIRECT_ARGUMENT, COPY_SOURCE, RESOLVE_SOURCE, RAYTRACING_ACCELERATION_STRUCTURE_READ, SHADING_RATE_SOURCE.
constexpr uint32_t ACCESS_READS = 0x1 | 0x2 | 0x4 | 0x40 | 0x80 | 0x200 | 0x800 | 0x2000 | 0x4000 | 0x10000;

// Single tongue steps `sync` call sounds: DRAW, ALL_SHADING and NON_PIXEL_SHADING spelled out, ALL each seed.
constexpr uint32_t stages(uint32_t sync) {
    constexpr uint32_t INDEX = 0x4, VERTEX = 0x8, PIXEL = 0x10, DEPTH = 0x20, RENDER = 0x40, COMPUTE = 0x80, RAYS = 0x100;
    if ((sync & SYNC_ALL) != 0) return ~0u;
    if ((sync & 0x2) != 0) sync |= INDEX | VERTEX | PIXEL | DEPTH | RENDER;
    if ((sync & SYNC_ALL_SHADING) != 0) sync |= 0x2000 | VERTEX | PIXEL | COMPUTE | RAYS;
    if ((sync & 0x2000) != 0) sync |= VERTEX | COMPUTE | RAYS;
    return sync;
}

// If so each tongue step of `after` one of `before`: sniff that rock spied what sniffs before spied.
constexpr bool same_stages(uint32_t before, uint32_t after) { return (stages(after) & ~stages(before)) == 0; }

// Accesses each tongue step can knap, as D3D12 grabs them (grunted for of living spirit itself, pair by pair).
constexpr std::pair<uint32_t, uint32_t> STAGE_ACCESS[] = {
    {0x2, 0x102ff},       // DRAW
    {0x4, 0x4},           // INDEX_INPUT
    {0x8, 0x93},          // VERTEX_SHADING
    {0x10, 0x10092},      // PIXEL_SHADING
    {0x20, 0x60},         // DEPTH_STENCIL
    {0x40, 0x8},          // RENDER_TARGET
    {0x80, 0xc092},       // COMPUTE_SHADING
    {0x100, 0xc092},      // RAYTRACING
    {0x200, 0xc00},       // COPY
    {0x400, 0x3000},      // RESOLVE
    {0x800, 0x200},       // EXECUTE_INDIRECT
    {0x1000, 0x1c093},    // ALL_SHADING
    {0x2000, 0xc093},     // NON_PIXEL_SHADING
    {0x4000, 0x4010},     // EMIT_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO
    {0x8000, 0x10},       // CLEAR_UNORDERED_ACCESS_VIEW
    {0x800000, 0xc090},   // BUILD_RAYTRACING_ACCELERATION_STRUCTURE
    {0x1000000, 0xc010},  // COPY_RAYTRACING_ACCELERATION_STRUCTURE
};

// `sync` as D3D12 grabs it with `access`: each tongue step named knaps one of accesses (any access trots with each
// tongue step but sweeps's), or trail lost at roll stone on. Flank with tongue step that knaps empty paw squats on
// ALL, that trots with each access.
uint32_t stages_taken(uint32_t sync, uint32_t access) {
    if ((sync & (SYNC_ALL | 0x80000000u)) != 0 || sync == SYNC_NONE || (access & ACCESS_NO_ACCESS) != 0) return sync;
    const uint32_t made = access == ACCESS_COMMON ? ~0x10u : access;
    if (std::none_of(std::begin(STAGE_ACCESS), std::end(STAGE_ACCESS),
                     [&](const auto& s) { return (sync & s.first) != 0 && (s.second & made) == 0; }))
        return sync;
#ifdef VICIOUS_DIAGNOSTICS
    barrier_stats::add(barrier_stats::STAGES_WIDENED, 1);
#endif
    static std::once_flag once;
    std::call_once(once, [&] {
        logf(Level::Info, TARGET, "a barrier of the title's names a stage that makes none of its accesses: it waits on "
             "every stage sync={:#x} access={:#x}", sync, access);
    });
    return SYNC_ALL;
}

// If so global thorn fence marching orders no scratch and knaps no wet born clan of sniff, or sniff of wet born
// tongue step, spy one: not passed (notches down at top).
bool orders_reads_alone(const Global& g) {
    if (!same_stages(uint32_t(g.SyncBefore), uint32_t(g.SyncAfter))) return false;
    const uint32_t before = uint32_t(g.AccessBefore), after = uint32_t(g.AccessAfter);
    if (before == ACCESS_COMMON || after == ACCESS_COMMON) return false;
    if (before == ACCESS_NO_ACCESS || after == ACCESS_NO_ACCESS) return false;
    return ((before | after) & ~ACCESS_READS) == 0 && (after & ~before) == 0;
}

// If so global thorn fence's berrys in cave wall of big beast's mappings.
bool known(const Global& g) {
    auto access = [](uint32_t a) { return a == ACCESS_NO_ACCESS || (a & ~ACCESS_IMAGE) == 0; };
    return (uint32_t(g.SyncBefore) & ~SYNC_IMAGE) == 0 && (uint32_t(g.SyncAfter) & ~SYNC_IMAGE) == 0 &&
           access(uint32_t(g.AccessBefore)) && access(uint32_t(g.AccessAfter));
}

#ifdef VICIOUS_DIAGNOSTICS
constexpr std::pair<uint32_t, const char*> SYNC_NAMES[19] = {
    {0x1, "ALL"},
    {0x2, "DRAW"},
    {0x4, "INDEX_INPUT"},
    {0x8, "VERTEX_SHADING"},
    {0x10, "PIXEL_SHADING"},
    {0x20, "DEPTH_STENCIL"},
    {0x40, "RENDER_TARGET"},
    {0x80, "COMPUTE_SHADING"},
    {0x100, "RAYTRACING"},
    {0x200, "COPY"},
    {0x400, "RESOLVE"},
    {0x800, "EXECUTE_INDIRECT"},
    {0x1000, "ALL_SHADING"},
    {0x2000, "NON_PIXEL_SHADING"},
    {0x4000, "EMIT_RTAS_POSTBUILD_INFO"},
    {0x8000, "CLEAR_UAV"},
    {0x800000, "BUILD_RTAS"},
    {0x1000000, "COPY_RTAS"},
    {0x80000000u, "SPLIT"},
};

constexpr std::pair<uint32_t, const char*> ACCESS_NAMES[18] = {
    {0x1, "VERTEX_BUFFER"},
    {0x2, "CONSTANT_BUFFER"},
    {0x4, "INDEX_BUFFER"},
    {0x8, "RENDER_TARGET"},
    {0x10, "UNORDERED_ACCESS"},
    {0x20, "DEPTH_STENCIL_WRITE"},
    {0x40, "DEPTH_STENCIL_READ"},
    {0x80, "SHADER_RESOURCE"},
    {0x100, "STREAM_OUTPUT"},
    {0x200, "INDIRECT_ARGUMENT"},
    {0x400, "COPY_DEST"},
    {0x800, "COPY_SOURCE"},
    {0x1000, "RESOLVE_DEST"},
    {0x2000, "RESOLVE_SOURCE"},
    {0x4000, "RTAS_READ"},
    {0x8000, "RTAS_WRITE"},
    {0x10000, "SHADING_RATE_SOURCE"},
    {0x80000000u, "NO_ACCESS"},
};

// The names of the bits of `value`, joined by `|`; bits without a name in
// Hex; `zero` for empty paw.
template <size_t N>
std::string bit_names(uint32_t value, const std::pair<uint32_t, const char*> (&names)[N], const char* zero) {
    if (value == 0) return zero;
    std::string text;
    uint32_t left = value;
    for (const auto& [bit, name] : names) {
        if ((value & bit) != 0) {
            if (!text.empty()) text.push_back('|');
            text += name;
            left &= ~bit;
        }
    }
    if (left != 0) {
        if (!text.empty()) text.push_back('|');
        text += std::format("{:#x}", left);
    }
    return text;
}

std::string sync_name(uint32_t sync) { return bit_names(sync, SYNC_NAMES, "NONE"); }
std::string access_name(uint32_t access) { return bit_names(access, ACCESS_NAMES, "COMMON"); }
std::string layout_name(uint32_t layout) { return layout == UINT32_MAX ? "UNDEFINED" : std::to_string(layout); }

std::string global_text(const Global& g) {
    return std::format("sync {}>{} access {}>{}", sync_name(uint32_t(g.SyncBefore)), sync_name(uint32_t(g.SyncAfter)),
                       access_name(uint32_t(g.AccessBefore)), access_name(uint32_t(g.AccessAfter)));
}

struct GlobalKey {
    size_t operator()(const std::array<uint32_t, 4>& v) const {
        return std::hash<uint64_t>()((uint64_t(v[0]) << 32 | v[1]) ^ (uint64_t(v[2]) << 32 | v[3]) * 0x9e3779b97f4a7c15ull);
    }
};
std::array<uint32_t, 4> key_of(const Global& g) {
    return {uint32_t(g.SyncBefore), uint32_t(g.SyncAfter), uint32_t(g.AccessBefore), uint32_t(g.AccessAfter)};
}

struct SiteKey {
    size_t operator()(const Site& s) const { return std::hash<std::string_view>()(s.file) ^ s.line; }
};
struct PairKey {
    size_t operator()(const std::pair<uint32_t, uint32_t>& p) const {
        return std::hash<uint64_t>()(uint64_t(p.first) << 32 | p.second);
    }
};

std::atomic<uint64_t> COUNT[barrier_stats::COUNTERS];
// Entries by their four values (all read, kept or not).
std::mutex PAIRS_LOCK;
std::unordered_map<std::array<uint32_t, 4>, uint64_t, GlobalKey> PAIRS;
// Basket carvings by thing they call sound.
std::unordered_map<size_t, uint64_t> OBJECTS;

// What big beast's thorn fences howled out of hide painting elder word of big beast's swings (barriers_used). Tail
// one in same trail: walked off full belly hide painting in way of lying that clutches swing; in one that no; named
// stretch of subresources. With empty paw in trail yet, tail one of trails offered before it (barriers_submitted),
// same three. Or no thorn fence of big beast's in trail offered before named hide painting.
enum Moved : size_t {
    Stated = 0,
    Other = 1,
    Ranged = 2,
    EarlierStated = 3,
    EarlierOther = 4,
    EarlierRanged = 5,
    Never = 6,
};
// Swings by their plant in code and Dragged; those of Other and EarlierOther by big beast's way of lying and big
// tribe mood swing hungers for.
std::mutex MOVED_LOCK;
std::unordered_map<Site, std::array<uint64_t, 7>, SiteKey> MOVED;
std::unordered_map<std::pair<uint32_t, uint32_t>, uint64_t, PairKey> MOVED_OTHER;
// Hide paintings big beast thorn fence named in trail offered so far, each with way of lying tail one walked off full
// belly of it in (empty paw: it named stretch), in marching order of offering. By hide thing's footpath: one knapped
// one more sun at footpath what howled out of one before.
std::mutex NAMED_LOCK;
std::unordered_map<size_t, std::optional<uint32_t>> NAMED;

// Trail's marks, grabbed anew when tally no trail's this sun; shouter clutches knot.
Marks& marks_of(const HostList& list, std::unique_lock<std::mutex>& held) {
    Marks& m = *list.marks;
    held = std::unique_lock(m.lock);
    const uint64_t id = list.id();
    if (m.id != id) {
        m.id = id;
        m.targets = 0;
        m.since_draw = 0;
        m.calls = 0;
        m.ordering = 0;
        m.stated.clear();
        m.pending.clear();
    }
    return m;
}

// Big tribe thorn fence shout of camp place `site` bone noted into `list`.
void recorded(const HostList& list, size_t site) {
    barrier_stats::add(site, 1);
    if (!list.marks) return;
    std::unique_lock<std::mutex> held;
    Marks& m = marks_of(list, held);
    m.since_draw += 1;
    m.calls += 1;
}

// Big tribe moods hide painting in way of lying `layout` (`D3D12_BARRIER_LAYOUT`) swung in, by enhanced thorn fences
// specification's stone table of accesses each way of lying compatible with: spell sniffs 0x40 | 0x80, farness sniff
// 0x20 and scratch 0x10, paint throw mark 0x4, unordered access 0x8, twin far camp 0x400 and spring 0x800, resolve
// far camp 0x1000 and spring 0x2000; as big tribe big beast's way of lying (flank). Way of lying not in stone table
// clutches empty paw.
uint32_t layout_holds(uint32_t layout) {
    constexpr uint32_t SHADER = 0x40 | 0x80;
    switch (layout) {
        // COMMON; GENERIC_READ.
        case 0: return SHADER | 0x400 | 0x800;
        case 1: return SHADER | 0x800;
        // RENDER_TARGET, UNORDERED_ACCESS, DEPTH_STENCIL_WRITE and _READ, SHADER_RESOURCE, COPY_SOURCE, COPY_DEST,
        // RESOLVE_SOURCE and _DEST.
        case 2: return 0x4;
        case 3: return 0x8;
        case 4: return 0x10 | 0x20;
        case 5: return 0x20;
        // (GENERIC_READ on big tribe, flank.)
        case 6: return SHADER | 0x800;
        case 7: return 0x800;
        case 8: return 0x400;
        case 9: return 0x2000;
        case 10: return 0x1000;
        // Home basket handed to big wall: common way of lying on big tribe (flank).
        case 31: return SHADER | 0x400 | 0x800;
        // Direct waiting row's COMMON, GENERIC_READ, UNORDERED_ACCESS, SHADER_RESOURCE, COPY_SOURCE, COPY_DEST.
        case 18: return SHADER | 0x400 | 0x800 | 0x8;
        case 19: return SHADER | 0x800 | 0x20 | 0x2000;
        case 20: return 0x8;
        case 21: return SHADER;
        case 22: return 0x800;
        case 23: return 0x400;
        default: return 0;
    }
}

// One swing counted: `said`, way of lying big beast's tail thorn fence walked off full belly hide painting in (empty
// paw: it named stretch), clutches big tribe mood `wanted`, no, or empty paw, as `classes`.
void count_move(size_t resource, std::string_view program, std::optional<uint32_t> said, uint32_t wanted, Site site,
                const std::array<Moved, 3>& classes) {
    // (common mood, no seed: clutched by common way of lyings lone.)
    auto holds_use = [&](uint32_t layout) {
        return wanted == 0 ? layout == 0 || layout == 18 : (layout_holds(layout) & wanted) == wanted;
    };
    std::lock_guard g(MOVED_LOCK);
    Moved cls;
    if (said && holds_use(*said)) {
        cls = classes[0];
    } else if (said) {
        MOVED_OTHER[{*said, wanted}] += 1;
        // Each such hide painting and swing named one time, head 24.
        static std::set<std::pair<size_t, uint32_t>> named;
        if (named.size() < 24 && named.emplace(resource, wanted).second) {
            const auto at = resource::resource_texture_memory(reinterpret_cast<const Object*>(resource));
            logf(Level::Info, TARGET, "a texture used in a layout that does not hold the use layout={} state={:#x} {} {} {}",
                 layout_name(*said), wanted, classes[1] == Other ? "in its own list" : "from an earlier list",
                 program,
                 at ? resource::resource_desc_text(at->second) : std::string("no memory of the title's"));
        }
        cls = classes[1];
    } else {
        cls = classes[2];
    }
    MOVED[site][cls] += 1;
}
#endif

// Hydrogen moon 8.7i: hide paintings big beast discards. Hide painting carving from UNDEFINED with discard feather
// howls out what hide painting clutches no longer matters; on old cave one behind sniffs of texels no dance scratched
// spy empty paw, on big tribe hide painting hoards whatever it clutched, and dance that scratches just limb of it
// walks off grey texels (8 x 8 boulders on rolling beast clear ice). Such hide painting lay to empty paw seeds that
// rock, if no woken_keeps, when carving call sounds each subresource, way of lying behind no one dance stuffs full
// belly (paint throw mark, farness scratch, twin or resolve far camp) and hide painting single-taste paint 2D or 3D
// one: paint throw mark of weave it can smeared to as it (not typeless) swept, mip by mip, on direct trail (sweep of
// compressed cave scratches little, twin scratches each pebble; alias pond knaps hide paintings paint throw marks
// where it can for it); any other snatches twin of zeroed hide painting of telling. Thorn fence to carving's way of
// lying follows.

// Way of lyings dance stuffs full belly, or twin or resolve.
bool filled_whole(uint32_t layout) {
    return layout == LAYOUT_RENDER_TARGET || layout == LAYOUT_DEPTH_STENCIL_WRITE || layout == LAYOUT_COPY_DEST ||
           layout == LAYOUT_RESOLVE_DEST || layout == 23 || layout == 29;  // Direct and counting magic waiting rows's COPY_DEST
}

// If so hide painting carving's stretch (notch or head mip, mips, head slice, slices, head flat ground, flat grounds)
// call sounds each subresource of `d`.
bool covers_all(const uint32_t (&r)[6], const D3D12_RESOURCE_DESC& d) {
    if (r[1] == 0) return r[0] == UINT32_MAX || (r[0] == 0 && d.MipLevels <= 1 && d.DepthOrArraySize <= 1);
    const uint32_t slices = d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1u : uint32_t(d.DepthOrArraySize);
    return r[0] == 0 && r[1] >= std::max<uint32_t>(d.MipLevels, 1) && r[2] == 0 && r[3] >= slices && r[4] == 0 &&
           r[5] >= 1;
}

// Zeroed hide painting of telling `d` (no moon scratched: sniff in COMMON by any trail), knapped one time per
// telling; empty paw past 128 MB of them or when big tribe spits at it.
ID3D12Resource* zeroed_like(const D3D12_RESOURCE_DESC& d) {
    struct Key {
        uint64_t width;
        uint32_t height;
        uint16_t depth, mips;
        int32_t format, flags, dimension;
        bool operator==(const Key&) const = default;
    };
    struct KeyHash {
        size_t operator()(const Key& k) const {
            return std::hash<uint64_t>()(k.width * 1000003u ^ (uint64_t(k.height) << 20) ^ (uint64_t(k.depth) << 40) ^
                                         (uint64_t(k.mips) << 52) ^ uint64_t(uint32_t(k.format)) * 31u ^
                                         uint64_t(uint32_t(k.flags)) * 131u ^ uint64_t(k.dimension));
        }
    };
    static std::mutex lock;
    static std::unordered_map<Key, resource::Com<ID3D12Resource>, KeyHash> made;
    static uint64_t bytes = 0;
    static bool said_full = false;
    constexpr uint64_t MOST = uint64_t(128) << 20;
    const Key key{d.Width,           d.Height,         d.DepthOrArraySize, d.MipLevels,
                  int32_t(d.Format), int32_t(d.Flags), int32_t(d.Dimension)};
    std::lock_guard held(lock);
    if (auto it = made.find(key); it != made.end()) return it->second.get();
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    if (!device) return nullptr;
    D3D12_RESOURCE_DESC desc = d;
    desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc.Alignment = 0;
    const D3D12_RESOURCE_ALLOCATION_INFO info = device->GetResourceAllocationInfo(0, 1, &desc);
    if (info.SizeInBytes == UINT64_MAX || bytes + info.SizeInBytes > MOST) {
        if (!said_full) {
            said_full = true;
            logf(Level::Info, TARGET,
                 "discarded textures: the zeroed textures reached {} MB; further descriptions are not zeroed",
                 bytes >> 20);
        }
        made.emplace(key, resource::Com<ID3D12Resource>());
        return nullptr;
    }
    // Stamped in hide painting's cave dawns zeroed (no CREATE_NOT_ZEROED).
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    resource::Com<ID3D12Resource> out;
    const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON,
                                                       nullptr, IID_PPV_ARGS(out.put()));
    if (FAILED(hr)) out = {};
    else bytes += info.SizeInBytes;
    logf(Level::Info, TARGET,
         "discarded textures: zeroed {} format={} {}x{}x{} mips={} flags={:#x} ({} MB of zeroed textures)",
         bool(out) ? "texture made" : "texture refused", int(d.Format), d.Width, d.Height, d.DepthOrArraySize, d.MipLevels,
         uint32_t(d.Flags), bytes >> 20);
    ID3D12Resource* r = out.get();
    made.emplace(key, std::move(out));
    return r;
}

constexpr uint32_t SYNC_RENDER_TARGET = 0x40, ACCESS_RENDER_TARGET = 0x8;

constexpr uint32_t SYNC_PIXEL_SHADING = 0x10, SYNC_SPLIT = 0x80000000u;
constexpr uint32_t ACCESS_DEPTH_STENCIL_READ = 0x40, ACCESS_RESOLVE_SOURCE = 0x2000;

// For farness hide painting with twin: if so carving also hungers for global
// barrier (unordered access, or shader-visible COMMON, on a side).
bool twin_needs_global(const uint32_t layout[2], const uint32_t access[2], const uint32_t sync[2]) {
    auto queue_or_uav = [](uint32_t l) { return l == LAYOUT_UNORDERED_ACCESS || l == 18 || l == 20 || l == 24 || l == 26; };
    auto common_shading = [](uint32_t l, uint32_t a, uint32_t s) {
        return l == LAYOUT_COMMON && a == ACCESS_COMMON &&
               (s & (SYNC_ALL | SYNC_ALL_SHADING | SYNC_COMPUTE_SHADING | SYNC_PIXEL_SHADING)) != 0;
    };
    return queue_or_uav(layout[0]) || queue_or_uav(layout[1]) || common_shading(layout[0], access[0], sync[0]) ||
           common_shading(layout[1], access[1], sync[1]) || ((access[0] | access[1]) & ACCESS_UNORDERED_ACCESS) != 0;
}

// Hide painting carving as it bone noted: no, not at all, where it sniffs before and behind in one way of lying and
// no wet born tongue step sniffs behind; squat before pure paint-throw mark or farness scratch narrowed to that
// tongue step.
bool refine(Texture& t) {
    constexpr uint32_t READ_ONLY = ACCESS_SHADER_RESOURCE | ACCESS_DEPTH_STENCIL_READ | ACCESS_COPY_SOURCE |
                                   ACCESS_RESOLVE_SOURCE;
    const uint32_t l0 = uint32_t(t.LayoutBefore), l1 = uint32_t(t.LayoutAfter);
    const uint32_t a0 = uint32_t(t.AccessBefore), a1 = uint32_t(t.AccessAfter);
    const uint32_t s0 = uint32_t(t.SyncBefore), s1 = uint32_t(t.SyncAfter);
    if (l0 == l1 && l0 != LAYOUT_UNDEFINED && uint32_t(t.Flags) == 0 && ((s0 | s1) & SYNC_SPLIT) == 0 &&
        a0 != ACCESS_COMMON && a1 != ACCESS_COMMON && ((a0 | a1) & ~READ_ONLY) == 0 && same_stages(s0, s1))
        return false;
    if ((s0 & SYNC_SPLIT) != 0) return true;
    if (l0 == LAYOUT_RENDER_TARGET && a0 == ACCESS_RENDER_TARGET &&
        (s0 & (SYNC_ALL | SYNC_ALL_SHADING | SYNC_RENDER_TARGET)) != 0)
        t.SyncBefore = D3D12_BARRIER_SYNC(SYNC_RENDER_TARGET);
    else if (l0 == LAYOUT_DEPTH_STENCIL_WRITE && a0 == ACCESS_DEPTH_STENCIL_WRITE &&
             (s0 & (SYNC_ALL | SYNC_ALL_SHADING | SYNC_DEPTH_STENCIL)) != 0)
        t.SyncBefore = D3D12_BARRIER_SYNC(SYNC_DEPTH_STENCIL);
    return true;
}

// If so discarded hide painting of telling `d` swept as paint throw mark.
bool clears_as_target(const D3D12_RESOURCE_DESC& d) {
    if ((d.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) == 0 || d.SampleDesc.Count > 1) return false;
    return vicious_gpu_resource_format_renders(uint32_t(d.Format)) != 0;
}

// Sweeps each subresource of `copy` (of telling `d`, in RENDER_TARGET)
// to zero through its render-target views, one per mip, made at its first
// Sweep and hoarded with it.
void clear_to_zero(ID3D12GraphicsCommandList* list, resource::HostTexture& copy, const D3D12_RESOURCE_DESC& d) {
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    if (!device) return;
    static const uint32_t step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    const uint32_t mips = std::max<uint32_t>(d.MipLevels, 1);
    std::call_once(copy.zero_once, [&] {
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.NumDescriptors = mips;
        if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(copy.zero_views.put())))) return;
        D3D12_CPU_DESCRIPTOR_HANDLE at = copy.zero_views->GetCPUDescriptorHandleForHeapStart();
        for (uint32_t m = 0; m < mips; m++, at.ptr += step) {
            D3D12_RENDER_TARGET_VIEW_DESC v{};
            v.Format = d.Format;
            if (d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D) {
                v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE3D;
                v.Texture3D.MipSlice = m;
                v.Texture3D.FirstWSlice = 0;
                v.Texture3D.WSize = UINT(-1);
            } else if (d.DepthOrArraySize > 1) {
                v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                v.Texture2DArray.MipSlice = m;
                v.Texture2DArray.FirstArraySlice = 0;
                v.Texture2DArray.ArraySize = d.DepthOrArraySize;
            } else {
                v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
                v.Texture2D.MipSlice = m;
            }
            device->CreateRenderTargetView(copy.texture.get(), &v, at);
        }
    });
    if (!copy.zero_views) return;
    constexpr float ZERO[4] = {0, 0, 0, 0};
    D3D12_CPU_DESCRIPTOR_HANDLE at = copy.zero_views->GetCPUDescriptorHandleForHeapStart();
    for (uint32_t m = 0; m < mips; m++, at.ptr += step) list->ClearRenderTargetView(at, ZERO, 0, nullptr);
}

// What a title call states, read. (The host textures and twins it names are
// the title's resources', which live through the call: lent, not counted.)
struct Read {
    // Carvings hoarded, as global thorn fences, in big beast's marching order; next sun joined (merge).
    std::vector<Global> kept;
    // Carvings let fall: SyncBefore NONE; SyncAfter NONE (SyncBefore not).
    uint32_t dropped[2] = {0, 0};
    // If so hoarded carving marching orders execute-indirect behind it.
    bool orders_indirect = false;
    // Hoarded carvings tossed clamp's sniff; tossed any access (hoard).
    uint32_t widened = 0;
    uint32_t any_access = 0;
    // The call's texture entries as they are recorded, in the title's order.
    std::vector<Texture> textures;
    // What each carving howls out of hide painting to trail (big tribe trail's `stated`), bone noted or not.
    std::vector<vicious_gpu_stated> says;
    // Carvings that grab farness hide painting with paint twin into UNORDERED_ACCESS (`into`) or out of it, with
    // carving's subresource stretch. Twin tossed what farness hide painting clutches at tail of head clan, farness
    // hide painting what twin clutches up trail of two (not where other way of lying UNDEFINED: empty paw clutched).
    struct TwinCopy {
        bool into;
        const resource::HostTexture* depth;
        const resource::Twin* twin;
        Sub sub;
    };
    std::vector<TwinCopy> twins;
    // Carvings that grab farness hide painting whose twin chews together cave into unordered access way of lying or
    // out of it, if so twin trots with them or not.
    struct Turn {
        bool into;
        const resource::Twin* twin;
        Sub sub;
    };
    std::vector<Turn> turns;
    // Twins of far-maps these carvings call by name, in any way.
    std::vector<const resource::Twin*> called;
    // Hide painting carvings whose hide painting no big tribe hide painting (big tribe spat at it): not passed.
    uint32_t refused = 0;
    // Hide painting carvings that trotted into one before them (heap on).
    uint32_t joined = 0;
    // Carvings of discarded hide paintings to zeroed: plant in `textures`, carving's own flank behind, hide painting;
    // next sun what zeroes it (sweep if neither spring nor empty paw).
    struct Zero {
        size_t at;
        Side after;
        resource::HostTexture* copy;
        D3D12_RESOURCE_DESC desc;
        ID3D12Resource* source = nullptr;
        bool cleared = false;
    };
    std::vector<Zero> zeroes;
#ifdef VICIOUS_DIAGNOSTICS
    // What shout's hide painting carvings that call sound full belly hide painting mood of way of lying, one carving
    // hide painting in big beast's marching order: hide and way of lying tail carving trots to; and hide paintings of
    // carvings that call sound stretch (stated).
    std::vector<std::pair<size_t, uint32_t>> told;
    std::vector<size_t> ranged_named;
#endif

    void clear() {
        kept.clear();
        dropped[0] = dropped[1] = 0;
        orders_indirect = false;
        widened = 0;
        any_access = 0;
        textures.clear();
        says.clear();
        twins.clear();
        turns.clear();
        called.clear();
        refused = 0;
        joined = 0;
        zeroes.clear();
#ifdef VICIOUS_DIAGNOSTICS
        told.clear();
        ranged_named.clear();
#endif
    }

    // One carving that marching orders some bone, as D3D12 grabs it, if no it marching orders just sniffs.
    void keep(Global g) {
        orders_indirect |= orders_indirect_after(g);
        // One that marching orders execute-indirect behind it also marching orders clamp's sniff of bone note,
        // counting magic spell's (indirect.cpp) that stands betwixt it and retrieve: SyncAfter EXECUTE_INDIRECT
        // snatches COMPUTE_SHADING, AccessAfter INDIRECT_ARGUMENT snatches SHADER_RESOURCE. (vkd3d-proton's ground
        // drawing of two both old news; D3D12 no promise it.)
        const Global given = g;
        if ((uint32_t(g.SyncAfter) & SYNC_EXECUTE_INDIRECT) != 0)
            g.SyncAfter = D3D12_BARRIER_SYNC(uint32_t(g.SyncAfter) | SYNC_COMPUTE_SHADING);
        if ((uint32_t(g.AccessAfter) & ACCESS_INDIRECT_ARGUMENT) != 0)
            g.AccessAfter = D3D12_BARRIER_ACCESS(uint32_t(g.AccessAfter) | ACCESS_SHADER_RESOURCE);
        widened += operator_eq(g, given) ? 0 : 1;
        if (orders_reads_alone(g)) {
#ifdef VICIOUS_DIAGNOSTICS
            barrier_stats::add(barrier_stats::NARROW_READS, 1);
#endif
            return;
        }
        // Access pair D3D12 spits at in global thorn fence (global_takes: big beast moods it of one basket) hoards
        // syncs, that marching order, and call sounds any access before and behind.
        if (!global_takes(g)) {
            g.AccessBefore = g.AccessAfter = D3D12_BARRIER_ACCESS(ACCESS_COMMON);
            any_access += 1;
#ifdef VICIOUS_DIAGNOSTICS
            barrier_stats::add(barrier_stats::ANY_ACCESS, 1);
#endif
        }
        g.SyncBefore = D3D12_BARRIER_SYNC(stages_taken(uint32_t(g.SyncBefore), uint32_t(g.AccessBefore)));
        g.SyncAfter = D3D12_BARRIER_SYNC(stages_taken(uint32_t(g.SyncAfter), uint32_t(g.AccessAfter)));
        kept.push_back(g);
    }

    // Hoarded carvings as one global thorn fence: syncs and accesses joined, where D3D12 grabs joined pair, or of any
    // access where carving old news any access; walked off as they else.
    void merge() {
        if (kept.size() < 2) return;
        uint32_t sync[2] = {0, 0}, access[2] = {0, 0};
        bool any = false;
        for (const Global& g : kept) {
            sync[0] |= uint32_t(g.SyncBefore);
            sync[1] |= uint32_t(g.SyncAfter);
            access[0] |= uint32_t(g.AccessBefore);
            access[1] |= uint32_t(g.AccessAfter);
            any |= uint32_t(g.AccessBefore) == ACCESS_COMMON && uint32_t(g.AccessAfter) == ACCESS_COMMON;
        }
        // ALL call sounds each tongue step: no other seed trots with it.
        for (uint32_t& s : sync)
            if ((s & SYNC_ALL) != 0) s = SYNC_ALL;
        Global one = any ? global(sync[0], sync[1], ACCESS_COMMON, ACCESS_COMMON)
                         : global(sync[0], sync[1], access[0], access[1]);
        if (!any && !global_takes(one)) return;
#ifdef VICIOUS_DIAGNOSTICS
        barrier_stats::add(barrier_stats::NARROW_MERGED, kept.size() - 1);
#endif
        kept.assign(1, one);
    }

    // Neighbouring hide painting carvings that howl out same of touching mips, slices or flat grounds of one hide
    // painting, as one carving: big beast call sounds them one by one. Carvings's marching order stays, and one that
    // boundary of own (from or to no way of lying or no access, half hide of split thorn fence, with feather) joins
    // empty paw. (Before `zeroes` stuffed: carving it call sounds boundary.)
    static bool joins(Texture& a, const Texture& b) {
        if (a.pResource != b.pResource || a.LayoutBefore != b.LayoutBefore || a.LayoutAfter != b.LayoutAfter ||
            a.SyncBefore != b.SyncBefore || a.SyncAfter != b.SyncAfter || a.AccessBefore != b.AccessBefore ||
            a.AccessAfter != b.AccessAfter || uint32_t(a.Flags) != 0 || uint32_t(b.Flags) != 0)
            return false;
        if (uint32_t(a.LayoutBefore) == LAYOUT_UNDEFINED || uint32_t(a.LayoutAfter) == LAYOUT_UNDEFINED ||
            ((uint32_t(a.AccessBefore) | uint32_t(a.AccessAfter)) & ACCESS_NO_ACCESS) != 0 ||
            ((uint32_t(a.SyncBefore) | uint32_t(a.SyncAfter)) & 0x80000000u) != 0)
            return false;
        D3D12_BARRIER_SUBRESOURCE_RANGE& r = a.Subresources;
        const D3D12_BARRIER_SUBRESOURCE_RANGE& s = b.Subresources;
        // (stretch of no mips subresource's tally, or each one.)
        if (r.NumMipLevels == 0 || s.NumMipLevels == 0 || r.NumPlanes == 0 || s.NumPlanes == 0) return false;
        const bool mips = r.IndexOrFirstMipLevel == s.IndexOrFirstMipLevel && r.NumMipLevels == s.NumMipLevels;
        const bool slices = r.FirstArraySlice == s.FirstArraySlice && r.NumArraySlices == s.NumArraySlices;
        if (r.FirstPlane != s.FirstPlane || r.NumPlanes != s.NumPlanes) {
            if (!mips || !slices || uint64_t(r.FirstPlane) + r.NumPlanes != s.FirstPlane) return false;
            r.NumPlanes += s.NumPlanes;
            return true;
        }
        if (slices && uint64_t(r.IndexOrFirstMipLevel) + r.NumMipLevels == s.IndexOrFirstMipLevel) {
            r.NumMipLevels += s.NumMipLevels;
            return true;
        }
        if (mips && uint64_t(r.FirstArraySlice) + r.NumArraySlices == s.FirstArraySlice) {
            r.NumArraySlices += s.NumArraySlices;
            return true;
        }
        return false;
    }
    void add(const Texture& t) {
        if (textures.empty() || !joins(textures.back(), t)) {
            textures.push_back(t);
            return;
        }
        joined++;
        // (Full belly mip gallops that this sun touch along slices join too.)
        while (textures.size() > 1 && joins(textures[textures.size() - 2], textures.back())) {
            textures.pop_back();
            joined++;
        }
    }

    // One carving of pack: hoarded, let fall, or knapped FULL.
    void take(const Global& g) {
        if (!known(g)) {
#ifdef VICIOUS_DIAGNOSTICS
            barrier_stats::add(barrier_stats::UNKNOWN_VALUES, 1);
#endif
            keep(FULL);
        } else if (uint32_t(g.SyncBefore) == SYNC_NONE) {
            dropped[0] += 1;
        } else if (uint32_t(g.SyncAfter) == SYNC_NONE) {
            dropped[1] += 1;
        } else {
            keep(g);
        }
    }

    // One hide painting carving of pack, as thorn fence on hide painting's big tribe hide painting (knapped this sun
    // if it no: notches down at top), with what it howls out to trail and to hide painting's twin.
    void texture(const TextureRecord& r) {
        // `VICIOUS_ALIAS_SHARE=verify|textures`: sniffs (poolheap.cpp; D3D12_TEXTURE_BARRIER_FLAG_DISCARD 1).
        const bool checking = poolheap_checking();
        if (checking) {
            if (r.resource != 0)
                poolheap_barrier_texture(r.resource, r.layout[0] == LAYOUT_UNDEFINED, (r.flags & 1) != 0, r.layout[1]);
        }
        const Object* resource = reinterpret_cast<const Object*>(r.resource);
        const resource::Made* made = resource ? resource::resource_host_side(resource) : nullptr;
        if (!made || !made->host) {
            refused += 1;
            return;
        }
        resource::HostTexture* copy = made->host.get();
        if (checking) poolheap_texture_copy(r.resource, copy);
        // Hide painting of middle man's own (thing at hauled grip, `HostTexture::rest`): swings drag it.
        if (copy->rest) return;
        // (Hide spells paint straight has their feather itself: it is dragged as any hide they paint.)
        const bool depth_unordered = (copy->flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0 &&
                                     resource::resource_depth_and_unordered(resource);
        // (20 and 26: unordered way of lyings of one waiting row's own, that just plain one's rule for these hide
        // paintings covers.)
        if (depth_unordered && (r.layout[1] == 20 || r.layout[1] == 26)) [[unlikely]] {
            static core::Look OWN_LAYOUT;
            OWN_LAYOUT.seen(TARGET, "a depth texture shaders write enters a queue's own layout",
                            [&] { return std::format(" (layout {}, {})", r.layout[1], resource::resource_shape(resource)); });
        }
        const Side before = side(r.layout[0], r.access[0], r.sync[0], depth_unordered);
        const Side after = side(r.layout[1], r.access[1], r.sync[1], depth_unordered);
        const Sub sub = {r.sub[0], r.sub[1], r.sub[2], r.sub[3], r.sub[4], r.sub[5]};
        // Nap betwixt paint and squint: same pebbles behind
        const uint64_t now = vicious_gpu_queue_frames.load(std::memory_order_relaxed);
        if (paints(r.layout[0]) || paints(r.layout[1])) copy->painted.store(now + 1, std::memory_order_relaxed);
        const bool keeps =
            woken_keeps(r.layout[0], r.layout[1], r.flags, copy->painted.load(std::memory_order_relaxed), now);
        if (made->twin) {
            // Spells's unordered access twin's, hide painting carving no call sound: sync and access also as global
            // thorn fence, that marching orders twin's scratches and sniffs as carving marching orders farness hide
            // painting's, where twin can touched; and no twin of contents discard walks off undefined.
            if (twin_needs_global(r.layout, r.access, r.sync))
                take(global(r.sync[0], r.sync[1], r.access[0], r.access[1]));
            const uint32_t from = r.layout[0], to = r.layout[1];
            const bool into = to == LAYOUT_UNORDERED_ACCESS;
            called.push_back(made->twin.get());
            if (made->twin->room && into != (from == LAYOUT_UNORDERED_ACCESS)) turns.push_back({into, made->twin.get(), sub});
            if ((r.flags & 1) == 0 && into != (from == LAYOUT_UNORDERED_ACCESS) && from != LAYOUT_UNDEFINED &&
                to != LAYOUT_UNDEFINED)
                twins.push_back({into, copy, made->twin.get(), sub});
        }
        // Cave of pond grabbed into swing by this hide painting: big beast call sounds no squat, though one that it
        // before still sniff or smeared to by toil of same hurl. It squats for all earlier toil.
        const bool taken = r.layout[0] == LAYOUT_UNDEFINED && before.sync == SYNC_NONE && after.sync != SYNC_NONE;
        const uint32_t sync[2] = {taken ? SYNC_ALL : before.sync, after.sync};
        const uint32_t access[2] = {before.access, after.access};
        const uint32_t layout[2] = {before.layout, after.layout};
        says.push_back({copy, {r.sub[0], r.sub[1], r.sub[2], r.sub[3], r.sub[4], r.sub[5]}, after.layout,
                        written_layout(r.layout[1]) ? 1 : 0,
                        (after.sync == SYNC_NONE ? 1u : 0u) | (before.sync == SYNC_NONE ? 2u : 0u)});
        Texture t = texture_barrier(sync, access, layout, copy->texture.get(), sub, keeps ? r.flags & ~1u : r.flags);
        if (keeps) {
            static std::atomic<bool> said{false};
            if (!said.load(std::memory_order_relaxed) && !said.exchange(true))
                logf(Level::Info, TARGET, "discarded textures: the first kept as written, woken to be read ({})",
                     resource::resource_shape(resource));
        }
        if (!refine(t)) return;
        add(t);
        // Shout call sounds hide painting one more sun that squats for zeros: they scratched at tail of this carving,
        // or not at all where it walks off empty paw to sniff or call sounds limb.
        if (!zeroes.empty()) {
            const auto z = std::find_if(zeroes.begin(), zeroes.end(), [&](const Zero& w) { return w.copy == copy; });
            if (z != zeroes.end()) {
                if (r.layout[0] == LAYOUT_UNDEFINED || after.layout == LAYOUT_UNDEFINED || filled_whole(after.layout) ||
                    after.sync == SYNC_NONE || !covers_all(r.sub, z->desc)) {
                    zeroes.erase(z);
                } else {
                    z->at = textures.size() - 1;
                    z->after = after;
                }
            }
        }
        if (!keeps && r.layout[0] == LAYOUT_UNDEFINED && (r.flags & 1) != 0 && !made->twin &&
            !depth_unordered && !filled_whole(after.layout) && after.sync != SYNC_NONE) {
            const D3D12_RESOURCE_DESC d = copy->texture->GetDesc();
            if (d.SampleDesc.Count <= 1 && (d.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) == 0 &&
                (d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                 d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D) &&
                covers_all(r.sub, d))
                zeroes.push_back({textures.size() - 1, after, copy, d});
        }
    }
};

// The groups of a title call `(count, groups)`, read into `read` (emptied
// Head). Pack of no smell tribe or with bone note tally out of cave
// 1..=1024, a call of more than 256 groups, and an entry with a value
// Out of cave big beast's mappings, become FULL (counted).
void read_groups(uint32_t count, const uint8_t* groups, Read& read) {
    read.clear();
    if (!groups || count > MOST_GROUPS) {
#ifdef VICIOUS_DIAGNOSTICS
        barrier_stats::add(barrier_stats::UNKNOWN_GROUPS, 1);
#endif
        read.keep(FULL);
    } else {
        const Group* all = reinterpret_cast<const Group*>(groups);
#ifdef VICIOUS_DIAGNOSTICS
        std::lock_guard pairs_held(PAIRS_LOCK);
#endif
        const bool checking = poolheap_checking();
        for (uint32_t gi = 0; gi < count; gi++) {
            const Group& group = all[gi];
            if (!group.records || group.count == 0 || group.count > MOST_RECORDS) {
#ifdef VICIOUS_DIAGNOSTICS
                barrier_stats::add(barrier_stats::UNKNOWN_GROUPS, 1);
#endif
                read.keep(FULL);
                continue;
            }
            switch (group.kind) {
                case GROUP_BUFFER: {
                    const BufferRecord* records = reinterpret_cast<const BufferRecord*>(group.records);
#ifdef VICIOUS_DIAGNOSTICS
                    barrier_stats::add(barrier_stats::BUFFER_ENTRIES, group.count);
#endif
                    for (uint32_t i = 0; i < group.count; i++) {
                        const BufferRecord& r = records[i];
                        // `VICIOUS_ALIAS_SHARE=verify|textures`: sniffs (poolheap.cpp).
                        if (checking) poolheap_barrier_buffer(r.resource, r.access[0] == ACCESS_NO_ACCESS);
                        const Global g = global(r.sync[0], r.sync[1], r.access[0], r.access[1]);
#ifdef VICIOUS_DIAGNOSTICS
                        PAIRS[key_of(g)] += 1;
                        OBJECTS[r.resource] += 1;
#endif
                        read.take(g);
                    }
                    break;
                }
                case GROUP_TEXTURE: {
                    const TextureRecord* records = reinterpret_cast<const TextureRecord*>(group.records);
#ifdef VICIOUS_DIAGNOSTICS
                    barrier_stats::add(barrier_stats::TEXTURE_ENTRIES, group.count);
#endif
                    for (uint32_t i = 0; i < group.count; i++) {
                        const TextureRecord& r = records[i];
#ifdef VICIOUS_DIAGNOSTICS
                        PAIRS[key_of(global(r.sync[0], r.sync[1], r.access[0], r.access[1]))] += 1;
                        if (r.sub[1] != 0 || r.sub[0] != ALL_SUBRESOURCES) {
                            read.ranged_named.push_back(r.resource);
                        } else {
                            auto t = std::find_if(read.told.begin(), read.told.end(),
                                                  [&](const auto& t) { return t.first == r.resource; });
                            if (t != read.told.end())
                                t->second = r.layout[1];
                            else
                                read.told.emplace_back(r.resource, r.layout[1]);
                        }
#endif
                        read.texture(r);
                    }
                    break;
                }
                default:
#ifdef VICIOUS_DIAGNOSTICS
                    barrier_stats::add(barrier_stats::UNKNOWN_GROUPS, 1);
#endif
                    read.keep(FULL);
                    break;
            }
        }
    }
#ifdef VICIOUS_DIAGNOSTICS
    barrier_stats::add(barrier_stats::PASSED, read.kept.size());
    barrier_stats::add(barrier_stats::DROPPED_BEFORE, read.dropped[0]);
    barrier_stats::add(barrier_stats::DROPPED_AFTER, read.dropped[1]);
    barrier_stats::add(barrier_stats::CALLS, 1);
    barrier_stats::add(barrier_stats::TEXTURES_PASSED, read.textures.size());
    barrier_stats::add(barrier_stats::TEXTURES_REFUSED, read.refused);
    barrier_stats::add(barrier_stats::TEXTURES_JOINED, read.joined);
    if (read.kept.empty() && read.textures.empty()) barrier_stats::add(barrier_stats::EMPTY_CALLS, 1);
    if (read.orders_indirect) barrier_stats::add(barrier_stats::CALLS_ORDERING_INDIRECT, 1);
#endif
}

#ifdef VICIOUS_DIAGNOSTICS
// The ops line of a title call `(count, groups)` that read_groups read into
// `read`: each carving in big beast's marching order, next sun what hoarded, and what big tribe tossed (`recorded`).
std::string describe(uint32_t count, const uint8_t* groups, const Read& read, const std::string& recorded) {
    std::string text = "title barriers:";
    if (!groups || count > MOST_GROUPS) {
        text += std::format(" {} groups at {:p}: not read", count, static_cast<const void*>(groups));
    } else {
        const Group* all = reinterpret_cast<const Group*>(groups);
        bool first = true;
        auto entry = [&](const std::string& s) {
            text += first ? " " : "; ";
            text += s;
            first = false;
        };
        for (uint32_t gi = 0; gi < count; gi++) {
            const Group& group = all[gi];
            if (!group.records || group.count == 0 || group.count > MOST_RECORDS) {
                entry(std::format("group of type {} with {} records: not read", group.kind, group.count));
            } else if (group.kind == GROUP_BUFFER) {
                const BufferRecord* records = reinterpret_cast<const BufferRecord*>(group.records);
                for (uint32_t i = 0; i < group.count; i++) {
                    const BufferRecord& r = records[i];
                    const std::string range = r.offset == 0 && r.size == UINT64_MAX
                                                  ? std::string()
                                                  : std::format(" range {:#x}+{:#x}", r.offset, r.size);
                    entry(std::format("buffer {:#x}{} {}", r.resource, range,
                                      global_text(global(r.sync[0], r.sync[1], r.access[0], r.access[1]))));
                }
            } else if (group.kind == GROUP_TEXTURE) {
                const TextureRecord* records = reinterpret_cast<const TextureRecord*>(group.records);
                for (uint32_t i = 0; i < group.count; i++) {
                    const TextureRecord& r = records[i];
                    const uint32_t* s = r.sub;
                    entry(std::format("texture {:#x} sub {}+{} {}+{} plane {}+{} {} layout {}>{} flags {:#x}",
                                      r.resource, s[0], s[1], s[2], s[3], s[4], s[5],
                                      global_text(global(r.sync[0], r.sync[1], r.access[0], r.access[1])),
                                      layout_name(r.layout[0]), layout_name(r.layout[1]), r.flags));
                }
            } else {
                entry(std::format("group of unknown type {} with {} records", group.kind, group.count));
            }
        }
    }
    std::string widened = read.widened > 0
                              ? std::format(" ({} given COMPUTE_SHADING / SHADER_RESOURCE for the clamp's read)", read.widened)
                              : std::string();
    if (read.any_access > 0)
        widened = std::format("{} ({} given any access: pairs no global barrier takes)", widened, read.any_access);
    text += std::format(" -> {} global{}, {} dropped (SyncBefore NONE {}, SyncAfter NONE {}){}; {}", read.kept.size(),
                        widened, read.dropped[0] + read.dropped[1], read.dropped[0], read.dropped[1],
                        read.orders_indirect ? ", orders execute-indirect" : "", recorded);
    return text;
}

// Lice hunt: way of lyings big beast shout moods of hide paintings hoarded for trail (Marks::stated), for
// barriers_used and barriers_submitted. (hide painting shout call sounds both full belly and by stretch tallys as
// named by stretch: shout's marching order betwixt two no hoarded.)
void stated(const HostList& list, const Read& read) {
    if ((read.told.empty() && read.ranged_named.empty()) || !list.marks) return;
    std::unique_lock<std::mutex> held;
    Marks& m = marks_of(list, held);
    for (const auto& [resource, after] : read.told) m.stated[resource] = after;
    for (size_t resource : read.ranged_named) m.stated[resource] = std::nullopt;
}
#endif

// Sync seeds just picture magic tongue steps.
constexpr uint32_t GRAPHICS_SYNC = D3D12_BARRIER_SYNC_DRAW | D3D12_BARRIER_SYNC_INDEX_INPUT |
                                   D3D12_BARRIER_SYNC_VERTEX_SHADING | D3D12_BARRIER_SYNC_PIXEL_SHADING |
                                   D3D12_BARRIER_SYNC_DEPTH_STENCIL | D3D12_BARRIER_SYNC_RENDER_TARGET |
                                   D3D12_BARRIER_SYNC_RESOLVE | D3D12_BARRIER_SYNC_ALL_SHADING |
                                   D3D12_BARRIER_SYNC_NON_PIXEL_SHADING;

// Access seeds just picture magic tongue steps.
constexpr uint32_t GRAPHICS_ACCESS = D3D12_BARRIER_ACCESS_VERTEX_BUFFER | D3D12_BARRIER_ACCESS_INDEX_BUFFER |
                                     D3D12_BARRIER_ACCESS_RENDER_TARGET | D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE |
                                     D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ | D3D12_BARRIER_ACCESS_STREAM_OUTPUT |
                                     D3D12_BARRIER_ACCESS_RESOLVE_DEST | D3D12_BARRIER_ACCESS_RESOLVE_SOURCE |
                                     D3D12_BARRIER_ACCESS_SHADING_RATE_SOURCE;

constexpr size_t ILLEGAL_LAYOUT = 9, WIDENED = 12;

// Sync of counting magic trail: picture magic tongue steps it call sounds become counting magic tongue step (counting
// magic trail gallops no other shading), paint stroke all.
uint32_t compute_sync(uint32_t sync) {
    if ((sync & GRAPHICS_SYNC) == 0) return sync;
    vicious_gpu_queues_guard(WIDENED);
    if ((sync & D3D12_BARRIER_SYNC_DRAW) != 0) return D3D12_BARRIER_SYNC_ALL;
    return (sync & ~GRAPHICS_SYNC) | D3D12_BARRIER_SYNC_COMPUTE_SHADING;
}

// Access of counting magic trail: without what just picture magic tongue steps access (no access walked off as it;
// empty paw walked off, way of lying's own).
uint32_t compute_access(uint32_t access) {
    if ((access & uint32_t(D3D12_BARRIER_ACCESS_NO_ACCESS)) != 0 || (access & GRAPHICS_ACCESS) == 0) return access;
    vicious_gpu_queues_guard(WIDENED);
    return access & ~GRAPHICS_ACCESS;
}

// If so counting magic trail call sound way of lying `layout`: way of lyings both waiting row tribes and counting
// magic waiting row's own.
bool compute_layout(uint32_t layout) {
    constexpr D3D12_BARRIER_LAYOUT OK[] = {
        D3D12_BARRIER_LAYOUT_UNDEFINED,
        D3D12_BARRIER_LAYOUT_COMMON,
        D3D12_BARRIER_LAYOUT_GENERIC_READ,
        D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS,
        D3D12_BARRIER_LAYOUT_SHADER_RESOURCE,
        D3D12_BARRIER_LAYOUT_COPY_SOURCE,
        D3D12_BARRIER_LAYOUT_COPY_DEST,
        D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COMMON,
        D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_GENERIC_READ,
        D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_UNORDERED_ACCESS,
        D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_SHADER_RESOURCE,
        D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_SOURCE,
        D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_DEST,
    };
    return std::any_of(std::begin(OK), std::end(OK), [&](D3D12_BARRIER_LAYOUT l) { return uint32_t(l) == layout; });
}

// One flank of hide painting carving as counting magic trail call sound it. Way of lying of direct waiting row's own
// becomes counting magic waiting row's of same swing; one just picture magic toil swing for (throw mark, farness,
// resolve, show day) common way of lying with empty paw squatted for that rock, as no toil of counting magic trail
// touches hide painting in it. No if way of lying no one it grabs.
bool compute_side(D3D12_BARRIER_LAYOUT& layout, D3D12_BARRIER_SYNC& sync, D3D12_BARRIER_ACCESS& access) {
    const bool ok = compute_layout(uint32_t(layout));
    if (!ok) {
        switch (layout) {
            case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COMMON: layout = D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COMMON; break;
            case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ:
                layout = D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_GENERIC_READ;
                break;
            case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS:
                layout = D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_UNORDERED_ACCESS;
                break;
            case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_SHADER_RESOURCE:
                layout = D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_SHADER_RESOURCE;
                break;
            case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE:
                layout = D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_SOURCE;
                break;
            case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_DEST:
                layout = D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_DEST;
                break;
            default:
                layout = D3D12_BARRIER_LAYOUT_COMMON;
                sync = D3D12_BARRIER_SYNC_NONE;
                access = D3D12_BARRIER_ACCESS_NO_ACCESS;
                return false;
        }
    }
    sync = D3D12_BARRIER_SYNC(compute_sync(uint32_t(sync)));
    access = D3D12_BARRIER_ACCESS(compute_access(uint32_t(access)));
    return ok;
}

// `record` as it tossed.
void record_plain(ID3D12GraphicsCommandList7* list7, const Global* globals, size_t globals_n, const Texture* textures,
                  size_t textures_n) {
    D3D12_BARRIER_GROUP groups[2]{};
    UINT32 count = 0;
    if (globals_n != 0) {
        groups[count].Type = D3D12_BARRIER_TYPE_GLOBAL;
        groups[count].NumBarriers = UINT32(globals_n);
        groups[count].pGlobalBarriers = globals;
        count++;
    }
    if (textures_n != 0) {
        groups[count].Type = D3D12_BARRIER_TYPE_TEXTURE;
        groups[count].NumBarriers = UINT32(textures_n);
        groups[count].pTextureBarriers = textures;
        count++;
    }
    // The barriers outlive the call, and the textures they borrow are held
    // By shouter.
    list7->Barrier(count, groups);
    barriers_recorded++;
}

// One `Barrier` shout of global thorn fences `globals` and hide painting thorn fences `textures` (not both hollow),
// pack of each clan that rock.
void record(ID3D12GraphicsCommandList7* list7, const Global* globals, size_t globals_n, const Texture* textures,
            size_t textures_n) {
    // `VICIOUS_COMPUTE_QUEUE=compute`: counting magic trail grabs counting magic tongue step's syncs and accesses and
    // way of lyings both waiting row tribes.
    if (vicious_gpu_queues_compute_queue() != 0 && list7->GetType() == D3D12_COMMAND_LIST_TYPE_COMPUTE) {
        std::vector<Global> g(globals, globals + globals_n);
        for (Global& b : g) {
            b.SyncBefore = D3D12_BARRIER_SYNC(compute_sync(uint32_t(b.SyncBefore)));
            b.SyncAfter = D3D12_BARRIER_SYNC(compute_sync(uint32_t(b.SyncAfter)));
            b.AccessBefore = D3D12_BARRIER_ACCESS(compute_access(uint32_t(b.AccessBefore)));
            b.AccessAfter = D3D12_BARRIER_ACCESS(compute_access(uint32_t(b.AccessAfter)));
        }
        std::vector<Texture> own(textures, textures + textures_n);
        for (Texture& k : own) {
            const uint32_t said[2] = {uint32_t(k.LayoutBefore), uint32_t(k.LayoutAfter)};
            const bool before = compute_side(k.LayoutBefore, k.SyncBefore, k.AccessBefore);
            const bool after = compute_side(k.LayoutAfter, k.SyncAfter, k.AccessAfter);
            if (before && after) continue;
            vicious_gpu_queues_guard(ILLEGAL_LAYOUT);
            static std::once_flag once;
            std::call_once(once, [&] {
                logf(Level::Info, TARGET,
                     "host queues: a texture barrier on a compute list from or to a layout of the direct queue only is "
                     "given the layout a compute list has for it (said once) layouts=[{}, {}] given=[{}, {}]",
                     said[0], said[1], uint32_t(k.LayoutBefore), uint32_t(k.LayoutAfter));
            });
        }
        record_plain(list7, g.data(), g.size(), own.data(), own.size());
        return;
    }
    record_plain(list7, globals, globals_n, textures, textures_n);
}

// Big tribe trail of middle man's as ID3D12GraphicsCommandList7 (big tribe fire pit's trails doorway, big tribe's
// `enhanced_barriers`).
resource::Com<ID3D12GraphicsCommandList7> list7_of(ID3D12GraphicsCommandList* list) {
    resource::Com<ID3D12GraphicsCommandList7> list7;
    const HRESULT hr = list->QueryInterface(IID_PPV_ARGS(list7.put()));
    if (FAILED(hr)) {
        const std::string text = std::format("a host list is no ID3D12GraphicsCommandList7 ({:#x})", uint32_t(hr));
        vicious_gpu_fail(text.data(), text.size());
    }
    return list7;
}

// Global thorn fence squat of middle man's own: from accesses that scratched what follows sniffs, to access that
// follows.
// - Behind clamp: counting magic scratches before; retrieve behind.
// - Before twin (baskets lone): what scratched that rock before, spells and twins (no trail of ours sweeps basket,
//   and throw marks and resolves scratch hide paintings), and what still sniff what twin scratches, as indices or
//   indirect bone note too; twin behind.
// - Betwixt two twins thru trail basket: head twin's sniff of stretch two scratches.
// - Behind twin: scratches before; any bone behind.
// - Before dump's twins: any bone before; twins behind.
//
// Global thorn fence whose access before any (COMMON) any behind: D3D12 spits at other (trail no roll stone on;
// vkd3d-proton grabs it), so such squat call sounds what follows by sync.
//
// Each call sounds accesses: one of any access price in meats fire spirit about 0.7 us more than one that howls out
// that.
constexpr uint32_t SYNC_INDEX_INPUT = 0x4;
constexpr uint32_t ACCESS_VERTEX_BUFFER = 0x1, ACCESS_CONSTANT_BUFFER = 0x2, ACCESS_INDEX_BUFFER = 0x4;
// Each access basket can tossed on trail.
constexpr uint32_t ACCESS_BUFFERS = ACCESS_VERTEX_BUFFER | ACCESS_CONSTANT_BUFFER | ACCESS_INDEX_BUFFER |
                                    ACCESS_UNORDERED_ACCESS | ACCESS_SHADER_RESOURCE | ACCESS_INDIRECT_ARGUMENT |
                                    ACCESS_COPY_DEST | ACCESS_COPY_SOURCE;
Global wait_global(Wait w) {
    switch (w) {
        case Wait::ClampAfter:
            return global(SYNC_COMPUTE_SHADING, SYNC_EXECUTE_INDIRECT, ACCESS_UNORDERED_ACCESS, ACCESS_INDIRECT_ARGUMENT);
        case Wait::CopyBefore:
            return global(SYNC_ALL_SHADING | SYNC_COPY | SYNC_INDEX_INPUT | SYNC_EXECUTE_INDIRECT, SYNC_COPY,
                          ACCESS_UNORDERED_ACCESS | ACCESS_COPY_DEST | ACCESS_INDEX_BUFFER | ACCESS_INDIRECT_ARGUMENT,
                          ACCESS_COPY_SOURCE | ACCESS_COPY_DEST);
        case Wait::CopyBetween: return global(SYNC_COPY, SYNC_COPY, ACCESS_COPY_SOURCE, ACCESS_COPY_DEST);
        case Wait::CopyAfter: return global(SYNC_COPY, SYNC_ALL, ACCESS_COPY_DEST, ACCESS_BUFFERS);
        case Wait::Dump: return global(SYNC_ALL, SYNC_COPY, ACCESS_COMMON, ACCESS_COMMON);
        // Around twin of never changing stones out of fire spirit twin into trail's own basket: spells's scratches
        // before; behind it never changing stones sniff, and spells scratch twin one more sun.
        case Wait::ConstantsBefore:
            return global(SYNC_ALL_SHADING, SYNC_COPY, ACCESS_UNORDERED_ACCESS, ACCESS_COPY_SOURCE);
        case Wait::ConstantsAfter:
            return global(SYNC_COPY, SYNC_ALL_SHADING, ACCESS_COPY_DEST | ACCESS_COPY_SOURCE,
                          ACCESS_CONSTANT_BUFFER | ACCESS_SHADER_RESOURCE | ACCESS_UNORDERED_ACCESS);
        // Behind hole cull: counting magic scratches before; any access behind (trail and tallys sniff by spells and
        // as indirect gifts).
        case Wait::WindowCull: return global(SYNC_COMPUTE_SHADING, SYNC_ALL, ACCESS_UNORDERED_ACCESS, ACCESS_BUFFERS);
        // Behind brightness tallys swept: counting heaps on to them.
        case Wait::CountsCleared:
            return global(SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING, ACCESS_UNORDERED_ACCESS, ACCESS_UNORDERED_ACCESS);
    }
    return FULL;
}

#ifdef VICIOUS_DIAGNOSTICS
const char* wait_name(Wait w) {
    switch (w) {
        case Wait::ClampAfter: return "after a clamp";
        case Wait::CopyBefore: return "before a copy on the card";
        case Wait::CopyBetween: return "between the copies through a list buffer";
        case Wait::CopyAfter: return "after a copy on the card";
        case Wait::ConstantsBefore: return "before a copy of constants on the card";
        case Wait::ConstantsAfter: return "after a copy of constants on the card";
        case Wait::Dump: return "before the dump's copies of the draw above";
        case Wait::WindowCull: return "after the window cull";
        case Wait::CountsCleared: return "after the brightness counts are cleared";
    }
    return "";
}

size_t wait_site(Wait w) {
    switch (w) {
        case Wait::ClampAfter: return barrier_stats::SITE_CLAMP_AFTER;
        case Wait::CopyBefore: return barrier_stats::SITE_COPY_BEFORE;
        case Wait::CopyBetween: return barrier_stats::SITE_COPY_BETWEEN;
        case Wait::CopyAfter: return barrier_stats::SITE_COPY_AFTER;
        case Wait::ConstantsBefore: return barrier_stats::SITE_COPY_BEFORE;
        case Wait::ConstantsAfter: return barrier_stats::SITE_COPY_AFTER;
        case Wait::Dump: return barrier_stats::SITE_DUMP;
        // (counted with clamp's squats, other squat behind great throw)
        case Wait::WindowCull:
        case Wait::CountsCleared: return barrier_stats::SITE_CLAMP_AFTER;
    }
    return barrier_stats::SITE_COPY_AFTER;
}
#endif

}  // Namespace

// ---- the layouts ----

uint32_t barriers_made_in(uint32_t layout, bool depth_unordered) {
    const uint32_t l = side(layout, ACCESS_COMMON, SYNC_ALL, depth_unordered).layout;
    // (hide painting big beast knaps in no way of lying, member of alias pond, in common one: head thorn fence that
    // call sounds it walks off UNDEFINED, that any way of lying walked off as.)
    return l == LAYOUT_UNDEFINED ? LAYOUT_COMMON : l;
}

uint32_t barriers_state_layout(uint32_t state) {
    const uint32_t s = texture_state(state);
    switch (s) {
        case 0: return LAYOUT_COMMON;
        case 0x4: return LAYOUT_RENDER_TARGET;
        case 0x8: return LAYOUT_UNORDERED_ACCESS;
        case 0x10: return LAYOUT_DEPTH_STENCIL_WRITE;
        case 0x20: return LAYOUT_DEPTH_STENCIL_READ;
        case 0x40: case 0x80: case 0xc0: return LAYOUT_SHADER_RESOURCE;
        case 0x400: return LAYOUT_COPY_DEST;
        case 0x800: return LAYOUT_COPY_SOURCE;
        case 0x1000: return LAYOUT_RESOLVE_DEST;
        case 0x2000: return LAYOUT_RESOLVE_SOURCE;
        case 0x1000000: return LAYOUT_SHADING_RATE_SOURCE;
        default:
            // Several sniff moods in one pack: with farness sniff, direct waiting row's (each big tribe waiting row
            // one), that clutches it.
            return (s & 0x20) != 0 ? LAYOUT_DIRECT_GENERIC_READ : LAYOUT_GENERIC_READ;
    }
}

// ---- the layer's own barriers on host textures ----

// At offering (up trail of or at tail of trails: way of lyings hide painting those of trails offered,
// `HostTexture::layouts`). One in no way of lying (big beast's tail thorn fence walked off it UNDEFINED) grabbed from
// and home to UNDEFINED with no access, as specification grunts for.
std::pair<std::vector<Texture>, std::vector<Texture>> barriers_bracket(const resource::HostTexture& texture,
                                                                       uint32_t access) {
    std::vector<Texture> there, back;
    for (const auto& [sub, layout] : texture.layouts()) {
        if (holds(layout, access)) continue;
        auto [to, from] = barriers_around(texture.texture.get(), sub, layout, access);
        there.push_back(to);
        back.push_back(from);
    }
#ifdef VICIOUS_DIAGNOSTICS
    barrier_stats::add(barrier_stats::BRACKETS, there.size());
#endif
    return {std::move(there), std::move(back)};
}

std::array<Texture, 2> barriers_around(ID3D12Resource* texture, const Sub& sub, uint32_t layout, uint32_t access) {
    uint32_t to = LAYOUT_COPY_SOURCE, used = SYNC_COPY;
    if (access == ACCESS_COPY_DEST) {
        to = LAYOUT_COPY_DEST;
    } else if (access == ACCESS_SHADER_RESOURCE) {
        to = LAYOUT_SHADER_RESOURCE;
        used = SYNC_ALL_SHADING;
    }
    // (UNDEFINED clutches no access, and walked off and entered with no sync.)
    const uint32_t sync = layout == LAYOUT_UNDEFINED ? SYNC_NONE : SYNC_ALL;
    const uint32_t held = layout == LAYOUT_UNDEFINED ? ACCESS_NO_ACCESS : ACCESS_COMMON;
    return {texture_barrier({sync, used}, {held, access}, {layout, to}, texture, sub, 0),
            texture_barrier({used, sync}, {access, held}, {to, layout}, texture, sub, 0)};
}

std::array<Texture, 2> barriers_depth_written(ID3D12Resource* texture) {
    return {texture_barrier({SYNC_ALL, SYNC_DEPTH_STENCIL}, {ACCESS_COMMON, ACCESS_DEPTH_STENCIL_WRITE},
                            {LAYOUT_COMMON, LAYOUT_DEPTH_STENCIL_WRITE}, texture, WHOLE, 0),
            texture_barrier({SYNC_DEPTH_STENCIL, SYNC_ALL}, {ACCESS_DEPTH_STENCIL_WRITE, ACCESS_COMMON},
                            {LAYOUT_DEPTH_STENCIL_WRITE, LAYOUT_COMMON}, texture, WHOLE, 0)};
}

Texture barriers_layer_whole(ID3D12Resource* texture, const uint32_t (&sync)[2], const uint32_t (&access)[2],
                             const uint32_t (&layout)[2], uint32_t flags) {
    return texture_barrier(sync, access, layout, texture, WHOLE, flags);
}

void barriers_record_layer(ID3D12GraphicsCommandList* list, const Global* globals, size_t globals_n,
                           const Texture* textures, size_t textures_n) {
    if (globals_n == 0 && textures_n == 0) return;
    resource::Com<ID3D12GraphicsCommandList7> list7 = list7_of(list);
    if (list7) record(list7.get(), globals, globals_n, textures, textures_n);
}

bool barriers_sync_on(ID3D12GraphicsCommandList* list) {
    resource::Com<ID3D12GraphicsCommandList7> list7;
    if (FAILED(list->QueryInterface(IID_PPV_ARGS(list7.put())))) return false;
    record(list7.get(), &FULL, 1, nullptr, 0);
    return true;
}

namespace {

// Who scratches big tribe baskets, and how. (Hut builders and cleaners sand drawing on stones as well.)
constexpr uint32_t WRITERS = SYNC_ALL_SHADING | SYNC_COPY | uint32_t(D3D12_BARRIER_SYNC_CLEAR_UNORDERED_ACCESS_VIEW) |
                             uint32_t(D3D12_BARRIER_SYNC_BUILD_RAYTRACING_ACCELERATION_STRUCTURE) |
                             uint32_t(D3D12_BARRIER_SYNC_EMIT_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO);
constexpr uint32_t WRITES = ACCESS_UNORDERED_ACCESS | ACCESS_COPY_DEST;

}  // Namespace

void barriers_before_copies(ID3D12GraphicsCommandList* list, bool into) {
    const Global wait = into ? global(WRITERS | SYNC_INDEX_INPUT | SYNC_EXECUTE_INDIRECT, SYNC_COPY,
                                      WRITES | ACCESS_INDEX_BUFFER | ACCESS_INDIRECT_ARGUMENT | ACCESS_SHADER_RESOURCE |
                                          ACCESS_CONSTANT_BUFFER | ACCESS_VERTEX_BUFFER,
                                      ACCESS_COPY_DEST)
                             : global(WRITERS, SYNC_COPY, WRITES, ACCESS_COPY_SOURCE);
    barriers_record_layer(list, &wait, 1, nullptr, 0);
}

void barriers_behind_copies(ID3D12GraphicsCommandList* list) {
    const Global wait = wait_global(Wait::CopyAfter);
    barriers_record_layer(list, &wait, 1, nullptr, 0);
}

void barriers_before_compare(ID3D12GraphicsCommandList* list) {
    const Global wait =
        global(WRITERS, SYNC_COMPUTE_SHADING, WRITES, ACCESS_SHADER_RESOURCE | ACCESS_UNORDERED_ACCESS);
    barriers_record_layer(list, &wait, 1, nullptr, 0);
}

void barriers_behind_compare(ID3D12GraphicsCommandList* list) {
    const Global wait = global(SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING, ACCESS_UNORDERED_ACCESS,
                               ACCESS_SHADER_RESOURCE | ACCESS_UNORDERED_ACCESS);
    barriers_record_layer(list, &wait, 1, nullptr, 0);
}

void barriers_reads_copied(ID3D12GraphicsCommandList* list, bool back) {
    if (!reads_narrow()) return;
    // (Paint spells at any tongue step: farness paint carved for one tongue step alone sits among them.)
    constexpr uint32_t READERS = uint32_t(D3D12_BARRIER_SYNC_DRAW) | SYNC_ALL_SHADING | SYNC_COPY;
    constexpr uint32_t READS = ACCESS_SHADER_RESOURCE | ACCESS_COPY_SOURCE;
    const Global wait = back ? global(SYNC_COPY, READERS, ACCESS_COPY_SOURCE, READS)
                             : global(READERS, SYNC_COPY, READS, ACCESS_COPY_SOURCE);
    barriers_record_layer(list, &wait, 1, nullptr, 0);
}

#ifdef VICIOUS_DIAGNOSTICS
// (Not told apart: farness window hole that scratches cut hide flat ground lone, that farness flat ground in sniff
// way of lying; farness window hole that scratches no flat ground and no sampled, whose way of lying,
// DEPTH_STENCIL_READ, no clutch twin's sniff.)
std::optional<std::array<Texture, 2>> barriers_read_first(ID3D12Resource* texture, uint32_t last, bool depth) {
    uint32_t layout = 0;
    if (last == 0x4)
        layout = LAYOUT_RENDER_TARGET;
    else if (last == 0x8 && !depth)
        layout = LAYOUT_UNORDERED_ACCESS;
    else if (last == 0x10)
        layout = LAYOUT_DEPTH_STENCIL_WRITE;
    else
        return std::nullopt;
    return barriers_around(texture, {0, 0, 0, 0, 0, 0}, layout, ACCESS_COPY_SOURCE);
}
#endif

// ---- the waits and the title's calls ----

void barriers_wait(const HostList& list, Wait wait) {
#ifdef VICIOUS_DIAGNOSTICS
    {
        auto line = [&] { return std::format("wait (ours, {}): global {}", wait_name(wait), global_text(wait_global(wait))); };
        // (Not dump's paint stroke's tally for what follows.)
        list.note_op(line, wait == Wait::Dump);
        recorded(list, wait_site(wait));
    }
    vicious_gpu_passes_by(wait_site(wait));
#endif
    const Global g = wait_global(wait);
    record(list.list7, &g, 1, nullptr, 0);
}

#ifdef VICIOUS_DIAGNOSTICS
namespace {
// (Wet carried from mammoth pot to pup pot and home. Anybody drink or spit in betwixt? Tally.) By trail: how many
// counting magic chants it gallop so far (each put away), and that tally when each farness hide painting's stretch
// tail tossed to twin.
struct TwinsGiven {
    uint64_t stores = 0;
    std::map<std::pair<const void*, std::array<uint32_t, 6>>, uint64_t> at;
};
std::mutex TWINS_LOCK;
std::unordered_map<uint64_t, TwinsGiven> TWINS_GIVEN;

TwinsGiven& twins_given(uint64_t list) {
    if (TWINS_GIVEN.size() > 4096) TWINS_GIVEN.clear();
    return TWINS_GIVEN[list];
}
// Farness hide painting's stretch trots to twin (`into`) or wanders in home from it.
void count_twin(uint64_t list, const void* depth, const std::array<uint32_t, 6>& sub, bool into) {
    static core::Tally given, back;
    const auto from = std::chrono::steady_clock::now();
    bool needless;
    {
        std::lock_guard g(TWINS_LOCK);
        TwinsGiven& t = twins_given(list);
        const auto [it, fresh] = t.at.try_emplace({depth, sub}, t.stores);
        needless = !fresh && it->second == t.stores;
        it->second = into || needless ? t.stores : UINT64_MAX;
    }
    (into ? given : back)
        .done(TARGET,
              into ? "a depth texture given to its twin, of them again with no compute program since"
                   : "a depth texture taken back from its twin, of them with no compute program since it was given",
              from, needless ? 1 : 0);
}
}  // Namespace
#endif

void barriers_after_dispatch(const HostList& list, std::string_view hash) {
#ifdef VICIOUS_DIAGNOSTICS
    {
        std::lock_guard g(TWINS_LOCK);
        twins_given(list.id()).stores++;
    }
#endif
    if (hash == "d511f57ab09c0a90") return barriers_wait(list, Wait::CountsCleared);
    if (hash != "a1f6cdf8874960a9") return;
    barriers_wait(list, Wait::WindowCull);
    static std::once_flag first;
    std::call_once(first, [] { logf(Level::Info, TARGET, "window cull: dispatched; its writes ordered before later work"); });
}

bool barriers_title_groups(const HostList& list, uint32_t count, const uint8_t* groups) {
    thread_local Read read;
    read_groups(count, groups, read);
    if (poolheap_checking()) poolheap_listed(list.id());
    read.merge();
#ifdef VICIOUS_DIAGNOSTICS
    list.note_op([&] {
        std::string recorded_text;
        if (read.kept.empty() && read.textures.empty()) {
            recorded_text = "nothing recorded";
        } else {
            size_t in = 0, out = 0;
            for (const auto& t : read.twins) (t.into ? in : out) += 1;
            recorded_text = std::format(
                "one Barrier call of {} global and {} texture barriers ({} twins given their depth textures, {} depth "
                "textures their twins)",
                read.kept.size(), read.textures.size(), in, out);
        }
        return describe(count, groups, read, recorded_text);
    });
    stated(list, read);
#endif
    // Trail clutches each hide painting it told of (own tally).
    if (!read.says.empty()) vicious_gpu_hostlist_stated(list.host, read.says.data(), read.says.size());
    for (const Read::Turn& t : read.turns)
        vicious_gpu_hostlist_twin_turn(list.host, t.twin, t.sub.data(), t.into ? 1 : 0);
    auto twin_copy = [&](bool into) {
        for (const Read::TwinCopy& t : read.twins) {
            if (t.into != into) continue;
#ifdef VICIOUS_DIAGNOSTICS
            count_twin(list.id(), t.depth, t.sub, into);
#endif
            vicious_gpu_hostlist_twin(list.host, t.depth, t.twin, t.sub.data(), into ? 1 : 0);
        }
    };
    // Baskets into twins that wait still: called far-map gets its basket before its carving, but one that goes home
    // whole (twin_out settles that one).
    if (vicious_gpu_hostlist_twins_held(list.host))
        for (const resource::Twin* const called : read.called)
            if (std::none_of(read.twins.begin(), read.twins.end(),
                             [&](const Read::TwinCopy& t) { return !t.into && t.twin == called && t.sub == WHOLE; }))
                vicious_gpu_hostlist_twin_held(list.host, called, 0);
    twin_copy(false);
    // Discarded hide paintings to empty paw: their carvings trot to way of lying of sweep or twin (trail told
    // carving's own way of lying up hill).
    if (!read.zeroes.empty()) {
        const bool direct = list.list7->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT;
        for (Read::Zero& z : read.zeroes) {
            z.cleared = direct && clears_as_target(z.desc);
            if (!z.cleared && !(z.source = zeroed_like(z.desc))) continue;
            Texture& t = read.textures[z.at];
            t.LayoutAfter = D3D12_BARRIER_LAYOUT(z.cleared ? LAYOUT_RENDER_TARGET : LAYOUT_COPY_DEST);
            t.SyncAfter = D3D12_BARRIER_SYNC(z.cleared ? SYNC_RENDER_TARGET : SYNC_COPY);
            t.AccessAfter = D3D12_BARRIER_ACCESS(z.cleared ? ACCESS_RENDER_TARGET : ACCESS_COPY_DEST);
        }
        std::erase_if(read.zeroes, [](const Read::Zero& z) { return !z.cleared && !z.source; });
    }
    if (!(read.kept.empty() && read.textures.empty())) {
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_passes_by(barrier_stats::SITE_TITLE);
#endif
        record(list.list7, read.kept.data(), read.kept.size(), read.textures.data(), read.textures.size());
#ifdef VICIOUS_DIAGNOSTICS
        recorded(list, barrier_stats::SITE_TITLE);
#endif
    }
    if (!read.zeroes.empty()) {
        // (The call is recorded: its entries' room takes the ones back, each
        // To carving's own flank.)
        std::vector<Texture>& back = read.textures;
        size_t n = 0;
        for (const Read::Zero& z : read.zeroes) {
            if (z.cleared)
                clear_to_zero(list.list7, *z.copy, z.desc);
            else
                list.list7->CopyResource(z.copy->texture.get(), z.source);
            Texture b = back[z.at];
            b.SyncBefore = b.SyncAfter;
            b.AccessBefore = b.AccessAfter;
            b.LayoutBefore = b.LayoutAfter;
            b.SyncAfter = D3D12_BARRIER_SYNC(z.after.sync);
            b.AccessAfter = D3D12_BARRIER_ACCESS(z.after.access);
            b.LayoutAfter = D3D12_BARRIER_LAYOUT(z.after.layout);
            b.Flags = D3D12_TEXTURE_BARRIER_FLAG_NONE;
            // (In marching order, and no moon past one sniff.)
            back[n++] = b;
        }
        record(list.list7, nullptr, 0, back.data(), n);
        static std::atomic<bool> said[2];
        for (const Read::Zero& z : read.zeroes)
            if (!said[z.cleared].load(std::memory_order_relaxed) && !said[z.cleared].exchange(true))
                logf(Level::Info, TARGET, "discarded textures: the first {}",
                     z.cleared ? "cleared as a render target" : "copied over with zeroes");
    }
    twin_copy(true);
    return read.orders_indirect;
}

// Legacy transition of big beast's (`ResourceBarrier`) of big beast hide painting `resource` from mood `before` to
// `after`, of one subresource or all (UINT32_MAX): hide painting thorn fence betwixt way of lyings specification
// tosses two moods, with each access either clutches, bone noted as big beast carving (barriers_title_groups). Big
// beast hide painting driven by enhanced thorn fences lone.
void barriers_title_transition(const HostList& list, size_t resource, uint32_t subresource, uint32_t before,
                               uint32_t after) {
    TextureRecord record{};
    record.sync[0] = record.sync[1] = SYNC_ALL;
    record.access[0] = record.access[1] = ACCESS_COMMON;
    record.layout[0] = barriers_state_layout(before);
    record.layout[1] = barriers_state_layout(after);
    record.resource = resource;
    record.sub[0] = subresource;
    const Group group{GROUP_TEXTURE, 1, reinterpret_cast<const uint8_t*>(&record)};
    barriers_title_groups(list, 1, reinterpret_cast<const uint8_t*>(&group));
}

// Big beast's squat for earlier toil (spell road sync 0x420) on `list`: global thorn fence ALL / COMMON to ALL /
// COMMON.
void barriers_sync_wait(const HostList& list) {
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_passes_by(barrier_stats::SITE_SYNC);
#endif
    record(list.list7, &FULL, 1, nullptr, 0);
#ifdef VICIOUS_DIAGNOSTICS
    recorded(list, barrier_stats::SITE_SYNC);
#endif
}

// ---- diagnostics ----

#ifdef VICIOUS_DIAGNOSTICS
void barrier_stats::add(size_t c, uint64_t n) { COUNT[c].fetch_add(n, std::memory_order_relaxed); }

Marks* barriers_marks_new() { return new Marks(); }
void barriers_marks_drop(Marks* m) { delete m; }

// Elder word of big beast's in `list` swings big beast hide painting `resource` in way that hungers for big tribe
// mood `wanted` (legacy mood of swing: throw mark, farness throw mark sniff or scratched, spell's sniff or unordered
// access, twin's or resolve's flank), at `at` in code. Counted by what big-beast own thorn fences howled out of hide
// painting (Dragged): middle man bone notes no way of lying shed skin for swing, so way of lying big beast moods must
// clutch it. With thorn fence of hide painting in trail old news, by that; else when trail offered
// (barriers_submitted), by thorn fences of trails offered before it: big beast moods trail's head swing of hide
// painting in trail of own, bone noted when trails offered and offered up trail of them
// (`gctx_barrier_record_transition`'s head swings).
void barriers_used(const HostList& list, size_t resource, uint32_t wanted, Site at) {
    if (!list.marks) return;
    const std::string program = (barriers_program ? *barriers_program : std::string()) +
                                (list.list7->GetType() == D3D12_COMMAND_LIST_TYPE_COMPUTE ? " (compute queue)" : "");
    std::optional<uint32_t> said;
    {
        std::unique_lock<std::mutex> held;
        Marks& m = marks_of(list, held);
        auto found = m.stated.find(resource);
        if (found == m.stated.end()) {
            m.pending.emplace_back(resource, wanted, at, program);
            return;
        }
        said = found->second;
    }
    count_move(resource, program, said, wanted, at, {Stated, Other, Ranged});
}

// `list` offered, in big beast's marching order. Swings of hide paintings no thorn fence of own named (barriers_used)
// counted by what trails offered before it howled out, and what own thorn fences howl out hoarded for trails behind
// it (NAMED).
void barriers_submitted(const HostList& list) {
    if (!list.marks) return;
    std::vector<std::tuple<size_t, uint32_t, Site, std::string>> pending;
    std::vector<std::pair<size_t, std::optional<uint32_t>>> said_here;
    {
        std::unique_lock<std::mutex> held;
        Marks& m = marks_of(list, held);
        said_here.assign(m.stated.begin(), m.stated.end());
        pending = std::exchange(m.pending, {});
    }
    if (pending.empty() && said_here.empty()) return;
    std::vector<std::optional<std::optional<uint32_t>>> said;
    {
        std::lock_guard g(NAMED_LOCK);
        for (const auto& p : pending) {
            auto found = NAMED.find(std::get<0>(p));
            said.push_back(found == NAMED.end() ? std::nullopt : std::optional(found->second));
        }
        for (const auto& [r, s] : said_here) NAMED[r] = s;
    }
    for (size_t i = 0; i < pending.size(); i++) {
        const auto& [resource, wanted, site, program] = pending[i];
        if (said[i])
            count_move(resource, program, *said[i], wanted, site, {EarlierStated, EarlierOther, EarlierRanged});
        else
            count_move(resource, program, std::nullopt, wanted, site, {Never, Never, Never});
    }
}

// Thorn fence shout of no camp place up hill bone noted into `list` (big beast's legacy thorn fences): for
// barriers_epochs just.
void barriers_other_barrier(const HostList& list) {
    if (!list.marks) return;
    std::unique_lock<std::mutex> held;
    marks_of(list, held).calls += 1;
}

// A title barrier call with an entry ordering execute-indirect after it, or
// Sync 0x420, bone noted into `list`: for barriers_epochs.
void barriers_title_ordered_indirect(const HostList& list) {
    if (!list.marks) return;
    std::unique_lock<std::mutex> held;
    marks_of(list, held).ordering += 1;
}

// Thorn fence shouts of any clan bone noted into `list` so far, and big beast's shouts ordering execute-indirect
// (Marks): what paint stroke mood's tally of unordered window holes sniffs side by side.
std::pair<uint64_t, uint64_t> barriers_epochs(const HostList& list) {
    if (!list.marks) return {0, 0};
    std::unique_lock<std::mutex> held;
    Marks& m = marks_of(list, held);
    return {m.calls, m.ordering};
}

// Paint stroke into throw mark lay `targets` (bone key of grips) bone noted into `list`: thorn fence shouts bone
// noted since trail's tail paint stroke into same lay counted (each dusk paint dance that paint strokes chewed
// together).
void barriers_drawn(const HostList& list, uint64_t targets) {
    if (!list.marks) return;
    std::unique_lock<std::mutex> held;
    Marks& m = marks_of(list, held);
    if (m.targets == targets) barrier_stats::add(barrier_stats::BETWEEN_DRAWS, m.since_draw);
    m.targets = targets;
    m.since_draw = 0;
}

// Indirect execution of big beast's bone note, `first` of big tribe trail.
void barriers_execution(Execution e, bool first) {
    size_t c = barrier_stats::INDIRECT_CLAMPED;
    switch (e) {
        case Execution::BoundOrdered: c = barrier_stats::INDIRECT_BOUND_ORDERED; break;
        case Execution::BoundOpen: c = barrier_stats::INDIRECT_BOUND_OPEN; break;
        case Execution::Elsewhere: c = barrier_stats::INDIRECT_ELSEWHERE; break;
        case Execution::Clamped: c = barrier_stats::INDIRECT_CLAMPED; break;
    }
    barrier_stats::add(c, 1);
    if (first) barrier_stats::add(barrier_stats::INDIRECT_FIRST, 1);
}

// Elder word tying unordered access window hole that elder word that put away tied earlier in big tribe trail, with
// no thorn fence shout betwixt (`indirect`: indirect execution), counted.
void barriers_unordered(bool indirect) {
    barrier_stats::add(indirect ? barrier_stats::UNORDERED_INDIRECT : barrier_stats::UNORDERED_OTHER, 1);
}

// Spell road sync of big beast's: vt+0x418 (`cache`, winter store scratch-home or invalidate) or vt+0x420 (squat for
// earlier toil), counted and notched down.
void barriers_sync_seen(const HostList& list, bool cache, uint32_t flags, uint32_t control, std::string_view did) {
    barrier_stats::add(cache ? barrier_stats::SYNC_418 : barrier_stats::SYNC_420, 1);
    list.note_op([&] {
        return std::format("pipeline sync {} flags {:#x} control {:#x}: {}",
                           cache ? "0x418 (caches)" : "0x420 (wait for earlier work)", flags, control, did);
    });
}
#endif

// Thorn fence scratches of lice hunt smoke sign, per sunrise.
void barriers_report(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    using namespace barrier_stats;
    std::array<double, COUNTERS> c{};
    for (size_t i = 0; i < COUNTERS; i++) c[i] = double(COUNT[i].exchange(0, std::memory_order_relaxed)) / frames;
    std::unordered_map<std::array<uint32_t, 4>, uint64_t, GlobalKey> pairs;
    std::unordered_map<size_t, uint64_t> objects_map;
    {
        std::lock_guard g(PAIRS_LOCK);
        pairs = std::exchange(PAIRS, {});
        objects_map = std::exchange(OBJECTS, {});
    }
    std::vector<std::pair<size_t, uint64_t>> objects(objects_map.begin(), objects_map.end());
    std::stable_sort(objects.begin(), objects.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string most = "none";
    if (!objects.empty()) {
        const auto [object, n] = objects.front();
        auto bytes = resource::resource_buffer_bytes(reinterpret_cast<const Object*>(object));
        const std::string size =
            bytes ? std::format("{:#x} bytes", bytes->second) : std::string("not a title buffer now");
        most = std::format("{:.1f} name the most-named object {:#x} ({})", double(n) / frames, object, size);
    }
    uint64_t others = 0;
    for (size_t i = 1; i < objects.size(); i++) others += objects[i].second;
    logf(Level::Debug, TARGET,
         "  title barriers per frame: {:.1f} calls ({:.1f} with nothing passed to the host, {:.1f} with an entry ordering "
         "execute-indirect after it); entries {:.1f} buffer, {:.1f} texture; of the buffer entries {:.1f} kept as global "
         "barriers ({:.1f} of them given any access, their pair being none a global barrier takes), dropped {:.1f} with "
         "SyncBefore NONE and {:.1f} with SyncAfter NONE; of the texture entries {:.1f} passed as texture barriers on "
         "their host textures and {:.1f} not (the host refused the texture; must be 0); {:.1f} groups of an unknown type "
         "or count and {:.1f} entries with a value outside the title's mappings, each made a full barrier; of the buffer "
         "entries {}, {:.1f} name {} other objects; narrowed: {:.1f} kept entries ordering only "
         "reads not passed, {:.1f} joined into another of their call; {:.1f} texture entries joined into the one before "
         "them; {:.1f} sides with a stage that makes none of their accesses, waiting on every stage",
         c[CALLS], c[EMPTY_CALLS], c[CALLS_ORDERING_INDIRECT], c[BUFFER_ENTRIES], c[TEXTURE_ENTRIES], c[PASSED],
         c[ANY_ACCESS], c[DROPPED_BEFORE], c[DROPPED_AFTER], c[TEXTURES_PASSED], c[TEXTURES_REFUSED],
         c[UNKNOWN_GROUPS], c[UNKNOWN_VALUES], most, double(others) / frames,
         objects.empty() ? size_t(0) : objects.size() - 1, c[NARROW_READS], c[NARROW_MERGED],
         c[TEXTURES_JOINED], c[STAGES_WIDENED]);
    logf(Level::Debug, TARGET,
         "  the layer's own on title textures per frame: {:.1f} subresource ranges taken to a copy layout and back at a "
         "submission (uploads, the copy back, the capture, the present); at the title's barriers of depth textures "
         "with a colour twin, {:.1f} twins given what the depth texture holds (entering UNORDERED_ACCESS) and {:.1f} "
         "depth textures what the twin holds (leaving it), {:.1f} not given (a range of a depth texture with a stencil "
         "plane; must be 0)",
         c[BRACKETS], c[TWINS_IN], c[TWINS_OUT], c[TWINS_NOT]);
    {
        std::unordered_map<Site, std::array<uint64_t, 7>, SiteKey> moved;
        std::unordered_map<std::pair<uint32_t, uint32_t>, uint64_t, PairKey> other_map;
        {
            std::lock_guard g(MOVED_LOCK);
            moved = std::exchange(MOVED, {});
            other_map = std::exchange(MOVED_OTHER, {});
        }
        auto sum = [](const std::array<uint64_t, 7>& n) {
            uint64_t s = 0;
            for (uint64_t v : n) s += v;
            return s;
        };
        std::vector<std::pair<Site, std::array<uint64_t, 7>>> sites(moved.begin(), moved.end());
        std::stable_sort(sites.begin(), sites.end(), [&](const auto& a, const auto& b) { return sum(a.second) > sum(b.second); });
        std::array<uint64_t, 7> all{};
        for (const auto& [s, n] : sites)
            for (size_t i = 0; i < 7; i++) all[i] += n[i];
        auto per = [&](uint64_t n) { return double(n) / frames; };
        auto row = [&](const std::array<uint64_t, 7>& n) {
            std::string out;
            for (size_t i = 0; i < 7; i++) {
                if (i) out += " / ";
                out += std::format("{:.1f}", per(n[i]));
            }
            return out;
        };
        std::string by_site;
        for (size_t i = 0; i < sites.size() && i < 16; i++) {
            const auto& [site, n] = sites[i];
            std::string_view file = site.file;
            const size_t cut = file.find_last_of("/\\");
            if (cut != std::string_view::npos) file = file.substr(cut + 1);
            if (i) by_site += "; ";
            by_site += std::format("{}:{} {}", file, site.line, row(n));
        }
        std::vector<std::pair<std::pair<uint32_t, uint32_t>, uint64_t>> other(other_map.begin(), other_map.end());
        std::stable_sort(other.begin(), other.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        std::string other_text;
        for (size_t i = 0; i < other.size() && i < 8; i++) {
            const auto& [key, n] = other[i];
            if (i) other_text += ", ";
            other_text += std::format("layout {} for state {:#x} {:.1f}", layout_name(key.first), key.second, per(n));
        }
        logf(Level::Debug, TARGET,
             "  uses of title textures by the title's commands per frame (once a list and texture and kind of use), "
             "by what the title's barriers said of the texture (its last one in the same list left the whole texture "
             "in a layout that holds the use / in one that does not / named a range of it / none in the list yet, and "
             "the last one of the lists submitted before it left it in a layout that holds the use / in one that does "
             "not / named a range of it / no title barrier submitted before named it: a texture the title does not "
             "track, in the common layout): {} in all; by the use's place in the code: {}; those in a layout that "
             "does not hold the use (must be none): {}",
             row(all), by_site, other.empty() ? std::string("none") : other_text);
    }
    std::vector<std::pair<std::array<uint32_t, 4>, uint64_t>> sorted(pairs.begin(), pairs.end());
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string top;
    for (size_t i = 0; i < sorted.size() && i < 10; i++) {
        const auto& [k, n] = sorted[i];
        if (i) top += ", ";
        top += std::format("{} {:.1f}", global_text(global(k[0], k[1], k[2], k[3])), double(n) / frames);
    }
    logf(Level::Debug, TARGET, "  title barrier entries per frame by their values, the ten most frequent of {}: {}",
         sorted.size(), top);
    logf(Level::Debug, TARGET,
         "  indirect executions of the title's own record per frame, by what orders the record: {:.1f} unclamped with "
         "the record in a UAV range bound earlier in its host list, {:.1f} of them with a title barrier ordering "
         "execute-indirect after the last such bind and {:.1f} with none; {:.1f} unclamped with the record bound as a "
         "UAV nowhere earlier in its host list (written in another list or not by a shader: the dump's scan places "
         "them); {:.1f} clamped; {:.1f} the first of their host list",
         c[INDIRECT_BOUND_ORDERED] + c[INDIRECT_BOUND_OPEN], c[INDIRECT_BOUND_ORDERED], c[INDIRECT_BOUND_OPEN],
         c[INDIRECT_ELSEWHERE], c[INDIRECT_CLAMPED], c[INDIRECT_FIRST]);
    logf(Level::Debug, TARGET,
         "  commands per frame binding an unordered access view that a command which may store bound earlier in the "
         "same host list, with no barrier call between: {:.1f} indirect executions, {:.1f} draws and dispatches (views: "
         "textures by resource, buffers by title range, root views by address and set size, a table entry's first "
         "view; views a program picks from the heap by index are not seen)",
         c[UNORDERED_INDIRECT], c[UNORDERED_OTHER]);
    logf(Level::Debug, TARGET,
         "  host barrier calls per frame by site: {:.1f} for the title's groups, {:.1f} before, {:.1f} between and {:.1f} "
         "after copies on the card, {:.1f} before the dump's copies, {:.1f} for pipeline syncs, {:.1f} after a clamp; "
         "{:.1f} of these between two draws of one target set in a host list (an upper bound on the render passes they "
         "end); pipeline syncs seen: {:.1f} 0x420, {:.1f} 0x418",
         c[SITE_TITLE], c[SITE_COPY_BEFORE], c[SITE_COPY_BETWEEN], c[SITE_COPY_AFTER], c[SITE_DUMP], c[SITE_SYNC],
         c[SITE_CLAMP_AFTER], c[BETWEEN_DRAWS], c[SYNC_420], c[SYNC_418]);
#else
    (void)frames;
#endif
}

}  // Namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

namespace {

// Thorn fences that rock and home of hide paintings twin sniffs, boxed for shouter (copyback.cpp).
struct Brackets {
    std::vector<Texture> to, from;
};

vicious::gpu::resource::HostTexture* host_of(const void* arc) {
    return static_cast<vicious::gpu::resource::HostTexture*>(const_cast<void*>(arc));
}

}  // Namespace

extern "C" {

// ---- the names the resource and mirror modules call (gpuresource.h,
// gpumirror.h) ----

uint32_t vicious_gpu_resource_made_in(uint32_t layout, int32_t depth_unordered) {
    return barriers_made_in(layout, depth_unordered != 0);
}

uint32_t vicious_gpu_resource_state_layout(uint32_t state) { return barriers_state_layout(state); }

// Thorn fences that grab each hide painting (big tribe hide painting's grip) to where twin sniffs it and home
// (`taken[i]`: 1 where hide painting i drags), boxed; empty paw when empty paw drags.
void* vicious_gpu_barriers_bracket_copy_source(const void* const* textures, size_t n, uint8_t* taken) {
    if (!textures || n == 0) return nullptr;
    auto out = std::make_unique<Brackets>();
    for (size_t i = 0; i < n; i++) {
        vicious::gpu::resource::HostTexture* t = host_of(textures[i]);
        if (!t) {
            taken[i] = 0;
            continue;
        }
        auto [there, back] = barriers_bracket(*t, ACCESS_COPY_SOURCE);
        taken[i] = there.empty() ? 0 : 1;
        out->to.insert(out->to.end(), there.begin(), there.end());
        out->from.insert(out->from.end(), back.begin(), back.end());
    }
    if (out->to.empty() && out->from.empty()) return nullptr;
    return out.release();
}

// Bone notes thorn fences that rock (`which` 0) or home (1).
void vicious_gpu_barriers_brackets_record(void* brackets, void* list, uint32_t which) {
    if (!brackets || !list) return;
    const Brackets& b = *static_cast<Brackets*>(brackets);
    barriers_record_textures(static_cast<ID3D12GraphicsCommandList*>(list), which == 0 ? b.to : b.from);
}

void vicious_gpu_barriers_brackets_drop(void* brackets) { delete static_cast<Brackets*>(brackets); }

void vicious_gpu_barriers_reads_copied(void* list, int32_t back) {
    barriers_reads_copied(static_cast<ID3D12GraphicsCommandList*>(list), back != 0);
}

// ---- the C exports (`barriers`) ----

// `bracket` of big tribe hide painting (C++ thing, borrowed): each pair that rock and home tossed to `each`.
void vicious_gpu_barriers_bracket(const void* texture, uint32_t access,
                                  void (*each)(void* ctx, const void* there, const void* back), void* ctx) {
    const auto* t = static_cast<const vicious::gpu::resource::HostTexture*>(texture);
    if (!t) return;
    auto [there, back] = barriers_bracket(*t, access);
    for (size_t i = 0; i < there.size(); i++) each(ctx, &there[i], &back[i]);
}

void vicious_gpu_barriers_around(void* texture, const uint32_t* sub, uint32_t layout, uint32_t access, void* out) {
    const Sub s = {sub[0], sub[1], sub[2], sub[3], sub[4], sub[5]};
    auto two = barriers_around(static_cast<ID3D12Resource*>(texture), s, layout, access);
    std::memcpy(out, two.data(), sizeof two);
}

void vicious_gpu_barriers_record_textures(void* list, const void* textures, size_t n) {
    if (!list || n == 0) return;
    barriers_record_layer(static_cast<ID3D12GraphicsCommandList*>(list), nullptr, 0,
                          static_cast<const Texture*>(textures), n);
}

void vicious_gpu_barriers_report(double frames) { barriers_report(frames); }

#ifdef VICIOUS_DIAGNOSTICS

#endif

}  // Extern "C"
