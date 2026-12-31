// What the G-buffer pixel programs of solid things share: the targets, the rain on a pixel, the look through it, the
// occlusion's curve and the packed normal. USER_ZERO is 17 for all of them.
#define USER_ZERO 17
#include "gbuffer_common.hlsli"

SamplerComparisonState s0 : register(s0, space0);
SamplerState           s1 : register(s1, space0);

struct PSOutput
{
    float4 rt0 : SV_Target0;   // diffuse, material class
    float4 rt1 : SV_Target1;   // smoothness, octahedral normal in 2 x 12 bits
    float4 rt2 : SV_Target2;   // reflectance, the material's number or glow
    float4 rt3 : SV_Target3;   // occlusion, wetness, two bytes of the object
    float2 rt4 : SV_Target4;   // motion
};

static const float BYTE = 0.00392156886f;

// 1 / d, infinity without its sign.
float open_rcp(float d)
{
    const float r = rcp(d);
    return isinf(r) ? abs(r) : r;
}

// The console's sine and cosine take turns.
float turns(float x)
{
    return (x - round(x)) * 6.28318548f;
}

float3 along(float3 v)
{
    return v * direction_scale(mad(v.z, v.z, mad(v.x, v.x, v.y * v.y)));
}

// A raw buffer view of a table, by its place there.
struct Raw
{
    uint slot, base;

    ByteAddressBuffer buffer() { return ResourceDescriptorHeap[slot]; }
    uint at(uint off) { return raw_off(base, off); }
    uint fixed(uint off) { return fixed_off(base, off); }
};

Raw raw_of(uint table_base, uint byte_off)
{
    const uint w = table_word(table_base, byte_off);
    const bool hi = (w >> 31u) != 0u;
    Raw r;
    r.slot = min(hi ? HEAP_VIEW_SLOT : w, NULL_VIEW_SLOT);
    r.base = select(hi, w << 4u, t_shifts.Load(min(w, SHIFT_MAX_SLOT) << 2u));
    return r;
}

// The object fades in and out by single pixels: `share` of them are there, or, by the draw's word, all but that share.
bool there(uint draw_table, uint frame_index, float2 pixel, float share)
{
    const Raw draw = raw_of(draw_table, 0u);
    const float part = draw.buffer().Load(draw.fixed(32u)) != 0u ? 1.0f - share : share;
    return !(frame_noise(frame_index, pixel) > part);
}

// The camera's view: from it the look through a pixel, as long as it is deep.
struct Look
{
    float3 ray;
    float2 size;       // the picture's, in pixels
    float3 to_camera;
};

Look look_through(uint table_base, uint byte_off, float4 pos)
{
    uint viewBase;
    ByteAddressBuffer viewBuf = open_raw(table_base, byte_off, viewBase);
    const float4 v16 = asfloat(viewBuf.Load4(fixed_off(viewBase, 16u)));
    const float4 v32 = asfloat(viewBuf.Load4(fixed_off(viewBase, 32u)));
    const float  v48 = asfloat(viewBuf.Load(fixed_off(viewBase, 48u)));
    const float4 size = asfloat(viewBuf.Load4(fixed_off(viewBase, 68u)));   // the picture's size, 1 / size
    const float px = mad(pos.x + pos.x, size.z, -1.0f);
    const float py = mad(-(pos.y + pos.y), size.w, 1.0f);
    Look look;
    look.ray = float3(mad(v16.x, px, mad(py, v16.y, v16.z)), mad(v16.w, px, mad(py, v32.x, v32.y)),
        mad(v32.z, px, mad(py, v32.w, v48))) * pos.w;
    look.size = size.xy;
    look.to_camera = -along(look.ray);
    return look;
}

