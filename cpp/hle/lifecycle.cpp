// The title's life cycle. A console title is never told it is closing:
// quitting it or launching a new game first suspends it (its suspend
// routines run, and it has a second to save) and then ends the process.
// Closing the title's window does the same here; a new launch then starts
// vicious again, which waits for this process to be gone.
#include "hle/lifecycle.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cwchar>
#include <fstream>
#include <functional>
#include <optional>
#include <shared_mutex>
#include <string>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "hle/common.h"
#include "hle/placement.h"
#include "hle/registry.h"
#include "bridge/gpuhost.h"
#include "bridge/gpupipeline.h"
#include "hle/threadname.h"

namespace vicious::hle {

// Set in a relaunched process to the process it waits for.
constexpr const wchar_t* kRelaunchedFrom = L"VICIOUS_RELAUNCHED_FROM";
namespace {

using Routine = void(WINAPI*)(uint8_t quiesced, void* context);

struct Registered {
    uintptr_t id;
    Routine routine;
    void* context;
};
std::mutex g_routines_lock;
std::vector<Registered>& routines() {
    static std::vector<Registered> r;
    return r;
}

// How long the console lets suspend routines run before it ends the title.
constexpr auto kSuspendDeadline = std::chrono::seconds(1);
constexpr DWORD kInvalidParameter = 87;

DWORD WINAPI register_app_state_change_notification(Routine routine, void* context, uintptr_t* registration) {
    if (!routine || !registration) return kInvalidParameter;
    static std::atomic<uintptr_t> next{1};
    const uintptr_t id = next.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard lock(g_routines_lock);
        routines().push_back({id, routine, context});
    }
    *registration = id;
    return 0;
}

void WINAPI unregister_app_state_change_notification(uintptr_t registration) {
    std::lock_guard lock(g_routines_lock);
    std::erase_if(routines(), [&](const Registered& r) { return r.id == registration; });
}

// The window procedure a title window had before ours.
constexpr const wchar_t* kTitleProc = L"vicious.wndproc";

// Kept here by window (VICIOUS_WNDPROC_PROPS=1: as a window property, as
// before): a property takes an atom of the session's global table, and with
// that table full SetPropW fails and the title's procedure is lost.
bool procs_as_props() {
    static const bool props = [] {
        char v[4] = {};
        return GetEnvironmentVariableA("VICIOUS_WNDPROC_PROPS", v, sizeof v) > 0 && v[0] == '1';
    }();
    return props;
}
std::shared_mutex g_procs_lock;
std::unordered_map<HWND, WNDPROC>& procs() {
    static auto* p = new std::unordered_map<HWND, WNDPROC>();
    return *p;
}

// `width` x `height` scaled down to fit `area`, unchanged when it fits (or
// is CW_USEDEFAULT).
std::pair<int, int> fit_into(const RECT& area, int width, int height) {
    const int aw = area.right - area.left, ah = area.bottom - area.top;
    if (width <= 0 || height <= 0 || aw <= 0 || ah <= 0 || (width <= aw && height <= ah)) return {width, height};
    const double sw = double(aw) / double(width), sh = double(ah) / double(height);
    const double scale = sw < sh ? sw : sh;
    return {int(double(width) * scale), int(double(height) * scale)};
}

// The file the monitor of the title's window is kept in (the launcher's
// launch\window.ini, VICIOUS_WINDOW_FILE); none without one, or with
// VICIOUS_SAME_MONITOR=0.
std::optional<std::wstring> window_file() {
    if (const auto off = env_trimmed("VICIOUS_SAME_MONITOR"); off && *off == "0") return std::nullopt;
    const DWORD n = GetEnvironmentVariableW(L"VICIOUS_WINDOW_FILE", nullptr, 0);
    if (n <= 1) return std::nullopt;
    std::wstring path(n, L'\0');
    path.resize(GetEnvironmentVariableW(L"VICIOUS_WINDOW_FILE", path.data(), n));
    if (path.empty()) return std::nullopt;
    return path;
}

// The work area of the monitor the title's window was on when the game last
// closed; none when none is kept or that monitor is gone.
std::optional<RECT> kept_work_area() {
    const auto file = window_file();
    if (!file) return std::nullopt;
    std::ifstream in(file->c_str());
    std::wstring name;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string key = "monitor = ";
        if (line.rfind(key, 0) == 0) name.assign(line.begin() + key.size(), line.end());
    }
    if (name.empty()) return std::nullopt;
    struct Look {
        const std::wstring* name;
        std::optional<RECT> work;
    } look{&name, std::nullopt};
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
            auto* l = reinterpret_cast<Look*>(p);
            MONITORINFOEXW info{};
            info.cbSize = sizeof info;
            if (!GetMonitorInfoW(m, &info) || std::wcscmp(info.szDevice, l->name->c_str()) != 0) return TRUE;
            l->work = info.rcWork;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&look));
    if (!look.work)
        log(Level::Info, "lifecycle", "title window: the monitor it closed on is gone; the main one");
    return look.work;
}

