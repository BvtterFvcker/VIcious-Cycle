// build: -enable-16bit-types
// 6b57e37fe499c6e7, mesh: things that bend by up to four of their parts at each vertex.
//
// User data: ud[2].x table A, .y table B, .z table C; ud[3].z where the material's picture slots are. The vertices'
// bytes at the root view t3.
//
// One meshlet a group; the group tells the card its own counts, known before any vertex is worked on. The normal
// and the tangent go to the pixel rounded to half floats.
#define USER_ZERO 17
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
    linear float4 col0 : COLOR0;        // the vertex' colour
    linear float4 col1 : COLOR1;        // the palette's by that colour's third byte
    linear float4 tc0 : TEXCOORD0;      // two places in the pictures
    // (the fourth place of the next is taken: TEXCOORD9 would else lie beside it, not where the pixels read it)
    linear float3 tc1 : TEXCOORD1;      // normal, as long as the thing's axes are
    linear float none1 : TEXCOORD60;
    linear float4 tc4 : TEXCOORD4;      // tangent, the third axis' side
    linear float3 tc3 : TEXCOORD3;      // place from the camera
    linear float tc9 : TEXCOORD9;       // the thing's size
    linear float4 tc10 : TEXCOORD10;    // last frame's place, in pixels
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    // Table B: the parts of this draw, the draw, the meshlets, the screen; the object, the camera.
    const uint list = tables.y >> 5u << 2u;
    const uint4 words = t_tables.Load4(list);
    const uint2 more = t_tables.Load2(list + 16u);

    const Work work = work_of_one(meshlets_of(words.z), 0u, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    const uint i = work.vertex;
    const uint4 forms = t_vertices.Load4(0u);     // place, colour, axes, first place in the pictures
    const float3 p = place_in_mesh(t_vertices, forms.x, i);
    const float4 colour = colour_of(t_vertices, forms.y, i);
    const uint axes = t_vertices.Load(attribute(forms.z, i));
    // The palette's row: the object's own, or the material's.
    const View draw = raw_view(words.y), records = raw_view(table_word(tables.x, 0xb20u));
    const View pictures = raw_view(table_word(tables.x, 0xac0u)), material = constant_view(table_word(tables.z, 0u));
    const uint2 record = records.buffer().Load2(records.at(draw.buffer().Load(draw.fixed(0x14u)) * 48u));
    const float4 paint = material.buffer().Load<float4>(material.fixed(0u));   // palette row, -, move
    const uint row = palette_row(tables.x, record.x, paint.x);
    const View moves = raw_view(table_word(tables.x, 0x600u));
    const float4 shade = palette_colour(pictures.buffer().Load(pictures.at(user_row(3u).z + 8u)), row, uint(mad(255.0f, colour.b, 0.5f)));
    float2 uv = picture_place(t_vertices, t_vertices.Load(0x10u), i);
    [branch]
    if (material.buffer().Load<float>(material.fixed(0x5cu)) != 0.0f)
        uv = moved(uv, paint.z, record.y >> 16u, moves);
    const float2 first_uv = moved(picture_place(t_vertices, forms.w, i), paint.z, record.y >> 16u, moves);

    const View object = raw_view(more.x), camera = constant_view(more.y), screen = raw_view(words.w);
    const ByteAddressBuffer object_bytes = object.buffer(), camera_bytes = camera.buffer();
    const Four thing = four_at(object_bytes, object, 0u), sees = four_at(camera_bytes, camera, 0x160u);
    const float2 size = screen.buffer().Load<float2>(screen.fixed(0x44u));

    const View bend = raw_view(words.x), rows = raw_view(table_word(tables.x, 0xa0u));
    const ByteAddressBuffer bend_bytes = bend.buffer(), row_bytes = rows.buffer();
    const uint2 first = bend_bytes.Load2(bend.fixed(0x30u));   // of the parts' matrices: this frame's, last frame's
    const Shares shares = shares_of(t_vertices, i, false);
    const Rows now = blended(row_bytes, rows, shares, first.x);
    const float4 place = thing.through(now.place(p));
    float4 last = sees.through(place);
    const float4 pos = last;
    [branch]
    if ((bend_bytes.Load(bend.fixed(0x58u)) & 1u) != 0u)
        last = four_at(camera_bytes, camera, 0x1a0u).through(four_at(object_bytes, object, 0x40u).through(
            blended(row_bytes, rows, shares, first.y).place(p)));
    const float3 n = normal_in(axes), t = tangent_in(axes, n);

    Vertex v;
    v.pos = pos;
    v.col0 = colour;
    v.col1 = shade;
    v.tc0 = float4(first_uv, uv);
    v.tc1 = rounded(thing.turned(now.turned(n)));
    v.none1 = 0.0f;
    v.tc4 = float4(rounded(thing.turned(now.turned(t))), third_axis_side(axes));
    v.tc3 = place.xyz;
    v.tc9 = length(thing.x.xyz);
    v.tc10 = float4(last.xy * float2(0.5f, -0.5f) * size, last.zw);
    vertices[lane] = v;
}
