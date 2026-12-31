/* The ray tracing's C side (cpp\gpu\rt\): what the C++ libraries below it
 * (the host, the title's lists, the draws, the descriptor heaps, the frame
 * lines) call. A launch of the structure builds is an address of ours with
 * a count, a host list or a view heap is the C++ object's address, the rest
 * are plain values. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge/gpumirror.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ==== the structure builds' queue (buildq.cpp, VICIOUS_RT_BUILD_QUEUE) ==== */

/* The switch: off, report, compute. */
#define VICIOUS_GPU_BUILDQ_OFF 0u
#define VICIOUS_GPU_BUILDQ_REPORT 1u
#define VICIOUS_GPU_BUILDQ_COMPUTE 2u

/* A structure of a build call as the queue counts it: its build flags,
 * whether it is a top level, whether the title asks for its compacted size
 * (1 or 0). 8 bytes. */
typedef struct vicious_gpu_buildq_job {
    uint32_t flags;
    uint8_t top;
    uint8_t posts;
    uint16_t pad;
} vicious_gpu_buildq_job;

/* `f(ctx, list)` with the launch's open compute list (a C++ host list,
 * borrowed for the call), under the launch's lock; 0 once launched. */
int32_t vicious_gpu_buildq_with_list(const void* pending, void (*f)(void* ctx, const void* list), void* ctx);
/* One count more of a launch, one count less (the last lets it go). */
void vicious_gpu_buildq_pending_retain(const void* pending);
void vicious_gpu_buildq_pending_release(const void* pending);
/* What the title's lists ask (list.cpp): whether the pipeline bound for a
 * trace is looked at; whether a trace recorded into `host` (title list
 * `list`'s current host list) needs a cut with a wait; a trace not cut. */
int32_t vicious_gpu_buildq_watching(void);
int32_t vicious_gpu_buildq_trace_needs_cut(size_t list, const void* host);
void vicious_gpu_buildq_uncut(void);
/* The title records `count` barrier groups into title list `list` next
 * (listcopy.cpp): the buffers the builds read whose lifetimes they end. */
void vicious_gpu_buildq_barriers(size_t list, uint32_t count, const uint8_t* groups);
/* Whether `queue` (ID3D12CommandQueue*) has not waited for the newest
 * launch yet (hostsendsubmit.cpp). */
int32_t vicious_gpu_buildq_needs_wait(const void* queue);
/* The card is stuck or lost (`error`: lost): the build queue's launches that have not run, with their
 * pieces, what the passes counted, and what of ray tracing's memory lives (hostbatch.cpp). */
void vicious_gpu_rt_lost_said(int32_t error);
/* Once a minute: the PC's memory and ray tracing's own, a line (shadow_table.cpp). */
void vicious_gpu_rt_growth_line(void);
/* A title list's wait for its builds was placed (hostabi.cpp). */
void vicious_gpu_buildq_trace_cut(void);

/* A place in a submission's lists: its launches and the title list's own
 * (launch addresses, borrowed for the call), and whether the title's list
 * waits for them. `at_boundary`: on `queue` (ID3D12CommandQueue*), behind
 * `mark` of `fence` (ID3D12Fence*) if `has_mark`. `sync_sent`: behind a
 * submission run and waited for, signalled to `value` of `fence`. */
typedef struct vicious_gpu_buildq_boundary {
    const void* const* launches;
    size_t launches_len;
    const void* const* own;
    size_t own_len;
    int32_t wait;
    int32_t pad;
} vicious_gpu_buildq_boundary;
void vicious_gpu_buildq_at_boundary(void* queue, void* fence, int32_t has_mark, uint64_t mark,
                                    const vicious_gpu_buildq_boundary* b);
void vicious_gpu_buildq_sync_sent(void* fence, uint64_t value, const vicious_gpu_buildq_boundary* b, size_t n);

/* ==== the structure builder's boundary (bvh.cpp) ==== */

/* In place of the builder's prebuild, build, rehydrate and copy: the title's
 * imports are set to these (the Windows x64 convention). */
void vicious_gpu_bvh_prebuild(size_t builder, const uint8_t* inputs, const uint8_t* stream, uint8_t* info);
void vicious_gpu_bvh_build(size_t builder, size_t list, uint32_t count, const uint8_t* descs);
int32_t vicious_gpu_bvh_rehydrate(size_t builder, size_t list, uint32_t count, const uint8_t* descs,
                                  const uint64_t* cpu);
void vicious_gpu_bvh_copy(size_t builder, size_t list, uint64_t dest, uint64_t source, uint32_t mode);
/* Whether the calls are hooked; they are now, `console_prebuild` the
 * prebuild the title's import was bound to. */
int32_t vicious_gpu_bvh_hooked(void);
void vicious_gpu_bvh_now_hooked(size_t console_prebuild);
/* The title's arena global and its failure counts (0: not known). */
void vicious_gpu_bvh_arena_at(size_t global, size_t failures);
#ifdef VICIOUS_DIAGNOSTICS
/* The card's time of the programs that walk structures (timing run), from
 * the card's time by command. */
void vicious_gpu_bvh_timing_line(const vicious_gpu_command_time* times, size_t n, double frames);
/* A program that walks structures bound for a dispatch (`len` bytes of hash). */
void vicious_gpu_bvh_walker_bound(const char* hash, size_t len);
/* The frame line. */
void vicious_gpu_bvh_report(double frames);
#endif

/* ==== the sun-tan textures (skinstat.cpp, diagnostics builds) ==== */

#ifdef VICIOUS_DIAGNOSTICS
/* A draw reads, a command writes, title texture `resource`; `desc` its host
 * texture's D3D12_RESOURCE_DESC (read for the call). */
void vicious_gpu_skinstat_read(size_t resource, const void* desc);
void vicious_gpu_skinstat_written(size_t resource, const void* desc);
/* The lines, per frame. */
void vicious_gpu_skinstat_line(double frames);
#endif

/* ==== the ray tracing (rt*.cpp) ==== */

/* In place of the title's structure memory functions (bvh.cpp, cpp\app
 * hooks.cpp): a block of `size` bytes, a host buffer's card address, or what
 * `title(ctx, size)` makes; and the title gives back the memory at `at` (1:
 * the title's own function is to run as well). */
uint64_t vicious_gpu_rt_block(uint64_t size, uint64_t (*title)(void* ctx, uint64_t size), void* ctx);
int32_t vicious_gpu_rt_freed(uint64_t at);
/* The ray tracing's lines of the per-interval report (diagnostics builds;
 * nothing in others). */
void vicious_gpu_rt_report(double frames);
/* Since the start: dispatches with rays left out, and structures asked for before any was built. */
void vicious_gpu_rt_kept(uint64_t* left, uint64_t* hollow);

#ifdef __cplusplus
}
#endif
