// The title's barrier groups and the layer's own waits on host lists.
//
// The title records its orderings as barrier groups only (`BarrierX`,
// the list module's `barrier_groups`): PC `D3D12_BARRIER_GROUP`s of buffer and
// texture barriers, the values PC sync, access and layout constants.
// Each call goes to the host as one `Barrier` call: its buffer entries as
// global barriers, one per entry with its four values unchanged (those
// that order nothing on the host, SyncBefore or SyncAfter NONE, are
// dropped), and its texture entries as texture barriers on the host
// textures (Read::texture). A buffer barrier's resource has no host
// counterpart: a title buffer's bytes are served by whichever host buffer
// holds their address (its host copy, the shadow module's; the graphics
// heap's one buffer, the heap feed's; a piece's buffer, the pieces
// module's), so no one host resource stands for it. The layer's own waits
// become global barriers that name what follows them (Wait).
//
// Narrowed (Hydrogen phase 8.4c): of a call's buffer entries, one whose accesses before and after are reads and
// whose after names no read the before did not (SHADER_RESOURCE to
// SHADER_RESOURCE, say) orders no write and makes no new kind of read see
// one, so it is not passed: the card does not wait there. The entries kept
// then go as one global barrier, their syncs and accesses joined, where
// D3D12 takes the joined pair (and as one of any access where an entry
// already has any access). The title records about 800 calls a frame with
// about 1,500 buffer entries; each passed entry is a wait of the card's.
//
// Textures
//
// A title texture's host texture is in the layout the title's records
// state, subresource by subresource, at every point of the order in which
// the lists are submitted. The title makes that true by itself: it creates
// the texture with its initial layout (the host texture is made in it, the
// resource module's `hosted`, at its first use or at the first barrier
// that names it, so that none is recorded without it), records a barrier
// wherever a use needs another layout, and states a list's first use of a
// texture in a list of its own that it submits ahead. The layer changes no
// title texture's layout for a use that mirrors a title command (a draw's
// targets, a table's views, a copy, a clear, a resolve): the title
// recorded the layout each needs. A host texture named by enhanced
// barriers is named by no legacy `ResourceBarrier` (the specification
// allows the two on one texture only through the common state): a legacy
// transition of the title's is recorded as the texture barrier it stands
// for (barriers_title_transition), its other legacy barriers of a texture
// name no resource (the list module's `host_barrier`). The layer's own textures (a
// depth texture's twins, an object at a loaded handle, `HostTexture::rest`)
// keep legacy states, and an entry of the title's that names one is not
// passed.
//
// An entry is translated by itself, so the layout before one entry is the
// layout after the entry before it without the layer keeping any (side):
// - SHADER_RESOURCE becomes GENERIC_READ, and an access SHADER_RESOURCE in
//   a read layout also has COPY_SOURCE, its sync COPY: a texture the
//   title's shaders read is one the layer's copies read too (frame
//   generation's copies of the upscaler's inputs, a cast view's copy),
//   with no barrier of the layer's. A list cannot bracket such a read: it
//   does not know the layout a texture has at its start.
// - Layout 31, the back buffer handed to the display (state 22), becomes
//   the common layout with any access: the layer reads the frame from it
//   there (the host's present).
// - UNORDERED_ACCESS on a depth texture becomes the common layout with any
//   access. The host gives a depth texture no unordered access: the
//   shaders write its colour twin (`resource::Twin`), and the common layout
//   holds the reads and writes of the copies between the two, which stand
//   at these entries: behind one that enters the layout the depth texture
//   is copied to the twin, ahead of one that leaves it the twin to the
//   depth texture (Read::twins). The entry's sync and access are also
//   passed as a global barrier, which orders the twin's writes and reads:
//   the texture barrier does not name the twin.
// - Everything else, the subresource range and the flags, is the title's.
//
// What the layer records of its own on a title texture outside these: at a
// submission, ahead of or behind its lists (uploads, the copy back of
// written textures, the capture, the present), bracketed from and to the
// layout each subresource has there (barriers_bracket), which each list's
// entries are applied to when the list is submitted (the host list's
// `layouts_submitted`).
//
// An indirect record is ordered before its fetch by the title's barriers
// alone, passed through, wherever they stand on the one host queue, and by
// its waits for memory values, which need no barrier: the write a queue
// waits for ends its `ExecuteCommandLists` call (the host's `send_groups`),
// the waiter's list is sent after it, and D3D12 finishes and flushes a
// call's work at its completion (DirectX-Specs `D3D12EnhancedBarriers.md`).
// The layer orders only what it writes itself, the clamp's scratch
// (Wait::ClampAfter).
//
// With diagnostics each call and each wait of the layer's own is a line of
// the frame dump's ops file, and the diagnostics report counts them.

#include "gpu/commands/barriers.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <cctype>
#include <cstdlib>
#include <unordered_map>

#include "bridge/gpuhost.h"
#include "bridge/gpu.h"
#include "bridge/gpucommands.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpumem.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpuresource.h"
#include "core/looks.h"
#include "core/tally.h"
#include "gpu/commands/poolheap.h"

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::barriers";

