// The window's picture: the swap chain made at the title's first present
// and kept at the window's size, each present's copy or draw of the title's
// planes into a buffer of it, and the frame meter that counts what was
// presented, says the frame lines every second and every five, and keeps
// the window's caption. The window itself: hostwindow.cpp.
#include "gpu/host/hostshow.h"
#include "gpu/host/sendgather.h"

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#ifdef VICIOUS_PGO_TRAIN
#include <pgobootrun.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "bridge/gpupick.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpupresent.h"
#include "bridge/gpudraw.h"
#include "bridge/gpudrawtables.h"
#include "bridge/gpumem.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpurender.h"
#include "bridge/gpuresource.h"
#include "core/bothways.h"
#include "core/calltimes.h"
#include "core/text.h"
#include "gpu/host/frametiming.h"
#include "gpu/mips/mips.h"
#include "gpu/diag/flicker.h"
#include "gpu/diag/heat.h"
#include "gpu/diag/picturewatch.h"
#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

namespace vicious::gpu::host::show {

std::atomic<size_t> SHOWN_IN{0};
std::atomic<int32_t> FULLSCREEN{0};

std::string trim(std::string_view text) {
    constexpr std::string_view BLANKS = " \t\n\v\f\r";
    const size_t from = text.find_first_not_of(BLANKS);
    if (from == std::string_view::npos) return {};
    return std::string(text.substr(from, text.find_last_not_of(BLANKS) - from + 1));
}

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

using Clock = std::chrono::steady_clock;

// A span of time in seconds (whole seconds plus the nanoseconds).
double secs_f64(Clock::duration d) {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();
    return double(ns / 1'000'000'000) + double(ns % 1'000'000'000) / 1e9;
}

// The same, in single precision (`as_secs_f32`).
float secs_f32(Clock::duration d) {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();
    return float(ns / 1'000'000'000) + float(ns % 1'000'000'000) / 1e9f;
}

// An instant as the frame CSV counts time: nanoseconds since the first one
// given.
uint64_t ns(Clock::time_point at) {
    static const Clock::time_point base = at;
    if (at <= base) return 0;
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(at - base).count());
}

// The format the swap chain presents a picture of `format` in.
std::optional<DXGI_FORMAT> swap_format(DXGI_FORMAT format) {
    const int f = int(format);
    if (f >= 27 && f <= 32) return DXGI_FORMAT_R8G8B8A8_UNORM;
    if (f == 87 || f == 90 || f == 91) return DXGI_FORMAT_B8G8R8A8_UNORM;
    if (f >= 23 && f <= 25) return DXGI_FORMAT_R10G10B10A2_UNORM;
    if (f >= 9 && f <= 14) return DXGI_FORMAT_R16G16B16A16_FLOAT;
    return std::nullopt;
}

// The swap chain's buffers (4 break frame generation's pacing on some cards).
constexpr UINT BUFFERS = 2;

// Whether the swap chain was made to present without waiting for the
// screen's refresh and with tearing allowed (the system says it can:
// DXGI_FEATURE_PRESENT_ALLOW_TEARING). A present that names it goes to the
// screen when it is made, which a screen of variable refresh follows; one
// that does not is held to the fixed refresh, in a window as on the whole
// screen. Set where the swap chain is made.
std::atomic<bool> TEARING{false};

// The swap chain's flags, at its making and at every resize (which must name
// them again).
UINT swap_chain_flags() { return TEARING.load(RELAXED) ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0; }

// What a host call that came back with nothing shows as its error.
HostError empty_error() { return HostError{S_OK, {}}; }

// A size as the lines write it: `(w, h)`.
std::string debug_size(Size s) { return std::format("({}, {})", s.first, s.second); }

bool hoststall_on() {
    static const bool on = vicious_gpu_hoststall_on() != 0;
    return on;
}

bool stallstacks_on() {
    static const bool on = vicious_gpu_stallstacks_on() != 0;
    return on;
}

// VICIOUS_STALL_STACKS: the swap chain's present call, timed while it lives
// (present_call_ms).
class PresentCallTimed {
public:
    PresentCallTimed() {
        if (stallstacks_on()) at_ = vicious_gpu_stallstacks_timed_begin(2);
    }
    PresentCallTimed(const PresentCallTimed&) = delete;
    PresentCallTimed& operator=(const PresentCallTimed&) = delete;
    ~PresentCallTimed() {
        if (at_ != 0) vicious_gpu_stallstacks_timed_end(2, at_);
    }

private:
    uint64_t at_ = 0;
};

uint64_t frame_now() { return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(RELAXED); }

// The resource side's counters (`vicious_gpu_resource_counter`): 0 depth
// textures with unordered access, 1 twins, 2 depth planes.
uint64_t resource_load(uint32_t which, uint32_t slot) { return vicious_gpu_resource_counter(which, slot, 0, 0); }
uint64_t resource_take(uint32_t which, uint32_t slot) { return vicious_gpu_resource_counter(which, slot, 1, 0); }

// The host copies' counters (`vicious_gpu_shadow_counter`): 1 small copies,
// 2 mapped windows, 3 mapped reads, 4 bytes at risk, 6 merges that settled.
uint64_t shadow_load(uint32_t which, size_t slot) { return vicious_gpu_shadow_counter(which, slot, 0, 0); }
uint64_t shadow_take(uint32_t which, size_t slot) { return vicious_gpu_shadow_counter(which, slot, 1, 0); }

// A host list of the presenter's: dropped as the layer drops the lists it
// owns, after any pass of the heap's views over it.
struct ListDrop {
    void operator()(HostList* list) const {
        draw::heap_pass_join(list);
        delete list;
    }
};
using OwnList = std::unique_ptr<HostList, ListDrop>;

// The frame CSV (VICIOUS_BENCH_CSV): ended when the meter goes.
struct BenchClose {
    void operator()(void* log) const { vicious_gpu_framelog_close(log); }
};

// ---- the profiler's plots ----

// The profiler's plots, at each present: the frame's time and its share of
// counters, some of which the lines below take every second or every five
// (diagnostics builds). Each is read at every present and the difference
// plotted; a counter taken by a line counts from 0 again.
constexpr size_t PLOTTED = 17;
constexpr size_t TAKEN_EACH_SECOND[7] = {2, 4, 5, 6, 7, 8, 9};
#ifdef VICIOUS_DIAGNOSTICS
constexpr size_t TAKEN_BY_LINES[7] = {10, 11, 12, 13, 14, 15, 16};
#endif

class Plots {
public:
    Plots() : last_(read()) {}

    // A frame was presented: its plots.
    void frame() {
#ifdef VICIOUS_TRACY
        const std::array<uint64_t, PLOTTED> now = read();
        double d[PLOTTED];
        for (size_t i = 0; i < PLOTTED; i++) d[i] = double(now[i] > last_[i] ? now[i] - last_[i] : 0);
        last_ = now;
        const Clock::time_point at = Clock::now();
        if (at_) plot("frame ms", secs_f64(at - *at_) * 1e3);
        at_ = at;
        plot("draws", d[0]);
        plot("dispatches", d[1]);
        plot("draws dropped", d[2]);
        plot("pipelines being made", double(vicious_gpu_pipeline_making()));
        plot("submissions", d[3]);
        plot("submissions: preparing ms", d[4] / 1e3);
        plot("submissions: waiting for the card ms", d[5] / 1e3);
        plot("copies ms", d[6] / 1e3);
        plot("copies MB", d[7] / 1e6);
        plot("copying back ms", d[8] / 1e3);
        plot("copying back MB", d[9] / 1e6);
#ifdef VICIOUS_DIAGNOSTICS
        plot("title copies", d[10]);
        plot("title copies MB", d[11] / 1e6);
        plot("refreshes", d[12]);
        plot("refreshes MB", d[13] / 1e6);
        plot("list calls", d[14]);
        plot("list calls ms", d[15] / 1e6);
        plot("write-watch askings ms", d[16] / 1e3);
#endif
#endif
    }

