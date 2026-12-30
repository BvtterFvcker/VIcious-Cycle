// Native 1:1 mouse aiming for retail b99f876b (RVAs from the preferred
// base 0x140000000).
//
// look_pull (0x140e4e3d0) fills the LookInputBlock the cameras read with
// their heading and pitch deltas in radians. Its entry is hooked (the loader's
// call hooks) to take its return; when it returns, the raw mouse counts
// gathered since (WM_INPUT) are scaled by the sensitivity and the camera's
// own zoom scale (+0x30, +0x34) and added to its heading (+0x00) and pitch
// (+0x04).
//
// The mouse is captured (hidden, held in the client area, its counts
// taken) while the window has the focus, the achievements' page is closed and the title is in
// the world and not on a pause, frontend, shop or modal screen (its
// globals). The weapon wheel gives the mouse back to the right stick
// (bindings.cpp).
//
// On the title's menus and map the cursor shows and points (the map and
// fwui hooks, below; the input side is menu_mouse.cpp): the menu item under
// it is selected, and the map's cursor follows it, a drag pans the map and
// the wheel zooms about it.
//
// In a vehicle the follow camera's re-centring waits while the mouse turns
// the look (the driving camera's hold, below).
#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "bridge/hle.h"
#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/input/input.h"
#include "bridge/gpuhost.h"
#include "bridge/gpupresent.h"

namespace vicious::hle::input::look {
namespace {

constexpr std::string_view kTarget = "mouselook";

using Regs = vicious_loader_regs_t;
using menu_mouse::UiMode;

// The build these offsets are of.
constexpr std::string_view kBuild = "b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93";

constexpr uintptr_t PREFERRED = 0x140000000;
constexpr uintptr_t LOOK_PULL = 0x00e4e3d0;
constexpr uint8_t LOOK_PULL_PROLOGUE[8] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53};
// The engine's millisecond clock (u32), as look_pull reads it.
constexpr uintptr_t ENGINE_TIME_MS = 0x0abbef40;
constexpr uintptr_t UI_FRONTEND_ACTIVE = 0x09848c01;
constexpr uintptr_t USER_PAUSE = 0x0abbe2e0;
constexpr uintptr_t MENU_PAUSE = 0x0abbe2e1;
constexpr uintptr_t SYS_PAUSE = 0x07446278;
constexpr uintptr_t EXTRA_PAUSE = 0x07453ed0;
constexpr uintptr_t UI_MODAL_MGR = 0x09e24df8;
constexpr uintptr_t LOCAL_PLAYER = 0x0ab56e38;
constexpr uintptr_t UI_HUD_MGR = 0x0999abd8;
constexpr uintptr_t HUD_STD_STATE_VFN = 0x04df8430;
// joaat hashes of HUD components.
constexpr uint32_t HUD_QUICK_SELECT = 0x2c790e9c;
constexpr uint32_t HUD_PAUSE_MENU = 0x01c46ad2;
constexpr uint32_t HUD_SHOP_MENU = 0x4ce02008;
constexpr uint32_t HUD_CELLPHONE = 0xc44a10d7;

// Radians per mouse count at a zoom scale of 1 (the default).
constexpr float kDefaultSens = 0.0015f;
// When the look has not run for the first, its counts are dropped if the mouse
// has lain still as long (a map, a cut-scene: the camera must not jump); past
// the second whatever they are, short of it they are a long frame's.
constexpr uint64_t kStaleUs = 100000;
constexpr uint64_t kGoneUs = 1000000;
// Two cameras asking in one step of the title's clock get the same counts,
// this far apart at most.
constexpr uint64_t kSameStepUs = 50000;
// The mouse's look dies away over this once it stops.
constexpr uint64_t kFadeUs = 150000;
// Frames without a look before the mouse is taken for the right stick.
constexpr uint32_t kIdleFrames = 10;

std::atomic<uintptr_t> base_at{0};
// (Same cave, for eyes only: stands also when no spear hangs.)
std::atomic<uintptr_t> read_base{0};
std::atomic<uintptr_t> after_at{0};
std::atomic<uint32_t> sens_bits{0};
std::atomic<bool> invert_y{false};
std::atomic<bool> captured_now{false};
std::atomic<int32_t> raw_dx{0};
std::atomic<int32_t> raw_dy{0};
// (Free eye has the mouse.)
std::atomic<bool> eye_has{false};
// When the mouse last sent a move (µs since start).
std::atomic<uint64_t> raw_at_us{0};
// When the look last ran (µs since start, and the frames shown by then), and
// the block and counts it took: a second camera blending in gets the same
// counts in the same step of the title's clock.
std::atomic<uint64_t> last_look_us{0};
std::atomic<uint32_t> last_look_frame{0};
struct Turn {
    float dx = 0, dy = 0;
};
struct Latch {
    uintptr_t block = 0;
    uint64_t us = 0;
    uint32_t step = 0;
    Turn turn;
};
std::mutex latch_lock;
Latch latch;
// Under it: the title's step whose looks are being gone through, and whether
// one of them could be turned.
uint32_t looked_step = 0;
bool looked = false, looked_live = false;
// Every look of the last whole step was one the title holds still.
std::atomic<bool> all_held{false};
// MouseSmoothing: the part of the last turns still to come.
std::atomic<bool> smooth{false}, ahead{false};
Turn owed;
// The look's speed with the aim held and through a scope, and whether the aim
// is held.
std::atomic<uint32_t> aim_factor_bits{std::bit_cast<uint32_t>(1.0f)}, scope_factor_bits{std::bit_cast<uint32_t>(1.0f)};
std::atomic<bool> aiming_now{false};
// The title's own factor of the last look that could be turned: the narrower
// the picture, the smaller; under this through a scope.
constexpr float kScopeZoom = 0.5f;
std::atomic<uint32_t> zoom_bits{std::bit_cast<uint32_t>(1.0f)};
// The window raw input was registered for.
std::atomic<uintptr_t> raw_window{0};
// When the mouse last turned the look (µs since start; 0: never).
std::atomic<uint64_t> mouse_turned_us{0};

// Active look_pull calls on this thread: (real return, block).
thread_local std::vector<std::pair<uint64_t, uint64_t>> look_calls;

uint64_t now_us() {
    static const auto start = std::chrono::steady_clock::now();
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
}

bool ptr_ok(uint64_t at) { return at >= 0x10000 && (at >> 47) == 0 && (at & 3) == 0; }

template <class T>
T rd(uint64_t at) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(at), sizeof v);
    return v;
}
template <class T>
void wr(uint64_t at, T v) {
    std::memcpy(reinterpret_cast<void*>(at), &v, sizeof v);
}
template <class F>
F fn(uintptr_t at) {
    return reinterpret_cast<F>(at);
}

std::string error_text(const vicious_loader_error_t& e) { return loader_error_text(e.text, e.len, e.os_error); }

uint64_t saturating_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

// The mouse's way a little ahead: a frame is on the screen some 50 ms after the
// look read its counts, and at 30 frames a second a turn feels late. While the
// mouse keeps its speed, the look goes on for half a frame more than it was
// told; what was given ahead is taken back from the next counts, so the sum is
// always the mouse's own. How much is given follows how well the last speed told
// the next: a change of speed or way ends it at once, and it comes back slowly.
struct Ahead {
    Turn given, last;
    float trust = 0.0f;

    // `counts` of a frame of `ms`.
    Turn of(Turn counts, float ms) {
        const Turn speed{counts.dx / ms, counts.dy / ms};
        const float now = std::hypot(speed.dx, speed.dy), was = std::hypot(last.dx, last.dy);
        const float off = std::hypot(speed.dx - last.dx, speed.dy - last.dy);
        const float fits = now > 0.0f && was > 0.0f ? std::clamp(1.0f - 2.0f * off / std::max(now, was), 0.0f, 1.0f) : 0.0f;
        trust = fits < trust ? fits : trust + (fits - trust) * 0.25f;
        const Turn next{speed.dx * ms * 0.5f * trust, speed.dy * ms * 0.5f * trust};
        const Turn out{counts.dx + next.dx - given.dx, counts.dy + next.dy - given.dy};
        given = next, last = speed;
        return out;
    }
};

// Slow pans made even: a slow mouse gives a count in one frame and none or
// two in the next. Half of what there is turns now, the rest with the next
// frames; a flick, a turn back and the last bit pass whole, and what comes out
// is always what went in.
Turn evened(Turn in, Turn& left) {
    const auto axis = [](float now, float& rest) {
        const float all = now + rest;
        const bool back = now != 0.0f && rest != 0.0f && (now < 0.0f) != (rest < 0.0f);
        const float out = back || std::fabs(now) > 12.0f || std::fabs(all) < 0.75f ? all : all * 0.5f;
        rest = all - out;
        return out;
    };
    return Turn{axis(in.dx, left.dx), axis(in.dy, left.dy)};
}

Ahead way_ahead;

// The look on `block` is one the title holds still: nothing listens to the
// stick, or one of its two factors is 0 both ways.
bool held_still(uint64_t block) {
    const auto none = [&](uint64_t at) { return rd<float>(block + at) == 0.0f && rd<float>(block + at + 4) == 0.0f; };
    return rd<uint32_t>(block + 0x34c) == 0 || none(0x20) || none(0x30);
}

// The counts for one run of the look on `block` in the title's step `step`.
Turn take_delta(uintptr_t block, uint32_t step, bool still) {
    if (eye_has.load(std::memory_order_relaxed)) return Turn{};
    const uint64_t now = now_us();
    const uint64_t last = last_look_us.exchange(now, std::memory_order_relaxed);
    const uint32_t shown = uint32_t(vicious_gpu_perf_frames());
    const uint32_t missed = shown - last_look_frame.exchange(shown, std::memory_order_relaxed);
    std::lock_guard g(latch_lock);
    if (!looked || step != looked_step) {
        if (looked) all_held.store(!looked_live, std::memory_order_relaxed);
        looked = true;
        looked_live = false;
        looked_step = step;
    }
    if (!still) {
        looked_live = true;
        all_held.store(false, std::memory_order_relaxed);
    }
    const uint64_t since = saturating_sub(now, last);
    const bool lay = saturating_sub(now, raw_at_us.load(std::memory_order_relaxed)) > kStaleUs;
    if (!captured_now.load(std::memory_order_relaxed) || radial_wheel_active() || since > kGoneUs || (since > kStaleUs && (lay || missed > 3)) ||
        all_held.load(std::memory_order_relaxed)) {
        raw_dx.store(0, std::memory_order_relaxed);
        raw_dy.store(0, std::memory_order_relaxed);
        owed = Turn{};
        way_ahead = Ahead{};
        return Turn{};
    }
    // (Another camera of this step may take them.)
    if (still) return Turn{};
    if (latch.block != 0 && block != latch.block && step == latch.step && saturating_sub(now, latch.us) < kSameStepUs)
        return latch.turn;
    Turn turn{float(raw_dx.exchange(0, std::memory_order_acq_rel)), float(raw_dy.exchange(0, std::memory_order_acq_rel))};
    if (smooth.load(std::memory_order_relaxed)) turn = evened(turn, owed);
    if (ahead.load(std::memory_order_relaxed)) turn = way_ahead.of(turn, std::clamp(float(since) / 1000.0f, 4.0f, 100.0f));
    latch = Latch{block, now, step, turn};
    return turn;
}

void look_entered(Regs* regs) {
    const uint64_t block = regs->rcx;
    if (!ptr_ok(block)) return;
    look_calls.emplace_back(regs->ret, block);
    regs->ret = after_at.load(std::memory_order_relaxed);
}

void look_returned(uint64_t, uint64_t* slot) {
    if (look_calls.empty()) std::abort();
    const auto [ret, block] = look_calls.back();
    look_calls.pop_back();
    *slot = ret;
    const uintptr_t base = base_at.load(std::memory_order_relaxed);
    const uint32_t now_ms = rd<uint32_t>(base + ENGINE_TIME_MS);
    const bool still = held_still(block);
    const auto [dx, dy] = take_delta(uintptr_t(block), now_ms, still);
    if (!still) zoom_bits.store(rd<uint32_t>(block + 0x30), std::memory_order_relaxed);
    if (dx == 0 && dy == 0) {
        // The mouse stopped, or is between two counts of a slow pan: its look
        // dies away as a stick's would, and the title's own turns of the camera
        // hold back until then. A pad's look above it stays.
        const uint64_t ago = saturating_sub(now_us(), mouse_turned_us.load(std::memory_order_relaxed));
        if (still || ago >= kFadeUs || !captured_now.load(std::memory_order_relaxed) || radial_wheel_active()) return;
        const float strength = 1.0f - float(ago) / float(kFadeUs);
        if (!(rd<float>(block + 0x8c) < strength)) return;
        wr<float>(block + 0x8c, strength);
        wr<uint32_t>(block + 0x90, now_ms);
        wr<uint8_t>(block + 0x94, 1);
        return;
    }
    mouse_turned_us.store(now_us(), std::memory_order_relaxed);
    float sens = std::bit_cast<float>(sens_bits.load(std::memory_order_relaxed));
    // `block` is the live LookInputBlock the look just filled; the engine
    // clock lies in the image's data.
    const auto zoom = [&](uint64_t at) {
        const float z = rd<float>(block + at);
        return std::isfinite(z) && z >= 0.02f && z <= 2.0f ? z : 1.0f;
    };
    const float sx = zoom(0x30), sy = zoom(0x34);
    if (sx < kScopeZoom) sens *= std::bit_cast<float>(scope_factor_bits.load(std::memory_order_relaxed));
    else if (aiming_now.load(std::memory_order_relaxed))
        sens *= std::bit_cast<float>(aim_factor_bits.load(std::memory_order_relaxed));
    // The title's axes: mouse right turns clockwise (heading down), mouse up (dy <
    // 0) raises the pitch.
    const float dh = -dx * sens * sx;
    const float dp = (invert_y.load(std::memory_order_relaxed) ? dy : -dy) * sens * sy;
    const float h = rd<float>(block), p = rd<float>(block + 4);
    wr<float>(block, std::isfinite(h) ? h + dh : dh);
    wr<float>(block + 4, std::isfinite(p) ? p + dp : dp);
    // As a pad's look would leave it: the input fresh, now.
    wr<float>(block + 0x8c, 1.0f);
    wr<uint32_t>(block + 0x90, now_ms);
    wr<uint8_t>(block + 0x94, 1);
}

