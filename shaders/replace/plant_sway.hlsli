// Growing things that stand about (trees, palms, bushes) in the wind, for the mesh programs that draw them: a plant
// stands where its instance's rows say and bends branch by branch, from the trunk out to the leaf. Included after
// mesh_views.hlsli, static_mesh.hlsli and wind_field.hlsli. PLANT_BONES 1: up to four bones move the mesh first.
// PLANT_MOVES_WHEN_TOLD: the last frame's place is worked out only where the plant says it moves (Rooted.moves).
// PLANT_LEAVES 0: the leaves do not flutter on their branches (nor are the vertex' normal and tangent read).
// PLANT_MOMENTS: 2 for now and the last frame (for the pixels' motion), 1 for now alone.

#ifndef PLANT_LEAVES
#define PLANT_LEAVES 1
#endif

static const float TURN = 0.159154937f;       // 1 / (2 pi)

// ---- Chance: numbers of 24 bits ----

uint next(uint v) { return low24(v) * 0x00c083c5u + 0x3c6ef35fu; }

uint2 two_from(uint seed)
{
    uint a = next(seed), b = next(a);
    a += low24(b) * 0x00c083c5u;
    b += low24(a) * 0x00c083c5u;
    a ^= a >> 12u;
    b ^= b >> 12u;
    a += low24(b) * 0x00c083c5u;
    b += low24(a) * 0x00c083c5u;
    return uint2(low24(a ^ a >> 12u), low24(b ^ b >> 12u));
}

uint3 stirred(uint3 v)
{
    [unroll]
    for (uint round = 0u; round < 2u; ++round)
    {
        v ^= round != 0u ? v >> 12u : 0u;
        v.x += low24(v.y) * low24(v.z);
        v.y += low24(v.x) * low24(v.z);
        v.z += low24(v.x) * low24(v.y);
    }
    return v & 0xffffffu;
}

float2 way_from(uint2 k)
{
    const float2 v = mad(float2(k), 1.1920929e-7f, -1.0f);
    return v * rsqrt(mad(v.x, v.x, v.y * v.y));
}

// ---- The branches ----

// One of them (80 bytes): how long and how it bends, how it takes the wind, its axes where it grows from its parent.
struct Branch
{
    float length_;
    uint bends;               // which of the eight curves
    float much, foot;         // how much it moves; how far up its parent it grows
    float4 speeds, rates;     // from which wind to which; how fast it sways, how far, in still air and in a storm
    float push;               // how far the wind itself takes it
    float3 u, v;
};
Branch branch_of(uint head, uint4 words, float4 u, float3 v)
{
    Branch b;
    b.length_ = f16tof32(head >> 16u);
    b.bends = head >> 8u & 7u;
    b.much = f16tof32(words.x >> 16u);
    b.foot = f16tof32(words.x);
    b.speeds = float4(f16tof32(words.y), f16tof32(words.y >> 16u), 0.0f, 0.0f);
    b.rates = float4(float2(f16tof32(words.z), f16tof32(words.z >> 16u)) * 0.01f, f16tof32(words.w), f16tof32(words.w >> 16u));
    b.push = u.x;
    b.u = u.yzw;
    b.v = v;
    return b;
}

// How far a branch bends at a place along it: k.x s^2 + k.y s^4; and its slope there: k.z s + k.w s^3 (the
// seventh one's last sign is the title's own).
static const float4 CURVES[8] = {
    float4(0.22187499701976776f, 0.7540289759635925f, 0.4437499940395355f, 3.01611590385437f),
    float4(0.3325999975204468f, 0.39892399311065674f, 0.6651999950408936f, 1.595695972442627f),
    float4(0.3745709955692291f, 0.12942799925804138f, 0.7491419911384583f, 0.5177119970321655f),
    float4(0.36481600999832153f, 0.024576999247074127f, 0.7296320199966431f, 0.09830799698829651f),
    float4(0.30000001192092896f, 0.0f, 0.6000000238418579f, 0.0f),
    float4(0.2199999988079071f, -0.009999999776482582f, 0.4399999976158142f, -0.03999999910593033f),
    float4(0.11999999731779099f, -0.019999999552965164f, 0.23999999463558197f, 0.07999999821186066f),
    float4(0.0f, 0.0f, 0.0f, 0.0f)
};

