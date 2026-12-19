// The settings menu over the game (F3, or View and Menu together on a pad):
// pages of settings in plain words (menu_words.h), each with what it does,
// what it costs and when a change takes effect. Driven by the keyboard (the
// arrows, Enter, Escape, Q and E or Tab for the pages, Backspace to undo,
// Delete to reset the page), a pad (d-pad or left stick, A, B, the
// shoulders, Y to undo, X to reset the page) or the mouse (the row under it
// is chosen, a click changes it, the wheel moves through the rows). While it
// is open, and until everything is let go after it closes, the title is
// given no pad or keyboard input. Drawn by the graphics side's menu panel
// (cpp\gpu\present\menu.cpp).
//
// A change takes effect as its setting allows: at once; at the title's
// short reload of its renderer, made when the menu closes so a run through
// the values costs one; or at the next launch. The settings the launcher
// picks are written back to its files (the folder VICIOUS_LAUNCH_DIR
// names), so the next launch keeps what was picked here.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <deque>

#include "bridge/gpu.h"
#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "hle/lifecycle.h"
#include "hle/input/input.h"
#include "hle/options/menu_words.h"
#include "hle/options/options.h"

namespace vicious::hle::options {
namespace {

namespace w = words;
static_assert(kMenuPages == size_t(w::PAGES), "a cursor for each page");

constexpr uint32_t DIRECTIONS = UP | DOWN | LEFT | RIGHT;
// A direction held repeats after this, then this often.
constexpr auto REPEAT_AFTER = std::chrono::milliseconds(350);
constexpr auto REPEAT_EVERY = std::chrono::milliseconds(90);
// A display change goes back unless kept within this.
constexpr auto CONFIRM_FOR = std::chrono::seconds(15);
// Rows the list is taken to hold before the panel was first drawn.
constexpr size_t FIT_BEFORE_DRAWN = 12;
constexpr std::string_view kVersion = "VIcious v0.1.0";

// What a click on a hint does.
enum Act : uint8_t { NoAct = 0, CloseAct = 1, UndoAct = 2, ResetAct = 3, KeepAct = 4, RevertAct = 5 };

// When a change applies, as the panel's chip says it.
enum Applies : uint8_t { NoChip = 0, Now = 1, Reload = 2, OnClose = 3, NextLaunch = 4, NotAvailable = 5 };

enum class Kind : uint8_t { Setting, Heading, Info };

// A row of a page: one of the table's settings (`opt`), one of the menu's
// own (`entry` alone), a heading or a line of text.
struct Item {
    Kind kind = Kind::Setting;
    const w::Entry* entry = nullptr;
    size_t opt = SIZE_MAX;
    std::string label, value;
};

// A row's values in words, the one it has and its default's.
struct Values {
    std::vector<std::string> words;
    size_t at = 0;
    std::optional<size_t> dflt;
    bool locked = false;
    std::string why;
    uint8_t when = NoChip;
    // A change of it waits for the menu to close.
    bool waiting = false;
    // This run's value, where a change waits for the next launch.
    std::string running;
};

bool diagnostics() { return vicious_hle_diagnostics() != 0; }

// The pages shown: Developer in the diagnostics build alone.
size_t page_count() { return diagnostics() ? size_t(w::PAGES) : size_t(w::PAGES) - 1; }

std::optional<size_t> opt_of(const State& s, std::string_view key) {
    for (size_t i = 0; i < s.opts.size(); ++i)
        if (key_of(*s.opts[i].def) == key) return i;
    return std::nullopt;
}

std::string env_text(const wchar_t* name) {
    wchar_t buf[512];
    const DWORD n = GetEnvironmentVariableW(name, buf, 512);
    if (n == 0 || n >= 512) return {};
    std::string t = ascii_lower(utf8(std::wstring_view(buf, n)));
    const auto first = t.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return t.substr(first, t.find_last_not_of(" \t\r\n") - first + 1);
}

// A number of MB as GB with one decimal; a text that is no number as it is.
// VICIOUS_MENU_GRAPHICS_LOCK (on unless `0`): the graphics settings are the
// launcher's alone. The menu shows them and changes none: the quality preset,
// ray tracing, the Ultra lock, every row a preset holds, and every row of the
// Graphics, Ray tracing, Effects and Advanced pages.
bool graphics_lock_on() {
    static const bool on = [] {
        const bool v = env_text(L"VICIOUS_MENU_GRAPHICS_LOCK") != "0";
        out(std::string("settings       menu: graphics settings shown, set in the launcher alone "
                        "(VICIOUS_MENU_GRAPHICS_LOCK) on=") + (v ? "true" : "false"));
        return v;
    }();
    return on;
}
constexpr std::string_view GRAPHICS_LOCKED = "Set in the launcher (Quality, Graphics tabs) with the game closed.";

bool graphics_row(const Setting& d) {
    const std::string_view key = key_of(d);
    if (key == "ray_tracing" || key == "graphics" || preset_held(d)) return true;
    const w::Entry* e = w::find(key);
    if (!e) return true;  // the Advanced page
    return e->page == w::Graphics || e->page == w::RayTracing || e->page == w::Effects || e->page == w::Advanced;
}

std::string gb_text(const std::string& mb) {
    char* end = nullptr;
    const double v = std::strtod(mb.c_str(), &end);
    if (mb.empty() || !end || *end != '\0') return mb;
    return fixed(v / 1024.0, 1) + " GB";
}

std::string upper(std::string_view t) {
    std::string u(t);
    for (char& ch : u)
        if (ch >= 'a' && ch <= 'z') ch = char(ch - 'a' + 'A');
    return u;
}

// ---- the launcher's files ----

enum class LaunchFile { LastRun, Options };
struct Synced {
    std::string_view key;
    LaunchFile file;
};
// The settings the launcher gives at each launch, and its file that holds
// each.
constexpr Synced SYNCED[] = {
    {"resolution", LaunchFile::LastRun},     {"upscaler", LaunchFile::LastRun},     {"upscaler_mode", LaunchFile::LastRun},
    {"ray_tracing", LaunchFile::LastRun},    {"reflex", LaunchFile::LastRun},       {"frame_cap", LaunchFile::LastRun},
    {"depth_of_field", LaunchFile::LastRun}, {"video_memory", LaunchFile::LastRun}, {"read_ahead", LaunchFile::LastRun},
    {"perf_panel", LaunchFile::LastRun},     {"graphics", LaunchFile::Options},
    {"ambient_occlusion", LaunchFile::LastRun}, {"vsync", LaunchFile::LastRun},
};

std::optional<LaunchFile> synced(std::string_view key) {
    for (const Synced& x : SYNCED)
        if (x.key == key) return x.file;
    return std::nullopt;
}

// `key = value` in place of the key's line of the launcher's file (added at
// its end when it has none); nothing without the launcher's folder.
void launcher_write(std::string_view key, std::string_view value) {
    const auto file = synced(key);
    if (!file) return;
    wchar_t dir[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"VICIOUS_LAUNCH_DIR", dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    const std::filesystem::path path =
        std::filesystem::path(std::wstring(dir, n)) / (*file == LaunchFile::LastRun ? L"last-run.ini" : L"options.ini");
    std::string text;
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        char buf[16384];
        DWORD got = 0;
        while (ReadFile(h, buf, sizeof buf, &got, nullptr) && got > 0) text.append(buf, got);
        CloseHandle(h);
    } else if (*file == LaunchFile::LastRun) {
        // The launcher writes it at its first pick; nothing to keep yet.
        return;
    }
    const std::string_view eol = text.find("\r\n") != std::string::npos || text.empty() ? "\r\n" : "\n";
    std::vector<std::string> lines;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
        at = end + 1;
    }
    const std::string fresh = std::string(key) + " = " + std::string(value);
    bool put = false;
    for (std::string& line : lines) {
        const size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line.compare(first, key.size(), key) != 0) continue;
        const size_t after = line.find_first_not_of(" \t", first + key.size());
        if (after == std::string::npos || line[after] != '=') continue;
        line = fresh;
        put = true;
    }
    if (!put) lines.push_back(fresh);
    std::string out_text;
    for (const std::string& line : lines) out_text += line + std::string(eol);
    const auto e = save(path, out_text);
    out("settings       menu: the launcher's " + path_text(path.filename()) + " " + fresh +
        (e ? " not written (" + *e + ")" : std::string()));
}

