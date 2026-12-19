// `VICIOUS_RENDER_LOCKS=report` (Hydrogen phase 8.4b: on unless set to 0, to
// size the view table's lock split from a run): the three figures that
// decide the larger render-side ports (copy batching, view-table lock
// stripes, the non-blocking release of held parts). Measurement only:
// nothing changes what is done or in which order.
//
// - The copy queue (`copies`, from the host's copy_send): sends, lists (one
//   per run of copy_runs, each its own ExecuteCommandLists) and submissions
//   with copies, so runs a submission; copies whose destination and source
//   both abut the copy before them in the run (as sent, and after a sort by
//   destination, source and offset inside the run, which is what an
//   exact-join batcher could merge).
// - The view table's global lock (the C++ view heap's, `view_take`): takes,
//   contended takes, waited time and the longest wait, by thread (the thread
//   that sends copies on the copy queue, i.e. the submitting one, and all
//   others, the recording threads mostly), contended takes by site.
// - The release lock (the queue's RELEASING: `release_take`,
//   `release_waited`, the passes): takes, contended takes, waited time and the
//   longest wait by caller; passes, time held and the longest pass; retired
//   objects dropped (the host's bury and retire), how many of them under a
//   pass and the time those drops took there.
//
// Contended means a try-lock failed; only then is the wait timed, so an
// uncontended take costs one try-lock and a thread-local count. Unset, each
// hook is one cached load. A line every 5 s (said by the copy, pass and drop
// hooks) and one at exit.

#include <windows.h>

#include <algorithm>
#include <array>
#include <format>
#include <tuple>
#include <vector>

#include "bridge/gpudescriptor.h"
#include "bridge/gpustall.h"
#include "gpu/commands/stall.h"
#include "gpu/common.h"

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::renderlocks";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

void at_exit();

// Whether the switch is on (read once).
bool on() {
    static const bool report = [] {
        const std::string v = env("VICIOUS_RENDER_LOCKS");
        std::string_view t = v;
        while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.remove_prefix(1);
        while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\r' || t.back() == '\n'))
            t.remove_suffix(1);
        bool yes = false;
        if (t == "0") {
            yes = false;
        } else if (t.empty() || t == "report" || t == "1") {
            yes = true;
        } else {
            logf(Level::Warn, TARGET, "VICIOUS_RENDER_LOCKS: report; anything else is off value=\"{}\"", t);
        }
        if (yes) {
            logf(Level::Info, TARGET,
                 "render locks (VICIOUS_RENDER_LOCKS=report, 0 turns it off): copy-queue lists and runs, the view "
                 "table's lock, the "
                 "release lock and drops under it are counted; a line every 5 s and at exit");
            stall_on_exit(at_exit);
        }
        return yes;
    }();
    return report;
}

// The clock of the timings (ns since its first read).
uint64_t now_ns() {
    static const Clock::time_point start = Clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
}

// ---- thread class ----

// Thread classes: 0 the others (recording threads mostly), 1 a thread that
// has sent copies on the copy queue (the submitting thread).
constexpr size_t CLASSES = 2;
constexpr uint8_t SUBMITTING = 1;

thread_local uint8_t CLASS = 0;
// Inside a pass of the queue's release_held (holding the release lock).
thread_local bool IN_PASS = false;
// View-lock takes not yet added to VIEW_TAKES.
thread_local uint32_t TAKES = 0;

// ---- the copy queue ----

std::atomic<uint64_t> COPY_SENDS{0};
std::atomic<uint64_t> COPY_LISTS{0};
std::atomic<uint64_t> COPY_COPIES{0};
std::atomic<uint64_t> COPY_SUBMISSIONS{0};
// Copies whose destination and source both abut the copy before them in
// their run: as sent; after a sort by destination, source and offset.
std::atomic<uint64_t> COPY_ABUT[2];
std::atomic<uint64_t> COPY_LAST_NUMBER{UINT64_MAX};
std::atomic<uint64_t> COPY_RUNS_THIS{0};
std::atomic<uint64_t> COPY_MOST_RUNS{0};

// ---- the view table's lock ----

// Where the view table's lock is taken (the C++ view heap's LockSite): a
// making for a draw, another making, an unmaking, a write of a slot's record.
constexpr size_t SITES = 4;

std::atomic<uint64_t> VIEW_TAKES[CLASSES];
std::atomic<uint64_t> VIEW_BUSY[CLASSES];
std::atomic<uint64_t> VIEW_NS[CLASSES];
std::atomic<uint64_t> VIEW_LONGEST_NS{0};
std::atomic<uint64_t> VIEW_SITE_BUSY[SITES];
std::atomic<uint64_t> VIEW_LONGEST_RUN_NS{0};

