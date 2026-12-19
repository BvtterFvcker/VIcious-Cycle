// d9fcb8a4425fc59b, pixel: a pixel program of the scene's main draw into three targets (paired with mesh df4b2c7798c14c90); among the costliest programs of a frame by the card's own timing.
//
// Made from the layer's translation turned into HLSL (dxil-spirv, then SPIRV-Cross; README "From a
// translation"), translated with this host's view-heap limits (null slot 999999, title slots to 606782, the
// heap view at 606783), with its bindings restored as the translation makes them: heap views through
// ResourceDescriptorHeap typed as the translation's handles (non-uniform where the translation marks them so), heap samplers through
// SamplerDescriptorHeap,
// the table lists t252 space1, the slot shifts t253 space1, user data b0 space0 (16 dwords).
// Its signature is the translation's, element for element: semantics, registers, masks, interpolation.
// Then changed for speed:
//
// - The console's legacy multiply (0 times anything is 0) is a plain multiply where neither operand can be
//   infinite or NaN: values from memory, textures, constants and arithmetic on them. Where a division by a
//   computed value, a square root, log, power or exponent feeds an operand, the console's form stays (a
//   reciprocal square root alone does not keep it: its infinity needs a zero vector, whose component is the
//   operand that makes the product 0). 23 of 38 sites plain.
// - The translation's `precise` is kept: the console's multiply-adds round twice (the product, then the
//   sum). Fused on the card (FMA) they differ where a rounded product is subtracted, which shows as dark
//   patches on skin and cloth.
//
// Every name is a number of the decompile. VICIOUS_SHADER_REPLACE_OFF=d9fcb8a4425fc59b runs the translation
// instead.

ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);
cbuffer UserData : register(b0, space0)
{
    float4 user_m0[4] : packoffset(c0);
};

