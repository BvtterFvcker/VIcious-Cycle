// The settings as the launcher lists them (`vicious settings <EXE>`): one
// line for the settings file, then one line per setting, tab-separated, in
// the order of the launcher's tabs. The launcher builds its rows from these
// lines and writes each pick into the settings file; the game reads the file
// at its start, so every setting is in place before the title's first frame.
//
//   file  <path>
//   row   <tab> <heading> <key> <section> <label> <about> <impact> <memory>
//         <checked> <value now> <default value> <values> <presets>
//
// <values> is `text=shown` pairs joined by `|`: the text written to the file
// and the words shown for it; `default` is the title's own value. <presets>
// is `low=text|medium=text|high=text|ultra=text`, the value each quality
// preset gives the setting, for the settings a preset sets and locks; empty
// for the others. Settings
// the launcher picks itself (resolution, DLSS and its mode, ray tracing,
// Reflex, the quality, the title's frame rate and the others it passes at
// the launch) are left out, and so is the brightness (the title's own).
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <system_error>
#include <vector>

#include "hle/input/input.h"
#include "hle/options/menu_words.h"
#include "hle/options/options.h"

namespace vicious::hle::options {

std::optional<size_t> own_default(const Setting& d) {
    static constexpr std::pair<int32_t, std::string_view> LAYER[] = {
        {VICIOUS_GAME_SETTINGS_TARGET_UPSCALER, "off"},         {VICIOUS_GAME_SETTINGS_TARGET_UPSCALER_SCALE, "quality"},
        {VICIOUS_GAME_SETTINGS_TARGET_SHARPENING, "off"},       {VICIOUS_GAME_SETTINGS_TARGET_REFLEX, "on"},
        {VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATION, "off"}, {VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATOR, "dlss"},
        {VICIOUS_GAME_SETTINGS_TARGET_RAY_TRACING, "full"},     {VICIOUS_GAME_SETTINGS_TARGET_GRAPHICS, "default"},
        {VICIOUS_GAME_SETTINGS_TARGET_FULLSCREEN, "off"},       {VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCK, "off"},
        {VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCKER, "off"},     {VICIOUS_GAME_SETTINGS_TARGET_MEMORY_SAVER, "auto"},
        {VICIOUS_GAME_SETTINGS_TARGET_KEY_ICONS, "on"},         {VICIOUS_GAME_SETTINGS_TARGET_TEXTURE_DETAIL, "full"},
        {VICIOUS_GAME_SETTINGS_TARGET_ANISOTROPY, "auto"},      {VICIOUS_GAME_SETTINGS_TARGET_SHARPENER, "nis"},
        {VICIOUS_GAME_SETTINGS_TARGET_SCREEN_VIGNETTE, "on"},
        {VICIOUS_GAME_SETTINGS_TARGET_FILM_GRAIN, "on"},        {VICIOUS_GAME_SETTINGS_TARGET_LENS_FLARE, "on"},
        {VICIOUS_GAME_SETTINGS_TARGET_CROWD_DENSITY, "1"},      {VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DENSITY, "1"},
        {VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW, "1"},      {VICIOUS_GAME_SETTINGS_TARGET_HDR, "off"},
        {VICIOUS_GAME_SETTINGS_TARGET_HDR_PEAK, "auto"},        {VICIOUS_GAME_SETTINGS_TARGET_HDR_BLACK, "auto"},
        {VICIOUS_GAME_SETTINGS_TARGET_HDR_MENU, "auto"},        {VICIOUS_GAME_SETTINGS_TARGET_HDR_WINDOWS, "off"},
        {VICIOUS_GAME_SETTINGS_TARGET_PAD_TRIGGERS, "on"},
        {VICIOUS_GAME_SETTINGS_TARGET_CHROMATIC_ABERRATION, "on"},
        {VICIOUS_GAME_SETTINGS_TARGET_COLOUR_LOOK, "off"},
        {VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW_DRIVING, "same"},
        {VICIOUS_GAME_SETTINGS_TARGET_CAMERA_SHAKE, "1"},
        {VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DISTANCE, "1"},
    };
    if (const auto ours = layer_default(key_of(d)))
        for (size_t i = 0; i < d.choices.len; ++i)
            if (choice_text(d, i) == *ours) return i;
    for (const auto& [tag, text] : LAYER) {
        if (d.target.tag != tag) continue;
        for (size_t i = 0; i < d.choices.len; ++i)
            if (choice_text(d, i) == text) return i;
        return std::nullopt;
    }
    return std::nullopt;
}

namespace {

namespace w = words;

// Each console's own value of the title's settings, as the game last started
// on it (console-settings.ini beside the settings file, written by the game),
// and the console it last ran as.
struct ConsoleValues {
    std::map<std::string, std::string, std::less<>> s, x;
    bool last_x = false;
};
ConsoleValues g_console;

ConsoleValues read_console_values(const std::filesystem::path& path) {
    ConsoleValues c;
    std::ifstream in(path);
    std::string line;
    std::map<std::string, std::string, std::less<>>* into = nullptr;
    auto trim = [](std::string v) {
        while (!v.empty() && (v.back() == ' ' || v.back() == '\r' || v.back() == '\t')) v.pop_back();
        size_t a = 0;
        while (a < v.size() && (v[a] == ' ' || v[a] == '\t')) ++a;
        return v.substr(a);
    };
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == ';') continue;
        if (line.front() == '[' && line.back() == ']') {
            const std::string name = line.substr(1, line.size() - 2);
            into = name == "Xbox Series S" ? &c.s : name == "Xbox Series X" ? &c.x : nullptr;
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (!into) {
            if (k == "last") c.last_x = v == "Xbox Series X";
            continue;
        }
        (*into)[k] = v;
    }
    // A console the game has not started on here yet: its known values.
    // (Old list with holes: fill holes, keep what stands.)
    for (const bool x : {false, true}) {
        auto& known = x ? c.x : c.s;
        for (const auto& [k, v] : known_console_values(x)) known.emplace(std::string(k), std::string(v));
    }
    return c;
}

std::string word_of(const Setting& d, size_t i) {
    const std::string_view text = choice_text(d, i);
    if (const w::Entry* e = w::find(key_of(d)))
        for (const w::Word& x : e->words)
            if (x.value == text) return std::string(x.shown);
    return std::string(w::common_word(text));
}

// A field of a line: no tab, no line break, and no `|` or `=` in a value's
// words.
std::string field(std::string_view text, bool in_values = false) {
    std::string out(text);
    for (char& c : out)
        if (c == '\t' || c == '\r' || c == '\n' || (in_values && (c == '|' || c == '='))) c = ' ';
    return out;
}

const char* impact_text(w::Impact i) {
    switch (i) {
    case w::Low: return "low";
    case w::Medium: return "medium";
    case w::High: return "high";
    default: return "";
    }
}

// Settings the title keeps but no code of its own reads: nothing to pick.
bool no_reader(std::string_view k) {
    return k == "desired_fps" || k == "graphics_quality_preset" || k == "texture_quality" || k == "sharpen_intensity";
}

// The launcher picks these itself, before the launch, and the ones with no
// reader are not listed.
bool launcher_pick(const Setting& d) {
    if (gs::at_launch(d) || render_size_waits(d)) return true;
    const std::string_view k = key_of(d);
    return k == "scaling_mode" || k == "ray_tracing" || k == "reflex" || k == "upscaler" || k == "upscaler_mode" ||
           k == "frame_rate" || k == "graphics" || k == "gamma" || no_reader(k);
}

// The launcher's tab for a page of the words.
std::string_view tab_of(w::Page p) {
    switch (p) {
    case w::Display: return "display";
    case w::Dlss: return "dlss";
    case w::Graphics: return "graphics";
    case w::RayTracing: return "raytracing";
    case w::Effects: return "effects";
    case w::Performance: return "performance";
    default: return "advanced";
    }
}

std::string row(std::string_view tab, std::string_view heading, const Setting& d, const File::Entry* in_file,
                 const w::Entry* e) {
    const std::optional<size_t> dflt = own_default(d);
    // A title's setting: the console's own value is the "default" pick (the
    // title keeps its own), listed once at its level.
    std::optional<size_t> own;
    std::string_view on_s, on_x;
    if (!dflt && d.target.tag == VICIOUS_GAME_SETTINGS_TARGET_FIELD) {
        const std::string_view k = key_of(d);
        if (const auto it = g_console.s.find(k); it != g_console.s.end()) on_s = it->second;
        if (const auto it = g_console.x.find(k); it != g_console.x.end()) on_x = it->second;
        // (Never the other brother's.)
        const std::string_view first = g_console.last_x ? on_x : on_s;
        for (size_t i = 0; i < d.choices.len; ++i)
            if (choice_text(d, i) == first) own = i;
    }
    std::string values;
    if (!dflt && !own) values = "default=Default";
    for (size_t i = 0; i < d.choices.len; ++i) {
        if (!values.empty()) values += '|';
        // The selected Xbox's own value is marked as the console's.
        const bool console = own && i == *own;
        const std::string shown = field(word_of(d, i), true) + (console ? " (console)" : "");
        values += (console ? std::string("default") : field(choice_text(d, i), true)) + "=" + shown;
    }
    // The file's value as it is written there; a value not of the option
    // reads as its default (the console's own value reads as "default").
    std::string now = dflt ? std::string(choice_text(d, *dflt)) : std::string("default");
    if (in_file)
        if (const auto p = parse(d, in_file->value))
            now = *p && !(own && **p == *own) ? std::string(choice_text(d, **p)) : now;
    const std::string dflt_text = dflt ? std::string(choice_text(d, *dflt)) : std::string("default");
    const std::string label = e ? std::string(e->label) : std::string(label_of(d));
    const std::string about = e && !e->about.empty() ? std::string(e->about) : std::string(about_of(d));
    std::string line = "row\t" + std::string(tab) + "\t" + field(heading) + "\t" + field(key_of(d)) + "\t" +
                       std::string(section(d.page)) + "\t" + field(label) + "\t" + field(about) + "\t" +
                       (e ? impact_text(e->impact) : "") + "\t" + (e ? field(e->memory) : std::string()) + "\t" +
                       (e ? (e->checked ? "1" : "0") : (d.page == VICIOUS_GAME_SETTINGS_PAGE_PICTURE ? "1" : "0")) +
                       "\t" + field(now, true) + "\t" + field(dflt_text, true) + "\t" + values + "\t";
    if (preset_held(d))
        for (size_t p = 0; p < kPresets; ++p) {
            std::string_view v = preset_value(p, d, own);
            if (own && v == choice_text(d, *own)) v = "default";
            line += std::string(p ? "|" : "") + std::string(PRESET_KEYS[p]) + "=" + field(v, true);
        }
    return line;
}

// ---- the quality presets ----

// The settings a preset leaves alone (not a quality: frame generation's
// maker, the present's sync, the transfer queues, damage).
constexpr std::string_view PRESET_FREE[] = {"frame_generator", "sync_interval", "transfer_queues_enabled",
                                            "damage_models_enabled"};

struct PresetRow {
    std::string_view key, value;
};
// High where it is not the console's own: the reflections one level up, as
// the console's own level is blurry on a PC screen.
constexpr PresetRow HIGH[] = {
    {"reflection_quality", "medium"},
};
// Low and Medium where they are not the setting's default. High is the
// console's own but for HIGH: every setting at its default. "down": one level under the
// console's own value (never above it; the console's own where it is not
// known yet).
constexpr PresetRow LOW[] = {
    {"texture_detail", "1 level down"},
    {"directional_shadow_quality", "low"},
    {"local_shadow_quality", "low"},
    {"global_illumination_quality", "low"},
    {"lighting_quality", "low"},
    {"reflection_quality", "low"},
    {"mirror_quality", "low"},
    {"particle_quality", "low"},
    {"tessellation", "low"},
    {"lod_scale", "0.5"},
    {"bvh_quality", "low"},
    {"texture_streaming_quality", "low"},
    {"subsurface_scatter_quality", "low"},
    {"alpha_transmission", "low"},
    {"decal_quality", "low"},
    {"deepsurface_quality", "low"},
    {"fur_display_quality", "low"},
    {"hair_gpu_memory_budget", "low"},
    {"hair_quality", "low"},
    {"hair_simulation_quality", "low"},
    {"pom_quality", "low"},
    {"scattering_volume_quality", "low"},
    {"shadow_alpha_shadow_quality", "low"},
    {"shadow_grass_shadows", "low"},
    {"shadow_soft_shadows", "low"},
    {"terrain_shadow_quality", "low"},
    {"terrain_virtual_texture_quality", "low"},
    {"tree_quality", "low"},
    {"imposter_quality", "low"},
    {"volumetrics_lighting_quality", "low"},
    {"water_lighting_quality", "low"},
    {"water_simulation_quality", "low"},
    {"water_surface_wave_sim_quality", "low"},
    {"water_tessellation_quality", "low"},
    {"timecycle_quality", "low"},
    {"shadow_alpha_tinted_shadows", "off"},
    {"shadow_long_shadows", "off"},
    {"shadow_particle_shadows", "off"},
    {"tree_tessellation_enabled", "off"},
    {"water_reflection_res_x", "256"},
    {"water_reflection_res_y", "128"},
    {"ssro_sample_count", "1"},
    {"vehicle_hd_count", "0"},
    {"decoration_resolution_shift", "2"},
    {"ped_max_texture_quality", "medium"},
    {"ped_prop_max_texture_quality", "medium"},
    {"vehicle_max_texture_quality", "low"},
};
// Settings whose first choice is the most detailed: the texture detail's
// steps, the small-object cut-off, the biases, the decorations' size and
// variable-rate shading (on is coarser). Lowest, Higher and Ultra count them
// from their end.
constexpr std::string_view BEST_FIRST[] = {"texture_detail",  "small_cull_threshold",        "vehicle_lod_bias",
                                           "manual_mip_bias", "decoration_resolution_shift", "vrs_enabled"};

// A step of about a quarter each from High down: Medium takes one level off
// what costs the most (sun shadows, bounced light, fog, water, mirrors, how
// far objects are drawn) and leaves surfaces at High's; Low takes the
// surfaces, textures and effects down too and halves the distances; Lowest is
// every setting at its least.
constexpr PresetRow MEDIUM[] = {
    {"directional_shadow_quality", "low"},
    {"global_illumination_quality", "low"},
    {"mirror_quality", "low"},
    {"volumetrics_lighting_quality", "down"},
    {"water_lighting_quality", "down"},
    {"water_simulation_quality", "down"},
    {"water_surface_wave_sim_quality", "down"},
    {"shadow_soft_shadows", "medium"},
    {"ssro_sample_count", "1"},
    {"ped_max_texture_quality", "high"},
    {"ped_prop_max_texture_quality", "high"},
    // The world's CPU side: objects drawn and updated out to a shorter
    // distance, fewer vehicles in full detail at once.
    {"lod_scale", "down"},
    {"vehicle_hd_count", "down"},
};

// The launcher's tab of a setting: its page in the words, else Advanced.
std::string_view list_tab(const Setting& d) {
    for (const w::Entry& e : w::entries()) {
        if (e.key == key_of(d)) return tab_of(e.page);
    }
    return "advanced";
}

// Every setting the launcher lists on the Graphics, Ray tracing and
// Advanced tabs, and texture streaming, but the ones left alone.
bool held_by_presets(const Setting& d) {
    if (launcher_pick(d)) return false;
    const std::string_view k = key_of(d);
    if (std::find(std::begin(PRESET_FREE), std::end(PRESET_FREE), k) != std::end(PRESET_FREE)) return false;
    if (k == "texture_streaming_quality") return true;
    const std::string_view t = list_tab(d);
    return t == "graphics" || t == "raytracing" || t == "advanced";
}

}  // namespace

