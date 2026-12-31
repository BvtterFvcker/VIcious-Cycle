// What the five lamp ray programs do with a tile of 8 x 8 pixels of the shadow mask once its pixels are known. A tile
// of one light value and one filter class keeps the two; any other takes a place in the shadow atlas, where each of its
// pixels has a word; a tile the filter has to smooth leaves it a record. The tile's first pixel decides (lamp_tile_keep)
// and all lanes store their own pixels (lamp_atlas_corner, lamp_atlas_word).
// Read after trace_shadow_rays.hlsli, for the heap's views and shifted().
#ifndef LAMP_SHADOW_TILE_HLSLI
#define LAMP_SHADOW_TILE_HLSLI

#include "upper_product.hlsli"

// The view slot in the table's list at `at`, 32 a slot.
uint listed_slot(ByteAddressBuffer lists, uint at)
{
    return min(lists.Load<uint>(min((at >> 5u) << 2u, 2147483584u)), 999999u);
}

struct LampTile
{
    uint2 texel;     // the tile's texel in the tile textures
    uint2 place;     // its place among the light's own tiles, the record's second word
    uint light;      // the light's number
    uint places;     // the atlas's places
    uint flags;      // the tile's flags before this pass
    bool wide;       // a pixel asks for the wide filter
    bool filtered;   // the light's shadow is filtered
    bool smooth;     // the tile needs the filter
    bool one_value;  // one light value over the tile
    bool one_class;  // one filter class
    uint value;      // the first pixel's light value and class
    uint kind;
    uint radius;     // the filter's radius
    float variance;  // of the light over the tile
};

// The least distance to a blocker over the tile, 0 where no pixel has one (each gives 10000).
float lamp_tile_reach(float least)
{
    return (10000.0f < least || 10000.0f > least) ? least : 0.0f;
}

// The filter's radius: the reach, no less than `floor_wide` where the wide filter is asked for, over the least class.
uint lamp_tile_radius(bool one_value, float reach, bool wide, float floor_wide, uint least_kind)
{
    precise float share = 1.0f / float(max(least_kind, 1u));
    precise float radius = share * (wide ? max(floor_wide, reach) : reach);
    return one_value ? 0u : uint(clamp(radius, 0.0f, 64.0f));
}

// Stores what the tile keeps, each word once, and returns its entry: from 256 up a place in the atlas, else its value.
// `records` is the filter's record list in the table.
uint lamp_tile_keep(ByteAddressBuffer lists, uint table, uint records, LampTile t)
{
    heap_rwtex2d(listed_slot(lists, table + 512u))[t.texel] = asfloat(t.radius).xxxx;
    const uint counters = listed_slot(lists, table + 384u);
    // The least variance worth a place, asked of a tile of one class only.
    uint least = 0u;
    if (t.one_class)
    {
        least = asuint(heap_rwbuf_float(counters)[3u]);
    }
    uint flags = (t.wide ? 2u : 0u) | (t.flags & 16u);
    uint entry = t.value;
    uint kind = t.kind;
    if (t.variance > asfloat(least) && !(t.one_value && t.one_class))
    {
        uint place;
        heap_uav_raw(counters).InterlockedAdd(shifted(counters, 0u), 1u, place);
        if (t.places > place)
        {
            entry = kind = 256u + place;
            uint before;
            heap_uav_raw(counters).InterlockedMax(shifted(counters, 4u), place, before);
            if ((flags & 16u) != 0u && t.filtered && t.smooth)
            {
                uint record;
                heap_uav_raw(counters).InterlockedAdd(shifted(counters, 16u), 1u, record);
                const uint list = listed_slot(lists, table + records);
                heap_uav_raw(list).Store3(shifted(list, min(record * 12u, 2147483584u)),
                    uint3(((t.texel.y << 14u) & 16760832u) | (t.texel.x & 16383u) | (t.radius << 24u), (t.place.y << 16u) | t.place.x, 0u));
                flags |= 1u;
            }
        }
    }
    heap_rwtex2d_float(listed_slot(lists, table + 672u))[t.texel] = asfloat(flags);
    heap_rwtex2d(listed_slot(lists, table + 640u))[t.texel] = asfloat(entry).xxxx;
    heap_rwtex2d(listed_slot(lists, table + 544u))[t.texel] = asfloat(kind).xxxx;
    heap_rwtex2d(listed_slot(lists, table + 480u))[t.texel] = asfloat(t.light).xxxx;
    return entry;
}

// The first pixel of a place in the atlas: 8 x 8 pixels each, in rows of `across`.
uint2 lamp_atlas_corner(uint place, uint across)
{
    const uint row = quotient(place, across);
    return uint2(place - row * across, row) << 3u;
}

// A pixel's word in the atlas: its light in 63rds, above two bits of class.
float4 lamp_atlas_word(uint value, uint kind)
{
    const float light = float(value);
    precise float part = 0.0039215688593685626983642578125f * light;
    return asfloat((uint(mad(63.0f, (light == 0.0f) ? 0.0f : part, 0.5f)) << 2u) | min(kind, 3u)).xxxx;
}

#endif
