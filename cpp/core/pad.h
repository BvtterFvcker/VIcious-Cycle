// The keyboard keys standing for the pad's controls (Hydrogen phase 7.2): the
// prompts the title shows for a control and the keyboard's default binds go
// by them, in the controls' order below. (KEY_: the virtual keys, named
// apart from windows.h's VK_ macros.)
#pragma once

#include <cstdint>
#include <iterator>
#include <optional>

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

// The letters the fallbacks use, by their place on the keyboard (the scan
// code of a US layout): on another layout the key at the same place stands
// for the control.
struct LetterPosition {
    uint32_t scan;
    uint8_t letter;
};
constexpr LetterPosition LETTER_POSITIONS[] = {
    {0x10, 'Q'}, {0x11, 'W'}, {0x12, 'E'}, {0x13, 'R'}, {0x15, 'Y'}, {0x17, 'I'}, {0x1E, 'A'}, {0x1F, 'S'}, {0x20, 'D'},
    {0x21, 'F'}, {0x23, 'H'}, {0x24, 'J'}, {0x25, 'K'}, {0x26, 'L'}, {0x2C, 'Z'}, {0x2D, 'X'}, {0x2E, 'C'},
};

constexpr std::optional<uint32_t> letter_position(uint8_t vk) {
    for (const LetterPosition& p : LETTER_POSITIONS)
        if (p.letter == vk) return p.scan;
    return std::nullopt;
}

// The letter key at `letter`'s place in the layout `scan_to_vk` maps
// (MapVirtualKey's scan code to key); `letter` itself where that is not a
// letter.
template <typename F>
uint8_t letter_in_layout(uint8_t letter, F scan_to_vk) {
    if (const auto scan = letter_position(letter)) {
        const uint32_t vk = scan_to_vk(*scan);
        if (vk >= 0x41 && vk <= 0x5A) return uint8_t(vk);
    }
    return letter;
}

}  // namespace vicious::core::pad
