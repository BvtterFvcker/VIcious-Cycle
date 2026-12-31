// 26319e68357cef57, pixel: the G-buffer pixels of things with two painted surfaces, one over the other (paired with
// bad29c92addfa881). Each surface has a colour, a normal, a mask and a shine picture, and a sheet of a picture array
// with fine detail laid over it; how much of the second shows comes from a fourth picture. Then a tint, and a sheet of
// dirt over both.
//
// User data: ud[2].x table A, .y table B, .z table C (the material's constants), ud[3].z the material's offset in the
// table of texture numbers.
#include "surface_gbuffer.hlsli"

struct PSInput
{
    noperspective float4  pos  : SV_Position;
    linear float4         col0 : COLOR0;        // tint, how much dirt
    linear float4         col1 : COLOR1;        // the second surface's share, how much of the first's normal stays, -, -
    linear float4         col2 : COLOR2;        // the other tint
    linear float4         tc0  : TEXCOORD0;     // two places in the pictures
    linear float3         tc1  : TEXCOORD1;
    linear float          tc9  : TEXCOORD9;     // the instance's size
    linear float3         tc3  : TEXCOORD3;     // place from the camera
    linear float3         tc4  : TEXCOORD4;     // normal
    linear float3         tc5  : TEXCOORD5;     // the first place's tangent
    linear float3         tc6  : TEXCOORD6;     // and third axis
    linear float3         tc7  : TEXCOORD7;     // the second's
    linear float3         tc8  : TEXCOORD8;
    linear float4         tc19 : TEXCOORD19;    // last frame's place
    nointerpolation float4 tc20 : TEXCOORD20;   // how much of it is there, -, the second surface's share, the dirt's
    linear float4         col3 : COLOR3;        // the instance's tint
};

static const float MIDDLE = 0.494117647f;       // 126 / 255: the masks' "as it is"

float brightness(float3 c)
{
    return mad(0.0721000001f, c.z, mad(0.212599993f, c.x, 0.715399981f * c.y));
}

// One of the two surfaces at a pixel.
struct Surface
{
    float3 colour, normal;
    float  open, glow, metal, smooth, occlusion, reflect0, detail;
};

struct Pictures
{
    float2 place;
    float3 T, B;        // the place's axes in the world
    uint   normal, mask, shine;
};

// The detail's own normal and height at a place: a sheet of the array by the mask, or, so that it does not repeat, two
// places of it by a slow noise.
float3 detail_at(uint tabA, uint sheets, float2 at, float sheet, bool mixes)
{
    Texture2DArray<float4> detailTex = ResourceDescriptorHeap[sheets];
    SamplerState samp75 = SamplerDescriptorHeap[75];
    [branch]
    if (!mixes)
        return detailTex.Sample(samp75, float3(at, sheet)).xyz;

    Texture2DArray<float4> noiseTex = ResourceDescriptorHeap[view_slot(tabA, 5056u)];
    SamplerState samp66 = SamplerDescriptorHeap[66];
    const float2 dx = ddx_coarse(at), dy = ddy_coarse(at);
    const float noise = 8.0f * noiseTex.SampleLevel(samp66, float3(at * 0.0199999996f, 0.0f), 0.0f).x, step0 = floor(noise);
    const float3 one = detailTex.SampleGrad(samp75, float3(at + sin(turns(0.477464795f * step0)), sheet), dx, dy).xyz;
    const float3 two = detailTex.SampleGrad(samp75, float3(at + sin(turns(0.477464795f * (step0 + 1.0f))), sheet), dx, dy).xyz;
    const float apart = ((((one.x + one.z) + one.y) - two.z) - two.x) - two.y;
    return mad(saturate(mad(-0.100000001f, apart, noise - step0)), two - one, one);
}

