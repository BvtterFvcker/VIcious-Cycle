// `VICIOUS_CARD_FRAME_MS=report`: the card's time per game frame from two
// timestamps a list (its first marked work and its close): the span of the
// frame's graphics lists, the time the card was busy in it, the gap before
// it, the compute queue's time. Frame CSV columns and a line every 5 s; no
// change of behaviour.
//
// The slow-frame lines (Hydrogen phase 6.16i; default on, VICIOUS_LONG_FRAMES=0
// off): each present gives its time since the one before and the host's own
// sums of what the layer spent (preparing submissions, of which title memory
// copies; waiting for the card; shader writes copied back after it), and
// framecap.cpp's (the title's simulation, the cap's hold, the Present call,
// title memory's changes of mapping, pipelines made or loaded). A slow frame
// (past the cap's slot by 15%; with no cap, past 1.5 times the settled frame,
// the median of the last 64) gets a line of its own naming its biggest part
// (at most 8 in 5 s, the rest counted). Every 5 s a line gives the 1% low and
// counts the slow frames and those over 50, 100 and 250 ms; every minute a
// line gives the average, the 1% and 0.1% lows, the slow frames and what the
// cap held. The median, 95th and 99th percentile and longest are the host's
// 5 s line of the times between presents.

#include <algorithm>
#include <cmath>
#include <deque>
#include <format>
#include <map>

#include "gpu/memory/shared.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::cardmem::frametime";
constexpr size_t GRAPHICS = 0, COMPUTE = 1;
constexpr size_t BACKLOG = 16;

struct Open {
    std::vector<std::pair<uint64_t, uint64_t>> spans;
    uint64_t compute = 0;
    uint32_t lists = 0;
};

struct Done {
    uint64_t frame;
    float span, busy, gap, compute;
    uint32_t lists;
};

struct State {
    std::map<uint64_t, Open> open;
    uint64_t prev_end = 0;
    uint64_t last_final = 0;
    std::deque<Done> done;
    std::vector<Done> window;
};

std::mutex g_lock;
State g_state;
std::atomic<uint64_t> g_late{0}, g_unwritten{0}, g_lists{0};

double hz(size_t queue) {
    static std::once_flag once[2];
    static double value[2];
    size_t q = queue == GRAPHICS ? 0 : 1;
    std::call_once(once[q], [&] {
        uint64_t now = 0, h = 0;
        value[q] = vicious_gpu_queue_clock(queue, &now, &h) ? double(h) : 0.0;
    });
    return value[q];
}

void line(bool exit) {
    std::vector<Done> w;
    {
        std::lock_guard hold(g_lock);
        w.swap(g_state.window);
    }
    if (w.empty()) {
        logf(Level::Info, TARGET, "card frame time (VICIOUS_CARD_FRAME_MS){}: no frame final; lists landed {}, late {}",
             exit ? " at exit" : "", g_lists.load(std::memory_order_relaxed), g_late.load(std::memory_order_relaxed));
        return;
    }
    auto median = [&](auto f) {
        std::vector<float> v;
        for (auto& d : w) {
            float x = f(d);
            if (std::isfinite(x)) v.push_back(x);
        }
        std::sort(v.begin(), v.end());
        auto at = [&](double q) {
            size_t i = size_t(std::lround(double(std::max<size_t>(v.size(), 1) - 1) * q));
            return i < v.size() ? v[i] : NAN;
        };
        return std::pair{at(0.5), at(0.99)};
    };
    auto span = median([](const Done& d) { return d.span; });
    auto busy = median([](const Done& d) { return d.busy; });
    auto idle = median([](const Done& d) { return d.span - d.busy; });
    auto gap = median([](const Done& d) { return d.gap; });
    auto compute = median([](const Done& d) { return d.compute; });
    auto lists = median([](const Done& d) { return float(d.lists); });
    logf(Level::Info, TARGET,
         "card frame time (VICIOUS_CARD_FRAME_MS){}: {} frames final; median (99th) card frame {:.2f} ({:.2f}) ms, busy "
         "{:.2f} ({:.2f}), idle inside the frame {:.2f} ({:.2f}), gap before the frame {:.2f} ({:.2f}), compute queue "
         "{:.2f} ({:.2f}); lists with timestamps a frame {:.0f}; since the start: lists landed {}, landed after their "
         "frame was final {}, final frames no row carried {}",
         exit ? " at exit, the last window" : "", w.size(), span.first, span.second, busy.first, busy.second, idle.first,
         idle.second, gap.first, gap.second, compute.first, compute.second, lists.first,
         g_lists.load(std::memory_order_relaxed), g_late.load(std::memory_order_relaxed),
         g_unwritten.load(std::memory_order_relaxed));
}

