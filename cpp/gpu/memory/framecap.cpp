// The frame cap and the frame's parts (Hydrogen phase 6.16i).
//
// VICIOUS_FRAME_CAP (the launcher's pick: 15, 20, 24, 30, 40shown, 60; unset,
// 0 or off: none; any whole number from 5 to 240 is taken), read at each game
// tick. The screen's refresh is held by V-sync (hostshow.cpp, VICIOUS_VSYNC).
// Each of the title's game ticks starts at its slot, one cap interval after
// the one before, held there by a high-resolution waitable timer and a short
// spin at the end. A tick later than its slot by a whole interval or more (a
// slow frame) starts the slots again from itself: the cap never hurries to
// catch up, so the frames after a slow one are not bunched together. The
// title moves its world by the time its frame before took, so even tick
// starts are even motion. The hold is where the driver's Reflex sleep is
// (before the title's simulation), just before it; one limiter for every
// card, with Reflex on or off (Reflex's own limiter works only while its
// sleep runs). The title's frame-rate cap (VICIOUS_FRAME_RATE: its frame
// interval and least clock step) is not changed.
//
// The frame's parts, for the slow-frame lines (frametime.cpp): running sums
// of the title's simulation (each tick from its start to its end, on the
// update thread), the cap's hold, the swap chain's Present call, and title
// memory's changes of mapping (xmem's map, unmap and split calls), with the
// pipelines made and loaded so far. The host's own sums (preparing
// submissions, waiting for the card, title memory copies, copy back) come
// with each present.

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <string>

#include "bridge/gpumem.h"
#include "bridge/gpupipeline.h"
#include "bridge/hle.h"
#include "gpu/memory/shared.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

// Where xmem is not linked (a test that links the GPU side alone)
// its time is none. Where it is (the game), the linker takes xmem's own.
extern "C" uint64_t vicious_gpu_xmem_mapping_us_none(void) { return 0; }
#pragma comment(linker, "/alternatename:vicious_hle_xmem_mapping_us=vicious_gpu_xmem_mapping_us_none")
// The same for the pipelines' counts where the pipeline library is not
// linked (test_gpu links this library alone): none made.
extern "C" void vicious_gpu_pipeline_host_counts_none(uint64_t out[4]) {
    for (int i = 0; i < 4; i++) out[i] = 0;
}
#pragma comment(linker, "/alternatename:vicious_gpu_pipeline_host_counts=vicious_gpu_pipeline_host_counts_none")

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::framecap";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

// The last part of a hold is spun: a high-resolution timer wakes within
// about half a millisecond of its time.
constexpr auto SPIN = std::chrono::microseconds(800);

// The cap in force (0: none), for the lines.
std::atomic<uint32_t> cap_fps_{0};

// Running sums (microseconds) and counts.
std::atomic<uint64_t> held_us_{0}, sim_us_{0}, present_us_{0};
std::atomic<uint64_t> ticks_{0}, held_ticks_{0}, late_ticks_{0};

uint64_t micros(Clock::duration d) {
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(d).count();
    return us > 0 ? uint64_t(us) : 0;
}

// The ticking thread's own state (only the update thread ticks).
struct Slots {
    uint32_t cap = 0;
    bool have = false;
    Clock::time_point next{};
    Clock::time_point began{};
    bool ticking = false;
    HANDLE timer = nullptr;
    bool timer_tried = false;
};
thread_local Slots t_;

// The frames generated to each of the title's (frame generation tells it).
std::atomic<uint32_t> generated_{0};

// Frame generation on, yet the title's last frames shown as they are, none
// generated to them (a menu, the map, the loading screen: frames without its
// inputs): after PLAIN_AFTER such frames in a row the title has the whole cap,
// as with frame generation off; the first frame generated to again gives it
// its share of the cap once more (VICIOUS_FRAME_CAP_FOLLOWS_GENERATION, on
// unless 0).
constexpr uint32_t PLAIN_AFTER = 8;
std::atomic<uint32_t> plain_run_{0};

bool follows_generation() {
    static const bool on = [] {
        wchar_t v[4] = {};
        const DWORD n = GetEnvironmentVariableW(L"VICIOUS_FRAME_CAP_FOLLOWS_GENERATION", v, 4);
        return !(n == 1 && v[0] == L'0');
    }();
    return on;
}

// The frames generated to each of the title's that the cap counts now.
uint32_t generated_now() {
    if (follows_generation() && plain_run_.load(RELAXED) >= PLAIN_AFTER) return 0;
    return generated_.load(RELAXED);
}

// The cap counts every frame shown, the generated ones too: the title's share
// of the cap is the cap over 1 + the frames generated to each (with frame
// generation off, the whole cap).
std::atomic<bool> counts_shown_{true};

// The title's share of a cap of `n` shown frames a second.
uint32_t title_share(uint32_t n) {
    if (!counts_shown_.load(std::memory_order_relaxed)) return n;
    return std::max<uint32_t>(n / (1 + generated_now()), 5);
}

// VICIOUS_FRAME_CAP now: frames a second, 0 for none, counted as every frame
// shown, the generated ones too (40 with 2x frame generation: the game at 20,
// 40 on the screen); `<n>shown` says the same.
uint32_t read_cap() {
    const std::string v = env("VICIOUS_FRAME_CAP");
    if (v.empty() || v == "off" || v == "0") return 0;
    char* end = nullptr;
    const unsigned long n = std::strtoul(v.c_str(), &end, 10);
    if (end && *end == '\0' && n >= 5 && n <= 240) return title_share(uint32_t(n));
    if (end && std::string_view(end) == "shown" && n >= 5 && n <= 240)
        return std::max<uint32_t>(uint32_t(n) / (1 + generated_now()), 5);
    static std::atomic<bool> said{false};
    if (!said.exchange(true))
        logf(Level::Warn, TARGET, "frame cap: VICIOUS_FRAME_CAP={} is not off or a whole number from 5 to 240; no cap", v);
    return 0;
}

