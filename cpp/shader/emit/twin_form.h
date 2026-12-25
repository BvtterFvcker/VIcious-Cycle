// The twin form: a console wave64 compute program on a host of 32-lane waves
// rewritten so that one host wave is one console wave, each host lane running
// two console lanes (shader/twin). Exact where the other forms of a program
// that needs 64 lanes are not; it costs about twice the ALU and registers of
// an exact 64-lane run. emit_forms tries it after the forms without
// early-outs and skips, before the exact ladder.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "shader/dxbc/dxbc.h"
#include "shader/emit/emit.h"
#include "shader/native/native.h"

namespace vicious::shader::emit {

// Whether `c`, a program that needs 64 lanes, takes the twin form before any
// other: every shadow-mask and shadow-ray program (twin_form.cpp's
// kTwinnedByDefault), which otherwise take the approximate form (a tile-wide
// result made of half-tile ones: blocky shadows).
bool twin_wanted(const dxbc::Container& c);

// Whether `c`, a program every exact form left at 64 lanes, takes the twin
// form before the forms that split the console wave between two host waves
// (each deciding wave-wide values for its half: half-tile results in blocks):
// every program but the particle light atlas, which costs less as two host
// waves.
bool twin_for_split(const dxbc::Container& c);

// `native` (a console wave64 compute program of `c`) in the twin form:
// rewritten, structured, its resources traced and its interface raised, and
// lowered with_folded. Throws ir::Error where it does not translate so.
HostShader twin_form(const dxbc::Container& c, const native::NativeProgram& native);

// A program that reached the twin form, for the tally: taken (no error) or
// refused with `refused`. A program taken once counts as taken.
void note_twin(uint64_t hash, const ir::Error* refused);

// The tally of programs that reached the twin form in this process: how many
// took it, how many were refused and the first refusal's program and reason.
// None before any program reached it.
std::optional<std::string> twin_summary();

}  // namespace vicious::shader::emit
