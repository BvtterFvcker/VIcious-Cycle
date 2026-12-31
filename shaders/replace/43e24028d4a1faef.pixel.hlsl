// 43e24028d4a1faef, pixel: the props' G-buffer pixels (PS_DeferredTextured with wear, dirt, detail and paint).
//
// User data: ud[2].x table A, .y table B, .z table C (the material's constants), ud[3].z the material's offset in
// the table of texture numbers.
//
// What it leaves out that the console works out and does not use, by tests a whole draw shares:
// - the rain (the puddle picture, the rain's height or shadow picture, the camera's place and their constants) on an
//   object that takes none (object word 0 above 0) and in dry weather (both limits of the puddles 0: the rain is
//   a product with a number between them);
// - the detail picture's turn where the material has no detail picture.
#define USER_ZERO 17
#include "gbuffer_common.hlsli"

SamplerComparisonState s0 : register(s0, space0);
SamplerState           s1 : register(s1, space0);

struct PSInput
{
    noperspective float4 pos  : SV_Position;
    linear float4        col1 : COLOR1;
    linear float2        tc0  : TEXCOORD0;    // texture coordinates
    linear float         tc9  : TEXCOORD9;    // the detail picture's scale
    linear float3        tc1  : TEXCOORD1;    // normal
    linear float4        tc4  : TEXCOORD4;    // tangent, the bitangent's sign
    linear float3        tc3  : TEXCOORD3;    // place
    linear float4        tc10 : TEXCOORD10;   // last frame's place
};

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
    return select(isinf(r), abs(r), r);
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

