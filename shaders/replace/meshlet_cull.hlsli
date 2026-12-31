// Meshlet culling: 64 meshlets a group. Each is placed, left out if it faces away, lies outside the four side planes
// or behind the depth pyramid, and else goes into the list the mesh draws read.
//
// A program defines before this file where its table A (ud[1].x) and its camera constants keep things:
//   CULL_CAMERA, CULL_SCREEN, CULL_PYRAMID, CULL_LIST, CULL_COUNTERS     the views, bytes into table A
//   CAMERA_VIEW, CAMERA_PROJECTION, CAMERA_CLIP, CAMERA_PLACE, CAMERA_LOOK     bytes into the camera constants
//   CAMERA_EYE     only where the places are not relative to the eye
//   CAMERA_SHELL, CAMERA_HULL, CAMERA_HULL_COUNT     only for a lamp's view: the sphere of its shadow and its planes
// and writes `main`: the work item, the object's matrix, cull_meshlet() and append().
cbuffer UserData : register(b0, space0) { uint4 ud[3]; };   // ud[1].x table A

ByteAddressBuffer t_tables  : register(t252, space1);   // the tables' lists of view slots
ByteAddressBuffer t_shifts  : register(t253, space1);   // per slot, the raw view's shift
ByteAddressBuffer t_strides : register(t255, space1);   // per slot, the bytes an element; 0: a constant view

static const uint VIEW_TITLE_LIMIT = 606782u;
static const uint HEAP_VIEW_SLOT   = 606783u;
static const uint NULL_VIEW_SLOT   = 999999u;
static const uint SHIFT_MAX_SLOT   = 2097151u;
static const uint RAW_MAX_OFFSET   = 2147483584u;
static const uint MAX_ELEMENT      = 134217727u;

uint table_word(uint byte_off) { return t_tables.Load(((ud[1].x + byte_off) >> 5u) << 2u); }

uint raw_off(uint base_off, uint off)
{
    const uint sum = base_off + off;
    return min(sum < base_off ? off : sum, RAW_MAX_OFFSET);
}

// A buffer view of table A: its slot, and where the title's view begins in it.
uint2 raw_at(uint byte_off)
{
    const uint w = table_word(byte_off);
    const bool in_heap = (w >> 31u) != 0u;
    return uint2(min(in_heap ? HEAP_VIEW_SLOT : w, NULL_VIEW_SLOT), select(in_heap, w << 4u, t_shifts.Load(min(w, SHIFT_MAX_SLOT) << 2u)));
}

float4 row_at(uint2 view, uint off)
{
    ByteAddressBuffer b = ResourceDescriptorHeap[view.x];
    return asfloat(b.Load4(min(view.y + off, RAW_MAX_OFFSET)));
}

// A buffer the program picks from the heap itself: a raw view, or a constant view where the slot has no stride.
struct Rows
{
    uint slot, shift;
    bool constant_view;
};
struct RowData { uint4 r[4096]; };

Rows open_rows(uint slot)
{
    Rows b;
    b.slot = min(slot, VIEW_TITLE_LIMIT);
    b.shift = t_shifts.Load(b.slot << 2u);
    b.constant_view = t_strides.Load(b.slot << 2u) == 0u;
    return b;
}

uint4 load4(Rows b, uint off)
{
    uint4 v;
    [branch]
    if (b.constant_view)
    {
        ConstantBuffer<RowData> c = ResourceDescriptorHeap[b.slot];
        const uint row = off >> 4u, at = (off >> 2u) & 3u;
        const uint4 lo = row < 4096u ? c.r[row & 4095u] : 0u;
        const uint4 hi = row + 1u < 4096u ? c.r[(row + 1u) & 4095u] : 0u;
        v = at == 0u ? lo : at == 1u ? uint4(lo.yzw, hi.x) : at == 2u ? uint4(lo.zw, hi.xy) : uint4(lo.w, hi.xyz);
    }
    else
    {
        ByteAddressBuffer r = ResourceDescriptorHeap[b.slot];
        v = r.Load4(raw_off(b.shift, off));
    }
    return v;
}

