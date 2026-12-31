// What the mesh programs of things with moving parts share (vehicles): the part a vertex belongs to, the parts'
// matrices. Included after mesh_views.hlsli.

// Which part vertex `i` belongs to: one for the whole mesh, or a byte or two a vertex.
uint part_of(ByteAddressBuffer b, Meshlets m, uint i)
{
    const uint form = m.header.x >> 17u & 0xfffu;
    uint part = form;
    [branch]
    if ((m.header.x & 0x60000000u) != 0x60000000u)
    {
        const uint at = (b.Load(0x20u) >> 7u & 0x1fffffcu) + (i << (form & 31u));
        part = b.Load(at & ~3u) >> (at << 3u & 24u) & (form != 0u ? 0xffffu : 0xffu);
    }
    return part;
}

// Their places among the draw's matrices. A draw that brings only some of them has a map: which there are of each
// sixteen, and how many come before those; the others take the first.
uint4 matrices_of(View draw, View maps, uint4 parts)
{
    const ByteAddressBuffer bytes = draw.buffer(), map_bytes = maps.buffer();
    const uint map = bytes.Load(draw.at(0x74u));
    [branch]
    if (map != ~0u)
    {
        const uint4 numbers = bytes.Load(draw.at(0x54u)) + parts, bits = 1u << (numbers & 15u);
        const uint4 at = map + (numbers >> 2u & 0x3fcu);
        const uint4 words = uint4(map_bytes.Load(maps.at(at.x)), map_bytes.Load(maps.at(at.y)),
                                  map_bytes.Load(maps.at(at.z)), map_bytes.Load(maps.at(at.w)));
        parts = select((words & bits) != 0u, countbits(words & (bits - 1u)) + (words >> 16u) + 1u, 0u);
    }
    return parts & 0xfffu;
}

// Three rows of four: a place through them, and a direction.
struct Rows
{
    float4 x, y, z;

    float3 turned(float3 v) { return float3(mad(x.z, v.z, mad(x.y, v.y, x.x * v.x)), mad(y.z, v.z, mad(y.y, v.y, y.x * v.x)), mad(z.z, v.z, mad(z.y, v.y, z.x * v.x))); }
    float3 place(float3 p)
    {
        precise const float3 r = onto(float3(x.z, y.z, z.z), p.zzz, onto(float3(x.y, y.y, z.y), p.yyy, float3(x.x, y.x, z.x) * p.x)) + float3(x.w, y.w, z.w);
        return r;
    }
};

Rows rows_at(ByteAddressBuffer b, View v, uint at)
{
    Rows r;
    r.x = b.Load<float4>(v.at(at));
    r.y = b.Load<float4>(v.at(at + 16u));
    r.z = b.Load<float4>(v.at(at + 32u));
    return r;
}

// How much a vertex follows each of up to four parts, and which: a byte each, or two (four in some meshes) for the
// parts. A share of 0 ends the list.
struct Shares
{
    float4 much;
    uint4 part;
};

Shares shares_of(ByteAddressBuffer b, uint i, bool two_bytes)
{
    const uint form = b.Load(0x20u), at = attribute(form, i);
    Shares s;
    // 255ths as the title makes them: a 256th, and a 255th of that on top.
    const uint much = b.Load(attribute(b.Load(0x18u), i));
    precise const float4 most = float4(much & 255u, much >> 8u & 255u, much >> 16u & 255u, much >> 24u) * 0.00390625f, more = most * 0.00392156886f;
    precise const float4 whole = most + more;
    s.much = whole;
    [branch]
    if ((form & 15u) == 5u)
        s.part = b.Load(at) >> uint4(0u, 8u, 16u, 24u) & 0xffu;
    else if (two_bytes)
        s.part = b.Load2(at).xxyy >> uint4(0u, 16u, 0u, 16u) & 0xffffu;
    else
        s.part = b.Load4(at) & 0xfffu;
    return s;
}

// The parts' matrices in those shares, theirs from number `first` on.
Rows blended(ByteAddressBuffer b, View v, Shares s, uint first)
{
    Rows sum = rows_at(b, v, (first + s.part.x) * 48u);
    sum.x *= s.much.x;
    sum.y *= s.much.x;
    sum.z *= s.much.x;
    for (uint k = 1u; k < 4u && s.much[k] != 0.0f; k++)
    {
        const Rows r = rows_at(b, v, (first + s.part[k]) * 48u);
        sum.x = onto(r.x, s.much[k].xxxx, sum.x);
        sum.y = onto(r.y, s.much[k].xxxx, sum.y);
        sum.z = onto(r.z, s.much[k].xxxx, sum.z);
    }
    return sum;
}