// The thread's high-resolution timer, made at its first hold; null where the
// system has none (then the hold yields until its time).
HANDLE timer() {
    if (!t_.timer_tried) {
        t_.timer_tried = true;
        t_.timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!t_.timer)
            logf(Level::Warn, TARGET,
                 "frame cap: no high-resolution timer (error {}); each hold yields the processor until its time",
                 uint32_t(GetLastError()));
    }
    return t_.timer;
}

void wait_until(Clock::time_point at) {
    for (;;) {
        const Clock::duration left = at - Clock::now();
        if (left <= Clock::duration::zero()) return;
        if (left > SPIN) {
            if (HANDLE h = timer()) {
                LARGE_INTEGER due;
                // Relative, in 100 ns units.
                due.QuadPart = -std::max<int64_t>(
                    1, int64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(left - SPIN).count() / 100));
                if (SetWaitableTimer(h, &due, 0, nullptr, nullptr, FALSE)) {
                    WaitForSingleObject(h, INFINITE);
                    continue;
                }
            }
            SwitchToThread();
            continue;
        }
        while (Clock::now() < at) YieldProcessor();
        return;
    }
}

void said_cap(uint32_t cap) {
    if (cap == 0)
        log(Level::Info, TARGET, "frame cap: off (VICIOUS_FRAME_CAP); the title's ticks start as soon as they can");
    else
        logf(Level::Info, TARGET,
             "frame cap: {} frames a second (VICIOUS_FRAME_CAP): each game tick starts at its slot, {:.1f} ms after the "
             "one before (a high-resolution timer, then a spin of the last 0.8 ms); a tick a whole slot late starts the "
             "slots again from itself, nothing is hurried",
             cap, 1000.0 / cap);
}

void frame_generated(bool made) {
    if (!follows_generation()) return;
    if (made) {
        if (plain_run_.exchange(0, RELAXED) >= PLAIN_AFTER)
            log(Level::Info, TARGET,
                "frame cap: frame generation makes frames again; the game has its share of the cap "
                "(VICIOUS_FRAME_CAP_FOLLOWS_GENERATION)");
        return;
    }
    const uint32_t run = plain_run_.load(RELAXED);
    if (run >= PLAIN_AFTER) return;
    plain_run_.store(run + 1, RELAXED);
    if (run + 1 == PLAIN_AFTER && generated_.load(RELAXED) > 0)
        logf(Level::Info, TARGET,
             "frame cap: frame generation made no frames for the last {} (a menu, the map, a loading screen); the game "
             "has the whole cap until it makes frames again (VICIOUS_FRAME_CAP_FOLLOWS_GENERATION)",
             PLAIN_AFTER);
}

}  // namespace

uint32_t framecap_fps() { return cap_fps_.load(RELAXED); }

void framecap_parts(uint64_t out[FRAMECAP_PARTS]) {
    out[FRAMECAP_SIM] = sim_us_.load(RELAXED);
    out[FRAMECAP_HELD] = held_us_.load(RELAXED);
    out[FRAMECAP_PRESENT] = present_us_.load(RELAXED);
    out[FRAMECAP_MAPPING] = vicious_hle_xmem_mapping_us();
    uint64_t counts[4] = {};
    vicious_gpu_pipeline_host_counts(counts);
    out[FRAMECAP_PIPELINES] = counts[0] + counts[1];
}

void framecap_ticks(uint64_t out[3]) {
    out[0] = ticks_.load(RELAXED);
    out[1] = held_ticks_.load(RELAXED);
    out[2] = late_ticks_.load(RELAXED);
}

}  // namespace vicious::gpu::memory

extern "C" {

void vicious_gpu_framecap_generated(uint32_t each) {
    vicious::gpu::memory::generated_.store(each, std::memory_order_relaxed);
}

void vicious_gpu_framecap_frame_generated(int made) { vicious::gpu::memory::frame_generated(made != 0); }

void vicious_gpu_framecap_tick_begin(void) {
    using namespace vicious::gpu::memory;
    const uint32_t cap = read_cap();
    if (cap != t_.cap) {
        t_.cap = cap;
        t_.have = false;
        cap_fps_.store(cap, RELAXED);
        said_cap(cap);
    }
    Clock::time_point now = Clock::now();
    ticks_.fetch_add(1, RELAXED);
    if (cap != 0) {
        const auto interval = std::chrono::duration_cast<Clock::duration>(std::chrono::nanoseconds(1'000'000'000ull / cap));
        if (!t_.have || now >= t_.next + interval) {
            // The first tick, or one a whole slot late: the slots start here.
            if (t_.have) late_ticks_.fetch_add(1, RELAXED);
            t_.next = now;
            t_.have = true;
        } else if (now < t_.next) {
            VICIOUS_GPU_ZONE("frame cap: holding the game tick to its slot");
            wait_until(t_.next);
            const Clock::time_point after = Clock::now();
            held_us_.fetch_add(micros(after - now), RELAXED);
            held_ticks_.fetch_add(1, RELAXED);
            now = after;
        }
        t_.next += interval;
    }
    t_.began = now;
    t_.ticking = true;
}

void vicious_gpu_framecap_tick_end(void) {
    using namespace vicious::gpu::memory;
    if (!t_.ticking) return;
    t_.ticking = false;
    sim_us_.fetch_add(micros(Clock::now() - t_.began), RELAXED);
}

void vicious_gpu_framecap_presented(uint64_t us) {
    vicious::gpu::memory::present_us_.fetch_add(us, std::memory_order_relaxed);
}

}  // extern "C"