bool preset_held(const Setting& d) {
    // Worked out once for the table's settings.
    static const std::vector<char> held = [] {
        std::vector<char> v;
        for (const Setting& x : gs::all()) v.push_back(held_by_presets(x) ? 1 : 0);
        return v;
    }();
    const auto all = gs::all();
    if (&d >= all.data() && &d < all.data() + all.size()) return held[size_t(&d - all.data())] != 0;
    return held_by_presets(d);
}

std::string_view preset_value(size_t preset, const Setting& d, std::optional<size_t> own) {
    const std::optional<size_t> dflt = own_default(d);
    const std::string_view fallback = dflt ? choice_text(d, *dflt) : std::string_view("default");
    // A value the setting does not have gives its default.
    auto has = [&](std::string_view v) {
        if (v == "default") return !dflt.has_value();
        for (size_t i = 0; i < d.choices.len; ++i)
            if (choice_text(d, i) == v) return true;
        return false;
    };
    const std::string_view k = key_of(d);
    const size_t n_choices = d.choices.len;
    // High's own level where HIGH gives one.
    std::optional<size_t> raised;
    for (const PresetRow& r : HIGH)
        for (size_t i = 0; r.key == k && i < n_choices; ++i)
            if (choice_text(d, i) == r.value) raised = i;
    const bool best_first = std::find(std::begin(BEST_FIRST), std::end(BEST_FIRST), k) != std::end(BEST_FIRST);
    // Lowest: the least detailed choice of every setting (textures two steps
    // down, the shortest distances, the fewest samples).
    if (preset == 0) {
        if (n_choices == 0) return fallback;
        return choice_text(d, best_first ? n_choices - 1 : 0);
    }
    // Ultra: the most detailed choice of every setting, Lowest's opposite.
    if (preset == 5) {
        if (n_choices == 0) return fallback;
        return choice_text(d, best_first ? 0 : n_choices - 1);
    }
    // Higher: midway between High and Ultra (the nearer to Ultra of two middle
    // choices), so one above High where only one is. A setting whose own level is not known, or is the console's automatic
    // pick (anisotropic filtering), keeps its own.
    if (preset == 4) {
        // (Water's skin has its best at third level, a step from here to there is no step up.)
        if (k == "water_tessellation_quality") return "high";
        const std::optional<size_t> at = raised ? raised : own ? own : dflt;
        if (!at || *at >= n_choices || choice_text(d, *at) == "auto") return fallback;
        const size_t above = best_first ? *at : n_choices - 1 - *at;
        const size_t half = (above + 1) / 2;
        const size_t up = best_first ? *at - half : *at + half;
        return choice_text(d, up);
    }
    if (preset == 1 || preset == 2) {
        const PresetRow* rows = preset == 1 ? LOW : MEDIUM;
        const size_t n = preset == 1 ? std::size(LOW) : std::size(MEDIUM);
        for (size_t i = 0; i < n; ++i) {
            if (rows[i].key != k) continue;
            if (rows[i].value == "down") {
                if (!own || *own >= d.choices.len) return fallback;
                return choice_text(d, *own > 0 ? *own - 1 : 0);
            }
            return has(rows[i].value) ? rows[i].value : fallback;
        }
        return fallback;
    }
    // High: the console's own level of every setting but HIGH's.
    return raised ? choice_text(d, *raised) : fallback;
}

