// `VICIOUS_HOST_STALL=report`: the host calls of the layer that make or
// destroy kernel objects, timed one by one (report only; no behaviour
// change; off by default, then one cached load per hook).
//
// Why: the 100-420 ms frames are a recording thread off the processor inside
// the first-use making of a small title buffer's host copy, and the reaper
// stalls 50-279 ms in plain releases beside about half of them. What the
// blocked call waits on is not named. This names it: for every timed call of
// 20 ms or more, at once (rate-limited), its kind, size, thread class, wall
// time against the thread's processor time, how many other creations and
// releases were in flight when it began and how many finished during it, and
// a memory snapshot at its end (both video-memory segments' use and budget,
// free RAM, commit charge, the process's page faults across the call).
//
// Hooks (by function, as lines move): the host's shared_buffer (creation and
// map timed apart), card_mapped_buffer_as, uav_buffer, uav_buffer_in_heap
// (the heap), uav_buffer_from (placed), upload_buffer; the memory module's
// heaps (a heap, and a buffer placed); the reaper (each release of a slice,
// in place of the slice); the host's retire / retire_reaped / bury (drops
// where they are, timed as one batch); the mirror's lost copies (a copy made
// and dropped); the copy slabs' standing heaps (off the frame).
//
// Lines: one at once per call of 20 ms+ (at most SAID_MOST a window, the
// rest counted); every 5 s with the frame-rate line, counts and ms by kind,
// how many over 5 / 20 / 100 ms by kind, makes by thread class, the three
// longest, copies lost; at exit, the run's. frames.csv: five columns at the
// end of every row, in this order: host_make_n, host_make_ms,
// host_make_long_ms, host_release_long_ms, copy_lost_n (HEADER).
//
// Cost: two clock reads and two thread-cycle reads a call (a cycle read is a
// system call, under a microsecond); a page-fault read a call for makes and
// lost copies (the reaper's releases take the count once a slice of 256;
// drops where retired are not read); the snapshot only on calls of 20 ms+.
// The reaper releases about 3,000 objects a frame: about 1 ms a frame of the
// reaper's own thread time.

#include "gpu/commands/hoststall.h"

#include <windows.h>

#include <psapi.h>

#include <intrin.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupresent.h"
#include "bridge/gpustall.h"
#include "bridge/gpuviews.h"
#include "gpu/commands/stall.h"
#include "gpu/common.h"

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::hoststall";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

// The columns at the end of each frames.csv row, in this order.
constexpr std::string_view HEADER = ",host_make_n,host_make_ms,host_make_long_ms,host_release_long_ms,copy_lost_n";
constexpr size_t COLUMNS = 5;

constexpr const char* KIND_NAMES[HOSTSTALL_KINDS] = {
    "PC-memory committed buffer",
    "its map",
    "card-memory mapped buffer",
    "card-memory committed buffer",
    "card heap of its own",
    "card buffer placed in it",
    "upload memory",
    "heap of placed buffers",
    "buffer placed in one",
    "reaper release",
    "drop where retired (batch)",
    "copy made and lost (drop)",
    "copy slabs' standing heap",
};

constexpr const char* CLASS_NAMES[HOSTSTALL_CLASSES] = {
    "recording", "render", "submit", "reaper", "copy-slab worker", "other title", "other", "buffer-ahead worker",
};

bool releases(Kind k) { return k == Kind::ReaperRelease || k == Kind::InlineDrop || k == Kind::CopyLost; }

bool on() {
    static const bool report = [] {
        const std::string v = env("VICIOUS_HOST_STALL");
        std::string_view t = v;
        while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.remove_prefix(1);
        while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\r' || t.back() == '\n'))
            t.remove_suffix(1);
        const bool yes = t == "report" || t == "1";
        if (yes)
            logf(Level::Info, TARGET,
                 "VICIOUS_HOST_STALL=report: host create and release calls timed (report only); a line at once for "
                 "each of 20 ms+, one every 5 s, one at exit, and columns {} at the end of frames.csv",
                 HEADER.substr(1));
        return yes;
    }();
    return report;
}

