// Jump threading for uniform diamonds. One arm can set a flag that fixes the
// join's next branch. Registers recycled on that arm then never reach the
// other successor, even if an ordinary SSA phi joins their values.
#pragma once

#include <cstddef>
#include <tuple>
#include <vector>

#include "shader/ir/ir.h"
#include "shader/structure/structure.h"

namespace vicious::shader::emit::threading {

// The edges (predecessor, join, successor) on which the join's branch is
// known: the arm's constants decide every compare it tests.
std::vector<std::tuple<size_t, size_t, size_t>> constant_edges(const ir::Program& p,
                                                               const structure::Structured& st);

}  // namespace vicious::shader::emit::threading
