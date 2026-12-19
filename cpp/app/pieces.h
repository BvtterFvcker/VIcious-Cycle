// The title's functions that give a buffer object its GPU address or read
// one, replaced whole (pieces.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vicious::app::pieces {

// The write-combined heap's release and unlock are hooked: the lock's event
// is told; with the ring fill hooked too (`creates`), the creation's.
void wcheap_hooked(bool creates);

// Replaces the functions and rewrites the loads of the table for the build in
// the image at `base`, all or none: the error's text when it cannot.
std::optional<std::string> install(std::string_view blake3_hex, size_t base);

}  // namespace vicious::app::pieces

extern "C" {
// For the run (cpp\app\run.cpp): null when installed, else the
// error's text (`*len` bytes).
const char* vicious_app_pieces_install(const char* blake3_hex, size_t hex_len, size_t base, size_t* len);
// For cpp\app\hooks.cpp.
void vicious_app_pieces_wcheap_hooked(int32_t creates);
}
