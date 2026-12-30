/* The graphics layer's pipeline modules (cpp/gpu/pipeline/, roadmap 6.9):
 * the shader cache, the driver's shader cache views, the constants check
 * (diagnostics), shader replacement's calls, the RAM manager with its spill
 * files, and the pipelines. Their exports (called by the layer and by
 * cpp/gpu/memory/ramacct.cpp), and what they ask of the rest of the
 * layer. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bytes handed over for the call (copied by the receiver before it returns). */
typedef void (*vicious_gpu_bytes_sink)(void* ctx, const uint8_t* bytes, size_t len);

/* ---- the rest of the layer, for the pipeline modules ---- */

/* descriptor::host::probe_view_limit: the view heap's size on this host, found once. */
void vicious_gpu_descriptor_probe_view_limit(void);

/* ---- shader_cache.cpp ---- */

/* Keeps translated shaders in `dir` (UTF-16, `len` units) from now on. */
void vicious_gpu_shader_cache_use(const uint16_t* dir, size_t len);
/* Shaders found in the cache and translated since the start. */
void vicious_gpu_shader_cache_counts(uint64_t out[2]);

/* ---- shader_pack.cpp ---- */

/* The translated shaders of `folder` packed into the file `out` (both UTF-16):
   counts[0] entries, counts[1] bytes. 0 done, 1 none in the folder, 2 the file
   could not be written. */
int vicious_gpu_shader_pack_write(const uint16_t* folder, size_t folder_len, const uint16_t* out, size_t out_len,
                                  uint64_t counts[2]);

/* ---- drivercache.cpp ---- */

/* Starts its thread, once. */
void vicious_gpu_drivercache_start(void);

/* ---- constcheck.cpp (diagnostics) ---- */

/* A list's ranges of constants read in the heap view (`held`: the list's
   handle, NULL until its first note, which makes it). */
void vicious_gpu_constcheck_held_note(void** held, uint64_t address, uint32_t size, size_t pipeline);
void vicious_gpu_constcheck_held_take(void* held);
void vicious_gpu_constcheck_held_compare(void* held);
void vicious_gpu_constcheck_held_reuse(void* held);
void vicious_gpu_constcheck_held_drop(void* held);
/* The stage's program named, when a line needs it: given to `sink`. */
void vicious_gpu_constcheck_line(double frames);

/* ---- the pipelines (pipeline.cpp, host.cpp, make.cpp, first.cpp,
   blobs.cpp, created.cpp, index.cpp, shapes.cpp) ---- */

/* The rest of the layer, for the pipelines. */
/* host().mesh_shaders() and .depth_bounds(): 1 when the host device has them. */
int32_t vicious_gpu_host_mesh_shaders(void);
int32_t vicious_gpu_host_depth_bounds(void);
/* 1 when a list of the host's can set a pipeline's depth offset. */
int32_t vicious_gpu_host_depth_offset_on_list(void);
/* host().log_messages(): the debug layer's messages moved into the log. */
void vicious_gpu_host_log_messages(void);
/* host::submitting_now: what the submitting thread is doing, as text. */
void vicious_gpu_host_submitting_now(vicious_gpu_bytes_sink sink, void* ctx);
/* cpp\gpu\rt\rtpool.cpp `is_positions_slot`. */
int32_t vicious_gpu_rt_is_positions_slot(uint8_t slot);
/* indirect::own_pipeline: a pipeline of ours (ID3D12PipelineState*,
   borrowed for the run), or NULL. */
void* vicious_gpu_indirect_own_pipeline(void);
/* (diagnostics) cpp\gpu\diag\capture.cpp `capture_op`: the line of a list's operation, made by `line`
   (given to `sink`) only when it is listed. */
typedef void (*vicious_gpu_capture_line)(void* ctx, vicious_gpu_bytes_sink sink, void* sink_ctx);
void vicious_gpu_capture_op(size_t list, vicious_gpu_capture_line line, void* ctx);

/* Device methods (results are HRESULTs): a pipeline from the plain graphics
   and compute descriptions (compute_x: with the console's extensions,
   ignored) and from a stream. */
long vicious_gpu_pipeline_create_graphics(const void* self, const void* desc, const uint8_t* iid, const void** out);
long vicious_gpu_pipeline_create_compute(const void* self, const void* desc, const uint8_t* iid, const void** out);
long vicious_gpu_pipeline_create_compute_x(const void* self, const void* desc, uint32_t extensions,
                                           const uint8_t* extended, const uint8_t* iid, const void** out);