// The sync bits the title's sync mapping gives (`gctx_state_code_to_barrier_sync`
// 0x144E3A780; the title's global barrier ORs pending ones): ALL,
// INDEX_INPUT, VERTEX_SHADING, PIXEL_SHADING, DEPTH_STENCIL, RENDER_TARGET,
// COMPUTE_SHADING, COPY, RESOLVE, EXECUTE_INDIRECT, ALL_SHADING.
constexpr uint32_t SYNC_IMAGE = 0x1 | 0x4 | 0x8 | 0x10 | 0x20 | 0x40 | 0x80 | 0x200 | 0x400 | 0x800 | 0x1000;
// The access bits its access mapping gives (`gctx_state_code_to_barrier_access`
// 0x144E3A820); NO_ACCESS only alone.
constexpr uint32_t ACCESS_IMAGE =
    0x1 | 0x2 | 0x4 | 0x8 | 0x10 | 0x20 | 0x40 | 0x80 | 0x200 | 0x400 | 0x800 | 0x1000 | 0x2000 | 0x10000;

// The accesses each texture layout allows, for the layouts no other
// contains (the specification's "Layout Access Compatibility", a direct
// queue's): COMMON (SHADER_RESOURCE, COPY_DEST, COPY_SOURCE,
// UNORDERED_ACCESS), GENERIC_READ (SHADER_RESOURCE, COPY_SOURCE,
// DEPTH_STENCIL_READ, RESOLVE_SOURCE, SHADING_RATE_SOURCE), RENDER_TARGET,
// DEPTH_STENCIL_WRITE (with DEPTH_STENCIL_READ), RESOLVE_DEST. The other
// access bits are a buffer's, which has no layout.
constexpr uint32_t LAYOUTS[5] = {0x80 | 0x400 | 0x800 | 0x10, 0x80 | 0x800 | 0x40 | 0x2000 | 0x10000, 0x8, 0x20 | 0x40,
                                 0x1000};

// The most groups a title call has (its batch holds 256), and records of
// one kind (1,024).
constexpr uint32_t MOST_GROUPS = 256;
constexpr uint32_t MOST_RECORDS = 1024;

constexpr uint32_t GROUP_TEXTURE = 1;
constexpr uint32_t GROUP_BUFFER = 2;

// `D3D12_BARRIER_GROUP` as the title builds it.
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

// `D3D12_TEXTURE_BARRIER`, with its `D3D12_BARRIER_SUBRESOURCE_RANGE`
// (first mip, mips, first slice, slices, first plane, planes).
struct TextureRecord {
    uint32_t sync[2];
    uint32_t access[2];
    uint32_t layout[2];
    size_t resource;
    uint32_t sub[6];
    uint32_t flags;
    uint32_t pad;
};
// A texture barrier's first mip level when it names every subresource.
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

// The host's reading of a console state for a texture: PC bits only, and
// none of the buffer-only ones the console allows on textures (vertex,
// constant and index buffer, stream out, indirect arguments, as in
// "generic read").
uint32_t texture_state(uint32_t state) {
    constexpr uint32_t BUFFER_ONLY = 0x1 | 0x2 | 0x100 | 0x200;
    return (state & 0x01ffffff) & ~BUFFER_ONLY;
}

// The title layouts in which the title writes a texture (target, unordered
// access, depth write, copy and resolve destination, the direct queue's of
// these): a list whose entry takes a texture to one names it as written
// for the order between the host queues (the host list's `stated`).
bool written_layout(uint32_t layout) {
    switch (layout) {
        case 2: case 3: case 4: case 8: case 10: case 20: case 23: return true;
        default: return false;
    }
}

// the same and the compute queue's two
bool paints(uint32_t layout) { return written_layout(layout) || layout == 26 || layout == 29; }

struct Side {
    uint32_t layout, access, sync;
};

uint32_t stages_taken(uint32_t sync, uint32_t access);

// One side of a title texture entry on the host: the layout, access and
// sync of the title's (the notes at the top say why each).
// `depth_unordered`: the texture is a depth texture the title also asks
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
        if (access != ACCESS_NO_ACCESS && (access & ACCESS_SHADER_RESOURCE) != 0) {
            access |= ACCESS_COPY_SOURCE;
            copied = true;
        }
    }
    // As D3D12 takes them: ALL names every stage, no other bit goes with it;
    // NONE goes with no access, and an access with no stage waits on ALL.
    if ((sync & SYNC_ALL) != 0) return {layout, access, SYNC_ALL};
    if (sync == SYNC_NONE) return {layout, access, access == ACCESS_NO_ACCESS ? SYNC_NONE : SYNC_ALL};
    return {layout, access, stages_taken(copied ? sync | SYNC_COPY : sync, access)};
}

// Whether a texture in host layout `layout` may be used with `access` (one
// of COPY_SOURCE, COPY_DEST, SHADER_RESOURCE) with no change of layout, by
// the specification's table of the accesses each layout is compatible
// with.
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

// Whether what follows a global barrier reads indirect arguments behind
// it: SyncAfter covers execute-indirect and AccessAfter names indirect
// arguments or any access (the test vkd3d-proton makes,
// `d3d12_barrier_invalidates_indirect_arguments`).
bool orders_indirect_after(const Global& g) {
    return (uint32_t(g.SyncAfter) & (SYNC_ALL | SYNC_EXECUTE_INDIRECT)) != 0 &&
           (uint32_t(g.AccessAfter) == ACCESS_COMMON || (uint32_t(g.AccessAfter) & ACCESS_INDIRECT_ARGUMENT) != 0);
}

