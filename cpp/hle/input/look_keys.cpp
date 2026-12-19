// Mouse and keyboard play (VICIOUS_KEYBOARD=1): 1:1 mouse camera aiming and
// mouse buttons on top of the keyboard's stand-in gamepad.
//
// The camera part is a native mouse hook, reduced to the look hook: on
// return from the title's look input function the mouse's movement is added
// to the camera's heading and pitch. Movement comes from raw input on a
// thread of ours. While captured the pointer is held in the middle of the
// title's window. F2 (the freed pointer), the F3 menu and losing focus
// release it.
//
// While the weapon wheel is held (Q, left shoulder) the mouse points the
// right stick instead of turning the camera.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include "bridge/gpuhost.h"
#include "bridge/hle.h"
#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::hle::input {
namespace {

constexpr std::string_view kTarget = "keyboard_look";

using Regs = vicious_loader_regs_t;

// The title's look input function and its first bytes (build 1.0.2.1, the
// same executable hash as the hooks').
constexpr uintptr_t LOOK_PULL = 0x00e4e3d0;
constexpr uint8_t LOOK_PULL_PROLOGUE[8] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53};
// The engine's millisecond clock.
constexpr uintptr_t ENGINE_TIME_MS = 0x0abbef40;
constexpr float kDefaultSens = 0.0015f;

std::atomic<uintptr_t> base_at{0};
std::atomic<uintptr_t> after_at{0};
std::atomic<int32_t> dx_total{0};
std::atomic<int32_t> dy_total{0};
std::atomic<bool> captured_now{false};
std::atomic<bool> menu_is_open{false};
std::atomic<bool> wheel_held_now{false};
std::mutex wheel_lock;
std::pair<float, float> wheel_at{0.0f, 0.0f};

bool enabled() {
    static const bool on = env_wide(L"VICIOUS_KEYBOARD") == L"1";
    return on;
}

float sens() {
    static const float s = [] {
        const std::string v = utf8(env_wide(L"VICIOUS_MOUSE_SENS"));
        const auto parsed = v.empty() ? std::nullopt : parse_f32(trimmed(v));
        const float x = parsed && std::isfinite(*parsed) ? *parsed : kDefaultSens;
        return std::clamp(x, 0.00005f, 0.05f);
    }();
    return s;
}

bool invert_y() {
    static const bool on = env_wide(L"VICIOUS_MOUSE_INVERT_Y") == L"1";
    return on;
}

bool down(int vk) { return GetAsyncKeyState(vk) < 0; }

// What the mouse adds to the keyboard's stand-in gamepad.
struct Mouse {
    bool left_trigger = false, right_trigger = false, right_stick_click = false;
    // The right stick while the weapon wheel is held.
    std::optional<std::pair<float, float>> wheel;
};

Mouse sample(bool wheel_held) {
    if (!captured_now.load(std::memory_order_relaxed)) {
        wheel_held_now.store(false, std::memory_order_relaxed);
        return Mouse{};
    }
    const bool was = wheel_held_now.exchange(wheel_held, std::memory_order_relaxed);
    Mouse m;
    if (wheel_held) {
        std::lock_guard g(wheel_lock);
        if (!was) {
            wheel_at = {0.0f, 0.0f};
            dx_total.store(0, std::memory_order_relaxed);
            dy_total.store(0, std::memory_order_relaxed);
        }
        const float x = wheel_at.first + float(dx_total.exchange(0, std::memory_order_relaxed)) / 120.0f;
        const float y = wheel_at.second - float(dy_total.exchange(0, std::memory_order_relaxed)) / 120.0f;
        const float length = std::max(std::hypot(x, y), 1.0f);
        wheel_at = {x / length, y / length};
        m.wheel = wheel_at;
    }
    // Windows reports the buttons by place on the desktop: swapped buttons
    // swap here too.
    m.left_trigger = down(2);
    m.right_trigger = down(1);
    m.right_stick_click = down(4);
    return m;
}

// Look calls running on this thread: the real return address and the block.
thread_local std::vector<std::pair<uint64_t, uint64_t>> calls;

void look_entered(Regs* regs) {
    const uint64_t block = regs->rcx;
    if (block < 0x10000 || (block >> 47) != 0 || (block & 3) != 0) return;
    calls.emplace_back(regs->ret, block);
    regs->ret = after_at.load(std::memory_order_relaxed);
}

void look_returned(uint64_t, uint64_t* slot) {
    if (calls.empty()) std::abort();
    const auto [ret, block] = calls.back();
    calls.pop_back();
    *slot = ret;
    if (!captured_now.load(std::memory_order_relaxed) || wheel_held_now.load(std::memory_order_relaxed)) return;
    const int32_t dx = dx_total.exchange(0, std::memory_order_relaxed);
    const int32_t dy = dy_total.exchange(0, std::memory_order_relaxed);
    if (dx == 0 && dy == 0) return;
    const uintptr_t base = base_at.load(std::memory_order_relaxed);
    // `block` is the look block the function just filled; the offsets are
    // the ones the look hook writes on this build, and the clock lies in the
    // image's data.
    auto* at = reinterpret_cast<uint8_t*>(block);
    const auto read = [&](size_t off) {
        float v;
        std::memcpy(&v, at + off, 4);
        return v;
    };
    const auto scale = [&](size_t off) {
        const float zoom = read(off);
        return std::isfinite(zoom) && zoom >= 0.02f && zoom <= 2.0f ? zoom : 1.0f;
    };
    const float heading = -float(dx) * sens() * scale(0x30);
    const float up = invert_y() ? float(dy) : -float(dy);
    const float pitch = up * sens() * scale(0x34);
    for (const auto [off, add] : {std::pair<size_t, float>(0, heading), std::pair<size_t, float>(4, pitch)}) {
        const float now = read(off);
        const float v = std::isfinite(now) ? now + add : add;
        std::memcpy(at + off, &v, 4);
    }
    uint32_t now_ms;
    std::memcpy(&now_ms, reinterpret_cast<const void*>(base + ENGINE_TIME_MS), 4);
    const float one = 1.0f;
    std::memcpy(at + 0x8c, &one, 4);
    std::memcpy(at + 0x90, &now_ms, 4);
    at[0x94] = 1;
}