// The next launch's value of a launcher's setting changed here (empty: none).
std::string next_of(const State& s, std::string_view key) {
    for (const auto& [k, v] : s.menu.next)
        if (k == key) return v;
    return {};
}

void put_next(State& s, std::string_view key, std::string value) {
    for (auto& [k, v] : s.menu.next)
        if (k == key) {
            v = std::move(value);
            return;
        }
    s.menu.next.emplace_back(std::string(key), std::move(value));
}

// ---- the table's settings ----

// The choice an option has by default: the layer's default for one of its
// own, the title's own value where a choice has it.
std::optional<size_t> default_choice(const Opt& o) {
    const Setting& d = *o.def;
    static constexpr std::pair<int32_t, std::string_view> LAYER[] = {
        {VICIOUS_GAME_SETTINGS_TARGET_UPSCALER, "dlss"},        {VICIOUS_GAME_SETTINGS_TARGET_UPSCALER_SCALE, "quality"},
        {VICIOUS_GAME_SETTINGS_TARGET_SHARPENING, "off"},       {VICIOUS_GAME_SETTINGS_TARGET_REFLEX, "on"},
        {VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATION, "off"}, {VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATOR, "dlss"},
        {VICIOUS_GAME_SETTINGS_TARGET_RAY_TRACING, "full"},     {VICIOUS_GAME_SETTINGS_TARGET_GRAPHICS, "default"},
        {VICIOUS_GAME_SETTINGS_TARGET_FULLSCREEN, "off"},       {VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCK, "off"},
        {VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCKER, "on"},      {VICIOUS_GAME_SETTINGS_TARGET_MEMORY_SAVER, "auto"},
        {VICIOUS_GAME_SETTINGS_TARGET_KEY_ICONS, "on"},         {VICIOUS_GAME_SETTINGS_TARGET_TEXTURE_DETAIL, "full"},
        {VICIOUS_GAME_SETTINGS_TARGET_ANISOTROPY, "auto"},      {VICIOUS_GAME_SETTINGS_TARGET_SHARPENER, "nis"},
        {VICIOUS_GAME_SETTINGS_TARGET_SCREEN_VIGNETTE, "on"},
        {VICIOUS_GAME_SETTINGS_TARGET_FILM_GRAIN, "on"},        {VICIOUS_GAME_SETTINGS_TARGET_LENS_FLARE, "on"},
        {VICIOUS_GAME_SETTINGS_TARGET_CROWD_DENSITY, "1"},      {VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DENSITY, "1"},
        {VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW, "1"},      {VICIOUS_GAME_SETTINGS_TARGET_HDR, "off"},
        {VICIOUS_GAME_SETTINGS_TARGET_HDR_PEAK, "auto"},        {VICIOUS_GAME_SETTINGS_TARGET_HDR_BLACK, "auto"},
        {VICIOUS_GAME_SETTINGS_TARGET_HDR_MENU, "203"},
        {VICIOUS_GAME_SETTINGS_TARGET_PAD_TRIGGERS, "on"},
    };
    for (const auto& [tag, text] : LAYER) {
        if (d.target.tag != tag) continue;
        for (size_t i = 0; i < d.choices.len; ++i)
            if (choice_text(d, i) == text) return i;
        return std::nullopt;
    }
    if (o.title)
        for (size_t i = 0; i < d.choices.len; ++i)
            if (std::abs(choice_value(d, i) - *o.title) < 1e-4) return i;
    return std::nullopt;
}

// An option's values as the menu lists them: its choices, led by "Game
// default" when no choice is its default.
struct Layout {
    bool lead = false;
    std::optional<size_t> dflt;
};
Layout layout_of(const Opt& o) {
    const auto d = default_choice(o);
    return {!d.has_value(), d};
}
size_t index_of(const Layout& l, Pick p) {
    if (!p) return l.lead ? 0 : *l.dflt;
    return *p + (l.lead ? 1 : 0);
}
// The pick a value of the list is: the default's none.
Pick pick_at(const Layout& l, size_t i) {
    if (l.lead) return i == 0 ? Pick{} : Pick{i - 1};
    if (i == *l.dflt) return Pick{};
    return Pick{i};
}
// The choice a pick comes to (the default's for none).
std::optional<size_t> choice_of(const Opt& o, Pick p) { return p ? p : default_choice(o); }

std::optional<size_t> choice_by_value(const Setting& d, double v) {
    for (size_t i = 0; i < d.choices.len; ++i)
        if (std::abs(choice_value(d, i) - v) < 1e-4) return i;
    return std::nullopt;
}
std::optional<size_t> choice_by_text(const Setting& d, std::string_view t) {
    for (size_t i = 0; i < d.choices.len; ++i)
        if (equal_ignoring_ascii_case(choice_text(d, i), t)) return i;
    return std::nullopt;
}

// The pick the option has now as far as this run goes: the launch's value
// while it holds, else the file's.
Pick applied_pick(const Opt& o) {
    if (o.env) {
        if (const auto c = choice_by_value(*o.def, o.env->second)) return Pick{c};
    }
    return o.wanted;
}

// The pick the menu shows: a change waiting, the next launch's, then the
// one applied.
Pick shown_pick(const State& s, size_t o) {
    for (const auto& [i, p] : s.menu.waiting)
        if (i == o) return p;
    const Opt& opt = s.opts[o];
    if (const std::string n = next_of(s, key_of(*opt.def)); !n.empty())
        if (const auto c = choice_by_text(*opt.def, n)) return Pick{c};
    if (gs::at_launch(*opt.def) && !opt.env) return Pick{};
    return applied_pick(opt);
}

std::string word_of(const Setting& d, size_t i) {
    const std::string_view text = choice_text(d, i);
    if (const w::Entry* e = w::find(key_of(d)))
        for (const w::Word& x : e->words)
            if (x.value == text) return std::string(x.shown);
    return std::string(w::common_word(text));
}

// The text a pick is written as in the launcher's files: its choice's.
std::string launcher_text(const Opt& o, Pick p) {
    const auto c = choice_of(o, p);
    if (c) return std::string(choice_text(*o.def, *c));
    if (o.title) return o.number(*o.title);
    return {};
}

// The choice of the upscaler the menu shows: DLSS off.
bool dlss_off(const State& s) {
    const auto up = opt_of(s, "upscaler");
    if (!up) return false;
    const auto c = choice_of(s.opts[*up], shown_pick(s, *up));
    return c && choice_text(*s.opts[*up].def, *c) == "off";
}

