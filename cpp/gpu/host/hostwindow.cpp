// The picture's window: the title's (the first visible window of this
// process) or one of ours on a message thread of its own; the keys the layer
// takes in it before the title does (F2 frees the mouse pointer, Alt+Enter
// switches between the window as it was and a borderless window over its
// monitor), the settings menu's full-screen wish, the window's dark title
// bar, the monitor's DPI for what the layer draws over the picture, the
// input side's handler of window messages, and the screen kept awake while
// the game runs. The swap chain and the frame meter: hostshow.cpp.
#include "gpu/host/hostshow.h"

#include <windows.h>

#include <dwmapi.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <future>
#include <mutex>
#include <optional>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>

namespace vicious::gpu::host::show {

namespace {

// The error a failed system call left, as a host error.
HostError last_error() { return HostError{HRESULT_FROM_WIN32(GetLastError()), {}}; }

// What the input side (the console's mouse and keyboard) does with a window
// message: 1 and the procedure's result when it took it. Set once.
using InputHandler = int32_t (*)(void* hwnd, uint32_t message, size_t wparam, intptr_t lparam, intptr_t* result);
std::atomic<InputHandler> WINDOW_INPUT{nullptr};

// The mouse pointer, freed with F2.
std::atomic<bool> FREE_CURSOR{false};

// The system's arrow (IDC_ARROW, named for the wide calls).
const LPCWSTR ARROW = MAKEINTRESOURCEW(32512);

void show_arrow() {
    if (HCURSOR arrow = LoadCursorW(nullptr, ARROW)) SetCursor(arrow);
}

void toggle_free_cursor() {
    bool was = FREE_CURSOR.load(std::memory_order_acquire);
    while (!FREE_CURSOR.compare_exchange_weak(was, !was, std::memory_order_acq_rel, std::memory_order_acquire)) {
    }
    const bool free = !was;
    // On the window's own thread.
    if (free) {
        ClipCursor(nullptr);
        for (int i = 0; i < 16; i++)
            if (ShowCursor(TRUE) >= 0) break;
        show_arrow();
    } else {
        SetCursor(nullptr);
    }
    logf(Level::Info, TARGET, "mouse pointer: F2 free={}", free);
}

// The message the settings menu's full-screen wish is posted to the window
// as (the same number for the whole session).
UINT fullscreen_message() {
    static const UINT message = RegisterWindowMessageW(L"vicious.fullscreen");
    return message;
}

// How a window was before switch_borderless made it cover its monitor.
struct Windowed {
    size_t hwnd = 0;
    LONG_PTR style = 0;
    LONG_PTR ex_style = 0;
    WINDOWPLACEMENT placement{};
};

Locked<std::optional<Windowed>>& windowed() {
    static auto* held = new Locked<std::optional<Windowed>>();
    return *held;
}

}  // namespace

// Over the monitor it is on, or its frame, place and size put back.
void switch_borderless(HWND hwnd) {
    // Not held while the window is moved: that sends it messages.
    const std::optional<Windowed> was = std::exchange(*windowed().lock(), std::nullopt);
    if (was && was->hwnd == reinterpret_cast<size_t>(hwnd)) {
        SetWindowLongPtrW(hwnd, GWL_STYLE, was->style);
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, was->ex_style);
        SetWindowPlacement(hwnd, &was->placement);
        // The frame put back is drawn.
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        logf(Level::Debug, TARGET, "Alt+Enter: the window is back as it was");
        return;
    }
    // A maximized or minimized window is put to its normal place first, or
    // the monitor-sized window it becomes is the wrong size and the frame
    // comes back wrong.
    if (IsZoomed(hwnd) || IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    WINDOWPLACEMENT placement{};
    placement.length = sizeof placement;
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    if (!GetWindowPlacement(hwnd, &placement) ||
        !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
        logf(Level::Warn, TARGET, "Alt+Enter: the window's place or its monitor is not known; the window stays as it is");
        return;
    }
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    const LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const LONG_PTR frame = LONG_PTR(WS_OVERLAPPEDWINDOW);
    const LONG_PTR edges = LONG_PTR(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style & ~frame);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex_style & ~edges);
    const RECT m = monitor.rcMonitor;
    SetWindowPos(hwnd, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    *windowed().lock() = Windowed{reinterpret_cast<size_t>(hwnd), style, ex_style, placement};
    logf(Level::Debug, TARGET, "Alt+Enter: the window covers its monitor, without a frame left={} top={} width={} height={}",
         m.left, m.top, m.right - m.left, m.bottom - m.top);
}

bool covers_monitor(HWND hwnd) {
    auto w = windowed().lock();
    return w->has_value() && (*w)->hwnd == reinterpret_cast<size_t>(hwnd);
}

namespace {

LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (alt_enter(hwnd, message, wparam, lparam)) return 0;
    if (const std::optional<LRESULT> handled = window_input(hwnd, message, wparam, lparam)) return *handled;
    // The default handling for our window.
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

Result<HWND> make_window(uint32_t width, uint32_t height) {
    constexpr const wchar_t* CLASS = L"vicious";
    // Registers our class once and creates a window of it.
    const HMODULE instance = GetModuleHandleW(nullptr);
    if (!instance) return last_error();
    const HCURSOR arrow = LoadCursorW(nullptr, ARROW);
    if (!arrow) return last_error();
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof cls;
    cls.lpfnWndProc = window_proc;
    cls.hInstance = instance;
    cls.lpszClassName = CLASS;
    cls.hCursor = arrow;
    // Black until the first picture.
    cls.hbrBackground = HBRUSH(GetStockObject(BLACK_BRUSH));
    RegisterClassExW(&cls);
    RECT rect{0, 0, LONG(width), LONG(height)};
    if (!AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE)) return last_error();
    const HWND hwnd = CreateWindowExW(0, CLASS, L"VIcious Cycle", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT,
                                      CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
                                      instance, nullptr);
    if (!hwnd) return last_error();
    // The awareness the program set at its start (cpp/app/main.cpp): a window
    // that is not per-monitor aware is stretched by Windows display scaling, a
    // blurry picture.
    const bool aware =
        GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(hwnd)) == DPI_AWARENESS_PER_MONITOR_AWARE;
    logf(Level::Info, TARGET, "window: per-monitor DPI aware={} at {} dpi",
         aware, GetDpiForWindow(hwnd));
    return hwnd;
}

