// gameinput.dll: input devices from the host. The title gets two: one
// gamepad and the keyboard, both connected from the start to the end.
//
// The host's pads (host slots 0-3) come from SDL3 when its DLL is there and
// starts (host_sdl.cpp: XInput's pads and the DualShock 4 and DualSense
// too), else from XInput (below). Every poll they become the one gamepad
// (the pad last moved, ActivePad), with the keyboard's and mouse's stand-in presses on top
// (kFallbackButtons, or bindings.cpp with a bindings file). The title is one
// player's: which host slot a pad sits in, what else the host lists as a
// pad ahead of it (a keyboard's analog-joystick interface, a virtual pad),
// and a pad that sleeps, goes and comes back in another slot are then
// nothing the title has to follow: its device never changes.
//
// A poll thread turns host state into readings (a new one per change).
// VICIOUS_INPUT_SCRIPT plays a script of presses on host slot 0 (replay.cpp).
#include <windows.h>
#include <Xinput.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstring>
#include <deque>
#include <iterator>
#include <mutex>
#include <thread>
#include <utility>
#include <variant>

#include "bridge/game.h"
#include "bridge/gpupick.h"
#include "bridge/gpupresent.h"
#include "bridge/hle.h"
#include "core/looks.h"
#include "hle/common.h"
#include "hle/input/input.h"
#include "bridge/gpuhost.h"
#include "bridge/gpuqueue.h"
#include "hle/threadname.h"

namespace vicious::hle::input {

namespace {

constexpr std::string_view kTarget = "gameinput";

using HRESULT_ = int32_t;
constexpr HRESULT_ S_OK_ = 0;
constexpr HRESULT_ E_INVALIDARG_ = int32_t(0x80070057);
constexpr HRESULT_ E_NOTIMPL_ = int32_t(0x80004001);
constexpr HRESULT_ E_NOINTERFACE_ = int32_t(0x80004002);
// The documented errors.
constexpr HRESULT_ DEVICE_DISCONNECTED = int32_t(0x838A0001);
constexpr HRESULT_ DEVICE_NOT_FOUND = int32_t(0x838A0002);
constexpr HRESULT_ READING_NOT_FOUND = int32_t(0x838A0003);
constexpr HRESULT_ REFERENCE_TOO_OLD = int32_t(0x838A0004);

// Input kinds (bits) our devices have.
constexpr uint32_t KEYBOARD_KIND = 0x10;
constexpr uint32_t GAMEPAD_KIND = 0x40000;
// Device status of a connected device: connected, input enabled.
constexpr uint32_t STATUS_CONNECTED = 0x3;
constexpr uint32_t ASYNC_ENUMERATION = 1;

// Readings kept per device for next/previous lookups.
constexpr size_t kHistory = 256;
constexpr auto kPoll = std::chrono::milliseconds(8);
// The oldest a host read may be when the title asks for its current
// reading: older, the host is read again first (Hub::refresh).
constexpr auto kFresh = std::chrono::milliseconds(1);

// Key and mouse-button presses (bindings.ini) shown to the title one after
// another, each until it was read. With polls 8 ms apart a press, its release
// and the next press can all fall into one long frame of the title's, which
// saw nothing of the first and one press of two. So each button and trigger
// is down until a read has seen it down, then up until a read has seen it up;
// up to 8 presses wait for their turn, each for a second at most. Sticks are
// left as they are.
struct Taps {
    static constexpr uint64_t kKeepUs = 1'000'000;
    static constexpr uint8_t kMost = 8;
    uint16_t previous = 0;
    // What the title is shown, and which of it no read has seen yet.
    uint16_t shown = 0, unread = 0;
    uint8_t waiting[16] = {};
    // (Steps nobody's foot made, last look.)
    uint16_t made_before = 0;
    // When the newest press is given up.
    uint64_t expires[16] = {};

    // The 14 buttons and the two triggers (pressed past half way), a bit each.
    static uint16_t bits(const PadState& p) {
        return uint16_t((p.buttons & 0x3fffu) | (p.left_trigger > 0.5f ? 1u << 14 : 0u) |
                        (p.right_trigger > 0.5f ? 1u << 15 : 0u));
    }

    // The keys' pad state `keys` at a poll at `at` (microseconds), its buttons
    // and triggers in the title's own time. `active`: the keys drive the pad
    // (else nothing is kept, and what was is dropped).
    // `made`: buttons whose taps are made up; of those one waits at most, none once they end.
    PadState poll(PadState keys, bool active, uint64_t at, uint32_t made = 0) {
        if (!active) {
            *this = Taps{};
            return keys;
        }
        const uint16_t down = bits(keys);
        const uint16_t rising = uint16_t(down & ~previous);
        previous = down;
        const uint16_t made_up = uint16_t(made & 0x3fffu);
        const uint16_t ended = uint16_t(std::exchange(made_before, made_up) & ~made_up & ~down);
        for (int i = 0; i < 16; ++i) {
            const uint16_t bit = uint16_t(1u << i);
            if (ended & bit) waiting[i] = 0;
            if (rising & bit) {
                waiting[i] = (made_up & bit) ? uint8_t(1) : uint8_t(std::min<int>(waiting[i] + 1, kMost));
                expires[i] = at + kKeepUs;
            }
            const bool late = at >= expires[i];
            // (A press still held is no old one.)
            // (Foot still on it but shown up: one step owed.)
            if (late) waiting[i] = (down & bit) != 0 && (shown & bit) == 0 ? 1 : 0;
            if ((unread & bit) && !late) continue;
            // Up once the key is, or once another press waits; down at a press.
            const bool on = (shown & bit) != 0;
            const bool now = on ? (down & bit) != 0 && waiting[i] == 0 : waiting[i] != 0;
            if (now == on) {
                if (late) unread &= uint16_t(~bit);
                continue;
            }
            if (now) --waiting[i];
            shown ^= bit;
            unread |= bit;
        }
        keys.buttons = (keys.buttons & ~0x3fffu) | (shown & 0x3fffu);
        const auto trigger = [&](float& value, uint16_t bit) {
            if (shown & bit) value = value > 0.5f ? value : 1.0f;
            else if (value > 0.5f) value = 0.0f;
        };
        trigger(keys.left_trigger, 1u << 14);
        trigger(keys.right_trigger, 1u << 15);
        return keys;
    }

    // The title read `pad`: what it showed was seen.
    void read(const PadState& pad) { unread &= uint16_t(bits(pad) ^ shown); }
};

// The pad's sticks and triggers as the player wants them (VICIOUS_STICKS), in
// the world only: a stick's push keeps its direction, its strength times
// `strength`, squared first with `soft` (a small push then moves less); a
// trigger's first `dead` is none, and it is down whole from `full` on.
struct Feel {
    struct Stick {
        float strength = 1.0f;
        bool soft = false;
        bool plain() const { return strength == 1.0f && !soft; }
    } left, right;
    float dead = 0.0f, full = 1.0f;

    static void push(const Stick& how, float& x, float& y) {
        const float pushed = std::min(std::sqrt(x * x + y * y), 1.0f);
        if (how.plain() || pushed == 0.0f) return;
        const float scale = std::min((how.soft ? pushed * pushed : pushed) * how.strength, 1.0f) / pushed;
        x *= scale, y *= scale;
    }

    PadState of(PadState p) const {
        push(left, p.left_x, p.left_y);
        push(right, p.right_x, p.right_y);
        for (float* t : {&p.left_trigger, &p.right_trigger})
            if (dead != 0.0f || full != 1.0f) *t = std::clamp((*t - dead) / (full - dead), 0.0f, 1.0f);
        return p;
    }

    // "left=1.25,soft right=soft dead=0.05 full=0.9", any of them.
    static Feel read(std::string_view text) {
        Feel f;
        const auto number = [](std::string_view s, float least, float most, float& to) {
            if (const auto v = parse_f32(s); v && *v >= least && *v <= most) to = *v;
        };
        while (!text.empty()) {
            const size_t end = std::min(text.find(' '), text.size());
            const std::string_view one = text.substr(0, end);
            text.remove_prefix(std::min(end + 1, text.size()));
            const size_t eq = one.find('=');
            if (eq == std::string_view::npos) continue;
            const std::string_view name = one.substr(0, eq);
            std::string_view value = one.substr(eq + 1);
            if (name == "dead") number(value, 0.0f, 0.5f, f.dead);
            if (name == "full") number(value, 0.6f, 1.0f, f.full);
            if (name != "left" && name != "right") continue;
            Stick& s = name == "left" ? f.left : f.right;
            while (!value.empty()) {
                const size_t comma = std::min(value.find(','), value.size());
                if (value.substr(0, comma) == "soft") s.soft = true;
                else number(value.substr(0, comma), 0.25f, 2.0f, s.strength);
                value.remove_prefix(std::min(comma + 1, value.size()));
            }
        }
        return f;
    }

    bool plain() const { return left.plain() && right.plain() && dead == 0.0f && full == 1.0f; }

    static const Feel& chosen() {
        static const Feel f = [] {
            const std::string text = utf8(env_wide(L"VICIOUS_STICKS"));
            const Feel read_ = read(text);
            if (!read_.plain()) log(Level::Info, kTarget, "host pads: sticks and triggers as VICIOUS_STICKS has them: " + text);
            return read_;
        }();
        return f;
    }
};

// The menu's vibration strength, 0 to 10 (title_vibration_is).
std::atomic<uint32_t> title_vibration{10};

// A light press for pads whose triggers only click (VICIOUS_CLICK_TRIGGERS=1):
// both sticks clicked and the right trigger pulled start it, and until both
// sticks are let go the triggers give `level` of their way, the d-pad up and
// down a tenth more or less. Never on a pad that ever showed a trigger in
// between, nor with the left trigger pulled (aiming).
struct ClickTriggers {
    std::array<bool, kPads> between{};
    bool on = false;
    float level = 0.5f;
    uint32_t steps = 0;

