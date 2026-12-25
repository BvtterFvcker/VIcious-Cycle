#pragma once

#include <cstdint>

namespace vicious::app::workerpools {

// The title's three pools of its worker threads' objects made twice the size
// its configuration asks; in the diagnostics build a line every 30 s on their
// use. Before the title runs, for the build the hook tables know.
void install(uintptr_t base);

}  // namespace vicious::app::workerpools