// The standard message loop of this thread's window.
void pump() {
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

// The per-monitor DPI awareness this thread asks for while it measures
// (DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2).
const DPI_AWARENESS_CONTEXT PER_MONITOR = DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2;

}  // namespace

bool window_alive(HWND hwnd) { return IsWindow(hwnd) != FALSE; }

// The title's window: the largest shown one of this process that no other
// window owns. (Overlays and trainers put small ones of their own in here.)
std::optional<HWND> title_window() {
    struct Found {
        std::optional<HWND> window;
        int64_t area = -1;
    } found;
    EnumWindows(
        [](HWND hwnd, LPARAM out) -> BOOL {
            DWORD process = 0;
            GetWindowThreadProcessId(hwnd, &process);
            // (The performance panel's own window is a tool window.)
            if (process == GetCurrentProcessId() && IsWindowVisible(hwnd) &&
                (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0 && !GetWindow(hwnd, GW_OWNER)) {
                // (restored size: a minimised window's own is a few pixels)
                WINDOWPLACEMENT placed{};
                placed.length = sizeof placed;
                RECT r{};
                if (GetWindowPlacement(hwnd, &placed)) r = placed.rcNormalPosition;
                const int64_t area = int64_t(r.right - r.left) * int64_t(r.bottom - r.top);
                Found& best = *reinterpret_cast<Found*>(out);
                if (area > best.area) best = {hwnd, area};
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&found));
    return found.window;
}

Result<HWND> window(uint32_t width, uint32_t height) {
    auto made = std::make_shared<std::promise<Result<HWND>>>();
    std::future<Result<HWND>> answer = made->get_future();
    try {
        std::thread([made, width, height] {
            SetThreadDescription(GetCurrentThread(), L"vicious-window");
            Result<HWND> window = make_window(width, height);
            const bool ok = std::holds_alternative<HWND>(window);
            made->set_value(std::move(window));
            if (ok) pump();
        }).detach();
    } catch (const std::system_error&) {
        return HostError{S_OK, {}};
    }
    try {
        return answer.get();
    } catch (const std::future_error&) {
        return HostError{S_OK, {}};
    }
}

void caption_colours(HWND hwnd) {
    constexpr DWORD DWMWA_DARK = 20;
    constexpr DWORD DWMWA_BORDER = 34;
    constexpr DWORD DWMWA_CAPTION = 35;
    constexpr DWORD DWMWA_TEXT = 36;
    const DWORD dark = 1, black = 0x00000000, white = 0x00FFFFFF;
    // Plain attribute sets on our own window, the values live through the
    // calls.
    const auto set = [&](DWORD attribute, const DWORD& value) {
        DwmSetWindowAttribute(hwnd, attribute, &value, 4);
    };
    set(DWMWA_DARK, dark);
    set(DWMWA_CAPTION, black);
    set(DWMWA_BORDER, black);
    set(DWMWA_TEXT, white);
}

void send_fullscreen() {
    const size_t hwnd = SHOWN_IN.load(std::memory_order_acquire);
    if (hwnd == 0) return;
    const int32_t mode = FULLSCREEN.load(std::memory_order_acquire);
    const bool on = mode != 0;
    logf(Level::Info, TARGET, "fullscreen: asked of the window on={} exclusive={}", on, mode == EXCLUSIVE);
    // Posts a number to the picture's window; no pointers.
    if (!PostMessageW(reinterpret_cast<HWND>(hwnd), fullscreen_message(), WPARAM(on ? 1 : 0), 0)) {
        const HostError e = last_error();
        logf(Level::Warn, TARGET, "fullscreen: the window was not told: {}", e.text());
    }
}

std::optional<Size> client_size(HWND hwnd) {
    // Plain queries of a window of this process; the thread's context is put
    // back as it was.
    const DPI_AWARENESS_CONTEXT was = SetThreadDpiAwarenessContext(PER_MONITOR);
    std::optional<Size> client;
    RECT rect{};
    if (GetClientRect(hwnd, &rect) && rect.right > rect.left && rect.bottom > rect.top)
        client = Size{uint32_t(rect.right - rect.left), uint32_t(rect.bottom - rect.top)};
    if (was) SetThreadDpiAwarenessContext(was);
    return client;
}

void keep_awake() {
    static std::once_flag once;
    std::call_once(once, [] {
        if (trim(env("VICIOUS_KEEP_AWAKE")) == "0") {
            logf(Level::Info, TARGET, "screen: may sleep while the game runs (VICIOUS_KEEP_AWAKE=0)");
            return;
        }
        // A pad's input does not count as input to Windows, so the screen
        // would sleep in play. The request lasts while the thread that made
        // it does: a thread of ours, which takes it back at the program's end.
        static const HANDLE ended = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        try {
            std::thread([] {
                SetThreadDescription(GetCurrentThread(), L"vicious-awake");
                const bool asked =
                    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED) != 0;
                logf(Level::Info, TARGET, "screen: kept awake while the game runs (VICIOUS_KEEP_AWAKE=0 lets it sleep) asked={}",
                     asked);
                if (ended) WaitForSingleObject(ended, INFINITE);
                SetThreadExecutionState(ES_CONTINUOUS);
            }).detach();
        } catch (const std::system_error&) {
            logf(Level::Info, TARGET, "screen: kept awake while the game runs (VICIOUS_KEEP_AWAKE=0 lets it sleep) asked={}",
                 false);
            return;
        }
        if (ended) std::atexit([] { SetEvent(ended); });
    });
}

// The window moved or sized by its bar and edges, a step at each move of the
// mouse. (Windows does it in a loop of its own inside the window's procedure,
// and the game, whose thread that is, stands still for as long as the button
// is held.) Whether the message was one of these. Window thread only.
bool own_drag(HWND hwnd, UINT message, WPARAM wparam) {
    struct Drag {
        HWND window = nullptr;  // null: none going on
        WPARAM part = 0;        // HTCAPTION, or the edge or corner held
        POINT from{};
        RECT rect{};
        bool moved = false;
    };
    static Drag drag;
    const auto over = [] { drag.window = nullptr; };
    if (message == WM_NCLBUTTONDOWN) {
        if (wparam != HTCAPTION && (wparam < HTLEFT || wparam > HTBOTTOMRIGHT)) return false;
        if (wparam != HTCAPTION && IsZoomed(hwnd)) return false;
        if (!GetCursorPos(&drag.from) || !GetWindowRect(hwnd, &drag.rect)) return false;
        drag.window = hwnd;
        drag.part = wparam;
        drag.moved = false;
        // (Windows brings a window forward in the answer it gives this message, which it does not get.)
        if (GetForegroundWindow() != hwnd) SetForegroundWindow(hwnd);
        SetCapture(hwnd);
        return true;
    }
    if (drag.window != hwnd) return false;
    switch (message) {
        case WM_LBUTTONUP:
            over();
            ReleaseCapture();
            // As Windows' own loop says at its end: the window's monitor is kept then.
            if (drag.moved) PostMessageW(hwnd, WM_EXITSIZEMOVE, 0, 0);
            return true;
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            over();
            return false;
        case WM_MOUSEMOVE: break;
        default: return false;
    }
    POINT at{};
    if (!GetCursorPos(&at)) return true;
    const LONG dx = at.x - drag.from.x, dy = at.y - drag.from.y;
    if (!drag.moved) {
        // A click, until the mouse has gone as far as Windows asks of a drag.
        if (std::abs(dx) < GetSystemMetrics(SM_CXDRAG) && std::abs(dy) < GetSystemMetrics(SM_CYDRAG)) return true;
        drag.moved = true;
        if (IsZoomed(hwnd)) {
            // Down to its normal size, the bar still under the mouse.
            const double along = double(drag.from.x - drag.rect.left) / std::max<LONG>(drag.rect.right - drag.rect.left, 1);
            const LONG top = drag.rect.top;
            ShowWindow(hwnd, SW_RESTORE);
            if (!GetWindowRect(hwnd, &drag.rect)) return true;
            const LONG width = drag.rect.right - drag.rect.left, height = drag.rect.bottom - drag.rect.top;
            drag.rect.left = drag.from.x - LONG(along * width);
            drag.rect.top = top;
            drag.rect.right = drag.rect.left + width;
            drag.rect.bottom = top + height;
        }
    }
    RECT r = drag.rect;
    if (drag.part == HTCAPTION) {
        SetWindowPos(hwnd, nullptr, r.left + dx, r.top + dy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        return true;
    }
    // (Windows holds the sizes to the least the window takes.)
    constexpr LONG LEAST = 200;
    if (drag.part == HTLEFT || drag.part == HTTOPLEFT || drag.part == HTBOTTOMLEFT) r.left = std::min(r.left + dx, r.right - LEAST);
    if (drag.part == HTRIGHT || drag.part == HTTOPRIGHT || drag.part == HTBOTTOMRIGHT) r.right = std::max(r.right + dx, r.left + LEAST);
    if (drag.part == HTTOP || drag.part == HTTOPLEFT || drag.part == HTTOPRIGHT) r.top = std::min(r.top + dy, r.bottom - LEAST);
    if (drag.part == HTBOTTOM || drag.part == HTBOTTOMLEFT || drag.part == HTBOTTOMRIGHT) r.bottom = std::max(r.bottom + dy, r.top + LEAST);
    SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    return true;
}

bool alt_enter(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    const size_t shown = reinterpret_cast<size_t>(hwnd);
    if (shown == SHOWN_IN.load(std::memory_order_acquire) && own_drag(hwnd, message, wparam)) return true;
    // F2 frees the mouse pointer and shows it over the picture; F2 again
    // leaves it to the window.
    if (shown == SHOWN_IN.load(std::memory_order_acquire)) {
        constexpr WPARAM VK_F2_KEY = 0x71;
        if (message == WM_KEYDOWN && wparam == VK_F2_KEY) {
            if ((lparam & (LPARAM(1) << 30)) == 0) toggle_free_cursor();
            return true;
        }
        if (message == WM_SETCURSOR && FREE_CURSOR.load(std::memory_order_acquire)) {
            show_arrow();
            return true;
        }
    }
    // The menu's full-screen setting, handed to the window's own thread.
    if (message == fullscreen_message() && shown == SHOWN_IN.load(std::memory_order_acquire)) {
        if (covers_monitor(hwnd) != (wparam != 0) && (wparam != 0 || !exclusive_window_next())) switch_borderless(hwnd);
        return true;
    }
    if (exclusive_act(hwnd, message, wparam)) return true;
    // Alt held: bit 29 of the key's flags.
    constexpr LPARAM ALT = LPARAM(1) << 29;
    // The key was already down: a repeat.
    constexpr LPARAM REPEAT = LPARAM(1) << 30;
    bool enter = false;
    if (message == WM_SYSKEYDOWN) {
        enter = wparam == VK_RETURN;
    } else if (message == WM_SYSCHAR) {
        // The character the key makes, which the default procedure would turn
        // into the window menu's key.
        enter = wparam == WPARAM('\r');
    }
    if (!enter || (lparam & ALT) == 0 || shown != SHOWN_IN.load(std::memory_order_acquire)) return false;
    if (message == WM_SYSKEYDOWN && (lparam & REPEAT) == 0 && !exclusive_window_next()) switch_borderless(hwnd);
    return true;
}

std::optional<LRESULT> window_input(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    // A latency tool's ping, which the next game tick answers (reflex.cpp).
    if (vicious_gpu_reflex_ping(message) != 0) return LRESULT(0);
    const InputHandler handler = WINDOW_INPUT.load(std::memory_order_acquire);
    if (!handler) return std::nullopt;
    intptr_t result = 0;
    if (handler(hwnd, message, wparam, lparam, &result) == 0) return std::nullopt;
    return LRESULT(result);
}

}  // namespace vicious::gpu::host::show

using namespace vicious::gpu::host;

extern "C" {

int32_t vicious_gpu_hostdev_alt_enter(void* hwnd, uint32_t message, size_t wparam, intptr_t lparam) {
    return show::alt_enter(static_cast<HWND>(hwnd), message, wparam, lparam) ? 1 : 0;
}

void vicious_gpu_hostdev_on_window_input(int32_t (*handler)(void* hwnd, uint32_t message, size_t wparam,
                                                            intptr_t lparam, intptr_t* result)) {
    show::InputHandler none = nullptr;
    show::WINDOW_INPUT.compare_exchange_strong(none, handler);
}

int32_t vicious_gpu_hostdev_window_input(void* hwnd, uint32_t message, size_t wparam, intptr_t lparam,
                                         intptr_t* result) {
    const std::optional<LRESULT> handled = show::window_input(static_cast<HWND>(hwnd), message, wparam, lparam);
    if (!handled) return 0;
    if (result) *result = *handled;
    return 1;
}

int32_t vicious_gpu_hostdev_cursor_free(void) { return show::FREE_CURSOR.load(std::memory_order_acquire) ? 1 : 0; }

void vicious_gpu_hostdev_ask_fullscreen(int32_t mode) {
    show::FULLSCREEN.store(mode, std::memory_order_release);
    show::send_fullscreen();
}

int32_t vicious_gpu_hostdev_shown_dpi(uint32_t* dpi, uint32_t* height) {
    // `MDT_EFFECTIVE_DPI`.
    const HWND hwnd = reinterpret_cast<HWND>(show::SHOWN_IN.load(std::memory_order_acquire));
    if (!hwnd) return 0;
    // Plain queries of a window of this process; the thread's context is put
    // back as it was.
    const DPI_AWARENESS_CONTEXT was = SetThreadDpiAwarenessContext(show::PER_MONITOR);
    UINT x = 0, y = 0;
    const HRESULT asked = GetDpiForMonitor(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &x, &y);
    RECT client{};
    const BOOL sized = GetClientRect(hwnd, &client);
    if (was) SetThreadDpiAwarenessContext(was);
    if (!(asked >= 0 && y > 0 && sized && client.bottom > client.top)) return 0;
    *dpi = y;
    *height = uint32_t(client.bottom - client.top);
    return 1;
}

}  // extern "C"
