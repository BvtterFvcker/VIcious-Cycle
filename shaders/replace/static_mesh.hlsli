// What the mesh programs of standing things share (buildings, props, ground pieces): the group's work, the vertex as
// its mesh stores it, the instance's record. Included after mesh_views.hlsli.

#ifdef __HLSL_ENABLE_16_BIT
// To the nearest half floats, as the title hands colours and directions on (f32tof16 would cut).
float3 rounded(float3 x) { return float16_t3(x); }
float4 rounded(float4 x) { return float16_t4(x); }
#endif

// A group's work and this lane's part in it.
struct Work
{
    uint vertices, triangles;   // the group's: 0 and 0 where it has nothing to draw
    uint3 corners;              // of this lane's triangle
    uint vertex, instance;      // this lane's: a number in the mesh, and the instance it is of
};

// What the draw's own list has for a group: a view of the heap by its number.
uint listed(uint slot, uint place)
{
    Buffer<float4> list = ResourceDescriptorHeap[min(slot, TITLE_VIEW_LIMIT)];
    return asuint(list.Load(min(place, 0x07ffffffu)).x);
}

// One meshlet's work.
Work work_in(Meshlets m, uint meshlet, uint lane)
{
    const uint2 head = m.head(meshlet);
    Work w = (Work)0;
    w.vertices = vertices_in(head.x);
    w.triangles = triangles_in(head.x);
    if (lane < w.triangles)
    {
        const uint3 corners = m.corners(head, lane);
        // (one with a corner the group does not have is no triangle)
        w.corners = any(corners >= w.vertices) ? 0u : corners;
    }
    if (lane < w.vertices)
        w.vertex = m.vertex(head, lane);
    return w;
}

// One meshlet a group, of one thing: the group's own number or, by the draw's word, one from a list.
Work work_of_one(Meshlets m, uint cut, uint group, uint lane)
{
    uint meshlet;
    [branch]
    if ((cut & 0x10000000u) != 0u)
        meshlet = listed(cut & 1023u, (cut >> 6u & 0x1ffff0u) + group) & 0xffffu;
    else
        meshlet = group < m.count() ? group : 0u;
    return work_in(m, meshlet, lane);
}

// One meshlet of one instance a group, or, by the draw's word (bits 29 to 31, a power of two), that many instances of
// a mesh of one meshlet. Bit 28: which ones they are is in a list; bit 27: a list in pieces of sixteen, with its
// length.
Work work_of_many(Meshlets m, uint table, uint cut, uint group, uint lane)
{
    const uint shift = cut >> 29u;
    uint2 head = 0u;
    uint first = group, order_v = 0u, order_t = 0u;
    [branch]
    if (shift != 0u)
    {
        head = m.head(0u);
        first = group << shift;
        order_v = lane / vertices_in(head.x);
        order_t = lane / triangles_in(head.x);
    }
    const uint running = first + order_v;
    uint listed_count = 0u;
    int found = -1;
    [branch]
    if ((cut & 0x10000000u) != 0u)
    {
        uint slot = cut & 1023u, place = (cut >> 6u & 0x1ffff0u) + running;
        [branch]
        if ((cut & 0x08000000u) != 0u)
        {
            const View lists = raw_view(table_word(table, 0xac0u));
            const uint list = lists.buffer().Load(lists.at(cut << 2u & 0x1ffffffcu));
            listed_count = shift != 0u ? list >> 15u : 0u;
            slot = ~0u;
            place = ((list & 0x7fffu) << 4u) + select(shift != 0u, min(listed_count - 1u, running), running);
            [branch]
            if ((list & 0x7fffu) != 0x7fffu)
            {
                const View pieces = raw_view(table_word(table, 0x640u));
                slot = pieces.buffer().Load(pieces.fixed(0x7f8u)) & 0x07ffffffu;
            }
        }
        [branch]
        if (slot != ~0u)
            found = int(listed(slot, place));
    }
    // (the division stands outside of any branch: inside one, NVIDIA's compiler took a group's vertices for others,
    // different ones each frame)
    const uint in_order = running / m.count();
    Work w = (Work)0;
    w.instance = select(found >= 0, uint(found) >> 16u, in_order);
    const uint meshlet = select(found >= 0, uint(found) & 0xffffu, running - in_order * m.count());
    [branch]
    if (shift == 0u || meshlet != 0u)
    {
        const uint2 own_head = m.head(meshlet);
        head = shift == 0u ? own_head : uint2((own_head.x & ~0x3fffu) | (head.x & 0x3fffu), own_head.y);   // (the counts are the group's)
    }
    const uint instances = select(shift != 0u, min(first + (1u << shift), listed_count) - first, 1u);
    const uint own = vertices_in(head.x), own_triangles = triangles_in(head.x);
    const uint vertices = instances * own, triangles = instances * own_triangles;
    if (vertices == 0u || triangles == 0u || vertices > 128u || triangles > 128u)
        return w;
    w.vertices = vertices;
    w.triangles = triangles;
    if (lane < triangles)
    {
        const uint3 corners = m.corners(head, lane - order_t * own_triangles) + order_t * own;
        w.corners = any(corners >= vertices) ? 0u : corners;
    }
    if (lane < vertices)
        w.vertex = m.vertex(head, lane - order_v * own);
    return w;
}

