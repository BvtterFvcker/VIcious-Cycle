// The foliage's G-buffer pixels, for 64ea0f3428db6a24 and 6539386abadf88c7 (skinned): one program but for two
// places in table B, FOLIAGE_JITTER_TABLE_B_OFF and FOLIAGE_CAM_CBV_TABLE_B_OFF.
//
// User data: ud[2].x table A, .y table B, .z table C (the material's constants), ud[3].z the material's offset in
// the table of texture numbers.
//
// The console searches the object's volumes at every pixel for how much of the foliage around it is filled, which
// only moves the threshold of the last test, the dither. Everything else is finished before that search, and it runs
// only at a pixel it can decide: one that is dropped in the open and kept when shut in, or the other way round. The
// threshold goes one way with the filling, so where both ends agree, all between them does.
#define USER_ZERO 17
#include "gbuffer_common.hlsli"

struct PSInput
{
    noperspective float4 svPos        : SV_Position;
    linear float4        tc0          : TEXCOORD0;       // texture coordinates
    linear float3        tc1          : TEXCOORD1;       // normal
    linear float         color3       : COLOR3;          // opacity
    linear float3        tc11         : TEXCOORD11;      // place, for the face's normal
    linear float3        tc2          : TEXCOORD2;       // tangent
    linear float3        tc3          : TEXCOORD3;       // bitangent
    linear float3        tc4          : TEXCOORD4;       // place
    nointerpolation uint tc5          : TEXCOORD5;
    nointerpolation uint isFrontFace  : SV_IsFrontFace;
    linear float4        color1       : COLOR1;          // tint
    linear float4        tc6          : TEXCOORD6;       // last frame's place
};

struct PSOutput
{
    float4 rt0 : SV_Target0;   // albedo, smoothness
    float4 rt1 : SV_Target1;   // octahedral normal, 1 - the third picture's x twice
    float2 rt2 : SV_Target2;   // motion
};

float3 safe_normalize(float3 v)
{
    const float l2 = dot(v, v);
    return l2 > 0.0f ? v * rsqrt(l2) : float3(0.0f, 0.0f, 0.0f);
}

// The object's record: where it begins, and its flags (bit 1 no fade by depth, bit 4 no volumes).
uint2 object_record(uint tabA, uint tabB)
{
    uint drawBase;
    ByteAddressBuffer drawBuf = open_raw(tabB, 96u, drawBase);
    const uint instance = drawBuf.Load(fixed_off(drawBase, 20u));
    uint instBase;
    ByteAddressBuffer instBuf = open_raw(tabA, 2848u, instBase);
    const uint at = (instBuf.Load(raw_off(instBase, instance * 48u + 36u)) & 0xffffu) * 76u;
    uint objBase;
    ByteAddressBuffer objBuf = open_raw(tabA, 800u, objBase);
    return uint2(at, objBuf.Load(raw_off(objBase, at + 72u)));
}

// The filled cells of the 27 around `cell`: bit (x + 1) + 3 (y + 1) + 9 (z + 1). A volume is a list of bits, x the
// quickest, so the three cells of a row stand side by side and come with one read. A row outside the volume reads
// the nearest one in it and is left out.
uint filled_cells(ByteAddressBuffer bitBuf, uint bitBase, uint bitsAt, int3 cell, uint3 dims)
{
    const int first = cell.x - 1;
    const uint skipped = first < 0 ? 1u : 0u;
    const uint inside = ((1u << uint(min(int(dims.x) - first, 3))) - 1u) & (7u << skipped);
    const uint start = uint(first) + skipped;
    const int3 ys = cell.y + int3(-1, 0, 1), zs = cell.z + int3(-1, 0, 1);
    const uint3 y3 = min(uint3(max(ys, 0)), dims.y - 1u), z3 = min(uint3(max(zs, 0)), dims.z - 1u);
    const uint3 inY = select(uint3(ys) < dims.y, inside, 0u);
    const bool3 inZ = uint3(zs) < dims.z;
    uint filled = 0u;
    [unroll]
    for (uint z = 0u; z < 3u; ++z)
        [unroll]
        for (uint y = 0u; y < 3u; ++y)
        {
            const uint bit = (z3[z] * dims.y + y3[y]) * dims.x + start;
            const uint2 pair = bitBuf.Load2(raw_off(bitBase, bitsAt + ((bit >> 5u) << 2u)));
            const uint row = (pair.x >> (bit & 31u)) | ((pair.y << 1u) << (31u - (bit & 31u)));
            filled |= (inZ[z] ? (row << skipped) & inY[y] : 0u) << (3u * y + 9u * z);
        }
    return filled;
}

