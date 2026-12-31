// The G-buffer pixels of the far trees, each a card with the three pictures of it taken nearest to the look. BLENDS,
// defined before this file: where the tree itself takes over, the card goes to the colour the tree has there.
//
// User data: ud[2].x table A, .y table B. A tree's three sheets have eight by eight pictures each: how far the tree
// stands out, how much there is, the brightness, the shade; the normal; two of colour, glow, smoothness.
#define USER_ZERO 15
#include "gbuffer_common.hlsli"

SamplerState s_even : register(s0, space0);
SamplerState s_near : register(s1, space0);

struct PSInput
{
    noperspective centroid float4 pos : SV_Position;
    linear float4 tc1  : TEXCOORD1;             // last frame's place, in pixels
    linear float4 col1 : COLOR1;                // tint, how much of the tree is there yet
    linear float4 tc2  : TEXCOORD2;             // the place's w, the tree's turn, the place in the detail picture
    linear float4 tc3  : TEXCOORD3;             // where the look meets the first picture: at the middle, at the front
    linear float4 tc4  : TEXCOORD4;             // the second
    linear float4 tc5  : TEXCOORD5;             // the third
    linear float3 tc6  : TEXCOORD6;             // and how far that is behind the card
#ifdef BLENDS
    linear float tc10 : TEXCOORD10;             // how far the tree itself has taken over
#endif
    nointerpolation float4 tc7 : TEXCOORD7;     // the pictures' weights, the tree's depth
    nointerpolation uint3  tc8 : TEXCOORD8;     // the pictures' numbers
#ifdef BLENDS
    nointerpolation float tc11 : TEXCOORD11;    // where between its two colours that tree is
#endif
    nointerpolation float4 tc9 : TEXCOORD9;     // the kind of tree
};

struct PSOutput
{
    float4 rt0 : SV_Target0;                    // colour, glow
    float4 rt1 : SV_Target1;                    // octahedral normal, smoothness
    float2 rt2 : SV_Target2;                    // motion
    float depth : SV_DepthLessEqual;
};

static const float LEAST = 1.00016594e-4f;

// One picture's part, or several by their weights.
struct Part
{
    float3 colour, normal;
    float there, far, shade;    // `far` times how much there is
    float2 shine;               // glow, smoothness

    void add(Part p, float w)
    {
        colour = mad(w, p.colour, colour);
        normal = mad(w, p.normal, normal);
        there = mad(w, p.there, there);
        far = mad(w, p.far, far);
        shade = mad(w, p.shade, shade);
        shine = mad(w, p.shine, shine);
    }
};

struct Sheets
{
    uint3 slots;
    float share;                // how much there is, by the draw
    float3 straight;            // the normal where the sheet has none

    // Where picture `n` is, `at` (0 to 1) in it.
    float2 place(uint n, float2 at) { return (saturate(at) + float2(n & 7u, n >> 3u)) * 0.125f; }

    // How far the tree stands out at a place of the card, and how much of it is there. Less sharp the less it counts.
    float2 stands(uint n, float2 at, float weight)
    {
        Texture2D<float4> t = ResourceDescriptorHeap[NonUniformResourceIndex(slots.x)];
        return t.SampleBias(s_even, place(n, at), mad(1.0f - weight, 3.0f, 1.0f)).xy;
    }

    Part part(uint n, float4 meets, float shift, float behind)
    {
        Texture2D<float4> t0 = ResourceDescriptorHeap[NonUniformResourceIndex(slots.x)];
        Texture2D<float4> t1 = ResourceDescriptorHeap[NonUniformResourceIndex(slots.y)];
        Texture2D<float4> t2 = ResourceDescriptorHeap[NonUniformResourceIndex(slots.z)];
        const float2 uv = place(n, mad(shift, meets.zw - meets.xy, meets.xy));
        const float4 a = t0.Sample(s_even, uv), c = t2.Sample(s_even, uv);
        const float3 v = mad(t1.Sample(s_even, uv).xyz, 2.0f, -1.0f);
        const float blue = c.x - 0.501960814f, red = c.y - 0.501960814f;
        Part p;
        p.colour = saturate(float3(mad(red, 1.39999998f, a.z), mad(red, -0.711000025f, mad(blue, -0.342999995f, a.z)), mad(blue, 1.76499999f, a.z)));
        p.normal = select(LEAST > abs(v.x) + abs(v.y) + abs(v.z), straight, v * rsqrt(dot(v, v)));
        p.there = saturate(share * a.y);
        p.far = p.there * (a.x + behind);
        p.shade = a.w;
        p.shine = c.zw;
        return p;
    }
};

