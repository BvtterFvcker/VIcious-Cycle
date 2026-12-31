// What the programs of gathered light share (probe_gather.hlsli, 34fb51b8a0312e82.compute.hlsl): the user data and
// the tables, how a view is opened from its table word (README, "Descriptors"), normals and light packed to bits.
#ifndef GI_COMMON_HLSLI
#define GI_COMMON_HLSLI

#include "finite.hlsli"
#include "view_heap_layout.hlsli"

cbuffer UserData : register(b0, space0)
{
    uint4 ud[2];
};

ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);

SamplerState s0 : register(s0, space0);
SamplerState s1 : register(s1, space0);

static const uint LAST_SHIFT = 2097151u;
static const uint LAST_BYTE = 2147483584u;
static const uint LAST_ELEMENT = 134217727u;

// The byte in the table lists where a view table's words begin; the view at byte b of the table is word b / 32.
uint table_at(uint table) { return (table >> 5u) << 2u; }
uint word_at(uint table, uint b) { return table_lists.Load(table + (b >> 3u)); }

Texture2D<float4> picture(uint word) { return ResourceDescriptorHeap[min(word, NULL_SLOT)]; }
RWTexture2D<float4> target(uint word) { return ResourceDescriptorHeap[min(word, NULL_SLOT)]; }
Buffer<float4> elements(uint word) { return ResourceDescriptorHeap[min(word, NULL_SLOT)]; }

ByteAddressBuffer open_constants(uint word, out uint base)
{
    const bool placed = (word >> 31u) != 0u;
    base = placed ? word << 4u : 0u;
    return ResourceDescriptorHeap[min(placed ? HEAP_VIEW_SLOT : word, NULL_SLOT)];
}

uint constant_at(uint base, uint offset) { return min(base + offset, LAST_BYTE); }

ByteAddressBuffer open_raw(uint word, out uint base)
{
    const bool placed = (word >> 31u) != 0u;
#ifdef SHIFT_BY_JUMP  // (the shift read only for a view of its own; faster on the card in the program that says so)
    base = placed ? word << 4u : view_shifts.Load(min(word, LAST_SHIFT) << 2u);
#else
    base = select(placed, word << 4u, view_shifts.Load(min(word, LAST_SHIFT) << 2u));
#endif
    return ResourceDescriptorHeap[min(placed ? HEAP_VIEW_SLOT : word, NULL_SLOT)];
}

uint raw_at(uint base, uint offset)
{
    const uint sum = base + offset;
    return min(sum < base ? offset : sum, LAST_BYTE);
}

float3 octahedron_normal(float2 e)
{
    const float nz = 1.0f - abs(e.x) - abs(e.y);
    const float t = saturate(-nz);
    return normalize(float3(e + select(e >= 0.0f, -t, t), nz));
}

// A normal kept as two 12-bit octahedron places in the three bytes of a colour.
float3 stored_normal(float3 rgb)
{
    const uint3 n8 = uint3(255.0f * rgb);
    const uint n24 = n8.x | (n8.y << 8u) | (n8.z << 16u);
    return octahedron_normal(mad(0.000488400517f, float2(n24 & 4095u, (n24 >> 12u) & 4095u), -1.0f));
}

// The colour's three 9-bit parts under one 5-bit exponent.
uint pack_shared_exponent(float3 rgb)
{
    const float3 c = min(max(rgb, 0.0f), 65408.0f);
    const float most = max(1.52587891e-05f, max(c.x, max(c.y, c.z)));
    const uint e = (asuint(most) + 125845504u) & 2139095040u;
    const float bias = asfloat(e);
    return ((e << 4u) + 268435456u) | (asuint(bias + c.z) << 18u) | (asuint(bias + c.y) << 9u)
        | (asuint(bias + c.x) & 511u);
}

float3 unpack_shared_exponent(uint w)
{
    const float scale = exp2((float)((int)(w >> 27u) - 24));
    return float3(w & 511u, (w >> 9u) & 511u, (w >> 18u) & 511u) * scale;
}

// The three parts, 6, 5 and 5 bits, of a 16-bit word.
float3 unpack_655(uint w)
{
    return float3(saturate((float)(w & 63u) * 0.0158730168f), saturate((float)((w >> 6u) & 31u) * 0.0322580636f),
        saturate((float)((w >> 11u) & 31u) * 0.0322580636f));
}

#endif
