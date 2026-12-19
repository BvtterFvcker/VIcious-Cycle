// The burst log's counting, detector and lines (burst.h).
#include "gpu/burst.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <format>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

#include "gpu/common.h"

namespace vicious::gpu::burst {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::burst";
constexpr auto RELAXED = std::memory_order_relaxed;

// Under this many draws a frame is not play (menus, loading, pause).
constexpr uint64_t PLAY_LEAST = 1500;
// Seconds of frames that are not play which make leaving play.
constexpr double AWAY_AFTER = 1.0;
// Seconds back in play left out before frames count again.
constexpr double SETTLE = 3.0;
// Seconds of light frames the reference is taken from.
constexpr double WINDOW = 150.0;
// Light frames are sampled for the reference at most this often (s).
constexpr double SAMPLE_EVERY = 0.03;
// Samples needed before the reference is taken (about 10 s of play).
constexpr size_t WARMUP_SAMPLES = 300;
// The reference is this percentile of the samples.
constexpr double PERCENTILE = 0.2;
// Seconds between the reference's updates.
constexpr double REFERENCE_EVERY = 1.0;
// Seconds of play frames the reference's floor is looked at over.
constexpr double FLOOR_WINDOW = 600.0;
// Play frames are sampled for the floor at most this often (s).
constexpr double FLOOR_SAMPLE_EVERY = 0.1;
// The share of the floor's window heavy that sets the floor, and the share
// under which it is cleared.
constexpr double FLOOR_HEAVY = 0.8;
constexpr double FLOOR_CLEAR = 0.5;
// Heavy starts after ENTER_HOLD s over ENTER times the reference...
constexpr double ENTER = 1.4;
constexpr double ENTER_HOLD = 0.5;
// ...and ends after LEAVE_HOLD s under LEAVE times it.
constexpr double LEAVE = 1.2;
constexpr double LEAVE_HOLD = 1.0;
// The averages' weight of each new light frame (about 200 frames' memory).
constexpr double ALPHA = 0.005;
// Seconds between lines while heavy lasts, and between the summaries.
constexpr double LINE_EVERY = 2.0;
constexpr double SUMMARY_EVERY = 60.0;
// Pipelines-and-targets in a heavy line.
constexpr size_t TOP = 12;
// A pipeline-and-targets whose average falls under this is dropped from the
// averages (not drawn in light frames for some 10 s and more).
constexpr double FORGOTTEN = 1e-4;
// A recording thread's map is emptied at a present when it holds more.
constexpr size_t THREAD_KEYS_MOST = 4096;

// The target classes, in the lines' order.
constexpr const char* CLASSES[5] = {"main view G-buffer", "depth prepass", "sun shadow cascades",
                                    "small square shadow maps", "other"};
constexpr size_t NCLASSES = 5;
constexpr size_t G_BUFFER = 0, PREPASS = 1, SUN = 2, SMALL_SHADOWS = 3, OTHER = 4;

using Size = std::pair<uint32_t, uint32_t>;

std::optional<Size> colour(const Shape& s) {
    return s.colour_w || s.colour_h ? std::optional(Size{s.colour_w, s.colour_h}) : std::nullopt;
}
std::optional<Size> depth(const Shape& s) {
    return s.depth_w || s.depth_h ? std::optional(Size{s.depth_w, s.depth_h}) : std::nullopt;
}

// Several colour targets of one size, and a depth target of it if any: the
// main view's G-buffer when that size is the render size.
bool g_buffer_like(const Shape& s) {
    return s.colours >= 2 && colour(s) && (!depth(s) || depth(s) == colour(s));
}

// A key's class, `render` the main view's render size.
size_t class_of(const Shape& s, std::optional<Size> render) {
    if (render && g_buffer_like(s) && colour(s) == render) return G_BUFFER;
    if (s.colours == 0 && depth(s)) {
        const Size d = *depth(s);
        if (d == render) return PREPASS;
        if (d.first == d.second && d.first <= 2048) return SMALL_SHADOWS;
        if (render && d.first != d.second && std::max(d.first, d.second) >= 2048) return SUN;
    }
    return OTHER;
}

struct KeyHash {
    size_t operator()(const std::pair<size_t, uint64_t>& k) const noexcept {
        return size_t((uint64_t(k.first) * 0x9E3779B97F4A7C15ull) ^ k.second);
    }
};
using Key = std::pair<size_t, uint64_t>;
struct Count {
    uint32_t n = 0;
    std::shared_ptr<const What> what;
};
using Counts = std::unordered_map<Key, Count, KeyHash>;

// A recording thread's map.
struct Mine {
    std::mutex lock;
    Counts counts;
};

// Every recording thread's map, for the present to add up.
std::mutex& THREADS_LOCK = *new std::mutex();
std::vector<std::shared_ptr<Mine>>& THREADS = *new std::vector<std::shared_ptr<Mine>>();

Mine& mine() {
    thread_local std::shared_ptr<Mine> m = [] {
        auto made = std::make_shared<Mine>();
        std::lock_guard g(THREADS_LOCK);
        THREADS.push_back(made);
        return made;
    }();
    return *m;
}

// What a frame was (Detector::step).
enum class Kind { Ignored, LeftPlay, BackToPlay, Light, Entered, Heavy, Left };
struct Step {
    Kind kind = Kind::Ignored;
    // LeftPlay: the heavy stretch it ended (seconds, most draws), if any.
    std::optional<std::pair<double, uint64_t>> heavy_ended;
    // BackToPlay: seconds away. Entered: seconds light before. Heavy:
    // seconds since it began. Left: its seconds.
    double seconds = 0.0;
    // Light: not over ENTER times the reference (it feeds the averages).
    // Heavy: time for a line.
    bool flag = false;
    // Left: most draws in a frame.
    uint64_t peak = 0;
};

// The summary's counts.
struct Minute {
    double light = 0, heavy = 0, away = 0;
    uint32_t stretches = 0, spikes = 0;
};

struct Heavy {
    double start = 0;
    std::optional<double> calm;
    uint64_t peak = 0;
};

uint32_t at_percentile(std::vector<uint32_t> v) {
    const size_t at = size_t(std::llround(double(v.size() - 1) * PERCENTILE));
    std::nth_element(v.begin(), v.begin() + ptrdiff_t(at), v.end());
    return v[at];
}

// The light and heavy states (the time is given).
struct Detector {
    std::deque<std::pair<double, uint32_t>> samples;
    double sampled = -1e300;
    double reference_ = 0.0, referenced = 0.0;
    struct Play {
        double at;
        uint32_t draws;
        bool heavy;
    };
    std::deque<Play> play;
    double play_sampled = -1e300;
    double floor = 0.0, floored = 0.0;
    bool away = true;
    double away_since = 0.0, last_play = 0.0, settle_until = 0.0;
    std::optional<Heavy> heavy;
    std::optional<std::pair<double, uint64_t>> over;
    double light_since = 0.0, said = 0.0;
    std::optional<double> previous;
    Minute minute;
    double minute_start = 0.0;

