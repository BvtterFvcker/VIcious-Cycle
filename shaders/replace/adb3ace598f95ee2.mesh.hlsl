// adb3ace598f95ee2, mesh: single things cut off at a plane (paired with pixel 84fa3f0e36ec63f4).
//
// User data: ud[2].y table B, ud[3].y which meshlet a group takes. The vertices' bytes at the root view t3.
//
// The group tells the card its own counts, known from the meshlet's head before any vertex is worked on.
#define USER_ZERO 16
#include "user_rows.hlsli"

ByteAddressBuffer t_tables : register(t252, space1);     // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);     // per slot, the raw view's shift
ByteAddressBuffer t_vertices : register(t3, space1);

#define SHIFT_BY_JUMP
#define HOLDS_EVERY_OFFSET
#include "mesh_views.hlsli"
#include "static_mesh.hlsli"

struct Vertex
{
    noperspective float4 pos : SV_Position;
    float4 cut_off : SV_ClipDistance0;
    linear float2 tc0 : TEXCOORD0;    // place in the pictures
    linear float3 tc3 : TEXCOORD3;    // place from the camera
    linear float3 tc4 : TEXCOORD4;    // normal
    linear float4 tc8 : TEXCOORD8;    // last frame's place, in pixels
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint table = user_row(2u).y;
    const uint cut = user_row(3u).y;
    // Table B: the meshlets, the screen, the object, the camera; the plane.
    const uint list = table >> 5u << 2u;
    const uint4 words = t_tables.Load4(list + 8u);
    const uint plane_word = t_tables.Load(list + 24u);

    const Work work = work_of_one(meshlets_of(words.x), cut, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    const uint i = work.vertex;
    const uint4 forms = t_vertices.Load4(0u);   // place, -, normal, place in the pictures
    const float3 p = place_in_mesh(t_vertices, forms.x, i), n = direction_in(t_vertices.Load(attribute(forms.z, i)));
    const Object o = object_of(words.yzw, p);
    const View plane = constant_view(plane_word);

    Vertex v;
    v.pos = o.pos;
    v.cut_off = float4(dot(plane.buffer().Load<float4>(plane.fixed(0u)), v.pos), 0.0f, 0.0f, 0.0f);
    v.tc0 = picture_place(t_vertices, forms.w, i);
    v.tc3 = o.place;
    v.tc4 = o.turned(n);
    v.tc8 = o.last;
    vertices[lane] = v;
}
