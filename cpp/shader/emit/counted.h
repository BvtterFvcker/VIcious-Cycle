// Loops that count to a literal: a loop whose one back edge is taken on a
// compare of a counter with a constant, where the counter starts at a
// constant and is stepped by a constant once a pass, ends after a number of
// passes the code states. The lowering leaves the iteration limit off such a
// loop: the limit is for a loop whose end depends on data, and it cut these
// short where the title counts past it (pixel programs that take 1,024
// samples a pixel were left after 128).
//
// The shape, on the IR's values: the header has one back edge, from a block
// that ends in s_cbranch_scc0 or s_cbranch_scc1; SCC there is made by
// s_cmp_* or s_cmpk_* (32 bits) of a value with a constant; that value is one
// of the header's joins plus a constant (through s_add_*, s_sub_*, s_addk_i32
// of constants and plain copies: a loop the title's compiler unrolled steps
// its counter several times a pass), and the join takes a constant from every
// entry and itself plus a constant from the back edge. The values are SSA, so
// each is that function of the join wherever its instruction stands in the
// loop; a scalar instruction runs in every thread that reaches it, so every
// thread makes the same passes.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>
#include <utility>

#include "shader/ir/ir.h"

namespace vicious::shader::emit::counted {

// A program's values by the instruction that makes each.
class Counted {
public:
    explicit Counted(const ir::Program& p);

    // The passes the loop at `header` makes each time it is entered, if it
    // counts to a literal. `back` tells the header's predecessors that are
    // back edges.
    std::optional<uint32_t> passes(size_t header, const std::function<bool(size_t)>& back) const;

private:
    const ir::Inst* inst(ir::Value v) const;
    ir::Value source(ir::Value v) const;
    std::pair<ir::Value, uint32_t> plus(ir::Value v) const;
    std::optional<uint32_t> constant(ir::Value v) const;

    const ir::Program* p_;
    std::unordered_map<ir::Value, std::pair<size_t, size_t>> made_;
};

}  // namespace vicious::shader::emit::counted