// How open the pixel's place is, 0 to 1: the filled cells around it, the nearer the more, in the first of the
// object's volumes that is near enough.
float openness(uint tabA, uint tabB, uint at, float3 place, float limit, float falloff, ByteAddressBuffer bitBuf, uint bitBase)
{
    uint cameraBase;
    ByteAddressBuffer cameraCb = open_cbv(tabB, FOLIAGE_CAM_CBV_TABLE_B_OFF, cameraBase);
    const float3 rel = place - asfloat(cameraCb.Load3(fixed_off(cameraBase, 192u)));
    uint objBase, volBase;
    ByteAddressBuffer objBuf = open_raw(tabA, 800u, objBase);
    ByteAddressBuffer volBuf = open_raw(tabA, 2272u, volBase);
    const uint count = objBuf.Load(raw_off(objBase, at));

    for (uint i = 0u; i < count; ++i)
    {
        const uint volume = objBuf.Load(raw_off(objBase, at + 4u + (i << 2u))) * 84u;
        const uint bitsAt = volBuf.Load(raw_off(volBase, volume));
        if (bitsAt == 0xffffffffu)
            continue;
        const float4 r0 = asfloat(volBuf.Load4(raw_off(volBase, volume + 4u)));
        const float4 r1 = asfloat(volBuf.Load4(raw_off(volBase, volume + 20u)));
        const float4 r2 = asfloat(volBuf.Load4(raw_off(volBase, volume + 36u)));
        const uint4 low = volBuf.Load4(raw_off(volBase, volume + 52u));
        const float3 high = asfloat(volBuf.Load3(raw_off(volBase, volume + 68u)));
        const uint3 dims = uint3(low.x & 1023u, (low.x >> 10u) & 1023u, (low.x >> 20u) & 1023u);
        const float3 cells = float3(dims);
        const float3 cellSize = (high - asfloat(low.yzw)) * rcp(cells);

        const float3 d = rel - float3(r0.w, r1.w, r2.w);
        const float3 local = d.x * r0.xyz + d.y * r1.xyz + d.z * r2.xyz;
        const float3 grid = (local - asfloat(low.yzw)) * rcp(cellSize);
        float away;
        if (all(grid >= 0.0f) && all(grid < cells))
        {
            const float3 edge = min(cells - grid, grid) * cellSize;
            away = -min(edge.x, min(edge.y, edge.z));
        }
        else
            away = length((grid - clamp(grid, 0.0f, cells)) * cellSize);
        if (!(away <= limit))
            continue;
        // (near enough, but outside: open)
        if (!(away <= 0.0f))
            return 1.0f;

        const int3 cell = int3(floor(grid));
        const uint filled = filled_cells(bitBuf, bitBase, bitsAt, cell, dims);
        if (filled == 0u)
            return 1.0f;
        if (falloff == 0.0f)
            return mad(-float(countbits(filled)), rcp(27.0f), 1.0f);
        const float3 toCell = 0.5f - grid;
        float sum = 0.0f, whole = 0.0f;
        for (int x = -1; x <= 1; ++x)
        {
            const float dx = toCell.x + float(cell.x + x);
            for (int y = -1; y <= 1; ++y)
            {
                const float dy = toCell.y + float(cell.y + y);
                const float dxy2 = mad(dy, dy, dx * dx);
                for (int z = -1; z <= 1; ++z)
                {
                    const float dz = toCell.z + float(cell.z + z);
                    const float d2 = mad(dz, dz, dxy2);
                    // (past 1.5 cells the weight is 0)
                    if (falloff > 0.0f && d2 >= 2.25f)
                        continue;
                    const float t = saturate((sqrt(d2) - 1.5f) * asfloat(0xbf2aaaabu));
                    const float w = falloff == 1.0f ? t : falloff == 2.0f ? t * t : exp2(falloff * log2(t));
                    if ((filled >> uint((x + 1) + 3 * (y + 1) + 9 * (z + 1)) & 1u) != 0u)
                        sum += w;
                    whole += w;
                }
            }
        }
        return mad(-sum, rcp(whole), 1.0f);
    }
    return 1.0f;
}

