// What the last translation on a thread came to beside its shader: the form
// the program took, and what the lowering of that form did. For the reports
// (test_translator census, the prepare summary); nothing here goes into a
// translation.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vicious::shader::emit {

// The forms emit_forms tries, in the order it does.
enum class Taken : uint8_t {
    AsItIs,          // the program as it is
    OwnHalves,       // each host wave a wave of its own, where that is exact
    Folded,          // one host wave the whole console wave (twin_form)
    LanePairs,       // two console lanes to a host thread
    WaveWide,        // its per-lane branches taken by the whole wave (widen)
    NoSkips,         // without its early-outs or skips
    ConsoleBranches, // the branches around its wave-wide values the wave's
    SplitHalves,     // each half its own results: not exact
    SplitAnyMask,    // every mask and lane read per half: not exact
    Threaded,        // constant edges threaded
    Count,
};
std::string_view form_name(Taken f);

struct Notes {
    Taken form = Taken::AsItIs;
    uint32_t lowerings = 1;     // how often the form taken was lowered until its joins settled
    bool needs_64 = false;      // the shader asks for 64-lane waves on a host of 32
    std::string not_folded;     // why the folding refused the program, where it was tried
    bool kills = false;         // a pixel program with a kill of its own
    bool waits = false;         // waits for the group put in (in_step_waits)
    bool fences = false;        // fences between one wave's lanes put in (lds_fences)
    bool constants_at = false;  // reads constants at a place its code computes
    bool narrow_constants = false;  // reads a byte or 16 bits of them
    uint64_t mesh_bytes = 0;    // a mesh program's outputs, as declared
    // On a host of 32-lane waves, by console code offset:
    std::vector<uint32_t> half_firsts;  // first-lane reads each half answers for itself
    // Values the halves swap, those alike in all lanes that they do not, the meetings that takes, and those
    // left out after a swap's reads (swaps.cpp).
    uint32_t swapped = 0, alike = 0, swaps = 0, thinned = 0;
    std::vector<uint32_t> loop_swaps;   // swaps between the halves in a loop the lanes leave on their own
    // Something of the console wave is left to each half of it.
    bool halved() const { return !half_firsts.empty() || !loop_swaps.empty(); }
};
Notes& notes();

}  // namespace vicious::shader::emit
