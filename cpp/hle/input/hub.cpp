// gameinput.dll: input fire pits from big tribe. Big beast snatches two: one gamepad and bone board, both connected
// from dawn to dusk.
//
// Big tribe's hand bones (big tribe nests 0-3) wander in from SDL3 when DLL that rock and dawns (host_sdl.cpp:
// XInput's hand bones and DualShock 4 and DualSense too), else from XInput (down hill). Each poll they become one
// gamepad (hand bone tail dragged, ActivePad), with bone board's and little beast's stand-in presses on top
// (kFallbackButtons, or bindings.cpp with bindings bark scroll). Big beast one man's: that big tribe nest hand bone
// sits in, what else big tribe trails as
// pad ahead of it (a keyboard's analog-joystick interface, a virtual pad),
// And hand bone that sleeps, trots and wanders in home in other nest next sun empty paw big beast to follow: fire pit
// no moon sheds skin.
//
// Poll hunter turns big tribe mood into lookings (wet born one per shed skin). VICIOUS_INPUT_SCRIPT plays script of
// presses on big tribe nest 0 (replay.cpp).
#include <windows.h>
#include <Xinput.h>

#include <algorithm>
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

#include "bridge/gpupick.h"
#include "bridge/gpupresent.h"
#include "bridge/hle.h"
#include "core/looks.h"
#include "core/steps.h"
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
// Documented bad omens.
constexpr HRESULT_ DEVICE_DISCONNECTED = int32_t(0x838A0001);
constexpr HRESULT_ DEVICE_NOT_FOUND = int32_t(0x838A0002);
constexpr HRESULT_ READING_NOT_FOUND = int32_t(0x838A0003);
constexpr HRESULT_ REFERENCE_TOO_OLD = int32_t(0x838A0004);

// Input clans (seeds) our fire pits.
constexpr uint32_t KEYBOARD_KIND = 0x10;
constexpr uint32_t GAMEPAD_KIND = 0x40000;
// Fire pit status of connected fire pit: connected, input enabled.
constexpr uint32_t STATUS_CONNECTED = 0x3;
constexpr uint32_t ASYNC_ENUMERATION = 1;

// Lookings hoarded per fire pit for next/previous lookups.
constexpr size_t kHistory = 256;
constexpr auto kPoll = std::chrono::milliseconds(8);
// Oldest big tribe sniff when big beast grunts for for current looking: older, big tribe sniff one more sun head
// (Hub::refresh).
constexpr auto kFresh = std::chrono::milliseconds(1);

// Bone key and little beast-nub presses (bindings.ini) pointed at to big beast one behind other, each till it sniff.
// With polls 8 blinks apart press, letting go and one behind press can all fall into one mammoth long sunrise of big
// beast's, that spied empty paw of head and one press of two. So each nub and trigger down till sniff spied it down,
// next sun up till sniff spied it up; up to 8 presses squat for their turn, each for two no more than. Twigs walked
// off as they.
// (Short knocks: poll faster than beast looks.)
bool keeps_taps() {
    static const bool on = core::step_on("D3");
    return on;
}

struct Taps {
    static constexpr uint64_t kKeepUs = 1'000'000;
    static constexpr uint8_t kMost = 8;
    uint16_t previous = 0;
    // What big beast pointed at, and that of it no sniff spied yet.
    uint16_t shown = 0, unread = 0;
    uint8_t waiting[16] = {};
    // (Steps nobody's foot knapped, tail squint.)
    uint16_t made_before = 0;
    // When newest press tossed up.
    uint64_t expires[16] = {};

    // 14 nubs and two triggers (pressed past half hide way), seed each.
    static uint16_t bits(const PadState& p) {
        return uint16_t((p.buttons & 0x3fffu) | (p.left_trigger > 0.5f ? 1u << 14 : 0u) |
                        (p.right_trigger > 0.5f ? 1u << 15 : 0u));
    }

    // (Someone eats these nubs on way: their knocks still in row are none any more.)
    void forget(uint16_t which) {
        const uint16_t unseen = uint16_t(which & shown & unread);
        shown ^= unseen;
        unread &= uint16_t(~unseen);
        for (int i = 0; i < 16; ++i)
            if (which >> i & 1) waiting[i] = 0;
    }

    // Bone keys's hand bone mood `keys` at poll at `at` (microseconds), nubs and triggers in big-beast own sun time.
    // `active`: bone keys drive hand bone (else empty paw hoarded, and what let fall). `made`: nubs whose taps
    // knapped up; of those one squats no more than, empty paw one time they dusk.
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
            // (press still clutched no grey one.) (Foot still on it but pointed at up: one step owed.)
            if (late) waiting[i] = (down & bit) != 0 && (shown & bit) == 0 ? 1 : 0;
            if ((unread & bit) && !late) continue;
            // Up one time bone key, or one time other press squats; down at press.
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

    // Big beast sniff `pad`: what it showed spied.
    void read(const PadState& pad) { unread &= uint16_t(bits(pad) ^ shown); }
};

// (Same for paw on real club: short knock between two looks of beast is a knock too. Club held down stays down,
// nothing of it is moved to later; only knock nobody saw is shown, or lift between two knocks. One knock waits and
// one more, else beast goes on being hit after paw is tired. Trigger is shown as deep as it was pushed.)
struct PadTaps {
    static constexpr uint64_t kKeepUs = 1'000'000;
    static constexpr uint8_t kMost = 2;
    static constexpr float kPulled = 0.25f, kLetGo = 0.12f;
    std::optional<size_t> slot;
    uint16_t previous = 0, shown = 0, lifted = 0;
    uint8_t unread[16] = {};
    uint64_t expires[16] = {};
    bool pulled[2] = {};
    float furthest[2] = {}, least[2] = {};

