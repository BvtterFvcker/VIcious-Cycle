// 4e9b58cc637d9272, compute: CS_WriteRTClassificationResults_71bbdf9d_Wrapped. Sorts the screen's 16 x 16
// tiles into the lists of their classes for the ray-traced shadows: one thread a tile, 1024 a group (16
// console waves of 64).
//
// Its console code is the raster sorter's (b8f3f7979d6bbc50.compute.hlsl) but for the classes of a tile's
// word: the same instructions to 0x134 (the tile, the live test and the load of the word), the classes at
// 0x138-0x270 (rt_tile_classes below; there 0x138-0x280), and from 0x278 on the same instructions 0x10 lower
// (the clears, counts, sums and stores; barriers at 0xf24, 0xfac, 0x104c). That file's reading of the program
// holds here; the addresses below are this program's. The classes feed CS_CalcRTClassificationListCounts
// (67353810417f6c19), which makes the same classes of the same words.
//
// Why a replacement: the translation asks for host waves of 64 lanes (its cross-lane counts span the
// console's wave), which a card of 32-lane waves refuses ("host pipeline: refused", 0x80070057), so the
// program's dispatches were dropped and the ray-traced shadow tile lists kept stale entries. This code takes
// host waves of 32, the two host waves of a console wave adding their counts through group-shared memory.
//
// The interface is the translation's: user data b0 space0, 8 dwords (4: table 0, root parameter 0; 5: table 1,
// root parameter 1; 6: Other(260)); t252, t253 space1; views from the heap typed as the translation's handles
// (table 0 +0x780 RWBuffer<uint>, the title's R32_UINT tile list, one word per element; table 1 +0x0 a raw SRV;
// +0x20 and +0x40 raw UAVs, read only, strides 8 and 100; +0x60 a constant view read as raw bytes).
// [numthreads(1024, 1, 1)] as the console's and [WaveSize(32)].

cbuffer UserData : register(b0, space0) { uint4 ud[2]; };   // ud[1].x table 0 (dword 4), .y table 1 (dword 5), .z Other(260)

ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);

static const uint NULL_SLOT = 999999u;
static const uint HEAP_VIEW_SLOT = 606783u;
static const uint MAX_BYTE = 2147483584u;
static const uint MAX_ELEMENT = 134217727u;

// The console's group-shared dwords: 0..799 the counts, dword c * 32 + w for class c and console wave w
// (0xf80, 0xff0), then their exclusive sums over the waves (0x100c); 800..824 the group's first element per
// class (0x1038, offset 3200). 928: the translation's count of the group's host waves.
groupshared uint lds[929];
// Per host wave h (0..31): dwords h * 26 + c its count of lanes in class c, h * 26 + 25 whether it has a live
// lane; written before the barrier 0xf24, read after it by the other host wave of the console wave.
groupshared uint xch[32 * 26];

// The heap slot of the list entry for byte b of a table (its user-data dword's value).
uint list_word(uint table, uint b) { return table_lists.Load(((table + b) >> 5u) << 2u); }
// The bytes the raw view at slot e begins before the title's view.
uint view_shift(uint e) { return view_shifts.Load(min(e, 2097151u) << 2u); }

// n / d and n % d as the console divides (0x50-0xc4): the reciprocal of d scaled (0x50-0x64), one step
// (0x6c-0x74), the quotient (0x78) and two corrections (0x98-0xc4).
void divide(uint n, uint d, out uint q, out uint r)
{
    precise float rd = 1.0f / float(d);
    precise float rds = 4294966784.0f * rd;
    uint e = uint(rds);
    q = uint((uint64_t(n) * uint64_t(e + uint((uint64_t(e) * uint64_t((0u - d) * e)) >> 32ull))) >> 32ull);
    r = n - q * d;
    if (d <= r) { r -= d; q += 1u; }
    if (d <= r) { r -= d; q += 1u; }
}

