// The title's own first person, in and out with F5.
#pragma once

#include <cstdint>

namespace vicious::app::firstperson {

// Before the title runs; only for the build the places are of.
void install(uintptr_t base);
// The view is in first person now.
bool on();

}  // namespace vicious::app::firstperson
