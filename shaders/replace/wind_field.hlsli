// The wind of the scene as the programs of growing things feel it, with the pictures and buffers they read it from.
// Included after mesh_views.hlsli and `SamplerState s_gather : register(s0)`.
//
// It is A 0x380: 680 bytes for now, as many behind them for the last frame (`frame`: 0 or LAST_FRAME).

static const uint LAST_FRAME = 680u;      // where the last frame's wind begins
static const float LEAST = 0.001f;        // the squared length under which a wind has no direction

// The samplers, by their place in the program's list.
static const uint BORDERED = 0u, EVEN = 1u, AROUND = 2u, NOISE = 3u;
SamplerState sampler_of(uint i)
{
    SamplerState s = SamplerDescriptorHeap[64u + i];
    return s;
}

// The pictures table A names, by the byte of their entry; one by its number; and one line that table B names.
float4 seen(uint table, uint byte, uint how, float2 uv)
{
    Texture2D<float4> t = ResourceDescriptorHeap[table_word(table, byte)];
    return t.SampleLevel(sampler_of(how), uv, 0.0f);
}
float4 felt(uint table, uint byte, float3 uvw)
{
    Texture3D<float4> t = ResourceDescriptorHeap[table_word(table, byte)];
    return t.SampleLevel(sampler_of(BORDERED), uvw, 0.0f);
}
float4 numbered(uint number, uint how, float2 uv, float level)
{
    Texture2D<float4> t = ResourceDescriptorHeap[number & 0x07ffffffu];
    return t.SampleLevel(sampler_of(how), uv, level);
}

// A buffer's bytes behind its view, at places fixed or counted from a few bits; `word_at` for any other.
struct Bytes
{
    ByteAddressBuffer b;
    View v;

    uint word(uint at) { return b.Load(v.fixed(at)); }
    uint word_at(uint at) { return b.Load(v.at(at)); }
    float one(uint at) { return b.Load<float>(v.fixed(at)); }
    float2 two(uint at) { return b.Load<float2>(v.fixed(at)); }
    float3 three(uint at) { return b.Load<float3>(v.fixed(at)); }
    float4 four(uint at) { return b.Load<float4>(v.fixed(at)); }
};
Bytes bytes_of(View v)
{
    Bytes r;
    r.b = v.buffer();
    r.v = v;
    return r;
}
Bytes bytes_at(uint table, uint byte) { return bytes_of(raw_view(table_word(table, byte))); }

// How far `v` is from one to the other, 0 to 1.
float share_of(float v, float from, float to) { return saturate((v - from) * rcp(to - from)); }

// ---- The wind ----

// The gusts: patterns drawn over the ground, the strongest of them each way.
float3 gusts_at(uint table, Bytes wind, uint frame, float3 p)
{
    const uint count = wind.word(frame + 0x11cu);
    float3 most = 0.0f, main_way = 0.0f;
    [branch]
    if (count != 0u)
    {
        const float3 at = wind.three(frame + 0xc8u);
        const float3 strength = wind.three(frame + 0xd4u) * seen(table, ENTRY(0x16e0u, 0xea0u), AROUND, (p.xy - at.xy) * at.z).xyz;
        const float4 map = wind.four(frame + 0xb8u);   // its place and scale, how far it moves the patterns
        const float3 way = seen(table, ENTRY(0x1320u, 0xc20u), AROUND, (p.xy - map.xy) * map.z).xyz;
        const float d = mad(way.z, way.z, mad(way.x, way.x, way.y * way.y));
        const float3 each = strength * select(d > LEAST, way * rsqrt(d), 0.0f);
        const float3 q = p + float3(map.w * mad(way.xy, 2.0f, -1.0f), 0.0f);
        const Bytes patterns = bytes_at(table, frame != 0u ? 0x7c0u : ENTRY(0x400u, 0x280u));
        Texture2D<float4> drawn = ResourceDescriptorHeap[table_word(table, ENTRY(0x16a0u, 0xe60u))];
        const SamplerState around = sampler_of(AROUND);
        for (uint i = 0u; i < count; ++i)
        {
            const uint rec = i * 60u;
            const float3 place = patterns.three(rec), across = patterns.three(rec + 12u);
            const float3 blows = patterns.three(rec + 24u), along = patterns.three(rec + 36u);
            const float2 scale = patterns.two(rec + 52u);   // of the picture, of the strength
            const float3 d = q - place;
            const float2 uv = float2(dot(along, d), -dot(across, d)) * scale.x;
            most = max(most, scale.y * each * drawn.SampleLevel(around, uv, 0.0f).xyz);
            main_way = select(abs(blows) > abs(main_way), blows, main_way);
        }
    }
    return (most.x + most.y + most.z) * main_way;
}

