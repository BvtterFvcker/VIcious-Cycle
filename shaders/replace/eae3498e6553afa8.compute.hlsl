// eae3498e6553afa8, compute: CS_CalcRasterClassificationListCounts. Counts, for each group of 1024 tiles of
// the screen (16 x 16 pixels each), the tiles of each class (tile_classes.hlsli): one thread a tile.
//
// Tile n of the screen lies at x = n % width, y = n / width (in tiles; count and width: dwords 1 and 2 of the
// constants at table 1 +0x60). A tile below count whose corner is inside the target (floats at bytes 68 and 72
// of table 1 +0x0) has its flag word at element 2 count + n of table 0 +0x780. The 25 counts go to element
// group of table 1 +0x40 (stride 100). As on the console a group whose first tile is outside stores nothing.
//
// The interface is the translation's: user data b0 space0, 8 dwords (4: table 0, 5: table 1, 6: Other(260),
// the first group of this part of the dispatch); t252, t253 space1; views from the heap typed as the
// translation's handles (table 0 +0x780 R32_UINT; table 1 +0x0 a raw SRV, +0x40 a raw UAV, +0x60 constants
// read as raw bytes). Right with host waves of any width.

#include "tile_classes.hlsli"
#include "upper_product.hlsli"

cbuffer UserData : register(b0, space0) { uint4 ud[2]; };   // ud[1].x table 0, .y table 1, .z Other(260)

ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);

static const uint NULL_SLOT = 999999u;
static const uint HEAP_VIEW_SLOT = 606783u;
static const uint MAX_BYTE = 2147483584u;
static const uint MAX_ELEMENT = 134217727u;

groupshared uint counts[TILE_CLASSES];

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

    uint2 corner = uint2(remainder_of(first, width), quotient(first, width));
    if (first >= count || !(size.x > float(corner.x << 4u)) || !(size.y > float(corner.y << 4u))) return;

    if (t < TILE_CLASSES) counts[t] = 0u;
    GroupMemoryBarrierWithGroupSync();

    uint n = first + t;
    uint2 tile = uint2(remainder_of(n, width), quotient(n, width));
    uint word = 0u;
    if (n < count && size.x > float(tile.x << 4u) && size.y > float(tile.y << 4u))
    {
        RWBuffer<uint> words = ResourceDescriptorHeap[min(list_word(table0, 0x780u), NULL_SLOT)];
        word = words[min((count << 1u) + n, MAX_ELEMENT)];
    }
    uint classes = tile_classes(word, k.x);

    // One addition a wave for each class it has.
    for (uint left = WaveActiveBitOr(classes); left != 0u; left &= left - 1u)
    {
        uint c = firstbitlow(left);
        uint tiles = WaveActiveCountBits((classes & (1u << c)) != 0u);
        if (WaveIsFirstLane()) InterlockedAdd(counts[c], tiles);
    }
    GroupMemoryBarrierWithGroupSync();

    if (t < TILE_CLASSES)
    {
        uint ge = list_word(table1, 0x40u);
        RWByteAddressBuffer result = ResourceDescriptorHeap[min(ge, NULL_SLOT)];
        uint off = group * 100u + t * 4u;
        uint moved = off + view_shift(ge);
        result.Store(min(moved < off ? off : moved, MAX_BYTE), counts[t]);
    }
}