// Whole instances of a mesh to a group, by the draw's word (bits 29 to 31, a power of two; bit 27: how many instances
// there are is in a list; below: its place there), or one meshlet of one instance: they come one after the other.
Work work_of_whole(Meshlets m, uint table, uint cut, uint group, uint lane)
{
    const uint meshlet_count = m.count(), shift = cut >> 29u;
    uint2 head = m.head(0u);   // (the only one, where whole instances go to a group)
    // (the divisions stand outside of any branch: inside one, NVIDIA's compiler took a group's vertices for others)
    const uint in_order_v = lane / vertices_in(head.x), in_order_t = lane / triangles_in(head.x);
    const uint order_v = shift != 0u ? in_order_v : 0u, order_t = shift != 0u ? in_order_t : 0u;
    uint listed_count = 0u;
    [branch]
    if (shift != 0u && (cut & 0x08000000u) != 0u)
    {
        const View lists = raw_view(table_word(table, ENTRY(0xac0u, 0x740u)));
        listed_count = lists.buffer().Load(lists.at(cut << 2u & 0x1ffffffcu)) >> 15u;
    }
    const uint first = group << shift, running = first + order_v;
    Work w = (Work)0;
    w.instance = running / meshlet_count;
    const uint meshlet = running - w.instance * meshlet_count;
    [branch]
    if (shift == 0u || meshlet != 0u)
    {
        const uint2 own_head = m.head(meshlet);
        head = shift == 0u ? own_head : uint2((own_head.x & ~0x3fffu) | (head.x & 0x3fffu), own_head.y);   // (the counts are the group's)
    }
    const uint instances = select(shift != 0u, min(first + (1u << shift), listed_count) - first, 1u);
    const uint own = vertices_in(head.x), own_triangles = triangles_in(head.x);
    const uint vertices = instances * own, triangles = instances * own_triangles;
    if (vertices == 0u || triangles == 0u || vertices > 128u || triangles > 128u)
        return w;
    w.vertices = vertices;
    w.triangles = triangles;
    if (lane < triangles)
    {
        const uint3 corners = m.corners(head, lane - order_t * own_triangles) + order_t * own;
        w.corners = any(corners >= vertices) ? 0u : corners;
    }
    if (lane < vertices)
        w.vertex = m.vertex(head, lane - order_v * own);
    return w;
}

// Where vertex `i` is: 24, 24 and 16 bits in the mesh's box, their axes in one of three orders.
float3 place_in_mesh(ByteAddressBuffer b, uint form, uint i)
{
    const uint4 low = b.Load4(0x60u);   // (its last word is the order)
    const float3 size = b.Load<float3>(0x70u);
    const uint2 bits = b.Load2(attribute(form, i));
    const float3 p = onto(float3(bits.x >> 8u, (bits.x & 255u) | (bits.y & 0xffffu) << 8u, bits.y >> 16u), size, asfloat(low.xyz));
    return low.w == 0u ? p.zyx : low.w == 1u ? p.yzx : p;
}

// The mesh's scale for places in the pictures.
float picture_scale(ByteAddressBuffer b)
{
    return b.Load<float>(0x7cu);
}

// A vertex's place in the pictures: two floats, or 16 bits each and the mesh's scale.
float2 picture_place(ByteAddressBuffer b, uint form, uint i)
{
    const uint at = attribute(form, i);
    float2 uv;
    [branch]
    if ((form & 15u) == 2u)
    {
        uv = b.Load<float2>(at);
    }
    else
    {
        const uint bits = b.Load(at);
        const float2 part = float2(int2(bits << 16u, bits) >> 16u) * 3.05175781e-5f;
        uv = picture_scale(b) * max(part + part * 3.05185094e-5f, -1.0f);
    }
    return uv;
}