// The console's multiply: 0 times anything is 0.
float2 mul_legacy(float2 a, float2 b) { return select(or(a == 0.0f, b == 0.0f), 0.0f, a * b); }

// The object's axes and place, relative to the camera's.
struct Placement { float3 x, y, z, t; };

Placement placement(float4 r0, float4 r1, float4 r2)
{
    Placement p;
    p.x = r0.xyz;
    p.y = r1.xyz;
    p.z = r2.xyz;
    p.t = float3(r0.w, r1.w, r2.w);
    return p;
}

float3 to_world(Placement p, float3 v) { return mad(v.z, p.z, mad(v.y, p.y, v.x * p.x)); }

// The two signed halves of a dword: a place on the grid of 32 units, x and y.
int2 grid_place(uint w) { return int2(w << 16u, w) >> 16; }

// Whether the normals of the meshlet's cone leave a face turned to the eye.
bool cone_visible(Placement p, uint cone, uint2 camera, float3 centre, float radius, bool along_look)
{
    const float k = asfloat(0x3d020821u);   // 2 / 63
    const float2 o = mad(k, float2((cone >> 14u) & 63u, (cone >> 20u) & 63u), -1.0f);
    const float z = (1.0f - abs(o.x)) - abs(o.y);
    const float fold = saturate(-z);
    const float2 xy = select(o >= 0.0f, -fold, fold) + o;
    const float3 local = float3(xy, z) * rsqrt(mad(z, z, mad(xy.x, xy.x, xy.y * xy.y)));
    const float cutoff = mad(k, float(cone >> 26u), -1.0f);
    float3 axis = to_world(p, local);
    const float d2 = mad(axis.z, axis.z, mad(axis.x, axis.x, axis.y * axis.y));
    axis *= d2 == 0.0f ? 0.0f : rsqrt(d2);
    [branch]
    if (along_look)
    {
        const float3 look = row_at(camera, CAMERA_LOOK).xyz;
        return mad(look.z, axis.z, mad(look.x, axis.x, look.y * axis.y)) > cutoff;
    }
#ifdef CAMERA_EYE
    centre -= row_at(camera, CAMERA_EYE).xyz;
#endif
    const float away = sqrt(mad(centre.z, centre.z, mad(centre.y, centre.y, centre.x * centre.x)));
    return mad(centre.z, axis.z, mad(centre.x, axis.x, centre.y * axis.y)) < mad(cutoff, -away, radius);
}

bool inside_plane(float4 plane, float3 v, float radius)
{
    const float r = rsqrt(mad(plane.z, plane.z, mad(plane.w, plane.w, mad(plane.x, plane.x, plane.y * plane.y))));
    const float3 n = r * plane.xyz;
    return mad(v.z, n.z, mad(r, plane.w, mad(v.x, n.x, v.y * n.y))) >= -radius;
}

bool inside_planes(uint2 camera, float3 centre, float radius)
{
    const float3 v = mad(row_at(camera, CAMERA_VIEW + 32u).xyz, centre.z,
                         mad(row_at(camera, CAMERA_VIEW + 16u).xyz, centre.y, row_at(camera, CAMERA_VIEW).xyz * centre.x))
                     + row_at(camera, CAMERA_VIEW + 48u).xyz;
    const float4x4 m = transpose(float4x4(row_at(camera, CAMERA_PROJECTION), row_at(camera, CAMERA_PROJECTION + 16u),
                                          row_at(camera, CAMERA_PROJECTION + 32u), row_at(camera, CAMERA_PROJECTION + 48u)));
    return radius > 0.0f
        && inside_plane(m[3] + m[0], v, radius) && inside_plane(m[3] - m[0], v, radius)
        && inside_plane(m[3] - m[1], v, radius) && inside_plane(m[3] + m[1], v, radius);
}