Values table_values(const State& s, size_t o) {
    const Opt& opt = s.opts[o];
    const Setting& d = *opt.def;
    const Layout l = layout_of(opt);
    Values v;
    // The title's own value (the console's) first where it is none of the choices.
    if (l.lead) {
        std::string lead = "Default";
        if (opt.title) {
            const auto c = choice_by_value(d, *opt.title);
            lead = (c ? word_of(d, *c) : opt.number(*opt.title)) + " (console)";
        }
        v.words.push_back(std::move(lead));
    }
    for (size_t i = 0; i < d.choices.len; ++i) v.words.push_back(word_of(d, i));
    v.dflt = l.lead ? size_t(0) : *l.dflt;
    v.at = std::min(index_of(l, shown_pick(s, o)), v.words.size() - 1);
    if (gs::at_launch(d)) {
        v.when = NextLaunch;
        if (opt.env)
            if (const auto c = choice_by_value(d, opt.env->second)) v.running = v.words[index_of(l, Pick{c})];
    } else if (render_size_waits(d)) {
        // This run's value: the launch's, else the one given at the start.
        v.when = NextLaunch;
        const Pick now = opt.env ? Pick(choice_by_value(d, opt.env->second)) : opt.running;
        v.running = v.words[index_of(l, now)];
    } else {
        const When wh = opt.when(s.live);
        v.when = wh.kind == WhenKind::Now ? Now : wh.kind == WhenKind::Reset ? Reload : NextLaunch;
        if (v.when == NextLaunch && opt.running != opt.wanted) v.running = v.words[index_of(l, opt.running)];
    }
    for (const auto& [i, p] : s.menu.waiting)
        if (i == o) v.waiting = true;
    if (render_size_waits(d)) {
        v.locked = true;
        v.why = "Picked in the launcher before the game starts.";
    } else if (gs::in_block(d.target) && !gs::at_launch(d) && !s.manager) {
        v.locked = true;
        v.why = "This version of the game can't change it.";
    } else if (graphics_lock_on() && graphics_row(d)) {
        v.locked = true;
        v.why = GRAPHICS_LOCKED;
    } else if (d.target.tag == VICIOUS_GAME_SETTINGS_TARGET_UPSCALER_SCALE && dlss_off(s)) {
        v.locked = true;
        v.why = "Turn DLSS on to pick a mode.";
    }
    if (v.locked) v.when = NotAvailable;
    // This run's value matters only where it differs.
    if (v.at < v.words.size() && v.running == v.words[v.at]) v.running.clear();
    return v;
}

// The file's value of option `o` becomes `to` (and the launch's value, if
// one held it, gives way, `force`): written to the file at once, and given
// to the title at once or at the next start.
void change(State& s, size_t o, Pick to, bool force) {
    Opt& opt = s.opts[o];
    if (opt.wanted == to && !force) return;
    const std::string was = opt.text(opt.wanted);
    const Setting& def = *opt.def;
    opt.wanted = to;
    const std::string_view text = to ? choice_text(def, *to) : std::string_view("default");
    s.file.set(key_of(def), text, def.page);
    // The file as it is now, with this one line changed: what the launcher
    // wrote since the game read it stays.
    std::optional<std::string> e;
    if (const std::optional<std::string> now = read_settings_file(s.path, nullptr)) {
        File fresh = File::parse(*now);
        fresh.set(key_of(def), text, def.page);
        e = save(s.path, fresh.text());
    } else {
        e = save(s.path, s.file.text());
    }
    const std::string saved = e ? "not written to " + path_text(s.path) + " (" + *e + ")" : "written to " + path_text(s.path);
    const When wh = opt.when(s.live);
    std::string when;
    if (takes_now(wh) && !gs::in_block(def.target)) {
        opt.running = to;
        ours(def.target.tag, to ? std::optional<double>(choice_value(def, *to)) : std::nullopt);
        when = wh.kind == WhenKind::Now ? "at once, by the layer" : "at the title's frame reset, which the layer asks for";
    } else if (takes_now(wh)) {
        opt.queued = to;
        queued.store(true, std::memory_order_release);
        when = wh.kind == WhenKind::Now ? "at once" : "at once, by the title's frame reset";
    } else {
        when = "at the next start (" + std::string(wh.why) + ")";
    }
    out("settings       menu: " + std::string(key_of(def)) + " " + was + " -> " + opt.text(to) + ", " + when + "; " + saved);
}

// A change of option `o` made now: the launch's value gives way to it, the
// launcher's file keeps it, and the ray tracing mode and the ultra lock give
// the fields they hold again.
void apply_table(State& s, size_t o, Pick to) {
    Opt& opt = s.opts[o];
    const std::string key(key_of(*opt.def));
    const bool had_env = opt.env.has_value();
    // A render size change waits for the next launch: this run keeps the
    // value it started with, the menu shows the next launch's.
    if (render_size_waits(*opt.def)) {
        if (const std::string t = launcher_text(opt, to); !t.empty()) put_next(s, key, t);
    } else {
        opt.env.reset();
    }
    change(s, o, to, had_env);
    if (synced(key))
        if (const std::string t = launcher_text(opt, to); !t.empty()) launcher_write(key, t);
    // The fields these hold are given again at once only while changes take
    // effect at once; at the next start they come with the rest.
    if (!next_start_only()) {
        if (key == "ray_tracing") give_again(s, true, false);
        if (key == "graphics") give_again(s, false, true);
    }
}

void set_table(State& s, size_t o, Pick to, bool confirmable) {
    Opt& opt = s.opts[o];
    const Setting& d = *opt.def;
    const std::string key(key_of(d));
    if (gs::at_launch(d)) {
        const std::string t = launcher_text(opt, to);
        if (t.empty()) return;
        put_next(s, key, t);
        launcher_write(key, t);
        out("settings       menu: " + key + " -> " + t + " at the next launch");
        return;
    }
    const When wh = opt.when(s.live);
    if (s.menu.open && wh.kind == WhenKind::Reset) {
        // Taken when the menu closes; back to the value applied, nothing.
        std::erase_if(s.menu.waiting, [&](const auto& x) { return x.first == o; });
        if (choice_of(opt, to) != choice_of(opt, applied_pick(opt))) s.menu.waiting.emplace_back(o, to);
        return;
    }
    const Pick was = shown_pick(s, o);
    apply_table(s, o, to);
    if (confirmable && takes_now(wh) && d.target.tag == VICIOUS_GAME_SETTINGS_TARGET_FULLSCREEN &&
        choice_of(opt, was) != choice_of(opt, to))
        s.menu.confirm = Menu::Confirm{o, was, std::chrono::steady_clock::now() + CONFIRM_FOR, -1};
}

// ---- the presets ----

struct PresetValue {
    std::string_view key, value;
};
constexpr std::string_view PRESET_NAMES[kPresets] = {"Lowest", "Low", "Medium", "High", "Higher", "Ultra"};
// Ray tracing and the ultra lock, the same as the launcher's Quality, with
// the quality settings (preset_held, preset_value); never the resolution,
// DLSS or frame generation (the player's picks alone).
constexpr PresetValue PRESETS[kPresets][2] = {
    {{"ray_tracing", "off"}, {"graphics", "default"}},     {{"ray_tracing", "off"}, {"graphics", "default"}},
    {{"ray_tracing", "reduced"}, {"graphics", "default"}}, {{"ray_tracing", "full"}, {"graphics", "default"}},
    {{"ray_tracing", "full"}, {"graphics", "default"}},    {{"ray_tracing", "full"}, {"graphics", "ultra"}},
};

// Whether option `o` shows the value `v` (a file text; "default": the
// title's own), by what it gives the title.
bool shows_value(const State& s, size_t o, std::string_view v) {
    const Opt& opt = s.opts[o];
    const Pick shown = shown_pick(s, o);
    if (v == "default") return !shown || shown == default_choice(opt);
    const auto c = choice_of(opt, shown);
    return c && choice_text(*opt.def, *c) == v;
}

