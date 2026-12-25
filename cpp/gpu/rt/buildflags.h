// The flags the host builds ray tracing structures with (rthooks.cpp).
#pragma once

#include <cstdint>

namespace vicious::gpu::rt {

// D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS.
constexpr uint32_t ALLOW_UPDATE = 0x1;
constexpr uint32_t PREFER_FAST_TRACE = 0x4;
constexpr uint32_t PREFER_FAST_BUILD = 0x8;
constexpr uint32_t PERFORM_UPDATE = 0x20;

// `flags` (the title's) with the preference that suits what the structure is
// for (the two exclude each other; neither changes what a ray hits): a fast
// build for top levels, built again every frame; a fast trace for bottom
// levels never refitted, built once and traced every frame; the title's own
// for bottom levels it refits. It takes only the level and what a structure's
// build and its updates share, so an update keeps its build's flags.
inline uint32_t build_flags(bool top, uint32_t flags) {
    if (top) return (flags & ~PREFER_FAST_TRACE) | PREFER_FAST_BUILD;
    const bool refitted = (flags & (ALLOW_UPDATE | PERFORM_UPDATE)) != 0;
    return refitted ? flags : (flags & ~PREFER_FAST_BUILD) | PREFER_FAST_TRACE;
}

}  // namespace vicious::gpu::rt
