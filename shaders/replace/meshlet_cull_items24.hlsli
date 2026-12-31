// The culling of meshlets with 24-byte work items: 3b471c122be79b3e and fc5e66f8f873d3bb (last frame's view), and for
// a lamp's view (CULL_LAMP) 764ca63daec9c616 and e8dae012dd07a9ba (last frame's). The console code of each pair is the
// same. The object's matrix comes from the instances or from the frame's own list, and a skinned mesh's meshlet first
// goes through its bone.
//
// User data: ud[1].x table A, .y the counters' stride in bits 0 to 25 (for a lamp bit 27: its planes, bit 28: its
// sphere are tested), .z the slot of the buffer with items, instances and bones;
// ud[2].x the first group of this part of the dispatch.
#define CULL_CAMERA   32u
#define CULL_SCREEN   0u
#define CULL_PYRAMID  64u
#define CULL_LIST     96u
#define CULL_COUNTERS 128u
#define CAMERA_VIEW       12u
#define CAMERA_PROJECTION 76u
#define CAMERA_CLIP       140u
#define CAMERA_PLACE      204u
#define CAMERA_LOOK       220u
#define CAMERA_EYE        232u
#ifdef CULL_LAMP
#define CAMERA_SHELL      244u
#define CAMERA_HULL       260u
#define CAMERA_HULL_COUNT 452u
#endif
#include "meshlet_cull.hlsli"

// The meshlet's bone among the mesh's own, -1 for none: one for the mesh, or a 16-bit number a meshlet.
int bone_of(Rows geometry, uint meshlet)
{
    ByteAddressBuffer g = ResourceDescriptorHeap[geometry.slot];
    const uint4 head = g.Load4(raw_off(geometry.shift, 0u));
    if ((head.x & 0x20000000u) != 0u)
        return int((head.x >> 17u) & 0xfffu);
    const uint at = meshlet * 2u + (((head.x << 4u) & 0x1ffff0u) | 12u) + (head.z << 1u) + (head.y << 2u);
    const uint pair = g.Load(raw_off(geometry.shift, at & ~3u));
    return int((at & 2u) != 0u ? pair : pair << 16u) >> 16;
}

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    const uint2 camera = raw_at(CULL_CAMERA);
    const uint4 frame = asuint(row_at(camera, 0u));   // where the items begin, and the frame's own matrices
    const Rows data = open_rows(ud[1].z & 0x07ffffffu);
    // x the mesh's slot, bits 24 to 27 the tests; y the instance, bits 24 to 29 its size in dwords, 30 and 31 its kind;
    // z where the instances begin; w the first meshlet, bits 16 to 31 the instance's number.
    const uint item_at = frame.x + (group.x + ud[2].x) * 24u;
    const uint4 item = load4(data, item_at);
    const uint2 more = load4(data, item_at + 16u).xy;   // x the list's place, bits 20 to 29 its counter, bit 31 skinned; y the bones
    const bool skinned = int(more.x) < 0;

    const uint meshlet = index + (item.w & 0xffffu);
    const Rows geometry = open_rows(item.x & 0xffffffu);
    ByteAddressBuffer g = ResourceDescriptorHeap[geometry.slot];
    bool keep = (g.Load(raw_off(geometry.shift, 0u)) & 0x1ffffu) > meshlet;
    [branch]
    if (keep)
    {
        const uint object = item.y & 0xffffffu;
        const uint2 place = asuint(row_at(camera, CAMERA_PLACE + 12u).x).xx;
        const uint rows = (item.z << 4u) & 0x0ffffff0u;
        Placement p;
        [branch]
        if ((item.y & 0x40000000u) == 0u)
        {
            const uint at = frame.y + object * 48u;
            p = placement(asfloat(load4(data, at)), asfloat(load4(data, at + 16u)), asfloat(load4(data, at + 32u)));
        }
        else
        {
            uint number = item.w >> 16u;
            const uint packed_size = skinned ? 0u : (item.z >> 22u) & 252u;
            [branch]
            if (packed_size != 0u)
                number = load4(data, number * packed_size + rows).x & (0xffffffffu >> (24u & ~(item.z >> 27u)));
            const uint at = (object << 4u) + number * ((item.y >> 22u) & 252u);
            p = placement(asfloat(load4(data, at)), asfloat(load4(data, at + 16u)), asfloat(load4(data, at + 32u)));
            const float4 eye = row_at(camera, CAMERA_PLACE);
            const int2 eye_grid = grid_place(asuint(eye.w));
            const float2 far_xy = p.t.xy;
            p.t -= eye.xyz;
            // The place is stored on the grid of 32 units, or is one of the world whose own grid place is taken out.
            if ((item.y & 0x80000000u) == 0u)
            {
                const float2 grid = trunc(0.03125f * far_xy);
                p.t.xy = mad(32.0f, grid - float2(eye_grid), mad(-32.0f, grid, p.t.xy));
            }
            else
                p.t.xy += float2((grid_place(load4(data, at + 100u).x) - eye_grid) << 5);
        }

        int bone = 0;
        [branch]
        if (skinned)
        {
            bone = bone_of(geometry, meshlet);
            [branch]
            if (bone >= 0)
            {
                // The mesh's bones in the skeleton: blocks of 16 with a mask of those that are there and how many stand before.
                const uint blocks = (more.y << 4u) & 0x0ffffff0u;
                uint row = uint(bone);
                [branch]
                if (blocks != 0u)
                {
                    const uint b = (((more.y >> 24u) << 8u) | (item.z >> 24u)) + row;
                    const uint block = load4(data, blocks + ((b >> 2u) & 0x3fcu)).x;
                    const uint bit = 1u << (b & 15u);
                    row = b & 0xfffff000u;
                    if ((block & bit) != 0u)
                        row |= (block >> 16u) + countbits(block & (bit - 1u)) + 1u;
                }
                const uint at = rows + row * 48u;
                const float4 b0 = asfloat(load4(data, at));
                const float4 b1 = asfloat(load4(data, at + 16u));
                const float4 b2 = asfloat(load4(data, at + 32u));
                Placement q;
                q.x = to_world(p, float3(b0.x, b1.x, b2.x));
                q.y = to_world(p, float3(b0.y, b1.y, b2.y));
                q.z = to_world(p, float3(b0.z, b1.z, b2.z));
                q.t = to_world(p, float3(b0.w, b1.w, b2.w)) + p.t;
                p = q;
            }
        }

        // (a meshlet without a bone is kept as it is)
        uint tests = item.x >> 24u;
#ifdef CULL_LAMP
        tests |= ((ud[1].y >> 27u) & 3u) << 8u;
#endif
        [branch]
        if (bone >= 0 && (tests & 775u) != 0u)
        {
            const uint3 packed = g.Load3(raw_off(geometry.shift, meshlet * 16u + 12u + 4u));
            keep = meshlet_visible(p, g.Load(raw_off(geometry.shift, meshlet * 16u + 12u)), packed.yz, tests, (tests & 8u) != 0u, camera);
        }
    }
    append(keep, (item.w & 0xffff0000u) | meshlet, more.x & 0xfffffu, ((more.x >> 20u) & 1023u) * (ud[1].y & 0x3ffffffu));
}
