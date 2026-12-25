// More recording threads than the title's build has (subrender.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace vicious::app::subrender {

// Gives the title in the image at `base` the recording threads asked for, if
// it is a build we have the table for. Call before any other hook is placed
// and before the title runs.
void recording_threads(std::string_view blake3_hex, size_t base);

}  // namespace vicious::app::subrender
