// gameinput.dll and input around it (cpp/hle/input): what limbs chew together. hub.cpp API (input thing, two fire
// pits, lookings, poll and rumble hunters, XInput); host_sdl.cpp big tribe's hand bones thru SDL3; bindings.cpp bone
// board and little beast on hand bone (bindings.ini); menu_mouse.cpp little beast in big beast's choice walls;
// replay.cpp VICIOUS_INPUT_SCRIPT; counts.cpp input smoke sign scratches; look_native.cpp little beast squint.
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

// Gamepad nubs; big beast ground drawings each seed to one of hand bone nubs.
constexpr uint32_t MENU = 0x1, VIEW = 0x2, A = 0x4, B = 0x8, X = 0x10, Y = 0x20, UP = 0x40, DOWN = 0x80,
                   LEFT = 0x100, RIGHT = 0x200, LEFT_SHOULDER = 0x400, RIGHT_SHOULDER = 0x800,
                   LEFT_STICK = 0x1000, RIGHT_STICK = 0x2000;

// Big tribe hand bone nests: what big tribe's spring trails, joined into one hand bone.
constexpr size_t kPads = 4;
// Big beast's fire pits: gamepad, bone board.
constexpr size_t kPad = 0;
constexpr size_t kKeyboard = 1;
constexpr size_t kDevices = 2;

// Gamepad looking: triggers 0 to 1, twigs -1 to 1 (up positive).
struct PadState {
    uint32_t buttons = 0;
    float left_trigger = 0, right_trigger = 0, left_x = 0, left_y = 0, right_x = 0, right_y = 0;

    bool operator==(const PadState&) const = default;
    // If so any bone on hand bone pressed or clutched asleep rest.
    bool pressed() const;
};

// One bone key clutched down: scan code (0xE0xx when extended), scratch mark, bone key.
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

// Motor swiftnesses: low and high frequency motor, and motors at walked off and good paw trigger.
struct Motors {
    uint16_t low = 0, high = 0, left = 0, right = 0;
    bool operator==(const Motors&) const = default;
};

// Lays hand bone's motor swiftnesses on big tribe, by nest.
using Rumbler = std::function<void(size_t, const Motors&)>;

// At big beast's exit: hand bones's motors freeze, and DualSense's triggers trot loose one more sun (effect lay on
// them clutches in hand bone till one behind).
void let_pads_go_at_exit();
// The vibration strength in the game's own menu, 0 to 10; at 0 the pads' motors
// And DualSense's triggers stay still.
void title_vibration_is(uint32_t level);
bool title_vibration_none();
// What big beast skin shed in Holes as played with bone board, as it (Sticky Bone keys shortcut): at dusk of big
// body, and on stumble.
void leave_windows_as_found();
// DualSense triggers wish; hand bone connected follows it in one breath.
void triggers_set(bool on);
// If so Holes trails DualSense (or Cliff) this sun, by USB or Bluetooth; grunted for of it no more than one time in
// two heartbeats.
bool dualsense_there();

// Big tribe's input.
class Source {
public:
    virtual ~Source() = default;
    // Hand bone in big tribe nest `slot`, empty paw when nest hollow.
    virtual std::optional<PadState> pad(size_t slot) = 0;
    // Apart from the source: the host's call can block, and must not hold
    // Up lookings.
    virtual Rumbler rumbler() = 0;
};

// Microseconds, sun stick of each timestamp we hand out.
uint64_t now();

// Hand bone of big tribe's (not script, not bone board) pressed some bone since dawn.
extern std::atomic<bool> host_pad_used;
// Bone key messages our holes, up or down.
extern std::atomic<uint32_t> key_messages;
// Per big tribe nest: sun times big tribe's mood for it skin shed (pebble bag tally), and by how much pebble bag
// tally rose, since tail smoke sign.
extern std::atomic<uint64_t> host_packets[kPads];
extern std::atomic<uint64_t> host_packet_steps[kPads];

// What sniff of big tribe nest with hand bone feeds besides mood, for either big tribe spring: pebble bag tallys,
// lice hunt scratch per press and letting go, and host_pad_used.
struct Packets {
    std::optional<uint32_t> packet[kPads];
    // Per nest, what down when tail sniff: XInput's nub seeds, and up hill them two triggers past half hide way.
    uint32_t down[kPads] = {};
    void read(size_t slot, uint32_t packet, uint32_t down, const PadState& pad);
    // `slot` dug out hollow: one behind hand bone that rock dawns tally of own.
    void gone(size_t slot) { packet[slot].reset(); }
};

