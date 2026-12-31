// Trees and other instances of a batch, 64 a group. Each is placed and faded by its distance, left out if it lies
// outside the view (a sphere and cone, the planes, the depth pyramid; for the sun's shadow also the space its shadow
// sweeps, and each cascade), and gets its detail step. What is left goes into the lists the mesh draws read: a count a
// draw, the instance's packed word, and a work item for each group of meshlets.
//
// An instance can go into three lists: its step's, the flat picture's (step 4), and the next step's while the two fade
// into each other; for the sun's shadow into each of them once a cascade. A thread walks over the entries of its own
// lists one by one, and the 32 threads of a wave reserve the room for their work items together, whatever lists they
// are at. The order of the items is open; those of one entry lie side by side.
cbuffer UserData : register(b0, space0) { uint4 ud[3]; };   // ud[1].x table A, ud[1].y table B, ud[1].z added to the instance, ud[2].y the first group

ByteAddressBuffer t_tables  : register(t252, space1);   // the tables' lists of view slots
ByteAddressBuffer t_shifts  : register(t253, space1);   // per slot, the raw view's shift
ByteAddressBuffer t_strides : register(t255, space1);   // per slot, the bytes an element

static const uint VIEW_TITLE_LIMIT = 606782u;
static const uint HEAP_VIEW_SLOT   = 606783u;
static const uint NULL_VIEW_SLOT   = 999999u;
static const uint SHIFT_MAX_SLOT   = 2097151u;
static const uint RAW_MAX_OFFSET   = 2147483584u;
static const float LARGEST         = asfloat(0x7f7fffffu);
static const uint NONE             = 0xffffffffu;
static const uint FLAT_PICTURE     = 4u;       // the last step
static const uint NO_STEP          = 999u;
static const uint COARSEST         = 0xf00u;   // the feedback's first value

// The view's flags.
static const uint VIEW_CASCADES    = 2u;       // the sun's shadow
static const uint VIEW_SPHERE      = 4u;
static const uint VIEW_NO_FADE     = 8u;
static const uint VIEW_NO_MATERIAL = 16u;
static const uint VIEW_PYRAMID     = 32u;
static const uint VIEW_REVERSED    = 64u;
static const uint VIEW_SWEEP       = 128u;
static const uint VIEW_KEEP_HIDDEN = 256u;

struct View { uint slot, base; };

uint raw_off(uint base, uint off)
{
    const uint sum = base + off;
    return min(sum < base ? off : sum, RAW_MAX_OFFSET);
}

// A buffer of a table: its slot, and where the title's view begins in it. A constant view begins at byte 0.
View open_view(uint table, uint byte_off, bool constants)
{
    const uint w = t_tables.Load(((table + byte_off) >> 5u) << 2u);
    const bool in_heap = (w >> 31u) != 0u;
    View v;
    v.slot = min(in_heap ? HEAP_VIEW_SLOT : w, NULL_VIEW_SLOT);
    v.base = select(in_heap, w << 4u, select(constants, 0u, t_shifts.Load(min(w, SHIFT_MAX_SLOT) << 2u)));
    return v;
}
View raw_view(uint table, uint byte_off) { return open_view(table, byte_off, false); }

uint  word1(View v, uint off) { ByteAddressBuffer b = ResourceDescriptorHeap[v.slot]; return b.Load(raw_off(v.base, off)); }
uint2 word2(View v, uint off) { ByteAddressBuffer b = ResourceDescriptorHeap[v.slot]; return b.Load2(raw_off(v.base, off)); }
uint3 word3(View v, uint off) { ByteAddressBuffer b = ResourceDescriptorHeap[v.slot]; return b.Load3(raw_off(v.base, off)); }
uint4 word4(View v, uint off) { ByteAddressBuffer b = ResourceDescriptorHeap[v.slot]; return b.Load4(raw_off(v.base, off)); }

// The console's multiply: 0 times anything is 0.
float  mull(float a, float b)    { return a == 0.0f || b == 0.0f ? 0.0f : a * b; }
float2 mull2(float2 a, float2 b) { return select(or(a == 0.0f, b == 0.0f), 0.0f, a * b); }
float3 mull3(float3 a, float3 b) { return select(or(a == 0.0f, b == 0.0f), 0.0f, a * b); }

// Dot products, summed in the console's order: y or x first.
float dot_yxz(float3 a, float3 b) { return mad(a.z, b.z, mad(a.x, b.x, mull(a.y, b.y))); }
float dot_xyz(float3 a, float3 b) { return mad(a.z, b.z, mad(a.y, b.y, mull(a.x, b.x))); }
float height_over(float4 plane, float3 v) { return mad(plane.x, v.x, mad(plane.y, v.y, mad(plane.z, v.z, plane.w))); }

// What all threads of the group share.
static View scene, camera, materials;
static uint view_at, shadow_at, model_at;   // the records of the view, of its shadow and of the model, in the scene
static uint view_flags, test_flags, planes, more_planes;
static float plane_sign, view_scale;
static float3 eye;
static float2 material;                     // -1 where the view has none

