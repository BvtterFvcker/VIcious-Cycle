#pragma once

#include <cstdint>

namespace vicious::app::rangelock {

// The title's 16-bit range allocator: a record's block grown whole under the
// allocator's own lock, and its node check refusing links past the node
// table. Before the title runs, for the build the hook tables know.
void install(uintptr_t base);

}  // namespace vicious::app::rangelock
