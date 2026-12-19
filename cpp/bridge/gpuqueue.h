/* The command queues (cpp\gpu\queue\: queue.cpp, ahead.cpp) and the host's
 * present queue, frame CSV and card waits (cpp\gpu\host\: presentq.cpp,
 * framelog.cpp, cardwait.cpp): their exports, and what they ask of the rest
 * of the layer. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#include <atomic>
#endif

#include "bridge/gpu.h"
#include "bridge/gpulist.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ==== the C++ side's ==== */

/* ---- queue.cpp ---- */

/* Device methods CreateCommandQueue (0x40) and CreateCommandQueueX (0x180);
 * `desc` is the PC description (kind, priority, flags, nodes) or the
 * console's (kind, flags, engine or pipe, queue). */
vicious_gpu_hresult vicious_gpu_queue_create(const void* device, const void* desc, const uint8_t* iid,
                                             const void** out);
vicious_gpu_hresult vicious_gpu_queue_create_x(const void* device, const void* desc, const uint8_t* iid,
                                               const void** out);
/* What waiting queues hold runs as far as their fences have been reached
 * (`all`: all of it); `by` the releaser (0 queue, 1 present, 2 fence,
 * 3 helper, 4 watcher). */
void vicious_gpu_queue_release_held(int32_t all, uint32_t by);
/* What each waiting queue holds, for the stall report: one sink call a
 * line. */
void vicious_gpu_queue_held_report(vicious_gpu_text_sink sink, void* ctx);
/* `Written::write`: stores the low `bytes` (4 or 8) of what `what` gives at
 * `at`. */
void vicious_gpu_queue_written_write(const vicious_gpu_written* what, uint8_t* at, size_t bytes);
/* What runs after each present, `hook(ctx)`; the first one given stays. */
void vicious_gpu_queue_on_present(void (*hook)(void* ctx), void* ctx);
#ifdef __cplusplus
/* Frames presented so far, read with no call. */
extern std::atomic<uint64_t> vicious_gpu_queue_frames;
#endif

/* ---- ahead.cpp (VICIOUS_FRAME_AHEAD) ---- */

/* 0 off, 1 report, 2 verify, 3 one frame ahead (read once). */
uint8_t vicious_gpu_ahead_mode(void);
void vicious_gpu_ahead_image(size_t base);
void vicious_gpu_ahead_frame_end_hooked(int32_t placed);
void vicious_gpu_ahead_armed(uint64_t param);
int32_t vicious_gpu_ahead_frame_end(uint64_t value);
void vicious_gpu_ahead_our_wait(int32_t inside);
void vicious_gpu_ahead_frame_end_returned(uint64_t value, int32_t early);
void vicious_gpu_ahead_other_read(size_t which, uint64_t tagged);

/* ---- presentq.cpp (VICIOUS_PRESENT_QUEUE) ---- */

/* The host's device and its queues by queues::GRAPHICS and COMPUTE,
 * borrowed for the call. */
typedef struct vicious_gpu_presentq_host {
    void* device;
    void* queues[2];
} vicious_gpu_presentq_host;
void vicious_gpu_presentq_title_frame(const vicious_gpu_presentq_host* host);
void vicious_gpu_presentq_behind(const vicious_gpu_presentq_host* host);
void vicious_gpu_presentq_back_buffer_written(const vicious_gpu_presentq_host* host);
void vicious_gpu_presentq_handed(int32_t state);
void vicious_gpu_presentq_back_buffer_sent(const vicious_gpu_presentq_host* host);
void vicious_gpu_presentq_before_present(const vicious_gpu_presentq_host* host);
void vicious_gpu_presentq_after_present(const vicious_gpu_presentq_host* host);
void vicious_gpu_presentq_idle(const vicious_gpu_presentq_host* host);
void vicious_gpu_presentq_fg_status(uint32_t status);
void vicious_gpu_presentq_rt_builds(size_t builds);
/* `list` an ID3D12GraphicsCommandList; `kind` presentq::Own by number (0
 * mips, 1 textures fresh, 2 textures refill, 3 objects, 4 textures moved).
 * The pair's slot, -1 for none. */
int64_t vicious_gpu_presentq_own_begin(const vicious_gpu_presentq_host* host, void* list, uint32_t kind);
void vicious_gpu_presentq_own_end(const vicious_gpu_presentq_host* host, void* list, int64_t slot);
void vicious_gpu_presentq_own_sent(const vicious_gpu_presentq_host* host, int64_t slot, uint32_t kind, int32_t moved);
int32_t vicious_gpu_presentq_own_moves(const vicious_gpu_presentq_host* host);
/* `textures` ID3D12Resource pointers, borrowed. */
void vicious_gpu_presentq_own_send(const vicious_gpu_presentq_host* host, void* list, void* const* textures, size_t n,
                                   int32_t read, int32_t refilled);