// The title's first top-level window: the one whose monitor is kept.
std::atomic<HWND> g_title_window{nullptr};

// Keeps the monitor `hwnd` is on (its place before a minimize when it is
// minimized) for the next run.
void keep_monitor(HWND hwnd) {
    const auto file = window_file();
    if (!file || !hwnd) return;
    HMONITOR m = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL);
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    if (!m || !GetMonitorInfoW(m, &info)) return;
    const std::string name = utf8(info.szDevice);
    std::ofstream out(file->c_str(), std::ios::binary | std::ios::trunc);
    out << "# The monitor the game's window was on when it last closed; the next run opens there.\r\n"
        << "monitor = " << name << "\r\n";
    log(Level::Debug, "lifecycle", "title window: its monitor kept for the next run monitor=" + name);
}

// A console title sizes its window to its render target (3840x2160 on a
// Series X), which can exceed the host's screen. A top-level window larger
// than the work area is shrunk to fit, keeping its proportions, and
// centred; what it shows is scaled to it (the swap chain stretches). The
// work area is that of the monitor the game last closed on (kept_work_area),
// where the window is always centred, else the main monitor's.
void fit(HWND parent, int& x, int& y, int& width, int& height) {
    RECT area{};
    const std::optional<RECT> kept = parent ? std::nullopt : kept_work_area();
    if (kept) {
        area = *kept;
        const auto [w, h] = fit_into(area, width, height);
        if (w > 0 && h > 0) {
            x = area.left + (area.right - area.left - w) / 2;
            y = area.top + (area.bottom - area.top - h) / 2;
            width = w;
            height = h;
        } else {
            // A size Windows picks: only the place is ours.
            x = area.left + 32;
            y = area.top + 32;
        }
        log(Level::Info, "lifecycle",
            "title window: on the monitor the game last closed on x=" + std::to_string(x) + " y=" + std::to_string(y));
        return;
    }
    const BOOL known = SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    const auto fitted = fit_into(area, width, height);
    if (parent || !known || (fitted.first == width && fitted.second == height)) return;
    log(Level::Debug, "lifecycle",
        "title window: fitted to the screen width=" + std::to_string(width) + " height=" + std::to_string(height) +
            " to=(" + std::to_string(fitted.first) + ", " + std::to_string(fitted.second) + ")");
    const auto [w, h] = fitted;
    x = area.left + (area.right - area.left - w) / 2;
    y = area.top + (area.bottom - area.top - h) / 2;
    width = w;
    height = h;
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    // A user close (close button, Alt+F4, window or taskbar menu); a console
    // title never sees one, nor a WM_CLOSE from it.
    if (message == WM_SYSCOMMAND && (wparam & 0xFFF0) == SC_CLOSE) {
        keep_monitor(hwnd);
        end_title("window closed", [] {});
        return 0;
    }
    // Dragged (or sized) somewhere: its monitor kept at once.
    if (message == WM_EXITSIZEMOVE && hwnd == g_title_window.load()) keep_monitor(hwnd);
    // Alt or F10 puts a window into menu mode: the system runs a modal menu
    // loop on the thread that owns the window, the title's. The title then
    // stops (no frames, no input) until a key ends the loop, with nothing to
    // show it (the window has no menu bar), and aborts itself about half a
    // minute later. A console has no window menu; the mouse still opens it
    // from the title bar.
    if (message == WM_SYSCOMMAND && (wparam & 0xFFF0) == SC_KEYMENU) return 0;
    // Alt+Enter is the layer's (a console title has no such key): the
    // window the picture is shown in becomes a borderless one over its
    // monitor, or goes back.
    if (vicious_gpu_hostdev_alt_enter(hwnd, message, wparam, lparam) != 0) return 0;
    // Mouse and keyboard: buttons, the wheel, the cursor.
    intptr_t handled = 0;
    if (vicious_gpu_hostdev_window_input(hwnd, message, wparam, lparam, &handled) != 0) return handled;
    WNDPROC title = nullptr;
    if (procs_as_props()) {
        title = reinterpret_cast<WNDPROC>(GetPropW(hwnd, kTitleProc));
        if (message == WM_NCDESTROY) RemovePropW(hwnd, kTitleProc);
    } else if (message == WM_NCDESTROY) {
        std::unique_lock lock(g_procs_lock);
        if (const auto it = procs().find(hwnd); it != procs().end()) {
            title = it->second;
            procs().erase(it);
        }
    } else {
        std::shared_lock lock(g_procs_lock);
        if (const auto it = procs().find(hwnd); it != procs().end()) title = it->second;
    }
    // No procedure of the title's known: Windows' own, never a call through null.
    if (!title) return DefWindowProcW(hwnd, message, wparam, lparam);
    return CallWindowProcW(title, hwnd, message, wparam, lparam);
}

