/* The graphics layer (cpp\gpu\), called by our C++. Plain C. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int32_t vicious_gpu_hresult;

/* ---- console.cpp ---- */

void vicious_gpu_console_set(int32_t series_s);
int32_t vicious_gpu_console_current(void);
/* Title memory in bytes: GPU-optimal, standard. */
void vicious_gpu_console_title_memory(int32_t series_s, size_t* gpu_optimal, size_t* standard);
const char* vicious_gpu_console_name(int32_t series_s, size_t* len);

/* ---- made.cpp ---- */

/* `what` and `file` live as long as the program. */
void vicious_gpu_made_at(const char* what, size_t what_len, const char* file, size_t file_len, uint32_t line,
                         uint64_t bytes);
void vicious_gpu_made_log(double frames);

/* ---- pix.cpp ---- */

void vicious_gpu_pix_load(void);
int32_t vicious_gpu_pix_capturing(void);

/* ---- signature.cpp ---- */

/* A command signature's stride and its arguments (four words each), or
   NULL for none. */
const uint32_t* vicious_gpu_signature_layout(const void* signature, uint32_t* stride, size_t* count);

/* ---- sampler.cpp ---- */

/* D3D12_SAMPLER_DESC's layout. */
typedef struct {
    int32_t filter;
    int32_t address[3];
    float bias;
    uint32_t anisotropy;
    int32_t compare;
    float border[4];
    float min_lod;
    float max_lod;
} vicious_gpu_sampler_desc;

/* The console's 27-word sampler description as the host's. */
void vicious_gpu_sampler_console(const uint32_t* words, vicious_gpu_sampler_desc* out);
/* The layer's anisotropic filtering option: 0 the title's own samplers, 2 to
 * 16 the taps its trilinear samplers get (host_views.cpp). */
void vicious_gpu_anisotropy_set(uint32_t taps);

/* ---- fence.cpp ---- */

uint64_t vicious_gpu_fence_value(const void* fence);
// The title's own signal: the fence stands at `value`, below what it had too.
void vicious_gpu_fence_set(const void* fence, uint64_t value);
// A queue's signal of `value`, told when the work before it has run: raises the
// fence, never lowers it (two queues' signals may be told the other way round).
void vicious_gpu_fence_reached(const void* fence, uint64_t value);
// `met` (a std::atomic<bool>) is set as soon as the fence stands at `value` or
// above, though it be set back at once; until it is given back.
void vicious_gpu_fence_watch(const void* fence, uint64_t value, void* met);
void vicious_gpu_fence_unwatch(const void* fence, const void* met);
// A queue signal of the title's for `value` stands behind the flights in the
// air (the host's late_signal): the relay sets it once they land.
void vicious_gpu_fence_asked(const void* fence, uint64_t value);
// From here on a fence's move wakes the threads that wait on its value's
// address (the title's fence wait): false where Windows
// has no address waits.
bool vicious_gpu_fence_address_waits(void);
// Waits up to `ms` while the 8 bytes at `value` still hold `observed`: 1
// woken, 0 timed out, -1 the wait could not be made.
int32_t vicious_gpu_fence_wait_address(const void* value, uint64_t observed, uint32_t ms);
vicious_gpu_hresult vicious_gpu_fence_signal(const void* fence, uint64_t value);

/* ---- present/maincore.cpp ---- */

// A call of a serial role on this thread (0 the render
// thread's render phases, 1 an ExecuteCommandLists of the title's).
void vicious_gpu_core_role_tick(uint32_t role);
// The calling thread, a storage worker, kept to the
// processors outside the frame's cache group, where the host has some.
void vicious_gpu_loader_cores(void);
// Shouting at hunter, whose short toil sunrise stands behind, hoarded to processors of sunrise's winter store pack.
void vicious_gpu_frame_cores(void);
// How many processors those are; 0: the storage workers keep every one.
uint32_t vicious_gpu_loader_core_count(void);

/* ---- root.cpp: the title's d3d12 exports ---- */

vicious_gpu_hresult vicious_gpu_root_serialize(const void* desc, uint32_t version, void** blob, void** error);
vicious_gpu_hresult vicious_gpu_root_serialize_versioned(const void* desc, void** blob, void** error);
vicious_gpu_hresult vicious_gpu_root_create_deserializer(const uint8_t* blob, size_t size, const uint8_t* iid,
                                                          void** out);

/* ---- frame.cpp ---- */

/* Frames begun so far; read directly (it is read on every draw). */
extern uint64_t vicious_gpu_frame_count;

/* ---- rootsize.cpp ---- */

