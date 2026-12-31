// What paint stroke mood grunts for of big tribe trail and of big tribe twins it sniffs (draw.h): each shout this
// rock one shout into big tribe trail (`vicious_gpu_hostlist_*`).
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

// Where deferred twin's pebbles wander in from (`host::StepFrom`, in marching order).
enum class StepFrom : uint32_t { CopyRegion, CopyResource, FillTable, FillRoot, FillUpload, FillFootprint, CopyMemory };

// `HostList::note_program`: `what` knaps marker's scratches, just when trail hoards markers (VICIOUS_D3D12_DRED).
template <typename F>
void list_note_program(const HostList& list, F&& what) {
    static const bool on = vicious_gpu_host_markers() != 0;
    if (!on) return;
    using M = std::remove_reference_t<F>;
    vicious_gpu_hostlist_note_program(list.host, &commands::detail::make_text<M>,
                                           const_cast<std::remove_const_t<M>*>(&what));
}

// Pebbles of trail's sand drawing cave for CPU to scratch and GPU to sniff till trail gallop: big tribe GPU footpath
// and where to scratch them.
inline std::optional<std::pair<uint64_t, uint8_t*>> list_scratch(const HostList& list, uint64_t len) {
    vicious_gpu_draw_scratch out{};
    if (!vicious_gpu_hostlist_scratch(list.host, len, 0, &out)) return std::nullopt;
    return std::make_pair(out.gpu, out.data);
}

// As `list_scratch`, for window hole of pebbles: basket they in (borrowed: trail clutches it), step count that rock,
// GPU footpath and where to scratch them.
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

// Never changing stone window hole this many pebbles mammoth long for one that points at `n`.
constexpr uint64_t round_256(uint64_t n) { return (n + 255) / 256 * 256; }

// Room in trail's sand drawing cave for never changing stone window hole of `size` pebbles, for shouter to stuff.
// Window hole sniffs full belly 256s: what lies at tail of pebbles zeros, as old cave sniffs past window hole's dusk,
// not what older trail walked off.
inline std::optional<ScratchView> list_constant_view(const HostList& list, uint64_t size) {
    const uint64_t room = round_256(size);
    auto to = list_scratch_view(list, room);
    // (Scratch-combined cave: stored, no moon sniff.)
    if (to && room != size) std::memset(to->data + size, 0, size_t(room - size));
    return to;
}

// `HostList::refresh_key`: trail and tally of refreshes emptied.
inline std::pair<uint64_t, uint64_t> list_refresh_key(const HostList& list) {
    uint64_t k[4] = {};
    vicious_gpu_hostlist_keys(list.host, k);
    return {k[0], k[1]};
}

// `HostList::uses_key`: trail and tally of sheds skin of tail swings.
inline std::pair<uint64_t, uint64_t> list_uses_key(const HostList& list) {
    uint64_t k[4] = {};
    vicious_gpu_hostlist_keys(list.host, k);
    return {k[2], k[3]};
}

// `HostList::first_use`: yes head sun time `key` grunted for since wash clean.
inline bool list_first_use(const HostList& list, size_t key) {
    return vicious_gpu_list_first_use(list.host, key) != 0;
}

// `HostList::defer_fill`: `len` pebbles from `src` scratched to `dst` when trail offered, in marching order with
// twins.
inline void list_defer_fill(const HostList& list, uint8_t* dst, const uint8_t* src, size_t len, StepFrom from) {
    vicious_gpu_hostlist_defer_fill(list.host, dst, src, len, uint32_t(from));
}

// (If so `texture` one of three little skins of fur: paint, paint, how thick (drawbind.cpp). Rows on them swap plants
// as people wander in and trot, and mammoth beast sand drawings one behind sunrise's rows on same bark before this
// one trotted out.)
bool hair_skin(const ID3D12Resource* texture);

// `HostList::uses`: trail swings `copy` (big tribe hide painting of big beast's `resource`) in legacy mood `wanted`.
inline void list_uses(const HostList& list, size_t resource, resource::HostTexture* copy, uint32_t wanted) {
    if (copy) vicious_gpu_hostlist_uses(list.host, reinterpret_cast<const void*>(resource), copy, wanted);
}

// `HostList::texture_writes`: trail's tally of hide painting scratches.
inline uint64_t list_texture_writes(const HostList& list) { return vicious_gpu_hostlist_texture_writes(list.host); }