// The classes of a tile's word (0x138-0x270), none unless bit 0 is set (0x14c). The first (0x154-0x1dc):
//   bit1 == 0, bit15 == 0: bit11 ? (bit10 ? 15 : 10) : (bit10 ? 6 : 1)
//   bit1 == 0, bit15 == 1: bit11 ? 16 + bit10 : 7 + bit10
//   bit1 == 1:             bit11 ? (bit10 ? 13 : 9) : (bit10 ? 4 : 0)
// and always a second, 22 + n (0x1e0-0x244): n = L, bits 22-23 of s12 (dword 0 of table 1 +0x60's constants),
// or max(L - 1, 0) when bit 6 of the word and bit 18 of s12 are set; then, when bit 7 of s12 is set,
// n = min(2, bit5 + bit4 + n), signed. The second is 22 to 25; the lists hold classes 0 to 24, so a class of
// 25 (L = 3 without bit 7 of s12) is in none.
uint rt_tile_classes(uint word, uint s12)
{
    uint mask = 0u;
    if ((word & 1u) != 0u)                      // 0x140-0x150
    {
        uint b10 = (word >> 10u) & 1u;          // 0x158
        bool b11 = ((word >> 11u) & 1u) != 0u;  // 0x154, 0x168, 0x16c
        uint c0;
        if ((word & 2u) == 0u)                  // 0x160, 0x170
        {
            if ((word & 0x8000u) == 0u)         // 0x178, 0x184
                c0 = b11 ? (b10 != 0u ? 15u : 10u) : (b10 != 0u ? 6u : 1u);               // 0x198, 0x1a4
            else
                c0 = b11 ? (16u | b10) : (7u + b10);                                      // 0x1b4-0x1c4
        }
        else
            c0 = b11 ? (b10 != 0u ? 13u : 9u) : (b10 != 0u ? 4u : 0u);                    // 0x1d0-0x1d8
        int levels = int((s12 >> 22u) & 3u);    // 0x1ec
        bool lower = ((word >> 6u) & 1u) != 0u && ((s12 >> 18u) & 1u) != 0u;              // 0x1e0-0x204
        int n = lower ? max(levels - 1, 0) : levels;                                      // 0x208-0x220
        if (((s12 >> 7u) & 1u) != 0u)           // 0x214-0x224
            n = min(2, int((word >> 5u) & 1u) + int((word >> 4u) & 1u) + n);              // 0x228-0x240
        uint c1 = uint(22 + n);                 // 0x244
        mask = (1u << c0) | (1u << c1);         // 0x24c-0x270
    }
    return mask;
}

