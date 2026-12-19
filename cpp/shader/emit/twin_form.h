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

// Whether `c` takes the twin form, from the switches (read once):
//   VICIOUS_WAVE_FOLDED unset (or another value): the programs of
//     VICIOUS_WAVE_FOLDED_ONLY when that is set, else every shadow-mask and
//     shadow-ray program (twin_form.cpp's kTwinnedByDefault), which otherwise take the
//     approximate form (a tile-wide result made of half-tile ones: blocky
//     shadows).
//   VICIOUS_WAVE_FOLDED=1: every program that gets as far, limited to those
//     of VICIOUS_WAVE_FOLDED_ONLY when that is set, but those of
//     VICIOUS_WAVE_FOLDED_SKIP (unset: the particle light atlas and the tiled
//     shadow programs, which cost less as two host waves).
//   VICIOUS_WAVE_FOLDED=0: none.
// The lists are comma-separated texts a part of the container holds (a
// program's name). Part of the translation: in translator.h's SWITCHES.
bool twin_wanted(const dxbc::Container& c);

// Whether `c`, a program every exact form left at 64 lanes, takes the twin
// form before the forms that split the console wave between two host waves
// (each deciding wave-wide values for its half: half-tile results in blocks).
// VICIOUS_WAVE_FOLDED_SPLIT (on unless 0): such programs are folded, but
// those of VICIOUS_WAVE_FOLDED_SKIP (unset: the particle light atlas and the
// tiled shadow programs), limited to those of VICIOUS_WAVE_FOLDED_ONLY when
// that is set; none under VICIOUS_WAVE_FOLDED=0. Part of the translation.
bool twin_for_split(const dxbc::Container& c);

// Whether `c`, a program every other form left untranslated, takes the twin
// form even though the default skip list names it (the particle light atlas,
// the tiled shadow programs): folded rather than dropped.
// VICIOUS_WAVE_FOLDED_LAST (on unless 0): such programs are folded, but
// those of VICIOUS_WAVE_FOLDED_SKIP when it is set, limited to those of
// VICIOUS_WAVE_FOLDED_ONLY when that is set; none under
// VICIOUS_WAVE_FOLDED=0. Part of the translation.
bool twin_as_last(const dxbc::Container& c);

// Whether VICIOUS_WAVE_FOLDED_SKIP names `c`: no twin form for it, whatever
// else asks for one (twin_wanted, by_hash's Folded rule).
bool twin_skipped(const dxbc::Container& c);

// `native` (a console wave64 compute program of `c`) in the twin form:
// rewritten, structured, its resources traced and its interface raised, and
// lowered with_folded. Throws ir::Error where it does not translate so.
HostShader twin_form(const dxbc::Container& c, const native::NativeProgram& native);

// A program that reached the twin form, for the tally: taken (no error) or
// refused with `refused`. A program taken once counts as taken.
void note_twin(uint64_t hash, const ir::Error* refused);

// The setting as the switches give it, for the log: the mode (default, 1, 0,
// or the unknown value taken as default) and the two lists as set.
struct TwinSetting {
    std::string mode;
    std::optional<std::string> only, skip;
    // VICIOUS_WAVE_FOLDED_SPLIT: programs that would split are folded.
    bool split = true;
    // VICIOUS_WAVE_FOLDED_LAST: programs no other form takes are folded.
    bool last = true;
};
TwinSetting twin_setting();

// The tally of programs that reached the twin form in this process: how many
// took it, how many were refused and the first refusal's program and reason.
// None before any program reached it.
std::optional<std::string> twin_summary();

}  // namespace vicious::shader::emit
