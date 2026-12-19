// `vicious run`: the title prepared, mapped, bound and hooked, then started
// on its main thread; the program's folders (Config).
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "app/image.h"

namespace vicious::app {

namespace fs = std::filesystem;

// A line on standard output, at once.
void say(const std::string& line);
// `v` as 0x and lowercase hex digits.
std::string hex0x(uint64_t v);

// The program's folders (cpp\core\paths.cpp): the game, our caches and our data.
struct Config {
    std::optional<fs::path> game_dir;
    fs::path cache_dir;
    fs::path data_dir;
    static Config load();
    fs::path cache_subdir(const std::string& sub) const;
    fs::path data_subdir(const std::string& sub) const;
};
// The error text when `p` lies inside the source tree, or nothing.
std::optional<std::string> inside_repo(const fs::path& p);

// Our shader caches and replacement shaders opened (run and prepare).
void open_shaders(const fs::path& shaders);

struct RunArgs {
    fs::path exe;
    image::Unimplemented unimplemented = image::Unimplemented::Trap;
    bool strict = false;
    bool execute = false;
    bool series_s = false;
    std::optional<uint64_t> stream_budget;  // MB
    std::optional<uint64_t> card_budget;    // MB
    std::vector<std::string> title_args;
};
// Throws image::Error.
void run(const RunArgs& args);
// `vicious settings`: the settings file of the title `exe` and its settings,
// as the launcher lists them, on standard output. `console`: the console
// whose own values are the defaults (1 Series S, 0 Series X, -1 the last run's).
void list_settings(const fs::path& exe, int32_t console = -1);

}  // namespace vicious::app