// The wind next to the ground: it goes along the ground, and takes the eddies with it that lie about.
float3 along_ground(uint table, Bytes wind, uint frame, float3 p, float3 steady)
{
    const float3 map = wind.three(frame + 0xecu);          // the heights' picture: where, the lowest
    const float3 scale = wind.three(frame + 0x100u);       // of the heights, of the place in the picture
    const float3 slope = wind.three(frame + 0x10cu);
    Texture2D<float4> heights = ResourceDescriptorHeap[table_word(table, ENTRY(0x1260u, 0xbc0u))];
    uint2 size;
    heights.GetDimensions(size.x, size.y);
    const float2 uv = float2(scale.y * (p.x - map.x), mad(-(p.y - map.y), scale.z, 1.0f));
    const float4 h = heights.GatherRed(s_gather, uv);
    const float2 part = frac(mad(float2(size), uv, -0.5f));
    const float low = h.z - h.w, side = h.x - h.w, high = h.y - h.x;
    const float before = mad(low, part.x, h.w);
    const float ground = mad(scale.x, mad(mad(high, part.x, h.x) - before, part.y, before), map.z);
    const float2 rise = 2.0f * slope.xy;
    const float3 n = unit(float3(rise.y * (slope.z * mad(high - low, part.y, low)), -rise.x * (slope.z * mad(high - low, part.x, side)), -(rise.y * rise.x)));

    // (the last frame's eddies lie behind those of now, as many)
    const uint first = frame != 0u ? wind.word(frame) : 0u, last = frame != 0u ? first << 1u : wind.word(0u);
    const Bytes eddies = bytes_at(table, ENTRY(0xa60u, 0x6e0u));
    float3 v = 0.0f;
    for (uint i = first; i < last; ++i)
    {
        const uint rec = i * 144u;
        const float4 rate = eddies.four(rec + 0x80u);   // how much, how it blurs with the height, its kind, its picture
        const uint kind = asuint(rate.z);
        const float2 wide = eddies.two(rec + 24u);
        const float3 d = p - eddies.three(rec);
        const float3 t = numbered(asuint(rate.w), BORDERED, float2(wide.x * d.x, mad(-d.y, wide.y, 1.0f)), rate.y * d.z).xyz;
        float3 e = mad(saturate((t - eddies.three(rec + 0x40u)) * eddies.three(rec + 0x50u)), eddies.three(rec + 0x70u), eddies.three(rec + 0x60u));
        if (kind == 1u || kind == 2u)   // (a direction along the ground; one in space)
        {
            const float s = mad(select(kind == 2u, e.z * e.z, 0.0f), 1.0f, mad(e.x, e.x, e.y * e.y)), k = select(s > 0.0001f, rsqrt(s), 0.0f);
            e = float3(e.xy * k, kind == 2u ? e.z * k : e.z);
        }
        const float4 much = eddies.four(rec + 36u);     // below its middle, above it, upright; how far down it reaches
        const float4 ends = eddies.four(rec + 52u);     // one over its lower edge, where it ends above, one over that edge
        const float over = saturate((p.z - ground - ends.y) * ends.z), under = saturate((much.w + (ground - p.z)) * ends.x);
        e *= float3((over > 0.0f ? much.y * over : much.x * under).xx, much.z * (1.0f - max(over, under)));
        v += e * (over < 1.0f ? rate.x : 0.0f);
    }
    v += steady;

    const float3 flat_ = mad(n, -dot(n, v), v);
    const float s = dot(flat_, flat_);
    const float3 slid = select(s > LEAST, flat_ * rsqrt(s) * sqrt(dot(v, v)), 0.0f);
    const float3 close = wind.three(frame + 0xe0u);       // how near to the ground, one over the edge of it, how much
    return mad(close.z * saturate((close.x + (ground - p.z)) * close.y), slid - v, v);
}

