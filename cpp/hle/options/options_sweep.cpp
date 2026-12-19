// The settings sweep (builds with diagnostics; F9 starts it, F9 again stops
// it): every setting of the title that changes while it runs is set to its
// lowest and then its highest value in turn, the title's own value given
// back after each. Each step waits for the picture to settle, then counts the
// frames a second and the card's busy share over a short stretch and saves
// the picture (logs\capture, `sweep-<n>-<key>-<low|high>.png`, with
// VICIOUS_CAPTURE). A line per step goes to the log under "settings", so the
// cost and the look of each setting can be read off one run standing still.
// The settings file is not written: the values are given to the title only.
// When it ends (done or stopped), the settings measured are listed again,
// those whose lowest value gains the most frames over their highest first.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <string>
#include <vector>

#include "bridge/gpupresent.h"
#include "bridge/hle.h"
#include "hle/options/options.h"

namespace vicious::hle::options {
namespace {

using Clock = std::chrono::steady_clock;

// How long a value is given before it is measured (the title's streaming
// and temporal filters settle), and how long it is measured.
constexpr auto SETTLE = std::chrono::milliseconds(1500);
constexpr auto MEASURE = std::chrono::milliseconds(1500);

// Settings the sweep leaves alone: the frame clock's and the present's (they
// change what is measured), and those no reader was found for.
constexpr std::string_view LEFT_ALONE[] = {"frame_rate",       "desired_fps", "sync_interval", "graphics_quality_preset",
                                           "texture_quality", "sharpen_intensity"};

// A setting measured at both ends: its values and the frames a second at each.
struct Ranked {
    std::string key, low, high;
    double low_fps = 0, high_fps = 0;
};

struct Sweep {
    bool on = false;
    std::vector<size_t> rows;
    size_t row = 0;
    // -1 the settings as they are (the base the steps compare with), 0 the
    // lowest value, 1 the highest.
    int step = -1;
    Clock::time_point at;
    bool measuring = false;
    Clock::time_point measured_from;
    uint64_t frames_from = 0;
    double busy_sum = 0;
    uint32_t busy_count = 0;
    size_t done = 0;
    // The base's frames a second, the lowest value's of the setting measured
    // now, and every setting measured at both ends.
    double base_fps = 0, low_fps = 0;
    std::vector<Ranked> ranked;
};
Sweep g_sweep;
std::atomic<bool> g_key{false};

bool sweepable(const State& s, const Opt& o) {
    const Setting& d = *o.def;
    if (d.target.tag != VICIOUS_GAME_SETTINGS_TARGET_FIELD || !gs::in_block(d.target) || d.choices.len < 2) return false;
    // The sweep's values are given while the game runs: the menu's own
    // changes wait for the next start, the sweep's do not.
    if (!s.live || when_of(d).kind != WhenKind::Now) return false;
    for (const std::string_view k : LEFT_ALONE)
        if (key_of(d) == k) return false;
    return true;
}

// Value `v` given to the title for option `o` now, or its own again (none).
void give(Opt& o, std::optional<double> v) {
    o.trial = v;
    o.queued = o.running;
    queued.store(true, std::memory_order_release);
}

std::string step_name() {
    if (g_sweep.step < 0) return "base";
    return g_sweep.step == 0 ? "low" : "high";
}

void begin_step(State& s) {
    if (g_sweep.step >= 0) {
        Opt& o = s.opts[g_sweep.rows[g_sweep.row]];
        const size_t c = g_sweep.step == 0 ? 0 : o.def->choices.len - 1;
        give(o, choice_value(*o.def, c));
    }
    g_sweep.at = Clock::now();
    g_sweep.measuring = false;
}

void finish(State& s, std::string_view why) {
    if (g_sweep.step >= 0 && g_sweep.row < g_sweep.rows.size()) give(s.opts[g_sweep.rows[g_sweep.row]], std::nullopt);
    out(std::format("settings       sweep {}: {} of {} settings measured; each one's own value given back", why,
                    g_sweep.done, g_sweep.rows.size()));
    // The ranking: the frames the lowest value gains over the highest, most
    // first (a step's fps over 1.5 s: a gain under about 1 fps is noise).
    std::vector<Ranked> r = std::move(g_sweep.ranked);
    std::stable_sort(r.begin(), r.end(), [](const Ranked& a, const Ranked& b) {
        return a.low_fps - a.high_fps > b.low_fps - b.high_fps;
    });
    if (!r.empty())
        out(std::format("settings       sweep ranking ({} settings; base {:.1f} fps): the most frames gained by the "
                        "lowest value over the highest first",
                        r.size(), g_sweep.base_fps));
    for (size_t i = 0; i < r.size(); ++i)
        out(std::format("settings       sweep rank {}: {} lowest {} {:.1f} fps, highest {} {:.1f} fps, {:+.1f} fps", i + 1,
                        r[i].key, r[i].low, r[i].low_fps, r[i].high, r[i].high_fps, r[i].low_fps - r[i].high_fps));
    g_sweep = Sweep{};
}

void next(State& s) {
    if (g_sweep.step == -1) {
        g_sweep.step = 0;
    } else if (g_sweep.step == 0) {
        g_sweep.step = 1;
    } else {
        give(s.opts[g_sweep.rows[g_sweep.row]], std::nullopt);
        ++g_sweep.done;
        ++g_sweep.row;
        g_sweep.step = 0;
    }
    if (g_sweep.row >= g_sweep.rows.size()) {
        g_sweep.step = -1;
        finish(s, "done");
        return;
    }
    begin_step(s);
}

void start(State& s) {
    if (!s.manager || !s.live) {
        out("settings       sweep: not started; the title's settings cannot be changed while it runs in this version");
        return;
    }
    g_sweep = Sweep{};
    for (size_t i = 0; i < s.opts.size(); ++i)
        if (sweepable(s, s.opts[i])) g_sweep.rows.push_back(i);
    if (g_sweep.rows.empty()) {
        out("settings       sweep: not started; no setting of the title's is taken while the game runs");
        return;
    }
    g_sweep.on = true;
    out(std::format("settings       sweep started (F9 stops it): {} settings, each at its lowest and its highest, "
                    "{:.1f} s a step; stand still",
                    g_sweep.rows.size(), std::chrono::duration<double>(SETTLE + MEASURE).count()));
    begin_step(s);
}

}  // namespace

void sweep_key() { g_key.store(true, std::memory_order_relaxed); }

void sweep_tick(State& s) {
    if (g_key.exchange(false, std::memory_order_relaxed)) {
        if (g_sweep.on) finish(s, "stopped");
        else start(s);
        return;
    }
    if (!g_sweep.on) return;
    const auto now = Clock::now();
    if (!g_sweep.measuring) {
        if (now - g_sweep.at < SETTLE) return;
        g_sweep.measuring = true;
        g_sweep.measured_from = now;
        g_sweep.frames_from = vicious_gpu_perf_frames();
        g_sweep.busy_sum = 0;
        g_sweep.busy_count = 0;
        const std::string name = g_sweep.step < 0
                                     ? std::string("sweep-000-base")
                                     : std::format("sweep-{:03}-{}-{}", g_sweep.row + 1,
                                                   key_of(*s.opts[g_sweep.rows[g_sweep.row]].def), step_name());
        vicious_gpu_capture_picture(name.data(), name.size());
        return;
    }
    const double busy = vicious_gpu_perf_busy();
    if (!std::isnan(busy)) {
        g_sweep.busy_sum += busy;
        ++g_sweep.busy_count;
    }
    if (now - g_sweep.measured_from < MEASURE) return;
    const double secs = std::chrono::duration<double>(now - g_sweep.measured_from).count();
    const double fps = double(vicious_gpu_perf_frames() - g_sweep.frames_from) / secs;
    const std::string busy_text =
        g_sweep.busy_count ? std::format("{:.0f}%", g_sweep.busy_sum / g_sweep.busy_count) : std::string("?");
    if (g_sweep.step < 0) {
        g_sweep.base_fps = fps;
        out(std::format("settings       sweep base (the settings as they are): {:.1f} fps, card busy {}", fps, busy_text));
    } else {
        const Opt& o = s.opts[g_sweep.rows[g_sweep.row]];
        const size_t c = g_sweep.step == 0 ? 0 : o.def->choices.len - 1;
        out(std::format("settings       sweep {}/{} {} {} = {}: {:.1f} fps, card busy {}", g_sweep.row + 1,
                        g_sweep.rows.size(), key_of(*o.def), step_name(), choice_text(*o.def, c), fps, busy_text));
        if (g_sweep.step == 0) {
            g_sweep.low_fps = fps;
        } else {
            g_sweep.ranked.push_back(Ranked{std::string(key_of(*o.def)), std::string(choice_text(*o.def, 0)),
                                            std::string(choice_text(*o.def, c)), g_sweep.low_fps, fps});
        }
    }
    next(s);
}

}  // namespace vicious::hle::options

extern "C" void vicious_hle_options_sweep_key(void) { vicious::hle::options::sweep_key(); }