    PadState of(PadState p, size_t slot) {
        const auto part = [](float t) { return t > 0.02f && t < 0.98f; };
        between[slot] = between[slot] || part(p.left_trigger) || part(p.right_trigger);
        constexpr uint32_t STICKS = LEFT_STICK | RIGHT_STICK;
        if (between[slot] || (p.buttons & STICKS) == 0) on = false;
        else if ((p.buttons & STICKS) == STICKS && p.right_trigger >= 0.98f && p.left_trigger < 0.98f) on = true;
        const uint32_t pressed = p.buttons & (UP | DOWN) & ~std::exchange(steps, p.buttons & (UP | DOWN));
        if (!on) return p;
        if (pressed & UP) level = std::min(level + 0.1f, 1.0f);
        if (pressed & DOWN) level = std::max(level - 0.1f, 0.0f);
        p.buttons &= ~(STICKS | UP | DOWN);
        p.left_trigger = std::min(p.left_trigger, level);
        p.right_trigger = std::min(p.right_trigger, level);
        return p;
    }
};

// How strong the pads' motors run, of what the title asks (VICIOUS_VIBRATION).
float vibration() {
    static const float level = [] {
        const auto v = parse_f32(utf8(env_wide(L"VICIOUS_VIBRATION")));
        return v && *v >= 0.0f && *v <= 1.0f ? *v : 1.0f;
    }();
    return level;
}

// The keyboard's stand-in gamepad (virtual key, button); README lists it.
// Sticks: W/A/S/D left, I/J/K/L right; triggers Z and C.
struct KeyButton {
    uint8_t key;
    uint32_t button;
};
constexpr KeyButton kFallbackButtons[14] = {
    {0x1B, MENU},  // Esc
    {0x09, VIEW},  // Tab
    {0x0D, A},     // Enter
    {0x08, B},     // Backspace
    {'X', X},
    {'Y', Y},
    {0x26, UP},  // arrows
    {0x28, DOWN},
    {0x25, LEFT},
    {0x27, RIGHT},
    {'Q', LEFT_SHOULDER},
    {'E', RIGHT_SHOULDER},
    {'F', LEFT_STICK},
    {'H', RIGHT_STICK},
};

bool holds(const Keys& keys, uint8_t vk) {
    return std::any_of(keys.begin(), keys.end(), [&](const KeyState& k) { return k.virtual_key == vk; });
}

PadState fallback(const Keys& keys) {
    const auto on = [&](uint8_t vk) { return holds(keys, vk) ? 1.0f : 0.0f; };
    PadState p;
    for (const auto& [vk, bit] : kFallbackButtons)
        if (on(vk) != 0.0f) p.buttons |= bit;
    p.left_trigger = on('Z');
    p.right_trigger = on('C');
    p.left_x = on('D') - on('A');
    p.left_y = on('W') - on('S');
    p.right_x = on('L') - on('J');
    p.right_y = on('I') - on('K');
    return p;
}

// Which of the host's pads the player is using. The title has one pad, and a
// device Windows lists as a pad may rest with its axes off centre (a flight
// stick, pedals, a wheel, a virtual pad, a worn stick): joined with the
// others it would hold the title's sticks for good. So the title's pad is the
// host pad last moved: a button
// changed, or a stick or trigger gone more than PAD_MOVE from where it was
// when it last counted. A pad that only sits where it is, however far off
// centre, never counts, and until one moves the title's pad is at rest.
constexpr float PAD_MOVE = 0.15f;

struct ActivePad {
    std::optional<size_t> slot;
    // The title's pad went away at the last look (a flat battery, a pulled
    // cable), and no other took its place.
    bool lost = false;
    // Each slot's state when it last counted as moved (or first showed).
    std::array<std::optional<PadState>, kPads> seen{};
    uint32_t said = 0;

    static bool moved(const PadState& now, const PadState& then) {
        const std::pair<float, float> pairs[] = {
            {now.left_trigger, then.left_trigger}, {now.right_trigger, then.right_trigger},
            {now.left_x, then.left_x},             {now.left_y, then.left_y},
            {now.right_x, then.right_x},           {now.right_y, then.right_y},
        };
        if (now.buttons != then.buttons) return true;
        return std::any_of(std::begin(pairs), std::end(pairs),
                           [](const auto& p) { return std::fabs(p.first - p.second) > PAD_MOVE; });
    }

    PadState pick(const Pads& pads) {
        std::optional<size_t> first_moved;
        bool active_moved = false;
        lost = false;
        for (size_t i = 0; i < kPads; ++i) {
            const std::optional<PadState>& pad = pads[i];
            if (pad && seen[i]) {
                if (moved(*pad, *seen[i])) {
                    seen[i] = *pad;
                    active_moved |= slot_is(i);
                    if (!first_moved) first_moved = i;
                }
            } else if (pad) {
                seen[i] = *pad;
            } else {
                seen[i] = std::nullopt;
                if (slot_is(i)) slot = std::nullopt, lost = true;
            }
        }
        if (!active_moved && first_moved && !slot_is(*first_moved)) {
            slot = *first_moved;
            if (said < 16) {
                said += 1;
                const size_t shown = size_t(std::count_if(pads.begin(), pads.end(), [](const auto& p) { return p.has_value(); }));
                log(Level::Info, kTarget,
                    "pad: the title's pad is now this host pad (the one last moved) slot=" + std::to_string(*slot) +
                        " others=" + std::to_string(shown > 0 ? shown - 1 : 0));
            }
        }
        if (slot && pads[*slot]) return *pads[*slot];
        return PadState{};
    }

private:
    bool slot_is(size_t s) const { return slot && *slot == s; }
};

// The title's pad as the title sees it: gone from when the pad the player holds
// drops out until any pad is there or a key is pressed, so the title pauses and
// shows its own screen as on the console, instead of playing on with nobody at
// the pad. A player at the keys never loses it: only a pad moved later than the
// last key counts as held. VICIOUS_PAD_DROP=0: always there.
struct PadThere {
    bool gone = false, keys_last = true;

    // One look: the pads there, whether the title's own went just now, whether a
    // pad moved and whether a key is down. True while the title has its pad.
    bool look(const Pads& pads, bool lost, bool moved, bool key) {
        if (key) keys_last = true;
        else if (moved) keys_last = false;
        if (lost && !keys_last) gone = true;
        if (key || std::any_of(pads.begin(), pads.end(), [](const auto& p) { return p.has_value(); })) gone = false;
        return !gone;
    }
};

// Windows' Sticky Keys shortcut (Shift five times opens its window over the
// game): off, in memory only, from the first Shift pressed in our window until
// another window is in front or the game ends (or stops with a fault), then as
// it was. Someone who has Sticky Keys on keeps them, shortcut and all.
class StickyShortcut {
public:
    // Under the poll's lock; `back` also from the end of the process.
    void look(bool in_front, bool shift) {
        if (!in_front) back();
        else if (shift && !off_.load(std::memory_order_relaxed)) take();
    }
    void back() {
        if (!off_.exchange(false, std::memory_order_acq_rel)) return;
        STICKYKEYS as_was = was_;
        SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof as_was, &as_was, 0);
    }

private:
    void take() {
        STICKYKEYS now{};
        now.cbSize = sizeof now;
        if (!SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof now, &now, 0)) return;
        if ((now.dwFlags & SKF_STICKYKEYSON) || !(now.dwFlags & SKF_HOTKEYACTIVE)) return;
        was_ = now;
        now.dwFlags &= ~DWORD(SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY);
        if (SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof now, &now, 0)) off_.store(true, std::memory_order_release);
    }

    std::atomic<bool> off_{false};
    STICKYKEYS was_{};
};
StickyShortcut sticky_shortcut;

// A pad with the keyboard's stand-in state on top: its buttons added, and a
// trigger or stick the keys drive taking the keys' value while held.
PadState with_keys(const PadState& pad, const PadState& keys) {
    const auto either = [](float pad, float key) { return key != 0.0f ? key : pad; };
    PadState p;
    p.buttons = pad.buttons | keys.buttons;
    p.left_trigger = either(pad.left_trigger, keys.left_trigger);
    p.right_trigger = either(pad.right_trigger, keys.right_trigger);
    p.left_x = either(pad.left_x, keys.left_x);
    p.left_y = either(pad.left_y, keys.left_y);
    p.right_x = either(pad.right_x, keys.right_x);
    p.right_y = either(pad.right_y, keys.right_y);
    return p;
}

// The performance panel's key, F1: each press shows or hides the panel. The
// title is not given the key.
Keys perf_key(Keys keys) {
    constexpr uint8_t F1 = 0x70;
    static std::atomic<bool> was_held{false};
    const bool held = holds(keys, F1);
    if (was_held.exchange(held, std::memory_order_relaxed) != held && held) vicious_gpu_perf_toggle();
    std::erase_if(keys, [](const KeyState& k) { return k.virtual_key == F1; });
    return keys;
}

// Diagnostics: F7 captures the next frame with its targets; F8, while the
// pass recorder is on, starts or stops its continuous recording; F9 starts
// or stops the settings sweep. The title is not given a key taken here.
// VICIOUS_PRESS_AT=F5@20,F5@40: these keys go down by themselves, for a fifth
// of a second, so many seconds after play has begun.
void press_at(Keys& keys) {
    struct Press {
        uint8_t key;
        double at;
    };
    static const auto asked = [] {
        std::vector<Press> v;
        std::string_view s;
        const std::string text = utf8(env_wide(L"VICIOUS_PRESS_AT"));
        for (s = text; !s.empty();) {
            const size_t end = s.find(',');
            const std::string one(s.substr(0, end));
            unsigned key = 0;
            double at = 0.0;
            if (sscanf_s(one.c_str(), "F%u@%lf", &key, &at) == 2 && key >= 1 && key <= 12) v.push_back({static_cast<uint8_t>(0x6F + key), at});
            s = end == std::string_view::npos ? std::string_view() : s.substr(end + 1);
        }
        return v;
    }();
    static std::optional<std::chrono::steady_clock::time_point> begun;
    if (asked.empty()) return;
    const auto now = std::chrono::steady_clock::now();
    if (!begun) {
        if (look::menu_or_paused() != nullptr) return;
        begun = now;
    }
    const double s = std::chrono::duration<double>(now - *begun).count();
    for (const auto& [key, at] : asked)
        if (s >= at && s < at + 0.2) {
            KeyState k{};
            k.virtual_key = key;
            keys.push_back(k);
        }
}

