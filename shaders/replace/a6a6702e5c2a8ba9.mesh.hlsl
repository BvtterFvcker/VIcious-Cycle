// build: -enable-16bit-types
// a6a6702e5c2a8ba9, mesh: the grass (paired with pixel 43fc2af1).
//
// User data: ud[2].x table A, .y table B, .z table C; ud[3].y how the draw is cut into groups (work_of_whole). The
// vertices' bytes at the root view t3.
//
// A tuft stands where its record says, upright on the ground, and bows to the wind: to the wind of now, and to the last
// frame's (for the pixels' motion). The wind is A 0x380: 680 bytes for now, as many behind them for the last frame.
//
// The group tells the card its own counts, known before any vertex is worked on. The directions go to the pixel
// rounded to half floats.
#define USER_ZERO 17
#include "user_rows.hlsli"

ByteAddressBuffer t_tables : register(t252, space1);     // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);     // per slot, the raw view's shift
ByteAddressBuffer t_vertices : register(t3, space1);
SamplerState s_gather : register(s0);

#include "mesh_views.hlsli"
#include "static_mesh.hlsli"
#include "wind_field.hlsli"


struct Vertex
{
    linear float clip : SV_ClipDistance0;
    noperspective float4 pos : SV_Position;
    nointerpolation uint4 tc0 : TEXCOORD0;    // in halves: tint and how much of the tuft is there, the ground's direction, the side
    linear float4 tc1 : TEXCOORD1;            // normal, how fast the wind is
    linear float4 tc2 : TEXCOORD2;            // tangent, how level the ground is
    linear float2 tc4 : TEXCOORD4;            // last frame's place, in pixels
    linear float2 tc5 : TEXCOORD5;            // the place in the pictures
    linear float3 tc6 : TEXCOORD6;            // place
    linear float tc7 : TEXCOORD7;             // last frame's w
};

// What the steps below have in common.
struct Meadow
{
    uint table;
    Bytes settings, kinds, wind;
    uint kind;                      // where the tuft's kind begins
};

// ---- The ground ----

// Its direction, from tiles of 512 metres: a picture for near by, one for far away.
float3 ground_at(Meadow m, float2 place, float far)
{
    float3 way = float3(0.0f, 0.0f, 1.0f);
    const int count = int(m.kinds.word(m.kind + 0x88u));
    for (int i = 0; i < count; ++i)
    {
        const uint4 tile = m.kinds.b.Load4(m.kinds.v.fixed(m.kind + 0x8cu + (uint(i) << 4u)));   // its place, its two pictures
        const float2 own = mad(-512.0f, float2(int2(tile.xy)), place);
        const float2 part = float2(0.001953125f * own.x, mad(-0.001953125f, own.y, 1.0f));
        if ((tile.z | tile.w) == 0u || any(saturate(part) != part))
            continue;
        const float2 uv = mad(float2(0.00194549561f, -0.00194549561f), own, float2(0.001953125f, 0.998046875f));
        float3 beyond = way;
        if (tile.z != 0u)
        {
            const float2 n = mad(numbered(tile.z, EVEN, uv, 0.0f).xy, 2.0f, -1.0f);
            way = float3(n.x, -n.y, sqrt(max(mad(-n.x, n.x, mad(-n.y, n.y, 1.0f)), 0.0001f)));
        }
        if (tile.w != 0u)
        {
            const float2 n = mad(numbered(tile.w, EVEN, uv, 0.0f).xy, 2.0f, -1.0f);
            beyond = float3(n, sqrt(max(mad(-n.x, n.x, mad(-n.y, n.y, 1.0f)), 0.0001f)));
            const float2 fade = m.settings.two(0xa4u);   // from where, over how much
            way = select(tile.z == 0u, beyond, select(fade.y <= 0.0f, way, mad(saturate((far - fade.x) * rcp(fade.y)), beyond - way, way)));
        }
        break;
    }
    return way;
}

// ---- How a tuft bows to it ----

// Chance numbers, 24 bits by 24 at a time.
uint4 stirred(uint4 k)
{
    [unroll]
    for (uint round = 0u; round < 2u; ++round)
    {
        k ^= round != 0u ? k >> 12u : 0u;
        k.x += low24(k.y) * low24(k.w);
        k.y += low24(k.x) * low24(k.z);
        k.z += low24(k.x) * low24(k.y);
        k.w += low24(k.y) * low24(k.z);
    }
    return k;
}
uint4 drawn_on(uint4 k)
{
    return uint4(low24(k.x), low24(k.y), low24(k.z), low24(k.w)) * 0x00c083c5u + 0x3c6ef35fu;
}

// Bits of a tuft's flutter that hold for both frames.
struct Tuft
{
    float3 place, top;        // where it stands; the way it grows
    float height;             // of this vertex in the mesh
    uint chance;
    float soft;               // how easily this vertex gives way
};

