// The cards of the far trees, one shape for each. BLENDS, defined before this file: where the tree itself takes over,
// how far it has (the pixels then go to the colour the tree has there).
//
// User data: ud[2].x table A, .y table B, ud[3].y how the draw is cut into groups (work_of_whole). The vertices'
// bytes at the root view t3.
//
// A card stands for a whole tree: a picture of it from each of 8 by 8 directions of the half sphere above it. The card
// is turned to the look and brought forward by the tree's size, so that it covers the tree. Each corner carries, for
// the three pictures next to the look, where the look through it meets that picture's plane: at the tree's middle and
// at its front; the pixel finds the leaves' depth between the two.
//
// The console asks those meetings of three planes that all pass through the corner itself, a dot product, a division
// and a product each, and gets the corner back: they are the corner here, once for all three. What it stores as their
// distance from the corner (TEXCOORD6) is the rounding of that, millionths of the tree's size: 0 here.
//
// The detail picture's steps go by the next power of two; for a tree so near that its step is 1 the console shifts by
// -1 and divides by 0: 1 here.
//
// The group tells the card its own counts, known before any vertex is worked on.
#define USER_ZERO 15
#include "user_rows.hlsli"

ByteAddressBuffer t_tables : register(t252, space1);     // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);     // per slot, the raw view's shift
ByteAddressBuffer t_vertices : register(t3, space1);

#include "mesh_views.hlsli"
#include "static_mesh.hlsli"

static const uint GONE = 0x00cdffffu;   // a card's word in the list where its tree is not drawn so

struct Vertex
{
    noperspective float4 pos : SV_Position;
    linear float4 tc1 : TEXCOORD1;            // last frame's place, in pixels
    linear float4 col1 : COLOR1;              // tint, how much of the tree is there yet
    linear float4 tc2 : TEXCOORD2;            // the place's w, the tree's turn, the place in the detail picture
    linear float4 tc3 : TEXCOORD3;            // where the look meets the first picture: at the middle, at the front
    linear float4 tc4 : TEXCOORD4;            // the second
    linear float4 tc5 : TEXCOORD5;            // the third
    linear float3 tc6 : TEXCOORD6;
#ifdef BLENDS
    linear float tc10 : TEXCOORD10;           // how far the tree itself has taken over
#endif
    nointerpolation float4 tc7 : TEXCOORD7;   // the pictures' weights, the tree's depth
    nointerpolation uint3 tc8 : TEXCOORD8;    // the pictures' numbers
#ifdef BLENDS
    nointerpolation float tc11 : TEXCOORD11;  // where between its two colours that tree is
#endif
    nointerpolation float4 tc9 : TEXCOORD9;   // the kind of tree
};

// A picture's axes: right and up in it, for the direction it was taken from and the tree's own axis upright.
struct Picture
{
    float3 right, up;

    float4 meet(float3 middle, float3 front, float2 size)
    {
        return float4(float2(dot(middle, right), dot(middle, up)) * size, float2(dot(front, right), dot(front, up)) * size) + 0.5f;
    }
};

Picture picture_of(float3 direction, float3 upright)
{
    Picture p;
    p.right = unit(cross_of(upright, direction));
    p.up = cross_of(p.right, direction);
    return p;
}

// The direction of the picture in a column and a row of the eight.
float3 direction_of(float2 cell)
{
    const float2 side = float2(cell.x - cell.y, cell.x + cell.y) * 0.142857149f + float2(0.0f, -1.0f);
    const float3 d = float3(side, mad(1.14285719f, 1.0f - abs(side.x) - abs(side.y), -0.142857149f));
    return unit(d);
}

#ifdef BLENDS
// The chance number, 0 to 1, that a tree's own colour goes by: from the draw, or from where the tree stands.
float chance_of(uint2 given, float3 place)
{
    uint n = given.y;
    if ((given.x & 1u) == 0u)
    {
        uint3 k = uint3(int3(place * 10.0f)) * 0x915f77f5u + 0x3c6ef35fu;
        k.x += k.y * k.z;
        k.y += k.x * k.z;
        k.z += k.x * k.y;
        k ^= k >> 16u;
        n = k.x + k.y * k.z;
    }
    n = (n & 0xffffffu) * 0x00c083c5u + 0x3c6ef35fu;
    n ^= n >> 12u;
    n = (n & 0xffffffu) * 0x00c083c5u + 0x4cdf5a75u;
    n ^= n >> 12u;
    n = (n & 0xffffffu) * 0x00c083c5u + 0x61c88639u;
    return float((n & 0xffffffu) ^ n >> 12u) * 5.96046448e-8f;
}

