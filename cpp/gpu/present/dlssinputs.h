// The pictures DLSS reads, made ready for it (dlssinputs.cpp): clean copies
// of the colour and the motion vectors, and the mask of what DLSS should take
// from the new frame.
#pragma once

namespace vicious::gpu::present::dlssinputs {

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
// mask or its mask of transparent things is at least a quarter, else 0 (either
// may be null; none with neither, or where that is off or cannot be done).
Pictures ready(const void* list, void* colour, void* vectors, void* reactive, void* transparent);

bool mask_on();

}  // namespace vicious::gpu::present::dlssinputs