void register_raw(HWND hwnd) {
    // The mouse (generic desktop page, usage 2), its messages to `hwnd`.
    const RAWINPUTDEVICE rid{0x01, 0x02, 0, hwnd};
    if (RegisterRawInputDevices(&rid, 1, sizeof rid) == 0)
        log(Level::Warn, kTarget,
            "mouse aiming: raw mouse input not registered error=" + os_error_text(GetLastError()));
    else
        log(Level::Info, kTarget, "mouse aiming: raw mouse input registered on the game window");
}

void raw_input(intptr_t lparam) {
    alignas(8) uint8_t buf[64] = {};
    UINT size = sizeof buf;
    const UINT read = GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, buf, &size, sizeof(RAWINPUTHEADER));
    if (read == UINT(-1) || read < sizeof(RAWINPUTHEADER)) return;
    const auto* raw = reinterpret_cast<const RAWINPUT*>(buf);
    if (raw->header.dwType != RIM_TYPEMOUSE) return;
    const RAWMOUSE& mouse = raw->data.mouse;
    // Relative motion only (a tablet's absolute positions are left out).
    if ((mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0 && (mouse.lLastX != 0 || mouse.lLastY != 0)) {
        raw_at_us.store(now_us(), std::memory_order_relaxed);
        raw_dx.fetch_add(mouse.lLastX, std::memory_order_relaxed);
        raw_dy.fetch_add(mouse.lLastY, std::memory_order_relaxed);
    }
}

// Whether a HUD component of `hash` shows, in the HUD manager's sorted
// table (`entries`, `count` 16-byte entries), as the title's 0x1452295a0
// judges it.
bool hud_comp_visible(uintptr_t base, uint64_t entries, size_t count, uint32_t hash) {
    size_t lo = 0, hi = count;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const uint64_t entry = entries + mid * 16;
        const uint32_t entry_hash = rd<uint32_t>(entry);
        if (entry_hash < hash) lo = mid + 1;
        else if (entry_hash > hash) hi = mid;
        else {
            const uint64_t comp = rd<uint64_t>(entry + 8);
            if (!ptr_ok(comp)) return false;
            const uint64_t vtbl = rd<uint64_t>(comp);
            if (!ptr_ok(vtbl) || rd<uint64_t>(vtbl + 0x28) != uint64_t(base + HUD_STD_STATE_VFN)) return false;
            if (rd<uint8_t>(comp + 0x3a) != 2 || rd<uint16_t>(comp + 0x38) != 0) return false;
            const uint32_t vis = rd<uint32_t>(comp + 0x34);
            return (vis & 2) != 0 || (vis & 1) == 0;
        }
    }
    return false;
}

// The HUD manager's table: (entries, count), where it reads.
std::optional<std::pair<uint64_t, size_t>> hud_table(uintptr_t base) {
    const uint64_t mgr = rd<uint64_t>(base + UI_HUD_MGR);
    if (!ptr_ok(mgr)) return std::nullopt;
    const uint64_t entries = rd<uint64_t>(mgr + 0x20);
    const size_t count = rd<uint16_t>(mgr + 0x28);
    if (count >= 1 && count <= 4096 && ptr_ok(entries)) return std::pair(entries, count);
    return std::nullopt;
}

// ---- The map and the menus (map and fwui hooks) ----

constexpr uintptr_t MAP_MGR = 0x074fc260;
constexpr uintptr_t MAP_INPUT_HANDLER_VTABLE = 0x061bae50;
constexpr uintptr_t MAP_UPDATE_ENTRY = 0x02322ea0;
constexpr uint8_t MAP_UPDATE_PROLOGUE[8] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54};
constexpr uintptr_t MAP_BIND_INPUT = 0x02323df0;
constexpr uint8_t MAP_BIND_PROLOGUE[7] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x40};
constexpr uintptr_t MAP_UNBIND_INPUT = 0x02322a20;
constexpr uint8_t MAP_UNBIND_PROLOGUE[5] = {0x56, 0x48, 0x83, 0xec, 0x20};
constexpr uint8_t MAP_UNBIND_CHECK[10] = {0x56, 0x48, 0x83, 0xec, 0x20, 0x48, 0x83, 0x79, 0x48, 0x00};
constexpr uintptr_t MAP_DTOR_ENTRY = 0x02322dc0;
constexpr uint8_t MAP_DTOR_PROLOGUE[6] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x28};
constexpr uintptr_t MAP_GET_CAM_SITE = 0x02322ec3;
constexpr uintptr_t MAP_GET_CAM_TARGET = 0x02324020;
constexpr uintptr_t MAP_CENTER_CURSOR_SITE = 0x02323392;
constexpr uintptr_t MAP_ADD_TARGET_DELTA = 0x022daac0;
constexpr uint8_t MAP_ADD_TARGET_DELTA_PROLOGUE[5] = {0x56, 0x48, 0x83, 0xec, 0x60};
constexpr uintptr_t MAP_ZOOM_STEP_PIVOT = 0x022daf20;
constexpr uint8_t MAP_ZOOM_STEP_PIVOT_PROLOGUE[12] = {0x48, 0x83, 0xec, 0x28, 0x48, 0x83,
                                                      0xb9, 0xc0, 0x01, 0x00, 0x00, 0x00};
constexpr uintptr_t MAP_SCREEN_NORM_TO_WORLD = 0x022da8c0;
constexpr uint8_t MAP_SCREEN_NORM_TO_WORLD_PROLOGUE[8] = {0x56, 0x48, 0x83, 0xec, 0x30, 0x48, 0x89, 0xce};
constexpr uintptr_t MAP_SET_INTERIOR_MODE = 0x022da980;
constexpr uint8_t MAP_SET_INTERIOR_MODE_PROLOGUE[8] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48};
constexpr uintptr_t MAP_ON_DRAG_POST = 0x022c9be0;
constexpr uint8_t MAP_ON_DRAG_POST_PROLOGUE[8] = {0x56, 0x48, 0x83, 0xec, 0x40, 0xc4, 0xe2, 0x79};
constexpr uintptr_t MAP_SET_CURSOR_NORM = 0x023246d0;
constexpr uint8_t MAP_SET_CURSOR_NORM_PROLOGUE[8] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x50, 0xc5};
constexpr uintptr_t MAP_INIT_CURSOR = 0x02324060;
constexpr uint8_t MAP_INIT_CURSOR_PROLOGUE[8] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x48, 0x48, 0x89};
constexpr uintptr_t MAP_SET_CURSOR_ACTIVE = 0x023240c0;
constexpr uint8_t MAP_SET_CURSOR_ACTIVE_PROLOGUE[8] = {0x48, 0x81, 0xc1, 0x59, 0x01, 0x00, 0x00, 0x45};
constexpr uintptr_t MAP_MARK_PANNED = 0x02324120;
constexpr uint8_t MAP_MARK_PANNED_PROLOGUE[8] = {0x38, 0x91, 0x5b, 0x01, 0x00, 0x00, 0x75, 0x01};
constexpr uintptr_t MAP_MGR_RESET_IDLE = 0x022ddfc0;
constexpr uint8_t MAP_MGR_RESET_IDLE_PROLOGUE[8] = {0xc7, 0x81, 0xb8, 0x04, 0x00, 0x00, 0x00, 0x00};
// The map counts as open this long after its handler last updated.
constexpr uint64_t kMapUpdateStaleUs = 250000;
// Map drag: default 2.5, at which the map follows the cursor 1:1.
constexpr float kMapDragSens = 2.5f;

constexpr uintptr_t UI_SCREENS_LOOP = 0x022bf310;
constexpr uint8_t UI_SCREENS_LOOP_PROLOGUE[7] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20};
constexpr uintptr_t FWUI_GET_BOUNDS = 0x0108abf0;
constexpr uint8_t FWUI_GET_BOUNDS_PROLOGUE[8] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x40, 0x48};
constexpr uintptr_t FWUI_IS_FOCUSABLE_1 = 0x0232f250;
constexpr uint8_t FWUI_IS_FOCUSABLE_1_PROLOGUE[8] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48, 0x8d};
constexpr uintptr_t FWUI_IS_FOCUSABLE_2 = 0x02a295f0;
constexpr uint8_t FWUI_IS_FOCUSABLE_2_PROLOGUE[8] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48, 0x8d};
constexpr uintptr_t FWUI_DYN_LIST_WIDGET = 0x008e84e0;
constexpr uint8_t FWUI_DYN_LIST_WIDGET_PROLOGUE[8] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48, 0x8d};
constexpr uintptr_t FWUI_LIST_ITEM_ID0 = 0x02a2bc50;
constexpr uint8_t FWUI_LIST_ITEM_ID0_PROLOGUE[8] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x89, 0xd6};
constexpr uintptr_t FWUI_CTRL_PROCESS_FOCUS = 0x0232e580;
constexpr uint8_t FWUI_CTRL_PROCESS_FOCUS_PROLOGUE[8] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57};
constexpr uintptr_t FWUI_CTRL_SET_TARGET = 0x0232f300;
constexpr uint8_t FWUI_CTRL_SET_TARGET_PROLOGUE[8] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54};
constexpr uintptr_t FWUI_MGR_PROCESS_FOCUS = 0x02a28670;
constexpr uint8_t FWUI_MGR_PROCESS_FOCUS_PROLOGUE[8] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53};
constexpr uintptr_t FWUI_MGR_SET_TARGET = 0x02a28820;
constexpr uint8_t FWUI_MGR_SET_TARGET_PROLOGUE[8] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57};

std::atomic<uintptr_t> map_cam_after{0};
std::atomic<uintptr_t> live_map_handler{0};
std::atomic<uintptr_t> live_map_cam{0};
std::atomic<uint64_t> last_map_update_us{0};
std::atomic<bool> map_hooked{false};
std::atomic<bool> map_zoom{false};
std::atomic<bool> map_helpers_ok{false};
std::atomic<bool> map_raycast_ok{false};
std::atomic<bool> logged_map{false};
// The menus' and the map's mouse is on (MenuMouse, its hooks tried).
std::atomic<bool> menus_on{false};

// Active get_map_cam calls from the map's update on this thread: the real
// return.
thread_local std::vector<uint64_t> map_cam_calls;

bool image_same(uintptr_t base, uintptr_t rva, const uint8_t* bytes, size_t n) {
    return std::memcmp(reinterpret_cast<const void*>(base + rva), bytes, n) == 0;
}

struct alignas(16) Vec4 {
    float v[4] = {0, 0, 0, 0};
};

struct HitTarget {
    uint64_t widget;
    int32_t slot_idx = -1, sub_idx = -1, item_id0 = -1, item_id1 = -1;
};

std::optional<uint64_t> widget_from_holder(uint64_t holder) {
    if (!ptr_ok(holder)) return std::nullopt;
    // A widget holder (0x14530dc70 reads +0x10).
    const uint64_t w = rd<uint64_t>(holder + 0x10);
    if (ptr_ok(w)) return w;
    return std::nullopt;
}

bool widget_visible(uint64_t w) {
    if (!ptr_ok(w)) return false;
    // An fwuiWidget; as 0x14530e200 reads its visibility.
    return ptr_ok(rd<uint64_t>(w)) && (rd<uint32_t>(w + 0x148) & 0x400) == 0 && rd<uint8_t>(w + 0x153) == 1 &&
           rd<uint8_t>(w + 0x155) == 1;
}

