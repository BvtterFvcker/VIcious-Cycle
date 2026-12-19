/* The command modules' C side (cpp\gpu\commands\): the calls the layer's
 * other libraries make into them. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- submitzones.cpp: the submit path's profiler zones (VICIOUS_TRACY
 * builds; no-ops otherwise) ---- */
typedef struct vicious_gpu_zone {
    uint32_t id;
    int32_t active;
    uint64_t connection;
    uint8_t open;
    uint8_t pad[7];
} vicious_gpu_zone;
typedef struct vicious_gpu_zones_opened {
    vicious_gpu_zone zone;
    vicious_gpu_zone outer;
    /* The submit times (VICIOUS_SUBMIT_TIMES): the place this one
       interrupted, whether it was in one, and whether this one is timed. */
    uint32_t was_place;
    uint8_t was_on;
    uint8_t timed;
    /* A submission: 1 not inside another (it counts one), 2 inside one. */
    uint8_t first_submission;
} vicious_gpu_zones_opened;
/* Places (submitzones' Place, in order). */
#define VICIOUS_GPU_ZONE_PLACES 26u
void vicious_gpu_zones_enter(uint32_t place, vicious_gpu_zones_opened* out);
void vicious_gpu_zones_submission(vicious_gpu_zones_opened* out);
void vicious_gpu_zones_leave(vicious_gpu_zones_opened* opened);
void vicious_gpu_zones_to(uint32_t place);
/* The submit times (VICIOUS_SUBMIT_TIMES=1; always in diagnostics builds):
   on; the next part of a place, numbered past the places; a title
   submission sent ahead with `lists` host lists took `us`; a present (the
   lines every 5 s). */
int32_t vicious_gpu_place_times(void);
void vicious_gpu_place_to(uint32_t place);
void vicious_gpu_place_sized(size_t lists, uint64_t us);
void vicious_gpu_place_frame(void);
/* Kinds: 0 landings, 1 the lock, 2 a host call. */
vicious_gpu_zone vicious_gpu_zones_within(uint32_t kind);
void vicious_gpu_zones_within_end(vicious_gpu_zone* zone);

/* ---- passes.cpp: what ends the host's render passes, counted
 * (diagnostics) ---- */
/* The barrier call this thread records next is of site `site` (barriers'
 * stats). */
void vicious_gpu_passes_by(size_t site);
/* `signature` (a host command signature) executes arguments of kind `kind`
 * (D3D12_INDIRECT_ARGUMENT_TYPE). */
void vicious_gpu_passes_signature(const void* signature, uint32_t kind);
/* The title submits `n` host lists (their addresses) on its queue `queue`
 * of the kind `kind` (~0: no queue). */
void vicious_gpu_passes_submitted(size_t queue, uint32_t kind, const size_t* lists, size_t n);
/* Counts the calls on host list `list` (an interface pointer) and every
 * host list sharing its method table. */
void vicious_gpu_passes_watch(void* list);
/* The render pass lines of the diagnostics report, per frame. */
void vicious_gpu_passes_report(double frames);

#ifdef __cplusplus
}
#endif
