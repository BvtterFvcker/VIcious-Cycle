// Dynamic resolution held to the frame cap (`VICIOUS_DYNAMIC_RES`, off unless
// 1): while DLSS answers and the title's frame reset is hooked, the card's
// busy time per game frame (two stamps a list, cardzones.cpp; frametime.cpp
// sums a frame's graphics lists) is held against the cap's frame time (30
// frames a second with no cap). Every 2 s the window's 75th percentile is
// judged:
//
// - over 95% of the frame time two windows running: the render scale one step
//   down (0.88 of it), never below 0.5 of the output's side (a scale far
//   lower left the title's jitter phase count at 0 elsewhere, which it divides
//   by; dlss.cpp guards that too);
// - the next step up predicted (busy time by the pixels' ratio) under 85% of
//   the frame time three windows running: one step back up, never above the
//   scale the settings ask for.
//
// A step is taken at the title's next frame reset (dlss.cpp raises its
// request), which makes the render targets again: at most one step in 10 s.
// A card that is not the limit (the title's simulation is, most frames) is
// never stepped down: only the card's own time is judged.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

#include "gpu/memory/shared.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::dynres";
// The lowest render scale the regulator takes, and one step's ratio.
constexpr float FLOOR = 0.5f;
constexpr float STEP = 0.88f;
constexpr uint64_t WINDOW_MS = 2000;
constexpr uint64_t BETWEEN_STEPS_MS = 10'000;
constexpr uint32_t DOWN_WINDOWS = 2;
constexpr uint32_t UP_WINDOWS = 3;

std::mutex g_lock;
std::vector<float> g_busy;
uint64_t g_window_since = 0;
uint64_t g_stepped_at = 0;
uint32_t g_over = 0;
uint32_t g_under = 0;
// The scale the regulator holds the render to (1: no limit), as float bits.
std::atomic<uint32_t> g_held{0x3F80'0000};
// The scale the settings ask for (dlss.cpp), as float bits; 0: not told yet.
std::atomic<uint32_t> g_asked{0};
// DLSS answers and the title's frame reset is hooked (dlss.cpp, every frame).
std::atomic<bool> g_allowed{false};

float f32(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

uint32_t bits(float f) {
    uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}

// The window judged (under the lock): a step down, up, or none.
void judge(uint64_t now) {
    if (g_busy.size() < 8) {
        g_busy.clear();
        return;
    }
    std::sort(g_busy.begin(), g_busy.end());
    const float p75 = g_busy[std::min(g_busy.size() - 1, g_busy.size() * 3 / 4)];
    const size_t frames = g_busy.size();
    g_busy.clear();
    const uint32_t cap = framecap_fps();
    const float budget = 1000.0f / float(cap > 0 ? cap : 30);
    const float asked = f32(g_asked.load(std::memory_order_relaxed));
    if (!(asked > 0.0f)) return;
    const float held = std::min(f32(g_held.load(std::memory_order_relaxed)), asked);
    const float down = std::max(held * STEP, FLOOR);
    const float up = std::min(held / STEP, asked);
    g_over = p75 > budget * 0.95f ? g_over + 1 : 0;
    // (the card's time follows the pixels: the scale's square)
    const float predicted = p75 * (up / held) * (up / held);
    g_under = up > held && predicted < budget * 0.85f ? g_under + 1 : 0;
    if (now - g_stepped_at < BETWEEN_STEPS_MS && g_stepped_at != 0) return;
    float to = held;
    if (g_over >= DOWN_WINDOWS && down < held - 0.001f) to = down;
    else if (g_under >= UP_WINDOWS) to = up;
    if (to == held) return;
    g_stepped_at = now;
    g_over = 0;
    g_under = 0;
    g_held.store(bits(to >= asked - 0.001f ? 1.0f : to), std::memory_order_relaxed);
    logf(Level::Info, TARGET,
         "dynamic resolution: the card busy {:.1f} ms a frame (75th percentile of {} frames) against {:.1f} ms at the "
         "cap's {} fps: render scale {:.3f} -> {:.3f} at the title's next frame reset (settings ask {:.3f}; lowest "
         "{:.2f}; VICIOUS_DYNAMIC_RES=1: on)",
         p75, frames, budget, cap > 0 ? cap : 30, held, to, asked, FLOOR);
}

}  // namespace

bool dynres_on() {
    static const bool on = [] {
        std::string v = env("VICIOUS_DYNAMIC_RES");
        std::erase_if(v, [](unsigned char c) { return std::isspace(c) != 0; });
        const bool yes = v == "1";
        logf(Level::Info, TARGET,
             "dynamic resolution (VICIOUS_DYNAMIC_RES) on={}: the render scale held to the frame cap by the card's "
             "busy time, steps of {:.2f} at frame resets, lowest {:.2f}",
             yes, STEP, FLOOR);
        return yes;
    }();
    return on;
}

void dynres_card(float busy_ms) {
    if (!dynres_on() || !std::isfinite(busy_ms) || busy_ms <= 0.0f) return;
    const uint64_t now = ms_since_start();
    std::lock_guard hold(g_lock);
    if (!g_allowed.load(std::memory_order_relaxed)) {
        // (no step can be taken: the window starts again when one can)
        g_busy.clear();
        g_window_since = now;
        g_over = 0;
        g_under = 0;
        return;
    }
    if (g_window_since == 0) g_window_since = now;
    g_busy.push_back(busy_ms);
    if (now - g_window_since < WINDOW_MS) return;
    g_window_since = now;
    judge(now);
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

// The scale the regulator holds the render to (1: no limit).
float vicious_gpu_dynres_held(void) {
    if (!dynres_on()) return 1.0f;
    return f32(g_held.load(std::memory_order_relaxed));
}

// dlss.cpp, at every frame of the title's render thread: whether a step can
// be taken (DLSS answers, the frame reset is hooked) and the scale the
// settings ask for.
void vicious_gpu_dynres_state(int32_t allowed, float asked) {
    g_allowed.store(allowed != 0, std::memory_order_relaxed);
    g_asked.store(bits(asked), std::memory_order_relaxed);
}

}  // extern "C"
