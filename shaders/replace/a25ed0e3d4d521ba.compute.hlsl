// a25ed0e3d4d521ba, compute: one step of evening out the pressure in a volume of smoke (a Jacobi step): a cell becomes the
// sixth of the sum of its six neighbours less a source; a neighbour that is solid (NaN) counts as the cell itself.
//
// A group takes 4 x 4 x 4 cells and keeps them and their six faces in group memory: every thread reads and stores its
// own cell and one of the faces' 96, half of them a second one, one wait, then each sums its neighbours. The sum has the
// console's order: x - 1 and x + 1, then y + 1, y - 1, z + 1, z - 1.
//
// Interface:
// - b0, space0: UserData (8 dwords): ud[1].y = table 1
// - t252, space1: descriptor table slot lists
// - t253, space1: per-slot raw buffer view byte shifts
// - ResourceDescriptorHeap: raw SRV (tab1 + 0, +168 = grid spacing h),
//   RWTexture3D<float4> dst (tab1 + 32), RWTexture3D<float4> src (tab1 + 64)

cbuffer UserData : register(b0, space0)
{
    uint4 ud[2];
};

ByteAddressBuffer t_tables : register(t252, space1);
ByteAddressBuffer t_shifts : register(t253, space1);

static const uint HEAP_VIEW_SLOT = 606783u;
static const uint NULL_VIEW_SLOT = 999999u;
static const uint SHIFT_MAX_SLOT = 2097151u;
static const uint RAW_MAX_OFFSET = 2147483584u;

ByteAddressBuffer open_raw(uint w, out uint base_off)
{
    bool hi = (w >> 31u) != 0u;
    base_off = select(hi, w << 4u, t_shifts.Load(min(w, SHIFT_MAX_SLOT) << 2u));
    uint slot = min(hi ? HEAP_VIEW_SLOT : w, NULL_VIEW_SLOT);
    ByteAddressBuffer buf = ResourceDescriptorHeap[slot];
    return buf;
}

uint raw_off(uint base_off, uint off)
{
    uint sum = base_off + off;
    return min((sum < base_off) ? off : sum, RAW_MAX_OFFSET);
}

// The cell at x, y, z from -1 to 4, at most one of them outside 0 to 3: each has a place of its own, and the 32 threads of
// a wave (two layers of z) fall on 32 different places modulo 32, for the cells and for each neighbour of theirs, so none
// waits for another at the memory.
groupshared float g_tile[216];
uint cell(int x, int y, int z) { return uint(34 + 8 * x + 34 * y + 7 * z); }

[WaveSize(32)]
[numthreads(4, 4, 4)]
void main(uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID)
{
    const uint3 views = t_tables.Load3((ud[1].y >> 5u) << 2u);   // the parameters, dst, src

    RWTexture3D<float4> srcTex = ResourceDescriptorHeap[min(views.z, NULL_VIEW_SLOT)];

    const int3 baseCoord = int3(gid << 2u) + int3(1, 1, 1);
    const int3 local = int3(gtid);
    const int3 p = baseCoord + local;

    // 1. The thread's own cell: its pressure for all, its source for itself.
    float2 centerVal = srcTex[p].xy;
    float centerP = centerVal.x;
    const uint centerIdx = cell(local.x, local.y, local.z);
    g_tile[centerIdx] = centerP;

    // 2. Load X and Y halo faces (all 64 threads cover the 4x4x4 = 64 face cells).
    int hx = (gtid.y < 2u) ? local.x : ((gtid.y < 3u) ? -1 : 4);
    int hy = (gtid.y < 2u) ? ((gtid.y == 0u) ? -1 : 4) : local.x;
    g_tile[cell(hx, hy, local.z)] =
        srcTex[baseCoord + int3(hx, hy, local.z)].x;

    // 3. Load Z halo faces (first 32 threads cover Z- and Z+ 4x4 faces).
    if (gtid.z < 2u)
    {
        int hz = (gtid.z == 0u) ? -1 : 4;
        g_tile[cell(local.x, local.y, hz)] =
            srcTex[baseCoord + int3(local.x, local.y, hz)].x;
    }

    GroupMemoryBarrierWithGroupSync();

    // Skip solid/boundary voxels marked with NaN.
    if (isnan(centerP))
    {
        return;
    }

    // The texture and the buffer are asked for first: their answers come while the neighbours are summed.
    RWTexture3D<float4> dstTex = ResourceDescriptorHeap[min(views.y, NULL_VIEW_SLOT)];
    float dstY = dstTex[p].y;

    uint paramBase;
    ByteAddressBuffer paramBuf = open_raw(views.x, paramBase);
    float h = asfloat(paramBuf.Load(raw_off(paramBase, 168u)));

    float nXm = g_tile[centerIdx - 8u];
    float nXp = g_tile[centerIdx + 8u];
    float nYm = g_tile[centerIdx - 34u];
    float nYp = g_tile[centerIdx + 34u];
    float nZm = g_tile[centerIdx - 7u];
    float nZp = g_tile[centerIdx + 7u];

    float sum =
        (isnan(nXm) ? centerP : nXm) +
        (isnan(nXp) ? centerP : nXp) +
        (isnan(nYp) ? centerP : nYp) +
        (isnan(nYm) ? centerP : nYm) +
        (isnan(nZp) ? centerP : nZp) +
        (isnan(nZm) ? centerP : nZm);

    float evened = mad(-(h * h), centerVal.y, sum);
    float newP = evened == 0.0f ? 0.0f : evened * 0.166666672f;   // the console's multiply: 0 comes out as +0

    dstTex[p] = float4(newP, dstY, newP, newP);
}