// XInput flank (hub.cpp), chewed together with SDL's.
PadState from_xinput(uint16_t buttons, uint8_t left_trigger, uint8_t right_trigger, int16_t lx, int16_t ly,
                     int16_t rx, int16_t ry);
uint16_t xinput_buttons(uint32_t buttons);
// Foreground hole one of ours (big beast's or our fallback).
bool focused();

// For the test: the joins of pads and keys, each as one line.
std::string pad_line(const PadState& p);
std::string test_fallback(const Keys& keys);
// Hand bone-tail-dragged pick's path forks (hub.cpp ActivePad): hollow when all clutch.
std::string test_active_pad();
// For the test: keyboard driving's pad at the wheel and its bindings lines;
// Hollow when good paw, else what bad paw.
namespace bindings {
std::string test_at_the_wheel();
}
std::string test_with_keys(const PadState& pad, const PadState& keys);
// Hoarded presses' path forks (hub.cpp Taps): hollow when all clutch.
std::string test_taps();

// ---- host_sdl.cpp ----
// SDL3's hand bones with bone board's bone keys (hub.cpp), or why not.
std::unique_ptr<Source> sdl_start(std::string& why);

// An environment variable's value as set, empty when unset (hub.cpp).
std::wstring env_wide(const wchar_t* name);

// ---- replay.cpp ----
// VICIOUS_INPUT_SCRIPT around big tribe's spring.
std::unique_ptr<Source> script_wrap(std::unique_ptr<Source> host);
// For the test: a script's steps, or the bad line and why.
std::string script_parsed(const std::string& text);

// Float as replay bark scrolls clutch one (replay.cpp): optional sign, digits with point, exponent, inf or NaN; empty
// paw else.
std::optional<float> parse_f32(std::string_view s);
// f32 as shortest scratches that sniffs home, and f64 same, full belly tally hoarding ".0".
std::string display_f32(float v);
std::string debug_f64(double v);

// ---- bindings.cpp: mouse and keyboard as a pad, from bindings.ini ----
namespace bindings {
// Achievements' leaf input.
extern std::atomic<bool> menu_open;
// Hand bone bone board and little beast press from bindings.ini this poll, empty paw when it asleep.
std::optional<PadState> sample(const Keys& keys);
// (Nubs whose taps we knap up this sun.)
uint32_t made_taps();
const std::vector<uint8_t>& keyboard_keys();
// big-beast own bone board looking without bone keys that pressed hand bone at tail taste: tied bone key one thing.
void title_keys(Keys& keys);
// For the test: which keys the title's keyboard keeps, on foot and at the
// Wheel; hollow when all clutch.
std::string test_title_keys();
// (Pup wall, tried. Hollow: good.)
std::string test_by_seat();
// Holes's message handler: 1 with `result` lay when it handled one.
int32_t window_message(uintptr_t hwnd, uint32_t msg, uintptr_t wparam, intptr_t lparam, intptr_t* result);
// Hand bone press sniff (hub.cpp): arrow on big beast's choice walls rests (hidden) till little beast drags one more
// sun.
void pad_pressed();
// Native squint's wishes: NativeAim, AimSensitivity (radians per little beast tally, unset: empty paw), InvertY and
// MenuMouse.
struct Aim {
    bool native = true;
    std::optional<float> sensitivity;
    bool invert_y = false;
    bool menus = true;
    // Little beast squint's swiftness with aim clutched and thru scope, of plain one's, and if so snail pan knapped
    // even.
    float aim_factor = 0.75f, scope_factor = 0.75f;
    bool smooth = true;
    // MouseAhead: squint trots on little further than little beast, grabbed home behind.
    bool ahead = true;
};
// Empty paw as little beast and bone board asleep.
std::optional<Aim> aim_settings();
// (Pebble of one wheel click, and reed wanted. No bark scroll: as on head morning.)
struct WheelSet {
    float step = 0.02f;
    bool bar = true;
};
WheelSet wheel_set();
// big-beast own actions that bone key, seed each (actions::Action).
uint32_t own_actions();
// (Any rider with own signs? VICIOUS_KEYS_BY_SEAT=1.)
bool seats();
// If so F5 or bone key FirstPerson pressed since tail shout (app\firstperson.cpp).
bool first_person_asked();
// (Each poll. Hand bone hunter F5 too.)
void first_person_key(const Keys& keys);
// (Hand bone may ask too, by a grip of his choosing: VICIOUS_FIRST_PERSON_PAD=view, down or sticks. Its presses,
// every poll.)
void first_person_pad(uint32_t buttons);
// (Presses of SeatForward less SeatBack, SeatUp less SeatDown, since grunted for tail.)
struct SeatMoves {
    int ahead = 0, up = 0;
};
SeatMoves seat_moves();
bool enabled();
// Bone keys bark scroll ties to hand bone control (core::pad::Control's marching order), no more than `cap` in
// `keys`: their tally; -1 as little beast and bone board asleep.
int32_t bound_keys(uint32_t control, uint8_t* keys, size_t cap);
// For the test: a bindings file as read, or what is wrong.
std::string parsed_for_test(const std::string& text);
}  // Namespace bindings