    // The counters `which` were taken (set to 0) by a line.
    void taken(std::span<const size_t> which) {
        for (size_t i : which) last_[i] = 0;
    }

private:
    static std::array<uint64_t, PLOTTED> read() {
        std::array<uint64_t, PLOTTED> v{};
#ifdef VICIOUS_TRACY
        v[0] = vicious_gpu_draw_drawn();
        v[1] = vicious_gpu_draw_dispatched();
        v[2] = vicious_gpu_draw_dropped_now();
        v[3] = STARTED.load(RELAXED);
        v[4] = SUBMISSION_US[0].load(RELAXED);
        v[5] = SUBMISSION_US[1].load(RELAXED);
        for (size_t i = 0; i < 2; i++) v[6 + i] = PREPARING[i].load(RELAXED);
        v[8] = COPY_BACK[0].load(RELAXED);
        v[9] = COPY_BACK[1].load(RELAXED);
#ifdef VICIOUS_DIAGNOSTICS
        using mirror::CopyStat;
        const CopyStat counted[7] = {CopyStat::Copies,       CopyStat::CopyBytes,   CopyStat::Refreshes, CopyStat::RefreshBytes,
                                     CopyStat::RecordCalls, CopyStat::RecordNs, CopyStat::WatchUs};
        for (size_t i = 0; i < 7; i++) v[10 + i] = vicious_gpu_copystat_count(uint32_t(counted[i]));
#endif
#endif
        return v;
    }

#ifdef VICIOUS_TRACY
    // Adds `value` to the plot `name` while a profiler is connected.
    static void plot(const char* name, double value) {
        if (vicious_tracy_connected()) vicious_tracy_plot(name, value);
    }

    std::optional<Clock::time_point> at_;
#endif
    std::array<uint64_t, PLOTTED> last_{};
};

// ---- the frame meter ----

// What a frame of the frame CSV holds of the reflex stages, read for the
// present's row.
struct Stages {
    // COLUMNS of reflex (33) and room to spare.
    float ms[64];
    size_t n_values = 0;
    size_t n_extras = 0;
    int64_t wait_at = -1;
};

// The frame rate, shown in the window's caption every second and logged
// every few seconds.
class Meter {
public:
    Meter() {
        const Clock::time_point now = Clock::now();
        const uint64_t drawn = vicious_gpu_draw_drawn();
        bench_.reset(vicious_gpu_framelog_open(ns(now), drawn));
        if (vicious_gpu_framelog_times_wanted() != 0) second_times_.emplace();
        since_ = now;
        drawn_ = drawn;
        logged_ = now;
    }

    // Counts a presented frame.
    void frame(HWND hwnd);

private:
    // The line of the times between the title's presents since the last such
    // line, each taken where the present call returned: how even the frames
    // reach the screen, which the frame line's average does not say. The
    // title moves its world by the time its frame before took, so what shows
    // as uneven motion is the change from one time to the next.
    void intervals_line();

    Clock::time_point since_;
    uint32_t frames_ = 0;
    uint32_t since_code_room_ = 0;
#ifdef VICIOUS_DIAGNOSTICS
    uint64_t copy_stats_frames_ = 0;
#endif
    uint64_t drawn_ = 0;
    Clock::time_point logged_;
    // When the frame before was presented, and the times between presents
    // since the last logged line, in microseconds.
    std::optional<Clock::time_point> presented_;
    std::vector<uint32_t> intervals_;
    // The caption the window had, once read.
    std::optional<std::wstring> caption_;
    Plots plots_;
    // (VICIOUS_BENCH_CSV) The frame CSV; null when off.
    std::unique_ptr<void, BenchClose> bench_;
    // (VICIOUS_BENCH_CSV or VICIOUS_FRAME_TIMES=1) The times between presents
    // (ms) of the second so far, for the `frame times:` line.
    std::optional<std::vector<float>> second_times_;
    // The frame cap's counts at the last line (memory::framecap_ticks).
    uint64_t ticks_[4] = {};
    // Whether this meter has offered its window to the program's own end
    // (VICIOUS_EXIT_AFTER, VICIOUS_EXIT_WHEN).
    bool exit_armed_ = false;
};

void Meter::intervals_line() {
    std::vector<uint32_t> times = std::exchange(intervals_, {});
    if (times.size() >= 2) {
        std::vector<uint32_t> steps;
        steps.reserve(times.size() - 1);
        for (size_t i = 0; i + 1 < times.size(); i++)
            steps.push_back(times[i] > times[i + 1] ? times[i] - times[i + 1] : times[i + 1] - times[i]);
        std::sort(times.begin(), times.end());
        std::sort(steps.begin(), steps.end());
        const auto at = [](const std::vector<uint32_t>& sorted, double share) {
            return double(sorted[size_t(std::round(double(sorted.size() - 1) * share))]) / 1e3;
        };
        // Under a frame cap: how many of the game's ticks were there in time
        // and waited for their slot, and how many came late.
        std::string cap;
        uint64_t ticks[4] = {};
        memory::framecap_ticks(ticks);
        for (size_t i = 0; i < 4; i++) std::swap(ticks[i], ticks_[i]), ticks[i] = ticks_[i] - ticks[i];
        if (vicious_gpu_framecap_slot() != 0)
            cap = std::format("; of the game's {} ticks {} waited for their slot, {} came 2 ms late or more, {} a slot "
                              "late",
                              ticks[0], ticks[1], ticks[3], ticks[2]);
        if (const EvenBeat beat = even_beat_taken(); beat.presents != 0)
            cap += std::format("; {} of {} presents waited for the even beat, {:.1f} ms on average", beat.held,
                               beat.presents, beat.held ? double(beat.us) / beat.held / 1e3 : 0.0);
        logf(Level::Info, TARGET,
             "times between presents over {} frames: shortest {:.1f} ms, median {:.1f}, 95th percentile {:.1f}, 99th "
             "{:.1f}, longest {:.1f}; change from one to the next: median {:.1f} ms, 95th percentile {:.1f}, largest "
             "{:.1f}{}",
             times.size(), at(times, 0.0), at(times, 0.5), at(times, 0.95), at(times, 0.99), at(times, 1.0),
             at(steps, 0.5), at(steps, 0.95), at(steps, 1.0), cap);
    }
    times.clear();
    intervals_ = std::move(times);
}

void Meter::frame(HWND hwnd) {
    const Clock::time_point now = Clock::now();
    // The streaming pressure's step (cardmem), once a frame.
    vicious_gpu_cardmem_pressure_tick();
    if (presented_) {
        const Clock::duration between = now - *presented_;
        const auto us = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(between).count());
        intervals_.push_back(uint32_t(std::min<uint64_t>(us, UINT32_MAX)));
        // The long-frame lines (cpp\gpu\memory\frametime.cpp).
        const uint64_t sums[4] = {SUBMISSION_US[0].load(RELAXED), SUBMISSION_US[1].load(RELAXED),
                                  PREPARING[0].load(RELAXED), COPY_BACK[0].load(RELAXED)};
        vicious_gpu_frametime_present(us, sums);
        if (second_times_) second_times_->push_back(secs_f32(between) * 1000.0f);
    }
    presented_ = now;
    // VICIOUS_REFLEX_SLEEP: the stages of the frame (none, one load, unset).
    Stages stages;
    const auto age = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - now).count());
    const bool staged = vicious_gpu_reflex_stages(age, stages.ms, std::size(stages.ms), &stages.n_values,
                                                  &stages.n_extras, &stages.wait_at) != 0;
    if (hoststall_on()) vicious_gpu_hoststall_frame();  // VICIOUS_HOST_STALL: the same
    vicious_gpu_copyslab_frame();                       // the copies' standing heaps start at the first
    core::calltimes::frame();   // VICIOUS_CALL_TIMES: frames counted, the lines' thread started once
    memline::start();           // VICIOUS_MEMORY_LINE: the minute line's thread started once
    frametiming::frame();       // VICIOUS_FRAME_TIMING: the upscale and present pairs read, a line a real frame
    vicious_gpu_place_frame();  // VICIOUS_SUBMIT_TIMES: frames counted, the lines every 5 s
    if (bench_) {
        const vicious_gpu_framelog_stages row{stages.ms, stages.n_values, stages.ms + stages.n_values, stages.n_extras,
                                              stages.wait_at};
        vicious_gpu_framelog_present(bench_.get(), ns(now), vicious_gpu_draw_drawn(), staged ? &row : nullptr);
    }
    if (!exit_armed_) {
        exit_armed_ = true;
        vicious_gpu_framelog_arm_exit(reinterpret_cast<size_t>(hwnd));
    }
#ifdef VICIOUS_DIAGNOSTICS
    logf(Level::Trace, "vicious_gpu::frame", "present: counted token={}", frame_now());
    vicious_gpu_copystat_presented();
    diag::flicker_frame();
    diag::heat_watch();
    core::choice_frame(ns(now), vicious_gpu_draw_drawn());
#endif
    frames_++;
#ifdef VICIOUS_DIAGNOSTICS
    copy_stats_frames_++;
