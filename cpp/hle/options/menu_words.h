// What the launcher's settings tabs (options_list.cpp lists them for it) say
// of each setting: its page,
// its name and one plain sentence, its values in words, what it costs, and
// whether it was checked in the game. The settings table
// (cpp\game\tables.cpp) holds what each setting writes; this holds how the
// launcher shows it. A setting of the table not listed here
// shows on the Advanced page under the table's own name and words.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace vicious::hle::options::words {

// The launcher's tabs, in their order.
enum Page : uint8_t { Display, Dlss, Graphics, RayTracing, Effects, Performance, Advanced, PAGES };

// A setting's cost while it is on or high: none said, low, medium or high.
enum Impact : uint8_t { NoImpact = 0, Low = 1, Medium = 2, High = 3 };

// A value of the table (its text there) and how the launcher says it.
struct Word {
    std::string_view value;
    std::string_view shown;
};

struct Entry {
    // The table's key.
    std::string_view key;
    Page page;
    std::string_view label;
    std::string_view about;
    std::span<const Word> words = {};
    Impact impact = NoImpact;
    // Card memory, where it is known (a few words).
    std::string_view memory = {};
    // A heading shown above the row on its page.
    std::string_view heading = {};
    // Seen to do what it says in the game.
    bool checked = true;
};

// Every row with a place of its own, in page order.
std::span<const Entry> entries();
// The entry for a key of the table, or null (an Advanced row).
const Entry* find(std::string_view key);
// A setting of the table shown nowhere: the launcher has no row for it (the title's own value stands).
bool dropped(std::string_view key);

// A value of the table as the launcher says it where no entry gives a word:
// low / medium / high / ultra / off / on capitalised, anything else as it is.
std::string_view common_word(std::string_view value);

}  // namespace vicious::hle::options::words