// ---- the release lock ----

// By the queue's Releaser: queue, present, fence, helper, watcher.
constexpr size_t RELEASERS = 5;
constexpr const char* RELEASER_NAMES[RELEASERS] = {"queue", "present", "fence", "helper", "watcher"};

std::atomic<uint64_t> REL_TAKES[RELEASERS];
std::atomic<uint64_t> REL_BUSY[RELEASERS];
std::atomic<uint64_t> REL_NS[RELEASERS];
std::atomic<uint64_t> REL_LONGEST_NS[RELEASERS];
std::atomic<uint64_t> REL_LONGEST_RUN_NS{0};
// Speculative passes that found the release lock held and left it to its
// holder (VICIOUS_OPT_RELEASE_HELD), by releaser: no wait.
std::atomic<uint64_t> REL_LEFT[RELEASERS];
std::atomic<uint64_t> PASSES{0};
std::atomic<uint64_t> PASS_NS{0};
std::atomic<uint64_t> PASS_LONGEST_NS{0};
// Retired objects dropped; of them under a pass; the time of those under a
// pass.
std::atomic<uint64_t> DROPS{0};
std::atomic<uint64_t> DROPS_UNDER{0};
std::atomic<uint64_t> DROPS_UNDER_NS{0};

size_t releaser(size_t by) { return std::min(by, RELEASERS - 1); }

// ---- the line ----

std::atomic<uint64_t> LINE_MS{0};
std::atomic<uint64_t> LINE_FRAME{0};

uint64_t epoch_ms() {
    static const Clock::time_point at = Clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - at).count());
}

uint64_t take(std::atomic<uint64_t>& a) { return a.exchange(0, RELAXED); }

void line(uint64_t ms, std::string_view when) {
    const uint64_t frame = frame_now();
    const uint64_t before = LINE_FRAME.exchange(frame, RELAXED);
    const double frames = double(std::max<uint64_t>(frame > before ? frame - before : 0, 1));
    auto per = [&](uint64_t v) { return double(v) / frames; };
    auto ms_per = [&](uint64_t ns) { return double(ns) / 1e6 / frames; };

    const uint64_t sends = take(COPY_SENDS);
    const uint64_t lists = take(COPY_LISTS);
    const uint64_t copies = take(COPY_COPIES);
    const uint64_t subs = take(COPY_SUBMISSIONS);
    const uint64_t abut[2] = {take(COPY_ABUT[0]), take(COPY_ABUT[1])};
    const uint64_t most_runs = take(COPY_MOST_RUNS);

    const uint64_t takes[2] = {take(VIEW_TAKES[0]), take(VIEW_TAKES[1])};
    const uint64_t busy[2] = {take(VIEW_BUSY[0]), take(VIEW_BUSY[1])};
    const uint64_t vns[2] = {take(VIEW_NS[0]), take(VIEW_NS[1])};
    const uint64_t vlong = take(VIEW_LONGEST_NS);
    uint64_t sites[SITES];
    for (size_t i = 0; i < SITES; i++) sites[i] = take(VIEW_SITE_BUSY[i]);

    uint64_t rtakes[RELEASERS], rbusy[RELEASERS], rns[RELEASERS], rlong[RELEASERS], rleft[RELEASERS];
    for (size_t i = 0; i < RELEASERS; i++) {
        rtakes[i] = take(REL_TAKES[i]);
        rbusy[i] = take(REL_BUSY[i]);
        rns[i] = take(REL_NS[i]);
        rlong[i] = take(REL_LONGEST_NS[i]);
        rleft[i] = take(REL_LEFT[i]);
    }
    const uint64_t passes = take(PASSES);
    const uint64_t pass_ns = take(PASS_NS);
    const uint64_t pass_long = take(PASS_LONGEST_NS);
    const uint64_t drops = take(DROPS);
    const uint64_t drops_under = take(DROPS_UNDER);
    const uint64_t drops_under_ns = take(DROPS_UNDER_NS);

    std::string by_releaser;
    for (size_t i = 0; i < RELEASERS; i++) {
        if (rtakes[i] == 0 && rleft[i] == 0) continue;
        if (!by_releaser.empty()) by_releaser += "; ";
        by_releaser += std::format(
            "{} {:.1f} takes, {:.2f} contended, {:.3f} ms waited, longest {:.3f} ms, {:.2f} left to the holder",
            RELEASER_NAMES[i], per(rtakes[i]), per(rbusy[i]), ms_per(rns[i]), double(rlong[i]) / 1e6, per(rleft[i]));
    }
    logf(Level::Info, TARGET,
         "render locks (VICIOUS_RENDER_LOCKS) per frame, {} ({:.1f} s, {:.0f} frames): COPY QUEUE {:.1f} sends, {:.1f} "
         "lists (runs, an ExecuteCommandLists each) over {:.1f} submissions with copies ({:.2f} runs a submission, most "
         "{}), {:.0f} copies, abutting the one before in destination and source {:.1f} as sent and {:.1f} sorted within "
         "runs; VIEW LOCK {:.0f} takes (submitting thread {:.0f}, others {:.0f}; counted in steps of 256 a thread), {:.1f} "
         "contended (submitting {:.1f}, others {:.1f}; for draws {:.1f}, other makes {:.1f}, unmake {:.1f}, record writes "
         "{:.1f}), {:.3f} ms waited (submitting {:.3f}, others {:.3f}), longest {:.3f} ms; RELEASE LOCK {}; {:.1f} passes "
         "held {:.3f} ms, longest pass {:.3f} ms; retired objects dropped {:.1f}, of them under a pass {:.1f} taking {:.3f} "
         "ms",
         when, double(ms) / 1e3, frames, per(sends), per(lists), per(subs),
         subs > 0 ? double(lists) / double(subs) : 0.0, most_runs, per(copies), per(abut[0]), per(abut[1]),
         per(takes[0] + takes[1]), per(takes[1]), per(takes[0]), per(busy[0] + busy[1]), per(busy[1]), per(busy[0]),
         per(sites[0]), per(sites[1]), per(sites[2]), per(sites[3]), ms_per(vns[0] + vns[1]), ms_per(vns[1]),
         ms_per(vns[0]), double(vlong) / 1e6, by_releaser.empty() ? std::string("no takes") : by_releaser,
         per(passes), ms_per(pass_ns), double(pass_long) / 1e6, per(drops), per(drops_under),
         ms_per(drops_under_ns));
}

