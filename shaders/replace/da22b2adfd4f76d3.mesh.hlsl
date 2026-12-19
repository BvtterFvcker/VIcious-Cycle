// da22b2adfd4f76d3, mesh: a mesh program of the scene's main draw into six targets and depth (paired with pixel d4f7cbbbf181e452); among the costliest programs of a frame by the card's own timing.
//
// Made from the layer's translation turned into HLSL (dxil-spirv, then SPIRV-Cross; README "From a
// translation"), translated with this host's view-heap limits (null slot 999999, title slots to 606782, the
// heap view at 606783), with its bindings restored as the translation makes them: heap views through
// ResourceDescriptorHeap typed as the translation's handles (non-uniform where the translation marks them so),
// the table lists t252 space1, the slot shifts t253 space1, the root view t3 space1, user data b0 space0 (16 dwords).
// Its signature is the translation's, element for element: semantics, registers, masks, interpolation.
// Then changed for speed:
//
// - The console's legacy multiply (0 times anything is 0) is a plain multiply where neither operand can be
//   infinite or NaN: values from memory, textures, constants and arithmetic on them. Where a division by a
//   computed value, a square root, log, power or exponent feeds an operand, the console's form stays (a
//   reciprocal square root alone does not keep it: its infinity needs a zero vector, whose component is the
//   operand that makes the product 0). 47 of 76 sites plain.
// - The program tells the card its own vertex and triangle counts, known before any vertex is worked on, in
//   place of the declared 128 and 128 with the rest of the triangles empty: the card neither sets up nor
//   stores the outputs a small meshlet does not have.
// - `precise` stays: the positions come out exactly as the title's other programs that draw the same
//   vertices make them.
//
// Every name is a number of the decompile. VICIOUS_SHADER_REPLACE_OFF=da22b2adfd4f76d3 runs the translation
// instead.

ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);
ByteAddressBuffer root_t3 : register(t3, space1);
cbuffer UserData : register(b0, space0)
{
    float4 user_m0[4] : packoffset(c0);
};

// The views the code takes from the view heap by index, typed as the translation's handles.
Buffer<float4> heap_Buffer_float4(uint i) { Buffer<float4> r = ResourceDescriptorHeap[i]; return r; }
ByteAddressBuffer heap_ByteAddressBuffer(uint i) { ByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }

static uint3 gl_WorkGroupID;
static uint gl_LocalInvocationIndex;
struct SPIRV_Cross_Input
{
    uint3 gl_WorkGroupID : SV_GroupID;
    uint gl_LocalInvocationIndex : SV_GroupIndex;
};

