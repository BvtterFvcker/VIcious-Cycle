// gameinput.dll and the input around it (cpp/hle/input): what its parts
// share. hub.cpp is the API (the input object, its two devices, readings,
// the poll and rumble threads, XInput); host_sdl.cpp the host's pads
// through SDL3; bindings.cpp the keyboard and mouse on the pad
// (bindings.ini); menu_mouse.cpp the mouse in the title's menus;
// replay.cpp VICIOUS_INPUT_SCRIPT; counts.cpp the input report lines;
// look_native.cpp mouse look.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "hle/registry.h"

namespace vicious::hle::input {

// Gamepad buttons; the title maps each bit to one of its pad buttons.
constexpr uint32_t MENU = 0x1, VIEW = 0x2, A = 0x4, B = 0x8, X = 0x10, Y = 0x20, UP = 0x40, DOWN = 0x80,
                   LEFT = 0x100, RIGHT = 0x200, LEFT_SHOULDER = 0x400, RIGHT_SHOULDER = 0x800,
                   LEFT_STICK = 0x1000, RIGHT_STICK = 0x2000;

// Host pad slots: what the host's source lists, joined into the one pad.
constexpr size_t kPads = 4;
// The title's devices: the gamepad, the keyboard.
constexpr size_t kPad = 0;
constexpr size_t kKeyboard = 1;
constexpr size_t kDevices = 2;

// A gamepad reading: triggers 0 to 1, sticks -1 to 1 (up positive).
struct PadState {
    uint32_t buttons = 0;
    float left_trigger = 0, right_trigger = 0, left_x = 0, left_y = 0, right_x = 0, right_y = 0;

    bool operator==(const PadState&) const = default;
    // Whether anything on the pad is pressed or held off its rest.
    bool pressed() const;
};

// One key held down: scan code (0xE0xx when extended), character, key.
struct KeyState {
    uint32_t scan_code = 0;
    uint32_t code_point = 0;
    uint8_t virtual_key = 0;
    bool dead_key = false;

