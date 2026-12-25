// Pipelines made at a first draw in play.
//
// In play no title thread makes a pipeline. Four threads of ours,
// vicious-pipelines-urgent-N (normal priority, on every core), take only the pipelines asked for (MakeQueue::urgent,
// then requested); a creation in play is handed to them at once and kept
// (Pending::wanted), and a draw whose pipeline is not made waits for them
// (make.cpp's wait_for). For a pipeline the title creates in play the making
// starts at its creation, not at its first draw, so the wait is shorter by the
// time between the two (lead_to_first_draw). Four: a scene's quick cuts ask
// for a burst of new pipelines, each its own, and wait on them in turn.
//
// "In play": from the first return of the title's wait at its render phases
// after the menu's warm is over, or (the title builds its phases once,
// during the warm, so that alone never arms) from the first second after
// the warm averaging 500 or more draws a frame (arm_by_draws).
//
// Counted: makes on title threads (in play: must be zero), waits for a worker
// that had the pipeline, creations in play and their lead to the first draw,
// the urgent threads' makes and what the title waited for them. A line every
// 20 s while counts change and one at the end; a line for each make of 50 ms
// or more, in its parts (blobs_take_parts), with what the other threads were
// doing in the host then.
#include "gpu/pipeline/shared.h"

#include "bridge/gpudraw.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::make::first";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

uint64_t us_of(Clock::duration d) { return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(d).count()); }
uint64_t sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

constexpr size_t URGENT_THREADS = 4;

// The frame play began in, UINT64_MAX before.
std::atomic<uint64_t> IN_PLAY{UINT64_MAX};

bool in_play() { return IN_PLAY.load(RELAXED) != UINT64_MAX; }

// The title's render phases were built (first_phases_built), warm or not.
std::atomic<bool> PHASES_BUILT{false};

// Play begins at this frame, unless it has: whether it does.
bool begin_play(uint64_t frame) {
    uint64_t none = UINT64_MAX;
    return IN_PLAY.compare_exchange_strong(none, frame, RELAXED, RELAXED);
}

// Draws a frame from which the world is taken to be shown (the drive
// bench's own "world reached" mark is 500 a frame over 5 s).
constexpr uint64_t WORLD_DRAWS = 500;

// The second way into play, from first_tick (once a second): the title
// builds its render phases once, during the menu's warm (3 s before the
// warm ends in measured runs), so first_phases_built alone never arms.
// After the warm (or after the phases were built, where there is no warm
// hold), the first second averaging WORLD_DRAWS or more draws a frame
// begins play.
void arm_by_draws(uint64_t frames, uint64_t draws) {
    if (in_play() || frames == 0 || draws / frames < WORLD_DRAWS) return;
    if (!(BULK_WARM_OVER.load(RELAXED) || PHASES_BUILT.load(RELAXED))) return;
    const uint64_t frame = frame_now();
    if (begin_play(frame))
        logf(Level::Info, TARGET,
             "first draw: in play from this frame (warm over and the world drawn: {} or more draws a "
             "frame over a second) frame={} draws_a_frame={}",
             WORLD_DRAWS, frame, draws / frames);
}

// Anything counted (the 20 s line is said when this changed).
std::atomic<uint64_t> EVENTS{0};

// A count, its total (in microseconds) and the longest.
struct Timed {
    std::atomic<uint64_t> v[3]{};
    void add(Clock::duration took) { add_us(us_of(took)); }
    void add_us(uint64_t us) {
        v[0].fetch_add(1, RELAXED);
        v[1].fetch_add(us, RELAXED);
        atomic_raise(v[2], us);
        EVENTS.fetch_add(1, RELAXED);
    }
    std::string text() const {
        return std::format("{} in {:.1f} ms, longest {:.1f} ms", v[0].load(RELAXED), double(v[1].load(RELAXED)) / 1e3,
                           double(v[2].load(RELAXED)) / 1e3);
    }
};

void count(std::atomic<uint64_t>& c) {
    c.fetch_add(1, RELAXED);
    EVENTS.fetch_add(1, RELAXED);
}

// Makes of this length or more get a line of their own.
constexpr auto SLOW = std::chrono::milliseconds(50);

// Creations in play: new to this run, and of a pipeline it had (the list
// named it, or the title created it before).
std::atomic<uint64_t> CREATED_NEW{0};
std::atomic<uint64_t> CREATED_KNOWN{0};
// From a creation in play to the first draw with it; of those, the ones
// made by then.
Timed LEAD;
std::atomic<uint64_t> LEAD_MADE{0};
// Makes on title threads (all, and in play: must be zero) and the lines said
// for those of SLOW or more.
Timed TITLE_MAKES;
Timed TITLE_MAKES_IN_PLAY;
std::atomic<uint64_t> SLOW_LINES{0};
// Waits of a title thread for a worker that had the pipeline (all, in play).
Timed WORKER_WAITS;
Timed WORKER_WAITS_IN_PLAY;
// Urgent threads making now; asked to taken; made; title threads' waits for
// them; pipelines handed to them at a creation, and at a draw.
std::atomic<uint64_t> URGENT_BUSY{0};
Timed URGENT_TAKEN;
Timed URGENT_MADE;
Timed URGENT_WAITS;
std::atomic<uint64_t> URGENT_FROM_CREATION{0};
std::atomic<uint64_t> URGENT_FROM_DRAW{0};