// An instance in the world: its sphere, its box, the ball around the box.
struct Placed
{
    float3 origin, centre;
    float radius;
    float3 box, half_;     // the box's middle from the origin, its half size
    float ball;
    float3 near_, seen;    // the sphere's centre from the camera, before the turn and after it
};

// A ball on the screen: the box it covers and its least depth.
struct Footprint { float2 lo, size; float depth; };

Footprint project_ball(float4 m0, float4 m1, float4 m2, float4 m3, float3 p, float r, bool ortho, bool reversed)
{
    Footprint f;
    const float iw = 1.0f / (m3.w + mad(m2.w, p.z, mad(m1.w, p.y, mull(m0.w, p.x))));
    const float2 middle = mull2(m3.xy + mad(m2.xy, p.zz, mad(m1.xy, p.yy, mull2(m0.xy, p.xx))), iw.xx);
    const float kz = reversed ? -1.0f - m2.z : m2.z;
    f.depth = reversed ? -m3.z : m3.z;
    float2 corner;
    if (ortho)
    {
        f.size = float2(mad(m0.x, r, m0.w), mad(m1.y, r, m1.w));
        corner = mad(f.size, -0.5f, 0.5f);
        f.depth = mad(m0.z, p.x, mad(m1.z, p.y, mad(p.z + r, kz, f.depth)));
    }
    else
    {
        const float k = 1.0f / m1.y;
        const float across = mull(m0.x, k);
        const float3 front = mad(-mull3(p, r.xxx), rsqrt(dot_xyz(p, p)), p);
        f.size.y = mull(r, 1.0f / mull(p.z, -k));
        f.size.x = mull(f.size.y, across);
        corner = mad(float2(-mull(0.5f, across), -0.5f), f.size.yy, 0.5f);
        f.depth = mad(m0.z, front.x, mad(m1.z, front.y, mad(front.z, kz, f.depth)));
    }
    f.lo = corner + float2(0.5f, -0.5f) * middle;
    return f;
}

// The farthest depth a pyramid holds under a box, from the level where the box is no more than a texel wide.
float farthest_under(uint pyramid_id, float2 lo, float2 hi, float2 size)
{
    Texture2D<float> pyramid = ResourceDescriptorHeap[min(pyramid_id & 0x7ffffffu, VIEW_TITLE_LIMIT)];
    uint2 dims;
    uint levels, unused;
    pyramid.GetDimensions(0u, dims.x, dims.y, levels);
    const float2 covered = mull2(float2(dims), size);
    const uint level = uint(min(float(uint(ceil(log2(max(covered.x, covered.y))))), float(levels) - 1.0f));
    pyramid.GetDimensions(level, dims.x, dims.y, unused);
    const float2 last = float2(dims) - 1.0f;
    const uint2 a = uint2(min(max(mull2(float2(dims), lo), 0.0f), last));
    const uint2 b = uint2(min(max(mull2(float2(dims), hi), 0.0f), last));
    return min(min(pyramid.Load(int3(a.x, a.y, level)), pyramid.Load(int3(b.x, a.y, level))),
               min(pyramid.Load(int3(a.x, b.y, level)), pyramid.Load(int3(b.x, b.y, level))));
}

// Whether something at a depth lies before what the pyramid holds under a box. The second pyramid is the camera's
// picture, whose depth runs as the camera's constants say; the first holds one over the depth.
bool before_pyramid(uint2 pyramids, float depth, float scale, float2 lo, float2 hi, float2 size)
{
    float d = 1.0f / mull(scale, max(1e-5f, depth));
    [branch] if (pyramids.y != 0u)
    {
        const float3 k = asfloat(word3(raw_view(ud[1].x, 0x200u), 8u));
        const float z = mad(k.z, -d, k.x);
        d = mull(z, 1.0f / (z - k.y));
    }
    return d >= farthest_under(pyramids.y != 0u ? pyramids.y : pyramids.x, lo, hi, size);
}

// 1 on the cone's axis, 0 or less outside it. `v` from the tip.
float cone_weight(float3 v, float3 axis, float4 shape)
{
    const float along = dot_yxz(axis, v);
    v = mad(-along, axis, v);
    const float t = saturate(mull(max(0.0f, along - shape.y), shape.x));
    const float wide = mad(mull(t * t, shape.z - shape.w), mad(-2.0f, t, 3.0f), shape.w);
    const float s = saturate(mull(wide, sqrt(dot_yxz(v, v))));
    return mad(-(s * s), mad(s, -2.0f, 3.0f), 1.0f);
}