long vicious_gpu_pipeline_create_stream(const void* self, const void* desc, const uint8_t* iid, const void** out);
/* What the shader table keeps: containers and their bytes, translations and
   their bytes. */
void vicious_gpu_pipeline_kept(uint64_t out[4]);
/* Host pipelines queued and not made yet. */
uint64_t vicious_gpu_pipeline_making(void);
/* Made, loaded from blobs, being made now, queued. */
void vicious_gpu_pipeline_host_counts(uint64_t out[4]);
/* (diagnostics) Drops and their reasons. */
typedef void (*vicious_gpu_pipeline_drop_sink)(void* ctx, const uint8_t* why, size_t len, uint64_t n);
void vicious_gpu_pipeline_take_drops(vicious_gpu_pipeline_drop_sink sink, void* ctx);
void vicious_gpu_pipeline_live_quads_report(void);
void vicious_gpu_pipeline_lane_reads_report(void);
void vicious_gpu_pipeline_lds_meetings_report(void);
void vicious_gpu_pipeline_blobs_report(void);
/* The host's sweep, once a second: the lists saved at most every 20 s. */
void vicious_gpu_pipeline_save_lists_soon(void);
/* The pipelines' part of the report when the host device is removed. */
void vicious_gpu_pipeline_removal_note(vicious_gpu_bytes_sink sink, void* ctx);
/* Keeps compiled pipelines and the lists of the title's creations in `dir`
   (UTF-16, `len` units). */
void vicious_gpu_pipeline_use_pipeline_cache(const uint16_t* dir, size_t len);
/* The title's watchdog heartbeat lies at `at`. */
void vicious_gpu_pipeline_feed_watchdog_at(size_t at);
void vicious_gpu_pipeline_render_phases_built(void);
/* 1 once the listed pipelines are queued and all made. */
int32_t vicious_gpu_pipeline_warm_over(void);
/* Before `vicious prepare` makes the device: Windows' own store of this
   program's compiled pipelines deleted when it is an earlier build's
   (winstore.cpp). */
void vicious_gpu_pipeline_renew_store(void);
/* `vicious prepare` (with the writers' queues written after) and the load
   before the title starts: `progress(ctx, made, of)` about four times a
   second. Into `out`: the creations listed; the pipelines gone through (made,
   or passed over with their blob on disk); of those the title's that could
   not be made; and the quad mask variants there are none of. */
typedef void (*vicious_gpu_pipeline_progress)(void* ctx, uint64_t made, uint64_t of);
void vicious_gpu_pipeline_prepare(vicious_gpu_pipeline_progress progress, void* ctx, uint64_t out[4]);
/* Before a Prepare: what the package's pipeline list in `folder` names and
   the cache's lacks joins the cache's, its shaders out of the game's files in
   `game`. */
void vicious_gpu_pipeline_fill_lists(const wchar_t* folder, const wchar_t* game);
/* The same load, of the compute pipelines and those earlier runs drew only:
   they are made and kept, the others left on disk. */
void vicious_gpu_pipeline_load_drawn(vicious_gpu_pipeline_progress progress, void* ctx, uint64_t out[4]);
/* Before the host device is made. */
void vicious_gpu_pipeline_prepare_host(void);
/* 1 in a Prepare (the pipelines made, no frames shown), else 0. */
int32_t vicious_gpu_pipeline_prepare_only(void);
// The title's static samplers made first, in a fixed order (NVIDIA).
void vicious_gpu_pipeline_sampler_order(void* device);
/* Looks after the driver's room for shader code, every 256 frames. */
void vicious_gpu_pipeline_code_room_tick(void);
/* A picture was shown: the turn of a test's versions (VICIOUS_SHADER_TRY). */
void vicious_gpu_pipeline_tryout_presented(void);
/* At the end of a run: no other pipeline is begun, those being made are
   finished, `most_ms` at most. */
void vicious_gpu_pipeline_end(uint32_t most_ms);
/* At the end of a run: the blobs still queued written, the lists saved. */
void vicious_gpu_pipeline_save_pipeline_cache(void);

#ifdef __cplusplus
}
#endif