void line_exit() { line(true); }
void every() {
    for (;;) {
        Sleep(5000);
        line(false);
    }
}

}  // namespace

bool frametime_on() {
    static const bool on = [] {
        std::string text = env("VICIOUS_CARD_FRAME_MS");
        while (!text.empty() && isspace(uint8_t(text.back()))) text.pop_back();
        while (!text.empty() && isspace(uint8_t(text.front()))) text.erase(text.begin());
        for (auto& ch : text) ch = char(tolower(uint8_t(ch)));
        if (text.empty() || text == "0" || text == "off") return false;
        if (text != "report") {
            logf(Level::Warn, TARGET, "VICIOUS_CARD_FRAME_MS: \"{}\" is not report; off", text);
            return false;
        }
        log(Level::Info, TARGET,
            "VICIOUS_CARD_FRAME_MS=report: the card's time per game frame from two timestamps a list (first marked "
            "work, close), frame CSV columns card_frame_ms,card_busy_ms,card_idle_ms,card_gap_ms,card_compute_ms,"
            "card_lists,card_frame_lag after the last ones, an INFO line every 5 s; no change of behaviour");
        on_exit(line_exit);
        if (!spawn("vicious-cardframe-report", every))
            log(Level::Warn, TARGET, "VICIOUS_CARD_FRAME_MS: the report thread was not started (line at exit only)");
        return true;
    }();
    return on;
}