    double reference() const { return std::max(reference_, floor); }

    void sample_play(uint64_t draws, double now) {
        if (now - play_sampled < FLOOR_SAMPLE_EVERY) return;
        play_sampled = now;
        play.push_back(Play{now, uint32_t(std::min<uint64_t>(draws, UINT32_MAX)), heavy.has_value()});
        while (!play.empty() && play.front().at < now - FLOOR_WINDOW) play.pop_front();
        // Only a window three quarters sampled is looked at, once a
        // reference period.
        const size_t full = size_t(FLOOR_WINDOW / FLOOR_SAMPLE_EVERY * 0.75);
        if (play.size() < full || now - floored < REFERENCE_EVERY) return;
        floored = now;
        size_t heavies = 0;
        for (const Play& p : play) heavies += p.heavy ? 1 : 0;
        const double share = double(heavies) / double(play.size());
        if (share >= FLOOR_HEAVY) {
            std::vector<uint32_t> d;
            d.reserve(play.size());
            for (const Play& p : play) d.push_back(p.draws);
            floor = double(at_percentile(std::move(d)));
        } else if (share < FLOOR_CLEAR) {
            floor = 0.0;
        }
    }

    void sample(uint64_t draws, double now) {
        if (now - sampled < SAMPLE_EVERY) return;
        sampled = now;
        samples.emplace_back(now, uint32_t(std::min<uint64_t>(draws, UINT32_MAX)));
        while (!samples.empty() && samples.front().first < now - WINDOW) samples.pop_front();
        // Too few samples: the reference stays as it was.
        if (samples.size() < WARMUP_SAMPLES || (reference_ > 0.0 && now - referenced < REFERENCE_EVERY)) return;
        std::vector<uint32_t> d;
        d.reserve(samples.size());
        for (const auto& s : samples) d.push_back(s.second);
        reference_ = double(at_percentile(std::move(d)));
        referenced = now;
    }

