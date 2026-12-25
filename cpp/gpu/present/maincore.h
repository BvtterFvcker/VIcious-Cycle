// The busiest threads' cores and the CPU line (maincore.cpp).
#pragma once

namespace vicious::gpu::present {

// From vicious_gpu_reflex_tick_begin, on the update thread, each game tick.
void update_thread_tick();

}  // namespace vicious::gpu::present
