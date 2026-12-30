// The time of day held or set, and a weather picked, outside missions (worldpick.cpp).
#pragma once

#include <cstdint>

namespace vicious::app::worldpick {

// Before the title runs, in its image at `base`. After weather::install.
void install(uintptr_t base);
// On the title's thread, right before its weather's update.
void before_weather();

// While one lives, the title's clock holds the title's own time, not the one shown.
struct OwnClock {
    OwnClock();
    ~OwnClock();
    OwnClock(const OwnClock&) = delete;
    OwnClock& operator=(const OwnClock&) = delete;
};

}  // namespace vicious::app::worldpick