// A role this thread said it has (hoststall_set_role); 0xff none.
thread_local uint8_t ROLE = 0xff;
// The reaper: the page-fault count at the start of its slice.
thread_local std::optional<uint64_t> SLICE_FAULTS;
// The class a frame-path hook saw this thread in (hoststall_seen); 0xff none.
thread_local uint8_t SEEN = 0xff;

uint8_t class_now() {
    if (ROLE != 0xff) return ROLE;
    if (SEEN != 0xff) return SEEN;
    switch (vicious_gpu_split_this_class()) {
    case 3: return C_RECORDING;
    case 4: return C_RENDER;
    case 5: return C_SUBMIT;
    case 1: return C_OTHER_TITLE;
    case 2: return C_OTHER;
    default: break;
    }
    switch (vicious_gpu_wcdemand_thread_class()) {
    case 1: return C_RENDER;
    case 2: return C_RECORDING;
    case 3: return C_SUBMIT;
    case 0:
    case 4:
    case 5: return C_OTHER_TITLE;
    default: return C_OTHER;
    }
}

// ------------------------------------------------------------ system reads

uint64_t thread_cycles() {
    ULONG64 c = 0;
    return QueryThreadCycleTime(GetCurrentThread(), &c) ? uint64_t(c) : 0;
}

// The TSC's rate (QueryThreadCycleTime counts at it); none for the first
// half second after the first ask.
std::optional<double> tsc_hz() {
    struct Start {
        uint64_t tsc;
        Clock::time_point at;
    };
    static const Start start{__rdtsc(), Clock::now()};
    const double seconds = std::chrono::duration<double>(Clock::now() - start.at).count();
    if (seconds < 0.5) return std::nullopt;
    const uint64_t now = __rdtsc();
    return double(now > start.tsc ? now - start.tsc : 0) / seconds;
}

uint64_t page_faults() {
    PROCESS_MEMORY_COUNTERS c{};
    c.cb = sizeof(c);
    K32GetProcessMemoryInfo(GetCurrentProcess(), &c, c.cb);
    return c.PageFaultCount;
}

// Free physical RAM, commit charge and commit limit, in bytes.
std::array<uint64_t, 3> system_memory() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    if (!GlobalMemoryStatusEx(&m)) return {0, 0, 0};
    return {m.ullAvailPhys, m.ullTotalPageFile > m.ullAvailPageFile ? m.ullTotalPageFile - m.ullAvailPageFile : 0,
            m.ullTotalPageFile};
}

// ------------------------------------------------------------ counters

// Creations and releases under way now (all threads).
std::atomic<uint32_t> IN_MAKE{0};
std::atomic<uint32_t> IN_RELEASE{0};
// Timed calls finished since the start.
std::atomic<uint64_t> DONE{0};

// Per kind: calls, ns, over 5 / 20 / 100 ms; in the window and the run.
constexpr size_t K_N = 0, K_NS = 1, K_5 = 2, K_20 = 3, K_100 = 4, KS = 5;
std::atomic<uint64_t> WINDOW[HOSTSTALL_KINDS][KS];
std::atomic<uint64_t> RUN[HOSTSTALL_KINDS][KS];
// Makes (not releases) by thread class: calls, ns; window and run.
std::atomic<uint64_t> CLASS_WINDOW[HOSTSTALL_CLASSES][2];
std::atomic<uint64_t> CLASS_RUN[HOSTSTALL_CLASSES][2];
// Copies lost: this frame, the window, the run.
std::atomic<uint64_t> LOST[3];
// This frame: makes, make ns, longest make ns, longest release ns.
std::atomic<uint64_t> FRAME[4];
// Calls of 20 ms+ said and not said, in the window; the run's 20 ms+.
std::atomic<uint32_t> SAID{0};
std::atomic<uint64_t> UNSAID{0};
std::atomic<uint64_t> LONG_RUN{0};
// At most this many calls of 20 ms+ are said at once in a window.
constexpr uint32_t SAID_MOST = 40;

