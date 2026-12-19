// The frame-ahead ring's checks (cpp\gpu\queue\: ahead): the values the
// title's frame-end wait waits for, and fence values compared on 56 bits.
// Header only: no queue library is linked (its modules call the host).
#include <array>
#include <cstdint>
#include <cstdio>

#include "gpu/queue/queue.h"

using namespace vicious::gpu::queue::ahead;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

constexpr uint64_t NONE = UINT64_MAX;

}  // namespace

void test_queue_frame_end_waits() {
    using W = std::array<uint64_t, 2>;
    check(ring_waits(7, 6, W{60, 50}, 70) == W{60, NONE}, "the frame end waits for the previous value");
    check(ring_waits(0, 0, W{NONE, NONE}, 1) == W{NONE, NONE}, "an empty ring waits for nothing");
    check(ring_waits(7, 6, W{NONE, 50}, 70) == W{NONE, NONE}, "a skipped entry is not waited for");
}

void test_queue_values_on_56_bits() {
    check(reached(5, 5), "a value reaches itself");
    check(reached(6, 5), "a later value reaches an earlier one");
    check(!reached(4, 5), "an earlier value does not reach a later one");
}

int test_queue_failures() { return failures; }
