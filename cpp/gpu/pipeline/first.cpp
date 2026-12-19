// Pipelines made at a first draw, VICIOUS_FIRST_DRAW (off unset):
//
// - report: nothing changes. Every make on a title thread is split into its
//   parts (blobs_take_parts: what was found on disk, read, load and compile
//   milliseconds, the blob's bytes) and one INFO line is said for each of
//   50 ms or more, with what the other threads were doing in the host then
//   (creations running, workers and title threads making, the submitting
//   thread). Counted: waits for a worker (first_worker_waited); creations in
//   play, whether on a thread that also draws, and their lead time to the
//   first draw (first_created, first_first_ask); the sibling class of each
//   first-draw make in play (state sibling of a drawn pipeline, shares its
//   pixel stage, shares its geometry stages, unrelated, on the drawn list
//   itself, quad variant); and what a late draw (mode 1, not built) would
//   have cost: for each first-draw make in play the frames its draw would
//   have been left out (1, 2, 3, more; make ms over the frame time), by mesh
//   stage, vertex input and screen pass. A 20 s line while counts change,
//   and one at the end.
// - verify: the same picture; in play no title thread makes a pipeline. The
//   threads vicious-pipelines-urgent-N (four, VICIOUS_URGENT_MAKERS; normal
//   priority, not bound to the
//   slow cores by VICIOUS_BULK_CORES) take only the pipelines asked for
//   (MakeQueue::urgent, then requested); a creation in play is handed to
//   them at once and kept (Pending::wanted), and a draw whose pipeline is
//   not made waits for them (make.cpp's wait_for). Must be zero:
//   title_thread_makes_in_play.
// - VICIOUS_URGENT_THREADS (only with verify): report, a line every 5 s and
//   at exit with each urgent thread's priority, processors, makes and ms,
//   and the blob loads that waited while a blob-less compile ran; 1, as
//   report, the urgent threads at highest priority and bound as the layer's
//   frame threads, and one more, vicious-pipelines-urgent-blob, that takes
//   only asks with a blob to load (next_blob).
//
// "In play": from the first return of the title's wait at its render phases
// after the menu's warm is over, or (the title builds its phases once,
// during the warm, so that alone never arms) from the first second after
// the warm averaging 500 or more draws a frame (arm_by_draws).
//
// What waiting for an urgent thread gains over making on the title thread:
// for a pipeline first asked for at its draw (the steady 12-19 ms loads from
// a blob), nothing: the same work on another thread plus a hand-over, the
// title thread blocked all along. The gain is for a pipeline the title
// creates in play: its making starts at its creation, not at its first draw,
// so the wait is shorter by the lead time report measures
// (lead_to_first_draw); and verify proves the worker path that a late draw
// (mode 1) needs, with nothing made on title threads.
//
// Not built here (left for later): mode 1 (in play, make_ready returns
// nothing at once for a mesh or vertex-input pipeline that is not lasting(),
// the existing drop path does the rest; needs the title's one-shot phase
// word as the "in play" gate, an address in the per-build table of
// vicious-game's hooks handed over by the app's hooks, and the user's yes
// for late first appearances), and VICIOUS_KEEP_SIBLINGS (keep_kept_at_warm
// also keeping the state siblings of listed pipelines up to VICIOUS_KEEP_MB,
// built only if this report shows half or more of the first-draw makes are
// state siblings; listed_siblings and their MB below are its premise).
#include "gpu/pipeline/shared.h"

#include "bridge/gpudraw.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <unordered_map>

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::make::first";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;
using std::chrono::duration_cast;
using std::chrono::microseconds;

uint64_t us_of(Clock::duration d) { return uint64_t(duration_cast<microseconds>(d).count()); }
uint64_t sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

enum class Mode { Off, Report, Verify };

const char* mode_name(Mode m) {
    switch (m) {
        case Mode::Off: return "Off";
        case Mode::Report: return "Report";
        default: return "Verify";
    }
}

Mode mode() {
    static const Mode m = [] {
        Mode v = Mode::Off;
        if (env_set("VICIOUS_FIRST_DRAW")) {
            const std::string value(trim(env("VICIOUS_FIRST_DRAW")));
            if (value.empty() || value == "0") {
                v = Mode::Off;
            } else if (value == "report") {
                v = Mode::Report;
            } else if (value == "verify") {
                v = Mode::Verify;
            } else {
                logf(Level::Warn, TARGET,
                     "first draw: VICIOUS_FIRST_DRAW={} is none of report and verify (mode 1 is not built); off", value);
            }
        }
        if (v != Mode::Off) {
            logf(Level::Info, TARGET, "first draw (VICIOUS_FIRST_DRAW): {} mode={}",
                 v == Mode::Verify ? "in play, pipelines asked for are made by the urgent threads "
                                     "(VICIOUS_URGENT_MAKERS, four by default), never by a title thread; counted as "
                                     "in report"
                                   : "report only: makes on title threads split into parts, waits, creations in play, "
                                     "sibling classes and would-be-late frames counted",
                 mode_name(v));
        }
        return v;
    }();
    return m;
}

// The frame play began in (first_phases_built), UINT64_MAX before.
std::atomic<uint64_t> IN_PLAY{UINT64_MAX};

bool in_play() { return IN_PLAY.load(RELAXED) != UINT64_MAX; }

// The title's render phases were built (first_phases_built), warm or not.
std::atomic<bool> PHASES_BUILT{false};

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
    uint64_t none = UINT64_MAX;
    if (IN_PLAY.compare_exchange_strong(none, frame, RELAXED, RELAXED)) {
        logf(Level::Info, TARGET,
             "first draw (VICIOUS_FIRST_DRAW): in play from this frame (warm over and the world drawn: {} or more draws a "
             "frame over a second) frame={} draws_a_frame={}",
             WORLD_DRAWS, frame, draws / frames);
    }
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