    Step step(uint64_t draws, double now) {
        const double dt = previous ? std::clamp(now - *previous, 0.0, 1.0) : 0.0;
        previous = now;
        if (draws < PLAY_LEAST) {
            minute.away += dt;
            if (!away && now - last_play >= AWAY_AFTER) {
                away = true;
                away_since = last_play;
                over.reset();
                Step s{Kind::LeftPlay};
                if (heavy) s.heavy_ended = std::pair{last_play - heavy->start, heavy->peak};
                heavy.reset();
                return s;
            }
            return Step{};
        }
        last_play = now;
        if (away) {
            away = false;
            minute.away += dt;
            settle_until = now + SETTLE;
            light_since = settle_until;
            Step s{Kind::BackToPlay};
            s.seconds = now - away_since;
            return s;
        }
        if (now < settle_until) {
            minute.away += dt;
            return Step{};
        }
        sample_play(draws, now);
        const double n = double(draws), r = reference();
        if (heavy) {
            minute.heavy += dt;
            if (n < LEAVE * r) {
                if (!heavy->calm) heavy->calm = now;
                const double calm = *heavy->calm;
                if (now - calm >= LEAVE_HOLD) {
                    Step s{Kind::Left};
                    s.seconds = calm - heavy->start;
                    s.peak = heavy->peak;
                    heavy.reset();
                    light_since = calm;
                    // The calm second was light.
                    const double back = std::min(now - calm, minute.heavy);
                    minute.heavy -= back;
                    minute.light += back;
                    return s;
                }
            } else {
                heavy->calm.reset();
                heavy->peak = std::max(heavy->peak, draws);
            }
            Step s{Kind::Heavy};
            s.flag = now - said >= LINE_EVERY;
            if (s.flag) said = now;
            s.seconds = now - heavy->start;
            return s;
        }
        minute.light += dt;
        if (r > 0.0 && n > ENTER * r) {
            if (!over) over = std::pair{now, draws};
            over->second = std::max(over->second, draws);
            const auto [start, peak] = *over;
            if (now - start >= ENTER_HOLD) {
                over.reset();
                heavy = Heavy{start, std::nullopt, peak};
                // The run over was heavy.
                const double moved = std::min(now - start, minute.light);
                minute.light -= moved;
                minute.heavy += moved;
                minute.stretches += 1;
                said = now;
                Step s{Kind::Entered};
                s.seconds = start - light_since;
                return s;
            }
            return Step{Kind::Light};
        }
        if (over) {
            over.reset();
            minute.spikes += 1;
        }
        sample(draws, now);
        Step s{Kind::Light};
        s.flag = true;
        return s;
    }

