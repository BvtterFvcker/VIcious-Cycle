// The pictures DLSS reads, made ready for it (dlssinputs.cpp): clean copies
// of the colour and the motion vectors, and the mask of what DLSS should take
// from the new frame.
#pragma once

#include <cstdint>

namespace vicious::gpu::present::dlssinputs {

// The title's pictures as host textures: the colour, the motion vectors and
// what their numbers are multiplied by, the depth (null where it does not grow
// towards the camera), the reactive mask and the mask of transparent things
// (either may be null), and whether the picture starts anew.
struct Given {
    void* colour = nullptr;
    void* vectors = nullptr;
    void* depth = nullptr;
    void* masks[2] = {};
    float scale[2] = {1.0f, 1.0f};
    bool reset = false;
    // Ray Reconstruction reads them: a mask by degrees, of the title's two and
    // of lone sparks in the light.
    bool rays = false;
    // Drawn part of paint and vectors (0: all of it): no spear wasted on empty hide beside it.
    uint32_t render[2] = {};
    // Vectors drawn as big as what is shown: all of them count.
    bool vectors_whole = false;
};

// What DLSS is given: the colour, the motion vectors, the mask (null: none).
struct Pictures {
    void* colour = nullptr;
    void* vectors = nullptr;
    void* mask = nullptr;
};

// Recorded where `list` stands, from host textures its shaders can read there:
// the colour and the motion vectors with every value that is no finite number
// made 0 (and the colour's negative ones too), each in a texture of ours, or
// itself where that is off, cannot be done or its format holds finite numbers
// only; and the mask, the size of the colour: 1 where the title's reactive
// mask or its mask of transparent things is at least a quarter and where
// something nearer hid the place a frame ago, else 0 (none where that is off
// or cannot be done).
Pictures ready(const void* list, const Given& given);

// Recorded where `list` stands, in place of an upscaler that refused: the
// part `render` of `colour` stretched over `size` of `to`, the four pixels
// round each place by their shares. Both as the title handed them to its
// upscaler (`colour` readable, `to` in the unordered access layout). False
// where it cannot be done; the list's heaps, root signature and pipeline are
// this pass's after it.
bool stretched(const void* list, void* colour, const uint32_t (&render)[2], void* to, const uint32_t (&size)[2]);

bool mask_on();

// Stretcher sent off: twins go back to heap (trails yet under way hold own grip). Next one's first paint knaps new ones.
void clear();

}  // namespace vicious::gpu::present::dlssinputs