#endif
    plots_.frame();
    vicious_gpu_perf_frame();
    if (cardzones::times()) vicious_gpu_cardzones_frame();
    // VICIOUS_ALIAS_SHARE=report|verify|textures.
    vicious_gpu_poolheap_line();
    if (++since_code_room_ % 256 == 0) vicious_gpu_pipeline_code_room_tick();
    vicious_gpu_pipeline_tryout_presented();
    const Clock::duration elapsed = Clock::now() - since_;
    if (elapsed < std::chrono::seconds(1)) return;
    const uint64_t drawn = vicious_gpu_draw_drawn();
    const double frames = double(frames_);
    const double fps = frames / secs_f64(elapsed);
    const double ms = secs_f64(elapsed) * 1000.0 / frames;
    const double draws = double(drawn - drawn_) / frames;
    since_ = Clock::now();
    frames_ = 0;
    drawn_ = drawn;
    if (second_times_ && !second_times_->empty()) {
        vicious_gpu_framelog_times_line(second_times_->data(), second_times_->size());
        second_times_->clear();
    }
    // Of a frame, ms preparing submissions and ms waiting for the GPU.
    const double cpu = double(SUBMISSION_US[0].exchange(0, RELAXED)) / 1000.0 / frames;
    const double gpu = double(SUBMISSION_US[1].exchange(0, RELAXED)) / 1000.0 / frames;
    const double copy_ms = double(PREPARING[0].exchange(0, RELAXED)) / 1e3 / frames;
    const double copy_mb = double(PREPARING[1].exchange(0, RELAXED)) / 1e6 / frames;
    const double back_ms = double(COPY_BACK[0].exchange(0, RELAXED)) / 1e3 / frames;
    const double back_mb = double(COPY_BACK[1].exchange(0, RELAXED)) / 1e6 / frames;
    const double dropped = double(vicious_gpu_draw_take_dropped()) / frames;
    const double empty_lists = double(vicious_gpu_allocators_dropped_take()) / frames;
#ifdef VICIOUS_PGO_TRAIN
    // The counts of the way here (loading, pipelines made) go into a file of their own that the build
    // does not read (vicious-loading!1.pgc), once play has been steady for two looks: what is hot is
    // what play runs.
    static int steady = 0;
    static auto kept = std::chrono::steady_clock::now();
    if (steady < 0 && std::chrono::steady_clock::now() - kept >= std::chrono::seconds(20)) {
        // Hut burns down at the end, nobody carries tally out. So carry it out each 20 s, pile by pile; who picks the
        // piles later picks those of the hunt, not of the walk there.
        kept = std::chrono::steady_clock::now();
        PogoAutoSweepA("drive");
        log(Level::Info, TARGET, "profile: 20 s of play written");
    } else if (steady >= 0) {
        steady = draws >= 500.0 && dropped == 0.0 && vicious_gpu_pipeline_making() <= 4 ? steady + 1 : 0;
        if (steady == 2) {
            steady = -1;
            kept = std::chrono::steady_clock::now();
            PogoAutoSweepA("loading");
            log(Level::Info, TARGET, "profile: the counts start here, play is steady");
        }
    }
#endif
    plots_.taken(TAKEN_EACH_SECOND);
    const double indirect = double(vicious_gpu_list_take_indirect()) / frames;
    // The lines below are a debug log's: a release works none of them out.
    const bool debug = enabled(Level::Debug, TARGET);
    if (debug) {
        {
            const auto m = [](size_t i) { return shadow_load(2, i); };
            const auto c = [](size_t i) { return SCRATCH_ON_CARD[i].load(RELAXED); };
            logf(Level::Debug, TARGET,
                 "buffers in the card's memory that the CPU maps (GPU upload heaps), since the start: windows outside "
                 "buffers {} MB alive ({} made, {} left in the PC's memory for room), {} declarations of shader writes to "
                 "them (the CPU reads those over the bus); list scratch {} chunks {} MB",
                 m(0) >> 20, m(1), m(2), m(3), c(0), c(1) >> 20);
            double r[5];
            for (size_t i = 0; i < 5; i++) r[i] = double(shadow_take(3, i)) / 1e6 / frames;
            logf(Level::Debug, TARGET,
                 "  read by the CPU from copies mapped in the card's memory (write-combined, over the bus; each megabyte "
                 "costs some tens of milliseconds), MB per frame: snapshots of declared ranges {:.3f}, the compare after "
                 "the card {:.3f}, the landing's merges {:.3f}, diagnostics {:.3f}",
                 r[0], r[1], r[3], r[4]);
        }
        {
            uint64_t r[8];
            for (size_t i = 0; i < 8; i++) r[i] = shadow_take(4, i);
            logf(Level::Debug, TARGET,
                 "  shader-written bytes at risk since the last line (each kind warned the first 8 times): declared ranges "
                 "released while a flight in the air still declared them {} (diagnostics builds), released twice by one "
                 "landing {}, snapshots given back with parts not yet taken {}, compares or merges that found no snapshot "
                 "{}, merges left with title memory not there {}; snapshot parts taken {}; 4 KiB pieces of our writes into "
                 "title memory that failed {}",
                 r[0], r[1], r[2], r[4], r[5], r[6], r[7]);
        }
        late_line(frames);
    }
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_queues_line(frames);
    vicious_gpu_safecopy_steps_line(frames);
    vicious_gpu_fillclose_line(frames);
    vicious_gpu_constcheck_line(frames);
    vicious_gpu_passrec_line(frames);
    vicious_gpu_drawstat_line(frames);
    vicious_gpu_stage_line(frames);
    vicious_gpu_list_dispatch_x_line(frames);
    vicious_gpu_skinstat_line(frames);
    vicious_gpu_nullviews_line(frames);
#endif
    vicious_gpu_perf_second(card_clock_line(frames, ms));
    if (vicious_gpu_hostmem_second() != 0) vicious_gpu_poolheap_reset_line();
    if (debug) vicious_gpu_heapfeed_line(frames);
    copy_line(frames);
    presents_ahead_line();
    vicious_gpu_shadow_back_line(frames);
    if (debug) {
        const double passes = double(CARD_PASSES[0].exchange(0, RELAXED)) / frames;
        const double pieces = double(CARD_PASSES[1].exchange(0, RELAXED)) / frames;
        const double compares = double(CARD_PASSES[2].exchange(0, RELAXED)) / frames;
        if (passes + compares > 0.0) {
            logf(Level::Debug, TARGET,
                 "our passes over copies in the card's memory per frame: {:.0f} hash passes over {:.0f} pieces after "
                 "ranges were sent up, {:.0f} compare passes",
                 passes, pieces, compares);
        }
    }
    {
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_texture_unfed_line(frames);
#endif
        uint64_t remaps[3] = {};
        if (debug) vicious_gpu_watch_remaps_take(remaps);
        const double changes = double(remaps[0]) / 1.0 / frames;
        const double waiting = double(remaps[1]) / 1e3 / frames;
        const double under_way = double(remaps[2]) / 1e3 / frames;
        if (changes > 0.0) {
            uint64_t calls[12] = {};
            vicious_gpu_watch_view_calls_take(calls);
            double c[12];
            for (size_t i = 0; i < 12; i++) c[i] = double(calls[i]) / frames;
            const double maps = c[0], mapped = c[1], unmaps = c[2], unmapped = c[3], cuts = c[4], again = c[5],
                         faults = c[6], late_faults = c[7], section = c[8], place = c[9], singly = c[10], joined = c[11];
            logf(Level::Debug, TARGET,
                 "changes of title memory's mapping per frame: {:.0f}, {:.1f} ms of them waiting for reads in place, "
                 "{:.1f} ms under way (each holds the bytes it changes); views mapped {:.1f} showing {:.1f} pages, "
                 "taken away {:.1f} showing {:.1f} pages, of them {:.1f} for a part only ({:.1f} pages mapped again) "
                 "and {:.1f} to be mapped again as part of a longer view; views that ended short of the pages asked "
                 "for: {:.1f} at a page of another section, {:.1f} at a page not at the next place of the section, "
                 "{:.1f} pages mapped one by one over placeholders that would not join; title threads' faults in such "
                 "a gap: {:.2f} waited out, {:.2f} that found the address mapped again; views alive now {}",
                 changes, waiting, under_way, maps, mapped, unmaps, unmapped, cuts, again, joined, section, place,
                 singly, faults, late_faults, vicious_gpu_watch_views_alive());
        }
        // The layer's allocator makes no such changes: its own line.
        vicious_gpu_pager_line(frames);
        mips::line(frames);
        vicious_gpu_slotfree_line(frames);
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_shows_line();
        vicious_gpu_tableslots_line(frames);
#endif
    }
    // Passes over the heap's buffer views for shaders that pick them by index.
    const double picked = double(vicious_gpu_draw_heap_buffer_passes.exchange(0, RELAXED)) / frames;
    const double picked_ms = double(vicious_gpu_draw_heap_buffer_micros.exchange(0, RELAXED)) / 1e3 / frames;
    const double picked_views = double(vicious_gpu_draw_heap_pass_views[0].exchange(0, RELAXED)) / frames;
    const double picked_copies = double(vicious_gpu_draw_heap_pass_views[1].exchange(0, RELAXED)) / frames;
    // Copies between depth textures and their colour twins, each way.
    const double twin_to_depth = double(resource_take(1, 2)) / frames;
    const double twin_to_colour = double(resource_take(1, 3)) / frames;
    // Depth planes drawn from their twins.
    const double planes = double(resource_take(2, 0)) / frames;
    // Copies in the card's memory (the host copies' card sides).
    uint64_t card[10] = {};
    vicious_gpu_shadow_card_stats(card);
