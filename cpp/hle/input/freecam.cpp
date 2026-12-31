// (Hands for spirit eye, app\freecamera.cpp.)
// F4 in, out (only out in the wild). Hunter keeps look, pause, map. Rest:
//   W A S D, left stick: fly   Space E / Q Ctrl, triggers: up, down
//   Shift RB / C LB: fast, slow   + -, d-pad up down: narrow, wide
//   Wheel, d-pad sides: legs of eye   Right button and wheel, right stick down: fire of world burns low
//   Wheel down, left stick down: fire stands still, burns again
//   K A: keep place   N Y: next place   T X: trail   Delete: drop place   B: out
// (At big sign wall all hands are the hunter's again.)
#include <algorithm>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <string>

#include <windows.h>

#include "bridge/gpuhost.h"
#include "bridge/gpupresent.h"
#include "hle/input/input.h"

namespace vicious::hle::input::freecam {

namespace {

constexpr uint8_t F4 = 0x73, ALT[] = {0x12, 0xA4, 0xA5}, ESC = 0x1B, SPACE = 0x20, DEL = 0x2E;
// (Less than this is wind.)
constexpr float REST = 0.15f;
constexpr float FASTER = 6.0f, SLOWER = 0.15f;
// (Legs: full is FASTER, first morning they do one walk. Thumb held: so much a breath.)
constexpr float WALK = 1.0f / FASTER, THUMB = 0.4f;
// (Fire: one click, lowest it burns, and where right stick stops.)
constexpr float EMBER = 0.05f, STOPS[] = {1.0f, 0.5f, 0.25f, 0.1f};
// (How long reed stays after last touch.)
constexpr uint64_t REED_MS = 1000;
// (Held bits only this cave reads.)
constexpr uint32_t STILL = 1u << 16, NEXT_STOP = 1u << 17;

std::atomic<bool> g_there{false}, g_fire{false}, g_flying{false}, g_holds{false};
std::mutex g_lock;
Asked g_asked;
// (Under lock. Legs remember, fire does not.)
float g_legs = WALK;
World g_world;
// (Reed on the picture: 1 legs, 2 fire.)
struct Reed {
    int32_t which = 0, told = 0;
    float level = 0.0f, told_level = 0.0f;
    uint64_t until = 0;
};
Reed g_reed;

uint64_t now_ms() { return GetTickCount64(); }

// (Under lock.)
void reed(int32_t which) { g_reed.which = which, g_reed.until = now_ms() + REED_MS; }

// (Under lock. Reed told only when it moved.)
void reed_step(bool flying) {
    Reed& r = g_reed;
    if (!flying) r.until = 0;
    const int32_t shows = now_ms() < r.until ? r.which : 0;
    const float level = shows == 1 ? g_legs : shows == 2 ? (g_world.still ? 0.0f : g_world.pace) : r.told_level;
    if (shows == r.told && level == r.told_level) return;
    r.told = shows, r.told_level = level;
    if (bindings::wheel_set().bar) vicious_gpu_throttle(shows, level);
}

// (Fire not its own size: hunter eye is too slow to lead, eye turns by itself.)
bool alone(const World& w) { return w.still || w.pace < 1.0f; }

// (Mouse button that lies there, also for left hand.)
bool mouse_down(int vk) {
    if (GetSystemMetrics(SM_SWAPBUTTON) != 0 && vk == VK_RBUTTON) vk = VK_LBUTTON;
    return GetAsyncKeyState(vk) < 0;
}

bool down(const Keys& keys, std::initializer_list<uint8_t> vks) {
    return std::any_of(keys.begin(), keys.end(),
                       [&](const KeyState& k) { return std::find(vks.begin(), vks.end(), k.virtual_key) != vks.end(); });
}

float off_rest(float v) {
    const float a = std::abs(v);
    return a <= REST ? 0.0f : std::copysign((a - REST) / (1.0f - REST), v);
}

// (What hunter keeps.)
PadState looking(const PadState& p, bool turns) {
    PadState out;
    out.buttons = p.buttons & (MENU | VIEW);
    if (turns) {
        out.right_x = p.right_x;
        out.right_y = p.right_y;
    }
    return out;
}

}  // namespace

void there(bool fire) {
    g_fire.store(fire, std::memory_order_relaxed);
    g_there.store(true, std::memory_order_relaxed);
}

void flies(bool on) {
    std::lock_guard g(g_lock);
    g_world = World{};
    g_flying.store(on, std::memory_order_relaxed);
}

World world() {
    std::lock_guard g(g_lock);
    return g_world;
}

void world_free() {
    std::lock_guard g(g_lock);
    g_world = World{};
}

void holds(bool on) { g_holds.store(on, std::memory_order_relaxed); }
bool holds() { return g_holds.load(std::memory_order_relaxed); }

// (Window hand. False: click is for others.)
bool wheel(float clicks) {
    if (!g_flying.load(std::memory_order_relaxed) || look::menu_or_paused() != nullptr) return false;
    const bool fire = mouse_down(VK_RBUTTON) && g_fire.load(std::memory_order_relaxed);
    const float pebble = bindings::wheel_set().step;
    std::lock_guard g(g_lock);
    if (fire) g_world.pace = std::clamp(std::round((g_world.pace + clicks * EMBER) / EMBER) * EMBER, EMBER, 1.0f);
    else g_legs = std::clamp(g_legs + clicks * pebble, pebble, 1.0f);
    reed(fire ? 2 : 1);
    return true;
}

Asked asked() {
    std::lock_guard g(g_lock);
    const Asked now = g_asked;
    g_asked.pressed = 0;
    return now;
}

// (poll_lock. One hand.)
bool take(PadState& pad, Keys& keys, bool in_front) {
    if (!g_there.load(std::memory_order_relaxed)) return false;
    static uint32_t held_before = 0;
    static bool flew = false, letting_go = false;
    static uint64_t before = 0;
    const uint64_t ms = now_ms();
    const float breath = float((std::min)(ms - before, uint64_t(100))) / 1000.0f;
    before = ms;
    const bool flying = g_flying.load(std::memory_order_relaxed), world = look::menu_or_paused() == nullptr;
    // (Alt with it: hut door, not eye.)
    uint32_t held = down(keys, {F4}) && !down(keys, {ALT[0], ALT[1], ALT[2]}) ? uint32_t(IN_OR_OUT) : 0u;
    Asked now;
    float thumb = 0.0f;
    if (flying && world) {
        const auto press = [&](uint32_t button, std::initializer_list<uint8_t> vks, Press what) {
            if ((pad.buttons & button) != 0 || down(keys, vks)) held |= uint32_t(what);
        };
        press(B, {}, IN_OR_OUT);
        press(A, {'K'}, KEEP);
        press(Y, {'N'}, NEXT);
        press(X, {'T'}, TOUR);
        press(0, {DEL}, DROP);
        const bool mouse = in_front && vicious_gpu_hostdev_cursor_free() == 0;
        if ((pad.buttons & LEFT_STICK) != 0 || (mouse && mouse_down(VK_MBUTTON))) held |= STILL;
        if ((pad.buttons & RIGHT_STICK) != 0) held |= NEXT_STOP;
        thumb = ((pad.buttons & RIGHT) != 0 ? 1.0f : 0.0f) - ((pad.buttons & LEFT) != 0 ? 1.0f : 0.0f);
        now.look_x = off_rest(pad.right_x);
        now.look_y = off_rest(pad.right_y);
        const auto way = [&](float stick, std::initializer_list<uint8_t> more, std::initializer_list<uint8_t> less) {
            return std::clamp(off_rest(stick) + (down(keys, more) ? 1.0f : 0.0f) - (down(keys, less) ? 1.0f : 0.0f), -1.0f, 1.0f);
        };
        now.right = way(pad.left_x, {'D', 0x27}, {'A', 0x25});
        now.ahead = way(pad.left_y, {'W', 0x26}, {'S', 0x28});
        now.up = way(pad.right_trigger - pad.left_trigger, {SPACE, 'E'}, {'Q', 0x11, 0xA2, 0xA3});
        // (- and +.)
        now.wider = ((pad.buttons & DOWN) != 0 || down(keys, {0xBD, 0x6D}) ? 1.0f : 0.0f) -
                    ((pad.buttons & UP) != 0 || down(keys, {0xBB, 0x6B}) ? 1.0f : 0.0f);
    }
    bool by_itself = false;
    {
        std::lock_guard g(g_lock);
        uint32_t fresh = world ? held & ~held_before : 0u;
        if (!g_fire.load(std::memory_order_relaxed)) fresh &= ~(STILL | NEXT_STOP);
        if (flying && world) {
            if (thumb != 0.0f) {
                g_legs = std::clamp(g_legs + thumb * THUMB * breath, bindings::wheel_set().step, 1.0f);
                reed(1);
            }
            if (fresh & STILL) {
                g_world.still = !g_world.still;
                reed(2);
            }
            if (fresh & NEXT_STOP) {
                // (Next stop lower than fire is now. None: its own size again.)
                const float* const next = std::find_if(std::begin(STOPS), std::end(STOPS), [](float v) { return v < g_world.pace - 0.001f; });
                g_world.pace = next == std::end(STOPS) ? 1.0f : *next;
                reed(2);
            }
            now.pace = g_legs * FASTER;
            if ((pad.buttons & RIGHT_SHOULDER) != 0 || down(keys, {0x10, 0xA0, 0xA1})) now.pace = FASTER;
            else if ((pad.buttons & LEFT_SHOULDER) != 0 || down(keys, {'C'})) now.pace *= SLOWER;
            now.alone = by_itself = alone(g_world);
        }
        now.pressed = g_asked.pressed | (fresh & ~(STILL | NEXT_STOP));
        g_asked = now;
        reed_step(flying);
    }
    look::eye_looks(by_itself);
    held_before = held;

    // (Let go first, then hunter has hands.)
    if (flew && !flying) letting_go = true;
    flew = flying;
    if (!flying) {
        if (letting_go) {
            if (pad.buttons == 0 && pad.left_trigger < REST && pad.right_trigger < REST) letting_go = false;
            pad.buttons = 0;
            pad.left_trigger = pad.right_trigger = 0.0f;
        }
        return false;
    }
    letting_go = false;
    if (!world) return false;
    pad = looking(pad, !by_itself);
    std::erase_if(keys, [](const KeyState& k) { return k.virtual_key != ESC; });
    return true;
}

void look_only(PadState& typed) {
    bool by_itself = false;
    {
        std::lock_guard g(g_lock);
        by_itself = g_asked.alone;
        if (by_itself) {
            g_asked.look_x = std::clamp(g_asked.look_x + off_rest(typed.right_x), -1.0f, 1.0f);
            g_asked.look_y = std::clamp(g_asked.look_y + off_rest(typed.right_y), -1.0f, 1.0f);
        }
    }
    typed = looking(typed, !by_itself);
    actions::press(0, true);
}

// (Small sky, tried by pad alone.)
std::string test() {
    std::string out;
    const auto fail = [&](const char* what) { out += std::string(out.empty() ? "" : "; ") + what; };
    const auto poll = [](uint32_t buttons, float right_x = 0.0f) {
        PadState p;
        p.buttons = buttons;
        p.right_x = right_x;
        Keys k;
        take(p, k, false);
        return p;
    };
    const auto like = [](float a, float b) { return std::abs(a - b) < 0.0005f; };
    there(true);
    flies(true);
    poll(0);
    if (!like(asked().pace, 1.0f)) fail("the first speed is not one walk");
    if (poll(0, 0.8f).right_x != 0.8f) fail("the title's look is taken at its own time");
    for (const float want : {0.5f, 0.25f, 0.1f, 1.0f, 0.5f}) {
        poll(RIGHT_STICK);
        poll(RIGHT_STICK);
        poll(0);
        if (!like(world().pace, want)) fail("the stops of the world's pace");
    }
    if (poll(0, 0.8f).right_x != 0.0f || !asked().alone) fail("the look of a slow world is the title's");
    poll(LEFT_STICK);
    poll(LEFT_STICK);
    if (!world().still || !like(world().pace, 0.5f)) fail("the world does not stand");
    poll(0);
    poll(LEFT_STICK);
    poll(0);
    if (world().still || !like(world().pace, 0.5f)) fail("the world does not go on as it was");
    if (asked().pressed & (STILL | NEXT_STOP)) fail("a press goes further than here");
    for (int i = 0; i < 400 && g_legs < 1.0f; ++i) {
        Sleep(10);
        poll(RIGHT);
    }
    if (!like(asked().pace, FASTER)) fail("the pad does not raise the speed");
    poll(LEFT_SHOULDER);
    if (!like(asked().pace, FASTER * SLOWER)) fail("the slow key");
    flies(false);
    poll(0);
    if (world().still || world().pace != 1.0f) fail("out of it the world is not its own");
    flies(true);
    poll(0);
    if (!like(asked().pace, FASTER)) fail("the speed is not kept");
    flies(false);
    there(false);
    flies(true);
    poll(0);
    poll(LEFT_STICK | RIGHT_STICK);
    if (world().still || world().pace != 1.0f) fail("a world that cannot be slowed is");
    flies(false);
    poll(0);
    g_legs = WALK;
    g_there.store(false, std::memory_order_relaxed);
    return out;
}

}  // namespace vicious::hle::input::freecam