// The rain on a pixel, 0 to 1: the puddles' picture between two limits, times how open the place is to the sky.
float rain(uint tabA, uint tabB, ByteAddressBuffer rainBuf, uint rainBase, float3 place, float2 ray, uint levels, uint limits)
{
    uint cameraBase;
    ByteAddressBuffer cameraCb = open_cbv(tabB, 160u, cameraBase);
    const float3 camera = asfloat(cameraCb.Load3(fixed_off(cameraBase, 192u)));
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

PSOutput main(PSInput input)
{
    const uint4 tables = user_row(2u);
    const uint tabA = tables.x;
    const uint tabB = tables.y;
    const uint tabC = tables.z;
    const uint matOff = user_row(3u).z;

    uint texBase;
    ByteAddressBuffer texBuf = open_raw(tabA, 2752u, texBase);
    const uint4 tex0 = min(texBuf.Load4(raw_off(texBase, matOff)) & 0x07ffffffu, VIEW_TITLE_LIMIT);         // albedo, mask, -, detail
    const uint2 tex1 = min(texBuf.Load2(raw_off(texBase, matOff + 16u)) & 0x07ffffffu, VIEW_TITLE_LIMIT);   // shine, normal
    Texture2D<float4> albedoTex = ResourceDescriptorHeap[tex0.x];
    Texture2D<float4> maskTex   = ResourceDescriptorHeap[tex0.y];
    Texture2D<float4> shineTex  = ResourceDescriptorHeap[tex1.x];
    Texture2D<float4> normalTex = ResourceDescriptorHeap[tex1.y];
    SamplerState samp66 = SamplerDescriptorHeap[66];
    SamplerState samp67 = SamplerDescriptorHeap[67];
    SamplerState samp75 = SamplerDescriptorHeap[75];
    SamplerState samp82 = SamplerDescriptorHeap[82];
    const float4 mask       = maskTex.Sample(samp67, input.tc0);
    const float2 shine      = shineTex.Sample(samp67, input.tc0).xy;
    const float3 albedo     = albedoTex.Sample(samp82, input.tc0).rgb;
    const float2 normalPair = normalTex.Sample(samp75, input.tc0).xy;

    // The material's constants, by their offsets.
    uint matBase;
    ByteAddressBuffer matCb = open_cbv(tabC, 0u, matBase);
    const float4 m12  = asfloat(matCb.Load4(fixed_off(matBase, 12u)));
    const float4 m28  = asfloat(matCb.Load4(fixed_off(matBase, 28u)));
    const float4 m152 = asfloat(matCb.Load4(fixed_off(matBase, 152u)));
    const float4 m168 = asfloat(matCb.Load4(fixed_off(matBase, 168u)));
    const float4 m184 = asfloat(matCb.Load4(fixed_off(matBase, 184u)));
    const float4 m200 = asfloat(matCb.Load4(fixed_off(matBase, 200u)));

    // The detail picture: a height about 0.5 and a slope.
    float detailHeight = 0.5f;
    float2 detailSlope = 0.0f;
    [branch]
    if (!(m184.x == 24.0f && m184.y == 24.0f))
    {
        const float strength = m184.z < 0.0f ? mask.x : (m184.z - mask.x) + mask.x;
        float slice = m184.w;
        if (slice < 0.0f)
        {
            const uint3 picks = matCb.Load3(fixed_off(matBase, 240u));
            const uint3 pick = (picks >> (uint(16.0f * mask.y) << 1u)) & 3u;
            slice = float(pick.x | (pick.y << 2u) | (pick.z << 4u));
        }
        slice = trunc(slice);
        float2 uv = input.tc0;
        if (asuint(m200.y) != 0u)
        {
            float s, c;
            sincos(turns(mad(0.00277777761f, m200.y, -trunc(0.00277777761f * m200.y))), s, c);
            uv = float2(mad(c, input.tc0.x, -(s * input.tc0.y)), mad(c, input.tc0.y, s * input.tc0.x));
        }
        uv = (m184.xy * input.tc9) * uv;

        Texture2DArray<float4> detailTex = ResourceDescriptorHeap[tex0.w];
        float3 detail;
        [branch]
        if (m200.x != 0.0f)
        {
            // Two places a chance number moves the picture to, mixed.
            const float2 dx = ddx_coarse(uv), dy = ddy_coarse(uv);
            Texture2DArray<float4> chanceTex = ResourceDescriptorHeap[view_slot(tabA, 5056u)];
            const float chance = chanceTex.SampleLevel(samp66, float3(0.0199999996f * uv, 0.0f), 0.0f).x * 8.0f;
            const float2 step = floor(chance) + float2(0.0f, 1.0f);
            const float2 turn = mad(0.477464795f, step, -trunc(0.477464795f * step));
            const float2 move = float2(sin(turns(turn.x)), sin(turns(turn.y)));
            const float3 d0 = detailTex.SampleGrad(samp75, float3(move.x + uv, slice), dx, dy).xyz;
            const float3 d1 = detailTex.SampleGrad(samp75, float3(move.y + uv, slice), dx, dy).xyz;
            const float apart = ((((d0.x + d0.z) + d0.y) - d1.z) - d1.x) - d1.y;
            detail = mad(d1 - d0, saturate(mad(-0.100000001f, apart, frac(chance))), d0);
        }
        else
            detail = detailTex.Sample(samp75, float3(uv, slice)).xyz;

        detailHeight = mad(detail.z - 0.5f, strength, 0.5f);
        const float2 slope = strength * (m168.w * mad(detail.xy, 2.0f, -1.0f));
        detailSlope = mad(mad(slope, 0.5f, 0.5f), -2.0f, 1.0f);
    }

    // The normal: the picture's with the detail's laid on it, in the world.
    const float3 N = cut_to_half(input.tc1.xyzz).xyz;
    const float4 frameT = cut_to_half(input.tc4);
    const float3 T = frameT.xyz;
    const float3 B = mad(N.zxy, T.yzx, -(N.yzx * T.zxy)) * frameT.w;
    const float2 base = mad(normalPair, 2.0f, -1.0f);
    const float lean = mad(base.x, detailSlope.x, mad(base.y, detailSlope.y, 2.0f)) * 0.5f;
    float2 n = mad(lean, base, -detailSlope);
    const float nz = sqrt(max(1.0e-4f, mad(-n.x, n.x, mad(-n.y, n.y, 1.0f))));
    const float normalScale = asfloat(matCb.Load(fixed_off(matBase, 108u)));
    n = normalScale != 1.0f ? normalScale * n : n;
    const float3 normal = along(mad(along(T), n.x, mad(along(B), n.y, along(N) * nz)));

    // Wear and dirt: by the mask's fourth value (wear, glow, material number) and its third (cavities).
    const float worn = 1.0f - mask.w;
    const float glow = saturate(m28.w + saturate(worn - m152.x));
    const float paint = m152.x * worn;
    const float paintLeft = mad(-worn, m152.x, 1.0f);
    const float edge0 = saturate((0.5f - paint) * 2.0f);
    const float edge1 = saturate(paintLeft + paintLeft);
    const float toTint = m152.y * ((edge0 * edge0) * mad(edge0, -2.0f, 3.0f));
    const float toVertex = mad(m152.y, mad(edge1 * edge1, mad(edge1, -2.0f, 3.0f), -paintLeft), paintLeft);

    const float cavity2 = mask.z + mask.z;
    float cavity = mad(cavity2, detailHeight, -mask.z);
    if (mask.z >= 0.5f)
        cavity += mad(-((1.0f - mask.z) * 2.0f), 1.0f - detailHeight, mad(-cavity2, detailHeight, 1.0f));
    cavity *= asfloat(matCb.Load(fixed_off(matBase, 236u)));

    const float rough0 = saturate(mad(0.5f * saturate(mad(detailHeight, 2.0f, -1.0f)), asfloat(matCb.Load(fixed_off(matBase, 216u))),
        mad(m200.w, saturate(mad(detailHeight, -2.0f, 1.0f)), shine.y)));
    const float shade = mad(mad(saturate(detailHeight), 2.0f, -1.0f), m200.z, 1.0f);

    const float3 tint = float3(m152.zw, m168.x);
    const float3 tintLinear = select(tint > 0.0404499993f, exp2(2.4000001f * log2(0.947867334f * (tint + 0.0549999997f))),
        0.0773993805f * tint);
    const float3 vertexTint = mad(toVertex, input.col1.rgb - 1.0f, 1.0f);
    const float3 colour = (shade * albedo) * mad(tintLinear - vertexTint, toTint, vertexTint);

    // The look from the camera: through the pixel, as long as it is deep.
    uint viewBase;
    ByteAddressBuffer viewBuf = open_raw(tabB, 96u, viewBase);
    const float4 v16 = asfloat(viewBuf.Load4(fixed_off(viewBase, 16u)));
    const float4 v32 = asfloat(viewBuf.Load4(fixed_off(viewBase, 32u)));
    const float  v48 = asfloat(viewBuf.Load(fixed_off(viewBase, 48u)));
    const float4 size = asfloat(viewBuf.Load4(fixed_off(viewBase, 68u)));   // the picture's size, 1 / size
    const float px = mad(input.pos.x + input.pos.x, size.z, -1.0f);
    const float py = mad(-(input.pos.y + input.pos.y), size.w, 1.0f);
    const float3 ray = float3(mad(v16.x, px, mad(py, v16.y, v16.z)), mad(v16.w, px, mad(py, v32.x, v32.y)),
        mad(v32.z, px, mad(py, v32.w, v48))) * input.pos.w;
    const float3 toCamera = -along(ray);

    const float grazing  = saturate(1.0f - mad(normal.z, toCamera.z, mad(normal.x, toCamera.x, normal.y * toCamera.y)));
    const float grazing2 = grazing * grazing;
    const float grazing4 = grazing2 * grazing2;
    const float grazing10 = (grazing4 * grazing4) * grazing2;
    const float rough1 = grazing10 * mad(m28.x + 1.0f, rough0, -rough0) + rough0;

    // Wetness: the rain on an object that takes it, and the object's own.
    uint objBase;
    ByteAddressBuffer objBuf = open_raw(tabB, 32u, objBase);
    const uint4 object = objBuf.Load4(fixed_off(objBase, 0u));
    uint rainBase;
    ByteAddressBuffer rainBuf = open_raw(tabA, 1600u, rainBase);
    const uint levels = rainBuf.Load(fixed_off(rainBase, 504u));
    const uint limits = rainBuf.Load(fixed_off(rainBase, 548u));
    const float dry = 0.503921568f - half_hi(levels);
    float wet = 0.0f;
    [branch]
    if (asfloat(object.x) <= 0.0f && (limits & 0x7fff7fffu) != 0u)
    {
        const float up = saturate(1.53846157f * (N.z - asfloat(rainBuf.Load(fixed_off(rainBase, 232u)))));
        wet = (rain(tabA, tabB, rainBuf, rainBase, input.tc3, ray.xy, levels, limits) * up) * dry;
    }
    const float own = float(object.w & 255u) * BYTE;
    const bool soaked = (object.w & 0x800u) != 0u;
    wet = max(wet, soaked ? 0.0f : own * dry);
    const float wetness = clamp(mad(-saturate(1.0f - 10.0f * wet), max(m12.z, soaked ? own : 0.0f), wet), -1.0f, 1.0f);

    // Occlusion: the cavities, stronger with the distance along a curve the frame gives.
    uint frameBase;
    ByteAddressBuffer frameBuf = open_raw(tabA, 1760u, frameBase);
    const float4 f304 = asfloat(frameBuf.Load4(fixed_off(frameBase, 304u)));
    const float2 f320 = asfloat(frameBuf.Load2(fixed_off(frameBase, 320u)));
    const float away = saturate(open_rcp(f304.w - f304.z) * (input.pos.w - f304.z));
    const float bend0 = 1.0f - sqrt(abs(f320.x));
    const float left = f320.y - away;   // (0 at the curve's middle, where the bend is 0 however steep the curve)
    const float bend = select(left == 0.0f, 0.0f, left * select(f320.x > 0.0f, rcp(bend0), bend0));
    float curve;
    if (f320.y > away)
        curve = (f320.y * away) * rcp(bend + away);
    else
        curve = mad((1.0f - f320.y) * (away - 1.0f), rcp((1.00000095f - away) - bend), 1.0f);
    const float occlusion = mad(f304.y - f304.x, saturate(curve), f304.x) * (m12.y + m12.x * ((mask.z - 0.49411765f) + cavity));
    const float facing = max(0.17364f, mad(N.z, toCamera.z, mad(N.x, toCamera.x, N.y * toCamera.y)));
    const float signedOcclusion = occlusion == 0.0f ? 0.0f : occlusion * rcp((2.87952089f * facing) * f304.y);
    const float root = sqrt(abs(signedOcclusion));
    const float encodedOcclusion = saturate(mad(asfloat(asuint(root) | (asuint(signedOcclusion) & 0x80000000u)), 0.5f, 0.5f));

    const float phase = float((frameBuf.Load(fixed_off(frameBase, 1520u)) + 19u) & 63u);
    const float noise = frac(52.9829178f * frac(mad(0.0671105608f, mad(5.58823776f, phase, input.pos.x),
        0.00583714992f * mad(5.58823776f, phase, input.pos.y))));

    // The material's class is one for a quad all of whose pixels are drawn: by whether any of them glows (bit 0) and
    // whether any has a number (bit 1). At an edge each pixel goes by itself.
    const uint number = select(mask.w > 0.5f, uint(m28.y), 0u);
    const uint ownClass = (glow > 0.0f ? 1u : 0u) | (number != 0u ? 2u : 0u);
    uint quadClass = ownClass | (IsHelperLane() ? 4u : 0u);
    quadClass |= QuadReadAcrossX(quadClass);
    quadClass |= QuadReadAcrossY(quadClass);
    const uint kind = (quadClass & 4u) != 0u ? ownClass : quadClass;
    float classOut = 0.0f, classValue = 0.5f;
    if (kind == 1u)
    {
        classOut = 5.0f;
        classValue = glow;
    }
    else if (kind == 2u)
    {
        classOut = 26.0f;
        classValue = float(number) * BYTE;
    }
    else if (kind == 3u)
    {
        classOut = 27.0f;
        const uint glowing = uint(15.0f * saturate(mad(0.13333334f, noise, glow - 0.0666666701f)));
        classValue = float(((glowing << 4u) | number) & 255u) * BYTE;
    }

    // Rougher by the spread of the normals over the quad, where the material asks for it.
    float rough2 = rough1;
    const float spreadScale = asfloat(matCb.Load(fixed_off(matBase, 132u)));
    [branch]
    if (!(spreadScale <= 0.0f))
    {
        const float3 dx = ddx_coarse(normal), dy = ddy_coarse(normal);
        const float spread = mad(dy.z, dy.z, mad(dy.x, dy.x, dy.y * dy.y)) + mad(dx.z, dx.z, mad(dx.x, dx.x, dx.y * dx.y));
        const float frameScale = asfloat(frameBuf.Load(fixed_off(frameBase, 1568u))) + 1.0f;
        rough2 = saturate(sqrt(min(0.180000007f, ((spreadScale * 0.15915494f) * spread) * frameScale)) + rough1);
    }

    const float length1 = (abs(normal.y) + abs(normal.x)) + abs(normal.z);
    const float inverse1 = select(length1 == 0.0f, 0.0f, rcp(length1));
    const float below = saturate(normal.z * -inverse1);
    const float2 octahedral = mad(normal.xy, inverse1, select(normal.xy * inverse1 >= 0.0f, below, -below));
    const uint2 oct12 = uint2(mad(2047.5f, octahedral, 2047.5f));
    const uint packed = oct12.x | (oct12.y << 12u);

    // Metal takes its reflectance from the colour, the rest from the material, more on a bright colour.
    const float2 bright = asfloat(frameBuf.Load2(fixed_off(frameBase, 1728u)));
    const float most = max(max(colour.r, colour.g), colour.b);
    const float lit = saturate(open_rcp(bright.y - bright.x) * (most - bright.x));
    const float reflect0 = saturate(mad(m28.z, 0.0399999991f, 0.0399999991f));
    const float3 reflectance = mad(shine.x, -mad(-lit, reflect0, colour), mad(-lit, reflect0, 1.0f));

    const float dither = mad(noise, 0.00784313772f, -0.00392156886f);
    uint objectBytes = objBuf.Load(fixed_off(objBase, 20u));

    PSOutput output;
    output.rt0 = float4(saturate(1.0f - shine.x) * colour, classOut * BYTE);
    output.rt1 = float4(1.0f - rough2, float(packed & 255u) * BYTE, float((packed >> 8u) & 255u) * BYTE, float((packed >> 16u) & 255u) * BYTE);
    // (max: a colour above 1 has no root and is written as 0)
    output.rt2 = float4(sqrt(max(1.0f - sqrt(reflectance), 0.0f)), classValue);
    output.rt3 = float4(saturate(encodedOcclusion + dither), saturate(dither + wetness), float(objectBytes & 255u) * BYTE,
        float((objectBytes >> 8u) & 255u) * BYTE);
    output.rt4 = motion_out((input.tc10.xy * rcp(input.tc10.w) - input.pos.xy) + size.xy * 0.5f);
    return output;
}
