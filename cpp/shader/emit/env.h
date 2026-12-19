// An environment variable's value, for the translator's switches.
#pragma once

#include <array>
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

// The switches of the translation's picture fixes: each on unless set to 0
// or off, read once (env.cpp), and in translator.h's SWITCHES, so a kept
// translation made with another setting is not served.
//   VICIOUS_SIGNED_SCC: s_add_i32 and s_sub_i32 set SCC to the signed
//     overflow (lower_sop.cpp).
bool signed_scc_on();
//   VICIOUS_RCP_ROUNDED: a reciprocal that a rounding reads within one float
//     operation is made the exactly rounded one (lower_valu.cpp).
bool rcp_rounded_on();
//   VICIOUS_PLAIN_MUL: the legacy multiplies' zero tests dropped or narrowed
//     where the plain product is the same for finite data (plain_mul.cpp).
bool plain_mul_on();
//   VICIOUS_PLAIN_MUL_WIDE: the same with sums and products of finite numbers taken as
//     finite. In the cache key only while on, as VICIOUS_DISCARD_DEDUP.
bool plain_mul_wide_on();
//   VICIOUS_DISCARD_DEDUP (step 8.7r; with its step's switch, core/steps.h): a pixel program's
//     repeated discards of one condition in a block made one (optimise.cpp). Not in SWITCHES:
//     the cache key takes it only while on (shader_cache.cpp), so off is served the
//     translations made before it.
bool discard_dedup_on();
//   VICIOUS_JOIN_READS: neighbouring reads of raw buffers made one read of up
//     to four dwords (join_reads.cpp). In the cache key only while on, as
//     VICIOUS_DISCARD_DEDUP.
bool join_reads_on();
// VICIOUS_MIRROR_SHARPEN (on unless 0): the mirror's picture is sharpened where
// it is put on screen (lower_image.cpp).
bool mirror_sharpen_on();
// How far (VICIOUS_MIRROR_LEVEL, the launcher's from the Mirrors setting): 0
// low (the title's own soft picture), 1 medium, 2 high (and where nothing is
// set), 3 ultra. Part of the mirror program's own cache key.
inline constexpr uint64_t MIRROR_PROGRAM = 0xe06396004d18c51b;
uint32_t mirror_level();
// VICIOUS_WIDE_REFLECTIONS (on unless 0): reflections on glass traced at the full
// size are smoothed inside the program's shared block (lower_int.cpp).
bool wide_reflections_on();
// VICIOUS_SLOT_IN_STEP (on unless 0): where one lane hands its tile's shadow slot
// to the others through group memory, the others wait for it (lower_ds.cpp).
bool slot_in_step_on();
//   VICIOUS_POINT_ROUNDING: the point samples of the programs listed with
//     `rounded_points` move up 1/512 of a texel (lower_image.cpp).
bool point_rounding_on();
//   VICIOUS_RAY_TMIN_ZERO: a ray query's tmin at least +0 (rayquery.cpp).
bool ray_tmin_zero_on();
// VICIOUS_RAY_TRIANGLES_ONLY (on unless 0 or off; in translator.h's
// SWITCHES): a ray query that does not skip triangles skips procedural
// primitives, which the structures the layer builds never hold (triangles
// only), so the card's walk has no procedural case to keep (rayquery.cpp).
bool ray_triangles_only_on();
// VICIOUS_ALIKE_STRICT (on unless 0 or off; in translator.h's SWITCHES): what
// a folded program's lanes hold alike leaves out more (alike.cpp): an
// interpolation or a register-indexed move, a read of VCCZ, EXECZ or the
// LDS direct value, an accumulating operation whose old value is not alike,
// a select or carry whose lane mask is not alike in every lane, and a
// sample or gather that takes its level from the lanes around it.
bool alike_strict_on();
//   VICIOUS_RAY_QUERY_GUARDS: a query's committed getters are read only on a
//     committed hit, its candidate getters and commit only in lanes whose
//     Proceed gave a candidate (rayquery.cpp, sites.cpp).
bool ray_query_guards_on();
//   VICIOUS_TILE_ALLOC: on 32-lane hosts, the 64-lane tile-list allocation
//     takes one slot per lane (native::NativeProgram::patched_code).
bool tile_alloc_on();
//   VICIOUS_CASCADES_UNPAIRED: the six tiled cascade shadow programs take
//     the forms every program takes, not lane pairs (by_hash's rule_of).
bool cascades_unpaired_on();
//   VICIOUS_ATLAS_LAYOUT: the local-shadow atlas's two translated writers
//     store `round(63 sqrt(v)) << 2 | class` (by_hash's code rules).
bool atlas_layout_on();
//   VICIOUS_COMPACT_COLOR_EXPORTS: a pixel program whose color exports are
//     numbered densely over the render targets CB_SHADER_MASK enables (mrt0
//     to mrtN-1 for N enabled targets, not all of them the first N) writes
//     each to the target it stands for (lower_export.cpp color_outputs).
bool compact_color_exports_on();
//   VICIOUS_NAN_SCRUB (Hydrogen phase 8.7i): 0 or off: none; 2: every value
//     an image store writes is scrubbed as a float; else (on): float colour
//     outputs and floats image stores write are scrubbed of NaN, other image
//     store values of the usual NaN patterns (lower_image.cpp).
uint8_t nan_scrub_mode();
//   VICIOUS_LDS_INIT (Hydrogen phase 8.7i): on unless 0 or off: a compute
//     program's constant LDS setup by thread 0 of the group is done by that
//     thread whatever its own lane did (lower_ds.cpp, first_thread_init).
bool lds_first_thread_on();
//   VICIOUS_BOUNDED_SCALAR_READS: the programs listed with
//     `bounded_scalar_reads` read their table's SRV at offsets their code
//     computes through a view with the title's bounds (lower_smem.cpp).
bool bounded_scalar_reads_on();
//   VICIOUS_TBUFFER_D16: a 16-bit typed buffer load (tbuffer_load_format_d16)
//     puts two channels in each register, low half first, as the console
//     does (lower_buffer.cpp).
bool tbuffer_d16_on();
//   VICIOUS_WATER_RESOLVE_FULL: the water reflections' temporal resolve does
//     not double its lane's pixel at full resolution (by_hash's code rules;
//     the dispatch's record is the gpu side's, draw/drawcmds.cpp).
bool water_resolve_full_on();
//   VICIOUS_NATIVE_BFE: bit field extracts (v_bfe, s_bfe) become DXIL's own
//     Ubfe and Ibfe instead of shifts and masks (lower_ops.cpp bfe).
bool native_bfe_on();

