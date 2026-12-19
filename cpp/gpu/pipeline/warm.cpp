// VICIOUS_WARM: what the warm at the menu makes. The "used" set is the
// drawn list, drawn-pipelines.txt (keep, make.cpp), and the rest is made
// later, outside the world.
//
// - unset / 0: every listed and created pipeline is queued.
// - report: nothing changes; the pipelines `used` would leave out of the
//   warm are marked and counted, and the drawn list is kept and written (as
//   VICIOUS_KEEP_DRAWN=report does).
// - used: the warm queues every compute pipeline and the graphics pipelines
//   (quad mask variants by their own key) the drawn list names; the others
//   are deferred and made later by the ordinary makers, only:
//   - outside the world (Phase::Menu: the title's draws under WORLD_DRAWS a
//     frame for OUT_OF_WORLD_S seconds running, a menu, pause or loading
//     screen, frames stalled), VICIOUS_WARM_LATER (default half the makers)
//     handed at a time while the makers' queue is empty, no title thread
//     waits and the title is not building its render phases;
//   - in the world only by VICIOUS_WARM_LATER_IN_PLAY=<n per second>
//     (default 0: never).
//   Flight Z8 (6 Dec) handed them over in play two at a time: worst 1% of
//   frames 51.8 against 47.7 ms, 15 ms+ frame jumps 45.7 against 30.4 a
//   minute; hence the phases.
//   The deferred ones are handed most likely first: state siblings of a
//   drawn pipeline (same shaders), then those sharing its pixel shader, then
//   its geometry shaders, then the rest. A draw asking for a deferred one
//   not made yet makes it at once (the urgent threads under
//   VICIOUS_FIRST_DRAW=verify, else the asking thread): counted by phase.
// - used_only: as `used`, and the deferred ones are left to their first
//   draw.
//
// With no drawn list yet `used` and `used_only` warm everything and say so.
// Deferred ones made later are released after their making
// (Pending::make_host: blob on disk).
#include "gpu/pipeline/shared.h"

#include "bridge/gpudraw.h"

#include <deque>
#include <numeric>

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::make::warm";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

enum class Mode { Off, Report, Used, UsedOnly };

const char* mode_name(Mode m) {
    switch (m) {
        case Mode::Off: return "Off";
        case Mode::Report: return "Report";
        case Mode::Used: return "Used";
        default: return "UsedOnly";
    }
}

std::optional<uint64_t> env_u64(const char* name) {
    if (!env_set(name)) return std::nullopt;
    return parse_u64(trim(env(name)));
}

// VICIOUS_WARM_LATER: handed at once outside the world (default half the makers).
uint64_t later() {
    static const std::optional<uint64_t> n = [] {
        auto v = env_u64("VICIOUS_WARM_LATER");
        if (v) v = std::min<uint64_t>(*v, 32);
        return v;
    }();
    return n ? *n : std::max<uint64_t>(WORKERS.load(RELAXED) / 2, 2);
}

// VICIOUS_WARM_LATER_IN_PLAY: handed per second in the world (default 0).
uint64_t in_play_rate() {
    static const uint64_t n = [] {
        const auto v = env_u64("VICIOUS_WARM_LATER_IN_PLAY");
        return v ? std::min<uint64_t>(*v, 100) : 0;
    }();
    return n;
}

