// Where the first person camera stands, on top of the title's own place (firstcamera.cpp).
#pragma once

#include <cstdint>
#include <filesystem>

namespace vicious::app::firstcamera {

// After firstperson::install, before the title runs; only for the build the places are of.
// `seats`: where the seat of each vehicle model is kept.
void install(uintptr_t base, const std::filesystem::path& seats);

}  // namespace vicious::app::firstcamera
