// The flags ray tracing structures are built with (buildflags.h). Header only:
// links nothing new.
#include <cstdint>
#include <cstdio>

#include "gpu/rt/buildflags.h"

using vicious::gpu::rt::build_flags;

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
void test_rt_build_flags() {
    check(build_flags(true, 0x4 | 0x1) == (0x8 | 0x1), "build flags: a top level is built fast");
    check(build_flags(true, 0x4 | 0x1 | 0x20) == (0x8 | 0x1 | 0x20), "build flags: its update as its build");
    check(build_flags(false, 0x8 | 0x2 | 0x10) == (0x4 | 0x2 | 0x10), "build flags: a bottom level never refitted");
    check(build_flags(false, 0x8 | 0x1) == (0x8 | 0x1), "build flags: a refitted one keeps the title's");
    check(build_flags(false, 0x8 | 0x1 | 0x20) == (0x8 | 0x1 | 0x20), "build flags: and its update");
    check(build_flags(false, 0x0) == 0x4 && build_flags(false, 0x4) == 0x4, "build flags: none, and set already");
}

int test_rt_build_flags_failures() { return failures; }
