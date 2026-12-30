#pragma once

#include <cstdint>

namespace vicious::app::speedlimit {

// The title's speed limiter for driving, with VICIOUS_SPEED_LIMIT=1. Before the
// title runs, for the build whose addresses are here.
void install(uintptr_t base);

}  // namespace vicious::app::speedlimit
