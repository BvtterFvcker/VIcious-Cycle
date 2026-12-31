// 38ad582f523fd7cf, mesh: the strips that cables and wires are drawn as (paired with pixel d42a2d8a9d2c954a).
//
// User data: ud[2].x table A, .y table B, .z table C. The vertices' bytes at the root view t3.
//
// A cable is a line of points, each there twice: a radius with a sign, by which the point goes out to one side of the
// line, square to the look, never less than about a pixel wide. The wind moves what hangs loose, and all of it is
// worked out a second time as it lay last frame, for the motion.
//
// The group tells the card its own counts, known from the meshlet's head before any vertex is worked on. The places
// are made in the console's own order of steps, so that they are the same whoever draws them.
#define USER_ZERO 16
#include "user_rows.hlsli"

ByteAddressBuffer t_tables : register(t252, space1);     // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);     // per slot, the raw view's shift
ByteAddressBuffer t_vertices : register(t3, space1);

#include "mesh_views.hlsli"

struct Vertex
{
    linear float4 tc0 : TEXCOORD0;   // tint, the dither of the level of detail
    linear float2 tc1 : TEXCOORD1;   // metal, smoothness
    linear float2 tc5 : TEXCOORD5;   // half the width in last frame's pixels, with the side's sign and without
    linear float3 tc2 : TEXCOORD2;   // out of the strip
    linear float3 tc3 : TEXCOORD3;   // across it
    linear float3 tc8 : TEXCOORD8;   // along the cable
    linear float4 tc4 : TEXCOORD4;   // place seen from the camera, how much of the width is the cable's own
    linear float2 tc6 : TEXCOORD6;   // across the strip (-1 to 1), along it
    linear float4 tc7 : TEXCOORD7;   // last frame's place, in pixels
    noperspective float4 pos : SV_Position;
};

// The sine of whole turns.
float2 sine(float2 turns)
{
    return sin((turns - trunc(turns)) * 6.28318548f);
}

// Where the wind moves a loose point: `wind` its phase and its strength, by the cable's own two phases.
float3 sway(float4 wind, float2 phase, float reach)
{
    const float2 swing = sine(sine(wind.xy + phase) * (reach * wind.zw) * 0.15915494f);
    return float3(swing, mad(swing.x, swing.x, swing.y * swing.y));
}

