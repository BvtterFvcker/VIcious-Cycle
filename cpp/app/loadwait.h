// The title's wait for a load to end, told to the streamed pool.
#pragma once

#include <cstdint>
#include <string_view>

namespace vicious::app::loadwait {

// Placed before any title code runs; `hash`: the title image's.
void install(std::string_view hash, uintptr_t base);

}  // namespace vicious::app::loadwait