    // The summary's counts and their seconds when it is time for one with
    // play in it (then they start again).
    std::optional<std::pair<double, Minute>> take_minute(double now) {
        if (now - minute_start < SUMMARY_EVERY) return std::nullopt;
        const double seconds = now - minute_start;
        minute_start = now;
        const Minute m = std::exchange(minute, Minute{});
        if (m.light + m.heavy <= 0.0) return std::nullopt;
        return std::pair{seconds, m};
    }
};

// What the present keeps between frames.
struct Global {
    Detector detector;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    // Each key's average draws a light frame, with its words.
    std::unordered_map<Key, std::pair<double, std::shared_ptr<const What>>, KeyHash> averages;
    // Each class's average draws a light frame, and the light frames that fed
    // the averages.
    std::array<double, NCLASSES> class_averages{};
    uint64_t fed = 0;
    // The main view's render size: the size the most G-buffer-like draws
    // went to in the last play frame that had any.
    std::optional<Size> render;
    // The summary's draws by class and frames, light [0] and heavy [1].
    std::array<std::array<uint64_t, NCLASSES>, 2> minute_draws{};
    std::array<uint64_t, 2> minute_frames{};
    // This frame's draws by key.
    Counts frame;
};

std::mutex& GLOBAL_LOCK = *new std::mutex();
Global* GLOBAL = nullptr;
// Set while a present adds up (a second present thread waits for nothing).
std::atomic<bool> BUSY{false};

void line(const std::string& text) { logf(Level::Info, TARGET, "{}", text); }

// The size the frame's G-buffer-like draws went to most, if any.
std::optional<Size> render_size(const Counts& frame) {
    std::vector<std::pair<Size, uint64_t>> sizes;
    for (const auto& [_, e] : frame) {
        if (!g_buffer_like(e.what->shape)) continue;
        const Size s = *colour(e.what->shape);
        auto f = std::find_if(sizes.begin(), sizes.end(), [&](const auto& x) { return x.first == s; });
        if (f != sizes.end())
            f->second += e.n;
        else
            sizes.emplace_back(s, e.n);
    }
    if (sizes.empty()) return std::nullopt;
    return std::max_element(sizes.begin(), sizes.end(), [](const auto& a, const auto& b) { return a.second < b.second; })
        ->first;
}

struct Ranked {
    uint32_t n;
    std::optional<double> average;
    const What* what;
};

std::vector<Ranked> ranked(const Global& g) {
    std::vector<Ranked> all;
    all.reserve(g.frame.size());
    for (const auto& [k, e] : g.frame) {
        auto a = g.averages.find(k);
        all.push_back(Ranked{e.n, a != g.averages.end() ? std::optional(a->second.first) : std::nullopt, e.what.get()});
    }
    std::stable_sort(all.begin(), all.end(), [](const Ranked& a, const Ranked& b) {
        return double(a.n) - a.average.value_or(0.0) > double(b.n) - b.average.value_or(0.0);
    });
    return all;
}

void heavy_line(const Global& g, const std::string& when, uint64_t draws, double reference,
                const std::array<uint64_t, NCLASSES>& classes) {
    const std::vector<Ranked> all = ranked(g);
    size_t news = 0;
    uint64_t new_draws = 0;
    for (const Ranked& r : all)
        if (!r.average) {
            news += 1;
            new_draws += r.n;
        }
    std::string by_class;
    for (size_t c = 0; c < NCLASSES; ++c)
        by_class += std::format("{}{} {:.0f} -> {}", c ? ", " : "", CLASSES[c], g.class_averages[c], classes[c]);
    std::string top;
    for (size_t i = 0; i < all.size() && i < TOP; ++i) {
        const Ranked& r = all[i];
        if (i) top += "; ";
        top += r.average ? std::format("{} (light average {:.1f}) {} -> {}", r.n, *r.average, r.what->program,
                                       r.what->targets)
                         : std::format("{} (new) {} -> {}", r.n, r.what->program, r.what->targets);
    }
    line(std::format("{}: {} draws this frame against a light reference of {:.0f} (x{:.2f}); by target, light average "
                     "-> now: {}; {} pipelines-and-targets drawn, {} of them not drawn in light frames lately ({} "
                     "draws); the most above their light average: {}",
                     when, draws, reference, double(draws) / std::max(reference, 1.0), by_class, all.size(), news,
                     new_draws, top));
}

void summary_line(const Global& g, double seconds, const Minute& m, double reference) {
    const double play = std::max(m.light + m.heavy, 1e-9);
    const auto per_frame = [&](size_t state) {
        std::string s;
        for (size_t c = 0; c < NCLASSES; ++c) {
            if (c) s += ", ";
            s += g.minute_frames[state] == 0
                     ? std::format("{} -", CLASSES[c])
                     : std::format("{} {:.0f}", CLASSES[c],
                                   double(g.minute_draws[state][c]) / double(g.minute_frames[state]));
        }
        return s;
    };
    line(std::format("the last {:.0f} s: light {:.1f} s ({:.0f}% of play), heavy {:.1f} s ({:.0f}%), out of play {:.1f} "
                     "s; {} heavy stretches began, {} spikes (over {} times the reference for under {} s); light "
                     "reference {:.0f} draws; render size {}; draws a frame by target, light: {}; heavy: {}",
                     seconds, m.light, m.light / play * 100.0, m.heavy, m.heavy / play * 100.0, m.away, m.stretches,
                     m.spikes, ENTER, ENTER_HOLD, reference,
                     g.render ? std::format("{}x{}", g.render->first, g.render->second) : std::string("not seen"),
                     per_frame(0), per_frame(1)));
}

}  // namespace

bool on() {
    static const bool ON = [] {
        std::string v = env("VICIOUS_BURST_LOG");
        std::erase_if(v, [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; });
        const bool on = v == "1" || v == "on";
        if (on)
            logf(Level::Info, TARGET,
                 "VICIOUS_BURST_LOG=1: draws counted by pipeline and targets; frames under {} draws are not play; "
                 "heavy after {} s over {} times the light reference (the {:.0f}th percentile of light frames over {} "
                 "s), light again after {} s under {} times it; a line at each change, every {} s while heavy, and a "
                 "summary every {} s",
                 PLAY_LEAST, ENTER_HOLD, ENTER, PERCENTILE * 100.0, WINDOW, LEAVE_HOLD, LEAVE, LINE_EVERY,
                 SUMMARY_EVERY);
        return on;
    }();
    return ON;
}

bool drawn_known(size_t pipeline, uint64_t key) {
    Mine& m = mine();
    std::lock_guard g(m.lock);
    auto e = m.counts.find(Key{pipeline, key});
    if (e == m.counts.end()) return false;
    e->second.n += 1;
    return true;
}