// The program's icon (resource 1 of vicious.exe) on a title window, large
// and small; a window keeps its own without it.
void our_icon(HWND hwnd) {
    HMODULE module = GetModuleHandleW(nullptr);
    const std::pair<WPARAM, int> sizes[] = {{ICON_BIG, SM_CXICON}, {ICON_SMALL, SM_CXSMICON}};
    for (const auto& [which, metric] : sizes) {
        const int size = GetSystemMetrics(metric);
        HANDLE icon = LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, LR_SHARED);
        if (icon) SendMessageW(hwnd, WM_SETICON, which, reinterpret_cast<LPARAM>(icon));
    }
}

// Our procedure in front of the title's, which is stored before ours can
// run.
void hook(HWND hwnd) {
    if (!hwnd) return;
    const LONG_PTR title = GetWindowLongPtrW(hwnd, GWLP_WNDPROC);
    // Hooked already: ours would be stored as the title's and call itself.
    if (title == reinterpret_cast<LONG_PTR>(window_proc)) return;
    if (procs_as_props()) {
        SetPropW(hwnd, kTitleProc, reinterpret_cast<HANDLE>(title));
    } else {
        std::unique_lock lock(g_procs_lock);
        procs()[hwnd] = reinterpret_cast<WNDPROC>(title);
    }
    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(window_proc));
    our_icon(hwnd);
}

// The awareness the program set at its start (VICIOUS_DPI_AWARE,
// cpp/app/main.cpp), as the title's window has it: a window that is not
// per-monitor aware is stretched by Windows display scaling, a blurry picture.
void log_dpi(HWND hwnd) {
    const bool aware =
        GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(hwnd)) == DPI_AWARENESS_PER_MONITOR_AWARE;
    log(Level::Info, "lifecycle",
        std::string("window: per-monitor DPI aware=") + (aware ? "true" : "false") + " at " +
            std::to_string(GetDpiForWindow(hwnd)) + " dpi (VICIOUS_DPI_AWARE=0 leaves Windows' scaling)");
}

HWND WINAPI create_window_ex_w(DWORD ex_style, const wchar_t* cls, const wchar_t* name, DWORD style, int x, int y,
                               int width, int height, HWND parent, HMENU menu, HINSTANCE instance, void* param) {
    fit(parent, x, y, width, height);
    HWND hwnd = CreateWindowExW(ex_style, cls, name, style, x, y, width, height, parent, menu, instance, param);
    hook(hwnd);
    if (hwnd && !parent) {
        HWND none = nullptr;
        if (g_title_window.compare_exchange_strong(none, hwnd)) log_dpi(hwnd);
    }
    return hwnd;
}