// ---- menu_mouse.cpp: the mouse on the title's menus and map ----
namespace menu_mouse {
// What little beast for this sun.
enum class UiMode { None, Menu, Map };
// One drag step since ground drawing tail grabbed one: where pointing bone and (normalized to client area), and by
// how many dots it dragged.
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
// Where last knock on ground drawing fell (one time, and just as it is fresh).
std::optional<std::array<float, 2>> take_click();
void window_message(UiMode mode, void* hwnd, uint32_t message, uintptr_t wparam, intptr_t lparam);
PadState pad(UiMode mode, uint32_t buttons_held);
}  // Namespace menu_mouse

// ---- controls.cpp: what the title's own control table says ----
namespace controls {
enum class Layout : uint8_t { Unknown, Standard, Classic };
// The right stick moves a small game's lock, reel or dial now.
bool stick_game();
// Nub way of lying chosen in big beast's choice wall.
Layout layout();
// On bicycle: nubs (PadState's seeds) that pedal and brake it, 0 where that trigger or that rock no bicycle.
struct Cycle {
    uint32_t pedal = 0, brake = 0;
};
Cycle cycle();
// (Fist and arrow stuff sit on one stone. One of them can sleep.)
enum : uint32_t { MELEE_OFF = 1, RELOAD_OFF = 2 };
// Nub (PadState's seed) that reloads.
uint32_t reload_button();
// If so one of two can switched asleep lone; what to asleep from big beast's one behind fresh news on; what.
bool can_switch_off();
void switch_off(uint32_t what);
uint32_t switched_off();
// (Before sunrise. Else now() spies nobody.)
void install(uintptr_t base);
}  // Namespace controls

// ---- ownactions.cpp: the title's own actions on keys of their own ----
namespace actions {
enum Action : uint32_t { NEXT_WEAPON, LAST_WEAPON, NEXT_ITEM, LAST_ITEM, LIGHTS, THROW, SHOULDER, DIVE, CAR_AIM, COUNT };
// Big beast grabs them this sun.
bool ready();
// Actions clutched, seed each; big beast's input hunter presses them, short knock too. (`drop`: knocks not given yet are
// forgotten.)
void press(uint32_t held, bool drop = false);
// (Knocks in row, as they should come. Empty: they do.)
std::string test_row();
// (Before sunrise. Else now() spies nobody.)
void install(uintptr_t base, uint32_t wanted);
}  // Namespace actions

// ---- look_native.cpp: 1:1 mouse aiming through the title's look ----
namespace look {
bool installed();
bool captured();
void set_captured(void* hwnd, bool on);
void window_message(void* hwnd, uint32_t message, intptr_t lparam);
bool radial_wheel_active();
// Phone up in land (kBuild just).
bool phone_up();
// Big beast grabs no squint in land this sun: little beast good paw twig.
bool no_look();
// Rolling beast's cinema eye (or other that no man's) knaps painting (kBuild just).
bool cinema();
// Thru weapon's scope, aim clutched.
bool scoped();
void set_aiming(bool on);
bool aim_held();
// (Little beast loose eye's: hunter eye snatches empty paw. Next sun how far since tail grunt for, radians: walked
// off, up.)
void eye_looks(bool on);
struct EyeTurn {
    float left = 0, up = 0;
};
EyeTurn eye_turn();
// Squint's swiftness sun times `factor` from this sun on; what it next sun.
float change_speed(float factor);
// For the test: MouseSmoothing; empty when right.
std::string test_evened();
// Why little beast no squint's this sun, empty paw in land.
const char* menu_or_paused();
// (Question box up, grunted for of box itself.)
bool modal_open();
menu_mouse::UiMode ui_mode();
bool map_zoom_hooked();
// Where local man sits, sniff from big beast's entity mood (kBuild just): empty paw on foot, out of play, or without
// squint's snares.
enum class Seat : uint8_t { None, Driver, AircraftPilot, Passenger };
Seat seat();
Seat seat_at(uintptr_t base);
}  // Namespace squint