// The preset the shown values make (kPresets: none, Custom).
size_t preset_now(const State& s) {
    for (size_t p = 0; p < kPresets; ++p) {
        bool all = true;
        for (const PresetValue& x : PRESETS[p]) {
            const auto o = opt_of(s, x.key);
            if (!o) continue;
            const auto c = choice_of(s.opts[*o], shown_pick(s, *o));
            if (!c || choice_text(*s.opts[*o].def, *c) != x.value) {
                all = false;
                break;
            }
        }
        for (size_t o = 0; all && o < s.opts.size(); ++o)
            if (preset_held(*s.opts[o].def) &&
                !shows_value(s, o, preset_value(p, *s.opts[o].def, default_choice(s.opts[o]))))
                all = false;
        if (all) return p;
    }
    return kPresets;
}

void apply_preset(State& s, size_t p) {
    if (p >= kPresets) return;
    for (const PresetValue& x : PRESETS[p]) {
        const auto o = opt_of(s, x.key);
        if (!o) continue;
        const Opt& opt = s.opts[*o];
        const auto c = choice_by_text(*opt.def, x.value);
        if (!c) continue;
        const Layout l = layout_of(opt);
        set_table(s, *o, pick_at(l, index_of(l, Pick{c})), false);
    }
    // The quality settings as the file text the launcher's Quality writes
    // (a value given by name, never folded into the default), so the
    // launcher finds the same preset in the file.
    size_t changed = 0;
    for (size_t o = 0; o < s.opts.size(); ++o) {
        const Setting& d = *s.opts[o].def;
        if (!preset_held(d)) continue;
        const std::string_view v = preset_value(p, d, default_choice(s.opts[o]));
        const Pick to = v == "default" ? Pick{} : choice_by_text(d, v);
        if (v != "default" && !to) continue;
        if (shown_pick(s, o) == to) continue;
        set_table(s, o, to, false);
        ++changed;
    }
    out("settings       menu: the " + std::string(PRESET_NAMES[p]) + " preset (" + std::to_string(changed) +
        " quality settings changed)");
}

// The card's own memory in GB, rounded (0 not known).
int64_t card_gb() { return int64_t(std::llround(double(vicious_gpu_cardmem_own()) / double(1ull << 30))); }

// ---- the menu's own rows ----

// The launcher's lists: the frame caps, the VRAM limits from the card's
// memory less 0.5 GB down to 6.5 GB, the RAM preload limits from the PC's
// memory less 6 GB (the room Windows keeps) down to 2 GB by 2 GB steps,
// through the PC's memory less 16 GB (the first start's).
std::vector<std::string> cap_list() { return {"off", "15", "20", "24", "30", "40shown", "60"}; }
std::vector<std::string> vram_list() {
    std::vector<std::string> v;
    const int64_t gb = card_gb();
    if (gb >= 1)
        for (int64_t mb = gb * 1024 - 512; mb > 0 && (mb >= 6656 || v.empty()); mb -= 1024) v.push_back(std::to_string(mb));
    v.push_back("windows");
    return v;
}
int64_t read_first() {
    ULONGLONG kb = 0;
    GetPhysicallyInstalledSystemMemory(&kb);
    const double ram_mb = double(kb / 1024);
    return std::max<int64_t>(2048, int64_t(std::floor((ram_mb - 16384.0) / 512.0)) * 512);
}
std::vector<std::string> read_list() {
    ULONGLONG kb = 0;
    GetPhysicallyInstalledSystemMemory(&kb);
    const int64_t ram_mb = int64_t(kb / 1024);
    int64_t top = read_first();
    // Windows keeps 6 GB of the RAM.
    while (top + 2048 <= ram_mb - 6144) top += 2048;
    // "nocap" first: no limit, up to all the RAM.
    std::vector<std::string> v{"nocap"};
    for (int64_t mb = top; mb >= 2048; mb -= 2048) v.push_back(std::to_string(mb));
    v.push_back("off");
    return v;
}

// A list of the launcher's values with the one now in it.
Values listed(std::vector<std::string> list, const std::string& now, size_t dflt,
              std::string (*word)(const std::string&)) {
    Values v;
    auto it = std::find(list.begin(), list.end(), now);
    if (it == list.end() && !now.empty()) {
        list.push_back(now);
        it = list.end() - 1;
    }
    v.at = it == list.end() ? dflt : size_t(it - list.begin());
    for (const std::string& x : list) v.words.push_back(word(x));
    v.dflt = dflt;
    return v;
}

std::string cap_now() {
    const std::string c = env_text(L"VICIOUS_FRAME_CAP");
    return c.empty() || c == "0" ? std::string("off") : c;
}
std::string dof_now(const State& s) {
    if (std::string n = next_of(s, "depth_of_field"); !n.empty()) return n;
    return env_text(L"VICIOUS_NO_DOF") == "1" ? "off" : "on";
}
std::string ao_now(const State& s) {
    if (std::string n = next_of(s, "ambient_occlusion"); !n.empty()) return n;
    return env_text(L"VICIOUS_AO") == "rt" ? "rt" : "game";
}
std::string ao_word(const std::string& x) {
    return x == "rt" ? std::string("Ray-traced") : std::string("Screen-space (console)");
}
std::string vram_now(const State& s) {
    if (std::string n = next_of(s, "video_memory"); !n.empty()) return n;
    const std::string v = env_text(L"VICIOUS_VIDEO_MEMORY_MB");
    return v.empty() ? std::string("windows") : v;
}
std::string read_now(const State& s) {
    if (std::string n = next_of(s, "read_ahead"); !n.empty()) return n;
    const std::string v = env_text(L"VICIOUS_READ_WARM_MB");
    return v.empty() || v == "0" ? std::string("off") : v;
}

