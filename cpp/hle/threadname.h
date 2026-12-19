// The console services' threads named for the profiler: in the profiling
// build (VICIOUS_TRACY) the name goes to Tracy, which gives the thread that
// description too; other builds name nothing.
#pragma once

#include <cstddef>

#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

namespace vicious::hle {

// Names the calling thread (`len` bytes of `name`, no terminator needed).
inline void thread_name(const char* name, size_t len) {
#ifdef VICIOUS_TRACY
    vicious_tracy_thread_name(name, len);
#else
    (void)name;
    (void)len;
#endif
}

}  // namespace vicious::hle
