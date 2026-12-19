// The ray tracing build flags VICIOUS_RT_FAST_TRACE gives the host
// (renderfast.h). Header only: links nothing new.
#include <cstdint>
#include <cstdio>

#include "gpu/commands/renderfast.h"

using vicious::gpu::commands::fast_trace_flags;

namespace {
int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}
}  // namespace

// ALLOW_UPDATE 0x1, ALLOW_COMPACTION 0x2, PREFER_FAST_TRACE 0x4,
// PREFER_FAST_BUILD 0x8, MINIMIZE_MEMORY 0x10, PERFORM_UPDATE 0x20.
void test_renderfast_trace_flags() {
    check(fast_trace_flags(0, false, 0x9) == 0x9 && fast_trace_flags(0, true, 0x9) == 0x9, "fast trace: off keeps");
    check(fast_trace_flags(1, false, 0x8 | 0x2 | 0x10) == (0x4 | 0x2 | 0x10), "fast trace: bottom, never refitted");
    check(fast_trace_flags(1, false, 0x8 | 0x1) == (0x8 | 0x1), "fast trace: bottom, refittable kept");
    check(fast_trace_flags(1, false, 0x8 | 0x1 | 0x20) == (0x8 | 0x1 | 0x20), "fast trace: bottom update kept");
    check(fast_trace_flags(1, true, 0x8 | 0x1) == (0x4 | 0x1), "fast trace: top");
    check(fast_trace_flags(1, true, 0x8 | 0x1 | 0x20) == (0x4 | 0x1 | 0x20), "fast trace: top update");
    check(fast_trace_flags(2, false, 0x8 | 0x1 | 0x20) == (0x4 | 0x1 | 0x20), "fast trace: all");
    check(fast_trace_flags(2, false, 0x0) == 0x4, "fast trace: all, no flags");
    check(fast_trace_flags(1, false, 0x4) == 0x4, "fast trace: already fast trace");
}

int test_renderfast_failures() { return failures; }