Keys record_keys(Keys keys) {
    constexpr uint8_t kKeys[3] = {0x76, 0x77, 0x78};
    static std::atomic<bool> was_held[3] = {false, false, false};
    const bool taken[3] = {true, vicious_gpu_passrec_on() != 0, true};
    for (uint32_t i = 0; i < 3; ++i) {
        if (!taken[i]) continue;
        const bool held = holds(keys, kKeys[i]);
        if (was_held[i].exchange(held, std::memory_order_relaxed) != held && held) {
            if (i == 0)
                vicious_gpu_capture_key();
            else if (i == 1)
                vicious_gpu_passrec_key();
            else
                vicious_hle_options_sweep_key();
        }
    }
    std::erase_if(keys, [&](const KeyState& k) {
        for (uint32_t i = 0; i < 3; ++i)
            if (taken[i] && k.virtual_key == kKeys[i]) return true;
        return false;
    });
    return keys;
}

// Diagnostics: F6 or Numpad 0 picks what is under the reticle
// (cpp\gpu\diag\pick.cpp). The title is not given either key.
Keys pick_keys(Keys keys) {
    if (vicious_gpu_pick_on() == 0) return keys;
    constexpr uint8_t F6 = 0x75, NUMPAD0 = 0x60;
    static std::atomic<bool> was_held{false};
    const bool held = holds(keys, F6) || holds(keys, NUMPAD0);
    if (was_held.exchange(held, std::memory_order_relaxed) != held && held) vicious_gpu_pick_key();
    std::erase_if(keys, [](const KeyState& k) { return k.virtual_key == F6 || k.virtual_key == NUMPAD0; });
    return keys;
}

// The achievements' page's actions (its bits; FROM_PAD: the pad holds some).
constexpr uint32_t kMenuUp = 1, kMenuDown = 2, kMenuLeft = 4, kMenuRight = 8, kMenuBack = 0x20, kMenuPrevPage = 0x40,
                   kMenuNextPage = 0x80, kMenuFromPad = 0x800, kMenuAchievements = 0x1000;

// The page's share of a poll: the actions held on the host's pads (joined)
// and keyboard. While it takes the input the title gets a pad at rest and no
// keys.
void menu_input(PadState& pad, Keys& keys) {
    // Virtual keys: F3, the arrows, Escape, Tab (with Shift: back), Q and E,
    // Page Up and Down.
    constexpr KeyButton kKeys[10] = {
        {0x72, kMenuAchievements}, {0x26, kMenuUp},       {0x28, kMenuDown},     {0x25, kMenuLeft},     {0x27, kMenuRight},
        {0x1B, kMenuBack},         {0x51, kMenuPrevPage}, {0x45, kMenuNextPage}, {0x21, kMenuPrevPage}, {0x22, kMenuNextPage},
    };
    constexpr std::pair<uint32_t, uint32_t> kButtons[7] = {
        {UP, kMenuUp},     {DOWN, kMenuDown},              {LEFT, kMenuLeft},
        {RIGHT, kMenuRight}, {B, kMenuBack}, {LEFT_SHOULDER, kMenuPrevPage}, {RIGHT_SHOULDER, kMenuNextPage},
    };
    uint32_t held = 0;
    for (const auto& [vk, action] : kKeys)
        if (holds(keys, vk)) held |= action;
    if (holds(keys, 0x09))
        held |= holds(keys, 0x10) || holds(keys, 0xA0) || holds(keys, 0xA1) ? kMenuPrevPage : kMenuNextPage;
    uint32_t from_pad = 0;
    for (const auto& [bit, action] : kButtons)
        if (pad.buttons & bit) from_pad |= action;
    // The left stick as a d-pad.
    if (pad.left_y > 0.5f) from_pad |= kMenuUp;
    if (pad.left_y < -0.5f) from_pad |= kMenuDown;
    if (pad.left_x < -0.5f) from_pad |= kMenuLeft;
    if (pad.left_x > 0.5f) from_pad |= kMenuRight;
    held |= from_pad;
    if (from_pad != 0) held |= kMenuFromPad;
    const bool anything = !keys.empty() || pad.pressed();
    const bool taken = vicious_hle_options_input(held, anything ? 1 : 0) != 0;
    bindings::menu_open.store(taken, std::memory_order_relaxed);
    if (taken) {
        pad = PadState{};
        keys.clear();
    }
}

struct Hub;
struct Device;

// What a device says about itself. The title reads `id` (+0x20); the rest
// follows the public layout and is zero where we have nothing to say.
struct DeviceInfo {
    uint32_t size;
    uint16_t vendor, product, revision;
    uint8_t interface_number, collection;
    uint16_t usage[2];
    uint16_t versions[8];
    uint8_t id[32];
    uint8_t root_id[32];
    int32_t family;
    uint32_t capabilities;
    uint32_t supported_input;
    uint32_t rumble_motors;
    // Counts and optional detail pointers.
    uint64_t rest[26];
};
static_assert(offsetof(DeviceInfo, id) == 0x20 && offsetof(DeviceInfo, rest) == 0x70);

uint32_t kind_of(size_t index) { return index == kKeyboard ? KEYBOARD_KIND : GAMEPAD_KIND; }

// The input object; one per hub.
struct Object {
    const void* const* vtable;
    Hub* hub;
};

struct Device {
    const void* const* vtable;
    Hub* hub;
    size_t index;
    DeviceInfo info;
};

struct Reading {
    const void* const* vtable;
    std::atomic<uint32_t> refs;
    const Device* device;
    uint64_t sequence;
    uint64_t timestamp;
    std::variant<PadState, Keys> value;

    uint32_t kind() const { return std::holds_alternative<PadState>(value) ? GAMEPAD_KIND : KEYBOARD_KIND; }
};

uint32_t WINAPI reading_add_ref(Reading* r) { return r->refs.fetch_add(1, std::memory_order_relaxed) + 1; }
uint32_t WINAPI reading_release(Reading* r) {
    const uint32_t left = r->refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (left == 0) delete r;
    return left;
}

using DeviceCallback = void(WINAPI*)(uint64_t, void*, const Device*, uint64_t, uint32_t, uint32_t);

struct Registration {
    uint64_t token;
    // One device's address, or 0 for any.
    uintptr_t device;
    uint32_t kind, status;
    void* context;
    DeviceCallback callback;
};

struct Event {
    Registration registration;
    size_t device;
    uint64_t timestamp;
    uint32_t current, previous;
};

struct Slot {
    bool connected = false;
    uint64_t sequence = 0;
    // Each holds a reference.
    std::deque<Reading*> history;
};

extern const void* const kInput[22];
extern const void* const kDevice[21];
extern const void* const kReading[25];

constexpr uint64_t RUMBLE_SET = uint64_t(1) << 48;

struct State {
    Slot slots[kDevices];
    std::vector<Registration> callbacks;
    // Asynchronous enumerations, delivered by the next poll.
    std::vector<Event> pending;
    // Device callbacks running now: token and thread.
    std::vector<std::pair<uint64_t, std::thread::id>> running;
    // Key and mouse-button presses kept until the title reads the pad (Taps).
    Taps taps;
};

// The keyboard's keys held down. A look at every key is a call of Windows' for
// each, 0.2 ms in all, on the thread the title asks from. So:
// - Windows says when the last key, button or mouse move was. While that is
//   the same as at a look that came well after it, no key has changed, and the
//   last look's keys are the ones held.
// - The title's own ask goes over the keys that were down and those that press
//   the pad; the poll thread looks at every key once our windows had a message
//   of one (the mouse alone moves none), else over the same few.
class Keyboard {
public:
    // The keys held while our process has the focus, none without it.
    const Keys& look(bool polled) {
        if (!focused()) {
            down_.clear();
            settled_ = false;
            return down_;
        }
        LASTINPUTINFO last{sizeof last, 0};
        const bool told = GetLastInputInfo(&last) != 0;
        const DWORD at = GetTickCount();
        // (Whatever Windows says, every key is looked at a few times a second.)
        const bool long_ago = at - looked_ >= kLongest;
        if (told && settled_ && last.dwTime == input_ && !(polled && long_ago)) return down_;
        const uint32_t messages = key_messages.load(std::memory_order_acquire);
        const bool every = polled && (long_ago || messages != messages_);
        const auto asked = std::chrono::steady_clock::now();
        Keys now_down;
        const auto ask = [&](int vk) {
            if (GetAsyncKeyState(vk) >= 0) return;
            KeyState k;
            k.scan_code = MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC_EX);
            k.virtual_key = uint8_t(vk);
            // shortcut: no characters (code point 0); the title reads scan
            // codes and virtual keys only.
            now_down.push_back(k);
        };
        // No mouse buttons (below 0x08), and Shift, Ctrl and Alt by side only,
        // as devices report them.
        if (every) {
            for (int vk = 0x08; vk <= 0xFE; ++vk)
                if (vk < 0x10 || vk > 0x12) ask(vk);
            looked_ = at;
            messages_ = messages;
        } else {
            std::array<bool, 256> wanted{};
            for (const KeyState& k : down_) wanted[k.virtual_key] = true;
            for (const uint8_t vk : pad_keys()) wanted[vk] = true;
            for (int vk = 0x08; vk <= 0xFE; ++vk)
                if (wanted[size_t(vk)]) ask(vk);
        }
        settled_ = polled && messages == messages_ && told && at - last.dwTime >= kSettled;
        input_ = last.dwTime;
        down_ = std::move(now_down);
        counts::key_look(std::chrono::steady_clock::now() - asked);
        return down_;
    }