Mode mode() {
    static const Mode m = [] {
        Mode asked = Mode::Off;
        if (env_set("VICIOUS_WARM")) {
            const std::string value(trim(env("VICIOUS_WARM")));
            if (value.empty() || value == "0") {
                asked = Mode::Off;
            } else if (value == "report") {
                asked = Mode::Report;
            } else if (value == "used") {
                asked = Mode::Used;
            } else if (value == "used_only") {
                asked = Mode::UsedOnly;
            } else {
                logf(Level::Warn, TARGET, "warm: VICIOUS_WARM={} is none of report, used and used_only; off", value);
            }
        }
        if (asked == Mode::Off) return Mode::Off;
        const size_t drawn = keep_drawn_listed();
        Mode v = asked;
        if (drawn == 0 && (asked == Mode::Used || asked == Mode::UsedOnly)) {
            logf(Level::Warn, TARGET,
                 "warm (VICIOUS_WARM): no drawn list from earlier runs (drawn-pipelines.txt empty or missing); this start "
                 "warms every listed pipeline as today and writes the list (report) asked={}",
                 mode_name(asked));
            v = Mode::Report;
        }
        const char* text = v == Mode::Report ? "report: what used would leave out of the warm is counted, nothing changes"
                           : v == Mode::Used
                               ? "compute and drawn pipelines warmed first; the rest made outside the world (menus, "
                                 "pauses, loading), in the world only at VICIOUS_WARM_LATER_IN_PLAY"
                               : "compute and drawn pipelines warmed, the rest made at their first draw";
        logf(Level::Info, TARGET,
             "warm (VICIOUS_WARM): {} mode={} drawn_listed={} later_at_once_outside_world={} later_in_play_per_s={}", text,
             mode_name(v), drawn, later(), in_play_rate());
        return v;
    }();
    return m;
}

// ---- phases ----

// Where the title is, for the later makes and the counts.
enum class Phase : uint8_t {
    // The menu's hold at the start, which no longer exists (the title is
    // never held for pipelines); kept for the counts' layout.
    Start = 0,
    // Out of the world: a menu, pause or loading screen, the render phases
    // being built, or frames stalled.
    Menu = 1,
    // The world drawn.
    Play = 2,
};

constexpr const char* PHASES[3] = {"start", "menu_loading", "play"};

// Draws a frame from which the world is taken to be shown, as
// VICIOUS_FIRST_DRAW's arm_by_draws and the drive bench's mark.
constexpr uint64_t WORLD_DRAWS = 500;
// Seconds running under WORLD_DRAWS before the title is taken to be out of
// the world (a second of hitch in the world stays in it).
constexpr uint32_t OUT_OF_WORLD_S = 3;

// The world signal (WorldSampler): in the world or not.
std::atomic<bool> IN_WORLD{false};

std::atomic<uint64_t> PHASE_CHANGES{0};

Phase phase() { return IN_WORLD.load(RELAXED) ? Phase::Play : Phase::Menu; }

// Samples the title's draws a frame once a second (from the later makes'
// thread): in the world at once at a second of WORLD_DRAWS or more a frame;
// out of it after OUT_OF_WORLD_S seconds running under.
struct WorldSampler {
    Clock::time_point at = Clock::now();
    uint64_t frame = frame_now();
    uint64_t drawn = vicious_gpu_draw_drawn();
    uint32_t under = 0;

    void tick() {
        if (Clock::now() - at < std::chrono::seconds(1)) return;
        const uint64_t f = frame_now();
        const uint64_t d = vicious_gpu_draw_drawn();
        const uint64_t frames = f > frame ? f - frame : 0;
        const uint64_t draws = d > drawn ? d - drawn : 0;
        at = Clock::now();
        frame = f;
        drawn = d;
        if (frames > 0 && draws / frames >= WORLD_DRAWS) {
            under = 0;
            if (!IN_WORLD.exchange(true, RELAXED)) PHASE_CHANGES.fetch_add(1, RELAXED);
        } else {
            under += 1;
            if (under >= OUT_OF_WORLD_S && IN_WORLD.exchange(false, RELAXED)) PHASE_CHANGES.fetch_add(1, RELAXED);
        }
    }
};

// ---- counts ----