HWND WINAPI create_window_ex_a(DWORD ex_style, const char* cls, const char* name, DWORD style, int x, int y,
                               int width, int height, HWND parent, HMENU menu, HINSTANCE instance, void* param) {
    fit(parent, x, y, width, height);
    HWND hwnd = CreateWindowExA(ex_style, cls, name, style, x, y, width, height, parent, menu, instance, param);
    hook(hwnd);
    if (hwnd && !parent) {
        HWND none = nullptr;
        if (g_title_window.compare_exchange_strong(none, hwnd)) log_dpi(hwnd);
    }
    return hwnd;
}

// The exit code the process ends with (a restart's, else 0).
std::atomic<uint32_t> g_exit_code{0};

// VICIOUS_RESTART_CODE as a whole number from 1 to 255, none when unset or
// anything else.
std::optional<uint32_t> restart_code() {
    const std::optional<std::string> v = env_trimmed("VICIOUS_RESTART_CODE");
    if (!v || v->empty() || v->size() > 3 || !std::all_of(v->begin(), v->end(), [](char c) { return c >= '0' && c <= '9'; }))
        return std::nullopt;
    const uint32_t n = uint32_t(std::stoul(*v));
    if (n == 0 || n > 255) return std::nullopt;
    return n;
}

void end() {
    // The window's monitor, for the next run (fix-17).
    keep_monitor(g_title_window.load());
    // The end-of-run summary lines (TerminateProcess runs no exit functions).
    vicious_hle_exit_summary();
    // Compiled host pipelines kept for the next run.
    vicious_gpu_pipeline_save_pipeline_cache();
    // Ends this process, as the console ends a suspended title.
    TerminateProcess(GetCurrentProcess(), g_exit_code.load(std::memory_order_relaxed));
}

// Set in the environment of a relaunched vicious: an inherited handle of
// the process it replaces.


// One argument as the Windows C runtime reads it back: quoted when it has
// a space or a tab or is empty, backslashes before a quote doubled.
void append_arg(std::wstring& line, const std::wstring& arg) {
    const bool quote = arg.empty() || arg.find_first_of(L" \t") != std::wstring::npos;
    if (quote) line += L'"';
    size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
        } else {
            if (c == L'"') line.append(backslashes + 1, L'\\');
            backslashes = 0;
        }
        line += c;
    }
    if (quote) {
        line.append(backslashes, L'\\');
        line += L'"';
    }
}

std::string debug_list(const std::vector<std::wstring>& args) {
    std::string out = "[";
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) out += ", ";
        out += as_quoted(utf8(args[i]));
    }
    return out + "]";
}

std::string os_error(DWORD code) {
    wchar_t* text = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                       FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::wstring message = n && text ? std::wstring(text, n) : L"";
    if (text) LocalFree(text);
    while (!message.empty() && (message.back() == L'\n' || message.back() == L'\r' || message.back() == L' '))
        message.pop_back();
    return utf8(message) + " (os error " + std::to_string(code) + ")";
}

}  // namespace

// Suspends the title as the console does when it ends it, runs `then`
// (once), then ends the process. Returns at once; later calls do nothing.
void end_title(const char* why, std::function<void()> then) {
    static std::atomic<bool> ending{false};
    if (ending.exchange(true)) return;
    std::vector<Registered> suspend;
    {
        std::lock_guard lock(g_routines_lock);
        suspend = routines();
    }
    log(Level::Info, "lifecycle",
        std::string("title: suspending (") + why + ") routines=" + std::to_string(suspend.size()));
    // Whoever comes first (the routines or the deadline) runs `then`; the
    // other waits for it, so the process never ends halfway through.
    struct Shared {
        std::mutex lock;
        std::function<void()> then;
    };
    auto shared = std::make_shared<Shared>();
    shared->then = std::move(then);
    auto finish = [shared](const char* how) {
        std::lock_guard lock(shared->lock);
        log(Level::Info, "lifecycle", std::string("title: ending (") + how + ")");
        if (shared->then) {
            auto run = std::move(shared->then);
            shared->then = nullptr;
            run();
        }
        end();
    };
    // Not on the calling thread: titles hand the suspend to their window
    // thread and wait for it inside the routine.
    std::thread([finish, suspend] {
        constexpr std::string_view name = "vicious: title suspend routines";
        vicious::hle::thread_name(name.data(), name.size());
        placement::title_thread();
        for (const auto& r : suspend) r.routine(1, r.context);
        finish("suspended");
    }).detach();
    std::thread([finish] {
        std::this_thread::sleep_for(kSuspendDeadline);
        finish("did not finish suspending in time");
    }).detach();
}