void maybe_line() {
    const uint64_t now = epoch_ms();
    uint64_t last = LINE_MS.load(RELAXED);
    if (now - std::min(now, last) >= 5000 && LINE_MS.compare_exchange_strong(last, now, RELAXED))
        line(now - std::min(now, last), "the last 5 s");
}

void at_exit() {
    const uint64_t now = epoch_ms();
    const uint64_t last = LINE_MS.exchange(now, RELAXED);
    line(now - std::min(now, last), "at exit, since the last line");
    logf(Level::Info, TARGET,
         "render locks (VICIOUS_RENDER_LOCKS): summary at exit: the longest view-lock wait {:.3f} ms, the longest "
         "release-lock wait {:.3f} ms",
         double(VIEW_LONGEST_RUN_NS.load(RELAXED)) / 1e6, double(REL_LONGEST_RUN_NS.load(RELAXED)) / 1e6);
}

// (destination, source, at, offset, length)
using Key = std::array<uint64_t, 5>;

bool abuts(const Key& a, const Key& b) { return a[0] == b[0] && a[1] == b[1] && a[2] + a[4] == b[2] && a[3] + a[4] == b[3]; }

// The host's copy_send of submission `number`: its runs' copies, before they
// are sent.
void copies(uint64_t number, const uint64_t* keys, const uint64_t* runs, size_t n_runs) {
    if (!on()) return;
    CLASS = SUBMITTING;
    COPY_SENDS.fetch_add(1, RELAXED);
    COPY_LISTS.fetch_add(n_runs, RELAXED);
    if (COPY_LAST_NUMBER.exchange(number, RELAXED) != number) {
        COPY_SUBMISSIONS.fetch_add(1, RELAXED);
        COPY_RUNS_THIS.store(0, RELAXED);
    }
    const uint64_t now = COPY_RUNS_THIS.fetch_add(n_runs, RELAXED) + n_runs;
    raise_to(COPY_MOST_RUNS, now);
    uint64_t total = 0, in_order = 0, sorted_n = 0;
    std::vector<Key> run;
    size_t at = 0;
    for (size_t r = 0; r < n_runs; r++) {
        const size_t len = size_t(runs[r]);
        total += len;
        run.clear();
        for (size_t i = 0; i < len; i++, at++) {
            Key k;
            for (size_t w = 0; w < 5; w++) k[w] = keys[at * 5 + w];
            run.push_back(k);
        }
        for (size_t i = 1; i < run.size(); i++)
            if (abuts(run[i - 1], run[i])) in_order++;
        std::sort(run.begin(), run.end(), [](const Key& a, const Key& b) {
            return std::tie(a[0], a[1], a[3]) < std::tie(b[0], b[1], b[3]);
        });
        for (size_t i = 1; i < run.size(); i++)
            if (abuts(run[i - 1], run[i])) sorted_n++;
    }
    COPY_COPIES.fetch_add(total, RELAXED);
    COPY_ABUT[0].fetch_add(in_order, RELAXED);
    COPY_ABUT[1].fetch_add(sorted_n, RELAXED);
    maybe_line();
}

