// Where the title's update and render threads spend their time (simsample.cpp).
#pragma once

#include <cstdint>
#include <vector>

#include "app/image.h"

namespace vicious::app::simsample {

// Starts the sampler for the title in the image at `base` (its sections, for
// .text and .pdata). Call once, at load.
void start(uintptr_t base, const std::vector<image::Section>& sections);

// From the in-game tick's hook (hooks.cpp), on the update thread: the thread
// to sample.
void tick();

// From frame_run_render_phases' hook (subrender.cpp), on the render thread.
void render_tick();
// Whether it runs the frame's render phases from here on.
void render_phases(bool on);

// From the title's phase recording (hooks.cpp), on any thread that records
// the title's command lists: noted once a thread, the first 16 sampled
// (`VICIOUS_SIM_SAMPLES_RECORDERS=0` leaves them out).
void record_tick();

}  // namespace vicious::app::simsample
