// What every lane of a console wave holds alike, and where the whole wave
// stands together.
//
// A console wave64 compute program run as two host waves of 32 is exact only
// if the two halves agree on everything the console has once per wave: its
// scalar registers, and the way it goes at every branch it takes as one. The
// halves can only give each other values where both stand (a group barrier
// must be reached by every thread), so the lowering has to know
// - which blocks every lane of the console wave runs together (Alike::all):
//   no branch at which lanes may part lies between the entry and the block;
// - which values are the same in every lane of the console wave
//   (Alike::holds): a scalar made of such values, a VGPR written lane by lane
//   from them, a load at such an address, a join of them where the lanes
//   arrive together, a value the halves exchange. The compiler keeps
//   wave-uniform data in VGPRs and fetches it with v_readfirstlane; of such a
//   value each lane's own copy is the first lane's.
//
// The two depend on each other, so they are found together as the greatest
// fixed point: everything is taken to be alike and the wave to stay
// together, and whatever a rule does not carry is struck until nothing
// changes. That is sound because each rule only relies on what happened
// earlier in the wave's run.
//
// Scalars count too: a scalar joined behind a branch lanes take differently,
// carried out of a loop lanes leave at different rounds, or taken from one
// host wave only makes a branch on it one at which lanes may part, so no
// barrier is put behind it.
//
// Only used for the programs by_hash names (its `alike` rule).
#pragma once

#include <cstddef>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "shader/ir/ir.h"
#include "shader/structure/structure.h"

namespace vicious::shader::emit::alike {

// A natural loop: its blocks, and its blocks that end in a branch with a way
// out.
struct Loop {
    size_t header = 0;
    std::vector<bool> blocks;
    std::vector<size_t> exits;
};

// The loops of `p` as `st` structures it, outer ones first.
std::vector<Loop> loops_of(const ir::Program& p, const structure::Structured& st);

class Alike {
public:
    // Whether `v` is the same in every lane of the console wave that reads it
    // in block `at`.
    bool holds(ir::Value v, size_t at) const;

    // The branches (by block) at which lanes may part whose regions hold a
    // block of `needs`, keeping those on a lane mask (the wave's decision is
    // one the halves can vote on).
    std::optional<std::vector<size_t>> branches_around(const structure::Structured& st,
                                                       const std::vector<size_t>& needs) const;

    // Per block closed by a branch: the whole wave goes one way.
    std::vector<bool> together;
    // Per block: every lane of the console wave that has not ended runs it
    // together.
    std::vector<bool> all;

    // Values (scalars, SCC, VGPR dwords) alike in every lane of the console
    // wave where they are written.
    std::unordered_set<ir::Value> same;
    // Block writing each value (none: a program input).
    std::unordered_map<ir::Value, size_t> def;
    std::vector<Loop> loops;
    // Per block: the loops it lies in.
    std::vector<std::vector<size_t>> inside;
    // Per loop: every branch out of it is taken by the whole wave.
    std::vector<bool> left_together;
    // Per branch block: the blocks only reached one way from it (its region).
    std::vector<std::pair<size_t, std::vector<bool>>> regions;

private:
    bool one_round(ir::Value v, size_t at) const;
};

// The analysis of `p` as `st` structures it. `own_reads`: v_readfirstlane
// results that are the lane's own value by another rule (a waterfall loop's
// descriptor dwords), which differ from lane to lane. None with an indirect
// exit.
std::optional<Alike> find(const ir::Program& p, const structure::Structured& st,
                          const std::vector<ir::Value>& own_reads);

}  // namespace vicious::shader::emit::alike