// A take of the view table's lock at `site` (the C++ view heap takes it, and
// tells it with the switch on): counted, and a contended one timed.
void view_take(uint32_t site, bool contended, uint64_t waited_ns) {
    const size_t cls = CLASS;
    // Counted per thread, added every 256 takes (eight threads would
    // otherwise share one counter's line tens of thousands of times a frame).
    const uint32_t n = TAKES + 1;
    if (n >= 256) {
        VIEW_TAKES[cls].fetch_add(n, RELAXED);
        TAKES = 0;
    } else {
        TAKES = n;
    }
    if (contended) {
        VIEW_BUSY[cls].fetch_add(1, RELAXED);
        VIEW_NS[cls].fetch_add(waited_ns, RELAXED);
        raise_to(VIEW_LONGEST_NS, waited_ns);
        raise_to(VIEW_LONGEST_RUN_NS, waited_ns);
        VIEW_SITE_BUSY[std::min(size_t(site), SITES - 1)].fetch_add(1, RELAXED);
    }
}

}  // namespace

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

// ---- the C exports (`renderlocks`) ----

extern "C" {

int32_t vicious_gpu_renderlocks_on(void) { return on() ? 1 : 0; }

void vicious_gpu_renderlocks_copies(uint64_t number, const uint64_t* keys, const uint64_t* runs, size_t n_runs) {
    copies(number, keys, runs, n_runs);
}

// The release lock (the queue's) is about to be taken for
// releaser `by` (only called with the switch on).
void vicious_gpu_renderlocks_release_take(size_t by) { REL_TAKES[releaser(by)].fetch_add(1, RELAXED); }

uint64_t vicious_gpu_renderlocks_now_ns(void) { return now_ns(); }

// The contended take that began at `began` got the lock: counted and timed;
// its wait in microseconds for the frame-rate line's count.
uint64_t vicious_gpu_renderlocks_release_waited(size_t by, uint64_t began) {
    const size_t b = releaser(by);
    const uint64_t now = now_ns();
    const uint64_t ns = now > began ? now - began : 0;
    REL_BUSY[b].fetch_add(1, RELAXED);
    REL_NS[b].fetch_add(ns, RELAXED);
    raise_to(REL_LONGEST_NS[b], ns);
    raise_to(REL_LONGEST_RUN_NS, ns);
    return ns / 1000;
}

// VICIOUS_OPT_RELEASE_HELD: releaser `by` found the lock held and left.
void vicious_gpu_renderlocks_release_left(size_t by) {
    if (on()) REL_LEFT[releaser(by)].fetch_add(1, RELAXED);
}

// A pass of the queue's release_held under the release lock begins (none
// with the switch off: 0).
uint64_t vicious_gpu_renderlocks_pass_begin(void) {
    if (!on()) return 0;
    IN_PASS = true;
    return std::max<uint64_t>(now_ns(), 1);
}

void vicious_gpu_renderlocks_pass_end(uint64_t began) {
    if (began == 0) return;
    IN_PASS = false;
    const uint64_t now = now_ns();
    const uint64_t ns = now > began ? now - began : 0;
    PASSES.fetch_add(1, RELAXED);
    PASS_NS.fetch_add(ns, RELAXED);
    raise_to(PASS_LONGEST_NS, ns);
    maybe_line();
}

// `n` retired objects about to be dropped (the host's bury and retire):
// counted, and timed when under a pass (their start; 0 when not timed).
uint64_t vicious_gpu_renderlocks_dropping(size_t n) {
    if (!on() || n == 0) return 0;
    DROPS.fetch_add(n, RELAXED);
    if (!IN_PASS) return 0;
    return std::max<uint64_t>(now_ns(), 1);
}

void vicious_gpu_renderlocks_dropped(uint64_t began, uint64_t n) {
    if (began == 0) return;
    const uint64_t now = now_ns();
    DROPS_UNDER.fetch_add(n, RELAXED);
    DROPS_UNDER_NS.fetch_add(now > began ? now - began : 0, RELAXED);
}

// The C++ view heap (cpp\gpu\descriptor\host.cpp).
void vicious_gpu_renderlocks_view_take(uint32_t site, int32_t contended, uint64_t waited_ns) {
    view_take(site, contended != 0, waited_ns);
}

}  // extern "C"
