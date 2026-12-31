// The classes of a 16 x 16 tile of the screen, from its flag word (written by the tile classifiers) and
// the first word of the dispatch's constants. One table for the program that counts the tiles of a class
// (eae3498e6553afa8) and the one that writes them into its list (b8f3f7979d6bbc50): a list has the room
// that was counted for it.
#ifndef TILE_CLASSES_HLSLI
#define TILE_CLASSES_HLSLI

static const uint TILE_CLASSES = 25u;

// A mask of at most two classes: one of 0 to 15 when bit 0 of the word is set, and with it one of 18 to 21
// when bit 2 or bit 13 is.
uint tile_classes(uint word, uint constants)
{
    if ((word & 1u) == 0u) return 0u;
    bool b10 = (word & 0x400u) != 0u;
    bool a = (word & 0x200u) == 0u && ((word & 0x10u) != 0u || (constants & 0x100u) != 0u);
    uint c = (word & 2u) == 0u ? (b10 ? 6u : (a ? 3u : 1u)) : (b10 ? (a ? 5u : 4u) : (a ? 2u : 0u));
    uint mask = 1u << (c + ((word & 0x800u) != 0u ? 9u : 0u));
    if ((word & 0x2004u) != 0u) mask |= 1u << (18u + ((word >> 6u) & 1u) + ((word & 0x2000u) != 0u ? 2u : 0u));
    return mask;
}

#endif
