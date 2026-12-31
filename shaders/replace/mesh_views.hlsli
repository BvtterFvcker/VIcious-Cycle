// What the hand-written mesh programs share: the views behind the descriptor tables, a vertex's attributes, vectors.
// Included after t_tables and t_shifts (user_rows.hlsli's `USER_ZERO` before that).

static const uint TITLE_VIEW_LIMIT = 606782u;
static const uint HEAP_VIEW_SLOT = 606783u;
static const uint NULL_VIEW_SLOT = 999999u;
static const uint SHIFT_MAX_SLOT = 2097151u;
static const uint RAW_MAX_OFFSET = 2147483584u;

// Table A's entries stand in one order for the scene's own programs and in a shorter one for its depth pass, whose
// programs say TABLE_OF_DEPTH.
#ifdef TABLE_OF_DEPTH
#define ENTRY(scene, depth) depth
#else
#define ENTRY(scene, depth) scene
#endif

// The word a table's list has for its entry at `byte`.
uint table_word(uint table, uint byte)
{
    return t_tables.Load(((table + byte) >> 5u) << 2u);
}

// A view, and where the title's begins in it.
struct View
{
    uint slot, base;

    ByteAddressBuffer buffer() { ByteAddressBuffer b = ResourceDescriptorHeap[slot]; return b; }
    // An offset worked out from data can be anything: a sum past the end of 32 bits leaves it alone, and none reaches
    // past 2 GB. One fixed in the program, or counted from a few bits, needs neither: a view begins 15 bytes into its
    // buffer at the most, or with its whole block below 2 GB in the heap.
    uint at(uint offset) { return min(max(offset, base + offset), RAW_MAX_OFFSET); }
#ifdef HOLDS_EVERY_OFFSET
    uint fixed(uint offset) { return at(offset); }
#else
    uint fixed(uint offset) { return base + offset; }
#endif
};

// By its word: a raw buffer's, and a constant buffer's. SHIFT_BY_JUMP: the shift is read behind a jump, only for a view
// not in the heap; faster on the card in the programs that say so, slower in the others, as is HOLDS_EVERY_OFFSET above.
View raw_view(uint word)
{
    const bool in_heap = word >> 31u != 0u;
    View v;
    v.slot = min(in_heap ? HEAP_VIEW_SLOT : word, NULL_VIEW_SLOT);
#ifdef SHIFT_BY_JUMP
    v.base = in_heap ? word << 4u : t_shifts.Load(min(word, SHIFT_MAX_SLOT) << 2u);
#else
    v.base = select(in_heap, word << 4u, t_shifts.Load(min(word, SHIFT_MAX_SLOT) << 2u));
#endif
    return v;
}

View constant_view(uint word)
{
    const bool in_heap = word >> 31u != 0u;
    View v;
    v.slot = min(in_heap ? HEAP_VIEW_SLOT : word, NULL_VIEW_SLOT);
    v.base = in_heap ? word << 4u : 0u;
    return v;
}

// Where an attribute of vertex `i` lies, by the word that describes it: its form, stride and first byte.
uint attribute(uint form, uint i)
{
    return (form >> 3u & 60u) * i + (form >> 7u & 0x1fffffcu);
}

// Four bytes as a colour, and a vertex's: four bytes, or four floats.
float4 colour_in(uint bits)
{
    return float4(bits & 255u, bits >> 8u & 255u, bits >> 16u & 255u, bits >> 24u) * 0.00392156886f;
}

float4 colour_of(ByteAddressBuffer b, uint form, uint i)
{
    const uint at = attribute(form, i);
    float4 colour;
    [branch]
    if ((form & 15u) == 6u)
        colour = colour_in(b.Load(at));
    else
        colour = b.Load<float4>(at);
    return colour;
}

float3 cross_of(float3 a, float3 b)
{
    return mad(a.yzx, b.zxy, -(a.zxy * b.yzx));
}

// 0 for no vector, as the console's multiply (0 times anything is 0) leaves it.
float3 unit(float3 v)
{
    const float d = mad(v.z, v.z, mad(v.x, v.x, v.y * v.y));
    return v * select(d == 0.0f, 0.0f, rsqrt(d));
}

// a * b + c for places. A shape painted over its own depth has to put every corner on the same spot to the last bit,
// so it rounds as often as the title's depth program does: after the multiply and after the add, or once.
#ifdef ROUNDS_TWICE
float3 onto(float3 a, float3 b, float3 c) { precise const float3 m = a * b, r = m + c; return r; }
float4 onto(float4 a, float4 b, float4 c) { precise const float4 m = a * b, r = m + c; return r; }
#else
float3 onto(float3 a, float3 b, float3 c) { return mad(a, b, c); }
float4 onto(float4 a, float4 b, float4 c) { return mad(a, b, c); }
#endif

