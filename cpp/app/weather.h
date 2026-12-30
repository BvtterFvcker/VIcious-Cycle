// The title's weather schedule kept going (weather.cpp).
#pragma once

#include <cstdint>

namespace vicious::app::weather {

// Before the title runs, in its image at `base`.
void install(uintptr_t base);
// Whether the schedule's own update goes through here.
bool placed();
// The title's number for the weather whose name has this hash; -1 without one. The title's thread.
int32_t type_named(uint32_t name);

}  // namespace vicious::app::weather