Values extra_values(const State& s, const w::Entry& e) {
    Values v;
    switch (e.extra) {
    case w::Preset: {
        // High is the console's own settings.
        for (size_t p = 0; p < kPresets; ++p) v.words.push_back(std::string(PRESET_NAMES[p]) + (p == 3 ? " (console)" : ""));
        v.at = preset_now(s);
        if (v.at == kPresets) v.words.emplace_back("Custom");
        v.when = next_start_only() ? NextLaunch : Reload;
        if (graphics_lock_on()) {
            v.locked = true;
            v.why = GRAPHICS_LOCKED;
            v.when = NotAvailable;
        }
        break;
    }
    case w::FrameCap: {
        const auto word = [](const std::string& x) {
            if (x == "off") return std::string("Unlimited");
            if (x.ends_with("shown")) return x.substr(0, x.size() - 5) + " fps";
            return x + " fps";
        };
        // Waiting for the next start: the next start's cap shown, this run's beside it.
        const bool wait = next_start_only();
        std::string at = cap_now();
        if (wait)
            if (std::string n = next_of(s, "frame_cap"); !n.empty()) at = n;
        v = listed(cap_list(), at, 0, word);
        v.when = wait ? NextLaunch : Now;
        if (wait) v.running = word(cap_now());
        break;
    }
    case w::DepthOfField: {
        v = listed({"on", "off"}, dof_now(s), 0,
                   [](const std::string& x) { return x == "on" ? std::string("On (console)") : std::string("Off (+2 fps)"); });
        v.when = NextLaunch;
        const bool off_now = env_text(L"VICIOUS_NO_DOF") == "1";
        v.running = off_now ? "Off (+2 fps)" : "On (console)";
        if (graphics_lock_on()) {
            v.locked = true;
            v.why = GRAPHICS_LOCKED;
            v.when = NotAvailable;
        }
        break;
    }
    case w::AmbientOcclusion: {
        v = listed({"game", "rt"}, ao_now(s), 0, ao_word);
        v.when = NextLaunch;
        v.running = ao_word(env_text(L"VICIOUS_AO") == "rt" ? "rt" : "game");
        if (graphics_lock_on()) {
            v.locked = true;
            v.why = GRAPHICS_LOCKED;
            v.when = NotAvailable;
        }
        break;
    }
    case w::VideoMemory: {
        v = listed(vram_list(), vram_now(s), 0,
                   [](const std::string& x) { return x == "windows" ? std::string("No cap") : gb_text(x); });
        v.when = NextLaunch;
        const std::string now = env_text(L"VICIOUS_VIDEO_MEMORY_MB");
        v.running = now.empty() ? "No cap" : gb_text(now);
        break;
    }
    case w::ReadAhead: {
        const std::vector<std::string> list = read_list();
        const auto first = std::find(list.begin(), list.end(), std::to_string(read_first()));
        v = listed(list, read_now(s), size_t(first - list.begin()),
                   [](const std::string& x) {
                       return x == "off" ? std::string("Off") : x == "nocap" ? std::string("No cap") : gb_text(x);
                   });
        v.when = NextLaunch;
        const std::string now = env_text(L"VICIOUS_READ_WARM_MB");
        v.running = now.empty() || now == "0" ? "Off" : gb_text(now);
        break;
    }
    case w::VSync:
        v.words = {"Off", "On"};
        v.at = vicious_gpu_vsync_wanted() != 0 ? 1 : 0;
        v.dflt = 0;
        v.when = Now;
        break;
    case w::PerfPanel:
        v.words = {"Off", "FPS", "GPU", "CPU", "Full"};
        v.at = size_t(std::clamp(vicious_gpu_perf_mode(), 0, 4));
        v.dflt = 0;
        v.when = Now;
        break;
    case w::ShowAdvanced:
        v.words = {"Off", "On"};
        v.at = s.menu.advanced ? 1 : 0;
        v.dflt = 0;
        break;
    case w::Restart:
        v.words = {"-", "Restart now"};
        v.at = 0;
        v.dflt = 0;
        v.when = Now;
        if (!restart_offered()) {
            v.locked = true;
            v.why = "Only when the game was started from the launcher.";
            v.when = NotAvailable;
        }
        break;
    default: break;
    }
    // The running value matters only where it differs.
    if (v.when == NextLaunch && v.at < v.words.size() && v.running == v.words[v.at]) v.running.clear();
    return v;
}

// A value of a launcher's list picked for the next launch (`list` as
// extra_values had it).
void set_listed(State& s, std::string_view key, const std::vector<std::string>& list, size_t i) {
    if (i >= list.size()) return;
    put_next(s, key, list[i]);
    launcher_write(key, list[i]);
    out("settings       menu: " + std::string(key) + " -> " + list[i] + " at the next launch");
}

void set_extra(State& s, const w::Entry& e, size_t i) {
    switch (e.extra) {
    case w::Preset: apply_preset(s, i); break;
    case w::FrameCap: {
        const auto list = cap_list();
        if (i >= list.size()) return;
        if (next_start_only()) {
            set_listed(s, "frame_cap", list, i);
            break;
        }
        SetEnvironmentVariableW(L"VICIOUS_FRAME_CAP", list[i] == "off" ? nullptr : utf16(list[i]).c_str());
        launcher_write("frame_cap", list[i]);
        out("settings       menu: frame cap " + list[i]);
        break;
    }
    case w::VSync:
        i = std::min<size_t>(i, 1);
        vicious_gpu_vsync_set(int32_t(i));
        launcher_write("vsync", i == 1 ? "on" : "off");
        out(std::string("settings       menu: V-sync ") + (i == 1 ? "on" : "off"));
        break;
    case w::DepthOfField: set_listed(s, "depth_of_field", {"on", "off"}, i); break;
    case w::AmbientOcclusion: set_listed(s, "ambient_occlusion", {"game", "rt"}, i); break;
    case w::VideoMemory: {
        auto list = vram_list();
        if (const std::string now = vram_now(s); std::find(list.begin(), list.end(), now) == list.end()) list.push_back(now);
        set_listed(s, "video_memory", list, i);
        break;
    }
    case w::ReadAhead: {
        auto list = read_list();
        if (const std::string now = read_now(s); std::find(list.begin(), list.end(), now) == list.end()) list.push_back(now);
        set_listed(s, "read_ahead", list, i);
        break;
    }
    case w::PerfPanel: {
        static constexpr std::string_view PANEL[] = {"off", "fps", "gpu", "cpu", "full"};
        i = std::min<size_t>(i, 4);
        vicious_gpu_perf_set(int32_t(i));
        launcher_write("perf_panel", PANEL[i]);
        break;
    }
    case w::ShowAdvanced: s.menu.advanced = i == 1; break;
    case w::Restart:
        if (i == 1 && restart_offered()) {
            out("settings       menu: restart");
            restart_game();
        }
        break;
    default: break;
    }
}

// ---- the pages ----

std::vector<Item> items_of(const State& s, size_t page, bool advanced) {
    std::vector<Item> v;
    if (page == w::Developer) {
        static constexpr std::pair<std::string_view, std::string_view> KEYS[] = {
            {"F1", "Performance panel"},          {"F2", "Free the mouse pointer"},
            {"F3", "This menu"},                  {"F6 or Numpad 0", "Pick what is under the reticle (when on)"},
            {"F7", "Save the frame"},             {"F8", "Pass recorder (when on)"},
            {"Ctrl+F8", "Mark the log"},
        };
        v.push_back({Kind::Heading, nullptr, SIZE_MAX, "Keys of this build", {}});
        for (const auto& [k, what] : KEYS) v.push_back({Kind::Info, nullptr, SIZE_MAX, std::string(what), std::string(k)});
        v.push_back({Kind::Heading, nullptr, SIZE_MAX, "Build", {}});
        v.push_back({Kind::Info, nullptr, SIZE_MAX, "Diagnostics build", std::string(kVersion)});
        return v;
    }
    // The heading of a row left out goes to the next row shown.
    std::string_view carried;
    size_t more = 0;
    for (const w::Entry& e : w::entries()) {
        if (size_t(e.page) != page) continue;
        // The Advanced page's settings show once Show advanced settings is on.
        if (e.page == w::Advanced && e.extra == w::NotExtra && !advanced) {
            if (opt_of(s, e.key)) ++more;
            continue;
        }
        // The title's render scale (a part of the resolution): left out while
        // the render size is the launcher's pick (render_size_in_game); the
        // brightness, the game's own, is not offered; the game's frame-rate
        // target follows the frame rate limit at each launch.
        if ((e.key == "scaling_mode" && !render_size_in_game()) || e.key == "gamma" || e.key == "frame_rate") {
            if (!e.heading.empty()) carried = e.heading;
            continue;
        }
        // Only with a DualSense connected.
        if (e.key == "dualsense_triggers" && !input::dualsense_there()) continue;
        // A row of the table this version does not have is left out, with its heading.
        const auto o = e.extra == w::NotExtra ? opt_of(s, e.key) : std::nullopt;
        if (e.extra == w::NotExtra && !o) continue;
        const std::string_view heading = e.heading.empty() ? carried : e.heading;
        carried = {};
        if (!heading.empty()) v.push_back({Kind::Heading, nullptr, SIZE_MAX, std::string(heading), {}});
        if (e.extra != w::NotExtra) v.push_back({Kind::Setting, &e});
        else v.push_back({Kind::Setting, &e, *o});
    }
    if (page == w::Advanced) {
        for (const int32_t group : {VICIOUS_GAME_SETTINGS_PAGE_PICTURE, VICIOUS_GAME_SETTINGS_PAGE_UNTESTED}) {
            bool headed = false;
            for (size_t i = 0; i < s.opts.size(); ++i) {
                const Setting& d = *s.opts[i].def;
                if (d.page != group || w::find(key_of(d)) || w::dropped(key_of(d))) continue;
                ++more;
                if (!advanced) continue;
                if (!headed) {
                    v.push_back({Kind::Heading, nullptr, SIZE_MAX, group == VICIOUS_GAME_SETTINGS_PAGE_PICTURE ? "Backend" : "Other",
                                 {}});
                    headed = true;
                }
                v.push_back({Kind::Setting, nullptr, i});
            }
        }
        if (!advanced) v.push_back({Kind::Info, nullptr, SIZE_MAX, "Settings listed when shown", std::to_string(more)});
    }
    return v;
}