// Half the strip's width at `place`, in pixels (x) and in the scene (y): the radius times the pixels that a length
// of 1 there takes, half a pixel more where it is a pixel wide.
float2 strip(float3 place, float3 forward, float scale, float radius)
{
    const float away = mad(-place.z, forward.z, mad(place.x, -forward.x, -(forward.y * place.y)));
    const float pixels = scale * rcp(max(0.00999999978f, away));
    const float wide = radius * pixels;
    const float more = mad(0.5f, saturate(wide), wide);
    return float2(more, more * rcp(max(9.99999994e-9f, pixels)));
}

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint i : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    // Table B: the draw's record, the meshlets, the screen, the object's matrices; the camera, the cable's reach.
    const uint b_list = tables.y >> 5u << 2u;
    const uint4 b_words = t_tables.Load4(b_list);
    const uint2 b_more = t_tables.Load2(b_list + 16u);

    const Meshlets meshlets = meshlets_of(b_words.y);
    const uint2 head = meshlets.head(group.x < meshlets.count() ? group.x : 0u);
    const uint vertex_count = vertices_in(head.x), triangle_count = triangles_in(head.x);
    SetMeshOutputCounts(vertex_count, triangle_count);

    if (i < triangle_count)
    {
        const uint3 corners = meshlets.corners(head, i);
        // (one with a corner the meshlet does not have is no triangle)
        triangles[i] = any(corners >= vertex_count) ? uint3(0u, 0u, 0u) : corners;
    }
    if (i >= vertex_count)
        return;

    const uint index = meshlets.vertex(head, i);

    // The vertex: its place, colour or phase, direction, radius and looseness, place in the picture.
    const uint4 forms = t_vertices.Load4(0u);
    const uint picture_form = t_vertices.Load(16u);
    const float3 position = t_vertices.Load<float3>(attribute(forms.x, index));
    const uint along_at = attribute(forms.z, index), colour_at = attribute(forms.y, index);
    float3 along;
    [branch]
    if ((forms.z & 15u) == 7u)
    {
        const uint bits = t_vertices.Load(along_at);
        const float3 part = float3(bits & 1023u, bits >> 10u & 1023u, bits >> 20u & 1023u) * 9.765625e-4f;
        along = part + part * 9.77517106e-4f;
    }
    else
    {
        along = t_vertices.Load<float3>(along_at);
    }
    float3 colour;   // (two phases, and how much of the second tint)
    [branch]
    if ((forms.y & 15u) == 6u)
    {
        const uint bits = t_vertices.Load(colour_at);
        const float3 part = float3(bits & 255u, bits >> 8u & 255u, bits >> 24u) * 3.90625e-3f;
        colour = part + part * 3.92156886e-3f;
    }
    else
    {
        colour = t_vertices.Load<float4>(colour_at).xyw;
    }
    const float2 shape = t_vertices.Load<float2>(attribute(forms.w, index));
    const float2 picture = t_vertices.Load<float2>(attribute(picture_form, index));
    const float radius_seen = abs(shape.x), side = 0.0f < shape.x ? 1.0f : -1.0f;

    const View object = raw_view(b_words.w), camera = constant_view(b_more.x);
    const View cable = constant_view(table_word(tables.z, 0u));
    const ByteAddressBuffer object_bytes = object.buffer(), camera_bytes = camera.buffer(), cable_bytes = cable.buffer();
    const View frame = raw_view(table_word(tables.x, 0x6e0u));
    const ByteAddressBuffer frame_bytes = frame.buffer();

    const float4 cable0 = cable_bytes.Load<float4>(cable.fixed(0u));
    const float4 tint0 = cable_bytes.Load<float4>(cable.fixed(16u)), tint1 = cable_bytes.Load<float4>(cable.fixed(32u));
    const float4 cable3 = cable_bytes.Load<float4>(cable.fixed(48u));
    const float4 scale = frame_bytes.Load<float4>(frame.fixed(204u));
    const float zoom = camera_bytes.Load<float>(camera.fixed(0x54u)), last_zoom = camera_bytes.Load<float>(camera.fixed(0x134u));
    const float3 forward = camera_bytes.Load<float3>(camera.fixed(0xa0u));
    const float radius = cable0.x * scale.y;

    // The object's settings say whether the wind takes it.
    const View draw = raw_view(b_words.x), records = raw_view(table_word(tables.x, 0xb20u));
    const View settings = raw_view(table_word(tables.x, 0x3e0u));
    const uint record = draw.buffer().Load(draw.fixed(0x14u)) * 48u;
    const uint setting = records.buffer().Load(records.at(record)) >> 16u << 3u;
    const bool loose = settings.buffer().Load(settings.fixed(setting)) != 0u;

    const float3 n = unit(along);
    const float3 m0 = object_bytes.Load<float3>(object.fixed(0u)), m1 = object_bytes.Load<float3>(object.fixed(16u));
    const float3 m2 = object_bytes.Load<float3>(object.fixed(32u)), m3 = object_bytes.Load<float3>(object.fixed(48u));
    float3 T = mad(m2, n.z, mad(m1, n.y, m0 * n.x));
    float3 P = mad(m2, position.z, mad(m1, position.y, mad(m0, position.x, m3)));
    const float3 l0 = object_bytes.Load<float3>(object.fixed(64u)), l1 = object_bytes.Load<float3>(object.fixed(80u));
    const float3 l2 = object_bytes.Load<float3>(object.fixed(96u)), l3 = object_bytes.Load<float3>(object.fixed(112u));
    const float3 last_T = mad(l2, n.z, mad(l1, n.y, l0 * n.x));
    float3 last_P = mad(l2, position.z, mad(l1, position.y, mad(l0, position.x, l3)));
    [branch]
    if (loose)
    {
        const float4 wind = frame_bytes.Load<float4>(frame.fixed(220u)), last_wind = frame_bytes.Load<float4>(frame.fixed(284u));
        P = mad(sway(wind, colour.xy, cable0.z), shape.y, P);
        last_P = mad(sway(last_wind, colour.xy, cable0.z), shape.y, last_P);
    }

    const float reach = radius * radius_seen;
    const float half_width = strip(P, forward, scale.x * zoom, reach).y * side;
    P = mad(unit(cross_of(P, T)), half_width, P);
    const float2 last_strip = strip(last_P, forward, scale.x * last_zoom, reach);
    last_P = mad(unit(cross_of(last_P, last_T)), last_strip.y * side, last_P);

    const View screen = raw_view(b_words.z), reach_view = constant_view(b_more.y);
    const float2 size = screen.buffer().Load<float2>(screen.fixed(0x44u));
    const float far = reach_view.buffer().Load<float>(reach_view.fixed(0u));

    // How much of the strip is cable, and how much of it is left at that distance.
    const float away = -mad(P.z, forward.z, mad(P.x, forward.x, P.y * forward.y));
    const float widest = max(away * rcp(size.y * zoom), reach);
    const float cover = widest == 0.0f ? 0.0f : reach * rcp(widest);
    const float gone = saturate((sqrt(dot(P, P)) - 0.100000001f * far) * rcp(0.649999976f * far));
    const float left = mad(-(gone * gone), mad(-2.0f, gone, 3.0f), 1.0f);

    const float3 out_of = unit(cross_of(P, T));
    const float4 last_place = through(camera_bytes, camera, 0x1a0u, last_P);

    Vertex v;
    v.tc0 = float4(mad(tint1.xyz - tint0.xyz, colour.z, tint0.xyz),
                   max(0.5f * left, scale.w * max(cable0.y * scale.z * left, cover)));
    v.tc1 = cable3.yz;
    v.tc5 = float2(last_strip.x * side, last_strip.x);
    v.tc2 = out_of;
    v.tc3 = unit(cross_of(out_of, T));
    v.tc8 = T;
    v.tc4 = float4(P, cover);
    v.tc6 = float2(sign(shape.x) * picture.x, cable3.x * picture.y);
    v.tc7 = float4(last_place.xy * float2(0.5f, -0.5f) * size, last_place.zw);
    v.pos = through(camera_bytes, camera, 0x160u, P);
    vertices[i] = v;
}
