// The layer's settings: the state, the file's load, and the title's apply,
// update and update-condition points (options.h says how a value reaches
// the title).
#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

#include "bridge/gpu.h"
#include "bridge/gpuhost.h"
#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "core/patient.h"
#include "hle/guards/guards.h"
#include "hle/input/input.h"
#include "hle/options/options.h"

namespace vicious::hle::options {
namespace {

std::mutex state_mutex;
std::optional<State> the_state;

// Ray tracing mode (0 off, 1 reduced, 2 full) and whether graphics are held
// at ultra: the settings menu's options.
std::atomic<uint8_t> rt_mode{2};
std::atomic<bool> gfx_ultra{false};

// The output size this run's first settings apply made current (0, 0 before).
std::mutex run_output_lock;
std::pair<uint32_t, uint32_t> run_output{0, 0};
// Called once with the run's output size at the first settings apply.
std::atomic<void (*)(uint32_t, uint32_t)> on_output{nullptr};
// Told the global illumination level the title is given (vicious_hle_options_on_gi).
std::atomic<void (*)(double)> on_gi{nullptr};
// The global illumination level last given to the title (-1: none yet), read
// by the GPU side (vicious_hle_options_gi_level).
std::atomic<int32_t> gi_level{-1};
constexpr std::string_view GI_KEY = "global_illumination_quality";
// The object distance last given to the title (1: its own), for the one it
// writes over at each load (vicious_hle_options_object_distance).
std::atomic<float> object_distance{1.0f};
constexpr std::string_view OBJECT_KEY = "lod_scale";
// The title's recording threads this run (vicious_hle_options_recorders): the
// contexts of its asynchronous compute have room for its own five only.
std::atomic<size_t> recorders_now{5};
constexpr std::string_view ASYNC_KEY = "async_compute_enabled";

bool diagnostics() { return vicious_hle_diagnostics() != 0; }

// Diagnostics: what the hooks of the manager's update and of its condition
// saw since the last report.
namespace count {

std::atomic<bool> has_table{false};
Manager table{};
std::atomic<uint64_t> calls{0}, asked{0}, pending{0}, restart{0}, waiting{0}, held{0}, given{0}, unchanged{0};

void entered(uintptr_t manager) {
    calls.fetch_add(1, std::memory_order_relaxed);
    if (!has_table.load(std::memory_order_acquire)) return;
    const bool p = *reinterpret_cast<const uint8_t*>(manager + table.pending_flag_at) != 0;
    const bool r = *reinterpret_cast<const uint8_t*>(manager + table.restart_flag_at) != 0;
    pending.fetch_add(p ? 1 : 0, std::memory_order_relaxed);
    restart.fetch_add(r ? 1 : 0, std::memory_order_relaxed);
}

void report() {
    const auto take = [](std::atomic<uint64_t>& c) { return c.exchange(0, std::memory_order_relaxed); };
    const uint64_t c = take(calls), a = take(asked), p = take(pending), r = take(restart), w = take(waiting),
                   h = take(held), g = take(given), u = take(unchanged);
    const bool q = queued.load(std::memory_order_relaxed);
    if (c == 0 && g == 0 && !q) return;
    log(Level::Debug, kTarget,
        "settings manager's update since the last report: " + std::to_string(c) +
            " calls, at entry the pending flag set in " + std::to_string(p) + " and the restart flag in " +
            std::to_string(r) + "; its condition asked " + std::to_string(a) + " times, " + std::to_string(w) +
            " with a change of ours waiting, " + std::to_string(h) + " of them held by a flag; " + std::to_string(g) +
            " sets given (" + std::to_string(u) + " taken as no change); a change of ours waiting now: " +
            (q ? "yes" : "no"));
}

}  // namespace count

// An f64 as the shortest text that reads back.
std::string plain(double v) {
    char b[64];
    const auto r = std::to_chars(b, b + sizeof b, v);
    return std::string(b, r.ptr);
}

std::optional<double> parse_f64(std::string_view s) {
    if (!s.empty() && s[0] == '+') {
        s.remove_prefix(1);
        if (!s.empty() && (s[0] == '-' || s[0] == '+')) return std::nullopt;
    }
    if (s.empty()) return std::nullopt;
    double v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc() || r.ptr != s.data() + s.size()) return std::nullopt;
    return v;
}

std::optional<std::pair<size_t, double>> by_text(const Setting& s, std::string_view t) {
    for (size_t i = 0; i < s.choices.len; ++i)
        if (equal_ignoring_ascii_case(choice_text(s, i), t)) return std::pair{i, choice_value(s, i)};
    return std::nullopt;
}

// The environment's value for `s`, if a variable fixes it.
std::optional<std::pair<std::string, double>> env(const Setting& s) {
    const auto var = env_of(s);
    if (!var) return std::nullopt;
    const auto raw = guards::env_raw(std::string(*var).c_str());
    if (!raw) return std::nullopt;
    const std::string t = guards::trimmed_copy(*raw);
    const auto text_value = [&]() -> std::optional<double> {
        if (const auto c = by_text(s, t)) return c->second;
        return std::nullopt;
    };
    std::optional<double> value;
    switch (s.target.tag) {
    case VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE: {
        // One of the title's sizes, or one in the screen's own shape.
        value = text_value();
        if (value) break;
        uint32_t w = 0, h = 0;
        const char* const end = t.data() + t.size();
        const auto a = std::from_chars(t.data(), end, w);
        if (a.ec != std::errc() || a.ptr == end || (*a.ptr != 'x' && *a.ptr != 'X')) break;
        const auto b = std::from_chars(a.ptr + 1, end, h);
        if (b.ec == std::errc() && b.ptr == end && gs::own_shape(w, h)) value = gs::size(w, h);
        break;
    }
    case VICIOUS_GAME_SETTINGS_TARGET_UPSCALER_SCALE: {
        const auto v = parse_f64(t);
        if (v && *v >= 0.33 && *v <= 1.0) value = v;
        break;
    }
    case VICIOUS_GAME_SETTINGS_TARGET_FIELD: {
        const auto v = parse_unsigned(t);
        if (v && *v >= 1 && *v <= 1000) value = double(*v);
        break;
    }
    case VICIOUS_GAME_SETTINGS_TARGET_UPSCALER:
    case VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATOR: {
        // One of the option's own values, by its text, or its number; off
        // also leaves the title's upscaler unhooked.
        const bool up = s.target.tag == VICIOUS_GAME_SETTINGS_TARGET_UPSCALER;
        if (t == "0" && up) value = 0.0;
        else if (t == "1") value = 1.0;
        else value = text_value();
        break;
    }
    case VICIOUS_GAME_SETTINGS_TARGET_SHARPENING: {
        // A strength from 0 to 1, or off.
        if (equal_ignoring_ascii_case(t, "off")) value = 0.0;
        else if (const auto v = parse_f64(t); v && *v >= 0.0 && *v <= 1.0) value = v;
        break;
    }
    case VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATION: {
        // The same, or the variable's numbers: 0 none, 1 or 2 one picture to
        // each frame, 3 two, 4 three.
        if (t == "0") value = 0.0;
        else if (t == "1" || t == "2") value = 1.0;
        else if (t == "3") value = 2.0;
        else if (t == "4") value = 3.0;
        else if (t == "5") value = 4.0;
        else if (t == "6") value = 5.0;
        else value = text_value();
        break;
    }
    case VICIOUS_GAME_SETTINGS_TARGET_SCREEN_VIGNETTE:
    case VICIOUS_GAME_SETTINGS_TARGET_FILM_GRAIN:
    case VICIOUS_GAME_SETTINGS_TARGET_LENS_FLARE:
    case VICIOUS_GAME_SETTINGS_TARGET_CHROMATIC_ABERRATION:
    case VICIOUS_GAME_SETTINGS_TARGET_HDR:
    case VICIOUS_GAME_SETTINGS_TARGET_HDR_WINDOWS: {
        // 0 leaves the effect out (HDR: off), 1 keeps it (HDR: on), or off / on.
        if (t == "0") value = 0.0;
        else if (t == "1") value = 1.0;
        else value = text_value();
        break;
    }
    case VICIOUS_GAME_SETTINGS_TARGET_TEXTURE_DETAIL: {
        // The levels down, 0 to 2, or one of the option's own values.
        if (t == "0") value = 0.0;
        else if (t == "1") value = 1.0;
        else if (t == "2") value = 2.0;
        else value = text_value();
        break;
    }
    default:
        // One of the option's own values, by its text (an output size as
        // `2560x1440`).
        value = text_value();
        break;
    }
    if (value) return std::pair{t, *value};
    log(Level::Warn, kTarget, "settings: " + std::string(*var) + "=" + *raw + " is not a value this option takes, not used");
    return std::nullopt;
}

// Reads a field of a settings block.
double read(const uint8_t* block, size_t at, int32_t kind) {
    const uint8_t* p = block + at;
    switch (kind) {
    case VICIOUS_GAME_SETTINGS_KIND_BOOL: return double(*p);
    case VICIOUS_GAME_SETTINGS_KIND_U32: { uint32_t v; std::memcpy(&v, p, 4); return double(v); }
    case VICIOUS_GAME_SETTINGS_KIND_I32: { int32_t v; std::memcpy(&v, p, 4); return double(v); }
    default: { float v; std::memcpy(&v, p, 4); return double(v); }
    }
}

// Float-to-integer casts: saturating, NaN to 0.
uint32_t as_u32(double v) { return std::isnan(v) ? 0 : v <= 0 ? 0 : v >= 4294967295.0 ? 0xffff'ffffu : uint32_t(v); }
int32_t as_i32(double v) {
    return std::isnan(v) ? 0 : v <= -2147483648.0 ? INT32_MIN : v >= 2147483647.0 ? INT32_MAX : int32_t(v);
}

// Writes a field of a settings block.
void write(uint8_t* block, size_t at, int32_t kind, double v) {
    uint8_t* p = block + at;
    switch (kind) {
    case VICIOUS_GAME_SETTINGS_KIND_BOOL: *p = v != 0.0 ? 1 : 0; break;
    case VICIOUS_GAME_SETTINGS_KIND_U32: { const uint32_t x = as_u32(v); std::memcpy(p, &x, 4); break; }
    case VICIOUS_GAME_SETTINGS_KIND_I32: { const int32_t x = as_i32(v); std::memcpy(p, &x, 4); break; }
    default: { const float x = float(v); std::memcpy(p, &x, 4); break; }
    }
}

// The value an option has in a settings block; none for one of the layer's
// own options.
std::optional<double> get(const uint8_t* block, const vicious_game_settings_target& t) {
    if (t.tag == VICIOUS_GAME_SETTINGS_TARGET_FIELD) return read(block, t.field_at, t.field_kind);
    if (t.tag == VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE)
        return gs::size(uint32_t(read(block, t.output_size_width_at, VICIOUS_GAME_SETTINGS_KIND_U32)),
                        uint32_t(read(block, t.output_size_height_at, VICIOUS_GAME_SETTINGS_KIND_U32)));
    return std::nullopt;
}

// The UI plane for a `w` x `h` output (the video settings' uiOverlay +0x638
// and uiResolution +0x63C, +0x640): none at 4K (the UI drawn at the
// output's size); 4K for every other output, scaled onto it, so the UI keeps
// the same size relative to the output at every resolution (the console's
// own Series S settings: a 4K plane over a 1080p output). An output that is not
// 16:9 has the plane in its own shape, no side smaller than that one's.
// VICIOUS_UI_PLANE_4K=1: at 4K too, so frame generation gets the picture
// without the UI in it.
// VICIOUS_HUD_SIZE (75 to 125 percent, 100: as the title has it): the title
// draws each part of the UI at a fixed size on the plane, so a smaller plane
// shows it larger on the output, a larger one smaller; at every output then.
std::pair<uint32_t, uint32_t> ui_plane_for(uint32_t w, uint32_t h) {
    static const bool at_4k = [] {
        const bool on = env_trimmed("VICIOUS_UI_PLANE_4K") == "1";
        if (on) out("ui layout      a UI plane at a 4K output too (VICIOUS_UI_PLANE_4K)");
        return on;
    }();
    static const int percent = [] {
        const auto v = env_trimmed("VICIOUS_HUD_SIZE");
        const int n = v ? std::atoi(v->c_str()) : 100;
        if (n < 75 || n > 125 || n == 100) return 100;
        out("ui layout      the HUD and the menus at " + std::to_string(n) + "% of their size (VICIOUS_HUD_SIZE)");
        return n;
    }();
    if (w == 3840 && h == 2160 && !at_4k && percent == 100) return {0, 0};
    if (!gs::own_shape(w, h) && percent == 100) return {3840, 2160};
    // The picture's own shape around that plane.
    // (Bigger hide on wall: same bison painted, it look small.)
    const double k = std::min(std::max({2160.0 / h, 3840.0 / w, 1.0}) * 100.0 / percent, 16384.0 / std::max(w, h));
    const auto side = [&](uint32_t v) { return uint32_t(std::lround(v * k / 2)) * 2; };
    return {side(w), side(h)};
}

// Puts the UI plane for a `w` x `h` output into a settings block.
void put_ui_plane(uint8_t* block, uint32_t w, uint32_t h) {
    const auto [ui_w, ui_h] = ui_plane_for(w, h);
    if (ui_w == 0) {
        write(block, 0x638, VICIOUS_GAME_SETTINGS_KIND_BOOL, 0.0);
        return;
    }
    write(block, 0x638, VICIOUS_GAME_SETTINGS_KIND_BOOL, 1.0);
    write(block, 0x63C, VICIOUS_GAME_SETTINGS_KIND_U32, double(ui_w));
    write(block, 0x640, VICIOUS_GAME_SETTINGS_KIND_U32, double(ui_h));
}

// Puts an option's value into a settings block; nothing for one of the
// layer's own options.
void put(uint8_t* block, const vicious_game_settings_target& t, double v) {
    if (t.tag == VICIOUS_GAME_SETTINGS_TARGET_FIELD) {
        write(block, t.field_at, t.field_kind, v);
    } else if (t.tag == VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE) {
        const auto [w, h] = gs::size_of(v);
        write(block, t.output_size_width_at, VICIOUS_GAME_SETTINGS_KIND_U32, double(w));
        write(block, t.output_size_height_at, VICIOUS_GAME_SETTINGS_KIND_U32, double(h));
        // An output other than 3840x2160 keeps the UI laid out on a plane of
        // its own (the title's legacy UI flag and size), scaled onto the
        // output (ui_plane_for).
        if (w != 3840 || h != 2160) put_ui_plane(block, w, h);
    }
}

// graphics = ultra: every one of the title's quality settings that has an
// ultra level, those that end at high, and its ray-traced switches, held at
// its highest.
std::optional<double> ultra(const Setting& def) {
    if (!gfx_ultra.load(std::memory_order_relaxed) || def.page != VICIOUS_GAME_SETTINGS_PAGE_UNTESTED) return std::nullopt;
    if (def.choices.len == 0) return std::nullopt;
    const size_t top = def.choices.len - 1;
    const std::string_view t = choice_text(def, top);
    if (t == "ultra" || t == "high" || (key_of(def).starts_with("rt_") && t == "on")) return choice_value(def, top);
    return std::nullopt;
}

// The UI plane (ui_plane_for) for the run's output, from its first apply:
// the title makes its back buffers once.
void ui_layout(uint8_t* block, bool first) {
    std::optional<std::pair<size_t, size_t>> at;
    for (const Setting& d : gs::all())
        if (d.target.tag == VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE) {
            at = std::pair{d.target.output_size_width_at, d.target.output_size_height_at};
            break;
        }
    if (!at) return;
    std::lock_guard g(run_output_lock);
    if (first) {
        run_output = {uint32_t(read(block, at->first, VICIOUS_GAME_SETTINGS_KIND_U32)),
                      uint32_t(read(block, at->second, VICIOUS_GAME_SETTINGS_KIND_U32))};
        out("ui layout      output " + std::to_string(run_output.first) + "x" + std::to_string(run_output.second) +
            "; the title's UI plane as it came: on " + plain(read(block, 0x638, VICIOUS_GAME_SETTINGS_KIND_BOOL)) + ", " +
            plain(read(block, 0x63C, VICIOUS_GAME_SETTINGS_KIND_U32)) + "x" +
            plain(read(block, 0x640, VICIOUS_GAME_SETTINGS_KIND_U32)));
        if (const auto f = on_output.load(std::memory_order_acquire)) f(run_output.first, run_output.second);
    }
    if (run_output.first == 0 || run_output.second == 0) return;
    if (first) {
        const auto [ui_w, ui_h] = ui_plane_for(run_output.first, run_output.second);
        out(ui_w == 0 ? std::string("ui layout      the UI plane off (drawn at the output's size)")
                      : "ui layout      the UI plane at " + std::to_string(ui_w) + "x" + std::to_string(ui_h) +
                            ", scaled onto the output");
    }
    put_ui_plane(block, run_output.first, run_output.second);
}

// `not_found` may be null when the caller only wants the text.
std::optional<std::string> read_file(const std::filesystem::path& path, bool* not_found) {
    if (not_found) *not_found = false;
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        if (not_found) *not_found = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
        return std::nullopt;
    }
    std::string text;
    char buf[65536];
    DWORD got = 0;
    while (ReadFile(h, buf, sizeof buf, &got, nullptr) && got > 0) text.append(buf, got);
    CloseHandle(h);
    return text;
}

bool valid_utf8(const std::string& s) {
    return s.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0) > 0;
}

}  // namespace