bool selectable(const Item& it) { return it.kind == Kind::Setting; }

// The cursor on a row it can stand on: `c`, else the next one, else the one
// before.
size_t settle(const std::vector<Item>& items, size_t c) {
    if (items.empty()) return 0;
    c = std::min(c, items.size() - 1);
    for (size_t i = c; i < items.size(); ++i)
        if (selectable(items[i])) return i;
    for (size_t i = c; i-- > 0;)
        if (selectable(items[i])) return i;
    return c;
}

size_t step(const std::vector<Item>& items, size_t c, int dir) {
    const size_t n = items.size();
    if (n == 0) return 0;
    for (int64_t k = 1; k <= int64_t(n); ++k) {
        const size_t i = size_t(((int64_t(c) + dir * k) % int64_t(n) + int64_t(n)) % int64_t(n));
        if (selectable(items[i])) return i;
    }
    return c;
}

Values values_of(const State& s, const Item& it) {
    if (it.opt != SIZE_MAX) return table_values(s, it.opt);
    if (it.entry) return extra_values(s, *it.entry);
    return {};
}

std::string key_of_item(const State& s, const Item& it) {
    if (it.opt != SIZE_MAX) return std::string(key_of(*s.opts[it.opt].def));
    return it.entry ? std::string(it.entry->key) : std::string();
}

void set_value(State& s, const Item& it, size_t i, bool confirmable) {
    if (it.opt != SIZE_MAX) {
        const Layout l = layout_of(s.opts[it.opt]);
        set_table(s, it.opt, pick_at(l, i), confirmable);
    } else if (it.entry) {
        set_extra(s, *it.entry, i);
    }
}

// A row the undo and the page reset leave alone (the preset follows the
// rest; the Advanced switch only shows rows).
bool derived(const Item& it) {
    return it.entry && (it.entry->extra == w::Preset || it.entry->extra == w::ShowAdvanced || it.entry->extra == w::Restart);
}

// The first row shown with the cursor `c` in view (and the heading right
// above it), from `top`, the one shown so far.
size_t top_for(const std::vector<Item>& items, size_t c, size_t top) {
    const uint32_t fit = vicious_gpu_menu_rows_fit();
    const size_t rows = fit == 0 ? FIT_BEFORE_DRAWN : size_t(fit);
    if (items.size() <= rows) return 0;
    top = std::min(top, items.size() - rows);
    const size_t first = c > 0 && items[c - 1].kind == Kind::Heading ? c - 1 : c;
    if (first < top) top = first;
    else if (c >= top + rows) top = c + 1 - rows;
    return top;
}

void keep_in_view(State& s, const std::vector<Item>& items) {
    const size_t page = s.menu.page;
    s.menu.top[page] = top_for(items, s.menu.cursor[page], s.menu.top[page]);
}

// Each row's value now, by its key, for Undo.
std::vector<std::pair<std::string, size_t>> snapshot(const State& s) {
    std::vector<std::pair<std::string, size_t>> v;
    for (size_t p = 0; p < page_count(); ++p)
        for (const Item& it : items_of(s, p, true)) {
            if (it.kind != Kind::Setting || derived(it)) continue;
            std::string key = key_of_item(s, it);
            if (std::any_of(v.begin(), v.end(), [&](const auto& x) { return x.first == key; })) continue;
            v.emplace_back(std::move(key), values_of(s, it).at);
        }
    return v;
}

void undo(State& s) {
    s.menu.waiting.clear();
    s.menu.confirm.reset();
    size_t n = 0;
    for (size_t p = 0; p < page_count(); ++p)
        for (const Item& it : items_of(s, p, true)) {
            if (it.kind != Kind::Setting || derived(it)) continue;
            const std::string key = key_of_item(s, it);
            const auto was = std::find_if(s.menu.opened.begin(), s.menu.opened.end(), [&](const auto& x) { return x.first == key; });
            if (was == s.menu.opened.end()) continue;
            const Values v = values_of(s, it);
            if (v.locked || v.at == was->second || was->second >= v.words.size()) continue;
            set_value(s, it, was->second, false);
            ++n;
        }
    s.menu.note = n == 0 ? "Nothing changed since the menu opened." : "Changes since the menu opened undone.";
}

void reset_page(State& s) {
    size_t n = 0;
    for (const Item& it : items_of(s, s.menu.page, s.menu.advanced)) {
        if (it.kind != Kind::Setting || derived(it)) continue;
        const Values v = values_of(s, it);
        if (!v.dflt || v.locked || v.at == *v.dflt) continue;
        set_value(s, it, *v.dflt, false);
        ++n;
    }
    s.menu.note = n == 0 ? "This page is at its defaults." : "This page is back to its defaults.";
}

void keep(State& s) {
    s.menu.confirm.reset();
    s.menu.note = "Kept.";
}

void revert(State& s) {
    if (!s.menu.confirm) return;
    const Menu::Confirm c = *s.menu.confirm;
    s.menu.confirm.reset();
    apply_table(s, c.opt, c.was);
    s.menu.note = "Put back as it was.";
}

void close(State& s) {
    auto waiting = std::exchange(s.menu.waiting, {});
    for (const auto& [o, p] : waiting) apply_table(s, o, p);
    s.menu.confirm.reset();
    s.menu.open = false;
    s.menu.repeat.reset();
    s.menu.note.reset();
    s.menu.swallow = true;
    vicious_gpu_menu_hide();
}

// A change of the row the cursor is on: one value less (LEFT), one more
// (RIGHT) or the next round the list (CONFIRM).
void change_at(State& s, const Item& it, uint32_t act) {
    if (it.kind != Kind::Setting) return;
    const Values v = values_of(s, it);
    if (v.locked) {
        s.menu.note = v.why;
        return;
    }
    const size_t n = v.words.size();
    if (n == 0) return;
    size_t to = v.at;
    if (act & LEFT) to = v.at > 0 ? v.at - 1 : v.at;
    else if (act & RIGHT) to = v.at + 1 < n ? v.at + 1 : v.at;
    else if (act & CONFIRM) to = (v.at + 1) % n;
    if (to != v.at) set_value(s, it, to, true);
}

void turn_page(State& s, int dir) {
    const size_t n = page_count();
    s.menu.page = (s.menu.page + n + size_t(dir + int(n))) % n;
}

void act_on(State& s, uint32_t act) {
    if (s.menu.confirm) {
        if (act & CONFIRM) keep(s);
        else if (act & BACK) revert(s);
        return;
    }
    s.menu.note.reset();
    if (act & BACK) {
        close(s);
        return;
    }
    if (act & PREV_PAGE) return turn_page(s, -1);
    if (act & NEXT_PAGE) return turn_page(s, 1);
    if (act & UNDO) return undo(s);
    if (act & RESET) return reset_page(s);
    const auto items = items_of(s, s.menu.page, s.menu.advanced);
    size_t& c = s.menu.cursor[s.menu.page];
    c = settle(items, c);
    if (items.empty()) return;
    if (act & UP) c = step(items, c, -1);
    else if (act & DOWN) c = step(items, c, 1);
    else if (act & (LEFT | RIGHT | CONFIRM)) change_at(s, items[c], act);
    keep_in_view(s, items);
}

