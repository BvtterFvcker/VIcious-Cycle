// The DXBC container a shader comes in: a 32-byte header (magic, digest,
// version, total size, part count), a table of part offsets, and the parts,
// each a four-character code, a size and its bytes. Also the DXIL program
// inside a DXIL (or STAT) part, with the console's additions around its
// bitcode.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "shader/ir/ir.h"

namespace vicious::shader::dxbc {

using Bytes = std::span<const uint8_t>;

// Refusals beyond ir::Error's 1 (malformed code), 2 (not handled yet) and 3
// (a broken invariant): 4 not a container, 5 a malformed container or part.
inline constexpr int kNotDxbc = 4;
inline constexpr int kMalformed = 5;
inline ir::Error not_dxbc() { return ir::Error{kNotDxbc, 0, "not a DXBC container"}; }
inline ir::Error malformed(std::string_view why) { return ir::Error{kMalformed, 0, why}; }

// A part's code, its four bytes little-endian.
constexpr uint32_t fourcc(const char (&s)[5]) {
    return uint32_t(uint8_t(s[0])) | uint32_t(uint8_t(s[1])) << 8 | uint32_t(uint8_t(s[2])) << 16 |
           uint32_t(uint8_t(s[3])) << 24;
}
inline constexpr uint32_t DXIL = fourcc("DXIL");
inline constexpr uint32_t STAT = fourcc("STAT");
inline constexpr uint32_t RTS0 = fourcc("RTS0");
inline constexpr uint32_t PSV0 = fourcc("PSV0");
inline constexpr uint32_t ISG1 = fourcc("ISG1");
inline constexpr uint32_t OSG1 = fourcc("OSG1");
// A mesh program's per-primitive outputs.
inline constexpr uint32_t PSG1 = fourcc("PSG1");
inline constexpr uint32_t SFI0 = fourcc("SFI0");
inline constexpr uint32_t HASH = fourcc("HASH");
inline constexpr uint32_t ILDB = fourcc("ILDB");
inline constexpr uint32_t ILDN = fourcc("ILDN");

struct Part {
    uint32_t fourcc = 0;
    size_t offset = 0;  // of the part's header in the container
    Bytes data;
};

struct Container {
    std::array<uint8_t, 16> digest{};
    std::pair<uint16_t, uint16_t> version{};
    // The header's total size: the container is these bytes, whatever
    // follows them.
    size_t size = 0;
    std::vector<Part> parts;
    // The container's own bytes (`size` of them), which a program's hash is
    // taken of.
    Bytes raw;

    static Container parse(Bytes data);  // throws ir::Error
    const Part* part(uint32_t code) const;
};

// Little-endian reads; a read past the end throws malformed("truncated").
uint16_t u16_at(Bytes data, size_t at);
uint32_t u32_at(Bytes data, size_t at);
uint64_t u64_at(Bytes data, size_t at);
// The same without throwing.
std::optional<uint32_t> try_u32_at(Bytes data, size_t at);

// ---- the DXIL program of a DXIL or STAT part ------------------------------------

enum class ShaderKind : uint8_t {
    Pixel,
    Vertex,
    Geometry,
    Hull,
    Domain,
    Compute,
    Library,
    RayGeneration,
    Intersection,
    AnyHit,
    ClosestHit,
    Miss,
    Callable,
    Mesh,
    Amplification,
    Node,
    Unknown,
};

// What the console adds around the bitcode.
struct XboxExtras {
    bool xdat = false;  // the prefix starts with an XDAT table
    bool xbop = false;  // the trailer holds compiler options (xbop)
    bool operator==(const XboxExtras&) const = default;
};

struct DxilProgram {
    ShaderKind kind = ShaderKind::Unknown;
    uint16_t raw_kind = 0;  // the kind's number (Unknown's too)
    std::pair<uint8_t, uint8_t> shader_model{};
    uint32_t dxil_version = 0;
    Bytes bitcode;  // starts with BC C0 DE
    Bytes prefix;   // between the program header and the bitcode (empty on PC)
    Bytes trailer;  // after the bitcode, up to the program's size (empty on PC)

    static DxilProgram parse(Bytes part);  // throws ir::Error
    bool is_standard_layout() const { return prefix.empty() && trailer.empty(); }
    XboxExtras xbox_extras() const;
};

}  // namespace vicious::shader::dxbc
