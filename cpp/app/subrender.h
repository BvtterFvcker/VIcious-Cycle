// More recording threads than the title's build has (subrender.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vicious::app::subrender {

// Gives the title in the image at `base` the recording threads asked for, if
// it is a build we have the table for. Call before any other hook is placed
// and before the title runs.
void recording_threads(std::string_view blake3_hex, size_t base);

// The index bytes of every recording thread: the build's, then the added.
std::vector<uint8_t> worker_indices();

}  // namespace vicious::app::subrender

extern "C" {
// For the run (cpp\app\run.cpp).
void vicious_app_subrender_recording_threads(const char* blake3_hex, size_t hex_len, size_t base);
}
