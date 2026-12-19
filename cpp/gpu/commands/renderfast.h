// Small render-side CPU fast paths, each off by default behind its own
// switch, with a report mode first (renderfast.cpp).
#pragma once

#include <cstdint>

namespace vicious::gpu::commands {

// D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS.
constexpr uint32_t RT_ALLOW_UPDATE = 0x1;
constexpr uint32_t RT_PREFER_FAST_TRACE = 0x4;
constexpr uint32_t RT_PREFER_FAST_BUILD = 0x8;
constexpr uint32_t RT_PERFORM_UPDATE = 0x20;

// `flags` (the title's) under `mode`: PREFER_FAST_TRACE in place of
// PREFER_FAST_BUILD (the two exclude each other); ALLOW_UPDATE,
// ALLOW_COMPACTION, MINIMIZE_MEMORY and PERFORM_UPDATE as asked. Takes only
// the level and ALLOW_UPDATE, which a structure's build and its updates
// share, so an update keeps its build's flags.
inline uint32_t fast_trace_flags(uint8_t mode, bool top, uint32_t flags) {
    const bool on = mode == 1 ? (top || (flags & RT_ALLOW_UPDATE) == 0) : mode == 2;
    return on ? ((flags & ~RT_PREFER_FAST_BUILD) | RT_PREFER_FAST_TRACE) : flags;
}

}  // namespace vicious::gpu::commands