#ifdef VICIOUS_DIAGNOSTICS
    uint64_t slow[3] = {};
    vicious_gpu_watch_slow_asks(slow);
    // Over the same frames as the counts above.
    std::vector<std::pair<std::string, uint64_t>> drops;
    vicious_gpu_pipeline_take_drops(
        [](void* ctx, const uint8_t* why, size_t len, uint64_t n) {
            auto* out = static_cast<std::vector<std::pair<std::string, uint64_t>>*>(ctx);
            out->emplace_back(why ? std::string(reinterpret_cast<const char*>(why), len) : std::string(), n);
        },
        &drops);
#endif
    if (Clock::now() - logged_ >= std::chrono::seconds(5)) {
        logged_ = Clock::now();
        intervals_line();
        vicious_gpu_reflex_line();
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_descriptor_makings_line();
        logf(Level::Debug, TARGET,
             "write-watch askings of a millisecond or more: {:.1f} a frame, {:.1f} ms a frame; the longest asking "
             "{:.1f} ms",
             double(slow[0]) / frames, double(slow[1]) / 1e3 / frames, double(slow[2]) / 1e3);
#endif
        if (debug) {
            const double taken[2] = {double(shadow_take(1, 1)) / frames, double(shadow_take(1, 2)) / frames};
            double merge[4];
            for (size_t i = 0; i < 4; i++) merge[i] = double(shadow_take(6, i)) / frames;
            logf(Level::Debug, TARGET,
                 "small title buffers' copies (under the least size of a copy in the card's memory) alive: {} in the "
                 "PC's memory; per frame: {:.0f} asked for in the card's memory, {:.0f} in the PC's memory only; "
                 "settles asked by the merge of title bytes under flights' writes, per frame, by why: not "
                 "write-watched {:.2f}, the journal could not say {:.2f}, no snapshot {:.2f}, too many changed runs for "
                 "copies in the card's memory {:.2f}",
                 shadow_load(1, 0), taken[0], taken[1], merge[0], merge[1], merge[2], merge[3]);
        }
        if (debug) {
            const auto per_frame = [&](size_t i) { return double(card[i]) / frames; };
            logf(Level::Debug, TARGET,
                 "host copies in the card's memory: {} copies {} MB, their bytes from before {} MB; per frame: {:.1f} "
                 "MB sent up in {:.0f} ranges, {:.0f} pieces compared on the card, {:.0f} of them fetched ({:.1f} MB) "
                 "with {:.1f} more waits for the card ({:.1f} ms)",
                 card[7], card[8] >> 20, card[9] >> 20, per_frame(0) / 1e6, per_frame(1), per_frame(2), per_frame(3),
                 per_frame(4) / 1e6, per_frame(5), per_frame(6) / 1e3);
        }
        if (debug) vicious_gpu_made_log(frames);
        if (debug) vicious_gpu_allocators_log(frames);
        vicious_gpu_queues_log(frames);
        vicious_gpu_rt_log_switches(frames);
        if (debug) {
            double why[5];
            for (size_t i = 0; i < 5; i++) why[i] = double(vicious_gpu_draw_heap_pass_why[i].exchange(0, RELAXED)) / frames;
            // The sweep is a diagnostics build's (the draw side's pass).
#ifdef VICIOUS_DIAGNOSTICS
            uint64_t found[5];
            for (size_t i = 0; i < 5; i++) found[i] = vicious_gpu_draw_heap_sweep_found[i].load(RELAXED);
            const std::string sweep = std::format(
                "{:.0f} as the sweep's share; slots the sweep found changed that none of those had named, so far: {} "
                "whose view had ended, {} whose memory has no copy any more, {} with a copy where there was none, {} "
                "with another copy, {} reading another range of the same copy",
                why[4], found[0], found[1], found[2], found[3], found[4]);
#else
            const std::string sweep = "no sweep in this build";
#endif
            logf(Level::Debug, TARGET,
                 "buffer views picked by index, looked at per frame by what named them: {:.0f} written, {:.0f} whose "
                 "view a release ended, {:.0f} whose memory's host copies changed, {:.0f} in a pass over all of them, "
                 "{}",
                 why[0], why[1], why[2], why[3], sweep);
        }
        logf(Level::Debug, TARGET,
             "heap buffer views picked by index per frame: {:.1f} passes, {:.1f} ms, {:.0f} buffer views looked at, "
             "{:.0f} host copies refreshed; buffer views left null as the host would refuse them, so far: {}",
             picked, picked_ms, picked_views, picked_copies,
             std::atomic_ref<uint64_t>(vicious_gpu_host_refused_views).load(RELAXED));
        logf(Level::Debug, TARGET,
             "depth textures with unordered access, so far: {} made, bound as depth {} times, cleared as depth {} "
             "times, unordered views refused {} times; depth twins: {} alive, {} depth textures left without one; per "
             "frame: twin copies {:.1f} into depth textures and {:.1f} into twins, depth planes drawn from their twins "
             "{:.1f}; depth planes not given back to a twin, so far: {}",
             resource_load(0, 0), resource_load(0, 1), resource_load(0, 2), resource_load(0, 3), resource_load(1, 0),
             resource_load(1, 1), twin_to_depth, twin_to_colour, planes, resource_load(2, 1));
        logf(Level::Info, TARGET,
             "{:.1f} fps, {:.1f} ms/frame ({:.1f} ms preparing: copies {:.1f} ms {:.1f} MB; {:.1f} ms on the GPU; "
             "{:.1f} ms copying back {:.1f} MB), {:.0f} draws/frame; dropped per frame: {:.0f} without a host "
             "pipeline ({} being made), {:.0f} indirect executions; host lists with no work not sent {:.1f}",
             fps, ms, cpu, copy_ms, copy_mb, gpu, back_ms, back_mb, draws, dropped, vicious_gpu_pipeline_making(),
             indirect, empty_lists);
        limit_line();  // VICIOUS_LIMIT_LINE
        card_constant_pool_line();
        scratch_line();
        vicious_gpu_cardzones_report();
        if (hoststall_on()) vicious_gpu_hoststall_report();  // VICIOUS_HOST_STALL
        mirror::ownedslab_line();                            // the owned slabs' empty heaps let go
        vicious_gpu_heaps_ahead_report();                    // VICIOUS_HEAP_AHEAD
        vicious_gpu_shadow_memory_line();
        if (auto report = ON_EVERY_REPORT.load()) report();
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_copystat_log(double(std::exchange(copy_stats_frames_, 0)));
        const std::vector<void (*)()> reports = *ON_REPORT.lock();
        for (auto report : reports) report();
        plots_.taken(TAKEN_BY_LINES);
        for (size_t i = 0; i < drops.size() && i < 40; i++)
            logf(Level::Debug, TARGET, "draws dropped without a host pipeline: {:.1f} a frame, {}",
                 double(drops[i].second) / frames, drops[i].first);
#endif
    }
    if (!caption_) {
        // The window's own text, read without a message.
        std::wstring buffer(512, L'\0');
        const int n = InternalGetWindowText(hwnd, buffer.data(), int(buffer.size()));
        buffer.resize(size_t(std::max(n, 0)));
        caption_ = std::move(buffer);
    }
    const std::string figures = std::format(" | {:.0f} fps {:.1f} ms/frame {:.0f} draws/frame", fps, ms, draws);
    std::wstring text = L"VIcious Cycle by BvtterFvcker | " + *caption_;
    text.append(figures.begin(), figures.end());
    // Setting the text waits for the window's thread (a title thread, which
    // may not pump for a while), so a thread of ours does it and presenting
    // never waits; it takes the newest text when free. Neither is ever let
    // go: the thread runs to the process's end.
    static auto* pending = new Locked<std::optional<std::pair<HWND, std::wstring>>>();
    static std::once_flag setter;
    *pending->lock() = std::make_pair(hwnd, std::move(text));
    std::call_once(setter, [] {
        try {
            std::thread([] {
                SetThreadDescription(GetCurrentThread(), L"vicious-caption");
                for (;;) {
                    std::optional<std::pair<HWND, std::wstring>> next = std::exchange(*pending->lock(), std::nullopt);
                    if (next) {
                        SetWindowTextW(next->first, next->second.c_str());
                    } else {
                        precise_sleep(100'000'000);
                    }
                }
            }).detach();
        } catch (const std::system_error&) {
        }
    });
}