// `look`, `own` and `fine`: where the three runs of the surface's constants begin, the last its detail's.
Surface surface_of(ByteAddressBuffer matCb, uint matBase, uint look, uint own, uint fine, uint tabA, uint sheets,
    Pictures pictures, float3 texel, float3 tint0, float3 tint1, float3 N, float3 to_camera, float size, float cavities)
{
    const float3 m44  = asfloat(matCb.Load3(fixed_off(matBase, look)));     // reflectance, normal, tint
    const float4 m76  = asfloat(matCb.Load4(fixed_off(matBase, own)));     // occlusion's share, more of it, smoother at the edge, glow
    const float  m92  = asfloat(matCb.Load(fixed_off(matBase, own + 16u)));      // which tint
    const float4 m356 = asfloat(matCb.Load4(fixed_off(matBase, fine)));   // detail: strength, scales, one strength for all
    const float3 m372 = asfloat(matCb.Load3(fixed_off(matBase, fine + 16u)));   // its sheet, whether it mixes, how it is turned
    const float2 m388 = asfloat(matCb.Load2(fixed_off(matBase, fine + 32u)));   // smoother in its depths, on its heights
    const float  m412 = asfloat(matCb.Load(fixed_off(matBase, fine + 56u)));    // its share of the occlusion

    Texture2D<float4> normalTex = ResourceDescriptorHeap[pictures.normal];
    Texture2D<float4> maskTex   = ResourceDescriptorHeap[pictures.mask];
    Texture2D<float4> shineTex  = ResourceDescriptorHeap[pictures.shine];
    SamplerState samp67 = SamplerDescriptorHeap[67];
    SamplerState samp75 = SamplerDescriptorHeap[75];
    const float2 bump  = normalTex.Sample(samp75, pictures.place).xy;
    const float4 mask  = maskTex.Sample(samp67, pictures.place);     // detail's strength, its sheet, occlusion, cavities
    const float2 shine = shineTex.Sample(samp67, pictures.place).xy; // metalness, smoothness

    Surface s;
    const float3 tint = mad(0.100000001f > m92 - 1.0f ? 0.0f : 1.0f, tint1 - tint0, tint0);
    const float cavity = 1.0f - mask.w;
    s.open = mad(-cavities, cavity, 1.0f);
    s.glow = saturate(saturate(cavity - cavities) + m76.w);
    s.colour = mad(m44.z * s.open, mad(texel, tint, -texel), texel);
    s.reflect0 = m44.x;
    s.metal = shine.x;

    float2 d = 0.0f;
    s.detail = 0.5f;
    [branch]
    if (!(m356.y == 24.0f && m356.z == 24.0f))
    {
        float2 at = pictures.place;
        [branch]
        if (m372.z != 0.0f)
        {
            float si, co;
            sincos(turns(0.00277777785f * m372.z), si, co);
            at = float2(mad(co, at.x, -(si * at.y)), mad(co, at.y, si * at.x));
        }
        float sheet = trunc(m372.x);
        [branch]
        if (!(m372.x >= 0.0f))
        {
            const uint3 list = matCb.Load3(fixed_off(matBase, fine + 60u));
            const uint3 two_bits = (list >> ((uint(16.0f * mask.y) << 1u) & 31u)) & 3u;
            sheet = float(two_bits.x | (two_bits.y << 2u) | (two_bits.z << 4u));
        }
        const float strength = m356.w < 0.0f ? mask.x : m356.w;
        const float3 fine_one = detail_at(tabA, sheets, (m356.yz * size) * at, sheet, m372.y != 0.0f);
        d = (m356.x * strength) * mad(fine_one.xy, 2.0f, -1.0f);
        s.detail = mad(fine_one.z - 0.5f, strength, 0.5f);
    }

    // The two normals as one.
    const float2 b = mad(bump, 2.0f, -1.0f);
    const float2 n = mad(bump - 0.5f, 2.0f + mad(b.x, -d.x, -(b.y * d.y)), d);
    const float nz = sqrt(max(1.0e-4f, mad(-n.x, n.x, mad(-n.y, n.y, 1.0f))));
    s.normal = along(mad(nz, N, mad(n.x * m44.y, pictures.T, (n.y * m44.y) * pictures.B)));

    // The detail over the mask's occlusion: darker below the middle, lighter above.
    const float two_c = mask.z + mask.z, two_h = s.detail + s.detail;
    float over = mad(two_c, s.detail, -mask.z);
    if (!(0.5f > mask.z))
        over += mad(-2.0f * (1.0f - mask.z), 1.0f - s.detail, mad(-two_c, s.detail, 1.0f));
    s.occlusion = mad(m76.x, mad(m412, over, mask.z - MIDDLE), MIDDLE + m76.y);

    const float smooth = saturate(mad(0.5f * saturate(two_h - 1.0f), m388.y, mad(m388.x, saturate(1.0f - two_h), shine.y)));
    s.smooth = toward_edge(s.normal, to_camera, smooth, m76.z);
    return s;
}