// A long call, for the three longest.
struct Long {
    uint64_t ns = 0;
    std::optional<uint64_t> cpu_ns;
    Kind kind = Kind::SharedCreate;
    uint64_t size = 0;
    uint8_t cls = 0;
};
std::mutex LONGEST_LOCK;
// Never destroyed: timed calls can end on threads still running at exit.
std::vector<Long>& LONGEST = *new std::vector<Long>();
std::vector<Long>& LONGEST_RUN = *new std::vector<Long>();
// The third-longest ns of the window (a call shorter skips the lock).
std::atomic<uint64_t> THIRD{0};

uint64_t keep_longest(std::vector<Long>& v, const Long& l) {
    v.push_back(l);
    std::sort(v.begin(), v.end(), [](const Long& a, const Long& b) { return a.ns > b.ns; });
    if (v.size() > 3) v.resize(3);
    return v.size() == 3 ? v[2].ns : 0;
}

// The calling thread as the log names it: its name ("unnamed" without one)
// and its number.
std::pair<std::string, std::string> thread_text() {
    const std::string t = vicious::core::log_thread_text();
    const size_t space = t.rfind(' ');
    if (space == std::string::npos) return {t, std::string()};
    return {t.substr(0, space), t.substr(space + 1)};
}

// ------------------------------------------------------------ frames.csv

std::atomic<uint32_t> LAST[COLUMNS];

// ------------------------------------------------------------ lines

std::string longest_text(const std::vector<Long>& v) {
    if (v.empty()) return "none of 1 ms+";
    std::string out;
    for (const Long& l : v) {
        if (!out.empty()) out += "; ";
        out += std::format("{:.3f} ms {} {:.1f} KiB on {}{}", double(l.ns) / 1e6, KIND_NAMES[size_t(l.kind)],
                           double(l.size) / 1024.0, CLASS_NAMES[l.cls],
                           l.cpu_ns ? std::format(" (processor {:.0f} %)",
                                                  double(*l.cpu_ns) * 100.0 / double(std::max<uint64_t>(l.ns, 1)))
                                    : std::string());
    }
    return out;
}

using KindTable = std::array<std::array<uint64_t, KS>, HOSTSTALL_KINDS>;
using ClassTable = std::array<std::array<uint64_t, 2>, HOSTSTALL_CLASSES>;

void line(std::string_view what, const KindTable& k, const ClassTable& c, uint64_t lost,
          const std::vector<Long>& longest, std::string_view extra) {
    std::string kinds, classes;
    for (size_t i = 0; i < HOSTSTALL_KINDS; i++) {
        if (k[i][K_N] == 0) continue;
        if (!kinds.empty()) kinds += ", ";
        kinds += std::format("{} {} ({:.1f} ms; over 5 / 20 / 100 ms: {} / {} / {})", KIND_NAMES[i], k[i][K_N],
                             double(k[i][K_NS]) / 1e6, k[i][K_5], k[i][K_20], k[i][K_100]);
    }
    for (size_t i = 0; i < HOSTSTALL_CLASSES; i++) {
        if (c[i][0] == 0) continue;
        if (!classes.empty()) classes += ", ";
        classes += std::format("{} {} ({:.1f} ms)", CLASS_NAMES[i], c[i][0], double(c[i][1]) / 1e6);
    }
    logf(Level::Info, TARGET,
         "host stall (VICIOUS_HOST_STALL) {}: by kind: {}; makes by thread class: {}; copies made and lost {}; "
         "longest: {}{}",
         what, kinds.empty() ? std::string("none") : kinds, classes.empty() ? std::string("none") : classes, lost,
         longest_text(longest), extra);
}

