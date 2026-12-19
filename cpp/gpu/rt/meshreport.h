// The mesh count report (VICIOUS_MESH_EXACT=report or verify): how many
// vertex and primitive slots mesh groups use of the declared maxima the host
// is told today, and in verify the counters that must stay zero before the
// exact counts go live.
//
// A translation made with the switch has thread 0 of each group add its
// counts to one of 64 buckets of a buffer every view heap shows at one slot
// (shader/emit/shader.h, mesh_report_slot; `show`). The buffer lies in memory
// the CPU maps; the cells are running sums (wrapping 32-bit), which the
// report takes the differences of every 5 s and at exit, never clearing
// them (no race with the card's adds).
//
// With VICIOUS_MESH_EXACT=1 there is no buffer; the translation tally
// (programs by class) is still printed every 5 s while it changes, and at
// exit.
#pragma once

#include <cstdint>
#include <string_view>

#include "bridge/gpurt.h"
#include "gpu/descriptor/host.h"

namespace vicious::gpu::rt::meshreport {

inline constexpr std::string_view TARGET = "vicious_gpu::meshreport";

// Shows the report's buffer in view heap `heap` at the slot shaders add
// through, if the switch counts and `first_dynamic`, the heap's first
// dynamic slot, puts that slot where shaders know it. Also starts the report
// (any mode but off), once.
void show(descriptor::HostHeap& heap, uint32_t first_dynamic);
// Whether the view heaps keep the report's slot out of the dynamic ones.
bool reserves_slot();

}  // namespace vicious::gpu::rt::meshreport
