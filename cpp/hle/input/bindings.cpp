// Mouse and keyboard as a pad, from bindings.ini (VICIOUS_MNK_BINDINGS, the
// file's path; unset or a file that does not read: off). Keys and mouse
// buttons press the pad's buttons, triggers and left stick as the file
// binds them; the mouse's motion is the right stick (the cursor kept at the
// window's centre and hidden while the game window has the focus); each
// wheel notch is a short press of WheelUp or WheelDown.
//
// Keys are read from the keyboard state the poll already has, so the F3
// menu, which takes the keys while open, takes these too; the mouse's look
// rests while it is open.
//
// Keyboard driving (KeyboardDriving in the file, on unless 0; the switch
// VICIOUS_KEYBOARD_DRIVING=0 turns it off): in the driver's seat of a car,
// boat or bike (look::seat) the move up and down keys are also the right
// and left triggers (gas and brake), the left stick only steers, and the
// Handbrake keys (Space unless the file names them) press A, the title's
// handbrake, in place of what they press on foot. The Horn keys (none unless
// the file names them) click the left stick there, the horn of the title's
// standard button layout.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <mutex>

#include "bridge/hle.h"
#include "hle/common.h"
#include "hle/input/input.h"
#include "bridge/gpuhost.h"

namespace vicious::hle::input::bindings {

std::atomic<bool> menu_open{false};

}  // namespace vicious::hle::input::bindings

namespace vicious::hle::input {

// White space off both ends (ASCII here).
std::string trimmed(std::string_view s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return std::string(s);
}

}  // namespace vicious::hle::input

namespace vicious::hle::input::bindings {

namespace {

constexpr std::string_view kTarget = "gameinput_mnk";

using Clock = std::chrono::steady_clock;
using menu_mouse::UiMode;

// Whether `vk` names a mouse button (Mouse1..Mouse5 are the virtual keys 1,
// 2, 4, 5 and 6).
bool is_mouse_button(uint8_t vk) { return vk >= 1 && vk <= 6; }

// The mouse buttons the window's message loop has seen down, a bit per
// virtual key: a press the 8 ms poll races with is still seen, and a
// release is the real button-up.
std::atomic<uint32_t> latched_buttons{0};

bool latched(uint8_t vk) { return (latched_buttons.load(std::memory_order_relaxed) & (1u << vk)) != 0; }

// Forgets every button: the focus is gone, so no button-up is coming.
void forget_buttons() { latched_buttons.store(0, std::memory_order_relaxed); }

// A mouse message from the window's loop. Returns whether it was a button's.
bool note_button(uint32_t message, uintptr_t wparam) {
    uint8_t vk;
    bool held;
    switch (message) {
        case WM_LBUTTONDOWN: vk = 1, held = true; break;
        case WM_LBUTTONUP: vk = 1, held = false; break;
        case WM_RBUTTONDOWN: vk = 2, held = true; break;
        case WM_RBUTTONUP: vk = 2, held = false; break;
        case WM_MBUTTONDOWN: vk = 4, held = true; break;
        case WM_MBUTTONUP: vk = 4, held = false; break;
        // The high word of `wparam`: XBUTTON1 is Mouse4, XBUTTON2 Mouse5.
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
            vk = ((wparam >> 16) & 0xffff) == 2 ? 6 : 5;
            held = message == WM_XBUTTONDOWN;
            break;
        default: return false;
    }
    if (held) latched_buttons.fetch_or(1u << vk, std::memory_order_relaxed);
    else latched_buttons.fetch_and(~(1u << vk), std::memory_order_relaxed);
    return true;
}

constexpr std::pair<const char*, uint32_t> kButtons[14] = {
    {"A", A},
    {"B", B},
    {"X", X},
    {"Y", Y},
    {"LB", LEFT_SHOULDER},
    {"RB", RIGHT_SHOULDER},
    {"LS", LEFT_STICK},
    {"RS", RIGHT_STICK},
    {"Menu", MENU},
    {"View", VIEW},
    {"DpadUp", UP},
    {"DpadDown", DOWN},
    {"DpadLeft", LEFT},
    {"DpadRight", RIGHT},
};
// The triggers, the left stick's four ways and the right stick's (look,
// beside the mouse).
constexpr const char* kAxes[10] = {"LT",       "RT",       "MoveLeft",  "MoveRight", "MoveDown",
                                   "MoveUp",   "LookLeft", "LookRight", "LookDown",  "LookUp"};

// The wheel as two pseudo virtual keys (0x0E and 0x0F are unassigned).
constexpr uint8_t WHEEL_UP = 0x0E;
constexpr uint8_t WHEEL_DOWN = 0x0F;
// One notch, as WM_MOUSEWHEEL counts.
constexpr int32_t kWheelDelta = 120;
// A notch presses its key this long, then lets go this long.
constexpr uint64_t kWheelPulseMs = 70;
constexpr uint64_t kWheelGapMs = 40;
// Notches waiting, at most.
constexpr size_t kWheelQueueMax = 16;

// Wheel deltas as presses: each whole notch one short press, one after
// another.
struct Wheel {
    // Delta short of a whole notch.
    int32_t rest = 0;
    std::deque<uint8_t> queue;
    // The key being pressed, and until when (ms).
    std::optional<std::pair<uint8_t, uint64_t>> now;
    // No new press before this (ms).
    uint64_t free_at = 0;

