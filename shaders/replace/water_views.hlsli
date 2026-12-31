// The views and the arithmetic of the three marches through water (water_transmission.hlsli) and of the one with the
// camera under it (926c46bab3b86bd6). The numbers behind the samplers are the console's descriptors.
#ifndef WATER_VIEWS_HLSLI
#define WATER_VIEWS_HLSLI

#include "finite.hlsli"
#include "half_bits.hlsli"
#include "upper_product.hlsli"
#define P precise

#ifdef TV_TILED_LOCAL_LIGHTS
cbuffer UserData : register(b0, space0) { uint4 ud[3]; };
#else
cbuffer UserData : register(b0, space0) { uint4 ud[2]; };
#endif

ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);

SamplerState samp_a : register(s0, space0);              // 0x92, 0x00c00000, 0x14000000, 0
SamplerState samp_b : register(s1, space0);              // 0x92, 0x00c00000, 0x14500000, 0
SamplerState samp_e : register(s2, space0);              // 0, 0x00c00000, 0x18500000, 0
SamplerState samp_d : register(s3, space0);              // 0x1b6, 0x00c00000, 0x18500000, 0
SamplerComparisonState samp_f : register(s4, space0);    // 0x3092, 0x00c00000, 0x18500000, 0
SamplerState samp_c : register(s5, space0);              // 0x92, 0x00c00000, 0x18500000, 0

static const uint NULL_SLOT = 999999u;
static const uint HEAP_VIEW_SLOT = 606783u;
static const uint TITLE_LIMIT = 606782u;
static const uint MAX_BYTE = 2147483584u;
static const uint MAX_ELEMENT = 134217727u;

// ---- views ----
uint entry(uint table, uint b) { return table_lists.Load(((table + b) >> 5u) << 2u); }   // below 2^29: no bound
uint tbl_a(uint b) { return entry(ud[1].x, b); }   // table 0 (user-data dword 4, s[4:5])
#ifdef TV_TILED_LOCAL_LIGHTS
// The tile list's view at B+0x40 moves every later view of table 1 one descriptor on.
uint tbl_b(uint b) { return entry(ud[1].y, b < 0x40u ? b : b + 0x20u); }
#else
uint tbl_b(uint b) { return entry(ud[1].y, b); }   // table 1 (user-data dword 5, s[84:85])
#endif

// A constant view (README "Descriptors"): its dwords as raw bytes.
struct Cbv { uint slot; uint base; };
Cbv cbv(uint e)
{
    Cbv c;
    bool placed = (e >> 31u) != 0u;
    c.slot = min(placed ? HEAP_VIEW_SLOT : e, NULL_SLOT);
    c.base = placed ? (e << 4u) : 0u;
    return c;
}
uint cbv_u(Cbv c, uint off)
{
    ByteAddressBuffer b = ResourceDescriptorHeap[c.slot];
    return b.Load(min(c.base + off, MAX_BYTE));
}
float cbv_f(Cbv c, uint off) { return asfloat(cbv_u(c, off)); }

// A buffer view read by scalar loads: a constant view where the word is placed (bit 31), else a raw view
// read at the console's byte offset plus the view's shift (t253).
struct Raw { uint slot; uint shift; };
Raw raw(uint e)
{
    Raw r;
    bool placed = (e >> 31u) != 0u;
    r.slot = min(placed ? HEAP_VIEW_SLOT : e, NULL_SLOT);
    // (the read behind a jump: a view in the heap has no shift to read; faster on the card than both and a choice)
    r.shift = placed ? e << 4u : view_shifts.Load(min(min(e, 2097151u) << 2u, MAX_BYTE));
    return r;
}
uint raw_u(Raw r, uint off)
{
    uint a = off + r.shift;
    ByteAddressBuffer b = ResourceDescriptorHeap[r.slot];
    return b.Load(min(a < r.shift ? off : a, MAX_BYTE));
}
float raw_f(Raw r, uint off) { return asfloat(raw_u(r, off)); }

