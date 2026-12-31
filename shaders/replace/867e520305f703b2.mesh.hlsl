// build: -enable-16bit-types
// 867e520305f703b2, mesh: the wheels of vehicles, the same one drawn at several places.
//
// User data: ud[2].x table A, .y table B; ud[3].y how the draw is cut into groups. The vertices' bytes at the root view
// t3.
//
// One meshlet of one wheel a group; the group tells the card its own counts, known before any vertex is worked on.
// Colours, the place from the camera and the directions go to the pixel rounded to half floats.
#define USER_ZERO 17
#define ROUNDS_TWICE
#include "user_rows.hlsli"

ByteAddressBuffer t_tables : register(t252, space1);     // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);     // per slot, the raw view's shift
ByteAddressBuffer t_vertices : register(t3, space1);

#include "mesh_views.hlsli"
#include "static_mesh.hlsli"
#include "boned_mesh.hlsli"

struct Vertex
{
    noperspective float4 pos : SV_Position;
    linear float4 col0 : COLOR0;                // the vertex' colour the paint asks for, or its layer
    linear float4 col1 : COLOR1;                // the second colour
    nointerpolation uint col3 : COLOR3;         // two bytes: the part's paint and dirt
    nointerpolation uint tc20 : TEXCOORD20;
    linear float4 tc0 : TEXCOORD0;              // places in the pictures: the first two
    linear float2 tc1 : TEXCOORD1;              // the third
    linear float2 tc2 : TEXCOORD2;              // the fourth
    linear float3 tc3 : TEXCOORD3;              // place from the camera
    linear float none3 : TEXCOORD60;
    linear float3 tc4 : TEXCOORD4;              // normal
    linear float none4 : TEXCOORD61;
    linear float3 tc13 : TEXCOORD13;            // normal in the mesh
    linear float none13 : TEXCOORD62;
    linear float4 tc5 : TEXCOORD5;              // tangent, the third axis' side
    linear float4 tc6 : TEXCOORD6;              // third axis; the turn of the metal's grain about the normal, in half turns
    linear float3 tc10 : TEXCOORD10;            // place in the mesh
    linear float none10 : TEXCOORD63;
    linear float4 tc19 : TEXCOORD19;            // last frame's place, in pixels
    linear float4 tc23 : TEXCOORD23;            // the wheel's own numbers: a word of its place, which, whether mirrored, a word
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    const uint cut = user_row(3u).y;
    // Table B: the draw, its record, where last frame's matrices begin, -, the meshlets, the wheels' places, the wheels,
    // the screen, where this frame's matrices begin, -, how far each rolled, the parts, the camera.
    const uint list = tables.y >> 5u << 2u;
    const uint3 words = t_tables.Load3(list);
    const uint4 more = t_tables.Load4(list + 16u);
    const uint begins_word = t_tables.Load(list + 32u);
    const uint3 rest = t_tables.Load3(list + 40u);

