// The wait the frame clock (frame.cpp) and the frame cap (memory/framecap.cpp)
// share.
#pragma once

#include <chrono>

namespace vicious::gpu {

// Waits until `at`: asleep up to 0.8 ms before it, then awake, as the timer
// wakes up to half a millisecond late (common.cpp).
void sleep_until(std::chrono::steady_clock::time_point at);

}  // namespace vicious::gpu
