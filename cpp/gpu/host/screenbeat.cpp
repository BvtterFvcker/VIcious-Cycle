// A capped frame shown for a whole number of the screen's refreshes.
//
// With V-sync on, no generated frames, and a frame cap whose slot is 1 to 4
// refreshes of the window's screen (within a 200th: 30 frames a second at 60
// and 120 Hz; 36, 48 and 72 at 144 Hz), each present stays for that many
// refreshes (Present's sync interval) and the game's ticks are held to those
// refreshes less a thousandth: the screen sets the beat. By the clock alone
// the two drift, and now and then a frame stays a refresh too long or too
// short. The thousandth less would fill the swap chain's queue in time, a
// frame of delay each: while 2 or more presents are still to be shown, a
// vertical blank is waited for first, at most as many as a frame has.
//
// Even presents (even_beat; VICIOUS_EVEN_SHOWN=1, off unless set, and only
// under a frame cap). The cap starts the game's ticks evenly, but a frame's
// work takes some ms more or less than the last one's, and its picture comes
// that much earlier or later: motion is even in the game and uneven on the
// screen. With it a picture that is ready early waits for its beat, one cap
// interval after the last. Where the beat lies follows the pictures: a late
// one moves it later by its lateness, LATER at most, an early one moves it
// SOONER earlier, so that about one in ten is late and the others wait no
// longer than they must; one more than half an interval late starts it again.
// A game that does not reach its cap is late each time and waits for nothing.
#include "gpu/host/hostshow.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <utility>

#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "gpu/clock.h"
#include "gpu/screens.h"

namespace vicious::gpu::host::show {

namespace {

using Clock = std::chrono::steady_clock;

// The most refreshes a present can stay (Present's sync interval).
constexpr uint32_t MOST = 4;

// The refresh time of `monitor`, exactly, nanoseconds; 0: not known.
uint64_t refresh_of(HMONITOR monitor) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(monitor, &info)) return 0;
    for (const DISPLAYCONFIG_PATH_INFO& path : screen_paths()) {
        if (!screen_shows(path, info.szDevice)) continue;
        const DISPLAYCONFIG_RATIONAL& rate = path.targetInfo.refreshRate;
        if (rate.Numerator != 0) return uint64_t(rate.Denominator) * 1'000'000'000 / rate.Numerator;
    }
    return 0;
}

// The refresh time of the window's screen: asked again when the window is on
// another one, and every AGAIN (the player may change it).
struct Screen {
    HMONITOR monitor = nullptr;
    uint64_t refresh = 0;
    Clock::time_point asked{};
};
constexpr auto AGAIN = std::chrono::seconds(10);

uint64_t refresh_now(HWND hwnd) {
    static std::mutex lock;
    static Screen screen;
    const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    const Clock::time_point now = Clock::now();
    std::lock_guard held(lock);
    if (monitor != screen.monitor || now - screen.asked >= AGAIN) screen = {monitor, refresh_of(monitor), now};
    return screen.refresh;
}

// The presents not shown yet; 0 also where that is not known.
uint32_t queued(IDXGISwapChain3* swap_chain) {
    UINT sent = 0;
    DXGI_FRAME_STATISTICS shown{};
    if (FAILED(swap_chain->GetLastPresentCount(&sent)) || FAILED(swap_chain->GetFrameStatistics(&shown))) return 0;
    const uint32_t between = sent - shown.PresentCount;
    return between <= 16 ? between : 0;
}

// The even beat; only the thread that presents touches it.
constexpr Clock::duration LATER = std::chrono::microseconds(1800), SOONER = std::chrono::microseconds(200),
                          MOST_HELD = std::chrono::milliseconds(8);
struct Beat {
    uint64_t slot = 0;
    Clock::time_point due{};
    EvenBeat taken;
};
Beat g_beat;

}  // Namespace

void even_beat() {
    static const bool on = env("VICIOUS_EVEN_SHOWN") == "1";
    if (!on) return;
    Beat& b = g_beat;
    const uint64_t slot = vicious_gpu_framecap_slot();
    const Clock::duration interval = std::chrono::duration_cast<Clock::duration>(std::chrono::nanoseconds(slot));
    const Clock::time_point now = Clock::now();
    if (slot != b.slot) b.due = {};
    b.slot = slot;
    if (slot == 0) return;
    ++b.taken.presents;
    const Clock::duration late = now - b.due;
    if (late > interval / 2 || late < -interval) {
        b.due = now + interval;
        return;
    }
    if (late >= Clock::duration::zero()) {
        b.due += std::min(late, LATER) + interval;
        return;
    }
    // Early by more than a wait may be: the beat comes nearer at once.
    b.due = std::min(b.due, now + MOST_HELD);
    {
        VICIOUS_GPU_ZONE("even presents: waiting for the beat");
        vicious::gpu::sleep_until(b.due);
    }
    ++b.taken.held;
    b.taken.us += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - now).count());
    b.due += interval - SOONER;
}

EvenBeat even_beat_taken() { return std::exchange(g_beat.taken, {}); }

UINT screen_beat(HWND hwnd, IDXGISwapChain3* swap_chain, UINT interval) {
    const uint64_t slot =
        interval == 1 && vicious_gpu_dlssfg_generated_each() == 0 ? vicious_gpu_framecap_slot() : 0;
    const uint64_t refresh = slot != 0 ? refresh_now(hwnd) : 0;
    uint32_t n = refresh != 0 ? uint32_t((slot + refresh / 2) / refresh) : 0;
    if (n > MOST || uint64_t(std::abs(int64_t(n * refresh) - int64_t(slot))) * 200 > slot) n = 0;
    const uint64_t shown = n * refresh;
    // (Thousandth less: waiting row stays stuffed, big wall never starves.)
    vicious_gpu_framecap_screen(shown - shown / 1000);
    static std::atomic<uint32_t> was{0};
    if (was.exchange(n, std::memory_order_relaxed) != n) {
        if (n != 0)
            logf(Level::Info, TARGET,
                 "V-sync: the frame cap is {} refreshes of the screen ({:.3f} Hz): each frame stays that long, the "
                 "screen sets the beat",
                 n, 1e9 / double(refresh));
        else
            logf(Level::Info, TARGET, "V-sync: the frame cap goes by the clock again");
    }
    if (n == 0) return interval;
    if (queued(swap_chain) >= 2) {
        Com<IDXGIOutput> output;
        if (SUCCEEDED(swap_chain->GetContainingOutput(output.put())))
            for (uint32_t i = 0; i < n && queued(swap_chain) >= 2; i++)
                if (FAILED(output->WaitForVBlank())) break;
    }
    return n;
}

}  // namespace vicious::gpu::host::show
