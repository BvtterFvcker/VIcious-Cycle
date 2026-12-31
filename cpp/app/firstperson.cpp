// Head tribesman.
//
// Big beast full belly head tribesman window hole: eye at eyes, own rules on foot, seated, with weapon and with
// phone, and action that trots into it and out one more sun. Empty paw on hand bone or bone board presses that
// action. F5, and bone key of man's own (FirstPerson). In head tribesman eye nub leads home out. Till head press all
// big-beast own.
//
// Window hole's component updated one time sunrise. That fresh news grunts for if so action pressed; echo this rock
// big beast's, or yes when bone key or nub howls out so and empty paw clutches window hole: lever itself, what it
// remembers for each kind of vehicle, the ways out for a cutscene, a death or a
// Shed skin of scratch mark all big beast's. Eye choice wall's carving stays usable in head tribesman, and call
// sounds it as eye.
//
// Around it, each with lever of own: VICIOUS_FIRST_PERSON_FADE 1: black blink at lever stays
// VICIOUS_FIRST_PERSON_IDLE 0: eye that wanders in behind as without
//                                input comes in first person too
// VICIOUS_FIRST_PERSON_CRASH 0: so one that points at fall VICIOUS_FIRST_PERSON_STRAFE 1: belly hoards facing where
// window hole
//   VICIOUS_FIRST_PERSON_SEATED  1: getting into a vehicle goes in, getting out goes out
// VICIOUS_FIRST_PERSON_PHONE 0: phone no trot into it and patch of window hole (hle\guards\fov.cpp,
// VICIOUS_FIRST_PERSON_VIEW).
#include "app/firstperson.h"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <string>

#include "app/place.h"
#include "bridge/hle.h"
#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::app::firstperson {

