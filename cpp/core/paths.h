// Where the user's files live, and the guard that keeps data made from the
// game out of the source tree.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace vicious::core {

// The title's folder (VICIOUS_GAME_DIR); none: not set.
std::optional<std::filesystem::path> game_folder();
// The cache: VICIOUS_CACHE_DIR, else %LOCALAPPDATA%\VIcious\cache.
std::optional<std::filesystem::path> cache_folder();
// The data: VICIOUS_DATA_DIR, else saves in the source tree this was built
// from, else %LOCALAPPDATA%\VIcious\data.
std::optional<std::filesystem::path> data_folder();
// Said where the cache or the data has no folder.
inline constexpr std::string_view NO_USER_FOLDER =
    "cannot determine a user directory; set VICIOUS_CACHE_DIR and VICIOUS_DATA_DIR";

std::filesystem::path exe_path();
// The nearest folder at or above the program's that holds the source tree's
// marker; empty when it runs from elsewhere.
std::filesystem::path project_folder();

// Why `path` may not hold data made from the game (caches, prepared images,
// logs): it lies in a source tree, outside that tree's saves, logs and cache,
// or cannot be resolved. Empty: it may.
std::string refused(const std::filesystem::path& path);
// Makes `path`, with the folders above it, once the guard allows it. Empty:
// made; else why not.
std::string make_folder(const std::filesystem::path& path);

}  // namespace vicious::core