struct gl_MeshPerVertexEXT
{
    float4 gl_Position : SV_Position0;
    float4 gl_ClipDistance : SV_ClipDistance0;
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

void mesh_main(inout uint3 gl_PrimitiveTriangleIndicesEXT[128], inout gl_MeshPerVertexEXT gl_MeshVerticesEXT[128])
{
    uint _81 = gl_WorkGroupID.x * 128u;
    uint4 _108 = asuint(user_m0[2u]);
    uint _109 = _108.y;
    uint _110 = gl_LocalInvocationIndex & 63u;
    uint _122 = 24u & 31u;
    uint _129 = (_110 < 32u) ? 0u : (_110 - 32u);
    uint _137 = _81 >> 7u;
    uint4 _141 = asuint(user_m0[3u]);
    uint _142 = _141.y;
    uint _146 = (spvBitfieldUExtract((gl_LocalInvocationIndex >> 6u) << 24u, _122, min((4u & 31u), (32u - _122))) << 6u) + (countbits((_129 >= 32u) ? 4294967295u : ((1u << (_129 & 31u)) - 1u)) + countbits((_110 >= 32u) ? 4294967295u : ((1u << (_110 & 31u)) - 1u)));
    uint _226;
    uint _227;
    if ((_142 & 268435456u) == 0u)
    {
        uint _197 = asuint(asfloat(table_lists.Load<uint>((min((((_109 + 96u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _199 = (_197 >> 31u) != 0u;
        uint _203 = min((_199 ? 606783u : _197), 999999u);
        _226 = ((asuint(asfloat(heap_ByteAddressBuffer(_203).Load<uint>((min((_199 ? (_197 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_197, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)))), 2147483584u) >> 2u) * 4 + 0))) & 131071u) > _137) ? _137 : 0u;
        _227 = 0u;
    }
    else
    {
        uint _182 = asuint(heap_Buffer_float4(min(min((((_142 & 1023u) << 5u) >> 5u), 606782u), 999999u)).Load(min((((_142 >> 6u) & 2097136u) + _137), 134217727u)).x);
        _226 = WaveReadLaneFirst(_182) & 65535u;
        _227 = _182;
    }
    uint _237 = asuint(asfloat(table_lists.Load<uint>((min((((_109 + 96u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _239 = (_237 >> 31u) != 0u;
    uint _242 = min((_239 ? 606783u : _237), 999999u);
    uint _252 = _239 ? (_237 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_237, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _259 = 4u + _252;
    uint _268 = (_226 << 4u) | 12u;
    uint _270 = _268 + _252;
    uint _278 = asuint(asfloat(heap_ByteAddressBuffer(_242).Load<uint>((min(((_270 < _252) ? _268 : _270), 2147483584u) >> 2u) * 4 + 0)));
    uint _279 = _268 + 4u;
    uint _280 = _279 + _252;
    uint _288 = asuint(asfloat(heap_ByteAddressBuffer(_242).Load<uint>((min(((_280 < _252) ? _279 : _280), 2147483584u) >> 2u) * 4 + 0)));
    uint _295 = 7u & 31u;
    uint _301 = (_278 & 127u) + 1u;
    uint _2009 = spvBitfieldUExtract(_278, _295, min((7u & 31u), (32u - _295))) + 1u;
    bool no_outputs = ((_301 == 0u) || (_2009 == 0u)) || ((_301 > 128u) || (_2009 > 128u));
    uint triangles_out = no_outputs ? 0u : _2009;
    SetMeshOutputCounts(no_outputs ? 0u : _301, triangles_out);
    if (gl_LocalInvocationIndex < triangles_out)
    {
        gl_PrimitiveTriangleIndicesEXT[gl_LocalInvocationIndex] = uint3(0u, 0u, 0u);
    }
    uint _304 = ((asuint(asfloat(heap_ByteAddressBuffer(_242).Load<uint>((min(_252, 2147483584u) >> 2u) * 4 + 0))) << 4u) & 2097136u) | 12u;
    bool _305 = _301 > _146;
    uint _1955;
    uint _1956;
    uint _1957;
    uint _1958;
    uint _1959;
    uint _1960;
    uint _1961;
    uint _1962;
    uint _1963;
    uint _1964;
    uint _1965;
    uint _1966;
    uint _1967;
    uint _1968;
    uint _1969;
    uint _1970;
    uint _1971;
    uint _1972;
    uint _1973;
    uint _1974;
    uint _1975;
    uint _1976;
    uint _1977;
    uint _1978;
    uint _1979;
    uint _1980;
    uint _1981;
    uint _1982;
    uint _1983;
    uint _1984;
    uint _1985;
    uint _1986;
    uint _1987;
    uint _1988;
    uint _1989;
    uint _1990;
    uint _1991;
    uint _1992;
    uint _1993;
    uint _1994;
    uint _1995;
    uint _1996;
    uint _1997;
    uint _1998;
    uint _1999;
    uint _2000;
    uint _2001;
    uint _2002;
    uint _2003;
    uint _2004;
    uint _2005;
    uint _2006;
    uint _2007;
    uint _2008;
    if (_305)
    {
        uint _315 = asuint(asfloat(root_t3.Load<uint>((min(0u, 2147483584u) >> 2u) * 4 + 0)));
        uint _321 = asuint(asfloat(root_t3.Load<uint>((min(4u, 2147483584u) >> 2u) * 4 + 0)));
        uint _328 = asuint(asfloat(root_t3.Load<uint>((min(8u, 2147483584u) >> 2u) * 4 + 0)));
        uint _334 = asuint(asfloat(root_t3.Load<uint>((min(12u, 2147483584u) >> 2u) * 4 + 0)));
        uint _359 = asuint(asfloat(root_t3.Load<uint>((min(108u, 2147483584u) >> 2u) * 4 + 0)));
        float _383 = asfloat(root_t3.Load<uint>((min(124u, 2147483584u) >> 2u) * 4 + 0));
        uint _388 = (_146 << 1u) + ((((((_278 << 2u) & 65536u) | (_288 & 65535u)) << 1u) + _304) + (asuint(asfloat(heap_ByteAddressBuffer(_242).Load<uint>((min(((_259 < _252) ? 4u : _259), 2147483584u) >> 2u) * 4 + 0))) << 2u));
        uint _389 = 2147483644u & _388;
        uint _392 = _389 + _252;
        uint _400 = asuint(asfloat(heap_ByteAddressBuffer(_242).Load<uint>((min(((_392 < _252) ? _389 : _392), 2147483584u) >> 2u) * 4 + 0)));
        uint _416 = (((1u == (1u & (_388 >> 1u))) ? (_400 >> 16u) : (65535u & _400)) << 8u) >> 8u;
        uint _420 = min(((((((_315 >> 3u) & 60u) << 8u) >> 8u) * _416) + ((_315 >> 7u) & 33554428u)), 2147483584u) >> 2u;
        float2 _428 = asfloat(root_t3.Load2(_420 * 4 + 0));
        uint _430 = asuint(_428.x);
        uint _432 = asuint(_428.y);
        uint _433 = _432 << 8u;
        uint _449 = asuint(mad(float(_432 >> 16u), asfloat(root_t3.Load<uint>((min(120u, 2147483584u) >> 2u) * 4 + 0)), asfloat(root_t3.Load<uint>((min(104u, 2147483584u) >> 2u) * 4 + 0))));
        uint _452 = asuint(mad(float(_430 >> 8u), asfloat(root_t3.Load<uint>((min(112u, 2147483584u) >> 2u) * 4 + 0)), asfloat(root_t3.Load<uint>((min(96u, 2147483584u) >> 2u) * 4 + 0))));
        uint _454 = asuint(mad(float(((_430 & 255u) | (((_433 >> 8u) & 255u) << 8u)) | (((_433 >> 16u) & 255u) << 16u)), asfloat(root_t3.Load<uint>((min(116u, 2147483584u) >> 2u) * 4 + 0)), asfloat(root_t3.Load<uint>((min(100u, 2147483584u) >> 2u) * 4 + 0))));
        uint _459;
        uint _460;
        uint _461;
        if (_359 == 0u)
        {
            _459 = _452;
            _460 = _454;
            _461 = _449;
        }
        else
        {
            bool _455 = _359 == 1u;
            _459 = _455 ? _452 : _449;
            _460 = _455 ? _449 : _454;
            _461 = _455 ? _454 : _452;
        }
        uint _475 = asuint(asfloat(root_t3.Load<uint>((min(((((((_328 >> 3u) & 60u) << 8u) >> 8u) * _416) + ((_328 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0)));
        bool _476 = int(0u) > int(_475);
        uint _619;
        uint _620;
        uint _621;
        uint _622;
        uint _623;
        uint _624;
        if (_476)
        {
            uint _480 = 10u & 31u;
            float _486 = mad(0.00195503421127796173095703125f, float(1023u & _475), -1.0f);
            float _489 = mad(0.00195503421127796173095703125f, float(spvBitfieldUExtract(_475, _480, min((10u & 31u), (32u - _480)))), -1.0f);
            precise float _491 = 1.0f - abs(_486);
            precise float _496 = _491 - abs(_489);
            precise float _497 = (-0.0f) - _496;
            uint _506 = asuint(clamp(((asuint(_497) & 2147483647u) == 0u) ? _497 : max(_497, _497), 0.0f, 1.0f));
            uint _507 = _506 ^ 2147483648u;
            precise float _512 = asfloat((0.0f <= _489) ? _507 : _506) + _489;
            uint _515 = 20u & 31u;
            precise float _521 = asfloat((0.0f <= _486) ? _507 : _506) + _486;
            precise float _522 = _512 * _512;
            float _525 = mad(float(spvBitfieldUExtract(_475, _515, min((10u & 31u), (32u - _515)))), 0.00614192150533199310302734375f, -3.1415927410125732421875f);
            precise float _529 = 0.15915493667125701904296875f * _525;
            float _533 = rsqrt(mad(_496, _496, mad(_521, _521, _522)));
            precise float _535 = _533 * _496;
            bool _536 = _533 == 0.0f;
            float _539 = (_536 || (_496 == 0.0f)) ? 0.0f : _535;
            precise float _541 = _512 * _533;
            float _544 = ((_512 == 0.0f) || _536) ? 0.0f : _541;
            precise float _546 = (-0.0f) - trunc(_529);
            float _547 = mad(_525, 0.15915493667125701904296875f, _546);
            precise float _548 = _521 * _533;
            float _551 = ((_521 == 0.0f) || _536) ? 0.0f : _548;
            float _557 = asfloat((0.0f <= _539) ? 1065353216u : 3212836864u);
            precise float _560 = _547 - round(_547);
            float _562 = (_547 == 0.0f) ? _547 : _560;
            precise float _563 = _562 * 6.283185482025146484375f;
            float _566 = abs(_562);
            float _569 = (_566 == 0.5f) ? 0.0f : sin(_563);
            precise float _570 = _557 * _551;
            bool _571 = _557 == 0.0f;
            bool _572 = _551 == 0.0f;
            float _574 = _570;
            precise float _575 = 1.0f / mad(_533, _496, _557);
            float _579 = (_566 == 0.25f) ? 0.0f : cos(_563);
            precise float _580 = _544 * _575;
            bool _581 = _544 == 0.0f;
            bool _582 = _575 == 0.0f;
            float _584 = (_581 || _582) ? 0.0f : _580;
            precise float _585 = _575 * _551;
            precise float _588 = (-0.0f) - _557;
            float _589 = mad(_584, _544, _588);
            precise float _590 = _584 * _551;
            float _593 = ((_584 == 0.0f) || _572) ? 0.0f : _590;
            precise float _595 = _589 * _569;
            bool _597 = _569 == 0.0f;
            precise float _600 = _557 * _593;
            bool _601 = _593 == 0.0f;
            precise float _604 = _593 * _569;
            precise float _607 = _544 * _569;
            precise float _610 = (-0.0f) - (((_589 == 0.0f) || _597) ? 0.0f : _595);
            precise float _613 = (-0.0f) - ((_601 || _597) ? 0.0f : _604);
            precise float _616 = (-0.0f) - (_607);
            _619 = asuint(_551);
            _620 = asuint(_544);
            _621 = asuint(_539);
            _622 = asuint(mad(_574, _579, _616));
            _623 = asuint(mad((_571 || _601) ? 0.0f : _600, _579, _610));
            _624 = asuint(mad(mad((_582 || _572) ? 0.0f : _585, _574, -1.0f), _579, _613));
        }
        else
        {
            _619 = 0u;
            _620 = 0u;
            _621 = 0u;
            _622 = 0u;
            _623 = 0u;
            _624 = 0u;
        }
        uint _733;
        uint _734;
        uint _735;
        uint _736;
        uint _737;
        uint _738;
        if (_476)
        {
            _733 = _619;
            _734 = _620;
            _735 = _621;
            _736 = _622;
            _737 = _623;
            _738 = _624;
        }
        else
        {
            uint _626 = 16u & 31u;
            uint _633 = 23u & 31u;
            float _643 = mad(0.007843137718737125396728515625f, float(_475 & 255u), -1.0f);
            float _647 = mad(0.007843137718737125396728515625f, float((_475 >> 8u) & 255u), -1.0f);
            float _648 = mad(0.015748031437397003173828125f, float(spvBitfieldUExtract(_475, _626, min((7u & 31u), (32u - _626))) & 255u), -1.0f);
            precise float _651 = 1.0f - abs(_643);
            float _652 = mad(0.015748031437397003173828125f, float(spvBitfieldUExtract(_475, _633, min((7u & 31u), (32u - _633))) & 255u), -1.0f);
            precise float _655 = 1.0f - abs(_648);
            precise float _657 = _651 - abs(_647);
            precise float _659 = _655 - abs(_652);
            precise float _660 = (-0.0f) - _657;
            uint _667 = asuint(clamp(((asuint(_660) & 2147483647u) == 0u) ? _660 : max(_660, _660), 0.0f, 1.0f));
            precise float _668 = (-0.0f) - _659;
            uint _675 = asuint(clamp(((asuint(_668) & 2147483647u) == 0u) ? _668 : max(_668, _668), 0.0f, 1.0f));
            uint _676 = _667 ^ 2147483648u;
            precise float _680 = asfloat((0.0f <= _647) ? _676 : _667) + _647;
            uint _681 = _675 ^ 2147483648u;
            precise float _685 = asfloat((0.0f <= _652) ? _681 : _675) + _652;
            precise float _689 = asfloat((0.0f <= _643) ? _676 : _667) + _643;
            precise float _691 = _680 * _680;
            precise float _693 = asfloat((0.0f <= _648) ? _681 : _675) + _648;
            precise float _694 = _685 * _685;
            float _699 = rsqrt(mad(_657, _657, mad(_689, _689, _691)));
            float _700 = rsqrt(mad(_659, _659, mad(_693, _693, _694)));
            precise float _701 = _689 * _699;
            bool _703 = _699 == 0.0f;
            precise float _707 = _680 * _699;
            precise float _712 = _699 * _657;
            precise float _717 = _693 * _700;
            bool _719 = _700 == 0.0f;
            precise float _723 = _685 * _700;
            precise float _728 = _700 * _659;
            _733 = asuint(((_689 == 0.0f) || _703) ? 0.0f : _701);
            _734 = asuint(((_680 == 0.0f) || _703) ? 0.0f : _707);
            _735 = asuint((_703 || (_657 == 0.0f)) ? 0.0f : _712);
            _736 = asuint((_719 || (_659 == 0.0f)) ? 0.0f : _728);
            _737 = asuint(((_685 == 0.0f) || _719) ? 0.0f : _723);
            _738 = asuint(((_693 == 0.0f) || _719) ? 0.0f : _717);
        }
        uint _750 = (((((_321 >> 3u) & 60u) << 8u) >> 8u) * _416) + ((_321 >> 7u) & 33554428u);
        uint _804;
        uint _805;
        uint _806;
        uint _807;
        if ((_321 & 15u) != 6u)
        {
            uint _782 = min(_750, 2147483584u) >> 2u;
            float4 _795 = asfloat(root_t3.Load4(_782 * 4 + 0));
            _804 = asuint(_795.x);
            _805 = asuint(_795.y);
            _806 = asuint(_795.z);
            _807 = asuint(_795.w);
        }
        else
        {
            uint _760 = asuint(asfloat(root_t3.Load<uint>((min(_750, 2147483584u) >> 2u) * 4 + 0)));
            precise float _763 = float(_760 & 255u) / 255.0f;
            precise float _769 = float((_760 >> 8u) & 255u) / 255.0f;
            precise float _774 = float((_760 >> 16u) & 255u) / 255.0f;
            precise float _779 = float((_760 >> 24u) & 255u) / 255.0f;
            _804 = asuint(_763);
            _805 = asuint(_769);
            _806 = asuint(_774);
            _807 = asuint(_779);
        }
        uint _814 = asuint(asfloat(root_t3.Load<uint>((min(44u, 2147483584u) >> 2u) * 4 + 0)));
        uint _821 = asuint(asfloat(root_t3.Load<uint>((min(48u, 2147483584u) >> 2u) * 4 + 0)));
        uint _828 = asuint(asfloat(root_t3.Load<uint>((min(52u, 2147483584u) >> 2u) * 4 + 0)));
        uint _835 = asuint(asfloat(root_t3.Load<uint>((min(56u, 2147483584u) >> 2u) * 4 + 0)));
        uint _853 = asuint(asfloat(root_t3.Load<uint>((min(((((((_821 >> 3u) & 60u) << 8u) >> 8u) * _416) + ((_821 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0)));
        precise float _856 = float(_853 & 255u) / 255.0f;
        precise float _861 = float((_853 >> 8u) & 255u) / 255.0f;
        precise float _866 = float((_853 >> 16u) & 255u) / 255.0f;
        precise float _871 = float((_853 >> 24u) & 255u) / 255.0f;
        uint _886 = asuint(asfloat(root_t3.Load<uint>((min(((((((_828 >> 3u) & 60u) << 8u) >> 8u) * _416) + ((_828 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0)));
        precise float _889 = float(_886 & 255u) / 255.0f;
        precise float _894 = float((_886 >> 8u) & 255u) / 255.0f;
        precise float _899 = float((_886 >> 16u) & 255u) / 255.0f;
        precise float _903 = float((_886 >> 24u) & 255u) / 255.0f;
        uint _908 = (((((_334 >> 3u) & 60u) << 8u) >> 8u) * _416) + ((_334 >> 7u) & 33554428u);
        uint _955;
        uint _956;
        if ((_334 & 15u) != 2u)
        {
            uint _929 = asuint(asfloat(root_t3.Load<uint>((min(_908, 2147483584u) >> 2u) * 4 + 0)));
            precise float _934 = float(int(uint(int((_929 & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _936 = max(_934, -1.0f);
            precise float _942 = float(int(uint(int(((_929 >> 16u) & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _943 = max(_942, -1.0f);
            precise float _944 = _383 * _936;
            bool _945 = _383 == 0.0f;
            precise float _950 = _383 * _943;
            _955 = asuint(_944);
            _956 = asuint(_950);
        }
        else
        {
            uint _912 = min(_908, 2147483584u) >> 2u;
            float2 _919 = asfloat(root_t3.Load2(_912 * 4 + 0));
            _955 = asuint(_919.x);
            _956 = asuint(_919.y);
        }
        uint _962 = asuint(asfloat(root_t3.Load<uint>((min(16u, 2147483584u) >> 2u) * 4 + 0)));
        uint _971 = (((((_962 >> 3u) & 60u) << 8u) >> 8u) * _416) + ((_962 >> 7u) & 33554428u);
        uint _1016;
        uint _1017;
        if ((_962 & 15u) != 2u)
        {
            uint _991 = asuint(asfloat(root_t3.Load<uint>((min(_971, 2147483584u) >> 2u) * 4 + 0)));
            precise float _996 = float(int(uint(int((_991 & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _997 = max(_996, -1.0f);
            precise float _1003 = float(int(uint(int(((_991 >> 16u) & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _1004 = max(_1003, -1.0f);
            precise float _1005 = _383 * _997;
            bool _1006 = _383 == 0.0f;
            precise float _1011 = _383 * _1004;
            _1016 = asuint(_1005);
            _1017 = asuint(_1011);
        }
        else
        {
            uint _974 = min(_971, 2147483584u) >> 2u;
            float2 _981 = asfloat(root_t3.Load2(_974 * 4 + 0));
            _1016 = asuint(_981.x);
            _1017 = asuint(_981.y);
        }
        uint _1025 = (((((_835 >> 3u) & 60u) << 8u) >> 8u) * _416) + ((_835 >> 7u) & 33554428u);
        uint _1071;
        uint _1072;
        if ((_835 & 15u) != 2u)
        {
            uint _1046 = asuint(asfloat(root_t3.Load<uint>((min(_1025, 2147483584u) >> 2u) * 4 + 0)));
            precise float _1051 = float(int(uint(int((_1046 & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _1052 = max(_1051, -1.0f);
            precise float _1058 = float(int(uint(int(((_1046 >> 16u) & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _1059 = max(_1058, -1.0f);
            precise float _1060 = _383 * _1052;
            bool _1061 = _383 == 0.0f;
            precise float _1066 = _383 * _1059;
            _1071 = asuint(_1060);
            _1072 = asuint(_1066);
        }
        else
        {
            uint _1029 = min(_1025, 2147483584u) >> 2u;
            float2 _1036 = asfloat(root_t3.Load2(_1029 * 4 + 0));
            _1071 = asuint(_1036.x);
            _1072 = asuint(_1036.y);
        }
        uint _1086 = asuint(asfloat(root_t3.Load<uint>((min(((((((_814 >> 3u) & 60u) << 8u) >> 8u) * _416) + ((_814 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0)));
        precise float _1089 = float(_1086 & 1023u) / 1023.0f;
        precise float _1094 = float((_1086 >> 10u) & 1023u) / 1023.0f;
        precise float _1098 = float((_1086 >> 20u) & 1023u) / 1023.0f;
        precise float _1102 = float((_1086 >> 30u) & 3u) / 3.0f;
        precise float _1104 = 255.0f * _899;
        precise float _1107 = 1.0f - _889;
        float _1108 = round(_1104);
        precise float _1109 = 0.0625f * _1108;
        uint _1122 = asuint(asfloat(table_lists.Load<uint>((min((((_109 + 160u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1124 = (_1122 >> 31u) != 0u;
        uint _1127 = min((_1124 ? 606783u : _1122), 999999u);
        uint _1137 = _1124 ? (_1122 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1122, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1138 = 68u + _1137;
        float _1146 = asfloat(heap_ByteAddressBuffer(_1127).Load<uint>((min(((_1138 < _1137) ? 68u : _1138), 2147483584u) >> 2u) * 4 + 0));
        uint _1147 = 72u + _1137;
        float _1155 = asfloat(heap_ByteAddressBuffer(_1127).Load<uint>((min(((_1147 < _1137) ? 72u : _1147), 2147483584u) >> 2u) * 4 + 0));
        uint _1165 = asuint(asfloat(table_lists.Load<uint>((min((((_109 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1167 = (_1165 >> 31u) != 0u;
        uint _1170 = min((_1167 ? 606783u : _1165), 999999u);
        uint _1180 = _1167 ? (_1165 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1165, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        float _1185 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(_1180, 2147483584u) >> 2u) * 4 + 0));
        uint _1186 = 4u + _1180;
        float _1193 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1186 < _1180) ? 4u : _1186), 2147483584u) >> 2u) * 4 + 0));
        uint _1194 = 8u + _1180;
        float _1201 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1194 < _1180) ? 8u : _1194), 2147483584u) >> 2u) * 4 + 0));
        uint _1211 = asuint(asfloat(table_lists.Load<uint>((min((((_109 + 256u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1213 = (_1211 >> 31u) != 0u;
        uint _1216 = _1213 ? (_1211 << 4u) : 0u;
        uint _1217 = min((_1213 ? 606783u : _1211), 999999u);
        uint _1222 = min((_1216 + 352u), 2147483584u) >> 2u;
        float4 _1235 = asfloat(heap_ByteAddressBuffer(_1217).Load4(_1222 * 4 + 0));
        float _1236 = _1235.x;
        float _1237 = _1235.y;
        float _1238 = _1235.z;
        float _1239 = _1235.w;
        uint _1243 = min((_1216 + 368u), 2147483584u) >> 2u;
        float4 _1256 = asfloat(heap_ByteAddressBuffer(_1217).Load4(_1243 * 4 + 0));
        uint _1264 = min((_1216 + 384u), 2147483584u) >> 2u;
        float4 _1277 = asfloat(heap_ByteAddressBuffer(_1217).Load4(_1264 * 4 + 0));
        uint _1285 = min((_1216 + 400u), 2147483584u) >> 2u;
        float4 _1298 = asfloat(heap_ByteAddressBuffer(_1217).Load4(_1285 * 4 + 0));
        uint _1306 = min((_1216 + 416u), 2147483584u) >> 2u;
        float4 _1319 = asfloat(heap_ByteAddressBuffer(_1217).Load4(_1306 * 4 + 0));
        float _1320 = _1319.x;
        float _1321 = _1319.y;
        float _1322 = _1319.z;
        float _1323 = _1319.w;
        uint _1327 = min((_1216 + 432u), 2147483584u) >> 2u;
        float4 _1340 = asfloat(heap_ByteAddressBuffer(_1217).Load4(_1327 * 4 + 0));
        uint _1348 = min((_1216 + 448u), 2147483584u) >> 2u;
        float4 _1361 = asfloat(heap_ByteAddressBuffer(_1217).Load4(_1348 * 4 + 0));
        uint _1369 = min((_1216 + 464u), 2147483584u) >> 2u;
        float4 _1382 = asfloat(heap_ByteAddressBuffer(_1217).Load4(_1369 * 4 + 0));
        uint _1396 = asuint(asfloat(table_lists.Load<uint>((min((((_109 + 288u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1398 = (_1396 >> 31u) != 0u;
        uint _1402 = min((_1398 ? 606783u : _1396), 999999u);
        uint _1405 = min((_1398 ? (_1396 << 4u) : 0u), 2147483584u) >> 2u;
        float4 _1418 = asfloat(heap_ByteAddressBuffer(_1402).Load4(_1405 * 4 + 0));
        float _1420 = _1418.y;
        uint _1423 = 16u + _1180;
        float _1430 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1423 < _1180) ? 16u : _1423), 2147483584u) >> 2u) * 4 + 0));
        uint _1431 = 20u + _1180;
        float _1438 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1431 < _1180) ? 20u : _1431), 2147483584u) >> 2u) * 4 + 0));
        uint _1439 = 24u + _1180;
        float _1446 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1439 < _1180) ? 24u : _1439), 2147483584u) >> 2u) * 4 + 0));
        uint _1447 = 32u + _1180;
        float _1454 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1447 < _1180) ? 32u : _1447), 2147483584u) >> 2u) * 4 + 0));
        uint _1455 = 36u + _1180;
        float _1463 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1455 < _1180) ? 36u : _1455), 2147483584u) >> 2u) * 4 + 0));
        uint _1464 = 40u + _1180;
        float _1472 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1464 < _1180) ? 40u : _1464), 2147483584u) >> 2u) * 4 + 0));
        uint _1473 = 48u + _1180;
        uint _1481 = 52u + _1180;
        uint _1489 = 56u + _1180;
        uint _1497 = 64u + _1180;
        uint _1506 = 68u + _1180;
        uint _1514 = 72u + _1180;
        uint _1522 = 80u + _1180;
        uint _1531 = 84u + _1180;
        uint _1540 = 88u + _1180;
        uint _1549 = 96u + _1180;
        uint _1557 = 100u + _1180;
        uint _1565 = 104u + _1180;
        uint _1573 = 112u + _1180;
        uint _1581 = 116u + _1180;
        uint _1589 = 120u + _1180;
        float _1597 = floor(_1109);
        float _1598 = mad(-16.0f, _1597, _1108);
        precise float _1600 = 0.066666670143604278564453125f * _1597;
        float _1605 = asfloat(_461);
        precise float _1606 = _1185 * _1605;
        bool _1607 = _1185 == 0.0f;
        bool _1608 = _1605 == 0.0f;
        precise float _1611 = _1193 * _1605;
        bool _1612 = _1193 == 0.0f;
        precise float _1615 = _1201 * _1605;
        bool _1616 = _1201 == 0.0f;
        float _1619 = asfloat(_733);
        precise float _1620 = _1201 * _1619;
        bool _1621 = _1619 == 0.0f;
        precise float _1624 = _1185 * _1619;
        float _1627 = asfloat(_460);
        precise float _1631 = _1193 * _1619;
        float _1634 = asfloat(_734);
        float _1636 = asfloat(_459);
        precise float _1642 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1473 < _1180) ? 48u : _1473), 2147483584u) >> 2u) * 4 + 0)) + mad(_1454, _1636, mad(_1430, _1627, _1606));
        precise float _1646 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1481 < _1180) ? 52u : _1481), 2147483584u) >> 2u) * 4 + 0)) + mad(_1463, _1636, mad(_1438, _1627, _1611));
        precise float _1649 = _1642 * _1642;
        float _1650 = mad(asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1549 < _1180) ? 96u : _1549), 2147483584u) >> 2u) * 4 + 0)), _1636, mad(asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1522 < _1180) ? 80u : _1522), 2147483584u) >> 2u) * 4 + 0)), _1627, mad(asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1497 < _1180) ? 64u : _1497), 2147483584u) >> 2u) * 4 + 0)), _1605, asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1573 < _1180) ? 112u : _1573), 2147483584u) >> 2u) * 4 + 0)))));
        precise float _1652 = asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1489 < _1180) ? 56u : _1489), 2147483584u) >> 2u) * 4 + 0)) + mad(_1472, _1636, mad(_1446, _1627, _1615));
        float _1657 = asfloat(_738);
        precise float _1658 = _1193 * _1657;
        bool _1659 = _1657 == 0.0f;
        float _1662 = mad(asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1557 < _1180) ? 100u : _1557), 2147483584u) >> 2u) * 4 + 0)), _1636, mad(asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1531 < _1180) ? 84u : _1531), 2147483584u) >> 2u) * 4 + 0)), _1627, mad(asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1506 < _1180) ? 68u : _1506), 2147483584u) >> 2u) * 4 + 0)), _1605, asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1581 < _1180) ? 116u : _1581), 2147483584u) >> 2u) * 4 + 0)))));
        precise float _1663 = _1321 * _1650;
        bool _1665 = _1650 == 0.0f;
        float _1668 = mad(_1652, _1652, mad(_1646, _1646, _1649));
        float _1669 = mad(asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1565 < _1180) ? 104u : _1565), 2147483584u) >> 2u) * 4 + 0)), _1636, mad(asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1540 < _1180) ? 88u : _1540), 2147483584u) >> 2u) * 4 + 0)), _1627, mad(asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1514 < _1180) ? 72u : _1514), 2147483584u) >> 2u) * 4 + 0)), _1605, asfloat(heap_ByteAddressBuffer(_1170).Load<uint>((min(((_1589 < _1180) ? 120u : _1589), 2147483584u) >> 2u) * 4 + 0)))));
        precise float _1670 = _1320 * _1650;
        precise float _1674 = _1185 * _1657;
        precise float _1677 = _1236 * _1642;
        bool _1679 = _1642 == 0.0f;
        float _1682 = asfloat(_737);
        float _1686 = rsqrt(_1668);
        precise float _1689 = _1238 * _1642;
        precise float _1694 = _1322 * _1650;
        precise float _1698 = _1323 * _1650;
        float _1703 = asfloat(_735);
        float _1704 = mad(_1454, _1703, mad(_1430, _1634, _1624));
        float _1706 = asfloat(_736);
        float _1707 = mad(_1463, _1706, mad(_1438, _1682, (_1612 || _1659) ? 0.0f : _1658));
        precise float _1709 = _1201 * _1657;
        precise float _1713 = _1382.y + mad(_1361.y, _1669, mad(_1340.y, _1662, _1663));
        precise float _1716 = _1646 * _1686;
        bool _1717 = _1646 == 0.0f;
        bool _1718 = _1686 == 0.0f;
        float _1720 = (_1717 || _1718) ? 0.0f : _1716;
        float _1721 = mad(_1454, _1706, mad(_1430, _1682, (_1607 || _1659) ? 0.0f : _1674));
        float _1723 = mad(_1463, _1703, mad(_1438, _1634, _1631));
        precise float _1725 = _1707 * _1704;
        bool _1726 = _1707 == 0.0f;
        bool _1727 = _1704 == 0.0f;
        precise float _1731 = mad(_1361.x, _1669, mad(_1340.x, _1662, _1670)) + _1382.x;
        precise float _1732 = _1731 * 0.5f;
        precise float _1736 = _1298.x + mad(_1277.x, _1652, mad(_1256.x, _1646, _1677));
        precise float _1738 = _1720 * _1720;
        precise float _1739 = _1642 * _1686;
        float _1741 = (_1679 || _1718) ? 0.0f : _1739;
        precise float _1742 = _1146 * _1732;
        precise float _1749 = (-0.0f) - ((_1726 || _1727) ? 0.0f : _1725);
        float _1750 = mad(_1721, _1723, _1749);
        precise float _1751 = (-0.5f) * _1713;
        float _1754 = _1751;
        float _1755 = mad(_1472, _1703, mad(_1446, _1634, _1620));
        precise float _1759 = _1298.z + mad(_1277.z, _1652, mad(_1256.z, _1646, _1689));
        precise float _1761 = _1155 * _1754;
        float _1767 = asfloat((1u == (1u & (_475 >> 30u))) ? 3212836864u : 1065353216u);
        precise float _1768 = _1750 * _1767;
        bool _1770 = _1767 == 0.0f;
        float _1772 = ((_1750 == 0.0f) || _1770) ? 0.0f : _1768;
        precise float _1774 = _1237 * _1642;
        float _1778 = mad(_1472, _1706, mad(_1446, _1682, (_1616 || _1659) ? 0.0f : _1709));
        precise float _1780 = _1721 * _1755;
        bool _1782 = _1755 == 0.0f;
        precise float _1785 = _1239 * _1642;
        precise float _1789 = _1723 * _1646;
        bool _1790 = _1723 == 0.0f;
        precise float _1794 = _1778 * _1723;
        precise float _1798 = (-3.0f) + sqrt(_1668);
        precise float _1800 = (-0.0f) - (((_1721 == 0.0f) || _1782) ? 0.0f : _1780);
        float _1801 = mad(_1778, _1704, _1800);
        precise float _1804 = (-0.0f) - (((_1778 == 0.0f) || _1790) ? 0.0f : _1794);
        float _1805 = mad(_1707, _1755, _1804);
        precise float _1806 = 0.066666670143604278564453125f * _1798;
        float _1809 = clamp(_1806, 0.0f, 1.0f);
        precise float _1812 = _1298.y + mad(_1277.y, _1652, mad(_1256.y, _1646, _1774));
        precise float _1814 = _1801 * _1767;
        float _1817 = ((_1801 == 0.0f) || _1770) ? 0.0f : _1814;
        precise float _1819 = _1805 * _1767;
        float _1822 = ((_1805 == 0.0f) || _1770) ? 0.0f : _1819;
        precise float _1824 = _1652 * _1686;
        float _1827 = ((_1652 == 0.0f) || _1718) ? 0.0f : _1824;
        precise float _1828 = 0.800000011920928955078125f * _1809;
        precise float _1832 = _1420 * _1812;
        precise float _1837 = _1707 * _1646;
        precise float _1840 = _1298.w + mad(_1277.w, _1652, mad(_1256.w, _1646, _1785));
        precise float _1843 = _1817 * _1646;
        precise float _1849 = (-0.0f) - _1798;
        precise float _1850 = _1849 * 0.066666670143604278564453125f;
        precise float _1853 = (_1850) + 1.0f;
        float _1854 = clamp(_1853, 0.0f, 1.0f);
        precise float _1855 = 0.066666670143604278564453125f * _1598;
        precise float _1861 = _1382.z + mad(_1361.z, _1669, mad(_1340.z, _1662, _1694));
        precise float _1863 = _1382.w + mad(_1361.w, _1669, mad(_1340.w, _1662, _1698));
        float _1877 = mad(_1089, 2.0f, -1.0f);
        float _1879 = mad(_1094, 2.0f, -1.0f);
        float _1880 = mad(_1102, 2.0f, -1.0f);
        precise float _1881 = _1185 * _1877;
        bool _1882 = _1877 == 0.0f;
        precise float _1885 = _1201 * _1877;
        precise float _1888 = _1193 * _1877;
        float _1891 = mad(_1098, 2.0f, -1.0f);
        float _1895 = mad(_1454, _1891, mad(_1430, _1879, _1881));
        float _1897 = mad(_1472, _1891, mad(_1446, _1879, _1885));
        float _1899 = mad(_1463, _1891, mad(_1438, _1879, _1888));
        precise float _1901 = _1895 * _1755;
        precise float _1905 = _1897 * _1723;
        precise float _1909 = _1899 * _1704;
        bool _1910 = _1899 == 0.0f;
        precise float _1913 = _1899 * _1646;
        precise float _1916 = (-0.0f) - (_1901);
        float _1917 = mad(_1897, _1704, _1916);
        precise float _1919 = (-0.0f) - (_1905);
        float _1920 = mad(_1899, _1755, _1919);
        precise float _1921 = (-0.0f) - (_1909);
        float _1922 = mad(_1895, _1723, _1921);
        precise float _1924 = _1917 * _1880;
        bool _1926 = _1880 == 0.0f;
        float _1928 = _1924;
        precise float _1930 = _1920 * _1880;
        float _1933 = _1930;
        precise float _1935 = _1922 * _1880;
        float _1938 = _1935;
        precise float _1940 = _1854 * _1107;
        precise float _1948 = _1928 * _1646;
        _1955 = _804;
        _1956 = _805;
        _1957 = _806;
        _1958 = _807;
        _1959 = asuint(_856);
        _1960 = asuint(_861);
        _1961 = asuint(_866);
        _1962 = asuint(_871);
        _1963 = asuint(_889);
        _1964 = asuint(_894);
        _1965 = asuint(_1855);
        _1966 = asuint(_903);
        _1967 = _955;
        _1968 = _956;
        _1969 = _1016;
        _1970 = _1017;
        _1971 = asuint(_1917);
        _1972 = asuint(_1600);
        _1973 = _1071;
        _1974 = _1072;
        _1975 = asuint(_1940);
        _1976 = asuint(mad(_1418.z, _1759, mad(_1418.w, _1840, mad(_1418.x, _1736, _1832))));
        _1977 = asuint(_1704);
        _1978 = asuint(_1723);
        _1979 = asuint(_1755);
        _1980 = asuint(mad(0.20000000298023223876953125f, abs(mad(_1827, _1827, mad(_1741, _1741, _1738))), _1828));
        _1981 = asuint(_1721);
        _1982 = asuint(_1707);
        _1983 = asuint(_1778);
        _1984 = asuint(_1642);
        _1985 = asuint(_1646);
        _1986 = asuint(_1652);
        _1987 = asuint(_1736);
        _1988 = asuint(_1812);
        _1989 = asuint(_1759);
        _1990 = asuint(_1840);
        _1991 = asuint(_1822);
        _1992 = asuint(_1817);
        _1993 = asuint(_1772);
        _1994 = asuint(mad(_1778, _1652, mad(_1721, _1642, (_1726 || _1717) ? 0.0f : _1837)));
        _1995 = asuint(mad(_1772, _1652, mad(_1822, _1642, ((_1817 == 0.0f) || _1717) ? 0.0f : _1843)));
        _1996 = asuint(mad(_1755, _1652, mad(_1704, _1642, _1789)));
        _1997 = asuint(_1742);
        _1998 = asuint(_1761);
        _1999 = asuint(_1861);
        _2000 = asuint(_1863);
        _2001 = asuint(_1895);
        _2002 = asuint(_1899);
        _2003 = asuint(_1897);
        _2004 = asuint(_1933);
        _2005 = asuint(_1928);
        _2006 = asuint(_1938);
        _2007 = asuint(mad(_1897, _1652, mad(_1895, _1642, _1913)));
        _2008 = asuint(mad(_1938, _1652, mad(_1933, _1642, _1948)));
    }
    else
    {
        _1955 = _227;
        _1956 = 0u;
        _1957 = 0u;
        _1958 = 0u;
        _1959 = _81;
        _1960 = 0u;
        _1961 = 0u;
        _1962 = 0u;
        _1963 = 0u;
        _1964 = 0u;
        _1965 = 0u;
        _1966 = 0u;
        _1967 = 0u;
        _1968 = 0u;
        _1969 = 0u;
        _1970 = 0u;
        _1971 = 0u;
        _1972 = 0u;
        _1973 = 0u;
        _1974 = 0u;
        _1975 = 0u;
        _1976 = 0u;
        _1977 = 0u;
        _1978 = 0u;
        _1979 = 0u;
        _1980 = 0u;
        _1981 = 0u;
        _1982 = 0u;
        _1983 = 0u;
        _1984 = 0u;
        _1985 = 0u;
        _1986 = 0u;
        _1987 = 0u;
        _1988 = 0u;
        _1989 = 0u;
        _1990 = 0u;
        _1991 = 0u;
        _1992 = 0u;
        _1993 = 0u;
        _1994 = 0u;
        _1995 = 0u;
        _1996 = 0u;
        _1997 = 0u;
        _1998 = 0u;
        _1999 = 0u;
        _2000 = 0u;
        _2001 = 0u;
        _2002 = 0u;
        _2003 = 0u;
        _2004 = 0u;
        _2005 = 0u;
        _2006 = 0u;
        _2007 = 0u;
        _2008 = 0u;
    }
    bool _2011 = _2009 > _146;
    uint _2033;
    if (_2011)
    {
        uint _2014 = (((((_278 << 1u) & 65536u) | (_288 >> 16u)) + _146) << 2u) + _304;
        uint _2015 = _2014 + _252;
        uint _2023 = asuint(asfloat(heap_ByteAddressBuffer(_242).Load<uint>((min(((_2015 < _252) ? _2014 : _2015), 2147483584u) >> 2u) * 4 + 0)));
        _2033 = ((127u & _2023) | (130048u & (_2023 << 3u))) | (133169152u & (_2023 << 6u));
    }
    else
    {
        _2033 = _1971;
    }
    uint _2042 = WaveReadLaneFirst(uint((128u < _2009) || ((128u < _301) || ((_2009 == 0u) || (_301 == 0u)))));
    bool _2044 = (1u & _2042) == 1u;
    if (!(_2011 ? _2044 : true))
    {
        uint _2067 = 10u & 31u;
        uint _2072 = 20u & 31u;
        bool _2081 = _2011 && (!_2044);
        uint _2085 = ((_301 <= (1023u & _2033)) ? _2081 : ((_301 <= spvBitfieldUExtract(_2033, _2072, min((10u & 31u), (32u - _2072)))) ? _2081 : ((_301 <= spvBitfieldUExtract(_2033, _2067, min((10u & 31u), (32u - _2067)))) && _2081))) ? 2147483648u : _2033;
        uint _2087 = _2085 & 1023u;
        uint _2091 = (_2085 >> 10u) & 1023u;
        uint _2095 = (_2085 >> 20u) & 1023u;
        bool _2097 = (((int(_2085) < int(0u)) || (_2087 >= 128u)) || (_2091 >= 128u)) || (_2095 >= 128u);
        gl_PrimitiveTriangleIndicesEXT[gl_LocalInvocationIndex] = uint3(_2097 ? 0u : _2087, _2097 ? 0u : _2091, _2097 ? 0u : _2095);
    }
    if (!(_305 ? _2044 : true))
    {
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.x = asfloat(_1987);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.y = asfloat(_1988);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.z = asfloat(_1989);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.w = asfloat(_1990);
        float _2113 = asfloat(_1976);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_ClipDistance[0u] = _2113;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_ClipDistance[1u] = 0.0f;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_ClipDistance[2u] = 0.0f;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_ClipDistance[3u] = 0.0f;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_ClipDistance[0u] = _2113;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_ClipDistance[1u] = 0.0f;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_ClipDistance[2u] = 0.0f;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_ClipDistance[3u] = 0.0f;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR.x = asfloat(_1955);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR.y = asfloat(_1956);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR.z = asfloat(_1957);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR.w = asfloat(_1958);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.x = asfloat(_1959);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.y = asfloat(_1960);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.z = asfloat(_1961);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.w = asfloat(_1962);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_2.x = asfloat(_1963);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_2.y = asfloat(_1964);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_2.z = asfloat(_1965);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_2.w = asfloat(_1966);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.x = asfloat(_1967);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.y = asfloat(_1968);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.z = asfloat(_1969);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.w = asfloat(_1970);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_3.x = asfloat(_1984);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_3.y = asfloat(_1985);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_3.z = asfloat(_1986);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.x = asfloat(_1981);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.y = asfloat(_1982);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.z = asfloat(_1983);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_5.x = asfloat(_1991);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_5.y = asfloat(_1992);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_5.z = asfloat(_1993);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.x = asfloat(_2001);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.y = asfloat(_2002);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.z = asfloat(_2003);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_7.x = asfloat(_2004);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_7.y = asfloat(_2005);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_7.z = asfloat(_2006);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_8.x = asfloat(_1994);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_8.y = asfloat(_1995);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_8.z = asfloat(_1996);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_10.x = asfloat(_2007);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_10.y = asfloat(_2008);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_14.x = asfloat(_1997);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_14.y = asfloat(_1998);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_14.z = asfloat(_1999);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_14.w = asfloat(_2000);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_3 = asfloat(_1972);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.x = asfloat(_1973);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.y = asfloat(_1974);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_15 = asfloat(_1975);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.x = asfloat(_1977);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.y = asfloat(_1978);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.z = asfloat(_1979);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_16 = asfloat(_1980);
    }
}

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(SPIRV_Cross_Input stage_input, out indices uint3 gl_PrimitiveTriangleIndicesEXT[128], out vertices gl_MeshPerVertexEXT gl_MeshVerticesEXT[128])
{
    gl_WorkGroupID = stage_input.gl_WorkGroupID;
    gl_LocalInvocationIndex = stage_input.gl_LocalInvocationIndex;
    mesh_main(gl_PrimitiveTriangleIndicesEXT, gl_MeshVerticesEXT);
}
