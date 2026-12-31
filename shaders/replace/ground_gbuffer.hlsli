// The ground's G-buffer pixels, for d9fcb8a4425fc59b and 43fc2af1f70920f1: one program but for the place of the
// camera's constants in table B (CAMERA_CB).
//
// User data: ud[2].x table A, .y table B, .z table C (the material's constants), ud[3].z the material's offset in
// the table of texture numbers.
//
// Each test drops its pixel as soon as it is known: the card itself stops a quad with no pixel left, and a dropped
// pixel still works for its neighbours' slopes. (Asking the quad first costs more than it saves.)
#define USER_ZERO 17
#include "gbuffer_common.hlsli"

struct PSInput
{
    linear float          clipDist    : SV_ClipDistance0;
    noperspective float4  pos         : SV_Position;
    nointerpolation uint4 tc0         : TEXCOORD0;   // halves: tint, level fade, vertex normal (octahedral), bitangent sign
    linear float4         tc1         : TEXCOORD1;   // normal, blend toward the vertex normal
    linear float4         tc2         : TEXCOORD2;   // tangent, roughness added
    linear float2         tc4         : TEXCOORD4;   // last frame's place
    linear float2         tc5         : TEXCOORD5;   // texture coordinates
    linear float3         tc6         : TEXCOORD6;   // place, less the camera's offset
    linear float          tc7         : TEXCOORD7;   // last frame's w
    bool                  isFrontFace : SV_IsFrontFace;
};

struct PSOutput
{
    float4 rt0 : SV_Target0;   // albedo, smoothness
    float4 rt1 : SV_Target1;   // octahedral normal, 1 - the third picture's x
    float2 rt2 : SV_Target2;   // motion
};