// ---- the swap chain ----

struct Presenter {
    Com<IDXGISwapChain3> swap_chain;
    uint32_t width = 0;
    uint32_t height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    OwnList copy;
    // With presents sent ahead (`late`): a list for each present in the air,
    // and the submission it last flew as (it is used again once that one has
    // finished).
    std::vector<std::pair<OwnList, uint64_t>> ahead;
    HWND hwnd = nullptr;
    Meter meter;
    // The window's client size as last seen, and since when it is that.
    Size client{0, 0};
    Clock::time_point client_since{};
    // The last client size that stood still.
    Size shape{0, 0};
    // The buffers have the window's size, not the picture's.
    bool windows_size = false;
    // The window's size was tried and refused: the picture's from then on.
    bool windows_size_refused = false;
};

// The swap chain and what goes with it, made at the first present. Never let
// go at the process's end (its threads may still present).
Locked<std::optional<Presenter>>& presenter_slot() {
    static auto* slot = new Locked<std::optional<Presenter>>();
    return *slot;
}

// A rectangle of the window's buffers.
struct Place {
    uint32_t left = 0, top = 0, width = 0, height = 0;
    bool operator==(const Place&) const = default;
};

// Where a picture of the size `picture` goes in buffers of the size
// `buffers`: the largest rectangle of its shape, in the middle, on whole
// pixels; all of them where the two shapes are within 1 % of each other.
constexpr Place place_of(Size picture, Size buffers) {
    const uint64_t wide = uint64_t(picture.first) * buffers.second, tall = uint64_t(picture.second) * buffers.first;
    const uint64_t most = std::max(wide, tall), least = std::min(wide, tall);
    if (least == 0 || (most - least) * 100 <= most) return {0, 0, buffers.first, buffers.second};
    const auto part = [](uint64_t of, uint64_t by, uint64_t over) {
        return uint32_t(std::max<uint64_t>((of * by + over / 2) / over, 1));
    };
    if (wide > tall) {
        const uint32_t height = part(buffers.first, picture.second, picture.first);
        return {0, (buffers.second - height) / 2, buffers.first, height};
    }
    const uint32_t width = part(buffers.second, picture.first, picture.second);
    return {(buffers.first - width) / 2, 0, width, buffers.second};
}
static_assert(place_of({1280, 720}, {1920, 1080}) == Place{0, 0, 1920, 1080});
static_assert(place_of({1280, 720}, {1366, 768}) == Place{0, 0, 1366, 768});
static_assert(place_of({2560, 1440}, {1920, 1200}) == Place{0, 60, 1920, 1080});
static_assert(place_of({1920, 1080}, {3440, 1440}) == Place{440, 0, 2560, 1440});

// The smallest size of the shape `shape` that a picture of the size `picture` fits in as it is; the
// picture's where the two shapes are within 1 % of each other (`place_of`).
constexpr Size around(Size picture, Size shape) {
    if (shape.first == 0 || shape.second == 0) return picture;
    const Place at = place_of(picture, shape);
    if (at == Place{0, 0, shape.first, shape.second}) return picture;
    const auto part = [](uint64_t of, uint64_t by, uint64_t over) { return uint32_t((of * by + over / 2) / over); };
    return at.left == 0 && at.width == shape.first
               ? Size{picture.first, std::max(part(picture.first, shape.second, shape.first), picture.second)}
               : Size{std::max(part(picture.second, shape.first, shape.second), picture.first), picture.second};
}
static_assert(around({1920, 1080}, {1920, 1200}) == Size{1920, 1200});
static_assert(around({1280, 720}, {1920, 1200}) == Size{1280, 800});
static_assert(around({1280, 720}, {1920, 1080}) == Size{1280, 720});
static_assert(around({1920, 1080}, {3440, 1440}) == Size{2580, 1080});
static_assert(place_of({1280, 720}, around({1280, 720}, {1920, 1200})) == Place{0, 40, 1280, 720});
static_assert(place_of({1920, 1080}, around({1920, 1080}, {3440, 1440})) == Place{330, 0, 1920, 1080});

// The picture's place in its window (vicious_gpu_hostdev_picture_place), in
// 65,535ths of the client area: left, top, width, height.
std::atomic<uint64_t> PICTURE_PLACE{0xFFFF'FFFF'0000'0000};

void picture_placed(Place at, Size buffers) {
    const auto part = [](uint32_t n, uint32_t of) { return of == 0 ? 0 : uint64_t(n) * 65535 / of; };
    const uint64_t packed = part(at.left, buffers.first) | part(at.top, buffers.second) << 16 |
                            part(at.width, buffers.first) << 32 | part(at.height, buffers.second) << 48;
    if (PICTURE_PLACE.load(RELAXED) != packed) PICTURE_PLACE.store(packed, RELAXED);
}

// The size the window's buffers are to have for a picture of the size
// `picture`: the window's own, so that nothing is left for the desktop to
// scale, once it has stood still for SETTLED. While frame generation is on or
// asked for, the picture's with room around it for the window's shape
// (`around`): the generated frames cost what the picture's size does, and the
// desktop scales the whole. A minimized window, one under LEAST pixels, or one
// whose size still changes keeps what there is.
Size buffers_size(Presenter& p, Size picture) {
    constexpr auto SETTLED = std::chrono::milliseconds(200);
    constexpr uint32_t LEAST = 64;
    if (p.windows_size_refused) return picture;
    const bool generated = vicious_gpu_dlssfg_needs_reflex() != 0;
    p.windows_size = p.windows_size && !generated;
    const Size kept = p.windows_size ? Size{p.width, p.height} : generated ? around(picture, p.shape) : picture;
    const std::optional<Size> client = client_size(p.hwnd);
    if (!client || client->first < LEAST || client->second < LEAST) return kept;
    const Clock::time_point now = Clock::now();
    if (*client != p.client) {
        p.client = *client;
        p.client_since = now;
    }
    if (now - p.client_since < SETTLED) return kept;
    p.shape = *client;
    if (generated) return around(picture, p.shape);
    p.windows_size = true;
    return *client;
}

// The swap chain for a picture of `width` x `height` in `format`, in the
// title's window or, if it made none, in one of ours.
Result<Presenter> make_presenter(const Host& host, uint32_t width, uint32_t height, DXGI_FORMAT format) {
    HWND hwnd = nullptr;
    if (const std::optional<HWND> found = title_window()) {
        hwnd = *found;
    } else {
        Result<HWND> made = window(width, height);
        if (const HostError* e = std::get_if<HostError>(&made)) return *e;
        hwnd = std::get<HWND>(made);
    }
    host.log_video_memory("right before the swap chain is made");
    Com<IDXGIFactory2> factory;
    HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(factory.put()));
    if (FAILED(hr)) return HostError{hr, {}};
    if (!factory) return empty_error();
    // With Streamline, its proxy: the swap chain made through it is
    // Streamline's, which presents and paces DLSS-G's frames.
    if (void* proxy = vicious_gpu_streamline_upgrade_factory(factory.get()))
        factory = Com<IDXGIFactory2>(static_cast<IDXGIFactory2*>(proxy));
    // Presents that the screen's refresh does not hold, where the system has
    // them.
    BOOL tearing = FALSE;
    bool asked = false;
    {
        Com<IDXGIFactory5> f5;
        if (SUCCEEDED(factory->QueryInterface(IID_PPV_ARGS(f5.put()))) && f5)
            asked = SUCCEEDED(f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof tearing));
    }
    TEARING.store(asked && tearing != FALSE, RELAXED);
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = width;
    desc.Height = height;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = BUFFERS;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Flags = swap_chain_flags();
    Com<IDXGISwapChain1> made;
    {
        // On the graphics queue: only the queue a swap chain is made on may
        // run a list that writes its buffers, and the picture is put into them
        // there.
        ID3D12CommandQueue* const queue = host.queues[queues::GRAPHICS].get();
        hr = factory->CreateSwapChainForHwnd(gather_real(queue), hwnd, &desc, nullptr, nullptr, made.put());
    }
    if (FAILED(hr)) return HostError{hr, {}};
    if (!made) return empty_error();
    Com<IDXGISwapChain3> swap_chain;
    hr = made->QueryInterface(IID_PPV_ARGS(swap_chain.put()));
    if (FAILED(hr)) return HostError{hr, {}};
    if (!swap_chain) return empty_error();
    // HDR10 where the title was told the screen is in HDR mode (hdr.cpp).
    vicious_gpu_hdr_swap_chain(swap_chain.get(), int32_t(format));
    // DXGI's own Alt+Enter puts the swap chain into its full-screen state,
    // where a flip-model swap chain presents nothing until its buffers are
    // made again for the screen; ours follow the title's picture. The layer
    // takes the key itself (alt_enter). On the factory the swap chain names
    // as its parent, which is the one whose association counts.
    {
        std::optional<HostError> refused;
        Com<IDXGIFactory1> parent;
        hr = swap_chain->GetParent(IID_PPV_ARGS(parent.put()));
        if (FAILED(hr)) {
            refused = HostError{hr, {}};
        } else if (!parent) {
            refused = empty_error();
        } else {
            hr = parent->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
            if (FAILED(hr)) refused = HostError{hr, {}};
        }
        if (refused)
            logf(Level::Warn, TARGET, "window: DXGI still handles Alt+Enter (its full-screen state shows nothing) error={}",
                 refused->text());
    }
    SHOWN_IN.store(reinterpret_cast<size_t>(hwnd), std::memory_order_release);
    caption_colours(hwnd);
    if (FULLSCREEN.load(std::memory_order_acquire) != 0) send_fullscreen();
    Result<std::unique_ptr<HostList>> list = host.new_list();
    // A list that could not be made is said by its text under E_FAIL.
    if (const HostError* e = std::get_if<HostError>(&list)) return HostError{E_FAIL, e->text()};
    OwnList copy(std::get<0>(list).release());
    copy->close();
    logf(Level::Info, TARGET, "swap chain: presenting to a window width={} height={} format={} tearing={}", width, height,
         int(format), TEARING.load(RELAXED));
    host.log_video_memory("right after the swap chain is made");
    Presenter p{std::move(swap_chain), width, height, format, std::move(copy), {}, hwnd, Meter()};
    keep_awake();
    return p;
}

