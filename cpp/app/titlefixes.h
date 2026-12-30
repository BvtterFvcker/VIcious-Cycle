// Places where the title's own code shows something wrong at the PC's frame rates, put right.
#pragma once

#include <cstdint>
#include <string_view>

namespace vicious::app::titlefixes {

// Placed before any title code runs; `hash`: the title image's.
void install(std::string_view hash, uintptr_t base);

}  // namespace vicious::app::titlefixes