    bool operator==(const KeyState&) const = default;
};
static_assert(sizeof(KeyState) == 12 && sizeof(PadState) == 28);

using Pads = std::array<std::optional<PadState>, kPads>;
using Keys = std::vector<KeyState>;

// Motor speeds: the low and the high frequency motor, and the motors at the
// left and the right trigger.
struct Motors {
    uint16_t low = 0, high = 0, left = 0, right = 0;
    bool operator==(const Motors&) const = default;
};

// Sets a pad's motor speeds on the host, by its slot.
using Rumbler = std::function<void(size_t, const Motors&)>;

// At the title's exit: the pads' motors stop, and a DualSense's triggers go
// free again (an effect set on them holds in the pad until the next).
void let_pads_go_at_exit();
// The vibration strength in the game's own menu, 0 to 10; at 0 the pads' motors
// and a DualSense's triggers stay still.
void title_vibration_is(uint32_t level);
bool title_vibration_none();
// How strong the pads' motors run, of what the title asks (0 to 1).
float vibration_level();
// What the game changed in Windows while played with the keyboard, as it was
// (the Sticky Keys shortcut): at the end of the process, and on a fault.
void leave_windows_as_found();
// The DualSense triggers setting; a pad connected follows it at once.
void triggers_set(bool on);
// Whether Windows lists a DualSense (or its Edge) now, by USB or Bluetooth;
// asked of it at most once in two seconds.
bool dualsense_there();

// The host's input.
class Source {
public:
    virtual ~Source() = default;
    // The pad in host slot `slot`, none when the slot is empty.
    virtual std::optional<PadState> pad(size_t slot) = 0;
    // Apart from the source: the host's call can block, and must not hold
    // up the readings.
    virtual Rumbler rumbler() = 0;
};

// Microseconds, the clock of every timestamp we hand out.
uint64_t now();

// A pad of the host's (not the script, not the keyboard) has pressed
// something since the start.
extern std::atomic<bool> host_pad_used;
// The key messages our windows had, up or down.
extern std::atomic<uint32_t> key_messages;
// Per host slot: the times the host's state for it changed (its packet
// number), and by how much its packet number rose, since the last report.
extern std::atomic<uint64_t> host_packets[kPads];
extern std::atomic<uint64_t> host_packet_steps[kPads];

// What a read of a host slot with a pad feeds besides its state, for either
// host source: the packet counts, a debug line per press and release, and
// host_pad_used.
struct Packets {
    std::optional<uint32_t> packet[kPads];
    // Per slot, what was down when last read: XInput's button bits, and above
    // them the two triggers past half way.
    uint32_t down[kPads] = {};
    void read(size_t slot, uint32_t packet, uint32_t down, const PadState& pad);
    // `slot` was found empty: the next pad there starts a count of its own.
    void gone(size_t slot) { packet[slot].reset(); }
};

// The XInput side (hub.cpp), shared with SDL's.
PadState from_xinput(uint16_t buttons, uint8_t left_trigger, uint8_t right_trigger, int16_t lx, int16_t ly,
                     int16_t rx, int16_t ry);
uint16_t xinput_buttons(uint32_t buttons);
// The foreground window is one of ours (the title's or our fallback).
bool focused();

// For the test: the joins of pads and keys, each as one line.
std::string pad_line(const PadState& p);
std::string test_fallback(const Keys& keys);
// The pad-last-moved pick's cases (hub.cpp ActivePad): empty when all hold.
std::string test_active_pad();
// For the test: keyboard driving's pad at the wheel and its bindings lines;
// empty when right, else what is wrong.
namespace bindings {
std::string test_at_the_wheel();
}
std::string test_with_keys(const PadState& pad, const PadState& keys);
// The kept presses' cases (hub.cpp Taps): empty when all hold.
std::string test_taps();

// ---- host_sdl.cpp ----
// SDL3's pads with the keyboard's keys (hub.cpp), or why not.
std::unique_ptr<Source> sdl_start(std::string& why);

// ---- padtrack.cpp: the title's own vibration track on a DualSense ----
namespace track {
// (Before sunrise. Else now() sees nobody.)
void install(uintptr_t base);
// The DualSenses there are: one on a cable; the path of one without (null: none).
void pad(bool cable, const char* path);
// The one that plays is on a cable.
bool by_cable();
// The track plays on the pad now: its motors stay still, their strengths hum along.
bool playing();
void motors(uint16_t low, uint16_t high);
// At the game's end.
void leave();
}  // namespace track

// ---- carfeel.cpp: what the player's vehicle does, for hands ----
namespace car {
// How it moves, in m/s: to its right, forward, up in the world; which way it
// points (radians); when that was (clock()).
struct Motion {
    float side = 0, forward = 0, up = 0, turn = 0;
    int64_t at = 0;
};
// The last of it; false: nobody drives.
bool latest(Motion& m);
// 0 to 1: the left and the right trigger's motor; for a wheel the pull to the
// middle, the push to a side (-1 to 1) and the shake.
struct Pushes {
    float left = 0, right = 0, middle = 0, turn = 0, shake = 0;
};
// One for each pad, asked every few milliseconds; null: nobody drives.
class Feel {
public:
    Pushes next(const Motion* m, float gas, float brake, int64_t now);

private:
    Motion last_;
    int64_t now_ = 0;
    float pull_ = 0, fall_ = 0, knock_ = 0, bump_ = 0, skids_ = 0, loose_ = 0, beat_ = 0;
};
// VICIOUS_CAR_TRIGGERS: how strong; 0: not asked for.
float triggers();
// Microseconds.
int64_t clock();
// (Before sunrise. Else now() sees nobody.)
void install(uintptr_t base);
}  // namespace car

// ---- wheel.cpp: a racing wheel as a pad ----
namespace wheel {
// VICIOUS_WHEEL.
bool wanted();
// Whether SDL's device is a wheel this part reads (not a pad then).
bool takes(uint32_t id);
struct State {
    uint32_t buttons = 0;
    float turn = 0, gas = 0, brake = 0;
    bool operator==(const State&) const = default;
};
// The wheel as it stands, none: none is there. On the thread that owns SDL.
std::optional<State> tick();
void leave();
std::string parsed_for_test(std::string_view text);
}  // namespace wheel

// An environment variable's value as set, empty when unset (hub.cpp).
std::wstring env_wide(const wchar_t* name);

// ---- replay.cpp ----
// VICIOUS_INPUT_SCRIPT around the host's source.
std::unique_ptr<Source> script_wrap(std::unique_ptr<Source> host);
// For the test: a script's steps, or the bad line and why.
std::string script_parsed(const std::string& text);

// A float as the replay files hold one (replay.cpp): an optional sign,
// digits with a point, an exponent, inf or NaN; nothing else.
std::optional<float> parse_f32(std::string_view s);
// An f32 as the shortest text that reads back, and an f64 the same, a whole
// number keeping its ".0".
std::string display_f32(float v);
std::string debug_f64(double v);

// ---- bindings.cpp: mouse and keyboard as a pad, from bindings.ini ----
namespace bindings {
// The achievements' page has the input.
extern std::atomic<bool> menu_open;
// The pad the keyboard and mouse press from bindings.ini this poll, none
// when it is off.
std::optional<PadState> sample(const Keys& keys);
// (Buttons whose taps we make up now.)
uint32_t made_taps();
const std::vector<uint8_t>& keyboard_keys();
// The title's own keyboard reading without the keys that pressed the pad at
// the last sample: a bound key does one thing.
void title_keys(Keys& keys);
// For the test: which keys the title's keyboard keeps, on foot and at the
// wheel; empty when all hold.
std::string test_title_keys();
// (Small wall, tried. Empty: good.)
std::string test_by_seat();
// The windows' message handler: 1 with `result` set when it handled one.
int32_t window_message(uintptr_t hwnd, uint32_t msg, uintptr_t wparam, intptr_t lparam, intptr_t* result);
// A pad press read (hub.cpp): the arrow on the title's menus rests (hidden)
// until the mouse moves again.
void pad_pressed();
// The native look's settings: NativeAim, AimSensitivity (radians per mouse
// count, unset: none), InvertY and MenuMouse.
struct Aim {
    bool native = true;
    std::optional<float> sensitivity;
    bool invert_y = false;
    bool menus = true;
    // The mouse look's speed with the aim held and through a scope, of the
    // plain one's, and whether a slow pan is made even.
    float aim_factor = 1.0f, scope_factor = 1.0f;
    bool smooth = false;
    // MouseAhead: the look goes on a little further than the mouse, taken back after.
    bool ahead = false;
};
// None while mouse and keyboard is off.
std::optional<Aim> aim_settings();
// (Pebble of one wheel click, and reed wanted. No file: as on first morning.)
struct WheelSet {
    float step = 0.02f;
    bool bar = true;
};
WheelSet wheel_set();
// The title's own actions that have a key, a bit each (actions::Action).
uint32_t own_actions();
// (Any rider with own signs? VICIOUS_KEYS_BY_SEAT=1.)
bool seats();
// Whether F5 or the key FirstPerson was pressed since the last call (app\firstperson.cpp).
bool first_person_asked();
// (Every poll. Pad hunter has F5 too.)
void first_person_key(const Keys& keys);
// (Presses of SeatForward less SeatBack, SeatUp less SeatDown, since asked last.)
struct SeatMoves {
    int ahead = 0, up = 0;
};
SeatMoves seat_moves();
bool enabled();
// The keys the file binds to a pad control (core::pad::Control's order), at
// most `cap` in `keys`: their count; -1 while mouse and keyboard is off.
int32_t bound_keys(uint32_t control, uint8_t* keys, size_t cap);
// For the test: a bindings file as read, or what is wrong.
std::string parsed_for_test(const std::string& text);
}  // namespace bindings

// ---- menu_mouse.cpp: the mouse on the title's menus and map ----
namespace menu_mouse {
// What the mouse is for now.
enum class UiMode { None, Menu, Map };
// One drag step since the map last took one: where the cursor was and is
// (normalized to the client area), and by how many pixels it moved.
struct DragStep {
    float prev_norm[2] = {0, 0};
    float cur_norm[2] = {0, 0};
    int32_t dx_px = 0, dy_px = 0;
};
std::array<float, 2> cursor_norm();
std::optional<std::array<float, 2>> take_hover_if_moved();
bool map_cursor_active();
void set_map_cursor_active(bool on);
int32_t take_zoom_wheel();
std::optional<DragStep> take_drag();
bool window_message(UiMode mode, void* hwnd, uint32_t message, uintptr_t wparam, intptr_t lparam);
PadState pad(UiMode mode, uint32_t buttons_held);
}  // namespace menu_mouse

// ---- controls.cpp: what the title's own control table says ----
namespace controls {
enum class Layout : uint8_t { Unknown, Standard, Classic };
// The right stick moves a small game's lock, reel or dial now.
bool stick_game();
// The button layout chosen in the title's menu.
Layout layout();
// On a bicycle: the buttons (PadState's bits) that pedal and brake it, 0 where
// that is a trigger or there is no bicycle.
struct Cycle {
    uint32_t pedal = 0, brake = 0;
};
Cycle cycle();
// (Fist and arrow fill sit on one stone. One of them can sleep.)
enum : uint32_t { MELEE_OFF = 1, RELOAD_OFF = 2 };
// The button (PadState's bit) that reloads.
uint32_t reload_button();
// Whether one of the two can be switched off alone; what is to be off from the
// title's next update on; what is.
bool can_switch_off();
void switch_off(uint32_t what);
uint32_t switched_off();
// (Before sunrise. Else now() sees nobody.)
void install(uintptr_t base);
}  // namespace controls

// ---- ownactions.cpp: the title's own actions on keys of their own ----
namespace actions {
enum Action : uint32_t { NEXT_WEAPON, LAST_WEAPON, NEXT_ITEM, LAST_ITEM, LIGHTS, THROW, SHOULDER, DIVE, CAR_AIM, COUNT };
// The title takes them now.
bool ready();
// The actions held, a bit each; the title's input thread presses them.
void press(uint32_t held);
// (Before sunrise. Else now() sees nobody.)
void install(uintptr_t base, uint32_t wanted);
}  // namespace actions

// ---- look_native.cpp: 1:1 mouse aiming through the title's look ----
namespace look {
bool installed();
bool captured();
void set_captured(void* hwnd, bool on);
void window_message(void* hwnd, uint32_t message, intptr_t lparam);
bool radial_wheel_active();
// The phone is up in the world (kBuild only).
bool phone_up();
// The title takes no look in the world now: the mouse is the right stick.
bool no_look();
// A vehicle's cinema camera (or another that is not the player's) makes the
// picture (kBuild only).
bool cinema();
// Through a weapon's scope, the aim held.
bool scoped();
void set_aiming(bool on);
bool aim_held();
// (Mouse is the free eye's: hunter eye gets none. Then how far since last ask, radians: left, up.)
void eye_looks(bool on);
struct EyeTurn {
    float left = 0, up = 0;
};
EyeTurn eye_turn();
// The look's speed times `factor` from now on; what it is then.
float change_speed(float factor);
// For the test: MouseSmoothing; empty when right.
std::string test_evened();
// Why the mouse is not the look's now, none in the world.
const char* menu_or_paused();
// (Question box up, asked of box itself.)
bool modal_open();
menu_mouse::UiMode ui_mode();
bool map_zoom_hooked();
// Where the local player sits, read from the title's entity state (kBuild
// only): none on foot, out of play, or without the look's hooks.
enum class Seat : uint8_t { None, Driver, AircraftPilot, Passenger };
Seat seat();
Seat seat_at(uintptr_t base);
}  // namespace look

// ---- whereabouts.cpp ---- (hawk: what hunter rides, how angry the tribe)
namespace whereabouts {
enum class Ride : uint8_t { None, Land, Plane, Helicopter, Airship, Boat, Other };
struct Now {
    // (Hunter is there.)
    bool there = false;
    // (None: own feet.)
    Ride ride = Ride::None;
    // (Cave number of beast. 0xff: own feet.)
    uint8_t kind = 0xff;
    // (Name of beast's breed. 0: own feet.)
    uint32_t breed = 0;
    // (0 calm. -1 hawk does not know.)
    int32_t wanted = -1;
    bool operator==(const Now&) const = default;
};
// (Number to beast.)
Ride ride_of(uint8_t kind);
// (Before sunrise. Else now() sees nobody.)
void install(uintptr_t base);
// (Any hand may ask. Hawk looks 20 times a breath, no more.)
Now now();
}  // namespace whereabouts

// ---- counts.cpp: nothing is counted in a release build ----
namespace counts {
// The reading functions the title may call, by the table's order.
enum class Call { Current = 0, Next = 1, Previous = 2, Temporal = 3 };
using Duration = std::chrono::nanoseconds;
void call(Call call, std::optional<size_t> device);
void failed(std::optional<size_t> device, bool too_old);
void timestamp();
void pad_reading(size_t device, uint64_t sequence, uint64_t timestamp, uint64_t newest, bool current);
void poll_begins();
void key_look(Duration took);
void polled();
void get_state(Duration took, bool connected);
void set_state(Duration took);
void rumble(Duration wait);
void host_pads(const Pads& pads, uint64_t at);
void changed(size_t device, uint64_t sequence, uint64_t at);
void presented();
void report();
}  // namespace counts

// skipgate.cpp: a cutscene's skip kept back while its scenes load.
namespace skipgate {
void install(uintptr_t base);
void pass(PadState& pad, PadState& typed, Keys& keys);
// Whether one of the title's cutscenes plays or loads, and its file requests
// under way (0 in a build whose list is not known).
bool cutscene();
int32_t requests();
}  // namespace skipgate

// startpress.cpp: the start screen passed over (VICIOUS_SKIP_START=1).
namespace startpress {
void install();
void pass(PadState& pad, const PadState& typed, const Keys& keys, int32_t requests);
std::string test();
}  // namespace startpress

// freecam.cpp (hands of spirit eye, app\freecamera.cpp)
namespace freecam {
enum Press : uint32_t { IN_OR_OUT = 1, KEEP = 2, NEXT = 4, TOUR = 8, DROP = 16 };
struct Asked {
    // (Pressed since last ask.)
    uint32_t pressed = 0;
    // (Held, -1 to 1.)
    float right = 0, ahead = 0, up = 0, wider = 0;
    // (Times walk.)
    float pace = 1;
    // (Look stick, -1 to 1.)
    float look_x = 0, look_y = 0;
    // (Eye turns by itself, hunter eye stays: fire of world burns low.)
    bool alone = false;
};
// (Fire of world. 1: its own size, never more. Still: no smoke moves.)
struct World {
    float pace = 1;
    bool still = false;
};
World world();
// (Its own again.)
void world_free();
// (Old tribe sleeps because we said so: no menu, hands stay.)
void holds(bool on);
bool holds();
// (Clicks of mouse wheel. False: not for eye.)
bool wheel(float clicks);
// (Eye is there; fire can be made low. No call: all asleep.)
void there(bool fire);
// (In sky, or not.)
void flies(bool on);
Asked asked();
// (True in sky; pad and keys keep only what hunter keeps.)
bool take(PadState& pad, Keys& keys, bool in_front);
// (Same, for hands made of keys.)
void look_only(PadState& typed);
// (Empty: good.)
std::string test();
}  // namespace freecam

// unpause.cpp: how long the way back from the pause menu took, and what held it, in the log.
namespace unpause {
// (Tribe was told to sit: 1 for any reason, 2 for food around a place; by whom.)
void asked(uint32_t kind, uint64_t at);
void pass(const PadState& pad, const PadState& typed, const Keys& keys, int32_t requests);
std::string test();
}  // namespace unpause

}  // namespace vicious::hle::input