// The same through one of the material's moves (two rows of three; `set` below 0: none) of the mesh's block of them.
float2 moved(float2 uv, float set, uint block, View moves)
{
    [branch]
    if (set >= 0.0f)
    {
        const uint at = block * 96u + uint(set) * 12u;
        const float3 u = moves.buffer().Load<float3>(moves.at(at)), v = moves.buffer().Load<float3>(moves.at(at + 48u));
        uv = float2(mad(u.x, uv.x, mad(u.y, uv.y, u.z)), mad(v.x, uv.x, mad(v.y, uv.y, v.z)));
    }
    return uv;
}

// A vertex's normal, and its tangent, in 32 bits: with bit 31 the normal in twice 10 bits and the angle of the
// tangent about it in 10, without it twice 8 bits and twice 7. Bit 30: the third axis is turned round.
float3 normal_in(uint bits)
{
    return unfolded(select((bits & 0x80000000u) != 0u, mad(float2(bits & 1023u, bits >> 10u & 1023u), 0.00195503421f, -1.0f),
                                                   mad(float2(bits & 255u, bits >> 8u & 255u), 0.00784313772f, -1.0f)));
}

float3 tangent_in(uint bits, float3 n)
{
    float3 t;
    [branch]
    if ((bits & 0x80000000u) != 0u)
    {
        const float turns = mad(float(bits >> 20u & 1023u), 0.00614192151f, -3.14159274f) * 0.159154937f;
        float s, c;
        sincos((turns - trunc(turns)) * 6.28318548f, s, c);
        const float side = n.z >= 0.0f ? 1.0f : -1.0f;
        const float a = rcp(n.z + side), b = n.y * a;
        const float3 one = float3(mad(a * n.x, side * n.x, -1.0f), side * (b * n.x), side * n.x);
        const float3 other = float3(b * n.x, mad(b, n.y, -side), n.y);
        t = mad(one, c, -(other * s));
    }
    else
    {
        t = unfolded(mad(float2(bits >> 16u & 127u, bits >> 23u & 127u), 0.0157480314f, -1.0f));
    }
    return t;
}

float third_axis_side(uint bits)
{
    return (bits & 0x40000000u) != 0u ? -1.0f : 1.0f;
}

// The shade a vertex takes of its row of the palette: the third byte, or the third of four floats.
uint shade_of(ByteAddressBuffer b, uint form, uint i)
{
    const uint at = attribute(form, i);
    uint shade;
    [branch]
    if ((form & 15u) == 6u)
        shade = b.Load(at) >> 16u & 255u;
    else
        shade = uint(mad(255.0f, b.Load<float>(at + 8u), 0.5f));
    return shade;
}

// The palette: a picture of one line. The lowest three bits of its width say how short a row is: 256 shades over a
// power of two.
float4 palette_colour(uint slot, uint row, uint shade)
{
    Texture1D<float4> palette = ResourceDescriptorHeap[min(slot & 0x07ffffffu, TITLE_VIEW_LIMIT)];
    uint width, levels;
    palette.GetDimensions(0u, width, levels);
    const uint shorter = width & 7u, rows = width >> (8u - shorter);
    return palette.Load(int2(min(row, rows - 1u) * (256u >> shorter) + shade, 0));
}

// That row for a thing by itself: its own by its record, or its material's.
uint palette_row(uint table, uint record, float material, uint rows_at = 0x920u)
{
    const View rows = raw_view(table_word(table, rows_at));
    const float own = rows.buffer().Load<float>(rows.fixed((record & 0xffffu) << 3u));
    return uint(max(own < 0.0f ? material : own, 0.0f));
}

// A thing by itself: the mesh's axes in the scene, its vertex's place from the camera, on the screen, and last frame's
// in pixels. By the words of the screen, the object and the camera; `fourth`: the program takes the fourth number last
// frame's object matrix gives, others take it for 1.
struct Object
{
    float3 x, y, z, place;
    float4 pos, last;

    float3 turned(float3 v) { return mad(z, v.z, mad(y, v.y, x * v.x)); }
};

Object object_of(uint3 words, float3 p, bool fourth = false)
{
    const View screen = raw_view(words.x), object = raw_view(words.y), camera = constant_view(words.z);
    const ByteAddressBuffer object_bytes = object.buffer(), camera_bytes = camera.buffer();
    Object o;
    o.x = object_bytes.Load<float3>(object.fixed(0u));
    o.y = object_bytes.Load<float3>(object.fixed(16u));
    o.z = object_bytes.Load<float3>(object.fixed(32u));
    o.place = o.turned(p) + object_bytes.Load<float3>(object.fixed(48u));
    o.pos = through(camera_bytes, camera, 0x160u, o.place);
    const float4 was = through(object_bytes, object, 0x40u, p);
    const float4 last = fourth ? through(camera_bytes, camera, 0x1a0u, was) : through(camera_bytes, camera, 0x1a0u, was.xyz);
    o.last = float4(last.xy * float2(0.5f, -0.5f) * screen.buffer().Load<float2>(screen.fixed(0x44u)), last.zw);
    return o;
}

