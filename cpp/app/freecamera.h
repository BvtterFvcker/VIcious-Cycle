#pragma once

#include <cstdint>
#include <filesystem>

namespace vicious::app::freecamera {

// VICIOUS_FREE_CAMERA=0 or far, VICIOUS_SCENE_RUN=n. (Spirit eye. `file`: its places. `leaves`: where trials are written. Before sunrise.)
void install(uintptr_t base, const std::filesystem::path& file, const std::filesystem::path& leaves);

}  // namespace vicious::app::freecamera
