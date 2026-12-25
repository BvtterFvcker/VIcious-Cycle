// The keyboard keys standing for the pad's controls (Hydrogen phase 7.2): the
// prompts the title shows for a control and the keyboard's default binds go
// by them, in the controls' order below. (KEY_: the virtual keys, named
// apart from windows.h's VK_ macros.)
#pragma once

#include <cstdint>
#include <iterator>

namespace vicious::core::pad {

constexpr uint8_t KEY_BACK = 0x08;
constexpr uint8_t KEY_TAB = 0x09;
constexpr uint8_t KEY_RETURN = 0x0D;
constexpr uint8_t KEY_ESCAPE = 0x1B;
constexpr uint8_t KEY_LEFT = 0x25;
constexpr uint8_t KEY_UP = 0x26;
constexpr uint8_t KEY_RIGHT = 0x27;
constexpr uint8_t KEY_DOWN = 0x28;

enum class Control : uint32_t {
    Menu,
    View,
    A,
    B,
    X,
    Y,
    Up,
    Down,
    Left,
    Right,
    LeftShoulder,
    RightShoulder,
    LeftStick,
    RightStick,
    LeftTrigger,
    RightTrigger,
    LeftStickUp,
    LeftStickDown,
    LeftStickLeft,
    LeftStickRight,
    RightStickUp,
    RightStickDown,
    RightStickLeft,
    RightStickRight,
    Count,
};

// The key each control falls back to: menus by Escape, Tab, Enter and
// Backspace and the arrows, the rest by letters around WASD.
constexpr uint8_t fallback_key(Control c) {
    constexpr uint8_t KEYS[] = {KEY_ESCAPE, KEY_TAB,  KEY_RETURN, KEY_BACK, 'X', 'Y', KEY_UP, KEY_DOWN,
                                KEY_LEFT,   KEY_RIGHT, 'Q',      'E',     'F', 'H', 'Z',   'C',
                                'W',       'S',     'A',       'D',     'I', 'K', 'J',   'L'};
    static_assert(std::size(KEYS) == size_t(Control::Count));
    return uint32_t(c) < uint32_t(Control::Count) ? KEYS[uint32_t(c)] : 0;
}

}  // namespace vicious::core::pad
