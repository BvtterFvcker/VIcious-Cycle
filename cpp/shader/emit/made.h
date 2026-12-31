// First-lane reads of values made of scalars.
//
// The console compiler does a wave's scalar float arithmetic in VGPRs: it
// moves the scalars in, computes in every lane of EXEC, and takes the result
// back with v_readfirstlane (a light's direction normalised, a reciprocal,
// the bits of a mask still to walk kept across a loop). Every lane of EXEC
// holds the same result, a function of the scalars alone.
//
// A console wave64 program in two host waves of 32 cannot ask "the first
// lane of EXEC" of one host wave: the lane may be in the other one, and where
// EXEC is a guard a host wave may have no lane in EXEC at all. The lowering
// then makes the halves meet twice per read (who has a lane, then its value),
// and such reads stand inside the loops over lights.
//
// None of that is needed for these values: every thread can compute what the
// lanes of EXEC hold for itself, from the same instructions on the thread's
// scalars, without the guards. find() names the values for which that holds
// and the reads it serves; the lowering keeps "what the scalars make" beside
// the register's value for them and gives a read that.
//
// What is proved, per value (nothing is taken from the shape of the code):
// - it is written by a plain vector instruction (no DPP, no SDWA, no lane
//   operation, no carry) whose operands are scalars that are not lane masks,
//   constants, and such values again; or by a select (v_cndmask_b32) between
//   such operands on the result of a compare of such operands, which is one
//   answer for the wave; or it joins such values;
// - a lane that runs the instruction ran the instructions that made its
//   operands, so in a lane of EXEC the operands are what the scalars made;
// - at the read, a lane of EXEC ran the instruction that made the value;
// - where every lane runs, the console wave has a lane in EXEC: either the read
//   has no guard, or it stands behind the edge of a wave-wide branch that is
//   only taken with some lane of that EXEC. (Where only some lanes run, the
//   halves could not meet for another answer.)
//
// A condition that must still hold later is only compared with one made
// earlier where the lane bits it is built from cannot have been written again
// in between.
#pragma once

#include <cstddef>
#include <set>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "shader/ir/ir.h"
#include "shader/structure/structure.h"

namespace vicious::shader::emit::made {

// If so boulder `a` stands on each way to boulder `b` (`idom`: each one's next above).
inline bool stands_over(const std::vector<size_t>& idom, size_t a, size_t b) {
    for (;;) {
        if (a == b) return true;
        const size_t d = b < idom.size() ? idom[b] : SIZE_MAX;
        if (d == b || d == SIZE_MAX) return false;
        b = d;
    }
}

// What find() proved.
struct Made {
    // Values for which the lowering keeps what the scalars make beside the
    // register's value.
    std::unordered_set<ir::Value> needed;
    // Compares (block, instruction) of such values that a select among them
    // reads: lowered from what the scalars make of their operands.
    std::set<std::pair<size_t, size_t>> compares;
    // The first-lane reads (block, instruction) that are given it.
    std::set<std::pair<size_t, size_t>> reads;
};

// Whether `name` writes 16 bits of its destination and keeps the rest.
bool partial(std::string_view name);

// The registers an instruction reads as operands and, for one that adds into
// its destination (v_fmac_f32 and the like), the destination: its old value
// is an operand there, which the lowering reads as one.
std::vector<ir::Reg> operands(const ir::Program& p, const ir::Inst& inst);

// The values made of scalars and the first-lane reads they serve. `all`: per
// block, whether every lane runs it.
Made find(const ir::Program& p, const structure::Structured& st, const std::vector<bool>& all);

}  // namespace vicious::shader::emit::made