// Whether D3D12 takes a global barrier's access pair. A global barrier
// changes no texture's layout, so it "may not be used in transitions that
// otherwise would require a layout change" (Microsoft's
// D3D12EnhancedBarriers.md, "Global Barriers"; the debug layer's id 1331,
// and the list does not close): the accesses a texture can be given,
// before and after together, must be ones a single layout allows (LAYOUTS;
// that this is the runtime's test is read from its two refusals,
// DEPTH_STENCIL_WRITE to SHADER_RESOURCE and the rule for COMMON, not from
// the specification). Any access before (COMMON) goes with any after
// alone, a depth write goes with the depth accesses only, and NO_ACCESS is
// no global barrier's.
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

// The read accesses: VERTEX_BUFFER, CONSTANT_BUFFER, INDEX_BUFFER,
// DEPTH_STENCIL_READ, SHADER_RESOURCE, INDIRECT_ARGUMENT, COPY_SOURCE,
// RESOLVE_SOURCE, RAYTRACING_ACCELERATION_STRUCTURE_READ,
// SHADING_RATE_SOURCE.
constexpr uint32_t ACCESS_READS = 0x1 | 0x2 | 0x4 | 0x40 | 0x80 | 0x200 | 0x800 | 0x2000 | 0x4000 | 0x10000;

// The single stages `sync` names: DRAW, ALL_SHADING and NON_PIXEL_SHADING
// spelled out, ALL every bit.
constexpr uint32_t stages(uint32_t sync) {
    constexpr uint32_t INDEX = 0x4, VERTEX = 0x8, PIXEL = 0x10, DEPTH = 0x20, RENDER = 0x40, COMPUTE = 0x80, RAYS = 0x100;
    if ((sync & SYNC_ALL) != 0) return ~0u;
    if ((sync & 0x2) != 0) sync |= INDEX | VERTEX | PIXEL | DEPTH | RENDER;
    if ((sync & SYNC_ALL_SHADING) != 0) sync |= 0x2000 | VERTEX | PIXEL | COMPUTE | RAYS;
    if ((sync & 0x2000) != 0) sync |= VERTEX | COMPUTE | RAYS;
    return sync;
}

// Whether every stage of `after` is one of `before`: a read there saw what
// the reads before saw.
constexpr bool same_stages(uint32_t before, uint32_t after) { return (stages(after) & ~stages(before)) == 0; }

// The accesses each stage can make, as D3D12 takes them (asked of the
// runtime itself, pair by pair).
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

// `sync` as D3D12 takes it with `access`: every stage named makes one of the
// accesses (any access goes with every stage but the clears'), or the list
// is lost at its close. A side with a stage that makes none waits on ALL,
// which goes with every access.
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

// Whether a global barrier orders no write and makes no new kind of read, or
// read of a new stage, see one: not passed (the notes at the top).
bool orders_reads_alone(const Global& g) {
    if (!same_stages(uint32_t(g.SyncBefore), uint32_t(g.SyncAfter))) return false;
    const uint32_t before = uint32_t(g.AccessBefore), after = uint32_t(g.AccessAfter);
    if (before == ACCESS_COMMON || after == ACCESS_COMMON) return false;
    if (before == ACCESS_NO_ACCESS || after == ACCESS_NO_ACCESS) return false;
    return ((before | after) & ~ACCESS_READS) == 0 && (after & ~before) == 0;
}

// Whether a global barrier's values are in the image of the title's
// mappings.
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
// hex; `zero` for none.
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
// Buffer entries by the object they name.
std::unordered_map<size_t, uint64_t> OBJECTS;

// What the title's barriers said of a texture a command of the title's
// uses (barriers_used). The last one in the same list: left the whole
// texture in a layout that holds the use; in one that does not; named a
// range of its subresources. With none in the list yet, the last one of
// the lists submitted before it (barriers_submitted), the same three. Or no
// barrier of the title's in a list submitted before named the texture.
enum Moved : size_t {
    Stated = 0,
    Other = 1,
    Ranged = 2,
    EarlierStated = 3,
    EarlierOther = 4,
    EarlierRanged = 5,
    Never = 6,
};
// The uses by their place in the code and Moved; those of Other and
// EarlierOther by the title's layout and the host state the use needs.
std::mutex MOVED_LOCK;
std::unordered_map<Site, std::array<uint64_t, 7>, SiteKey> MOVED;
std::unordered_map<std::pair<uint32_t, uint32_t>, uint64_t, PairKey> MOVED_OTHER;
// The textures a title barrier named in a list submitted so far, each with
// the layout the last one left the whole of it in (none: it named a
// range), in the order of submission. By the resource object's address:
// one made again at an address has what was said of the one before.
std::mutex NAMED_LOCK;
std::unordered_map<size_t, std::optional<uint32_t>> NAMED;

// The list's marks, taken anew when its number is not the list's now; the
// caller holds the lock.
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

// A host barrier call of site `site` was recorded into `list`.
void recorded(const HostList& list, size_t site) {
    barrier_stats::add(site, 1);
    if (!list.marks) return;
    std::unique_lock<std::mutex> held;
    Marks& m = marks_of(list, held);
    m.since_draw += 1;
    m.calls += 1;
}

