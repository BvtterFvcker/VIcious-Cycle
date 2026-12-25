// Render phases taken longest first (phaseorder.cpp).
#pragma once

#include <cstddef>
#include <cstdint>

namespace vicious::app::phaseorder {

// Places the scheduling for the title in the image at `base`, whose render
// phases `workers` recording threads take. Call
// once the recording threads are placed and the frame hook with them
// (subrender.cpp), before the title runs.
void install(uintptr_t base, size_t workers);

// After each frame_run_render_phases (subrender.cpp): the wakes still held
// back go out, and now and then a line of what was reordered.
void frame_end();

}  // namespace vicious::app::phaseorder