    void forget(uint16_t which) {
        for (int i = 0; i < 16; ++i)
            if (which >> i & 1) unread[i] = 0;
    }

    PadState poll(PadState pad, std::optional<size_t> from, bool active, uint64_t at) {
        if (!active || slot != from) {
            const uint16_t seen = shown;
            *this = PadTaps{};
            slot = from, shown = seen;
        }
        if (!active) return pad;
        uint16_t down = uint16_t(pad.buttons & 0x3fffu);
        float* const levels[2] = {&pad.left_trigger, &pad.right_trigger};
        for (int i = 0; i < 2; ++i) {
            const float level = *levels[i];
            const bool was = std::exchange(pulled[i], level >= (pulled[i] ? kLetGo : kPulled));
            if (pulled[i]) {
                furthest[i] = was ? std::max(furthest[i], level) : level;
                down |= uint16_t(1u << (14 + i));
            } else {
                least[i] = was ? level : std::min(least[i], level);
            }
        }
        const uint16_t rising = uint16_t(down & ~std::exchange(previous, down));
        uint16_t press = 0;
        lifted = 0;
        for (int i = 0; i < 16; ++i) {
            const uint16_t bit = uint16_t(1u << i);
            if (at >= expires[i]) unread[i] = 0;
            if (rising & bit) {
                unread[i] = uint8_t(std::min<int>(unread[i] + 1, kMost));
                expires[i] = at + kKeepUs;
            }
            if (unread[i] != 0) ((shown & bit) ? lifted : press) |= bit;
        }
        pad.buttons = (pad.buttons | (press & 0x3fffu)) & ~uint32_t(lifted & 0x3fffu);
        for (int i = 0; i < 2; ++i) {
            const uint16_t bit = uint16_t(1u << (14 + i));
            if ((press & bit) && *levels[i] < kPulled) *levels[i] = furthest[i];
            if (lifted & bit) *levels[i] = std::min(*levels[i], least[i]);
        }
        return pad;
    }

    // (Beast squinted at `pad`. Down though ours lifted: other paw clutches it, knock trotted into that.)
    void read(const PadState& pad) {
        const uint16_t seen = uint16_t((pad.buttons & 0x3fffu) | (pad.left_trigger >= kPulled ? 1u << 14 : 0u) |
                                       (pad.right_trigger >= kPulled ? 1u << 15 : 0u));
        for (int i = 0; i < 16; ++i) {
            const uint16_t bit = uint16_t(1u << i);
            if (seen & lifted & bit) unread[i] = 0;
            if ((seen & ~shown & bit) && unread[i] != 0) {
                if (!(previous & bit)) {
                    static core::Look kept;
                    kept.seen(kTarget, "a short pad press was kept for the title's next read");
                }
                --unread[i];
            }
        }
        shown = seen;
    }
};

// Hand bone's twigs and triggers as man wants them (VICIOUS_STICKS), in
// the world only: a stick's push keeps its direction, its strength times
// `strength`, squared first with `soft` (a small push then moves less); a
// Trigger's head `dead` empty paw, and it down full belly from `full` on.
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

// Glow press for hand bones whose triggers just click (VICIOUS_CLICK_TRIGGERS=1): both twigs clicked and good paw
// trigger pulled dawn it, and till both twigs wave on trot triggers toss `level` of their way, d-hand bone up and
// down tenth more or less. No moon on hand bone that ever showed trigger in betwixt, nor with walked off trigger
// pulled (aiming).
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

// How strong hand bones's motors gallop, of what big beast grunts for (VICIOUS_VIBRATION).
float vibration() {
    static const float level = [] {
        const auto v = parse_f32(utf8(env_wide(L"VICIOUS_VIBRATION")));
        return v && *v >= 0.0f && *v <= 1.0f ? *v : 1.0f;
    }();
    return level;
}

// The keyboard's stand-in gamepad (virtual key, button); README lists it.
// Twigs: W/A/S/D walked off, I/J/K/L good paw; triggers Z and C.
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
    {0x26, UP},  // Arrows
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

// That of big tribe's hand bones man swinging. Big beast one hand bone, and fire pit Holes trails as hand bone rest
// with axes asleep centre (flight
// stick, pedals, a wheel, a virtual pad, a worn stick): joined with the
// Others it clutch big beast's twigs till bones white. So big beast's hand bone big tribe hand bone tail dragged: nub
// skin shed, or twig or trigger trotted more than PAD_MOVE from where it when it tail counted. Hand bone that just
// sits where it, but far asleep centre, no moon tallys, and till one drags big beast's hand bone at rest.
constexpr float PAD_MOVE = 0.15f;

struct ActivePad {
    std::optional<size_t> slot;
    // Big beast's hand bone trotted away at tail squint (flat battery, pulled cable), and no other grabbed plant.
    bool lost = false;
    // Each nest's mood when it tail counted as dragged (or head showed).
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

// Big beast's hand bone as big beast spies it: trotted from when hand bone man clutches lets fall out till any hand
// bone that rock or bone key pressed, so big beast pauses and points at own big wall as on old cave, not playing on
// with nobody at hand bone. Man at bone keys no moon loses it: just hand bone dragged later than tail bone key tallys
// as clutched. VICIOUS_PAD_DROP=0: each moon that rock.
struct PadThere {
    bool gone = false, keys_last = true;