bool map_handler_bound(uintptr_t base, uint64_t handler) {
    if (base == 0 || !ptr_ok(handler)) return false;
    // The handler's vtable, its behaviour active (+0x3c) and its input
    // bound (+0x48).
    return rd<uint64_t>(handler) == uint64_t(base + MAP_INPUT_HANDLER_VTABLE) && rd<uint8_t>(handler + 0x3c) != 0 &&
           ptr_ok(rd<uint64_t>(handler + 0x48));
}

bool map_active_at(uintptr_t base, uint64_t handler, uint64_t cam, bool recent) {
    if (!recent || !map_handler_bound(base, handler)) return false;
    if (!(ptr_ok(cam) && (cam & 0x0f) == 0)) {
        const auto c = widget_from_holder(rd<uint64_t>(handler + 0x30));
        if (!c) return false;
        cam = *c;
    }
    return widget_visible(cam) && ptr_ok(rd<uint64_t>(cam + 0x1c0));
}

// The title's map is open and updating.
bool map_active() {
    const uintptr_t base = base_at.load(std::memory_order_acquire);
    if (base == 0 || !map_hooked.load(std::memory_order_relaxed)) return false;
    const uint64_t last = last_map_update_us.load(std::memory_order_acquire);
    const bool recent = last != 0 && saturating_sub(now_us(), last) <= kMapUpdateStaleUs;
    return map_active_at(base, live_map_handler.load(std::memory_order_acquire),
                         live_map_cam.load(std::memory_order_acquire), recent);
}

void forget_map() {
    live_map_handler.store(0, std::memory_order_release);
    live_map_cam.store(0, std::memory_order_release);
    last_map_update_us.store(0, std::memory_order_release);
    menu_mouse::set_map_cursor_active(false);
}

void map_update_entered(Regs* regs) {
    const uint64_t handler = regs->rcx;
    const uintptr_t base = base_at.load(std::memory_order_acquire);
    if (base == 0 || !ptr_ok(handler) || rd<uint64_t>(handler) != uint64_t(base + MAP_INPUT_HANDLER_VTABLE)) return;
    if (map_handler_bound(base, handler)) {
        live_map_handler.store(uintptr_t(handler), std::memory_order_release);
        last_map_update_us.store(std::max<uint64_t>(now_us(), 1), std::memory_order_release);
    } else if (live_map_handler.load(std::memory_order_relaxed) == uintptr_t(handler)) {
        forget_map();
    }
}

void map_bind_entered(Regs* regs) {
    const uint64_t handler = regs->rcx;
    const uintptr_t base = base_at.load(std::memory_order_acquire);
    if (!map_handler_bound(base, handler)) return;
    live_map_handler.store(uintptr_t(handler), std::memory_order_release);
    last_map_update_us.store(std::max<uint64_t>(now_us(), 1), std::memory_order_release);
    if (const auto cam = widget_from_holder(rd<uint64_t>(handler + 0x30)); cam && (*cam & 0x0f) == 0)
        live_map_cam.store(uintptr_t(*cam), std::memory_order_release);
}

void map_unbound(Regs* regs) {
    const uintptr_t handler = uintptr_t(regs->rcx);
    if (handler != 0 && live_map_handler.load(std::memory_order_acquire) == handler) forget_map();
}

// The map re-centres its cursor (call MAP_SET_CURSOR_NORM at 0x142323392):
// to the mouse's, while the mouse has the map.
void map_center_cursor_before(Regs* regs) {
    if (ui_mode() != UiMode::Map || !menu_mouse::map_cursor_active()) return;
    const uintptr_t base = base_at.load(std::memory_order_acquire);
    if (base == 0 || !ptr_ok(regs->rcx) || !ptr_ok(regs->rdx)) return;
    // rdx: the call's cursor buffer ([f32; 4] on its stack).
    const std::array<float, 2> norm = menu_mouse::cursor_norm();
    std::memcpy(reinterpret_cast<void*>(regs->rdx), norm.data(), 8);
    if (map_helpers_ok.load(std::memory_order_relaxed) && rd<uint8_t>(regs->rcx + 0x159) == 0)
        fn<void (*)(uint64_t, uint8_t)>(base + MAP_SET_CURSOR_ACTIVE)(regs->rcx, 1);
}

void map_get_cam_before(Regs* regs) {
    map_cam_calls.push_back(regs->ret);
    regs->ret = map_cam_after.load(std::memory_order_relaxed);
}

void ensure_map_cursor(uintptr_t base, uint64_t handler) {
    if (!map_helpers_ok.load(std::memory_order_relaxed)) return;
    // A live handler on the map's thread; as 0x1423237a6 starts its cursor.
    if (rd<uint8_t>(handler + 0x159) == 0) {
        fn<void (*)(uint64_t)>(base + MAP_INIT_CURSOR)(handler);
        fn<void (*)(uint64_t, uint8_t)>(base + MAP_SET_CURSOR_ACTIVE)(handler, 1);
    }
}

void after_pan_or_zoom(uintptr_t base, uint64_t handler, uint64_t cam) {
    if (!map_helpers_ok.load(std::memory_order_relaxed)) return;
    wr<uint8_t>(cam + 0x48b, 2);
    fn<void (*)(uint64_t)>(base + MAP_ON_DRAG_POST)(cam);
    const uint64_t mgr = rd<uint64_t>(base + MAP_MGR);
    if (ptr_ok(mgr)) fn<void (*)(uint64_t)>(base + MAP_MGR_RESET_IDLE)(mgr);
    fn<void (*)(uint64_t, uint8_t)>(base + MAP_MARK_PANNED)(handler, 1);
}

void cancel_pan_lerp(uint64_t cam) {
    if (rd<uint32_t>(cam + 0x350) != 0) {
        wr<uint32_t>(cam + 0x350, 0);
        wr<uint32_t>(cam + 0x478, 0);
    }
}

// A drag as the world's motion under the cursor: both cursor points cast
// onto the map's plane.
std::optional<std::array<float, 2>> drag_world_delta(uintptr_t base, uint64_t cam, const menu_mouse::DragStep& step) {
    if (!map_raycast_ok.load(std::memory_order_relaxed) ||
        (step.prev_norm[0] == step.cur_norm[0] && step.prev_norm[1] == step.cur_norm[1]))
        return std::nullopt;
    const auto safe = [](const float* p) { return p[0] >= 0.02f && p[0] <= 0.98f && p[1] >= 0.12f && p[1] <= 0.98f; };
    float a[2], b[2];
    if (safe(step.prev_norm) && safe(step.cur_norm)) {
        a[0] = step.prev_norm[0], a[1] = step.prev_norm[1];
        b[0] = step.cur_norm[0], b[1] = step.cur_norm[1];
    } else {
        const float dx = std::clamp(step.cur_norm[0] - step.prev_norm[0], -0.8f, 0.8f);
        const float dy = std::clamp(step.cur_norm[1] - step.prev_norm[1], -0.7f, 0.7f);
        a[0] = 0.5f - 0.5f * dx, a[1] = 0.5f - 0.5f * dy;
        b[0] = 0.5f + 0.5f * dx, b[1] = 0.5f + 0.5f * dy;
    }
    const uint64_t viewport = rd<uint64_t>(cam + 0x1c0);
    const float plane = rd<float>(cam + 0x308);
    if (!ptr_ok(viewport) || !std::isfinite(plane)) return std::nullopt;
    const auto to_world = fn<uint8_t (*)(uint64_t, const float*, float, float*)>(base + MAP_SCREEN_NORM_TO_WORLD);
    Vec4 pa, pb, wa, wb;
    pa.v[0] = a[0], pa.v[1] = a[1];
    pb.v[0] = b[0], pb.v[1] = b[1];
    for (int i = 0; i < 4; ++i) wa.v[i] = wb.v[i] = NAN;
    if (to_world(viewport, pa.v, plane, wa.v) == 0 || to_world(viewport, pb.v, plane, wb.v) == 0) return std::nullopt;
    const float k = kMapDragSens / 2.5f;
    const float dx = (wa.v[0] - wb.v[0]) * k, dy = (wa.v[1] - wb.v[1]) * k;
    if (std::isfinite(dx) && std::isfinite(dy) && (dx != 0.0f || dy != 0.0f) && std::hypot(dx, dy) <= 8000.0f)
        return std::array<float, 2>{dx, dy};
    return std::nullopt;
}

// Without the cast: pixels rotated by the map's heading over its zoom.
std::array<float, 2> drag_pixels_delta(int32_t dx, int32_t dy, float heading_deg, float zoom) {
    const float u = -float(dx), v = float(dy);
    zoom = std::isfinite(zoom) && zoom > 0.05f ? zoom : 1.0f;
    float s = 0.0f, c = 1.0f;
    if (std::isfinite(heading_deg)) {
        const float r = heading_deg * (3.14159265358979323846f / 180.0f);
        s = std::sin(r), c = std::cos(r);
    }
    const float k = kMapDragSens / zoom;
    return {(u * c + v * s) * k, (v * c - u * s) * k};
}

void map_cam_returned(uint64_t rax, uint64_t* slot) {
    if (map_cam_calls.empty()) std::abort();
    *slot = map_cam_calls.back();
    map_cam_calls.pop_back();
    const uintptr_t base = base_at.load(std::memory_order_acquire);
    const uint64_t handler = live_map_handler.load(std::memory_order_acquire);
    const uint64_t cam = rax;
    if (base == 0 || !ptr_ok(cam) || (cam & 0x0f) != 0 || !map_active_at(base, handler, cam, true)) {
        menu_mouse::take_drag();
        menu_mouse::take_zoom_wheel();
        return;
    }
    live_map_cam.store(uintptr_t(cam), std::memory_order_release);
    last_map_update_us.store(std::max<uint64_t>(now_us(), 1), std::memory_order_release);
    if (!logged_map.exchange(true, std::memory_order_relaxed))
        log(Level::Info, kTarget, "menu mouse: the map is open, its cursor follows the mouse");
    if (ui_mode() != UiMode::Map) {
        menu_mouse::take_drag();
        menu_mouse::take_zoom_wheel();
        return;
    }
    // Opening: what is queued waits.
    if (rd<uint32_t>(cam + 0x450) != 0) return;
    const std::optional<menu_mouse::DragStep> drag = menu_mouse::take_drag();
    const int32_t wheel = menu_mouse::take_zoom_wheel();
    const bool follow = menu_mouse::map_cursor_active();
    if (!follow && !drag && wheel == 0) return;
    // Handler and camera live on this, the map's, thread; every function
    // called had its prologue checked at install.
    const auto set_active = fn<void (*)(uint64_t, uint8_t)>(base + MAP_SET_CURSOR_ACTIVE);
    if (follow && map_helpers_ok.load(std::memory_order_relaxed)) {
        ensure_map_cursor(base, handler);
        // Not locked onto a blip or pulled toward one while the mouse points.
        wr<uint8_t>(cam + 0x48b, 2);
        const std::array<float, 2> norm = menu_mouse::cursor_norm();
        fn<void (*)(uint64_t, const float*)>(base + MAP_SET_CURSOR_NORM)(handler, norm.data());
        set_active(handler, 1);
    }
    if (drag) {
        ensure_map_cursor(base, handler);
        cancel_pan_lerp(cam);
        std::array<float, 2> delta;
        if (const auto world = drag_world_delta(base, cam, *drag)) delta = *world;
        else delta = drag_pixels_delta(drag->dx_px, drag->dy_px, rd<float>(cam + 0x238), rd<float>(cam + 0x314));
        if (std::isfinite(delta[0]) && std::isfinite(delta[1]) && (delta[0] != 0.0f || delta[1] != 0.0f)) {
            Vec4 d;
            d.v[0] = delta[0], d.v[1] = delta[1];
            fn<uint8_t (*)(uint64_t, const float*)>(base + MAP_ADD_TARGET_DELTA)(cam, d.v);
            after_pan_or_zoom(base, handler, cam);
        }
    }
    if (wheel != 0 && map_zoom.load(std::memory_order_relaxed)) {
        ensure_map_cursor(base, handler);
        cancel_pan_lerp(cam);
        if (rd<uint8_t>(cam + 0x3cc) != 0) {
            // An interior's map: out of it on a wheel down (unless the title
            // locks it).
            const uint64_t mgr = rd<uint64_t>(base + MAP_MGR);
            const bool locked = ptr_ok(mgr) && rd<uint8_t>(mgr + 0x486) != 0;
            if (wheel < 0 && !locked && map_helpers_ok.load(std::memory_order_relaxed)) {
                fn<void (*)(uint64_t, uint8_t, uint8_t)>(base + MAP_SET_INTERIOR_MODE)(cam, 0, 1);
                set_active(handler, 1);
                after_pan_or_zoom(base, handler, cam);
            }
        } else {
            const float factor = std::pow(1.24f, std::clamp(float(wheel) / 120.0f, -12.0f, 12.0f));
            if (std::isfinite(factor) && factor > 0.0f) {
                const std::array<float, 2> c = menu_mouse::cursor_norm();
                Vec4 pivot;
                pivot.v[0] = c[0], pivot.v[1] = c[1];
                fn<uint8_t (*)(uint64_t, float, const float*)>(base + MAP_ZOOM_STEP_PIVOT)(cam, factor, pivot.v);
                after_pan_or_zoom(base, handler, cam);
            }
        }
    }
}

