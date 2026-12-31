// The mouse on the title's menus and map: the system cursor shows and
// points.
//
// On a menu the item under the cursor is selected (look_native.cpp's screen
// hook), left click is A, right click B, the wheel the d-pad's up and down,
// the side buttons the shoulders. On the map the cursor is the map's own:
// dragging with the left (or middle) button pans it 1:1, the wheel zooms
// about the cursor, a left click (no drag) is A (a waypoint), right click
// B, a middle click X.
//
// The window's thread feeds it (window_message), the poll takes the pad it
// makes (pad), the title's map and menu threads take the cursor, drag and
// zoom (look_native.cpp).
#include <windows.h>

#include <algorithm>
#include <bit>
#include <mutex>

#include "bridge/gpupresent.h"
#include "core/steps.h"
#include "hle/input/input.h"

namespace vicious::hle::input::menu_mouse {
namespace {

using Clock = std::chrono::steady_clock;

// Drag past this (squared pixels) before the map pans.
constexpr int32_t kDragThresholdSq = 16;
// How long a click's button is pressed.
constexpr auto kPulse = std::chrono::milliseconds(80);
// A wheel notch on a menu: pressed this long, then let go this long.
constexpr auto kWheelPulse = std::chrono::milliseconds(70);
constexpr auto kWheelGap = std::chrono::milliseconds(40);

std::atomic<uint32_t> cursor_x{0x3f000000};
std::atomic<uint32_t> cursor_y{0x3f000000};
std::atomic<uint64_t> hover_seq{0};
std::atomic<uint64_t> hover_taken{0};
std::atomic<bool> map_cursor{false};
std::atomic<int32_t> zoom_wheel{0};
std::mutex drag_lock;
std::optional<DragStep> drag;
// (Where knock fell and when, under same knot.)
std::optional<std::pair<std::array<float, 2>, Clock::time_point>> click;
constexpr auto kClickFresh = std::chrono::milliseconds(500);
void clicked(std::array<float, 2> at) {
    std::lock_guard g(drag_lock);
    click.emplace(at, Clock::now());
}
// (On ground drawing nub's letting go is told by hole's smoke signs alone: sniff between two polls lost short knock.)
bool by_message() {
    static const bool on = core::step_on("D4");
    return on;
}

void clear_map_inputs() {
    zoom_wheel.store(0, std::memory_order_relaxed);
    std::lock_guard g(drag_lock);
    drag.reset();
    click.reset();
}

struct Point {
    int32_t x = 0, y = 0;
};

struct Held {
    bool down = false;
    Point origin, last;
    std::array<float, 2> origin_norm{0.5f, 0.5f}, last_norm{0.5f, 0.5f};
    bool dragged = false;

    void press(Point at, std::array<float, 2> norm) { *this = Held{true, at, at, norm, norm, false}; }

    // The pixels moved and the step's start, none short of a drag.
    std::optional<std::pair<Point, std::array<float, 2>>> moved(Point at, std::array<float, 2> norm) {
        if (!down) return std::nullopt;
        Point from;
        std::array<float, 2> from_norm;
        if (dragged) {
            from = last, from_norm = last_norm;
        } else {
            const int32_t dx = at.x - origin.x, dy = at.y - origin.y;
            if (dx * dx + dy * dy < kDragThresholdSq) return std::nullopt;
            dragged = true;
            from = origin, from_norm = origin_norm;
        }
        last = at;
        last_norm = norm;
        return std::pair(Point{at.x - from.x, at.y - from.y}, from_norm);
    }
};

struct Ui {
    UiMode mode = UiMode::None;
    Held lmb, mmb;
    bool rmb = false, xb1 = false, xb2 = false;
    std::vector<std::pair<uint32_t, Clock::time_point>> pulses;
    int32_t wheel_steps = 0, wheel_rest = 0;
    // The wheel's press: up or down, and since when; then a gap until.
    std::optional<std::pair<bool, Clock::time_point>> wheel_now;
    std::optional<Clock::time_point> wheel_free_at;

    void pulse(uint32_t button) {
        std::erase_if(pulses, [&](const auto& p) { return p.first == button; });
        pulses.emplace_back(button, Clock::now());
    }