// The picture fixes' switches as the layer says them at its first
// translation (pipeline::shader_cache): the name, whether on, what it does.
struct PictureSwitch {
    const char* name;
    bool on;
    const char* what;
};
// Whether the per-stage loop caps cut loops short (emit.cpp).
bool loop_caps();
inline constexpr size_t PICTURE_SWITCHES = 14;
inline constexpr std::array<const char*, PICTURE_SWITCHES> PICTURE_SWITCH_NAMES = {
    "VICIOUS_SIGNED_SCC",   "VICIOUS_RCP_ROUNDED",       "VICIOUS_POINT_ROUNDING", "VICIOUS_RAY_TMIN_ZERO",
    "VICIOUS_TILE_ALLOC",   "VICIOUS_CASCADES_UNPAIRED", "VICIOUS_ATLAS_LAYOUT",   "VICIOUS_COMPACT_COLOR_EXPORTS",
    "VICIOUS_BOUNDED_SCALAR_READS", "VICIOUS_TBUFFER_D16", "VICIOUS_WATER_RESOLVE_FULL",
    "VICIOUS_EMPTY_WAVE_LOOPS", "VICIOUS_LDS_INIT", "VICIOUS_SHADER_LOOP_CAPS",
};
PictureSwitch picture_switch(size_t i);

}  // namespace vicious::shader::emit
