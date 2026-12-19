// Diagnostics: our calls into the system's virtual-memory functions (the
// write watch, protection changes, queries, reads and writes of our own
// process) and the phases of a submission they are made in.
//
// Under Wine every one of these calls takes the process's one lock over
// its memory map, which the title's changes of mapping hold across their
// wineserver requests (2,400 changes a frame while the world streams, 1.9 s
// a frame "under way" in one run). A call that walks a handful of pages
// then waits a millisecond or more. What a submission costs is then the
// number of such calls rather than the bytes copied: in that run the
// process ran 1.5 s of processor time in a 3.6 s frame. These counters say
// how much of each phase of a submission is spent in those calls, and how
// many there are, so that what an engine hook would spare can be counted
// in calls.
//
// Without VICIOUS_DIAGNOSTICS every call here is nothing.
#include "gpu/mirror/shared.h"

namespace vicious::gpu::mirror {

#ifdef VICIOUS_DIAGNOSTICS
namespace {

constexpr const char* TARGET = "vicious_gpu::vmcalls";

constexpr size_t KINDS = 11;
constexpr const char* KIND_NAMES[KINDS] = {
    "write watch",
    "write watch failing",
    "protect",
    "query",
    "read",
    "write",
    "map (runtime)",
    "unmap (runtime)",
    "placeholder split (runtime)",
    "placeholder split failing (runtime)",
    "read in place (no call)",
};

constexpr size_t PHASES = 16;
constexpr const char* PHASE_NAMES[PHASES] = {
    "outside submissions (all threads)",
    "submission: before preparing",
    "submission: one asking",
    "submission: refreshes and other steps",
    "submission: snapshots",
    "submission: card copies sent up",
    "submission: waiting for the card",
    "submission: copying back",
    "the pass over the heap's views (a recording thread)",
    "submission: waiting for the relay to land flights",
    "the relay thread landing flights",
    "submission: refreshes, of one copy before shader-written ranges of it are declared",
    "submission: refreshes, flushes of fewer than four copies",
    "submission: refreshes, flushes spread over threads",
    "submission: steps of ours, title buffer copies and fills on the CPU",
    "submission: shader-written ranges declared",
};

// How many return addresses of the title's direct XMemMapPhysicalPages
// calls are counted apart; the others are counted together.
constexpr size_t CALLERS = 4;

using Counter = std::atomic<uint64_t>;

// Per phase and kind: calls, microseconds, calls of a millisecond or more,
// their microseconds.
Counter calls_[PHASES][KINDS][4];
// Per phase: wall microseconds on the submitting thread (exclusive of the
// phases entered inside it).
Counter wall_[PHASES];
// Per phase: write-watch askings not made because the memory is a known view.
Counter spared_[PHASES];
// The runtime's reports of views mapped or unmapped (one per view a change
// of mapping takes away or maps): reports, bytes, microseconds of our
// bookkeeping in them.
Counter remapped_[3];
// The runtime's scattered mappings: calls, pages, runs; pages mapped where
// they were shown already; splits not made as the range was a known
// placeholder, those mappings failing.
Counter mappings_[6];
// Return addresses of the title's direct XMemMapPhysicalPages calls counted
// apart, claimed in turn (0 free); the title's image.
std::atomic<size_t> callers_[CALLERS];
std::atomic<size_t> image_{0};
// Changes of mapping by origin: scattered mappings, the title's direct calls
// from each of `callers_`, from elsewhere. Each: map calls, pages mapped,
// clear calls, pages cleared.
Counter origins_[CALLERS + 2][4];
// Guarded blocks whose aliases were released, protection changes that gave
// aliases write access back.
Counter aliases_[2];
// The longest call since the last report, microseconds, and its kind.
Counter longest_[2];

// The thread's phase and since when (0: none yet).
struct Now {
    uint8_t phase = 0;
    int64_t since = 0;
};
thread_local Now now_;

int64_t ticks() { return std::chrono::steady_clock::now().time_since_epoch().count(); }
uint64_t micros(int64_t from, int64_t to) {
    using D = std::chrono::steady_clock::duration;
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(D(to - from)).count());
}

uint8_t switch_to(uint8_t p) {
    int64_t t = ticks();
    uint8_t was = now_.phase;
    if (now_.since != 0 && was != 0) wall_[was].fetch_add(micros(now_.since, t), std::memory_order_relaxed);
    now_.phase = p;
    now_.since = t;
    return was;
}

}  // namespace
#endif