// Whether the instance reaches into the view's sphere, and into the cone in it.
bool in_sphere(Placed p)
{
    const float4 sphere = asfloat(word4(scene, view_at + 0x1e8u));
    if (sphere.w <= 0.0f) return true;
    const float3 d = p.centre - sphere.xyz;
    bool inside = !(sqrt(dot_yxz(d, d)) > sphere.w + p.radius);
    [branch] if (inside && (test_flags & 0x8000u) != 0u)
    {
        const float3 gap = max(0.0f, abs((-p.origin - p.box) + sphere.xyz) - p.half_);
        const float gap2 = dot_yxz(gap, gap);
        inside = gap2 <= mull(sphere.w, sphere.w);
        const float split = asfloat(word1(scene, view_at + 0x3c8u));
        if (!(split >= 1.0f))
        {
            const float r = mull(sphere.w, split);
            inside = inside && ((view_flags & 0x200u) == 0u) != (gap2 > mull(r, r));
        }
    }
    const float4 shape = asfloat(word4(scene, view_at + 0x3b8u));
    [branch] if (inside && asuint(shape.x) != 0u)
    {
        // The point of the instance's sphere nearest to the axis, then that point a radius on and a radius back.
        const float3 axis = asfloat(word3(scene, view_at + 0x3acu));
        float3 v = p.origin - sphere.xyz;
        v = mad(-dot_yxz(axis, v), axis, v);
        const float v2 = dot_yxz(v, v);
        const float3 at = mad(min(sqrt(v2), p.radius), -mull3(rsqrt(v2).xxx, v), p.origin);
        inside = !(0.0f >= cone_weight(at - sphere.xyz, axis, shape));
        if (!inside) inside = !(0.0f >= cone_weight(mad(p.radius, axis, -sphere.xyz) + at, axis, shape));
        if (!inside) inside = 0.0f < cone_weight((at - mull3(axis, p.radius.xxx)) - sphere.xyz, axis, shape);
    }
    return inside;
}

// The view's planes have their inside at 0 and above, the further ones, six a cascade, at 0 and below.
float4 view_plane(uint i)
{
    const float4 plane = asfloat(word4(scene, view_at + 8u + i * 16u));
    return float4(mull3(plane.xyz, plane_sign.xxx), plane.w);
}
float4 further_plane(uint cascade, uint i) { return asfloat(word4(scene, view_at + 0x188u + cascade * 0x78u + i * 16u)); }
float above(float4 plane, float3 v, float sign_)
{
    return mad(plane.z, v.z, mad(plane.w, sign_, mad(plane.x, v.x, mull(plane.y, v.y))));
}

bool box_in_planes(Placed p)
{
    const float3 lo = (p.box - p.half_) + p.origin, hi = (p.box + p.origin) + p.half_;
    bool inside = true;
    uint i;
    for (i = 0u; i != planes && inside; ++i)
    {
        const float4 plane = view_plane(i);
        inside = 0.0f <= above(plane, select(plane.xyz < 0.0f, lo, hi), plane_sign);
    }
    if ((view_flags & VIEW_SPHERE) != 0u)
        for (i = 0u; i != more_planes && inside; ++i)
        {
            const float4 plane = further_plane(i / 6u, i % 6u);
            const float3 v = select(plane.xyz > 0.0f, lo, hi);
            inside = 0.0f <= mad(-plane.x, v.x, -mull(plane.y, v.y)) + mad(-plane.z, v.z, -plane.w);
        }
    return inside;
}

bool sphere_in_planes(Placed p)
{
    bool inside = true;
    uint i;
    for (i = 0u; i != planes && inside; ++i) inside = -p.radius <= above(view_plane(i), p.centre, plane_sign);
    if ((view_flags & VIEW_SPHERE) != 0u)
        for (i = 0u; i != more_planes && inside; ++i)
            inside = height_over(further_plane(i / 6u, i % 6u), p.centre) <= p.radius;
    return inside;
}

