// The painted parts of vehicles, as a mesh program (paired with pixels 19acd330dacc8f32 and 4b3d2c8f7a15e7a1). With
// BENDS the vertices follow up to four parts in shares, else each belongs to one; with DENTS a cage about the part
// moves them where it was hit.
//
// User data: ud[2].x table A, .y table B, .z table C (the material's constants), ud[3].y which meshlet a group takes.
// The vertices' bytes at the root view t3.
//
// The group tells the card its own counts, known from the meshlet's head before any vertex is worked on. Colours,
// the place from the camera and the directions go to the pixel rounded to half floats, the places in the pictures,
// in the mesh and on the screen whole.
#define USER_ZERO 17
#define ROUNDS_TWICE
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
    linear float4 col0 : COLOR0;                // the vertex' colour the paint asks for, or its layer
    linear float4 col1 : COLOR1;                // the second colour
    nointerpolation uint col3 : COLOR3;         // four bytes: the part's paints and dirt
    nointerpolation uint tc20 : TEXCOORD20;
    linear float4 tc0 : TEXCOORD0;              // places in the pictures: the first two
    linear float2 tc1 : TEXCOORD1;              // the third
    linear float2 tc2 : TEXCOORD2;              // the fourth, never moved
    // (the fourth place of the next three is taken: TEXCOORD22 would else lie beside the first, not where the
    // pixels read it)
    linear float3 tc3 : TEXCOORD3;              // place from the camera
    linear float none3 : TEXCOORD60;
    linear float3 tc4 : TEXCOORD4;              // normal
    linear float none4 : TEXCOORD61;
    linear float3 tc13 : TEXCOORD13;            // normal in the mesh
    linear float none13 : TEXCOORD62;
    linear float4 tc5 : TEXCOORD5;              // tangent, the third axis' side
    linear float4 tc6 : TEXCOORD6;              // third axis; the turn of the metal's grain about the normal, in half turns
#ifdef DENTS
    linear float3 tc7 : TEXCOORD7;              // the grain's direction
    linear float none7 : TEXCOORD63;
    linear float3 tc8 : TEXCOORD8;              // and across it
    linear float none8 : TEXCOORD64;
#endif
    linear float3 tc10 : TEXCOORD10;            // place in the mesh
    linear float tc22 : TEXCOORD22;             // how much a dent grew or shrank the metal here
    linear float4 tc19 : TEXCOORD19;            // last frame's place, in pixels
};

// A place in the pictures through the material's move, whose last column is scaled by the material too.
struct Move
{
    float3 u, v;

    float2 of(float2 p) { return float2(mad(u.x, p.x, mad(u.y, p.y, u.z)), mad(v.x, p.x, mad(v.y, p.y, v.z))); }
};

Move move_of(float3 material, uint block, View moves)
{
    Move m;
    m.u = float3(1.0f, 0.0f, 0.0f);
    m.v = float3(0.0f, 1.0f, 0.0f);
    [branch]
    if (material.x >= 0.0f)
    {
        const uint at = block * 96u + uint(material.x) * 12u;
        m.u = moves.buffer().Load<float3>(moves.at(at)) * float3(1.0f, 1.0f, material.y);
        m.v = moves.buffer().Load<float3>(moves.at(at + 48u)) * float3(1.0f, 1.0f, material.z);
    }
    return m;
}

#ifdef DENTS
// What a cage does at one vertex.
struct Dent
{
    float3 place, normal, tangent, grain;
    float growth;       // how far the space's volume is from what it was
    bool moved;         // the place is the thing's already, no longer the part's
};

// A dent list's entry, four numbers of any kind.
float4 cage_at(Buffer<float4> list, uint at) { return list.Load(min(at, 0x07ffffffu)); }