// Graphics and compute pipelines the warm queued first; deferred (or, in
// report, that would be); listed at the start; handed to the makers by
// phase; made by the makers by phase and their microseconds; asked for by a
// draw before made, by phase, with the microseconds it cost the asking
// threads and the longest.
std::atomic<uint64_t> FIRST_GRAPHICS{0};
std::atomic<uint64_t> FIRST_COMPUTE{0};
std::atomic<uint64_t> DEFERRED{0};
std::atomic<uint64_t> LISTED{0};
std::atomic<uint64_t> HANDED[3]{};
std::atomic<uint64_t> MADE[3]{};
std::atomic<uint64_t> MADE_US[3]{};
std::atomic<uint64_t> ASKED_EARLY[3]{};
std::atomic<uint64_t> ASKED_EARLY_US[3]{};
std::atomic<uint64_t> ASKED_EARLY_MOST_US{0};

uint64_t sum(const std::atomic<uint64_t> (&a)[3]) {
    return a[0].load(RELAXED) + a[1].load(RELAXED) + a[2].load(RELAXED);
}

std::string by_phase(const std::atomic<uint64_t> (&a)[3], bool ms) {
    std::string out;
    for (size_t i = 0; i < 3; i++) {
        if (i) out += ", ";
        const uint64_t n = a[i].load(RELAXED);
        out += ms ? std::format("{} {:.1f}", PHASES[i], double(n) / 1e3) : std::format("{} {}", PHASES[i], n);
    }
    return out;
}

// ---- the deferred, by likelihood ----

// Shader signatures of a pipeline: all its shaders, its geometry stages,
// its pixel stage (0: none).
struct Sig {
    uint64_t full, geometry, pixel;
};

Sig sig_of(const Pending& p) {
    auto fnv = [](uint64_t h, std::string_view s) {
        for (const char b : s) h = (h ^ uint64_t(uint8_t(b))) * 0x00000100000001b3ull;
        return h;
    };
    constexpr uint64_t BASIS = 0xcbf29ce484222325ull;
    const auto& shaders = p.base ? p.base->shaders : p.shaders;
    uint64_t full = BASIS, geometry = BASIS, pixel = 0;
    for (const auto& s : shaders) {
        const std::string_view stage = s->stage;
        full = fnv(fnv(full, stage), s->hash);
        if (stage == "pixel") {
            pixel = fnv(fnv(BASIS, stage), s->hash);
        } else if (stage != "compute") {
            geometry = fnv(fnv(geometry, stage), s->hash);
        }
    }
    return {full, geometry, pixel};
}

// The shader sets of the drawn pipelines (drawn list, and first asks).
struct Drawn {
    std::unordered_set<uint64_t> full, geometry, pixel;
};

std::mutex DRAWN_LOCK;
Drawn DRAWN;

void note_drawn(const Pending& p) {
    const Sig s = sig_of(p);
    std::lock_guard g(DRAWN_LOCK);
    DRAWN.full.insert(s.full);
    DRAWN.geometry.insert(s.geometry);
    if (s.pixel != 0) DRAWN.pixel.insert(s.pixel);
}

// 0 state sibling of a drawn one, 1 shares its pixel shader, 2 its
// geometry, 3 none.
size_t class_of(const Pending& p, const Drawn& d) {
    const Sig s = sig_of(p);
    if (d.full.contains(s.full)) return 0;
    if (s.pixel != 0 && d.pixel.contains(s.pixel)) return 1;
    if (d.geometry.contains(s.geometry)) return 2;
    return 3;
}

// Deferred ones by class at classing (class_of).
std::atomic<uint64_t> CLASSED[4]{};

// The deferred: newly deferred ones (not classed yet), and the classed
// queues, most likely first.
struct Later {
    std::vector<std::shared_ptr<Pending>> fresh;
    std::deque<std::shared_ptr<Pending>> classed[4];

    // Classes the new ones (after the warm, when the drawn set is whole).
    void class_new() {
        if (fresh.empty()) return;
        std::lock_guard g(DRAWN_LOCK);
        for (auto& p : fresh) {
            const size_t c = class_of(*p, DRAWN);
            CLASSED[c].fetch_add(1, RELAXED);
            classed[c].push_back(std::move(p));
        }
        fresh.clear();
    }

    std::shared_ptr<Pending> pop() {
        for (auto& q : classed) {
            if (!q.empty()) {
                auto p = std::move(q.front());
                q.pop_front();
                return p;
            }
        }
        return nullptr;
    }