PSOutput main(PSInput input)
{
    const uint3 tables = user_row(2u).xyz;
    uint frameBase;
    ByteAddressBuffer frameBuf = open_raw(tables.x, 1760u, frameBase);
    const uint frame = frameBuf.Load(fixed_off(frameBase, 1520u));
    if (!there(tables.y, frame, input.pos.xy, input.tc20.x))
        discard;

    uint texBase;
    ByteAddressBuffer texBuf = open_raw(tables.x, 2752u, texBase);
    const uint material = user_row(3u).z;
    const uint4 tex0 = min(texBuf.Load4(raw_off(texBase, material)) & 0x07ffffffu, VIEW_TITLE_LIMIT);         // colour, -, shine 2, detail
    const uint4 tex1 = min(texBuf.Load4(raw_off(texBase, material + 16u)) & 0x07ffffffu, VIEW_TITLE_LIMIT);   // colour 2, mask 2, normal, mask
    const uint4 tex2 = min(texBuf.Load4(raw_off(texBase, material + 32u)) & 0x07ffffffu, VIEW_TITLE_LIMIT);   // dirt, shine, normal 2, shares

    // The material's constants, by their offsets.
    uint matBase;
    ByteAddressBuffer matCb = open_cbv(tables.z, 0u, matBase);
    const float3 m32  = asfloat(matCb.Load3(fixed_off(matBase, 32u)));     // tint: its share, brightness; whether the draw's marks count
    const float  m56  = asfloat(matCb.Load(fixed_off(matBase, 56u)));      // which place the first surface takes
    const float3 m108 = asfloat(matCb.Load3(fixed_off(matBase, 108u)));    // the second surface: which place, its scales
    const float2 m144 = asfloat(matCb.Load2(fixed_off(matBase, 144u)));    // the shares' picture: which place, upside down
    const float4 m160 = asfloat(matCb.Load4(fixed_off(matBase, 160u)));    // its values' weights
    const float4 m176 = asfloat(matCb.Load4(fixed_off(matBase, 176u)));    // how sharp, the second surface's share
    const float4 m192 = asfloat(matCb.Load4(fixed_off(matBase, 192u)));    // the dirt
    const float3 m208 = asfloat(matCb.Load3(fixed_off(matBase, 208u)));
    const float2 m224 = asfloat(matCb.Load2(fixed_off(matBase, 224u)));
    const float  m272 = asfloat(matCb.Load(fixed_off(matBase, 272u)));     // the cavities' share
    const float2 m288 = asfloat(matCb.Load2(fixed_off(matBase, 288u)));    // whose alpha counts

    // The object's palette: its fourth byte is the second surface's share, its third the dirt's.
    const Raw thing = raw_of(tables.y, 64u);
    ByteAddressBuffer thingBuf = thing.buffer();
    const uint kind = thingBuf.Load(thing.fixed(20u));
    const Raw kinds = raw_of(tables.x, 2848u);
    const uint2 kind_words = kinds.buffer().Load2(kinds.at((kind * 48u) | 12u));
    float2 marks = input.tc20.zw;
    [branch]
    if (!(m32.z != 0.0f) && thingBuf.Load(thing.fixed(36u)) == 0u)
    {
        const Raw palette = raw_of(tables.x, 448u);
        const uint w = palette.buffer().Load(palette.at((kind_words.x >> 16u) << 5u));
        marks = float2(float(w >> 24u), float((w >> 16u) & 255u)) * BYTE;
    }

    const bool first1 = m56 == 1.0f, second1 = m108.x == 1.0f;
    const float2 place0 = first1 ? input.tc0.xy : input.tc0.zw;
    float2 place1 = second1 ? input.tc0.xy : input.tc0.zw;
    place1 = float2(m108.y * place1.x, mad(-m108.z, 1.0f - place1.y, 1.0f));
    SamplerState samp67 = SamplerDescriptorHeap[67];
    SamplerState samp75 = SamplerDescriptorHeap[75];
    Texture2D<float4> shareTex  = ResourceDescriptorHeap[tex2.w];
    Texture2D<float4> colour0Tex = ResourceDescriptorHeap[tex0.x];
    Texture2D<float4> colour1Tex = ResourceDescriptorHeap[tex1.x];
    Texture2D<float4> dirtTex   = ResourceDescriptorHeap[tex2.x];
    const float4 shares = shareTex.Sample(samp67, m144.x == 1.0f ? input.tc0.xy : input.tc0.zw);
    const float4 texel0 = colour0Tex.Sample(samp75, place0);
    const float4 texel1 = colour1Tex.Sample(samp75, place1);
    const float4 dirt   = dirtTex.Sample(samp75, input.tc0.zw);

    // How much of the second surface shows.
    const float blue = m176.y != 1.0f || !(1.0f > marks.x) ? m160.z : marks.x;
    float height = mad(blue, shares.z, mad(m160.w, shares.w, mad(m160.x, shares.x, m160.y * shares.y)));
    height = m144.y != 0.0f ? 1.0f - height : height;
    const float up = saturate(mad(height, input.col1.x, input.col1.x));
    const float least = rcp(max(0.00100000005f, m176.x * m176.x));
    const float sharp = saturate(up * rcp(max(0.00999999978f, mad(1.0f - least, up, least))));
    const float most = select(1.0f > m176.y + marks.x, marks.x, min(m176.z, 3.0f * marks.x));
    float share = saturate(mad(sharp, most, m176.w));
    if (!(m288.x != 0.0f))
        share *= texel1.w;

    const float3 N = input.tc4, to_camera = -along(input.tc3);
    const bool has0 = !(texel0.w == 0.0f);
    Surface s = (Surface)0;
    [branch]
    if (quad_any(has0))
    {
        Pictures p;
        p.place = place0;
        p.T = first1 ? input.tc5 : input.tc7;
        p.B = first1 ? input.tc6 : input.tc8;
        p.normal = tex1.z;
        p.mask   = tex1.w;
        p.shine  = tex2.y;
        s = surface_of(matCb, matBase, 44u, 76u, 356u, tables.x, tex0.w, p, texel0.rgb, input.col0.rgb, input.col2.rgb, N, to_camera,
            input.tc9, m272);
        if (!has0)
            s = (Surface)0;
    }

    const bool has1 = !((m288.y != 0.0f || !(m288.x != 0.0f) ? texel1.w : texel0.w) == 0.0f);
    [branch]
    if (quad_any(has1))
    {
        Pictures p;
        p.place = place1;
        p.T = second1 ? input.tc5 : input.tc7;
        p.B = second1 ? input.tc6 : input.tc8;
        p.normal = tex2.z;
        p.mask   = tex1.y;
        p.shine  = tex0.z;
        const Surface t = surface_of(matCb, matBase, 96u, 124u, 436u, tables.x, tex0.w, p, texel1.rgb, input.col0.rgb, input.col2.rgb, N,
            to_camera, input.tc9, m272);
        if (has1)
        {
            const float m384 = asfloat(matCb.Load(fixed_off(matBase, 384u))), m464 = asfloat(matCb.Load(fixed_off(matBase, 464u)));
            const float deep0 = mad(saturate(s.detail), 2.0f, -1.0f), deep1 = mad(saturate(t.detail), 2.0f, -1.0f);
            const float shade = mad(mad(deep1, m464, -(m384 * deep0)), share, mad(deep0, m384, 1.0f));
            s.colour    = mad(share, t.colour - s.colour, s.colour) * shade;
            s.normal    = along(mad(max(0.0f, share - input.col1.y), t.normal - s.normal, s.normal));
            s.open      = mad(share, t.open - s.open, s.open);
            s.glow      = mad(share, t.glow - s.glow, s.glow);
            s.metal     = mad(share, t.metal - s.metal, s.metal);
            s.smooth    = mad(share, t.smooth - s.smooth, s.smooth);
            s.occlusion = mad(share, t.occlusion - s.occlusion, s.occlusion);
            s.reflect0  = mad(share, t.reflect0 - s.reflect0, s.reflect0);
        }
    }

    // The instance's tint, as bright as the surface is.
    s.colour = mad(mad(m32.y * brightness(s.colour), input.col3.rgb, -s.colour), m32.x * (s.open * input.col3.w), s.colour);

    // The dirt: its picture's colour, or that of a ramp of three by the picture's brightness.
    float3 dirt_colour = dirt.rgb;
    [branch]
    if (m224.y != 0.0f)
    {
        const Raw ramp_of = raw_of(tables.x, 1120u);
        const int ramp = asint(ramp_of.buffer().Load(ramp_of.at((kind_words.y & 0xffffu) << 3u)));
        if (ramp >= 0)
        {
            const Raw ramps = raw_of(tables.x, 1632u);
            ByteAddressBuffer rampBuf = ramps.buffer();
            const uint first = uint(ramp) * 36u;
            const float3 c0 = asfloat(rampBuf.Load3(ramps.at(first)));
            const float3 c1 = asfloat(rampBuf.Load3(ramps.at(first + 12u)));
            const float3 c2 = asfloat(rampBuf.Load3(ramps.at(first + 24u)));
            const float3 stops = asfloat(matCb.Load3(fixed_off(matBase, 240u)));
            const float lit = brightness(dirt.rgb);
            const float w0 = saturate(max(0.0f, lit - stops.x) * rcp(max(9.99999975e-5f, stops.y - stops.x)));
            const float w1 = saturate(max(0.0f, lit - stops.y) * rcp(max(9.99999975e-5f, stops.z - stops.y)));
            const float3 c = mad(c1 - c0, w0, c0);
            dirt_colour = mad(c2 - c, w1, c);
        }
    }
    const float there_is = 1.0f > marks.y ? marks.y : m192.x, painted = dirt.w * input.col0.w;
    const float much = select(m192.y == 0.0f, there_is * painted, saturate(m192.z * ((painted - 1.0f) + there_is)));
    [branch]
    if (!(much == 0.0f))
    {
        const float over = m208.x * much;
        if (!(m192.w == 0.0f))
        {
            const float3 base = mad(brightness(s.colour) - s.colour, over, s.colour);
            dirt_colour = select(0.5f > dirt_colour, dirt_colour * (base + base),
                mad(-(2.0f * (1.0f - dirt_colour)), 1.0f - base, 1.0f));
        }
        s.colour = mad(dirt_colour - s.colour, over, s.colour);
        s.smooth = saturate(mad(m208.y, much, s.smooth));
        s.metal  = saturate(mad(-m224.x, much, s.metal));
        s.glow  *= mad(-m208.z, much, 1.0f);
    }

    // The rain: the puddles' picture between two limits, on what faces up.
    float wet = 0.0f, dries = 0.0f;
    {
        const Raw weather = raw_of(tables.x, 1600u);
        ByteAddressBuffer rainBuf = weather.buffer();
        const uint limits = rainBuf.Load(weather.fixed(548u));
        [branch]
        if ((limits & 0x7fff7fffu) != 0u)
        {
            uint cameraBase;
            ByteAddressBuffer cameraCb = open_cbv(tables.y, 256u, cameraBase);
            const float2 camera = asfloat(cameraCb.Load2(fixed_off(cameraBase, 192u)));
            const uint levels = rainBuf.Load(weather.fixed(504u));
            Texture2D<float4> puddleTex = ResourceDescriptorHeap[view_slot(tables.x, 3136u)];
            SamplerState samp66 = SamplerDescriptorHeap[66];
            const float puddle = puddleTex.SampleLevel(samp66,
                mad(asfloat(rainBuf.Load(weather.fixed(536u))), input.tc3.xy - camera, 0.5f), 0.0f).x;
            const float low = half_lo(limits);
            const float lies = max(min(puddle, low), min(max(puddle, low), half_hi(limits)));
            const float faces = saturate(1.53846157f * (N.z - asfloat(rainBuf.Load(weather.fixed(232u)))));
            wet = ((lies * (1.0f - asfloat(thingBuf.Load(thing.fixed(0u))))) * faces) * (0.503921568f - half_hi(levels));
        }
        dries = asfloat(rainBuf.Load(weather.fixed(352u)));
    }
    const float wetness = wetness_of(wet, dries);

    const float occlusion = occlusion_here(frameBuf, frameBase, input.pos.w, s.occlusion - MIDDLE, N, to_camera);
    const float smooth = with_spread(frameBuf, frameBase, s.normal, s.smooth, asfloat(matCb.Load(fixed_off(matBase, 280u))));
    const float dither = mad(frame_noise(frame + 10u, input.pos.xy), 0.00784313772f, -0.00392156886f);

    // The material's class is one for a quad all of whose pixels are drawn: whether they glow together. At an edge each
    // pixel goes by itself.
    float2 quad = float2(s.glow, IsHelperLane() ? 1.0f : 0.0f);
    quad += QuadReadAcrossX(quad);
    quad += QuadReadAcrossY(quad);
    const bool glows = (quad.y != 0.0f ? s.glow : quad.x) > 0.0f;

    uint sizeBase;
    ByteAddressBuffer viewBuf = open_raw(tables.y, 160u, sizeBase);
    const float2 picture = asfloat(viewBuf.Load2(fixed_off(sizeBase, 68u)));

    PSOutput output;
    output.rt0 = float4(saturate(1.0f - s.metal) * s.colour, glows ? 0.0196078438f : 0.0f);
    output.rt1 = float4(1.0f - smooth, packed_normal(s.normal));
    output.rt2 = float4(reflectance_of(frameBuf, frameBase, s.colour, s.metal, saturate(mad(s.reflect0, 0.0399999991f, 0.0399999991f))),
        glows ? s.glow : 0.5f);
    output.rt3 = float4(saturate(occlusion + dither), saturate(dither + wetness), two_bytes(kind));
    output.rt4 = motion_of(input.tc19, input.pos.xy, picture);
    return output;
}