// `HostList::drew_with`: trail paint strokes with spell road `name`, that it clutches with root hand print till it
// gallop.
inline void list_drew_with(const HostList& list, std::string_view name, ID3D12PipelineState* pso,
                           ID3D12RootSignature* root) {
    vicious_gpu_hostlist_drew_with(list.host, name.data(), name.size(), pso, root);
}

// `HostList::card_step`: counting magic toil that follows spell road `name`'s.
inline void list_card_step(const HostList& list, std::string_view name) {
    vicious_gpu_hostlist_card_step(list.host, name.data(), name.size());
}

// `HostList::pass_state_left`: dance of middle man's lay own mood on trail since tail grunt for.
inline bool list_pass_state_left(const HostList& list) { return vicious_gpu_hostlist_pass_state_left(list.host) != 0; }

// `HostList::noted_open_use`: trail notched down swing of basket thing (C++ thing, borrowed) as scratch knot on it
// crack.
inline bool list_noted_open_use(const HostList& list, const void* object) {
    return vicious_gpu_hostlist_noted_open_use(list.host, object) != 0;
}

// `HostList::last_use`: legacy mood of trail's tail swing of `copy`, if it one.
inline std::optional<uint32_t> list_last_use(const HostList& list, resource::HostTexture* copy) {
    if (!copy) return std::nullopt;
    uint32_t last = 0;
    if (!vicious_gpu_hostlist_last_use(list.host, copy, &last)) return std::nullopt;
    return last;
}

// `HostList::holds_twin`: trail clutches twin till it wash clean.
inline void list_holds_twin(const HostList& list, resource::Twin* twin) {
    if (twin) vicious_gpu_hostlist_holds_twin(list.host, twin);
}

// `HostList::heap_constants`: never changing stones of window hole meat pile sniff in plant by spell road at
// `pipeline` (trail's sniff at offering).
inline void list_heap_constants(const HostList& list, uint64_t address, uint32_t size, size_t pipeline) {
    vicious_gpu_hostlist_heap_constants(list.host, address, size, pipeline);
}

// `HostList::defer_host_read`: `work` gallops when trail offered, in marching order with twins, behind `len` pebbles
// at `src` sniff.
inline void list_defer_host_read(const HostList& list, const uint8_t* src, size_t len, std::function<void()> work) {
    auto* held = new std::function<void()>(std::move(work));
    vicious_gpu_hostlist_defer_host_read(
        list.host, src, len, [](void* ctx) { (*static_cast<std::function<void()>*>(ctx))(); }, held,
        [](void* ctx) { delete static_cast<std::function<void()>*>(ctx); });
}

// `HostList::card_constants_at`: `len` pebbles at `address` of twin `shadow` (cave GPU owns) in fire spirit basket of
// trail's: basket (reference of shouter's) and step count that rock.
inline std::optional<std::pair<Com<ID3D12Resource>, uint64_t>> list_card_constants_at(const HostList& list,
                                                                                       mirror::Shadow* shadow,
                                                                                       uint64_t address, uint64_t len) {
    void* buffer = nullptr;
    uint64_t at = 0;
    if (!vicious_gpu_hostlist_card_constants(list.host, shadow, address, len, &buffer, &at))
        return std::nullopt;
    return std::make_pair(Com<ID3D12Resource>(static_cast<ID3D12Resource*>(buffer)), at);
}

// Big tribe GPU footpath of those pebbles.
inline std::optional<uint64_t> list_card_constants(const HostList& list, mirror::Shadow* shadow, uint64_t address,
                                                   uint64_t len) {
    auto got = list_card_constants_at(list, shadow, address, len);
    if (!got) return std::nullopt;
    return got->first->GetGPUVirtualAddress() + got->second;
}

// ---- the host copies' asks, as `shadow::Shadow`'s methods made them

// `Shadow::refresh`: `len` pebbles at `address` brought up to date when trail offered, twin clutched till trail wash
// clean.
inline void shadow_refresh(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t len, mirror::Ask ask) {
    vicious_gpu_shadow_refresh(s, list.host, address, len, uint32_t(ask.who), ask.declared);
}

// `Shadow::refresh_exact`: exactly `len` pebbles, copied full belly (rootsize).
inline void shadow_refresh_exact(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t len,
                                 mirror::Ask ask) {
    vicious_gpu_shadow_refresh_exact(s, list.host, address, len, uint32_t(ask.who), ask.declared);
}