bool restart_offered() { return restart_code().has_value(); }

void restart_game() {
    const std::optional<uint32_t> code = restart_code();
    if (!code) return;
    log(Level::Info, "lifecycle", "restart: asked in the menu; the launch script starts the game again (exit code " +
                                      std::to_string(*code) + ")");
    end_title("a restart asked in the menu", [c = *code] { g_exit_code.store(c, std::memory_order_relaxed); });
}

// Starts vicious again with `args` (after the title has suspended); the new
// process waits until this one has ended.
void relaunch(const std::vector<std::wstring>& args) {
    HANDLE me = nullptr;
    const bool duplicated =
        DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &me, 0, TRUE,
                        DUPLICATE_SAME_ACCESS) != 0;
    std::wstring exe(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size()));
        if (n == 0) {
            exe.clear();
            break;
        }
        if (n < exe.size()) {
            exe.resize(n);
            break;
        }
        exe.resize(exe.size() * 2);
    }
    DWORD failure = 0;
    PROCESS_INFORMATION process{};
    if (exe.empty()) {
        failure = GetLastError();
    } else {
        std::wstring line = L"\"" + exe + L"\"";
        for (const auto& a : args) {
            line += L' ';
            append_arg(line, a);
        }
        if (duplicated) SetEnvironmentVariableW(kRelaunchedFrom, std::to_wstring(reinterpret_cast<uintptr_t>(me)).c_str());
        STARTUPINFOW startup{};
        startup.cb = sizeof startup;
        if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_UNICODE_ENVIRONMENT, nullptr,
                            nullptr, &startup, &process))
            failure = GetLastError();
    }
    if (failure == 0) {
        log(Level::Info, "lifecycle",
            "relaunch: started pid=" + std::to_string(process.dwProcessId) + " args=" + debug_list(args));
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    } else {
        log(Level::Warn, "lifecycle", "relaunch: failed, the title just ends e=" + os_error(failure));
    }
}

const Module& lifecycle_module() {
    static const Module m{
        "lifecycle",
        {"api-ms-win-core-psm-appnotify-*", "ext-ms-win-rtcore-ntuser-window-*"},
        {
            exported("RegisterAppStateChangeNotification", register_app_state_change_notification),
            exported("UnregisterAppStateChangeNotification", unregister_app_state_change_notification),
            exported("CreateWindowExW", create_window_ex_w),
            exported("CreateWindowExA", create_window_ex_a),
        },
    };
    return m;
}

}  // namespace vicious::hle

extern "C" {

// In a relaunched vicious: waits (30 s at most) for the process it replaces
// to be gone, so the two never share the title's files.
void vicious_hle_wait_for_previous(void) {
    wchar_t text[32];
    const DWORD n = GetEnvironmentVariableW(vicious::hle::kRelaunchedFrom, text, 32);
    if (n == 0 || n >= 32) return;
    // A decimal number, an optional '+' first.
    const wchar_t* p = text;
    if (*p == L'+') ++p;
    if (!*p) return;
    uint64_t value = 0;
    for (; *p; ++p) {
        if (*p < L'0' || *p > L'9' || value > (UINT64_MAX - uint64_t(*p - L'0')) / 10) return;
        value = value * 10 + uint64_t(*p - L'0');
    }
    SetEnvironmentVariableW(vicious::hle::kRelaunchedFrom, nullptr);
    HANDLE handle = reinterpret_cast<HANDLE>(uintptr_t(value));
    WaitForSingleObject(handle, 30000);
    CloseHandle(handle);
}

}  // extern "C"
