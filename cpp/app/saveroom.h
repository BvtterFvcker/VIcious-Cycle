// The title's saves get the memory they ask for.
#pragma once

#include <cstdint>
#include <string_view>

namespace vicious::app::saveroom {

// Placed before any title code runs; `hash`: the title image's.
void install(std::string_view hash, uintptr_t base);

}  // namespace vicious::app::saveroom
