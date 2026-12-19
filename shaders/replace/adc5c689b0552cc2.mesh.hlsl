// adc5c689b0552cc2, mesh: the foliage props' mesh program of the scene's main draw (paired with pixel 64ea0f3428db6a24); among the costliest programs of a frame by the card's own timing.
//
// Made from the layer's translation turned into HLSL (dxil-spirv, then SPIRV-Cross; README "From a
// translation"), translated with this host's view-heap limits (null slot 999999, title slots to 606782, the
// heap view at 606783), with its bindings restored as the translation makes them: heap views through
// ResourceDescriptorHeap typed as the translation's handles (non-uniform where the translation marks them so), heap samplers through
// SamplerDescriptorHeap,
// the table lists t252 space1, the slot shifts t253 space1, the root view t3 space1, user data b0 space0 (16 dwords), the immediate sampler s0 space0.
// Its signature is the translation's, element for element: semantics, registers, masks, interpolation.
// Then changed for speed:
//
// - The console's legacy multiply (0 times anything is 0) is a plain multiply where neither operand can be
//   infinite or NaN: values from memory, textures, constants and arithmetic on them. Where a division by a
//   computed value, a square root, log, power or exponent feeds an operand, the console's form stays (a
//   reciprocal square root alone does not keep it: its infinity needs a zero vector, whose component is the
//   operand that makes the product 0). 451 of 861 sites plain.
// - The program tells the card its own vertex and triangle counts, known before any vertex is worked on, in
//   place of the declared 128 and 128 with the rest of the triangles empty: the card neither sets up nor
//   stores the outputs a small meshlet does not have.
// - `precise` stays: the positions come out exactly as the title's other programs that draw the same
//   vertices make them.
//
// Every name is a number of the decompile. VICIOUS_SHADER_REPLACE_OFF=adc5c689b0552cc2 runs the translation
// instead.

ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);
ByteAddressBuffer root_t3 : register(t3, space1);
cbuffer UserData : register(b0, space0)
{
    float4 user_m0[4] : packoffset(c0);
};
SamplerState s0 : register(s0, space0);

// The views the code takes from the view heap by index, typed as the translation's handles.
Buffer<float4> heap_Buffer_float4(uint i) { Buffer<float4> r = ResourceDescriptorHeap[i]; return r; }
ByteAddressBuffer heap_ByteAddressBuffer(uint i) { ByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }
Texture1D<float4> heap_Texture1D_float4(uint i) { Texture1D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_Texture2D_float4(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture3D<float4> heap_Texture3D_float4(uint i) { Texture3D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_nu_Texture2D_float4(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[NonUniformResourceIndex(i)]; return r; }
SamplerState heap_sampler(uint i) { SamplerState r = SamplerDescriptorHeap[i]; return r; }
SamplerState heap_sampler_nu(uint i) { SamplerState r = SamplerDescriptorHeap[NonUniformResourceIndex(i)]; return r; }

static uint _1797;

static const uint _106[68] = { 1046688563u, 1051347596u, 1052755909u, 1052428586u, 1050253722u, 1046562734u, 1039516303u, 0u, 1061226507u, 1053573060u, 1040484550u, 1019827636u, 0u, 3156465418u, 3164854026u, 0u, 1055077171u, 1059736204u, 1061144517u, 1060817194u, 1058642330u, 1054951342u, 1047904911u, 0u, 1078003723u, 1070350276u, 1057261766u, 1036604852u, 0u, 3173242634u, 1034147594u, 0u, 3212902400u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u };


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
    float4 TEXCOORD : TEXCOORD0;
    float3 TEXCOORD_1 : TEXCOORD1;
    float COLOR_3 : COLOR3;
    float3 TEXCOORD_11 : TEXCOORD11;
    float3 TEXCOORD_2 : TEXCOORD2;
    float3 TEXCOORD_3 : TEXCOORD3;
    float3 TEXCOORD_4 : TEXCOORD4;
    nointerpolation uint TEXCOORD_5 : TEXCOORD5;
    float4 COLOR_1 : COLOR1;
    float4 TEXCOORD_6 : TEXCOORD6;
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

void mesh_main(inout uint3 gl_PrimitiveTriangleIndicesEXT[128], inout gl_MeshPerVertexEXT gl_MeshVerticesEXT[128])
{
    uint4 _147 = asuint(user_m0[2u]);
    uint _148 = _147.y;
    uint _149 = gl_LocalInvocationIndex & 63u;
    uint _162 = 24u & 31u;
    uint _169 = (_149 < 32u) ? 0u : (_149 - 32u);
    uint _177 = (gl_WorkGroupID.x * 128u) >> 7u;
    uint4 _181 = asuint(user_m0[3u]);
    uint _182 = _181.y;
    uint _183 = _182 >> 29u;
    uint _186 = (spvBitfieldUExtract((gl_LocalInvocationIndex >> 6u) << 24u, _162, min((4u & 31u), (32u - _162))) << 6u) + (countbits((_169 >= 32u) ? 4294967295u : ((1u << (_169 & 31u)) - 1u)) + countbits((_149 >= 32u) ? 4294967295u : ((1u << (_149 & 31u)) - 1u)));
    uint _204 = asuint(asfloat(table_lists.Load<uint>((min((((_148 + 96u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _206 = (_204 >> 31u) != 0u;
    uint _210 = min((_206 ? 606783u : _204), 999999u);
    uint _228 = _206 ? (_204 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_204, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _229 = 20u + _228;
    uint _241 = (asuint(asfloat(heap_ByteAddressBuffer(_210).Load<uint>((min(((_229 < _228) ? 20u : _229), 2147483584u) >> 2u) * 4 + 0))) * 48u) + 36u;
    bool _243 = _183 == 0u;
    uint _244 = _147.x;
    uint _254 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 2848u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _256 = (_254 >> 31u) != 0u;
    uint _259 = min((_256 ? 606783u : _254), 999999u);
    uint _269 = _256 ? (_254 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_254, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _270 = _241 + _269;
    uint _288 = asuint(asfloat(table_lists.Load<uint>((min((((_148 + 160u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _290 = (_288 >> 31u) != 0u;
    uint _293 = min((_290 ? 606783u : _288), 999999u);
    uint _303 = _290 ? (_288 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_288, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _309 = asuint(asfloat(heap_ByteAddressBuffer(_293).Load<uint>((min(_303, 2147483584u) >> 2u) * 4 + 0)));
    uint _404;
    uint _405;
    uint _406;
    uint _407;
    if (_243)
    {
        _404 = _177;
        _405 = _177;
        _406 = 0u;
        _407 = 0u;
    }
    else
    {
        uint _316 = _177 << (_183 & 31u);
        uint _317 = 12u + _303;
        uint _326 = asuint(asfloat(heap_ByteAddressBuffer(_293).Load<uint>((min(((_317 < _303) ? 12u : _317), 2147483584u) >> 2u) * 4 + 0)));
        uint _327 = _326 & 127u;
        uint _330 = 7u & 31u;
        uint _333 = spvBitfieldUExtract(_326, _330, min((7u & 31u), (32u - _330)));
        uint _334 = _327 + 1u;
        uint _339 = _333 + 1u;
        precise float _341 = 1.0f / float(_334 & 255u);
        precise float _343 = 4294966784.0f * _341;
        uint _349 = WaveReadLaneFirst(uint(_343));
        uint64_t _359 = uint64_t(_186);
        uint _363 = uint((_359 * uint64_t(_349 + uint((uint64_t(_349) * uint64_t((~_327) * _349)) >> 32ull))) >> 32ull);
        uint _366 = _186 - (_363 * _334);
        bool _367 = _334 <= _366;
        uint _368 = _367 ? (1u + _363) : _363;
        uint _373 = (_334 <= (_367 ? (_366 - _334) : _366)) ? (1u + _368) : _368;
        precise float _376 = 1.0f / float(_339 & 255u);
        precise float _377 = 4294966784.0f * _376;
        uint _381 = WaveReadLaneFirst(uint(_377));
        uint _392 = uint((_359 * uint64_t(_381 + uint((uint64_t(_381) * uint64_t((~_333) * _381)) >> 32ull))) >> 32ull);
        uint _395 = _186 - (_392 * _339);
        bool _396 = _339 <= _395;
        uint _397 = _396 ? (1u + _392) : _392;
        _404 = _316;
        _405 = _316 + _373;
        _406 = _373;
        _407 = (_339 <= (_396 ? (_395 - _339) : _395)) ? (1u + _397) : _397;
    }
    uint _410 = _309 & 131071u;
    uint _527;
    uint _528;
    if ((_182 & 268435456u) == 0u)
    {
        _527 = 0u;
        _528 = 4294967295u;
    }
    else
    {
        uint _515;
        uint _516;
        uint _517;
        bool _18905;
        uint _19250;
        uint _19253;
        if ((_182 & 134217728u) == 0u)
        {
            _19250 = _1797;
            _19253 = _1797;
            _515 = 0u;
            _516 = ((_182 >> 6u) & 2097136u) + _405;
            _517 = min((((_182 & 1023u) << 5u) >> 5u), 606782u);
            _18905 = true;
        }
        else
        {
            uint _419 = (_182 << 2u) & 536870908u;
            uint _430 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 2752u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _432 = (_430 >> 31u) != 0u;
            uint _435 = min((_432 ? 606783u : _430), 999999u);
            uint _445 = _432 ? (_430 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_430, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _446 = _419 + _445;
            uint _454 = asuint(asfloat(heap_ByteAddressBuffer(_435).Load<uint>((min(((_446 < _445) ? _419 : _446), 2147483584u) >> 2u) * 4 + 0)));
            uint _460;
            uint _461;
            if (_243)
            {
                _460 = 0u;
                _461 = _405;
            }
            else
            {
                uint _455 = _454 >> 15u;
                uint _457 = _455 + 4294967295u;
                _460 = _455;
                _461 = (_457 < _405) ? _457 : _405;
            }
            uint _462 = _454 & 32767u;
            uint _19249;
            uint _19252;
            uint _19255;
            uint _19256;
            uint _19257;
            bool _19258;
            if (_462 == 32767u)
            {
                _19249 = _460;
                _19252 = 4294967295u;
                _19255 = _1797;
                _19256 = _1797;
                _19257 = _1797;
                _19258 = false;
            }
            else
            {
                uint _474 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 1600u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _476 = (_474 >> 31u) != 0u;
                uint _479 = min((_476 ? 606783u : _474), 999999u);
                uint _489 = _476 ? (_474 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_474, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _490 = 2040u + _489;
                _19249 = _1797;
                _19252 = _1797;
                _19255 = _460;
                _19256 = (_462 << 4u) + _461;
                _19257 = min(((asuint(asfloat(heap_ByteAddressBuffer(_479).Load<uint>((min(((_490 < _489) ? 2040u : _490), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u);
                _19258 = true;
            }
            _19250 = _19249;
            _19253 = _19252;
            _515 = _19255;
            _516 = _19256;
            _517 = _19257;
            _18905 = _19258;
        }
        uint _19251;
        uint _19254;
        if (_18905)
        {
            _19251 = _515;
            _19254 = asuint(heap_Buffer_float4(min(_517, 999999u)).Load(min(_516, 134217727u)).x);
        }
        else
        {
            _19251 = _19250;
            _19254 = _19253;
        }
        _527 = _19251;
        _528 = _19254;
    }
    bool _529 = int(4294967295u) < int(_528);
    uint _534 = _529 ? (65535u & _528) : _405;
    uint _567;
    uint _568;
    if (_529)
    {
        _567 = _534;
        _568 = _529 ? (_528 >> 16u) : 0u;
    }
    else
    {
        precise float _537 = 1.0f / float(_410);
        precise float _538 = 4294966784.0f * _537;
        uint _542 = WaveReadLaneFirst(uint(_538));
        uint _554 = uint((uint64_t(_534) * uint64_t(_542 + uint((uint64_t(_542) * uint64_t((-_410) * _542)) >> 32ull))) >> 32ull);
        uint _557 = _534 - (_554 * _410);
        bool _558 = _410 <= _557;
        uint _560 = _558 ? (1u + _554) : _554;
        uint _561 = _558 ? (_557 - _410) : _557;
        bool _563 = _410 <= _561;
        _567 = _563 ? (_561 - _410) : _561;
        _568 = _563 ? (1u + _560) : _560;
    }
    uint _570 = 4u + _303;
    uint _579 = 12u + (_567 << 4u);
    uint _580 = _579 + _303;
    uint _584 = min(((_580 < _303) ? _579 : _580), 2147483584u) >> 2u;
    float2 _593 = asfloat(heap_ByteAddressBuffer(_293).Load2(_584 * 4 + 0));
    uint _595 = asuint(_593.x);
    uint _597 = asuint(_593.y);
    uint _601 = ((_309 << 4u) & 2097136u) | 12u;
    uint _605 = 127u & _595;
    uint _607 = 7u & 31u;
    uint _610 = spvBitfieldUExtract(_595, _607, min((7u & 31u), (32u - _607)));
    uint _615 = ((_595 << 2u) & 65536u) | (65535u & _597);
    uint _616 = 1u + _605;
    uint _617 = 1u + _610;
    uint _621 = (_615 << 1u) + (_601 + (asuint(asfloat(heap_ByteAddressBuffer(_293).Load<uint>((min(((_570 < _303) ? 4u : _570), 2147483584u) >> 2u) * 4 + 0))) << 2u));
    uint _635;
    uint _636;
    uint _637;
    uint _638;
    uint _639;
    uint _640;
    if (_243)
    {
        _635 = 0u;
        _636 = _617;
        _637 = _186;
        _638 = _605;
        _639 = _616;
        _640 = _186;
    }
    else
    {
        uint _626 = _404 + (1u << (_183 & 31u));
        uint _629 = ((_626 < _527) ? _626 : _527) - _404;
        uint _631 = _617 * _407;
        _635 = _616 * _407;
        _636 = _629 * _617;
        _637 = _186 - _631;
        _638 = _631;
        _639 = _629 * _616;
        _640 = _186 - (_616 * _406);
    }
    uint _641 = WaveReadLaneFirst(_639);
    uint _642 = WaveReadLaneFirst(_636);
    bool no_outputs = ((_641 == 0u) || (_642 == 0u)) || ((_641 > 128u) || (_642 > 128u));
    uint triangles_out = no_outputs ? 0u : _642;
    SetMeshOutputCounts(no_outputs ? 0u : _641, triangles_out);
    if (gl_LocalInvocationIndex < triangles_out)
    {
        gl_PrimitiveTriangleIndicesEXT[gl_LocalInvocationIndex] = uint3(0u, 0u, 0u);
    }
    uint _18179;
    uint _18180;
    uint _18181;
    uint _18182;
    uint _18183;
    uint _18184;
    uint _18185;
    uint _18186;
    uint _18187;
    uint _18188;
    uint _18189;
    uint _18190;
    uint _18191;
    uint _18192;
    uint _18193;
    uint _18194;
    uint _18195;
    uint _18196;
    uint _18197;
    uint _18198;
    uint _18199;
    uint _18200;
    uint _18201;
    uint _18202;
    uint _18203;
    uint _18204;
    uint _18205;
    uint _18206;
    uint _18207;
    uint _18208;
    uint _18209;
    uint _18210;
    uint _18211;
    uint _18212;
    if (_186 < _639)
    {
        uint _645 = (_640 << 1u) + _621;
        uint _651 = asuint(asfloat(root_t3.Load<uint>((min(0u, 2147483584u) >> 2u) * 4 + 0)));
        uint _657 = asuint(asfloat(root_t3.Load<uint>((min(4u, 2147483584u) >> 2u) * 4 + 0)));
        uint _664 = asuint(asfloat(root_t3.Load<uint>((min(8u, 2147483584u) >> 2u) * 4 + 0)));
        uint _670 = asuint(asfloat(root_t3.Load<uint>((min(12u, 2147483584u) >> 2u) * 4 + 0)));
        uint _671 = 2147483644u & _645;
        uint _674 = _671 + _303;
        uint _682 = asuint(asfloat(heap_ByteAddressBuffer(_293).Load<uint>((min(((_674 < _303) ? _671 : _674), 2147483584u) >> 2u) * 4 + 0)));
        uint _707 = asuint(asfloat(root_t3.Load<uint>((min(108u, 2147483584u) >> 2u) * 4 + 0)));
        float _731 = asfloat(root_t3.Load<uint>((min(124u, 2147483584u) >> 2u) * 4 + 0));
        uint _746 = (((1u == (1u & (_645 >> 1u))) ? (_682 >> 16u) : (65535u & _682)) << 8u) >> 8u;
        uint _750 = min(((((((_651 >> 3u) & 60u) << 8u) >> 8u) * _746) + ((_651 >> 7u) & 33554428u)), 2147483584u) >> 2u;
        float2 _757 = asfloat(root_t3.Load2(_750 * 4 + 0));
        uint _759 = asuint(_757.x);
        uint _761 = asuint(_757.y);
        uint _762 = _761 << 8u;
        uint _776 = asuint(mad(float(_761 >> 16u), asfloat(root_t3.Load<uint>((min(120u, 2147483584u) >> 2u) * 4 + 0)), asfloat(root_t3.Load<uint>((min(104u, 2147483584u) >> 2u) * 4 + 0))));
        uint _780 = asuint(mad(float(((_759 & 255u) | (((_762 >> 8u) & 255u) << 8u)) | (((_762 >> 16u) & 255u) << 16u)), asfloat(root_t3.Load<uint>((min(116u, 2147483584u) >> 2u) * 4 + 0)), asfloat(root_t3.Load<uint>((min(100u, 2147483584u) >> 2u) * 4 + 0))));
        uint _782 = asuint(mad(float(_759 >> 8u), asfloat(root_t3.Load<uint>((min(112u, 2147483584u) >> 2u) * 4 + 0)), asfloat(root_t3.Load<uint>((min(96u, 2147483584u) >> 2u) * 4 + 0))));
        uint _787;
        uint _788;
        uint _789;
        if (_707 == 0u)
        {
            _787 = _782;
            _788 = _780;
            _789 = _776;
        }
        else
        {
            bool _783 = _707 == 1u;
            _787 = _783 ? _782 : _776;
            _788 = _783 ? _776 : _780;
            _789 = _783 ? _780 : _782;
        }
        uint _803 = asuint(asfloat(root_t3.Load<uint>((min(((((((_664 >> 3u) & 60u) << 8u) >> 8u) * _746) + ((_664 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0)));
        bool _804 = int(0u) > int(_803);
        uint _944;
        uint _945;
        uint _946;
        uint _947;
        uint _948;
        uint _949;
        if (_804)
        {
            uint _808 = 10u & 31u;
            float _814 = mad(0.00195503421127796173095703125f, float(1023u & _803), -1.0f);
            float _817 = mad(0.00195503421127796173095703125f, float(spvBitfieldUExtract(_803, _808, min((10u & 31u), (32u - _808)))), -1.0f);
            precise float _819 = 1.0f - abs(_814);
            precise float _822 = _819 - abs(_817);
            precise float _823 = (-0.0f) - _822;
            uint _832 = asuint(clamp(((asuint(_823) & 2147483647u) == 0u) ? _823 : max(_823, _823), 0.0f, 1.0f));
            uint _833 = _832 ^ 2147483648u;
            precise float _838 = asfloat((0.0f <= _817) ? _833 : _832) + _817;
            uint _841 = 20u & 31u;
            precise float _846 = asfloat((0.0f <= _814) ? _833 : _832) + _814;
            precise float _847 = _838 * _838;
            float _850 = mad(float(spvBitfieldUExtract(_803, _841, min((10u & 31u), (32u - _841)))), 0.00614192150533199310302734375f, -3.1415927410125732421875f);
            precise float _854 = 0.15915493667125701904296875f * _850;
            float _858 = rsqrt(mad(_822, _822, mad(_846, _846, _847)));
            precise float _860 = (-0.0f) - trunc(_854);
            float _861 = mad(_850, 0.15915493667125701904296875f, _860);
            precise float _862 = _858 * _822;
            bool _863 = _858 == 0.0f;
            float _866 = (_863 || (_822 == 0.0f)) ? 0.0f : _862;
            precise float _868 = _838 * _858;
            float _871 = ((_838 == 0.0f) || _863) ? 0.0f : _868;
            precise float _873 = _846 * _858;
            float _876 = ((_846 == 0.0f) || _863) ? 0.0f : _873;
            precise float _879 = _861 - round(_861);
            float _881 = (_861 == 0.0f) ? _861 : _879;
            precise float _882 = _881 * 6.283185482025146484375f;
            float _885 = abs(_881);
            float _888 = (_885 == 0.25f) ? 0.0f : cos(_882);
            float _893 = asfloat((0.0f <= _866) ? 1065353216u : 3212836864u);
            float _898 = (_885 == 0.5f) ? 0.0f : sin(_882);
            precise float _899 = _893 * _876;
            bool _900 = _893 == 0.0f;
            bool _901 = _876 == 0.0f;
            float _903 = _899;
            precise float _904 = 1.0f / mad(_858, _822, _893);
            precise float _905 = _871 * _904;
            bool _906 = _871 == 0.0f;
            bool _907 = _904 == 0.0f;
            float _909 = (_906 || _907) ? 0.0f : _905;
            precise float _910 = _904 * _876;
            precise float _913 = _909 * _876;
            float _916 = ((_909 == 0.0f) || _901) ? 0.0f : _913;
            precise float _917 = (-0.0f) - _893;
            float _918 = mad(_909, _871, _917);
            precise float _920 = _893 * _916;
            bool _921 = _916 == 0.0f;
            precise float _924 = _916 * _898;
            bool _925 = _898 == 0.0f;
            precise float _928 = _918 * _898;
            precise float _932 = _871 * _898;
            precise float _935 = (-0.0f) - ((_921 || _925) ? 0.0f : _924);
            precise float _938 = (-0.0f) - (((_918 == 0.0f) || _925) ? 0.0f : _928);
            precise float _941 = (-0.0f) - (_932);
            _944 = asuint(_876);
            _945 = asuint(_866);
            _946 = asuint(_871);
            _947 = asuint(mad(_903, _888, _941));
            _948 = asuint(mad((_900 || _921) ? 0.0f : _920, _888, _938));
            _949 = asuint(mad(mad((_907 || _901) ? 0.0f : _910, _903, -1.0f), _888, _935));
        }
        else
        {
            _944 = 0u;
            _945 = 0u;
            _946 = 0u;
            _947 = _621;
            _948 = _639;
            _949 = _640;
        }
        uint _1058;
        uint _1059;
        uint _1060;
        uint _1061;
        uint _1062;
        uint _1063;
        if (_804)
        {
            _1058 = _944;
            _1059 = _945;
            _1060 = _946;
            _1061 = _947;
            _1062 = _948;
            _1063 = _949;
        }
        else
        {
            uint _951 = 16u & 31u;
            uint _958 = 23u & 31u;
            float _968 = mad(0.007843137718737125396728515625f, float(_803 & 255u), -1.0f);
            float _972 = mad(0.007843137718737125396728515625f, float((_803 >> 8u) & 255u), -1.0f);
            float _973 = mad(0.015748031437397003173828125f, float(spvBitfieldUExtract(_803, _951, min((7u & 31u), (32u - _951))) & 255u), -1.0f);
            precise float _976 = 1.0f - abs(_968);
            float _977 = mad(0.015748031437397003173828125f, float(spvBitfieldUExtract(_803, _958, min((7u & 31u), (32u - _958))) & 255u), -1.0f);
            precise float _980 = 1.0f - abs(_973);
            precise float _982 = _976 - abs(_972);
            precise float _984 = _980 - abs(_977);
            precise float _985 = (-0.0f) - _982;
            uint _992 = asuint(clamp(((asuint(_985) & 2147483647u) == 0u) ? _985 : max(_985, _985), 0.0f, 1.0f));
            precise float _993 = (-0.0f) - _984;
            uint _1000 = asuint(clamp(((asuint(_993) & 2147483647u) == 0u) ? _993 : max(_993, _993), 0.0f, 1.0f));
            uint _1001 = _992 ^ 2147483648u;
            precise float _1005 = asfloat((0.0f <= _972) ? _1001 : _992) + _972;
            uint _1006 = _1000 ^ 2147483648u;
            precise float _1010 = asfloat((0.0f <= _977) ? _1006 : _1000) + _977;
            precise float _1013 = _1005 * _1005;
            precise float _1015 = asfloat((0.0f <= _968) ? _1001 : _992) + _968;
            precise float _1019 = asfloat((0.0f <= _973) ? _1006 : _1000) + _973;
            precise float _1020 = _1010 * _1010;
            float _1023 = rsqrt(mad(_982, _982, mad(_1015, _1015, _1013)));
            float _1025 = rsqrt(mad(_984, _984, mad(_1019, _1019, _1020)));
            precise float _1026 = _1015 * _1023;
            bool _1028 = _1023 == 0.0f;
            precise float _1032 = _1005 * _1023;
            precise float _1037 = _1023 * _982;
            precise float _1042 = _1019 * _1025;
            bool _1044 = _1025 == 0.0f;
            precise float _1048 = _1010 * _1025;
            precise float _1053 = _1025 * _984;
            _1058 = asuint(((_1015 == 0.0f) || _1028) ? 0.0f : _1026);
            _1059 = asuint((_1028 || (_982 == 0.0f)) ? 0.0f : _1037);
            _1060 = asuint(((_1005 == 0.0f) || _1028) ? 0.0f : _1032);
            _1061 = asuint((_1044 || (_984 == 0.0f)) ? 0.0f : _1053);
            _1062 = asuint(((_1010 == 0.0f) || _1044) ? 0.0f : _1048);
            _1063 = asuint(((_1019 == 0.0f) || _1044) ? 0.0f : _1042);
        }
        uint _1075 = (((((_657 >> 3u) & 60u) << 8u) >> 8u) * _746) + ((_657 >> 7u) & 33554428u);
        uint _1118;
        uint _1119;
        uint _1120;
        if ((_657 & 15u) != 6u)
        {
            uint _1101 = min(_1075, 2147483584u) >> 2u;
            float3 _1111 = asfloat(root_t3.Load3(_1101 * 4 + 0));
            _1118 = asuint(_1111.x);
            _1119 = asuint(_1111.y);
            _1120 = asuint(_1111.z);
        }
        else
        {
            uint _1084 = asuint(asfloat(root_t3.Load<uint>((min(_1075, 2147483584u) >> 2u) * 4 + 0)));
            precise float _1087 = float(_1084 & 255u) / 255.0f;
            precise float _1093 = float((_1084 >> 8u) & 255u) / 255.0f;
            precise float _1098 = float((_1084 >> 16u) & 255u) / 255.0f;
            _1118 = asuint(_1087);
            _1119 = asuint(_1093);
            _1120 = asuint(_1098);
        }
        uint _1126 = asuint(asfloat(root_t3.Load<uint>((min(48u, 2147483584u) >> 2u) * 4 + 0)));
        precise float _1148 = float((asuint(asfloat(root_t3.Load<uint>((min(((((((_1126 >> 3u) & 60u) << 8u) >> 8u) * _746) + ((_1126 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0))) >> 24u) & 255u) / 255.0f;
        uint _1152 = (((((_670 >> 3u) & 60u) << 8u) >> 8u) * _746) + ((_670 >> 7u) & 33554428u);
        uint _1199;
        uint _1200;
        if ((_670 & 15u) != 2u)
        {
            uint _1173 = asuint(asfloat(root_t3.Load<uint>((min(_1152, 2147483584u) >> 2u) * 4 + 0)));
            precise float _1178 = float(int(uint(int((_1173 & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _1180 = max(_1178, -1.0f);
            precise float _1186 = float(int(uint(int(((_1173 >> 16u) & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _1187 = max(_1186, -1.0f);
            precise float _1188 = _731 * _1180;
            bool _1189 = _731 == 0.0f;
            precise float _1194 = _731 * _1187;
            _1199 = asuint(_1188);
            _1200 = asuint(_1194);
        }
        else
        {
            uint _1156 = min(_1152, 2147483584u) >> 2u;
            float2 _1163 = asfloat(root_t3.Load2(_1156 * 4 + 0));
            _1199 = asuint(_1163.x);
            _1200 = asuint(_1163.y);
        }
        uint _1203 = 36u + _228;
        uint _1211 = asuint(asfloat(heap_ByteAddressBuffer(_210).Load<uint>((min(((_1203 < _228) ? 36u : _1203), 2147483584u) >> 2u) * 4 + 0)));
        uint _1212 = uint(mad(255.0f, asfloat(_1118), 0.5f));
        uint _1214 = _568 * 4u;
        uint _1224 = asuint(asfloat(table_lists.Load<uint>((min((((_148 + 224u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1226 = (_1224 >> 31u) != 0u;
        uint _1237 = _1226 ? (_1224 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1224, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1238 = _1214 + _1237;
        uint _1241 = min((_1226 ? 606783u : _1224), 999999u);
        uint _1248 = asuint(asfloat(heap_ByteAddressBuffer(_1241).Load<uint>((min(((_1238 < _1237) ? _1214 : _1238), 2147483584u) >> 2u) * 4 + 0)));
        uint _1258 = asuint(asfloat(table_lists.Load<uint>((min((((_148 + 320u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1260 = (_1258 >> 31u) != 0u;
        uint _1263 = _1260 ? (_1258 << 4u) : 0u;
        uint _1264 = min((_1260 ? 606783u : _1258), 999999u);
        uint _1269 = min((_1263 + 208u), 2147483584u) >> 2u;
        float4 _1282 = asfloat(heap_ByteAddressBuffer(_1264).Load4(_1269 * 4 + 0));
        float _1283 = _1282.x;
        float _1284 = _1282.y;
        float _1285 = _1282.z;
        uint _1287 = asuint(_1282.w);
        uint _1289 = 0u & 31u;
        uint _1294 = 16u & 31u;
        float _1298 = float(int(spvBitfieldSExtract(_1287, _1289, min((16u & 31u), (32u - _1289)))));
        float _1299 = float(int(spvBitfieldSExtract(_1287, _1294, min((16u & 31u), (32u - _1294)))));
        uint _1301 = 65535u & _1248;
        float _1304 = float((_1248 >> 16u) & 255u);
        uint _1305 = _1301 * 64u;
        uint _1307 = _1305 + 52u;
        uint _1317 = asuint(asfloat(table_lists.Load<uint>((min((((_148 + 128u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1319 = (_1317 >> 31u) != 0u;
        uint _1330 = _1319 ? (_1317 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1317, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1331 = _1307 + _1330;
        uint _1334 = min((_1319 ? 606783u : _1317), 999999u);
        uint _1341 = asuint(asfloat(heap_ByteAddressBuffer(_1334).Load<uint>((min(((_1331 < _1330) ? _1307 : _1331), 2147483584u) >> 2u) * 4 + 0)));
        uint _1342 = _1305 + 16u;
        uint _1343 = _1342 + _1330;
        uint _1347 = min(((_1343 < _1330) ? _1342 : _1343), 2147483584u) >> 2u;
        float4 _1360 = asfloat(heap_ByteAddressBuffer(_1334).Load4(_1347 * 4 + 0));
        float _1361 = _1360.x;
        float _1362 = _1360.y;
        float _1363 = _1360.z;
        float _1364 = _1360.w;
        uint _1365 = _1305 + _1330;
        uint _1369 = min(((_1365 < _1330) ? _1305 : _1365), 2147483584u) >> 2u;
        float4 _1382 = asfloat(heap_ByteAddressBuffer(_1334).Load4(_1369 * 4 + 0));
        float _1383 = _1382.x;
        float _1384 = _1382.y;
        float _1385 = _1382.z;
        float _1386 = _1382.w;
        uint _1395 = asuint(asfloat(table_lists.Load<uint>((min((((_148 + 64u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1397 = (_1395 >> 31u) != 0u;
        uint _1408 = _1397 ? (_1395 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1395, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1409 = _1305 + _1408;
        uint _1412 = min((_1397 ? 606783u : _1395), 999999u);
        uint _1415 = min(((_1409 < _1408) ? _1305 : _1409), 2147483584u) >> 2u;
        float4 _1428 = asfloat(heap_ByteAddressBuffer(_1412).Load4(_1415 * 4 + 0));
        float _1429 = _1428.x;
        float _1430 = _1428.y;
        float _1431 = _1428.z;
        float _1432 = _1428.w;
        uint _1433 = _1342 + _1408;
        uint _1437 = min(((_1433 < _1408) ? _1342 : _1433), 2147483584u) >> 2u;
        float4 _1450 = asfloat(heap_ByteAddressBuffer(_1412).Load4(_1437 * 4 + 0));
        float _1451 = _1450.x;
        float _1452 = _1450.y;
        float _1453 = _1450.z;
        float _1454 = _1450.w;
        uint _1455 = _1305 + 60u;
        uint _1456 = _1455 + _1330;
        uint _1464 = asuint(asfloat(heap_ByteAddressBuffer(_1334).Load<uint>((min(((_1456 < _1330) ? _1455 : _1456), 2147483584u) >> 2u) * 4 + 0)));
        uint _1465 = _1305 + 32u;
        uint _1466 = _1465 + _1330;
        uint _1470 = min(((_1466 < _1330) ? _1465 : _1466), 2147483584u) >> 2u;
        float4 _1483 = asfloat(heap_ByteAddressBuffer(_1334).Load4(_1470 * 4 + 0));
        float _1484 = _1483.x;
        float _1485 = _1483.y;
        float _1486 = _1483.z;
        float _1487 = _1483.w;
        uint _1489 = 24u & 31u;
        precise float _1493 = 0.03125f * _1364;
        precise float _1497 = 0.03125f * _1386;
        precise float _1500 = 0.03125f * _1432;
        precise float _1503 = 0.03125f * _1454;
        precise float _1506 = _1454 - _1284;
        uint _1507 = _1465 + _1408;
        uint _1511 = min(((_1507 < _1408) ? _1465 : _1507), 2147483584u) >> 2u;
        float4 _1524 = asfloat(heap_ByteAddressBuffer(_1412).Load4(_1511 * 4 + 0));
        float _1525 = _1524.x;
        float _1526 = _1524.y;
        float _1527 = _1524.z;
        precise float _1530 = _1432 - _1283;
        float _1531 = trunc(_1503);
        float _1532 = trunc(_1500);
        float _1533 = trunc(_1493);
        precise float _1534 = _1364 - _1284;
        float _1535 = trunc(_1497);
        precise float _1536 = _1386 - _1283;
        float _1538 = float(spvBitfieldUExtract(_1341, _1489, min((7u & 31u), (32u - _1489))) & 255u);
        precise float _1550 = _1532 - _1298;
        precise float _1551 = _1535 - _1298;
        float _1557 = float((_1464 >> 16u) & 255u);
        precise float _1558 = 0.0078740157186985015869140625f * _1538;
        precise float _1564 = _1533 - _1299;
        precise float _1565 = _1531 - _1299;
        float _1567 = mad(32.0f, _1550, mad(-32.0f, _1532, _1530));
        precise float _1572 = 0.0039215688593685626983642578125f * _1304;
        precise float _1577 = 0.0039215688593685626983642578125f * _1557;
        float _1579 = _1577;
        precise float _1580 = 0.0039215688593685626983642578125f * float(_1341 & 255u);
        precise float _1582 = 0.0039215688593685626983642578125f * float((_1341 >> 8u) & 255u);
        precise float _1584 = 0.0039215688593685626983642578125f * float((_1341 >> 16u) & 255u);
        float _1586 = mad(32.0f, _1565, mad(-32.0f, _1531, _1506));
        float _1587 = mad(32.0f, _1564, mad(-32.0f, _1533, _1534));
        float _1588 = mad(32.0f, _1551, mad(-32.0f, _1535, _1536));
        precise float _1590 = _1524.w - _1285;
        precise float _1591 = _1487 - _1285;
        uint _1650;
        if (_1211 == 0u)
        {
            uint _1599 = 40u + _228;
            uint _1609 = 44u + _228;
            uint _19248;
            if ((1u & asuint(asfloat(heap_ByteAddressBuffer(_210).Load<uint>((min(((_1599 < _228) ? 40u : _1599), 2147483584u) >> 2u) * 4 + 0)))) == 1u)
            {
                _19248 = asuint(asfloat(heap_ByteAddressBuffer(_210).Load<uint>((min(((_1609 < _228) ? 44u : _1609), 2147483584u) >> 2u) * 4 + 0)));
            }
            else
            {
                precise float _1621 = 10.0f * _1364;
                precise float _1623 = 10.0f * _1487;
                precise float _1624 = 10.0f * _1386;
                uint _1632 = 1013904223u + (uint(int(_1621)) * 2438952949u);
                uint _1634 = 1013904223u + (uint(int(_1623)) * 2438952949u);
                uint _1637 = ((_1632 * _1634) + (uint(int(_1624)) * 2438952949u)) + 1013904223u;
                uint _1639 = (_1637 * _1634) + _1632;
                uint _1643 = (_1637 * _1639) + _1634;
                _19248 = ((_1637 >> 16u) ^ _1637) + (((_1639 >> 16u) ^ _1639) * ((_1643 >> 16u) ^ _1643));
            }
            _1650 = _19248;
        }
        else
        {
            float _1594 = float((_1464 >> 24u) & 255u);
            precise float _1595 = 0.0039215688593685626983642578125f * _1594;
            _1650 = asuint(_1595);
        }
        uint _1651 = (asuint(asfloat(heap_ByteAddressBuffer(_259).Load<uint>((min(((_270 < _269) ? _241 : _270), 2147483584u) >> 2u) * 4 + 0))) & 65535u) * 76u;
        uint _1661 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 1600u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1663 = (_1661 >> 31u) != 0u;
        uint _1666 = min((_1663 ? 606783u : _1661), 999999u);
        uint _1676 = _1663 ? (_1661 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1661, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1677 = 2032u + _1676;
        float _1685 = asfloat(heap_ByteAddressBuffer(_1666).Load<uint>((min(((_1677 < _1676) ? 2032u : _1677), 2147483584u) >> 2u) * 4 + 0));
        float _1690 = asfloat(heap_ByteAddressBuffer(_210).Load<uint>((min(_228, 2147483584u) >> 2u) * 4 + 0));
        uint _1691 = _1651 + 52u;
        uint _1692 = _1651 + 60u;
        float _1693 = asfloat(_1060);
        float _1694 = asfloat(_1061);
        precise float _1695 = _1693 * _1694;
        float _1700 = asfloat(_1058);
        float _1701 = asfloat(_1062);
        precise float _1702 = _1700 * _1701;
        bool _1703 = _1700 == 0.0f;
        float _1707 = asfloat(_1059);
        float _1708 = asfloat(_1063);
        precise float _1709 = _1707 * _1708;
        bool _1711 = _1708 == 0.0f;
        precise float _1718 = (-0.0f) - (_1695);
        float _1719 = mad(_1707, _1701, _1718);
        precise float _1720 = (-0.0f) - ((_1703 || (_1701 == 0.0f)) ? 0.0f : _1702);
        float _1721 = mad(_1693, _1708, _1720);
        precise float _1722 = (-0.0f) - (((_1707 == 0.0f) || _1711) ? 0.0f : _1709);
        float _1723 = mad(_1700, _1694, _1722);
        float _1724 = asfloat((1u == (1u & (_803 >> 30u))) ? 3212836864u : 1065353216u);
        precise float _1725 = _1719 * _1724;
        bool _1727 = _1724 == 0.0f;
        float _1729 = ((_1719 == 0.0f) || _1727) ? 0.0f : _1725;
        precise float _1730 = _1721 * _1724;
        float _1733 = ((_1721 == 0.0f) || _1727) ? 0.0f : _1730;
        precise float _1734 = _1723 * _1724;
        float _1737 = ((_1723 == 0.0f) || _1727) ? 0.0f : _1734;
        uint _1747 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 800u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1749 = (_1747 >> 31u) != 0u;
        uint _1752 = min((_1749 ? 606783u : _1747), 999999u);
        uint _1762 = _1749 ? (_1747 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1747, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1763 = _1691 + _1762;
        float _1770 = asfloat(heap_ByteAddressBuffer(_1752).Load<uint>((min(((_1763 < _1762) ? _1691 : _1763), 2147483584u) >> 2u) * 4 + 0));
        uint _1771 = _1692 + _1762;
        float _1778 = asfloat(heap_ByteAddressBuffer(_1752).Load<uint>((min(((_1771 < _1762) ? _1692 : _1771), 2147483584u) >> 2u) * 4 + 0));
        uint _1786 = asuint(asfloat(table_lists.Load<uint>((min(((_147.z >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1788 = (_1786 >> 31u) != 0u;
        uint _1791 = _1788 ? (_1786 << 4u) : 0u;
        uint _1792 = min((_1788 ? 606783u : _1786), 999999u);
        float3 _1802 = asfloat(uint3(_1797, _1797, heap_ByteAddressBuffer(_1792).Load<uint>(((min((_1791 + 64u), 2147483584u) >> 2u) + 2u) * 4 + 0)));
        float _1803 = _1802.z;
        uint _1807 = min((_1791 + 80u), 2147483584u) >> 2u;
        float4 _1820 = asfloat(heap_ByteAddressBuffer(_1792).Load4(_1807 * 4 + 0));
        float _1821 = _1820.x;
        float _1822 = _1820.y;
        float _1823 = _1820.z;
        float _1824 = _1820.w;
        uint _1827 = min((_1791 + 96u), 2147483584u) >> 2u;
        float4 _1840 = asfloat(heap_ByteAddressBuffer(_1792).Load4(_1827 * 4 + 0));
        float _1841 = _1840.x;
        float _1842 = _1840.y;
        float _1843 = _1840.z;
        float _1844 = _1840.w;
        uint _1847 = min((_1791 + 112u), 2147483584u) >> 2u;
        float3 _1857 = asfloat(heap_ByteAddressBuffer(_1792).Load3(_1847 * 4 + 0));
        float _1858 = _1857.x;
        float _1859 = _1857.y;
        float _1860 = _1857.z;
        bool _1863 = (_1690 < 0.0f) || (_1690 > 0.0f);
        precise float _1864 = _1685 * _1770;
        float _1868 = _1864;
        bool _1871 = (_1211 != 0u) ? (_1863 || ((0.0f < _1579) || (0.0f > _1579))) : _1863;
        uint _1886;
        if (_1871)
        {
            _1886 = 4294967295u;
        }
        else
        {
            uint _1872 = _1651 + 72u;
            uint _1874 = _1872 + _1762;
            _1886 = ((1u & asuint(asfloat(heap_ByteAddressBuffer(_1752).Load<uint>((min(((_1874 < _1762) ? _1872 : _1874), 2147483584u) >> 2u) * 4 + 0)))) == 1u) ? 4294967295u : 0u;
        }
        uint _9778;
        uint _9779;
        uint _9780;
        uint _9781;
        uint _9782;
        uint _9783;
        uint _9784;
        uint _9785;
        uint _9786;
        uint _9787;
        uint _9788;
        uint _9789;
        uint _9790;
        uint _9791;
        uint _9792;
        bool _18909;
        bool _19261;
        if (4294967295u == _1886)
        {
            _9778 = 0u;
            _9779 = 0u;
            _9780 = 0u;
            _9781 = asuint(_1551);
            _9782 = 0u;
            _9783 = 0u;
            _9784 = 0u;
            _9785 = 0u;
            _9786 = 0u;
            _9787 = 0u;
            _9788 = 0u;
            _9789 = 0u;
            _9790 = 0u;
            _9791 = 0u;
            _9792 = 0u;
            _19261 = false;
            _18909 = true;
        }
        else
        {
            uint _1891 = min((_1263 + 192u), 2147483584u) >> 2u;
            float3 _1901 = asfloat(heap_ByteAddressBuffer(_1264).Load3(_1891 * 4 + 0));
            float _1902 = _1901.x;
            float _1903 = _1901.y;
            float _1904 = _1901.z;
            uint _1914 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 2368u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _1916 = (_1914 >> 31u) != 0u;
            uint _1919 = min((_1916 ? 606783u : _1914), 999999u);
            uint _1929 = _1916 ? (_1914 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1914, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _1935 = 4u + _1929;
            precise float _1943 = _1588 - _1902;
            precise float _1944 = _1587 - _1903;
            precise float _1945 = _1943 - asfloat(heap_ByteAddressBuffer(_1919).Load<uint>((min(_1929, 2147483584u) >> 2u) * 4 + 0));
            precise float _1946 = _1944 - asfloat(heap_ByteAddressBuffer(_1919).Load<uint>((min(((_1935 < _1929) ? 4u : _1935), 2147483584u) >> 2u) * 4 + 0));
            precise float _1947 = 0.001953125f * _1945;
            float _1950 = _1947;
            precise float _1951 = 0.001953125f * _1946;
            float _1953 = _1951;
            uint _2006;
            if ((0.0f <= _1953) ? (!(0.0f <= _1950)) : true)
            {
                _2006 = 0u;
            }
            else
            {
                uint _19247;
                if ((2.0f > _1953) ? (!(2.0f > _1950)) : true)
                {
                    _19247 = 0u;
                }
                else
                {
                    float _1966 = frac(_1950);
                    float _1973 = frac(_1953);
                    precise float _1976 = 1.0f - ((_1973 >= 1.0f) ? 0.999999940395355224609375f : _1973);
                    uint _1977 = 8u + (((uint(_1953) << 1u) + uint(_1950)) << 2u);
                    uint _1978 = _1977 + _1929;
                    _19247 = asuint(heap_nu_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_1919).Load<uint>((min(((_1978 < _1929) ? _1977 : _1978), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler_nu(min(65u, 2047u)), float2((_1966 >= 1.0f) ? 0.999999940395355224609375f : _1966, _1976), 0.0f).y);
                }
                _2006 = _19247;
            }
            uint _2016 = asuint(asfloat(table_lists.Load<uint>((min((((_148 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _2018 = (_2016 >> 31u) != 0u;
            uint _2021 = min((_2018 ? 606783u : _2016), 999999u);
            uint _2031 = _2018 ? (_2016 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_2016, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _2032 = 84u + _2031;
            uint _2041 = 88u + _2031;
            uint _2050 = 92u + _2031;
            precise float _2059 = _1591 - asfloat(heap_ByteAddressBuffer(_2021).Load<uint>((min(((_2050 < _2031) ? 92u : _2050), 2147483584u) >> 2u) * 4 + 0));
            precise float _2060 = _1587 - asfloat(heap_ByteAddressBuffer(_2021).Load<uint>((min(((_2041 < _2031) ? 88u : _2041), 2147483584u) >> 2u) * 4 + 0));
            precise float _2061 = _1588 - asfloat(heap_ByteAddressBuffer(_2021).Load<uint>((min(((_2032 < _2031) ? 84u : _2032), 2147483584u) >> 2u) * 4 + 0));
            uint _2098;
            if (0.0f >= _1868)
            {
                _2098 = 1065353216u;
            }
            else
            {
                precise float _2062 = _2060 * _2060;
                precise float _2066 = sqrt(mad(_2059, _2059, mad(_2061, _2061, _2062))) - _1868;
                precise float _2067 = (-0.0f) - _2066;
                precise float _2068 = _2067 * _1778;
                precise float _2073 = (((_2067 == 0.0f) || (_1778 == 0.0f)) ? 0.0f : _2068) + 1.0f;
                precise float _2096 = 1.0f - heap_Texture1D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_148 + 288u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(_2073, 0.0f, 1.0f), 0.0f).z;
                _2098 = asuint(_2096);
            }
            uint _2106 = asuint(asfloat(table_lists.Load<uint>((min(((_148 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _2108 = (_2106 >> 31u) != 0u;
            uint _2111 = min((_2108 ? 606783u : _2106), 999999u);
            uint _2113;
            heap_ByteAddressBuffer(_2111).GetDimensions(_2113);
            _2113 = (_2113 - 0) / 4;
            uint _2123 = _2108 ? (_2106 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_2106, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _2127 = ((max((_2113 * 4u), _2123) - _2123) / 80u) + 4294967295u;
            uint _2128 = _2127 * 80u;
            uint _2129 = 40u + _228;
            uint _2138 = _2128 + _2123;
            uint _2146 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_2138 < _2123) ? _2128 : _2138), 2147483584u) >> 2u) * 4 + 0)));
            uint _2156 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _2158 = (_2156 >> 31u) != 0u;
            uint _2161 = min((_2158 ? 606783u : _2156), 999999u);
            uint _2171 = _2158 ? (_2156 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_2156, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _2172 = 92u + _2171;
            float _2179 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2172 < _2171) ? 92u : _2172), 2147483584u) >> 2u) * 4 + 0));
            uint _2180 = 140u + _2171;
            uint _2189 = asuint(asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2180 < _2171) ? 140u : _2180), 2147483584u) >> 2u) * 4 + 0)));
            uint _2190 = asuint(asfloat(heap_ByteAddressBuffer(_210).Load<uint>((min(((_2129 < _228) ? 40u : _2129), 2147483584u) >> 2u) * 4 + 0))) & 1u;
            uint _2191 = _2146 >> 16u;
            bool _2192 = _2190 == 0u;
            precise float _2193 = _2179 * _1803;
            float _2197 = _2193;
            bool _2198 = _2190 == 1u;
            float _2201 = mad(spvUnpackHalf2x16(_2191).x, 0.800000011920928955078125f, 0.0f);
            bool _2206 = (1u & (_2189 >> 2u)) == 1u;
            float2 _2211 = spvUnpackHalf2x16(_2191 & 65535u);
            float _2212 = _2211.x;
            uint _2213 = asuint(_2212);
            bool _2215 = 0.0f < _2197;
            bool _2216 = (1u & (_2189 >> 1u)) == 1u;
            precise float _2217 = mad(_2201, _1486, _1591) - _1904;
            precise float _2218 = mad(_2201, _1485, _1587) - _1903;
            precise float _2219 = mad(_2201, _1484, _1588) - _1902;
            bool _2220 = _2198 && _1863;
            uint _2662;
            uint _2663;
            uint _2664;
            uint _2665;
            uint _2666;
            if (_2220)
            {
                _2662 = 0u;
                _2663 = 0u;
                _2664 = 0u;
                _2665 = 0u;
                _2666 = 0u;
            }
            else
            {
                uint _19230;
                uint _19234;
                uint _19238;
                uint _19242;
                uint _19246;
                if (_2206)
                {
                    uint _2487 = 488u + _2171;
                    uint _2496 = 492u + _2171;
                    uint _2505 = 496u + _2171;
                    uint _2514 = 524u + _2171;
                    float _2522 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2514 < _2171) ? 524u : _2514), 2147483584u) >> 2u) * 4 + 0));
                    uint _2523 = 528u + _2171;
                    float _2531 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2523 < _2171) ? 528u : _2523), 2147483584u) >> 2u) * 4 + 0));
                    uint _2532 = 532u + _2171;
                    float _2540 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2532 < _2171) ? 532u : _2532), 2147483584u) >> 2u) * 4 + 0));
                    uint _2541 = 540u + _2171;
                    float _2549 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2541 < _2171) ? 540u : _2541), 2147483584u) >> 2u) * 4 + 0));
                    precise float _2550 = _2219 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2487 < _2171) ? 488u : _2487), 2147483584u) >> 2u) * 4 + 0));
                    precise float _2551 = _2218 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2496 < _2171) ? 492u : _2496), 2147483584u) >> 2u) * 4 + 0));
                    precise float _2552 = _2217 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2505 < _2171) ? 496u : _2505), 2147483584u) >> 2u) * 4 + 0));
                    precise float _2553 = _2522 * _2550;
                    float _2557 = _2553;
                    precise float _2558 = _2531 * _2551;
                    float _2562 = _2558;
                    precise float _2563 = _2540 * _2552;
                    float _2567 = _2563;
                    precise float _2568 = _2549 * _2557;
                    bool _2569 = _2549 == 0.0f;
                    float _2573 = mad(_2557, _2549, -0.5f);
                    precise float _2575 = _2549 * _2562;
                    float _2579 = mad(_2562, _2549, -0.5f);
                    precise float _2581 = _2549 * _2567;
                    float _2585 = mad(_2567, _2549, -0.5f);
                    uint _2589 = 2147483647u & asuint(_2573);
                    uint _2592 = 2147483647u & asuint(_2579);
                    uint _2595 = 2147483647u & asuint(_2585);
                    uint _19229;
                    uint _19233;
                    uint _19237;
                    uint _19241;
                    uint _19245;
                    if ((abs(_2585) <= 0.5f) ? ((abs(_2579) <= 0.5f) ? (!(abs(_2573) <= 0.5f)) : true) : true)
                    {
                        _19229 = 0u;
                        _19233 = 0u;
                        _19237 = 0u;
                        _19241 = 0u;
                        _19245 = 0u;
                    }
                    else
                    {
                        float _2608 = (((_2589 | _2592) & 2147483647u) == 0u) ? asfloat(_2589 & _2592) : max(asfloat(_2589), asfloat(_2592));
                        uint _2610 = asuint(_2608);
                        precise float _2617 = (-0.5f) + ((((_2610 | _2595) & 2147483647u) == 0u) ? asfloat(_2610 & _2595) : max(_2608, asfloat(_2595)));
                        precise float _2618 = (-10.0f) * _2617;
                        float4 _2641 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5888u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_2568, _2575, _2581), 0.0f);
                        float _2649 = _2641.w;
                        precise float _2650 = _2649 * _2197;
                        _19229 = asuint(_2641.x);
                        _19233 = asuint(_2641.y);
                        _19237 = asuint(_2641.z);
                        _19241 = asuint(clamp(_2650, 0.0f, 1.0f));
                        _19245 = asuint(clamp(_2618, 0.0f, 1.0f));
                    }
                    _19230 = _19229;
                    _19234 = _19233;
                    _19238 = _19237;
                    _19242 = _19241;
                    _19246 = _19245;
                }
                else
                {
                    uint _2221 = 296u + _2171;
                    uint _2230 = 300u + _2171;
                    uint _2239 = 304u + _2171;
                    uint _2248 = 332u + _2171;
                    float _2256 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2248 < _2171) ? 332u : _2248), 2147483584u) >> 2u) * 4 + 0));
                    uint _2257 = 336u + _2171;
                    float _2265 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2257 < _2171) ? 336u : _2257), 2147483584u) >> 2u) * 4 + 0));
                    uint _2266 = 340u + _2171;
                    float _2274 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2266 < _2171) ? 340u : _2266), 2147483584u) >> 2u) * 4 + 0));
                    uint _2275 = 348u + _2171;
                    float _2283 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2275 < _2171) ? 348u : _2275), 2147483584u) >> 2u) * 4 + 0));
                    precise float _2284 = _2219 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2221 < _2171) ? 296u : _2221), 2147483584u) >> 2u) * 4 + 0));
                    precise float _2285 = _2218 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2230 < _2171) ? 300u : _2230), 2147483584u) >> 2u) * 4 + 0));
                    precise float _2286 = _2217 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2239 < _2171) ? 304u : _2239), 2147483584u) >> 2u) * 4 + 0));
                    precise float _2287 = _2256 * _2284;
                    float _2291 = _2287;
                    precise float _2292 = _2265 * _2285;
                    float _2296 = _2292;
                    precise float _2297 = _2274 * _2286;
                    float _2301 = _2297;
                    precise float _2302 = _2283 * _2291;
                    bool _2303 = _2283 == 0.0f;
                    float _2306 = _2302;
                    float _2307 = mad(_2291, _2283, -0.5f);
                    precise float _2310 = _2283 * _2296;
                    float _2313 = _2310;
                    float _2314 = mad(_2296, _2283, -0.5f);
                    precise float _2316 = _2283 * _2301;
                    float _2319 = _2316;
                    float _2320 = mad(_2301, _2283, -0.5f);
                    uint _2324 = 2147483647u & asuint(_2307);
                    uint _2327 = 2147483647u & asuint(_2314);
                    uint _2330 = 2147483647u & asuint(_2320);
                    uint _19228;
                    uint _19232;
                    uint _19236;
                    uint _19240;
                    uint _19244;
                    if ((abs(_2320) <= 0.5f) ? ((abs(_2314) <= 0.5f) ? (!(abs(_2307) <= 0.5f)) : true) : true)
                    {
                        _19228 = 0u;
                        _19232 = 0u;
                        _19236 = 0u;
                        _19240 = 0u;
                        _19244 = 0u;
                    }
                    else
                    {
                        float _2343 = (((_2324 | _2327) & 2147483647u) == 0u) ? asfloat(_2324 & _2327) : max(asfloat(_2324), asfloat(_2327));
                        uint _2345 = asuint(_2343);
                        precise float _2352 = (-0.5f) + ((((_2345 | _2330) & 2147483647u) == 0u) ? asfloat(_2345 & _2330) : max(_2343, asfloat(_2330)));
                        precise float _2353 = (-5.0f) * _2352;
                        uint _2358 = asuint(clamp(_2353, 0.0f, 1.0f));
                        uint _19227;
                        uint _19231;
                        uint _19235;
                        uint _19239;
                        uint _19243;
                        if (_2216 ? (!_2215) : true)
                        {
                            float4 _2474 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_2306, _2313, _2319), 0.0f);
                            _19227 = asuint(_2474.x);
                            _19231 = asuint(_2474.y);
                            _19235 = asuint(_2474.z);
                            _19239 = 0u;
                            _19243 = _2358;
                        }
                        else
                        {
                            uint _2375 = min(64u, 2047u);
                            float4 _2380 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_2375), float3(_2306, _2313, _2319), 0.0f);
                            float _2382 = _2380.x;
                            float _2384 = _2380.y;
                            float _2386 = _2380.z;
                            uint _2405 = 96u + _2171;
                            uint _2413 = 372u + _2171;
                            precise float _2422 = 2.0f - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2405 < _2171) ? 96u : _2405), 2147483584u) >> 2u) * 4 + 0));
                            precise float _2423 = 1.0f / asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2413 < _2171) ? 372u : _2413), 2147483584u) >> 2u) * 4 + 0));
                            precise float _2424 = _2384 * _2384;
                            precise float _2428 = 1.0f - heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3456u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_2375), float3(_2306, _2313, _2319), 0.0f).x;
                            precise float _2429 = (-0.0f) - sqrt(mad(_2386, _2386, mad(_2382, _2382, _2424)));
                            float _2430 = mad(_2429, _2423, _2422);
                            float _2432 = log2(_2428);
                            float _2433 = min(_2430, 0.001000000047497451305389404296875f);
                            precise float _2443 = 1.0f / (((asuint(_2430) & 2147483647u) > 2139095040u) ? min(_2433, 1.0f) : max(_2433, min(max(_2430, 0.001000000047497451305389404296875f), 1.0f)));
                            precise float _2444 = _2432 * _2443;
                            precise float _2450 = 1.0f - exp2(((_2432 == 0.0f) || (_2443 == 0.0f)) ? 0.0f : _2444);
                            precise float _2451 = _2450 * _2197;
                            _19227 = asuint(_2382);
                            _19231 = asuint(_2384);
                            _19235 = asuint(_2386);
                            _19239 = asuint(clamp(((_2450 == 0.0f) || (_2197 == 0.0f)) ? 0.0f : _2451, 0.0f, 1.0f));
                            _19243 = _2358;
                        }
                        _19228 = _19227;
                        _19232 = _19231;
                        _19236 = _19235;
                        _19240 = _19239;
                        _19244 = _19243;
                    }
                    _19230 = _19228;
                    _19234 = _19232;
                    _19238 = _19236;
                    _19242 = _19240;
                    _19246 = _19244;
                }
                _2662 = _19230;
                _2663 = _19234;
                _2664 = _19238;
                _2665 = _19242;
                _2666 = _19246;
            }
            float _2667 = asfloat(_2665);
            bool _2669 = !_1863;
            bool _2670 = _2198 ? _2669 : true;
            uint _2829;
            uint _2830;
            uint _2831;
            uint _2832;
            if ((0.0f < _2667) ? false : _2670)
            {
                _2829 = _2662;
                _2830 = _2663;
                _2831 = _2664;
                _2832 = _2666;
            }
            else
            {
                uint _2673 = 292u + _2171;
                float _2681 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2673 < _2171) ? 292u : _2673), 2147483584u) >> 2u) * 4 + 0));
                uint _2682 = 584u + _2171;
                uint _2691 = 588u + _2171;
                uint _2700 = 592u + _2171;
                uint _2709 = 620u + _2171;
                float _2717 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2709 < _2171) ? 620u : _2709), 2147483584u) >> 2u) * 4 + 0));
                uint _2718 = 624u + _2171;
                float _2726 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2718 < _2171) ? 624u : _2718), 2147483584u) >> 2u) * 4 + 0));
                uint _2727 = 628u + _2171;
                float _2735 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2727 < _2171) ? 628u : _2727), 2147483584u) >> 2u) * 4 + 0));
                uint _2736 = 636u + _2171;
                float _2744 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2736 < _2171) ? 636u : _2736), 2147483584u) >> 2u) * 4 + 0));
                precise float _2745 = _2219 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2682 < _2171) ? 584u : _2682), 2147483584u) >> 2u) * 4 + 0));
                precise float _2746 = _2217 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2700 < _2171) ? 592u : _2700), 2147483584u) >> 2u) * 4 + 0));
                precise float _2747 = _2218 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2691 < _2171) ? 588u : _2691), 2147483584u) >> 2u) * 4 + 0));
                precise float _2748 = _2717 * _2745;
                float _2752 = _2748;
                precise float _2753 = _2735 * _2746;
                float _2757 = _2753;
                precise float _2758 = _2726 * _2747;
                float _2762 = _2758;
                precise float _2763 = _2744 * _2752;
                bool _2764 = _2744 == 0.0f;
                precise float _2768 = _2744 * _2757;
                precise float _2772 = _2744 * _2762;
                float4 _2793 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5312u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_2763, _2772, _2768), 0.0f);
                float _2795 = _2793.x;
                float _2796 = _2793.y;
                float _2797 = _2793.z;
                precise float _2798 = _2681 * _2797;
                bool _2799 = _2681 == 0.0f;
                float _2802 = _2798;
                precise float _2804 = _2681 * _2796;
                float _2807 = _2804;
                precise float _2809 = _2681 * _2795;
                float _2812 = _2809;
                uint _19223;
                uint _19224;
                uint _19225;
                if (_2220)
                {
                    _19223 = asuint(_2812);
                    _19224 = asuint(_2807);
                    _19225 = asuint(_2802);
                }
                else
                {
                    float _2814 = asfloat(_2664);
                    precise float _2815 = _2802 - _2814;
                    float _2816 = asfloat(_2663);
                    precise float _2817 = _2807 - _2816;
                    float _2818 = asfloat(_2662);
                    precise float _2819 = _2812 - _2818;
                    _19223 = asuint(mad(_2819, _2667, _2818));
                    _19224 = asuint(mad(_2817, _2667, _2816));
                    _19225 = asuint(mad(_2815, _2667, _2814));
                }
                _2829 = _19223;
                _2830 = _19224;
                _2831 = _19225;
                _2832 = 1065353216u;
            }
            float _2833 = asfloat(_2832);
            bool _2835 = _2192 ? false : _1863;
            uint _3102;
            uint _3103;
            uint _3104;
            uint _3105;
            if ((1.0f > _2833) ? _2835 : true)
            {
                _3102 = _2829;
                _3103 = _2830;
                _3104 = _2831;
                _3105 = _2832;
            }
            else
            {
                uint _2837 = 392u + _2171;
                uint _2846 = 396u + _2171;
                uint _2855 = 400u + _2171;
                uint _2864 = 444u + _2171;
                float _2872 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2864 < _2171) ? 444u : _2864), 2147483584u) >> 2u) * 4 + 0));
                uint _2873 = 428u + _2171;
                float _2881 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2873 < _2171) ? 428u : _2873), 2147483584u) >> 2u) * 4 + 0));
                uint _2882 = 432u + _2171;
                float _2890 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2882 < _2171) ? 432u : _2882), 2147483584u) >> 2u) * 4 + 0));
                uint _2891 = 436u + _2171;
                float _2899 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2891 < _2171) ? 436u : _2891), 2147483584u) >> 2u) * 4 + 0));
                precise float _2900 = _2219 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2837 < _2171) ? 392u : _2837), 2147483584u) >> 2u) * 4 + 0));
                precise float _2901 = _2218 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2846 < _2171) ? 396u : _2846), 2147483584u) >> 2u) * 4 + 0));
                precise float _2902 = _2217 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2855 < _2171) ? 400u : _2855), 2147483584u) >> 2u) * 4 + 0));
                precise float _2903 = _2872 * _2900;
                bool _2904 = _2872 == 0.0f;
                float _2907 = _2903;
                precise float _2908 = _2872 * _2901;
                float _2911 = _2908;
                precise float _2912 = _2872 * _2902;
                float _2915 = _2912;
                precise float _2916 = _2881 * _2907;
                float _2921 = mad(_2907, _2881, -0.5f);
                float _2923 = mad(_2911, _2890, -0.5f);
                float _2925 = mad(_2915, _2899, -0.5f);
                precise float _2927 = _2890 * _2911;
                precise float _2932 = _2899 * _2915;
                uint _2943 = 2147483647u & asuint(_2921);
                uint _2944 = 2147483647u & asuint(_2923);
                uint _2945 = 2147483647u & asuint(_2925);
                uint _19219;
                uint _19220;
                uint _19221;
                uint _19222;
                if ((abs(_2925) <= 0.5f) ? ((abs(_2923) <= 0.5f) ? ((abs(_2921) <= 0.5f) ? _2835 : true) : true) : true)
                {
                    _19219 = _2829;
                    _19220 = _2830;
                    _19221 = _2831;
                    _19222 = _2832;
                }
                else
                {
                    float _2958 = (((_2943 | _2944) & 2147483647u) == 0u) ? asfloat(_2943 & _2944) : max(asfloat(_2943), asfloat(_2944));
                    uint _2960 = asuint(_2958);
                    precise float _2967 = (-0.5f) + ((((_2960 | _2945) & 2147483647u) == 0u) ? asfloat(_2960 & _2945) : max(_2958, asfloat(_2945)));
                    float4 _2985 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4960u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_2916, _2927, _2932), 0.0f);
                    uint _2990 = 160u + _2171;
                    float _2997 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2990 < _2171) ? 160u : _2990), 2147483584u) >> 2u) * 4 + 0));
                    uint _2998 = 164u + _2171;
                    float _3006 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_2998 < _2171) ? 164u : _2998), 2147483584u) >> 2u) * 4 + 0));
                    uint _3007 = 168u + _2171;
                    float _3015 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3007 < _2171) ? 168u : _3007), 2147483584u) >> 2u) * 4 + 0));
                    uint _3016 = 172u + _2171;
                    float _3024 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3016 < _2171) ? 172u : _3016), 2147483584u) >> 2u) * 4 + 0));
                    uint _3025 = 176u + _2171;
                    float _3033 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3025 < _2171) ? 176u : _3025), 2147483584u) >> 2u) * 4 + 0));
                    uint _3034 = 180u + _2171;
                    uint _3043 = 288u + _2171;
                    float _3050 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3043 < _2171) ? 288u : _3043), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3051 = _3024 * _2217;
                    precise float _3057 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3034 < _2171) ? 180u : _3034), 2147483584u) >> 2u) * 4 + 0)) - _3033;
                    float _3058 = mad(_3057, clamp(_3051, 0.0f, 1.0f), _3033);
                    precise float _3059 = _3015 * _3058;
                    bool _3061 = _3058 == 0.0f;
                    precise float _3064 = (-0.0f) - _3058;
                    precise float _3067 = _3006 * _3058;
                    precise float _3073 = _2997 * _3058;
                    float _3079 = mad(_3064, _3015, _2985.z);
                    float _3080 = mad(_3064, _3006, _2985.y);
                    float _3081 = mad(_3064, _2997, _2985.x);
                    precise float _3082 = (-0.0f) - _3079;
                    precise float _3085 = (-0.0f) - _3081;
                    precise float _3088 = (-0.0f) - _3080;
                    precise float _3097 = (-10.0f) * _2967;
                    _19219 = asuint(mad(mad(_3085, _3050, mad(_3064, _2997, asfloat(_2829))), _2833, mad(_3050, _3081, _3073)));
                    _19220 = asuint(mad(mad(_3088, _3050, mad(_3064, _3006, asfloat(_2830))), _2833, mad(_3050, _3080, _3067)));
                    _19221 = asuint(mad(mad(_3082, _3050, mad(_3064, _3015, asfloat(_2831))), _2833, mad(_3050, _3079, _3059)));
                    _19222 = asuint(clamp(_3097, 0.0f, 1.0f));
                }
                _3102 = _19219;
                _3103 = _19220;
                _3104 = _19221;
                _3105 = _19222;
            }
            bool _3106 = 0.0f == _2667;
            uint _4583;
            uint _4584;
            uint _4585;
            if (_3106 ? _2835 : true)
            {
                _4583 = _3102;
                _4584 = _3103;
                _4585 = _3104;
            }
            else
            {
                float _3108 = asfloat(_3105);
                bool _3109 = 1.0f > _3108;
                uint _3654;
                uint _3655;
                uint _3656;
                if (_3109 ? _2835 : (_2206 || _2835))
                {
                    _3654 = _3102;
                    _3655 = _3103;
                    _3656 = _3104;
                }
                else
                {
                    uint _3112 = 184u + _2171;
                    uint _3121 = 188u + _2171;
                    uint _3130 = 192u + _2171;
                    float _3137 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3130 < _2171) ? 192u : _3130), 2147483584u) >> 2u) * 4 + 0));
                    uint _3138 = 196u + _2171;
                    float _3146 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3138 < _2171) ? 196u : _3138), 2147483584u) >> 2u) * 4 + 0));
                    uint _3147 = 200u + _2171;
                    uint _3156 = 204u + _2171;
                    uint _3165 = 208u + _2171;
                    float _3172 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3165 < _2171) ? 208u : _3165), 2147483584u) >> 2u) * 4 + 0));
                    uint _3173 = 212u + _2171;
                    float _3181 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3173 < _2171) ? 212u : _3173), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3182 = _2219 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3112 < _2171) ? 184u : _3112), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3183 = _2218 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3156 < _2171) ? 204u : _3156), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3184 = _2219 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3147 < _2171) ? 200u : _3147), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3185 = _2218 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3121 < _2171) ? 188u : _3121), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3186 = _3137 * _3182;
                    bool _3187 = _3137 == 0.0f;
                    precise float _3191 = _3172 * _3183;
                    bool _3192 = _3172 == 0.0f;
                    precise float _3196 = _3172 * _3184;
                    precise float _3200 = _3137 * _3185;
                    uint _3217 = min(66u, 2047u);
                    float4 _3222 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5856u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_3217), float2(_3196, _3191), 0.0f);
                    float _3224 = _3222.x;
                    float _3225 = _3222.y;
                    float _3226 = _3222.z;
                    uint _3227 = 216u + _2171;
                    float _3235 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3227 < _2171) ? 216u : _3227), 2147483584u) >> 2u) * 4 + 0));
                    uint _3236 = 220u + _2171;
                    float _3244 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3236 < _2171) ? 220u : _3236), 2147483584u) >> 2u) * 4 + 0));
                    uint _3245 = 284u + _2171;
                    uint _3254 = asuint(asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3245 < _2171) ? 284u : _3245), 2147483584u) >> 2u) * 4 + 0)));
                    precise float _3256 = _3244 * _3226;
                    float _3260 = _3256;
                    precise float _3261 = _3235 * _3225;
                    float _3265 = _3261;
                    precise float _3266 = _3181 * _3224;
                    float _3270 = _3266;
                    uint _3631;
                    uint _3632;
                    uint _3633;
                    uint _3634;
                    uint _3635;
                    uint _3636;
                    if (_3254 == 0u)
                    {
                        _3631 = 0u;
                        _3632 = 0u;
                        _3633 = 0u;
                        _3634 = 0u;
                        _3635 = 0u;
                        _3636 = 0u;
                    }
                    else
                    {
                        float4 _3285 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_3217), float2(_3186, _3200), 0.0f);
                        float _3287 = _3285.x;
                        float _3288 = _3285.y;
                        float _3289 = _3285.z;
                        precise float _3290 = _3288 * _3288;
                        float _3291 = mad(_3288, 2.0f, -1.0f);
                        float _3292 = mad(_3287, 2.0f, -1.0f);
                        precise float _3294 = _3146 * _3291;
                        bool _3295 = _3146 == 0.0f;
                        float _3298 = _3294;
                        precise float _3299 = _3146 * _3292;
                        float _3302 = _3299;
                        float _3303 = mad(_3289, _3289, mad(_3287, _3287, _3290));
                        bool _3304 = 0.001000000047497451305389404296875f < _3303;
                        uint _3305 = 0u;
                        uint _3307 = 0u;
                        uint _3309 = 0u;
                        uint _3311 = 0u;
                        uint _3313 = 0u;
                        uint _3315 = 0u;
                        uint _3317 = 0u;
                        uint _3319 = 0u;
                        uint _3306;
                        uint _3308;
                        uint _3310;
                        uint _3312;
                        uint _3314;
                        uint _3316;
                        uint _3318;
                        uint _3320;
                        bool _3630;
                        for (;;)
                        {
                            uint _3321 = _3307 * 60u;
                            uint _3322 = _3321 + 12u;
                            uint _3323 = _3321 + 36u;
                            uint _3333 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 1024u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                            bool _3335 = (_3333 >> 31u) != 0u;
                            uint _3338 = min((_3335 ? 606783u : _3333), 999999u);
                            uint _3348 = _3335 ? (_3333 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_3333, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                            uint _3349 = _3321 + _3348;
                            uint _3357 = _3321 + 4u;
                            uint _3358 = _3357 + _3348;
                            uint _3366 = _3321 + 8u;
                            uint _3367 = _3366 + _3348;
                            uint _3375 = _3322 + _3348;
                            uint _3383 = _3323 + _3348;
                            uint _3391 = _3323 + 4u;
                            uint _3392 = _3391 + _3348;
                            float _3399 = asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3392 < _3348) ? _3391 : _3392), 2147483584u) >> 2u) * 4 + 0));
                            uint _3400 = _3323 + 8u;
                            uint _3401 = _3400 + _3348;
                            uint _3409 = _3322 + 4u;
                            uint _3410 = _3409 + _3348;
                            float _3417 = asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3410 < _3348) ? _3409 : _3410), 2147483584u) >> 2u) * 4 + 0));
                            uint _3418 = _3322 + 8u;
                            uint _3419 = _3418 + _3348;
                            uint _3427 = _3321 + 52u;
                            uint _3428 = _3321 + 24u;
                            uint _3429 = _3427 + _3348;
                            float _3436 = asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3429 < _3348) ? _3427 : _3429), 2147483584u) >> 2u) * 4 + 0));
                            uint _3437 = _3427 + 4u;
                            uint _3438 = _3437 + _3348;
                            float _3445 = asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3438 < _3348) ? _3437 : _3438), 2147483584u) >> 2u) * 4 + 0));
                            precise float _3446 = _2218 - asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3358 < _3348) ? _3357 : _3358), 2147483584u) >> 2u) * 4 + 0));
                            precise float _3447 = _2219 - asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3349 < _3348) ? _3321 : _3349), 2147483584u) >> 2u) * 4 + 0));
                            precise float _3448 = _2217 - asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3367 < _3348) ? _3366 : _3367), 2147483584u) >> 2u) * 4 + 0));
                            precise float _3449 = _3446 + _3298;
                            precise float _3450 = _3447 + _3302;
                            precise float _3451 = _3417 * _3449;
                            bool _3453 = _3449 == 0.0f;
                            precise float _3456 = _3399 * _3449;
                            precise float _3462 = (-0.0f) - asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3419 < _3348) ? _3418 : _3419), 2147483584u) >> 2u) * 4 + 0));
                            precise float _3463 = (-0.0f) - mad(asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3375 < _3348) ? _3322 : _3375), 2147483584u) >> 2u) * 4 + 0)), _3450, _3451);
                            float _3464 = mad(_3462, _3448, _3463);
                            float _3465 = mad(asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3401 < _3348) ? _3400 : _3401), 2147483584u) >> 2u) * 4 + 0)), _3448, mad(asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3383 < _3348) ? _3323 : _3383), 2147483584u) >> 2u) * 4 + 0)), _3450, _3456));
                            precise float _3466 = _3436 * _3464;
                            bool _3467 = _3436 == 0.0f;
                            precise float _3471 = _3436 * _3465;
                            float4 _3489 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5792u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_3217), float2(_3471, _3466), 0.0f);
                            float _3491 = _3489.x;
                            float _3492 = _3489.y;
                            float _3493 = _3489.z;
                            uint _3494 = _3428 + _3348;
                            float _3501 = asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3494 < _3348) ? _3428 : _3494), 2147483584u) >> 2u) * 4 + 0));
                            uint _3503 = _3428 + 4u;
                            uint _3504 = _3503 + _3348;
                            float _3511 = asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3504 < _3348) ? _3503 : _3504), 2147483584u) >> 2u) * 4 + 0));
                            uint _3513 = _3428 + 8u;
                            uint _3514 = _3513 + _3348;
                            float _3521 = asfloat(heap_ByteAddressBuffer(_3338).Load<uint>((min(((_3514 < _3348) ? _3513 : _3514), 2147483584u) >> 2u) * 4 + 0));
                            bool _3523 = _2192 || _2669;
                            bool _3526 = _3304 && (_3109 ? _3523 : (_2206 ? false : _3523));
                            float _3528 = _3526 ? rsqrt(_3303) : 0.0f;
                            precise float _3529 = _3528 * _3287;
                            bool _3530 = _3528 == 0.0f;
                            float _3534 = _3526 ? ((_3530 || (_3287 == 0.0f)) ? 0.0f : _3529) : 0.0f;
                            precise float _3535 = _3528 * _3288;
                            float _3539 = _3526 ? ((_3530 || (_3288 == 0.0f)) ? 0.0f : _3535) : 0.0f;
                            precise float _3540 = _3528 * _3289;
                            float _3544 = _3526 ? ((_3530 || (_3289 == 0.0f)) ? 0.0f : _3540) : 0.0f;
                            precise float _3545 = _3445 * _3270;
                            bool _3546 = _3445 == 0.0f;
                            float _3549 = _3545;
                            precise float _3550 = _3445 * _3265;
                            float _3553 = _3550;
                            precise float _3554 = _3445 * _3260;
                            float _3557 = _3554;
                            _3308 = _3307 + 1u;
                            precise float _3562 = _3549 * _3491;
                            float _3566 = _3562;
                            precise float _3567 = _3553 * _3492;
                            float _3571 = _3567;
                            precise float _3572 = _3557 * _3493;
                            float _3576 = _3572;
                            _3320 = (abs(_3501) > abs(asfloat(_3319))) ? asuint(_3501) : _3319;
                            precise float _3581 = _3566 * _3534;
                            float _3585 = _3581;
                            uint _3586 = asuint(_3585);
                            precise float _3587 = _3571 * _3539;
                            float _3591 = _3587;
                            uint _3592 = asuint(_3591);
                            precise float _3593 = _3576 * _3544;
                            float _3597 = _3593;
                            uint _3598 = asuint(_3597);
                            _3314 = (abs(_3511) > abs(asfloat(_3313))) ? asuint(_3511) : _3313;
                            _3318 = asuint((((_3317 | _3586) & 2147483647u) == 0u) ? asfloat(_3317 & _3586) : max(asfloat(_3317), _3585));
                            _3316 = asuint((((_3315 | _3592) & 2147483647u) == 0u) ? asfloat(_3315 & _3592) : max(asfloat(_3315), _3591));
                            _3310 = asuint((((_3309 | _3598) & 2147483647u) == 0u) ? asfloat(_3309 & _3598) : max(asfloat(_3309), _3597));
                            _3312 = (abs(_3521) > abs(asfloat(_3311))) ? asuint(_3521) : _3311;
                            _3306 = _3305 + 1u;
                            _3630 = (_3308 >= _3254) || (_3306 >= 1048576u);
                            if (_3630)
                            {
                                break;
                            }
                            else
                            {
                                _3305 = _3306;
                                _3307 = _3308;
                                _3309 = _3310;
                                _3311 = _3312;
                                _3313 = _3314;
                                _3315 = _3316;
                                _3317 = _3318;
                                _3319 = _3320;
                                continue;
                            }
                        }
                        _3631 = _3310;
                        _3632 = _3312;
                        _3633 = _3314;
                        _3634 = _3316;
                        _3635 = _3318;
                        _3636 = _3320;
                    }
                    precise float _3639 = asfloat(_3634) + asfloat(_3635);
                    precise float _3641 = _3639 + asfloat(_3631);
                    _3654 = asuint(mad(_3641, asfloat(_3636), asfloat(_3102)));
                    _3655 = asuint(mad(_3641, asfloat(_3633), asfloat(_3103)));
                    _3656 = asuint(mad(_3641, asfloat(_3632), asfloat(_3104)));
                }
                uint _19213;
                uint _19214;
                uint _19215;
                if (_3109 ? _2835 : true)
                {
                    _19213 = _3654;
                    _19214 = _3655;
                    _19215 = _3656;
                }
                else
                {
                    uint _3668 = min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4704u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                    uint _3671_dummy_parameter;
                    uint _3672;
                    spvTextureSize(heap_Texture2D_float4(_3668), 0u, _3672);
                    uint4 _3673 = uint4(spvTextureSize(heap_Texture2D_float4(_3668), 0u, _3671_dummy_parameter), _1797, _3672);
                    uint _3677 = _3673.x - 1u;
                    uint _3686 = ((_3677 >> 2u) & 16383u) | ((_3673.y - 1u) << 14u);
                    uint _3690 = 176u + _2171;
                    float _3697 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3690 < _2171) ? 176u : _3690), 2147483584u) >> 2u) * 4 + 0));
                    uint _3698 = 180u + _2171;
                    uint _3706 = 236u + _2171;
                    uint _3715 = 240u + _2171;
                    uint _3724 = 244u + _2171;
                    uint _3733 = 256u + _2171;
                    uint _3742 = 260u + _2171;
                    float _3750 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3742 < _2171) ? 260u : _3742), 2147483584u) >> 2u) * 4 + 0));
                    uint _3751 = 264u + _2171;
                    uint _3760 = 268u + _2171;
                    float _3768 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3760 < _2171) ? 268u : _3760), 2147483584u) >> 2u) * 4 + 0));
                    uint _3769 = 272u + _2171;
                    float _3777 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3769 < _2171) ? 272u : _3769), 2147483584u) >> 2u) * 4 + 0));
                    uint _3778 = 276u + _2171;
                    float _3786 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3778 < _2171) ? 276u : _3778), 2147483584u) >> 2u) * 4 + 0));
                    uint _3790 = 12u & 31u;
                    uint _3796 = 14u & 31u;
                    uint _3803 = spvBitfieldUExtract(2415923116u | ((_3673.w - 1u) << 16u), _3790, min((4u & 31u), (32u - _3790))) & 31u;
                    uint _3813 = asuint(asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(_2171, 2147483584u) >> 2u) * 4 + 0)));
                    uint _3814 = 160u + _2171;
                    float _3821 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3814 < _2171) ? 160u : _3814), 2147483584u) >> 2u) * 4 + 0));
                    uint _3822 = 164u + _2171;
                    float _3829 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3822 < _2171) ? 164u : _3822), 2147483584u) >> 2u) * 4 + 0));
                    uint _3830 = 168u + _2171;
                    float _3837 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3830 < _2171) ? 168u : _3830), 2147483584u) >> 2u) * 4 + 0));
                    uint _3838 = 172u + _2171;
                    float _3845 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3838 < _2171) ? 172u : _3838), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3846 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3698 < _2171) ? 180u : _3698), 2147483584u) >> 2u) * 4 + 0)) - _3697;
                    precise float _3847 = _2219 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3706 < _2171) ? 236u : _3706), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3848 = _2218 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3715 < _2171) ? 240u : _3715), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3849 = _3777 + _3777;
                    precise float _3850 = _3768 + _3768;
                    precise float _3851 = _3768 * (-2.0f);
                    float _3854 = _3851;
                    precise float _3855 = _3750 * _3847;
                    float _3859 = _3855;
                    precise float _3860 = (-0.0f) - _3848;
                    float _3861 = mad(_3860, asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3751 < _2171) ? 264u : _3751), 2147483584u) >> 2u) * 4 + 0)), 1.0f);
                    precise float _3862 = _3849 * _3850;
                    bool _3863 = _3849 == 0.0f;
                    float _3866 = _3862;
                    float4 _3874 = heap_Texture2D_float4(_3668).GatherRed(s0, float2(_3859, _3861));
                    float _3875 = _3874.x;
                    float _3876 = _3874.y;
                    float _3877 = _3874.z;
                    float _3878 = _3874.w;
                    float _3880 = frac(mad(float(int((((((_3677 << 30u) >> 30u) | (_3686 << 2u)) & 65535u) + 1u) >> _3803)), _3859, -0.5f));
                    float _3882 = (_3880 >= 1.0f) ? 0.999999940395355224609375f : _3880;
                    precise float _3883 = _3845 * _2217;
                    float _3889 = frac(mad(float(int((spvBitfieldUExtract(_3686, _3796, min((16u & 31u), (32u - _3796))) + 1u) >> _3803)), _3861, -0.5f));
                    float _3891 = (_3889 >= 1.0f) ? 0.999999940395355224609375f : _3889;
                    float _3893 = mad(_3846, clamp(_3883, 0.0f, 1.0f), _3697);
                    precise float _3894 = _3876 - _3877;
                    precise float _3895 = _3875 - _3878;
                    precise float _3896 = _3877 - _3878;
                    precise float _3897 = _3786 * _3875;
                    bool _3898 = _3786 == 0.0f;
                    precise float _3902 = _3894 - _3895;
                    precise float _3903 = _3786 * _3895;
                    precise float _3907 = (-0.0f) - _3786;
                    precise float _3908 = (-0.0f) - (_3897);
                    precise float _3910 = _3786 * _3896;
                    float _3914 = mad(_3896, _3882, _3878);
                    precise float _3915 = _3786 * _3902;
                    precise float _3919 = _3821 * _3893;
                    bool _3921 = _3893 == 0.0f;
                    precise float _3925 = _3876 - _3875;
                    float _3926 = mad(_3915, _3882, _3903);
                    float _3927 = mad(mad(_3786, _3876, mad(_3907, _3896, _3908)), _3891, _3910);
                    precise float _3929 = _3854 * _3926;
                    float _3933 = _3929;
                    precise float _3934 = _3849 * _3927;
                    float _3937 = _3934;
                    precise float _3938 = mad(_3925, _3882, _3875) - _3914;
                    precise float _3939 = _3933 * _3933;
                    precise float _3941 = _3837 * _3893;
                    float _3946 = mad(asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3733 < _2171) ? 256u : _3733), 2147483584u) >> 2u) * 4 + 0)), mad(_3938, _3891, _3914), asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_3724 < _2171) ? 244u : _3724), 2147483584u) >> 2u) * 4 + 0)));
                    float _3948 = rsqrt(mad(_3866, _3866, mad(_3937, _3937, _3939)));
                    precise float _3949 = _3829 * _3893;
                    precise float _3953 = _3937 * _3948;
                    bool _3955 = _3948 == 0.0f;
                    float _3957 = ((_3937 == 0.0f) || _3955) ? 0.0f : _3953;
                    precise float _3958 = _3933 * _3948;
                    float _3961 = ((_3933 == 0.0f) || _3955) ? 0.0f : _3958;
                    precise float _3962 = (-0.0f) - _3866;
                    precise float _3963 = _3948 * _3962;
                    float _3966 = (_3955 || (_3962 == 0.0f)) ? 0.0f : _3963;
                    uint _4458;
                    uint _4459;
                    uint _4460;
                    if (_3813 == 0u)
                    {
                        _4458 = 0u;
                        _4459 = 0u;
                        _4460 = 0u;
                    }
                    else
                    {
                        precise float _3967 = _2217 - _3946;
                        precise float _3968 = _3946 - _2217;
                        uint _3974;
                        uint _3976;
                        uint _3978;
                        uint _4371;
                        uint _4372;
                        uint _4373;
                        uint _3969 = 0u;
                        uint _3971 = 0u;
                        uint _3973 = 0u;
                        uint _3975 = 0u;
                        uint _3977 = 0u;
                        float _4014;
                        uint _4033;
                        bool _4228;
                        float _4236;
                        float _4245;
                        float _4254;
                        float _4262;
                        float _4271;
                        float _4280;
                        float _4289;
                        float _4311;
                        uint _4312;
                        float _4313;
                        uint _4314;
                        float _4315;
                        uint _4316;
                        for (;;)
                        {
                            uint _3979 = _3971 * 144u;
                            uint _3981 = _3979 + 128u;
                            uint _3991 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 2656u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                            bool _3993 = (_3991 >> 31u) != 0u;
                            uint _3996 = min((_3993 ? 606783u : _3991), 999999u);
                            uint _4006 = _3993 ? (_3991 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_3991, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                            uint _4007 = _3981 + _4006;
                            _4014 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4007 < _4006) ? _3981 : _4007), 2147483584u) >> 2u) * 4 + 0));
                            uint _4015 = _3981 + 4u;
                            uint _4016 = _4015 + _4006;
                            float _4023 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4016 < _4006) ? _4015 : _4016), 2147483584u) >> 2u) * 4 + 0));
                            uint _4024 = _3981 + 8u;
                            uint _4025 = _4024 + _4006;
                            _4033 = asuint(asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4025 < _4006) ? _4024 : _4025), 2147483584u) >> 2u) * 4 + 0)));
                            uint _4034 = _3981 + 12u;
                            uint _4035 = _4034 + _4006;
                            uint _4044 = _3979 + _4006;
                            uint _4052 = _3979 + 4u;
                            uint _4053 = _4052 + _4006;
                            uint _4061 = _3979 + 8u;
                            uint _4062 = _4061 + _4006;
                            uint _4070 = _3979 + 24u;
                            uint _4071 = _4070 + _4006;
                            float _4078 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4071 < _4006) ? _4070 : _4071), 2147483584u) >> 2u) * 4 + 0));
                            uint _4079 = _4070 + 4u;
                            uint _4080 = _4079 + _4006;
                            precise float _4089 = _2218 - asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4053 < _4006) ? _4052 : _4053), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4090 = _2217 - asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4062 < _4006) ? _4061 : _4062), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4091 = _2219 - asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4044 < _4006) ? _3979 : _4044), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4092 = (-0.0f) - _4089;
                            precise float _4094 = _4023 * _4090;
                            precise float _4099 = _4078 * _4091;
                            float4 _4113 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4035 < _4006) ? _4034 : _4035), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float2(_4099, mad(_4092, asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4080 < _4006) ? _4079 : _4080), 2147483584u) >> 2u) * 4 + 0)), 1.0f)), _4094);
                            uint _4118 = _3979 + 64u;
                            uint _4119 = _3979 + 112u;
                            uint _4120 = _4118 + _4006;
                            uint _4128 = _4118 + 4u;
                            uint _4129 = _4128 + _4006;
                            uint _4137 = _4118 + 8u;
                            uint _4138 = _4137 + _4006;
                            uint _4146 = _3979 + 80u;
                            uint _4147 = _4146 + _4006;
                            float _4154 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4147 < _4006) ? _4146 : _4147), 2147483584u) >> 2u) * 4 + 0));
                            uint _4155 = _4146 + 4u;
                            uint _4156 = _4155 + _4006;
                            float _4163 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4156 < _4006) ? _4155 : _4156), 2147483584u) >> 2u) * 4 + 0));
                            uint _4164 = _4146 + 8u;
                            uint _4165 = _4164 + _4006;
                            float _4172 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4165 < _4006) ? _4164 : _4165), 2147483584u) >> 2u) * 4 + 0));
                            uint _4173 = _3979 + 96u;
                            uint _4174 = _4119 + _4006;
                            uint _4182 = _4119 + 4u;
                            uint _4183 = _4182 + _4006;
                            uint _4191 = _4119 + 8u;
                            uint _4192 = _4191 + _4006;
                            uint _4200 = _4173 + _4006;
                            uint _4208 = _4173 + 4u;
                            uint _4209 = _4208 + _4006;
                            uint _4217 = _4173 + 8u;
                            uint _4218 = _4217 + _4006;
                            uint _4226 = _3979 + 36u;
                            uint _4227 = _3979 + 52u;
                            _4228 = _4033 != 1u;
                            uint _4229 = _4227 + _4006;
                            _4236 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4229 < _4006) ? _4227 : _4229), 2147483584u) >> 2u) * 4 + 0));
                            uint _4237 = _4227 + 4u;
                            uint _4238 = _4237 + _4006;
                            _4245 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4238 < _4006) ? _4237 : _4238), 2147483584u) >> 2u) * 4 + 0));
                            uint _4246 = _4227 + 8u;
                            uint _4247 = _4246 + _4006;
                            _4254 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4247 < _4006) ? _4246 : _4247), 2147483584u) >> 2u) * 4 + 0));
                            uint _4255 = _4226 + _4006;
                            _4262 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4255 < _4006) ? _4226 : _4255), 2147483584u) >> 2u) * 4 + 0));
                            uint _4263 = _4226 + 4u;
                            uint _4264 = _4263 + _4006;
                            _4271 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4264 < _4006) ? _4263 : _4264), 2147483584u) >> 2u) * 4 + 0));
                            uint _4272 = _4226 + 8u;
                            uint _4273 = _4272 + _4006;
                            _4280 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4273 < _4006) ? _4272 : _4273), 2147483584u) >> 2u) * 4 + 0));
                            uint _4281 = _4226 + 12u;
                            uint _4282 = _4281 + _4006;
                            _4289 = asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4282 < _4006) ? _4281 : _4282), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4290 = _4113.x - asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4120 < _4006) ? _4118 : _4120), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4291 = _4113.z - asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4138 < _4006) ? _4137 : _4138), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4292 = _4113.y - asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4129 < _4006) ? _4128 : _4129), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4293 = _4290 * _4154;
                            precise float _4299 = _4292 * _4163;
                            precise float _4305 = _4291 * _4172;
                            _4311 = mad(clamp(_4299, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4183 < _4006) ? _4182 : _4183), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4209 < _4006) ? _4208 : _4209), 2147483584u) >> 2u) * 4 + 0)));
                            _4312 = asuint(_4311);
                            _4313 = mad(clamp(_4305, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4192 < _4006) ? _4191 : _4192), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4218 < _4006) ? _4217 : _4218), 2147483584u) >> 2u) * 4 + 0)));
                            _4314 = asuint(_4313);
                            _4315 = mad(clamp(_4293, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4174 < _4006) ? _4119 : _4174), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_3996).Load<uint>((min(((_4200 < _4006) ? _4173 : _4200), 2147483584u) >> 2u) * 4 + 0)));
                            _4316 = asuint(_4315);
                            if (_4228)
                            {
                                uint _19216;
                                uint _19217;
                                uint _19218;
                                if (_4033 != 2u)
                                {
                                    _19216 = _4312;
                                    _19217 = _4316;
                                    _19218 = _4314;
                                }
                                else
                                {
                                    precise float _4342 = _4311 * _4311;
                                    float _4344 = mad(_4313, _4313, mad(_4315, _4315, _4342));
                                    float _4354 = asfloat(((9.9999997473787516355514526367188e-05f < _4344) && (_3109 && (_3106 && (_2192 ? true : (_1863 ? false : true))))) ? asuint(rsqrt(_4344)) : 0u);
                                    precise float _4355 = _4354 * _4315;
                                    bool _4356 = _4354 == 0.0f;
                                    precise float _4361 = _4354 * _4311;
                                    precise float _4366 = _4354 * _4313;
                                    _19216 = asuint((_4356 || (_4311 == 0.0f)) ? 0.0f : _4361);
                                    _19217 = asuint((_4356 || (_4315 == 0.0f)) ? 0.0f : _4355);
                                    _19218 = asuint((_4356 || (_4313 == 0.0f)) ? 0.0f : _4366);
                                }
                                _4371 = _19216;
                                _4372 = _19217;
                                _4373 = _19218;
                            }
                            else
                            {
                                precise float _4317 = _4311 * _4311;
                                float _4318 = mad(_4315, _4315, _4317);
                                float _4329 = asfloat(((9.9999997473787516355514526367188e-05f < _4318) && (_3109 && (_3106 && (_2192 ? true : (_1863 ? false : true))))) ? asuint(rsqrt(_4318)) : 0u);
                                precise float _4330 = _4329 * _4315;
                                bool _4331 = _4329 == 0.0f;
                                precise float _4336 = _4329 * _4311;
                                _4371 = asuint((_4331 || (_4311 == 0.0f)) ? 0.0f : _4336);
                                _4372 = asuint((_4331 || (_4315 == 0.0f)) ? 0.0f : _4330);
                                _4373 = _4314;
                            }
                            precise float _4374 = _3967 - _4245;
                            precise float _4375 = _4289 + _3968;
                            float _4376 = asfloat(_4373);
                            precise float _4377 = _4280 * _4376;
                            float _4381 = _4377;
                            uint _3972 = _3971 + 1u;
                            precise float _4382 = _4374 * _4254;
                            float _4387 = clamp(_4382, 0.0f, 1.0f);
                            uint _4388 = asuint(_4387);
                            precise float _4389 = _4375 * _4236;
                            float _4394 = clamp(_4389, 0.0f, 1.0f);
                            uint _4395 = asuint(_4394);
                            precise float _4398 = _4262 * _4394;
                            precise float _4411 = _4271 * _4387;
                            bool _4420 = _3109 && (_3106 && (_2192 ? true : (_1863 ? false : true)));
                            precise float _4424 = 1.0f - ((((_4388 | _4395) & 2147483647u) == 0u) ? asfloat(_4388 & _4395) : max(_4387, _4394));
                            float _4427 = asfloat(((1.0f > _4387) && _4420) ? 1065353216u : 0u);
                            precise float _4428 = _4014 * _4427;
                            float _4432 = _4428;
                            precise float _4433 = _4381 * _4424;
                            float _4438 = asfloat(((0.0f < _4387) && _4420) ? asuint(_4411) : asuint(_4398));
                            float _4439 = asfloat(_4372);
                            precise float _4440 = _4438 * _4439;
                            bool _4441 = _4438 == 0.0f;
                            float _4445 = asfloat(_4371);
                            precise float _4446 = _4438 * _4445;
                            _3974 = asuint(mad(_4433, _4432, asfloat(_3973)));
                            _3978 = asuint(mad(_4440, _4432, asfloat(_3977)));
                            _3976 = asuint(mad(_4446, _4432, asfloat(_3975)));
                            uint _3970 = _3969 + 1u;
                            if ((_3972 == _3813) || (_3970 >= 1048576u))
                            {
                                break;
                            }
                            else
                            {
                                _3969 = _3970;
                                _3971 = _3972;
                                _3973 = _3974;
                                _3975 = _3976;
                                _3977 = _3978;
                                continue;
                            }
                        }
                        _4458 = _3974;
                        _4459 = _3976;
                        _4460 = _3978;
                    }
                    precise float _4462 = asfloat(_4459) + (_3949);
                    precise float _4464 = asfloat(_4460) + (_3919);
                    precise float _4466 = asfloat(_4458) + (_3941);
                    precise float _4467 = _3961 * _4462;
                    precise float _4474 = (-0.0f) - mad(_3966, _4466, mad(_3957, _4464, _4467));
                    float _4475 = mad(_3961, _4474, _4462);
                    float _4476 = mad(_3957, _4474, _4464);
                    float _4477 = mad(_3966, _4474, _4466);
                    precise float _4478 = _4475 * _4475;
                    float _4480 = mad(_4477, _4477, mad(_4476, _4476, _4478));
                    bool _4483 = (0.001000000047497451305389404296875f < _4480) && (_2192 || _2669);
                    precise float _4484 = _4464 * _4464;
                    float _4487 = _4483 ? rsqrt(_4480) : 0.0f;
                    precise float _4492 = _4487 * _4476;
                    bool _4493 = _4487 == 0.0f;
                    float _4497 = _4483 ? ((_4493 || (_4476 == 0.0f)) ? 0.0f : _4492) : _4476;
                    precise float _4498 = _4487 * _4475;
                    float _4502 = _4483 ? ((_4493 || (_4475 == 0.0f)) ? 0.0f : _4498) : _4475;
                    precise float _4503 = _4487 * _4477;
                    float _4507 = _4483 ? ((_4493 || (_4477 == 0.0f)) ? 0.0f : _4503) : _4477;
                    float _4509 = _4483 ? sqrt(_4483 ? mad(_4466, _4466, _4483 ? mad(_4462, _4462, _4483 ? _4484 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
                    precise float _4510 = _4497 * _4509;
                    bool _4512 = _4509 == 0.0f;
                    precise float _4516 = _4502 * _4509;
                    precise float _4521 = _4507 * _4509;
                    precise float _4526 = _3946 - _2217;
                    precise float _4527 = (_4483 ? (((_4507 == 0.0f) || _4512) ? 0.0f : _4521) : 0.0f) - _4466;
                    precise float _4528 = (_4483 ? (((_4502 == 0.0f) || _4512) ? 0.0f : _4516) : 0.0f) - _4462;
                    precise float _4529 = (_4483 ? (((_4497 == 0.0f) || _4512) ? 0.0f : _4510) : 0.0f) - _4464;
                    uint _4530 = 224u + _2171;
                    uint _4538 = 228u + _2171;
                    float _4546 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_4538 < _2171) ? 228u : _4538), 2147483584u) >> 2u) * 4 + 0));
                    uint _4547 = 232u + _2171;
                    float _4555 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_4547 < _2171) ? 232u : _4547), 2147483584u) >> 2u) * 4 + 0));
                    precise float _4556 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_4530 < _2171) ? 224u : _4530), 2147483584u) >> 2u) * 4 + 0)) + _4526;
                    precise float _4557 = _4556 * _4546;
                    float _4562 = clamp(_4557, 0.0f, 1.0f);
                    precise float _4563 = _4555 * _4562;
                    float _4567 = _4563;
                    float _4568 = mad(_4567, _4528, _4462);
                    float _4569 = mad(_4567, _4529, _4464);
                    float _4570 = mad(_4567, _4527, _4466);
                    precise float _4572 = asfloat(_3655) - _4568;
                    precise float _4574 = asfloat(_3654) - _4569;
                    precise float _4576 = asfloat(_3656) - _4570;
                    _19213 = asuint(mad(_4574, _3108, _4569));
                    _19214 = asuint(mad(_4572, _3108, _4568));
                    _19215 = asuint(mad(_4576, _3108, _4570));
                }
                _4583 = _19213;
                _4584 = _19214;
                _4585 = _19215;
            }
            uint _4590 = (((_1650 << 8u) >> 8u) * 12616645u) + 1013904223u;
            precise float _4591 = _1384 * _1384;
            precise float _4592 = _1362 * _1362;
            precise float _4593 = _1485 * _1485;
            uint _4596 = ((_4590 << 8u) >> 8u) * 12616645u;
            uint _4599 = _4596 + 1013904223u;
            uint _4606 = (12616645u * (((_4596 + 1289706101u) << 8u) >> 8u)) + 1013904223u;
            precise float _4608 = 1.0f - asfloat(_2006);
            uint _4609 = asuint(_4608);
            float _4610 = mad(_1385, _1385, mad(_1383, _1383, _4591));
            float _4611 = mad(_1363, _1363, mad(_1361, _1361, _4592));
            float _4612 = mad(_1486, _1486, mad(_1484, _1484, _4593));
            uint _4616 = (_4606 << 8u) >> 8u;
            uint _4618 = (((_4599 << 8u) >> 8u) * _4616) + _4590;
            uint _4619 = 280u + _2171;
            float _4627 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_4619 < _2171) ? 280u : _4619), 2147483584u) >> 2u) * 4 + 0));
            uint _4628 = _1212 * 80u;
            uint _4629 = _4628 + 56u;
            uint _4631 = _4629 + _2123;
            uint _4635 = min(((_4631 < _2123) ? _4629 : _4631), 2147483584u) >> 2u;
            float3 _4645 = asfloat(heap_ByteAddressBuffer(_2111).Load3(_4635 * 4 + 0));
            float _4648 = _4645.z;
            uint _4650 = _4628 + 68u;
            uint _4651 = _4650 + _2123;
            uint _4655 = min(((_4651 < _2123) ? _4650 : _4651), 2147483584u) >> 2u;
            float3 _4665 = asfloat(heap_ByteAddressBuffer(_2111).Load3(_4655 * 4 + 0));
            float _4666 = _4665.x;
            float _4668 = _4665.y;
            float _4669 = _4665.z;
            uint _4671 = _4628 + _2123;
            uint _4679 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_4671 < _2123) ? _4628 : _4671), 2147483584u) >> 2u) * 4 + 0)));
            uint _4680 = _4628 + 44u;
            uint _4681 = _4680 + _2123;
            uint _4685 = min(((_4681 < _2123) ? _4680 : _4681), 2147483584u) >> 2u;
            float3 _4695 = asfloat(heap_ByteAddressBuffer(_2111).Load3(_4685 * 4 + 0));
            float _4696 = _4695.x;
            float _4697 = _4695.y;
            float _4698 = _4695.z;
            uint _4699 = _4628 + 12u;
            uint _4700 = _4699 + _2123;
            uint _4708 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_4700 < _2123) ? _4699 : _4700), 2147483584u) >> 2u) * 4 + 0)));
            uint _4709 = _4628 + 16u;
            uint _4710 = _4709 + _2123;
            uint _4718 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_4710 < _2123) ? _4709 : _4710), 2147483584u) >> 2u) * 4 + 0)));
            uint _4719 = _4628 + 20u;
            uint _4720 = _4719 + _2123;
            uint _4728 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_4720 < _2123) ? _4719 : _4720), 2147483584u) >> 2u) * 4 + 0)));
            uint _4729 = _4628 + 24u;
            uint _4730 = _4729 + _2123;
            uint _4738 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_4730 < _2123) ? _4729 : _4730), 2147483584u) >> 2u) * 4 + 0)));
            uint _4739 = _4628 + 28u;
            uint _4741 = _4739 + _2123;
            float _4748 = asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_4741 < _2123) ? _4739 : _4741), 2147483584u) >> 2u) * 4 + 0));
            uint _4749 = _4628 + 32u;
            uint _4750 = _4749 + _2123;
            uint _4754 = min(((_4750 < _2123) ? _4749 : _4750), 2147483584u) >> 2u;
            float3 _4764 = asfloat(heap_ByteAddressBuffer(_2111).Load3(_4754 * 4 + 0));
            float _4765 = _4764.x;
            float _4766 = _4764.y;
            float _4767 = _4764.z;
            uint _4769 = (_4618 << 8u) >> 8u;
            uint _4771 = (_4769 * _4616) + _4599;
            float _4773 = rsqrt(_4610);
            bool _4774 = 0.0f < _4610;
            bool _4775 = 0.0f < _4611;
            uint _4779 = (_4769 * ((_4771 << 8u) >> 8u)) + _4606;
            float _4782 = rsqrt(_4611);
            float _4783 = asfloat(_4583);
            precise float _4784 = _4627 * _4783;
            bool _4785 = _4627 == 0.0f;
            float _4788 = (_4785 || (_4783 == 0.0f)) ? 0.0f : _4784;
            uint _4789 = _4779 >> 12u;
            uint _4790 = (_4771 >> 12u) ^ _4771;
            bool _4791 = 0.0f < _4612;
            float _4792 = rsqrt(_4612);
            float _4793 = asfloat(_4584);
            precise float _4794 = _4627 * _4793;
            float _4797 = (_4785 || (_4793 == 0.0f)) ? 0.0f : _4794;
            uint _4798 = _4789 ^ _4779;
            precise float _4799 = _4788 * _1383;
            bool _4800 = _4788 == 0.0f;
            bool _4801 = _1383 == 0.0f;
            precise float _4804 = _4788 * _1361;
            bool _4805 = _1361 == 0.0f;
            precise float _4808 = _4788 * _1484;
            bool _4809 = _1484 == 0.0f;
            float _4812 = asfloat(_4585);
            precise float _4813 = _4627 * _4812;
            float _4816 = (_4785 || (_4812 == 0.0f)) ? 0.0f : _4813;
            uint _4820 = (_4798 << 8u) >> 8u;
            uint _4822 = (((_4790 << 8u) >> 8u) * _4820) + ((_4618 >> 12u) ^ _4618);
            uint _4827 = (_4822 << 8u) >> 8u;
            uint _4829 = (_4827 * _4820) + _4790;
            float _4832 = mad(_1363, _4816, mad(_1362, _4797, (_4800 || _4805) ? 0.0f : _4804));
            float _4833 = mad(_1486, _4816, mad(_1485, _4797, (_4800 || _4809) ? 0.0f : _4808));
            float _4834 = mad(_1385, _4816, mad(_1384, _4797, (_4800 || _4801) ? 0.0f : _4799));
            float _4840 = float(16777215u & _4822);
            precise float _4841 = _4782 * _4832;
            bool _4842 = _4782 == 0.0f;
            uint _4846 = asuint((_4842 || (_4832 == 0.0f)) ? 0.0f : _4841);
            precise float _4847 = _4792 * _4833;
            bool _4848 = _4792 == 0.0f;
            uint _4852 = asuint((_4848 || (_4833 == 0.0f)) ? 0.0f : _4847);
            float _4854 = float(16777215u & _4829);
            precise float _4855 = 5.9604644775390625e-08f * _4840;
            uint _4860 = _4775 ? _4846 : 0u;
            uint _4861 = _4791 ? _4852 : 0u;
            float _4862 = float(16777215u & ((_4827 * ((_4829 << 8u) >> 8u)) + _4798));
            float _4864 = asfloat(_788);
            precise float _4865 = _4864 - _4645.y;
            float _4866 = asfloat(_789);
            precise float _4867 = _4866 - _4645.x;
            precise float _4869 = _4773 * _4834;
            bool _4870 = _4773 == 0.0f;
            uint _4874 = asuint((_4870 || (_4834 == 0.0f)) ? 0.0f : _4869);
            precise float _4875 = 5.9604644775390625e-08f * _4854;
            uint _4880 = (_4679 << 24u) >> 24u;
            bool _4881 = _4880 == 0u;
            precise float _4882 = _4865 * _4668;
            float _4887 = asfloat(_787);
            precise float _4888 = _4887 - _4648;
            uint _4890 = _4774 ? _4874 : 0u;
            precise float _4891 = 5.9604644775390625e-08f * _4862;
            uint _4894 = asuint(_4891);
            float _4897 = clamp(mad(_4888, _4669, mad(_4867, _4666, _4882)), 0.0f, 1.0f);
            uint _4923;
            uint _4924;
            uint _4925;
            uint _4926;
            uint _4927;
            uint _4929;
            uint _4931;
            uint _4933;
            uint _4934;
            uint _4936;
            uint _4938;
            uint _4940;
            uint _4941;
            uint _4942;
            uint _4943;
            uint _4944;
            uint _4945;
            if (_4881)
            {
                float _4898 = asfloat(_4890);
                precise float _4899 = _4898 * _4898;
                float _4900 = asfloat(_4860);
                float _4902 = asfloat(_4861);
                float _4903 = mad(_4902, _4902, mad(_4900, _4900, _4899));
                float _4904 = rsqrt(_4903);
                precise float _4907 = _4902 * _4904;
                bool _4909 = _4904 == 0.0f;
                precise float _4913 = _4900 * _4904;
                precise float _4918 = _4898 * _4904;
                _4923 = 0u;
                _4924 = 0u;
                _4925 = 0u;
                _4926 = 260u;
                _4927 = 261u;
                _4929 = 262u;
                _4931 = 263u;
                _4933 = 268u;
                _4934 = 269u;
                _4936 = 270u;
                _4938 = 271u;
                _4940 = asuint(sqrt(_4903));
                _4941 = asuint(((_4902 == 0.0f) || _4909) ? 0.0f : _4907);
                _4942 = asuint(((_4900 == 0.0f) || _4909) ? 0.0f : _4913);
                _4943 = asuint(((_4898 == 0.0f) || _4909) ? 0.0f : _4918);
                _4944 = 1065353216u;
                _4945 = _4894;
            }
            else
            {
                _4923 = _2006;
                _4924 = asuint(_4862);
                _4925 = asuint(_4888);
                _4926 = asuint(_4867);
                _4927 = _4874;
                _4929 = asuint(_4648);
                _4931 = asuint(_4666);
                _4933 = asuint(_4669);
                _4934 = _4846;
                _4936 = _4852;
                _4938 = _4789;
                _4940 = 0u;
                _4941 = _4861;
                _4942 = _4860;
                _4943 = _4890;
                _4944 = 0u;
                _4945 = 0u;
            }
            uint _5737;
            uint _5738;
            uint _5739;
            uint _5740;
            uint _5741;
            uint _5742;
            uint _5743;
            uint _5744;
            uint _5745;
            uint _5746;
            uint _5747;
            uint _5748;
            uint _5749;
            uint _5750;
            uint _5751;
            uint _5752;
            uint _5753;
            uint _5754;
            uint _5755;
            uint _5756;
            uint _5757;
            uint _5758;
            uint _5759;
            uint _5760;
            uint _5761;
            bool _18911;
            bool _19260;
            if (_4881)
            {
                _5737 = _4923;
                _5738 = _4924;
                _5739 = _4925;
                _5740 = _4926;
                _5741 = _4927;
                _5742 = _4929;
                _5743 = _4931;
                _5744 = _4933;
                _5745 = _4934;
                _5746 = _4936;
                _5747 = _4938;
                _5748 = _4940;
                _5749 = _4941;
                _5750 = _4942;
                _5751 = _4943;
                _5752 = _4944;
                _5753 = 0u;
                _5754 = 0u;
                _5755 = _4944;
                _5756 = 0u;
                _5757 = 0u;
                _5758 = 0u;
                _5759 = 0u;
                _5760 = _4944;
                _5761 = _4945;
                _19260 = false;
                _18911 = true;
            }
            else
            {
                float _4946 = asfloat(_4943);
                precise float _4947 = _4946 * _4946;
                uint _4951 = asuint(spvUnpackHalf2x16(_4708 & 65535u).x);
                float _4952 = asfloat(_4942);
                float _4954 = asfloat(_4941);
                float _4955 = mad(_4954, _4954, mad(_4952, _4952, _4947));
                float _4956 = rsqrt(_4955);
                uint _4957 = _4628 + 4u;
                uint _4958 = _4957 + _2123;
                uint _4962 = min(((_4958 < _2123) ? _4957 : _4958), 2147483584u) >> 2u;
                float2 _4969 = asfloat(heap_ByteAddressBuffer(_2111).Load2(_4962 * 4 + 0));
                uint _4971 = asuint(_4969.x);
                uint _4973 = asuint(_4969.y);
                float _4974 = sqrt(_4955);
                precise float _4976 = _4954 * _4956;
                bool _4978 = _4956 == 0.0f;
                uint _4981 = asuint(((_4954 == 0.0f) || _4978) ? 0.0f : _4976);
                precise float _4982 = _4952 * _4956;
                uint _4986 = asuint(((_4952 == 0.0f) || _4978) ? 0.0f : _4982);
                precise float _4987 = _4946 * _4956;
                uint _4991 = asuint(((_4946 == 0.0f) || _4978) ? 0.0f : _4987);
                bool _4992 = 9.9999997473787516355514526367188e-05f < _4974;
                uint _4998;
                uint _5000;
                uint _5002;
                uint _5006;
                uint _5008;
                uint _5010;
                uint _5012;
                uint _5014;
                uint _5016;
                uint _5018;
                uint _5020;
                uint _5022;
                uint _5024;
                uint _5004;
                bool _18913;
                bool _19259;
                uint _4993 = 0u;
                uint _4995 = 0u;
                uint _4997 = 0u;
                uint _4999 = 0u;
                uint _5001 = 0u;
                uint _5003 = _4971;
                uint _5005 = 1065353216u;
                uint _5007 = 0u;
                uint _5009 = 0u;
                uint _5011 = 1065353216u;
                uint _5013 = 0u;
                uint _5015 = 0u;
                uint _5017 = 0u;
                uint _5019 = 0u;
                uint _5021 = 1065353216u;
                uint _5023 = _4894;
                uint _4996;
                uint _5025;
                uint _5035;
                uint _5045;
                uint _5055;
                uint _5065;
                uint _5075;
                float _5084;
                float _5101;
                float _5102;
                float _5103;
                float _5120;
                float _5121;
                float _5122;
                bool _5123;
                for (;;)
                {
                    _5025 = 255u & _5003;
                    _4996 = _4995 + 1u;
                    uint _5026 = _5025 * 80u;
                    uint _5027 = _5026 + _2123;
                    _5035 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_5027 < _2123) ? _5026 : _5027), 2147483584u) >> 2u) * 4 + 0)));
                    uint _5036 = _5026 + 12u;
                    uint _5037 = _5036 + _2123;
                    _5045 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_5037 < _2123) ? _5036 : _5037), 2147483584u) >> 2u) * 4 + 0)));
                    uint _5046 = _5026 + 16u;
                    uint _5047 = _5046 + _2123;
                    _5055 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_5047 < _2123) ? _5046 : _5047), 2147483584u) >> 2u) * 4 + 0)));
                    uint _5056 = _5026 + 20u;
                    uint _5057 = _5056 + _2123;
                    _5065 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_5057 < _2123) ? _5056 : _5057), 2147483584u) >> 2u) * 4 + 0)));
                    uint _5066 = _5026 + 24u;
                    uint _5067 = _5066 + _2123;
                    _5075 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_5067 < _2123) ? _5066 : _5067), 2147483584u) >> 2u) * 4 + 0)));
                    uint _5076 = _5026 + 28u;
                    uint _5077 = _5076 + _2123;
                    _5084 = asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_5077 < _2123) ? _5076 : _5077), 2147483584u) >> 2u) * 4 + 0));
                    uint _5085 = _5026 + 32u;
                    uint _5086 = _5085 + _2123;
                    uint _5090 = min(((_5086 < _2123) ? _5085 : _5086), 2147483584u) >> 2u;
                    float3 _5100 = asfloat(heap_ByteAddressBuffer(_2111).Load3(_5090 * 4 + 0));
                    _5101 = _5100.x;
                    _5102 = _5100.y;
                    _5103 = _5100.z;
                    uint _5104 = _5026 + 44u;
                    uint _5105 = _5104 + _2123;
                    uint _5109 = min(((_5105 < _2123) ? _5104 : _5105), 2147483584u) >> 2u;
                    float3 _5119 = asfloat(heap_ByteAddressBuffer(_2111).Load3(_5109 * 4 + 0));
                    _5120 = _5119.x;
                    _5121 = _5119.y;
                    _5122 = _5119.z;
                    _5123 = int(_4996) < int(_4880);
                    uint _5143;
                    if (_5123)
                    {
                        uint _5126 = (_4996 == 4u) ? _4973 : (_5003 >> 8u);
                        uint _5129 = ((255u & _5126) * 80u) + 12u;
                        uint _5130 = _5129 + _2123;
                        _5004 = _5126;
                        _5143 = asuint(spvUnpackHalf2x16(asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_5130 < _2123) ? _5129 : _5130), 2147483584u) >> 2u) * 4 + 0))) & 65535u).x);
                    }
                    else
                    {
                        _5004 = _5003;
                        _5143 = _4951;
                    }
                    float2 _5146 = spvUnpackHalf2x16((_5035 >> 16u) & 65535u);
                    float _5147 = _5146.x;
                    uint _5148 = asuint(_5147);
                    float _5155 = mad(spvUnpackHalf2x16(_5045 >> 16u).x, asfloat(_2098), 0.0f);
                    uint _5164 = 28u & (_5035 >> 6u);
                    precise float _5167 = 1.0f / ((((953267991u | _5148) & 2147483647u) == 0u) ? asfloat(953267991u & _5148) : max(9.9999997473787516355514526367188e-05f, _5147));
                    uint _5177 = ((_5164 + 31248u) - 31152u) >> 2u;
                    uint _5185 = ((_5164 + 31216u) - 31152u) >> 2u;
                    uint _5191 = ((_5164 + 31184u) - 31152u) >> 2u;
                    uint _5197 = ((_5164 + 31152u) - 31152u) >> 2u;
                    float _5202 = asfloat(_5143);
                    precise float _5203 = _5202 * _5202;
                    float _5206 = mad(_5203, asfloat(_106[(_5177 > 67u) ? 67u : _5177]), asfloat(_106[(_5185 > 67u) ? 67u : _5185]));
                    precise float _5207 = _5206 * _5202;
                    float _5211 = _5207;
                    precise float _5217 = (-0.0f) - spvUnpackHalf2x16(_5055).x;
                    float _5219 = mad(_4974, 1.0f, _5217);
                    precise float _5220 = _5211 * _5167;
                    float _5224 = ((_5211 == 0.0f) || (_5167 == 0.0f)) ? 0.0f : _5220;
                    precise float _5225 = 1.0f / mad(spvUnpackHalf2x16(_5055 >> 16u).x, 1.0f, _5217);
                    precise float _5226 = _5219 * _5225;
                    float4 _5248 = heap_Texture1D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_148 + 288u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(((_5219 == 0.0f) || (_5225 == 0.0f)) ? 0.0f : _5226, 0.0f, 1.0f), 0.0f);
                    float _5249 = _5248.x;
                    uint _5259 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 1760u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                    bool _5261 = (_5259 >> 31u) != 0u;
                    uint _5264 = min((_5261 ? 606783u : _5259), 999999u);
                    uint _5274 = _5261 ? (_5259 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_5259, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                    uint _5275 = 1544u + _5274;
                    float _5283 = asfloat(heap_ByteAddressBuffer(_5264).Load<uint>((min(((_5275 < _5274) ? 1544u : _5275), 2147483584u) >> 2u) * 4 + 0));
                    precise float _5284 = _5155 * _5249;
                    float _5288 = ((_5155 == 0.0f) || (_5249 == 0.0f)) ? 0.0f : _5284;
                    float2 _5292 = spvUnpackHalf2x16(_5075);
                    float _5293 = _5292.x;
                    precise float _5294 = (-0.0f) - _5293;
                    precise float _5296 = _5288 * _5084;
                    float _5300 = ((_5288 == 0.0f) || (_5084 == 0.0f)) ? 0.0f : _5296;
                    precise float _5301 = _5283 * 0.15915493667125701904296875f;
                    float _5303 = _5301;
                    float _5304 = mad(_5288, mad(spvUnpackHalf2x16(_5075 >> 16u).x, 1.0f, _5294), _5293);
                    uint _5308 = (12616645u * (((_5023 + _5025) << 8u) >> 8u)) + 1013904223u;
                    float _5311 = mad(spvUnpackHalf2x16(_5065).x, 0.00999999977648258209228515625f, 0.0f);
                    float _5316 = mad(spvUnpackHalf2x16(_5065 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                    uint _5320 = (12616645u * ((_5308 << 8u) >> 8u)) + 1013904223u;
                    precise float _5321 = _5311 * _5303;
                    bool _5323 = _5303 == 0.0f;
                    float _5325 = _5321;
                    precise float _5326 = _5316 * _5303;
                    float _5329 = _5326;
                    uint _5333 = (12616645u * ((_5320 << 8u) >> 8u)) + _5308;
                    uint _5339 = (12616645u * ((_5333 << 8u) >> 8u)) + _5320;
                    uint _5341 = (_5339 >> 12u) ^ _5339;
                    uint _5345 = (12616645u * ((_5341 << 8u) >> 8u)) + ((_5333 >> 12u) ^ _5333);
                    uint _5349 = (12616645u * ((_5345 << 8u) >> 8u)) + _5341;
                    uint _5355 = (_5345 >> 12u) ^ _5345;
                    precise float _5356 = float((16777215u & _5349) ^ (_5349 >> 12u)) + _4854;
                    uint _5361 = (12616645u * ((_5355 << 8u) >> 8u)) + 1013904223u;
                    precise float _5362 = 5.9604644775390625e-08f * _5356;
                    float _5364 = _5362;
                    uint _5369 = (12616645u * ((_5361 << 8u) >> 8u)) + 1013904223u;
                    precise float _5370 = float(16777215u & _5355) + _4840;
                    uint _5374 = (12616645u * ((_5369 << 8u) >> 8u)) + _5361;
                    precise float _5375 = 5.9604644775390625e-08f * _5370;
                    float _5377 = _5375;
                    uint _5383 = (12616645u * ((_5374 << 8u) >> 8u)) + _5369;
                    uint _5385 = (_5383 >> 12u) ^ _5383;
                    uint _5389 = (12616645u * ((_5385 << 8u) >> 8u)) + ((_5374 >> 12u) ^ _5374);
                    uint _5393 = (12616645u * ((_5389 << 8u) >> 8u)) + _5385;
                    float _5398 = mad(1.1920928955078125e-07f, float((16777215u & _5393) ^ (_5393 >> 12u)), -1.0f);
                    precise float _5401 = _5398 * _5398;
                    _5024 = (_5389 >> 12u) ^ _5389;
                    float _5404 = mad(1.1920928955078125e-07f, float(16777215u & _5024), -1.0f);
                    float _5406 = rsqrt(mad(_5404, _5404, _5401));
                    precise float _5407 = _5404 * _5406;
                    bool _5409 = _5406 == 0.0f;
                    float _5411 = ((_5404 == 0.0f) || _5409) ? 0.0f : _5407;
                    precise float _5414 = _5398 * _5406;
                    float _5417 = ((_5398 == 0.0f) || _5409) ? 0.0f : _5414;
                    uint _5430 = min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3840u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                    uint _5433 = min(67u, 2047u);
                    float4 _5437 = heap_Texture2D_float4(_5430).SampleLevel(heap_sampler(_5433), float2(mad(_5329, _5411, _5377), mad(_5329, _5417, _5364)), 0.0f);
                    float4 _5441 = heap_Texture2D_float4(_5430).SampleLevel(heap_sampler(_5433), float2(mad(_5325, _5411, _5377), mad(_5325, _5417, _5364)), 0.0f);
                    float _5443 = _5441.x;
                    float _5444 = _5441.y;
                    precise float _5445 = _5437.x - _5443;
                    precise float _5446 = _5445 * 2.0f;
                    float _5448 = asfloat(_5019);
                    precise float _5449 = _5101 * _5448;
                    bool _5450 = _5101 == 0.0f;
                    bool _5451 = _5448 == 0.0f;
                    float _5454 = mad(_5446, _5288, mad(_5443, 2.0f, -1.0f));
                    float _5455 = asfloat(_5011);
                    precise float _5457 = _5454 * _5304;
                    bool _5459 = _5304 == 0.0f;
                    float _5462 = asfloat(_5021);
                    precise float _5463 = _5101 * _5462;
                    bool _5464 = _5462 == 0.0f;
                    float _5467 = asfloat(_5015);
                    precise float _5468 = _5101 * _5467;
                    bool _5469 = _5467 == 0.0f;
                    precise float _5472 = _5120 * _5462;
                    bool _5473 = _5120 == 0.0f;
                    float _5476 = asfloat(_5009);
                    float _5477 = mad(_5103, _5476, mad(_5102, _5455, (_5450 || _5451) ? 0.0f : _5449));
                    float _5478 = asfloat(_5017);
                    float _5480 = asfloat(_5007);
                    precise float _5482 = _5120 * _5448;
                    precise float _5485 = _5120 * _5467;
                    float _5489 = asfloat(_5013);
                    float _5490 = mad(_5103, _5489, mad(_5102, _5478, (_5450 || _5464) ? 0.0f : _5463));
                    float _5491 = asfloat(_5005);
                    float _5492 = mad(_5103, _5491, mad(_5102, _5480, (_5450 || _5469) ? 0.0f : _5468));
                    float _5495 = mad(_5122, _5489, mad(_5121, _5478, (_5473 || _5464) ? 0.0f : _5472));
                    float _5498 = mad(_5122, _5476, mad(_5121, _5455, (_5473 || _5451) ? 0.0f : _5482));
                    float _5499 = mad(_5122, _5491, mad(_5121, _5480, (_5473 || _5469) ? 0.0f : _5485));
                    precise float _5501 = _5203 * _5203;
                    float _5502 = asfloat(_106[(_5197 > 67u) ? 67u : _5197]);
                    precise float _5503 = _5203 * _5502;
                    precise float _5508 = _5498 * _5492;
                    bool _5509 = _5498 == 0.0f;
                    bool _5510 = _5492 == 0.0f;
                    precise float _5513 = _5499 * _5490;
                    bool _5514 = _5499 == 0.0f;
                    bool _5515 = _5490 == 0.0f;
                    float _5518 = asfloat(_4992 ? _4986 : 0u);
                    precise float _5519 = _5477 * _5518;
                    bool _5520 = _5477 == 0.0f;
                    bool _5521 = _5518 == 0.0f;
                    precise float _5524 = _5498 * _5518;
                    float _5528 = mad(asfloat(_106[(_5191 > 67u) ? 67u : _5191]), _5501, _5503);
                    precise float _5529 = _5495 * _5477;
                    bool _5530 = _5495 == 0.0f;
                    precise float _5533 = (-0.0f) - ((_5514 || _5515) ? 0.0f : _5513);
                    float _5534 = mad(_5495, _5492, _5533);
                    float _5535 = asfloat(_4992 ? _4991 : 0u);
                    float _5539 = asfloat(_4992 ? _4981 : 0u);
                    float _5542 = mad(mad(_5492, _5539, mad(_5490, _5535, (_5520 || _5521) ? 0.0f : _5519)), _5300, ((_5454 == 0.0f) || _5459) ? 0.0f : _5457);
                    precise float _5543 = _5224 * _5542;
                    bool _5544 = _5224 == 0.0f;
                    bool _5545 = _5542 == 0.0f;
                    float _5547 = (_5544 || _5545) ? 0.0f : _5543;
                    precise float _5548 = _5528 * _5542;
                    bool _5549 = _5528 == 0.0f;
                    float _5551 = (_5549 || _5545) ? 0.0f : _5548;
                    float _5552 = mad(_5547, _5547, 1.0f);
                    precise float _5553 = 1.0f / _5547;
                    precise float _5556 = _5551 * _5490;
                    bool _5557 = _5551 == 0.0f;
                    float _5561 = rsqrt(_5552);
                    precise float _5562 = _5437.y - _5444;
                    precise float _5563 = _5562 * 2.0f;
                    precise float _5564 = _5551 * _5553;
                    float _5567 = (_5557 || (_5553 == 0.0f)) ? 0.0f : _5564;
                    precise float _5568 = (-1.0f) + sqrt(_5552);
                    float _5569 = mad(_5563, _5288, mad(_5444, 2.0f, -1.0f));
                    precise float _5570 = _5567 * _5568;
                    precise float _5576 = _5569 * _5304;
                    float _5581 = mad(mad(_5499, _5539, mad(_5495, _5535, (_5509 || _5521) ? 0.0f : _5524)), _5300, ((_5569 == 0.0f) || _5459) ? 0.0f : _5576);
                    precise float _5582 = _5551 * _5477;
                    precise float _5585 = _5551 * _5492;
                    precise float _5588 = _5224 * _5581;
                    bool _5589 = _5581 == 0.0f;
                    float _5591 = (_5544 || _5589) ? 0.0f : _5588;
                    precise float _5592 = _5528 * _5581;
                    float _5594 = (_5549 || _5589) ? 0.0f : _5592;
                    precise float _5595 = (-0.0f) - ((_5509 || _5510) ? 0.0f : _5508);
                    float _5596 = mad(_5499, _5477, _5595);
                    float _5597 = asfloat((0.001000000047497451305389404296875f < abs(_5547)) ? asuint(((_5567 == 0.0f) || (_5568 == 0.0f)) ? 0.0f : _5570) : 0u);
                    precise float _5598 = (-0.0f) - ((_5557 || _5520) ? 0.0f : _5582);
                    float _5599 = mad(_5597, _5534, _5598);
                    precise float _5600 = (-0.0f) - ((_5530 || _5520) ? 0.0f : _5529);
                    float _5601 = mad(_5498, _5490, _5600);
                    float _5602 = mad(_5591, _5591, 1.0f);
                    precise float _5605 = (-0.0f) - ((_5557 || _5515) ? 0.0f : _5556);
                    float _5606 = mad(_5597, _5596, _5605);
                    precise float _5607 = 1.0f / _5591;
                    precise float _5608 = _5599 * _5561;
                    bool _5610 = _5561 == 0.0f;
                    precise float _5613 = _5594 * _5495;
                    bool _5614 = _5594 == 0.0f;
                    precise float _5617 = (-0.0f) - ((_5557 || _5510) ? 0.0f : _5585);
                    float _5618 = mad(_5597, _5601, _5617);
                    precise float _5619 = _5606 * _5561;
                    precise float _5624 = _5618 * _5561;
                    precise float _5628 = _5594 * _5607;
                    float _5631 = (_5614 || (_5607 == 0.0f)) ? 0.0f : _5628;
                    float _5632 = rsqrt(_5602);
                    precise float _5633 = (-1.0f) + sqrt(_5602);
                    precise float _5634 = _5631 * _5633;
                    precise float _5640 = (-0.0f) - _5591;
                    float _5641 = mad(_5596, _5640, _5495);
                    float _5643 = asfloat((0.001000000047497451305389404296875f < abs(_5591)) ? asuint(((_5631 == 0.0f) || (_5633 == 0.0f)) ? 0.0f : _5634) : 0u);
                    precise float _5644 = (-0.0f) - ((_5614 || _5530) ? 0.0f : _5613);
                    precise float _5646 = (-0.0f) - mad(_5643, _5596, _5644);
                    precise float _5647 = (-0.0f) - (((_5606 == 0.0f) || _5610) ? 0.0f : _5619);
                    float _5650 = mad(_5534, _5640, _5498);
                    precise float _5651 = (-0.0f) - _5547;
                    float _5652 = mad(_5651, _5596, _5490);
                    float _5653 = asfloat((_4995 == 0u) ? _4609 : 1065353216u);
                    _5000 = asuint(mad(mad(_5646, _5632, _5647), _5653, asfloat(_4999)));
                    float _5656 = mad(_5591, _5495, mad(_5547, _5490, _5596));
                    precise float _5659 = _5650 * _5650;
                    float _5660 = mad(_5591, _5498, mad(_5547, _5477, _5534));
                    float _5661 = mad(_5591, _5499, mad(_5547, _5492, _5601));
                    precise float _5663 = _5660 * _5660;
                    float _5666 = rsqrt(mad(_5661, _5661, mad(_5656, _5656, _5663)));
                    precise float _5667 = _5666 * _5656;
                    bool _5668 = _5666 == 0.0f;
                    _5014 = asuint((_5668 || (_5656 == 0.0f)) ? 0.0f : _5667);
                    precise float _5672 = _5666 * _5660;
                    _5010 = asuint((_5668 || (_5660 == 0.0f)) ? 0.0f : _5672);
                    float _5676 = mad(_5601, _5640, _5499);
                    precise float _5677 = _5666 * _5661;
                    _5006 = asuint((_5668 || (_5661 == 0.0f)) ? 0.0f : _5677);
                    precise float _5681 = _5594 * _5499;
                    precise float _5685 = (-0.0f) - ((_5614 || _5514) ? 0.0f : _5681);
                    float _5687 = rsqrt(mad(_5676, _5676, mad(_5641, _5641, _5659)));
                    precise float _5688 = (-0.0f) - mad(_5643, _5601, _5685);
                    precise float _5689 = (-0.0f) - (((_5618 == 0.0f) || _5610) ? 0.0f : _5624);
                    _5002 = asuint(mad(mad(_5688, _5632, _5689), _5653, asfloat(_5001)));
                    precise float _5693 = _5687 * _5641;
                    bool _5694 = _5687 == 0.0f;
                    _5018 = asuint((_5694 || (_5641 == 0.0f)) ? 0.0f : _5693);
                    float _5698 = mad(_5534, _5651, _5477);
                    precise float _5699 = _5687 * _5650;
                    _5012 = asuint((_5694 || (_5650 == 0.0f)) ? 0.0f : _5699);
                    precise float _5703 = _5687 * _5676;
                    _5008 = asuint((_5694 || (_5676 == 0.0f)) ? 0.0f : _5703);
                    float _5707 = mad(_5601, _5651, _5492);
                    precise float _5708 = _5698 * _5698;
                    float _5711 = rsqrt(mad(_5707, _5707, mad(_5652, _5652, _5708)));
                    precise float _5712 = _5711 * _5652;
                    bool _5713 = _5711 == 0.0f;
                    _5022 = asuint((_5713 || (_5652 == 0.0f)) ? 0.0f : _5712);
                    precise float _5717 = _5594 * _5498;
                    precise float _5720 = _5711 * _5698;
                    _5020 = asuint((_5713 || (_5698 == 0.0f)) ? 0.0f : _5720);
                    precise float _5724 = _5711 * _5707;
                    _5016 = asuint((_5713 || (_5707 == 0.0f)) ? 0.0f : _5724);
                    precise float _5728 = (-0.0f) - ((_5614 || _5509) ? 0.0f : _5717);
                    precise float _5730 = (-0.0f) - mad(_5643, _5534, _5728);
                    precise float _5731 = (-0.0f) - (((_5599 == 0.0f) || _5610) ? 0.0f : _5608);
                    _4998 = asuint(mad(mad(_5730, _5632, _5731), _5653, asfloat(_4997)));
                    if (_4996 == _4880)
                    {
                        _19259 = false;
                        _18913 = true;
                        break;
                    }
                    else
                    {
                        uint _4994 = _4993 + 1u;
                        if (_4994 < 1048576u)
                        {
                            _4993 = _4994;
                            _4995 = _4996;
                            _4997 = _4998;
                            _4999 = _5000;
                            _5001 = _5002;
                            _5003 = _5004;
                            _5005 = _5006;
                            _5007 = _5008;
                            _5009 = _5010;
                            _5011 = _5012;
                            _5013 = _5014;
                            _5015 = _5016;
                            _5017 = _5018;
                            _5019 = _5020;
                            _5021 = _5022;
                            _5023 = _5024;
                            continue;
                        }
                        else
                        {
                            _19259 = true;
                            _18913 = false;
                            break;
                        }
                    }
                }
                uint _19188;
                uint _19189;
                uint _19190;
                uint _19191;
                uint _19192;
                uint _19193;
                uint _19194;
                uint _19195;
                uint _19196;
                uint _19197;
                uint _19198;
                uint _19199;
                uint _19200;
                uint _19201;
                uint _19202;
                uint _19203;
                uint _19204;
                uint _19205;
                uint _19206;
                uint _19207;
                uint _19208;
                uint _19209;
                uint _19210;
                uint _19211;
                uint _19212;
                bool _19266;
                if (_18913)
                {
                    _19188 = _4998;
                    _19189 = _5000;
                    _19190 = _5002;
                    _19191 = 260u;
                    _19192 = 261u;
                    _19193 = 262u;
                    _19194 = 263u;
                    _19195 = 268u;
                    _19196 = 269u;
                    _19197 = 270u;
                    _19198 = 271u;
                    _19199 = asuint(_4974);
                    _19200 = _4981;
                    _19201 = _4986;
                    _19202 = _4991;
                    _19203 = _5006;
                    _19204 = _5008;
                    _19205 = _5010;
                    _19206 = _5012;
                    _19207 = _5014;
                    _19208 = _5016;
                    _19209 = _5018;
                    _19210 = _5020;
                    _19211 = _5022;
                    _19212 = _5024;
                    _19266 = true;
                }
                else
                {
                    _19188 = _1797;
                    _19189 = _1797;
                    _19190 = _1797;
                    _19191 = _1797;
                    _19192 = _1797;
                    _19193 = _1797;
                    _19194 = _1797;
                    _19195 = _1797;
                    _19196 = _1797;
                    _19197 = _1797;
                    _19198 = _1797;
                    _19199 = _1797;
                    _19200 = _1797;
                    _19201 = _1797;
                    _19202 = _1797;
                    _19203 = _1797;
                    _19204 = _1797;
                    _19205 = _1797;
                    _19206 = _1797;
                    _19207 = _1797;
                    _19208 = _1797;
                    _19209 = _1797;
                    _19210 = _1797;
                    _19211 = _1797;
                    _19212 = _1797;
                    _19266 = false;
                }
                _5737 = _19188;
                _5738 = _19189;
                _5739 = _19190;
                _5740 = _19191;
                _5741 = _19192;
                _5742 = _19193;
                _5743 = _19194;
                _5744 = _19195;
                _5745 = _19196;
                _5746 = _19197;
                _5747 = _19198;
                _5748 = _19199;
                _5749 = _19200;
                _5750 = _19201;
                _5751 = _19202;
                _5752 = _19203;
                _5753 = _19204;
                _5754 = _19205;
                _5755 = _19206;
                _5756 = _19207;
                _5757 = _19208;
                _5758 = _19209;
                _5759 = _19210;
                _5760 = _19211;
                _5761 = _19212;
                _19260 = _19259;
                _18911 = _19266;
            }
            uint _19109;
            uint _19110;
            uint _19111;
            uint _19112;
            uint _19113;
            uint _19114;
            uint _19115;
            uint _19116;
            uint _19117;
            uint _19118;
            uint _19119;
            uint _19120;
            uint _19121;
            uint _19122;
            uint _19123;
            bool _19265;
            if (_18911)
            {
                float _5763 = asfloat(_5748);
                precise float _5766 = (-0.0f) - spvUnpackHalf2x16(_4718).x;
                float _5767 = mad(_5763, 1.0f, _5766);
                uint _5772 = (12616645u * (((_5761 + _1212) << 8u) >> 8u)) + 1013904223u;
                uint _5776 = (12616645u * ((_5772 << 8u) >> 8u)) + 1013904223u;
                uint _5780 = (12616645u * ((_5776 << 8u) >> 8u)) + _5772;
                uint _5784 = (12616645u * ((_5780 << 8u) >> 8u)) + _5776;
                uint _5788 = (_5784 >> 12u) ^ _5784;
                uint _5792 = (12616645u * ((_5788 << 8u) >> 8u)) + ((_5780 >> 12u) ^ _5780);
                uint _5797 = (12616645u * ((_5792 << 8u) >> 8u)) + _5788;
                uint _5798 = (_5792 >> 12u) ^ _5792;
                float2 _5801 = spvUnpackHalf2x16((_4679 >> 16u) & 65535u);
                float _5802 = _5801.x;
                uint _5803 = asuint(_5802);
                uint _5807 = (12616645u * ((_5798 << 8u) >> 8u)) + 1013904223u;
                uint _5811 = (12616645u * ((_5807 << 8u) >> 8u)) + 1013904223u;
                uint _5815 = (12616645u * ((_5811 << 8u) >> 8u)) + _5807;
                uint _5819 = (12616645u * ((_5815 << 8u) >> 8u)) + _5811;
                uint _5823 = (_5819 >> 12u) ^ _5819;
                uint _5832 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 1760u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _5834 = (_5832 >> 31u) != 0u;
                uint _5837 = min((_5834 ? 606783u : _5832), 999999u);
                uint _5847 = _5834 ? (_5832 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_5832, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _5848 = 1544u + _5847;
                float _5855 = asfloat(heap_ByteAddressBuffer(_5837).Load<uint>((min(((_5848 < _5847) ? 1544u : _5848), 2147483584u) >> 2u) * 4 + 0));
                uint _5859 = (12616645u * ((_5823 << 8u) >> 8u)) + ((_5815 >> 12u) ^ _5815);
                uint _5863 = (12616645u * ((_5859 << 8u) >> 8u)) + _5823;
                float _5874 = mad(1.1920928955078125e-07f, float((16777215u & _5859) ^ (_5859 >> 12u)), -1.0f);
                uint _5875 = asuint(_5874);
                float _5877 = mad(1.1920928955078125e-07f, float((16777215u & _5863) ^ (_5863 >> 12u)), -1.0f);
                float _5885 = mad(spvUnpackHalf2x16(_4728).x, 0.00999999977648258209228515625f, 0.0f);
                precise float _5887 = _5877 * _5877;
                precise float _5888 = 1.0f / mad(spvUnpackHalf2x16(_4718 >> 16u).x, 1.0f, _5766);
                float _5892 = mad(spvUnpackHalf2x16(_4728 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                precise float _5893 = _5855 * 0.15915493667125701904296875f;
                float _5895 = _5893;
                float _5897 = rsqrt(mad(_5874, _5874, _5887));
                precise float _5899 = _5877 * _5897;
                bool _5901 = _5897 == 0.0f;
                float _5903 = ((_5877 == 0.0f) || _5901) ? 0.0f : _5899;
                precise float _5904 = _5874 * _5897;
                float _5907 = ((_5874 == 0.0f) || _5901) ? 0.0f : _5904;
                precise float _5908 = _5767 * _5888;
                float _5913 = clamp(((_5767 == 0.0f) || (_5888 == 0.0f)) ? 0.0f : _5908, 0.0f, 1.0f);
                uint _5914 = 0u;
                uint _5916 = _5875;
                uint _5915;
                uint _5917;
                uint64_t _5929;
                uint64_t _5938;
                uint _5950;
                uint _5953;
                bool _5963;
                for (;;)
                {
                    uint _5918 = WaveReadLaneFirst(_5740);
                    uint _5919 = WaveReadLaneFirst(_5741);
                    uint _5920 = WaveReadLaneFirst(_5742);
                    uint _5921 = WaveReadLaneFirst(_5743);
                    _5929 = uint64_t(_5740) | (uint64_t(_5741) << 32ull);
                    bool _5930 = (uint64_t(_5918) | (uint64_t(_5919) << 32ull)) == _5929;
                    _5938 = uint64_t(_5742) | (uint64_t(_5743) << 32ull);
                    bool _5939 = (uint64_t(_5920) | (uint64_t(_5921) << 32ull)) == _5938;
                    _5950 = min(asuint(asfloat(table_lists.Load<uint>((min((((_148 + 288u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                    _5953 = min(65u, 2047u);
                    _5917 = (_5939 && _5930) ? asuint(heap_Texture1D_float4(_5950).SampleLevel(heap_sampler(_5953), _5913, 0.0f).x) : _5916;
                    _5915 = _5914 + 1u;
                    _5963 = (_5939 ? (!_5930) : true) && (_5915 < 1048576u);
                    if (_5963)
                    {
                        _5914 = _5915;
                        _5916 = _5917;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                precise float _5964 = float(16777215u & _5798) + _4840;
                precise float _5965 = float((16777215u & _5797) ^ (_5797 >> 12u)) + _4854;
                uint _5966 = asuint(_5965);
                float _5970 = asfloat(_2098);
                float _5971 = mad(spvUnpackHalf2x16(_4708 >> 16u).x, _5970, 0.0f);
                precise float _5972 = _5885 * _5895;
                bool _5974 = _5895 == 0.0f;
                float _5976 = _5972;
                precise float _5977 = _5892 * _5895;
                float _5980 = _5977;
                uint _5981 = asuint(_5980);
                precise float _5982 = 5.9604644775390625e-08f * _5964;
                float _5984 = _5982;
                precise float _5985 = 5.9604644775390625e-08f * _5965;
                float _5987 = _5985;
                float _5988 = asfloat(_5917);
                precise float _5989 = _5971 * _5988;
                float _5993 = ((_5971 == 0.0f) || (_5988 == 0.0f)) ? 0.0f : _5989;
                float _5994 = mad(_5976, _5907, _5984);
                uint _5995 = asuint(_5994);
                float _5996 = mad(_5976, _5903, _5987);
                uint _5997 = asuint(_5996);
                float _5998 = mad(_5980, _5907, _5984);
                float _5999 = mad(_5980, _5903, _5987);
                uint _6000 = 0u;
                uint _6002 = _5981;
                uint _6004 = _5966;
                uint _6001;
                uint _6003;
                uint _6005;
                uint64_t _6017;
                uint64_t _6026;
                uint _6038;
                uint _6041;
                bool _6054;
                for (;;)
                {
                    uint _6006 = WaveReadLaneFirst(_5744);
                    uint _6007 = WaveReadLaneFirst(_5745);
                    uint _6008 = WaveReadLaneFirst(_5746);
                    uint _6009 = WaveReadLaneFirst(_5747);
                    _6017 = uint64_t(_5744) | (uint64_t(_5745) << 32ull);
                    bool _6018 = (uint64_t(_6006) | (uint64_t(_6007) << 32ull)) == _6017;
                    _6026 = uint64_t(_5746) | (uint64_t(_5747) << 32ull);
                    bool _6027 = (uint64_t(_6008) | (uint64_t(_6009) << 32ull)) == _6026;
                    bool _6028 = _6027 && _6018;
                    _6038 = min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3840u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                    _6041 = min(67u, 2047u);
                    float4 _6045 = heap_Texture2D_float4(_6038).SampleLevel(heap_sampler(_6041), float2(_5994, _5996), 0.0f);
                    _6003 = _6028 ? asuint(_6045.x) : _6002;
                    _6005 = _6028 ? asuint(_6045.y) : _6004;
                    _6001 = _6000 + 1u;
                    _6054 = (_6027 ? (!_6018) : true) && (_6001 < 1048576u);
                    if (_6054)
                    {
                        _6000 = _6001;
                        _6002 = _6003;
                        _6004 = _6005;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                float _6055 = asfloat(_6003);
                float _6057 = asfloat(_6005);
                uint _6059 = 0u;
                uint _6061 = _5995;
                uint _6063 = _5997;
                uint _6060;
                uint _6062;
                uint _6064;
                bool _6090;
                for (;;)
                {
                    uint _6065 = WaveReadLaneFirst(_5744);
                    uint _6066 = WaveReadLaneFirst(_5745);
                    uint _6067 = WaveReadLaneFirst(_5746);
                    uint _6068 = WaveReadLaneFirst(_5747);
                    bool _6073 = (uint64_t(_6065) | (uint64_t(_6066) << 32ull)) == _6017;
                    bool _6078 = (uint64_t(_6067) | (uint64_t(_6068) << 32ull)) == _6026;
                    bool _6079 = _6078 && _6073;
                    float4 _6081 = heap_Texture2D_float4(_6038).SampleLevel(heap_sampler(_6041), float2(_5998, _5999), 0.0f);
                    _6062 = _6079 ? asuint(_6081.x) : _6061;
                    _6064 = _6079 ? asuint(_6081.y) : _6063;
                    _6060 = _6059 + 1u;
                    _6090 = (_6078 ? (!_6073) : true) && (_6060 < 1048576u);
                    if (_6090)
                    {
                        _6059 = _6060;
                        _6061 = _6062;
                        _6063 = _6064;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                precise float _6092 = asfloat(_6062) - _6055;
                precise float _6093 = _6092 * 2.0f;
                precise float _6095 = asfloat(_6064) - _6057;
                precise float _6096 = _6095 * 2.0f;
                float _6097 = asfloat(_5757);
                precise float _6098 = _6097 * _4765;
                bool _6099 = _6097 == 0.0f;
                bool _6100 = _4765 == 0.0f;
                bool _6103 = 9.9999997473787516355514526367188e-05f < _5763;
                float _6105 = mad(_6093, _5993, mad(_6055, 2.0f, -1.0f));
                float _6106 = asfloat(_5760);
                precise float _6107 = _6106 * _4765;
                bool _6108 = _6106 == 0.0f;
                float _6111 = mad(_6096, _5993, mad(_6057, 2.0f, -1.0f));
                uint _6112 = asuint(_6111);
                float _6113 = asfloat(_5759);
                precise float _6114 = _6113 * _4765;
                bool _6115 = _6113 == 0.0f;
                float _6118 = asfloat(_5753);
                uint _6120 = 28u & (_4679 >> 6u);
                float _6121 = asfloat(_5758);
                precise float _6123 = _5993 * _4748;
                float _6127 = ((_5993 == 0.0f) || (_4748 == 0.0f)) ? 0.0f : _6123;
                float _6128 = asfloat(_5755);
                float _6130 = asfloat(_5752);
                float _6131 = mad(_4767, _6130, mad(_4766, _6118, (_6099 || _6100) ? 0.0f : _6098));
                float _6132 = asfloat(_5756);
                float _6133 = mad(_4767, _6132, mad(_4766, _6121, (_6108 || _6100) ? 0.0f : _6107));
                float _6135 = asfloat(_5754);
                float _6136 = mad(_4767, _6135, mad(_4766, _6128, (_6115 || _6100) ? 0.0f : _6114));
                precise float _6137 = _6106 * _4696;
                bool _6138 = _4696 == 0.0f;
                float _6142 = mad(_4698, _6132, mad(_4697, _6121, (_6108 || _6138) ? 0.0f : _6137));
                precise float _6143 = _6113 * _4696;
                float _6147 = mad(_4698, _6135, mad(_4697, _6128, (_6115 || _6138) ? 0.0f : _6143));
                uint _6148 = asuint(_6147);
                precise float _6149 = _6097 * _4696;
                precise float _6152 = _6147 * _6131;
                bool _6153 = _6147 == 0.0f;
                bool _6154 = _6131 == 0.0f;
                float _6159 = mad(_4698, _6130, mad(_4697, _6118, (_6099 || _6138) ? 0.0f : _6149));
                uint _6160 = asuint(_6159);
                precise float _6162 = (-0.0f) - ((_6153 || _6154) ? 0.0f : _6152);
                float _6163 = mad(_6159, _6136, _6162);
                precise float _6164 = _6159 * _6133;
                bool _6165 = _6159 == 0.0f;
                bool _6166 = _6133 == 0.0f;
                precise float _6169 = (-0.0f) - ((_6165 || _6166) ? 0.0f : _6164);
                float _6170 = mad(_6142, _6131, _6169);
                uint _6171 = asuint(_6170);
                precise float _6172 = _6142 * _6136;
                bool _6173 = _6142 == 0.0f;
                bool _6174 = _6136 == 0.0f;
                precise float _6177 = (-0.0f) - ((_6173 || _6174) ? 0.0f : _6172);
                float _6178 = mad(_6147, _6133, _6177);
                uint _6179 = asuint(_6178);
                float2 _6183 = spvUnpackHalf2x16(_4738);
                float _6184 = _6183.x;
                precise float _6185 = (-0.0f) - _6184;
                float _6187 = mad(_5993, mad(spvUnpackHalf2x16(_4738 >> 16u).x, 1.0f, _6185), _6184);
                precise float _6189 = _6105 * _6187;
                bool _6191 = _6187 == 0.0f;
                precise float _6194 = _6111 * _6187;
                float _6198 = asfloat(_6103 ? _5750 : 0u);
                precise float _6199 = _6136 * _6198;
                bool _6200 = _6198 == 0.0f;
                precise float _6203 = _6147 * _6198;
                float _6206 = asfloat(_6103 ? _5751 : 0u);
                float _6209 = asfloat(_6103 ? _5749 : 0u);
                float _6212 = mad(mad(_6131, _6209, mad(_6133, _6206, (_6174 || _6200) ? 0.0f : _6199)), _6127, ((_6105 == 0.0f) || _6191) ? 0.0f : _6189);
                float _6214 = mad(mad(_6159, _6209, mad(_6142, _6206, (_6153 || _6200) ? 0.0f : _6203)), _6127, ((_6111 == 0.0f) || _6191) ? 0.0f : _6194);
                uint _6218 = ((_6120 + 31152u) - 31152u) >> 2u;
                uint _6225 = ((_6120 + 31184u) - 31152u) >> 2u;
                uint _6231 = ((_6120 + 31216u) - 31152u) >> 2u;
                uint _6237 = ((_6120 + 31248u) - 31152u) >> 2u;
                precise float _6242 = _4897 * _4897;
                precise float _6243 = _6242 * _6242;
                float _6244 = asfloat(_106[(_6218 > 67u) ? 67u : _6218]);
                precise float _6245 = _6242 * _6244;
                float _6251 = mad(asfloat(_106[(_6225 > 67u) ? 67u : _6225]), _6243, _6245);
                float _6254 = mad(_6242, asfloat(_106[(_6237 > 67u) ? 67u : _6237]), asfloat(_106[(_6231 > 67u) ? 67u : _6231]));
                precise float _6262 = _6251 * _6212;
                bool _6263 = _6251 == 0.0f;
                bool _6264 = _6212 == 0.0f;
                float _6266 = (_6263 || _6264) ? 0.0f : _6262;
                precise float _6267 = _6251 * _6214;
                bool _6268 = _6214 == 0.0f;
                float _6270 = (_6263 || _6268) ? 0.0f : _6267;
                precise float _6271 = _6254 * _4897;
                float _6275 = _6271;
                precise float _6276 = 1.0f / ((((953267991u | _5803) & 2147483647u) == 0u) ? asfloat(953267991u & _5803) : max(9.9999997473787516355514526367188e-05f, _5802));
                precise float _6277 = _6275 * _6276;
                float _6281 = ((_6275 == 0.0f) || (_6276 == 0.0f)) ? 0.0f : _6277;
                precise float _6282 = _6281 * _6212;
                bool _6283 = _6281 == 0.0f;
                float _6285 = (_6283 || _6264) ? 0.0f : _6282;
                precise float _6286 = _6281 * _6214;
                float _6288 = (_6283 || _6268) ? 0.0f : _6286;
                float _6289 = mad(_6285, _6285, 1.0f);
                float _6290 = mad(_6288, _6288, 1.0f);
                precise float _6291 = 1.0f / _6285;
                precise float _6296 = 1.0f / _6288;
                float _6297 = rsqrt(_6289);
                precise float _6298 = _6266 * _6291;
                bool _6299 = _6266 == 0.0f;
                float _6302 = (_6299 || (_6291 == 0.0f)) ? 0.0f : _6298;
                precise float _6304 = _6270 * _6296;
                bool _6305 = _6270 == 0.0f;
                float _6308 = (_6305 || (_6296 == 0.0f)) ? 0.0f : _6304;
                float _6309 = rsqrt(_6290);
                precise float _6311 = (-1.0f) + sqrt(_6289);
                precise float _6312 = _6302 * _6311;
                precise float _6318 = _6270 * _6147;
                precise float _6321 = (-1.0f) + sqrt(_6290);
                precise float _6323 = _6266 * _6133;
                precise float _6326 = _6308 * _6321;
                float _6332 = asfloat((0.001000000047497451305389404296875f < abs(_6285)) ? asuint(((_6302 == 0.0f) || (_6311 == 0.0f)) ? 0.0f : _6312) : 0u);
                precise float _6333 = (-0.0f) - ((_6299 || _6166) ? 0.0f : _6323);
                float _6334 = mad(_6332, _6163, _6333);
                precise float _6336 = _6266 * _6136;
                precise float _6339 = _6266 * _6131;
                float _6342 = asfloat((0.001000000047497451305389404296875f < abs(_6288)) ? asuint(((_6308 == 0.0f) || (_6321 == 0.0f)) ? 0.0f : _6326) : 0u);
                precise float _6343 = (-0.0f) - ((_6305 || _6153) ? 0.0f : _6318);
                precise float _6345 = (-0.0f) - ((_6299 || _6174) ? 0.0f : _6336);
                float _6346 = mad(_6332, _6170, _6345);
                precise float _6347 = (-0.0f) - ((_6299 || _6154) ? 0.0f : _6339);
                float _6348 = mad(_6332, _6178, _6347);
                precise float _6349 = _6334 * _6297;
                bool _6351 = _6297 == 0.0f;
                precise float _6354 = _6346 * _6297;
                precise float _6358 = _6270 * _6142;
                precise float _6361 = _6270 * _6159;
                precise float _6364 = _6348 * _6297;
                float _6367 = ((_6348 == 0.0f) || _6351) ? 0.0f : _6364;
                precise float _6369 = (-0.0f) - ((_6305 || _6173) ? 0.0f : _6358);
                precise float _6371 = (-0.0f) - ((_6305 || _6165) ? 0.0f : _6361);
                precise float _6373 = (-0.0f) - mad(_6342, _6170, _6343);
                precise float _6374 = (-0.0f) - (((_6346 == 0.0f) || _6351) ? 0.0f : _6354);
                precise float _6376 = (-0.0f) - mad(_6342, _6163, _6369);
                precise float _6377 = (-0.0f) - (((_6334 == 0.0f) || _6351) ? 0.0f : _6349);
                precise float _6379 = (-0.0f) - mad(_6342, _6178, _6371);
                precise float _6380 = (-0.0f) - _6367;
                float _6381 = mad(_6379, _6309, _6380);
                float _6383 = asfloat(_4881 ? _4609 : 1065353216u);
                float _6385 = mad(mad(_6373, _6309, _6374), _6383, asfloat(_5737));
                float _6388 = mad(mad(_6376, _6309, _6377), _6383, asfloat(_5738));
                float _6391 = mad(_6381, _6383, asfloat(_5739));
                uint _9434;
                uint _9435;
                uint _9436;
                uint _9437;
                uint _9438;
                uint _9439;
                uint _9440;
                uint _9441;
                uint _9442;
                uint _9443;
                uint _9444;
                uint _9445;
                uint _9446;
                uint _9447;
                uint _9448;
                uint _9449;
                if (1.0f > _5970)
                {
                    precise float _6397 = mad(_2212, _1485, _1587) - _1903;
                    precise float _6398 = mad(_2212, _1484, _1588) - _1902;
                    precise float _6399 = mad(_2212, _1486, _1591) - _1904;
                    uint _6812;
                    uint _6813;
                    uint _6814;
                    uint _6815;
                    uint _6816;
                    if (_2220)
                    {
                        _6812 = 0u;
                        _6813 = 0u;
                        _6814 = 0u;
                        _6815 = 0u;
                        _6816 = 0u;
                    }
                    else
                    {
                        uint _6794;
                        uint _6795;
                        uint _6796;
                        uint _6797;
                        uint _6798;
                        bool _18915;
                        uint _19151;
                        uint _19156;
                        uint _19161;
                        uint _19166;
                        uint _19171;
                        if (_2206)
                        {
                            uint _6639 = 488u + _2171;
                            uint _6647 = 492u + _2171;
                            uint _6655 = 496u + _2171;
                            uint _6663 = 524u + _2171;
                            float _6670 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6663 < _2171) ? 524u : _6663), 2147483584u) >> 2u) * 4 + 0));
                            uint _6671 = 528u + _2171;
                            float _6678 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6671 < _2171) ? 528u : _6671), 2147483584u) >> 2u) * 4 + 0));
                            uint _6679 = 532u + _2171;
                            float _6686 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6679 < _2171) ? 532u : _6679), 2147483584u) >> 2u) * 4 + 0));
                            uint _6687 = 540u + _2171;
                            float _6694 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6687 < _2171) ? 540u : _6687), 2147483584u) >> 2u) * 4 + 0));
                            precise float _6695 = _6398 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6639 < _2171) ? 488u : _6639), 2147483584u) >> 2u) * 4 + 0));
                            precise float _6696 = _6397 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6647 < _2171) ? 492u : _6647), 2147483584u) >> 2u) * 4 + 0));
                            precise float _6697 = _6399 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6655 < _2171) ? 496u : _6655), 2147483584u) >> 2u) * 4 + 0));
                            precise float _6698 = _6670 * _6695;
                            float _6702 = _6698;
                            precise float _6703 = _6678 * _6696;
                            float _6707 = _6703;
                            precise float _6708 = _6686 * _6697;
                            float _6712 = _6708;
                            precise float _6713 = _6694 * _6702;
                            bool _6714 = _6694 == 0.0f;
                            precise float _6718 = _6694 * _6707;
                            float _6722 = mad(_6707, _6694, -0.5f);
                            float _6724 = mad(_6702, _6694, -0.5f);
                            precise float _6726 = _6694 * _6712;
                            float _6730 = mad(_6712, _6694, -0.5f);
                            uint _6736 = 2147483647u & asuint(_6724);
                            uint _6739 = 2147483647u & asuint(_6722);
                            uint _6740 = 2147483647u & asuint(_6730);
                            uint _19150;
                            uint _19155;
                            uint _19160;
                            uint _19165;
                            uint _19170;
                            uint _19175;
                            uint _19178;
                            uint _19181;
                            uint _19184;
                            uint _19187;
                            bool _19269;
                            if ((abs(_6730) <= 0.5f) ? ((abs(_6724) <= 0.5f) ? (!(abs(_6722) <= 0.5f)) : true) : true)
                            {
                                _19150 = 0u;
                                _19155 = 0u;
                                _19160 = 0u;
                                _19165 = 0u;
                                _19170 = 0u;
                                _19175 = _1797;
                                _19178 = _1797;
                                _19181 = _1797;
                                _19184 = _1797;
                                _19187 = _1797;
                                _19269 = false;
                            }
                            else
                            {
                                float _6753 = (((_6736 | _6739) & 2147483647u) == 0u) ? asfloat(_6736 & _6739) : max(asfloat(_6736), asfloat(_6739));
                                uint _6755 = asuint(_6753);
                                precise float _6762 = (-0.5f) + ((((_6755 | _6740) & 2147483647u) == 0u) ? asfloat(_6755 & _6740) : max(_6753, asfloat(_6740)));
                                precise float _6763 = (-10.0f) * _6762;
                                float4 _6784 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5888u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_6713, _6718, _6726), 0.0f);
                                _19150 = _1797;
                                _19155 = _1797;
                                _19160 = _1797;
                                _19165 = _1797;
                                _19170 = _1797;
                                _19175 = asuint(_6784.x);
                                _19178 = asuint(_6784.y);
                                _19181 = asuint(_6784.z);
                                _19184 = asuint(_6784.w);
                                _19187 = asuint(clamp(_6763, 0.0f, 1.0f));
                                _19269 = true;
                            }
                            _19151 = _19150;
                            _19156 = _19155;
                            _19161 = _19160;
                            _19166 = _19165;
                            _19171 = _19170;
                            _6794 = _19175;
                            _6795 = _19178;
                            _6796 = _19181;
                            _6797 = _19184;
                            _6798 = _19187;
                            _18915 = _19269;
                        }
                        else
                        {
                            uint _6400 = 296u + _2171;
                            uint _6408 = 300u + _2171;
                            uint _6416 = 304u + _2171;
                            uint _6424 = 332u + _2171;
                            float _6431 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6424 < _2171) ? 332u : _6424), 2147483584u) >> 2u) * 4 + 0));
                            uint _6432 = 336u + _2171;
                            float _6439 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6432 < _2171) ? 336u : _6432), 2147483584u) >> 2u) * 4 + 0));
                            uint _6440 = 340u + _2171;
                            float _6447 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6440 < _2171) ? 340u : _6440), 2147483584u) >> 2u) * 4 + 0));
                            uint _6448 = 348u + _2171;
                            float _6455 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6448 < _2171) ? 348u : _6448), 2147483584u) >> 2u) * 4 + 0));
                            precise float _6456 = _6398 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6400 < _2171) ? 296u : _6400), 2147483584u) >> 2u) * 4 + 0));
                            precise float _6457 = _6397 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6408 < _2171) ? 300u : _6408), 2147483584u) >> 2u) * 4 + 0));
                            precise float _6458 = _6399 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6416 < _2171) ? 304u : _6416), 2147483584u) >> 2u) * 4 + 0));
                            precise float _6459 = _6431 * _6456;
                            float _6463 = _6459;
                            precise float _6464 = _6439 * _6457;
                            float _6468 = _6464;
                            precise float _6469 = _6447 * _6458;
                            float _6473 = _6469;
                            precise float _6474 = _6455 * _6463;
                            bool _6475 = _6455 == 0.0f;
                            float _6478 = _6474;
                            precise float _6479 = _6455 * _6468;
                            float _6482 = _6479;
                            float _6483 = mad(_6468, _6455, -0.5f);
                            float _6485 = mad(_6463, _6455, -0.5f);
                            precise float _6487 = _6455 * _6473;
                            float _6490 = _6487;
                            float _6491 = mad(_6473, _6455, -0.5f);
                            uint _6497 = 2147483647u & asuint(_6485);
                            uint _6500 = 2147483647u & asuint(_6483);
                            uint _6501 = 2147483647u & asuint(_6491);
                            uint _19149;
                            uint _19154;
                            uint _19159;
                            uint _19164;
                            uint _19169;
                            uint _19174;
                            uint _19177;
                            uint _19180;
                            uint _19183;
                            uint _19186;
                            bool _19268;
                            if ((abs(_6491) <= 0.5f) ? ((abs(_6485) <= 0.5f) ? (!(abs(_6483) <= 0.5f)) : true) : true)
                            {
                                _19149 = 0u;
                                _19154 = 0u;
                                _19159 = 0u;
                                _19164 = 0u;
                                _19169 = 0u;
                                _19174 = _1797;
                                _19177 = _1797;
                                _19180 = _1797;
                                _19183 = _1797;
                                _19186 = _1797;
                                _19268 = false;
                            }
                            else
                            {
                                float _6514 = (((_6497 | _6500) & 2147483647u) == 0u) ? asfloat(_6497 & _6500) : max(asfloat(_6497), asfloat(_6500));
                                uint _6516 = asuint(_6514);
                                precise float _6523 = (-0.5f) + ((((_6516 | _6501) & 2147483647u) == 0u) ? asfloat(_6516 & _6501) : max(_6514, asfloat(_6501)));
                                precise float _6524 = (-5.0f) * _6523;
                                uint _6528 = asuint(clamp(_6524, 0.0f, 1.0f));
                                uint _19148;
                                uint _19153;
                                uint _19158;
                                uint _19163;
                                uint _19168;
                                uint _19173;
                                uint _19176;
                                uint _19179;
                                uint _19182;
                                uint _19185;
                                bool _19267;
                                if (_2216 ? (!_2215) : true)
                                {
                                    float4 _6631 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_6478, _6482, _6490), 0.0f);
                                    _19148 = asuint(_6631.x);
                                    _19153 = asuint(_6631.y);
                                    _19158 = asuint(_6631.z);
                                    _19163 = 0u;
                                    _19168 = _6528;
                                    _19173 = _1797;
                                    _19176 = _1797;
                                    _19179 = _1797;
                                    _19182 = _1797;
                                    _19185 = _1797;
                                    _19267 = false;
                                }
                                else
                                {
                                    uint _6543 = min(64u, 2047u);
                                    float4 _6547 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_6543), float3(_6478, _6482, _6490), 0.0f);
                                    float _6549 = _6547.x;
                                    float _6551 = _6547.y;
                                    float _6553 = _6547.z;
                                    uint _6571 = 96u + _2171;
                                    uint _6579 = 372u + _2171;
                                    precise float _6587 = 2.0f - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6571 < _2171) ? 96u : _6571), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _6588 = 1.0f / asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6579 < _2171) ? 372u : _6579), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _6589 = _6551 * _6551;
                                    precise float _6593 = 1.0f - heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3456u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_6543), float3(_6478, _6482, _6490), 0.0f).x;
                                    precise float _6594 = (-0.0f) - sqrt(mad(_6553, _6553, mad(_6549, _6549, _6589)));
                                    float _6595 = mad(_6594, _6588, _6587);
                                    float _6597 = log2(_6593);
                                    float _6598 = min(_6595, 0.001000000047497451305389404296875f);
                                    precise float _6606 = 1.0f / (((asuint(_6595) & 2147483647u) > 2139095040u) ? min(_6598, 1.0f) : max(_6598, min(max(_6595, 0.001000000047497451305389404296875f), 1.0f)));
                                    precise float _6607 = _6597 * _6606;
                                    precise float _6613 = 1.0f - exp2(((_6597 == 0.0f) || (_6606 == 0.0f)) ? 0.0f : _6607);
                                    _19148 = _1797;
                                    _19153 = _1797;
                                    _19158 = _1797;
                                    _19163 = _1797;
                                    _19168 = _1797;
                                    _19173 = asuint(_6549);
                                    _19176 = asuint(_6551);
                                    _19179 = asuint(_6553);
                                    _19182 = asuint(_6613);
                                    _19185 = _6528;
                                    _19267 = true;
                                }
                                _19149 = _19148;
                                _19154 = _19153;
                                _19159 = _19158;
                                _19164 = _19163;
                                _19169 = _19168;
                                _19174 = _19173;
                                _19177 = _19176;
                                _19180 = _19179;
                                _19183 = _19182;
                                _19186 = _19185;
                                _19268 = _19267;
                            }
                            _19151 = _19149;
                            _19156 = _19154;
                            _19161 = _19159;
                            _19166 = _19164;
                            _19171 = _19169;
                            _6794 = _19174;
                            _6795 = _19177;
                            _6796 = _19180;
                            _6797 = _19183;
                            _6798 = _19186;
                            _18915 = _19268;
                        }
                        uint _19152;
                        uint _19157;
                        uint _19162;
                        uint _19167;
                        uint _19172;
                        if (_18915)
                        {
                            float _6799 = asfloat(_6797);
                            precise float _6800 = _6799 * _2197;
                            _19152 = _6794;
                            _19157 = _6795;
                            _19162 = _6796;
                            _19167 = asuint(clamp(((_6799 == 0.0f) || (_2197 == 0.0f)) ? 0.0f : _6800, 0.0f, 1.0f));
                            _19172 = _6798;
                        }
                        else
                        {
                            _19152 = _19151;
                            _19157 = _19156;
                            _19162 = _19161;
                            _19167 = _19166;
                            _19172 = _19171;
                        }
                        _6812 = _19152;
                        _6813 = _19157;
                        _6814 = _19162;
                        _6815 = _19167;
                        _6816 = _19172;
                    }
                    float _6817 = asfloat(_6815);
                    uint _6967;
                    uint _6968;
                    uint _6969;
                    uint _6970;
                    if ((0.0f < _6817) ? false : _2670)
                    {
                        _6967 = _6812;
                        _6968 = _6813;
                        _6969 = _6814;
                        _6970 = _6816;
                    }
                    else
                    {
                        uint _6820 = 292u + _2171;
                        float _6827 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6820 < _2171) ? 292u : _6820), 2147483584u) >> 2u) * 4 + 0));
                        uint _6828 = 584u + _2171;
                        uint _6836 = 588u + _2171;
                        uint _6844 = 592u + _2171;
                        uint _6852 = 620u + _2171;
                        float _6859 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6852 < _2171) ? 620u : _6852), 2147483584u) >> 2u) * 4 + 0));
                        uint _6860 = 624u + _2171;
                        float _6867 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6860 < _2171) ? 624u : _6860), 2147483584u) >> 2u) * 4 + 0));
                        uint _6868 = 628u + _2171;
                        float _6875 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6868 < _2171) ? 628u : _6868), 2147483584u) >> 2u) * 4 + 0));
                        uint _6876 = 636u + _2171;
                        float _6883 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6876 < _2171) ? 636u : _6876), 2147483584u) >> 2u) * 4 + 0));
                        precise float _6884 = _6398 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6828 < _2171) ? 584u : _6828), 2147483584u) >> 2u) * 4 + 0));
                        precise float _6885 = _6399 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6844 < _2171) ? 592u : _6844), 2147483584u) >> 2u) * 4 + 0));
                        precise float _6886 = _6397 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6836 < _2171) ? 588u : _6836), 2147483584u) >> 2u) * 4 + 0));
                        precise float _6887 = _6859 * _6884;
                        float _6891 = _6887;
                        precise float _6892 = _6875 * _6885;
                        float _6896 = _6892;
                        precise float _6897 = _6867 * _6886;
                        float _6901 = _6897;
                        precise float _6902 = _6883 * _6891;
                        bool _6903 = _6883 == 0.0f;
                        precise float _6907 = _6883 * _6896;
                        precise float _6911 = _6883 * _6901;
                        float4 _6931 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5312u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_6902, _6911, _6907), 0.0f);
                        float _6933 = _6931.x;
                        float _6934 = _6931.y;
                        float _6935 = _6931.z;
                        precise float _6936 = _6827 * _6935;
                        bool _6937 = _6827 == 0.0f;
                        float _6940 = _6936;
                        precise float _6942 = _6827 * _6934;
                        float _6945 = _6942;
                        precise float _6947 = _6827 * _6933;
                        float _6950 = _6947;
                        uint _19144;
                        uint _19145;
                        uint _19146;
                        if (_2220)
                        {
                            _19144 = asuint(_6950);
                            _19145 = asuint(_6945);
                            _19146 = asuint(_6940);
                        }
                        else
                        {
                            float _6952 = asfloat(_6814);
                            precise float _6953 = _6940 - _6952;
                            float _6954 = asfloat(_6813);
                            precise float _6955 = _6945 - _6954;
                            float _6956 = asfloat(_6812);
                            precise float _6957 = _6950 - _6956;
                            _19144 = asuint(mad(_6957, _6817, _6956));
                            _19145 = asuint(mad(_6955, _6817, _6954));
                            _19146 = asuint(mad(_6953, _6817, _6952));
                        }
                        _6967 = _19144;
                        _6968 = _19145;
                        _6969 = _19146;
                        _6970 = 1065353216u;
                    }
                    float _6971 = asfloat(_6970);
                    uint _7226;
                    uint _7227;
                    uint _7228;
                    uint _7229;
                    if ((1.0f > _6971) ? _2835 : true)
                    {
                        _7226 = _6967;
                        _7227 = _6968;
                        _7228 = _6969;
                        _7229 = _6970;
                    }
                    else
                    {
                        uint _6974 = 392u + _2171;
                        uint _6982 = 396u + _2171;
                        uint _6990 = 400u + _2171;
                        uint _6998 = 444u + _2171;
                        float _7005 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6998 < _2171) ? 444u : _6998), 2147483584u) >> 2u) * 4 + 0));
                        uint _7006 = 428u + _2171;
                        float _7013 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7006 < _2171) ? 428u : _7006), 2147483584u) >> 2u) * 4 + 0));
                        uint _7014 = 432u + _2171;
                        float _7021 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7014 < _2171) ? 432u : _7014), 2147483584u) >> 2u) * 4 + 0));
                        uint _7022 = 436u + _2171;
                        float _7029 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7022 < _2171) ? 436u : _7022), 2147483584u) >> 2u) * 4 + 0));
                        precise float _7030 = _6398 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6974 < _2171) ? 392u : _6974), 2147483584u) >> 2u) * 4 + 0));
                        precise float _7031 = _6397 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6982 < _2171) ? 396u : _6982), 2147483584u) >> 2u) * 4 + 0));
                        precise float _7032 = _6399 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_6990 < _2171) ? 400u : _6990), 2147483584u) >> 2u) * 4 + 0));
                        precise float _7033 = _7005 * _7030;
                        bool _7034 = _7005 == 0.0f;
                        float _7037 = _7033;
                        precise float _7038 = _7005 * _7031;
                        float _7041 = _7038;
                        precise float _7042 = _7005 * _7032;
                        float _7045 = _7042;
                        precise float _7046 = _7013 * _7037;
                        float _7051 = mad(_7037, _7013, -0.5f);
                        float _7053 = mad(_7041, _7021, -0.5f);
                        float _7055 = mad(_7045, _7029, -0.5f);
                        precise float _7057 = _7021 * _7041;
                        precise float _7062 = _7029 * _7045;
                        uint _7073 = 2147483647u & asuint(_7051);
                        uint _7074 = 2147483647u & asuint(_7053);
                        uint _7075 = 2147483647u & asuint(_7055);
                        uint _19140;
                        uint _19141;
                        uint _19142;
                        uint _19143;
                        if ((abs(_7055) <= 0.5f) ? ((abs(_7053) <= 0.5f) ? ((abs(_7051) <= 0.5f) ? _2835 : true) : true) : true)
                        {
                            _19140 = _6967;
                            _19141 = _6968;
                            _19142 = _6969;
                            _19143 = _6970;
                        }
                        else
                        {
                            float _7088 = (((_7073 | _7074) & 2147483647u) == 0u) ? asfloat(_7073 & _7074) : max(asfloat(_7073), asfloat(_7074));
                            uint _7090 = asuint(_7088);
                            precise float _7097 = (-0.5f) + ((((_7090 | _7075) & 2147483647u) == 0u) ? asfloat(_7090 & _7075) : max(_7088, asfloat(_7075)));
                            float4 _7114 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4960u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_7046, _7057, _7062), 0.0f);
                            uint _7119 = 160u + _2171;
                            float _7126 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7119 < _2171) ? 160u : _7119), 2147483584u) >> 2u) * 4 + 0));
                            uint _7127 = 164u + _2171;
                            float _7134 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7127 < _2171) ? 164u : _7127), 2147483584u) >> 2u) * 4 + 0));
                            uint _7135 = 168u + _2171;
                            float _7142 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7135 < _2171) ? 168u : _7135), 2147483584u) >> 2u) * 4 + 0));
                            uint _7143 = 172u + _2171;
                            float _7150 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7143 < _2171) ? 172u : _7143), 2147483584u) >> 2u) * 4 + 0));
                            uint _7151 = 176u + _2171;
                            float _7158 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7151 < _2171) ? 176u : _7151), 2147483584u) >> 2u) * 4 + 0));
                            uint _7159 = 180u + _2171;
                            uint _7167 = 288u + _2171;
                            float _7174 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7167 < _2171) ? 288u : _7167), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7175 = _7150 * _6399;
                            precise float _7181 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7159 < _2171) ? 180u : _7159), 2147483584u) >> 2u) * 4 + 0)) - _7158;
                            float _7182 = mad(_7181, clamp(_7175, 0.0f, 1.0f), _7158);
                            precise float _7183 = _7142 * _7182;
                            bool _7185 = _7182 == 0.0f;
                            precise float _7188 = (-0.0f) - _7182;
                            precise float _7191 = _7134 * _7182;
                            precise float _7197 = _7126 * _7182;
                            float _7203 = mad(_7188, _7142, _7114.z);
                            float _7204 = mad(_7188, _7134, _7114.y);
                            float _7205 = mad(_7188, _7126, _7114.x);
                            precise float _7206 = (-0.0f) - _7203;
                            precise float _7209 = (-0.0f) - _7205;
                            precise float _7212 = (-0.0f) - _7204;
                            precise float _7221 = (-10.0f) * _7097;
                            _19140 = asuint(mad(mad(_7209, _7174, mad(_7188, _7126, asfloat(_6967))), _6971, mad(_7174, _7205, _7197)));
                            _19141 = asuint(mad(mad(_7212, _7174, mad(_7188, _7134, asfloat(_6968))), _6971, mad(_7174, _7204, _7191)));
                            _19142 = asuint(mad(mad(_7206, _7174, mad(_7188, _7142, asfloat(_6969))), _6971, mad(_7174, _7203, _7183)));
                            _19143 = asuint(clamp(_7221, 0.0f, 1.0f));
                        }
                        _7226 = _19140;
                        _7227 = _19141;
                        _7228 = _19142;
                        _7229 = _19143;
                    }
                    bool _7230 = 0.0f == _6817;
                    uint _8723;
                    uint _8724;
                    uint _8725;
                    uint _8726;
                    uint _8727;
                    uint _8728;
                    uint _8729;
                    uint _8730;
                    uint _8731;
                    uint _8732;
                    uint _8733;
                    uint _8734;
                    uint _8735;
                    if (_7230 ? _2835 : true)
                    {
                        _8723 = _7226;
                        _8724 = _7227;
                        _8725 = _7228;
                        _8726 = _6171;
                        _8727 = _6160;
                        _8728 = _6179;
                        _8729 = _6148;
                        _8730 = _5757;
                        _8731 = _5758;
                        _8732 = _5759;
                        _8733 = _5760;
                        _8734 = _5803;
                        _8735 = _6112;
                    }
                    else
                    {
                        float _7232 = asfloat(_7229);
                        bool _7233 = 1.0f > _7232;
                        uint _7783;
                        uint _7784;
                        uint _7785;
                        uint _7786;
                        uint _7787;
                        uint _7788;
                        uint _7789;
                        uint _7790;
                        uint _7791;
                        uint _7792;
                        uint _7793;
                        uint _7794;
                        uint _7795;
                        if (_7233 ? _2835 : (_2206 || _2835))
                        {
                            _7783 = _7226;
                            _7784 = _7227;
                            _7785 = _7228;
                            _7786 = _6171;
                            _7787 = _6160;
                            _7788 = _6179;
                            _7789 = _6148;
                            _7790 = _5757;
                            _7791 = _5758;
                            _7792 = _5759;
                            _7793 = _5760;
                            _7794 = _5803;
                            _7795 = _6112;
                        }
                        else
                        {
                            uint _7236 = 184u + _2171;
                            uint _7244 = 188u + _2171;
                            uint _7252 = 192u + _2171;
                            float _7259 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7252 < _2171) ? 192u : _7252), 2147483584u) >> 2u) * 4 + 0));
                            uint _7260 = 196u + _2171;
                            float _7267 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7260 < _2171) ? 196u : _7260), 2147483584u) >> 2u) * 4 + 0));
                            uint _7268 = 200u + _2171;
                            uint _7276 = 204u + _2171;
                            uint _7284 = 208u + _2171;
                            float _7291 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7284 < _2171) ? 208u : _7284), 2147483584u) >> 2u) * 4 + 0));
                            uint _7292 = 212u + _2171;
                            float _7299 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7292 < _2171) ? 212u : _7292), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7300 = _6398 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7236 < _2171) ? 184u : _7236), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7301 = _6397 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7276 < _2171) ? 204u : _7276), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7302 = _6398 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7268 < _2171) ? 200u : _7268), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7303 = _6397 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7244 < _2171) ? 188u : _7244), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7304 = _7259 * _7300;
                            bool _7305 = _7259 == 0.0f;
                            precise float _7309 = _7291 * _7301;
                            bool _7310 = _7291 == 0.0f;
                            precise float _7314 = _7291 * _7302;
                            precise float _7318 = _7259 * _7303;
                            uint _7334 = min(66u, 2047u);
                            float4 _7338 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5856u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_7334), float2(_7314, _7309), 0.0f);
                            float _7340 = _7338.x;
                            float _7342 = _7338.y;
                            float _7344 = _7338.z;
                            uint _7346 = 216u + _2171;
                            float _7353 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7346 < _2171) ? 216u : _7346), 2147483584u) >> 2u) * 4 + 0));
                            uint _7354 = 220u + _2171;
                            float _7361 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7354 < _2171) ? 220u : _7354), 2147483584u) >> 2u) * 4 + 0));
                            uint _7362 = 284u + _2171;
                            uint _7370 = asuint(asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7362 < _2171) ? 284u : _7362), 2147483584u) >> 2u) * 4 + 0)));
                            precise float _7372 = _7361 * _7344;
                            float _7376 = _7372;
                            precise float _7377 = _7353 * _7342;
                            float _7381 = _7377;
                            precise float _7382 = _7299 * _7340;
                            float _7386 = _7382;
                            uint _7750;
                            uint _7751;
                            uint _7752;
                            uint _7753;
                            uint _7754;
                            uint _7755;
                            uint _7756;
                            uint _7757;
                            uint _7758;
                            uint _7759;
                            uint _7760;
                            uint _7761;
                            uint _7762;
                            uint _7763;
                            uint _7764;
                            uint _7765;
                            if (_7370 == 0u)
                            {
                                _7750 = 0u;
                                _7751 = 0u;
                                _7752 = 0u;
                                _7753 = 0u;
                                _7754 = 0u;
                                _7755 = 0u;
                                _7756 = asuint(_7340);
                                _7757 = asuint(_7342);
                                _7758 = asuint(_7344);
                                _7759 = _6148;
                                _7760 = _5757;
                                _7761 = _5758;
                                _7762 = _5759;
                                _7763 = _5760;
                                _7764 = _5803;
                                _7765 = _6112;
                            }
                            else
                            {
                                float4 _7400 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_7334), float2(_7304, _7318), 0.0f);
                                float _7402 = _7400.x;
                                float _7403 = _7400.y;
                                float _7404 = _7400.z;
                                precise float _7406 = _7403 * _7403;
                                float _7407 = mad(_7403, 2.0f, -1.0f);
                                float _7408 = mad(_7402, 2.0f, -1.0f);
                                precise float _7410 = _7267 * _7407;
                                bool _7411 = _7267 == 0.0f;
                                float _7414 = _7410;
                                precise float _7416 = _7267 * _7408;
                                float _7419 = _7416;
                                float _7421 = mad(_7404, _7404, mad(_7402, _7402, _7406));
                                bool _7423 = 0.001000000047497451305389404296875f < _7421;
                                uint _7424 = 0u;
                                uint _7426 = 0u;
                                uint _7428 = 0u;
                                uint _7430 = 0u;
                                uint _7432 = 0u;
                                uint _7434 = 0u;
                                uint _7436 = 0u;
                                uint _7438 = 0u;
                                uint _7425;
                                uint _7427;
                                uint _7429;
                                uint _7431;
                                uint _7433;
                                uint _7435;
                                uint _7437;
                                uint _7439;
                                uint _7652;
                                uint _7658;
                                uint _7664;
                                uint _7707;
                                uint _7713;
                                uint _7719;
                                bool _7749;
                                for (;;)
                                {
                                    uint _7440 = _7426 * 60u;
                                    uint _7441 = _7440 + 36u;
                                    uint _7450 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 1024u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                    bool _7452 = (_7450 >> 31u) != 0u;
                                    uint _7455 = min((_7452 ? 606783u : _7450), 999999u);
                                    uint _7465 = _7452 ? (_7450 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_7450, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                    uint _7466 = _7440 + _7465;
                                    uint _7474 = _7440 + 4u;
                                    uint _7475 = _7474 + _7465;
                                    uint _7483 = _7440 + 8u;
                                    uint _7484 = _7483 + _7465;
                                    uint _7492 = _7440 + 12u;
                                    uint _7493 = _7492 + _7465;
                                    uint _7501 = _7441 + _7465;
                                    uint _7509 = _7441 + 4u;
                                    uint _7510 = _7509 + _7465;
                                    float _7517 = asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7510 < _7465) ? _7509 : _7510), 2147483584u) >> 2u) * 4 + 0));
                                    uint _7518 = _7441 + 8u;
                                    uint _7519 = _7518 + _7465;
                                    uint _7527 = _7492 + 4u;
                                    uint _7528 = _7527 + _7465;
                                    float _7535 = asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7528 < _7465) ? _7527 : _7528), 2147483584u) >> 2u) * 4 + 0));
                                    uint _7536 = _7492 + 8u;
                                    uint _7537 = _7536 + _7465;
                                    uint _7545 = _7440 + 52u;
                                    uint _7546 = _7440 + 24u;
                                    uint _7547 = _7545 + _7465;
                                    float _7554 = asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7547 < _7465) ? _7545 : _7547), 2147483584u) >> 2u) * 4 + 0));
                                    uint _7555 = _7545 + 4u;
                                    uint _7556 = _7555 + _7465;
                                    float _7563 = asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7556 < _7465) ? _7555 : _7556), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _7564 = _6397 - asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7475 < _7465) ? _7474 : _7475), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _7565 = _6398 - asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7466 < _7465) ? _7440 : _7466), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _7566 = _6399 - asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7484 < _7465) ? _7483 : _7484), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _7567 = _7564 + _7414;
                                    precise float _7568 = _7565 + _7419;
                                    precise float _7569 = _7535 * _7567;
                                    bool _7571 = _7567 == 0.0f;
                                    precise float _7574 = _7517 * _7567;
                                    precise float _7580 = (-0.0f) - asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7537 < _7465) ? _7536 : _7537), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _7581 = (-0.0f) - mad(asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7493 < _7465) ? _7492 : _7493), 2147483584u) >> 2u) * 4 + 0)), _7568, _7569);
                                    float _7582 = mad(_7580, _7566, _7581);
                                    float _7583 = mad(asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7519 < _7465) ? _7518 : _7519), 2147483584u) >> 2u) * 4 + 0)), _7566, mad(asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7501 < _7465) ? _7441 : _7501), 2147483584u) >> 2u) * 4 + 0)), _7568, _7574));
                                    precise float _7584 = _7554 * _7582;
                                    bool _7585 = _7554 == 0.0f;
                                    precise float _7589 = _7554 * _7583;
                                    float4 _7606 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5792u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_7334), float2(_7589, _7584), 0.0f);
                                    float _7608 = _7606.x;
                                    float _7609 = _7606.y;
                                    float _7610 = _7606.z;
                                    uint _7611 = _7546 + _7465;
                                    float _7618 = asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7611 < _7465) ? _7546 : _7611), 2147483584u) >> 2u) * 4 + 0));
                                    uint _7620 = _7546 + 4u;
                                    uint _7621 = _7620 + _7465;
                                    float _7628 = asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7621 < _7465) ? _7620 : _7621), 2147483584u) >> 2u) * 4 + 0));
                                    uint _7630 = _7546 + 8u;
                                    uint _7631 = _7630 + _7465;
                                    float _7638 = asfloat(heap_ByteAddressBuffer(_7455).Load<uint>((min(((_7631 < _7465) ? _7630 : _7631), 2147483584u) >> 2u) * 4 + 0));
                                    bool _7640 = _2192 || _2669;
                                    bool _7643 = _7423 && (_7233 ? _7640 : (_2206 ? false : _7640));
                                    float _7645 = _7643 ? rsqrt(_7421) : 0.0f;
                                    precise float _7646 = _7645 * _7402;
                                    bool _7647 = _7645 == 0.0f;
                                    float _7651 = _7643 ? ((_7647 || (_7402 == 0.0f)) ? 0.0f : _7646) : 0.0f;
                                    _7652 = asuint(_7651);
                                    precise float _7653 = _7645 * _7403;
                                    float _7657 = _7643 ? ((_7647 || (_7403 == 0.0f)) ? 0.0f : _7653) : 0.0f;
                                    _7658 = asuint(_7657);
                                    precise float _7659 = _7645 * _7404;
                                    float _7663 = _7643 ? ((_7647 || (_7404 == 0.0f)) ? 0.0f : _7659) : 0.0f;
                                    _7664 = asuint(_7663);
                                    precise float _7669 = _7563 * _7386;
                                    bool _7670 = _7563 == 0.0f;
                                    float _7673 = _7669;
                                    precise float _7674 = _7563 * _7381;
                                    float _7677 = _7674;
                                    precise float _7678 = _7563 * _7376;
                                    float _7681 = _7678;
                                    _7427 = _7426 + 1u;
                                    _7439 = (abs(_7618) > abs(asfloat(_7438))) ? asuint(_7618) : _7438;
                                    precise float _7682 = _7673 * _7608;
                                    float _7686 = _7682;
                                    precise float _7687 = _7677 * _7609;
                                    float _7691 = _7687;
                                    precise float _7692 = _7681 * _7610;
                                    float _7696 = _7692;
                                    precise float _7702 = _7686 * _7651;
                                    float _7706 = _7702;
                                    _7707 = asuint(_7706);
                                    precise float _7708 = _7691 * _7657;
                                    float _7712 = _7708;
                                    _7713 = asuint(_7712);
                                    precise float _7714 = _7696 * _7663;
                                    float _7718 = _7714;
                                    _7719 = asuint(_7718);
                                    _7433 = (abs(_7628) > abs(asfloat(_7432))) ? asuint(_7628) : _7432;
                                    _7437 = asuint((((_7436 | _7707) & 2147483647u) == 0u) ? asfloat(_7436 & _7707) : max(asfloat(_7436), _7706));
                                    _7435 = asuint((((_7434 | _7713) & 2147483647u) == 0u) ? asfloat(_7434 & _7713) : max(asfloat(_7434), _7712));
                                    _7429 = asuint((((_7428 | _7719) & 2147483647u) == 0u) ? asfloat(_7428 & _7719) : max(asfloat(_7428), _7718));
                                    _7431 = (abs(_7638) > abs(asfloat(_7430))) ? asuint(_7638) : _7430;
                                    _7425 = _7424 + 1u;
                                    _7749 = (_7427 >= _7370) || (_7425 >= 1048576u);
                                    if (_7749)
                                    {
                                        break;
                                    }
                                    else
                                    {
                                        _7424 = _7425;
                                        _7426 = _7427;
                                        _7428 = _7429;
                                        _7430 = _7431;
                                        _7432 = _7433;
                                        _7434 = _7435;
                                        _7436 = _7437;
                                        _7438 = _7439;
                                        continue;
                                    }
                                }
                                _7750 = _7429;
                                _7751 = _7431;
                                _7752 = _7433;
                                _7753 = _7435;
                                _7754 = _7437;
                                _7755 = _7439;
                                _7756 = asuint(_7404);
                                _7757 = asuint(_7421);
                                _7758 = asuint(_7419);
                                _7759 = asuint(_7414);
                                _7760 = _7707;
                                _7761 = _7713;
                                _7762 = _7719;
                                _7763 = _7664;
                                _7764 = _7652;
                                _7765 = _7658;
                            }
                            precise float _7768 = asfloat(_7753) + asfloat(_7754);
                            precise float _7770 = _7768 + asfloat(_7750);
                            _7783 = asuint(mad(_7770, asfloat(_7755), asfloat(_7226)));
                            _7784 = asuint(mad(_7770, asfloat(_7752), asfloat(_7227)));
                            _7785 = asuint(mad(_7770, asfloat(_7751), asfloat(_7228)));
                            _7786 = _7756;
                            _7787 = _7757;
                            _7788 = _7758;
                            _7789 = _7759;
                            _7790 = _7760;
                            _7791 = _7761;
                            _7792 = _7762;
                            _7793 = _7763;
                            _7794 = _7764;
                            _7795 = _7765;
                        }
                        uint _19124;
                        uint _19125;
                        uint _19126;
                        uint _19127;
                        uint _19128;
                        uint _19129;
                        uint _19130;
                        uint _19131;
                        uint _19132;
                        uint _19133;
                        uint _19134;
                        uint _19135;
                        uint _19136;
                        if (_7233 ? _2835 : true)
                        {
                            _19124 = _7783;
                            _19125 = _7784;
                            _19126 = _7785;
                            _19127 = _7786;
                            _19128 = _7787;
                            _19129 = _7788;
                            _19130 = _7789;
                            _19131 = _7790;
                            _19132 = _7791;
                            _19133 = _7792;
                            _19134 = _7793;
                            _19135 = _7794;
                            _19136 = _7795;
                        }
                        else
                        {
                            uint _7806 = min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4704u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                            uint _7809_dummy_parameter;
                            uint _7810;
                            spvTextureSize(heap_Texture2D_float4(_7806), 0u, _7810);
                            uint4 _7811 = uint4(spvTextureSize(heap_Texture2D_float4(_7806), 0u, _7809_dummy_parameter), _1797, _7810);
                            uint _7815 = _7811.x - 1u;
                            uint _7822 = ((_7815 >> 2u) & 16383u) | ((_7811.y - 1u) << 14u);
                            uint _7825 = 176u + _2171;
                            float _7832 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7825 < _2171) ? 176u : _7825), 2147483584u) >> 2u) * 4 + 0));
                            uint _7833 = 180u + _2171;
                            uint _7841 = 236u + _2171;
                            uint _7849 = 240u + _2171;
                            uint _7857 = 244u + _2171;
                            uint _7865 = 256u + _2171;
                            uint _7873 = 260u + _2171;
                            float _7880 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7873 < _2171) ? 260u : _7873), 2147483584u) >> 2u) * 4 + 0));
                            uint _7881 = 264u + _2171;
                            uint _7889 = 268u + _2171;
                            float _7896 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7889 < _2171) ? 268u : _7889), 2147483584u) >> 2u) * 4 + 0));
                            uint _7897 = 272u + _2171;
                            float _7904 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7897 < _2171) ? 272u : _7897), 2147483584u) >> 2u) * 4 + 0));
                            uint _7905 = 276u + _2171;
                            float _7912 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7905 < _2171) ? 276u : _7905), 2147483584u) >> 2u) * 4 + 0));
                            uint _7916 = 12u & 31u;
                            uint _7922 = 14u & 31u;
                            uint _7929 = spvBitfieldUExtract(2415923116u | ((_7811.w - 1u) << 16u), _7916, min((4u & 31u), (32u - _7916))) & 31u;
                            uint _7937 = asuint(asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(_2171, 2147483584u) >> 2u) * 4 + 0)));
                            uint _7939 = 160u + _2171;
                            float _7946 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7939 < _2171) ? 160u : _7939), 2147483584u) >> 2u) * 4 + 0));
                            uint _7947 = 164u + _2171;
                            float _7954 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7947 < _2171) ? 164u : _7947), 2147483584u) >> 2u) * 4 + 0));
                            uint _7955 = 168u + _2171;
                            float _7962 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7955 < _2171) ? 168u : _7955), 2147483584u) >> 2u) * 4 + 0));
                            uint _7963 = 172u + _2171;
                            float _7970 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7963 < _2171) ? 172u : _7963), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7972 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7833 < _2171) ? 180u : _7833), 2147483584u) >> 2u) * 4 + 0)) - _7832;
                            precise float _7973 = _6398 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7841 < _2171) ? 236u : _7841), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7974 = _6397 - asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7849 < _2171) ? 240u : _7849), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7975 = _7904 + _7904;
                            precise float _7976 = _7896 + _7896;
                            precise float _7977 = _7896 * (-2.0f);
                            float _7979 = _7977;
                            precise float _7980 = _7880 * _7973;
                            float _7984 = _7980;
                            precise float _7985 = (-0.0f) - _7974;
                            float _7986 = mad(_7985, asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7881 < _2171) ? 264u : _7881), 2147483584u) >> 2u) * 4 + 0)), 1.0f);
                            precise float _7987 = _7975 * _7976;
                            bool _7988 = _7975 == 0.0f;
                            float _7991 = _7987;
                            float4 _8000 = heap_Texture2D_float4(_7806).GatherRed(s0, float2(_7984, _7986));
                            float _8001 = _8000.x;
                            float _8002 = _8000.y;
                            float _8003 = _8000.z;
                            float _8004 = _8000.w;
                            float _8007 = frac(mad(float(int((((((_7815 << 30u) >> 30u) | (_7822 << 2u)) & 65535u) + 1u) >> _7929)), _7984, -0.5f));
                            float _8009 = (_8007 >= 1.0f) ? 0.999999940395355224609375f : _8007;
                            precise float _8010 = _7970 * _6399;
                            float _8016 = frac(mad(float(int((spvBitfieldUExtract(_7822, _7922, min((16u & 31u), (32u - _7922))) + 1u) >> _7929)), _7986, -0.5f));
                            float _8018 = (_8016 >= 1.0f) ? 0.999999940395355224609375f : _8016;
                            float _8019 = mad(_7972, clamp(_8010, 0.0f, 1.0f), _7832);
                            precise float _8020 = _8002 - _8003;
                            precise float _8021 = _8001 - _8004;
                            precise float _8022 = _8003 - _8004;
                            precise float _8023 = _7912 * _8001;
                            bool _8024 = _7912 == 0.0f;
                            precise float _8028 = _8020 - _8021;
                            precise float _8029 = _7912 * _8021;
                            precise float _8033 = (-0.0f) - _7912;
                            precise float _8034 = (-0.0f) - (_8023);
                            precise float _8036 = _7912 * _8022;
                            float _8040 = mad(_8022, _8009, _8004);
                            precise float _8041 = _7912 * _8028;
                            precise float _8045 = _7946 * _8019;
                            bool _8047 = _8019 == 0.0f;
                            float _8050 = mad(_7912, _8002, mad(_8033, _8022, _8034));
                            precise float _8052 = _8002 - _8001;
                            float _8053 = mad(_8041, _8009, _8029);
                            float _8055 = mad(_8050, _8018, _8036);
                            precise float _8058 = _7979 * _8053;
                            float _8062 = _8058;
                            precise float _8064 = _7975 * _8055;
                            float _8067 = _8064;
                            precise float _8068 = mad(_8052, _8009, _8001) - _8040;
                            precise float _8069 = _8062 * _8062;
                            precise float _8071 = _7962 * _8019;
                            float _8076 = mad(asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7865 < _2171) ? 256u : _7865), 2147483584u) >> 2u) * 4 + 0)), mad(_8068, _8018, _8040), asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_7857 < _2171) ? 244u : _7857), 2147483584u) >> 2u) * 4 + 0)));
                            float _8078 = rsqrt(mad(_7991, _7991, mad(_8067, _8067, _8069)));
                            precise float _8079 = _7954 * _8019;
                            precise float _8083 = _8067 * _8078;
                            bool _8085 = _8078 == 0.0f;
                            float _8087 = ((_8067 == 0.0f) || _8085) ? 0.0f : _8083;
                            precise float _8088 = _8062 * _8078;
                            float _8091 = ((_8062 == 0.0f) || _8085) ? 0.0f : _8088;
                            precise float _8092 = (-0.0f) - _7991;
                            precise float _8093 = _8078 * _8092;
                            float _8096 = (_8085 || (_8092 == 0.0f)) ? 0.0f : _8093;
                            uint _8591;
                            uint _8592;
                            uint _8593;
                            uint _8594;
                            uint _8595;
                            uint _8596;
                            uint _8597;
                            uint _8598;
                            uint _8599;
                            uint _8600;
                            uint _8601;
                            uint _8602;
                            if (_7937 == 0u)
                            {
                                _8591 = 0u;
                                _8592 = 0u;
                                _8593 = 0u;
                                _8594 = asuint(_7991);
                                _8595 = asuint(_8062);
                                _8596 = asuint(_8053);
                                _8597 = asuint(_8050);
                                _8598 = asuint(_8055);
                                _8599 = _7791;
                                _8600 = _7792;
                                _8601 = _7793;
                                _8602 = _7794;
                            }
                            else
                            {
                                precise float _8097 = _6399 - _8076;
                                precise float _8098 = _8076 - _6399;
                                uint _8105;
                                uint _8107;
                                uint _8109;
                                uint _8531;
                                uint _8550;
                                uint _8553;
                                uint _8555;
                                uint _8562;
                                uint _8568;
                                uint _8576;
                                uint _8582;
                                uint _8499;
                                uint _8500;
                                uint _8501;
                                uint _8100 = 0u;
                                uint _8102 = 0u;
                                uint _8104 = 0u;
                                uint _8106 = 0u;
                                uint _8108 = 0u;
                                float _8143;
                                uint _8162;
                                float _8364;
                                float _8373;
                                float _8382;
                                float _8390;
                                float _8399;
                                float _8408;
                                float _8417;
                                bool _8418;
                                float _8440;
                                uint _8441;
                                float _8442;
                                uint _8443;
                                float _8444;
                                uint _8445;
                                for (;;)
                                {
                                    uint _8110 = _8102 * 144u;
                                    uint _8111 = _8110 + 128u;
                                    uint _8120 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 2656u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                    bool _8122 = (_8120 >> 31u) != 0u;
                                    uint _8125 = min((_8122 ? 606783u : _8120), 999999u);
                                    uint _8135 = _8122 ? (_8120 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_8120, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                    uint _8136 = _8111 + _8135;
                                    _8143 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8136 < _8135) ? _8111 : _8136), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8144 = _8111 + 4u;
                                    uint _8145 = _8144 + _8135;
                                    float _8152 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8145 < _8135) ? _8144 : _8145), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8153 = _8111 + 8u;
                                    uint _8154 = _8153 + _8135;
                                    _8162 = asuint(asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8154 < _8135) ? _8153 : _8154), 2147483584u) >> 2u) * 4 + 0)));
                                    uint _8163 = _8111 + 12u;
                                    uint _8164 = _8163 + _8135;
                                    uint _8173 = _8110 + _8135;
                                    uint _8181 = _8110 + 4u;
                                    uint _8182 = _8181 + _8135;
                                    uint _8190 = _8110 + 8u;
                                    uint _8191 = _8190 + _8135;
                                    uint _8199 = _8110 + 24u;
                                    uint _8200 = _8199 + _8135;
                                    float _8207 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8200 < _8135) ? _8199 : _8200), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8208 = _8199 + 4u;
                                    uint _8209 = _8208 + _8135;
                                    precise float _8218 = _6397 - asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8182 < _8135) ? _8181 : _8182), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8219 = _6399 - asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8191 < _8135) ? _8190 : _8191), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8220 = _6398 - asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8173 < _8135) ? _8110 : _8173), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8221 = (-0.0f) - _8218;
                                    precise float _8223 = _8152 * _8219;
                                    precise float _8228 = _8207 * _8220;
                                    float4 _8242 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8164 < _8135) ? _8163 : _8164), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float2(_8228, mad(_8221, asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8209 < _8135) ? _8208 : _8209), 2147483584u) >> 2u) * 4 + 0)), 1.0f)), _8223);
                                    uint _8247 = _8110 + 64u;
                                    uint _8248 = _8110 + 112u;
                                    uint _8249 = _8247 + _8135;
                                    uint _8257 = _8247 + 4u;
                                    uint _8258 = _8257 + _8135;
                                    uint _8266 = _8247 + 8u;
                                    uint _8267 = _8266 + _8135;
                                    uint _8275 = _8110 + 80u;
                                    uint _8276 = _8110 + 52u;
                                    uint _8277 = _8275 + _8135;
                                    float _8284 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8277 < _8135) ? _8275 : _8277), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8285 = _8275 + 4u;
                                    uint _8286 = _8285 + _8135;
                                    float _8293 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8286 < _8135) ? _8285 : _8286), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8294 = _8275 + 8u;
                                    uint _8295 = _8294 + _8135;
                                    float _8302 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8295 < _8135) ? _8294 : _8295), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8303 = _8110 + 96u;
                                    uint _8304 = _8248 + _8135;
                                    uint _8312 = _8248 + 4u;
                                    uint _8313 = _8312 + _8135;
                                    uint _8321 = _8248 + 8u;
                                    uint _8322 = _8321 + _8135;
                                    uint _8330 = _8303 + _8135;
                                    uint _8338 = _8303 + 4u;
                                    uint _8339 = _8338 + _8135;
                                    uint _8347 = _8303 + 8u;
                                    uint _8348 = _8347 + _8135;
                                    uint _8356 = _8110 + 36u;
                                    uint _8357 = _8276 + _8135;
                                    _8364 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8357 < _8135) ? _8276 : _8357), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8365 = _8276 + 4u;
                                    uint _8366 = _8365 + _8135;
                                    _8373 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8366 < _8135) ? _8365 : _8366), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8374 = _8276 + 8u;
                                    uint _8375 = _8374 + _8135;
                                    _8382 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8375 < _8135) ? _8374 : _8375), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8383 = _8356 + _8135;
                                    _8390 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8383 < _8135) ? _8356 : _8383), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8391 = _8356 + 4u;
                                    uint _8392 = _8391 + _8135;
                                    _8399 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8392 < _8135) ? _8391 : _8392), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8400 = _8356 + 8u;
                                    uint _8401 = _8400 + _8135;
                                    _8408 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8401 < _8135) ? _8400 : _8401), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8409 = _8356 + 12u;
                                    uint _8410 = _8409 + _8135;
                                    _8417 = asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8410 < _8135) ? _8409 : _8410), 2147483584u) >> 2u) * 4 + 0));
                                    _8418 = _8162 != 1u;
                                    precise float _8419 = _8242.x - asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8249 < _8135) ? _8247 : _8249), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8420 = _8242.z - asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8267 < _8135) ? _8266 : _8267), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8421 = _8242.y - asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8258 < _8135) ? _8257 : _8258), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8422 = _8419 * _8284;
                                    precise float _8428 = _8421 * _8293;
                                    precise float _8434 = _8420 * _8302;
                                    _8440 = mad(clamp(_8428, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8313 < _8135) ? _8312 : _8313), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8339 < _8135) ? _8338 : _8339), 2147483584u) >> 2u) * 4 + 0)));
                                    _8441 = asuint(_8440);
                                    _8442 = mad(clamp(_8434, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8322 < _8135) ? _8321 : _8322), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8348 < _8135) ? _8347 : _8348), 2147483584u) >> 2u) * 4 + 0)));
                                    _8443 = asuint(_8442);
                                    _8444 = mad(clamp(_8422, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8304 < _8135) ? _8248 : _8304), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_8125).Load<uint>((min(((_8330 < _8135) ? _8303 : _8330), 2147483584u) >> 2u) * 4 + 0)));
                                    _8445 = asuint(_8444);
                                    if (_8418)
                                    {
                                        uint _19137;
                                        uint _19138;
                                        uint _19139;
                                        if (_8162 != 2u)
                                        {
                                            _19137 = _8441;
                                            _19138 = _8445;
                                            _19139 = _8443;
                                        }
                                        else
                                        {
                                            precise float _8470 = _8440 * _8440;
                                            float _8472 = mad(_8442, _8442, mad(_8444, _8444, _8470));
                                            float _8482 = asfloat(((9.9999997473787516355514526367188e-05f < _8472) && (_7233 && (_7230 && (_2192 ? true : (_1863 ? false : true))))) ? asuint(rsqrt(_8472)) : 0u);
                                            precise float _8483 = _8482 * _8444;
                                            bool _8484 = _8482 == 0.0f;
                                            precise float _8489 = _8482 * _8440;
                                            precise float _8494 = _8482 * _8442;
                                            _19137 = asuint((_8484 || (_8440 == 0.0f)) ? 0.0f : _8489);
                                            _19138 = asuint((_8484 || (_8444 == 0.0f)) ? 0.0f : _8483);
                                            _19139 = asuint((_8484 || (_8442 == 0.0f)) ? 0.0f : _8494);
                                        }
                                        _8499 = _19137;
                                        _8500 = _19138;
                                        _8501 = _19139;
                                    }
                                    else
                                    {
                                        precise float _8446 = _8440 * _8440;
                                        float _8447 = mad(_8444, _8444, _8446);
                                        float _8457 = asfloat(((9.9999997473787516355514526367188e-05f < _8447) && (_7233 && (_7230 && (_2192 ? true : (_1863 ? false : true))))) ? asuint(rsqrt(_8447)) : 0u);
                                        precise float _8458 = _8457 * _8444;
                                        bool _8459 = _8457 == 0.0f;
                                        precise float _8464 = _8457 * _8440;
                                        _8499 = asuint((_8459 || (_8440 == 0.0f)) ? 0.0f : _8464);
                                        _8500 = asuint((_8459 || (_8444 == 0.0f)) ? 0.0f : _8458);
                                        _8501 = _8443;
                                    }
                                    precise float _8502 = _8097 - _8373;
                                    precise float _8503 = _8417 + _8098;
                                    float _8504 = asfloat(_8501);
                                    precise float _8505 = _8408 * _8504;
                                    float _8509 = _8505;
                                    uint _8103 = _8102 + 1u;
                                    precise float _8510 = _8502 * _8382;
                                    float _8515 = clamp(_8510, 0.0f, 1.0f);
                                    uint _8516 = asuint(_8515);
                                    precise float _8517 = _8503 * _8364;
                                    float _8522 = clamp(_8517, 0.0f, 1.0f);
                                    uint _8523 = asuint(_8522);
                                    precise float _8526 = _8390 * _8522;
                                    _8531 = asuint(_8526);
                                    precise float _8539 = _8399 * _8515;
                                    bool _8548 = _7233 && (_7230 && (_2192 ? true : (_1863 ? false : true)));
                                    _8550 = ((1.0f > _8515) && _8548) ? 1065353216u : 0u;
                                    precise float _8552 = 1.0f - ((((_8516 | _8523) & 2147483647u) == 0u) ? asfloat(_8516 & _8523) : max(_8515, _8522));
                                    _8553 = asuint(_8552);
                                    _8555 = ((0.0f < _8515) && _8548) ? asuint(_8539) : _8531;
                                    float _8556 = asfloat(_8550);
                                    precise float _8557 = _8143 * _8556;
                                    float _8561 = _8557;
                                    _8562 = asuint(_8561);
                                    precise float _8563 = _8509 * _8552;
                                    float _8567 = _8563;
                                    _8568 = asuint(_8567);
                                    float _8569 = asfloat(_8555);
                                    float _8570 = asfloat(_8500);
                                    precise float _8571 = _8569 * _8570;
                                    bool _8572 = _8569 == 0.0f;
                                    float _8575 = _8571;
                                    _8576 = asuint(_8575);
                                    float _8577 = asfloat(_8499);
                                    precise float _8578 = _8569 * _8577;
                                    float _8581 = _8578;
                                    _8582 = asuint(_8581);
                                    _8105 = asuint(mad(_8567, _8561, asfloat(_8104)));
                                    _8109 = asuint(mad(_8575, _8561, asfloat(_8108)));
                                    _8107 = asuint(mad(_8581, _8561, asfloat(_8106)));
                                    uint _8101 = _8100 + 1u;
                                    if ((_8103 == _7937) || (_8101 >= 1048576u))
                                    {
                                        break;
                                    }
                                    else
                                    {
                                        _8100 = _8101;
                                        _8102 = _8103;
                                        _8104 = _8105;
                                        _8106 = _8107;
                                        _8108 = _8109;
                                        continue;
                                    }
                                }
                                _8591 = _8105;
                                _8592 = _8107;
                                _8593 = _8109;
                                _8594 = asuint(_8098);
                                _8595 = _8582;
                                _8596 = _8576;
                                _8597 = _8568;
                                _8598 = _8555;
                                _8599 = _8553;
                                _8600 = _8562;
                                _8601 = _8531;
                                _8602 = _8550;
                            }
                            precise float _8604 = asfloat(_8592) + (_8079);
                            precise float _8606 = asfloat(_8593) + (_8045);
                            precise float _8608 = asfloat(_8591) + (_8071);
                            precise float _8609 = _8091 * _8604;
                            precise float _8616 = (-0.0f) - mad(_8096, _8608, mad(_8087, _8606, _8609));
                            float _8617 = mad(_8091, _8616, _8604);
                            float _8618 = mad(_8087, _8616, _8606);
                            float _8619 = mad(_8096, _8616, _8608);
                            precise float _8620 = _8617 * _8617;
                            float _8622 = mad(_8619, _8619, mad(_8618, _8618, _8620));
                            bool _8625 = (0.001000000047497451305389404296875f < _8622) && (_2192 || _2669);
                            precise float _8626 = _8606 * _8606;
                            float _8629 = _8625 ? rsqrt(_8622) : 0.0f;
                            precise float _8634 = _8629 * _8618;
                            bool _8635 = _8629 == 0.0f;
                            float _8639 = _8625 ? ((_8635 || (_8618 == 0.0f)) ? 0.0f : _8634) : _8618;
                            precise float _8640 = _8629 * _8617;
                            float _8644 = _8625 ? ((_8635 || (_8617 == 0.0f)) ? 0.0f : _8640) : _8617;
                            precise float _8645 = _8629 * _8619;
                            float _8649 = _8625 ? ((_8635 || (_8619 == 0.0f)) ? 0.0f : _8645) : _8619;
                            float _8651 = _8625 ? sqrt(_8625 ? mad(_8608, _8608, _8625 ? mad(_8604, _8604, _8625 ? _8626 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
                            precise float _8652 = _8639 * _8651;
                            bool _8654 = _8651 == 0.0f;
                            precise float _8658 = _8644 * _8651;
                            precise float _8663 = _8649 * _8651;
                            precise float _8668 = _8076 - _6399;
                            precise float _8669 = (_8625 ? (((_8649 == 0.0f) || _8654) ? 0.0f : _8663) : 0.0f) - _8608;
                            precise float _8670 = (_8625 ? (((_8644 == 0.0f) || _8654) ? 0.0f : _8658) : 0.0f) - _8604;
                            precise float _8671 = (_8625 ? (((_8639 == 0.0f) || _8654) ? 0.0f : _8652) : 0.0f) - _8606;
                            uint _8672 = 224u + _2171;
                            uint _8680 = 228u + _2171;
                            float _8687 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_8680 < _2171) ? 228u : _8680), 2147483584u) >> 2u) * 4 + 0));
                            uint _8688 = 232u + _2171;
                            float _8695 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_8688 < _2171) ? 232u : _8688), 2147483584u) >> 2u) * 4 + 0));
                            precise float _8696 = asfloat(heap_ByteAddressBuffer(_2161).Load<uint>((min(((_8672 < _2171) ? 224u : _8672), 2147483584u) >> 2u) * 4 + 0)) + _8668;
                            precise float _8697 = _8696 * _8687;
                            float _8702 = clamp(_8697, 0.0f, 1.0f);
                            precise float _8703 = _8695 * _8702;
                            float _8707 = _8703;
                            float _8708 = mad(_8707, _8670, _8604);
                            float _8709 = mad(_8707, _8671, _8606);
                            float _8710 = mad(_8707, _8669, _8608);
                            precise float _8712 = asfloat(_7784) - _8708;
                            precise float _8714 = asfloat(_7783) - _8709;
                            precise float _8716 = asfloat(_7785) - _8710;
                            _19124 = asuint(mad(_8714, _7232, _8709));
                            _19125 = asuint(mad(_8712, _7232, _8708));
                            _19126 = asuint(mad(_8716, _7232, _8710));
                            _19127 = _8594;
                            _19128 = _8595;
                            _19129 = _8596;
                            _19130 = _8597;
                            _19131 = _8598;
                            _19132 = _8599;
                            _19133 = _8600;
                            _19134 = _8601;
                            _19135 = _8602;
                            _19136 = _7795;
                        }
                        _8723 = _19124;
                        _8724 = _19125;
                        _8725 = _19126;
                        _8726 = _19127;
                        _8727 = _19128;
                        _8728 = _19129;
                        _8729 = _19130;
                        _8730 = _19131;
                        _8731 = _19132;
                        _8732 = _19133;
                        _8733 = _19134;
                        _8734 = _19135;
                        _8735 = _19136;
                    }
                    float _8737 = asfloat(_8723);
                    precise float _8738 = _4627 * _8737;
                    float _8741 = (_4785 || (_8737 == 0.0f)) ? 0.0f : _8738;
                    float _8742 = asfloat(_8724);
                    precise float _8743 = _4627 * _8742;
                    float _8746 = (_4785 || (_8742 == 0.0f)) ? 0.0f : _8743;
                    uint _8750 = (12616645u * (((_2127 + _4894) << 8u) >> 8u)) + 1013904223u;
                    float _8751 = asfloat(_8725);
                    precise float _8752 = _4627 * _8751;
                    float _8755 = (_4785 || (_8751 == 0.0f)) ? 0.0f : _8752;
                    precise float _8756 = _8741 * _1383;
                    bool _8757 = _8741 == 0.0f;
                    uint _8760 = _2128 + 12u;
                    uint _8761 = _2128 + 44u;
                    uint _8765 = (12616645u * ((_8750 << 8u) >> 8u)) + 1013904223u;
                    uint _8770 = (12616645u * ((_8765 << 8u) >> 8u)) + _8750;
                    float _8771 = mad(_1385, _8755, mad(_1384, _8746, (_8757 || _4801) ? 0.0f : _8756));
                    uint _8775 = (12616645u * ((_8770 << 8u) >> 8u)) + _8765;
                    precise float _8777 = _4773 * _8771;
                    uint _8782 = _8760 + _2123;
                    uint _8791 = _8760 + 4u;
                    uint _8792 = _8791 + _2123;
                    uint _8800 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8792 < _2123) ? _8791 : _8792), 2147483584u) >> 2u) * 4 + 0)));
                    uint _8801 = _8760 + 8u;
                    uint _8802 = _8801 + _2123;
                    uint _8810 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8802 < _2123) ? _8801 : _8802), 2147483584u) >> 2u) * 4 + 0)));
                    uint _8811 = _8760 + 12u;
                    uint _8812 = _8811 + _2123;
                    uint _8820 = asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8812 < _2123) ? _8811 : _8812), 2147483584u) >> 2u) * 4 + 0)));
                    uint _8821 = _8760 + 16u;
                    uint _8822 = _8821 + _2123;
                    float _8829 = asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8822 < _2123) ? _8821 : _8822), 2147483584u) >> 2u) * 4 + 0));
                    uint _8830 = _8760 + 20u;
                    uint _8831 = _8830 + _2123;
                    float _8838 = asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8831 < _2123) ? _8830 : _8831), 2147483584u) >> 2u) * 4 + 0));
                    uint _8839 = _8760 + 24u;
                    uint _8840 = _8839 + _2123;
                    float _8847 = asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8840 < _2123) ? _8839 : _8840), 2147483584u) >> 2u) * 4 + 0));
                    uint _8848 = _8760 + 28u;
                    uint _8849 = _8848 + _2123;
                    float _8856 = asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8849 < _2123) ? _8848 : _8849), 2147483584u) >> 2u) * 4 + 0));
                    uint _8857 = _8761 + _2123;
                    float _8864 = asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8857 < _2123) ? _8761 : _8857), 2147483584u) >> 2u) * 4 + 0));
                    uint _8865 = _8761 + 4u;
                    uint _8866 = _8865 + _2123;
                    float _8873 = asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8866 < _2123) ? _8865 : _8866), 2147483584u) >> 2u) * 4 + 0));
                    uint _8874 = _8761 + 8u;
                    uint _8875 = _8874 + _2123;
                    float _8882 = asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8875 < _2123) ? _8874 : _8875), 2147483584u) >> 2u) * 4 + 0));
                    uint _8885 = (_8775 >> 12u) ^ _8775;
                    uint _8889 = (12616645u * ((_8885 << 8u) >> 8u)) + ((_8770 >> 12u) ^ _8770);
                    uint _8891 = (_8889 >> 12u) ^ _8889;
                    uint _8895 = (12616645u * ((_8889 << 8u) >> 8u)) + _8885;
                    uint _8899 = (12616645u * ((_8891 << 8u) >> 8u)) + 1013904223u;
                    uint _8904 = (12616645u * ((_8899 << 8u) >> 8u)) + 1013904223u;
                    uint _8909 = (12616645u * ((_8904 << 8u) >> 8u)) + _8899;
                    precise float _8910 = float(16777215u & _8891) + _4840;
                    uint _8914 = (12616645u * ((_8909 << 8u) >> 8u)) + _8904;
                    precise float _8918 = _8741 * _1361;
                    precise float _8921 = _8741 * _1484;
                    uint _8924 = (_8914 >> 12u) ^ _8914;
                    uint _8930 = (12616645u * ((_8924 << 8u) >> 8u)) + ((_8909 >> 12u) ^ _8909);
                    float _8931 = mad(_1363, _8755, mad(_1362, _8746, (_8757 || _4805) ? 0.0f : _8918));
                    float _8932 = mad(_1486, _8755, mad(_1485, _8746, (_8757 || _4809) ? 0.0f : _8921));
                    uint _8936 = (12616645u * ((_8930 << 8u) >> 8u)) + _8924;
                    precise float _8937 = _4782 * _8931;
                    uint _8947 = _2128 + 56u;
                    precise float _8948 = _4792 * _8932;
                    float _8955 = asfloat(_4774 ? asuint((_4870 || (_8771 == 0.0f)) ? 0.0f : _8777) : 0u);
                    precise float _8956 = _8955 * _8955;
                    uint _8958 = _8947 + _2123;
                    uint _8966 = _8947 + 4u;
                    uint _8967 = _8966 + _2123;
                    uint _8975 = _8947 + 8u;
                    uint _8976 = _8975 + _2123;
                    uint _8984 = _2128 + 68u;
                    float _8987 = asfloat(_4775 ? asuint((_4842 || (_8931 == 0.0f)) ? 0.0f : _8937) : 0u);
                    uint _8990 = _8984 + _2123;
                    uint _8998 = _8984 + 4u;
                    uint _8999 = _8998 + _2123;
                    float _9006 = asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8999 < _2123) ? _8998 : _8999), 2147483584u) >> 2u) * 4 + 0));
                    uint _9007 = _8984 + 8u;
                    uint _9008 = _9007 + _2123;
                    float _9016 = mad(1.1920928955078125e-07f, float((16777215u & _8936) ^ (_8936 >> 12u)), -1.0f);
                    float _9019 = asfloat(_4791 ? asuint((_4848 || (_8932 == 0.0f)) ? 0.0f : _8948) : 0u);
                    float _9020 = mad(_9019, _9019, mad(_8987, _8987, _8956));
                    float _9021 = mad(1.1920928955078125e-07f, float((16777215u & _8930) ^ (_8930 >> 12u)), -1.0f);
                    precise float _9022 = _9016 * _9016;
                    precise float _9028 = (-0.0f) - spvUnpackHalf2x16(_8800).x;
                    float _9031 = sqrt(_9020);
                    precise float _9034 = _4864 - asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8967 < _2123) ? _8966 : _8967), 2147483584u) >> 2u) * 4 + 0));
                    precise float _9035 = 1.0f / mad(spvUnpackHalf2x16(_8800 >> 16u).x, 1.0f, _9028);
                    precise float _9036 = _4866 - asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8958 < _2123) ? _8947 : _8958), 2147483584u) >> 2u) * 4 + 0));
                    precise float _9037 = float((16777215u & _8895) ^ (_8895 >> 12u)) + _4854;
                    float _9038 = mad(_9031, 1.0f, _9028);
                    uint _9039 = asuint(_9038);
                    float _9040 = rsqrt(mad(_9021, _9021, _9022));
                    precise float _9041 = _9006 * _9034;
                    float _9048 = mad(spvUnpackHalf2x16(_8810).x, 0.00999999977648258209228515625f, 0.0f);
                    float _9052 = mad(spvUnpackHalf2x16(_8810 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                    float _9053 = rsqrt(_9020);
                    precise float _9055 = _4887 - asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8976 < _2123) ? _8975 : _8976), 2147483584u) >> 2u) * 4 + 0));
                    uint _9056 = asuint(_9055);
                    precise float _9057 = _9052 * _5895;
                    float _9060 = _9057;
                    precise float _9061 = _9048 * _5895;
                    float _9064 = _9061;
                    precise float _9066 = 5.9604644775390625e-08f * _8910;
                    float _9068 = _9066;
                    precise float _9069 = _9038 * _9035;
                    precise float _9075 = 5.9604644775390625e-08f * _9037;
                    float _9077 = _9075;
                    precise float _9078 = _9016 * _9040;
                    bool _9080 = _9040 == 0.0f;
                    float _9082 = ((_9016 == 0.0f) || _9080) ? 0.0f : _9078;
                    uint _9083 = asuint(_9082);
                    precise float _9084 = _9021 * _9040;
                    float _9087 = ((_9021 == 0.0f) || _9080) ? 0.0f : _9084;
                    uint _9088 = asuint(_9087);
                    float _9090 = clamp(mad(_9055, asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_9008 < _2123) ? _9007 : _9008), 2147483584u) >> 2u) * 4 + 0)), mad(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8990 < _2123) ? _8984 : _8990), 2147483584u) >> 2u) * 4 + 0)), _9036, _9041)), 0.0f, 1.0f);
                    float _9094 = mad(spvUnpackHalf2x16(asuint(asfloat(heap_ByteAddressBuffer(_2111).Load<uint>((min(((_8782 < _2123) ? _8760 : _8782), 2147483584u) >> 2u) * 4 + 0))) >> 16u).x, clamp(((_9038 == 0.0f) || (_9035 == 0.0f)) ? 0.0f : _9069, 0.0f, 1.0f), 0.0f);
                    float _9095 = mad(_9064, _9082, _9077);
                    float _9096 = mad(_9064, _9087, _9068);
                    float _9097 = mad(_9060, _9082, _9077);
                    float _9098 = mad(_9060, _9087, _9068);
                    uint _9099 = 0u;
                    uint _9101 = _9056;
                    uint _9103 = _9088;
                    uint _9100;
                    uint _9102;
                    uint _9104;
                    bool _9130;
                    for (;;)
                    {
                        uint _9105 = WaveReadLaneFirst(_5744);
                        uint _9106 = WaveReadLaneFirst(_5745);
                        uint _9107 = WaveReadLaneFirst(_5746);
                        uint _9108 = WaveReadLaneFirst(_5747);
                        bool _9113 = (uint64_t(_9105) | (uint64_t(_9106) << 32ull)) == _6017;
                        bool _9118 = (uint64_t(_9107) | (uint64_t(_9108) << 32ull)) == _6026;
                        bool _9119 = _9118 && _9113;
                        float4 _9121 = heap_Texture2D_float4(_6038).SampleLevel(heap_sampler(_6041), float2(_9096, _9095), 0.0f);
                        _9102 = _9119 ? asuint(_9121.x) : _9101;
                        _9104 = _9119 ? asuint(_9121.y) : _9103;
                        _9100 = _9099 + 1u;
                        _9130 = (_9118 ? (!_9113) : true) && (_9100 < 1048576u);
                        if (_9130)
                        {
                            _9099 = _9100;
                            _9101 = _9102;
                            _9103 = _9104;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    float _9131 = asfloat(_9102);
                    float _9133 = asfloat(_9104);
                    uint _9135 = 0u;
                    uint _9137 = _9083;
                    uint _9139 = _9039;
                    uint _9136;
                    uint _9138;
                    uint _9140;
                    bool _9166;
                    for (;;)
                    {
                        uint _9141 = WaveReadLaneFirst(_5744);
                        uint _9142 = WaveReadLaneFirst(_5745);
                        uint _9143 = WaveReadLaneFirst(_5746);
                        uint _9144 = WaveReadLaneFirst(_5747);
                        bool _9149 = (uint64_t(_9141) | (uint64_t(_9142) << 32ull)) == _6017;
                        bool _9154 = (uint64_t(_9143) | (uint64_t(_9144) << 32ull)) == _6026;
                        bool _9155 = _9154 && _9149;
                        float4 _9157 = heap_Texture2D_float4(_6038).SampleLevel(heap_sampler(_6041), float2(_9098, _9097), 0.0f);
                        _9138 = _9155 ? asuint(_9157.x) : _9137;
                        _9140 = _9155 ? asuint(_9157.y) : _9139;
                        _9136 = _9135 + 1u;
                        _9166 = (_9154 ? (!_9149) : true) && (_9136 < 1048576u);
                        if (_9166)
                        {
                            _9135 = _9136;
                            _9137 = _9138;
                            _9139 = _9140;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    bool _9168 = 9.9999997473787516355514526367188e-05f < _9031;
                    uint _9169 = (_2146 >> 6u) & 28u;
                    uint _9175 = ((_9169 + 31216u) - 31152u) >> 2u;
                    uint _9181 = ((_9169 + 31248u) - 31152u) >> 2u;
                    precise float _9186 = _8987 * _9053;
                    bool _9188 = _9053 == 0.0f;
                    precise float _9192 = _8955 * _9053;
                    precise float _9198 = asfloat(_9138) - _9131;
                    precise float _9199 = _9198 * 2.0f;
                    precise float _9200 = _9019 * _9053;
                    precise float _9214 = asfloat(_9140) - _9133;
                    precise float _9215 = _9214 * 2.0f;
                    float _9216 = mad(_9199, _9094, mad(_9131, 2.0f, -1.0f));
                    precise float _9217 = _9090 * _9090;
                    float2 _9221 = spvUnpackHalf2x16(_8820);
                    float _9222 = _9221.x;
                    precise float _9223 = (-0.0f) - _9222;
                    float _9225 = asfloat(_9168 ? asuint(((_8987 == 0.0f) || _9188) ? 0.0f : _9186) : 0u);
                    precise float _9226 = _8847 * _9225;
                    bool _9227 = _8847 == 0.0f;
                    bool _9228 = _9225 == 0.0f;
                    uint _9233 = ((_9169 + 31152u) - 31152u) >> 2u;
                    precise float _9238 = _8873 * _9225;
                    bool _9239 = _8873 == 0.0f;
                    float _9242 = mad(_9215, _9094, mad(_9133, 2.0f, -1.0f));
                    float _9243 = mad(_9094, mad(spvUnpackHalf2x16(_8820 >> 16u).x, 1.0f, _9223), _9222);
                    uint _9245 = ((_9169 + 31184u) - 31152u) >> 2u;
                    float _9251 = asfloat(_9168 ? asuint(((_8955 == 0.0f) || _9188) ? 0.0f : _9192) : 0u);
                    float _9255 = mad(_9217, asfloat(_106[(_9181 > 67u) ? 67u : _9181]), asfloat(_106[(_9175 > 67u) ? 67u : _9175]));
                    precise float _9256 = 1.0f / ((((953267991u | _2213) & 2147483647u) == 0u) ? asfloat(953267991u & _2213) : max(9.9999997473787516355514526367188e-05f, _2212));
                    precise float _9258 = _9216 * _9243;
                    bool _9260 = _9243 == 0.0f;
                    float _9263 = asfloat(_9168 ? asuint(((_9019 == 0.0f) || _9188) ? 0.0f : _9200) : 0u);
                    precise float _9265 = _9255 * _9090;
                    float _9269 = _9265;
                    precise float _9270 = _8829 * _9094;
                    float _9274 = ((_8829 == 0.0f) || (_9094 == 0.0f)) ? 0.0f : _9270;
                    precise float _9276 = _9242 * _9243;
                    precise float _9280 = _9217 * _9217;
                    precise float _9281 = _8882 * _8838;
                    bool _9282 = _8882 == 0.0f;
                    bool _9283 = _8838 == 0.0f;
                    float _9286 = mad(mad(_8856, _9263, mad(_8838, _9251, (_9227 || _9228) ? 0.0f : _9226)), _9274, ((_9216 == 0.0f) || _9260) ? 0.0f : _9258);
                    precise float _9287 = _9269 * _9256;
                    float _9291 = ((_9269 == 0.0f) || (_9256 == 0.0f)) ? 0.0f : _9287;
                    float _9292 = mad(mad(_8882, _9263, mad(_8864, _9251, (_9239 || _9228) ? 0.0f : _9238)), _9274, ((_9242 == 0.0f) || _9260) ? 0.0f : _9276);
                    float _9293 = asfloat(_106[(_9233 > 67u) ? 67u : _9233]);
                    precise float _9294 = _9293 * _9217;
                    precise float _9299 = _8873 * _8856;
                    bool _9300 = _8856 == 0.0f;
                    precise float _9303 = _8864 * _8847;
                    bool _9304 = _8864 == 0.0f;
                    precise float _9307 = _9291 * _9286;
                    bool _9308 = _9291 == 0.0f;
                    bool _9309 = _9286 == 0.0f;
                    float _9311 = (_9308 || _9309) ? 0.0f : _9307;
                    precise float _9312 = _9291 * _9292;
                    bool _9313 = _9292 == 0.0f;
                    float _9315 = (_9308 || _9313) ? 0.0f : _9312;
                    float _9317 = mad(asfloat(_106[(_9245 > 67u) ? 67u : _9245]), _9280, _9294);
                    precise float _9318 = (-0.0f) - (_9299);
                    float _9319 = mad(_8882, _8847, _9318);
                    precise float _9320 = (-0.0f) - (_9281);
                    float _9321 = mad(_8864, _8856, _9320);
                    float _9322 = mad(_9311, _9311, 1.0f);
                    float _9323 = mad(_9315, _9315, 1.0f);
                    precise float _9324 = 1.0f / _9311;
                    precise float _9325 = _9317 * _9286;
                    bool _9326 = _9317 == 0.0f;
                    float _9328 = (_9326 || _9309) ? 0.0f : _9325;
                    precise float _9329 = _9317 * _9292;
                    float _9331 = (_9326 || _9313) ? 0.0f : _9329;
                    precise float _9334 = (-0.0f) - (_9303);
                    float _9335 = mad(_8873, _8838, _9334);
                    precise float _9338 = _8838 * _9328;
                    bool _9339 = _9328 == 0.0f;
                    precise float _9342 = _8847 * _9328;
                    precise float _9345 = _8864 * _9331;
                    bool _9346 = _9331 == 0.0f;
                    precise float _9350 = _9328 * _9324;
                    float _9353 = (_9339 || (_9324 == 0.0f)) ? 0.0f : _9350;
                    precise float _9354 = _8856 * _9328;
                    precise float _9357 = 1.0f / _9315;
                    precise float _9358 = (-1.0f) + sqrt(_9322);
                    precise float _9359 = (-1.0f) + sqrt(_9323);
                    precise float _9360 = _9353 * _9358;
                    float _9366 = rsqrt(_9322);
                    precise float _9367 = _8873 * _9331;
                    precise float _9370 = _9331 * _9357;
                    float _9373 = (_9346 || (_9357 == 0.0f)) ? 0.0f : _9370;
                    precise float _9377 = _8882 * _9331;
                    float _9380 = rsqrt(_9323);
                    precise float _9381 = _9373 * _9359;
                    float _9387 = asfloat((0.001000000047497451305389404296875f < abs(_9311)) ? asuint(((_9353 == 0.0f) || (_9358 == 0.0f)) ? 0.0f : _9360) : 0u);
                    precise float _9388 = (-0.0f) - ((_9283 || _9339) ? 0.0f : _9338);
                    float _9389 = mad(_9387, _9319, _9388);
                    precise float _9390 = (-0.0f) - ((_9300 || _9339) ? 0.0f : _9354);
                    float _9391 = mad(_9387, _9335, _9390);
                    precise float _9392 = (-0.0f) - ((_9227 || _9339) ? 0.0f : _9342);
                    float _9393 = mad(_9387, _9321, _9392);
                    precise float _9395 = _9389 * _9366;
                    bool _9397 = _9366 == 0.0f;
                    precise float _9400 = _9393 * _9366;
                    float _9404 = asfloat((0.001000000047497451305389404296875f < abs(_9315)) ? asuint(((_9373 == 0.0f) || (_9359 == 0.0f)) ? 0.0f : _9381) : 0u);
                    precise float _9405 = (-0.0f) - ((_9304 || _9346) ? 0.0f : _9345);
                    precise float _9407 = (-0.0f) - ((_9239 || _9346) ? 0.0f : _9367);
                    float _9408 = mad(_9404, _9321, _9407);
                    precise float _9410 = (-0.0f) - ((_9282 || _9346) ? 0.0f : _9377);
                    precise float _9412 = _9391 * _9366;
                    precise float _9416 = (-0.0f) - mad(_9404, _9319, _9405);
                    precise float _9417 = (-0.0f) - (((_9389 == 0.0f) || _9397) ? 0.0f : _9395);
                    float _9418 = mad(_9416, _9380, _9417);
                    precise float _9419 = (-0.0f) - _9408;
                    precise float _9420 = (-0.0f) - (((_9393 == 0.0f) || _9397) ? 0.0f : _9400);
                    float _9421 = mad(_9419, _9380, _9420);
                    precise float _9422 = (-0.0f) - mad(_9404, _9335, _9410);
                    precise float _9423 = (-0.0f) - (((_9391 == 0.0f) || _9397) ? 0.0f : _9412);
                    float _9424 = mad(_9422, _9380, _9423);
                    precise float _9425 = _6388 - _9418;
                    precise float _9426 = _6385 - _9421;
                    precise float _9427 = _6391 - _9424;
                    _9434 = asuint(mad(_9426, _5970, _9421));
                    _9435 = asuint(mad(_9425, _5970, _9418));
                    _9436 = asuint(mad(_9427, _5970, _9424));
                    _9437 = asuint(_9408);
                    _9438 = asuint(_9335);
                    _9439 = asuint(_9064);
                    _9440 = _8726;
                    _9441 = _8727;
                    _9442 = _8728;
                    _9443 = _8729;
                    _9444 = _8730;
                    _9445 = _8731;
                    _9446 = _8732;
                    _9447 = _8733;
                    _9448 = _8734;
                    _9449 = _8735;
                }
                else
                {
                    _9434 = asuint(_6385);
                    _9435 = asuint(_6388);
                    _9436 = asuint(_6391);
                    _9437 = asuint(_6381);
                    _9438 = asuint(_6367);
                    _9439 = asuint(_6212);
                    _9440 = _6171;
                    _9441 = _6160;
                    _9442 = _6179;
                    _9443 = _6148;
                    _9444 = _5757;
                    _9445 = _5758;
                    _9446 = _5759;
                    _9447 = _5760;
                    _9448 = _5803;
                    _9449 = _6112;
                }
                uint _9457 = (12616645u * ((asuint(_4875) << 8u) >> 8u)) + 1013904223u;
                uint _9461 = (((_1119 << 8u) >> 8u) * 12616645u) + 1013904223u;
                precise float _9462 = _4797 * _4797;
                float _9463 = asfloat(_1120);
                float _9464 = mad(_1860, _9463, _5895);
                uint _9465 = asuint(_9464);
                uint _9469 = (_9461 << 8u) >> 8u;
                uint _9471 = (((_9457 << 8u) >> 8u) * _9469) + ((12616645u * ((asuint(_4855) << 8u) >> 8u)) + 1013904223u);
                uint _9474 = (_9471 << 8u) >> 8u;
                uint _9476 = (_9474 * _9469) + _9457;
                float _9478 = mad(_4816, _4816, mad(_4788, _4788, _9462));
                uint _9479 = asuint(_9478);
                uint _9483 = (_9474 * ((_9476 << 8u) >> 8u)) + _9461;
                uint _9487 = (_9476 >> 12u) ^ _9476;
                uint _9488 = (_9483 >> 12u) ^ _9483;
                uint _9492 = (_9488 << 8u) >> 8u;
                uint _9494 = (((_9487 << 8u) >> 8u) * _9492) + ((_9471 >> 12u) ^ _9471);
                uint _9496 = (_9494 << 8u) >> 8u;
                uint _9498 = (_9496 * _9492) + _9487;
                uint _9503 = (_9498 << 8u) >> 8u;
                uint _9507 = (12616645u * _9503) + 1013904223u;
                float _9509 = float(16777215u & _9494);
                uint _9513 = (12616645u * ((((_9496 * _9503) + _9488) << 8u) >> 8u)) + 1013904223u;
                float _9514 = float(16777215u & _9498);
                uint _9518 = (_9513 << 8u) >> 8u;
                uint _9520 = (((_9507 << 8u) >> 8u) * _9518) + ((12616645u * _9496) + 1013904223u);
                uint _9522 = (_9520 << 8u) >> 8u;
                uint _9524 = (_9522 * _9518) + _9507;
                uint _9529 = (_9522 * ((_9524 << 8u) >> 8u)) + _9513;
                precise float _9532 = 5.9604644775390625e-08f * _9514;
                float _9534 = _9532;
                uint _9536 = (_9524 >> 12u) ^ _9524;
                precise float _9537 = 0.00999999977648258209228515625f * _1824;
                float _9539 = _9537;
                uint _9544 = (((_9529 >> 12u) ^ _9529) << 8u) >> 8u;
                uint _9546 = (((_9536 << 8u) >> 8u) * _9544) + ((_9520 >> 12u) ^ _9520);
                float _9555 = mad(1.1920928955078125e-07f, float(16777215u & _9546), -1.0f);
                float _9556 = mad(1.1920928955078125e-07f, float(16777215u & ((((_9546 << 8u) >> 8u) * _9544) + _9536)), -1.0f);
                precise float _9557 = _9556 * _9556;
                float _9559 = rsqrt(mad(_9555, _9555, _9557));
                precise float _9560 = 0.00999999977648258209228515625f * _1823;
                float _9562 = _9560;
                precise float _9563 = _9562 * _9464;
                bool _9565 = _9464 == 0.0f;
                float _9567 = _9563;
                precise float _9568 = 5.9604644775390625e-08f * _9509;
                float _9570 = _9568;
                precise float _9571 = _9555 * _9559;
                bool _9573 = _9559 == 0.0f;
                float _9575 = ((_9555 == 0.0f) || _9573) ? 0.0f : _9571;
                uint _9576 = asuint(_9575);
                precise float _9577 = _9556 * _9559;
                float _9580 = ((_9556 == 0.0f) || _9573) ? 0.0f : _9577;
                uint _9581 = asuint(_9580);
                precise float _9582 = _9539 * _9464;
                float _9585 = _9582;
                float _9587 = mad(_9575, _9567, _9570);
                float _9588 = mad(_9580, _9567, _9534);
                float _9589 = mad(_9575, _9585, _9570);
                float _9590 = mad(_9580, _9585, _9534);
                uint _9591 = 0u;
                uint _9593 = _9479;
                uint _9595 = _9576;
                uint _9597 = _9581;
                uint _9592;
                uint _9594;
                uint _9596;
                uint _9598;
                bool _9626;
                for (;;)
                {
                    uint _9599 = WaveReadLaneFirst(_5744);
                    uint _9600 = WaveReadLaneFirst(_5745);
                    uint _9601 = WaveReadLaneFirst(_5746);
                    uint _9602 = WaveReadLaneFirst(_5747);
                    bool _9607 = (uint64_t(_9599) | (uint64_t(_9600) << 32ull)) == _6017;
                    bool _9612 = (uint64_t(_9601) | (uint64_t(_9602) << 32ull)) == _6026;
                    bool _9613 = _9612 && _9607;
                    float4 _9615 = heap_Texture2D_float4(_6038).SampleLevel(heap_sampler(_6041), float2(_9587, _9588), 0.0f);
                    _9594 = _9613 ? asuint(_9615.x) : _9593;
                    _9596 = _9613 ? asuint(_9615.y) : _9595;
                    _9598 = _9613 ? asuint(_9615.z) : _9597;
                    _9592 = _9591 + 1u;
                    _9626 = (_9612 ? (!_9607) : true) && (_9592 < 1048576u);
                    if (_9626)
                    {
                        _9591 = _9592;
                        _9593 = _9594;
                        _9595 = _9596;
                        _9597 = _9598;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                float _9627 = asfloat(_9594);
                float _9629 = asfloat(_9596);
                float _9631 = asfloat(_9598);
                uint _9633 = 0u;
                uint _9635 = _9465;
                uint _9637 = _9437;
                uint _9639 = _9438;
                uint _9634;
                uint _9636;
                uint _9638;
                uint _9640;
                bool _9668;
                for (;;)
                {
                    uint _9641 = WaveReadLaneFirst(_5744);
                    uint _9642 = WaveReadLaneFirst(_5745);
                    uint _9643 = WaveReadLaneFirst(_5746);
                    uint _9644 = WaveReadLaneFirst(_5747);
                    bool _9649 = (uint64_t(_9641) | (uint64_t(_9642) << 32ull)) == _6017;
                    bool _9654 = (uint64_t(_9643) | (uint64_t(_9644) << 32ull)) == _6026;
                    bool _9655 = _9654 && _9649;
                    float4 _9657 = heap_Texture2D_float4(_6038).SampleLevel(heap_sampler(_6041), float2(_9589, _9590), 0.0f);
                    _9636 = _9655 ? asuint(_9657.x) : _9635;
                    _9638 = _9655 ? asuint(_9657.y) : _9637;
                    _9640 = _9655 ? asuint(_9657.z) : _9639;
                    _9634 = _9633 + 1u;
                    _9668 = (_9654 ? (!_9649) : true) && (_9634 < 1048576u);
                    if (_9668)
                    {
                        _9633 = _9634;
                        _9635 = _9636;
                        _9637 = _9638;
                        _9639 = _9640;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                precise float _9669 = _1822 - _1821;
                precise float _9670 = sqrt(_9478) - _1821;
                precise float _9671 = 1.0f / _9669;
                uint _9672 = asuint(_9671);
                precise float _9673 = _9670 * _9671;
                float _9678 = clamp(((_9670 == 0.0f) || (_9671 == 0.0f)) ? 0.0f : _9673, 0.0f, 1.0f);
                uint _9679 = 0u;
                uint _9681 = _9672;
                uint _9680;
                uint _9682;
                bool _9705;
                for (;;)
                {
                    uint _9683 = WaveReadLaneFirst(_5740);
                    uint _9684 = WaveReadLaneFirst(_5741);
                    uint _9685 = WaveReadLaneFirst(_5742);
                    uint _9686 = WaveReadLaneFirst(_5743);
                    bool _9691 = (uint64_t(_9683) | (uint64_t(_9684) << 32ull)) == _5929;
                    bool _9696 = (uint64_t(_9685) | (uint64_t(_9686) << 32ull)) == _5938;
                    _9682 = (_9696 && _9691) ? asuint(heap_Texture1D_float4(_5950).SampleLevel(heap_sampler(_5953), _9678, 0.0f).y) : _9681;
                    _9680 = _9679 + 1u;
                    _9705 = (_9696 ? (!_9691) : true) && (_9680 < 1048576u);
                    if (_9705)
                    {
                        _9679 = _9680;
                        _9681 = _9682;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                float _9706 = asfloat(_9682);
                precise float _9707 = _9706 * _5970;
                float _9712 = clamp(((_9706 == 0.0f) || (_5970 == 0.0f)) ? 0.0f : _9707, 0.0f, 1.0f);
                precise float _9714 = asfloat(_9638) - _9629;
                precise float _9715 = _9714 * 2.0f;
                precise float _9717 = asfloat(_9636) - _9627;
                precise float _9718 = _9717 * 2.0f;
                precise float _9719 = 0.00999999977648258209228515625f * _9463;
                float _9721 = _9719;
                precise float _9723 = asfloat(_9640) - _9631;
                precise float _9724 = _9723 * 2.0f;
                precise float _9725 = _1859 - _1858;
                float _9726 = mad(_9712, _9715, mad(_9629, 2.0f, -1.0f));
                float _9727 = mad(_9712, _9718, mad(_9627, 2.0f, -1.0f));
                float _9728 = mad(_9712, _9724, mad(_9631, 2.0f, -1.0f));
                precise float _9729 = _9721 * _9726;
                bool _9730 = _9721 == 0.0f;
                float _9733 = (_9730 || (_9726 == 0.0f)) ? 0.0f : _9729;
                precise float _9734 = _9721 * _9727;
                float _9737 = (_9730 || (_9727 == 0.0f)) ? 0.0f : _9734;
                precise float _9738 = _9721 * _9728;
                float _9741 = (_9730 || (_9728 == 0.0f)) ? 0.0f : _9738;
                precise float _9743 = _1844 - _1843;
                precise float _9744 = _1842 - _1841;
                float _9745 = mad(_9712, _9743, _1843);
                float _9746 = mad(_9712, _9744, _1841);
                float _9747 = mad(_9712, _9725, _1858);
                precise float _9748 = _9733 * _9745;
                float _9752 = ((_9733 == 0.0f) || (_9745 == 0.0f)) ? 0.0f : _9748;
                precise float _9753 = _9737 * _9746;
                float _9757 = ((_9737 == 0.0f) || (_9746 == 0.0f)) ? 0.0f : _9753;
                precise float _9758 = _9741 * _9747;
                float _9762 = ((_9741 == 0.0f) || (_9747 == 0.0f)) ? 0.0f : _9758;
                _19109 = asuint(mad(_9762, _1693, mad(_9757, _1701, mad(_9752, _1737, asfloat(_9434)))));
                _19110 = asuint(mad(_9762, _1700, mad(_9757, _1708, mad(_9752, _1729, asfloat(_9435)))));
                _19111 = asuint(mad(_9762, _1707, mad(_9757, _1694, mad(_9752, _1733, asfloat(_9436)))));
                _19112 = asuint(_9741);
                _19113 = _9439;
                _19114 = _9440;
                _19115 = _9441;
                _19116 = _9442;
                _19117 = _9443;
                _19118 = _9444;
                _19119 = _9445;
                _19120 = _9446;
                _19121 = _9447;
                _19122 = _9448;
                _19123 = _9449;
                _19265 = true;
            }
            else
            {
                _19109 = _1797;
                _19110 = _1797;
                _19111 = _1797;
                _19112 = _1797;
                _19113 = _1797;
                _19114 = _1797;
                _19115 = _1797;
                _19116 = _1797;
                _19117 = _1797;
                _19118 = _1797;
                _19119 = _1797;
                _19120 = _1797;
                _19121 = _1797;
                _19122 = _1797;
                _19123 = _1797;
                _19265 = false;
            }
            _9778 = _19109;
            _9779 = _19110;
            _9780 = _19111;
            _9781 = _19112;
            _9782 = _19113;
            _9783 = _19114;
            _9784 = _19115;
            _9785 = _19116;
            _9786 = _19117;
            _9787 = _19118;
            _9788 = _19119;
            _9789 = _19120;
            _9790 = _19121;
            _9791 = _19122;
            _9792 = _19123;
            _19261 = _19260;
            _18909 = _19265;
        }
        bool _18907;
        uint _18925;
        uint _18927;
        uint _18929;
        uint _18931;
        uint _18933;
        uint _18935;
        uint _18937;
        uint _18939;
        uint _18941;
        uint _18943;
        uint _18945;
        uint _18947;
        uint _18949;
        uint _18951;
        uint _18953;
        uint _18955;
        uint _18957;
        uint _18959;
        uint _18961;
        uint _18963;
        uint _18965;
        uint _18967;
        uint _18969;
        uint _18971;
        uint _18973;
        uint _18975;
        uint _18977;
        uint _18979;
        uint _18981;
        uint _18983;
        uint _18985;
        uint _18987;
        uint _18989;
        uint _18991;
        if (_18909)
        {
            float _9794 = asfloat(_787);
            precise float _9795 = asfloat(_9780) + _9794;
            float _9797 = asfloat(_789);
            precise float _9798 = asfloat(_9779) + _9797;
            float _9800 = asfloat(_788);
            precise float _9801 = asfloat(_9778) + _9800;
            uint _9815;
            if (_1871)
            {
                _9815 = 4294967295u;
            }
            else
            {
                uint _9802 = _1651 + 72u;
                uint _9803 = _9802 + _1762;
                _9815 = ((1u & asuint(asfloat(heap_ByteAddressBuffer(_1752).Load<uint>((min(((_9803 < _1762) ? _9802 : _9803), 2147483584u) >> 2u) * 4 + 0)))) == 1u) ? 4294967295u : 0u;
            }
            bool _9816 = 4294967295u == _9815;
            uint _9817 = _9816 ? 0u : _1650;
            uint _9818 = _9816 ? 0u : asuint(_1868);
            uint _17628;
            uint _17629;
            uint _17630;
            bool _18917;
            bool _19264;
            if (_9816)
            {
                _17628 = _9817;
                _17629 = _9818;
                _17630 = _9816 ? 0u : _9781;
                _19264 = _19261;
                _18917 = true;
            }
            else
            {
                uint _9822 = min((_1263 + 192u), 2147483584u) >> 2u;
                float3 _9832 = asfloat(heap_ByteAddressBuffer(_1264).Load3(_9822 * 4 + 0));
                float _9833 = _9832.x;
                float _9834 = _9832.y;
                float _9835 = _9832.z;
                uint _9844 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 2368u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _9846 = (_9844 >> 31u) != 0u;
                uint _9849 = min((_9846 ? 606783u : _9844), 999999u);
                uint _9859 = _9846 ? (_9844 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_9844, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _9865 = 4u + _9859;
                precise float _9873 = _1567 - _9833;
                precise float _9874 = _1586 - _9834;
                precise float _9875 = _9873 - asfloat(heap_ByteAddressBuffer(_9849).Load<uint>((min(_9859, 2147483584u) >> 2u) * 4 + 0));
                precise float _9876 = _9874 - asfloat(heap_ByteAddressBuffer(_9849).Load<uint>((min(((_9865 < _9859) ? 4u : _9865), 2147483584u) >> 2u) * 4 + 0));
                precise float _9877 = 0.001953125f * _9875;
                float _9879 = _9877;
                precise float _9880 = 0.001953125f * _9876;
                float _9882 = _9880;
                uint _9927;
                if ((0.0f <= _9882) ? (!(0.0f <= _9879)) : true)
                {
                    _9927 = 0u;
                }
                else
                {
                    uint _19108;
                    if ((2.0f > _9882) ? (!(2.0f > _9879)) : true)
                    {
                        _19108 = 0u;
                    }
                    else
                    {
                        float _9893 = frac(_9879);
                        float _9899 = frac(_9882);
                        precise float _9902 = 1.0f - ((_9899 >= 1.0f) ? 0.999999940395355224609375f : _9899);
                        uint _9903 = 8u + (((uint(_9882) << 1u) + uint(_9879)) << 2u);
                        uint _9904 = _9903 + _9859;
                        _19108 = asuint(heap_nu_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_9849).Load<uint>((min(((_9904 < _9859) ? _9903 : _9904), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler_nu(min(65u, 2047u)), float2((_9893 >= 1.0f) ? 0.999999940395355224609375f : _9893, _9902), 0.0f).y);
                    }
                    _9927 = _19108;
                }
                float _9928 = asfloat(_9818);
                uint _9938 = asuint(asfloat(table_lists.Load<uint>((min((((_148 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _9940 = (_9938 >> 31u) != 0u;
                uint _9943 = min((_9940 ? 606783u : _9938), 999999u);
                uint _9953 = _9940 ? (_9938 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_9938, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _9954 = 84u + _9953;
                uint _9962 = 88u + _9953;
                uint _9970 = 92u + _9953;
                precise float _9978 = _1590 - asfloat(heap_ByteAddressBuffer(_9943).Load<uint>((min(((_9970 < _9953) ? 92u : _9970), 2147483584u) >> 2u) * 4 + 0));
                precise float _9979 = _1586 - asfloat(heap_ByteAddressBuffer(_9943).Load<uint>((min(((_9962 < _9953) ? 88u : _9962), 2147483584u) >> 2u) * 4 + 0));
                precise float _9980 = _1567 - asfloat(heap_ByteAddressBuffer(_9943).Load<uint>((min(((_9954 < _9953) ? 84u : _9954), 2147483584u) >> 2u) * 4 + 0));
                uint _10014;
                if (0.0f >= _9928)
                {
                    _10014 = 1065353216u;
                }
                else
                {
                    precise float _9981 = _9979 * _9979;
                    precise float _9985 = sqrt(mad(_9978, _9978, mad(_9980, _9980, _9981))) - _9928;
                    precise float _9986 = (-0.0f) - _9985;
                    precise float _9987 = _9986 * _1778;
                    precise float _9992 = (((_9986 == 0.0f) || (_1778 == 0.0f)) ? 0.0f : _9987) + 1.0f;
                    precise float _10012 = 1.0f - heap_Texture1D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_148 + 288u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(_9992, 0.0f, 1.0f), 0.0f).z;
                    _10014 = asuint(_10012);
                }
                uint _10022 = asuint(asfloat(table_lists.Load<uint>((min(((_148 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _10024 = (_10022 >> 31u) != 0u;
                uint _10027 = min((_10024 ? 606783u : _10022), 999999u);
                uint _10029;
                heap_ByteAddressBuffer(_10027).GetDimensions(_10029);
                _10029 = (_10029 - 0) / 4;
                uint _10039 = _10024 ? (_10022 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_10022, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _10043 = ((max((_10029 * 4u), _10039) - _10039) / 80u) + 4294967295u;
                uint _10044 = _10043 * 80u;
                uint _10045 = 40u + _228;
                uint _10054 = _10044 + _10039;
                uint _10062 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_10054 < _10039) ? _10044 : _10054), 2147483584u) >> 2u) * 4 + 0)));
                uint _10071 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _10073 = (_10071 >> 31u) != 0u;
                uint _10076 = min((_10073 ? 606783u : _10071), 999999u);
                uint _10086 = _10073 ? (_10071 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_10071, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _10087 = 772u + _10086;
                float _10095 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10087 < _10086) ? 772u : _10087), 2147483584u) >> 2u) * 4 + 0));
                uint _10096 = 820u + _10086;
                uint _10105 = asuint(asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10096 < _10086) ? 820u : _10096), 2147483584u) >> 2u) * 4 + 0)));
                uint _10106 = asuint(asfloat(heap_ByteAddressBuffer(_210).Load<uint>((min(((_10045 < _228) ? 40u : _10045), 2147483584u) >> 2u) * 4 + 0))) & 1u;
                uint _10107 = _10062 >> 16u;
                bool _10108 = _10106 == 0u;
                float _10111 = mad(spvUnpackHalf2x16(_10107).x, 0.800000011920928955078125f, 0.0f);
                bool _10112 = _10106 == 1u;
                precise float _10113 = _10095 * _1803;
                bool _10115 = _1803 == 0.0f;
                float _10117 = _10113;
                bool _10121 = (1u & (_10105 >> 2u)) == 1u;
                precise float _10125 = mad(_10111, _1525, _1567) - _9833;
                precise float _10127 = mad(_10111, _1527, _1590) - _9835;
                precise float _10130 = mad(_10111, _1526, _1586) - _9834;
                float2 _10132 = spvUnpackHalf2x16(_10107 & 65535u);
                float _10133 = _10132.x;
                uint _10134 = asuint(_10133);
                bool _10135 = _10112 && _1863;
                uint _10570;
                uint _10571;
                uint _10572;
                uint _10573;
                uint _10574;
                if (_10135)
                {
                    _10570 = 0u;
                    _10571 = 0u;
                    _10572 = 0u;
                    _10573 = 0u;
                    _10574 = 0u;
                }
                else
                {
                    uint _19091;
                    uint _19095;
                    uint _19099;
                    uint _19103;
                    uint _19107;
                    if (_10121)
                    {
                        uint _10396 = 1168u + _10086;
                        uint _10405 = 1172u + _10086;
                        uint _10414 = 1176u + _10086;
                        uint _10423 = 1204u + _10086;
                        float _10431 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10423 < _10086) ? 1204u : _10423), 2147483584u) >> 2u) * 4 + 0));
                        uint _10432 = 1208u + _10086;
                        float _10440 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10432 < _10086) ? 1208u : _10432), 2147483584u) >> 2u) * 4 + 0));
                        uint _10441 = 1212u + _10086;
                        float _10449 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10441 < _10086) ? 1212u : _10441), 2147483584u) >> 2u) * 4 + 0));
                        uint _10450 = 1220u + _10086;
                        float _10458 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10450 < _10086) ? 1220u : _10450), 2147483584u) >> 2u) * 4 + 0));
                        precise float _10459 = _10125 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10396 < _10086) ? 1168u : _10396), 2147483584u) >> 2u) * 4 + 0));
                        precise float _10460 = _10130 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10405 < _10086) ? 1172u : _10405), 2147483584u) >> 2u) * 4 + 0));
                        precise float _10461 = _10127 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10414 < _10086) ? 1176u : _10414), 2147483584u) >> 2u) * 4 + 0));
                        precise float _10462 = _10431 * _10459;
                        float _10466 = _10462;
                        precise float _10467 = _10440 * _10460;
                        float _10471 = _10467;
                        precise float _10472 = _10449 * _10461;
                        float _10476 = _10472;
                        precise float _10477 = _10458 * _10466;
                        bool _10478 = _10458 == 0.0f;
                        float _10482 = mad(_10466, _10458, -0.5f);
                        precise float _10484 = _10458 * _10471;
                        float _10488 = mad(_10471, _10458, -0.5f);
                        precise float _10490 = _10458 * _10476;
                        float _10494 = mad(_10476, _10458, -0.5f);
                        uint _10498 = 2147483647u & asuint(_10482);
                        uint _10501 = 2147483647u & asuint(_10488);
                        uint _10504 = 2147483647u & asuint(_10494);
                        uint _19090;
                        uint _19094;
                        uint _19098;
                        uint _19102;
                        uint _19106;
                        if ((abs(_10494) <= 0.5f) ? ((abs(_10488) <= 0.5f) ? (!(abs(_10482) <= 0.5f)) : true) : true)
                        {
                            _19090 = 0u;
                            _19094 = 0u;
                            _19098 = 0u;
                            _19102 = 0u;
                            _19106 = 0u;
                        }
                        else
                        {
                            float _10517 = (((_10498 | _10501) & 2147483647u) == 0u) ? asfloat(_10498 & _10501) : max(asfloat(_10498), asfloat(_10501));
                            uint _10519 = asuint(_10517);
                            precise float _10526 = (-0.5f) + ((((_10519 | _10504) & 2147483647u) == 0u) ? asfloat(_10519 & _10504) : max(_10517, asfloat(_10504)));
                            precise float _10527 = (-10.0f) * _10526;
                            float4 _10549 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4000u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_10477, _10484, _10490), 0.0f);
                            float _10557 = _10549.w;
                            precise float _10558 = _10557 * _10117;
                            _19090 = asuint(_10549.x);
                            _19094 = asuint(_10549.y);
                            _19098 = asuint(_10549.z);
                            _19102 = asuint(clamp(_10558, 0.0f, 1.0f));
                            _19106 = asuint(clamp(_10527, 0.0f, 1.0f));
                        }
                        _19091 = _19090;
                        _19095 = _19094;
                        _19099 = _19098;
                        _19103 = _19102;
                        _19107 = _19106;
                    }
                    else
                    {
                        uint _10136 = 976u + _10086;
                        uint _10145 = 980u + _10086;
                        uint _10154 = 984u + _10086;
                        uint _10163 = 1012u + _10086;
                        float _10171 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10163 < _10086) ? 1012u : _10163), 2147483584u) >> 2u) * 4 + 0));
                        uint _10172 = 1016u + _10086;
                        float _10180 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10172 < _10086) ? 1016u : _10172), 2147483584u) >> 2u) * 4 + 0));
                        uint _10181 = 1020u + _10086;
                        float _10189 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10181 < _10086) ? 1020u : _10181), 2147483584u) >> 2u) * 4 + 0));
                        uint _10190 = 1028u + _10086;
                        float _10198 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10190 < _10086) ? 1028u : _10190), 2147483584u) >> 2u) * 4 + 0));
                        precise float _10199 = _10125 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10136 < _10086) ? 976u : _10136), 2147483584u) >> 2u) * 4 + 0));
                        precise float _10200 = _10130 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10145 < _10086) ? 980u : _10145), 2147483584u) >> 2u) * 4 + 0));
                        precise float _10201 = _10127 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10154 < _10086) ? 984u : _10154), 2147483584u) >> 2u) * 4 + 0));
                        precise float _10202 = _10171 * _10199;
                        float _10206 = _10202;
                        precise float _10207 = _10180 * _10200;
                        float _10211 = _10207;
                        precise float _10212 = _10189 * _10201;
                        float _10216 = _10212;
                        float _10217 = mad(_10206, _10198, -0.5f);
                        float _10219 = mad(_10211, _10198, -0.5f);
                        float _10221 = mad(_10216, _10198, -0.5f);
                        precise float _10223 = _10198 * _10216;
                        bool _10224 = _10198 == 0.0f;
                        float _10227 = _10223;
                        precise float _10234 = _10198 * _10211;
                        float _10237 = _10234;
                        precise float _10238 = _10198 * _10206;
                        float _10241 = _10238;
                        uint _10242 = 2147483647u & asuint(_10221);
                        uint _10243 = 2147483647u & asuint(_10219);
                        uint _10244 = 2147483647u & asuint(_10217);
                        uint _19089;
                        uint _19093;
                        uint _19097;
                        uint _19101;
                        uint _19105;
                        if ((abs(_10221) <= 0.5f) ? ((abs(_10219) <= 0.5f) ? (!(abs(_10217) <= 0.5f)) : true) : true)
                        {
                            _19089 = 0u;
                            _19093 = 0u;
                            _19097 = 0u;
                            _19101 = 0u;
                            _19105 = 0u;
                        }
                        else
                        {
                            float _10257 = (((_10244 | _10243) & 2147483647u) == 0u) ? asfloat(_10244 & _10243) : max(asfloat(_10244), asfloat(_10243));
                            uint _10259 = asuint(_10257);
                            precise float _10266 = (-0.5f) + ((((_10259 | _10242) & 2147483647u) == 0u) ? asfloat(_10259 & _10242) : max(_10257, asfloat(_10242)));
                            precise float _10267 = (-5.0f) * _10266;
                            uint _10271 = asuint(clamp(_10267, 0.0f, 1.0f));
                            uint _19088;
                            uint _19092;
                            uint _19096;
                            uint _19100;
                            uint _19104;
                            if (((1u & (_10105 >> 1u)) == 1u) ? (!(0.0f < _10117)) : true)
                            {
                                float4 _10383 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4320u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_10241, _10237, _10227), 0.0f);
                                _19088 = asuint(_10383.x);
                                _19092 = asuint(_10383.y);
                                _19096 = asuint(_10383.z);
                                _19100 = 0u;
                                _19104 = _10271;
                            }
                            else
                            {
                                uint _10287 = min(64u, 2047u);
                                float4 _10291 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4320u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_10287), float3(_10241, _10237, _10227), 0.0f);
                                float _10293 = _10291.x;
                                float _10295 = _10291.y;
                                float _10297 = _10291.z;
                                uint _10315 = 776u + _10086;
                                uint _10324 = 1052u + _10086;
                                precise float _10333 = 2.0f - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10315 < _10086) ? 776u : _10315), 2147483584u) >> 2u) * 4 + 0));
                                precise float _10334 = 1.0f / asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10324 < _10086) ? 1052u : _10324), 2147483584u) >> 2u) * 4 + 0));
                                precise float _10335 = _10295 * _10295;
                                precise float _10339 = 1.0f - heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3456u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_10287), float3(_10241, _10237, _10227), 0.0f).x;
                                precise float _10340 = (-0.0f) - sqrt(mad(_10297, _10297, mad(_10293, _10293, _10335)));
                                float _10341 = mad(_10340, _10334, _10333);
                                float _10343 = log2(_10339);
                                float _10344 = min(_10341, 0.001000000047497451305389404296875f);
                                precise float _10352 = 1.0f / (((asuint(_10341) & 2147483647u) > 2139095040u) ? min(_10344, 1.0f) : max(_10344, min(max(_10341, 0.001000000047497451305389404296875f), 1.0f)));
                                precise float _10353 = _10343 * _10352;
                                precise float _10359 = 1.0f - exp2(((_10343 == 0.0f) || (_10352 == 0.0f)) ? 0.0f : _10353);
                                precise float _10360 = _10359 * _10117;
                                _19088 = asuint(_10293);
                                _19092 = asuint(_10295);
                                _19096 = asuint(_10297);
                                _19100 = asuint(clamp(((_10359 == 0.0f) || (_10117 == 0.0f)) ? 0.0f : _10360, 0.0f, 1.0f));
                                _19104 = _10271;
                            }
                            _19089 = _19088;
                            _19093 = _19092;
                            _19097 = _19096;
                            _19101 = _19100;
                            _19105 = _19104;
                        }
                        _19091 = _19089;
                        _19095 = _19093;
                        _19099 = _19097;
                        _19103 = _19101;
                        _19107 = _19105;
                    }
                    _10570 = _19091;
                    _10571 = _19095;
                    _10572 = _19099;
                    _10573 = _19103;
                    _10574 = _19107;
                }
                float _10575 = asfloat(_10573);
                bool _10577 = !_1863;
                bool _10578 = _10112 ? _10577 : true;
                uint _10736;
                uint _10737;
                uint _10738;
                uint _10739;
                if ((0.0f < _10575) ? false : _10578)
                {
                    _10736 = _10570;
                    _10737 = _10571;
                    _10738 = _10572;
                    _10739 = _10574;
                }
                else
                {
                    uint _10580 = 972u + _10086;
                    float _10588 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10580 < _10086) ? 972u : _10580), 2147483584u) >> 2u) * 4 + 0));
                    uint _10589 = 1264u + _10086;
                    uint _10598 = 1268u + _10086;
                    uint _10607 = 1272u + _10086;
                    uint _10616 = 1300u + _10086;
                    float _10624 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10616 < _10086) ? 1300u : _10616), 2147483584u) >> 2u) * 4 + 0));
                    uint _10625 = 1304u + _10086;
                    float _10633 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10625 < _10086) ? 1304u : _10625), 2147483584u) >> 2u) * 4 + 0));
                    uint _10634 = 1308u + _10086;
                    float _10642 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10634 < _10086) ? 1308u : _10634), 2147483584u) >> 2u) * 4 + 0));
                    uint _10643 = 1316u + _10086;
                    float _10651 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10643 < _10086) ? 1316u : _10643), 2147483584u) >> 2u) * 4 + 0));
                    precise float _10652 = _10125 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10589 < _10086) ? 1264u : _10589), 2147483584u) >> 2u) * 4 + 0));
                    precise float _10653 = _10127 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10607 < _10086) ? 1272u : _10607), 2147483584u) >> 2u) * 4 + 0));
                    precise float _10654 = _10130 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10598 < _10086) ? 1268u : _10598), 2147483584u) >> 2u) * 4 + 0));
                    precise float _10655 = _10624 * _10652;
                    float _10659 = _10655;
                    precise float _10660 = _10642 * _10653;
                    float _10664 = _10660;
                    precise float _10665 = _10633 * _10654;
                    float _10669 = _10665;
                    precise float _10670 = _10651 * _10659;
                    bool _10671 = _10651 == 0.0f;
                    precise float _10675 = _10651 * _10664;
                    precise float _10679 = _10651 * _10669;
                    float4 _10700 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5632u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_10670, _10679, _10675), 0.0f);
                    float _10702 = _10700.x;
                    float _10703 = _10700.y;
                    float _10704 = _10700.z;
                    precise float _10705 = _10588 * _10704;
                    bool _10706 = _10588 == 0.0f;
                    float _10709 = _10705;
                    precise float _10711 = _10588 * _10703;
                    float _10714 = _10711;
                    precise float _10716 = _10588 * _10702;
                    float _10719 = _10716;
                    uint _19084;
                    uint _19085;
                    uint _19086;
                    if (_10135)
                    {
                        _19084 = asuint(_10719);
                        _19085 = asuint(_10714);
                        _19086 = asuint(_10709);
                    }
                    else
                    {
                        float _10721 = asfloat(_10572);
                        precise float _10722 = _10709 - _10721;
                        float _10723 = asfloat(_10571);
                        precise float _10724 = _10714 - _10723;
                        float _10725 = asfloat(_10570);
                        precise float _10726 = _10719 - _10725;
                        _19084 = asuint(mad(_10726, _10575, _10725));
                        _19085 = asuint(mad(_10724, _10575, _10723));
                        _19086 = asuint(mad(_10722, _10575, _10721));
                    }
                    _10736 = _19084;
                    _10737 = _19085;
                    _10738 = _19086;
                    _10739 = 1065353216u;
                }
                float _10740 = asfloat(_10739);
                bool _10742 = _10108 ? false : _1863;
                uint _11011;
                uint _11012;
                uint _11013;
                uint _11014;
                if ((1.0f > _10740) ? _10742 : true)
                {
                    _11011 = _10736;
                    _11012 = _10737;
                    _11013 = _10738;
                    _11014 = _10739;
                }
                else
                {
                    uint _10744 = 1072u + _10086;
                    uint _10753 = 1076u + _10086;
                    uint _10762 = 1080u + _10086;
                    uint _10771 = 1124u + _10086;
                    float _10779 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10771 < _10086) ? 1124u : _10771), 2147483584u) >> 2u) * 4 + 0));
                    uint _10780 = 1108u + _10086;
                    float _10788 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10780 < _10086) ? 1108u : _10780), 2147483584u) >> 2u) * 4 + 0));
                    uint _10789 = 1112u + _10086;
                    float _10797 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10789 < _10086) ? 1112u : _10789), 2147483584u) >> 2u) * 4 + 0));
                    uint _10798 = 1116u + _10086;
                    float _10806 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10798 < _10086) ? 1116u : _10798), 2147483584u) >> 2u) * 4 + 0));
                    precise float _10807 = _10125 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10744 < _10086) ? 1072u : _10744), 2147483584u) >> 2u) * 4 + 0));
                    precise float _10808 = _10130 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10753 < _10086) ? 1076u : _10753), 2147483584u) >> 2u) * 4 + 0));
                    precise float _10809 = _10127 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10762 < _10086) ? 1080u : _10762), 2147483584u) >> 2u) * 4 + 0));
                    precise float _10810 = _10779 * _10807;
                    bool _10811 = _10779 == 0.0f;
                    float _10814 = _10810;
                    precise float _10815 = _10779 * _10808;
                    float _10818 = _10815;
                    precise float _10819 = _10779 * _10809;
                    float _10822 = _10819;
                    precise float _10823 = _10788 * _10814;
                    float _10828 = mad(_10814, _10788, -0.5f);
                    float _10830 = mad(_10818, _10797, -0.5f);
                    float _10832 = mad(_10822, _10806, -0.5f);
                    precise float _10834 = _10797 * _10818;
                    precise float _10839 = _10806 * _10822;
                    uint _10850 = 2147483647u & asuint(_10828);
                    uint _10851 = 2147483647u & asuint(_10830);
                    uint _10852 = 2147483647u & asuint(_10832);
                    uint _19080;
                    uint _19081;
                    uint _19082;
                    uint _19083;
                    if ((abs(_10832) <= 0.5f) ? ((abs(_10830) <= 0.5f) ? ((abs(_10828) <= 0.5f) ? _10742 : true) : true) : true)
                    {
                        _19080 = _10736;
                        _19081 = _10737;
                        _19082 = _10738;
                        _19083 = _10739;
                    }
                    else
                    {
                        float _10865 = (((_10850 | _10851) & 2147483647u) == 0u) ? asfloat(_10850 & _10851) : max(asfloat(_10850), asfloat(_10851));
                        uint _10867 = asuint(_10865);
                        precise float _10874 = (-0.5f) + ((((_10867 | _10852) & 2147483647u) == 0u) ? asfloat(_10867 & _10852) : max(_10865, asfloat(_10852)));
                        float4 _10892 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3104u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_10823, _10834, _10839), 0.0f);
                        uint _10897 = 840u + _10086;
                        float _10905 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10897 < _10086) ? 840u : _10897), 2147483584u) >> 2u) * 4 + 0));
                        uint _10906 = 844u + _10086;
                        float _10914 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10906 < _10086) ? 844u : _10906), 2147483584u) >> 2u) * 4 + 0));
                        uint _10915 = 848u + _10086;
                        float _10923 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10915 < _10086) ? 848u : _10915), 2147483584u) >> 2u) * 4 + 0));
                        uint _10924 = 852u + _10086;
                        float _10932 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10924 < _10086) ? 852u : _10924), 2147483584u) >> 2u) * 4 + 0));
                        uint _10933 = 856u + _10086;
                        float _10941 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10933 < _10086) ? 856u : _10933), 2147483584u) >> 2u) * 4 + 0));
                        uint _10942 = 860u + _10086;
                        uint _10951 = 968u + _10086;
                        float _10959 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10951 < _10086) ? 968u : _10951), 2147483584u) >> 2u) * 4 + 0));
                        precise float _10960 = _10932 * _10127;
                        precise float _10966 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_10942 < _10086) ? 860u : _10942), 2147483584u) >> 2u) * 4 + 0)) - _10941;
                        float _10967 = mad(_10966, clamp(_10960, 0.0f, 1.0f), _10941);
                        precise float _10968 = _10923 * _10967;
                        bool _10970 = _10967 == 0.0f;
                        precise float _10973 = (-0.0f) - _10967;
                        precise float _10976 = _10914 * _10967;
                        precise float _10982 = _10905 * _10967;
                        float _10988 = mad(_10973, _10923, _10892.z);
                        float _10989 = mad(_10973, _10914, _10892.y);
                        float _10990 = mad(_10973, _10905, _10892.x);
                        precise float _10991 = (-0.0f) - _10988;
                        precise float _10994 = (-0.0f) - _10990;
                        precise float _10997 = (-0.0f) - _10989;
                        precise float _11006 = (-10.0f) * _10874;
                        _19080 = asuint(mad(mad(_10994, _10959, mad(_10973, _10905, asfloat(_10736))), _10740, mad(_10959, _10990, _10982)));
                        _19081 = asuint(mad(mad(_10997, _10959, mad(_10973, _10914, asfloat(_10737))), _10740, mad(_10959, _10989, _10976)));
                        _19082 = asuint(mad(mad(_10991, _10959, mad(_10973, _10923, asfloat(_10738))), _10740, mad(_10959, _10988, _10968)));
                        _19083 = asuint(clamp(_11006, 0.0f, 1.0f));
                    }
                    _11011 = _19080;
                    _11012 = _19081;
                    _11013 = _19082;
                    _11014 = _19083;
                }
                bool _11015 = 0.0f == _10575;
                uint _12486;
                uint _12487;
                uint _12488;
                if (_11015 ? _10742 : true)
                {
                    _12486 = _11011;
                    _12487 = _11012;
                    _12488 = _11013;
                }
                else
                {
                    float _11017 = asfloat(_11014);
                    bool _11018 = 1.0f > _11017;
                    uint _11559;
                    uint _11560;
                    uint _11561;
                    if (_11018 ? _10742 : (_10121 || _10742))
                    {
                        _11559 = _11011;
                        _11560 = _11012;
                        _11561 = _11013;
                    }
                    else
                    {
                        uint _11021 = 864u + _10086;
                        uint _11030 = 868u + _10086;
                        uint _11039 = 872u + _10086;
                        float _11047 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11039 < _10086) ? 872u : _11039), 2147483584u) >> 2u) * 4 + 0));
                        uint _11048 = 876u + _10086;
                        float _11056 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11048 < _10086) ? 876u : _11048), 2147483584u) >> 2u) * 4 + 0));
                        uint _11057 = 880u + _10086;
                        uint _11066 = 884u + _10086;
                        uint _11075 = 888u + _10086;
                        float _11083 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11075 < _10086) ? 888u : _11075), 2147483584u) >> 2u) * 4 + 0));
                        uint _11084 = 892u + _10086;
                        float _11092 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11084 < _10086) ? 892u : _11084), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11093 = _10125 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11021 < _10086) ? 864u : _11021), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11094 = _10130 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11066 < _10086) ? 884u : _11066), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11095 = _10125 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11057 < _10086) ? 880u : _11057), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11096 = _10130 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11030 < _10086) ? 868u : _11030), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11097 = _11047 * _11093;
                        bool _11098 = _11047 == 0.0f;
                        precise float _11102 = _11083 * _11094;
                        bool _11103 = _11083 == 0.0f;
                        precise float _11107 = _11083 * _11095;
                        precise float _11111 = _11047 * _11096;
                        uint _11127 = min(66u, 2047u);
                        float4 _11131 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5856u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_11127), float2(_11107, _11102), 0.0f);
                        float _11133 = _11131.x;
                        float _11134 = _11131.y;
                        float _11135 = _11131.z;
                        uint _11136 = 896u + _10086;
                        float _11143 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11136 < _10086) ? 896u : _11136), 2147483584u) >> 2u) * 4 + 0));
                        uint _11144 = 900u + _10086;
                        float _11152 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11144 < _10086) ? 900u : _11144), 2147483584u) >> 2u) * 4 + 0));
                        uint _11153 = 964u + _10086;
                        uint _11162 = asuint(asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11153 < _10086) ? 964u : _11153), 2147483584u) >> 2u) * 4 + 0)));
                        precise float _11164 = _11152 * _11135;
                        float _11168 = _11164;
                        precise float _11169 = _11143 * _11134;
                        float _11173 = _11169;
                        precise float _11174 = _11092 * _11133;
                        float _11178 = _11174;
                        uint _11536;
                        uint _11537;
                        uint _11538;
                        uint _11539;
                        uint _11540;
                        uint _11541;
                        if (_11162 == 0u)
                        {
                            _11536 = 0u;
                            _11537 = 0u;
                            _11538 = 0u;
                            _11539 = 0u;
                            _11540 = 0u;
                            _11541 = 0u;
                        }
                        else
                        {
                            float4 _11192 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_11127), float2(_11097, _11111), 0.0f);
                            float _11194 = _11192.x;
                            float _11195 = _11192.y;
                            float _11196 = _11192.z;
                            precise float _11197 = _11195 * _11195;
                            float _11198 = mad(_11195, 2.0f, -1.0f);
                            float _11199 = mad(_11194, 2.0f, -1.0f);
                            precise float _11201 = _11056 * _11198;
                            bool _11202 = _11056 == 0.0f;
                            float _11205 = _11201;
                            precise float _11206 = _11056 * _11199;
                            float _11209 = _11206;
                            float _11210 = mad(_11196, _11196, mad(_11194, _11194, _11197));
                            bool _11211 = 0.001000000047497451305389404296875f < _11210;
                            uint _11212 = 0u;
                            uint _11214 = 0u;
                            uint _11216 = 0u;
                            uint _11218 = 0u;
                            uint _11220 = 0u;
                            uint _11222 = 0u;
                            uint _11224 = 0u;
                            uint _11226 = 0u;
                            uint _11213;
                            uint _11215;
                            uint _11217;
                            uint _11219;
                            uint _11221;
                            uint _11223;
                            uint _11225;
                            uint _11227;
                            bool _11535;
                            for (;;)
                            {
                                uint _11228 = _11214 * 60u;
                                uint _11229 = _11228 + 12u;
                                uint _11230 = _11228 + 36u;
                                uint _11240 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 1984u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                bool _11242 = (_11240 >> 31u) != 0u;
                                uint _11245 = min((_11242 ? 606783u : _11240), 999999u);
                                uint _11255 = _11242 ? (_11240 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_11240, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                uint _11256 = _11228 + _11255;
                                uint _11264 = _11228 + 4u;
                                uint _11265 = _11264 + _11255;
                                uint _11273 = _11228 + 8u;
                                uint _11274 = _11273 + _11255;
                                uint _11282 = _11229 + _11255;
                                uint _11290 = _11230 + _11255;
                                uint _11298 = _11230 + 4u;
                                uint _11299 = _11298 + _11255;
                                float _11306 = asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11299 < _11255) ? _11298 : _11299), 2147483584u) >> 2u) * 4 + 0));
                                uint _11307 = _11230 + 8u;
                                uint _11308 = _11307 + _11255;
                                uint _11316 = _11229 + 4u;
                                uint _11317 = _11316 + _11255;
                                float _11324 = asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11317 < _11255) ? _11316 : _11317), 2147483584u) >> 2u) * 4 + 0));
                                uint _11325 = _11229 + 8u;
                                uint _11326 = _11325 + _11255;
                                uint _11334 = _11228 + 52u;
                                uint _11335 = _11228 + 24u;
                                uint _11336 = _11334 + _11255;
                                float _11343 = asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11336 < _11255) ? _11334 : _11336), 2147483584u) >> 2u) * 4 + 0));
                                uint _11344 = _11334 + 4u;
                                uint _11345 = _11344 + _11255;
                                float _11352 = asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11345 < _11255) ? _11344 : _11345), 2147483584u) >> 2u) * 4 + 0));
                                precise float _11353 = _10130 - asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11265 < _11255) ? _11264 : _11265), 2147483584u) >> 2u) * 4 + 0));
                                precise float _11354 = _10125 - asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11256 < _11255) ? _11228 : _11256), 2147483584u) >> 2u) * 4 + 0));
                                precise float _11355 = _10127 - asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11274 < _11255) ? _11273 : _11274), 2147483584u) >> 2u) * 4 + 0));
                                precise float _11356 = _11353 + _11205;
                                precise float _11357 = _11354 + _11209;
                                precise float _11358 = _11324 * _11356;
                                bool _11360 = _11356 == 0.0f;
                                precise float _11363 = _11306 * _11356;
                                precise float _11369 = (-0.0f) - asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11326 < _11255) ? _11325 : _11326), 2147483584u) >> 2u) * 4 + 0));
                                precise float _11370 = (-0.0f) - mad(asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11282 < _11255) ? _11229 : _11282), 2147483584u) >> 2u) * 4 + 0)), _11357, _11358);
                                float _11371 = mad(_11369, _11355, _11370);
                                float _11372 = mad(asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11308 < _11255) ? _11307 : _11308), 2147483584u) >> 2u) * 4 + 0)), _11355, mad(asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11290 < _11255) ? _11230 : _11290), 2147483584u) >> 2u) * 4 + 0)), _11357, _11363));
                                precise float _11373 = _11343 * _11371;
                                bool _11374 = _11343 == 0.0f;
                                precise float _11378 = _11343 * _11372;
                                float4 _11395 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5792u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_11127), float2(_11378, _11373), 0.0f);
                                float _11397 = _11395.x;
                                float _11398 = _11395.y;
                                float _11399 = _11395.z;
                                uint _11400 = _11335 + _11255;
                                float _11407 = asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11400 < _11255) ? _11335 : _11400), 2147483584u) >> 2u) * 4 + 0));
                                uint _11409 = _11335 + 4u;
                                uint _11410 = _11409 + _11255;
                                float _11417 = asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11410 < _11255) ? _11409 : _11410), 2147483584u) >> 2u) * 4 + 0));
                                uint _11419 = _11335 + 8u;
                                uint _11420 = _11419 + _11255;
                                float _11427 = asfloat(heap_ByteAddressBuffer(_11245).Load<uint>((min(((_11420 < _11255) ? _11419 : _11420), 2147483584u) >> 2u) * 4 + 0));
                                bool _11429 = _10108 || _10577;
                                bool _11432 = _11211 && (_11018 ? _11429 : (_10121 ? false : _11429));
                                float _11434 = _11432 ? rsqrt(_11210) : 0.0f;
                                precise float _11435 = _11434 * _11194;
                                bool _11436 = _11434 == 0.0f;
                                float _11440 = _11432 ? ((_11436 || (_11194 == 0.0f)) ? 0.0f : _11435) : 0.0f;
                                precise float _11441 = _11434 * _11195;
                                float _11445 = _11432 ? ((_11436 || (_11195 == 0.0f)) ? 0.0f : _11441) : 0.0f;
                                precise float _11446 = _11434 * _11196;
                                float _11450 = _11432 ? ((_11436 || (_11196 == 0.0f)) ? 0.0f : _11446) : 0.0f;
                                precise float _11451 = _11352 * _11178;
                                bool _11452 = _11352 == 0.0f;
                                float _11455 = _11451;
                                precise float _11456 = _11352 * _11173;
                                float _11459 = _11456;
                                precise float _11460 = _11352 * _11168;
                                float _11463 = _11460;
                                _11215 = _11214 + 1u;
                                precise float _11468 = _11455 * _11397;
                                float _11472 = _11468;
                                precise float _11473 = _11459 * _11398;
                                float _11477 = _11473;
                                precise float _11478 = _11463 * _11399;
                                float _11482 = _11478;
                                _11227 = (abs(_11407) > abs(asfloat(_11226))) ? asuint(_11407) : _11226;
                                precise float _11487 = _11472 * _11440;
                                float _11491 = _11487;
                                uint _11492 = asuint(_11491);
                                precise float _11493 = _11477 * _11445;
                                float _11497 = _11493;
                                uint _11498 = asuint(_11497);
                                precise float _11499 = _11482 * _11450;
                                float _11503 = _11499;
                                uint _11504 = asuint(_11503);
                                _11221 = (abs(_11417) > abs(asfloat(_11220))) ? asuint(_11417) : _11220;
                                _11225 = asuint((((_11224 | _11492) & 2147483647u) == 0u) ? asfloat(_11224 & _11492) : max(asfloat(_11224), _11491));
                                _11223 = asuint((((_11222 | _11498) & 2147483647u) == 0u) ? asfloat(_11222 & _11498) : max(asfloat(_11222), _11497));
                                _11217 = asuint((((_11216 | _11504) & 2147483647u) == 0u) ? asfloat(_11216 & _11504) : max(asfloat(_11216), _11503));
                                _11219 = (abs(_11427) > abs(asfloat(_11218))) ? asuint(_11427) : _11218;
                                _11213 = _11212 + 1u;
                                _11535 = (_11215 >= _11162) || (_11213 >= 1048576u);
                                if (_11535)
                                {
                                    break;
                                }
                                else
                                {
                                    _11212 = _11213;
                                    _11214 = _11215;
                                    _11216 = _11217;
                                    _11218 = _11219;
                                    _11220 = _11221;
                                    _11222 = _11223;
                                    _11224 = _11225;
                                    _11226 = _11227;
                                    continue;
                                }
                            }
                            _11536 = _11217;
                            _11537 = _11219;
                            _11538 = _11221;
                            _11539 = _11223;
                            _11540 = _11225;
                            _11541 = _11227;
                        }
                        precise float _11544 = asfloat(_11539) + asfloat(_11540);
                        precise float _11546 = _11544 + asfloat(_11536);
                        _11559 = asuint(mad(_11546, asfloat(_11541), asfloat(_11011)));
                        _11560 = asuint(mad(_11546, asfloat(_11538), asfloat(_11012)));
                        _11561 = asuint(mad(_11546, asfloat(_11537), asfloat(_11013)));
                    }
                    uint _19074;
                    uint _19075;
                    uint _19076;
                    if (_11018 ? _10742 : true)
                    {
                        _19074 = _11559;
                        _19075 = _11560;
                        _19076 = _11561;
                    }
                    else
                    {
                        uint _11572 = min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4704u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                        uint _11575_dummy_parameter;
                        uint _11576;
                        spvTextureSize(heap_Texture2D_float4(_11572), 0u, _11576);
                        uint4 _11577 = uint4(spvTextureSize(heap_Texture2D_float4(_11572), 0u, _11575_dummy_parameter), _1797, _11576);
                        uint _11581 = _11577.x - 1u;
                        uint _11588 = ((_11581 >> 2u) & 16383u) | ((_11577.y - 1u) << 14u);
                        uint _11591 = 916u + _10086;
                        uint _11600 = 920u + _10086;
                        uint _11609 = 924u + _10086;
                        uint _11618 = 936u + _10086;
                        uint _11627 = 940u + _10086;
                        float _11635 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11627 < _10086) ? 940u : _11627), 2147483584u) >> 2u) * 4 + 0));
                        uint _11636 = 944u + _10086;
                        uint _11645 = 948u + _10086;
                        float _11653 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11645 < _10086) ? 948u : _11645), 2147483584u) >> 2u) * 4 + 0));
                        uint _11654 = 952u + _10086;
                        float _11662 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11654 < _10086) ? 952u : _11654), 2147483584u) >> 2u) * 4 + 0));
                        uint _11663 = 956u + _10086;
                        float _11671 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11663 < _10086) ? 956u : _11663), 2147483584u) >> 2u) * 4 + 0));
                        uint _11675 = 12u & 31u;
                        uint _11679 = 680u + _10086;
                        uint _11688 = asuint(asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11679 < _10086) ? 680u : _11679), 2147483584u) >> 2u) * 4 + 0)));
                        precise float _11689 = _10125 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11591 < _10086) ? 916u : _11591), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11690 = _10130 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11600 < _10086) ? 920u : _11600), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11691 = _11635 * _11689;
                        float _11695 = _11691;
                        precise float _11696 = (-0.0f) - _11690;
                        float _11697 = mad(_11696, asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11636 < _10086) ? 944u : _11636), 2147483584u) >> 2u) * 4 + 0)), 1.0f);
                        float4 _11704 = heap_Texture2D_float4(_11572).GatherRed(s0, float2(_11695, _11697));
                        float _11705 = _11704.x;
                        float _11706 = _11704.y;
                        float _11707 = _11704.z;
                        float _11708 = _11704.w;
                        uint _11711 = 14u & 31u;
                        uint _11718 = spvBitfieldUExtract(2415923116u | ((_11577.w - 1u) << 16u), _11675, min((4u & 31u), (32u - _11675))) & 31u;
                        uint _11723 = 840u + _10086;
                        float _11730 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11723 < _10086) ? 840u : _11723), 2147483584u) >> 2u) * 4 + 0));
                        uint _11731 = 844u + _10086;
                        float _11738 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11731 < _10086) ? 844u : _11731), 2147483584u) >> 2u) * 4 + 0));
                        uint _11739 = 848u + _10086;
                        float _11746 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11739 < _10086) ? 848u : _11739), 2147483584u) >> 2u) * 4 + 0));
                        uint _11747 = 852u + _10086;
                        float _11754 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11747 < _10086) ? 852u : _11747), 2147483584u) >> 2u) * 4 + 0));
                        uint _11755 = 856u + _10086;
                        float _11762 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11755 < _10086) ? 856u : _11755), 2147483584u) >> 2u) * 4 + 0));
                        uint _11763 = 860u + _10086;
                        uint _11771 = _11688 << 1u;
                        float _11775 = frac(mad(float(int((spvBitfieldUExtract(_11588, _11711, min((16u & 31u), (32u - _11711))) + 1u) >> _11718)), _11697, -0.5f));
                        float _11777 = (_11775 >= 1.0f) ? 0.999999940395355224609375f : _11775;
                        float _11778 = frac(mad(float(int((((((_11581 << 30u) >> 30u) | (_11588 << 2u)) & 65535u) + 1u) >> _11718)), _11695, -0.5f));
                        float _11780 = (_11778 >= 1.0f) ? 0.999999940395355224609375f : _11778;
                        precise float _11781 = _11706 - _11707;
                        precise float _11782 = _11705 - _11708;
                        precise float _11783 = _11707 - _11708;
                        precise float _11784 = _11671 * _11705;
                        bool _11785 = _11671 == 0.0f;
                        precise float _11789 = _11781 - _11782;
                        precise float _11790 = _11671 * _11782;
                        precise float _11794 = (-0.0f) - _11671;
                        precise float _11795 = (-0.0f) - (_11784);
                        precise float _11797 = _11671 * _11783;
                        precise float _11801 = _11653 * (-2.0f);
                        float _11803 = _11801;
                        precise float _11804 = _11671 * _11789;
                        float _11808 = mad(_11783, _11780, _11708);
                        precise float _11810 = _11706 - _11705;
                        float _11811 = mad(_11804, _11780, _11790);
                        precise float _11812 = _11662 + _11662;
                        float _11813 = mad(mad(_11671, _11706, mad(_11794, _11783, _11795)), _11777, _11797);
                        precise float _11814 = _11653 + _11653;
                        precise float _11816 = _11803 * _11811;
                        float _11820 = _11816;
                        precise float _11821 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11763 < _10086) ? 860u : _11763), 2147483584u) >> 2u) * 4 + 0)) - _11762;
                        precise float _11822 = _11812 * _11813;
                        bool _11823 = _11812 == 0.0f;
                        float _11826 = _11822;
                        precise float _11827 = _11812 * _11814;
                        float _11830 = _11827;
                        precise float _11831 = mad(_11810, _11780, _11705) - _11808;
                        precise float _11832 = _11820 * _11820;
                        precise float _11833 = _11754 * _10127;
                        float _11841 = mad(_11821, clamp(_11833, 0.0f, 1.0f), _11762);
                        float _11842 = mad(asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11618 < _10086) ? 936u : _11618), 2147483584u) >> 2u) * 4 + 0)), mad(_11831, _11777, _11808), asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_11609 < _10086) ? 924u : _11609), 2147483584u) >> 2u) * 4 + 0)));
                        precise float _11844 = _11730 * _11841;
                        bool _11846 = _11841 == 0.0f;
                        precise float _11849 = _11738 * _11841;
                        precise float _11853 = _11746 * _11841;
                        float _11857 = rsqrt(mad(_11830, _11830, mad(_11826, _11826, _11832)));
                        precise float _11858 = (-0.0f) - _11830;
                        precise float _11859 = _11857 * _11858;
                        bool _11860 = _11857 == 0.0f;
                        float _11863 = (_11860 || (_11858 == 0.0f)) ? 0.0f : _11859;
                        precise float _11864 = _11826 * _11857;
                        float _11867 = ((_11826 == 0.0f) || _11860) ? 0.0f : _11864;
                        precise float _11868 = _11820 * _11857;
                        float _11871 = ((_11820 == 0.0f) || _11860) ? 0.0f : _11868;
                        uint _12360;
                        uint _12361;
                        uint _12362;
                        if (_11688 >= _11771)
                        {
                            _12360 = 0u;
                            _12361 = 0u;
                            _12362 = 0u;
                        }
                        else
                        {
                            precise float _11872 = _10127 - _11842;
                            precise float _11873 = _11842 - _10127;
                            uint _11879;
                            uint _11881;
                            uint _11883;
                            uint _12273;
                            uint _12274;
                            uint _12275;
                            uint _11874 = 0u;
                            uint _11876 = _11688;
                            uint _11878 = 0u;
                            uint _11880 = 0u;
                            uint _11882 = 0u;
                            float _11917;
                            uint _11936;
                            bool _12131;
                            float _12139;
                            float _12148;
                            float _12157;
                            float _12165;
                            float _12174;
                            float _12183;
                            float _12192;
                            float _12214;
                            uint _12215;
                            float _12216;
                            uint _12217;
                            float _12218;
                            uint _12219;
                            for (;;)
                            {
                                uint _11884 = _11876 * 144u;
                                uint _11885 = _11884 + 128u;
                                uint _11894 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 2656u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                bool _11896 = (_11894 >> 31u) != 0u;
                                uint _11899 = min((_11896 ? 606783u : _11894), 999999u);
                                uint _11909 = _11896 ? (_11894 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_11894, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                uint _11910 = _11885 + _11909;
                                _11917 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_11910 < _11909) ? _11885 : _11910), 2147483584u) >> 2u) * 4 + 0));
                                uint _11918 = _11885 + 4u;
                                uint _11919 = _11918 + _11909;
                                float _11926 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_11919 < _11909) ? _11918 : _11919), 2147483584u) >> 2u) * 4 + 0));
                                uint _11927 = _11885 + 8u;
                                uint _11928 = _11927 + _11909;
                                _11936 = asuint(asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_11928 < _11909) ? _11927 : _11928), 2147483584u) >> 2u) * 4 + 0)));
                                uint _11937 = _11885 + 12u;
                                uint _11938 = _11937 + _11909;
                                uint _11947 = _11884 + _11909;
                                uint _11955 = _11884 + 4u;
                                uint _11956 = _11955 + _11909;
                                uint _11964 = _11884 + 8u;
                                uint _11965 = _11964 + _11909;
                                uint _11973 = _11884 + 24u;
                                uint _11974 = _11973 + _11909;
                                float _11981 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_11974 < _11909) ? _11973 : _11974), 2147483584u) >> 2u) * 4 + 0));
                                uint _11982 = _11973 + 4u;
                                uint _11983 = _11982 + _11909;
                                precise float _11992 = _10130 - asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_11956 < _11909) ? _11955 : _11956), 2147483584u) >> 2u) * 4 + 0));
                                precise float _11993 = _10127 - asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_11965 < _11909) ? _11964 : _11965), 2147483584u) >> 2u) * 4 + 0));
                                precise float _11994 = _10125 - asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_11947 < _11909) ? _11884 : _11947), 2147483584u) >> 2u) * 4 + 0));
                                precise float _11995 = (-0.0f) - _11992;
                                precise float _11997 = _11926 * _11993;
                                precise float _12002 = _11981 * _11994;
                                float4 _12016 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_11938 < _11909) ? _11937 : _11938), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float2(_12002, mad(_11995, asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_11983 < _11909) ? _11982 : _11983), 2147483584u) >> 2u) * 4 + 0)), 1.0f)), _11997);
                                uint _12021 = _11884 + 64u;
                                uint _12022 = _11884 + 112u;
                                uint _12023 = _12021 + _11909;
                                uint _12031 = _12021 + 4u;
                                uint _12032 = _12031 + _11909;
                                uint _12040 = _12021 + 8u;
                                uint _12041 = _12040 + _11909;
                                uint _12049 = _11884 + 80u;
                                uint _12050 = _12049 + _11909;
                                float _12057 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12050 < _11909) ? _12049 : _12050), 2147483584u) >> 2u) * 4 + 0));
                                uint _12058 = _12049 + 4u;
                                uint _12059 = _12058 + _11909;
                                float _12066 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12059 < _11909) ? _12058 : _12059), 2147483584u) >> 2u) * 4 + 0));
                                uint _12067 = _12049 + 8u;
                                uint _12068 = _12067 + _11909;
                                float _12075 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12068 < _11909) ? _12067 : _12068), 2147483584u) >> 2u) * 4 + 0));
                                uint _12076 = _11884 + 96u;
                                uint _12077 = _12022 + _11909;
                                uint _12085 = _12022 + 4u;
                                uint _12086 = _12085 + _11909;
                                uint _12094 = _12022 + 8u;
                                uint _12095 = _12094 + _11909;
                                uint _12103 = _12076 + _11909;
                                uint _12111 = _12076 + 4u;
                                uint _12112 = _12111 + _11909;
                                uint _12120 = _12076 + 8u;
                                uint _12121 = _12120 + _11909;
                                uint _12129 = _11884 + 36u;
                                uint _12130 = _11884 + 52u;
                                _12131 = _11936 != 1u;
                                uint _12132 = _12130 + _11909;
                                _12139 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12132 < _11909) ? _12130 : _12132), 2147483584u) >> 2u) * 4 + 0));
                                uint _12140 = _12130 + 4u;
                                uint _12141 = _12140 + _11909;
                                _12148 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12141 < _11909) ? _12140 : _12141), 2147483584u) >> 2u) * 4 + 0));
                                uint _12149 = _12130 + 8u;
                                uint _12150 = _12149 + _11909;
                                _12157 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12150 < _11909) ? _12149 : _12150), 2147483584u) >> 2u) * 4 + 0));
                                uint _12158 = _12129 + _11909;
                                _12165 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12158 < _11909) ? _12129 : _12158), 2147483584u) >> 2u) * 4 + 0));
                                uint _12166 = _12129 + 4u;
                                uint _12167 = _12166 + _11909;
                                _12174 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12167 < _11909) ? _12166 : _12167), 2147483584u) >> 2u) * 4 + 0));
                                uint _12175 = _12129 + 8u;
                                uint _12176 = _12175 + _11909;
                                _12183 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12176 < _11909) ? _12175 : _12176), 2147483584u) >> 2u) * 4 + 0));
                                uint _12184 = _12129 + 12u;
                                uint _12185 = _12184 + _11909;
                                _12192 = asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12185 < _11909) ? _12184 : _12185), 2147483584u) >> 2u) * 4 + 0));
                                precise float _12193 = _12016.x - asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12023 < _11909) ? _12021 : _12023), 2147483584u) >> 2u) * 4 + 0));
                                precise float _12194 = _12016.z - asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12041 < _11909) ? _12040 : _12041), 2147483584u) >> 2u) * 4 + 0));
                                precise float _12195 = _12016.y - asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12032 < _11909) ? _12031 : _12032), 2147483584u) >> 2u) * 4 + 0));
                                precise float _12196 = _12193 * _12057;
                                precise float _12202 = _12195 * _12066;
                                precise float _12208 = _12194 * _12075;
                                _12214 = mad(clamp(_12202, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12086 < _11909) ? _12085 : _12086), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12112 < _11909) ? _12111 : _12112), 2147483584u) >> 2u) * 4 + 0)));
                                _12215 = asuint(_12214);
                                _12216 = mad(clamp(_12208, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12095 < _11909) ? _12094 : _12095), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12121 < _11909) ? _12120 : _12121), 2147483584u) >> 2u) * 4 + 0)));
                                _12217 = asuint(_12216);
                                _12218 = mad(clamp(_12196, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12077 < _11909) ? _12022 : _12077), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_11899).Load<uint>((min(((_12103 < _11909) ? _12076 : _12103), 2147483584u) >> 2u) * 4 + 0)));
                                _12219 = asuint(_12218);
                                if (_12131)
                                {
                                    uint _19077;
                                    uint _19078;
                                    uint _19079;
                                    if (_11936 != 2u)
                                    {
                                        _19077 = _12215;
                                        _19078 = _12219;
                                        _19079 = _12217;
                                    }
                                    else
                                    {
                                        precise float _12244 = _12214 * _12214;
                                        float _12246 = mad(_12216, _12216, mad(_12218, _12218, _12244));
                                        float _12256 = asfloat(((9.9999997473787516355514526367188e-05f < _12246) && (_11018 && (_11015 && (_10108 ? true : (_1863 ? false : true))))) ? asuint(rsqrt(_12246)) : 0u);
                                        precise float _12257 = _12256 * _12218;
                                        bool _12258 = _12256 == 0.0f;
                                        precise float _12263 = _12256 * _12214;
                                        precise float _12268 = _12256 * _12216;
                                        _19077 = asuint((_12258 || (_12214 == 0.0f)) ? 0.0f : _12263);
                                        _19078 = asuint((_12258 || (_12218 == 0.0f)) ? 0.0f : _12257);
                                        _19079 = asuint((_12258 || (_12216 == 0.0f)) ? 0.0f : _12268);
                                    }
                                    _12273 = _19077;
                                    _12274 = _19078;
                                    _12275 = _19079;
                                }
                                else
                                {
                                    precise float _12220 = _12214 * _12214;
                                    float _12221 = mad(_12218, _12218, _12220);
                                    float _12231 = asfloat(((9.9999997473787516355514526367188e-05f < _12221) && (_11018 && (_11015 && (_10108 ? true : (_1863 ? false : true))))) ? asuint(rsqrt(_12221)) : 0u);
                                    precise float _12232 = _12231 * _12218;
                                    bool _12233 = _12231 == 0.0f;
                                    precise float _12238 = _12231 * _12214;
                                    _12273 = asuint((_12233 || (_12214 == 0.0f)) ? 0.0f : _12238);
                                    _12274 = asuint((_12233 || (_12218 == 0.0f)) ? 0.0f : _12232);
                                    _12275 = _12217;
                                }
                                precise float _12276 = _11872 - _12148;
                                precise float _12277 = _12192 + _11873;
                                float _12278 = asfloat(_12275);
                                precise float _12279 = _12183 * _12278;
                                float _12283 = _12279;
                                uint _11877 = _11876 + 1u;
                                precise float _12284 = _12276 * _12157;
                                float _12289 = clamp(_12284, 0.0f, 1.0f);
                                uint _12290 = asuint(_12289);
                                precise float _12291 = _12277 * _12139;
                                float _12296 = clamp(_12291, 0.0f, 1.0f);
                                uint _12297 = asuint(_12296);
                                precise float _12300 = _12165 * _12296;
                                precise float _12313 = _12174 * _12289;
                                bool _12322 = _11018 && (_11015 && (_10108 ? true : (_1863 ? false : true)));
                                precise float _12326 = 1.0f - ((((_12290 | _12297) & 2147483647u) == 0u) ? asfloat(_12290 & _12297) : max(_12289, _12296));
                                float _12329 = asfloat(((1.0f > _12289) && _12322) ? 1065353216u : 0u);
                                precise float _12330 = _11917 * _12329;
                                float _12334 = _12330;
                                precise float _12335 = _12283 * _12326;
                                float _12340 = asfloat(((0.0f < _12289) && _12322) ? asuint(_12313) : asuint(_12300));
                                float _12341 = asfloat(_12274);
                                precise float _12342 = _12340 * _12341;
                                bool _12343 = _12340 == 0.0f;
                                float _12347 = asfloat(_12273);
                                precise float _12348 = _12340 * _12347;
                                _11879 = asuint(mad(_12335, _12334, asfloat(_11878)));
                                _11883 = asuint(mad(_12342, _12334, asfloat(_11882)));
                                _11881 = asuint(mad(_12348, _12334, asfloat(_11880)));
                                uint _11875 = _11874 + 1u;
                                if ((_11877 == _11771) || (_11875 >= 1048576u))
                                {
                                    break;
                                }
                                else
                                {
                                    _11874 = _11875;
                                    _11876 = _11877;
                                    _11878 = _11879;
                                    _11880 = _11881;
                                    _11882 = _11883;
                                    continue;
                                }
                            }
                            _12360 = _11879;
                            _12361 = _11881;
                            _12362 = _11883;
                        }
                        precise float _12364 = asfloat(_12361) + (_11849);
                        precise float _12366 = asfloat(_12362) + (_11844);
                        precise float _12368 = asfloat(_12360) + (_11853);
                        precise float _12369 = _11871 * _12364;
                        precise float _12376 = (-0.0f) - mad(_11863, _12368, mad(_11867, _12366, _12369));
                        float _12377 = mad(_11871, _12376, _12364);
                        float _12378 = mad(_11867, _12376, _12366);
                        float _12379 = mad(_11863, _12376, _12368);
                        precise float _12380 = _12377 * _12377;
                        float _12382 = mad(_12379, _12379, mad(_12378, _12378, _12380));
                        bool _12385 = (0.001000000047497451305389404296875f < _12382) && (_10108 || _10577);
                        precise float _12386 = _12366 * _12366;
                        float _12389 = _12385 ? rsqrt(_12382) : 0.0f;
                        precise float _12394 = _12389 * _12378;
                        bool _12395 = _12389 == 0.0f;
                        float _12399 = _12385 ? ((_12395 || (_12378 == 0.0f)) ? 0.0f : _12394) : _12378;
                        precise float _12400 = _12389 * _12377;
                        float _12404 = _12385 ? ((_12395 || (_12377 == 0.0f)) ? 0.0f : _12400) : _12377;
                        precise float _12405 = _12389 * _12379;
                        float _12409 = _12385 ? ((_12395 || (_12379 == 0.0f)) ? 0.0f : _12405) : _12379;
                        float _12411 = _12385 ? sqrt(_12385 ? mad(_12368, _12368, _12385 ? mad(_12364, _12364, _12385 ? _12386 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
                        precise float _12412 = _12399 * _12411;
                        bool _12414 = _12411 == 0.0f;
                        precise float _12418 = _12404 * _12411;
                        precise float _12423 = _12409 * _12411;
                        precise float _12428 = _11842 - _10127;
                        precise float _12429 = (_12385 ? (((_12409 == 0.0f) || _12414) ? 0.0f : _12423) : 0.0f) - _12368;
                        precise float _12430 = (_12385 ? (((_12404 == 0.0f) || _12414) ? 0.0f : _12418) : 0.0f) - _12364;
                        precise float _12431 = (_12385 ? (((_12399 == 0.0f) || _12414) ? 0.0f : _12412) : 0.0f) - _12366;
                        uint _12432 = 904u + _10086;
                        uint _12441 = 908u + _10086;
                        float _12449 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_12441 < _10086) ? 908u : _12441), 2147483584u) >> 2u) * 4 + 0));
                        uint _12450 = 912u + _10086;
                        float _12458 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_12450 < _10086) ? 912u : _12450), 2147483584u) >> 2u) * 4 + 0));
                        precise float _12459 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_12432 < _10086) ? 904u : _12432), 2147483584u) >> 2u) * 4 + 0)) + _12428;
                        precise float _12460 = _12459 * _12449;
                        float _12465 = clamp(_12460, 0.0f, 1.0f);
                        precise float _12466 = _12458 * _12465;
                        float _12470 = _12466;
                        float _12471 = mad(_12470, _12430, _12364);
                        float _12472 = mad(_12470, _12431, _12366);
                        float _12473 = mad(_12470, _12429, _12368);
                        precise float _12475 = asfloat(_11560) - _12471;
                        precise float _12477 = asfloat(_11559) - _12472;
                        precise float _12479 = asfloat(_11561) - _12473;
                        _19074 = asuint(mad(_12477, _11017, _12472));
                        _19075 = asuint(mad(_12475, _11017, _12471));
                        _19076 = asuint(mad(_12479, _11017, _12473));
                    }
                    _12486 = _19074;
                    _12487 = _19075;
                    _12488 = _19076;
                }
                uint _12492 = (((_9817 << 8u) >> 8u) * 12616645u) + 1013904223u;
                precise float _12493 = _1430 * _1430;
                precise float _12494 = _1452 * _1452;
                precise float _12495 = _1526 * _1526;
                uint _12498 = ((_12492 << 8u) >> 8u) * 12616645u;
                uint _12500 = _12498 + 1013904223u;
                uint _12507 = (12616645u * (((_12498 + 1289706101u) << 8u) >> 8u)) + 1013904223u;
                precise float _12509 = 1.0f - asfloat(_9927);
                uint _12510 = asuint(_12509);
                float _12511 = mad(_1431, _1431, mad(_1429, _1429, _12493));
                float _12512 = mad(_1453, _1453, mad(_1451, _1451, _12494));
                float _12513 = mad(_1527, _1527, mad(_1525, _1525, _12495));
                uint _12517 = (_12507 << 8u) >> 8u;
                uint _12519 = (((_12500 << 8u) >> 8u) * _12517) + _12492;
                uint _12520 = _1212 * 80u;
                uint _12521 = _12520 + 56u;
                uint _12522 = _12521 + _10039;
                uint _12526 = min(((_12522 < _10039) ? _12521 : _12522), 2147483584u) >> 2u;
                float3 _12536 = asfloat(heap_ByteAddressBuffer(_10027).Load3(_12526 * 4 + 0));
                float _12539 = _12536.z;
                uint _12541 = _12520 + 68u;
                uint _12542 = _12541 + _10039;
                uint _12546 = min(((_12542 < _10039) ? _12541 : _12542), 2147483584u) >> 2u;
                float3 _12556 = asfloat(heap_ByteAddressBuffer(_10027).Load3(_12546 * 4 + 0));
                float _12557 = _12556.x;
                float _12559 = _12556.y;
                float _12560 = _12556.z;
                uint _12562 = _12520 + _10039;
                uint _12570 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12562 < _10039) ? _12520 : _12562), 2147483584u) >> 2u) * 4 + 0)));
                uint _12571 = _12520 + 44u;
                uint _12572 = _12571 + _10039;
                uint _12576 = min(((_12572 < _10039) ? _12571 : _12572), 2147483584u) >> 2u;
                float3 _12586 = asfloat(heap_ByteAddressBuffer(_10027).Load3(_12576 * 4 + 0));
                float _12587 = _12586.x;
                float _12588 = _12586.y;
                float _12589 = _12586.z;
                uint _12590 = _12520 + 12u;
                uint _12591 = _12590 + _10039;
                uint _12599 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12591 < _10039) ? _12590 : _12591), 2147483584u) >> 2u) * 4 + 0)));
                uint _12600 = _12520 + 16u;
                uint _12601 = _12600 + _10039;
                uint _12609 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12601 < _10039) ? _12600 : _12601), 2147483584u) >> 2u) * 4 + 0)));
                uint _12610 = _12520 + 20u;
                uint _12611 = _12610 + _10039;
                uint _12619 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12611 < _10039) ? _12610 : _12611), 2147483584u) >> 2u) * 4 + 0)));
                uint _12620 = _12520 + 24u;
                uint _12621 = _12620 + _10039;
                uint _12629 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12621 < _10039) ? _12620 : _12621), 2147483584u) >> 2u) * 4 + 0)));
                uint _12630 = _12520 + 28u;
                uint _12631 = _12630 + _10039;
                float _12638 = asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12631 < _10039) ? _12630 : _12631), 2147483584u) >> 2u) * 4 + 0));
                uint _12639 = _12520 + 32u;
                uint _12640 = _12639 + _10039;
                uint _12644 = min(((_12640 < _10039) ? _12639 : _12640), 2147483584u) >> 2u;
                float3 _12654 = asfloat(heap_ByteAddressBuffer(_10027).Load3(_12644 * 4 + 0));
                float _12655 = _12654.x;
                float _12656 = _12654.y;
                float _12657 = _12654.z;
                uint _12659 = (_12519 << 8u) >> 8u;
                uint _12661 = (_12659 * _12517) + _12500;
                uint _12662 = 960u + _10086;
                float _12670 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_12662 < _10086) ? 960u : _12662), 2147483584u) >> 2u) * 4 + 0));
                float _12672 = rsqrt(_12511);
                bool _12673 = 0.0f < _12511;
                uint _12677 = (_12659 * ((_12661 << 8u) >> 8u)) + _12507;
                float _12680 = rsqrt(_12512);
                bool _12681 = 0.0f < _12512;
                uint _12682 = _12677 >> 12u;
                uint _12683 = (_12661 >> 12u) ^ _12661;
                bool _12684 = 0.0f < _12513;
                float _12685 = rsqrt(_12513);
                uint _12686 = _12682 ^ _12677;
                uint _12690 = (_12686 << 8u) >> 8u;
                uint _12692 = (((_12683 << 8u) >> 8u) * _12690) + ((_12519 >> 12u) ^ _12519);
                float _12693 = asfloat(_12486);
                precise float _12694 = _12670 * _12693;
                bool _12695 = _12670 == 0.0f;
                float _12698 = (_12695 || (_12693 == 0.0f)) ? 0.0f : _12694;
                float _12699 = asfloat(_12488);
                precise float _12700 = _12670 * _12699;
                float _12703 = (_12695 || (_12699 == 0.0f)) ? 0.0f : _12700;
                float _12704 = asfloat(_12487);
                precise float _12705 = _12670 * _12704;
                float _12708 = (_12695 || (_12704 == 0.0f)) ? 0.0f : _12705;
                uint _12710 = (_12692 << 8u) >> 8u;
                uint _12712 = (_12710 * _12690) + _12683;
                precise float _12713 = _12698 * _1429;
                bool _12714 = _12698 == 0.0f;
                bool _12715 = _1429 == 0.0f;
                precise float _12718 = _12698 * _1451;
                bool _12719 = _1451 == 0.0f;
                precise float _12722 = _12698 * _1525;
                bool _12723 = _1525 == 0.0f;
                float _12736 = float(16777215u & _12712);
                float _12737 = mad(_1431, _12703, mad(_1430, _12708, (_12714 || _12715) ? 0.0f : _12713));
                float _12738 = mad(_1453, _12703, mad(_1452, _12708, (_12714 || _12719) ? 0.0f : _12718));
                float _12739 = mad(_1527, _12703, mad(_1526, _12708, (_12714 || _12723) ? 0.0f : _12722));
                float _12740 = float(16777215u & _12692);
                float _12741 = float(16777215u & ((_12710 * ((_12712 << 8u) >> 8u)) + _12686));
                precise float _12743 = _12680 * _12738;
                bool _12744 = _12680 == 0.0f;
                uint _12748 = asuint((_12744 || (_12738 == 0.0f)) ? 0.0f : _12743);
                precise float _12749 = _12685 * _12739;
                bool _12750 = _12685 == 0.0f;
                uint _12754 = asuint((_12750 || (_12739 == 0.0f)) ? 0.0f : _12749);
                precise float _12755 = 5.9604644775390625e-08f * _12740;
                uint _12759 = _12681 ? _12748 : 0u;
                uint _12760 = _12684 ? _12754 : 0u;
                precise float _12761 = _9800 - _12536.y;
                precise float _12762 = _9797 - _12536.x;
                precise float _12764 = _12672 * _12737;
                bool _12765 = _12672 == 0.0f;
                uint _12769 = asuint((_12765 || (_12737 == 0.0f)) ? 0.0f : _12764);
                precise float _12770 = 5.9604644775390625e-08f * _12736;
                uint _12775 = (_12570 << 24u) >> 24u;
                bool _12776 = _12775 == 0u;
                precise float _12777 = _12761 * _12559;
                precise float _12782 = _9794 - _12539;
                uint _12784 = _12673 ? _12769 : 0u;
                precise float _12785 = 5.9604644775390625e-08f * _12741;
                uint _12788 = asuint(_12785);
                float _12791 = clamp(mad(_12782, _12560, mad(_12762, _12557, _12777)), 0.0f, 1.0f);
                uint _12817;
                uint _12818;
                uint _12819;
                uint _12820;
                uint _12821;
                uint _12822;
                uint _12823;
                uint _12824;
                uint _12825;
                uint _12826;
                uint _12827;
                uint _12828;
                uint _12829;
                uint _12830;
                uint _12831;
                uint _12832;
                uint _12833;
                uint _12834;
                uint _12835;
                uint _12836;
                uint _12837;
                uint _12838;
                uint _12839;
                uint _12840;
                uint _12841;
                if (_12776)
                {
                    float _12792 = asfloat(_12784);
                    precise float _12793 = _12792 * _12792;
                    float _12794 = asfloat(_12759);
                    float _12796 = asfloat(_12760);
                    float _12797 = mad(_12796, _12796, mad(_12794, _12794, _12793));
                    float _12798 = rsqrt(_12797);
                    precise float _12801 = _12796 * _12798;
                    bool _12803 = _12798 == 0.0f;
                    precise float _12807 = _12794 * _12798;
                    precise float _12812 = _12792 * _12798;
                    _12817 = 0u;
                    _12818 = 0u;
                    _12819 = 0u;
                    _12820 = 260u;
                    _12821 = 261u;
                    _12822 = 262u;
                    _12823 = 263u;
                    _12824 = 268u;
                    _12825 = 269u;
                    _12826 = 270u;
                    _12827 = 271u;
                    _12828 = asuint(sqrt(_12797));
                    _12829 = asuint(((_12796 == 0.0f) || _12803) ? 0.0f : _12801);
                    _12830 = asuint(((_12794 == 0.0f) || _12803) ? 0.0f : _12807);
                    _12831 = asuint(((_12792 == 0.0f) || _12803) ? 0.0f : _12812);
                    _12832 = 1065353216u;
                    _12833 = 1065353216u;
                    _12834 = 0u;
                    _12835 = 0u;
                    _12836 = 0u;
                    _12837 = 1065353216u;
                    _12838 = 0u;
                    _12839 = 0u;
                    _12840 = 0u;
                    _12841 = _12788;
                }
                else
                {
                    _12817 = asuint(_12741);
                    _12818 = asuint(_12782);
                    _12819 = _9927;
                    _12820 = asuint(_12762);
                    _12821 = _12769;
                    _12822 = asuint(_12539);
                    _12823 = asuint(_12557);
                    _12824 = asuint(_12560);
                    _12825 = _12748;
                    _12826 = _12754;
                    _12827 = _12682;
                    _12828 = _9782;
                    _12829 = _12760;
                    _12830 = _12759;
                    _12831 = _12784;
                    _12832 = _9783;
                    _12833 = _9784;
                    _12834 = _9785;
                    _12835 = _9786;
                    _12836 = _9787;
                    _12837 = _9788;
                    _12838 = _9789;
                    _12839 = _9790;
                    _12840 = _9791;
                    _12841 = _9792;
                }
                uint _13622;
                uint _13623;
                uint _13624;
                uint _13625;
                uint _13626;
                uint _13627;
                uint _13628;
                uint _13629;
                uint _13630;
                uint _13631;
                uint _13632;
                uint _13633;
                uint _13634;
                uint _13635;
                uint _13636;
                uint _13637;
                uint _13638;
                uint _13639;
                uint _13640;
                uint _13641;
                uint _13642;
                uint _13643;
                uint _13644;
                uint _13645;
                uint _13646;
                bool _18919;
                bool _19263;
                if (_12776)
                {
                    _13622 = _12817;
                    _13623 = _12818;
                    _13624 = _12819;
                    _13625 = _12820;
                    _13626 = _12821;
                    _13627 = _12822;
                    _13628 = _12823;
                    _13629 = _12824;
                    _13630 = _12825;
                    _13631 = _12826;
                    _13632 = _12827;
                    _13633 = _12828;
                    _13634 = _12829;
                    _13635 = _12830;
                    _13636 = _12831;
                    _13637 = _12832;
                    _13638 = _12833;
                    _13639 = _12834;
                    _13640 = _12835;
                    _13641 = _12836;
                    _13642 = _12837;
                    _13643 = _12838;
                    _13644 = _12839;
                    _13645 = _12840;
                    _13646 = _12841;
                    _19263 = _19261;
                    _18919 = true;
                }
                else
                {
                    float _12842 = asfloat(_12831);
                    precise float _12843 = _12842 * _12842;
                    uint _12847 = asuint(spvUnpackHalf2x16(_12599 & 65535u).x);
                    float _12848 = asfloat(_12830);
                    float _12850 = asfloat(_12829);
                    float _12851 = mad(_12850, _12850, mad(_12848, _12848, _12843));
                    float _12852 = rsqrt(_12851);
                    uint _12853 = _12520 + 4u;
                    uint _12854 = _12853 + _10039;
                    uint _12858 = min(((_12854 < _10039) ? _12853 : _12854), 2147483584u) >> 2u;
                    float2 _12865 = asfloat(heap_ByteAddressBuffer(_10027).Load2(_12858 * 4 + 0));
                    uint _12867 = asuint(_12865.x);
                    uint _12869 = asuint(_12865.y);
                    float _12870 = sqrt(_12851);
                    precise float _12872 = _12850 * _12852;
                    bool _12874 = _12852 == 0.0f;
                    uint _12877 = asuint(((_12850 == 0.0f) || _12874) ? 0.0f : _12872);
                    precise float _12878 = _12848 * _12852;
                    uint _12882 = asuint(((_12848 == 0.0f) || _12874) ? 0.0f : _12878);
                    precise float _12883 = _12842 * _12852;
                    uint _12887 = asuint(((_12842 == 0.0f) || _12874) ? 0.0f : _12883);
                    bool _12888 = 9.9999997473787516355514526367188e-05f < _12870;
                    uint _12894;
                    uint _12896;
                    uint _12898;
                    uint _12902;
                    uint _12904;
                    uint _12906;
                    uint _12908;
                    uint _12910;
                    uint _12912;
                    uint _12914;
                    uint _12916;
                    uint _12918;
                    uint _12920;
                    uint _12900;
                    bool _18921;
                    bool _19262;
                    uint _12889 = 0u;
                    uint _12891 = 0u;
                    uint _12893 = 0u;
                    uint _12895 = 0u;
                    uint _12897 = 0u;
                    uint _12899 = _12867;
                    uint _12901 = 1065353216u;
                    uint _12903 = 1065353216u;
                    uint _12905 = 0u;
                    uint _12907 = 0u;
                    uint _12909 = 0u;
                    uint _12911 = 1065353216u;
                    uint _12913 = 0u;
                    uint _12915 = 0u;
                    uint _12917 = 0u;
                    uint _12919 = _12788;
                    uint _12892;
                    uint _12921;
                    uint _12931;
                    uint _12941;
                    uint _12951;
                    uint _12961;
                    uint _12971;
                    float _12980;
                    float _12997;
                    float _12998;
                    float _12999;
                    float _13016;
                    float _13017;
                    float _13018;
                    bool _13019;
                    for (;;)
                    {
                        _12921 = 255u & _12899;
                        _12892 = _12891 + 1u;
                        uint _12922 = _12921 * 80u;
                        uint _12923 = _12922 + _10039;
                        _12931 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12923 < _10039) ? _12922 : _12923), 2147483584u) >> 2u) * 4 + 0)));
                        uint _12932 = _12922 + 12u;
                        uint _12933 = _12932 + _10039;
                        _12941 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12933 < _10039) ? _12932 : _12933), 2147483584u) >> 2u) * 4 + 0)));
                        uint _12942 = _12922 + 16u;
                        uint _12943 = _12942 + _10039;
                        _12951 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12943 < _10039) ? _12942 : _12943), 2147483584u) >> 2u) * 4 + 0)));
                        uint _12952 = _12922 + 20u;
                        uint _12953 = _12952 + _10039;
                        _12961 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12953 < _10039) ? _12952 : _12953), 2147483584u) >> 2u) * 4 + 0)));
                        uint _12962 = _12922 + 24u;
                        uint _12963 = _12962 + _10039;
                        _12971 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12963 < _10039) ? _12962 : _12963), 2147483584u) >> 2u) * 4 + 0)));
                        uint _12972 = _12922 + 28u;
                        uint _12973 = _12972 + _10039;
                        _12980 = asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_12973 < _10039) ? _12972 : _12973), 2147483584u) >> 2u) * 4 + 0));
                        uint _12981 = _12922 + 32u;
                        uint _12982 = _12981 + _10039;
                        uint _12986 = min(((_12982 < _10039) ? _12981 : _12982), 2147483584u) >> 2u;
                        float3 _12996 = asfloat(heap_ByteAddressBuffer(_10027).Load3(_12986 * 4 + 0));
                        _12997 = _12996.x;
                        _12998 = _12996.y;
                        _12999 = _12996.z;
                        uint _13000 = _12922 + 44u;
                        uint _13001 = _13000 + _10039;
                        uint _13005 = min(((_13001 < _10039) ? _13000 : _13001), 2147483584u) >> 2u;
                        float3 _13015 = asfloat(heap_ByteAddressBuffer(_10027).Load3(_13005 * 4 + 0));
                        _13016 = _13015.x;
                        _13017 = _13015.y;
                        _13018 = _13015.z;
                        _13019 = int(_12892) < int(_12775);
                        uint _13039;
                        if (_13019)
                        {
                            uint _13022 = (_12892 == 4u) ? _12869 : (_12899 >> 8u);
                            uint _13025 = ((255u & _13022) * 80u) + 12u;
                            uint _13026 = _13025 + _10039;
                            _12900 = _13022;
                            _13039 = asuint(spvUnpackHalf2x16(asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_13026 < _10039) ? _13025 : _13026), 2147483584u) >> 2u) * 4 + 0))) & 65535u).x);
                        }
                        else
                        {
                            _12900 = _12899;
                            _13039 = _12847;
                        }
                        precise float _13046 = (-0.0f) - spvUnpackHalf2x16(_12951).x;
                        float _13049 = mad(_12870, 1.0f, _13046);
                        uint _13053 = (12616645u * (((_12919 + _12921) << 8u) >> 8u)) + 1013904223u;
                        precise float _13055 = 1.0f / mad(spvUnpackHalf2x16(_12951 >> 16u).x, 1.0f, _13046);
                        float _13058 = mad(spvUnpackHalf2x16(_12961).x, 0.00999999977648258209228515625f, 0.0f);
                        uint _13062 = (12616645u * ((_13053 << 8u) >> 8u)) + 1013904223u;
                        float _13066 = mad(spvUnpackHalf2x16(_12961 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                        uint _13070 = (12616645u * ((_13062 << 8u) >> 8u)) + _13053;
                        float2 _13073 = spvUnpackHalf2x16((_12931 >> 16u) & 65535u);
                        float _13074 = _13073.x;
                        uint _13075 = asuint(_13074);
                        precise float _13076 = _13049 * _13055;
                        uint _13086 = (12616645u * ((_13070 << 8u) >> 8u)) + _13062;
                        float _13088 = asfloat(_12909);
                        precise float _13089 = _12997 * _13088;
                        bool _13090 = _12997 == 0.0f;
                        bool _13091 = _13088 == 0.0f;
                        float _13094 = asfloat(_12911);
                        precise float _13095 = _12997 * _13094;
                        bool _13096 = _13094 == 0.0f;
                        uint _13099 = 28u & (_12931 >> 6u);
                        uint _13110 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 1760u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                        bool _13112 = (_13110 >> 31u) != 0u;
                        uint _13115 = min((_13112 ? 606783u : _13110), 999999u);
                        uint _13125 = _13112 ? (_13110 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_13110, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                        uint _13126 = 1548u + _13125;
                        float _13134 = asfloat(heap_ByteAddressBuffer(_13115).Load<uint>((min(((_13126 < _13125) ? 1548u : _13126), 2147483584u) >> 2u) * 4 + 0));
                        float _13135 = asfloat(_12907);
                        precise float _13136 = _12997 * _13135;
                        bool _13137 = _13135 == 0.0f;
                        float _13140 = asfloat(_12903);
                        uint _13142 = (_13086 >> 12u) ^ _13086;
                        precise float _13143 = _13016 * _13088;
                        bool _13144 = _13016 == 0.0f;
                        precise float _13147 = _13016 * _13135;
                        precise float _13150 = _13016 * _13094;
                        float4 _13169 = heap_Texture1D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_148 + 288u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(((_13049 == 0.0f) || (_13055 == 0.0f)) ? 0.0f : _13076, 0.0f, 1.0f), 0.0f);
                        float _13170 = _13169.x;
                        uint _13174 = (12616645u * ((_13142 << 8u) >> 8u)) + ((_13070 >> 12u) ^ _13070);
                        float _13180 = mad(spvUnpackHalf2x16(_12941 >> 16u).x, asfloat(_10014), 0.0f);
                        float _13181 = asfloat(_12905);
                        uint _13187 = (12616645u * ((_13174 << 8u) >> 8u)) + _13142;
                        float _13188 = asfloat(_12913);
                        uint _13192 = (_13174 >> 12u) ^ _13174;
                        precise float _13195 = _13134 * 0.15915493667125701904296875f;
                        float _13197 = _13195;
                        uint _13201 = (12616645u * ((_13192 << 8u) >> 8u)) + 1013904223u;
                        precise float _13204 = _13058 * _13197;
                        bool _13206 = _13197 == 0.0f;
                        float _13208 = _13204;
                        precise float _13209 = _13066 * _13197;
                        float _13212 = _13209;
                        uint _13216 = (12616645u * ((_13201 << 8u) >> 8u)) + 1013904223u;
                        float _13219 = asfloat(_12917);
                        float _13220 = mad(_12999, _13219, mad(_12998, _13140, (_13090 || _13091) ? 0.0f : _13089));
                        uint _13225 = (12616645u * ((_13216 << 8u) >> 8u)) + _13201;
                        precise float _13226 = float(16777215u & _13192) + _12740;
                        precise float _13227 = float((16777215u & _13187) ^ (_13187 >> 12u)) + _12736;
                        float _13235 = asfloat(_13039);
                        precise float _13236 = _13235 * _13235;
                        uint _13240 = (12616645u * ((_13225 << 8u) >> 8u)) + _13216;
                        precise float _13241 = 5.9604644775390625e-08f * _13226;
                        float _13243 = _13241;
                        precise float _13245 = 5.9604644775390625e-08f * _13227;
                        float _13247 = _13245;
                        float2 _13251 = spvUnpackHalf2x16(_12971);
                        float _13252 = _13251.x;
                        precise float _13253 = (-0.0f) - _13252;
                        float _13256 = asfloat(_12915);
                        float _13257 = mad(_12999, _13256, mad(_12998, _13181, (_13090 || _13096) ? 0.0f : _13095));
                        float _13259 = mad(_13018, _13219, mad(_13017, _13140, (_13144 || _13091) ? 0.0f : _13143));
                        float _13260 = asfloat(_12901);
                        float _13261 = mad(_13018, _13260, mad(_13017, _13188, (_13144 || _13137) ? 0.0f : _13147));
                        uint _13262 = (_13240 >> 12u) ^ _13240;
                        float _13263 = mad(_12999, _13260, mad(_12998, _13188, (_13090 || _13137) ? 0.0f : _13136));
                        float _13264 = mad(_13018, _13256, mad(_13017, _13181, (_13144 || _13096) ? 0.0f : _13150));
                        precise float _13265 = 1.0f / ((((953267991u | _13075) & 2147483647u) == 0u) ? asfloat(953267991u & _13075) : max(9.9999997473787516355514526367188e-05f, _13074));
                        precise float _13266 = _13236 * _13236;
                        uint _13270 = (12616645u * ((_13262 << 8u) >> 8u)) + ((_13225 >> 12u) ^ _13225);
                        precise float _13271 = _13261 * _13257;
                        bool _13272 = _13261 == 0.0f;
                        bool _13273 = _13257 == 0.0f;
                        precise float _13276 = _13259 * _13263;
                        bool _13277 = _13259 == 0.0f;
                        bool _13278 = _13263 == 0.0f;
                        uint _13284 = (12616645u * ((_13270 << 8u) >> 8u)) + _13262;
                        _12920 = (_13270 >> 12u) ^ _13270;
                        float _13292 = mad(1.1920928955078125e-07f, float((16777215u & _13284) ^ (_13284 >> 12u)), -1.0f);
                        float _13293 = mad(1.1920928955078125e-07f, float(16777215u & _12920), -1.0f);
                        precise float _13294 = _13292 * _13292;
                        float _13296 = rsqrt(mad(_13293, _13293, _13294));
                        precise float _13297 = _13292 * _13296;
                        bool _13299 = _13296 == 0.0f;
                        float _13301 = ((_13292 == 0.0f) || _13299) ? 0.0f : _13297;
                        precise float _13302 = _13293 * _13296;
                        float _13305 = ((_13293 == 0.0f) || _13299) ? 0.0f : _13302;
                        uint _13320 = min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3840u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                        uint _13323 = min(67u, 2047u);
                        float4 _13327 = heap_Texture2D_float4(_13320).SampleLevel(heap_sampler(_13323), float2(mad(_13208, _13305, _13243), mad(_13208, _13301, _13247)), 0.0f);
                        float _13329 = _13327.x;
                        float _13330 = _13327.y;
                        float4 _13331 = heap_Texture2D_float4(_13320).SampleLevel(heap_sampler(_13323), float2(mad(_13212, _13305, _13243), mad(_13212, _13301, _13247)), 0.0f);
                        uint _13336 = ((_13099 + 31248u) - 31152u) >> 2u;
                        uint _13342 = ((_13099 + 31216u) - 31152u) >> 2u;
                        uint _13350 = ((_13099 + 31152u) - 31152u) >> 2u;
                        uint _13356 = ((_13099 + 31184u) - 31152u) >> 2u;
                        float _13364 = asfloat(_12888 ? _12882 : 0u);
                        precise float _13365 = _13220 * _13364;
                        bool _13366 = _13220 == 0.0f;
                        bool _13367 = _13364 == 0.0f;
                        precise float _13370 = _13259 * _13364;
                        float _13373 = asfloat(_12888 ? _12887 : 0u);
                        float _13376 = asfloat(_12888 ? _12877 : 0u);
                        precise float _13379 = _13180 * _13170;
                        float _13383 = ((_13180 == 0.0f) || (_13170 == 0.0f)) ? 0.0f : _13379;
                        float _13384 = mad(_13383, mad(spvUnpackHalf2x16(_12971 >> 16u).x, 1.0f, _13253), _13252);
                        precise float _13385 = _13383 * _12980;
                        float _13389 = ((_13383 == 0.0f) || (_12980 == 0.0f)) ? 0.0f : _13385;
                        precise float _13390 = _13264 * _13220;
                        bool _13391 = _13264 == 0.0f;
                        precise float _13396 = _13331.x - _13329;
                        precise float _13397 = _13396 * 2.0f;
                        precise float _13398 = _13331.y - _13330;
                        precise float _13399 = _13398 * 2.0f;
                        float _13402 = mad(_13236, asfloat(_106[(_13336 > 67u) ? 67u : _13336]), asfloat(_106[(_13342 > 67u) ? 67u : _13342]));
                        float _13403 = mad(_13397, _13383, mad(_13329, 2.0f, -1.0f));
                        float _13404 = mad(_13399, _13383, mad(_13330, 2.0f, -1.0f));
                        precise float _13405 = _13402 * _13235;
                        float _13409 = _13405;
                        precise float _13410 = _13403 * _13384;
                        bool _13412 = _13384 == 0.0f;
                        precise float _13415 = _13404 * _13384;
                        float _13419 = asfloat(_106[(_13350 > 67u) ? 67u : _13350]);
                        precise float _13420 = _13236 * _13419;
                        precise float _13425 = _13409 * _13265;
                        float _13429 = ((_13409 == 0.0f) || (_13265 == 0.0f)) ? 0.0f : _13425;
                        float _13430 = mad(mad(_13263, _13376, mad(_13257, _13373, (_13366 || _13367) ? 0.0f : _13365)), _13389, ((_13403 == 0.0f) || _13412) ? 0.0f : _13410);
                        float _13431 = mad(mad(_13261, _13376, mad(_13264, _13373, (_13277 || _13367) ? 0.0f : _13370)), _13389, ((_13404 == 0.0f) || _13412) ? 0.0f : _13415);
                        float _13433 = mad(asfloat(_106[(_13356 > 67u) ? 67u : _13356]), _13266, _13420);
                        precise float _13434 = (-0.0f) - ((_13272 || _13273) ? 0.0f : _13271);
                        float _13435 = mad(_13264, _13263, _13434);
                        precise float _13436 = (-0.0f) - ((_13277 || _13278) ? 0.0f : _13276);
                        float _13437 = mad(_13261, _13220, _13436);
                        precise float _13438 = _13429 * _13430;
                        bool _13439 = _13429 == 0.0f;
                        bool _13440 = _13430 == 0.0f;
                        float _13442 = (_13439 || _13440) ? 0.0f : _13438;
                        precise float _13443 = _13429 * _13431;
                        bool _13444 = _13431 == 0.0f;
                        float _13446 = (_13439 || _13444) ? 0.0f : _13443;
                        precise float _13447 = _13433 * _13430;
                        bool _13448 = _13433 == 0.0f;
                        float _13450 = (_13448 || _13440) ? 0.0f : _13447;
                        precise float _13451 = (-0.0f) - ((_13391 || _13366) ? 0.0f : _13390);
                        float _13452 = mad(_13259, _13257, _13451);
                        precise float _13453 = _13433 * _13431;
                        float _13455 = (_13448 || _13444) ? 0.0f : _13453;
                        precise float _13456 = (-0.0f) - _13442;
                        float _13457 = mad(_13435, _13456, _13220);
                        float _13458 = mad(_13442, _13442, 1.0f);
                        precise float _13460 = _13450 * _13220;
                        bool _13461 = _13450 == 0.0f;
                        precise float _13464 = 1.0f / _13442;
                        float _13465 = mad(_13446, _13446, 1.0f);
                        float _13466 = mad(_13437, _13456, _13257);
                        precise float _13467 = _13457 * _13457;
                        float _13469 = rsqrt(_13458);
                        precise float _13470 = _13450 * _13257;
                        float _13473 = mad(_13452, _13456, _13263);
                        float _13475 = mad(_13446, _13259, mad(_13442, _13220, _13435));
                        precise float _13476 = 1.0f / _13446;
                        precise float _13478 = (-0.0f) - _13446;
                        float _13479 = mad(_13435, _13478, _13259);
                        precise float _13480 = _13450 * _13263;
                        precise float _13483 = _13450 * _13464;
                        float _13486 = (_13461 || (_13464 == 0.0f)) ? 0.0f : _13483;
                        precise float _13488 = _13455 * _13264;
                        bool _13489 = _13455 == 0.0f;
                        precise float _13492 = _13455 * _13259;
                        precise float _13495 = _13455 * _13261;
                        float _13498 = mad(_13446, _13264, mad(_13442, _13257, _13437));
                        float _13499 = rsqrt(_13465);
                        precise float _13500 = _13475 * _13475;
                        precise float _13501 = _13455 * _13476;
                        float _13504 = (_13489 || (_13476 == 0.0f)) ? 0.0f : _13501;
                        float _13506 = mad(_13437, _13478, _13264);
                        precise float _13508 = (-1.0f) + sqrt(_13458);
                        precise float _13509 = _13479 * _13479;
                        float _13510 = mad(_13452, _13478, _13261);
                        float _13511 = mad(_13446, _13261, mad(_13442, _13263, _13452));
                        float _13513 = rsqrt(mad(_13473, _13473, mad(_13466, _13466, _13467)));
                        precise float _13514 = _13486 * _13508;
                        precise float _13523 = (-1.0f) + sqrt(_13465);
                        precise float _13528 = _13504 * _13523;
                        float _13535 = rsqrt(mad(_13511, _13511, mad(_13498, _13498, _13500)));
                        float _13536 = asfloat((0.001000000047497451305389404296875f < abs(_13442)) ? asuint(((_13486 == 0.0f) || (_13508 == 0.0f)) ? 0.0f : _13514) : 0u);
                        precise float _13537 = (-0.0f) - ((_13461 || _13273) ? 0.0f : _13470);
                        float _13538 = mad(_13536, _13437, _13537);
                        precise float _13539 = _13513 * _13466;
                        bool _13540 = _13513 == 0.0f;
                        _12912 = asuint((_13540 || (_13466 == 0.0f)) ? 0.0f : _13539);
                        precise float _13545 = _13513 * _13457;
                        _12910 = asuint((_13540 || (_13457 == 0.0f)) ? 0.0f : _13545);
                        precise float _13549 = _13513 * _13473;
                        _12908 = asuint((_13540 || (_13473 == 0.0f)) ? 0.0f : _13549);
                        precise float _13553 = (-0.0f) - ((_13461 || _13366) ? 0.0f : _13460);
                        float _13554 = mad(_13536, _13435, _13553);
                        precise float _13555 = (-0.0f) - ((_13461 || _13278) ? 0.0f : _13480);
                        float _13556 = mad(_13536, _13452, _13555);
                        float _13557 = rsqrt(mad(_13510, _13510, mad(_13506, _13506, _13509)));
                        float _13558 = asfloat((0.001000000047497451305389404296875f < abs(_13446)) ? asuint(((_13504 == 0.0f) || (_13523 == 0.0f)) ? 0.0f : _13528) : 0u);
                        precise float _13559 = (-0.0f) - ((_13489 || _13391) ? 0.0f : _13488);
                        precise float _13561 = (-0.0f) - ((_13489 || _13277) ? 0.0f : _13492);
                        precise float _13563 = (-0.0f) - ((_13489 || _13272) ? 0.0f : _13495);
                        precise float _13565 = _13538 * _13469;
                        bool _13567 = _13469 == 0.0f;
                        precise float _13570 = _13554 * _13469;
                        precise float _13574 = _13556 * _13469;
                        precise float _13578 = _13535 * _13498;
                        bool _13579 = _13535 == 0.0f;
                        _12916 = asuint((_13579 || (_13498 == 0.0f)) ? 0.0f : _13578);
                        precise float _13583 = (-0.0f) - mad(_13558, _13437, _13559);
                        precise float _13584 = (-0.0f) - (((_13538 == 0.0f) || _13567) ? 0.0f : _13565);
                        precise float _13586 = (-0.0f) - mad(_13558, _13435, _13561);
                        precise float _13587 = (-0.0f) - (((_13554 == 0.0f) || _13567) ? 0.0f : _13570);
                        precise float _13589 = (-0.0f) - mad(_13558, _13452, _13563);
                        precise float _13590 = (-0.0f) - (((_13556 == 0.0f) || _13567) ? 0.0f : _13574);
                        precise float _13592 = _13557 * _13506;
                        bool _13593 = _13557 == 0.0f;
                        _12906 = asuint((_13593 || (_13506 == 0.0f)) ? 0.0f : _13592);
                        precise float _13597 = _13557 * _13479;
                        _12904 = asuint((_13593 || (_13479 == 0.0f)) ? 0.0f : _13597);
                        precise float _13601 = _13557 * _13510;
                        _12914 = asuint((_13593 || (_13510 == 0.0f)) ? 0.0f : _13601);
                        precise float _13605 = _13535 * _13475;
                        _12918 = asuint((_13579 || (_13475 == 0.0f)) ? 0.0f : _13605);
                        precise float _13609 = _13535 * _13511;
                        _12902 = asuint((_13579 || (_13511 == 0.0f)) ? 0.0f : _13609);
                        float _13613 = asfloat((_12891 == 0u) ? _12510 : 1065353216u);
                        _12898 = asuint(mad(mad(_13583, _13499, _13584), _13613, asfloat(_12897)));
                        _12896 = asuint(mad(mad(_13586, _13499, _13587), _13613, asfloat(_12895)));
                        _12894 = asuint(mad(mad(_13589, _13499, _13590), _13613, asfloat(_12893)));
                        if (_12892 == _12775)
                        {
                            _19262 = false;
                            _18921 = true;
                            break;
                        }
                        else
                        {
                            uint _12890 = _12889 + 1u;
                            if (_12890 < 1048576u)
                            {
                                _12889 = _12890;
                                _12891 = _12892;
                                _12893 = _12894;
                                _12895 = _12896;
                                _12897 = _12898;
                                _12899 = _12900;
                                _12901 = _12902;
                                _12903 = _12904;
                                _12905 = _12906;
                                _12907 = _12908;
                                _12909 = _12910;
                                _12911 = _12912;
                                _12913 = _12914;
                                _12915 = _12916;
                                _12917 = _12918;
                                _12919 = _12920;
                                continue;
                            }
                            else
                            {
                                _19262 = true;
                                _18921 = false;
                                break;
                            }
                        }
                    }
                    uint _19049;
                    uint _19050;
                    uint _19051;
                    uint _19052;
                    uint _19053;
                    uint _19054;
                    uint _19055;
                    uint _19056;
                    uint _19057;
                    uint _19058;
                    uint _19059;
                    uint _19060;
                    uint _19061;
                    uint _19062;
                    uint _19063;
                    uint _19064;
                    uint _19065;
                    uint _19066;
                    uint _19067;
                    uint _19068;
                    uint _19069;
                    uint _19070;
                    uint _19071;
                    uint _19072;
                    uint _19073;
                    bool _19271;
                    if (_18921)
                    {
                        _19049 = _12894;
                        _19050 = _12896;
                        _19051 = _12898;
                        _19052 = 260u;
                        _19053 = 261u;
                        _19054 = 262u;
                        _19055 = 263u;
                        _19056 = 268u;
                        _19057 = 269u;
                        _19058 = 270u;
                        _19059 = 271u;
                        _19060 = asuint(_12870);
                        _19061 = _12877;
                        _19062 = _12882;
                        _19063 = _12887;
                        _19064 = _12902;
                        _19065 = _12904;
                        _19066 = _12906;
                        _19067 = _12908;
                        _19068 = _12910;
                        _19069 = _12912;
                        _19070 = _12914;
                        _19071 = _12916;
                        _19072 = _12918;
                        _19073 = _12920;
                        _19271 = true;
                    }
                    else
                    {
                        _19049 = _1797;
                        _19050 = _1797;
                        _19051 = _1797;
                        _19052 = _1797;
                        _19053 = _1797;
                        _19054 = _1797;
                        _19055 = _1797;
                        _19056 = _1797;
                        _19057 = _1797;
                        _19058 = _1797;
                        _19059 = _1797;
                        _19060 = _1797;
                        _19061 = _1797;
                        _19062 = _1797;
                        _19063 = _1797;
                        _19064 = _1797;
                        _19065 = _1797;
                        _19066 = _1797;
                        _19067 = _1797;
                        _19068 = _1797;
                        _19069 = _1797;
                        _19070 = _1797;
                        _19071 = _1797;
                        _19072 = _1797;
                        _19073 = _1797;
                        _19271 = false;
                    }
                    _13622 = _19049;
                    _13623 = _19050;
                    _13624 = _19051;
                    _13625 = _19052;
                    _13626 = _19053;
                    _13627 = _19054;
                    _13628 = _19055;
                    _13629 = _19056;
                    _13630 = _19057;
                    _13631 = _19058;
                    _13632 = _19059;
                    _13633 = _19060;
                    _13634 = _19061;
                    _13635 = _19062;
                    _13636 = _19063;
                    _13637 = _19064;
                    _13638 = _19065;
                    _13639 = _19066;
                    _13640 = _19067;
                    _13641 = _19068;
                    _13642 = _19069;
                    _13643 = _19070;
                    _13644 = _19071;
                    _13645 = _19072;
                    _13646 = _19073;
                    _19263 = _19262;
                    _18919 = _19271;
                }
                uint _18992;
                uint _18993;
                uint _18994;
                bool _19270;
                if (_18919)
                {
                    float _13648 = asfloat(_13633);
                    precise float _13651 = (-0.0f) - spvUnpackHalf2x16(_12609).x;
                    float _13652 = mad(_13648, 1.0f, _13651);
                    uint _13657 = (12616645u * (((_13646 + _1212) << 8u) >> 8u)) + 1013904223u;
                    uint _13661 = (12616645u * ((_13657 << 8u) >> 8u)) + 1013904223u;
                    uint _13665 = (12616645u * ((_13661 << 8u) >> 8u)) + _13657;
                    uint _13669 = (12616645u * ((_13665 << 8u) >> 8u)) + _13661;
                    uint _13673 = (_13669 >> 12u) ^ _13669;
                    uint _13677 = (12616645u * ((_13673 << 8u) >> 8u)) + ((_13665 >> 12u) ^ _13665);
                    uint _13679 = (_13677 >> 12u) ^ _13677;
                    uint _13683 = (12616645u * ((_13677 << 8u) >> 8u)) + _13673;
                    float2 _13686 = spvUnpackHalf2x16((_12570 >> 16u) & 65535u);
                    float _13687 = _13686.x;
                    uint _13688 = asuint(_13687);
                    uint _13692 = (12616645u * ((_13679 << 8u) >> 8u)) + 1013904223u;
                    uint _13696 = (12616645u * ((_13692 << 8u) >> 8u)) + 1013904223u;
                    uint _13700 = (12616645u * ((_13696 << 8u) >> 8u)) + _13692;
                    uint _13704 = (12616645u * ((_13700 << 8u) >> 8u)) + _13696;
                    uint _13708 = (_13704 >> 12u) ^ _13704;
                    uint _13717 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 1760u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                    bool _13719 = (_13717 >> 31u) != 0u;
                    uint _13722 = min((_13719 ? 606783u : _13717), 999999u);
                    uint _13732 = _13719 ? (_13717 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_13717, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                    uint _13733 = 1548u + _13732;
                    float _13740 = asfloat(heap_ByteAddressBuffer(_13722).Load<uint>((min(((_13733 < _13732) ? 1548u : _13733), 2147483584u) >> 2u) * 4 + 0));
                    uint _13744 = (12616645u * ((_13708 << 8u) >> 8u)) + ((_13700 >> 12u) ^ _13700);
                    uint _13748 = (12616645u * ((_13744 << 8u) >> 8u)) + _13708;
                    float _13759 = mad(1.1920928955078125e-07f, float((16777215u & _13744) ^ (_13744 >> 12u)), -1.0f);
                    uint _13760 = asuint(_13759);
                    precise float _13762 = _13740 * 0.15915493667125701904296875f;
                    float _13764 = _13762;
                    float _13765 = mad(1.1920928955078125e-07f, float((16777215u & _13748) ^ (_13748 >> 12u)), -1.0f);
                    float _13773 = mad(spvUnpackHalf2x16(_12619).x, 0.00999999977648258209228515625f, 0.0f);
                    precise float _13775 = _13765 * _13765;
                    precise float _13776 = 1.0f / mad(spvUnpackHalf2x16(_12609 >> 16u).x, 1.0f, _13651);
                    float _13780 = mad(spvUnpackHalf2x16(_12619 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                    float _13782 = rsqrt(mad(_13759, _13759, _13775));
                    precise float _13784 = _13765 * _13782;
                    bool _13786 = _13782 == 0.0f;
                    float _13788 = ((_13765 == 0.0f) || _13786) ? 0.0f : _13784;
                    precise float _13789 = _13759 * _13782;
                    float _13792 = ((_13759 == 0.0f) || _13786) ? 0.0f : _13789;
                    precise float _13793 = _13652 * _13776;
                    float _13798 = clamp(((_13652 == 0.0f) || (_13776 == 0.0f)) ? 0.0f : _13793, 0.0f, 1.0f);
                    uint _13799 = 0u;
                    uint _13801 = _13760;
                    uint _13800;
                    uint _13802;
                    uint64_t _13814;
                    uint64_t _13823;
                    uint _13835;
                    uint _13838;
                    bool _13848;
                    for (;;)
                    {
                        uint _13803 = WaveReadLaneFirst(_13625);
                        uint _13804 = WaveReadLaneFirst(_13626);
                        uint _13805 = WaveReadLaneFirst(_13627);
                        uint _13806 = WaveReadLaneFirst(_13628);
                        _13814 = uint64_t(_13625) | (uint64_t(_13626) << 32ull);
                        bool _13815 = (uint64_t(_13803) | (uint64_t(_13804) << 32ull)) == _13814;
                        _13823 = uint64_t(_13627) | (uint64_t(_13628) << 32ull);
                        bool _13824 = (uint64_t(_13805) | (uint64_t(_13806) << 32ull)) == _13823;
                        _13835 = min(asuint(asfloat(table_lists.Load<uint>((min((((_148 + 288u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                        _13838 = min(65u, 2047u);
                        _13802 = (_13824 && _13815) ? asuint(heap_Texture1D_float4(_13835).SampleLevel(heap_sampler(_13838), _13798, 0.0f).x) : _13801;
                        _13800 = _13799 + 1u;
                        _13848 = (_13824 ? (!_13815) : true) && (_13800 < 1048576u);
                        if (_13848)
                        {
                            _13799 = _13800;
                            _13801 = _13802;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    precise float _13849 = float(16777215u & _13679) + _12740;
                    precise float _13850 = float((16777215u & _13683) ^ (_13683 >> 12u)) + _12736;
                    uint _13851 = asuint(_13850);
                    float _13855 = asfloat(_10014);
                    float _13856 = mad(spvUnpackHalf2x16(_12599 >> 16u).x, _13855, 0.0f);
                    precise float _13857 = _13773 * _13764;
                    bool _13859 = _13764 == 0.0f;
                    float _13861 = _13857;
                    precise float _13862 = _13780 * _13764;
                    float _13865 = _13862;
                    uint _13866 = asuint(_13865);
                    precise float _13867 = 5.9604644775390625e-08f * _13849;
                    float _13869 = _13867;
                    precise float _13870 = 5.9604644775390625e-08f * _13850;
                    float _13872 = _13870;
                    float _13873 = asfloat(_13802);
                    precise float _13874 = _13856 * _13873;
                    float _13878 = ((_13856 == 0.0f) || (_13873 == 0.0f)) ? 0.0f : _13874;
                    float _13879 = mad(_13861, _13792, _13869);
                    uint _13880 = asuint(_13879);
                    float _13881 = mad(_13861, _13788, _13872);
                    uint _13882 = asuint(_13881);
                    float _13883 = mad(_13865, _13792, _13869);
                    float _13884 = mad(_13865, _13788, _13872);
                    uint _13885 = 0u;
                    uint _13887 = _13866;
                    uint _13889 = _13851;
                    uint _13886;
                    uint _13888;
                    uint _13890;
                    uint64_t _13902;
                    uint64_t _13911;
                    uint _13923;
                    uint _13926;
                    bool _13939;
                    for (;;)
                    {
                        uint _13891 = WaveReadLaneFirst(_13629);
                        uint _13892 = WaveReadLaneFirst(_13630);
                        uint _13893 = WaveReadLaneFirst(_13631);
                        uint _13894 = WaveReadLaneFirst(_13632);
                        _13902 = uint64_t(_13629) | (uint64_t(_13630) << 32ull);
                        bool _13903 = (uint64_t(_13891) | (uint64_t(_13892) << 32ull)) == _13902;
                        _13911 = uint64_t(_13631) | (uint64_t(_13632) << 32ull);
                        bool _13912 = (uint64_t(_13893) | (uint64_t(_13894) << 32ull)) == _13911;
                        bool _13913 = _13912 && _13903;
                        _13923 = min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3840u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                        _13926 = min(67u, 2047u);
                        float4 _13930 = heap_Texture2D_float4(_13923).SampleLevel(heap_sampler(_13926), float2(_13879, _13881), 0.0f);
                        _13888 = _13913 ? asuint(_13930.x) : _13887;
                        _13890 = _13913 ? asuint(_13930.y) : _13889;
                        _13886 = _13885 + 1u;
                        _13939 = (_13912 ? (!_13903) : true) && (_13886 < 1048576u);
                        if (_13939)
                        {
                            _13885 = _13886;
                            _13887 = _13888;
                            _13889 = _13890;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    float _13940 = asfloat(_13888);
                    float _13942 = asfloat(_13890);
                    uint _13944 = 0u;
                    uint _13946 = _13880;
                    uint _13948 = _13882;
                    uint _13945;
                    uint _13947;
                    uint _13949;
                    bool _13975;
                    for (;;)
                    {
                        uint _13950 = WaveReadLaneFirst(_13629);
                        uint _13951 = WaveReadLaneFirst(_13630);
                        uint _13952 = WaveReadLaneFirst(_13631);
                        uint _13953 = WaveReadLaneFirst(_13632);
                        bool _13958 = (uint64_t(_13950) | (uint64_t(_13951) << 32ull)) == _13902;
                        bool _13963 = (uint64_t(_13952) | (uint64_t(_13953) << 32ull)) == _13911;
                        bool _13964 = _13963 && _13958;
                        float4 _13966 = heap_Texture2D_float4(_13923).SampleLevel(heap_sampler(_13926), float2(_13883, _13884), 0.0f);
                        _13947 = _13964 ? asuint(_13966.x) : _13946;
                        _13949 = _13964 ? asuint(_13966.y) : _13948;
                        _13945 = _13944 + 1u;
                        _13975 = (_13963 ? (!_13958) : true) && (_13945 < 1048576u);
                        if (_13975)
                        {
                            _13944 = _13945;
                            _13946 = _13947;
                            _13948 = _13949;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    precise float _13977 = asfloat(_13947) - _13940;
                    precise float _13978 = _13977 * 2.0f;
                    precise float _13980 = asfloat(_13949) - _13942;
                    precise float _13981 = _13980 * 2.0f;
                    float _13982 = asfloat(_13640);
                    precise float _13983 = _13982 * _12655;
                    bool _13984 = _13982 == 0.0f;
                    bool _13985 = _12655 == 0.0f;
                    bool _13988 = 9.9999997473787516355514526367188e-05f < _13648;
                    float _13990 = mad(_13978, _13878, mad(_13940, 2.0f, -1.0f));
                    float _13991 = asfloat(_13642);
                    precise float _13992 = _13991 * _12655;
                    bool _13993 = _13991 == 0.0f;
                    float _13996 = mad(_13981, _13878, mad(_13942, 2.0f, -1.0f));
                    float _13997 = asfloat(_13641);
                    precise float _13998 = _13997 * _12655;
                    bool _13999 = _13997 == 0.0f;
                    float _14002 = asfloat(_13643);
                    uint _14004 = 28u & (_12570 >> 6u);
                    float _14005 = asfloat(_13639);
                    precise float _14007 = _13878 * _12638;
                    float _14011 = ((_13878 == 0.0f) || (_12638 == 0.0f)) ? 0.0f : _14007;
                    float _14012 = asfloat(_13638);
                    float _14014 = asfloat(_13637);
                    float _14015 = mad(_12657, _14014, mad(_12656, _14002, (_13984 || _13985) ? 0.0f : _13983));
                    float _14016 = asfloat(_13644);
                    float _14017 = mad(_12657, _14016, mad(_12656, _14005, (_13993 || _13985) ? 0.0f : _13992));
                    float _14019 = asfloat(_13645);
                    float _14020 = mad(_12657, _14019, mad(_12656, _14012, (_13999 || _13985) ? 0.0f : _13998));
                    precise float _14021 = _13991 * _12587;
                    bool _14022 = _12587 == 0.0f;
                    precise float _14026 = _13997 * _12587;
                    float _14029 = mad(_12589, _14016, mad(_12588, _14005, (_13993 || _14022) ? 0.0f : _14021));
                    precise float _14031 = _13982 * _12587;
                    float _14034 = mad(_12589, _14019, mad(_12588, _14012, (_13999 || _14022) ? 0.0f : _14026));
                    precise float _14037 = _14034 * _14015;
                    bool _14038 = _14034 == 0.0f;
                    bool _14039 = _14015 == 0.0f;
                    float _14042 = mad(_12589, _14014, mad(_12588, _14002, (_13984 || _14022) ? 0.0f : _14031));
                    precise float _14044 = (-0.0f) - ((_14038 || _14039) ? 0.0f : _14037);
                    float _14045 = mad(_14042, _14020, _14044);
                    precise float _14046 = _14042 * _14017;
                    bool _14047 = _14042 == 0.0f;
                    bool _14048 = _14017 == 0.0f;
                    precise float _14051 = (-0.0f) - ((_14047 || _14048) ? 0.0f : _14046);
                    float _14052 = mad(_14029, _14015, _14051);
                    precise float _14053 = _14029 * _14020;
                    bool _14054 = _14029 == 0.0f;
                    bool _14055 = _14020 == 0.0f;
                    precise float _14058 = (-0.0f) - ((_14054 || _14055) ? 0.0f : _14053);
                    float _14059 = mad(_14034, _14017, _14058);
                    float2 _14063 = spvUnpackHalf2x16(_12629);
                    float _14064 = _14063.x;
                    precise float _14065 = (-0.0f) - _14064;
                    float _14067 = mad(_13878, mad(spvUnpackHalf2x16(_12629 >> 16u).x, 1.0f, _14065), _14064);
                    precise float _14069 = _13990 * _14067;
                    bool _14071 = _14067 == 0.0f;
                    precise float _14074 = _13996 * _14067;
                    float _14078 = asfloat(_13988 ? _13635 : 0u);
                    precise float _14079 = _14020 * _14078;
                    bool _14080 = _14078 == 0.0f;
                    precise float _14083 = _14034 * _14078;
                    float _14086 = asfloat(_13988 ? _13636 : 0u);
                    float _14089 = asfloat(_13988 ? _13634 : 0u);
                    float _14092 = mad(mad(_14015, _14089, mad(_14017, _14086, (_14055 || _14080) ? 0.0f : _14079)), _14011, ((_13990 == 0.0f) || _14071) ? 0.0f : _14069);
                    float _14093 = mad(mad(_14042, _14089, mad(_14029, _14086, (_14038 || _14080) ? 0.0f : _14083)), _14011, ((_13996 == 0.0f) || _14071) ? 0.0f : _14074);
                    uint _14097 = ((_14004 + 31152u) - 31152u) >> 2u;
                    uint _14104 = ((_14004 + 31184u) - 31152u) >> 2u;
                    uint _14110 = ((_14004 + 31216u) - 31152u) >> 2u;
                    uint _14116 = ((_14004 + 31248u) - 31152u) >> 2u;
                    precise float _14121 = _12791 * _12791;
                    precise float _14122 = _14121 * _14121;
                    float _14123 = asfloat(_106[(_14097 > 67u) ? 67u : _14097]);
                    precise float _14124 = _14121 * _14123;
                    float _14130 = mad(asfloat(_106[(_14104 > 67u) ? 67u : _14104]), _14122, _14124);
                    float _14133 = mad(_14121, asfloat(_106[(_14116 > 67u) ? 67u : _14116]), asfloat(_106[(_14110 > 67u) ? 67u : _14110]));
                    precise float _14141 = _14130 * _14092;
                    bool _14142 = _14130 == 0.0f;
                    bool _14143 = _14092 == 0.0f;
                    float _14145 = (_14142 || _14143) ? 0.0f : _14141;
                    precise float _14146 = _14130 * _14093;
                    bool _14147 = _14093 == 0.0f;
                    float _14149 = (_14142 || _14147) ? 0.0f : _14146;
                    precise float _14150 = _14133 * _12791;
                    float _14154 = _14150;
                    precise float _14155 = 1.0f / ((((953267991u | _13688) & 2147483647u) == 0u) ? asfloat(953267991u & _13688) : max(9.9999997473787516355514526367188e-05f, _13687));
                    precise float _14156 = _14154 * _14155;
                    float _14160 = ((_14154 == 0.0f) || (_14155 == 0.0f)) ? 0.0f : _14156;
                    precise float _14161 = _14160 * _14092;
                    bool _14162 = _14160 == 0.0f;
                    float _14164 = (_14162 || _14143) ? 0.0f : _14161;
                    precise float _14165 = _14160 * _14093;
                    float _14167 = (_14162 || _14147) ? 0.0f : _14165;
                    float _14168 = mad(_14164, _14164, 1.0f);
                    float _14169 = mad(_14167, _14167, 1.0f);
                    precise float _14170 = 1.0f / _14164;
                    precise float _14175 = 1.0f / _14167;
                    float _14176 = rsqrt(_14168);
                    precise float _14177 = _14145 * _14170;
                    bool _14178 = _14145 == 0.0f;
                    float _14181 = (_14178 || (_14170 == 0.0f)) ? 0.0f : _14177;
                    precise float _14183 = _14149 * _14175;
                    bool _14184 = _14149 == 0.0f;
                    float _14187 = (_14184 || (_14175 == 0.0f)) ? 0.0f : _14183;
                    float _14188 = rsqrt(_14169);
                    precise float _14190 = (-1.0f) + sqrt(_14168);
                    precise float _14191 = _14181 * _14190;
                    precise float _14197 = _14149 * _14034;
                    precise float _14200 = (-1.0f) + sqrt(_14169);
                    precise float _14202 = _14145 * _14017;
                    precise float _14205 = _14187 * _14200;
                    float _14211 = asfloat((0.001000000047497451305389404296875f < abs(_14164)) ? asuint(((_14181 == 0.0f) || (_14190 == 0.0f)) ? 0.0f : _14191) : 0u);
                    precise float _14212 = (-0.0f) - ((_14178 || _14048) ? 0.0f : _14202);
                    float _14213 = mad(_14211, _14045, _14212);
                    precise float _14215 = _14145 * _14020;
                    precise float _14218 = _14145 * _14015;
                    float _14221 = asfloat((0.001000000047497451305389404296875f < abs(_14167)) ? asuint(((_14187 == 0.0f) || (_14200 == 0.0f)) ? 0.0f : _14205) : 0u);
                    precise float _14222 = (-0.0f) - ((_14184 || _14038) ? 0.0f : _14197);
                    precise float _14224 = (-0.0f) - ((_14178 || _14055) ? 0.0f : _14215);
                    float _14225 = mad(_14211, _14052, _14224);
                    precise float _14226 = (-0.0f) - ((_14178 || _14039) ? 0.0f : _14218);
                    float _14227 = mad(_14211, _14059, _14226);
                    precise float _14228 = _14213 * _14176;
                    bool _14230 = _14176 == 0.0f;
                    precise float _14233 = _14225 * _14176;
                    precise float _14237 = _14149 * _14029;
                    precise float _14240 = _14149 * _14042;
                    precise float _14243 = _14227 * _14176;
                    precise float _14247 = (-0.0f) - ((_14184 || _14054) ? 0.0f : _14237);
                    precise float _14249 = (-0.0f) - ((_14184 || _14047) ? 0.0f : _14240);
                    precise float _14251 = (-0.0f) - mad(_14221, _14052, _14222);
                    precise float _14252 = (-0.0f) - (((_14225 == 0.0f) || _14230) ? 0.0f : _14233);
                    precise float _14254 = (-0.0f) - mad(_14221, _14045, _14247);
                    precise float _14255 = (-0.0f) - (((_14213 == 0.0f) || _14230) ? 0.0f : _14228);
                    precise float _14257 = (-0.0f) - mad(_14221, _14059, _14249);
                    precise float _14258 = (-0.0f) - (((_14227 == 0.0f) || _14230) ? 0.0f : _14243);
                    float _14260 = asfloat(_12776 ? _12510 : 1065353216u);
                    float _14262 = mad(mad(_14251, _14188, _14252), _14260, asfloat(_13623));
                    float _14265 = mad(mad(_14254, _14188, _14255), _14260, asfloat(_13624));
                    float _14268 = mad(mad(_14257, _14188, _14258), _14260, asfloat(_13622));
                    uint _17297;
                    uint _17298;
                    uint _17299;
                    if (1.0f > _13855)
                    {
                        precise float _14272 = mad(_10133, _1525, _1567) - _9833;
                        precise float _14274 = mad(_10133, _1526, _1586) - _9834;
                        precise float _14276 = mad(_10133, _1527, _1590) - _9835;
                        uint _14277 = 92u + _10086;
                        float _14284 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14277 < _10086) ? 92u : _14277), 2147483584u) >> 2u) * 4 + 0));
                        uint _14285 = 140u + _10086;
                        uint _14293 = asuint(asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14285 < _10086) ? 140u : _14285), 2147483584u) >> 2u) * 4 + 0)));
                        precise float _14294 = _14284 * _1803;
                        float _14297 = _14294;
                        bool _14300 = (1u & (_14293 >> 2u)) == 1u;
                        uint _14717;
                        uint _14718;
                        uint _14719;
                        uint _14720;
                        uint _14721;
                        if (_10135)
                        {
                            _14717 = 0u;
                            _14718 = 0u;
                            _14719 = 0u;
                            _14720 = 0u;
                            _14721 = 0u;
                        }
                        else
                        {
                            uint _14699;
                            uint _14700;
                            uint _14701;
                            uint _14702;
                            uint _14703;
                            bool _18923;
                            uint _19012;
                            uint _19017;
                            uint _19022;
                            uint _19027;
                            uint _19032;
                            if (_14300)
                            {
                                uint _14544 = 488u + _10086;
                                uint _14552 = 492u + _10086;
                                uint _14560 = 496u + _10086;
                                uint _14568 = 524u + _10086;
                                float _14575 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14568 < _10086) ? 524u : _14568), 2147483584u) >> 2u) * 4 + 0));
                                uint _14576 = 528u + _10086;
                                float _14583 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14576 < _10086) ? 528u : _14576), 2147483584u) >> 2u) * 4 + 0));
                                uint _14584 = 532u + _10086;
                                float _14591 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14584 < _10086) ? 532u : _14584), 2147483584u) >> 2u) * 4 + 0));
                                uint _14592 = 540u + _10086;
                                float _14599 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14592 < _10086) ? 540u : _14592), 2147483584u) >> 2u) * 4 + 0));
                                precise float _14600 = _14272 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14544 < _10086) ? 488u : _14544), 2147483584u) >> 2u) * 4 + 0));
                                precise float _14601 = _14274 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14552 < _10086) ? 492u : _14552), 2147483584u) >> 2u) * 4 + 0));
                                precise float _14602 = _14276 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14560 < _10086) ? 496u : _14560), 2147483584u) >> 2u) * 4 + 0));
                                precise float _14603 = _14575 * _14600;
                                float _14607 = _14603;
                                precise float _14608 = _14583 * _14601;
                                float _14612 = _14608;
                                precise float _14613 = _14591 * _14602;
                                float _14617 = _14613;
                                precise float _14618 = _14599 * _14607;
                                bool _14619 = _14599 == 0.0f;
                                precise float _14623 = _14599 * _14612;
                                float _14627 = mad(_14612, _14599, -0.5f);
                                float _14629 = mad(_14607, _14599, -0.5f);
                                precise float _14631 = _14599 * _14617;
                                float _14635 = mad(_14617, _14599, -0.5f);
                                uint _14641 = 2147483647u & asuint(_14629);
                                uint _14644 = 2147483647u & asuint(_14627);
                                uint _14645 = 2147483647u & asuint(_14635);
                                uint _19011;
                                uint _19016;
                                uint _19021;
                                uint _19026;
                                uint _19031;
                                uint _19036;
                                uint _19039;
                                uint _19042;
                                uint _19045;
                                uint _19048;
                                bool _19274;
                                if ((abs(_14635) <= 0.5f) ? ((abs(_14629) <= 0.5f) ? (!(abs(_14627) <= 0.5f)) : true) : true)
                                {
                                    _19011 = 0u;
                                    _19016 = 0u;
                                    _19021 = 0u;
                                    _19026 = 0u;
                                    _19031 = 0u;
                                    _19036 = _1797;
                                    _19039 = _1797;
                                    _19042 = _1797;
                                    _19045 = _1797;
                                    _19048 = _1797;
                                    _19274 = false;
                                }
                                else
                                {
                                    float _14658 = (((_14641 | _14644) & 2147483647u) == 0u) ? asfloat(_14641 & _14644) : max(asfloat(_14641), asfloat(_14644));
                                    uint _14660 = asuint(_14658);
                                    precise float _14667 = (-0.5f) + ((((_14660 | _14645) & 2147483647u) == 0u) ? asfloat(_14660 & _14645) : max(_14658, asfloat(_14645)));
                                    precise float _14668 = (-10.0f) * _14667;
                                    float4 _14689 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5888u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_14618, _14623, _14631), 0.0f);
                                    _19011 = _1797;
                                    _19016 = _1797;
                                    _19021 = _1797;
                                    _19026 = _1797;
                                    _19031 = _1797;
                                    _19036 = asuint(_14689.x);
                                    _19039 = asuint(_14689.y);
                                    _19042 = asuint(_14689.z);
                                    _19045 = asuint(_14689.w);
                                    _19048 = asuint(clamp(_14668, 0.0f, 1.0f));
                                    _19274 = true;
                                }
                                _19012 = _19011;
                                _19017 = _19016;
                                _19022 = _19021;
                                _19027 = _19026;
                                _19032 = _19031;
                                _14699 = _19036;
                                _14700 = _19039;
                                _14701 = _19042;
                                _14702 = _19045;
                                _14703 = _19048;
                                _18923 = _19274;
                            }
                            else
                            {
                                uint _14305 = 296u + _10086;
                                uint _14313 = 300u + _10086;
                                uint _14321 = 304u + _10086;
                                uint _14329 = 332u + _10086;
                                float _14336 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14329 < _10086) ? 332u : _14329), 2147483584u) >> 2u) * 4 + 0));
                                uint _14337 = 336u + _10086;
                                float _14344 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14337 < _10086) ? 336u : _14337), 2147483584u) >> 2u) * 4 + 0));
                                uint _14345 = 340u + _10086;
                                float _14352 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14345 < _10086) ? 340u : _14345), 2147483584u) >> 2u) * 4 + 0));
                                uint _14353 = 348u + _10086;
                                float _14360 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14353 < _10086) ? 348u : _14353), 2147483584u) >> 2u) * 4 + 0));
                                precise float _14361 = _14272 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14305 < _10086) ? 296u : _14305), 2147483584u) >> 2u) * 4 + 0));
                                precise float _14362 = _14274 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14313 < _10086) ? 300u : _14313), 2147483584u) >> 2u) * 4 + 0));
                                precise float _14363 = _14276 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14321 < _10086) ? 304u : _14321), 2147483584u) >> 2u) * 4 + 0));
                                precise float _14364 = _14336 * _14361;
                                float _14368 = _14364;
                                precise float _14369 = _14344 * _14362;
                                float _14373 = _14369;
                                precise float _14374 = _14352 * _14363;
                                float _14378 = _14374;
                                float _14379 = mad(_14368, _14360, -0.5f);
                                float _14381 = mad(_14373, _14360, -0.5f);
                                float _14383 = mad(_14378, _14360, -0.5f);
                                precise float _14385 = _14360 * _14378;
                                bool _14386 = _14360 == 0.0f;
                                float _14389 = _14385;
                                precise float _14396 = _14360 * _14373;
                                float _14399 = _14396;
                                precise float _14400 = _14360 * _14368;
                                float _14403 = _14400;
                                uint _14404 = 2147483647u & asuint(_14383);
                                uint _14405 = 2147483647u & asuint(_14381);
                                uint _14406 = 2147483647u & asuint(_14379);
                                uint _19010;
                                uint _19015;
                                uint _19020;
                                uint _19025;
                                uint _19030;
                                uint _19035;
                                uint _19038;
                                uint _19041;
                                uint _19044;
                                uint _19047;
                                bool _19273;
                                if ((abs(_14383) <= 0.5f) ? ((abs(_14381) <= 0.5f) ? (!(abs(_14379) <= 0.5f)) : true) : true)
                                {
                                    _19010 = 0u;
                                    _19015 = 0u;
                                    _19020 = 0u;
                                    _19025 = 0u;
                                    _19030 = 0u;
                                    _19035 = _1797;
                                    _19038 = _1797;
                                    _19041 = _1797;
                                    _19044 = _1797;
                                    _19047 = _1797;
                                    _19273 = false;
                                }
                                else
                                {
                                    float _14419 = (((_14406 | _14405) & 2147483647u) == 0u) ? asfloat(_14406 & _14405) : max(asfloat(_14406), asfloat(_14405));
                                    uint _14421 = asuint(_14419);
                                    precise float _14428 = (-0.5f) + ((((_14421 | _14404) & 2147483647u) == 0u) ? asfloat(_14421 & _14404) : max(_14419, asfloat(_14404)));
                                    precise float _14429 = (-5.0f) * _14428;
                                    uint _14433 = asuint(clamp(_14429, 0.0f, 1.0f));
                                    uint _19009;
                                    uint _19014;
                                    uint _19019;
                                    uint _19024;
                                    uint _19029;
                                    uint _19034;
                                    uint _19037;
                                    uint _19040;
                                    uint _19043;
                                    uint _19046;
                                    bool _19272;
                                    if (((1u & (_14293 >> 1u)) == 1u) ? (!(0.0f < _14297)) : true)
                                    {
                                        float4 _14536 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_14403, _14399, _14389), 0.0f);
                                        _19009 = asuint(_14536.x);
                                        _19014 = asuint(_14536.y);
                                        _19019 = asuint(_14536.z);
                                        _19024 = 0u;
                                        _19029 = _14433;
                                        _19034 = _1797;
                                        _19037 = _1797;
                                        _19040 = _1797;
                                        _19043 = _1797;
                                        _19046 = _1797;
                                        _19272 = false;
                                    }
                                    else
                                    {
                                        uint _14448 = min(64u, 2047u);
                                        float4 _14452 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_14448), float3(_14403, _14399, _14389), 0.0f);
                                        float _14454 = _14452.x;
                                        float _14456 = _14452.y;
                                        float _14458 = _14452.z;
                                        uint _14476 = 96u + _10086;
                                        uint _14484 = 372u + _10086;
                                        precise float _14492 = 2.0f - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14476 < _10086) ? 96u : _14476), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _14493 = 1.0f / asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14484 < _10086) ? 372u : _14484), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _14494 = _14456 * _14456;
                                        precise float _14498 = 1.0f - heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 3456u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_14448), float3(_14403, _14399, _14389), 0.0f).x;
                                        precise float _14499 = (-0.0f) - sqrt(mad(_14458, _14458, mad(_14454, _14454, _14494)));
                                        float _14500 = mad(_14499, _14493, _14492);
                                        float _14502 = log2(_14498);
                                        float _14503 = min(_14500, 0.001000000047497451305389404296875f);
                                        precise float _14511 = 1.0f / (((asuint(_14500) & 2147483647u) > 2139095040u) ? min(_14503, 1.0f) : max(_14503, min(max(_14500, 0.001000000047497451305389404296875f), 1.0f)));
                                        precise float _14512 = _14502 * _14511;
                                        precise float _14518 = 1.0f - exp2(((_14502 == 0.0f) || (_14511 == 0.0f)) ? 0.0f : _14512);
                                        _19009 = _1797;
                                        _19014 = _1797;
                                        _19019 = _1797;
                                        _19024 = _1797;
                                        _19029 = _1797;
                                        _19034 = asuint(_14454);
                                        _19037 = asuint(_14456);
                                        _19040 = asuint(_14458);
                                        _19043 = asuint(_14518);
                                        _19046 = _14433;
                                        _19272 = true;
                                    }
                                    _19010 = _19009;
                                    _19015 = _19014;
                                    _19020 = _19019;
                                    _19025 = _19024;
                                    _19030 = _19029;
                                    _19035 = _19034;
                                    _19038 = _19037;
                                    _19041 = _19040;
                                    _19044 = _19043;
                                    _19047 = _19046;
                                    _19273 = _19272;
                                }
                                _19012 = _19010;
                                _19017 = _19015;
                                _19022 = _19020;
                                _19027 = _19025;
                                _19032 = _19030;
                                _14699 = _19035;
                                _14700 = _19038;
                                _14701 = _19041;
                                _14702 = _19044;
                                _14703 = _19047;
                                _18923 = _19273;
                            }
                            uint _19013;
                            uint _19018;
                            uint _19023;
                            uint _19028;
                            uint _19033;
                            if (_18923)
                            {
                                float _14704 = asfloat(_14702);
                                precise float _14705 = _14704 * _14297;
                                _19013 = _14699;
                                _19018 = _14700;
                                _19023 = _14701;
                                _19028 = asuint(clamp(((_14704 == 0.0f) || (_14297 == 0.0f)) ? 0.0f : _14705, 0.0f, 1.0f));
                                _19033 = _14703;
                            }
                            else
                            {
                                _19013 = _19012;
                                _19018 = _19017;
                                _19023 = _19022;
                                _19028 = _19027;
                                _19033 = _19032;
                            }
                            _14717 = _19013;
                            _14718 = _19018;
                            _14719 = _19023;
                            _14720 = _19028;
                            _14721 = _19033;
                        }
                        float _14722 = asfloat(_14720);
                        uint _14872;
                        uint _14873;
                        uint _14874;
                        uint _14875;
                        if ((0.0f < _14722) ? false : _10578)
                        {
                            _14872 = _14717;
                            _14873 = _14718;
                            _14874 = _14719;
                            _14875 = _14721;
                        }
                        else
                        {
                            uint _14725 = 292u + _10086;
                            float _14732 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14725 < _10086) ? 292u : _14725), 2147483584u) >> 2u) * 4 + 0));
                            uint _14733 = 584u + _10086;
                            uint _14741 = 588u + _10086;
                            uint _14749 = 592u + _10086;
                            uint _14757 = 620u + _10086;
                            float _14764 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14757 < _10086) ? 620u : _14757), 2147483584u) >> 2u) * 4 + 0));
                            uint _14765 = 624u + _10086;
                            float _14772 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14765 < _10086) ? 624u : _14765), 2147483584u) >> 2u) * 4 + 0));
                            uint _14773 = 628u + _10086;
                            float _14780 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14773 < _10086) ? 628u : _14773), 2147483584u) >> 2u) * 4 + 0));
                            uint _14781 = 636u + _10086;
                            float _14788 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14781 < _10086) ? 636u : _14781), 2147483584u) >> 2u) * 4 + 0));
                            precise float _14789 = _14272 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14733 < _10086) ? 584u : _14733), 2147483584u) >> 2u) * 4 + 0));
                            precise float _14790 = _14276 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14749 < _10086) ? 592u : _14749), 2147483584u) >> 2u) * 4 + 0));
                            precise float _14791 = _14274 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14741 < _10086) ? 588u : _14741), 2147483584u) >> 2u) * 4 + 0));
                            precise float _14792 = _14764 * _14789;
                            float _14796 = _14792;
                            precise float _14797 = _14780 * _14790;
                            float _14801 = _14797;
                            precise float _14802 = _14772 * _14791;
                            float _14806 = _14802;
                            precise float _14807 = _14788 * _14796;
                            bool _14808 = _14788 == 0.0f;
                            precise float _14812 = _14788 * _14801;
                            precise float _14816 = _14788 * _14806;
                            float4 _14836 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5312u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_14807, _14816, _14812), 0.0f);
                            float _14838 = _14836.x;
                            float _14839 = _14836.y;
                            float _14840 = _14836.z;
                            precise float _14841 = _14732 * _14840;
                            bool _14842 = _14732 == 0.0f;
                            float _14845 = _14841;
                            precise float _14847 = _14732 * _14839;
                            float _14850 = _14847;
                            precise float _14852 = _14732 * _14838;
                            float _14855 = _14852;
                            uint _19005;
                            uint _19006;
                            uint _19007;
                            if (_10135)
                            {
                                _19005 = asuint(_14855);
                                _19006 = asuint(_14850);
                                _19007 = asuint(_14845);
                            }
                            else
                            {
                                float _14857 = asfloat(_14719);
                                precise float _14858 = _14845 - _14857;
                                float _14859 = asfloat(_14718);
                                precise float _14860 = _14850 - _14859;
                                float _14861 = asfloat(_14717);
                                precise float _14862 = _14855 - _14861;
                                _19005 = asuint(mad(_14862, _14722, _14861));
                                _19006 = asuint(mad(_14860, _14722, _14859));
                                _19007 = asuint(mad(_14858, _14722, _14857));
                            }
                            _14872 = _19005;
                            _14873 = _19006;
                            _14874 = _19007;
                            _14875 = 1065353216u;
                        }
                        float _14876 = asfloat(_14875);
                        uint _15131;
                        uint _15132;
                        uint _15133;
                        uint _15134;
                        if ((1.0f > _14876) ? _10742 : true)
                        {
                            _15131 = _14872;
                            _15132 = _14873;
                            _15133 = _14874;
                            _15134 = _14875;
                        }
                        else
                        {
                            uint _14879 = 392u + _10086;
                            uint _14887 = 396u + _10086;
                            uint _14895 = 400u + _10086;
                            uint _14903 = 444u + _10086;
                            float _14910 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14903 < _10086) ? 444u : _14903), 2147483584u) >> 2u) * 4 + 0));
                            uint _14911 = 428u + _10086;
                            float _14918 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14911 < _10086) ? 428u : _14911), 2147483584u) >> 2u) * 4 + 0));
                            uint _14919 = 432u + _10086;
                            float _14926 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14919 < _10086) ? 432u : _14919), 2147483584u) >> 2u) * 4 + 0));
                            uint _14927 = 436u + _10086;
                            float _14934 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14927 < _10086) ? 436u : _14927), 2147483584u) >> 2u) * 4 + 0));
                            precise float _14935 = _14272 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14879 < _10086) ? 392u : _14879), 2147483584u) >> 2u) * 4 + 0));
                            precise float _14936 = _14274 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14887 < _10086) ? 396u : _14887), 2147483584u) >> 2u) * 4 + 0));
                            precise float _14937 = _14276 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_14895 < _10086) ? 400u : _14895), 2147483584u) >> 2u) * 4 + 0));
                            precise float _14938 = _14910 * _14935;
                            bool _14939 = _14910 == 0.0f;
                            float _14942 = _14938;
                            precise float _14943 = _14910 * _14936;
                            float _14946 = _14943;
                            precise float _14947 = _14910 * _14937;
                            float _14950 = _14947;
                            precise float _14951 = _14918 * _14942;
                            float _14956 = mad(_14942, _14918, -0.5f);
                            float _14958 = mad(_14946, _14926, -0.5f);
                            float _14960 = mad(_14950, _14934, -0.5f);
                            precise float _14962 = _14926 * _14946;
                            precise float _14967 = _14934 * _14950;
                            uint _14978 = 2147483647u & asuint(_14956);
                            uint _14979 = 2147483647u & asuint(_14958);
                            uint _14980 = 2147483647u & asuint(_14960);
                            uint _19001;
                            uint _19002;
                            uint _19003;
                            uint _19004;
                            if ((abs(_14960) <= 0.5f) ? ((abs(_14958) <= 0.5f) ? ((abs(_14956) <= 0.5f) ? _10742 : true) : true) : true)
                            {
                                _19001 = _14872;
                                _19002 = _14873;
                                _19003 = _14874;
                                _19004 = _14875;
                            }
                            else
                            {
                                float _14993 = (((_14978 | _14979) & 2147483647u) == 0u) ? asfloat(_14978 & _14979) : max(asfloat(_14978), asfloat(_14979));
                                uint _14995 = asuint(_14993);
                                precise float _15002 = (-0.5f) + ((((_14995 | _14980) & 2147483647u) == 0u) ? asfloat(_14995 & _14980) : max(_14993, asfloat(_14980)));
                                float4 _15019 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4960u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_14951, _14962, _14967), 0.0f);
                                uint _15024 = 160u + _10086;
                                float _15031 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15024 < _10086) ? 160u : _15024), 2147483584u) >> 2u) * 4 + 0));
                                uint _15032 = 164u + _10086;
                                float _15039 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15032 < _10086) ? 164u : _15032), 2147483584u) >> 2u) * 4 + 0));
                                uint _15040 = 168u + _10086;
                                float _15047 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15040 < _10086) ? 168u : _15040), 2147483584u) >> 2u) * 4 + 0));
                                uint _15048 = 172u + _10086;
                                float _15055 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15048 < _10086) ? 172u : _15048), 2147483584u) >> 2u) * 4 + 0));
                                uint _15056 = 176u + _10086;
                                float _15063 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15056 < _10086) ? 176u : _15056), 2147483584u) >> 2u) * 4 + 0));
                                uint _15064 = 180u + _10086;
                                uint _15072 = 288u + _10086;
                                float _15079 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15072 < _10086) ? 288u : _15072), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15080 = _15055 * _14276;
                                precise float _15086 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15064 < _10086) ? 180u : _15064), 2147483584u) >> 2u) * 4 + 0)) - _15063;
                                float _15087 = mad(_15086, clamp(_15080, 0.0f, 1.0f), _15063);
                                precise float _15088 = _15047 * _15087;
                                bool _15090 = _15087 == 0.0f;
                                precise float _15093 = (-0.0f) - _15087;
                                precise float _15096 = _15039 * _15087;
                                precise float _15102 = _15031 * _15087;
                                float _15108 = mad(_15093, _15047, _15019.z);
                                float _15109 = mad(_15093, _15039, _15019.y);
                                float _15110 = mad(_15093, _15031, _15019.x);
                                precise float _15111 = (-0.0f) - _15108;
                                precise float _15114 = (-0.0f) - _15110;
                                precise float _15117 = (-0.0f) - _15109;
                                precise float _15126 = (-10.0f) * _15002;
                                _19001 = asuint(mad(mad(_15114, _15079, mad(_15093, _15031, asfloat(_14872))), _14876, mad(_15079, _15110, _15102)));
                                _19002 = asuint(mad(mad(_15117, _15079, mad(_15093, _15039, asfloat(_14873))), _14876, mad(_15079, _15109, _15096)));
                                _19003 = asuint(mad(mad(_15111, _15079, mad(_15093, _15047, asfloat(_14874))), _14876, mad(_15079, _15108, _15088)));
                                _19004 = asuint(clamp(_15126, 0.0f, 1.0f));
                            }
                            _15131 = _19001;
                            _15132 = _19002;
                            _15133 = _19003;
                            _15134 = _19004;
                        }
                        bool _15135 = 0.0f == _14722;
                        uint _16578;
                        uint _16579;
                        uint _16580;
                        if (_15135 ? _10742 : true)
                        {
                            _16578 = _15131;
                            _16579 = _15132;
                            _16580 = _15133;
                        }
                        else
                        {
                            float _15137 = asfloat(_15134);
                            bool _15138 = 1.0f > _15137;
                            uint _15668;
                            uint _15669;
                            uint _15670;
                            if (_15138 ? _10742 : (_14300 || _10742))
                            {
                                _15668 = _15131;
                                _15669 = _15132;
                                _15670 = _15133;
                            }
                            else
                            {
                                uint _15141 = 184u + _10086;
                                uint _15149 = 188u + _10086;
                                uint _15157 = 192u + _10086;
                                float _15164 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15157 < _10086) ? 192u : _15157), 2147483584u) >> 2u) * 4 + 0));
                                uint _15165 = 196u + _10086;
                                float _15172 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15165 < _10086) ? 196u : _15165), 2147483584u) >> 2u) * 4 + 0));
                                uint _15173 = 200u + _10086;
                                uint _15181 = 204u + _10086;
                                uint _15189 = 208u + _10086;
                                float _15196 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15189 < _10086) ? 208u : _15189), 2147483584u) >> 2u) * 4 + 0));
                                uint _15197 = 212u + _10086;
                                float _15204 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15197 < _10086) ? 212u : _15197), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15205 = _14272 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15141 < _10086) ? 184u : _15141), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15206 = _14274 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15181 < _10086) ? 204u : _15181), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15207 = _14272 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15173 < _10086) ? 200u : _15173), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15208 = _14274 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15149 < _10086) ? 188u : _15149), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15209 = _15164 * _15205;
                                bool _15210 = _15164 == 0.0f;
                                precise float _15214 = _15196 * _15206;
                                bool _15215 = _15196 == 0.0f;
                                precise float _15219 = _15196 * _15207;
                                precise float _15223 = _15164 * _15208;
                                uint _15239 = min(66u, 2047u);
                                float4 _15243 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5856u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_15239), float2(_15219, _15214), 0.0f);
                                float _15245 = _15243.x;
                                float _15246 = _15243.y;
                                float _15247 = _15243.z;
                                uint _15248 = 216u + _10086;
                                float _15255 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15248 < _10086) ? 216u : _15248), 2147483584u) >> 2u) * 4 + 0));
                                uint _15256 = 220u + _10086;
                                float _15263 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15256 < _10086) ? 220u : _15256), 2147483584u) >> 2u) * 4 + 0));
                                uint _15264 = 284u + _10086;
                                uint _15272 = asuint(asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15264 < _10086) ? 284u : _15264), 2147483584u) >> 2u) * 4 + 0)));
                                precise float _15274 = _15263 * _15247;
                                float _15278 = _15274;
                                precise float _15279 = _15255 * _15246;
                                float _15283 = _15279;
                                precise float _15284 = _15204 * _15245;
                                float _15288 = _15284;
                                uint _15645;
                                uint _15646;
                                uint _15647;
                                uint _15648;
                                uint _15649;
                                uint _15650;
                                if (_15272 == 0u)
                                {
                                    _15645 = 0u;
                                    _15646 = 0u;
                                    _15647 = 0u;
                                    _15648 = 0u;
                                    _15649 = 0u;
                                    _15650 = 0u;
                                }
                                else
                                {
                                    float4 _15302 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_15239), float2(_15209, _15223), 0.0f);
                                    float _15304 = _15302.x;
                                    float _15305 = _15302.y;
                                    float _15306 = _15302.z;
                                    precise float _15307 = _15305 * _15305;
                                    float _15308 = mad(_15305, 2.0f, -1.0f);
                                    float _15309 = mad(_15304, 2.0f, -1.0f);
                                    precise float _15311 = _15172 * _15308;
                                    bool _15312 = _15172 == 0.0f;
                                    float _15315 = _15311;
                                    precise float _15316 = _15172 * _15309;
                                    float _15319 = _15316;
                                    float _15320 = mad(_15306, _15306, mad(_15304, _15304, _15307));
                                    bool _15321 = 0.001000000047497451305389404296875f < _15320;
                                    uint _15322 = 0u;
                                    uint _15324 = 0u;
                                    uint _15326 = 0u;
                                    uint _15328 = 0u;
                                    uint _15330 = 0u;
                                    uint _15332 = 0u;
                                    uint _15334 = 0u;
                                    uint _15336 = 0u;
                                    uint _15323;
                                    uint _15325;
                                    uint _15327;
                                    uint _15329;
                                    uint _15331;
                                    uint _15333;
                                    uint _15335;
                                    uint _15337;
                                    bool _15644;
                                    for (;;)
                                    {
                                        uint _15338 = _15324 * 60u;
                                        uint _15339 = _15338 + 36u;
                                        uint _15348 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 1024u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                        bool _15350 = (_15348 >> 31u) != 0u;
                                        uint _15353 = min((_15350 ? 606783u : _15348), 999999u);
                                        uint _15363 = _15350 ? (_15348 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_15348, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                        uint _15364 = _15338 + _15363;
                                        uint _15372 = _15338 + 4u;
                                        uint _15373 = _15372 + _15363;
                                        uint _15381 = _15338 + 8u;
                                        uint _15382 = _15381 + _15363;
                                        uint _15390 = _15338 + 12u;
                                        uint _15391 = _15390 + _15363;
                                        uint _15399 = _15339 + _15363;
                                        uint _15407 = _15339 + 4u;
                                        uint _15408 = _15407 + _15363;
                                        float _15415 = asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15408 < _15363) ? _15407 : _15408), 2147483584u) >> 2u) * 4 + 0));
                                        uint _15416 = _15339 + 8u;
                                        uint _15417 = _15416 + _15363;
                                        uint _15425 = _15390 + 4u;
                                        uint _15426 = _15425 + _15363;
                                        float _15433 = asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15426 < _15363) ? _15425 : _15426), 2147483584u) >> 2u) * 4 + 0));
                                        uint _15434 = _15390 + 8u;
                                        uint _15435 = _15434 + _15363;
                                        uint _15443 = _15338 + 52u;
                                        uint _15444 = _15443 + _15363;
                                        float _15451 = asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15444 < _15363) ? _15443 : _15444), 2147483584u) >> 2u) * 4 + 0));
                                        uint _15452 = _15443 + 4u;
                                        uint _15453 = _15452 + _15363;
                                        float _15460 = asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15453 < _15363) ? _15452 : _15453), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _15461 = _14274 - asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15373 < _15363) ? _15372 : _15373), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _15462 = _14272 - asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15364 < _15363) ? _15338 : _15364), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _15463 = _14276 - asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15382 < _15363) ? _15381 : _15382), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _15464 = _15461 + _15315;
                                        precise float _15465 = _15462 + _15319;
                                        precise float _15466 = _15433 * _15464;
                                        bool _15468 = _15464 == 0.0f;
                                        precise float _15471 = _15415 * _15464;
                                        precise float _15477 = (-0.0f) - asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15435 < _15363) ? _15434 : _15435), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _15478 = (-0.0f) - mad(asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15391 < _15363) ? _15390 : _15391), 2147483584u) >> 2u) * 4 + 0)), _15465, _15466);
                                        float _15479 = mad(_15477, _15463, _15478);
                                        float _15480 = mad(asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15417 < _15363) ? _15416 : _15417), 2147483584u) >> 2u) * 4 + 0)), _15463, mad(asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15399 < _15363) ? _15339 : _15399), 2147483584u) >> 2u) * 4 + 0)), _15465, _15471));
                                        precise float _15481 = _15451 * _15479;
                                        bool _15482 = _15451 == 0.0f;
                                        precise float _15486 = _15451 * _15480;
                                        float4 _15503 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 5792u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_15239), float2(_15486, _15481), 0.0f);
                                        float _15505 = _15503.x;
                                        float _15506 = _15503.y;
                                        float _15507 = _15503.z;
                                        uint _15508 = _15338 + 24u;
                                        uint _15509 = _15508 + _15363;
                                        float _15516 = asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15509 < _15363) ? _15508 : _15509), 2147483584u) >> 2u) * 4 + 0));
                                        uint _15518 = _15508 + 4u;
                                        uint _15519 = _15518 + _15363;
                                        float _15526 = asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15519 < _15363) ? _15518 : _15519), 2147483584u) >> 2u) * 4 + 0));
                                        uint _15528 = _15508 + 8u;
                                        uint _15529 = _15528 + _15363;
                                        float _15536 = asfloat(heap_ByteAddressBuffer(_15353).Load<uint>((min(((_15529 < _15363) ? _15528 : _15529), 2147483584u) >> 2u) * 4 + 0));
                                        bool _15538 = _10108 || _10577;
                                        bool _15541 = _15321 && (_15138 ? _15538 : (_14300 ? false : _15538));
                                        float _15543 = _15541 ? rsqrt(_15320) : 0.0f;
                                        precise float _15544 = _15543 * _15304;
                                        bool _15545 = _15543 == 0.0f;
                                        float _15549 = _15541 ? ((_15545 || (_15304 == 0.0f)) ? 0.0f : _15544) : 0.0f;
                                        precise float _15550 = _15543 * _15305;
                                        float _15554 = _15541 ? ((_15545 || (_15305 == 0.0f)) ? 0.0f : _15550) : 0.0f;
                                        precise float _15555 = _15543 * _15306;
                                        float _15559 = _15541 ? ((_15545 || (_15306 == 0.0f)) ? 0.0f : _15555) : 0.0f;
                                        precise float _15564 = _15460 * _15288;
                                        bool _15565 = _15460 == 0.0f;
                                        float _15568 = _15564;
                                        precise float _15569 = _15460 * _15283;
                                        float _15572 = _15569;
                                        precise float _15573 = _15460 * _15278;
                                        float _15576 = _15573;
                                        _15325 = _15324 + 1u;
                                        _15337 = (abs(_15516) > abs(asfloat(_15336))) ? asuint(_15516) : _15336;
                                        precise float _15577 = _15568 * _15505;
                                        float _15581 = _15577;
                                        precise float _15582 = _15572 * _15506;
                                        float _15586 = _15582;
                                        precise float _15587 = _15576 * _15507;
                                        float _15591 = _15587;
                                        precise float _15597 = _15581 * _15549;
                                        float _15601 = _15597;
                                        uint _15602 = asuint(_15601);
                                        precise float _15603 = _15586 * _15554;
                                        float _15607 = _15603;
                                        uint _15608 = asuint(_15607);
                                        precise float _15609 = _15591 * _15559;
                                        float _15613 = _15609;
                                        uint _15614 = asuint(_15613);
                                        _15331 = (abs(_15526) > abs(asfloat(_15330))) ? asuint(_15526) : _15330;
                                        _15335 = asuint((((_15334 | _15602) & 2147483647u) == 0u) ? asfloat(_15334 & _15602) : max(asfloat(_15334), _15601));
                                        _15333 = asuint((((_15332 | _15608) & 2147483647u) == 0u) ? asfloat(_15332 & _15608) : max(asfloat(_15332), _15607));
                                        _15327 = asuint((((_15326 | _15614) & 2147483647u) == 0u) ? asfloat(_15326 & _15614) : max(asfloat(_15326), _15613));
                                        _15329 = (abs(_15536) > abs(asfloat(_15328))) ? asuint(_15536) : _15328;
                                        _15323 = _15322 + 1u;
                                        _15644 = (_15325 >= _15272) || (_15323 >= 1048576u);
                                        if (_15644)
                                        {
                                            break;
                                        }
                                        else
                                        {
                                            _15322 = _15323;
                                            _15324 = _15325;
                                            _15326 = _15327;
                                            _15328 = _15329;
                                            _15330 = _15331;
                                            _15332 = _15333;
                                            _15334 = _15335;
                                            _15336 = _15337;
                                            continue;
                                        }
                                    }
                                    _15645 = _15327;
                                    _15646 = _15329;
                                    _15647 = _15331;
                                    _15648 = _15333;
                                    _15649 = _15335;
                                    _15650 = _15337;
                                }
                                precise float _15653 = asfloat(_15648) + asfloat(_15649);
                                precise float _15655 = _15653 + asfloat(_15645);
                                _15668 = asuint(mad(_15655, asfloat(_15650), asfloat(_15131)));
                                _15669 = asuint(mad(_15655, asfloat(_15647), asfloat(_15132)));
                                _15670 = asuint(mad(_15655, asfloat(_15646), asfloat(_15133)));
                            }
                            uint _18995;
                            uint _18996;
                            uint _18997;
                            if (_15138 ? _10742 : true)
                            {
                                _18995 = _15668;
                                _18996 = _15669;
                                _18997 = _15670;
                            }
                            else
                            {
                                uint _15681 = min(asuint(asfloat(table_lists.Load<uint>((min((((_244 + 4704u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                                uint _15684_dummy_parameter;
                                uint _15685;
                                spvTextureSize(heap_Texture2D_float4(_15681), 0u, _15685);
                                uint4 _15686 = uint4(spvTextureSize(heap_Texture2D_float4(_15681), 0u, _15684_dummy_parameter), _1797, _15685);
                                uint _15690 = _15686.x - 1u;
                                uint _15697 = ((_15690 >> 2u) & 16383u) | ((_15686.y - 1u) << 14u);
                                uint _15700 = 176u + _10086;
                                float _15707 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15700 < _10086) ? 176u : _15700), 2147483584u) >> 2u) * 4 + 0));
                                uint _15708 = 180u + _10086;
                                uint _15716 = 236u + _10086;
                                uint _15724 = 240u + _10086;
                                uint _15732 = 244u + _10086;
                                uint _15740 = 256u + _10086;
                                uint _15748 = 260u + _10086;
                                float _15755 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15748 < _10086) ? 260u : _15748), 2147483584u) >> 2u) * 4 + 0));
                                uint _15756 = 264u + _10086;
                                uint _15764 = 268u + _10086;
                                float _15771 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15764 < _10086) ? 268u : _15764), 2147483584u) >> 2u) * 4 + 0));
                                uint _15772 = 272u + _10086;
                                float _15779 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15772 < _10086) ? 272u : _15772), 2147483584u) >> 2u) * 4 + 0));
                                uint _15780 = 276u + _10086;
                                float _15787 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15780 < _10086) ? 276u : _15780), 2147483584u) >> 2u) * 4 + 0));
                                uint _15791 = 12u & 31u;
                                uint _15797 = 14u & 31u;
                                uint _15804 = spvBitfieldUExtract(2415923116u | ((_15686.w - 1u) << 16u), _15791, min((4u & 31u), (32u - _15791))) & 31u;
                                uint _15812 = asuint(asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(_10086, 2147483584u) >> 2u) * 4 + 0)));
                                uint _15814 = 160u + _10086;
                                float _15821 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15814 < _10086) ? 160u : _15814), 2147483584u) >> 2u) * 4 + 0));
                                uint _15822 = 164u + _10086;
                                float _15829 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15822 < _10086) ? 164u : _15822), 2147483584u) >> 2u) * 4 + 0));
                                uint _15830 = 168u + _10086;
                                float _15837 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15830 < _10086) ? 168u : _15830), 2147483584u) >> 2u) * 4 + 0));
                                uint _15838 = 172u + _10086;
                                float _15845 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15838 < _10086) ? 172u : _15838), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15847 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15708 < _10086) ? 180u : _15708), 2147483584u) >> 2u) * 4 + 0)) - _15707;
                                precise float _15848 = _14272 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15716 < _10086) ? 236u : _15716), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15849 = _14274 - asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15724 < _10086) ? 240u : _15724), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15850 = _15779 + _15779;
                                precise float _15851 = _15771 + _15771;
                                precise float _15852 = _15771 * (-2.0f);
                                float _15854 = _15852;
                                precise float _15855 = _15755 * _15848;
                                float _15859 = _15855;
                                precise float _15860 = (-0.0f) - _15849;
                                float _15861 = mad(_15860, asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15756 < _10086) ? 264u : _15756), 2147483584u) >> 2u) * 4 + 0)), 1.0f);
                                precise float _15862 = _15850 * _15851;
                                bool _15863 = _15850 == 0.0f;
                                float _15866 = _15862;
                                float4 _15874 = heap_Texture2D_float4(_15681).GatherRed(s0, float2(_15859, _15861));
                                float _15875 = _15874.x;
                                float _15876 = _15874.y;
                                float _15877 = _15874.z;
                                float _15878 = _15874.w;
                                float _15881 = frac(mad(float(int((((((_15690 << 30u) >> 30u) | (_15697 << 2u)) & 65535u) + 1u) >> _15804)), _15859, -0.5f));
                                float _15883 = (_15881 >= 1.0f) ? 0.999999940395355224609375f : _15881;
                                precise float _15884 = _15845 * _14276;
                                float _15890 = frac(mad(float(int((spvBitfieldUExtract(_15697, _15797, min((16u & 31u), (32u - _15797))) + 1u) >> _15804)), _15861, -0.5f));
                                float _15892 = (_15890 >= 1.0f) ? 0.999999940395355224609375f : _15890;
                                float _15893 = mad(_15847, clamp(_15884, 0.0f, 1.0f), _15707);
                                precise float _15894 = _15876 - _15877;
                                precise float _15895 = _15875 - _15878;
                                precise float _15896 = _15877 - _15878;
                                precise float _15897 = _15787 * _15875;
                                bool _15898 = _15787 == 0.0f;
                                precise float _15902 = _15894 - _15895;
                                precise float _15903 = _15787 * _15895;
                                precise float _15907 = (-0.0f) - _15787;
                                precise float _15908 = (-0.0f) - (_15897);
                                precise float _15910 = _15787 * _15896;
                                float _15914 = mad(_15896, _15883, _15878);
                                precise float _15915 = _15787 * _15902;
                                precise float _15919 = _15821 * _15893;
                                bool _15921 = _15893 == 0.0f;
                                precise float _15925 = _15876 - _15875;
                                float _15926 = mad(_15915, _15883, _15903);
                                float _15927 = mad(mad(_15787, _15876, mad(_15907, _15896, _15908)), _15892, _15910);
                                precise float _15929 = _15854 * _15926;
                                float _15933 = _15929;
                                precise float _15934 = _15850 * _15927;
                                float _15937 = _15934;
                                precise float _15938 = mad(_15925, _15883, _15875) - _15914;
                                precise float _15939 = _15933 * _15933;
                                precise float _15941 = _15837 * _15893;
                                float _15946 = mad(asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15740 < _10086) ? 256u : _15740), 2147483584u) >> 2u) * 4 + 0)), mad(_15938, _15892, _15914), asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_15732 < _10086) ? 244u : _15732), 2147483584u) >> 2u) * 4 + 0)));
                                float _15948 = rsqrt(mad(_15866, _15866, mad(_15937, _15937, _15939)));
                                precise float _15949 = _15829 * _15893;
                                precise float _15953 = _15937 * _15948;
                                bool _15955 = _15948 == 0.0f;
                                float _15957 = ((_15937 == 0.0f) || _15955) ? 0.0f : _15953;
                                precise float _15958 = _15933 * _15948;
                                float _15961 = ((_15933 == 0.0f) || _15955) ? 0.0f : _15958;
                                precise float _15962 = (-0.0f) - _15866;
                                precise float _15963 = _15948 * _15962;
                                float _15966 = (_15955 || (_15962 == 0.0f)) ? 0.0f : _15963;
                                uint _16455;
                                uint _16456;
                                uint _16457;
                                if (_15812 == 0u)
                                {
                                    _16455 = 0u;
                                    _16456 = 0u;
                                    _16457 = 0u;
                                }
                                else
                                {
                                    precise float _15967 = _14276 - _15946;
                                    precise float _15968 = _15946 - _14276;
                                    uint _15974;
                                    uint _15976;
                                    uint _15978;
                                    uint _16368;
                                    uint _16369;
                                    uint _16370;
                                    uint _15969 = 0u;
                                    uint _15971 = 0u;
                                    uint _15973 = 0u;
                                    uint _15975 = 0u;
                                    uint _15977 = 0u;
                                    float _16012;
                                    uint _16031;
                                    bool _16226;
                                    float _16234;
                                    float _16243;
                                    float _16252;
                                    float _16260;
                                    float _16269;
                                    float _16278;
                                    float _16287;
                                    float _16309;
                                    uint _16310;
                                    float _16311;
                                    uint _16312;
                                    float _16313;
                                    uint _16314;
                                    for (;;)
                                    {
                                        uint _15979 = _15971 * 144u;
                                        uint _15980 = _15979 + 128u;
                                        uint _15989 = asuint(asfloat(table_lists.Load<uint>((min((((_244 + 2656u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                        bool _15991 = (_15989 >> 31u) != 0u;
                                        uint _15994 = min((_15991 ? 606783u : _15989), 999999u);
                                        uint _16004 = _15991 ? (_15989 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_15989, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                        uint _16005 = _15980 + _16004;
                                        _16012 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16005 < _16004) ? _15980 : _16005), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16013 = _15980 + 4u;
                                        uint _16014 = _16013 + _16004;
                                        float _16021 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16014 < _16004) ? _16013 : _16014), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16022 = _15980 + 8u;
                                        uint _16023 = _16022 + _16004;
                                        _16031 = asuint(asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16023 < _16004) ? _16022 : _16023), 2147483584u) >> 2u) * 4 + 0)));
                                        uint _16032 = _15980 + 12u;
                                        uint _16033 = _16032 + _16004;
                                        uint _16042 = _15979 + _16004;
                                        uint _16050 = _15979 + 4u;
                                        uint _16051 = _16050 + _16004;
                                        uint _16059 = _15979 + 8u;
                                        uint _16060 = _16059 + _16004;
                                        uint _16068 = _15979 + 24u;
                                        uint _16069 = _16068 + _16004;
                                        float _16076 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16069 < _16004) ? _16068 : _16069), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16077 = _16068 + 4u;
                                        uint _16078 = _16077 + _16004;
                                        precise float _16087 = _14274 - asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16051 < _16004) ? _16050 : _16051), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16088 = _14276 - asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16060 < _16004) ? _16059 : _16060), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16089 = _14272 - asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16042 < _16004) ? _15979 : _16042), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16090 = (-0.0f) - _16087;
                                        precise float _16092 = _16021 * _16088;
                                        precise float _16097 = _16076 * _16089;
                                        float4 _16111 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16033 < _16004) ? _16032 : _16033), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float2(_16097, mad(_16090, asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16078 < _16004) ? _16077 : _16078), 2147483584u) >> 2u) * 4 + 0)), 1.0f)), _16092);
                                        uint _16116 = _15979 + 64u;
                                        uint _16117 = _15979 + 112u;
                                        uint _16118 = _16116 + _16004;
                                        uint _16126 = _16116 + 4u;
                                        uint _16127 = _16126 + _16004;
                                        uint _16135 = _16116 + 8u;
                                        uint _16136 = _16135 + _16004;
                                        uint _16144 = _15979 + 80u;
                                        uint _16145 = _16144 + _16004;
                                        float _16152 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16145 < _16004) ? _16144 : _16145), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16153 = _16144 + 4u;
                                        uint _16154 = _16153 + _16004;
                                        float _16161 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16154 < _16004) ? _16153 : _16154), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16162 = _16144 + 8u;
                                        uint _16163 = _16162 + _16004;
                                        float _16170 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16163 < _16004) ? _16162 : _16163), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16171 = _15979 + 96u;
                                        uint _16172 = _16117 + _16004;
                                        uint _16180 = _16117 + 4u;
                                        uint _16181 = _16180 + _16004;
                                        uint _16189 = _16117 + 8u;
                                        uint _16190 = _16189 + _16004;
                                        uint _16198 = _16171 + _16004;
                                        uint _16206 = _16171 + 4u;
                                        uint _16207 = _16206 + _16004;
                                        uint _16215 = _16171 + 8u;
                                        uint _16216 = _16215 + _16004;
                                        uint _16224 = _15979 + 36u;
                                        uint _16225 = _15979 + 52u;
                                        _16226 = _16031 != 1u;
                                        uint _16227 = _16225 + _16004;
                                        _16234 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16227 < _16004) ? _16225 : _16227), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16235 = _16225 + 4u;
                                        uint _16236 = _16235 + _16004;
                                        _16243 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16236 < _16004) ? _16235 : _16236), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16244 = _16225 + 8u;
                                        uint _16245 = _16244 + _16004;
                                        _16252 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16245 < _16004) ? _16244 : _16245), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16253 = _16224 + _16004;
                                        _16260 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16253 < _16004) ? _16224 : _16253), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16261 = _16224 + 4u;
                                        uint _16262 = _16261 + _16004;
                                        _16269 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16262 < _16004) ? _16261 : _16262), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16270 = _16224 + 8u;
                                        uint _16271 = _16270 + _16004;
                                        _16278 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16271 < _16004) ? _16270 : _16271), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16279 = _16224 + 12u;
                                        uint _16280 = _16279 + _16004;
                                        _16287 = asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16280 < _16004) ? _16279 : _16280), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16288 = _16111.x - asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16118 < _16004) ? _16116 : _16118), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16289 = _16111.z - asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16136 < _16004) ? _16135 : _16136), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16290 = _16111.y - asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16127 < _16004) ? _16126 : _16127), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16291 = _16288 * _16152;
                                        precise float _16297 = _16290 * _16161;
                                        precise float _16303 = _16289 * _16170;
                                        _16309 = mad(clamp(_16297, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16181 < _16004) ? _16180 : _16181), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16207 < _16004) ? _16206 : _16207), 2147483584u) >> 2u) * 4 + 0)));
                                        _16310 = asuint(_16309);
                                        _16311 = mad(clamp(_16303, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16190 < _16004) ? _16189 : _16190), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16216 < _16004) ? _16215 : _16216), 2147483584u) >> 2u) * 4 + 0)));
                                        _16312 = asuint(_16311);
                                        _16313 = mad(clamp(_16291, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16172 < _16004) ? _16117 : _16172), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_15994).Load<uint>((min(((_16198 < _16004) ? _16171 : _16198), 2147483584u) >> 2u) * 4 + 0)));
                                        _16314 = asuint(_16313);
                                        if (_16226)
                                        {
                                            uint _18998;
                                            uint _18999;
                                            uint _19000;
                                            if (_16031 != 2u)
                                            {
                                                _18998 = _16310;
                                                _18999 = _16314;
                                                _19000 = _16312;
                                            }
                                            else
                                            {
                                                precise float _16339 = _16309 * _16309;
                                                float _16341 = mad(_16311, _16311, mad(_16313, _16313, _16339));
                                                float _16351 = asfloat(((9.9999997473787516355514526367188e-05f < _16341) && (_15138 && (_15135 && (_10108 ? true : (_1863 ? false : true))))) ? asuint(rsqrt(_16341)) : 0u);
                                                precise float _16352 = _16351 * _16313;
                                                bool _16353 = _16351 == 0.0f;
                                                precise float _16358 = _16351 * _16309;
                                                precise float _16363 = _16351 * _16311;
                                                _18998 = asuint((_16353 || (_16309 == 0.0f)) ? 0.0f : _16358);
                                                _18999 = asuint((_16353 || (_16313 == 0.0f)) ? 0.0f : _16352);
                                                _19000 = asuint((_16353 || (_16311 == 0.0f)) ? 0.0f : _16363);
                                            }
                                            _16368 = _18998;
                                            _16369 = _18999;
                                            _16370 = _19000;
                                        }
                                        else
                                        {
                                            precise float _16315 = _16309 * _16309;
                                            float _16316 = mad(_16313, _16313, _16315);
                                            float _16326 = asfloat(((9.9999997473787516355514526367188e-05f < _16316) && (_15138 && (_15135 && (_10108 ? true : (_1863 ? false : true))))) ? asuint(rsqrt(_16316)) : 0u);
                                            precise float _16327 = _16326 * _16313;
                                            bool _16328 = _16326 == 0.0f;
                                            precise float _16333 = _16326 * _16309;
                                            _16368 = asuint((_16328 || (_16309 == 0.0f)) ? 0.0f : _16333);
                                            _16369 = asuint((_16328 || (_16313 == 0.0f)) ? 0.0f : _16327);
                                            _16370 = _16312;
                                        }
                                        precise float _16371 = _15967 - _16243;
                                        precise float _16372 = _16287 + _15968;
                                        float _16373 = asfloat(_16370);
                                        precise float _16374 = _16278 * _16373;
                                        float _16378 = _16374;
                                        uint _15972 = _15971 + 1u;
                                        precise float _16379 = _16371 * _16252;
                                        float _16384 = clamp(_16379, 0.0f, 1.0f);
                                        uint _16385 = asuint(_16384);
                                        precise float _16386 = _16372 * _16234;
                                        float _16391 = clamp(_16386, 0.0f, 1.0f);
                                        uint _16392 = asuint(_16391);
                                        precise float _16395 = _16260 * _16391;
                                        precise float _16408 = _16269 * _16384;
                                        bool _16417 = _15138 && (_15135 && (_10108 ? true : (_1863 ? false : true)));
                                        precise float _16421 = 1.0f - ((((_16385 | _16392) & 2147483647u) == 0u) ? asfloat(_16385 & _16392) : max(_16384, _16391));
                                        float _16424 = asfloat(((1.0f > _16384) && _16417) ? 1065353216u : 0u);
                                        precise float _16425 = _16012 * _16424;
                                        float _16429 = _16425;
                                        precise float _16430 = _16378 * _16421;
                                        float _16435 = asfloat(((0.0f < _16384) && _16417) ? asuint(_16408) : asuint(_16395));
                                        float _16436 = asfloat(_16369);
                                        precise float _16437 = _16435 * _16436;
                                        bool _16438 = _16435 == 0.0f;
                                        float _16442 = asfloat(_16368);
                                        precise float _16443 = _16435 * _16442;
                                        _15974 = asuint(mad(_16430, _16429, asfloat(_15973)));
                                        _15978 = asuint(mad(_16437, _16429, asfloat(_15977)));
                                        _15976 = asuint(mad(_16443, _16429, asfloat(_15975)));
                                        uint _15970 = _15969 + 1u;
                                        if ((_15972 == _15812) || (_15970 >= 1048576u))
                                        {
                                            break;
                                        }
                                        else
                                        {
                                            _15969 = _15970;
                                            _15971 = _15972;
                                            _15973 = _15974;
                                            _15975 = _15976;
                                            _15977 = _15978;
                                            continue;
                                        }
                                    }
                                    _16455 = _15974;
                                    _16456 = _15976;
                                    _16457 = _15978;
                                }
                                precise float _16459 = asfloat(_16456) + (_15949);
                                precise float _16461 = asfloat(_16457) + (_15919);
                                precise float _16463 = asfloat(_16455) + (_15941);
                                precise float _16464 = _15961 * _16459;
                                precise float _16471 = (-0.0f) - mad(_15966, _16463, mad(_15957, _16461, _16464));
                                float _16472 = mad(_15961, _16471, _16459);
                                float _16473 = mad(_15957, _16471, _16461);
                                float _16474 = mad(_15966, _16471, _16463);
                                precise float _16475 = _16472 * _16472;
                                float _16477 = mad(_16474, _16474, mad(_16473, _16473, _16475));
                                bool _16480 = (0.001000000047497451305389404296875f < _16477) && (_10108 || _10577);
                                precise float _16481 = _16461 * _16461;
                                float _16484 = _16480 ? rsqrt(_16477) : 0.0f;
                                precise float _16489 = _16484 * _16473;
                                bool _16490 = _16484 == 0.0f;
                                float _16494 = _16480 ? ((_16490 || (_16473 == 0.0f)) ? 0.0f : _16489) : _16473;
                                precise float _16495 = _16484 * _16472;
                                float _16499 = _16480 ? ((_16490 || (_16472 == 0.0f)) ? 0.0f : _16495) : _16472;
                                precise float _16500 = _16484 * _16474;
                                float _16504 = _16480 ? ((_16490 || (_16474 == 0.0f)) ? 0.0f : _16500) : _16474;
                                float _16506 = _16480 ? sqrt(_16480 ? mad(_16463, _16463, _16480 ? mad(_16459, _16459, _16480 ? _16481 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
                                precise float _16507 = _16494 * _16506;
                                bool _16509 = _16506 == 0.0f;
                                precise float _16513 = _16499 * _16506;
                                precise float _16518 = _16504 * _16506;
                                precise float _16523 = _15946 - _14276;
                                precise float _16524 = (_16480 ? (((_16504 == 0.0f) || _16509) ? 0.0f : _16518) : 0.0f) - _16463;
                                precise float _16525 = (_16480 ? (((_16499 == 0.0f) || _16509) ? 0.0f : _16513) : 0.0f) - _16459;
                                precise float _16526 = (_16480 ? (((_16494 == 0.0f) || _16509) ? 0.0f : _16507) : 0.0f) - _16461;
                                uint _16527 = 224u + _10086;
                                uint _16535 = 228u + _10086;
                                float _16542 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_16535 < _10086) ? 228u : _16535), 2147483584u) >> 2u) * 4 + 0));
                                uint _16543 = 232u + _10086;
                                float _16550 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_16543 < _10086) ? 232u : _16543), 2147483584u) >> 2u) * 4 + 0));
                                precise float _16551 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_16527 < _10086) ? 224u : _16527), 2147483584u) >> 2u) * 4 + 0)) + _16523;
                                precise float _16552 = _16551 * _16542;
                                float _16557 = clamp(_16552, 0.0f, 1.0f);
                                precise float _16558 = _16550 * _16557;
                                float _16562 = _16558;
                                float _16563 = mad(_16562, _16525, _16459);
                                float _16564 = mad(_16562, _16526, _16461);
                                float _16565 = mad(_16562, _16524, _16463);
                                precise float _16567 = asfloat(_15669) - _16563;
                                precise float _16569 = asfloat(_15668) - _16564;
                                precise float _16571 = asfloat(_15670) - _16565;
                                _18995 = asuint(mad(_16569, _15137, _16564));
                                _18996 = asuint(mad(_16567, _15137, _16563));
                                _18997 = asuint(mad(_16571, _15137, _16565));
                            }
                            _16578 = _18995;
                            _16579 = _18996;
                            _16580 = _18997;
                        }
                        uint _16585 = (12616645u * (((_10043 + _12788) << 8u) >> 8u)) + 1013904223u;
                        uint _16589 = (12616645u * ((_16585 << 8u) >> 8u)) + 1013904223u;
                        uint _16593 = (12616645u * ((_16589 << 8u) >> 8u)) + _16585;
                        uint _16597 = (12616645u * ((_16593 << 8u) >> 8u)) + _16589;
                        uint _16599 = 1544u + _13732;
                        float _16606 = asfloat(heap_ByteAddressBuffer(_13722).Load<uint>((min(((_16599 < _13732) ? 1544u : _16599), 2147483584u) >> 2u) * 4 + 0));
                        uint _16607 = 280u + _10086;
                        float _16614 = asfloat(heap_ByteAddressBuffer(_10076).Load<uint>((min(((_16607 < _10086) ? 280u : _16607), 2147483584u) >> 2u) * 4 + 0));
                        uint _16617 = (_16597 >> 12u) ^ _16597;
                        uint _16621 = (12616645u * ((_16617 << 8u) >> 8u)) + ((_16593 >> 12u) ^ _16593);
                        precise float _16623 = _16606 * 0.15915493667125701904296875f;
                        float _16625 = _16623;
                        float _16626 = asfloat(_16578);
                        precise float _16627 = _16614 * _16626;
                        bool _16628 = _16614 == 0.0f;
                        float _16631 = (_16628 || (_16626 == 0.0f)) ? 0.0f : _16627;
                        uint _16632 = (_16621 >> 12u) ^ _16621;
                        float _16633 = asfloat(_16579);
                        precise float _16634 = _16614 * _16633;
                        float _16637 = (_16628 || (_16633 == 0.0f)) ? 0.0f : _16634;
                        float _16638 = asfloat(_16580);
                        precise float _16639 = _16614 * _16638;
                        float _16642 = (_16628 || (_16638 == 0.0f)) ? 0.0f : _16639;
                        uint _16646 = (12616645u * ((_16621 << 8u) >> 8u)) + _16617;
                        precise float _16647 = _16631 * _1429;
                        bool _16648 = _16631 == 0.0f;
                        uint _16654 = (12616645u * ((_16632 << 8u) >> 8u)) + 1013904223u;
                        uint _16660 = (12616645u * ((_16654 << 8u) >> 8u)) + 1013904223u;
                        uint _16661 = _10044 + 12u;
                        uint _16663 = _16661 + _10039;
                        uint _16672 = _16661 + 4u;
                        uint _16673 = _16672 + _10039;
                        uint _16681 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16673 < _10039) ? _16672 : _16673), 2147483584u) >> 2u) * 4 + 0)));
                        uint _16682 = _16661 + 8u;
                        uint _16683 = _16682 + _10039;
                        uint _16691 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16683 < _10039) ? _16682 : _16683), 2147483584u) >> 2u) * 4 + 0)));
                        uint _16692 = _16661 + 12u;
                        uint _16693 = _16692 + _10039;
                        uint _16701 = asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16693 < _10039) ? _16692 : _16693), 2147483584u) >> 2u) * 4 + 0)));
                        uint _16702 = _16661 + 16u;
                        uint _16703 = _16702 + _10039;
                        float _16710 = asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16703 < _10039) ? _16702 : _16703), 2147483584u) >> 2u) * 4 + 0));
                        uint _16711 = _16661 + 20u;
                        uint _16712 = _16711 + _10039;
                        float _16719 = asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16712 < _10039) ? _16711 : _16712), 2147483584u) >> 2u) * 4 + 0));
                        uint _16720 = _16661 + 24u;
                        uint _16721 = _16720 + _10039;
                        float _16728 = asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16721 < _10039) ? _16720 : _16721), 2147483584u) >> 2u) * 4 + 0));
                        uint _16729 = _16661 + 28u;
                        uint _16730 = _16729 + _10039;
                        float _16737 = asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16730 < _10039) ? _16729 : _16730), 2147483584u) >> 2u) * 4 + 0));
                        float _16738 = mad(_1431, _16642, mad(_1430, _16637, (_16648 || _12715) ? 0.0f : _16647));
                        uint _16742 = (12616645u * ((_16660 << 8u) >> 8u)) + _16654;
                        precise float _16743 = float(16777215u & _16632) + _12740;
                        precise float _16744 = _12672 * _16738;
                        uint _16752 = (12616645u * ((_16742 << 8u) >> 8u)) + _16660;
                        precise float _16756 = _16631 * _1451;
                        precise float _16759 = _16631 * _1525;
                        uint _16762 = (_16752 >> 12u) ^ _16752;
                        uint _16768 = (12616645u * ((_16762 << 8u) >> 8u)) + ((_16742 >> 12u) ^ _16742);
                        float _16769 = mad(_1453, _16642, mad(_1452, _16637, (_16648 || _12719) ? 0.0f : _16756));
                        float _16770 = mad(_1527, _16642, mad(_1526, _16637, (_16648 || _12723) ? 0.0f : _16759));
                        uint _16774 = (12616645u * ((_16768 << 8u) >> 8u)) + _16762;
                        precise float _16775 = _12680 * _16769;
                        uint _16785 = _10044 + 56u;
                        precise float _16786 = _12685 * _16770;
                        uint _16791 = _16785 + _10039;
                        uint _16799 = _16785 + 4u;
                        uint _16800 = _16799 + _10039;
                        uint _16808 = _16785 + 8u;
                        uint _16809 = _16808 + _10039;
                        float _16819 = asfloat(_12673 ? asuint((_12765 || (_16738 == 0.0f)) ? 0.0f : _16744) : 0u);
                        precise float _16820 = _16819 * _16819;
                        uint _16822 = _10044 + 68u;
                        float _16825 = asfloat(_12681 ? asuint((_12744 || (_16769 == 0.0f)) ? 0.0f : _16775) : 0u);
                        uint _16828 = _16822 + _10039;
                        uint _16836 = _16822 + 4u;
                        uint _16837 = _16836 + _10039;
                        float _16844 = asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16837 < _10039) ? _16836 : _16837), 2147483584u) >> 2u) * 4 + 0));
                        uint _16845 = _16822 + 8u;
                        uint _16846 = _16845 + _10039;
                        float _16854 = mad(1.1920928955078125e-07f, float((16777215u & _16774) ^ (_16774 >> 12u)), -1.0f);
                        float _16857 = asfloat(_12684 ? asuint((_12750 || (_16770 == 0.0f)) ? 0.0f : _16786) : 0u);
                        float _16858 = mad(_16857, _16857, mad(_16825, _16825, _16820));
                        float _16859 = mad(1.1920928955078125e-07f, float((16777215u & _16768) ^ (_16768 >> 12u)), -1.0f);
                        precise float _16860 = _16854 * _16854;
                        precise float _16866 = (-0.0f) - spvUnpackHalf2x16(_16681).x;
                        float _16869 = sqrt(_16858);
                        uint _16870 = _10044 + 44u;
                        uint _16872 = _16870 + _10039;
                        float _16879 = asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16872 < _10039) ? _16870 : _16872), 2147483584u) >> 2u) * 4 + 0));
                        uint _16880 = _16870 + 4u;
                        uint _16881 = _16880 + _10039;
                        float _16888 = asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16881 < _10039) ? _16880 : _16881), 2147483584u) >> 2u) * 4 + 0));
                        uint _16889 = _16870 + 8u;
                        uint _16890 = _16889 + _10039;
                        float _16897 = asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16890 < _10039) ? _16889 : _16890), 2147483584u) >> 2u) * 4 + 0));
                        precise float _16899 = _9800 - asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16800 < _10039) ? _16799 : _16800), 2147483584u) >> 2u) * 4 + 0));
                        precise float _16900 = 1.0f / mad(spvUnpackHalf2x16(_16681 >> 16u).x, 1.0f, _16866);
                        uint _16901 = asuint(_16900);
                        precise float _16902 = _9797 - asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16791 < _10039) ? _16785 : _16791), 2147483584u) >> 2u) * 4 + 0));
                        precise float _16903 = float((16777215u & _16646) ^ (_16646 >> 12u)) + _12736;
                        float _16904 = mad(_16869, 1.0f, _16866);
                        float _16905 = rsqrt(mad(_16859, _16859, _16860));
                        precise float _16906 = _16844 * _16899;
                        float _16913 = mad(spvUnpackHalf2x16(_16691).x, 0.00999999977648258209228515625f, 0.0f);
                        float _16917 = mad(spvUnpackHalf2x16(_16691 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                        precise float _16918 = _9794 - asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16809 < _10039) ? _16808 : _16809), 2147483584u) >> 2u) * 4 + 0));
                        precise float _16920 = _16913 * _16625;
                        bool _16922 = _16625 == 0.0f;
                        float _16924 = _16920;
                        uint _16925 = asuint(_16924);
                        precise float _16926 = _16917 * _16625;
                        float _16929 = _16926;
                        precise float _16930 = 5.9604644775390625e-08f * _16903;
                        float _16932 = _16930;
                        precise float _16933 = 5.9604644775390625e-08f * _16743;
                        float _16935 = _16933;
                        precise float _16936 = _16904 * _16900;
                        float _16942 = rsqrt(_16858);
                        precise float _16943 = _16854 * _16905;
                        bool _16945 = _16905 == 0.0f;
                        float _16947 = ((_16854 == 0.0f) || _16945) ? 0.0f : _16943;
                        uint _16948 = asuint(_16947);
                        precise float _16949 = _16859 * _16905;
                        float _16952 = ((_16859 == 0.0f) || _16945) ? 0.0f : _16949;
                        uint _16953 = asuint(_16952);
                        float _16955 = clamp(mad(_16918, asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16846 < _10039) ? _16845 : _16846), 2147483584u) >> 2u) * 4 + 0)), mad(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16828 < _10039) ? _16822 : _16828), 2147483584u) >> 2u) * 4 + 0)), _16902, _16906)), 0.0f, 1.0f);
                        float _16959 = mad(spvUnpackHalf2x16(asuint(asfloat(heap_ByteAddressBuffer(_10027).Load<uint>((min(((_16663 < _10039) ? _16661 : _16663), 2147483584u) >> 2u) * 4 + 0))) >> 16u).x, clamp(((_16904 == 0.0f) || (_16900 == 0.0f)) ? 0.0f : _16936, 0.0f, 1.0f), 0.0f);
                        float _16960 = mad(_16924, _16947, _16932);
                        float _16961 = mad(_16924, _16952, _16935);
                        float _16962 = mad(_16929, _16947, _16932);
                        float _16963 = mad(_16929, _16952, _16935);
                        uint _16964 = 0u;
                        uint _16966 = _16948;
                        uint _16968 = _16953;
                        uint _16965;
                        uint _16967;
                        uint _16969;
                        bool _16995;
                        for (;;)
                        {
                            uint _16970 = WaveReadLaneFirst(_13629);
                            uint _16971 = WaveReadLaneFirst(_13630);
                            uint _16972 = WaveReadLaneFirst(_13631);
                            uint _16973 = WaveReadLaneFirst(_13632);
                            bool _16978 = (uint64_t(_16970) | (uint64_t(_16971) << 32ull)) == _13902;
                            bool _16983 = (uint64_t(_16972) | (uint64_t(_16973) << 32ull)) == _13911;
                            bool _16984 = _16983 && _16978;
                            float4 _16986 = heap_Texture2D_float4(_13923).SampleLevel(heap_sampler(_13926), float2(_16961, _16960), 0.0f);
                            _16967 = _16984 ? asuint(_16986.x) : _16966;
                            _16969 = _16984 ? asuint(_16986.y) : _16968;
                            _16965 = _16964 + 1u;
                            _16995 = (_16983 ? (!_16978) : true) && (_16965 < 1048576u);
                            if (_16995)
                            {
                                _16964 = _16965;
                                _16966 = _16967;
                                _16968 = _16969;
                                continue;
                            }
                            else
                            {
                                break;
                            }
                        }
                        float _16996 = asfloat(_16967);
                        float _16998 = asfloat(_16969);
                        uint _17000 = 0u;
                        uint _17002 = _16901;
                        uint _17004 = _16925;
                        uint _17001;
                        uint _17003;
                        uint _17005;
                        bool _17031;
                        for (;;)
                        {
                            uint _17006 = WaveReadLaneFirst(_13629);
                            uint _17007 = WaveReadLaneFirst(_13630);
                            uint _17008 = WaveReadLaneFirst(_13631);
                            uint _17009 = WaveReadLaneFirst(_13632);
                            bool _17014 = (uint64_t(_17006) | (uint64_t(_17007) << 32ull)) == _13902;
                            bool _17019 = (uint64_t(_17008) | (uint64_t(_17009) << 32ull)) == _13911;
                            bool _17020 = _17019 && _17014;
                            float4 _17022 = heap_Texture2D_float4(_13923).SampleLevel(heap_sampler(_13926), float2(_16963, _16962), 0.0f);
                            _17003 = _17020 ? asuint(_17022.x) : _17002;
                            _17005 = _17020 ? asuint(_17022.y) : _17004;
                            _17001 = _17000 + 1u;
                            _17031 = (_17019 ? (!_17014) : true) && (_17001 < 1048576u);
                            if (_17031)
                            {
                                _17000 = _17001;
                                _17002 = _17003;
                                _17004 = _17005;
                                continue;
                            }
                            else
                            {
                                break;
                            }
                        }
                        bool _17033 = 9.9999997473787516355514526367188e-05f < _16869;
                        uint _17034 = (_10062 >> 6u) & 28u;
                        precise float _17035 = _16825 * _16942;
                        bool _17037 = _16942 == 0.0f;
                        uint _17046 = ((_17034 + 31152u) - 31152u) >> 2u;
                        uint _17052 = ((_17034 + 31184u) - 31152u) >> 2u;
                        uint _17058 = ((_17034 + 31216u) - 31152u) >> 2u;
                        uint _17064 = ((_17034 + 31248u) - 31152u) >> 2u;
                        precise float _17069 = _16819 * _16942;
                        precise float _17075 = asfloat(_17003) - _16996;
                        precise float _17076 = _17075 * 2.0f;
                        precise float _17078 = _16857 * _16942;
                        precise float _17084 = asfloat(_17005) - _16998;
                        precise float _17085 = _17084 * 2.0f;
                        float2 _17089 = spvUnpackHalf2x16(_16701);
                        float _17090 = _17089.x;
                        precise float _17091 = (-0.0f) - _17090;
                        precise float _17100 = _16955 * _16955;
                        float _17101 = mad(_17076, _16959, mad(_16996, 2.0f, -1.0f));
                        float _17102 = asfloat(_17033 ? asuint(((_16825 == 0.0f) || _17037) ? 0.0f : _17035) : 0u);
                        precise float _17103 = _16728 * _17102;
                        bool _17104 = _16728 == 0.0f;
                        bool _17105 = _17102 == 0.0f;
                        precise float _17109 = _16888 * _17102;
                        bool _17110 = _16888 == 0.0f;
                        float _17113 = mad(_16959, mad(spvUnpackHalf2x16(_16701 >> 16u).x, 1.0f, _17091), _17090);
                        precise float _17115 = 1.0f / ((((953267991u | _10134) & 2147483647u) == 0u) ? asfloat(953267991u & _10134) : max(9.9999997473787516355514526367188e-05f, _10133));
                        float _17116 = asfloat(_17033 ? asuint(((_16819 == 0.0f) || _17037) ? 0.0f : _17069) : 0u);
                        precise float _17119 = _16710 * _16959;
                        float _17123 = ((_16710 == 0.0f) || (_16959 == 0.0f)) ? 0.0f : _17119;
                        float _17124 = mad(_17085, _16959, mad(_16998, 2.0f, -1.0f));
                        float _17127 = mad(_17100, asfloat(_106[(_17064 > 67u) ? 67u : _17064]), asfloat(_106[(_17058 > 67u) ? 67u : _17058]));
                        precise float _17128 = _17101 * _17113;
                        bool _17130 = _17113 == 0.0f;
                        float _17133 = asfloat(_17033 ? asuint(((_16857 == 0.0f) || _17037) ? 0.0f : _17078) : 0u);
                        precise float _17136 = _16879 * _16728;
                        bool _17137 = _16879 == 0.0f;
                        precise float _17140 = _17127 * _16955;
                        float _17144 = _17140;
                        precise float _17145 = _17124 * _17113;
                        float _17149 = mad(mad(_16737, _17133, mad(_16719, _17116, (_17104 || _17105) ? 0.0f : _17103)), _17123, ((_17101 == 0.0f) || _17130) ? 0.0f : _17128);
                        float _17150 = asfloat(_106[(_17046 > 67u) ? 67u : _17046]);
                        precise float _17151 = _17150 * _17100;
                        precise float _17156 = _16897 * _16719;
                        bool _17157 = _16897 == 0.0f;
                        bool _17158 = _16719 == 0.0f;
                        precise float _17161 = _17144 * _17115;
                        float _17165 = ((_17144 == 0.0f) || (_17115 == 0.0f)) ? 0.0f : _17161;
                        float _17166 = mad(mad(_16897, _17133, mad(_16879, _17116, (_17110 || _17105) ? 0.0f : _17109)), _17123, ((_17124 == 0.0f) || _17130) ? 0.0f : _17145);
                        precise float _17167 = _17100 * _17100;
                        precise float _17168 = _16888 * _16737;
                        bool _17169 = _16737 == 0.0f;
                        precise float _17172 = (-0.0f) - (_17156);
                        float _17173 = mad(_16879, _16737, _17172);
                        precise float _17174 = _17165 * _17149;
                        bool _17175 = _17165 == 0.0f;
                        bool _17176 = _17149 == 0.0f;
                        float _17178 = (_17175 || _17176) ? 0.0f : _17174;
                        precise float _17179 = _17165 * _17166;
                        bool _17180 = _17166 == 0.0f;
                        float _17182 = (_17175 || _17180) ? 0.0f : _17179;
                        float _17184 = mad(asfloat(_106[(_17052 > 67u) ? 67u : _17052]), _17167, _17151);
                        precise float _17185 = (-0.0f) - (_17168);
                        float _17186 = mad(_16897, _16728, _17185);
                        precise float _17187 = (-0.0f) - (_17136);
                        float _17188 = mad(_16888, _16719, _17187);
                        float _17189 = mad(_17178, _17178, 1.0f);
                        float _17190 = mad(_17182, _17182, 1.0f);
                        precise float _17191 = 1.0f / _17178;
                        precise float _17192 = _17184 * _17149;
                        bool _17193 = _17184 == 0.0f;
                        float _17195 = (_17193 || _17176) ? 0.0f : _17192;
                        precise float _17196 = _17184 * _17166;
                        float _17198 = (_17193 || _17180) ? 0.0f : _17196;
                        precise float _17202 = _16719 * _17195;
                        bool _17203 = _17195 == 0.0f;
                        precise float _17206 = _16728 * _17195;
                        precise float _17209 = _16879 * _17198;
                        bool _17210 = _17198 == 0.0f;
                        precise float _17214 = _17195 * _17191;
                        float _17217 = (_17203 || (_17191 == 0.0f)) ? 0.0f : _17214;
                        precise float _17218 = _16737 * _17195;
                        precise float _17221 = 1.0f / _17182;
                        precise float _17222 = (-1.0f) + sqrt(_17189);
                        precise float _17223 = (-1.0f) + sqrt(_17190);
                        precise float _17224 = _17217 * _17222;
                        float _17230 = rsqrt(_17189);
                        precise float _17231 = _16888 * _17198;
                        precise float _17234 = _17198 * _17221;
                        float _17237 = (_17210 || (_17221 == 0.0f)) ? 0.0f : _17234;
                        precise float _17241 = _16897 * _17198;
                        float _17244 = rsqrt(_17190);
                        precise float _17245 = _17237 * _17223;
                        float _17251 = asfloat((0.001000000047497451305389404296875f < abs(_17178)) ? asuint(((_17217 == 0.0f) || (_17222 == 0.0f)) ? 0.0f : _17224) : 0u);
                        precise float _17252 = (-0.0f) - ((_17169 || _17203) ? 0.0f : _17218);
                        float _17253 = mad(_17251, _17188, _17252);
                        precise float _17254 = (-0.0f) - ((_17158 || _17203) ? 0.0f : _17202);
                        float _17255 = mad(_17251, _17186, _17254);
                        precise float _17256 = (-0.0f) - ((_17104 || _17203) ? 0.0f : _17206);
                        float _17257 = mad(_17251, _17173, _17256);
                        precise float _17259 = _17253 * _17230;
                        bool _17261 = _17230 == 0.0f;
                        precise float _17264 = _17257 * _17230;
                        float _17268 = asfloat((0.001000000047497451305389404296875f < abs(_17182)) ? asuint(((_17237 == 0.0f) || (_17223 == 0.0f)) ? 0.0f : _17245) : 0u);
                        precise float _17269 = (-0.0f) - ((_17137 || _17210) ? 0.0f : _17209);
                        precise float _17271 = (-0.0f) - ((_17110 || _17210) ? 0.0f : _17231);
                        precise float _17273 = (-0.0f) - ((_17157 || _17210) ? 0.0f : _17241);
                        precise float _17275 = _17255 * _17230;
                        precise float _17279 = (-0.0f) - mad(_17268, _17188, _17273);
                        precise float _17280 = (-0.0f) - (((_17253 == 0.0f) || _17261) ? 0.0f : _17259);
                        float _17281 = mad(_17279, _17244, _17280);
                        precise float _17282 = (-0.0f) - mad(_17268, _17173, _17271);
                        precise float _17283 = (-0.0f) - (((_17257 == 0.0f) || _17261) ? 0.0f : _17264);
                        float _17284 = mad(_17282, _17244, _17283);
                        precise float _17285 = (-0.0f) - mad(_17268, _17186, _17269);
                        precise float _17286 = (-0.0f) - (((_17255 == 0.0f) || _17261) ? 0.0f : _17275);
                        float _17287 = mad(_17285, _17244, _17286);
                        precise float _17288 = _14268 - _17281;
                        precise float _17289 = _14262 - _17284;
                        precise float _17290 = _14265 - _17287;
                        _17297 = asuint(mad(_17288, _13855, _17281));
                        _17298 = asuint(mad(_17289, _13855, _17284));
                        _17299 = asuint(mad(_17290, _13855, _17287));
                    }
                    else
                    {
                        _17297 = asuint(_14268);
                        _17298 = asuint(_14262);
                        _17299 = asuint(_14265);
                    }
                    uint _17307 = (12616645u * ((asuint(_12770) << 8u) >> 8u)) + 1013904223u;
                    uint _17311 = (((_1119 << 8u) >> 8u) * 12616645u) + 1013904223u;
                    precise float _17312 = _12708 * _12708;
                    float _17313 = asfloat(_1120);
                    float _17314 = mad(_1860, _17313, _13764);
                    uint _17318 = (_17311 << 8u) >> 8u;
                    uint _17320 = (((_17307 << 8u) >> 8u) * _17318) + ((12616645u * ((asuint(_12755) << 8u) >> 8u)) + 1013904223u);
                    uint _17323 = (_17320 << 8u) >> 8u;
                    uint _17325 = (_17323 * _17318) + _17307;
                    float _17327 = mad(_12703, _12703, mad(_12698, _12698, _17312));
                    uint _17328 = asuint(_17327);
                    uint _17332 = (_17323 * ((_17325 << 8u) >> 8u)) + _17311;
                    uint _17336 = (_17325 >> 12u) ^ _17325;
                    uint _17337 = (_17332 >> 12u) ^ _17332;
                    uint _17341 = (_17337 << 8u) >> 8u;
                    uint _17343 = (((_17336 << 8u) >> 8u) * _17341) + ((_17320 >> 12u) ^ _17320);
                    uint _17345 = (_17343 << 8u) >> 8u;
                    uint _17347 = (_17345 * _17341) + _17336;
                    uint _17352 = (_17347 << 8u) >> 8u;
                    uint _17356 = (12616645u * _17352) + 1013904223u;
                    float _17358 = float(16777215u & _17343);
                    uint _17362 = (12616645u * ((((_17345 * _17352) + _17337) << 8u) >> 8u)) + 1013904223u;
                    float _17363 = float(16777215u & _17347);
                    uint _17367 = (_17362 << 8u) >> 8u;
                    uint _17369 = (((_17356 << 8u) >> 8u) * _17367) + ((12616645u * _17345) + 1013904223u);
                    uint _17371 = (_17369 << 8u) >> 8u;
                    uint _17373 = (_17371 * _17367) + _17356;
                    uint _17378 = (_17371 * ((_17373 << 8u) >> 8u)) + _17362;
                    uint _17381 = _17378 >> 12u;
                    uint _17382 = (_17373 >> 12u) ^ _17373;
                    precise float _17383 = 0.00999999977648258209228515625f * _1824;
                    float _17385 = _17383;
                    precise float _17387 = _17385 * _17314;
                    bool _17389 = _17314 == 0.0f;
                    float _17391 = _17387;
                    uint _17392 = asuint(_17391);
                    uint _17396 = ((_17381 ^ _17378) << 8u) >> 8u;
                    uint _17398 = (((_17382 << 8u) >> 8u) * _17396) + ((_17369 >> 12u) ^ _17369);
                    precise float _17404 = 5.9604644775390625e-08f * _17363;
                    float _17406 = _17404;
                    float _17410 = mad(1.1920928955078125e-07f, float(16777215u & _17398), -1.0f);
                    uint _17411 = asuint(_17410);
                    float _17412 = mad(1.1920928955078125e-07f, float(16777215u & ((((_17398 << 8u) >> 8u) * _17396) + _17382)), -1.0f);
                    precise float _17413 = _17412 * _17412;
                    float _17415 = rsqrt(mad(_17410, _17410, _17413));
                    precise float _17416 = 0.00999999977648258209228515625f * _1823;
                    float _17418 = _17416;
                    precise float _17419 = _17418 * _17314;
                    float _17422 = _17419;
                    uint _17423 = asuint(_17422);
                    precise float _17424 = 5.9604644775390625e-08f * _17358;
                    float _17426 = _17424;
                    precise float _17427 = _17412 * _17415;
                    bool _17429 = _17415 == 0.0f;
                    float _17431 = ((_17412 == 0.0f) || _17429) ? 0.0f : _17427;
                    precise float _17432 = _17410 * _17415;
                    float _17435 = ((_17410 == 0.0f) || _17429) ? 0.0f : _17432;
                    uint _17436 = asuint(_17435);
                    float _17438 = mad(_17431, _17422, _17406);
                    float _17439 = mad(_17435, _17422, _17426);
                    float _17440 = mad(_17435, _17391, _17426);
                    float _17441 = mad(_17431, _17391, _17406);
                    uint _17442 = 0u;
                    uint _17444 = _17392;
                    uint _17446 = _17436;
                    uint _17448 = _17328;
                    uint _17443;
                    uint _17445;
                    uint _17447;
                    uint _17449;
                    bool _17477;
                    for (;;)
                    {
                        uint _17450 = WaveReadLaneFirst(_13629);
                        uint _17451 = WaveReadLaneFirst(_13630);
                        uint _17452 = WaveReadLaneFirst(_13631);
                        uint _17453 = WaveReadLaneFirst(_13632);
                        bool _17458 = (uint64_t(_17450) | (uint64_t(_17451) << 32ull)) == _13902;
                        bool _17463 = (uint64_t(_17452) | (uint64_t(_17453) << 32ull)) == _13911;
                        bool _17464 = _17463 && _17458;
                        float4 _17466 = heap_Texture2D_float4(_13923).SampleLevel(heap_sampler(_13926), float2(_17439, _17438), 0.0f);
                        _17445 = _17464 ? asuint(_17466.x) : _17444;
                        _17447 = _17464 ? asuint(_17466.y) : _17446;
                        _17449 = _17464 ? asuint(_17466.z) : _17448;
                        _17443 = _17442 + 1u;
                        _17477 = (_17463 ? (!_17458) : true) && (_17443 < 1048576u);
                        if (_17477)
                        {
                            _17442 = _17443;
                            _17444 = _17445;
                            _17446 = _17447;
                            _17448 = _17449;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    float _17478 = asfloat(_17445);
                    float _17480 = asfloat(_17447);
                    float _17482 = asfloat(_17449);
                    uint _17484 = 0u;
                    uint _17486 = _17411;
                    uint _17488 = _17423;
                    uint _17490 = _17381;
                    uint _17485;
                    uint _17487;
                    uint _17489;
                    uint _17491;
                    bool _17519;
                    for (;;)
                    {
                        uint _17492 = WaveReadLaneFirst(_13629);
                        uint _17493 = WaveReadLaneFirst(_13630);
                        uint _17494 = WaveReadLaneFirst(_13631);
                        uint _17495 = WaveReadLaneFirst(_13632);
                        bool _17500 = (uint64_t(_17492) | (uint64_t(_17493) << 32ull)) == _13902;
                        bool _17505 = (uint64_t(_17494) | (uint64_t(_17495) << 32ull)) == _13911;
                        bool _17506 = _17505 && _17500;
                        float4 _17508 = heap_Texture2D_float4(_13923).SampleLevel(heap_sampler(_13926), float2(_17440, _17441), 0.0f);
                        _17487 = _17506 ? asuint(_17508.x) : _17486;
                        _17489 = _17506 ? asuint(_17508.y) : _17488;
                        _17491 = _17506 ? asuint(_17508.z) : _17490;
                        _17485 = _17484 + 1u;
                        _17519 = (_17505 ? (!_17500) : true) && (_17485 < 1048576u);
                        if (_17519)
                        {
                            _17484 = _17485;
                            _17486 = _17487;
                            _17488 = _17489;
                            _17490 = _17491;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    precise float _17520 = _1822 - _1821;
                    precise float _17521 = sqrt(_17327) - _1821;
                    precise float _17522 = 1.0f / _17520;
                    uint _17523 = asuint(_17522);
                    precise float _17524 = _17521 * _17522;
                    float _17529 = clamp(((_17521 == 0.0f) || (_17522 == 0.0f)) ? 0.0f : _17524, 0.0f, 1.0f);
                    uint _17530 = 0u;
                    uint _17532 = _17523;
                    uint _17531;
                    uint _17533;
                    bool _17556;
                    for (;;)
                    {
                        uint _17534 = WaveReadLaneFirst(_13625);
                        uint _17535 = WaveReadLaneFirst(_13626);
                        uint _17536 = WaveReadLaneFirst(_13627);
                        uint _17537 = WaveReadLaneFirst(_13628);
                        bool _17542 = (uint64_t(_17534) | (uint64_t(_17535) << 32ull)) == _13814;
                        bool _17547 = (uint64_t(_17536) | (uint64_t(_17537) << 32ull)) == _13823;
                        _17533 = (_17547 && _17542) ? asuint(heap_Texture1D_float4(_13835).SampleLevel(heap_sampler(_13838), _17529, 0.0f).y) : _17532;
                        _17531 = _17530 + 1u;
                        _17556 = (_17547 ? (!_17542) : true) && (_17531 < 1048576u);
                        if (_17556)
                        {
                            _17530 = _17531;
                            _17532 = _17533;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    float _17557 = asfloat(_17533);
                    precise float _17558 = _17557 * _13855;
                    float _17563 = clamp(((_17557 == 0.0f) || (_13855 == 0.0f)) ? 0.0f : _17558, 0.0f, 1.0f);
                    precise float _17565 = asfloat(_17489) - _17480;
                    precise float _17566 = _17565 * 2.0f;
                    precise float _17568 = asfloat(_17487) - _17478;
                    precise float _17569 = _17568 * 2.0f;
                    precise float _17570 = 0.00999999977648258209228515625f * _17313;
                    float _17572 = _17570;
                    precise float _17574 = asfloat(_17491) - _17482;
                    precise float _17575 = _17574 * 2.0f;
                    float _17576 = mad(_17563, _17566, mad(_17480, 2.0f, -1.0f));
                    float _17577 = mad(_17563, _17569, mad(_17478, 2.0f, -1.0f));
                    float _17578 = mad(_17563, _17575, mad(_17482, 2.0f, -1.0f));
                    precise float _17579 = _17572 * _17576;
                    bool _17580 = _17572 == 0.0f;
                    float _17583 = _17579;
                    precise float _17584 = _17572 * _17577;
                    float _17587 = _17584;
                    precise float _17588 = _17572 * _17578;
                    float _17591 = (_17580 || (_17578 == 0.0f)) ? 0.0f : _17588;
                    precise float _17592 = _1844 - _1843;
                    precise float _17593 = _1842 - _1841;
                    float _17594 = mad(_17563, _17592, _1843);
                    precise float _17595 = _1859 - _1858;
                    float _17596 = mad(_17563, _17593, _1841);
                    precise float _17597 = _17583 * _17594;
                    float _17601 = _17597;
                    float _17602 = mad(_17563, _17595, _1858);
                    precise float _17603 = _17587 * _17596;
                    float _17607 = _17603;
                    precise float _17614 = _17591 * _17602;
                    float _17618 = ((_17591 == 0.0f) || (_17602 == 0.0f)) ? 0.0f : _17614;
                    _18992 = asuint(mad(_17618, _1707, mad(_17607, _1694, mad(_17601, _1733, asfloat(_17297)))));
                    _18993 = asuint(mad(_17618, _1693, mad(_17607, _1701, mad(_17601, _1737, asfloat(_17298)))));
                    _18994 = asuint(mad(_17618, _1700, mad(_17607, _1708, mad(_17601, _1729, asfloat(_17299)))));
                    _19270 = true;
                }
                else
                {
                    _18992 = _1797;
                    _18993 = _1797;
                    _18994 = _1797;
                    _19270 = false;
                }
                _17628 = _18992;
                _17629 = _18993;
                _17630 = _18994;
                _19264 = _19263;
                _18917 = _19270;
            }
            uint _18924;
            uint _18926;
            uint _18928;
            uint _18930;
            uint _18932;
            uint _18934;
            uint _18936;
            uint _18938;
            uint _18940;
            uint _18942;
            uint _18944;
            uint _18946;
            uint _18948;
            uint _18950;
            uint _18952;
            uint _18954;
            uint _18956;
            uint _18958;
            uint _18960;
            uint _18962;
            uint _18964;
            uint _18966;
            uint _18968;
            uint _18970;
            uint _18972;
            uint _18974;
            uint _18976;
            uint _18978;
            uint _18980;
            uint _18982;
            uint _18984;
            uint _18986;
            uint _18988;
            uint _18990;
            if (_18917)
            {
                precise float _17633 = asfloat(_17630) + _9797;
                precise float _17635 = asfloat(_17629) + _9800;
                precise float _17637 = asfloat(_17628) + _9794;
                precise float _17638 = _9798 * _1383;
                bool _17639 = _9798 == 0.0f;
                bool _17640 = _1383 == 0.0f;
                precise float _17645 = _17633 * _1429;
                bool _17646 = _17633 == 0.0f;
                precise float _17650 = _17633 * _1430;
                precise float _17654 = _9798 * _1384;
                bool _17655 = _1384 == 0.0f;
                float _17659 = asfloat((1u == (1u & (_1341 >> 31u))) ? asuint(_1558) : 1065353216u);
                precise float _17660 = _17659 * _1148;
                precise float _17667 = _17633 * _1431;
                precise float _17672 = _9798 * _1385;
                bool _17673 = _1385 == 0.0f;
                precise float _17676 = _1383 * _1700;
                uint _17681 = (_1301 >> 5u) * 4u;
                uint _17690 = asuint(asfloat(table_lists.Load<uint>((min((((_148 + 256u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _17692 = (_17690 >> 31u) != 0u;
                uint _17703 = _17692 ? (_17690 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_17690, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _17704 = _17681 + _17703;
                uint _17707 = min((_17692 ? 606783u : _17690), 999999u);
                uint _17719 = min((_1263 + 416u), 2147483584u) >> 2u;
                float4 _17732 = asfloat(heap_ByteAddressBuffer(_1264).Load4(_17719 * 4 + 0));
                float _17733 = _17732.x;
                float _17734 = _17732.y;
                float _17735 = _17732.z;
                float _17736 = _17732.w;
                uint _17739 = min((_1263 + 432u), 2147483584u) >> 2u;
                float4 _17752 = asfloat(heap_ByteAddressBuffer(_1264).Load4(_17739 * 4 + 0));
                uint _17760 = min((_1263 + 448u), 2147483584u) >> 2u;
                float4 _17773 = asfloat(heap_ByteAddressBuffer(_1264).Load4(_17760 * 4 + 0));
                uint _17781 = min((_1263 + 464u), 2147483584u) >> 2u;
                float4 _17794 = asfloat(heap_ByteAddressBuffer(_1264).Load4(_17781 * 4 + 0));
                uint _17802 = min((_1263 + 352u), 2147483584u) >> 2u;
                float4 _17815 = asfloat(heap_ByteAddressBuffer(_1264).Load4(_17802 * 4 + 0));
                float _17816 = _17815.x;
                float _17817 = _17815.y;
                float _17818 = _17815.z;
                float _17819 = _17815.w;
                uint _17823 = min((_1263 + 368u), 2147483584u) >> 2u;
                float4 _17836 = asfloat(heap_ByteAddressBuffer(_1264).Load4(_17823 * 4 + 0));
                uint _17844 = min((_1263 + 384u), 2147483584u) >> 2u;
                float4 _17857 = asfloat(heap_ByteAddressBuffer(_1264).Load4(_17844 * 4 + 0));
                uint _17864 = min((_1263 + 400u), 2147483584u) >> 2u;
                float4 _17877 = asfloat(heap_ByteAddressBuffer(_1264).Load4(_17864 * 4 + 0));
                precise float _17882 = mad(_17637, _1525, mad(_17635, _1451, (_17646 || (_1429 == 0.0f)) ? 0.0f : _17645)) + _1567;
                precise float _17883 = _1384 * _1700;
                precise float _17886 = _1383 * _1708;
                precise float _17889 = _1384 * _1708;
                precise float _17892 = _1385 * _1700;
                precise float _17895 = _1385 * _1708;
                uint _17899 = min(_1263, 2147483584u) >> 2u;
                float3 _17909 = asfloat(heap_ByteAddressBuffer(_1264).Load3(_17899 * 4 + 0));
                float _17910 = _17909.x;
                float _17911 = _17909.y;
                float _17912 = _17909.z;
                uint _17915 = min((_1263 + 16u), 2147483584u) >> 2u;
                float3 _17925 = asfloat(heap_ByteAddressBuffer(_1264).Load3(_17915 * 4 + 0));
                uint _17931 = min((_1263 + 32u), 2147483584u) >> 2u;
                float3 _17941 = asfloat(heap_ByteAddressBuffer(_1264).Load3(_17931 * 4 + 0));
                uint _17947 = min((_1263 + 48u), 2147483584u) >> 2u;
                float3 _17957 = asfloat(heap_ByteAddressBuffer(_1264).Load3(_17947 * 4 + 0));
                precise float _17972 = _17734 * _17882;
                bool _17974 = _17882 == 0.0f;
                precise float _17977 = mad(_9795, _1484, mad(_9801, _1361, (_17639 || _17640) ? 0.0f : _17638)) + _1588;
                precise float _17979 = mad(_17637, _1526, mad(_17635, _1452, (_17646 || (_1430 == 0.0f)) ? 0.0f : _17650)) + _1586;
                float _17981 = mad(_1707, _1484, mad(_1693, _1361, _17676));
                float _17983 = mad(_1707, _1485, mad(_1693, _1362, _17883));
                float _17985 = mad(_1707, _1486, mad(_1693, _1363, _17892));
                float _17987 = mad(_1694, _1484, mad(_1701, _1361, (_17640 || _1711) ? 0.0f : _17886));
                float _17989 = mad(_1694, _1485, mad(_1701, _1362, (_17655 || _1711) ? 0.0f : _17889));
                float _17991 = mad(_1694, _1486, mad(_1701, _1363, (_17673 || _1711) ? 0.0f : _17895));
                precise float _17993 = _17733 * _17882;
                precise float _17997 = mad(_9795, _1485, mad(_9801, _1362, (_17639 || _17655) ? 0.0f : _17654)) + _1587;
                precise float _17999 = _17816 * _17977;
                bool _18001 = _17977 == 0.0f;
                precise float _18004 = _17817 * _17977;
                precise float _18008 = _17818 * _17977;
                precise float _18012 = _17819 * _17977;
                precise float _18016 = _17987 * _17985;
                precise float _18021 = _17989 * _17981;
                precise float _18026 = mad(_17637, _1527, mad(_17635, _1453, (_17646 || (_1431 == 0.0f)) ? 0.0f : _17667)) + _1590;
                precise float _18028 = mad(_9795, _1486, mad(_9801, _1363, (_17639 || _17673) ? 0.0f : _17672)) + _1591;
                precise float _18030 = _17735 * _17882;
                precise float _18034 = _17736 * _17882;
                uint _18046 = asuint(asfloat(table_lists.Load<uint>((min((((_148 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _18048 = (_18046 >> 31u) != 0u;
                uint _18051 = min((_18048 ? 606783u : _18046), 999999u);
                uint _18061 = _18048 ? (_18046 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_18046, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _18062 = 68u + _18061;
                float _18069 = asfloat(heap_ByteAddressBuffer(_18051).Load<uint>((min(((_18062 < _18061) ? 68u : _18062), 2147483584u) >> 2u) * 4 + 0));
                uint _18070 = 72u + _18061;
                float _18077 = asfloat(heap_ByteAddressBuffer(_18051).Load<uint>((min(((_18070 < _18061) ? 72u : _18070), 2147483584u) >> 2u) * 4 + 0));
                precise float _18078 = _17991 * _17983;
                precise float _18083 = _17910 * _17977;
                precise float _18087 = _17911 * _17977;
                precise float _18091 = _17912 * _17977;
                precise float _18103 = (-0.0f) - (((_17991 == 0.0f) || (_17983 == 0.0f)) ? 0.0f : _18078);
                float _18104 = mad(_17989, _17985, _18103);
                precise float _18105 = (-0.0f) - (((_17987 == 0.0f) || (_17985 == 0.0f)) ? 0.0f : _18016);
                float _18106 = mad(_17991, _17981, _18105);
                precise float _18107 = (-0.0f) - (((_17989 == 0.0f) || (_17981 == 0.0f)) ? 0.0f : _18021);
                float _18108 = mad(_17987, _17983, _18107);
                precise float _18117 = _17794.y + mad(_17773.y, _18026, mad(_17752.y, _17979, ((_17734 == 0.0f) || _17974) ? 0.0f : _17972));
                precise float _18118 = _18104 * _1724;
                precise float _18123 = _18106 * _1724;
                precise float _18128 = _18108 * _1724;
                precise float _18133 = mad(_17773.x, _18026, mad(_17752.x, _17979, ((_17733 == 0.0f) || _17974) ? 0.0f : _17993)) + _17794.x;
                precise float _18134 = _18133 * 0.5f;
                precise float _18138 = (-0.5f) * _18117;
                float _18140 = _18138;
                precise float _18142 = _17877.z + mad(_17857.z, _18028, mad(_17836.z, _17997, ((_17818 == 0.0f) || _18001) ? 0.0f : _18008));
                precise float _18145 = _17877.w + mad(_17857.w, _18028, mad(_17836.w, _17997, ((_17819 == 0.0f) || _18001) ? 0.0f : _18012));
                precise float _18147 = _17877.x + mad(_17857.x, _18028, mad(_17836.x, _17997, ((_17816 == 0.0f) || _18001) ? 0.0f : _17999));
                precise float _18149 = _17877.y + mad(_17857.y, _18028, mad(_17836.y, _17997, ((_17817 == 0.0f) || _18001) ? 0.0f : _18004));
                precise float _18151 = _17794.w + mad(_17773.w, _18026, mad(_17752.w, _17979, ((_17736 == 0.0f) || _17974) ? 0.0f : _18034));
                precise float _18153 = _17957.z + mad(_17941.z, _18028, mad(_17925.z, _17997, ((_17912 == 0.0f) || _18001) ? 0.0f : _18091));
                precise float _18155 = _17957.x + mad(_17941.x, _18028, mad(_17925.x, _17997, ((_17910 == 0.0f) || _18001) ? 0.0f : _18083));
                precise float _18157 = _17957.y + mad(_17941.y, _18028, mad(_17925.y, _17997, ((_17911 == 0.0f) || _18001) ? 0.0f : _18087));
                precise float _18159 = _17794.z + mad(_17773.z, _18026, mad(_17752.z, _17979, ((_17735 == 0.0f) || _17974) ? 0.0f : _18030));
                precise float _18161 = _18069 * _18134;
                precise float _18167 = _18077 * _18140;
                uint _18173 = asuint(asfloat(heap_ByteAddressBuffer(_17707).Load<uint>((min(((_17704 < _17703) ? _17681 : _17704), 2147483584u) >> 2u) * 4 + 0))) & (1u << (_1248 & 31u));
                bool _18174 = 0u != _18173;
                _18924 = _1199;
                _18926 = _1200;
                _18928 = 1065353216u;
                _18930 = 1065353216u;
                _18932 = asuint(_17981);
                _18934 = asuint(_17983);
                _18936 = asuint(_17985);
                _18938 = asuint(_1572);
                _18940 = ((_1212 << 16u) & 16711680u) | _1301;
                _18942 = _18173;
                _18944 = asuint(_1580);
                _18946 = asuint(_1582);
                _18948 = asuint(_1584);
                _18950 = asuint(_17660);
                _18952 = asuint(((_18104 == 0.0f) || _1727) ? 0.0f : _18118);
                _18954 = asuint(((_18106 == 0.0f) || _1727) ? 0.0f : _18123);
                _18956 = asuint(((_18108 == 0.0f) || _1727) ? 0.0f : _18128);
                _18958 = asuint(_18155);
                _18960 = asuint(_18157);
                _18962 = asuint(_18153);
                _18964 = asuint(_17987);
                _18966 = asuint(_17989);
                _18968 = asuint(_17991);
                _18970 = asuint(_17977);
                _18972 = asuint(_17997);
                _18974 = asuint(_18028);
                _18976 = asuint(((_18069 == 0.0f) || (_18134 == 0.0f)) ? 0.0f : _18161);
                _18978 = asuint(((_18077 == 0.0f) || (_18140 == 0.0f)) ? 0.0f : _18167);
                _18980 = asuint(_18159);
                _18982 = asuint(_18151);
                _18984 = _18174 ? 0u : asuint(_18147);
                _18986 = _18174 ? 0u : asuint(_18149);
                _18988 = _18174 ? 0u : asuint(_18142);
                _18990 = _18174 ? 1065353216u : asuint(_18145);
            }
            else
            {
                _18924 = _1797;
                _18926 = _1797;
                _18928 = _1797;
                _18930 = _1797;
                _18932 = _1797;
                _18934 = _1797;
                _18936 = _1797;
                _18938 = _1797;
                _18940 = _1797;
                _18942 = _1797;
                _18944 = _1797;
                _18946 = _1797;
                _18948 = _1797;
                _18950 = _1797;
                _18952 = _1797;
                _18954 = _1797;
                _18956 = _1797;
                _18958 = _1797;
                _18960 = _1797;
                _18962 = _1797;
                _18964 = _1797;
                _18966 = _1797;
                _18968 = _1797;
                _18970 = _1797;
                _18972 = _1797;
                _18974 = _1797;
                _18976 = _1797;
                _18978 = _1797;
                _18980 = _1797;
                _18982 = _1797;
                _18984 = _1797;
                _18986 = _1797;
                _18988 = _1797;
                _18990 = _1797;
            }
            _18925 = _18924;
            _18927 = _18926;
            _18929 = _18928;
            _18931 = _18930;
            _18933 = _18932;
            _18935 = _18934;
            _18937 = _18936;
            _18939 = _18938;
            _18941 = _18940;
            _18943 = _18942;
            _18945 = _18944;
            _18947 = _18946;
            _18949 = _18948;
            _18951 = _18950;
            _18953 = _18952;
            _18955 = _18954;
            _18957 = _18956;
            _18959 = _18958;
            _18961 = _18960;
            _18963 = _18962;
            _18965 = _18964;
            _18967 = _18966;
            _18969 = _18968;
            _18971 = _18970;
            _18973 = _18972;
            _18975 = _18974;
            _18977 = _18976;
            _18979 = _18978;
            _18981 = _18980;
            _18983 = _18982;
            _18985 = _18984;
            _18987 = _18986;
            _18989 = _18988;
            _18991 = _18990;
            _18907 = _19264;
        }
        else
        {
            _18925 = _1797;
            _18927 = _1797;
            _18929 = _1797;
            _18931 = _1797;
            _18933 = _1797;
            _18935 = _1797;
            _18937 = _1797;
            _18939 = _1797;
            _18941 = _1797;
            _18943 = _1797;
            _18945 = _1797;
            _18947 = _1797;
            _18949 = _1797;
            _18951 = _1797;
            _18953 = _1797;
            _18955 = _1797;
            _18957 = _1797;
            _18959 = _1797;
            _18961 = _1797;
            _18963 = _1797;
            _18965 = _1797;
            _18967 = _1797;
            _18969 = _1797;
            _18971 = _1797;
            _18973 = _1797;
            _18975 = _1797;
            _18977 = _1797;
            _18979 = _1797;
            _18981 = _1797;
            _18983 = _1797;
            _18985 = _1797;
            _18987 = _1797;
            _18989 = _1797;
            _18991 = _1797;
            _18907 = _19261;
        }
        if (_18907)
        {
            return;
        }
        _18179 = _18925;
        _18180 = _18927;
        _18181 = _18929;
        _18182 = _18931;
        _18183 = _18933;
        _18184 = _18935;
        _18185 = _18937;
        _18186 = _18939;
        _18187 = _18941;
        _18188 = _18943;
        _18189 = _18945;
        _18190 = _18947;
        _18191 = _18949;
        _18192 = _18951;
        _18193 = _18953;
        _18194 = _18955;
        _18195 = _18957;
        _18196 = _18959;
        _18197 = _18961;
        _18198 = _18963;
        _18199 = _18965;
        _18200 = _18967;
        _18201 = _18969;
        _18202 = _18971;
        _18203 = _18973;
        _18204 = _18975;
        _18205 = _18977;
        _18206 = _18979;
        _18207 = _18981;
        _18208 = _18983;
        _18209 = _18985;
        _18210 = _18987;
        _18211 = _18989;
        _18212 = _18991;
    }
    else
    {
        _18179 = _407;
        _18180 = _615;
        _18181 = _638;
        _18182 = _610;
        _18183 = 0u;
        _18184 = 0u;
        _18185 = 0u;
        _18186 = 0u;
        _18187 = 0u;
        _18188 = 0u;
        _18189 = 0u;
        _18190 = 0u;
        _18191 = 0u;
        _18192 = 0u;
        _18193 = 0u;
        _18194 = 0u;
        _18195 = 0u;
        _18196 = 0u;
        _18197 = 0u;
        _18198 = 0u;
        _18199 = 0u;
        _18200 = 0u;
        _18201 = 0u;
        _18202 = 0u;
        _18203 = 0u;
        _18204 = 0u;
        _18205 = 0u;
        _18206 = 0u;
        _18207 = 0u;
        _18208 = 0u;
        _18209 = 0u;
        _18210 = 0u;
        _18211 = 0u;
        _18212 = 0u;
    }
    uint _18244;
    if (_186 < _636)
    {
        uint _18216 = ((_637 + (((_595 << 1u) & 65536u) | (_597 >> 16u))) << 2u) + _601;
        uint _18217 = _18216 + _303;
        uint _18225 = asuint(asfloat(heap_ByteAddressBuffer(_293).Load<uint>((min(((_18217 < _303) ? _18216 : _18217), 2147483584u) >> 2u) * 4 + 0)));
        uint _18228 = 7u & 31u;
        uint _18233 = 14u & 31u;
        _18244 = (((127u & _18225) + _635) | ((spvBitfieldUExtract(_18225, _18228, min((7u & 31u), (32u - _18228))) + _635) << 10u)) | ((spvBitfieldUExtract(_18225, _18233, min((7u & 31u), (32u - _18233))) + _635) << 20u);
    }
    else
    {
        _18244 = _18188;
    }
    uint _18253 = WaveReadLaneFirst(uint((128u < _642) || ((128u < _641) || ((_642 == 0u) || (_641 == 0u)))));
    bool _18255 = (1u & _18253) == 1u;
    bool _18275 = _642 > _186;
    if (!(_18275 ? _18255 : true))
    {
        uint _18278 = 10u & 31u;
        uint _18283 = 20u & 31u;
        bool _18292 = _18275 && (!_18255);
        uint _18296 = ((_641 <= (1023u & _18244)) ? _18292 : ((_641 <= spvBitfieldUExtract(_18244, _18283, min((10u & 31u), (32u - _18283)))) ? _18292 : ((_641 <= spvBitfieldUExtract(_18244, _18278, min((10u & 31u), (32u - _18278)))) && _18292))) ? 2147483648u : _18244;
        uint _18298 = _18296 & 1023u;
        uint _18302 = (_18296 >> 10u) & 1023u;
        uint _18306 = (_18296 >> 20u) & 1023u;
        bool _18308 = (((int(_18296) < int(0u)) || (_18298 >= 128u)) || (_18302 >= 128u)) || (_18306 >= 128u);
        gl_PrimitiveTriangleIndicesEXT[gl_LocalInvocationIndex] = uint3(_18308 ? 0u : _18298, _18308 ? 0u : _18302, _18308 ? 0u : _18306);
    }
    if (!((_641 > _186) ? _18255 : true))
    {
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.x = asfloat(_18209);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.y = asfloat(_18210);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.z = asfloat(_18211);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.w = asfloat(_18212);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.x = asfloat(_18179);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.y = asfloat(_18180);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.z = asfloat(_18181);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.w = asfloat(_18182);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_11.x = asfloat(_18196);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_11.y = asfloat(_18197);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_11.z = asfloat(_18198);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.x = asfloat(_18199);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.y = asfloat(_18200);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.z = asfloat(_18201);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_3.x = asfloat(_18193);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_3.y = asfloat(_18194);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_3.z = asfloat(_18195);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.x = asfloat(_18202);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.y = asfloat(_18203);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.z = asfloat(_18204);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.x = asfloat(_18189);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.y = asfloat(_18190);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.z = asfloat(_18191);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.w = asfloat(_18192);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.x = asfloat(_18183);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.y = asfloat(_18184);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.z = asfloat(_18185);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_3 = asfloat(_18186);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.x = asfloat(_18205);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.y = asfloat(_18206);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.z = asfloat(_18207);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.w = asfloat(_18208);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_5 = _18187;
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