struct Bow
{
    float3 way;               // of the wind: length 1, or 0
    float speed, much;
};

Bow bow_at(Meadow m, uint frame, Bytes looks, uint line_, Tuft tuft, float3 wind)
{
    Bow r;
    const float d = dot(wind, wind);
    r.way = select(d > LEAST, wind * rsqrt(d), 0.0f);
    r.speed = sqrt(d);
    r.much = 0.0f;
    [branch]
    if (looks.word(0x7cu) == 0u)
        return r;

    const float4 l0 = looks.four(0x80u);      // from which speed to which it flutters, how fast in still air and in a storm
    const float4 l1 = looks.four(0x90u);      // how much in each, how far the soft ones run ahead, -
    const float time = bytes_at(m.table, 0x6e0u).one(frame != 0u ? 0x60cu : 0x608u) * 0.159154937f;

    // Two looks at the noise from a place of the tuft's own, along a way of its own.
    const uint4 k = stirred(drawn_on(uint4(asuint(tuft.top + tuft.place), tuft.chance)));
    const uint4 k2 = stirred(drawn_on(k));
    const float2 start = float2(low24(k.x), low24(k.y)) * 5.96046448e-8f;
    float2 along = mad(float2(low24(k2.x), low24(k2.y)), 1.1920929e-7f, -1.0f);
    along *= rsqrt(dot(along, along));
    const float2 rate = 0.01f * l0.zw;
    const float2 run = mad(l1.z, rate * (1.0f - tuft.soft), rate * time);
    Texture2D<float4> noise = ResourceDescriptorHeap[table_word(m.table, 0xf00u)];
    const SamplerState how = sampler_of(NOISE);
    const float still = l1.x * noise.SampleLevel(how, mad(run.x, along, start), 0.0f).z;
    const float storm = l1.y * noise.SampleLevel(how, mad(run.y, along, start), 0.0f).z;
    Texture1D<float4> curve = ResourceDescriptorHeap[line_];
    const float share = curve.SampleLevel(sampler_of(EVEN), share_of(r.speed, l0.x, l0.y), 0.0f).x;
    const float gives = (l1.w + 1.0f) * tuft.soft * mad(share, storm - still, still);
    r.much = select(gives != 0.0f, gives * rcp(l1.w + tuft.soft), 0.0f);   // (its foot does not move, whatever the rest is)

    [branch]
    if ((m.settings.word(0u) & 4u) == 0u)
    {
        // Waves that run over the meadow with the steady wind: the picture's three channels one after the other.
        const float4 s0 = m.settings.four(0xdcu);     // from which speed, the picture's scale, how fast, how strong
        const float3 s1 = m.settings.three(0xecu);    // how the strength goes with the height, the wind's share of the way, the flutter's
        const float3 steady = m.wind.three(frame + 0xa0u);
        const float2 height = m.kinds.two(m.kind + 0x80u);
        r.way = unit(mad(s1.y, r.way - steady, steady));
        const float turns = time * 0.159154937f;
        float s, c;
        sincos((turns - trunc(turns)) * 6.28318548f, s, c);
        const float3 t = seen(m.table, 0xfe0u, AROUND, mad(s0.y, tuft.place.xy, -(steady.xy * (s0.z * time)))).xyz;
        const float wave = mad(mad(mad(s, 0.5f, 0.5f), t.z - t.y, t.y - t.x), mad(c, 0.5f, 0.5f), t.x);
        const float up = exp2(log2(share_of(tuft.height, height.x, height.y)) * mad(s1.x, wave, 1.0f));
        const float strong = wave * share_of(r.speed, mad(s0.x, l0.y - l0.x, l0.x), l0.y) * up * s0.w;
        r.much = mad(s1.z, r.much - strong, strong);
    }
    return r;
}

