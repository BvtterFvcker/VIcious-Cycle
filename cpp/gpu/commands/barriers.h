// The title's barrier groups and the layer's own waits on host lists
// (barriers.cpp: what each does, and why).
#pragma once

#include "gpu/commands/commands.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::commands {

// D3D12_BARRIER_SYNC bits.
constexpr uint32_t SYNC_NONE = 0, SYNC_ALL = 0x1, SYNC_DEPTH_STENCIL = 0x20, SYNC_COMPUTE_SHADING = 0x80,
                   SYNC_COPY = 0x200, SYNC_EXECUTE_INDIRECT = 0x800, SYNC_ALL_SHADING = 0x1000;
// D3D12_BARRIER_ACCESS bits.
constexpr uint32_t ACCESS_COMMON = 0, ACCESS_UNORDERED_ACCESS = 0x10, ACCESS_DEPTH_STENCIL_WRITE = 0x20,
                   ACCESS_SHADER_RESOURCE = 0x80, ACCESS_INDIRECT_ARGUMENT = 0x200, ACCESS_COPY_DEST = 0x400,
                   ACCESS_COPY_SOURCE = 0x800, ACCESS_NO_ACCESS = 0x80000000u;
// D3D12_BARRIER_LAYOUT values; 31 is the console's for a back buffer handed
// to the display.
constexpr uint32_t LAYOUT_UNDEFINED = UINT32_MAX, LAYOUT_COMMON = 0, LAYOUT_GENERIC_READ = 1,
                   LAYOUT_RENDER_TARGET = 2, LAYOUT_UNORDERED_ACCESS = 3, LAYOUT_DEPTH_STENCIL_WRITE = 4,
                   LAYOUT_DEPTH_STENCIL_READ = 5, LAYOUT_SHADER_RESOURCE = 6, LAYOUT_COPY_SOURCE = 7,
                   LAYOUT_COPY_DEST = 8, LAYOUT_RESOLVE_SOURCE = 9, LAYOUT_RESOLVE_DEST = 10,
                   LAYOUT_SHADING_RATE_SOURCE = 11, LAYOUT_DIRECT_GENERIC_READ = 19, LAYOUT_DISPLAYED = 31;

// A global barrier and a texture barrier on a host texture (borrowed:
// whoever records the barrier holds the texture). A texture barrier's
// range is an index with no mip count (every subresource for UINT32_MAX),
// or first mip, mips, first slice, slices, first plane, planes; its flags
// 1 for discard.
using Global = D3D12_GLOBAL_BARRIER;
using Texture = D3D12_TEXTURE_BARRIER;
using Sub = std::array<uint32_t, 6>;
static_assert(sizeof(Global) == 16 && sizeof(Texture) == 64);

// Every subresource of a texture, as a barrier's range.
inline constexpr Sub WHOLE = {UINT32_MAX, 0, 0, 0, 0, 0};

// What a group of an unknown type or an entry with a value outside the
// title's mappings becomes: everything before, everything after.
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

// look-only layouts. nobody paints in there
constexpr bool read_only_layout(uint32_t layout) {
    switch (layout) {
        case 1: case 5: case 6: case 7: case 9: case 19: case 21: case 22: case 25: case 27: case 28: return true;
        default: return false;
    }
}

// slept, woken just to be looked at, painted this frame or the one before:
// old paint is the point, no wash. `painted`: frame + 1, 0 never
constexpr bool woken_keeps(uint32_t from, uint32_t to, uint32_t flags, uint64_t painted, uint64_t now) {
    return from == LAYOUT_UNDEFINED && (flags & 1) != 0 && painted != 0 && now <= painted && read_only_layout(to);
}

// The layout a title texture's host texture is made in for the layout the
// title creates it with.
uint32_t barriers_made_in(uint32_t layout, bool depth_unordered);
// A legacy resource state the title creates a texture in, as the layout
// the enhanced barriers specification gives a texture created in it.
uint32_t barriers_state_layout(uint32_t state);
// The texture barriers that take host texture `texture` to a layout in
// which a list of the layer's may use it with `access` (ACCESS_COPY_SOURCE,
// ACCESS_COPY_DEST or ACCESS_SHADER_RESOURCE), and those that take it back.
std::pair<std::vector<Texture>, std::vector<Texture>> barriers_bracket(const resource::HostTexture& texture,
                                                                       uint32_t access);