void vm_count(Vm kind, uint64_t us) {
#ifdef VICIOUS_DIAGNOSTICS
    constexpr auto R = std::memory_order_relaxed;
    size_t k = size_t(kind);
    if (k >= KINDS) return;
    Counter* c = calls_[now_.phase][k];
    c[0].fetch_add(1, R);
    c[1].fetch_add(us, R);
    if (us >= 1000) {
        c[2].fetch_add(1, R);
        c[3].fetch_add(us, R);
    }
    if (atomic_raise(longest_[0], us) < us) longest_[1].store(k, R);
#else
    (void)kind;
    (void)us;
#endif
}

uint64_t vm_clock() {
#ifdef VICIOUS_DIAGNOSTICS
    return uint64_t(ticks());
#else
    return 0;
#endif
}

void vm_count_since(Vm kind, uint64_t started) {
#ifdef VICIOUS_DIAGNOSTICS
    vm_count(kind, micros(int64_t(started), ticks()));
#else
    (void)kind;
    (void)started;
#endif
}

uint64_t vm_micros_since(uint64_t started) {
#ifdef VICIOUS_DIAGNOSTICS
    return micros(int64_t(started), ticks());
#else
    (void)started;
    return 0;
#endif
}

void vm_spared() {
#ifdef VICIOUS_DIAGNOSTICS
    spared_[now_.phase].fetch_add(1, std::memory_order_relaxed);
#endif
}

Remapped::Remapped(size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    remapped_[0].fetch_add(1, std::memory_order_relaxed);
    remapped_[1].fetch_add(len, std::memory_order_relaxed);
    started = uint64_t(ticks());
#else
    (void)len;
#endif
}

Remapped::~Remapped() {
#ifdef VICIOUS_DIAGNOSTICS
    remapped_[2].fetch_add(micros(int64_t(started), ticks()), std::memory_order_relaxed);
#endif
}

void vm_aliases_released(size_t opened) {
#ifdef VICIOUS_DIAGNOSTICS
    aliases_[0].fetch_add(1, std::memory_order_relaxed);
    aliases_[1].fetch_add(opened, std::memory_order_relaxed);
#else
    (void)opened;
#endif
}

uint8_t vm_enter(Phase p) {
#ifdef VICIOUS_DIAGNOSTICS
    return switch_to(uint8_t(p));
#else
    (void)p;
    return 0;
#endif
}

void vm_back(uint8_t was) {
#ifdef VICIOUS_DIAGNOSTICS
    switch_to(was);
#else
    (void)was;
#endif
}