    // A delta (positive: up); a turn the other way drops what was left.
    void scroll(int32_t delta) {
        if (delta != 0 && rest != 0 && (delta < 0) != (rest < 0)) rest = 0;
        const int64_t sum = int64_t(rest) + delta;
        rest = int32_t(std::clamp<int64_t>(sum, INT32_MIN, INT32_MAX));
        const uint8_t key = rest > 0 ? WHEEL_UP : WHEEL_DOWN;
        const int32_t n = rest / kWheelDelta;
        rest %= kWheelDelta;
        for (uint32_t i = 0; i < uint32_t(n < 0 ? -int64_t(n) : n); ++i)
            if (queue.size() < kWheelQueueMax) queue.push_back(key);
    }

    // The pseudo key pressed at `ms`, if any.
    std::optional<uint8_t> poll(uint64_t ms) {
        if (now) {
            if (ms < now->second) return now->first;
            free_at = now->second + kWheelGapMs;
            now.reset();
        }
        if (ms >= free_at && !queue.empty()) {
            const uint8_t key = queue.front();
            queue.pop_front();
            now = std::pair(key, ms + kWheelPulseMs);
            return key;
        }
        return std::nullopt;
    }
};

std::mutex wheel_lock;
Wheel wheel_state;

std::optional<bool> flag(std::string_view input) {
    const std::string v = ascii_lower(trimmed(input));
    if (v == "1" || v == "on" || v == "true" || v == "yes") return true;
    if (v == "0" || v == "off" || v == "false" || v == "no") return false;
    return std::nullopt;
}

// How the pad sprints (SprintMode in bindings.ini).
enum class SprintMode {
    // The left stick clicked once as the player starts moving.
    Click,
    // The left stick held in while moving.
    HoldLs,
    // A tapped over and over while moving.
    TapA,
    // A held while moving.
    HoldA,
    // The left stick clicked over and over while moving.
    TapLs,
};

const char* debug_name(SprintMode m) {
    switch (m) {
        case SprintMode::Click: return "Click";
        case SprintMode::HoldLs: return "HoldLs";
        case SprintMode::TapA: return "TapA";
        case SprintMode::HoldA: return "HoldA";
        case SprintMode::TapLs: return "TapLs";
    }
    return "";
}

std::optional<SprintMode> sprint_mode(std::string_view s) {
    const std::string v = ascii_lower(trimmed(s));
    if (v == "click") return SprintMode::Click;
    if (v == "hold" || v == "holdls") return SprintMode::HoldLs;
    if (v == "tap" || v == "tapa") return SprintMode::TapA;
    if (v == "holda") return SprintMode::HoldA;
    if (v == "tapls") return SprintMode::TapLs;
    return std::nullopt;
}

struct Bindings {
    std::vector<std::pair<uint8_t, uint32_t>> buttons;
    std::vector<uint8_t> axes[10];
    float sensitivity = 0.045f;
    // Keys that sprint: the left stick clicked as the player starts moving
    // with one held.
    std::vector<uint8_t> sprint;
    SprintMode sprint_mode = SprintMode::Click;
    Aim aim;
    // KeyboardDriving: at the wheel the move up and down keys are gas and
    // brake.
    bool driving = true;
    // Handbrake: at the wheel these keys press A, not what they press on
    // foot; Space when the file names none.
    std::vector<uint8_t> handbrake;
    bool handbrake_named = false;
    // Horn: at the wheel these keys click the left stick, not what they
    // press on foot; none when the file names none.
    std::vector<uint8_t> horn;
};

std::optional<uint8_t> key(std::string_view text) {
    std::string name = trimmed(text);
    for (char& c : name)
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    if (name.size() == 1 && std::isalnum(uint8_t(name[0]))) return uint8_t(name[0]);
    if (name.rfind("0X", 0) == 0) {
        // u8::from_str_radix: an optional '+', hex digits, no overflow.
        std::string_view hex_digits = std::string_view(name).substr(2);
        if (!hex_digits.empty() && hex_digits[0] == '+') hex_digits.remove_prefix(1);
        if (hex_digits.empty()) return std::nullopt;
        uint32_t v = 0;
        for (const char c : hex_digits) {
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0 || (v = v * 16 + uint32_t(d)) > 0xFF) return std::nullopt;
        }
        if (v > 0 && v < 255) return uint8_t(v);
        return std::nullopt;
    }
    struct KeyName {
        const char* name;
        uint8_t key;
    };
    static constexpr KeyName kNames[19] = {
        {"MOUSE1", 1},   {"MOUSE2", 2},  {"MOUSE3", 4},     {"MOUSE4", 5},          {"MOUSE5", 6},
        {"WHEELUP", WHEEL_UP},           {"WHEELDOWN", WHEEL_DOWN},                 {"BACKSPACE", 8},
        {"TAB", 9},      {"ENTER", 13},  {"SHIFT", 16},     {"CTRL", 17},           {"ALT", 18},
        {"ESC", 27},     {"SPACE", 32},  {"LEFT", 37},      {"UP", 38},             {"RIGHT", 39},
        {"DOWN", 40},
    };
    for (const auto& [n, vk] : kNames)
        if (name == n) return vk;
    return std::nullopt;
}

// The bindings, or what is wrong.
bool parse(const std::string& file, Bindings& b, std::string& error) {
    size_t start = 0, number = 0;
    while (start < file.size()) {
        size_t end = file.find('\n', start);
        if (end == std::string::npos) end = file.size();
        std::string_view raw(file.data() + start, end - start);
        start = end + 1;
        ++number;
        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
        const std::string line = trimmed(raw.substr(0, raw.find('#')));
        if (line.empty()) continue;
        const auto err = [&] {
            error = "line " + std::to_string(number) + ": " + line;
            return false;
        };
        const size_t eq = line.find('=');
        if (eq == std::string::npos) return err();
        const std::string out = trimmed(std::string_view(line).substr(0, eq));
        const std::string_view input = std::string_view(line).substr(eq + 1);
        const auto is = [&](const char* name) { return equal_ignoring_ascii_case(out, name); };
        if (is("Sensitivity") || is("AimSensitivity")) {
            const auto v = parse_f32(trimmed(input));
            if (!v || !std::isfinite(*v) || !(*v > 0.0f)) return err();
            if (is("Sensitivity")) b.sensitivity = *v;
            else b.aim.sensitivity = *v;
            continue;
        }
        if (is("NativeAim") || is("MenuMouse") || is("InvertY")) {
            const auto v = flag(input);
            if (!v) return err();
            (is("NativeAim") ? b.aim.native : is("MenuMouse") ? b.aim.menus : b.aim.invert_y) = *v;
            continue;
        }
        if (is("SprintMode")) {
            const auto v = sprint_mode(input);
            if (!v) return err();
            b.sprint_mode = *v;
            continue;
        }
        // The title's button layout the file's keys are for: the launcher's
        // note, nothing here follows it.
        if (is("Layout")) {
            const std::string v = ascii_lower(trimmed(input));
            if (v != "standard" && v != "classic") return err();
            continue;
        }
        if (is("KeyboardDriving")) {
            const auto v = flag(input);
            if (!v) return err();
            b.driving = *v;
            continue;
        }
        std::vector<uint8_t> keys;
        size_t from = 0;
        while (true) {
            const size_t comma = input.find(',', from);
            const auto k = key(input.substr(from, comma == std::string_view::npos ? std::string_view::npos : comma - from));
            if (!k) return err();
            keys.push_back(*k);
            if (comma == std::string_view::npos) break;
            from = comma + 1;
        }
        if (is("Sprint")) {
            b.sprint.insert(b.sprint.end(), keys.begin(), keys.end());
            continue;
        }
        if (is("Handbrake")) {
            b.handbrake.insert(b.handbrake.end(), keys.begin(), keys.end());
            b.handbrake_named = true;
            continue;
        }
        if (is("Horn")) {
            b.horn.insert(b.horn.end(), keys.begin(), keys.end());
            continue;
        }
        bool done = false;
        for (const auto& [name, bit] : kButtons)
            if (is(name)) {
                for (const uint8_t k : keys) b.buttons.emplace_back(k, bit);
                done = true;
                break;
            }
        if (done) continue;
        for (size_t i = 0; i < 10; ++i)
            if (is(kAxes[i])) {
                b.axes[i].insert(b.axes[i].end(), keys.begin(), keys.end());
                done = true;
                break;
            }
        if (!done) return err();
    }
    if (!b.handbrake_named) b.handbrake.push_back(0x20);
    return true;
}

// A whole file as text, or the error as the log says it.
bool read_text(const std::wstring& path, std::string& text, std::string& error) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = os_error_text(GetLastError());
        return false;
    }
    char buf[65536];
    DWORD got = 0;
    bool ok = true;
    while (true) {
        if (!ReadFile(file, buf, sizeof buf, &got, nullptr)) {
            error = os_error_text(GetLastError());
            ok = false;
            break;
        }
        if (got == 0) break;
        text.append(buf, got);
    }
    CloseHandle(file);
    if (ok && !text.empty() &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), nullptr, 0) == 0) {
        error = "stream did not contain valid UTF-8";
        ok = false;
    }
    return ok;
}

