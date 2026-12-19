// The layer's settings for the title (cpp/game/settings.h): the settings file
// beside the saves, which the launcher's settings tabs write before the
// launch (options_list.cpp lists them for it), the values it gives put into
// the title's settings blocks at the title's own points, and the menu over
// the game that changes them (F3, or View and Menu together on a pad: input).
//
// How a value reaches the title: at the entry of every
// frame_settings_mgr_apply (applying), the block the title is about to make
// current gets every value of ours, so the boot apply has them before
// anything reads them. What this run puts in is fixed at the start for an
// option that takes effect at the next start. An option that takes effect
// while the title runs is changed the way the title's menu pages change a
// setting: at the entry of the condition of the settings manager's update
// (asking), which the title asks every frame, a copy of the current block
// with the new value goes to the manager's set. The set keeps it as pending,
// which the update then commits through the apply, or, for a field of the
// title's restart list, as restart-pending with a frame reset asked for,
// which the render thread commits at its next frame boundary before it makes
// the renderer's resources again (When::Reset).
//
// An option the title takes only at its start (the output size) is given at
// the launch by its environment variable and is not in the file; the menu
// changes it for the next launch, in the launcher's picks (settings::at_launch).
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bridge/game.h"
#include "bridge/hle.h"
#include "game/settings.h"
#include "hle/common.h"

namespace vicious::hle::options {

namespace gs = vicious::game::settings;
using Setting = vicious_game_settings_setting;

inline constexpr std::string_view kTarget = "settings";

// An option's value: one of its choices, or none, the title's own (the
// layer's, for one of the layer's options).
using Pick = std::optional<size_t>;

enum class WhenKind { Now, Reset, Start };
struct When {
    WhenKind kind;
    std::string_view why;  // for Start
};
inline When when_of(const Setting& s) {
    switch (s.when.tag) {
    case VICIOUS_GAME_SETTINGS_WHEN_NOW: return {WhenKind::Now, {}};
    case VICIOUS_GAME_SETTINGS_WHEN_RESET: return {WhenKind::Reset, {}};
    default: return {WhenKind::Start, gs::text(s.when.start)};
    }
}
inline bool takes_now(const When& w) { return w.kind == WhenKind::Now || w.kind == WhenKind::Reset; }
// The render size (DLSS on or off, the DLSS mode, the title's render scale)
// is the launcher's pick before the game starts: in game its rows are shown,
// not changed, and the title's render scale is never read from the settings
// file. VICIOUS_RENDER_SIZE_IN_GAME=1 gives them in game again (options.cpp).
bool render_size_in_game();
bool render_size_waits(const Setting& s);
// A setting changed in the game's menu is written to the files and takes
// effect at the next start, never while the game runs.
// VICIOUS_MENU_NEXT_START=0 lets the menu's changes take effect at once again
// (options.cpp).
bool next_start_only();
// Each console's own value of the title's settings as the game starts on it
// (console_values.cpp), for the launcher's lists where console-settings.ini
// has no section for that console yet.
std::span<const std::pair<std::string_view, std::string_view>> known_console_values(bool series_x);

inline std::string_view key_of(const Setting& s) { return gs::text(s.key); }
inline std::string_view label_of(const Setting& s) { return gs::text(s.label); }
inline std::string_view about_of(const Setting& s) { return gs::text(s.about); }
inline std::optional<std::string_view> env_of(const Setting& s) {
    if (!s.env.some) return std::nullopt;
    return gs::text(s.env.value);
}
inline std::string_view choice_text(const Setting& s, size_t i) { return gs::text(s.choices.ptr[i].text); }
inline double choice_value(const Setting& s, size_t i) { return s.choices.ptr[i].value; }

struct Opt {
    const Setting* def = nullptr;
    // The file's value.
    Pick wanted;
    // What this run puts into the title: the file's value at the start for an
    // option that takes effect at the next start, the last one given to the
    // title for one that takes effect at once.
    Pick running;
    // A change of an option that takes effect at once, waiting for the
    // manager's next update.
    std::optional<Pick> queued;
    // The title's own value as its blocks carry it where ours is not in them
    // (read at its first apply for every option).
    std::optional<double> title;
    // The environment's value, when a variable fixes the option: its text and
    // the number.
    std::optional<std::pair<std::string, double>> env;
    // A value the settings sweep gives the title for a while (options_sweep):
    // it goes before every other.
    std::optional<double> trial;

