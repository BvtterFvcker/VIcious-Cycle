// A core of the host's own for the title's update thread (maincore.cpp).
#pragma once

namespace vicious::gpu::present {

// From vicious_gpu_reflex_tick_begin, on the update thread, each game tick.
void main_core_tick();

}  // namespace vicious::gpu::present
