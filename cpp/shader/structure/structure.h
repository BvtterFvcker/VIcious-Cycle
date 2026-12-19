// Control-flow structurisation (decision 0003): the program as one lane runs
// it, without EXEC.
//
// Lane masks (EXEC, compare and carry results, the SGPRs they are saved in)
// become per-lane booleans (Bools). A branch on a wave-wide test of a mask
// (s_cbranch_execz, vccz, SCC of a mask operation) becomes a branch on the
// lane's own bit: compiled code only skips work that lanes outside the mask
// would not change, or tests a value that is the same in every lane, so
// either way each lane can decide alone. A path-sensitive pass then proves,
// for each vector instruction, that EXEC holds in every lane that reaches it;
// what it cannot prove stays as the instruction's guard, a per-lane `if`
// around it.
//
// The control-flow graph keeps its shape and must be reducible (DXIL's only
// requirement). Helper lanes of a pixel shader count as live: on PC their
// side effects are dropped too, and what they compute is only read through
// derivatives and quad reads.
//
// A pixel program's kill is the exception to "each lane can decide alone"
// (live_quad_sources): the console clears the killed lanes from its live
// mask, leaves when no lane of the wave is live, and otherwise goes on in
// whole-quad mode (s_wqm of the live mask into EXEC), so a killed lane of a
// quad that still has a live lane runs on and its quad reads its values. The
// lane's condition for leaving is that no lane of its quad is live
// (AtomKind::QuadLive), not that its own bit is clear.
#pragma once

#include <vector>

#include "shader/ir/ir.h"
#include "shader/structure/bools.h"

namespace vicious::shader::structure {

using ir::Value;

// How a lane leaves a block. Branch: to `taken` in lanes where `when` holds.
struct LaneExit {
    ir::ExitKind kind = ir::ExitKind::End;
    Bool when = kFalse;
    size_t taken = 0;  // Jump: the target
    size_t not_taken = 0;
};

// A program as one lane runs it: same blocks, per-lane branches.
struct Structured {
    Bools bools;
    std::vector<LaneExit> exits;  // per block
    // Per block and instruction: the condition, beyond reaching it, under
    // which a lane runs a vector instruction; kNoBool when reaching it is
    // enough. Always kNoBool for scalar instructions.
    std::vector<std::vector<Bool>> guards;
    // Per block: what holds in every lane that enters it.
    std::vector<Bool> reach;
    // The lane's bit of each lane-mask value, by its low dword's value.
    std::vector<std::pair<Value, Bool>> masks;
    // Exact Wave64 pairs (low, high) for checking masks at their uses.
    std::vector<std::pair<std::pair<Value, Value>, Bool>> paired_masks;
    // Wave64 masks: (high dword's value, low dword's value).
    std::vector<std::pair<Value, Value>> highs;
    // Masks (low dwords) set only in lanes whose EXEC bit is set where they
    // are written.
    std::vector<Value> active;
    // Incoming lane boolean per predecessor edge for each Phi atom's id.
    std::vector<std::pair<Value, std::vector<Bool>>> phi_masks;
    // Blocks whose closing branch the whole wave takes together.
    std::vector<size_t> wide;
    // Per block closed by a branch on a lane mask: whether the console takes
    // it when some lane's `when` holds (1) or every lane's does (0); -1 none.
    std::vector<int8_t> wave_any;
    // SCC values a mask operation sets when some lane's bit of its result is
    // set, with that lane bit.
    std::vector<std::pair<Value, Bool>> scc_some;
    // Per block closed by an s_cbranch_execz a stripped form left out: the
    // lane's own condition for it.
    std::vector<std::pair<size_t, Bool>> left;
    // Instructions (block, index) in such a branch's region whose EXEC may
    // hold lanes that were not in EXEC at the branch.
    std::vector<std::pair<size_t, size_t>> revived;
    // Such branches (by block) whose region may hand on such an EXEC.
    std::vector<size_t> leaks;
};

// The mask values an s_wqm reads (low and high dwords): a pixel program's
// live mask, whose quads go on in whole-quad mode. Sorted, each once.
std::vector<Value> live_quad_sources(const ir::Program& p);

// The per-lane form of `p`, with the branches that close the blocks of
// `wide` kept as the console has them (one decision for the whole wave).
// `live_quads`: a pixel program's killed lanes go on with their quad (off:
// they leave at the kill on their own bit).
bool structure_wide(const ir::Program& p, const std::vector<size_t>& wide, bool live_quads, Structured& out,
                    ir::Error& error);

}  // namespace vicious::shader::structure
