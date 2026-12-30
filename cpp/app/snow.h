// The title's own unfinished snow (snow.cpp).
#pragma once

#include <cstdint>

namespace vicious::app::snow {

// Before the title runs, in its image at `base`. After weather::install.
void install(uintptr_t base);
// On the title's thread, right after its weather's update.
void after_weather();

}  // namespace vicious::app::snow
