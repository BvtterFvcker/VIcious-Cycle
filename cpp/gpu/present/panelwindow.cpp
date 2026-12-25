// The performance panel in a window of its own (VICIOUS_PERF_WINDOW=1; the
// launcher's "Overlay in its own window"): without a frame, above the other
// windows, never given the keyboard. It is dragged by any part of it, on any
// monitor, and stands where it was left at the next start; the first time on
// another monitor than the title's window if there is one. A thread of its
// own draws each panel handed over and shows it; the title's frame is left
// as it is and the present copies nothing for it.
#include "gpu/present/overlay.h"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "gpu/common.h"

namespace vicious::gpu::present {
namespace {

constexpr const char* TARGET = "vicious_gpu::perf";
constexpr const wchar_t* CLASS = L"vicious panel";
// What the window's thread is told: a panel stands in NEXT; hide the window.
constexpr UINT DRAW = WM_APP, HIDE = WM_APP + 1;

std::mutex LOCK;
// Under LOCK: the newest panel not drawn yet, the window once made, whether
// its thread was started, and whether the window could not be made.
std::optional<Panel> NEXT;
HWND WINDOW = nullptr;
bool STARTED = false;
bool FAILED_TO_MAKE = false;

// The window's own, used on its thread alone: the picture as Windows takes
// it (blue, green, red, nothing), and where the pointer holds the window.
std::vector<uint32_t> PIXELS;
int WIDTH = 0, HEIGHT = 0;
std::optional<POINT> HELD_AT;

std::filesystem::path place_file() {
    wchar_t dir[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"VICIOUS_LAUNCH_DIR", dir, MAX_PATH);
    return n == 0 || n >= MAX_PATH ? std::filesystem::path() : std::filesystem::path(dir) / L"overlay-window.txt";
}

void keep_place(HWND hwnd) {
    RECT r{};
    const std::filesystem::path file = place_file();
    if (file.empty() || !GetWindowRect(hwnd, &r)) return;
    if (FILE* f = nullptr; _wfopen_s(&f, file.c_str(), L"w") == 0 && f) {
        std::fprintf(f, "%ld %ld\n", r.left, r.top);
        std::fclose(f);
    }
}

// Where it was left, if a monitor still shows that place; else the top left
// corner of a monitor the title's window is not on; else of the title's.
POINT first_place() {
    if (const std::filesystem::path file = place_file(); !file.empty()) {
        if (FILE* f = nullptr; _wfopen_s(&f, file.c_str(), L"r") == 0 && f) {
            long x = 0, y = 0;
            const bool read = fscanf_s(f, "%ld %ld", &x, &y) == 2;
            std::fclose(f);
            if (read && MonitorFromPoint(POINT{x + 16, y + 16}, MONITOR_DEFAULTTONULL)) return POINT{x, y};
        }
    }
    // The title's monitor, and the first that is not it.
    std::pair<HMONITOR, HMONITOR> monitors{MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), nullptr};
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR monitor, HDC, LPRECT, LPARAM out) -> BOOL {
            auto& [title, other] = *reinterpret_cast<std::pair<HMONITOR, HMONITOR>*>(out);
            if (monitor != title) other = monitor;
            return other == nullptr;
        },
        reinterpret_cast<LPARAM>(&monitors));
    MONITORINFO info{};
    info.cbSize = sizeof info;
    GetMonitorInfoW(monitors.second ? monitors.second : monitors.first, &info);
    return POINT{info.rcWork.left + 24, info.rcWork.top + 24};
}

