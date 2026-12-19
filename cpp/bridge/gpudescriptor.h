/* The descriptors' C side (cpp\gpu\descriptor\: descriptor, tableslots,
 * tablefill, slotfree, host, stage, drawstat): the C structs the layer's
 * libraries share, the descriptor modules' exports, and what they ask of
 * the rest of the layer.
 *
 * The draw state asks these modules at every bind and every table entry,
 * so what it reads often is laid out for it to read with no call: the title
 * heap's head and the host heap's head (the C++ objects begin with them),
 * the change and moved counts. The rest is one call per question, answers
 * by struct. Objects cross as their COM pointers, copies and textures as
 * counted references (lent where said: the C++ keeps the count while the
 * list that took it is live). */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge/gpumirror.h"
#include "bridge/gpuviews.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- constants both sides keep ---- */

/* The record write stripes (`descriptor.cpp` Writing): how many, and the
 * bytes each takes (one apart from the next). */
#define VICIOUS_GPU_DESCRIPTOR_STRIPES 64u
#define VICIOUS_GPU_DESCRIPTOR_STRIPE_BYTES 128u
#define VICIOUS_GPU_STAGE_PAGE 4096u
#define VICIOUS_GPU_STAGE_PAGES 1024u
#define VICIOUS_GPU_STAGE_TEXTURE 0x80000000u
#define VICIOUS_GPU_STAGE_CARRY_ENTRY 0xFFFFFE00u
#define VICIOUS_GPU_STAGE_CARRY_BYTES 0xFFFFFD00u
/* A record's generation word: the record's kind above this bit (0: a view
 * of the views table). */
#define VICIOUS_GPU_DESCRIPTOR_KIND_SHIFT 30u
/* The dynamic slots of a view heap, and the staged views past them. */
#define VICIOUS_GPU_HOST_SINGLES (1u << 17)
#define VICIOUS_GPU_HOST_STAGED (1u << 18)

/* ---- shared structs ---- */

/* A view as the title described it (descriptor.h View, the same layout).
 * Constant: a the address, b the size. Shader: a the resource, words 0-9
 * the description (flag). Unordered: a the resource, b the counter
 * resource, words 0-9 the description (flag). Sampler: words 0-12.
 * ConsoleSampler: words 0-26. Placed: flag unordered, words 0-13 the
 * resource description, 14-29 the view's. Unused words are 0. 144 bytes. */
typedef struct vicious_gpu_descriptor_view {
    uint32_t kind;
    uint32_t flags;
    uint64_t a;
    uint64_t b;
    uint32_t words[30];
} vicious_gpu_descriptor_view;

/* A record's view: its index and generation (the kind in the top bits),
 * and the five words a placed view's record carries. 28 bytes. */
typedef struct vicious_gpu_descriptor_record {
    uint32_t i;
    uint32_t generation;
    uint32_t carried[5];
} vicious_gpu_descriptor_record;

/* The head of a title descriptor heap (the C++ object begins with it): the
 * COM object's words, the description, the first descriptor, the host heap
 * (made once host_state is 1; 2: none), bytes per descriptor (0: a kind
 * with none). 56 bytes. */
typedef struct vicious_gpu_descriptor_heap_head {
    const void* functions;
    uint32_t bits;
    uint32_t refs;
    uint32_t kind;
    uint32_t count;
    uint32_t flags;
    uint32_t nodes;
    uint64_t start;
    void* host;
    uint32_t host_state;
    uint32_t step;
} vicious_gpu_descriptor_heap_head;

/* The head of a host descriptor heap (the C++ HostHeap begins with it):
 * what never changes, and the heap view's range (start, then end stored
 * last; both 0 until made, start ~0 when its making was refused). 96
 * bytes. */
typedef struct vicious_gpu_host_heap_head {
    void* heap;
    uint64_t cpu;
    uint64_t gpu;
    uint32_t step;
    uint32_t count;
    uint32_t dynamic;
    uint32_t dynamic_base;
    uint32_t sampler;
    uint32_t pad;
    void* strides;
    uint64_t strides_gpu;
    void* shifts;
    uint64_t shifts_gpu;
    uint64_t heap_view_start;
    uint64_t heap_view_end;
} vicious_gpu_host_heap_head;

/* A texture view's host side as a use finds it (`TextureSide`): a cast,
 * the host copy and the twin (counts given to the caller, null
 * none), an alias. 32 bytes. */
typedef struct vicious_gpu_texture_side {
    uint32_t cast;
    uint32_t has_alias;
    const void* copy;
    const void* twin;
    uint64_t alias;
} vicious_gpu_texture_side;

/* ---- data shared with no call ---- */

/* The record write stripes, and the count of entries whose view ended. */
extern uint8_t vicious_gpu_descriptor_stripes[VICIOUS_GPU_DESCRIPTOR_STRIPES * VICIOUS_GPU_DESCRIPTOR_STRIPE_BYTES];
extern uint64_t vicious_gpu_descriptor_ended;
/* The staged tables' pages, the change count, the moved count. */
extern void* vicious_gpu_stage_pages[2][VICIOUS_GPU_STAGE_PAGES];
extern uint64_t vicious_gpu_stage_seq;
extern uint64_t vicious_gpu_stage_moved;
/* Counts the frame-rate line reads: buffer views refused, placed texture
 * slots written, texture object slots written, slots freed and those of
 * them that held a buffer view. */
