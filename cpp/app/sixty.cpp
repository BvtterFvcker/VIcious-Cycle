// The 60 fps check (diagnostics builds): the title's logic past 30 frames a
// second.
//
// The title moves its world each frame by its frame timer's step
// (title+0x22264d0): the time the frame before took, held between a least
// and 1/15 s, then times the time scale. It was made for 30 a second (its
// least was one frame of its frame rate setting); the time step patch
// (hooks.cpp time_step, VICIOUS_TIME_STEP) makes the least the timer's own,
// so at 40 or 60 a second each frame steps the time it took. This checks
// that it does: the step the timer keeps (f32 seconds at title+0xa958364,
// stored by `vmovss [rip+...], xmm0` at title+0x22268aa, before the time
// scale, so a pause does not count) is read at each game tick's start
// (framecap.cpp's watch), and over windows of 10 s the steps' sum is set
// against the real time between the ticks. Frames longer than 1/15 s are
// left out of both sums (the title holds those at 1/15 s on purpose: a
// load, a hitch). While the game ticks faster than 31 a second a line says
// how far the world's time went against real time; past 3 % either way it
// warns (the world runs ahead or behind: animations, timers and physics
// with it). Nothing is changed; the step is only read.
//
// Placed only on the build the hook tables know, the store's bytes compared
// first.
#include "app/sixty.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <string>

#include "app/place.h"
#include "bridge/gpumem.h"
#include "hle/common.h"

namespace vicious::app::sixty {

namespace {

using hle::Level;
using Clock = std::chrono::steady_clock;

constexpr const char* TARGET = "vicious::sixty";

constexpr uintptr_t STEP = 0xA95'8364;
constexpr uintptr_t STEP_STORE = 0x222'68AA;
// vmovss dword ptr [rip+0x8731ab2], xmm0
constexpr uint8_t STEP_STORE_CODE[8] = {0xC5, 0xFA, 0x11, 0x05, 0xB2, 0x1A, 0x73, 0x08};
static_assert(STEP_STORE + 8 + 0x873'1AB2 == STEP);

constexpr double WINDOW_S = 10.0;
constexpr double LONGEST_S = 1.0 / 15.0;
constexpr double PAST = 0.03;
constexpr double ABOVE_FPS = 31.0;
constexpr uint64_t FEWEST = 100;

uintptr_t BASE = 0;

// The update thread's own sums (only it ticks).
struct Window {
    bool started = false;
    Clock::time_point last{};
    Clock::time_point opened{};
    double stepped = 0.0;
    double taken = 0.0;
    uint64_t frames = 0;
    uint64_t left_out = 0;
    float least = 1.0f;
    float most = 0.0f;
};
Window W;

void each_tick() {
    const auto now = Clock::now();
    float step = 0.0f;
    std::memcpy(&step, reinterpret_cast<const void*>(BASE + STEP), sizeof step);
    Window& w = W;
    if (!w.started) {
        w.started = true;
        w.last = now;
        w.opened = now;
        return;
    }
    const double dt = std::chrono::duration<double>(now - w.last).count();
    w.last = now;
    if (dt < LONGEST_S && std::isfinite(step) && step > 0.0f && step <= float(LONGEST_S) + 0.001f) {
        w.stepped += double(step);
        w.taken += dt;
        ++w.frames;
        w.least = std::min(w.least, step);
        w.most = std::max(w.most, step);
    } else {
        ++w.left_out;
    }
    if (std::chrono::duration<double>(now - w.opened).count() < WINDOW_S) return;
    const int v = verdict(w.stepped, w.taken, w.frames);
    if (v != 2) {
        const double fps = double(w.frames) / w.taken;
        const double share = 100.0 * w.stepped / w.taken;
        const std::string text = std::format(
            "60 fps check: over {:.1f} s of frames at {:.1f} a second the world's time went {:.2f} s ({:.1f} % of real "
            "time), steps {:.1f} to {:.1f} ms, {} frames over 1/15 s left out",
            w.taken, fps, w.stepped, share, 1000.0 * double(w.least), 1000.0 * double(w.most), w.left_out);
        if (v == 0) {
            hle::log(Level::Info, TARGET, text);
        } else {
            hle::log(Level::Warn, TARGET,
                     text + (v > 0 ? ": the world runs ahead of real time" : ": the world runs behind real time"));
        }
    }
    w = Window{true, now, now};
}

}  // namespace

int verdict(double stepped, double taken, uint64_t frames) {
    if (frames < FEWEST || taken <= 0.0) return 2;
    if (double(frames) / taken <= ABOVE_FPS) return 2;
    const double share = stepped / taken;
    if (share > 1.0 + PAST) return 1;
    if (share < 1.0 - PAST) return -1;
    return 0;
}

void install(uintptr_t base) {
    if (!place::same(base + STEP_STORE, STEP_STORE_CODE)) {
        hle::log(Level::Warn, TARGET, "60 fps check: the frame timer's store is not this build's; not checked");
        return;
    }
    BASE = base;
    vicious_gpu_framecap_watch(&each_tick);
    hle::log(Level::Info, TARGET,
             "60 fps check: the world's time step set against real time every 10 s while the game ticks faster "
             "than 31 a second; changes nothing");
}

}  // namespace vicious::app::sixty
