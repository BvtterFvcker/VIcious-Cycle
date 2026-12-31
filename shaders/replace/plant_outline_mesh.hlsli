// The outlines of plants that move their own bones, mesh (plant_sway.hlsli): for the sun's and the lamps' depth pictures
// (PLANT_FOR_LIGHT 1) or for the scene's own depth (0). The program that includes this says which.
//
// User data: ud[2].x table A, .y table B, .z table C; ud[3].y how the draw is cut into groups. The vertices' bytes at the
// root view t3.
//
// The group tells the card its own counts, known before any vertex is worked on.
#define USER_ZERO 17
#define PLANT_BONES 1
#define PLANT_MOMENTS 1
#include "user_rows.hlsli"

ByteAddressBuffer t_tables : register(t252, space1);     // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);     // per slot, the raw view's shift
ByteAddressBuffer t_vertices : register(t3, space1);
SamplerState s_gather : register(s0);

#include "mesh_views.hlsli"
#include "static_mesh.hlsli"
#include "wind_field.hlsli"
#include "plant_sway.hlsli"

struct Vertex
{
    noperspective float4 pos : SV_Position;
#if PLANT_FOR_LIGHT
    linear float3 tc0 : TEXCOORD0;    // place from the light
    linear float2 tc1 : TEXCOORD1;    // place in the pictures
#else
    linear float2 tc0 : TEXCOORD0;    // place in the pictures
    linear float4 col0 : COLOR0;      // the vertex' colour
#endif
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    const uint list = tables.y >> 5u << 2u;
    const uint4 w0 = t_tables.Load4(list), w1 = t_tables.Load4(list + 16u), w2 = t_tables.Load4(list + 32u);
    Words w = (Words)0;
    w.branches = w0.x;
    w.own_bones = w0.y;
    w.draw = w0.z;
    w.rows = w0.w;
    w.screen = w1.y;
    w.bones = w1.z;
    w.words = w1.w;
    w.hidden = w2.x;
#if PLANT_FOR_LIGHT
    const uint light_word = w2.w;
    w.line_ = w2.z;
    w.camera = t_tables.Load(list + 48u);
#else
    w.line_ = w2.y;
    w.camera = w2.z;
#endif

    const Work work = work_of_whole(meshlets_of(w1.x), tables.x, user_row(3u).y, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    // The instance; nothing more of a hidden one.
    Vertex v = (Vertex)0;
    v.pos.w = 1.0f;
    Rooted plant = plant_of(w, work.instance);
    [branch]
    if (plant.hidden)
    {
        vertices[lane] = v;
        return;
    }

    const uint i = work.vertex;
    const uint4 forms = t_vertices.Load4(0u);     // place, colour, axes, place in the pictures
    const float4 colour = colour_of(t_vertices, forms.y, i);
    const uint branch = uint(mad(255.0f, colour.x, 0.5f));
    float3 n = 0.0f, t = 0.0f;
    float side = 0.0f;
#if PLANT_LEAVES
    const uint axes = t_vertices.Load(attribute(forms.z, i));
    n = normal_in(axes);
    t = tangent_in(axes, n);
    side = third_axis_side(axes);
#endif
    plant.p = place_in_mesh(t_vertices, forms.x, i);
    const Bytes camera = bytes_of(constant_view(w.camera));
#if PLANT_FOR_LIGHT
    const Bytes light = bytes_of(constant_view(light_word));
    const bool rests = light.one(0x1a4u) < 0.0f;      // (a light may leave them all still)
#else
    const bool rests = false;
#endif
    grow(plant, w, tables, i, branch, colour.xyz, side, rests, n, t);

#if PLANT_FOR_LIGHT
    const uint4 eye = camera.b.Load4(camera.v.fixed(0xd0u));
    v.tc0 = plant.from_light(asfloat(eye.xyz), camera_cell(eye.w), light.three(0x190u));
    v.pos = through(light.b, light.v, 0x1d0u, v.tc0);
    v.tc1 = picture_place(t_vertices, forms.w, i);
#else
    v.pos = through(camera.b, camera.v, 0x160u, plant.now());
    v.tc0 = picture_place(t_vertices, forms.w, i);
    v.col0 = colour;
#endif
    vertices[lane] = v;
}