bool focus_input_active(uint64_t node) {
    // As 0x14232f2f0.
    if (!ptr_ok(node)) return false;
    const uint64_t p = rd<uint64_t>(node + 0x48);
    return ptr_ok(p) && rd<uint8_t>(p + 0x20) != 0;
}

uint64_t top_root_widget(uint64_t w) {
    for (int i = 0; i < 16; ++i) {
        // The parent at +0x70.
        const uint64_t parent = rd<uint64_t>(w + 0x70);
        if (!ptr_ok(parent) || parent == w) break;
        w = parent;
    }
    return w;
}

std::optional<std::array<float, 4>> widget_bounds(uintptr_t base, uint64_t w) {
    Vec4 rect;
    fn<void (*)(uint64_t, float*)>(base + FWUI_GET_BOUNDS)(w, rect.v);
    for (const float v : rect.v)
        if (!std::isfinite(v)) return std::nullopt;
    if (rect.v[2] > 1e-4f && rect.v[3] > 1e-4f) return std::array<float, 4>{rect.v[0], rect.v[1], rect.v[2], rect.v[3]};
    return std::nullopt;
}

// The area of `rect` (x, y, w, h) if it holds the point.
std::optional<float> rect_area_at(const std::array<float, 4>& rect, float px, float py) {
    const auto [x, y, w, h] = rect;
    constexpr float EPS = 0.001f;
    if (w > 0.0f && h > 0.0f && px >= x - EPS && px <= x + w + EPS && py >= y - EPS && py <= y + h + EPS) return w * h;
    return std::nullopt;
}

// A focus controller's (`mgr` false) or a focus manager's widget, or an
// item of a list.
struct Hover {
    bool list_item;
    bool mgr;
    uint64_t root;
    uint64_t widget;  // the widget, or the list's widget
    uint64_t list;
    int32_t id0;
};

// The smallest under the cursor wins.
void consider(std::optional<std::pair<float, Hover>>& best, float area, const Hover& hover) {
    if (area > 0.0f && (!best || area < best->first)) best = std::pair(area, hover);
}

// Whether `row` lies in `list`'s own rectangle, two pixels past it at most: a
// row the list's edge cuts would scroll the list, the next row come under a
// pointer that lies still, and the list go back.
bool whole_in(const std::array<float, 4>& row, const std::optional<std::array<float, 4>>& list) {
    if (!list) return true;
    constexpr float SLACK = 2.0f;
    const auto [x, y, w, h] = row;
    const auto [lx, ly, lw, lh] = *list;
    return x >= lx - SLACK && y >= ly - SLACK && x + w <= lx + lw + SLACK && y + h <= ly + lh + SLACK;
}

// Whether a list's row has the part that lights up when it is chosen (a
// heading has none, and choosing one would throw the choice to the top).
constexpr uintptr_t ROW_HIGHLIGHT_VTABLE = 0x061a0f90;
bool row_lights_up(uintptr_t base, uint64_t row) {
    if (!ptr_ok(row)) return false;
    const int32_t count = rd<int32_t>(row + 0x16c);
    const uint64_t children = rd<uint64_t>(row + 0x170);
    if (count < 1 || count > 64 || !ptr_ok(children)) return false;
    for (int32_t i = 0; i < count; ++i) {
        const uint64_t child = rd<uint64_t>(children + uint64_t(i) * 8);
        if (ptr_ok(child) && rd<uint64_t>(child) == uint64_t(base + ROW_HIGHLIGHT_VTABLE)) return true;
    }
    return false;
}

// `list` the rectangle of the list's widget.
std::optional<std::pair<int32_t, float>> hovered_list_item(uintptr_t base, uint64_t root, float px, float py, size_t depth,
                                                           const std::optional<std::array<float, 4>>& list) {
    if (depth > 5 || !widget_visible(root)) return std::nullopt;
    const int32_t count = rd<int32_t>(root + 0x16c);
    const uint64_t children = rd<uint64_t>(root + 0x170);
    if (count < 1 || count > 512 || !ptr_ok(children)) return std::nullopt;
    const auto dyn_list = fn<uint64_t (*)(uint64_t)>(base + FWUI_DYN_LIST_WIDGET);
    const auto item_id0 = fn<int32_t (*)(uint64_t, int32_t)>(base + FWUI_LIST_ITEM_ID0);
    const bool is_list = dyn_list(root) != 0;
    // Rows that do not light up are left out where others do.
    bool lights = false;
    for (int32_t i = 0; is_list && !lights && i < count; ++i) {
        const uint64_t child = rd<uint64_t>(children + uint64_t(i) * 8);
        lights = widget_visible(child) && row_lights_up(base, child);
    }
    std::optional<std::pair<int32_t, float>> best;
    for (int32_t i = 0; i < count; ++i) {
        const uint64_t child = rd<uint64_t>(children + uint64_t(i) * 8);
        if (!widget_visible(child)) continue;
        if (const auto inner = hovered_list_item(base, child, px, py, depth + 1, list);
            inner && (!best || inner->second < best->second))
            best = inner;
        if (is_list && (!lights || row_lights_up(base, child))) {
            if (const auto bounds = widget_bounds(base, child); bounds && whole_in(*bounds, list)) {
                if (const auto area = rect_area_at(*bounds, px, py); area && (!best || *area < best->second)) {
                    const int32_t id = item_id0(root, i);
                    if (id != -1) best = std::pair(id, *area);
                }
            }
        }
    }
    return best;
}

// Walks a focus controller's (`mgr` false) or a sibling focus manager's
// tree for what is under the cursor; their layouts differ by a few offsets.
void walk_focus(uintptr_t base, bool mgr, uint64_t root, uint64_t node, float px, float py, size_t depth,
                std::optional<std::pair<float, Hover>>& best) {
    const uint64_t children_at = mgr ? 0x58 : 0x60, count_at = mgr ? 0x60 : 0x68, list_at = mgr ? 0x198 : 0x1a8;
    const auto focusable = fn<uint8_t (*)(uint64_t)>(base + (mgr ? FWUI_IS_FOCUSABLE_2 : FWUI_IS_FOCUSABLE_1));
    if (depth > 6 || !focus_input_active(node)) return;
    const size_t count = rd<uint16_t>(node + count_at);
    const uint64_t children = rd<uint64_t>(node + children_at);
    if (count >= 1 && count <= 256 && ptr_ok(children)) {
        for (size_t i = 0; i < count; ++i) {
            const uint64_t child = rd<uint64_t>(children + i * 8);
            if (!focus_input_active(child)) continue;
            const auto w = widget_from_holder(rd<uint64_t>(child + 0x30));
            if (!w || !widget_visible(*w)) continue;
            const uint16_t sub = rd<uint16_t>(child + count_at);
            if (sub > 0) walk_focus(base, mgr, root, child, px, py, depth + 1, best);
            if (focusable(child) == 0) continue;
            if (rd<uint32_t>(child + list_at) != 0) {
                if (const auto item = hovered_list_item(base, *w, px, py, 0, widget_bounds(base, *w)))
                    consider(best, item->second, Hover{true, mgr, root, *w, child, item->first});
            } else if (sub == 0) {
                if (const auto bounds = widget_bounds(base, *w))
                    if (const auto area = rect_area_at(*bounds, px, py))
                        consider(best, *area, Hover{false, mgr, root, *w, 0, 0});
            }
        }
    } else if (rd<uint32_t>(node + list_at) != 0 && focusable(node) != 0) {
        if (const auto w = widget_from_holder(rd<uint64_t>(node + 0x30)))
            if (const auto item = hovered_list_item(base, *w, px, py, 0, widget_bounds(base, *w)))
                consider(best, item->second, Hover{true, mgr, root, *w, node, item->first});
    }
}

// The title's screens take their focus (0x1422bf310, ecx the count, rdx the
// screens): first, what the cursor moved onto is selected.
void ui_screens_before(Regs* regs) {
    if (ui_mode() != UiMode::Menu) return;
    const auto hover = menu_mouse::take_hover_if_moved();
    if (!hover) return;
    const auto [nx, ny] = *hover;
    const uintptr_t base = base_at.load(std::memory_order_acquire);
    const size_t count = uint32_t(regs->rcx);
    const uint64_t screens = regs->rdx;
    if (base == 0 || count < 1 || count > 64 || !ptr_ok(screens)) return;
    // The screens' live focus objects, checked as read; every function
    // called had its prologue checked at install.
    std::optional<std::pair<float, Hover>> best;
    for (size_t i = 0; i < count; ++i) {
        const uint64_t wrapper = rd<uint64_t>(screens + i * 8);
        if (!ptr_ok(wrapper)) continue;
        const uint8_t kind = rd<uint8_t>(wrapper + 8);
        const uint64_t obj = rd<uint64_t>(wrapper);
        if (kind > 1 || !focus_input_active(obj)) continue;
        const auto root_w = widget_from_holder(rd<uint64_t>(obj + 0x30));
        if (!root_w || !widget_visible(*root_w)) continue;
        float px = nx, py = ny;
        if (const auto r = widget_bounds(base, top_root_widget(*root_w))) {
            px = (*r)[0] + nx * (*r)[2];
            py = (*r)[1] + ny * (*r)[3];
        }
        walk_focus(base, kind == 1, obj, obj, px, py, 0, best);
    }
    if (!best) return;
    const Hover& h = best->second;
    const auto set_target = [&](bool mgr, uint64_t root, uint64_t widget) {
        const HitTarget target{widget};
        fn<void (*)(uint64_t, const HitTarget*, uint32_t)>(base + (mgr ? FWUI_MGR_SET_TARGET : FWUI_CTRL_SET_TARGET))(
            root, &target, mgr ? 2 : 3);
    };
    if (!h.list_item) {
        set_target(h.mgr, h.root, h.widget);
        return;
    }
    if (h.list != h.root) set_target(h.mgr, h.root, h.widget);
    const uint64_t current = h.mgr ? 0x190 : 0x19c, wanted = h.mgr ? 0x178 : 0x180;
    if (rd<int32_t>(h.list + current) != h.id0) {
        wr<uint32_t>(h.list + wanted, uint32_t(h.id0));
        wr<uint32_t>(h.list + wanted + 4, UINT32_MAX);
        fn<void (*)(uint64_t, uint32_t, uint8_t)>(base + (h.mgr ? FWUI_MGR_PROCESS_FOCUS : FWUI_CTRL_PROCESS_FOCUS))(
            h.list, h.mgr ? 2 : 3, 1);
    }
}

using Before = void (*)(Regs*);

// 0, or the error's text.
std::optional<std::string> hook_entry(uintptr_t entry, const uint8_t* prologue, size_t len, Before before) {
    vicious_loader_error_t e{};
    if (vicious_loader_hook_entry(entry, prologue, len, uintptr_t(before), &e) == 0) return std::nullopt;
    return error_text(e);
}
std::optional<std::string> redirect_call(uintptr_t site, uintptr_t target, Before before) {
    vicious_loader_error_t e{};
    if (vicious_loader_redirect_call(site, target, uintptr_t(before), &e) == 0) return std::nullopt;
    return error_text(e);
}
std::optional<uintptr_t> after_stub(void (*after)(uint64_t, uint64_t*), std::string& error) {
    vicious_loader_error_t e{};
    uintptr_t stub = 0;
    if (vicious_loader_hook_after_stub(uintptr_t(after), &stub, &e) == 0) return stub;
    error = error_text(e);
    return std::nullopt;
}

