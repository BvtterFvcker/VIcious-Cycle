// Places where the title stops or reads through nothing, answered instead.
#pragma once

#include <cstdint>
#include <string_view>

namespace vicious::app::titleguards {

// Placed before any title code runs; `hash`: the title image's.
void install(std::string_view hash, uintptr_t base);

}  // namespace vicious::app::titleguards
