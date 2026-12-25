#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace vicious::app::achievements {

// The title's achievement requests kept on this PC (VICIOUS_ACHIEVEMENTS, on
// unless 0 or off): every unlock or progress request the title starts is
// written to `file` (one line an achievement: its id, the most percent the
// title asked for, when it first reached that), whether or not the title can
// send it anywhere; a first unlock shows a box in the corner of the picture.
// The layer's own (deaths, hours in one go) are kept there too. Before the
// title runs, for the build the hook tables know.
void install(uintptr_t base, const std::filesystem::path& file);

// For the tests: a kept file's text read and written back (ids sorted).
struct Kept {
    uint32_t id = 0;
    uint32_t percent = 0;
    std::string when;
};
std::vector<Kept> parse(const std::string& text);
std::string render(const std::vector<Kept>& kept);

}  // namespace vicious::app::achievements