// Whether the camera can see the shadow the instance throws along the sun's rays: the piece of the ray inside the
// camera's planes, tried in four parts against the depth pyramid.
bool shadow_seen(Placed p, uint options)
{
    const float3 sun = asfloat(word3(camera, 0xa0u));
    const float3 along = mull3(sun, -rsqrt(dot_yxz(sun, sun)).xxx);
    const uint2 head = word2(scene, shadow_at);
    const float sign_ = asfloat(head.x);
    float first = -LARGEST, last = LARGEST;
    [unroll] for (uint pass = 0u; pass < 2u; ++pass)
        for (uint i = 0u; i != head.y; ++i)
        {
            const float4 plane = asfloat(word4(scene, shadow_at + 8u + i * 16u));
            const float4 n = float4(mull3(plane.xyz, sign_.xxx), plane.w);
            const float slope = dot_yxz(n.xyz, along);
            const float d = above(n, p.centre, sign_) + p.ball;
            const float t = mull(-d, 1.0f / slope);
            if (pass == 0u && 0.0f < slope && 0.0f > d) first = max(first, t);
            if (pass == 1u && 0.0f > slope && 0.0f < d && !(t < first)) last = min(last, t);
        }
    if (!(LARGEST > last && first < last && 0.0f < last)) return false;

    const float3 from = 0.0f < first ? mad(first, along, p.centre) : p.centre;
    const float3 place = asfloat(word3(scene, shadow_at + 0x108u));
    const float4 turn0 = asfloat(word4(scene, shadow_at + 0x120u)), turn1 = asfloat(word4(scene, shadow_at + 0x130u));
    const float3 x = turn0.xyz, y = float3(turn0.w, turn1.xy), z = float3(turn1.zw, asfloat(word1(scene, shadow_at + 0x140u)));
    const float3 from_place = from - place, to_place = (p.centre - place) + mull3(last.xxx, along);
    const float3 a = mad(z, from_place.z, mad(y, from_place.y, mull3(x, from_place.xxx)));
    const float3 b = mad(z, to_place.z, mad(y, to_place.y, mull3(x, to_place.xxx)));
    if (0.0f < a.z || 0.0f < b.z) return true;
    float3 v = place - from;
    v = mad(-min(max(dot_yxz(v, along), 0.0f), last), along, v);
    if (!(dot_yxz(v, v) > mull(p.ball, p.ball))) return true;
    if (!(sqrt(dot_xyz(a, a)) >= p.ball) || !(sqrt(dot_xyz(b, b)) >= p.ball)) return true;
    const uint2 pyramids = word2(scene, shadow_at + 0x39cu);
    if ((pyramids.x | pyramids.y) == 0u) return true;

    const float scale = asfloat(word1(scene, shadow_at + 0x118u));
    const bool ortho = scale == 1.0f, reversed = (options & 64u) != 0u;
    const float4 m0 = asfloat(word4(scene, shadow_at + 0x144u)), m1 = asfloat(word4(scene, shadow_at + 0x154u));
    const float4 m2 = asfloat(word4(scene, shadow_at + 0x164u)), m3 = asfloat(word4(scene, shadow_at + 0x174u));
    const Footprint fa = project_ball(m0, m1, m2, m3, a, p.ball, ortho, reversed);
    const Footprint fb = project_ball(m0, m1, m2, m3, b, p.ball, ortho, reversed);
    const float2 lo_step = fb.lo - fa.lo, size_step = fb.size - fa.size;
    // Straight with an even projection, else one over the depth runs straight.
    const float depth0 = ortho ? fa.depth : 1.0f / fa.depth;
    const float depth_step = ortho ? fb.depth - fa.depth : 1.0f / fb.depth - depth0;
    bool seen = false;
    for (uint part = 0u; part < 4u && !seen; ++part)
    {
        const float2 t = 0.25f * float2(part, part + 1u);
        float2 depth = mad(t, depth_step, depth0);
        if (!ortho) depth = 1.0f / depth;
        const float2 lo0 = mad(t.x, lo_step, fa.lo), lo1 = mad(t.y, lo_step, fa.lo);
        const float2 hi0 = mad(t.x, size_step, fa.size) + lo0, hi1 = mad(t.y, size_step, fa.size) + lo1;
        const float2 lo = min(lo0, lo1), hi = max(hi0, hi1);
        seen = before_pyramid(pyramids, reversed ? min(depth.x, depth.y) : max(depth.x, depth.y), scale, lo, hi, hi - lo);
    }
    return seen;
}

// The angle of a slope, in degrees.
float angle_of(float slope)
{
    const bool steep = !(abs(slope) <= 1.0f);
    const float t = steep ? 1.0f / abs(slope) : abs(slope), t2 = t * t;
    float c = mad(t2, asfloat(0x3caaae5fu), asfloat(0xbdae5a36u));
    c = mad(c, t2, asfloat(0x3e3876e2u));
    c = mad(c, t2, asfloat(0xbea91d04u));
    c = mad(c, t2, asfloat(0x3f7ff738u));
    const float angle = steep ? mad(-t, c, asfloat(0x3fc90fdbu)) : t * c;
    return asfloat(0x42652ee0u) * (!(0.0f <= slope) ? -angle : angle);
}

// The cascades the instance throws a shadow in, a bit each. `hidden_last`: it is outside the view and stays in the
// last cascade alone, if it stands more than 10 degrees high.
uint in_cascades(Placed p, bool keep_hidden, bool hidden_last)
{
    const uint count = min(word1(scene, view_at + 0x184u), 4u);
    const float4 row0 = asfloat(word4(scene, view_at + 0x120u)), row1 = asfloat(word4(scene, view_at + 0x130u));
    const float3 right = row0.xyz, up = float3(row0.w, row1.xy);
    const float3 depth_axis = float3(row1.zw, asfloat(word1(scene, view_at + 0x140u)));
    const float2 size = float2(dot_xyz(abs(right), p.half_), dot_xyz(abs(up), p.half_));
    const float3 middle = p.box + p.origin;
    const float2 at = float2(dot_xyz(right, middle), dot_xyz(up, middle));
    const float depth = dot_xyz(depth_axis, middle), thick = -dot_xyz(abs(depth_axis), p.half_);
    uint touched = 0u, whole = 0u;
    uint i;
    for (i = 0u; i < count; ++i)
    {
        const uint cascade = view_at + 0x1e8u + i * 0x78u;
        const float4 bounds = asfloat(word4(scene, cascade));
        const float2 gap = abs(bounds.xy - at) - bounds.w;
        if (all(size >= gap)) touched |= 1u << i;
        bool in_whole = all(-size >= gap);
        [branch] if (in_whole && (test_flags & 8u) != 0u)
        {
            const float2 range = asfloat(word2(scene, cascade + 16u));   // half the depth, the middle
            in_whole = abs(range.y - depth) - range.x <= thick;
        }
        if (in_whole) whole |= 1u << i;
    }
    if ((test_flags & 4u) != 0u)
    {
        // Not again in a cascade if one before holds all of it.
        if ((whole & 1u) != 0u) touched &= ~2u;
        if ((whole & 3u) != 0u) touched &= ~4u;
        if ((whole & 7u) != 0u && !keep_hidden) touched &= ~8u;
    }
    if (hidden_last && (touched & 8u) != 0u)
    {
        const float d2 = mad(p.near_.y, p.near_.y, mad(p.near_.x, p.near_.x, mull(p.near_.z, p.near_.z)));
        float high = angle_of(mull(p.radius, rsqrt(d2)));
        if (sqrt(d2) == 0.0f) high = 0.0f > p.radius ? -90.0f : 0.0f <= p.radius ? 90.0f : high;
        if (!(10.0f < high)) touched &= ~8u;
    }
    if ((test_flags & 2u) != 0u)
    {
        const float2 least = asfloat(word2(scene, view_at + 0x3a4u));
        const float area = mull(size.y, size.x);
        if (!(least.x < area)) touched &= ~4u;
        if (!(least.y < area)) touched &= ~8u;
    }
    if ((test_flags & 16u) != 0u)
    {
        const uint sides = ((test_flags >> 4u) & 2u) ^ 6u;
        for (i = 0u; i < 4u; ++i)
            for (uint j = 0u; j < sides && (touched & (1u << i)) != 0u; ++j)
                if (!(-p.radius <= height_over(further_plane(i, j), p.centre))) touched &= ~(1u << i);
    }
    return touched;
}

