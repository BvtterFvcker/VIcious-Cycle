// build: -enable-16bit-types
// 41746154e1045330, mesh: pieces of ground and walls that are drawn many times, coloured by a palette (paired with pixel
// 1b76a3859a228436).
//
// User data: ud[2].x table A, .y table B, ud[3].y how the draw is cut into groups, .z the material's place in the
// list of its pictures. The vertices' bytes at the root view t3.
//
// One meshlet of one instance a group, or several instances of a small mesh; the group tells the card its own counts,
// known before any vertex is worked on. An instance the frame hides ends in one point at once. The normal
// goes to the pixel rounded to half floats.
#define USER_ZERO 17
#include "user_rows.hlsli"

ByteAddressBuffer t_tables : register(t252, space1);     // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);     // per slot, the raw view's shift
ByteAddressBuffer t_vertices : register(t3, space1);

#include "mesh_views.hlsli"
#include "static_mesh.hlsli"

struct Vertex
{
    noperspective float4 pos : SV_Position;
    linear float4 col1 : COLOR1;      // the palette's
    linear float3 tc1 : TEXCOORD1;    // normal
    linear float3 tc3 : TEXCOORD3;    // place from the camera
    linear float4 tc10 : TEXCOORD10;  // last frame's place, in pixels
    linear float4 tc17 : TEXCOORD17;  // the instance's marks
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint2 tables = user_row(2u).xy, cut = user_row(3u).yz;

    const Meshlets meshlets = meshlets_of(table_word(tables.y, 0x80u));
    const Work work = work_of_many(meshlets, tables.x, cut.x, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    const uint4 forms = t_vertices.Load4(0u);   // place, colour, axes
    const Instance own = instance_of(tables.y, work.instance, place_in_mesh(t_vertices, forms.x, work.vertex));
    Vertex v = (Vertex)0;
    v.pos = own.pos;
    [branch]
    if (!own.hidden)
    {
        const float3 n = normal_in(t_vertices.Load(attribute(forms.z, work.vertex)));
        const View pictures = raw_view(table_word(tables.x, 0xac0u));
        v.col1 = palette_colour(pictures.buffer().Load(pictures.at(cut.y + 4u)), own.row(), shade_of(t_vertices, forms.y, work.vertex));
        v.tc1 = rounded(unit(mad(own.z, n.z, mad(own.y, n.y, own.x * n.x))));
        v.tc3 = own.place;
        v.tc10 = own.last;
        v.tc17 = own.marks();
    }
    vertices[lane] = v;
}
