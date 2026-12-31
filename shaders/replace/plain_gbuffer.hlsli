// The G-buffer pixels of things without a picture: one colour, metalness and smoothness from the material or from the
// thing itself. AT, defined before this file: where those begin in the material's constants; MIXED: a second colour,
// by the first one's fourth value.
//
// User data: ud[2].x table A, .y table B, .z table C (the material's constants).
#include "surface_gbuffer.hlsli"

struct PSInput
{
    noperspective float4  pos  : SV_Position;
#ifdef MIXED
    linear float4         col1 : COLOR0;
#else
    linear float4         col1 : COLOR1;
#endif
    linear float3         tc1  : TEXCOORD1;     // normal
    linear float3         tc3  : TEXCOORD3;     // place
#ifdef MIXED
    linear float4         col2 : COLOR2;
#endif
    linear float4         tc10 : TEXCOORD10;    // last frame's place
    nointerpolation float4 tc17 : TEXCOORD17;   // how much of it is there, -, its own metalness and smoothness
};

PSOutput main(PSInput input)
{
    const uint3 tables = user_row(2u).xyz;
    uint frameBase;
    ByteAddressBuffer frameBuf = open_raw(tables.x, 1760u, frameBase);
    const uint frame = frameBuf.Load(fixed_off(frameBase, 1520u));
    if (!there(tables.y, frame, input.pos.xy, input.tc17.x))
        discard;

    uint matBase;
    ByteAddressBuffer matCb = open_cbv(tables.z, 0u, matBase);
    const uint3 from = matCb.Load3(fixed_off(matBase, AT));                              // its own or these: metalness, smoothness
    const float2 more = asfloat(matCb.Load2(fixed_off(matBase, AT + 16u)));              // wetness, smoother toward the edge
    const float2 metal_smooth = from.x != 0u ? input.tc17.zw : asfloat(from.yz);
    const float metal = metal_smooth.x;

    const Raw thing = raw_of(tables.y, 64u);
    const uint object = thing.buffer().Load(thing.fixed(0u));
    const Look look = look_through(tables.y, 160u, input.pos);
    const float3 n = cut_to_half(input.tc1.xyzz).xyz, normal = along(n);
    const float smooth = with_spread(frameBuf, frameBase, normal, toward_edge(normal, look.to_camera, metal_smooth.y, more.y),
        asfloat(matCb.Load(fixed_off(matBase, 136u))));
    const float wetness = wetness_of(rain_on(tables.x, tables.y, 288u, object, input.tc3, look.ray.xy, n.z), more.x);
    const float dither = mad(frame_noise(frame + 10u, input.pos.xy), 0.00784313772f, -0.00392156886f);
#ifdef MIXED
    const float3 colour = mad(input.col1.w, input.col1.rgb - input.col2.rgb, input.col2.rgb);
#else
    const float3 colour = input.col1.rgb;
#endif

    PSOutput output;
    output.rt0 = float4(saturate(1.0f - metal) * colour, 0.0f);
    output.rt1 = float4(1.0f - smooth, packed_normal(normal));
    output.rt2 = float4(reflectance_of(frameBuf, frameBase, colour, metal, 0.0399999991f), 0.5f);
    output.rt3 = float4(0.5f + dither, saturate(dither + wetness), two_bytes(thing.buffer().Load(thing.fixed(20u))));
    output.rt4 = motion_of(input.tc10, input.pos.xy, look.size);
    return output;
}