// ---- the panel ----

std::string status_line(const Opt& o) {
    std::string t = ours_status(o.def->target.tag);
    // Lines that name the layer's switches are for the log.
    if (t.find("VICIOUS_") != std::string::npos || t.find("environment") != std::string::npos) return {};
    return t;
}

// The render size DLSS makes of the output at `scale`, each side to the
// nearest multiple of 16 and not past the output's.
uint32_t side(uint32_t o, double scale) {
    const double n = std::min(std::floor(double(o) * scale / 16.0 + 0.5), std::floor(double(o) / 16.0));
    return uint32_t(std::max(1.0, n)) * 16;
}

void show(const State& s) {
    const size_t page = s.menu.page;
    const auto items = items_of(s, page, s.menu.advanced);
    const size_t c = settle(items, s.menu.cursor[page]);
    std::deque<std::string> texts;
    const auto T = [&](std::string t) -> vicious_gpu_menu_text_t {
        texts.push_back(std::move(t));
        return {texts.back().data(), texts.back().size()};
    };
    std::vector<vicious_gpu_menu_text_t> tabs;
    for (size_t p = 0; p < page_count(); ++p) tabs.push_back(T(std::string(w::page_name(w::Page(p)))));
    std::vector<vicious_gpu_menu_row_t> rows;
    for (size_t i = 0; i < items.size(); ++i) {
        const Item& it = items[i];
        vicious_gpu_menu_row_t r{};
        switch (it.kind) {
        case Kind::Heading:
            r.kind = VICIOUS_GPU_MENU_ROW_HEADING;
            r.label = T(upper(it.label));
            break;
        case Kind::Info:
            r.kind = VICIOUS_GPU_MENU_ROW_INFO;
            r.label = T(it.label);
            r.value = T(it.value);
            break;
        case Kind::Setting: {
            const Values v = values_of(s, it);
            r.kind = VICIOUS_GPU_MENU_ROW_SETTING;
            r.label = T(it.entry ? std::string(it.entry->label) : std::string(label_of(*s.opts[it.opt].def)));
            std::string value = v.at < v.words.size() ? v.words[v.at] : std::string();
            if (v.dflt && *v.dflt == v.at) value += "  •";
            r.value = T(std::move(value));
            if (v.locked) r.flags |= VICIOUS_GPU_MENU_ROW_LOCKED;
            if (v.waiting) r.flags |= VICIOUS_GPU_MENU_ROW_WAITING;
            if (v.at == 0) r.flags |= VICIOUS_GPU_MENU_ROW_AT_FIRST;
            if (v.at + 1 >= v.words.size()) r.flags |= VICIOUS_GPU_MENU_ROW_AT_LAST;
            r.when = v.when;
            break;
        }
        }
        if (i == c && selectable(it)) r.flags |= VICIOUS_GPU_MENU_ROW_SELECTED;
        rows.push_back(r);
    }
    vicious_gpu_menu_t m{};
    m.tabs = tabs.data();
    m.tab_count = tabs.size();
    m.tab = page;
    m.rows = rows.data();
    m.row_count = rows.size();
    m.cursor = c;
    m.top = top_for(items, c, s.menu.top[page]);
    m.pad = s.menu.pad ? 1 : 0;
    // The details of the cursor's row.
    std::string title, about, cost, effect, note;
    if (!items.empty() && selectable(items[c])) {
        const Item& it = items[c];
        const Opt* opt = it.opt != SIZE_MAX ? &s.opts[it.opt] : nullptr;
        title = it.entry ? std::string(it.entry->label) : std::string(label_of(*opt->def));
        about = it.entry ? std::string(it.entry->about) : std::string(about_of(*opt->def));
        if (it.entry) {
            m.impact = it.entry->impact;
            if (!it.entry->memory.empty()) cost = "Memory: " + std::string(it.entry->memory) + ".";
        }
        {
            const Values v = values_of(s, it);
            m.when = v.when;
            if (v.dflt && *v.dflt < v.words.size() && !derived(it)) effect = "Default: " + v.words[*v.dflt] + ".";
            if (opt && opt->def->target.tag == VICIOUS_GAME_SETTINGS_TARGET_UPSCALER_SCALE &&
                (!v.locked || (render_size_waits(*opt->def) && !dlss_off(s))))
                if (const auto size = output_size_of(s)) {
                    const auto ch = choice_of(*opt, pick_at(layout_of(*opt), v.at));
                    if (ch) {
                        const double scale = choice_value(*opt->def, *ch);
                        effect += " Renders " + std::to_string(side(size->first, scale)) + "x" +
                                  std::to_string(side(size->second, scale)) + ", shown at " + std::to_string(size->first) +
                                  "x" + std::to_string(size->second) + ".";
                    }
                }
            if (opt)
                if (const std::string st = status_line(*opt); !st.empty()) effect += (effect.empty() ? "" : " ") + st;
            if (s.menu.note) note = *s.menu.note;
            else if (v.locked) note = v.why;
            else if (v.waiting) note = "Applies when you close the menu: the game reloads its renderer for a moment.";
            else if (!v.running.empty()) note = "This run: " + v.running + ". The new value applies at the next launch.";
        }
    } else if (s.menu.note) {
        note = *s.menu.note;
    }
    m.title = T(title);
    m.about = T(about);
    m.cost = T(cost);
    m.effect = T(effect);
    m.note = T(note);
    if (s.menu.confirm) {
        const auto rest = std::chrono::duration<double>(s.menu.confirm->until - std::chrono::steady_clock::now()).count();
        const int64_t left = std::max<int64_t>(int64_t(std::ceil(rest)), 0);
        m.banner = T("Keep this display mode? It goes back in " + std::to_string(left) + " s.");
    }
    m.version = T(std::string(kVersion) + (diagnostics() ? "  ·  diagnostics build" : ""));
    // The hints.
    std::vector<vicious_gpu_menu_prompt_t> prompts;
    const auto hint = [&](uint8_t action, uint8_t style, std::string glyph, std::string text) {
        prompts.push_back({action, style, T(std::move(glyph)), T(std::move(text))});
    };
    if (s.menu.confirm) {
        if (s.menu.pad) {
            hint(KeepAct, 1, "A", "Keep");
            hint(RevertAct, 2, "B", "Go back");
        } else {
            hint(KeepAct, 0, "Enter", "Keep");
            hint(RevertAct, 0, "Esc", "Go back");
        }
    } else if (s.menu.pad) {
        hint(NoAct, 5, "D-pad", "Move and change");
        hint(NoAct, 5, "LB RB", "Page");
        hint(UndoAct, 4, "Y", "Undo");
        hint(ResetAct, 3, "X", "Reset page");
        hint(CloseAct, 2, "B", "Close");
    } else {
        hint(NoAct, 0, "↑↓", "Move");
        hint(NoAct, 0, "←→", "Change");
        hint(NoAct, 0, "Q E", "Page");
        hint(UndoAct, 0, "Backspace", "Undo");
        hint(ResetAct, 0, "Del", "Reset page");
        hint(CloseAct, 0, "Esc", "Close");
    }
    m.prompts = prompts.data();
    m.prompt_count = prompts.size();
    vicious_gpu_menu_show(&m);
}