// The host states a texture in layout `layout` (a `D3D12_BARRIER_LAYOUT`)
// may be used in, by the enhanced barriers specification's table of the
// accesses each layout is compatible with: shader reads 0x40 | 0x80, depth
// read 0x20 and write 0x10, render target 0x4, unordered access 0x8, copy
// destination 0x400 and source 0x800, resolve destination 0x1000 and
// source 0x2000; as the host has the title's layout (side). A layout not
// in the table holds none.
uint32_t layout_holds(uint32_t layout) {
    constexpr uint32_t SHADER = 0x40 | 0x80;
    switch (layout) {
        // COMMON; GENERIC_READ.
        case 0: return SHADER | 0x400 | 0x800;
        case 1: return SHADER | 0x800;
        // RENDER_TARGET, UNORDERED_ACCESS, DEPTH_STENCIL_WRITE and _READ,
        // SHADER_RESOURCE, COPY_SOURCE, COPY_DEST, RESOLVE_SOURCE and _DEST.
        case 2: return 0x4;
        case 3: return 0x8;
        case 4: return 0x10 | 0x20;
        case 5: return 0x20;
        // (GENERIC_READ on the host, side.)
        case 6: return SHADER | 0x800;
        case 7: return 0x800;
        case 8: return 0x400;
        case 9: return 0x2000;
        case 10: return 0x1000;
        // The back buffer handed to the display: the common layout on the
        // host (side).
        case 31: return SHADER | 0x400 | 0x800;
        // The direct queue's COMMON, GENERIC_READ, UNORDERED_ACCESS,
        // SHADER_RESOURCE, COPY_SOURCE, COPY_DEST.
        case 18: return SHADER | 0x400 | 0x800 | 0x8;
        case 19: return SHADER | 0x800 | 0x20 | 0x2000;
        case 20: return 0x8;
        case 21: return SHADER;
        case 22: return 0x800;
        case 23: return 0x400;
        default: return 0;
    }
}

