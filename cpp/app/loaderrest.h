// (Hunter that shouts at a full pot sits down between shouts: loaderrest.cpp.)
#pragma once

#include <cstdint>
#include <string_view>

namespace vicious::app::loaderrest {

// Before mammoth beast wakes; `base`: where it lies.
void install(std::string_view hash, uintptr_t base);

// Pot said no to who stands here. And: somebody tossed food back in pot.
void refused();
void freed();

}  // Namespace vicious::app::loaderrest