// 1 less a product, held to 0 to 1.
float one_less(float a, float b) { return saturate(a == 0.0f || b == 0.0f ? 1.0f : mad(-a, b, 1.0f)); }

// Whether the batch's list of marks has the instance.
bool is_marked(uint marks_at, uint index)
{
    return marks_at != NONE && (word1(scene, marks_at + ((index >> 3u) & 0x1ffffffcu)) & (1u << (index & 31u))) != 0u;
}

// The instance's size by its distance: it shrinks to nothing over the last stretch, and a marked one grows over a
// stretch of its own.
float size_by_distance(float away, float inv_scale, bool no_material, bool marked, uint own)
{
    if ((view_flags & VIEW_NO_FADE) != 0u) return 1.0f;
    const float4 ends = asfloat(word4(scene, model_at + 0x58u));
    const float shrinks_at = min(ends.x, ends.y + -1e-7f);
    const float inv = 1.0f / (ends.y - shrinks_at);
    if (!no_material) return saturate(mad(-mad(away, 1.0f / max(1.0f, inv_scale), -shrinks_at), inv, 1.0f));
    if (marked)
    {
        const float at = f16tof32(own);
        const float begin = mad(at, ends.w, 0.0f), end = max(mad(at, ends.w, ends.z), mad(at, ends.w, 1e-7f));
        if (!(away > end)) return saturate(mull(away - begin, 1.0f / (end - begin)));
    }
    return away >= shrinks_at ? saturate(mad(-(away - shrinks_at), inv, 1.0f)) : 1.0f;
}

uint pick(uint3 v, uint i) { return i == 0u ? v.x : i == 1u ? v.y : v.z; }

