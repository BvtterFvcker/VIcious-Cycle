// What the draw state asks of its host list and of the host copies it reads
// (draw.h): each call here is one call into the host list
// (`vicious_gpu_hostlist_*`).
#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "bridge/gpuhost.h"
#include "bridge/gpudraw.h"
#include "bridge/gpupipeline.h"
#include "gpu/commands/commands.h"
#include "gpu/mirror/shadow.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::draw {

using commands::HostList;
using resource::Com;

// Where a deferred copy's bytes come from (`host::StepFrom`, in its
// order).
enum class StepFrom : uint32_t { CopyRegion, CopyResource, FillTable, FillRoot, FillUpload, FillFootprint, CopyMemory };

// `HostList::note_program`: `what` makes the marker's text, only when the
// list keeps markers (VICIOUS_D3D12_DRED).
template <typename F>
void list_note_program(const HostList& list, F&& what) {
    static const bool on = vicious_gpu_host_markers() != 0;
    if (!on) return;
    using M = std::remove_reference_t<F>;
    vicious_gpu_hostlist_note_program(list.host, &commands::detail::make_text<M>,
                                           const_cast<std::remove_const_t<M>*>(&what));
}

// Bytes of the list's scratch memory for the CPU to write and the GPU to read
// until the list has run: the host GPU address and where to write them.
inline std::optional<std::pair<uint64_t, uint8_t*>> list_scratch(const HostList& list, uint64_t len) {
    vicious_gpu_draw_scratch out{};
    if (!vicious_gpu_hostlist_scratch(list.host, len, 0, &out)) return std::nullopt;
    return std::make_pair(out.gpu, out.data);
}

// As `list_scratch`, for a view of the bytes: the buffer they are in
// (borrowed: the list holds it), the offset there, the GPU address and where
// to write them.
struct ScratchView {
    ID3D12Resource* buffer = nullptr;
    uint64_t offset = 0;
    uint64_t gpu = 0;
    uint8_t* data = nullptr;
};
inline std::optional<ScratchView> list_scratch_view(const HostList& list, uint64_t len) {
    vicious_gpu_draw_scratch out{};
    if (!vicious_gpu_hostlist_scratch(list.host, len, 1, &out)) return std::nullopt;
    return ScratchView{static_cast<ID3D12Resource*>(out.buffer), out.offset, out.gpu, out.data};
}

// A constant view is this many bytes long for one that shows `n`.
constexpr uint64_t round_256(uint64_t n) { return (n + 255) / 256 * 256; }

// Room in the list's scratch memory for a constant view of `size` bytes, for
// the caller to fill. The view reads whole 256s: what lies behind the bytes is
// zeros, as the console reads past a view's end, not what an older list left.
inline std::optional<ScratchView> list_constant_view(const HostList& list, uint64_t size) {
    const uint64_t room = round_256(size);
    auto to = list_scratch_view(list, room);
    // (Write-combined memory: stored, never read.)
    if (to && room != size) std::memset(to->data + size, 0, size_t(room - size));
    return to;
}

// `HostList::refresh_key`: the list and the count of its refreshes emptied.
inline std::pair<uint64_t, uint64_t> list_refresh_key(const HostList& list) {
    uint64_t k[4] = {};
    vicious_gpu_hostlist_keys(list.host, k);
    return {k[0], k[1]};
}

// `HostList::uses_key`: the list and the count of changes of its last uses.
inline std::pair<uint64_t, uint64_t> list_uses_key(const HostList& list) {
    uint64_t k[4] = {};
    vicious_gpu_hostlist_keys(list.host, k);
    return {k[2], k[3]};
}

// `HostList::first_use`: true the first time `key` is asked since the reset.
inline bool list_first_use(const HostList& list, size_t key) {
    return vicious_gpu_list_first_use(list.host, key) != 0;
}

// `HostList::defer_fill`: `len` bytes from `src` written to `dst` when the
// list is submitted, in order with its copies.
inline void list_defer_fill(const HostList& list, uint8_t* dst, const uint8_t* src, size_t len, StepFrom from) {
    vicious_gpu_hostlist_defer_fill(list.host, dst, src, len, uint32_t(from));
}

// Whether `texture` is one of the two small textures of hair colours, as the last hair resolve named
// them (drawbind.cpp). Their rows change places as people come and go, and the title writes a frame's
// rows into the same buffer before the frame ahead is submitted.
bool hair_colours(const ID3D12Resource* texture);

// `HostList::uses`: the list uses `copy` (the host texture of the title's
// `resource`) in the legacy state `wanted`; false if the state is not legal
// for the texture.
inline bool list_uses(const HostList& list, size_t resource, resource::HostTexture* copy, uint32_t wanted) {
    if (!copy) return false;
    return vicious_gpu_hostlist_uses(list.host, reinterpret_cast<const void*>(resource), copy, wanted) != 0;
}

