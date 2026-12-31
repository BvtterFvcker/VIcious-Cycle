// bad29c92addfa881, mesh: props in many layers that are drawn many times, with a tint each (paired with pixel
// 26319e68357cef57).
//
// User data: ud[2].x table A, .y table B, ud[3].y how the draw is cut into groups, .z the material's place in the list
// of its pictures. The vertices' bytes at the root view t3.
//
// One meshlet of one instance a group, or several instances of a small mesh; the group tells the card its own counts,
// known before any vertex is worked on. An instance the frame hides ends in one point at once.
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
    linear float4 col0 : COLOR0;                // the palette's by the first colour's third byte, and its last
    linear float4 col1 : COLOR1;                // the second colour, the first
    linear float4 col2 : COLOR2;                // the palette's next row by the second colour's last byte
    linear float4 tc0 : TEXCOORD0;              // places in the pictures: the first two
    linear float3 tc1 : TEXCOORD1;              // the third, the second colour's blue
    linear float tc9 : TEXCOORD9;               // the instance's size
    linear float3 tc3 : TEXCOORD3;              // place from the camera
    linear float3 tc4 : TEXCOORD4;              // normal
    linear float3 tc5 : TEXCOORD5;              // tangent
    linear float3 tc6 : TEXCOORD6;              // third axis
    linear float3 tc7 : TEXCOORD7;              // the other pictures' tangent
    linear float3 tc8 : TEXCOORD8;              // and third axis
    linear float4 tc19 : TEXCOORD19;            // last frame's place, in pixels
    nointerpolation float4 tc20 : TEXCOORD20;   // the instance's marks
    linear float4 col3 : COLOR3;                // the instance's tint
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint2 tables = user_row(2u).xy;
    const uint2 cut = user_row(3u).yz;

    const Meshlets meshlets = meshlets_of(table_word(tables.y, 0x80u));
    const Work work = work_of_many(meshlets, tables.x, cut.x, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    const uint i = work.vertex;
    const uint4 forms = t_vertices.Load4(0u);     // place, first colour, axes, first place in the pictures
    const Instance own = instance_of(tables.y, work.instance, place_in_mesh(t_vertices, forms.x, i), 32u);
    Vertex v = (Vertex)0;
    v.pos = own.pos;
    [branch]
    if (!own.hidden)
    {
        const uint second = t_vertices.Load(0x10u);
        const uint4 more = t_vertices.Load4(0x2cu);   // the other tangent, second colour, -, third place in the pictures
        const float4 colour0 = colour_of(t_vertices, forms.y, i), colour1 = colour_in(t_vertices.Load(attribute(more.y, i)));
        const uint axes = t_vertices.Load(attribute(forms.z, i)), other = t_vertices.Load(attribute(more.x, i));
        const float3 n = normal_in(axes), t = tangent_in(axes, n), t2 = direction_in(other);
        const float3 normal = unit(mad(own.z, n.z, mad(own.y, n.y, own.x * n.x)));
        const float3 tangent = unit(mad(own.z, t.z, mad(own.y, t.y, own.x * t.x)));
        const float3 tangent2 = unit(mad(own.z, t2.z, mad(own.y, t2.y, own.x * t2.x)));

        const View pictures = raw_view(table_word(tables.x, 0xac0u));
        const uint palette = pictures.buffer().Load(pictures.at(cut.y + 4u));
        const uint2 shades = uint2(mad(255.0f, float2(colour0.b, colour1.w), 0.5f));
        v.col0 = float4(palette_colour(palette, own.row(), shades.x).rgb, colour0.w);
        v.col1 = float4(colour1.rg, colour0.rg);
        v.col2 = float4(palette_colour(palette, own.row() + 1u, shades.y).rgb, colour0.w);
        v.tc0 = float4(picture_place(t_vertices, forms.w, i), picture_place(t_vertices, second, i));
        v.tc1 = float3(picture_place(t_vertices, more.w, i), colour1.b);
        v.tc9 = length(own.x);
        v.tc3 = own.place;
        v.tc4 = normal;
        v.tc5 = tangent;
        v.tc6 = unit(cross_of(tangent, normal) * third_axis_side(axes));
        v.tc7 = tangent2;
        v.tc8 = unit(cross_of(tangent2, normal) * side_in(other));
        v.tc19 = own.last;
        v.tc20 = own.marks();
        v.col3 = own.tint_colour();
    }
    vertices[lane] = v;
}