// The cage is a grid of cells about the part; every corner has a place at rest and how far the hits moved it. In
// between it goes evenly along the three axes, and directions turn as the space about them did.
//   ud `wear`: byte 0x604 or 0x608 the corners' moves in list 0x980 (~0: none), byte 0x60c the cage in list 0x680.
//   the cage: its count of cells (fourth number), then where corners' places and cells begin, then those.
Dent dented(Dent d, uint table, View wears, uint wear, bool last_set, View cage, uint2 stored, bool whole)
{
    const uint moves_at = wears.buffer().Load(wears.at(wear + (last_set ? 0x608u : 0x604u)));
    [branch]
    if (moves_at == ~0u || (stored.x & 0x8000u) != 0u)
        return d;
    const uint cage_from = wears.buffer().Load(wears.at(wear + 0x60cu)), cell = stored.x & 0xffffu;
    Buffer<float4> cages = ResourceDescriptorHeap[min(table_word(table, 0x680u), TITLE_VIEW_LIMIT)];
    [branch]
    if (cell >= asuint(cage_at(cages, cage_from).w))
        return d;
    Buffer<float4> moves = ResourceDescriptorHeap[min(table_word(table, 0x980u), TITLE_VIEW_LIMIT)];
    const uint2 begins = asuint(cage_at(cages, cage_from + 1u).xy) + cage_from;     // corners' places, cells
    const uint4 pairs = asuint(cage_at(cages, begins.y + cell));

    // A corner taken away takes its vertices along: they all fall together.
    d.moved = true;
    const uint4 first = asuint(cage_at(moves, moves_at + (pairs.x & 0xffffu)));
    [branch]
    if (first.x == ~0u || (whole && int(first.w) < 0))
    {
        d.place = 0.0f;
        return d;
    }

    // Eight corners: bit 0 of the number along z, bit 1 along y, bit 2 along x.
    float3 rest[8], bent[8], shift = 0.0f;
    const float3 f = float3(stored.x >> 16u, stored.y & 0xffffu, stored.y >> 16u) * asfloat(0x37800080u), e = 1.0f - f;
    [unroll]
    for (uint i = 0u; i < 8u; i++)
    {
        const uint corner = pairs[i >> 1u] >> (i << 4u & 16u) & 0xffffu;
        const float3 by = cage_at(moves, moves_at + corner).xyz;
        rest[i] = cage_at(cages, begins.x + corner).xyz;
        bent[i] = rest[i] + by;
        shift = mad(by, (i & 4u ? f.x : e.x) * (i & 2u ? f.y : e.y) * (i & 1u ? f.z : e.z), shift);
    }
    float3x3 R = 0.0f, P = 0.0f;        // rows: how the place goes along x, y, z; at rest and bent
    [unroll]
    for (uint k = 0u; k < 4u; k++)
    {
        const uint low = k & 1u, high = k >> 1u;
        const uint x = high << 1u | low, y = high << 2u | low, z = k << 1u;
        const float wx = (high ? f.y : e.y) * (low ? f.z : e.z), wy = (high ? f.x : e.x) * (low ? f.z : e.z);
        const float wz = (high ? f.x : e.x) * (low ? f.y : e.y);
        R[0] = mad(rest[x | 4u] - rest[x], wx, R[0]);
        P[0] = mad(bent[x | 4u] - bent[x], wx, P[0]);
        R[1] = mad(rest[y | 2u] - rest[y], wy, R[1]);
        P[1] = mad(bent[y | 2u] - bent[y], wy, P[1]);
        R[2] = mad(rest[z | 1u] - rest[z], wz, R[2]);
        P[2] = mad(bent[z | 1u] - bent[z], wz, P[2]);
    }
    // The turn of the space itself: from rest to bent, F; directions go by its inverse, turned over.
    float3 a = cross_of(R[1], R[2]), b = cross_of(R[2], R[0]), c = cross_of(R[0], R[1]);
    const float over = rcp(dot(R[0], a));
    a *= over; b *= over; c *= over;
    const float3 f0 = mad(P[2], c.x, mad(P[1], b.x, P[0] * a.x)), f1 = mad(P[2], c.y, mad(P[1], b.y, P[0] * a.y));
    const float3 f2 = mad(P[2], c.z, mad(P[1], b.z, P[0] * a.z));
    float3 g0 = cross_of(f1, f2), g1 = cross_of(f2, f0), g2 = cross_of(f0, f1);
    const float volume = dot(f0, g0), back = rcp(volume);
    d.growth = abs(clamp(volume - 1.0f, -1.0f, 1.0f));

    // The cage's own axes among the thing's.
    const ByteAddressBuffer bytes = cage.buffer();
    const float3 c0 = bytes.Load<float3>(cage.fixed(0u)), c1 = bytes.Load<float3>(cage.fixed(12u)), c2 = bytes.Load<float3>(cage.fixed(24u));
    d.place += mad(c2, shift.z, mad(c1, shift.y, c0 * shift.x));
    const float3 n = mad(c2, d.normal.z, mad(c1, d.normal.y, c0 * d.normal.x)) * back;
    const float3 t = mad(c2, d.tangent.z, mad(c1, d.tangent.y, c0 * d.tangent.x)) * back;
    const float3 g = mad(c2, d.grain.z, mad(c1, d.grain.y, c0 * d.grain.x)) * back;
    d.normal = unit(mad(g2, n.z, mad(g1, n.y, g0 * n.x)));
    d.tangent = unit(mad(g2, t.z, mad(g1, t.y, g0 * t.x)));
    d.grain = unit(mad(g2, g.z, mad(g1, g.y, g0 * g.x)));
    return d;
}
#endif

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint3 tables = user_row(2u).xyz;
    const uint cut = user_row(3u).y;
    // Table B: the draw, its record, the paints; the meshlets, the screen, the object's matrices, the parts; the camera.
    const uint b_list = tables.y >> 5u << 2u;
    const uint4 b_words = t_tables.Load4(b_list);
    const uint4 b_more = t_tables.Load4(b_list + 20u);
    const uint camera_word = t_tables.Load(b_list + 36u);

    const Meshlets meshlets = meshlets_of(b_more.x);
    const Work work = work_of_one(meshlets, cut, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    // The vertex as its mesh stores it.
    const uint i = work.vertex;
    const uint4 forms = t_vertices.Load4(0u);        // place, colour, axes, first place in the pictures
    const uint second = t_vertices.Load(0x10u);
    const uint4 more = t_vertices.Load4(0x2cu);      // the grain's direction, second and third colour, third place in the pictures
    const uint fourth = t_vertices.Load(0x3cu);
    const float3 p = place_in_mesh(t_vertices, forms.x, i);
    const float4 colour0 = colour_of(t_vertices, forms.y, i), colour1 = colour_in(t_vertices.Load(attribute(more.y, i)));
    const uint axes = t_vertices.Load(attribute(forms.z, i));
    const float3 n = normal_in(axes), t = tangent_in(axes, n);
    const float side = third_axis_side(axes);

    // Its part's matrices, now and last frame.
    const View draw = raw_view(b_words.x);
    const View maps = raw_view(table_word(tables.x, 0xac0u)), rows = raw_view(table_word(tables.x, 0xa0u));
    const uint2 first = draw.buffer().Load2(draw.fixed(0x30u));     // of the draw's matrices: this frame's, last frame's
    const ByteAddressBuffer row_bytes = rows.buffer();
#ifdef BENDS
    Shares shares = shares_of(t_vertices, i, true);
    shares.part = matrices_of(draw, maps, shares.part);
    const Rows now = blended(row_bytes, rows, shares, first.x), before = blended(row_bytes, rows, shares, first.y);
#else
    const uint2 matrices = first + matrices_of(draw, maps, part_of(t_vertices, meshlets, i)).x;
    const Rows now = rows_at(row_bytes, rows, matrices.x * 48u), before = rows_at(row_bytes, rows, matrices.y * 48u);
#endif
    const uint grain_bits = t_vertices.Load(attribute(more.x, i));

    // The object's record: which paints it wears, which moves of the pictures are its own.
    const View number = raw_view(b_words.z), records = raw_view(table_word(tables.x, 0xb20u));
    const ByteAddressBuffer record_bytes = records.buffer();
    const uint number_of = number.buffer().Load(number.fixed(0x14u)), record = number_of * 48u;
    const uint block = record_bytes.Load(records.at(record | 4u)) >> 16u, wear = (record_bytes.Load(records.at(record + 36u)) >> 16u) * 1580u;
    const View wears = raw_view(table_word(tables.x, 0xa00u));

    float3 q, q_last, N = n, T = t, grain = direction_in(grain_bits);
    float facing = n.z, growth = 0.0f;
#ifdef DENTS
    const View cage = raw_view(b_words.y);
    bool in_part = true;
    [branch]
    if (dot(now.x.xyz, now.x.xyz) > 0.0f)
    {
        Dent d;
        d.place = p; d.normal = n; d.tangent = t; d.grain = grain; d.growth = 0.0f; d.moved = false;
        d = dented(d, tables.x, wears, int(number_of) >= 0 ? wear : ~0u * 1580u, number.buffer().Load(number.fixed(0x30u)) != 0u, cage,
                   t_vertices.Load2(attribute(t_vertices.Load(0x44u), i)), draw.buffer().Load(draw.fixed(0x54u)) == 0u);
        q = d.place; N = d.normal; T = d.tangent; grain = d.grain; growth = d.growth; in_part = !d.moved;
        facing = N.z;
    }
    else
    {
        q = 0.0f;
        in_part = false;
    }
    [branch]
    if (in_part)
    {
        q_last = before.place(q);
        q = now.place(q);
        N = now.turned(N); T = now.turned(T); grain = now.turned(grain);
    }
    else
    {
        // Last frame: back through this frame's part and out through last frame's, by two low bits of the cage's rows.
        const ByteAddressBuffer cage_bytes = cage.buffer();
        const float4 l0 = cage_bytes.Load<float4>(cage.fixed(36u));
        q_last = q;
        if ((asuint(l0.x) & 1u) == 0u)
        {
            const float3 moved_by = float3(now.x.w, now.y.w, now.z.w);
            const float3 at = mad(now.z.xyz, q.z, mad(now.y.xyz, q.y, now.x.xyz * q.x));
            q_last = before.place(at - mad(now.z.xyz, moved_by.z, mad(now.y.xyz, moved_by.y, now.x.xyz * moved_by.x)));
        }
        if ((asuint(l0.y) & 1u) != 0u)
        {
            Rows late;
            late.x = l0;
            late.y = cage_bytes.Load<float4>(cage.fixed(52u));
            late.z = cage_bytes.Load<float4>(cage.fixed(68u));
            q_last = late.place(q_last);
        }
    }
#endif
    // By the first colour's last byte the part, by the second's the paint; a bit a part says whether the two high
    // bytes are the paint's.
    const View parts = raw_view(b_more.w), paints = raw_view(b_words.w);
    const uint part = uint(255.0f * colour0.w), paint = uint(255.0f * colour1.w);
    const uint of_part = parts.buffer().Load(parts.at(part << 2u)), small_part = of_part < 256u ? of_part : 0u;
    const bool plain = (wears.buffer().Load(wears.fixed(wear + 876u + (part >> 3u & 0x1ffffffcu))) >> (part & 31u) & 1u) != 0u;
    uint bytes = paint << 8u | small_part | 0xffff0000u;
    [branch]
    if (!plain)
    {
        const uint of_paint = paints.buffer().Load(paints.at(paint * 16u + 12u));
        bytes = bytes & 0xffffu | (of_paint - 1u) << 24u | ((of_paint >> 8u) - 1u) << 16u & 0x00ff0000u;
    }

    // Which colour the pixel gets.
    const uint mode = wears.buffer().Load(wears.fixed(wear + 0x3b0u));
    float4 colour = mode == 1u ? colour1 : colour0;
    [branch]
    if (mode >= 2u)
    {
        const View layers = raw_view(table_word(tables.x, 0xaa0u));
        const uint layer = parts.buffer().Load(parts.fixed(0x400u)) + small_part;
        colour.w = saturate(saturate(facing) + f16tof32(layers.buffer().Load(layers.at(layer * 100u + 52u)) >> 16u));
        if (mode == 2u)
            colour.rgb = colour_in(t_vertices.Load(attribute(more.z, i))).rgb;
    }

    const View material = constant_view(table_word(tables.z, 0u));
    const Move move = move_of(material.buffer().Load<float3>(material.fixed(0xb4u)), block, raw_view(table_word(tables.x, 0x600u)));

    const View object = raw_view(b_more.z), camera = constant_view(camera_word);
    const ByteAddressBuffer object_bytes = object.buffer(), camera_bytes = camera.buffer();
    const Four thing = four_at(object_bytes, object, 0u), thing_last = four_at(object_bytes, object, 0x40u);
    const Four sees = four_at(camera_bytes, camera, 0x160u), saw = four_at(camera_bytes, camera, 0x1a0u);
    const View screen = raw_view(b_more.y);
    const float2 size = screen.buffer().Load<float2>(screen.fixed(0x44u));

#ifndef DENTS
    q = now.place(p);
    q_last = before.place(p);
    N = now.turned(n); T = now.turned(t); grain = now.turned(grain);
#endif
    const float3 B = cross_of(T, N) * side;
    const float3 P = thing.through(q).xyz;
    const float3 normal = unit(thing.turned(N));
    const float3 tangent = unit(thing.turned(T));
    const float4 last = saw.through(thing_last.through(q_last));

    Vertex v;
    v.pos = sees.through(P);
    v.col0 = rounded(colour);
    v.col1 = float4(rounded(colour1.rgb), 0.0f);
    v.col3 = bytes;
    v.tc20 = 0u;
    v.tc0 = float4(move.of(picture_place(t_vertices, forms.w, i)), move.of(picture_place(t_vertices, second, i)));
    v.tc1 = move.of(picture_place(t_vertices, more.w, i));
    v.tc2 = picture_place(t_vertices, fourth, i);
    v.tc3 = rounded(P);
    v.tc4 = rounded(normal);
    v.tc13 = rounded(n);
    v.none3 = v.none4 = v.none13 = 0.0f;
    v.tc5 = float4(rounded(tangent), side);
    v.tc6 = rounded(float4(unit(cross_of(tangent, normal) * side), atan2(dot(grain, B), dot(grain, T)) * 0.318309873f));
#ifdef DENTS
    const float3 along = unit(thing.turned(grain));
    v.tc7 = rounded(along);
    v.tc8 = rounded(unit(cross_of(along, normal) * side_in(grain_bits)));
    v.none7 = v.none8 = 0.0f;
#endif
    v.tc10 = p;
    v.tc22 = growth;
    v.tc19 = float4(last.xy * float2(0.5f, -0.5f) * size, last.zw);
    vertices[lane] = v;
}
