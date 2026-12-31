// Where plain HLSL makes "not a number" and the console does not. The console
// makes a power as log2, then its old multiply (0 times anything is 0), then
// exp2, and a direction as rsqrt times the old multiply: 0 to the power 0 is 1,
// and the direction of nothing is nothing. One such pixel in a light picture
// comes out black, and the history and the upscaler spread it. Every other
// value keeps its bits.

float power(float x, float e)
{
    return x > 0.0f ? exp2(e * log2(x)) : (e == 0.0f ? 1.0f : 0.0f);
}

// The direction of `v`, `none` where its squared length is nothing (below the
// least normal float, which the card may take as 0).
float3 direction(float3 v, float3 none)
{
    return dot(v, v) >= 1.17549435e-38f ? normalize(v) : none;
}

bool finite(float x)
{
    return (asuint(x) & 0x7f800000u) != 0x7f800000u;
}

bool finite(float3 c)
{
    return all((asuint(c) & 0x7f800000u) != 0x7f800000u);
}

// Light still to be worked on: as it is, none where it is no number. The
// exposure is in it, so it may be past what a half float holds.
float3 known(float3 c)
{
    return finite(c) ? c : 0.0f;
}

// Light to be stored: from 0 to what a half float holds, none where it is no
// number.
float3 light(float3 c)
{
    return finite(c) ? clamp(c, 0.0f, 65504.0f) : 0.0f;
}

// A value for a float colour target, as every translated pixel program stores it: what is no number as 0, an
// infinity as the largest half float of its sign.
float4 stored(float4 c)
{
    const uint4 size = asuint(c) & 0x7fffffffu;
    const float4 most = asfloat((asuint(c) & 0x80000000u) | 0x477fe000u);
    return select(size > 0x7f800000u, 0.0f, select(size == 0x7f800000u, most, c));
}
