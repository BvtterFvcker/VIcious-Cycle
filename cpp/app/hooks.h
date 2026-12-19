// Hooks in the title's own code (hooks.cpp), each placed before the title
// runs: part 1 (7.1d) and part 2 (7.1e).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "bridge/game.h"
#include "bridge/gpumirror.h"

namespace vicious::app::hooks {

void constant_uploads(std::string_view blake3_hex, uintptr_t base);
void capacities(std::string_view blake3_hex, uintptr_t base);
// Empty, or the error that stops the run. `budget` in bytes, 0 for none.
std::string stream_pager(std::string_view blake3_hex, uintptr_t base, uint64_t budget);
void streamed_final(std::string_view blake3_hex, uintptr_t base);
void render_phases(std::string_view blake3_hex, uintptr_t base);
void render_phases_create(std::string_view blake3_hex, uintptr_t base);
void reflex(std::string_view blake3_hex, uintptr_t base);
// The pager's windows as the title's globals hold them now; false (and
// zeros) before streamed_final stored where they are.
bool pager_windows(vicious_gpu_streamed_windows* out);

// Part 2 (step 7.1e).
void wcheap_final(std::string_view blake3_hex, uintptr_t base);
bool camera_source(std::string_view blake3_hex, uintptr_t base);
void dlss_not_used(std::string_view why);
bool upscaler_mode(uintptr_t base, const vicious_game_hooks_upscaler_mode& mode);
bool bvh_memory(std::string_view blake3_hex, uintptr_t base);
void view_pool_free(std::string_view blake3_hex, uintptr_t base);
void stream_band_choice(std::string_view blake3_hex, uintptr_t base);
void rain_height_range(std::string_view blake3_hex, uintptr_t base);
void settings(std::string_view blake3_hex, uintptr_t base);
void video_planes(std::string_view blake3_hex, uintptr_t base);
#ifdef VICIOUS_DIAGNOSTICS
void mip_counts(std::string_view blake3_hex, uintptr_t base);
void speech(std::string_view blake3_hex, uintptr_t base);
#endif

}  // namespace vicious::app::hooks

extern "C" {
// For the run (cpp\app\run.cpp).
void vicious_app_hooks_constant_uploads(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_capacities(const char* blake3_hex, size_t hex_len, size_t base);
// Null when placed, else the error's text (`*len` bytes, alive for the run).
const char* vicious_app_hooks_stream_pager(const char* blake3_hex, size_t hex_len, size_t base, uint64_t budget,
                                           size_t* len);
void vicious_app_hooks_streamed_final(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_render_phases(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_render_phases_create(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_reflex(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_wcheap_final(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_view_pool_free(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_stream_band_choice(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_settings(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_rain_height_range(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_video_planes(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_mip_counts(const char* blake3_hex, size_t hex_len, size_t base);
void vicious_app_hooks_speech(const char* blake3_hex, size_t hex_len, size_t base);
int32_t vicious_app_hooks_bvh_memory(const char* blake3_hex, size_t hex_len, size_t base);
int32_t vicious_app_hooks_upscaler_mode(const char* blake3_hex, size_t hex_len, size_t base);
int32_t vicious_app_hooks_camera_source(const char* blake3_hex, size_t hex_len, size_t base);
}