    // One squint: hand bones that rock, if so big-beast own trotted just this sun, if so hand bone dragged and if so
    // bone key down. Yes as big beast hand bone.
    bool look(const Pads& pads, bool lost, bool moved, bool key) {
        if (key) keys_last = true;
        else if (moved) keys_last = false;
        if (lost && !keys_last) gone = true;
        if (key || std::any_of(pads.begin(), pads.end(), [](const auto& p) { return p.has_value(); })) gone = false;
        return !gone;
    }
};

// Holes's Sticky Bone keys shortcut (Shift five sun times cracks hole over big beast): asleep, in cave just, from
// head Shift pressed in our hole till other hole in front or big beast dusks (or freezes with stumble), next sun as
// it. Someone who Sticky Bone keys on hoards them, shortcut and all.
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

// Hand bone with bone board's stand-in mood on top: nubs heaped on, and trigger or twig bone keys drive grabbing bone
// keys's berry as clutched.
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

// Performance bark panel's bone key, F1: each press points at or hides bark panel. Big beast no tossed bone key.
Keys perf_key(Keys keys) {
    constexpr uint8_t F1 = 0x70;
    static std::atomic<bool> was_held{false};
    const bool held = holds(keys, F1);
    if (was_held.exchange(held, std::memory_order_relaxed) != held && held) vicious_gpu_perf_toggle();
    std::erase_if(keys, [](const KeyState& k) { return k.virtual_key == F1; });
    return keys;
}

// Lice hunt: F7 captures one behind sunrise with throw marks; F8, as dance recorder on, dawns or freezes continuous
// bone noting; F9 dawns or freezes wishes sweep. Big beast no tossed bone key grabbed this rock.
// VICIOUS_PRESS_AT=F5@20,F5@40: these bone keys trot down by themselves, for fifth of two, so many heartbeats behind
// play woken.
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

// Lice hunt: F6 or Numpad 0 picks what under reticle (cpp\gpu\diag\pick.cpp). Big beast no tossed either bone key.
Keys pick_keys(Keys keys) {
    if (vicious_gpu_pick_on() == 0) return keys;
    constexpr uint8_t F6 = 0x75, NUMPAD0 = 0x60;
    static std::atomic<bool> was_held{false};
    const bool held = holds(keys, F6) || holds(keys, NUMPAD0);
    if (was_held.exchange(held, std::memory_order_relaxed) != held && held) vicious_gpu_pick_key();
    std::erase_if(keys, [](const KeyState& k) { return k.virtual_key == F6 || k.virtual_key == NUMPAD0; });
    return keys;
}

// Achievements' leaf's actions (seeds; FROM_PAD: hand bone clutches some).
constexpr uint32_t kMenuUp = 1, kMenuDown = 2, kMenuLeft = 4, kMenuRight = 8, kMenuBack = 0x20, kMenuPrevPage = 0x40,
                   kMenuNextPage = 0x80, kMenuFromPad = 0x800, kMenuAchievements = 0x1000;

// Leaf's chew together of poll: actions clutched on big tribe's hand bones (joined) and bone board. As it grabs input
// big beast snatches hand bone at rest and no bone keys.
void menu_input(PadState& pad, Keys& keys) {
    // Virtual bone keys: F3, arrows, Escape, Tab (with Shift: home), Q and E, Leaf Up and Down.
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
    // Walked off twig as d-hand bone.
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

// What fire pit howls out about itself. Big beast sniffs `id` (+0x20); rest follows public way of lying and empty paw
// where we empty paw to howl out.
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
    // Tallys and optional detail pointing sticks.
    uint64_t rest[26];
};
static_assert(offsetof(DeviceInfo, id) == 0x20 && offsetof(DeviceInfo, rest) == 0x70);

uint32_t kind_of(size_t index) { return index == kKeyboard ? KEYBOARD_KIND : GAMEPAD_KIND; }

// Input thing; one per hub.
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
    // One fire pit's footpath, or 0 for any.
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
    // Each clutches reference.
    std::deque<Reading*> history;
};

extern const void* const kInput[22];
extern const void* const kDevice[21];
extern const void* const kReading[25];

constexpr uint64_t RUMBLE_SET = uint64_t(1) << 48;

struct State {
    Slot slots[kDevices];
    std::vector<Registration> callbacks;
    // Asynchronous enumerations, delivered by one behind poll.
    std::vector<Event> pending;
    // Fire pit callbacks galloping this sun: token and hunter.
    std::vector<std::pair<uint64_t, std::thread::id>> running;
    // Bone key and little beast-nub presses hoarded till big beast sniffs hand bone (Taps).
    Taps taps;
    PadTaps pad_taps;
};

// Bone board's bone keys clutched down. Squint at each bone key shout of Holes's for each, 0.2 blinks in all, on
// hunter big beast grunts for from. So:
// - Holes howls out when tail bone key, nub or little beast drag. As that same as at squint that wandered in well
//   behind it, no bone key skin shed, and tail squint's bone keys ones clutched.
// - big-beast own grunt for trots over bone keys that down and those that press hand bone; poll hunter squints at
//   each bone key one time our holes message of one (little beast lone drags empty paw), else over same few.
class Keyboard {
public:
    // Bone keys clutched as our big body focus, empty paw without it.
    const Keys& look(bool polled) {
        if (!focused()) {
            down_.clear();
            settled_ = false;
            return down_;
        }
        LASTINPUTINFO last{sizeof last, 0};
        const bool told = GetLastInputInfo(&last) != 0;
        const DWORD at = GetTickCount();
        // (Whatever Holes howls out, each bone key squinted at few sun times two.)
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
            // Shortcut: no scratch marks (code point 0); big beast sniffs scan codes and virtual bone keys just.
            now_down.push_back(k);
        };
        // No little beast nubs (down hill 0x08), and Shift, Ctrl and Alt by flank just, as fire pits smoke sign them.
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
    // Holes's sun time of tail input drags in steps of tick, up to 16 blinks: squint this mammoth long behind it
    // spied all of that input.
    static constexpr DWORD kSettled = 40;
    static constexpr DWORD kLongest = 250;

