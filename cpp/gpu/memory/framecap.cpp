// The frame cap and the frame's parts (Hydrogen phase 6.16i).
//
// VICIOUS_FRAME_CAP (the launcher's pick: 15, 20, 24, 30, 40shown, 60; unset,
// 0 or off: none; any whole number from 5 to 240 is taken), read at each game
// tick. Each of the title's game ticks starts at its slot, one cap interval
// after the one before (sleep_until). A tick 2 ms late or more (a slow frame)
// starts the slots again from itself: the cap never hurries to catch up, so
// the frames after a slow one are not bunched together. The title moves its
// world by the time its frame before took, so even tick starts are even
// motion. With V-sync, a slot that is a whole number of the screen's
// refreshes is held to those (cpp\gpu\host\screenbeat.cpp). The hold is
// where the driver's Reflex sleep is (before the title's simulation), just
// before it; one limiter for every card, with Reflex on or off (Reflex's own
// limiter works only while its sleep runs). The title's frame-rate cap
// (VICIOUS_FRAME_RATE: its frame interval and least clock step) is not
// changed.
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
#include "core/steps.h"
#include "gpu/clock.h"
#include "gpu/memory/shared.h"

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

// The cap in force (0: none), for the lines; its slot, and the one in the
// screen's refreshes that takes its place (0: none), nanoseconds.
std::atomic<uint32_t> cap_fps_{0};
std::atomic<uint64_t> cap_slot_{0}, screen_slot_{0};
// Big beast's own beat, nanoseconds; and if so ticks have slots.
std::atomic<uint64_t> own_slot_{0};
std::atomic<bool> holds_{false};

// Running sums (microseconds) and counts.
std::atomic<uint64_t> held_us_{0}, sim_us_{0}, present_us_{0};
std::atomic<uint64_t> ticks_{0}, held_ticks_{0}, late_ticks_{0};
// Called at each tick's start (vicious_gpu_framecap_watch), in the order they came.
std::atomic<void (*)(void)> tick_watch_[4] = {};

uint64_t micros(Clock::duration d) {
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(d).count();
    return us > 0 ? uint64_t(us) : 0;
}

