// VICIOUS_FULLSCREEN=exclusive: cave alone, no other tribe at the wall.
// (Window lies over whole wall first, as in borderless. Then the wall itself is taken. Taken away or refused: borderless is what is left.)
// (Hand that owns the window does the taking: old tribe's first hand, it hears all calls. Hand that paints only asks, and paints nothing till told.)
#include "gpu/host/hostshow.h"

#include <windows.h>

#include <dxgi1_6.h>

#include <atomic>
#include <chrono>
#include <utility>

namespace vicious::gpu::host::show {

namespace {

using Clock = std::chrono::steady_clock;

// (Times it asks when told no, and rest between.)
constexpr uint32_t MOST_TRIES = 5;
constexpr auto REST = std::chrono::seconds(2);

enum What : WPARAM { ENTER, LEAVE, AGAIN };

std::atomic<bool> HELD{false};           // the swap chain has the screen, as last seen
std::atomic<bool> CHANGING{false};     // the window's thread is at it
std::atomic<bool> CHANGED{false};      // it is done, not yet taken over
std::atomic<bool> REMADE{false};       // with its buffers made again
std::atomic<bool> WINDOW_NEXT{false};  // the window goes back to its frame after it
std::atomic<uint32_t> TRIES{0};
Clock::time_point g_rest;  // the presenting side's

Locked<Com<IDXGISwapChain3>>& chain() {
    static auto* held = new Locked<Com<IDXGISwapChain3>>();
    return *held;
}

UINT exclusive_message() {
    static const UINT message = RegisterWindowMessageW(L"vicious.exclusive");
    return message;
}

}  // namespace

bool exclusive_in() { return HELD.load(std::memory_order_acquire); }

Turn exclusive_turn(IDXGISwapChain3* swap_chain, HWND hwnd) {
    if (CHANGING.load(std::memory_order_acquire)) return Turn::Wait;
    const bool wished = FULLSCREEN.load(std::memory_order_acquire) == EXCLUSIVE;
    const bool was = HELD.load(std::memory_order_acquire), changed = CHANGED.exchange(false, std::memory_order_acq_rel);
    if (!wished && !was && !changed) return Turn::Show;
    if (changed) return REMADE.load(std::memory_order_acquire) ? Turn::Taken : Turn::Remake;
    BOOL full = FALSE;
    if (FAILED(swap_chain->GetFullscreenState(&full, nullptr))) return Turn::Show;
    const bool now = full != FALSE;
    // (Wall came or went and nobody here asked: another window in front, or back.)
    if (now != was) return Turn::Again;
    if (WINDOW_NEXT.load(std::memory_order_acquire)) return Turn::Leave;
    const bool wanted = wished && covers_monitor(hwnd);
    if (wanted == now) return Turn::Show;
    if (now) return Turn::Leave;
    if (TRIES.load(std::memory_order_relaxed) >= MOST_TRIES || Clock::now() < g_rest) return Turn::Show;
    return GetForegroundWindow() == hwnd && !IsIconic(hwnd) ? Turn::Enter : Turn::Show;
}

void exclusive_ask(IDXGISwapChain3* swap_chain, HWND hwnd, Turn turn) {
    g_rest = Clock::now() + REST;
    swap_chain->AddRef();
    *chain().lock() = Com<IDXGISwapChain3>(swap_chain);
    CHANGING.store(true, std::memory_order_release);
    const What what = turn == Turn::Enter ? ENTER : turn == Turn::Leave ? LEAVE : AGAIN;
    if (PostMessageW(hwnd, exclusive_message(), what, 0)) return;
    *chain().lock() = Com<IDXGISwapChain3>();
    CHANGING.store(false, std::memory_order_release);
}

bool exclusive_act(HWND hwnd, UINT message, WPARAM what) {
    if (message != exclusive_message()) return false;
    const Com<IDXGISwapChain3> swap_chain = std::exchange(*chain().lock(), Com<IDXGISwapChain3>());
    if (!swap_chain) return true;
    HRESULT hr = S_OK;
    if (what != AGAIN) hr = swap_chain->SetFullscreenState(what == ENTER ? TRUE : FALSE, nullptr);
    BOOL full = FALSE;
    swap_chain->GetFullscreenState(&full, nullptr);
    // (Wall changed hands: skins must be cut again before next painting. Here, so window's own words come straight to this hand.)
    const HRESULT cut = same_buffers(swap_chain.get());
    const bool in = full != FALSE;
    if (in) {
        TRIES.store(0, std::memory_order_relaxed);
    } else if (what == ENTER) {
        const uint32_t tries = TRIES.fetch_add(1, std::memory_order_relaxed) + 1;
        logf(Level::Warn, TARGET, "exclusive full screen: refused ({:#010x}), try {} of {}{}", uint32_t(hr), tries, MOST_TRIES,
             tries >= MOST_TRIES ? "; the borderless window stays" : "");
    }
    HELD.store(in, std::memory_order_release);
    REMADE.store(SUCCEEDED(cut), std::memory_order_release);
    logf(Level::Info, TARGET, "exclusive full screen: the game has the screen to itself={} buffers again={:#010x}", in, uint32_t(cut));
    if (what != ENTER && !in && WINDOW_NEXT.exchange(false, std::memory_order_acq_rel)) switch_borderless(hwnd);
    CHANGED.store(true, std::memory_order_release);
    CHANGING.store(false, std::memory_order_release);
    return true;
}

bool exclusive_window_next() {
    TRIES.store(0, std::memory_order_relaxed);
    if (!HELD.load(std::memory_order_acquire) && !CHANGING.load(std::memory_order_acquire)) return false;
    WINDOW_NEXT.store(true, std::memory_order_release);
    return true;
}

void exclusive_let_go(IDXGISwapChain3* swap_chain) {
    if (HELD.exchange(false, std::memory_order_acq_rel)) swap_chain->SetFullscreenState(FALSE, nullptr);
}

}  // namespace vicious::gpu::host::show

extern "C" int32_t vicious_gpu_hostdev_exclusive(void) { return vicious::gpu::host::show::exclusive_in() ? 1 : 0; }
