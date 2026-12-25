// The submit path's zones in the profiler (builds that are its client,
// VICIOUS_TRACY; nothing otherwise): the title's queue calls and present,
// the frame event wait, the layer's places around a submission (enter), the
// stages of a submission one after another inside it (submission, to), and
// the waits and host calls inside those (within).
//
// A place entered is a zone until it is left; a stage is a zone from its
// `to` until the next one or the end of the place it is in. A place entered
// inside a stage is a zone inside the stage's, its own stages end with it,
// and the stage goes on after it: zones end in the order they began.
// A reader of the trace finds the frames by "the title's present".
#include "bridge/gpucommands.h"

#include <array>
#include <atomic>
#include <chrono>
#include <format>
#include <string>
#include <string_view>

#include "gpu/common.h"

#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

namespace {

#ifdef VICIOUS_TRACY

// The order of vicious_gpu_zone_place (gpucommands.h).
const vicious_tracy_location_t PLACES[] = {
    {"submit: the submission lock", "submit", __FILE__, __LINE__, 0},
    {"submit: plan_card_order", "submit", __FILE__, __LINE__, 0},
    {"submit: late_blocked", "submit", __FILE__, __LINE__, 0},
    {"submit: sweep", "submit", __FILE__, __LINE__, 0},
    {"submit: make_waiting", "submit", __FILE__, __LINE__, 0},
    {"submit: the write-watch asking", "submit", __FILE__, __LINE__, 0},
    {"submit: steps (copies, refreshes, fills)", "submit", __FILE__, __LINE__, 0},
    {"submit: preludes", "submit", __FILE__, __LINE__, 0},
    {"submit: flushes", "submit", __FILE__, __LINE__, 0},
    {"submit: snapshots", "submit", __FILE__, __LINE__, 0},
    {"submit: pieces_send", "submit", __FILE__, __LINE__, 0},
    {"submit: texture_send", "submit", __FILE__, __LINE__, 0},
    {"submit: small_send", "submit", __FILE__, __LINE__, 0},
    {"submit: card_before", "submit", __FILE__, __LINE__, 0},
    {"submit: execute and signal", "submit", __FILE__, __LINE__, 0},
    {"submit: after the send", "submit", __FILE__, __LINE__, 0},
    {"submit: waited-for submission", "submit", __FILE__, __LINE__, 0},
    {"the title's ExecuteCommandLists", "queue", __FILE__, __LINE__, 0},
    {"execute_late: join the line", "execute_late", __FILE__, __LINE__, 0},
    {"execute_late: the wait under 256 lists", "execute_late", __FILE__, __LINE__, 0},
    {"land: lists reset", "land", __FILE__, __LINE__, 0},
    {"release_held", "release_held", __FILE__, __LINE__, 0},
    {"the title's present", "present", __FILE__, __LINE__, 0},
    {"the title's queue Signal", "signal", __FILE__, __LINE__, 0},
    {"the title's queue Wait", "wait", __FILE__, __LINE__, 0},
    {"frame event wait", "frame wait", __FILE__, __LINE__, 0},
};
constexpr uint32_t PLACE_COUNT = sizeof(PLACES) / sizeof(PLACES[0]);
static_assert(PLACE_COUNT == VICIOUS_GPU_ZONE_PLACES);

const vicious_tracy_location_t KINDS[] = {
    {"wait: landings or the card", "wait", __FILE__, __LINE__, 0},
    {"wait: the submission lock", "wait", __FILE__, __LINE__, 0},
    {"host call", "host", __FILE__, __LINE__, 0},
};
constexpr uint32_t KIND_COUNT = sizeof(KINDS) / sizeof(KINDS[0]);

const vicious_tracy_location_t SUBMISSION = {"submission", "submit", __FILE__, __LINE__, 0};

vicious_gpu_zone open_at(const vicious_tracy_location_t* at) {
    vicious_gpu_zone z{};
    if (!vicious_tracy_connected()) return z;
    const vicious_tracy_zone_t t = vicious_tracy_zone_begin(at);
    z.id = t.id;
    z.active = t.active;
    z.connection = t.connection;
    z.open = 1;
    return z;
}

vicious_gpu_zone of(uint32_t place) { return place < PLACE_COUNT ? open_at(&PLACES[place]) : vicious_gpu_zone{}; }

void close(vicious_gpu_zone& z) {
    if (z.open == 0) return;
    vicious_tracy_zone_end(vicious_tracy_zone_t{z.id, z.active, z.connection});
    z = vicious_gpu_zone{};
}

// The zone of the stage this thread is in.
thread_local vicious_gpu_zone STAGE{};

#endif

}  // namespace