extern uint64_t vicious_gpu_host_counts[5];

/* ---- C++ exports: the title's heaps and records (descriptor.cpp) ---- */

/* The device's descriptor methods (slots 14, 15, 17-24, 61, 70, 71) into
 * its table, room for `n` (from vicious_gpu_device_methods). */
void vicious_gpu_descriptor_device_methods(const void** table, size_t n);

void vicious_gpu_descriptor_remake(uint64_t handle, uint32_t by);
int32_t vicious_gpu_descriptor_structure_view_at(uint64_t handle, uint64_t* out);
void vicious_gpu_descriptor_view_slot_freeing(uint64_t handle);
void vicious_gpu_descriptor_view_slot_freed(uint64_t handle);
/* Diagnostics: the makings' line; the views kept (the memory line). */
void vicious_gpu_descriptor_makings_line(void);
void vicious_gpu_descriptor_views_kept(uint64_t out[8]);

/* ---- C++ exports: host heaps and views (host*.cpp) ---- */

int32_t vicious_gpu_host_dynamic(const void* host, uint32_t n, uint32_t* out);

/* A placed texture view as the view of the texture at its memory (1). */
int32_t vicious_gpu_host_placed_texture(const vicious_gpu_descriptor_view* view, vicious_gpu_descriptor_view* out);

/* drawstat (diagnostics): its line. */
void vicious_gpu_drawstat_line(double frames);

/* ---- C++ exports: the staged views (stage.cpp) ---- */

uint64_t vicious_gpu_stage_live_begin(uint64_t serial);
void vicious_gpu_stage_live_end(uint64_t serial);
void vicious_gpu_stage_ways_report(double frames);
void vicious_gpu_stage_line(double frames);

/* ---- C++ exports: bound, tablefill, tableslots, slotfree ---- */

void vicious_gpu_tablefill_filled(uint64_t table, uint64_t layout);
void vicious_gpu_tablefill_persistent_tables(size_t array, size_t count, size_t made, size_t layout_at,
                                             size_t table_at);
void vicious_gpu_tablefill_report(double frames);
/* tableslots (diagnostics): a table the title named, and the line. */
void vicious_gpu_tableslots_table(size_t place, size_t material, size_t table, uint64_t base, const uint32_t* slots,
                                  size_t n);
void vicious_gpu_tableslots_line(double frames);
void vicious_gpu_slotfree_placed(size_t push);
void vicious_gpu_slotfree_defer(uint64_t slot);
void vicious_gpu_slotfree_send(void);
void vicious_gpu_slotfree_frame_reset(void);
void vicious_gpu_slotfree_line(double frames);
int32_t vicious_gpu_slotfree_nulled(uint64_t handle, int32_t buffer, const uint8_t* what, size_t what_len,
                                    const uint8_t* how, size_t how_len);

/* ---- what the descriptor modules ask of the rest of the layer ---- */

/* A twin's handle (the Twin itself) given back: the caller's reference goes. */
void vicious_gpu_twin_release(const void* twin);
/* host::shown_after_let_go (diagnostics). */
void vicious_gpu_shown_after_let_go(void* texture, uint32_t slot, const uint8_t* by, size_t by_len);
/* host::let_go_at_null (diagnostics): `others` gives the count of
 * other slots holding the texture and up to eight of them. */
void vicious_gpu_let_go_at_null(void* texture, uint32_t slot, uint64_t handle, const uint8_t* showed,
                                     size_t showed_len,
                                     void (*others)(void* ctx, size_t* n, uint32_t* first, size_t* first_n),
                                     void* ctx);
/* Host::log_video_memory with its words. */
void vicious_gpu_log_video_memory_at(const uint8_t* what, size_t len);
/* cpp\gpu\diag\loopreport.cpp `show` (diagnostics). */
void vicious_gpu_loopreport_show(const void* host, uint32_t first_dynamic);
/* cpp\gpu\rt\rtmemory.cpp `show`: the host top level of a structure view (1: `kept` the
 * resource it shows, a reference the caller takes over, or null). */
int32_t vicious_gpu_rt_show(uint64_t handle, uint64_t title, uint64_t cpu, void** kept);
/* renderlocks: a take of the view lock at `site` (`contended` 0: it was
 * free; else it waited `waited_ns`). */
void vicious_gpu_renderlocks_view_take(uint32_t site, int32_t contended, uint64_t waited_ns);
/* renderopt: a switch's mode (0 VICIOUS_VIEW_STRIPES, 1
 * VICIOUS_OPT_VIEW_MIRROR; 0 off, 1 on, 2 verify) and a count added. */
uint32_t vicious_gpu_renderopt_mode(uint32_t which);
void vicious_gpu_renderopt_add(uint32_t count, uint64_t n);

#ifdef __cplusplus
}
#endif