void open(State& s) {
    s.menu.open = true;
    s.menu.swallow = false;
    s.menu.note.reset();
    s.menu.waiting.clear();
    s.menu.confirm.reset();
    s.menu.opened = snapshot(s);
    if (s.menu.page >= page_count()) s.menu.page = 0;
    show(s);
}

// The mouse pointer was shown for the menu this many times over the game's
// hiding (ShowCursor's count), taken back after it closes. The window's
// thread alone.
int cursor_shown = 0;

}  // namespace

std::vector<std::string> wrap(std::string_view text, size_t width) {
    std::vector<std::string> lines(1);
    size_t i = 0;
    const auto ws = [](char c) { return c == ' ' || (c >= '\t' && c <= '\r'); };
    while (i < text.size()) {
        while (i < text.size() && ws(text[i])) ++i;
        if (i >= text.size()) break;
        size_t j = i;
        while (j < text.size() && !ws(text[j])) ++j;
        const std::string_view word = text.substr(i, j - i);
        i = j;
        std::string& line = lines.back();
        if (!line.empty() && line.size() + 1 + word.size() > width) {
            lines.emplace_back(word);
        } else {
            if (!line.empty()) line += ' ';
            line += word;
        }
    }
    return lines;
}

bool input(uint32_t held, bool anything) {
    auto g = lock_state();
    if (!state()) return false;
    State& s = *state();
    sweep_tick(s);
    const uint32_t pressed = held & ~s.menu.held & ~FROM_PAD;
    s.menu.held = held;
    if (pressed & TOGGLE) {
        if (s.menu.open) close(s);
        else open(s);
        return true;
    }
    if (!s.menu.open) {
        if (s.menu.swallow && anything) return true;
        s.menu.swallow = false;
        return false;
    }
    bool redraw = false;
    if (pressed != 0) {
        const bool pad = (held & FROM_PAD) != 0;
        if (pad != s.menu.pad) {
            s.menu.pad = pad;
            redraw = true;
        }
    }
    const auto now = std::chrono::steady_clock::now();
    uint32_t act = pressed;
    if (pressed & DIRECTIONS) {
        const uint32_t d = pressed & DIRECTIONS;
        s.menu.repeat = std::pair{d & (0u - d), now + REPEAT_AFTER};
    } else if (s.menu.repeat && (held & s.menu.repeat->first) == 0) {
        s.menu.repeat.reset();
    } else if (s.menu.repeat && now >= s.menu.repeat->second) {
        act |= s.menu.repeat->first;
        s.menu.repeat->second = now + REPEAT_EVERY;
    }
    if (act != 0) {
        act_on(s, act);
        redraw = true;
    }
    // The display change's count down: back as it was at its end.
    if (s.menu.open && s.menu.confirm) {
        const auto left = s.menu.confirm->until - now;
        if (left <= std::chrono::steady_clock::duration::zero()) {
            revert(s);
            redraw = true;
        } else {
            const int64_t secs = int64_t(std::ceil(std::chrono::duration<double>(left).count()));
            if (secs != s.menu.confirm->shown) {
                s.menu.confirm->shown = secs;
                redraw = true;
            }
        }
    }
    if (s.menu.open && redraw) show(s);
    return true;
}

bool mouse(void* hwnd_ptr, uint32_t message, size_t wparam, intptr_t lparam, intptr_t* result) {
    const HWND hwnd = static_cast<HWND>(hwnd_ptr);
    // Only the pointer's messages wait for the state: the window's thread
    // never waits on it for the rest (a move or a resize sent to it).
    if (message != WM_SETCURSOR && (message < WM_MOUSEFIRST || message > WM_MOUSELAST)) return false;
    auto g = lock_state();
    const bool open_now = state() && state()->menu.open;
    if (!open_now) {
        // The pointer shown for the menu hidden again, as the game had it.
        if (cursor_shown > 0 && message == WM_SETCURSOR) {
            for (; cursor_shown > 0; --cursor_shown) ShowCursor(FALSE);
        }
        return false;
    }
    State& s = *state();
    if (message == WM_SETCURSOR) {
        if ((lparam & 0xFFFF) != HTCLIENT) return false;
        // Shown over the game's hiding: counted up to visible, no further.
        int n = ShowCursor(TRUE);
        ++cursor_shown;
        if (n > 0) {
            ShowCursor(FALSE);
            --cursor_shown;
        }
        while (n < 0 && cursor_shown < 16) {
            n = ShowCursor(TRUE);
            ++cursor_shown;
        }
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
        *result = 1;
        return true;
    }
    *result = 0;
    POINT at{int16_t(lparam & 0xFFFF), int16_t((lparam >> 16) & 0xFFFF)};
    if (message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL) ScreenToClient(hwnd, &at);
    RECT client{};
    if (!GetClientRect(hwnd, &client) || client.right <= 0 || client.bottom <= 0) return true;
    const float x = float(at.x) / float(client.right), y = float(at.y) / float(client.bottom);
    int32_t index = 0;
    const int32_t hit = vicious_gpu_menu_hit(x, y, &index);
    bool redraw = false;
    if (message != WM_MOUSEMOVE || hit == VICIOUS_GPU_MENU_HIT_ROW) {
        if (s.menu.pad) redraw = true;
        s.menu.pad = false;
    }
    const auto items = items_of(s, s.menu.page, s.menu.advanced);
    const auto on_row = [&](int32_t i) {
        return i >= 0 && size_t(i) < items.size() && selectable(items[size_t(i)]);
    };
    size_t& c = s.menu.cursor[s.menu.page];
    switch (message) {
    case WM_MOUSEMOVE:
        if (!s.menu.confirm && (hit == VICIOUS_GPU_MENU_HIT_ROW || hit == VICIOUS_GPU_MENU_HIT_LESS ||
                                hit == VICIOUS_GPU_MENU_HIT_MORE) &&
            on_row(index) && c != size_t(index)) {
            c = size_t(index);
            redraw = true;
        }
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (hit == VICIOUS_GPU_MENU_HIT_PROMPT) {
            switch (index) {
            case CloseAct: close(s); break;
            case UndoAct: undo(s); break;
            case ResetAct: reset_page(s); break;
            case KeepAct: keep(s); break;
            case RevertAct: revert(s); break;
            default: break;
            }
            redraw = true;
        } else if (s.menu.confirm) {
            break;
        } else if (hit == VICIOUS_GPU_MENU_HIT_TAB && index >= 0 && size_t(index) < page_count()) {
            s.menu.page = size_t(index);
            s.menu.note.reset();
            redraw = true;
        } else if ((hit == VICIOUS_GPU_MENU_HIT_ROW || hit == VICIOUS_GPU_MENU_HIT_LESS || hit == VICIOUS_GPU_MENU_HIT_MORE) &&
                   on_row(index)) {
            c = size_t(index);
            s.menu.note.reset();
            const uint32_t act = hit == VICIOUS_GPU_MENU_HIT_LESS ? LEFT : hit == VICIOUS_GPU_MENU_HIT_MORE ? RIGHT : CONFIRM;
            change_at(s, items[c], act);
            redraw = true;
        }
        break;
    case WM_RBUTTONDOWN:
        if (s.menu.confirm) revert(s);
        else close(s);
        redraw = true;
        break;
    case WM_MOUSEWHEEL:
        if (!s.menu.confirm && !items.empty()) {
            const int16_t delta = int16_t((wparam >> 16) & 0xFFFF);
            c = step(items, settle(items, c), delta > 0 ? -1 : 1);
            keep_in_view(s, items);
            redraw = true;
        }
        break;
    default: break;
    }
    if (s.menu.open && redraw) show(s);
    return true;
}

}  // namespace vicious::hle::options