// `HostList::texture_writes`: the list's count of texture writes.
inline uint64_t list_texture_writes(const HostList& list) { return vicious_gpu_hostlist_texture_writes(list.host); }

// `HostList::drew_with`: the list draws with the pipeline `name`, which it
// holds with its root signature until it has run.
inline void list_drew_with(const HostList& list, std::string_view name, ID3D12PipelineState* pso,
                           ID3D12RootSignature* root) {
    vicious_gpu_hostlist_drew_with(list.host, name.data(), name.size(), pso, root);
}

// `HostList::card_step`: the compute work that follows is the pipeline `name`'s.
inline void list_card_step(const HostList& list, std::string_view name) {
    vicious_gpu_hostlist_card_step(list.host, name.data(), name.size());
}

// `HostList::pass_state_left`: a pass of the layer's set its own state on the
// list since the last ask.
inline bool list_pass_state_left(const HostList& list) { return vicious_gpu_hostlist_pass_state_left(list.host) != 0; }

// `HostList::noted_open_use`: the list noted its use of the buffer object
// (the C++ object, borrowed) while a write lock on it was open.
inline bool list_noted_open_use(const HostList& list, const void* object) {
    return vicious_gpu_hostlist_noted_open_use(list.host, object) != 0;
}

// `HostList::last_use`: the legacy state of the list's last use of `copy`, if
// it has one.
inline std::optional<uint32_t> list_last_use(const HostList& list, resource::HostTexture* copy) {
    if (!copy) return std::nullopt;
    uint32_t last = 0;
    if (!vicious_gpu_hostlist_last_use(list.host, copy, &last)) return std::nullopt;
    return last;
}

// `HostList::holds_twin`: the list holds the twin until it is reset.
inline void list_holds_twin(const HostList& list, resource::Twin* twin) {
    if (twin) vicious_gpu_hostlist_holds_twin(list.host, twin);
}

// `HostList::heap_constants`: constants of the view heap read in place by the
// pipeline at `pipeline` (the list's check at submission).
inline void list_heap_constants(const HostList& list, uint64_t address, uint32_t size, size_t pipeline) {
    vicious_gpu_hostlist_heap_constants(list.host, address, size, pipeline);
}

// `HostList::defer_host_read`: `work` runs when the list is submitted, in
// order with its copies, after `len` bytes at `src` are read.
inline void list_defer_host_read(const HostList& list, const uint8_t* src, size_t len, std::function<void()> work) {
    auto* held = new std::function<void()>(std::move(work));
    vicious_gpu_hostlist_defer_host_read(
        list.host, src, len, [](void* ctx) { (*static_cast<std::function<void()>*>(ctx))(); }, held,
        [](void* ctx) { delete static_cast<std::function<void()>*>(ctx); });
}

// `HostList::card_constants_at`: `len` bytes at `address` of the copy
// `shadow` (memory the GPU owns) in a card buffer of the list's: the buffer
// (a reference of the caller's) and the offset there.
inline std::optional<std::pair<Com<ID3D12Resource>, uint64_t>> list_card_constants_at(const HostList& list,
                                                                                       mirror::Shadow* shadow,
                                                                                       uint64_t address, uint64_t len) {
    void* buffer = nullptr;
    uint64_t at = 0;
    if (!vicious_gpu_hostlist_card_constants(list.host, shadow, address, len, &buffer, &at))
        return std::nullopt;
    return std::make_pair(Com<ID3D12Resource>(static_cast<ID3D12Resource*>(buffer)), at);
}

// The host GPU address of those bytes.
inline std::optional<uint64_t> list_card_constants(const HostList& list, mirror::Shadow* shadow, uint64_t address,
                                                   uint64_t len) {
    auto got = list_card_constants_at(list, shadow, address, len);
    if (!got) return std::nullopt;
    return got->first->GetGPUVirtualAddress() + got->second;
}

// ---- the host copies' asks, as `shadow::Shadow`'s methods made them

// `Shadow::refresh`: `len` bytes at `address` brought up to date when the
// list is submitted, the copy held until the list is reset.
inline void shadow_refresh(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t len, mirror::Ask ask) {
    vicious_gpu_shadow_refresh(s, list.host, address, len, uint32_t(ask.who), ask.declared);
}

// `Shadow::refresh_exact`: exactly `len` bytes, copied whole (rootsize).
inline void shadow_refresh_exact(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t len,
                                 mirror::Ask ask) {
    vicious_gpu_shadow_refresh_exact(s, list.host, address, len, uint32_t(ask.who), ask.declared);
}

// `Shadow::used_by`: a use of the copy the list holds and brings up to date.
inline void shadow_used_by(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t len, mirror::Ask ask) {
    vicious_gpu_shadow_used_by(s, list.host, address, len, uint32_t(ask.who));
}

