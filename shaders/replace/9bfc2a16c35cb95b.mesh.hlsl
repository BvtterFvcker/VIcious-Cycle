// build: -enable-16bit-types
// 9bfc2a16c35cb95b, mesh: props that are drawn many times, with a tint each (paired with pixels 8a5351822b1a4929 and
// 6590393ed93ff071).
//
// User data: ud[2].x table A, .y table B, .z table C (the material's constants), ud[3].y how the draw is cut into
// groups, .z the material's place in the list of its pictures. The vertices' bytes at the root view t3.
//
// One meshlet of one instance a group, or several instances of a small mesh; the group tells the card its own counts,
// known before any vertex is worked on. An instance the frame hides ends in one point at once. The normal and the
// tangent go to the pixel rounded to half floats.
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
    linear float2 tc0 : TEXCOORD0;    // place in the pictures
    linear float tc9 : TEXCOORD9;     // the instance's size
    linear float3 tc1 : TEXCOORD1;    // normal
    linear float4 tc4 : TEXCOORD4;    // tangent, the third axis' side
    linear float3 tc3 : TEXCOORD3;    // place from the camera
    linear float4 col2 : COLOR2;      // the instance's tint
    linear float4 tc10 : TEXCOORD10;  // last frame's place, in pixels
    linear float4 tc17 : TEXCOORD17;  // the instance's marks
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    const uint2 cut = user_row(3u).yz;

    const Meshlets meshlets = meshlets_of(table_word(tables.y, 0x80u));
    const Work work = work_of_many(meshlets, tables.x, cut.x, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    const uint4 forms = t_vertices.Load4(0u);   // place, colour, axes, place in the pictures
    const Instance own = instance_of(tables.y, work.instance, place_in_mesh(t_vertices, forms.x, work.vertex));
    Vertex v = (Vertex)0;
    v.pos = own.pos;
    [branch]
    if (!own.hidden)
    {
        const uint axes = t_vertices.Load(attribute(forms.z, work.vertex));
        const float3 n = normal_in(axes), t = tangent_in(axes, n);
        // The moves of its pictures: the material says which, the draw's record whose.
        const View material = constant_view(table_word(tables.z, 0u)), draw = raw_view(table_word(tables.y, 0x40u));
        const View records = raw_view(table_word(tables.x, 0xb20u));
        const uint record = records.buffer().Load(records.at((draw.buffer().Load(draw.fixed(0x14u)) * 48u) | 4u));
        const float set = material.buffer().Load<float>(material.fixed(44u));
        v.tc0 = moved(picture_place(t_vertices, forms.w, work.vertex), set, record >> 16u, raw_view(table_word(tables.x, 0x600u)));
        const View pictures = raw_view(table_word(tables.x, 0xac0u));
        v.col1 = palette_colour(pictures.buffer().Load(pictures.at(cut.y + 8u)), own.row(), shade_of(t_vertices, forms.y, work.vertex));
        v.tc9 = length(own.x);
        v.tc1 = rounded(unit(mad(own.z, n.z, mad(own.y, n.y, own.x * n.x))));
        v.tc4 = float4(rounded(mad(own.z, t.z, mad(own.y, t.y, own.x * t.x))), third_axis_side(axes));
        v.tc3 = own.place;
        v.col2 = own.tint_colour();
        v.tc10 = own.last;
        v.tc17 = own.marks();
    }
    vertices[lane] = v;
}
