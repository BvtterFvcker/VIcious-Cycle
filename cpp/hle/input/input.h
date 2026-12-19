// gameinput.dll and the input around it (cpp/hle/input): what its parts
// share. hub.cpp is the API (the input object, its two devices, readings,
// the poll and rumble threads, XInput); host_sdl.cpp the host's pads
// through SDL3; bindings.cpp the keyboard and mouse on the pad
// (bindings.ini); menu_mouse.cpp the mouse in the title's menus;
// replay.cpp VICIOUS_INPUT_SCRIPT; counts.cpp the input report lines;
// look_*.cpp mouse look.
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

// At the title's exit: a DualSense's triggers go free again (an effect set on
// them holds in the pad until the next).
void free_triggers_at_exit();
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
    // Keys held down; none while the title's window lacks focus.
    virtual Keys keys() = 0;
    // Apart from the source: the host's call can block, and must not hold
    // up the readings.
    virtual Rumbler rumbler() = 0;
};

// Microseconds, the clock of every timestamp we hand out.
uint64_t now();

// A pad of the host's (not the script, not the keyboard) has pressed
// something since the start.
extern std::atomic<bool> host_pad_used;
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
// Keys held down while our process has focus, none without it.
Keys host_keys();
// The foreground window is one of ours (the title's or our fallback).
bool focused();

// For the test: the joins of pads and keys, each as one line.
std::string pad_line(const PadState& p);
std::string test_fallback(const Keys& keys);
std::string test_merged(const Pads& pads);
// The pad-last-moved pick's cases (hub.cpp ActivePad): empty when all hold.
std::string test_active_pad();
// For the test: keyboard driving's pad at the wheel and its bindings lines;
// empty when right, else what is wrong.
namespace bindings {
std::string test_at_the_wheel();
}
std::string test_with_keys(const PadState& pad, const PadState& keys);
// The short-tap rule's cases (hub.cpp Taps): empty when all hold.
std::string test_taps();

// ---- host_sdl.cpp ----
// SDL3's pads with the keyboard as host_keys gives it, or why not.
std::unique_ptr<Source> sdl_start(std::string& why);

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
std::optional<double> parse_f64(std::string_view s);
// White space off both ends (bindings.cpp).
std::string trimmed(std::string_view s);
// An f32 as the shortest text that reads back, and an f64 the same, a whole
// number keeping its ".0".
std::string display_f32(float v);
std::string debug_f64(double v);

// ---- bindings.cpp: mouse and keyboard as a pad, from bindings.ini ----
namespace bindings {
// The F3 settings menu has the input.
extern std::atomic<bool> menu_open;
// The pad the keyboard and mouse press from bindings.ini this poll, none
// when it is off.
std::optional<PadState> sample(const Keys& keys);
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
};
// None while mouse and keyboard is off.
std::optional<Aim> aim_settings();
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

// ---- look_native.cpp: 1:1 mouse aiming through the title's look ----
namespace look {
bool installed();
bool captured();
void set_captured(void* hwnd, bool on);
void window_message(void* hwnd, uint32_t message, intptr_t lparam);
bool radial_wheel_active();
// Why the mouse is not the look's now, none in the world.
const char* menu_or_paused();
menu_mouse::UiMode ui_mode();
bool map_zoom_hooked();
// Where the local player sits, read from the title's entity state (kBuild
// only): none on foot, out of play, or without the look's hooks.
enum class Seat : uint8_t { None, Driver, AircraftPilot, Passenger };
Seat seat();
}  // namespace look

// ---- look_keys.cpp: VICIOUS_KEYBOARD=1's mouse look ----
// The settings menu takes the input, or has given it back.
void keyboard_look_menu_open(bool open);
// The keyboard's stand-in pad with the mouse's buttons and, while the
// weapon wheel is held, its stick: unchanged while the look is off.
PadState keyboard_look_pad(PadState pad);

// ---- counts.cpp ----
namespace counts {
// The reading functions the title may call, by the table's order.
enum class Call { Current = 0, Next = 1, Previous = 2, Temporal = 3 };
using Duration = std::chrono::nanoseconds;
void call(Call call, std::optional<size_t> device);
void failed(std::optional<size_t> device, bool too_old);
void timestamp();
void pad_reading(size_t device, uint64_t sequence, uint64_t timestamp, uint64_t newest, bool current);
void poll_begins();
void poll_host(Duration wait, Duration keys);
void polled();
void get_state(Duration took, bool connected);
void set_state(Duration took);
void rumble(Duration wait);
void host_pads(const Pads& pads, uint64_t at);
void changed(size_t device, uint64_t sequence, uint64_t at);
void presented();
void report();
}  // namespace counts

}  // namespace vicious::hle::input