// Three or four dwords of one 16-byte row in one read. The bound is a row's start: a row past it is its word.
float4 cbv_f4(Cbv c, uint off)
{
    ByteAddressBuffer b = ResourceDescriptorHeap[c.slot];
    uint a = min(c.base + off, MAX_BYTE);
    uint4 v = b.Load4(a);
    return asfloat(a == MAX_BYTE ? v.xxxx : v);
}
float3 cbv_f3(Cbv c, uint off)
{
    ByteAddressBuffer b = ResourceDescriptorHeap[c.slot];
    uint a = min(c.base + off, MAX_BYTE);
    uint3 v = b.Load3(a);
    return asfloat(a == MAX_BYTE ? v.xxx : v);
}
uint4 raw_u4(Raw r, uint off)
{
    uint a = off + r.shift;
    a = min(a < r.shift ? off : a, MAX_BYTE);
    ByteAddressBuffer b = ResourceDescriptorHeap[r.slot];
    uint4 v = b.Load4(a);
    return a == MAX_BYTE ? v.xxxx : v;
}
float4 raw_f4(Raw r, uint off) { return asfloat(raw_u4(r, off)); }
float3 raw_f3(Raw r, uint off) { return raw_f4(r, off).xyz; }

uint heap_index(uint w) { return min((w << 5u) >> 5u, TITLE_LIMIT); }   // s_load_dwordx8 s[6:7] + (w << 5)

// ---- the console's arithmetic ----
float lmul(float a, float b) { P float r = a * b; return (a == 0.0f || b == 0.0f) ? 0.0f : r; }   // v_mul_legacy_f32
float fmin_c(float a, float b) { uint o = asuint(a) | asuint(b); P float r = min(a, b); return (o & 0x7fffffffu) == 0u ? asfloat(o) : r; }
float fmax_c(float a, float b) { uint o = asuint(a) | asuint(b); P float r = max(a, b); return (o & 0x7fffffffu) == 0u ? asfloat(asuint(a) & asuint(b)) : r; }
float med3(float a, float b, float c) { P float lo = min(a, b); P float r = isnan(a) ? min(lo, c) : max(lo, min(max(a, b), c)); return r; }
float fract_c(float x) { P float f = frac(x); return f >= 1.0f ? asfloat(0x3f7fffffu) : f; }
float rcp_c(float x) { P float r = 1.0f / x; return r; }
float sat(float x) { P float r = saturate(x); return r; }
float h_lo(uint w) { return f16tof32(w); }
float h_hi(uint w) { return f16tof32(w >> 16u); }
float ubyte(uint w, uint n) { return float((w >> (8u * n)) & 0xffu); }
uint mad_u24(uint a, uint b, uint c) { return (a & 0xffffffu) * (b & 0xffffffu) + c; }
// v_sin_f32 / v_cos_f32: the argument in turns.
float sin_c(float x) { P float f = x - round(x); f = x == 0.0f ? x : f; P float r = sin(f * 6.283185482025146484375f); return abs(f) == 0.5f ? 0.0f : r; }
float cos_c(float x) { P float f = x - round(x); f = x == 0.0f ? x : f; P float r = cos(f * 6.283185482025146484375f); return abs(f) == 0.25f ? 0.0f : r; }

// The console's unsigned division sequence (0x2d54-0x2db0: v_rcp_iflag_f32 of the divisor, two corrections).
uint udiv_c(uint n, uint d)
{
    P float r = rcp_c(float(d));
    uint k = uint(lmul(asfloat(0x4f7ffffeu), r));
    k += upper_product(k, (0u - d) * k);
    uint q = upper_product(n, k);
    uint rem = n - q * d;
    if (rem >= d) { rem -= d; q += 1u; }
    if (rem >= d) q += 1u;
    return q;
}

#endif