// Its shaders by the title's names (the hash where a container has none).
std::string names(const Pending& p) {
    std::string out;
    for (size_t i = 0; i < p.shaders.size(); i++) {
        if (i) out += " + ";
        const auto name = make_entry_name(*p.shaders[i]);
        out += name ? *name : std::format("{} {}", p.shaders[i]->stage, p.shaders[i]->hash);
    }
    return out;
}

std::string stages(const Pending& p) {
    std::string out;
    for (size_t i = 0; i < p.shaders.size(); i++) {
        if (i) out += '+';
        out += p.shaders[i]->stage;
    }
    return out;
}

std::string ms_text(uint64_t us) { return std::format("{:.1f}", double(us) / 1e3); }

// The line of a make of SLOW or more.
void slow(const Pending& p, const char* by, bool warmed, Clock::duration took, const BlobParts& parts,
          const FirstBefore& before) {
    count(SLOW_LINES);
    const uint64_t took_us = us_of(took);
    const uint64_t accounted = parts.read_us + parts.load_us + parts.compile_us + parts.get_blob_us;
    std::string submitting;
    vicious_gpu_host_submitting_now(
        [](void* ctx, const uint8_t* text, size_t len) {
            static_cast<std::string*>(ctx)->assign(reinterpret_cast<const char*>(text), len);
        },
        &submitting);
    logf(Level::Info, TARGET,
         "first draw: a make of 50 ms or more, in parts (found on disk: blob, no blob, damaged, "
         "refused; read, load from the blob, compile without, GetCachedBlob, other = translation and root signature) "
         "and what the other threads were doing in the host by={} key={} stages={} quad_variant={} "
         "released_after_warm={} on_drawn_list={} created_in_play={} in_play={} frame={} ms={} found={} "
         "refused_code={:#x} no_blob_from_host={} read_ms={} load_ms={} compile_ms={} get_blob_ms={} other_ms={} "
         "blob_kb={} host_creations={} other_creations_running_at_start={} creations_running_at_end={} "
         "workers_making_at_start={} other_title_threads_making_at_start={} other_urgent_making_at_start={} "
         "submitting_at_end={} shaders={}",
         debug_str(by), p.key(), stages(p), p.base != nullptr, warmed, keep_on_list(p.key()),
         p.created_in_play.load(RELAXED) != UINT64_MAX, in_play(), frame_now(), ms_text(took_us),
         debug_str(parts.found), uint32_t(parts.refused), parts.empty_blob, ms_text(parts.read_us),
         ms_text(parts.load_us), ms_text(parts.compile_us), ms_text(parts.get_blob_us), ms_text(sub(took_us, accounted)),
         parts.bytes / 1024, parts.calls, before.creations, blobs_calls_running(), before.workers, before.title,
         before.urgent, submitting, names(p));
}

// An urgent thread: normal priority, on all of the process's processors (only
// the ordinary makers and the blob writers are kept to the slow cores); takes
// only what is asked for (make_next_urgent).
void urgent_thread() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    full_speed_thread();
    for (;;) {
        const auto p = make_next_urgent();
        const uint64_t asked = p->urgent_at.exchange(UINT64_MAX, RELAXED);
        if (asked != UINT64_MAX) URGENT_TAKEN.add_us(sub(now_us(), asked));
        URGENT_BUSY.fetch_add(1, RELAXED);
        const FirstBefore before = first_before(false);
        const bool warmed = p->warmed.load(RELAXED);
        blobs_take_parts();
        const auto began = Clock::now();
        make_caught(*p);
        const auto took = Clock::now() - began;
        const BlobParts parts = blobs_take_parts();
        URGENT_BUSY.fetch_sub(1, RELAXED);
        URGENT_MADE.add(took);
        if (took >= SLOW && !p->computes()) slow(*p, "an urgent thread", warmed, took, parts, before);
        make_finished();
    }
}

}  // namespace

bool pipeline_in_play() { return in_play(); }

void first_phases_built() {
    PHASES_BUILT.store(true, RELAXED);
    if (!BULK_WARM_OVER.load(RELAXED)) {
        logf(Level::Debug, TARGET, "first draw: the title's render phases are built during the menu's warm; not yet in play");
        return;
    }
    const uint64_t frame = frame_now();
    if (begin_play(frame))
        logf(Level::Info, TARGET,
             "first draw: in play from this frame (the title's render phases are built) frame={}", frame);
}