// One use counted: `said`, the layout the title's last barrier left the
// whole texture in (none: it named a range), holds host state `wanted`,
// does not, or is none, as `classes`.
void count_move(size_t resource, std::string_view program, std::optional<uint32_t> said, uint32_t wanted, Site site,
                const std::array<Moved, 3>& classes) {
    // (The common state, no bit: held by the common layouts alone.)
    auto holds_use = [&](uint32_t layout) {
        return wanted == 0 ? layout == 0 || layout == 18 : (layout_holds(layout) & wanted) == wanted;
    };
    std::lock_guard g(MOVED_LOCK);
    Moved cls;
    if (said && holds_use(*said)) {
        cls = classes[0];
    } else if (said) {
        MOVED_OTHER[{*said, wanted}] += 1;
        // Each such texture and use named once, the first 24.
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

// Hydrogen phase 8.7i: textures the title discards. A texture entry from
// UNDEFINED with the discard flag says what the texture holds no longer
// matters; on the console the next reads of texels no pass wrote see zero,
// on the host the texture keeps whatever it held, and a pass that writes
// only part of it leaves old texels (8 x 8 blocks on car glass). Such a
// texture is set to zero bits there, unless woken_keeps, when the entry names every
// subresource, the layout after is not one a pass fills whole (render
// target, depth write, copy or resolve destination) and the texture is a
// single-sample colour 2D or 3D one: a render target of a format it can be
// drawn to as it is (not typeless) is cleared, mip by mip, on a direct list
// (a clear of compressed memory writes little, a copy writes every byte;
// the alias pool makes its textures render targets where it can for it);
// any other gets a copy of a zeroed texture of its description. A barrier to
// the entry's layout follows.

// Layouts a pass fills whole, or a copy or resolve does.
bool filled_whole(uint32_t layout) {
    return layout == LAYOUT_RENDER_TARGET || layout == LAYOUT_DEPTH_STENCIL_WRITE || layout == LAYOUT_COPY_DEST ||
           layout == LAYOUT_RESOLVE_DEST || layout == 23 || layout == 29;  // the direct and compute queues' COPY_DEST
}

// Whether a texture entry's range (index or first mip, mips, first slice,
// slices, first plane, planes) names every subresource of `d`.
bool covers_all(const uint32_t (&r)[6], const D3D12_RESOURCE_DESC& d) {
    if (r[1] == 0) return r[0] == UINT32_MAX || (r[0] == 0 && d.MipLevels <= 1 && d.DepthOrArraySize <= 1);
    const uint32_t slices = d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1u : uint32_t(d.DepthOrArraySize);
    return r[0] == 0 && r[1] >= std::max<uint32_t>(d.MipLevels, 1) && r[2] == 0 && r[3] >= slices && r[4] == 0 &&
           r[5] >= 1;
}

// A zeroed texture of description `d` (never written: read in COMMON by any
// list), made once per description; null past 128 MB of them or when the
// host refuses it.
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
    // A committed texture's memory starts zeroed (no CREATE_NOT_ZEROED).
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

// For a depth texture with a twin: whether the entry also needs a global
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

// A texture entry as it is recorded: false, not at all, where it reads before
// and after in one layout and no new stage reads after; the wait before a pure render-target or depth
// write narrowed to that stage.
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

// Whether a discarded texture of description `d` is cleared as a render
// target.
bool clears_as_target(const D3D12_RESOURCE_DESC& d) {
    if ((d.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) == 0 || d.SampleDesc.Count > 1) return false;
    return vicious_gpu_resource_format_renders(uint32_t(d.Format)) != 0;
}

// Clears every subresource of `copy` (of description `d`, in RENDER_TARGET)
// to zero through its render-target views, one per mip, made at its first
// clear and kept with it.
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
    // Entries kept, as global barriers, in the title's order; then joined
    // (merge).
    std::vector<Global> kept;
    // Entries dropped: SyncBefore NONE; SyncAfter NONE (SyncBefore not).
    uint32_t dropped[2] = {0, 0};
    // Whether a kept entry orders execute-indirect after it.
    bool orders_indirect = false;
    // Kept entries given the clamp's read; given any access (keep).
    uint32_t widened = 0;
    uint32_t any_access = 0;
    // The call's texture entries as they are recorded, in the title's order.
    std::vector<Texture> textures;
    // What each entry says of its texture to the list (the host list's
    // `stated`), recorded or not.
    std::vector<vicious_gpu_stated> says;
    // The entries that take a depth texture with a colour twin into
    // UNORDERED_ACCESS (`into`) or out of it, with the entry's subresource
    // range. The twin is given what the depth texture holds behind the first
    // kind, the depth texture what the twin holds ahead of the second (not
    // where the other layout is UNDEFINED: nothing is held).
    struct TwinCopy {
        bool into;
        const resource::HostTexture* depth;
        const resource::Twin* twin;
        Sub sub;
    };
    std::vector<TwinCopy> twins;
    // The entries that take a depth texture whose twin shares its memory into
    // the unordered access layout or out of it, whether a copy goes with them
    // or not.
    struct Turn {
        bool into;
        const resource::Twin* twin;
        Sub sub;
    };
    std::vector<Turn> turns;
    // Texture entries whose texture has no host texture (the host refused
    // it): not passed.
    uint32_t refused = 0;
    // Texture entries that went into the one before them (add).
    uint32_t joined = 0;
    // The entries of discarded textures to be zeroed: the place in
    // `textures`, the entry's own side after, the texture; then what zeroes
    // it (a clear if neither a source nor nothing).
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
    // What the call's texture entries that name a whole texture state of
    // its layout, one entry a texture in the title's order: the resource
    // and the layout its last entry goes to; and the textures of the
    // entries that name a range (stated).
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
        refused = 0;
        joined = 0;
        zeroes.clear();
#ifdef VICIOUS_DIAGNOSTICS
        told.clear();
        ranged_named.clear();
#endif
    }

    // One entry that orders something, as D3D12 takes it, unless it orders
    // only reads.
    void keep(Global g) {
        orders_indirect |= orders_indirect_after(g);
        // One that orders execute-indirect after it also orders the clamp's
        // read of the record, a compute shader's (indirect.cpp) that stands
        // between it and the fetch: SyncAfter EXECUTE_INDIRECT gets
        // COMPUTE_SHADING, AccessAfter INDIRECT_ARGUMENT gets
        // SHADER_RESOURCE. (vkd3d-proton's mapping of the two has both
        // already; D3D12 does not promise it.)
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
        // An access pair D3D12 refuses in a global barrier (global_takes: the
        // title states it of one buffer) keeps its syncs, which order, and
        // names any access before and after.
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

    // The kept entries as one global barrier: syncs and accesses joined,
    // where D3D12 takes the joined pair, or of any access where an entry
    // already has any access; left as they are otherwise.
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
        // ALL names every stage: no other bit goes with it.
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

    // Neighbouring texture entries that say the same of touching mips, slices
    // or planes of one texture, as one entry: the title names them one by one.
    // The entries' order stays, and one that is a boundary of its own (from
    // or to no layout or no access, half of a split barrier, with a flag)
    // joins none. (Before `zeroes` is filled: an entry it names is a
    // boundary.)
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
        // (A range of no mips is a subresource's number, or every one.)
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
        // (Whole mip runs that now touch along the slices join too.)
        while (textures.size() > 1 && joins(textures[textures.size() - 2], textures.back())) {
            textures.pop_back();
            joined++;
        }
    }

    // One entry of a group: kept, dropped, or made FULL.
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

    // One texture entry of a group, as a barrier on the texture's host
    // texture (made now if it is not: the notes at the top), with what it
    // says to the list and to the texture's twin.
    void texture(const TextureRecord& r) {
        // `VICIOUS_ALIAS_SHARE=verify|textures`: the checks (poolheap.cpp;
        // D3D12_TEXTURE_BARRIER_FLAG_DISCARD is 1).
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
        // A texture of the layer's own (an object at a loaded handle,
        // `HostTexture::rest`): its uses move it.
        if (copy->rest) return;
        const bool depth_unordered = resource::resource_depth_and_unordered(resource);
        // (20 and 26: the unordered layouts of one queue's own, which only the
        // plain one's rule for these textures covers.)
        if (depth_unordered && (r.layout[1] == 20 || r.layout[1] == 26)) [[unlikely]] {
            static core::Look OWN_LAYOUT;
            OWN_LAYOUT.seen(TARGET, "a depth texture shaders write enters a queue's own layout",
                            [&] { return std::format(" (layout {}, {})", r.layout[1], resource::resource_shape(resource)); });
        }
        const Side before = side(r.layout[0], r.access[0], r.sync[0], depth_unordered);
        const Side after = side(r.layout[1], r.access[1], r.sync[1], depth_unordered);
        const Sub sub = {r.sub[0], r.sub[1], r.sub[2], r.sub[3], r.sub[4], r.sub[5]};
        // nap between paint and look: same bytes after
        const uint64_t now = vicious_gpu_queue_frames.load(std::memory_order_relaxed);
        if (paints(r.layout[0]) || paints(r.layout[1])) copy->painted.store(now + 1, std::memory_order_relaxed);
        const bool keeps =
            woken_keeps(r.layout[0], r.layout[1], r.flags, copy->painted.load(std::memory_order_relaxed), now);
        if (made->twin) {
            // The shaders' unordered access is the twin's, a texture the
            // entry does not name: its sync and access also as a global
            // barrier, which orders the twin's writes and reads as the
            // entry orders the depth texture's, where the twin can be
            // touched; and no copy of contents a discard leaves undefined.
            if (twin_needs_global(r.layout, r.access, r.sync))
                take(global(r.sync[0], r.sync[1], r.access[0], r.access[1]));
            const uint32_t from = r.layout[0], to = r.layout[1];
            const bool into = to == LAYOUT_UNORDERED_ACCESS;
            if (made->twin->room && into != (from == LAYOUT_UNORDERED_ACCESS)) turns.push_back({into, made->twin.get(), sub});
            if ((r.flags & 1) == 0 && into != (from == LAYOUT_UNORDERED_ACCESS) && from != LAYOUT_UNDEFINED &&
                to != LAYOUT_UNDEFINED)
                twins.push_back({into, copy, made->twin.get(), sub});
        }
        // Memory of the pool taken into use by this texture: the title names
        // no wait, though the one that had it before may still be read or
        // drawn to by work of the same send. It waits for all earlier work.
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
        // The call names a texture again that waits for its zeros: they are
        // written behind this entry, or not at all where it leaves nothing
        // to read or names a part.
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
// first). A group of an unknown type or with a record count outside
// 1..=1024, a call of more than 256 groups, and an entry with a value
// outside the title's mappings, become FULL (counted).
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
                        // `VICIOUS_ALIAS_SHARE=verify|textures`: the checks (poolheap.cpp).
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
// `read`: each entry in the title's order, then what was kept, and what the
// host was given (`recorded`).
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

// Diagnostics: the layouts a title call states of its textures are kept
// for the list (Marks::stated), for barriers_used and barriers_submitted.
// (A texture a call names both whole and by a range counts as named by the
// range: the call's order between the two is not kept.)
void stated(const HostList& list, const Read& read) {
    if ((read.told.empty() && read.ranged_named.empty()) || !list.marks) return;
    std::unique_lock<std::mutex> held;
    Marks& m = marks_of(list, held);
    for (const auto& [resource, after] : read.told) m.stated[resource] = after;
    for (size_t resource : read.ranged_named) m.stated[resource] = std::nullopt;
}
#endif

// The sync bits only the graphics stages have.
constexpr uint32_t GRAPHICS_SYNC = D3D12_BARRIER_SYNC_DRAW | D3D12_BARRIER_SYNC_INDEX_INPUT |
                                   D3D12_BARRIER_SYNC_VERTEX_SHADING | D3D12_BARRIER_SYNC_PIXEL_SHADING |
                                   D3D12_BARRIER_SYNC_DEPTH_STENCIL | D3D12_BARRIER_SYNC_RENDER_TARGET |
                                   D3D12_BARRIER_SYNC_RESOLVE | D3D12_BARRIER_SYNC_ALL_SHADING |
                                   D3D12_BARRIER_SYNC_NON_PIXEL_SHADING;

// The access bits only the graphics stages have.
constexpr uint32_t GRAPHICS_ACCESS = D3D12_BARRIER_ACCESS_VERTEX_BUFFER | D3D12_BARRIER_ACCESS_INDEX_BUFFER |
                                     D3D12_BARRIER_ACCESS_RENDER_TARGET | D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE |
                                     D3D12_BARRIER_ACCESS_DEPTH_STENCIL_READ | D3D12_BARRIER_ACCESS_STREAM_OUTPUT |
                                     D3D12_BARRIER_ACCESS_RESOLVE_DEST | D3D12_BARRIER_ACCESS_RESOLVE_SOURCE |
                                     D3D12_BARRIER_ACCESS_SHADING_RATE_SOURCE;

constexpr size_t ILLEGAL_LAYOUT = 9, WIDENED = 12;

// A sync of a compute list: the graphics stages it names become the
// compute stage (a compute list runs no other shading), a draw all.
uint32_t compute_sync(uint32_t sync) {
    if ((sync & GRAPHICS_SYNC) == 0) return sync;
    vicious_gpu_queues_guard(WIDENED);
    if ((sync & D3D12_BARRIER_SYNC_DRAW) != 0) return D3D12_BARRIER_SYNC_ALL;
    return (sync & ~GRAPHICS_SYNC) | D3D12_BARRIER_SYNC_COMPUTE_SHADING;
}

// An access of a compute list: without what only the graphics stages
// access (no access is left as it is; nothing left, the layout's own).
uint32_t compute_access(uint32_t access) {
    if ((access & uint32_t(D3D12_BARRIER_ACCESS_NO_ACCESS)) != 0 || (access & GRAPHICS_ACCESS) == 0) return access;
    vicious_gpu_queues_guard(WIDENED);
    return access & ~GRAPHICS_ACCESS;
}

// Whether a compute list may name layout `layout`: the layouts both queue
// types have and the compute queue's own.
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

// One side of a texture entry as a compute list may name it. A layout of the
// direct queue's own becomes the compute queue's of the same use; one only
// graphics work has a use for (a target, depth, a resolve, a present) the
// common layout with nothing waited for there, as no work of a compute list
// touches the texture in it. False if the layout was not one it takes.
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

// `record` as it is given.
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
    // by the caller.
    list7->Barrier(count, groups);
    barriers_recorded++;
}

// One `Barrier` call of the global barriers `globals` and the texture
// barriers `textures` (not both empty), a group of each kind there is.
void record(ID3D12GraphicsCommandList7* list7, const Global* globals, size_t globals_n, const Texture* textures,
            size_t textures_n) {
    // `VICIOUS_COMPUTE_QUEUE=compute`: a compute list takes the compute
    // stage's syncs and accesses and the layouts both queue types have.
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

// A host list of the layer's as ID3D12GraphicsCommandList7 (the host
// device's lists have the interface, the host's `enhanced_barriers`).
resource::Com<ID3D12GraphicsCommandList7> list7_of(ID3D12GraphicsCommandList* list) {
    resource::Com<ID3D12GraphicsCommandList7> list7;
    const HRESULT hr = list->QueryInterface(IID_PPV_ARGS(list7.put()));
    if (FAILED(hr)) {
        const std::string text = std::format("a host list is no ID3D12GraphicsCommandList7 ({:#x})", uint32_t(hr));
        vicious_gpu_fail(text.data(), text.size());
    }
    return list7;
}

// The global barrier a wait of the layer's own is: from the accesses that
// may have written what follows reads, to the access that follows.
// - After the clamp: its compute writes before; the fetch after.
// - Before a copy (buffers alone): what may have written there before,
//   shaders and copies (no list of ours clears a buffer, and targets and
//   resolves write textures), and what may still read what the copy writes,
//   as indices or an indirect record too; the copy after.
// - Between the two copies through a list buffer: the first copy's read of
//   a range the second writes.
// - After a copy: its writes before; anything after.
// - Before the dump's copies: anything before; the copies after.
//
// A global barrier whose access before is any (COMMON) has any after:
// D3D12 refuses another (the list does not close; vkd3d-proton takes it),
// so such a wait names what follows by its sync.
//
// Each names its accesses: one of any access costs the card about 0.7 us
// more than one that says which.
constexpr uint32_t SYNC_INDEX_INPUT = 0x4;
constexpr uint32_t ACCESS_VERTEX_BUFFER = 0x1, ACCESS_CONSTANT_BUFFER = 0x2, ACCESS_INDEX_BUFFER = 0x4;
// Every access a buffer can be given on a list.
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
        // Around the copy of constants out of a card copy into the list's
        // own buffer: shaders' writes before; after it the constants are
        // read, and shaders may write the copy again.
        case Wait::ConstantsBefore:
            return global(SYNC_ALL_SHADING, SYNC_COPY, ACCESS_UNORDERED_ACCESS, ACCESS_COPY_SOURCE);
        case Wait::ConstantsAfter:
            return global(SYNC_COPY, SYNC_ALL_SHADING, ACCESS_COPY_DEST | ACCESS_COPY_SOURCE,
                          ACCESS_CONSTANT_BUFFER | ACCESS_SHADER_RESOURCE | ACCESS_UNORDERED_ACCESS);
        // After the window cull: its compute writes before; any access after
        // (its list and counts are read by shaders and as indirect arguments).
        case Wait::WindowCull: return global(SYNC_COMPUTE_SHADING, SYNC_ALL, ACCESS_UNORDERED_ACCESS, ACCESS_BUFFERS);
        // After the brightness counts are cleared: the counting adds to them.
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
        // (counted with the clamp's waits, the other wait after a dispatch)
        case Wait::WindowCull:
        case Wait::CountsCleared: return barrier_stats::SITE_CLAMP_AFTER;
    }
    return barrier_stats::SITE_COPY_AFTER;
}
#endif

}  // namespace

