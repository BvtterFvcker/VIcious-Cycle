// Mip streaming's functions that name memory, replaced whole (mips.cpp).
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace vicious::app::mips {

// Replaces the functions in the image at `base` (the game's mip table for
// the image's hash). All or none; the error's text when it cannot.
// Empty when done, else the error that stops the run.
std::string install(std::string_view blake3_hex, size_t base);

// Paint hunter stops till streaming step handed over at tail of sun before is done; before first moon he bone notes.
void step_over();

}  // namespace vicious::app::mips