void at_exit() {
    static std::atomic<bool> done{false};
    if (done.exchange(true, RELAXED)) return;
    KindTable k{};
    ClassTable c{};
    for (size_t i = 0; i < HOSTSTALL_KINDS; i++)
        for (size_t j = 0; j < KS; j++) k[i][j] = RUN[i][j].load(RELAXED);
    for (size_t i = 0; i < HOSTSTALL_CLASSES; i++)
        for (size_t j = 0; j < 2; j++) c[i][j] = CLASS_RUN[i][j].load(RELAXED);
    std::vector<Long> longest;
    {
        std::lock_guard<std::mutex> hold(LONGEST_LOCK);
        longest = LONGEST_RUN;
    }
    line("summary at exit, the whole run", k, c, LOST[2].load(RELAXED), longest,
         std::format("; the run's longest call of 20 ms+ {:.3f} ms", double(LONG_RUN.load(RELAXED)) / 1e6));
}

}  // namespace

bool hoststall_on() { return on(); }

void hoststall_set_role(uint8_t role) { ROLE = role; }

void hoststall_reaper_slice() {
    if (on()) SLICE_FAULTS = page_faults();
}

void hoststall_copy_lost() {
    if (!on()) return;
    for (auto& c : LOST) c.fetch_add(1, RELAXED);
}

void hoststall_seen(uint8_t cls) {
    if (SEEN == 0xff && (on() || vicious_gpu_copyslab_card_counting() != 0)) SEEN = cls;
}

bool hoststall_frame_thread() {
    const uint8_t c = class_now();
    return c == C_RECORDING || c == C_RENDER || c == C_SUBMIT;
}

bool hoststall_ahead_worker() { return ROLE == C_AHEAD_WORKER; }

HostStallTimed hoststall_begin(Kind kind, uint64_t size) {
    HostStallTimed t;
    if (!on() || size_t(kind) >= HOSTSTALL_KINDS) return t;
    if (releases(kind)) {
        t.others_make_ = IN_MAKE.load(RELAXED);
        t.others_release_ = IN_RELEASE.fetch_add(1, RELAXED);
    } else {
        t.others_make_ = IN_MAKE.fetch_add(1, RELAXED);
        t.others_release_ = IN_RELEASE.load(RELAXED);
    }
    // Page faults: read a call for makes and lost copies; the reaper's
    // releases take their slice's count; drops where retired are not read
    // (many and short; their line says "not read").
    if (kind == Kind::ReaperRelease) {
        t.has_faults_ = SLICE_FAULTS.has_value();
        t.faults_ = SLICE_FAULTS.value_or(0);
    } else if (kind != Kind::InlineDrop) {
        t.has_faults_ = true;
        t.faults_ = page_faults();
    }
    t.kind_ = kind;
    t.size_ = size;
    t.began_ = Clock::now();
    t.cycles_ = thread_cycles();
    t.done_at_ = DONE.load(RELAXED);
    t.live_ = true;
    return t;
}

