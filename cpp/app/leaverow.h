// The title's own "Exit Game" row in its pause menu (leaverow.cpp).
#pragma once

#include <cstdint>

namespace vicious::app::leaverow {

// `VICIOUS_LEAVE_ROW=1`; before the title runs, in its image at `base`.
void install(uintptr_t base);

}  // namespace vicious::app::leaverow