// ---- the layouts ----

uint32_t barriers_made_in(uint32_t layout, bool depth_unordered) {
    const uint32_t l = side(layout, ACCESS_COMMON, SYNC_ALL, depth_unordered).layout;
    // (A texture the title creates in no layout, a member of its alias
    // pool, in the common one: the first barrier that names it leaves
    // UNDEFINED, which any layout may be left as.)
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
            // Several read states together: with the depth read, the
            // direct queue's (every host queue is one), which holds it.
            return (s & 0x20) != 0 ? LAYOUT_DIRECT_GENERIC_READ : LAYOUT_GENERIC_READ;
    }
}

// ---- the layer's own barriers on host textures ----

// At a submission (ahead of or behind its lists: the layouts the texture
// has are those of the lists submitted, `HostTexture::layouts`). One in no
// layout (the title's last barrier left it UNDEFINED) is taken from and
// back to UNDEFINED with no access, as the specification asks.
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
    // (UNDEFINED holds no access, and is left and entered with no sync.)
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

void barriers_all_written(ID3D12GraphicsCommandList* list) {
    if (barriers_sync_on(list)) return;
    D3D12_RESOURCE_BARRIER uav{};
    uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    list->ResourceBarrier(1, &uav);
}

#ifdef VICIOUS_DIAGNOSTICS
// (Not told apart: a depth view that writes the stencil plane alone, which
// has the depth plane in a read layout; a depth view that writes no plane
// and is not sampled, whose layout, DEPTH_STENCIL_READ, does not hold the
// copy's read.)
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
        // (Not the dump's draw's number for what follows.)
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
// (Water carried from big pot to small pot and back. Did anybody drink or spit in between? Count.)
// By list: how many compute programs it has run so far (each may store), and
// that number when each depth texture's range was last given to its twin.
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
// A depth texture's range goes to its twin (`into`) or comes back from it.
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
}  // namespace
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
    // The list holds each texture it is told of (its own count).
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
    twin_copy(false);
    // Discarded textures to zero: their entries go to the layout of a clear
    // or a copy (the list was told the entry's own layout above).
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
        // to the entry's own side.)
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
            // (In order, and never past the one read.)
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

