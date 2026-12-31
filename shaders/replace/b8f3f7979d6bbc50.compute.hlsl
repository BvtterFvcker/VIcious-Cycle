// b8f3f7979d6bbc50, compute: CS_WriteRasterClassificationResults_71bbdf9d_Wrapped. Sorts the screen's 16 x 16
// tiles into the lists of their classes: one thread a tile, 1024 tiles a group.
//
// Tile n of the screen lies at x = n % width, y = n / width (in tiles; count and width: dwords 1 and 2 of the
// constants at table 1 +0x60). A tile below count whose corner is inside the target (floats at bytes 68 and 72
// of table 1 +0x0) has its flag word at element 2 count + n of table 0 +0x780 and its classes from
// tile_classes.hlsli. For each class it stores x | y << 8 | word << 16 in the same buffer, at the class's
// first element (dword 2 c of table 1 +0x20) + the group's first in the class (dword c of element group of
// table 1 +0x40, stride 100) + the number of the group's lower threads in the class. A group whose first
// tile is outside stores nothing: it has no counts either (eae3498e6553afa8).
//
// The console adds the lower threads up in waves of 64: counts a wave, sums over the waves by one thread, a
// count of the lanes below. Here each class has 1024 bits in group memory, one a thread; a tile counts the
// bits below its own. The order in a list is the console's, whatever the host's waves are.
//
// The interface is the translation's: user data b0 space0, 8 dwords (4: table 0, 5: table 1, 6: Other(260),
// the first group of this part of the dispatch); t252, t253 space1; views from the heap typed as the
// translation's handles (table 0 +0x780 R32_UINT; table 1 +0x0 a raw SRV, +0x20 and +0x40 raw UAVs that are
// only read, +0x60 constants read as raw bytes).

#include "tile_classes.hlsli"
#include "upper_product.hlsli"

cbuffer UserData : register(b0, space0) { uint4 ud[2]; };   // ud[1].x table 0, .y table 1, .z Other(260)

ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);

static const uint NULL_SLOT = 999999u;
static const uint HEAP_VIEW_SLOT = 606783u;
static const uint MAX_BYTE = 2147483584u;
static const uint MAX_ELEMENT = 134217727u;

// Bit t % 32 of word c * 32 + t / 32: thread t's tile is of class c.
groupshared uint members[TILE_CLASSES * 32u];

// The heap slot of the list entry for byte b of a table.
uint list_word(uint table, uint b) { return table_lists.Load(((table + b) >> 5u) << 2u); }
// The bytes the raw view at slot e begins before the title's view.
uint view_shift(uint e) { return view_shifts.Load(min(e, 2097151u) << 2u); }

[numthreads(1024, 1, 1)]
void main(uint3 group_id : SV_GroupID, uint t : SV_GroupIndex)
{
    uint table0 = ud[1].x, table1 = ud[1].y;
    uint group = group_id.x + ud[1].z;
    uint first = group << 10u;

    uint ce = list_word(table1, 0x60u);
    bool in_heap_view = (ce >> 31u) != 0u;
    ByteAddressBuffer constants = ResourceDescriptorHeap[min(in_heap_view ? HEAP_VIEW_SLOT : ce, NULL_SLOT)];
    uint3 k = constants.Load3(in_heap_view ? min(ce << 4u, MAX_BYTE) : 0u);
    uint count = k.y, width = k.z;
    uint se = list_word(table1, 0u);
    ByteAddressBuffer target = ResourceDescriptorHeap[min(se, NULL_SLOT)];
    float2 size = asfloat(target.Load2(68u + view_shift(se)));

    // A group whose first tile is outside has no counts.
    uint2 corner = uint2(remainder_of(first, width), quotient(first, width));
    if (first >= count || !(size.x > float(corner.x << 4u)) || !(size.y > float(corner.y << 4u))) return;

    if (t < TILE_CLASSES * 32u) members[t] = 0u;
    GroupMemoryBarrierWithGroupSync();

    RWBuffer<uint> words = ResourceDescriptorHeap[min(list_word(table0, 0x780u), NULL_SLOT)];
    uint n = first + t;
    uint2 tile = uint2(remainder_of(n, width), quotient(n, width));
    uint word = 0u;
    if (n < count && size.x > float(tile.x << 4u) && size.y > float(tile.y << 4u))
        word = words[min((count << 1u) + n, MAX_ELEMENT)];
    uint classes = tile_classes(word, k.x);
    uint row = t >> 5u, bit = 1u << (t & 31u);
    uint left;
    for (left = classes; left != 0u; left &= left - 1u)         // at most two
        InterlockedOr(members[firstbitlow(left) * 32u + row], bit);
    GroupMemoryBarrierWithGroupSync();

    if (classes != 0u)
    {
        uint fe = list_word(table1, 0x20u), ge = list_word(table1, 0x40u);
        RWByteAddressBuffer class_first = ResourceDescriptorHeap[min(fe, NULL_SLOT)];
        RWByteAddressBuffer group_first = ResourceDescriptorHeap[min(ge, NULL_SLOT)];
        uint class_shift = view_shift(fe), group_shift = view_shift(ge);
        for (left = classes; left != 0u; left &= left - 1u)
        {
            uint c = firstbitlow(left);
            uint below = countbits(members[c * 32u + row] & (bit - 1u));
            for (uint i = 0u; i < row; ++i) below += countbits(members[c * 32u + i]);
            uint off = group * 100u + c * 4u;
            uint moved = off + group_shift;
            uint at = class_first.Load(c * 8u + class_shift) + group_first.Load(min(moved < off ? off : moved, MAX_BYTE)) + below;
            words[min(at, MAX_ELEMENT)] = tile.x | (tile.y << 8u) | (word << 16u);
        }
    }
}