// The step a place at `s` along a branch makes when it is pushed `f` each way: over its two axes, and back along it,
// for it keeps its length. `slope`: how it leans there.
float3 bent(Branch b, float3 u, float3 v, float3 along, float s, float2 f, out float2 slope)
{
    const float4 k = CURVES[b.bends];
    const float s2 = s * s;
    const float2 far = mad(k.y, s2 * s2, k.x * s2) * f;
    slope = mad(k.w, s2, k.z) * s * rcp(max(0.0001f, b.length_)) * f;
    const float2 l2 = mad(slope, slope, 1.0f), one = rsqrt(l2);
    const float2 back = select(abs(slope) > 0.001f, far * rcp(slope) * (sqrt(l2) - 1.0f), 0.0f);
    return (far.x * u - back.x * along) * one.x + (far.y * v - back.y * along) * one.y;
}

// What the bending needs of the plant and of the scene, the same for both frames.
struct Plant
{
    Bytes branches;
    uint line_;                   // the curves of the wind's strength
    Texture2D<float4> noise;
    uint3 chance;                 // the plant's own numbers
    uint branch;                  // this vertex's
    Branch own;
    uint depth;                   // how many it grows from, one after the other
    float3 own_at, own_way;       // where it begins, and along it, over its length
    uint last;                    // the trunk's record
};

float3 curve_at(Plant plant, float at)
{
    Texture1D<float4> t = ResourceDescriptorHeap[plant.line_];
    return t.SampleLevel(sampler_of(EVEN), at, 0.0f).xyz;
}
float3 noise_at(Plant plant, float2 uv) { return mad(plant.noise.SampleLevel(sampler_of(NOISE), uv, 0.0f).xyz, 2.0f, -1.0f); }

// How a branch is pushed: its sway, slow and small in still air, fast and wide in a storm, and the wind on it.
float2 pushed(Plant plant, Branch b, uint2 from, uint2 to, float strong, float time, float3 u, float3 v, float3 wind)
{
    const float2 start = float2(from + plant.chance.xy) * 5.96046448e-8f, way = way_from(to);
    const float2 still = noise_at(plant, mad(way, b.rates.x * time, start)).xy;
    const float2 storm = noise_at(plant, mad(way, b.rates.y * time, start)).xy;
    const float2 sway = mad(storm - still, strong, still) * mad(b.rates.w - b.rates.z, strong, b.rates.z);
    return mad(float2(dot(u, wind), dot(v, wind)), strong * b.push, sway);
}

// A plant at one moment: now, or in the last frame.
struct Moment
{
    uint frame;                   // 0 or LAST_FRAME
    float3 place, x, y, z;        // from the camera; its axes in the scene
    float3 p;                     // the vertex in the mesh
    float time;
    float open_, near_;           // how little stands over it; 1 by the camera, 0 where only the trunk still moves
};

// The scene's wind along the plant's own axes.
float3 wind_along(Moment m, float3 wind)
{
    const float3 d = float3(dot(m.x, m.x), dot(m.y, m.y), dot(m.z, m.z));
    return float3(dot(m.x, wind), dot(m.y, wind), dot(m.z, wind)) * select(d > 0.0f, rsqrt(d), 0.0f);
}
// Its direction, 0 for next to none, and its speed.
float4 way_and_speed(float3 v)
{
    const float d = dot(v, v), l = sqrt(d);
    return float4(select(l > 0.0001f, v * rsqrt(d), 0.0f), l);
}