// `Shadow::owned_use`: a use of the layer's card buffer; false if it is not
// one.
inline bool shadow_owned_use(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t asked,
                             mirror::Ask ask) {
    return vicious_gpu_shadow_owned_use(s, list.host, address, asked, uint32_t(ask.who), ask.declared) != 0;
}

// Diagnostics, `Shadow::refresh_asked`: a refresh of those bytes would push
// nothing now.
inline bool shadow_refresh_asked(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t len) {
    return vicious_gpu_shadow_refresh_asked(s, list.host, address, len) != 0;
}

// `Ask::sized` and `Ask::sizeless` of askwhy.
// The declared bytes are kept for the diagnostics' account only.
inline mirror::Ask ask_sized(mirror::Who who, uint64_t size) {
#ifdef VICIOUS_DIAGNOSTICS
    return mirror::Ask{who, size};
#else
    (void)size;
    return mirror::Ask{who, UINT64_MAX};
#endif
}
inline mirror::Ask ask_sizeless(mirror::Who who) { return mirror::Ask{who, UINT64_MAX}; }

// A warning said once per call site.
#define VICIOUS_DRAW_ONCE(...)                       \
    do {                                             \
        static std::once_flag once_;                 \
        std::call_once(once_, [&] { __VA_ARGS__; }); \
    } while (0)

// Holds any COM object until the list has run (`HostList::keep`): the list
// takes the object as IUnknown whatever its interface.
inline void list_keep_object(const HostList& list, IUnknown* object) {
    vicious_gpu_list_keep(list.host, static_cast<void*>(object));
}

// What the list's draws store through a root view at `address` (`len`
// bytes) is copied back into title memory when the list has run.
inline void shadow_gpu_writes(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t len) {
    vicious_gpu_shadow_gpu_writes(s, list.host, address, len);
}

// The marks of the card's time (cardzones): the work recorded into
// `list` from here on is of the kind `what`, named by `name` (asked only
// where a mark is taken; `is_static`: its text lives as long as the
// process).
template <typename F>
void zone_mark(const HostList& list, uint64_t what, bool is_static, F&& name) {
    if (vicious_gpu_cardzones_on() == 0) return;
    void* zones = vicious_gpu_hostlist_zones(list.host);
    const uint64_t key = vicious_gpu_cardzones_mark_key(zones, what);
    if (key == 0) return;
    // A static name is passed as it is (kept for the run by the caller); a
    // copy of it here would leave the mark's name pointing at freed memory.
    const auto& text = name();
    const std::string_view view(text);
    vicious_gpu_cardzones_marked(list.list, zones, key, view.data(), view.size(), is_static ? 1 : 0);
}

// ---- the host list's legacy-state helpers

// The write states of a texture's legacy state.
inline constexpr uint32_t WRITE_STATES = 0x4 | 0x8 | 0x10 | 0x100 | 0x400 | 0x1000 | 0x20000 | 0x80000 | 0x400000 | 0x800000;
// The read states a texture read through a view is noted in.
inline constexpr uint32_t TEXTURE_READ = 0x20 | 0x40 | 0x80;

// A use's class (`host::use_class`): a write state as it is, any read
// as TEXTURE_READ.
inline uint32_t host_use_class(uint32_t state) { return (state & WRITE_STATES) != 0 ? state : TEXTURE_READ; }

// `state` without the bits a host texture's flags `flags` forbid
// (`host::legal_for`): the console lets the title name states its own
// resources allow (unordered access on a depth target, whose host copy
// cannot have both).
inline uint32_t host_legal_for(uint32_t flags, uint32_t state) {
    // (flag, set or clear forbids, state bits): render target, unordered
    // access, depth, denied shader resource.
    struct Forbidden {
        uint32_t flag;
        bool deny;
        uint32_t bits;
    };
    constexpr Forbidden FORBIDDEN[4] = {{0x1, false, 0x4}, {0x4, false, 0x8}, {0x2, false, 0x10 | 0x20}, {0x8, true, 0x40 | 0x80}};
    for (const auto& f : FORBIDDEN)
        if (((flags & f.flag) != 0) == f.deny) state &= ~f.bits;
    return state;
}

#ifdef VICIOUS_DIAGNOSTICS
// `capture_op` of the list's next draw: `what` makes the text, only when it
// is wanted.
template <typename F>
void capture_op(const HostList& list, F&& what) {
    using M = std::remove_reference_t<F>;
    vicious_gpu_capture_op(reinterpret_cast<size_t>(list.host), &commands::detail::make_text<M>,
                                const_cast<std::remove_const_t<M>*>(&what));
}
#endif

}  // namespace vicious::gpu::draw
