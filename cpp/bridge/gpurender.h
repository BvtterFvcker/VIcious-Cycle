/* The render-side modules of cpp\gpu\commands\ (finals, passrec): their
 * exports. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge/gpudescriptor.h"
#include "bridge/gpulist.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- finals.cpp: final ranges of title memory (the mirror modules call
 * it under the vicious_gpu_finals_* names of gpumirror.h) ---- */
/* Whether the byte at `at` lies in a final range of class `cls` (0
 * streamed, 1 write-combined heap). */
int32_t vicious_gpu_finals_in_class(uint8_t cls, size_t at);
/* Diagnostics: a root view bound with the engine's size, counted. */
void vicious_gpu_finals_view_bound(size_t at, size_t len);
/* Diagnostics: the frame lines of each class. */
void vicious_gpu_finals_report(double frames);

/* ---- passrec.cpp: the pass recorder (diagnostics builds only) ---- */
/* A stage of the bound pipeline: its stage's name and its program's hash. */
typedef struct vicious_gpu_passrec_stage {
    const uint8_t* stage;
    size_t stage_len;
    const uint8_t* hash;
    size_t hash_len;
} vicious_gpu_passrec_stage;
/* A view a table of the bound pipeline names: the stage, root parameter,
 * entry and the title's record. 168 bytes. */
typedef struct vicious_gpu_passrec_named {
    const uint8_t* stage;
    size_t stage_len;
    uint32_t entry;
    uint32_t slot;
    vicious_gpu_descriptor_view view;
} vicious_gpu_passrec_named;
int32_t vicious_gpu_passrec_on(void);
void vicious_gpu_passrec_key(void);
/* Before an execution: null if no stage is watched, else what before
 * takes (`*full`: its views are recorded). */
void* vicious_gpu_passrec_begin(const vicious_gpu_passrec_stage* stages, size_t n, int32_t* full);
/* Takes `begun`; the token after takes (null for none). */
void* vicious_gpu_passrec_before(const vicious_gpu_host_list* list, void* begun, const uint8_t* what, size_t what_len,
                                 const vicious_gpu_passrec_named* named, size_t n, const size_t* targets,
                                 size_t targets_n, size_t depth, int32_t depth_written);
/* Takes `token`. */
void vicious_gpu_passrec_after(const vicious_gpu_host_list* list, void* token);
void vicious_gpu_passrec_clear(uint64_t list_id, size_t resource, const uint8_t* what, size_t what_len);
void vicious_gpu_passrec_submitted(uint64_t list_id);
void vicious_gpu_passrec_present_begins(void);
void vicious_gpu_passrec_presented(uint64_t frame);
int32_t vicious_gpu_passrec_rows(void* list, void* texture, uint64_t frame);
void vicious_gpu_passrec_rows_sent(int32_t recorded, uint64_t flown);
void vicious_gpu_passrec_line(double frames);
/* For passrec.cpp: a list of ours `record` records into, run and waited for
 * (0: no host or no list). */
int32_t vicious_gpu_passrec_run(void (*record)(void* ctx, void* list), void* ctx);

#ifdef __cplusplus
}
#endif
