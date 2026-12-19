// Mip streaming's functions that name memory, replaced whole (mips.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vicious::app::mips {

// Replaces the functions in the image at `base` (the game's mip table for
// the image's hash). All or none; the error's text when it cannot.
std::optional<std::string> install(std::string_view blake3_hex, size_t base);

// A layout object of the layer's for a plain image, from a description block
// of the kind the title's `tex_xg_layout_create_q` takes. Lives for the
// process; never 0.
size_t plain_layout(size_t block);

}  // namespace vicious::app::mips

extern "C" {
// For the run (cpp\app\run.cpp): null when installed, else the
// error's text (`*len` bytes).
const char* vicious_app_mips_install(const char* blake3_hex, size_t hex_len, size_t base, size_t* len);
}
