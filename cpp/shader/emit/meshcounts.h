// A mesh program's own counts in place of the declared maxima
// (VICIOUS_MESH_EXACT, meshexact.h): the lowering's side.
//
// - Lower::mesh_counts_at runs at the exit of the plan's block D, which every
//   lane runs once before any export: with 1 it makes the count call and the
//   culls there; with report / verify thread 0 of the group adds the counts
//   to the report buffer.
// - The exports read the counts there (Lower::mesh_check_vertex,
//   Lower::mesh_check_primitive and the guards in export / emit_indices).
// - settled() tallies each program by class and, in verify, lowers the exact
//   form as well and compares the two.
// The Lower methods are in meshcounts.cpp.
#pragma once

#include "shader/emit/lower.h"

namespace vicious::shader::emit::meshcounts {

// A mesh program lowered with the switch set (not verify's second lowering):
// counted by class; in verify, with a plan, its exact form lowered too and
// compared (shape_mismatch when they differ: other outputs, maxima, wave
// size, a count call other than one, other numbers of output writes, or an
// exact call that does not dominate every write; or the exact form not
// lowered at all).
void settled(const Parts& parts, const Lowered& l);

}  // namespace vicious::shader::emit::meshcounts