[WaveSize(32)]
[numthreads(64, 1, 1)]
void main(uint3 group_id : SV_GroupID, uint thread : SV_GroupIndex)
{
    const uint table_a = ud[1].x, table_b = ud[1].y;
    const uint group = group_id.x + ud[2].y;
    scene = raw_view(table_a, 0xac0u);
    const uint batch_at = word1(raw_view(table_b, 0u), group << 2u);
    const uint4 batch = word4(scene, batch_at + 52u);   // the marks, the object, the first instance, how many
    const uint first_index = ud[1].z + (group << 6u) - batch.z;
    const uint index = first_index + thread;
    const bool exists = index < batch.w;
    if (!WaveActiveAnyTrue(exists)) return;

    const uint3 records = word3(scene, batch_at);
    const uint3 source_words = word3(scene, batch_at + 36u);   // the counters, the instances' view, or their place in the scene
    view_at = records.x;
    shadow_at = records.y;
    model_at = records.z;
    const uint4 view_words = word4(scene, view_at + 0x108u);
    eye = asfloat(view_words.xyz);
    view_flags = view_words.w;
    const uint2 test_words = word2(scene, view_at + 0x374u);
    more_planes = test_words.x;
    test_flags = test_words.y;
    const uint2 view_head = word2(scene, view_at);
    plane_sign = asfloat(view_head.x);
    planes = view_head.y;
    const float2 scale_words = asfloat(word2(scene, view_at + 0x118u));   // 1: the view has no perspective; more depth
    view_scale = scale_words.x;
    camera = open_view(table_b, 0xa0u, true);
    materials = raw_view(table_a, 0x320u);
    const bool has_material = (view_flags & VIEW_NO_MATERIAL) == 0u;
    const uint material_at = (word1(raw_view(table_a, 0xb20u), batch.y * 48u + 36u) & 0xffffu) * 0x4cu;
    material = -1.0f;
    if (has_material)
    {
        material = asfloat(word2(materials, material_at + 52u));
        material.x = mull(material.x, asfloat(word1(scene, view_at + 0x368u)));
    }
    const bool no_material = 0.0f >= material.x;
    const bool cascades = (view_flags & VIEW_CASCADES) != 0u;

    uint wanted = 0u, finest = COARSEST;                        // the feedback to the texture streaming
    uint3 steps = NO_STEP, words = 0u;                          // the lists of this thread, and its word in each
    uint shadowed = 1u;                                         // the cascades, a bit each

    [branch] if (exists)
    {
        // The instance's record: three rows, two scales, and its own half.
        float4 r0 = 0.0f, r1 = 0.0f, r2 = 0.0f;
        uint4 tail = 0u;
        [branch] if (source_words.y != 0u || source_words.z != NONE)
        {
            const uint own_slot = min(source_words.y & 0x7ffffffu, VIEW_TITLE_LIMIT);
            View source = scene;
            uint at = source_words.z + (index << 6u);
            if (source_words.y != 0u)
            {
                source.slot = own_slot;
                source.base = t_shifts.Load(own_slot << 2u);
                at = index * t_strides.Load(own_slot << 2u);
            }
            r0 = asfloat(word4(source, at));
            r1 = asfloat(word4(source, at + 16u));
            r2 = asfloat(word4(source, at + 32u));
            tail = word4(source, at + 48u);
        }
        const float inv_scale = 1.0f / min(asfloat(tail.x), asfloat(tail.z));

        const float4 sphere = asfloat(word4(scene, model_at + 8u));
        const float3 box_lo = asfloat(word3(scene, model_at + 24u)), box_hi = asfloat(word3(scene, model_at + 36u));
        const float3 middle = (box_hi + box_lo) * 0.5f, reach = (box_hi - box_lo) * 0.5f;
        Placed p;
        p.origin = float3(r0.w, r1.w, r2.w);
        p.centre = mad(sphere.z, r2.xyz, mad(sphere.y, r1.xyz, mull3(sphere.xxx, r0.xyz))) + p.origin;
        p.radius = mull(sphere.w, inv_scale);
        p.box = mad(middle.z, r2.xyz, mad(middle.y, r1.xyz, mull3(middle.xxx, r0.xyz)));
        p.half_ = mad(reach.z, abs(r2.xyz), mad(reach.y, abs(r1.xyz), mull3(reach.xxx, abs(r0.xyz))));
        const float3 whole = p.half_ + p.half_;
        p.ball = sqrt(dot_xyz(whole, whole)) * 0.5f;

        // From the camera, whose place is a cell of 32 units and the rest.
        const uint4 cell = word4(camera, 0xd0u);
        const float2 cells = trunc(0.03125f * p.centre.xy);
        const float2 cells_off = cells - float2(int2(cell.w << 16u, cell.w) >> 16);
        p.near_ = float3(mad(32.0f, cells_off, mad(-32.0f, cells, p.centre.xy - asfloat(cell.xy))), p.centre.z - asfloat(cell.z));
        p.seen = asfloat(word3(camera, 48u)) + mad(asfloat(word3(camera, 32u)), p.near_.z,
                 mad(asfloat(word3(camera, 16u)), p.near_.y, mull3(asfloat(word3(camera, 0u)), p.near_.xxx)));

        const float3 to_eye = eye - p.origin;
        const float away = sqrt(dot_xyz(to_eye, to_eye));
        const bool marked = is_marked(batch.x, index);
        const float size = size_by_distance(away, inv_scale, no_material, marked, tail.w);

        bool visible = true;
        const bool by_sphere = (view_flags & VIEW_SPHERE) != 0u;
        [branch] if (by_sphere) visible = in_sphere(p);
        [branch] if (visible && (test_flags & (by_sphere ? 0x80u : 0x100u)) != 0u) visible = box_in_planes(p);
        [branch] if (visible) visible = sphere_in_planes(p);
        const bool in_view = visible;

        bool unhidden = true;
        [branch] if (in_view && (view_flags & VIEW_PYRAMID) != 0u)
        {
            [branch] if (sqrt(dot_xyz(p.seen, p.seen)) >= p.ball)
            {
                const float4 m0 = asfloat(word4(camera, 0x40u)), m1 = asfloat(word4(camera, 0x50u));
                const float4 m2 = asfloat(word4(camera, 0x60u)), m3 = asfloat(word4(camera, 0x70u));
                const bool ortho = view_scale == 1.0f, reversed = (view_flags & VIEW_REVERSED) != 0u;
                Footprint f = project_ball(m0, m1, m2, m3, p.seen, p.ball, ortho, reversed);
                [branch] if (ortho)
                {
                    [branch] if ((view_flags & 0x402u) == 0x402u)
                    {
                        const float3 v = mad(asfloat(word3(camera, 0xa0u)), p.ball, p.centre);
                        f.depth = height_over(asfloat(uint4(word1(camera, 0x168u), word1(camera, 0x178u),
                                                            word1(camera, 0x188u), word1(camera, 0x198u))), v);
                    }
                    f.depth = mad(scale_words.y, reversed ? -1.0f - m2.z : m2.z, f.depth);
                }
                unhidden = before_pyramid(word2(scene, view_at + 0x39cu), f.depth, view_scale, f.lo, f.size + f.lo, f.size);
            }
            if ((test_flags & 1u) != 0u) unhidden = !unhidden;
            if (!cascades || (view_flags & VIEW_KEEP_HIDDEN) == 0u) visible = unhidden;
        }

        // The sun's shadow: the shadow has to be seen too, and a cascade has to hold the instance.
        [branch] if (cascades)
        {
            [branch] if (visible && (view_flags & VIEW_SWEEP) != 0u)
            {
                const uint options = word1(scene, shadow_at + 0x114u);
                if (int(options) > -1) visible = shadow_seen(p, options);
            }
            const bool keep_hidden = ((view_flags >> 8u) & (test_flags >> 16u) & 1u) != 0u;
            shadowed = 0u;
            [branch] if (visible || (keep_hidden && !in_view)) shadowed = in_cascades(p, keep_hidden, keep_hidden && !in_view);
            if (!visible || !unhidden) shadowed &= 8u;
            visible = shadowed != 0u;
        }

        [branch] if (visible && 0.0f < inv_scale && 0.0f < size)
        {
            // The detail step by the distance, and how far it is into the stretch where it fades into the next one.
            const float4 step_ends = asfloat(word4(scene, model_at + 0x48u));
            const uint last_step = step_ends.w >= 0.0f ? 3u : !(step_ends.z < 0.0f) ? 2u : step_ends.y >= 0.0f ? 1u : 0u;
            uint step_ = last_step;
            float fade = -1.0f;
            if (!(step_ends.y < 0.0f) && last_step != 0u)
            {
                const float3 widths = asfloat(word3(scene, model_at + 48u));
                bool found = false;
                [unroll] for (uint i = 0u; i < 3u; ++i)
                    if (!found && i < last_step && step_ends[i] >= 0.0f && step_ends[i] > away)
                    {
                        found = true;
                        step_ = i;
                        const float left = step_ends[i] - away;
                        fade = left < widths[i] ? mull(left, 1.0f / widths[i]) : -1.0f;
                    }
            }
            const uint3 ends = word3(scene, model_at + 60u);
            if ((ends.z & 1u) != 0u && -1.0f < fade)
            {
                if (0.5f > fade && last_step > step_) ++step_;
                fade = -1.0f;
            }
            if (0.0f <= fade && asfloat(0x3b808081u) > fade)   // under 1 / 255
            {
                if (last_step > step_) ++step_;
                fade = -1.0f;
            }
            const bool crossing = 0.0f <= fade && last_step > step_;
            if (!crossing) fade = 1.0f;

            // How much of it is the flat picture, and the feedback: which pictures are wanted, and the smallest detail.
            float flat_ = 0.0f;
            [branch] if (!no_material)
            {
                const float2 starts = asfloat(word2(scene, model_at));
                const float far_end = asfloat(cascades ? ends.y : ends.x), inv_far = 1.0f / far_end;
                const float stretch = max(1.0f, mull(asfloat(word1(scene, view_at + 0x36cu)), inv_scale));
                const float width = material.x - far_end;
                if (batch.x != NONE && !marked) flat_ = one_less((far_end + away) - material.y, inv_far);
                else
                {
                    const float past = max(0.0f, away - starts.x);
                    flat_ = mull(one_less((far_end + past) - material.y, inv_far),
                                 saturate(mull(mad(stretch, -width, past), inv_far)));
                }
                const float past = max(0.0f, (-starts.x - starts.y) + away);
                const float soon = mull(one_less((far_end + past) - material.y, inv_far),
                                        saturate(mull(mad(stretch, -width, past), inv_far)));
                wanted = 0.0f < flat_ ? 23u : 0.0f < soon ? 7u : 3u;
                [branch] if (0.0f < flat_)
                {
                    const float texels = mull(float(word1(materials, material_at + 0x44u)),
                                              1.0f / asfloat(word1(raw_view(table_a, 0x120u), 8u)));
                    const float per_unit = mull(mull(1.0f / asfloat(word1(camera, 0x54u)), past + past), 1.0f / (p.radius + p.radius));
                    finest = min(COARSEST, uint(256.0f * max(0.0f, log2(mull(texels, per_unit)))));
                }
            }

            // The packed words: the size, how much of the step shows, the instance.
            const uint size_word = (uint(255.0f * size) << 24u) | (index & 0xffffu);
            const float solid = saturate(1.0f - flat_);
            const float share = mull(mull(solid, saturate(fade + fade)), saturate((0.0f < material.x ? 1.0f : 2.0f) * size));
            if (0.03125f < mull(share, size)) steps.x = step_;
            words.x = size_word | (uint(255.0f * share) << 16u);
            if (0.0f < flat_) steps.y = FLAT_PICTURE;
            words.y = size_word | (uint(255.0f * mull(flat_, size)) << 16u);
            const float next_share = mull(mull(saturate((1.0f - fade) * 2.0f), size), solid);
            if (crossing && 0.03125f < mull(next_share, size)) steps.z = step_ + 1u;
            words.z = size_word | (uint(255.0f * next_share) << 16u);
        }
    }

    [branch] if (WaveActiveAnyTrue(any(steps != NO_STEP)))
    {
        const uint first_draw = word1(scene, model_at + 0x68u);
        const uint cascade_draws = word1(scene, model_at + 0x80u);   // from a cascade's draws to the next one's
        const uint number = word1(scene, model_at + 0x88u);
        const uint4 meshes = word4(scene, batch_at + 0x44u);         // two words for the items; the meshes' records, how many
        const uint indirect_at = word1(scene, batch_at + 0x58u);
        const View args = raw_view(table_a, 0x1720u);
        const View item_count = raw_view(table_b, 0x20u), items = raw_view(table_b, 0x40u), sizes = raw_view(table_b, 0x60u);
        RWByteAddressBuffer u_args = ResourceDescriptorHeap[args.slot];
        RWByteAddressBuffer u_item_count = ResourceDescriptorHeap[item_count.slot];
        RWByteAddressBuffer u_items = ResourceDescriptorHeap[items.slot];
        RWByteAddressBuffer u_sizes = ResourceDescriptorHeap[sizes.slot];

        const uint short_index = index & 0xffffu;
        const uint instance_word = int(meshes.x) > -1 ? ((short_index << 6u) + meshes.y) >> 4u : short_index;
        const uint source_word = ((meshes.x >> 10u) & 0x200000u) | (meshes.x & 0x7fffffffu);
        // A round is a list in a cascade.
        const uint rounds = cascades ? 12u : 3u, cascade_bits = cascades ? 2u : 0u, cascade_mask = cascades ? 3u : 0u;
        uint round_ = 0u, entry = 0u, end = 0u, before = 0u, place = 0u;
        for (;;)
        {
            // The next list of this thread that has entries.
            uint list = NONE, cascade = 0u, word = 0u;
            while (entry == end && round_ < rounds)
            {
                const uint step_ = pick(steps, round_ >> cascade_bits);
                cascade = round_ & cascade_mask;
                [branch] if (step_ != NO_STEP && (shadowed & (1u << cascade)) != 0u)
                {
                    list = word1(scene, batch_at + 12u + step_ * 4u);
                    uint2 range = word2(scene, model_at + 0x68u + step_ * 4u);   // where the step before ends, and it
                    if (step_ == 0u) range.x = 0u;
                    before = cascade * cascade_draws;
                    range += before;
                    word = pick(words, round_ >> cascade_bits);
                    if (list != NONE && range.x < range.y)
                    {
                        entry = range.x;
                        end = range.y;
                    }
                    else list = NONE;
                }
                ++round_;
            }
            if (entry == end) break;

            const uint draw = entry + first_draw, mesh_index = draw - before;
            const uint count_at = raw_off(args.base, source_words.x + 4u + draw * 20u);
            [branch] if (list != NONE)
            {
                u_args.InterlockedAdd(count_at, 1u, place);
                u_args.Store(raw_off(args.base, list + ((cascade * batch.w + place) << 2u)), word);
            }
            else u_args.InterlockedAdd(count_at, 1u);

            uint3 mesh = 0u;
            [branch] if (mesh_index < meshes.w) mesh = word3(scene, meshes.z + mesh_index * 12u);
            const uint parts = mesh.y & 0xffffffu, mine = mesh.x != 0u ? parts : 0u;
            const uint reserved = WaveActiveSum(mine);
            uint to = 0u;
            [branch] if (reserved != 0u)
            {
                if (WaveIsFirstLane()) u_item_count.InterlockedAdd(min(item_count.base, RAW_MAX_OFFSET), reserved, to);
                to = WaveReadLaneFirst(to) + WavePrefixSum(mine);
            }
            [branch] if (mesh.x != 0u)
            {
                const uint draw_number = draw + number;
                u_sizes.InterlockedAdd(raw_off(sizes.base, draw_number << 2u), mesh.z);
                const uint3 item = uint3((mesh.z & 0x80000000u) | mesh.x | ((mesh.y >> 24u) << 21u),
                                         source_word | (draw_number << 22u),
                                         instance_word | ((draw_number << 14u) & 0xff000000u));
                for (uint i = 0u; i != mine; ++i)
                    u_items.Store4(raw_off(items.base, (to + i) << 4u), uint4(item, (i << 6u) | (place << 16u)));
            }
            else if (mesh_index < meshes.w) u_args.InterlockedAdd(raw_off(args.base, indirect_at + (draw << 4u)), parts);
            ++entry;
        }
    }

    // The feedback, once a wave. The wave of thread 0 brings the first value along.
    [branch] if (0.0f < material.x && first_index < batch.w)
    {
        const uint all_wanted = WaveActiveBitOr(wanted), least = WaveActiveMin(finest);
        const bool brings_first = WaveActiveAnyTrue(thread == 0u);
        if (WaveIsFirstLane())
        {
            const View feedback = raw_view(table_b, 0x80u);
            RWByteAddressBuffer u_feedback = ResourceDescriptorHeap[feedback.slot];
            const uint at = word1(materials, material_at + 64u) << 3u;
            if (all_wanted != 0u) u_feedback.InterlockedOr(raw_off(feedback.base, at), all_wanted);
            if (brings_first || least != COARSEST) u_feedback.InterlockedMin(raw_off(feedback.base, at + 4u), least);
        }
    }
}