// The swap chain's Present, timed for the presents sent ahead.
void present_call(const Host& host, IDXGISwapChain3* swap_chain, uint64_t flown, uint64_t air) {
    VICIOUS_GPU_ZONE("swap chain Present");
    ID3D12CommandQueue* const queue = host.queues[queues::GRAPHICS].get();
    const bool timed_on_card = frametiming::on();
    if (timed_on_card) vicious_gpu_presentq_before_present(host.device.get(), queue);
    gather_flush();
    vicious_gpu_infront_present(reinterpret_cast<void*>(SHOWN_IN.load(std::memory_order_acquire)));
    even_beat();
    const Clock::time_point called = Clock::now();
    const PresentCallTimed timed;  // VICIOUS_STALL_STACKS: present_call_ms
    // V-sync (VICIOUS_VSYNC): the present waits for the
    // screen's refresh, or for as many as a frame of the cap has
    // (screenbeat.cpp), and does not tear; off: at once, tearing allowed.
    const UINT interval = screen_beat(reinterpret_cast<HWND>(SHOWN_IN.load(std::memory_order_acquire)), swap_chain,
                                      vicious_gpu_vsync_interval());
    presented(swap_chain->Present(interval, interval != 0 ? 0 : present_flags()));
    const Clock::duration took = Clock::now() - called;
    vicious_gpu_framecap_presented(uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(took).count()));
    if (timed_on_card) {
        vicious_gpu_presentq_after_present(queue);
        gather_flush();
    }
    if (flown != 0) present_ahead(flown, air, std::chrono::duration_cast<std::chrono::microseconds>(took));
}

// A plane the title presents: its C++ host copy.
struct Shown {
    const resource::HostTexture* texture = nullptr;
};

// A plane laid over the first, with the format it is read in and its size.
struct Over {
    Shown plane;
    DXGI_FORMAT viewed = DXGI_FORMAT_UNKNOWN;
    uint32_t width = 0;
    uint32_t height = 0;
};

