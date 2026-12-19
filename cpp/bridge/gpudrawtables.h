/* The draw state's tables and diagnostics' text (cpp\gpu\draw\drawtables.cpp,
 * drawtext.cpp): what they ask of the host (cpp\gpu\host\), the capture and
 * the pick watch (cpp\gpu\diag\) and the descriptor watch
 * (cpp\gpu\present\shows.cpp). */
#ifndef VICIOUS_BRIDGE_GPUDRAWTABLES_H
#define VICIOUS_BRIDGE_GPUDRAWTABLES_H

#include <stddef.h>
#include <stdint.h>

#include "bridge/gpulist.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the host ---- */

/* `host::CARD_CONSTANTS[which]` counts one. */
void vicious_gpu_card_constants_add(size_t which);
/* `host::CONSTANTS_IN_PLACE` counts one. */
void vicious_gpu_constants_in_place_add(void);
/* `host::flights_write`: flights in the air may write title memory
 * `[from, to)`. */
int32_t vicious_gpu_flights_write(size_t from, size_t to);

/* ---- capture.cpp ---- */

/* `capture_listed`: frame `n` is listed in VICIOUS_CAPTURE_FRAMES (or
 * captured otherwise). */
int32_t vicious_gpu_capture_listed(uint64_t n);

/* A follow of `VICIOUS_DUMP_DRAW_BYTES` (`capture_Follow`), its texts
 * borrowed while the program runs. */
typedef struct vicious_gpu_capture_follow {
    const uint8_t* target;
    size_t target_len;
    const uint8_t* source;
    size_t source_len;
    uint64_t word;
    uint64_t mask;
    uint64_t scale;
    uint64_t len;
    uint64_t count;
    uint64_t stride;
    uint32_t shift;
    /* `pick`: 0 none, else its four values. */
    uint32_t has_pick;
    uint32_t pick_user;
    uint32_t pick_shift;
    uint64_t pick_slot_mask;
    uint64_t pick_element_mask;
} vicious_gpu_capture_follow;

/* A text of the caller's, read for the call. */
typedef struct vicious_gpu_draw_text {
    const uint8_t* text;
    size_t len;
} vicious_gpu_draw_text;

/* A view `capture_draw_bytes` reads (`capture_ByteView`): `buffer` null:
 * not read, `text` why; else the host buffer (borrowed for the call), the
 * offset there, `text` what it is, and the bytes it holds from there. */
typedef struct vicious_gpu_byte_view {
    vicious_gpu_draw_text label;
    vicious_gpu_draw_text note;
    vicious_gpu_draw_text text;
    uint64_t address;
    uint64_t len;
    void* buffer;
    uint64_t offset;
    uint64_t held;
} vicious_gpu_byte_view;

#ifdef VICIOUS_DIAGNOSTICS
/* `capture_last_op`. */
uint64_t vicious_gpu_capture_last_op(void);
/* The last line set back after notes that do not count. */
void vicious_gpu_capture_keep_op(uint64_t last);
/* `capture_probe_cells` on the host command list `list` of `texture` (both
 * borrowed): the grid's first slot; 0 if none was read. */
int32_t vicious_gpu_capture_probe_cells(void* list, void* texture, uint64_t* slot);
/* `capture_cells_of_draw`. */
void vicious_gpu_capture_cells_of_draw(uint64_t op, size_t target, uint64_t before, uint64_t after);
/* `capture_bytes_wanted`: 0 for none; else `sink` takes each entry (its hash
 * and follows, read for the call). */
int32_t vicious_gpu_capture_bytes_wanted(void (*sink)(void* ctx, const uint8_t* hash, size_t hash_len,
                                                          const vicious_gpu_capture_follow* follows, size_t n),
                                              void* ctx);
/* `capture_draw_bytes` before line `op` of `list`'s frame (the host
 * list, borrowed), of the stage named `stage`. */
void vicious_gpu_capture_draw_bytes(const void* list, uint64_t op, const uint8_t* stage, size_t stage_len,
                                         const vicious_gpu_draw_text* notes, size_t notes_n,
                                         const vicious_gpu_byte_view* views, size_t views_n);

/* ---- pickwatch.cpp ---- */

/* `pickwatch_wanted` (`VICIOUS_WATCH_PICKS`): its parts, borrowed while the
 * program runs. */
typedef struct vicious_gpu_pickwatch {
    const uint8_t* hash;
    size_t hash_len;
    const uint32_t* offsets;
    size_t offsets_n;
    uint32_t user;
    uint32_t heap_slot;
    uint32_t heap_dword;
    /* `constants`: 0 none, else the view and the byte. */
    uint32_t has_constants;
    uint32_t constants_slot;
    uint32_t constants_dword;
    uint32_t constants_byte;
    uint32_t pad;
} vicious_gpu_pickwatch;
/* 0: not set or not readable. */
int32_t vicious_gpu_pickwatch_wanted(vicious_gpu_pickwatch* out);
/* `pickwatch_pick_changed`, the key `HostHeap::pick_key`'s four. */
int32_t vicious_gpu_pickwatch_pick_changed(uint64_t table, uint32_t offset, uint32_t slot, uint64_t made,
                                                size_t kept, uint64_t title, uint32_t ready);
void vicious_gpu_pickwatch_say_pick(const uint8_t* program, size_t program_len, uint64_t table, uint32_t offset,
                                         uint32_t slot, const uint8_t* holds, size_t holds_len);
/* `pickwatch_floats` of four floats at `values`. */
void vicious_gpu_pickwatch_floats(const uint8_t* program, size_t program_len, uint64_t table,
                                       const float* values);

#endif

#ifdef __cplusplus
}
#endif

#endif
