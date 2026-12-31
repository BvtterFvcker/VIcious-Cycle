// build: -enable-16bit-types
// ba8d52f4ea1a1bac, mesh: things whose paint blends between a picture's bands (paired with pixel b375650585e5c2c6).
//
// User data: ud[2].x table A, .y table B, .z table C; ud[3].y how the draw is cut into groups, .z where the material's
// picture slots are. The vertices' bytes at the root view t3.
//
// One meshlet a group; the group tells the card its own counts, known before any vertex is worked on. Colours,
// directions and the wear go to the pixel rounded to half floats.
#define USER_ZERO 17
#include "user_rows.hlsli"

ByteAddressBuffer t_tables : register(t252, space1);     // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);     // per slot, the raw view's shift
ByteAddressBuffer t_vertices : register(t3, space1);

#define SHIFT_BY_JUMP
#include "mesh_views.hlsli"
#include "static_mesh.hlsli"

struct Vertex
{
    noperspective float4 pos : SV_Position;
    linear float4 col0 : COLOR0;        // the vertex' colour
    linear float4 col1 : COLOR1;        // the palette's by that colour's third byte
    linear float2 tc0 : TEXCOORD0;      // place in the pictures
    linear float4 tc1 : TEXCOORD1;      // normal, the thing's size
    linear float4 tc4 : TEXCOORD4;      // tangent as long as the thing's axes are, the third axis' side
    linear float4 tc3 : TEXCOORD3;      // place from the camera
    linear float3 tc21 : TEXCOORD21;    // the wear picture's upper band here
    linear float3 tc14 : TEXCOORD14;    // and its lower one
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    const uint2 cut = user_row(3u).yz;
    // Table B: the draw, the meshlets, -, the object, -, the camera.
    const uint list = tables.y >> 5u << 2u;
    const uint2 words = t_tables.Load2(list + 8u);
    const uint object_word = t_tables.Load(list + 20u), camera_word = t_tables.Load(list + 28u);

    const Work work = work_of_one(meshlets_of(words.y), cut.x, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    const uint i = work.vertex;
    const uint4 forms = t_vertices.Load4(0u);     // place, colour, axes, place in the pictures
    const float3 p = place_in_mesh(t_vertices, forms.x, i);
    const float4 colour = colour_of(t_vertices, forms.y, i);
    const uint axes = t_vertices.Load(attribute(forms.z, i));
    const float2 wear = colour_in(t_vertices.Load(attribute(t_vertices.Load(0x30u), i))).xy;

    // The object's record: its palette row, its block of moves, its line of the wear picture.
    const View draw = raw_view(words.x), records = raw_view(table_word(tables.x, 0xb20u));
    const View pictures = raw_view(table_word(tables.x, 0xa80u)), material = constant_view(table_word(tables.z, 0u));
    const uint record_at = draw.buffer().Load(draw.fixed(0x14u)) * 48u;
    const uint2 record = records.buffer().Load2(records.at(record_at));
    const uint band = records.buffer().Load(records.at(record_at + 44u)) >> 16u;
    const uint2 slots = pictures.buffer().Load2(pictures.at(cut.y + 8u));
    const float4 paint = material.buffer().Load<float4>(material.fixed(0u));   // palette row, -, move
    const View lines = raw_view(table_word(tables.x, 0x60u));
    const float across = lines.buffer().Load<float>(lines.fixed(band << 3u));
    const float4 shade = palette_colour(slots.x, palette_row(tables.x, record.x, paint.x, 0x900u), uint(mad(255.0f, colour.b, 0.5f)));
    const float2 uv = moved(picture_place(t_vertices, forms.w, i), paint.z, record.y >> 16u, raw_view(table_word(tables.x, 0x5c0u)));
    float3 first = 1.0f, second = 1.0f;
    [branch]
    if (across >= 0.0f)
    {
        Texture2D<float4> bands = ResourceDescriptorHeap[min(slots.y & 0x07ffffffu, TITLE_VIEW_LIMIT)];
        const SamplerState smooth = SamplerDescriptorHeap[65];
        const float x = across + wear.x, y = wear.y * 0.25f;
        second = bands.SampleLevel(smooth, float2(x, y + 0.625f), 0.0f).rgb;
        first = bands.SampleLevel(smooth, float2(x, y + 0.125f), 0.0f).rgb;
    }

    const View object = raw_view(object_word), camera = constant_view(camera_word);
    const Four now = four_at(object.buffer(), object, 0u), sees = four_at(camera.buffer(), camera, 0x160u);
    const float3 n = normal_in(axes), t = tangent_in(axes, n);
    const float4 place = now.through(p);

    Vertex v;
    v.pos = sees.through(place);
    v.col0 = rounded(colour);
    v.col1 = rounded(shade);
    v.tc0 = uv;
    v.tc1 = rounded(float4(unit(now.turned(n)), length(now.x.xyz)));
    v.tc4 = float4(rounded(now.turned(t)), third_axis_side(axes));
    v.tc3 = float4(place.xyz, 0.0f);
    v.tc21 = rounded(second);
    v.tc14 = rounded(first);
    vertices[lane] = v;
}