// The map's and the menus' hooks, after the look's. The image of kBuild
// before the title runs; each entry's prologue (or call site's target) is
// compared first.
void install_menus(uintptr_t base) {
    menus_on.store(true, std::memory_order_release);
    const auto same = [&](uintptr_t rva, const auto& bytes) { return image_same(base, rva, bytes, sizeof bytes); };
    if (const auto e = hook_entry(base + MAP_UPDATE_ENTRY, MAP_UPDATE_PROLOGUE, sizeof MAP_UPDATE_PROLOGUE,
                                  &map_update_entered)) {
        log(Level::Warn, kTarget, "menu mouse: no map (its update is not the code expected: " + *e + ")");
    } else {
        std::optional<std::string> failed =
            hook_entry(base + MAP_BIND_INPUT, MAP_BIND_PROLOGUE, sizeof MAP_BIND_PROLOGUE, &map_bind_entered);
        const std::optional<std::string> unbind =
            same(MAP_UNBIND_INPUT, MAP_UNBIND_CHECK)
                ? hook_entry(base + MAP_UNBIND_INPUT, MAP_UNBIND_PROLOGUE, sizeof MAP_UNBIND_PROLOGUE, &map_unbound)
                : std::nullopt;
        const std::optional<std::string> dtor =
            hook_entry(base + MAP_DTOR_ENTRY, MAP_DTOR_PROLOGUE, sizeof MAP_DTOR_PROLOGUE, &map_unbound);
        if (!failed) failed = unbind;
        if (!failed) failed = dtor;
        if (failed)
            log(Level::Warn, kTarget,
                "menu mouse: a map hook is not in (" + *failed + "); the map may keep the mouse a moment longer");
        map_hooked.store(true, std::memory_order_release);
    }
    if (map_hooked.load(std::memory_order_relaxed) && same(MAP_ADD_TARGET_DELTA, MAP_ADD_TARGET_DELTA_PROLOGUE)) {
        std::string error;
        if (const auto stub = after_stub(&map_cam_returned, error)) {
            map_cam_after.store(*stub, std::memory_order_relaxed);
            if (const auto e = redirect_call(base + MAP_GET_CAM_SITE, base + MAP_GET_CAM_TARGET, &map_get_cam_before)) {
                log(Level::Warn, kTarget, "menu mouse: no map drag (its call is not the code expected: " + *e + ")");
            } else {
                map_zoom.store(same(MAP_ZOOM_STEP_PIVOT, MAP_ZOOM_STEP_PIVOT_PROLOGUE), std::memory_order_release);
                map_raycast_ok.store(same(MAP_SCREEN_NORM_TO_WORLD, MAP_SCREEN_NORM_TO_WORLD_PROLOGUE),
                                     std::memory_order_release);
                const bool helpers = same(MAP_SET_INTERIOR_MODE, MAP_SET_INTERIOR_MODE_PROLOGUE) &&
                                     same(MAP_ON_DRAG_POST, MAP_ON_DRAG_POST_PROLOGUE) &&
                                     same(MAP_SET_CURSOR_NORM, MAP_SET_CURSOR_NORM_PROLOGUE) &&
                                     same(MAP_INIT_CURSOR, MAP_INIT_CURSOR_PROLOGUE) &&
                                     same(MAP_SET_CURSOR_ACTIVE, MAP_SET_CURSOR_ACTIVE_PROLOGUE) &&
                                     same(MAP_MARK_PANNED, MAP_MARK_PANNED_PROLOGUE) &&
                                     same(MAP_MGR_RESET_IDLE, MAP_MGR_RESET_IDLE_PROLOGUE);
                map_helpers_ok.store(helpers, std::memory_order_release);
                if (helpers) {
                    if (const auto c = redirect_call(base + MAP_CENTER_CURSOR_SITE, base + MAP_SET_CURSOR_NORM,
                                                     &map_center_cursor_before))
                        log(Level::Warn, kTarget, "menu mouse: the map's cursor re-centring is not hooked (" + *c + ")");
                }
                log(Level::Info, kTarget,
                    std::string("menu mouse: map cursor, drag and wheel zoom hooked zoom=") +
                        (map_zoom_hooked() ? "true" : "false") +
                        " raycast=" + (map_raycast_ok.load(std::memory_order_relaxed) ? "true" : "false") +
                        " helpers=" + (helpers ? "true" : "false"));
            }
        } else {
            log(Level::Warn, kTarget, "menu mouse: no map drag (no return stub: " + error + ")");
        }
    }
    const bool fwui = same(FWUI_GET_BOUNDS, FWUI_GET_BOUNDS_PROLOGUE) &&
                      same(FWUI_IS_FOCUSABLE_1, FWUI_IS_FOCUSABLE_1_PROLOGUE) &&
                      same(FWUI_IS_FOCUSABLE_2, FWUI_IS_FOCUSABLE_2_PROLOGUE) &&
                      same(FWUI_DYN_LIST_WIDGET, FWUI_DYN_LIST_WIDGET_PROLOGUE) &&
                      same(FWUI_LIST_ITEM_ID0, FWUI_LIST_ITEM_ID0_PROLOGUE) &&
                      same(FWUI_CTRL_PROCESS_FOCUS, FWUI_CTRL_PROCESS_FOCUS_PROLOGUE) &&
                      same(FWUI_CTRL_SET_TARGET, FWUI_CTRL_SET_TARGET_PROLOGUE) &&
                      same(FWUI_MGR_PROCESS_FOCUS, FWUI_MGR_PROCESS_FOCUS_PROLOGUE) &&
                      same(FWUI_MGR_SET_TARGET, FWUI_MGR_SET_TARGET_PROLOGUE);
    if (!fwui) {
        log(Level::Warn, kTarget, "menu mouse: no hover-to-select (the menus' code is not as expected)");
    } else if (const auto e = hook_entry(base + UI_SCREENS_LOOP, UI_SCREENS_LOOP_PROLOGUE,
                                         sizeof UI_SCREENS_LOOP_PROLOGUE, &ui_screens_before)) {
        log(Level::Warn, kTarget, "menu mouse: no hover-to-select (" + *e + ")");
    } else {
        log(Level::Info, kTarget, "menu mouse: hover-to-select on the title's menus hooked");
    }
}

// ---- The driving camera's hold
//
// The follow camera calls its re-centring update every frame (at
// 0x1407c5ee1: call 0x140b69900; rcx the re-centring, dl a flag), which
// swings the camera back behind the vehicle. With a pad it waits for the
// right stick to rest; the mouse turns the look past the stick, so it would
// pull the camera straight back. In a vehicle the update's work is undone
// while the mouse turned the look in the last 1.5 s: the camera stays where
// the mouse left it, then swings back as the title's does.
// Undone: the heading and pitch it follows (pointers at +0xd8 and +0xe0) are
// read before it runs; after it, its outputs (the target at +0xe8, and
// +0xf0) are set to them and its springs (+0x48, +0x64, +0x80, +0x9c) rest
// there.
constexpr uintptr_t RECENTRE_SITE = 0x007c5ee1;
constexpr uintptr_t RECENTRE_UPDATE = 0x00b69900;
constexpr uint64_t kRecentreHoldUs = 1500000;

std::atomic<uintptr_t> recentre_after_at{0};
std::atomic<bool> recentre_said{false};
struct RecentreCall {
    uint64_t ret = 0, at = 0;
    float heading = 0, pitch = 0;
};
// Updates under way on this thread whose work is to be undone.
thread_local std::vector<RecentreCall> recentre_calls;

bool recentre_held() {
    const uint64_t turned = mouse_turned_us.load(std::memory_order_relaxed);
    return turned != 0 && saturating_sub(now_us(), turned) < kRecentreHoldUs;
}

void recentre_entered(Regs* regs) {
    const uint64_t at = regs->rcx;
    if ((regs->rdx & 0xff) != 0 || !ptr_ok(at) || !recentre_held() || seat() == Seat::None) return;
    const uint64_t heading_at = rd<uint64_t>(at + 0xd8), pitch_at = rd<uint64_t>(at + 0xe0);
    if (!ptr_ok(heading_at) || !ptr_ok(pitch_at)) return;
    const float heading = rd<float>(heading_at), pitch = rd<float>(pitch_at);
    if (!std::isfinite(heading) || !std::isfinite(pitch)) return;
    recentre_calls.push_back(RecentreCall{regs->ret, at, heading, pitch});
    regs->ret = recentre_after_at.load(std::memory_order_relaxed);
}

// A damped spring (0x1c bytes) at rest at `value`.
void spring_rest(uint64_t spring, float value) {
    wr<float>(spring, value);
    wr<float>(spring + 0x04, 0.0f);
    wr<float>(spring + 0x10, value);
    wr<float>(spring + 0x18, 1.0f);
}

void recentre_returned(uint64_t, uint64_t* slot) {
    if (recentre_calls.empty()) std::abort();
    const RecentreCall c = recentre_calls.back();
    recentre_calls.pop_back();
    *slot = c.ret;
    const float out[4] = {c.heading, c.pitch, 0.0f, 0.0f};
    const uint64_t target = rd<uint64_t>(c.at + 0xe8);
    if (ptr_ok(target)) std::memcpy(reinterpret_cast<void*>(target), out, sizeof out);
    std::memcpy(reinterpret_cast<void*>(c.at + 0xf0), out, sizeof out);
    spring_rest(c.at + 0x48, 0.0f);
    spring_rest(c.at + 0x64, 0.0f);
    spring_rest(c.at + 0x80, c.heading);
    spring_rest(c.at + 0x9c, c.pitch);
    wr<float>(c.at + 0x178, 0.0f);
    if (!recentre_said.exchange(true, std::memory_order_relaxed))
        log(Level::Info, kTarget, "driving camera: held where the mouse left it (first time this run)");
}

// The hold's call hook. The image of kBuild, before the title runs; the call
// site's target is compared first.
void install_recentre(uintptr_t base) {
    std::string error;
    const auto stub = after_stub(&recentre_returned, error);
    if (!stub) {
        log(Level::Warn, kTarget, "driving camera: no hold, its return stub was not made: " + error);
        return;
    }
    recentre_after_at.store(*stub, std::memory_order_relaxed);
    if (const auto e = redirect_call(base + RECENTRE_SITE, base + RECENTRE_UPDATE, &recentre_entered)) {
        log(Level::Warn, kTarget, "driving camera: no hold, the re-centring call is not the code expected: " + *e);
        return;
    }
    log(Level::Info, kTarget,
        "driving camera: in a vehicle the re-centring waits 1.5 s after the mouse turns the look at=" +
            hex(PREFERRED + RECENTRE_SITE));
}

// Installs the look hook: `base` the title's image, of kBuild; `aim` the
// file's settings (no sensitivity: the default). No title thread runs yet.
void install(uintptr_t base, const bindings::Aim& aim) {
    controls::install(base);
    actions::install(base, bindings::own_actions());
    if (bindings::seats()) whereabouts::install(base);
    const float sens = std::clamp(
        aim.sensitivity && std::isfinite(*aim.sensitivity) && *aim.sensitivity > 0.0f ? *aim.sensitivity : kDefaultSens,
        0.00005f, 0.05f);
    sens_bits.store(std::bit_cast<uint32_t>(sens), std::memory_order_relaxed);
    invert_y.store(aim.invert_y, std::memory_order_relaxed);
    aim_factor_bits.store(std::bit_cast<uint32_t>(aim.aim_factor), std::memory_order_relaxed);
    scope_factor_bits.store(std::bit_cast<uint32_t>(aim.scope_factor), std::memory_order_relaxed);
    smooth.store(aim.smooth, std::memory_order_relaxed);
    ahead.store(aim.ahead, std::memory_order_relaxed);
    std::string error;
    const auto stub = after_stub(&look_returned, error);
    if (!stub) {
        log(Level::Warn, kTarget, "mouse aiming: not in, its return stub was not made: " + error);
        return;
    }
    after_at.store(*stub, std::memory_order_relaxed);
    base_at.store(base, std::memory_order_release);
    if (const auto e = hook_entry(base + LOOK_PULL, LOOK_PULL_PROLOGUE, sizeof LOOK_PULL_PROLOGUE, &look_entered)) {
        base_at.store(0, std::memory_order_release);
        log(Level::Warn, kTarget, "mouse aiming: not in, the look's entry is not the code expected: " + *e);
        return;
    }
    log(Level::Info, kTarget,
        "mouse aiming: 1:1 through the title's look (released on its menus, the achievements' page and the weapon wheel) at=" +
            hex(PREFERRED + LOOK_PULL) + " sensitivity=" + debug_f64(double(sens)) +
            " invert_y=" + (aim.invert_y ? "true" : "false") + " aiming=" + debug_f64(aim.aim_factor) +
            " scope=" + debug_f64(aim.scope_factor) + " smoothing=" + (aim.smooth ? "true" : "false") + " ahead=" + (aim.ahead ? "true" : "false"));
    install_recentre(base);
    if (aim.menus) install_menus(base);
}

}  // namespace

// The look hook is in: the mouse aims 1:1.
bool installed() { return base_at.load(std::memory_order_acquire) != 0; }

// Whether the mouse is captured for the look now.
bool captured() { return captured_now.load(std::memory_order_relaxed); }

// Captures the mouse (`on`) for the look in `hwnd`, or lets it go: held in
// the client area while captured. Called every poll; the counts gathered
// while not captured are dropped.
void set_captured(void* hwnd_ptr, bool on) {
    const HWND hwnd = static_cast<HWND>(hwnd_ptr);
    // F2 frees the pointer; no capture or clip while it is free.
    on = on && vicious_gpu_hostdev_cursor_free() == 0;
    const bool was = captured_now.exchange(on, std::memory_order_relaxed);
    if (!on) {
        raw_dx.store(0, std::memory_order_relaxed);
        raw_dy.store(0, std::memory_order_relaxed);
        // Releases the clip.
        if (was) ClipCursor(nullptr);
        return;
    }
    RECT rect{};
    if (GetClientRect(hwnd, &rect) == 0) return;
    POINT tl{rect.left, rect.top}, br{rect.right, rect.bottom};
    if (ClientToScreen(hwnd, &tl) == 0 || ClientToScreen(hwnd, &br) == 0 || br.x - tl.x <= 4 || br.y - tl.y <= 4)
        return;
    const RECT clip{tl.x + 1, tl.y + 1, br.x - 1, br.y - 1};
    ClipCursor(&clip);
}

