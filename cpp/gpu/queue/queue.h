// Command queues (queue.cpp) and VICIOUS_FRAME_AHEAD (ahead.cpp): what the
// queue's files share and what the other C++ libraries call.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "bridge/gpuqueue.h"
#include "gpu/commands/commands.h"
#include "gpu/common.h"

namespace vicious::gpu::queue {

constexpr std::string_view TARGET = "vicious_gpu::queue";

// Ticks per second of GPU timestamps (Written::GpuTimestamp).
constexpr uint64_t TIMESTAMP_FREQUENCY = 100'000'000;

// Who waits to take the release lock (RELEASE_WAITED's places).
enum class Releaser : uint32_t {
    // The title's queue calls: a submission, a wait, the release of a queue.
    Queue = 0,
    // The title's present.
    Present = 1,
    // A fence set at once by a signal (fence.cpp): the title's signal on the
    // fence, or a queue's that nothing holds back.
    Fence = 2,
    // The thread that looks at the queues after a landing (the host's).
    Helper = 3,
    // The thread that watches the memory value a queue stands at
    // (watch_values).
    Watcher = 4,
};

// Runs what waiting queues hold as far as their fences have been reached
// (`all`: all of it), each queue's in the order it was given.
void release_held(bool all, Releaser by);
// For the frame-rate line: microseconds waited to take the release lock
// since the last one, by releaser, and zeroed.
std::array<uint64_t, 5> release_waited();
// What each waiting queue holds, for the stall report.
std::vector<std::string> held_report();
// Stores the low `bytes` (4 or 8) of what `what` gives at `at`.
void written_write(commands::Written what, uint8_t* at, size_t bytes);
// Frames presented so far.
uint64_t presented();

}  // namespace vicious::gpu::queue

namespace vicious::gpu::queue::ahead {

constexpr std::string_view TARGET = "vicious_gpu::queue::ahead";

constexpr uint8_t OFF = 0;
constexpr uint8_t REPORT = 1;
constexpr uint8_t VERIFY = 2;
constexpr uint8_t ONE = 3;

// VICIOUS_FRAME_AHEAD: OFF, REPORT, VERIFY or ONE; read once.
uint8_t mode();
// Whether the switch is set at all (the cheap test every caller makes first).
inline bool on() { return mode() != OFF; }
// Whether `value` has reached `target` as the title compares fence values
// (56 bits, wrapping).
constexpr bool reached(uint64_t value, uint64_t target) { return ((value - target) & (uint64_t(1) << 55)) == 0; }
// The tagged values Frame_WaitPrevFrameFence(param) will wait for (older
// first, UINT64_MAX none): it stores `param` at slot `head & 1`, then waits
// for entries `tail..head`, skipping -1. In the steady state that is one,
// frame N-1's.
inline std::array<uint64_t, 2> ring_waits(uint32_t head, uint32_t tail, std::array<uint64_t, 2> slots,
                                          uint64_t param) {
    constexpr uint64_t NONE = UINT64_MAX;
    std::array<uint64_t, 2> out{NONE, NONE};
    if (uint32_t(head + 1u - tail) < 2) return out;
    size_t n = 0;
    uint32_t i = tail;
    while (i != head && n < 2) {
        const uint64_t value = (i & 1) == (head & 1) ? param : slots[i & 1];
        if (value != NONE) out[n++] = value;
        i++;
    }
    return out;
}

void image(size_t base);
void frame_end_hooked(bool placed);
void armed(uint64_t param);
bool frame_end(uint64_t value);
void our_wait(bool inside);
void frame_end_returned(uint64_t value, bool early);
void other_read(size_t which, uint64_t tagged);
void pushed(size_t fence, uint64_t value, std::array<uint64_t, 2> targets);
void fence_set(size_t fence, uint64_t value);
void relay_landed();
std::optional<std::array<uint64_t, 2>> copy_barrier(std::array<uint64_t, 2> completed);
void copy_sent(std::array<uint64_t, 2> completed);
std::optional<uint64_t> queue_barrier(size_t queue, std::array<uint64_t, 2> completed);
// `effects_before(ctx, fence, value)`: whether the batch lands something in
// title memory from a flight ahead of the released value's signal.
void landing(bool (*effects_before)(void* ctx, size_t fence, uint64_t value), void* ctx);
void present_number(uint64_t number);
void exit_summary();

}  // namespace vicious::gpu::queue::ahead