private:
    // Windows' time of the last input moves in steps of its tick, up to 16 ms:
    // a look this long after it has seen all of that input.
    static constexpr DWORD kSettled = 40;
    static constexpr DWORD kLongest = 250;

    // The keys that press the title's pad now.
    static const std::vector<uint8_t>& pad_keys() {
        if (bindings::enabled()) return bindings::keyboard_keys();
        static const std::vector<uint8_t> stand_in = [] {
            std::vector<uint8_t> out{'Z', 'C', 'A', 'D', 'W', 'S', 'J', 'L', 'I', 'K'};
            for (const auto& [vk, bit] : kFallbackButtons) out.push_back(vk);
            return out;
        }();
        static const std::vector<uint8_t> none;
        return host_pad_used.load(std::memory_order_relaxed) ? none : stand_in;
    }

    Keys down_;
    // Windows' time of the last input at the last look, and whether that look
    // came long enough after it.
    DWORD input_ = 0;
    bool settled_ = false;
    // When every key was last looked at, and the windows' key messages by then.
    DWORD looked_ = 0;
    uint32_t messages_ = 0;
};

struct Hub {
    Object object;
    Device devices[kDevices];
    // The host's pads and keyboard (both under poll_lock).
    std::unique_ptr<Source> source;
    Keyboard keyboard;
    // Sets motor speeds on the host; taken by the rumble thread alone.
    Rumbler rumbler;
    // The motor levels the title asked for last and the rumble thread has
    // not set yet: RUMBLE_SET, the left trigger's level << 40 and the right's
    // << 32 (8 bits each), the low motor's << 16, the high's.
    std::atomic<uint64_t> rumble{0};
    // The rumble thread's alone: the levels the title holds, and whether a
    // window of ours was in front the last time.
    uint64_t rumble_held = 0;
    bool rumble_front = true;
    // One host read at a time (the poll thread's, and the title's on
    // demand): a later read never lands in the state before an earlier one.
    std::mutex poll_lock;
    // Which host pad is the title's (under poll_lock).
    ActivePad active;
    PadThere pad_there;
    ClickTriggers click_triggers;
    // When the last host read began (steady clock ticks).
    std::atomic<int64_t> read_at{0};
    std::mutex state_lock;
    State state;
    // A device callback returned.
    std::condition_variable returned;

    std::optional<size_t> index(const void* device) const {
        for (size_t i = 0; i < kDevices; ++i)
            if (device == &devices[i]) return i;
        return std::nullopt;
    }

    bool matches(const Registration& r, size_t index) const {
        return (kind_of(index) & r.kind) != 0 && (r.device == 0 || r.device == uintptr_t(&devices[index]));
    }

    static Event event(const Registration& r, size_t device, uint64_t timestamp, uint32_t current, uint32_t previous) {
        return Event{r, device, timestamp, current, previous};
    }

    // Sets on the host the newest motor levels the title asked for since the
    // last time, on every host pad: they are all the one pad's. Without a
    // window of ours in front the motors rest, as the pads read untouched;
    // back in front they run at what the title holds by then.
    void set_rumble() {
        const uint64_t wanted = rumble.exchange(0, std::memory_order_relaxed);
        if (wanted & RUMBLE_SET) rumble_held = wanted;
        const bool front = focused();
        const bool turned = front != rumble_front;
        rumble_front = front;
        if (!turned && (!front || !(wanted & RUMBLE_SET))) return;
        const uint64_t levels = front ? rumble_held : 0;
        // Nothing held: nothing to stop or to start again.
        if (turned && (rumble_held & ~RUMBLE_SET) == 0 && !(wanted & RUMBLE_SET)) return;
        for (size_t slot = 0; slot < kPads; ++slot)
            rumbler(slot, Motors{uint16_t(levels >> 16), uint16_t(levels), uint16_t(uint8_t(levels >> 40) * 257),
                                 uint16_t(uint8_t(levels >> 32) * 257)});
    }

    // Reads the host once; device callbacks run on the calling thread.
    void poll() {
        std::vector<Event> events;
        {
            std::lock_guard p(poll_lock);
            events = read_host(true);
        }
        deliver(std::move(events));
    }

    // Whether the last host read began more than kFresh ago.
    bool stale() const {
        const int64_t t = std::chrono::steady_clock::now().time_since_epoch().count();
        return t - read_at.load(std::memory_order_relaxed) >
               std::chrono::duration_cast<std::chrono::steady_clock::duration>(kFresh).count();
    }

    // Before the title reads: the host read again when the last read is more
    // than kFresh old, so the title's reading is at most about 1 ms old
    // instead of up to a poll period (kPoll). The callbacks this read finds
    // wait for the poll thread (state.pending): none runs inside the title's
    // call. While the poll thread is reading the host the title does not wait
    // for it: it takes the reading there is.
    void refresh() {
        if (!stale()) return;
        std::vector<Event> events;
        {
            std::unique_lock p(poll_lock, std::try_to_lock);
            if (!p || !stale()) return;
            events = read_host(false);
        }
        if (events.empty()) return;
        std::lock_guard g(state_lock);
        state.pending.insert(state.pending.begin(), std::make_move_iterator(events.begin()),
                             std::make_move_iterator(events.end()));
    }

    // One host read into the state, under poll_lock: the events it makes.
    // `every_key`: the keyboard's every key is looked at (Keyboard).
    std::vector<Event> read_host(bool every_key) {
        read_at.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
        counts::poll_begins();
        Pads pads;
        for (size_t slot = 0; slot < kPads; ++slot) pads[slot] = source->pad(slot);
        Keys keys = keyboard.look(every_key);
        counts::host_pads(pads, now());
        // Pads count only while a window of ours is in front: alt-tabbed away
        // they stay connected but read as untouched.
        const bool in_front = focused();
        if (!in_front)
            for (std::optional<PadState>& p : pads)
                if (p) *p = PadState{};
        static const bool diagnostics = vicious_hle_diagnostics() != 0;
        if (diagnostics) {
            press_at(keys);
            keys = pick_keys(record_keys(std::move(keys)));
        }
        keys = perf_key(std::move(keys));
        PadState pad = active.pick(pads);
        static const bool drops = utf8(env_wide(L"VICIOUS_PAD_DROP")) != "0";
        const bool has_pad = pad_there.look(pads, active.lost, ActivePad::moved(pad, PadState{}), in_front && !keys.empty());
        const bool there = has_pad || !drops;
        sticky_shortcut.look(in_front, std::any_of(keys.begin(), keys.end(), [](const KeyState& k) {
            return k.virtual_key == VK_SHIFT || k.virtual_key == VK_LSHIFT || k.virtual_key == VK_RSHIFT;
        }));
        menu_input(pad, keys);
        // While the free camera flies the title gets the look alone.
        const bool free_camera = freecam::take(pad, keys, in_front);
        bindings::first_person_key(keys);
        static const bool clicks = utf8(env_wide(L"VICIOUS_CLICK_TRIGGERS")) == "1";
        if (clicks)
            for (size_t i = 0; i < kPads; ++i)
                if (!pads[i]) click_triggers.between[i] = false;
        if (clicks && active.slot && !look::menu_or_paused()) pad = click_triggers.of(pad, *active.slot);
        if (const Feel& feel = Feel::chosen(); !feel.plain() && !look::menu_or_paused() && !look::radial_wheel_active()) pad = feel.of(pad);
        // The keyboard's and mouse's presses on the pad: from bindings.ini
        // when it is on (bindings.cpp), with a host pad or without; else the
        // fixed table's keys until a host pad has pressed something (with a
        // pad in the user's hands the keyboard is a keyboard).
        PadState typed;
        if (const std::optional<PadState> bound = bindings::sample(keys)) {
            typed = *bound;
            bindings::title_keys(keys);
        } else if (!host_pad_used.load(std::memory_order_relaxed)) typed = fallback(keys);
        if (free_camera) freecam::look_only(typed);
        skipgate::pass(pad, typed, keys);
        startpress::pass(pad, typed, keys, skipgate::requests());
        unpause::pass(pad, typed, keys, skipgate::requests());
        std::vector<Event> events;
        {
            // The title's reads take this lock: only the two states go in under it.
            std::lock_guard g(state_lock);
            const uint64_t at = now();
            events = std::exchange(state.pending, {});
            // Presses shorter than a title frame are shown one by one (Taps).
            typed = state.taps.poll(
                typed, bindings::enabled() && in_front && !bindings::menu_open.load(std::memory_order_relaxed), at,
                bindings::made_taps());
            update(kPad, with_keys(pad, typed), at, events, there);
            update(kKeyboard, std::move(keys), at, events);
        }
        counts::polled();
        return events;
    }

    // Records a device's state: a reading when it changed, callbacks when
    // the device came or went (`there`; the keyboard never goes).
    void update(size_t index, std::variant<PadState, Keys> value, uint64_t at, std::vector<Event>& events, bool there = true) {
        Slot& slot = state.slots[index];
        const bool was = slot.connected;
        slot.connected = there;
        if (!there) {
        } else if (!was || slot.history.empty() || slot.history.back()->value != value) {
            slot.sequence += 1;
            if (std::holds_alternative<PadState>(value)) counts::changed(index, slot.sequence, at);
            if (slot.history.size() == kHistory) {
                reading_release(slot.history.front());
                slot.history.pop_front();
            }
            slot.history.push_back(new Reading{kReading, {1}, &devices[index], slot.sequence, at, std::move(value)});
        }
        if (was != slot.connected) {
            log(there ? Level::Debug : Level::Info, kTarget,
                "input device: connection changed device=" + std::to_string(index) +
                    " connected=" + (was ? "false" : "true"));
            const uint32_t current = was ? 0 : STATUS_CONNECTED, previous = was ? STATUS_CONNECTED : 0;
            for (const Registration& r : state.callbacks)
                if (matches(r, index) && (r.status & STATUS_CONNECTED) != 0)
                    events.push_back(event(r, index, at, current, previous));
        }
    }

    // Runs callbacks, never under our lock: they call back into us. One
    // unregistered since the event was taken does not run, and
    // UnregisterCallback waits for one that runs.
    void deliver(std::vector<Event> events) {
        const std::thread::id me = std::this_thread::get_id();
        for (const Event& e : events) {
            const Registration& r = e.registration;
            {
                std::lock_guard g(state_lock);
                if (std::none_of(state.callbacks.begin(), state.callbacks.end(),
                                 [&](const Registration& c) { return c.token == r.token; }))
                    continue;
                state.running.emplace_back(r.token, me);
            }
            r.callback(r.token, r.context, &devices[e.device], e.timestamp, e.current, e.previous);
            {
                std::lock_guard g(state_lock);
                const auto it = std::find(state.running.begin(), state.running.end(), std::pair(r.token, me));
                if (it != state.running.end()) {
                    *it = state.running.back();
                    state.running.pop_back();
                }
            }
            returned.notify_all();
        }
    }
};

