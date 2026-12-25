// Which values of a program are whole numbers or bit masks, told from how
// they are made, not from how they look.
//
// The words of a picture carry no type in the machine code: a store of a bit
// mask and a store of a float are the same instruction. What scrubs NaN from
// stored floats (lower_image.cpp) must leave a mask alone whose bits happen to
// spell one: 0x7FC00000 is the quiet NaN, and as well the mask of the nine
// depth slices 22 to 30.
#pragma once

#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "shader/ir/ir.h"

namespace vicious::shader::emit {

class WholeNumbers {
public:
    // `compute`: a compute program, whose vector registers hold the thread's
    // place in its group at the start, or nothing.
    WholeNumbers(const ir::Program& p, bool compute) : p(p), compute(compute) {}

    // Whether everything `v` may hold comes from whole number instructions
    // (shifts, counts, sums, compares of them, atomics of group memory and
    // what was stored where those work), copied, chosen between or combined
    // bit by bit; constants say nothing. False when any of it is not known.
    // Every write to a vector register also names what the register held, for
    // the lanes that do not run it: mostly what is left of another variable,
    // so it is asked only where the write itself says nothing.
    bool holds(ir::Value v);
    // The instruction that made the last answer false (for the check in tests).
    std::string_view stopped_by;

private:
    struct Def {
        size_t block = 0;
        size_t inst = 0;
        bool phi = false;
    };
    // A store to group memory or an atomic on it, by the byte offset in the
    // instruction.
    struct Shared {
        std::vector<ir::Value> stored;
        bool whole = false;    // a whole number atomic works there
        bool other = false;    // a float atomic, or a store not read here
    };
    void index();
    bool run_of_ones(const ir::Inst& in, const gfx10::Operand& o, int depth) const;

    const ir::Program& p;
    const bool compute;
    bool indexed = false;
    std::unordered_map<ir::Value, Def> defs;
    std::unordered_set<ir::Value> starts;  // the vector registers' values at the start
    std::unordered_map<uint32_t, Shared> shared;
    std::unordered_map<ir::Value, bool> known;
};

}  // namespace vicious::shader::emit
