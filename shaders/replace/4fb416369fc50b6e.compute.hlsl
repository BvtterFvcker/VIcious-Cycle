// 4fb416369fc50b6e, compute: the culling of meshlets with 16-byte work items. The program that writes the items has
// placed the object and chosen its tests.
//
// User data: ud[1].x table A, .y the first item, .z the counters' stride in bits 0 to 25, bit 26 the cone test along
// the look; ud[2].y the first group of this part of the dispatch.
#define CULL_CAMERA   192u
#define CULL_SCREEN   32u
#define CULL_PYRAMID  96u
#define CULL_LIST     128u
#define CULL_COUNTERS 160u
#define CAMERA_VIEW       0u
#define CAMERA_PROJECTION 64u
#define CAMERA_CLIP       352u
#define CAMERA_PLACE      208u
#define CAMERA_LOOK       160u
#include "meshlet_cull.hlsli"

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    // x the mesh's slot, bits 21 to 23 the tests; y the instances' slot, bit 21 whether they are 64 bytes apart, bits
    // 22 to 31 the counter's low bits; z the instance, bits 24 to 31 the counter's high bits; w the first meshlet, bits
    // 16 to 31 the instance's number.
    const uint2 items = raw_at(64u);
    ByteAddressBuffer item_buf = ResourceDescriptorHeap[items.x];
    const uint4 item = item_buf.Load4(raw_off(items.y, (ud[1].y + group.x + ud[2].y) << 4u));
    const uint counter = ((item.z >> 24u) << 10u) | (item.y >> 22u);
    const uint counter_off = counter * (ud[1].z & 0x3ffffffu);
    Buffer<uint> bases = ResourceDescriptorHeap[min(table_word(0u), NULL_VIEW_SLOT)];
    const uint list_base = bases[min(counter, MAX_ELEMENT)];
    // A list without a place: its counter takes 64 all the same.
    [branch]
    if (list_base == 0xffffffffu)
    {
        if (index == 0u)
        {
            const uint2 view = raw_at(CULL_COUNTERS);
            RWByteAddressBuffer counters = ResourceDescriptorHeap[view.x];
            counters.InterlockedAdd(raw_off(view.y, counter_off), 64u);
        }
        return;
    }

    const uint meshlet = index + (item.w & 0xffffu);
    const uint mesh = min(item.x & 0x1fffffu, VIEW_TITLE_LIMIT);
    ByteAddressBuffer g = ResourceDescriptorHeap[mesh];
    const uint shift = t_shifts.Load(mesh << 2u);
    const uint tests = item.x >> 21u;
    bool keep = (g.Load(raw_off(shift, 0u)) & 0x1ffffu) > meshlet;
    [branch]
    if (keep && (tests & 7u) != 0u)
    {
        const Rows instances = open_rows(item.y & 0x1fffffu);
        const uint at = (item.z & 0xffffffu) << ((item.y & 0x200000u) != 0u ? 6u : 4u);
        Placement p = placement(asfloat(load4(instances, at)), asfloat(load4(instances, at + 16u)), asfloat(load4(instances, at + 32u)));
        const uint2 camera = raw_at(CULL_CAMERA);
        const float4 eye = row_at(camera, CAMERA_PLACE);
        const float2 grid = trunc(0.03125f * p.t.xy);
        p.t -= eye.xyz;
        p.t.xy = mad(32.0f, grid - float2(grid_place(asuint(eye.w))), mad(-32.0f, grid, p.t.xy));
        const uint4 head = g.Load4(raw_off(shift, meshlet * 16u + 12u));
        keep = meshlet_visible(p, head.x, head.zw, tests, ((tests | (ud[1].z >> 23u)) & 8u) != 0u, camera);
    }
    append(keep, (item.w & 0xffff0000u) | meshlet, (list_base << 4u) & 0x7fff0u, counter_off);
}
