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
#include <optional>
#include <span>
#include <string_view>

namespace vicious::shader {

// The digest of the translator's own sources, by which translations kept on
// disk tell whether this translator made them (the game's shader cache): a
// rebuild that changed no file of the translator keeps them. Every C++
// source and header under cpp/shader and cpp/bridge/shader.h, but the files
// no translation passes through (the replacements, the instructions' text,
// the rectangle stage) and the data files of the rules by hash
// (emit/by_hash_tables.cpp and emit/sites_table.cpp, the tables read by the
// code of by_hash and sites): each translation is kept by what of them
// applies to its program instead (by_hash::rules_for). The build computes it
// (CMake, translator-key.cmake) and passes it as VICIOUS_SHADER_SOURCES_KEY,
// 64 hex digits.
const std::array<uint8_t, 32>& sources_key();

// The digest of the files only programs with listed structure walks reach
// (emit/sites.cpp, emit/rayquery.cpp): part of those programs' rules.
const std::array<uint8_t, 32>& walks_key();

// A sources key from its 64 hex digits; none if `hex` is not one.
std::optional<std::array<uint8_t, 32>> sources_key_of(std::string_view hex);

// The switches the translation of a shader reads (VICIOUS_...): part of what
// a kept translation was made with.
inline constexpr std::array<std::string_view, 3> SWITCHES = {
    "VICIOUS_CASCADES_UNPAIRED",
    "VICIOUS_ORDERED_ZEROS",
    "VICIOUS_HALF_SUM_PARTIAL",
};

}  // namespace vicious::shader