PSOutput main(PSInput input)
{
    const uint4 tables = user_row(2u);
    const uint tabA = tables.x;
    const uint tabB = tables.y;
    const uint tabC = tables.z;

    uint frameBase;
    ByteAddressBuffer frameBuf = open_raw(tabA, 1760u, frameBase);
    const uint3 frame1512 = frameBuf.Load3(fixed_off(frameBase, 1512u));   // the fade by depth: its start, its scale; the frame's number
    const float noise = frame_noise(frame1512.z, input.pos.xy);
    const float levelFade = half_hi(input.tc0.y);

    uint matBase;
    ByteAddressBuffer matCb = open_cbv(tabC, 0u, matBase);
    // +176 the blend toward the vertex normal, +184 alpha's scale, +188 the tint's amount, +200 the fade by depth
    const uint4 mat176 = matCb.Load4(fixed_off(matBase, 176u));
    const float depthFade = saturate(asfloat(frame1512.y) * (input.pos.w - asfloat(frame1512.x)));
    if (or(noise > levelFade * levelFade, and(matCb.Load(fixed_off(matBase, 200u)) != 0u, noise > depthFade)))
        discard;

    uint texBase;
    ByteAddressBuffer texBuf = open_raw(tabA, 2752u, texBase);
    const uint3 texSlots = min(texBuf.Load3(raw_off(texBase, user_row(3u).z)) & 0x07ffffffu, VIEW_TITLE_LIMIT);
    Texture2D<float4> albedoTex = ResourceDescriptorHeap[texSlots.x];
    Texture2D<float4> specTex   = ResourceDescriptorHeap[texSlots.y];
    Texture2D<float4> normalTex = ResourceDescriptorHeap[texSlots.z];
    SamplerState samp67 = SamplerDescriptorHeap[67];
    SamplerState samp82 = SamplerDescriptorHeap[82];

    const float2 normalPair = normalTex.Sample(samp67, input.tc5).xy;
    const float3 spec       = specTex.Sample(samp67, input.tc5).xyz;
    const float4 albedo     = albedoTex.Sample(samp82, input.tc5);

    // Two alpha tests: against the dither at the largest level and closer, against the frame's reference farther out.
    uint alphaBase;
    ByteAddressBuffer alphaBuf = open_raw(tabA, 1600u, alphaBase);
    const float alpha = saturate((asfloat(mat176.z) * albedo.a) * asfloat(alphaBuf.Load(fixed_off(alphaBase, 628u))));
    const bool nearDrops = noise > alpha * 2.0f;
    const bool farDrops  = asfloat(alphaBuf.Load(fixed_off(alphaBase, 12u))) > alpha;
    if (albedoTex.CalculateLevelOfDetail(samp82, input.tc5) <= 0.0f ? nearDrops : farDrops)
        discard;

    // The normal of the picture, in the world.
    const float4 frameN = cut_to_half(input.tc1);
    const float4 frameT = cut_to_half(input.tc2);
    const float3 N = frameN.xyz;
    const float3 T = frameT.xyz;
    const float3 B = half_hi(input.tc0.w) * mad(N.zxy, T.yzx, -(N.yzx * T.zxy));
    const float normalScale = asfloat(matCb.Load(fixed_off(matBase, 44u)));
    const float2 n = mad(normalPair, 2.0f, -1.0f);
    // The console's quick square root: half the exponent, half the mantissa.
    const float nz = asfloat(0x1fbd1df5u + (asuint(max(1.0e-4f, mad(-n.x, n.x, mad(-n.y, n.y, 1.0f)))) >> 1u));
    const float3 mapped = mad(nz, input.isFrontFace ? N : -N, mad(normalScale * T, n.x, (normalScale * B) * n.y));

    // The vertex's own normal, and how far to go to it: the instance's amount, or the material's where that is below 0.
    float3 own;
    own.x = mad(half_lo(input.tc0.z), 2.0f, -1.0f);
    own.y = mad(half_hi(input.tc0.z), 2.0f, -1.0f);
    own.z = (1.0f - abs(own.x)) - abs(own.y);
    const float under = saturate(-own.z);
    own.x += own.x >= 0.0f ? -under : under;
    own.y += own.y >= 0.0f ? -under : under;
    own *= direction_scale(mad(own.z, own.z, mad(own.x, own.x, own.y * own.y)));

    uint instBase;
    ByteAddressBuffer instBuf = open_raw(tabA, 2528u, instBase);
    const bool tinted = (instBuf.Load(fixed_off(instBase, 0u)) & 1u) != 0u;
    const float instBlend = asfloat(instBuf.Load(fixed_off(instBase, 24u)));
    const float toOwn = saturate(frameN.w + (instBlend >= 0.0f ? instBlend : asfloat(mat176.x)));
    const float3 mixed = mad(toOwn, own - mapped, mapped);
    const float3 normal = mixed * direction_scale(mad(mixed.z, mixed.z, mad(mixed.x, mixed.x, mixed.y * mixed.y)));

    // Roughness: more at a grazing look, and by the spread of the normals over the quad.
    uint cameraBase;
    ByteAddressBuffer cameraCb = open_cbv(tabB, CAMERA_CB, cameraBase);
    const float3 seen = asfloat(cameraCb.Load3(fixed_off(cameraBase, 192u))) + input.tc6;
    const float3 look = seen * direction_scale(mad(seen.z, seen.z, mad(seen.x, seen.x, seen.y * seen.y)));
    const float grazing  = saturate(1.0f - mad(-normal.z, look.z, mad(normal.x, -look.x, -(normal.y * look.y))));
    const float grazing2 = grazing * grazing;
    const float grazing4 = grazing2 * grazing2;
    const float grazing10 = (grazing4 * grazing4) * grazing2;
    const float rough0 = saturate(frameT.w + spec.y);
    const float rough1 = mad(grazing10, mad(asfloat(matCb.Load(fixed_off(matBase, 256u))) + 1.0f, rough0, -rough0), rough0);
    const float3 dx = ddx_coarse(normal), dy = ddy_coarse(normal);
    const float spread = mad(dy.z, dy.z, mad(dy.x, dy.x, dy.y * dy.y)) + mad(dx.z, dx.z, mad(dx.x, dx.x, dx.y * dx.y));
    const float spreadScale = asfloat(frameBuf.Load(fixed_off(frameBase, 1568u))) + 1.0f;
    const float smoothness = saturate(1.0f - (rough1 + sqrt(min(0.180000007f, (spread * 0.15915494f) * spreadScale))));

    // The instance's tint: by the picture's luma and as strong as the third picture says, or multiplied in.
    const float3 tint = float3(half_lo(input.tc0.x), half_hi(input.tc0.x), half_lo(input.tc0.y));
    const float amount = asfloat(mat176.w);
    float3 colour;
    if (tinted && mat176.w != 0u)
    {
        const float luma = mad(0.0720999986f, albedo.b, mad(0.212500006f, albedo.r, 0.715399981f * albedo.g));
        colour = mad(mad(saturate((16.0f * amount) * luma), tint, -albedo.rgb), spec.z, albedo.rgb);
    }
    else
        colour = mad(amount, tint - 1.0f, 1.0f) * albedo.rgb;

    const float length1 = (abs(normal.y) + abs(normal.x)) + abs(normal.z);
    const float inverse1 = length1 == 0.0f ? 0.0f : rcp(length1);
    const float below = saturate(normal.z * -inverse1);
    const float2 octahedral = mad(normal.xy, inverse1, select(normal.xy * inverse1 >= 0.0f, below, -below));

    uint sizeBase;
    ByteAddressBuffer sizeBuf = open_raw(tabB, 128u, sizeBase);
    const float2 halfSize = asfloat(sizeBuf.Load2(fixed_off(sizeBase, 68u))) * 0.5f;

    PSOutput output;
    output.rt0 = float4(colour, smoothness);
    output.rt1 = float4(mad(octahedral, 0.5f, 0.5f), 1.0f - spec.x, 0.0f);
    output.rt2 = motion_out((input.tc4 * rcp(input.tc7) - input.pos.xy) + halfSize);
    return output;
}