// How far the wind takes the vertex.
float3 swayed(Plant plant, uint table, Bytes wind, float4 looks[3], float wake, float3 to_scene, Moment m, float time_now, float leaf,
              float3 n, float3 t, float3 b, float2 leaf_from, float2 leaf_way)
{
    const uint trunk = plant.last * 80u;
    const uint trunk_head = plant.branches.word(trunk);
    const float tall = f16tof32(trunk_head >> 16u);
    const float3 blows = wind_at(table, wind, m.frame, wake, mad(tall * 0.8f, m.z, m.place) - to_scene);
    const float4 air = way_and_speed(wind_along(m, blows));

    // From the trunk out: each branch is pushed, takes the next ones along, and leans their axes over.
    float3 step_ = 0.0f, u = float3(1.0f, 0.0f, 0.0f), v = float3(0.0f, 1.0f, 0.0f), along = float3(0.0f, 0.0f, 1.0f);
    const uint first_seed = asuint(float(plant.chance.z) * 5.96046448e-8f);
    uint seed = first_seed;
    uint2 parents = 0u;
    if (plant.depth != 0u)
        parents = plant.branches.b.Load2(plant.branches.v.fixed(plant.branch * 80u + 4u));
    uint i = 0u;
    [loop]
    while (true)
    {
        const bool own = i == plant.depth;
        const uint number = own ? plant.branch : (i < 4u ? parents.x : parents.y) >> ((i & 3u) << 3u) & 255u;
        Branch branch = plant.own;
        float s;
        [branch]
        if (own)
        {
            s = saturate(dot(m.p - plant.own_at, plant.own_way));
        }
        else
        {
            const uint at = number * 80u;
            branch = branch_of(plant.branches.word(at), plant.branches.b.Load4(plant.branches.v.fixed(at + 12u)), plant.branches.four(at + 28u), plant.branches.three(at + 44u));
            // (where the next one out grows from it)
            s = plant.own.foot;
            if (i + 1u < plant.depth)
                s = f16tof32(plant.branches.word(((i + 1u < 4u ? parents.x : parents.y) >> ((i + 1u & 3u) << 3u) & 255u) * 80u + 12u));
        }
        const float strong = branch.much * m.near_ * curve_at(plant, share_of(air.w, branch.speeds.x, branch.speeds.y)).x;
        const uint2 from = two_from(seed + number), to = two_from(from.x);
        seed = to.x;
        const float3 u1 = mad(along, branch.u.z, mad(v, branch.u.y, u * branch.u.x));
        const float3 v1 = mad(along, branch.v.z, mad(v, branch.v.y, u * branch.v.x));
        const float3 a1 = cross_of(u1, v1);
        float2 slope;
        const float3 d = bent(branch, u1, v1, a1, s, pushed(plant, branch, from, to, strong, m.time, u1, v1, air.xyz), slope);
        step_ += d * (i == 0u ? m.open_ : 1.0f);
        if (own)
            break;
        u = unit(u1 - slope.x * a1);
        v = unit(v1 - slope.y * a1);
        along = unit(a1 + slope.x * u1 + slope.y * v1);
        ++i;
    }

    // Far away only the trunk still bends, to the wind at its top, and both are mixed on the way there.
    [branch]
    if (m.near_ < 1.0f)
    {
        const float4 top = way_and_speed(wind_along(m, wind_at(table, wind, 0u, wake, mad(tall, m.z, m.place) - to_scene)));
        const Branch b1 = branch_of(trunk_head, plant.branches.b.Load4(plant.branches.v.fixed(trunk + 12u)), plant.branches.four(trunk + 28u), plant.branches.three(trunk + 44u));
        const float s = saturate(dot(m.p - plant.branches.three(trunk + 56u), plant.branches.three(trunk + 68u)));
        const uint2 from = two_from(first_seed + plant.last), to = two_from(from.x);
        float2 slope;
        const float2 f = pushed(plant, b1, from, to, b1.much * share_of(top.w, b1.speeds.x, b1.speeds.y), time_now, b1.u, b1.v, top.xyz);
        const float3 d = bent(b1, b1.u, b1.v, cross_of(b1.u, b1.v), s, f, slope);
        step_ = mad(m.near_, step_ - d, d);
    }

#if !PLANT_LEAVES
    return step_;
#else
    // And the leaf flutters on its branch.
    const float2 run = 0.01f * looks[0].zw * mad(looks[2].z, leaf, m.time);
    const float3 still = noise_at(plant, mad(leaf_way, run.x, leaf_from)), storm = noise_at(plant, mad(leaf_way, run.y, leaf_from));
    const float strong = saturate(curve_at(plant, share_of(sqrt(dot(blows, blows)), looks[0].x, looks[0].y)).y * m.near_);
    const float3 flutter = mad(storm - still, strong, still) * (0.01f * leaf)
                           * mad(float3(looks[1].yw, looks[2].y) - float3(looks[1].xz, looks[2].x), strong, float3(looks[1].xz, looks[2].x));
    return step_ + mad(n, flutter.z, mad(b, flutter.y, t * flutter.x));
#endif
}