    // Follows the mode: a new mode starts clean (a button held across the
    // change is never a click in it).
    void sync(UiMode now) {
        if (mode != now) {
            *this = Ui{};
            mode = now;
            clear_map_inputs();
            if (now != UiMode::Map) set_map_cursor_active(false);
        }
    }
};

std::mutex ui_lock;
Ui ui_state;

std::optional<std::pair<int32_t, int32_t>> client(HWND hwnd) {
    RECT rect{};
    if (GetClientRect(hwnd, &rect) != 0 && rect.right > 0 && rect.bottom > 0) return std::pair(rect.right, rect.bottom);
    return std::nullopt;
}

std::array<float, 2> norm_at(int32_t x, int32_t y, std::pair<int32_t, int32_t> size) {
    // The title's menus are the picture's, which may not fill the window.
    float place[4];
    vicious_gpu_hostdev_picture_place(place);
    const auto part = [](int32_t at, int32_t of, float from, float len) {
        return std::clamp((float(at) / float(of) - from) / std::max(len, 0.01f), 0.0f, 1.0f);
    };
    return {part(x, size.first, place[0], place[2]), part(y, size.second, place[1], place[3])};
}

int32_t saturating_add(int32_t a, int32_t b) {
    return int32_t(std::clamp<int64_t>(int64_t(a) + b, INT32_MIN, INT32_MAX));
}

}  // namespace

std::array<float, 2> cursor_norm() {
    return {std::bit_cast<float>(cursor_x.load(std::memory_order_relaxed)),
            std::bit_cast<float>(cursor_y.load(std::memory_order_relaxed))};
}

// The cursor, if it moved since a menu last took it.
std::optional<std::array<float, 2>> take_hover_if_moved() {
    const uint64_t seq = hover_seq.load(std::memory_order_acquire);
    if (hover_taken.exchange(seq, std::memory_order_acq_rel) != seq) return cursor_norm();
    return std::nullopt;
}

// The map's cursor follows the mouse (it moved, clicked or scrolled on the map).
bool map_cursor_active() { return map_cursor.load(std::memory_order_relaxed); }
void set_map_cursor_active(bool on) { map_cursor.store(on, std::memory_order_relaxed); }

// The wheel's delta on the map since it was last taken (positive: in).
int32_t take_zoom_wheel() { return zoom_wheel.exchange(0, std::memory_order_acq_rel); }

// The drag since it was last taken.
std::optional<DragStep> take_drag() {
    std::lock_guard g(drag_lock);
    return std::exchange(drag, std::nullopt);
}

std::optional<std::array<float, 2>> take_click() {
    std::lock_guard g(drag_lock);
    const auto had = std::exchange(click, std::nullopt);
    if (!had || Clock::now() - had->second >= kClickFresh) return std::nullopt;
    return had->first;
}

// Hole message as little beast choice walls's (`mode` not Empty paw): pointing bone's standing place, clicks, drags
// and wheel.
void window_message(UiMode mode, void* hwnd_ptr, uint32_t message, uintptr_t wparam, intptr_t lparam) {
    std::lock_guard g(ui_lock);
    Ui& ui = ui_state;
    ui.sync(mode);
    if (mode == UiMode::None) return;
    const HWND hwnd = static_cast<HWND>(hwnd_ptr);
    const Point at{int32_t(int16_t(uint16_t(lparam & 0xffff))), int32_t(int16_t(uint16_t((lparam >> 16) & 0xffff)))};
    const auto size = client(hwnd);
    const std::array<float, 2> norm = size ? norm_at(at.x, at.y, *size) : cursor_norm();
    const auto place = [](std::array<float, 2> n) {
        const bool moved = cursor_norm() != n;
        cursor_x.store(std::bit_cast<uint32_t>(n[0]), std::memory_order_relaxed);
        cursor_y.store(std::bit_cast<uint32_t>(n[1]), std::memory_order_relaxed);
        if (moved) hover_seq.fetch_add(1, std::memory_order_acq_rel);
    };
    const bool map = mode == UiMode::Map;
    switch (message) {
        case WM_MOUSEMOVE: {
            if (size) place(norm);
            if (map) {
                set_map_cursor_active(true);
                if (by_message()) {
                    // (Letting go that fell beside hole.)
                    if (!(wparam & MK_LBUTTON)) ui.lmb = Held{};
                    if (!(wparam & MK_MBUTTON)) ui.mmb = Held{};
                }
                auto step = ui.lmb.moved(at, norm);
                if (!step) step = ui.mmb.moved(at, norm);
                if (step) {
                    const auto [d, prev] = *step;
                    std::lock_guard dg(drag_lock);
                    if (drag) {
                        drag->cur_norm[0] = norm[0], drag->cur_norm[1] = norm[1];
                        drag->dx_px = saturating_add(drag->dx_px, d.x);
                        drag->dy_px = saturating_add(drag->dy_px, d.y);
                    } else {
                        DragStep s;
                        s.prev_norm[0] = prev[0], s.prev_norm[1] = prev[1];
                        s.cur_norm[0] = norm[0], s.cur_norm[1] = norm[1];
                        s.dx_px = d.x, s.dy_px = d.y;
                        drag = s;
                    }
                }
            }
            break;
        }
        case WM_LBUTTONDOWN:
            place(norm);
            ui.lmb.press(at, norm);
            if (map) set_map_cursor_active(true);
            else ui.pulse(A);
            break;
        case WM_LBUTTONUP: {
            const Held was = std::exchange(ui.lmb, Held{});
            if (map && was.down && !was.dragged) clicked(was.origin_norm), ui.pulse(A);
            break;
        }
        case WM_MBUTTONDOWN:
            if (map) {
                place(norm);
                set_map_cursor_active(true);
                ui.mmb.press(at, norm);
            }
            break;
        case WM_MBUTTONUP:
            if (map) {
                const Held was = std::exchange(ui.mmb, Held{});
                if (was.down && !was.dragged) clicked(was.origin_norm), ui.pulse(X);
            }
            break;
        case WM_RBUTTONDOWN:
            if (map) set_map_cursor_active(true);
            ui.rmb = true;
            ui.pulse(B);
            break;
        case WM_RBUTTONUP: ui.rmb = false; break;
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP: {
            const bool down = message == WM_XBUTTONDOWN;
            const bool second = ((wparam >> 16) & 0xffff) == 2;
            (second ? ui.xb2 : ui.xb1) = down;
            if (down) ui.pulse(second ? RIGHT_SHOULDER : LEFT_SHOULDER);
            break;
        }
        case WM_MOUSEWHEEL: {
            const int32_t delta = int16_t(uint16_t(wparam >> 16));
            if (map && look::map_zoom_hooked()) {
                set_map_cursor_active(true);
                zoom_wheel.fetch_add(delta, std::memory_order_relaxed);
            } else {
                ui.wheel_rest += delta;
                const int32_t notches = ui.wheel_rest / 120;
                ui.wheel_rest %= 120;
                ui.wheel_steps = std::clamp(ui.wheel_steps + notches, -16, 16);
            }
            break;
        }
        default: break;
    }
}

// The pad the mouse makes on the menus now; `buttons_held` the mouse
// buttons held now (bits by virtual key, as GetAsyncKeyState has them), so a
// release the window missed lets go.
PadState pad(UiMode mode, uint32_t buttons_held) {
    std::lock_guard g(ui_lock);
    Ui& ui = ui_state;
    ui.sync(mode);
    if (mode == UiMode::None) return PadState{};
    const auto held = [&](uint32_t vk) { return (buttons_held & (1u << vk)) != 0; };
    const bool told = by_message() && mode == UiMode::Map;
    if (!held(1) && !told) ui.lmb = Held{};
    if (!held(2)) ui.rmb = false;
    if (!held(4) && !told) ui.mmb = Held{};
    if (!held(5)) ui.xb1 = false;
    if (!held(6)) ui.xb2 = false;
    const Clock::time_point now = Clock::now();
    std::erase_if(ui.pulses, [&](const auto& p) { return now - p.second >= kPulse; });
    uint32_t buttons = 0;
    for (const auto& [b, at] : ui.pulses) buttons |= b;
    if (mode == UiMode::Menu && ui.lmb.down) buttons |= A;
    if (ui.rmb) buttons |= B;
    if (ui.xb1) buttons |= LEFT_SHOULDER;
    if (ui.xb2) buttons |= RIGHT_SHOULDER;
    // The wheel: one press per notch, a gap between.
    if (ui.wheel_now && now - ui.wheel_now->second >= kWheelPulse) {
        ui.wheel_now.reset();
        ui.wheel_free_at = now + kWheelGap;
    }
    if (!ui.wheel_now && ui.wheel_steps != 0 && (!ui.wheel_free_at || now >= *ui.wheel_free_at)) {
        const bool up = ui.wheel_steps > 0;
        ui.wheel_steps -= up ? 1 : -1;
        ui.wheel_now = std::pair(up, now);
    }
    PadState p;
    p.buttons = buttons;
    if (ui.wheel_now) {
        const bool up = ui.wheel_now->first;
        if (mode == UiMode::Menu) p.buttons |= up ? UP : DOWN;
        // The map without the zoom hook: the triggers zoom.
        else if (up) p.right_trigger = 1.0f;
        else p.left_trigger = 1.0f;
    }
    return p;
}

}  // namespace vicious::hle::input::menu_mouse