void draw(HWND hwnd) {
    std::optional<Panel> panel;
    {
        std::lock_guard held(LOCK);
        panel.swap(NEXT);
    }
    if (!panel) return;
    const Picture picture = draw_panel(*panel, GetDpiForWindow(hwnd));
    PIXELS.resize(picture.pixels.size());
    for (size_t i = 0; i < PIXELS.size(); i++) {
        const auto [r, g, b] = picture.pixels[i];
        PIXELS[i] = uint32_t(r) << 16 | uint32_t(g) << 8 | b;
    }
    if (WIDTH != int(picture.width) || HEIGHT != int(picture.height)) {
        WIDTH = int(picture.width);
        HEIGHT = int(picture.height);
        SetWindowPos(hwnd, nullptr, 0, 0, WIDTH, HEIGHT, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (!IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    InvalidateRect(hwnd, nullptr, FALSE);
}

LRESULT CALLBACK panel_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
        case DRAW: draw(hwnd); return 0;
        case HIDE: ShowWindow(hwnd, SW_HIDE); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            const HDC dc = BeginPaint(hwnd, &paint);
            if (dc && !PIXELS.empty()) {
                BITMAPINFO info{};
                info.bmiHeader.biSize = sizeof info.bmiHeader;
                info.bmiHeader.biWidth = WIDTH;
                // (Rows from the top down.)
                info.bmiHeader.biHeight = -HEIGHT;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                SetDIBitsToDevice(dc, 0, 0, DWORD(WIDTH), DWORD(HEIGHT), 0, 0, 0, UINT(HEIGHT), PIXELS.data(), &info,
                                  DIB_RGB_COLORS);
            }
            EndPaint(hwnd, &paint);
            return 0;
        }
        // The title's window stays the one with the keyboard.
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_LBUTTONDOWN: {
            POINT at{};
            RECT r{};
            if (GetCursorPos(&at) && GetWindowRect(hwnd, &r)) {
                HELD_AT = POINT{at.x - r.left, at.y - r.top};
                SetCapture(hwnd);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT at{};
            if (HELD_AT && GetCursorPos(&at))
                SetWindowPos(hwnd, nullptr, at.x - HELD_AT->x, at.y - HELD_AT->y, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_LBUTTONUP: ReleaseCapture(); return 0;
        case WM_CAPTURECHANGED:
            if (HELD_AT) keep_place(hwnd);
            HELD_AT.reset();
            return 0;
        // Another monitor's text size: the next panel is drawn at it.
        case WM_DPICHANGED: return 0;
        default: return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

void window_thread() {
    SetThreadDescription(GetCurrentThread(), L"vicious panel");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof cls;
    cls.lpfnWndProc = panel_proc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = CLASS;
    cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32646));
    RegisterClassExW(&cls);
    const POINT at = first_place();
    const HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, CLASS, L"VIcious Cycle: performance",
                                      WS_POPUP, at.x, at.y, 1, 1, nullptr, nullptr, cls.hInstance, nullptr);
    const DWORD error = GetLastError();
    {
        std::lock_guard held(LOCK);
        WINDOW = hwnd;
        FAILED_TO_MAKE = hwnd == nullptr;
    }
    if (!hwnd) {
        logf(Level::Warn, TARGET, "the panel's own window could not be made (error {}); it shows in the picture", error);
        return;
    }
    logf(Level::Info, TARGET, "the panel shows in a window of its own at {}, {}", at.x, at.y);
    // The panel handed over before there was a window.
    draw(hwnd);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0)) DispatchMessageW(&message);
}

}  // namespace

bool panel_window_on() {
    static const bool on = env("VICIOUS_PERF_WINDOW") == "1";
    return on;
}

bool show_in_window(Panel panel) {
    std::lock_guard held(LOCK);
    if (FAILED_TO_MAKE) return false;
    const bool told = NEXT.has_value();
    NEXT = std::move(panel);
    if (!STARTED) {
        STARTED = true;
        std::thread(window_thread).detach();
    } else if (WINDOW && !told) {
        PostMessageW(WINDOW, DRAW, 0, 0);
    }
    return true;
}

void hide_window() {
    std::lock_guard held(LOCK);
    NEXT.reset();
    if (WINDOW) PostMessageW(WINDOW, HIDE, 0, 0);
}

}  // namespace vicious::gpu::present
