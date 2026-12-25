// Command queues (queue.cpp): what the other C++ libraries call.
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

// Who asks for a pass over what queues hold.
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

// Runs what waiting queues hold as far as their fences have been reached,
// each queue's in the order it was given.
void release_held(Releaser by);
// What each waiting queue holds, for the stall report.
std::vector<std::string> held_report();
// Stores the low `bytes` (4 or 8) of what `what` gives at `at`.
void written_write(commands::Written what, uint8_t* at, size_t bytes);
// Frames presented so far.
uint64_t presented();

}  // namespace vicious::gpu::queue
