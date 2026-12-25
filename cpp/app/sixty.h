#pragma once

#include <cstdint>

namespace vicious::app::sixty {

// The 60 fps check (diagnostics builds): whether the title's
// world keeps real time when it runs past 30 frames a second. Changes
// nothing; a line every 10 s while the game ticks faster than 31 a second.
// Before the title runs, for the build the hook tables know.
void install(uintptr_t base);

// For the tests: a window's verdict from its sums (seconds stepped, seconds
// taken, frames): 0 in step, 1 ahead of real time, -1 behind (past 3 %), 2
// not judged (too few frames, or 31 a second or fewer).
int verdict(double stepped, double taken, uint64_t frames);

}  // namespace vicious::app::sixty