void HostStallTimed::end() {
    if (!live_) return;
    live_ = false;
    const uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - began_).count());
    const uint64_t now_cycles = thread_cycles();
    const uint64_t cycles = now_cycles > cycles_ ? now_cycles - cycles_ : 0;
    const bool release = releases(kind_);
    if (release)
        IN_RELEASE.fetch_sub(1, RELAXED);
    else
        IN_MAKE.fetch_sub(1, RELAXED);
    const uint64_t done_now = DONE.fetch_add(1, RELAXED);
    const size_t k = size_t(kind_);
    auto add = [&](size_t i, uint64_t n) {
        WINDOW[k][i].fetch_add(n, RELAXED);
        RUN[k][i].fetch_add(n, RELAXED);
    };
    add(K_N, 1);
    add(K_NS, ns);
    if (ns >= 5'000'000) add(K_5, 1);
    if (ns >= 20'000'000) add(K_20, 1);
    if (ns >= 100'000'000) add(K_100, 1);
    const uint8_t cls = class_now();
    if (release) {
        raise_to(FRAME[3], ns);
    } else {
        FRAME[0].fetch_add(1, RELAXED);
        FRAME[1].fetch_add(ns, RELAXED);
        raise_to(FRAME[2], ns);
        for (auto* c : {&CLASS_WINDOW, &CLASS_RUN}) {
            (*c)[cls][0].fetch_add(1, RELAXED);
            (*c)[cls][1].fetch_add(ns, RELAXED);
        }
    }
    if (ns < 1'000'000) return;
    std::optional<uint64_t> cpu_ns;
    if (auto hz = tsc_hz()) cpu_ns = uint64_t(double(cycles) * 1e9 / *hz);
    const Long long_call{ns, cpu_ns, kind_, size_, cls};
    if (ns > THIRD.load(RELAXED)) {
        std::lock_guard<std::mutex> hold(LONGEST_LOCK);
        THIRD.store(keep_longest(LONGEST, long_call), RELAXED);
    }
    if (ns < 20'000'000) return;
    raise_to(LONG_RUN, ns);
    {
        std::lock_guard<std::mutex> hold(LONGEST_LOCK);
        keep_longest(LONGEST_RUN, long_call);
    }
    if (SAID.fetch_add(1, RELAXED) >= SAID_MOST) {
        UNSAID.fetch_add(1, RELAXED);
        return;
    }
    // The snapshot at its end.
    const std::optional<uint64_t> faults =
        has_faults_ ? std::optional<uint64_t>([&] {
            const uint64_t f = page_faults();
            return f > faults_ ? f - faults_ : 0;
        }())
                    : std::nullopt;
    const auto [avail, commit, limit] = system_memory();
    auto mb = [](uint64_t b) { return b >> 20; };
    uint64_t groups[8] = {};
    const std::string video_text =
        vicious_gpu_video_memory_groups(groups) != 0
            ? std::format("card memory in use {} MB of a budget of {} MB ({}), PC memory shared with the card in use {} "
                          "MB of {} MB",
                          mb(groups[1]), mb(groups[0]), groups[1] > groups[0] ? "OVER the budget" : "under the budget",
                          mb(groups[5]), mb(groups[4]))
            : std::string("video memory not read");
    const std::string cpu_text =
        cpu_ns ? std::format("{:.3f} ms on the processor ({:.0f} %)", double(*cpu_ns) / 1e6,
                             double(*cpu_ns) * 100.0 / double(ns))
               : std::string("processor time not read yet (first half second)");
    const auto [name, id] = thread_text();
    std::string faults_text;
    if (faults && kind_ == Kind::ReaperRelease)
        faults_text = std::format("{} (since its reaper slice began)", *faults);
    else if (faults)
        faults_text = std::format("{}", *faults);
    else
        faults_text = "not read";
    logf(Level::Info, TARGET,
         "host stall (VICIOUS_HOST_STALL): {} of {:.1f} KiB took {:.3f} ms on a {} thread ({}, id {}); {}; when it began "
         "{} other creations and {} other releases were under way, {} timed calls finished during it; at its end: {}; "
         "free RAM {} MB, commit charge {} MB of a limit of {} MB; page faults of the process across it {}",
         KIND_NAMES[k], double(size_) / 1024.0, double(ns) / 1e6, CLASS_NAMES[cls], name, id, cpu_text, others_make_,
         others_release_, done_now > done_at_ ? done_now - done_at_ : 0, video_text, mb(avail), mb(commit), mb(limit),
         faults_text);
}

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

namespace {

// A timed call as a number (the C callers' token): boxed; 0 when not timed.
uint64_t begin_token(uint32_t kind, uint64_t size) {
    if (kind >= HOSTSTALL_KINDS || !hoststall_on()) return 0;
    HostStallTimed t = hoststall_begin(Kind(kind), size);
    if (!t) return 0;
    return uint64_t(reinterpret_cast<uintptr_t>(new HostStallTimed(static_cast<HostStallTimed&&>(t))));
}

void end_token(uint64_t token) {
    if (token) delete reinterpret_cast<HostStallTimed*>(uintptr_t(token));
}

}  // namespace

// ---- the C exports (`hoststall`) ----