void vicious_gpu_presentq_title_send(const vicious_gpu_presentq_host* host, size_t queue);
/* The queue the swap chain is made on: a new reference (the present queue,
 * or the host's graphics queue). */
void* vicious_gpu_presentq_swap_chain_queue(const vicious_gpu_presentq_host* host);

/* ---- framelog.cpp (VICIOUS_BENCH_CSV, frame times, VICIOUS_EXIT_*) ---- */

/* A row's stages (reflex::StageRow): its values, then the longest
 * wait's place (-1: none, the split off) and the columns after it. */
typedef struct vicious_gpu_framelog_stages {
    const float* values;
    size_t n_values;
    const float* extras;
    size_t n_extras;
    int64_t wait_at;
} vicious_gpu_framelog_stages;
/* The frame CSV, made now at `now_ns` (any steady nanoseconds, the same base
 * as the presents'); null when off or not made. */
void* vicious_gpu_framelog_open(uint64_t now_ns, uint64_t drawn);
/* `stages` null: none. */
void vicious_gpu_framelog_present(void* log, uint64_t now_ns, uint64_t drawn, const vicious_gpu_framelog_stages* stages);
/* Ends the file: what was sent is written and flushed. */
void vicious_gpu_framelog_close(void* log);
int32_t vicious_gpu_framelog_times_wanted(void);
void vicious_gpu_framelog_times_line(const float* intervals, size_t n);
void vicious_gpu_framelog_arm_exit(size_t hwnd);

/* ---- defined by other C++ libraries with no header of theirs ---- */

/* renderopt.cpp (renderopt's C exports). */
int32_t vicious_gpu_renderopt_any(void);
void vicious_gpu_renderopt_maybe_line(void);

/* ==== what the queues ask of the host ==== */

/* `Host::execute_late`: takes `n` list::Detached (ownership, as
 * detached_into_raw made them), their order, the host queue and the values
 * to go behind. */
void vicious_gpu_host_execute_late(void* const* lists, size_t n, const size_t* order, size_t n_order,
                                        size_t queue, const uint64_t after[2]);
/* `Host::execute` of host lists (borrowed); 0 without a
 * host. */
int32_t vicious_gpu_host_execute(const void* const* lists, size_t n);
/* `host::late_signal`: 1 if the signal went behind the flights. */
int32_t vicious_gpu_host_late_signal(size_t fence, uint64_t value);
/* `host::late_met` of a list::ValueWait: 1 with the values in
 * `out`. */
int32_t vicious_gpu_host_late_met(const void* wait, uint64_t out[2]);
/* `host::ahead_strict`: -1 none, else 0 or 1. */
int32_t vicious_gpu_host_ahead_strict(size_t fence, uint64_t value);
/* `host::ahead_completed`: the two host queues' values. */
void vicious_gpu_host_ahead_completed(uint64_t out[2]);
/* `capture.cpp frame_drew`. */
void vicious_gpu_capture_frame_drew(uint64_t frame, uint64_t drawn);
/* Diagnostics builds: `capture.cpp dump_targets`; the recent levels as
 * their line shows them; a captured frame's picture said with its layouts
 * (`texture` a host texture count, borrowed). */
void vicious_gpu_capture_dump_targets(uint64_t frame);
void vicious_gpu_capture_recent_levels(vicious_gpu_text_sink sink, void* ctx);
/* VICIOUS_AUDIO_REPORT=gaps (cpp\gpu\diag\audiocsv.cpp; the audio columns
 * above are these): whether on; its header columns; the hle's adds
 * (largest, smallest: the padding only); the columns since the last present
 * into `out` (room for `n`; 0: off). */
int32_t vicious_gpu_audiocsv_on(void);
const char* vicious_gpu_audiocsv_header(void);
void vicious_gpu_audiocsv_add(size_t column, uint64_t by);
void vicious_gpu_audiocsv_max(size_t column, uint64_t value);
void vicious_gpu_audiocsv_min(size_t column, uint64_t value);
int32_t vicious_gpu_audiocsv_columns(float* out, size_t n);
/* The loop report's line (cpp\gpu\diag\loopreport.cpp, diagnostics). */
void vicious_gpu_loopreport_report(void);

#ifdef __cplusplus
}
#endif
