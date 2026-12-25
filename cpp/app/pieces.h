// The title's functions that give a buffer object its GPU address or read
// one, replaced whole (pieces.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace vicious::app::pieces {

// The write-combined heap's release and unlock are hooked: the lock's event
// is told; with the ring fill hooked too (`creates`), the creation's.
void wcheap_hooked(bool creates);

// Replaces the functions and rewrites the loads of the table for the build in
// the image at `base`, all or none: the error's text when it cannot.
// Empty when done, else the error that stops the run.
std::string install(std::string_view blake3_hex, size_t base);

}  // namespace vicious::app::pieces