// At the wheel: the move up and down keys over the triggers (gas and brake),
// the left stick steering only, the handbrake as A and the horn as the left
// stick's click.
PadState at_the_wheel(PadState pad, float gas, float brake, bool handbrake, bool horn) {
    pad.right_trigger = std::max(pad.right_trigger, gas);
    pad.left_trigger = std::max(pad.left_trigger, brake);
    pad.left_y = 0.0f;
    if (handbrake) pad.buttons |= A;
    if (horn) pad.buttons |= LEFT_STICK;
    return pad;
}

// Keyboard driving is on in the file and not switched off
// (VICIOUS_KEYBOARD_DRIVING=0). Said once.
bool driving_wanted(const Bindings& b) {
    static const bool off = [] {
        const auto v = env_trimmed("VICIOUS_KEYBOARD_DRIVING");
        const bool o = v && *v == "0";
        log(Level::Info, kTarget,
            std::string("mouse and keyboard: at the wheel the move up and down keys are gas and brake and the "
                        "handbrake keys press A (VICIOUS_KEYBOARD_DRIVING) on=") +
                (o ? "false" : "true"));
        return o;
    }();
    return b.driving && !off;
}

// The bindings, read once (VICIOUS_MNK_BINDINGS); none: off.
const Bindings* config() {
    static const Bindings* const bindings = []() -> const Bindings* {
        const std::wstring path = env_wide(L"VICIOUS_MNK_BINDINGS");
        if (path.empty()) return nullptr;
        std::string text, error;
        auto* b = new Bindings();
        if (!read_text(path, text, error) || !parse(text, *b, error)) {
            delete b;
            log(Level::Warn, kTarget, "mouse and keyboard: off, bindings.ini does not read: " + error);
            return nullptr;
        }
        log(Level::Info, kTarget,
            "mouse and keyboard: on, as bindings.ini binds them file=" + utf8(path) +
                " buttons=" + std::to_string(b->buttons.size()) + " sensitivity=" + debug_f64(b->sensitivity) +
                " sprint=" + debug_name(b->sprint_mode) + " driving=" + (b->driving ? "true" : "false"));
        return b;
    }();
    return bindings;
}