namespace {

// The raw mouse input goes to a message-only window of a thread of ours (above
// normal priority) instead of the game window, so a mouse polled 1,000 to
// 8,000 times a second sends its WM_INPUT messages through that thread's
// queue, not the game window's. The counts are gathered the same way, only
// while captured.
LRESULT CALLBACK mouse_thread_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_INPUT && captured_now.load(std::memory_order_relaxed)) raw_input(lparam);
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

// The thread: its window, the mouse registered to it, then its messages
// until the process ends. False if the window or the registration failed
// (the game window's way is used then).
std::atomic<int> mouse_thread_state{0};  // 0 not started, 1 running, 2 failed

void mouse_thread_run() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    static constexpr wchar_t kClass[] = L"vicious raw mouse";
    WNDCLASSW description{};
    description.lpfnWndProc = &mouse_thread_proc;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = kClass;
    RegisterClassW(&description);
    const HWND window =
        CreateWindowExW(0, kClass, kClass, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, description.hInstance, nullptr);
    const RAWINPUTDEVICE rid{0x01, 0x02, RIDEV_INPUTSINK, window};
    if (!window || RegisterRawInputDevices(&rid, 1, sizeof rid) == 0) {
        log(Level::Warn, kTarget,
            "mouse aiming: raw mouse input on its own thread not registered (the game window's way is used) "
            "error=" + os_error_text(GetLastError()));
        mouse_thread_state.store(2, std::memory_order_release);
        return;
    }
    log(Level::Info, kTarget, "mouse aiming: raw mouse input registered on a thread of its own");
    mouse_thread_state.store(1, std::memory_order_release);
    // The process has one registration of the mouse: another made later
    // (the game window's, a library's) takes the input away, so once a
    // second the thread checks it still holds it and registers again if not.
    const auto still_ours = [&] {
        UINT n = 0;
        if (GetRegisteredRawInputDevices(nullptr, &n, sizeof(RAWINPUTDEVICE)) == UINT(-1) || n == 0) return false;
        std::vector<RAWINPUTDEVICE> all(n);
        if (GetRegisteredRawInputDevices(all.data(), &n, sizeof(RAWINPUTDEVICE)) == UINT(-1)) return false;
        return std::any_of(all.begin(), all.begin() + n, [&](const RAWINPUTDEVICE& r) {
            return r.usUsagePage == 0x01 && r.usUsage == 0x02 && r.hwndTarget == window;
        });
    };
    uint64_t checked = GetTickCount64();
    uint32_t taken_back = 0;
    for (;;) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 1000, QS_ALLINPUT);
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0) DispatchMessageW(&message);
        if (const uint64_t now = GetTickCount64(); now - checked >= 1000) {
            checked = now;
            if (!still_ours() && RegisterRawInputDevices(&rid, 1, sizeof rid) != 0 && taken_back++ < 3)
                log(Level::Info, kTarget, "mouse aiming: raw mouse input taken back by its own thread");
        }
    }
}

// Whether the thread has the mouse (started at the first call).
bool mouse_on_thread() {
    static std::once_flag started;
    std::call_once(started, [] {
        std::thread(mouse_thread_run).detach();
        // Its registration before the game window's would be made.
        for (int i = 0; i < 200 && mouse_thread_state.load(std::memory_order_acquire) == 0; i++) Sleep(1);
    });
    return mouse_thread_state.load(std::memory_order_acquire) == 1;
}

}  // namespace

// A window message for the look: raw input registered for the window the
// first time it sends one, and WM_INPUT's counts gathered while captured, where
// the thread of ours could not take them. Every message goes on to the window.
void window_message(void* hwnd, uint32_t message, intptr_t lparam) {
    if (!installed() || !hwnd) return;
    if (mouse_on_thread()) return;
    // The window with the focus (the title's or the one shown in), on its
    // own thread; again only when the focus moves to another of ours.
    if (GetForegroundWindow() == hwnd &&
        raw_window.exchange(uintptr_t(hwnd), std::memory_order_relaxed) != uintptr_t(hwnd))
        register_raw(static_cast<HWND>(hwnd));
    if (message == WM_INPUT && captured_now.load(std::memory_order_relaxed)) raw_input(lparam);
}

// ---- the local player's seat (keyboard driving, bindings.cpp)
// The title's entities by handle: the low 17 bits the index, bits 17-21 the
// type. Each component of an entity is found through its type's map (a u16
// slot per entity and component, 0xffff none) and pools (base and element
// size per component). Every pointer is checked before it is read through.
namespace {

constexpr uint8_t ENTITY_TYPE_VEHICLE = 2;
constexpr uint8_t ENTITY_TYPE_PED = 3;
constexpr uint32_t INVALID_HANDLE_IDX = 0x0001ffff;
constexpr uint8_t MODEL_TYPE_MASK = 0x07;
constexpr uint8_t MODEL_TYPE_VEHICLE = 5;
constexpr uint64_t VEH_MODEL_TYPE_OFF = 0x1dc;
// The vehicle types that fly (bits by type, types 0-6).
constexpr uint32_t VEH_TYPE_AIRCRAFT_MASK = 0x62;
constexpr uintptr_t PED_COMP_STRIDE = 0x0abbeecc;
constexpr uintptr_t PED_COMP_MAP = 0x0abbeed8;
constexpr uintptr_t PED_COMP_POOLS = 0x0abbeee8;
constexpr size_t PED_COMP_VEH_ALT = 0x46;
constexpr size_t PED_COMP_VEHICLE = 0x47;
constexpr uint32_t PED_IN_VEHICLE_BIT = 0x20;
constexpr uintptr_t PED_POOL = 0x0abb6918;
constexpr uintptr_t ENTITY_POOL_PED = 0x0abbe7d8;
// 32 entries of the component registry, one per entity type.
constexpr uintptr_t GLOBAL_COMP_REGISTRY = 0x0abbf3b0;
constexpr uintptr_t GLOBAL_COMP_REG_STRIDE = 0x238;
constexpr uintptr_t VEH_SEAT_COMP_SLOT_OFF = 0x77;

bool ptr_ok_u16(uint64_t at) { return at >= 0x10000 && (at >> 47) == 0 && (at & 1) == 0; }

// The component `comp_id` of entity `ent_idx` through a type's map and pools.
std::optional<uint64_t> ecs_slot(size_t ent_idx, size_t stride, uint64_t map, uint64_t pools, size_t comp_id) {
    if (ent_idx == INVALID_HANDLE_IDX || stride < 1 || stride > 512 || comp_id >= stride || !ptr_ok_u16(map) ||
        !ptr_ok(pools))
        return std::nullopt;
    const uint16_t slot = rd<uint16_t>(map + 2 * (uint64_t(ent_idx) * stride + comp_id));
    if (slot == 0xffff) return std::nullopt;
    const uint64_t pool_base = rd<uint64_t>(pools + comp_id * 16);
    const uint64_t elem_size = rd<uint64_t>(pools + comp_id * 16 + 8);
    if (!ptr_ok(pool_base) || elem_size < 1 || elem_size > 0x40000) return std::nullopt;
    const uint64_t comp = pool_base + uint64_t(slot) * elem_size;
    if (comp < pool_base || !ptr_ok(comp)) return std::nullopt;
    return comp;
}

std::optional<uint64_t> ped_comp(uintptr_t base, uint32_t ped_handle, size_t comp_id) {
    if ((ped_handle & 0x003e0000) != 0x00060000) return std::nullopt;
    const size_t stride = rd<uint32_t>(base + PED_COMP_STRIDE);
    return ecs_slot(ped_handle & INVALID_HANDLE_IDX, stride, rd<uint64_t>(base + PED_COMP_MAP),
                    rd<uint64_t>(base + PED_COMP_POOLS), comp_id);
}

// A ped by its pool reference (index and generation), if that slot holds it.
std::optional<uint64_t> ped_from_pool_ref(uintptr_t base, uint32_t ped_ref) {
    const uint32_t idx = ped_ref & INVALID_HANDLE_IDX;
    if (idx == INVALID_HANDLE_IDX) return std::nullopt;
    uint64_t pool = rd<uint64_t>(base + PED_POOL);
    if (!ptr_ok(pool)) pool = rd<uint64_t>(base + ENTITY_POOL_PED);
    if (!ptr_ok(pool)) return std::nullopt;
    const uint64_t storage = rd<uint64_t>(pool);
    const uint64_t elem_size = rd<uint32_t>(pool + 0x08);
    const uint64_t flags_at = rd<uint64_t>(pool + 0x28);
    const uint32_t occupied = rd<uint32_t>(pool + 0x30);
    if (!ptr_ok(storage) || !ptr_ok(flags_at) || occupied == 0 || elem_size < 1 || elem_size > 0x40000)
        return std::nullopt;
    const uint32_t flag = rd<uint32_t>(flags_at + uint64_t(idx) * 4);
    if ((flag & occupied) != occupied || (flag & 0x07fe0000) != (ped_ref & 0xfffe0000)) return std::nullopt;
    const uint64_t ped = storage + uint64_t(idx) * elem_size;
    if (!ptr_ok(ped) || rd<uint8_t>(ped + 0x30) != ENTITY_TYPE_PED) return std::nullopt;
    return ped;
}

// The vehicle the player (a checked ped pointer) is in, by either of its two
// vehicle components.
std::optional<uint64_t> vehicle_ped_is_in(uintptr_t base, uint64_t player, uint32_t ped_handle) {
    if (rd<uint8_t>(player + 0x30) != ENTITY_TYPE_PED) return std::nullopt;
    if (const auto comp = ped_comp(base, ped_handle, PED_COMP_VEHICLE)) {
        const uint32_t flags = rd<uint32_t>(*comp + 0x10);
        const uint64_t veh = rd<uint64_t>(*comp + 0x898);
        if ((flags & PED_IN_VEHICLE_BIT) != 0 && ptr_ok(veh) && rd<uint8_t>(veh + 0x30) == ENTITY_TYPE_VEHICLE)
            return veh;
    }
    if (const auto comp = ped_comp(base, ped_handle, PED_COMP_VEH_ALT); comp && (rd<uint8_t>(*comp + 0xdb2) & 1) != 0) {
        const uint64_t veh = rd<uint64_t>(*comp + 0xda0);
        if (ptr_ok(veh) && rd<uint8_t>(veh + 0x30) == ENTITY_TYPE_VEHICLE) return veh;
    }
    return std::nullopt;
}

std::optional<uint64_t> veh_seat_comp(uintptr_t base, uint32_t veh_handle) {
    if ((veh_handle & 0x003e0000) != 0x00040000) return std::nullopt;
    const size_t type_idx = (veh_handle >> 17) & 0x1f;
    const uintptr_t reg = base + GLOBAL_COMP_REGISTRY + type_idx * GLOBAL_COMP_REG_STRIDE;
    const size_t comp_slot = rd<uint8_t>(reg + VEH_SEAT_COMP_SLOT_OFF);
    if (comp_slot == 0xff) return std::nullopt;
    return ecs_slot(veh_handle & INVALID_HANDLE_IDX, rd<uint32_t>(reg + 0x14), rd<uint64_t>(reg + 0x20),
                    rd<uint64_t>(reg + 0x30), comp_slot);
}

// Whether the player is in the vehicle's driver seat (its seat manager, at
// the seat component +0x40, names the driver's seat and each seat's ped).
bool is_driver_of(uintptr_t base, uint64_t veh, uint64_t player) {
    const auto seat_comp = veh_seat_comp(base, rd<uint32_t>(veh + 0x9c));
    if (!seat_comp) return false;
    const uint64_t seat_mgr = *seat_comp + 0x40;
    const size_t driver_seat = rd<uint8_t>(seat_mgr);
    if (driver_seat > 0x0f) return false;
    return ped_from_pool_ref(base, rd<uint32_t>(seat_mgr + 0x44 + driver_seat * 4)) == std::optional<uint64_t>{player};
}

bool is_aircraft(uint64_t veh) {
    veh &= ~uint64_t(0x0f);
    if (!ptr_ok(veh)) return false;
    const uint64_t model_info = rd<uint64_t>(veh + 0x20);
    if (!ptr_ok(model_info) || (rd<uint8_t>(model_info + 0x99) & MODEL_TYPE_MASK) != MODEL_TYPE_VEHICLE) return false;
    const uint32_t veh_type = rd<uint32_t>(model_info + VEH_MODEL_TYPE_OFF);
    return veh_type <= 6 && ((VEH_TYPE_AIRCRAFT_MASK >> veh_type) & 1) != 0;
}

// Whether the vehicle carries the wheelchair's tag: it has a player in its
// first seat, but the title keeps what the triggers do on foot. A vehicle's
// tags are a bit list of its component 0x0D; the tag's number is its place in
// the title's table of tags.
constexpr uintptr_t VEH_COMP_STRIDE = 0x0abbdfe4;
constexpr uintptr_t VEH_COMP_MAP = 0x0abbdff0;
constexpr uintptr_t VEH_COMP_POOLS = 0x0abbe000;
constexpr size_t VEH_COMP_TAGS = 0x0d;
constexpr uintptr_t TAG_TABLE = 0x08566280;
constexpr uint32_t WHEELCHAIR_TAG = 0xb9c8d333;

std::optional<uint32_t> wheelchair_bit(uintptr_t base) {
    const uint64_t table = rd<uint64_t>(base + TAG_TABLE + 0x10);
    const uint32_t limit = rd<uint32_t>(base + TAG_TABLE + 0x3c);
    if (!ptr_ok(table)) return std::nullopt;
    const uint32_t count = rd<uint32_t>(table + 0x14);
    if (count < 1 || count > 4096 || limit > 4096) return std::nullopt;
    for (uint32_t i = 0; i < count; ++i)
        if (rd<uint32_t>(table + 0x18 + uint64_t(i) * 4) == WHEELCHAIR_TAG) return i;
    return std::nullopt;
}

bool is_wheelchair(uintptr_t base, uint64_t veh) {
    // (The table is filled once, before play; looked for until it is there.)
    static std::atomic<uint32_t> known{UINT32_MAX};
    uint32_t bit = known.load(std::memory_order_relaxed);
    if (bit == UINT32_MAX) {
        const auto found = wheelchair_bit(base);
        if (!found) return false;
        bit = *found;
        known.store(bit, std::memory_order_relaxed);
        log(Level::Info, kTarget, "vehicle controls: the wheelchair's tag is number " + std::to_string(bit));
    }
    const uint32_t handle = rd<uint32_t>(veh + 0x9c);
    if ((handle & 0x003e0000) != 0x00040000) return false;
    const auto tags = ecs_slot(handle & INVALID_HANDLE_IDX, rd<uint32_t>(base + VEH_COMP_STRIDE),
                               rd<uint64_t>(base + VEH_COMP_MAP), rd<uint64_t>(base + VEH_COMP_POOLS), VEH_COMP_TAGS);
    return tags && (rd<uint32_t>(*tags + 0x680 + uint64_t(bit / 32) * 4) >> (bit % 32) & 1) != 0;
}

std::atomic<uint8_t> last_seat{0};

}  // namespace

