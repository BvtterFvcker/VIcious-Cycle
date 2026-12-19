// The two longest render phases split in parts that record at once, and the
// phases the frame waits on run first (phasesplit.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace vicious::app::phasesplit {

// Places the splits for the title in the image at `base` (the build
// phaseorder.cpp knows, with its hook of a task's run placed). Call before
// the title runs.
void install(uintptr_t base);

// At frame_run_render_phases' start, on the render thread before the title
// takes a phase from `list`: each split phase's parts go in right after it.
void frame_begin(uintptr_t list);
// At its end (all the frame's phases have run).
void frame_end();

// For phaseorder.cpp, of a phase object (`rva`: its function's offset in the
// image): the moving average's slot of a part, or of a phase split this
// frame (500..505, past the others).
std::optional<size_t> slot(uintptr_t phase, uintptr_t rva);
// What stands for a part, or a phase split this frame, until it has been
// timed, in microseconds.
std::optional<uint32_t> first_weight(uintptr_t phase, uintptr_t rva);
// Whether a phase may start now: phase 11's second part only once the first
// has started (phase 11 may wait on another phase; the part does not).
bool may_start(uintptr_t phase);

// A recording thread's run of one phase, around the title's run of it
// (phaseorder.cpp's hook): the part this thread plays, the waits that go
// with it, its priority and the frame's heap pass left to other threads.
struct Run {
    uint8_t light = 0;  // 1 lighting's first part, 2 B, 3 C, 4 lighting whole, 5 A2
    uint8_t p11 = 0;    // 1 phase 11's first part, 2 its second, 3 phase 11 whole
    bool rt = false;    // phase 78 first
    bool raised = false;
    int priority = 0;  // the thread's priority before, when raised
    bool deferred = false;
};
Run run_begin(uintptr_t phase);
void run_end(const Run& run, uint64_t us);

}  // namespace vicious::app::phasesplit
