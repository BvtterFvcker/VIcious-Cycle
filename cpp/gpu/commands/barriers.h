// Big beast's thorn fence packs and middle man's own squats on big tribe trails (barriers.cpp: what each, and why).
#pragma once

#include "gpu/commands/commands.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu {

// Transition thorn fence of `resource` (borrowed) from `before` to `after`.
inline D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                                         D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    b.Transition.pResource = resource;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    return b;
}

}  // Namespace vicious::gpu

namespace vicious::gpu::commands {

// D3D12_BARRIER_SYNC seeds.
constexpr uint32_t SYNC_NONE = 0, SYNC_ALL = 0x1, SYNC_DEPTH_STENCIL = 0x20, SYNC_COMPUTE_SHADING = 0x80,
                   SYNC_COPY = 0x200, SYNC_EXECUTE_INDIRECT = 0x800, SYNC_ALL_SHADING = 0x1000;
// D3D12_BARRIER_ACCESS seeds.
constexpr uint32_t ACCESS_COMMON = 0, ACCESS_UNORDERED_ACCESS = 0x10, ACCESS_DEPTH_STENCIL_WRITE = 0x20,
                   ACCESS_SHADER_RESOURCE = 0x80, ACCESS_INDIRECT_ARGUMENT = 0x200, ACCESS_COPY_DEST = 0x400,
                   ACCESS_COPY_SOURCE = 0x800, ACCESS_NO_ACCESS = 0x80000000u;
// D3D12_BARRIER_LAYOUT values; 31 is the console's for a back buffer handed
// To big wall.
constexpr uint32_t LAYOUT_UNDEFINED = UINT32_MAX, LAYOUT_COMMON = 0, LAYOUT_GENERIC_READ = 1,
                   LAYOUT_RENDER_TARGET = 2, LAYOUT_UNORDERED_ACCESS = 3, LAYOUT_DEPTH_STENCIL_WRITE = 4,
                   LAYOUT_DEPTH_STENCIL_READ = 5, LAYOUT_SHADER_RESOURCE = 6, LAYOUT_COPY_SOURCE = 7,
                   LAYOUT_COPY_DEST = 8, LAYOUT_RESOLVE_SOURCE = 9, LAYOUT_RESOLVE_DEST = 10,
                   LAYOUT_SHADING_RATE_SOURCE = 11, LAYOUT_DIRECT_GENERIC_READ = 19, LAYOUT_DISPLAYED = 31;

// Global thorn fence and hide painting thorn fence on big tribe hide painting (borrowed: whoever bone notes thorn
// fence clutches hide painting). Hide painting thorn fence's stretch notch with no mip tally (each subresource for
// UINT32_MAX), or head mip, mips, head slice, slices, head flat ground, flat grounds; feathers 1 for discard.
using Global = D3D12_GLOBAL_BARRIER;
using Texture = D3D12_TEXTURE_BARRIER;
using Sub = std::array<uint32_t, 6>;
static_assert(sizeof(Global) == 16 && sizeof(Texture) == 64);

// Each subresource of hide painting, as thorn fence's stretch.
inline constexpr Sub WHOLE = {UINT32_MAX, 0, 0, 0, 0, 0};

// What pack of no smell tribe or carving with berry out of cave big beast's mappings becomes: all bones before, all
// bones behind.
inline constexpr Global FULL = {D3D12_BARRIER_SYNC(SYNC_ALL), D3D12_BARRIER_SYNC(SYNC_ALL),
                                D3D12_BARRIER_ACCESS(ACCESS_COMMON), D3D12_BARRIER_ACCESS(ACCESS_COMMON)};

inline Texture texture_barrier(const uint32_t (&sync)[2], const uint32_t (&access)[2], const uint32_t (&layout)[2],
                               ID3D12Resource* resource, const Sub& sub, uint32_t flags) {
    Texture t{};
    t.SyncBefore = D3D12_BARRIER_SYNC(sync[0]);
    t.SyncAfter = D3D12_BARRIER_SYNC(sync[1]);
    t.AccessBefore = D3D12_BARRIER_ACCESS(access[0]);
    t.AccessAfter = D3D12_BARRIER_ACCESS(access[1]);
    t.LayoutBefore = D3D12_BARRIER_LAYOUT(layout[0]);
    t.LayoutAfter = D3D12_BARRIER_LAYOUT(layout[1]);
    t.pResource = resource;
    t.Subresources = {sub[0], sub[1], sub[2], sub[3], sub[4], sub[5]};
    t.Flags = D3D12_TEXTURE_BARRIER_FLAGS(flags);
    return t;
}

// Squint-just way of lyings. Nobody paints in that rock
constexpr bool read_only_layout(uint32_t layout) {
    switch (layout) {
        case 1: case 5: case 6: case 7: case 9: case 19: case 21: case 22: case 25: case 27: case 28: return true;
        default: return false;
    }
}

// Slept, woken just to squinted at, painted this sunrise or one before: grey paint point, no wash. `painted`: sunrise
// + 1, 0 no moon
constexpr bool woken_keeps(uint32_t from, uint32_t to, uint32_t flags, uint64_t painted, uint64_t now) {
    return from == LAYOUT_UNDEFINED && (flags & 1) != 0 && painted != 0 && now <= painted && read_only_layout(to);
}

// Way of lying big beast hide painting's big tribe hide painting knapped in for way of lying big beast knaps it with.
uint32_t barriers_made_in(uint32_t layout, bool depth_unordered);
// Legacy hide mood big beast knaps hide painting in, as way of lying enhanced thorn fences specification tosses hide
// painting knapped in it.
uint32_t barriers_state_layout(uint32_t state);
// Hide painting thorn fences that grab big tribe hide painting `texture` to way of lying in that trail of middle
// man's swing it with `access` (ACCESS_COPY_SOURCE, ACCESS_COPY_DEST or ACCESS_SHADER_RESOURCE), and those that grab
// it home.
std::pair<std::vector<Texture>, std::vector<Texture>> barriers_bracket(const resource::HostTexture& texture,
                                                                       uint32_t access);
// Two thorn fences that grab subresources `sub` of `texture` from `layout` to way of lying of `access` and home.
std::array<Texture, 2> barriers_around(ID3D12Resource* texture, const Sub& sub, uint32_t layout, uint32_t access);
// Thorn fences that grab full belly of farness hide painting from common way of lying to DEPTH_STENCIL_WRITE and
// home.
std::array<Texture, 2> barriers_depth_written(ID3D12Resource* texture);
// Thorn fence on each subresource of `texture`, hide painting of middle man's.
Texture barriers_layer_whole(ID3D12Resource* texture, const uint32_t (&sync)[2], const uint32_t (&access)[2],
                             const uint32_t (&layout)[2], uint32_t flags);
// One `Barrier` call of `globals` and `textures` into `list`, a list of the
// Middle man's own (empty paw for empty paw).
void barriers_record_layer(ID3D12GraphicsCommandList* list, const Global* globals, size_t globals_n,
                           const Texture* textures, size_t textures_n);
inline void barriers_record_textures(ID3D12GraphicsCommandList* list, const std::vector<Texture>& textures) {
    barriers_record_layer(list, nullptr, 0, textures.data(), textures.size());
}
// Big beast's squat for earlier toil as barriers_sync_wait bone notes it, into `list`, trail of ours; no if trail no
// ID3D12GraphicsCommandList7.
bool barriers_sync_on(ID3D12GraphicsCommandList* list);
// (Before carrying stones off or in: only those who scratch on stones lay hands down, only carriers wait. Rest of
// tribe goes on. `into`: new stones come in, so who still looks at old ones is waited for too.)
void barriers_before_copies(ID3D12GraphicsCommandList* list, bool into);
// Behind carrying stones in: carriers first, then whole tribe.
void barriers_behind_copies(ID3D12GraphicsCommandList* list);
// Ahead of laying stones side by side, and betwixt that and one who fetches by what it found.
void barriers_before_compare(ID3D12GraphicsCommandList* list);
void barriers_behind_compare(ID3D12GraphicsCommandList* list);
// Around our own twin of painting big beast left for its spells to look at: ahead of it, and `back` behind it.
void barriers_reads_copied(ID3D12GraphicsCommandList* list, bool back);
// Thorn fence shouts this hunter bone noted, in tallys no other hunter.
inline thread_local uint64_t barriers_recorded = uint64_t(GetCurrentThreadId()) << 32;

#ifdef VICIOUS_DIAGNOSTICS
// Spell road this hunter tying, for barriers_used.
inline thread_local const std::string* barriers_program = nullptr;
// If so it walks off farness throw mark's pebbles as they.
inline thread_local bool barriers_keeps_depth = false;
// Two thorn fences around twin out of head subresource of big beast hide painting `texture` where elder word of big
// beast's in trail just swung it with legacy mood `last`; empty paw where way of lying clutches twin's sniff.
std::optional<std::array<Texture, 2>> barriers_read_first(ID3D12Resource* texture, uint32_t last, bool depth);

// Swing of big beast hide painting in code: bark scroll (static scratches of shouter's) and scratch.
struct Site {
    std::string_view file;
    uint32_t line = 0;
    bool operator==(const Site&) const = default;
};
// What barriers.cpp hoards of big tribe trail's paint strokes and thorn fence shouts, for trail numbered `id`:
// grabbed anew when tally no trail's this sun.
struct Marks {
    std::mutex lock;
    uint64_t id = 0;
    // Bone key of throw mark lay of trail's tail paint stroke, and thorn fence shouts bone noted since.
    uint64_t targets = 0;
    uint32_t since_draw = 0;
    // Thorn fence shouts of any clan bone noted into trail.
    uint64_t calls = 0;
    // Big beast's thorn fence shouts ordering execute-indirect behind them, and syncs 0x420.
    uint64_t ordering = 0;
    // Way of lying big beast's thorn fences in this trail tail stated of each hide painting they named: of full belly
    // hide painting, or empty paw where tail carving named stretch of subresources.
    std::unordered_map<size_t, std::optional<uint32_t>> stated;
    // Swings in this trail of hide paintings no thorn fence of trail named: hide painting, big tribe mood swing
    // hungers for and swing's plant.
    std::vector<std::tuple<size_t, uint32_t, Site, std::string>> pending;
};

void barriers_used(const HostList& list, size_t resource, uint32_t wanted, Site at);
void barriers_submitted(const HostList& list);
std::pair<uint64_t, uint64_t> barriers_epochs(const HostList& list);
void barriers_drawn(const HostList& list, uint64_t targets);
// What marching orders bone note of indirect execution of big-beast own bone note on big tribe: unclamped and tied
// earlier in trail (ordered by big beast thorn fence behind tie, or not), tied nowhere earlier, clamped.
enum class Execution : uint32_t { BoundOrdered = 0, BoundOpen = 1, Elsewhere = 2, Clamped = 3 };
void barriers_execution(Execution e, bool first);
void barriers_unordered(bool indirect);

// Tallys of lice hunt smoke sign.
namespace barrier_stats {
constexpr size_t CALLS = 0, BUFFER_ENTRIES = 1, TEXTURE_ENTRIES = 2, PASSED = 3, DROPPED_BEFORE = 4,
                 DROPPED_AFTER = 5, EMPTY_CALLS = 6, UNKNOWN_GROUPS = 7, UNKNOWN_VALUES = 8,
                 CALLS_ORDERING_INDIRECT = 9, INDIRECT_FIRST = 10, INDIRECT_BOUND_ORDERED = 11,
                 INDIRECT_BOUND_OPEN = 12, INDIRECT_ELSEWHERE = 13, INDIRECT_CLAMPED = 14, SITE_TITLE = 15,
                 SITE_COPY_BEFORE = 16, SITE_COPY_BETWEEN = 17, SITE_COPY_AFTER = 18, SITE_DUMP = 19,
                 SITE_SYNC = 20, BETWEEN_DRAWS = 21, SYNC_418 = 22, SYNC_420 = 23, SITE_CLAMP_AFTER = 24,
                 UNORDERED_INDIRECT = 25, UNORDERED_OTHER = 26, ANY_ACCESS = 27, TEXTURES_PASSED = 28,
                 TEXTURES_REFUSED = 29, BRACKETS = 30, TWINS_IN = 31, TWINS_OUT = 32, TWINS_NOT = 33,
                 NARROW_READS = 34, NARROW_MERGED = 35, STAGES_WIDENED = 36, TEXTURES_JOINED = 37, COUNTERS = 38;
void add(size_t c, uint64_t n);
}  // Namespace barrier_stats
#endif

}  // Namespace vicious::gpu::commands
