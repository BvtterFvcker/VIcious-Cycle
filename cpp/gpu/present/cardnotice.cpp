// Smoke sign that shape stones cross river (heaps.cpp, far_geometry): fire spirit is full and city's stones sleep in
// Camp's cave. Pup strip of own at top of man's first big wall, thin as smoke: no paw catches on it, and big beast stays
// one with bone board. It stands while one stone is over river, tells how fast big beast trots now and before that, and
// one more sun when all are home. Only in cave of him who tends fire (devkit.txt beside launcher).
#include "gpu/present/overlay.h"

#include <windows.h>

#include <algorithm>
#include <deque>
#include <filesystem>
#include <format>
#include <mutex>
#include <string>
#include <thread>

#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "core/steps.h"
#include "gpu/common.h"

namespace vicious::gpu::present {
namespace {

constexpr const char* TARGET = "vicious_gpu::cardroom";
constexpr const wchar_t* CLASS = L"vicious card notice";
constexpr UINT_PTR LOOK = 1;
constexpr uint64_t LOOK_MS = 500, BEFORE_MS = 10'000, NOW_MS = 2'000, HOME_MS = 2'000, OVER_MS = 8'000;
constexpr COLORREF NIGHT = RGB(11, 6, 24), PINK = RGB(255, 61, 165), CYAN = RGB(92, 240, 255), PALE = RGB(232, 230, 244);

struct Sample {
    uint64_t ms, frames;
};
// Watcher's own, touched by it lone.
std::deque<Sample> SAMPLES;
struct Crossing {
    bool on = false;
    uint64_t since = 0, frames = 0, last = 0;
    double before = 0, lowest = 0;
    uint64_t most = 0;
};
Crossing NOW;
uint64_t OVER_UNTIL = 0;
std::wstring HEAD, REST;
COLORREF TINT = PINK;

double rate_since(uint64_t from) {
    const auto first = std::find_if(SAMPLES.begin(), SAMPLES.end(), [&](const Sample& s) { return s.ms >= from; });
    if (first == SAMPLES.end() || SAMPLES.back().ms <= first->ms) return 0;
    return double(SAMPLES.back().frames - first->frames) * 1000.0 / double(SAMPLES.back().ms - first->ms);
}

HFONT font_of(int size, UINT dpi, int weight) {
    return CreateFontW(-MulDiv(size, int(dpi), 72), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

// Strip's bigness for its two rows of scratches.
SIZE strip(HDC dc, UINT dpi, bool paint, const RECT& at) {
    const int edge = MulDiv(12, int(dpi), 96), bar = MulDiv(4, int(dpi), 96);
    const HFONT big = font_of(12, dpi, FW_BOLD), small_one = font_of(10, dpi, FW_NORMAL);
    const HGDIOBJ old = SelectObject(dc, big);
    SIZE head{}, rest{};
    GetTextExtentPoint32W(dc, HEAD.c_str(), int(HEAD.size()), &head);
    SelectObject(dc, small_one);
    GetTextExtentPoint32W(dc, REST.c_str(), int(REST.size()), &rest);
    if (paint) {
        const HBRUSH night = CreateSolidBrush(NIGHT), tint = CreateSolidBrush(TINT);
        FillRect(dc, &at, night);
        const RECT side{at.left, at.top, at.left + bar, at.bottom};
        FillRect(dc, &side, tint);
        DeleteObject(night);
        DeleteObject(tint);
        SetBkMode(dc, TRANSPARENT);
        SelectObject(dc, big);
        SetTextColor(dc, TINT);
        TextOutW(dc, at.left + bar + edge, at.top + edge / 2, HEAD.c_str(), int(HEAD.size()));
        SelectObject(dc, small_one);
        SetTextColor(dc, PALE);
        TextOutW(dc, at.left + bar + edge, at.top + edge / 2 + head.cy, REST.c_str(), int(REST.size()));
    }
    SelectObject(dc, old);
    DeleteObject(big);
    DeleteObject(small_one);
    return {bar + 2 * edge + std::max(head.cx, rest.cx), edge + head.cy + rest.cy};
}

void lay(HWND hwnd) {
    const HDC dc = GetDC(hwnd);
    const SIZE size = strip(dc, GetDpiForWindow(hwnd), false, {});
    ReleaseDC(hwnd, dc);
    MONITORINFO wall{.cbSize = sizeof wall};
    GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &wall);
    const RECT& r = wall.rcMonitor;
    SetWindowPos(hwnd, HWND_TOPMOST, r.left + (r.right - r.left - size.cx) / 2, r.top, size.cx, size.cy,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void look(HWND hwnd) {
    const uint64_t now = GetTickCount64(), over = vicious_gpu_heaps_far_waiting();
    SAMPLES.push_back({now, vicious_gpu_perf_frames()});
    while (SAMPLES.size() > 2 && SAMPLES.front().ms + BEFORE_MS < now) SAMPLES.pop_front();
    const double rate = rate_since(now - NOW_MS);
    vicious_gpu_figures card{};
    vicious_gpu_cardmem_figures(&card);
    const double used = double(card.used) / double(1ull << 30), room = double(card.system) / double(1ull << 30);
    if (over != 0) {
        NOW.last = now;
        if (!NOW.on) {
            NOW = {true, now, SAMPLES.back().frames, now, rate_since(0), rate, over};
            logf(Level::Info, TARGET,
                 "step 8 on: the card is full, the city's shapes go to the PC's memory; {:.1f} fps in the 10 s before; the "
                 "card's memory {:.2f} of {:.2f} GB",
                 NOW.before, used, room);
        }
        // (First breaths behind crossing still hold trot from before it.)
        if (now - NOW.since >= NOW_MS) NOW.lowest = std::min(NOW.lowest, rate);
        NOW.most = std::max(NOW.most, over);
        TINT = PINK;
        HEAD = L"STEP 8 IS ON: THE CARD IS FULL";
        REST = std::format(L"{:.0f} fps now, {:.0f} before   |   card {:.1f} of {:.1f} GB   |   {} MB of the city in the PC's memory",
                           rate, NOW.before, used, room, std::max<uint64_t>(over >> 20, 1));
        lay(hwnd);
        return;
    }
    // (All home, yet next stone may cross at once: strip waits so it no flickers.)
    if (NOW.on && now - NOW.last >= HOME_MS) {
        NOW.on = false;
        const double secs = double(now - NOW.since) / 1000.0, mean = double(SAMPLES.back().frames - NOW.frames) / secs;
        logf(Level::Info, TARGET,
             "step 8 off again after {:.0f} s: {:.1f} fps on average, {:.1f} at the lowest, {:.1f} before; at most {} MB in the "
             "PC's memory; the card's memory {:.2f} of {:.2f} GB",
             secs, mean, NOW.lowest, NOW.before, NOW.most >> 20, used, room);
        TINT = CYAN;
        HEAD = L"STEP 8 IS OFF AGAIN";
        REST = std::format(L"it ran {:.0f} s: {:.0f} fps on average, {:.0f} at the lowest, {:.0f} before", secs, mean, NOW.lowest, NOW.before);
        OVER_UNTIL = now + OVER_MS;
        lay(hwnd);
    } else if (!NOW.on && OVER_UNTIL != 0 && now >= OVER_UNTIL) {
        OVER_UNTIL = 0;
        ShowWindow(hwnd, SW_HIDE);
    }
}

LRESULT CALLBACK notice_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
        case WM_TIMER: look(hwnd); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_NCHITTEST: return HTTRANSPARENT;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            const HDC dc = BeginPaint(hwnd, &ps);
            RECT r{};
            GetClientRect(hwnd, &r);
            if (dc) strip(dc, GetDpiForWindow(hwnd), true, r);
            EndPaint(hwnd, &ps);
            return 0;
        }
        default: return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

void watch() {
    SetThreadDescription(GetCurrentThread(), L"vicious card notice");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSEXW cls{.cbSize = sizeof cls};
    cls.lpfnWndProc = notice_proc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = CLASS;
    RegisterClassExW(&cls);
    const HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT, CLASS,
                                      L"VIcious Cycle: step 8", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, cls.hInstance, nullptr);
    if (!hwnd) {
        logf(Level::Warn, TARGET, "the notice of step 8 has no window (error {})", GetLastError());
        return;
    }
    SetLayeredWindowAttributes(hwnd, 0, 225, LWA_ALPHA);
    SetTimer(hwnd, LOOK, UINT(LOOK_MS), nullptr);
    logf(Level::Info, TARGET, "step 8 has a notice: a strip at the top of the main monitor while the card is full");
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0)) DispatchMessageW(&message);
}

bool tends_fire() {
    wchar_t dir[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"VICIOUS_LAUNCH_DIR", dir, MAX_PATH);
    std::error_code none;
    return n != 0 && n < MAX_PATH && std::filesystem::exists(std::filesystem::path(dir) / L"devkit.txt", none);
}

}  // Namespace

void card_notice() {
    static std::once_flag once;
    std::call_once(once, [] {
        if (tends_fire() && core::step_on("F8")) std::thread(watch).detach();
    });
}

}  // Namespace vicious::gpu::present