    size_t left() const {
        size_t n = fresh.size();
        for (const auto& q : classed) n += q.size();
        return n;
    }
};

std::mutex LATER_LOCK;
Later LATER;

size_t later_left() {
    std::lock_guard g(LATER_LOCK);
    return LATER.left();
}

// ---- the hooks ----

// When the warm began (the first creation) and whether it is over.
OnceCell<Clock::time_point> BEGAN;
std::atomic<bool> OVER{false};

// Hands up to `n` deferred ones to the makers in `ph`; how many.
uint64_t hand(uint64_t n, Phase ph) {
    uint64_t handed = 0;
    std::lock_guard g(LATER_LOCK);
    LATER.class_new();
    while (handed < n) {
        auto p = LATER.pop();
        if (!p) break;
        if (p->made.get() || p->warmed.load(RELAXED) || p->queue_state.load(RELAXED) != NOT_QUEUED ||
            pipeline_skipped_shaders(p->shaders) || p->shaders.empty()) {
            continue;
        }
        p->later_phase.store(uint8_t(ph), RELAXED);
        make_start(p, QUEUED);
        HANDED[size_t(ph)].fetch_add(1, RELAXED);
        handed += 1;
    }
    return handed;
}

// The switch's line.
void line(std::string_view at, std::optional<std::pair<double, uint64_t>> warm) {
    const size_t left = later_left();
    static constexpr const char* NAMES[4] = {"state_sibling", "shares_pixel", "shares_geometry", "unrelated"};
    std::string classed;
    for (size_t i = 0; i < 4; i++) {
        if (i) classed += ", ";
        classed += std::format("{} {}", NAMES[i], CLASSED[i].load(RELAXED));
    }
    logf(Level::Info, TARGET,
         "warm (VICIOUS_WARM): queued first, deferred (by likelihood), handed and made later by phase (start, menu or "
         "loading, play; maker ms), deferred asked for by a draw before made by phase (and what it cost the asking "
         "threads); handed play must stay 0 with VICIOUS_WARM_LATER_IN_PLAY unset (made play only the few handed just "
         "before the world came back) at={} mode={} phase={} listed={} drawn_listed={} warmed_first_graphics={} "
         "warmed_first_compute={} deferred={} deferred_by_likelihood={} deferred_left={} handed_by_phase={} "
         "made_by_phase={} maker_ms_by_phase={} asked_before_made={} asked_before_made_by_phase={} "
         "asked_before_made_ms_by_phase={} asked_before_made_longest_ms={:.1f} world_changes={} warm_s={:.1f} "
         "made_in_warm={}",
         debug_str(at), mode_name(mode()), debug_str(PHASES[size_t(phase())]), LISTED.load(RELAXED), keep_drawn_listed(),
         FIRST_GRAPHICS.load(RELAXED), FIRST_COMPUTE.load(RELAXED), DEFERRED.load(RELAXED), classed, left,
         by_phase(HANDED, false), by_phase(MADE, false), by_phase(MADE_US, true), sum(ASKED_EARLY),
         by_phase(ASKED_EARLY, false), by_phase(ASKED_EARLY_US, true),
         double(ASKED_EARLY_MOST_US.load(RELAXED)) / 1e3, PHASE_CHANGES.load(RELAXED), warm ? warm->first : 0.0,
         warm ? warm->second : 0);
}