    // The number this run writes, if any.
    std::optional<double> written() const;
    // When a change takes effect in this run. One of the layer's own options
    // does not go through the title's settings manager.
    When when(bool live) const;
    std::string text(Pick pick) const;
    // A number as its choice's text if one has it.
    std::string number(double v) const;
};

// ---- the settings file (options_file.cpp) ----

// An ini of `key = value` lines under `[section]` headers, with `;` or `#`
// comments. Kept as its lines, so that a value changed from the menu
// replaces its one line and every comment stays.
class File {
public:
    struct Entry {
        size_t line;  // from 1
        std::string key, value;
    };
    static File parse(std::string_view text);
    // Lines that are not entries, comments, blank or a section header.
    std::vector<size_t> strays() const;
    std::vector<Entry> entries() const;
    // `key = value` in place of the key's last line; a key the file does not
    // have goes at the end of its section, a section it does not have at the
    // end of the file.
    void set(std::string_view key, std::string_view value, int32_t page);
    std::string text() const;

private:
    std::vector<std::string> lines_;
};

// The section a page's options are in.
std::string_view section(int32_t page);
// The values an option takes, for its comment and for a warning.
std::string values(const Setting& s);
// When a change takes effect, as the file's comments and the menu say it.
std::string when_text(const When& w);
// The file as it is written when there is none.
std::string default_text();

// ---- the state (options.cpp) ----

// The menu's pages (menu_words.h's Page).
inline constexpr size_t kMenuPages = 9;

struct Menu {
    bool open = false;
    size_t page = 0;
    // Per page: the row the cursor is on and the first one shown.
    size_t cursor[kMenuPages] = {};
    size_t top[kMenuPages] = {};
    // What was held at the last poll.
    uint32_t held = 0;
    // The direction repeating and when it repeats next.
    std::optional<std::pair<uint32_t, std::chrono::steady_clock::time_point>> repeat;
    // Closed, and the title gets nothing until all is let go.
    bool swallow = false;
    // The pad was the last to drive it (its buttons in the hints).
    bool pad = false;
    // The Advanced page lists its rows.
    bool advanced = false;
    // A line for the next panel (a change refused, or what a change did).
    std::optional<std::string> note;
    // Changes that reset the title's frame, waiting for the menu to close:
    // the option and its new value.
    std::vector<std::pair<size_t, Pick>> waiting;
    // Each row's value when the menu opened, by its key (Undo).
    std::vector<std::pair<std::string, size_t>> opened;
    // A display change to keep or put back: the option, its value before,
    // when it goes back, and the seconds last shown.
    struct Confirm {
        size_t opt;
        Pick was;
        std::chrono::steady_clock::time_point until;
        int64_t shown;
    };
    std::optional<Confirm> confirm;
    // Picks of the launcher's changed for the next launch (key, value).
    std::vector<std::pair<std::string, std::string>> next;
};

// The title's settings manager's offsets (the hook table's).
struct Manager {
    size_t current_at, pending_flag_at, restart_flag_at, set_slot;
};

struct State {
    std::filesystem::path path;
    File file;
    std::vector<Opt> opts;
    Menu menu;
    // The title's settings manager as the hooks found it, and whether its
    // update is hooked (changes at once).
    std::optional<Manager> manager;
    bool live = false;
    // The title's first apply was seen.
    bool applied = false;
};

// The state, under its lock.
std::unique_lock<std::mutex> lock_state();
std::optional<State>& state();
// A change waits for the manager's update: the one thing the update's hook
// reads while none does.
extern std::atomic<bool> queued;

// Gives the layer the value of one of its own options that takes effect
// while the title runs (none: its default); nothing for the others.
void ours(int32_t target, std::optional<double> value);
// How one of the layer's own options stands: a line for the menu, empty with
// nothing to say.
std::string ours_status(int32_t target);
// The output size the launch gives this run (none: the title's own).
std::optional<std::pair<uint32_t, uint32_t>> output_size();
// The same, from a state the caller holds the lock of (lock_state).
std::optional<std::pair<uint32_t, uint32_t>> output_size_of(const State& s);
// Writes the file's text through a new file put in its place; the error's
// text when it fails.
std::optional<std::string> save(const std::filesystem::path& path, const std::string& text);
std::string path_text(const std::filesystem::path& p);
// A line on standard output.
void out(const std::string& line);
// The settings file's text; none if it could not be read (`not_found`: it
// is not there).
std::optional<std::string> read_settings_file(const std::filesystem::path& path, bool* not_found);
// ---- the settings sweep (options_sweep.cpp) ----
// The sweep's key was pressed (F9 in builds with diagnostics).
void sweep_key();
// A step of the sweep, once a poll, under the state's lock.
void sweep_tick(State& s);

// ---- the launcher's list (options_list.cpp) ----
// Writes the settings, as the launcher lists them, to standard output.
void list(const std::filesystem::path& path, int32_t console = -1);

// ---- the menu (options_menu.cpp) ----

// The menu's actions, as bits of what is held; FROM_PAD: the pad holds
// something.
inline constexpr uint32_t UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, CONFIRM = 0x10, BACK = 0x20, PREV_PAGE = 0x40,
                          NEXT_PAGE = 0x80, TOGGLE = 0x100, UNDO = 0x200, RESET = 0x400, FROM_PAD = 0x800;

// The menu's share of a poll of the input: `held`, the actions held now, and
// whether anything at all is pressed. True if the title is to get no input
// from this poll.
bool input(uint32_t held, bool anything);
// A message of the game's window while the menu is open (the mouse): true if
// the menu took it, `result` what the window procedure returns.
bool mouse(void* hwnd, uint32_t message, size_t wparam, intptr_t lparam, intptr_t* result);
// A ray tracing or ultra lock change: the title's fields they hold given to
// it again (with the new floors) at the manager's next update.
void give_again(State& s, bool rt, bool ultra_lock);
// Words of `text` in lines of at most `width` characters.
std::vector<std::string> wrap(std::string_view text, size_t width);

// ---- the quality presets (options_list.cpp) ----

// Lowest, Low, Medium, High, Higher and Ultra: the launcher's Quality and the
// menu's. High is the console's own but for the reflections, one level up.
inline constexpr size_t kPresets = 6;
inline constexpr std::string_view PRESET_KEYS[kPresets] = {"lowest", "low", "medium", "high", "higher", "ultra"};
// Whether the presets set the setting (the launcher locks it under one).
bool preset_held(const Setting& d);
// The value preset `preset` gives the setting, as the file writes it
// ("default": the title's own). `own`: the choice that is the console's own
// value, where it is known (a preset row one level under it needs it; not
// known, the setting keeps the console's own).
std::string_view preset_value(size_t preset, const Setting& d, std::optional<size_t> own = std::nullopt);

// ---- the pure parts (for the tests) ----

// The choice of `s` whose text is `value` (any case) or whose number it is;
// a none pick for `default`; nothing if it is neither.
std::optional<Pick> parse(const Setting& s, std::string_view value);
// What `key` is written as: `written` (ours, or none to leave the title's
// own), or off for the ray-traced switches the ray tracing mode `rt_mode`
// (0 off, 1 reduced, 2 full) turns off.
std::optional<double> floor(std::string_view key, std::optional<double> written, uint8_t rt_mode);

}  // namespace vicious::hle::options
