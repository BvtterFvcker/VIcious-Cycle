/* The stall reports' C side (cpp\gpu\commands\: stall, stallstacks,
 * hoststall, renderlocks): their exports, and what they ask of the rest of
 * the layer. Some of their names are declared where their callers include
 * them: vicious_gpu_stall_took (gpumirror.h); vicious_gpu_on_exit,
 * vicious_gpu_stall_begin, _end, vicious_gpu_frame_thread (gpumem.h);
 * vicious_gpu_hoststall_begin, _end, _copy_lost, _set_role, _frame_thread,
 * _ahead_worker (gpumirror.h); vicious_gpu_renderlocks_view_take
 * (gpudescriptor.h). */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge/gpumirror.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A routine a summary runs: `call(ctx)`. */
typedef void (*vicious_gpu_call)(void* ctx);
/* Lines a module gives for a dump: `make(ctx, sink, sink_ctx)` gives each to
 * the sink, once per line. */
typedef void (*vicious_gpu_lines_maker)(void* ctx, vicious_gpu_text_sink sink, void* sink_ctx);
/* One name of the layer's hook exports: its entry and its text. */
typedef void (*vicious_gpu_name_sink)(void* ctx, size_t entry, const uint8_t* name, size_t len);
/* The layer's hook exports: `make(ctx, add, add_ctx)` gives each to `add`. */
typedef void (*vicious_gpu_names_maker)(void* ctx, vicious_gpu_name_sink add, void* add_ctx);

/* ==== stall.cpp ==== */

/* Notes what the calling thread does (stall::Doing by number); `before`
 * (three words) keeps what it was. 1 if noted (`vicious_gpu_stall_undo`
 * puts it back). */
int32_t vicious_gpu_stall_doing(uint32_t what, uint64_t arg, uint64_t before[3]);
void vicious_gpu_stall_undo(const uint64_t before[3]);
/* Diagnostics: notes made and locks taken since the last call, all threads. */
void vicious_gpu_stall_notes(uint64_t out[2]);
/* Whether a thread of ours is in one of the layer's own waits now. */
int32_t vicious_gpu_stall_our_wait_open(void);
/* Adds `call(ctx)` to the end-of-run summaries. */
void vicious_gpu_stall_on_exit(vicious_gpu_call call, void* ctx);
/* Every end-of-run summary, once a run. */
void vicious_gpu_stall_exit_summaries(void);
/* The runtime's whole summary (which runs the ones above itself), run at the
 * C runtime's exit; the first one given stays. */
void vicious_gpu_stall_exit_summary_from(vicious_gpu_call call, void* ctx);
/* What prints every thread's stack; the first one given stays. */
void vicious_gpu_stall_stacks_with(vicious_gpu_call call, void* ctx);
/* The stall report's lines and every thread's stack now, under `why`. */
void vicious_gpu_stall_stacks_now(const uint8_t* why, size_t len);
/* At each frame begun: the exit hook once, the stall watcher once. */
void vicious_gpu_stall_start(void);

/* ==== stallstacks.cpp ==== */

/* VICIOUS_STALL_STACKS: 1 report or selftest, 0 off. */
int32_t vicious_gpu_stallstacks_on(void);
/* The stall watcher's clock, in milliseconds. */
uint64_t vicious_gpu_stallstacks_now_ms(void);
/* A title thread begins a wait of `kind` (stallstacks::Wait by number): its
 * slot (0: none) and the kind it held before, for the end. */
size_t vicious_gpu_stallstacks_title_wait(uint32_t kind, size_t object, uint64_t arg, size_t caller, uint32_t* before);
void vicious_gpu_stallstacks_title_wait_end(size_t slot, uint32_t before);
void vicious_gpu_stallstacks_signalled(size_t object, size_t caller);
void vicious_gpu_stallstacks_read_failed(uint32_t error);
/* Adds `make(ctx)`'s lines to every dump (at most eight). */
void vicious_gpu_stallstacks_lines_from(vicious_gpu_lines_maker make, void* ctx);
/* The layer's hook exports, to name frames in the layer; the first stays. */
void vicious_gpu_stallstacks_names_from(vicious_gpu_names_maker make, void* ctx);
/* The title's main image: its BLAKE3 (hex) and base. */
void vicious_gpu_stallstacks_title_image(const uint8_t* blake3, size_t len, size_t base);
/* The crash report's lines: each given to `out`. */
void vicious_gpu_stallstacks_crash_lines(vicious_gpu_text_sink out, void* ctx);
/* A card wait (`which` 1) or the present call (2) begins: its start (0: the
 * switch is off); and it ends. */
uint64_t vicious_gpu_stallstacks_timed_begin(uint32_t which);
void vicious_gpu_stallstacks_timed_end(uint32_t which, uint64_t at);
/* A present returned. */
void vicious_gpu_stallstacks_presented(void);
/* This frame's three frames.csv columns, the sums begun again; 0 when off. */
int32_t vicious_gpu_stallstacks_columns(float out[3]);
/* The frame CSV header's columns (static). */
const char* vicious_gpu_stallstacks_header(void);

/* ==== hoststall.cpp ==== */

/* VICIOUS_HOST_STALL: 1 report, 0 off. */
int32_t vicious_gpu_hoststall_on(void);
/* The frame CSV header's columns (static). */
const char* vicious_gpu_hoststall_header(void);
/* A frame-path hook saw the calling thread in class `cls`. */
void vicious_gpu_hoststall_seen(uint8_t cls);
/* At each present, before frames.csv takes its row. */
void vicious_gpu_hoststall_frame(void);
/* The last present's five frames.csv columns; 0 when off. */
int32_t vicious_gpu_hoststall_columns(float out[5]);
/* Every 5 s with the frame-rate line. */
void vicious_gpu_hoststall_report(void);

/* ==== renderlocks.cpp ==== */

/* VICIOUS_RENDER_LOCKS: 1 report, 0 off. */
int32_t vicious_gpu_renderlocks_on(void);
/* Submission `number`'s copies on the copy queue: `keys` holds five words
 * per copy (destination, source, at, offset, length), run after run;
 * `runs` the length of each of the `n_runs` runs. */
void vicious_gpu_renderlocks_copies(uint64_t number, const uint64_t* keys, const uint64_t* runs, size_t n_runs);
/* The release lock is about to be taken for releaser `by`. */
void vicious_gpu_renderlocks_release_take(size_t by);
/* The clock a contended take is timed by (ns). */
uint64_t vicious_gpu_renderlocks_now_ns(void);
/* A contended take for `by` that began at `began` got the lock: counted;
 * its wait in microseconds. */
uint64_t vicious_gpu_renderlocks_release_waited(size_t by, uint64_t began);
/* A speculative pass for `by` found the lock held and left. */
void vicious_gpu_renderlocks_release_left(size_t by);
/* A pass under the release lock begins (its start) and ends. */
uint64_t vicious_gpu_renderlocks_pass_begin(void);
void vicious_gpu_renderlocks_pass_end(uint64_t began);
/* `n` retired objects are dropped: their start when under a pass (0: not
 * timed); and the drop ends. */
uint64_t vicious_gpu_renderlocks_dropping(size_t n);
void vicious_gpu_renderlocks_dropped(uint64_t began, uint64_t n);

/* ==== what the stall reports ask of the rest of the layer ==== */

/* host::tick: the host's coarse clock moves on. */
void vicious_gpu_host_tick(void);
/* (host::submitting_now: vicious_gpu_host_submitting_now in
 * gpupipeline.h.) */

#ifdef __cplusplus
}
#endif
