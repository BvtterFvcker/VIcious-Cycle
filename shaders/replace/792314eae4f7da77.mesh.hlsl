// 792314eae4f7da77, mesh: single things in many layers, one more than 3c067b199b10fea2 (paired with pixel
// 7bdefdfde461f6e3).
//
// User data: ud[2].x table A, .y table B, .z table C (the material's constants), ud[3].y which meshlet a group takes,
// .z the material's place in the list of its pictures. The vertices' bytes at the root view t3.
//
// The group tells the card its own counts, known from the meshlet's head before any vertex is worked on.
#define USER_ZERO 17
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
    linear float4 col0 : COLOR0;        // the palette's by the first colour's third byte, and its last
    linear float4 col1 : COLOR1;        // the second colour, the first
    linear float4 col2 : COLOR2;        // the palette's next row by the second colour's last byte
    nointerpolation float4 col3 : COLOR3;        // the third colour
    linear float4 tc0 : TEXCOORD0;      // places in the pictures: the first two
    linear float3 tc1 : TEXCOORD1;      // the third, the second colour's blue
    linear float tc9 : TEXCOORD9;       // the thing's size
    nointerpolation float2 tc2 : TEXCOORD2;      // the fourth
    linear float3 tc3 : TEXCOORD3;      // place from the camera
    linear float3 tc4 : TEXCOORD4;      // normal
    linear float3 tc5 : TEXCOORD5;      // tangent
    linear float3 tc6 : TEXCOORD6;      // third axis
    linear float3 tc7 : TEXCOORD7;      // the other pictures' tangent
    linear float3 tc8 : TEXCOORD8;      // and third axis
    linear float3 tc22 : TEXCOORD22;    // the last pictures' tangent
    linear float3 tc23 : TEXCOORD23;    // and third axis
    linear float4 tc19 : TEXCOORD19;    // last frame's place, in pixels
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    const uint2 cut = user_row(3u).yz;
    // Table B: the draw, the meshlets, the screen, the object; the camera.
    const uint list = tables.y >> 5u << 2u;
    const uint4 words = t_tables.Load4(list + 4u);
    const uint camera_word = t_tables.Load(list + 20u);

    const Work work = work_of_one(meshlets_of(words.y), cut.x, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    const uint i = work.vertex;
    const uint4 forms = t_vertices.Load4(0u);     // place, first colour, axes, first place in the pictures
    const uint second = t_vertices.Load(0x10u);
    const uint4 more = t_vertices.Load4(0x2cu);   // the other tangent, second and third colour, third place in the pictures
    const uint fourth = t_vertices.Load(0x3cu), last_axes = t_vertices.Load(0x48u);
    const Object o = object_of(uint3(words.zw, camera_word), place_in_mesh(t_vertices, forms.x, i), true);
    const float4 colour0 = colour_of(t_vertices, forms.y, i), colour1 = colour_in(t_vertices.Load(attribute(more.y, i)));
    const uint axes = t_vertices.Load(attribute(forms.z, i)), other = t_vertices.Load(attribute(more.x, i));
    const float3 n = normal_in(axes);
    const float3 normal = unit(o.turned(n)), tangent = unit(o.turned(tangent_in(axes, n))), tangent2 = unit(o.turned(direction_in(other)));
    const uint third = t_vertices.Load(attribute(last_axes, i));
    const float3 tangent3 = unit(o.turned(direction_in(third)));

    // The palette's row: the object's own, or the material's.
    const View draw = raw_view(words.x), records = raw_view(table_word(tables.x, 0xb20u));
    const View pictures = raw_view(table_word(tables.x, 0xac0u)), material = constant_view(table_word(tables.z, 0u));
    const uint record = records.buffer().Load(records.at(draw.buffer().Load(draw.fixed(0x14u)) * 48u));
    const uint row = palette_row(tables.x, record, material.buffer().Load<float>(material.fixed(0u)));
    const uint palette = pictures.buffer().Load(pictures.at(cut.y + 4u));
    const uint2 shades = uint2(mad(255.0f, float2(colour0.b, colour1.w), 0.5f));

    Vertex v;
    v.pos = o.pos;
    v.col0 = float4(palette_colour(palette, row, shades.x).rgb, colour0.w);
    v.col1 = float4(colour1.rg, colour0.rg);
    v.col2 = float4(palette_colour(palette, row + 1u, shades.y).rgb, colour0.w);
    v.col3 = colour_in(t_vertices.Load(attribute(more.z, i)));
    v.tc0 = float4(picture_place(t_vertices, forms.w, i), picture_place(t_vertices, second, i));
    v.tc1 = float3(picture_place(t_vertices, more.w, i), colour1.b);
    v.tc9 = length(o.x);
    v.tc2 = picture_place(t_vertices, fourth, i);
    v.tc3 = o.place;
    v.tc4 = normal;
    v.tc5 = tangent;
    v.tc6 = unit(cross_of(tangent, normal) * third_axis_side(axes));
    v.tc7 = tangent2;
    v.tc8 = unit(cross_of(tangent2, normal) * side_in(other));
    v.tc22 = tangent3;
    v.tc23 = unit(cross_of(tangent3, normal) * side_in(third));
    v.tc19 = o.last;
    vertices[lane] = v;
}
