// The index list of strips of quads, one index a thread. A list of records (24 bytes: at +8 the first index, 28 bits,
// at +12 how many, 25 bits, at +20 the vertices along a strip, 8 bits) says which indices belong to which strips; an
// index belongs to the first record that holds it, and one that no record holds stays as it is.
//
// The lanes of a wave read a record each and tell the others of those that touch the wave's own indices, instead of
// all of them walking the list record by record. The records are taken in the list's order, so nothing is asked of it.
cbuffer UserData : register(b0, space0) { uint4 ud[3]; };   // ud[1].x table A, .y the index buffer's place in its table, .z the first record, .w how many, ud[2].w the first group

ByteAddressBuffer t_tables : register(t252, space1);
ByteAddressBuffer t_shifts : register(t253, space1);

static const uint HEAP_VIEW_SLOT = 606783u;
static const uint NULL_VIEW_SLOT = 999999u;
static const uint SHIFT_MAX_SLOT = 2097151u;
static const uint RAW_MAX_OFFSET = 2147483584u;
static const uint MAX_ELEMENT    = 134217727u;

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID)
{
    const uint first = ud[1].z, count = ud[1].w;
    const uint index = ((group.x + ud[2].w) << 6u) + thread.x;

    const uint view = t_tables.Load(((ud[1].x + 0x60u) >> 5u) << 2u);
    const bool in_heap = (view >> 31u) != 0u;
    ByteAddressBuffer records = ResourceDescriptorHeap[min(in_heap ? HEAP_VIEW_SLOT : view, NULL_VIEW_SLOT)];
    const uint base = in_heap ? view << 4u : t_shifts.Load(min(view, SHIFT_MAX_SLOT) << 2u);

    const uint lowest = WaveActiveMin(index), highest = WaveActiveMax(index);
    bool found = false;
    uint start = 0u, along = 0u;
    for (uint at = 0u; at < count; at += WaveGetLaneCount())
    {
        const uint mine = at + WaveGetLaneIndex();
        uint3 own = 0u;   // its first index, how many, the vertices along a strip
        [branch] if (mine < count)
        {
            const uint offset = (first + mine) * 24u + 8u, sum = offset + base;
            const uint4 words = records.Load4(min(sum < base ? offset : sum, RAW_MAX_OFFSET));
            own = uint3(words.x, words.y & 0x1ffffffu, words.w & 0xffu);
        }
        const uint own_start = own.x & 0xfffffffu;
        const uint4 touching = WaveActiveBallot(own_start <= highest && own_start + own.y > lowest);
        for (uint i = 0u; i < 2u; ++i)
            for (uint left = touching[i]; left != 0u; left &= left - 1u)
            {
                const uint3 record = WaveReadLaneAt(own, i * 32u + firstbitlow(left));
                const uint record_start = record.x & 0xfffffffu;
                if (!found && index >= record_start && index < record_start + record.y)
                {
                    found = true;
                    start = record.x;
                    along = record.z;
                }
            }
        if (WaveActiveAllTrue(found)) break;
    }
    if (!found) return;

    // Six indices a quad, a quad less than vertices a row, two vertices a step along the strip.
    static const uint CORNERS[6] = { 0u, 1u, 2u, 1u, 3u, 2u };
    const uint in_record = index - start, row_indices = along * 6u - 6u;
    const uint row = in_record / row_indices, in_row = in_record - row * row_indices;
    const uint quad = in_row / 6u;
    const uint vertex = ((along * row + quad) << 1u) + CORNERS[in_row - quad * 6u];

    RWBuffer<float4> indices = ResourceDescriptorHeap[min(t_tables.Load((ud[1].y >> 5u) << 2u), NULL_VIEW_SLOT)];
    indices[min(index, MAX_ELEMENT)] = asfloat(vertex).xxxx;
}
