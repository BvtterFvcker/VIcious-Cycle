// The title's own CPU work made cheaper at load (titlecpu.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vicious::app::titlecpu {

// One of the image's sections, as the loader mapped it.
struct Section {
    std::string_view name;
    uint32_t rva = 0;
    uint32_t size = 0;
};

// Places the pieces for the title in the image at `base`, if it is the build
// they are written for. Call after the other hooks in the title's code (each
// piece compares the bytes it relies on as they are then) and before the
// title runs.
void install(std::string_view blake3_hex, uintptr_t base, const std::vector<Section>& sections);

// Once a frame, from the frame's render phases (subrender.cpp): the pipeline
// lookup cache keeps nothing until frames are counted.
void frame();

}  // namespace vicious::app::titlecpu