// Shows `shown`, a title texture's host copy, as frame `frame` (saved if
// captures are on), with the planes `given` laid over it in their order
// (planes.cpp). The picture has the size of the first one, the title's back
// buffer; a larger plane (the interface) is drawn scaled down once with an
// area filter. It is drawn at the window's size, its shape kept
// (buffers_size, place_of). The title has handed them to
// the display, which on the host is the common layout: the copy and the
// draws read them there, bracketed like any of the layer's own at a
// submission if they are not. None if nothing was shown; else, in
// diagnostics builds, whether the frame was black.
std::optional<bool> present(const Host& host, Shown shown, std::span<const Shown> given, uint64_t frame) {
    VICIOUS_GPU_ZONE("present: copy and Present");
    // Told HDR, the title hands its interface first and its picture after it:
    // the picture (ten bits a channel or more) goes first here and the
    // interface over it.
    std::vector<Shown> reordered;
    if (vicious_gpu_hdr_told() != 0 && !given.empty()) {
        const auto deep = [](const Shown& s) {
            const int f = int(s.texture->texture->GetDesc().Format);
            return (f >= 23 && f <= 25) || (f >= 9 && f <= 14);
        };
        if (!deep(shown)) {
            reordered.assign(given.begin(), given.end());
            for (Shown& s : reordered)
                if (deep(s)) {
                    std::swap(s, shown);
                    break;
                }
            given = reordered;
        }
    }
    ID3D12Resource* texture = shown.texture->texture.get();
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    const std::optional<DXGI_FORMAT> format = swap_format(desc.Format);
    if (!format) {
        logf(Level::Warn, TARGET, "present: a picture of this format cannot be presented format={}", int(desc.Format));
        return std::nullopt;
    }
    // The planes laid over the first, each with the format it is read in:
    // its own as the window has it.
    std::vector<Over> over;
    for (const Shown& plane : given) {
        const D3D12_RESOURCE_DESC of = plane.texture->texture->GetDesc();
        const std::optional<DXGI_FORMAT> viewed = swap_format(of.Format);
        if (!viewed) {
            static std::atomic<bool> once{false};
            if (!once.exchange(true, RELAXED))
                logf(Level::Warn, TARGET, "present: a plane of this format is not shown (said once) format={}",
                     int(of.Format));
            continue;
        }
        over.push_back(Over{plane, *viewed, uint32_t(of.Width), of.Height});
    }
    const Size picture{uint32_t(desc.Width), desc.Height};
    if (!over.empty()) {
        static std::atomic<bool> once{false};
        if (!once.exchange(true, RELAXED)) {
            std::string sizes;
            for (const Over& plane : over) sizes += debug_size({plane.width, plane.height});
            logf(Level::Debug, TARGET,
                 "present: the title presents more than one plane; the later ones are blended over the first first={} "
                 "over={} frame={}",
                 debug_size(picture), sizes, frame);
        }
    }
    auto held = presenter_slot().lock();
    std::optional<Presenter>& slot = *held;
    // The window the swap chain was made for can be destroyed after it (the
    // title's first window can go a few frames in and another take its
    // place). Presents to a dead window show nothing, so the visible one
    // stayed white: make the swap chain again for the current window.
    if (slot && !window_alive(slot->hwnd)) {
        logf(Level::Warn, TARGET,
             "swap chain: its window was destroyed; making it again for the title's current window hwnd={} frame={}",
             static_cast<const void*>(slot->hwnd), frame);
        // As before a resize: nothing of ours still holds a back buffer.
        settle_now(WHY_SYNC);
        vicious_gpu_dlssfg_before_resize();
        // Not the window shown in any more: until a swap chain is made for
        // another, the helpers that read it find none.
        SHOWN_IN.store(0, std::memory_order_release);
        exclusive_let_go(slot->swap_chain.get());
        slot.reset();
    }
    if (!slot) {
        Result<Presenter> made = make_presenter(host, picture.first, picture.second, *format);
        if (const HostError* e = std::get_if<HostError>(&made)) {
            logf(Level::Warn, TARGET, "swap chain: not made error={}", e->text());
            return std::nullopt;
        }
        slot.emplace(std::move(std::get<Presenter>(made)));
    }
    Presenter& p = *slot;
    switch (const Turn turn = exclusive_turn(p.swap_chain.get(), p.hwnd)) {
        case Turn::Show: break;
        case Turn::Wait: return std::nullopt;
        case Turn::Taken: vicious_gpu_hdr_swap_chain(p.swap_chain.get(), int32_t(p.format)); break;
        case Turn::Remake: p.width = p.height = 0; break;
        default: {
            // As before a resize: nothing holds a back buffer.
            settle_now(WHY_SYNC);
            static std::atomic<uint32_t> held_back{0};
            if (vicious_gpu_dlssfg_before_resize() == 0 && held_back.fetch_add(1, RELAXED) < 120) return std::nullopt;
            held_back.store(0, RELAXED);
            exclusive_ask(p.swap_chain.get(), p.hwnd, turn);
            return std::nullopt;
        }
    }
    Size asked = buffers_size(p, picture);
    if (p.width != asked.first || p.height != asked.second || p.format != *format) {
        // Presents sent ahead hold back buffers until they have run.
        settle_now(WHY_SYNC);
        // Frame generation that did not switch off still holds the buffers:
        // this frame is not shown and the next one asks again.
        static std::atomic<uint32_t> refused{0};
        if (vicious_gpu_dlssfg_before_resize() == 0 && refused.fetch_add(1, RELAXED) < 120) {
            if (refused.load(RELAXED) == 1)
                log(Level::Warn, TARGET,
                    "swap chain: frame generation did not switch off; the new size waits for it (120 frames at most)");
            return std::nullopt;
        }
        refused.store(0, RELAXED);
        // No back buffer is held; every submission was waited for.
        const auto resize = [&] {
            const HRESULT hr =
                p.swap_chain->ResizeBuffers(BUFFERS, asked.first, asked.second, *format, swap_chain_flags());
            if (FAILED(hr))
                logf(Level::Warn, TARGET, "swap chain: not resized error={} width={} height={}", error_text(hr),
                     asked.first, asked.second);
            return SUCCEEDED(hr);
        };
        bool resized = resize();
        if (!resized && asked != picture) {
            // The picture's size, and the window's never asked for again.
            p.windows_size = false;
            p.windows_size_refused = true;
            asked = picture;
            resized = resize();
        }
        if (!resized) return std::nullopt;
        p.width = asked.first;
        p.height = asked.second;
        p.format = *format;
        vicious_gpu_hdr_swap_chain(p.swap_chain.get(), int32_t(*format));
        logf(Level::Info, TARGET,
             "swap chain: buffers made again for another size or format width={} height={} format={} frame={} "
             "picture={} the_windows={}",
             p.width, p.height, int(*format), frame, debug_size(picture), p.windows_size);
        host.log_video_memory("right after the swap chain's buffers were made again");
    }
    const uint32_t width = p.width, height = p.height;
    const Size buffers{width, height};
    const Place place = place_of(picture, buffers);
    const bool filled = place == Place{0, 0, width, height};
    picture_placed(place, buffers);
    // The first plane is copied where the buffers have its size, and drawn
    // where they have not; drawn too while a colour look is on (the draw
    // lays it).
    const bool whole = picture == buffers && vicious_gpu_planes_look_on() == 0;
    // Frame generation is given the frame's inputs for the present below; none
    // are generated to one that is read back at once.
    const bool read_now = vicious_gpu_capture_wanted(frame) != 0 || vicious_gpu_capture_listed(frame) != 0;
    {
        const uint32_t size[2] = {picture.first, picture.second};
        const uint32_t window_size[2] = {width, height};
        const uint32_t placed[4] = {place.left, place.top, place.width, place.height};
        // The interface alone, for the generated frames; not with the layer's panel up, which would be
        // missing from it.
        struct Interface {
            const Host& host;
            const std::vector<Over>& over;
            const Place& place;
            int32_t format;
            // What the throttle bar's draw into it reads.
            std::vector<Com<ID3D12Resource>> kept;
        } alone{host, over, place, int32_t(*format), {}};
        const auto draw_alone = [](void* ctx, void* on, void* target) {
            Interface& a = *static_cast<Interface*>(ctx);
            auto* list = static_cast<ID3D12GraphicsCommandList*>(on);
            const uint32_t where[4] = {0, 0, a.place.width, a.place.height};
            for (const Over& plane : a.over) {
                const auto [read, unread] =
                    commands::barriers_bracket(*plane.plane.texture, commands::ACCESS_SHADER_RESOURCE);
                commands::barriers_record_textures(list, read);
                vicious_gpu_planes_record_in(&a.host, a.host.device.get(), list, target, where, a.format,
                                             plane.plane.texture->texture.get(), int32_t(plane.viewed), 1);
                commands::barriers_record_textures(list, unread);
            }
            // (Paint the reed on the ghost picture too, or ghost blinks.)
            if (vicious_gpu_throttle_shown() != 0)
                vicious_gpu_throttle_record(
                    &a.host, a.host.device.get(), list, target, a.format, where,
                    [](void* kept, void* resource) {
                        static_cast<std::vector<Com<ID3D12Resource>>*>(kept)->emplace_back(static_cast<ID3D12Resource*>(resource));
                    },
                    &a.kept);
        };
        vicious_gpu_dlssfg_present(&host, shown.texture, shown.texture->texture.get(), size, window_size, placed,
                                   int32_t(*format), read_now ? 1 : 0,
                                   vicious_gpu_overlay_shown() == 0 ? +draw_alone : nullptr, &alone);
        if (!alone.kept.empty()) retire(std::move(alone.kept));
    }
    const UINT index = p.swap_chain->GetCurrentBackBufferIndex();
    Com<ID3D12Resource> back;
    if (FAILED(p.swap_chain->GetBuffer(index, IID_PPV_ARGS(back.put()))) || !back) return std::nullopt;
    // Sent ahead (`late`) unless the frame is to be read back at once (a
    // saved or listed frame): then a list of its own, one whose last flight
    // has finished or a new one.
    uint64_t air = 0;
    std::optional<size_t> ahead;
    if (late() && !read_now) {
        const uint64_t finished = FINISHED.load(std::memory_order_acquire);
        for (const auto& [list, flown] : p.ahead)
            if (flown > finished) air++;
        for (size_t i = 0; i < p.ahead.size(); i++) {
            if (p.ahead[i].second <= finished) {
                ahead = i;
                break;
            }
        }
        if (!ahead) {
            Result<std::unique_ptr<HostList>> made = host.new_list();
            if (auto* list = std::get_if<0>(&made)) {
                (*list)->close();
                p.ahead.emplace_back(OwnList(list->release()), 0);
                ahead = p.ahead.size() - 1;
            }
        }
    }
    const HostList& copy = ahead ? *p.ahead[*ahead].first : *p.copy;
    copy.reset();
    ID3D12GraphicsCommandList* list = copy.list.get();
    // Its card time under its own name; it goes with the submission made of
    // it below.
    cardzones::layer(list, false, "layer: the present's copy");
    const uint32_t reads = whole ? commands::ACCESS_COPY_SOURCE : commands::ACCESS_SHADER_RESOURCE;
    auto [read, unread] = commands::barriers_bracket(*shown.texture, reads);
    for (const Over& plane : over) {
        auto [there, from] = commands::barriers_bracket(*plane.plane.texture, commands::ACCESS_SHADER_RESOURCE);
        read.insert(read.end(), there.begin(), there.end());
        unread.insert(unread.end(), from.begin(), from.end());
    }
    commands::barriers_record_textures(list, read);
    // The picture: the first plane, then the others over it. With planes
    // drawn, a saved frame is read from the picture.
    const bool drawn = !whole || !over.empty();
    const auto draw = [&](ID3D12Resource* into, const Place& at, const Shown& plane, DXGI_FORMAT viewed, bool blend) {
        const uint32_t where[4] = {at.left, at.top, at.width, at.height};
        return vicious_gpu_planes_record_in(&host, host.device.get(), list, into, where, int32_t(*format),
                                            plane.texture->texture.get(), int32_t(viewed), blend ? 1 : 0) != 0;
    };
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_PRESENT;
    const auto to = [&](D3D12_RESOURCE_STATES next) {
        if (next == state) return;
        const D3D12_RESOURCE_BARRIER b = transition(back.get(), state, next);
        list->ResourceBarrier(1, &b);
        state = next;
    };
    if (whole) {
        to(D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(back.get(), texture);
    }
    if (drawn) {
        to(D3D12_RESOURCE_STATE_RENDER_TARGET);
        if (!filled) vicious_gpu_planes_black(&host, list, back.get());
        // (With nothing to draw it with, the picture is copied from the next
        // present on, in buffers of its size.)
        if (!whole && !draw(back.get(), place, shown, *format, false)) p.windows_size_refused = true;
        for (const Over& plane : over) draw(back.get(), place, plane.plane, plane.viewed, true);
    }
    // What the list uses, kept until it has run.
    std::vector<Com<ID3D12Resource>> panel;
    std::optional<std::pair<Com<ID3D12Resource>, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> capture;
    // (A screenshot of the player's is read once its list has run, on a thread of its own.)
    const bool saved_frame = vicious_gpu_capture_wanted(frame) != 0;
    const bool shot = vicious_gpu_shot_wanted() != 0;
#ifdef VICIOUS_DIAGNOSTICS
    const bool watched = diag::picture_watch_on();
#else
    constexpr bool watched = false;
#endif
    if (saved_frame || shot || watched) {
        ID3D12Resource* from = texture;
        if (drawn && picture == buffers) {
            to(D3D12_RESOURCE_STATE_COPY_SOURCE);
            from = back.get();
        } else if (drawn) {
            // A saved frame has the picture's size, whatever the window's.
            D3D12_RESOURCE_DESC of{};
            of.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            of.Width = picture.first;
            of.Height = picture.second;
            of.DepthOrArraySize = 1;
            of.MipLevels = 1;
            of.Format = *format;
            of.SampleDesc.Count = 1;
            of.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            Com<ID3D12Resource> saved;
            if (SUCCEEDED(host.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &of,
                                                               D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                                                               IID_PPV_ARGS(saved.put())))) {
                const Place all{0, 0, picture.first, picture.second};
                draw(saved.get(), all, shown, *format, false);
                for (const Over& plane : over) draw(saved.get(), all, plane.plane, plane.viewed, true);
                const D3D12_RESOURCE_BARRIER b =
                    transition(saved.get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
                list->ResourceBarrier(1, &b);
                from = saved.get();
                panel.push_back(std::move(saved));
            }
        }
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        if (void* buffer = vicious_gpu_capture_read_back(host.device.get(), list, from, &footprint))
            capture.emplace(Com<ID3D12Resource>(static_cast<ID3D12Resource*>(buffer)), footprint);
    }
    // The layer's panel over the frame, if one shows.
    if (vicious_gpu_overlay_shown() != 0) {
        to(D3D12_RESOURCE_STATE_COPY_DEST);
        vicious_gpu_overlay_record(
            list, back.get(), int32_t(*format), width, height,
            [](void* ctx, void* buffer) {
                static_cast<std::vector<Com<ID3D12Resource>>*>(ctx)->emplace_back(static_cast<ID3D12Resource*>(buffer));
            },
            &panel);
    }
    // How far the mouse wheel has set the gas or the brake, by the title's map.
    if (vicious_gpu_throttle_shown() != 0) {
        to(D3D12_RESOURCE_STATE_RENDER_TARGET);
        const uint32_t where[4] = {place.left, place.top, place.width, place.height};
        vicious_gpu_throttle_record(
            &host, host.device.get(), list, back.get(), int32_t(*format), where,
            [](void* ctx, void* resource) {
                static_cast<std::vector<Com<ID3D12Resource>>*>(ctx)->emplace_back(static_cast<ID3D12Resource*>(resource));
            },
            &panel);
    }
    // The achievements' page over all of it (the game dimmed behind its panel),
    // after the capture: a saved frame never has it.
    if (vicious_gpu_menu_shown() != 0) {
        to(D3D12_RESOURCE_STATE_RENDER_TARGET);
        vicious_gpu_menu_record(
            &host, host.device.get(), list, back.get(), int32_t(*format), width, height,
            [](void* ctx, void* resource) {
                static_cast<std::vector<Com<ID3D12Resource>>*>(ctx)->emplace_back(static_cast<ID3D12Resource*>(resource));
            },
            &panel);
    }
#ifdef VICIOUS_DIAGNOSTICS
    Com<ID3D12Resource> probe;
    if (!ahead)
        probe = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(vicious_gpu_capture_probe(host.device.get(), list, texture)));
    // Rows for the pass recorder's flash detector.
    const bool rows = vicious_gpu_passrec_rows(list, texture, frame) != 0;
#endif
    commands::barriers_record_textures(list, unread);
    to(D3D12_RESOURCE_STATE_PRESENT);
    cardzones::layer_close(list);
    copy.close();
    uint64_t flown = 0;
    if (ahead) {
        flown = host.execute_own(copy);
        p.ahead[*ahead].second = flown;
    } else {
        const HostList* runs[1] = {&copy};
        host.execute(runs);
    }
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_passrec_rows_sent(rows ? 1 : 0, flown);
#endif
    // Until the list that copies from or draws them has run.
    if (!panel.empty()) retire(std::move(panel));
    if (capture) {
        if (saved_frame) vicious_gpu_capture_save_read_back(frame, capture->first.get(), &capture->second);
#ifdef VICIOUS_DIAGNOSTICS
        if (watched) diag::picture_watch_take(capture->first.get(), capture->second, flown, frame);
#endif
        if (shot) vicious_gpu_shot_save(capture->first.detach(), &capture->second, flown);
        capture.reset();
    }
    present_call(host, p.swap_chain.get(), flown, air);
    p.meter.frame(p.hwnd);
#ifdef VICIOUS_DIAGNOSTICS
    // The pick's steps (cpp\gpu\diag\pick.cpp).
    vicious_gpu_pick_frame();
    return probe && vicious_gpu_capture_black(probe.get()) != 0;
#else
    return false;
#endif
}

}  // namespace

