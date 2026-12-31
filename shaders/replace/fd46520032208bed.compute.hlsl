// The brightness histogram of the picture that the exposure and the local contrast are taken from: a group takes 64 x 64
// pixels and gives 32 bins of brightness, each with how many pixels fall into it and the sum of their logarithms.
//
// Each lane takes 8 x 8 pixels, 8 apart each way, and adds them to 32 bins of its own, so no lane waits for another until
// all pixels are counted: one wait, then the first 32 lanes each add up one bin over the lanes. The console's program is
// built the same way; its translation waits twice at every pixel, because two of the console's lanes share one of the
// card's there.
//
// The picture is toned before it is counted. What the tone takes from the constants alone is worked out once, what
// it takes from a row once a row; rows and columns past the picture's edge end their loop.
//
// The sums keep the console's order (lane 0 to 63) and its steps: a fused step for every multiply and add, 0 times
// anything is 0. The counts are whole numbers over 512, exact in any order.
cbuffer UserData : register(b0, space0) { uint4 ud[2]; };   // ud[1].x table of the exposure, ud[1].y table of the pass

ByteAddressBuffer t_tables : register(t252, space1);   // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);   // per slot, the raw view's shift

SamplerState s_linear : register(s0);

static const uint HEAP_VIEW_SLOT = 606783u;
static const uint NULL_VIEW_SLOT = 999999u;
static const uint SHIFT_MAX_SLOT = 2097151u;
static const uint RAW_MAX_OFFSET = 2147483584u;

static const uint  BINS     = 32u;
static const float LEAST    = asfloat(0x322bcc77u);   // 1e-8
static const float COUNT_ONE = 512.0f;                // what a pixel weighs, split between two neighbouring bins

// Lane i's bins lie at 32 i, bin b at b ^ (i & 31): lanes with the same bin do not meet in one bank of the memory. The
// low half of a word counts, the high half sums the place on the scale.
groupshared uint g_bins[64u * BINS];
uint bin_at(uint lane, uint bin) { return lane * BINS + (bin ^ (lane & 31u)); }

uint table_word(uint table, uint byte_off) { return t_tables.Load(((table + byte_off) >> 5u) << 2u); }
uint slot_at(uint table, uint byte_off) { return min(table_word(table, byte_off), NULL_VIEW_SLOT); }

// The console's multiply: 0 times anything is 0.
float  mul_legacy(float a, float b)   { return or(a == 0.0f, b == 0.0f) ? 0.0f : a * b; }
float3 mul_legacy(float3 a, float3 b) { return select(or(a == 0.0f, b == 0.0f), 0.0f, a * b); }

// The constants of the pass, 16 rows.
struct Constants
{
    float4 r[16];
    uint4  whole0, whole2, size;   // rows 0, 2 and 15 as whole numbers; size.zw the picture's
};
Constants constants()
{
    const uint w = table_word(ud[1].y, 0x80u);
    const bool in_heap = (w >> 31u) != 0u;
    const uint base = in_heap ? w << 4u : 0u;
    ByteAddressBuffer b = ResourceDescriptorHeap[min(in_heap ? HEAP_VIEW_SLOT : w, NULL_VIEW_SLOT)];
    Constants c;
    uint4 v[16];
    [unroll] for (uint i = 0u; i < 16u; ++i)
    {
        v[i] = b.Load4(min(base + i * 16u, RAW_MAX_OFFSET));
        c.r[i] = asfloat(v[i]);
    }
    c.whole0 = v[0];
    c.whole2 = v[2];
    c.size = v[15];
    return c;
}

float exposure()
{
    const uint w = table_word(ud[1].x, 0x80u);
    const bool in_heap = (w >> 31u) != 0u;
    ByteAddressBuffer b = ResourceDescriptorHeap[min(in_heap ? HEAP_VIEW_SLOT : w, NULL_VIEW_SLOT)];
    const uint base = select(in_heap, w << 4u, t_shifts.Load(min(w, SHIFT_MAX_SLOT) << 2u));
    return asfloat(b.Load(min(base, RAW_MAX_OFFSET)));
}

// Three colours along one side of the picture: at its start, in the middle and at its end.
struct Along { float3 start, middle, end; };

Along along(float3 start, float3 middle, float3 end, float least, float bend)
{
    Along a;
    a.start = max(least, start);
    a.end = max(least, end);
    const float3 m = max(least, middle);
    a.middle = mad(bend, mad(a.end + a.start, 0.5f, -m), m);
    return a;
}

// The colour at `at`; `rise` and `fall` how far the first and the second half have gone there.
float3 colour_at(Along a, float rise, float fall, float at)
{
    const float3 first = mad(a.middle - a.start, rise, a.start);
    const float3 second = mad(a.end - a.middle, fall, a.middle);
    return mad(second - first, at, first);
}

