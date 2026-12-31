// d42a2d8a9d2c954a, pixel: PS_Cable_Deferred, the G-buffer pixels of cables and wires.
//
// User data: ud[2].x table A, .y table B, ud[3].z the material's offset in the table of texture numbers.
//
// A cable is a flat strip that looks round: the direction out of it is turned about its length by where the pixel
// lies across the strip. The three axes made of it are square to one another, so the third needs no length of its
// own; the console works it out again.
#define USER_ZERO 16
#include "gbuffer_common.hlsli"

SamplerState wrapped : register(s0, space0);   // linear, wrap

struct PSInput
{
    linear float4        tc0 : TEXCOORD0;   // tint, the dither of the level of detail
    linear float2        tc1 : TEXCOORD1;   // metal, smoothness
    linear float2        tc5 : TEXCOORD5;
    linear float3        tc2 : TEXCOORD2;   // out of the strip
    linear float3        tc3 : TEXCOORD3;
    linear float3        tc8 : TEXCOORD8;   // along the cable
    linear float4        tc4 : TEXCOORD4;   // place seen from the camera, how much of it is seen
    linear float2        tc6 : TEXCOORD6;   // across the strip (-1 to 1), along it
    linear float4        tc7 : TEXCOORD7;   // last frame's place
    noperspective float4 pos : SV_Position;
};

struct PSOutput
{
    float4 rt0 : SV_Target0;   // diffuse colour
    float4 rt1 : SV_Target1;   // smoothness, octahedral normal in three bytes
    float4 rt2 : SV_Target2;   // specular colour
    float4 rt3 : SV_Target3;
    float2 rt4 : SV_Target4;   // motion
};

float3 unit(float3 v)
{
    return v * direction_scale(dot(v, v));
}

PSOutput main(PSInput input)
{
    const uint4 tables = user_row(2u);
    const uint tabA = tables.x;
    const uint tabB = tables.y;

    uint frameBase;
    ByteAddressBuffer frameBuf = open_raw(tabA, 1760u, frameBase);
    const uint frame = frameBuf.Load(fixed_off(frameBase, 1520u));
    if (frame_noise(frame, input.pos.xy) > input.tc0.w)
        discard;

    uint texBase;
    ByteAddressBuffer texBuf = open_raw(tabA, 2752u, texBase);
    const uint2 texSlots = min(texBuf.Load2(raw_off(texBase, user_row(3u).z)) & 0x07ffffffu, VIEW_TITLE_LIMIT);
    Texture2D<float4> normalTex = ResourceDescriptorHeap[texSlots.x];
    Texture2D<float4> colourTex = ResourceDescriptorHeap[texSlots.y];
    const float2 uv = float2((input.tc6.x + 1.0f) * 0.5f, input.tc6.y);
    const float2 mapped = normalTex.Sample(wrapped, uv).xy;
    const float3 tinted = colourTex.Sample(wrapped, uv).rgb;

    // Half a turn over the strip's width.
    const float turn = input.tc6.x * 0.5f;
    float s, c;
    sincos((turn - trunc(turn)) * 6.28318548f, s, c);
    const float3 K = input.tc8;
    const float3 T = input.tc2;
    const float3 A = -unit(mad(s, cross(K, T), mad(c, T, ((1.0f - c) * dot(K, T)) * K)));
    const float3 B = unit(cross(A, K));
    const float3 C = cross(A, B);

    const float2 n = mad(mapped, 2.0f, -1.0f);
    const float nz = sqrt(max(1.0e-4f, mad(-n.x, n.x, mad(-n.y, n.y, 1.0f))));
    const float3 bumped = unit(mad(A, nz, mad(B, mapped.y - 0.5f, C * (mapped.x - 0.5f))));

    // Farther out than it is wide on the screen the cable fades: its normal goes to the look, its colour darker.
    const float3 look = unit(input.tc4.xyz);
    const float seen = input.tc4.w * input.tc4.w;
    const float3 normal = unit(mad(bumped + look, seen, -look));
    const float kept = max(0.349999994f, seen);
    const float metal = input.tc1.x;
    const float3 colour = (kept * input.tc0.rgb) * tinted;

    // Smoothness: less by the spread of the normals over the quad.
    const float3 dx = ddx_coarse(normal), dy = ddy_coarse(normal);
    const float spreadScale = asfloat(frameBuf.Load(fixed_off(frameBase, 1568u))) + 1.0f;
    const float spread = min(0.180000007f, ((dot(dx, dx) + dot(dy, dy)) * 0.15915494f) * spreadScale);
    const float smoothness = saturate(1.0f - ((1.0f - kept * input.tc1.y) + sqrt(spread)));

    // What no metal reflects: 4 percent, less for a colour darker than any real one.
    const float2 dark = asfloat(frameBuf.Load2(fixed_off(frameBase, 1728u)));
    const float range = rcp(dark.y - dark.x);
    const float most = max(max(colour.r, colour.g), colour.b);
    const float plain = 0.0399999991f * saturate((isinf(range) ? abs(range) : range) * (most - dark.x));
    const float3 specular = mad(metal, colour - plain, plain);

    const float inverse1 = rcp((abs(normal.y) + abs(normal.x)) + abs(normal.z));
    const float below = saturate(normal.z * -inverse1);
    const float2 side = normal.xy * inverse1;
    const float2 octahedral = side + select(side >= 0.0f, below, -below);
    const uint2 steps = uint2(mad(octahedral, 2047.5f, 2047.5f));
    const uint bits = steps.y << 12u | steps.x;

    const float noise = mad(frame_noise(frame + 10u, input.pos.xy), 0.00784313772f, -0.00392156886f);

    uint sizeBase;
    ByteAddressBuffer sizeBuf = open_raw(tabB, 64u, sizeBase);
    const float2 halfSize = asfloat(sizeBuf.Load2(fixed_off(sizeBase, 68u))) * 0.5f;

    PSOutput output;
    output.rt0 = float4(saturate(1.0f - metal) * colour, 0.501960814f);
    output.rt1 = float4(smoothness, float3(bits & 0xffu, bits >> 8u & 0xffu, bits >> 16u & 0xffu) * 0.00392156886f);
    output.rt2 = float4(sqrt(max(1.0f - sqrt(1.0f - specular), 0.0f)), 0.5f);
    output.rt3 = float4(saturate(0.5f + noise), saturate(noise), 1.0f, 1.0f);
    output.rt4 = motion_out((input.tc7.xy * rcp(input.tc7.w) - input.pos.xy) + halfSize);
    return output;
}
