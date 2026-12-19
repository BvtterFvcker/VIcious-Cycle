// The title's job workers woken at the main thread's task-graph joins, and
// its job pools' worker counts (jobwake.cpp).
#pragma once

#include <cstdint>
#include <string>

namespace vicious::app::jobwake {

// Places the join's hooks for the image at `base` whose BLAKE3 is `hash`
// (VICIOUS_JOIN_WAKE), and the pool maker's for the worker count line
// (VICIOUS_JOB_POOLS_LOG). Call once, at load, before title code runs.
void install(const std::string& hash, uintptr_t base);

}  // namespace vicious::app::jobwake
