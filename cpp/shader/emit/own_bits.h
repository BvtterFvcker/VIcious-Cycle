// Wave ORs that only steer a loop over each lane's own bits.
//
// The title's light loops are "scalarised": the lanes' light masks are ORed
// over the wave and the wave walks the set bits of the result together, each
// lane working only where its own mask has the bit:
//
//   merged = WaveActiveBitOr(mask);            // over the lanes that run
//   while (merged != 0) {
//       bit = firstbitlow(merged);
//       if (mask & (1 << bit)) { ... }         // the body
//       merged ^= 1 << bit;
//   }
//
// A console wave64 program in two host waves of 32 cannot exchange the
// halves' ORs where not every lane runs (a group barrier must be reached by
// every thread). It does not have to: as one thread runs it, the loop visits
// the bits of `merged` in rising order and does something only at the bits of
// the thread's own mask, so any `merged` that holds the thread's own bits
// gives that thread the same run. The host wave's own OR is such a value.
//
// That holds only if the OR is used for nothing else, and if a round of the
// loop at a bit the thread does not have leaves nothing behind. find() proves
// both for each wave OR, with no instruction sequence taken on trust:
// - the OR and what derives from it as "the bits still to visit" (copies,
//   the loop's join, the first-lane read of it, the set less the visited bit)
//   are read only by the loop's own steps: the test for an empty set, the
//   lowest set bit, the removal of that bit, the test that ends the loop;
// - the lane's test is its own bit of the very value that was ORed, and "the
//   body" is what a lane only reaches with that test true in the same round;
// - outside the body the loop has no side effect and no cross-lane step,
//   writes nothing that is read after the loop or carried into a later round,
//   and is left only by the test for "no bits left";
// - no lane mask that depends on the test is used outside the round that
//   made it.
//
// Anything else is refused there as before ("a wave reduction where not every
// lane runs") and left to the forms of the program in which every lane runs
// that code, where the halves do exchange.
#pragma once

#include <unordered_set>

#include "shader/ir/ir.h"
#include "shader/structure/structure.h"

namespace vicious::shader::emit::own_bits {

// What find() proved.
struct OwnBits {
    // Wave ORs (the values their sections leave) a host wave may take over
    // its own lanes.
    std::unordered_set<ir::Value> totals;
    // VGPR values of those loops that every lane of a host wave holds alike
    // (the bits still to visit): a first-lane read of one is the lane's own
    // value.
    std::unordered_set<ir::Value> alike;
};

// The wave ORs of `p` that only steer a loop over each lane's own bits.
OwnBits find(const ir::Program& p, const structure::Structured& st);

}  // namespace vicious::shader::emit::own_bits