#ifdef CAMERA_SHELL
// Whether the meshlet reaches into the sphere (a radius of 0 or less: no test).
bool inside_shell(uint2 camera, float3 centre, float radius)
{
    const float4 shell = row_at(camera, CAMERA_SHELL);
    const float3 d = centre - shell.xyz;
    return !(shell.w > 0.0f) || sqrt(mad(d.z, d.z, mad(d.y, d.y, d.x * d.x))) < abs(shell.w + radius);
}

// Whether it reaches inside every plane of the list.
bool inside_hull(uint2 camera, float3 centre, float radius)
{
    bool inside = radius > 0.0f;
    const uint count = asuint(row_at(camera, CAMERA_HULL_COUNT).x);
    for (uint i = 0u; i < count && inside; ++i)
    {
        const float4 plane = row_at(camera, CAMERA_HULL + 16u * i);
        inside = mad(plane.x, centre.x, mad(plane.y, centre.y, mad(plane.z, centre.z, plane.w))) >= -radius;
    }
    return inside;
}
#endif

// The texels of a level under the box from `lo` to `hi` (in texels of level 0): the first and how many.
int4 texels_under(float level, float2 lo, float2 hi)
{
    const float scale = exp2(-level);
    const int2 first = int2(floor(scale * lo));
    return int4(first, int2(ceil(scale * hi)) - first);
}

// Whether the box round the meshlet is nearer than the farthest depth under it, from up to 4 x 4 texels of the
// pyramid. A texel outside the picture reads 0.
bool nearer_than_pyramid(uint2 camera, float3 centre, float radius)
{
    const float4 m0 = row_at(camera, CAMERA_CLIP);
    const float4 m1 = row_at(camera, CAMERA_CLIP + 16u);
    const float4 m2 = row_at(camera, CAMERA_CLIP + 32u);
    const float4 m3 = row_at(camera, CAMERA_CLIP + 48u);
    const float3 lo = centre - radius, hi = radius + centre;

    float2 zw[8];
    float nearest = -1.0f;
    [unroll]
    for (uint i = 0u; i < 8u; ++i)
    {
        zw[i] = mad(m2.zw, (i & 4u) != 0u ? hi.z : lo.z, mad(m1.zw, (i & 2u) != 0u ? hi.y : lo.y, m0.zw * ((i & 1u) != 0u ? hi.x : lo.x))) + m3.zw;
        nearest = max(nearest, zw[i].x <= zw[i].y ? mul_legacy(zw[i].x, rcp(zw[i].y)).x : 1.0f);
    }
    // (a corner in front of the near plane)
    if (!(1.0f > nearest))
        return true;

    float2 low = 1.0f, high = -1.0f;
    [unroll]
    for (uint j = 0u; j < 8u; ++j)
    {
        const float2 xy = mad(m2.xy, (j & 4u) != 0u ? hi.z : lo.z, mad(m1.xy, (j & 2u) != 0u ? hi.y : lo.y, m0.xy * ((j & 1u) != 0u ? hi.x : lo.x))) + m3.xy;
        const float2 ndc = mul_legacy(xy, rcp(zw[j].y));
        low = min(low, ndc);
        high = max(high, ndc);
    }
    // (the pyramid's level 0: the greatest power of two within half the screen)
    const float2 size = exp2(floor(log2(row_at(raw_at(CULL_SCREEN), 68u).xy * 0.5f)));
    const float2 from = floor(size * float2(mad(low.x, 0.5f, 0.5f), mad(high.y, -0.5f, 0.5f)));
    const float2 to   = ceil(size * float2(mad(high.x, 0.5f, 0.5f), mad(low.y, -0.5f, 0.5f)));
    const float coarse = max(0.0f, ceil(log2(max(to.x - from.x, to.y - from.y))) - 1.0f);
    float level = max(0.0f, coarse - 1.0f);
    int4 texels = texels_under(level, from, to);
    if (any(texels.zw > 4))
    {
        level = coarse;
        texels = texels_under(level, from, to);
    }
    if (any(texels.zw <= 0))
        return nearest >= 1.0f;

    Texture2D<float> pyramid = ResourceDescriptorHeap[min(table_word(CULL_PYRAMID), NULL_VIEW_SLOT)];
    uint2 dims;
    uint levels;
    pyramid.GetDimensions(uint(level), dims.x, dims.y, levels);
    const float2 uv = (float2(texels.xy) + 0.5f) * rcp(floor(exp2(-level) * size));
    const float2 first = floor(uv * float2(dims) - 0.5f);
    const int2 last = min(texels.zw, 4) - 1;
    // (past the last texel under the box: that one again)
    int4 tx, ty;
    [unroll]
    for (uint k = 0u; k < 4u; ++k)
    {
        tx[k] = int(clamp(first.x + float(min(int(k), last.x)), -1.0f, float(dims.x)));
        ty[k] = int(clamp(first.y + float(min(int(k), last.y)), -1.0f, float(dims.y)));
    }
    float farthest = 1.0f;
    [unroll]
    for (uint a = 0u; a < 4u; ++a)
        farthest = min(farthest, pyramid.Load(int3(tx[a & 1u], ty[a >> 1u], int(level))));
    [branch]
    if (any(last > 1))
    {
        [unroll]
        for (uint b = 0u; b < 16u; ++b)
            if ((b & 10u) != 0u)
                farthest = min(farthest, pyramid.Load(int3(tx[b & 3u], ty[b >> 2u], int(level))));
    }
    return nearest >= farthest;
}