// A place through a matrix of four rows from `at` on (a fixed one), the last one added, or times the place's fourth number.
float4 through(ByteAddressBuffer b, View v, uint at, float3 p)
{
    precise const float4 r = onto(b.Load<float4>(v.fixed(at + 32u)), p.zzzz,
                                  onto(b.Load<float4>(v.fixed(at + 16u)), p.yyyy, b.Load<float4>(v.fixed(at)) * p.x)) + b.Load<float4>(v.fixed(at + 48u));
    return r;
}

float4 through(ByteAddressBuffer b, View v, uint at, float4 p)
{
    precise const float4 r = onto(b.Load<float4>(v.fixed(at + 48u)), p.wwww,
                                  onto(b.Load<float4>(v.fixed(at + 32u)), p.zzzz, onto(b.Load<float4>(v.fixed(at + 16u)), p.yyyy, b.Load<float4>(v.fixed(at)) * p.x)));
    return r;
}

// Four rows of four read at once, and a place through them.
struct Four
{
    float4 x, y, z, w;

    float4 through(float4 p) { precise const float4 r = onto(w, p.wwww, onto(z, p.zzzz, onto(y, p.yyyy, x * p.x))); return r; }
    float4 through(float3 p) { precise const float4 r = onto(z, p.zzzz, onto(y, p.yyyy, x * p.x)) + w; return r; }
    float3 turned(float3 v) { return mad(z.xyz, v.z, mad(y.xyz, v.y, x.xyz * v.x)); }
};

Four four_at(ByteAddressBuffer b, View v, uint at)
{
    Four m;
    m.x = b.Load<float4>(v.fixed(at));
    m.y = b.Load<float4>(v.fixed(at + 16u));
    m.z = b.Load<float4>(v.fixed(at + 32u));
    m.w = b.Load<float4>(v.fixed(at + 48u));
    return m;
}

// The direction at a place of the unfolded octahedron (each -1 to 1).
float3 unfolded(float2 e)
{
    const float z = 1.0f - abs(e.x) - abs(e.y), below = saturate(-z);
    const float3 v = float3(e + select(e >= 0.0f, -below, below), z);
    return v * rsqrt(mad(v.z, v.z, mad(v.x, v.x, v.y * v.y)));
}

// A direction in 30 bits, each -1 to 1.
float3 direction_in(uint bits)
{
    return mad(float3(bits & 1023u, bits >> 10u & 1023u, bits >> 20u & 1023u) * 0.000977517106f, 2.0f, -1.0f);
}

// The side of the third axis such a direction brings along in its last two bits.
float side_in(uint bits)
{
    return mad(float(bits >> 30u) * 0.333333343f, 2.0f, -1.0f);
}

// Places from the camera go by cells of 32 metres, for the bits: the cell the camera is in, and a place from it.
float2 camera_cell(uint word)
{
    return float2(int2(word << 16u, word) >> 16u);
}

float2 from_camera(float2 place, float2 camera, float2 cell)
{
    const float2 own = trunc(place * 0.03125f);
    return mad(32.0f, own - cell, mad(-32.0f, own, place - camera));
}

// The meshlets of a mesh: how many there are and how many triangles, then 16 bytes each behind the first twelve (how
// many vertices and triangles less one, and where they begin), then the triangles' corners, then the vertices' numbers.
struct Meshlets
{
    View view;
    uint2 header;

    uint count() { return header.x & 0x1ffffu; }
    uint corners_at() { return (header.x << 4u & 0x1ffff0u) | 12u; }
    uint2 head(uint meshlet) { return view.buffer().Load2(view.at(meshlet << 4u | 12u)); }

    // The vertices of a triangle, by their number in the meshlet.
    uint3 corners(uint2 head, uint triangle_)
    {
        const uint place = ((head.x << 1u & 0x10000u) | head.y >> 16u) + triangle_;
        const uint packed = view.buffer().Load(view.fixed(corners_at() + (place << 2u)));
        return uint3(packed, packed >> 7u, packed >> 14u) & 127u;
    }
    // The number in the mesh of one of its vertices.
    uint vertex(uint2 head, uint i)
    {
        const uint place = corners_at() + (header.y << 2u) + (((head.x << 2u & 0x10000u) | (head.y & 0xffffu)) + i << 1u);
        const uint pair = view.buffer().Load(view.at(place & 0x7ffffffcu));
        return (place & 2u) != 0u ? pair >> 16u : pair & 0xffffu;
    }
};

Meshlets meshlets_of(uint word)
{
    Meshlets m;
    m.view = raw_view(word);
    m.header = m.view.buffer().Load2(m.view.fixed(0u));
    return m;
}

uint vertices_in(uint head) { return (head & 127u) + 1u; }
uint triangles_in(uint head) { return (head >> 7u & 127u) + 1u; }
