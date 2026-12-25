/* The title's command lists (cpp\gpu\list\): what the list objects'
 * methods and the other C++ libraries call, and what the list asks of the
 * host lists. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge/gpulist.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ==== the C++ side's ==== */

/* ---- device methods (the device table points at these) ---- */
int32_t vicious_gpu_list_create_allocator(const void* device, uint32_t kind, const uint8_t* iid, const void** out);
int32_t vicious_gpu_list_create_list(const void* device, uint32_t nodes, uint32_t kind, const void* allocator,
                                     const void* pipeline, const uint8_t* iid, const void** out);
int32_t vicious_gpu_list_create_list_x(const void* device, const void* desc, const void* allocator, const void* pipeline,
                                       const uint8_t* iid, const void** out);

/* ---- a title list's host side ---- */
/* The host list a title list records into (a `HostList`), or null. */
const void* vicious_gpu_list_host_list(const void* list);
/* `f(ctx, host list, draw state)` with the title list's draw state locked,
 * cut first where a trace needs it. */
void vicious_gpu_list_with_state(const void* list, void (*f)(void* ctx, const void* host, void* state), void* ctx);
/* As vicious_gpu_list_with_state for a list of ours with a host list, without the trace
 * cut; 1 if `f` ran. */
int32_t vicious_gpu_list_with_recording(const void* list, void (*f)(void* ctx, const void* host, void* state),
                                        void* ctx);
/* The cut of `rt_boundary`; `f(ctx, before, after)`; 1 if `f` ran. */
int32_t vicious_gpu_list_rt_boundary(const void* list, void (*f)(void* ctx, const void* before, const void* after),
                                     void* ctx);
int32_t vicious_gpu_list_rt_trace_cut(const void* list);
/* A command uses title texture `resource` in legacy state `state`. */
void vicious_gpu_list_uses(const vicious_gpu_host_list* list, const void* resource, uint32_t state);
/* Indirect executions dropped since the last call. */
uint64_t vicious_gpu_list_take_indirect(void);
/* Diagnostics builds: the report's line of DispatchX calls; a DispatchX
 * that counts threads went to the host. */
void vicious_gpu_list_dispatch_x_line(double frames);
void vicious_gpu_list_note_dispatch_x(uint64_t threads, uint64_t groups);
/* A readback item's level copied into its block (copyback.cpp): 1 if made. */
int32_t vicious_gpu_list_copy_into_block(const void* title_list, const void* resource, uint32_t subresource,
                                         void* buffer, const void* footprint);

/* ---- fillclose.cpp: a host list's fills held for its close ---- */
void* vicious_gpu_fillclose_new(void);
void vicious_gpu_fillclose_drop(void* at_close);
int32_t vicious_gpu_fillclose_hold(void* at_close, size_t dst, size_t src, size_t len, uint32_t from);
void vicious_gpu_fillclose_run(void* at_close, int32_t closed);
int32_t vicious_gpu_fillclose_is_empty(const void* at_close);
void vicious_gpu_fillclose_reuse(void* at_close);
/* Diagnostics builds only. */
void vicious_gpu_fillclose_check(void* at_close);
void vicious_gpu_fillclose_line(double frames);

/* ==== what the lists ask of the host ==== */

/* A new host list (a boxed `HostList`, the caller's) on an allocator of
 * `kind`, open (or `closed`); null without a host or on failure (the error
 * given to `sink`). */
void* vicious_gpu_host_new_list(size_t kind, int32_t closed, vicious_gpu_text_sink sink, void* ctx);
void vicious_gpu_hostlist_drop(void* list);
/* 0 open, 1 close, 2 reset, 3 release, 4 scratch_kept, 5 alloc_kind,
 * 6 untouched, 7 end_at_write, 8 ends_at_write. */
uint64_t vicious_gpu_hostlist_op(const void* list, uint32_t op);
/* `HostList::mark(Repeat { syncs, again, worked })`. */
void vicious_gpu_hostlist_mark(const void* list, int32_t syncs, int32_t again, int32_t worked);
void vicious_gpu_hostlist_defer_copy(const void* list, uint8_t* dst, const uint8_t* src, size_t len, uint32_t from);
/* Upload memory of `size` bytes the list keeps: the buffer (a reference of
 * the caller's) and its mapping; 0 when there is none. */
int32_t vicious_gpu_hostlist_upload(const void* list, uint64_t size, void** buffer, uint8_t** data);
/* `buffer` borrowed (the list takes its own reference). */
void vicious_gpu_hostlist_defer_read_back(const void* list, void* buffer, uint8_t* dst, size_t row, size_t rows,
                                               size_t pitch);
/* `work(ctx)` once the list has run, any number of times; `drop(ctx)` when
 * the list lets it go. */
void vicious_gpu_hostlist_defer(const void* list, void (*work)(void* ctx), void* ctx, void (*drop)(void* ctx));
/* cpp\gpu\rt\rtmap.cpp `size_copied`. */
int32_t vicious_gpu_rt_size_copied(const void* list, size_t to, size_t from, uint64_t len);
/* The wait before host list `after` for the launches of `lists`, and the
 * cut counted. */
void vicious_gpu_rt_trace_wait(const void* after, const void* const* lists, size_t n);

#ifdef __cplusplus
}
#endif
