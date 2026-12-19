// The pictures DLSS reads, made ready for it (dlssinputs.cpp): clean copies
// of the colour and the motion vectors, and the mask of what DLSS should take
// from the new frame.
#pragma once

#include <cstdint>

namespace vicious::gpu::present::dlssinputs {

enum class Kind : uint32_t { Colour = 0, Vectors = 1 };

// `texture` (a host texture shaders can read where `list` stands) with every
// value that is no finite number made 0, and the colour's negative ones too,
// in a texture of ours; `texture` itself where that is off, cannot be done or
// its format holds finite numbers only.
void* clean(const void* list, void* texture, Kind kind);

// The mask for DLSS, the size of `colour`: 1 where the title's reactive mask
// or its mask of transparent things is at least one half, else 0. Either may
// be null; null with neither, or where that is off or cannot be done.
void* mask(const void* list, void* colour, void* reactive, void* transparent);

bool mask_on();

}  // namespace vicious::gpu::present::dlssinputs
