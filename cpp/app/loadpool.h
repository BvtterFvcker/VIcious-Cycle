#pragma once

#include <cstdint>

namespace vicious::app::loadpool {

// The pool phase the title's workers run while the world loads, one worker at
// a time. Before the title runs, for the build the hook tables know.
void install(uintptr_t base);

}  // namespace vicious::app::loadpool