// The two barriers that take the subresources `sub` of `texture` from
// `layout` to the layout of `access` and back.
std::array<Texture, 2> barriers_around(ID3D12Resource* texture, const Sub& sub, uint32_t layout, uint32_t access);
// The barriers that take the whole of a depth texture from the common
// layout to DEPTH_STENCIL_WRITE and back.
std::array<Texture, 2> barriers_depth_written(ID3D12Resource* texture);
// A barrier on every subresource of `texture`, a texture of the layer's.
Texture barriers_layer_whole(ID3D12Resource* texture, const uint32_t (&sync)[2], const uint32_t (&access)[2],
                             const uint32_t (&layout)[2], uint32_t flags);
// One `Barrier` call of `globals` and `textures` into `list`, a list of the
// layer's own (nothing for none).
void barriers_record_layer(ID3D12GraphicsCommandList* list, const Global* globals, size_t globals_n,
                           const Texture* textures, size_t textures_n);
inline void barriers_record_textures(ID3D12GraphicsCommandList* list, const std::vector<Texture>& textures) {
    barriers_record_layer(list, nullptr, 0, textures.data(), textures.size());
}
// The title's wait for earlier work as barriers_sync_wait records it, into
// `list`, a list of ours; false if the list has no ID3D12GraphicsCommandList7.
bool barriers_sync_on(ID3D12GraphicsCommandList* list);
// What shaders and copies wrote before is done before anything after, a copy
// too (a barrier of unordered accesses alone holds back only shaders): the
// wait above, and on a list without it that barrier.
void barriers_all_written(ID3D12GraphicsCommandList* list);
// The barrier calls this thread recorded, in numbers no other thread has.
inline thread_local uint64_t barriers_recorded = uint64_t(GetCurrentThreadId()) << 32;

#ifdef VICIOUS_DIAGNOSTICS
// The pipeline this thread is binding, for barriers_used.
inline thread_local const std::string* barriers_program = nullptr;
// Whether it leaves the depth target's bytes as they are.
inline thread_local bool barriers_keeps_depth = false;
// The two barriers around a copy out of the first subresource of title
// texture `texture` where a command of the title's in the list just used it
// with legacy state `last`; none where the layout holds the copy's read.
std::optional<std::array<Texture, 2>> barriers_read_first(ID3D12Resource* texture, uint32_t last, bool depth);

// A use of a title texture in the code: the file (a static text of the
// caller's) and the line.
struct Site {
    std::string_view file;
    uint32_t line = 0;
    bool operator==(const Site&) const = default;
};
// What barriers.cpp keeps of a host list's draws and barrier calls, for the
// list numbered `id`: taken anew when the number is not the list's now.
struct Marks {
    std::mutex lock;
    uint64_t id = 0;
    // A key of the target set of the list's last draw, and the barrier
    // calls recorded since.
    uint64_t targets = 0;
    uint32_t since_draw = 0;
    // Barrier calls of any kind recorded into the list.
    uint64_t calls = 0;
    // The title's barrier calls ordering execute-indirect after them, and
    // its syncs 0x420.
    uint64_t ordering = 0;
    // The layout the title's barriers in this list last stated of each
    // texture they named: of the whole texture, or none where its last
    // entry named a range of subresources.
    std::unordered_map<size_t, std::optional<uint32_t>> stated;
    // The uses in this list of textures no barrier of the list had named:
    // its texture, the host state the use needs and the use's place.
    std::vector<std::tuple<size_t, uint32_t, Site, std::string>> pending;
};

void barriers_used(const HostList& list, size_t resource, uint32_t wanted, Site at);
void barriers_submitted(const HostList& list);
std::pair<uint64_t, uint64_t> barriers_epochs(const HostList& list);
void barriers_drawn(const HostList& list, uint64_t targets);
// What orders the record of an indirect execution of the title's own
// record on the host: unclamped and bound earlier in its list (ordered by
// a title barrier after the bind, or not), bound nowhere earlier, clamped.
enum class Execution : uint32_t { BoundOrdered = 0, BoundOpen = 1, Elsewhere = 2, Clamped = 3 };
void barriers_execution(Execution e, bool first);
void barriers_unordered(bool indirect);

// The counters of the diagnostics report.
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
}  // namespace barrier_stats
#endif

}  // namespace vicious::gpu::commands