// A box of air that has a picture of its wind.
struct Air
{
    float3 uvw;
    float out_;       // how far from its middle: 0.5 is its side
};
Air air_at(Bytes wind, uint at, float3 p)
{
    const float3 low = wind.three(at);
    const float3 scale = wind.three(at + 36u);
    const float size = wind.one(at + 52u);
    Air a;
    a.uvw = (p - low) * scale * size;
    const float3 off = abs(mad((p - low) * scale, size, -0.5f));
    a.out_ = max(max(off.x, off.y), off.z);
    return a;
}

// The wind at a place: the box about the camera, with the big things' wake in it, then the wide box, then the ground's.
float3 wind_at(uint table, Bytes wind, uint frame, float wake_much, float3 p)
{
    const uint flags = wind.word(frame + 0x8cu);
    const float much = wind.one(frame + 0x5cu) * wake_much;
    const float3 steady_way = wind.three(frame + 0xa0u);
    const float3 by_height = wind.three(frame + 0xacu);
    const float3 steady = steady_way * mad(by_height.z - by_height.y, saturate(by_height.x * p.z), by_height.y);

    float3 v = 0.0f;
    float wake = 0.0f, inside = 0.0f;
    const bool other = (flags & 4u) != 0u;
    const Air near_ = air_at(wind, frame + (other ? 0x1e8u : 0x128u), p);
    [branch]
    if (near_.out_ <= 0.5f)
    {
        inside = saturate((near_.out_ - 0.5f) * (other ? -10.0f : -5.0f));
        const float4 t = felt(table, other ? (frame != 0u ? 0xfa0u : ENTRY(0x1700u, 0xec0u)) : (frame != 0u ? 0x10e0u : ENTRY(0xf60u, 0x9c0u)), near_.uvw);
        v = t.xyz;
        [branch]
        if (other)
        {
            wake = saturate(t.w * much);
        }
        else if (much > 0.0f && (flags & 2u) != 0u)
        {
            const float there = felt(table, ENTRY(0xd80u, 0x8e0u), near_.uvw).x;
            const float bend = clamp(mad(-sqrt(dot(v, v)), rcp(wind.one(frame + 0x174u)), 2.0f - wind.one(frame + 0x60u)), 0.001f, 1.0f);
            wake = saturate((1.0f - exp2(log2(1.0f - there) * rcp(bend))) * much);
        }
    }
    [branch]
    if (wake > 0.0f)
    {
        const float3 t = felt(table, frame != 0u ? 0x1600u : ENTRY(0x14c0u, 0xd20u), air_at(wind, frame + 0x248u, p).uvw).xyz;
        v = mad(mad(t, wind.one(frame + 0x124u), -v), wake, v);
        inside = 1.0f;
    }
    [branch]
    if (inside < 1.0f)
    {
        const Air wide = air_at(wind, frame + 0x188u, p);
        [branch]
        if (wide.out_ <= 0.5f)
        {
            const float3 t = felt(table, frame != 0u ? 0xc20u : ENTRY(0x1360u, 0xc40u), wide.uvw).xyz;
            const float3 beyond = (t - steady) * wind.one(frame + 0x120u);
            v = mad(v - steady - beyond, inside, steady + beyond);
            inside = saturate((wide.out_ - 0.5f) * -10.0f);
        }
    }
    [branch]
    if (wake == 0.0f)
    {
        v += gusts_at(table, wind, frame, p);
        [branch]
        if (inside < 1.0f)
        {
            const float3 low = along_ground(table, wind, frame, p, steady);
            v = mad(v - low, inside, low);
        }
    }
    return v * wind.one(frame + 0x118u);
}

// ---- Chance ----

uint low24(uint v) { return v & 0xffffffu; }