// An instance of a mesh drawn many times: a word (its record, a byte), three rows now and last frame, eight bytes.
struct Instance
{
    uint word, record;
    bool hidden;
    float3 x, y, z;           // the mesh's axes in the scene
    float3 place;             // its vertex's, from the camera
    float4 pos, last;         // on the screen; last frame, in pixels
    uint tint, more;

    float4 tint_colour() { return float4(float3(tint & 255u, tint >> 8u & 255u, tint >> 16u & 255u) * 0.00392156886f,
                                         select((tint & 0x80000000u) != 0u, float(tint >> 24u & 127u) * 0.00787401572f, 1.0f)); }
    // The palette's row, where that byte is not how much of the tint there is.
    uint row() { return (tint & 0x80000000u) != 0u ? 0u : tint >> 24u; }
    // Its byte, its record's number, two bytes of the record.
    float4 marks()
    {
        const float3 bytes = float3(word >> 16u & 255u, more >> 16u & 255u, more >> 24u) * 0.00392156886f;
        return float4(bytes.x, float(record), bytes.yz);
    }
};

// Table B: rows of last frame, rows of this one, the meshlets, the screen, the instances' words, which are hidden, the
// camera (its word's place in the table's list, in bytes).
Instance instance_of(uint table, uint number, float3 p, uint camera_at = 36u)
{
    const uint list = table >> 5u << 2u;
    const uint last_word = t_tables.Load(list + 4u), camera_word = t_tables.Load(list + camera_at);
    const uint row_word = t_tables.Load(list + 12u);
    const uint3 words = t_tables.Load3(list + 20u);   // the screen, the words, the hidden
    Instance o = (Instance)0;
    const View numbers = raw_view(words.y), hidden = raw_view(words.z);
    o.word = numbers.buffer().Load(numbers.at(number << 2u));
    o.record = o.word & 0xffffu;
    o.hidden = (hidden.buffer().Load(hidden.fixed(o.record >> 5u << 2u)) >> (o.record & 31u) & 1u) != 0u;
    o.pos = float4(0.0f, 0.0f, 0.0f, 1.0f);
    [branch]
    if (o.hidden)
        return o;

    const View rows = raw_view(row_word), last_rows = raw_view(last_word), camera = constant_view(camera_word);
    const ByteAddressBuffer row_bytes = rows.buffer(), last_bytes = last_rows.buffer(), camera_bytes = camera.buffer();
    const uint at = o.record << 6u;
    const float4 r0 = row_bytes.Load<float4>(rows.fixed(at)), r1 = row_bytes.Load<float4>(rows.fixed(at + 16u));
    const float4 r2 = row_bytes.Load<float4>(rows.fixed(at + 32u));
    const uint3 bytes = row_bytes.Load3(rows.fixed(at + 52u));
    const float4 l0 = last_bytes.Load<float4>(last_rows.fixed(at)), l1 = last_bytes.Load<float4>(last_rows.fixed(at + 16u));
    const float4 l2 = last_bytes.Load<float4>(last_rows.fixed(at + 32u));
    const uint4 camera_words = camera_bytes.Load4(camera.fixed(0xd0u));
    const float3 eye = asfloat(camera_words.xyz);
    const float2 cell = camera_cell(camera_words.w);
    o.x = r0.xyz;
    o.y = r1.xyz;
    o.z = r2.xyz;
    o.tint = bytes.x;
    o.more = bytes.z;
    o.place = float3(from_camera(float2(r0.w, r1.w), eye.xy, cell), r2.w - eye.z) + mad(r2.xyz, p.z, mad(r1.xyz, p.y, r0.xyz * p.x));
    const float3 last_place = float3(from_camera(float2(l0.w, l1.w), eye.xy, cell), l2.w - eye.z) + mad(l2.xyz, p.z, mad(l1.xyz, p.y, l0.xyz * p.x));
    o.pos = through(camera_bytes, camera, 0x160u, o.place);
    const float4 last = through(camera_bytes, camera, 0x1a0u, last_place);
    const View screen = raw_view(words.x);
    o.last = float4(last.xy * float2(0.5f, -0.5f) * screen.buffer().Load<float2>(screen.fixed(0x44u)), last.zw);
    return o;
}