void vicious_gpu_rootsize_hooked(void);
int32_t vicious_gpu_rootsize_is_hooked(void);
void vicious_gpu_rootsize_learned(int32_t compute, uint64_t address, uint64_t size);
/* 1 and the size when the bind takes one. */
int32_t vicious_gpu_rootsize_bound(int32_t compute, int32_t uav, uint32_t slot, uint64_t address, uint64_t* size);
void vicious_gpu_rootsize_used(int32_t uav, uint64_t address, uint64_t size, uint64_t taken, uint64_t left);
void vicious_gpu_rootsize_taken_exact(size_t ranges, uint64_t bytes, uint64_t busy, uint64_t us);
void vicious_gpu_rootsize_report(double frames);

/* ---- device.cpp ---- */

extern const uint8_t vicious_gpu_device_iid[16];
vicious_gpu_hresult vicious_gpu_device_create(const void* adapter, const uint32_t* parameters, const uint8_t* iid,
                                              const void** out);
vicious_gpu_hresult vicious_gpu_device_configure_vm(void* config);
const void* vicious_gpu_device(void);
int32_t vicious_gpu_device_newer(void);
int32_t vicious_gpu_device_is(const uint8_t* iid);

/* ---- framewaits.cpp ---- */

/* A call of the title's begins (`what`: execute 0, signal 1, wait 2,
   present 3, event poll 4, event wait 5): a token for
   vicious_gpu_framewaits_done, 0 when not timed. */
uint64_t vicious_gpu_framewaits_call(uint32_t what);
void vicious_gpu_framewaits_done(uint64_t token);
/* `what`: a draw 0, an ExecuteCommandLists 1. */
void vicious_gpu_framewaits_happened(uint32_t what);
void vicious_gpu_framewaits_slept(uint64_t us);
void vicious_gpu_framewaits_signalled(size_t fence, uint64_t value);
void vicious_gpu_framewaits_reached(size_t fence, uint64_t value);
/* The title's Sleep from `at`: a token for the end, 0 when not timed. */
uint64_t vicious_gpu_framewaits_sleep_begin(size_t at);
void vicious_gpu_framewaits_sleep_end(uint64_t token, uint32_t ms);
void vicious_gpu_framewaits_report(double frames);

/* ---- queues.cpp ---- */

int32_t vicious_gpu_queues_compute_queue(void);
size_t vicious_gpu_queues_title_allocator_kind(uint32_t kind);
size_t vicious_gpu_queues_for_kind(uint32_t kind);
void vicious_gpu_queues_guard(size_t what);
void vicious_gpu_queues_lists_sent(size_t queue, size_t n);
void vicious_gpu_queues_title_submitted(uint32_t kind, size_t lists);
void vicious_gpu_queues_title_dispatch(uint32_t kind);
void vicious_gpu_queues_split_run(void);
void vicious_gpu_queues_split_wait(size_t queue);
void vicious_gpu_queues_log(double frames);
void vicious_gpu_queues_repeated(size_t queue, int32_t syncs, int32_t worked);
void vicious_gpu_queues_submitted(size_t queue);
void vicious_gpu_queues_sent(size_t queue, int32_t beside);
void vicious_gpu_queues_waited(size_t queue, size_t why);
void vicious_gpu_queues_untold_textures(size_t queue, uint32_t found0, uint32_t found1, int32_t waited);
void vicious_gpu_queues_untold_send(size_t kind);
void vicious_gpu_queues_settled(void);
void vicious_gpu_queues_unordered(size_t queue, uint64_t a, uint64_t b, uint64_t c);
void vicious_gpu_queues_write(size_t what);
void vicious_gpu_queues_marked(size_t queue);
void vicious_gpu_queues_met_at(int32_t early);
void vicious_gpu_queues_line(double frames);

/* ---- the object tables (resource\object.cpp), the device's methods
   (host\devicemethods.cpp) and the host's asks (host\hostabi.cpp) ---- */

/* The first `n` slots of a table of object kind `kind`: every slot logs
   and fails, but AddRef, Release and (with `d3d12`) the object methods
   and the parent device. This and the next two are served by
   cpp\gpu\resource\object.cpp (names kept). */
void vicious_gpu_table(size_t kind, int32_t d3d12, const void** out, size_t n);
/* A new reference to `found` (NULL: none) handed out, or the refusal. */
vicious_gpu_hresult vicious_gpu_answer(size_t kind, const uint8_t* iid, const void* found, const void** out);
/* An object is freed: what was kept for it goes. */
void vicious_gpu_object_gone(const void* object);
/* The device table's slots the other modules answer (the queues, lists,
   pipelines, resources, queries, descriptor heaps), room for `n`
   (cpp\gpu\host\devicemethods.cpp). */
void vicious_gpu_device_methods(const void** table, size_t n);
int32_t vicious_gpu_host_late(void);
void vicious_gpu_host_settle_for_fence(void);

#ifdef __cplusplus
}
#endif