#if PLANT_BONES
// The bones' three rows for a vertex, each by its share.
void bones_of(Bytes bones, uint first, uint4 which, float4 share, out float4 r0, out float4 r1, out float4 r2)
{
    r0 = 0.0f;
    r1 = 0.0f;
    r2 = 0.0f;
    for (uint i = 0u; i < 4u && share[i] != 0.0f; ++i)
    {
        const uint at = (first + which[i]) * 48u;
        r0 = mad(bones.b.Load<float4>(bones.v.at(at)), share[i], r0);
        r1 = mad(bones.b.Load<float4>(bones.v.at(at + 16u)), share[i], r1);
        r2 = mad(bones.b.Load<float4>(bones.v.at(at + 32u)), share[i], r2);
    }
}
#endif

// The words of table B the plants need, by the program's own order.
struct Words
{
    uint branches, draw, screen, camera, line_, words, hidden, rows, last_rows;
    uint own_bones, bones, last_bones;      // (PLANT_BONES)
};

// An instance of a plant.
struct Rooted
{
    uint word, record;
    bool hidden;
#ifdef PLANT_MOVES_WHEN_TOLD
    bool moves;                       // last frame's place is worked out for itself
#endif
    float3 x, y, z, place;            // its axes in the scene, where it stands from the camera
    float3 last_x, last_y, last_z, last_place;
    uint tint, more;
    float3 p, last_p;                 // its vertex in the mesh, now and in the last frame

    float3 turned(float3 v) { return mad(z, v.z, mad(y, v.y, x * v.x)); }
    float3 now() { return place + turned(p); }
    // Its place now from the light's eye, in the camera's cells.
    float3 from_light(float3 eye, float2 cell, float3 light)
    {
        const float3 at = turned(p);
        const float2 whole = floor(light.xy * 0.03125f);
        return float3(mad(-32.0f, whole - cell, mad(32.0f, whole, eye.xy + (at.xy + place.xy) - light.xy)), at.z + place.z - (light.z - eye.z));
    }
    float3 then() { return last_place + mad(last_z, last_p.z, mad(last_y, last_p.y, last_x * last_p.x)); }
    // (as instance_of's)
    float4 tint_colour() { return float4(float3(tint & 255u, tint >> 8u & 255u, tint >> 16u & 255u) * 0.00392156886f,
                                         select((tint & 0x80000000u) != 0u, float(tint >> 24u & 127u) * 0.00787401572f, 1.0f)); }
    uint row() { return (tint & 0x80000000u) != 0u ? 0u : tint >> 24u; }
    float4 marks()
    {
        const float3 bytes = float3(word >> 16u & 255u, more >> 16u & 255u, more >> 24u) * 0.00392156886f;
        return float4(bytes.x, float(record), bytes.yz);
    }
};

// Which one it is, and whether it is hidden: nothing else of it is needed then.
Rooted plant_of(Words w, uint number)
{
    Rooted r = (Rooted)0;
    r.word = bytes_of(raw_view(w.words)).word_at(number << 2u);
    r.record = r.word & 0xffffu;
    r.hidden = (bytes_of(raw_view(w.hidden)).word(r.record >> 5u << 2u) >> (r.record & 31u) & 1u) != 0u;
    return r;
}