bool cinema() {
    // The title's camera directors: the player's, its two of the cinema camera,
    // and the one that makes the picture; a director's state at +0x258 (under
    // 3: it makes the picture, or fades in or out) and, a byte, at +0x25E
    // whether it rests.
    constexpr uintptr_t PLAYERS = 0x99FECE8, CINEMA[] = {0x98C1470, 0x98C1478}, RULES = 0x98C14E8;
    const uintptr_t base = base_at.load(std::memory_order_acquire);
    if (base == 0 || rd<uint64_t>(base + LOCAL_PLAYER) == 0) return false;
    const uint64_t rules = rd<uint64_t>(base + RULES), players = rd<uint64_t>(base + PLAYERS);
    bool now = ptr_ok(rules) && ptr_ok(players) && rules != players;
    for (const uintptr_t at : CINEMA)
        if (const uint64_t d = rd<uint64_t>(base + at); ptr_ok(d))
            now = now || d == rules || (rd<uint8_t>(d + 0x25E) == 0 && rd<uint32_t>(d + 0x258) < 3);
    static std::atomic<bool> last{false};
    if (last.exchange(now, std::memory_order_relaxed) != now)
        log(Level::Debug, kTarget, now ? "vehicle controls: the cinema camera is on" : "vehicle controls: the cinema camera is off");
    return now;
}

// (Which seat, for any who knows where cave stands. Says nothing.)
Seat seat_at(uintptr_t base) {
    Seat now = Seat::None;
    if (base != 0 && !map_active()) {
        const auto byte = [&](uintptr_t rva) { return rd<uint8_t>(base + rva); };
        const uint64_t player = rd<uint64_t>(base + LOCAL_PLAYER);
        const bool in_play = byte(UI_FRONTEND_ACTIVE) == 0 && (byte(USER_PAUSE) == 0 || freecam::holds()) && byte(MENU_PAUSE) == 0 &&
                             byte(SYS_PAUSE) == 0 && player != 0;
        if (in_play && ptr_ok(player)) {
            if (const auto veh = vehicle_ped_is_in(base, player, rd<uint32_t>(player + 0x9c)))
                now = !is_driver_of(base, *veh, player) || is_wheelchair(base, *veh) ? Seat::Passenger
                      : is_aircraft(*veh)                                           ? Seat::AircraftPilot
                                                                                    : Seat::Driver;
        }
    }
    return now;
}

Seat seat() {
    const Seat now = seat_at(base_at.load(std::memory_order_acquire));
    if (last_seat.exchange(uint8_t(now), std::memory_order_relaxed) != uint8_t(now)) {
        static const char* const names[] = {"none", "driver", "aircraft pilot", "passenger"};
        log(Level::Debug, kTarget, std::string("vehicle controls: seat changed seat=") + names[uint8_t(now)]);
    }
    return now;
}

namespace {

// The HUD component of `hash` shows in the world: no frontend, map, pause or
// shop menu over it.
bool shows_in_world(uint32_t hash) {
    const uintptr_t base = read_base.load(std::memory_order_acquire);
    if (base == 0 || map_active()) return false;
    const auto byte = [&](uintptr_t rva) { return rd<uint8_t>(base + rva); };
    if (byte(UI_FRONTEND_ACTIVE) != 0 || byte(USER_PAUSE) != 0 || byte(MENU_PAUSE) != 0 || byte(SYS_PAUSE) != 0 ||
        rd<uint64_t>(base + LOCAL_PLAYER) == 0)
        return false;
    const auto table = hud_table(base);
    if (!table) return false;
    const auto [entries, count] = *table;
    if (hud_comp_visible(base, entries, count, HUD_PAUSE_MENU) || hud_comp_visible(base, entries, count, HUD_SHOP_MENU))
        return false;
    return hud_comp_visible(base, entries, count, hash);
}

}  // namespace

// The weapon / equipment / radio wheel shows (and no pause or shop menu).
bool radial_wheel_active() { return shows_in_world(HUD_QUICK_SELECT); }

bool phone_up() { return shows_in_world(HUD_CELLPHONE); }

// In the world, but the title takes no look: every camera's is held still, or
// none ran for a while of frames (a lock, a line of fishing, a safe have the
// right stick then).
bool no_look() {
    // (Free eye has mouse: no stick from it as well.)
    if (eye_has.load(std::memory_order_relaxed)) return false;
    if (!installed()) return false;
    if (all_held.load(std::memory_order_relaxed)) return true;
    const uint64_t last = last_look_us.load(std::memory_order_relaxed);
    return last != 0 && saturating_sub(now_us(), last) > kStaleUs &&
           uint32_t(vicious_gpu_perf_frames()) - last_look_frame.load(std::memory_order_relaxed) > kIdleFrames;
}

bool scoped() {
    return aiming_now.load(std::memory_order_relaxed) &&
           std::bit_cast<float>(zoom_bits.load(std::memory_order_relaxed)) < kScopeZoom && !no_look();
}

void set_aiming(bool on) { aiming_now.store(on, std::memory_order_relaxed); }
bool aim_held() { return aiming_now.load(std::memory_order_relaxed); }

void eye_looks(bool on) {
    // (Old steps are nobody's.)
    if (eye_has.exchange(on, std::memory_order_relaxed) != on) raw_dx.store(0, std::memory_order_relaxed), raw_dy.store(0, std::memory_order_relaxed);
}

EyeTurn eye_turn() {
    const float dx = float(raw_dx.exchange(0, std::memory_order_acq_rel)), dy = float(raw_dy.exchange(0, std::memory_order_acq_rel));
    const float sens = std::bit_cast<float>(sens_bits.load(std::memory_order_relaxed));
    return {-dx * sens, (invert_y.load(std::memory_order_relaxed) ? dy : -dy) * sens};
}

// The look's speed made `factor` times what it is; what it is then.
float change_speed(float factor) {
    const float now = std::clamp(std::bit_cast<float>(sens_bits.load(std::memory_order_relaxed)) * factor, 0.00005f, 0.05f);
    sens_bits.store(std::bit_cast<uint32_t>(now), std::memory_order_relaxed);
    return now;
}

// For the test: a slow pan made even; empty when nothing is lost or late.
std::string test_evened() {
    // Ahead while the speed holds, and never more in all than the mouse gave.
    Ahead way;
    float gave = 0, went = 0;
    for (int i = 0; i < 40; ++i) {
        const float counts = i < 30 ? 20.0f : 0.0f;
        gave += counts, went += way.of(Turn{counts, 0.0f}, 33.0f).dx;
        if (i == 0 && went != 20.0f) return "ahead of a mouse that just began";
        if (i == 29 && (went < gave + 9.0f || went > gave + 10.1f)) return "a steady turn went " + fixed(went - gave, 2) + " ahead";
        if (i == 30 && std::fabs(went - gave) > 1e-3f) return "a mouse that stopped is still ahead";
    }
    if (std::fabs(went - gave) > 1e-2f) return "ahead lost counts: " + fixed(went - gave, 4);
    Turn left;
    float in = 0, out = 0, most = 0;
    for (int i = 0; i < 60; ++i) {
        const float counts = i < 40 && i % 3 == 0 ? 2.0f : 0.0f;
        const Turn t = evened(Turn{counts, -counts}, left);
        in += counts;
        out += t.dx;
        if (i < 40) most = std::max(most, t.dx);
        if (t.dx != -t.dy) return "the two ways differ";
    }
    if (std::fabs(in - out) > 1e-4f || left.dx != 0.0f) return "counts lost: " + fixed(in - out, 4);
    if (most > 1.99f) return "a slow pan came out as it went in";
    if (evened(Turn{40.0f, 0.0f}, left).dx != 40.0f) return "a flick was held back";
    left = Turn{3.0f, 0.0f};
    if (evened(Turn{-2.0f, 0.0f}, left).dx != 1.0f || left.dx != 0.0f) return "a turn back was held back";
    return {};
}

bool modal_open() {
    const uintptr_t base = read_base.load(std::memory_order_acquire);
    if (base == 0) return false;
    const uint64_t modal = rd<uint64_t>(base + UI_MODAL_MGR);
    return ptr_ok(modal) && rd<uint32_t>(modal + 0x14) != 0;
}

// Why the mouse is not the look's now, of the title's screens: frontend,
// pause, no player yet, the pause or shop menu, a modal; none in the world
// (the weapon wheel included).
const char* menu_or_paused() {
    const uintptr_t base = read_base.load(std::memory_order_acquire);
    if (base == 0) return nullptr;
    if (map_active()) return "map";
    const auto byte = [&](uintptr_t rva) { return rd<uint8_t>(base + rva); };
    if (byte(UI_FRONTEND_ACTIVE) != 0) return "frontend";
    if (byte(USER_PAUSE) != 0 && !freecam::holds()) return "user_pause";
    if (byte(MENU_PAUSE) != 0) return "menu_pause";
    if (byte(SYS_PAUSE) != 0) return "sys_pause";
    if (rd<uint64_t>(base + LOCAL_PLAYER) == 0) return "no_local_player";
    if (const auto table = hud_table(base)) {
        const auto [entries, count] = *table;
        if (hud_comp_visible(base, entries, count, HUD_PAUSE_MENU)) return "pause_menu";
        if (hud_comp_visible(base, entries, count, HUD_SHOP_MENU)) return "shop_menu";
        if (hud_comp_visible(base, entries, count, HUD_QUICK_SELECT)) return nullptr;
    }
    if (rd<uint32_t>(base + EXTRA_PAUSE) != 0) return "extra_pause";
    if (modal_open()) return "modal";
    return nullptr;
}

// What the mouse is for now: the map, a menu, or the world (also with the achievements' page
// open, or without the hooks).
UiMode ui_mode() {
    if (!menus_on.load(std::memory_order_relaxed) || bindings::menu_open.load(std::memory_order_relaxed))
        return UiMode::None;
    if (map_active()) return UiMode::Map;
    return menu_or_paused() ? UiMode::Menu : UiMode::None;
}

// The wheel zooms the map about the cursor (else the triggers zoom it).
bool map_zoom_hooked() { return map_zoom.load(std::memory_order_relaxed); }

// ---- the camera's turn limit