// A number of 0 to 1 as a half, to the nearest one.
uint half_of(float v)
{
    const uint bits = asuint(v);
    return f32tof16(asfloat((bits + 0xfffu + (bits >> 13u & 1u)) & 0xffffe000u));
}

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    // Table B: the draw's record, the tufts, the meshlets, the screen; the instances' words, the camera, the map of what
    // is cut; the flutter's curve, the matrices.
    const uint list = tables.y >> 5u << 2u;
    const uint4 words = t_tables.Load4(list + 4u);
    const uint3 more = t_tables.Load3(list + 20u);
    const uint2 rest = t_tables.Load2(list + 32u);

    const Work work = work_of_whole(meshlets_of(words.z), tables.x, user_row(3u).y, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    // The vertex.
    const uint i = work.vertex;
    const uint4 forms = t_vertices.Load4(0u);     // place, colour, axes, place in the pictures
    const float3 p = place_in_mesh(t_vertices, forms.x, i);
    const float4 colour = colour_of(t_vertices, forms.y, i);
    const uint axes = t_vertices.Load(attribute(forms.z, i));
    const float3 own_n = normal_in(axes), own_t = tangent_in(axes, own_n);
    const float3 second = colour_in(t_vertices.Load(attribute(t_vertices.Load(0x30u), i))).xyz;

    // The tuft: its patch and its kind, its place in the patch's box, its size, its lean, its side.
    const Bytes draw = bytes_of(raw_view(words.x)), records = bytes_at(tables.x, 0xb20u);
    const uint record = draw.word(0x14u) * 48u;
    const uint patch_at = records.word_at(record | 8u) >> 16u << 6u;
    Meadow m;
    m.table = tables.x;
    m.settings = bytes_at(tables.x, 0x9e0u);
    m.kinds = bytes_at(tables.x, 0x780u);
    m.wind = bytes_at(tables.x, 0x380u);
    m.kind = (records.word_at(record + 24u) >> 16u) * 0x390u;
    const uint word = bytes_of(raw_view(more.x)).word_at(work.instance << 2u);
    const Bytes tufts = bytes_of(raw_view(words.y)), patches = bytes_at(tables.x, 0x3a0u), sides = bytes_at(tables.x, 0x100u);
    const uint4 tuft = tufts.b.Load4(tufts.v.fixed((word & 0xffffu) << 4u));
    const float3 place = mad(float3(tuft.x & 0xffffu, tuft.x >> 16u, tuft.y & 0xffffu) * 1.52590219e-5f,
                             patches.three(patch_at + 12u), patches.three(patch_at));
    const float2 sizes = patches.two(patch_at + 28u);
    const float tall = max(0.0f, mad(float(tuft.z >> 24u) * 0.00392156886f, sizes.y - sizes.x, sizes.x));
    const float wide = m.kinds.word(m.kind + 0x7cu) == 0u ? tall : 1.0f;
    const uint side_at = (tuft.w >> 8u & 255u) % 72u * 48u;
    const float2 lean = mad(float2(tuft.y >> 16u & 255u, tuft.y >> 24u), 0.00784313772f, -1.0f);
    const float lean2 = mad(lean.x, lean.x, lean.y * lean.y);
    const float up2 = max(mad(-lean.x, lean.x, mad(-lean.y, lean.y, 1.0f)), 0.0001f), up = sqrt(up2);
    // The turn that brings the upright to the lean, about the axis across both; and the tuft's three axes through it.
    float3 turn_x = float3(1.0f, 0.0f, 0.0f), turn_y = float3(0.0f, 1.0f, 0.0f), turn_z = float3(0.0f, 0.0f, 1.0f);
    if (up < 1.0f)
    {
        const float2 about = float2(-lean.y, lean.x) * rsqrt(lean2), rise = about * sqrt(lean2);
        const float back = 1.0f - up, both = about.x * back * about.y;
        turn_x = float3(mad(about.x * about.x, back, up), both, -rise.y);
        turn_y = float3(both, mad(about.y * about.y, back, up), rise.x);
        turn_z = float3(rise.y, -rise.x, up);
    }
    const float3 s0 = sides.three(side_at), s1 = sides.three(side_at + 16u), s2 = sides.three(side_at + 32u);
    const float3 a0 = mad(s0.z, turn_z, mad(s0.y, turn_y, s0.x * turn_x));
    const float3 a1 = mad(s1.z, turn_z, mad(s1.y, turn_y, s1.x * turn_x));
    const float3 a2 = mad(s2.z, turn_z, mad(s2.y, turn_y, s2.x * turn_x));
    const float height = tall * p.z;
    const float3 foot = mad(wide * p.y, a1, wide * p.x * a0);
    const float3 stands = float3(foot.xy + place.xy, mad(height, a2.z, foot.z) + place.z);

    // Not where the map says it is cut.
    const float around = m.settings.one(0x80u);
    const float4 map = m.settings.four(0x84u);        // its middle, how it is shifted
    const float2 from_middle = (stands.xy - map.xy) * rcp(around * 0.5f);
    const float edge = rcp(10.0f * rcp(around));   // (0 for a map of no size: all of it is cut)
    const float2 in_map = mad(-(mad(10.0f, rcp(around), -1.0f) + abs(from_middle)), edge, 1.0f);
    bool cut = false;
    [branch]
    if (edge == 0.0f || min(in_map.x, in_map.y) > 0.0f)
    {
        Texture2D<float4> cuts = ResourceDescriptorHeap[more.z];
        const float4 c = cuts.SampleLevel(sampler_of(AROUND), float2(mad(0.5f, from_middle.x, map.z + 0.5f), mad(-0.5f, from_middle.y, 0.5f - map.w)), 0.0f);
        cut = !((any(c.xy != 0.0f) || c.w != 0.0f) && (any(c.xyz != 1.0f) || c.w != 0.0f));
    }

    // The ground there, and the axes of a tuft that stands on it.
    const View camera = raw_view(more.y), screens = constant_view(rest.y);
    const ByteAddressBuffer camera_bytes = camera.buffer(), screen_bytes = screens.buffer();
    const Four to_camera = four_at(camera_bytes, camera, 0u);
    const float3 far = through(screen_bytes, screens, 0u, to_camera.through(stands).xyz).xyz;
    const float3 ground = ground_at(m, stands.xy, sqrt(dot(far, far)));
    const Bytes looks = bytes_of(constant_view(table_word(tables.z, 0u)));
    const float4 look = looks.four(0xa0u);        // how strong the wake is, the shade by the level ground, how far a tuft leans with the ground, how the wind shows
    const float3 axis_z = unit(float3(mad(look.z, ground.xy, a2.xy), a2.z));
    const float3 axis_y = cross_of(axis_z, a0), axis_x = cross_of(axis_y, axis_z);

    // The wind, now and in the last frame, and how the tuft stands in it.
    const uint flags = m.settings.word(0u);
    Tuft t;
    t.place = place;
    t.top = a2;
    t.height = p.z;
    // (its bits count: a byte over 255 to the last bit, as the console's and the driver's own unpacking have it)
    const float drawn = (flags & 2u) != 0u ? colour.w : colour.y, drawn_byte = round(drawn * 255.0f);
    t.chance = asuint((forms.y & 15u) == 6u ? mad(drawn_byte, 0.00392156886f, drawn_byte * -2.3191758e-10f) : drawn);
    t.soft = (flags & 2u) != 0u ? second.z : colour.z;
    const Bow now = bow_at(m, 0u, looks, rest.x, t, wind_at(m.table, m.wind, 0u, look.x, stands));
    const Bow then = bow_at(m, LAST_FRAME, looks, rest.x, t, wind_at(m.table, m.wind, LAST_FRAME, look.x, stands));
    const float3 grows = unit(mad(now.much, now.way, a2)), grew = unit(mad(then.much, then.way, a2));
    float3 at = mad(height, grows, foot) + place;
    const float3 was = mad(height, grew, foot) + place;
    if (cut)
        at.z = -5001.0f;

    const float3 n = mad(own_n.z, axis_z, mad(own_n.y, axis_y, own_n.x * axis_x));
    const float3 along = mad(own_t.z, axis_z, mad(own_t.y, axis_y, own_t.x * axis_x));
    // (the ground's direction, folded: the lean and the ground's own)
    float3 below = float3(mad(look.z, ground.xy, lean), up);
    below *= rsqrt(mad(below.x, below.x, mad(below.y, below.y, up2)));
    below *= rcp(abs(below.x) + abs(below.y) + abs(below.z));
    const float2 folded = below.xy + select(below.xy >= 0.0f, saturate(-below.z), -saturate(-below.z));
    const float3 paint = float3(tuft.zzz >> uint3(0u, 8u, 16u) & 255u) * 0.00392156886f;
    const float3 tint = mad(mad(paint, paint, -1.0f), second.x, 1.0f);

    const float4 clip = through(screen_bytes, screens, 0x160u, to_camera.through(at).xyz);
    const float4 last = through(screen_bytes, screens, 0x1a0u, through(camera_bytes, camera, 0x40u, was).xyz);
    const Bytes screen = bytes_of(raw_view(words.w));
    const float2 light = m.settings.two(0xccu);       // from which speed to which the wind shows in the light

    Vertex v;
    v.clip = at.z < -5000.0f ? -1.0f : 0.0f;
    v.pos = clip;
    v.tc0.x = half_of(tint.x) | half_of(tint.y) << 16u;
    v.tc0.y = half_of(tint.z) | half_of(float(word >> 16u & 255u) * 0.00392156886f) << 16u;
    v.tc0.z = half_of(mad(folded.x, 0.5f, 0.5f)) | half_of(mad(folded.y, 0.5f, 0.5f)) << 16u;
    v.tc0.w = third_axis_side(axes) < 0.0f ? 0xbc000000u : 0x3c000000u;
    v.tc1 = rounded(float4(unit(n), (flags & 8u) != 0u ? 0.0f : look.w * m.settings.one(0xd8u) * share_of(now.speed, light.x, light.y)));
    v.tc2 = rounded(float4(unit(along), look.y * (ground.z - 0.5f)));
    v.tc4 = last.xy * float2(0.5f, -0.5f) * screen.two(0x44u);
    v.tc5 = picture_place(t_vertices, forms.w, i);
    v.tc6 = at;
    v.tc7 = last.w;
    vertices[lane] = v;
}