// A legacy transition of the title's (`ResourceBarrier`) of title texture
// `resource` from state `before` to `after`, of one subresource or all
// (UINT32_MAX): the texture barrier between the layouts the specification
// gives the two states, with every access either holds, recorded as a
// title entry is (barriers_title_groups). A title texture is driven by
// enhanced barriers alone.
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

// The title's wait for earlier work (pipeline sync 0x420) on `list`: a
// global barrier ALL / COMMON to ALL / COMMON.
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

// A command of the title's in `list` uses title texture `resource` in a way
// that needs host state `wanted` (the legacy state of the use: a target, a
// depth target read or written, a shader's read or unordered access, a
// copy's or resolve's side), at `at` in the code. Counted by what the
// title's own barriers said of the texture (Moved): the layer records no
// layout change for the use, so the layout the title states must hold it.
// With a barrier of the texture in the list already, by that; else when
// the list is submitted (barriers_submitted), by the barriers of the lists
// submitted before it: the title states a list's first use of a texture in
// a list of its own, recorded when the lists are submitted and submitted
// ahead of them (`gctx_barrier_record_transition`'s first uses).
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

// `list` is submitted, in the title's order. Its uses of textures no
// barrier of its own had named (barriers_used) are counted by what the
// lists submitted before it said, and what its own barriers say is kept for
// the lists after it (NAMED).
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