void drawn_new(size_t pipeline, uint64_t key, What what) {
    Mine& m = mine();
    std::lock_guard g(m.lock);
    Count& c = m.counts[Key{pipeline, key}];
    if (!c.what) c.what = std::make_shared<const What>(std::move(what));
    c.n += 1;
}

void frame() {
    if (!on() || BUSY.exchange(true, RELAXED)) return;
    {
        std::lock_guard lock(GLOBAL_LOCK);
        if (!GLOBAL) GLOBAL = new Global();
        Global& g = *GLOBAL;
        g.frame.clear();
        {
            std::lock_guard t(THREADS_LOCK);
            // A thread that ended left only our reference and nothing counted.
            std::erase_if(THREADS, [](const std::shared_ptr<Mine>& m) {
                if (m.use_count() > 1) return false;
                std::lock_guard l(m->lock);
                return m->counts.empty();
            });
            for (const auto& m : THREADS) {
                std::lock_guard l(m->lock);
                for (auto& [k, e] : m->counts) {
                    if (e.n == 0) continue;
                    Count& f = g.frame[k];
                    if (!f.what) f.what = e.what;
                    f.n += e.n;
                    e.n = 0;
                }
                if (m->counts.size() > THREAD_KEYS_MOST) m->counts.clear();
            }
        }
        uint64_t draws = 0;
        for (const auto& [_, e] : g.frame) draws += e.n;
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - g.start).count();
        const Step step = g.detector.step(draws, now);
        const double reference = g.detector.reference();
        // Light [0] or heavy [1] play, for the class totals.
        std::optional<size_t> state;
        if (step.kind == Kind::Light || step.kind == Kind::Left) state = 0;
        if (step.kind == Kind::Entered || step.kind == Kind::Heavy) state = 1;
        std::array<uint64_t, NCLASSES> classes{};
        if (state) {
            if (const auto r = render_size(g.frame)) g.render = r;
            for (const auto& [_, e] : g.frame) classes[class_of(e.what->shape, g.render)] += e.n;
            for (size_t c = 0; c < NCLASSES; ++c) g.minute_draws[*state][c] += classes[c];
            g.minute_frames[*state] += 1;
        }
        switch (step.kind) {
            case Kind::Ignored:
                break;
            case Kind::LeftPlay:
                line(std::format("out of play (under {} draws a frame for {} s: menu, loading or pause){}", PLAY_LEAST,
                                 AWAY_AFTER,
                                 step.heavy_ended ? std::format("; it ends a heavy stretch of {:.1f} s (at most {} "
                                                                "draws a frame)",
                                                                step.heavy_ended->first, step.heavy_ended->second)
                                                  : std::string()));
                break;
            case Kind::BackToPlay:
                line(std::format("in play after {:.1f} s out of it; the next {} s are not counted; light reference "
                                 "{:.0f} draws",
                                 step.seconds, SETTLE, reference));
                break;
            case Kind::Light:
                if (step.flag) {
                    const double alpha = std::max(1.0 / double(g.fed + 1), ALPHA);
                    g.fed += 1;
                    for (auto& [_, a] : g.averages) a.first *= 1.0 - alpha;
                    for (const auto& [k, e] : g.frame) {
                        auto& a = g.averages[k];
                        if (!a.second) a.second = e.what;
                        a.first += alpha * double(e.n);
                    }
                    std::erase_if(g.averages, [](const auto& a) { return a.second.first < FORGOTTEN; });
                    for (size_t c = 0; c < NCLASSES; ++c)
                        g.class_averages[c] += alpha * (double(classes[c]) - g.class_averages[c]);
                }
                break;
            case Kind::Entered:
                heavy_line(g, std::format("heavy draws began after {:.1f} s light", step.seconds), draws, reference,
                           classes);
                break;
            case Kind::Heavy:
                if (step.flag)
                    heavy_line(g, std::format("heavy draws going on ({:.1f} s in)", step.seconds), draws, reference,
                               classes);
                break;
            case Kind::Left:
                line(std::format("heavy draws ended after {:.1f} s heavy, at most {} draws a frame against a light "
                                 "reference of {:.0f}; light again",
                                 step.seconds, step.peak, reference));
                break;
        }
        if (const auto m = g.detector.take_minute(now)) {
            summary_line(g, m->first, m->second, reference);
            g.minute_draws = {};
            g.minute_frames = {};
        }
    }
    BUSY.store(false, RELAXED);
}

}  // namespace vicious::gpu::burst
