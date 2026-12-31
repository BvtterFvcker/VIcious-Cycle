// build: -enable-16bit-types
// b7a81f5b96f4ca93, mesh: buildings and props that are drawn one at a time (paired with pixel 43e24028d4a1faef).
//
// User data: ud[2].x table A, .y table B, .z table C (the material's constants), ud[3].y which meshlet a group takes,
// ud[3].z the material's place in the list of its pictures. The vertices' bytes at the root view t3.
//
// The group tells the card its own counts, known from the meshlet's head before any vertex is worked on. The normal
// and the tangent go to the pixel rounded to half floats.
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
    linear float tc9 : TEXCOORD9;     // the object's size
    linear float3 tc1 : TEXCOORD1;    // normal
    linear float4 tc4 : TEXCOORD4;    // tangent, the third axis' side
    linear float3 tc3 : TEXCOORD3;    // place from the camera
    linear float4 tc10 : TEXCOORD10;  // last frame's place, in pixels
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    const uint2 cut = user_row(3u).yz;
    // Table B: the draw's record, the meshlets, the screen, the object's matrices, the camera.
    const uint b_list = tables.y >> 5u << 2u;
    const uint4 b_words = t_tables.Load4(b_list + 4u);
    const uint camera_word = t_tables.Load(b_list + 20u);

    const Meshlets meshlets = meshlets_of(b_words.y);
    const Work work = work_of_one(meshlets, cut.x, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    const uint4 forms = t_vertices.Load4(0u);   // place, colour, axes, place in the pictures
    const float3 p = place_in_mesh(t_vertices, forms.x, work.vertex);
    const uint axes = t_vertices.Load(attribute(forms.z, work.vertex));
    const float3 n = normal_in(axes), t = tangent_in(axes, n);

    const View object = raw_view(b_words.w), camera = constant_view(camera_word), material = constant_view(table_word(tables.z, 0u));
    const ByteAddressBuffer object_bytes = object.buffer(), camera_bytes = camera.buffer();
    const float4 m0 = object_bytes.Load<float4>(object.fixed(0u)), m1 = object_bytes.Load<float4>(object.fixed(16u));
    const float4 m2 = object_bytes.Load<float4>(object.fixed(32u)), m3 = object_bytes.Load<float4>(object.fixed(48u));
    const float4 l0 = object_bytes.Load<float4>(object.fixed(64u)), l1 = object_bytes.Load<float4>(object.fixed(80u));
    const float4 l2 = object_bytes.Load<float4>(object.fixed(96u)), l3 = object_bytes.Load<float4>(object.fixed(112u));
    const float4 P = mad(m2, p.z, mad(m1, p.y, m0 * p.x)) + m3;
    const float4 last_P = mad(l2, p.z, mad(l1, p.y, l0 * p.x)) + l3;
    const float4 last = through(camera_bytes, camera, 0x1a0u, last_P);
    const View screen = raw_view(b_words.z);

    // The record: which rows of the palette and which moves of the pictures the object has of its own.
    const View draw = raw_view(b_words.x), records = raw_view(table_word(tables.x, 0xb20u));
    const uint2 record = records.buffer().Load2(records.at(draw.buffer().Load(draw.fixed(0x14u)) * 48u));
    const View pictures = raw_view(table_word(tables.x, 0xac0u));
    const float3 settings = material.buffer().Load<float3>(material.fixed(0u));
    const uint row = palette_row(tables.x, record.x, settings.x);

    Vertex v;
    v.pos = through(camera_bytes, camera, 0x160u, P);
    v.col1 = palette_colour(pictures.buffer().Load(pictures.at(cut.y + 8u)), row, shade_of(t_vertices, forms.y, work.vertex));
    v.tc0 = moved(picture_place(t_vertices, forms.w, work.vertex), settings.z, record.y >> 16u, raw_view(table_word(tables.x, 0x600u)));
    v.tc9 = length(m0.xyz);
    v.tc1 = rounded(unit(mad(m2.xyz, n.z, mad(m1.xyz, n.y, m0.xyz * n.x))));
    v.tc4 = float4(rounded(mad(m2.xyz, t.z, mad(m1.xyz, t.y, m0.xyz * t.x))), third_axis_side(axes));
    v.tc3 = P.xyz;
    v.tc10 = float4(last.xy * float2(0.5f, -0.5f) * screen.buffer().Load<float2>(screen.fixed(0x44u)), last.zw);
    vertices[lane] = v;
}