struct Mouse {
    uintptr_t window = 0;
    float velocity[2] = {0, 0};
    float stick[2] = {0, 0};
    std::optional<Clock::time_point> last, last_motion;
    bool centered = false;

    void update_look(const int32_t delta[2], Clock::time_point now, Clock::duration elapsed, float sensitivity) {
        if (delta[0] != 0 || delta[1] != 0) last_motion = now;
        if (!last_motion || now - *last_motion >= std::chrono::milliseconds(40)) {
            velocity[0] = velocity[1] = 0;
            stick[0] = stick[1] = 0;
            return;
        }
        const float seconds = std::max(std::chrono::duration<float>(elapsed).count(), 0.001f);
        const float weight = 1.0f - std::exp(-seconds / 0.020f);
        // Velocity filtered before it is limited: clamping bursts first
        // loses motion at low frame rates.
        const float d[2] = {float(delta[0]), -float(delta[1])};
        for (int i = 0; i < 2; ++i) {
            const float target = d[i] * sensitivity * 0.008f / seconds;
            velocity[i] += weight * (target - velocity[i]);
        }
        const float length = std::hypot(velocity[0], velocity[1]);
        if (length <= 0.001f) {
            stick[0] = stick[1] = 0;
        } else {
            // Small movements past the controller's dead zone, direction kept.
            const float gain = (0.24f + 0.76f * std::min(length, 1.0f)) / length;
            stick[0] = velocity[0] * gain;
            stick[1] = velocity[1] * gain;
        }
    }
};

std::mutex mouse_lock;
Mouse mouse_state;

// The cursor's displacement from the client area's centre, and the cursor
// put back there; none without the focus, or with the cursor outside the
// client area before the look has it.
std::optional<std::array<int32_t, 2>> recenter(HWND hwnd, bool centered) {
    RECT rect{};
    POINT cursor{};
    if (GetClientRect(hwnd, &rect) == 0 || rect.right <= 0 || rect.bottom <= 0) return std::nullopt;
    POINT top_left{0, 0}, bottom_right{rect.right, rect.bottom};
    if (ClientToScreen(hwnd, &top_left) == 0 || ClientToScreen(hwnd, &bottom_right) == 0 ||
        GetCursorPos(&cursor) == 0 || GetForegroundWindow() != hwnd)
        return std::nullopt;
    // Not pulled from the title bar or outside before the look has it.
    if (!centered && (cursor.x < top_left.x || cursor.x >= bottom_right.x || cursor.y < top_left.y ||
                      cursor.y >= bottom_right.y))
        return std::nullopt;
    const POINT center{top_left.x + (bottom_right.x - top_left.x) / 2, top_left.y + (bottom_right.y - top_left.y) / 2};
    const std::array<int32_t, 2> delta{cursor.x - center.x, cursor.y - center.y};
    if ((delta[0] != 0 || delta[1] != 0) && SetCursorPos(center.x, center.y) == 0) return std::nullopt;
    return delta;
}

