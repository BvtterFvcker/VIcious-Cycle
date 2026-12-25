#pragma once

#include <cstdint>

namespace vicious::app::vehpool {

// The vehicles' buffer pool: its list walks checked before the title makes
// them, and an owner still in the lists freed before its alloc. Before the
// title runs, for the build the hook tables know.
void install(uintptr_t base);

}  // namespace vicious::app::vehpool
