// Diagnostics builds, VICIOUS_SPLIT_CHECK: a phase's last passes are recorded
// in turns by the part the title gives them (group 1) and by a part of their
// own (group 2, app/phasesplit.cpp). What their draws and dispatches read and
// draw in is kept for each group; what group 2 has that group 1 never had is
// what the cut left out.
#pragma once

#ifdef VICIOUS_DIAGNOSTICS
#include <cstdint>
#include <string>

namespace vicious::gpu::diag {
// The group this thread's draws are kept under; 0: none.
extern thread_local int32_t CUT_GROUP;
// Places of a program that are no table entry.
constexpr uint32_t CUT_ROOT = 0xffff, CUT_PIPELINE = 0xe0, CUT_TARGETS = 0xe1, CUT_STATE = 0xe2;
// What `program` has at table or root `slot`, entry `at`: 0 for nothing.
void cut_note(const std::string& program, uint32_t slot, uint32_t at, uint64_t value);
}  // namespace vicious::gpu::diag
#endif