// Whether `vk` is held in `keys`. The poll reports Shift, Ctrl and Alt by
// side only (0xA0..0xA5, as devices do), so their generic keys (0x10..0x12,
// the names Shift, Ctrl and Alt) are either side's.
bool key_held(const Keys& keys, uint8_t vk) {
    uint8_t a = vk, b = vk;
    if (vk == 0x10) a = 0xA0, b = 0xA1;
    else if (vk == 0x11) a = 0xA2, b = 0xA3;
    else if (vk == 0x12) a = 0xA4, b = 0xA5;
    return std::any_of(keys.begin(), keys.end(),
                       [&](const KeyState& k) { return k.virtual_key == a || k.virtual_key == b; });
}

// A sprint click starts this long after the player starts moving (the stick
// already pushed when the game sees it in), and holds this long.
constexpr auto kSprintDelay = std::chrono::milliseconds(60);
constexpr auto kSprintClick = std::chrono::milliseconds(120);
// tap and tapls: the button pressed this long, then let go this long, over
// and over.
constexpr auto kSprintTapOn = std::chrono::milliseconds(70);
constexpr auto kSprintTapOff = std::chrono::milliseconds(90);

// Sprint as the pad does it, while the player moves with a sprint key held
// (never standing still, where the stick's click is another action).
struct Sprint {
    // Since when sprint has been wanted.
    std::optional<Clock::time_point> since;

    // The pad buttons sprint presses now.
    uint32_t step(bool wanted, Clock::time_point now, SprintMode mode) {
        if (!wanted) {
            since.reset();
            return 0;
        }
        if (!since) since = now;
        const auto t = now - *since;
        switch (mode) {
            case SprintMode::Click: return t >= kSprintDelay && t < kSprintDelay + kSprintClick ? LEFT_STICK : 0;
            case SprintMode::HoldLs: return LEFT_STICK;
            case SprintMode::HoldA: return A;
            case SprintMode::TapLs:
                if (t < kSprintDelay) return 0;
                [[fallthrough]];
            case SprintMode::TapA: {
                const auto us = std::chrono::duration_cast<std::chrono::microseconds>(t).count();
                const auto period = std::chrono::duration_cast<std::chrono::microseconds>(kSprintTapOn + kSprintTapOff).count();
                return us % period < std::chrono::duration_cast<std::chrono::microseconds>(kSprintTapOn).count()
                           ? mode == SprintMode::TapLs ? LEFT_STICK : A
                           : 0;
            }
        }
        return 0;
    }
};

std::mutex sprint_lock;
Sprint sprint_state;

// The mouse was the menus' at the last poll.
std::atomic<bool> ui_was_on{false};
// Mouse buttons held since a menu let the mouse go: ignored until let go.
std::atomic<uint32_t> swallowed_buttons{0};

// A WM_MOUSEWHEEL delta from the window procedure: counted while mouse and
// keyboard is on, the window has the focus and the F3 menu is closed.
void wheel_scroll(HWND hwnd, int32_t delta) {
    if (enabled() && !menu_open.load(std::memory_order_relaxed) && GetForegroundWindow() == hwnd) {
        std::lock_guard g(wheel_lock);
        wheel_state.scroll(delta);
    }
}

// The cursor is hidden: mouse and keyboard on, the F3 menu closed, the cursor held
// at the window's centre for the look.
// The arrow on the title's menus rests (VICIOUS_CURSOR_REST, on unless 0):
// hidden once a pad is pressed after the mouse last moved, shown again when
// the mouse moves.
bool cursor_rest_on() {
    static const bool on = [] {
        const bool o = env_wide(L"VICIOUS_CURSOR_REST") != L"0";
        log(Level::Info, kTarget, std::string("mouse: the menus' arrow hides while a pad is used (VICIOUS_CURSOR_REST) on=") +
                                      (o ? "true" : "false"));
        return o;
    }();
    return on;
}
// The window the arrow was last set in, whether it rests, and where the
// mouse last was in it (a move to the same place is no move).
std::atomic<uintptr_t> arrow_window{0};
std::atomic<bool> arrow_resting{false};
std::atomic<uint32_t> mouse_at{UINT32_MAX};