UINT present_flags() { return TEARING.load(RELAXED) && !exclusive_in() ? DXGI_PRESENT_ALLOW_TEARING : 0; }

HRESULT same_buffers(IDXGISwapChain3* swap_chain) {
    DXGI_SWAP_CHAIN_DESC1 is{};
    const HRESULT known = swap_chain->GetDesc1(&is);
    return FAILED(known) ? known : swap_chain->ResizeBuffers(BUFFERS, is.Width, is.Height, is.Format, swap_chain_flags());
}

// The result of a swap chain's Present: one other than plain success is said
// once for each result, since a swap chain that shows nothing says why only
// there.
void presented(HRESULT result) {
    if (SUCCEEDED(result)) vicious_gpu_perf_presented();
    if (stallstacks_on()) vicious_gpu_stallstacks_presented();  // VICIOUS_STALL_STACKS: frame lengths for the short captures
    if (result == 0) return;
    static auto* said = new Locked<std::vector<HRESULT>>();
    auto results = said->lock();
    if (std::find(results->begin(), results->end(), result) == results->end()) {
        results->push_back(result);
        logf(Level::Warn, TARGET,
             "swap chain: Present did not plainly succeed (said once per result) result={:#010x} message={}",
             uint32_t(result), core::system_message(DWORD(result)));
    }
}

}  // namespace vicious::gpu::host::show

using namespace vicious::gpu::host;

extern "C" {

int32_t vicious_gpu_hostdev_show(const void* texture, const void* const* over, size_t n, uint64_t frame) {
    const Host* h = host();
    if (!h || !texture) return -1;
    const show::Shown shown{static_cast<const vicious::gpu::resource::HostTexture*>(texture)};
    if (!shown.texture) return -1;
    std::vector<show::Shown> planes;
    for (size_t i = 0; i < n; i++) {
        const auto* t = static_cast<const vicious::gpu::resource::HostTexture*>(over[i]);
        if (t) planes.push_back(show::Shown{t});
    }
    const std::optional<bool> black = show::present(*h, shown, planes, frame);
    if (!black) return -1;
    return *black ? 1 : 0;
}

int32_t vicious_gpu_hostdev_has_run(uint64_t flown) { return FINISHED.load(std::memory_order_acquire) >= flown ? 1 : 0; }

void vicious_gpu_hostdev_picture_place(float* place) {
    const uint64_t at = show::PICTURE_PLACE.load(std::memory_order_relaxed);
    for (int i = 0; i < 4; i++) place[i] = float((at >> (16 * i)) & 0xFFFF) / 65535.0f;
}

}  // extern "C"