// Hands the deferred pipelines to the makers outside the world, and in it
// only at VICIOUS_WARM_LATER_IN_PLAY; a line every 60 s while some are left,
// and one when all are handed.
void later_makes() {
    WorldSampler world;
    auto said = Clock::now();
    bool drained_said = false;
    // Hand-outs earned in play (VICIOUS_WARM_LATER_IN_PLAY), in quarters.
    uint64_t tokens = 0;
    const uint64_t rate = in_play_rate();
    for (;;) {
        Sleep(250);
        world.tick();
        const Phase ph = phase();
        if (ph == Phase::Play) tokens = std::min(tokens + rate, 4 * std::max<uint64_t>(rate, 1));
        const bool quiet = make_waiting() == 0 && make_in_wait() == 0 && ph != Phase::Start;
        if (quiet) {
            const uint64_t n = ph == Phase::Play ? tokens / 4 : later();
            const uint64_t handed = n > 0 ? hand(n, ph) : 0;
            if (ph == Phase::Play) tokens -= handed * 4;
            const size_t left = later_left();
            if (left == 0 && !drained_said) {
                drained_said = true;
                line("every deferred pipeline handed to the makers", std::nullopt);
            } else if (left > 0) {
                drained_said = false;
            }
        }
        if (Clock::now() - said >= std::chrono::seconds(60)) {
            said = Clock::now();
            if (later_left() > 0) line("every 60 s while deferred pipelines are left", std::nullopt);
        }
    }
}

}  // namespace

bool warm_records() { return mode() != Mode::Off; }

void warm_began() { BEGAN.get_or_init([] { return Clock::now(); }); }

void warm_listed(size_t n) { LISTED.store(n, RELAXED); }

bool warm_defers(const std::shared_ptr<Pending>& p) {
    const Mode m = mode();
    if (m == Mode::Off) return false;
    const bool compute = p->computes();
    if (compute || keep_on_list(p->key())) {
        if (!compute && !p->deferred.load(RELAXED)) note_drawn(*p);
        if (!BULK_WARM_OVER.load(RELAXED) && p->queue_state.load(RELAXED) == NOT_QUEUED && !p->made.get()) {
            (compute ? FIRST_COMPUTE : FIRST_GRAPHICS).fetch_add(1, RELAXED);
        }
        return false;
    }
    if (!p->deferred.exchange(true, RELAXED)) {
        DEFERRED.fetch_add(1, RELAXED);
        if (m == Mode::Used) {
            std::lock_guard g(LATER_LOCK);
            LATER.fresh.push_back(p);
        }
    }
    return m == Mode::Used || m == Mode::UsedOnly;
}

std::optional<Clock::time_point> warm_ask_began(const Pending& p) {
    if (p.deferred.load(RELAXED) && mode() != Mode::Report && p.asked.load(RELAXED) == UINT64_MAX) {
        // Drawn now: its siblings move up the queue at their classing.
        note_drawn(p);
    }
    if (p.deferred.load(RELAXED) && !p.made.get()) return Clock::now();
    return std::nullopt;
}

void warm_ask_ended(std::optional<Clock::time_point> began) {
    if (!began) return;
    const uint64_t us = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - *began).count());
    const size_t ph = size_t(phase());
    ASKED_EARLY[ph].fetch_add(1, RELAXED);
    ASKED_EARLY_US[ph].fetch_add(us, RELAXED);
    atomic_raise(ASKED_EARLY_MOST_US, us);
}

void warm_made_by_worker(const Pending& p, Clock::duration took) {
    if (!p.deferred.load(RELAXED) || p.later_phase.load(RELAXED) == UINT8_MAX) return;
    const size_t ph = size_t(phase());
    MADE[ph].fetch_add(1, RELAXED);
    MADE_US[ph].fetch_add(uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(took).count()), RELAXED);
}

void warm_warm_over(uint64_t made) {
    if (mode() == Mode::Off || OVER.exchange(true, RELAXED)) return;
    const auto* began = BEGAN.get();
    const double s = began ? std::chrono::duration<double>(Clock::now() - *began).count() : 0.0;
    line("warm over", std::pair<double, uint64_t>{s, made});
    if (mode() == Mode::Used) {
        std::string error;
        if (!spawn_fn("vicious-pipelines-later", later_makes, &error)) {
            logf(Level::Warn, TARGET, "warm (VICIOUS_WARM): no thread for the deferred pipelines; made at their first draw error={}",
                 error);
        }
    }
}

}  // namespace vicious::gpu::pipeline