PSOutput main(PSInput input)
{
    PSOutput output = (PSOutput)0;
    const uint2 tables = user_row(2u).xy;
    uint listBase, drawBase, noneBase;
    ByteAddressBuffer lists = open_raw(tables.x, 480u, listBase);
    ByteAddressBuffer draw = open_raw(tables.y, 0u, drawBase);
    ByteAddressBuffer none = open_cbv(tables.y, 224u, noneBase);
    Sheets sheets;
    sheets.slots = min(lists.Load3(raw_off(listBase, uint(int(5.0f * input.tc9.x)) * 4u)) & 0x07ffffffu, VIEW_TITLE_LIMIT);
    sheets.share = asfloat(draw.Load(fixed_off(drawBase, 0u)));
    sheets.straight = asfloat(none.Load3(fixed_off(noneBase, 160u)));

    // How far the tree stands out here, by all three, and from that where the look meets it.
    const float3 weights = input.tc7.xyz;
    const float2 stands0 = sheets.stands(input.tc8.x, input.tc3.xy, weights.x);
    float2 stands1 = 0.0f, stands2 = 0.0f;
    [branch]
    if (weights.y > 0.0f)
        stands1 = sheets.stands(input.tc8.y, input.tc4.xy, weights.y);
    [branch]
    if (weights.z > 0.0f)
        stands2 = sheets.stands(input.tc8.z, input.tc5.xy, weights.z);
    const float3 much = weights * float3(stands0.y, stands1.y, stands2.y);
    const float all = much.x + much.y + much.z;
    const bool seen = all != 0.0f;
    [branch]
    if (!quad_any(seen))
    {
        discard;
        return output;
    }
    if (!seen)
        discard;
    const float shift = clamp(2.0f * dot(much, 0.5f - float3(stands0.x, stands1.x, stands2.x)) * rcp(all + LEAST), -1.0f, 1.0f);

    Part tree = sheets.part(input.tc8.x, input.tc3, shift, input.tc6.x);
    [branch]
    if (weights.y > 0.0f)
    {
        const Part first = tree;
        tree = (Part)0;
        tree.add(first, weights.x);
        tree.add(sheets.part(input.tc8.y, input.tc4, shift, input.tc6.y), weights.y);
    }
    [branch]
    if (weights.z > 0.0f)
        tree.add(sheets.part(input.tc8.z, input.tc5, shift, input.tc6.z), weights.z);

    // What of it is drawn: by how much there is, by how much of the tree is there yet, nine pixels taking turns.
    uint kindBase, frameBase;
    ByteAddressBuffer kinds = open_raw(tables.x, 0u, kindBase);
    ByteAddressBuffer frame = open_raw(tables.x, 1760u, frameBase);
    const uint kind = uint(input.tc9.x) * 64u;
    const uint own_tint = kinds.Load(raw_off(kindBase, kind + 24u));
    const float4 k = asfloat(kinds.Load4(raw_off(kindBase, kind + 36u)));     // least there is, how sharp, the detail's strength, its depth
    const float2 thirds = floor(input.pos.xy) * 0.333333343f;
    const float2 of_three = select(thirds >= 0.0f, frac(abs(thirds)), -frac(abs(thirds)));
    const uint turn = (frame.Load(fixed_off(frameBase, 1520u)) + uint(int(mad(of_three.y, 9.0f, of_three.x * 3.0f)))) % 9u;
    const float step = select(turn != 0u, 0.100000001f * float(0x18476352u >> (turn * 4u + 28u & 28u) & 15u), 0.899999976f);
    if (1.0f - step > k.y * (2.0f * saturate(tree.there - k.x)) * (1.0f - input.col1.w))
        discard;

    // The tree's own turn, and what far trees take on.
    uint farBase;
    ByteAddressBuffer far_bytes = open_cbv(tables.x, 6080u, farBase);
    const float4 far_look = asfloat(far_bytes.Load4(fixed_off(farBase, 32u)));  // tint, smoothness
    const float2 far_from = asfloat(far_bytes.Load2(fixed_off(farBase, 48u)));
    const float far = saturate((input.tc2.x - far_from.x) * far_from.y);
    const float turns = input.tc2.y * 0.15915494f;
    float s, c;
    sincos((turns - trunc(turns)) * 6.28318548f, s, c);
    float3 normal = float3(tree.normal.x * c - tree.normal.y * s, tree.normal.x * s + tree.normal.y * c, tree.normal.z);
    float3 colour = tree.colour * mad(far_look.xyz - 1.0f, far, 1.0f);
    const float smooth = mad(far_look.w, far, tree.shine.y);
    float out_by = tree.far * rcp(tree.there + LEAST);

    [branch]
    if (k.z > 0.0f)
    {
        Texture2D<float4> detail = ResourceDescriptorHeap[min(view_slot(tables.y, 192u) & 0x07ffffffu, VIEW_TITLE_LIMIT)];
        const float2 d = detail.SampleLevel(s_near, input.tc2.zw, 0.0f).xy;
        const float2 slope = ddx_coarse(d) + ddy_coarse(d);
        const float2 strong = d * k.z * saturate(4.0f * smooth);
        out_by = mad(strong.x - strong.y, k.w, out_by);
        normal.xy = mad(slope, asfloat(kinds.Load(raw_off(kindBase, kind + 52u))), normal.xy);
        normal *= rsqrt(dot(normal, normal));
    }
    [branch]
    if (own_tint > 0x00ffffffu)
    {
        const float grey = mad(colour.r, 0.212500006f, mad(colour.b, 0.0720999986f, 0.715399981f * colour.g));
        colour = mad(mad(grey, input.col1.rgb, -colour), tree.shade, colour);
    }

#ifdef BLENDS
    {
        uint colourBase;
        ByteAddressBuffer colours = open_raw(tables.x, 2496u, colourBase);
        const uint of_tree = lists.Load(raw_off(listBase, (uint(int(input.tc9.x)) * 5u + 4u) * 4u)) * 60u;
        const float3 low = asfloat(colours.Load3(raw_off(colourBase, of_tree + 20u))), more = asfloat(colours.Load3(raw_off(colourBase, of_tree + 32u)));
        colour = mad(mad(more, input.tc11, low - colour), input.tc10, colour);
    }
#endif

    // The normal's place on an octahedron; the depth the tree has there, never before its card.
    float2 folded = normal.xy * rcp(abs(normal.x) + abs(normal.y) + abs(normal.z));
    if (normal.z <= 0.0f)
        folded = (1.0f - abs(folded.yx)) * select(folded >= 0.0f, 1.0f, -1.0f);
    uint viewBase;
    ByteAddressBuffer view = open_raw(tables.y, 128u, viewBase);
    const float2 to_depth = asfloat(view.Load2(fixed_off(viewBase, 8u))), size = asfloat(view.Load2(fixed_off(viewBase, 68u)));
    const float w = mad(out_by, input.tc7.w, input.tc2.x);
    output.rt0 = float4(colour, tree.shine.x);
    output.rt1 = float4(mad(folded, 0.5f, 0.5f), smooth, 0.0f);
    output.rt2 = motion_out(input.tc1.xy * rcp(input.tc1.w) - input.pos.xy + size * 0.5f);
    output.depth = min(asfloat(frame.Load(fixed_off(frameBase, 1324u))) * mad(-to_depth.x, rcp(w), to_depth.y + 1.0f), input.pos.z);
    return output;
}
