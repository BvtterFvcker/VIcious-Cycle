// Frame pacing: the title sets a frame interval and waits for each frame to
// begin. Ours is a clock started by the first interval set, ticking once
// per interval; the token is the frame number. Each event kind (origin,
// vblank, flip) happens once per tick, so two waits for the same kind never
// end on the same tick: the title polls the origin with "token on
// time-out" (starting its next frame at once) and is paced by a blocking
// wait for the flip before each present.
//
// shortcut: event offsets are ignored (every event is at the tick); tie the
// clock to presentation if a title paces by them.
#include "gpu/common.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <optional>
#include <string_view>

#include "bridge/gpucommands.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupresent.h"
#include "bridge/gpustall.h"
#include "core/calltimes.h"
#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

extern "C" {
// Frames begun so far (frame waits that ended).
alignas(8) uint64_t vicious_gpu_frame_count = 0;
}

namespace {

using namespace vicious::gpu;
using clock_type = std::chrono::steady_clock;
constexpr std::string_view TARGET = "vicious_gpu::frame";

// What a wait returns when its time is up first.
constexpr HRESULT TIMEOUT = S_FALSE;

#ifdef VICIOUS_DIAGNOSTICS
// The copy counters' places of the pacing waits and their microseconds
// (copystat's PaceWaits and PaceUs, cpp\gpu\mirror\shared.h CopyStat).
constexpr uint32_t PACE_WAITS = 34, PACE_US = 35;
#endif

// The profiler's place of the frame event wait: the last of the submit
// path's places (host.h ZonePlace::FrameWait).
constexpr uint32_t ZONE_FRAME_WAIT = VICIOUS_GPU_ZONE_PLACES - 1;

#ifdef VICIOUS_TRACY
// Names this thread in the profiler, the first time only and only if the
// thread has no name yet (the title's threads keep the names they gave).
void title_thread_name(std::string_view name) {
    thread_local bool asked = false;
    if (asked) return;
    asked = true;
    if (vicious_tracy_thread_described() == 0) vicious_tracy_thread_name(name.data(), name.size());
}
#endif
// The frame-origin event: the one that starts frames and makes tokens.
constexpr uint32_t ORIGIN = 0;
// Make the frame's token even if the wait times out (the title starts the
// frame early).
constexpr uint32_t TOKEN_ON_TIMEOUT = 2;
constexpr uint64_t SIXTIETH_NS = 16'667'000;

struct Clock {
    clock_type::time_point start;
    uint64_t interval_ns;
    // The tick number at `start` (ticks go on across interval changes).
    uint64_t first;
};

std::mutex g_lock;
std::optional<Clock> g_clock;

std::atomic_ref<uint64_t> frames() {
    return std::atomic_ref<uint64_t>(vicious_gpu_frame_count);
}

// Per event kind (origin, vblank, flip and later kinds): the last tick a
// wait for it ended on.
std::atomic<uint64_t> g_last[3];

std::atomic<uint64_t>& last(uint32_t kind) {
    return g_last[std::min<size_t>(kind, 2)];
}

// A duration as the lines write it
// (16.667ms, 1s, 250µs).
std::string duration_text(uint64_t ns) {
    auto trimmed = [](uint64_t whole, uint64_t part, int digits, const char* unit) {
        std::string s = std::to_string(whole);
        if (part) {
            std::string frac = std::to_string(part);
            frac.insert(0, size_t(digits) - frac.size(), '0');
            while (!frac.empty() && frac.back() == '0') frac.pop_back();
            s += "." + frac;
        }
        return s + unit;
    };
    if (ns >= 1'000'000'000) return trimmed(ns / 1'000'000'000, ns % 1'000'000'000, 9, "s");
    if (ns >= 1'000'000) return trimmed(ns / 1'000'000, ns % 1'000'000, 6, "ms");
    if (ns >= 1'000) return trimmed(ns / 1'000, ns % 1'000, 3, "\xC2\xB5s");
    return std::to_string(ns) + "ns";
}

// Device method: a frame every `length` microseconds. The period is how
// many intervals a frame may take to reach the display (pipeline depth),
// not part of the rate.
HRESULT set_interval(const void*, const void*, uint32_t length, uint32_t, uint32_t) {
    uint64_t interval = length == 0 ? SIXTIETH_NS : uint64_t(length) * 1000;
    logf(Level::Info, TARGET, "frame interval: asked by the title interval={}", duration_text(interval));
    // A new interval starts from now, after the last tick handed out.
    uint64_t first = 0;
    for (auto& t : g_last) first = std::max(first, t.load(std::memory_order_relaxed));
    std::lock_guard hold(g_lock);
    g_clock = Clock{clock_type::now(), interval, first};
    return S_OK;
}

// The clock's interval now (a sixtieth before the title set one).
uint64_t clock_interval() {
    std::lock_guard hold(g_lock);
    return g_clock ? g_clock->interval_ns : SIXTIETH_NS;
}

// Device method: events are scheduled at every tick.
HRESULT schedule(const void*, uint32_t, uint32_t, const uint8_t*, uint32_t) {
    return S_OK;
}

// The next tick after now and after the last one a wait for `kind` ended
// on (an event happens once per tick: a wait woken a little early must not
// let the next one end on the same tick), and how long until it.
std::pair<uint64_t, uint64_t> next_tick(uint32_t kind) {
    std::lock_guard hold(g_lock);
    if (!g_clock) g_clock = Clock{clock_type::now(), SIXTIETH_NS, 0};
    const Clock& c = *g_clock;
    uint64_t elapsed =
        uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(clock_type::now() - c.start).count());
    uint64_t interval = std::max<uint64_t>(c.interval_ns, 1);
    uint64_t tick = std::max(c.first + elapsed / interval + 1, last(kind).load(std::memory_order_relaxed) + 1);
    uint64_t at = (tick - c.first) * interval;
    return {tick, at > elapsed ? at - elapsed : 0};
}

// Device method: blocks until the next tick (or the time-out); an origin
// wait then hands out the new frame's token. Other events keep the token
// the title passes. Ticks are absolute (start plus whole intervals), so
// lateness never accumulates.
HRESULT wait(const void*, uint32_t kind, uint32_t timeout_ms, const uint8_t*, uint32_t flags, uint64_t* token) {
#ifdef VICIOUS_TRACY
    title_thread_name("title: waits for frame events");
#endif
    // The wait's zone in the profiler, on the title's thread, and its time
    // (VICIOUS_SUBMIT_TIMES).
    vicious_gpu_zones_opened zones{};
    vicious_gpu_zones_enter(ZONE_FRAME_WAIT, &zones);
    bool origin = kind == ORIGIN;
    auto [tick, wait_ns] = next_tick(kind);
    uint64_t limit = uint64_t(timeout_ms) * 1'000'000;
    // A poll: its time is up before the clock's next tick can come.
    uint64_t timed = vicious_gpu_framewaits_call(limit < clock_interval() ? 4 : 5);
    // A blocking wait for an event that has happened since the last wait
    // for it ended (a frame took longer than a tick) ends at once, on the
    // tick that passed: sleeping on to the next one cost 17 ms of every
    // 730 ms frame (one run: "2.0 frame waits sleeping 16.8 ms"). Polls (a
    // time-out shorter than a tick) answer as before.
    if (limit >= wait_ns && tick > last(kind).load(std::memory_order_relaxed) + 1) {
        tick -= 1;
        wait_ns = 0;
    }
    uint64_t slept_us = std::min(wait_ns, limit) / 1000;
    vicious_gpu_framewaits_slept(slept_us);
    HRESULT hr;
    if (wait_ns > limit) {
        precise_sleep(limit);
        hr = TIMEOUT;
    } else {
        precise_sleep(wait_ns);
        uint64_t seen = last(kind).load(std::memory_order_relaxed);
        while (seen < tick && !last(kind).compare_exchange_weak(seen, tick, std::memory_order_relaxed)) {
        }
        hr = S_OK;
    }
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_copystat_add(PACE_WAITS, 1);
    vicious_gpu_copystat_add(PACE_US, slept_us);
#endif
    // A frame begun on a time-out takes no tick: its flip still does.
    if (origin && (hr == S_OK || (flags & TOKEN_ON_TIMEOUT) != 0)) {
        // Tokens count frames (consecutive), not ticks.
        uint64_t frame = frames().fetch_add(1, std::memory_order_relaxed) + 1;
        // The title's frame as it begins one: the profiler's frame mark,
        // the host's tick, the stall watch, Reflex's submit marker.
#ifdef VICIOUS_TRACY
        if (vicious_tracy_connected() != 0) vicious_tracy_frame_mark("title frame (origin event)");
#endif
        vicious_gpu_host_tick();
        vicious_gpu_stall_start();
        vicious_gpu_reflex_submit_begin();
        if (token) *token = frame;
    }
#ifdef VICIOUS_DIAGNOSTICS
    logf(Level::Trace, TARGET,
         "frame wait: returned kind={} timeout_ms={} flags={} hr={} tick={} wait_us={} frame={}", kind, timeout_ms,
         flags, hr, tick, wait_ns / 1000, frames().load(std::memory_order_relaxed));
#endif
    vicious_gpu_framewaits_done(timed);
    vicious_gpu_zones_leave(&zones);
    return hr;
}

// Device method: no statistics are kept, so none are returned.
HRESULT statistics(const void*, uint64_t, uint32_t, uint32_t* count, uint8_t*) {
    if (count) *count = 0;
    return S_OK;
}

}  // namespace

namespace vicious::gpu {

void frame_methods(const void** table) {
    table[78] = reinterpret_cast<const void*>(&set_interval);  // 0x270
    table[79] = reinterpret_cast<const void*>(&schedule);      // 0x278
    table[80] = reinterpret_cast<const void*>(vicious::core::calltimes::timed<&wait, vicious::core::calltimes::Group::FrameWait>);  // 0x280
    table[81] = reinterpret_cast<const void*>(&statistics);    // 0x288
}

}  // namespace vicious::gpu