// The views the code takes from the view heap by index, typed as the translation's handles.
ByteAddressBuffer heap_ByteAddressBuffer(uint i) { ByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_Texture2D_float4(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
SamplerState heap_sampler(uint i) { SamplerState r = SamplerDescriptorHeap[i]; return r; }

static uint _612;


static float4 gl_FragCoord;
static bool gl_FrontFacing;
static uint4 TEXCOORD;
static float4 TEXCOORD_1;
static float4 TEXCOORD_2;
static float2 TEXCOORD_4;
static float2 TEXCOORD_5;
static float3 TEXCOORD_6;
static float TEXCOORD_7;
static float4 SV_Target = 0.0f.xxxx;
static float4 SV_Target_1 = 0.0f.xxxx;
static float2 SV_Target_2 = 0.0f.xx;

struct SPIRV_Cross_Input
{
    float unused_sv_clipdistance0 : SV_ClipDistance0;
    float4 gl_FragCoord : SV_Position0;
    nointerpolation uint4 TEXCOORD : TEXCOORD0;
    float4 TEXCOORD_1 : TEXCOORD1;
    float4 TEXCOORD_2 : TEXCOORD2;
    float2 TEXCOORD_4 : TEXCOORD4;
    float2 TEXCOORD_5 : TEXCOORD5;
    float3 TEXCOORD_6 : TEXCOORD6;
    float TEXCOORD_7 : TEXCOORD7;
    bool gl_FrontFacing : SV_IsFrontFace0;
};

struct SPIRV_Cross_Output
{
    float4 SV_Target : SV_Target0;
    float4 SV_Target_1 : SV_Target1;
    float2 SV_Target_2 : SV_Target2;
};

uint spvPackHalf2x16(float2 value)
{
    uint2 Packed = f32tof16(value);
    return Packed.x | (Packed.y << 16);
}

float2 spvUnpackHalf2x16(uint value)
{
    return f16tof32(uint2(value & 0xffff, value >> 16));
}

uint WaveReadFirstLane(uint _517, bool _518)
{
    uint4 _522 = WaveActiveBallot(!_518);
    uint _523 = (_522.x != 0u ? firstbitlow(_522.x) : _522.y != 0u ? 32u + firstbitlow(_522.y) : _522.z != 0u ? 64u + firstbitlow(_522.z) : 96u + firstbitlow(_522.w));
    uint _524 = WaveReadLaneAt(_517, _523);
    uint _525 = countbits(_522.x) + countbits(_522.y) + countbits(_522.z) + countbits(_522.w);
    return (_525 != 0u) ? _524 : 0u;
}

void demote_cond(bool _1558)
{
    if (_1558)
    {
        discard;
    }
}

void frag_main()
{
    uint4 _87 = asuint(user_m0[2u]);
    uint _88 = _87.y;
    uint _92 = _87.x;
    uint _111 = asuint(asfloat(table_lists.Load<uint>((min((((_92 + 1760u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _114 = (_111 >> 31u) != 0u;
    uint _119 = min((_114 ? 606783u : _111), 999999u);
    uint _137 = _114 ? (_111 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_111, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _138 = 1520u + _137;
    float _154 = float(((asuint(asfloat(heap_ByteAddressBuffer(_119).Load<uint>((min(((_138 < _137) ? 1520u : _138), 2147483584u) >> 2u) * 4 + 0))) + 9u) & 63u) & 255u);
    float _156 = mad(5.588237762451171875f, _154, gl_FragCoord.y);
    precise float _159 = 0.005837149918079376220703125f * _156;
    float _166 = frac(mad(0.067110560834407806396484375f, mad(5.588237762451171875f, _154, gl_FragCoord.x), _159));
    float _168 = (_166 >= 1.0f) ? 0.999999940395355224609375f : _166;
    precise float _170 = 52.98291778564453125f * _168;
    float _174 = frac(_170);
    float _176 = (_174 >= 1.0f) ? 0.999999940395355224609375f : _174;
    float2 _179 = spvUnpackHalf2x16(TEXCOORD.y >> 16u);
    float _180 = _179.x;
    bool _183 = !(_176 > mad(_180, _180, 0.0f));
    bool _184 = IsHelperLane();
    uint _187 = uint(_183 && (!_184));
    uint _201 = asuint(TEXCOORD_1.x);
    uint _204 = asuint(TEXCOORD_2.y);
    uint _207 = asuint(TEXCOORD_2.x);
    uint4 _214 = asuint(user_m0[3u]);
    uint _215 = _214.z;
    uint _219 = asuint(TEXCOORD_1.y);
    uint _224 = asuint(TEXCOORD_2.z);
    uint _229 = asuint(TEXCOORD_1.z);
    uint _235 = asuint(TEXCOORD_2.w);
    uint _238 = asuint(TEXCOORD_1.w);
    bool _879;
    if (((((_187 | QuadReadLaneAt(_187, 0u)) | QuadReadLaneAt(_187, 1u)) | QuadReadLaneAt(_187, 2u)) | QuadReadLaneAt(_187, 3u)) != 0u)
    {
        float _249 = mad(spvUnpackHalf2x16(TEXCOORD.z).x, 2.0f, -1.0f);
        float _255 = mad(spvUnpackHalf2x16(TEXCOORD.z >> 16u).x, 2.0f, -1.0f);
        precise float _257 = 1.0f - abs(_249);
        precise float _260 = _257 - abs(_255);
        uint _264 = _201 & 2147483647u;
        uint _268 = (_264 - 939524096u) >> 13u;
        uint _277 = _264 >> 23u;
        uint _279 = 126u - _277;
        uint _305 = (_201 & 4294901760u) | ((((_264 > 2139095040u) ? (((_264 >> 13u) & 1023u) | 32256u) : ((_264 < 947912704u) ? (((_277 == 0u) ? 0u : ((_264 & 8388607u) | 8388608u)) >> ((_279 > 31u) ? 31u : _279)) : ((_264 == 2139095040u) ? 31744u : ((_268 >= 31744u) ? 31743u : _268)))) | ((_201 >> 16u) & 32768u)) & 65535u);
        uint _308 = _204 & 2147483647u;
        uint _310 = (_308 - 939524096u) >> 13u;
        uint _315 = _308 >> 23u;
        uint _316 = 126u - _315;
        precise float _333 = (-0.0f) - _260;
        uint _341 = asuint(clamp(((asuint(_333) & 2147483647u) == 0u) ? _333 : max(_333, _333), 0.0f, 1.0f));
        uint _351 = asuint(asfloat(table_lists.Load<uint>((min((((_92 + 2752u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _353 = (_351 >> 31u) != 0u;
        uint _356 = min((_353 ? 606783u : _351), 999999u);
        uint _366 = _353 ? (_351 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_351, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _367 = _215 + _366;
        uint _385 = asuint(asfloat(table_lists.Load<uint>((min((((_88 + 128u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _387 = (_385 >> 31u) != 0u;
        uint _390 = min((_387 ? 606783u : _385), 999999u);
        uint _400 = _387 ? (_385 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_385, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _401 = 68u + _400;
        float _409 = asfloat(heap_ByteAddressBuffer(_390).Load<uint>((min(((_401 < _400) ? 68u : _401), 2147483584u) >> 2u) * 4 + 0));
        uint _410 = 72u + _400;
        float _418 = asfloat(heap_ByteAddressBuffer(_390).Load<uint>((min(((_410 < _400) ? 72u : _410), 2147483584u) >> 2u) * 4 + 0));
        uint _421 = _207 & 2147483647u;
        uint _423 = (_421 - 939524096u) >> 13u;
        uint _428 = _421 >> 23u;
        uint _429 = 126u - _428;
        uint _446 = _341 ^ 2147483648u;
        uint _450 = _215 + 4u;
        precise float _452 = asfloat((0.0f <= _255) ? _446 : _341) + _255;
        uint _454 = _215 + 8u;
        precise float _457 = asfloat((0.0f <= _249) ? _446 : _341) + _249;
        precise float _458 = _452 * _452;
        uint _461 = _219 & 2147483647u;
        uint _463 = (_461 - 939524096u) >> 13u;
        uint _468 = _461 >> 23u;
        uint _469 = 126u - _468;
        uint _487 = (_204 & 4294901760u) | ((((_461 > 2139095040u) ? (((_461 >> 13u) & 1023u) | 32256u) : ((_461 < 947912704u) ? (((_468 == 0u) ? 0u : ((_461 & 8388607u) | 8388608u)) >> ((_469 > 31u) ? 31u : _469)) : ((_461 == 2139095040u) ? 31744u : ((_463 >= 31744u) ? 31743u : _463)))) | ((_219 >> 16u) & 32768u)) & 65535u);
        precise float _488 = 1.0f / TEXCOORD_7;
        precise float _491 = _418 * 0.5f;
        uint _495 = asuint(_491);
        uint _496 = _450 + _366;
        uint _505 = _454 + _366;
        bool _515 = IsHelperLane();
        uint _529 = WaveReadFirstLane(_495, _515);
        bool _531 = IsHelperLane();
        uint4 _534 = WaveActiveBallot(true && (!_531));
        uint _535 = _534.x;
        uint _536 = _534.y;
        bool _541 = _535 != 0u;
        bool _543 = _541 || (_536 != 0u);
        uint _547 = _543 ? (_541 ? firstbitlow(_535) : (firstbitlow(_536) + 32u)) : WaveGetLaneIndex();
        uint _548 = WaveReadLaneAt(_495, _547);
        bool _550 = IsHelperLane();
        float2 _552 = spvUnpackHalf2x16(_305);
        float _553 = _552.x;
        float2 _554 = spvUnpackHalf2x16((((_308 > 2139095040u) ? (((_308 >> 13u) & 1023u) | 32256u) : ((_308 < 947912704u) ? (((_315 == 0u) ? 0u : ((_308 & 8388607u) | 8388608u)) >> ((_316 > 31u) ? 31u : _316)) : ((_308 == 2139095040u) ? 31744u : ((_310 >= 31744u) ? 31743u : _310)))) | ((_204 >> 16u) & 32768u)) & 65535u);
        float _555 = _554.x;
        float _557 = rsqrt(mad(_260, _260, mad(_457, _457, _458)));
        uint _561 = _224 & 2147483647u;
        uint _563 = (_561 - 939524096u) >> 13u;
        uint _568 = _561 >> 23u;
        uint _569 = 126u - _568;
        float2 _588 = spvUnpackHalf2x16(_487);
        float _589 = _588.x;
        float2 _590 = spvUnpackHalf2x16((((_421 > 2139095040u) ? (((_421 >> 13u) & 1023u) | 32256u) : ((_421 < 947912704u) ? (((_428 == 0u) ? 0u : ((_421 & 8388607u) | 8388608u)) >> ((_429 > 31u) ? 31u : _429)) : ((_421 == 2139095040u) ? 31744u : ((_423 >= 31744u) ? 31743u : _423)))) | ((_207 >> 16u) & 32768u)) & 65535u);
        float _591 = _590.x;
        precise float _592 = (-0.0f) - mad(_553, _555, 0.0f);
        uint _601 = asuint(asfloat(table_lists.Load<uint>((min(((_87.z >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _603 = (_601 >> 31u) != 0u;
        uint _606 = _603 ? (_601 << 4u) : 0u;
        uint _607 = min((_603 ? 606783u : _601), 999999u);
        float4 _617 = asfloat(uint4(_612, _612, _612, heap_ByteAddressBuffer(_607).Load<uint>(((min((_606 + 32u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
        float _618 = _617.w;
        precise float _619 = TEXCOORD_4.x * _488;
        bool _621 = _488 == 0.0f;
        float2 _624 = spvUnpackHalf2x16((_224 & 4294901760u) | ((((_561 > 2139095040u) ? (((_561 >> 13u) & 1023u) | 32256u) : ((_561 < 947912704u) ? (((_568 == 0u) ? 0u : ((_561 & 8388607u) | 8388608u)) >> ((_569 > 31u) ? 31u : _569)) : ((_561 == 2139095040u) ? 31744u : ((_563 >= 31744u) ? 31743u : _563)))) | ((_224 >> 16u) & 32768u)) & 65535u));
        float _625 = _624.x;
        uint _629 = _229 & 2147483647u;
        uint _631 = (_629 - 939524096u) >> 13u;
        uint _636 = _629 >> 23u;
        uint _637 = 126u - _636;
        uint _655 = (_229 & 4294901760u) | ((((_629 > 2139095040u) ? (((_629 >> 13u) & 1023u) | 32256u) : ((_629 < 947912704u) ? (((_636 == 0u) ? 0u : ((_629 & 8388607u) | 8388608u)) >> ((_637 > 31u) ? 31u : _637)) : ((_629 == 2139095040u) ? 31744u : ((_631 >= 31744u) ? 31743u : _631)))) | ((_229 >> 16u) & 32768u)) & 65535u);
        precise float _668 = _452 * _557;
        bool _670 = _557 == 0.0f;
        precise float _673 = _409 * 0.5f;
        uint _676 = asuint(_673);
        precise float _679 = TEXCOORD_4.y * _488;
        float2 _684 = spvUnpackHalf2x16(TEXCOORD.w >> 16u);
        float _685 = _684.x;
        float _686 = mad(_685, mad(_589, _591, _592), 0.0f);
        uint _690 = min(min(((asuint(asfloat(heap_ByteAddressBuffer(_356).Load<uint>((min(((_367 < _366) ? _215 : _367), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u);
        uint _694 = min(82u, 2047u);
        float _702_tmp = heap_Texture2D_float4(_690).CalculateLevelOfDetail(heap_sampler(_694), float2(TEXCOORD_5.x, TEXCOORD_5.y));
        float2 _702 = _702_tmp.xx;
        float2 _705 = spvUnpackHalf2x16(_655);
        float _706 = _705.x;
        precise float _707 = (-0.0f) - mad(_589, _625, 0.0f);
        float _708 = mad(_706, _555, _707);
        float _711 = mad(_685, _708, 0.0f);
        bool _712 = IsHelperLane();
        uint _713 = WaveReadFirstLane(_676, _712);
        uint _714 = WaveReadLaneAt(_676, _547);
        precise float _717 = _457 * _557;
        precise float _721 = (-0.0f) - mad(_706, _591, 0.0f);
        precise float _723 = _557 * _260;
        uint _730 = asuint(spvUnpackHalf2x16(_655 & 65535u).x);
        precise float _732 = _618 * _686;
        bool _733 = _618 == 0.0f;
        float _736 = _732;
        float _737 = mad(_685, mad(_553, _625, _721), 0.0f);
        float2 _740 = spvUnpackHalf2x16(TEXCOORD.y & 65535u);
        float _741 = _740.x;
        uint _745 = asuint(spvUnpackHalf2x16(_305 & 65535u).x);
        uint _749 = asuint(spvUnpackHalf2x16(_487 & 65535u).x);
        precise float _751 = _618 * _711;
        float _754 = _751;
        precise float _755 = _618 * _737;
        float _758 = _755;
        bool _760 = 0.0f >= _702.x;
        uint _765 = _235 & 2147483647u;
        uint _767 = (_765 - 939524096u) >> 13u;
        uint _772 = _765 >> 23u;
        uint _773 = 126u - _772;
        uint _794 = _238 & 2147483647u;
        uint _796 = (_794 - 939524096u) >> 13u;
        uint _801 = _794 >> 23u;
        uint _802 = 126u - _801;
        float2 _822 = spvUnpackHalf2x16(TEXCOORD.x & 65535u);
        float _823 = _822.x;
        float2 _826 = spvUnpackHalf2x16((TEXCOORD.x >> 16u) & 65535u);
        float _827 = _826.x;
        uint _854;
        if (asuint(asfloat(uint3(_612, _612, heap_ByteAddressBuffer(_607).Load<uint>(((min((_606 + 192u), 2147483584u) >> 2u) + 2u) * 4 + 0))).z) == 0u)
        {
            _854 = 1065353216u;
        }
        else
        {
            uint _828 = 1512u + _137;
            uint _837 = 1516u + _137;
            float _845 = asfloat(heap_ByteAddressBuffer(_119).Load<uint>((min(((_837 < _137) ? 1516u : _837), 2147483584u) >> 2u) * 4 + 0));
            precise float _846 = (1.0f / gl_FragCoord.w) - asfloat(heap_ByteAddressBuffer(_119).Load<uint>((min(((_828 < _137) ? 1512u : _828), 2147483584u) >> 2u) * 4 + 0));
            precise float _847 = _845 * _846;
            _854 = asuint(clamp(((_845 == 0.0f) || (_846 == 0.0f)) ? 0.0f : _847, 0.0f, 1.0f));
        }
        uint _858 = 1065353216u | _854;
        bool _864 = (_176 > (((_858 & 2147483647u) == 0u) ? asfloat(_858) : min(1.0f, asfloat(_854)))) ? false : _183;
        bool _866 = IsHelperLane();
        uint _869 = uint(_864 && (!_866));
        if (((((_869 | QuadReadLaneAt(_869, 0u)) | QuadReadLaneAt(_869, 1u)) | QuadReadLaneAt(_869, 2u)) | QuadReadLaneAt(_869, 3u)) != 0u)
        {
            bool _881 = 0u != (gl_FrontFacing ? 4294967295u : 0u);
            uint _891 = asuint(asfloat(table_lists.Load<uint>((min((((_92 + 2528u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _893 = (_891 >> 31u) != 0u;
            uint _896 = min((_893 ? 606783u : _891), 999999u);
            uint _906 = _893 ? (_891 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_891, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _907 = 24u + _906;
            float _915 = asfloat(heap_ByteAddressBuffer(_896).Load<uint>((min(((_907 < _906) ? 24u : _907), 2147483584u) >> 2u) * 4 + 0));
            uint _926 = min(67u, 2047u);
            float4 _931 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_356).Load<uint>((min(((_505 < _366) ? _454 : _505), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).Sample(heap_sampler(_926), float2(TEXCOORD_5.x, TEXCOORD_5.y));
            float _935 = mad(_931.y, 2.0f, -1.0f);
            float _936 = mad(_931.x, 2.0f, -1.0f);
            precise float _937 = (-0.0f) - _935;
            precise float _939 = (-0.0f) - _936;
            float _940 = mad(_939, _936, mad(_937, _935, 1.0f));
            uint _941 = asuint(_940);
            precise float _955 = _754 * _935;
            bool _957 = _935 == 0.0f;
            float _961 = asfloat(532487669u + uint(int(asuint((((953267991u | _941) & 2147483647u) == 0u) ? asfloat(953267991u & _941) : max(9.9999997473787516355514526367188e-05f, _940))) >> int(1u)));
            float _963 = mad(_961, asfloat(_881 ? _745 : (_745 ^ 2147483648u)), mad(mad(_618, _591, 0.0f), _936, _955));
            precise float _964 = _758 * _935;
            precise float _968 = _736 * _935;
            float4 _979 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_356).Load<uint>((min(((_496 < _366) ? _450 : _496), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).Sample(heap_sampler(_926), float2(TEXCOORD_5.x, TEXCOORD_5.y));
            float _995 = mad(_961, asfloat(_881 ? _749 : (_749 ^ 2147483648u)), mad(mad(_618, _555, 0.0f), _936, _964));
            float4 _997 = heap_Texture2D_float4(_690).Sample(heap_sampler(_694), float2(TEXCOORD_5.x, TEXCOORD_5.y));
            float _999 = _997.x;
            float _1000 = _997.y;
            float _1001 = _997.z;
            float _1002 = _997.w;
            float _1005 = mad(_961, asfloat(_881 ? _730 : (_730 ^ 2147483648u)), mad(mad(_618, _625, 0.0f), _936, _968));
            uint _1006 = 1u & asuint(asfloat(heap_ByteAddressBuffer(_896).Load<uint>((min(_906, 2147483584u) >> 2u) * 4 + 0)));
            uint _1019 = asuint(asfloat(table_lists.Load<uint>((min((((_88 + 320u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _1021 = (_1019 >> 31u) != 0u;
            uint _1025 = min((_1021 ? 606783u : _1019), 999999u);
            uint _1029 = min(((_1021 ? (_1019 << 4u) : 0u) + 192u), 2147483584u) >> 2u;
            float3 _1039 = asfloat(heap_ByteAddressBuffer(_1025).Load3(_1029 * 4 + 0));
            precise float _1043 = 1.0f - _979.x;
            uint _1044 = asuint(_1043);
            precise float _1045 = _1039.z + TEXCOORD_6.z;
            precise float _1046 = _1039.y + TEXCOORD_6.y;
            precise float _1047 = _1039.x + TEXCOORD_6.x;
            uint _1056;
            if (_915 >= 0.0f)
            {
                _1056 = asuint(_915);
            }
            else
            {
                _1056 = asuint(asfloat(heap_ByteAddressBuffer(_607).Load<uint>((min((_606 + 176u), 2147483584u) >> 2u) * 4 + 0)));
            }
            float _1061 = clamp(mad(spvUnpackHalf2x16((asuint(_557) & 4294901760u) | ((((_794 > 2139095040u) ? (((_794 >> 13u) & 1023u) | 32256u) : ((_794 < 947912704u) ? (((_801 == 0u) ? 0u : ((_794 & 8388607u) | 8388608u)) >> ((_802 > 31u) ? 31u : _802)) : ((_794 == 2139095040u) ? 31744u : ((_796 >= 31744u) ? 31743u : _796)))) | ((_238 >> 16u) & 32768u)) & 65535u)).x, 1.0f, asfloat(_1056)), 0.0f, 1.0f);
            precise float _1062 = (((_452 == 0.0f) || _670) ? 0.0f : _668) - _995;
            precise float _1063 = (((_457 == 0.0f) || _670) ? 0.0f : _717) - _963;
            precise float _1064 = ((_670 || (_260 == 0.0f)) ? 0.0f : _723) - _1005;
            uint _1067 = min((_606 + 176u), 2147483584u) >> 2u;
            float4 _1075 = asfloat(uint4(_612, _612, heap_ByteAddressBuffer(_607).Load<uint>((_1067 + 2u) * 4 + 0), heap_ByteAddressBuffer(_607).Load<uint>((_1067 + 3u) * 4 + 0)));
            float _1076 = _1075.z;
            float _1077 = _1075.w;
            uint _1078 = asuint(_1077);
            bool _1079 = _1006 == 0u;
            float _1080 = mad(_1061, _1062, _995);
            float _1081 = mad(_1061, _1063, _963);
            float _1082 = mad(_1061, _1064, _1005);
            precise float _1083 = (((TEXCOORD_4.y == 0.0f) || _621) ? 0.0f : _679) - gl_FragCoord.y;
            precise float _1084 = _1080 * _1080;
            float _1088 = clamp(mad(spvUnpackHalf2x16((asuint(_708) & 4294901760u) | ((((_765 > 2139095040u) ? (((_765 >> 13u) & 1023u) | 32256u) : ((_765 < 947912704u) ? (((_772 == 0u) ? 0u : ((_765 & 8388607u) | 8388608u)) >> ((_773 > 31u) ? 31u : _773)) : ((_765 == 2139095040u) ? 31744u : ((_767 >= 31744u) ? 31743u : _767)))) | ((_235 >> 16u) & 32768u)) & 65535u)).x, 1.0f, _979.y), 0.0f, 1.0f);
            precise float _1090 = asfloat(_550 ? _495 : (_543 ? _548 : _529)) + _1083;
            uint _1091 = asuint(_1090);
            float _1095 = rsqrt(mad(_1082, _1082, mad(_1081, _1081, _1084)));
            uint _1105 = _1079 ? _1078 : ((_1078 != 0u) ? ((_1006 == 1u) ? asuint(_979.z) : 1056767229u) : _1078);
            precise float _1106 = _1081 * _1095;
            bool _1108 = _1095 == 0.0f;
            float _1110 = ((_1081 == 0.0f) || _1108) ? 0.0f : _1106;
            uint _1111 = asuint(_1110);
            precise float _1112 = _1080 * _1095;
            float _1115 = ((_1080 == 0.0f) || _1108) ? 0.0f : _1112;
            uint _1116 = asuint(_1115);
            precise float _1117 = _1082 * _1095;
            float _1120 = ((_1082 == 0.0f) || _1108) ? 0.0f : _1117;
            uint _1121 = asuint(_1120);
            precise float _1122 = (((TEXCOORD_4.x == 0.0f) || _621) ? 0.0f : _619) - gl_FragCoord.x;
            precise float _1123 = _1046 * _1046;
            precise float _1125 = asfloat(_550 ? _676 : (_543 ? _714 : _713)) + _1122;
            uint _1126 = asuint(_1125);
            float _1129 = rsqrt(mad(_1045, _1045, mad(_1047, _1047, _1123)));
            precise float _1130 = _1046 * _1129;
            bool _1132 = _1129 == 0.0f;
            float _1134 = ((_1046 == 0.0f) || _1132) ? 0.0f : _1130;
            precise float _1135 = _1047 * _1129;
            precise float _1139 = _1045 * _1129;
            precise float _1143 = _1115 * _1134;
            bool _1144 = _1115 == 0.0f;
            precise float _1148 = (-0.0f) - (((_1047 == 0.0f) || _1132) ? 0.0f : _1135);
            precise float _1149 = (-0.0f) - (_1143);
            precise float _1151 = (-0.0f) - _1120;
            precise float _1153 = asfloat(heap_ByteAddressBuffer(_607).Load<uint>((min((_606 + 256u), 2147483584u) >> 2u) * 4 + 0)) + 1.0f;
            precise float _1154 = 1.0f - mad(_1151, ((_1045 == 0.0f) || _1132) ? 0.0f : _1139, mad(_1110, _1148, _1149));
            float _1155 = clamp(_1154, 0.0f, 1.0f);
            precise float _1156 = (-0.0f) - _1088;
            precise float _1158 = _1155 * _1155;
            precise float _1159 = _1158 * _1158;
            precise float _1160 = _1159 * _1159;
            precise float _1161 = _1160 * _1158;
            uint _1225;
            uint _1226;
            uint _1227;
            if ((_1078 == 0u) ? false : (_1079 ? false : true))
            {
                precise float _1194 = 0.7153999805450439453125f * _1000;
                precise float _1198 = 16.0f * _1077;
                float _1201 = _1198;
                float _1204 = mad(0.07209999859333038330078125f, _1001, mad(0.2125000059604644775390625f, _999, _1194));
                precise float _1206 = _1201 * _1204;
                float _1211 = clamp(_1206, 0.0f, 1.0f);
                precise float _1212 = (-0.0f) - _1000;
                precise float _1214 = (-0.0f) - _999;
                precise float _1216 = (-0.0f) - _1001;
                float _1218 = asfloat(_1105);
                _1225 = asuint(mad(mad(_1211, _823, _1214), _1218, _999));
                _1226 = asuint(mad(mad(_1211, _827, _1212), _1218, _1000));
                _1227 = asuint(mad(mad(_1211, _741, _1216), _1218, _1001));
            }
            else
            {
                precise float _1169 = (-1.0f) + _823;
                precise float _1170 = (-1.0f) + _827;
                precise float _1171 = (-1.0f) + _741;
                float _1172 = asfloat(_1105);
                float _1173 = mad(_1172, _1169, 1.0f);
                float _1174 = mad(_1172, _1170, 1.0f);
                float _1175 = mad(_1172, _1171, 1.0f);
                precise float _1176 = _1173 * _999;
                precise float _1182 = _1174 * _1000;
                precise float _1188 = _1175 * _1001;
                _1225 = asuint(_1176);
                _1226 = asuint(_1182);
                _1227 = asuint(_1188);
            }
            uint _1237 = asuint(asfloat(table_lists.Load<uint>((min((((_92 + 1600u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _1239 = (_1237 >> 31u) != 0u;
            uint _1242 = min((_1239 ? 606783u : _1237), 999999u);
            uint _1252 = _1239 ? (_1237 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1237, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _1253 = 628u + _1252;
            float _1261 = asfloat(heap_ByteAddressBuffer(_1242).Load<uint>((min(((_1253 < _1252) ? 628u : _1253), 2147483584u) >> 2u) * 4 + 0));
            precise float _1262 = _1076 * _1002;
            float _1266 = _1262;
            precise float _1267 = _1266 * _1261;
            float _1272 = clamp(_1267, 0.0f, 1.0f);
            uint _1283;
            bool _1284;
            bool _1285;
            if (_760 ? false : true)
            {
                _1283 = asuint(_1272);
                _1284 = _864;
                _1285 = _760;
            }
            else
            {
                float _1275 = asfloat(_760 ? 1073741824u : 0u);
                precise float _1276 = _1272 * _1275;
                _1283 = asuint(_154);
                _1284 = (_176 > (_1276)) ? false : _864;
                _1285 = true;
            }
            bool _1299;
            if (_1284 ? _1285 : true)
            {
                _1299 = _1284;
            }
            else
            {
                uint _1287 = 12u + _1252;
                _1299 = (asfloat(heap_ByteAddressBuffer(_1242).Load<uint>((min(((_1287 < _1252) ? 12u : _1287), 2147483584u) >> 2u) * 4 + 0)) > asfloat(_1283)) ? false : true;
            }
            uint _1300 = QuadReadLaneAt(_1111, 0u);
            uint _1305 = QuadReadLaneAt(_1121, 0u);
            uint _1307 = QuadReadLaneAt(_1116, 2u);
            uint _1308 = QuadReadLaneAt(_1121, 2u);
            float _1310 = asfloat(_1300);
            precise float _1311 = asfloat(QuadReadLaneAt(_1111, 1u)) - _1310;
            precise float _1313 = asfloat(QuadReadLaneAt(_1111, 2u)) - _1310;
            float _1315 = asfloat(QuadReadLaneAt(_1116, 0u));
            precise float _1316 = asfloat(QuadReadLaneAt(_1116, 1u)) - _1315;
            float _1318 = asfloat(_1305);
            precise float _1319 = asfloat(QuadReadLaneAt(_1121, 1u)) - _1318;
            precise float _1321 = asfloat(_1307) - _1315;
            precise float _1322 = _1316 * _1316;
            precise float _1324 = _1321 * _1321;
            uint _1326 = 1568u + _137;
            precise float _1337 = abs(_1115) + abs(_1110);
            float _1339 = asfloat(_1308);
            precise float _1340 = _1339 - _1318;
            float _1341 = _1299 ? _1340 : _1339;
            precise float _1347 = (_1299 ? _1337 : _1310) + abs(_1120);
            precise float _1353 = 1.0f / (_1299 ? _1347 : _1310);
            float _1354 = _1299 ? _1353 : _1319;
            precise float _1355 = (_1299 ? mad(_1341, _1341, _1299 ? mad(_1313, _1313, _1299 ? _1324 : _1321) : _1321) : _1321) + (_1299 ? mad(_1319, _1319, _1299 ? mad(_1311, _1311, _1299 ? _1322 : _1316) : _1316) : _1316);
            float _1356 = _1299 ? _1355 : _1311;
            precise float _1357 = 0.15915493667125701904296875f * _1356;
            float _1361 = _1299 ? (_1357) : _1311;
            precise float _1362 = asfloat(heap_ByteAddressBuffer(_119).Load<uint>((min(((_1326 < _137) ? 1568u : _1326), 2147483584u) >> 2u) * 4 + 0)) + 1.0f;
            float _1363 = _1299 ? _1362 : _1321;
            precise float _1364 = _1115 * _1354;
            bool _1365 = _1354 == 0.0f;
            precise float _1369 = (-0.0f) - _1354;
            precise float _1370 = _1120 * _1369;
            uint _1377 = asuint(_1299 ? clamp(((_1120 == 0.0f) || (_1369 == 0.0f)) ? 0.0f : _1370, 0.0f, 1.0f) : _1120);
            precise float _1378 = _1361 * _1363;
            float _1383 = _1299 ? (_1378) : _1311;
            precise float _1385 = _1110 * _1354;
            uint _1392 = 1043878380u | asuint(_1383);
            uint _1403 = _1377 ^ 2147483648u;
            float _1407 = asfloat(_1299 ? (((0.0f <= (_1299 ? (((_1110 == 0.0f) || _1365) ? 0.0f : _1385) : _1321)) && _1299) ? _1377 : _1403) : _1307);
            precise float _1413 = mad(_1161, mad(_1153, _1088, _1156), _1088) + (_1299 ? sqrt(_1299 ? (((_1392 & 2147483647u) == 0u) ? asfloat(_1392) : min(0.180000007152557373046875f, _1383)) : _1311) : _1310);
            float _1415 = asfloat(_1299 ? (((0.0f <= (_1299 ? ((_1144 || _1365) ? 0.0f : _1364) : _1316)) && _1299) ? _1377 : _1403) : _1377);
            float _1419 = _1299 ? mad(_1299 ? mad(_1110, _1354, _1407) : _1407, 0.5f, 0.5f) : _1319;
            uint _1420 = asuint(_1419);
            precise float _1421 = 1.0f - (_1299 ? _1413 : _1311);
            float _1424 = _1299 ? clamp(_1421, 0.0f, 1.0f) : asfloat(_1105);
            uint _1425 = asuint(_1424);
            float _1427 = _1299 ? mad(_1299 ? mad(_1115, _1354, _1415) : _1415, 0.5f, 0.5f) : _1318;
            uint _1428 = asuint(_1427);
            bool _1429 = !_1299;
            demote_cond(_1429);
            uint _1431 = _1225 & 2147483647u;
            SV_Target.x = (_1431 > 2139095040u) ? 0.0f : ((_1431 == 2139095040u) ? asfloat((_1225 & 2147483648u) | 1199562752u) : asfloat(_1225));
            uint _1443 = _1226 & 2147483647u;
            SV_Target.y = (_1443 > 2139095040u) ? 0.0f : ((_1443 == 2139095040u) ? asfloat((_1226 & 2147483648u) | 1199562752u) : asfloat(_1226));
            uint _1453 = _1227 & 2147483647u;
            SV_Target.z = (_1453 > 2139095040u) ? 0.0f : ((_1453 == 2139095040u) ? asfloat((_1227 & 2147483648u) | 1199562752u) : asfloat(_1227));
            uint _1462 = _1425 & 2147483647u;
            SV_Target.w = (_1462 > 2139095040u) ? 0.0f : ((_1462 == 2139095040u) ? asfloat((_1425 & 2147483648u) | 1199562752u) : _1424);
            demote_cond(_1429);
            uint _1471 = _1420 & 2147483647u;
            SV_Target_1.x = (_1471 > 2139095040u) ? 0.0f : ((_1471 == 2139095040u) ? asfloat((_1420 & 2147483648u) | 1199562752u) : _1419);
            uint _1480 = _1428 & 2147483647u;
            SV_Target_1.y = (_1480 > 2139095040u) ? 0.0f : ((_1480 == 2139095040u) ? asfloat((_1428 & 2147483648u) | 1199562752u) : _1427);
            uint _1489 = _1044 & 2147483647u;
            SV_Target_1.z = (_1489 > 2139095040u) ? 0.0f : ((_1489 == 2139095040u) ? asfloat((_1044 & 2147483648u) | 1199562752u) : _1043);
            demote_cond(_1429);
            uint _1498 = _1126 & 2147483647u;
            SV_Target_2.x = (_1498 > 2139095040u) ? 0.0f : ((_1498 == 2139095040u) ? asfloat((_1126 & 2147483648u) | 1199562752u) : _1125);
            uint _1507 = _1091 & 2147483647u;
            SV_Target_2.y = (_1507 > 2139095040u) ? 0.0f : ((_1507 == 2139095040u) ? asfloat((_1091 & 2147483648u) | 1199562752u) : _1090);
            return;
        }
        _879 = _864;
    }
    else
    {
        _879 = _183;
    }
    demote_cond(!_879);
}

SPIRV_Cross_Output main(SPIRV_Cross_Input stage_input)
{
    gl_FragCoord = stage_input.gl_FragCoord;
    gl_FragCoord.w = 1.0 / gl_FragCoord.w;
    gl_FrontFacing = stage_input.gl_FrontFacing;
    TEXCOORD = stage_input.TEXCOORD;
    TEXCOORD_1 = stage_input.TEXCOORD_1;
    TEXCOORD_2 = stage_input.TEXCOORD_2;
    TEXCOORD_4 = stage_input.TEXCOORD_4;
    TEXCOORD_5 = stage_input.TEXCOORD_5;
    TEXCOORD_6 = stage_input.TEXCOORD_6;
    TEXCOORD_7 = stage_input.TEXCOORD_7;
    frag_main();
    SPIRV_Cross_Output stage_output;
    stage_output.SV_Target = SV_Target;
    stage_output.SV_Target_1 = SV_Target_1;
    stage_output.SV_Target_2 = SV_Target_2;
    return stage_output;
}
