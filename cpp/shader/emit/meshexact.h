// Where a mesh program tells the host its own vertex and primitive counts
// instead of the declared maxima.
//
// The console program sends its counts from thread 0 in one allocation
// request (s_sendmsg 9, m0 = vertices | primitives << 12), inside a branch
// only thread 0 takes; DXIL wants one setMeshOutputCounts that dominates
// every output write, with the same values in every thread. The two count
// values are made in the block before that branch, which every lane runs
// (plan): the call goes at that block's exit (Lower::mesh_counts_at). A
// program without a plan keeps the maxima.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_set>

#include "shader/ir/ir.h"

namespace vicious::shader::emit::meshexact {

// Where the counts are and where the call goes.
struct Plan {
    // IR block D: the request block's immediate dominator; the call goes at
    // its exit.
    size_t block = 0;
    ir::Value vertices = 0, primitives = 0;
};

// The count plan of mesh program `p` whose exports lie in `export_blocks`, or
// none.
std::optional<Plan> plan(const ir::Program& p, const std::unordered_set<size_t>& export_blocks, uint16_t alloc_req);

}  // namespace vicious::shader::emit::meshexact
