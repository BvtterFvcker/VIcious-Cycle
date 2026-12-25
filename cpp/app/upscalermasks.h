#pragma once

#include <cstdint>

namespace vicious::app::upscalermasks {

// The title makes its upscaler's two masks of the surfaces whose picture moves
// by itself, over the whole picture, and hands them over with each one. Before
// the title runs, for the build the hook tables know.
void install(uintptr_t base);

}  // namespace vicious::app::upscalermasks