extern "C" {

int32_t vicious_gpu_hoststall_on(void) { return hoststall_on() ? 1 : 0; }
const char* vicious_gpu_hoststall_header(void) { return HEADER.data(); }

void vicious_gpu_hoststall_seen(uint8_t cls) { hoststall_seen(cls); }

// At each present, before frames.csv takes its row.
void vicious_gpu_hoststall_frame(void) {
    if (!hoststall_on()) return;
    static std::atomic<bool> hooked{false};
    if (!hooked.load(RELAXED) && !hooked.exchange(true)) stall_on_exit(at_exit);
    uint64_t f[4];
    for (size_t i = 0; i < 4; i++) f[i] = FRAME[i].exchange(0, RELAXED);
    const uint64_t lost = LOST[0].exchange(0, RELAXED);
    const float v[COLUMNS] = {float(f[0]), float(f[1]) / 1e6f, float(f[2]) / 1e6f, float(f[3]) / 1e6f, float(lost)};
    for (size_t i = 0; i < COLUMNS; i++) {
        uint32_t bits;
        std::memcpy(&bits, &v[i], 4);
        LAST[i].store(bits, RELAXED);
    }
}

int32_t vicious_gpu_hoststall_columns(float out[5]) {
    if (!hoststall_on()) return 0;
    for (size_t i = 0; i < COLUMNS; i++) {
        const uint32_t bits = LAST[i].load(RELAXED);
        std::memcpy(&out[i], &bits, 4);
    }
    return 1;
}

// Every 5 s with the frame-rate line.
void vicious_gpu_hoststall_report(void) {
    if (!hoststall_on()) return;
    KindTable k{};
    ClassTable c{};
    for (size_t i = 0; i < HOSTSTALL_KINDS; i++)
        for (size_t j = 0; j < KS; j++) k[i][j] = WINDOW[i][j].exchange(0, RELAXED);
    for (size_t i = 0; i < HOSTSTALL_CLASSES; i++)
        for (size_t j = 0; j < 2; j++) c[i][j] = CLASS_WINDOW[i][j].exchange(0, RELAXED);
    const uint64_t lost = LOST[1].exchange(0, RELAXED);
    std::vector<Long> longest;
    {
        std::lock_guard<std::mutex> hold(LONGEST_LOCK);
        longest.swap(LONGEST);
    }
    THIRD.store(0, RELAXED);
    SAID.store(0, RELAXED);
    const uint64_t unsaid = UNSAID.exchange(0, RELAXED);
    const std::string extra =
        unsaid > 0 ? std::format("; {} calls of 20 ms+ not said one by one (over {})", unsaid, SAID_MOST) : std::string();
    line("the last 5 s", k, c, lost, longest, extra);
}

// The C++ modules' old names (cpp\gpu\mirror, cpp\gpu\memory).
uint64_t vicious_gpu_hoststall_begin(uint32_t kind, uint64_t size) { return begin_token(kind, size); }
void vicious_gpu_hoststall_end(uint64_t began) { end_token(began); }
void vicious_gpu_hoststall_copy_lost(void) { hoststall_copy_lost(); }
void vicious_gpu_hoststall_set_role(uint8_t role) { hoststall_set_role(role); }
int32_t vicious_gpu_hoststall_frame_thread(void) { return hoststall_frame_thread() ? 1 : 0; }
int32_t vicious_gpu_hoststall_ahead_worker(void) { return hoststall_ahead_worker() ? 1 : 0; }

// The memory module's heaps (cpp\gpu\memory\shared.h): kinds 7 and 8 only.
void* vicious_gpu_stall_begin(uint32_t kind, uint64_t size) {
    if (kind != uint32_t(Kind::PiecesHeap) && kind != uint32_t(Kind::PiecesPlaced)) return nullptr;
    return reinterpret_cast<void*>(uintptr_t(begin_token(kind, size)));
}
void vicious_gpu_stall_end(void* token) { end_token(uint64_t(reinterpret_cast<uintptr_t>(token))); }

int32_t vicious_gpu_frame_thread(void) { return hoststall_frame_thread() ? 1 : 0; }

}  // extern "C"
