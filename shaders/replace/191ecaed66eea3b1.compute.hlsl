// 191ecaed66eea3b1, compute: CS_ShadowRenderTiledCascades_9945271c_Wrapped. One group per tile of 16 x 16
// pixels in the title's tile list: the tile's word (table 0 +0x780, R32_UINT, at the index table 1 +0x20
// gives for the list plus the group) holds its x and y in tiles and 16 bits of flags. A pixel inside the
// target is worked out so:
// - material(): what kind of surface it is (32 flag words), its normal, how much of it is thin.
// - A surface that faces away from the sun is dark, unless its kind lets light through (flags 0x490).
// - cascades(): the cascade it lies in, three compares turned by a noise angle, and where that calls for it
//   the soft filter: 12 depths give the distance of what blocks, 12 rings the share of the sun's disc.
// - half_mask(): on tiles that carry one, the half resolution shadow mask.
// - The contact march: 12 depths along the way to the sun, in blocks of four, none after the light is 0.
// It writes the square root of the light (table 0 +0x7e0, in all four channels) and the colour the light
// goes through (+0x7c0). A tile where the soft filter was asked for gets bit 14 of its second word set.
//
// The console's order of operations is kept term by term (which product is rounded, which is fused), and:
// - v_mul_legacy_f32 is mul_legacy (0 times anything is +0); v_fma / v_fmac are mad; v_mad is a multiply,
//   then an add; v_max / v_min order -0 below +0 (vmax, vmin; pmax, pmin where the two zeros cannot
//   meet); v_med3 gives the least of three with a NaN among them; v_fract never reaches 1.0; v_sin and
//   v_cos take turns; a negated operand is -0.0 - x. Every float value is precise.
// - One result depends on other lanes: in the probing form (bit 5 of the contact flags, one word for the
//   whole dispatch) the last 8 depths of the march are taken by every lane of a console wave (threads
//   64 w .. 64 w + 63) if the probe of any lane in it, of the same kind of surface, hits. Only that form
//   uses group memory and barriers.
//
// The interface is the translation's (README "The one rule"): user data b0 space0, 8 dwords (4: table 0,
// 5: table 1, 7: Other(260), the first group of this part of the dispatch); t252 and t253 space1; the
// immediate samplers s0..s4, numbered as the translation numbers them; views from the heap typed as the
// translation's handles. [numthreads(256, 1, 1)] as the translation; nothing depends on the wave's width.

cbuffer UserData : register(b0, space0) { uint4 ud[2]; };   // ud[1].x table 0, .y table 1, .w Other(260)

// The lists of host view slots the tables are read through, and the bytes (0, 4, 8, 12) the raw view at
// each slot begins before the console's view.
ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);

// The immediate samplers, from the console's words.
SamplerState repeat_linear : register(s0, space0);          // 0x0, 0x00c00000, 0x18500000, 0
SamplerState clamp_linear : register(s1, space0);           // 0x92, 0x00c00000, 0x14500000, 0
SamplerState clamp_point : register(s2, space0);            // 0x92, 0x00c00000, 0x14000000, 0
SamplerComparisonState compare_depth : register(s3, space0);// 0x3092, 0x00c00000, 0x18500000, 0
SamplerState border_point : register(s4, space0);           // 0x1b6, 0x00c00000, 0x14000000, 0

static const uint NULL_SLOT = 999999u;        // the heap's null slot
static const uint TITLE_SLOTS_END = 606782u;  // the null slot that ends the title's slots
static const uint HEAP_VIEW_SLOT = 606783u;   // the raw view of the title's graphics heap
static const uint MAX_BYTE = 2147483584u;     // the translation's bound on a raw byte offset
static const uint MAX_INDEX = 134217727u;     // and on a typed element index

// The probing form: word w (surfaces that must face the sun) or 4 + w (the others) of console wave w.
groupshared uint probe_hits[8];

// ---------------------------------------------------------------------------------------------------
// Views: named by the table (0 or 1) and the byte offset of the descriptor in it.

uint list_word(uint t, uint b) { return table_lists.Load((((t == 0u ? ud[1].x : ud[1].y) + b) >> 5u) << 2u); }
uint view_shift(uint e) { return view_shifts.Load(min(e, 2097151u) << 2u); }