bool hides_cursor() {
    if (!enabled() || menu_open.load(std::memory_order_relaxed) || vicious_gpu_hostdev_cursor_free() != 0) return false;
    if (look::captured()) return true;
    std::lock_guard g(mouse_lock);
    return mouse_state.centered;
}

}  // namespace

bool enabled() { return config() != nullptr; }

// The keys the file binds to pad control `control` (core::pad::Control's
// order: the buttons, the triggers, then the left and right sticks' four
// ways), at most `cap` of them in `keys` in the file's order: their count, or
// -1 while mouse and keyboard is off.
int32_t bound_keys(uint32_t control, uint8_t* keys, size_t cap) {
    const Bindings* b = config();
    if (!b) return -1;
    constexpr uint32_t kBits[14] = {MENU, VIEW, A,     B,     X,     Y,          UP,
                                    DOWN, LEFT, RIGHT, LEFT_SHOULDER, RIGHT_SHOULDER, LEFT_STICK, RIGHT_STICK};
    // The triggers and the sticks' ways (from LeftTrigger on) as kAxes' entries.
    constexpr size_t kAxisOf[10] = {0, 1, 5, 4, 2, 3, 9, 8, 6, 7};
    size_t n = 0;
    const auto add = [&](uint8_t k) {
        if (n < cap && std::find(keys, keys + n, k) == keys + n) keys[n++] = k;
    };
    if (control < 14) {
        for (const auto& [k, bit] : b->buttons)
            if (bit == kBits[control]) add(k);
        if (kBits[control] == LEFT_STICK && b->sprint_mode == SprintMode::TapLs)
            for (const uint8_t k : b->sprint) add(k);
    } else if (control < 24) {
        for (const uint8_t k : b->axes[kAxisOf[control - 14]]) add(k);
    }
    return int32_t(n);
}

std::optional<Aim> aim_settings() {
    const Bindings* b = config();
    if (!b) return std::nullopt;
    return b->aim;
}

