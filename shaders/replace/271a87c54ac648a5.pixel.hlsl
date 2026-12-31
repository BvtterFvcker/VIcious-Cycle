// 271a87c54ac648a5, pixel: the G-buffer pixels of props with wear and paint, without a detail picture (paired with
// 8f690b0f5dbbce02).
//
// User data: ud[2].x table A, .y table B, .z table C (the material's constants), ud[3].z the material's offset in the
// table of texture numbers.
#include "surface_gbuffer.hlsli"

struct PSInput
{
    noperspective float4  pos  : SV_Position;
    linear float4         col1 : COLOR1;
    linear float2         tc0  : TEXCOORD0;     // place in the pictures
    linear float3         tc1  : TEXCOORD1;     // normal
    linear float4         tc4  : TEXCOORD4;     // tangent, the third axis' side
    linear float3         tc3  : TEXCOORD3;     // place
    linear float4         tc10 : TEXCOORD10;    // last frame's place
    nointerpolation float4 tc17 : TEXCOORD17;   // how much of it is there
};

PSOutput main(PSInput input)
{
    const uint3 tables = user_row(2u).xyz;
    uint frameBase;
    ByteAddressBuffer frameBuf = open_raw(tables.x, 1760u, frameBase);
    const uint frame = frameBuf.Load(fixed_off(frameBase, 1520u));
    if (!there(tables.y, frame, input.pos.xy, input.tc17.x))
        discard;

    uint texBase;
    ByteAddressBuffer texBuf = open_raw(tables.x, 2752u, texBase);
    const uint material = user_row(3u).z;
    const uint4 tex0 = min(texBuf.Load4(raw_off(texBase, material)) & 0x07ffffffu, VIEW_TITLE_LIMIT);       // albedo, mask, -, shine
    const uint tex1 = min(texBuf.Load(raw_off(texBase, material + 16u)) & 0x07ffffffu, VIEW_TITLE_LIMIT);   // normal
    Texture2D<float4> albedoTex = ResourceDescriptorHeap[tex0.x];
    Texture2D<float4> maskTex   = ResourceDescriptorHeap[tex0.y];
    Texture2D<float4> shineTex  = ResourceDescriptorHeap[tex0.w];
    Texture2D<float4> normalTex = ResourceDescriptorHeap[tex1];
    SamplerState samp67 = SamplerDescriptorHeap[67];
    SamplerState samp75 = SamplerDescriptorHeap[75];
    SamplerState samp82 = SamplerDescriptorHeap[82];
    const float2 mask       = maskTex.Sample(samp67, input.tc0).zw;      // cavities, wear
    const float2 shine      = shineTex.Sample(samp67, input.tc0).xy;     // metalness, smoothness
    const float3 albedo     = albedoTex.Sample(samp82, input.tc0).rgb;
    const float2 normalPair = normalTex.Sample(samp75, input.tc0).xy;

    // The material's constants, by their offsets.
    uint matBase;
    ByteAddressBuffer matCb = open_cbv(tables.z, 0u, matBase);
    const float2 m40  = asfloat(matCb.Load2(fixed_off(matBase, 40u)));     // the cavities' share, all occlusion's
    const float4 m48  = asfloat(matCb.Load4(fixed_off(matBase, 48u)));     // wetness, smoother toward the edge, reflectance, glow
    const float2 m160 = asfloat(matCb.Load2(fixed_off(matBase, 160u)));    // wear, paint
    const float3 tint = asfloat(matCb.Load3(fixed_off(matBase, 176u)));

    // The normal: the picture's, in the world.
    const float3 N = cut_to_half(input.tc1.xyzz).xyz;
    const float4 frameT = cut_to_half(input.tc4);
    const float3 T = frameT.xyz;
    const float3 B = mad(N.zxy, T.yzx, -(N.yzx * T.zxy)) * frameT.w;
    float2 n = mad(normalPair, 2.0f, -1.0f);
    const float nz = sqrt(max(1.0e-4f, mad(-n.x, n.x, mad(-n.y, n.y, 1.0f))));
    n *= asfloat(matCb.Load(fixed_off(matBase, 124u)));
    const float3 normal = along(mad(along(T), n.x, mad(along(B), n.y, along(N) * nz)));

    // Wear: by the mask's fourth value.
    const float worn = 1.0f - mask.y;
    const float glow = saturate(m48.w + saturate(worn - m160.x));
    const float paintLeft = mad(-worn, m160.x, 1.0f);
    const float edge0 = saturate(mad(-worn, m160.x, 0.5f) * 2.0f);
    const float edge1 = saturate(paintLeft + paintLeft);
    const float toTint = m160.y * ((edge0 * edge0) * mad(edge0, -2.0f, 3.0f));
    const float toVertex = mad(m160.y, mad(edge1 * edge1, mad(edge1, -2.0f, 3.0f), -paintLeft), paintLeft);
    const float3 vertexTint = mad(toVertex, input.col1.rgb - 1.0f, 1.0f);
    const float3 colour = albedo * mad(light_of(tint) - vertexTint, toTint, vertexTint);

    const Raw thing = raw_of(tables.y, 64u);
    const uint object = thing.buffer().Load(thing.fixed(0u));
    const Look look = look_through(tables.y, 160u, input.pos);
    const float smooth = with_spread(frameBuf, frameBase, normal, toward_edge(normal, look.to_camera, shine.y, m48.y),
        asfloat(matCb.Load(fixed_off(matBase, 140u))));
    const float wetness = wetness_of(rain_on(tables.x, tables.y, 288u, object, input.tc3, look.ray.xy, N.z), m48.x);
    const float occlusion = occlusion_here(frameBuf, frameBase, input.pos.w, m40.y + m40.x * (mask.x - 0.49411765f), N, look.to_camera);
    const float dither = mad(frame_noise(frame + 10u, input.pos.xy), 0.00784313772f, -0.00392156886f);

    // The material's class is one for a quad all of whose pixels are drawn: whether any of them glows. At an edge each
    // pixel goes by itself.
    uint quad = (glow > 0.0f ? 1u : 0u) | (IsHelperLane() ? 2u : 0u);
    const uint own = quad & 1u;
    quad |= QuadReadAcrossX(quad);
    quad |= QuadReadAcrossY(quad);
    const bool glows = ((quad & 2u) != 0u ? own : quad) != 0u;

    PSOutput output;
    output.rt0 = float4(saturate(1.0f - shine.x) * colour, glows ? 0.0196078438f : 0.0f);
    output.rt1 = float4(1.0f - smooth, packed_normal(normal));
    output.rt2 = float4(reflectance_of(frameBuf, frameBase, colour, shine.x, saturate(mad(m48.z, 0.0399999991f, 0.0399999991f))),
        glows ? glow : 0.5f);
    output.rt3 = float4(saturate(occlusion + dither), saturate(dither + wetness), two_bytes(thing.buffer().Load(thing.fixed(20u))));
    output.rt4 = motion_of(input.tc10, input.pos.xy, look.size);
    return output;
}
