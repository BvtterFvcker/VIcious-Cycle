// The title's functions that make its CPU's view of a texture the card
// writes, replaced whole (copyback.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace vicious::app::copyback {

// Replaces the functions in the image at `base`, all or none: the error's
// text when it cannot.
// Empty when done, else the error that stops the run.
std::string install(std::string_view blake3_hex, size_t base);

// For the hooks' readback_dest: an item over a texture the card writes (its
// resource object `resource`), the title's `layout` object made for the
// item's description in the plain layout. Returns the size.
uint64_t item_block(size_t item, size_t resource, size_t layout);

}  // namespace vicious::app::copyback