// The pad mouse and keyboard make now, `keys` the keyboard's held keys as
// the poll has them; none while off.
std::optional<PadState> sample(const Keys& keys) {
    const Bindings* b = config();
    if (!b) return std::nullopt;
    std::lock_guard g(mouse_lock);
    Mouse& m = mouse_state;
    const HWND hwnd = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (menu_open.load(std::memory_order_relaxed) || !hwnd || pid != GetCurrentProcessId()) {
        look::set_captured(hwnd, false);
        m = Mouse{};
        std::lock_guard w(wheel_lock);
        wheel_state = Wheel{};
        return PadState{};
    }
    if (m.window != uintptr_t(hwnd)) {
        m = Mouse{};
        m.window = uintptr_t(hwnd);
    }
    // F2 freed the pointer: the mouse is not the game's at all.
    const bool free = vicious_gpu_hostdev_cursor_free() != 0;
    if (free) {
        look::set_captured(hwnd, false);
        m = Mouse{};
        m.window = uintptr_t(hwnd);
        std::lock_guard w(wheel_lock);
        wheel_state = Wheel{};
    }
    // The title's look takes the mouse 1:1 in the world; on its menus the
    // cursor is free, and on the weapon wheel the mouse is the stick.
    bool native = !free && look::installed() && look::menu_or_paused() == nullptr;
    look::set_captured(hwnd, native);
    native = native && !look::radial_wheel_active();
    const Clock::time_point now = Clock::now();
    const Clock::duration elapsed = m.last ? now - *m.last : Clock::duration(std::chrono::milliseconds(8));
    if (native) {
        m.velocity[0] = m.velocity[1] = 0;
        m.stick[0] = m.stick[1] = 0;
        m.centered = false;
        m.last = now;
    } else if (look::installed() && !look::captured()) {
        // A menu: the cursor is the title's and the player's, not the look's.
        m = Mouse{};
        m.window = uintptr_t(hwnd);
    } else if (elapsed >= std::chrono::milliseconds(8)) {
        const auto displacement = recenter(hwnd, m.centered);
        int32_t delta[2] = {0, 0};
        if (m.centered && displacement) delta[0] = (*displacement)[0], delta[1] = (*displacement)[1];
        m.centered = displacement.has_value();
        m.update_look(delta, now, elapsed, b->sensitivity);
        m.last = now;
    }
    // The mouse buttons held now, a bit per virtual key.
    uint32_t physical = 0;
    for (const int vk : {1, 2, 4, 5, 6})
        if (GetAsyncKeyState(vk) < 0) physical |= 1u << vk;
    // On the title's menus and map the mouse is theirs (menu_mouse.cpp): its
    // buttons and wheel are not the bindings'. Back in the world, a button
    // still held from a menu's click does nothing until let go.
    const UiMode ui = look::ui_mode();
    const bool was_ui = ui_was_on.exchange(ui != UiMode::None, std::memory_order_relaxed);
    if (ui != UiMode::None && !was_ui) {
        forget_buttons();
        std::lock_guard w(wheel_lock);
        wheel_state = Wheel{};
    } else if (ui == UiMode::None && was_ui) {
        swallowed_buttons.store(physical, std::memory_order_relaxed);
        forget_buttons();
    }
    const uint32_t swallowed = swallowed_buttons.fetch_and(physical, std::memory_order_relaxed) & physical;
    const PadState ui_pad = menu_mouse::pad(ui, physical);
    static const Clock::time_point start = now;
    const uint64_t ms = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count());
    std::optional<uint8_t> wheel_key;
    {
        std::lock_guard w(wheel_lock);
        wheel_key = wheel_state.poll(ms);
    }
    const auto held = [&](uint8_t vk) {
        if (ui != UiMode::None && (is_mouse_button(vk) || vk == WHEEL_UP || vk == WHEEL_DOWN)) return false;
        if (vk == WHEEL_UP || vk == WHEEL_DOWN) return wheel_key == vk;
        if (is_mouse_button(vk))
            return (swallowed & (1u << vk)) == 0 && (latched(vk) || (physical & (1u << vk)) != 0);
        return key_held(keys, vk);
    };
    float axes[10];
    for (size_t i = 0; i < 10; ++i)
        axes[i] = std::any_of(b->axes[i].begin(), b->axes[i].end(), held) ? 1.0f : 0.0f;
    const bool moving = axes[2] != 0 || axes[3] != 0 || axes[4] != 0 || axes[5] != 0;
    const bool driving = ui == UiMode::None && driving_wanted(*b) && look::seat() == look::Seat::Driver;
    const bool sprint_wanted =
        ui == UiMode::None && !driving && moving && std::any_of(b->sprint.begin(), b->sprint.end(), held);
    uint32_t sprint_buttons;
    {
        std::lock_guard s(sprint_lock);
        sprint_buttons = sprint_state.step(sprint_wanted, now, b->sprint_mode);
    }
    PadState p;
    p.buttons = ui_pad.buttons;
    const auto seat_key = [&](uint8_t vk) {
        return std::find(b->handbrake.begin(), b->handbrake.end(), vk) != b->handbrake.end() ||
               std::find(b->horn.begin(), b->horn.end(), vk) != b->horn.end();
    };
    for (const auto& [vk, bit] : b->buttons)
        if (held(vk) && !(driving && seat_key(vk))) p.buttons |= bit;
    p.buttons |= sprint_buttons;
    p.left_trigger = std::max(axes[0], ui_pad.left_trigger);
    p.right_trigger = std::max(axes[1], ui_pad.right_trigger);
    p.left_x = axes[3] - axes[2];
    p.left_y = axes[5] - axes[4];
    // The look keys over the mouse while one is held.
    p.right_x = axes[7] - axes[6] != 0.0f ? axes[7] - axes[6] : m.stick[0];
    p.right_y = axes[9] - axes[8] != 0.0f ? axes[9] - axes[8] : m.stick[1];
    if (driving) return at_the_wheel(p, axes[5], axes[4], std::any_of(b->handbrake.begin(), b->handbrake.end(), held),
                            std::any_of(b->horn.begin(), b->horn.end(), held));
    return p;
}

