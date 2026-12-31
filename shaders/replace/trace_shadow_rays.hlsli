// trace_shadow_rays.hlsli: the trace of the light shadow passes' CS_TraceShadowRays programs, shared by
// the replacements of _Full (07c93bfb77fecebb), _Eighth (96ccb14ef981fd85), _Quarter (0e64f14fae060d04),
// _Half (002e93a6cc2aa355) and FullAdaptive (dbdbf36298727135). Each program runs it twice per trace, on two
// copies of it: on the structure the light record's view-heap slot names, and on the pass's fixed view when
// that slot is 0 (dbdb has two traces, so four copies).
//
// What is shared and why it may be:
// - the walk is a host ray query with the console walk's flags and mask, the same in all twelve copies (the
//   readings' site tables: flags 0x14, mask 0xD5, the opaque test live, a commit ends the walk), and its
//   stop, the literal cap 0xFFFF in all twelve (shadow_rays_trace_at);
// - the candidate body is 07c9's translated code (its unmatched path, console 0x33E8-0x4220; the matched
//   path 0x257C-0x33E0 is the same code but for the reject below). The 32-bit programs' bodies are the same
//   loads, constants and samples (0e64 and 002e are 96cc's code). Where they differ, the host takes what this
//   text does:
//   - 96cc and 0e64 read the UV buffer's second-stream stride (0e64 also its base) from the first lane
//     outside a waterfall loop (96cc 0x34B8, 0e64 0x346C/0x3470); 07c9's code, used here, reads each
//     lane's own;
//   - the 32-bit forms branch on the owner match for the whole wave (96cc 0x2A68-0x2A6C) and read the
//     instance's fields at scalar addresses: on the console every lane in a body is at one instance (the
//     top level is walked wave-coherently); on the host each lane has its own candidate, and the match,
//     the reject and the instance's fields are the lane's own;
//   - the console's waterfall loops over per-lane descriptors are the lane's own descriptor, indexed per
//     lane (NonUniformResourceIndex).
//
// Every view comes from ResourceDescriptorHeap (README "Descriptors"); each lane has its own.

struct BindlessCBV_1_1_1
{
    float4 _m0[4096];
};