namespace {

using place::read;

using hle::Level;
constexpr const char* TARGET = "vicious::firstperson";

// Window hole component: stone table of tricks and fresh news; what fresh news grunts for (presses of this sunrise
// clutch action?), if so big beast clutches eye's step, and eye choice wall's trail.
constexpr uintptr_t TABLE = 0x65B7D70, UPDATE = 0x42240E0, ASKED_AT = 0x42242DE, PRESSED = 0x14C9A0, HELD = 0x6DE550,
                    SWITCH = 0xAA00F0, SWITCH_AT = 0x4224457, LIST = 0xAE2580, LIST_AT = 0x422446F, LIST_TEST = 0xAE25B4;
// Eyes's manager; "play an effect" and shouts: into head tribesman, out of it, and eye's own as it wanders in up.
constexpr uintptr_t MANAGER = 0x99FECE8, EFFECT = 0xB2CB00, INTO_AT = 0x420F421, OUT_AT = 0x420F4AB, COMES_UP_AT = 0x4238A7D;
// Where eye that wanders in on own feet grunted for for, and stalk's squint at that way belly faces.
constexpr uintptr_t WANTS_AT = 0x50697FF, FACING = 0x89B840, FACES_VIEW = 0xAB83D32;

// Patches of component.
constexpr size_t COUNT = 0x84, CAMERAS = 0x88, MODE = 0x98, ONCE = 0xA4, FORCED = 0xD0, PHONE_ASKS = 0xD6, PHONE = 0xD7, HOLDS = 0xE0, LATCH = 0xE9, PHONE_TOO = 0xED, SHOWN = 0xF0;
constexpr int32_t NORMAL = 0, FIRST = 2;
// Actions: into head tribesman or out, and eye nub's two call sounds.
constexpr uint32_t TOGGLE = 0x5596A781, VIEW = 0xBD4A4D8D, VIEW_TOO = 0xB36375C2;
constexpr uint32_t FIRST_CAMERA = 0xEE38E8E0, CRASH = 0x8EDAEADB;

uintptr_t g_base = 0;
uintptr_t g_update = 0, g_facing = 0;
// Component updated this sun (one hunter), and if so window hole in head tribesman.
uintptr_t g_view = 0;
std::atomic<bool> g_first{false};
// (Grunted for for one time: before that empty paw this rock sheds skin thing.)
std::atomic<bool> g_used{false};
bool g_fade = false, g_idle_kept = false, g_seated = false;
uint32_t g_switches = 0, g_refused = 0;

template <class T>
void write(uintptr_t at, T v) {
    std::memcpy(reinterpret_cast<void*>(at), &v, sizeof v);
}
bool flag(uintptr_t at) { return read<uint8_t>(at) != 0; }
template <class F>
F* title(uintptr_t rva) {
    return reinterpret_cast<F*>(g_base + rva);
}

// If so some bone of big beast's clutches eye nub's step this sun, grunted for in marching order big beast grunts for
// (tail thru pointing stick it just follows next sun).
bool held(uintptr_t v) {
    if ((title<uint32_t(uintptr_t)>(HELD)(v) & 0xFF) != 0 || flag(v + FORCED) || flag(v + HOLDS)) return true;
    const auto set = read<uintptr_t>(v + 0x10), behind = read<uintptr_t>(v + 0x18);
    return set != 0 && behind != 0 && flag(behind);
}
bool phone(uintptr_t v) { return flag(v + PHONE_ASKS) || flag(v + PHONE) || flag(v + PHONE_TOO); }

// (Sat down on some bone that rolls, floats or flies: in. Up on own feet: out. Beast grunted for for three breaths,
// for it many moons clutches eye as door still crack; behind that wish forgotten, and F5 as ever.)
bool seat_wants(uintptr_t v, int32_t mode) {
    static bool sat = false;
    static uint64_t until = 0;
    const bool sits = hle::input::look::seat_at(g_base) != hle::input::look::Seat::None;
    const uint64_t now = GetTickCount64();
    if (sits != sat) sat = sits, until = now + 3000;
    if (until == 0) return false;
    if ((mode == FIRST) == sits || now > until) until = 0;
    if (until == 0 || phone(v) || held(v)) return false;
    until = 0;
    g_used.store(true, std::memory_order_relaxed);
    return true;
}

// in skin of fresh news's question for toggle.
uint32_t asked(uint32_t count, const uint32_t* events, uint32_t action) {
    const auto pressed = title<uint32_t(uint32_t, const uint32_t*, uint32_t)>(PRESSED);
    const uint32_t own = pressed(count, events, action);
    const uintptr_t v = g_view;
    const bool key = hle::input::bindings::first_person_asked();
    if ((own & 0xFF) != 0 || v == 0 || action != TOGGLE) return own;
    const int32_t mode = read<int32_t>(v + MODE);
    if (flag(v + LATCH) || (mode != NORMAL && mode != FIRST)) return own;
    if (key) {
        const bool no = phone(v) || held(v);
        if (!no) g_used.store(true, std::memory_order_relaxed);
        else if (g_refused++ < 8) hle::log(Level::Info, TARGET, "first person: not now, the game holds the camera");
        return no ? own : 1;
    }
    if (g_seated && seat_wants(v, mode)) return 1;
    if (mode != FIRST || !g_used.load(std::memory_order_relaxed)) return own;
    if ((pressed(count, events, VIEW) & 0xFF) == 0 && (pressed(count, events, VIEW_TOO) & 0xFF) == 0) return own;
    return phone(v) || held(v) ? own : 1;
}

// Pup talking stone in hand: beast wishes itself at tail of eyes to squint at it. Wish for one beat, laid down just
// before beast squints at wishes, trots before all others: stay where you. (Who at tail of eyes old news stays that
// rock.)
void look_from(uintptr_t v) {
    static bool inside = false;
    if (!phone(v)) inside = read<int32_t>(v + MODE) == FIRST;
    else if (!inside) write<int32_t>(v + ONCE, NORMAL);
    title<void(uintptr_t)>(SWITCH)(v);
}

// Eye choice wall's trail in head tribesman: that window hole behind big-beast own eyes.
void list(uintptr_t v) {
    title<void(uintptr_t)>(LIST)(v);
    const uint32_t count = read<uint32_t>(v + COUNT);
    if (!g_used.load(std::memory_order_relaxed) || read<int32_t>(v + MODE) != FIRST) return;
    if (count == 0 || count >= 4 || phone(v) || held(v)) return;
    write(v + CAMERAS + 4 * count, FIRST_CAMERA);
    write(v + SHOWN, count);
    write(v + COUNT, count + 1);
}

void update(uintptr_t v) {
    g_view = read<uintptr_t>(v) == g_base + TABLE ? v : 0;
    reinterpret_cast<void (*)(uintptr_t)>(g_update)(v);
    if (g_view == 0) return;
    g_view = 0;
    const bool first = read<int32_t>(v + MODE) == FIRST;
    if (first != g_first.load(std::memory_order_relaxed)) {
        g_first.store(first, std::memory_order_relaxed);
        vicious_hle_first_person(first ? 1 : 0);
        if (g_switches++ < 8) hle::log(Level::Info, TARGET, first ? "first person: in" : "first person: out");
    }
    // Blinks since tail input, from that big beast tallys to own idle eye.
    if (first && !g_idle_kept && g_used.load(std::memory_order_relaxed))
        if (const auto manager = read<uintptr_t>(g_base + MANAGER); manager != 0) write<uint32_t>(manager + 0xA7C, 0);
}

// in skin of three shouts that play lever's black blink.
void effect(uint32_t name, uint32_t layer, uint32_t how, float weight, uint32_t last) {
    const auto manager = read<uintptr_t>(g_base + MANAGER);
    const auto settings = manager ? read<uintptr_t>(manager + 0x270) : 0;
    if (g_used.load(std::memory_order_relaxed) && settings && read<uint32_t>(settings + 0x190) == name) {
        static bool said = false;
        if (!said) hle::log(Level::Info, TARGET, "first person: the switch's blink is left out");
        said = true;
        return;
    }
    title<void(uint32_t, uint32_t, uint32_t, float, uint32_t)>(EFFECT)(name, layer, how, weight, last);
}

// Eye that wanders in on own feet, by feathers (seed 0 it wants to point at, seed 3 it without nub).
uint32_t wants(uintptr_t camera) {
    const uint8_t flags = read<uint8_t>(camera + 0x34);
    if ((flags & 9) == 0 || !g_first.load(std::memory_order_relaxed) || !g_used.load(std::memory_order_relaxed)) return flags;
    const auto settings = read<uintptr_t>(camera);
    return settings && read<uint32_t>(settings) == CRASH ? flags & ~9u : flags;
}

void facing() {
    reinterpret_cast<void (*)()>(g_facing)();
    if (g_first.load(std::memory_order_relaxed) && g_used.load(std::memory_order_relaxed)) write<uint8_t>(g_base + FACES_VIEW, 1);
}

void part(const char* what, const std::string& error) {
    if (error.empty())
        hle::log(Level::Info, TARGET, std::string("first person: ") + what);
    else
        hle::log(Level::Warn, TARGET, std::string("first person: not ") + what + ": " + error);
}

}  // Namespace