// The windows' message handler: mouse buttons and the wheel noted, the
// buttons forgotten with the focus, and the cursor hidden over the client
// area while the look holds it. Every message but a hidden cursor's goes on
// to the window as before.
int32_t window_message(uintptr_t hwnd_bits, uint32_t message, uintptr_t wparam, intptr_t lparam, intptr_t* result) {
    if (!enabled()) return 0;
    const HWND hwnd = reinterpret_cast<HWND>(hwnd_bits);
    look::window_message(hwnd, message, lparam);
    // The title's menus and map: the cursor shows and is theirs (resting
    // while a pad is used).
    const UiMode ui = look::ui_mode();
    if (ui != UiMode::None) {
        if (message == WM_MOUSEMOVE && mouse_at.exchange(uint32_t(lparam), std::memory_order_relaxed) != uint32_t(lparam))
            arrow_resting.store(false, std::memory_order_relaxed);
        if (message == WM_SETCURSOR && uint32_t(lparam & 0xFFFF) == HTCLIENT) {
            arrow_window.store(hwnd_bits, std::memory_order_relaxed);
            const bool rest = cursor_rest_on() && arrow_resting.load(std::memory_order_relaxed);
            SetCursor(rest ? nullptr : LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
            *result = 1;
            return 1;
        }
        if (message == WM_KILLFOCUS) forget_buttons();
        else menu_mouse::window_message(ui, hwnd, message, wparam, lparam);
        return 0;
    }
    if (message == WM_MOUSEWHEEL) {
        wheel_scroll(hwnd, int32_t(int16_t(uint16_t(wparam >> 16))));
    } else if (message == WM_KILLFOCUS) {
        forget_buttons();
    } else if (message == WM_SETCURSOR && uint32_t(lparam & 0xFFFF) == HTCLIENT && hides_cursor()) {
        SetCursor(nullptr);
        *result = 1;
        return 1;
    } else {
        note_button(message, wparam);
    }
    return 0;
}

void pad_pressed() {
    if (!cursor_rest_on() || arrow_resting.exchange(true, std::memory_order_relaxed)) return;
    // Hidden now where the pointer is over the window's client area: the
    // window sets its cursor again (on its own thread).
    const HWND w = reinterpret_cast<HWND>(arrow_window.load(std::memory_order_relaxed));
    if (!w || look::ui_mode() == UiMode::None) return;
    POINT p{};
    RECT r{};
    if (GetCursorPos(&p) && ScreenToClient(w, &p) && GetClientRect(w, &r) && PtInRect(&r, p))
        PostMessageW(w, WM_SETCURSOR, WPARAM(w), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
}

// For the test: a bindings file as read, or what is wrong.
std::string parsed_for_test(const std::string& text) {
    Bindings b;
    std::string error;
    if (!parse(text, b, error)) return "error " + error;
    std::string out = "sens=" + debug_f64(b.sensitivity) + " sprint=" + debug_name(b.sprint_mode) +
                      " native=" + (b.aim.native ? "1" : "0") + " menus=" + (b.aim.menus ? "1" : "0") +
                      " invert=" + (b.aim.invert_y ? "1" : "0") +
                      " aim=" + (b.aim.sensitivity ? debug_f64(*b.aim.sensitivity) : "none") + " buttons=";
    for (const auto& [vk, bit] : b.buttons) out += hex(vk) + ":" + hex(bit) + ",";
    for (size_t i = 0; i < 10; ++i) {
        out += " " + std::string(kAxes[i]) + "=";
        for (const uint8_t k : b.axes[i]) out += hex(k) + ",";
    }
    out += " sprintkeys=";
    for (const uint8_t k : b.sprint) out += hex(k) + ",";
    return out;
}

// For the test: keyboard driving's pad at the wheel, and the Handbrake and
// KeyboardDriving lines as read.
std::string test_at_the_wheel() {
    std::string out;
    const auto fail = [&](const std::string& what) { out += (out.empty() ? "" : "; ") + what; };
    PadState on_foot;
    on_foot.left_y = 1.0f;
    on_foot.left_x = -1.0f;
    on_foot.left_trigger = 1.0f;
    const PadState pad = at_the_wheel(on_foot, 1.0f, 0.0f, true, false);
    if (pad.right_trigger != 1.0f || pad.left_trigger != 1.0f || pad.left_x != -1.0f || pad.left_y != 0.0f)
        fail("gas over the triggers, steering only");
    if (pad.buttons != A) fail("handbrake as A");
    const PadState brake = at_the_wheel(PadState{}, 0.0f, 1.0f, false, true);
    if (brake.left_trigger != 1.0f || brake.right_trigger != 0.0f || brake.buttons != LEFT_STICK)
        fail("brake, horn as the left stick's click");
    Bindings b;
    std::string error;
    if (!parse("X = Space\n", b, error) || b.handbrake != std::vector<uint8_t>{0x20} || !b.driving)
        fail("handbrake Space unless named");
    Bindings c;
    if (!parse("Handbrake = Ctrl\nKeyboardDriving = 0\n", c, error) || c.handbrake != std::vector<uint8_t>{0x11} ||
        c.driving)
        fail("handbrake named, driving off");
    Bindings d;
    if (!parse("Layout = standard\nSprint = Shift\nSprintMode = tapls\nHorn = E\n", d, error) ||
        d.sprint_mode != SprintMode::TapLs || d.horn != std::vector<uint8_t>{'E'})
        fail("the standard layout's lines");
    Bindings e;
    if (parse("Layout = other\n", e, error)) fail("a layout that is neither");
    Sprint run;
    const Clock::time_point t0{};
    const auto at = [&](int ms) { return run.step(true, t0 + std::chrono::milliseconds(ms), SprintMode::TapLs); };
    if (at(0) != 0 || at(165) != LEFT_STICK || at(245) != 0 || at(325) != LEFT_STICK)
        fail("the left stick clicked over and over");
    return out;
}

}  // namespace vicious::hle::input::bindings

extern "C" int32_t vicious_hle_mnk_bound_keys(uint32_t control, uint8_t* keys, size_t cap) {
    return vicious::hle::input::bindings::bound_keys(control, keys, cap);
}