std::optional<std::string> read_settings_file(const std::filesystem::path& path, bool* not_found) {
    return read_file(path, not_found);
}

std::atomic<bool> queued{false};

std::unique_lock<std::mutex> lock_state() { return std::unique_lock(state_mutex); }
std::optional<State>& state() { return the_state; }

void out(const std::string& line) {
    std::fputs((line + "\n").c_str(), stdout);
    std::fflush(stdout);
}

std::string path_text(const std::filesystem::path& p) { return utf8(p.native()); }

std::optional<std::string> save(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::path fresh = path;
    fresh.replace_extension(".ini.new");
    // (A choice made in the running game is written between two frames: a tenth
    // of a second at most each.)
    constexpr uint32_t MOST_MS = 100;
    uint32_t waited = 0;
    HANDLE h = INVALID_HANDLE_VALUE;
    if (!core::patiently(MOST_MS, waited, [&] {
            h = CreateFileW(fresh.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            return h != INVALID_HANDLE_VALUE;
        }))
        return os_error_text(GetLastError());
    DWORD wrote = 0;
    const BOOL ok = WriteFile(h, text.data(), DWORD(text.size()), &wrote, nullptr);
    const DWORD e = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) return os_error_text(e);
    if (!core::patiently(MOST_MS, waited, [&] { return MoveFileExW(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0; }))
        return os_error_text(GetLastError());
    return std::nullopt;
}

std::optional<double> Opt::written() const {
    if (env) return env->second;
    if (running) return choice_value(*def, *running);
    return std::nullopt;
}

// The settings that change the title's render size.
bool changes_render_size(const Setting& s) {
    return s.target.tag == VICIOUS_GAME_SETTINGS_TARGET_UPSCALER ||
           s.target.tag == VICIOUS_GAME_SETTINGS_TARGET_UPSCALER_SCALE || key_of(s) == "scaling_mode";
}

// In game, a render size change goes through the title's frame reset: the
// title makes every target again while the old ones still hold their card
// memory (the alias pool's heaps twice over, about 1 GB more), and past the
// card's room the game pages and falls to a few frames a second. So such a
// change takes effect at the next launch.
bool render_size_waits(const Setting& s) {
    return changes_render_size(s) && when_of(s).kind == WhenKind::Reset;
}

// Sharpening was on when the run started: its picture is part of the run.
std::atomic<bool> sharpened_at_start{false};

// A change made while the game runs goes through the title's frame reset or
// the layer's live paths; both have reset the title's frame and doubled its
// alias pool. So the menu's changes wait for the next start, but for these,
// which take no card memory: the layer's own effects on a picture that is
// there with them or without, the camera's angle, the pad and the driver's
// latency mode. Not the title's settings: its manager may make its targets
// again for any of them. Not the crowds and the traffic: more of them are
// more structures for the rays.
bool Opt::holds_no_memory() const {
    switch (def->target.tag) {
    case VICIOUS_GAME_SETTINGS_TARGET_SCREEN_VIGNETTE:
    case VICIOUS_GAME_SETTINGS_TARGET_FILM_GRAIN:
    case VICIOUS_GAME_SETTINGS_TARGET_LENS_FLARE:
    case VICIOUS_GAME_SETTINGS_TARGET_CHROMATIC_ABERRATION:
    case VICIOUS_GAME_SETTINGS_TARGET_COLOUR_LOOK:
    case VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW:
    case VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW_DRIVING:
    case VICIOUS_GAME_SETTINGS_TARGET_CAMERA_SHAKE:
    case VICIOUS_GAME_SETTINGS_TARGET_PAD_TRIGGERS:
    case VICIOUS_GAME_SETTINGS_TARGET_REFLEX: return true;
    case VICIOUS_GAME_SETTINGS_TARGET_SHARPENING: return sharpened_at_start.load(std::memory_order_relaxed);
    default: return false;
    }
}

// What the title makes at its start alone: the texture tinted, long and
// particle shadows need, and the scene with as many lists of instances as
// ray-traced local shadows have then. Changed in play, it reads past them.
static bool made_at_start(std::string_view k) {
    return k == "rt_local_shadows" || k == "shadow_alpha_tinted_shadows" || k == "shadow_long_shadows" ||
           k == "shadow_particle_shadows";
}

When Opt::when(bool live) const {
    const When w = when_of(*def);
    if (takes_now(w) && !live && gs::in_block(def->target))
        return {WhenKind::Start, "no hook of the condition of the settings manager's update"};
    if (render_size_waits(*def)) return {WhenKind::Start, "a render size change waits for the next launch"};
    if (made_at_start(key_of(*def))) return {WhenKind::Start, "what it needs is made at the start alone"};
    if (takes_now(w) && key_of(*def) == ASYNC_KEY && recorders_now.load(std::memory_order_relaxed) > 5)
        return {WhenKind::Start,
                "more recording threads than the title's five run: asynchronous compute changes at the next start"};
    if (takes_now(w) && !holds_no_memory())
        return {WhenKind::Start, "it can take card memory: a change made in the game waits for the next start"};
    return w;
}

std::string Opt::text(Pick pick) const {
    if (pick) return std::string(choice_text(*def, *pick));
    if (const auto ours = gs::layer_default(def->target)) return "default (" + std::string(*ours) + ")";
    if (title) return "title (" + number(*title) + ")";
    return "title";
}

std::string Opt::number(double v) const {
    for (size_t i = 0; i < def->choices.len; ++i)
        if (std::abs(choice_value(*def, i) - v) < 1e-4) return std::string(choice_text(*def, i));
    if (def->target.tag == VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE) {
        const auto [w, h] = gs::size_of(v);
        return std::to_string(w) + "x" + std::to_string(h);
    }
    std::string t = fixed(v, 3);
    while (!t.empty() && t.back() == '0') t.pop_back();
    while (!t.empty() && t.back() == '.') t.pop_back();
    return t;
}

std::optional<Pick> parse(const Setting& s, std::string_view value) {
    if (equal_ignoring_ascii_case(value, "default")) return Pick{};
    if (const auto c = by_text(s, value)) return Pick{c->first};
    // "ultra" for a setting whose levels end at high.
    if (equal_ignoring_ascii_case(value, "ultra") && s.choices.len > 0 && choice_text(s, s.choices.len - 1) == "high") return Pick{s.choices.len - 1};
    const auto n = parse_f64(value);
    if (!n) return std::nullopt;
    for (size_t i = 0; i < s.choices.len; ++i)
        if (std::abs(choice_value(s, i) - *n) < 1e-4) return Pick{i};
    return std::nullopt;
}

std::optional<std::string_view> layer_default(std::string_view key) {
    if (key == "max_tex_upgrades_per_frame") return "20";
    return std::nullopt;
}

std::optional<double> floor(std::string_view key, std::optional<double> written, uint8_t mode) {
    if (!written)
        if (const auto ours = layer_default(key)) return parse_f64(*ours);
    // Ray tracing: reduced turns the title's ray-traced shadows off, off
    // turns every one of its ray-traced switches off.
    if (mode == 0 && key.starts_with("rt_")) return 0.0;
    if (mode == 1 && key.starts_with("rt_") && key.ends_with("_shadows")) return 0.0;
    return written;
}

// `v` as a whole count, as a cast to an unsigned 32-bit number saturates
// (below 0 and NaN: 0).
uint32_t whole(double v) {
    if (!(v > 0.0)) return 0;
    if (v >= 4294967295.0) return UINT32_MAX;
    return uint32_t(v);
}

// One of the layer's options the graphics side holds, `value` none for its
// default.
void ours_gpu(int32_t target, std::optional<double> value) {
    switch (target) {
    case VICIOUS_GAME_SETTINGS_TARGET_FULLSCREEN: vicious_gpu_hostdev_ask_fullscreen(int32_t(value.value_or(0.0))); break;
    case VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCK: vicious_gpu_mfg_unlock_set(value == 1.0 ? 1 : 0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCKER:
        vicious_gpu_mfg_unlocker_start(value == 1.0 ? 1 : 0);
        break;
    // The memory saver: 1 off, 2 on, anything else its own choice.
    case VICIOUS_GAME_SETTINGS_TARGET_MEMORY_SAVER:
        vicious_gpu_memory_saver_set(value == 1.0 ? 0 : value == 2.0 ? 1 : -1);
        break;
    // Reflex: 0 off, 2 boost, anything else on.
    case VICIOUS_GAME_SETTINGS_TARGET_REFLEX: vicious_gpu_reflex_set(uint8_t(value == 0.0 ? 0 : value == 2.0 ? 2 : 1)); break;
    case VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATION: vicious_gpu_dlssfg_ask(whole(value.value_or(0.0))); break;
    case VICIOUS_GAME_SETTINGS_TARGET_UPSCALER: vicious_gpu_dlss_ask_upscaler(whole(value.value_or(0.0))); break;
    // No mode picked: DLSS Quality, two thirds of each side.
    case VICIOUS_GAME_SETTINGS_TARGET_UPSCALER_SCALE: vicious_gpu_dlss_ask_scale(value.value_or(2.0 / 3.0)); break;
    case VICIOUS_GAME_SETTINGS_TARGET_SHARPENING: vicious_gpu_sharpen_ask(value.value_or(0.0)); break;
    // The sharpener: 1 AMD FidelityFX CAS, anything else NVIDIA Image Scaling.
    case VICIOUS_GAME_SETTINGS_TARGET_SHARPENER: vicious_gpu_sharpen_mode_set(value == 1.0 ? 1 : 0); break;
    // Anisotropic filtering: the taps, 0 (auto) the title's own.
    case VICIOUS_GAME_SETTINGS_TARGET_ANISOTROPY: vicious_gpu_anisotropy_set(whole(value.value_or(0.0))); break;
    case VICIOUS_GAME_SETTINGS_TARGET_TEXTURE_DETAIL: vicious_gpu_cardmem_ask_texture_drop(whole(value.value_or(0.0))); break;
    // The frame generator: DLSS's, the one there is, needs no asking.
    default: break;
    }
}

void ours(int32_t target, std::optional<double> value) {
    switch (target) {
    case VICIOUS_GAME_SETTINGS_TARGET_RAY_TRACING:
        rt_mode.store(value ? uint8_t(std::clamp(*value, 0.0, 255.0)) : 2, std::memory_order_relaxed);
        break;
    case VICIOUS_GAME_SETTINGS_TARGET_GRAPHICS: gfx_ultra.store(value == 1.0, std::memory_order_relaxed); break;
    // Button icons: 0 the game's own (Xbox), 1 key caps, 2 PlayStation symbols.
    case VICIOUS_GAME_SETTINGS_TARGET_KEY_ICONS:
        vicious_game_prompts_set_icons(value != 0.0 ? 1 : 0);
        vicious_game_prompts_set_style(value == 2.0 ? 1 : 0);
        break;
    // The screen effects: off (0) leaves one out, none or on keeps it.
    case VICIOUS_GAME_SETTINGS_TARGET_SCREEN_VIGNETTE: guards::screen_effect_set(guards::ScreenEffect::Vignette, value == 0.0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_FILM_GRAIN: guards::screen_effect_set(guards::ScreenEffect::FilmGrain, value == 0.0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_LENS_FLARE: guards::screen_effect_set(guards::ScreenEffect::LensFlare, value == 0.0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_CHROMATIC_ABERRATION: guards::screen_effect_set(guards::ScreenEffect::ChromaticAberration, value == 0.0); break;
    // The colour look over the picture: 0 none, 1-5 the looks (planes.cpp).
    case VICIOUS_GAME_SETTINGS_TARGET_COLOUR_LOOK: vicious_gpu_planes_look(int32_t(value.value_or(0.0))); break;
    // Crowd and traffic density: a share of the title's own (none: all of it).
    case VICIOUS_GAME_SETTINGS_TARGET_CROWD_DENSITY: guards::density_set(guards::Density::People, value ? *value : 1.0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DENSITY: guards::density_set(guards::Density::Vehicles, value ? *value : 1.0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DISTANCE: guards::traffic_distance_set(value.value_or(1.0)); break;
    // The field of view: a factor on the game camera's own (none: its own).
    case VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW: guards::field_of_view_set(value ? *value : 1.0); break;
    // ... while driving (none, 0: the row above's).
    case VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW_DRIVING: guards::field_of_view_driving_set(value.value_or(0.0)); break;
    case VICIOUS_GAME_SETTINGS_TARGET_CAMERA_SHAKE: guards::camera_shake_set(value.value_or(1.0)); break;
    // HDR10: asked for at the start, when the title asks for its display mode.
    case VICIOUS_GAME_SETTINGS_TARGET_HDR: vicious_gpu_hdr_want(value == 1.0 ? 1 : 0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_HDR_WINDOWS: vicious_gpu_hdr_windows(value == 1.0 ? 1 : 0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_HDR_PEAK: vicious_gpu_hdr_levels(0, value ? *value : 0.0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_HDR_BLACK: vicious_gpu_hdr_levels(1, value ? *value : 0.0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_HDR_MENU: vicious_gpu_hdr_levels(2, value ? *value : 0.0); break;
    // A DualSense's triggers: off (0) leaves them free, none or on runs them.
    case VICIOUS_GAME_SETTINGS_TARGET_PAD_TRIGGERS: input::triggers_set(value != 0.0); break;
    case VICIOUS_GAME_SETTINGS_TARGET_FIELD:
    case VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE: break;
    default: ours_gpu(target, value); break;
    }
}

// Reads the settings file at `path`, writing it with its defaults first if
// there is none, and says in the log what it changes. Called before the
// title runs.
void load(std::filesystem::path path) {
    const std::string shown = path_text(path);
    bool not_found = false;
    std::string text;
    if (auto t = read_file(path, &not_found)) {
        if (valid_utf8(*t)) {
            text = std::move(*t);
        } else {
            log(Level::Warn, kTarget,
                "settings: " + shown + " not read (stream did not contain valid UTF-8), the defaults are used");
        }
    } else if (not_found) {
        text = default_text();
        if (const auto e = save(path, text))
            log(Level::Warn, kTarget, "settings: " + shown + " not written (" + *e + "), the defaults are used");
        else
            out("settings       " + shown + " written with its defaults");
    } else {
        log(Level::Warn, kTarget,
            "settings: " + shown + " not read (" + os_error_text(GetLastError()) + "), the defaults are used");
    }
    File file = File::parse(text);
    // Potato Mode (VICIOUS_LIGHT=1): what the Lowest preset sets, for this run
    // alone; the file keeps what the player picked.
    const bool light = env_trimmed("VICIOUS_LIGHT").value_or("") == "1";
    std::vector<Opt> opts;
    for (const Setting& def : gs::all()) {
        Opt o;
        o.def = &def;
        o.env = env(def);
        if (light && !o.env && preset_held(def)) {
            const std::string_view value = preset_value(0, def);
            if (const auto c = by_text(def, value)) o.env = std::pair{std::string(value), c->second};
        }
        opts.push_back(std::move(o));
    }
    // Settings there are no longer: their lines ask for nothing and go when the
    // file is next written.
    for (const std::string_view gone : {"frame_cap_counts", "menu_font"}) file.drop(gone);
    for (const size_t line : file.strays())
        log(Level::Warn, kTarget, "settings: " + shown + " line " + std::to_string(line) + ": not a `key = value` line, ignored");
    for (const auto& e : file.entries()) {
        Opt* o = nullptr;
        for (Opt& c : opts)
            if (key_of(*c.def) == e.key) {
                o = &c;
                break;
            }
        if (!o) {
            log(Level::Warn, kTarget,
                "settings: " + shown + " line " + std::to_string(e.line) + ": unknown key `" + e.key + "`, ignored");
            continue;
        }
        if (gs::at_launch(*o->def)) {
            // Not read from the file; `default` there asks for nothing.
            if (!equal_ignoring_ascii_case(e.value, "default"))
                log(Level::Warn, kTarget,
                    "settings: " + shown + " line " + std::to_string(e.line) + ": " + e.key + " is given at the launch (" +
                        std::string(env_of(*o->def).value_or("")) + "), not in this file; ignored");
            continue;
        }
        if (key_of(*o->def) == "scaling_mode") {
            // The render size is the launcher's pick before the launch: the
            // title's own render scale stays its own.
            if (!equal_ignoring_ascii_case(e.value, "default"))
                log(Level::Info, kTarget,
                    "settings: " + shown + " line " + std::to_string(e.line) + ": scaling_mode " + e.value +
                        " left out: the render size is the launcher's pick");
            continue;
        }
        if (const auto pick = parse(*o->def, e.value))
            o->wanted = *pick;
        else
            log(Level::Warn, kTarget,
                "settings: " + shown + " line " + std::to_string(e.line) + ": `" + e.value + "` is not a value of " +
                    e.key + " (" + values(*o->def) + "), ignored");
    }
    for (Opt& o : opts) {
        o.running = o.wanted;
        if (o.def->target.tag == VICIOUS_GAME_SETTINGS_TARGET_SHARPENING)
            sharpened_at_start.store(o.written().value_or(0.0) > 0.0, std::memory_order_relaxed);
        ours(o.def->target.tag, o.written());
    }
    std::string set, fixed_by;
    size_t set_n = 0, options_n = 0;
    for (const Opt& o : opts) {
        if (!gs::at_launch(*o.def)) ++options_n;
        if (o.wanted) {
            set += (set.empty() ? "" : ", ") + std::string(key_of(*o.def)) + "=" + o.text(o.wanted);
            ++set_n;
        }
        if (o.env)
            fixed_by += (fixed_by.empty() ? "" : ", ") + std::string(key_of(*o.def)) + "=" + o.env->first + " (" +
                        std::string(env_of(*o.def).value_or("")) + ")";
    }
    out("settings       " + shown + ": " +
        (set_n == 0 ? std::string("every option at default (the title's own values)")
                    : std::to_string(set_n) + " of " + std::to_string(options_n) + " options set: " + set) +
        (fixed_by.empty() ? std::string() : "; fixed by the environment: " + fixed_by));
    for (const Opt& o : opts) {
        if (o.def->target.tag != VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE) continue;
        const std::string given = o.env ? o.number(o.env->second) + " from " + std::string(env_of(*o.def).value_or(""))
                                        : "the title's own, its saved setting";
        out("resolution     the title's output size this run: " + given);
    }
    auto g = lock_state();
    the_state = State{std::move(path), std::move(file), std::move(opts), Menu{}, std::nullopt, false, false};
}

std::optional<std::pair<uint32_t, uint32_t>> output_size_of(const State& s) {
    for (const Opt& o : s.opts)
        if (o.def->target.tag == VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE) {
            if (!o.env) return std::nullopt;
            return gs::size_of(o.env->second);
        }
    return std::nullopt;
}

std::optional<std::pair<uint32_t, uint32_t>> output_size() {
    auto g = lock_state();
    if (!the_state) return std::nullopt;
    return output_size_of(*the_state);
}

void hooked(const Manager& m, bool live) {
    {
        auto g = lock_state();
        if (the_state) {
            the_state->manager = m;
            the_state->live = live;
        }
    }
    if (diagnostics() && live) {
        bool was = false;
        if (count::has_table.compare_exchange_strong(was, true)) count::table = m;
        vicious_gpu_hostdev_on_report(count::report);
    }
}

// The title's own value of each of its settings, as this console starts it,
// kept in console-settings.ini beside the settings file: the launcher marks
// each console's own value in its lists from it. Written when it changed.
void keep_console_values(const State& s, const std::vector<std::pair<std::string, std::string>>& values) {
    if (s.path.empty() || values.empty()) return;
    const std::filesystem::path path = s.path.parent_path() / "console-settings.ini";
    const std::string console = vicious_gpu_console_current() ? "Xbox Series S" : "Xbox Series X";
    std::string old;
    if (const auto t = read_file(path, nullptr)) old = *t;
    // The other console's section stays as it is.
    std::string other, section;
    bool mine = false;
    size_t at = 0;
    while (at < old.size()) {
        size_t end = old.find('\n', at);
        if (end == std::string::npos) end = old.size();
        std::string line = old.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() > 2 && line.front() == '[' && line.back() == ']') {
            mine = line.substr(1, line.size() - 2) == console;
            if (!mine) other += "\n" + line + "\n";
            continue;
        }
        if (!mine && !line.empty() && line[0] != ';' && line.rfind("last", 0) != 0) other += line + "\n";
    }
    section = "[" + console + "]\n";
    for (const auto& [k, v] : values) section += k + " = " + v + "\n";
    const std::string text = "; The game's own value of each setting on each console, as the game starts it.\n"
                             "; Written by the game; the launcher marks these values in its lists.\n"
                             "last = " + console + "\n\n" + section + other;
    if (text == old) return;
    if (const auto e = save(path, text)) out("settings       " + path_text(path) + " not written (" + *e + ")");
}

// The title's own block as it came, before a value of this build's is put in:
// the levels of hair, fog scatter and ground shadow, and with VICIOUS_SETTINGS_BLOCK=1 all of
// it, 16 numbers a line.
void block_said(const uint8_t* block) {
    const auto word = [&](size_t at) {
        uint32_t v;
        std::memcpy(&v, block + at, sizeof v);
        return v;
    };
    out(std::format("settings       as the game sets them: hair {}, fog scatter {}, ground shadow {}", word(0x4B0), word(0x598), word(0x5C0)));
    const auto all = env_trimmed("VICIOUS_SETTINGS_BLOCK");
    if (!all || *all != "1") return;
    for (size_t at = 0; at + 4 <= gs::kBlockSize; at += 64) {
        std::string line = std::format("settings block {:03x}:", at);
        for (size_t i = at; i < at + 64 && i + 4 <= gs::kBlockSize; i += 4) line += std::format(" {:x}", word(i));
        out(line);
    }
}

void applying(uint8_t* block) {
    // The vibration strength of the title's own menu, 0 to 10.
    uint32_t vibration;
    std::memcpy(&vibration, block + 0x230, sizeof vibration);
    input::title_vibration_is(vibration);
    auto g = lock_state();
    if (!the_state) return;
    State& s = *the_state;
    const bool first = !s.applied;
    s.applied = true;
    if (first) block_said(block);
    std::string ours_in;
    std::vector<std::pair<std::string, std::string>> console_values;
    std::optional<double> gi_given;
    for (Opt& o : s.opts) {
        const auto was = get(block, o.def->target);
        if (!was) continue;
        if (key_of(*o.def) == GI_KEY) gi_given = *was;
        if (first && o.def->target.tag == VICIOUS_GAME_SETTINGS_TARGET_FIELD) {
            std::string text = o.number(*was);
            for (size_t i = 0; i < o.def->choices.len; ++i)
                if (std::abs(choice_value(*o.def, i) - *was) < 1e-4) text = std::string(choice_text(*o.def, i));
            console_values.emplace_back(std::string(key_of(*o.def)), std::move(text));
        }
        const auto u = ultra(*o.def);
        const auto v = floor(key_of(*o.def), u ? u : o.written(), rt_mode.load(std::memory_order_relaxed));
        if (!v) {
            o.title = *was;
            continue;
        }
        if (first) o.title = *was;
        put(block, o.def->target, *v);
        if (key_of(*o.def) == GI_KEY) gi_given = *v;
        if (key_of(*o.def) == OBJECT_KEY) object_distance.store(float(*v), std::memory_order_relaxed);
        if (first)
            ours_in += (ours_in.empty() ? "" : ", ") + std::string(key_of(*o.def)) + " " + o.number(*v) + " (the title's " +
                       o.number(*was) + ")";
        if (env_of(*o.def) == "VICIOUS_FRAME_RATE" && o.env && *was != *v)
            out("frame rate     the title's settings held a cap of " + plain(*was) + " frames a second: made " + plain(*v) +
                " (VICIOUS_FRAME_RATE)");
    }
    ui_layout(block, first);
    if (gi_given) gi_level.store(int32_t(*gi_given), std::memory_order_relaxed);
    if (gi_given)
        if (const auto f = on_gi.load(std::memory_order_acquire)) f(*gi_given);
    if (first) keep_console_values(s, console_values);
    if (first)
        out("settings       the title's first settings apply: " +
            (ours_in.empty() ? std::string("nothing of ours in it") : "ours put in: " + ours_in));
}

void asking(uintptr_t manager) {
    if (diagnostics()) count::asked.fetch_add(1, std::memory_order_relaxed);
    if (!queued.load(std::memory_order_acquire)) return;
    // Not while the title still makes what its render phases use: a setting
    // given in the first moments waits.
    if (vicious_gpu_perf_frames() < 300) return;
    if (diagnostics()) count::waiting.fetch_add(1, std::memory_order_relaxed);
    auto g = lock_state();
    if (!the_state || !the_state->manager) return;
    State& s = *the_state;
    const Manager m = *s.manager;
    const bool busy = *reinterpret_cast<const uint8_t*>(manager + m.pending_flag_at) != 0 ||
                      *reinterpret_cast<const uint8_t*>(manager + m.restart_flag_at) != 0;
    if (busy) {
        if (diagnostics()) count::held.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    // Aligned as the title's own blocks; a copy the title only reads.
    struct alignas(16) Chunk {
        uint8_t b[16];
    };
    std::vector<Chunk> copy((gs::kBlockSize + 15) / 16);
    uint8_t* block = copy.data()->b;
    std::memcpy(block, reinterpret_cast<const void*>(manager + m.current_at), gs::kBlockSize);
    std::string given;
    std::optional<double> gi_given;
    for (Opt& o : s.opts) {
        if (!o.queued) continue;
        const Pick pick = *o.queued;
        o.queued.reset();
        o.running = pick;
        if (!gs::in_block(o.def->target)) continue;
        // As the apply puts it: the ultra lock's value, as the ray tracing
        // mode leaves it; else the title's own.
        const auto u = ultra(*o.def);
        std::optional<double> v = o.title ? floor(key_of(*o.def), u ? u : o.written(), rt_mode.load(std::memory_order_relaxed))
                                          : (u ? u : o.written());
        if (!v) v = o.title;
        if (o.trial) v = o.trial;
        if (!v) continue;
        put(block, o.def->target, *v);
        if (key_of(*o.def) == GI_KEY) gi_given = *v;
        if (key_of(*o.def) == OBJECT_KEY) object_distance.store(float(*v), std::memory_order_relaxed);
        given += (given.empty() ? "" : ", ") + std::string(key_of(*o.def)) + "=" + o.number(*v);
    }
    queued.store(false, std::memory_order_release);
    g.unlock();
    if (given.empty()) return;
    // Before the title's frame reset makes its targets for the new level.
    if (gi_given) gi_level.store(int32_t(*gi_given), std::memory_order_relaxed);
    if (gi_given)
        if (const auto f = on_gi.load(std::memory_order_acquire)) f(*gi_given);
    // The manager's vtable and its set slot; the set reads the copy and does
    // not keep it.
    using Set = uint8_t (*)(uintptr_t, uintptr_t);
    const uintptr_t vtable = *reinterpret_cast<const uintptr_t*>(manager);
    const Set set = *reinterpret_cast<const Set*>(vtable + m.set_slot);
    const uint8_t changed = set(manager, uintptr_t(block));
    if (diagnostics()) {
        count::given.fetch_add(1, std::memory_order_relaxed);
        count::unchanged.fetch_add((changed & 1) ? 0 : 1, std::memory_order_relaxed);
    }
    out("settings       given at once to the title's settings manager (thread " + std::to_string(GetCurrentThreadId()) +
        "): " + given + ((changed & 1) ? "" : "; it took no change"));
}

}  // namespace vicious::hle::options

// ---- the C exports and the input's ----

using namespace vicious::hle::options;

extern "C" void vicious_hle_options_load(const uint16_t* path, size_t len) {
    load(std::filesystem::path(std::wstring(reinterpret_cast<const wchar_t*>(path), len)));
}

// Whether the title's asynchronous compute runs from the start: the value
// this run puts in (the file's, or a variable's), or the title's own, on,
// where the file leaves it to the title.
extern "C" int32_t vicious_hle_options_async_at_start(void) {
    const auto held = lock_state();
    const auto& st = state();
    if (!st) return 1;
    for (const Opt& o : st->opts) {
        if (!o.def || key_of(*o.def) != ASYNC_KEY) continue;
        const auto v = o.written();
        return !v || *v != 0.0 ? 1 : 0;
    }
    return 1;
}

extern "C" void vicious_hle_options_recorders(size_t n) { recorders_now.store(n, std::memory_order_relaxed); }

extern "C" int32_t vicious_hle_options_output_size(uint32_t* width, uint32_t* height) {
    const auto s = output_size();
    if (!s) return 0;
    *width = s->first;
    *height = s->second;
    return 1;
}

extern "C" void vicious_hle_options_ui_plane(uint32_t width, uint32_t height, uint32_t out[2]) {
    const auto [w, h] = ui_plane_for(width, height);
    out[0] = w;
    out[1] = h;
}

extern "C" int32_t vicious_hle_options_gi_level(void) { return gi_level.load(std::memory_order_relaxed); }

extern "C" float vicious_hle_options_object_distance(void) { return object_distance.load(std::memory_order_relaxed); }

extern "C" void vicious_hle_options_on_gi(void (*f)(double level)) {
    void (*none)(double) = nullptr;
    on_gi.compare_exchange_strong(none, f, std::memory_order_acq_rel);
}

extern "C" void vicious_hle_options_on_output(void (*f)(uint32_t width, uint32_t height)) {
    void (*none)(uint32_t, uint32_t) = nullptr;
    on_output.compare_exchange_strong(none, f, std::memory_order_acq_rel);
}

extern "C" void vicious_hle_options_hooked(size_t current_at, size_t pending_flag_at, size_t restart_flag_at,
                                           size_t set_slot, int32_t live) {
    hooked(Manager{current_at, pending_flag_at, restart_flag_at, set_slot}, live != 0);
}

extern "C" void vicious_hle_options_applying(uint8_t* block) { applying(block); }

extern "C" void vicious_hle_options_updating(uintptr_t manager) {
    if (diagnostics()) count::entered(manager);
}

extern "C" void vicious_hle_options_asking(uintptr_t manager) { asking(manager); }

extern "C" int32_t vicious_hle_options_input(uint32_t held, int32_t anything) { return input(held, anything != 0) ? 1 : 0; }

extern "C" int32_t vicious_hle_options_mouse(void* hwnd, uint32_t message, size_t wparam, intptr_t lparam,
                                             intptr_t* result) {
    return mouse(hwnd, message, wparam, lparam, result) ? 1 : 0;
}