// A table's constant view, by its dword of the table's list (t252): with the top bit set its constants lie in
// the heap view (the raw view of the title's graphics heap as the card reads it in place, at the view heap
// slot after the null slot that ends the title's slots) at the offset in its low 28 bits times 16; otherwise
// the dword is the slot of a raw view that begins at them. Row `row` of them (16 bytes).
static const uint HEAP_VIEW_SLOT = 606783u;
float4 table_cbv(uint e, uint row)
{
    bool placed = (e >> 31u) != 0u;
    ByteAddressBuffer b = ResourceDescriptorHeap[min(placed ? HEAP_VIEW_SLOT : e, 999999u)];
    return asfloat(b.Load4((placed ? (e << 4u) : 0u) + (row << 4u)));
}
// The bytes (0, 4, 8 or 12) by which the raw view at each host view heap slot begins before the
// console's view (vicious_shader::emit::SLOT_SHIFTS, t253 space1): added to every byte offset through a
// view from the heap, except where the sum passes 2^32, as the translation does.
ByteAddressBuffer view_shifts : register(t253, space1);
uint shifted(uint slot, uint off) { uint s = view_shifts.Load<uint>(min(slot, 2097151u) * 4); uint b = off + s; return b < s ? off : b; }
// Whether title slot `slot` shows a structure to trace: the host puts 0x80 in that list for such a slot and for no
// other. A slot that shows anything else, or lies past the title's (606782, where the translation clamps view slots),
// is not traced: to trace it loses the card.
bool shows_structure(uint slot) { return slot < 606782u && view_shifts.Load<uint>(slot * 4) == 0x80u; }
ByteAddressBuffer heap_srv_raw(uint i) { ByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }
RWByteAddressBuffer heap_uav_raw(uint i) { RWByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_tex2d(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2DArray<float4> heap_tex2darray(uint i) { Texture2DArray<float4> r = ResourceDescriptorHeap[i]; return r; }
Buffer<float4> heap_buf(uint i) { Buffer<float4> r = ResourceDescriptorHeap[i]; return r; }
RWTexture2D<float> heap_rwtex2d_float(uint i) { RWTexture2D<float> r = ResourceDescriptorHeap[i]; return r; }
RWTexture2D<float4> heap_rwtex2d(uint i) { RWTexture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
RWBuffer<float> heap_rwbuf_float(uint i) { RWBuffer<float> r = ResourceDescriptorHeap[i]; return r; }

// The bytes by which the raw view at heap slot `slot` begins before the console's, and `off` moved by them (shifted, for
// more than one read of a view).
uint view_shift(uint slot) { return view_shifts.Load<uint>(min(slot, 2097151u) * 4); }
uint moved(uint shift, uint off) { uint b = off + shift; return b < shift ? off : b; }

// The byte offset of the word at `at`, held inside what a console view can span.
uint word_at(uint at) { return min(at, 2147483584u) & ~3u; }

// The heap slot of the view a record names.
uint named_slot(uint word) { return min(word & 134217727u, 606782u); }

// The signed 16-bit value in the low half of `word`, as -1 to 1.
float snorm16(uint word)
{
    precise float x = float(int(word << 16u) >> 16) / 32767.0f;
    return max(x, -1.0f);
}

// What the pass gives every candidate of one lane's ray (the program's registers, set before the walk).
struct ShadowRaysPass
{
    uint records;     // heap slot of the records R (slot 0 +0x280), clamped as the translation clamps it
    uint palette;     // heap slot of the palette of alpha test 2 (slot 0 +0x1C0)
    uint key52;       // owner key ((record +0x24 << 5) & 0xFFE00000) | (record +0x6C & 0x1FFFFF): 07c9 s52
    uint key53;       // (record +0x6C bit 23 ? 0x80000000 : 0) | bfe(record +0x8C, 3, 21): 07c9 s53
    float lod_scale;  // the level of detail's factor of t: 07c9 v26
};

// A candidate as the body reads it: the query's candidate getters.
struct ShadowRaysCandidate
{
    float t;           // v50: CandidateTriangleRayT
    float i;           // v59, I / den: CandidateTriangleBarycentrics().x
    float j;           // v60, J / den: CandidateTriangleBarycentrics().y
    uint contribution; // instance +52 & 0xFFFFFF: CandidateInstanceContributionToHitGroupIndex
    uint geometry;     // triangle +48 >> 8: CandidateGeometryIndex
    uint instance_id;  // instance +48 & 0xFFFFFF: CandidateInstanceID
    uint primitive;    // triangle +52 / +56 by the pointer's kind: CandidatePrimitiveIndex
};

// What the code after the walk reads (07c9 "Live at X"): the hit, t, I and J, and through the committed
// pointers the contribution, the geometry index and the primitive index; and the hit kind the commit writes
// (07c9 v37, 96cc v14: 0xFE front face, 0xFF back face, CommittedTriangleFrontFace), 0 when nothing is committed.
// And what the walk's stop leaves (shadow_rays_trace_at): `count`, the candidate loop's passes (the 32-bit
// programs' count register, which X tests > 0xFFFE: 96cc v38, 0e64 v36, 002e v31, dbdb v34 / v35), and `cap`,
// all ones where the loop stopped at the cap, else 0 (07c9 v53, which X tests == -1).
struct ShadowRaysHit
{
    bool hit;
    float t;
    float i;
    float j;
    uint contribution;
    uint geometry;
    uint primitive;
    uint kind;
    uint count;
    uint cap;
};

// A mesh's vertex stream: its heap slot, the lane's own, and that view's shift.
struct ShadowRaysStream
{
    uint slot;
    uint shift;
};

// Vertex `vertex`'s pair of the kind `head` describes: two floats, or two 16-bit parts of the stream's scale.
float2 shadow_rays_pair(ShadowRaysStream s, uint head, uint vertex)
{
    ByteAddressBuffer b = ResourceDescriptorHeap[NonUniformResourceIndex(s.slot)];
    const uint at = word_at(vertex * ((head >> 3u) & 60u) + ((head >> 7u) & 33554428u));
    if ((head & 15u) == 2u)
    {
        return asfloat(b.Load2(moved(s.shift, at)));
    }
    const float scale = asfloat(b.Load(moved(s.shift, 124u)));
    const uint both = b.Load(moved(s.shift, at));
    precise float2 pair = float2(scale * snorm16(both), scale * snorm16(both >> 16u));
    return pair;
}

// The pair at the candidate's point: the corners' pairs by their weights.
float2 shadow_rays_point(ShadowRaysStream s, uint head, uint3 vertices, float3 weights)
{
    const float2 a = shadow_rays_pair(s, head, vertices.x);
    const float2 b = shadow_rays_pair(s, head, vertices.y);
    const float2 c = shadow_rays_pair(s, head, vertices.z);
    precise float2 ab = weights.x * a + weights.y * b;
    precise float2 abc = weights.z * c + ab;
    return abc;
}

// The candidate's three vertices, from the mesh's packed index buffer: a word a triangle holds three 7-bit steps from
// the vertex its cluster begins at.
uint3 shadow_rays_vertices(uint slot, uint primitive)
{
    ByteAddressBuffer b = ResourceDescriptorHeap[NonUniformResourceIndex(slot)];
    const uint shift = view_shift(slot);
    const uint2 head = b.Load2(moved(shift, 0u));
    const uint first = ((head.x << 4u) & 2097136u) | 12u;
    const uint steps = b.Load(moved(shift, word_at((primitive << 2u) + first)));
    const uint2 cluster = b.Load2(moved(shift, word_at(12u + ((steps >> 17u) & 32752u))));
    const uint base = first + (head.y << 2u) + ((((cluster.x << 2u) & 65536u) | (cluster.y & 65535u)) << 1u);
    const uint3 at = base + (uint3(steps << 1u, steps >> 6u, steps >> 13u) & 254u);
    const uint3 word = at & 2147483644u;
    const uint3 words = uint3(b.Load(moved(shift, word_at(word.x))), b.Load(moved(shift, word_at(word.y))), b.Load(moved(shift, word_at(word.z))));
    return (words >> ((at & 2u) << 3u)) & 65535u;
}

// The candidate body (07c9 C 0x2450, J 0x4224): whether the candidate stops the light. `reach` is the level of detail's
// length at the candidate, `kind` the hit kind the walk holds at its entry and `bound` the t the owner test compares with.
//
// The tests stand before the reads they spare: the owner needs none; most candidates end at the record's flags or at
// its cutoff; the mesh's streams are read for a leaf or a fence, the palette for one that names a second texture.
bool shadow_rays_body_at(ShadowRaysCandidate c, ShadowRaysPass p, SamplerState s0, float reach, uint kind, float bound)
{
    // The owner of the light (0x2510-0x2574) casts no shadow of it where its record says so (key53 bit 31, 0x2580-0x258C),
    // else only up to `bound` for a walk entered with a front face hit (0x259C-0x25BC). The walk writes its hit kind only
    // at a commit, which ends it: so the kind to ask is the one it is entered with.
    const uint high = (((c.instance_id >> 7u) & 131071u) << 4u) | ((c.contribution >> 20u) & 15u);
    const bool owner = (p.key53 & 2147483647u) == high || p.key52 == (((c.instance_id & 127u) << 21u) | high);
    if (owner && ((p.key53 >> 31u) != 0u || (kind == 254u && bound < c.t)))
    {
        return false;
    }
    ByteAddressBuffer records = heap_srv_raw(p.records);
    const uint shift = view_shift(p.records);
    const uint record = (c.geometry + (c.contribution & 16383u)) * 116u;
    const uint flags = records.Load(moved(shift, record));
    if ((flags & 245760u) != 0u)
    {
        return false;
    }
    const float cutoff = asfloat(records.Load(moved(shift, record + 84u)));
    if (!(0.0f < cutoff))
    {
        return true;
    }

    // The first texture.
    const uint4 mesh = records.Load4(moved(shift, record + 4u)); // flags, -, the index buffer, the vertex stream
    const uint2 textures = records.Load2(moved(shift, record + 52u)); // the first texture, the palette's row
    const float4 place = asfloat(records.Load4(moved(shift, record + 68u)));
    uint3 vertices = shadow_rays_vertices(named_slot(mesh.z), c.primitive);
    if ((mesh.x & 64u) != 0u)
    {
        vertices = vertices.zyx;
    }
    precise float not_i = 1.0f - c.i;
    precise float rest = not_i - c.j;
    const float3 weights = float3(rest, c.i, c.j);
    ShadowRaysStream stream;
    stream.slot = named_slot(mesh.w);
    stream.shift = view_shift(stream.slot);
    ByteAddressBuffer vertex = ResourceDescriptorHeap[NonUniformResourceIndex(stream.slot)];
    const uint4 heads = vertex.Load4(moved(stream.shift, 4u)); // of the second texture's row, -, the first pairs, the second
    const float2 uv = shadow_rays_point(stream, heads.z, vertices, weights);
    precise float2 scaled = place.xy * uv;
    precise float2 at = scaled + place.zw;

    // The level: 7 + log2 of twice the reach, no more than the level at which the texture's lesser side has 64 texels.
    Texture2D<float4> first = ResourceDescriptorHeap[NonUniformResourceIndex(named_slot(textures.x))];
    uint2 size;
    first.GetDimensions(size.x, size.y);
    size = ((size - 1u) & 65535u) + 1u;
    precise float level = 7.0f + log2(reach + reach);
    precise float side = -1.0f + log2(min(float(size.x), float(size.y)));
    precise float last = -5.0f + side;
    const float lod = min(max(0.0f, level), max(0.0f, last));
    const bool stops = first.SampleLevel(s0, at, lod).w >= cutoff;
    if (!stops || (flags & 262144u) == 0u)
    {
        return stops;
    }

    // The second texture: its row and slot stand in the palette, by a byte of the triangle's first vertex.
    ByteAddressBuffer palette = heap_srv_raw(p.palette);
    const uint palette_shift = view_shift(p.palette);
    const uint tint = vertex.Load(moved(stream.shift, word_at(vertices.x * ((heads.x >> 3u) & 60u) + ((heads.x >> 7u) & 33554428u))));
    precise float share = 0.0039215688593685626983642578125f * float((tint >> 8u) & 255u);
    precise float entry = 63.0f * share;
    const uint row = textures.y + (uint(entry) << 4u);
    const float2 uv2 = shadow_rays_point(stream, heads.w, vertices, weights);
    const float3 across = asfloat(palette.Load3(moved(palette_shift, word_at(528u + row))));
    const float3 down = asfloat(palette.Load3(moved(palette_shift, word_at(656u + row))));
    precise float2 moved_x = float2(across.x, down.x) * uv2.x;
    precise float2 moved_xy = float2(across.y, down.y) * uv2.y + moved_x;
    precise float2 at2 = float2(across.z, down.z) + moved_xy;
    Texture2D<float4> second = ResourceDescriptorHeap[NonUniformResourceIndex(named_slot(palette.Load(moved(palette_shift, word_at(1936u + row)))))];
    return 0.125f <= second.SampleLevel(s0, at2, lod).w;
}

// No hit: what X reads after a walk that commits nothing (t is t max, I, J and the pointers 0), and a count of
// 0 below the cap.
ShadowRaysHit shadow_rays_miss(float tmax)
{
    ShadowRaysHit h;
    h.hit = false;
    h.t = tmax;
    h.i = 0.0f;
    h.j = 0.0f;
    h.contribution = 0u;
    h.geometry = 0u;
    h.primitive = 0u;
    h.kind = 0u;
    h.count = 0u;
    h.cap = 0u;
    return h;
}

// One copy's walk (07c9 heap copy: E 0x1E08, W [0x1E00, 0x4398), X 0x4398; the fixed copy the same at
// +0x2A00) as a host ray query on `scene`.
// - Flags 0x14: ACCEPT_FIRST_HIT_AND_END_SEARCH (a commit, opaque or from the body, takes the lane out of
//   the walk, 0x4388-0x4390) and CULL_BACK_FACING_TRIANGLES (cull multiplier 1, 0x232C; the instance's
//   flags enter as D3D12 uses them). No opacity flag: the opaque test is live (triangle +48 bit 0 and the
//   instance's flags, 0x2400-0x2444), so the host decides from the geometry's and the instance's flags,
//   and only non-opaque candidates reach the body. Mask 0xD5 (instance +48 & 0xD5000000, 0x21B4).
// - The ray: [t min, t max) on the console (0x23D0, 0x23E0), [t min, t max] on the host; a candidate at
//   exactly t max may differ. D3D12 takes no t min below 0: the host traces
//   [max(t min, 0), t max], so a candidate in [t min, 0) is not found. A ray that is not a line (a part of
//   it not finite, or no direction) or has no range left is a miss and is not traced: a card may hang on one,
//   and the console's walk finds nothing with it either.
// - The root load (header +48) is the constant 1: the root skip of the 32-bit form is never taken.
// - The stop: every walk of the five programs counts its passes and leaves at a count of 0xFFFF, a literal in
//   the code, and X counts a capped lane as a hit. 07c9 counts the wave's passes (s19 += 1, then
//   `s_cmpk_gt_u32 s19, 0xfffe` before the pass's node test: 0x1FC4/0x1FCC, fixed 0x49C4/0x49CC; the lanes
//   still in the walk get v53 = -1 and leave it), and X tests v53 == -1 (0x43A0, 0x6DA0). The 32-bit forms
//   count each lane's node visits (+1 at each top- and bottom-level pass) and end the lane after the pass
//   when !(0xFFFF > count) (`v_cmp_gt_u32 0xffff, count`: 96cc v38 0x4794, fixed 0x722C; 0e64 v36 0x4744,
//   0x71E4; 002e v31 0x468C, 0x712C; dbdb trace 1 v34 0x4824, v35 0x7374, trace 2 v34 0xCC34, v35 0xF754),
//   and X tests count > 0xFFFE (96cc 0x7334, 0x76E4; 0e64 0x72EC, 0x769C; 002e 0x7234, 0x75E4; dbdb 0x74A4,
//   0x788C, 0xF854, 0xFB7C). A capped lane has nothing committed (a commit ends the walk first), so X reads
//   the committed pointers as 0: the console's hit path then reads the structure's header through them, which
//   the host has not; the host gives what the query holds, the miss's values (t max; I, J, contribution,
//   geometry, primitive and kind 0). Here the candidate loop counts its passes from 0, one per candidate,
//   and before a candidate's body ends the query at count > 0xFFFE (the same test as 0xFFFF > count failing),
//   with `count` and `cap` (all ones) in the result. A pass of the console's walk is a node visit and a pass
//   of the candidate loop is a candidate, and a ray has at most as many candidates as node visits (07c9: as
//   the wave has passes): so the host's stop never ends a ray the console would not have ended, and it may
//   let one go on that the console would have ended.
// - The LDS stack and the walk's registers are gone with the walk.
// - `kind` and `bound`: the hit kind the walk is entered with and the matched path's bound (shadow_rays_body_at).
ShadowRaysHit shadow_rays_trace_at(RaytracingAccelerationStructure scene, float3 origin, float tmin, float3 direction,
                                   float tmax, ShadowRaysPass p, SamplerState s0, uint kind, float bound)
{
    ShadowRaysHit h = shadow_rays_miss(tmax);
    float t0 = max(tmin, 0.0f);
    if (!(t0 < tmax) || isnan(tmin) || !all(isfinite(origin)) || !all(isfinite(direction)) || all(direction == 0.0f))
    {
        return h;
    }
    // The level's part that does not change with t: 0, or not a number where the origin's length is none.
    precise float across = origin.x * origin.x + origin.y * origin.y;
    precise float length2 = origin.z * origin.z + across;
    precise float lod_add = sqrt(length2) * 0.0f + 0.0f;
    precise float lod_scale = 0.0f + p.lod_scale;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_CULL_BACK_FACING_TRIANGLES | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    RayDesc ray = { origin, t0, direction, tmax };
    q.TraceRayInline(scene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, 0xD5u, ray);
    while (q.Proceed())
    {
        // The stop (above): a capped lane leaves with nothing committed.
        h.count += 1u;
        if (h.count > 65534u)
        {
            h.cap = 4294967295u;
            q.Abort();
            break;
        }
        // A non-opaque candidate: the body (C 0x2450 to J 0x4224).
        ShadowRaysCandidate c;
        c.t = q.CandidateTriangleRayT();
        float2 b = q.CandidateTriangleBarycentrics();
        c.i = b.x;
        c.j = b.y;
        c.contribution = q.CandidateInstanceContributionToHitGroupIndex();
        c.geometry = q.CandidateGeometryIndex();
        c.instance_id = q.CandidateInstanceID();
        c.primitive = q.CandidatePrimitiveIndex();
        // The commit ends the lane's walk (0x4224).
        precise float reach = lod_scale * c.t + lod_add;
        if (shadow_rays_body_at(c, p, s0, reach, kind, bound))
        {
            q.CommitNonOpaqueTriangleHit();
            q.Abort();
        }
    }
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        h.hit = true;
        h.t = q.CommittedRayT();
        float2 b = q.CommittedTriangleBarycentrics();
        h.i = b.x;
        h.j = b.y;
        h.contribution = q.CommittedInstanceContributionToHitGroupIndex();
        h.geometry = q.CommittedGeometryIndex();
        h.primitive = q.CommittedPrimitiveIndex();
        h.kind = q.CommittedTriangleFrontFace() ? 254u : 255u;
    }
    return h;
}

// A walk entered with hit kind 0 (the four programs above).
ShadowRaysHit shadow_rays_trace(RaytracingAccelerationStructure scene, float3 origin, float tmin, float3 direction,
                                float tmax, ShadowRaysPass p, SamplerState s0)
{
    return shadow_rays_trace_at(scene, origin, tmin, direction, tmax, p, s0, 0u, 0.0f);
}
