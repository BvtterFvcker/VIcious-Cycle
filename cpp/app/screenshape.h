// The picture in the screen's own shape, where that is not 16:9 (screenshape.cpp).
#pragma once

#include <cstdint>

namespace vicious::app::screenshape {

// Before the title runs, in its image at `base`; nothing at a 16:9 output.
void install(uintptr_t base);

}  // namespace vicious::app::screenshape