// tests: bit 0 the cone, bit 1 the side planes, bit 2 the depth pyramid; bit 8 the lamp's planes, bit 9 its sphere.
bool meshlet_visible(Placement p, uint radius_word, uint2 packed, uint tests, bool along_look, uint2 camera)
{
    const float s = float(1u << ((packed.x >> 28u) + 7u));
    const float3 local = mad(asfloat(0x3a000801u) * s, float3(packed.x & 0xfffu, (packed.x >> 12u) & 0xfffu, packed.y & 0xfffu), -s);
    const float longest = max(max(sqrt(mad(p.x.z, p.x.z, mad(p.x.y, p.x.y, p.x.x * p.x.x))),
                                  sqrt(mad(p.y.z, p.y.z, mad(p.y.y, p.y.y, p.y.x * p.y.x)))),
                              sqrt(mad(p.z.z, p.z.z, mad(p.z.y, p.z.y, p.z.x * p.z.x))));
    const float radius = longest * f16tof32(radius_word >> 16u);
    const float3 centre = to_world(p, local) + p.t;

    bool visible = true;
    [branch]
    if ((tests & 1u) != 0u && (packed.y >> 14u) != 0u)
        visible = cone_visible(p, packed.y, camera, centre, radius, along_look);
#ifdef CAMERA_SHELL
    [branch]
    if (visible && (tests & 512u) != 0u)
        visible = inside_shell(camera, centre, radius);
    [branch]
    if (visible && (tests & 256u) != 0u)
        visible = inside_hull(camera, centre, radius);
#endif
    [branch]
    if (visible && (tests & 2u) != 0u)
        visible = inside_planes(camera, centre, radius);
    [branch]
    if (visible && (tests & 4u) != 0u)
        visible = nearer_than_pyramid(camera, centre, radius);
    return visible;
}

// The kept meshlets of a wave take their places in the list together: one step of the counter, each its rank behind it.
void append(bool keep, uint value, uint list_base, uint counter_off)
{
    const uint kept = WaveActiveCountBits(keep);
    const uint rank = WavePrefixCountBits(keep);
    [branch]
    if (kept != 0u)
    {
        const uint2 view = raw_at(CULL_COUNTERS);
        RWByteAddressBuffer counters = ResourceDescriptorHeap[view.x];
        uint at = 0u;
        if (WaveIsFirstLane())
            counters.InterlockedAdd(raw_off(view.y, counter_off), kept, at);
        at = WaveReadLaneFirst(at);
        if (keep)
        {
            RWBuffer<uint> list = ResourceDescriptorHeap[min(table_word(CULL_LIST), NULL_VIEW_SLOT)];
            list[min(list_base + at + rank, MAX_ELEMENT)] = value;
        }
    }
}