namespace {

constexpr uint32_t LONG_LINES = 8;
constexpr uint64_t SPREAD_MS = 5'000;
constexpr uint64_t MINUTE_MS = 60'000;
constexpr uint64_t OVER_US[3] = {50'000, 100'000, 250'000};
// With a cap, a frame is slow past its slot by this share (a present's own
// jitter); with none, past this share of the settled frame (the median of
// the last SETTLED presents, at least 8 of them).
constexpr double CAP_SHARE = 1.15;
constexpr double SETTLED_SHARE = 1.5;
constexpr size_t SETTLED = 64;

// The sums the host passes, in its order.
enum Part : size_t { PREPARING, CARD_WAIT, TITLE_COPIES, COPY_BACK, PARTS };

struct Spread {
    uint64_t prev[PARTS] = {};
    uint64_t prev_cap[FRAMECAP_PARTS] = {};
    uint64_t since = 0;  // ms since the start, at this window's first present
    uint64_t frames = 0, over[3] = {}, longest = 0, held = 0, slow = 0;
    uint32_t shown = 0;
    // This window's times between presents (microseconds), the last
    // SETTLED of them.
    std::vector<uint32_t> window;
    std::deque<uint32_t> recent;
    // The minute: since when, its times, its slow frames, the cap's hold and
    // the simulation's time in it, the ticks at its start.
    uint64_t minute_since = 0;
    std::vector<uint32_t> minute;
    uint64_t minute_slow = 0, minute_held_us = 0, minute_sim_us = 0;
    uint64_t minute_ticks[3] = {};
};

std::mutex g_spread_lock;
Spread g_spread;

bool long_frames_on() {
    static const bool on = [] {
        bool yes = env("VICIOUS_LONG_FRAMES") != "0";
        if (yes)
            log(Level::Info, TARGET,
                "slow frames: a line for each frame past the cap's slot by 15% (with no cap, past 1.5 times the "
                "settled frame), naming its biggest part (at most 8 in 5 s); every 5 s the 1% low and the count of "
                "slow frames and those over 50, 100 and 250 ms; every minute the pacing line (VICIOUS_LONG_FRAMES=0 "
                "turns them off)");
        return yes;
    }();
    return on;
}

// The time at `share` of the sorted times, in ms.
double at_share(const std::vector<uint32_t>& sorted, double share) {
    if (sorted.empty()) return 0.0;
    return double(sorted[size_t(std::round(double(sorted.size() - 1) * share))]) / 1e3;
}

double fps_of(double ms) { return ms > 0.0 ? 1000.0 / ms : 0.0; }

// A frame is slow past this (microseconds; 0: none can be said yet).
uint64_t slow_past(const Spread& s, uint32_t cap) {
    if (cap != 0) return uint64_t(1e6 / double(cap) * CAP_SHARE);
    if (s.recent.size() < 8) return 0;
    std::vector<uint32_t> v(s.recent.begin(), s.recent.end());
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return uint64_t(double(v[v.size() / 2]) * SETTLED_SHARE);
}

void spread_line(Spread& s, uint64_t now, uint32_t cap) {
    if (s.frames != 0) {
        std::sort(s.window.begin(), s.window.end());
        const double p99 = at_share(s.window, 0.99);
        logf(Level::Info, TARGET,
             "frame times over the last {:.1f} s: {} frames, 1% low {:.1f} fps (99th percentile {:.1f} ms), slow {} "
             "({}), over 50 ms {}, over 100 ms {}, over 250 ms {}, longest {:.1f} ms; slow-frame lines shown {}, held "
             "back {}",
             double(now - s.since) / 1e3, s.frames, fps_of(p99), p99, s.slow,
             cap != 0 ? std::format("past the cap's {:.1f} ms slot by 15%", 1000.0 / cap)
                      : std::string("past 1.5 times the settled frame"),
             s.over[0], s.over[1], s.over[2], double(s.longest) / 1e3, s.shown, s.held);
    }
    s.since = now;
    s.frames = s.longest = s.held = s.slow = 0;
    s.over[0] = s.over[1] = s.over[2] = 0;
    s.shown = 0;
    s.window.clear();
}

void minute_line(Spread& s, uint64_t now, uint32_t cap) {
    uint64_t ticks[3] = {};
    framecap_ticks(ticks);
    if (!s.minute.empty()) {
        std::vector<uint32_t> v = s.minute;
        std::sort(v.begin(), v.end());
        uint64_t total = 0;
        for (uint32_t x : v) total += x;
        const double avg_ms = double(total) / double(v.size()) / 1e3;
        const double p99 = at_share(v, 0.99), p999 = at_share(v, 0.999);
        const uint64_t all = ticks[0] - s.minute_ticks[0], held = ticks[1] - s.minute_ticks[1],
                       late = ticks[2] - s.minute_ticks[2];
        logf(Level::Info, TARGET,
             "frame pacing over the last {:.1f} s: {} frames, average {:.1f} fps ({:.1f} ms), 1% low {:.1f} fps (99th "
             "percentile {:.1f} ms), 0.1% low {:.1f} fps ({:.1f} ms), slow frames {}; frame cap {}: {} of {} game ticks "
             "held to their slot, {:.1f} ms each on average, {} a whole slot late; the title's simulation {:.1f} ms a "
             "tick on average",
             double(now - s.minute_since) / 1e3, v.size(), fps_of(avg_ms), avg_ms, fps_of(p99), p99, fps_of(p999),
             p999, s.minute_slow, cap != 0 ? std::format("{} fps", cap) : std::string("off"), held, all,
             held != 0 ? double(s.minute_held_us) / double(held) / 1e3 : 0.0, late,
             all != 0 ? double(s.minute_sim_us) / double(all) / 1e3 : 0.0);
    }
    s.minute_since = now;
    s.minute.clear();
    s.minute_slow = s.minute_held_us = s.minute_sim_us = 0;
    std::copy(ticks, ticks + 3, s.minute_ticks);
}

}  // namespace

// A present `interval_us` after the one before; `sums` are the host's running
// sums in Part order (each set back to 0 at its once-a-second line, so a sum
// below the one before counts from 0).
void frametime_present(uint64_t interval_us, const uint64_t* sums) {
    if (!long_frames_on() || !sums) return;
    // framecap.cpp's sums, read before the lock (the pipelines' counts are
    // their own).
    uint64_t caps[FRAMECAP_PARTS];
    framecap_parts(caps);
    const uint32_t cap = framecap_fps();
    uint64_t now = ms_since_start();
    std::lock_guard hold(g_spread_lock);
    Spread& s = g_spread;
    uint64_t part[PARTS];
    for (size_t i = 0; i < PARTS; i++) {
        part[i] = sums[i] >= s.prev[i] ? sums[i] - s.prev[i] : sums[i];
        s.prev[i] = sums[i];
    }
    uint64_t cp[FRAMECAP_PARTS];
    for (size_t i = 0; i < FRAMECAP_PARTS; i++) {
        cp[i] = caps[i] >= s.prev_cap[i] ? caps[i] - s.prev_cap[i] : 0;
        s.prev_cap[i] = caps[i];
    }
    if (s.since == 0) s.since = now;
    if (s.minute_since == 0) {
        s.minute_since = now;
        framecap_ticks(s.minute_ticks);
    }
    const uint32_t interval = uint32_t(std::min<uint64_t>(interval_us, UINT32_MAX));
    const uint64_t past = slow_past(s, cap);
    s.frames += 1;
    s.longest = std::max(s.longest, interval_us);
    s.window.push_back(interval);
    s.minute.push_back(interval);
    s.minute_held_us += cp[FRAMECAP_HELD];
    s.minute_sim_us += cp[FRAMECAP_SIM];
    s.recent.push_back(interval);
    if (s.recent.size() > SETTLED) s.recent.pop_front();
    for (size_t i = 0; i < 3; i++)
        if (interval_us > OVER_US[i]) s.over[i] += 1;
    if (past != 0 && interval_us > past) {
        s.slow += 1;
        s.minute_slow += 1;
        if (s.shown < LONG_LINES) {
            s.shown += 1;
            const uint64_t ours = cp[FRAMECAP_SIM] + part[PREPARING] + part[CARD_WAIT] + cp[FRAMECAP_PRESENT] +
                                  cp[FRAMECAP_MAPPING] + part[COPY_BACK] + cp[FRAMECAP_HELD];
            const uint64_t rest = interval_us > ours ? interval_us - ours : 0;
            const std::pair<const char*, uint64_t> named[] = {
                {"the title's simulation", cp[FRAMECAP_SIM]},
                {"preparing submissions", part[PREPARING]},
                {"waiting for the card", part[CARD_WAIT]},
                {"the Present call", cp[FRAMECAP_PRESENT]},
                {"title memory's changes of mapping", cp[FRAMECAP_MAPPING]},
                {"shader writes copied back", part[COPY_BACK]},
                {"held by the cap", cp[FRAMECAP_HELD]},
                {"recording and the title's other threads", rest},
            };
            const auto* most = std::max_element(std::begin(named), std::end(named),
                                                [](const auto& a, const auto& b) { return a.second < b.second; });
            auto ms = [](uint64_t us) { return double(us) / 1e3; };
            logf(Level::Info, TARGET,
                 "slow frame: {:.1f} ms (frame {}; slow past {:.1f} ms): most in {} {:.1f} ms; the title's simulation "
                 "{:.1f}, preparing submissions {:.1f} (title memory copies {:.1f}), waiting for the card {:.1f}, the "
                 "Present call {:.1f}, title memory's changes of mapping {:.1f}, shader writes copied back {:.1f}, held "
                 "by the cap {:.1f}, pipelines made or loaded {}; the rest (recording and the title's other threads) "
                 "{:.1f} (parts on other threads overlap)",
                 ms(interval_us), frame_now(), ms(past), most->first, ms(most->second), ms(cp[FRAMECAP_SIM]),
                 ms(part[PREPARING]), ms(part[TITLE_COPIES]), ms(part[CARD_WAIT]), ms(cp[FRAMECAP_PRESENT]),
                 ms(cp[FRAMECAP_MAPPING]), ms(part[COPY_BACK]), ms(cp[FRAMECAP_HELD]), cp[FRAMECAP_PIPELINES],
                 ms(rest));
        } else {
            s.held += 1;
        }
    }
    if (now - s.since >= SPREAD_MS) spread_line(s, now, cap);
    if (now - s.minute_since >= MINUTE_MS) minute_line(s, now, cap);
}

void frametime_landed(size_t queue, uint64_t frame, uint64_t start, uint64_t end) {
    if (end < start || frame == 0) return;
    g_lists.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard hold(g_lock);
    State& s = g_state;
    if (frame <= s.last_final) {
        g_late.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    bool graphics = queue == GRAPHICS;
    Open& o = s.open[frame];
    o.lists += 1;
    if (graphics)
        o.spans.emplace_back(start, end);
    else
        o.compute += end - start;
    if (!graphics) return;
    double ms = 1e3 / std::max(hz(GRAPHICS), 1.0);
    double ms_compute = 1e3 / std::max(hz(COMPUTE), 1.0);
    while (!s.open.empty() && s.open.begin()->first < frame) {
        uint64_t f = s.open.begin()->first;
        Open done = std::move(s.open.begin()->second);
        s.open.erase(s.open.begin());
        s.last_final = f;
        if (done.spans.empty()) continue;
        std::sort(done.spans.begin(), done.spans.end());
        uint64_t first = done.spans[0].first, last = first;
        for (auto& x : done.spans) last = std::max(last, x.second);
        uint64_t busy = 0;
        auto [at, to] = done.spans[0];
        for (size_t i = 1; i < done.spans.size(); i++) {
            auto [a, b] = done.spans[i];
            if (a > to) {
                busy += to - at;
                at = a;
                to = b;
            } else {
                to = std::max(to, b);
            }
        }
        busy += to - at;
        double gap = s.prev_end == 0 ? NAN : (double(first) - double(s.prev_end)) * ms;
        s.prev_end = last;
        Done d{f, float(double(last - first) * ms), float(double(busy) * ms), float(gap),
               float(double(done.compute) * ms_compute), done.lists};
        // (dynres.cpp takes the card's time a frame; it takes no lock of here)
        dynres_card(d.busy);
        // Without VICIOUS_CARD_FRAME_MS the frame goes no further (only
        // dynamic resolution asked for the stamps).
        if (!frametime_on()) continue;
        if (s.done.size() >= BACKLOG) {
            s.done.pop_front();
            g_unwritten.fetch_add(1, std::memory_order_relaxed);
        }
        s.done.push_back(d);
        s.window.push_back(d);
    }
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

int32_t vicious_gpu_frametime_on(void) { return frametime_on() ? 1 : 0; }

// The frame CSV's columns this adds, after all before.
const char* vicious_gpu_frametime_header(void) {
    return ",card_frame_ms,card_busy_ms,card_idle_ms,card_gap_ms,card_compute_ms,card_lists,card_frame_lag";
}

// Each present (the host's `frame`): the long-frame lines.
void vicious_gpu_frametime_present(uint64_t interval_us, const uint64_t sums[4]) {
    frametime_present(interval_us, sums);
}

int32_t vicious_gpu_frametime_columns(float out[7]) {
    if (!frametime_on()) return 0;
    std::optional<Done> d;
    {
        std::lock_guard hold(g_lock);
        if (!g_state.done.empty()) {
            d = g_state.done.front();
            g_state.done.pop_front();
        }
    }
    if (!d) {
        for (int i = 0; i < 7; i++) out[i] = NAN;
        return 1;
    }
    uint64_t now = frame_now();
    float values[7] = {d->span, d->busy, d->span - d->busy, d->gap, d->compute, float(d->lists),
                       float(now > d->frame ? now - d->frame : 0)};
    std::copy(values, values + 7, out);
    return 1;
}

}  // extern "C"