void first_tick() {
    struct Last {
        uint64_t frame = 0, drawn = 0, events = 0;
        std::optional<Clock::time_point> said;
    };
    static std::mutex lock;
    static Last last;
    {
        std::lock_guard g(lock);
        const auto now = Clock::now();
        const uint64_t frame = frame_now(), drawn = vicious_gpu_draw_drawn();
        const bool first = !last.said;
        if (first) last.said = now;
        else arm_by_draws(sub(frame, last.frame), sub(drawn, last.drawn));
        last.frame = frame;
        last.drawn = drawn;
        const uint64_t events = EVENTS.load(RELAXED);
        if (first || now - *last.said < std::chrono::seconds(20) || events == last.events) return;
        last.said = now;
        last.events = events;
    }
    first_say("every 20 s");
}

FirstBefore first_before(bool on_title) {
    FirstBefore b;
    b.creations = blobs_calls_running();
    b.workers = BUSY.load(RELAXED);
    b.title = sub(HERE_NOW.load(RELAXED), on_title ? 1 : 0);
    b.urgent = sub(URGENT_BUSY.load(RELAXED), on_title ? 0 : 1);
    return b;
}

void first_created(Pending& p, bool is_new) {
    if (!in_play()) return;
    count(is_new ? CREATED_NEW : CREATED_KNOWN);
    if (p.asked.load(RELAXED) == UINT64_MAX) {
        uint64_t none = UINT64_MAX;
        p.created_in_play.compare_exchange_strong(none, now_us(), RELAXED, RELAXED);
    }
}

void first_first_ask(Pending& p) {
    const uint64_t stamp = p.created_in_play.load(RELAXED);
    if (stamp == UINT64_MAX) return;
    LEAD.add_us(sub(now_us(), stamp));
    if (p.made.get()) count(LEAD_MADE);
}

void first_made_on_title(Pending& p, bool warmed, Clock::duration took, const BlobParts& parts, const FirstBefore& before) {
    TITLE_MAKES.add(took);
    if (in_play()) TITLE_MAKES_IN_PLAY.add(took);
    if (took >= SLOW) slow(p, "a title thread", warmed, took, parts, before);
}

void first_worker_waited(Clock::duration took) {
    WORKER_WAITS.add(took);
    if (in_play()) WORKER_WAITS_IN_PLAY.add(took);
}

uint64_t first_urgent_busy() { return URGENT_BUSY.load(RELAXED); }

void first_handed(Pending& p, bool at_creation) {
    uint64_t none = UINT64_MAX;
    p.urgent_at.compare_exchange_strong(none, now_us(), RELAXED, RELAXED);
    count(at_creation ? URGENT_FROM_CREATION : URGENT_FROM_DRAW);
}

void first_urgent_waited(Clock::duration took) { URGENT_WAITS.add(took); }

bool first_urgent_threads() {
    static const bool running = [] {
        size_t up = 0;
        for (size_t i = 0; i < URGENT_THREADS; i++) {
            std::string error;
            if (spawn_fn(std::format("vicious-pipelines-urgent-{}", i), urgent_thread, &error)) {
                up++;
            } else {
                logf(Level::Warn, TARGET, "first draw: an urgent pipeline thread not started error={}", error);
            }
        }
        logf(Level::Info, TARGET,
             "first draw: in play, pipelines asked for are made by the urgent threads, never by a title thread threads={}", up);
        return up != 0;
    }();
    return running;
}

void first_say(std::string_view at) {
    const uint64_t play = IN_PLAY.load(RELAXED);
    logf(Level::Info, TARGET,
         "first draw: makes on title threads (in play: must be zero), waits for a worker, creations "
         "in play and their lead to the first draw, the urgent threads' counts at={} in_play_from_frame={} "
         "title_thread_makes={} title_thread_makes_in_play={} slow_make_lines={} waits_for_a_worker={} "
         "waits_for_a_worker_in_play={} created_in_play_new={} created_in_play_known={} lead_to_first_draw={} "
         "lead_made_by_first_draw={} urgent_from_creation={} urgent_from_draw={} urgent_ask_to_taken={} urgent_made={} "
         "title_waits_for_urgent={}",
         debug_str(at), play == UINT64_MAX ? std::string("not yet") : std::to_string(play), TITLE_MAKES.text(),
         TITLE_MAKES_IN_PLAY.text(), SLOW_LINES.load(RELAXED), WORKER_WAITS.text(), WORKER_WAITS_IN_PLAY.text(),
         CREATED_NEW.load(RELAXED), CREATED_KNOWN.load(RELAXED), LEAD.text(), LEAD_MADE.load(RELAXED),
         URGENT_FROM_CREATION.load(RELAXED), URGENT_FROM_DRAW.load(RELAXED), URGENT_TAKEN.text(), URGENT_MADE.text(),
         URGENT_WAITS.text());
}

}  // namespace vicious::gpu::pipeline
