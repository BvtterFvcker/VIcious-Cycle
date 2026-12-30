// What the save has of the player's things, and what comes back out of it (itemkeep.cpp).
#pragma once

#include <cstdint>
#include <string_view>

namespace vicious::app::itemkeep {

// Before any title code runs; `hash`: the title image's.
void install(std::string_view hash, uintptr_t base);

}  // namespace vicious::app::itemkeep
