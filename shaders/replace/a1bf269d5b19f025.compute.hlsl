// a1bf269d5b19f025, compute: the sort of the classified ray tiles' list, dispatched as 32 groups of 256 threads.
//
// What the console does (offsets are its program's): group g takes list g, its count at byte 32 g of table 1 +0x0's
// buffer (0x60) and its words from element c0 g c1 of table 1 +0x40's buffer B (0x80-0x90), and sorts them in two
// passes of 256 bins, B by byte 2 of the inverted word into table 1 +0x20's buffer A (0xb8-0x308), then A by byte 3
// back into B (0x330-0x534). A scatter writes the word as the x of the element at its place and keeps that element's
// y, z and w (0x2dc-0x2f4, 0x50c-0x524). Words with the same byte take their places in the order of their adds.
//
// Only group 0 has work. A thread takes the words [c t, min(n, c t + c)), c = (n + 255) >> 8, by its index t over the
// whole dispatch (0x24, 0x98-0xb4). From group 1 on t is at least 256, so its range is empty for every list up to
// 134,234,112 words, and a typed view holds at most 134,217,728 elements. Such a group reads and writes nothing but
// its own memory: it ends here before its first read. Group 0's list begins at element 0.
//
// The two passes move the same words, so both histograms come from one walk over B.
//
// The interface is the translation's: user data b0, 8 dwords (5: table 1, 6: the first group of this part of the
// dispatch); t252, t253 space1; the views from the heap at the slots the lists give (README, "Descriptors").

cbuffer UserData : register(b0, space0) { uint4 ud[2]; };

ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);

static const uint NULL_SLOT = 999999u;
static const uint LAST_ELEMENT = 134217727u;

uint table_entry(uint b) { return table_lists.Load(((ud[1].y + b) >> 5u) << 2u); }

uint word_at(RWBuffer<float4> list, uint i) { return asuint(list[min(i, LAST_ELEMENT)].x); }
void put(RWBuffer<float4> list, uint i, uint x)
{
    const uint at = min(i, LAST_ELEMENT);
    list[at] = float4(asfloat(x), list[at].yzw);
}

// The bins of byte 2 and of byte 3 of the inverted words; the sums of 16 bins each; where each bin's words begin.
groupshared uint2 bins[256];
groupshared uint2 sums[16];
groupshared uint2 starts[256];

[numthreads(256, 1, 1)]
void main(uint3 group : SV_GroupID, uint t : SV_GroupIndex)
{
    if (group.x + ud[1].z != 0u) return;

    bins[t] = 0u;
    const uint counts_slot = table_entry(0u);
    RWByteAddressBuffer counts = ResourceDescriptorHeap[min(counts_slot, NULL_SLOT)];
    const uint n = counts.Load(min(view_shifts.Load(min(counts_slot, 2097151u) << 2u), 2147483584u) & ~3u);
    RWBuffer<float4> a = ResourceDescriptorHeap[min(table_entry(0x20u), NULL_SLOT)];
    RWBuffer<float4> b = ResourceDescriptorHeap[min(table_entry(0x40u), NULL_SLOT)];
    const uint share = (n + 255u) >> 8u;
    const uint first = min(n, share * t);
    const uint end = min(n, first + share);
    uint i;
    GroupMemoryBarrierWithGroupSync();

    for (i = first; i != end; ++i)
    {
        const uint x = ~word_at(b, i);
        InterlockedAdd(bins[(x >> 16u) & 255u].x, 1u);
        InterlockedAdd(bins[x >> 24u].y, 1u);
    }
    GroupMemoryBarrierWithGroupSync();

    uint2 below = 0u;
    for (i = t & ~15u; i != t; ++i) below += bins[i];
    if ((t & 15u) == 15u) sums[t >> 4u] = below + bins[t];
    GroupMemoryBarrierWithGroupSync();

    for (i = 0u; i != t >> 4u; ++i) below += sums[i];
    starts[t] = below;
    GroupMemoryBarrierWithGroupSync();

    uint place;
    for (i = first; i != end; ++i)
    {
        const uint x = word_at(b, i);
        InterlockedAdd(starts[(~x >> 16u) & 255u].x, 1u, place);
        put(a, place, x);
    }
    AllMemoryBarrierWithGroupSync();   // the second pass reads what every thread of the first wrote

    for (i = first; i != end; ++i)
    {
        const uint x = word_at(a, i);
        InterlockedAdd(starts[~x >> 24u].y, 1u, place);
        put(b, place, x);
    }
}
