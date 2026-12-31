// The rays of a picture tile are sorted into 8 bins before they are traced. From the counts of the bins this writes
// where each bin begins in its tile's list of rays, and a list of work: a bin's rays 32 at a time, one entry a trace
// group.
//
// A group takes 64 tiles; its 32 lanes take two each, lane l the tiles l and l + 32, as the console's one wave of 64
// lanes holds them. The room for all entries of the group is reserved with one atomic add. The entries lie as the
// console's do, which reserves them bin by bin with an add each: first the entries of bin 0 of the tiles in order,
// then those of bin 1 and so on. What other groups reserve comes in between or not, there as here.
cbuffer UserData : register(b0, space0) { uint4 ud[2]; };   // ud[1].y the table, ud[1].z the first group of the dispatch's part

ByteAddressBuffer t_tables : register(t252, space1);   // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);   // per slot, the raw view's shift

static const uint HEAP_VIEW_SLOT = 606783u;
static const uint NULL_VIEW_SLOT = 999999u;
static const uint SHIFT_MAX_SLOT = 2097151u;
static const uint RAW_MAX_OFFSET = 2147483584u;
static const uint MAX_ELEMENT    = 134217727u;

static const uint BINS = 8u;
static const uint RAYS_A_GROUP = 32u;

uint table_word(uint byte_off) { return t_tables.Load(((ud[1].y + byte_off) >> 5u) << 2u); }
uint slot_at(uint byte_off) { return min(table_word(byte_off), NULL_VIEW_SLOT); }

[WaveSize(32)]
[numthreads(32, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    const uint w = table_word(0x80u);
    const bool in_heap = (w >> 31u) != 0u;
    const uint base = in_heap ? w << 4u : 0u;
    ByteAddressBuffer constants = ResourceDescriptorHeap[min(in_heap ? HEAP_VIEW_SLOT : w, NULL_VIEW_SLOT)];
    const uint2 tiles = constants.Load2(min(base + 0x90u, RAW_MAX_OFFSET));
    const uint tile_step = constants.Load(min(base + 0x1f4u, RAW_MAX_OFFSET));   // from a tile to the next, in the rays' index

    const uint2 tile = ((group.x + ud[1].z) << 6u) + uint2(lane, lane + 32u);
    const bool2 exists = tile < tiles.x * tiles.y;

    Buffer<float4> t_counts = ResourceDescriptorHeap[slot_at(0x00u)];
    RWBuffer<float4> u_starts = ResourceDescriptorHeap[slot_at(0x60u)];

    // Per bin: the rays, where they begin in the tile's list, their entries, and those of the group before them.
    uint2 rays[BINS], start[BINS], entries[BINS], before[BINS];
    uint2 begun = 0u;
    uint total = 0u;
    uint k;
    [unroll] for (k = 0u; k < BINS; ++k)
    {
        const uint2 at = min(tile * BINS + k, MAX_ELEMENT);
        rays[k] = 0u;
        [branch] if (exists.x) { rays[k].x = asuint(t_counts[at.x].x); u_starts[at.x] = asfloat(begun.x).xxxx; }
        [branch] if (exists.y) { rays[k].y = asuint(t_counts[at.y].x); u_starts[at.y] = asfloat(begun.y).xxxx; }
        start[k] = begun;
        begun += rays[k];
        entries[k] = select(rays[k] != 0u, (31u + rays[k]) >> 5u, 0u);
        const uint2 sum = WaveActiveSum(entries[k]);
        before[k] = total + uint2(0u, sum.x) + WavePrefixSum(entries[k]);
        total += sum.x + sum.y;
    }
    if (total == 0u) return;

    uint first = 0u;
    if (WaveIsFirstLane())
    {
        const uint counter = table_word(0x40u);
        RWByteAddressBuffer u_counter = ResourceDescriptorHeap[min(counter, NULL_VIEW_SLOT)];
        u_counter.InterlockedAdd(min(t_shifts.Load(min(counter, SHIFT_MAX_SLOT) << 2u), RAW_MAX_OFFSET), total, first);
    }
    first = WaveReadLaneFirst(first);

    // An entry: the index of its first ray (27 bits), and in the bin's last entry the rays in it, modulo 32, above that.
    RWBuffer<float4> u_work = ResourceDescriptorHeap[slot_at(0x20u)];
    const uint2 tile_at = (tile * tile_step) << 15u;
    [unroll] for (k = 0u; k < BINS; ++k)
        [unroll] for (uint half_ = 0u; half_ < 2u; ++half_)
        {
            const uint count = entries[k][half_], ray = start[k][half_] + tile_at[half_], to = first + before[k][half_];
            for (uint j = 0u; j != count; ++j)
            {
                const uint entry = ((ray + j * RAYS_A_GROUP) & 0x7ffffffu) | (j + 1u == count ? rays[k][half_] << 27u : 0u);
                u_work[min(to + j, MAX_ELEMENT)] = asfloat(entry).xxxx;
            }
        }
}