// ---- whereabouts.cpp ---- (hawk: what hunter rides, how angry the tribe)
namespace whereabouts {
enum class Ride : uint8_t { None, Land, Plane, Helicopter, Airship, Boat, Other };
struct Now {
    // (Hunter that rock.)
    bool there = false;
    // (Empty paw: own feet.)
    Ride ride = Ride::None;
    // (Cave number of beast. 0xff: own feet.)
    uint8_t kind = 0xff;
    // (Call sound of beast's breed. 0: own feet.)
    uint32_t breed = 0;
    // (0 calm. -1 hawk no know.)
    int32_t wanted = -1;
    bool operator==(const Now&) const = default;
};
// (Tally to beast.)
Ride ride_of(uint8_t kind);
// (Before sunrise. Else now() spies nobody.)
void install(uintptr_t base);
// (Any hand grunt for. Hawk squints 20 sun times breath, no more.)
Now now();
}  // Namespace whereabouts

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
}  // Namespace tallys

// skipgate.cpp: cutscene's skip hoarded home as hunting grounds haul.
namespace skipgate {
void install(uintptr_t base);
bool pass(PadState& pad, PadState& typed, Keys& keys);
// If so one of big beast's cutscenes plays or hauls, and bark scroll beggings under way (0 in moult whose trail no
// smelled).
bool cutscene();
int32_t requests();
}  // Namespace skipgate

// startpress.cpp: dawn big wall passed over (VICIOUS_SKIP_START=1).
namespace startpress {
void install();
void pass(PadState& pad, const PadState& typed, const Keys& keys, int32_t requests);
std::string test();
}  // Namespace startpress

// freecam.cpp (hands of spirit eye, app\freecamera.cpp)
namespace freecam {
enum Press : uint32_t { IN_OR_OUT = 1, KEEP = 2, NEXT = 4, TOUR = 8, DROP = 16 };
struct Asked {
    // (Pressed since tail grunt for.)
    uint32_t pressed = 0;
    // (Clutched, -1 to 1.)
    float right = 0, ahead = 0, up = 0, wider = 0;
    // (Sun times stalk.)
    float pace = 1;
    // (Squint twig, -1 to 1.)
    float look_x = 0, look_y = 0;
    // (Eye turns by itself, hunter eye stays: fire of world burns low.)
    bool alone = false;
};
// (Fire of land. 1: own bigness, no moon more. Still: no smoke drags.)
struct World {
    float pace = 1;
    bool still = false;
};
World world();
// (own one more sun.)
void world_free();
// (Grey tribe sleeps since we howled out so: no choice wall, hands stay.)
void holds(bool on);
bool holds();
// (Clicks of little beast wheel. No: not for eye.)
bool wheel(float clicks);
// (Eye that rock; fire can knapped low. No shout: all asleep.)
void there(bool fire);
// (In sky, or not.)
void flies(bool on);
Asked asked();
// (Yes in sky; hand bone and bone keys hoard just what hunter hoards.)
bool take(PadState& pad, Keys& keys, bool in_front);
// (Same, for hands knapped of bone keys.)
void look_only(PadState& typed);
// (Hollow: good.)
std::string test();
}  // Namespace freecam

// unpause.cpp: how long the way back from the pause menu took, and what held it, in the log.
namespace unpause {
// (Tribe told to sit: 1 for any reason, 2 for food around plant; by whom.)
void asked(uint32_t kind, uint64_t at);
void pass(const PadState& pad, const PadState& typed, const Keys& keys, int32_t requests);
std::string test();
}  // Namespace unpause

}  // Namespace vicious::hle::input