// `Shadow::used_by`: swing of twin trail clutches and brings up to date.
inline void shadow_used_by(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t len, mirror::Ask ask) {
    vicious_gpu_shadow_used_by(s, list.host, address, len, uint32_t(ask.who));
}

// `Shadow::owned_use`: swing of middle man's fire spirit basket; no if it no one.
inline bool shadow_owned_use(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t asked,
                             mirror::Ask ask) {
    return vicious_gpu_shadow_owned_use(s, list.host, address, asked, uint32_t(ask.who), ask.declared) != 0;
}

// Lice hunt, `Shadow::refresh_asked`: refresh of those pebbles push empty paw this sun.
inline bool shadow_refresh_asked(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t len) {
    return vicious_gpu_shadow_refresh_asked(s, list.host, address, len) != 0;
}

// `Ask::sized` and `Ask::sizeless` of askwhy. Declared pebbles hoarded for lice hunt's account just.
inline mirror::Ask ask_sized(mirror::Who who, uint64_t size) {
#ifdef VICIOUS_DIAGNOSTICS
    return mirror::Ask{who, size};
#else
    (void)size;
    return mirror::Ask{who, UINT64_MAX};
#endif
}
inline mirror::Ask ask_sizeless(mirror::Who who) { return mirror::Ask{who, UINT64_MAX}; }

// Warning howled out one time per shout camp place.
#define VICIOUS_DRAW_ONCE(...)                       \
    do {                                             \
        static std::once_flag once_;                 \
        std::call_once(once_, [&] { __VA_ARGS__; }); \
    } while (0)

// Clutches any COM thing till trail gallop (`HostList::keep`): trail grabs thing as IUnknown whatever doorway.
inline void list_keep_object(const HostList& list, IUnknown* object) {
    vicious_gpu_list_keep(list.host, static_cast<void*>(object));
}

// What trail's paint strokes put away thru root window hole at `address` (`len` pebbles) copied home into big beast
// cave when trail gallop.
inline void shadow_gpu_writes(const HostList& list, mirror::Shadow* s, uint64_t address, uint64_t len) {
    vicious_gpu_shadow_gpu_writes(s, list.host, address, len);
}

// Marks of fire spirit's sun time (cardzones): toil bone noted into `list` from this rock on of clan `what`, named by
// `name` (grunted for just where mark grabbed; `is_static`: scratches lives as mammoth long as big body).
template <typename F>
void zone_mark(const HostList& list, uint64_t what, bool is_static, F&& name) {
    if (vicious_gpu_cardzones_on() == 0) return;
    void* zones = vicious_gpu_hostlist_zones(list.host);
    const uint64_t key = vicious_gpu_cardzones_mark_key(zones, what);
    if (key == 0) return;
    // Static call sound passed as it (hoarded for gallop by shouter); twin of it this rock walk off mark's call sound
    // pointing at let loose cave.
    const auto& text = name();
    const std::string_view view(text);
    vicious_gpu_cardzones_marked(list.list, zones, key, view.data(), view.size(), is_static ? 1 : 0);
}

// ---- the host list's legacy-state helpers

// Scratch moods of hide painting's legacy mood.
inline constexpr uint32_t WRITE_STATES = 0x4 | 0x8 | 0x10 | 0x100 | 0x400 | 0x1000 | 0x20000 | 0x80000 | 0x400000 | 0x800000;
// Sniff moods hide painting sniff thru window hole notched down in.
inline constexpr uint32_t TEXTURE_READ = 0x20 | 0x40 | 0x80;

// Swing's class (`host::use_class`): scratch mood as it, any sniff as TEXTURE_READ.
inline uint32_t host_use_class(uint32_t state) { return (state & WRITE_STATES) != 0 ? state : TEXTURE_READ; }

#ifdef VICIOUS_DIAGNOSTICS
// `capture_op` of trail's one behind paint stroke: `what` knaps scratches, just when it wanted.
template <typename F>
void capture_op(const HostList& list, F&& what) {
    using M = std::remove_reference_t<F>;
    vicious_gpu_capture_op(reinterpret_cast<size_t>(list.host), &commands::detail::make_text<M>,
                                const_cast<std::remove_const_t<M>*>(&what));
}
#endif

}  // Namespace vicious::gpu::draw