LRESULT CALLBACK raw_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_INPUT && captured_now.load(std::memory_order_relaxed)) {
        RAWINPUT raw{};
        UINT size = sizeof raw;
        const UINT read =
            GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER));
        if (read != UINT(-1) && raw.header.dwType == RIM_TYPEMOUSE) {
            // Relative movement only.
            if ((raw.data.mouse.usFlags & 1) == 0) {
                dx_total.fetch_add(raw.data.mouse.lLastX, std::memory_order_relaxed);
                dy_total.fetch_add(raw.data.mouse.lLastY, std::memory_order_relaxed);
            }
        }
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

// Our foreground window, if the one in front is ours.
HWND our_window() {
    DWORD process = 0;
    const HWND window = GetForegroundWindow();
    GetWindowThreadProcessId(window, &process);
    return process == GetCurrentProcessId() ? window : nullptr;
}

void hold_pointer(HWND window) {
    RECT area{};
    POINT corner{};
    if (GetClientRect(window, &area) == 0 || ClientToScreen(window, &corner) == 0) return;
    const LONG x = corner.x + area.right / 2, y = corner.y + area.bottom / 2;
    const RECT middle{x, y, x + 1, y + 1};
    ClipCursor(&middle);
}

void mouse_thread() {
    // A message-only window of our own class, then raw mouse input to it.
    static constexpr wchar_t kClass[] = L"vicious mouse";
    WNDCLASSW description{};
    description.lpfnWndProc = &raw_proc;
    description.lpszClassName = kClass;
    RegisterClassW(&description);
    const HWND window = CreateWindowExW(0, kClass, kClass, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    const RAWINPUTDEVICE device{1, 2, RIDEV_INPUTSINK, window};
    if (!window || RegisterRawInputDevices(&device, 1, sizeof device) == 0) {
        log(Level::Warn, kTarget, "mouse: no raw input; the pointer is left alone");
        return;
    }
    while (true) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 8, QS_ALLINPUT);
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0) DispatchMessageW(&message);
        const bool released = vicious_gpu_hostdev_cursor_free() != 0;
        const HWND ours = !released && !menu_is_open.load(std::memory_order_relaxed) ? our_window() : nullptr;
        if (ours) {
            captured_now.store(true, std::memory_order_relaxed);
            hold_pointer(ours);
        } else if (captured_now.exchange(false, std::memory_order_relaxed)) {
            dx_total.store(0, std::memory_order_relaxed);
            dy_total.store(0, std::memory_order_relaxed);
            // Gives the pointer back.
            ClipCursor(nullptr);
        }
    }
}

}  // namespace

void keyboard_look_menu_open(bool open) { menu_is_open.store(open, std::memory_order_relaxed); }

PadState keyboard_look_pad(PadState pad) {
    if (!enabled()) return pad;
    // The weapon wheel is the left shoulder (Q).
    const Mouse m = sample((pad.buttons & LEFT_SHOULDER) != 0);
    if (m.left_trigger) pad.left_trigger = 1.0f;
    if (m.right_trigger) pad.right_trigger = 1.0f;
    if (m.right_stick_click) pad.buttons |= RIGHT_STICK;
    if (m.wheel) {
        pad.right_x = m.wheel->first;
        pad.right_y = m.wheel->second;
    }
    return pad;
}

}  // namespace vicious::hle::input

// Whether mouse and keyboard play was asked for.
extern "C" int32_t vicious_hle_keyboard_look_enabled(void) { return vicious::hle::input::enabled() ? 1 : 0; }

// Places the look hook and starts the mouse thread, if asked for: `base`
// the mapped image of the supported build, no title thread running yet.
extern "C" void vicious_hle_keyboard_look_install(uintptr_t base) {
    using namespace vicious::hle;
    using namespace vicious::hle::input;
    if (!enabled()) return;
    vicious_loader_error_t e{};
    uintptr_t stub = 0;
    if (vicious_loader_hook_after_stub(uintptr_t(&look_returned), &stub, &e) != 0) {
        log(Level::Warn, kTarget, "mouse look not installed error=" + loader_error_text(e.text, e.len, e.os_error));
        return;
    }
    after_at.store(stub, std::memory_order_relaxed);
    base_at.store(base, std::memory_order_relaxed);
    e = {};
    if (vicious_loader_hook_entry(base + LOOK_PULL, LOOK_PULL_PROLOGUE, sizeof LOOK_PULL_PROLOGUE,
                                  uintptr_t(&look_entered), &e) != 0) {
        log(Level::Warn, kTarget,
            "mouse look not installed: the title's code differs error=" + loader_error_text(e.text, e.len, e.os_error));
        return;
    }
    std::fputs("mouse          look hook placed (F2 frees the pointer)\n", stdout);
    std::fflush(stdout);
    std::thread(mouse_thread).detach();
}
