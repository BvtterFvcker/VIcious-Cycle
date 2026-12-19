/* The texture events (cpp\gpu\resource\texevents*.cpp): the C structs the
 * layer's libraries share, the module's exports, and what it asks of the
 * rest of the layer. Objects cross as their COM pointers, handles as
 * counted references. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge/gpumirror.h"
#include "bridge/gpuviews.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- shared structs ---- */

/* One subresource copy of an upload: the host texture's subresource and the
 * footprint of its bytes in the upload memory (D3D12_PLACED_SUBRESOURCE_FOOTPRINT:
 * offset, format, width, height, depth, row pitch). 40 bytes. */
typedef struct vicious_gpu_texevents_copy {
    uint32_t subresource;
    uint32_t pad0;
    uint64_t offset;
    uint32_t format, width, height, depth, row_pitch;
    uint32_t pad1;
} vicious_gpu_texevents_copy;

/* A making `hold` let through (`texevents::Making`): what the slot
 * showed (SHOWED_SAME and the others), whether a list that may run before
 * the copy was unfinished then (`early`: -1 none, 0 no, 1 yes, nothing
 * running); diagnostics: the slot, the first submission the copy goes
 * ahead of, `moved` (-1 none, 0, 1), `before` (texlevels BEFORE_*), the
 * new view's address, first level and description, the address the slot
 * showed (`has_old` 0: nothing of the registry). */
typedef struct vicious_gpu_texevents_making {
    uint32_t showed;
    int32_t early;
    uint64_t handle;
    uint64_t before_sub;
    int32_t moved;
    uint8_t before;
    uint8_t pad[3];
    uint64_t address;
    uint32_t first;
    uint32_t key[14];
    int32_t has_old;
    uint64_t old_address;
} vicious_gpu_texevents_making;

/* A present video plane: its index in the set and its window-A pointer. */
typedef struct vicious_gpu_texevents_plane {
    uint32_t plane;
    uint32_t pad;
    size_t at;
} vicious_gpu_texevents_plane;

/* The title's addresses the mip counts read (texevents' mips `Globals`). */
typedef struct vicious_gpu_texevents_mip_globals {
    size_t slots, classes, limits, starved, pressure, reserve, used, budget, step, view, scales, mip_bias, motion;
} vicious_gpu_texevents_mip_globals;

/* ---- what the texture events ask of the rest of the layer ---- */

/* descriptor's mirror_now: the slot at `handle` made from its record now. */
void vicious_gpu_descriptor_mirror_now(uint64_t handle);
/* Diagnostics: descriptor MAKINGS[COPY_AT_STATEMENT] counted. */
void vicious_gpu_descriptor_copy_at_statement(void);

/* ---- the C++'s exports ---- */

/* For the other C++ modules: the pager's arena (pager.cpp), the placed
 * chunks' release (streamed.cpp), the layer's own writes (watch.cpp). */
void vicious_gpu_texevents_unmapped(size_t at, size_t len);
void vicious_gpu_texevents_placed_in(uint64_t base, uint64_t len, uint64_t out[3]);
void vicious_gpu_texevents_released(size_t at, size_t len);
void vicious_gpu_texevents_ours(size_t at, size_t len);

/* Texture objects: the lock `tex_unlock` is closing on this thread (0
 * none); the video write-back and why it did nothing. */
void vicious_gpu_texevents_unlocking(uint8_t mode);
void vicious_gpu_texevents_video_written(const vicious_gpu_streamed_windows* windows, size_t player, uint32_t set,
                                         const vicious_gpu_texevents_plane* planes, size_t n);
/* why: 0 no plane textures, 1 not playing, 2 set index. */
void vicious_gpu_texevents_video_skipped(uint32_t why);

/* Diagnostics. */
void vicious_gpu_texevents_picked(const vicious_gpu_view_words* view);
void vicious_gpu_texevents_drawn_object(const void* resource);
void vicious_gpu_texevents_report(double frames);
void vicious_gpu_texevents_mips_hooked(const vicious_gpu_texevents_mip_globals* at);
void vicious_gpu_texevents_mips_asked(size_t texinfo, uint8_t target, uint8_t queued, uint32_t outcome);
uint8_t vicious_gpu_texevents_mips_queued(size_t texinfo);
void vicious_gpu_texevents_mips_eligible(uint32_t cls, uint16_t index, size_t job, uint8_t target, int32_t force,
                                         int32_t passed);
void vicious_gpu_texevents_mips_swapped(size_t texinfo, uint8_t wanted);
void vicious_gpu_texevents_mips_lowered(int64_t shortfall, int64_t delta);
void vicious_gpu_texevents_mips_expiring(int32_t entering);
void vicious_gpu_texevents_mips_released(void);
void vicious_gpu_texevents_mips_record_made(void);
void vicious_gpu_texevents_mips_band_set(uint8_t old, uint8_t band);

#ifdef __cplusplus
}
#endif