// The cap, counted as every frame shown, the generated ones too (40 with 2x
// frame generation: the game at 20, 40 on the screen).
struct Cap {
    uint32_t shown = 0;  // frames shown a second, 0: none
    uint32_t each = 1;   // the title's frame and those generated to it
    uint64_t own = 0;    // Big beast's own beat, where that is what holds it back (0: empty paw)
    bool operator==(const Cap&) const = default;
    // The title's ticks a second, for the lines, and one tick's slot exactly
    // (at least 5 ticks a second).
    uint32_t ticks() const { return shown ? std::max<uint32_t>(shown / each, 5) : 0; }
    bool holds() const { return shown != 0 || own != 0; }
    Clock::duration slot() const {
        if (own != 0) return std::chrono::duration_cast<Clock::duration>(std::chrono::nanoseconds(own));
        return std::chrono::duration_cast<Clock::duration>(
            std::chrono::nanoseconds(std::min<uint64_t>(1'000'000'000ull * each / shown, 200'000'000)));
    }
};

// The ticking thread's own state (only the update thread ticks).
struct Slots {
    Cap cap;
    bool have = false;
    Clock::time_point next{};
    Clock::time_point began{};
    bool ticking = false;
};
thread_local Slots t_;

// A tick later than its slot by EVEN_SLACK or more starts the slots again
// from itself: no tick starts less than one cap interval after the one
// before, none is hurried to catch up (frame generation shows a hurried one
// as a judder). On time, the slots stay as they were.
constexpr auto EVEN_SLACK = std::chrono::milliseconds(2);
std::atomic<uint64_t> evened_ticks_{0};

// The frames generated to each of the title's (frame generation tells it).
std::atomic<uint32_t> generated_{0};

// Frame generation on, yet the title's last frames shown as they are, none
// generated to them (a menu, the map, the loading screen: frames without its
// inputs): after PLAIN_AFTER such frames in a row the title has the whole cap,
// as with frame generation off; the first frame generated to again gives it
// its share of the cap once more.
constexpr uint32_t PLAIN_AFTER = 8;
std::atomic<uint32_t> plain_run_{0};

// The frames generated to each of the title's that the cap counts now.
uint32_t generated_now() {
    if (plain_run_.load(RELAXED) >= PLAIN_AFTER) return 0;
    return generated_.load(RELAXED);
}

// VICIOUS_FRAME_CAP now; `<n>shown` says the same as `<n>`.
Cap read_cap() {
    const std::string v = env("VICIOUS_FRAME_CAP");
    if (v.empty() || v == "off" || v == "0") return {};
    char* end = nullptr;
    const unsigned long n = std::strtoul(v.c_str(), &end, 10);
    if (end && (*end == '\0' || std::string_view(end) == "shown") && n >= 5 && n <= 240)
        return {uint32_t(n), 1 + generated_now()};
    static std::atomic<bool> said{false};
    if (!said.exchange(true))
        logf(Level::Warn, TARGET, "frame cap: VICIOUS_FRAME_CAP={} is not off or a whole number from 5 to 240; no cap", v);
    return {};
}

// VICIOUS_BACKGROUND_CAP (the launcher's pick; unset, 0 or off: none): the most frames a second while the window
// is behind others or minimized. Who is in front is asked at each tick, so no missed message can leave it on.
uint32_t background_cap() {
    static const uint32_t cap = [] {
        const std::string v = env("VICIOUS_BACKGROUND_CAP");
        const unsigned long n = std::strtoul(v.c_str(), nullptr, 10);
        return n >= 5 && n <= 240 ? uint32_t(n) : 0u;
    }();
    if (cap == 0) return 0;
    DWORD process = 0;
    const HWND front = GetForegroundWindow();
    if (front) GetWindowThreadProcessId(front, &process);
    return process == GetCurrentProcessId() ? 0 : cap;
}

// The cap of this tick: the player's, or the background's where that is the lower one.
Cap cap_now() {
    Cap cap = read_cap();
    if (const uint32_t back = background_cap(); back != 0 && (cap.shown == 0 || back < cap.shown)) cap = {back, 1 + generated_now()};
    // (With generated sunrises, big beast slower than cap by its own beat: painting done would lie and wait for its turn,
    // and paw would be felt that much later. So it waits at dawn of tick, with nothing painted yet.)
    static const bool early = core::step_on("F10");
    const uint64_t own = own_slot_.load(RELAXED);
    if (early && generated_now() > 0 && own >= 5'000'000 && own <= 200'000'000 &&
        (cap.shown == 0 || own > uint64_t(std::chrono::nanoseconds(cap.slot()).count()) / 100 * 101))
        cap.own = own;
    return cap;
}

void said_cap(const Cap& cap) {
    if (cap.own != 0)
        logf(Level::Info, TARGET,
             "frame cap: the game's own interval of {:.1f} ms is held at the start of each tick while frames are "
             "generated, so no finished frame lies waiting", double(cap.own) / 1e6);
    else if (cap.shown == 0)
        log(Level::Info, TARGET, "frame cap: off (VICIOUS_FRAME_CAP); the title's ticks start as soon as they can");
    else
        logf(Level::Info, TARGET,
             "frame cap: {} frames a second (VICIOUS_FRAME_CAP): each game tick starts at its slot, {:.1f} ms after the "
             "one before; a late tick starts the slots again from itself, nothing is hurried",
             cap.ticks(), std::chrono::duration<double, std::milli>(cap.slot()).count());
}

void frame_generated(bool made) {
    if (made) {
        if (plain_run_.exchange(0, RELAXED) >= PLAIN_AFTER)
            log(Level::Info, TARGET, "frame cap: frame generation makes frames again; the game has its share of the cap");
        return;
    }
    const uint32_t run = plain_run_.load(RELAXED);
    if (run >= PLAIN_AFTER) return;
    plain_run_.store(run + 1, RELAXED);
    if (run + 1 == PLAIN_AFTER && generated_.load(RELAXED) > 0)
        logf(Level::Info, TARGET,
             "frame cap: frame generation made no frames for the last {} (a menu, the map, a loading screen, or DLSS "
             "shows none); the game has the whole cap until it makes frames again",
             PLAIN_AFTER);
}

}  // namespace

uint32_t framecap_fps() { return cap_fps_.load(RELAXED); }
void framecap_own(uint64_t interval_ns) { own_slot_.store(interval_ns, RELAXED); }
bool framecap_holds() { return holds_.load(RELAXED); }

void framecap_parts(uint64_t out[FRAMECAP_PARTS]) {
    out[FRAMECAP_SIM] = sim_us_.load(RELAXED);
    out[FRAMECAP_HELD] = held_us_.load(RELAXED);
    out[FRAMECAP_PRESENT] = present_us_.load(RELAXED);
    out[FRAMECAP_MAPPING] = vicious_hle_xmem_mapping_us();
    uint64_t counts[4] = {};
    vicious_gpu_pipeline_host_counts(counts);
    out[FRAMECAP_PIPELINES] = counts[0] + counts[1];
}

void framecap_ticks(uint64_t out[4]) {
    out[0] = ticks_.load(RELAXED);
    out[1] = held_ticks_.load(RELAXED);
    out[2] = late_ticks_.load(RELAXED);
    out[3] = evened_ticks_.load(RELAXED);
}

}  // namespace vicious::gpu::memory

extern "C" {

void vicious_gpu_framecap_generated(uint32_t each) {
    vicious::gpu::memory::generated_.store(each, std::memory_order_relaxed);
}

void vicious_gpu_framecap_frame_generated(int made) { vicious::gpu::memory::frame_generated(made != 0); }

uint64_t vicious_gpu_framecap_slot(void) { return vicious::gpu::memory::cap_slot_.load(std::memory_order_relaxed); }

// Man wants no fence line at all.
int32_t vicious_gpu_framecap_free(void) {
    static const bool is = vicious::core::step_on("G9") && vicious::gpu::env("VICIOUS_FRAME_RATE") == "1000";
    return is ? 1 : 0;
}

void vicious_gpu_framecap_screen(uint64_t slot_ns) {
    vicious::gpu::memory::screen_slot_.store(slot_ns, std::memory_order_relaxed);
}

void vicious_gpu_framecap_watch(void (*each_tick)(void)) {
    for (auto& place : vicious::gpu::memory::tick_watch_) {
        void (*none)(void) = nullptr;
        if (place.compare_exchange_strong(none, each_tick, std::memory_order_acq_rel) || none == each_tick) return;
    }
}

void vicious_gpu_framecap_tick_begin(void) {
    using namespace vicious::gpu::memory;
    for (const auto& place : tick_watch_) {
        void (*watch)(void) = place.load(std::memory_order_acquire);
        if (!watch) break;
        watch();
    }
    const Cap cap = cap_now();
    if (cap != t_.cap) {
        t_.cap = cap;
        t_.have = false;
        cap_fps_.store(cap.ticks(), RELAXED);
        holds_.store(cap.holds(), RELAXED);
        cap_slot_.store(cap.shown ? uint64_t(std::chrono::nanoseconds(cap.slot()).count()) : 0, RELAXED);
        said_cap(cap);
    }
    Clock::time_point now = Clock::now();
    ticks_.fetch_add(1, RELAXED);
    if (cap.holds()) {
        Clock::duration interval = cap.slot();
        if (const uint64_t screen = screen_slot_.load(RELAXED); screen != 0) interval = std::chrono::nanoseconds(screen);
        if (!t_.have || now >= t_.next + interval) {
            // The first tick, or one a whole slot late: the slots start here.
            if (t_.have) late_ticks_.fetch_add(1, RELAXED);
            t_.next = now;
            t_.have = true;
        } else if (now >= t_.next + EVEN_SLACK) {
            // Late by 2 ms or more, less than a whole slot: the slots start
            // here too.
            evened_ticks_.fetch_add(1, RELAXED);
            t_.next = now;
        } else if (now < t_.next) {
            VICIOUS_GPU_ZONE("frame cap: holding the game tick to its slot");
            vicious::gpu::sleep_until(t_.next);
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
