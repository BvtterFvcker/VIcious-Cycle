// What the picture's two halves share: the presenter (hostshow.cpp: the swap
// chain, each present, the frame meter) and the window (hostwindow.cpp: our
// own window or the title's, its keys, full screen, its DPI, the screen kept
// awake).
#pragma once

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "gpu/host/host.h"

namespace vicious::gpu::host::show {

// A width and a height.
using Size = std::pair<uint32_t, uint32_t>;

// The window the swap chain shows the picture in, as a number; 0 before
// there is one.
extern std::atomic<size_t> SHOWN_IN;
// Full screen as the settings menu last asked; sent to the window once there
// is one.
extern std::atomic<bool> FULLSCREEN;

// The text without the blanks at either end.
std::string trim(std::string_view text);

// ---- hostwindow.cpp ----

// Whether `hwnd` still names a window.
bool window_alive(HWND hwnd);
// A visible top-level window of this process: the one the title made, if it
// made one.
std::optional<HWND> title_window();
// A window of the given client size, owned by a message thread of its own.
Result<HWND> window(uint32_t width, uint32_t height);
// The window's title bar black with white text (Windows 11; older systems
// ignore it).
void caption_colours(HWND hwnd);
// Tells the picture's window the full-screen wish, if there is a window.
void send_fullscreen();
// The client size of `hwnd` in its monitor's pixels; none while it is
// minimized.
std::optional<Size> client_size(HWND hwnd);
// VICIOUS_KEEP_AWAKE (on unless 0): from the first swap chain on, the screen
// and the system stay awake while the game runs. Once a run.
void keep_awake();
// What the window side does with a message of the picture's window before
// anything else (F2, the full-screen wish, Alt+Enter): true if it took it.
bool alt_enter(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
// What the input side made of a window message, if it took it.
std::optional<LRESULT> window_input(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);

// ---- screenbeat.cpp ----

// The refreshes the next present stays for: `interval` (V-sync's, 0 or 1), or
// as many as a frame of the frame cap has where the screen can set its beat.
// Waits for the screen where presents have piled up.
UINT screen_beat(HWND hwnd, IDXGISwapChain3* swap_chain, UINT interval);

// ---- hostshow.cpp ----

// The flags of a present at interval 0 (with tearing where the system has
// it).
UINT present_flags();
// A swap chain's Present returned `result`.
void presented(HRESULT result);

}  // namespace vicious::gpu::host::show