bool on() { return g_first.load(std::memory_order_relaxed); }

void install(uintptr_t base) {
    g_base = base;
    // Fresh news's question and what it shouts, as they smelled.
    constexpr uint8_t WINDOW[] = {0x41, 0xB8, 0x81, 0xA7, 0x96, 0x55, 0x8B, 0xB8, 0x94, 0x0E, 0x00, 0x00, 0x48, 0x8B, 0x98, 0x98,
                                  0x0E, 0x00, 0x00, 0x89, 0xF9, 0x48, 0x89, 0xDA, 0xE8, 0xBD, 0x86, 0xF2, 0xFB};
    constexpr uint8_t PRESSED_IS[] = {0x85, 0xC9, 0x74, 0x27, 0x89, 0xC8, 0x45, 0x31},
                      HELD_IS[] = {0x80, 0xB9, 0xDC, 0x00, 0x00, 0x00, 0x01, 0x75}, UPDATE_IS[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x68},
                      ASK[5] = {0xE8, 0xBD, 0x86, 0xF2, 0xFB};
    if (!place::same(base + 0x42242C6, WINDOW) || !place::same(base + PRESSED, PRESSED_IS) || !place::same(base + HELD, HELD_IS))
        return hle::log(Level::Warn, TARGET, "first person: the title's code is another one here; nothing placed");
    if (const std::string e = place::detour(base + UPDATE, UPDATE_IS, &update, g_update); !e.empty())
        return hle::log(Level::Warn, TARGET, "first person: the view's update was not placed: " + e);
    if (const std::string e = place::call(base + ASKED_AT, ASK, &asked); !e.empty())
        return hle::log(Level::Warn, TARGET, "first person: the question for the toggle was not placed: " + e);
    hle::log(Level::Info, TARGET, "first person: F5 goes in and out");

    // The list is filled only in the normal view (cmp [rsi+98h], eax with eax 0; jne out): in first person too.
    constexpr uint8_t TEST[] = {0x39, 0x86, 0x98, 0x00, 0x00, 0x00}, LISTED[5] = {0xE8, 0x0C, 0xE1, 0x8B, 0xFC};
    constexpr uint8_t STUB[] = {0xF7, 0x86, 0x98, 0x00, 0x00, 0x00, 0xFD, 0xFF, 0xFF, 0xFF, 0xC3};  // test dword [rsi+98h], ~2; ret
    std::string e = place::call(base + LIST_AT, LISTED, &list);
    if (e.empty()) e = place::stub(base + LIST_TEST, TEST, STUB);
    part("an entry of the camera menu", e);

    g_seated = hle::env_trimmed("VICIOUS_FIRST_PERSON_SEATED") == "1";
    if (hle::env_trimmed("VICIOUS_FIRST_PERSON_PHONE") == "0") {
        constexpr uint8_t SWITCH_IS[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x8B, 0x89, 0xA4, 0x00, 0x00, 0x00},
                          SWITCHED[5] = {0xE8, 0x94, 0xBC, 0x87, 0xFC};
        part("without the phone's own way in", place::same(base + SWITCH, SWITCH_IS) ? place::call(base + SWITCH_AT, SWITCHED, &look_from) : "other code there");
    }
    g_fade = hle::env_trimmed("VICIOUS_FIRST_PERSON_FADE") == "1";
    if (!g_fade) {
        constexpr uint8_t GOES_IN[5] = {0xE8, 0xDA, 0xD6, 0x91, 0xFC}, GOES_OUT[5] = {0xE8, 0x50, 0xD6, 0x91, 0xFC}, UP[5] = {0xE8, 0x7E, 0x40, 0x8F, 0xFC};
        e = place::call(base + INTO_AT, GOES_IN, &effect);
        if (e.empty()) e = place::call(base + OUT_AT, GOES_OUT, &effect);
        if (e.empty()) e = place::call(base + COMES_UP_AT, UP, &effect);
        part("without the black blink at the switch", e);
    }
    g_idle_kept = hle::env_trimmed("VICIOUS_FIRST_PERSON_IDLE") == "0";
    if (hle::env_trimmed("VICIOUS_FIRST_PERSON_CRASH") != "0") {
        // mov al, [rdi+34h]; test al, 1: the flags as `wants` tells them. (r8 to r11, rcx and rdx hold nothing there.)
        constexpr uint8_t FLAGS[] = {0x8A, 0x47, 0x34, 0xA8, 0x01, 0x75, 0x2B, 0xA8, 0x08, 0x74, 0x0D, 0x48, 0x39, 0xBE, 0x90, 0x02, 0x00, 0x00};
        uint8_t code[] = {0x48, 0x89, 0xF9,                                // mov rcx, rdi
                          0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,              // mov rax, wants
                          0x48, 0x83, 0xEC, 0x28, 0xFF, 0xD0,              // sub rsp, 28h; call rax
                          0x48, 0x83, 0xC4, 0x28, 0xA8, 0x01, 0xC3};       // add rsp, 28h; test al, 1; ret
        const uintptr_t to = reinterpret_cast<uintptr_t>(&wants);
        std::memcpy(code + 5, &to, 8);
        e = place::same(base + WANTS_AT, FLAGS) ? place::stub(base + WANTS_AT, place::Code(FLAGS, 5), code) : "other code there";
        part("kept through a crash", e);
    }
    if (hle::env_trimmed("VICIOUS_FIRST_PERSON_STRAFE") == "1") {
        constexpr uint8_t IS[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x20};
        part("with the body facing where the view does", place::detour(base + FACING, IS, &facing, g_facing));
    }
}

}  // Namespace vicious::app::firstperson
