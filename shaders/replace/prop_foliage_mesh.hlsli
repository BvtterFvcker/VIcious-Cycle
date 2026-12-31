// The foliage of things that stand about (trees, palms, bushes), mesh (plant_sway.hlsli). The program
// that includes this says PLANT_BONES 0 or 1.
//
// User data: ud[2].x table A, .y table B, .z table C; ud[3].y how the draw is cut into groups. The vertices' bytes at
// the root view t3. The wind is that of wind_field.hlsli, now and in the last frame (for the pixels' motion).
//
// The group tells the card its own counts, known before any vertex is worked on.
#define USER_ZERO 17
#include "user_rows.hlsli"

ByteAddressBuffer t_tables : register(t252, space1);     // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);     // per slot, the raw view's shift
ByteAddressBuffer t_vertices : register(t3, space1);
SamplerState s_gather : register(s0);

#include "mesh_views.hlsli"
#include "static_mesh.hlsli"
#include "wind_field.hlsli"
#define PLANT_MOMENTS 2
#include "plant_sway.hlsli"

struct Vertex
{
    noperspective float4 pos : SV_Position;
    linear float4 tc0 : TEXCOORD0;            // place in the pictures, 1, 1
    linear float3 tc1 : TEXCOORD1;            // normal
    linear float c3 : COLOR3;                 // how much of the plant is there
    linear float3 tc11 : TEXCOORD11;          // place from the eye
    linear float3 tc2 : TEXCOORD2;            // tangent
    linear float3 tc3 : TEXCOORD3;            // third axis
    linear float3 tc4 : TEXCOORD4;            // place
    nointerpolation uint tc5 : TEXCOORD5;     // the instance's record, the branch
    linear float4 c1 : COLOR1;                // tint
    linear float4 tc6 : TEXCOORD6;            // last frame's place, in pixels
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    // Table B: the branches, (the bones' own numbers,) the instances' rows last frame, the draw's record, (the bones they
    // had then,) the rows now, the meshlets, the screen, (the bones now,) the instances' words, which are hidden, the
    // wind's curves, the camera.
    const uint list = tables.y >> 5u << 2u;
    Words w;
#if PLANT_BONES
    const uint4 w0 = t_tables.Load4(list), w1 = t_tables.Load4(list + 16u), w2 = t_tables.Load4(list + 32u);
    w.branches = w0.x;
    w.own_bones = w0.y;
    w.last_rows = w0.z;
    w.draw = w0.w;
    w.last_bones = w1.x;
    w.rows = w1.y;
    const uint meshlets_word = w1.z;
    w.screen = w1.w;
    w.bones = w2.x;
    w.words = w2.y;
    w.hidden = w2.z;
    w.line_ = w2.w;
    w.camera = t_tables.Load(list + 48u);
#else
    const uint4 w0 = t_tables.Load4(list), w1 = t_tables.Load4(list + 16u);
    const uint3 w2 = t_tables.Load3(list + 32u);
    w.branches = w0.x;
    w.last_rows = w0.z;
    w.draw = w0.w;
    w.rows = w1.x;
    const uint meshlets_word = w1.y;
    w.screen = w1.z;
    w.words = w1.w;
    w.hidden = w2.x;
    w.line_ = w2.y;
    w.camera = w2.z;
    w.own_bones = w.bones = w.last_bones = 0u;
#endif

#if PLANT_BONES
    const Work work = work_of_whole(meshlets_of(meshlets_word), tables.x, user_row(3u).y, group.x, lane);
#else
    const Work work = work_of_many(meshlets_of(meshlets_word), tables.x, user_row(3u).y, group.x, lane);
#endif
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    // The instance; nothing more of a hidden one.
    Vertex o = (Vertex)0;
    o.pos.w = 1.0f;
    Rooted plant = plant_of(w, work.instance);
    [branch]
    if (plant.hidden)
    {
        vertices[lane] = o;
        return;
    }

    // The vertex, and where the wind has it.
    const uint i = work.vertex;
    const uint4 forms = t_vertices.Load4(0u);     // place, colour, axes, place in the pictures
    const float3 colour = colour_of(t_vertices, forms.y, i).xyz;
    const uint axes = t_vertices.Load(attribute(forms.z, i)), branch = uint(mad(255.0f, colour.x, 0.5f));
    const float shade = float(t_vertices.Load(attribute(t_vertices.Load(0x30u), i)) >> 24u) * 0.00392156886f;
    const float side = third_axis_side(axes);
    float3 n = normal_in(axes), t = tangent_in(axes, n);
    plant.p = place_in_mesh(t_vertices, forms.x, i);
    grow(plant, w, tables, i, branch, colour, side, false, n, t);

    const Bytes camera = bytes_of(constant_view(w.camera)), screen = bytes_of(raw_view(w.screen));
    const float3 now = plant.now();
    const float4 last = through(camera.b, camera.v, 0x1a0u, plant.then());
    const float4 tint = plant.tint_colour();
    o.pos = through(camera.b, camera.v, 0x160u, now);
    o.tc0 = float4(picture_place(t_vertices, forms.w, i), 1.0f, 1.0f);
    o.tc1 = plant.turned(n);
    o.c3 = float(plant.word >> 16u & 255u) * 0.00392156886f;
    o.tc11 = through(camera.b, camera.v, 0u, now).xyz;
    o.tc2 = plant.turned(t);
    o.tc3 = cross_of(o.tc2, o.tc1) * side;
    o.tc4 = now;
    o.tc5 = plant.record | (branch & 255u) << 16u;
    o.c1 = float4(tint.rgb, tint.w * shade);
    o.tc6 = float4(last.xy * float2(0.5f, -0.5f) * screen.two(0x44u), last.zw);
    vertices[lane] = o;
}