// How far the trees themselves have taken over at `p` (from the camera): the view is cut into cells, each with a list
// of the rounded boxes it meets; the most any of them gives.
float taken_over(uint table, ByteAddressBuffer camera_bytes, View camera, float3 forward, float3 p)
{
    const View grid = raw_view(table_word(table, 0x7a0u));
    const ByteAddressBuffer grid_bytes = grid.buffer();
    const float4 across = grid_bytes.Load<float4>(grid.at(0x28u));
    const float3 deep = grid_bytes.Load<float3>(grid.at(0x38u));   // the nearest, what to take off, the last
    const float per_step = grid_bytes.Load<float>(grid.at(0x48u));
    const View reaches = raw_view(table_word(table, 0x160u));
    const float reach = reaches.buffer().Load<float>(reaches.at(grid_bytes.Load(grid.at(0x80u)) * 72u + 20u)) * 0.5f;

    const float4 clip = through(camera_bytes, camera, 0x160u, p);
    const float2 on_screen = saturate(mad(clip.xy * rcp(clip.w), float2(0.5f, -0.5f), 0.5f)) * across.xy * across.zw;
    const float layer = clamp(mad(log2(max(deep.x, -dot(p, forward))), per_step, -deep.y), 0.0f, deep.z);
    Texture3D<float4> cells = ResourceDescriptorHeap[table_word(table, 0xec0u)];
    const uint cell = asuint(cells.Load(int4(int3(float3(on_screen, layer)) & 1023, 0)).x);

    const View list = raw_view(table_word(table, 0xb80u)), boxes = raw_view(table_word(table, 0x2a0u));
    const ByteAddressBuffer list_bytes = list.buffer(), box_bytes = boxes.buffer();
    float most = 0.0f;
    const uint end = (cell & 0xfffffu) + (cell >> 20u);
    for (uint i = cell & 0xfffffu; i < end && most < 1.0f; ++i)
    {
        const uint box = list_bytes.Load(list.at(i << 2u)) * 48u;
        const uint4 b0 = box_bytes.Load4(boxes.at(box));
        const uint3 b1 = box_bytes.Load3(boxes.at(box + 16u));
        const float3 from = p - f16tof32(uint3(b0.x, b0.x >> 16u, b0.y));
        // (each axis has a size for either side)
        const uint3 size = uint3(b0.w, b1.xy);
        const float3 scaled = from * f16tof32(select(from < 0.0f, size >> 16u, size));
        most = max((sqrt(dot(scaled, scaled)) + reach - f16tof32(b1.z)) * (f16tof32(b0.z) * 100.0f), most);
    }
    return saturate(most);
}
#endif

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex,
          out indices uint3 triangles[128], out vertices Vertex vertices[128])
{
    const uint2 tables = user_row(2u).xy;
    // Table B: the draw's record, the instances' records, the meshlets, the screen; the instances' words; the camera.
    const uint b_list = tables.y >> 5u << 2u;
    const uint4 b_words = t_tables.Load4(b_list + 4u);
    const uint3 b_more = t_tables.Load3(b_list + 20u);

    const Work work = work_of_whole(meshlets_of(b_words.z), tables.x, user_row(3u).y, group.x, lane);
    SetMeshOutputCounts(work.vertices, work.triangles);
    if (lane < work.triangles)
        triangles[lane] = work.corners;
    if (lane >= work.vertices)
        return;

    // The corner of its card, and the card's word: which tree, how much of it is there.
    const uint corner = work.vertex, card = (corner >> 2u) + (work.instance << 4u);
    Vertex v = (Vertex)0;
    const View draw = raw_view(b_words.x), records = raw_view(table_word(tables.x, 0xb20u));
    const uint record = records.buffer().Load(records.at((draw.buffer().Load(draw.at(0x14u)) * 48u) | 8u));
    const uint trees = record >> 16u;
    const View words = raw_view(b_more.x);
    uint word_bytes;
    words.buffer().GetDimensions(word_bytes);
    const uint word = card < (max(word_bytes, words.base) - words.base) >> 2u ? words.buffer().Load(words.at(card << 2u)) : GONE;
    [branch]
    if (word == GONE)
    {
        vertices[lane] = v;
        return;
    }
    const float2 at = t_vertices.Load<float2>(attribute(t_vertices.Load(0u), corner) + 4u);

    // The tree: its place in the box of its patch, its two axes, its sizes, its tint, its kind.
    const View tree_view = raw_view(b_words.y), patch_view = raw_view(table_word(tables.x, 0x3a0u));
    const uint4 tree = tree_view.buffer().Load4(tree_view.at((word & 0xffffu) << 4u));
    const ByteAddressBuffer patch_bytes = patch_view.buffer();
    const uint patch_at = trees << 6u;
    const float4 patch0 = patch_bytes.Load<float4>(patch_view.at(patch_at));
    const float4 patch1 = patch_bytes.Load<float4>(patch_view.at(patch_at + 16u));
    const float size_most = patch_bytes.Load<float>(patch_view.at(patch_at + 32u));
    const uint kind = tree.w >> 16u;
    const View kind_view = raw_view(t_tables.Load(tables.x >> 5u << 2u));
    const ByteAddressBuffer kind_bytes = kind_view.buffer();
    const float4 kind0 = kind_bytes.Load<float4>(kind_view.at(kind << 6u));           // middle, size
    const float3 kind1 = kind_bytes.Load<float3>(kind_view.at((kind << 6u) + 24u));   // upright axis, width, height
    const float detail = kind_bytes.Load<float>(kind_view.at((kind << 6u) + 56u));
    const View side_view = raw_view(table_word(tables.x, 0x100u));
    const float3 side = side_view.buffer().Load<float3>(side_view.at(((tree.w >> 8u & 255u) % 72u) * 48u));

    // Rows of the tree's turn: its axes along the world's x, y and z.
    const float3 row_z = unfolded(mad(float2(tree.y >> 16u & 255u, tree.y >> 24u), 0.00784313772f, -1.0f));
    const float3 row_y = unit(cross_of(row_z, side));
    const float3 row_x = cross_of(row_y, row_z);
    const float wide = mad(float(tree.z >> 24u) * 0.00392156886f, size_most - patch1.w, patch1.w);
    const float tall = mad(float(tree.w & 255u) * 0.00392156886f, size_most - patch1.w, patch1.w);
    const float3 grown = float3(wide, wide, tall);
    float3 middle = mad(float3(tree.x & 0xffffu, tree.x >> 16u, tree.y & 0xffffu) * 1.52590219e-5f, float3(patch0.w, patch1.xy), patch0.xyz);
#ifdef BLENDS
    v.tc11 = chance_of(draw.buffer().Load2(draw.at(0x28u)), middle);
#endif
    middle = mad(kind0.z, float3(row_x.z, row_y.z, row_z.z) * grown, middle);
    middle = mad(kind0.y, float3(row_x.y, row_y.y, row_z.y) * grown, middle);
    middle = mad(kind0.x, float3(row_x.x, row_y.x, row_z.x) * grown, middle);

    const View camera = constant_view(b_more.z);
    const ByteAddressBuffer camera_bytes = camera.buffer();
    const float3 to_camera = camera_bytes.Load<float3>(camera.at(0xc0u));   // (its place, negated)
    const float4 camera1 = camera_bytes.Load<float4>(camera.at(0xd0u));     // its place in its cell of 32 metres
    const float2 cell = camera_cell(asuint(camera1.w));

    // The tree from the camera, and the look to it, by cells for the bits.
    const float2 camera_own = trunc(to_camera.xy * -0.03125f);
    const float3 seen = float3(from_camera(middle.xy, camera1.xy, cell), middle.z - camera1.z);
    const float3 from_tree = -to_camera - middle;
    const float3 look = unit(float3(mad(32.0f, camera_own - cell, mad(-32.0f, camera_own, -seen.xy - to_camera.xy - camera1.xy)), from_tree.z));

    // The three pictures next to the look: the look in the tree's axes, folded onto the eight by eight.
    const float3 way = unit(from_tree);
    float3 own = mad(row_z, way.z, mad(row_y, way.y, row_x * way.x));
    own.z = saturate((own.z + 0.0714285746f) * 0.933333337f);
    own = unit(own);
    const float fold = rcp(abs(own.x) + abs(own.y) + own.z);
    const float2 spot = 7.0f * saturate(mad(own.y, fold, mad(float2(own.x, -own.x), fold, 1.0f)) * 0.5f);
    const float2 low = floor(spot), part = spot - low;
    // The half of the cell it lies in: the corner at its right angle, the other two by how far it lies to them.
    const bool upper = part.x + part.y > 1.0f;
    const float2 square = upper ? low + 1.0f : low;
    const float2 along = upper ? 1.0f - part.yx : part;
    const bool turned = along.x < along.y;
    const float2 nearer = low + (turned ? float2(0.0f, 1.0f) : float2(1.0f, 0.0f));
    const float2 farther = low + (turned ? float2(1.0f, 0.0f) : float2(0.0f, 1.0f));
    const float most = max(along.x, along.y), least = min(along.x, along.y), rest = 1.0f - along.y - along.x;
    // In the order of their weights.
    const bool square_first = most < rest, farther_last = least < min(most, rest);
    const float2 cell0 = square_first ? square : nearer, other = square_first ? nearer : square;
    const float2 cell1 = farther_last ? other : farther, cell2 = farther_last ? farther : other;
    const float weight0 = max(most, rest), weight1 = max(least, min(most, rest));

    // The heaviest takes more, far away and at the rim of the eight by eight.
    const View globals = constant_view(table_word(tables.x, 0x17c0u));
    const float4 sharp = globals.buffer().Load<float4>(globals.at(16u));
    const float by_distance = saturate(mad(sqrt(dot(from_tree, from_tree)), sharp.x, sharp.y));
    const float rim = max(abs(spot.x - 3.5f), abs(spot.y - 3.5f));
    const float more = mad(sharp.w - sharp.z, by_distance, sharp.z) * 0.285714298f * (weight0 - 0.333333343f) * rim;
    float3 weights;
    weights.x = saturate(weight0 + more);
    weights.y = saturate(mad(more, -0.5f, weight1));
    weights.z = saturate(saturate(1.0f - (weight0 + more)) - weights.y);

    // The card's corner: across the look and along the tree's upright axis, then forward along the look through it.
    const uint axis = asuint(kind1.x) >> 16u & 255u;
    const float3 upright = axis == 0u ? float3(row_x.x, row_y.x, row_z.x) : axis == 1u ? float3(row_x.y, row_y.y, row_z.y) : float3(row_x.z, row_y.z, row_z.z);
    const float2 size = kind0.w * float2(wide, tall);
    const float3 across = unit(cross_of(look, upright));
    const float3 up = cross_of(across, look);
    const float2 to_corner = float2(at.y * (2.0f * kind1.y) * size.x, -2.0f * at.x * kind1.z * size.y);
    const float3 out_to = mad(up, to_corner.y, across * to_corner.x);
    const float3 P = seen + out_to;
    const float3 forward = camera_bytes.Load<float3>(camera.at(0xa0u));
    const float depth = dot(forward * forward, size.xxy);
#ifdef BLENDS
    // (the corner on the tree's own axes, whatever the look)
    v.tc10 = taken_over(tables.x, camera_bytes, camera, forward,
                        mad(to_corner.x, float3(row_x.x, row_y.x, row_z.x), mad(to_corner.y, float3(row_x.z, row_y.z, row_z.z), seen)));
#endif
    const float P_length = length(P);
    const float3 ray = P * rcp(P_length);
    const float ahead = depth * rcp(-dot(ray, unit(forward)));
    const float3 placed = P - (abs(ahead) < P_length ? ahead * ray : 0.0f);
    const float4 pos = through(camera_bytes, camera, 0x160u, placed);
    const float4 last = through(camera_bytes, camera, 0x1a0u, placed);
    const View screen = raw_view(b_words.w);
    const float2 screen_size = screen.buffer().Load<float2>(screen.at(0x44u));

    // Where the look through the corner meets the three pictures, from the tree's middle: there, and at its front.
    const float2 to_picture = rcp(kind1.yz * float2(wide, tall) * (2.0f * kind0.w));
    const float3 front = out_to - depth * ray;
    const float3 d0 = direction_of(cell0), d1 = direction_of(cell1), d2 = direction_of(cell2);
    v.tc3 = picture_of(float3(dot(row_x, d0), dot(row_y, d0), dot(row_z, d0)), upright).meet(out_to, front, to_picture);
    v.tc4 = picture_of(float3(dot(row_x, d1), dot(row_y, d1), dot(row_z, d1)), upright).meet(out_to, front, to_picture);
    v.tc5 = picture_of(float3(dot(row_x, d2), dot(row_y, d2), dot(row_z, d2)), upright).meet(out_to, front, to_picture);

    // The detail picture: by powers of two of the pixels in the tree's depth.
    const float zoom = camera_bytes.Load<float>(camera.at(0x54u));
    const uint steps = uint(max(0.0f, 2.0f * pos.w * rcp(zoom) * rcp(depth)));
    const float next = steps > 1u ? float(2u << firstbithigh(steps - 1u)) : 1.0f;
    const float2 on_card = mad(v.tc5.xy, weights.z, mad(v.tc4.xy, weights.y, mad(v.tc3.xy, weights.x, -0.5f)));

    v.pos = pos;
    v.tc1 = float4(last.xy * float2(0.5f, -0.5f) * screen_size, last.zw);
    v.col1 = float4(tree.zzz >> uint3(0u, 8u, 16u) & 255u, word >> 16u & 255u) * 0.00392156886f;
    v.tc2 = float4(pos.w, atan2(row_y.x, row_x.x), on_card * (15.0f * detail) * rcp(next));
    v.tc7 = float4(weights, 2.0f * depth);
    v.tc8 = uint3(mad(float3(cell0.y, cell1.y, cell2.y), 8.0f, float3(cell0.x, cell1.x, cell2.x)));
    v.tc9.x = float(kind);
    vertices[lane] = v;
}
