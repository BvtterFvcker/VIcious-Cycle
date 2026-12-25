// The longest render phases split in parts that record at once, and the phases
// the frame waits on run first (phasesplit.cpp).
#pragma once

#include <cstddef>
#include <cstdint>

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

// What a phase is to the split, this frame.
enum class Part : uint8_t {
    None,
    A1, A2, B, C, D,  // lighting's, when it is split
    P11_A, P11_B,  // phase 11's, when it is split
    P69_A, P69_B, P69_C, P70_A, P70_B,  // the shares of phases 69 and 70's lists, when they are split
    Lighting,      // lighting whole
    RayTracing,    // phase 78
};
// The parts phases are split in.
constexpr size_t PARTS_SPLIT = 12;

// `phase`, a phase object whose function is at `rva` in the image, of id `id`.
Part part_of(uintptr_t phase, uintptr_t rva, uint32_t id);
// What stands for one of them until it has been timed, in microseconds.
constexpr uint32_t first_weight(Part part) {
    constexpr uint32_t US[1 + PARTS_SPLIT] = {0,     5'000, 6'000, 7'500, 5'500, 2'000, 4'800,
                                                5'200, 8'000, 8'000, 8'000, 5'500, 5'500};
    return US[size_t(part)];
}
// Whether it may start now: the added parts of phases 11, 69 and 70 only once
// the first has started (the phase may wait on another; the parts do not), and
// lighting's parts C and D only once A1 is done and A2 is past marker 0x47, D
// also once B is done (each would hold its recording thread waiting for them:
// 15 ms of a busy frame).
bool may_start(Part part);

// A recording thread's run of one phase, around the title's run of it
// (phaseorder.cpp's hook): the part this thread plays, the waits that go
// with it, its priority and the frame's heap pass left to other threads.
void run_begin(Part part);
void run_end(Part part, uint64_t us);

}  // namespace vicious::app::phasesplit
