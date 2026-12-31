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
void time_step(std::string_view blake3_hex, uintptr_t base);
void fresh_textures(std::string_view blake3_hex, uintptr_t base);
void first_speeds(std::string_view blake3_hex, uintptr_t base);
void capacities(std::string_view blake3_hex, uintptr_t base);
// Empty, or the error that stops the run. `budget` in bytes, 0 for none.
std::string stream_pager(std::string_view blake3_hex, uintptr_t base, uint64_t budget);
void streamed_final(std::string_view blake3_hex, uintptr_t base);
void render_phases(std::string_view blake3_hex, uintptr_t base);
void render_phases_create(std::string_view blake3_hex, uintptr_t base);
void reflex(std::string_view blake3_hex, uintptr_t base);

// A title buffer's fields the write-combined heap's events need, and a title
// lock as it is now.
vicious_gpu_wcheap_resource resource_at(size_t resource);
vicious_gpu_wcheap_lock lock_at(size_t lock);

// Part 2 (step 7.1e).
void wcheap_final(std::string_view blake3_hex, uintptr_t base);
bool camera_source(std::string_view blake3_hex, uintptr_t base);
void dlss_not_used(const std::string& why);
bool upscaler_mode(std::string_view blake3_hex, uintptr_t base);
bool bvh_memory(std::string_view blake3_hex, uintptr_t base);
void view_pool_free(std::string_view blake3_hex, uintptr_t base);
void stream_band_choice(std::string_view blake3_hex, uintptr_t base);
void sun_shadow_reach(std::string_view blake3_hex, uintptr_t base);
void rain_height_range(std::string_view blake3_hex, uintptr_t base);
void settings(std::string_view blake3_hex, uintptr_t base);
void video_planes(std::string_view blake3_hex, uintptr_t base);
void mip_hold(std::string_view blake3_hex, uintptr_t base);
#ifdef VICIOUS_DIAGNOSTICS
void mip_counts(std::string_view blake3_hex, uintptr_t base);
#endif

}  // namespace vicious::app::hooks
