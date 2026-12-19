// Xbox Series shaders to host shaders: what identifies the translator.
//
// An Xbox Series shader is a standard DXBC container (shader/dxbc). Its DXIL
// part may carry Xbox additions around the LLVM bitcode: an XDAT table
// before it indexing blobs after it, among them xbop (compiler options) and
// the zlib-compressed GFX10 code. The bitcode may use console-only
// intrinsics, so the GFX10 code is translated in general.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace vicious::shader {

// The digest of the translator's own sources, by which translations kept on
// disk tell whether this translator made them (the game's shader cache): a
// rebuild that changed no file of the translator keeps them. Every C++
// source and header under cpp/shader and cpp/bridge/shader.h, but the data
// files of the rules by hash (emit/by_hash_tables.cpp and
// emit/sites_table.cpp, the tables read by the code of by_hash and sites):
// each translation is kept by what of them applies to its program instead
// (by_hash::rules_for). The build computes it (CMake, translator-key.cmake)
// and passes it as VICIOUS_SHADER_SOURCES_KEY, 64 hex digits.
const std::array<uint8_t, 32>& sources_key();

// The switches the translation of a shader reads (VICIOUS_...): part of what
// a kept translation was made with.
inline constexpr std::array<std::string_view, 34> SWITCHES = {
    "VICIOUS_ATLAS_LAYOUT",      "VICIOUS_CASCADES_UNPAIRED", "VICIOUS_INTERP_HIGH_HALF",  "VICIOUS_LOOP_REPORT",
    "VICIOUS_MESH_EDGE_FLAGS",   "VICIOUS_MESH_EXACT",        "VICIOUS_NO_VIGNETTE",       "VICIOUS_NV_USER_ZERO",
    "VICIOUS_POINT_ROUNDING",    "VICIOUS_RAY_TMIN_ZERO",     "VICIOUS_RCP_ROUNDED",       "VICIOUS_SHADER_LOOP_LIMIT",
    "VICIOUS_SHADER_OPT",        "VICIOUS_SIGNED_SCC",        "VICIOUS_TILE_ALLOC",        "VICIOUS_WAVE_FOLDED",
    "VICIOUS_WAVE_FOLDED_ONLY",  "VICIOUS_WAVE_FOLDED_SKIP",
    // Appended (step 6.12h), never renumbered.
    "VICIOUS_COMPACT_COLOR_EXPORTS", "VICIOUS_BOUNDED_SCALAR_READS", "VICIOUS_TBUFFER_D16", "VICIOUS_WATER_RESOLVE_FULL",
    // Appended (step 8.7i), never renumbered.
    "VICIOUS_NAN_SCRUB",
    // Appended (the folding of programs that would split), never renumbered.
    "VICIOUS_WAVE_FOLDED_SPLIT",
    // Appended (step 8.7i part 2), never renumbered.
    "VICIOUS_EMPTY_WAVE_LOOPS", "VICIOUS_LDS_INIT",
    // Appended (the loop caps made a switch), never renumbered.
    "VICIOUS_SHADER_LOOP_CAPS",
    // Appended (step 8.7j), never renumbered.
    "VICIOUS_RAY_QUERY_GUARDS",
    // Appended (step 8.7f), never renumbered.
    "VICIOUS_NATIVE_BFE",
    // Appended (step 8.7k), never renumbered.
    "VICIOUS_RAY_TRIANGLES_ONLY", "VICIOUS_ALIKE_STRICT",
    // Appended (the folding of programs no other form takes), never renumbered.
    "VICIOUS_WAVE_FOLDED_LAST",
    // Appended (the plain legacy multiplies), never renumbered.
    "VICIOUS_PLAIN_MUL",
    // Appended (the folding's M0-relative register moves), never renumbered.
    "VICIOUS_WAVE_FOLDED_RELATIVE",
};

}  // namespace vicious::shader
