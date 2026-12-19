// The console GPU's node test for ray tracing (image_bvh_intersect_ray, and
// the 64-bit-pointer form): one ray against one 64-byte node of a bounding
// volume hierarchy, four result dwords. The program walks the hierarchy
// itself (stack, instances, culling, hit distance numerator / denominator).
//
// A node pointer: kind in its low three bits, the node at (pointer >> 3) << 6
// past the descriptor's base (40 bits, 256-byte units, in dword 0 and the low
// byte of dword 1). The 64-bit form lets one descriptor of base 0 serve every
// structure, the program adding address >> 3 itself.
//   kind 0-3  triangle 0-3 of a triangle node
//   kind 4    box node of 16-bit floats (64 bytes)
//   kind 5    box node of 32-bit floats (128 bytes)
//   kind 6, 7 instance and procedural nodes: the test does not read them
// Box nodes: four child pointers (bytes 0-15, all ones for none), then four
// boxes of min xyz and max xyz from byte 16 (16-bit floats, 12 bytes a box,
// or 32-bit, 24 bytes a box). The result: the children whose box the ray
// enters within its extent, nearest first when the descriptor sorts (bit 63),
// all ones for the rest.
// Triangle nodes: five vertices of three floats (bytes 0-59) and a dword at 60
// with a byte per triangle: bits 1:0 the vertex barycentric I weighs, 3:2 the
// one J weighs. With the descriptor's barycentric return mode (bit 120) the
// result is the hit distance's numerator, the denominator (positive for a
// clockwise triangle seen from the origin, left-handed) and the numerators of
// I and J; a miss gives +inf, 1, 0, 0. The ray's extent is not tested for
// triangles.
//
// Node kinds and triangle layout as the platform's BVH sample documents them;
// the box test, the sorting and the watertight triangle test as the open
// Vulkan driver for this GPU family emulates the instruction. Unknown either
// way: rounding, the order of two boxes entered at one distance, a ray exactly
// through an edge (taken here as a hit in both triangles), kinds 6 and 7
// (taken as a triangle miss).
#pragma once

#include <array>
#include <cstdint>
#include <limits>

namespace vicious::shader::bvh {

// The dword for a box the ray misses, or a child that is not there.
inline constexpr uint32_t NONE = 0xFFFF'FFFF;

// The node vertices of triangles 0-3, by the triangle's own vertices 0-2.
inline constexpr std::array<std::array<uint32_t, 3>, 4> TRIANGLE_VERTICES{{{0, 1, 2}, {1, 3, 2}, {2, 3, 4}, {2, 4, 0}}};

// Descriptor dword 1: boxes nearest first.
inline constexpr uint32_t BOX_SORT = 1u << 31;
// Descriptor dword 3: triangles return the numerators of I and J (clear: a
// triangle id and a hit status, which nothing here makes).
inline constexpr uint32_t RETURN_BARYCENTRICS = 1u << 24;
// Descriptor dword 3, bits 31:28: a ray-tracing structure.
inline constexpr uint32_t DESCRIPTOR_TYPE = 8;

// TRIANGLE_VERTICES[k] in four bits each, vertex 0 lowest (0x210, 0x231,
// 0x432, 0x042).
inline constexpr uint32_t vertex_map(uint32_t k) {
    const auto& v = TRIANGLE_VERTICES[k & 3];
    return v[0] | v[1] << 4 | v[2] << 8;
}

// What a triangle the ray misses gives.
inline constexpr std::array<float, 4> MISS{std::numeric_limits<float>::infinity(), 1.0f, 0.0f, 0.0f};

}  // namespace vicious::shader::bvh
