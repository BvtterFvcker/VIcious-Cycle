// The checks of what is kept spare between frames (cpp\gpu\memory\spares.h):
// when a command allocator goes instead of back, how many go that nothing
// needed, and when a spare draw state is kept. Header only.
#include <cstdint>
#include <cstdio>

#include "gpu/memory/spares.h"

using namespace vicious::gpu::memory;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

}  // namespace

void test_spares_allocators() {
    const AllocatorCap cap;
    using E = AllocatorEnd;
    check(allocator_end(cap, 0, 20, 5, 13) == E::Kept, "a play frame's allocator goes back");
    check(allocator_end(cap, 0, 512, 5, 13) == E::Kept, "one at the most lists goes back");
    check(allocator_end(cap, 0, 513, 5, 0) == E::Grown, "one past the most lists goes, needed or not");
    check(allocator_end(cap, 0, 20, 5, 95) == E::Kept, "the last place among the free ones is taken");
    check(allocator_end(cap, 0, 20, 5, 96) == E::Many, "one past the most free ones goes");
    check(allocator_end(cap, 0, 20, 1024, 16) == E::Old, "an old one goes with others free");
    check(allocator_end(cap, 0, 20, 1024, 15) == E::Kept, "an old one stays while few are free");
    check(allocator_end(cap, 5, 20, 1024, 16) == E::Kept, "ones made together do not go together");
    check(allocator_end(cap, 5, 20, 1029, 16) == E::Old, "each goes in its turn");
}

void test_spares_unneeded() {
    const AllocatorCap cap;
    check(allocators_unneeded(cap, 0) == 0, "none goes where all were needed");
    check(allocators_unneeded(cap, 16) == 0, "the spare ones stay");
    check(allocators_unneeded(cap, 49) == 33, "those past the spare ones go");
}

void test_spares_states() {
    constexpr uint64_t MB = 1 << 20;
    check(spare_state_kept(0, 0, 200 * MB, 1024), "the first few are kept whatever they hold");
    check(spare_state_kept(127, 64 * MB, MB, 1024), "the last of the first few is kept");
    check(!spare_state_kept(128, 64 * MB, 1, 1024), "past them the bytes count");
    check(spare_state_kept(128, 63 * MB, MB, 1024), "one that just fits is kept");
    check(spare_state_kept(1023, 0, 0, 1024), "the last place is taken");
    check(!spare_state_kept(1024, 0, 0, 1024), "never more than the most");
    check(spare_states_unneeded(128) == 0, "the first few stay, needed or not");
    check(spare_states_unneeded(396) == 268, "those past them that nothing needed go");
}

int test_spares_failures() { return failures; }
