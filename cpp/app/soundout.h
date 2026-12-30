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

// Small number: asked first. Ears, mouths, wires, then the ghost caves.
constexpr uint32_t rank(uint32_t kind) {
    switch (kind) {
        case 3: case 5: return 0;  // on the head
        case 1: return 1;          // boxes
        case 2: case 8: case 9: return 2;
        default: return 3;
    }
}
constexpr bool on_the_head(uint32_t kind) { return kind == 3 || kind == 5; }

void install(uintptr_t base);

}  // namespace vicious::app::soundout