// Its vertex `i` with normal `n` and tangent `t` (which the bones turn) where the wind has it. `colour`: the branch, the
// leaf's own number, how much it flutters. `branch`: the first of them as a number. `rests`: it does not bend at all.
void grow(inout Rooted r, Words w, uint3 tables, uint i, uint branch, float3 colour, float side, bool rests, inout float3 n, inout float3 t)
{
#if PLANT_MOMENTS == 1
    const uint moments = 1u;
#elif defined(PLANT_MOVES_WHEN_TOLD)
    const uint moments = r.moves ? 2u : 1u;
#else
    const uint moments = 2u;
#endif
    const float3 p = r.p;
    float3 now_p = p, then_p = p;
#if PLANT_BONES
    {
        const uint share_form = t_vertices.Load(24u), which_form = t_vertices.Load(32u);
        const uint shares = t_vertices.Load(attribute(share_form, i)), at = attribute(which_form, i);
        const float4 share = colour_in(shares);
        uint4 which;
        [branch]
        if ((which_form & 15u) == 5u)
            which = t_vertices.Load(at) >> uint4(0u, 8u, 16u, 24u) & 255u;
        else
            which = t_vertices.Load4(at) & 4095u;
        const uint2 own = bytes_of(raw_view(w.own_bones)).b.Load2(raw_view(w.own_bones).fixed(48u));
        const uint now_first = bytes_of(raw_view(w.bones)).word(r.record << 2u);
        const Bytes bones = bytes_at(tables.x, ENTRY(0xa0u, 0x40u));
        float4 r0, r1, r2;
        bones_of(bones, now_first == ~0u ? own.x : now_first, which, share, r0, r1, r2);
        now_p = float3(dot(r0.xyz, p) + r0.w, dot(r1.xyz, p) + r1.w, dot(r2.xyz, p) + r2.w);
        n = float3(dot(r0.xyz, n), dot(r1.xyz, n), dot(r2.xyz, n));
        t = float3(dot(r0.xyz, t), dot(r1.xyz, t), dot(r2.xyz, t));
#ifndef PLANT_AXES_AS_THEY_COME
        n = unit(n);
        t = unit(t);
#endif
        [branch]
        if (moments > 1u)
        {
            const uint then_first = bytes_of(raw_view(w.last_bones)).word(r.record << 2u);
            bones_of(bones, then_first == ~0u ? own.y : then_first, which, share, r0, r1, r2);
            then_p = float3(dot(r0.xyz, p) + r0.w, dot(r1.xyz, p) + r1.w, dot(r2.xyz, p) + r2.w);
        }
    }
#endif

    // Where the plant stands, now and in the last frame.
    const Bytes camera = bytes_of(constant_view(w.camera)), rows = bytes_of(raw_view(w.rows));
    const uint4 camera_words = camera.b.Load4(camera.v.fixed(0xd0u));
    const float3 eye = asfloat(camera_words.xyz);
    const float2 cell = camera_cell(camera_words.w);
    const uint at = r.record << 6u;
    const float4 r0 = rows.four(at), r1 = rows.four(at + 16u), r2 = rows.four(at + 32u);
    const uint3 marks = rows.b.Load3(rows.v.at(at + 52u));    // its tint, -, two bytes about the wind
    float4 l0 = 0.0f, l1 = 0.0f, l2 = 0.0f;
#if PLANT_MOMENTS > 1
    const Bytes last_rows = bytes_of(raw_view(w.last_rows));
    l0 = last_rows.four(at);
    l1 = last_rows.four(at + 16u);
    l2 = last_rows.four(at + 32u);
#endif
    const float3 place = float3(from_camera(float2(r0.w, r1.w), eye.xy, cell), r2.w - eye.z);
    const float3 last_place = float3(from_camera(float2(l0.w, l1.w), eye.xy, cell), l2.w - eye.z);
    r.x = r0.xyz;
    r.y = r1.xyz;
    r.z = r2.xyz;
    r.place = place;
    r.last_x = l0.xyz;
    r.last_y = l1.xyz;
    r.last_z = l2.xyz;
    r.last_place = last_place;
    r.tint = marks.x;
    r.more = marks.z;

    // Does it bend at all?
    const Bytes draw = bytes_of(raw_view(w.draw)), screen = bytes_of(raw_view(w.screen));
    const bool by_instance = draw.word(36u) != 0u;
    const uint kind = (bytes_at(tables.x, ENTRY(0xb20u, 0x760u)).word_at(draw.word(20u) * 48u + 36u) & 0xffffu) * 76u;
    const Bytes kinds = bytes_at(tables.x, ENTRY(0x320u, 0x1e0u));
    [branch]
    if (!rests && draw.one(0u) == 0u && !(by_instance && (marks.z >> 16u & 255u) != 0u) && (kinds.word(kind + 72u) & 1u) == 0u)
    {
        // A number of the plant's own: its record's, the draw's, or one from its place in steps of 10 centimetres.
        uint own;
        const uint2 given = draw.b.Load2(draw.v.fixed(40u));
        if (by_instance)
        {
            own = asuint(float(marks.z >> 24u) * 0.00392156886f);
        }
        else if ((given.x & 1u) != 0u)
        {
            own = given.y;
        }
        else
        {
            const uint3 h = uint3(int3(float3(r0.w, r1.w, r2.w) * 10.0f)) * 0x915f77f5u + uint3(0u, 0x3c6ef35fu, 0x3c6ef35fu);
            const uint a = h.y * h.z + h.x + 0x3c6ef35fu, b = a * h.z + h.y, c = a * b + h.z;
            own = (a ^ a >> 16u) + (b ^ b >> 16u) * (c ^ c >> 16u);
        }

        const Bytes wind = bytes_at(tables.x, ENTRY(0x380u, 0x220u));
        Plant plant;
        plant.branches = bytes_of(raw_view(w.branches));
        plant.line_ = w.line_;
        plant.noise = ResourceDescriptorHeap[table_word(tables.x, ENTRY(0xf00u, 0x980u))];
        const uint k0 = next(own);
        plant.chance = stirred(uint3(k0, next(k0), next(low24(k0) * 0x00c083c5u + 0x4cdf5a75u)));
        plant.branch = branch;
        const uint own_at = branch * 80u, head = plant.branches.word(own_at);
        plant.own = branch_of(head, plant.branches.b.Load4(plant.branches.v.fixed(own_at + 12u)), plant.branches.four(own_at + 28u), plant.branches.three(own_at + 44u));
        plant.own_at = plant.branches.three(own_at + 56u);
        plant.own_way = plant.branches.three(own_at + 68u);
        plant.depth = head & 255u;
        uint size;
        plant.branches.b.GetDimensions(size);
        plant.last = (max(size, plant.branches.v.base) - plant.branches.v.base) / 80u - 1u;

        // The leaf's own place in the noise, and its own way through it.
        const uint3 k1 = stirred((uint3(asuint(float2(plant.chance.xy) * 5.96046448e-8f), asuint(colour.y)) & 0xffffffu) * 0x00c083c5u + 0x3c6ef35fu);
        const uint3 k2 = stirred(k1 * 0x00c083c5u + 0x3c6ef35fu);
        const float2 leaf_from = float2(k1.xy) * 5.96046448e-8f, leaf_way = way_from(k2.xy);
        const float3 b = cross_of(t, n) * side;

        const Bytes look = bytes_of(constant_view(table_word(tables.z, 0u)));
        const float4 looks[3] = { look.four(80u), look.four(96u), look.four(112u) };
        const float wake = look.one(72u);
        const float2 times = bytes_at(tables.x, ENTRY(0x6e0u, 0x480u)).two(0x608u) * TURN;
        const float3 to_scene = camera.three(0xc0u);
        const float far = bytes_at(tables.x, ENTRY(0x640u, 0x400u)).one(0x7f0u) * kinds.one(kind + 52u), edge = kinds.one(kind + 60u);
        const Bytes shelter = bytes_at(tables.x, ENTRY(0x940u, 0x600u));   // what stands over the ground: four pictures of 512 metres
        const float2 shelter_at = shelter.two(0u);
        const float3 watcher = screen.three(84u);

        Moment m;
        [loop]
        for (uint f = 0u; f < moments; ++f)
        {
            m.frame = f != 0u ? LAST_FRAME : 0u;
            m.place = f != 0u ? last_place : place;
            m.x = f != 0u ? l0.xyz : r0.xyz;
            m.y = f != 0u ? l1.xyz : r1.xyz;
            m.z = f != 0u ? l2.xyz : r2.xyz;
            m.p = f != 0u ? then_p : now_p;
            m.time = f != 0u ? times.y : times.x;

            const float2 tile = (m.place.xy - to_scene.xy - shelter_at) * 0.001953125f;
            m.open_ = 1.0f;
            [branch]
            if (all(tile >= 0.0f) && all(tile < 2.0f))
            {
                Texture2D<float4> over = ResourceDescriptorHeap[NonUniformResourceIndex(shelter.word((uint(tile.y) << 1u) + uint(tile.x) + 2u << 2u) & 0x07ffffffu)];
                m.open_ = 1.0f - over.SampleLevel(sampler_of(EVEN), float2(frac(tile.x), 1.0f - frac(tile.y)), 0.0f).y;
            }
            m.near_ = 1.0f;
            [branch]
            if (far > 0.0f)
            {
                const float3 d = m.place - watcher;
                m.near_ = 1.0f - curve_at(plant, saturate(mad(-(sqrt(dot(d, d)) - far), edge, 1.0f))).z;
            }
            const float3 moved_ = swayed(plant, tables.x, wind, looks, wake, to_scene, m, times.x, colour.z, n, t, b, leaf_from, leaf_way);
            if (f != 0u)
                then_p += moved_;
            else
                now_p += moved_;
        }
    }
    r.p = now_p;
    r.last_p = then_p;
}
