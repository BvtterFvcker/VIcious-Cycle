// What the G-buffer pixel programs share: the views behind the descriptor tables, the frame's dither, the cut of
// the interpolated halves and the motion output. USER_ZERO is defined before this file (user_rows.hlsli).
#include "user_rows.hlsli"

ByteAddressBuffer t_tables : register(t252, space1);   // the tables' lists of view slots
ByteAddressBuffer t_shifts : register(t253, space1);   // per slot, the raw view's shift

static const uint VIEW_TITLE_LIMIT = 606782u;
static const uint HEAP_VIEW_SLOT   = 606783u;
static const uint NULL_VIEW_SLOT   = 999999u;
static const uint SHIFT_MAX_SLOT   = 2097151u;
static const uint RAW_MAX_OFFSET   = 2147483584u;

uint table_word(uint table_base, uint byte_off)
{
    return t_tables.Load(((table_base + byte_off) >> 5u) << 2u);
}

uint view_slot(uint table_base, uint byte_off)
{
    return min(table_word(table_base, byte_off), NULL_VIEW_SLOT);
}

// A constant buffer view of a table, and where the title's begins in it.
ByteAddressBuffer open_cbv(uint table_base, uint byte_off, out uint base_off)
{
    uint w = table_word(table_base, byte_off);
    bool hi = (w >> 31u) != 0u;
    base_off = hi ? (w << 4u) : 0u;
    return ResourceDescriptorHeap[min(hi ? HEAP_VIEW_SLOT : w, NULL_VIEW_SLOT)];
}

// A raw buffer view of a table, and where the title's begins in it.
ByteAddressBuffer open_raw(uint table_base, uint byte_off, out uint base_off)
{
    uint w = table_word(table_base, byte_off);
    bool hi = (w >> 31u) != 0u;
    base_off = select(hi, w << 4u, t_shifts.Load(min(w, SHIFT_MAX_SLOT) << 2u));
    return ResourceDescriptorHeap[min(hi ? HEAP_VIEW_SLOT : w, NULL_VIEW_SLOT)];
}

// An offset worked out from data can be anything: a sum past the end of 32 bits leaves it alone, and none reaches
// past 2 GB. A place fixed in the program needs neither: a view begins 15 bytes into its buffer at the most, or
// with its whole block below 2 GB in the heap.
uint raw_off(uint base_off, uint off)
{
    return min(max(off, base_off + off), RAW_MAX_OFFSET);
}

uint fixed_off(uint base_off, uint off)
{
    return base_off + off;
}

// The two halves of a dword.
float half_lo(uint v) { return f16tof32(v); }
float half_hi(uint v) { return f16tof32(v >> 16u); }

// The console interpolates its packed values in half precision, toward zero: a float with the bits a half does not
// have cleared. (Below 2^-14 a half has fewer still; what is left there is under 2^-24.)
float4 cut_to_half(float4 v)
{
    return asfloat(asuint(v) & 0xffffe000u);
}

// 1 / sqrt(d) for the direction of a vector with the squared length d: 0 for no vector, which the console's
// multiply (0 times anything is 0) leaves as it is.
float direction_scale(float d)
{
    return d == 0.0f ? 0.0f : rsqrt(d);
}

// This frame's dither at a pixel, 0 to 1. The frame's number counts to 64.
float frame_noise(uint frame_index, float2 pixel)
{
    const float phase = float((frame_index + 9u) & 63u);
    const float x = mad(5.58823776f, phase, pixel.x);
    const float y = mad(5.58823776f, phase, pixel.y);
    return frac(52.9829178f * frac(mad(0.0671105608f, x, 0.00583714992f * y)));
}

// Whether `b` holds for a pixel of the quad.
bool quad_any(bool b)
{
    uint any = b ? 1u : 0u;
    any |= QuadReadAcrossX(any);
    any |= QuadReadAcrossY(any);
    return any != 0u;
}

// A value for the half-float motion target, which the next frame reads: what is no number as 0, the rest within
// what a half holds (the place in the last frame is divided by that frame's w, which can be 0).
float2 motion_out(float2 v)
{
    return select(isnan(v), 0.0f, clamp(v, -65504.0f, 65504.0f));
}