PSOutput main(PSInput inp)
{
    const uint4 tables = user_row(2u);
    const uint tabA = tables.x;
    const uint tabB = tables.y;
    const uint tabC = tables.z;
    const float2 uv = inp.tc0.xy;

    // The texture numbers; the volumes' bits are in the same buffer.
    uint texBase;
    ByteAddressBuffer texBuf = open_raw(tabA, 2752u, texBase);
    const uint3 texSlots = min(texBuf.Load3(raw_off(texBase, user_row(3u).z)) & 0x07ffffffu, VIEW_TITLE_LIMIT);
    Texture2D<float4> albedoTex = ResourceDescriptorHeap[texSlots.x];
    SamplerState samp82 = SamplerDescriptorHeap[82];
    const float4 albedo = albedoTex.Sample(samp82, uv);

    // The first test: alpha against a threshold that grows where the leaf is seen from its edge.
    uint matBase;
    ByteAddressBuffer matCb = open_cbv(tabC, 0u, matBase);
    const uint4 m152 = matCb.Load4(fixed_off(matBase, 152u));   // fade by depth, least alpha, edge exponent, most of the threshold
    const float leastAlpha = asfloat(m152.y), edgeExponent = asfloat(m152.z), most = asfloat(m152.w);
    [branch]
    if (edgeExponent != 0.0f)
    {
        const float3 face = safe_normalize(cross(ddx_coarse(inp.tc11), ddy_coarse(inp.tc11)));
        const float facing = abs(dot(safe_normalize(inp.tc11), face));
        if (min(most, leastAlpha + (1.0f - exp2(edgeExponent * log2(facing)))) > saturate(albedo.a))
            discard;
    }
    else if (leastAlpha != 0.0f && min(most, leastAlpha) > saturate(albedo.a))
        discard;

    Texture2D<float4> normalTex = ResourceDescriptorHeap[texSlots.z];
    Texture2D<float4> specTex   = ResourceDescriptorHeap[texSlots.y];
    SamplerState samp75 = SamplerDescriptorHeap[75];
    SamplerState samp67 = SamplerDescriptorHeap[67];
    const float2 normalPair = normalTex.Sample(samp75, uv).xy;
    const float4 spec = specTex.Sample(samp67, uv);
    const float2 m32  = asfloat(matCb.Load2(fixed_off(matBase, 32u)));    // the tint's strength, the luma's scale
    const float3 m132 = asfloat(matCb.Load3(fixed_off(matBase, 132u)));   // the scales of the normal, of the roughness at a grazing look, of alpha

    // The normal in the world.
    float2 n = mad(normalPair, 2.0f, -1.0f);
    const float nz = sqrt(max(asfloat(0x38d1b717u), mad(-n.x, n.x, mad(-n.y, n.y, 1.0f))));
    n *= m132.x;
    const float3 N = inp.tc1 * (inp.isFrontFace != 0u ? 1.0f : -1.0f);
    const float3 normal = safe_normalize(inp.tc2 * n.x + inp.tc3 * n.y + N * nz);

    // Roughness: more at a grazing look, and by the spread of the normals over the quad.
    uint frameBase;
    ByteAddressBuffer frameBuf = open_raw(tabA, 1760u, frameBase);
    const float3 dx = ddx_coarse(normal);
    const float3 dy = ddy_coarse(normal);
    const float spread = dot(dy, dy) + dot(dx, dx);
    const float spreadScale = asfloat(frameBuf.Load(fixed_off(frameBase, 1568u))) + 1.0f;
    const float added = sqrt(min(asfloat(0x3e3851ecu), (asfloat(0x3e22f983u) * spread) * spreadScale));
    const float grazing  = saturate(1.0f + dot(normal, safe_normalize(inp.tc4)));
    const float grazing2 = grazing * grazing;
    const float grazing4 = grazing2 * grazing2;
    const float grazing10 = (grazing4 * grazing4) * grazing2;
    const float rough = saturate(mad(grazing10, mad(m132.y + 1.0f, spec.g, -spec.g), spec.g) + added);

    // The tint, by the picture's luma.
    const float luma = mad(asfloat(0x3d93a92au), albedo.b, mad(asfloat(0x3e59999au), albedo.r, asfloat(0x3f372474u) * albedo.g));
    const float3 colour = mad(mad(m32.y * luma, inp.color1.rgb, -albedo.rgb), m32.x * (spec.a * inp.color1.w), albedo.rgb);

    // Motion and the fade by depth, which an object can go without.
    uint sizeBase;
    ByteAddressBuffer sizeBuf = open_raw(tabB, FOLIAGE_JITTER_TABLE_B_OFF, sizeBase);
    const float2 size = asfloat(sizeBuf.Load2(fixed_off(sizeBase, 68u)));
    float2 motion = mad(size, 0.5f, mad(inp.tc6.xy, rcp(inp.tc6.w), -inp.svPos.xy));
    const uint3 f1512 = frameBuf.Load3(fixed_off(frameBase, 1512u));   // the fade's start and scale, the frame's number
    int stripe = int(10.0f * uv.y);
    float fade = 1.0f;
    const bool fades = m152.x != 0u;
    uint2 object = 0u;
    [branch]
    if (fades)
    {
        object = object_record(tabA, tabB);
        if ((object.y & 2u) == 0u)
        {
            fade = saturate(asfloat(f1512.y) * (inp.svPos.w - asfloat(f1512.x)));
            const float fade3 = (fade * fade) * fade;
            motion *= fade3;
            stripe = int(fade3 * float(stripe));
        }
    }

    // The last test: the dither against alpha, by how open the place is.
    const uint seed = (((uint(stripe) << 4u) | 9u) + f1512.z) & 63u;
    const float2 at = mad(5.58823776f, float(seed), inp.svPos.xy);
    const float noise = frac(52.9829178f * frac(mad(0.0671105608f, at.x, 0.00583714992f * at.y)));
    uint levelBase, turnBase;
    ByteAddressBuffer levelBuf = open_raw(tabA, 1600u, levelBase);
    ByteAddressBuffer turnBuf = open_raw(tabB, 32u, turnBase);
    const float4 f608 = asfloat(levelBuf.Load4(fixed_off(levelBase, 608u)));   // the dither's strength, -, -, alpha's scale
    const bool turned = turnBuf.Load(fixed_off(turnBase, 32u)) != 0u;
    const float alpha = saturate((m132.z * albedo.a) * f608.w);
    // (x at a place that is open, y at one that is shut in; its openness can come out a little below 0)
    const float2 ends = 1.0f - (float2(1.0f, -1.0e-6f) * inp.color3) * fade;
    const bool2 drops = noise > alpha * select(turned, f608.x * ends, mad(-f608.x, ends, 1.0f));
    bool dropped = drops.x;

    uint volumesBase;
    ByteAddressBuffer volumesBuf = open_raw(tabA, 288u, volumesBase);
    const uint3 volumes = volumesBuf.Load3(fixed_off(volumesBase, 32u));   // the farthest distance, -, whether there are volumes
    [branch]
    if ((volumes.z & 1u) != 0u && !IsHelperLane())
    {
        const float falloff = asfloat(volumesBuf.Load(fixed_off(volumesBase, 12u)));
        [branch]
        if (drops.x != drops.y || !(falloff >= 0.0f))
        {
            if (!fades)
                object = object_record(tabA, tabB);
            [branch]
            if ((object.y & 16u) == 0u)
            {
                const float open = openness(tabA, tabB, object.x, inp.tc4, max(asfloat(volumes.x), 0.0f), falloff, texBuf, texBase);
                const float shut = 1.0f - (open * inp.color3) * fade;
                dropped = noise > alpha * (turned ? f608.x * shut : mad(-f608.x, shut, 1.0f));
            }
        }
    }
    if (dropped)
        discard;

    const float inverse1 = rcp(abs(normal.y) + abs(normal.x) + abs(normal.z));
    const float below = saturate(normal.z * -inverse1);
    const float2 octahedral = mad(normal.xy, inverse1, select(normal.xy * inverse1 >= 0.0f, below, -below));

    PSOutput outp;
    outp.rt0 = float4(colour, 1.0f - rough);
    outp.rt1 = float4(mad(octahedral, 0.5f, 0.5f), 1.0f - spec.r, 1.0f - spec.r);
    outp.rt2 = motion_out(motion);
    return outp;
}