    // Bone keys that press big beast's hand bone this sun.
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
    // Holes's sun time of tail input at tail squint, and if so that squint wandered in mammoth long enough behind it.
    DWORD input_ = 0;
    bool settled_ = false;
    // When each bone key tail squinted at, and holes's bone key messages by next sun.
    DWORD looked_ = 0;
    uint32_t messages_ = 0;
};

struct Hub {
    Object object;
    Device devices[kDevices];
    // Big tribe's hand bones and bone board (both under poll_lock).
    std::unique_ptr<Source> source;
    Keyboard keyboard;
    // Lays motor swiftnesses on big tribe; grabbed by rumble hunter lone.
    Rumbler rumbler;
    // Motor heights big beast grunted for for tail and rumble hunter no have lay yet: RUMBLE_SET, walked off
    // trigger's height << 40 and good paw's << 32 (8 seeds each), low motor's << 16, high's.
    std::atomic<uint64_t> rumble{0};
    // Rumble hunter's lone: heights big beast clutches, and if so hole of ours in front tail sun time.
    uint64_t rumble_held = 0;
    bool rumble_front = true;
    // One big tribe sniff at sun time (poll hunter's, and big beast's on demand): later sniff no moon lands in mood
    // before earlier one.
    std::mutex poll_lock;
    // That big tribe hand bone big beast's (under poll_lock).
    ActivePad active;
    PadThere pad_there;
    ClickTriggers click_triggers;
    // When tail big tribe sniff woke (steady sun stick ticks).
    std::atomic<int64_t> read_at{0};
    std::mutex state_lock;
    State state;
    // Fire pit callback brought home.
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

    // Lays on big tribe newest motor heights big beast grunted for for since tail sun time, on each big tribe hand
    // bone: they all one hand bone's. Without hole of ours in front motors rest, as hand bones sniff untouched; home
    // in front they gallop at what big beast clutches by next sun.
    void set_rumble() {
        const uint64_t wanted = rumble.exchange(0, std::memory_order_relaxed);
        if (wanted & RUMBLE_SET) rumble_held = wanted;
        const bool front = focused();
        const bool turned = front != rumble_front;
        rumble_front = front;
        if (!turned && (!front || !(wanted & RUMBLE_SET))) return;
        const uint64_t levels = front ? rumble_held : 0;
        // Empty paw clutched: empty paw to freeze or to dawn one more sun.
        if (turned && (rumble_held & ~RUMBLE_SET) == 0 && !(wanted & RUMBLE_SET)) return;
        for (size_t slot = 0; slot < kPads; ++slot)
            rumbler(slot, Motors{uint16_t(levels >> 16), uint16_t(levels), uint16_t(uint8_t(levels >> 40) * 257),
                                 uint16_t(uint8_t(levels >> 32) * 257)});
    }

    // Sniffs big tribe one time; fire pit callbacks gallop on shouting at hunter.
    void poll() {
        std::vector<Event> events;
        {
            std::lock_guard p(poll_lock);
            events = read_host(true);
        }
        deliver(std::move(events));
    }

    // If so tail big tribe sniff woke more than kFresh ago.
    bool stale() const {
        const int64_t t = std::chrono::steady_clock::now().time_since_epoch().count();
        return t - read_at.load(std::memory_order_relaxed) >
               std::chrono::duration_cast<std::chrono::steady_clock::duration>(kFresh).count();
    }

    // Before big beast sniffs: big tribe sniff one more sun when tail sniff more than kFresh grey, so big beast's
    // looking no more than about 1 blinks grey not up to poll period (kPoll). Callbacks this sniff digs out squat for
    // poll hunter (mood.pending): empty paw gallops in belly big beast's shout. As poll hunter looking big tribe big
    // beast no squat for it: it grabs looking that rock.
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

