// d4f7cbbbf181e452, pixel: a pixel program of the scene's main draw into six targets (paired with mesh da22b2adfd4f76d3); among the costliest programs of a frame by the card's own timing.
//
// Made from the layer's translation turned into HLSL (dxil-spirv, then SPIRV-Cross; README "From a
// translation"), translated with this host's view-heap limits (null slot 999999, title slots to 606782, the
// heap view at 606783), with its bindings restored as the translation makes them: heap views through
// ResourceDescriptorHeap typed as the translation's handles (non-uniform where the translation marks them so), heap samplers through
// SamplerDescriptorHeap,
// the table lists t252 space1, the slot shifts t253 space1, user data b0 space0 (16 dwords), the immediate sampler s0 space0.
// Its signature is the translation's, element for element: semantics, registers, masks, interpolation.
// Then changed for speed:
//
// - The console's legacy multiply (0 times anything is 0) is a plain multiply where neither operand can be
//   infinite or NaN: values from memory, textures, constants and arithmetic on them. Where a division by a
//   computed value, a square root, log, power or exponent feeds an operand, the console's form stays (a
//   reciprocal square root alone does not keep it: its infinity needs a zero vector, whose component is the
//   operand that makes the product 0). 380 of 909 sites plain.
// - The translation's `precise` is kept: the console's multiply-adds round twice (the product, then the
//   sum). Fused on the card (FMA) they differ where a rounded product is subtracted, which shows as dark
//   patches on skin and cloth.
//
// Then changed for the picture: the four road layers read their maps (surface, colour, normal, detail) in a branch
// each, where neighbouring pixels may go different ways and the card then picks the mip from coordinates one of
// them never made (single dark pixels flashing on asphalt under headlights). The steps of the coordinates are
// taken above the branches, for all four reads of each layer and for the four detail reads of the layer laid over
// them (SampleGrad).
//
// Every name is a number of the decompile. VICIOUS_SHADER_REPLACE_OFF=d4f7cbbbf181e452 runs the translation
// instead.

#include "upper_product.hlsli"
ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);
cbuffer UserData : register(b0, space0)
{
    float4 user_m0[4] : packoffset(c0);
};
SamplerState s0 : register(s0, space0);

// The views the code takes from the view heap by index, typed as the translation's handles.
ByteAddressBuffer heap_ByteAddressBuffer(uint i) { ByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }
RWTexture2D<float4> heap_RWTexture2D_float4(uint i) { RWTexture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_Texture2D_float4(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2DArray<float4> heap_Texture2DArray_float4(uint i) { Texture2DArray<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_nu_Texture2D_float4(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[NonUniformResourceIndex(i)]; return r; }
SamplerState heap_sampler(uint i) { SamplerState r = SamplerDescriptorHeap[i]; return r; }
SamplerState heap_sampler_nu(uint i) { SamplerState r = SamplerDescriptorHeap[NonUniformResourceIndex(i)]; return r; }

static uint _4002;
static int _16550;


static float4 gl_FragCoord;
static float4 COLOR;
static float4 COLOR_1;
static float4 COLOR_2;
static float COLOR_3;
static float2 TEXCOORD_1;
static float TEXCOORD_15;
static float4 TEXCOORD;
static float3 TEXCOORD_2;
static float TEXCOORD_16;
static float3 TEXCOORD_3;
static float3 TEXCOORD_4;
static float3 TEXCOORD_5;
static float3 TEXCOORD_6;
static float3 TEXCOORD_7;
static float3 TEXCOORD_8;
static float2 TEXCOORD_10;
static float4 TEXCOORD_14;
static float4 SV_Target;
static float4 SV_Target_1;
static float4 SV_Target_2;
static float4 SV_Target_3;
static float2 SV_Target_4;

struct SPIRV_Cross_Input
{
    float4 gl_FragCoord : SV_Position0;
    float4 unused_sv_clipdistance0 : SV_ClipDistance0;
    float4 COLOR : COLOR0;
    float4 COLOR_1 : COLOR1;
    float4 COLOR_2 : COLOR2;
    float COLOR_3 : COLOR3;
    float2 TEXCOORD_1 : TEXCOORD1;
    float TEXCOORD_15 : TEXCOORD15;
    float4 TEXCOORD : TEXCOORD0;
    float3 TEXCOORD_2 : TEXCOORD2;
    float TEXCOORD_16 : TEXCOORD16;
    float3 TEXCOORD_3 : TEXCOORD3;
    float3 TEXCOORD_4 : TEXCOORD4;
    float3 TEXCOORD_5 : TEXCOORD5;
    float3 TEXCOORD_6 : TEXCOORD6;
    float3 TEXCOORD_7 : TEXCOORD7;
    float3 TEXCOORD_8 : TEXCOORD8;
    float2 TEXCOORD_10 : TEXCOORD10;
    float4 TEXCOORD_14 : TEXCOORD14;
};

struct SPIRV_Cross_Output
{
    float4 SV_Target : SV_Target0;
    float4 SV_Target_1 : SV_Target1;
    float4 SV_Target_2 : SV_Target2;
    float4 SV_Target_3 : SV_Target3;
    float2 SV_Target_4 : SV_Target4;
};

uint2 spvTextureSize(Texture2D<float4> Tex, uint Level, out uint Param)
{
    uint2 ret;
    Tex.GetDimensions(Level, ret.x, ret.y, Param);
    return ret;
}

uint spvPackHalf2x16(float2 value)
{
    uint2 Packed = f32tof16(value);
    return Packed.x | (Packed.y << 16);
}

float2 spvUnpackHalf2x16(uint value)
{
    return f16tof32(uint2(value & 0xffff, value >> 16));
}

uint spvBitfieldUExtract(uint Base, uint Offset, uint Count)
{
    uint Mask = Count == 32 ? 0xffffffff : ((1 << Count) - 1);
    return (Base >> Offset) & Mask;
}

uint2 spvBitfieldUExtract(uint2 Base, uint Offset, uint Count)
{
    uint Mask = Count == 32 ? 0xffffffff : ((1 << Count) - 1);
    return (Base >> Offset) & Mask;
}

uint3 spvBitfieldUExtract(uint3 Base, uint Offset, uint Count)
{
    uint Mask = Count == 32 ? 0xffffffff : ((1 << Count) - 1);
    return (Base >> Offset) & Mask;
}

uint4 spvBitfieldUExtract(uint4 Base, uint Offset, uint Count)
{
    uint Mask = Count == 32 ? 0xffffffff : ((1 << Count) - 1);
    return (Base >> Offset) & Mask;
}

int spvBitfieldSExtract(int Base, int Offset, int Count)
{
    int Mask = Count == 32 ? -1 : ((1 << Count) - 1);
    int Masked = (Base >> Offset) & Mask;
    int ExtendShift = (32 - Count) & 31;
    return (Masked << ExtendShift) >> ExtendShift;
}

int2 spvBitfieldSExtract(int2 Base, int Offset, int Count)
{
    int Mask = Count == 32 ? -1 : ((1 << Count) - 1);
    int2 Masked = (Base >> Offset) & Mask;
    int ExtendShift = (32 - Count) & 31;
    return (Masked << ExtendShift) >> ExtendShift;
}

int3 spvBitfieldSExtract(int3 Base, int Offset, int Count)
{
    int Mask = Count == 32 ? -1 : ((1 << Count) - 1);
    int3 Masked = (Base >> Offset) & Mask;
    int ExtendShift = (32 - Count) & 31;
    return (Masked << ExtendShift) >> ExtendShift;
}

int4 spvBitfieldSExtract(int4 Base, int Offset, int Count)
{
    int Mask = Count == 32 ? -1 : ((1 << Count) - 1);
    int4 Masked = (Base >> Offset) & Mask;
    int ExtendShift = (32 - Count) & 31;
    return (Masked << ExtendShift) >> ExtendShift;
}

uint WaveReadFirstLane(uint _6785, bool _6786)
{
    uint4 _6790 = WaveActiveBallot(!_6786);
    uint _6791 = (_6790.x != 0u ? firstbitlow(_6790.x) : _6790.y != 0u ? 32u + firstbitlow(_6790.y) : _6790.z != 0u ? 64u + firstbitlow(_6790.z) : 96u + firstbitlow(_6790.w));
    uint _6792 = WaveReadLaneAt(_6785, _6791);
    uint _6793 = countbits(_6790.x) + countbits(_6790.y) + countbits(_6790.z) + countbits(_6790.w);
    return (_6793 != 0u) ? _6792 : 0u;
}

void frag_main()
{
    float _90 = 1.0f / gl_FragCoord.w;
    uint4 _103 = asuint(user_m0[2u]);
    uint _104 = _103.y;
    uint4 _107 = asuint(user_m0[3u]);
    uint _108 = _107.z;
    uint _109 = _108 + 4u;
    uint _110 = _108 + 40u;
    uint _112 = _108 + 32u;
    uint _119 = asuint(TEXCOORD.x);
    uint _122 = asuint(TEXCOORD.y);
    uint _125 = asuint(TEXCOORD.z);
    uint _128 = asuint(TEXCOORD.w);
    uint _129 = _103.x;
    uint _148 = asuint(asfloat(table_lists.Load<uint>((min((((_129 + 2752u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _152 = (_148 >> 31u) != 0u;
    uint _156 = min((_152 ? 606783u : _148), 999999u);
    uint _174 = _152 ? (_148 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_148, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _175 = _109 + _174;
    uint _184 = _108 + 8u;
    uint _186 = _110 + _174;
    uint _195 = _184 + _174;
    uint _204 = _108 + 12u;
    uint _206 = _108 + 44u;
    uint _208 = _204 + _174;
    uint _217 = _108 + 16u;
    uint _219 = _206 + _174;
    uint _228 = _108 + 48u;
    uint _230 = _217 + _174;
    uint _239 = _108 + 20u;
    uint _241 = _228 + _174;
    uint _250 = _108 + 52u;
    uint _252 = _239 + _174;
    uint _261 = _108 + 24u;
    uint _263 = _250 + _174;
    uint _272 = _108 + 56u;
    uint _274 = _261 + _174;
    uint _283 = _108 + 28u;
    uint _285 = _112 + _174;
    uint _294 = _108 + 36u;
    uint _296 = _108 + _174;
    uint _305 = _272 + _174;
    uint _314 = _108 + 60u;
    uint _316 = _108 + 64u;
    uint _319 = _316 + _174;
    uint _328 = _283 + _174;
    uint _337 = _294 + _174;
    uint _346 = _314 + _174;
    uint _363 = asuint(TEXCOORD_1.x);
    uint _364 = asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_274 < _174) ? _261 : _274), 2147483584u) >> 2u) * 4 + 0))) << 5u;
    uint _367 = asuint(TEXCOORD_1.y);
    uint _368 = asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_285 < _174) ? _112 : _285), 2147483584u) >> 2u) * 4 + 0))) << 5u;
    uint _374 = asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_319 < _174) ? _316 : _319), 2147483584u) >> 2u) * 4 + 0))) << 5u;
    uint _383 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 32u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _385 = (_383 >> 31u) != 0u;
    uint _388 = min((_385 ? 606783u : _383), 999999u);
    uint _398 = _385 ? (_383 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_383, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _399 = 48u + _398;
    uint _407 = 52u + _398;
    uint _415 = 56u + _398;
    uint _432 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 256u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _434 = (_432 >> 31u) != 0u;
    uint _438 = min((_434 ? 606783u : _432), 999999u);
    uint _443 = min(((_434 ? (_432 << 4u) : 0u) + 192u), 2147483584u) >> 2u;
    float3 _454 = asfloat(heap_ByteAddressBuffer(_438).Load3(_443 * 4 + 0));
    float _455 = _454.x;
    float _456 = _454.y;
    uint _458 = _103.z;
    uint _467 = asuint(asfloat(table_lists.Load<uint>((min((((_458 + 32u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _469 = (_467 >> 31u) != 0u;
    uint _472 = _469 ? (_467 << 4u) : 0u;
    uint _473 = min((_469 ? 606783u : _467), 999999u);
    uint _476 = min(_472, 2147483584u) >> 2u;
    float4 _489 = asfloat(heap_ByteAddressBuffer(_473).Load4(_476 * 4 + 0));
    uint _496 = min((_472 + 16u), 2147483584u) >> 2u;
    float4 _509 = asfloat(heap_ByteAddressBuffer(_473).Load4(_496 * 4 + 0));
    uint _516 = min((_472 + 32u), 2147483584u) >> 2u;
    float4 _529 = asfloat(heap_ByteAddressBuffer(_473).Load4(_516 * 4 + 0));
    uint _536 = min((_472 + 48u), 2147483584u) >> 2u;
    float4 _549 = asfloat(heap_ByteAddressBuffer(_473).Load4(_536 * 4 + 0));
    float _550 = _549.x;
    float _551 = _549.y;
    float _552 = _549.z;
    float _553 = _549.w;
    precise float _554 = TEXCOORD_3.z - _454.z;
    float _555 = mad(_489.y, TEXCOORD.y, _489.w);
    uint _556 = asuint(_555);
    float _557 = mad(_509.x, TEXCOORD.z, _509.z);
    uint _558 = asuint(_557);
    float _559 = mad(_509.y, TEXCOORD.w, _509.w);
    uint _560 = asuint(_559);
    uint _564 = min((_472 + 144u), 2147483584u) >> 2u;
    float2 _572 = asfloat(heap_ByteAddressBuffer(_473).Load2(_564 * 4 + 0));
    float _573 = _572.x;
    float _574 = _572.y;
    precise float _575 = _554 - asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_415 < _398) ? 56u : _415), 2147483584u) >> 2u) * 4 + 0));
    precise float _576 = TEXCOORD_3.x - _455;
    precise float _577 = TEXCOORD_3.y - _456;
    precise float _578 = 0.001953125f * _575;
    float _582 = _578;
    float _583 = mad(_489.x, TEXCOORD.x, _489.z);
    uint _584 = asuint(_583);
    uint _588 = min((_472 + 112u), 2147483584u) >> 2u;
    float4 _601 = asfloat(heap_ByteAddressBuffer(_473).Load4(_588 * 4 + 0));
    float _602 = _601.x;
    float _605 = _601.z;
    float _606 = _601.w;
    uint _610 = min((_472 + 128u), 2147483584u) >> 2u;
    float4 _623 = asfloat(heap_ByteAddressBuffer(_473).Load4(_610 * 4 + 0));
    precise float _628 = _576 - asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_399 < _398) ? 48u : _399), 2147483584u) >> 2u) * 4 + 0));
    precise float _629 = _577 - asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_407 < _398) ? 52u : _407), 2147483584u) >> 2u) * 4 + 0));
    precise float _630 = 0.001953125f * _628;
    bool _631 = _628 == 0.0f;
    float _632 = _630;
    float _634 = mad(-0.001953125f, _629, 1.0f);
    // Its steps from pixel to pixel, for the detail reads of the layer over the ground below.
    const float2 land_dx = ddx_fine(float2(_632, _634)), land_dy = ddy_fine(float2(_632, _634));
    bool _637 = _602 == 2.0f;
    bool _639 = _602 == 1.0f;
    bool _644 = _605 == 2.0f;
    bool _647 = _605 == 1.0f;
    bool _650 = _573 == 2.0f;
    uint _651 = _647 ? _119 : (_644 ? _125 : _363);
    uint _652 = _647 ? _122 : (_644 ? _128 : _367);
    bool _653 = _573 == 1.0f;
    uint _730;
    if (asuint(_601.y) != 1065353216u)
    {
        _730 = 67u;
    }
    else
    {
        _730 = 64u;
    }
    float4 _748 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_195 < _174) ? _184 : _195), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).Sample(heap_sampler(min(_730, 2047u)), float2(asfloat(_639 ? _119 : (_637 ? _125 : _363)), asfloat(_639 ? _122 : (_637 ? _128 : _367))));
    float _750 = _748.x;
    float _751 = _748.y;
    float _752 = _748.z;
    precise float _758 = 1.0f - COLOR_1.x;
    precise float _761 = _758 - COLOR_1.y;
    uint _771 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 320u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _773 = (_771 >> 31u) != 0u;
    uint _776 = _773 ? (_771 << 4u) : 0u;
    uint _777 = min((_773 ? 606783u : _771), 999999u);
    uint _781 = min((_776 + 16u), 2147483584u) >> 2u;
    float3 _791 = asfloat(heap_ByteAddressBuffer(_777).Load3(_781 * 4 + 0));
    float _794 = _791.y;
    precise float _798 = _761 - COLOR_1.z;
    bool _800 = 0.0f < COLOR_3;
    bool _801 = asuint(_791.z) != 0u;
    float _803 = asfloat(_801 ? 1065353216u : 0u);
    precise float _804 = _551 * _803;
    bool _806 = _803 == 0.0f;
    float _808 = _804;
    precise float _809 = _550 * _803;
    float _812 = _809;
    precise float _813 = _553 * _803;
    float _816 = _813;
    precise float _817 = _552 * _803;
    float _820 = _817;
    bool _821 = _801 && _800;
    float _823 = asfloat(_821 ? 1065353216u : 0u);
    precise float _824 = _823 * COLOR_3;
    bool _825 = _823 == 0.0f;
    float _828 = (_825 || (COLOR_3 == 0.0f)) ? 0.0f : _824;
    precise float _829 = 1.0f - _750;
    precise float _830 = COLOR_1.y - _751;
    precise float _831 = COLOR_1.x - _750;
    precise float _832 = COLOR_1.z - _752;
    precise float _833 = _829 - _751;
    float _834 = mad(_830, COLOR_1.w, _751);
    float _836 = mad(_831, COLOR_1.w, _750);
    precise float _838 = _833 - _752;
    float _839 = clamp(_838, 0.0f, 1.0f);
    float _845 = clamp(((asuint(_834) & 2147483647u) == 0u) ? _834 : max(_834, _834), 0.0f, 1.0f);
    float _846 = mad(_832, COLOR_1.w, _752);
    precise float _848 = clamp(_798, 0.0f, 1.0f) - _839;
    precise float _854 = _845 * _808;
    bool _856 = _808 == 0.0f;
    float _859 = mad(_848, COLOR_1.w, _839);
    bool _874 = 0.00999999977648258209228515625f < mad(clamp(((asuint(_846) & 2147483647u) == 0u) ? _846 : max(_846, _846), 0.0f, 1.0f), _820, mad(clamp(((asuint(_859) & 2147483647u) == 0u) ? _859 : max(_859, _859), 0.0f, 1.0f), _816, mad(clamp(((asuint(_836) & 2147483647u) == 0u) ? _836 : max(_836, _836), 0.0f, 1.0f), _812, _854)));
    bool _879 = _874 ? false : (_801 ? (!_800) : true);
    uint _6660;
    uint _6661;
    uint _6662;
    uint _6663;
    uint _6664;
    uint _6665;
    uint _6666;
    uint _6667;
    uint _6668;
    uint _6669;
    uint _6670;
    if (_879)
    {
        _6660 = 0u;
        _6661 = 0u;
        _6662 = 0u;
        _6663 = 0u;
        _6664 = 0u;
        _6665 = 0u;
        _6666 = 0u;
        _6667 = 0u;
        _6668 = 0u;
        _6669 = 0u;
        _6670 = 0u;
    }
    else
    {
        precise float _881 = TEXCOORD_2.y * TEXCOORD_2.y;
        precise float _882 = TEXCOORD_4.y * TEXCOORD_4.y;
        precise float _883 = TEXCOORD_5.y * TEXCOORD_5.y;
        precise float _884 = 8.0f * _634;
        bool _886 = _634 == 0.0f;
        precise float _888 = 8.0f * _632;
        bool _889 = _632 == 0.0f;
        float _890 = _888;
        float _902 = rsqrt(mad(TEXCOORD_2.z, TEXCOORD_2.z, mad(TEXCOORD_2.x, TEXCOORD_2.x, _881)));
        uint _903 = 320u + _398;
        uint _911 = asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_903 < _398) ? 320u : _903), 2147483584u) >> 2u) * 4 + 0)));
        uint _912 = 324u + _398;
        uint _921 = asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_912 < _398) ? 324u : _912), 2147483584u) >> 2u) * 4 + 0)));
        float _922 = rsqrt(mad(TEXCOORD_4.z, TEXCOORD_4.z, mad(TEXCOORD_4.x, TEXCOORD_4.x, _882)));
        uint _923 = 340u + _398;
        uint _933 = 348u + _398;
        float _943 = rsqrt(mad(TEXCOORD_5.z, TEXCOORD_5.z, mad(TEXCOORD_5.x, TEXCOORD_5.x, _883)));
        precise float _944 = _902 * TEXCOORD_2.z;
        bool _945 = _902 == 0.0f;
        float _948 = (_945 || (TEXCOORD_2.z == 0.0f)) ? 0.0f : _944;
        uint _949 = asuint(_948);
        precise float _950 = _902 * TEXCOORD_2.x;
        float _953 = (_945 || (TEXCOORD_2.x == 0.0f)) ? 0.0f : _950;
        precise float _955 = _902 * TEXCOORD_2.y;
        float _958 = (_945 || (TEXCOORD_2.y == 0.0f)) ? 0.0f : _955;
        precise float _959 = _922 * TEXCOORD_4.x;
        bool _960 = _922 == 0.0f;
        float _963 = (_960 || (TEXCOORD_4.x == 0.0f)) ? 0.0f : _959;
        precise float _964 = _922 * TEXCOORD_4.y;
        float _967 = (_960 || (TEXCOORD_4.y == 0.0f)) ? 0.0f : _964;
        precise float _969 = _922 * TEXCOORD_4.z;
        float _972 = (_960 || (TEXCOORD_4.z == 0.0f)) ? 0.0f : _969;
        precise float _974 = _943 * TEXCOORD_5.x;
        bool _975 = _943 == 0.0f;
        bool _976 = TEXCOORD_5.x == 0.0f;
        float _978 = (_975 || _976) ? 0.0f : _974;
        precise float _980 = _943 * TEXCOORD_5.y;
        bool _981 = TEXCOORD_5.y == 0.0f;
        float _983 = (_975 || _981) ? 0.0f : _980;
        precise float _985 = _943 * TEXCOORD_5.z;
        bool _986 = TEXCOORD_5.z == 0.0f;
        float _988 = (_975 || _986) ? 0.0f : _985;
        precise float _990 = 0.699999988079071044921875f - abs(_948);
        bool _992 = 0.0f < _990;
        uint _3851;
        uint _3852;
        uint _3853;
        uint _3854;
        uint _3855;
        uint _3856;
        uint _3857;
        uint _3858;
        uint _3859;
        uint _3860;
        if (_992 ? false : true)
        {
            _3851 = 0u;
            _3852 = 0u;
            _3853 = 0u;
            _3854 = 0u;
            _3855 = 0u;
            _3856 = 1065353216u;
            _3857 = 0u;
            _3858 = 0u;
            _3859 = 0u;
            _3860 = 0u;
        }
        else
        {
            float _995 = log2(abs(_953));
            float _996 = asfloat(2147483647u & _949);
            precise float _997 = 0.300000011920928955078125f + _996;
            float _999 = log2(_996);
            float _1001 = log2(abs(_958));
            precise float _1002 = 12.0f * _995;
            precise float _1006 = 12.0f * _999;
            float _1009 = exp2(_1002);
            precise float _1010 = 12.0f * _1001;
            float _1013 = exp2(_1006);
            float _1014 = exp2(_1010);
            precise float _1015 = _1009 * _990;
            bool _1017 = _990 == 0.0f;
            float _1019 = ((_1009 == 0.0f) || _1017) ? 0.0f : _1015;
            precise float _1020 = _1013 * _997;
            float _1024 = ((_1013 == 0.0f) || (_997 == 0.0f)) ? 0.0f : _1020;
            precise float _1025 = _1014 + _1009;
            precise float _1026 = _1014 * _990;
            float _1029 = ((_1014 == 0.0f) || _1017) ? 0.0f : _1026;
            precise float _1031 = 1.0f / mad(_1025, _990, _1024);
            precise float _1032 = _1019 * _1031;
            bool _1034 = _1031 == 0.0f;
            float _1036 = ((_1019 == 0.0f) || _1034) ? 0.0f : _1032;
            uint _1037 = asuint(_1036);
            precise float _1038 = _1029 * _1031;
            float _1041 = ((_1029 == 0.0f) || _1034) ? 0.0f : _1038;
            uint _1042 = asuint(_1041);
            precise float _1043 = _1024 * _1031;
            float _1046 = ((_1024 == 0.0f) || _1034) ? 0.0f : _1043;
            uint _1047 = asuint(_1046);
            bool _1050 = _874 || _821;
            bool _1051 = _992 && _1050;
            bool _1062 = 1u == ((uint((0.25f <= _1041) && _1051) + uint((0.25f <= _1036) && _1051)) + uint((0.25f <= _1046) && _1051));
            uint _1100;
            uint _1101;
            uint _1102;
            if (_1062 ? false : true)
            {
                _1100 = _1047;
                _1101 = _1042;
                _1102 = _1037;
            }
            else
            {
                float _1070 = (((_1037 | _1042) & 2147483647u) == 0u) ? asfloat(_1037 & _1042) : max(_1036, _1041);
                uint _1072 = asuint(_1070);
                float _1078 = (((_1072 | _1047) & 2147483647u) == 0u) ? asfloat(_1072 & _1047) : max(_1070, _1046);
                float _1083 = ((asuint(_1078) & 2147483647u) == 0u) ? 0.0f : max(0.0f, _1078);
                bool _1085 = _1083 == _1041;
                bool _1086 = _1083 == _1036;
                bool _1087 = _1062 && _1051;
                bool _1088 = (_1083 == _1046) && _1087;
                bool _1093 = _1085 && _1087;
                bool _1095 = _1086 && _1087;
                _1100 = (_1086 ? _1087 : _1093) ? 0u : (_1088 ? 1065353216u : _1047);
                _1101 = _1095 ? 0u : (_1093 ? 1065353216u : (_1088 ? 0u : _1042));
                _1102 = _1095 ? 1065353216u : ((_1085 ? _1087 : _1088) ? 0u : _1037);
            }
            precise float _1104 = (-0.000244140625f) + _632;
            precise float _1107 = (-0.000244140625f) + _634;
            precise float _1108 = 0.000244140625f + _632;
            precise float _1110 = 0.000244140625f + _634;
            uint _1113 = min(min(((_921 << 5u) >> 5u), 606782u), 999999u);
            float4 _1121 = heap_Texture2D_float4(_1113).SampleLevel(s0, float2(_1104, _1107), 1.0f);
            float _1123 = _1121.x;
            float _1124 = _1121.y;
            float _1125 = _1121.z;
            float _1126 = _1121.w;
            float4 _1127 = heap_Texture2D_float4(_1113).SampleLevel(s0, float2(_1108, _1107), 1.0f);
            float _1129 = _1127.x;
            float _1130 = _1127.y;
            float _1131 = _1127.z;
            float _1132 = _1127.w;
            uint _1135 = min(min(((_911 << 5u) >> 5u), 606782u), 999999u);
            float4 _1139 = heap_Texture2D_float4(_1135).SampleLevel(s0, float2(_1108, _1107), 0.0f);
            float _1141 = _1139.x;
            float _1142 = _1139.y;
            float _1143 = _1139.z;
            float4 _1144 = heap_Texture2D_float4(_1113).SampleLevel(s0, float2(_1108, _1110), 1.0f);
            float _1146 = _1144.x;
            float _1147 = _1144.y;
            float _1148 = _1144.z;
            float _1149 = _1144.w;
            float4 _1150 = heap_Texture2D_float4(_1135).SampleLevel(s0, float2(_1108, _1110), 0.0f);
            float _1152 = _1150.x;
            float _1153 = _1150.y;
            float _1154 = _1150.z;
            float4 _1155 = heap_Texture2D_float4(_1113).SampleLevel(s0, float2(_1104, _1110), 1.0f);
            float _1157 = _1155.x;
            float _1158 = _1155.y;
            float _1159 = _1155.z;
            float _1160 = _1155.w;
            float4 _1161 = heap_Texture2D_float4(_1135).SampleLevel(s0, float2(_1104, _1110), 0.0f);
            float _1163 = _1161.x;
            float _1164 = _1161.y;
            float _1165 = _1161.z;
            float4 _1166 = heap_Texture2D_float4(_1135).SampleLevel(s0, float2(_1104, _1107), 0.0f);
            float _1168 = _1166.x;
            float _1169 = _1166.y;
            float _1170 = _1166.z;
            precise float _1171 = 255.0f * _1123;
            precise float _1175 = 255.0f * _1126;
            precise float _1178 = 255.0f * _1129;
            precise float _1181 = 255.0f * _1130;
            precise float _1184 = 1.0f - _1142;
            uint _1185 = uint(_1171);
            precise float _1186 = 255.0f * _1124;
            uint _1189 = uint(_1178);
            precise float _1190 = 255.0f * _1125;
            precise float _1193 = 255.0f * _1132;
            precise float _1196 = 255.0f * _1131;
            precise float _1199 = 255.0f * _1146;
            precise float _1202 = 255.0f * _1147;
            precise float _1205 = 255.0f * _1148;
            uint _1208 = uint(_1190);
            precise float _1210 = 1.0f - _1153;
            precise float _1211 = _1153 - _1164;
            uint _1212 = uint(_1186);
            uint _1213 = uint(_1181);
            precise float _1214 = _1184 - _1141;
            precise float _1215 = 255.0f * _1149;
            precise float _1218 = 255.0f * _1157;
            precise float _1221 = 255.0f * _1158;
            precise float _1224 = 255.0f * _1159;
            precise float _1227 = 255.0f * _1160;
            precise float _1230 = 1.0f - _1164;
            precise float _1231 = _1141 - _1168;
            uint _1232 = uint(_1196);
            precise float _1233 = _1214 - _1143;
            precise float _1238 = _1143 - _1170;
            precise float _1239 = _1142 - _1169;
            uint _1240 = uint(_1218);
            precise float _1241 = _1230 - _1163;
            precise float _1245 = _1210 - _1152;
            precise float _1246 = _1152 - _1163;
            precise float _1247 = _1241 - _1165;
            float _1248 = clamp(_1247, 0.0f, 1.0f);
            float _1249 = asfloat(((_1212 == _1213) && _1051) ? 1065353216u : 0u);
            precise float _1254 = _1245 - _1154;
            precise float _1256 = _1154 - _1165;
            precise float _1257 = _1164 - _1169;
            float _1258 = asfloat(((_1208 == _1232) && _1051) ? 1065353216u : 0u);
            precise float _1260 = _1164 - mad(_1249, _1239, _1169);
            precise float _1261 = _1163 - _1168;
            float _1262 = asfloat(((_1185 == _1189) && _1051) ? 1065353216u : 0u);
            float _1265 = float(_1185);
            uint _1268 = uint(_1221);
            precise float _1269 = _1163 - mad(_1262, _1231, _1168);
            precise float _1270 = _1165 - mad(_1258, _1238, _1170);
            precise float _1271 = float(_1189) - _1265;
            precise float _1272 = _1165 - _1170;
            float _1273 = asfloat(((_1185 == _1240) && _1051) ? 1065353216u : 0u);
            precise float _1274 = _1273 * _1261;
            float _1280 = float(_1212);
            precise float _1283 = (-0.0f) - (_1274);
            precise float _1286 = _1262 * _1231;
            float _1290 = _1286;
            precise float _1291 = float(_1213) - _1280;
            uint _1294 = uint(_1224);
            uint _1296 = uint(_1199);
            float _1298 = asfloat(((_1212 == _1268) && _1051) ? 1065353216u : 0u);
            precise float _1299 = _1298 * _1257;
            uint _1305 = uint(_1193);
            uint _1306 = uint(_1227);
            precise float _1307 = clamp(_1254, 0.0f, 1.0f) - _1248;
            precise float _1308 = (-0.0f) - (_1299);
            precise float _1310 = _1249 * _1239;
            float _1314 = _1310;
            float _1315 = float(_1208);
            precise float _1321 = float(_1232) - _1315;
            float _1326 = asfloat(((_1208 == _1294) && _1051) ? 1065353216u : 0u);
            precise float _1327 = _1326 * _1272;
            float _1332 = frac(mad(2048.0f, _632, -0.5f));
            float _1334 = (_1332 >= 1.0f) ? 0.999999940395355224609375f : _1332;
            precise float _1337 = (-0.0f) - (_1327);
            precise float _1339 = 1.0f - _1169;
            precise float _1341 = _1258 * _1238;
            float _1345 = _1341;
            float _1347 = float(_1294);
            precise float _1348 = _1339 - _1168;
            float _1349 = float(_1240);
            precise float _1351 = _1348 - _1170;
            float _1352 = clamp(_1351, 0.0f, 1.0f);
            precise float _1353 = float(_1296) - _1349;
            precise float _1356 = clamp(_1233, 0.0f, 1.0f) - _1352;
            float _1357 = asfloat(((_1240 == _1296) && _1051) ? 1065353216u : 0u);
            uint _1359 = uint(_1202);
            precise float _1361 = _1334 * _1290;
            bool _1362 = _1334 == 0.0f;
            float _1368 = float(_1268);
            precise float _1369 = (-0.0f) - (_1361);
            precise float _1371 = _1334 * _1345;
            precise float _1377 = float(_1359) - _1368;
            float _1378 = asfloat(((_1268 == _1359) && _1051) ? 1065353216u : 0u);
            uint _1381 = uint(_1205);
            uint _1382 = _1185 * 128u;
            uint _1392 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 224u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _1394 = (_1392 >> 31u) != 0u;
            uint _1405 = _1394 ? (_1392 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1392, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _1406 = _1382 + _1405;
            uint _1409 = min((_1394 ? 606783u : _1392), 999999u);
            uint _1412 = min(((_1406 < _1405) ? _1382 : _1406), 2147483584u) >> 2u;
            float4 _1425 = asfloat(heap_ByteAddressBuffer(_1409).Load4(_1412 * 4 + 0));
            uint _1434 = _1382 + 120u;
            uint _1436 = _1434 + _1405;
            uint _1448 = _1382 + 16u;
            uint _1449 = _1448 + _1405;
            precise float _1457 = float(_1381) - _1347;
            float _1460 = asfloat(((_1294 == _1381) && _1051) ? 1065353216u : 0u);
            precise float _1463 = _1334 * _1314;
            uint _1467 = uint(_1175);
            uint _1468 = uint(_1215);
            precise float _1470 = (-0.0f) - (_1463);
            precise float _1472 = (-0.0f) - (_1371);
            uint _1474 = _1382 + 32u;
            uint _1475 = _1474 + _1405;
            float _1482 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1475 < _1405) ? _1474 : _1475), 2147483584u) >> 2u) * 4 + 0));
            uint _1483 = _1382 + 36u;
            uint _1484 = _1483 + _1405;
            uint _1492 = _1382 + 40u;
            uint _1493 = _1492 + _1405;
            float _1504 = float(_1306);
            precise float _1509 = float(_1468) - _1504;
            float _1513 = asfloat(((_1306 == _1468) && _1051) ? 1065353216u : 0u);
            float _1515 = asfloat(((_1467 == _1305) && _1051) ? 1065353216u : 0u);
            float _1519 = asfloat(_1102);
            precise float _1524 = _1248 - mad(_1515, _1356, _1352);
            precise float _1525 = _1248 - _1352;
            float _1527 = float(_1467);
            precise float _1531 = float(_1305) - _1527;
            float _1533 = asfloat(((_1467 == _1306) && _1051) ? 1065353216u : 0u);
            precise float _1534 = _1533 * _1525;
            float _1539 = frac(mad(2048.0f, _634, -0.5f));
            float _1541 = (_1539 >= 1.0f) ? 0.999999940395355224609375f : _1539;
            precise float _1543 = (-0.0f) - (_1534);
            precise float _1545 = _1515 * _1356;
            float _1549 = _1545;
            precise float _1551 = _1334 * _1549;
            precise float _1570 = (-0.0f) - (_1551);
            float _1578 = mad(mad(mad(asfloat(((uint(mad(_1262, _1271, _1265)) == uint(mad(_1357, _1353, _1349))) && _1051) ? 1065353216u : 0u), mad(_1357, _1246, _1269), mad(_1262, _1231, _1283)), _1334, mad(_1273, _1261, _1369)), _1541, mad(_1334, _1290, _1168));
            float _1580 = mad(mad(mad(asfloat(((uint(mad(_1258, _1321, _1315)) == uint(mad(_1460, _1457, _1347))) && _1051) ? 1065353216u : 0u), mad(_1460, _1256, _1270), mad(_1258, _1238, _1337)), _1334, mad(_1326, _1272, _1472)), _1541, mad(_1334, _1345, _1170));
            float _1582 = mad(mad(mad(asfloat(((uint(mad(_1249, _1291, _1280)) == uint(mad(_1378, _1377, _1368))) && _1051) ? 1065353216u : 0u), mad(_1378, _1211, _1260), mad(_1249, _1239, _1308)), _1334, mad(_1298, _1257, _1470)), _1541, mad(_1334, _1314, _1169));
            float _1583 = mad(mad(mad(asfloat(((uint(mad(_1515, _1531, _1527)) == uint(mad(_1513, _1509, _1504))) && _1051) ? 1065353216u : 0u), mad(_1513, _1307, _1524), mad(_1515, _1356, _1543)), _1334, mad(_1533, _1525, _1570)), _1541, mad(_1334, _1549, _1352));
            uint _1584 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1436 < _1405) ? _1434 : _1436), 2147483584u) >> 2u) * 4 + 0))) << 5u;
            bool _1586 = (1.0f == asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1449 < _1405) ? _1448 : _1449), 2147483584u) >> 2u) * 4 + 0))) && _1051;
            float _1594 = mad(asfloat(_1586 ? asuint(_1425.x) : 1115684864u), _632, asfloat(_1586 ? asuint(_1425.z) : 0u));
            float _1595 = asfloat(_1586 ? asuint(_1425.y) : 1115684864u);
            float _1596 = asfloat(_1586 ? asuint(_1425.w) : 0u);
            float _1597 = mad(_1595, _582, _1596);
            bool _1598 = ((0.0f < _1519) || (0.0f > _1519)) ? false : true;
            uint _1630;
            uint _1631;
            uint _1632;
            if (_1598)
            {
                _1630 = 0u;
                _1631 = 0u;
                _1632 = 0u;
            }
            else
            {
                float4 _1609 = heap_nu_Texture2D_float4(min(min((_1584 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_1595, _634, _1596), _1597));
                float _1611 = _1609.y;
                float _1612 = _1609.z;
                float _1613 = _1609.w;
                precise float _1614 = _1611 * _1519;
                bool _1616 = _1519 == 0.0f;
                precise float _1620 = _1612 * _1519;
                precise float _1625 = _1613 * _1519;
                _1630 = asuint(((_1612 == 0.0f) || _1616) ? 0.0f : _1620);
                _1631 = asuint(((_1613 == 0.0f) || _1616) ? 0.0f : _1625);
                _1632 = asuint(((_1611 == 0.0f) || _1616) ? 0.0f : _1614);
            }
            float _1633 = asfloat(_1101);
            bool _1637 = ((0.0f < _1633) || (0.0f > _1633)) ? false : true;
            uint _1661;
            uint _1662;
            uint _1663;
            if (_1637)
            {
                _1661 = _1630;
                _1662 = _1631;
                _1663 = _1632;
            }
            else
            {
                float4 _1647 = heap_nu_Texture2D_float4(min(min((_1584 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_1594, _1597));
                _1661 = asuint(mad(_1647.z, _1633, asfloat(_1630)));
                _1662 = asuint(mad(_1647.w, _1633, asfloat(_1631)));
                _1663 = asuint(mad(_1647.y, _1633, asfloat(_1632)));
            }
            float _1664 = asfloat(_1661);
            precise float _1665 = _1664 - asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1484 < _1405) ? _1483 : _1484), 2147483584u) >> 2u) * 4 + 0));
            precise float _1666 = _1665 * _1482;
            float _1670 = ((_1665 == 0.0f) || (_1482 == 0.0f)) ? 0.0f : _1666;
            uint _1671 = asuint(_1670);
            float _1679 = (((1008981770u | _1671) & 2147483647u) == 0u) ? asfloat(1008981770u & _1671) : max(0.00999999977648258209228515625f, _1670);
            uint _1680 = _1212 * 128u;
            uint _1681 = _1680 + 16u;
            uint _1682 = _1681 + _1405;
            uint _1690 = _1680 + _1405;
            uint _1694 = min(((_1690 < _1405) ? _1680 : _1690), 2147483584u) >> 2u;
            float4 _1707 = asfloat(heap_ByteAddressBuffer(_1409).Load4(_1694 * 4 + 0));
            uint _1716 = _1680 + 120u;
            uint _1717 = _1716 + _1405;
            uint _1726 = _1680 + 32u;
            uint _1727 = _1726 + _1405;
            float _1734 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1727 < _1405) ? _1726 : _1727), 2147483584u) >> 2u) * 4 + 0));
            uint _1735 = _1680 + 36u;
            uint _1736 = _1735 + _1405;
            uint _1744 = _1680 + 40u;
            uint _1745 = _1744 + _1405;
            uint _1754 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1717 < _1405) ? _1716 : _1717), 2147483584u) >> 2u) * 4 + 0))) << 5u;
            bool _1755 = (1.0f == asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1682 < _1405) ? _1681 : _1682), 2147483584u) >> 2u) * 4 + 0))) && _1051;
            float _1762 = mad(asfloat(_1755 ? asuint(_1707.x) : 1115684864u), _632, asfloat(_1755 ? asuint(_1707.z) : 0u));
            float _1763 = asfloat(_1755 ? asuint(_1707.y) : 1115684864u);
            float _1764 = asfloat(_1755 ? asuint(_1707.w) : 0u);
            float _1765 = mad(_1763, _582, _1764);
            uint _1797;
            uint _1798;
            uint _1799;
            if (_1598)
            {
                _1797 = 0u;
                _1798 = 0u;
                _1799 = 0u;
            }
            else
            {
                float4 _1776 = heap_nu_Texture2D_float4(min(min((_1754 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_1763, _634, _1764), _1765));
                float _1778 = _1776.y;
                float _1779 = _1776.z;
                float _1780 = _1776.w;
                precise float _1781 = _1778 * _1519;
                bool _1783 = _1519 == 0.0f;
                precise float _1787 = _1779 * _1519;
                precise float _1792 = _1780 * _1519;
                _1797 = asuint(((_1779 == 0.0f) || _1783) ? 0.0f : _1787);
                _1798 = asuint(((_1780 == 0.0f) || _1783) ? 0.0f : _1792);
                _1799 = asuint(((_1778 == 0.0f) || _1783) ? 0.0f : _1781);
            }
            uint _1823;
            uint _1824;
            uint _1825;
            if (_1637)
            {
                _1823 = _1797;
                _1824 = _1798;
                _1825 = _1799;
            }
            else
            {
                float4 _1809 = heap_nu_Texture2D_float4(min(min((_1754 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_1762, _1765));
                _1823 = asuint(mad(_1809.z, _1633, asfloat(_1797)));
                _1824 = asuint(mad(_1809.w, _1633, asfloat(_1798)));
                _1825 = asuint(mad(_1809.y, _1633, asfloat(_1799)));
            }
            float _1826 = asfloat(_1823);
            precise float _1827 = _1826 - asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1736 < _1405) ? _1735 : _1736), 2147483584u) >> 2u) * 4 + 0));
            precise float _1828 = _1827 * _1734;
            float _1832 = ((_1827 == 0.0f) || (_1734 == 0.0f)) ? 0.0f : _1828;
            uint _1833 = asuint(_1832);
            uint _1834 = _1208 * 128u;
            uint _1835 = _1834 + 16u;
            uint _1836 = _1835 + _1405;
            uint _1844 = _1834 + _1405;
            uint _1848 = min(((_1844 < _1405) ? _1834 : _1844), 2147483584u) >> 2u;
            float4 _1861 = asfloat(heap_ByteAddressBuffer(_1409).Load4(_1848 * 4 + 0));
            uint _1870 = _1834 + 120u;
            uint _1871 = _1870 + _1405;
            uint _1880 = _1834 + 32u;
            uint _1881 = _1880 + _1405;
            float _1888 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1881 < _1405) ? _1880 : _1881), 2147483584u) >> 2u) * 4 + 0));
            uint _1889 = _1834 + 36u;
            uint _1890 = _1889 + _1405;
            uint _1898 = _1834 + 40u;
            uint _1899 = _1898 + _1405;
            bool _1908 = (1.0f == asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1836 < _1405) ? _1835 : _1836), 2147483584u) >> 2u) * 4 + 0))) && _1051;
            float _1919 = (((1008981770u | _1833) & 2147483647u) == 0u) ? asfloat(1008981770u & _1833) : max(0.00999999977648258209228515625f, _1832);
            uint _1920 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1871 < _1405) ? _1870 : _1871), 2147483584u) >> 2u) * 4 + 0))) << 5u;
            float _1921 = asfloat(_1908 ? asuint(_1861.y) : 1115684864u);
            float _1922 = asfloat(_1908 ? asuint(_1861.w) : 0u);
            float _1923 = mad(_1921, _582, _1922);
            float _1926 = mad(asfloat(_1908 ? asuint(_1861.x) : 1115684864u), _632, asfloat(_1908 ? asuint(_1861.z) : 0u));
            uint _1958;
            uint _1959;
            uint _1960;
            if (_1598)
            {
                _1958 = 0u;
                _1959 = 0u;
                _1960 = 0u;
            }
            else
            {
                float4 _1937 = heap_nu_Texture2D_float4(min(min((_1920 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_1921, _634, _1922), _1923));
                float _1939 = _1937.y;
                float _1940 = _1937.z;
                float _1941 = _1937.w;
                precise float _1942 = _1939 * _1519;
                bool _1944 = _1519 == 0.0f;
                precise float _1948 = _1940 * _1519;
                precise float _1953 = _1941 * _1519;
                _1958 = asuint(((_1940 == 0.0f) || _1944) ? 0.0f : _1948);
                _1959 = asuint(((_1941 == 0.0f) || _1944) ? 0.0f : _1953);
                _1960 = asuint(((_1939 == 0.0f) || _1944) ? 0.0f : _1942);
            }
            uint _1984;
            uint _1985;
            uint _1986;
            if (_1637)
            {
                _1984 = _1958;
                _1985 = _1959;
                _1986 = _1960;
            }
            else
            {
                float4 _1970 = heap_nu_Texture2D_float4(min(min((_1920 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_1926, _1923));
                _1984 = asuint(mad(_1970.z, _1633, asfloat(_1958)));
                _1985 = asuint(mad(_1970.w, _1633, asfloat(_1959)));
                _1986 = asuint(mad(_1970.y, _1633, asfloat(_1960)));
            }
            float _1987 = asfloat(_1984);
            precise float _1988 = _1987 - asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1890 < _1405) ? _1889 : _1890), 2147483584u) >> 2u) * 4 + 0));
            precise float _1989 = _1988 * _1888;
            float _1993 = ((_1988 == 0.0f) || (_1888 == 0.0f)) ? 0.0f : _1989;
            uint _1994 = asuint(_1993);
            float _2001 = (((1008981770u | _1994) & 2147483647u) == 0u) ? asfloat(1008981770u & _1994) : max(0.00999999977648258209228515625f, _1993);
            uint _2002 = _1467 * 128u;
            uint _2003 = _2002 + 16u;
            uint _2004 = _2003 + _1405;
            uint _2012 = _2002 + _1405;
            uint _2016 = min(((_2012 < _1405) ? _2002 : _2012), 2147483584u) >> 2u;
            float4 _2029 = asfloat(heap_ByteAddressBuffer(_1409).Load4(_2016 * 4 + 0));
            uint _2038 = _2002 + 120u;
            uint _2039 = _2038 + _1405;
            uint _2048 = _2002 + 32u;
            uint _2049 = _2048 + _1405;
            float _2056 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2049 < _1405) ? _2048 : _2049), 2147483584u) >> 2u) * 4 + 0));
            uint _2057 = _2002 + 36u;
            uint _2058 = _2057 + _1405;
            uint _2066 = _2002 + 40u;
            uint _2067 = _2066 + _1405;
            float _2074 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2067 < _1405) ? _2066 : _2067), 2147483584u) >> 2u) * 4 + 0));
            uint _2076 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2039 < _1405) ? _2038 : _2039), 2147483584u) >> 2u) * 4 + 0))) << 5u;
            bool _2077 = (1.0f == asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2004 < _1405) ? _2003 : _2004), 2147483584u) >> 2u) * 4 + 0))) && _1051;
            float _2084 = mad(asfloat(_2077 ? asuint(_2029.x) : 1115684864u), _632, asfloat(_2077 ? asuint(_2029.z) : 0u));
            float _2085 = asfloat(_2077 ? asuint(_2029.y) : 1115684864u);
            float _2086 = asfloat(_2077 ? asuint(_2029.w) : 0u);
            float _2087 = mad(_2085, _582, _2086);
            uint _2119;
            uint _2120;
            uint _2121;
            if (_1598)
            {
                _2119 = 0u;
                _2120 = 0u;
                _2121 = 0u;
            }
            else
            {
                float4 _2098 = heap_nu_Texture2D_float4(min(min((_2076 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_2085, _634, _2086), _2087));
                float _2100 = _2098.y;
                float _2101 = _2098.z;
                float _2102 = _2098.w;
                precise float _2103 = _2100 * _1519;
                bool _2105 = _1519 == 0.0f;
                precise float _2109 = _2101 * _1519;
                precise float _2114 = _2102 * _1519;
                _2119 = asuint(((_2101 == 0.0f) || _2105) ? 0.0f : _2109);
                _2120 = asuint(((_2102 == 0.0f) || _2105) ? 0.0f : _2114);
                _2121 = asuint(((_2100 == 0.0f) || _2105) ? 0.0f : _2103);
            }
            uint _2145;
            uint _2146;
            uint _2147;
            if (_1637)
            {
                _2145 = _2119;
                _2146 = _2120;
                _2147 = _2121;
            }
            else
            {
                float4 _2131 = heap_nu_Texture2D_float4(min(min((_2076 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_2084, _2087));
                _2145 = asuint(mad(_2131.z, _1633, asfloat(_2119)));
                _2146 = asuint(mad(_2131.w, _1633, asfloat(_2120)));
                _2147 = asuint(mad(_2131.y, _1633, asfloat(_2121)));
            }
            float _2148 = asfloat(_2145);
            precise float _2149 = _2148 - asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2058 < _1405) ? _2057 : _2058), 2147483584u) >> 2u) * 4 + 0));
            precise float _2150 = _1679 * _1578;
            float _2155 = clamp(((_1679 == 0.0f) || (_1578 == 0.0f)) ? 0.0f : _2150, 0.0f, 1.0f);
            uint _2156 = asuint(_2155);
            precise float _2157 = _1919 * _1582;
            float _2162 = clamp(((_1919 == 0.0f) || (_1582 == 0.0f)) ? 0.0f : _2157, 0.0f, 1.0f);
            uint _2163 = asuint(_2162);
            precise float _2164 = _2001 * _1580;
            float _2169 = clamp(((_2001 == 0.0f) || (_1580 == 0.0f)) ? 0.0f : _2164, 0.0f, 1.0f);
            uint _2170 = asuint(_2169);
            precise float _2171 = (-0.20000000298023223876953125f) + asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1493 < _1405) ? _1492 : _1493), 2147483584u) >> 2u) * 4 + 0));
            precise float _2173 = (-0.20000000298023223876953125f) + asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1745 < _1405) ? _1744 : _1745), 2147483584u) >> 2u) * 4 + 0));
            precise float _2174 = (-0.20000000298023223876953125f) + asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_1899 < _1405) ? _1898 : _1899), 2147483584u) >> 2u) * 4 + 0));
            precise float _2175 = (-0.20000000298023223876953125f) + _2074;
            precise float _2176 = 1.75438594818115234375f * _2171;
            precise float _2181 = 1.75438594818115234375f * _2173;
            uint _2185 = 332u + _398;
            uint _2195 = 336u + _398;
            float _2212 = asfloat(reversebits(60u));
            float _2216 = mad(-19.0f, clamp(_2176, 0.0f, 1.0f), 20.0f);
            float _2219 = mad(-19.0f, clamp(_2181, 0.0f, 1.0f), 20.0f);
            uint _2225 = min(64u, 2047u);
            float4 _2229 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_2185 < _398) ? 332u : _2185), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).Sample(heap_sampler(_2225), float2(mad(0.984375f, _632, _2212), mad(0.984375f, _634, _2212)));
            float _2231 = _2229.x;
            float _2232 = _2229.y;
            float _2233 = _2229.z;
            float4 _2240 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_2195 < _398) ? 336u : _2195), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).Sample(heap_sampler(_2225), float2(mad(0.9921875f, _632, 0.00390625f), mad(0.9921875f, _634, 0.00390625f)));
            float _2242 = _2240.x;
            float _2243 = _2240.y;
            float _2244 = _2240.z;
            precise float _2245 = _2149 * _2056;
            float _2249 = ((_2149 == 0.0f) || (_2056 == 0.0f)) ? 0.0f : _2245;
            uint _2250 = asuint(_2249);
            float _2257 = (((1008981770u | _2250) & 2147483647u) == 0u) ? asfloat(1008981770u & _2250) : max(0.00999999977648258209228515625f, _2249);
            precise float _2258 = _2257 * _1583;
            float _2263 = clamp(((_2257 == 0.0f) || (_1583 == 0.0f)) ? 0.0f : _2258, 0.0f, 1.0f);
            uint _2264 = asuint(_2263);
            float _2271 = (((_2156 | _2163) & 2147483647u) == 0u) ? asfloat(_2156 & _2163) : max(_2155, _2162);
            uint _2273 = asuint(_2271);
            float _2279 = (((_2273 | _2170) & 2147483647u) == 0u) ? asfloat(_2273 & _2170) : max(_2271, _2169);
            uint _2280 = asuint(_2279);
            precise float _2288 = 1.0f / ((((_2280 | _2264) & 2147483647u) == 0u) ? asfloat(_2280 & _2264) : max(_2279, _2263));
            precise float _2289 = _2155 * _2288;
            bool _2291 = _2288 == 0.0f;
            precise float _2294 = _2162 * _2288;
            precise float _2298 = _2169 * _2288;
            precise float _2302 = _2263 * _2288;
            precise float _2306 = 1.75438594818115234375f * _2174;
            precise float _2310 = 1.75438594818115234375f * _2175;
            float _2314 = log2(((_2155 == 0.0f) || _2291) ? 0.0f : _2289);
            float _2315 = mad(-19.0f, clamp(_2306, 0.0f, 1.0f), 20.0f);
            float _2316 = mad(-19.0f, clamp(_2310, 0.0f, 1.0f), 20.0f);
            float _2317 = log2(((_2162 == 0.0f) || _2291) ? 0.0f : _2294);
            float _2318 = log2(((_2169 == 0.0f) || _2291) ? 0.0f : _2298);
            precise float _2319 = _2314 * _2216;
            float _2324 = log2(((_2263 == 0.0f) || _2291) ? 0.0f : _2302);
            precise float _2325 = _2317 * _2219;
            precise float _2330 = _2318 * _2315;
            precise float _2336 = _2324 * _2316;
            precise float _2343 = (-0.001000000047497451305389404296875f) + exp2(((_2314 == 0.0f) || (_2216 == 0.0f)) ? 0.0f : _2319);
            precise float _2346 = (-0.001000000047497451305389404296875f) + exp2(((_2317 == 0.0f) || (_2219 == 0.0f)) ? 0.0f : _2325);
            precise float _2347 = (-0.001000000047497451305389404296875f) + exp2(((_2318 == 0.0f) || (_2315 == 0.0f)) ? 0.0f : _2330);
            precise float _2348 = _2343 + _2346;
            precise float _2349 = (-0.001000000047497451305389404296875f) + exp2(((_2324 == 0.0f) || (_2316 == 0.0f)) ? 0.0f : _2336);
            precise float _2350 = _2347 + _2349;
            precise float _2351 = _2348 + _2350;
            precise float _2352 = 1.0f / _2351;
            precise float _2353 = _2343 * _2352;
            bool _2355 = _2352 == 0.0f;
            float _2358 = clamp(((_2343 == 0.0f) || _2355) ? 0.0f : _2353, 0.0f, 1.0f);
            precise float _2359 = _2346 * _2352;
            float _2363 = clamp(((_2346 == 0.0f) || _2355) ? 0.0f : _2359, 0.0f, 1.0f);
            precise float _2364 = _2347 * _2352;
            float _2368 = clamp(((_2347 == 0.0f) || _2355) ? 0.0f : _2364, 0.0f, 1.0f);
            precise float _2369 = _2349 * _2352;
            float _2373 = clamp(((_2349 == 0.0f) || _2355) ? 0.0f : _2369, 0.0f, 1.0f);
            bool _2374 = 0.040449999272823333740234375f < _2231;
            bool _2376 = _2374 && _1050;
            precise float _2377 = 0.054999999701976776123046875f + _2231;
            float _2379 = _2376 ? _2377 : _2349;
            precise float _2380 = 0.947867333889007568359375f * _2379;
            float _2386 = _2376 ? log2(_2376 ? (_2380) : _2349) : _2349;
            precise float _2387 = 2.400000095367431640625f * _2386;
            float _2391 = _2376 ? (_2387) : _2349;
            precise float _2395 = 0.077399380505084991455078125f * _2231;
            float _2399 = (_2374 ? false : _1050) ? (_2395) : (_2376 ? exp2(_2391) : _2074);
            bool _2400 = 0.040449999272823333740234375f < _2232;
            bool _2401 = _2400 && _1050;
            precise float _2402 = 0.054999999701976776123046875f + _2232;
            float _2403 = _2401 ? _2402 : _2391;
            precise float _2404 = 0.947867333889007568359375f * _2403;
            float _2409 = _2401 ? log2(_2401 ? (_2404) : _2391) : _2391;
            precise float _2410 = 2.400000095367431640625f * _2409;
            float _2413 = _2401 ? (_2410) : _2391;
            precise float _2417 = 0.077399380505084991455078125f * _2232;
            float _2420 = (_2400 ? false : _1050) ? (_2417) : (_2401 ? exp2(_2413) : _2056);
            bool _2421 = 0.040449999272823333740234375f < _2233;
            bool _2422 = _2421 && _1050;
            precise float _2423 = 0.054999999701976776123046875f + _2233;
            float _2424 = _2422 ? _2423 : _2413;
            precise float _2425 = 0.947867333889007568359375f * _2424;
            float _2430 = _2422 ? log2(_2422 ? (_2425) : _2413) : _2413;
            precise float _2431 = 2.400000095367431640625f * _2430;
            precise float _2438 = 0.077399380505084991455078125f * _2233;
            float _2441 = (_2421 ? false : _1050) ? (_2438) : (_2422 ? exp2(_2422 ? (_2431) : _2413) : _2001);
            bool _2442 = 0.0f < _2358;
            uint _2803;
            uint _2804;
            uint _2805;
            uint _2806;
            uint _2807;
            uint _2808;
            uint _2809;
            uint _2810;
            uint _2811;
            if (_2442 ? false : true)
            {
                _2803 = 0u;
                _2804 = 0u;
                _2805 = 0u;
                _2806 = 0u;
                _2807 = 0u;
                _2808 = 0u;
                _2809 = 0u;
                _2810 = 0u;
                _2811 = 0u;
            }
            else
            {
                uint _2444 = _1382 + 52u;
                uint _2445 = _2444 + _1405;
                float _2452 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2445 < _1405) ? _2444 : _2445), 2147483584u) >> 2u) * 4 + 0));
                uint _2453 = _1382 + 112u;
                uint _2454 = _2453 + _1405;
                uint _2463 = _1382 + 20u;
                uint _2464 = _2463 + _1405;
                float _2471 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2464 < _1405) ? _2463 : _2464), 2147483584u) >> 2u) * 4 + 0));
                uint _2472 = _1382 + 24u;
                uint _2473 = _2472 + _1405;
                float _2480 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2473 < _1405) ? _2472 : _2473), 2147483584u) >> 2u) * 4 + 0));
                uint _2481 = _1382 + 28u;
                uint _2482 = _2481 + _1405;
                float _2489 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2482 < _1405) ? _2481 : _2482), 2147483584u) >> 2u) * 4 + 0));
                uint _2490 = _1382 + 44u;
                uint _2491 = _2490 + _1405;
                float _2498 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2491 < _1405) ? _2490 : _2491), 2147483584u) >> 2u) * 4 + 0));
                uint _2499 = _1382 + 48u;
                uint _2500 = _2499 + _1405;
                float _2507 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2500 < _1405) ? _2499 : _2500), 2147483584u) >> 2u) * 4 + 0));
                uint _2508 = _1382 + 116u;
                uint _2510 = _2508 + _1405;
                uint _2519 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2454 < _1405) ? _2453 : _2454), 2147483584u) >> 2u) * 4 + 0))) << 5u;
                uint _2551;
                uint _2552;
                uint _2553;
                if (_1598)
                {
                    _2551 = 0u;
                    _2552 = 0u;
                    _2553 = 0u;
                }
                else
                {
                    float4 _2530 = heap_nu_Texture2D_float4(min(min((_2519 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_1595, _634, _1596), _1597));
                    float _2532 = _2530.x;
                    float _2533 = _2530.y;
                    float _2534 = _2530.z;
                    precise float _2535 = _2532 * _1519;
                    bool _2537 = _1519 == 0.0f;
                    precise float _2541 = _2533 * _1519;
                    precise float _2546 = _2534 * _1519;
                    _2551 = asuint(((_2534 == 0.0f) || _2537) ? 0.0f : _2546);
                    _2552 = asuint(((_2533 == 0.0f) || _2537) ? 0.0f : _2541);
                    _2553 = asuint(((_2532 == 0.0f) || _2537) ? 0.0f : _2535);
                }
                uint _2577;
                uint _2578;
                uint _2579;
                if (_1637)
                {
                    _2577 = _2551;
                    _2578 = _2552;
                    _2579 = _2553;
                }
                else
                {
                    float4 _2563 = heap_nu_Texture2D_float4(min(min((_2519 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_1594, _1597));
                    _2577 = asuint(mad(_2563.z, _1633, asfloat(_2551)));
                    _2578 = asuint(mad(_2563.y, _1633, asfloat(_2552)));
                    _2579 = asuint(mad(_2563.x, _1633, asfloat(_2553)));
                }
                float _2580 = asfloat(_2578);
                precise float _2581 = 0.7153999805450439453125f * _2580;
                float _2586 = asfloat(_1662);
                precise float _2587 = 1.0f - _2586;
                precise float _2589 = _2452 * _2420;
                bool _2590 = _2452 == 0.0f;
                precise float _2594 = _2452 * _2399;
                float _2598 = asfloat(_2579);
                precise float _2601 = _2452 * _2441;
                bool _2605 = _2442 && _1051;
                precise float _2608 = _2471 * _2586;
                bool _2610 = _2586 == 0.0f;
                float _2612 = ((_2471 == 0.0f) || _2610) ? 0.0f : _2608;
                float _2613 = asfloat(_2577);
                float _2614 = mad(0.07209999859333038330078125f, _2613, mad(0.2125000059604644775390625f, _2598, _2581));
                float _2616 = asfloat(((0.0f < _2471) && _2605) ? asuint(_2587) : _1662);
                precise float _2617 = _2507 * _2616;
                float _2621 = ((_2507 == 0.0f) || (_2616 == 0.0f)) ? 0.0f : _2617;
                precise float _2622 = (-0.0f) - _2580;
                precise float _2624 = (-0.0f) - _2598;
                precise float _2626 = (-0.0f) - _2613;
                float _2628 = mad(mad((_2590 || (_2420 == 0.0f)) ? 0.0f : _2589, _2614, _2622), _2621, _2580);
                float _2629 = mad(mad((_2590 || (_2399 == 0.0f)) ? 0.0f : _2594, _2614, _2624), _2621, _2598);
                float _2630 = mad(mad((_2590 || (_2441 == 0.0f)) ? 0.0f : _2601, _2614, _2626), _2621, _2613);
                precise float _2631 = _2480 * _2242;
                bool _2632 = _2480 == 0.0f;
                precise float _2636 = _2480 * _2243;
                precise float _2640 = 0.7153999805450439453125f * _2628;
                precise float _2643 = _2480 * _2244;
                float _2648 = mad(0.07209999859333038330078125f, _2630, mad(0.2125000059604644775390625f, _2629, _2640));
                precise float _2649 = (-0.0f) - _2629;
                precise float _2651 = (-0.0f) - _2628;
                precise float _2653 = (-0.0f) - _2630;
                float _2655 = mad(mad(_2631, _2648, _2649), _2612, _2629);
                float _2656 = mad(mad(_2636, _2648, _2651), _2612, _2628);
                float _2657 = mad(mad(_2643, _2648, _2653), _2612, _2630);
                uint _2658 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2510 < _1405) ? _2508 : _2510), 2147483584u) >> 2u) * 4 + 0))) << 5u;
                precise float _2659 = _2655 * _2358;
                bool _2661 = _2358 == 0.0f;
                precise float _2665 = _2656 * _2358;
                precise float _2670 = _2657 * _2358;
                uint _2700;
                uint _2701;
                if (_1598)
                {
                    _2700 = 0u;
                    _2701 = 0u;
                }
                else
                {
                    float4 _2685 = heap_nu_Texture2D_float4(min(min((_2658 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_1595, _634, _1596), _1597));
                    float _2687 = _2685.x;
                    float _2688 = _2685.y;
                    precise float _2689 = _2687 * _1519;
                    bool _2691 = _1519 == 0.0f;
                    precise float _2695 = _2688 * _1519;
                    _2700 = asuint(((_2688 == 0.0f) || _2691) ? 0.0f : _2695);
                    _2701 = asuint(((_2687 == 0.0f) || _2691) ? 0.0f : _2689);
                }
                uint _2721;
                uint _2722;
                if (_1637)
                {
                    _2721 = _2700;
                    _2722 = _2701;
                }
                else
                {
                    float4 _2711 = heap_nu_Texture2D_float4(min(min((_2658 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_1594, _1597));
                    _2721 = asuint(mad(_2711.y, _1633, asfloat(_2700)));
                    _2722 = asuint(mad(_2711.x, _1633, asfloat(_2701)));
                }
                float _2724 = mad(asfloat(_2721), 2.0f, -1.0f);
                float _2728 = mad(asfloat(_2722), 2.0f, -1.0f);
                precise float _2733 = (-0.0f) - _2724;
                precise float _2735 = _2728 * _2489;
                bool _2737 = _2489 == 0.0f;
                precise float _2741 = _2724 * _2489;
                precise float _2746 = (-0.0f) - _2728;
                float _2747 = mad(_2746, _2728, mad(_2733, _2724, 1.0f));
                uint _2748 = asuint(_2747);
                bool _2749 = ((1.0f < _2489) || (1.0f > _2489)) && _2605;
                precise float _2752 = _2358 * _2586;
                float _2754 = (_2661 || _2610) ? 0.0f : _2752;
                float _2765 = mad(asfloat(_2749 ? asuint(((_2728 == 0.0f) || _2737) ? 0.0f : _2735) : asuint(_2728)), 0.5f, 0.5f);
                float _2768 = mad(asfloat(_2749 ? asuint(((_2724 == 0.0f) || _2737) ? 0.0f : _2741) : asuint(_2724)), 0.5f, 0.5f);
                precise float _2769 = _2754 * _2498;
                float _2775 = asfloat(_1663);
                precise float _2776 = _2358 * _2775;
                precise float _2782 = _2765 * _2358;
                precise float _2787 = _2768 * _2358;
                float _2792 = mad(sqrt((((953267991u | _2748) & 2147483647u) == 0u) ? asfloat(953267991u & _2748) : max(9.9999997473787516355514526367188e-05f, _2747)), 0.5f, 0.5f);
                precise float _2793 = _2792 * _2358;
                precise float _2798 = _2358 * _1664;
                _2803 = asuint(((_2754 == 0.0f) || (_2498 == 0.0f)) ? 0.0f : _2769);
                _2804 = asuint(((_2657 == 0.0f) || _2661) ? 0.0f : _2670);
                _2805 = asuint(((_2656 == 0.0f) || _2661) ? 0.0f : _2665);
                _2806 = asuint(((_2655 == 0.0f) || _2661) ? 0.0f : _2659);
                _2807 = asuint((_2661 || (_2775 == 0.0f)) ? 0.0f : _2776);
                _2808 = asuint(((_2765 == 0.0f) || _2661) ? 0.0f : _2782);
                _2809 = asuint(((_2768 == 0.0f) || _2661) ? 0.0f : _2787);
                _2810 = asuint((_2661 || (_1664 == 0.0f)) ? 0.0f : _2798);
                _2811 = asuint(((_2792 == 0.0f) || _2661) ? 0.0f : _2793);
            }
            bool _2812 = 0.0f < _2363;
            uint _3146;
            uint _3147;
            uint _3148;
            uint _3149;
            uint _3150;
            uint _3151;
            uint _3152;
            uint _3153;
            uint _3154;
            if (_2812 ? false : true)
            {
                _3146 = _2803;
                _3147 = _2804;
                _3148 = _2805;
                _3149 = _2806;
                _3150 = _2807;
                _3151 = _2808;
                _3152 = _2809;
                _3153 = _2810;
                _3154 = _2811;
            }
            else
            {
                uint _2814 = _1680 + 52u;
                uint _2815 = _2814 + _1405;
                float _2822 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2815 < _1405) ? _2814 : _2815), 2147483584u) >> 2u) * 4 + 0));
                uint _2823 = _1680 + 112u;
                uint _2824 = _2823 + _1405;
                uint _2833 = _1680 + 20u;
                uint _2834 = _2833 + _1405;
                float _2841 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2834 < _1405) ? _2833 : _2834), 2147483584u) >> 2u) * 4 + 0));
                uint _2842 = _1680 + 24u;
                uint _2843 = _2842 + _1405;
                float _2850 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2843 < _1405) ? _2842 : _2843), 2147483584u) >> 2u) * 4 + 0));
                uint _2851 = _1680 + 28u;
                uint _2852 = _2851 + _1405;
                float _2859 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2852 < _1405) ? _2851 : _2852), 2147483584u) >> 2u) * 4 + 0));
                uint _2860 = _1680 + 44u;
                uint _2861 = _2860 + _1405;
                uint _2869 = _1680 + 48u;
                uint _2870 = _2869 + _1405;
                float _2877 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2870 < _1405) ? _2869 : _2870), 2147483584u) >> 2u) * 4 + 0));
                uint _2878 = _1680 + 116u;
                uint _2879 = _2878 + _1405;
                uint _2888 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2824 < _1405) ? _2823 : _2824), 2147483584u) >> 2u) * 4 + 0))) << 5u;
                uint _2920;
                uint _2921;
                uint _2922;
                if (_1598)
                {
                    _2920 = 0u;
                    _2921 = 0u;
                    _2922 = 0u;
                }
                else
                {
                    float4 _2899 = heap_nu_Texture2D_float4(min(min((_2888 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_1763, _634, _1764), _1765));
                    float _2901 = _2899.x;
                    float _2902 = _2899.y;
                    float _2903 = _2899.z;
                    precise float _2904 = _2901 * _1519;
                    bool _2906 = _1519 == 0.0f;
                    precise float _2910 = _2902 * _1519;
                    precise float _2915 = _2903 * _1519;
                    _2920 = asuint(((_2903 == 0.0f) || _2906) ? 0.0f : _2915);
                    _2921 = asuint(((_2902 == 0.0f) || _2906) ? 0.0f : _2910);
                    _2922 = asuint(((_2901 == 0.0f) || _2906) ? 0.0f : _2904);
                }
                uint _2946;
                uint _2947;
                uint _2948;
                if (_1637)
                {
                    _2946 = _2920;
                    _2947 = _2921;
                    _2948 = _2922;
                }
                else
                {
                    float4 _2932 = heap_nu_Texture2D_float4(min(min((_2888 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_1762, _1765));
                    _2946 = asuint(mad(_2932.z, _1633, asfloat(_2920)));
                    _2947 = asuint(mad(_2932.y, _1633, asfloat(_2921)));
                    _2948 = asuint(mad(_2932.x, _1633, asfloat(_2922)));
                }
                float _2949 = asfloat(_2947);
                precise float _2950 = 0.7153999805450439453125f * _2949;
                float _2954 = asfloat(_1824);
                precise float _2955 = 1.0f - _2954;
                precise float _2957 = _2822 * _2420;
                bool _2958 = _2822 == 0.0f;
                precise float _2962 = _2822 * _2399;
                float _2966 = asfloat(_2948);
                precise float _2968 = _2822 * _2441;
                bool _2972 = _2812 && _1051;
                precise float _2975 = _2841 * _2954;
                bool _2977 = _2954 == 0.0f;
                float _2979 = ((_2841 == 0.0f) || _2977) ? 0.0f : _2975;
                uint _2980 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2879 < _1405) ? _2878 : _2879), 2147483584u) >> 2u) * 4 + 0))) << 5u;
                float _2981 = asfloat(_2946);
                float _2982 = mad(0.07209999859333038330078125f, _2981, mad(0.2125000059604644775390625f, _2966, _2950));
                float _2983 = asfloat(((0.0f < _2841) && _2972) ? asuint(_2955) : _1824);
                precise float _2984 = _2877 * _2983;
                float _2988 = ((_2877 == 0.0f) || (_2983 == 0.0f)) ? 0.0f : _2984;
                precise float _2989 = (-0.0f) - _2949;
                precise float _2991 = (-0.0f) - _2966;
                precise float _2993 = (-0.0f) - _2981;
                float _2995 = mad(mad((_2958 || (_2420 == 0.0f)) ? 0.0f : _2957, _2982, _2989), _2988, _2949);
                float _2996 = mad(mad((_2958 || (_2399 == 0.0f)) ? 0.0f : _2962, _2982, _2991), _2988, _2966);
                float _2997 = mad(mad((_2958 || (_2441 == 0.0f)) ? 0.0f : _2968, _2982, _2993), _2988, _2981);
                precise float _2998 = _2850 * _2242;
                bool _2999 = _2850 == 0.0f;
                precise float _3003 = _2850 * _2243;
                precise float _3007 = 0.7153999805450439453125f * _2995;
                precise float _3010 = _2850 * _2244;
                float _3015 = mad(0.07209999859333038330078125f, _2997, mad(0.2125000059604644775390625f, _2996, _3007));
                precise float _3016 = (-0.0f) - _2996;
                precise float _3018 = (-0.0f) - _2995;
                precise float _3020 = (-0.0f) - _2997;
                uint _3059;
                uint _3060;
                if (_1598)
                {
                    _3059 = 0u;
                    _3060 = 0u;
                }
                else
                {
                    float4 _3044 = heap_nu_Texture2D_float4(min(min((_2980 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_1763, _634, _1764), _1765));
                    float _3046 = _3044.x;
                    float _3047 = _3044.y;
                    precise float _3048 = _3046 * _1519;
                    bool _3050 = _1519 == 0.0f;
                    precise float _3054 = _3047 * _1519;
                    _3059 = asuint(((_3047 == 0.0f) || _3050) ? 0.0f : _3054);
                    _3060 = asuint(((_3046 == 0.0f) || _3050) ? 0.0f : _3048);
                }
                uint _3080;
                uint _3081;
                if (_1637)
                {
                    _3080 = _3059;
                    _3081 = _3060;
                }
                else
                {
                    float4 _3070 = heap_nu_Texture2D_float4(min(min((_2980 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_1762, _1765));
                    _3080 = asuint(mad(_3070.y, _1633, asfloat(_3059)));
                    _3081 = asuint(mad(_3070.x, _1633, asfloat(_3060)));
                }
                float _3083 = mad(asfloat(_3080), 2.0f, -1.0f);
                float _3086 = mad(asfloat(_3081), 2.0f, -1.0f);
                precise float _3091 = _2363 * _2954;
                precise float _3099 = (-0.0f) - _3083;
                precise float _3101 = _3083 * _2859;
                bool _3103 = _2859 == 0.0f;
                precise float _3107 = _3086 * _2859;
                precise float _3118 = (-0.0f) - _3086;
                float _3119 = mad(_3118, _3086, mad(_3099, _3083, 1.0f));
                uint _3120 = asuint(_3119);
                bool _3121 = ((1.0f < _2859) || (1.0f > _2859)) && _2972;
                _3146 = asuint(mad(((_2363 == 0.0f) || _2977) ? 0.0f : _3091, asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_2861 < _1405) ? _2860 : _2861), 2147483584u) >> 2u) * 4 + 0)), asfloat(_2803)));
                _3147 = asuint(mad(mad(mad(_3010, _3015, _3020), _2979, _2997), _2363, asfloat(_2804)));
                _3148 = asuint(mad(mad(mad(_3003, _3015, _3018), _2979, _2995), _2363, asfloat(_2805)));
                _3149 = asuint(mad(mad(mad(_2998, _3015, _3016), _2979, _2996), _2363, asfloat(_2806)));
                _3150 = asuint(mad(_2363, asfloat(_1825), asfloat(_2807)));
                _3151 = asuint(mad(mad(asfloat(_3121 ? asuint(((_3086 == 0.0f) || _3103) ? 0.0f : _3107) : asuint(_3086)), 0.5f, 0.5f), _2363, asfloat(_2808)));
                _3152 = asuint(mad(mad(asfloat(_3121 ? asuint(((_3083 == 0.0f) || _3103) ? 0.0f : _3101) : asuint(_3083)), 0.5f, 0.5f), _2363, asfloat(_2809)));
                _3153 = asuint(mad(_2363, _1826, asfloat(_2810)));
                _3154 = asuint(mad(mad(sqrt((((953267991u | _3120) & 2147483647u) == 0u) ? asfloat(953267991u & _3120) : max(9.9999997473787516355514526367188e-05f, _3119)), 0.5f, 0.5f), _2363, asfloat(_2811)));
            }
            bool _3155 = 0.0f < _2368;
            uint _3489;
            uint _3490;
            uint _3491;
            uint _3492;
            uint _3493;
            uint _3494;
            uint _3495;
            uint _3496;
            uint _3497;
            if (_3155 ? false : true)
            {
                _3489 = _3146;
                _3490 = _3147;
                _3491 = _3148;
                _3492 = _3149;
                _3493 = _3150;
                _3494 = _3151;
                _3495 = _3152;
                _3496 = _3153;
                _3497 = _3154;
            }
            else
            {
                uint _3157 = _1834 + 52u;
                uint _3158 = _3157 + _1405;
                float _3165 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3158 < _1405) ? _3157 : _3158), 2147483584u) >> 2u) * 4 + 0));
                uint _3166 = _1834 + 112u;
                uint _3167 = _3166 + _1405;
                uint _3176 = _1834 + 20u;
                uint _3177 = _3176 + _1405;
                float _3184 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3177 < _1405) ? _3176 : _3177), 2147483584u) >> 2u) * 4 + 0));
                uint _3185 = _1834 + 24u;
                uint _3186 = _3185 + _1405;
                float _3193 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3186 < _1405) ? _3185 : _3186), 2147483584u) >> 2u) * 4 + 0));
                uint _3194 = _1834 + 28u;
                uint _3195 = _3194 + _1405;
                float _3202 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3195 < _1405) ? _3194 : _3195), 2147483584u) >> 2u) * 4 + 0));
                uint _3203 = _1834 + 44u;
                uint _3204 = _3203 + _1405;
                uint _3212 = _1834 + 48u;
                uint _3213 = _3212 + _1405;
                float _3220 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3213 < _1405) ? _3212 : _3213), 2147483584u) >> 2u) * 4 + 0));
                uint _3221 = _1834 + 116u;
                uint _3222 = _3221 + _1405;
                uint _3231 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3167 < _1405) ? _3166 : _3167), 2147483584u) >> 2u) * 4 + 0))) << 5u;
                uint _3263;
                uint _3264;
                uint _3265;
                if (_1598)
                {
                    _3263 = 0u;
                    _3264 = 0u;
                    _3265 = 0u;
                }
                else
                {
                    float4 _3242 = heap_nu_Texture2D_float4(min(min((_3231 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_1921, _634, _1922), _1923));
                    float _3244 = _3242.x;
                    float _3245 = _3242.y;
                    float _3246 = _3242.z;
                    precise float _3247 = _3244 * _1519;
                    bool _3249 = _1519 == 0.0f;
                    precise float _3253 = _3245 * _1519;
                    precise float _3258 = _3246 * _1519;
                    _3263 = asuint(((_3246 == 0.0f) || _3249) ? 0.0f : _3258);
                    _3264 = asuint(((_3245 == 0.0f) || _3249) ? 0.0f : _3253);
                    _3265 = asuint(((_3244 == 0.0f) || _3249) ? 0.0f : _3247);
                }
                uint _3289;
                uint _3290;
                uint _3291;
                if (_1637)
                {
                    _3289 = _3263;
                    _3290 = _3264;
                    _3291 = _3265;
                }
                else
                {
                    float4 _3275 = heap_nu_Texture2D_float4(min(min((_3231 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_1926, _1923));
                    _3289 = asuint(mad(_3275.z, _1633, asfloat(_3263)));
                    _3290 = asuint(mad(_3275.y, _1633, asfloat(_3264)));
                    _3291 = asuint(mad(_3275.x, _1633, asfloat(_3265)));
                }
                float _3292 = asfloat(_3290);
                precise float _3293 = 0.7153999805450439453125f * _3292;
                float _3297 = asfloat(_1985);
                precise float _3298 = 1.0f - _3297;
                precise float _3300 = _3165 * _2420;
                bool _3301 = _3165 == 0.0f;
                precise float _3305 = _3165 * _2399;
                float _3309 = asfloat(_3291);
                precise float _3311 = _3165 * _2441;
                bool _3315 = _3155 && _1051;
                precise float _3318 = _3184 * _3297;
                bool _3320 = _3297 == 0.0f;
                float _3322 = ((_3184 == 0.0f) || _3320) ? 0.0f : _3318;
                uint _3323 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3222 < _1405) ? _3221 : _3222), 2147483584u) >> 2u) * 4 + 0))) << 5u;
                float _3324 = asfloat(_3289);
                float _3325 = mad(0.07209999859333038330078125f, _3324, mad(0.2125000059604644775390625f, _3309, _3293));
                float _3326 = asfloat(((0.0f < _3184) && _3315) ? asuint(_3298) : _1985);
                precise float _3327 = _3220 * _3326;
                float _3331 = ((_3220 == 0.0f) || (_3326 == 0.0f)) ? 0.0f : _3327;
                precise float _3332 = (-0.0f) - _3292;
                precise float _3334 = (-0.0f) - _3309;
                precise float _3336 = (-0.0f) - _3324;
                float _3338 = mad(mad((_3301 || (_2420 == 0.0f)) ? 0.0f : _3300, _3325, _3332), _3331, _3292);
                float _3339 = mad(mad((_3301 || (_2399 == 0.0f)) ? 0.0f : _3305, _3325, _3334), _3331, _3309);
                float _3340 = mad(mad((_3301 || (_2441 == 0.0f)) ? 0.0f : _3311, _3325, _3336), _3331, _3324);
                precise float _3341 = _3193 * _2242;
                bool _3342 = _3193 == 0.0f;
                precise float _3346 = _3193 * _2243;
                precise float _3350 = 0.7153999805450439453125f * _3338;
                precise float _3353 = _3193 * _2244;
                float _3358 = mad(0.07209999859333038330078125f, _3340, mad(0.2125000059604644775390625f, _3339, _3350));
                precise float _3359 = (-0.0f) - _3339;
                precise float _3361 = (-0.0f) - _3338;
                precise float _3363 = (-0.0f) - _3340;
                uint _3402;
                uint _3403;
                if (_1598)
                {
                    _3402 = 0u;
                    _3403 = 0u;
                }
                else
                {
                    float4 _3387 = heap_nu_Texture2D_float4(min(min((_3323 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_1921, _634, _1922), _1923));
                    float _3389 = _3387.x;
                    float _3390 = _3387.y;
                    precise float _3391 = _3389 * _1519;
                    bool _3393 = _1519 == 0.0f;
                    precise float _3397 = _3390 * _1519;
                    _3402 = asuint(((_3390 == 0.0f) || _3393) ? 0.0f : _3397);
                    _3403 = asuint(((_3389 == 0.0f) || _3393) ? 0.0f : _3391);
                }
                uint _3423;
                uint _3424;
                if (_1637)
                {
                    _3423 = _3402;
                    _3424 = _3403;
                }
                else
                {
                    float4 _3413 = heap_nu_Texture2D_float4(min(min((_3323 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_1926, _1923));
                    _3423 = asuint(mad(_3413.y, _1633, asfloat(_3402)));
                    _3424 = asuint(mad(_3413.x, _1633, asfloat(_3403)));
                }
                float _3426 = mad(asfloat(_3423), 2.0f, -1.0f);
                float _3429 = mad(asfloat(_3424), 2.0f, -1.0f);
                precise float _3434 = _2368 * _3297;
                precise float _3442 = (-0.0f) - _3426;
                precise float _3444 = _3426 * _3202;
                bool _3446 = _3202 == 0.0f;
                precise float _3450 = _3429 * _3202;
                precise float _3461 = (-0.0f) - _3429;
                float _3462 = mad(_3461, _3429, mad(_3442, _3426, 1.0f));
                uint _3463 = asuint(_3462);
                bool _3464 = ((1.0f < _3202) || (1.0f > _3202)) && _3315;
                _3489 = asuint(mad(((_2368 == 0.0f) || _3320) ? 0.0f : _3434, asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3204 < _1405) ? _3203 : _3204), 2147483584u) >> 2u) * 4 + 0)), asfloat(_3146)));
                _3490 = asuint(mad(mad(mad(_3353, _3358, _3363), _3322, _3340), _2368, asfloat(_3147)));
                _3491 = asuint(mad(mad(mad(_3346, _3358, _3361), _3322, _3338), _2368, asfloat(_3148)));
                _3492 = asuint(mad(mad(mad(_3341, _3358, _3359), _3322, _3339), _2368, asfloat(_3149)));
                _3493 = asuint(mad(_2368, asfloat(_1986), asfloat(_3150)));
                _3494 = asuint(mad(mad(asfloat(_3464 ? asuint(((_3429 == 0.0f) || _3446) ? 0.0f : _3450) : asuint(_3429)), 0.5f, 0.5f), _2368, asfloat(_3151)));
                _3495 = asuint(mad(mad(asfloat(_3464 ? asuint(((_3426 == 0.0f) || _3446) ? 0.0f : _3444) : asuint(_3426)), 0.5f, 0.5f), _2368, asfloat(_3152)));
                _3496 = asuint(mad(_2368, _1987, asfloat(_3153)));
                _3497 = asuint(mad(mad(sqrt((((953267991u | _3463) & 2147483647u) == 0u) ? asfloat(953267991u & _3463) : max(9.9999997473787516355514526367188e-05f, _3462)), 0.5f, 0.5f), _2368, asfloat(_3154)));
            }
            bool _3498 = 0.0f < _2373;
            uint _3832;
            uint _3833;
            uint _3834;
            uint _3835;
            uint _3836;
            uint _3837;
            uint _3838;
            uint _3839;
            uint _3840;
            if (_3498 ? false : true)
            {
                _3832 = _3489;
                _3833 = _3490;
                _3834 = _3491;
                _3835 = _3492;
                _3836 = _3493;
                _3837 = _3494;
                _3838 = _3495;
                _3839 = _3496;
                _3840 = _3497;
            }
            else
            {
                uint _3500 = _2002 + 52u;
                uint _3501 = _3500 + _1405;
                float _3508 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3501 < _1405) ? _3500 : _3501), 2147483584u) >> 2u) * 4 + 0));
                uint _3509 = _2002 + 112u;
                uint _3510 = _3509 + _1405;
                uint _3519 = _2002 + 20u;
                uint _3520 = _3519 + _1405;
                float _3527 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3520 < _1405) ? _3519 : _3520), 2147483584u) >> 2u) * 4 + 0));
                uint _3528 = _2002 + 24u;
                uint _3529 = _3528 + _1405;
                float _3536 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3529 < _1405) ? _3528 : _3529), 2147483584u) >> 2u) * 4 + 0));
                uint _3537 = _2002 + 28u;
                uint _3538 = _3537 + _1405;
                float _3545 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3538 < _1405) ? _3537 : _3538), 2147483584u) >> 2u) * 4 + 0));
                uint _3546 = _2002 + 44u;
                uint _3547 = _3546 + _1405;
                uint _3555 = _2002 + 48u;
                uint _3556 = _3555 + _1405;
                float _3563 = asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3556 < _1405) ? _3555 : _3556), 2147483584u) >> 2u) * 4 + 0));
                uint _3564 = _2002 + 116u;
                uint _3565 = _3564 + _1405;
                uint _3574 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3510 < _1405) ? _3509 : _3510), 2147483584u) >> 2u) * 4 + 0))) << 5u;
                uint _3606;
                uint _3607;
                uint _3608;
                if (_1598)
                {
                    _3606 = 0u;
                    _3607 = 0u;
                    _3608 = 0u;
                }
                else
                {
                    float4 _3585 = heap_nu_Texture2D_float4(min(min((_3574 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_2085, _634, _2086), _2087));
                    float _3587 = _3585.x;
                    float _3588 = _3585.y;
                    float _3589 = _3585.z;
                    precise float _3590 = _3587 * _1519;
                    bool _3592 = _1519 == 0.0f;
                    precise float _3596 = _3588 * _1519;
                    precise float _3601 = _3589 * _1519;
                    _3606 = asuint(((_3589 == 0.0f) || _3592) ? 0.0f : _3601);
                    _3607 = asuint(((_3588 == 0.0f) || _3592) ? 0.0f : _3596);
                    _3608 = asuint(((_3587 == 0.0f) || _3592) ? 0.0f : _3590);
                }
                uint _3632;
                uint _3633;
                uint _3634;
                if (_1637)
                {
                    _3632 = _3606;
                    _3633 = _3607;
                    _3634 = _3608;
                }
                else
                {
                    float4 _3618 = heap_nu_Texture2D_float4(min(min((_3574 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_2084, _2087));
                    _3632 = asuint(mad(_3618.z, _1633, asfloat(_3606)));
                    _3633 = asuint(mad(_3618.y, _1633, asfloat(_3607)));
                    _3634 = asuint(mad(_3618.x, _1633, asfloat(_3608)));
                }
                float _3635 = asfloat(_3633);
                precise float _3636 = 0.7153999805450439453125f * _3635;
                float _3640 = asfloat(_2146);
                precise float _3641 = 1.0f - _3640;
                precise float _3643 = _3508 * _2420;
                bool _3644 = _3508 == 0.0f;
                precise float _3648 = _3508 * _2399;
                float _3652 = asfloat(_3634);
                precise float _3654 = _3508 * _2441;
                bool _3658 = _3498 && _1051;
                precise float _3661 = _3527 * _3640;
                bool _3663 = _3640 == 0.0f;
                float _3665 = ((_3527 == 0.0f) || _3663) ? 0.0f : _3661;
                uint _3666 = asuint(asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3565 < _1405) ? _3564 : _3565), 2147483584u) >> 2u) * 4 + 0))) << 5u;
                float _3667 = asfloat(_3632);
                float _3668 = mad(0.07209999859333038330078125f, _3667, mad(0.2125000059604644775390625f, _3652, _3636));
                float _3669 = asfloat(((0.0f < _3527) && _3658) ? asuint(_3641) : _2146);
                precise float _3670 = _3563 * _3669;
                float _3674 = ((_3563 == 0.0f) || (_3669 == 0.0f)) ? 0.0f : _3670;
                precise float _3675 = (-0.0f) - _3635;
                precise float _3677 = (-0.0f) - _3652;
                precise float _3679 = (-0.0f) - _3667;
                float _3681 = mad(mad((_3644 || (_2420 == 0.0f)) ? 0.0f : _3643, _3668, _3675), _3674, _3635);
                float _3682 = mad(mad((_3644 || (_2399 == 0.0f)) ? 0.0f : _3648, _3668, _3677), _3674, _3652);
                float _3683 = mad(mad((_3644 || (_2441 == 0.0f)) ? 0.0f : _3654, _3668, _3679), _3674, _3667);
                precise float _3684 = _3536 * _2242;
                bool _3685 = _3536 == 0.0f;
                precise float _3689 = _3536 * _2243;
                precise float _3693 = 0.7153999805450439453125f * _3681;
                precise float _3696 = _3536 * _2244;
                float _3701 = mad(0.07209999859333038330078125f, _3683, mad(0.2125000059604644775390625f, _3682, _3693));
                precise float _3702 = (-0.0f) - _3682;
                precise float _3704 = (-0.0f) - _3681;
                precise float _3706 = (-0.0f) - _3683;
                uint _3745;
                uint _3746;
                if (_1598)
                {
                    _3745 = 0u;
                    _3746 = 0u;
                }
                else
                {
                    float4 _3730 = heap_nu_Texture2D_float4(min(min((_3666 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(mad(_2085, _634, _2086), _2087));
                    float _3732 = _3730.x;
                    float _3733 = _3730.y;
                    precise float _3734 = _3732 * _1519;
                    bool _3736 = _1519 == 0.0f;
                    precise float _3740 = _3733 * _1519;
                    _3745 = asuint(((_3733 == 0.0f) || _3736) ? 0.0f : _3740);
                    _3746 = asuint(((_3732 == 0.0f) || _3736) ? 0.0f : _3734);
                }
                uint _3766;
                uint _3767;
                if (_1637)
                {
                    _3766 = _3745;
                    _3767 = _3746;
                }
                else
                {
                    float4 _3756 = heap_nu_Texture2D_float4(min(min((_3666 >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(min(67u, 2047u)), float2(_2084, _2087));
                    _3766 = asuint(mad(_3756.y, _1633, asfloat(_3745)));
                    _3767 = asuint(mad(_3756.x, _1633, asfloat(_3746)));
                }
                float _3769 = mad(asfloat(_3766), 2.0f, -1.0f);
                float _3772 = mad(asfloat(_3767), 2.0f, -1.0f);
                precise float _3784 = (-0.0f) - _3769;
                precise float _3786 = _3769 * _3545;
                bool _3788 = _3545 == 0.0f;
                precise float _3792 = _3772 * _3545;
                precise float _3797 = (-0.0f) - _3772;
                float _3798 = mad(_3797, _3772, mad(_3784, _3769, 1.0f));
                uint _3799 = asuint(_3798);
                bool _3800 = ((1.0f < _3545) || (1.0f > _3545)) && _3658;
                precise float _3803 = _2373 * _3640;
                _3832 = asuint(mad(((_2373 == 0.0f) || _3663) ? 0.0f : _3803, asfloat(heap_ByteAddressBuffer(_1409).Load<uint>((min(((_3547 < _1405) ? _3546 : _3547), 2147483584u) >> 2u) * 4 + 0)), asfloat(_3489)));
                _3833 = asuint(mad(mad(mad(_3696, _3701, _3706), _3665, _3683), _2373, asfloat(_3490)));
                _3834 = asuint(mad(mad(mad(_3689, _3701, _3704), _3665, _3681), _2373, asfloat(_3491)));
                _3835 = asuint(mad(mad(mad(_3684, _3701, _3702), _3665, _3682), _2373, asfloat(_3492)));
                _3836 = asuint(mad(_2373, asfloat(_2147), asfloat(_3493)));
                _3837 = asuint(mad(mad(asfloat(_3800 ? asuint(((_3772 == 0.0f) || _3788) ? 0.0f : _3792) : asuint(_3772)), 0.5f, 0.5f), _2373, asfloat(_3494)));
                _3838 = asuint(mad(mad(asfloat(_3800 ? asuint(((_3769 == 0.0f) || _3788) ? 0.0f : _3786) : asuint(_3769)), 0.5f, 0.5f), _2373, asfloat(_3495)));
                _3839 = asuint(mad(_2373, _2148, asfloat(_3496)));
                _3840 = asuint(mad(mad(sqrt((((953267991u | _3799) & 2147483647u) == 0u) ? asfloat(953267991u & _3799) : max(9.9999997473787516355514526367188e-05f, _3798)), 0.5f, 0.5f), _2373, asfloat(_3497)));
            }
            float _3841 = asfloat(_1100);
            precise float _3849 = asfloat(_3840) + _3841;
            _3851 = _3832;
            _3852 = _3833;
            _3853 = _3834;
            _3854 = _3835;
            _3855 = _3836;
            _3856 = _1100;
            _3857 = asuint(_3849);
            _3858 = asuint(mad(0.5f, _3841, asfloat(_3837)));
            _3859 = asuint(mad(0.5f, _3841, asfloat(_3838)));
            _3860 = _3839;
        }
        float _3861 = mad(-0.015625f, _629, 1.0f);
        precise float _3863 = 0.015625f * _628;
        float _3865 = _3863;
        float _3866 = frac(_3861);
        float _3868 = (_3866 >= 1.0f) ? 0.999999940395355224609375f : _3866;
        uint _3870 = ((uint(int(_884)) << 3u) + uint(int(_890))) * 4u;
        uint _3879 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 128u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _3881 = (_3879 >> 31u) != 0u;
        uint _3892 = _3881 ? (_3879 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_3879, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _3893 = _3870 + _3892;
        uint _3896 = min((_3881 ? 606783u : _3879), 999999u);
        uint _3903 = asuint(asfloat(heap_ByteAddressBuffer(_3896).Load<uint>((min(((_3893 < _3892) ? _3870 : _3893), 2147483584u) >> 2u) * 4 + 0)));
        uint _3905 = (_3903 << 24u) >> 24u;
        bool _3907 = _3905 == 255u;
        float _3909 = float(int(_3905 << 8u));
        precise float _3910 = _3909 * _3861;
        bool _3911 = _3909 == 0.0f;
        uint _3915 = asuint(_3910);
        precise float _3916 = _3909 * _3865;
        uint _3920 = asuint(_3916);
        uint _3925 = QuadReadLaneAt(_3920, 2u);
        float _3928 = asfloat(QuadReadLaneAt(_3915, 0u));
        precise float _3929 = asfloat(QuadReadLaneAt(_3915, 1u)) - _3928;
        precise float _3931 = asfloat(QuadReadLaneAt(_3915, 2u)) - _3928;
        float _3933 = asfloat(QuadReadLaneAt(_3920, 0u));
        precise float _3934 = asfloat(_3925) - _3933;
        precise float _3936 = asfloat(QuadReadLaneAt(_3920, 1u)) - _3933;
        precise float _3937 = _3929 * _3929;
        precise float _3938 = _3931 * _3931;
        float _3939 = mad(_3936, _3936, _3937);
        uint _3940 = asuint(_3939);
        float _3941 = mad(_3934, _3934, _3938);
        uint _3942 = asuint(_3941);
        uint _3944 = _3940 | _3942;
        bool _3946 = (_3944 & 2147483647u) == 0u;
        float _3954 = log2(_3946 ? asfloat(_3940 & _3942) : max(_3939, _3941));
        precise float _3955 = _3954 - log2(_3946 ? asfloat(_3944) : min(_3939, _3941));
        precise float _3956 = _3955 * 0.5f;
        uint _3959 = 1073741824u | asuint(_3956);
        precise float _3965 = _794 - (((_3959 & 2147483647u) == 0u) ? asfloat(_3959) : min(2.0f, _3956));
        float _3966 = mad(0.5f, _3954, _3965);
        float _3972 = ((asuint(_3966) & 2147483647u) == 0u) ? 0.0f : max(0.0f, _3966);
        precise float _3974 = (-8.0f) + log2(_3909);
        uint _3978 = 8u & 31u;
        uint _3981 = spvBitfieldUExtract(_3903, _3978, min((12u & 31u), (32u - _3978)));
        float _3982 = float(int(uint(int(_3972))));
        precise float _3983 = (-0.0f) - floor(_3865);
        float _3984 = mad(0.015625f, _628, _3983);
        uint _3985 = _3903 >> 20u;
        precise float _3987 = 1.0f + _3982;
        precise float _3988 = _3972 - _3982;
        float _3989 = clamp(_3988, 0.0f, 1.0f);
        uint _4038;
        uint _4039;
        uint _4040;
        uint _4041;
        uint _4042;
        if ((_3982 >= _3974) || _3907)
        {
            _4038 = _3940;
            _4039 = _3925;
            _4040 = 15u;
            _4041 = 15u;
            _4042 = 15u;
        }
        else
        {
            uint _3991 = uint(_3982);
            uint _3992 = 31u & _3991;
            float _3999 = float(int(_3905 >> (_3992 & 31u)));
            uint _4012 = uint(int(mad(_3999, _3984, float(int(_3985 >> _3992)))));
            uint _4023 = asuint(heap_Texture2D_float4(min(min(((asuint(asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_777).Load<uint>(((min(_776, 2147483584u) >> 2u) + 3u) * 4 + 0))).w) << 5u) >> 5u), 606782u), 999999u)).Load(int3(uint2(_4012, uint(int(mad(_3999, _3868, float(int(_3981 >> _3992)))))), _3991)).x);
            uint _4026 = 10u & 31u;
            uint _4032 = 4u & 31u;
            _4038 = _4023;
            _4039 = _4012;
            _4040 = spvBitfieldUExtract(_4023, _4032, min((6u & 31u), (32u - _4032)));
            _4041 = 15u & _4023;
            _4042 = spvBitfieldUExtract(_4023, _4026, min((6u & 31u), (32u - _4026)));
        }
        uint _4089;
        uint _4090;
        uint _4091;
        uint _4092;
        uint _4093;
        if ((_3987 >= _3974) || _3907)
        {
            _4089 = asuint(_3974);
            _4090 = _4038;
            _4091 = 15u;
            _4092 = 15u;
            _4093 = 15u;
        }
        else
        {
            uint _4045 = uint(_3987);
            uint _4046 = 31u & _4045;
            float _4053 = float(int(_3905 >> (_4046 & 31u)));
            uint _4077 = asuint(heap_Texture2D_float4(min(min(((asuint(asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_777).Load<uint>(((min(_776, 2147483584u) >> 2u) + 3u) * 4 + 0))).w) << 5u) >> 5u), 606782u), 999999u)).Load(int3(uint2(uint(int(mad(_4053, _3984, float(int(_3985 >> _4046))))), uint(int(mad(_4053, _3868, float(int(_3981 >> _4046)))))), _4045)).x);
            uint _4079 = 10u & 31u;
            uint _4084 = 4u & 31u;
            _4089 = _4045;
            _4090 = asuint(_4053);
            _4091 = spvBitfieldUExtract(_4077, _4084, min((6u & 31u), (32u - _4084)));
            _4092 = spvBitfieldUExtract(_4077, _4079, min((6u & 31u), (32u - _4079)));
            _4093 = 15u & _4077;
        }
        bool _4095 = 15u == _4041;
        bool _4096 = _874 || _821;
        bool _4102 = 15u == _4093;
        float _4104 = asfloat(((15u != _4041) && _4096) ? 1065353216u : 0u);
        precise float _4105 = asfloat(((15u != _4093) && _4096) ? 1065353216u : 0u) - _4104;
        float _4107 = mad(_4105, _3989, _4104);
        uint _4350;
        uint _4351;
        uint _4352;
        uint _4353;
        uint _4354;
        uint _4355;
        uint _4356;
        uint _4357;
        uint _4358;
        uint _4359;
        if (_4102 ? false : (_4095 ? false : true))
        {
            _4350 = _949;
            _4351 = asuint(_953);
            _4352 = asuint(_978);
            _4353 = asuint(_983);
            _4354 = asuint(_967);
            _4355 = asuint(_4105);
            _4356 = asuint(_890);
            _4357 = _4089;
            _4358 = _4090;
            _4359 = _4039;
        }
        else
        {
            precise float _4110 = 1.0f - _634;
            precise float _4112 = 8.0f * _4110;
            uint _4118 = 360u + _398;
            uint _4127 = asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_4118 < _398) ? 360u : _4118), 2147483584u) >> 2u) * 4 + 0)));
            uint _4130 = (4294967292u & (uint(_4112) << 1u)) + (uint(_890) >> 1u);
            uint _4134 = ((_4127 < _4130) ? _4127 : _4130) << 2u;
            uint _4135 = 64u + _4134;
            uint _4136 = _4135 + _398;
            uint _4145 = 128u + _4134;
            uint _4146 = _4145 + _398;
            uint _4155 = 192u + _4134;
            uint _4156 = _4155 + _398;
            uint _4165 = 256u + _4134;
            uint _4166 = _4165 + _398;
            uint _4174 = asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_4166 < _398) ? _4165 : _4166), 2147483584u) >> 2u) * 4 + 0)));
            uint _4188;
            uint _4189;
            if (_4127 == 0u)
            {
                _4188 = asuint(_632);
                _4189 = asuint(_634);
            }
            else
            {
                precise float _4175 = 4.0f * _632;
                precise float _4178 = 4.0f * _634;
                precise float _4182 = (-0.0f) - floor(_4175);
                precise float _4185 = (-0.0f) - floor(_4178);
                _4188 = asuint(mad(_632, 4.0f, _4182));
                _4189 = asuint(mad(_634, 4.0f, _4185));
            }
            uint _4198 = min(78u, 2047u);
            float _4202 = asfloat(_4188);
            float _4203 = asfloat(_4189);
            float4 _4205 = heap_nu_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_4136 < _398) ? _4135 : _4136), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(_4198), float2(_4202, _4203));
            float4 _4219 = heap_nu_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_4146 < _398) ? _4145 : _4146), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(_4198), float2(_4202, _4203));
            float4 _4231 = heap_nu_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_4156 < _398) ? _4155 : _4156), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(_4198), float2(_4202, _4203));
            uint _4251;
            uint _4252;
            if ((0u != _4174) ? false : true)
            {
                _4251 = asuint(_4219.z);
                _4252 = asuint(_4231.z);
            }
            else
            {
                _4251 = asuint(heap_nu_Texture2D_float4(min(min(((_4174 << 5u) >> 5u), 606782u), 999999u)).Sample(heap_sampler_nu(_4198), float2(_4202, _4203)).y);
                _4252 = asuint(_4231.x);
            }
            precise float _4253 = _967 * _967;
            precise float _4254 = _983 * _983;
            precise float _4255 = _958 * _958;
            float _4256 = mad(_4219.y, 2.0f, -1.0f);
            float _4257 = mad(_4219.x, 2.0f, -1.0f);
            precise float _4261 = (-0.0f) - _4256;
            precise float _4266 = (-0.0f) - _4257;
            float _4267 = mad(_4266, _4257, mad(_4261, _4256, 1.0f));
            uint _4268 = asuint(_4267);
            float _4269 = rsqrt(mad(_972, _972, mad(_963, _963, _4253)));
            float _4277 = rsqrt(mad(_988, _988, mad(_978, _978, _4254)));
            float _4278 = rsqrt(mad(_948, _948, mad(_953, _953, _4255)));
            precise float _4279 = _4269 * _967;
            bool _4280 = _4269 == 0.0f;
            float _4283 = (_4280 || (_967 == 0.0f)) ? 0.0f : _4279;
            precise float _4284 = _4269 * _963;
            precise float _4288 = _4269 * _972;
            precise float _4292 = _4277 * _983;
            bool _4293 = _4277 == 0.0f;
            float _4296 = (_4293 || (_983 == 0.0f)) ? 0.0f : _4292;
            precise float _4297 = _4256 * _4283;
            bool _4298 = _4256 == 0.0f;
            float _4302 = sqrt((((953267991u | _4268) & 2147483647u) == 0u) ? asfloat(953267991u & _4268) : max(9.9999997473787516355514526367188e-05f, _4267));
            precise float _4303 = _4277 * _978;
            precise float _4307 = _4277 * _988;
            precise float _4311 = _4278 * _958;
            bool _4312 = _4278 == 0.0f;
            float _4315 = (_4312 || (_958 == 0.0f)) ? 0.0f : _4311;
            precise float _4316 = _4256 * _4296;
            precise float _4320 = _4278 * _953;
            precise float _4325 = _4278 * _948;
            precise float _4329 = _4256 * _4315;
            precise float _4340 = 1.0f - _4231.y;
            _4350 = asuint(_4340);
            _4351 = uint(_4102 ? (_4095 ? false : _4096) : (_4095 && _4096));
            _4352 = asuint(mad(mad(_4302, (_4312 || (_948 == 0.0f)) ? 0.0f : _4325, mad(_4257, (_4312 || (_953 == 0.0f)) ? 0.0f : _4320, _4329)), 0.5f, 0.5f));
            _4353 = asuint(mad(mad(_4302, (_4293 || (_988 == 0.0f)) ? 0.0f : _4307, mad(_4257, (_4293 || (_978 == 0.0f)) ? 0.0f : _4303, _4316)), 0.5f, 0.5f));
            _4354 = asuint(mad(mad(_4302, (_4280 || (_972 == 0.0f)) ? 0.0f : _4288, mad(_4257, (_4280 || (_963 == 0.0f)) ? 0.0f : _4284, _4297)), 0.5f, 0.5f));
            _4355 = asuint(_4205.x);
            _4356 = asuint(_4205.y);
            _4357 = asuint(_4205.z);
            _4358 = _4251;
            _4359 = _4252;
        }
        uint _4361;
        uint _4362;
        uint _4363;
        uint _4364;
        uint _4365;
        uint _4366;
        uint _4367;
        uint _4368;
        uint _4369;
        uint _4370;
        if (_4102 || _4095)
        {
            _4361 = _4350;
            _4362 = _4351;
            _4363 = _4352;
            _4364 = _4353;
            _4365 = _4354;
            _4366 = _4355;
            _4367 = _4356;
            _4368 = _4357;
            _4369 = _4358;
            _4370 = _4359;
        }
        else
        {
            _4361 = 0u;
            _4362 = 1u;
            _4363 = 0u;
            _4364 = 0u;
            _4365 = 0u;
            _4366 = 0u;
            _4367 = 0u;
            _4368 = 0u;
            _4369 = 0u;
            _4370 = 0u;
        }
        uint _4738;
        uint _4739;
        uint _4740;
        uint _4741;
        uint _4742;
        uint _4743;
        uint _4744;
        uint _4745;
        uint _4746;
        if ((0u != _4362) ? false : true)
        {
            _4738 = _4361;
            _4739 = _4363;
            _4740 = _4364;
            _4741 = _4365;
            _4742 = _4366;
            _4743 = _4367;
            _4744 = _4368;
            _4745 = _4369;
            _4746 = _4370;
        }
        else
        {
            uint _4528;
            uint _4529;
            uint _4530;
            uint _4531;
            uint _4532;
            uint _4533;
            uint _4534;
            uint _4535;
            uint _4536;
            if (_4095)
            {
                _4528 = _4366;
                _4529 = _4367;
                _4530 = _4368;
                _4531 = _4363;
                _4532 = _4365;
                _4533 = _4364;
                _4534 = _4369;
                _4535 = _4361;
                _4536 = _4370;
            }
            else
            {
                float _4379 = float(_3905 >> (_4041 & 31u));
                precise float _4380 = 0.01515151560306549072265625f + float(_4042 & 255u);
                precise float _4382 = 0.01515151560306549072265625f + float(_4040 & 255u);
                precise float _4383 = _4379 * _3984;
                bool _4384 = _4379 == 0.0f;
                precise float _4388 = _4379 * _3868;
                uint _4395 = min(_776, 2147483584u) >> 2u;
                float3 _4405 = asfloat(heap_ByteAddressBuffer(_777).Load3(_4395 * 4 + 0));
                precise float _4414 = (-0.0f) - float(int(uint(int(_4383))));
                precise float _4416 = (-0.0f) - float(int(uint(int(_4388))));
                float _4418 = mad(0.96969699859619140625f, mad(_4379, _3984, _4414), _4380);
                float _4420 = mad(0.96969699859619140625f, mad(_4379, _3868, _4416), _4382);
                uint _4425 = min(min(((asuint(_4405.x) << 5u) >> 5u), 606782u), 999999u);
                uint _4428_dummy_parameter;
                uint _4429;
                spvTextureSize(heap_Texture2D_float4(_4425), 0u, _4429);
                uint4 _4430 = uint4(spvTextureSize(heap_Texture2D_float4(_4425), 0u, _4428_dummy_parameter), _4002, _4429);
                uint _4434 = _4430.x - 1u;
                uint _4444 = ((_4434 >> 2u) & 16383u) | ((_4430.y - 1u) << 14u);
                uint _4451 = 14u & 31u;
                uint _4457 = 12u & 31u;
                uint _4465 = spvBitfieldUExtract(2415923116u | ((_4430.w - 1u) << 16u), _4457, min((4u & 31u), (32u - _4457))) & 31u;
                precise float _4471 = 1.0f / float((spvBitfieldUExtract(_4444, _4451, min((16u & 31u), (32u - _4451))) + 1u) >> _4465);
                precise float _4472 = 1.0f / float((((((_4434 << 30u) >> 30u) | (_4444 << 2u)) & 65535u) + 1u) >> _4465);
                precise float _4473 = 264.0f * _4471;
                float _4476 = _4473;
                precise float _4477 = 264.0f * _4472;
                float _4479 = _4477;
                precise float _4480 = _4476 * _4420;
                float _4484 = ((_4476 == 0.0f) || (_4420 == 0.0f)) ? 0.0f : _4480;
                precise float _4485 = _4479 * _4418;
                float _4489 = ((_4479 == 0.0f) || (_4418 == 0.0f)) ? 0.0f : _4485;
                uint _4490 = min(78u, 2047u);
                float4 _4494 = heap_Texture2D_float4(_4425).SampleLevel(heap_sampler(_4490), float2(_4489, _4484), _3982);
                float4 _4508 = heap_Texture2D_float4(min(min(((asuint(_4405.y) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(_4490), float2(_4489, _4484), _3982);
                float4 _4522 = heap_Texture2D_float4(min(min(((asuint(_4405.z) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(_4490), float2(_4489, _4484), _3982);
                _4528 = asuint(_4494.x);
                _4529 = asuint(_4494.y);
                _4530 = asuint(_4494.z);
                _4531 = 1065353216u;
                _4532 = asuint(_4508.x);
                _4533 = asuint(_4508.y);
                _4534 = asuint(_4508.z);
                _4535 = asuint(_4522.y);
                _4536 = asuint(_4522.z);
            }
            uint _4684;
            uint _4685;
            uint _4686;
            uint _4687;
            uint _4688;
            uint _4689;
            uint _4690;
            uint _4691;
            uint _4692;
            if (_4102)
            {
                _4684 = _4361;
                _4685 = _4363;
                _4686 = _4364;
                _4687 = _4365;
                _4688 = _4366;
                _4689 = _4367;
                _4690 = _4368;
                _4691 = _4369;
                _4692 = _4370;
            }
            else
            {
                float _4543 = float(_3905 >> (_4093 & 31u));
                precise float _4544 = 0.01515151560306549072265625f + float(_4092 & 255u);
                precise float _4545 = 0.01515151560306549072265625f + float(_4091 & 255u);
                precise float _4546 = _4543 * _3984;
                bool _4547 = _4543 == 0.0f;
                precise float _4551 = _4543 * _3868;
                uint _4558 = min(_776, 2147483584u) >> 2u;
                float3 _4568 = asfloat(heap_ByteAddressBuffer(_777).Load3(_4558 * 4 + 0));
                precise float _4577 = (-0.0f) - float(int(uint(int(_4546))));
                precise float _4579 = (-0.0f) - float(int(uint(int(_4551))));
                float _4581 = mad(0.96969699859619140625f, mad(_4543, _3984, _4577), _4544);
                float _4582 = mad(0.96969699859619140625f, mad(_4543, _3868, _4579), _4545);
                uint _4586 = min(min(((asuint(_4568.x) << 5u) >> 5u), 606782u), 999999u);
                uint _4589_dummy_parameter;
                uint _4590;
                spvTextureSize(heap_Texture2D_float4(_4586), 0u, _4590);
                uint4 _4591 = uint4(spvTextureSize(heap_Texture2D_float4(_4586), 0u, _4589_dummy_parameter), _4002, _4590);
                uint _4595 = _4591.x - 1u;
                uint _4602 = ((_4595 >> 2u) & 16383u) | ((_4591.y - 1u) << 14u);
                uint _4608 = 14u & 31u;
                uint _4614 = 12u & 31u;
                uint _4621 = spvBitfieldUExtract(2415923116u | ((_4591.w - 1u) << 16u), _4614, min((4u & 31u), (32u - _4614))) & 31u;
                precise float _4628 = 1.0f / float((spvBitfieldUExtract(_4602, _4608, min((16u & 31u), (32u - _4608))) + 1u) >> _4621);
                precise float _4629 = 1.0f / float((((((_4595 << 30u) >> 30u) | (_4602 << 2u)) & 65535u) + 1u) >> _4621);
                precise float _4630 = 264.0f * _4628;
                float _4632 = _4630;
                precise float _4633 = 264.0f * _4629;
                float _4635 = _4633;
                precise float _4636 = _4632 * _4582;
                float _4640 = ((_4632 == 0.0f) || (_4582 == 0.0f)) ? 0.0f : _4636;
                precise float _4641 = _4635 * _4581;
                float _4645 = ((_4635 == 0.0f) || (_4581 == 0.0f)) ? 0.0f : _4641;
                uint _4651 = min(78u, 2047u);
                float4 _4655 = heap_Texture2D_float4(min(min(((asuint(_4568.z) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(_4651), float2(_4645, _4640), _3987);
                float4 _4667 = heap_Texture2D_float4(min(min(((asuint(_4568.y) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(_4651), float2(_4645, _4640), _3987);
                float4 _4676 = heap_Texture2D_float4(_4586).SampleLevel(heap_sampler(_4651), float2(_4645, _4640), _3987);
                _4684 = asuint(_4655.y);
                _4685 = 1065353216u;
                _4686 = asuint(_4667.y);
                _4687 = asuint(_4667.x);
                _4688 = asuint(_4676.x);
                _4689 = asuint(_4676.y);
                _4690 = asuint(_4676.z);
                _4691 = asuint(_4667.z);
                _4692 = asuint(_4655.z);
            }
            float _4694 = asfloat(_4528);
            precise float _4695 = asfloat(_4688) - _4694;
            float _4697 = asfloat(_4532);
            precise float _4698 = asfloat(_4687) - _4697;
            float _4700 = asfloat(_4529);
            precise float _4701 = asfloat(_4689) - _4700;
            float _4703 = asfloat(_4530);
            precise float _4704 = asfloat(_4690) - _4703;
            float _4706 = asfloat(_4533);
            precise float _4707 = asfloat(_4686) - _4706;
            float _4709 = asfloat(_4531);
            precise float _4710 = asfloat(_4685) - _4709;
            float _4712 = asfloat(_4535);
            precise float _4713 = asfloat(_4684) - _4712;
            float _4717 = asfloat(_4534);
            precise float _4718 = asfloat(_4691) - _4717;
            float _4722 = asfloat(_4536);
            precise float _4723 = asfloat(_4692) - _4722;
            _4738 = asuint(mad(_4713, _3989, _4712));
            _4739 = asuint(mad(_4710, _3989, _4709));
            _4740 = asuint(mad(_4707, _3989, _4706));
            _4741 = asuint(mad(_4698, _3989, _4697));
            _4742 = asuint(mad(_4695, _3989, _4694));
            _4743 = asuint(mad(_4701, _3989, _4700));
            _4744 = asuint(mad(_4704, _3989, _4703));
            _4745 = asuint(mad(_4718, _3989, _4717));
            _4746 = asuint(mad(_4723, _3989, _4722));
        }
        precise float _4748 = (-0.000244140625f) + _634;
        precise float _4749 = (-0.000244140625f) + _632;
        precise float _4750 = 0.000244140625f + _632;
        precise float _4751 = 0.000244140625f + _634;
        precise float _4754 = (-0.4941176474094390869140625f) + asfloat(_3860);
        float _4757 = asfloat(_3858);
        precise float _4758 = asfloat(_4741) - _4757;
        float _4760 = asfloat(_3859);
        precise float _4761 = asfloat(_4740) - _4760;
        float _4763 = asfloat(_3856);
        float _4771 = mad(asfloat(_4738), _4763, asfloat(_3855));
        uint _4772 = asuint(_4771);
        float _4773 = mad(_4758, _4763, _4757);
        uint _4774 = asuint(_4773);
        float _4775 = mad(_4761, _4763, _4760);
        uint _4776 = asuint(_4775);
        float _4779 = mad(asfloat(_4744), _4763, asfloat(_3852));
        uint _4780 = asuint(_4779);
        uint _4783 = min(min(((_921 << 5u) >> 5u), 606782u), 999999u);
        float4 _4791 = heap_Texture2D_float4(_4783).SampleLevel(s0, float2(_4749, _4748), 1.0f);
        float _4793 = _4791.x;
        float _4794 = _4791.y;
        float _4795 = _4791.z;
        float _4796 = _4791.w;
        float4 _4797 = heap_Texture2D_float4(_4783).SampleLevel(s0, float2(_4749, _4751), 1.0f);
        float _4799 = _4797.x;
        float _4800 = _4797.y;
        float _4801 = _4797.z;
        float _4802 = _4797.w;
        float4 _4803 = heap_Texture2D_float4(_4783).SampleLevel(s0, float2(_4750, _4751), 1.0f);
        float _4805 = _4803.x;
        float _4806 = _4803.y;
        float _4807 = _4803.z;
        float _4808 = _4803.w;
        float4 _4809 = heap_Texture2D_float4(_4783).SampleLevel(s0, float2(_4750, _4748), 1.0f);
        float _4811 = _4809.x;
        float _4812 = _4809.y;
        float _4813 = _4809.z;
        float _4814 = _4809.w;
        float _4817 = mad(asfloat(_4743), _4763, asfloat(_3853));
        uint _4818 = asuint(_4817);
        float _4821 = mad(asfloat(_4742), _4763, asfloat(_3854));
        uint _4822 = asuint(_4821);
        uint _4825 = min(min(((_911 << 5u) >> 5u), 606782u), 999999u);
        float4 _4829 = heap_Texture2D_float4(_4825).SampleLevel(s0, float2(_4750, _4751), 0.0f);
        float _4831 = _4829.x;
        float _4832 = _4829.y;
        float _4833 = _4829.z;
        float4 _4834 = heap_Texture2D_float4(_4825).SampleLevel(s0, float2(_4749, _4751), 0.0f);
        float _4836 = _4834.x;
        float _4837 = _4834.y;
        float _4838 = _4834.z;
        float4 _4839 = heap_Texture2D_float4(_4825).SampleLevel(s0, float2(_4749, _4748), 0.0f);
        float _4841 = _4839.x;
        float _4842 = _4839.y;
        float _4843 = _4839.z;
        precise float _4844 = 255.0f * _4794;
        precise float _4847 = 255.0f * _4793;
        precise float _4850 = 255.0f * _4795;
        precise float _4853 = 255.0f * _4812;
        precise float _4856 = 255.0f * _4806;
        uint _4859 = uint(_4844);
        uint _4860 = uint(_4847);
        precise float _4861 = 255.0f * _4800;
        uint _4864 = uint(_4853);
        precise float _4865 = 255.0f * _4811;
        precise float _4868 = 255.0f * _4805;
        precise float _4871 = 255.0f * _4799;
        precise float _4874 = 255.0f * _4796;
        float4 _4879 = heap_Texture2D_float4(_4825).SampleLevel(s0, float2(_4750, _4748), 0.0f);
        float _4881 = _4879.x;
        float _4882 = _4879.y;
        float _4883 = _4879.z;
        uint _4884 = uint(_4861);
        uint _4885 = uint(_4856);
        precise float _4886 = 255.0f * _4802;
        uint _4889 = uint(_4874);
        precise float _4890 = 255.0f * _4814;
        uint _4893 = uint(_4871);
        uint _4895 = uint(_4868);
        uint _4896 = uint(_4865);
        float _4897 = float(_4859);
        precise float _4898 = 255.0f * _4808;
        float _4901 = float(_4884);
        precise float _4903 = 255.0f * _4807;
        precise float _4906 = 255.0f * _4801;
        precise float _4909 = 255.0f * _4813;
        uint _4914 = uint(_4886);
        uint _4915 = uint(_4898);
        precise float _4918 = float(_4864) - _4897;
        uint _4919 = uint(_4890);
        precise float _4922 = float(_4885) - _4901;
        float _4923 = float(_4860);
        float _4925 = float(_4893);
        float _4927 = asfloat(((_4859 == _4864) && _4096) ? 1065353216u : 0u);
        precise float _4929 = 1.0f - _4842;
        uint _4932 = uint(_4906);
        uint _4933 = uint(_4903);
        precise float _4937 = float(_4896) - _4923;
        precise float _4940 = float(_4895) - _4925;
        float _4941 = asfloat(((_4884 == _4885) && _4096) ? 1065353216u : 0u);
        uint _4943 = uint(_4850);
        uint _4944 = uint(_4909);
        float _4945 = float(_4889);
        float _4947 = float(_4914);
        precise float _4954 = float(_4919) - _4945;
        precise float _4957 = float(_4915) - _4947;
        precise float _4960 = _4837 - _4842;
        float _4961 = asfloat(((_4860 == _4896) && _4096) ? 1065353216u : 0u);
        precise float _4964 = _4929 - _4841;
        precise float _4965 = 1.0f - _4832;
        float _4968 = float(_4943);
        float _4970 = float(_4932);
        float _4971 = asfloat(((_4893 == _4895) && _4096) ? 1065353216u : 0u);
        float _4974 = asfloat(((_4889 == _4919) && _4096) ? 1065353216u : 0u);
        precise float _4976 = _4964 - _4843;
        float _4977 = clamp(_4976, 0.0f, 1.0f);
        precise float _4978 = _4832 - _4837;
        precise float _4980 = _4965 - _4831;
        precise float _4981 = float(_4933) - _4970;
        float _4985 = frac(mad(2048.0f, _632, -0.5f));
        float _4987 = (_4985 >= 1.0f) ? 0.999999940395355224609375f : _4985;
        precise float _4988 = _4836 - _4841;
        precise float _4991 = float(_4944) - _4968;
        float _4994 = asfloat(((_4914 == _4915) && _4096) ? 1065353216u : 0u);
        float _4998 = asfloat(((_4859 == _4884) && _4096) ? 1065353216u : 0u);
        precise float _4999 = _4998 * _4960;
        float _5004 = asfloat(((_4943 == _4944) && _4096) ? 1065353216u : 0u);
        precise float _5006 = _4831 - _4836;
        float _5007 = asfloat(((_4932 == _4933) && _4096) ? 1065353216u : 0u);
        float _5010 = asfloat(((_4860 == _4893) && _4096) ? 1065353216u : 0u);
        precise float _5011 = _5010 * _4988;
        precise float _5020 = 1.0f - _4837;
        precise float _5030 = _5020 - _4836;
        precise float _5031 = _4980 - _4833;
        precise float _5036 = _5030 - _4838;
        float _5037 = clamp(_5036, 0.0f, 1.0f);
        precise float _5038 = clamp(_5031, 0.0f, 1.0f) - _5037;
        precise float _5039 = 1.0f - _4882;
        precise float _5040 = _4882 - _4842;
        precise float _5041 = _5039 - _4881;
        precise float _5042 = _4881 - _4841;
        precise float _5044 = _4927 * _5040;
        float _5048 = _5044;
        precise float _5049 = (-0.0f) - (_4999);
        precise float _5051 = _5041 - _4883;
        precise float _5054 = _4837 - mad(_4927, _5040, _4842);
        precise float _5055 = _4987 * _5048;
        bool _5056 = _4987 == 0.0f;
        precise float _5060 = _4961 * _5042;
        float _5064 = _5060;
        precise float _5065 = (-0.0f) - (_5011);
        precise float _5067 = _4836 - mad(_4961, _5042, _4841);
        precise float _5069 = (-0.0f) - (_5055);
        precise float _5071 = _4987 * _5064;
        precise float _5075 = _4838 - _4843;
        precise float _5081 = (-0.0f) - (_5071);
        float _5083 = frac(mad(2048.0f, _634, -0.5f));
        float _5085 = (_5083 >= 1.0f) ? 0.999999940395355224609375f : _5083;
        uint _5090 = _4859 * 128u;
        uint _5091 = _5090 + 80u;
        uint _5101 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 224u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _5103 = (_5101 >> 31u) != 0u;
        uint _5114 = _5103 ? (_5101 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_5101, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _5115 = _5091 + _5114;
        uint _5118 = min((_5103 ? 606783u : _5101), 999999u);
        float _5124 = asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_5115 < _5114) ? _5091 : _5115), 2147483584u) >> 2u) * 4 + 0));
        precise float _5125 = clamp(_5051, 0.0f, 1.0f) - _4977;
        precise float _5126 = _4883 - _4843;
        precise float _5127 = _4833 - _4838;
        float _5128 = asfloat(((_4943 == _4932) && _4096) ? 1065353216u : 0u);
        precise float _5129 = _5128 * _5075;
        float _5135 = mad(mad(mad(asfloat(((uint(mad(_4927, _4918, _4897)) == uint(mad(_4941, _4922, _4901))) && _4096) ? 1065353216u : 0u), mad(_4941, _4978, _5054), mad(_4927, _5040, _5049)), _4987, mad(_4998, _4960, _5069)), _5085, mad(_4987, _5048, _4842));
        uint _5136 = _4860 * 128u;
        uint _5137 = _5136 + 60u;
        uint _5138 = _5137 + _5114;
        uint _5146 = _5136 + 80u;
        uint _5147 = _5146 + _5114;
        precise float _5156 = _5037 - _4977;
        precise float _5158 = _5004 * _5126;
        float _5162 = _5158;
        precise float _5163 = (-0.0f) - (_5129);
        uint _5165 = _4889 * 128u;
        uint _5166 = _5165 + 60u;
        uint _5167 = _5166 + _5114;
        uint _5175 = _4943 * 128u;
        uint _5176 = _5175 + 80u;
        uint _5177 = _5176 + _5114;
        uint _5185 = _5165 + 80u;
        uint _5186 = _5185 + _5114;
        precise float _5194 = _5037 - mad(_4974, _5125, _4977);
        float _5195 = asfloat(((_4889 == _4914) && _4096) ? 1065353216u : 0u);
        precise float _5196 = _5195 * _5156;
        precise float _5201 = _4974 * _5125;
        float _5205 = _5201;
        precise float _5206 = _4838 - mad(_5004, _5126, _4843);
        uint _5207 = _5175 + 60u;
        uint _5208 = _5207 + _5114;
        precise float _5217 = (-0.0f) - (_5196);
        precise float _5219 = _4987 * _5205;
        precise float _5225 = _4987 * _5162;
        precise float _5233 = (-0.0f) - (_5219);
        precise float _5236 = (-0.0f) - (_5225);
        float _5238 = mad(mad(mad(asfloat(((uint(mad(_4961, _4937, _4923)) == uint(mad(_4971, _4940, _4925))) && _4096) ? 1065353216u : 0u), mad(_4971, _5006, _5067), mad(_4961, _5042, _5065)), _4987, mad(_5010, _4988, _5081)), _5085, mad(_4987, _5064, _4841));
        uint _5241 = _5090 + 60u;
        uint _5242 = _5241 + _5114;
        precise float _5253 = (-10.0f) + _90;
        float _5255 = mad(mad(mad(asfloat(((uint(mad(_4974, _4954, _4945)) == uint(mad(_4994, _4957, _4947))) && _4096) ? 1065353216u : 0u), mad(_4994, _5038, _5194), mad(_4974, _5125, _5217)), _4987, mad(_5195, _5156, _5233)), _5085, mad(_4987, _5205, _4977));
        float _5256 = mad(mad(mad(asfloat(((uint(mad(_5004, _4991, _4968)) == uint(mad(_5007, _4981, _4970))) && _4096) ? 1065353216u : 0u), mad(_5007, _5127, _5206), mad(_5004, _5126, _5163)), _4987, mad(_5128, _5075, _5236)), _5085, mad(_4987, _5162, _4843));
        precise float _5257 = _5124 * _5135;
        bool _5259 = _5135 == 0.0f;
        float _5267 = mad(mad(asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_5177 < _5114) ? _5176 : _5177), 2147483584u) >> 2u) * 4 + 0)), _5256, mad(asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_5186 < _5114) ? _5185 : _5186), 2147483584u) >> 2u) * 4 + 0)), _5255, mad(asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_5147 < _5114) ? _5146 : _5147), 2147483584u) >> 2u) * 4 + 0)), _5238, _5257))), mad(asfloat(_4746), _4763, _4754), 0.4941176474094390869140625f);
        float _5271 = asfloat(_3857);
        precise float _5272 = asfloat(_4739) - _5271;
        precise float _5273 = (-0.0f) - _5253;
        precise float _5274 = 0.20000000298023223876953125f * _5273;
        precise float _5278 = (_5274) + 1.0f;
        float _5279 = clamp(_5278, 0.0f, 1.0f);
        float _5284 = clamp(((asuint(_5267) & 2147483647u) == 0u) ? _5267 : max(_5267, _5267), 0.0f, 1.0f);
        uint _5285 = asuint(_5284);
        uint _5287 = asuint(mad(_5272, _4763, _5271));
        float _5296 = (((1008981770u | _5285) & 2147483647u) == 0u) ? asfloat(1008981770u & _5285) : max(0.00999999977648258209228515625f, _5284);
        bool _5298 = 0.0f < _5279;
        uint _6504;
        uint _6505;
        uint _6506;
        uint _6507;
        uint _6508;
        uint _6509;
        uint _6510;
        if (_5298 ? false : true)
        {
            _6504 = _4780;
            _6505 = _4818;
            _6506 = _4822;
            _6507 = _4772;
            _6508 = _5287;
            _6509 = _4774;
            _6510 = _4776;
        }
        else
        {
            uint _5300 = _5136 + 64u;
            uint _5301 = _5300 + _5114;
            uint _5305 = min(((_5301 < _5114) ? _5300 : _5301), 2147483584u) >> 2u;
            float4 _5318 = asfloat(heap_ByteAddressBuffer(_5118).Load4(_5305 * 4 + 0));
            float _5319 = _5318.x;
            float _5320 = _5318.y;
            uint _5321 = asuint(_5320);
            float _5322 = _5318.z;
            float _5323 = _5318.w;
            uint _5324 = 356u + _398;
            uint _5333 = asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_5324 < _398) ? 356u : _5324), 2147483584u) >> 2u) * 4 + 0)));
            precise float _5334 = _5279 * _5319;
            bool _5335 = _5279 == 0.0f;
            float _5339 = clamp(_5334, 0.0f, 1.0f);
            precise float _5340 = _5279 * _5320;
            float _5344 = clamp(_5340, 0.0f, 1.0f);
            precise float _5345 = _5344 + _5339;
            bool _5348 = (0.0f < _5345) || (0.0f > _5345);
            uint _5602;
            uint _5603;
            uint _5604;
            uint _5605;
            uint _5606;
            uint _5607;
            uint _5608;
            if (_5348 ? false : true)
            {
                _5602 = _4780;
                _5603 = _4818;
                _5604 = _4822;
                _5605 = _4772;
                _5606 = _5287;
                _5607 = _4774;
                _5608 = _4776;
            }
            else
            {
                float _5356 = (((1065353216u | _5321) & 2147483647u) == 0u) ? asfloat(1065353216u & _5321) : max(1.0f, _5320);
                float _5357 = mad(_4775, 2.0f, -1.0f);
                float _5358 = mad(_4773, 2.0f, -1.0f);
                precise float _5360 = _5356 * _5279;
                float _5364 = clamp(_5360, 0.0f, 1.0f);
                precise float _5365 = (-0.0f) - _5357;
                precise float _5367 = _5339 * _5238;
                bool _5369 = _5238 == 0.0f;
                precise float _5372 = _5364 * _5238;
                float _5375 = _5372;
                precise float _5376 = (-0.0f) - _5358;
                float _5377 = mad(_5376, _5358, mad(_5365, _5357, 1.0f));
                uint _5378 = asuint(_5377);
                uint _5394 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _5396 = (_5394 >> 31u) != 0u;
                uint _5399 = min((_5396 ? 606783u : _5394), 999999u);
                uint _5409 = _5396 ? (_5394 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_5394, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                float _5414 = asfloat(heap_ByteAddressBuffer(_5399).Load<uint>((min(_5409, 2147483584u) >> 2u) * 4 + 0));
                uint _5415 = 4u + _5409;
                float _5422 = asfloat(heap_ByteAddressBuffer(_5399).Load<uint>((min(((_5415 < _5409) ? 4u : _5415), 2147483584u) >> 2u) * 4 + 0));
                uint _5423 = 8u + _5409;
                float _5430 = asfloat(heap_ByteAddressBuffer(_5399).Load<uint>((min(((_5423 < _5409) ? 8u : _5423), 2147483584u) >> 2u) * 4 + 0));
                uint _5431 = _5136 + _5114;
                uint _5435 = min(((_5431 < _5114) ? _5136 : _5431), 2147483584u) >> 2u;
                float4 _5448 = asfloat(heap_ByteAddressBuffer(_5118).Load4(_5435 * 4 + 0));
                uint _5457 = _5136 + 16u;
                uint _5458 = _5457 + _5114;
                float _5466 = sqrt((((953267991u | _5378) & 2147483647u) == 0u) ? asfloat(953267991u & _5378) : max(9.9999997473787516355514526367188e-05f, _5377));
                precise float _5467 = _5414 * _5414;
                float _5470 = sqrt(mad(_5430, _5430, mad(_5422, _5422, _5467)));
                bool _5474 = (1.0f == asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_5458 < _5114) ? _5457 : _5458), 2147483584u) >> 2u) * 4 + 0))) && (_5348 && (_5298 && _4096));
                float _5481 = mad(asfloat(_5474 ? asuint(_5448.x) : 1115684864u), _632, asfloat(_5474 ? asuint(_5448.z) : 0u));
                float _5484 = mad(asfloat(_5474 ? asuint(_5448.y) : 1115684864u), _634, asfloat(_5474 ? asuint(_5448.w) : 0u));
                precise float _5485 = _5481 * _5322;
                float _5489 = _5485;
                precise float _5490 = _5484 * _5323;
                float _5494 = _5490;
                precise float _5495 = _5489 * _5470;
                bool _5497 = _5470 == 0.0f;
                precise float _5500 = _5494 * _5470;
                float4 _5516 = heap_Texture2DArray_float4(min(min(((_5333 << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(min(75u, 2047u)), float3(((_5489 == 0.0f) || _5497) ? 0.0f : _5495, ((_5494 == 0.0f) || _5497) ? 0.0f : _5500, round(asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_5138 < _5114) ? _5137 : _5138), 2147483584u) >> 2u) * 4 + 0)))), land_dx * float2(asfloat(_5474 ? asuint(_5448.x) : 1115684864u) * _5322, asfloat(_5474 ? asuint(_5448.y) : 1115684864u) * _5323) * _5470, land_dy * float2(asfloat(_5474 ? asuint(_5448.x) : 1115684864u) * _5322, asfloat(_5474 ? asuint(_5448.y) : 1115684864u) * _5323) * _5470);
                float _5521 = mad(_5516.y, 2.0f, -1.0f);
                float _5522 = mad(_5516.x, 2.0f, -1.0f);
                precise float _5523 = _5375 * _5521;
                bool _5524 = _5375 == 0.0f;
                float _5527 = (_5524 || (_5521 == 0.0f)) ? 0.0f : _5523;
                precise float _5528 = _5375 * _5522;
                float _5531 = (_5524 || (_5522 == 0.0f)) ? 0.0f : _5528;
                precise float _5532 = (-0.0f) - (_5367);
                float _5533 = mad(_5532, _5522, 1.0f);
                precise float _5534 = (-0.0f) - _5527;
                float _5536 = mad(_5527, _5344, _5357);
                float _5537 = mad(_5531, _5344, _5358);
                precise float _5538 = _5533 * _4821;
                bool _5539 = _5533 == 0.0f;
                precise float _5544 = _5533 * _4817;
                precise float _5549 = (-0.0f) - _5531;
                float _5550 = mad(_5549, _5531, mad(_5534, _5527, 1.0f));
                uint _5551 = asuint(_5550);
                precise float _5552 = _5536 * _5536;
                precise float _5553 = 0.5f * _5536;
                precise float _5556 = _5533 * _4779;
                precise float _5570 = (-1.0f) + sqrt((((953267991u | _5551) & 2147483647u) == 0u) ? asfloat(953267991u & _5551) : max(9.9999997473787516355514526367188e-05f, _5550));
                float _5571 = mad(_5570, _5344, 1.0f);
                precise float _5572 = (-0.5f) + _5516.z;
                precise float _5573 = 0.5f * _5537;
                precise float _5576 = _5571 * _5466;
                float _5580 = ((_5571 == 0.0f) || (_5466 == 0.0f)) ? 0.0f : _5576;
                precise float _5584 = 0.5f * _5580;
                float _5587 = rsqrt(mad(_5580, _5580, mad(_5537, _5537, _5552)));
                precise float _5588 = (-0.0f) - mad(mad(_5572, _5238, 0.5f), 2.0f, -1.0f);
                float _5589 = mad(_5588, _5339, 1.0f);
                precise float _5590 = _5589 * _4771;
                _5602 = asuint((_5539 || (_4779 == 0.0f)) ? 0.0f : _5556);
                _5603 = asuint((_5539 || (_4817 == 0.0f)) ? 0.0f : _5544);
                _5604 = asuint((_5539 || (_4821 == 0.0f)) ? 0.0f : _5538);
                _5605 = asuint(((_5589 == 0.0f) || (_4771 == 0.0f)) ? 0.0f : _5590);
                _5606 = asuint(mad(_5584, _5587, 0.5f));
                _5607 = asuint(mad(_5573, _5587, 0.5f));
                _5608 = asuint(mad(_5553, _5587, 0.5f));
            }
            uint _5609 = _5090 + 64u;
            uint _5610 = _5609 + _5114;
            uint _5614 = min(((_5610 < _5114) ? _5609 : _5610), 2147483584u) >> 2u;
            float4 _5627 = asfloat(heap_ByteAddressBuffer(_5118).Load4(_5614 * 4 + 0));
            float _5628 = _5627.x;
            float _5629 = _5627.y;
            uint _5630 = asuint(_5629);
            float _5631 = _5627.z;
            float _5632 = _5627.w;
            precise float _5633 = _5279 * _5628;
            float _5637 = clamp(_5633, 0.0f, 1.0f);
            precise float _5638 = _5279 * _5629;
            float _5642 = clamp(_5638, 0.0f, 1.0f);
            precise float _5643 = _5642 + _5637;
            bool _5646 = (0.0f < _5643) || (0.0f > _5643);
            uint _5902;
            uint _5903;
            uint _5904;
            uint _5905;
            uint _5906;
            uint _5907;
            uint _5908;
            if (_5646 ? false : true)
            {
                _5902 = _5602;
                _5903 = _5603;
                _5904 = _5604;
                _5905 = _5605;
                _5906 = _5606;
                _5907 = _5607;
                _5908 = _5608;
            }
            else
            {
                float _5654 = (((1065353216u | _5630) & 2147483647u) == 0u) ? asfloat(1065353216u & _5630) : max(1.0f, _5629);
                float _5656 = mad(asfloat(_5607), 2.0f, -1.0f);
                precise float _5658 = _5654 * _5279;
                float _5662 = clamp(_5658, 0.0f, 1.0f);
                float _5664 = mad(asfloat(_5608), 2.0f, -1.0f);
                precise float _5665 = _5637 * _5135;
                precise float _5669 = _5662 * _5135;
                float _5672 = _5669;
                precise float _5673 = (-0.0f) - _5664;
                precise float _5675 = (-0.0f) - _5656;
                float _5676 = mad(_5675, _5656, mad(_5673, _5664, 1.0f));
                uint _5677 = asuint(_5676);
                uint _5686 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _5688 = (_5686 >> 31u) != 0u;
                uint _5691 = min((_5688 ? 606783u : _5686), 999999u);
                uint _5701 = _5688 ? (_5686 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_5686, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                float _5706 = asfloat(heap_ByteAddressBuffer(_5691).Load<uint>((min(_5701, 2147483584u) >> 2u) * 4 + 0));
                uint _5707 = 4u + _5701;
                float _5714 = asfloat(heap_ByteAddressBuffer(_5691).Load<uint>((min(((_5707 < _5701) ? 4u : _5707), 2147483584u) >> 2u) * 4 + 0));
                uint _5715 = 8u + _5701;
                float _5722 = asfloat(heap_ByteAddressBuffer(_5691).Load<uint>((min(((_5715 < _5701) ? 8u : _5715), 2147483584u) >> 2u) * 4 + 0));
                uint _5723 = _5090 + _5114;
                uint _5727 = min(((_5723 < _5114) ? _5090 : _5723), 2147483584u) >> 2u;
                float4 _5740 = asfloat(heap_ByteAddressBuffer(_5118).Load4(_5727 * 4 + 0));
                uint _5749 = _5090 + 16u;
                uint _5750 = _5749 + _5114;
                float _5765 = sqrt((((953267991u | _5677) & 2147483647u) == 0u) ? asfloat(953267991u & _5677) : max(9.9999997473787516355514526367188e-05f, _5676));
                precise float _5766 = _5706 * _5706;
                float _5769 = sqrt(mad(_5722, _5722, mad(_5714, _5714, _5766)));
                bool _5773 = (1.0f == asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_5750 < _5114) ? _5749 : _5750), 2147483584u) >> 2u) * 4 + 0))) && (_5646 && (_5298 && _4096));
                float _5780 = mad(asfloat(_5773 ? asuint(_5740.x) : 1115684864u), _632, asfloat(_5773 ? asuint(_5740.z) : 0u));
                float _5783 = mad(asfloat(_5773 ? asuint(_5740.y) : 1115684864u), _634, asfloat(_5773 ? asuint(_5740.w) : 0u));
                precise float _5784 = _5780 * _5631;
                float _5788 = _5784;
                precise float _5789 = _5783 * _5632;
                float _5793 = _5789;
                precise float _5794 = _5788 * _5769;
                bool _5796 = _5769 == 0.0f;
                precise float _5799 = _5793 * _5769;
                float4 _5812 = heap_Texture2DArray_float4(min(min(((_5333 << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(min(75u, 2047u)), float3(((_5788 == 0.0f) || _5796) ? 0.0f : _5794, ((_5793 == 0.0f) || _5796) ? 0.0f : _5799, round(asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_5242 < _5114) ? _5241 : _5242), 2147483584u) >> 2u) * 4 + 0)))), land_dx * float2(asfloat(_5773 ? asuint(_5740.x) : 1115684864u) * _5631, asfloat(_5773 ? asuint(_5740.y) : 1115684864u) * _5632) * _5769, land_dy * float2(asfloat(_5773 ? asuint(_5740.x) : 1115684864u) * _5631, asfloat(_5773 ? asuint(_5740.y) : 1115684864u) * _5632) * _5769);
                float _5817 = mad(_5812.y, 2.0f, -1.0f);
                float _5818 = mad(_5812.x, 2.0f, -1.0f);
                precise float _5819 = _5672 * _5817;
                bool _5820 = _5672 == 0.0f;
                float _5823 = (_5820 || (_5817 == 0.0f)) ? 0.0f : _5819;
                precise float _5824 = _5672 * _5818;
                float _5827 = (_5820 || (_5818 == 0.0f)) ? 0.0f : _5824;
                precise float _5828 = (-0.0f) - (_5665);
                float _5829 = mad(_5828, _5818, 1.0f);
                precise float _5830 = (-0.0f) - _5823;
                float _5832 = mad(_5823, _5642, _5664);
                float _5833 = mad(_5827, _5642, _5656);
                float _5834 = asfloat(_5604);
                precise float _5835 = _5829 * _5834;
                bool _5836 = _5829 == 0.0f;
                float _5841 = asfloat(_5603);
                precise float _5842 = _5829 * _5841;
                precise float _5847 = (-0.0f) - _5827;
                float _5848 = mad(_5847, _5827, mad(_5830, _5823, 1.0f));
                uint _5849 = asuint(_5848);
                precise float _5850 = _5832 * _5832;
                precise float _5851 = 0.5f * _5832;
                float _5854 = asfloat(_5602);
                precise float _5855 = _5829 * _5854;
                precise float _5869 = (-1.0f) + sqrt((((953267991u | _5849) & 2147483647u) == 0u) ? asfloat(953267991u & _5849) : max(9.9999997473787516355514526367188e-05f, _5848));
                precise float _5870 = 0.5f * _5833;
                float _5873 = mad(_5869, _5642, 1.0f);
                precise float _5874 = (-0.5f) + _5812.z;
                precise float _5875 = _5873 * _5765;
                float _5879 = ((_5873 == 0.0f) || (_5765 == 0.0f)) ? 0.0f : _5875;
                precise float _5883 = 0.5f * _5879;
                float _5886 = rsqrt(mad(_5879, _5879, mad(_5833, _5833, _5850)));
                precise float _5887 = (-0.0f) - mad(mad(_5874, _5135, 0.5f), 2.0f, -1.0f);
                float _5888 = mad(_5887, _5637, 1.0f);
                float _5889 = asfloat(_5605);
                precise float _5890 = _5888 * _5889;
                _5902 = asuint((_5836 || (_5854 == 0.0f)) ? 0.0f : _5855);
                _5903 = asuint((_5836 || (_5841 == 0.0f)) ? 0.0f : _5842);
                _5904 = asuint((_5836 || (_5834 == 0.0f)) ? 0.0f : _5835);
                _5905 = asuint(((_5888 == 0.0f) || (_5889 == 0.0f)) ? 0.0f : _5890);
                _5906 = asuint(mad(_5883, _5886, 0.5f));
                _5907 = asuint(mad(_5870, _5886, 0.5f));
                _5908 = asuint(mad(_5851, _5886, 0.5f));
            }
            uint _5909 = _5175 + 64u;
            uint _5910 = _5909 + _5114;
            uint _5914 = min(((_5910 < _5114) ? _5909 : _5910), 2147483584u) >> 2u;
            float4 _5927 = asfloat(heap_ByteAddressBuffer(_5118).Load4(_5914 * 4 + 0));
            float _5928 = _5927.x;
            float _5929 = _5927.y;
            uint _5930 = asuint(_5929);
            float _5931 = _5927.z;
            float _5932 = _5927.w;
            precise float _5933 = _5279 * _5928;
            float _5937 = clamp(_5933, 0.0f, 1.0f);
            precise float _5938 = _5279 * _5929;
            float _5942 = clamp(_5938, 0.0f, 1.0f);
            precise float _5943 = _5942 + _5937;
            bool _5946 = (0.0f < _5943) || (0.0f > _5943);
            uint _6203;
            uint _6204;
            uint _6205;
            uint _6206;
            uint _6207;
            uint _6208;
            uint _6209;
            if (_5946 ? false : true)
            {
                _6203 = _5902;
                _6204 = _5903;
                _6205 = _5904;
                _6206 = _5905;
                _6207 = _5906;
                _6208 = _5907;
                _6209 = _5908;
            }
            else
            {
                float _5954 = (((1065353216u | _5930) & 2147483647u) == 0u) ? asfloat(1065353216u & _5930) : max(1.0f, _5929);
                float _5957 = mad(asfloat(_5908), 2.0f, -1.0f);
                precise float _5958 = _5954 * _5279;
                float _5962 = clamp(_5958, 0.0f, 1.0f);
                float _5964 = mad(asfloat(_5907), 2.0f, -1.0f);
                precise float _5965 = _5937 * _5256;
                bool _5967 = _5256 == 0.0f;
                precise float _5970 = (-0.0f) - _5957;
                precise float _5972 = _5962 * _5256;
                float _5975 = _5972;
                precise float _5976 = (-0.0f) - _5964;
                float _5977 = mad(_5976, _5964, mad(_5970, _5957, 1.0f));
                uint _5978 = asuint(_5977);
                uint _5987 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _5989 = (_5987 >> 31u) != 0u;
                uint _5992 = min((_5989 ? 606783u : _5987), 999999u);
                uint _6002 = _5989 ? (_5987 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_5987, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                float _6007 = asfloat(heap_ByteAddressBuffer(_5992).Load<uint>((min(_6002, 2147483584u) >> 2u) * 4 + 0));
                uint _6008 = 4u + _6002;
                float _6015 = asfloat(heap_ByteAddressBuffer(_5992).Load<uint>((min(((_6008 < _6002) ? 4u : _6008), 2147483584u) >> 2u) * 4 + 0));
                uint _6016 = 8u + _6002;
                float _6023 = asfloat(heap_ByteAddressBuffer(_5992).Load<uint>((min(((_6016 < _6002) ? 8u : _6016), 2147483584u) >> 2u) * 4 + 0));
                uint _6024 = _5175 + _5114;
                uint _6028 = min(((_6024 < _5114) ? _5175 : _6024), 2147483584u) >> 2u;
                float4 _6041 = asfloat(heap_ByteAddressBuffer(_5118).Load4(_6028 * 4 + 0));
                uint _6050 = _5175 + 16u;
                uint _6051 = _6050 + _5114;
                float _6066 = sqrt((((953267991u | _5978) & 2147483647u) == 0u) ? asfloat(953267991u & _5978) : max(9.9999997473787516355514526367188e-05f, _5977));
                precise float _6067 = _6007 * _6007;
                float _6070 = sqrt(mad(_6023, _6023, mad(_6015, _6015, _6067)));
                bool _6074 = (1.0f == asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_6051 < _5114) ? _6050 : _6051), 2147483584u) >> 2u) * 4 + 0))) && (_5946 && (_5298 && _4096));
                float _6081 = mad(asfloat(_6074 ? asuint(_6041.x) : 1115684864u), _632, asfloat(_6074 ? asuint(_6041.z) : 0u));
                float _6084 = mad(asfloat(_6074 ? asuint(_6041.y) : 1115684864u), _634, asfloat(_6074 ? asuint(_6041.w) : 0u));
                precise float _6085 = _6081 * _5931;
                float _6089 = _6085;
                precise float _6090 = _6084 * _5932;
                float _6094 = _6090;
                precise float _6095 = _6089 * _6070;
                bool _6097 = _6070 == 0.0f;
                precise float _6100 = _6094 * _6070;
                float4 _6113 = heap_Texture2DArray_float4(min(min(((_5333 << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(min(75u, 2047u)), float3(((_6089 == 0.0f) || _6097) ? 0.0f : _6095, ((_6094 == 0.0f) || _6097) ? 0.0f : _6100, round(asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_5208 < _5114) ? _5207 : _5208), 2147483584u) >> 2u) * 4 + 0)))), land_dx * float2(asfloat(_6074 ? asuint(_6041.x) : 1115684864u) * _5931, asfloat(_6074 ? asuint(_6041.y) : 1115684864u) * _5932) * _6070, land_dy * float2(asfloat(_6074 ? asuint(_6041.x) : 1115684864u) * _5931, asfloat(_6074 ? asuint(_6041.y) : 1115684864u) * _5932) * _6070);
                float _6118 = mad(_6113.y, 2.0f, -1.0f);
                float _6119 = mad(_6113.x, 2.0f, -1.0f);
                precise float _6120 = _5975 * _6118;
                bool _6121 = _5975 == 0.0f;
                float _6124 = (_6121 || (_6118 == 0.0f)) ? 0.0f : _6120;
                precise float _6125 = _5975 * _6119;
                float _6128 = (_6121 || (_6119 == 0.0f)) ? 0.0f : _6125;
                precise float _6129 = (-0.0f) - (_5965);
                float _6130 = mad(_6129, _6119, 1.0f);
                precise float _6131 = (-0.0f) - _6124;
                float _6133 = mad(_6124, _5942, _5957);
                float _6134 = mad(_6128, _5942, _5964);
                float _6135 = asfloat(_5904);
                precise float _6136 = _6130 * _6135;
                bool _6137 = _6130 == 0.0f;
                float _6142 = asfloat(_5903);
                precise float _6143 = _6130 * _6142;
                precise float _6148 = (-0.0f) - _6128;
                float _6149 = mad(_6148, _6128, mad(_6131, _6124, 1.0f));
                uint _6150 = asuint(_6149);
                precise float _6151 = _6133 * _6133;
                float _6152 = asfloat(_5902);
                precise float _6153 = _6130 * _6152;
                precise float _6167 = (-1.0f) + sqrt((((953267991u | _6150) & 2147483647u) == 0u) ? asfloat(953267991u & _6150) : max(9.9999997473787516355514526367188e-05f, _6149));
                precise float _6168 = 0.5f * _6133;
                float _6171 = mad(_6167, _5942, 1.0f);
                precise float _6172 = (-0.5f) + _6113.z;
                precise float _6173 = _6171 * _6066;
                float _6177 = ((_6171 == 0.0f) || (_6066 == 0.0f)) ? 0.0f : _6173;
                precise float _6181 = 0.5f * _6177;
                float _6184 = rsqrt(mad(_6177, _6177, mad(_6134, _6134, _6151)));
                precise float _6185 = 0.5f * _6134;
                precise float _6188 = (-0.0f) - mad(mad(_6172, _5256, 0.5f), 2.0f, -1.0f);
                float _6189 = mad(_6188, _5937, 1.0f);
                float _6190 = asfloat(_5905);
                precise float _6191 = _6189 * _6190;
                _6203 = asuint((_6137 || (_6152 == 0.0f)) ? 0.0f : _6153);
                _6204 = asuint((_6137 || (_6142 == 0.0f)) ? 0.0f : _6143);
                _6205 = asuint((_6137 || (_6135 == 0.0f)) ? 0.0f : _6136);
                _6206 = asuint(((_6189 == 0.0f) || (_6190 == 0.0f)) ? 0.0f : _6191);
                _6207 = asuint(mad(_6181, _6184, 0.5f));
                _6208 = asuint(mad(_6185, _6184, 0.5f));
                _6209 = asuint(mad(_6168, _6184, 0.5f));
            }
            uint _6210 = _5165 + 64u;
            uint _6211 = _6210 + _5114;
            uint _6215 = min(((_6211 < _5114) ? _6210 : _6211), 2147483584u) >> 2u;
            float4 _6228 = asfloat(heap_ByteAddressBuffer(_5118).Load4(_6215 * 4 + 0));
            float _6229 = _6228.x;
            float _6230 = _6228.y;
            uint _6231 = asuint(_6230);
            float _6232 = _6228.z;
            float _6233 = _6228.w;
            precise float _6234 = _5279 * _6229;
            float _6238 = clamp(_6234, 0.0f, 1.0f);
            precise float _6239 = _5279 * _6230;
            float _6243 = clamp(_6239, 0.0f, 1.0f);
            precise float _6244 = _6243 + _6238;
            bool _6247 = (0.0f < _6244) || (0.0f > _6244);
            uint _16568;
            uint _16569;
            uint _16570;
            uint _16571;
            uint _16572;
            uint _16573;
            uint _16574;
            if (_6247 ? false : true)
            {
                _16568 = _6203;
                _16569 = _6204;
                _16570 = _6205;
                _16571 = _6206;
                _16572 = _6207;
                _16573 = _6208;
                _16574 = _6209;
            }
            else
            {
                float _6255 = (((1065353216u | _6231) & 2147483647u) == 0u) ? asfloat(1065353216u & _6231) : max(1.0f, _6230);
                float _6257 = mad(asfloat(_6209), 2.0f, -1.0f);
                float _6259 = mad(asfloat(_6208), 2.0f, -1.0f);
                precise float _6261 = _6255 * _5279;
                float _6265 = clamp(_6261, 0.0f, 1.0f);
                precise float _6266 = (-0.0f) - _6257;
                precise float _6268 = _6238 * _5255;
                bool _6270 = _5255 == 0.0f;
                precise float _6273 = _6265 * _5255;
                float _6276 = _6273;
                precise float _6277 = (-0.0f) - _6259;
                float _6278 = mad(_6277, _6259, mad(_6266, _6257, 1.0f));
                uint _6279 = asuint(_6278);
                uint _6295 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _6297 = (_6295 >> 31u) != 0u;
                uint _6300 = min((_6297 ? 606783u : _6295), 999999u);
                uint _6310 = _6297 ? (_6295 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_6295, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                float _6315 = asfloat(heap_ByteAddressBuffer(_6300).Load<uint>((min(_6310, 2147483584u) >> 2u) * 4 + 0));
                uint _6316 = 4u + _6310;
                float _6323 = asfloat(heap_ByteAddressBuffer(_6300).Load<uint>((min(((_6316 < _6310) ? 4u : _6316), 2147483584u) >> 2u) * 4 + 0));
                uint _6324 = 8u + _6310;
                float _6331 = asfloat(heap_ByteAddressBuffer(_6300).Load<uint>((min(((_6324 < _6310) ? 8u : _6324), 2147483584u) >> 2u) * 4 + 0));
                uint _6332 = _5165 + _5114;
                uint _6336 = min(((_6332 < _5114) ? _5165 : _6332), 2147483584u) >> 2u;
                float4 _6349 = asfloat(heap_ByteAddressBuffer(_5118).Load4(_6336 * 4 + 0));
                uint _6358 = _5165 + 16u;
                uint _6359 = _6358 + _5114;
                float _6367 = sqrt((((953267991u | _6279) & 2147483647u) == 0u) ? asfloat(953267991u & _6279) : max(9.9999997473787516355514526367188e-05f, _6278));
                precise float _6368 = _6315 * _6315;
                float _6371 = sqrt(mad(_6331, _6331, mad(_6323, _6323, _6368)));
                bool _6375 = (1.0f == asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_6359 < _5114) ? _6358 : _6359), 2147483584u) >> 2u) * 4 + 0))) && (_6247 && (_5298 && _4096));
                float _6382 = mad(asfloat(_6375 ? asuint(_6349.x) : 1115684864u), _632, asfloat(_6375 ? asuint(_6349.z) : 0u));
                float _6385 = mad(asfloat(_6375 ? asuint(_6349.y) : 1115684864u), _634, asfloat(_6375 ? asuint(_6349.w) : 0u));
                precise float _6386 = _6382 * _6232;
                float _6390 = _6386;
                precise float _6391 = _6385 * _6233;
                float _6395 = _6391;
                precise float _6396 = _6390 * _6371;
                bool _6398 = _6371 == 0.0f;
                precise float _6401 = _6395 * _6371;
                float4 _6414 = heap_Texture2DArray_float4(min(min(((_5333 << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(min(75u, 2047u)), float3(((_6390 == 0.0f) || _6398) ? 0.0f : _6396, ((_6395 == 0.0f) || _6398) ? 0.0f : _6401, round(asfloat(heap_ByteAddressBuffer(_5118).Load<uint>((min(((_5167 < _5114) ? _5166 : _5167), 2147483584u) >> 2u) * 4 + 0)))), land_dx * float2(asfloat(_6375 ? asuint(_6349.x) : 1115684864u) * _6232, asfloat(_6375 ? asuint(_6349.y) : 1115684864u) * _6233) * _6371, land_dy * float2(asfloat(_6375 ? asuint(_6349.x) : 1115684864u) * _6232, asfloat(_6375 ? asuint(_6349.y) : 1115684864u) * _6233) * _6371);
                float _6419 = mad(_6414.y, 2.0f, -1.0f);
                float _6420 = mad(_6414.x, 2.0f, -1.0f);
                precise float _6421 = _6276 * _6419;
                bool _6422 = _6276 == 0.0f;
                float _6425 = (_6422 || (_6419 == 0.0f)) ? 0.0f : _6421;
                precise float _6426 = _6276 * _6420;
                float _6429 = (_6422 || (_6420 == 0.0f)) ? 0.0f : _6426;
                precise float _6430 = (-0.0f) - (_6268);
                float _6431 = mad(_6430, _6420, 1.0f);
                precise float _6432 = (-0.0f) - _6425;
                float _6434 = mad(_6425, _6243, _6257);
                float _6435 = mad(_6429, _6243, _6259);
                float _6436 = asfloat(_6205);
                precise float _6437 = _6431 * _6436;
                bool _6438 = _6431 == 0.0f;
                float _6443 = asfloat(_6204);
                precise float _6444 = _6431 * _6443;
                precise float _6449 = (-0.0f) - _6429;
                float _6450 = mad(_6449, _6429, mad(_6432, _6425, 1.0f));
                uint _6451 = asuint(_6450);
                precise float _6452 = _6434 * _6434;
                float _6453 = asfloat(_6203);
                precise float _6454 = _6431 * _6453;
                precise float _6468 = (-1.0f) + sqrt((((953267991u | _6451) & 2147483647u) == 0u) ? asfloat(953267991u & _6451) : max(9.9999997473787516355514526367188e-05f, _6450));
                precise float _6469 = 0.5f * _6434;
                float _6472 = mad(_6468, _6243, 1.0f);
                precise float _6473 = (-0.5f) + _6414.z;
                precise float _6474 = _6472 * _6367;
                float _6478 = ((_6472 == 0.0f) || (_6367 == 0.0f)) ? 0.0f : _6474;
                precise float _6480 = 0.5f * _6435;
                precise float _6485 = 0.5f * _6478;
                float _6488 = rsqrt(mad(_6478, _6478, mad(_6435, _6435, _6452)));
                precise float _6489 = (-0.0f) - mad(mad(_6473, _5255, 0.5f), 2.0f, -1.0f);
                float _6490 = mad(_6489, _6238, 1.0f);
                float _6491 = asfloat(_6206);
                precise float _6492 = _6490 * _6491;
                _16568 = asuint((_6438 || (_6453 == 0.0f)) ? 0.0f : _6454);
                _16569 = asuint((_6438 || (_6443 == 0.0f)) ? 0.0f : _6444);
                _16570 = asuint((_6438 || (_6436 == 0.0f)) ? 0.0f : _6437);
                _16571 = asuint(((_6490 == 0.0f) || (_6491 == 0.0f)) ? 0.0f : _6492);
                _16572 = asuint(mad(_6485, _6488, 0.5f));
                _16573 = asuint(mad(_6480, _6488, 0.5f));
                _16574 = asuint(mad(_6469, _6488, 0.5f));
            }
            _6504 = _16568;
            _6505 = _16569;
            _6506 = _16570;
            _6507 = _16571;
            _6508 = _16572;
            _6509 = _16573;
            _6510 = _16574;
        }
        float _6517 = mad(asfloat(_6509), 2.0f, -1.0f);
        precise float _6518 = 1.0f - _4107;
        float _6519 = asfloat(_6508);
        precise float _6520 = _6519 + _6519;
        uint _6526 = min(64u, 2047u);
        float4 _6530 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_923 < _398) ? 340u : _923), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(_6526), float2(mad(0.99609375f, _632, 0.001953125f), mad(0.99609375f, _634, 0.001953125f)), 2.0f);
        float4 _6543 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_388).Load<uint>((min(((_933 < _398) ? 348u : _933), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).Sample(heap_sampler(_6526), float2(mad(0.9921875f, _632, 0.00390625f), mad(0.9921875f, _634, 0.00390625f)));
        float _6548 = mad(asfloat(_6510), 2.0f, -1.0f);
        float _6549 = mad(_6530.y, -2.0f, 1.0f);
        float _6551 = mad(_6530.x, -2.0f, 1.0f);
        precise float _6553 = _6549 * _4107;
        bool _6555 = _4107 == 0.0f;
        float _6557 = _6553;
        precise float _6558 = _6551 * _4107;
        float _6562 = mad(mad(_6530.z, 2.0f, -1.0f), _4107, _6518);
        precise float _6563 = 1.0f / _6520;
        precise float _6564 = _6548 * _6557;
        bool _6565 = _6548 == 0.0f;
        float _6570 = mad(_6520, _6562, mad(_6517, _6558, (_6565 || (_6557 == 0.0f)) ? 0.0f : _6564));
        precise float _6571 = _6570 * _6548;
        bool _6572 = _6570 == 0.0f;
        float _6574 = (_6572 || _6565) ? 0.0f : _6571;
        precise float _6575 = _6570 * _6517;
        float _6578 = (_6572 || (_6517 == 0.0f)) ? 0.0f : _6575;
        precise float _6579 = _6574 * _6563;
        bool _6581 = _6563 == 0.0f;
        precise float _6584 = _6578 * _6563;
        precise float _6588 = (-0.0f) - _6549;
        float _6589 = mad(_6588, _4107, ((_6574 == 0.0f) || _6581) ? 0.0f : _6579);
        precise float _6590 = (-0.0f) - _6551;
        float _6591 = mad(_6590, _4107, ((_6578 == 0.0f) || _6581) ? 0.0f : _6584);
        precise float _6592 = _6570 - _6562;
        precise float _6593 = _6589 * _6589;
        float _6596 = rsqrt(mad(_6592, _6592, mad(_6591, _6591, _6593)));
        precise float _6597 = _6596 * _6589;
        bool _6598 = _6596 == 0.0f;
        float _6601 = (_6598 || (_6589 == 0.0f)) ? 0.0f : _6597;
        precise float _6602 = _6596 * _6591;
        float _6605 = (_6598 || (_6591 == 0.0f)) ? 0.0f : _6602;
        precise float _6606 = (-0.0f) - _6601;
        precise float _6608 = _6601 * TEXCOORD_5.y;
        bool _6609 = _6601 == 0.0f;
        precise float _6612 = _6601 * TEXCOORD_5.x;
        precise float _6615 = _6601 * TEXCOORD_5.z;
        precise float _6618 = (-0.0f) - _6605;
        float _6619 = mad(_6618, _6605, mad(_6606, _6601, 1.0f));
        uint _6620 = asuint(_6619);
        float _6631 = sqrt((((953267991u | _6620) & 2147483647u) == 0u) ? asfloat(953267991u & _6620) : max(9.9999997473787516355514526367188e-05f, _6619));
        float _6632 = mad(_6631, TEXCOORD_2.y, mad(_6605, TEXCOORD_4.y, (_6609 || _981) ? 0.0f : _6608));
        float _6633 = mad(_6631, TEXCOORD_2.x, mad(_6605, TEXCOORD_4.x, (_6609 || _976) ? 0.0f : _6612));
        float _6634 = mad(_6631, TEXCOORD_2.z, mad(_6605, TEXCOORD_4.z, (_6609 || _986) ? 0.0f : _6615));
        precise float _6635 = _6632 * _6632;
        float _6638 = rsqrt(mad(_6634, _6634, mad(_6633, _6633, _6635)));
        precise float _6639 = _6632 * _6638;
        bool _6641 = _6638 == 0.0f;
        precise float _6645 = _6633 * _6638;
        precise float _6650 = _6634 * _6638;
        precise float _6655 = _5296 * _823;
        _6660 = asuint(mad(asfloat(_4745), _4763, asfloat(_3851)));
        _6661 = _6504;
        _6662 = _6505;
        _6663 = _6506;
        _6664 = _6507;
        _6665 = asuint(_6543.x);
        _6666 = asuint(_5296);
        _6667 = asuint(((_6634 == 0.0f) || _6641) ? 0.0f : _6650);
        _6668 = asuint(((_6633 == 0.0f) || _6641) ? 0.0f : _6645);
        _6669 = asuint(((_6632 == 0.0f) || _6641) ? 0.0f : _6639);
        _6670 = asuint(_6655);
    }
    if (!_879)
    {
        precise float _6671 = 8.0f * _632;
        precise float _6674 = 8.0f * _634;
        uint _6679 = uint(gl_FragCoord.x);
        uint _6682 = ((uint(int(_6674)) << 3u) + uint(int(_6671))) * 4u;
        uint _6691 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 128u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _6693 = (_6691 >> 31u) != 0u;
        uint _6704 = _6693 ? (_6691 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_6691, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _6705 = _6682 + _6704;
        uint _6708 = min((_6693 ? 606783u : _6691), 999999u);
        uint _6715 = asuint(asfloat(heap_ByteAddressBuffer(_6708).Load<uint>((min(((_6705 < _6704) ? _6682 : _6705), 2147483584u) >> 2u) * 4 + 0)));
        uint _6725 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 160u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _6727 = (_6725 >> 31u) != 0u;
        uint _6730 = min((_6727 ? 606783u : _6725), 999999u);
        uint _6740 = _6727 ? (_6725 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_6725, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _6741 = 68u + _6740;
        float _6749 = asfloat(heap_ByteAddressBuffer(_6730).Load<uint>((min(((_6741 < _6740) ? 68u : _6741), 2147483584u) >> 2u) * 4 + 0));
        uint _6750 = 72u + _6740;
        float _6758 = asfloat(heap_ByteAddressBuffer(_6730).Load<uint>((min(((_6750 < _6740) ? 72u : _6750), 2147483584u) >> 2u) * 4 + 0));
        precise float _6759 = 0.015625f * _628;
        float _6760 = _6759;
        float _6761 = mad(-0.015625f, _629, 1.0f);
        precise float _6762 = 0.0041666668839752674102783203125f * _6749;
        bool _6764 = _6749 == 0.0f;
        float _6765 = _6762;
        uint _6766 = asuint(_6765);
        precise float _6767 = 0.00208333344198763370513916015625f * _6749;
        precise float _6770 = 0.007407407276332378387451171875f * _6758;
        bool _6772 = _6758 == 0.0f;
        float _6773 = _6770;
        uint _6774 = asuint(_6773);
        float _6776 = frac(_6761);
        uint _6779 = uint(_6765);
        precise float _6781 = (-0.0f) - floor(_6760);
        bool _6783 = IsHelperLane();
        uint _6797 = WaveReadFirstLane(_6779, _6783);
        bool _6798 = IsHelperLane();
        uint _6799 = _6798 ? _6779 : _6797;
        precise float _6802 = 1.0f / float(_6799);
        precise float _6803 = 4294966784.0f * _6802;
        uint _6807 = uint(_6803);
        bool _6808 = IsHelperLane();
        uint _6809 = WaveReadFirstLane(_6807, _6808);
        uint _6810 = _6798 ? _6807 : _6809;
        uint _6826 = _6679 - (quotient(_6679, _6799) * _6799);
        bool _6829 = _874 || _821;
        uint _6831 = ((_6799 <= _6826) && _6829) ? (_6826 - _6799) : _6826;
        uint _6833 = (_6715 << 24u) >> 24u;
        float _6837 = float(int(_6833 << 8u));
        precise float _6838 = _6837 * _6761;
        bool _6839 = _6837 == 0.0f;
        uint _6843 = asuint(_6838);
        precise float _6844 = _6837 * _6760;
        uint _6848 = asuint(_6844);
        float _6857 = asfloat(QuadReadLaneAt(_6843, 0u));
        precise float _6858 = asfloat(QuadReadLaneAt(_6843, 2u)) - _6857;
        precise float _6860 = asfloat(QuadReadLaneAt(_6843, 1u)) - _6857;
        float _6862 = asfloat(QuadReadLaneAt(_6848, 0u));
        precise float _6863 = asfloat(QuadReadLaneAt(_6848, 2u)) - _6862;
        precise float _6865 = asfloat(QuadReadLaneAt(_6848, 1u)) - _6862;
        precise float _6866 = _6858 * _6858;
        precise float _6867 = _6860 * _6860;
        uint _6869 = 8u & 31u;
        float _6873 = mad(_6863, _6863, _6866);
        uint _6874 = asuint(_6873);
        float _6875 = mad(_6865, _6865, _6867);
        uint _6876 = asuint(_6875);
        uint _6879 = _6876 | _6874;
        bool _6881 = (_6879 & 2147483647u) == 0u;
        float _6889 = log2(_6881 ? asfloat(_6876 & _6874) : max(_6875, _6873));
        precise float _6890 = _6889 - log2(_6881 ? asfloat(_6879) : min(_6875, _6873));
        precise float _6891 = _6890 * 0.5f;
        uint _6894 = 1073741824u | asuint(_6891);
        precise float _6899 = _794 - (((_6894 & 2147483647u) == 0u) ? asfloat(_6894) : min(2.0f, _6891));
        float _6900 = mad(0.5f, _6889, _6899);
        float _6907 = float(int(uint(int(((asuint(_6900) & 2147483647u) == 0u) ? 0.0f : max(0.0f, _6900)))));
        uint _6908 = uint(_6907);
        uint _6909 = 31u & _6908;
        float _6916 = float(int(_6833 >> (_6909 & 31u)));
        precise float _6919 = (-8.0f) + log2(_6837);
        uint _6930 = ((_6907 < _6919) && ((_6833 != 255u) && _6829)) ? _6908 : 15u;
        bool _6933 = uint(_6767) == (((_6799 <= _6831) && _6829) ? (_6831 - _6799) : _6831);
        uint _6982;
        if (_6933 ? false : true)
        {
            _6982 = 0u;
        }
        else
        {
            uint _6935 = uint(_6773);
            uint _6936 = uint(gl_FragCoord.y);
            bool _6937 = IsHelperLane();
            uint _6938 = WaveReadFirstLane(_6935, _6937);
            bool _6939 = IsHelperLane();
            uint _6940 = _6939 ? _6935 : _6938;
            precise float _6943 = 1.0f / float(_6940);
            precise float _6944 = 4294966784.0f * _6943;
            uint _6947 = uint(_6944);
            bool _6948 = IsHelperLane();
            uint _6949 = WaveReadFirstLane(_6947, _6948);
            uint _6950 = _6939 ? _6947 : _6949;
            uint _6964 = _6936 - (quotient(_6936, _6940) * _6940);
            bool _6967 = _6933 && _6829;
            uint _6969 = ((_6940 <= _6964) && _6967) ? (_6964 - _6940) : _6964;
            precise float _6974 = 0.0037037036381661891937255859375f * _6758;
            _6982 = ((uint(_6974) == (((_6940 <= _6969) && _6967) ? (_6969 - _6940) : _6969)) && _6967) ? 4294967295u : 0u;
        }
        if (!((4294967295u == _6982) ? ((15u != _6930) ? false : true) : true))
        {
            precise float _6989 = 1.0f / _6773;
            uint _6990 = asuint(_6989);
            uint _6993 = (_6774 & 8388607u) | 8388608u;
            precise float _7009 = asfloat(_6990 & 2147483647u) * asfloat(_6774 & 2139095040u);
            precise float _7010 = _7009 * 1.1920928955078125e-07f;
            precise float _7013 = float(int(_6993 * ((_6990 & 8388607u) | 8388608u))) * _7010;
            uint _7016 = _6990 - uint(int(round(_7013)));
            uint _7020 = (_6993 * ((_7016 & 8388607u) | 8388608u)) << 1u;
            float _7029 = asfloat(((((_6774 >> 23u) & 255u) - 1u) <= 250u) ? ((_7016 - uint(int(_7020) > int(_6993))) + uint(int(_7020) < int(-_6993))) : _6990);
            precise float _7034 = 1.0f / _6765;
            uint _7035 = asuint(_7034);
            uint _7037 = (_6766 & 8388607u) | 8388608u;
            precise float _7049 = asfloat(_7035 & 2147483647u) * asfloat(_6766 & 2139095040u);
            precise float _7050 = _7049 * 1.1920928955078125e-07f;
            precise float _7052 = float(int(_7037 * ((_7035 & 8388607u) | 8388608u))) * _7050;
            uint _7055 = _7035 - uint(int(round(_7052)));
            uint _7059 = (_7037 * ((_7055 & 8388607u) | 8388608u)) << 1u;
            float _7068 = asfloat(((((_6766 >> 23u) & 255u) - 1u) <= 250u) ? ((_7055 - uint(int(_7059) > int(_7037))) + uint(int(_7059) < int(-_7037))) : _7035);
            precise float _7071 = gl_FragCoord.y * _7029;
            uint _7076 = 1u + (((1048320u & (uint(float(int(uint(int(mad(_6916, (_6776 >= 1.0f) ? 0.999999940395355224609375f : _6776, float(int(spvBitfieldUExtract(_6715, _6869, min((12u & 31u), (32u - _6869))) >> _6909)))))))) << 8u)) | (uint(float(int(uint(int(mad(_6916, mad(0.015625f, _628, _6781), float(int((_6715 >> 20u) >> _6909)))))))) << 20u)) | (255u & _6930));
            precise float _7077 = gl_FragCoord.x * _7068;
            heap_RWTexture2D_float4(min(min(((asuint(_791.x) << 5u) >> 5u), 606782u), 999999u))[uint2(uint(((gl_FragCoord.x == 0.0f) || (_7068 == 0.0f)) ? 0.0f : _7077), uint(((gl_FragCoord.y == 0.0f) || (_7029 == 0.0f)) ? 0.0f : _7071))] = asfloat(_7076).xxxx;
        }
    }
    precise float _7099 = (-0.800000011920928955078125f) + _828;
    float _7103 = clamp(mad(-5.0f, _7099, 1.0f), 0.0f, 1.0f);
    bool _7104 = _529.x == 1.0f;
    bool _7105 = _529.y == 1.0f;
    bool _7106 = _529.z == 1.0f;
    bool _7107 = _529.w == 1.0f;
    uint _7116 = min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_230 < _174) ? _217 : _230), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u);
    uint _7119 = min(67u, 2047u);
    float4 _7125 = heap_Texture2D_float4(_7116).Sample(heap_sampler(_7119), float2(asfloat(_7104 ? _584 : _558), asfloat(_7104 ? _556 : _560)));
    float _7127 = _7125.z;
    uint _7130 = min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_296 < _174) ? _108 : _296), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u);
    float4 _7136 = heap_Texture2D_float4(_7130).Sample(heap_sampler(_7119), float2(asfloat(_7105 ? _584 : _558), asfloat(_7105 ? _556 : _560)));
    float _7138 = _7136.z;
    uint _7141 = min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_252 < _174) ? _239 : _252), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u);
    float4 _7147 = heap_Texture2D_float4(_7141).Sample(heap_sampler(_7119), float2(asfloat(_7106 ? _584 : _558), asfloat(_7106 ? _556 : _560)));
    float _7149 = _7147.z;
    precise float _7152 = TEXCOORD_10.y * TEXCOORD_10.y;
    uint _7155 = min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_175 < _174) ? _109 : _175), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u);
    float4 _7161 = heap_Texture2D_float4(_7155).Sample(heap_sampler(_7119), float2(asfloat(_7107 ? _584 : _558), asfloat(_7107 ? _556 : _560)));
    float _7163 = _7161.z;
    precise float _7164 = TEXCOORD_7.y * TEXCOORD_7.y;
    precise float _7165 = TEXCOORD_6.y * TEXCOORD_6.y;
    uint _7176 = min(64u, 2047u);
    float4 _7180 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_208 < _174) ? _204 : _208), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(_7176), float2(_632, _634), 0.0f);
    float _7182 = _7180.x;
    float _7183 = rsqrt(mad(TEXCOORD_7.z, TEXCOORD_7.z, mad(TEXCOORD_7.x, TEXCOORD_7.x, _7164)));
    uint _7186 = min((_472 + 256u), 2147483584u) >> 2u;
    float4 _7199 = asfloat(heap_ByteAddressBuffer(_473).Load4(_7186 * 4 + 0));
    uint _7207 = min((_472 + 272u), 2147483584u) >> 2u;
    float4 _7220 = asfloat(heap_ByteAddressBuffer(_473).Load4(_7207 * 4 + 0));
    uint _7227 = min((_472 + 192u), 2147483584u) >> 2u;
    float4 _7240 = asfloat(heap_ByteAddressBuffer(_473).Load4(_7227 * 4 + 0));
    float _7242 = _7240.y;
    uint _7248 = min((_472 + 208u), 2147483584u) >> 2u;
    float4 _7261 = asfloat(heap_ByteAddressBuffer(_473).Load4(_7248 * 4 + 0));
    float _7262 = _7261.x;
    float _7263 = _7261.y;
    float _7264 = _7261.z;
    float _7265 = _7261.w;
    uint _7268 = min((_472 + 224u), 2147483584u) >> 2u;
    float4 _7281 = asfloat(heap_ByteAddressBuffer(_473).Load4(_7268 * 4 + 0));
    float _7282 = _7281.x;
    float _7283 = _7281.y;
    float _7284 = _7281.z;
    float _7285 = _7281.w;
    uint _7289 = min((_472 + 240u), 2147483584u) >> 2u;
    float4 _7302 = asfloat(heap_ByteAddressBuffer(_473).Load4(_7289 * 4 + 0));
    float _7303 = _7302.x;
    float _7304 = _7302.y;
    float _7305 = _7302.z;
    float _7306 = _7302.w;
    uint _7315 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 64u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _7317 = (_7315 >> 31u) != 0u;
    uint _7320 = min((_7317 ? 606783u : _7315), 999999u);
    uint _7330 = _7317 ? (_7315 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_7315, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    float _7335 = asfloat(heap_ByteAddressBuffer(_7320).Load<uint>((min(_7330, 2147483584u) >> 2u) * 4 + 0));
    float _7336 = rsqrt(mad(TEXCOORD_6.z, TEXCOORD_6.z, mad(TEXCOORD_6.x, TEXCOORD_6.x, _7165)));
    precise float _7337 = _7336 * TEXCOORD_6.y;
    bool _7338 = _7336 == 0.0f;
    uint _7342 = asuint((_7338 || (TEXCOORD_6.y == 0.0f)) ? 0.0f : _7337);
    precise float _7343 = 1.0f - _7335;
    precise float _7344 = _7127 - _7199.x;
    precise float _7345 = _7138 - _7199.y;
    precise float _7346 = _7149 - _7199.z;
    precise float _7347 = (-1.0f) + _7127;
    precise float _7348 = (-1.0f) + _7149;
    precise float _7349 = _7303 * _7344;
    float _7353 = _7349;
    uint _7354 = asuint(_7353);
    precise float _7355 = _7304 * _7345;
    float _7359 = _7355;
    uint _7360 = asuint(_7359);
    precise float _7361 = _7305 * _7346;
    float _7365 = _7361;
    uint _7366 = asuint(_7365);
    precise float _7367 = _7262 + _7347;
    precise float _7368 = _7163 - _7199.w;
    float _7375 = (((1008981770u | _7354) & 2147483647u) == 0u) ? asfloat(1008981770u & _7354) : max(0.00999999977648258209228515625f, _7353);
    float _7382 = (((1008981770u | _7360) & 2147483647u) == 0u) ? asfloat(1008981770u & _7360) : max(0.00999999977648258209228515625f, _7359);
    float _7389 = (((1008981770u | _7366) & 2147483647u) == 0u) ? asfloat(1008981770u & _7366) : max(0.00999999977648258209228515625f, _7365);
    precise float _7390 = (-1.0f) + _7163;
    precise float _7391 = _7306 * _7368;
    float _7395 = _7391;
    uint _7396 = asuint(_7395);
    precise float _7397 = _7375 * _836;
    float _7401 = _7397;
    precise float _7402 = _7382 * _834;
    float _7406 = _7402;
    precise float _7407 = _7389 * _846;
    float _7411 = _7407;
    float _7412 = asfloat(_6670);
    precise float _7413 = _7412 * _828;
    float _7417 = _7413;
    uint _7418 = asuint(_7417);
    float _7425 = (((1008981770u | _7396) & 2147483647u) == 0u) ? asfloat(1008981770u & _7396) : max(0.00999999977648258209228515625f, _7395);
    precise float _7426 = _7401 * _7103;
    bool _7428 = _7103 == 0.0f;
    float _7431 = clamp(_7426, 0.0f, 1.0f);
    uint _7432 = asuint(_7431);
    precise float _7433 = _7406 * _7103;
    float _7437 = clamp(_7433, 0.0f, 1.0f);
    uint _7438 = asuint(_7437);
    precise float _7439 = _7411 * _7103;
    float _7443 = clamp(_7439, 0.0f, 1.0f);
    uint _7444 = asuint(_7443);
    precise float _7445 = (-0.20000000298023223876953125f) + _7220.z;
    precise float _7446 = _7425 * _859;
    float _7450 = _7446;
    precise float _7451 = (-0.20000000298023223876953125f) + _7220.w;
    precise float _7452 = (-0.20000000298023223876953125f) + _7220.x;
    float _7459 = (((_7432 | _7438) & 2147483647u) == 0u) ? asfloat(_7432 & _7438) : max(_7431, _7437);
    uint _7461 = asuint(_7459);
    float _7467 = (((_7461 | _7444) & 2147483647u) == 0u) ? asfloat(_7461 & _7444) : max(_7459, _7443);
    uint _7468 = asuint(_7467);
    precise float _7469 = (-0.20000000298023223876953125f) + _7220.y;
    precise float _7470 = _7450 * _7103;
    float _7474 = clamp(_7470, 0.0f, 1.0f);
    uint _7475 = asuint(_7474);
    precise float _7476 = 1.75438594818115234375f * _7451;
    precise float _7480 = 1.75438594818115234375f * _7452;
    precise float _7484 = 1.75438594818115234375f * _7445;
    precise float _7488 = 1.75438594818115234375f * _7469;
    float _7498 = (((_7468 | _7475) & 2147483647u) == 0u) ? asfloat(_7468 & _7475) : max(_7467, _7474);
    uint _7500 = asuint(_7498);
    float _7507 = mad(-19.0f, clamp(_7476, 0.0f, 1.0f), 20.0f);
    float _7508 = mad(-19.0f, clamp(_7480, 0.0f, 1.0f), 20.0f);
    float _7509 = mad(-19.0f, clamp(_7484, 0.0f, 1.0f), 20.0f);
    float _7510 = mad(-19.0f, clamp(_7488, 0.0f, 1.0f), 20.0f);
    precise float _7511 = 1.0f / ((((_7500 | _7418) & 2147483647u) == 0u) ? asfloat(_7500 & _7418) : max(_7498, _7417));
    precise float _7512 = 0.0199999995529651641845703125f * _7285;
    bool _7514 = _7285 == 0.0f;
    float _7515 = _7512;
    precise float _7516 = _7264 + _7348;
    precise float _7517 = _7437 * _7511;
    bool _7519 = _7511 == 0.0f;
    precise float _7522 = _7431 * _7511;
    precise float _7526 = _7474 * _7511;
    precise float _7530 = _7443 * _7511;
    precise float _7534 = _7417 * _7511;
    float _7538 = log2(((_7437 == 0.0f) || _7519) ? 0.0f : _7517);
    float _7539 = log2(((_7443 == 0.0f) || _7519) ? 0.0f : _7530);
    float _7540 = log2(((_7474 == 0.0f) || _7519) ? 0.0f : _7526);
    precise float _7541 = _7538 * _7510;
    precise float _7546 = TEXCOORD_2.y * TEXCOORD_2.y;
    float _7547 = log2(((_7431 == 0.0f) || _7519) ? 0.0f : _7522);
    precise float _7548 = _7539 * _7509;
    precise float _7554 = _7540 * _7507;
    float _7559 = log2(((_7417 == 0.0f) || _7519) ? 0.0f : _7534);
    precise float _7560 = TEXCOORD_8.y * TEXCOORD_8.y;
    precise float _7562 = _7547 * _7508;
    precise float _7568 = TEXCOORD_4.y * TEXCOORD_4.y;
    precise float _7571 = 10.0f * _7559;
    precise float _7577 = (-0.001000000047497451305389404296875f) + exp2(((_7539 == 0.0f) || (_7509 == 0.0f)) ? 0.0f : _7548);
    precise float _7580 = (-0.001000000047497451305389404296875f) + exp2(((_7547 == 0.0f) || (_7508 == 0.0f)) ? 0.0f : _7562);
    precise float _7582 = (-0.001000000047497451305389404296875f) + exp2(((_7538 == 0.0f) || (_7510 == 0.0f)) ? 0.0f : _7541);
    precise float _7583 = (-0.001000000047497451305389404296875f) + exp2(((_7540 == 0.0f) || (_7507 == 0.0f)) ? 0.0f : _7554);
    precise float _7584 = _7580 + _7582;
    float _7585 = rsqrt(mad(TEXCOORD_2.z, TEXCOORD_2.z, mad(TEXCOORD_2.x, TEXCOORD_2.x, _7546)));
    precise float _7586 = _7577 + _7583;
    precise float _7587 = (-0.001000000047497451305389404296875f) + exp2(_7571);
    precise float _7588 = (-1.0f) + _7138;
    precise float _7589 = TEXCOORD_5.y * TEXCOORD_5.y;
    float _7590 = rsqrt(mad(TEXCOORD_4.z, TEXCOORD_4.z, mad(TEXCOORD_4.x, TEXCOORD_4.x, _7568)));
    precise float _7591 = _7584 + _7586;
    precise float _7592 = _7263 + _7588;
    precise float _7594 = 0.0199999995529651641845703125f * _7282;
    bool _7595 = _7282 == 0.0f;
    float _7596 = _7594;
    precise float _7597 = _7587 + _7591;
    precise float _7598 = _7585 * TEXCOORD_2.z;
    bool _7599 = _7585 == 0.0f;
    float _7602 = (_7599 || (TEXCOORD_2.z == 0.0f)) ? 0.0f : _7598;
    uint _7603 = asuint(_7602);
    precise float _7605 = _7585 * TEXCOORD_2.y;
    float _7608 = (_7599 || (TEXCOORD_2.y == 0.0f)) ? 0.0f : _7605;
    precise float _7609 = 1.0f / _7597;
    precise float _7610 = 0.0199999995529651641845703125f * _7283;
    bool _7611 = _7283 == 0.0f;
    float _7612 = _7610;
    precise float _7615 = _7585 * TEXCOORD_2.x;
    float _7618 = (_7599 || (TEXCOORD_2.x == 0.0f)) ? 0.0f : _7615;
    float _7619 = rsqrt(mad(TEXCOORD_5.z, TEXCOORD_5.z, mad(TEXCOORD_5.x, TEXCOORD_5.x, _7589)));
    precise float _7620 = _7582 * _7609;
    bool _7622 = _7609 == 0.0f;
    float _7625 = clamp(((_7582 == 0.0f) || _7622) ? 0.0f : _7620, 0.0f, 1.0f);
    precise float _7626 = _7580 * _7609;
    float _7630 = clamp(((_7580 == 0.0f) || _7622) ? 0.0f : _7626, 0.0f, 1.0f);
    precise float _7631 = _7583 * _7609;
    float _7635 = clamp(((_7583 == 0.0f) || _7622) ? 0.0f : _7631, 0.0f, 1.0f);
    precise float _7636 = _7577 * _7609;
    float _7640 = clamp(((_7577 == 0.0f) || _7622) ? 0.0f : _7636, 0.0f, 1.0f);
    float _7641 = rsqrt(mad(TEXCOORD_8.z, TEXCOORD_8.z, mad(TEXCOORD_8.x, TEXCOORD_8.x, _7560)));
    precise float _7642 = 0.0199999995529651641845703125f * _7625;
    bool _7643 = _7625 == 0.0f;
    float _7644 = _7642;
    precise float _7645 = 0.0199999995529651641845703125f * _7630;
    bool _7646 = _7630 == 0.0f;
    float _7647 = _7645;
    precise float _7648 = _7625 * _7612;
    bool _7649 = _7612 == 0.0f;
    precise float _7652 = _7265 + _7390;
    precise float _7653 = 0.0199999995529651641845703125f * _7640;
    bool _7654 = _7640 == 0.0f;
    float _7655 = _7653;
    precise float _7656 = _7283 * _7644;
    float _7659 = _7656;
    precise float _7660 = _7282 * _7647;
    precise float _7664 = 0.0199999995529651641845703125f * _7635;
    bool _7665 = _7635 == 0.0f;
    float _7666 = _7664;
    float _7668 = rsqrt(mad(TEXCOORD_8.z, TEXCOORD_8.z, mad(TEXCOORD_10.x, TEXCOORD_10.x, _7152)));
    precise float _7669 = _7659 * _7592;
    precise float _7674 = _7285 * _7666;
    precise float _7679 = _7284 * _7655;
    bool _7680 = _7284 == 0.0f;
    precise float _7685 = 0.0199999995529651641845703125f * _7284;
    float _7686 = _7685;
    precise float _7687 = (-0.0f) - _7343;
    float _7688 = mad(_7687, _7182, 1.0f);
    precise float _7689 = _7619 * TEXCOORD_5.y;
    bool _7690 = _7619 == 0.0f;
    uint _7694 = asuint((_7690 || (TEXCOORD_5.y == 0.0f)) ? 0.0f : _7689);
    float _7696 = mad(_7640, _7686, mad(_7635, _7515, mad(_7630, _7596, _7648)));
    precise float _7697 = _7619 * TEXCOORD_5.z;
    uint _7701 = asuint((_7690 || (TEXCOORD_5.z == 0.0f)) ? 0.0f : _7697);
    precise float _7702 = _7688 * TEXCOORD_15;
    float _7706 = ((_7688 == 0.0f) || (TEXCOORD_15 == 0.0f)) ? 0.0f : _7702;
    precise float _7707 = _7641 * TEXCOORD_8.z;
    bool _7708 = _7641 == 0.0f;
    float _7711 = (_7708 || (TEXCOORD_8.z == 0.0f)) ? 0.0f : _7707;
    float _7713 = mad(_7679, _7516, mad(_7674, _7652, mad(_7660, _7367, _7669)));
    precise float _7714 = 1.0f - COLOR_2.x;
    precise float _7715 = _7619 * TEXCOORD_5.x;
    uint _7719 = asuint((_7690 || (TEXCOORD_5.x == 0.0f)) ? 0.0f : _7715);
    precise float _7720 = _7590 * TEXCOORD_4.z;
    bool _7721 = _7590 == 0.0f;
    uint _7725 = asuint((_7721 || (TEXCOORD_4.z == 0.0f)) ? 0.0f : _7720);
    precise float _7726 = _7590 * TEXCOORD_4.y;
    uint _7730 = asuint((_7721 || (TEXCOORD_4.y == 0.0f)) ? 0.0f : _7726);
    precise float _7731 = _7590 * TEXCOORD_4.x;
    uint _7735 = asuint((_7721 || (TEXCOORD_4.x == 0.0f)) ? 0.0f : _7731);
    precise float _7736 = _7641 * TEXCOORD_8.y;
    float _7739 = (_7708 || (TEXCOORD_8.y == 0.0f)) ? 0.0f : _7736;
    precise float _7740 = _7641 * TEXCOORD_8.x;
    float _7743 = (_7708 || (TEXCOORD_8.x == 0.0f)) ? 0.0f : _7740;
    precise float _7744 = _7668 * TEXCOORD_10.y;
    bool _7745 = _7668 == 0.0f;
    float _7748 = (_7745 || (TEXCOORD_10.y == 0.0f)) ? 0.0f : _7744;
    precise float _7749 = _7183 * TEXCOORD_7.y;
    bool _7750 = _7183 == 0.0f;
    uint _7754 = asuint((_7750 || (TEXCOORD_7.y == 0.0f)) ? 0.0f : _7749);
    precise float _7755 = _7336 * TEXCOORD_6.x;
    uint _7759 = asuint((_7338 || (TEXCOORD_6.x == 0.0f)) ? 0.0f : _7755);
    uint _7761 = 3212836864u | asuint(_7711);
    precise float _7767 = _7696 * _7706;
    bool _7769 = _7706 == 0.0f;
    float _7771 = _7767;
    precise float _7772 = _7668 * TEXCOORD_10.x;
    float _7775 = (_7745 || (TEXCOORD_10.x == 0.0f)) ? 0.0f : _7772;
    precise float _7776 = _7183 * TEXCOORD_7.z;
    uint _7780 = asuint((_7750 || (TEXCOORD_7.z == 0.0f)) ? 0.0f : _7776);
    precise float _7781 = _7183 * TEXCOORD_7.x;
    uint _7785 = asuint((_7750 || (TEXCOORD_7.x == 0.0f)) ? 0.0f : _7781);
    precise float _7786 = _7336 * TEXCOORD_6.z;
    uint _7790 = asuint((_7338 || (TEXCOORD_6.z == 0.0f)) ? 0.0f : _7786);
    precise float _7791 = _7343 * _7182;
    precise float _7796 = _7587 * _7609;
    precise float _7801 = _7713 * _7714;
    bool _7803 = _7714 == 0.0f;
    float _7805 = _7801;
    uint _7935;
    uint _7936;
    uint _7937;
    uint _7938;
    if (0.0f < _7771)
    {
        precise float _7807 = _7263 * _7612;
        float _7810 = _7807;
        precise float _7811 = _7262 * _7596;
        precise float _7816 = _7265 * _7515;
        precise float _7821 = _7264 * _7686;
        precise float _7826 = _7625 * _7810;
        precise float _7831 = 1.0f / (((_7761 & 2147483647u) == 0u) ? asfloat(_7761) : min(-1.0f, _7711));
        float _7833 = mad(_7640, _7821, mad(_7635, _7816, mad(_7630, _7811, _7826)));
        precise float _7834 = _7743 * _7831;
        bool _7836 = _7831 == 0.0f;
        float _7838 = ((_7743 == 0.0f) || _7836) ? 0.0f : _7834;
        precise float _7839 = _7775 * _7831;
        float _7842 = ((_7775 == 0.0f) || _7836) ? 0.0f : _7839;
        precise float _7843 = _7739 * _7831;
        float _7846 = ((_7739 == 0.0f) || _7836) ? 0.0f : _7843;
        precise float _7847 = _7748 * _7831;
        float _7850 = ((_7748 == 0.0f) || _7836) ? 0.0f : _7847;
        precise float _7851 = _7833 * _7706;
        float _7854 = _7851;
        float _7855 = mad(_7850, _7854, _559);
        uint _7856 = asuint(_7855);
        float _7857 = mad(_7846, _7854, _555);
        uint _7858 = asuint(_7857);
        float _7859 = mad(_7842, _7854, _557);
        uint _7860 = asuint(_7859);
        float _7861 = mad(_7838, _7854, _583);
        uint _7862 = asuint(_7861);
        float4 _7871 = heap_Texture2D_float4(_7116).Sample(heap_sampler(_7119), float2(asfloat(_7104 ? _7862 : _7860), asfloat(_7104 ? _7858 : _7856)));
        float _7873 = _7871.z;
        float4 _7878 = heap_Texture2D_float4(_7130).Sample(heap_sampler(_7119), float2(asfloat(_7105 ? _7862 : _7860), asfloat(_7105 ? _7858 : _7856)));
        float4 _7885 = heap_Texture2D_float4(_7141).Sample(heap_sampler(_7119), float2(asfloat(_7106 ? _7862 : _7860), asfloat(_7106 ? _7858 : _7856)));
        float4 _7892 = heap_Texture2D_float4(_7155).Sample(heap_sampler(_7119), float2(asfloat(_7107 ? _7862 : _7860), asfloat(_7107 ? _7858 : _7856)));
        precise float _7895 = _7873 * _7630;
        precise float _7900 = 0.699999988079071044921875f * _7771;
        float _7902 = _7900;
        precise float _7904 = _7902 * _7838;
        bool _7905 = _7902 == 0.0f;
        precise float _7909 = _7902 * _7846;
        precise float _7913 = _7902 * _7842;
        precise float _7917 = _7902 * _7850;
        precise float _7922 = 1.0f - mad(_7892.z, _7635, mad(_7885.z, _7640, mad(_7878.z, _7625, ((_7873 == 0.0f) || _7646) ? 0.0f : _7895)));
        precise float _7923 = (-0.0f) - ((_7905 || (_7850 == 0.0f)) ? 0.0f : _7917);
        precise float _7926 = (-0.0f) - ((_7905 || (_7842 == 0.0f)) ? 0.0f : _7913);
        precise float _7929 = (-0.0f) - ((_7905 || (_7846 == 0.0f)) ? 0.0f : _7909);
        precise float _7932 = (-0.0f) - ((_7905 || (_7838 == 0.0f)) ? 0.0f : _7904);
        _7935 = asuint(mad(_7932, _7922, _7861));
        _7936 = asuint(mad(_7929, _7922, _7857));
        _7937 = asuint(mad(_7926, _7922, _7859));
        _7938 = asuint(mad(_7923, _7922, _7855));
    }
    else
    {
        _7935 = _584;
        _7936 = _556;
        _7937 = _558;
        _7938 = _560;
    }
    // The steps of both coordinate pairs from pixel to pixel, for the four layers' reads below.
    const float4 road_uv = asfloat(uint4(_7935, _7936, _7937, _7938));
    const float4 road_dx = ddx_fine(road_uv), road_dy = ddy_fine(road_uv);
    uint _7946;
    uint _7947;
    if (_606 <= 1.0f)
    {
        _7946 = _652;
        _7947 = _651;
    }
    else
    {
        _7946 = asuint(mad(0.9921875f, asfloat(_652), 0.00390625f));
        _7947 = asuint(mad(0.9921875f, asfloat(_651), 0.00390625f));
    }
    uint _7953;
    uint _7954;
    if (_606 <= 0.0f)
    {
        _7953 = min((_374 >> 5u), 606782u);
        _7954 = 67u;
    }
    else
    {
        _7953 = min((_374 >> 5u), 606782u);
        _7954 = 64u;
    }
    float4 _7964 = heap_Texture2D_float4(min(_7953, 999999u)).Sample(heap_sampler(min(_7954, 2047u)), float2(asfloat(_7947), asfloat(_7946)));
    float _7966 = _7964.x;
    float _7968 = _7964.y;
    float _7970 = _7964.z;
    bool _7972 = 0.040449999272823333740234375f < COLOR.x;
    precise float _7973 = 0.054999999701976776123046875f + COLOR.x;
    float _7974 = _7972 ? _7973 : COLOR.x;
    precise float _7975 = 0.947867333889007568359375f * _7974;
    float _7980 = _7972 ? log2(_7972 ? (_7975) : COLOR.x) : COLOR.x;
    precise float _7981 = 2.400000095367431640625f * _7980;
    float _7984 = _7972 ? (_7981) : COLOR.x;
    precise float _7988 = 0.077399380505084991455078125f * _7984;
    float _7991 = (!_7972) ? (_7988) : (_7972 ? exp2(_7984) : TEXCOORD_7.z);
    bool _7992 = 0.040449999272823333740234375f < COLOR.y;
    precise float _7993 = 0.054999999701976776123046875f + COLOR.y;
    float _7994 = _7992 ? _7993 : COLOR.y;
    precise float _7995 = 0.947867333889007568359375f * _7994;
    float _8000 = _7992 ? log2(_7992 ? (_7995) : COLOR.y) : COLOR.y;
    precise float _8001 = 2.400000095367431640625f * _8000;
    float _8004 = _7992 ? (_8001) : COLOR.y;
    precise float _8008 = 0.077399380505084991455078125f * _8004;
    float _8011 = (!_7992) ? (_8008) : (_7992 ? exp2(_8004) : _7336);
    bool _8012 = 0.040449999272823333740234375f < COLOR.z;
    precise float _8013 = 0.054999999701976776123046875f + COLOR.z;
    float _8014 = _8012 ? _8013 : COLOR.z;
    precise float _8015 = 0.947867333889007568359375f * _8014;
    float _8020 = _8012 ? log2(_8012 ? (_8015) : COLOR.z) : COLOR.z;
    precise float _8021 = 2.400000095367431640625f * _8020;
    float _8024 = _8012 ? (_8021) : COLOR.z;
    precise float _8028 = 0.077399380505084991455078125f * _8024;
    float _8031 = (!_8012) ? (_8028) : (_8012 ? exp2(_8024) : _7713);
    precise float _8032 = 1.0f - _812;
    precise float _8033 = TEXCOORD_3.y * TEXCOORD_3.y;
    precise float _8034 = 1.0f - _820;
    precise float _8035 = (-10.0f) + _90;
    precise float _8036 = _7630 * _8032;
    float _8039 = _8036;
    precise float _8041 = _7625 * _808;
    precise float _8045 = _7640 * _8034;
    float _8048 = _8045;
    float _8051 = mad(TEXCOORD_3.z, TEXCOORD_3.z, mad(TEXCOORD_3.x, TEXCOORD_3.x, _8033));
    precise float _8052 = 1.0f - _808;
    precise float _8053 = 1.0f - _816;
    float _8055 = rsqrt(_8051);
    precise float _8056 = (-0.0f) - _8035;
    precise float _8057 = 0.20000000298023223876953125f * _8056;
    precise float _8060 = (_8057) + 1.0f;
    float _8061 = clamp(_8060, 0.0f, 1.0f);
    uint _8065 = min((_472 + 512u), 2147483584u) >> 2u;
    float4 _8078 = asfloat(heap_ByteAddressBuffer(_473).Load4(_8065 * 4 + 0));
    uint _8086 = min((_472 + 528u), 2147483584u) >> 2u;
    float4 _8099 = asfloat(heap_ByteAddressBuffer(_473).Load4(_8086 * 4 + 0));
    float _8100 = _8099.x;
    float _8101 = _8099.y;
    float _8102 = _8099.z;
    float _8103 = _8099.w;
    uint _8107 = min((_472 + 544u), 2147483584u) >> 2u;
    float4 _8120 = asfloat(heap_ByteAddressBuffer(_473).Load4(_8107 * 4 + 0));
    float _8121 = _8120.x;
    float _8122 = _8120.y;
    float _8123 = _8120.z;
    float _8124 = _8120.w;
    uint _8128 = min((_472 + 560u), 2147483584u) >> 2u;
    float4 _8141 = asfloat(heap_ByteAddressBuffer(_473).Load4(_8128 * 4 + 0));
    float _8142 = _8141.x;
    float _8143 = _8141.y;
    float _8144 = _8141.z;
    float _8145 = _8141.w;
    uint _8149 = min((_472 + 576u), 2147483584u) >> 2u;
    float4 _8162 = asfloat(heap_ByteAddressBuffer(_473).Load4(_8149 * 4 + 0));
    float _8163 = _8162.x;
    float _8164 = _8162.y;
    float _8165 = _8162.z;
    float _8166 = _8162.w;
    bool _8168 = 0.0f < _8039;
    precise float _8169 = _7625 * _8052;
    float _8172 = _8169;
    precise float _8174 = _7635 * _8053;
    float _8177 = _8174;
    precise float _8179 = mad(_7640, _820, mad(_7635, _816, mad(_7630, _812, _8041))) + clamp(((_7587 == 0.0f) || _7622) ? 0.0f : _7796, 0.0f, 1.0f);
    float _8180 = clamp(_8179, 0.0f, 1.0f);
    precise float _8181 = TEXCOORD_3.x * _8055;
    bool _8182 = TEXCOORD_3.x == 0.0f;
    bool _8183 = _8055 == 0.0f;
    float _8185 = (_8182 || _8183) ? 0.0f : _8181;
    precise float _8186 = TEXCOORD_3.y * _8055;
    bool _8187 = TEXCOORD_3.y == 0.0f;
    float _8189 = (_8187 || _8183) ? 0.0f : _8186;
    precise float _8190 = TEXCOORD_3.z * _8055;
    bool _8191 = TEXCOORD_3.z == 0.0f;
    float _8193 = (_8191 || _8183) ? 0.0f : _8190;
    bool _8194 = 1.0f > _8180;
    precise float _8196 = _8100 * _8061;
    bool _8198 = _8061 == 0.0f;
    precise float _8202 = _8121 * _8061;
    precise float _8207 = _8142 * _8061;
    precise float _8212 = _8163 * _8061;
    precise float _8217 = _8101 * _8061;
    float _8221 = clamp(_8217, 0.0f, 1.0f);
    uint _8222 = asuint(_8221);
    precise float _8223 = _8122 * _8061;
    float _8227 = clamp(_8223, 0.0f, 1.0f);
    uint _8228 = asuint(_8227);
    precise float _8229 = _8143 * _8061;
    float _8233 = clamp(_8229, 0.0f, 1.0f);
    uint _8234 = asuint(_8233);
    precise float _8235 = _8164 * _8061;
    float _8239 = clamp(_8235, 0.0f, 1.0f);
    uint _8240 = asuint(_8239);
    uint _9063;
    uint _9064;
    uint _9065;
    uint _9066;
    uint _9067;
    uint _9068;
    uint _9069;
    uint _9070;
    uint _9071;
    uint _9072;
    uint _9073;
    if (_8194 ? (!_8168) : true)
    {
        _9063 = 0u;
        _9064 = 0u;
        _9065 = 0u;
        _9066 = 0u;
        _9067 = 0u;
        _9068 = 0u;
        _9069 = 0u;
        _9070 = 0u;
        _9071 = 0u;
        _9072 = 0u;
        _9073 = 0u;
    }
    else
    {
        float _8257 = asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 352u), 2147483584u) >> 2u) * 4 + 0));
        float _8258 = asfloat(_7104 ? _7935 : _7937);
        float _8259 = asfloat(_7104 ? _7936 : _7938);
        float4 _8261 = heap_Texture2D_float4(_7116).SampleGrad(heap_sampler(_7119), float2(_8258, _8259), _7104 ? road_dx.xy : road_dx.zw, _7104 ? road_dy.xy : road_dy.zw);
        float _8263 = _8261.y;
        float _8265 = _8261.z;
        float _8267 = _8261.w;
        float _8274 = asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 320u), 2147483584u) >> 2u) * 4 + 0));
        float _8282 = asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 368u), 2147483584u) >> 2u) * 4 + 0));
        uint _8287 = min((_472 + 400u), 2147483584u) >> 2u;
        float3 _8295 = asfloat(uint3(_4002, heap_ByteAddressBuffer(_473).Load<uint>((_8287 + 1u) * 4 + 0), heap_ByteAddressBuffer(_473).Load<uint>((_8287 + 2u) * 4 + 0)));
        float _8296 = _8295.y;
        float _8304 = asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 496u), 2147483584u) >> 2u) * 4 + 0));
        float _8311 = asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 480u), 2147483584u) >> 2u) * 4 + 0));
        float _8319 = asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 288u), 2147483584u) >> 2u) * 4 + 0));
        float _8326 = asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 304u), 2147483584u) >> 2u) * 4 + 0));
        float _8346 = asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 96u), 2147483584u) >> 2u) * 4 + 0));
        uint _8371;
        if (_8295.z == 0.0f)
        {
            _8371 = asuint(_8282);
        }
        else
        {
            precise float _8357 = 1.0f - _8267;
            float _8363 = asfloat(((_8274 > 0.0f) && ((_8319 == 0.0f) && (_8194 && _8168))) ? asuint(_8357) : asuint(_8267));
            precise float _8364 = _8363 * _8282;
            _8371 = asuint(clamp(((_8363 == 0.0f) || (_8282 == 0.0f)) ? 0.0f : _8364, 0.0f, 1.0f));
        }
        precise float _8372 = _8267 * _8274;
        bool _8373 = _8267 == 0.0f;
        precise float _8382 = _8257 * _7991;
        bool _8383 = _8257 == 0.0f;
        bool _8384 = _7991 == 0.0f;
        float _8386 = (_8383 || _8384) ? 0.0f : _8382;
        precise float _8387 = _8257 * _8011;
        bool _8388 = _8011 == 0.0f;
        float _8390 = (_8383 || _8388) ? 0.0f : _8387;
        bool _8391 = _8194 && _8168;
        precise float _8394 = _8257 * _8031;
        bool _8395 = _8031 == 0.0f;
        float _8397 = (_8383 || _8395) ? 0.0f : _8394;
        uint _8401 = min((_472 + 384u), 2147483584u) >> 2u;
        float2 _8408 = asfloat(heap_ByteAddressBuffer(_473).Load2(_8401 * 4 + 0));
        float _8409 = _8408.x;
        float _8410 = _8408.y;
        uint _8416 = min(75u, 2047u);
        float4 _8420 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_305 < _174) ? _272 : _305), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_8416), float2(_8258, _8259), _7104 ? road_dx.xy : road_dx.zw, _7104 ? road_dy.xy : road_dy.zw);
        float _8422 = _8420.x;
        float _8424 = _8420.y;
        float _8426 = _8420.z;
        uint _8532;
        uint _8533;
        uint _8534;
        if ((_8410 < 0.0f) || (_8410 > 0.0f))
        {
            precise float _8495 = 0.7153999805450439453125f * _8424;
            bool _8496 = _8424 == 0.0f;
            precise float _8498 = _8422 * _7991;
            precise float _8503 = _8424 * _8011;
            precise float _8507 = _8426 * _8031;
            float _8513 = mad(0.07209999859333038330078125f, _8426, mad(0.2125000059604644775390625f, _8422, _8495));
            precise float _8514 = (-0.0f) - _8422;
            precise float _8516 = (-0.0f) - _8386;
            precise float _8518 = (-0.0f) - _8424;
            precise float _8520 = (-0.0f) - _8390;
            precise float _8522 = (-0.0f) - _8426;
            precise float _8524 = (-0.0f) - _8397;
            _8532 = asuint(mad(mad(_8516, _8513, clamp(((_8422 == 0.0f) || _8384) ? 0.0f : _8498, 0.0f, 1.0f)), COLOR_2.z, mad(_8386, _8513, _8514)));
            _8533 = asuint(mad(mad(_8520, _8513, clamp((_8496 || _8388) ? 0.0f : _8503, 0.0f, 1.0f)), COLOR_2.z, mad(_8390, _8513, _8518)));
            _8534 = asuint(mad(mad(_8524, _8513, clamp(((_8426 == 0.0f) || _8395) ? 0.0f : _8507, 0.0f, 1.0f)), COLOR_2.z, mad(_8397, _8513, _8522)));
        }
        else
        {
            uint _8483;
            uint _8484;
            uint _8485;
            if (asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 336u), 2147483584u) >> 2u) * 4 + 0)) == 1.0f)
            {
                precise float _8462 = _8386 * _8422;
                precise float _8469 = _8390 * _8424;
                precise float _8476 = _8397 * _8426;
                _8483 = asuint(clamp(((_8386 == 0.0f) || (_8422 == 0.0f)) ? 0.0f : _8462, 0.0f, 1.0f));
                _8484 = asuint(clamp(((_8397 == 0.0f) || (_8426 == 0.0f)) ? 0.0f : _8476, 0.0f, 1.0f));
                _8485 = asuint(clamp(((_8390 == 0.0f) || (_8424 == 0.0f)) ? 0.0f : _8469, 0.0f, 1.0f));
            }
            else
            {
                precise float _8441 = 0.7153999805450439453125f * _8424;
                float _8445 = mad(0.07209999859333038330078125f, _8426, mad(0.2125000059604644775390625f, _8422, _8441));
                precise float _8446 = _8386 * _8445;
                bool _8448 = _8445 == 0.0f;
                precise float _8452 = _8390 * _8445;
                precise float _8457 = _8397 * _8445;
                _8483 = asuint(((_8386 == 0.0f) || _8448) ? 0.0f : _8446);
                _8484 = asuint(((_8397 == 0.0f) || _8448) ? 0.0f : _8457);
                _8485 = asuint(((_8390 == 0.0f) || _8448) ? 0.0f : _8452);
            }
            precise float _8487 = asfloat(_8483) - _8422;
            precise float _8490 = asfloat(_8485) - _8424;
            precise float _8493 = asfloat(_8484) - _8426;
            _8532 = asuint(_8487);
            _8533 = asuint(_8490);
            _8534 = asuint(_8493);
        }
        float _8536 = asfloat(_8371);
        precise float _8537 = asfloat(_8532) * _8536;
        precise float _8538 = _8537 + _8422;
        precise float _8541 = asfloat(_8533) * _8536;
        precise float _8542 = _8541 + _8424;
        precise float _8545 = asfloat(_8534) * _8536;
        precise float _8546 = _8545 + _8426;
        bool _8549 = ((_8409 < 0.0f) || (_8409 > 0.0f)) && _8391;
        uint _8550 = _8549 ? asuint(_8538) : asuint(_8422);
        uint _8551 = _8549 ? asuint(_8542) : asuint(_8424);
        uint _8552 = _8549 ? asuint(_8546) : asuint(_8426);
        precise float _8553 = _8326 * _7966;
        bool _8554 = _8326 == 0.0f;
        float _8557 = _8553;
        precise float _8558 = _8326 * _7968;
        float _8561 = _8558;
        precise float _8562 = _8326 * _7970;
        float _8565 = _8562;
        uint _8614;
        uint _8615;
        uint _8616;
        if (_8319 == 1.0f)
        {
            float _8590 = asfloat(_8550);
            precise float _8591 = _8557 * _8590;
            float _8598 = asfloat(_8551);
            precise float _8599 = _8561 * _8598;
            float _8606 = asfloat(_8552);
            precise float _8607 = _8565 * _8606;
            _8614 = asuint(clamp(((_8565 == 0.0f) || (_8606 == 0.0f)) ? 0.0f : _8607, 0.0f, 1.0f));
            _8615 = asuint(clamp(((_8561 == 0.0f) || (_8598 == 0.0f)) ? 0.0f : _8599, 0.0f, 1.0f));
            _8616 = asuint(clamp(((_8557 == 0.0f) || (_8590 == 0.0f)) ? 0.0f : _8591, 0.0f, 1.0f));
        }
        else
        {
            float _8566 = asfloat(_8551);
            precise float _8567 = 0.7153999805450439453125f * _8566;
            float _8573 = mad(0.07209999859333038330078125f, asfloat(_8552), mad(0.2125000059604644775390625f, asfloat(_8550), _8567));
            precise float _8574 = _8557 * _8573;
            bool _8576 = _8573 == 0.0f;
            precise float _8580 = _8561 * _8573;
            precise float _8585 = _8565 * _8573;
            _8614 = asuint(((_8565 == 0.0f) || _8576) ? 0.0f : _8585);
            _8615 = asuint(((_8561 == 0.0f) || _8576) ? 0.0f : _8580);
            _8616 = asuint(((_8557 == 0.0f) || _8576) ? 0.0f : _8574);
        }
        float _8618 = asfloat(_8550);
        precise float _8619 = asfloat(_8616) - _8618;
        float _8621 = asfloat(_8551);
        precise float _8622 = asfloat(_8615) - _8621;
        float _8624 = asfloat(_8552);
        precise float _8625 = asfloat(_8614) - _8624;
        precise float _8626 = _8221 + clamp(_8196, 0.0f, 1.0f);
        float _8627 = asfloat((((_8296 < 0.0f) || (_8296 > 0.0f)) && _8391) ? asuint(clamp((_8373 || (_8274 == 0.0f)) ? 0.0f : _8372, 0.0f, 1.0f)) : asuint(_8274));
        float _8628 = mad(_8619, _8627, _8618);
        float _8629 = mad(_8622, _8627, _8621);
        float _8630 = mad(_8625, _8627, _8624);
        bool _8631 = 0.0f < _8626;
        precise float _8632 = _8538 - _8628;
        precise float _8633 = _8542 - _8629;
        precise float _8634 = _8546 - _8630;
        float _8635 = mad(_8632, COLOR.w, _8628);
        float _8637 = mad(_8633, COLOR.w, _8629);
        float _8639 = mad(_8634, COLOR.w, _8630);
        uint _8825;
        uint _8826;
        uint _8827;
        uint _8828;
        uint _8829;
        uint _8830;
        uint _8831;
        uint _8832;
        if (_8631)
        {
            uint _8649 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _8651 = (_8649 >> 31u) != 0u;
            uint _8654 = min((_8651 ? 606783u : _8649), 999999u);
            uint _8664 = _8651 ? (_8649 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_8649, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            float _8669 = asfloat(heap_ByteAddressBuffer(_8654).Load<uint>((min(_8664, 2147483584u) >> 2u) * 4 + 0));
            uint _8670 = 4u + _8664;
            float _8677 = asfloat(heap_ByteAddressBuffer(_8654).Load<uint>((min(((_8670 < _8664) ? 4u : _8670), 2147483584u) >> 2u) * 4 + 0));
            uint _8678 = 8u + _8664;
            float _8685 = asfloat(heap_ByteAddressBuffer(_8654).Load<uint>((min(((_8678 < _8664) ? 8u : _8678), 2147483584u) >> 2u) * 4 + 0));
            precise float _8686 = _8669 * _8669;
            precise float _8687 = _8103 * _8259;
            float _8691 = ((_8103 == 0.0f) || (_8259 == 0.0f)) ? 0.0f : _8687;
            precise float _8692 = _8102 * _8258;
            float _8696 = ((_8102 == 0.0f) || (_8258 == 0.0f)) ? 0.0f : _8692;
            float _8699 = sqrt(mad(_8685, _8685, mad(_8677, _8677, _8686)));
            precise float _8700 = _8696 * _8699;
            bool _8702 = _8699 == 0.0f;
            precise float _8705 = _8691 * _8699;
            float4 _8715 = heap_Texture2DArray_float4(min(min((_364 >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_8416), float3(((_8696 == 0.0f) || _8702) ? 0.0f : _8700, ((_8691 == 0.0f) || _8702) ? 0.0f : _8705, round(_8078.x)), (_7104 ? road_dx.xy : road_dx.zw) * float2(_8102, _8103) * _8699, (_7104 ? road_dy.xy : road_dy.zw) * float2(_8102, _8103) * _8699);
            uint _8727 = asuint(asfloat(table_lists.Load<uint>((min(((_458 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _8729 = (_8727 >> 31u) != 0u;
            uint _8732 = _8729 ? (_8727 << 4u) : 0u;
            uint _8733 = min((_8729 ? 606783u : _8727), 999999u);
            uint _8736 = min(_8732, 2147483584u) >> 2u;
            float3 _8746 = asfloat(heap_ByteAddressBuffer(_8733).Load3(_8736 * 4 + 0));
            float _8765 = (((1065353216u | _8222) & 2147483647u) == 0u) ? asfloat(1065353216u & _8222) : max(1.0f, _8221);
            precise float _8766 = _8765 * _8039;
            float _8770 = _8766;
            precise float _8771 = (-0.5f) + _8715.z;
            float _8772 = mad(_8715.y, 2.0f, -1.0f);
            float _8773 = mad(_8715.x, 2.0f, -1.0f);
            float _8774 = mad(_8771, _8039, 0.5f);
            uint _8775 = asuint(_8774);
            precise float _8776 = _8770 * _8772;
            bool _8777 = _8770 == 0.0f;
            float _8786 = clamp(((_8775 & 2147483647u) == 0u) ? _8774 : max(_8774, _8774), 0.0f, 1.0f);
            precise float _8787 = _8774 * (-2.0f);
            precise float _8788 = _8787 + 1.0f;
            float _8791 = clamp(mad(_8774, 2.0f, -1.0f), 0.0f, 1.0f);
            precise float _8794 = 0.5f * _8791;
            precise float _8798 = _8770 * _8773;
            float _8803 = mad(mad(_8786, 2.0f, -1.0f), _8746.x, 1.0f);
            precise float _8809 = _8803 * _8639;
            bool _8810 = _8803 == 0.0f;
            precise float _8815 = _8803 * _8637;
            precise float _8820 = _8803 * _8635;
            _8825 = asuint(clamp(mad(_8794, _8746.z, mad(_8746.y, clamp(_8788, 0.0f, 1.0f), _8263)), 0.0f, 1.0f));
            _8826 = asuint((_8810 || (_8639 == 0.0f)) ? 0.0f : _8809);
            _8827 = asuint((_8810 || (_8637 == 0.0f)) ? 0.0f : _8815);
            _8828 = asuint((_8810 || (_8635 == 0.0f)) ? 0.0f : _8820);
            _8829 = _8775;
            _8830 = asuint(mad(mad(_8786, -2.0f, 1.0f), asfloat(uint2(_4002, heap_ByteAddressBuffer(_8733).Load<uint>(((min((_8732 + 16u), 2147483584u) >> 2u) + 1u) * 4 + 0))).y, _8311));
            _8831 = asuint((_8777 || (_8772 == 0.0f)) ? 0.0f : _8776);
            _8832 = asuint((_8777 || (_8773 == 0.0f)) ? 0.0f : _8798);
        }
        else
        {
            _8825 = asuint(_8263);
            _8826 = asuint(_8639);
            _8827 = asuint(_8637);
            _8828 = asuint(_8635);
            _8829 = 0u;
            _8830 = asuint(_8311);
            _8831 = 0u;
            _8832 = 0u;
        }
        float _8833 = asfloat(_8831);
        precise float _8834 = (-0.0f) - _8833;
        float _8836 = asfloat(_8832);
        precise float _8837 = (-0.0f) - _8836;
        float _8838 = mad(_8837, _8836, mad(_8834, _8833, 1.0f));
        uint _8839 = asuint(_8838);
        float4 _8854 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_346 < _174) ? _314 : _346), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_8416), float2(_8258, _8259), _7104 ? road_dx.xy : road_dx.zw, _7104 ? road_dy.xy : road_dy.zw);
        precise float _8858 = (-1.0f) + sqrt((((953267991u | _8839) & 2147483647u) == 0u) ? asfloat(953267991u & _8839) : max(9.9999997473787516355514526367188e-05f, _8838));
        float _8859 = mad(_8858, _8221, 1.0f);
        float _8860 = mad(_8854.y, 2.0f, -1.0f);
        float _8861 = mad(_8854.x, 2.0f, -1.0f);
        precise float _8862 = _8346 * _8860;
        bool _8863 = _8346 == 0.0f;
        float _8866 = (_8863 || (_8860 == 0.0f)) ? 0.0f : _8862;
        precise float _8867 = _8346 * _8861;
        float _8870 = (_8863 || (_8861 == 0.0f)) ? 0.0f : _8867;
        precise float _8871 = (-0.0f) - _8866;
        float _8873 = mad(_8833, _8221, _8866);
        precise float _8874 = (-0.0f) - _8870;
        float _8875 = mad(_8874, _8870, mad(_8871, _8866, 1.0f));
        uint _8876 = asuint(_8875);
        float _8877 = mad(_8836, _8221, _8870);
        precise float _8878 = _8873 * _8873;
        float _8887 = sqrt((((953267991u | _8876) & 2147483647u) == 0u) ? asfloat(953267991u & _8876) : max(9.9999997473787516355514526367188e-05f, _8875));
        precise float _8888 = _8859 * _8887;
        float _8892 = ((_8859 == 0.0f) || (_8887 == 0.0f)) ? 0.0f : _8888;
        float _8894 = rsqrt(mad(_8892, _8892, mad(_8877, _8877, _8878)));
        precise float _8895 = _8894 * _8873;
        bool _8896 = _8894 == 0.0f;
        float _8899 = (_8896 || (_8873 == 0.0f)) ? 0.0f : _8895;
        precise float _8900 = _8894 * _8877;
        float _8903 = (_8896 || (_8877 == 0.0f)) ? 0.0f : _8900;
        float _8904 = asfloat(_7104 ? _7694 : _7754);
        precise float _8905 = _8899 * _8904;
        bool _8906 = _8899 == 0.0f;
        float _8910 = asfloat(_7104 ? _7719 : _7785);
        precise float _8911 = _8899 * _8910;
        precise float _8915 = _8892 * _8894;
        float _8918 = ((_8892 == 0.0f) || _8896) ? 0.0f : _8915;
        float _8921 = asfloat(_7104 ? _7701 : _7780);
        precise float _8922 = _8899 * _8921;
        precise float _8928 = asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 416u), 2147483584u) >> 2u) * 4 + 0)) + 1.0f;
        float _8929 = mad(_8918, _7608, mad(_8903, asfloat(_7104 ? _7730 : _7342), (_8906 || (_8904 == 0.0f)) ? 0.0f : _8905));
        float _8932 = mad(_8918, _7618, mad(_8903, asfloat(_7104 ? _7735 : _7759), (_8906 || (_8910 == 0.0f)) ? 0.0f : _8911));
        float _8933 = asfloat(_8825);
        precise float _8934 = (-0.0f) - _8933;
        float _8935 = mad(_8933, _8928, _8934);
        precise float _8936 = (-0.0f) - _8189;
        precise float _8937 = _8936 * _8929;
        bool _8939 = _8929 == 0.0f;
        float _8942 = mad(_8918, _7602, mad(_8903, asfloat(_7104 ? _7725 : _7790), (_8906 || (_8921 == 0.0f)) ? 0.0f : _8922));
        precise float _8943 = (-0.0f) - _8185;
        precise float _8945 = (-0.0f) - _8193;
        precise float _8947 = 1.0f - mad(_8945, _8942, mad(_8943, _8932, ((_8936 == 0.0f) || _8939) ? 0.0f : _8937));
        float _8948 = clamp(_8947, 0.0f, 1.0f);
        precise float _8949 = _8948 * _8948;
        precise float _8950 = _8949 * _8949;
        precise float _8951 = _8949 * _8935;
        precise float _8956 = _8950 * _8950;
        float _8957 = mad(_8956, ((_8949 == 0.0f) || (_8935 == 0.0f)) ? 0.0f : _8951, _8933);
        uint _9000;
        if (_8631)
        {
            precise float _8958 = _8265 + _8265;
            precise float _8960 = 1.0f - _8265;
            precise float _8961 = _8960 * 2.0f;
            float _8962 = asfloat(_8829);
            precise float _8963 = 1.0f - _8962;
            precise float _8964 = (-0.0f) - _8958;
            precise float _8968 = (-0.0f) - _8961;
            precise float _8970 = (-0.0f) - _8265;
            uint _8981 = asuint(asfloat(table_lists.Load<uint>((min(((_458 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _8983 = (_8981 >> 31u) != 0u;
            uint _8987 = min((_8983 ? 606783u : _8981), 999999u);
            _9000 = asuint(mad(asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_8987).Load<uint>(((min(((_8983 ? (_8981 << 4u) : 0u) + 16u), 2147483584u) >> 2u) + 2u) * 4 + 0))).z, mad(mad(_8968, _8963, mad(_8964, _8962, 1.0f)), asfloat(((0.5f > _8265) && _8391) ? 0u : 1065353216u), mad(_8958, _8962, _8970)), _8265));
        }
        else
        {
            _9000 = asuint(_8265);
        }
        precise float _9002 = (-0.4941176474094390869140625f) + asfloat(_9000);
        precise float _9003 = 0.4941176474094390869140625f + asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 176u), 2147483584u) >> 2u) * 4 + 0));
        precise float _9004 = _8932 * _8039;
        bool _9006 = _8039 == 0.0f;
        precise float _9010 = _8929 * _8039;
        float _9014 = asfloat(_8828);
        precise float _9015 = _9014 * _8039;
        float _9020 = asfloat(_8827);
        precise float _9021 = _9020 * _8039;
        float _9026 = mad(asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 160u), 2147483584u) >> 2u) * 4 + 0)), _9002, _9003);
        precise float _9027 = _8942 * _8039;
        precise float _9032 = _8267 * _8039;
        float _9036 = asfloat(_8826);
        precise float _9037 = _9036 * _8039;
        precise float _9042 = _8957 * _8039;
        precise float _9047 = _9026 * _8039;
        float _9052 = asfloat(_8830);
        precise float _9053 = _9052 * _8039;
        precise float _9058 = _8304 * _8039;
        _9063 = asuint(((_9014 == 0.0f) || _9006) ? 0.0f : _9015);
        _9064 = asuint(((_9036 == 0.0f) || _9006) ? 0.0f : _9037);
        _9065 = asuint(((_9020 == 0.0f) || _9006) ? 0.0f : _9021);
        _9066 = asuint(((_8957 == 0.0f) || _9006) ? 0.0f : _9042);
        _9067 = asuint(_9058);
        _9068 = asuint((_8373 || _9006) ? 0.0f : _9032);
        _9069 = asuint(_9053);
        _9070 = asuint(((_9026 == 0.0f) || _9006) ? 0.0f : _9047);
        _9071 = asuint(((_8942 == 0.0f) || _9006) ? 0.0f : _9027);
        _9072 = asuint(((_8932 == 0.0f) || _9006) ? 0.0f : _9004);
        _9073 = asuint((_8939 || _9006) ? 0.0f : _9010);
    }
    bool _9074 = 0.0f < _8172;
    bool _9076 = !_8194;
    uint _9905;
    uint _9906;
    uint _9907;
    uint _9908;
    uint _9909;
    uint _9910;
    uint _9911;
    uint _9912;
    uint _9913;
    uint _9914;
    uint _9915;
    if (_9074 ? _9076 : true)
    {
        _9905 = _9063;
        _9906 = _9064;
        _9907 = _9065;
        _9908 = _9066;
        _9909 = _9067;
        _9910 = _9068;
        _9911 = _9069;
        _9912 = _9070;
        _9913 = _9071;
        _9914 = _9072;
        _9915 = _9073;
    }
    else
    {
        float2 _9093 = asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 352u), 2147483584u) >> 2u) + 1u) * 4 + 0)));
        float _9094 = _9093.y;
        float _9095 = asfloat(_7105 ? _7935 : _7937);
        float _9096 = asfloat(_7105 ? _7936 : _7938);
        float4 _9098 = heap_Texture2D_float4(_7130).SampleGrad(heap_sampler(_7119), float2(_9095, _9096), _7105 ? road_dx.xy : road_dx.zw, _7105 ? road_dy.xy : road_dy.zw);
        float _9100 = _9098.y;
        float _9102 = _9098.z;
        float _9104 = _9098.w;
        float2 _9113 = asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 320u), 2147483584u) >> 2u) + 1u) * 4 + 0)));
        float _9114 = _9113.y;
        float2 _9123 = asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 368u), 2147483584u) >> 2u) + 1u) * 4 + 0)));
        float _9124 = _9123.y;
        uint _9128 = min((_472 + 400u), 2147483584u) >> 2u;
        float3 _9136 = asfloat(uint3(_4002, heap_ByteAddressBuffer(_473).Load<uint>((_9128 + 1u) * 4 + 0), heap_ByteAddressBuffer(_473).Load<uint>((_9128 + 2u) * 4 + 0)));
        float _9137 = _9136.y;
        float2 _9155 = asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 480u), 2147483584u) >> 2u) + 1u) * 4 + 0)));
        float _9156 = _9155.y;
        float2 _9165 = asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 288u), 2147483584u) >> 2u) + 1u) * 4 + 0)));
        float _9166 = _9165.y;
        float2 _9174 = asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 304u), 2147483584u) >> 2u) + 1u) * 4 + 0)));
        float _9175 = _9174.y;
        float2 _9201 = asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 96u), 2147483584u) >> 2u) + 1u) * 4 + 0)));
        float _9202 = _9201.y;
        uint _9229;
        if (_9136.z == 0.0f)
        {
            _9229 = asuint(_9124);
        }
        else
        {
            precise float _9215 = 1.0f - _9104;
            float _9221 = asfloat(((_9114 > 0.0f) && ((_9166 == 0.0f) && (_9074 && _8194))) ? asuint(_9215) : asuint(_9104));
            precise float _9222 = _9221 * _9124;
            _9229 = asuint(clamp(((_9221 == 0.0f) || (_9124 == 0.0f)) ? 0.0f : _9222, 0.0f, 1.0f));
        }
        precise float _9230 = _9104 * _9114;
        precise float _9240 = _9094 * _7991;
        bool _9241 = _9094 == 0.0f;
        bool _9242 = _7991 == 0.0f;
        float _9244 = (_9241 || _9242) ? 0.0f : _9240;
        precise float _9245 = _9094 * _8011;
        bool _9246 = _8011 == 0.0f;
        float _9248 = (_9241 || _9246) ? 0.0f : _9245;
        bool _9249 = _9074 && _8194;
        precise float _9252 = _9094 * _8031;
        bool _9253 = _8031 == 0.0f;
        float _9255 = (_9241 || _9253) ? 0.0f : _9252;
        uint _9258 = min((_472 + 384u), 2147483584u) >> 2u;
        float2 _9265 = asfloat(heap_ByteAddressBuffer(_473).Load2(_9258 * 4 + 0));
        float _9266 = _9265.x;
        float _9267 = _9265.y;
        uint _9273 = min(75u, 2047u);
        float4 _9277 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_241 < _174) ? _228 : _241), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_9273), float2(_9095, _9096), _7105 ? road_dx.xy : road_dx.zw, _7105 ? road_dy.xy : road_dy.zw);
        float _9279 = _9277.x;
        float _9281 = _9277.y;
        float _9283 = _9277.z;
        uint _9392;
        uint _9393;
        uint _9394;
        if ((_9267 < 0.0f) || (_9267 > 0.0f))
        {
            precise float _9355 = 0.7153999805450439453125f * _9281;
            bool _9356 = _9281 == 0.0f;
            precise float _9358 = _9279 * _7991;
            precise float _9363 = _9281 * _8011;
            precise float _9367 = _9283 * _8031;
            float _9373 = mad(0.07209999859333038330078125f, _9283, mad(0.2125000059604644775390625f, _9279, _9355));
            precise float _9374 = (-0.0f) - _9279;
            precise float _9376 = (-0.0f) - _9244;
            precise float _9378 = (-0.0f) - _9281;
            precise float _9380 = (-0.0f) - _9248;
            precise float _9382 = (-0.0f) - _9283;
            precise float _9384 = (-0.0f) - _9255;
            _9392 = asuint(mad(mad(_9376, _9373, clamp(((_9279 == 0.0f) || _9242) ? 0.0f : _9358, 0.0f, 1.0f)), COLOR_2.z, mad(_9244, _9373, _9374)));
            _9393 = asuint(mad(mad(_9380, _9373, clamp((_9356 || _9246) ? 0.0f : _9363, 0.0f, 1.0f)), COLOR_2.z, mad(_9248, _9373, _9378)));
            _9394 = asuint(mad(mad(_9384, _9373, clamp(((_9283 == 0.0f) || _9253) ? 0.0f : _9367, 0.0f, 1.0f)), COLOR_2.z, mad(_9255, _9373, _9382)));
        }
        else
        {
            uint _9343;
            uint _9344;
            uint _9345;
            if (asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 336u), 2147483584u) >> 2u) + 1u) * 4 + 0))).y == 1.0f)
            {
                precise float _9322 = _9244 * _9279;
                precise float _9329 = _9248 * _9281;
                precise float _9336 = _9255 * _9283;
                _9343 = asuint(clamp(((_9244 == 0.0f) || (_9279 == 0.0f)) ? 0.0f : _9322, 0.0f, 1.0f));
                _9344 = asuint(clamp(((_9255 == 0.0f) || (_9283 == 0.0f)) ? 0.0f : _9336, 0.0f, 1.0f));
                _9345 = asuint(clamp(((_9248 == 0.0f) || (_9281 == 0.0f)) ? 0.0f : _9329, 0.0f, 1.0f));
            }
            else
            {
                precise float _9301 = 0.7153999805450439453125f * _9281;
                float _9305 = mad(0.07209999859333038330078125f, _9283, mad(0.2125000059604644775390625f, _9279, _9301));
                precise float _9306 = _9244 * _9305;
                bool _9308 = _9305 == 0.0f;
                precise float _9312 = _9248 * _9305;
                precise float _9317 = _9255 * _9305;
                _9343 = asuint(((_9244 == 0.0f) || _9308) ? 0.0f : _9306);
                _9344 = asuint(((_9255 == 0.0f) || _9308) ? 0.0f : _9317);
                _9345 = asuint(((_9248 == 0.0f) || _9308) ? 0.0f : _9312);
            }
            precise float _9347 = asfloat(_9343) - _9279;
            precise float _9350 = asfloat(_9345) - _9281;
            precise float _9353 = asfloat(_9344) - _9283;
            _9392 = asuint(_9347);
            _9393 = asuint(_9350);
            _9394 = asuint(_9353);
        }
        float _9396 = asfloat(_9229);
        precise float _9397 = asfloat(_9392) * _9396;
        precise float _9398 = _9397 + _9279;
        precise float _9401 = asfloat(_9393) * _9396;
        precise float _9402 = _9401 + _9281;
        precise float _9405 = asfloat(_9394) * _9396;
        precise float _9406 = _9405 + _9283;
        bool _9409 = ((_9266 < 0.0f) || (_9266 > 0.0f)) && _9249;
        uint _9410 = _9409 ? asuint(_9398) : asuint(_9279);
        uint _9411 = _9409 ? asuint(_9402) : asuint(_9281);
        uint _9412 = _9409 ? asuint(_9406) : asuint(_9283);
        precise float _9413 = _9175 * _7966;
        bool _9414 = _9175 == 0.0f;
        float _9417 = _9413;
        precise float _9418 = _9175 * _7968;
        float _9421 = _9418;
        precise float _9422 = _9175 * _7970;
        float _9425 = _9422;
        uint _9474;
        uint _9475;
        uint _9476;
        if (_9166 == 1.0f)
        {
            float _9450 = asfloat(_9410);
            precise float _9451 = _9417 * _9450;
            float _9458 = asfloat(_9411);
            precise float _9459 = _9421 * _9458;
            float _9466 = asfloat(_9412);
            precise float _9467 = _9425 * _9466;
            _9474 = asuint(clamp(((_9425 == 0.0f) || (_9466 == 0.0f)) ? 0.0f : _9467, 0.0f, 1.0f));
            _9475 = asuint(clamp(((_9421 == 0.0f) || (_9458 == 0.0f)) ? 0.0f : _9459, 0.0f, 1.0f));
            _9476 = asuint(clamp(((_9417 == 0.0f) || (_9450 == 0.0f)) ? 0.0f : _9451, 0.0f, 1.0f));
        }
        else
        {
            float _9426 = asfloat(_9411);
            precise float _9427 = 0.7153999805450439453125f * _9426;
            float _9433 = mad(0.07209999859333038330078125f, asfloat(_9412), mad(0.2125000059604644775390625f, asfloat(_9410), _9427));
            precise float _9434 = _9417 * _9433;
            bool _9436 = _9433 == 0.0f;
            precise float _9440 = _9421 * _9433;
            precise float _9445 = _9425 * _9433;
            _9474 = asuint(((_9425 == 0.0f) || _9436) ? 0.0f : _9445);
            _9475 = asuint(((_9421 == 0.0f) || _9436) ? 0.0f : _9440);
            _9476 = asuint(((_9417 == 0.0f) || _9436) ? 0.0f : _9434);
        }
        float _9478 = asfloat(_9410);
        precise float _9479 = asfloat(_9476) - _9478;
        float _9481 = asfloat(_9411);
        precise float _9482 = asfloat(_9475) - _9481;
        float _9484 = asfloat(_9412);
        precise float _9485 = asfloat(_9474) - _9484;
        precise float _9486 = _8227 + clamp(_8202, 0.0f, 1.0f);
        float _9487 = asfloat((((_9137 < 0.0f) || (_9137 > 0.0f)) && _9249) ? asuint(clamp(((_9104 == 0.0f) || (_9114 == 0.0f)) ? 0.0f : _9230, 0.0f, 1.0f)) : asuint(_9114));
        float _9488 = mad(_9479, _9487, _9478);
        float _9489 = mad(_9482, _9487, _9481);
        float _9490 = mad(_9485, _9487, _9484);
        bool _9491 = 0.0f < _9486;
        precise float _9492 = _9398 - _9488;
        precise float _9493 = _9402 - _9489;
        precise float _9494 = _9406 - _9490;
        float _9495 = mad(_9492, COLOR.w, _9488);
        float _9497 = mad(_9493, COLOR.w, _9489);
        float _9499 = mad(_9494, COLOR.w, _9490);
        uint _9688;
        uint _9689;
        uint _9690;
        uint _9691;
        uint _9692;
        uint _9693;
        uint _9694;
        uint _9695;
        if (_9491)
        {
            uint _9509 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _9511 = (_9509 >> 31u) != 0u;
            uint _9514 = min((_9511 ? 606783u : _9509), 999999u);
            uint _9524 = _9511 ? (_9509 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_9509, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            float _9529 = asfloat(heap_ByteAddressBuffer(_9514).Load<uint>((min(_9524, 2147483584u) >> 2u) * 4 + 0));
            uint _9530 = 4u + _9524;
            float _9537 = asfloat(heap_ByteAddressBuffer(_9514).Load<uint>((min(((_9530 < _9524) ? 4u : _9530), 2147483584u) >> 2u) * 4 + 0));
            uint _9538 = 8u + _9524;
            float _9545 = asfloat(heap_ByteAddressBuffer(_9514).Load<uint>((min(((_9538 < _9524) ? 8u : _9538), 2147483584u) >> 2u) * 4 + 0));
            uint _9553 = asuint(asfloat(table_lists.Load<uint>((min(((_458 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _9555 = (_9553 >> 31u) != 0u;
            uint _9558 = _9555 ? (_9553 << 4u) : 0u;
            uint _9559 = min((_9555 ? 606783u : _9553), 999999u);
            precise float _9567 = _9529 * _9529;
            precise float _9568 = _8124 * _9096;
            float _9572 = ((_8124 == 0.0f) || (_9096 == 0.0f)) ? 0.0f : _9568;
            precise float _9573 = _8123 * _9095;
            float _9577 = ((_8123 == 0.0f) || (_9095 == 0.0f)) ? 0.0f : _9573;
            float _9580 = sqrt(mad(_9545, _9545, mad(_9537, _9537, _9567)));
            precise float _9581 = _9577 * _9580;
            bool _9583 = _9580 == 0.0f;
            precise float _9586 = _9572 * _9580;
            float4 _9596 = heap_Texture2DArray_float4(min(min((_364 >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_9273), float3(((_9577 == 0.0f) || _9583) ? 0.0f : _9581, ((_9572 == 0.0f) || _9583) ? 0.0f : _9586, round(_8078.y)), (_7105 ? road_dx.xy : road_dx.zw) * float2(_8123, _8124) * _9580, (_7105 ? road_dy.xy : road_dy.zw) * float2(_8123, _8124) * _9580);
            uint _9612 = min((_9558 + 32u), 2147483584u) >> 2u;
            float2 _9619 = asfloat(heap_ByteAddressBuffer(_9559).Load2(_9612 * 4 + 0));
            precise float _9622 = (-0.5f) + _9596.z;
            float _9623 = mad(_9596.x, 2.0f, -1.0f);
            float _9624 = mad(_9596.y, 2.0f, -1.0f);
            float _9625 = mad(_9622, _8172, 0.5f);
            uint _9626 = asuint(_9625);
            float _9633 = (((1065353216u | _8228) & 2147483647u) == 0u) ? asfloat(1065353216u & _8228) : max(1.0f, _8227);
            float _9638 = clamp(((_9626 & 2147483647u) == 0u) ? _9625 : max(_9625, _9625), 0.0f, 1.0f);
            float _9640 = clamp(mad(_9625, 2.0f, -1.0f), 0.0f, 1.0f);
            precise float _9641 = _9625 * (-2.0f);
            precise float _9642 = _9641 + 1.0f;
            precise float _9644 = _9633 * _8172;
            float _9648 = _9644;
            precise float _9652 = 0.5f * _9640;
            precise float _9655 = _9648 * _9623;
            bool _9656 = _9648 == 0.0f;
            float _9661 = mad(mad(_9638, 2.0f, -1.0f), asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_9559).Load<uint>(((min((_9558 + 16u), 2147483584u) >> 2u) + 3u) * 4 + 0))).w, 1.0f);
            precise float _9662 = _9648 * _9624;
            precise float _9672 = _9661 * _9499;
            bool _9673 = _9661 == 0.0f;
            precise float _9678 = _9661 * _9497;
            precise float _9683 = _9661 * _9495;
            _9688 = asuint(clamp(mad(_9652, _9619.y, mad(_9619.x, clamp(_9642, 0.0f, 1.0f), _9100)), 0.0f, 1.0f));
            _9689 = asuint((_9673 || (_9499 == 0.0f)) ? 0.0f : _9672);
            _9690 = asuint((_9673 || (_9497 == 0.0f)) ? 0.0f : _9678);
            _9691 = asuint((_9673 || (_9495 == 0.0f)) ? 0.0f : _9683);
            _9692 = _9626;
            _9693 = asuint(mad(mad(_9638, -2.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_9559).Load<uint>((min((_9558 + 48u), 2147483584u) >> 2u) * 4 + 0)), _9156));
            _9694 = asuint((_9656 || (_9624 == 0.0f)) ? 0.0f : _9662);
            _9695 = asuint((_9656 || (_9623 == 0.0f)) ? 0.0f : _9655);
        }
        else
        {
            _9688 = asuint(_9100);
            _9689 = asuint(_9499);
            _9690 = asuint(_9497);
            _9691 = asuint(_9495);
            _9692 = 0u;
            _9693 = asuint(_9156);
            _9694 = 0u;
            _9695 = 0u;
        }
        float _9696 = asfloat(_9694);
        precise float _9697 = (-0.0f) - _9696;
        float _9699 = asfloat(_9695);
        precise float _9700 = (-0.0f) - _9699;
        float _9701 = mad(_9700, _9699, mad(_9697, _9696, 1.0f));
        uint _9702 = asuint(_9701);
        float4 _9717 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_186 < _174) ? _110 : _186), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_9273), float2(_9095, _9096), _7105 ? road_dx.xy : road_dx.zw, _7105 ? road_dy.xy : road_dy.zw);
        precise float _9721 = (-1.0f) + sqrt((((953267991u | _9702) & 2147483647u) == 0u) ? asfloat(953267991u & _9702) : max(9.9999997473787516355514526367188e-05f, _9701));
        float _9722 = mad(_9717.y, 2.0f, -1.0f);
        float _9723 = mad(_9717.x, 2.0f, -1.0f);
        precise float _9724 = _9202 * _9722;
        bool _9725 = _9202 == 0.0f;
        float _9728 = (_9725 || (_9722 == 0.0f)) ? 0.0f : _9724;
        precise float _9729 = _9202 * _9723;
        float _9732 = (_9725 || (_9723 == 0.0f)) ? 0.0f : _9729;
        precise float _9733 = (-0.0f) - _9728;
        float _9735 = mad(_9696, _8227, _9728);
        precise float _9736 = (-0.0f) - _9732;
        float _9737 = mad(_9736, _9732, mad(_9733, _9728, 1.0f));
        uint _9738 = asuint(_9737);
        float _9739 = mad(_9699, _8227, _9732);
        precise float _9740 = _9735 * _9735;
        float _9741 = mad(_9721, _8227, 1.0f);
        float _9750 = sqrt((((953267991u | _9738) & 2147483647u) == 0u) ? asfloat(953267991u & _9738) : max(9.9999997473787516355514526367188e-05f, _9737));
        precise float _9751 = _9741 * _9750;
        float _9755 = ((_9741 == 0.0f) || (_9750 == 0.0f)) ? 0.0f : _9751;
        float _9757 = rsqrt(mad(_9755, _9755, mad(_9739, _9739, _9740)));
        precise float _9758 = _9757 * _9735;
        bool _9759 = _9757 == 0.0f;
        float _9762 = (_9759 || (_9735 == 0.0f)) ? 0.0f : _9758;
        precise float _9763 = _9757 * _9739;
        float _9766 = (_9759 || (_9739 == 0.0f)) ? 0.0f : _9763;
        float _9767 = asfloat(_7105 ? _7694 : _7754);
        precise float _9768 = _9762 * _9767;
        bool _9769 = _9762 == 0.0f;
        precise float _9773 = _9755 * _9757;
        float _9776 = ((_9755 == 0.0f) || _9759) ? 0.0f : _9773;
        float _9777 = asfloat(_7105 ? _7719 : _7785);
        precise float _9778 = _9762 * _9777;
        float _9782 = asfloat(_7105 ? _7701 : _7780);
        precise float _9783 = _9762 * _9782;
        precise float _9793 = asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 416u), 2147483584u) >> 2u) + 1u) * 4 + 0))).y + 1.0f;
        float _9794 = mad(_9776, _7608, mad(_9766, asfloat(_7105 ? _7730 : _7342), (_9769 || (_9767 == 0.0f)) ? 0.0f : _9768));
        float _9795 = mad(_9776, _7618, mad(_9766, asfloat(_7105 ? _7735 : _7759), (_9769 || (_9777 == 0.0f)) ? 0.0f : _9778));
        float _9796 = mad(_9776, _7602, mad(_9766, asfloat(_7105 ? _7725 : _7790), (_9769 || (_9782 == 0.0f)) ? 0.0f : _9783));
        float _9797 = asfloat(_9688);
        precise float _9798 = (-0.0f) - _9797;
        float _9799 = mad(_9797, _9793, _9798);
        precise float _9800 = (-0.0f) - _8189;
        precise float _9801 = _9800 * _9794;
        precise float _9806 = (-0.0f) - _8185;
        precise float _9808 = (-0.0f) - _8193;
        precise float _9810 = 1.0f - mad(_9808, _9796, mad(_9806, _9795, ((_9800 == 0.0f) || (_9794 == 0.0f)) ? 0.0f : _9801));
        float _9811 = clamp(_9810, 0.0f, 1.0f);
        precise float _9812 = _9811 * _9811;
        precise float _9813 = _9812 * _9812;
        precise float _9814 = _9812 * _9799;
        precise float _9819 = _9813 * _9813;
        uint _9863;
        if (_9491)
        {
            precise float _9821 = _9102 + _9102;
            precise float _9823 = 1.0f - _9102;
            precise float _9824 = _9823 * 2.0f;
            float _9825 = asfloat(_9692);
            precise float _9826 = 1.0f - _9825;
            precise float _9827 = (-0.0f) - _9821;
            precise float _9831 = (-0.0f) - _9102;
            precise float _9833 = (-0.0f) - _9824;
            uint _9844 = asuint(asfloat(table_lists.Load<uint>((min(((_458 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _9846 = (_9844 >> 31u) != 0u;
            uint _9850 = min((_9846 ? 606783u : _9844), 999999u);
            _9863 = asuint(mad(asfloat(uint2(_4002, heap_ByteAddressBuffer(_9850).Load<uint>(((min(((_9846 ? (_9844 << 4u) : 0u) + 48u), 2147483584u) >> 2u) + 1u) * 4 + 0))).y, mad(mad(_9833, _9826, mad(_9827, _9825, 1.0f)), asfloat(((0.5f > _9102) && _9249) ? 0u : 1065353216u), mad(_9821, _9825, _9831)), _9102));
        }
        else
        {
            _9863 = asuint(_9102);
        }
        precise float _9865 = (-0.4941176474094390869140625f) + asfloat(_9863);
        precise float _9866 = 0.4941176474094390869140625f + asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 176u), 2147483584u) >> 2u) + 1u) * 4 + 0))).y;
        _9905 = asuint(mad(asfloat(_9691), _8172, asfloat(_9063)));
        _9906 = asuint(mad(asfloat(_9689), _8172, asfloat(_9064)));
        _9907 = asuint(mad(asfloat(_9690), _8172, asfloat(_9065)));
        _9908 = asuint(mad(mad(_9819, ((_9812 == 0.0f) || (_9799 == 0.0f)) ? 0.0f : _9814, _9797), _8172, asfloat(_9066)));
        _9909 = asuint(mad(asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 496u), 2147483584u) >> 2u) + 1u) * 4 + 0))).y, _8172, asfloat(_9067)));
        _9910 = asuint(mad(_9104, _8172, asfloat(_9068)));
        _9911 = asuint(mad(asfloat(_9693), _8172, asfloat(_9069)));
        _9912 = asuint(mad(mad(asfloat(uint2(_4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 160u), 2147483584u) >> 2u) + 1u) * 4 + 0))).y, _9865, _9866), _8172, asfloat(_9070)));
        _9913 = asuint(mad(_9796, _8172, asfloat(_9071)));
        _9914 = asuint(mad(_9795, _8172, asfloat(_9072)));
        _9915 = asuint(mad(_9794, _8172, asfloat(_9073)));
    }
    bool _9916 = 0.0f < _8048;
    uint _10741;
    uint _10742;
    uint _10743;
    uint _10744;
    uint _10745;
    uint _10746;
    uint _10747;
    uint _10748;
    uint _10749;
    uint _10750;
    uint _10751;
    if (_9916 ? _9076 : true)
    {
        _10741 = _9905;
        _10742 = _9906;
        _10743 = _9907;
        _10744 = _9908;
        _10745 = _9909;
        _10746 = _9910;
        _10747 = _9911;
        _10748 = _9912;
        _10749 = _9913;
        _10750 = _9914;
        _10751 = _9915;
    }
    else
    {
        float3 _9934 = asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 352u), 2147483584u) >> 2u) + 2u) * 4 + 0)));
        float _9935 = _9934.z;
        float _9936 = asfloat(_7106 ? _7935 : _7937);
        float _9937 = asfloat(_7106 ? _7936 : _7938);
        float4 _9939 = heap_Texture2D_float4(_7141).SampleGrad(heap_sampler(_7119), float2(_9936, _9937), _7106 ? road_dx.xy : road_dx.zw, _7106 ? road_dy.xy : road_dy.zw);
        float _9941 = _9939.y;
        float _9943 = _9939.z;
        float _9945 = _9939.w;
        float3 _9954 = asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 320u), 2147483584u) >> 2u) + 2u) * 4 + 0)));
        float _9955 = _9954.z;
        float3 _9964 = asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 368u), 2147483584u) >> 2u) + 2u) * 4 + 0)));
        float _9965 = _9964.z;
        uint _9969 = min((_472 + 400u), 2147483584u) >> 2u;
        float3 _9977 = asfloat(uint3(_4002, heap_ByteAddressBuffer(_473).Load<uint>((_9969 + 1u) * 4 + 0), heap_ByteAddressBuffer(_473).Load<uint>((_9969 + 2u) * 4 + 0)));
        float _9978 = _9977.y;
        float3 _9996 = asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 480u), 2147483584u) >> 2u) + 2u) * 4 + 0)));
        float _9997 = _9996.z;
        float3 _10006 = asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 288u), 2147483584u) >> 2u) + 2u) * 4 + 0)));
        float _10007 = _10006.z;
        float3 _10015 = asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 304u), 2147483584u) >> 2u) + 2u) * 4 + 0)));
        float _10016 = _10015.z;
        float3 _10042 = asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 96u), 2147483584u) >> 2u) + 2u) * 4 + 0)));
        float _10043 = _10042.z;
        uint _10070;
        if (_9977.z == 0.0f)
        {
            _10070 = asuint(_9965);
        }
        else
        {
            precise float _10056 = 1.0f - _9945;
            float _10062 = asfloat(((_9955 > 0.0f) && ((_10007 == 0.0f) && (_9916 && _8194))) ? asuint(_10056) : asuint(_9945));
            precise float _10063 = _10062 * _9965;
            _10070 = asuint(clamp(((_10062 == 0.0f) || (_9965 == 0.0f)) ? 0.0f : _10063, 0.0f, 1.0f));
        }
        precise float _10074 = _9945 * _9955;
        precise float _10081 = _9935 * _7991;
        bool _10082 = _9935 == 0.0f;
        bool _10083 = _7991 == 0.0f;
        float _10085 = (_10082 || _10083) ? 0.0f : _10081;
        precise float _10086 = _9935 * _8011;
        bool _10087 = _8011 == 0.0f;
        float _10089 = (_10082 || _10087) ? 0.0f : _10086;
        bool _10090 = _9916 && _8194;
        precise float _10093 = _9935 * _8031;
        bool _10094 = _8031 == 0.0f;
        float _10096 = (_10082 || _10094) ? 0.0f : _10093;
        uint _10099 = min((_472 + 384u), 2147483584u) >> 2u;
        float2 _10106 = asfloat(heap_ByteAddressBuffer(_473).Load2(_10099 * 4 + 0));
        float _10107 = _10106.x;
        float _10108 = _10106.y;
        uint _10114 = min(75u, 2047u);
        float4 _10118 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_337 < _174) ? _294 : _337), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_10114), float2(_9936, _9937), _7106 ? road_dx.xy : road_dx.zw, _7106 ? road_dy.xy : road_dy.zw);
        float _10120 = _10118.x;
        float _10122 = _10118.y;
        float _10124 = _10118.z;
        uint _10233;
        uint _10234;
        uint _10235;
        if ((_10108 < 0.0f) || (_10108 > 0.0f))
        {
            precise float _10196 = 0.7153999805450439453125f * _10122;
            bool _10197 = _10122 == 0.0f;
            precise float _10199 = _10120 * _7991;
            precise float _10204 = _10122 * _8011;
            precise float _10208 = _10124 * _8031;
            float _10214 = mad(0.07209999859333038330078125f, _10124, mad(0.2125000059604644775390625f, _10120, _10196));
            precise float _10215 = (-0.0f) - _10120;
            precise float _10217 = (-0.0f) - _10085;
            precise float _10219 = (-0.0f) - _10122;
            precise float _10221 = (-0.0f) - _10089;
            precise float _10223 = (-0.0f) - _10124;
            precise float _10225 = (-0.0f) - _10096;
            _10233 = asuint(mad(mad(_10217, _10214, clamp(((_10120 == 0.0f) || _10083) ? 0.0f : _10199, 0.0f, 1.0f)), COLOR_2.z, mad(_10085, _10214, _10215)));
            _10234 = asuint(mad(mad(_10221, _10214, clamp((_10197 || _10087) ? 0.0f : _10204, 0.0f, 1.0f)), COLOR_2.z, mad(_10089, _10214, _10219)));
            _10235 = asuint(mad(mad(_10225, _10214, clamp(((_10124 == 0.0f) || _10094) ? 0.0f : _10208, 0.0f, 1.0f)), COLOR_2.z, mad(_10096, _10214, _10223)));
        }
        else
        {
            uint _10184;
            uint _10185;
            uint _10186;
            if (asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 336u), 2147483584u) >> 2u) + 2u) * 4 + 0))).z == 1.0f)
            {
                precise float _10163 = _10085 * _10120;
                precise float _10170 = _10089 * _10122;
                precise float _10177 = _10096 * _10124;
                _10184 = asuint(clamp(((_10085 == 0.0f) || (_10120 == 0.0f)) ? 0.0f : _10163, 0.0f, 1.0f));
                _10185 = asuint(clamp(((_10096 == 0.0f) || (_10124 == 0.0f)) ? 0.0f : _10177, 0.0f, 1.0f));
                _10186 = asuint(clamp(((_10089 == 0.0f) || (_10122 == 0.0f)) ? 0.0f : _10170, 0.0f, 1.0f));
            }
            else
            {
                precise float _10142 = 0.7153999805450439453125f * _10122;
                float _10146 = mad(0.07209999859333038330078125f, _10124, mad(0.2125000059604644775390625f, _10120, _10142));
                precise float _10147 = _10085 * _10146;
                bool _10149 = _10146 == 0.0f;
                precise float _10153 = _10089 * _10146;
                precise float _10158 = _10096 * _10146;
                _10184 = asuint(((_10085 == 0.0f) || _10149) ? 0.0f : _10147);
                _10185 = asuint(((_10096 == 0.0f) || _10149) ? 0.0f : _10158);
                _10186 = asuint(((_10089 == 0.0f) || _10149) ? 0.0f : _10153);
            }
            precise float _10188 = asfloat(_10184) - _10120;
            precise float _10191 = asfloat(_10186) - _10122;
            precise float _10194 = asfloat(_10185) - _10124;
            _10233 = asuint(_10188);
            _10234 = asuint(_10191);
            _10235 = asuint(_10194);
        }
        float _10237 = asfloat(_10070);
        precise float _10238 = asfloat(_10233) * _10237;
        precise float _10239 = _10238 + _10120;
        precise float _10242 = asfloat(_10234) * _10237;
        precise float _10243 = _10242 + _10122;
        precise float _10246 = asfloat(_10235) * _10237;
        precise float _10247 = _10246 + _10124;
        bool _10250 = ((_10107 < 0.0f) || (_10107 > 0.0f)) && _10090;
        uint _10251 = _10250 ? asuint(_10239) : asuint(_10120);
        uint _10252 = _10250 ? asuint(_10243) : asuint(_10122);
        uint _10253 = _10250 ? asuint(_10247) : asuint(_10124);
        precise float _10254 = _10016 * _7966;
        bool _10255 = _10016 == 0.0f;
        float _10258 = _10254;
        precise float _10259 = _10016 * _7968;
        float _10262 = _10259;
        precise float _10263 = _10016 * _7970;
        float _10266 = _10263;
        uint _10315;
        uint _10316;
        uint _10317;
        if (_10007 == 1.0f)
        {
            float _10291 = asfloat(_10251);
            precise float _10292 = _10258 * _10291;
            float _10299 = asfloat(_10252);
            precise float _10300 = _10262 * _10299;
            float _10307 = asfloat(_10253);
            precise float _10308 = _10266 * _10307;
            _10315 = asuint(clamp(((_10266 == 0.0f) || (_10307 == 0.0f)) ? 0.0f : _10308, 0.0f, 1.0f));
            _10316 = asuint(clamp(((_10262 == 0.0f) || (_10299 == 0.0f)) ? 0.0f : _10300, 0.0f, 1.0f));
            _10317 = asuint(clamp(((_10258 == 0.0f) || (_10291 == 0.0f)) ? 0.0f : _10292, 0.0f, 1.0f));
        }
        else
        {
            float _10267 = asfloat(_10252);
            precise float _10268 = 0.7153999805450439453125f * _10267;
            float _10274 = mad(0.07209999859333038330078125f, asfloat(_10253), mad(0.2125000059604644775390625f, asfloat(_10251), _10268));
            precise float _10275 = _10258 * _10274;
            bool _10277 = _10274 == 0.0f;
            precise float _10281 = _10262 * _10274;
            precise float _10286 = _10266 * _10274;
            _10315 = asuint(((_10266 == 0.0f) || _10277) ? 0.0f : _10286);
            _10316 = asuint(((_10262 == 0.0f) || _10277) ? 0.0f : _10281);
            _10317 = asuint(((_10258 == 0.0f) || _10277) ? 0.0f : _10275);
        }
        float _10319 = asfloat(_10251);
        precise float _10320 = asfloat(_10317) - _10319;
        float _10322 = asfloat(_10252);
        precise float _10323 = asfloat(_10316) - _10322;
        float _10325 = asfloat(_10253);
        precise float _10326 = asfloat(_10315) - _10325;
        precise float _10327 = _8233 + clamp(_8207, 0.0f, 1.0f);
        float _10328 = asfloat((((_9978 < 0.0f) || (_9978 > 0.0f)) && _10090) ? asuint(clamp(((_9945 == 0.0f) || (_9955 == 0.0f)) ? 0.0f : _10074, 0.0f, 1.0f)) : asuint(_9955));
        float _10329 = mad(_10320, _10328, _10319);
        float _10330 = mad(_10323, _10328, _10322);
        float _10331 = mad(_10326, _10328, _10325);
        bool _10332 = 0.0f < _10327;
        precise float _10333 = _10239 - _10329;
        precise float _10334 = _10243 - _10330;
        precise float _10335 = _10247 - _10331;
        float _10336 = mad(_10333, COLOR.w, _10329);
        float _10338 = mad(_10334, COLOR.w, _10330);
        float _10340 = mad(_10335, COLOR.w, _10331);
        uint _10527;
        uint _10528;
        uint _10529;
        uint _10530;
        uint _10531;
        uint _10532;
        uint _10533;
        uint _10534;
        if (_10332)
        {
            uint _10350 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _10352 = (_10350 >> 31u) != 0u;
            uint _10355 = min((_10352 ? 606783u : _10350), 999999u);
            uint _10365 = _10352 ? (_10350 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_10350, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            float _10370 = asfloat(heap_ByteAddressBuffer(_10355).Load<uint>((min(_10365, 2147483584u) >> 2u) * 4 + 0));
            uint _10371 = 4u + _10365;
            float _10378 = asfloat(heap_ByteAddressBuffer(_10355).Load<uint>((min(((_10371 < _10365) ? 4u : _10371), 2147483584u) >> 2u) * 4 + 0));
            uint _10379 = 8u + _10365;
            float _10386 = asfloat(heap_ByteAddressBuffer(_10355).Load<uint>((min(((_10379 < _10365) ? 8u : _10379), 2147483584u) >> 2u) * 4 + 0));
            uint _10394 = asuint(asfloat(table_lists.Load<uint>((min(((_458 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _10396 = (_10394 >> 31u) != 0u;
            uint _10399 = _10396 ? (_10394 << 4u) : 0u;
            uint _10400 = min((_10396 ? 606783u : _10394), 999999u);
            uint _10404 = min((_10399 + 48u), 2147483584u) >> 2u;
            float4 _10412 = asfloat(uint4(_4002, _4002, heap_ByteAddressBuffer(_10400).Load<uint>((_10404 + 2u) * 4 + 0), heap_ByteAddressBuffer(_10400).Load<uint>((_10404 + 3u) * 4 + 0)));
            precise float _10415 = _10370 * _10370;
            precise float _10416 = _8145 * _9937;
            float _10420 = ((_8145 == 0.0f) || (_9937 == 0.0f)) ? 0.0f : _10416;
            precise float _10421 = _8144 * _9936;
            float _10425 = ((_8144 == 0.0f) || (_9936 == 0.0f)) ? 0.0f : _10421;
            float _10428 = sqrt(mad(_10386, _10386, mad(_10378, _10378, _10415)));
            precise float _10429 = _10425 * _10428;
            bool _10431 = _10428 == 0.0f;
            precise float _10434 = _10420 * _10428;
            float4 _10444 = heap_Texture2DArray_float4(min(min((_364 >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_10114), float3(((_10425 == 0.0f) || _10431) ? 0.0f : _10429, ((_10420 == 0.0f) || _10431) ? 0.0f : _10434, round(_8078.z)), (_7106 ? road_dx.xy : road_dx.zw) * float2(_8144, _8145) * _10428, (_7106 ? road_dy.xy : road_dy.zw) * float2(_8144, _8145) * _10428);
            uint _10451 = min((_10399 + 64u), 2147483584u) >> 2u;
            float4 _10458 = asfloat(uint4(heap_ByteAddressBuffer(_10400).Load<uint>(_10451 * 4 + 0), _4002, _4002, heap_ByteAddressBuffer(_10400).Load<uint>((_10451 + 3u) * 4 + 0)));
            precise float _10461 = (-0.5f) + _10444.z;
            float _10462 = mad(_10444.x, 2.0f, -1.0f);
            float _10463 = mad(_10444.y, 2.0f, -1.0f);
            float _10464 = mad(_10461, _8048, 0.5f);
            uint _10465 = asuint(_10464);
            float _10472 = (((1065353216u | _8234) & 2147483647u) == 0u) ? asfloat(1065353216u & _8234) : max(1.0f, _8233);
            float _10477 = clamp(((_10465 & 2147483647u) == 0u) ? _10464 : max(_10464, _10464), 0.0f, 1.0f);
            float _10479 = clamp(mad(_10464, 2.0f, -1.0f), 0.0f, 1.0f);
            precise float _10480 = _10464 * (-2.0f);
            precise float _10481 = _10480 + 1.0f;
            precise float _10483 = _10472 * _8048;
            float _10487 = _10483;
            precise float _10491 = 0.5f * _10479;
            precise float _10494 = _10487 * _10462;
            bool _10495 = _10487 == 0.0f;
            float _10500 = mad(mad(_10477, 2.0f, -1.0f), _10412.z, 1.0f);
            precise float _10501 = _10487 * _10463;
            precise float _10511 = _10500 * _10340;
            bool _10512 = _10500 == 0.0f;
            precise float _10517 = _10500 * _10338;
            precise float _10522 = _10500 * _10336;
            _10527 = asuint(clamp(mad(_10491, _10458.x, mad(_10412.w, clamp(_10481, 0.0f, 1.0f), _9941)), 0.0f, 1.0f));
            _10528 = asuint((_10512 || (_10340 == 0.0f)) ? 0.0f : _10511);
            _10529 = asuint((_10512 || (_10338 == 0.0f)) ? 0.0f : _10517);
            _10530 = asuint((_10512 || (_10336 == 0.0f)) ? 0.0f : _10522);
            _10531 = _10465;
            _10532 = asuint(mad(mad(_10477, -2.0f, 1.0f), _10458.w, _9997));
            _10533 = asuint((_10495 || (_10463 == 0.0f)) ? 0.0f : _10501);
            _10534 = asuint((_10495 || (_10462 == 0.0f)) ? 0.0f : _10494);
        }
        else
        {
            _10527 = asuint(_9941);
            _10528 = asuint(_10340);
            _10529 = asuint(_10338);
            _10530 = asuint(_10336);
            _10531 = 0u;
            _10532 = asuint(_9997);
            _10533 = 0u;
            _10534 = 0u;
        }
        float _10535 = asfloat(_10533);
        precise float _10536 = (-0.0f) - _10535;
        float _10538 = asfloat(_10534);
        precise float _10539 = (-0.0f) - _10538;
        float _10540 = mad(_10539, _10538, mad(_10536, _10535, 1.0f));
        uint _10541 = asuint(_10540);
        float4 _10556 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_219 < _174) ? _206 : _219), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_10114), float2(_9936, _9937), _7106 ? road_dx.xy : road_dx.zw, _7106 ? road_dy.xy : road_dy.zw);
        precise float _10560 = (-1.0f) + sqrt((((953267991u | _10541) & 2147483647u) == 0u) ? asfloat(953267991u & _10541) : max(9.9999997473787516355514526367188e-05f, _10540));
        float _10561 = mad(_10556.y, 2.0f, -1.0f);
        float _10562 = mad(_10556.x, 2.0f, -1.0f);
        precise float _10563 = _10043 * _10561;
        bool _10564 = _10043 == 0.0f;
        float _10567 = (_10564 || (_10561 == 0.0f)) ? 0.0f : _10563;
        precise float _10568 = _10043 * _10562;
        float _10571 = (_10564 || (_10562 == 0.0f)) ? 0.0f : _10568;
        precise float _10572 = (-0.0f) - _10567;
        float _10574 = mad(_10535, _8233, _10567);
        precise float _10575 = (-0.0f) - _10571;
        float _10576 = mad(_10575, _10571, mad(_10572, _10567, 1.0f));
        uint _10577 = asuint(_10576);
        float _10578 = mad(_10538, _8233, _10571);
        precise float _10579 = _10574 * _10574;
        float _10580 = mad(_10560, _8233, 1.0f);
        float _10589 = sqrt((((953267991u | _10577) & 2147483647u) == 0u) ? asfloat(953267991u & _10577) : max(9.9999997473787516355514526367188e-05f, _10576));
        precise float _10590 = _10580 * _10589;
        float _10594 = ((_10580 == 0.0f) || (_10589 == 0.0f)) ? 0.0f : _10590;
        float _10596 = rsqrt(mad(_10594, _10594, mad(_10578, _10578, _10579)));
        precise float _10597 = _10596 * _10574;
        bool _10598 = _10596 == 0.0f;
        float _10601 = (_10598 || (_10574 == 0.0f)) ? 0.0f : _10597;
        precise float _10602 = _10596 * _10578;
        float _10605 = (_10598 || (_10578 == 0.0f)) ? 0.0f : _10602;
        float _10606 = asfloat(_7106 ? _7694 : _7754);
        precise float _10607 = _10601 * _10606;
        bool _10608 = _10601 == 0.0f;
        precise float _10612 = _10594 * _10596;
        float _10615 = ((_10594 == 0.0f) || _10598) ? 0.0f : _10612;
        float _10616 = asfloat(_7106 ? _7719 : _7785);
        precise float _10617 = _10601 * _10616;
        float _10621 = asfloat(_7106 ? _7701 : _7780);
        precise float _10622 = _10601 * _10621;
        precise float _10632 = asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 416u), 2147483584u) >> 2u) + 2u) * 4 + 0))).z + 1.0f;
        float _10633 = mad(_10615, _7608, mad(_10605, asfloat(_7106 ? _7730 : _7342), (_10608 || (_10606 == 0.0f)) ? 0.0f : _10607));
        float _10634 = mad(_10615, _7618, mad(_10605, asfloat(_7106 ? _7735 : _7759), (_10608 || (_10616 == 0.0f)) ? 0.0f : _10617));
        float _10635 = mad(_10615, _7602, mad(_10605, asfloat(_7106 ? _7725 : _7790), (_10608 || (_10621 == 0.0f)) ? 0.0f : _10622));
        float _10636 = asfloat(_10527);
        precise float _10637 = (-0.0f) - _10636;
        float _10638 = mad(_10636, _10632, _10637);
        precise float _10639 = (-0.0f) - _8189;
        precise float _10640 = _10639 * _10633;
        precise float _10645 = (-0.0f) - _8185;
        precise float _10647 = (-0.0f) - _8193;
        precise float _10649 = 1.0f - mad(_10647, _10635, mad(_10645, _10634, ((_10639 == 0.0f) || (_10633 == 0.0f)) ? 0.0f : _10640));
        float _10650 = clamp(_10649, 0.0f, 1.0f);
        precise float _10651 = _10650 * _10650;
        precise float _10652 = _10651 * _10651;
        precise float _10653 = _10651 * _10638;
        precise float _10658 = _10652 * _10652;
        uint _10699;
        if (_10332)
        {
            precise float _10660 = _9943 + _9943;
            precise float _10662 = 1.0f - _9943;
            precise float _10663 = _10662 * 2.0f;
            float _10664 = asfloat(_10531);
            precise float _10665 = 1.0f - _10664;
            precise float _10666 = (-0.0f) - _10660;
            precise float _10670 = (-0.0f) - _9943;
            precise float _10672 = (-0.0f) - _10663;
            uint _10683 = asuint(asfloat(table_lists.Load<uint>((min(((_458 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _10685 = (_10683 >> 31u) != 0u;
            uint _10689 = min((_10685 ? 606783u : _10683), 999999u);
            _10699 = asuint(mad(asfloat(heap_ByteAddressBuffer(_10689).Load<uint>((min(((_10685 ? (_10683 << 4u) : 0u) + 80u), 2147483584u) >> 2u) * 4 + 0)), mad(mad(_10672, _10665, mad(_10666, _10664, 1.0f)), asfloat(((0.5f > _9943) && _10090) ? 0u : 1065353216u), mad(_10660, _10664, _10670)), _9943));
        }
        else
        {
            _10699 = asuint(_9943);
        }
        precise float _10701 = (-0.4941176474094390869140625f) + asfloat(_10699);
        precise float _10702 = 0.4941176474094390869140625f + asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 176u), 2147483584u) >> 2u) + 2u) * 4 + 0))).z;
        _10741 = asuint(mad(asfloat(_10530), _8048, asfloat(_9905)));
        _10742 = asuint(mad(asfloat(_10528), _8048, asfloat(_9906)));
        _10743 = asuint(mad(asfloat(_10529), _8048, asfloat(_9907)));
        _10744 = asuint(mad(mad(_10658, ((_10651 == 0.0f) || (_10638 == 0.0f)) ? 0.0f : _10653, _10636), _8048, asfloat(_9908)));
        _10745 = asuint(mad(asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 496u), 2147483584u) >> 2u) + 2u) * 4 + 0))).z, _8048, asfloat(_9909)));
        _10746 = asuint(mad(_9945, _8048, asfloat(_9910)));
        _10747 = asuint(mad(asfloat(_10532), _8048, asfloat(_9911)));
        _10748 = asuint(mad(mad(asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 160u), 2147483584u) >> 2u) + 2u) * 4 + 0))).z, _10701, _10702), _8048, asfloat(_9912)));
        _10749 = asuint(mad(_10635, _8048, asfloat(_9913)));
        _10750 = asuint(mad(_10634, _8048, asfloat(_9914)));
        _10751 = asuint(mad(_10633, _8048, asfloat(_9915)));
    }
    bool _10752 = 0.0f < _8177;
    uint _11581;
    uint _11582;
    uint _11583;
    uint _11584;
    uint _11585;
    uint _11586;
    uint _11587;
    uint _11588;
    uint _11589;
    uint _11590;
    uint _11591;
    if (_10752 ? _9076 : true)
    {
        _11581 = _10741;
        _11582 = _10742;
        _11583 = _10743;
        _11584 = _10744;
        _11585 = _10745;
        _11586 = _10746;
        _11587 = _10747;
        _11588 = _10748;
        _11589 = _10749;
        _11590 = _10750;
        _11591 = _10751;
    }
    else
    {
        uint _10765 = min((_472 + 400u), 2147483584u) >> 2u;
        float3 _10773 = asfloat(uint3(_4002, heap_ByteAddressBuffer(_473).Load<uint>((_10765 + 1u) * 4 + 0), heap_ByteAddressBuffer(_473).Load<uint>((_10765 + 2u) * 4 + 0)));
        float _10774 = _10773.y;
        float4 _10783 = asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 352u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
        float _10784 = _10783.w;
        float _10785 = asfloat(_7107 ? _7935 : _7937);
        float _10786 = asfloat(_7107 ? _7936 : _7938);
        float4 _10788 = heap_Texture2D_float4(_7155).SampleGrad(heap_sampler(_7119), float2(_10785, _10786), _7107 ? road_dx.xy : road_dx.zw, _7107 ? road_dy.xy : road_dy.zw);
        float _10790 = _10788.y;
        float _10792 = _10788.z;
        float _10794 = _10788.w;
        float4 _10803 = asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 320u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
        float _10804 = _10803.w;
        float4 _10813 = asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 368u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
        float _10814 = _10813.w;
        uint _10818 = min((_472 + 384u), 2147483584u) >> 2u;
        float2 _10825 = asfloat(heap_ByteAddressBuffer(_473).Load2(_10818 * 4 + 0));
        float _10826 = _10825.x;
        float _10827 = _10825.y;
        float4 _10835 = asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 288u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
        float _10836 = _10835.w;
        float4 _10844 = asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 304u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
        float _10845 = _10844.w;
        float4 _10871 = asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 96u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
        float _10872 = _10871.w;
        float4 _10889 = asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 480u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
        float _10890 = _10889.w;
        uint _10918;
        if (_10773.z == 0.0f)
        {
            _10918 = asuint(_10814);
        }
        else
        {
            precise float _10904 = 1.0f - _10794;
            float _10910 = asfloat(((_10804 > 0.0f) && ((_10836 == 0.0f) && (_10752 && _8194))) ? asuint(_10904) : asuint(_10794));
            precise float _10911 = _10910 * _10814;
            _10918 = asuint(clamp(((_10910 == 0.0f) || (_10814 == 0.0f)) ? 0.0f : _10911, 0.0f, 1.0f));
        }
        precise float _10922 = _10794 * _10804;
        precise float _10935 = _10784 * _7991;
        bool _10936 = _10784 == 0.0f;
        bool _10937 = _7991 == 0.0f;
        float _10939 = (_10936 || _10937) ? 0.0f : _10935;
        precise float _10940 = _10784 * _8011;
        bool _10941 = _8011 == 0.0f;
        float _10943 = (_10936 || _10941) ? 0.0f : _10940;
        bool _10944 = _10752 && _8194;
        precise float _10947 = _10784 * _8031;
        bool _10948 = _8031 == 0.0f;
        float _10950 = (_10936 || _10948) ? 0.0f : _10947;
        uint _10956 = min(75u, 2047u);
        float4 _10960 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_263 < _174) ? _250 : _263), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_10956), float2(_10785, _10786), _7107 ? road_dx.xy : road_dx.zw, _7107 ? road_dy.xy : road_dy.zw);
        float _10962 = _10960.x;
        float _10964 = _10960.y;
        float _10966 = _10960.z;
        uint _11069;
        uint _11070;
        uint _11071;
        if ((_10827 < 0.0f) || (_10827 > 0.0f))
        {
            precise float _11032 = 0.7153999805450439453125f * _10964;
            bool _11033 = _10964 == 0.0f;
            precise float _11035 = _10962 * _7991;
            precise float _11040 = _10964 * _8011;
            precise float _11044 = _10966 * _8031;
            float _11050 = mad(0.07209999859333038330078125f, _10966, mad(0.2125000059604644775390625f, _10962, _11032));
            precise float _11051 = (-0.0f) - _10962;
            precise float _11053 = (-0.0f) - _10939;
            precise float _11055 = (-0.0f) - _10964;
            precise float _11057 = (-0.0f) - _10943;
            precise float _11059 = (-0.0f) - _10966;
            precise float _11061 = (-0.0f) - _10950;
            _11069 = asuint(mad(mad(_11053, _11050, clamp(((_10962 == 0.0f) || _10937) ? 0.0f : _11035, 0.0f, 1.0f)), COLOR_2.z, mad(_10939, _11050, _11051)));
            _11070 = asuint(mad(mad(_11057, _11050, clamp((_11033 || _10941) ? 0.0f : _11040, 0.0f, 1.0f)), COLOR_2.z, mad(_10943, _11050, _11055)));
            _11071 = asuint(mad(mad(_11061, _11050, clamp(((_10966 == 0.0f) || _10948) ? 0.0f : _11044, 0.0f, 1.0f)), COLOR_2.z, mad(_10950, _11050, _11059)));
        }
        else
        {
            uint _11020;
            uint _11021;
            uint _11022;
            if (asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 336u), 2147483584u) >> 2u) + 3u) * 4 + 0))).w == 1.0f)
            {
                precise float _10999 = _10939 * _10962;
                precise float _11006 = _10943 * _10964;
                precise float _11013 = _10950 * _10966;
                _11020 = asuint(clamp(((_10939 == 0.0f) || (_10962 == 0.0f)) ? 0.0f : _10999, 0.0f, 1.0f));
                _11021 = asuint(clamp(((_10943 == 0.0f) || (_10964 == 0.0f)) ? 0.0f : _11006, 0.0f, 1.0f));
                _11022 = asuint(clamp(((_10950 == 0.0f) || (_10966 == 0.0f)) ? 0.0f : _11013, 0.0f, 1.0f));
            }
            else
            {
                precise float _10978 = 0.7153999805450439453125f * _10964;
                float _10982 = mad(0.07209999859333038330078125f, _10966, mad(0.2125000059604644775390625f, _10962, _10978));
                precise float _10983 = _10939 * _10982;
                bool _10985 = _10982 == 0.0f;
                precise float _10989 = _10943 * _10982;
                precise float _10994 = _10950 * _10982;
                _11020 = asuint(((_10939 == 0.0f) || _10985) ? 0.0f : _10983);
                _11021 = asuint(((_10943 == 0.0f) || _10985) ? 0.0f : _10989);
                _11022 = asuint(((_10950 == 0.0f) || _10985) ? 0.0f : _10994);
            }
            precise float _11024 = asfloat(_11020) - _10962;
            precise float _11027 = asfloat(_11021) - _10964;
            precise float _11030 = asfloat(_11022) - _10966;
            _11069 = asuint(_11024);
            _11070 = asuint(_11027);
            _11071 = asuint(_11030);
        }
        float _11073 = asfloat(_10918);
        precise float _11074 = asfloat(_11070) * _11073;
        precise float _11075 = _11074 + _10964;
        precise float _11078 = asfloat(_11069) * _11073;
        precise float _11079 = _11078 + _10962;
        precise float _11082 = asfloat(_11071) * _11073;
        precise float _11083 = _11082 + _10966;
        precise float _11086 = _10845 * _7970;
        bool _11087 = _10845 == 0.0f;
        float _11090 = _11086;
        bool _11091 = ((_10826 < 0.0f) || (_10826 > 0.0f)) && _10944;
        uint _11092 = _11091 ? asuint(_11075) : asuint(_10964);
        uint _11093 = _11091 ? asuint(_11079) : asuint(_10962);
        uint _11094 = _11091 ? asuint(_11083) : asuint(_10966);
        precise float _11095 = _10845 * _7966;
        float _11098 = _11095;
        precise float _11099 = _10845 * _7968;
        float _11102 = _11099;
        uint _11151;
        uint _11152;
        uint _11153;
        if (_10836 == 1.0f)
        {
            float _11127 = asfloat(_11093);
            precise float _11128 = _11098 * _11127;
            float _11135 = asfloat(_11092);
            precise float _11136 = _11102 * _11135;
            float _11143 = asfloat(_11094);
            precise float _11144 = _11090 * _11143;
            _11151 = asuint(clamp(((_11090 == 0.0f) || (_11143 == 0.0f)) ? 0.0f : _11144, 0.0f, 1.0f));
            _11152 = asuint(clamp(((_11102 == 0.0f) || (_11135 == 0.0f)) ? 0.0f : _11136, 0.0f, 1.0f));
            _11153 = asuint(clamp(((_11098 == 0.0f) || (_11127 == 0.0f)) ? 0.0f : _11128, 0.0f, 1.0f));
        }
        else
        {
            float _11103 = asfloat(_11092);
            precise float _11104 = 0.7153999805450439453125f * _11103;
            float _11110 = mad(0.07209999859333038330078125f, asfloat(_11094), mad(0.2125000059604644775390625f, asfloat(_11093), _11104));
            precise float _11111 = _11098 * _11110;
            bool _11113 = _11110 == 0.0f;
            precise float _11117 = _11102 * _11110;
            precise float _11122 = _11090 * _11110;
            _11151 = asuint(((_11090 == 0.0f) || _11113) ? 0.0f : _11122);
            _11152 = asuint(((_11102 == 0.0f) || _11113) ? 0.0f : _11117);
            _11153 = asuint(((_11098 == 0.0f) || _11113) ? 0.0f : _11111);
        }
        float _11155 = asfloat(_11094);
        precise float _11156 = asfloat(_11151) - _11155;
        float _11158 = asfloat(_11093);
        precise float _11159 = asfloat(_11153) - _11158;
        float _11161 = asfloat(_11092);
        precise float _11162 = asfloat(_11152) - _11161;
        precise float _11163 = _8239 + clamp(_8212, 0.0f, 1.0f);
        float _11164 = asfloat((((_10774 < 0.0f) || (_10774 > 0.0f)) && _10944) ? asuint(clamp(((_10794 == 0.0f) || (_10804 == 0.0f)) ? 0.0f : _10922, 0.0f, 1.0f)) : asuint(_10804));
        float _11165 = mad(_11156, _11164, _11155);
        float _11166 = mad(_11159, _11164, _11158);
        float _11167 = mad(_11162, _11164, _11161);
        bool _11168 = 0.0f < _11163;
        precise float _11169 = _11083 - _11165;
        precise float _11170 = _11079 - _11166;
        precise float _11171 = _11075 - _11167;
        float _11172 = mad(_11169, COLOR.w, _11165);
        float _11174 = mad(_11170, COLOR.w, _11166);
        float _11176 = mad(_11171, COLOR.w, _11167);
        uint _11364;
        uint _11365;
        uint _11366;
        uint _11367;
        uint _11368;
        uint _11369;
        uint _11370;
        uint _11371;
        if (_11168)
        {
            precise float _11178 = _8165 * _10785;
            float _11182 = ((_8165 == 0.0f) || (_10785 == 0.0f)) ? 0.0f : _11178;
            precise float _11183 = _8166 * _10786;
            float _11187 = ((_8166 == 0.0f) || (_10786 == 0.0f)) ? 0.0f : _11183;
            float _11194 = (((1065353216u | _8240) & 2147483647u) == 0u) ? asfloat(1065353216u & _8240) : max(1.0f, _8239);
            precise float _11195 = _11194 * _8177;
            float _11199 = _11195;
            uint _11208 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _11210 = (_11208 >> 31u) != 0u;
            uint _11213 = min((_11210 ? 606783u : _11208), 999999u);
            uint _11223 = _11210 ? (_11208 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_11208, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            float _11228 = asfloat(heap_ByteAddressBuffer(_11213).Load<uint>((min(_11223, 2147483584u) >> 2u) * 4 + 0));
            uint _11229 = 4u + _11223;
            float _11236 = asfloat(heap_ByteAddressBuffer(_11213).Load<uint>((min(((_11229 < _11223) ? 4u : _11229), 2147483584u) >> 2u) * 4 + 0));
            uint _11237 = 8u + _11223;
            float _11244 = asfloat(heap_ByteAddressBuffer(_11213).Load<uint>((min(((_11237 < _11223) ? 8u : _11237), 2147483584u) >> 2u) * 4 + 0));
            uint _11252 = asuint(asfloat(table_lists.Load<uint>((min(((_458 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _11254 = (_11252 >> 31u) != 0u;
            uint _11257 = _11254 ? (_11252 << 4u) : 0u;
            uint _11258 = min((_11254 ? 606783u : _11252), 999999u);
            uint _11262 = min((_11257 + 80u), 2147483584u) >> 2u;
            float4 _11273 = asfloat(uint4(_4002, heap_ByteAddressBuffer(_11258).Load<uint>((_11262 + 1u) * 4 + 0), heap_ByteAddressBuffer(_11258).Load<uint>((_11262 + 2u) * 4 + 0), heap_ByteAddressBuffer(_11258).Load<uint>((_11262 + 3u) * 4 + 0)));
            precise float _11286 = _11228 * _11228;
            float _11289 = sqrt(mad(_11244, _11244, mad(_11236, _11236, _11286)));
            precise float _11290 = _11182 * _11289;
            bool _11292 = _11289 == 0.0f;
            precise float _11295 = _11187 * _11289;
            float4 _11305 = heap_Texture2DArray_float4(min(min((_364 >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_10956), float3(((_11182 == 0.0f) || _11292) ? 0.0f : _11290, ((_11187 == 0.0f) || _11292) ? 0.0f : _11295, round(_8078.w)), (_7107 ? road_dx.xy : road_dx.zw) * float2(_8165, _8166) * _11289, (_7107 ? road_dy.xy : road_dy.zw) * float2(_8165, _8166) * _11289);
            precise float _11310 = (-0.5f) + _11305.z;
            float _11311 = mad(_11305.x, 2.0f, -1.0f);
            float _11312 = mad(_11305.y, 2.0f, -1.0f);
            float _11313 = mad(_11310, _8177, 0.5f);
            uint _11314 = asuint(_11313);
            float _11319 = clamp(((_11314 & 2147483647u) == 0u) ? _11313 : max(_11313, _11313), 0.0f, 1.0f);
            float _11321 = clamp(mad(_11313, 2.0f, -1.0f), 0.0f, 1.0f);
            precise float _11322 = _11313 * (-2.0f);
            precise float _11323 = _11322 + 1.0f;
            precise float _11326 = 0.5f * _11321;
            precise float _11330 = _11199 * _11311;
            bool _11331 = _11199 == 0.0f;
            float _11337 = mad(mad(_11319, 2.0f, -1.0f), _11273.y, 1.0f);
            precise float _11338 = _11199 * _11312;
            precise float _11348 = _11337 * _11174;
            bool _11349 = _11337 == 0.0f;
            precise float _11354 = _11337 * _11176;
            precise float _11359 = _11337 * _11172;
            _11364 = asuint((_11349 || (_11172 == 0.0f)) ? 0.0f : _11359);
            _11365 = asuint(clamp(mad(_11326, _11273.w, mad(_11273.z, clamp(_11323, 0.0f, 1.0f), _10790)), 0.0f, 1.0f));
            _11366 = asuint((_11349 || (_11176 == 0.0f)) ? 0.0f : _11354);
            _11367 = asuint((_11349 || (_11174 == 0.0f)) ? 0.0f : _11348);
            _11368 = _11314;
            _11369 = asuint(mad(mad(_11319, -2.0f, 1.0f), asfloat(uint3(_4002, _4002, heap_ByteAddressBuffer(_11258).Load<uint>(((min((_11257 + 96u), 2147483584u) >> 2u) + 2u) * 4 + 0))).z, _10890));
            _11370 = asuint((_11331 || (_11311 == 0.0f)) ? 0.0f : _11330);
            _11371 = asuint((_11331 || (_11312 == 0.0f)) ? 0.0f : _11338);
        }
        else
        {
            _11364 = asuint(_11172);
            _11365 = asuint(_10790);
            _11366 = asuint(_11176);
            _11367 = asuint(_11174);
            _11368 = 0u;
            _11369 = asuint(_10890);
            _11370 = 0u;
            _11371 = 0u;
        }
        float _11372 = asfloat(_11371);
        precise float _11373 = (-0.0f) - _11372;
        float _11375 = asfloat(_11370);
        precise float _11376 = (-0.0f) - _11375;
        float _11377 = mad(_11376, _11375, mad(_11373, _11372, 1.0f));
        uint _11378 = asuint(_11377);
        float4 _11393 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_156).Load<uint>((min(((_328 < _174) ? _283 : _328), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleGrad(heap_sampler(_10956), float2(_10785, _10786), _7107 ? road_dx.xy : road_dx.zw, _7107 ? road_dy.xy : road_dy.zw);
        precise float _11397 = (-1.0f) + sqrt((((953267991u | _11378) & 2147483647u) == 0u) ? asfloat(953267991u & _11378) : max(9.9999997473787516355514526367188e-05f, _11377));
        float _11398 = mad(_11397, _8239, 1.0f);
        float _11399 = mad(_11393.y, 2.0f, -1.0f);
        float _11400 = mad(_11393.x, 2.0f, -1.0f);
        precise float _11401 = _10872 * _11399;
        bool _11402 = _10872 == 0.0f;
        float _11405 = (_11402 || (_11399 == 0.0f)) ? 0.0f : _11401;
        precise float _11406 = _10872 * _11400;
        float _11409 = (_11402 || (_11400 == 0.0f)) ? 0.0f : _11406;
        precise float _11410 = (-0.0f) - _11405;
        float _11412 = mad(_11372, _8239, _11405);
        precise float _11413 = (-0.0f) - _11409;
        float _11414 = mad(_11413, _11409, mad(_11410, _11405, 1.0f));
        uint _11415 = asuint(_11414);
        float _11416 = mad(_11375, _8239, _11409);
        precise float _11417 = _11412 * _11412;
        float _11426 = sqrt((((953267991u | _11415) & 2147483647u) == 0u) ? asfloat(953267991u & _11415) : max(9.9999997473787516355514526367188e-05f, _11414));
        precise float _11427 = _11398 * _11426;
        float _11431 = ((_11398 == 0.0f) || (_11426 == 0.0f)) ? 0.0f : _11427;
        float _11433 = rsqrt(mad(_11431, _11431, mad(_11416, _11416, _11417)));
        precise float _11434 = _11433 * _11412;
        bool _11435 = _11433 == 0.0f;
        float _11438 = (_11435 || (_11412 == 0.0f)) ? 0.0f : _11434;
        precise float _11439 = _11433 * _11416;
        float _11442 = (_11435 || (_11416 == 0.0f)) ? 0.0f : _11439;
        float _11443 = asfloat(_7107 ? _7694 : _7754);
        precise float _11444 = _11438 * _11443;
        bool _11445 = _11438 == 0.0f;
        precise float _11449 = _11431 * _11433;
        float _11452 = ((_11431 == 0.0f) || _11435) ? 0.0f : _11449;
        float _11453 = asfloat(_7107 ? _7719 : _7785);
        precise float _11454 = _11438 * _11453;
        float _11458 = asfloat(_7107 ? _7701 : _7780);
        precise float _11459 = _11438 * _11458;
        precise float _11469 = asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 416u), 2147483584u) >> 2u) + 3u) * 4 + 0))).w + 1.0f;
        float _11470 = mad(_11452, _7608, mad(_11442, asfloat(_7107 ? _7730 : _7342), (_11445 || (_11443 == 0.0f)) ? 0.0f : _11444));
        float _11471 = mad(_11452, _7618, mad(_11442, asfloat(_7107 ? _7735 : _7759), (_11445 || (_11453 == 0.0f)) ? 0.0f : _11454));
        float _11472 = mad(_11452, _7602, mad(_11442, asfloat(_7107 ? _7725 : _7790), (_11445 || (_11458 == 0.0f)) ? 0.0f : _11459));
        float _11473 = asfloat(_11365);
        precise float _11474 = (-0.0f) - _11473;
        float _11475 = mad(_11473, _11469, _11474);
        precise float _11476 = (-0.0f) - _8189;
        precise float _11477 = _11476 * _11470;
        precise float _11482 = (-0.0f) - _8185;
        precise float _11484 = (-0.0f) - _8193;
        precise float _11486 = 1.0f - mad(_11484, _11472, mad(_11482, _11471, ((_11476 == 0.0f) || (_11470 == 0.0f)) ? 0.0f : _11477));
        float _11487 = clamp(_11486, 0.0f, 1.0f);
        precise float _11488 = _11487 * _11487;
        precise float _11489 = _11488 * _11488;
        precise float _11490 = _11488 * _11475;
        precise float _11495 = _11489 * _11489;
        uint _11539;
        if (_11168)
        {
            precise float _11497 = _10792 + _10792;
            precise float _11499 = 1.0f - _10792;
            precise float _11500 = _11499 * 2.0f;
            float _11501 = asfloat(_11368);
            precise float _11502 = 1.0f - _11501;
            precise float _11503 = (-0.0f) - _11497;
            precise float _11507 = (-0.0f) - _10792;
            precise float _11509 = (-0.0f) - _11500;
            uint _11520 = asuint(asfloat(table_lists.Load<uint>((min(((_458 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _11522 = (_11520 >> 31u) != 0u;
            uint _11526 = min((_11522 ? 606783u : _11520), 999999u);
            _11539 = asuint(mad(asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_11526).Load<uint>(((min(((_11522 ? (_11520 << 4u) : 0u) + 96u), 2147483584u) >> 2u) + 3u) * 4 + 0))).w, mad(mad(_11509, _11502, mad(_11503, _11501, 1.0f)), asfloat(((0.5f > _10792) && _10944) ? 0u : 1065353216u), mad(_11497, _11501, _11507)), _10792));
        }
        else
        {
            _11539 = asuint(_10792);
        }
        precise float _11541 = (-0.4941176474094390869140625f) + asfloat(_11539);
        precise float _11542 = 0.4941176474094390869140625f + asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 176u), 2147483584u) >> 2u) + 3u) * 4 + 0))).w;
        _11581 = asuint(mad(asfloat(_11367), _8177, asfloat(_10741)));
        _11582 = asuint(mad(asfloat(_11364), _8177, asfloat(_10742)));
        _11583 = asuint(mad(asfloat(_11366), _8177, asfloat(_10743)));
        _11584 = asuint(mad(mad(_11495, ((_11488 == 0.0f) || (_11475 == 0.0f)) ? 0.0f : _11490, _11473), _8177, asfloat(_10744)));
        _11585 = asuint(mad(asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 496u), 2147483584u) >> 2u) + 3u) * 4 + 0))).w, _8177, asfloat(_10745)));
        _11586 = asuint(mad(_10794, _8177, asfloat(_10746)));
        _11587 = asuint(mad(asfloat(_11369), _8177, asfloat(_10747)));
        _11588 = asuint(mad(mad(asfloat(uint4(_4002, _4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>(((min((_472 + 160u), 2147483584u) >> 2u) + 3u) * 4 + 0))).w, _11541, _11542), _8177, asfloat(_10748)));
        _11589 = asuint(mad(_11472, _8177, asfloat(_10749)));
        _11590 = asuint(mad(_11471, _8177, asfloat(_10750)));
        _11591 = asuint(mad(_11470, _8177, asfloat(_10751)));
    }
    precise float _11592 = 1.0f - _7968;
    precise float _11594 = 1.0f - _7966;
    float _11598 = mad(_8180, asfloat(_6667), asfloat(_11589));
    precise float _11599 = 1.0f - _7970;
    float _11603 = mad(_8180, asfloat(_6669), asfloat(_11591));
    float _11607 = mad(_8180, asfloat(_6662), asfloat(_11583));
    uint _11608 = asuint(_11607);
    precise float _11613 = 1.0f - COLOR.w;
    float _11617 = mad(_8180, asfloat(_6668), asfloat(_11590));
    float _11619 = asfloat(_11586);
    precise float _11620 = _11619 * _11613;
    float _11624 = ((_11619 == 0.0f) || (_11613 == 0.0f)) ? 0.0f : _11620;
    uint _11627 = min((_472 + 384u), 2147483584u) >> 2u;
    float4 _11635 = asfloat(uint4(_4002, _4002, heap_ByteAddressBuffer(_473).Load<uint>((_11627 + 2u) * 4 + 0), heap_ByteAddressBuffer(_473).Load<uint>((_11627 + 3u) * 4 + 0)));
    float _11636 = _11635.z;
    uint _11646 = min((_472 + 320u), 2147483584u) >> 2u;
    float4 _11659 = asfloat(heap_ByteAddressBuffer(_473).Load4(_11646 * 4 + 0));
    float _11661 = _11659.y;
    precise float _11664 = _7242 * _8172;
    bool _11666 = _8172 == 0.0f;
    precise float _11669 = _11603 * _7608;
    bool _11670 = _11603 == 0.0f;
    bool _11671 = _7608 == 0.0f;
    float _11676 = mad(_8180, asfloat(_6663), asfloat(_11581));
    uint _11677 = asuint(_11676);
    float _11680 = mad(_8180, asfloat(_6661), asfloat(_11582));
    uint _11681 = asuint(_11680);
    float _11686 = asfloat(_650 ? _7754 : _7694);
    precise float _11687 = _11603 * _11686;
    bool _11688 = _11686 == 0.0f;
    float _11693 = asfloat(_650 ? _7342 : _7730);
    precise float _11694 = _11603 * _11693;
    precise float _11699 = 1.0f - _8180;
    precise float _11700 = 1.0f - COLOR_2.y;
    float _11701 = asfloat(_650 ? _7785 : _7719);
    float _11703 = asfloat(_650 ? _7759 : _7735);
    float _11706 = mad(_7240.z, _8048, mad(_7240.w, _8177, mad(_7240.x, _8039, _11664)));
    bool _11708 = asfloat(heap_ByteAddressBuffer(_473).Load<uint>((min((_472 + 400u), 2147483584u) >> 2u) * 4 + 0)) > 0.0f;
    precise float _11709 = _11661 * _8172;
    precise float _11713 = _11636 * _11624;
    float _11717 = ((_11636 == 0.0f) || (_11624 == 0.0f)) ? 0.0f : _11713;
    float _11718 = asfloat(_650 ? _7790 : _7725);
    float _11719 = mad(_11598, _11718, mad(_11617, _11703, (_11670 || (_11693 == 0.0f)) ? 0.0f : _11694));
    float _11720 = asfloat(_650 ? _7780 : _7701);
    float _11721 = mad(_11598, _11720, mad(_11617, _11701, (_11670 || _11688) ? 0.0f : _11687));
    float _11726 = mad(_11598, _7602, mad(_11617, _7618, (_11670 || _11671) ? 0.0f : _11669));
    float _11727 = asfloat(_11708 ? asuint(_11592) : asuint(_7968));
    precise float _11728 = 0.7153999805450439453125f * _11727;
    float _11732 = mad(_623.y, asfloat(_653 ? _122 : (_650 ? _128 : _367)), _623.w);
    precise float _11737 = _11699 * _11700;
    float _11741 = _11737;
    float _11743 = mad(_623.x, asfloat(_653 ? _119 : (_650 ? _125 : _363)), _623.z);
    precise float _11748 = _11741 * _11706;
    float _11752 = _11748;
    uint _11753 = asuint(_11752);
    precise float _11754 = _11635.w + mad(0.07209999859333038330078125f, asfloat(_11708 ? asuint(_11599) : asuint(_7970)), mad(0.2125000059604644775390625f, asfloat(_11708 ? asuint(_11594) : asuint(_7966)), _11728));
    precise float _11755 = _11717 * _11754;
    uint _11766;
    uint _11767;
    if (_574 <= 1.0f)
    {
        _11766 = asuint(_11732);
        _11767 = asuint(_11743);
    }
    else
    {
        _11766 = asuint(mad(0.99609375f, _11732, 0.001953125f));
        _11767 = asuint(mad(0.99609375f, _11743, 0.001953125f));
    }
    uint _11773;
    uint _11774;
    if (_574 <= 0.0f)
    {
        _11773 = min((_368 >> 5u), 606782u);
        _11774 = 67u;
    }
    else
    {
        _11773 = min((_368 >> 5u), 606782u);
        _11774 = 64u;
    }
    float4 _11784 = heap_Texture2D_float4(min(_11773, 999999u)).Sample(heap_sampler(min(_11774, 2047u)), float2(asfloat(_11767), asfloat(_11766)));
    float _11794 = (((953267991u | _11753) & 2147483647u) == 0u) ? asfloat(953267991u & _11753) : max(9.9999997473787516355514526367188e-05f, _11752);
    uint _11804 = asuint(asfloat(table_lists.Load<uint>((min((((_129 + 1760u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _11806 = (_11804 >> 31u) != 0u;
    uint _11809 = min((_11806 ? 606783u : _11804), 999999u);
    uint _11819 = _11806 ? (_11804 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_11804, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _11820 = 304u + _11819;
    float _11827 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_11820 < _11819) ? 304u : _11820), 2147483584u) >> 2u) * 4 + 0));
    uint _11828 = 308u + _11819;
    float _11836 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_11828 < _11819) ? 308u : _11828), 2147483584u) >> 2u) * 4 + 0));
    uint _11837 = 312u + _11819;
    float _11845 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_11837 < _11819) ? 312u : _11837), 2147483584u) >> 2u) * 4 + 0));
    uint _11846 = 316u + _11819;
    uint _11855 = 320u + _11819;
    float _11862 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_11855 < _11819) ? 320u : _11855), 2147483584u) >> 2u) * 4 + 0));
    uint _11863 = 324u + _11819;
    float _11870 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_11863 < _11819) ? 324u : _11863), 2147483584u) >> 2u) * 4 + 0));
    uint _11873 = min((_472 + 80u), 2147483584u) >> 2u;
    float4 _11886 = asfloat(heap_ByteAddressBuffer(_473).Load4(_11873 * 4 + 0));
    float _11891 = mad(_11784.y, 2.0f, -1.0f);
    float _11892 = mad(_11784.x, 2.0f, -1.0f);
    precise float _11893 = _11891 * _11794;
    bool _11895 = _11794 == 0.0f;
    float _11897 = _11893;
    precise float _11898 = _11892 * _11794;
    float _11901 = _11898;
    precise float _11902 = (-0.0f) - _11897;
    precise float _11904 = (-0.0f) - _11901;
    float _11905 = mad(_11904, _11901, mad(_11902, _11897, 1.0f));
    uint _11906 = asuint(_11905);
    precise float _11914 = _11897 * _11721;
    bool _11915 = _11897 == 0.0f;
    precise float _11920 = (-0.0f) - _11719;
    precise float _11921 = (-0.0f) - ((_11915 || (_11721 == 0.0f)) ? 0.0f : _11914);
    precise float _11923 = 1.0f + sqrt((((953267991u | _11906) & 2147483647u) == 0u) ? asfloat(953267991u & _11906) : max(9.9999997473787516355514526367188e-05f, _11905));
    float _11924 = mad(_11923, _11726, mad(_11901, _11920, _11921));
    precise float _11925 = 1.0f / _11923;
    precise float _11926 = _11924 * _11897;
    bool _11927 = _11924 == 0.0f;
    precise float _11930 = _11924 * _11901;
    float _11934 = mad((_11927 || _11915) ? 0.0f : _11926, _11925, _11721);
    float _11935 = mad((_11927 || (_11901 == 0.0f)) ? 0.0f : _11930, _11925, _11719);
    precise float _11936 = _11924 - _11726;
    precise float _11937 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_11846 < _11819) ? 316u : _11846), 2147483584u) >> 2u) * 4 + 0)) - _11845;
    precise float _11938 = _11934 * _11934;
    precise float _11939 = 1.0f / _11937;
    uint _11940 = asuint(_11939);
    uint _11945 = (_11940 >> 23u) & 255u;
    bool _11949 = _11945 == 255u;
    bool _11950 = (_11940 & 8388607u) == 0u;
    uint _11957 = _11949 ? 9u : ((_11945 == 0u) ? (_11950 ? 6u : 7u) : 8u);
    float _11971 = rsqrt(mad(_11936, _11936, mad(_11935, _11935, _11938)));
    precise float _11972 = _11971 * _11934;
    bool _11973 = _11971 == 0.0f;
    float _11976 = (_11973 || (_11934 == 0.0f)) ? 0.0f : _11972;
    precise float _11977 = _11971 * _11935;
    float _11980 = (_11973 || (_11935 == 0.0f)) ? 0.0f : _11977;
    precise float _11981 = _11976 * _11720;
    bool _11982 = _11976 == 0.0f;
    precise float _11986 = _11976 * _11686;
    precise float _11989 = _11976 * _11701;
    precise float _11995 = _90 - _11845;
    precise float _11997 = _11971 * _11936;
    float _12000 = (_11973 || (_11936 == 0.0f)) ? 0.0f : _11997;
    bool _12004 = _11862 > 0.0f;
    float _12011 = clamp(mad(_11886.y, 0.039999999105930328369140625f, 0.039999999105930328369140625f), 0.0f, 1.0f);
    float _12014 = asfloat((((516u >> (((!_11950) && _11949) ? uint((_11940 & 4194304u) != 0u) : (((_11940 >> 31u) != 0u) ? (11u - _11957) : _11957))) & 1u) != 0u) ? (2147483647u & _11940) : _11940);
    precise float _12015 = _12014 * _11995;
    bool _12016 = _12014 == 0.0f;
    float _12020 = clamp((_12016 || (_11995 == 0.0f)) ? 0.0f : _12015, 0.0f, 1.0f);
    precise float _12024 = 1.0f - sqrt(abs(_11862));
    uint _12025 = asuint(_12024);
    uint _12028;
    if (_12004)
    {
        precise float _12026 = 1.0f / _12024;
        _12028 = asuint(_12026);
    }
    else
    {
        _12028 = _12025;
    }
    precise float _12029 = _11870 - _12020;
    float _12030 = asfloat(_12028);
    precise float _12031 = _12029 * _12030;
    float _12035 = ((_12029 == 0.0f) || (_12030 == 0.0f)) ? 0.0f : _12031;
    bool _12036 = _11870 > _12020;
    precise float _12037 = _12035 + _12020;
    float _12038 = _12036 ? _12037 : _12030;
    precise float _12039 = _11870 * _12020;
    bool _12040 = _11870 == 0.0f;
    float _12044 = _12036 ? (_12039) : _12020;
    precise float _12045 = 1.0f / _12038;
    float _12046 = _12036 ? _12045 : _12035;
    precise float _12047 = _12044 * _12046;
    float _12052 = _12036 ? (((_12044 == 0.0f) || (_12046 == 0.0f)) ? 0.0f : _12047) : _12020;
    bool _12053 = !_12036;
    precise float _12054 = 1.00000095367431640625f - _12052;
    precise float _12057 = (-1.0f) + _12052;
    float _12058 = _12053 ? _12057 : _12052;
    precise float _12059 = (_12053 ? _12054 : _12029) - _12046;
    precise float _12061 = 1.0f - _11870;
    float _12062 = _12053 ? _12061 : _12029;
    precise float _12063 = 1.0f / (_12053 ? _12059 : _12038);
    precise float _12065 = _12062 * _12058;
    float _12072 = _12053 ? mad(_12053 ? (((_12062 == 0.0f) || (_12058 == 0.0f)) ? 0.0f : _12065) : _12052, _12053 ? _12063 : _12046, 1.0f) : _12052;
    uint _12074 = QuadReadAcrossX(asuint(_8172));
    precise float _12080 = _11836 - _11827;
    uint _12081 = QuadReadAcrossX(asuint(_8039));
    precise float _12082 = (-0.0f) - _8189;
    precise float _12083 = _12082 * _7608;
    bool _12084 = _12082 == 0.0f;
    precise float _12088 = asfloat(_12074) + _8172;
    float _12091 = mad(_12080, clamp(((asuint(_12072) & 2147483647u) == 0u) ? _12072 : max(_12072, _12072), 0.0f, 1.0f), _11827);
    precise float _12093 = asfloat(_12081) + _8039;
    precise float _12095 = (-0.0f) - _8185;
    uint _12097 = QuadReadAcrossY(asuint(_12088));
    uint _12098 = QuadReadAcrossX(asuint(_8177));
    precise float _12100 = asfloat(QuadReadAcrossX(asuint(_8048))) + _8048;
    uint _12102 = QuadReadAcrossY(asuint(_12093));
    precise float _12103 = _12011 * _8172;
    precise float _12108 = asfloat(_12097) + _12088;
    precise float _12109 = (-0.0f) - _8193;
    float _12110 = mad(_12109, _7602, mad(_12095, _7618, (_12084 || _11671) ? 0.0f : _12083));
    uint _12111 = asuint(_12110);
    uint _12112 = QuadReadAcrossY(asuint(_12100));
    precise float _12114 = asfloat(_12102) + _12093;
    precise float _12116 = asfloat(_12098) + _8177;
    precise float _12118 = 0.25f * _12108;
    float _12120 = _12118;
    precise float _12123 = (-0.4941176474094390869140625f) + mad(_8180, asfloat(_6666), asfloat(_11588));
    precise float _12124 = 0.25f * _12114;
    float _12126 = _12124;
    uint _12128 = QuadReadAcrossY(asuint(_12116));
    precise float _12139 = asfloat(_12112) + _12100;
    bool _12141 = _12120 > _12126;
    precise float _12143 = asfloat(_12128) + _12116;
    precise float _12144 = 1.0f / ((((1043451567u | _12111) & 2147483647u) == 0u) ? asfloat(1043451567u & _12111) : max(0.17363999783992767333984375f, _12110));
    precise float _12145 = 0.25f * _12139;
    float _12147 = _12145;
    uint _12148 = asuint(_12147);
    uint _12150 = _12141 ? asuint(_12120) : asuint(_12126);
    float _12151 = asfloat(_6660);
    precise float _12152 = _8180 * _12151;
    precise float _12157 = _12091 * _12123;
    float _12161 = ((_12091 == 0.0f) || (_12123 == 0.0f)) ? 0.0f : _12157;
    precise float _12162 = 0.25f * _12143;
    float _12164 = _12162;
    uint _12165 = asuint(_12164);
    float _12167 = asfloat(_12150);
    float _12174 = (((_12148 | _12150) & 2147483647u) == 0u) ? asfloat(_12148 & _12150) : max(_12147, _12167);
    uint _12175 = asuint(_12174);
    float _12177 = mad(_11619, asfloat(_11587), ((_8180 == 0.0f) || (_12151 == 0.0f)) ? 0.0f : _12152);
    precise float _12178 = _12161 * _12144;
    float _12182 = ((_12161 == 0.0f) || (_12144 == 0.0f)) ? 0.0f : _12178;
    bool _12184 = _12164 > _12174;
    uint _12228;
    if (((((_12165 | _12175) & 2147483647u) == 0u) ? asfloat(_12165 & _12175) : max(_12164, _12174)) > _8180)
    {
        uint _12195 = _12184 ? 3u : ((_12147 > _12167) ? 2u : uint(_12141));
        uint _12200 = min((_472 + 432u), 2147483584u) >> 2u;
        float4 _12213 = asfloat(heap_ByteAddressBuffer(_473).Load4(_12200 * 4 + 0));
        _12228 = uint(asfloat(_12184 ? asuint(_12213.w) : ((2u == _12195) ? asuint(_12213.z) : ((1u == _12195) ? asuint(_12213.y) : asuint(_12213.x)))));
    }
    else
    {
        _12228 = 0u;
    }
    uint _12239 = min(asuint(asfloat(table_lists.Load<uint>((min((((_129 + 4704u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
    uint _12242_dummy_parameter;
    uint _12243;
    spvTextureSize(heap_Texture2D_float4(_12239), 0u, _12243);
    uint4 _12244 = uint4(spvTextureSize(heap_Texture2D_float4(_12239), 0u, _12242_dummy_parameter), _4002, _12243);
    uint _12248 = _12244.x - 1u;
    uint _12255 = ((_12248 >> 2u) & 16383u) | ((_12244.y - 1u) << 14u);
    precise float _12258 = _12177 * TEXCOORD_3.x;
    bool _12259 = _12177 == 0.0f;
    float _12261 = (_12259 || _8182) ? 0.0f : _12258;
    precise float _12262 = _12177 * TEXCOORD_3.y;
    float _12264 = (_12259 || _8187) ? 0.0f : _12262;
    precise float _12265 = _12177 * TEXCOORD_3.z;
    float _12267 = (_12259 || _8191) ? 0.0f : _12265;
    float _12268 = asfloat(_11585);
    precise float _12269 = _12268 * _7714;
    float _12272 = _12269;
    uint _12282 = asuint(asfloat(table_lists.Load<uint>((min((((_129 + 896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _12284 = (_12282 >> 31u) != 0u;
    uint _12287 = min((_12284 ? 606783u : _12282), 999999u);
    uint _12297 = _12284 ? (_12282 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_12282, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _12298 = 256u + _12297;
    uint _12306 = 260u + _12297;
    float _12314 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12306 < _12297) ? 260u : _12306), 2147483584u) >> 2u) * 4 + 0));
    uint _12315 = 264u + _12297;
    uint _12324 = 268u + _12297;
    float _12332 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12324 < _12297) ? 268u : _12324), 2147483584u) >> 2u) * 4 + 0));
    uint _12333 = 272u + _12297;
    float _12340 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12333 < _12297) ? 272u : _12333), 2147483584u) >> 2u) * 4 + 0));
    uint _12341 = 276u + _12297;
    float _12349 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12341 < _12297) ? 276u : _12341), 2147483584u) >> 2u) * 4 + 0));
    uint _12350 = 280u + _12297;
    float _12358 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12350 < _12297) ? 280u : _12350), 2147483584u) >> 2u) * 4 + 0));
    uint _12359 = 236u + _12297;
    uint _12368 = 240u + _12297;
    uint _12376 = 244u + _12297;
    precise float _12385 = _12332 * (-2.0f);
    float _12387 = _12385;
    precise float _12388 = _576 - asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12359 < _12297) ? 236u : _12359), 2147483584u) >> 2u) * 4 + 0));
    precise float _12389 = _577 - asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12368 < _12297) ? 240u : _12368), 2147483584u) >> 2u) * 4 + 0));
    precise float _12390 = _12340 + _12340;
    precise float _12391 = _12332 + _12332;
    precise float _12392 = _12314 * _12388;
    float _12396 = _12392;
    precise float _12397 = (-0.0f) - _12389;
    float _12398 = mad(_12397, asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12315 < _12297) ? 264u : _12315), 2147483584u) >> 2u) * 4 + 0)), 1.0f);
    uint _12399 = 176u + _12297;
    float _12406 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12399 < _12297) ? 176u : _12399), 2147483584u) >> 2u) * 4 + 0));
    uint _12407 = 180u + _12297;
    float _12416 = sqrt(_8051);
    float4 _12424 = heap_Texture2D_float4(_12239).GatherRed(s0, float2(_12396, _12398));
    float _12425 = _12424.x;
    float _12426 = _12424.y;
    float _12427 = _12424.z;
    float _12428 = _12424.w;
    uint _12429 = 1852u + _11819;
    uint _12438 = 1856u + _11819;
    uint _12447 = 1860u + _11819;
    float _12455 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_12447 < _11819) ? 1860u : _12447), 2147483584u) >> 2u) * 4 + 0));
    uint _12456 = 1864u + _11819;
    float _12464 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_12456 < _11819) ? 1864u : _12456), 2147483584u) >> 2u) * 4 + 0));
    uint _12465 = asuint(_12464);
    uint _12466 = 1900u + _11819;
    uint _12475 = 1904u + _11819;
    float _12483 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_12475 < _11819) ? 1904u : _12475), 2147483584u) >> 2u) * 4 + 0));
    uint _12484 = 1956u + _11819;
    uint _12493 = 1960u + _11819;
    uint _12502 = 1964u + _11819;
    float _12510 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_12502 < _11819) ? 1964u : _12502), 2147483584u) >> 2u) * 4 + 0));
    uint _12516 = asuint(asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(_12297, 2147483584u) >> 2u) * 4 + 0)));
    uint _12517 = 160u + _12297;
    float _12524 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12517 < _12297) ? 160u : _12517), 2147483584u) >> 2u) * 4 + 0));
    uint _12525 = 164u + _12297;
    float _12533 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12525 < _12297) ? 164u : _12525), 2147483584u) >> 2u) * 4 + 0));
    uint _12534 = 168u + _12297;
    float _12542 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12534 < _12297) ? 168u : _12534), 2147483584u) >> 2u) * 4 + 0));
    uint _12543 = 172u + _12297;
    float _12551 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12543 < _12297) ? 172u : _12543), 2147483584u) >> 2u) * 4 + 0));
    uint _12554 = 14u & 31u;
    uint _12560 = 12u & 31u;
    uint _12567 = spvBitfieldUExtract(2415923116u | ((_12244.w - 1u) << 16u), _12560, min((4u & 31u), (32u - _12560))) & 31u;
    precise float _12570 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12407 < _12297) ? 180u : _12407), 2147483584u) >> 2u) * 4 + 0)) - _12406;
    precise float _12573 = 1.0f / _12464;
    uint _12574 = asuint(_12573);
    uint _12576 = (_12465 & 8388607u) | 8388608u;
    precise float _12588 = asfloat(_12574 & 2147483647u) * asfloat(_12465 & 2139095040u);
    precise float _12589 = _12588 * 1.1920928955078125e-07f;
    precise float _12591 = float(int(_12576 * ((_12574 & 8388607u) | 8388608u))) * _12589;
    uint _12594 = _12574 - uint(int(round(_12591)));
    uint _12598 = (_12576 * ((_12594 & 8388607u) | 8388608u)) << 1u;
    float _12607 = asfloat(((((_12465 >> 23u) & 255u) - 1u) <= 250u) ? ((_12594 - uint(int(_12598) > int(_12576))) + uint(int(_12598) < int(-_12576))) : _12574);
    precise float _12608 = _12483 + 1.0f;
    float _12610 = clamp(mad(asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_12484 < _11819) ? 1956u : _12484), 2147483584u) >> 2u) * 4 + 0)), _12416, asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_12493 < _11819) ? 1960u : _12493), 2147483584u) >> 2u) * 4 + 0))), 0.0f, 1.0f);
    precise float _12613 = _12551 * _554;
    precise float _12619 = _12455 * _12416;
    bool _12621 = _12416 == 0.0f;
    float _12623 = ((_12455 == 0.0f) || _12621) ? 0.0f : _12619;
    precise float _12624 = _12261 * _12610;
    bool _12626 = _12610 == 0.0f;
    float _12628 = ((_12261 == 0.0f) || _12626) ? 0.0f : _12624;
    precise float _12629 = _12264 * _12610;
    float _12632 = ((_12264 == 0.0f) || _12626) ? 0.0f : _12629;
    precise float _12633 = _12267 * _12610;
    float _12636 = ((_12267 == 0.0f) || _12626) ? 0.0f : _12633;
    precise float _12637 = 1.0f / _12608;
    uint _12638 = asuint(_12637);
    float _12639 = mad(_12570, clamp(_12613, 0.0f, 1.0f), _12406);
    precise float _12640 = _12628 * _8055;
    precise float _12644 = _12632 * _8055;
    precise float _12648 = _12636 * _8055;
    float _12652 = frac(mad(float(int((((((_12248 << 30u) >> 30u) | (_12255 << 2u)) & 65535u) + 1u) >> _12567)), _12396, -0.5f));
    float _12654 = (_12652 >= 1.0f) ? 0.999999940395355224609375f : _12652;
    precise float _12655 = _12483 + (_7791);
    precise float _12656 = (-0.0f) - (((_12628 == 0.0f) || _8183) ? 0.0f : _12640);
    float _12657 = mad(_12656, _12510, mad(_12000, _7618, mad(_11980, _11703, (_11982 || (_11701 == 0.0f)) ? 0.0f : _11989)));
    precise float _12658 = (-0.0f) - (((_12632 == 0.0f) || _8183) ? 0.0f : _12644);
    float _12659 = mad(_12658, _12510, mad(_12000, _7608, mad(_11980, _11693, (_11982 || _11688) ? 0.0f : _11986)));
    float _12660 = frac(mad(float(int((spvBitfieldUExtract(_12255, _12554, min((16u & 31u), (32u - _12554))) + 1u) >> _12567)), _12398, -0.5f));
    float _12662 = (_12660 >= 1.0f) ? 0.999999940395355224609375f : _12660;
    precise float _12663 = (-0.0f) - (((_12636 == 0.0f) || _8183) ? 0.0f : _12648);
    float _12664 = mad(_12663, _12510, mad(_12000, _7602, mad(_11980, _11718, (_11982 || (_11720 == 0.0f)) ? 0.0f : _11981)));
    precise float _12665 = _12623 * _12607;
    precise float _12671 = _12659 * _12659;
    uint _12673 = (_12638 >> 23u) & 255u;
    bool _12677 = _12673 == 255u;
    bool _12678 = (_12638 & 8388607u) == 0u;
    uint _12683 = _12677 ? 9u : ((_12673 == 0u) ? (_12678 ? 6u : 7u) : 8u);
    float _12695 = clamp(mad(_12416, asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_12429 < _11819) ? 1852u : _12429), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_12438 < _11819) ? 1856u : _12438), 2147483584u) >> 2u) * 4 + 0))), 0.0f, 1.0f);
    precise float _12699 = 1.0f + floor(((_12623 == 0.0f) || (_12607 == 0.0f)) ? 0.0f : _12665);
    float _12701 = rsqrt(mad(_12664, _12664, mad(_12657, _12657, _12671)));
    precise float _12702 = _12657 * _12701;
    bool _12704 = _12701 == 0.0f;
    float _12706 = ((_12657 == 0.0f) || _12704) ? 0.0f : _12702;
    precise float _12707 = _12664 * _12701;
    float _12710 = ((_12664 == 0.0f) || _12704) ? 0.0f : _12707;
    precise float _12711 = _12426 - _12427;
    precise float _12712 = _12425 - _12428;
    precise float _12713 = _12427 - _12428;
    precise float _12714 = _12349 * _12425;
    bool _12715 = _12349 == 0.0f;
    precise float _12719 = _12711 - _12712;
    precise float _12720 = _12349 * _12713;
    precise float _12724 = (-0.0f) - _12349;
    precise float _12725 = (-0.0f) - (_12714);
    precise float _12727 = _12349 * _12712;
    float _12731 = mad(_12713, _12654, _12428);
    precise float _12732 = _12349 * _12719;
    precise float _12738 = _12426 - _12425;
    float _12739 = mad(_12732, _12654, _12727);
    precise float _12740 = _12390 * _12391;
    bool _12741 = _12390 == 0.0f;
    float _12744 = _12740;
    float _12745 = mad(mad(_12349, _12426, mad(_12724, _12713, _12725)), _12662, _12720);
    precise float _12747 = _12542 * _12639;
    bool _12749 = _12639 == 0.0f;
    precise float _12752 = _12387 * _12739;
    float _12756 = _12752;
    float _12757 = asfloat((((516u >> (((!_12678) && _12677) ? uint((_12638 & 4194304u) != 0u) : (((_12638 >> 31u) != 0u) ? (11u - _12683) : _12683))) & 1u) != 0u) ? (2147483647u & _12638) : _12638);
    precise float _12758 = _12757 * _12655;
    float _12763 = clamp(((_12757 == 0.0f) || (_12655 == 0.0f)) ? 0.0f : _12758, 0.0f, 1.0f);
    precise float _12764 = _12390 * _12745;
    float _12767 = _12764;
    precise float _12768 = mad(_12738, _12654, _12425) - _12731;
    precise float _12769 = _12524 * _12639;
    precise float _12773 = _12756 * _12756;
    precise float _12774 = _12533 * _12639;
    precise float _12779 = _12464 * _12699;
    precise float _12785 = _12659 * _12701;
    float _12788 = ((_12659 == 0.0f) || _12704) ? 0.0f : _12785;
    float _12789 = mad(asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12298 < _12297) ? 256u : _12298), 2147483584u) >> 2u) * 4 + 0)), mad(_12768, _12662, _12731), asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_12376 < _12297) ? 244u : _12376), 2147483584u) >> 2u) * 4 + 0)));
    float _12791 = rsqrt(mad(_12744, _12744, mad(_12767, _12767, _12773)));
    precise float _12792 = _12767 * _12791;
    bool _12794 = _12791 == 0.0f;
    float _12796 = ((_12767 == 0.0f) || _12794) ? 0.0f : _12792;
    precise float _12797 = _12756 * _12791;
    float _12800 = ((_12756 == 0.0f) || _12794) ? 0.0f : _12797;
    precise float _12801 = (-0.0f) - _12744;
    precise float _12802 = _12791 * _12801;
    float _12805 = (_12794 || (_12801 == 0.0f)) ? 0.0f : _12802;
    uint _13277;
    uint _13278;
    uint _13279;
    if (_12516 == 0u)
    {
        _13277 = 0u;
        _13278 = 0u;
        _13279 = 0u;
    }
    else
    {
        precise float _12806 = _554 - _12789;
        precise float _12807 = _12789 - _554;
        uint _12813;
        uint _12815;
        uint _12817;
        uint _13195;
        uint _13196;
        uint _13197;
        uint _12808 = 0u;
        uint _12810 = 0u;
        uint _12812 = 0u;
        uint _12814 = 0u;
        uint _12816 = 0u;
        float _12852;
        uint _12871;
        bool _13063;
        float _13071;
        float _13080;
        float _13089;
        float _13097;
        float _13106;
        float _13115;
        float _13124;
        float _13146;
        uint _13147;
        float _13148;
        uint _13149;
        float _13150;
        uint _13151;
        for (;;)
        {
            uint _12818 = _12810 * 144u;
            uint _12819 = _12818 + 128u;
            uint _12829 = asuint(asfloat(table_lists.Load<uint>((min((((_129 + 2656u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _12831 = (_12829 >> 31u) != 0u;
            uint _12834 = min((_12831 ? 606783u : _12829), 999999u);
            uint _12844 = _12831 ? (_12829 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_12829, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _12845 = _12819 + _12844;
            _12852 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12845 < _12844) ? _12819 : _12845), 2147483584u) >> 2u) * 4 + 0));
            uint _12853 = _12819 + 4u;
            uint _12854 = _12853 + _12844;
            float _12861 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12854 < _12844) ? _12853 : _12854), 2147483584u) >> 2u) * 4 + 0));
            uint _12862 = _12819 + 8u;
            uint _12863 = _12862 + _12844;
            _12871 = asuint(asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12863 < _12844) ? _12862 : _12863), 2147483584u) >> 2u) * 4 + 0)));
            uint _12872 = _12819 + 12u;
            uint _12873 = _12872 + _12844;
            uint _12882 = _12818 + _12844;
            uint _12890 = _12818 + 4u;
            uint _12891 = _12890 + _12844;
            uint _12899 = _12818 + 8u;
            uint _12900 = _12899 + _12844;
            uint _12908 = _12818 + 24u;
            uint _12909 = _12908 + _12844;
            float _12916 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12909 < _12844) ? _12908 : _12909), 2147483584u) >> 2u) * 4 + 0));
            uint _12917 = _12908 + 4u;
            uint _12918 = _12917 + _12844;
            precise float _12927 = _577 - asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12891 < _12844) ? _12890 : _12891), 2147483584u) >> 2u) * 4 + 0));
            precise float _12928 = _554 - asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12900 < _12844) ? _12899 : _12900), 2147483584u) >> 2u) * 4 + 0));
            precise float _12929 = _576 - asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12882 < _12844) ? _12818 : _12882), 2147483584u) >> 2u) * 4 + 0));
            uint _12930 = _12818 + 64u;
            precise float _12931 = (-0.0f) - _12927;
            uint _12933 = _12930 + _12844;
            uint _12941 = _12930 + 4u;
            uint _12942 = _12941 + _12844;
            uint _12950 = _12930 + 8u;
            uint _12951 = _12950 + _12844;
            precise float _12959 = _12861 * _12928;
            precise float _12964 = _12916 * _12929;
            uint _12969 = _12818 + 80u;
            uint _12970 = _12818 + 96u;
            float4 _12977 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12873 < _12844) ? _12872 : _12873), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(_7176), float2(_12964, mad(_12931, asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12918 < _12844) ? _12917 : _12918), 2147483584u) >> 2u) * 4 + 0)), 1.0f)), _12959);
            uint _12982 = _12969 + _12844;
            float _12989 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12982 < _12844) ? _12969 : _12982), 2147483584u) >> 2u) * 4 + 0));
            uint _12990 = _12969 + 4u;
            uint _12991 = _12990 + _12844;
            float _12998 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12991 < _12844) ? _12990 : _12991), 2147483584u) >> 2u) * 4 + 0));
            uint _12999 = _12969 + 8u;
            uint _13000 = _12999 + _12844;
            float _13007 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13000 < _12844) ? _12999 : _13000), 2147483584u) >> 2u) * 4 + 0));
            uint _13008 = _12818 + 112u;
            uint _13009 = _13008 + _12844;
            uint _13017 = _13008 + 4u;
            uint _13018 = _13017 + _12844;
            uint _13026 = _13008 + 8u;
            uint _13027 = _13026 + _12844;
            uint _13035 = _12970 + _12844;
            uint _13043 = _12970 + 4u;
            uint _13044 = _13043 + _12844;
            uint _13052 = _12970 + 8u;
            uint _13053 = _13052 + _12844;
            uint _13061 = _12818 + 36u;
            uint _13062 = _12818 + 52u;
            _13063 = _12871 != 1u;
            uint _13064 = _13062 + _12844;
            _13071 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13064 < _12844) ? _13062 : _13064), 2147483584u) >> 2u) * 4 + 0));
            uint _13072 = _13062 + 4u;
            uint _13073 = _13072 + _12844;
            _13080 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13073 < _12844) ? _13072 : _13073), 2147483584u) >> 2u) * 4 + 0));
            uint _13081 = _13062 + 8u;
            uint _13082 = _13081 + _12844;
            _13089 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13082 < _12844) ? _13081 : _13082), 2147483584u) >> 2u) * 4 + 0));
            uint _13090 = _13061 + _12844;
            _13097 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13090 < _12844) ? _13061 : _13090), 2147483584u) >> 2u) * 4 + 0));
            uint _13098 = _13061 + 4u;
            uint _13099 = _13098 + _12844;
            _13106 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13099 < _12844) ? _13098 : _13099), 2147483584u) >> 2u) * 4 + 0));
            uint _13107 = _13061 + 8u;
            uint _13108 = _13107 + _12844;
            _13115 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13108 < _12844) ? _13107 : _13108), 2147483584u) >> 2u) * 4 + 0));
            uint _13116 = _13061 + 12u;
            uint _13117 = _13116 + _12844;
            _13124 = asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13117 < _12844) ? _13116 : _13117), 2147483584u) >> 2u) * 4 + 0));
            precise float _13125 = _12977.x - asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12933 < _12844) ? _12930 : _12933), 2147483584u) >> 2u) * 4 + 0));
            precise float _13126 = _12977.z - asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12951 < _12844) ? _12950 : _12951), 2147483584u) >> 2u) * 4 + 0));
            precise float _13127 = _12977.y - asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_12942 < _12844) ? _12941 : _12942), 2147483584u) >> 2u) * 4 + 0));
            precise float _13128 = _13125 * _12989;
            precise float _13134 = _13127 * _12998;
            precise float _13140 = _13126 * _13007;
            _13146 = mad(clamp(_13134, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13018 < _12844) ? _13017 : _13018), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13044 < _12844) ? _13043 : _13044), 2147483584u) >> 2u) * 4 + 0)));
            _13147 = asuint(_13146);
            _13148 = mad(clamp(_13140, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13027 < _12844) ? _13026 : _13027), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13053 < _12844) ? _13052 : _13053), 2147483584u) >> 2u) * 4 + 0)));
            _13149 = asuint(_13148);
            _13150 = mad(clamp(_13128, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13009 < _12844) ? _13008 : _13009), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_12834).Load<uint>((min(((_13035 < _12844) ? _12970 : _13035), 2147483584u) >> 2u) * 4 + 0)));
            _13151 = asuint(_13150);
            if (_13063)
            {
                uint _16565;
                uint _16566;
                uint _16567;
                if (_12871 != 2u)
                {
                    _16565 = _13147;
                    _16566 = _13151;
                    _16567 = _13149;
                }
                else
                {
                    precise float _13171 = _13146 * _13146;
                    float _13173 = mad(_13148, _13148, mad(_13150, _13150, _13171));
                    float _13178 = asfloat((9.9999997473787516355514526367188e-05f < _13173) ? asuint(rsqrt(_13173)) : 0u);
                    precise float _13179 = _13178 * _13150;
                    bool _13180 = _13178 == 0.0f;
                    precise float _13185 = _13178 * _13146;
                    precise float _13190 = _13178 * _13148;
                    _16565 = asuint((_13180 || (_13146 == 0.0f)) ? 0.0f : _13185);
                    _16566 = asuint((_13180 || (_13150 == 0.0f)) ? 0.0f : _13179);
                    _16567 = asuint((_13180 || (_13148 == 0.0f)) ? 0.0f : _13190);
                }
                _13195 = _16565;
                _13196 = _16566;
                _13197 = _16567;
            }
            else
            {
                precise float _13152 = _13146 * _13146;
                float _13153 = mad(_13150, _13150, _13152);
                float _13158 = asfloat((9.9999997473787516355514526367188e-05f < _13153) ? asuint(rsqrt(_13153)) : 0u);
                precise float _13159 = _13158 * _13150;
                bool _13160 = _13158 == 0.0f;
                precise float _13165 = _13158 * _13146;
                _13195 = asuint((_13160 || (_13146 == 0.0f)) ? 0.0f : _13165);
                _13196 = asuint((_13160 || (_13150 == 0.0f)) ? 0.0f : _13159);
                _13197 = _13149;
            }
            precise float _13198 = _12806 - _13080;
            precise float _13199 = _13124 + _12807;
            float _13200 = asfloat(_13197);
            precise float _13201 = _13115 * _13200;
            float _13205 = _13201;
            uint _12811 = _12810 + 1u;
            precise float _13206 = _13198 * _13089;
            float _13211 = clamp(_13206, 0.0f, 1.0f);
            uint _13212 = asuint(_13211);
            precise float _13213 = _13199 * _13071;
            float _13218 = clamp(_13213, 0.0f, 1.0f);
            uint _13219 = asuint(_13218);
            precise float _13222 = _13097 * _13218;
            precise float _13235 = _13106 * _13211;
            precise float _13243 = 1.0f - ((((_13212 | _13219) & 2147483647u) == 0u) ? asfloat(_13212 & _13219) : max(_13211, _13218));
            float _13245 = asfloat((1.0f > _13211) ? 1065353216u : 0u);
            precise float _13246 = _12852 * _13245;
            float _13250 = _13246;
            precise float _13251 = _13205 * _13243;
            float _13256 = asfloat((0.0f < _13211) ? asuint(_13235) : asuint(_13222));
            float _13257 = asfloat(_13196);
            precise float _13258 = _13256 * _13257;
            bool _13259 = _13256 == 0.0f;
            float _13263 = asfloat(_13195);
            precise float _13264 = _13256 * _13263;
            _12813 = asuint(mad(_13251, _13250, asfloat(_12812)));
            _12817 = asuint(mad(_13258, _13250, asfloat(_12816)));
            _12815 = asuint(mad(_13264, _13250, asfloat(_12814)));
            uint _12809 = _12808 + 1u;
            if ((_12811 == _12516) || (_12809 >= 1048576u))
            {
                break;
            }
            else
            {
                _12808 = _12809;
                _12810 = _12811;
                _12812 = _12813;
                _12814 = _12815;
                _12816 = _12817;
                continue;
            }
        }
        _13277 = _12813;
        _13278 = _12815;
        _13279 = _12817;
    }
    precise float _13281 = asfloat(_13278) + (_12774);
    precise float _13283 = asfloat(_13279) + (_12769);
    precise float _13285 = asfloat(_13277) + (_12747);
    precise float _13286 = _12800 * _13281;
    precise float _13293 = (-0.0f) - mad(_12805, _13285, mad(_12796, _13283, _13286));
    float _13294 = mad(_12800, _13293, _13281);
    float _13295 = mad(_12796, _13293, _13283);
    float _13296 = mad(_12805, _13293, _13285);
    precise float _13297 = _13294 * _13294;
    float _13299 = mad(_13296, _13296, mad(_13295, _13295, _13297));
    bool _13300 = 0.001000000047497451305389404296875f < _13299;
    precise float _13302 = _13283 * _13283;
    float _13305 = _13300 ? rsqrt(_13299) : 0.0f;
    precise float _13310 = _13305 * _13295;
    bool _13311 = _13305 == 0.0f;
    float _13315 = _13300 ? ((_13311 || (_13295 == 0.0f)) ? 0.0f : _13310) : _13295;
    precise float _13316 = _13305 * _13294;
    float _13320 = _13300 ? ((_13311 || (_13294 == 0.0f)) ? 0.0f : _13316) : _13294;
    float _13322 = _13300 ? sqrt(_13300 ? mad(_13285, _13285, _13300 ? mad(_13281, _13281, _13300 ? _13302 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
    precise float _13323 = _13315 * _13322;
    bool _13325 = _13322 == 0.0f;
    precise float _13329 = _13320 * _13322;
    precise float _13334 = 4.0f * _12763;
    bool _13335 = _12763 == 0.0f;
    float _13336 = _13334;
    precise float _13338 = _12789 - _554;
    precise float _13339 = (_13300 ? (((_13315 == 0.0f) || _13325) ? 0.0f : _13323) : 0.0f) - _13283;
    precise float _13340 = (_13300 ? (((_13320 == 0.0f) || _13325) ? 0.0f : _13329) : 0.0f) - _13281;
    precise float _13341 = 0.25f * _12358;
    float _13343 = _13341;
    float _13344 = floor(_13336);
    precise float _13345 = 1.0f / (((_12464 == 0.0f) || (_12699 == 0.0f)) ? 0.0f : _12779);
    precise float _13352 = 0.25f * _13344;
    float _13354 = _13352;
    uint _13355 = asuint(_13354);
    float _13364 = (((1036831949u | _13355) & 2147483647u) == 0u) ? asfloat(1036831949u & _13355) : max(0.100000001490116119384765625f, _13354);
    uint _13365 = 224u + _12297;
    uint _13373 = 228u + _12297;
    float _13381 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_13373 < _12297) ? 228u : _13373), 2147483584u) >> 2u) * 4 + 0));
    uint _13382 = 232u + _12297;
    float _13390 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_13382 < _12297) ? 232u : _13382), 2147483584u) >> 2u) * 4 + 0));
    uint _13391 = 1868u + _11819;
    float _13399 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13391 < _11819) ? 1868u : _13391), 2147483584u) >> 2u) * 4 + 0));
    uint _13400 = 1872u + _11819;
    uint _13409 = 1876u + _11819;
    uint _13418 = 1880u + _11819;
    float _13426 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13418 < _11819) ? 1880u : _13418), 2147483584u) >> 2u) * 4 + 0));
    uint _13427 = 1884u + _11819;
    uint _13436 = 1888u + _11819;
    uint _13445 = 1892u + _11819;
    float _13453 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13445 < _11819) ? 1892u : _13445), 2147483584u) >> 2u) * 4 + 0));
    uint _13454 = 1896u + _11819;
    precise float _13463 = _13343 * _13364;
    float _13467 = _13463;
    precise float _13468 = asfloat(heap_ByteAddressBuffer(_12287).Load<uint>((min(((_13365 < _12297) ? 224u : _13365), 2147483584u) >> 2u) * 4 + 0)) + _13338;
    precise float _13469 = _13468 * _13381;
    float _13474 = clamp(_13469, 0.0f, 1.0f);
    precise float _13475 = _13390 * _13474;
    float _13479 = _13475;
    float _13482 = mad(_13467, mad(_13479, _13340, _13281), _577);
    float _13483 = mad(_13467, mad(_13479, _13339, _13283), _576);
    precise float _13484 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13400 < _11819) ? 1872u : _13400), 2147483584u) >> 2u) * 4 + 0)) - _13399;
    precise float _13485 = _13483 * _13345;
    bool _13487 = _13345 == 0.0f;
    precise float _13490 = _13482 * _13345;
    float _13495 = mad(_13484, clamp(((asuint(_13336) & 2147483647u) == 0u) ? _13336 : max(_13336, _13336), 0.0f, 1.0f), _13399);
    uint _13506 = min(asuint(asfloat(table_lists.Load<uint>((min((((_129 + 4384u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
    uint _13509 = min(66u, 2047u);
    float4 _13514 = heap_Texture2D_float4(_13506).SampleLevel(heap_sampler(_13509), float2(((_13483 == 0.0f) || _13487) ? 0.0f : _13485, ((_13482 == 0.0f) || _13487) ? 0.0f : _13490), 0.0f);
    float _13518 = _13514.z;
    float _13519 = asfloat(((-0.0f) >= _8193) ? 1065353216u : 3212836864u);
    precise float _13520 = _13519 - _8193;
    precise float _13521 = _12095 * _13519;
    bool _13522 = _12095 == 0.0f;
    bool _13523 = _13519 == 0.0f;
    float _13525 = (_13522 || _13523) ? 0.0f : _13521;
    precise float _13526 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13409 < _11819) ? 1876u : _13409), 2147483584u) >> 2u) * 4 + 0)) + _13495;
    precise float _13527 = 1.0f / _13520;
    precise float _13528 = _12095 * _13525;
    precise float _13532 = _12082 * _13527;
    float _13535 = (_12084 || (_13527 == 0.0f)) ? 0.0f : _13532;
    precise float _13537 = _12095 * _13535;
    float _13540 = (_13522 || (_13535 == 0.0f)) ? 0.0f : _13537;
    precise float _13541 = _13540 * _13519;
    precise float _13545 = (-0.0f) - _13519;
    float _13547 = mad(_13514.x, 2.0f, -1.0f);
    float _13548 = mad(_13514.y, 2.0f, -1.0f);
    precise float _13549 = _13526 * _13518;
    bool _13551 = _13518 == 0.0f;
    precise float _13555 = _13495 * _13518;
    float _13559 = clamp(((_13495 == 0.0f) || _13551) ? 0.0f : _13555, 0.0f, 1.0f);
    precise float _13560 = _13453 * _13547;
    bool _13561 = _13453 == 0.0f;
    float _13564 = (_13561 || (_13547 == 0.0f)) ? 0.0f : _13560;
    precise float _13565 = _13453 * _13548;
    float _13568 = (_13561 || (_13548 == 0.0f)) ? 0.0f : _13565;
    float _13571 = mad(mad(_13535, _12082, _13545), _13568, mad(((_13540 == 0.0f) || _13523) ? 0.0f : _13541, _13564, _12082));
    precise float _13572 = clamp(((_13526 == 0.0f) || _13551) ? 0.0f : _13549, 0.0f, 1.0f) - _13559;
    float _13574 = mad(_13568, _13540, mad(_13564, mad((_13522 || (_13525 == 0.0f)) ? 0.0f : _13528, _13527, -1.0f), _12095));
    precise float _13575 = _13571 * _13571;
    precise float _13576 = 1.0f / _13572;
    uint _13577 = asuint(_13576);
    float _13578 = mad(_12082, _13568, mad(_13564, _13525, _12109));
    uint _13583 = (_13577 >> 23u) & 255u;
    bool _13587 = _13583 == 255u;
    bool _13588 = (_13577 & 8388607u) == 0u;
    uint _13593 = _13587 ? 9u : ((_13583 == 0u) ? (_13588 ? 6u : 7u) : 8u);
    float _13604 = rsqrt(mad(_13578, _13578, mad(_13574, _13574, _13575)));
    precise float _13605 = _12177 - _13559;
    float _13607 = asfloat((((516u >> (((!_13588) && _13587) ? uint((_13577 & 4194304u) != 0u) : (((_13577 >> 31u) != 0u) ? (11u - _13593) : _13593))) & 1u) != 0u) ? (2147483647u & _13577) : _13577);
    precise float _13608 = _13607 * _13605;
    float _13613 = clamp(((_13607 == 0.0f) || (_13605 == 0.0f)) ? 0.0f : _13608, 0.0f, 1.0f);
    precise float _13614 = (-0.0f) - _12788;
    precise float _13616 = (-0.0f) - _12706;
    precise float _13618 = (-0.0f) - _12710;
    precise float _13620 = 1.0f / asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13436 < _11819) ? 1888u : _13436), 2147483584u) >> 2u) * 4 + 0));
    uint _13621 = asuint(_13620);
    float _13622 = mad(mad(_13571, _13604, _13614), _13613, _12788);
    float _13623 = mad(mad(_13574, _13604, _13616), _13613, _12706);
    float _13624 = mad(mad(_13578, _13604, _13618), _13613, _12710);
    precise float _13625 = _13622 * _13622;
    uint _13628 = (_13621 >> 23u) & 255u;
    bool _13632 = _13628 == 255u;
    bool _13633 = (_13621 & 8388607u) == 0u;
    uint _13638 = _13632 ? 9u : ((_13628 == 0u) ? (_13633 ? 6u : 7u) : 8u);
    float _13652 = asfloat((((516u >> (((!_13633) && _13632) ? uint((_13621 & 4194304u) != 0u) : (((_13621 >> 31u) != 0u) ? (11u - _13638) : _13638))) & 1u) != 0u) ? (2147483647u & _13621) : _13621);
    precise float _13653 = _13652 * _12763;
    float _13657 = clamp(((_13652 == 0.0f) || _13335) ? 0.0f : _13653, 0.0f, 1.0f);
    float _13658 = rsqrt(mad(_13624, _13624, mad(_13623, _13623, _13625)));
    precise float _13659 = _13657 * _12695;
    bool _13661 = _12695 == 0.0f;
    float _13663 = _13659;
    precise float _13664 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13427 < _11819) ? 1884u : _13427), 2147483584u) >> 2u) * 4 + 0)) - _13426;
    float _13667 = mad(_13663, mad(_13622, _13658, _13614), _12788);
    float _13669 = mad(_13663, mad(_13623, _13658, _13616), _12706);
    precise float _13670 = _13667 * _13667;
    float _13671 = mad(_13663, mad(_13624, _13658, _13618), _12710);
    precise float _13672 = (-0.25f) + _12763;
    precise float _13675 = 1.33333337306976318359375f * _13672;
    float _13681 = mad(_13664, clamp(_13675, 0.0f, 1.0f), _13426);
    float _13682 = rsqrt(mad(_13671, _13671, mad(_13669, _13669, _13670)));
    precise float _13683 = _12416 - _11845;
    precise float _13684 = _12014 * _13683;
    float _13688 = clamp((_12016 || (_13683 == 0.0f)) ? 0.0f : _13684, 0.0f, 1.0f);
    precise float _13689 = _13681 * _13613;
    bool _13691 = _13613 == 0.0f;
    precise float _13694 = _13669 * _13682;
    bool _13696 = _13682 == 0.0f;
    float _13698 = ((_13669 == 0.0f) || _13696) ? 0.0f : _13694;
    uint _13699 = asuint(_13698);
    precise float _13700 = _13667 * _13682;
    float _13703 = ((_13667 == 0.0f) || _13696) ? 0.0f : _13700;
    uint _13704 = asuint(_13703);
    precise float _13705 = _13671 * _13682;
    float _13708 = ((_13671 == 0.0f) || _13696) ? 0.0f : _13705;
    uint _13709 = asuint(_13708);
    uint _13712;
    if (_12004)
    {
        precise float _13710 = 1.0f / _12024;
        _13712 = asuint(_13710);
    }
    else
    {
        _13712 = _12025;
    }
    precise float _13713 = _11870 - _13688;
    float _13714 = asfloat(_13712);
    precise float _13715 = _13713 * _13714;
    float _13719 = ((_13713 == 0.0f) || (_13714 == 0.0f)) ? 0.0f : _13715;
    bool _13720 = _11870 > _13688;
    precise float _13721 = _13719 + _13688;
    precise float _13723 = _11870 * _13688;
    float _13727 = _13720 ? (_13723) : _13713;
    precise float _13728 = 1.0f / (_13720 ? _13721 : _13719);
    float _13729 = _13720 ? _13728 : _13719;
    precise float _13730 = _13727 * _13729;
    float _13735 = _13720 ? (((_13727 == 0.0f) || (_13729 == 0.0f)) ? 0.0f : _13730) : _13719;
    bool _13736 = !_13720;
    precise float _13737 = 1.00000095367431640625f - _13688;
    precise float _13739 = (-1.0f) + _13688;
    float _13740 = _13736 ? _13739 : _13671;
    precise float _13741 = (_13736 ? _13737 : _13727) - _13735;
    float _13743 = _13736 ? _12061 : _13727;
    precise float _13744 = 1.0f / (_13736 ? _13741 : _13735);
    precise float _13746 = _13743 * _13740;
    float _13753 = _13736 ? mad(_13736 ? (((_13743 == 0.0f) || (_13740 == 0.0f)) ? 0.0f : _13746) : _13727, _13736 ? _13744 : _13735, 1.0f) : _13735;
    precise float _13755 = _12082 * _13703;
    precise float _13759 = _12272 + _12272;
    float _13760 = clamp(_13759, 0.0f, 1.0f);
    float _13761 = mad(_13518, 2.0f, -1.0f);
    precise float _13767 = _12123 + (_13689);
    precise float _13769 = (-0.0f) - _12763;
    precise float _13770 = 10.0f * _13769;
    precise float _13773 = (_13770) + 1.0f;
    float _13774 = clamp(_13773, 0.0f, 1.0f);
    precise float _13775 = _13761 * _12695;
    float _13778 = ((_13761 == 0.0f) || _13661) ? 0.0f : _13775;
    float _13779 = mad(_12080, clamp(((asuint(_13753) & 2147483647u) == 0u) ? _13753 : max(_13753, _13753), 0.0f, 1.0f), _11827);
    float _13780 = mad(_12109, _13708, mad(_12095, _13698, (_12084 || (_13703 == 0.0f)) ? 0.0f : _13755));
    uint _13781 = asuint(_13780);
    precise float _13782 = _13779 * _13767;
    uint _13794 = 1912u + _11819;
    uint _13803 = 1916u + _11819;
    uint _13812 = 1920u + _11819;
    float _13820 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13812 < _11819) ? 1920u : _13812), 2147483584u) >> 2u) * 4 + 0));
    uint _13821 = 1924u + _11819;
    float _13829 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13821 < _11819) ? 1924u : _13821), 2147483584u) >> 2u) * 4 + 0));
    precise float _13830 = 1.0f / ((((1043451567u | _13781) & 2147483647u) == 0u) ? asfloat(1043451567u & _13781) : max(0.17363999783992767333984375f, _13780));
    precise float _13831 = (-0.0f) - _12182;
    float _13833 = mad(mad(((_13779 == 0.0f) || (_13767 == 0.0f)) ? 0.0f : _13782, _13830, _13831), _12695, _12182);
    uint _13834 = asuint(_13833);
    float _13836 = clamp(mad(asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13794 < _11819) ? 1912u : _13794), 2147483584u) >> 2u) * 4 + 0)), _12416, asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13803 < _11819) ? 1916u : _13803), 2147483584u) >> 2u) * 4 + 0))), 0.0f, 1.0f);
    precise float _13837 = _13836 * _13760;
    float _13841 = _13837;
    precise float _13842 = _13778 * _13613;
    float _13845 = ((_13778 == 0.0f) || _13691) ? 0.0f : _13842;
    precise float _13846 = _13841 * _13774;
    float _13850 = _13846;
    float _13852 = clamp(mad(asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13454 < _11819) ? 1896u : _13454), 2147483584u) >> 2u) * 4 + 0)), _13845, _12177), 0.0f, 1.0f);
    uint _13853 = asuint(_13852);
    precise float _13856 = _13820 * _13850;
    float _13860 = _13856;
    bool _13861 = 0.0f < _13852;
    bool _13862 = 0.0f < _13860;
    uint _14235;
    uint _14236;
    uint _14237;
    uint _14238;
    uint _14239;
    if (_13862 ? (!_13861) : true)
    {
        _14235 = _13834;
        _14236 = _13853;
        _14237 = _13709;
        _14238 = _13704;
        _14239 = _13699;
    }
    else
    {
        uint _13866 = 0u & 31u;
        uint _13879 = (12616645u * ((asuint(TEXCOORD_3.y) << 8u) >> 8u)) + 1013904223u;
        uint _13883 = (12616645u * ((asuint(TEXCOORD_3.z) << 8u) >> 8u)) + 1013904223u;
        uint _13884 = 1520u + _11819;
        uint _13895 = 0u & 31u;
        uint _13900 = 1013904223u + (spvBitfieldUExtract(asuint(asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_13884 < _11819) ? 1520u : _13884), 2147483584u) >> 2u) * 4 + 0))), _13895, min((24u & 31u), (32u - _13895))) * spvBitfieldUExtract(12616645u, _13866, min((24u & 31u), (32u - _13866))));
        uint _13906 = (((_13879 << 8u) >> 8u) * ((_13900 << 8u) >> 8u)) + ((12616645u * ((asuint(TEXCOORD_3.x) << 8u) >> 8u)) + 1013904223u);
        uint _13908 = (_13906 << 8u) >> 8u;
        uint _13912 = (_13908 * ((_13883 << 8u) >> 8u)) + _13879;
        uint _13915 = (_13912 << 8u) >> 8u;
        uint _13923 = (_13915 * ((((_13908 * _13915) + _13883) << 8u) >> 8u)) + _13900;
        float _13937 = float(16777215u & ((((((_13912 >> 12u) ^ _13912) << 8u) >> 8u) * ((((_13923 >> 12u) ^ _13923) << 8u) >> 8u)) + ((_13906 >> 12u) ^ _13906)));
        precise float _13938 = 5.9604644775390625e-08f * _13937;
        float _13941 = _13938;
        precise float _13942 = _13829 * _12272;
        float _13946 = _13942;
        uint _13947 = uint(int(mad(6.0f, _12272, 2.0f)));
        uint _14054;
        uint _14055;
        uint _14056;
        uint _14057;
        if (int(0u) < int(_13947))
        {
            uint _13951 = asuint(_12109);
            precise float _13959 = 1.0f / float(int(_13947));
            precise float _13960 = 1.0f / ((((981668463u | _13951) & 2147483647u) == 0u) ? asfloat(981668463u & _13951) : max(0.001000000047497451305389404296875f, _12109));
            uint _14052;
            int _16547;
            uint _16553;
            uint _13961 = 0u;
            uint _13963 = _13947;
            uint _13964;
            uint _13972;
            uint _13986;
            uint _13988;
            uint _14049;
            bool _14050;
            for (;;)
            {
                _13964 = 4294967295u + _13963;
                precise float _13966 = float(int(_13964)) + _13941;
                precise float _13967 = _13966 * _13959;
                float _13971 = ((_13966 == 0.0f) || (_13959 == 0.0f)) ? 0.0f : _13967;
                _13972 = asuint(_13971);
                precise float _13973 = _13971 * _13946;
                float _13977 = ((_13971 == 0.0f) || (_13946 == 0.0f)) ? 0.0f : _13973;
                precise float _13978 = _13971 * _13971;
                precise float _13979 = _13977 * _13960;
                float _13983 = ((_13977 == 0.0f) || (_13960 == 0.0f)) ? 0.0f : _13979;
                precise float _13984 = _13978 * _13978;
                float _13985 = mad(_13983, _12095, TEXCOORD_3.x);
                _13986 = asuint(_13985);
                float _13987 = mad(_13983, _12082, TEXCOORD_3.y);
                _13988 = asuint(_13987);
                precise float _13989 = 0.039999999105930328369140625f * _13984;
                float _13991 = _13989;
                precise float _13992 = _13985 - _455;
                precise float _13993 = _13987 - _456;
                precise float _13994 = 0.5f * _13992;
                precise float _13997 = 0.5f * _13993;
                float4 _14001 = heap_Texture2D_float4(_13506).SampleLevel(heap_sampler(_13509), float2(_13994, _13997), 0.0f);
                precise float _14005 = (-0.5f) + _14001.x;
                precise float _14006 = (-0.5f) + _14001.y;
                precise float _14008 = mad(_13991, _14005, _13992) * 2.0f;
                precise float _14010 = mad(_13991, _14006, _13993) * 2.0f;
                precise float _14015 = 1.0f / mad(_13984, -0.5f, 1.0f);
                uint _14016 = asuint(_14015);
                uint _14019 = (_14016 >> 23u) & 255u;
                bool _14023 = _14019 == 255u;
                bool _14024 = (_14016 & 8388607u) == 0u;
                uint _14029 = _14023 ? 9u : ((_14019 == 0u) ? (_14024 ? 6u : 7u) : 8u);
                float _14041 = mad(-0.5f, _13984, heap_Texture2D_float4(_13506).SampleLevel(heap_sampler(_13509), float2(_14008, _14010), 0.0f).z);
                float _14042 = asfloat((((516u >> (((!_14024) && _14023) ? uint((_14016 & 4194304u) != 0u) : (((_14016 >> 31u) != 0u) ? (11u - _14029) : _14029))) & 1u) != 0u) ? (2147483647u & _14016) : _14016);
                precise float _14043 = _14042 * _14041;
                float _14048 = clamp(((_14042 == 0.0f) || (_14041 == 0.0f)) ? 0.0f : _14043, 0.0f, 1.0f);
                _14049 = asuint(_14048);
                _14050 = 0.5f < _14048;
                if (_14050)
                {
                    _16547 = 0;
                    _16553 = _4002;
                    break;
                }
                bool _14051 = int(2u) > int(_13963);
                _14052 = _14051 ? 3212836864u : _13972;
                if (_14051)
                {
                    _16547 = 1;
                    _16553 = _14052;
                    break;
                }
                else
                {
                    uint _13962 = _13961 + 1u;
                    if (_13962 < 1048576u)
                    {
                        _13961 = _13962;
                        _13963 = _13964;
                        continue;
                    }
                    else
                    {
                        _16547 = 2;
                        _16553 = _14052;
                        break;
                    }
                }
            }
            uint _16561;
            uint _16562;
            uint _16563;
            uint _16564;
            switch (_16547)
            {
                case 0:
                {
                    _16561 = _13972;
                    _16562 = _14049;
                    _16563 = _13988;
                    _16564 = _13986;
                    break;
                }
                case 1:
                {
                    _16561 = _16553;
                    _16562 = _14049;
                    _16563 = _13988;
                    _16564 = _13986;
                    break;
                }
                case 2:
                {
                    discard;
                    return;
                }
                default:
                {
                    _16561 = _4002;
                    _16562 = _4002;
                    _16563 = _4002;
                    _16564 = _4002;
                    break;
                }
            }
            _14054 = _16561;
            _14055 = _16562;
            _14056 = _16563;
            _14057 = _16564;
        }
        else
        {
            _14054 = 3212836864u;
            _14055 = 0u;
            _14056 = 0u;
            _14057 = 0u;
        }
        float _14058 = asfloat(_14054);
        uint _16556;
        uint _16557;
        uint _16558;
        uint _16559;
        uint _16560;
        if (0.0f <= _14058)
        {
            float _14060 = asfloat(_14056);
            precise float _14061 = 0.0005000000237487256526947021484375f + _14060;
            precise float _14063 = _14060 - _456;
            precise float _14064 = _13946 * _13860;
            bool _14066 = _13860 == 0.0f;
            float _14068 = _14064;
            precise float _14069 = _14061 - _456;
            float _14070 = asfloat(_14057);
            precise float _14071 = 0.0005000000237487256526947021484375f + _14070;
            precise float _14072 = _14070 - _455;
            precise float _14073 = 0.5f * _14063;
            precise float _14076 = _14068 * _14058;
            precise float _14081 = 0.5f * _14069;
            precise float _14084 = _14071 - _455;
            precise float _14085 = 0.5f * _14072;
            precise float _14088 = 0.5f * _14084;
            uint _14091 = 1928u + _11819;
            float _14099 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_14091 < _11819) ? 1928u : _14091), 2147483584u) >> 2u) * 4 + 0));
            float4 _14101 = heap_Texture2D_float4(_13506).SampleLevel(heap_sampler(_13509), float2(_14085, _14081), 0.0f);
            float4 _14105 = heap_Texture2D_float4(_13506).SampleLevel(heap_sampler(_13509), float2(_14088, _14073), 0.0f);
            precise float _14109 = _14058 * _14058;
            precise float _14110 = _14109 * _14109;
            precise float _14111 = 0.039999999105930328369140625f * _14110;
            float _14113 = _14111;
            precise float _14114 = (-0.5f) + _14101.x;
            precise float _14115 = (-0.5f) + _14101.y;
            precise float _14116 = (-0.5f) + _14105.y;
            precise float _14118 = mad(_14113, _14114, _14072) * 2.0f;
            precise float _14120 = mad(_14113, _14115, _14069) * 2.0f;
            precise float _14121 = (-0.5f) + _14105.x;
            precise float _14123 = mad(_14113, _14116, _14063) * 2.0f;
            precise float _14128 = mad(_14113, _14121, _14084) * 2.0f;
            precise float _14133 = 1.0f / mad(_14110, -0.5f, 1.0f);
            uint _14134 = asuint(_14133);
            uint _14137 = (_14134 >> 23u) & 255u;
            bool _14141 = _14137 == 255u;
            bool _14142 = (_14134 & 8388607u) == 0u;
            uint _14147 = _14141 ? 9u : ((_14137 == 0u) ? (_14142 ? 6u : 7u) : 8u);
            float _14161 = mad(-0.5f, _14110, heap_Texture2D_float4(_13506).SampleLevel(heap_sampler(_13509), float2(_14118, _14120), 0.0f).z);
            float _14162 = asfloat(((((516u >> (((!_14142) && _14141) ? uint((_14134 & 4194304u) != 0u) : (((_14134 >> 31u) != 0u) ? (11u - _14147) : _14147))) & 1u) != 0u) && (_13862 && _13861)) ? (2147483647u & _14134) : _14134);
            precise float _14163 = _14162 * _14161;
            bool _14164 = _14162 == 0.0f;
            float _14169 = mad(-0.5f, _14110, heap_Texture2D_float4(_13506).SampleLevel(heap_sampler(_13509), float2(_14128, _14123), 0.0f).z);
            precise float _14170 = _14162 * _14169;
            float _14175 = asfloat(_14055);
            precise float _14176 = _14175 - clamp((_14164 || (_14161 == 0.0f)) ? 0.0f : _14163, 0.0f, 1.0f);
            precise float _14177 = _14175 - clamp((_14164 || (_14169 == 0.0f)) ? 0.0f : _14170, 0.0f, 1.0f);
            precise float _14178 = _14099 * _14176;
            bool _14179 = _14099 == 0.0f;
            float _14182 = (_14179 || (_14176 == 0.0f)) ? 0.0f : _14178;
            precise float _14183 = _14099 * _14177;
            float _14186 = (_14179 || (_14177 == 0.0f)) ? 0.0f : _14183;
            precise float _14187 = _14182 * _14182;
            precise float _14188 = _14182 * _13860;
            float _14192 = mad(_14186, _14186, _14187);
            precise float _14193 = _14186 * _13860;
            precise float _14198 = 1.0f - sqrt(_14192);
            precise float _14200 = _14198 * _13860;
            float _14204 = rsqrt(mad(_14198, _14198, _14192));
            float _14205 = mad(((_14182 == 0.0f) || _14066) ? 0.0f : _14188, _14204, _13703);
            float _14206 = mad(((_14186 == 0.0f) || _14066) ? 0.0f : _14193, _14204, _13698);
            float _14207 = mad(((_14198 == 0.0f) || _14066) ? 0.0f : _14200, _14204, _13708);
            precise float _14208 = 0.100000001490116119384765625f - _13852;
            precise float _14209 = _14205 * _14205;
            precise float _14213 = (-0.0f) - _13833;
            float _14218 = rsqrt(mad(_14207, _14207, mad(_14206, _14206, _14209)));
            precise float _14219 = _14207 * _14218;
            bool _14221 = _14218 == 0.0f;
            precise float _14225 = _14205 * _14218;
            precise float _14230 = _14206 * _14218;
            _16556 = asuint(mad(mad(((_14068 == 0.0f) || (_14058 == 0.0f)) ? 0.0f : _14076, _12144, _14213), _13860, _13833));
            _16557 = asuint(mad(_13860, _14208, _13852));
            _16558 = asuint(((_14207 == 0.0f) || _14221) ? 0.0f : _14219);
            _16559 = asuint(((_14205 == 0.0f) || _14221) ? 0.0f : _14225);
            _16560 = asuint(((_14206 == 0.0f) || _14221) ? 0.0f : _14230);
        }
        else
        {
            _16556 = _13834;
            _16557 = _13853;
            _16558 = _13709;
            _16559 = _13704;
            _16560 = _13699;
        }
        _14235 = _16556;
        _14236 = _16557;
        _14237 = _16558;
        _14238 = _16559;
        _14239 = _16560;
    }
    uint _14240 = 1932u + _11819;
    uint _14249 = 1936u + _11819;
    float _14259 = clamp(mad(_12416, asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_14240 < _11819) ? 1932u : _14240), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_14249 < _11819) ? 1936u : _14249), 2147483584u) >> 2u) * 4 + 0))), 0.0f, 1.0f);
    uint _14561;
    uint _14562;
    uint _14563;
    if ((0.0f < _14259) || (0.0f > _14259))
    {
        precise float _14263 = _576 + _554;
        precise float _14264 = _577 + _554;
        float _14265 = asfloat(_14237);
        uint _14268 = 1940u + _11819;
        float _14276 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_14268 < _11819) ? 1940u : _14268), 2147483584u) >> 2u) * 4 + 0));
        uint _14277 = 1944u + _11819;
        float _14285 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_14277 < _11819) ? 1944u : _14277), 2147483584u) >> 2u) * 4 + 0));
        uint _14286 = asuint(_14285);
        uint _14287 = 1948u + _11819;
        float _14295 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_14287 < _11819) ? 1948u : _14287), 2147483584u) >> 2u) * 4 + 0));
        uint _14296 = 1952u + _11819;
        float _14304 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_14296 < _11819) ? 1952u : _14296), 2147483584u) >> 2u) * 4 + 0));
        precise float _14305 = 1.0f / _14285;
        uint _14306 = asuint(_14305);
        uint _14308 = (_14286 & 8388607u) | 8388608u;
        precise float _14320 = asfloat(_14306 & 2147483647u) * asfloat(_14286 & 2139095040u);
        precise float _14321 = _14320 * 1.1920928955078125e-07f;
        precise float _14323 = float(int(_14308 * ((_14306 & 8388607u) | 8388608u))) * _14321;
        uint _14326 = _14306 - uint(int(round(_14323)));
        uint _14330 = (_14308 * ((_14326 & 8388607u) | 8388608u)) << 1u;
        float _14339 = asfloat(((((_14286 >> 23u) & 255u) - 1u) <= 250u) ? ((_14326 - uint(int(_14330) > int(_14308))) + uint(int(_14330) < int(-_14308))) : _14306);
        precise float _14340 = _14276 * _12416;
        bool _14341 = _14276 == 0.0f;
        float _14343 = (_14341 || _12621) ? 0.0f : _14340;
        precise float _14344 = _14343 * _14339;
        precise float _14350 = 1.0f + floor(((_14343 == 0.0f) || (_14339 == 0.0f)) ? 0.0f : _14344);
        precise float _14351 = _14276 * _14350;
        precise float _14355 = 1.0f / ((_14341 || (_14350 == 0.0f)) ? 0.0f : _14351);
        precise float _14356 = _14263 * _14355;
        bool _14358 = _14355 == 0.0f;
        precise float _14361 = _14264 * _14355;
        float4 _14366 = heap_Texture2D_float4(_13506).SampleLevel(heap_sampler(_13509), float2(((_14263 == 0.0f) || _14358) ? 0.0f : _14356, ((_14264 == 0.0f) || _14358) ? 0.0f : _14361), 0.0f);
        float _14369 = _14366.y;
        float _14370 = _14366.z;
        float _14371 = asfloat((0.0f <= _14265) ? 1065353216u : 3212836864u);
        precise float _14372 = _14371 + _14265;
        float _14373 = asfloat(_14239);
        precise float _14374 = _14371 * _14373;
        bool _14375 = _14371 == 0.0f;
        bool _14376 = _14373 == 0.0f;
        float _14378 = (_14375 || _14376) ? 0.0f : _14374;
        precise float _14379 = 1.0f / _14372;
        precise float _14380 = _14378 * _14373;
        bool _14381 = _14378 == 0.0f;
        float _14384 = asfloat(_14238);
        precise float _14385 = _14379 * _14384;
        float _14389 = ((_14379 == 0.0f) || (_14384 == 0.0f)) ? 0.0f : _14385;
        float _14390 = mad((_14381 || _14376) ? 0.0f : _14380, _14379, -1.0f);
        precise float _14391 = _14389 * _14373;
        float _14394 = ((_14389 == 0.0f) || _14376) ? 0.0f : _14391;
        precise float _14395 = (-0.0f) - _14371;
        float _14396 = mad(_14389, _14384, _14395);
        precise float _14397 = _12095 * _14390;
        bool _14398 = _14390 == 0.0f;
        precise float _14401 = _12095 * _14394;
        bool _14402 = _14394 == 0.0f;
        precise float _14405 = _14394 * _14371;
        float _14407 = (_14402 || _14375) ? 0.0f : _14405;
        precise float _14408 = _12095 * _14373;
        float _14414 = mad(_14384, _12109, mad(_14396, _12082, (_13522 || _14402) ? 0.0f : _14401));
        float _14415 = mad(_14378, _12109, mad(_14407, _12082, (_13522 || _14398) ? 0.0f : _14397));
        float _14416 = mad(_14265, _12109, mad(_14384, _12082, (_13522 || _14376) ? 0.0f : _14408));
        precise float _14417 = _14414 * _14414;
        float _14420 = rsqrt(mad(_14416, _14416, mad(_14415, _14415, _14417)));
        precise float _14421 = _14420 * _14414;
        bool _14422 = _14420 == 0.0f;
        float _14425 = (_14422 || (_14414 == 0.0f)) ? 0.0f : _14421;
        precise float _14426 = _14420 * _14415;
        precise float _14430 = _14420 * _14416;
        float _14433 = (_14422 || (_14416 == 0.0f)) ? 0.0f : _14430;
        precise float _14435 = _14370 * _14259;
        float _14439 = ((_14370 == 0.0f) || (_14259 == 0.0f)) ? 0.0f : _14435;
        precise float _14440 = _14369 - trunc(_14369);
        precise float _14442 = _14440 - round(_14440);
        float _14444 = (_14440 == 0.0f) ? _14440 : _14442;
        precise float _14445 = _14444 * 6.283185482025146484375f;
        float _14448 = abs(_14444);
        float _14450 = (_14448 == 0.5f) ? 0.0f : sin(_14445);
        float _14453 = (_14448 == 0.25f) ? 0.0f : cos(_14445);
        precise float _14454 = _14450 * _14425;
        bool _14455 = _14450 == 0.0f;
        float _14459 = mad(_14453, (_14422 || (_14415 == 0.0f)) ? 0.0f : _14426, (_14455 || (_14425 == 0.0f)) ? 0.0f : _14454);
        precise float _14460 = _14459 * _14459;
        precise float _14462 = 1.0f / mad(_14433, _14433, _14460);
        precise float _14463 = _14460 * _14462;
        precise float _14468 = (-0.0f) - _14460;
        float _14470 = mad(mad(_14468, _14462, 1.0f), _14366.x, ((_14460 == 0.0f) || (_14462 == 0.0f)) ? 0.0f : _14463);
        precise float _14472 = asfloat(_14236) - _14295;
        precise float _14473 = 1.0f - _14470;
        float _14474 = sqrt(_14470);
        float _14475 = sqrt(_14473);
        precise float _14476 = _14475 * _14453;
        bool _14477 = _14475 == 0.0f;
        float _14480 = (_14477 || (_14453 == 0.0f)) ? 0.0f : _14476;
        precise float _14481 = _14475 * _14450;
        float _14483 = (_14477 || _14455) ? 0.0f : _14481;
        precise float _14484 = _14480 * _14407;
        bool _14485 = _14480 == 0.0f;
        precise float _14489 = _14480 * _14390;
        precise float _14492 = _14480 * _14378;
        precise float _14496 = (-0.0f) - _14295;
        precise float _14497 = 1.0f / _14496;
        uint _14498 = asuint(_14497);
        float _14501 = mad(_14474, _14384, mad(_14483, _14396, (_14485 || (_14407 == 0.0f)) ? 0.0f : _14484));
        float _14502 = mad(_14474, _14373, mad(_14483, _14394, (_14485 || _14398) ? 0.0f : _14489));
        float _14503 = mad(_14474, _14265, mad(_14483, _14384, (_14485 || _14381) ? 0.0f : _14492));
        precise float _14504 = _14501 * _14501;
        uint _14507 = (_14498 >> 23u) & 255u;
        bool _14511 = _14507 == 255u;
        bool _14512 = (_14498 & 8388607u) == 0u;
        uint _14517 = _14511 ? 9u : ((_14507 == 0u) ? (_14512 ? 6u : 7u) : 8u);
        float _14531 = asfloat((((516u >> (((!_14512) && _14511) ? uint((_14498 & 4194304u) != 0u) : (((_14498 >> 31u) != 0u) ? (11u - _14517) : _14517))) & 1u) != 0u) ? (2147483647u & _14498) : _14498);
        precise float _14532 = _14531 * _14472;
        float _14537 = clamp(((_14531 == 0.0f) || (_14472 == 0.0f)) ? 0.0f : _14532, 0.0f, 1.0f);
        float _14538 = rsqrt(mad(_14503, _14503, mad(_14502, _14502, _14504)));
        precise float _14539 = _14439 * _14537;
        float _14543 = ((_14439 == 0.0f) || (_14537 == 0.0f)) ? 0.0f : _14539;
        precise float _14544 = _14304 * _14543;
        float _14548 = ((_14304 == 0.0f) || (_14543 == 0.0f)) ? 0.0f : _14544;
        precise float _14549 = (-0.0f) - _14373;
        precise float _14551 = (-0.0f) - _14384;
        precise float _14553 = (-0.0f) - _14265;
        _14561 = asuint(mad(mad(_14538, _14503, _14553), _14548, _14265));
        _14562 = asuint(mad(mad(_14538, _14501, _14551), _14548, _14384));
        _14563 = asuint(mad(mad(_14538, _14502, _14549), _14548, _14373));
    }
    else
    {
        _14561 = _14237;
        _14562 = _14238;
        _14563 = _14239;
    }
    precise float _14564 = 50.0f * _7805;
    bool _14566 = _7805 == 0.0f;
    precise float _14569 = (-0.0f) - clamp(_14564, 0.0f, 1.0f);
    precise float _14571 = 0.5f * _7805;
    float _14573 = asfloat(_14561);
    float _14580 = (((_7603 | _14561) & 2147483647u) == 0u) ? asfloat(_7603 & _14561) : max(_7602, _14573);
    float _14581 = mad(mad(_14569, _7714, 1.0f), 0.60000002384185791015625f, 0.4000000059604644775390625f);
    uint _14593 = asuint(asfloat(table_lists.Load<uint>((min((((_129 + 1600u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _14595 = (_14593 >> 31u) != 0u;
    uint _14598 = min((_14595 ? 606783u : _14593), 999999u);
    uint _14608 = _14595 ? (_14593 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_14593, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _14609 = 800u + _14608;
    float _14617 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14609 < _14608) ? 800u : _14609), 2147483584u) >> 2u) * 4 + 0));
    uint _14618 = 384u + _14608;
    uint _14626 = 388u + _14608;
    uint _14635 = 392u + _14608;
    uint _14644 = 396u + _14608;
    uint _14653 = 400u + _14608;
    uint _14661 = 404u + _14608;
    float _14669 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14661 < _14608) ? 404u : _14661), 2147483584u) >> 2u) * 4 + 0));
    uint _14670 = 408u + _14608;
    uint _14679 = 412u + _14608;
    uint _14691 = min((_472 + 464u), 2147483584u) >> 2u;
    float3 _14701 = asfloat(heap_ByteAddressBuffer(_473).Load3(_14691 * 4 + 0));
    float _14702 = _14701.x;
    uint _14704 = asuint(_14701.y);
    float _14705 = _14701.z;
    precise float _14706 = _14617 * _576;
    bool _14707 = _14617 == 0.0f;
    float _14710 = _14706;
    precise float _14711 = _14617 * _577;
    float _14714 = _14711;
    precise float _14717 = _14705 * _14710;
    bool _14718 = _14705 == 0.0f;
    precise float _14722 = _14705 * _14714;
    precise float _14726 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14670 < _14608) ? 408u : _14670), 2147483584u) >> 2u) * 4 + 0)) - _14669;
    float4 _14741 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_129 + 4192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_7176), float2(mad(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14626 < _14608) ? 388u : _14626), 2147483584u) >> 2u) * 4 + 0)), _576, asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14644 < _14608) ? 396u : _14644), 2147483584u) >> 2u) * 4 + 0))), mad(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14635 < _14608) ? 392u : _14635), 2147483584u) >> 2u) * 4 + 0)), _577, asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14653 < _14608) ? 400u : _14653), 2147483584u) >> 2u) * 4 + 0)))), 0.0f);
    float _14743 = _14741.x;
    uint _14754 = min(asuint(asfloat(table_lists.Load<uint>((min((((_129 + 4256u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
    precise float _14762 = asfloat(_6665) - COLOR_2.w;
    float _14765 = mad(_8180, _14762, COLOR_2.w);
    uint _14777;
    if (_14704 != 4785u)
    {
        _14777 = 0u;
    }
    else
    {
        precise float _14770 = (-0.125f) + _14765;
        precise float _14772 = 8.0f * _14770;
        _14777 = asuint(clamp(_14772, 0.0f, 1.0f));
    }
    float _14778 = asfloat(_14777);
    float _14779 = mad(_14778, 2.0f, -1.0f);
    precise float _14781 = 20.0f * _14743;
    float _14784 = clamp(_14781, 0.0f, 1.0f);
    precise float _14785 = 0.5f - (_14571);
    bool _14788 = (_7335 < 0.0f) || (_7335 > 0.0f);
    float _14792 = ((asuint(_14779) & 2147483647u) == 0u) ? 0.0f : max(0.0f, _14779);
    precise float _14793 = _14702 * _14765;
    bool _14794 = _14702 == 0.0f;
    bool _14795 = _14765 == 0.0f;
    uint _14799 = 500u + _14608;
    uint _14809 = 504u + _14608;
    uint _14819 = 536u + _14608;
    float _14827 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14819 < _14608) ? 536u : _14819), 2147483584u) >> 2u) * 4 + 0));
    uint _14828 = 540u + _14608;
    float _14836 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14828 < _14608) ? 540u : _14828), 2147483584u) >> 2u) * 4 + 0));
    uint _14837 = 544u + _14608;
    uint _14845 = asuint(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14837 < _14608) ? 544u : _14837), 2147483584u) >> 2u) * 4 + 0)));
    uint _14846 = 548u + _14608;
    uint _14855 = asuint(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14846 < _14608) ? 548u : _14846), 2147483584u) >> 2u) * 4 + 0)));
    uint _14856 = 764u + _14608;
    float _14864 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14856 < _14608) ? 764u : _14856), 2147483584u) >> 2u) * 4 + 0));
    uint _14865 = 768u + _14608;
    float _14873 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14865 < _14608) ? 768u : _14865), 2147483584u) >> 2u) * 4 + 0));
    uint _14874 = 772u + _14608;
    uint _14883 = 776u + _14608;
    float _14891 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14883 < _14608) ? 776u : _14883), 2147483584u) >> 2u) * 4 + 0));
    uint _14892 = 780u + _14608;
    float _14900 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14892 < _14608) ? 780u : _14892), 2147483584u) >> 2u) * 4 + 0));
    uint _14901 = 784u + _14608;
    float _14909 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14901 < _14608) ? 784u : _14901), 2147483584u) >> 2u) * 4 + 0));
    precise float _14913 = (-0.0f) - spvUnpackHalf2x16(asuint(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14799 < _14608) ? 500u : _14799), 2147483584u) >> 2u) * 4 + 0))) >> 16u).x;
    float _14914 = mad(_14573, 1.0f, _14913);
    precise float _14917 = 1.0f - _14836;
    float2 _14920 = spvUnpackHalf2x16(_14845 & 65535u);
    float _14921 = _14920.x;
    float2 _14924 = spvUnpackHalf2x16((_14845 >> 16u) & 65535u);
    float _14925 = _14924.x;
    float4 _14941 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_129 + 3136u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_13509), float2(mad(_14827, _576, 0.5f), mad(_14827, _577, 0.5f)), 0.0f);
    float _14943 = _14941.x;
    float _14945 = _14941.y;
    precise float _14947 = 1.0f / _14917;
    uint _14948 = asuint(_14947);
    precise float _14949 = 1.0f - _14864;
    precise float _14950 = 1.0f - _14873;
    precise float _14951 = _14580 - _14864;
    precise float _14952 = _14580 - _14873;
    float2 _14955 = spvUnpackHalf2x16(_14855 & 65535u);
    float _14956 = _14955.x;
    precise float _14958 = 1.0f / _14950;
    uint _14959 = asuint(_14958);
    float2 _14961 = spvUnpackHalf2x16((_14855 >> 16u) & 65535u);
    float _14962 = _14961.x;
    precise float _14964 = 5.0f * _14914;
    float _14968 = clamp(_14964, 0.0f, 1.0f);
    uint _14971 = (_14948 >> 23u) & 255u;
    bool _14975 = _14971 == 255u;
    bool _14976 = (_14948 & 8388607u) == 0u;
    uint _14981 = _14975 ? 9u : ((_14971 == 0u) ? (_14976 ? 6u : 7u) : 8u);
    precise float _14992 = 1.0f / _14949;
    uint _14993 = asuint(_14992);
    precise float _14994 = _14909 * _14785;
    float _14999 = clamp(_14994, 0.0f, 1.0f);
    uint _15000 = asuint(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14809 < _14608) ? 504u : _14809), 2147483584u) >> 2u) * 4 + 0))) >> 16u;
    precise float _15003 = (-0.0f) - spvUnpackHalf2x16(_15000).x;
    float _15004 = mad(0.503921568393707275390625f, 1.0f, _15003);
    uint _15009 = (_14959 >> 23u) & 255u;
    bool _15013 = _15009 == 255u;
    bool _15014 = (_14959 & 8388607u) == 0u;
    uint _15019 = _15013 ? 9u : ((_15009 == 0u) ? (_15014 ? 6u : 7u) : 8u);
    uint _15032 = (_14993 >> 23u) & 255u;
    bool _15036 = _15032 == 255u;
    bool _15037 = (_14993 & 8388607u) == 0u;
    uint _15042 = _15036 ? 9u : ((_15032 == 0u) ? (_15037 ? 6u : 7u) : 8u);
    float _15055 = asfloat((((516u >> (((!_15014) && _15013) ? uint((_14959 & 4194304u) != 0u) : (((_14959 >> 31u) != 0u) ? (11u - _15019) : _15019))) & 1u) != 0u) ? (2147483647u & _14959) : _14959);
    precise float _15056 = _15055 * _14952;
    float _15061 = clamp(((_15055 == 0.0f) || (_14952 == 0.0f)) ? 0.0f : _15056, 0.0f, 1.0f);
    float _15065 = asfloat((((516u >> (((!_15037) && _15036) ? uint((_14993 & 4194304u) != 0u) : (((_14993 >> 31u) != 0u) ? (11u - _15042) : _15042))) & 1u) != 0u) ? (2147483647u & _14993) : _14993);
    precise float _15066 = _15065 * _14951;
    float _15071 = clamp(((_15065 == 0.0f) || (_14951 == 0.0f)) ? 0.0f : _15066, 0.0f, 1.0f);
    uint _15072 = asuint(_15071);
    precise float _15073 = _14999 * _15061;
    bool _15074 = _14999 == 0.0f;
    float _15077 = _15073;
    uint _15078 = asuint(_15077);
    float _15085 = (((_15072 | _15078) & 2147483647u) == 0u) ? asfloat(_15072 & _15078) : max(_15071, _15077);
    float _15086 = min(_14945, _14921);
    float _15100 = min(_14943, _14956);
    float _15113 = ((((asuint(_14943) & 2147483647u) > 2139095040u) || ((asuint(_14956) & 2147483647u) > 2139095040u)) || ((asuint(_14962) & 2147483647u) > 2139095040u)) ? min(_15100, _14962) : max(_15100, min(max(_14943, _14956), _14962));
    precise float _15114 = (((((asuint(_14945) & 2147483647u) > 2139095040u) || ((asuint(_14921) & 2147483647u) > 2139095040u)) || ((asuint(_14925) & 2147483647u) > 2139095040u)) ? min(_15086, _14925) : max(_15086, min(max(_14945, _14921), _14925))) - _14836;
    precise float _15115 = _14968 * _15113;
    float _15119 = _15115;
    float _15120 = asfloat((((516u >> (((!_14976) && _14975) ? uint((_14948 & 4194304u) != 0u) : (((_14948 >> 31u) != 0u) ? (11u - _14981) : _14981))) & 1u) != 0u) ? (2147483647u & _14948) : _14948);
    precise float _15121 = _15120 * _15114;
    float _15126 = clamp(((_15120 == 0.0f) || (_15114 == 0.0f)) ? 0.0f : _15121, 0.0f, 1.0f);
    precise float _15127 = _15119 * _15004;
    bool _15129 = _15004 == 0.0f;
    precise float _15134 = _14792 * _15126;
    precise float _15139 = _15126 * _15126;
    uint _15140 = _14788 ? 0u : asuint(_15127);
    float _15141 = mad(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14618 < _14608) ? 384u : _14618), 2147483584u) >> 2u) * 4 + 0)), _15134, mad(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14679 < _14608) ? 412u : _14679), 2147483584u) >> 2u) * 4 + 0)), mad(heap_Texture2D_float4(_14754).SampleLevel(heap_sampler(_13509), float2(_14717, _14722), 0.0f).x, 2.0f, -1.0f), mad(_14726, _14743, _14669)));
    precise float _15142 = (-0.0f) - _15126;
    precise float _15144 = _15141 * _14784;
    float _15149 = clamp(_15144, 0.0f, 1.0f);
    float _15150 = mad(mad(_15142, _15126, sqrt(_15126)), _14778, _15139);
    precise float _15151 = _15150 * _15149;
    float _15155 = ((_15150 == 0.0f) || (_15149 == 0.0f)) ? 0.0f : _15151;
    precise float _15156 = _15155 * _15085;
    uint _15162 = _14788 ? 0u : asuint(((_15155 == 0.0f) || (_15085 == 0.0f)) ? 0.0f : _15156);
    uint _15250;
    uint _15251;
    if (4785u == _14704)
    {
        precise float _15163 = (-0.25f) + _14765;
        precise float _15164 = 1.33333337306976318359375f * _15163;
        float _15167 = clamp(_15164, 0.0f, 1.0f);
        precise float _15168 = _14702 * _15167;
        uint _15172 = asuint(_15168);
        uint _16554;
        uint _16555;
        if (0.125f >= _14765)
        {
            precise float _15175 = 8.0f * _14765;
            float _15177 = clamp(_15175, 0.0f, 1.0f);
            uint _15178 = asuint(_15177);
            precise float _15179 = (-1.0f) + _15177;
            uint _15180 = 860u + _14608;
            uint _15189 = asuint(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_15180 < _14608) ? 860u : _15180), 2147483584u) >> 2u) * 4 + 0)));
            float2 _15191 = spvUnpackHalf2x16(_15189 >> 16u);
            float _15192 = _15191.x;
            float _15197 = mad(_15179, 1.0f, spvUnpackHalf2x16(_15189).x);
            precise float _15205 = 1.0f / spvUnpackHalf2x16(_15189 & 65535u).x;
            uint _15206 = asuint(_15205);
            uint _15209 = (_15206 >> 23u) & 255u;
            bool _15213 = _15209 == 255u;
            bool _15214 = (_15206 & 8388607u) == 0u;
            uint _15219 = _15213 ? 9u : ((_15209 == 0u) ? (_15214 ? 6u : 7u) : 8u);
            float _15231 = asfloat((((516u >> (((!_15214) && _15213) ? uint((_15206 & 4194304u) != 0u) : (((_15206 >> 31u) != 0u) ? (11u - _15219) : _15219))) & 1u) != 0u) ? (2147483647u & _15206) : _15206);
            precise float _15232 = _15231 * _15197;
            float _15239 = clamp(mad(heap_Texture2D_float4(_14754).SampleLevel(heap_sampler(_13509), float2(mad(_15192, _576, 0.0f), mad(_15192, _577, 0.0f)), 0.0f).x, clamp(((_15231 == 0.0f) || (_15197 == 0.0f)) ? 0.0f : _15232, 0.0f, 1.0f), _15177), 0.0f, 1.0f);
            uint _15240 = asuint(_15239);
            _16554 = asuint((((_15178 | _15240) & 2147483647u) == 0u) ? asfloat(_15178 & _15240) : max(_15177, _15239));
            _16555 = _15172;
        }
        else
        {
            _16554 = 1065353216u;
            _16555 = _15172;
        }
        _15250 = _16554;
        _15251 = _16555;
    }
    else
    {
        _15250 = 1065353216u;
        _15251 = asuint(_14793);
    }
    precise float _15252 = 1.0f - _14900;
    precise float _15257 = _7602 - _14900;
    precise float _15258 = 1.0f / _15252;
    uint _15259 = asuint(_15258);
    precise float _15260 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_14874 < _14608) ? 772u : _14874), 2147483584u) >> 2u) * 4 + 0)) + clamp(mad(_7602, 64.0f, -63.0f), 0.0f, 1.0f);
    float _15261 = asfloat(_14562);
    precise float _15262 = _7608 - _15261;
    float _15263 = asfloat(_14563);
    precise float _15264 = _7618 - _15263;
    precise float _15265 = _15260 * _14891;
    float _15270 = clamp(((_15260 == 0.0f) || (_14891 == 0.0f)) ? 0.0f : _15265, 0.0f, 1.0f);
    uint _15271 = asuint(_15270);
    precise float _15272 = _7602 - _14573;
    uint _15275 = (_15259 >> 23u) & 255u;
    bool _15279 = _15275 == 255u;
    bool _15280 = (_15259 & 8388607u) == 0u;
    uint _15285 = _15279 ? 9u : ((_15275 == 0u) ? (_15280 ? 6u : 7u) : 8u);
    uint _15296 = 836u + _14608;
    uint _15305 = 840u + _14608;
    uint _15314 = 852u + _14608;
    uint _15323 = asuint(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_15314 < _14608) ? 852u : _15314), 2147483584u) >> 2u) * 4 + 0)));
    uint _15324 = 856u + _14608;
    uint _15333 = asuint(asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_15324 < _14608) ? 856u : _15324), 2147483584u) >> 2u) * 4 + 0)));
    uint _15334 = 824u + _14608;
    float _15342 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_15334 < _14608) ? 824u : _15334), 2147483584u) >> 2u) * 4 + 0));
    uint _15343 = 828u + _14608;
    uint _15352 = 832u + _14608;
    uint _15362 = 352u + _14608;
    float _15369 = asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_15362 < _14608) ? 352u : _15362), 2147483584u) >> 2u) * 4 + 0));
    uint _15370 = asuint(_15369);
    uint _15371 = 12u + _7330;
    uint _15379 = asuint(asfloat(heap_ByteAddressBuffer(_7320).Load<uint>((min(((_15371 < _7330) ? 12u : _15371), 2147483584u) >> 2u) * 4 + 0)));
    float _15380 = asfloat((((516u >> (((!_15280) && _15279) ? uint((_15259 & 4194304u) != 0u) : (((_15259 >> 31u) != 0u) ? (11u - _15285) : _15285))) & 1u) != 0u) ? (2147483647u & _15259) : _15259);
    precise float _15381 = _15380 * _15257;
    float _15386 = clamp(((_15380 == 0.0f) || (_15257 == 0.0f)) ? 0.0f : _15381, 0.0f, 1.0f);
    uint _15395 = asuint(asfloat(table_lists.Load<uint>((min((((_104 + 160u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _15397 = (_15395 >> 31u) != 0u;
    uint _15400 = min((_15397 ? 606783u : _15395), 999999u);
    uint _15410 = _15397 ? (_15395 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_15395, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _15411 = 68u + _15410;
    float _15418 = asfloat(heap_ByteAddressBuffer(_15400).Load<uint>((min(((_15411 < _15410) ? 68u : _15411), 2147483584u) >> 2u) * 4 + 0));
    uint _15419 = 72u + _15410;
    float _15426 = asfloat(heap_ByteAddressBuffer(_15400).Load<uint>((min(((_15419 < _15410) ? 72u : _15419), 2147483584u) >> 2u) * 4 + 0));
    precise float _15427 = _14999 * _15386;
    float _15430 = _15427;
    uint _15431 = asuint(_15430);
    float _15438 = (((_15271 | _15431) & 2147483647u) == 0u) ? asfloat(_15271 & _15431) : max(_15270, _15430);
    precise float _15439 = 1.0f / asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_15305 < _14608) ? 840u : _15305), 2147483584u) >> 2u) * 4 + 0));
    precise float _15445 = (-0.0f) - spvUnpackHalf2x16(_15333).x;
    float _15447 = asfloat(_15251);
    precise float _15448 = _15447 - asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_15352 < _14608) ? 832u : _15352), 2147483584u) >> 2u) * 4 + 0));
    precise float _15449 = _15447 - asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_15343 < _14608) ? 828u : _15343), 2147483584u) >> 2u) * 4 + 0));
    precise float _15450 = 1.0f / asfloat(heap_ByteAddressBuffer(_14598).Load<uint>((min(((_15296 < _14608) ? 836u : _15296), 2147483584u) >> 2u) * 4 + 0));
    precise float _15451 = 1.0f / mad(spvUnpackHalf2x16(_15333 >> 16u).x, 1.0f, _15445);
    uint _15452 = asuint(_15451);
    precise float _15453 = _15448 * _15439;
    float2 _15462 = spvUnpackHalf2x16(_15323);
    float _15463 = _15462.x;
    precise float _15464 = (-0.0f) - _15463;
    precise float _15466 = _15449 * _15450;
    float _15472 = mad(clamp(((_15448 == 0.0f) || (_15439 == 0.0f)) ? 0.0f : _15453, 0.0f, 1.0f), 1.0f, _15445);
    float2 _15474 = spvUnpackHalf2x16(_15323 & 65535u);
    float _15475 = _15474.x;
    uint _15476 = asuint(_15475);
    uint _15479 = (_15452 >> 23u) & 255u;
    bool _15483 = _15479 == 255u;
    bool _15484 = (_15452 & 8388607u) == 0u;
    uint _15489 = _15483 ? 9u : ((_15479 == 0u) ? (_15484 ? 6u : 7u) : 8u);
    float _15500 = mad(mad(spvUnpackHalf2x16(_15323 >> 16u).x, 1.0f, _15464), clamp(((_15449 == 0.0f) || (_15450 == 0.0f)) ? 0.0f : _15466, 0.0f, 1.0f), _15463);
    uint _15501 = asuint(_15500);
    float _15510 = clamp((((_15476 | _15501) & 2147483647u) == 0u) ? asfloat(_15476 & _15501) : max(_15475, _15500), 0.0f, 1.0f);
    float _15512 = asfloat((((516u >> (((!_15484) && _15483) ? uint((_15452 & 4194304u) != 0u) : (((_15452 >> 31u) != 0u) ? (11u - _15489) : _15489))) & 1u) != 0u) ? (2147483647u & _15452) : _15452);
    precise float _15513 = _15512 * _15472;
    float _15518 = clamp(((_15512 == 0.0f) || (_15472 == 0.0f)) ? 0.0f : _15513, 0.0f, 1.0f);
    precise float _15519 = _15004 * _15510;
    float _15522 = _15519;
    uint _15523 = asuint(_15522);
    uint _15524 = QuadReadAcrossX(0u);
    precise float _15525 = _15342 * _15518;
    float _15530 = clamp(_15525, 0.0f, 1.0f);
    uint _15531 = 1520u + _11819;
    float _15547 = (((_15140 | _15523) & 2147483647u) == 0u) ? asfloat(_15140 & _15523) : max(asfloat(_15140), _15522);
    precise float _15548 = (-0.0f) - _15004;
    float _15550 = mad(mad(_15510, _15548, _15530), _15530, _15522);
    precise float _15551 = _15438 * _15550;
    float _15555 = _15551;
    uint _15556 = asuint(_15555);
    float _15564 = (((_15162 | _15556) & 2147483647u) == 0u) ? asfloat(_15162 & _15556) : max(asfloat(_15162), _15555);
    float _15567 = float(_15379 & 255u);
    float _15571 = asfloat(_15250);
    uint _15573 = _15250 | asuint(_15564);
    float _15577 = ((_15573 & 2147483647u) == 0u) ? asfloat(_15573) : min(_15571, _15564);
    precise float _15580 = 0.0039215688593685626983642578125f * _15567;
    float _15583 = _15580;
    float _15586 = float(((asuint(asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_15531 < _11819) ? 1520u : _15531), 2147483584u) >> 2u) * 4 + 0))) + 19u) & 63u) & 255u);
    bool _15587 = (1u & (_15379 >> 11u)) == 1u;
    precise float _15590 = _15547 * _15571;
    float _15595 = clamp(_15590, 0.0f, 1.0f);
    uint _15596 = asuint(_15595);
    precise float _15597 = _15583 * _15004;
    precise float _15602 = _15577 * _14581;
    float _15606 = ((_15577 == 0.0f) || (_14581 == 0.0f)) ? 0.0f : _15602;
    uint _15607 = asuint(_15606);
    float _15608 = mad(5.588237762451171875f, _15586, gl_FragCoord.y);
    precise float _15610 = mad(_15577, _14581, -0.503921568393707275390625f) + spvUnpackHalf2x16(_15000 & 65535u).x;
    precise float _15611 = _15610 * 2.0f;
    float _15612 = clamp(_15611, 0.0f, 1.0f);
    uint _15614 = _15587 ? 0u : asuint(_15597);
    float _15622 = clamp((((_15596 | _15607) & 2147483647u) == 0u) ? asfloat(_15596 & _15607) : max(_15595, _15606), 0.0f, 1.0f);
    uint _15623 = asuint(_15622);
    uint _15624 = _15587 ? asuint(_15583) : 0u;
    float _15625 = mad(_15612, _15262, _15261);
    float _15626 = mad(_15612, _15264, _15263);
    float _15627 = mad(_15612, _15272, _14573);
    precise float _15628 = 0.005837149918079376220703125f * _15608;
    float _15639 = (((_15623 | _15614) & 2147483647u) == 0u) ? asfloat(_15623 & _15614) : max(_15622, asfloat(_15614));
    precise float _15640 = _15625 * _15625;
    precise float _15652 = 1.0f / TEXCOORD_14.w;
    precise float _15653 = (-0.0f) - _15639;
    precise float _15654 = 10.0f * _15653;
    precise float _15657 = (_15654) + 1.0f;
    uint _15659 = QuadReadAcrossY(_15524);
    float _15660 = frac(mad(0.067110560834407806396484375f, mad(5.588237762451171875f, _15586, gl_FragCoord.x), _15628));
    float _15662 = (_15660 >= 1.0f) ? 0.999999940395355224609375f : _15660;
    precise float _15664 = (-0.0f) - clamp(_15657, 0.0f, 1.0f);
    float _15665 = mad(_15664, (((_15370 | _15624) & 2147483647u) == 0u) ? asfloat(_15370 & _15624) : max(_15369, asfloat(_15624)), _15639);
    precise float _15668 = 52.98291778564453125f * _15662;
    float _15672 = rsqrt(mad(_15627, _15627, mad(_15626, _15626, _15640)));
    precise float _15673 = TEXCOORD_14.x * _15652;
    bool _15675 = _15652 == 0.0f;
    precise float _15678 = TEXCOORD_14.y * _15652;
    precise float _15683 = _15418 * 0.5f;
    precise float _15686 = _15426 * 0.5f;
    float _15689 = min(_15665, -1.0f);
    float _15697 = frac(_15668);
    float _15699 = (_15697 >= 1.0f) ? 0.999999940395355224609375f : _15697;
    precise float _15700 = _15626 * _15672;
    bool _15702 = _15672 == 0.0f;
    float _15704 = ((_15626 == 0.0f) || _15702) ? 0.0f : _15700;
    uint _15705 = asuint(_15704);
    precise float _15706 = _15625 * _15672;
    float _15709 = ((_15625 == 0.0f) || _15702) ? 0.0f : _15706;
    uint _15710 = asuint(_15709);
    precise float _15711 = _15627 * _15672;
    float _15714 = ((_15627 == 0.0f) || _15702) ? 0.0f : _15711;
    uint _15715 = asuint(_15714);
    uint _15735;
    bool _15736;
    if (_15524 != (-_15659))
    {
        _15735 = uint(0.0f < asfloat(_14236));
        _15736 = 0u != _12228;
    }
    else
    {
        precise float _15720 = asfloat(QuadReadAcrossX(_14236)) + asfloat(_14236);
        uint _15722 = QuadReadAcrossX(_12228) + _12228;
        precise float _15726 = _15720 + asfloat(QuadReadAcrossY(asuint(_15720)));
        _15735 = uint(0.0f < _15726);
        _15736 = _15722 != (-QuadReadAcrossY(_15722));
    }
    uint _15740 = QuadReadLaneAt(_15705, 0u);
    uint _15741 = QuadReadLaneAt(_15705, 1u);
    uint _15742 = QuadReadLaneAt(_15705, 2u);
    precise float _15745 = abs(_15709) + abs(_15704);
    uint _15746 = QuadReadLaneAt(_15715, 0u);
    uint _15747 = QuadReadLaneAt(_15715, 1u);
    uint _15748 = QuadReadLaneAt(_15715, 2u);
    precise float _15751 = _15745 + abs(_15714);
    precise float _15752 = 1.0f / _15751;
    float _15754 = asfloat(QuadReadLaneAt(_15710, 0u));
    precise float _15755 = asfloat(QuadReadLaneAt(_15710, 1u)) - _15754;
    precise float _15757 = asfloat(QuadReadLaneAt(_15710, 2u)) - _15754;
    uint _15758 = 1568u + _11819;
    float _15768 = asfloat(_15740);
    precise float _15769 = asfloat(_15741) - _15768;
    precise float _15770 = _15755 * _15755;
    precise float _15772 = asfloat(_15742) - _15768;
    precise float _15773 = _15757 * _15757;
    float _15775 = asfloat(_15746);
    precise float _15776 = asfloat(_15747) - _15775;
    precise float _15778 = asfloat(_15748) - _15775;
    precise float _15780 = (-0.0f) - _15752;
    precise float _15781 = _15714 * _15780;
    uint _15787 = asuint(clamp(((_15714 == 0.0f) || (_15780 == 0.0f)) ? 0.0f : _15781, 0.0f, 1.0f));
    precise float _15789 = _15704 * _15752;
    bool _15791 = _15752 == 0.0f;
    precise float _15794 = _15709 * _15752;
    precise float _15801 = mad(_15778, _15778, mad(_15772, _15772, _15773)) + mad(_15776, _15776, mad(_15769, _15769, _15770));
    uint _15802 = _15787 ^ 2147483648u;
    precise float _15806 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_15758 < _11819) ? 1568u : _15758), 2147483584u) >> 2u) * 4 + 0)) + 1.0f;
    precise float _15807 = 0.15915493667125701904296875f * _15801;
    float _15810 = _15807;
    bool _15814 = 0u != _15735;
    precise float _15815 = _15810 * _15806;
    float _15819 = ((_15810 == 0.0f) || (_15806 == 0.0f)) ? 0.0f : _15815;
    uint _15828 = 1043878380u | asuint(_15819);
    uint _15835 = uint(mad(2047.5f, mad(_15704, _15752, asfloat((0.0f <= (((_15704 == 0.0f) || _15791) ? 0.0f : _15789)) ? _15787 : _15802)), 2047.5f));
    float _15836 = sqrt(((_15828 & 2147483647u) == 0u) ? asfloat(_15828) : min(0.180000007152557373046875f, _15819));
    uint _15839 = (uint(mad(2047.5f, mad(_15709, _15752, asfloat((0.0f <= (((_15709 == 0.0f) || _15791) ? 0.0f : _15794)) ? _15787 : _15802)), 2047.5f)) << 12u) | _15835;
    float _15841 = float(_15835 & 255u);
    precise float _15842 = _15836 + clamp(mad(asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_12466 < _11819) ? 1900u : _12466), 2147483584u) >> 2u) * 4 + 0)), _13845, clamp(mad(((_11717 == 0.0f) || (_11754 == 0.0f)) ? 0.0f : _11755, mad(_11659.z, _8048, mad(_11659.w, _8177, mad(_11659.x, _8039, _11709))), mad(_8180, asfloat(_6664), asfloat(_11584))), 0.0f, 1.0f)), 0.0f, 1.0f);
    float _15845 = float((_15839 >> 8u) & 255u);
    float _15848 = float((_15839 >> 16u) & 255u);
    precise float _15849 = 0.0039215688593685626983642578125f * _15841;
    float _15851 = _15849;
    uint _15852 = asuint(_15851);
    precise float _15853 = 0.0039215688593685626983642578125f * _15845;
    float _15855 = _15853;
    uint _15856 = asuint(_15855);
    precise float _15857 = 0.0039215688593685626983642578125f * _15848;
    float _15859 = _15857;
    uint _15860 = asuint(_15859);
    precise float _15861 = 1.0f - _15842;
    float _15862 = clamp(_15861, 0.0f, 1.0f);
    uint _15863 = asuint(_15862);
    uint _15864 = _15814 ? _14236 : 0u;
    uint _15906;
    uint _15907;
    if (0u != uint(_15736))
    {
        float _15866 = asfloat(_14236);
        precise float _15867 = (-0.066666670143604278564453125f) + _15866;
        float _15875 = _15814 ? clamp(mad(0.13333334028720855712890625f, _15699, _15814 ? _15867 : _15836), 0.0f, 1.0f) : _15836;
        precise float _15876 = 15.0f * _15875;
        float _15880 = _15814 ? (_15876) : _15866;
        uint _15881 = asuint(_15880);
        uint _15886 = _15814 ? (((_15814 ? uint(_15880) : _15881) << 4u) | _12228) : _15881;
        float _15890 = _15814 ? float(_15886 & 255u) : asfloat(_15886);
        precise float _15891 = 0.0039215688593685626983642578125f * _15890;
        bool _15896 = !_15814;
        float _15898 = _15896 ? float(_12228) : _15890;
        precise float _15901 = 0.0039215688593685626983642578125f * _15898;
        _15906 = _15896 ? 26u : (_15814 ? 27u : 0u);
        _15907 = asuint(_15896 ? (_15901) : (_15814 ? (_15891) : asfloat(_15864)));
    }
    else
    {
        _15906 = _15814 ? 5u : 0u;
        _15907 = _15864;
    }
    float _15914 = (((_11677 | _11608) & 2147483647u) == 0u) ? asfloat(_11677 & _11608) : max(_11676, _11607);
    uint _15916 = asuint(_15914);
    precise float _15923 = 2.879520893096923828125f * _11836;
    precise float _15927 = (((TEXCOORD_14.y == 0.0f) || _15675) ? 0.0f : _15678) - gl_FragCoord.y;
    precise float _15928 = (((TEXCOORD_14.x == 0.0f) || _15675) ? 0.0f : _15673) - gl_FragCoord.x;
    precise float _15929 = _15927 + (_15686);
    uint _15930 = asuint(_15929);
    uint _15931 = 1728u + _11819;
    float _15939 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_15931 < _11819) ? 1728u : _15931), 2147483584u) >> 2u) * 4 + 0));
    uint _15940 = 1732u + _11819;
    precise float _15949 = asfloat(heap_ByteAddressBuffer(_11809).Load<uint>((min(((_15940 < _11819) ? 1732u : _15940), 2147483584u) >> 2u) * 4 + 0)) - _15939;
    precise float _15950 = ((((_15916 | _11681) & 2147483647u) == 0u) ? asfloat(_15916 & _11681) : max(_15914, _11680)) - _15939;
    float _15951 = mad(_15699, 0.007843137718737125396728515625f, -0.0039215688593685626983642578125f);
    precise float _15954 = 1.0f / _15949;
    uint _15955 = asuint(_15954);
    uint _15958 = (_15955 >> 23u) & 255u;
    bool _15962 = _15958 == 255u;
    bool _15963 = (_15955 & 8388607u) == 0u;
    uint _15968 = _15962 ? 9u : ((_15958 == 0u) ? (_15963 ? 6u : 7u) : 8u);
    precise float _15980 = 1.0f / (_15923);
    float _15982 = asfloat((((516u >> (((!_15963) && _15962) ? uint((_15955 & 4194304u) != 0u) : (((_15955 >> 31u) != 0u) ? (11u - _15968) : _15968))) & 1u) != 0u) ? (2147483647u & _15955) : _15955);
    precise float _15983 = _15982 * _15950;
    uint _15989 = (0u != _15906) ? _15907 : 1056964608u;
    precise float _15991 = _15928 + (_15683);
    uint _15992 = asuint(_15991);
    precise float _15993 = (-0.0f) - clamp(((_15982 == 0.0f) || (_15950 == 0.0f)) ? 0.0f : _15983, 0.0f, 1.0f);
    float _15995 = asfloat(_14235);
    precise float _15996 = _15995 * _15980;
    float _16000 = ((_15995 == 0.0f) || (_15980 == 0.0f)) ? 0.0f : _15996;
    float _16003 = float(_15906 & 255u);
    precise float _16004 = _15951 + (((asuint(_15665) & 2147483647u) > 2139095040u) ? min(_15689, 1.0f) : max(_15689, min(max(_15665, -1.0f), 1.0f)));
    float _16005 = clamp(_16004, 0.0f, 1.0f);
    uint _16006 = asuint(_16005);
    precise float _16008 = 0.0039215688593685626983642578125f * _16003;
    float _16010 = _16008;
    uint _16011 = asuint(_16010);
    uint _16012 = _11677 & 2147483647u;
    SV_Target.x = (_16012 > 2139095040u) ? 0.0f : ((_16012 == 2139095040u) ? asfloat((_11677 & 2147483648u) | 1199562752u) : _11676);
    uint _16023 = _11608 & 2147483647u;
    SV_Target.y = (_16023 > 2139095040u) ? 0.0f : ((_16023 == 2139095040u) ? asfloat((_11608 & 2147483648u) | 1199562752u) : _11607);
    uint _16032 = _11681 & 2147483647u;
    SV_Target.z = (_16032 > 2139095040u) ? 0.0f : ((_16032 == 2139095040u) ? asfloat((_11681 & 2147483648u) | 1199562752u) : _11680);
    uint _16041 = _16011 & 2147483647u;
    SV_Target.w = (_16041 > 2139095040u) ? 0.0f : ((_16041 == 2139095040u) ? asfloat((_16011 & 2147483648u) | 1199562752u) : _16010);
    uint _16050 = _15863 & 2147483647u;
    SV_Target_1.x = (_16050 > 2139095040u) ? 0.0f : ((_16050 == 2139095040u) ? asfloat((_15863 & 2147483648u) | 1199562752u) : _15862);
    uint _16059 = _15852 & 2147483647u;
    SV_Target_1.y = (_16059 > 2139095040u) ? 0.0f : ((_16059 == 2139095040u) ? asfloat((_15852 & 2147483648u) | 1199562752u) : _15851);
    uint _16068 = _15856 & 2147483647u;
    SV_Target_1.z = (_16068 > 2139095040u) ? 0.0f : ((_16068 == 2139095040u) ? asfloat((_15856 & 2147483648u) | 1199562752u) : _15855);
    uint _16077 = _15860 & 2147483647u;
    SV_Target_1.w = (_16077 > 2139095040u) ? 0.0f : ((_16077 == 2139095040u) ? asfloat((_15860 & 2147483648u) | 1199562752u) : _15859);
    precise float _16089 = 1.0f - sqrt(mad(_15993, mad(0.039999999105930328369140625f, _8180, mad(clamp(mad(_11886.z, 0.039999999105930328369140625f, 0.039999999105930328369140625f), 0.0f, 1.0f), _8048, mad(clamp(mad(_11886.w, 0.039999999105930328369140625f, 0.039999999105930328369140625f), 0.0f, 1.0f), _8177, mad(clamp(mad(_11886.x, 0.039999999105930328369140625f, 0.039999999105930328369140625f), 0.0f, 1.0f), _8039, _12103)))), 1.0f));
    float _16090 = sqrt(_16089);
    uint _16091 = asuint(_16090);
    precise float _16098 = clamp(mad(asfloat((2147483648u & asuint(_16000)) | (2147483647u & asuint(sqrt(abs(_16000))))), 0.5f, 0.5f), 0.0f, 1.0f) + _15951;
    float _16099 = clamp(_16098, 0.0f, 1.0f);
    uint _16100 = asuint(_16099);
    uint _16101 = _16091 & 2147483647u;
    float _16108 = (_16101 > 2139095040u) ? 0.0f : ((_16101 == 2139095040u) ? asfloat((_16091 & 2147483648u) | 1199562752u) : _16090);
    SV_Target_2.x = _16108;
    SV_Target_2.y = _16108;
    SV_Target_2.z = _16108;
    uint _16113 = _15989 & 2147483647u;
    SV_Target_2.w = (_16113 > 2139095040u) ? 0.0f : ((_16113 == 2139095040u) ? asfloat((_15989 & 2147483648u) | 1199562752u) : asfloat(_15989));
    uint _16122 = _16100 & 2147483647u;
    SV_Target_3.x = (_16122 > 2139095040u) ? 0.0f : ((_16122 == 2139095040u) ? asfloat((_16100 & 2147483648u) | 1199562752u) : _16099);
    uint _16131 = _16006 & 2147483647u;
    SV_Target_3.y = (_16131 > 2139095040u) ? 0.0f : ((_16131 == 2139095040u) ? asfloat((_16006 & 2147483648u) | 1199562752u) : _16005);
    SV_Target_3.z = 1.0f;
    SV_Target_3.w = 1.0f;
    uint _16142 = _15992 & 2147483647u;
    SV_Target_4.x = (_16142 > 2139095040u) ? 0.0f : ((_16142 == 2139095040u) ? asfloat((_15992 & 2147483648u) | 1199562752u) : _15991);
    uint _16151 = _15930 & 2147483647u;
    SV_Target_4.y = (_16151 > 2139095040u) ? 0.0f : ((_16151 == 2139095040u) ? asfloat((_15930 & 2147483648u) | 1199562752u) : _15929);
}

[earlydepthstencil]
SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    gl_FragCoord = stage_input.gl_FragCoord;
    gl_FragCoord.w = 1.0 / gl_FragCoord.w;
    COLOR = stage_input.COLOR;
    COLOR_1 = stage_input.COLOR_1;
    COLOR_2 = stage_input.COLOR_2;
    COLOR_3 = stage_input.COLOR_3;
    TEXCOORD_1 = stage_input.TEXCOORD_1;
    TEXCOORD_15 = stage_input.TEXCOORD_15;
    TEXCOORD = stage_input.TEXCOORD;
    TEXCOORD_2 = stage_input.TEXCOORD_2;
    TEXCOORD_16 = stage_input.TEXCOORD_16;
    TEXCOORD_3 = stage_input.TEXCOORD_3;
    TEXCOORD_4 = stage_input.TEXCOORD_4;
    TEXCOORD_5 = stage_input.TEXCOORD_5;
    TEXCOORD_6 = stage_input.TEXCOORD_6;
    TEXCOORD_7 = stage_input.TEXCOORD_7;
    TEXCOORD_8 = stage_input.TEXCOORD_8;
    TEXCOORD_10 = stage_input.TEXCOORD_10;
    TEXCOORD_14 = stage_input.TEXCOORD_14;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.SV_Target = SV_Target;
    stage_output.SV_Target_1 = SV_Target_1;
    stage_output.SV_Target_2 = SV_Target_2;
    stage_output.SV_Target_3 = SV_Target_3;
    stage_output.SV_Target_4 = SV_Target_4;
    return stage_output;
}
