// An environment variable's value, for the translator's switches.
#pragma once

#include <optional>
#include <string>

namespace vicious::shader::emit {

// From the process environment, not the C runtime's copy (env.cpp): set
// (empty or not) or not set.
std::optional<std::string> env_var(const char* name);
std::optional<std::wstring> env_wide(const wchar_t* name);

// `v` trimmed of white space and in lower case (ASCII), as the switches
// compare it.
inline std::string switch_text(const std::string& v) {
    size_t a = 0, b = v.size();
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
    while (a < b && space(v[a])) ++a;
    while (b > a && space(v[b - 1])) --b;
    std::string out = v.substr(a, b - a);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

// A switch that is on unless set to 0 or off (each switch's own function
// reads it once).
inline bool switch_on(const char* name) {
    const auto v = env_var(name);
    if (!v) return true;
    const std::string t = switch_text(*v);
    return t != "0" && t != "off";
}

// How far the mirror's picture is sharpened where it is put on screen
// (lower_image.cpp; VICIOUS_MIRROR_LEVEL, the launcher's from the Mirrors
// setting): 0 low (the title's own soft picture), 1 medium, 2 high (and where
// nothing is set), 3 ultra. Part of the mirror program's own cache key.
inline constexpr uint64_t MIRROR_PROGRAM = 0xe06396004d18c51b;
uint32_t mirror_level();
// VICIOUS_CASCADES_UNPAIRED (on unless 0 or off; in translator.h's SWITCHES):
// the six tiled cascade shadow programs take the forms every program takes,
// not lane pairs (by_hash's rule_of).
bool cascades_unpaired_on();
// VICIOUS_ORDERED_ZEROS (on unless 0 or off; in translator.h's SWITCHES): the
// host's float minimum and maximum take -0 for less than +0, as the console's
// do, and need no step of their own for two zeros. NVIDIA's and AMD's do; the
// host asks the card at its start and turns it off where not (zeroprobe.cpp).
bool ordered_zeros_on();
// VICIOUS_HALF_SUM_PARTIAL (on unless 0 or off; in translator.h's SWITCHES):
// on hosts of 64-lane waves, a console wave's sum of 16-bit floats in a block
// not every lane reaches is made from the lanes that run: each step reads the
// partner group's sum from one of its running lanes, or the sum's zero where
// none of them runs, as the console's sum over zeros in the lanes it set
// (lower_run.cpp half_sum).
bool half_sum_partial_on();
// VICIOUS_GI_TILE (on unless 0 or off): the reflections' temporal resolve
// fills a 16x16 tile of its source, not 8x8, so global illumination ultra's
// reads past the old tile find their texels (by_hash's code rules,
// gi_tile_table). Not in SWITCHES: its rules are in the key of that one
// program (by_hash::rules_for), the only one a change makes again.
bool gi_tile_on();
// VICIOUS_AMD_FORMS (on for an AMD card, off for any other, unless 1 or 0): the forms AMD's shader
// compiler takes. With the others it faults, loses the device or takes the wrong side of a branch:
//   - a branch on a negated condition is the branch on the condition, its sides exchanged;
//   - bit fields and upper halves of products as shifts, masks and 64-bit products;
//   - a buffer's size asked through a handle of its own, its index shared with no other handle;
//   - a pixel program's heap index, alike in every lane, read from the first lane;
//   - the writable views of a compute program that hands data on over group barriers coherent.
// Each gives the same numbers. In the cache key only while on.
bool amd_forms();

// The card's own 16-bit operations where they give the bits of the short form
// (VICIOUS_F16_CARD, 1 or 0; unset: NVIDIA cards with 16-bit operations): the
// conversions that round toward zero and to nearest even, and add, subtract
// and multiply rounded to nearest even. Held against the short form on the
// card over every float and every pair of halves. The multiply-add is rounded
// once, as the console's (held against whole-number arithmetic over 484
// million finite triples; the short form rounds twice and missed 12,310 of
// them by a last place). In the cache key only while on.
void set_host_halves(bool halves);
bool f16_card();

}  // namespace vicious::shader::emit
