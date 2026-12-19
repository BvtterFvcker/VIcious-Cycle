// Console primitive types the host lacks. A rectangle list gives three
// corners per rectangle, the second the one between the other two, and the
// hardware adds the fourth at `v0 + v2 - v1` (the title's full-screen
// rectangles come as top left, bottom left, bottom right); on the host each
// rectangle becomes two triangles, with the fourth vertex made from the
// other three on the CPU.
//
// shortcut: the fourth vertex is computed from vertex inputs, not from
// vertex shader outputs as the hardware does; that is the same for vertex
// shaders linear in their inputs (blits, 2D quads). Inputs in formats the
// expansion does not know keep the first vertex's value, and so do
// components past the end of the vertex (an element that reaches into the
// next one, which the layout allows).
//
// A pipeline the title makes for rectangles completes them on the GPU
// instead, in a geometry stage (the translator's rect_list_gs): from the
// vertex shader's outputs, whichever vertex the corner is, for direct,
// indexed and indirect draws alike. This expansion is what is left for a
// pipeline that could not get that stage.
#pragma once

#include <cstddef>
#include <cstdint>

namespace vicious::gpu::commands {

// One vertex element: its byte offset in the vertex and its format.
struct PrimitiveElement {
    uint32_t offset;
    uint32_t format;
};

// Expands the rectangles of `stride`-byte vertices in `src` (three vertices
// each) into six vertices each in `dst`: (v0, v1, v2) and (v0, v2, v3), so
// both triangles turn the same way. As many rectangles as both hold whole.
void primitive_expand_rects(const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len, size_t stride,
                            const PrimitiveElement* elements, size_t n);

// The half-float conversions the expansion uses (round to nearest even;
// past the range: infinity; below half the smallest subnormal: zero).
float primitive_half_to_float(uint16_t h);
uint16_t primitive_float_to_half(float v);

}  // namespace vicious::gpu::commands
