// sun_shadow_rays.hlsli: one sun shadow ray, for every site of the eleven RTShadowTrace programs. Each site of theirs is
// the console's own walk written out again (its bytes are in the program's table of sites); the walks differ in the
// structure, the flags, the mask and the ray, which are the arguments here, and in nothing else.
//
// - The ray: [t min, t max) on the console, [max(t min, 0), t max] on the host. A ray that is not a line (a part of it
//   not finite, or no direction) or has no range left is a miss and is not traced: a card may hang on one.
// - Accept-first: an opaque triangle is committed by the query and ends it, one with a texture where sun_leaf_stops says so.
// - The stop: the walk counts its passes and leaves at 65535, the literal of the code; `count` goes to the program, which
//   takes a count past 65534 as shadowed. A pass here is a candidate, there a node: the host never stops a ray the
//   console would not have stopped.
// - Read after table_lists (t252), view_shifts (t253). SUN_LEAF_SHAPES: a program that also tests the leaf's own texture
//   (leaf_alpha.hlsli). SUN_SPLIT_SUMS: a program whose code multiplies and adds in two steps, not in one.
#ifndef SUN_SHADOW_RAYS_HLSLI
#define SUN_SHADOW_RAYS_HLSLI

#ifdef SUN_LEAF_SHAPES
#include "leaf_alpha.hlsli"
#endif

// The committed hit's fields the code after a site reads: those of the last site that hit something, as the console's
// registers hold them.
static uint rt_contribution;
static uint rt_geometry;
static uint rt_primitive;

struct SunRay
{
    bool hit;
    float t;
    float2 bary;
    bool front;
    uint count;
};

// A raw view of the tables: its heap slot and the bytes by which it begins before the console's.
struct SunView
{
    uint slot;
    uint shift;
};

SunView sun_view(uint at)
{
    const uint slot = table_lists.Load(min((at >> 5u) << 2u, 2147483584u));
    SunView v;
    v.slot = min(slot, 999999u);
    v.shift = view_shifts.Load(min(slot, 2097151u) * 4u);
    return v;
}

// `value` rounded to a half, ties to even, and widened again: the console compares the packed half.
float as_half(float value)
{
    const uint bits = asuint(value) & 2147483647u;
    const uint rounded = (bits + 4095u + ((bits >> 13u) & 1u)) & ~8191u;
    float size = asfloat(rounded >= 1199570944u ? 2139095040u : rounded);
    if (bits < 947912704u)
    {
        size = round(asfloat(bits) * 16777216.0f) / 16777216.0f; // a half's smallest step
    }
    return bits > 2139095040u ? value : (asuint(value) >> 31u) != 0u ? -size : size;
}

// The place of the hit, and the texture's place at it.
float3 sun_hit_place(float t, float3 origin, float3 direction)
{
#ifdef SUN_SPLIT_SUMS
    precise float3 at = direction * t + origin;
    return at;
#else
    return mad(t.xxx, direction, origin);
#endif
}

float sun_row(float4 row, float3 at)
{
#ifdef SUN_SPLIT_SUMS
    precise float sum = (row.x * at.x + row.y * at.y) + (row.z * at.z + row.w);
    return sum;
#else
    return mad(row.x, at.x, mad(row.y, at.y, mad(row.z, at.z, row.w)));
#endif
}

// Whether a candidate with a texture stops the sun: the materials' records (table +256), the instances (+32), the rows
// that turn a place into the texture's (+672).
bool sun_leaf_stops(SunView records, SunView instances, SunView rows, SamplerState s, float3 at, uint instance_id,
                    uint contribution, uint geometry, uint primitive, float2 bary)
{
    ByteAddressBuffer record_words = ResourceDescriptorHeap[records.slot];
    const uint record = (geometry + (contribution & 16383u)) * 116u + records.shift;
    const uint2 kind = record_words.Load2(record);
    if ((kind.y & 32u) == 0u)
    {
#ifdef SUN_LEAF_SHAPES
        return (kind.x & 7u) == 3u && leafAccept(record_words, record, kind, primitive, bary, s);
#else
        return (kind.x & 7u) == 3u;
#endif
    }
    ByteAddressBuffer instance_words = ResourceDescriptorHeap[instances.slot];
    const uint4 instance = instance_words.Load4(((instance_id >> 10u) & 8191u) * 68u + 48u + instances.shift);
    ByteAddressBuffer row_words = ResourceDescriptorHeap[rows.slot];
    const uint row = (((instance.w >> 16u) + (instance_id & 1023u)) << 5u) + rows.shift;
    const float2 uv = float2(sun_row(asfloat(row_words.Load4(row)), at), sun_row(asfloat(row_words.Load4(row + 16u)), at));
    Texture2D<float4> tex = ResourceDescriptorHeap[NonUniformResourceIndex(min(instance.x & 134217727u, 606782u))];
    return as_half(tex.SampleLevel(s, uv, 0.0f).y) >= asfloat(record_words.Load(record + 84u));
}

SunRay sun_ray(RaytracingAccelerationStructure scene, uint flags, uint mask, float3 origin, float tmin, float3 direction,
               float tmax, uint tables, SamplerState s)
{
    SunRay ray = { false, 0.0f, 0.0f.xx, false, 0u };
    const float from = max(tmin, 0.0f);
    if (!(from < tmax) || isnan(tmin) || !all(isfinite(origin)) || !all(isfinite(direction)) || all(direction == 0.0f))
    {
        return ray;
    }
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    const RayDesc desc = { origin, from, direction, tmax };
    q.TraceRayInline(scene, flags, mask, desc);
    SunView records = { 0u, 0u };
    SunView instances = { 0u, 0u };
    SunView rows = { 0u, 0u };
    while (q.Proceed())
    {
        if (ray.count > 65534u)
        {
            q.Abort();
            break;
        }
        if (ray.count == 0u)
        {
            // The ray's first leaf: the views it and the ones after it are read through.
            records = sun_view(tables + 256u);
            instances = sun_view(tables + 32u);
            rows = sun_view(tables + 672u);
        }
        ray.count += 1u;
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
        {
            const float3 at = sun_hit_place(q.CandidateTriangleRayT(), origin, direction);
            if (sun_leaf_stops(records, instances, rows, s, at, q.CandidateInstanceID(), q.CandidateInstanceContributionToHitGroupIndex(),
                               q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics()))
            {
                q.CommitNonOpaqueTriangleHit();
                break;
            }
        }
    }
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        ray.hit = true;
        ray.t = q.CommittedRayT();
        ray.bary = q.CommittedTriangleBarycentrics();
        ray.front = q.CommittedTriangleFrontFace();
        rt_contribution = q.CommittedInstanceContributionToHitGroupIndex();
        rt_geometry = q.CommittedGeometryIndex();
        rt_primitive = q.CommittedPrimitiveIndex();
    }
    return ray;
}

#endif
