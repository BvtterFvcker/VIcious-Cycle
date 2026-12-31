// Plants drawn many times whose colour comes from the palette, mesh (plant_sway.hlsli). The program that includes this
// says PLANT_BONES 0 or 1 and PLANT_MOMENTS 2 (now and the last frame) or 1; PLANT_BRANCH_OUT hands on the branch too.
//
// User data: ud[2].x table A, .y table B, .z table C; ud[3].y how the draw is cut into groups, .z the material's place in
// the list of its pictures. The vertices' bytes at the root view t3.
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
#if PLANT_BONES && PLANT_MOMENTS > 1
#define PLANT_MOVES_WHEN_TOLD
#endif
#include "plant_sway.hlsli"

struct Vertex
{
    noperspective float4 pos : SV_Position;
#if PLANT_MOMENTS == 1
    linear float4 col0 : COLOR0;      // the vertex' colour
#endif
    linear float4 col1 : COLOR1;      // the palette's
    linear float2 tc0 : TEXCOORD0;    // place in the pictures
    linear float tc9 : TEXCOORD9;     // the instance's size
    linear float3 tc1 : TEXCOORD1;    // normal
    linear float4 tc4 : TEXCOORD4;    // tangent, the third axis' side
    linear float3 tc3 : TEXCOORD3;    // place from the camera
    linear float4 col2 : COLOR2;      // the instance's tint
#if PLANT_MOMENTS > 1
    linear float4 tc10 : TEXCOORD10;  // last frame's place, in pixels
#endif
    nointerpolation float4 tc17 : TEXCOORD17;  // the instance's marks
#ifdef PLANT_BRANCH_OUT
    nointerpolation float tc20 : TEXCOORD20;   // the branch
#endif
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    const uint2 cut = user_row(3u).yz;
    const uint list = tables.y >> 5u << 2u;
    Words w = (Words)0;
#if PLANT_MOMENTS == 1
    // (without the last frame's words)
    const uint4 w0 = t_tables.Load4(list), w1 = t_tables.Load4(list + 16u);
    w.branches = w0.x;
    w.own_bones = w0.y;
    w.draw = w0.z;
    w.rows = w0.w;
    const uint meshlets_word = w1.x;
    w.screen = w1.y;
#if PLANT_BONES
    const uint4 w2 = t_tables.Load4(list + 32u);
    w.bones = w1.z;
    w.words = w1.w;
    w.hidden = w2.x;
    w.line_ = w2.z;
    w.camera = w2.w;
#else
    const uint2 w2 = t_tables.Load2(list + 36u);
    w.words = w1.z;
    w.hidden = w1.w;
    w.line_ = w2.x;
    w.camera = w2.y;
#endif
#elif PLANT_BONES
    const uint4 w0 = t_tables.Load4(list), w1 = t_tables.Load4(list + 16u), w2 = t_tables.Load4(list + 32u);
    const uint2 w3 = t_tables.Load2(list + 48u);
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
    w.line_ = w3.x;
    w.camera = w3.y;
#else
    const uint4 w0 = t_tables.Load4(list), w1 = t_tables.Load4(list + 16u);
    w.branches = w0.x;
    w.last_rows = w0.z;
    w.draw = w0.w;
    w.rows = w1.x;
    const uint meshlets_word = w1.y;
    w.screen = w1.z;
    w.words = w1.w;
    w.hidden = t_tables.Load(list + 32u);
    const uint2 w2 = t_tables.Load2(list + 40u);
    w.line_ = w2.x;
    w.camera = w2.y;
#endif

#if PLANT_BONES
    const Work work = work_of_whole(meshlets_of(meshlets_word), tables.x, cut.x, group.x, lane);
#else
    const Work work = work_of_many(meshlets_of(meshlets_word), tables.x, cut.x, group.x, lane);
#endif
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
    const uint axes = t_vertices.Load(attribute(forms.z, i)), branch = uint(mad(255.0f, colour.x, 0.5f));
    const float side = third_axis_side(axes);
    float3 n = normal_in(axes), t = tangent_in(axes, n);
    plant.p = place_in_mesh(t_vertices, forms.x, i);
#ifdef PLANT_MOVES_WHEN_TOLD
    plant.moves = (bytes_of(raw_view(w.own_bones)).word(88u) & 1u) != 0u;
#endif
    grow(plant, w, tables, i, branch, colour.xyz, side, false, n, t);

    const Bytes camera = bytes_of(constant_view(w.camera)), pictures = bytes_at(tables.x, 0xac0u);
    const float3 now = plant.now();
    v.pos = through(camera.b, camera.v, 0x160u, now);
    v.col1 = palette_colour(pictures.word_at(cut.y + (PLANT_MOMENTS > 1 ? 8u : 20u)), plant.row(), uint(mad(255.0f, colour.z, 0.5f)));
    v.tc0 = picture_place(t_vertices, forms.w, i);
    v.tc9 = length(plant.x);
#if PLANT_BONES
    v.tc1 = rounded(plant.turned(n));
#else
    v.tc1 = rounded(unit(plant.turned(n)));
#endif
    v.tc4 = float4(rounded(plant.turned(t)), side);
    v.tc3 = now;
    v.col2 = plant.tint_colour();
#if PLANT_MOMENTS > 1
    float4 last = v.pos;
#ifdef PLANT_MOVES_WHEN_TOLD
    [branch]
    if (plant.moves)
#endif
        last = through(camera.b, camera.v, 0x1a0u, plant.then());
    v.tc10 = float4(last.xy * float2(0.5f, -0.5f) * bytes_of(raw_view(w.screen)).two(0x44u), last.zw);
#else
    v.col0 = colour;
#endif
    v.tc17 = plant.marks();
#ifdef PLANT_BRANCH_OUT
    v.tc20 = float(branch);
#endif
    vertices[lane] = v;
}