// The rain on a pixel, 0 to 1: the puddles' picture between two limits, times how open the place is to the sky.
float rain(uint tabA, float3 camera, ByteAddressBuffer rainBuf, uint rainBase, float3 place, float2 ray, uint levels, uint limits)
{
    const float3 rel = place - camera;
    const uint2 mode = rainBuf.Load2(fixed_off(rainBase, 532u));   // +536 the puddles' scale

    float open;
    [branch]
    if ((mode.x & 1u) != 0u)
    {
        const float4 scale = asfloat(rainBuf.Load4(fixed_off(rainBase, 172u)));
        const float2 shift = asfloat(rainBuf.Load2(fixed_off(rainBase, 188u)));
        const uint2 halves = rainBuf.Load2(fixed_off(rainBase, 468u));
        const float2 uv = float2(mad(scale.x, rel.x, scale.w), mad(scale.y, rel.y, shift.x));
        Texture2D<float4> heightTex = ResourceDescriptorHeap[view_slot(tabA, 5184u)];
        const float under = saturate(mad(scale.z, rel.z, shift.y)) - heightTex.Sample(s1, uv).x;
        const float far = half_hi(halves.y);
        const float depth = saturate(open_rcp(half_lo(halves.y) - far) * (under - far));
        const float least = half_lo(levels);
        open = saturate(open_rcp(half_lo(halves.x) - least) * (exp2((-1.44269502f * depth) * half_hi(halves.x)) - least));
    }
    else
    {
        const float3 scale = asfloat(rainBuf.Load3(fixed_off(rainBase, 148u)));
        const float3 shift = asfloat(rainBuf.Load3(fixed_off(rainBase, 160u)));
        const float3 at = mad(scale, rel, shift);
        Texture2D<float4> shadowTex = ResourceDescriptorHeap[view_slot(tabA, 5216u)];
        open = shadowTex.SampleCmpLevelZero(s0, at.xy, saturate(at.z));
    }

    Texture2D<float4> puddleTex = ResourceDescriptorHeap[view_slot(tabA, 3136u)];
    SamplerState samp66 = SamplerDescriptorHeap[66];
    const float puddle = puddleTex.SampleLevel(samp66, mad(asfloat(mode.y), ray - camera.xy, 0.5f), 0.0f).x;
    const float low = half_lo(limits);
    return max(min(puddle, low), min(max(puddle, low), half_hi(limits))) * open;
}

// How wet the rain makes a pixel. Nothing of it is worked out on an object that takes none (its word 0 above 0) and in
// dry weather (both limits of the puddles 0: the rain is a product with a number between them).
float rain_on(uint tabA, uint tabB, uint camera_off, uint object_word, float3 place, float2 ray, float up_z)
{
    const Raw weather = raw_of(tabA, 1600u);
    ByteAddressBuffer rainBuf = weather.buffer();
    const uint levels = rainBuf.Load(weather.fixed(504u));
    const uint limits = rainBuf.Load(weather.fixed(548u));
    float wet = 0.0f;
    [branch]
    if (asfloat(object_word) <= 0.0f && (limits & 0x7fff7fffu) != 0u)
    {
        uint cameraBase;
        ByteAddressBuffer cameraCb = open_cbv(tabB, camera_off, cameraBase);
        const float3 camera = asfloat(cameraCb.Load3(fixed_off(cameraBase, 192u)));
        const float up = saturate(1.53846157f * (up_z - asfloat(rainBuf.Load(weather.fixed(232u)))));
        wet = (rain(tabA, camera, rainBuf, weather.base, place, ray, levels, limits) * up) * (0.503921568f - half_hi(levels));
    }
    return wet;
}

// A material's own wetness counts where the rain leaves it dry.
float wetness_of(float wet, float own)
{
    return clamp(mad(-saturate(1.0f - 10.0f * wet), own, wet), -1.0f, 1.0f);
}

// Smoother toward the edge of what the camera sees: by `more` of what it is at the edge itself.
float toward_edge(float3 normal, float3 to_camera, float value, float more)
{
    const float grazing  = saturate(1.0f - mad(normal.z, to_camera.z, mad(normal.x, to_camera.x, normal.y * to_camera.y)));
    const float grazing2 = grazing * grazing;
    const float grazing4 = grazing2 * grazing2;
    const float grazing10 = (grazing4 * grazing4) * grazing2;
    return grazing10 * mad(more + 1.0f, value, -value) + value;
}

