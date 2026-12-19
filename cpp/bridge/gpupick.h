// Diagnostics builds: the pick (cpp\gpu\diag\pick.cpp). Aim the reticle at
// something and press F6 or Numpad 0; the draws that reached the pixel under
// it in the next frame are written to the log.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The pick's key was pressed (cpp\hle\input\hub.cpp): the next frame is the
// pick frame.
void vicious_gpu_pick_key(void);
// Once a present (cpp\gpu\host\hostshow.cpp): the pick's steps, and its
// report about thirty presents after the pick frame.
void vicious_gpu_pick_frame(void);
// Whether draws recorded now are cut to their viewport's centre pixel and
// counted.
int32_t vicious_gpu_pick_counting(void);
// Before a draw recorded into `list` (an ID3D12GraphicsCommandList*) while
// counting, its scissors already cut: its query, begun; -1 for none.
int32_t vicious_gpu_pick_begin(void* list);
// After the draw query `i` was begun for: its count resolved, and `what`
// (UTF-8, `len` bytes) kept for the report.
void vicious_gpu_pick_end(void* list, int32_t i, const char* what, size_t len);
// Whether the reticle is drawn (overlay.cpp): VICIOUS_PICK is not 0.
int32_t vicious_gpu_pick_on(void);

#ifdef __cplusplus
}
#endif