// How much of the blurred picture the vignette lets in at `d`, the place from its middle.
float vignette(Constants c, float2 d)
{
    const float2 turned = mad(c.r[3].yw, d.y, float2(mul_legacy(c.r[3].x, d.x), mul_legacy(c.r[3].z, d.x)));
    const float2 e = float2(mul_legacy(c.r[1].z, turned.x), mul_legacy(c.r[1].w, turned.y));
    const float far = max(0.0f, mul_legacy(c.r[4].w, mad(e.x, e.x, mad(e.y, e.y, -c.r[4].x))));
    float v;
    [flatten]
    if (1.0f > far) v = 1.0f - exp2(-10.0f * far);
    else            v = asfloat(0x3f7f8034u) + (0.0f < -1.0f + far ? exp2(10.0f * (-2.0f + far)) : 0.0f);
    return mul_legacy(c.r[2].w, v);
}

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    uint i;
    [unroll] for (i = 0u; i < BINS; ++i) g_bins[bin_at(lane, i)] = 0u;

    const uint pass_table = ud[1].y;
    const Constants c = constants();
    const float exposed = exposure();
    Texture2D<float4> t_params = ResourceDescriptorHeap[slot_at(pass_table, 0x00u)];
    Texture2D<float4> t_picture = ResourceDescriptorHeap[slot_at(pass_table, 0x20u)];
    Texture2D<float4> t_blurred = ResourceDescriptorHeap[slot_at(pass_table, 0x40u)];

    // The scale: from the darkest to the brightest, in powers of two.
    const float2 range = t_params.Load(int3(4, 0, 0)).yz;
    const float dark = log2(LEAST + range.x);
    const float per_step = 1.0f / max(LEAST, log2(LEAST + range.y) - dark);

    const float3 p2 = t_params.Load(int3(2, 0, 0)).xyz;
    const float3 p3 = t_params.Load(int3(3, 0, 0)).xyz;
    const float least = c.r[14].x;
    const Along down = along(mad(c.r[8].z, p2.x, c.r[5].xyz), mad(c.r[8].w, p2.y, c.r[6].xyz),
                             mad(c.r[9].x, p2.z, c.r[7].xyz), least, c.r[13].z);
    const Along across = along(mad(c.r[12].w, p3.x, c.r[9].yzw), mad(c.r[13].x, p3.y, c.r[10].yzw),
                               mad(c.r[13].y, p3.z, c.r[11].yzw), least, c.r[13].w);
    const bool blurs = c.whole0.x != 0u, vignettes = c.whole2.w != 0u;

    const uint2 first = group.xy * 64u + uint2(lane & 7u, lane >> 3u);
    for (uint y = first.y; y < first.y + 64u && y < c.size.w; y += 8u)
    {
        const float py = 0.5f + float(y);
        const float v = mul_legacy(c.r[15].y, py);
        const float below = saturate(mad(c.r[15].y, py, -c.r[6].w));
        const float from_middle = mad(c.r[15].y, py, -c.r[1].y);
        const float3 row = colour_at(down, saturate(c.r[5].w + saturate(mul_legacy(c.r[8].y, v))),
                                     saturate(saturate(mul_legacy(c.r[8].x, below)) - c.r[7].w), v);
        for (uint x = first.x; x < first.x + 64u && x < c.size.z; x += 8u)
        {
            const float px = 0.5f + float(x);
            const float u = mul_legacy(c.r[15].x, px);
            const float beside = saturate(mad(c.r[15].x, px, -c.r[11].x));
            const float3 column = colour_at(across, saturate(c.r[10].x + saturate(mul_legacy(c.r[12].z, u))),
                                            saturate(saturate(mul_legacy(c.r[12].y, beside)) - c.r[12].x), u);
            float3 colour = mul_legacy(mul_legacy(row, t_picture.SampleLevel(s_linear, float2(u, v), 0.0f).xyz), column);
            [branch]
            if (blurs)
            {
                const float let_in = vignettes ? saturate(vignette(c, float2(u - c.r[1].x, from_middle))) : 0.0f;
                const float share = saturate(mad(let_in, c.r[0].y, c.r[0].x));
                colour = mad(t_blurred.SampleLevel(s_linear, float2(u, v), 0.0f).xyz - colour, share, colour);
            }
            const float3 lit = mul_legacy(exposed.xxx, colour);
            const float bright = mad(asfloat(0x3d93a92au), lit.z,
                                     mad(asfloat(0x3e59999au), lit.x, mul_legacy(asfloat(0x3f372474u), lit.y)));

            // The place on the scale, and the pixel's weight split between the bins left and right of it.
            const float place = mul_legacy(per_step, log2(LEAST + min(max(range.x, bright), range.y)) - dark);
            const float bin = 31.0f * saturate(place);
            const float right = frac(bin), left = 1.0f - right;
            const float weight = COUNT_ONE * place;
            const uint low = uint(bin);
            g_bins[bin_at(lane, low)] += (uint(mul_legacy(weight, left)) << 16u) | uint(COUNT_ONE * left);
            g_bins[bin_at(lane, min(31u, 1u + low))] += (uint(mul_legacy(weight, right)) << 16u) | uint(COUNT_ONE * right);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (lane < BINS)
    {
        const float steps = 1.0f / per_step;
        uint count = 0u;
        float sum = 0.0f;
        for (uint from = 0u; from < 64u; ++from)
        {
            const uint word = g_bins[bin_at(from, lane)];
            count += word & 0xffffu;
            const float n = float(word & 0xffffu) / COUNT_ONE, places = float(word >> 16u) / COUNT_ONE;
            sum = mad(mad(mul_legacy(n, dark), per_step, places), steps, sum);
        }
        const float s = isnan(sum) ? 0.0f : sum;
        RWTexture3D<float4> u_bins = ResourceDescriptorHeap[slot_at(pass_table, 0x60u)];
        u_bins[uint3(group.xy, lane)] = float4(s, float(count) / COUNT_ONE, s, s);
    }
}