Hub* new_hub(std::unique_ptr<Source> source) {
    Hub* hub = new Hub();
    hub->object = Object{kInput, hub};
    for (size_t i = 0; i < kDevices; ++i) {
        Device& d = hub->devices[i];
        d.vtable = kDevice;
        d.hub = hub;
        d.index = i;
        d.info = DeviceInfo{};
        d.info.size = sizeof(DeviceInfo);
        std::memcpy(d.info.id, "vicious", 7);
        d.info.id[31] = uint8_t(i + 1);
        std::memcpy(d.info.root_id, d.info.id, 32);
        d.info.supported_input = kind_of(i);
        // Low and high frequency, the left and the right trigger: the console's
        // pad has all four.
        d.info.rumble_motors = i == kPad ? 0xF : 0;
    }
    hub->rumbler = source->rumbler();
    hub->source = std::move(source);
    return hub;
}

void name_thread(const char* name) { vicious::hle::thread_name(name, std::strlen(name)); }

// A hub over the host's input, polled from now on.
Hub* start(std::unique_ptr<Source> source) {
    Hub* hub = new_hub(std::move(source));
    if (vicious_hle_diagnostics() != 0) {
        vicious_gpu_hostdev_on_every_report(&counts::report);
        vicious_gpu_queue_on_present([](void*) { counts::presented(); }, nullptr);
    }
    hub->poll();
    std::thread([hub] {
        name_thread("gameinput: poll");
        vicious_hle_placement_title_thread();
        while (true) {
            std::this_thread::sleep_for(kPoll);
            hub->poll();
        }
    }).detach();
    std::thread([hub] {
        name_thread("gameinput: rumble");
        while (true) {
            std::this_thread::sleep_for(kPoll);
            hub->set_rumble();
        }
    }).detach();
    return hub;
}

// ---- XInput, the host's pads without SDL --------------------------------------------------

// Asking XInput about an empty slot is slow (up to 67 ms), so a thread of
// its own does it, this often; the poll thread asks only about slots with a
// pad.
constexpr auto kEmptySlotRecheck = std::chrono::seconds(1);
// Per host slot: a pad was there when it was last asked about.
std::atomic<bool> xinput_connected[kPads];
// A trigger pressed past this counts as down in the edge lines.
constexpr uint8_t kTriggerDown = 128;

struct PadButton {
    uint16_t host;
    uint32_t button;
};
constexpr PadButton kXinputButtons[14] = {
    {XINPUT_GAMEPAD_START, MENU},
    {XINPUT_GAMEPAD_BACK, VIEW},
    {XINPUT_GAMEPAD_A, A},
    {XINPUT_GAMEPAD_B, B},
    {XINPUT_GAMEPAD_X, X},
    {XINPUT_GAMEPAD_Y, Y},
    {XINPUT_GAMEPAD_DPAD_UP, UP},
    {XINPUT_GAMEPAD_DPAD_DOWN, DOWN},
    {XINPUT_GAMEPAD_DPAD_LEFT, LEFT},
    {XINPUT_GAMEPAD_DPAD_RIGHT, RIGHT},
    {XINPUT_GAMEPAD_LEFT_SHOULDER, LEFT_SHOULDER},
    {XINPUT_GAMEPAD_RIGHT_SHOULDER, RIGHT_SHOULDER},
    {XINPUT_GAMEPAD_LEFT_THUMB, LEFT_STICK},
    {XINPUT_GAMEPAD_RIGHT_THUMB, RIGHT_STICK},
};

// Asks XInput about every slot that had no pad when last asked.
void empty_slots() {
    for (DWORD slot = 0; slot < kPads; ++slot) {
        if (xinput_connected[slot].load(std::memory_order_relaxed)) continue;
        XINPUT_STATE state{};
        const auto asked = std::chrono::steady_clock::now();
        const bool found = XInputGetState(slot, &state) == 0;
        counts::get_state(std::chrono::steady_clock::now() - asked, false);
        xinput_connected[slot].store(found, std::memory_order_relaxed);
    }
}

class Host final : public Source {
public:
    std::optional<PadState> pad(size_t slot) override {
        // The slots are asked about once here, so that the first poll sees
        // the pads there are, then by a thread of their own.
        static std::once_flag once;
        std::call_once(once, [] {
            empty_slots();
            std::thread([] {
                name_thread("gameinput: empty slots");
                while (true) {
                    std::this_thread::sleep_for(kEmptySlotRecheck);
                    empty_slots();
                }
            }).detach();
        });
        if (!xinput_connected[slot].load(std::memory_order_relaxed)) return std::nullopt;
        XINPUT_STATE state{};
        const auto asked = std::chrono::steady_clock::now();
        const bool failed = XInputGetState(DWORD(slot), &state) != 0;
        counts::get_state(std::chrono::steady_clock::now() - asked, !failed);
        if (failed) {
            xinput_connected[slot].store(false, std::memory_order_relaxed);
            packets_.gone(slot);
            return std::nullopt;
        }
        const XINPUT_GAMEPAD& g = state.Gamepad;
        const uint32_t down = uint32_t(g.wButtons) | uint32_t(g.bLeftTrigger >= kTriggerDown) << 16 |
                              uint32_t(g.bRightTrigger >= kTriggerDown) << 17;
        const PadState pad = from_xinput(g.wButtons, g.bLeftTrigger, g.bRightTrigger, g.sThumbLX, g.sThumbLY,
                                         g.sThumbRX, g.sThumbRY);
        packets_.read(slot, state.dwPacketNumber, down, pad);
        return pad;
    }

    Rumbler rumbler() override {
        // XInput has no trigger motors.
        return [](size_t slot, const Motors& motors) {
            // Every slot is asked to rumble; XInput is slow on an empty one.
            if (!xinput_connected[slot].load(std::memory_order_relaxed)) return;
            XINPUT_VIBRATION speeds{motors.low, motors.high};
            const auto asked = std::chrono::steady_clock::now();
            XInputSetState(DWORD(slot), &speeds);
            counts::set_state(std::chrono::steady_clock::now() - asked);
        };
    }

private:
    Packets packets_;
};

// The host's input: pads from SDL when it starts, else from XInput; the
// keyboard either way.
std::unique_ptr<Source> host() {
    std::string why;
    if (std::unique_ptr<Source> sdl = sdl_start(why)) return sdl;
    log(Level::Warn, kTarget, "host pads: from XInput, which sees no DualShock 4 or DualSense: " + why);
    return std::make_unique<Host>();
}

Hub* the_hub() {
    static Hub* hub = start(script_wrap(host()));
    return hub;
}

// ---- The API ------------------------------------------------------------------------------

using Out = const void**;

Hub* hub_of(const Object* self) { return self->hub; }

// Clears a COM out pointer and returns `hr`.
HRESULT_ fail(Out out, HRESULT_ hr) {
    if (out) *out = nullptr;
    return hr;
}

// Gives the title a reference to `reading`, or fails as with none.
HRESULT_ hand(Out out, Reading* reading) {
    if (!out) return E_INVALIDARG_;
    if (!reading) return fail(out, READING_NOT_FOUND);
    reading_add_ref(reading);
    *out = reading;
    return S_OK_;
}

HRESULT_ WINAPI no_interface(const void*, const void*, Out out) {
    log(Level::Warn, kTarget, "input: QueryInterface not implemented");
    return fail(out, E_NOINTERFACE_);
}
// The input object and devices live as long as the process.
uint32_t WINAPI add_ref(const void*) { return 1; }

uint64_t WINAPI timestamp(const Object*) {
    counts::timestamp();
    return now();
}

// Counts what a reading call on `device` answers (counts.cpp). Under the
// state's lock.
void counted(const State& state, std::optional<size_t> device, const Reading* found, bool current) {
    if (!found) {
        counts::failed(device, false);
        return;
    }
    if (std::holds_alternative<PadState>(found->value)) {
        const size_t index = found->device->index;
        counts::pad_reading(index, found->sequence, found->timestamp, state.slots[index].sequence, current);
    }
}

std::string debug_option(std::optional<size_t> v) { return v ? "Some(" + std::to_string(*v) + ")" : "None"; }

HRESULT_ WINAPI current_reading(const Object* self, uint32_t kind, const Device* device, Out out) {
    Hub* hub = hub_of(self);
    const std::optional<size_t> index = hub->index(device);
    counts::call(counts::Call::Current, index);
    hub->refresh();
    std::lock_guard g(hub->state_lock);
    const State& state = hub->state;
    const auto newest = [&](size_t i) -> Reading* {
        const auto& h = state.slots[i].history;
        return !h.empty() && (h.back()->kind() & kind) != 0 ? h.back() : nullptr;
    };
    Reading* found = nullptr;
    if (!device) {
        for (size_t i = 0; i < kDevices; ++i) {
            if (!state.slots[i].connected) continue;
            Reading* r = newest(i);
            // The latest timestamp; the later device on a tie.
            if (r && (!found || r->timestamp >= found->timestamp)) found = r;
        }
    } else {
        if (!index) return fail(out, E_INVALIDARG_);
        if (!state.slots[*index].connected) return fail(out, DEVICE_DISCONNECTED);
        found = newest(*index);
    }
    if (enabled(Level::Trace, kTarget))
        log(Level::Trace, kTarget,
            "input: current reading kind=" + hex(kind) + " device=" + debug_option(index) +
                (found ? " sequence=" + std::to_string(found->sequence) : std::string()));
    counted(state, index, found, true);
    const HRESULT_ result = hand(out, found);
    // What this reading showed was seen (Taps).
    if (result == S_OK_)
        if (const PadState* pad = std::get_if<PadState>(&found->value)) hub->state.taps.read(*pad);
    return result;
}