// A barrier call of no site above was recorded into `list` (the title's
// legacy barriers): for barriers_epochs only.
void barriers_other_barrier(const HostList& list) {
    if (!list.marks) return;
    std::unique_lock<std::mutex> held;
    marks_of(list, held).calls += 1;
}

// A title barrier call with an entry ordering execute-indirect after it, or
// a sync 0x420, was recorded into `list`: for barriers_epochs.
void barriers_title_ordered_indirect(const HostList& list) {
    if (!list.marks) return;
    std::unique_lock<std::mutex> held;
    marks_of(list, held).ordering += 1;
}

// The barrier calls of any kind recorded into `list` so far, and the
// title's calls ordering execute-indirect (Marks): what the draw state's
// count of unordered views compares.
std::pair<uint64_t, uint64_t> barriers_epochs(const HostList& list) {
    if (!list.marks) return {0, 0};
    std::unique_lock<std::mutex> held;
    Marks& m = marks_of(list, held);
    return {m.calls, m.ordering};
}

// A draw into the target set `targets` (a key of its handles) is recorded
// into `list`: the barrier calls recorded since the list's last draw into
// the same set are counted (each may end a render pass that the draws
// could have shared).
void barriers_drawn(const HostList& list, uint64_t targets) {
    if (!list.marks) return;
    std::unique_lock<std::mutex> held;
    Marks& m = marks_of(list, held);
    if (m.targets == targets) barrier_stats::add(barrier_stats::BETWEEN_DRAWS, m.since_draw);
    m.targets = targets;
    m.since_draw = 0;
}

// An indirect execution of the title's record, `first` of its host list.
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

// A command binding an unordered access view that a command which may
// store bound earlier in its host list, with no barrier call between
// (`indirect`: an indirect execution), counted.
void barriers_unordered(bool indirect) {
    barrier_stats::add(indirect ? barrier_stats::UNORDERED_INDIRECT : barrier_stats::UNORDERED_OTHER, 1);
}

// A pipeline sync of the title's: vt+0x418 (`cache`, a cache write-back or
// invalidate) or vt+0x420 (a wait for earlier work), counted and noted.
void barriers_sync_seen(const HostList& list, bool cache, uint32_t flags, uint32_t control, std::string_view did) {
    barrier_stats::add(cache ? barrier_stats::SYNC_418 : barrier_stats::SYNC_420, 1);
    list.note_op([&] {
        return std::format("pipeline sync {} flags {:#x} control {:#x}: {}",
                           cache ? "0x418 (caches)" : "0x420 (wait for earlier work)", flags, control, did);
    });
}
#endif

// The barrier lines of the diagnostics report, per frame.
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

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

namespace {

// The barriers there and back of the textures a copy reads, boxed for the
// caller (copyback.cpp).
struct Brackets {
    std::vector<Texture> to, from;
};

vicious::gpu::resource::HostTexture* host_of(const void* arc) {
    return static_cast<vicious::gpu::resource::HostTexture*>(const_cast<void*>(arc));
}

}  // namespace

extern "C" {

// ---- the names the resource and mirror modules call (gpuresource.h,
// gpumirror.h) ----

uint32_t vicious_gpu_resource_made_in(uint32_t layout, int32_t depth_unordered) {
    return barriers_made_in(layout, depth_unordered != 0);
}

uint32_t vicious_gpu_resource_state_layout(uint32_t state) { return barriers_state_layout(state); }

// The barriers that take each texture (a host texture's handle) to
// where a copy reads it and back (`taken[i]`: 1 where texture i moves),
// boxed; null when none moves.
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

// Records the barriers there (`which` 0) or back (1).
void vicious_gpu_barriers_brackets_record(void* brackets, void* list, uint32_t which) {
    if (!brackets || !list) return;
    const Brackets& b = *static_cast<Brackets*>(brackets);
    barriers_record_textures(static_cast<ID3D12GraphicsCommandList*>(list), which == 0 ? b.to : b.from);
}

void vicious_gpu_barriers_brackets_drop(void* brackets) { delete static_cast<Brackets*>(brackets); }

// ---- the C exports (`barriers`) ----

// `bracket` of a host texture (the C++ object, borrowed): each pair there
// and back given to `each`.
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

}  // extern "C"
