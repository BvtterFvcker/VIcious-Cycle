#pragma once

#include <cstdint>

namespace vicious::app::soundpatch {

// The title's sound code: the mix lets go of its lock where it leaves early
//, and Series S's reverb memory.
// Before the title runs, for the build the hook tables know.
void install(uintptr_t base);

}  // namespace vicious::app::soundpatch
