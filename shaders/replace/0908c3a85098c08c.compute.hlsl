// 0908c3a85098c08c, compute: the clouds' density field. Each cell of a small volume takes its place on two weather
// pictures, and through a table of height against weather the density of four kinds of cloud: x and y of the first
// picture (the denser of the two), z, w in the lower half, and x of the second picture in the upper half. Each kind is
// then the mean of the cell and of four places round it, where its radius is above 0.
//
// Bindings, those of the translation: the user data's 8 dwords (dwords 4 and 5 the tables), the table lists (t252),
// s0 for the weather pictures, s1 for the table.

#include "view_heap_layout.hlsli"

cbuffer UserData : register(b0, space0)
{
    uint4 ud[2];
};

SamplerState s0 : register(s0, space0);
SamplerState s1 : register(s1, space0);

ByteAddressBuffer table_lists : register(t252, space1);

uint word_at(uint table, uint b) { return table_lists.Load(((table + b) >> 5u) << 2u); }
Texture2D<float4> picture(uint word) { return ResourceDescriptorHeap[min(word, NULL_SLOT)]; }

static const float2 ROUND[4] = { float2(1.0f, 1.0f), float2(-1.0f, 1.0f), float2(-1.0f, -1.0f), float2(1.0f, -1.0f) };

// The densities of one kind at the cell and round it: weather 0 has none and is not looked up. `c`, `t`: the weather.
float mean_density(Texture2D<float4> table, uint kind, float h, bool wide, float c, float4 t)
{
    float sum = 0.0f;
    [branch]
    if ((c > 0.0f) | (wide & any(t > 0.0f)))
    {
        sum = c > 0.0f ? table.SampleLevel(s1, float2(c, h), 0.0f)[kind] : 0.0f;
        if (wide)
        {
            [unroll]
            for (uint i = 0u; i < 4u; ++i)
            {
                const float d = table.SampleLevel(s1, float2(t[i], h), 0.0f)[kind];
                sum += t[i] > 0.0f ? d : 0.0f;
            }
        }
    }
    return wide ? sum * 0.2f : sum;
}

float denser(Texture2D<float4> table, float h, float2 c)
{
    const float d = max(table.SampleLevel(s1, float2(c.x, h), 0.0f).x, table.SampleLevel(s1, float2(c.y, h), 0.0f).y);
    return any(c > 0.0f) ? d : 0.0f;
}

[WaveSize(32)]
[numthreads(4, 4, 4)]
void main(uint3 cell : SV_DispatchThreadID)
{
    const uint title_word = word_at(ud[1].x, 3232u);
    const bool placed = (title_word >> 31u) != 0u;
    const uint title_at = placed ? title_word << 4u : 0u;
    const ByteAddressBuffer title = ResourceDescriptorHeap[min(placed ? HEAP_VIEW_SLOT : title_word, NULL_SLOT)];

    const float3 cell_size = 1.0f / float3(title.Load3(title_at + 2276u));
    const float3 uvw = (float3(cell) + 0.5f) * cell_size;
    const float h = uvw.z;
    const bool lower = h < 0.5f;
    const float2 at = mad(asfloat(title.Load2(title_at + 2840u)), h, uvw.xy);
    const float3 radii = asfloat(uint3(title.Load(title_at + 3012u), title.Load(title_at + 3124u),
        title.Load(title_at + (lower ? 3236u : 3348u))));
    const bool3 wide = !(radii <= 0.0f);

    const Texture2D<float4> table = picture(word_at(ud[1].x, 1984u));
    const Texture2D<float4> weather = picture(word_at(ud[1].x, 2176u));
    const Texture2D<float4> above = picture(word_at(ud[1].x, 1888u));

    // The weather at the cell and round it; places a kind shares with the one before are read once.
    float4 c = saturate(weather.SampleLevel(s0, at, 0.0f));
    if (!lower) c.w = saturate(above.SampleLevel(s0, at, 0.0f).x);
    float4 near[4] = { (float4)0.0f, (float4)0.0f, (float4)0.0f, (float4)0.0f };
    uint i;
    [branch]
    if (wide.x)
    {
        [unroll]
        for (i = 0u; i < 4u; ++i)
            near[i] = saturate(weather.SampleLevel(s0, mad(ROUND[i] * radii.x, cell_size.xy, at), 0.0f));
    }
    [branch]
    if (wide.y & (asuint(radii.y) != asuint(radii.x)))
    {
        [unroll]
        for (i = 0u; i < 4u; ++i)
            near[i].z = saturate(weather.SampleLevel(s0, mad(ROUND[i] * radii.y, cell_size.xy, at), 0.0f).z);
    }
    [branch]
    if (wide.z & (!lower | (asuint(radii.z) != asuint(radii.x))))
    {
        [unroll]
        for (i = 0u; i < 4u; ++i)
        {
            const float2 p = mad(ROUND[i] * radii.z, cell_size.xy, at);
            near[i].w = saturate(lower ? weather.SampleLevel(s0, p, 0.0f).w : above.SampleLevel(s0, p, 0.0f).x);
        }
    }

    float first = 0.0f;
    [branch]
    if (any(c.xy > 0.0f) | (wide.x & any(float4(near[0].xy, near[1].xy) > 0.0f)
        | (wide.x & any(float4(near[2].xy, near[3].xy) > 0.0f))))
    {
        first = denser(table, h, c.xy);
        if (wide.x)
        {
            [unroll]
            for (i = 0u; i < 4u; ++i) first += denser(table, h, near[i].xy);
            first *= 0.2f;
        }
    }
    const float second = mean_density(table, 2u, h, wide.y, c.z, float4(near[0].z, near[1].z, near[2].z, near[3].z));
    const float third = mean_density(table, 3u, h, wide.z, c.w, float4(near[0].w, near[1].w, near[2].w, near[3].w));

    RWTexture3D<float4> field = ResourceDescriptorHeap[min(word_at(ud[1].y, 0u), NULL_SLOT)];
    field[cell] = float4(first, second, lower ? third : 0.0f, lower ? 0.0f : third);
}