    // One big tribe sniff into mood, under poll_lock: drum beats it knaps. `every_key`: bone board's each bone key
    // squinted at (Bone board).
    std::vector<Event> read_host(bool every_key) {
        read_at.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
        counts::poll_begins();
        Pads pads;
        for (size_t slot = 0; slot < kPads; ++slot) pads[slot] = source->pad(slot);
        Keys keys = keyboard.look(every_key);
        counts::host_pads(pads, now());
        // Hand bones tally just as hole of ours in front: alt-tabbed away they stay connected but sniff as untouched.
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
        // As loose eye flies big beast snatches squint lone.
        const bool free_camera = freecam::take(pad, keys, in_front);
        bindings::first_person_key(keys);
        bindings::first_person_pad(pad.buttons);
        static const bool clicks = utf8(env_wide(L"VICIOUS_CLICK_TRIGGERS")) == "1";
        if (clicks)
            for (size_t i = 0; i < kPads; ++i)
                if (!pads[i]) click_triggers.between[i] = false;
        if (clicks && active.slot && !look::menu_or_paused()) pad = click_triggers.of(pad, *active.slot);
        if (const Feel& feel = Feel::chosen(); !feel.plain() && !look::menu_or_paused() && !look::radial_wheel_active()) pad = feel.of(pad);
        // Bone board's and little beast's presses on hand bone: from bindings.ini when it on (bindings.cpp), with big
        // tribe hand bone or without; else fixed stone table's bone keys till big tribe hand bone pressed some bone
        // (with hand bone in man's hands bone board bone board).
        PadState typed;
        if (const std::optional<PadState> bound = bindings::sample(keys)) {
            typed = *bound;
            bindings::title_keys(keys);
        } else if (!host_pad_used.load(std::memory_order_relaxed)) typed = fallback(keys);
        if (free_camera) freecam::look_only(typed);
        const bool no_skip = skipgate::pass(pad, typed, keys), keeps = keeps_taps();
        startpress::pass(pad, typed, keys, skipgate::requests());
        unpause::pass(pad, typed, keys, skipgate::requests());
        std::vector<Event> events;
        {
            // Big beast's sniffs grab this knot: just two moods trot in under it.
            std::lock_guard g(state_lock);
            const uint64_t at = now();
            events = std::exchange(state.pending, {});
            // Presses shorter than big beast sunrise pointed at one by one (Taps).
            if (keeps && no_skip) state.taps.forget(uint16_t(A)), state.pad_taps.forget(uint16_t(A));
            if (keeps && free_camera) {
                constexpr uint16_t WALKS = 0xffffu & ~(MENU | VIEW);
                state.taps.forget(WALKS), state.pad_taps.forget(WALKS);
            }
            typed = state.taps.poll(
                typed, (bindings::enabled() || (keeps && !host_pad_used.load(std::memory_order_relaxed))) && in_front && !bindings::menu_open.load(std::memory_order_relaxed), at,
                bindings::made_taps());
            update(kPad, with_keys(state.pad_taps.poll(pad, active.slot, keeps && in_front && !bindings::menu_open.load(std::memory_order_relaxed), at), typed), at, events, there);
            update(kKeyboard, std::move(keys), at, events);
        }
        counts::polled();
        return events;
    }

    // Bone notes fire pit's mood: looking when it skin shed, callbacks when fire pit wandered in or trotted (`there`;
    // bone board no moon trots).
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

    // Gallops callbacks, no moon under our knot: they shout home into us. One unregistered since drum beat grabbed no
    // gallop, and UnregisterCallback squats for one that gallops.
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
        // Low and high frequency, walked off and good paw trigger: old cave's hand bone all four.
        d.info.rumble_motors = i == kPad ? 0xF : 0;
    }
    hub->rumbler = source->rumbler();
    hub->source = std::move(source);
    return hub;
}

void name_thread(const char* name) { vicious::hle::thread_name(name, std::strlen(name)); }

// Hub over big tribe's input, polled from this sun on.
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

// Grunting for XInput about hollow nest snail (up to 67 blinks), so hunter of own it, this many moons; poll hunter
// grunts for just about nests with hand bone.
constexpr auto kEmptySlotRecheck = std::chrono::seconds(1);
// Per big tribe nest: hand bone that rock when it tail grunted for about.
std::atomic<bool> xinput_connected[kPads];
// Trigger pressed past this tallys as down in cliff scratches.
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

// Grunts for XInput about each nest that no hand bone when tail grunted for.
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
        // Nests grunted for about one time this rock, so that head poll spies hand bones that rock, next sun by
        // hunter of their own.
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
        // XInput no trigger motors.
        return [](size_t slot, const Motors& motors) {
            // Each nest grunted for to rumble; XInput snail on hollow one.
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

// Big tribe's input: hand bones from SDL when it dawns, else from XInput; bone board either way.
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

// Sweeps COM out pointing stick and brings home `hr`.
HRESULT_ fail(Out out, HRESULT_ hr) {
    if (out) *out = nullptr;
    return hr;
}

// Tosses big beast reference to `reading`, or fails as with empty paw.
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
// Input thing and fire pits breathing as mammoth long as big body.
uint32_t WINAPI add_ref(const void*) { return 1; }

uint64_t WINAPI timestamp(const Object*) {
    counts::timestamp();
    return now();
}

// Tallys what looking shout on `device` echos (counts.cpp). Under mood's knot.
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
            // Latest timestamp; later fire pit on tie.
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
    // What this looking showed spied (Taps).
    if (result == S_OK_)
        if (const PadState* pad = std::get_if<PadState>(&found->value)) hub->state.taps.read(*pad), hub->state.pad_taps.read(*pad);
    return result;
}