// The frame time estimate in us: the median of the last 20 one-second means
// (first_tick); 33.3 ms before there are any.
std::atomic<uint64_t> FRAME_US{33333};

double frame_ms() { return double(FRAME_US.load(RELAXED)) / 1e3; }

// The shader set of a pipeline: all its shaders, its geometry stages, its
// pixel stage (0: none).
struct Sig {
    uint64_t full, geometry, pixel;
};

Sig sig_of(const Pending& p) {
    auto fnv = [](uint64_t h, std::string_view s) {
        for (const char b : s) h = (h ^ uint64_t(uint8_t(b))) * 0x00000100000001b3ull;
        return h;
    };
    constexpr uint64_t BASIS = 0xcbf29ce484222325ull;
    uint64_t full = BASIS, geometry = BASIS, pixel = 0;
    for (const auto& s : p.shaders) {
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

// Sibling classes of a first-draw make (by its first ask, first_first_ask).
constexpr const char* CLASSES[6] = {"state_sibling", "shares_pixel", "shares_geometry",
                                    "unrelated",     "on_drawn_list", "quad_variant"};
constexpr uint8_t UNCLASSED = UINT8_MAX;

// Shader sets of the pipelines drawn: those the drawn list of earlier runs
// names (keep) and those first asked for in this run.
struct Drawn {
    std::unordered_set<uint64_t> full, geometry, pixel;
    void insert(Sig s) {
        full.insert(s.full);
        geometry.insert(s.geometry);
        if (s.pixel != 0) pixel.insert(s.pixel);
    }
};

std::mutex DRAWN_LOCK;
Drawn DRAWN;

struct Key128 {
    uint64_t hi = 0, lo = 0;
    bool operator==(const Key128&) const = default;
};
struct Key128Hash {
    size_t operator()(const Key128& k) const noexcept { return size_t(k.lo ^ (k.hi * 0x9e3779b97f4a7c15ull)); }
};

// The listed creations (first_listed): key, shader set, whether the drawn
// list names it; and the shader sets the drawn list names.
struct ListedSets {
    std::vector<std::tuple<Key128, uint64_t, bool>> all;
    std::unordered_set<uint64_t> drawn;
};

std::mutex LISTED_LOCK;
ListedSets LISTED;

// A key as a 128-bit number (0 when it is not one).
Key128 key_bits(std::string_view key) {
    Key128 k;
    if (key.empty() || key.size() > 32) return {};
    for (const char c : key) {
        uint32_t d;
        if (c >= '0' && c <= '9') {
            d = uint32_t(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            d = uint32_t(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            d = uint32_t(c - 'A' + 10);
        } else {
            return {};
        }
        k.hi = (k.hi << 4) | (k.lo >> 60);
        k.lo = (k.lo << 4) | d;
    }
    return k;
}

// The blob bytes of the pipelines the warm made or passed over, by key.
std::mutex WARM_BYTES_LOCK;
std::unordered_map<Key128, uint64_t, Key128Hash> WARM_BYTES;

// The listed pipelines that are state siblings of a pipeline the drawn list
// names (same shaders, other state) and not on it themselves; their blobs'
// bytes, and those of them whose blob size is not known. Worked out once,
// after the warm.
std::optional<std::array<uint64_t, 3>> listed_siblings() {
    static OnceCell<std::array<uint64_t, 3>> done;
    if (const auto* d = done.get()) return *d;
    if (!BULK_WARM_OVER.load(RELAXED)) return std::nullopt;
    std::lock_guard g1(LISTED_LOCK);
    std::lock_guard g2(WARM_BYTES_LOCK);
    uint64_t n = 0, total = 0, unknown = 0;
    for (const auto& [key, full, drawn] : LISTED.all) {
        if (!drawn && LISTED.drawn.contains(full)) {
            n += 1;
            const auto it = WARM_BYTES.find(key);
            if (it != WARM_BYTES.end()) {
                total += it->second;
            } else {
                unknown += 1;
            }
        }
    }
    return done.get_or_init([&] { return std::array<uint64_t, 3>{n, total, unknown}; });
}

// This thread has asked for a pipeline at a draw or dispatch.
thread_local bool DRAWS = false;

// Creations in play: new to this run, and of a pipeline it had (the list
// named it, or the title created it before); on a thread that also draws.
std::atomic<uint64_t> CREATED_NEW{0};
std::atomic<uint64_t> CREATED_KNOWN{0};
std::atomic<uint64_t> CREATED_ON_DRAWING_THREAD{0};
// From a creation in play to the first draw with it; of those, the ones
// made by then.
Timed LEAD;
std::atomic<uint64_t> LEAD_MADE{0};

// Makes on title threads (all, and in play: must be zero in verify) and the
// lines said for those of SLOW or more.
Timed TITLE_MAKES;
Timed TITLE_MAKES_IN_PLAY;
std::atomic<uint64_t> SLOW_LINES{0};
// Waits of a title thread for a worker that had the pipeline (all, in play).
Timed WORKER_WAITS;
Timed WORKER_WAITS_IN_PLAY;
// First-draw makes in play by sibling class (CLASSES).
std::atomic<uint64_t> SIBLINGS[6]{};
// Would-be-late frames (1, 2, 3, more) by mesh stage, vertex input, screen
// pass; and the names of the last two classes' pipelines.
std::atomic<uint64_t> LATE[3][4]{};
constexpr const char* LATE_CLASSES[3] = {"mesh", "vertex_input", "screen_pass"};
std::mutex LATE_NAMES_LOCK;
std::vector<std::string> LATE_NAMES[2];
constexpr size_t NAMES_KEPT = 24;

// The geometry class of a graphics pipeline (LATE_CLASSES).
size_t late_class(const Pending& p) {
    if (std::any_of(p.shaders.begin(), p.shaders.end(), [](const ShaderRef& s) { return std::string_view(s->stage) == "mesh"; }))
        return 0;
    const GraphicsState* g = p.state();
    return g && g->has_inputs() ? 1 : 2;
}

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

// A first draw in play waited `took` for `p` to be made (on the title
// thread, or by an urgent thread): its sibling class and the frames a late
// draw would have been left out. Once per pipeline.
void first_draw_make(const Pending& p, Clock::duration took) {
    if (!in_play() || p.computes() || const_cast<Pending&>(p).first_counted.exchange(true, RELAXED)) return;
    const uint8_t cls = p.sibling.load(RELAXED);
    if (cls != UNCLASSED) count(SIBLINGS[std::min<size_t>(cls, 5)]);
    const double ms = std::chrono::duration<double>(took).count() * 1e3;
    const size_t frames = size_t(std::max(std::ceil(ms / frame_ms()), 1.0));
    const size_t geometry = late_class(p);
    count(LATE[geometry][std::min<size_t>(frames, 4) - 1]);
    if (geometry > 0) {
        std::lock_guard g(LATE_NAMES_LOCK);
        auto& kept = LATE_NAMES[geometry - 1];
        if (kept.size() < NAMES_KEPT) {
            const std::string name = names(p);
            if (std::find(kept.begin(), kept.end(), name) == kept.end()) kept.push_back(name);
        }
    }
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
         "first draw (VICIOUS_FIRST_DRAW): a make of 50 ms or more, in parts (found on disk: blob, no blob, damaged, "
         "refused; read, load from the blob, compile without, GetCachedBlob, other = translation and root signature) "
         "and what the other threads were doing in the host by={} key={} stages={} quad_variant={} "
         "released_after_warm={} on_drawn_list={} created_in_play={} in_play={} frame={} ms={} found={} "
         "refused_code={:#x} no_blob_from_host={} read_ms={} load_ms={} compile_ms={} get_blob_ms={} other_ms={} "
         "blob_kb={} host_creations={} other_creations_running_at_start={} creations_running_at_end={} "
         "workers_making_at_start={} other_title_threads_making_at_start={} other_urgent_making_at_start={} "
         "submitting_at_end={} frame_ms={:.1f} shaders={}",
         debug_str(by), p.key(), stages(p), p.base != nullptr, warmed, keep_on_list(p.key()),
         p.created_in_play.load(RELAXED) != UINT64_MAX, in_play(), frame_now(), ms_text(took_us),
         debug_str(parts.found), uint32_t(parts.refused), parts.empty_blob, ms_text(parts.read_us),
         ms_text(parts.load_us), ms_text(parts.compile_us), ms_text(parts.get_blob_us), ms_text(sub(took_us, accounted)),
         parts.bytes / 1024, parts.calls, before.creations, blobs_calls_running(), before.workers, before.title,
         before.urgent, submitting, frame_ms(), names(p));
}

// ---- verify: the urgent threads ----

// Urgent threads making now; asked to taken; made; title threads' waits for
// them; pipelines handed to them at a creation, and at a draw.
std::atomic<uint64_t> URGENT_BUSY{0};
Timed URGENT_TAKEN;
Timed URGENT_MADE;
Timed URGENT_WAITS;
std::atomic<uint64_t> URGENT_FROM_CREATION{0};
std::atomic<uint64_t> URGENT_FROM_DRAW{0};

// VICIOUS_URGENT_THREADS (only with VICIOUS_FIRST_DRAW=verify, where the
// urgent threads run): unset/0 as before; report: a line every 5 s and at
// exit (per thread its priority, processors, makes and ms; blob loads that
// waited while a blob-less compile ran on an urgent thread); 1: as report,
// the urgent threads at highest priority and bound as the layer's frame
// threads, and a third thread only for asks with a blob to load.
enum class Urgent { Off, Report, Live };

Urgent urgent_mode() {
    static const Urgent u = [] {
        Urgent v = Urgent::Off;
        if (env_set("VICIOUS_URGENT_THREADS")) {
            const std::string value(trim(env("VICIOUS_URGENT_THREADS")));
            if (value.empty() || value == "0") {
                v = Urgent::Off;
            } else if (value == "report") {
                v = Urgent::Report;
            } else if (value == "1") {
                v = Urgent::Live;
            } else {
                logf(Level::Warn, TARGET, "urgent threads: VICIOUS_URGENT_THREADS={} is none of report and 1; off", value);
            }
        }
        if (v != Urgent::Off && mode() != Mode::Verify) {
            logf(Level::Warn, TARGET,
                 "urgent threads: VICIOUS_URGENT_THREADS is set but the urgent threads run only with "
                 "VICIOUS_FIRST_DRAW=verify; nothing changes and no line is said");
        }
        return v;
    }();
    return u;
}

const char* urgent_text() {
    switch (urgent_mode()) {
        case Urgent::Off: return "unset";
        case Urgent::Report: return "report";
        default: return "1";
    }
}

// Urgent threads at most, and the index of the one for blob loads (after
// the general ones).
constexpr size_t URGENT_MAX = 5;
constexpr size_t BLOB_THREAD = 4;

// VICIOUS_URGENT_MAKERS (2 to 4, 4 by default): the general urgent threads.
// A burst of new pipelines in play (a scene's quick cuts, each asking for
// its own) waits on them in turn; four clear it about twice as fast as the
// two there were. They run at normal priority (highest with
// VICIOUS_URGENT_THREADS=1), only while a draw waits for a pipeline.
size_t general_urgent() {
    static const size_t n = [] {
        const std::string v(trim(env("VICIOUS_URGENT_MAKERS")));
        size_t k = 4;
        if (v == "2") k = 2;
        else if (v == "3") k = 3;
        return k;
    }();
    return n;
}
// An ask waiting this long with a thread idle that could take it is counted
// (must be zero).
constexpr uint64_t NOT_TAKEN_US = 50000;

// One urgent thread's counts.
struct Slot {
    std::atomic<bool> started{false};
    // The make running now began (us, host now_us); UINT64_MAX: none.
    std::atomic<uint64_t> since{UINT64_MAX};
    // Idle (waiting for an ask) since (us); UINT64_MAX: making.
    std::atomic<uint64_t> idle_from{UINT64_MAX};
    std::atomic<uint64_t> makes{0};
    std::atomic<uint64_t> us{0};
    std::atomic<uint64_t> loads{0};
    std::atomic<uint64_t> compiles{0};
    // Its priority (relative) and processors, as it read them itself.
    std::atomic<int32_t> priority{0};
    std::atomic<uint64_t> mask{0};
};

Slot SLOTS[URGENT_MAX];

// Blob loads that waited (ask to taken) while a blob-less compile ran on an
// urgent thread: count and us of the overlap; the asks taken that the blob
// test called right / wrong / missed; the blob thread's makes that compiled
// (the test was wrong: must be zero); asks waiting NOT_TAKEN_US with a
// general urgent thread idle (dropped, must be zero); asks with a blob
// waiting that long with the blob thread idle (must be zero).
std::atomic<uint64_t> LOAD_BEHIND_COMPILE[2]{};
std::atomic<uint64_t> PREDICTED[3]{};
std::atomic<uint64_t> BLOB_THREAD_COMPILES{0};
std::atomic<uint64_t> DROPPED{0};
std::atomic<uint64_t> BLOB_NOT_TAKEN{0};
// Blob-less compiles on urgent threads (begin, end us), and blob loads'
// waits (asked, taken us) not yet settled (settle).
std::mutex COMPILES_LOCK;
std::deque<std::pair<uint64_t, uint64_t>> COMPILES;
std::mutex PENDING_LOADS_LOCK;
std::vector<std::pair<uint64_t, uint64_t>> PENDING_LOADS;
constexpr size_t KEPT_SPANS = 1024;

// Whether `p`, asked for, has a blob to load: it was made (or passed over)
// for its blob alone and released after the warm (Pending::warmed), and
// blobs are kept. The test is checked after each make by what the host call
// found (PREDICTED).
bool has_blob(const Pending& p) { return p.warmed.load(RELAXED) && blobs_dir() != nullptr; }

// The blob thread's next ask: the first asked for (handed to the urgent
// threads, else asked by a draw) with a blob to load; never one without. It
// passes a wake meant for the others on while a blob-less ask waits.
std::shared_ptr<Pending> next_blob() {
    std::unique_lock g(QUEUE_LOCK);
    auto asked = [](const std::shared_ptr<Pending>& p) { return p->queue_state.load(RELAXED) == REQUESTED; };
    for (;;) {
        std::shared_ptr<Pending> found;
        auto take = [&](std::deque<std::shared_ptr<Pending>>& from) {
            for (auto it = from.begin(); it != from.end(); ++it) {
                if (asked(*it) && has_blob(**it)) {
                    found = *it;
                    from.erase(it);
                    return true;
                }
            }
            return false;
        };
        if (!take(QUEUE.urgent)) take(QUEUE.requested);
        if (found) {
            found->queue_state.store(MAKING, RELAXED);
            return found;
        }
        if (std::any_of(QUEUE.urgent.begin(), QUEUE.urgent.end(), asked)) make_urgent_signal().notify_one();
        make_urgent_signal().wait(g);
    }
}

// The calling urgent thread's priority and processors, into its slot.
void note_self(Slot& slot) {
    const HANDLE me = GetCurrentThread();
    slot.priority.store(GetThreadPriority(me), RELAXED);
    GROUP_AFFINITY affinity{};
    if (GetThreadGroupAffinity(me, &affinity) != 0) slot.mask.store(uint64_t(affinity.Mask), RELAXED);
}

// Urgent thread `i` made an ask taken at `taken` (asked at `asked`,
// UINT64_MAX if not handed) by `ended`; `found`: what the host call found
// (BlobParts::found); `predicted`: has_blob at its taking.
void urgent_made(size_t i, uint64_t asked, uint64_t taken, uint64_t ended, std::string_view found, bool predicted) {
    Slot& slot = SLOTS[i];
    slot.makes.fetch_add(1, RELAXED);
    slot.us.fetch_add(sub(ended, taken), RELAXED);
    const bool load = found == "blob";
    const bool compile = found == "no blob" || found == "damaged" || found == "refused";
    if (load) {
        slot.loads.fetch_add(1, RELAXED);
        if (asked != UINT64_MAX && taken > asked) {
            std::lock_guard g(PENDING_LOADS_LOCK);
            if (PENDING_LOADS.size() < KEPT_SPANS) PENDING_LOADS.push_back({asked, taken});
        }
    } else if (compile) {
        slot.compiles.fetch_add(1, RELAXED);
        std::lock_guard g(COMPILES_LOCK);
        if (COMPILES.size() >= KEPT_SPANS) COMPILES.pop_front();
        COMPILES.push_back({taken, ended});
        if (i == BLOB_THREAD && urgent_mode() == Urgent::Live) BLOB_THREAD_COMPILES.fetch_add(1, RELAXED);
    }
    if (predicted && load) {
        PREDICTED[0].fetch_add(1, RELAXED);
    } else if (predicted && !load && compile) {
        PREDICTED[1].fetch_add(1, RELAXED);
    } else if (!predicted && load) {
        PREDICTED[2].fetch_add(1, RELAXED);
    }
}

// Settles the blob loads' waits whose overlap with blob-less compiles is
// known: those no make of unknown kind (still running, begun before the
// load was taken) can overlap. At exit, every one.
void settle(bool at_exit) {
    std::vector<uint64_t> running;
    for (const auto& s : SLOTS) {
        const uint64_t since = s.since.load(RELAXED);
        if (since != UINT64_MAX) running.push_back(since);
    }
    std::lock_guard g1(COMPILES_LOCK);
    std::lock_guard g2(PENDING_LOADS_LOCK);
    std::erase_if(PENDING_LOADS, [&](const std::pair<uint64_t, uint64_t>& load) {
        const auto [asked, taken] = load;
        if (!at_exit && std::any_of(running.begin(), running.end(), [&](uint64_t since) { return since < taken; }))
            return false;
        // The overlap of [asked, taken] with the union of the compiles.
        std::vector<std::pair<uint64_t, uint64_t>> spans;
        for (const auto& [b, e] : COMPILES) {
            const uint64_t lo = std::max(b, asked), hi = std::min(e, taken);
            if (hi > lo) spans.push_back({lo, hi});
        }
        std::sort(spans.begin(), spans.end());
        uint64_t overlap = 0, reach = asked;
        for (auto [b, e] : spans) {
            b = std::max(b, reach);
            if (e > b) {
                overlap += e - b;
                reach = e;
            }
        }
        if (overlap > 0) {
            LOAD_BEHIND_COMPILE[0].fetch_add(1, RELAXED);
            LOAD_BEHIND_COMPILE[1].fetch_add(overlap, RELAXED);
        }
        return true;
    });
    // Compiles no wait still pending can reach (and none older than 60 s).
    uint64_t oldest = UINT64_MAX;
    for (const auto& [a, t] : PENDING_LOADS) oldest = std::min(oldest, a);
    oldest = std::min(oldest, sub(now_us(), 60000000));
    while (!COMPILES.empty() && COMPILES.front().second < oldest) COMPILES.pop_front();
}

// The processors of `mask` as text: "0-15", "0-5, 16-27".
std::string cpus_listed(uint64_t mask) {
    std::string out;
    uint32_t n = 0;
    while (n < 64) {
        if (((mask >> n) & 1) == 0) {
            n++;
            continue;
        }
        const uint32_t first = n;
        while (n < 64 && ((mask >> n) & 1) == 1) n++;
        if (!out.empty()) out += ", ";
        out += n - 1 == first ? std::to_string(first) : std::format("{}-{}", first, n - 1);
    }
    return out;
}

// The line (`at`: "5 s" or "at exit").
void urgent_line(std::string_view at, bool at_exit) {
    if (urgent_mode() == Urgent::Off || !SLOTS[0].started.load(RELAXED)) return;
    settle(at_exit);
    constexpr int32_t base = 8;  // (the process's class, normal)
    std::string threads;
    for (size_t i = 0; i < URGENT_MAX; i++) {
        const Slot& s = SLOTS[i];
        if (!s.started.load(RELAXED)) continue;
        const int32_t p = s.priority.load(RELAXED);
        const char* name = p == 2    ? "highest"
                           : p == 1  ? "above normal"
                           : p == 0  ? "normal"
                           : p == -1 ? "below normal"
                           : p == -2 ? "lowest"
                           : p == 15 ? "time critical"
                                     : "other";
        if (!threads.empty()) threads += "; ";
        threads += std::format("{} prio {} ({}, relative {:+}) cpus [{}] makes {} in {:.1f} ms (loads {}, compiles {})",
                               i == BLOB_THREAD ? std::string("urgent-blob") : std::format("urgent-{}", i),
                               base + (p == 15 ? 7 : p), name, p, cpus_listed(s.mask.load(RELAXED)),
                               s.makes.load(RELAXED), double(s.us.load(RELAXED)) / 1e3, s.loads.load(RELAXED),
                               s.compiles.load(RELAXED));
    }
    const bool live = urgent_mode() == Urgent::Live;
    const std::string blob_counts =
        live ? std::format("blob asks not taken in 50 ms with the blob thread idle {}, blob thread makes that compiled {}",
                           BLOB_NOT_TAKEN.load(RELAXED), BLOB_THREAD_COMPILES.load(RELAXED))
             : std::string("blob asks not taken in 50 ms with the blob thread idle n/a (no blob thread)");
    size_t pending;
    {
        std::lock_guard g(PENDING_LOADS_LOCK);
        pending = PENDING_LOADS.size();
    }
    logf(Level::Info, TARGET,
         "urgent threads (VICIOUS_URGENT_THREADS={}, {}): {}; blob loads that waited while a blob-less compile ran on an "
         "urgent thread: {}, {:.1f} ms of their waits (pending {}); ask to taken {}; blob test (released after the "
         "warm): right {}, wrong {}, missed {}; must be zero: urgent asks dropped (waited 50 ms with a general urgent "
         "thread idle) {}, {}",
         urgent_text(), at, threads, LOAD_BEHIND_COMPILE[0].load(RELAXED),
         double(LOAD_BEHIND_COMPILE[1].load(RELAXED)) / 1e3, pending, URGENT_TAKEN.text(), PREDICTED[0].load(RELAXED),
         PREDICTED[1].load(RELAXED), PREDICTED[2].load(RELAXED), DROPPED.load(RELAXED), blob_counts);
}

// Every 25 ms: asks handed to the urgent threads waiting NOT_TAKEN_US with a
// thread idle that could take them (each ask counted once); every 5 s the
// line.
void urgent_watch() {
    struct FlagHash {
        size_t operator()(const std::pair<uintptr_t, bool>& k) const noexcept { return size_t(k.first) * 2 + k.second; }
    };
    std::unordered_set<std::pair<uintptr_t, bool>, FlagHash> flagged;
    auto last = Clock::now();
    for (;;) {
        Sleep(25);
        const uint64_t now = now_us();
        // Idle since, of an idle thread: the general ones, the blob thread.
        auto idle = [](size_t i) -> std::optional<uint64_t> {
            const Slot& s = SLOTS[i];
            const uint64_t from = s.idle_from.load(RELAXED);
            if (s.started.load(RELAXED) && from != UINT64_MAX) return from;
            return std::nullopt;
        };
        std::optional<uint64_t> general[BLOB_THREAD];
        for (size_t k = 0; k < general_urgent(); k++) general[k] = idle(k);
        const std::optional<uint64_t> blob = urgent_mode() == Urgent::Live ? idle(BLOB_THREAD) : std::nullopt;
        // An idle thread could have taken an ask asked at `at` for 50 ms.
        auto late = [&](std::optional<uint64_t> from, uint64_t at) {
            return from && sub(now, std::max(*from, at)) >= NOT_TAKEN_US;
        };
        {
            std::lock_guard g(QUEUE_LOCK);
            std::unordered_set<std::pair<uintptr_t, bool>, FlagHash> still;
            for (const auto& p : QUEUE.urgent) {
                if (p->queue_state.load(RELAXED) != REQUESTED) continue;
                const uint64_t at = p->urgent_at.load(RELAXED);
                if (at == UINT64_MAX) continue;
                const auto id = uintptr_t(p.get());
                bool general_late = false;
                for (size_t k = 0; k < general_urgent(); k++) general_late |= late(general[k], at);
                if (general_late) {
                    still.insert({id, false});
                    if (flagged.insert({id, false}).second) DROPPED.fetch_add(1, RELAXED);
                }
                if (has_blob(*p) && late(blob, at)) {
                    still.insert({id, true});
                    if (flagged.insert({id, true}).second) BLOB_NOT_TAKEN.fetch_add(1, RELAXED);
                }
            }
            std::erase_if(flagged, [&](const auto& k) { return !still.contains(k); });
        }
        if (Clock::now() - last >= std::chrono::seconds(5)) {
            last = Clock::now();
            urgent_line("5 s", false);
        }
    }
}

// An urgent thread `i`: normal priority, on all of the process's processors
// (VICIOUS_BULK_CORES binds only the ordinary makers and the blob writer);
// takes only what is asked for (make_next_urgent). With
// VICIOUS_URGENT_THREADS=1: highest priority, bound as a layer frame thread,
// and thread BLOB_THREAD takes only asks with a blob to load (next_blob).
void urgent_thread(size_t i) {
    const bool watched = urgent_mode() != Urgent::Off;
    const bool live = urgent_mode() == Urgent::Live;
    SetThreadPriority(GetCurrentThread(), live ? THREAD_PRIORITY_HIGHEST : THREAD_PRIORITY_NORMAL);
    if (live) {
        // (The layer's binding for its frame threads: the fast processors
        // under VICIOUS_CORES=fast, vicious-hle's placement.)
        vicious_gpu_layer_thread_starts();
    }
    Slot& slot = SLOTS[i];
    if (watched) {
        note_self(slot);
        slot.idle_from.store(now_us(), RELAXED);
        slot.started.store(true, RELAXED);
    }
    const bool blob_thread = live && i == BLOB_THREAD;
    for (;;) {
        const auto p = blob_thread ? next_blob() : make_next_urgent();
        const uint64_t taken = now_us();
        if (watched) {
            slot.idle_from.store(UINT64_MAX, RELAXED);
            slot.since.store(taken, RELAXED);
        }
        const uint64_t asked = p->urgent_at.exchange(UINT64_MAX, RELAXED);
        if (asked != UINT64_MAX) URGENT_TAKEN.add_us(sub(taken, asked));
        const bool predicted = has_blob(*p);
        URGENT_BUSY.fetch_add(1, RELAXED);
        const FirstBefore before = first_before(false);
        const bool warmed = p->warmed.load(RELAXED);
        blobs_take_parts();
        const auto began = Clock::now();
        p->make_host();
        const auto took = Clock::now() - began;
        const BlobParts parts = blobs_take_parts();
        URGENT_BUSY.fetch_sub(1, RELAXED);
        URGENT_MADE.add(took);
        if (took >= SLOW && !p->computes()) slow(*p, "an urgent thread", warmed, took, parts, before);
        if (watched) {
            urgent_made(i, asked, taken, now_us(), parts.found, predicted);
            note_self(slot);
            slot.since.store(UINT64_MAX, RELAXED);
            slot.idle_from.store(now_us(), RELAXED);
        }
        make_finished();
    }
}

}  // namespace

bool first_on() { return mode() != Mode::Off; }

bool first_urgent_in_play() { return mode() == Mode::Verify && in_play(); }

void first_phases_built() {
    if (!first_on()) return;
    PHASES_BUILT.store(true, RELAXED);
    if (!BULK_WARM_OVER.load(RELAXED)) {
        logf(Level::Debug, TARGET, "first draw: the title's render phases are built during the menu's warm; not yet in play");
        return;
    }
    const uint64_t frame = frame_now();
    uint64_t none = UINT64_MAX;
    if (IN_PLAY.compare_exchange_strong(none, frame, RELAXED, RELAXED)) {
        logf(Level::Info, TARGET,
             "first draw (VICIOUS_FIRST_DRAW): in play from this frame (the title's render phases are built) frame={}", frame);
    }
}

void first_tick() {
    if (!first_on()) return;
    struct Rate {
        uint64_t frame;
        Clock::time_point at;
        uint64_t drawn;
        std::deque<uint64_t> means;
        Clock::time_point said;
        uint64_t said_events;
    };
    static std::mutex lock;
    static std::optional<Rate> rate;
    std::unique_lock g(lock);
    const auto now = Clock::now();
    const uint64_t frame = frame_now();
    const uint64_t drawn = vicious_gpu_draw_drawn();
    if (!rate) {
        rate = Rate{frame, now, drawn, {}, now, 0};
        return;
    }
    Rate& r = *rate;
    const uint64_t frames = sub(frame, r.frame);
    arm_by_draws(frames, sub(drawn, r.drawn));
    r.drawn = drawn;
    if (frames > 0) {
        r.means.push_back(us_of(now - r.at) / frames);
        if (r.means.size() > 20) r.means.pop_front();
        std::vector<uint64_t> sorted(r.means.begin(), r.means.end());
        std::sort(sorted.begin(), sorted.end());
        FRAME_US.store(sorted[sorted.size() / 2], RELAXED);
    }
    r.frame = frame;
    r.at = now;
    const uint64_t events = EVENTS.load(RELAXED);
    if (now - r.said >= std::chrono::seconds(20) && events != r.said_events) {
        r.said = now;
        r.said_events = events;
        g.unlock();
        first_say("every 20 s");
    }
}

FirstBefore first_before(bool on_title) {
    if (!first_on()) return {};
    FirstBefore b;
    b.creations = blobs_calls_running();
    b.workers = BUSY.load(RELAXED);
    b.title = sub(HERE_NOW.load(RELAXED), on_title ? 1 : 0);
    b.urgent = sub(URGENT_BUSY.load(RELAXED), on_title ? 0 : 1);
    return b;
}

void first_listed(const Pending& p) {
    if (!first_on() || p.computes()) return;
    const Sig sig = sig_of(p);
    const bool drawn = keep_on_list(p.key());
    if (drawn) {
        std::lock_guard g(DRAWN_LOCK);
        DRAWN.insert(sig);
    }
    std::lock_guard g(LISTED_LOCK);
    LISTED.all.push_back({key_bits(p.key()), sig.full, drawn});
    if (drawn) LISTED.drawn.insert(sig.full);
}

void first_warm_blob(const std::string& key, uint64_t bytes) {
    if (!first_on() || bytes == 0) return;
    std::lock_guard g(WARM_BYTES_LOCK);
    WARM_BYTES[key_bits(key)] = bytes;
}

void first_drawing() {
    if (first_on()) DRAWS = true;
}

void first_created(Pending& p, bool is_new) {
    if (!first_on() || !in_play()) return;
    count(is_new ? CREATED_NEW : CREATED_KNOWN);
    if (DRAWS) count(CREATED_ON_DRAWING_THREAD);
    if (p.asked.load(RELAXED) == UINT64_MAX) {
        uint64_t none = UINT64_MAX;
        p.created_in_play.compare_exchange_strong(none, now_us(), RELAXED, RELAXED);
    }
}

void first_first_ask(Pending& p) {
    if (!first_on()) return;
    const uint64_t stamp = p.created_in_play.load(RELAXED);
    if (stamp != UINT64_MAX) {
        LEAD.add_us(sub(now_us(), stamp));
        if (p.made.get()) count(LEAD_MADE);
    }
    if (p.computes()) return;
    const Sig sig = sig_of(p);
    std::lock_guard g(DRAWN_LOCK);
    uint8_t cls;
    if (p.base) {
        cls = 5;
    } else if (keep_on_list(p.key())) {
        cls = 4;
    } else if (DRAWN.full.contains(sig.full)) {
        cls = 0;
    } else if (sig.pixel != 0 && DRAWN.pixel.contains(sig.pixel)) {
        cls = 1;
    } else if (DRAWN.geometry.contains(sig.geometry)) {
        cls = 2;
    } else {
        cls = 3;
    }
    DRAWN.insert(sig);
    p.sibling.store(cls, RELAXED);
}

void first_made_on_title(Pending& p, bool warmed, Clock::duration took, const BlobParts& parts, const FirstBefore& before) {
    if (!first_on()) return;
    TITLE_MAKES.add(took);
    if (in_play()) TITLE_MAKES_IN_PLAY.add(took);
    first_draw_make(p, took);
    if (took >= SLOW) slow(p, "a title thread", warmed, took, parts, before);
}

void first_worker_waited(Clock::duration took) {
    if (!first_on()) return;
    WORKER_WAITS.add(took);
    if (in_play()) WORKER_WAITS_IN_PLAY.add(took);
}

uint64_t first_urgent_busy() { return URGENT_BUSY.load(RELAXED); }

void first_handed(Pending& p, bool at_creation) {
    uint64_t none = UINT64_MAX;
    p.urgent_at.compare_exchange_strong(none, now_us(), RELAXED, RELAXED);
    count(at_creation ? URGENT_FROM_CREATION : URGENT_FROM_DRAW);
}

void first_urgent_waited(Pending& p, Clock::duration took) {
    URGENT_WAITS.add(took);
    first_draw_make(p, took);
}

bool first_urgent_threads() {
    static const bool running = [] {
        // VICIOUS_URGENT_THREADS=1: one more, for asks with a blob to load.
        const bool live = urgent_mode() == Urgent::Live;
        const size_t threads = general_urgent() + (live ? 1 : 0);
        bool any = false;
        for (size_t i = 0; i < URGENT_MAX; i++) {
            if (i >= general_urgent() && !(live && i == BLOB_THREAD)) continue;
            const std::string name =
                i == BLOB_THREAD ? std::string("vicious-pipelines-urgent-blob") : std::format("vicious-pipelines-urgent-{}", i);
            std::string error;
            if (spawn_fn(name, [i] { urgent_thread(i); }, &error)) {
                any = true;
            } else {
                logf(Level::Warn, TARGET, "first draw: an urgent pipeline thread not started error={}", error);
            }
        }
        switch (urgent_mode()) {
            case Urgent::Off:
                logf(Level::Info, TARGET,
                     "first draw (VICIOUS_FIRST_DRAW=verify): urgent pipeline threads started (normal priority, not bound "
                     "to the slow cores) running={} threads={}",
                     any, threads);
                break;
            case Urgent::Report:
                logf(Level::Info, TARGET,
                     "first draw (VICIOUS_FIRST_DRAW=verify): urgent pipeline threads started (normal priority, not bound "
                     "to the slow cores); VICIOUS_URGENT_THREADS=report: a line every 5 s and at exit running={} "
                     "threads={}",
                     any, threads);
                break;
            case Urgent::Live:
                logf(Level::Info, TARGET,
                     "first draw (VICIOUS_FIRST_DRAW=verify): urgent pipeline threads started; VICIOUS_URGENT_THREADS=1: "
                     "highest priority, bound as the layer's frame threads (the fast processors), the third "
                     "(urgent-blob) only for asks with a blob to load (released after the warm, its blob on disk); a "
                     "line every 5 s and at exit running={} threads={}",
                     any, threads);
                break;
        }
        if (any && urgent_mode() != Urgent::Off) spawn_fn("vicious-urgent-watch", urgent_watch, nullptr);
        return any;
    }();
    return running;
}

void first_say(std::string_view at) {
    const Mode m = mode();
    if (m == Mode::Off) return;
    auto load = [](const std::atomic<uint64_t>& c) { return c.load(RELAXED); };
    std::string siblings;
    for (size_t i = 0; i < 6; i++) {
        if (i) siblings += ", ";
        siblings += std::format("{} {}", CLASSES[i], load(SIBLINGS[i]));
    }
    std::string late;
    for (size_t i = 0; i < 3; i++) {
        if (i) late += ", ";
        late += std::format("{} {}/{}/{}/{}", LATE_CLASSES[i], load(LATE[i][0]), load(LATE[i][1]), load(LATE[i][2]),
                            load(LATE[i][3]));
    }
    const auto ls = listed_siblings();
    const std::string listed = ls ? std::format("{}, {:.1f} MB ({} of unknown size)", (*ls)[0], double((*ls)[1]) / 1e6, (*ls)[2])
                                  : std::string("after the warm");
    const uint64_t play = IN_PLAY.load(RELAXED);
    const std::string in_play_text = play == UINT64_MAX ? std::string("not yet") : std::to_string(play);
    logf(Level::Info, TARGET,
         "first draw (VICIOUS_FIRST_DRAW): makes on title threads (in play: must be zero with verify), waits for a "
         "worker, creations in play and their lead to the first draw, first-draw makes in play by sibling class, the "
         "frames a late draw would have been left out by class, listed state siblings of drawn pipelines and their "
         "blobs' MB, the urgent threads' counts at={} mode={} in_play_from_frame={} frame_ms={:.1f} title_thread_makes={} "
         "title_thread_makes_in_play={} slow_make_lines={} waits_for_a_worker={} waits_for_a_worker_in_play={} "
         "created_in_play_new={} created_in_play_known={} created_on_a_drawing_thread={} lead_to_first_draw={} "
         "lead_made_by_first_draw={} first_draw_makes_in_play_by_sibling={} would_be_late_frames_1_2_3_more={} "
         "listed_state_siblings_of_drawn={} urgent_from_creation={} urgent_from_draw={} urgent_ask_to_taken={} "
         "urgent_made={} title_waits_for_urgent={}",
         debug_str(at), mode_name(m), in_play_text, frame_ms(), TITLE_MAKES.text(), TITLE_MAKES_IN_PLAY.text(),
         load(SLOW_LINES), WORKER_WAITS.text(), WORKER_WAITS_IN_PLAY.text(), load(CREATED_NEW), load(CREATED_KNOWN),
         load(CREATED_ON_DRAWING_THREAD), LEAD.text(), load(LEAD_MADE), siblings, late, listed,
         load(URGENT_FROM_CREATION), load(URGENT_FROM_DRAW), URGENT_TAKEN.text(), URGENT_MADE.text(), URGENT_WAITS.text());
    if (at == "the end") {
        urgent_line("at exit", true);
        std::string vertex_input, screen_pass;
        {
            std::lock_guard g(LATE_NAMES_LOCK);
            for (size_t i = 0; i < LATE_NAMES[0].size(); i++) vertex_input += (i ? "; " : "") + LATE_NAMES[0][i];
            for (size_t i = 0; i < LATE_NAMES[1].size(); i++) screen_pass += (i ? "; " : "") + LATE_NAMES[1][i];
        }
        logf(Level::Info, TARGET,
             "first draw (VICIOUS_FIRST_DRAW): pipelines of the vertex-input and screen-pass classes a late draw would "
             "have left out (the first 24 of each) vertex_input={} screen_pass={}",
             vertex_input, screen_pass);
    }
}

bool pipeline_in_play() { return in_play(); }

}  // namespace vicious::gpu::pipeline
