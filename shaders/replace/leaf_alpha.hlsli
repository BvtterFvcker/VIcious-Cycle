// Sun rays through cut-out materials (leaves, fences): a hit on such a triangle counts only where
// its texture's alpha at the hit reaches the material's cutoff. Reads the 116-byte material record
// and the packed UVs the programs' first material test reads. Used only on the accept path that
// tests no texture; a missing view or record keeps the hit.

// A mesh buffer the record names: the lane's own heap slot and the bytes by which its view begins early.
struct LeafBuffer
{
    uint slot;
    uint shift;
};

LeafBuffer leaf_buffer(uint slot)
{
    LeafBuffer b;
    b.slot = slot;
    b.shift = view_shifts.Load(slot * 4u);
    return b;
}

uint leaf_at(LeafBuffer b, uint offset)
{
    const uint pos = b.shift + offset;
    return min(pos < b.shift ? offset : pos, 0x7fffffc0u) & ~3u;
}

uint leafCorner(LeafBuffer indices, uint pos)
{
    ByteAddressBuffer words = ResourceDescriptorHeap[NonUniformResourceIndex(indices.slot)];
    return (words.Load(leaf_at(indices, pos)) >> ((pos & 2u) * 8u)) & 0xffffu;
}

float2 leafUV(LeafBuffer vertices, uint header, float scale, uint corner)
{
    ByteAddressBuffer words = ResourceDescriptorHeap[NonUniformResourceIndex(vertices.slot)];
    const uint pos = leaf_at(vertices, ((header >> 7u) & 0x01fffffcu) + corner * ((header >> 3u) & 60u));
    if ((header & 15u) == 2u)
        return asfloat(words.Load2(pos));
    const uint a = words.Load(pos);
    const int2 both = int2(asint(a << 16) >> 16, asint(a) >> 16);
    return max(float2(both) / 32767.0f, -1.0f) * scale;
}

// `rec` holds the record at byte `addr`; `kind` is its first two words.
bool leafAccept(ByteAddressBuffer rec, uint addr, uint2 kind, uint prim, float2 bary, SamplerState samp)
{
    if ((kind.x & 0x3c000u) != 0u)
        return true;
    const float cutoff = asfloat(rec.Load(addr + 84u));
    if (!(cutoff > 0.0f && cutoff <= 1.0f))
        return true;
    const uint3 slots = uint3(rec.Load2(addr + 12u), rec.Load(addr + 52u)) & 0x07ffffffu; // indices, vertices, texture
    if (min(slots.x, min(slots.y, slots.z)) == 0u || max(slots.x, max(slots.y, slots.z)) > 606782u)
        return true;
    const LeafBuffer indices = leaf_buffer(slots.x);
    ByteAddressBuffer index_words = ResourceDescriptorHeap[NonUniformResourceIndex(indices.slot)];
    const uint2 head = index_words.Load2(leaf_at(indices, 0u)); // where the triangles stand, their count
    if (prim >= head.y)
        return true;
    const LeafBuffer vertices = leaf_buffer(slots.y);
    ByteAddressBuffer vertex_words = ResourceDescriptorHeap[NonUniformResourceIndex(vertices.slot)];
    const uint header = vertex_words.Load(leaf_at(vertices, 12u));
    if (((header >> 3u) & 60u) == 0u)
        return true;
    const uint triStart = ((head.x << 4u) & 0x1ffff0u) | 12u;
    const uint packedTri = index_words.Load(leaf_at(indices, triStart + prim * 4u));
    const uint2 cluster = index_words.Load2(leaf_at(indices, 12u + ((packedTri >> 17u) & 0x7ff0u)));
    const uint base = triStart + head.y * 4u + (((cluster.x << 2u) & 65536u) | (cluster.y & 0xffffu)) * 2u;
    const uint i0 = leafCorner(indices, base + ((packedTri << 1u) & 254u));
    const uint i1 = leafCorner(indices, base + ((packedTri >> 6u) & 254u));
    const uint i2 = leafCorner(indices, base + ((packedTri >> 13u) & 254u));
    const bool flip = (kind.y & 64u) != 0u;
    const float scale = asfloat(vertex_words.Load(leaf_at(vertices, 124u)));
    float2 uv = (1.0f - bary.x - bary.y) * leafUV(vertices, header, scale, flip ? i2 : i0)
              + bary.x * leafUV(vertices, header, scale, i1)
              + bary.y * leafUV(vertices, header, scale, flip ? i0 : i2);
    const float4 st = asfloat(rec.Load4(addr + 68u));
    uv = uv * st.xy + st.zw;
    if (!all(isfinite(uv)))
        return true;
    Texture2D<float4> tex = ResourceDescriptorHeap[NonUniformResourceIndex(slots.z)];
    return tex.SampleLevel(samp, uv, 0.0f).a >= cutoff;
}
