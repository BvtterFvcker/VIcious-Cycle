// The title's job workers woken when they are needed (jobwake.cpp).
#pragma once

#include <cstdint>
#include <string_view>

namespace vicious::app::jobwake {

// For the image at `base` whose BLAKE3 is `hash`. Call once, at load, before
// title code runs.
void install(std::string_view hash, uintptr_t base);

// The title's render phases begin (true) and end (false), on the render
// thread: job workers do not spin before sleeping meanwhile.
void render_phases(bool on);

}  // namespace vicious::app::jobwake