ByteAddressBuffer heap_bab(uint i) { ByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }
Buffer<uint> heap_buffer(uint i) { Buffer<uint> r = ResourceDescriptorHeap[i]; return r; }
RWBuffer<uint> heap_rwbuffer(uint i) { RWBuffer<uint> r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_texture(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2DArray<float4> heap_texture_array(uint i) { Texture2DArray<float4> r = ResourceDescriptorHeap[i]; return r; }
RWTexture2D<float4> heap_rwtexture(uint i) { RWTexture2D<float4> r = ResourceDescriptorHeap[i]; return r; }

Texture2D<float4> tex(uint b) { return heap_texture(min(list_word(0u, b), NULL_SLOT)); }
RWTexture2D<float4> rwtex(uint b) { return heap_rwtexture(min(list_word(0u, b), NULL_SLOT)); }

// A constant view, by its list word: with the top bit set its constants lie in the heap view at the
// word's low bits times 16, else at byte 0 of the raw view at that slot. off is a constant below 2048.
uint cb_slot(uint e) { return min((e >> 31u) != 0u ? HEAP_VIEW_SLOT : e, NULL_SLOT); }
uint cb_byte(uint e, uint off) { return ((e >> 31u) != 0u ? min((e << 4u) + off, MAX_BYTE) : off) & ~3u; }
uint cb1(uint e, uint off) { return heap_bab(cb_slot(e)).Load(cb_byte(e, off)); }
float2 cb2(uint e, uint off) { return asfloat(heap_bab(cb_slot(e)).Load2(cb_byte(e, off))); }
float3 cb3(uint e, uint off) { return asfloat(heap_bab(cb_slot(e)).Load3(cb_byte(e, off))); }
float4 cb4(uint e, uint off) { return asfloat(heap_bab(cb_slot(e)).Load4(cb_byte(e, off))); }

// A raw view at a constant byte offset (its shift only moves it), and at one made from a value: the
// offset plus the shift may wrap, and is bounded.
struct Raw { uint slot, shift; };
Raw raw_view(uint t, uint b) { uint e = list_word(t, b); Raw r; r.slot = min(e, NULL_SLOT); r.shift = view_shift(e); return r; }
uint raw1(Raw r, uint off) { return heap_bab(r.slot).Load((off + r.shift) & ~3u); }
uint2 raw2(Raw r, uint off) { return heap_bab(r.slot).Load2((off + r.shift) & ~3u); }
uint3 raw3(Raw r, uint off) { return heap_bab(r.slot).Load3((off + r.shift) & ~3u); }
uint4 raw4(Raw r, uint off) { return heap_bab(r.slot).Load4((off + r.shift) & ~3u); }
uint raw_at(Raw r, uint off) { uint x = off + r.shift; return min(x < off ? off : x, MAX_BYTE) & ~3u; }

// ---------------------------------------------------------------------------------------------------
// The console's operations.

float fadd(float a, float b) { precise float r = a + b; return r; }
float fsub(float a, float b) { precise float r = a - b; return r; }
float fmul(float a, float b) { precise float r = a * b; return r; }
float fmad(float a, float b, float c) { precise float r = mad(a, b, c); return r; }
float mul_legacy(float a, float b) { precise float p = a * b; return (a == 0.0f || b == 0.0f) ? 0.0f : p; }
float2 fsub2(float2 a, float2 b) { precise float2 r = a - b; return r; }
float2 fmad2(float2 a, float2 b, float2 c) { precise float2 r = mad(a, b, c); return r; }
float3 fsub3(float3 a, float3 b) { precise float3 r = a - b; return r; }
float3 fadd3(float3 a, float3 b) { precise float3 r = a + b; return r; }
float3 fmad3(float3 a, float3 b, float3 c) { precise float3 r = mad(a, b, c); return r; }
float3 mul3(float3 a, float3 b) { return float3(mul_legacy(a.x, b.x), mul_legacy(a.y, b.y), mul_legacy(a.z, b.z)); }
float vmax(float a, float b)
{
    precise float r = max(a, b);
    uint ia = asuint(a), ib = asuint(b);
    return ((ia | ib) & 0x7fffffffu) == 0u ? asfloat(ia & ib) : r;
}
float vmin(float a, float b)
{
    precise float r = min(a, b);
    uint ia = asuint(a), ib = asuint(b);
    return ((ia | ib) & 0x7fffffffu) == 0u ? asfloat(ia | ib) : r;
}
float pmax(float a, float b) { precise float r = max(a, b); return r; }
float pmin(float a, float b) { precise float r = min(a, b); return r; }
// v_max_f32 of +0 and x: +0 for -0, +0, a NaN and every x below 0.
float max_zero(float x) { return x > 0.0f ? x : 0.0f; }
bool is_nan(float x) { return (asuint(x) & 0x7fffffffu) > 0x7f800000u; }
float med3_f32(float a, float b, float c)
{
    precise float lo = min(a, b);
    precise float hi = max(a, b);
    precise float median = max(lo, min(hi, c));
    precise float least = min(lo, c);
    return (is_nan(a) || is_nan(b) || is_nan(c)) ? least : median;
}
float rcp_(float a) { precise float r = 1.0f / a; return r; }
float rsq_(float a) { precise float r = rsqrt(a); return r; }
float sqrt_(float a) { precise float r = sqrt(a); return r; }
float exp2_(float a) { precise float r = exp2(a); return r; }
float log2_(float a) { precise float r = log2(a); return r; }
float fract_(float a) { precise float r = frac(a); return r >= 1.0f ? asfloat(0x3f7fffffu) : r; }
// v_sin_f32 / v_cos_f32 of an angle in turns.
float sin_turns(float x)
{
    precise float part = (x == 0.0f) ? x : x - round(x);
    precise float r = sin(part * 6.28318548f);
    return abs(part) == 0.5f ? 0.0f : r;
}
float cos_turns(float x)
{
    precise float part = (x == 0.0f) ? x : x - round(x);
    precise float r = cos(part * 6.28318548f);
    return abs(part) == 0.25f ? 0.0f : r;
}

// Sums of three products as the console forms them: y rounded, then x, then z; and x, then y, then z.
float dot_yxz(float3 a, float3 b) { return fmad(a.z, b.z, fmad(a.x, b.x, mul_legacy(a.y, b.y))); }
float dot_xyz(float3 a, float3 b) { return fmad(a.z, b.z, fmad(a.y, b.y, mul_legacy(a.x, b.x))); }
float row(float4 m, float3 p) { return fadd(m.w, dot_xyz(m.xyz, p)); }
float3 scaled(float3 v, float s) { return mul3(v, float3(s, s, s)); }
float3 unit(float3 v) { return scaled(v, rsq_(dot_yxz(v, v))); }
float3 lerp3(float3 a, float3 b, float t) { return fmad3(fsub3(b, a), float3(t, t, t), a); }
// x * x * (3 - 2 x)
float smooth(float x) { return mul_legacy(mul_legacy(x, x), fadd(fmul(-2.0f, x), 3.0f)); }
float pick(float4 v, uint i) { return i == 3u ? v.w : (i == 2u ? v.z : (i == 1u ? v.y : v.x)); }
bool has(uint word, uint bits) { return (word & bits) == bits; }
uint byte_of(float x) { return uint(mul_legacy(255.0f, x)); }
// The upper four bits of a byte, 0 to 1.
float high_four(float x) { return mul_legacy(0.0666666701f, float((byte_of(x) >> 4u) & 15u)); }

// A unit vector packed in 24 bits: 12 for each side of the folded octahedron.
float3 packed_unit(float3 c)
{
    uint w = byte_of(c.x) | (byte_of(c.y) << 8u) | (byte_of(c.z) << 16u);
    float x = fmad(0.000488400517f, float(w & 0xfffu), -1.0f);
    float y = fmad(0.000488400517f, float((w >> 12u) & 0xfffu), -1.0f);
    float z = fsub(fsub(1.0f, abs(x)), abs(y));
    float fold = saturate(-z);
    return unit(float3(fadd(x >= 0.0f ? -fold : fold, x), fadd(y >= 0.0f ? -fold : fold, y), z));
}

// ---------------------------------------------------------------------------------------------------
// The surface.

// The flag word of each kind of material.
static const uint KIND_FLAGS[32] =
{
    0x0u, 0x1u, 0x4u, 0x2u, 0x40u, 0x10u, 0x80u, 0x8u, 0x1000u, 0x200u, 0x4000u, 0x8000u, 0x18000u, 0x5u, 0x8001u, 0x18001u,
    0x3u, 0x1001u, 0xcu, 0x2cu, 0xau, 0x422u, 0x622u, 0x240u, 0x8040u, 0x8200u, 0x21000u, 0x21010u, 0x40000u, 0x2020u, 0x0u, 0x0u
};

struct Surface
{
    uint flags;
    float3 n;
    float bias;       // from the texel at +0x560, for the depth compared
    float layer;      // what lies over the surface; above 0 its material record is read
    bool own_depth;   // the depth at +0x4a0 may stand for the scene's
};

// at: the pixel; width: the target's; bytes: the texel at +0x560; own: the reach of the material's bias.
Surface material(uint2 at, float width, uint kind, float4 bytes, float own)
{
    int3 px = int3(at, 0);
    float4 g = tex(0x680u).Load(px);
    float4 d = tex(0x440u).Load(px);
    Surface s;
    uint f = KIND_FLAGS[kind];
    s.n = packed_unit(g.yzw);
    s.bias = mul_legacy(own, mul_legacy(fmad(bytes.x, 5.759042f, -2.879521f), abs(fmad(bytes.x, 2.0f, -1.0f))));
    s.layer = d.w;
    float rough = fsub(1.0f, g.x);
    if ((f & 0x80u) == 0u)
    {
        if ((f & 0x2400u) == 0u)
        {
            s.layer = 0.0f;
            if (!has(f, 0x5u) && !has(f, 0x1001u) && !has(f, 0x8001u) && !has(f, 0x3u))
            {
                if (has(f, 0xcu) || has(f, 0xau))
                {
                    s.layer = d.w;
                    if (d.w > 0.0f) f |= 0x10u;
                }
                else if (!has(f, 0x8040u))
                {
                    if ((f & 0x1000u) != 0u) s.layer = has(f, 0x20010u) ? high_four(d.w) : 0.0f;
                    else if ((f & 0x10u) != 0u) s.layer = d.w;
                    else if ((f & 0x4201u) == 0u && f != 0u && d.w > 0.0f) { s.layer = d.w; f |= 0x10u; }
                }
            }
        }
        else
        {
            // Two normals: the second (+0x480) is taken over the first by its weight.
            float4 e = tex(0x740u).Load(px);
            bool second = (byte_of(bytes.x) & 0x40u) != 0u;
            s.bias = 0.0f;
            if ((f & 0x2000u) == 0u)
            {
                uint ey = byte_of(e.y);
                uint record = ((ey << 8u) & 0x700u) | byte_of(e.x);
                float share = (ey & 8u) == 0u ? e.z : 0.0f;
                bool worn = share > 0.0196078438f && record != 0x7ffu;
                s.layer = 0.0f;
                // The record's axis and the two directions across it.
                float3 axis = float3(0.0f, 0.0f, 1.0f), along = float3(1.0f, 0.0f, 0.0f), across = float3(0.0f, 1.0f, 0.0f);
                if (record != 0x7ffu && (second || worn))
                {
                    Raw records = raw_view(0u, 0x1e0u);
                    ByteAddressBuffer rb = heap_bab(records.slot);
                    float3 p = asfloat(rb.Load3(raw_at(records, record * 32u)));
                    axis = asfloat(rb.Load3(raw_at(records, record * 32u + 12u)));
                    float l = -dot_yxz(p, axis);
                    along = unit(fmad3(axis, float3(l, l, l), p));
                    across = unit(float3(fmad(axis.z, p.y, -mul_legacy(axis.y, p.z)), fmad(axis.x, p.z, -mul_legacy(axis.z, p.x)),
                                         fmad(axis.y, p.x, -mul_legacy(axis.x, p.y))));
                }
                float3 n2;
                float weight;
                if (second)
                {
                    float4 h = tex(0x480u).Load(px);
                    weight = fsub(1.0f, h.w);
                    float3 m = s.n;
                    if (record != 0x7ffu && e.z < 1.0f)
                    {
                        float2 k = cb2(list_word(0u, 0x840u), 56u);
                        float4 t = tex(0x2c0u).SampleLevel(repeat_linear, float2(mul_legacy(k.y, d.y), mul_legacy(k.y, d.z)), 0.0f);
                        float u = mul_legacy(k.x, fmad(t.x, 2.0f, -1.0f)), v = mul_legacy(k.x, fmad(t.y, 2.0f, -1.0f));
                        float q = fsub(1.0f, e.z);
                        m = unit(fmad3(fmad3(float3(u, u, u), along, scaled(across, v)), float3(q, q, q), s.n));
                    }
                    n2 = unit(lerp3(m, packed_unit(h.xyz), weight));
                }
                if (worn)
                {
                    uint constants = list_word(0u, 0x840u);
                    float3 k = cb3(constants, 80u);
                    float u = fmad(d.z, 2.0f, -1.0f), v = fmad(d.y, 2.0f, -1.0f);
                    float3 r = fmad3(across, float3(u, u, u), scaled(along, v));
                    float l = rsq_(dot_yxz(r, r));
                    r = fmad3(-r, float3(l, l, l), -axis);
                    float fall = -exp2_(mul_legacy(k.z, log2_(saturate(mul_legacy(k.x, sqrt_(fmad(v, v, mul_legacy(u, u))))))));
                    r = fmad3(float3(fall, fall, fall), scaled(r, k.y), fmad3(float3(k.y, k.y, k.y), r, axis));
                    l = rsq_(dot_yxz(r, r));
                    s.n = unit(fmad3(fmad3(r, float3(l, l, l), -s.n), float3(share, share, share), s.n));
                    rough = asfloat(cb1(constants, 64u));
                    f |= 0x804u;
                }
                f |= 0x1u;
                if (second) s.n = unit(lerp3(s.n, n2, weight));
            }
            else
            {
                s.layer = e.w;
                f |= 0x10u;
                if (second)
                {
                    uint i = uint(fmad(width, float(at.y), float(at.x)));
                    if ((heap_buffer(min(list_word(0u, 0xa0u), NULL_SLOT)).Load(min(i >> 5u, MAX_INDEX)) & (1u << (i & 31u))) != 0u)
                    {
                        float4 h = tex(0x480u).Load(px);
                        float weight = fsub(1.0f, h.w);
                        s.n = unit(lerp3(s.n, unit(lerp3(s.n, packed_unit(h.xyz), weight)), weight));
                    }
                }
            }
        }
    }
    s.flags = f;
    s.own_depth = rough == 0.0f && (f & 0x40u) != 0u;
    return s;
}

// ---------------------------------------------------------------------------------------------------
// The sun's cascades.

// The soft filter's 12 depths: the turn of each (cosine, sine), its distance and its weight. The
// console forms the turned offset's rounded product from the cosine side for some, the sine side for others.
struct Tap { float a, b, radius, weight; bool sine; };
static const Tap TAPS[12] =
{
    { 0.258819073f, -0.965925813f, 0.0441941731f, 0.95580584f, false },
    { 0.707106888f, -0.70710665f, 0.0950907245f, 0.90490925f, true },
    { 0.965925813f, -0.258819163f, 0.157518f, 0.842482f, false },
    { -0.258819431f, -0.965925694f, 0.229639664f, 0.77036035f, true },
    { 0.707106829f, 0.707106769f, 0.310293138f, 0.68970686f, false },
    { -0.965925694f, -0.258819491f, 0.398655891f, 0.6013441f, true },
    { 0.96592629f, -0.258817255f, 0.494105875f, 0.5058941f, true },
    { 0.707106531f, -0.707107067f, 0.596151292f, 0.4038487f, false },
    { 0.258819818f, -0.965925634f, 0.704390585f, 0.2956094f, true },
    { 0.965926647f, 0.258816f, 0.818487585f, 0.18151242f, false },
    { -0.707105637f, -0.707107961f, 0.938155591f, 0.06184441f, true },
    { 0.258819222f, 0.965925753f, 1.06314647f, -0.06314647f, false }
};
// The squares of the distances between which each depth stands for a ring of the disc.
static const float RINGS[13] =
{
    0.0009765625f, 0.00195312488f, 0.00904224627f, 0.0248119198f, 0.052734375f, 0.0962818339f, 0.158926517f, 0.24414061f,
    0.35539636f, 0.49616611f, 0.669921935f, 0.880135894f, 1.13028038f
};

// The light through a sun disc that is partly covered. turn: the noise angle's sine and cosine; slope: how
// far the compared depth moves out with the distance; sharp: the wish for a hard edge, 0 to 1.
float soft_filter(Texture2D<float4> depth, float2 uv, float z, float2 texel, float2 turn, float radius, float slope,
                  float penumbra, float sharp, bool lit, float compared, float compares)
{
    float sine = mul_legacy(radius, turn.x), cosine = mul_legacy(radius, turn.y);
    float quarter = mul_legacy(0.25f, texel.y);
    float sx = mul_legacy(texel.x, sine), sy = mul_legacy(sine, quarter);
    float cx = mul_legacy(texel.x, cosine), cy = mul_legacy(cosine, quarter);
    float found[12];
    uint i;
    [unroll] for (i = 0u; i < 12u; ++i)
    {
        Tap t = TAPS[i];
        float2 turned = t.sine ? float2(fmad(t.a, sx, mul_legacy(t.b, cx)), fmad(-t.a, cy, mul_legacy(t.b, sy)))
                               : float2(fmad(t.a, cx, mul_legacy(t.b, sx)), fmad(t.a, sy, mul_legacy(-t.b, cy)));
        found[i] = depth.SampleLevel(clamp_point, fmad2(float2(t.radius, t.radius), turned, uv), 0.0f).x;
    }
    bool blocks[12];
    float sum = 0.0f, weights = 0.0f;
    [unroll] for (i = 0u; i < 12u; ++i)
    {
        blocks[i] = fmad(-TAPS[i].radius, slope, z) > found[i];
        float w = blocks[i] ? TAPS[i].weight : 0.0f;
        sum = i == 0u ? mul_legacy(w, found[i]) : fmad(w, found[i], sum);
        weights = i == 0u ? w : fadd(weights, w);
    }
    float wide = 0.0f;
    if (weights > 0.0f || weights < 0.0f) wide = mul_legacy(fmad(rcp_(pmax(0.00001f, weights)), -sum, z), penumbra);
    wide = pmax(0.03125f, saturate(mul_legacy(wide, rcp_(radius))));
    float area = mul_legacy(wide, wide);
    float seen = lit ? RINGS[0] : mul_legacy(0.000325520843f, compares);
    [unroll] for (i = 0u; i < 12u; ++i)
        seen = fadd(seen, blocks[i] ? 0.0f : saturate(fadd(-RINGS[i], pmin(RINGS[i + 1u], area))));
    float light = mul_legacy(seen, rcp_(area));
    if (lit) light = mul_legacy(light, compared);
    float square = mul_legacy(light, light);
    return fmad(mul_legacy(saturate(mul_legacy(3.0f, wide)), sharp), fmad(square, fmad(light, -2.0f, 3.0f), -square), square);
}

// How soft the layer over the ground makes the sun: 0 to 1, no less than soft.
float haze(float3 p, float soft, float down, uint sun)
{
    uint layer = list_word(0u, 0x860u);
    uint mode = cb1(layer, 1852u);
    if ((mode & 3u) == 0u) return soft;
    float4 low = cb4(layer, 1856u);
    float3 origin = cb3(list_word(1u, 0x100u), 192u);
    float height = fsub(p.z, origin.z);
    if (!(low.w > height)) return soft;
    float3 up = cb3(layer, 1840u);
    float3 a = up, b = low.xyz;
    if ((mode & 8u) != 0u)
    {
        float2 q = fsub2(p.xy, origin.xy);
        uint map = list_word(0u, 0x8a0u);
        float4 inner = cb4(map, 0u), outer = cb4(map, 16u);
        float2 reach = float2(saturate(mul_legacy(abs(fsub(fmad(-0.5f, outer.z, q.x), outer.x)), rcp_(mul_legacy(outer.z, 0.5f)))),
                              saturate(mul_legacy(abs(fsub(fmad(-0.5f, outer.w, q.y), outer.y)), rcp_(mul_legacy(outer.w, 0.5f)))));
        float2 u1 = float2(mul_legacy(fsub(q.x, outer.x), rcp_(outer.z)), fmad(-fsub(q.y, outer.y), rcp_(outer.w), 1.0f));
        float2 u0 = float2(mul_legacy(fsub(q.x, inner.x), rcp_(inner.z)), fmad(-fsub(q.y, inner.y), rcp_(inner.w), 1.0f));
        float w = smooth(saturate(mul_legacy(5.00000048f, fadd(-0.8f, vmax(reach.x, reach.y)))));
        float4 a1 = tex(0x4c0u).SampleLevel(clamp_linear, u1, 0.0f), a0 = tex(0x380u).SampleLevel(clamp_linear, u0, 0.0f);
        float4 b1 = tex(0x720u).SampleLevel(clamp_linear, u1, 0.0f), b0 = tex(0x340u).SampleLevel(clamp_linear, u0, 0.0f);
        a = scaled(fmad3(float3(w, w, w), fsub3(a0.xyz, a1.xyz), a1.xyz), fmad(w, fsub(a0.w, a1.w), a1.w));
        b = scaled(fmad3(float3(w, w, w), fsub3(b0.xyz, b1.xyz), b1.xyz), fmad(w, fsub(b0.w, b1.w), b1.w));
    }
    if (has(mode, 0x28u))
    {
        a = mul3(up, a);
        b = mul3(low.xyz, b);
    }
    if ((mode & 0x10u) != 0u)
    {
        float4 c = cb4(layer, 1792u);
        a = fmad3(c.www, fsub3(c.xyz, a), a);
        b = fmad3(c.www, fsub3(cb3(layer, 1808u), b), b);
    }
    float most = fadd(fadd(vmax(b.y, a.y), vmax(b.x, a.x)), vmax(b.z, a.z));
    float way = max_zero(mul_legacy(fsub(low.w, height), rcp_(pmax(0.0001f, -down))));
    return vmax(soft, fsub(1.0f, exp2_(mul_legacy(asfloat(cb1(sun, 76u)), mul_legacy(mul_legacy(-1.442695f, most), way)))));
}

struct Sun
{
    float light;
    float3 colour;
    float past;       // 1 where the last cascade ends
    bool soft;        // the soft filter was asked for
};

// d: the way from the eye, t its length to the point p; own: the reach of the material's bias; noise: 0 to
// 1, this pixel's; ndl: the sun on the normal; cloud: the light that comes through above; contact, sun: the
// list words of table 1 +0x120, +0xe0; view: table 0 +0x140.
Sun cascades(uint2 at, float width, Surface s, uint kind, uint stencil, bool wrapped, float3 d, float t, float3 p,
             float own, float noise, float ndl, float cloud, uint contact, uint sun, Raw view)
{
    float4 side = cb4(sun, 32u);
    float3 r0 = cb3(sun, 0u), r1 = cb3(sun, 16u);
    float3 q = float3(mul_legacy(t, dot_xyz(float3(r0.x, r1.x, side.x), d)), mul_legacy(t, dot_xyz(float3(r0.y, r1.y, side.y), d)),
                      mul_legacy(t, dot_xyz(float3(r0.z, r1.z, side.z), d)));
    float2 mode = cb2(sun, 136u);
    bool deep = cb1(sun, 452u) != 0u;
    float4 texel = cb4(sun, 336u);
    float4 reach0 = cb4(sun, 80u), radii = cb4(sun, 96u);
    float2 turn = float2(sin_turns(noise), cos_turns(noise));

    // The place in each cascade, and how far out it lies.
    float3 c[4];
    float far_side[4];
    float step_z[4];
    float edge = fmad(-side.w, noise, 0.5f);
    uint inside = 8u;
    uint i;
    [unroll] for (i = 0u; i < 4u; ++i)
    {
        float3 scale = cb3(sun, 144u + 16u * i);
        c[i] = fmad3(scale, q, cb3(sun, 208u + 16u * i));
        step_z[i] = scale.z;
        far_side[i] = pmax(abs(c[i].x), abs(c[i].y));
        if (deep) far_side[i] = vmax(mul_legacy(5.00000048f, max_zero(fadd(-0.4f, abs(fadd(-0.5f, c[i].z))))), far_side[i]);
        if (i < 3u && far_side[i] < fmad(pick(radii, i), -texel.z, edge)) inside |= 1u << i;
    }
    if ((inside & 1u) != 0u && raw1(view, 1324u) != 0x3f800000u)
    {
        // The first cascade is asked for by a bit a pixel.
        uint k = uint(width) * at.y + at.x;
        Raw wanted = raw_view(0u, 0x220u);
        if ((heap_bab(wanted.slot).Load(raw_at(wanted, (k >> 5u) * 4u)) & (1u << (k & 31u))) == 0u) inside &= ~1u;
    }
    i = firstbitlow(inside);
    float index = float(i);
    float3 place = i == 3u ? c[3] : (i == 2u ? c[2] : (i == 1u ? c[1] : c[0]));
    float deeper = i == 3u ? step_z[3] : (i == 2u ? step_z[2] : (i == 1u ? step_z[1] : step_z[0]));
    float2 uv = float2(fadd(0.5f, place.x), mul_legacy(0.25f, fadd(fadd(0.5f, index), place.y)));

    // The depth compared: moved out by the material and by the slope.
    float least = pick(cb4(sun, 272u), i), slope = pick(cb4(sun, 288u), i), most = pick(cb4(sun, 304u), i);
    float half_own = mul_legacy(own, 0.5f);
    float facing = fmad(-s.n.z, d.z, fmad(s.n.x, -d.x, -mul_legacy(s.n.y, d.y)));
    float push = med3_f32(mul_legacy(facing, s.bias), mul_legacy(own, -0.5f), half_own);
    push = fmad(1.5f, abs(push), kind != 6u ? fmul(vmin(abs(s.bias), half_own), 0.5f) : 0.0f);
    float nearer = saturate(mul_legacy(-0.05f, fadd(-35.0f, t)));
    float z = fmad(-mul_legacy(rcp_(fmad(fadd(index, index), nearer, 1.0f)), push), deeper, place.z);
    float spread = noise, start = least;
    if (i == 0u && wrapped && ndl > 0.0f)
    {
        float k = fmad(7.0f, fsub(1.0f, abs(ndl)), 2.0f);
        spread = fadd(k, noise);
        start = mul_legacy(k, least);
    }
    z = fmad(-vmin(fmad(mul_legacy(saturate(fadd(ndl, 1.0f)), rcp_(texel.x)), slope, least), most), spread, fsub(z, start));

    // How wide the sun's edge may be here.
    float soft = haze(p, saturate(mul_legacy(1.33333337f, fsub(1.0f, cloud))), side.z, sun);
    float penumbra = mul_legacy(fmad(reach0.y, saturate(soft), reach0.x), pick(cb4(sun, 112u), i));
    float radius = pick(radii, i), sharp = 0.0f;
    float shade = (stencil & 8u) == 0u ? tex(0x760u).Load(int3(at, 0)).x : 1.0f;
    if (shade > 0.0f)
    {
        radius = mul_legacy(fmad(fadd(reach0.z, -1.0f), shade, 1.0f), radius);
        sharp = shade;
    }
    bool hard = i == 3u || radius < 2.0f;
    if (!hard && cb1(contact, 292u) != 0u)
    {
        // The nearest and farthest depth around: nothing to soften where the edge is thin or all is covered.
        float2 range = tex(0x520u).SampleLevel(clamp_point, uv, 0.0f).xy;
        hard = !(mul_legacy(fsub(z, range.x), penumbra) > 2.0f) || z > fmad(0.5f, deeper, range.y);
    }

    Texture2D<float4> depth = tex(0x360u);
    float2 at0 = float2(fmad(texel.z, fadd(turn.x, turn.x), uv.x), fmad(texel.w, mul_legacy(0.5f, turn.y), uv.y));
    float2 at1 = float2(fmad(texel.z, -turn.y, uv.x), fmad(texel.w, mul_legacy(0.25f, turn.x), uv.y));
    float2 at2 = float2(fmad(texel.z, mul_legacy(0.5f, turn.x), uv.x), fmad(texel.w, mul_legacy(-0.125f, turn.y), uv.y));
    float compares = depth.SampleCmpLevelZero(compare_depth, at0, z);
    compares = fadd(compares, depth.SampleCmpLevelZero(compare_depth, at1, z));
    compares = fadd(compares, depth.SampleCmpLevelZero(compare_depth, at2, z));
    float light = mul_legacy(0.333333343f, compares);
    if (!hard)
    {
        float compared = light;
        light = 0.0f;
        if (!(ndl > 0.0f) || compared >= 0.0001f)
        {
            float slope_out = mul_legacy(mul_legacy(radius, fmul(fmad(sharp, 0.5f, 0.5f), 2.0f)), least);
            light = soft_filter(depth, uv, z, texel.zw, turn, radius, slope_out, penumbra, sharp, ndl > 0.0f, compared, compares);
        }
    }

    // The colour of what the light passed, and the end of the cascades.
    float3 colour = float3(1.0f, 1.0f, 1.0f);
    if (tex(0x420u).SampleLevel(clamp_point, uv, 0.0f).x < z) colour = tex(0x3e0u).SampleLevel(clamp_linear, uv, 0.0f).xyz;
    Sun r;
    r.past = 1.0f;
    float open = 0.0f;
    if (asuint(mode.x) != 0u)
    {
        float out_by = pmin(1.0f, vmin(vmin(far_side[0], far_side[1]), far_side[2]));
        if (uint(int(mode.y)) != 3u) out_by = vmin(out_by, far_side[3]);
        r.past = saturate(fmad(out_by, 16.666668f, -6.0f));
        open = saturate(fmad(out_by, 16.666668f, -7.0f));
        open = mul_legacy(open, open);
    }
    r.colour = saturate(fadd3(float3(open, open, open), colour));
    r.light = mul_legacy(saturate(fadd(open, 1.0f)), saturate(fadd(open, light)));
    r.soft = !hard;
    return r;
}

// ---------------------------------------------------------------------------------------------------
// The half resolution mask: what it leaves of the light. t: the pixel's depth; past: 1 where the
// cascades do not reach.
float half_mask(uint2 at, float t, float past, bool full_size, uint frame_number, Raw view)
{
    if (full_size)
    {
        float m = mul_legacy(0.00392156886f, float(asuint(tex(0x6e0u).Load(int3(at, 0)).x) & 255u));
        return mul_legacy(m, m);
    }
    // Four places around the pixel, turned by one of nine angles that change from pixel to pixel.
    uint2 shift = raw2(view, 1532u);
    float2 third = float2(fract_(mul_legacy(0.333333343f, float(shift.x + at.x))),
                          fract_(mul_legacy(0.333333343f, float(shift.y + at.y))));
    uint k = (frame_number + uint(int(fmad(9.0f, third.y, mul_legacy(3.0f, third.x))))) % 9u;
    float angle = k != 0u ? mul_legacy(0.1f, float((0x18476352u >> ((k * 4u + 28u) & 28u)) & 15u)) : 0.9f;
    angle = fmad(angle, 0.5f, -trunc(mul_legacy(0.5f, angle)));
    float sine = sin_turns(angle), cosine = cos_turns(angle);
    float2 f = float2(at);
    uint left = uint(fmad(-1.05f, cosine, f.x)) >> 1u, up = uint(fmad(-1.05f, sine, f.y)) >> 1u;
    uint2 places[4] = { uint2(left, uint(fmad(1.05f, sine, f.y)) >> 1u),
                        uint2(uint(fmad(1.05f, sine, f.x)) >> 1u, uint(fmad(1.05f, cosine, f.y)) >> 1u),
                        uint2(uint(fmad(1.05f, cosine, f.x)) >> 1u, up),
                        uint2(left, up) };
    Texture2D<float4> depths = tex(0x6a0u), masks = tex(0x6e0u);
    uint middle = asuint(masks.Load(int3(at >> 1u, 0)).x);
    uint all = middle;
    float w[4], m[4];
    uint i;
    [unroll] for (i = 0u; i < 4u; ++i)
    {
        // Only a place at about the pixel's depth counts.
        w[i] = abs(fmad(-abs(t), rcp_(abs(depths.Load(int3(places[i], 0)).x)), 1.0f)) < 0.075f ? 1.0f : 0.0f;
        uint word = asuint(masks.Load(int3(places[i], 0)).x);
        all |= word;
        m[i] = mul_legacy(0.00392156886f, float(word & 255u));
        m[i] = mul_legacy(m[i], m[i]);
    }
    bool marked = (all & 0x2000u) != 0u;
    float count = fadd(fadd(fadd(w[0], w[1]), w[2]), w[3]);
    float r;
    if (count == 0.0f)
    {
        float c = mul_legacy(0.00392156886f, float(middle & 255u));
        r = marked ? 0.0f : mul_legacy(c, c);
    }
    else r = mul_legacy(fmad(m[3], w[3], fmad(m[2], w[2], fmad(m[0], w[0], mul_legacy(m[1], w[1])))), rcp_(count));
    return marked ? r : saturate(fadd(r, past));
}

// ---------------------------------------------------------------------------------------------------
// The contact march.

struct March
{
    float3 at, by;           // the place on the screen and in depth, and the step
    float thick, grow;       // the step's share of the way; each step is grow times the last
    float noise;             // where in a step the depth is read
    float near_strength, strength;   // the shade of a depth with the sign bit (a near surface), and of the others
    float near_range, range; // how far behind a depth still blocks
    float end;               // the far depth and 1
    float span;              // the way's own depth, for the other test
    bool by_span;            // which test
};

// The light that passes the depth found where the way is at depth z and its step is thick.
float march_light(March m, float found, float z, float thick)
{
    float d = abs(found);
    float shade = found < 0.0f ? m.near_strength : m.strength;
    if (m.by_span) return abs(fsub(fmad(m.span, thick, z), d)) < mul_legacy(m.span, thick) ? fsub(1.0f, shade) : 1.0f;
    if (!(fsub(m.end, z) < mul_legacy(found < 0.0f ? m.near_range : m.range, fsub(m.end, d)))) return 1.0f;
    return fmad(d < z ? 0.0f : -1.0f, shade, 1.0f);
}

// Four steps, their depths read first. last: the plain form's twelfth step has its place summed in
// another order.
float march_four(inout March m, Texture2D<float4> depth, float light, bool last)
{
    float z[4], thick[4], found[4];
    float3 n = float3(m.noise, m.noise, m.noise), twelfth = m.at;
    uint i;
    [unroll] for (i = 0u; i < 4u; ++i)
    {
        float3 place = fmad3(m.by, n, m.at);
        if (last && i == 3u) place = twelfth;
        found[i] = depth.SampleLevel(border_point, place.xy, 0.0f).x;
        z[i] = place.z;
        thick[i] = m.thick;
        if (i == 2u) twelfth = fadd3(fmad3(scaled(n, m.grow), m.by, m.by), m.at);
        m.at = fadd3(m.at, m.by);
        m.by = scaled(m.by, m.grow);
        m.thick = mul_legacy(m.thick, m.grow);
    }
    [unroll] for (i = 0u; i < 4u; ++i) light = mul_legacy(light, march_light(m, found[i], z[i], thick[i]));
    return light;
}

struct Contact
{
    March m;
    float2 end;      // the way's end on the screen
    float away;      // 1 where the surface faces away from the sun
    float thin;      // by the depth: how soon the march's light holds whole
};

// scene: the pixel's place from the eye by the scene's depth t; on: the pixel's place on the screen; past: 1
// where the cascades do not reach; flags: the contact flags, bit 4 cleared by the noise where they fade.
Contact contact_way(uint2 at, float4 size, Surface s, uint stencil, float3 scene, float t, float2 on, float past, float noise,
                    float3 to_sun, float ndl, float end, float2 lens, Raw camera, uint contact, inout uint flags)
{
    uint group = stencil & 7u;
    float fade = saturate(fadd(fmul(fsub(1.0f, past), -2.0f), 1.0f));
    bool full = fade == 0.0f;
    bool own_stencil = (stencil & 8u) != 0u;
    bool figure = ((stencil & 3u) == 1u || own_stencil) && full;

    // The settings: one set for figures, one that fades with the cascades' end and with the depth.
    float4 base = cb4(contact, 96u);
    float3 other = cb3(contact, 240u);
    float range, shade, length_, near_range;
    if (figure)
    {
        float2 k = cb2(contact, 180u);
        range = k.y;
        shade = asfloat(cb1(contact, 152u));
        near_range = other.z;
        length_ = k.x;
    }
    else
    {
        float3 k = cb3(contact, 112u);
        range = fmad(k.y, fade, base.y);
        shade = fmad(k.z, fade, base.z);
        near_range = fmad(other.y, fade, other.x);
        length_ = fmad(k.x, fade, base.x);
        if (!full)
        {
            float4 far_set = cb4(contact, 256u);
            float w = smooth(saturate(mul_legacy(fsub(t, far_set.x), rcp_(fsub(far_set.y, far_set.x)))));
            shade = fmad(fsub(asfloat(cb1(contact, 272u)), shade), w, shade);
            length_ = fmad(fsub(far_set.w, length_), w, length_);
            near_range = fmad(w, fsub(far_set.z, near_range), near_range);
        }
    }

    // The start: off the surface along its normal, and along the flat side the depths show where that
    // side is not the normal's.
    float3 start = fmad3(base.www, scaled(s.n, t), scene);
    if ((stencil & 0x40u) != 0u || figure || (s.layer > 0.0f && (s.flags & 0xc20u) == 0u && group != 5u))
    {
        Texture2D<float4> depth = tex(0x540u);
        float2 f = float2(at);
        int2 last_px = int2(int(fadd(size.x, -1.0f)), int(fadd(size.y, -1.0f)));
        int2 beside = int2(f.x == fadd(size.x, -1.0f) ? -1 : 1, f.y == fadd(size.y, -1.0f) ? -1 : 1);
        float dx = abs(depth.Load(int3(clamp(int(at.x) + beside.x, 0, last_px.x), min(int(at.y), last_px.y), 0)).x);
        float dy = abs(depth.Load(int3(min(int(at.x), last_px.x), clamp(int(at.y) + beside.y, 0, last_px.y), 0)).x);
        float4 r0 = asfloat(raw4(camera, 16u)), r1 = asfloat(raw4(camera, 32u));
        float r2 = asfloat(raw1(camera, 48u));
        float x0 = fmad(fmul(fadd(f.x, 0.5f), 2.0f), size.z, -1.0f);
        float y0 = fmad(-fmul(fadd(f.y, 0.5f), 2.0f), size.w, 1.0f);
        float x1 = fmad(fmul(float(beside.x), 2.0f), size.z, x0);
        float y1 = fmad(-fmul(float(beside.y), 2.0f), size.w, y0);
        float tx = mul_legacy(lens.x, rcp_(fsub(lens.y, dx))), ty = mul_legacy(lens.x, rcp_(fsub(lens.y, dy)));
        float3 ex = float3(fmad(fmad(r0.x, x1, fmad(r0.y, y0, r0.z)), tx, -scene.x),
                           fmad(fmad(r0.w, x1, fmad(r1.x, y0, r1.y)), tx, -scene.y),
                           fmad(fmad(r1.z, x1, fmad(r1.w, y0, r2)), tx, -scene.z));
        float3 ey = float3(fmad(fmad(r0.x, x0, fmad(r0.y, y1, r0.z)), ty, -scene.x),
                           fmad(fmad(r0.w, x0, fmad(r1.x, y1, r1.y)), ty, -scene.y),
                           fmad(fmad(r1.z, x0, fmad(r1.w, y1, r2)), ty, -scene.z));
        float3 g = float3(fmad(ey.y, ex.z, -mul_legacy(ey.z, ex.y)), fmad(ey.z, ex.x, -mul_legacy(ey.x, ex.z)),
                          fmad(ey.x, ex.y, -mul_legacy(ey.y, ex.x)));
        g = unit(scaled(g, mul_legacy(rsq_(dot_yxz(g, g)), beside.x != beside.y ? -1.0f : 1.0f)));
        float same = dot_yxz(g, s.n);
        same = mul_legacy(same, same);
        same = mul_legacy(saturate(fmad(-same, same, 1.0f)), fmad(0.005f, noise, 0.005f));
        start = fmad3(float3(same, same, same), g, start);
    }

    // The way to the sun, from the start to its end, on the screen.
    float far_by = mul_legacy(vmax(t, figure ? 0.4f : 2.5f), length_);
    if (full) far_by = vmin(figure ? 0.2f : 8.0f, far_by);
    else
    {
        if (fade > noise) flags &= ~0x10u;
        far_by = fmad(fmad(far_by, fmad(0.65f, fade, 1.0f), -8.0f), fade, 8.0f);
    }
    float3 stop = fsub3(start, scaled(to_sun, far_by));
    float4 c0 = cb4(contact, 496u), c1 = cb4(contact, 512u), c2 = cb4(contact, 528u), c3 = cb4(contact, 544u);
    float w1 = fadd(c3.w, dot_xyz(float3(c0.w, c1.w, c2.w), stop));
    float x1 = fmul(fadd(fadd(c3.x, dot_xyz(float3(c0.x, c1.x, c2.x), stop)), w1), 0.5f);
    float y1 = fmul(fadd(fsub(-c3.y, dot_xyz(float3(c0.y, c1.y, c2.y), stop)), w1), 0.5f);
    float z1 = fadd(c3.z, dot_xyz(float3(c0.z, c1.z, c2.z), stop));
    uint eye = list_word(1u, 0x100u);
    float2 e0 = cb2(eye, 360u), e1 = cb2(eye, 376u), e2 = cb2(eye, 392u), e3 = cb2(eye, 408u);
    float w0 = rcp_(fadd(e3.y, dot_xyz(float3(e0.y, e1.y, e2.y), start)));
    float z0 = fadd(e3.x, dot_xyz(float3(e0.x, e1.x, e2.x), start));
    w1 = rcp_(w1);

    Contact r;
    March m;
    m.thick = rcp_(figure ? 6.0f : 32.0f);
    m.grow = figure ? 1.15f : 1.25f;
    m.noise = noise;
    z1 = mul_legacy(z1, w1);
    m.by = scaled(float3(fmad(x1, w1, -on.x), fmad(y1, w1, -on.y), fmad(w0, -z0, z1)), m.thick);
    // It begins one pixel along it, or two.
    float2 pixels = float2(mul_legacy(size.x, m.by.x), mul_legacy(size.y, m.by.y));
    float skip = rsq_(fmad(pixels.x, pixels.x, mul_legacy(pixels.y, pixels.y)));
    m.at = fmad3(scaled(m.by, cb1(contact, 296u) != 0u ? 2.0f : 1.0f), float3(skip, skip, skip), float3(on, mul_legacy(z0, w0)));
    r.end = float2(mul_legacy(x1, w1), mul_legacy(y1, w1));
    m.range = range;
    m.near_strength = sqrt_(shade);
    m.near_range = range;
    m.strength = m.near_strength;
    if ((flags & 4u) != 0u)
    {
        m.near_range = near_range;
        m.strength = own_stencil ? 0.9f : asfloat(cb1(contact, 276u));
    }
    m.end = fadd(end, 1.0f);
    m.by_span = (flags & 0x200u) != 0u;
    m.span = 1.0f;
    if (m.by_span)
    {
        float over = fsub(z1, m.at.z);
        m.span = vmax(abs(over), fsub(m.at.z, over));
    }
    r.m = m;
    r.away = ndl < 0.0f ? 1.0f : 0.0f;
    r.thin = group != 3u && group != 4u && !figure ? asfloat(cb1(contact, 156u)) : 0.0125f;
    return r;
}

// ---------------------------------------------------------------------------------------------------

[numthreads(256, 1, 1)]
void main(uint3 group_id : SV_GroupID, uint gi : SV_GroupIndex)
{
    RWBuffer<uint> tiles = heap_rwbuffer(min(list_word(0u, 0x780u), NULL_SLOT));
    uint first = raw1(raw_view(1u, 0x20u), (cb1(list_word(1u, 0xc0u), 0u) & 31u) << 3u);
    uint tile = tiles[min(first + group_id.x + ud[1].w, MAX_INDEX)];
    uint2 corner = uint2(tile & 255u, (tile >> 8u) & 255u);
    uint2 at = corner * 16u + uint2(gi & 15u, gi >> 4u);
    Raw camera = raw_view(1u, 0x80u);
    float4 size = asfloat(raw4(camera, 68u));       // width, height, 1 / width, 1 / height
    uint contact = list_word(1u, 0x120u);
    uint flags = cb1(contact, 252u);
    bool probing = (flags & 0x20u) != 0u;
    if (probing)
    {
        if (gi < 8u) probe_hits[gi] = 0u;
        GroupMemoryBarrierWithGroupSync();
    }

    float light = 0.0f, passed = 1.0f, depth_here = 0.0f;
    float3 colour = float3(0.0f, 0.0f, 0.0f);
    bool inside = size.x > float(at.x) && size.y > float(at.y);
    bool lit = false, soft = false, marches = false, open_kind = false;
    Contact way = (Contact)0;
    uint stencil = inside ? asuint(tex(0x320u).Load(int3(at, 0)).y) : 7u;
    if ((stencil & 7u) != 7u)
    {
        uint kind = byte_of(tex(0x3c0u).Load(int3(at, 0)).w) & 31u;
        float4 bytes = tex(0x560u).Load(int3(at, 0));
        Raw view = raw_view(0u, 0x140u);
        float own = asfloat(raw1(view, 308u));
        Surface s = material(at, size.x, kind, bytes, own);
        float3 to_sun = asfloat(raw3(raw_view(1u, 0u), 272u));
        open_kind = (s.flags & 0x490u) != 0u;
        lit = open_kind || fadd(0.01f, fmad(-s.n.z, to_sun.z, fmad(s.n.x, -to_sun.x, -mul_legacy(to_sun.y, s.n.y)))) >= 0.0f;
        if (lit)
        {
            // The way from the eye through the pixel, and the point.
            float2 on = float2(mul_legacy(size.z, fadd(0.5f, float(at.x))), mul_legacy(size.w, fadd(0.5f, float(at.y))));
            float4 rx = cb4(contact, 0u), ry = cb4(contact, 16u), eye = cb4(contact, 48u);
            float2 shift = cb2(contact, 64u);
            float vx = mul_legacy(rx.w, fadd(shift.x, fmad(on.x, 2.0f, -1.0f)));
            float vy = mul_legacy(ry.w, fadd(shift.y, fmad(on.y, -2.0f, 1.0f)));
            float3 d = fsub3(fmad3(ry.xyz, float3(vy, vy, vy), scaled(rx.xyz, vx)), cb3(contact, 32u));
            float2 lens = asfloat(raw2(camera, 8u));
            lens.y = fadd(lens.y, 1.0f);
            depth_here = mul_legacy(lens.x, rcp_(fsub(lens.y, abs(tex(0x540u).Load(int3(at, 0)).x))));
            float t = depth_here;
            if (s.own_depth) t = mul_legacy(lens.x, rcp_(fsub(lens.y, tex(0x4a0u).Load(int3(at, 0)).x)));
            float3 p = fmad3(float3(t, t, t), d, eye.xyz);
            uint sun = list_word(1u, 0xe0u);

            // What the clouds leave of the light.
            uint tile_flags = tile >> 16u;
            float cloud = 1.0f;
            if ((tile_flags & 8u) != 0u)
            {
                float2 share = asfloat(raw2(raw_view(0u, 0x120u), 580u));
                float2 uv = float2(row(cb4(sun, 528u), p), row(cb4(sun, 544u), p));
                float height = row(cb4(sun, 560u), p);
                float2 side = abs(fmad2(uv, float2(2.0f, 2.0f), float2(-1.0f, -1.0f)));
                float3 c = float3(0.0f, 0.0f, 0.0f);
                float edge = 1.0f;
                if (side.x <= 1.0f && side.y <= 1.0f)
                {
                    c = tex(0x4e0u).SampleLevel(clamp_linear, uv, 1.0f).xyz;
                    edge = saturate(mul_legacy(10.0f, fadd(-0.9f, vmax(side.x, side.y))));
                }
                cloud = saturate(fadd(exp2_(mul_legacy(-1.442695f, vmin(c.z, max_zero(fmad(c.y, height, -c.x))))), share.y));
                cloud = fmad(fsub(share.x, cloud), edge, cloud);
            }

            uint frame_number = raw1(view, 1520u);
            float noise = heap_texture_array(min(list_word(0u, 0x5e0u), NULL_SLOT)).Load(int4(at & 63u, 0, 0)).x;
            noise = fract_(fmad(0.618034f, float(frame_number & 63u), noise));

            // Two bits of the record of what lies here: light only from the side, and a wrapped edge.
            bool from_side = false, wrapped = false;
            if ((stencil & 7u) == 0u && s.layer > 0.0f)
            {
                Raw things = raw_view(0u, 0x260u), kinds = raw_view(0u, 0x60u);
                uint thing = byte_of(bytes.z) | (byte_of(bytes.w) << 8u);
                uint k = heap_bab(things.slot).Load(raw_at(things, thing * 48u + 12u)) >> 16u;
                uint word = heap_bab(kinds.slot).Load(raw_at(kinds, k * 32u + 24u));
                from_side = (word & 0x100000u) != 0u;
                wrapped = (word & 0x300000u) == 0x200000u;
            }

            float ndl = dot_yxz(to_sun, s.n);
            float past = 0.0f;
            colour = float3(1.0f, 1.0f, 1.0f);
            if (cb1(sun, 60u) != 0u)
            {
                Sun r = cascades(at, size.x, s, kind, stencil, wrapped, d, t, p, own, noise, ndl, cloud, contact, sun, view);
                light = r.light;
                colour = r.colour;
                past = r.past;
                soft = r.soft;
            }
            if (from_side)
            {
                float k = saturate(mul_legacy(5.0f, ndl));
                light = mul_legacy(saturate(fmad(-mul_legacy(k, k), fadd(fmul(-2.0f, k), 3.0f), 1.0f)), light);
            }
            if (light > 0.0001f) light = mul_legacy(light, cloud);
            if (light > 0.0001f && (tile_flags & 0x2004u) != 0u)
                light = mul_legacy(half_mask(at, t, fsub(1.0f, past), (cb1(contact, 280u) & 2u) != 0u, frame_number, view), light);
            marches = light > 0.0001f;
            if (marches)
                way = contact_way(at, size, s, stencil, scaled(d, depth_here), depth_here, on, past, noise, to_sun, ndl, eye.w, lens,
                                  camera, contact, flags);
        }
    }

    // The contact march. Outside the probing form no lane waits for another.
    Texture2D<float4> depths = heap_texture(min(cb1(list_word(0u, 0x880u), 536u) & 0x7ffffffu, TITLE_SLOTS_END));
    if (marches) passed = march_four(way.m, depths, passed, false);
    bool goes_on = marches;
    if (probing)
    {
        uint word = (open_kind ? 4u : 0u) + (gi >> 6u);
        // Between where the four steps ended and the way's end.
        float2 there = way.m.at.xy;
        float2 between = fmad2(fsub2(way.end, there), float2(way.m.noise, way.m.noise), there);
        if (marches && tex(0x540u).SampleLevel(border_point, between, 0.0f).x < 0.0f)
        {
            uint was;
            InterlockedOr(probe_hits[word], 1u, was);
        }
        GroupMemoryBarrierWithGroupSync();
        goes_on = marches && probe_hits[word] != 0u;
    }
    if (goes_on)
    {
        // From here on only the near surfaces shade, unless bit 4 is clear.
        if (probing || (flags & 0x10u) != 0u) way.m.strength = 0.0f;
        if (passed != 0.0f) passed = march_four(way.m, depths, passed, false);
        if (passed != 0.0f) passed = march_four(way.m, depths, passed, !probing);
    }
    if (marches)
    {
        float least = fmad(fadd(-1.0f, passed), way.away, 1.0f);
        light = mul_legacy(saturate(fmad(fsub(passed, least), saturate(mul_legacy(way.thin, depth_here)), least)), light);
    }

    if (lit)
    {
        // The least light and colour the settings leave.
        float least = asfloat(cb1(contact, 88u));
        light = fmad(least, fsub(1.0f, light), light);
        colour = fmad3(float3(least, least, least), fsub3(float3(1.0f, 1.0f, 1.0f), colour), colour);
    }
    if (inside)
    {
        float root = sqrt_(light);
        rwtex(0x7e0u)[at] = float4(root, root, root, root);
        rwtex(0x7c0u)[at] = float4(colour, colour.x);
    }

    // The tile's word past twice the tiles of the target gets bit 14, once a host wave.
    if (WaveActiveAnyTrue(soft) && WaveIsFirstLane())
    {
        uint nx = (uint(size.x) + 15u) >> 4u, ny = (uint(size.y) + 15u) >> 4u;
        uint was;
        InterlockedOr(tiles[min(nx * corner.y + corner.x + ((ny * nx) << 1u), MAX_INDEX)], 0x4000u, was);
    }
}
