// Console wave64 compute programs on hosts of 32-lane waves, exactly: each
// host lane runs two console lanes.
//
// rewrite turns a console wave64 compute program into a wave32 program with
// the same effects, which the exact wave32 path (structurisation and
// lowering) then translates as it translates any other:
//
// - Host lane t of a host wave runs console lanes t and t + 32 of one console
//   wave. VGPR v of console lane t + 32 is VGPR v + N of host lane t (N: the
//   program's VGPR count), its twin.
// - The console's EXEC lives in a spare SGPR pair, E. Each run of vector
//   instructions runs twice: under EXEC = E.lo (console lanes 0-31) on the
//   registers as they are, then under EXEC = E.hi (lanes 32-63) on the twins.
//   The second copy of an instruction with an implicit VCC (a compare, a
//   carry, v_cndmask_b32) is its VOP3 form naming VCC's upper dword; where no
//   such form exists (DPP, SDWA) VCC's dwords swap places around it.
// - A lane mask stays a 64-bit value in its register pair: the low dword
//   holds lanes 0-31 (the first run's ballot), the high dword lanes 32-63
//   (the second run's). Scalar code on masks is the console's, split into
//   dwords where the IR of a wave32 program would take a 64-bit operation for
//   a number.
// - Branches stay the console's scalar ones; a test of a 64-bit mask
//   (s_cbranch_execz, vccz) tests both dwords.
// - Lane reads go to the twin that holds the lane (v_readlane, v_writelane,
//   v_readfirstlane); v_mbcnt counts the low dword's bits for the upper half.
//   DPP, ds_swizzle and v_permlane(x)16 stay within 32-lane halves on the
//   console too.
// - Thread ids are relabelled: the host group has half the console's threads
//   (rounded up to whole host waves) in one dimension; host thread h runs
//   console threads (h / 32) * 64 + h % 32 and that + 32, whose ids the
//   program's prologue computes into v0-v2 and their twins.
//
// The machine words of an upper copy keep the console's VGPR numbers; the
// twins are named through VGPR bases the code ends with (bases.h).
//
// One host wave stands for one console wave, so a group barrier, LDS and the
// thread-group information are the console's as they are. A program the
// rewrite does not cover (an operation it refuses) is left to the other
// forms.
#pragma once

#include <cstdint>

#include "shader/native/native.h"

namespace vicious::shader::twin {

// What rewrite made of a program.
struct Twinned {
    native::NativeProgram program;
    uint16_t console_vgprs = 0;
    uint32_t host_threads = 0;
};

// `native` (a console wave64 compute program) as a wave32 program of the same
// effects for a host of 32-lane waves. Throws ir::Error (unsupported, at the
// console offset) for what the rewrite does not cover.
Twinned rewrite(const native::NativeProgram& native);

// VICIOUS_WAVE_FOLDED_RELATIVE (on unless 0 or off, read once; in
// translator.h's SWITCHES): the rewrite takes the M0-relative register moves
// (v_movrels_b32, v_movreld_b32, v_movrelsd_b32); off, it refuses them.
bool relative_moves_on();

}  // namespace vicious::shader::twin
