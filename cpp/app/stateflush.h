#pragma once

#include <cstdint>
#include <string_view>

namespace vicious::app::stateflush {

// Puts our state flushes in place of the title's. Before the title runs. (In
// builds with diagnostics VICIOUS_OWN_FLUSH=check leaves the title's and
// compares each table it fills with what ours would hand over.)
void install(std::string_view blake3_hex, uintptr_t base);

}  // namespace vicious::app::stateflush