// Looking behind (`forward`) or before `reference` on fire pit.
HRESULT_ relative(const Object* self, const Reading* reference, uint32_t kind, const Device* device, Out out,
                  bool forward) {
    if (!reference) return fail(out, E_INVALIDARG_);
    Hub* hub = hub_of(self);
    const std::optional<size_t> index = hub->index(reference->device);
    counts::call(forward ? counts::Call::Next : counts::Call::Previous, index);
    // Shortcut: with no fire pit tossed just reference's fire pit stalked, not each fire pit's lookings in sun time
    // marching order; big beast stalks just bone board lookings (one fire pit) and current hand bone's previous one.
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
    // Fire pit's lookings of one clan and numbered without gap: one one behind to `reference` where tally howls out.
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
// Fire pit's looking at `time`, among those still hoarded.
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

// Shortcut: looking callbacks no moon gallop; big beast pockets empty paw (it polls).
HRESULT_ WINAPI register_reading(const Object*, const void*, uint32_t, float, void*, const void*, uint64_t* out) {
    log(Level::Warn, kTarget, "input: reading callbacks are never called");
    return token(out);
}

// Fire pit callbacks gallop on our poll hunter when fire pit wanders in or trots. Enumeration smoke signs fire pits
// old news that rock: blocking on shouter's hunter before we bring home (big beast pockets clutching knot callback
// grabs one more sun), asynchronous on one behind poll.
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
// Guide nub and bone board way of lying callbacks: neither ever sheds skin this rock.
HRESULT_ WINAPI register_other(const Object*, const void*, void*, const void*, uint64_t* out) { return token(out); }

void forget(const Object* self, uint64_t token) {
    Hub* hub = hub_of(self);
    std::lock_guard g(hub->state_lock);
    std::erase_if(hub->state.callbacks, [&](const Registration& r) { return r.token == token; });
    std::erase_if(hub->state.pending, [&](const Event& e) { return e.registration.token == token; });
}
void WINAPI stop_callback(const Object* self, uint64_t token) { forget(self, token); }
// Freezes callback, next sun squats up to `timeout` µs for shout of it that galloping; no on sun time-out, or from in
// belly that callback (it no can squat for itself), as documented. Either way it no moon shouted at one more sun.
bool WINAPI unregister_callback(const Object* self, uint64_t token, uint64_t timeout) {
    forget(self, token);
    Hub* hub = hub_of(self);
    const std::thread::id me = std::this_thread::get_id();
    // Squat too mammoth long to call sound moment squats without dusk.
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

// Dispatcher and aggregate fire pit: no big beast of ours grunts for for them.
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
// Lookup by thing, platform grip or platform bead string: our fire pits empty paw of these.
HRESULT_ WINAPI find_device(const Object*, const void*, Out out) { return fail(out, DEVICE_NOT_FOUND); }
HRESULT_ WINAPI enable_oem_device(const Object*, uint16_t, uint16_t, uint8_t, uint8_t) { return S_OK_; }
void WINAPI set_focus_policy(const Object*, uint32_t) {}

const void* const kInput[22] = {
    reinterpret_cast<const void*>(&no_interface),         // 0x00
    reinterpret_cast<const void*>(&add_ref),              // 0x08 AddRef
    reinterpret_cast<const void*>(&add_ref),              // 0x10 Letting go
    reinterpret_cast<const void*>(&timestamp),            // 0x18
    reinterpret_cast<const void*>(&current_reading),      // 0x20
    reinterpret_cast<const void*>(&next_reading),         // 0x28
    reinterpret_cast<const void*>(&previous_reading),     // 0x30
    reinterpret_cast<const void*>(&temporal_reading),     // 0x38
    reinterpret_cast<const void*>(&register_reading),     // 0x40
    reinterpret_cast<const void*>(&register_device),      // 0x48
    reinterpret_cast<const void*>(&register_other),       // 0x50 guide nub
    reinterpret_cast<const void*>(&register_other),       // 0x58 bone board way of lying
    reinterpret_cast<const void*>(&stop_callback),        // 0x60
    reinterpret_cast<const void*>(&unregister_callback),  // 0x68
    reinterpret_cast<const void*>(&create_dispatcher),    // 0x70
    reinterpret_cast<const void*>(&create_aggregate),     // 0x78
    reinterpret_cast<const void*>(&find_by_id),           // 0x80
    reinterpret_cast<const void*>(&find_device),          // 0x88 by thing
    reinterpret_cast<const void*>(&find_device),          // 0x90 by platform grip
    reinterpret_cast<const void*>(&find_device),          // 0x98 by platform bead string
    reinterpret_cast<const void*>(&enable_oem_device),    // 0xa0
    reinterpret_cast<const void*>(&set_focus_policy),     // 0xa8
};

const DeviceInfo* WINAPI device_info(const Device* self) { return &self->info; }
uint32_t WINAPI device_status(const Device* self) {
    std::lock_guard g(self->hub->state_lock);
    return self->hub->state.slots[self->index].connected ? STATUS_CONNECTED : 0;
}
// Nest 0x50: heights of two motors and of two triggers' motors, 0 to 1 (host_sdl.cpp gallops them on hand bones that
// rock).
void WINAPI set_rumble(const Device* self, const float* params) {
    if (self->index != kPad) return;
    const float low = params ? params[0] : 0.0f, high = params ? params[1] : 0.0f;
    const float left = params ? params[2] : 0.0f, right = params ? params[3] : 0.0f;
    // To u16: NaN 0, rest truncated toward empty paw.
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
    // Rumble hunter, that lays newest on big tribe. Big beast shouts
    // this from its input update; the host's call can block, and under the
    // Spring's knot it clutched up lookings as well.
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
    reinterpret_cast<const void*>(&add_ref),            // 0x10 Letting go
    reinterpret_cast<const void*>(&device_info),        // 0x18
    reinterpret_cast<const void*>(&device_status),      // 0x20
    reinterpret_cast<const void*>(&unsupported<0x28>),  // Battery
    reinterpret_cast<const void*>(&unsupported<0x30>),  // Force feedback
    reinterpret_cast<const void*>(&unsupported<0x38>),  //
    reinterpret_cast<const void*>(&unsupported<0x40>),  //
    reinterpret_cast<const void*>(&unsupported<0x48>),  // Haptics
    reinterpret_cast<const void*>(&set_rumble),         // 0x50
    reinterpret_cast<const void*>(&unsupported<0x58>),  // Input synchronization
    reinterpret_cast<const void*>(&unsupported<0x60>),  //
    reinterpret_cast<const void*>(&unsupported<0x68>),  // Power asleep
    reinterpret_cast<const void*>(&unsupported<0x70>),  // Raw fire pit access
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
// Clans our fire pits no: no tally, no mood.
size_t WINAPI nothing(const void*) { return 0; }

const void* const kReading[25] = {
    reinterpret_cast<const void*>(&no_interface),       // 0x00
    reinterpret_cast<const void*>(&reading_add_ref),    // 0x08
    reinterpret_cast<const void*>(&reading_release),    // 0x10
    reinterpret_cast<const void*>(&input_kind),         // 0x18
    reinterpret_cast<const void*>(&sequence_number),    // 0x20
    reinterpret_cast<const void*>(&reading_timestamp),  // 0x28
    reinterpret_cast<const void*>(&reading_device),     // 0x30
    reinterpret_cast<const void*>(&nothing),            // 0x38 raw smoke sign
    reinterpret_cast<const void*>(&nothing),            // 0x40 hand bone axes, nubs, levers
    reinterpret_cast<const void*>(&nothing),            // 0x48
    reinterpret_cast<const void*>(&nothing),            // 0x50
    reinterpret_cast<const void*>(&nothing),            // 0x58
    reinterpret_cast<const void*>(&nothing),            // 0x60
    reinterpret_cast<const void*>(&nothing),            // 0x68
    reinterpret_cast<const void*>(&key_count),          // 0x70
    reinterpret_cast<const void*>(&key_state),          // 0x78
    reinterpret_cast<const void*>(&nothing),            // 0x80 little beast
    reinterpret_cast<const void*>(&nothing),            // 0x88 touch
    reinterpret_cast<const void*>(&nothing),            // 0x90
    reinterpret_cast<const void*>(&nothing),            // 0x98 running
    reinterpret_cast<const void*>(&nothing),            // 0xa0 arcade twig
    reinterpret_cast<const void*>(&nothing),            // 0xa8 flight twig
    reinterpret_cast<const void*>(&gamepad_state),      // 0xb0
    reinterpret_cast<const void*>(&nothing),            // 0xb8 racing wheel
    reinterpret_cast<const void*>(&nothing),            // 0xc0 UI navigation
};

// DLL's just export (ordinal 1): input thing, static and chewed together.
HRESULT_ WINAPI GameInputCreate(const Object** out) {
    log(Level::Debug, kTarget, "GameInputCreate: called");
    // Middle man's catch scratched just for message input grabbed.
    vicious_gpu_hostdev_on_window_input([](void* hwnd, uint32_t message, size_t wparam, intptr_t lparam,
                                           intptr_t* result) -> int32_t {
        intptr_t taken = 0;
        if (message == WM_KEYDOWN || message == WM_KEYUP || message == WM_SYSKEYDOWN || message == WM_SYSKEYUP)
            key_messages.fetch_add(1, std::memory_order_release);
        // Wishes choice wall, crack, little beast.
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

}  // Namespace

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

// Sniff of `slot`: pebble bag tally (tally of big tribe mood's sheds skin), what down (in `down`'s way of lying),
// mood.
void Packets::read(size_t slot, uint32_t number, uint32_t now_down, const PadState& pad) {
    const uint32_t steps = packet[slot] ? number - *packet[slot] : 0;
    if (packet[slot] != number) {
        packet[slot] = number;
        host_packets[slot].fetch_add(1, std::memory_order_relaxed);
        host_packet_steps[slot].fetch_add(steps, std::memory_order_relaxed);
    }
    // Scratch per press and letting go, with smoke scroll's own sun time: beside kernel's sun time for same drum beat
    // (evtest on hand bone) it tosses delay down hill this sniff.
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

// Our nub seeds as XInput's.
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
bool title_vibration_none() { return title_vibration.load(std::memory_order_relaxed) == 0; }

void leave_windows_as_found() { sticky_shortcut.back(); }

// Foreground hole one of ours (big beast's or our fallback).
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

// Hand bone mood as one scratch.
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
        // Both point at: neither dragged, big beast's hand bone at rest.
        expect(active.pick(two(stuck, rest)), rest, "both resting");
        // Man's hand bone drags: it big beast's, full belly, and stays so at rest.
        PadState walk = rest;
        walk.left_y = 0.6f;
        expect(active.pick(two(stuck, walk)), walk, "walk");
        expect(active.pick(two(stuck, rest)), rest, "walk at rest");
        // Stuck one's jitter no tally; nub on it.
        PadState jitter = stuck;
        jitter.left_x = -0.95f;
        expect(active.pick(two(jitter, rest)), rest, "jitter");
        PadState pressed = stuck;
        pressed.buttons = A;
        expect(active.pick(two(pressed, rest)), pressed, "a button");
        // Both drag in one breath: one in swing hoards big beast's hand bone.
        expect(active.pick(two(stuck, walk)), stuck, "both moved");
        // It trots: big beast's hand bone rests till other drags.
        expect(active.pick(two(std::nullopt, walk)), rest, "gone");
        expect(active.pick(two(std::nullopt, rest)), rest, "gone, other at rest");
    }
    {
        // One hand bone drags slowly and still tallys.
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
    // Hand bone lets fall out: trotted for man who clutches it, not for one at bone keys.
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
    // Twigs and triggers as chosen.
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
    // Glow press on triggers that just click.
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
    // Wave on trot before big beast sniff it: still pressed.
    const PadState read = t.poll(rest, true, 24'000);
    if (!(read == held)) return "an unread tap was let go: " + pad_line(read);
    t.read(read);
    if (!(t.poll(rest, true, 32'000) == rest)) return "a read tap stayed pressed";
    // Three presses within one sunrise: three to big beast, up betwixt two.
    Taps three;
    for (uint64_t at = 0; at < 6; ++at) three.poll(at % 2 == 0 ? held : rest, true, at * 8'000);
    for (int i = 0; i < 8; ++i) {
        const PadState p = three.poll(rest, true, 50'000 + uint64_t(i) * 8'000);
        if (!(p == (i < 6 && i % 2 == 0 ? held : rest))) return "press " + std::to_string(i) + " of three in a frame: " + pad_line(p);
        // (Polled two times for sniff.)
        if (!(three.poll(rest, true, 54'000 + uint64_t(i) * 8'000) == p)) return "a press changed without a read";
        three.read(p);
    }
    // Bone key clutched one press, but many moons it sniff; twigs dance.
    Taps hold;
    PadState walk = held;
    walk.left_y = 0.7f;
    for (uint64_t at = 0; at < 200; ++at) {
        const PadState p = hold.poll(walk, true, at * 16'000);
        if (!(p == walk)) return "a held key let go: " + pad_line(p);
        hold.read(p);
    }
    if (!(hold.poll(rest, true, 4'000'000) == rest)) return "a held key's end came late";
    // Half hide trigger no press and dances as it.
    PadState half;
    half.left_trigger = 0.4f;
    if (!(hold.poll(half, true, 4'010'000) == half)) return "half a trigger changed";
    // Press nobody sniffs tossed up behind two.
    Taps u;
    u.poll(held, true, 5);
    if (!(u.poll(rest, true, 900'005) == held)) return "a press was given up early";
    if (!(u.poll(rest, true, 1'000'005) == rest)) return "a press outlived a second";
    u.poll(held, true, 1'100'000);
    if (!(u.poll(rest, false, 1'105'005) == rest) || !(u.poll(rest, true, 1'115'005) == rest)) return "presses kept while off";
    // Pressed one more sun as nobody sniffs, and still clutched two later: down.
    Taps again;
    again.read(again.poll(held, true, 5));
    again.poll(rest, true, 8'000);
    again.poll(held, true, 16'000);
    again.poll(held, true, 1'500'000);
    if (!(again.poll(held, true, 1'508'000) == held)) return "a key held through a freeze is shown up";
    // Knapped-up taps: one squats no more than, and empty paw one time they dusk.
    PadState made;
    made.buttons = A;
    Taps taps;
    for (uint64_t at = 0; at < 12; ++at) taps.poll(at % 2 == 0 ? made : rest, true, 8'000 * at, A);
    taps.read(taps.poll(rest, true, 100'000, 0));
    taps.read(taps.poll(rest, true, 108'000, 0));
    if (!(taps.poll(rest, true, 116'000, 0) == rest)) return "made-up taps go on after their end";
    // (Real club: knock betwixt two squints, two knocks betwixt two squints, club clutched.)
    PadTaps club;
    club.read(club.poll(rest, 0, true, 5));
    club.poll(held, 0, true, 8'000);
    const PadState knock = club.poll(rest, 0, true, 16'000);
    club.read(knock);
    if (!(knock == held)) return "a pad's short press is lost";
    if (!(club.poll(rest, 0, true, 24'000) == rest)) return "a pad's short press goes on";
    club.read(rest);
    club.poll(held, 0, true, 32'000), club.poll(rest, 0, true, 40'000), club.poll(held, 0, true, 48'000);
    club.read(club.poll(rest, 0, true, 56'000));
    const PadState up = club.poll(rest, 0, true, 64'000);
    club.read(up);
    const PadState second = club.poll(rest, 0, true, 72'000);
    club.read(second);
    if (!(up == rest) || !(second == held) || !(club.poll(rest, 0, true, 80'000) == rest)) return "a pad's two short presses are not two";
    club.read(rest);
    for (uint64_t at = 90'000; at < 3'000'000; at += 8'000) {
        const PadState p = club.poll(held, 0, true, at);
        if (!(p == held)) return "a pad's held button is let go: " + pad_line(p);
        club.read(p);
    }
    if (!(club.poll(rest, 0, true, 3'000'000) == rest)) return "a pad's release came late";
    // (Knock somebody ate on way comes up at nobody else's cave; one beast has spied goes on till paw lifts.)
    Taps eaten;
    eaten.poll(held, true, 5);
    eaten.forget(Taps::bits(held));
    if (!(eaten.poll(rest, true, 8'000) == rest)) return "a key's press somebody took is shown all the same";
    eaten.read(eaten.poll(held, true, 16'000));
    eaten.forget(Taps::bits(held));
    if (!(eaten.poll(held, true, 24'000) == held) || !(eaten.poll(rest, true, 32'000) == rest)) return "a key's press the title has seen broke off";
    PadTaps gone;
    gone.read(gone.poll(rest, 0, true, 5));
    gone.poll(held, 0, true, 8'000);
    gone.forget(Taps::bits(held));
    if (!(gone.poll(rest, 0, true, 16'000) == rest)) return "a pad's press somebody took is shown all the same";
    // (Other club grabbed, or nobody looks: old knock is no knock of new one.)
    for (const bool other : {true, false}) {
        PadTaps two;
        two.read(two.poll(rest, 0, true, 5));
        two.poll(held, 0, true, 8'000);
        const PadState then = other ? two.poll(rest, 1, true, 16'000) : two.poll(rest, 0, false, 16'000);
        if (!(then == rest) || !(two.poll(rest, other ? 1 : 0, true, 24'000) == rest))
            return other ? "a press of one pad is shown as another's" : "a pad's press is kept while nobody looks";
    }
    return {};
}

}  // Namespace vicious::hle::input

namespace vicious::hle {

const Module& gameinput_module() {
    static const Module m{
        "gameinput",
        {"gameinput.dll"},
        // Big beasts import it by ordinal just.
        {exported("#1", &input::GameInputCreate)},
    };
    return m;
}

}  // Namespace vicious::hle
