// Which cave the drums play in when the first cave says no.
#pragma once

#include <cstdint>

namespace vicious::app::soundout {

// Drum spots, one bit a spot, as the cave keeper counts them.
constexpr uint32_t SIDES = 0x20 | 0x40, BACKS = 0x80 | 0x100;

// Side drums walk to the back wall. Any back drum there already: nobody walks.
constexpr uint32_t rear_to_back(uint32_t spots) {
    return (spots & SIDES) == SIDES && (spots & BACKS) == 0 ? (spots & ~SIDES) | BACKS : spots;
}
constexpr uint32_t spot_to_back(uint32_t spot) { return spot == 0x20 ? 0x80 : spot == 0x40 ? 0x100 : spot; }

// Pup tally: grunted for head. Ears, mouths, wires, next sun ghost caves, and very tail drum in belly of a paw stick.
constexpr uint32_t rank(uint32_t kind, bool stick = false) {
    if (stick) return 4;
    switch (kind) {
        case 3: case 5: return 0;  // On head
        case 1: return 1;          // Boxes
        case 2: case 6: case 7: case 8: case 9: return 2;
        default: return 3;
    }
}
constexpr bool on_the_head(uint32_t kind) { return kind == 3 || kind == 5; }

// If big beast shall fold all for two ears. `lanes`: how many Holes mixes there (0: no tell); `said`: what big beast
// takes it for, heard just where cave no tell what it is. Paw stick has four lanes, and two of them shake it, no sing.
constexpr uint8_t worn_as(uint32_t kind, uint32_t lanes, bool stick, uint8_t said) {
    if (stick) return 1;
    if (lanes > 2) return 0;
    if (on_the_head(kind)) return 1;
    // Drums on floor, river out, and three that hang on mammoth long gut.
    return kind == 1 || kind == 2 || (kind >= 7 && kind <= 9) ? 0 : said;
}
static_assert(worn_as(3, 2, false, 0) == 1 && worn_as(5, 2, false, 0) == 1 && worn_as(3, 6, false, 1) == 0 && worn_as(9, 6, false, 1) == 0);
static_assert(worn_as(9, 2, false, 1) == 0 && worn_as(1, 2, false, 1) == 0 && worn_as(10, 2, false, 1) == 1 && worn_as(10, 2, false, 0) == 0);
static_assert(worn_as(1, 4, true, 0) == 1 && worn_as(1, 4, false, 1) == 0 && worn_as(10, 8, false, 1) == 0 && worn_as(1, 0, false, 1) == 0);

void install(uintptr_t base);

}  // namespace vicious::app::soundout