    const Meshlets meshlets = meshlets_of(more.x);
    const uint turn = group.x / meshlets.count();
    const bool by_list = (cut & 0x10000000u) != 0u;
    uint meshlet = group.x - turn * meshlets.count(), which = turn;
    [branch]
    if (by_list)
    {
        const uint found = listed(cut & 1023u, (cut >> 6u & 0x1ffff0u) + group.x);
        meshlet = found & 0xffffu;
        which = found >> 16u;
    }
    const Work work = work_in(meshlets, meshlet, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    // The vertex as its mesh stores it.
    const uint i = work.vertex;
    const uint4 forms = t_vertices.Load4(0u);        // place, colour, axes, first place in the pictures
    const uint second = t_vertices.Load(0x10u);
    const uint4 other = t_vertices.Load4(0x2cu);     // the grain's direction, second and third colour, third place in the pictures
    const uint fourth = t_vertices.Load(0x3cu);
    const float4 colour0 = colour_of(t_vertices, forms.y, i), colour1 = colour_in(t_vertices.Load(attribute(other.y, i)));
    const uint axes = t_vertices.Load(attribute(forms.z, i));
    float3 p = place_in_mesh(t_vertices, forms.x, i), n = normal_in(axes), t = tangent_in(axes, n);
    float3 grain = direction_in(t_vertices.Load(attribute(other.x, i)));
    const float side = third_axis_side(axes);

    vertices[lane].tc20 = 0u;
    vertices[lane].none3 = 0.0f;
    vertices[lane].none4 = 0.0f;
    vertices[lane].none13 = 0.0f;
    vertices[lane].none10 = 0.0f;
    vertices[lane].tc0 = float4(picture_place(t_vertices, forms.w, i), picture_place(t_vertices, second, i));
    vertices[lane].tc1 = picture_place(t_vertices, other.w, i);
    vertices[lane].tc2 = picture_place(t_vertices, fourth, i);

    // The wheel: which place it is at, and whether it is the mirrored one of a pair.
    const View wheels = raw_view(more.z), places = raw_view(more.y), camera = constant_view(rest.z);
    const ByteAddressBuffer wheel_bytes = wheels.buffer(), place_bytes = places.buffer(), camera_bytes = camera.buffer();
    const uint wheel = wheel_bytes.Load(wheels.at(which * 24u)), at = (wheel & 255u) * 128u, number = wheel & 255u;
    const float mirror = (wheel & 0x100u) != 0u ? -1.0f : 1.0f;
    p.x *= mirror;
    n.x *= mirror;
    t.x *= mirror;
    grain.x *= mirror;
    vertices[lane].tc13 = rounded(n);
    vertices[lane].tc10 = p;
    const float4 r0 = place_bytes.Load<float4>(places.fixed(at)), r1 = place_bytes.Load<float4>(places.fixed(at + 16u));
    const float4 r2 = place_bytes.Load<float4>(places.fixed(at + 32u)), l0 = place_bytes.Load<float4>(places.fixed(at + 48u));
    const float4 l1 = place_bytes.Load<float4>(places.fixed(at + 64u)), l2 = place_bytes.Load<float4>(places.fixed(at + 80u));

    vertices[lane].tc23 = float4(place_bytes.Load<float>(places.fixed(at + 96u)), float(number), mirror < 0.0f ? 1.0f : 0.0f,
                    wheel_bytes.Load<float>(wheels.at(which * 24u + 16u)));

    // Its parts' matrices, now and last frame; a wheel may have its own.
    const View draw = raw_view(words.x);
    const View maps = raw_view(table_word(tables.x, 0xac0u)), rows = raw_view(table_word(tables.x, 0xa0u));
    const View own_now = raw_view(begins_word), own_last = raw_view(words.z);
    const uint2 own = uint2(own_now.buffer().Load(own_now.fixed(number << 2u)), own_last.buffer().Load(own_last.fixed(number << 2u)));
    const uint2 first = select(own == ~0u, draw.buffer().Load2(draw.fixed(0x30u)), own);
    const ByteAddressBuffer row_bytes = rows.buffer();
    Shares shares = shares_of(t_vertices, i, true);
    shares.part = matrices_of(draw, maps, shares.part);
    const Rows now = blended(row_bytes, rows, shares, first.x), before = blended(row_bytes, rows, shares, first.y);

    // It rolled since last frame.
    const View rolls = raw_view(rest.x);
    const float roll = rolls.buffer().Load<float>(rolls.fixed(number << 2u));
    float s, c;
    sincos((roll * 0.159154937f - trunc(roll * 0.159154937f)) * 6.28318548f, s, c);
    const float3 rolled = float3(p.x, mad(c, p.y, -(s * p.z)), mad(c, p.z, s * p.y));

    const float3 N = now.turned(n), T = now.turned(t), B = cross_of(T, N) * side;
    const float3 G = now.turned(grain), q = now.place(p), q_last = before.place(rolled);
    const float4 eye = camera_bytes.Load<float4>(camera.fixed(0xd0u));
    const float2 cell = camera_cell(asuint(eye.w)), own_cell = trunc(float2(r0.w, r1.w) * 0.03125f);
    const float3 from = float3(mad(32.0f, own_cell - cell, mad(-32.0f, own_cell, float2(r0.w, r1.w)) - eye.xy), r2.w - eye.z);
    const float3 last_from = float3(from_camera(float2(l0.w, l1.w), eye.xy, cell), l2.w - eye.z);
    precise const float3 P = from + onto(r2.xyz, q.zzz, onto(r1.xyz, q.yyy, r0.xyz * q.x));
    const float4 last = through(camera_bytes, camera, 0x1a0u, last_from + mad(l2.xyz, q_last.z, mad(l1.xyz, q_last.y, l0.xyz * q_last.x)));
    const float3 normal = unit(mad(r2.xyz, N.z, mad(r1.xyz, N.y, r0.xyz * N.x)));
    const float3 tangent = unit(mad(r2.xyz, T.z, mad(r1.xyz, T.y, r0.xyz * T.x)));
    const View screen = raw_view(more.w);

    // By the first colour's last byte the part, by the second's the paint; and which colour the pixel gets.
    const View record = raw_view(words.y), records = raw_view(table_word(tables.x, 0xb20u));
    const uint wear = (records.buffer().Load(records.at(record.buffer().Load(record.fixed(0x14u)) * 48u + 36u)) >> 16u) * 1580u;
    const View wears = raw_view(table_word(tables.x, 0xa00u)), parts = raw_view(rest.y);
    const uint part = uint(255.0f * colour0.w), paint = uint(255.0f * colour1.w);
    const uint of_part = parts.buffer().Load(parts.at(part << 2u)), small_part = of_part < 256u ? of_part : 0u;
    const uint mode = wears.buffer().Load(wears.fixed(wear + 0x3b0u));
    float4 colour = mode == 1u ? colour1 : colour0;
    [branch]
    if (mode >= 2u)
    {
        const View layers = raw_view(table_word(tables.x, 0xaa0u));
        const uint layer = parts.buffer().Load(parts.fixed(0x400u)) + small_part;
        colour.w = saturate(saturate(n.z) + f16tof32(layers.buffer().Load(layers.at(layer * 100u + 52u)) >> 16u));
        if (mode == 2u)
            colour.rgb = colour_in(t_vertices.Load(attribute(other.z, i))).rgb;
    }

    vertices[lane].pos = through(camera_bytes, camera, 0x160u, P);
    vertices[lane].tc3 = rounded(P);
    vertices[lane].tc4 = rounded(normal);
    vertices[lane].tc5 = float4(rounded(tangent), side);
    vertices[lane].tc6 = rounded(float4(unit(cross_of(tangent, normal) * side), atan2(dot(G, B), dot(G, T)) * 0.318309873f));
    vertices[lane].col0 = rounded(colour);
    vertices[lane].col1 = float4(rounded(colour1.rgb), 0.0f);
    vertices[lane].col3 = paint << 8u | small_part;
    vertices[lane].tc19 = float4(last.xy * float2(0.5f, -0.5f) * screen.buffer().Load<float2>(screen.fixed(0x44u)), last.zw);
}