[numthreads(1024, 1, 1)]
[WaveSize(32)]
void main(uint3 group_id : SV_GroupID)
{
    uint4 u = ud[1u];
    uint table0 = u.x;
    uint table1 = u.y;
    uint group = group_id.x + u.z;              // s6

    // The translation's numbering of the console's threads: host wave by host wave, in the order they come.
    lds[928u] = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint first;
    InterlockedAdd(lds[928u], (WaveGetLaneIndex() == 0u) ? 32u : 0u, first);
    uint t = (WaveReadLaneFirst(first) + WaveGetLaneIndex()) % 1024u;   // v0
    uint lane = WaveGetLaneIndex();
    uint host_wave = t >> 5u;                   // 0..31
    uint w = t >> 6u;                           // the console wave, 0..15 (0xf28)
    bool upper = (host_wave & 1u) != 0u;        // the console wave's lanes 32..63

    uint gid = (group << 10u) + t;              // 0x24

    // 0x2c-0x44: table 1 +0x60, constants: s8 = .x, s9 = .y (the count), s10 = .z (tiles in a row).
    uint ce = list_word(table1, 96u);
    bool ce_heap = (ce >> 31u) != 0u;
    ByteAddressBuffer cv = ResourceDescriptorHeap[min(ce_heap ? HEAP_VIEW_SLOT : ce, NULL_SLOT)];
    uint4 k = cv.Load4(min(ce_heap ? (ce << 4u) : 0u, MAX_BYTE));
    uint count = k.y;
    uint width = k.z;
    // 0x38: table 0 +0x780, the typed buffer read at 0x124 and written at 0x10e4.
    // The tile list is R32_UINT: its packed words are read and written unconverted.
    RWBuffer<uint> words = ResourceDescriptorHeap[min(list_word(table0, 1920u), NULL_SLOT)];

    uint x, y;
    divide(gid, width, y, x);                   // v1 = x, v2 = y

    // 0x80, 0xa4, 0xdc-0xf8: table 1 +0x0, the floats at bytes 68 and 72.
    uint se = list_word(table1, 0u);
    uint ss = view_shift(se);
    ByteAddressBuffer sv = ResourceDescriptorHeap[min(se, NULL_SLOT)];
    float edge_x = asfloat(sv.Load(68u + ss));
    float edge_y = asfloat(sv.Load(72u + ss));
    bool in_x = edge_x > float(x << 4u);
    bool in_y = edge_y > float(y << 4u);

    // 0xfc-0x130: a thread inside both and below the count reads its word, element 2 s9 + gid of table 0
    // +0x780's typed buffer; it alone is live after 0x130 (the others are never in EXEC again).
    bool live = false;
    uint word = 0u;
    if (in_x && in_y && gid < count)
    {
        word = words[min((count << 1u) + gid, MAX_ELEMENT)];
        live = true;
    }

    // Thread 0's test (0xfc-0x130 for gid = s6 << 10), which every thread makes for itself: thread 0 alone
    // clears the counts (0x27c-0xf1c) and makes their sums (0xfb0-0x1040), and only when it is live.
    uint x0, y0;
    divide(group << 10u, width, y0, x0);
    bool live0 = edge_x > float(x0 << 4u) && edge_y > float(y0 << 4u) && (group << 10u) < count;

    // 0x138-0x270: its classes, two, as a mask; the lists are of classes 0 to 24 (0xfa0, 0x10f8).
    uint mask = live ? (rt_tile_classes(word, k.x) & 0x1FFFFFFu) : 0u;

    // 0xf2c-0xfa4, the counts: per class, each host wave's count of its live lanes in the class and, per
    // lane, of those below it; the console's are over its wave of 64, the two host waves of it together.
    uint below[25];
    uint live_lanes = WaveActiveBallot(live).x;
    [unroll]
    for (uint c = 0u; c < 25u; c += 1u)         // 0xfa0
    {
        bool in_c = live && (mask & (1u << c)) != 0u;
        below[c] = WavePrefixCountBits(in_c);
        uint n = WaveActiveCountBits(in_c);
        if (lane == 0u)
            xch[host_wave * 26u + c] = n;
    }
    if (lane == 0u)
        xch[host_wave * 26u + 25u] = (live_lanes != 0u) ? 1u : 0u;

    // 0x27c-0xf1c: the counts cleared, dwords 0 to 799, when thread 0 is live.
    if (live0 && t < 800u)
        lds[t] = 0u;
    GroupMemoryBarrierWithGroupSync();          // 0xf24

    // 0xf5c-0xf8c: the first live lane of the console wave writes its count per class.
    uint lower_wave = (host_wave & ~1u) * 26u;
    uint upper_wave = lower_wave + 26u;
    bool writer = live && lane == firstbitlow(live_lanes) && (!upper || xch[lower_wave + 25u] == 0u);
    if (writer)
    {
        [unroll]
        for (uint c = 0u; c < 25u; c += 1u)
            lds[(w + (c << 5u))] = xch[lower_wave + c] + xch[upper_wave + c];
    }
    GroupMemoryBarrierWithGroupSync();          // 0xfac

    // 0xfb0-0x1040, when thread 0 is live, class c by thread c: the counts made exclusive sums over the 16
    // waves (0xfec), and the group's first element, the dword at element s6, byte 4 c of table 1 +0x40 (its
    // stride 100; descriptor 0xfb8, load 0x1028).
    if (live0 && t < 25u)
    {
        uint c = t;
        uint sum = 0u;
        [unroll]
        for (uint v = 0u; v < 16u; v += 1u)
        {
            uint at = v + (c << 5u);
            uint n = lds[at];
            lds[at] = sum;
            sum += n;
        }
        uint be = list_word(table1, 64u);
        uint bs = view_shift(be);
        RWByteAddressBuffer bv = ResourceDescriptorHeap[min(be, NULL_SLOT)];
        uint off = group * 100u + (c << 2u);
        uint off_s = off + bs;
        lds[800u + c] = bv.Load(min(off_s < bs ? off : off_s, MAX_BYTE));
    }
    GroupMemoryBarrierWithGroupSync();          // 0x104c

    // 0x1050-0x10fc: per class of the thread, its element: the class's first, dword 2 c of table 1 +0x20
    // (stride 8; descriptor 0x1050, load 0x10a8), plus the group's, the wave's and the lane's; there the word
    // (y << 8) | x | (word << 16), in the four components of table 0 +0x780's typed buffer.
    if (live)
    {
        uint fe = list_word(table1, 32u);
        uint fs = view_shift(fe);
        RWByteAddressBuffer fv = ResourceDescriptorHeap[min(fe, NULL_SLOT)];
        uint value = (y << 8u) | x | (word << 16u);
        [unroll]
        for (uint c = 0u; c < 25u; c += 1u)     // 0x10f8
        {
            if ((mask & (1u << c)) != 0u)
            {
                uint first_c = fv.Load((c << 3u) + fs);
                uint in_wave = below[c] + (upper ? xch[lower_wave + c] : 0u);
                uint at = first_c + lds[800u + c] + lds[w + (c << 5u)] + in_wave;
                words[min(at, MAX_ELEMENT)] = value;
            }
        }
    }
}
