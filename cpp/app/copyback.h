// The title's functions that make its CPU's view of a texture the card
// writes, replaced whole (copyback.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vicious::app::copyback {

// Replaces the functions in the image at `base`, all or none: the error's
// text when it cannot.
std::optional<std::string> install(std::string_view blake3_hex, size_t base);

// For the hooks' readback_dest: an item over a texture the card writes (its
// resource object `resource`), the title's `layout` object made for the
// item's description in the plain layout. Returns the size.
uint64_t item_block(size_t item, size_t resource, size_t layout);

}  // namespace vicious::app::copyback

extern "C" {
// For the run (cpp\app\run.cpp): null when installed, else the
// error's text (`*len` bytes).
const char* vicious_app_copyback_install(const char* blake3_hex, size_t hex_len, size_t base, size_t* len);
// For cpp\app\hooks.cpp (readback_dest).
uint64_t vicious_app_copyback_item_block(size_t item, size_t resource, size_t layout);
}
