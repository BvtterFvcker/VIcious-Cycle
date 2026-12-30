// First person.
//
// The title has a whole first person view: a camera at the eyes, its own rules
// on foot, seated, with a weapon and with the phone, and an action that goes
// into it and out again. Nothing on a pad or a keyboard presses that action.
// F5 does, and a key of the player's own (FirstPerson). In first person the
// camera button leads back out. Until the first press all is the title's own.
//
// The view's component is updated once a frame. That update asks whether the
// action was pressed; the answer here is the title's, or yes when the key or
// the button says so and nothing holds the view: the switch itself, what it
// remembers for each kind of vehicle, the ways out for a cutscene, a death or a
// change of character are all the title's. The camera menu's entry stays usable
// in first person, and names it as a camera.
//
// Around it, each with a switch of its own:
//   VICIOUS_FIRST_PERSON_FADE    1: the black blink at the switch stays
//   VICIOUS_FIRST_PERSON_IDLE    0: the camera that comes after a while without
//                                input comes in first person too
//   VICIOUS_FIRST_PERSON_CRASH   0: so does the one that shows a crash
//   VICIOUS_FIRST_PERSON_STRAFE  1: the body keeps facing where the view does
// and the field of view (hle\guards\fov.cpp, VICIOUS_FIRST_PERSON_VIEW).
#include "app/firstperson.h"

#include <atomic>
#include <cstring>
#include <string>

#include "app/place.h"
#include "bridge/hle.h"
#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::app::firstperson {

namespace {

using hle::Level;
constexpr const char* TARGET = "vicious::firstperson";

// The view component: its table of functions and its update; what the update
// asks (the presses of this frame hold an action?), whether the title holds the
// camera's step, and the camera menu's list.
constexpr uintptr_t TABLE = 0x65B7D70, UPDATE = 0x42240E0, ASKED_AT = 0x42242DE, PRESSED = 0x14C9A0, HELD = 0x6DE550,
                    LIST = 0xAE2580, LIST_AT = 0x422446F, LIST_TEST = 0xAE25B4;
// The cameras' manager; "play an effect" and its calls: into first person, out
// of it, and a camera's own as it comes up.
constexpr uintptr_t MANAGER = 0x99FECE8, EFFECT = 0xB2CB00, INTO_AT = 0x420F421, OUT_AT = 0x420F4AB, COMES_UP_AT = 0x4238A7D;
// Where a camera that comes by itself is asked for, and the walk's look at which way the body faces.
constexpr uintptr_t WANTS_AT = 0x50697FF, FACING = 0x89B840, FACES_VIEW = 0xAB83D32;

// Fields of the component.
constexpr size_t COUNT = 0x84, CAMERAS = 0x88, MODE = 0x98, FORCED = 0xD0, PHONE_ASKS = 0xD6, PHONE = 0xD7, HOLDS = 0xE0, LATCH = 0xE9, PHONE_TOO = 0xED, SHOWN = 0xF0;
constexpr int32_t NORMAL = 0, FIRST = 2;
// The actions: into first person or out, and the camera button's two names.
constexpr uint32_t TOGGLE = 0x5596A781, VIEW = 0xBD4A4D8D, VIEW_TOO = 0xB36375C2;
constexpr uint32_t FIRST_CAMERA = 0xEE38E8E0, CRASH = 0x8EDAEADB;

uintptr_t g_base = 0;
uintptr_t g_update = 0, g_facing = 0;
// The component updated now (one thread), and whether the view is in first person.
uintptr_t g_view = 0;
std::atomic<bool> g_first{false};
// (Asked for once: before that nothing here changes a thing.)
std::atomic<bool> g_used{false};
bool g_fade = false, g_idle_kept = false;
uint32_t g_switches = 0, g_refused = 0;

template <class T>
T read(uintptr_t at) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(at), sizeof v);
    return v;
}
template <class T>
void write(uintptr_t at, T v) {
    std::memcpy(reinterpret_cast<void*>(at), &v, sizeof v);
}
bool flag(uintptr_t at) { return read<uint8_t>(at) != 0; }
template <class F>
F* title(uintptr_t rva) {
    return reinterpret_cast<F*>(g_base + rva);
}

// Whether something of the title's holds the camera button's step now, asked in
// the order the title asks (the last through a pointer it only follows then).
bool held(uintptr_t v) {
    if ((title<uint32_t(uintptr_t)>(HELD)(v) & 0xFF) != 0 || flag(v + FORCED) || flag(v + HOLDS)) return true;
    const auto set = read<uintptr_t>(v + 0x10), behind = read<uintptr_t>(v + 0x18);
    return set != 0 && behind != 0 && flag(behind);
}
bool phone(uintptr_t v) { return flag(v + PHONE_ASKS) || flag(v + PHONE) || flag(v + PHONE_TOO); }

// In place of the update's question for the toggle.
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
    if (mode != FIRST || !g_used.load(std::memory_order_relaxed)) return own;
    if ((pressed(count, events, VIEW) & 0xFF) == 0 && (pressed(count, events, VIEW_TOO) & 0xFF) == 0) return own;
    return phone(v) || held(v) ? own : 1;
}

// The camera menu's list in first person: that view after the title's own cameras.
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
    // The milliseconds since the last input, from which the title counts to its own idle camera.
    if (first && !g_idle_kept && g_used.load(std::memory_order_relaxed))
        if (const auto manager = read<uintptr_t>(g_base + MANAGER); manager != 0) write<uint32_t>(manager + 0xA7C, 0);
}

// In place of the three calls that play the switch's black blink.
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

// A camera that comes by itself, by its flags (bit 0 it wants to show, bit 3 it does without a button).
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

}  // namespace

bool on() { return g_first.load(std::memory_order_relaxed); }

void install(uintptr_t base) {
    g_base = base;
    // The update's question and what it calls, as they are known.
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

    g_fade = hle::env_trimmed("VICIOUS_FIRST_PERSON_FADE") == "1";
    if (!g_fade) {
        constexpr uint8_t INTO[5] = {0xE8, 0xDA, 0xD6, 0x91, 0xFC}, OUT[5] = {0xE8, 0x50, 0xD6, 0x91, 0xFC}, UP[5] = {0xE8, 0x7E, 0x40, 0x8F, 0xFC};
        e = place::call(base + INTO_AT, INTO, &effect);
        if (e.empty()) e = place::call(base + OUT_AT, OUT, &effect);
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

}  // namespace vicious::app::firstperson