// Changed by the spread of the normals over the quad, where the material asks for it.
float with_spread(ByteAddressBuffer frameBuf, uint frameBase, float3 normal, float value, float scale)
{
    [branch]
    if (!(scale <= 0.0f))
    {
        const float3 dx = ddx_coarse(normal), dy = ddy_coarse(normal);
        const float spread = mad(dy.z, dy.z, mad(dy.x, dy.x, dy.y * dy.y)) + mad(dx.z, dx.z, mad(dx.x, dx.x, dx.y * dx.y));
        const float frameScale = asfloat(frameBuf.Load(fixed_off(frameBase, 1568u))) + 1.0f;
        value = saturate(sqrt(min(0.180000007f, ((scale * 0.15915494f) * spread) * frameScale)) + value);
    }
    return value;
}

// How much occlusion counts at this depth, along a curve the frame gives; and written with its sign, the root of it,
// more where the surface turns from the camera.
float occlusion_here(ByteAddressBuffer frameBuf, uint frameBase, float depth, float amount, float3 N, float3 to_camera)
{
    const float4 f304 = asfloat(frameBuf.Load4(fixed_off(frameBase, 304u)));
    const float2 f320 = asfloat(frameBuf.Load2(fixed_off(frameBase, 320u)));
    const float away = saturate(open_rcp(f304.w - f304.z) * (depth - f304.z));
    const float bend0 = 1.0f - sqrt(abs(f320.x));
    const float left = f320.y - away;   // (0 at the curve's middle, where the bend is 0 however steep the curve)
    const float bend = left == 0.0f ? 0.0f : left * (f320.x > 0.0f ? rcp(bend0) : bend0);
    float curve;
    if (f320.y > away)
        curve = (f320.y * away) * rcp(bend + away);
    else
        curve = mad((1.0f - f320.y) * (away - 1.0f), rcp((1.00000095f - away) - bend), 1.0f);
    const float occlusion = mad(f304.y - f304.x, saturate(curve), f304.x) * amount;
    const float facing = max(0.17364f, mad(N.z, to_camera.z, mad(N.x, to_camera.x, N.y * to_camera.y)));
    const float signedOcclusion = occlusion == 0.0f ? 0.0f : occlusion * rcp((2.87952089f * facing) * f304.y);
    const float root = sqrt(abs(signedOcclusion));
    return saturate(mad(asfloat(asuint(root) | (asuint(signedOcclusion) & 0x80000000u)), 0.5f, 0.5f));
}

// The normal's place on an octahedron, two numbers of 12 bits in three bytes.
float3 packed_normal(float3 normal)
{
    const float length1 = (abs(normal.y) + abs(normal.x)) + abs(normal.z);
    const float inverse1 = length1 == 0.0f ? 0.0f : rcp(length1);
    const float below = saturate(normal.z * -inverse1);
    const float2 octahedral = mad(normal.xy, inverse1, select(normal.xy * inverse1 >= 0.0f, below, -below));
    const uint2 oct12 = uint2(mad(2047.5f, octahedral, 2047.5f));
    const uint packed = oct12.x | (oct12.y << 12u);
    return float3(float(packed & 255u), float((packed >> 8u) & 255u), float((packed >> 16u) & 255u)) * BYTE;
}

// Metal takes its reflectance from the colour, the rest from the material, more on a bright colour; written as a root.
float3 reflectance_of(ByteAddressBuffer frameBuf, uint frameBase, float3 colour, float metal, float reflect0)
{
    const float2 bright = asfloat(frameBuf.Load2(fixed_off(frameBase, 1728u)));
    const float most = max(max(colour.r, colour.g), colour.b);
    const float lit = saturate(open_rcp(bright.y - bright.x) * (most - bright.x));
    const float3 reflectance = mad(metal, -mad(-lit, reflect0, colour), mad(-lit, reflect0, 1.0f));
    // (max: a colour above 1 has no root and is written as 0)
    return sqrt(max(1.0f - sqrt(reflectance), 0.0f));
}

// A colour as pictures store it, as light.
float3 light_of(float3 c)
{
    return select(c > 0.0404499993f, exp2(2.4000001f * log2(0.947867334f * (c + 0.0549999997f))), 0.0773993805f * c);
}

// Two bytes of the object.
float2 two_bytes(uint w)
{
    return float2(float(w & 255u), float((w >> 8u) & 255u)) * BYTE;
}

float2 motion_of(float4 last, float2 pixel, float2 size)
{
    return motion_out((last.xy * rcp(last.w) - pixel) + size * 0.5f);
}