// The reading after (`forward`) or before `reference` on its device.
HRESULT_ relative(const Object* self, const Reading* reference, uint32_t kind, const Device* device, Out out,
                  bool forward) {
    if (!reference) return fail(out, E_INVALIDARG_);
    Hub* hub = hub_of(self);
    const std::optional<size_t> index = hub->index(reference->device);
    counts::call(forward ? counts::Call::Next : counts::Call::Previous, index);
    // shortcut: with no device given only the reference's device is walked,
    // not every device's readings in time order; the title walks only
    // keyboard readings (one device) and the current pad's previous one.
    if (!index) return fail(out, E_INVALIDARG_);
    if (device && device != reference->device) return fail(out, E_INVALIDARG_);
    std::lock_guard g(hub->state_lock);
    const auto& history = hub->state.slots[*index].history;
    if (history.empty() || reference->sequence < history.front()->sequence) {
        counts::failed(index, true);
        static core::Look lost;
        lost.seen(kTarget, "readings let go before the title walked to them", [&] { return " device=" + std::to_string(*index); });
        return fail(out, REFERENCE_TOO_OLD);
    }
    // A device's readings are of one kind and numbered without a gap: the one
    // next to `reference` is where its number says.
    const uint64_t at = reference->sequence - history.front()->sequence + (forward ? 1 : uint64_t(-1));
    Reading* found = at < history.size() && (history[size_t(at)]->kind() & kind) != 0 ? history[size_t(at)] : nullptr;
    counted(hub->state, index, found, false);
    return hand(out, found);
}
HRESULT_ WINAPI next_reading(const Object* self, const Reading* reference, uint32_t kind, const Device* device,
                             Out out) {
    return relative(self, reference, kind, device, out, true);
}
HRESULT_ WINAPI previous_reading(const Object* self, const Reading* reference, uint32_t kind, const Device* device,
                                 Out out) {
    return relative(self, reference, kind, device, out, false);
}
// The device's reading at `time`, among those still kept.
HRESULT_ WINAPI temporal_reading(const Object* self, uint64_t time, const Device* device, Out out) {
    Hub* hub = hub_of(self);
    const std::optional<size_t> index = hub->index(device);
    counts::call(counts::Call::Temporal, index);
    if (!index) return fail(out, E_INVALIDARG_);
    std::lock_guard g(hub->state_lock);
    const auto& history = hub->state.slots[*index].history;
    Reading* found = nullptr;
    for (auto it = history.rbegin(); it != history.rend(); ++it)
        if ((*it)->timestamp <= time) {
            found = *it;
            break;
        }
    counted(hub->state, index, found, false);
    return hand(out, found);
}

std::atomic<uint64_t> next_token{1};

HRESULT_ token(uint64_t* out) {
    if (out) *out = next_token.fetch_add(1, std::memory_order_relaxed);
    return S_OK_;
}

// shortcut: reading callbacks never run; the title registers none (it polls).
HRESULT_ WINAPI register_reading(const Object*, const void*, uint32_t, float, void*, const void*, uint64_t* out) {
    log(Level::Warn, kTarget, "input: reading callbacks are never called");
    return token(out);
}

// Device callbacks run on our poll thread when a device comes or goes.
// Enumeration reports the devices already there: blocking on the caller's
// thread before we return (the title registers holding a lock its callback
// takes again), asynchronous on the next poll.
HRESULT_ WINAPI register_device(const Object* self, const Device* device, uint32_t kind, uint32_t status,
                                uint32_t enumeration, void* context, DeviceCallback callback, uint64_t* out) {
    if (!callback) return E_INVALIDARG_;
    Hub* hub = hub_of(self);
    const Registration registration{next_token.fetch_add(1, std::memory_order_relaxed), uintptr_t(device), kind,
                                    status, context, callback};
    std::vector<Event> found;
    {
        std::lock_guard g(hub->state_lock);
        if (enumeration != 0 && (status & STATUS_CONNECTED) != 0) {
            const uint64_t at = now();
            for (size_t i = 0; i < kDevices; ++i)
                if (hub->state.slots[i].connected && hub->matches(registration, i))
                    found.push_back(Hub::event(registration, i, at, STATUS_CONNECTED, 0));
        }
        log(Level::Debug, kTarget,
            "input: device callback registered kind=" + hex(kind) + " enumeration=" + std::to_string(enumeration) +
                " devices=" + std::to_string(found.size()));
        hub->state.callbacks.push_back(registration);
        if (enumeration == ASYNC_ENUMERATION) {
            hub->state.pending.insert(hub->state.pending.end(), found.begin(), found.end());
            found.clear();
        }
    }
    if (out) *out = registration.token;
    hub->deliver(std::move(found));
    return S_OK_;
}
// Guide button and keyboard layout callbacks: neither ever changes here.
HRESULT_ WINAPI register_other(const Object*, const void*, void*, const void*, uint64_t* out) { return token(out); }

void forget(const Object* self, uint64_t token) {
    Hub* hub = hub_of(self);
    std::lock_guard g(hub->state_lock);
    std::erase_if(hub->state.callbacks, [&](const Registration& r) { return r.token == token; });
    std::erase_if(hub->state.pending, [&](const Event& e) { return e.registration.token == token; });
}
void WINAPI stop_callback(const Object* self, uint64_t token) { forget(self, token); }
// Stops the callback, then waits up to `timeout` µs for a call of it that
// is running; false on time-out, or from inside that callback (it cannot
// wait for itself), as documented. Either way it is never called again.
bool WINAPI unregister_callback(const Object* self, uint64_t token, uint64_t timeout) {
    forget(self, token);
    Hub* hub = hub_of(self);
    const std::thread::id me = std::this_thread::get_id();
    // A wait too long to name a moment waits without end.
    const bool endless = timeout >= (uint64_t(1) << 53);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(endless ? 0 : timeout);
    std::unique_lock g(hub->state_lock);
    while (true) {
        size_t running = 0;
        for (const auto& [t, thread] : hub->state.running) {
            if (t != token) continue;
            if (thread == me) return false;
            ++running;
        }
        if (running == 0) return true;
        if (endless) hub->returned.wait(g);
        else {
            if (std::chrono::steady_clock::now() >= deadline) return false;
            hub->returned.wait_until(g, deadline);
        }
    }
}

// Dispatcher and aggregate device: no title of ours asks for them.
HRESULT_ WINAPI create_dispatcher(const Object*, Out out) {
    log(Level::Warn, kTarget, "input: dispatcher not implemented");
    return fail(out, E_NOTIMPL_);
}
HRESULT_ WINAPI create_aggregate(const Object*, uint32_t, Out out) {
    log(Level::Warn, kTarget, "input: aggregate device not implemented");
    return fail(out, E_NOTIMPL_);
}
HRESULT_ WINAPI find_by_id(const Object* self, const uint8_t* id, Out out) {
    if (!id || !out) return fail(out, E_INVALIDARG_);
    for (const Device& d : hub_of(self)->devices)
        if (std::memcmp(d.info.id, id, 32) == 0) {
            *out = &d;
            return S_OK_;
        }
    return fail(out, DEVICE_NOT_FOUND);
}
// Lookup by object, platform handle or platform string: our devices have
// none of these.
HRESULT_ WINAPI find_device(const Object*, const void*, Out out) { return fail(out, DEVICE_NOT_FOUND); }
HRESULT_ WINAPI enable_oem_device(const Object*, uint16_t, uint16_t, uint8_t, uint8_t) { return S_OK_; }
void WINAPI set_focus_policy(const Object*, uint32_t) {}

const void* const kInput[22] = {
    reinterpret_cast<const void*>(&no_interface),         // 0x00
    reinterpret_cast<const void*>(&add_ref),              // 0x08 AddRef
    reinterpret_cast<const void*>(&add_ref),              // 0x10 Release
    reinterpret_cast<const void*>(&timestamp),            // 0x18
    reinterpret_cast<const void*>(&current_reading),      // 0x20
    reinterpret_cast<const void*>(&next_reading),         // 0x28
    reinterpret_cast<const void*>(&previous_reading),     // 0x30
    reinterpret_cast<const void*>(&temporal_reading),     // 0x38
    reinterpret_cast<const void*>(&register_reading),     // 0x40
    reinterpret_cast<const void*>(&register_device),      // 0x48
    reinterpret_cast<const void*>(&register_other),       // 0x50 guide button
    reinterpret_cast<const void*>(&register_other),       // 0x58 keyboard layout
    reinterpret_cast<const void*>(&stop_callback),        // 0x60
    reinterpret_cast<const void*>(&unregister_callback),  // 0x68
    reinterpret_cast<const void*>(&create_dispatcher),    // 0x70
    reinterpret_cast<const void*>(&create_aggregate),     // 0x78
    reinterpret_cast<const void*>(&find_by_id),           // 0x80
    reinterpret_cast<const void*>(&find_device),          // 0x88 by object
    reinterpret_cast<const void*>(&find_device),          // 0x90 by platform handle
    reinterpret_cast<const void*>(&find_device),          // 0x98 by platform string
    reinterpret_cast<const void*>(&enable_oem_device),    // 0xa0
    reinterpret_cast<const void*>(&set_focus_policy),     // 0xa8
};