namespace {

// In the title's set-up of a viewport from its camera frame (title+0x874E80,
// once a frame; the viewport keeps the last frame's camera, from which the
// motion vectors are made): the jump (`ja rel32`) to where the last frame's
// camera is turned towards this one when the turn between them is above a
// rate (about 330 degrees a second) times the frame's time. The motion
// vectors of such a frame are short (at 30 degrees a frame, 105 pixels where
// 530 are true), and upscalers and frame generation take them for the truth
// and draw things twice. The jump becomes no-ops of its length: the way of a
// slow turn.
constexpr uintptr_t TURN_LIMIT_JUMP = 0x008752d4;
constexpr uint8_t TURN_LIMIT_JUMP_BYTES[6] = {0x0f, 0x87, 0x26, 0x03, 0x00, 0x00};
constexpr uint8_t TURN_LIMIT_OUT[6] = {0x90, 0x90, 0x90, 0x90, 0x90, 0x90};

// Takes the title's limit on the camera's turn between two frames out of
// the image at `base` (the build of these offsets): its six bytes compared
// first, nothing written on any difference. Before the title runs.
void turn_limit_out(uintptr_t base) {
    vicious_loader_error_t e{};
    if (vicious_loader_patch_bytes(base + TURN_LIMIT_JUMP, TURN_LIMIT_JUMP_BYTES, sizeof TURN_LIMIT_JUMP_BYTES,
                                   TURN_LIMIT_OUT, sizeof TURN_LIMIT_OUT, &e) != 0) {
        log(Level::Warn, kTarget,
            "camera: the turn limit at title+0x8752d4 not taken out, the motion vectors of fast turns stay short "
            "error=" +
                error_text(e));
        return;
    }
    log(Level::Info, kTarget,
        "camera: motion vectors follow the camera through fast turns, the title's turn limit at title+0x8752d4 "
        "taken out");
}

// ---- two picture fixes in the title's own bytes (the build of these offsets)

constexpr std::string_view kTitleTarget = "title";

// Global illumination ultra (the title's quality 3): its row of the
// ray-tracing quality table, as shipped, has three empty ranges. The table
// (title+0x6B4D760, data) holds four rows of 0x100 bytes by the global
// illumination quality, low to ultra. At +0x80, +0x90 and +0xA0 of a row are
// three ranges (four floats each: start, end, then two more) that the title
// copies into the reflections' live values at every frame reset; the
// reflections' constants take 1 / (end - start) of each. The ultra row has
// [1, 1, 1, 1] in all three, so at ultra those constants are a division by
// zero. Low has [0.5, 1, 0.5, 0.5], medium [0.75, 1, 0.75, 0.75], high
// [0, 0.25, 0, 0]. The ultra row gets medium's ranges, once, before the title
// runs, so every reset copies finite ranges. The other half of the fix is the
// water reflections' resolve (drawcmds.cpp). Every byte of the
// four rows' ranges is compared first; on any difference nothing is written.
constexpr uintptr_t GI_TABLE = 0x06b4d760;
constexpr uintptr_t GI_ROW = 0x100;
constexpr uintptr_t GI_RANGES = 0x80;
constexpr size_t GI_ULTRA = 3;
constexpr float GI_SHIPPED[4][4] = {
    {0.5f, 1.0f, 0.5f, 0.5f},
    {0.75f, 1.0f, 0.75f, 0.75f},
    {0.0f, 0.25f, 0.0f, 0.0f},
    {1.0f, 1.0f, 1.0f, 1.0f},
};
constexpr float GI_GUARDED[4] = {0.75f, 1.0f, 0.75f, 0.75f};

// A row's three ranges, each `range`, as bytes.
std::array<uint8_t, 48> gi_ranges(const float (&range)[4]) {
    std::array<uint8_t, 48> out{};
    for (size_t k = 0; k < 3; k++)
        for (size_t c = 0; c < 4; c++) {
            const uint32_t bits = std::bit_cast<uint32_t>(range[c]);
            for (size_t b = 0; b < 4; b++) out[16 * k + 4 * c + b] = uint8_t(bits >> (8 * b));
        }
    return out;
}

void gi_ultra_fix(uintptr_t base) {
    const auto at = [&](size_t row) { return base + GI_TABLE + row * GI_ROW + GI_RANGES; };
    for (size_t row = 0; row < GI_ULTRA; row++) {
        const auto shipped = gi_ranges(GI_SHIPPED[row]);
        if (std::memcmp(reinterpret_cast<const void*>(at(row)), shipped.data(), shipped.size()) != 0) {
            log(Level::Warn, kTitleTarget,
                "global illumination ultra: row " + std::to_string(row) +
                    " of the reflections' ranges is not this build's, the ultra row is left as it is");
            return;
        }
    }
    const auto ultra = gi_ranges(GI_SHIPPED[GI_ULTRA]);
    const auto guarded = gi_ranges(GI_GUARDED);
    vicious_loader_error_t e{};
    if (vicious_loader_patch_bytes(at(GI_ULTRA), ultra.data(), ultra.size(), guarded.data(), guarded.size(), &e) != 0) {
        log(Level::Warn, kTitleTarget,
            "global illumination ultra: the ultra row is left as it is error=" + error_text(e));
        return;
    }
    log(Level::Info, kTitleTarget,
        "global illumination ultra: the ultra row's three reflection ranges were [1, 1, 1, 1] (a division by zero), "
        "now medium's [0.75, 1, 0.75, 0.75]");
}

// Global illumination low (the title's quality 0): the bounced light keeps no
// history, so the whole picture's light flickers. Byte +0x10 of a row of the
// table above says whether the title makes the last frame's normals
// (R8G8, a texture a frame, made at title+0x1ee8ddb only when it is set). Low
// has 0 there, every other row 1. The resolve of the screen probes
// (CS_ScreenProbes_TemporalResolve_*) compares each pixel's normal with the
// last frame's before it blends the two frames' light. Without the texture no
// pixel passes: its count of frames kept is 1 everywhere, and each frame
// shows its own few rays. With it the count goes up to 15. The low row gets
// the byte, and medium's length of the history (+0x40: 24 frames, low has
// 12), once, before the title runs. Low keeps its own number of probes and
// rays. The shipped bytes are compared first; on any difference nothing is
// written.
constexpr uintptr_t GI_NORMALS = 0x10;
constexpr uintptr_t GI_HISTORY = 0x40;

void gi_low_fix(uintptr_t base) {
    const auto at = [&](size_t row, uintptr_t field) {
        return reinterpret_cast<const uint8_t*>(base + GI_TABLE + row * GI_ROW + field);
    };
    const uint8_t frames_low[4] = {12, 0, 0, 0}, frames_medium[4] = {24, 0, 0, 0};
    if (*at(0, GI_NORMALS) != 0 || *at(1, GI_NORMALS) != 1 ||
        std::memcmp(at(0, GI_HISTORY), frames_low, sizeof frames_low) != 0 ||
        std::memcmp(at(1, GI_HISTORY), frames_medium, sizeof frames_medium) != 0) {
        log(Level::Warn, kTitleTarget,
            "global illumination low: the row is not this build's, the light's history is left as it is");
        return;
    }
    const auto give = [&](uintptr_t field, size_t n) {
        vicious_loader_error_t e{};
        const std::vector<uint8_t> was(at(0, field), at(0, field) + n), now(at(1, field), at(1, field) + n);
        if (vicious_loader_patch_bytes(uintptr_t(at(0, field)), was.data(), was.size(), now.data(), now.size(), &e) == 0)
            return true;
        log(Level::Warn, kTitleTarget,
            "global illumination low: a field is left as it is error=" + error_text(e));
        return false;
    };
    if (!give(GI_HISTORY, 4) || !give(GI_NORMALS, 1)) return;
    log(Level::Info, kTitleTarget,
        "global illumination low: the light keeps its history (the last frame's normals made, 24 frames as medium's)");
}

// Hair shadowed in the sun with the title's own ray-traced local shadows at
// Low. The sun's tiled shadows send a tile to the four hair programs
// (CS_ShadowRenderTiledMiscHair*) only when the tile classifier gives it bit
// 0x8000, which it does only for pixels inside a box of type 4 in the list
// the CPU hands it. The only such box is the one the strand-hair submit
// (title+0x3b0180) adds around a character's hair, when bit 28 of the
// hair's draw flags is set. That bit is made at title+0x3b10a5 from three
// bytes the title sets once, at boot, only when the setting of ray-traced
// local shadows is above Low. At Low (the title's own) no hair box is made,
// the hair's tiles go through CS_ShadowRenderTiledMiscAlpha, and hair lit by
// the sun from behind or beside glows through its whole volume.
//
// The patch: bit 28 is set whatever those bytes say. The bytes stay as the
// title made them, so the local lights' ray-traced shadows they turn on are
// untouched. The box list is bounded (the title drops a box when it is
// full), so more boxes cannot overrun it.
//
// HAIR_BIT28: `cmp byte [rip+..], 0 ; je ; mov cl, [..] ; or cl, [..] ;
// mov eax, [rbp-10h] ; movzx ecx, cl ; and ecx, 1 ; shl ecx, 1Ch ; jmp +5`,
// bit 28 of the hair's draw flags from the three boot bytes; both ways meet
// at title+0x3b10cd. HAIR_SET_BIT28, over its first fifteen bytes (the
// `cmp`, `je` and `mov cl`, three whole instructions): `mov eax, [rbp-10h] ;
// mov ecx, 10000000h ; jmp title+0x3b10cd ; nop5`. The rest of the block is
// left in place, never reached; nothing else branches into it. All 35 bytes
// compared first, nothing written on any difference.
constexpr uintptr_t HAIR_BIT28 = 0x003b10a5;
constexpr uint8_t HAIR_BIT28_BYTES[35] = {
    0x80, 0x3d, 0x34, 0x9a, 0x9c, 0x08, 0x00, 0x74, 0x1a, 0x8a, 0x0d, 0x75, 0x8b, 0x9a, 0x08, 0x0a, 0x0d, 0x6e,
    0x8b, 0x9a, 0x08, 0x8b, 0x45, 0xf0, 0x0f, 0xb6, 0xc9, 0x83, 0xe1, 0x01, 0xc1, 0xe1, 0x1c, 0xeb, 0x05,
};
constexpr uint8_t HAIR_SET_BIT28[15] = {0x8b, 0x45, 0xf0, 0xb9, 0x00, 0x00, 0x00, 0x10,
                                        0xeb, 0x1e, 0x0f, 0x1f, 0x44, 0x00, 0x00};
static_assert(HAIR_BIT28 + 10 + HAIR_SET_BIT28[9] == 0x003b10cd, "the jump lands where the block ends");
static_assert(HAIR_BIT28 + sizeof HAIR_BIT28_BYTES + HAIR_BIT28_BYTES[34] == 0x003b10cd,
              "the title's own jump lands there too");

void hair_tile_shadows(uintptr_t base) {
    if (std::memcmp(reinterpret_cast<const void*>(base + HAIR_BIT28), HAIR_BIT28_BYTES, sizeof HAIR_BIT28_BYTES) != 0) {
        log(Level::Warn, kTitleTarget,
            "hair: the title's bytes at title+0x3b10a5 are not the ones expected, hair tile shadows left out");
        return;
    }
    vicious_loader_error_t e{};
    if (vicious_loader_patch_bytes(base + HAIR_BIT28, HAIR_BIT28_BYTES, sizeof HAIR_SET_BIT28, HAIR_SET_BIT28,
                                   sizeof HAIR_SET_BIT28, &e) != 0) {
        log(Level::Warn, kTitleTarget,
            "hair: title+0x3b10a5 not patched, hair tile shadows left out error=" +
                error_text(e));
        return;
    }
    log(Level::Info, kTitleTarget,
        "hair: in the sun's tiled shadows whatever the ray-traced local shadows setting is, no glow of sunlit hair");
}

}  // namespace

}  // namespace vicious::hle::input::look

// Installs the look hook if mouse and keyboard is on (bindings.ini), its
// NativeAim not off and the image (`blake3_hex`) is the build of the
// offsets. Before the title runs. First, whatever the mouse settings, the
// camera's turn limit is taken out of that build (look::turn_limit_out), and
// its global illumination ultra ranges and hair shadows are fixed
// (look::gi_ultra_fix, look::hair_tile_shadows).
extern "C" void vicious_hle_look_install_for(const char* blake3_hex, size_t len, uintptr_t base) {
    using namespace vicious::hle;
    using namespace vicious::hle::input;
    static std::once_flag turn_once;
    std::call_once(turn_once, [&] {
        if (std::string_view(blake3_hex, len) == look::kBuild) {
            look::turn_limit_out(base);
            // Beside it, three picture fixes in the title's own bytes.
            look::gi_ultra_fix(base);
            look::gi_low_fix(base);
            look::hair_tile_shadows(base);
        } else {
            log(Level::Info, look::kTarget,
                "camera: no turn limit known for this build, the motion vectors of fast turns stay short");
            log(Level::Info, look::kTitleTarget,
                "title: no global illumination ultra ranges or hair shadow bit known for this build, both left as "
                "they are");
        }
    });
    // (To read signs on wall no spear is needed.)
    if (std::string_view(blake3_hex, len) == look::kBuild) look::read_base.store(base, std::memory_order_release);
    const std::optional<bindings::Aim> aim = bindings::aim_settings();
    if (!aim) return;
    if (!aim->native) {
        log(Level::Info, look::kTarget, "mouse aiming: through the right stick (NativeAim = 0)");
        return;
    }
    if (std::string_view(blake3_hex, len) != look::kBuild) {
        log(Level::Info, look::kTarget, "mouse aiming: through the right stick (no look hook for this build)");
        return;
    }
    look::install(base, *aim);
}
