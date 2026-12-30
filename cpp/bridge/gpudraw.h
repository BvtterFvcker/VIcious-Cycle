/* The draw state (cpp\gpu\draw\): its C exports, and the host list calls
 * it makes. */
#ifndef VICIOUS_BRIDGE_GPUDRAW_H
#define VICIOUS_BRIDGE_GPUDRAW_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#include <atomic>
#endif

#include "bridge/gpulist.h"
#include "bridge/gpumirror.h"
#include "bridge/gpumem.h"

#ifdef __cplusplus
extern "C" {
/* What Ray Reconstruction is told of the surfaces (draw/rayguides.cpp): their
   colours, how much they mirror, the way they face with their roughness, how
   far away what they mirror is; the camera, and how many frames old it is.
   1 when there is one for this size; each guide comes with a reference. */
struct vicious_gpu_ray_guides {
    void* guides[4];
    float world_to_view[16];
    float view_to_picture[16];
    uint64_t age;
    int32_t exact;
};
/* Whether the title's mirrored rays are raw now (app/refllists.cpp). */
void vicious_gpu_ray_guides_raw(int32_t on);
/* Where the title keeps the two records of the view it draws with (0: not known). */
void vicious_gpu_ray_guides_views(uintptr_t one, uintptr_t other);
int32_t vicious_gpu_ray_guides_get(const uint32_t render[2], const float jitter[2], struct vicious_gpu_ray_guides* out);
#endif

/* ---- the host list (cpp\gpu\host\, `HostList`) ---- */

/* Scratch bytes of a host list: the buffer (borrowed, with `view` only), the
 * offset there, the host GPU address, where the CPU writes them. */
typedef struct vicious_gpu_draw_scratch {
    void* buffer;
    uint64_t offset;
    uint64_t gpu;
    uint8_t* data;
} vicious_gpu_draw_scratch;

#ifdef VICIOUS_DIAGNOSTICS
/* gpu/diag/cutcheck.h: this thread's draws are kept under `group`, 1 or 2; 0:
 * no more. `report` says how the two differ. */
void vicious_gpu_draw_cut_group(int32_t group);
void vicious_gpu_draw_cut_report(void);
#endif
/* Whether host lists keep markers (VICIOUS_D3D12_DRED). */
int32_t vicious_gpu_host_markers(void);
/* `HostList::note_program`: `make` makes the text. */
void vicious_gpu_hostlist_note_program(const void* list, vicious_gpu_text_maker make, void* ctx);
/* `HostList::scratch` (`view` 0) or `scratch_view`; 0: none. */
int32_t vicious_gpu_hostlist_scratch(const void* list, uint64_t len, int32_t view, vicious_gpu_draw_scratch* out);
/* `refresh_key` (out[0], out[1]) and `uses_key` (out[2], out[3]). */
void vicious_gpu_hostlist_keys(const void* list, uint64_t* out);
/* `HostList::defer_fill`, `from` a `StepFrom` by its order. */
void vicious_gpu_hostlist_defer_fill(const void* list, uint8_t* dst, const uint8_t* src, size_t len,
                                          uint32_t from);
uint64_t vicious_gpu_hostlist_texture_writes(const void* list);
void vicious_gpu_hostlist_drew_with(const void* list, const char* name, size_t len, void* pso, void* root);
void vicious_gpu_hostlist_card_step(const void* list, const char* name, size_t len);
int32_t vicious_gpu_hostlist_pass_state_left(const void* list);
/* `HostList::noted_open_use` of the buffer object (the C++ object, borrowed). */
int32_t vicious_gpu_hostlist_noted_open_use(const void* list, const void* object);
void vicious_gpu_hostlist_heap_constants(const void* list, uint64_t address, uint32_t size, size_t pipeline);
/* `HostList::defer_host_read`: `work(ctx)` at the submission; `drop(ctx)` when
 * the list lets it go. */
void vicious_gpu_hostlist_defer_host_read(const void* list, const uint8_t* src, size_t len,
                                               void (*work)(void* ctx), void* ctx, void (*drop)(void* ctx));

/* ---- other modules the draw state calls ---- */

/* host: the host's render target view at slot `slot` of this thread's
 * views for `resource` (null: a typed null view) with `desc` (a
 * D3D12_RENDER_TARGET_VIEW_DESC, or null); the depth view of `resource` with
 * `desc` (a D3D12_DEPTH_STENCIL_VIEW_DESC, or null). `list`: the host list
 * it is recorded into (its number), for which it is kept. The handle's `ptr`. */
uint64_t vicious_gpu_host_rtv(uint32_t slot, void* resource, const void* desc, uint64_t list);
uint64_t vicious_gpu_host_dsv(void* resource, const void* desc, uint64_t list);
/* cardzones.cpp: `own(list, name)` of the layer's own work, by `which`. */
#define VICIOUS_DRAW_ZONE_START 0u
void vicious_gpu_draw_zone_own(const void* list, uint32_t which);
/* capture.cpp (diagnostics): `capture_note_target` of a title resource
 * (`capture_op` is gpupipeline.h's vicious_gpu_capture_op). */
void vicious_gpu_capture_note_target(const void* resource);

/* host: a host list's marks of the card's time (`HostList::zones`). */
void* vicious_gpu_hostlist_zones(const void* list);
/* host: what the log needs after the device was removed. */
void vicious_gpu_host_log_removal_context(void);
/* cpp\gpu\rt\ (rtmemory.cpp, rtmap.cpp): a listed program bound with its walks; a program that walks the
 * console's structures, which nothing builds; a stage's structures picked
 * from the view heap kept for the list (0: the dispatch is dropped); the host
 * top level of structure view `k` (`has_title`: `title` its title address)
 * and its instance array (0: none); the positions' pool and the sites'
 * counters (0: not made). */
void vicious_gpu_rt_walks_bound(const char* hash, size_t len);
void vicious_gpu_rt_walks_unbuilt(const char* hash, size_t len);
int32_t vicious_gpu_rt_heap_structures(const void* list, const char* hash, size_t len);
int32_t vicious_gpu_rt_structure(const void* list, int32_t has_title, uint64_t title, const char* hash, size_t len,
                                 uint32_t k, uint64_t* gpu, uint64_t* array);
int32_t vicious_gpu_rt_pool(uint64_t* gpu);
/* Before a submission's lists, behind its tile mappings: the empty top levels
 * built at the places saved for views bound before their first build go to
 * the graphics queue, and the compute queue waits for them (both
 * ID3D12CommandQueue*). */
void vicious_gpu_rt_places_send(void* graphics_queue, void* compute_queue);
int32_t vicious_gpu_rt_counters(uint64_t* gpu);

/* regions: the kinds of refusals (`regions::Refused`, in its order). */
#define VICIOUS_DRAW_REFUSED_RECTS 0u
#define VICIOUS_DRAW_REFUSED_CONSTANTS 3u

/* ---- the draw state (cpp\gpu\draw\drawexports.cpp): `state` is a draw
 * state; `list` the host list the title list records into (borrowed). ---- */
void vicious_gpu_draw_host_compute_lost(void* state);
void vicious_gpu_draw_after_foreign(void* state, const vicious_gpu_host_list* list);
/* The module's counters and lines. */
uint64_t vicious_gpu_draw_drawn(void);
uint64_t vicious_gpu_draw_dispatched(void);
uint64_t vicious_gpu_draw_take_dropped(void);
uint64_t vicious_gpu_draw_dropped_now(void);
/* Diagnostics builds only. `take_frame` gives each line of the frame's
 * listing to `sink`. */
void vicious_gpu_draw_window_report(double frames);
void vicious_gpu_draw_input_report(double frames);
void vicious_gpu_draw_take_frame(vicious_gpu_text_sink sink, void* ctx);
void vicious_gpu_draw_quad_variant_translated(int32_t first, int32_t stores);
void vicious_gpu_draw_quad_variant_made(int32_t stage);
/* The programs of the mirror's light (mirrorlight.cpp), made at the start. */
void vicious_gpu_draw_mirror_programs(void);
/* The program of the moving shadows' pass (softshadow.cpp), made at the start. */
void vicious_gpu_draw_shadow_programs(void);
/* The calling thread runs a render phase the frame waits on (1) or no
 * longer (0): while the last heap pass is at most a frame old, it leaves the
 * frame's pass to another thread's list. */
void vicious_gpu_draw_defer_heap_pass(int32_t on);
#ifdef __cplusplus
/* The heap pass's counters, read with no call (draw.h's HEAP_*). */
extern std::atomic<uint64_t> vicious_gpu_draw_heap_buffer_passes;
extern std::atomic<uint64_t> vicious_gpu_draw_heap_buffer_micros;
extern std::atomic<uint64_t> vicious_gpu_draw_heap_pass_views[2];
extern std::atomic<uint64_t> vicious_gpu_draw_heap_pass_why[5];
extern std::atomic<uint64_t> vicious_gpu_draw_heap_sweep_found[5];
extern std::atomic<uint64_t> vicious_gpu_draw_heap_views_elsewhere;
#endif

#ifdef __cplusplus
}
#endif

#endif