// ---- the submit times ----
//
// `VICIOUS_SUBMIT_TIMES=1` (always in diagnostics builds): each thread's
// time by the place or stage it is in (a place entered inside another takes
// the time until it ends, then the other goes on), threads added up, and the
// title submissions sent ahead by their host lists; a line of each every
// 5 s at a present, ms a frame. No profiler needed. Each stretch of
// LONG_US or more in one place without a break is said at once (the waits of
// the title's own frame event and the lander's work aside), LONG_MOST a run:
// what holds a late frame.

namespace {

using vicious::gpu::Level;

constexpr std::string_view TIMES_TARGET = "vicious_gpu::submittimes";

// The places (VICIOUS_GPU_ZONE_PLACES, in their order) as the line names
// them; past them, the parts of places the line splits off.
constexpr std::array<std::string_view, 33> PLACE_NAMES = {
    "the lock",          "the plan",           "blocked",          "the sweep",
    "begin",             "one asking",         "steps",            "preludes",
    "the batch flushed", "snapshots",          "pieces sent",      "textures sent",
    "taken buffers, the fed heap and tile mappings sent", "card copies, the signal and the queues' lists",
    "execute",           "after",              "sync",             "queue",
    "join",              "most",               "land",             "release",
    "present",           "signal",             "wait",             "frame wait",
    "buffer objects and barrier counts", "the buffer objects' check",
    "late textures read", "textures made", "texture slots", "waited slots", "freed slots",
};
static_assert(VICIOUS_GPU_ZONE_PLACES + 7 == PLACE_NAMES.size());
// The line's order: each part right after the place it splits.
constexpr std::array<uint8_t, 33> PLACE_ORDER = {0,  1,  2,  3,  4,  31, 32, 5,  6,  7,  8,  9,  10, 11, 28, 29, 30, 26, 27,
                                                 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25};

std::array<std::atomic<uint64_t>, PLACE_NAMES.size()> PLACE_US{};
std::atomic<uint64_t> SUBMISSIONS{0};
// Presents since the last lines.
std::atomic<uint64_t> PRESENTS{0};
// Title submissions sent ahead by host lists (up to 4, 16, 64, more): how
// many and their microseconds; then the longest one's and its lists.
std::array<std::atomic<uint64_t>, 10> SIZES{};

struct Clock {
    bool on = false;
    uint32_t place = 0;
    uint64_t at = 0;
};
thread_local Clock CLOCK;
constexpr uint64_t LONG_US = 12'000;
constexpr uint32_t LONG_MOST = 600;
constexpr uint32_t LAND = 20, FRAME_WAIT = 25;
std::atomic<uint32_t> LONG_SAID{0};
// The submissions this thread is inside.
thread_local uint32_t SUBMISSION_DEPTH = 0;

bool times() {
#ifdef VICIOUS_DIAGNOSTICS
    return true;
#else
    static const bool ON = [] {
        std::string v = vicious::gpu::env("VICIOUS_SUBMIT_TIMES");
        std::erase_if(v, [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; });
        const bool on = !v.empty() && v != "0";
        if (on)
            vicious::gpu::logf(Level::Info, TIMES_TARGET,
                               "submit times (VICIOUS_SUBMIT_TIMES=1): the submit path's time by place, a line every "
                               "5 s");
        return on;
    }();
    return ON;
#endif
}

uint64_t now_us() {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

// The time since this thread's last mark goes to the place it was in; it is
// in `place` from now (none: off).
void mark(bool on, uint32_t place) {
    const uint64_t now = now_us();
    const Clock was = CLOCK;
    if (was.on && was.place < PLACE_US.size())
        PLACE_US[was.place].fetch_add(now - was.at, std::memory_order_relaxed);
    CLOCK = on ? Clock{true, place, now} : Clock{};
    if (was.on && now - was.at >= LONG_US && was.place < PLACE_NAMES.size() && was.place != LAND &&
        was.place != FRAME_WAIT && !vicious::gpu::env("VICIOUS_SUBMIT_TIMES").empty() &&
        LONG_SAID.fetch_add(1, std::memory_order_relaxed) < LONG_MOST)
        vicious::gpu::logf(Level::Info, TIMES_TARGET,
                           "a long stretch on the submit path (VICIOUS_SUBMIT_TIMES): {:.1f} ms in \"{}\"",
                           double(now - was.at) / 1000.0, PLACE_NAMES[was.place]);
}

// The lines, every 5 s, at a present.
void lines_due() {
    static std::atomic<uint64_t> LAST_US{0};
    const uint64_t now = now_us();
    uint64_t last = LAST_US.load(std::memory_order_relaxed);
    if (last == 0) {
        LAST_US.compare_exchange_strong(last, now, std::memory_order_relaxed);
        PRESENTS.store(0, std::memory_order_relaxed);
        return;
    }
    if (now - last < 5'000'000 || !LAST_US.compare_exchange_strong(last, now, std::memory_order_relaxed)) return;
    const double frames = double(std::max<uint64_t>(1, PRESENTS.exchange(0, std::memory_order_relaxed)));
    const uint64_t submissions = SUBMISSIONS.exchange(0, std::memory_order_relaxed);
    std::array<uint64_t, PLACE_NAMES.size()> us{};
    uint64_t all = 0;
    for (size_t i = 0; i < us.size(); i++) {
        us[i] = PLACE_US[i].exchange(0, std::memory_order_relaxed);
        all += us[i];
    }
    std::string said;
    for (const uint8_t i : PLACE_ORDER) {
        if (us[i] == 0) continue;
        if (!said.empty()) said += ", ";
        said += std::format("{} {:.2f}", PLACE_NAMES[i], double(us[i]) / 1000.0 / frames);
    }
#ifdef VICIOUS_DIAGNOSTICS
    const Level level = vicious::gpu::env("VICIOUS_SUBMIT_TIMES").empty() ? Level::Debug : Level::Info;
#else
    const Level level = Level::Info;
#endif
    vicious::gpu::logf(level, TIMES_TARGET,
                       "the submit path's time by place per frame (VICIOUS_SUBMIT_TIMES), threads added up (land is "
                       "the lander's, frame wait the title's): {:.1f} submissions; {:.1f} ms: {} (ms)",
                       double(submissions) / frames, double(all) / 1000.0 / frames, said);
    std::array<double, 10> z{};
    for (size_t i = 0; i < z.size(); i++) z[i] = double(SIZES[i].exchange(0, std::memory_order_relaxed));
    if (z[0] + z[2] + z[4] + z[6] == 0) return;
    vicious::gpu::logf(level, TIMES_TARGET,
                       "title submissions sent ahead by host lists (VICIOUS_SUBMIT_TIMES), a frame: up to 4 lists "
                       "{:.1f} ({:.2f} ms), 5-16 {:.1f} ({:.2f} ms), 17-64 {:.1f} ({:.2f} ms), more {:.1f} ({:.2f} "
                       "ms); the longest {:.2f} ms with {} lists",
                       z[0] / frames, z[1] / 1e3 / frames, z[2] / frames, z[3] / 1e3 / frames, z[4] / frames,
                       z[5] / 1e3 / frames, z[6] / frames, z[7] / 1e3 / frames, z[8] / 1e3, uint64_t(z[9]));
}

// A place entered: the one it interrupts kept in `out`.
void timed_enter(uint32_t place, vicious_gpu_zones_opened* out) {
    if (!times()) return;
    out->timed = 1;
    out->was_on = CLOCK.on ? 1 : 0;
    out->was_place = CLOCK.place;
    mark(true, place);
}

}  // namespace

extern "C" {

int32_t vicious_gpu_place_times(void) { return times() ? 1 : 0; }

void vicious_gpu_place_frame(void) {
    if (!times()) return;
    PRESENTS.fetch_add(1, std::memory_order_relaxed);
    lines_due();
}

void vicious_gpu_place_to(uint32_t place) {
    if (CLOCK.on) mark(true, place);
}

void vicious_gpu_place_sized(size_t lists, uint64_t us) {
    if (!times()) return;
    const size_t bucket = lists <= 4 ? 0 : lists <= 16 ? 1 : lists <= 64 ? 2 : 3;
    SIZES[2 * bucket].fetch_add(1, std::memory_order_relaxed);
    SIZES[2 * bucket + 1].fetch_add(us, std::memory_order_relaxed);
    if (SIZES[8].load(std::memory_order_relaxed) < us) {
        SIZES[8].store(us, std::memory_order_relaxed);
        SIZES[9].store(lists, std::memory_order_relaxed);
    }
}

void vicious_gpu_zones_enter(uint32_t place, vicious_gpu_zones_opened* out) {
    *out = vicious_gpu_zones_opened{};
    timed_enter(place, out);
#ifdef VICIOUS_TRACY
    out->zone = of(place);
    out->outer = STAGE;
    STAGE = vicious_gpu_zone{};
#else
    (void)place;
#endif
}

void vicious_gpu_zones_submission(vicious_gpu_zones_opened* out) {
    *out = vicious_gpu_zones_opened{};
    // Its first stage is the lock.
    timed_enter(0, out);
    if (out->timed) out->first_submission = SUBMISSION_DEPTH++ == 0 ? 1 : 2;
#ifdef VICIOUS_TRACY
    out->zone = open_at(&SUBMISSION);
    out->outer = STAGE;
    STAGE = of(0);  // its first stage is the lock
#endif
}

void vicious_gpu_zones_leave(vicious_gpu_zones_opened* opened) {
    if (opened->timed) {
        // The place it interrupted goes on.
        mark(opened->was_on != 0, opened->was_place);
        opened->timed = 0;
        if (opened->first_submission != 0 && SUBMISSION_DEPTH > 0) SUBMISSION_DEPTH -= 1;
        if (opened->first_submission == 1) SUBMISSIONS.fetch_add(1, std::memory_order_relaxed);
    }
#ifdef VICIOUS_TRACY
    // Its last stage, then itself, then the stage it interrupted goes on:
    // zones end in the order they began.
    close(STAGE);
    close(opened->zone);
    STAGE = opened->outer;
    opened->outer = vicious_gpu_zone{};
#else
    (void)opened;
#endif
}

void vicious_gpu_zones_to(uint32_t place) {
    if (CLOCK.on) mark(true, place);
#ifdef VICIOUS_TRACY
    close(STAGE);
    STAGE = of(place);
#else
    (void)place;
#endif
}

vicious_gpu_zone vicious_gpu_zones_within(uint32_t kind) {
#ifdef VICIOUS_TRACY
    return kind < KIND_COUNT ? open_at(&KINDS[kind]) : vicious_gpu_zone{};
#else
    (void)kind;
    return vicious_gpu_zone{};
#endif
}

void vicious_gpu_zones_within_end(vicious_gpu_zone* zone) {
#ifdef VICIOUS_TRACY
    close(*zone);
#else
    (void)zone;
#endif
}

}  // extern "C"
