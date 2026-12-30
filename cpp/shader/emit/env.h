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
// One that is off unless it says 1 or on.
inline bool switch_set(const char* name) {
    const auto v = env_var(name);
    const std::string t = v ? switch_text(*v) : std::string();
    return t == "1" || t == "on";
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
// VICIOUS_LONG_NOISE (off unless 1 or on): the noise that fades reflections out with roughness comes
// round after 256 frames, not 8 (by_hash's code rules, long_noise_table). Not in SWITCHES: its rules
// are in the key of the programs they change (by_hash::rules_for), the only ones made again.
bool long_noise_on();
// VICIOUS_AMD_FORMS (on for an AMD card, off for any other, unless 1 or 0): the forms AMD's shader
// compiler takes. With the others it faults, loses the device or takes the wrong side of a branch:
//   - a branch on a negated condition is the branch on the condition, its sides exchanged;
//   - bit fields and upper halves of products as shifts, masks and 64-bit products;
//   - a buffer's size asked through a handle of its own, its index shared with no other handle;
//   - a pixel program's heap index, alike in every lane, read from the first lane;
//   - the writable views of a compute program that hands data on over group barriers coherent.
// Each gives the same numbers. In the cache key only while on.
bool amd_forms();
// What a pixel lane outside a mask does whose quad goes on (s_wqm), where its end is not certain yet
// (Lower::quad_live). NVIDIA and Intel: asks its quad, goes on while one lane is in. AMD drivers lose
// the card at that question. There:
//   - GoOn: every lane go on. Same numbers: lane outside must end alike with quad in or quad out,
//     else console itself wrong. Only more work.
//   - Leave: lane goes on its own bit (RX 6000 and the small ones of its kind: they stop on GoOn too).
//     Quad breaks, texture level at the edge of a cut-out can be another.
// VICIOUS_KILLS=ask, on or leave says it for any card. In the cache key only when not Ask.
enum class Kills : uint8_t { Ask, GoOn, Leave };
Kills kills();
// VICIOUS_COPY_JOINS=1, AMD forms only (off unless asked): meeting places of ways inside loops copied
// for each way in (copyjoins.cpp). In the cache key only while on.
bool copy_joins_on();
// Programs by number whose cut out lanes leave at once whatever the others do. RX 6000 and kin: three
// that stop those cards at world entry. VICIOUS_KILLS_LEAVE=<number>,<number> names them for any card,
// none = no program. What it says, for the cache key; empty where nothing is named.
const std::string& kills_leave();
bool kills_leave(uint64_t hash);
// Card known and not NVIDIA: its driver picks how many lanes a wave has, where
// a program says none. In the cache key only while so.
bool host_picks_wave_size();
// The card runs waves of 32 lanes (GCN cards know 64 alone).
bool host_takes_wave32();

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