// Writes the list for the settings file at `path` (written with its
// defaults first if there is none) to standard output.
void list(const std::filesystem::path& path, int32_t console) {
    bool not_found = false;
    std::string text;
    if (auto t = read_settings_file(path, &not_found)) {
        text = std::move(*t);
    } else if (not_found) {
        text = default_text();
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        if (const auto e = save(path, text))
            std::fprintf(stderr, "settings: %s not written (%s)\n", path_text(path).c_str(), e->c_str());
    }
    const File file = File::parse(text);
    const std::vector<File::Entry> entries = file.entries();
    auto in_file = [&](std::string_view key) -> const File::Entry* {
        const File::Entry* found = nullptr;
        for (const File::Entry& f : entries)
            if (f.key == key) found = &f;
        return found;
    };
    auto def_of = [](std::string_view key) -> const Setting* {
        for (const Setting& d : gs::all())
            if (key_of(d) == key) return &d;
        return nullptr;
    };
    g_console = read_console_values(path.parent_path() / "console-settings.ini");
    // The launcher's profile: that console's own values are the defaults.
    if (console == 0 || console == 1) g_console.last_x = console == 0;
    out("file\t" + path_text(path));
    std::vector<std::string_view> listed;
    // A heading waits for the next row shown on its page (its own row may
    // be one the launcher picks itself).
    std::string_view heading;
    w::Page page = w::PAGES;
    for (const w::Entry& e : w::entries()) {
        if (e.page != page) {
            page = e.page;
            heading = {};
        }
        if (!e.heading.empty()) heading = e.heading;
        if (std::find(listed.begin(), listed.end(), e.key) != listed.end()) continue;
        const Setting* d = def_of(e.key);
        if (!d) continue;
        listed.push_back(e.key);
        if (launcher_pick(*d)) continue;
        // Only with a DualSense connected.
        if (e.key == "dualsense_triggers" && !input::dualsense_there()) continue;
        out(row(tab_of(e.page), heading, *d, in_file(e.key), &e));
        heading = {};
    }
    // The table's settings the words do not list: the Advanced tab.
    for (const int32_t group : {VICIOUS_GAME_SETTINGS_PAGE_PICTURE, VICIOUS_GAME_SETTINGS_PAGE_UNTESTED}) {
        bool headed = false;
        for (const Setting& d : gs::all()) {
            if (d.page != group || w::find(key_of(d)) || w::dropped(key_of(d)) || launcher_pick(d)) continue;
            const std::string_view h = headed ? std::string_view()
                                              : (group == VICIOUS_GAME_SETTINGS_PAGE_PICTURE ? std::string_view("Backend")
                                                                                              : std::string_view("Other"));
            headed = true;
            out(row("advanced", h, d, in_file(key_of(d)), nullptr));
        }
    }
}

}  // namespace vicious::hle::options

extern "C" void vicious_hle_options_list(const uint16_t* path, size_t len, int32_t console) {
    vicious::hle::options::list(std::filesystem::path(std::wstring(reinterpret_cast<const wchar_t*>(path), len)),
                                console);
}