#ifdef VICIOUS_DIAGNOSTICS
namespace {

void report(double frames) {
    constexpr auto R = std::memory_order_relaxed;
    watch_calls_report(frames);
    auto per = [&](uint64_t v) { return double(v) / frames; };
    uint64_t all[4] = {};
    for (size_t p = 0; p < PHASES; p++) {
        uint64_t wall = wall_[p].exchange(0, R);
        uint64_t spared = spared_[p].exchange(0, R);
        std::vector<std::string> text;
        uint64_t inside = 0;
        for (size_t k = 0; k < KINDS; k++) {
            uint64_t v[4];
            for (size_t i = 0; i < 4; i++) v[i] = calls_[p][k][i].exchange(0, R);
            if (v[0] == 0) continue;
            inside += v[1];
            for (size_t i = 0; i < 4; i++) all[i] += v[i];
            text.push_back(std::format("{} {:.0f} calls {:.1f} ms ({:.1f} of a ms or more, {:.1f} ms)", KIND_NAMES[k],
                                       per(v[0]), per(v[1]) / 1e3, per(v[2]), per(v[3]) / 1e3));
        }
        if (spared > 0) text.push_back(std::format("write-watch askings spared as known views {:.0f}", per(spared)));
        if (wall == 0 && text.empty()) continue;
        std::string joined;
        for (size_t i = 0; i < text.size(); i++) joined += (i ? ", " : "") + text[i];
        logf(Level::Debug, TARGET, "  memory-map calls per frame, {}: {} {:.1f} ms in the calls; {}", PHASE_NAMES[p],
             p == 0 ? std::string("(no wall time counted),")
                    : std::format("{:.1f} ms on the submitting thread,", per(wall) / 1e3),
             per(inside) / 1e3, text.empty() ? std::string("none") : joined);
    }
    uint64_t views = remapped_[0].exchange(0, R), bytes = remapped_[1].exchange(0, R),
             us = remapped_[2].exchange(0, R);
    logf(Level::Debug, TARGET,
         "  views mapped or unmapped by the runtime per frame: {:.0f} ({:.1f} MB), our bookkeeping in them {:.1f} ms "
         "(with \"changes of title memory's mapping\": views per change)",
         per(views), per(bytes) / 1e6, per(us) / 1e3);
    uint64_t m[6];
    for (size_t i = 0; i < 6; i++) m[i] = mappings_[i].exchange(0, R);
    logf(Level::Debug, TARGET,
         "  the runtime's mappings per frame: {:.0f} scattered mappings of {:.0f} pages in {:.0f} runs of addresses "
         "that follow one another (a run goes to the system as one change); {:.0f} pages mapped where they were "
         "shown already (left as they are)",
         per(m[0]), per(m[1]), per(m[2]), per(m[3]));
    logf(Level::Debug, TARGET,
         "  placeholder splits per frame: {:.0f} not made because the range was known to be exactly one placeholder "
         "(the view mapped with no split: one call, not two); {:.0f} of those mappings failed all the same and were "
         "split and mapped again (a wrong belief; expected near 0); the splits made are \"placeholder split "
         "(runtime)\" above, \"failing\" where the range was one placeholder already or lay over several",
         per(m[4]), per(m[5]));
    size_t image = image_.load(R);
    size_t callers[CALLERS];
    for (size_t i = 0; i < CALLERS; i++) callers[i] = callers_[i].load(R);
    for (size_t o = 0; o < CALLERS + 2; o++) {
        uint64_t c[4];
        for (size_t i = 0; i < 4; i++) c[i] = origins_[o][i].exchange(0, R);
        if (c[0] + c[2] == 0) continue;
        std::string from;
        if (o == 0) {
            from = "XMemMapPhysicalPages called by XMemMapPhysicalPagesScatter (one call per page)";
        } else if (o - 1 < CALLERS) {
            size_t at = callers[o - 1];
            from = image != 0 && at >= image
                       ? std::format("XMemMapPhysicalPages called by the title, returning to title+{:#x}", at - image)
                       : std::format("XMemMapPhysicalPages called by the title, returning to {:#x}", at);
        } else {
            from = std::format("XMemMapPhysicalPages called by the title from other places (past the first {})",
                               CALLERS);
        }
        logf(Level::Debug, TARGET,
             "  changes of title memory's mapping per frame, from {}: {:.0f} calls mapping {:.0f} pages, {:.0f} calls "
             "clearing {:.0f} pages",
             from, per(c[0]), per(c[1]), per(c[2]), per(c[3]));
    }
    uint64_t released = aliases_[0].exchange(0, R), opened = aliases_[1].exchange(0, R);
    logf(Level::Debug, TARGET,
         "  guards given up because the runtime remapped title memory (title_memory_remapped) per frame: {:.0f} "
         "guarded blocks whose aliases were released (release_aliases), {:.0f} protection changes giving those "
         "aliases write access back",
         per(released), per(opened));
    uint64_t longest = longest_[0].exchange(0, R);
    uint64_t lk = longest_[1].load(R);
    const char* kind = lk < KINDS ? KIND_NAMES[lk] : "?";
    logf(Level::Debug, TARGET,
         "  memory-map calls per frame, all: {:.0f} calls {:.1f} ms, {:.1f} of a ms or more ({:.1f} ms); the longest "
         "{:.1f} ms ({})",
         per(all[0]), per(all[1]) / 1e3, per(all[2]), per(all[3]) / 1e3, double(longest) / 1e3, kind);
}

}  // namespace
#endif

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

void vicious_gpu_vmcalls_count(uint32_t kind, uint64_t us) { vm_count(Vm(kind), us); }

void vicious_gpu_vmcalls_mapping_note(size_t what, uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    if (what < 6) mappings_[what].fetch_add(n, std::memory_order_relaxed);
#else
    (void)what;
    (void)n;
#endif
}

void vicious_gpu_vmcalls_mapping_change(int32_t scatter, size_t at, size_t image, int32_t map, uint64_t pages) {
#ifdef VICIOUS_DIAGNOSTICS
    constexpr auto R = std::memory_order_relaxed;
    size_t o = 0;
    if (!scatter) {
        image_.store(image, R);
        // The first CALLERS addresses seen keep a slot each.
        size_t slot = CALLERS;
        if (at != 0) {
            for (size_t i = 0; i < CALLERS; i++) {
                size_t expected = 0;
                if (callers_[i].compare_exchange_strong(expected, at, R, R) || expected == at) {
                    slot = i;
                    break;
                }
            }
        }
        o = 1 + slot;
    }
    size_t i = map ? 0 : 2;
    origins_[o][i].fetch_add(1, R);
    origins_[o][i + 1].fetch_add(pages, R);
#else
    (void)scatter;
    (void)at;
    (void)image;
    (void)map;
    (void)pages;
#endif
}

void vicious_gpu_vmcalls_report(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    report(frames);
#else
    (void)frames;
#endif
}

}  // extern "C"