const DeviceInfo* WINAPI device_info(const Device* self) { return &self->info; }
uint32_t WINAPI device_status(const Device* self) {
    std::lock_guard g(self->hub->state_lock);
    return self->hub->state.slots[self->index].connected ? STATUS_CONNECTED : 0;
}
// Slot 0x50: the levels of the two motors and of the two triggers' motors, 0 to
// 1 (host_sdl.cpp runs them on the pads there are).
void WINAPI set_rumble(const Device* self, const float* params) {
    if (self->index != kPad) return;
    const float low = params ? params[0] : 0.0f, high = params ? params[1] : 0.0f;
    const float left = params ? params[2] : 0.0f, right = params ? params[3] : 0.0f;
    // To u16: NaN is 0, the rest truncated toward zero.
    // The menu's vibration at 0 means none; the title scales the rest itself.
    const bool none = title_vibration.load(std::memory_order_relaxed) == 0;
    if (static core::Look sent; none && std::max({low, high, left, right}) > 0.0f)
        sent.seen(kTarget, "the title shakes the pad with its vibration at 0, left out");
    const auto speed = [none](float level) {
        if (none) return uint16_t(0);
        const float v = std::clamp(level, 0.0f, 1.0f) * vibration() * 65535.0f;
        return v != v ? uint16_t(0) : uint16_t(v);
    };
    // The call returns at once, as the API's does: the levels are left for
    // the rumble thread, which sets the newest on the host. The title calls
    // this from its input update; the host's call can block, and under the
    // source's lock it held up the readings as well.
    const auto asked = std::chrono::steady_clock::now();
    const uint64_t wanted = RUMBLE_SET | uint64_t(speed(left) >> 8) << 40 | uint64_t(speed(right) >> 8) << 32 |
                            uint64_t(speed(low)) << 16 | uint64_t(speed(high));
    self->hub->rumble.store(wanted, std::memory_order_relaxed);
    counts::rumble(std::chrono::steady_clock::now() - asked);
}

template <uint32_t kSlot>
HRESULT_ WINAPI unsupported(const void*) {
    log(Level::Warn, kTarget, "input device: method not implemented slot=" + hex(kSlot));
    return E_NOTIMPL_;
}

const void* const kDevice[21] = {
    reinterpret_cast<const void*>(&no_interface),       // 0x00
    reinterpret_cast<const void*>(&add_ref),            // 0x08 AddRef
    reinterpret_cast<const void*>(&add_ref),            // 0x10 Release
    reinterpret_cast<const void*>(&device_info),        // 0x18
    reinterpret_cast<const void*>(&device_status),      // 0x20
    reinterpret_cast<const void*>(&unsupported<0x28>),  // battery
    reinterpret_cast<const void*>(&unsupported<0x30>),  // force feedback
    reinterpret_cast<const void*>(&unsupported<0x38>),  //
    reinterpret_cast<const void*>(&unsupported<0x40>),  //
    reinterpret_cast<const void*>(&unsupported<0x48>),  // haptics
    reinterpret_cast<const void*>(&set_rumble),         // 0x50
    reinterpret_cast<const void*>(&unsupported<0x58>),  // input synchronization
    reinterpret_cast<const void*>(&unsupported<0x60>),  //
    reinterpret_cast<const void*>(&unsupported<0x68>),  // power off
    reinterpret_cast<const void*>(&unsupported<0x70>),  // raw device access
    reinterpret_cast<const void*>(&unsupported<0x78>),  //
    reinterpret_cast<const void*>(&unsupported<0x80>),  //
    reinterpret_cast<const void*>(&unsupported<0x88>),  //
    reinterpret_cast<const void*>(&unsupported<0x90>),  //
    reinterpret_cast<const void*>(&unsupported<0x98>),  //
    reinterpret_cast<const void*>(&unsupported<0xa0>),  //
};

uint32_t WINAPI input_kind(const Reading* self) { return self->kind(); }
uint64_t WINAPI sequence_number(const Reading* self, uint32_t kind) {
    return (self->kind() & kind) != 0 ? self->sequence : 0;
}
uint64_t WINAPI reading_timestamp(const Reading* self) { return self->timestamp; }
void WINAPI reading_device(const Reading* self, const Device** out) {
    if (out) *out = self->device;
}
uint32_t WINAPI key_count(const Reading* self) {
    const Keys* keys = std::get_if<Keys>(&self->value);
    return keys ? uint32_t(keys->size()) : 0;
}
uint32_t WINAPI key_state(const Reading* self, uint32_t count, KeyState* out) {
    const Keys* keys = std::get_if<Keys>(&self->value);
    if (!keys || !out) return 0;
    const size_t n = std::min<size_t>(keys->size(), count);
    std::copy_n(keys->data(), n, out);
    return uint32_t(n);
}
bool WINAPI gamepad_state(const Reading* self, PadState* out) {
    const PadState* pad = std::get_if<PadState>(&self->value);
    if (!pad || !out) return false;
    *out = *pad;
    return true;
}
// Kinds our devices do not have: no count, no state.
size_t WINAPI nothing(const void*) { return 0; }

const void* const kReading[25] = {
    reinterpret_cast<const void*>(&no_interface),       // 0x00
    reinterpret_cast<const void*>(&reading_add_ref),    // 0x08
    reinterpret_cast<const void*>(&reading_release),    // 0x10
    reinterpret_cast<const void*>(&input_kind),         // 0x18
    reinterpret_cast<const void*>(&sequence_number),    // 0x20
    reinterpret_cast<const void*>(&reading_timestamp),  // 0x28
    reinterpret_cast<const void*>(&reading_device),     // 0x30
    reinterpret_cast<const void*>(&nothing),            // 0x38 raw report
    reinterpret_cast<const void*>(&nothing),            // 0x40 controller axes, buttons, switches
    reinterpret_cast<const void*>(&nothing),            // 0x48
    reinterpret_cast<const void*>(&nothing),            // 0x50
    reinterpret_cast<const void*>(&nothing),            // 0x58
    reinterpret_cast<const void*>(&nothing),            // 0x60
    reinterpret_cast<const void*>(&nothing),            // 0x68
    reinterpret_cast<const void*>(&key_count),          // 0x70
    reinterpret_cast<const void*>(&key_state),          // 0x78
    reinterpret_cast<const void*>(&nothing),            // 0x80 mouse
    reinterpret_cast<const void*>(&nothing),            // 0x88 touch
    reinterpret_cast<const void*>(&nothing),            // 0x90
    reinterpret_cast<const void*>(&nothing),            // 0x98 motion
    reinterpret_cast<const void*>(&nothing),            // 0xa0 arcade stick
    reinterpret_cast<const void*>(&nothing),            // 0xa8 flight stick
    reinterpret_cast<const void*>(&gamepad_state),      // 0xb0
    reinterpret_cast<const void*>(&nothing),            // 0xb8 racing wheel
    reinterpret_cast<const void*>(&nothing),            // 0xc0 UI navigation
};

// The DLL's only export (ordinal 1): the input object, static and shared.
HRESULT_ WINAPI GameInputCreate(const Object** out) {
    log(Level::Debug, kTarget, "GameInputCreate: called");
    // The layer's result is written only for a message the input took.
    vicious_gpu_hostdev_on_window_input([](void* hwnd, uint32_t message, size_t wparam, intptr_t lparam,
                                           intptr_t* result) -> int32_t {
        intptr_t taken = 0;
        if (message == WM_KEYDOWN || message == WM_KEYUP || message == WM_SYSKEYDOWN || message == WM_SYSKEYUP)
            key_messages.fetch_add(1, std::memory_order_release);
        // The settings menu, open, has the mouse.
        if (vicious_hle_options_mouse(hwnd, message, wparam, lparam, &taken) != 0) {
            *result = taken;
            return 1;
        }
        if (bindings::window_message(reinterpret_cast<uintptr_t>(hwnd), message, wparam, lparam, &taken) == 0) return 0;
        *result = taken;
        return 1;
    });
    if (!out) return E_INVALIDARG_;
    *out = &the_hub()->object;
    return S_OK_;
}

}  // namespace

// ---- Shared with the other input files ----------------------------------------------------

std::atomic<bool> host_pad_used{false};
std::atomic<uint32_t> key_messages{0};
std::atomic<uint64_t> host_packets[kPads];
std::atomic<uint64_t> host_packet_steps[kPads];

uint64_t now() {
    static const auto start = std::chrono::steady_clock::now();
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
}

bool PadState::pressed() const {
    if (buttons != 0) return true;
    for (const float v : {left_trigger, right_trigger, left_x, left_y, right_x, right_y})
        if (std::fabs(v) > 0.25f) return true;
    return false;
}

// A read of `slot`: its packet number (a count of the host state's
// changes), what is down (in `down`'s layout), its state.
void Packets::read(size_t slot, uint32_t number, uint32_t now_down, const PadState& pad) {
    const uint32_t steps = packet[slot] ? number - *packet[slot] : 0;
    if (packet[slot] != number) {
        packet[slot] = number;
        host_packets[slot].fetch_add(1, std::memory_order_relaxed);
        host_packet_steps[slot].fetch_add(steps, std::memory_order_relaxed);
    }
    // A line per press and release, with the log's own time: beside the
    // kernel's time for the same event (evtest on the pad) it gives the
    // delay below this read.
    if (const uint32_t was = std::exchange(down[slot], now_down); was != now_down && enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget,
            "input edge: host slot " + std::to_string(slot) + " buttons " + hex_padded(was & 0xffff, 4) + " -> " +
                hex_padded(now_down & 0xffff, 4) + ", triggers down (left, right) (" + std::to_string(was >> 16 & 1) +
                ", " + std::to_string(was >> 17 & 1) + ") -> (" + std::to_string(now_down >> 16 & 1) + ", " +
                std::to_string(now_down >> 17 & 1) + "), packet number up " + std::to_string(steps));
    if (pad.pressed()) bindings::pad_pressed();
    if (!host_pad_used.load(std::memory_order_relaxed) && pad.pressed()) {
        host_pad_used.store(true, std::memory_order_relaxed);
        log(Level::Debug, kTarget,
            "input: a host pad is in use, the keyboard no longer presses the pads slot=" + std::to_string(slot));
    }
}

// Raw values, no dead zone: titles apply their own.
PadState from_xinput(uint16_t buttons, uint8_t left_trigger, uint8_t right_trigger, int16_t lx, int16_t ly, int16_t rx,
                     int16_t ry) {
    const auto stick = [](int16_t v) { return std::max(float(v) / 32767.0f, -1.0f); };
    PadState p;
    for (const auto& [host, bit] : kXinputButtons)
        if (buttons & host) p.buttons |= bit;
    p.left_trigger = float(left_trigger) / 255.0f;
    p.right_trigger = float(right_trigger) / 255.0f;
    p.left_x = stick(lx);
    p.left_y = stick(ly);
    p.right_x = stick(rx);
    p.right_y = stick(ry);
    return p;
}

