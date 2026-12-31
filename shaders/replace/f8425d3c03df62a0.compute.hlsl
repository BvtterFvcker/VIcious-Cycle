// build: -enable-16bit-types
// Matrices of half floats: C (rows x columns) += A (rows x inner) * B (inner x columns), four numbers an element.
// A group makes 64 x 64 numbers of C, a thread 4 rows by 4 columns of them; a dispatch covers 256 of the inner numbers,
// 64 at a time: the threads bring that piece of A and of B into group memory, then each sums its own products.
cbuffer UserData : register(b0, space0) { uint4 ud[2]; };   // ud[1].x table A

ByteAddressBuffer t_tables : register(t252, space1);

static const uint HEAP_VIEW_SLOT = 606783u;
static const uint NULL_VIEW_SLOT = 999999u;
static const uint RAW_MAX_OFFSET = 2147483584u;
static const uint MAX_ELEMENT    = 134217727u;

groupshared float16_t4 left_[64][16];    // by the row of C, then the inner number / 4
groupshared float16_t4 right_[64][16];   // by the inner number, then the column of C / 4

RWBuffer<uint4> matrix_view(uint byte_off)
{
    return ResourceDescriptorHeap[min(t_tables.Load(((ud[1].x + byte_off) >> 5u) << 2u), NULL_VIEW_SLOT)];
}
float16_t4 numbers(RWBuffer<uint4> m, uint place) { return asfloat16(uint16_t4(m[min(place >> 2u, MAX_ELEMENT)])); }

[numthreads(16, 16, 1)]
void main(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID)
{
    // A table's constants, read as raw bytes: they begin at the view's first byte.
    const uint w = t_tables.Load(((ud[1].x + 0x60u) >> 5u) << 2u);
    const bool in_heap = (w >> 31u) != 0u;
    ByteAddressBuffer constants = ResourceDescriptorHeap[min(in_heap ? HEAP_VIEW_SLOT : w, NULL_VIEW_SLOT)];
    const uint at = min(in_heap ? w << 4u : 0u, RAW_MAX_OFFSET);
    const uint3 begins = constants.Load3(at) << 3u;   // where C, A and B begin in their buffers
    const uint4 sizes = constants.Load4(at + 16u);
    const uint rows = sizes.x, inner = sizes.y, columns = sizes.z, first = sizes.w << 8u, end = min(first + 256u, inner);

    const uint row = group.x * 64u + thread.y * 4u, column = group.y * 64u + thread.x * 4u;
    RWBuffer<uint4> a = matrix_view(0x40u), b = matrix_view(0u), c = matrix_view(0x20u);
    float16_t4 sums[4] = { (float16_t4)0, (float16_t4)0, (float16_t4)0, (float16_t4)0 };
    uint i;
    for (uint k = first; k < end; k += 64u)
    {
        const uint k_left = k + thread.x * 4u, k_right = k + thread.y * 4u;
        [unroll] for (i = 0u; i < 4u; ++i)
        {
            float16_t4 l = 0, r = 0;
            [branch] if (row + i < rows && k_left < inner) l = numbers(a, begins.y + (row + i) * inner + k_left);
            [branch] if (column < columns && k_right + i < inner) r = numbers(b, begins.z + (k_right + i) * columns + column);
            left_[thread.y * 4u + i][thread.x] = l;
            right_[thread.y * 4u + i][thread.x] = r;
        }
        GroupMemoryBarrierWithGroupSync();
        for (uint q = 0u; q < 16u; ++q)
        {
            const float16_t4 r0 = right_[q * 4u][thread.x], r1 = right_[q * 4u + 1u][thread.x];
            const float16_t4 r2 = right_[q * 4u + 2u][thread.x], r3 = right_[q * 4u + 3u][thread.x];
            [unroll] for (i = 0u; i < 4u; ++i)
            {
                const float16_t4 l = left_[thread.y * 4u + i][q];
                sums[i] = (mad(l.xxxx, r0, l.yyyy * r1) + mad(l.zzzz, r2, l.wwww * r3)) + sums[i];
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }

    [unroll] for (i = 0u; i < 4u; ++i)
        if (row + i < rows && column < columns)
        {
            const uint place = begins.x + (row + i) * columns + column;
            c[min(place >> 2u, MAX_ELEMENT)] = uint4(asuint16(numbers(c, place) + sums[i]));
        }
}