// Our button bits as XInput's.
uint16_t xinput_buttons(uint32_t buttons) {
    uint16_t out = 0;
    for (const auto& [host, bit] : kXinputButtons)
        if (buttons & bit) out |= host;
    return out;
}

void title_vibration_is(uint32_t level) {
    if (level > 10 || title_vibration.exchange(level, std::memory_order_relaxed) == level) return;
    log(Level::Info, kTarget, "host pads: the vibration in the game's menu is " + std::to_string(level) + " of 10");
}
float vibration_level() { return vibration(); }
bool title_vibration_none() { return title_vibration.load(std::memory_order_relaxed) == 0; }

void leave_windows_as_found() { sticky_shortcut.back(); }

// The foreground window is one of ours (the title's or our fallback).
bool focused() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

std::wstring env_wide(const wchar_t* name) {
    const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (n == 0) return {};
    std::wstring value(n, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, value.data(), n);
    value.resize(got < n ? got : 0);
    return value;
}

// ---- For the test -------------------------------------------------------------------------

// A pad state as one line.
std::string pad_line(const PadState& p) {
    return hex(p.buttons) + " " + fixed(p.left_trigger, 4) + " " + fixed(p.right_trigger, 4) + " " +
           fixed(p.left_x, 4) + " " + fixed(p.left_y, 4) + " " + fixed(p.right_x, 4) + " " + fixed(p.right_y, 4);
}

std::string test_fallback(const Keys& keys) { return pad_line(fallback(keys)); }

std::string test_active_pad() {
    std::string out;
    const auto expect = [&](const PadState& got, const PadState& want, const char* what) {
        if (!(got == want)) out += std::string(what) + ": got " + pad_line(got) + ", want " + pad_line(want) + "; ";
    };
    PadState stuck;
    stuck.left_x = -1.0f;
    stuck.left_y = 1.0f;
    stuck.right_y = 1.0f;
    const PadState rest;
    const auto two = [](const std::optional<PadState>& a, const std::optional<PadState>& b) { return Pads{a, b, {}, {}}; };
    {
        ActivePad active;
        // Both show: neither has moved, the title's pad is at rest.
        expect(active.pick(two(stuck, rest)), rest, "both resting");
        // The player's pad moves: it is the title's, whole, and stays so at rest.
        PadState walk = rest;
        walk.left_y = 0.6f;
        expect(active.pick(two(stuck, walk)), walk, "walk");
        expect(active.pick(two(stuck, rest)), rest, "walk at rest");
        // The stuck one's jitter does not count; a button on it does.
        PadState jitter = stuck;
        jitter.left_x = -0.95f;
        expect(active.pick(two(jitter, rest)), rest, "jitter");
        PadState pressed = stuck;
        pressed.buttons = A;
        expect(active.pick(two(pressed, rest)), pressed, "a button");
        // Both move at once: the one in use keeps the title's pad.
        expect(active.pick(two(stuck, walk)), stuck, "both moved");
        // It goes: the title's pad rests until another moves.
        expect(active.pick(two(std::nullopt, walk)), rest, "gone");
        expect(active.pick(two(std::nullopt, rest)), rest, "gone, other at rest");
    }
    {
        // One pad moves slowly and still counts.
        ActivePad active;
        const auto at = [](float y) {
            PadState p;
            p.left_y = y;
            return Pads{p, {}, {}, {}};
        };
        const float want[4][2] = {{0.0f, 0.0f}, {0.1f, 0.0f}, {0.2f, 0.2f}, {0.25f, 0.25f}};
        for (const auto& [y, w] : want)
            if (active.pick(at(y)).left_y != w) out += "slow move at " + fixed(y, 2) + "; ";
    }
    return out;
}
std::string test_with_keys(const PadState& pad, const PadState& keys) { return pad_line(with_keys(pad, keys)); }

std::string test_taps() {
    // The pad drops out: gone for a player who holds it, not for one at the keys.
    {
        PadThere there;
        const Pads none{}, one{PadState{}};
        if (!there.look(one, false, true, false) || there.look(none, true, false, false) || there.look(none, false, false, false))
            return "a lost pad is still there";
        if (!there.look(none, false, false, true) || !there.look(none, false, false, false)) return "a key does not bring the pad back";
        if (!there.look(one, false, true, false) || there.look(none, true, false, false) || !there.look(one, false, false, false))
            return "a pad does not come back";
        if (!there.look(one, false, true, true) || !there.look(none, true, false, false)) return "a pad lost by a player at the keys";
    }
    // Sticks and triggers as chosen.
    const Feel feel = Feel::read("left=1.25,soft right=0.5 dead=0.1 full=0.9 other=3");
    PadState pushed;
    pushed.left_x = 0.6f, pushed.left_y = -0.8f, pushed.right_x = 0.4f;
    pushed.left_trigger = 0.05f, pushed.right_trigger = 0.5f;
    const PadState felt = feel.of(pushed);
    const auto alike = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    if (!alike(felt.left_x, 0.6f) || !alike(felt.left_y, -0.8f) || !alike(felt.right_x, 0.2f) || felt.left_trigger != 0.0f ||
        !alike(felt.right_trigger, 0.5f))
        return "the sticks' feel: " + pad_line(felt);
    pushed.left_x = 0.3f, pushed.left_y = -0.4f, pushed.right_trigger = 0.95f;
    if (const PadState less = feel.of(pushed); !alike(less.left_x, 0.1875f) || !alike(less.left_y, -0.25f) || less.right_trigger != 1.0f)
        return "a soft push: " + pad_line(less);
    // A light press on triggers that only click.
    {
        ClickTriggers clicks;
        PadState both;
        both.buttons = LEFT_STICK | RIGHT_STICK, both.right_trigger = 1.0f;
        if (const PadState p = clicks.of(both, 0); p.right_trigger != 0.5f || p.buttons != 0) return "a light press: " + pad_line(p);
        both.buttons |= UP;
        if (const PadState p = clicks.of(both, 0); !alike(p.right_trigger, 0.6f) || p.buttons != 0) return "a light press up: " + pad_line(p);
        if (const PadState p = clicks.of(both, 0); !alike(p.right_trigger, 0.6f)) return "a held step counts twice";
        both.buttons = 0;
        if (const PadState p = clicks.of(both, 0); p.right_trigger != 1.0f) return "a light press goes on without the sticks";
        both.right_trigger = 0.4f, clicks.of(both, 1);
        both.buttons = LEFT_STICK | RIGHT_STICK, both.right_trigger = 1.0f;
        if (const PadState p = clicks.of(both, 1); p.right_trigger != 1.0f) return "a light press on a pad with whole triggers";
    }
    if (!Feel::read("").plain() || !(Feel{}.of(pushed) == pushed)) return "the plain feel changes a pad";
    const PadState rest;
    PadState held;
    held.buttons = A;
    held.right_trigger = 1.0f;
    Taps t;
    t.poll(held, true, 8'000);
    // Let go before the title read it: still pressed.
    const PadState read = t.poll(rest, true, 24'000);
    if (!(read == held)) return "an unread tap was let go: " + pad_line(read);
    t.read(read);
    if (!(t.poll(rest, true, 32'000) == rest)) return "a read tap stayed pressed";
    // Three presses within one frame: three to the title, an up between two.
    Taps three;
    for (uint64_t at = 0; at < 6; ++at) three.poll(at % 2 == 0 ? held : rest, true, at * 8'000);
    for (int i = 0; i < 8; ++i) {
        const PadState p = three.poll(rest, true, 50'000 + uint64_t(i) * 8'000);
        if (!(p == (i < 6 && i % 2 == 0 ? held : rest))) return "press " + std::to_string(i) + " of three in a frame: " + pad_line(p);
        // (Polled twice for a read.)
        if (!(three.poll(rest, true, 54'000 + uint64_t(i) * 8'000) == p)) return "a press changed without a read";
        three.read(p);
    }
    // A key held is one press, however often it is read; its sticks pass.
    Taps hold;
    PadState walk = held;
    walk.left_y = 0.7f;
    for (uint64_t at = 0; at < 200; ++at) {
        const PadState p = hold.poll(walk, true, at * 16'000);
        if (!(p == walk)) return "a held key let go: " + pad_line(p);
        hold.read(p);
    }
    if (!(hold.poll(rest, true, 4'000'000) == rest)) return "a held key's end came late";
    // Half a trigger is no press and passes as it is.
    PadState half;
    half.left_trigger = 0.4f;
    if (!(hold.poll(half, true, 4'010'000) == half)) return "half a trigger changed";
    // A press nobody reads is given up after a second.
    Taps u;
    u.poll(held, true, 5);
    if (!(u.poll(rest, true, 900'005) == held)) return "a press was given up early";
    if (!(u.poll(rest, true, 1'000'005) == rest)) return "a press outlived a second";
    u.poll(held, true, 1'100'000);
    if (!(u.poll(rest, false, 1'105'005) == rest) || !(u.poll(rest, true, 1'115'005) == rest)) return "presses kept while off";
    // Pressed again while nobody reads, and still held a second later: down.
    Taps again;
    again.read(again.poll(held, true, 5));
    again.poll(rest, true, 8'000);
    again.poll(held, true, 16'000);
    again.poll(held, true, 1'500'000);
    if (!(again.poll(held, true, 1'508'000) == held)) return "a key held through a freeze is shown up";
    // Made-up taps: one waits at most, and none once they end.
    PadState made;
    made.buttons = A;
    Taps taps;
    for (uint64_t at = 0; at < 12; ++at) taps.poll(at % 2 == 0 ? made : rest, true, 8'000 * at, A);
    taps.read(taps.poll(rest, true, 100'000, 0));
    taps.read(taps.poll(rest, true, 108'000, 0));
    if (!(taps.poll(rest, true, 116'000, 0) == rest)) return "made-up taps go on after their end";
    return {};
}

}  // namespace vicious::hle::input

namespace vicious::hle {

const Module& gameinput_module() {
    static const Module m{
        "gameinput",
        {"gameinput.dll"},
        // Titles import it by ordinal only.
        {exported("#1", &input::GameInputCreate)},
    };
    return m;
}

}  // namespace vicious::hle
