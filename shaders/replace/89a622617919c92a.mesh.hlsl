// 89a622617919c92a, mesh: the skinned foliage props' mesh program of the scene's main draw (paired with pixel 6539386abadf88c7); among the costliest programs of a frame by the card's own timing.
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
//   operand that makes the product 0). 485 of 903 sites plain.
// - The program tells the card its own vertex and triangle counts, known before any vertex is worked on, in
//   place of the declared 128 and 128 with the rest of the triangles empty: the card neither sets up nor
//   stores the outputs a small meshlet does not have.
// - `precise` stays: the positions come out exactly as the title's other programs that draw the same
//   vertices make them.
//
// Every name is a number of the decompile. VICIOUS_SHADER_REPLACE_OFF=89a622617919c92a runs the translation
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
ByteAddressBuffer heap_ByteAddressBuffer(uint i) { ByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }
Texture1D<float4> heap_Texture1D_float4(uint i) { Texture1D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_Texture2D_float4(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture3D<float4> heap_Texture3D_float4(uint i) { Texture3D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_nu_Texture2D_float4(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[NonUniformResourceIndex(i)]; return r; }
SamplerState heap_sampler(uint i) { SamplerState r = SamplerDescriptorHeap[i]; return r; }
SamplerState heap_sampler_nu(uint i) { SamplerState r = SamplerDescriptorHeap[NonUniformResourceIndex(i)]; return r; }

static uint _2874;

static const uint _102[79] = { 1046688563u, 1051347596u, 1052755909u, 1052428586u, 1050253722u, 1046562734u, 1039516303u, 0u, 1061226507u, 1053573060u, 1040484550u, 1019827636u, 0u, 3156465418u, 3164854026u, 0u, 1055077171u, 1059736204u, 1061144517u, 1060817194u, 1058642330u, 1054951342u, 1047904911u, 0u, 1078003723u, 1070350276u, 1057261766u, 1036604852u, 0u, 3173242634u, 1034147594u, 0u, 3212902400u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u, 3214868480u };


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
    uint4 _143 = asuint(user_m0[2u]);
    uint _144 = _143.y;
    uint _145 = gl_LocalInvocationIndex & 63u;
    uint _158 = 24u & 31u;
    uint _165 = (_145 < 32u) ? 0u : (_145 - 32u);
    uint _173 = (gl_WorkGroupID.x * 128u) >> 7u;
    uint4 _177 = asuint(user_m0[3u]);
    uint _178 = _177.y;
    uint _179 = _178 >> 29u;
    uint _182 = (spvBitfieldUExtract((gl_LocalInvocationIndex >> 6u) << 24u, _158, min((4u & 31u), (32u - _158))) << 6u) + (countbits((_165 >= 32u) ? 4294967295u : ((1u << (_165 & 31u)) - 1u)) + countbits((_145 >= 32u) ? 4294967295u : ((1u << (_145 & 31u)) - 1u)));
    uint _200 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 96u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _202 = (_200 >> 31u) != 0u;
    uint _206 = min((_202 ? 606783u : _200), 999999u);
    uint _224 = _202 ? (_200 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_200, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _225 = 20u + _224;
    uint _237 = (asuint(asfloat(heap_ByteAddressBuffer(_206).Load<uint>((min(((_225 < _224) ? 20u : _225), 2147483584u) >> 2u) * 4 + 0))) * 48u) + 36u;
    bool _239 = _179 == 0u;
    uint _240 = _143.x;
    uint _250 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 2848u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _252 = (_250 >> 31u) != 0u;
    uint _255 = min((_252 ? 606783u : _250), 999999u);
    uint _265 = _252 ? (_250 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_250, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _266 = _237 + _265;
    uint _284 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _286 = (_284 >> 31u) != 0u;
    uint _289 = min((_286 ? 606783u : _284), 999999u);
    uint _299 = _286 ? (_284 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_284, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _305 = asuint(asfloat(heap_ByteAddressBuffer(_289).Load<uint>((min(_299, 2147483584u) >> 2u) * 4 + 0)));
    uint _400;
    uint _401;
    uint _402;
    uint _403;
    if (_239)
    {
        _400 = _173;
        _401 = _173;
        _402 = 0u;
        _403 = 0u;
    }
    else
    {
        uint _312 = _173 << (_179 & 31u);
        uint _313 = 12u + _299;
        uint _322 = asuint(asfloat(heap_ByteAddressBuffer(_289).Load<uint>((min(((_313 < _299) ? 12u : _313), 2147483584u) >> 2u) * 4 + 0)));
        uint _323 = _322 & 127u;
        uint _326 = 7u & 31u;
        uint _329 = spvBitfieldUExtract(_322, _326, min((7u & 31u), (32u - _326)));
        uint _330 = _323 + 1u;
        uint _335 = _329 + 1u;
        precise float _337 = 1.0f / float(_330 & 255u);
        precise float _339 = 4294966784.0f * _337;
        uint _345 = WaveReadLaneFirst(uint(_339));
        uint64_t _355 = uint64_t(_182);
        uint _359 = uint((_355 * uint64_t(_345 + uint((uint64_t(_345) * uint64_t((~_323) * _345)) >> 32ull))) >> 32ull);
        uint _362 = _182 - (_359 * _330);
        bool _363 = _330 <= _362;
        uint _364 = _363 ? (1u + _359) : _359;
        uint _369 = (_330 <= (_363 ? (_362 - _330) : _362)) ? (1u + _364) : _364;
        precise float _372 = 1.0f / float(_335 & 255u);
        precise float _373 = 4294966784.0f * _372;
        uint _377 = WaveReadLaneFirst(uint(_373));
        uint _388 = uint((_355 * uint64_t(_377 + uint((uint64_t(_377) * uint64_t((~_329) * _377)) >> 32ull))) >> 32ull);
        uint _391 = _182 - (_388 * _335);
        bool _392 = _335 <= _391;
        uint _393 = _392 ? (1u + _388) : _388;
        _400 = _312;
        _401 = _312 + _369;
        _402 = _369;
        _403 = (_335 <= (_392 ? (_391 - _335) : _391)) ? (1u + _393) : _393;
    }
    uint _404 = _305 & 131071u;
    precise float _410 = 1.0f / float(_404);
    precise float _411 = 4294966784.0f * _410;
    uint _415 = WaveReadLaneFirst(uint(_411));
    uint _427 = uint((uint64_t(_401) * uint64_t(_415 + uint((uint64_t(_415) * uint64_t((-_404) * _415)) >> 32ull))) >> 32ull);
    uint _429 = _401 - (_427 * _404);
    bool _431 = _404 <= _429;
    uint _432 = _431 ? (1u + _427) : _427;
    uint _434 = _431 ? (_429 - _404) : _429;
    bool _436 = _404 <= _434;
    uint _437 = _436 ? (1u + _432) : _432;
    uint _483;
    if (((_178 & 134217728u) == 0u) || _239)
    {
        _483 = 0u;
    }
    else
    {
        uint _445 = (_178 << 2u) & 536870908u;
        uint _456 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 2752u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _458 = (_456 >> 31u) != 0u;
        uint _461 = min((_458 ? 606783u : _456), 999999u);
        uint _471 = _458 ? (_456 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_456, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _472 = _445 + _471;
        _483 = asuint(asfloat(heap_ByteAddressBuffer(_461).Load<uint>((min(((_472 < _471) ? _445 : _472), 2147483584u) >> 2u) * 4 + 0))) >> 15u;
    }
    uint _485 = 4u + _299;
    uint _494 = 12u + ((_436 ? (_434 - _404) : _434) << 4u);
    uint _495 = _494 + _299;
    uint _499 = min(((_495 < _299) ? _494 : _495), 2147483584u) >> 2u;
    float2 _508 = asfloat(heap_ByteAddressBuffer(_289).Load2(_499 * 4 + 0));
    uint _510 = asuint(_508.x);
    uint _512 = asuint(_508.y);
    uint _517 = ((_305 << 4u) & 2097136u) | 12u;
    uint _521 = 127u & _510;
    uint _523 = 7u & 31u;
    uint _526 = spvBitfieldUExtract(_510, _523, min((7u & 31u), (32u - _523)));
    uint _532 = ((_510 << 2u) & 65536u) | (65535u & _512);
    uint _533 = 1u + _521;
    uint _534 = 1u + _526;
    uint _552;
    uint _553;
    uint _554;
    uint _555;
    uint _556;
    uint _557;
    if (_239)
    {
        _552 = 0u;
        _553 = _534;
        _554 = _182;
        _555 = _521;
        _556 = _533;
        _557 = _182;
    }
    else
    {
        uint _543 = _400 + (1u << (_179 & 31u));
        uint _546 = ((_543 < _483) ? _543 : _483) - _400;
        uint _548 = _534 * _403;
        _552 = _533 * _403;
        _553 = _546 * _534;
        _554 = _182 - _548;
        _555 = _548;
        _556 = _546 * _533;
        _557 = _182 - (_533 * _402);
    }
    uint _558 = WaveReadLaneFirst(_556);
    uint _559 = WaveReadLaneFirst(_553);
    bool no_outputs = ((_558 == 0u) || (_559 == 0u)) || ((_558 > 128u) || (_559 > 128u));
    uint triangles_out = no_outputs ? 0u : _559;
    SetMeshOutputCounts(no_outputs ? 0u : _558, triangles_out);
    if (gl_LocalInvocationIndex < triangles_out)
    {
        gl_PrimitiveTriangleIndicesEXT[gl_LocalInvocationIndex] = uint3(0u, 0u, 0u);
    }
    uint _19335;
    uint _19336;
    uint _19337;
    uint _19338;
    uint _19339;
    uint _19340;
    uint _19341;
    uint _19342;
    uint _19343;
    uint _19344;
    uint _19345;
    uint _19346;
    uint _19347;
    uint _19348;
    uint _19349;
    uint _19350;
    uint _19351;
    uint _19352;
    uint _19353;
    uint _19354;
    uint _19355;
    uint _19356;
    uint _19357;
    uint _19358;
    uint _19359;
    uint _19360;
    uint _19361;
    uint _19362;
    uint _19363;
    uint _19364;
    uint _19365;
    uint _19366;
    uint _19367;
    uint _19368;
    if (_182 < _556)
    {
        uint _562 = (_557 << 1u) + ((_532 << 1u) + (_517 + (asuint(asfloat(heap_ByteAddressBuffer(_289).Load<uint>((min(((_485 < _299) ? 4u : _485), 2147483584u) >> 2u) * 4 + 0))) << 2u)));
        uint _568 = asuint(asfloat(root_t3.Load<uint>((min(0u, 2147483584u) >> 2u) * 4 + 0)));
        uint _574 = asuint(asfloat(root_t3.Load<uint>((min(4u, 2147483584u) >> 2u) * 4 + 0)));
        uint _581 = asuint(asfloat(root_t3.Load<uint>((min(8u, 2147483584u) >> 2u) * 4 + 0)));
        uint _587 = asuint(asfloat(root_t3.Load<uint>((min(12u, 2147483584u) >> 2u) * 4 + 0)));
        uint _588 = 2147483644u & _562;
        uint _591 = _588 + _299;
        uint _599 = asuint(asfloat(heap_ByteAddressBuffer(_289).Load<uint>((min(((_591 < _299) ? _588 : _591), 2147483584u) >> 2u) * 4 + 0)));
        uint _624 = asuint(asfloat(root_t3.Load<uint>((min(108u, 2147483584u) >> 2u) * 4 + 0)));
        float _648 = asfloat(root_t3.Load<uint>((min(124u, 2147483584u) >> 2u) * 4 + 0));
        uint _663 = (((1u == (1u & (_562 >> 1u))) ? (_599 >> 16u) : (65535u & _599)) << 8u) >> 8u;
        uint _667 = min(((((((_568 >> 3u) & 60u) << 8u) >> 8u) * _663) + ((_568 >> 7u) & 33554428u)), 2147483584u) >> 2u;
        float2 _674 = asfloat(root_t3.Load2(_667 * 4 + 0));
        uint _676 = asuint(_674.x);
        uint _678 = asuint(_674.y);
        uint _679 = _678 << 8u;
        uint _693 = asuint(mad(float(_678 >> 16u), asfloat(root_t3.Load<uint>((min(120u, 2147483584u) >> 2u) * 4 + 0)), asfloat(root_t3.Load<uint>((min(104u, 2147483584u) >> 2u) * 4 + 0))));
        uint _697 = asuint(mad(float(((_676 & 255u) | (((_679 >> 8u) & 255u) << 8u)) | (((_679 >> 16u) & 255u) << 16u)), asfloat(root_t3.Load<uint>((min(116u, 2147483584u) >> 2u) * 4 + 0)), asfloat(root_t3.Load<uint>((min(100u, 2147483584u) >> 2u) * 4 + 0))));
        uint _699 = asuint(mad(float(_676 >> 8u), asfloat(root_t3.Load<uint>((min(112u, 2147483584u) >> 2u) * 4 + 0)), asfloat(root_t3.Load<uint>((min(96u, 2147483584u) >> 2u) * 4 + 0))));
        uint _704;
        uint _705;
        uint _706;
        if (_624 == 0u)
        {
            _704 = _699;
            _705 = _693;
            _706 = _697;
        }
        else
        {
            bool _700 = _624 == 1u;
            _704 = _700 ? _699 : _693;
            _705 = _700 ? _697 : _699;
            _706 = _700 ? _693 : _697;
        }
        uint _712 = asuint(asfloat(root_t3.Load<uint>((min(24u, 2147483584u) >> 2u) * 4 + 0)));
        uint _718 = asuint(asfloat(root_t3.Load<uint>((min(32u, 2147483584u) >> 2u) * 4 + 0)));
        uint _736 = asuint(asfloat(root_t3.Load<uint>((min(((((((_712 >> 3u) & 60u) << 8u) >> 8u) * _663) + ((_712 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0)));
        precise float _739 = float(_736 & 255u) / 255.0f;
        precise float _744 = float((_736 >> 8u) & 255u) / 255.0f;
        precise float _748 = float((_736 >> 16u) & 255u) / 255.0f;
        precise float _752 = float((_736 >> 24u) & 255u) / 255.0f;
        uint _756 = (((((_718 >> 3u) & 60u) << 8u) >> 8u) * _663) + ((_718 >> 7u) & 33554428u);
        uint _795;
        uint _796;
        uint _797;
        uint _798;
        if ((_718 & 15u) != 5u)
        {
            uint _773 = min(_756, 2147483584u) >> 2u;
            float4 _786 = asfloat(root_t3.Load4(_773 * 4 + 0));
            _795 = asuint(_786.x);
            _796 = asuint(_786.y);
            _797 = asuint(_786.z);
            _798 = asuint(_786.w);
        }
        else
        {
            uint _764 = asuint(asfloat(root_t3.Load<uint>((min(_756, 2147483584u) >> 2u) * 4 + 0)));
            _795 = _764 & 255u;
            _796 = (_764 >> 8u) & 255u;
            _797 = (_764 >> 16u) & 255u;
            _798 = (_764 >> 24u) & 255u;
        }
        uint _812 = asuint(asfloat(root_t3.Load<uint>((min(((((((_581 >> 3u) & 60u) << 8u) >> 8u) * _663) + ((_581 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0)));
        bool _813 = int(0u) > int(_812);
        uint _954;
        uint _955;
        uint _956;
        uint _957;
        uint _958;
        uint _959;
        if (_813)
        {
            uint _818 = 10u & 31u;
            float _824 = mad(0.00195503421127796173095703125f, float(1023u & _812), -1.0f);
            float _827 = mad(0.00195503421127796173095703125f, float(spvBitfieldUExtract(_812, _818, min((10u & 31u), (32u - _818)))), -1.0f);
            precise float _829 = 1.0f - abs(_824);
            precise float _832 = _829 - abs(_827);
            precise float _833 = (-0.0f) - _832;
            uint _842 = asuint(clamp(((asuint(_833) & 2147483647u) == 0u) ? _833 : max(_833, _833), 0.0f, 1.0f));
            uint _843 = _842 ^ 2147483648u;
            precise float _848 = asfloat((0.0f <= _827) ? _843 : _842) + _827;
            uint _851 = 20u & 31u;
            precise float _856 = asfloat((0.0f <= _824) ? _843 : _842) + _824;
            precise float _857 = _848 * _848;
            float _860 = mad(float(spvBitfieldUExtract(_812, _851, min((10u & 31u), (32u - _851)))), 0.00614192150533199310302734375f, -3.1415927410125732421875f);
            precise float _864 = 0.15915493667125701904296875f * _860;
            float _868 = rsqrt(mad(_832, _832, mad(_856, _856, _857)));
            precise float _870 = _868 * _832;
            bool _871 = _868 == 0.0f;
            float _874 = (_871 || (_832 == 0.0f)) ? 0.0f : _870;
            precise float _876 = _848 * _868;
            float _879 = ((_848 == 0.0f) || _871) ? 0.0f : _876;
            precise float _881 = (-0.0f) - trunc(_864);
            float _882 = mad(_860, 0.15915493667125701904296875f, _881);
            precise float _883 = _856 * _868;
            float _886 = ((_856 == 0.0f) || _871) ? 0.0f : _883;
            precise float _890 = _882 - round(_882);
            float _892 = (_882 == 0.0f) ? _882 : _890;
            precise float _893 = _892 * 6.283185482025146484375f;
            float _896 = abs(_892);
            float _899 = (_896 == 0.5f) ? 0.0f : sin(_893);
            float _906 = (_896 == 0.25f) ? 0.0f : cos(_893);
            float _907 = asfloat((0.0f <= _874) ? 1065353216u : 3212836864u);
            precise float _909 = _907 * _886;
            bool _910 = _907 == 0.0f;
            bool _911 = _886 == 0.0f;
            float _913 = _909;
            precise float _914 = _879 * _899;
            bool _915 = _879 == 0.0f;
            bool _916 = _899 == 0.0f;
            precise float _919 = 1.0f / mad(_868, _832, _907);
            precise float _920 = (-0.0f) - (_914);
            precise float _923 = _879 * _919;
            bool _924 = _919 == 0.0f;
            float _926 = (_915 || _924) ? 0.0f : _923;
            precise float _927 = _919 * _886;
            precise float _930 = (-0.0f) - _907;
            float _931 = mad(_926, _879, _930);
            precise float _932 = _926 * _886;
            float _935 = ((_926 == 0.0f) || _911) ? 0.0f : _932;
            precise float _937 = _931 * _899;
            precise float _941 = _907 * _935;
            bool _942 = _935 == 0.0f;
            precise float _945 = _935 * _899;
            precise float _948 = (-0.0f) - (((_931 == 0.0f) || _916) ? 0.0f : _937);
            precise float _951 = (-0.0f) - ((_942 || _916) ? 0.0f : _945);
            _954 = asuint(_874);
            _955 = asuint(_879);
            _956 = asuint(_886);
            _957 = asuint(mad(_913, _906, _920));
            _958 = asuint(mad((_910 || _942) ? 0.0f : _941, _906, _948));
            _959 = asuint(mad(mad((_924 || _911) ? 0.0f : _927, _913, -1.0f), _906, _951));
        }
        else
        {
            _954 = 0u;
            _955 = 0u;
            _956 = 0u;
            _957 = 0u;
            _958 = 0u;
            _959 = 0u;
        }
        uint _1068;
        uint _1069;
        uint _1070;
        uint _1071;
        uint _1072;
        uint _1073;
        if (_813)
        {
            _1068 = _954;
            _1069 = _955;
            _1070 = _956;
            _1071 = _957;
            _1072 = _958;
            _1073 = _959;
        }
        else
        {
            uint _961 = 16u & 31u;
            uint _968 = 23u & 31u;
            float _978 = mad(0.007843137718737125396728515625f, float(_812 & 255u), -1.0f);
            float _982 = mad(0.007843137718737125396728515625f, float((_812 >> 8u) & 255u), -1.0f);
            float _983 = mad(0.015748031437397003173828125f, float(spvBitfieldUExtract(_812, _961, min((7u & 31u), (32u - _961))) & 255u), -1.0f);
            precise float _986 = 1.0f - abs(_978);
            float _987 = mad(0.015748031437397003173828125f, float(spvBitfieldUExtract(_812, _968, min((7u & 31u), (32u - _968))) & 255u), -1.0f);
            precise float _990 = 1.0f - abs(_983);
            precise float _992 = _986 - abs(_982);
            precise float _994 = _990 - abs(_987);
            precise float _995 = (-0.0f) - _992;
            uint _1002 = asuint(clamp(((asuint(_995) & 2147483647u) == 0u) ? _995 : max(_995, _995), 0.0f, 1.0f));
            precise float _1003 = (-0.0f) - _994;
            uint _1010 = asuint(clamp(((asuint(_1003) & 2147483647u) == 0u) ? _1003 : max(_1003, _1003), 0.0f, 1.0f));
            uint _1011 = _1002 ^ 2147483648u;
            precise float _1015 = asfloat((0.0f <= _982) ? _1011 : _1002) + _982;
            uint _1016 = _1010 ^ 2147483648u;
            precise float _1020 = asfloat((0.0f <= _987) ? _1016 : _1010) + _987;
            precise float _1024 = asfloat((0.0f <= _978) ? _1011 : _1002) + _978;
            precise float _1026 = _1015 * _1015;
            precise float _1028 = asfloat((0.0f <= _983) ? _1016 : _1010) + _983;
            precise float _1029 = _1020 * _1020;
            float _1034 = rsqrt(mad(_992, _992, mad(_1024, _1024, _1026)));
            float _1035 = rsqrt(mad(_994, _994, mad(_1028, _1028, _1029)));
            precise float _1036 = _1024 * _1034;
            bool _1038 = _1034 == 0.0f;
            precise float _1042 = _1015 * _1034;
            precise float _1047 = _1034 * _992;
            precise float _1052 = _1028 * _1035;
            bool _1054 = _1035 == 0.0f;
            precise float _1058 = _1020 * _1035;
            precise float _1063 = _1035 * _994;
            _1068 = asuint((_1038 || (_992 == 0.0f)) ? 0.0f : _1047);
            _1069 = asuint(((_1015 == 0.0f) || _1038) ? 0.0f : _1042);
            _1070 = asuint(((_1024 == 0.0f) || _1038) ? 0.0f : _1036);
            _1071 = asuint((_1054 || (_994 == 0.0f)) ? 0.0f : _1063);
            _1072 = asuint(((_1020 == 0.0f) || _1054) ? 0.0f : _1058);
            _1073 = asuint(((_1028 == 0.0f) || _1054) ? 0.0f : _1052);
        }
        uint _1085 = (((((_574 >> 3u) & 60u) << 8u) >> 8u) * _663) + ((_574 >> 7u) & 33554428u);
        uint _1127;
        uint _1128;
        uint _1129;
        if ((_574 & 15u) != 6u)
        {
            uint _1110 = min(_1085, 2147483584u) >> 2u;
            float3 _1120 = asfloat(root_t3.Load3(_1110 * 4 + 0));
            _1127 = asuint(_1120.x);
            _1128 = asuint(_1120.y);
            _1129 = asuint(_1120.z);
        }
        else
        {
            uint _1094 = asuint(asfloat(root_t3.Load<uint>((min(_1085, 2147483584u) >> 2u) * 4 + 0)));
            precise float _1097 = float(_1094 & 255u) / 255.0f;
            precise float _1102 = float((_1094 >> 8u) & 255u) / 255.0f;
            precise float _1107 = float((_1094 >> 16u) & 255u) / 255.0f;
            _1127 = asuint(_1097);
            _1128 = asuint(_1102);
            _1129 = asuint(_1107);
        }
        uint _1135 = asuint(asfloat(root_t3.Load<uint>((min(48u, 2147483584u) >> 2u) * 4 + 0)));
        precise float _1157 = float((asuint(asfloat(root_t3.Load<uint>((min(((((((_1135 >> 3u) & 60u) << 8u) >> 8u) * _663) + ((_1135 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0))) >> 24u) & 255u) / 255.0f;
        uint _1161 = (((((_587 >> 3u) & 60u) << 8u) >> 8u) * _663) + ((_587 >> 7u) & 33554428u);
        uint _1208;
        uint _1209;
        if ((_587 & 15u) != 2u)
        {
            uint _1182 = asuint(asfloat(root_t3.Load<uint>((min(_1161, 2147483584u) >> 2u) * 4 + 0)));
            precise float _1187 = float(int(uint(int((_1182 & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _1189 = max(_1187, -1.0f);
            precise float _1195 = float(int(uint(int(((_1182 >> 16u) & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _1196 = max(_1195, -1.0f);
            precise float _1197 = _648 * _1189;
            bool _1198 = _648 == 0.0f;
            precise float _1203 = _648 * _1196;
            _1208 = asuint(_1197);
            _1209 = asuint(_1203);
        }
        else
        {
            uint _1165 = min(_1161, 2147483584u) >> 2u;
            float2 _1172 = asfloat(root_t3.Load2(_1165 * 4 + 0));
            _1208 = asuint(_1172.x);
            _1209 = asuint(_1172.y);
        }
        uint _1210 = 4095u & _795;
        bool _1214 = (0.0f < _744) || (0.0f > _744);
        uint _1224 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 384u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1226 = (_1224 >> 31u) != 0u;
        uint _1229 = _1226 ? (_1224 << 4u) : 0u;
        uint _1230 = min((_1226 ? 606783u : _1224), 999999u);
        uint _1235 = min((_1229 + 208u), 2147483584u) >> 2u;
        float4 _1248 = asfloat(heap_ByteAddressBuffer(_1230).Load4(_1235 * 4 + 0));
        float _1249 = _1248.x;
        float _1250 = _1248.y;
        float _1251 = _1248.z;
        uint _1253 = asuint(_1248.w);
        uint _1254 = _437 * 4u;
        uint _1264 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 288u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1266 = (_1264 >> 31u) != 0u;
        uint _1277 = _1266 ? (_1264 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1264, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1278 = _1254 + _1277;
        uint _1281 = min((_1266 ? 606783u : _1264), 999999u);
        uint _1288 = asuint(asfloat(heap_ByteAddressBuffer(_1281).Load<uint>((min(((_1278 < _1277) ? _1254 : _1278), 2147483584u) >> 2u) * 4 + 0)));
        uint _1297 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 32u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1299 = (_1297 >> 31u) != 0u;
        uint _1302 = min((_1299 ? 606783u : _1297), 999999u);
        uint _1312 = _1299 ? (_1297 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1297, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1313 = 48u + _1312;
        uint _1322 = 52u + _1312;
        uint _1333 = 0u & 31u;
        uint _1338 = 16u & 31u;
        float _1342 = float(int(spvBitfieldSExtract(_1253, _1333, min((16u & 31u), (32u - _1333)))));
        float _1343 = float(int(spvBitfieldSExtract(_1253, _1338, min((16u & 31u), (32u - _1338)))));
        uint _1344 = 65535u & _1288;
        float _1347 = float((_1288 >> 16u) & 255u);
        uint _1348 = _1344 * 4u;
        uint _1358 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 256u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1360 = (_1358 >> 31u) != 0u;
        uint _1371 = _1360 ? (_1358 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1358, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1372 = _1348 + _1371;
        uint _1375 = min((_1360 ? 606783u : _1358), 999999u);
        uint _1382 = asuint(asfloat(heap_ByteAddressBuffer(_1375).Load<uint>((min(((_1372 < _1371) ? _1348 : _1372), 2147483584u) >> 2u) * 4 + 0)));
        uint _1383 = _1344 * 64u;
        uint _1385 = _1383 + 16u;
        uint _1395 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 160u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1397 = (_1395 >> 31u) != 0u;
        uint _1408 = _1397 ? (_1395 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1395, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1409 = _1385 + _1408;
        uint _1412 = min((_1397 ? 606783u : _1395), 999999u);
        uint _1415 = min(((_1409 < _1408) ? _1385 : _1409), 2147483584u) >> 2u;
        float4 _1428 = asfloat(heap_ByteAddressBuffer(_1412).Load4(_1415 * 4 + 0));
        float _1429 = _1428.x;
        float _1430 = _1428.y;
        float _1431 = _1428.z;
        float _1432 = _1428.w;
        uint _1433 = _1383 + _1408;
        uint _1437 = min(((_1433 < _1408) ? _1383 : _1433), 2147483584u) >> 2u;
        float4 _1450 = asfloat(heap_ByteAddressBuffer(_1412).Load4(_1437 * 4 + 0));
        float _1451 = _1450.x;
        float _1452 = _1450.y;
        float _1453 = _1450.z;
        float _1454 = _1450.w;
        uint _1463 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 64u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1465 = (_1463 >> 31u) != 0u;
        uint _1476 = _1465 ? (_1463 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1463, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1477 = _1383 + _1476;
        uint _1480 = min((_1465 ? 606783u : _1463), 999999u);
        uint _1483 = min(((_1477 < _1476) ? _1383 : _1477), 2147483584u) >> 2u;
        float4 _1496 = asfloat(heap_ByteAddressBuffer(_1480).Load4(_1483 * 4 + 0));
        float _1497 = _1496.x;
        float _1498 = _1496.y;
        float _1499 = _1496.z;
        float _1500 = _1496.w;
        uint _1501 = _1385 + _1476;
        uint _1505 = min(((_1501 < _1476) ? _1385 : _1501), 2147483584u) >> 2u;
        float4 _1518 = asfloat(heap_ByteAddressBuffer(_1480).Load4(_1505 * 4 + 0));
        float _1519 = _1518.x;
        float _1520 = _1518.y;
        float _1521 = _1518.z;
        float _1522 = _1518.w;
        uint _1523 = _1383 + 32u;
        uint _1524 = _1523 + _1408;
        uint _1528 = min(((_1524 < _1408) ? _1523 : _1524), 2147483584u) >> 2u;
        float4 _1541 = asfloat(heap_ByteAddressBuffer(_1412).Load4(_1528 * 4 + 0));
        float _1542 = _1541.x;
        float _1543 = _1541.y;
        float _1544 = _1541.z;
        float _1545 = _1541.w;
        uint _1546 = _1523 + _1476;
        uint _1550 = min(((_1546 < _1476) ? _1523 : _1546), 2147483584u) >> 2u;
        float4 _1563 = asfloat(heap_ByteAddressBuffer(_1480).Load4(_1550 * 4 + 0));
        float _1564 = _1563.x;
        float _1565 = _1563.y;
        float _1566 = _1563.z;
        uint _1568 = _1383 + 52u;
        uint _1569 = _1568 + _1408;
        uint _1577 = asuint(asfloat(heap_ByteAddressBuffer(_1412).Load<uint>((min(((_1569 < _1408) ? _1568 : _1569), 2147483584u) >> 2u) * 4 + 0)));
        uint _1578 = _1383 + 60u;
        uint _1579 = _1578 + _1408;
        uint _1587 = asuint(asfloat(heap_ByteAddressBuffer(_1412).Load<uint>((min(((_1579 < _1408) ? _1578 : _1579), 2147483584u) >> 2u) * 4 + 0)));
        precise float _1588 = 0.0039215688593685626983642578125f * _1347;
        precise float _1594 = 0.03125f * _1432;
        precise float _1598 = _1454 - _1249;
        precise float _1599 = 0.03125f * _1500;
        precise float _1602 = 0.03125f * _1522;
        uint _1605 = (4294967295u == _1382) ? asuint(asfloat(heap_ByteAddressBuffer(_1302).Load<uint>((min(((_1313 < _1312) ? 48u : _1313), 2147483584u) >> 2u) * 4 + 0))) : _1382;
        precise float _1606 = 0.03125f * _1454;
        precise float _1609 = _1500 - _1249;
        float _1610 = trunc(_1599);
        float _1611 = trunc(_1602);
        precise float _1613 = _1522 - _1250;
        uint _1615 = 24u & 31u;
        float _1620 = trunc(_1606);
        uint _1621 = (_1605 + _1210) * 48u;
        uint _1630 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 160u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1632 = (_1630 >> 31u) != 0u;
        uint _1643 = _1632 ? (_1630 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_1630, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _1644 = _1621 + _1643;
        uint _1647 = min((_1632 ? 606783u : _1630), 999999u);
        uint _1650 = min(((_1644 < _1643) ? _1621 : _1644), 2147483584u) >> 2u;
        float4 _1663 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_1650 * 4 + 0));
        float _1664 = _1663.x;
        float _1665 = _1663.y;
        float _1666 = _1663.z;
        float _1667 = _1663.w;
        uint _1668 = _1621 + 16u;
        uint _1669 = _1668 + _1643;
        uint _1673 = min(((_1669 < _1643) ? _1668 : _1669), 2147483584u) >> 2u;
        float4 _1686 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_1673 * 4 + 0));
        float _1687 = _1686.x;
        float _1688 = _1686.y;
        float _1689 = _1686.z;
        float _1690 = _1686.w;
        uint _1691 = _1621 + 32u;
        uint _1692 = _1691 + _1643;
        uint _1696 = min(((_1692 < _1643) ? _1691 : _1692), 2147483584u) >> 2u;
        float4 _1709 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_1696 * 4 + 0));
        float _1710 = _1709.x;
        float _1711 = _1709.y;
        float _1712 = _1709.z;
        float _1713 = _1709.w;
        float _1714 = trunc(_1594);
        precise float _1715 = _1432 - _1250;
        precise float _1724 = _1610 - _1342;
        float _1728 = float(spvBitfieldUExtract(_1577, _1615, min((7u & 31u), (32u - _1615))) & 255u);
        precise float _1729 = _1611 - _1343;
        precise float _1732 = _1620 - _1342;
        precise float _1734 = _1714 - _1343;
        float _1738 = float((_1587 >> 24u) & 255u);
        float _1741 = float((_1587 >> 16u) & 255u);
        precise float _1742 = 0.0039215688593685626983642578125f * float(_1577 & 255u);
        precise float _1744 = 0.0078740157186985015869140625f * _1728;
        precise float _1750 = 0.0039215688593685626983642578125f * float((_1577 >> 16u) & 255u);
        precise float _1752 = 0.0039215688593685626983642578125f * float((_1577 >> 8u) & 255u);
        precise float _1754 = 0.0039215688593685626983642578125f * _1741;
        float _1756 = _1754;
        precise float _1757 = 0.0039215688593685626983642578125f * _1738;
        precise float _1761 = _1545 - _1251;
        precise float _1762 = _1563.w - _1251;
        float _1763 = mad(32.0f, _1732, mad(-32.0f, _1620, _1598));
        float _1765 = mad(32.0f, _1734, mad(-32.0f, _1714, _1715));
        float _1766 = mad(32.0f, _1724, mad(-32.0f, _1610, _1609));
        float _1767 = mad(32.0f, _1729, mad(-32.0f, _1611, _1613));
        precise float _1769 = _1664 * _739;
        bool _1771 = _739 == 0.0f;
        float _1773 = _1769;
        precise float _1775 = _1666 * _739;
        float _1778 = _1775;
        precise float _1780 = _1667 * _739;
        float _1783 = _1780;
        precise float _1785 = _1665 * _739;
        float _1788 = _1785;
        precise float _1790 = _1687 * _739;
        float _1793 = _1790;
        precise float _1795 = _1688 * _739;
        float _1798 = _1795;
        precise float _1800 = _1689 * _739;
        float _1803 = _1800;
        precise float _1805 = _1690 * _739;
        float _1808 = _1805;
        precise float _1810 = _1710 * _739;
        float _1813 = _1810;
        precise float _1815 = _1711 * _739;
        float _1818 = _1815;
        precise float _1820 = _1712 * _739;
        float _1823 = _1820;
        precise float _1825 = _1713 * _739;
        float _1828 = _1825;
        uint _2121;
        uint _2122;
        uint _2123;
        uint _2124;
        uint _2125;
        uint _2126;
        uint _2127;
        uint _2128;
        uint _2129;
        uint _2130;
        uint _2131;
        uint _2132;
        if (_1214)
        {
            uint _1832 = (_1605 + (4095u & _796)) * 48u;
            uint _1833 = _1832 + _1643;
            uint _1837 = min(((_1833 < _1643) ? _1832 : _1833), 2147483584u) >> 2u;
            float4 _1850 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_1837 * 4 + 0));
            uint _1855 = _1832 + 16u;
            uint _1856 = _1855 + _1643;
            uint _1860 = min(((_1856 < _1643) ? _1855 : _1856), 2147483584u) >> 2u;
            float4 _1873 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_1860 * 4 + 0));
            uint _1878 = _1832 + 32u;
            uint _1879 = _1878 + _1643;
            uint _1883 = min(((_1879 < _1643) ? _1878 : _1879), 2147483584u) >> 2u;
            float4 _1896 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_1883 * 4 + 0));
            float _1901 = mad(_1850.x, _744, _1773);
            float _1903 = mad(_1850.y, _744, _1788);
            float _1905 = mad(_1850.z, _744, _1778);
            float _1907 = mad(_1850.w, _744, _1783);
            float _1909 = mad(_1873.x, _744, _1793);
            float _1911 = mad(_1873.y, _744, _1798);
            float _1913 = mad(_1873.z, _744, _1803);
            float _1915 = mad(_1873.w, _744, _1808);
            float _1917 = mad(_1896.x, _744, _1813);
            float _1919 = mad(_1896.y, _744, _1818);
            float _1921 = mad(_1896.z, _744, _1823);
            float _1923 = mad(_1896.w, _744, _1828);
            uint _20451;
            uint _20453;
            uint _20455;
            uint _20457;
            uint _20459;
            uint _20461;
            uint _20463;
            uint _20465;
            uint _20467;
            uint _20469;
            uint _20471;
            uint _20473;
            if ((0.0f < _748) || (0.0f > _748))
            {
                uint _1930 = (_1605 + (4095u & _797)) * 48u;
                uint _1931 = _1930 + _1643;
                uint _1935 = min(((_1931 < _1643) ? _1930 : _1931), 2147483584u) >> 2u;
                float4 _1948 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_1935 * 4 + 0));
                uint _1953 = _1930 + 16u;
                uint _1954 = _1953 + _1643;
                uint _1958 = min(((_1954 < _1643) ? _1953 : _1954), 2147483584u) >> 2u;
                float4 _1971 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_1958 * 4 + 0));
                uint _1976 = _1930 + 32u;
                uint _1977 = _1976 + _1643;
                uint _1981 = min(((_1977 < _1643) ? _1976 : _1977), 2147483584u) >> 2u;
                float4 _1994 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_1981 * 4 + 0));
                float _1999 = mad(_1948.x, _748, _1901);
                float _2001 = mad(_1948.y, _748, _1903);
                float _2003 = mad(_1948.z, _748, _1905);
                float _2005 = mad(_1948.w, _748, _1907);
                float _2007 = mad(_1971.x, _748, _1909);
                float _2009 = mad(_1971.y, _748, _1911);
                float _2011 = mad(_1971.z, _748, _1913);
                float _2013 = mad(_1971.w, _748, _1915);
                float _2015 = mad(_1994.x, _748, _1917);
                float _2017 = mad(_1994.y, _748, _1919);
                float _2019 = mad(_1994.z, _748, _1921);
                float _2021 = mad(_1994.w, _748, _1923);
                uint _20450;
                uint _20452;
                uint _20454;
                uint _20456;
                uint _20458;
                uint _20460;
                uint _20462;
                uint _20464;
                uint _20466;
                uint _20468;
                uint _20470;
                uint _20472;
                if ((0.0f < _752) || (0.0f > _752))
                {
                    uint _2028 = (_1605 + (4095u & _798)) * 48u;
                    uint _2029 = _2028 + _1643;
                    uint _2033 = min(((_2029 < _1643) ? _2028 : _2029), 2147483584u) >> 2u;
                    float4 _2046 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2033 * 4 + 0));
                    uint _2051 = _2028 + 16u;
                    uint _2052 = _2051 + _1643;
                    uint _2056 = min(((_2052 < _1643) ? _2051 : _2052), 2147483584u) >> 2u;
                    float4 _2069 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2056 * 4 + 0));
                    uint _2074 = _2028 + 32u;
                    uint _2075 = _2074 + _1643;
                    uint _2079 = min(((_2075 < _1643) ? _2074 : _2075), 2147483584u) >> 2u;
                    float4 _2092 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2079 * 4 + 0));
                    _20450 = asuint(mad(_2046.w, _752, _2005));
                    _20452 = asuint(mad(_2069.w, _752, _2013));
                    _20454 = asuint(mad(_2046.z, _752, _2003));
                    _20456 = asuint(mad(_2092.w, _752, _2021));
                    _20458 = asuint(mad(_2069.z, _752, _2011));
                    _20460 = asuint(mad(_2046.y, _752, _2001));
                    _20462 = asuint(mad(_2092.z, _752, _2019));
                    _20464 = asuint(mad(_2069.y, _752, _2009));
                    _20466 = asuint(mad(_2092.y, _752, _2017));
                    _20468 = asuint(mad(_2069.x, _752, _2007));
                    _20470 = asuint(mad(_2092.x, _752, _2015));
                    _20472 = asuint(mad(_2046.x, _752, _1999));
                }
                else
                {
                    _20450 = asuint(_2005);
                    _20452 = asuint(_2013);
                    _20454 = asuint(_2003);
                    _20456 = asuint(_2021);
                    _20458 = asuint(_2011);
                    _20460 = asuint(_2001);
                    _20462 = asuint(_2019);
                    _20464 = asuint(_2009);
                    _20466 = asuint(_2017);
                    _20468 = asuint(_2007);
                    _20470 = asuint(_2015);
                    _20472 = asuint(_1999);
                }
                _20451 = _20450;
                _20453 = _20452;
                _20455 = _20454;
                _20457 = _20456;
                _20459 = _20458;
                _20461 = _20460;
                _20463 = _20462;
                _20465 = _20464;
                _20467 = _20466;
                _20469 = _20468;
                _20471 = _20470;
                _20473 = _20472;
            }
            else
            {
                _20451 = asuint(_1907);
                _20453 = asuint(_1915);
                _20455 = asuint(_1905);
                _20457 = asuint(_1923);
                _20459 = asuint(_1913);
                _20461 = asuint(_1903);
                _20463 = asuint(_1921);
                _20465 = asuint(_1911);
                _20467 = asuint(_1919);
                _20469 = asuint(_1909);
                _20471 = asuint(_1917);
                _20473 = asuint(_1901);
            }
            _2121 = _20451;
            _2122 = _20453;
            _2123 = _20455;
            _2124 = _20457;
            _2125 = _20459;
            _2126 = _20461;
            _2127 = _20463;
            _2128 = _20465;
            _2129 = _20467;
            _2130 = _20469;
            _2131 = _20471;
            _2132 = _20473;
        }
        else
        {
            _2121 = asuint(_1783);
            _2122 = asuint(_1808);
            _2123 = asuint(_1778);
            _2124 = asuint(_1828);
            _2125 = asuint(_1803);
            _2126 = asuint(_1788);
            _2127 = asuint(_1823);
            _2128 = asuint(_1798);
            _2129 = asuint(_1818);
            _2130 = asuint(_1793);
            _2131 = asuint(_1813);
            _2132 = asuint(_1773);
        }
        float _2133 = asfloat(_2130);
        float _2134 = asfloat(_1073);
        precise float _2135 = _2133 * _2134;
        bool _2136 = _2133 == 0.0f;
        bool _2137 = _2134 == 0.0f;
        float _2140 = asfloat(_2132);
        float _2141 = asfloat(_705);
        precise float _2142 = _2140 * _2141;
        bool _2143 = _2140 == 0.0f;
        bool _2144 = _2141 == 0.0f;
        float _2147 = asfloat(_1070);
        precise float _2148 = _2140 * _2147;
        bool _2149 = _2147 == 0.0f;
        precise float _2152 = _2140 * _2134;
        float _2155 = asfloat(_2131);
        precise float _2156 = _2155 * _2147;
        bool _2157 = _2155 == 0.0f;
        float _2160 = asfloat(_2128);
        float _2161 = asfloat(_1072);
        precise float _2163 = _2155 * _2134;
        float _2166 = asfloat(_2126);
        float _2167 = asfloat(_1069);
        float _2170 = asfloat(_2129);
        float _2172 = asfloat(_2125);
        float _2173 = asfloat(_1071);
        float _2174 = mad(_2172, _2173, mad(_2160, _2161, (_2136 || _2137) ? 0.0f : _2135));
        float _2176 = asfloat(_2123);
        float _2177 = asfloat(_1068);
        float _2178 = mad(_2176, _2177, mad(_2166, _2167, _2148));
        float _2179 = mad(_2176, _2173, mad(_2166, _2161, (_2143 || _2137) ? 0.0f : _2152));
        float _2180 = asfloat(_2127);
        float _2181 = mad(_2180, _2177, mad(_2170, _2167, _2156));
        float _2182 = asfloat(_706);
        float _2184 = mad(_2180, _2173, mad(_2170, _2161, (_2157 || _2137) ? 0.0f : _2163));
        precise float _2185 = _2155 * _2141;
        uint _2196 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 128u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _2198 = (_2196 >> 31u) != 0u;
        uint _2209 = _2198 ? (_2196 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_2196, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _2210 = _1348 + _2209;
        uint _2213 = min((_2198 ? 606783u : _2196), 999999u);
        uint _2220 = asuint(asfloat(heap_ByteAddressBuffer(_2213).Load<uint>((min(((_2210 < _2209) ? _1348 : _2210), 2147483584u) >> 2u) * 4 + 0)));
        float _2221 = asfloat(_704);
        precise float _2225 = mad(_2176, _2221, mad(_2166, _2182, _2142)) + asfloat(_2121);
        precise float _2228 = mad(_2180, _2221, mad(_2170, _2182, _2185)) + asfloat(_2124);
        uint _2230 = (4294967295u == _2220) ? asuint(asfloat(heap_ByteAddressBuffer(_1302).Load<uint>((min(((_1322 < _1312) ? 52u : _1322), 2147483584u) >> 2u) * 4 + 0))) : _2220;
        uint _2232 = (_2230 + _1210) * 48u;
        uint _2233 = _2232 + _1643;
        uint _2237 = min(((_2233 < _1643) ? _2232 : _2233), 2147483584u) >> 2u;
        float4 _2250 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2237 * 4 + 0));
        float _2251 = _2250.x;
        float _2252 = _2250.y;
        float _2253 = _2250.z;
        float _2254 = _2250.w;
        uint _2255 = _2232 + 16u;
        uint _2256 = _2255 + _1643;
        uint _2260 = min(((_2256 < _1643) ? _2255 : _2256), 2147483584u) >> 2u;
        float4 _2273 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2260 * 4 + 0));
        float _2274 = _2273.x;
        float _2275 = _2273.y;
        float _2276 = _2273.z;
        float _2277 = _2273.w;
        uint _2278 = _2232 + 32u;
        uint _2279 = _2278 + _1643;
        uint _2283 = min(((_2279 < _1643) ? _2278 : _2279), 2147483584u) >> 2u;
        float4 _2296 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2283 * 4 + 0));
        float _2297 = _2296.x;
        float _2298 = _2296.y;
        float _2299 = _2296.z;
        float _2300 = _2296.w;
        precise float _2301 = _2133 * _2147;
        precise float _2304 = _2174 * _2174;
        float _2307 = mad(_2172, _2177, mad(_2160, _2167, _2301));
        precise float _2308 = _2133 * _2141;
        precise float _2312 = _2307 * _2307;
        float _2316 = rsqrt(mad(_2184, _2184, mad(_2179, _2179, _2304)));
        precise float _2319 = mad(_2172, _2221, mad(_2160, _2182, _2308)) + asfloat(_2122);
        float _2320 = rsqrt(mad(_2181, _2181, mad(_2178, _2178, _2312)));
        precise float _2321 = _2316 * _2179;
        bool _2322 = _2316 == 0.0f;
        float _2325 = (_2322 || (_2179 == 0.0f)) ? 0.0f : _2321;
        precise float _2326 = _2316 * _2174;
        float _2329 = (_2322 || (_2174 == 0.0f)) ? 0.0f : _2326;
        precise float _2330 = _2320 * _2307;
        bool _2331 = _2320 == 0.0f;
        float _2334 = (_2331 || (_2307 == 0.0f)) ? 0.0f : _2330;
        precise float _2335 = _2320 * _2178;
        float _2338 = (_2331 || (_2178 == 0.0f)) ? 0.0f : _2335;
        precise float _2339 = _2320 * _2181;
        float _2342 = (_2331 || (_2181 == 0.0f)) ? 0.0f : _2339;
        precise float _2343 = _2316 * _2184;
        float _2346 = (_2322 || (_2184 == 0.0f)) ? 0.0f : _2343;
        precise float _2347 = _2251 * _739;
        float _2350 = _2347;
        precise float _2352 = _2252 * _739;
        float _2355 = _2352;
        precise float _2357 = _2253 * _739;
        float _2360 = _2357;
        precise float _2362 = _2254 * _739;
        float _2365 = _2362;
        precise float _2367 = _2274 * _739;
        float _2370 = _2367;
        precise float _2372 = _2275 * _739;
        float _2375 = _2372;
        precise float _2377 = _2276 * _739;
        float _2380 = _2377;
        precise float _2382 = _2277 * _739;
        float _2385 = _2382;
        precise float _2387 = _2297 * _739;
        float _2390 = _2387;
        precise float _2392 = _2298 * _739;
        float _2395 = _2392;
        precise float _2397 = _2299 * _739;
        float _2400 = _2397;
        precise float _2402 = _2300 * _739;
        float _2405 = _2402;
        uint _2698;
        uint _2699;
        uint _2700;
        uint _2701;
        uint _2702;
        uint _2703;
        uint _2704;
        uint _2705;
        uint _2706;
        uint _2707;
        uint _2708;
        uint _2709;
        if (_1214)
        {
            uint _2409 = (_2230 + (4095u & _796)) * 48u;
            uint _2410 = _2409 + _1643;
            uint _2414 = min(((_2410 < _1643) ? _2409 : _2410), 2147483584u) >> 2u;
            float4 _2427 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2414 * 4 + 0));
            uint _2432 = _2409 + 16u;
            uint _2433 = _2432 + _1643;
            uint _2437 = min(((_2433 < _1643) ? _2432 : _2433), 2147483584u) >> 2u;
            float4 _2450 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2437 * 4 + 0));
            uint _2455 = _2409 + 32u;
            uint _2456 = _2455 + _1643;
            uint _2460 = min(((_2456 < _1643) ? _2455 : _2456), 2147483584u) >> 2u;
            float4 _2473 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2460 * 4 + 0));
            float _2478 = mad(_2427.x, _744, _2350);
            float _2480 = mad(_2427.y, _744, _2355);
            float _2482 = mad(_2427.z, _744, _2360);
            float _2484 = mad(_2427.w, _744, _2365);
            float _2486 = mad(_2450.x, _744, _2370);
            float _2488 = mad(_2450.y, _744, _2375);
            float _2490 = mad(_2450.z, _744, _2380);
            float _2492 = mad(_2450.w, _744, _2385);
            float _2494 = mad(_2473.x, _744, _2390);
            float _2496 = mad(_2473.y, _744, _2395);
            float _2498 = mad(_2473.z, _744, _2400);
            float _2500 = mad(_2473.w, _744, _2405);
            uint _20427;
            uint _20429;
            uint _20431;
            uint _20433;
            uint _20435;
            uint _20437;
            uint _20439;
            uint _20441;
            uint _20443;
            uint _20445;
            uint _20447;
            uint _20449;
            if ((0.0f < _748) || (0.0f > _748))
            {
                uint _2507 = (_2230 + (4095u & _797)) * 48u;
                uint _2508 = _2507 + _1643;
                uint _2512 = min(((_2508 < _1643) ? _2507 : _2508), 2147483584u) >> 2u;
                float4 _2525 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2512 * 4 + 0));
                uint _2530 = _2507 + 16u;
                uint _2531 = _2530 + _1643;
                uint _2535 = min(((_2531 < _1643) ? _2530 : _2531), 2147483584u) >> 2u;
                float4 _2548 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2535 * 4 + 0));
                uint _2553 = _2507 + 32u;
                uint _2554 = _2553 + _1643;
                uint _2558 = min(((_2554 < _1643) ? _2553 : _2554), 2147483584u) >> 2u;
                float4 _2571 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2558 * 4 + 0));
                float _2576 = mad(_2525.x, _748, _2478);
                float _2578 = mad(_2525.y, _748, _2480);
                float _2580 = mad(_2525.z, _748, _2482);
                float _2582 = mad(_2525.w, _748, _2484);
                float _2584 = mad(_2548.x, _748, _2486);
                float _2586 = mad(_2548.y, _748, _2488);
                float _2588 = mad(_2548.z, _748, _2490);
                float _2590 = mad(_2548.w, _748, _2492);
                float _2592 = mad(_2571.x, _748, _2494);
                float _2594 = mad(_2571.y, _748, _2496);
                float _2596 = mad(_2571.z, _748, _2498);
                float _2598 = mad(_2571.w, _748, _2500);
                uint _20426;
                uint _20428;
                uint _20430;
                uint _20432;
                uint _20434;
                uint _20436;
                uint _20438;
                uint _20440;
                uint _20442;
                uint _20444;
                uint _20446;
                uint _20448;
                if ((0.0f < _752) || (0.0f > _752))
                {
                    uint _2605 = (_2230 + (4095u & _798)) * 48u;
                    uint _2606 = _2605 + _1643;
                    uint _2610 = min(((_2606 < _1643) ? _2605 : _2606), 2147483584u) >> 2u;
                    float4 _2623 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2610 * 4 + 0));
                    uint _2628 = _2605 + 16u;
                    uint _2629 = _2628 + _1643;
                    uint _2633 = min(((_2629 < _1643) ? _2628 : _2629), 2147483584u) >> 2u;
                    float4 _2646 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2633 * 4 + 0));
                    uint _2651 = _2605 + 32u;
                    uint _2652 = _2651 + _1643;
                    uint _2656 = min(((_2652 < _1643) ? _2651 : _2652), 2147483584u) >> 2u;
                    float4 _2669 = asfloat(heap_ByteAddressBuffer(_1647).Load4(_2656 * 4 + 0));
                    _20426 = asuint(mad(_2669.w, _752, _2598));
                    _20428 = asuint(mad(_2623.w, _752, _2582));
                    _20430 = asuint(mad(_2646.w, _752, _2590));
                    _20432 = asuint(mad(_2623.z, _752, _2580));
                    _20434 = asuint(mad(_2623.y, _752, _2578));
                    _20436 = asuint(mad(_2646.z, _752, _2588));
                    _20438 = asuint(mad(_2646.y, _752, _2586));
                    _20440 = asuint(mad(_2623.x, _752, _2576));
                    _20442 = asuint(mad(_2669.z, _752, _2596));
                    _20444 = asuint(mad(_2646.x, _752, _2584));
                    _20446 = asuint(mad(_2669.y, _752, _2594));
                    _20448 = asuint(mad(_2669.x, _752, _2592));
                }
                else
                {
                    _20426 = asuint(_2598);
                    _20428 = asuint(_2582);
                    _20430 = asuint(_2590);
                    _20432 = asuint(_2580);
                    _20434 = asuint(_2578);
                    _20436 = asuint(_2588);
                    _20438 = asuint(_2586);
                    _20440 = asuint(_2576);
                    _20442 = asuint(_2596);
                    _20444 = asuint(_2584);
                    _20446 = asuint(_2594);
                    _20448 = asuint(_2592);
                }
                _20427 = _20426;
                _20429 = _20428;
                _20431 = _20430;
                _20433 = _20432;
                _20435 = _20434;
                _20437 = _20436;
                _20439 = _20438;
                _20441 = _20440;
                _20443 = _20442;
                _20445 = _20444;
                _20447 = _20446;
                _20449 = _20448;
            }
            else
            {
                _20427 = asuint(_2500);
                _20429 = asuint(_2484);
                _20431 = asuint(_2492);
                _20433 = asuint(_2482);
                _20435 = asuint(_2480);
                _20437 = asuint(_2490);
                _20439 = asuint(_2488);
                _20441 = asuint(_2478);
                _20443 = asuint(_2498);
                _20445 = asuint(_2486);
                _20447 = asuint(_2496);
                _20449 = asuint(_2494);
            }
            _2698 = _20427;
            _2699 = _20429;
            _2700 = _20431;
            _2701 = _20433;
            _2702 = _20435;
            _2703 = _20437;
            _2704 = _20439;
            _2705 = _20441;
            _2706 = _20443;
            _2707 = _20445;
            _2708 = _20447;
            _2709 = _20449;
        }
        else
        {
            _2698 = asuint(_2405);
            _2699 = asuint(_2365);
            _2700 = asuint(_2385);
            _2701 = asuint(_2360);
            _2702 = asuint(_2355);
            _2703 = asuint(_2380);
            _2704 = asuint(_2375);
            _2705 = asuint(_2350);
            _2706 = asuint(_2400);
            _2707 = asuint(_2370);
            _2708 = asuint(_2395);
            _2709 = asuint(_2390);
        }
        uint _2710 = 36u + _224;
        uint _2718 = asuint(asfloat(heap_ByteAddressBuffer(_206).Load<uint>((min(((_2710 < _224) ? 36u : _2710), 2147483584u) >> 2u) * 4 + 0)));
        float _2719 = asfloat(_2705);
        precise float _2720 = _2719 * _2141;
        float _2724 = asfloat(_2707);
        precise float _2725 = _2724 * _2141;
        float _2729 = asfloat(_2709);
        precise float _2730 = _2729 * _2141;
        precise float _2749 = mad(asfloat(_2701), _2221, mad(asfloat(_2702), _2182, _2720)) + asfloat(_2699);
        precise float _2751 = mad(asfloat(_2703), _2221, mad(asfloat(_2704), _2182, _2725)) + asfloat(_2700);
        precise float _2753 = mad(asfloat(_2706), _2221, mad(asfloat(_2708), _2182, _2730)) + asfloat(_2698);
        uint _2754 = uint(mad(255.0f, asfloat(_1127), 0.5f));
        uint _2807;
        if (_2718 == 0u)
        {
            uint _2756 = 40u + _224;
            uint _2766 = 44u + _224;
            uint _20425;
            if ((1u & asuint(asfloat(heap_ByteAddressBuffer(_206).Load<uint>((min(((_2756 < _224) ? 40u : _2756), 2147483584u) >> 2u) * 4 + 0)))) == 1u)
            {
                _20425 = asuint(asfloat(heap_ByteAddressBuffer(_206).Load<uint>((min(((_2766 < _224) ? 44u : _2766), 2147483584u) >> 2u) * 4 + 0)));
            }
            else
            {
                precise float _2778 = 10.0f * _1432;
                precise float _2780 = 10.0f * _1545;
                precise float _2781 = 10.0f * _1454;
                uint _2789 = 1013904223u + (uint(int(_2778)) * 2438952949u);
                uint _2791 = 1013904223u + (uint(int(_2780)) * 2438952949u);
                uint _2794 = ((_2789 * _2791) + (uint(int(_2781)) * 2438952949u)) + 1013904223u;
                uint _2796 = (_2794 * _2791) + _2789;
                uint _2800 = (_2794 * _2796) + _2791;
                _20425 = ((_2794 >> 16u) ^ _2794) + (((_2796 >> 16u) ^ _2796) * ((_2800 >> 16u) ^ _2800));
            }
            _2807 = _20425;
        }
        else
        {
            _2807 = asuint(_1757);
        }
        float _2812 = asfloat(heap_ByteAddressBuffer(_206).Load<uint>((min(_224, 2147483584u) >> 2u) * 4 + 0));
        uint _2813 = (asuint(asfloat(heap_ByteAddressBuffer(_255).Load<uint>((min(((_266 < _265) ? _237 : _266), 2147483584u) >> 2u) * 4 + 0))) & 65535u) * 76u;
        precise float _2815 = _2346 * _2334;
        uint _2820 = _2813 + 52u;
        uint _2821 = _2813 + 60u;
        precise float _2822 = _2325 * _2342;
        bool _2823 = _2325 == 0.0f;
        precise float _2827 = _2329 * _2338;
        bool _2829 = _2338 == 0.0f;
        precise float _2835 = (-0.0f) - (((_2346 == 0.0f) || (_2334 == 0.0f)) ? 0.0f : _2815);
        float _2836 = mad(_2329, _2342, _2835);
        precise float _2838 = (-0.0f) - ((_2823 || (_2342 == 0.0f)) ? 0.0f : _2822);
        float _2839 = mad(_2346, _2338, _2838);
        precise float _2840 = (-0.0f) - (((_2329 == 0.0f) || _2829) ? 0.0f : _2827);
        float _2841 = mad(_2325, _2334, _2840);
        float _2842 = asfloat((1u == (1u & (_812 >> 30u))) ? 3212836864u : 1065353216u);
        precise float _2843 = _2836 * _2842;
        bool _2845 = _2842 == 0.0f;
        float _2847 = ((_2836 == 0.0f) || _2845) ? 0.0f : _2843;
        precise float _2848 = _2839 * _2842;
        float _2851 = ((_2839 == 0.0f) || _2845) ? 0.0f : _2848;
        precise float _2852 = _2841 * _2842;
        float _2855 = ((_2841 == 0.0f) || _2845) ? 0.0f : _2852;
        uint _2863 = asuint(asfloat(table_lists.Load<uint>((min(((_143.z >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _2865 = (_2863 >> 31u) != 0u;
        uint _2868 = _2865 ? (_2863 << 4u) : 0u;
        uint _2869 = min((_2865 ? 606783u : _2863), 999999u);
        float3 _2879 = asfloat(uint3(_2874, _2874, heap_ByteAddressBuffer(_2869).Load<uint>(((min((_2868 + 64u), 2147483584u) >> 2u) + 2u) * 4 + 0)));
        float _2880 = _2879.z;
        uint _2884 = min((_2868 + 80u), 2147483584u) >> 2u;
        float4 _2897 = asfloat(heap_ByteAddressBuffer(_2869).Load4(_2884 * 4 + 0));
        float _2898 = _2897.x;
        float _2899 = _2897.y;
        float _2900 = _2897.z;
        float _2901 = _2897.w;
        uint _2904 = min((_2868 + 96u), 2147483584u) >> 2u;
        float4 _2917 = asfloat(heap_ByteAddressBuffer(_2869).Load4(_2904 * 4 + 0));
        float _2918 = _2917.x;
        float _2919 = _2917.y;
        float _2920 = _2917.z;
        float _2921 = _2917.w;
        uint _2931 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 800u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _2933 = (_2931 >> 31u) != 0u;
        uint _2936 = min((_2933 ? 606783u : _2931), 999999u);
        uint _2946 = _2933 ? (_2931 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_2931, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _2947 = _2820 + _2946;
        float _2954 = asfloat(heap_ByteAddressBuffer(_2936).Load<uint>((min(((_2947 < _2946) ? _2820 : _2947), 2147483584u) >> 2u) * 4 + 0));
        uint _2964 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 1600u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _2966 = (_2964 >> 31u) != 0u;
        uint _2969 = min((_2966 ? 606783u : _2964), 999999u);
        uint _2979 = _2966 ? (_2964 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_2964, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        uint _2980 = 2032u + _2979;
        float _2988 = asfloat(heap_ByteAddressBuffer(_2969).Load<uint>((min(((_2980 < _2979) ? 2032u : _2980), 2147483584u) >> 2u) * 4 + 0));
        uint _2989 = _2821 + _2946;
        float _2996 = asfloat(heap_ByteAddressBuffer(_2936).Load<uint>((min(((_2989 < _2946) ? _2821 : _2989), 2147483584u) >> 2u) * 4 + 0));
        uint _2999 = min((_2868 + 112u), 2147483584u) >> 2u;
        float3 _3009 = asfloat(heap_ByteAddressBuffer(_2869).Load3(_2999 * 4 + 0));
        float _3010 = _3009.x;
        float _3011 = _3009.y;
        float _3012 = _3009.z;
        bool _3015 = (_2812 < 0.0f) || (_2812 > 0.0f);
        precise float _3016 = _2988 * _2954;
        float _3020 = _3016;
        bool _3023 = (_2718 != 0u) ? (_3015 || ((0.0f < _1756) || (0.0f > _1756))) : _3015;
        uint _3038;
        if (_3023)
        {
            _3038 = 4294967295u;
        }
        else
        {
            uint _3024 = _2813 + 72u;
            uint _3026 = _3024 + _2946;
            _3038 = ((1u & asuint(asfloat(heap_ByteAddressBuffer(_2936).Load<uint>((min(((_3026 < _2946) ? _3024 : _3026), 2147483584u) >> 2u) * 4 + 0)))) == 1u) ? 4294967295u : 0u;
        }
        uint _10933;
        uint _10934;
        uint _10935;
        uint _10936;
        uint _10937;
        uint _10938;
        uint _10939;
        uint _10940;
        uint _10941;
        uint _10942;
        uint _10943;
        uint _10944;
        uint _10945;
        uint _10946;
        bool _20084;
        bool _20476;
        if (4294967295u == _3038)
        {
            _10933 = 0u;
            _10934 = 0u;
            _10935 = 0u;
            _10936 = 0u;
            _10937 = 0u;
            _10938 = 0u;
            _10939 = 0u;
            _10940 = 0u;
            _10941 = 0u;
            _10942 = 0u;
            _10943 = 0u;
            _10944 = 0u;
            _10945 = 0u;
            _10946 = 0u;
            _20476 = false;
            _20084 = true;
        }
        else
        {
            uint _3042 = min((_1229 + 192u), 2147483584u) >> 2u;
            float3 _3052 = asfloat(heap_ByteAddressBuffer(_1230).Load3(_3042 * 4 + 0));
            float _3053 = _3052.x;
            float _3054 = _3052.y;
            float _3055 = _3052.z;
            uint _3065 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 2368u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _3067 = (_3065 >> 31u) != 0u;
            uint _3070 = min((_3067 ? 606783u : _3065), 999999u);
            uint _3080 = _3067 ? (_3065 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_3065, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _3086 = 4u + _3080;
            precise float _3094 = _1763 - _3053;
            precise float _3095 = _1765 - _3054;
            precise float _3096 = _3094 - asfloat(heap_ByteAddressBuffer(_3070).Load<uint>((min(_3080, 2147483584u) >> 2u) * 4 + 0));
            precise float _3097 = _3095 - asfloat(heap_ByteAddressBuffer(_3070).Load<uint>((min(((_3086 < _3080) ? 4u : _3086), 2147483584u) >> 2u) * 4 + 0));
            precise float _3098 = 0.001953125f * _3096;
            float _3101 = _3098;
            precise float _3102 = 0.001953125f * _3097;
            float _3104 = _3102;
            uint _3158;
            if ((0.0f <= _3104) ? (!(0.0f <= _3101)) : true)
            {
                _3158 = 0u;
            }
            else
            {
                uint _20424;
                if ((2.0f > _3104) ? (!(2.0f > _3101)) : true)
                {
                    _20424 = 0u;
                }
                else
                {
                    float _3117 = frac(_3101);
                    float _3124 = frac(_3104);
                    precise float _3127 = 1.0f - ((_3124 >= 1.0f) ? 0.999999940395355224609375f : _3124);
                    uint _3128 = 8u + (((uint(_3104) << 1u) + uint(_3101)) << 2u);
                    uint _3129 = _3128 + _3080;
                    _20424 = asuint(heap_nu_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_3070).Load<uint>((min(((_3129 < _3080) ? _3128 : _3129), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler_nu(min(65u, 2047u)), float2((_3117 >= 1.0f) ? 0.999999940395355224609375f : _3117, _3127), 0.0f).y);
                }
                _3158 = _20424;
            }
            uint _3169 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 224u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _3171 = (_3169 >> 31u) != 0u;
            uint _3174 = min((_3171 ? 606783u : _3169), 999999u);
            uint _3184 = _3171 ? (_3169 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_3169, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _3185 = 84u + _3184;
            uint _3194 = 88u + _3184;
            uint _3203 = 92u + _3184;
            precise float _3212 = _1761 - asfloat(heap_ByteAddressBuffer(_3174).Load<uint>((min(((_3203 < _3184) ? 92u : _3203), 2147483584u) >> 2u) * 4 + 0));
            precise float _3213 = _1765 - asfloat(heap_ByteAddressBuffer(_3174).Load<uint>((min(((_3194 < _3184) ? 88u : _3194), 2147483584u) >> 2u) * 4 + 0));
            precise float _3214 = _1763 - asfloat(heap_ByteAddressBuffer(_3174).Load<uint>((min(((_3185 < _3184) ? 84u : _3185), 2147483584u) >> 2u) * 4 + 0));
            uint _3251;
            if (0.0f >= _3020)
            {
                _3251 = 1065353216u;
            }
            else
            {
                precise float _3215 = _3213 * _3213;
                precise float _3219 = sqrt(mad(_3212, _3212, mad(_3214, _3214, _3215))) - _3020;
                precise float _3220 = (-0.0f) - _3219;
                precise float _3221 = _3220 * _2996;
                precise float _3226 = (((_3220 == 0.0f) || (_2996 == 0.0f)) ? 0.0f : _3221) + 1.0f;
                precise float _3249 = 1.0f - heap_Texture1D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_144 + 352u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(_3226, 0.0f, 1.0f), 0.0f).z;
                _3251 = asuint(_3249);
            }
            uint _3259 = asuint(asfloat(table_lists.Load<uint>((min(((_144 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _3261 = (_3259 >> 31u) != 0u;
            uint _3264 = min((_3261 ? 606783u : _3259), 999999u);
            uint _3266;
            heap_ByteAddressBuffer(_3264).GetDimensions(_3266);
            _3266 = (_3266 - 0) / 4;
            uint _3276 = _3261 ? (_3259 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_3259, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _3280 = ((max((_3266 * 4u), _3276) - _3276) / 80u) + 4294967295u;
            uint _3281 = _3280 * 80u;
            uint _3282 = 40u + _224;
            uint _3291 = _3281 + _3276;
            uint _3299 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_3291 < _3276) ? _3281 : _3291), 2147483584u) >> 2u) * 4 + 0)));
            uint _3309 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            bool _3311 = (_3309 >> 31u) != 0u;
            uint _3314 = min((_3311 ? 606783u : _3309), 999999u);
            uint _3324 = _3311 ? (_3309 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_3309, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
            uint _3325 = 92u + _3324;
            float _3332 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3325 < _3324) ? 92u : _3325), 2147483584u) >> 2u) * 4 + 0));
            uint _3333 = 140u + _3324;
            uint _3342 = asuint(asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3333 < _3324) ? 140u : _3333), 2147483584u) >> 2u) * 4 + 0)));
            uint _3343 = asuint(asfloat(heap_ByteAddressBuffer(_206).Load<uint>((min(((_3282 < _224) ? 40u : _3282), 2147483584u) >> 2u) * 4 + 0))) & 1u;
            uint _3344 = _3299 >> 16u;
            bool _3345 = _3343 == 0u;
            precise float _3346 = _3332 * _2880;
            float _3350 = _3346;
            bool _3351 = _3343 == 1u;
            float _3354 = mad(spvUnpackHalf2x16(_3344).x, 0.800000011920928955078125f, 0.0f);
            bool _3359 = (1u & (_3342 >> 2u)) == 1u;
            float2 _3364 = spvUnpackHalf2x16(_3344 & 65535u);
            float _3365 = _3364.x;
            uint _3366 = asuint(_3365);
            bool _3368 = 0.0f < _3350;
            bool _3369 = (1u & (_3342 >> 1u)) == 1u;
            precise float _3370 = mad(_3354, _1544, _1761) - _3055;
            precise float _3371 = mad(_3354, _1543, _1765) - _3054;
            precise float _3372 = mad(_3354, _1542, _1763) - _3053;
            bool _3373 = _3351 && _3015;
            uint _3815;
            uint _3816;
            uint _3817;
            uint _3818;
            uint _3819;
            if (_3373)
            {
                _3815 = 0u;
                _3816 = 0u;
                _3817 = 0u;
                _3818 = 0u;
                _3819 = 0u;
            }
            else
            {
                uint _20407;
                uint _20411;
                uint _20415;
                uint _20419;
                uint _20423;
                if (_3359)
                {
                    uint _3640 = 488u + _3324;
                    uint _3649 = 492u + _3324;
                    uint _3658 = 496u + _3324;
                    uint _3667 = 524u + _3324;
                    float _3675 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3667 < _3324) ? 524u : _3667), 2147483584u) >> 2u) * 4 + 0));
                    uint _3676 = 528u + _3324;
                    float _3684 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3676 < _3324) ? 528u : _3676), 2147483584u) >> 2u) * 4 + 0));
                    uint _3685 = 532u + _3324;
                    float _3693 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3685 < _3324) ? 532u : _3685), 2147483584u) >> 2u) * 4 + 0));
                    uint _3694 = 540u + _3324;
                    float _3702 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3694 < _3324) ? 540u : _3694), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3703 = _3372 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3640 < _3324) ? 488u : _3640), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3704 = _3371 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3649 < _3324) ? 492u : _3649), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3705 = _3370 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3658 < _3324) ? 496u : _3658), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3706 = _3675 * _3703;
                    float _3710 = _3706;
                    precise float _3711 = _3684 * _3704;
                    float _3715 = _3711;
                    precise float _3716 = _3693 * _3705;
                    float _3720 = _3716;
                    precise float _3721 = _3702 * _3710;
                    bool _3722 = _3702 == 0.0f;
                    float _3726 = mad(_3710, _3702, -0.5f);
                    precise float _3728 = _3702 * _3715;
                    float _3732 = mad(_3715, _3702, -0.5f);
                    precise float _3734 = _3702 * _3720;
                    float _3738 = mad(_3720, _3702, -0.5f);
                    uint _3742 = 2147483647u & asuint(_3726);
                    uint _3745 = 2147483647u & asuint(_3732);
                    uint _3748 = 2147483647u & asuint(_3738);
                    uint _20406;
                    uint _20410;
                    uint _20414;
                    uint _20418;
                    uint _20422;
                    if ((abs(_3738) <= 0.5f) ? ((abs(_3732) <= 0.5f) ? (!(abs(_3726) <= 0.5f)) : true) : true)
                    {
                        _20406 = 0u;
                        _20410 = 0u;
                        _20414 = 0u;
                        _20418 = 0u;
                        _20422 = 0u;
                    }
                    else
                    {
                        float _3761 = (((_3742 | _3745) & 2147483647u) == 0u) ? asfloat(_3742 & _3745) : max(asfloat(_3742), asfloat(_3745));
                        uint _3763 = asuint(_3761);
                        precise float _3770 = (-0.5f) + ((((_3763 | _3748) & 2147483647u) == 0u) ? asfloat(_3763 & _3748) : max(_3761, asfloat(_3748)));
                        precise float _3771 = (-10.0f) * _3770;
                        float4 _3794 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5888u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_3721, _3728, _3734), 0.0f);
                        float _3802 = _3794.w;
                        precise float _3803 = _3802 * _3350;
                        _20406 = asuint(_3794.x);
                        _20410 = asuint(_3794.y);
                        _20414 = asuint(_3794.z);
                        _20418 = asuint(clamp(_3803, 0.0f, 1.0f));
                        _20422 = asuint(clamp(_3771, 0.0f, 1.0f));
                    }
                    _20407 = _20406;
                    _20411 = _20410;
                    _20415 = _20414;
                    _20419 = _20418;
                    _20423 = _20422;
                }
                else
                {
                    uint _3374 = 296u + _3324;
                    uint _3383 = 300u + _3324;
                    uint _3392 = 304u + _3324;
                    uint _3401 = 332u + _3324;
                    float _3409 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3401 < _3324) ? 332u : _3401), 2147483584u) >> 2u) * 4 + 0));
                    uint _3410 = 336u + _3324;
                    float _3418 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3410 < _3324) ? 336u : _3410), 2147483584u) >> 2u) * 4 + 0));
                    uint _3419 = 340u + _3324;
                    float _3427 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3419 < _3324) ? 340u : _3419), 2147483584u) >> 2u) * 4 + 0));
                    uint _3428 = 348u + _3324;
                    float _3436 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3428 < _3324) ? 348u : _3428), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3437 = _3372 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3374 < _3324) ? 296u : _3374), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3438 = _3371 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3383 < _3324) ? 300u : _3383), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3439 = _3370 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3392 < _3324) ? 304u : _3392), 2147483584u) >> 2u) * 4 + 0));
                    precise float _3440 = _3409 * _3437;
                    float _3444 = _3440;
                    precise float _3445 = _3418 * _3438;
                    float _3449 = _3445;
                    precise float _3450 = _3427 * _3439;
                    float _3454 = _3450;
                    precise float _3455 = _3436 * _3444;
                    bool _3456 = _3436 == 0.0f;
                    float _3459 = _3455;
                    float _3460 = mad(_3444, _3436, -0.5f);
                    precise float _3463 = _3436 * _3449;
                    float _3466 = _3463;
                    float _3467 = mad(_3449, _3436, -0.5f);
                    precise float _3469 = _3436 * _3454;
                    float _3472 = _3469;
                    float _3473 = mad(_3454, _3436, -0.5f);
                    uint _3477 = 2147483647u & asuint(_3460);
                    uint _3480 = 2147483647u & asuint(_3467);
                    uint _3483 = 2147483647u & asuint(_3473);
                    uint _20405;
                    uint _20409;
                    uint _20413;
                    uint _20417;
                    uint _20421;
                    if ((abs(_3473) <= 0.5f) ? ((abs(_3467) <= 0.5f) ? (!(abs(_3460) <= 0.5f)) : true) : true)
                    {
                        _20405 = 0u;
                        _20409 = 0u;
                        _20413 = 0u;
                        _20417 = 0u;
                        _20421 = 0u;
                    }
                    else
                    {
                        float _3496 = (((_3477 | _3480) & 2147483647u) == 0u) ? asfloat(_3477 & _3480) : max(asfloat(_3477), asfloat(_3480));
                        uint _3498 = asuint(_3496);
                        precise float _3505 = (-0.5f) + ((((_3498 | _3483) & 2147483647u) == 0u) ? asfloat(_3498 & _3483) : max(_3496, asfloat(_3483)));
                        precise float _3506 = (-5.0f) * _3505;
                        uint _3511 = asuint(clamp(_3506, 0.0f, 1.0f));
                        uint _20404;
                        uint _20408;
                        uint _20412;
                        uint _20416;
                        uint _20420;
                        if (_3369 ? (!_3368) : true)
                        {
                            float4 _3627 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_3459, _3466, _3472), 0.0f);
                            _20404 = asuint(_3627.x);
                            _20408 = asuint(_3627.y);
                            _20412 = asuint(_3627.z);
                            _20416 = 0u;
                            _20420 = _3511;
                        }
                        else
                        {
                            uint _3528 = min(64u, 2047u);
                            float4 _3533 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_3528), float3(_3459, _3466, _3472), 0.0f);
                            float _3535 = _3533.x;
                            float _3537 = _3533.y;
                            float _3539 = _3533.z;
                            uint _3558 = 96u + _3324;
                            uint _3566 = 372u + _3324;
                            precise float _3575 = 2.0f - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3558 < _3324) ? 96u : _3558), 2147483584u) >> 2u) * 4 + 0));
                            precise float _3576 = 1.0f / asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3566 < _3324) ? 372u : _3566), 2147483584u) >> 2u) * 4 + 0));
                            precise float _3577 = _3537 * _3537;
                            precise float _3581 = 1.0f - heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3456u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_3528), float3(_3459, _3466, _3472), 0.0f).x;
                            precise float _3582 = (-0.0f) - sqrt(mad(_3539, _3539, mad(_3535, _3535, _3577)));
                            float _3583 = mad(_3582, _3576, _3575);
                            float _3585 = log2(_3581);
                            float _3586 = min(_3583, 0.001000000047497451305389404296875f);
                            precise float _3596 = 1.0f / (((asuint(_3583) & 2147483647u) > 2139095040u) ? min(_3586, 1.0f) : max(_3586, min(max(_3583, 0.001000000047497451305389404296875f), 1.0f)));
                            precise float _3597 = _3585 * _3596;
                            precise float _3603 = 1.0f - exp2(((_3585 == 0.0f) || (_3596 == 0.0f)) ? 0.0f : _3597);
                            precise float _3604 = _3603 * _3350;
                            _20404 = asuint(_3535);
                            _20408 = asuint(_3537);
                            _20412 = asuint(_3539);
                            _20416 = asuint(clamp(((_3603 == 0.0f) || (_3350 == 0.0f)) ? 0.0f : _3604, 0.0f, 1.0f));
                            _20420 = _3511;
                        }
                        _20405 = _20404;
                        _20409 = _20408;
                        _20413 = _20412;
                        _20417 = _20416;
                        _20421 = _20420;
                    }
                    _20407 = _20405;
                    _20411 = _20409;
                    _20415 = _20413;
                    _20419 = _20417;
                    _20423 = _20421;
                }
                _3815 = _20407;
                _3816 = _20411;
                _3817 = _20415;
                _3818 = _20419;
                _3819 = _20423;
            }
            float _3820 = asfloat(_3818);
            bool _3822 = !_3015;
            bool _3823 = _3351 ? _3822 : true;
            uint _3982;
            uint _3983;
            uint _3984;
            uint _3985;
            if ((0.0f < _3820) ? false : _3823)
            {
                _3982 = _3815;
                _3983 = _3816;
                _3984 = _3817;
                _3985 = _3819;
            }
            else
            {
                uint _3826 = 292u + _3324;
                float _3834 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3826 < _3324) ? 292u : _3826), 2147483584u) >> 2u) * 4 + 0));
                uint _3835 = 584u + _3324;
                uint _3844 = 588u + _3324;
                uint _3853 = 592u + _3324;
                uint _3862 = 620u + _3324;
                float _3870 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3862 < _3324) ? 620u : _3862), 2147483584u) >> 2u) * 4 + 0));
                uint _3871 = 624u + _3324;
                float _3879 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3871 < _3324) ? 624u : _3871), 2147483584u) >> 2u) * 4 + 0));
                uint _3880 = 628u + _3324;
                float _3888 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3880 < _3324) ? 628u : _3880), 2147483584u) >> 2u) * 4 + 0));
                uint _3889 = 636u + _3324;
                float _3897 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3889 < _3324) ? 636u : _3889), 2147483584u) >> 2u) * 4 + 0));
                precise float _3898 = _3372 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3835 < _3324) ? 584u : _3835), 2147483584u) >> 2u) * 4 + 0));
                precise float _3899 = _3370 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3853 < _3324) ? 592u : _3853), 2147483584u) >> 2u) * 4 + 0));
                precise float _3900 = _3371 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3844 < _3324) ? 588u : _3844), 2147483584u) >> 2u) * 4 + 0));
                precise float _3901 = _3870 * _3898;
                float _3905 = _3901;
                precise float _3906 = _3888 * _3899;
                float _3910 = _3906;
                precise float _3911 = _3879 * _3900;
                float _3915 = _3911;
                precise float _3916 = _3897 * _3905;
                bool _3917 = _3897 == 0.0f;
                precise float _3921 = _3897 * _3910;
                precise float _3925 = _3897 * _3915;
                float4 _3946 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5312u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_3916, _3925, _3921), 0.0f);
                float _3948 = _3946.x;
                float _3949 = _3946.y;
                float _3950 = _3946.z;
                precise float _3951 = _3834 * _3950;
                bool _3952 = _3834 == 0.0f;
                float _3955 = _3951;
                precise float _3957 = _3834 * _3949;
                float _3960 = _3957;
                precise float _3962 = _3834 * _3948;
                float _3965 = _3962;
                uint _20400;
                uint _20401;
                uint _20402;
                if (_3373)
                {
                    _20400 = asuint(_3965);
                    _20401 = asuint(_3960);
                    _20402 = asuint(_3955);
                }
                else
                {
                    float _3967 = asfloat(_3817);
                    precise float _3968 = _3955 - _3967;
                    float _3969 = asfloat(_3816);
                    precise float _3970 = _3960 - _3969;
                    float _3971 = asfloat(_3815);
                    precise float _3972 = _3965 - _3971;
                    _20400 = asuint(mad(_3972, _3820, _3971));
                    _20401 = asuint(mad(_3970, _3820, _3969));
                    _20402 = asuint(mad(_3968, _3820, _3967));
                }
                _3982 = _20400;
                _3983 = _20401;
                _3984 = _20402;
                _3985 = 1065353216u;
            }
            float _3986 = asfloat(_3985);
            bool _3988 = _3345 ? false : _3015;
            uint _4255;
            uint _4256;
            uint _4257;
            uint _4258;
            if ((1.0f > _3986) ? _3988 : true)
            {
                _4255 = _3982;
                _4256 = _3983;
                _4257 = _3984;
                _4258 = _3985;
            }
            else
            {
                uint _3990 = 392u + _3324;
                uint _3999 = 396u + _3324;
                uint _4008 = 400u + _3324;
                uint _4017 = 444u + _3324;
                float _4025 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4017 < _3324) ? 444u : _4017), 2147483584u) >> 2u) * 4 + 0));
                uint _4026 = 428u + _3324;
                float _4034 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4026 < _3324) ? 428u : _4026), 2147483584u) >> 2u) * 4 + 0));
                uint _4035 = 432u + _3324;
                float _4043 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4035 < _3324) ? 432u : _4035), 2147483584u) >> 2u) * 4 + 0));
                uint _4044 = 436u + _3324;
                float _4052 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4044 < _3324) ? 436u : _4044), 2147483584u) >> 2u) * 4 + 0));
                precise float _4053 = _3372 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3990 < _3324) ? 392u : _3990), 2147483584u) >> 2u) * 4 + 0));
                precise float _4054 = _3371 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_3999 < _3324) ? 396u : _3999), 2147483584u) >> 2u) * 4 + 0));
                precise float _4055 = _3370 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4008 < _3324) ? 400u : _4008), 2147483584u) >> 2u) * 4 + 0));
                precise float _4056 = _4025 * _4053;
                bool _4057 = _4025 == 0.0f;
                float _4060 = _4056;
                precise float _4061 = _4025 * _4054;
                float _4064 = _4061;
                precise float _4065 = _4025 * _4055;
                float _4068 = _4065;
                precise float _4069 = _4034 * _4060;
                float _4074 = mad(_4060, _4034, -0.5f);
                float _4076 = mad(_4064, _4043, -0.5f);
                float _4078 = mad(_4068, _4052, -0.5f);
                precise float _4080 = _4043 * _4064;
                precise float _4085 = _4052 * _4068;
                uint _4096 = 2147483647u & asuint(_4074);
                uint _4097 = 2147483647u & asuint(_4076);
                uint _4098 = 2147483647u & asuint(_4078);
                uint _20396;
                uint _20397;
                uint _20398;
                uint _20399;
                if ((abs(_4078) <= 0.5f) ? ((abs(_4076) <= 0.5f) ? ((abs(_4074) <= 0.5f) ? _3988 : true) : true) : true)
                {
                    _20396 = _3982;
                    _20397 = _3983;
                    _20398 = _3984;
                    _20399 = _3985;
                }
                else
                {
                    float _4111 = (((_4096 | _4097) & 2147483647u) == 0u) ? asfloat(_4096 & _4097) : max(asfloat(_4096), asfloat(_4097));
                    uint _4113 = asuint(_4111);
                    precise float _4120 = (-0.5f) + ((((_4113 | _4098) & 2147483647u) == 0u) ? asfloat(_4113 & _4098) : max(_4111, asfloat(_4098)));
                    float4 _4138 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4960u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_4069, _4080, _4085), 0.0f);
                    uint _4143 = 160u + _3324;
                    float _4150 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4143 < _3324) ? 160u : _4143), 2147483584u) >> 2u) * 4 + 0));
                    uint _4151 = 164u + _3324;
                    float _4159 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4151 < _3324) ? 164u : _4151), 2147483584u) >> 2u) * 4 + 0));
                    uint _4160 = 168u + _3324;
                    float _4168 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4160 < _3324) ? 168u : _4160), 2147483584u) >> 2u) * 4 + 0));
                    uint _4169 = 172u + _3324;
                    float _4177 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4169 < _3324) ? 172u : _4169), 2147483584u) >> 2u) * 4 + 0));
                    uint _4178 = 176u + _3324;
                    float _4186 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4178 < _3324) ? 176u : _4178), 2147483584u) >> 2u) * 4 + 0));
                    uint _4187 = 180u + _3324;
                    uint _4196 = 288u + _3324;
                    float _4203 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4196 < _3324) ? 288u : _4196), 2147483584u) >> 2u) * 4 + 0));
                    precise float _4204 = _4177 * _3370;
                    precise float _4210 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4187 < _3324) ? 180u : _4187), 2147483584u) >> 2u) * 4 + 0)) - _4186;
                    float _4211 = mad(_4210, clamp(_4204, 0.0f, 1.0f), _4186);
                    precise float _4212 = _4168 * _4211;
                    bool _4214 = _4211 == 0.0f;
                    precise float _4217 = (-0.0f) - _4211;
                    precise float _4220 = _4159 * _4211;
                    precise float _4226 = _4150 * _4211;
                    float _4232 = mad(_4217, _4168, _4138.z);
                    float _4233 = mad(_4217, _4159, _4138.y);
                    float _4234 = mad(_4217, _4150, _4138.x);
                    precise float _4235 = (-0.0f) - _4232;
                    precise float _4238 = (-0.0f) - _4234;
                    precise float _4241 = (-0.0f) - _4233;
                    precise float _4250 = (-10.0f) * _4120;
                    _20396 = asuint(mad(mad(_4238, _4203, mad(_4217, _4150, asfloat(_3982))), _3986, mad(_4203, _4234, _4226)));
                    _20397 = asuint(mad(mad(_4241, _4203, mad(_4217, _4159, asfloat(_3983))), _3986, mad(_4203, _4233, _4220)));
                    _20398 = asuint(mad(mad(_4235, _4203, mad(_4217, _4168, asfloat(_3984))), _3986, mad(_4203, _4232, _4212)));
                    _20399 = asuint(clamp(_4250, 0.0f, 1.0f));
                }
                _4255 = _20396;
                _4256 = _20397;
                _4257 = _20398;
                _4258 = _20399;
            }
            bool _4259 = 0.0f == _3820;
            uint _5735;
            uint _5736;
            uint _5737;
            if (_4259 ? _3988 : true)
            {
                _5735 = _4255;
                _5736 = _4256;
                _5737 = _4257;
            }
            else
            {
                float _4261 = asfloat(_4258);
                bool _4262 = 1.0f > _4261;
                uint _4807;
                uint _4808;
                uint _4809;
                if (_4262 ? _3988 : (_3359 || _3988))
                {
                    _4807 = _4255;
                    _4808 = _4256;
                    _4809 = _4257;
                }
                else
                {
                    uint _4265 = 184u + _3324;
                    uint _4274 = 188u + _3324;
                    uint _4283 = 192u + _3324;
                    float _4290 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4283 < _3324) ? 192u : _4283), 2147483584u) >> 2u) * 4 + 0));
                    uint _4291 = 196u + _3324;
                    float _4299 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4291 < _3324) ? 196u : _4291), 2147483584u) >> 2u) * 4 + 0));
                    uint _4300 = 200u + _3324;
                    uint _4309 = 204u + _3324;
                    uint _4318 = 208u + _3324;
                    float _4325 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4318 < _3324) ? 208u : _4318), 2147483584u) >> 2u) * 4 + 0));
                    uint _4326 = 212u + _3324;
                    float _4334 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4326 < _3324) ? 212u : _4326), 2147483584u) >> 2u) * 4 + 0));
                    precise float _4335 = _3372 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4265 < _3324) ? 184u : _4265), 2147483584u) >> 2u) * 4 + 0));
                    precise float _4336 = _3371 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4309 < _3324) ? 204u : _4309), 2147483584u) >> 2u) * 4 + 0));
                    precise float _4337 = _3372 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4300 < _3324) ? 200u : _4300), 2147483584u) >> 2u) * 4 + 0));
                    precise float _4338 = _3371 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4274 < _3324) ? 188u : _4274), 2147483584u) >> 2u) * 4 + 0));
                    precise float _4339 = _4290 * _4335;
                    bool _4340 = _4290 == 0.0f;
                    precise float _4344 = _4325 * _4336;
                    bool _4345 = _4325 == 0.0f;
                    precise float _4349 = _4325 * _4337;
                    precise float _4353 = _4290 * _4338;
                    uint _4370 = min(66u, 2047u);
                    float4 _4375 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5856u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_4370), float2(_4349, _4344), 0.0f);
                    float _4377 = _4375.x;
                    float _4378 = _4375.y;
                    float _4379 = _4375.z;
                    uint _4380 = 216u + _3324;
                    float _4388 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4380 < _3324) ? 216u : _4380), 2147483584u) >> 2u) * 4 + 0));
                    uint _4389 = 220u + _3324;
                    float _4397 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4389 < _3324) ? 220u : _4389), 2147483584u) >> 2u) * 4 + 0));
                    uint _4398 = 284u + _3324;
                    uint _4407 = asuint(asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4398 < _3324) ? 284u : _4398), 2147483584u) >> 2u) * 4 + 0)));
                    precise float _4409 = _4397 * _4379;
                    float _4413 = _4409;
                    precise float _4414 = _4388 * _4378;
                    float _4418 = _4414;
                    precise float _4419 = _4334 * _4377;
                    float _4423 = _4419;
                    uint _4784;
                    uint _4785;
                    uint _4786;
                    uint _4787;
                    uint _4788;
                    uint _4789;
                    if (_4407 == 0u)
                    {
                        _4784 = 0u;
                        _4785 = 0u;
                        _4786 = 0u;
                        _4787 = 0u;
                        _4788 = 0u;
                        _4789 = 0u;
                    }
                    else
                    {
                        float4 _4438 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_4370), float2(_4339, _4353), 0.0f);
                        float _4440 = _4438.x;
                        float _4441 = _4438.y;
                        float _4442 = _4438.z;
                        precise float _4443 = _4441 * _4441;
                        float _4444 = mad(_4441, 2.0f, -1.0f);
                        float _4445 = mad(_4440, 2.0f, -1.0f);
                        precise float _4447 = _4299 * _4444;
                        bool _4448 = _4299 == 0.0f;
                        float _4451 = _4447;
                        precise float _4452 = _4299 * _4445;
                        float _4455 = _4452;
                        float _4456 = mad(_4442, _4442, mad(_4440, _4440, _4443));
                        bool _4457 = 0.001000000047497451305389404296875f < _4456;
                        uint _4458 = 0u;
                        uint _4460 = 0u;
                        uint _4462 = 0u;
                        uint _4464 = 0u;
                        uint _4466 = 0u;
                        uint _4468 = 0u;
                        uint _4470 = 0u;
                        uint _4472 = 0u;
                        uint _4459;
                        uint _4461;
                        uint _4463;
                        uint _4465;
                        uint _4467;
                        uint _4469;
                        uint _4471;
                        uint _4473;
                        bool _4783;
                        for (;;)
                        {
                            uint _4474 = _4460 * 60u;
                            uint _4475 = _4474 + 12u;
                            uint _4476 = _4474 + 36u;
                            uint _4486 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 1024u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                            bool _4488 = (_4486 >> 31u) != 0u;
                            uint _4491 = min((_4488 ? 606783u : _4486), 999999u);
                            uint _4501 = _4488 ? (_4486 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_4486, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                            uint _4502 = _4474 + _4501;
                            uint _4510 = _4474 + 4u;
                            uint _4511 = _4510 + _4501;
                            uint _4519 = _4474 + 8u;
                            uint _4520 = _4519 + _4501;
                            uint _4528 = _4475 + _4501;
                            uint _4536 = _4476 + _4501;
                            uint _4544 = _4476 + 4u;
                            uint _4545 = _4544 + _4501;
                            float _4552 = asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4545 < _4501) ? _4544 : _4545), 2147483584u) >> 2u) * 4 + 0));
                            uint _4553 = _4476 + 8u;
                            uint _4554 = _4553 + _4501;
                            uint _4562 = _4475 + 4u;
                            uint _4563 = _4562 + _4501;
                            float _4570 = asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4563 < _4501) ? _4562 : _4563), 2147483584u) >> 2u) * 4 + 0));
                            uint _4571 = _4475 + 8u;
                            uint _4572 = _4571 + _4501;
                            uint _4580 = _4474 + 52u;
                            uint _4581 = _4474 + 24u;
                            uint _4582 = _4580 + _4501;
                            float _4589 = asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4582 < _4501) ? _4580 : _4582), 2147483584u) >> 2u) * 4 + 0));
                            uint _4590 = _4580 + 4u;
                            uint _4591 = _4590 + _4501;
                            float _4598 = asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4591 < _4501) ? _4590 : _4591), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4599 = _3371 - asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4511 < _4501) ? _4510 : _4511), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4600 = _3372 - asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4502 < _4501) ? _4474 : _4502), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4601 = _3370 - asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4520 < _4501) ? _4519 : _4520), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4602 = _4599 + _4451;
                            precise float _4603 = _4600 + _4455;
                            precise float _4604 = _4570 * _4602;
                            bool _4606 = _4602 == 0.0f;
                            precise float _4609 = _4552 * _4602;
                            precise float _4615 = (-0.0f) - asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4572 < _4501) ? _4571 : _4572), 2147483584u) >> 2u) * 4 + 0));
                            precise float _4616 = (-0.0f) - mad(asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4528 < _4501) ? _4475 : _4528), 2147483584u) >> 2u) * 4 + 0)), _4603, _4604);
                            float _4617 = mad(_4615, _4601, _4616);
                            float _4618 = mad(asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4554 < _4501) ? _4553 : _4554), 2147483584u) >> 2u) * 4 + 0)), _4601, mad(asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4536 < _4501) ? _4476 : _4536), 2147483584u) >> 2u) * 4 + 0)), _4603, _4609));
                            precise float _4619 = _4589 * _4617;
                            bool _4620 = _4589 == 0.0f;
                            precise float _4624 = _4589 * _4618;
                            float4 _4642 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5792u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_4370), float2(_4624, _4619), 0.0f);
                            float _4644 = _4642.x;
                            float _4645 = _4642.y;
                            float _4646 = _4642.z;
                            uint _4647 = _4581 + _4501;
                            float _4654 = asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4647 < _4501) ? _4581 : _4647), 2147483584u) >> 2u) * 4 + 0));
                            uint _4656 = _4581 + 4u;
                            uint _4657 = _4656 + _4501;
                            float _4664 = asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4657 < _4501) ? _4656 : _4657), 2147483584u) >> 2u) * 4 + 0));
                            uint _4666 = _4581 + 8u;
                            uint _4667 = _4666 + _4501;
                            float _4674 = asfloat(heap_ByteAddressBuffer(_4491).Load<uint>((min(((_4667 < _4501) ? _4666 : _4667), 2147483584u) >> 2u) * 4 + 0));
                            bool _4676 = _3345 || _3822;
                            bool _4679 = _4457 && (_4262 ? _4676 : (_3359 ? false : _4676));
                            float _4681 = _4679 ? rsqrt(_4456) : 0.0f;
                            precise float _4682 = _4681 * _4440;
                            bool _4683 = _4681 == 0.0f;
                            float _4687 = _4679 ? ((_4683 || (_4440 == 0.0f)) ? 0.0f : _4682) : 0.0f;
                            precise float _4688 = _4681 * _4441;
                            float _4692 = _4679 ? ((_4683 || (_4441 == 0.0f)) ? 0.0f : _4688) : 0.0f;
                            precise float _4693 = _4681 * _4442;
                            float _4697 = _4679 ? ((_4683 || (_4442 == 0.0f)) ? 0.0f : _4693) : 0.0f;
                            precise float _4698 = _4598 * _4423;
                            bool _4699 = _4598 == 0.0f;
                            float _4702 = _4698;
                            precise float _4703 = _4598 * _4418;
                            float _4706 = _4703;
                            precise float _4707 = _4598 * _4413;
                            float _4710 = _4707;
                            _4461 = _4460 + 1u;
                            precise float _4715 = _4702 * _4644;
                            float _4719 = _4715;
                            precise float _4720 = _4706 * _4645;
                            float _4724 = _4720;
                            precise float _4725 = _4710 * _4646;
                            float _4729 = _4725;
                            _4473 = (abs(_4654) > abs(asfloat(_4472))) ? asuint(_4654) : _4472;
                            precise float _4734 = _4719 * _4687;
                            float _4738 = _4734;
                            uint _4739 = asuint(_4738);
                            precise float _4740 = _4724 * _4692;
                            float _4744 = _4740;
                            uint _4745 = asuint(_4744);
                            precise float _4746 = _4729 * _4697;
                            float _4750 = _4746;
                            uint _4751 = asuint(_4750);
                            _4467 = (abs(_4664) > abs(asfloat(_4466))) ? asuint(_4664) : _4466;
                            _4471 = asuint((((_4470 | _4739) & 2147483647u) == 0u) ? asfloat(_4470 & _4739) : max(asfloat(_4470), _4738));
                            _4469 = asuint((((_4468 | _4745) & 2147483647u) == 0u) ? asfloat(_4468 & _4745) : max(asfloat(_4468), _4744));
                            _4463 = asuint((((_4462 | _4751) & 2147483647u) == 0u) ? asfloat(_4462 & _4751) : max(asfloat(_4462), _4750));
                            _4465 = (abs(_4674) > abs(asfloat(_4464))) ? asuint(_4674) : _4464;
                            _4459 = _4458 + 1u;
                            _4783 = (_4461 >= _4407) || (_4459 >= 1048576u);
                            if (_4783)
                            {
                                break;
                            }
                            else
                            {
                                _4458 = _4459;
                                _4460 = _4461;
                                _4462 = _4463;
                                _4464 = _4465;
                                _4466 = _4467;
                                _4468 = _4469;
                                _4470 = _4471;
                                _4472 = _4473;
                                continue;
                            }
                        }
                        _4784 = _4463;
                        _4785 = _4465;
                        _4786 = _4467;
                        _4787 = _4469;
                        _4788 = _4471;
                        _4789 = _4473;
                    }
                    precise float _4792 = asfloat(_4787) + asfloat(_4788);
                    precise float _4794 = _4792 + asfloat(_4784);
                    _4807 = asuint(mad(_4794, asfloat(_4789), asfloat(_4255)));
                    _4808 = asuint(mad(_4794, asfloat(_4786), asfloat(_4256)));
                    _4809 = asuint(mad(_4794, asfloat(_4785), asfloat(_4257)));
                }
                uint _20390;
                uint _20391;
                uint _20392;
                if (_4262 ? _3988 : true)
                {
                    _20390 = _4807;
                    _20391 = _4808;
                    _20392 = _4809;
                }
                else
                {
                    uint _4821 = min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4704u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                    uint _4824_dummy_parameter;
                    uint _4825;
                    spvTextureSize(heap_Texture2D_float4(_4821), 0u, _4825);
                    uint4 _4826 = uint4(spvTextureSize(heap_Texture2D_float4(_4821), 0u, _4824_dummy_parameter), _2874, _4825);
                    uint _4830 = _4826.x - 1u;
                    uint _4839 = ((_4830 >> 2u) & 16383u) | ((_4826.y - 1u) << 14u);
                    uint _4843 = 176u + _3324;
                    float _4850 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4843 < _3324) ? 176u : _4843), 2147483584u) >> 2u) * 4 + 0));
                    uint _4851 = 180u + _3324;
                    uint _4859 = 236u + _3324;
                    uint _4868 = 240u + _3324;
                    uint _4877 = 244u + _3324;
                    uint _4886 = 256u + _3324;
                    uint _4894 = 260u + _3324;
                    float _4902 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4894 < _3324) ? 260u : _4894), 2147483584u) >> 2u) * 4 + 0));
                    uint _4903 = 264u + _3324;
                    uint _4912 = 268u + _3324;
                    float _4920 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4912 < _3324) ? 268u : _4912), 2147483584u) >> 2u) * 4 + 0));
                    uint _4921 = 272u + _3324;
                    float _4929 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4921 < _3324) ? 272u : _4921), 2147483584u) >> 2u) * 4 + 0));
                    uint _4930 = 276u + _3324;
                    float _4938 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4930 < _3324) ? 276u : _4930), 2147483584u) >> 2u) * 4 + 0));
                    uint _4942 = 12u & 31u;
                    uint _4948 = 14u & 31u;
                    uint _4955 = spvBitfieldUExtract(2415923116u | ((_4826.w - 1u) << 16u), _4942, min((4u & 31u), (32u - _4942))) & 31u;
                    uint _4965 = asuint(asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(_3324, 2147483584u) >> 2u) * 4 + 0)));
                    uint _4966 = 160u + _3324;
                    float _4973 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4966 < _3324) ? 160u : _4966), 2147483584u) >> 2u) * 4 + 0));
                    uint _4974 = 164u + _3324;
                    float _4981 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4974 < _3324) ? 164u : _4974), 2147483584u) >> 2u) * 4 + 0));
                    uint _4982 = 168u + _3324;
                    float _4989 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4982 < _3324) ? 168u : _4982), 2147483584u) >> 2u) * 4 + 0));
                    uint _4990 = 172u + _3324;
                    float _4997 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4990 < _3324) ? 172u : _4990), 2147483584u) >> 2u) * 4 + 0));
                    precise float _4998 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4851 < _3324) ? 180u : _4851), 2147483584u) >> 2u) * 4 + 0)) - _4850;
                    precise float _4999 = _3372 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4859 < _3324) ? 236u : _4859), 2147483584u) >> 2u) * 4 + 0));
                    precise float _5000 = _3371 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4868 < _3324) ? 240u : _4868), 2147483584u) >> 2u) * 4 + 0));
                    precise float _5001 = _4929 + _4929;
                    precise float _5002 = _4920 + _4920;
                    precise float _5003 = _4920 * (-2.0f);
                    float _5006 = _5003;
                    precise float _5007 = _4902 * _4999;
                    float _5011 = _5007;
                    precise float _5012 = (-0.0f) - _5000;
                    float _5013 = mad(_5012, asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4903 < _3324) ? 264u : _4903), 2147483584u) >> 2u) * 4 + 0)), 1.0f);
                    precise float _5014 = _5001 * _5002;
                    bool _5015 = _5001 == 0.0f;
                    float _5018 = _5014;
                    float4 _5026 = heap_Texture2D_float4(_4821).GatherRed(s0, float2(_5011, _5013));
                    float _5027 = _5026.x;
                    float _5028 = _5026.y;
                    float _5029 = _5026.z;
                    float _5030 = _5026.w;
                    float _5032 = frac(mad(float(int((((((_4830 << 30u) >> 30u) | (_4839 << 2u)) & 65535u) + 1u) >> _4955)), _5011, -0.5f));
                    float _5034 = (_5032 >= 1.0f) ? 0.999999940395355224609375f : _5032;
                    precise float _5035 = _4997 * _3370;
                    float _5041 = frac(mad(float(int((spvBitfieldUExtract(_4839, _4948, min((16u & 31u), (32u - _4948))) + 1u) >> _4955)), _5013, -0.5f));
                    float _5043 = (_5041 >= 1.0f) ? 0.999999940395355224609375f : _5041;
                    float _5045 = mad(_4998, clamp(_5035, 0.0f, 1.0f), _4850);
                    precise float _5046 = _5028 - _5029;
                    precise float _5047 = _5027 - _5030;
                    precise float _5048 = _5029 - _5030;
                    precise float _5049 = _4938 * _5027;
                    bool _5050 = _4938 == 0.0f;
                    precise float _5054 = _5046 - _5047;
                    precise float _5055 = _4938 * _5047;
                    precise float _5059 = (-0.0f) - _4938;
                    precise float _5060 = (-0.0f) - (_5049);
                    precise float _5062 = _4938 * _5048;
                    float _5066 = mad(_5048, _5034, _5030);
                    precise float _5067 = _4938 * _5054;
                    precise float _5071 = _4973 * _5045;
                    bool _5073 = _5045 == 0.0f;
                    precise float _5077 = _5028 - _5027;
                    float _5078 = mad(_5067, _5034, _5055);
                    float _5079 = mad(mad(_4938, _5028, mad(_5059, _5048, _5060)), _5043, _5062);
                    precise float _5081 = _5006 * _5078;
                    float _5085 = _5081;
                    precise float _5086 = _5001 * _5079;
                    float _5089 = _5086;
                    precise float _5090 = mad(_5077, _5034, _5027) - _5066;
                    precise float _5091 = _5085 * _5085;
                    precise float _5093 = _4989 * _5045;
                    float _5098 = mad(asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4886 < _3324) ? 256u : _4886), 2147483584u) >> 2u) * 4 + 0)), mad(_5090, _5043, _5066), asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_4877 < _3324) ? 244u : _4877), 2147483584u) >> 2u) * 4 + 0)));
                    float _5100 = rsqrt(mad(_5018, _5018, mad(_5089, _5089, _5091)));
                    precise float _5101 = _4981 * _5045;
                    precise float _5105 = _5089 * _5100;
                    bool _5107 = _5100 == 0.0f;
                    float _5109 = ((_5089 == 0.0f) || _5107) ? 0.0f : _5105;
                    precise float _5110 = _5085 * _5100;
                    float _5113 = ((_5085 == 0.0f) || _5107) ? 0.0f : _5110;
                    precise float _5114 = (-0.0f) - _5018;
                    precise float _5115 = _5100 * _5114;
                    float _5118 = (_5107 || (_5114 == 0.0f)) ? 0.0f : _5115;
                    uint _5610;
                    uint _5611;
                    uint _5612;
                    if (_4965 == 0u)
                    {
                        _5610 = 0u;
                        _5611 = 0u;
                        _5612 = 0u;
                    }
                    else
                    {
                        precise float _5119 = _3370 - _5098;
                        precise float _5120 = _5098 - _3370;
                        uint _5126;
                        uint _5128;
                        uint _5130;
                        uint _5523;
                        uint _5524;
                        uint _5525;
                        uint _5121 = 0u;
                        uint _5123 = 0u;
                        uint _5125 = 0u;
                        uint _5127 = 0u;
                        uint _5129 = 0u;
                        float _5166;
                        uint _5185;
                        bool _5380;
                        float _5388;
                        float _5397;
                        float _5406;
                        float _5414;
                        float _5423;
                        float _5432;
                        float _5441;
                        float _5463;
                        uint _5464;
                        float _5465;
                        uint _5466;
                        float _5467;
                        uint _5468;
                        for (;;)
                        {
                            uint _5131 = _5123 * 144u;
                            uint _5133 = _5131 + 128u;
                            uint _5143 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 2656u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                            bool _5145 = (_5143 >> 31u) != 0u;
                            uint _5148 = min((_5145 ? 606783u : _5143), 999999u);
                            uint _5158 = _5145 ? (_5143 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_5143, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                            uint _5159 = _5133 + _5158;
                            _5166 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5159 < _5158) ? _5133 : _5159), 2147483584u) >> 2u) * 4 + 0));
                            uint _5167 = _5133 + 4u;
                            uint _5168 = _5167 + _5158;
                            float _5175 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5168 < _5158) ? _5167 : _5168), 2147483584u) >> 2u) * 4 + 0));
                            uint _5176 = _5133 + 8u;
                            uint _5177 = _5176 + _5158;
                            _5185 = asuint(asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5177 < _5158) ? _5176 : _5177), 2147483584u) >> 2u) * 4 + 0)));
                            uint _5186 = _5133 + 12u;
                            uint _5187 = _5186 + _5158;
                            uint _5196 = _5131 + _5158;
                            uint _5204 = _5131 + 4u;
                            uint _5205 = _5204 + _5158;
                            uint _5213 = _5131 + 8u;
                            uint _5214 = _5213 + _5158;
                            uint _5222 = _5131 + 24u;
                            uint _5223 = _5222 + _5158;
                            float _5230 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5223 < _5158) ? _5222 : _5223), 2147483584u) >> 2u) * 4 + 0));
                            uint _5231 = _5222 + 4u;
                            uint _5232 = _5231 + _5158;
                            precise float _5241 = _3371 - asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5205 < _5158) ? _5204 : _5205), 2147483584u) >> 2u) * 4 + 0));
                            precise float _5242 = _3370 - asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5214 < _5158) ? _5213 : _5214), 2147483584u) >> 2u) * 4 + 0));
                            precise float _5243 = _3372 - asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5196 < _5158) ? _5131 : _5196), 2147483584u) >> 2u) * 4 + 0));
                            precise float _5244 = (-0.0f) - _5241;
                            precise float _5246 = _5175 * _5242;
                            precise float _5251 = _5230 * _5243;
                            float4 _5265 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5187 < _5158) ? _5186 : _5187), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float2(_5251, mad(_5244, asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5232 < _5158) ? _5231 : _5232), 2147483584u) >> 2u) * 4 + 0)), 1.0f)), _5246);
                            uint _5270 = _5131 + 64u;
                            uint _5271 = _5131 + 112u;
                            uint _5272 = _5270 + _5158;
                            uint _5280 = _5270 + 4u;
                            uint _5281 = _5280 + _5158;
                            uint _5289 = _5270 + 8u;
                            uint _5290 = _5289 + _5158;
                            uint _5298 = _5131 + 80u;
                            uint _5299 = _5298 + _5158;
                            float _5306 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5299 < _5158) ? _5298 : _5299), 2147483584u) >> 2u) * 4 + 0));
                            uint _5307 = _5298 + 4u;
                            uint _5308 = _5307 + _5158;
                            float _5315 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5308 < _5158) ? _5307 : _5308), 2147483584u) >> 2u) * 4 + 0));
                            uint _5316 = _5298 + 8u;
                            uint _5317 = _5316 + _5158;
                            float _5324 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5317 < _5158) ? _5316 : _5317), 2147483584u) >> 2u) * 4 + 0));
                            uint _5325 = _5131 + 96u;
                            uint _5326 = _5271 + _5158;
                            uint _5334 = _5271 + 4u;
                            uint _5335 = _5334 + _5158;
                            uint _5343 = _5271 + 8u;
                            uint _5344 = _5343 + _5158;
                            uint _5352 = _5325 + _5158;
                            uint _5360 = _5325 + 4u;
                            uint _5361 = _5360 + _5158;
                            uint _5369 = _5325 + 8u;
                            uint _5370 = _5369 + _5158;
                            uint _5378 = _5131 + 36u;
                            uint _5379 = _5131 + 52u;
                            _5380 = _5185 != 1u;
                            uint _5381 = _5379 + _5158;
                            _5388 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5381 < _5158) ? _5379 : _5381), 2147483584u) >> 2u) * 4 + 0));
                            uint _5389 = _5379 + 4u;
                            uint _5390 = _5389 + _5158;
                            _5397 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5390 < _5158) ? _5389 : _5390), 2147483584u) >> 2u) * 4 + 0));
                            uint _5398 = _5379 + 8u;
                            uint _5399 = _5398 + _5158;
                            _5406 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5399 < _5158) ? _5398 : _5399), 2147483584u) >> 2u) * 4 + 0));
                            uint _5407 = _5378 + _5158;
                            _5414 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5407 < _5158) ? _5378 : _5407), 2147483584u) >> 2u) * 4 + 0));
                            uint _5415 = _5378 + 4u;
                            uint _5416 = _5415 + _5158;
                            _5423 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5416 < _5158) ? _5415 : _5416), 2147483584u) >> 2u) * 4 + 0));
                            uint _5424 = _5378 + 8u;
                            uint _5425 = _5424 + _5158;
                            _5432 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5425 < _5158) ? _5424 : _5425), 2147483584u) >> 2u) * 4 + 0));
                            uint _5433 = _5378 + 12u;
                            uint _5434 = _5433 + _5158;
                            _5441 = asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5434 < _5158) ? _5433 : _5434), 2147483584u) >> 2u) * 4 + 0));
                            precise float _5442 = _5265.x - asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5272 < _5158) ? _5270 : _5272), 2147483584u) >> 2u) * 4 + 0));
                            precise float _5443 = _5265.z - asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5290 < _5158) ? _5289 : _5290), 2147483584u) >> 2u) * 4 + 0));
                            precise float _5444 = _5265.y - asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5281 < _5158) ? _5280 : _5281), 2147483584u) >> 2u) * 4 + 0));
                            precise float _5445 = _5442 * _5306;
                            precise float _5451 = _5444 * _5315;
                            precise float _5457 = _5443 * _5324;
                            _5463 = mad(clamp(_5451, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5335 < _5158) ? _5334 : _5335), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5361 < _5158) ? _5360 : _5361), 2147483584u) >> 2u) * 4 + 0)));
                            _5464 = asuint(_5463);
                            _5465 = mad(clamp(_5457, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5344 < _5158) ? _5343 : _5344), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5370 < _5158) ? _5369 : _5370), 2147483584u) >> 2u) * 4 + 0)));
                            _5466 = asuint(_5465);
                            _5467 = mad(clamp(_5445, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5326 < _5158) ? _5271 : _5326), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_5148).Load<uint>((min(((_5352 < _5158) ? _5325 : _5352), 2147483584u) >> 2u) * 4 + 0)));
                            _5468 = asuint(_5467);
                            if (_5380)
                            {
                                uint _20393;
                                uint _20394;
                                uint _20395;
                                if (_5185 != 2u)
                                {
                                    _20393 = _5464;
                                    _20394 = _5468;
                                    _20395 = _5466;
                                }
                                else
                                {
                                    precise float _5494 = _5463 * _5463;
                                    float _5496 = mad(_5465, _5465, mad(_5467, _5467, _5494));
                                    float _5506 = asfloat(((9.9999997473787516355514526367188e-05f < _5496) && (_4262 && (_4259 && (_3345 ? true : (_3015 ? false : true))))) ? asuint(rsqrt(_5496)) : 0u);
                                    precise float _5507 = _5506 * _5467;
                                    bool _5508 = _5506 == 0.0f;
                                    precise float _5513 = _5506 * _5463;
                                    precise float _5518 = _5506 * _5465;
                                    _20393 = asuint((_5508 || (_5463 == 0.0f)) ? 0.0f : _5513);
                                    _20394 = asuint((_5508 || (_5467 == 0.0f)) ? 0.0f : _5507);
                                    _20395 = asuint((_5508 || (_5465 == 0.0f)) ? 0.0f : _5518);
                                }
                                _5523 = _20393;
                                _5524 = _20394;
                                _5525 = _20395;
                            }
                            else
                            {
                                precise float _5469 = _5463 * _5463;
                                float _5470 = mad(_5467, _5467, _5469);
                                float _5481 = asfloat(((9.9999997473787516355514526367188e-05f < _5470) && (_4262 && (_4259 && (_3345 ? true : (_3015 ? false : true))))) ? asuint(rsqrt(_5470)) : 0u);
                                precise float _5482 = _5481 * _5467;
                                bool _5483 = _5481 == 0.0f;
                                precise float _5488 = _5481 * _5463;
                                _5523 = asuint((_5483 || (_5463 == 0.0f)) ? 0.0f : _5488);
                                _5524 = asuint((_5483 || (_5467 == 0.0f)) ? 0.0f : _5482);
                                _5525 = _5466;
                            }
                            precise float _5526 = _5119 - _5397;
                            precise float _5527 = _5441 + _5120;
                            float _5528 = asfloat(_5525);
                            precise float _5529 = _5432 * _5528;
                            float _5533 = _5529;
                            uint _5124 = _5123 + 1u;
                            precise float _5534 = _5526 * _5406;
                            float _5539 = clamp(_5534, 0.0f, 1.0f);
                            uint _5540 = asuint(_5539);
                            precise float _5541 = _5527 * _5388;
                            float _5546 = clamp(_5541, 0.0f, 1.0f);
                            uint _5547 = asuint(_5546);
                            precise float _5550 = _5414 * _5546;
                            precise float _5563 = _5423 * _5539;
                            bool _5572 = _4262 && (_4259 && (_3345 ? true : (_3015 ? false : true)));
                            precise float _5576 = 1.0f - ((((_5540 | _5547) & 2147483647u) == 0u) ? asfloat(_5540 & _5547) : max(_5539, _5546));
                            float _5579 = asfloat(((1.0f > _5539) && _5572) ? 1065353216u : 0u);
                            precise float _5580 = _5166 * _5579;
                            float _5584 = _5580;
                            precise float _5585 = _5533 * _5576;
                            float _5590 = asfloat(((0.0f < _5539) && _5572) ? asuint(_5563) : asuint(_5550));
                            float _5591 = asfloat(_5524);
                            precise float _5592 = _5590 * _5591;
                            bool _5593 = _5590 == 0.0f;
                            float _5597 = asfloat(_5523);
                            precise float _5598 = _5590 * _5597;
                            _5126 = asuint(mad(_5585, _5584, asfloat(_5125)));
                            _5130 = asuint(mad(_5592, _5584, asfloat(_5129)));
                            _5128 = asuint(mad(_5598, _5584, asfloat(_5127)));
                            uint _5122 = _5121 + 1u;
                            if ((_5124 == _4965) || (_5122 >= 1048576u))
                            {
                                break;
                            }
                            else
                            {
                                _5121 = _5122;
                                _5123 = _5124;
                                _5125 = _5126;
                                _5127 = _5128;
                                _5129 = _5130;
                                continue;
                            }
                        }
                        _5610 = _5126;
                        _5611 = _5128;
                        _5612 = _5130;
                    }
                    precise float _5614 = asfloat(_5611) + (_5101);
                    precise float _5616 = asfloat(_5612) + (_5071);
                    precise float _5618 = asfloat(_5610) + (_5093);
                    precise float _5619 = _5113 * _5614;
                    precise float _5626 = (-0.0f) - mad(_5118, _5618, mad(_5109, _5616, _5619));
                    float _5627 = mad(_5113, _5626, _5614);
                    float _5628 = mad(_5109, _5626, _5616);
                    float _5629 = mad(_5118, _5626, _5618);
                    precise float _5630 = _5627 * _5627;
                    float _5632 = mad(_5629, _5629, mad(_5628, _5628, _5630));
                    bool _5635 = (0.001000000047497451305389404296875f < _5632) && (_3345 || _3822);
                    precise float _5636 = _5616 * _5616;
                    float _5639 = _5635 ? rsqrt(_5632) : 0.0f;
                    precise float _5644 = _5639 * _5628;
                    bool _5645 = _5639 == 0.0f;
                    float _5649 = _5635 ? ((_5645 || (_5628 == 0.0f)) ? 0.0f : _5644) : _5628;
                    precise float _5650 = _5639 * _5627;
                    float _5654 = _5635 ? ((_5645 || (_5627 == 0.0f)) ? 0.0f : _5650) : _5627;
                    precise float _5655 = _5639 * _5629;
                    float _5659 = _5635 ? ((_5645 || (_5629 == 0.0f)) ? 0.0f : _5655) : _5629;
                    float _5661 = _5635 ? sqrt(_5635 ? mad(_5618, _5618, _5635 ? mad(_5614, _5614, _5635 ? _5636 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
                    precise float _5662 = _5649 * _5661;
                    bool _5664 = _5661 == 0.0f;
                    precise float _5668 = _5654 * _5661;
                    precise float _5673 = _5659 * _5661;
                    precise float _5678 = _5098 - _3370;
                    precise float _5679 = (_5635 ? (((_5659 == 0.0f) || _5664) ? 0.0f : _5673) : 0.0f) - _5618;
                    precise float _5680 = (_5635 ? (((_5654 == 0.0f) || _5664) ? 0.0f : _5668) : 0.0f) - _5614;
                    precise float _5681 = (_5635 ? (((_5649 == 0.0f) || _5664) ? 0.0f : _5662) : 0.0f) - _5616;
                    uint _5682 = 224u + _3324;
                    uint _5690 = 228u + _3324;
                    float _5698 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_5690 < _3324) ? 228u : _5690), 2147483584u) >> 2u) * 4 + 0));
                    uint _5699 = 232u + _3324;
                    float _5707 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_5699 < _3324) ? 232u : _5699), 2147483584u) >> 2u) * 4 + 0));
                    precise float _5708 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_5682 < _3324) ? 224u : _5682), 2147483584u) >> 2u) * 4 + 0)) + _5678;
                    precise float _5709 = _5708 * _5698;
                    float _5714 = clamp(_5709, 0.0f, 1.0f);
                    precise float _5715 = _5707 * _5714;
                    float _5719 = _5715;
                    float _5720 = mad(_5719, _5680, _5614);
                    float _5721 = mad(_5719, _5681, _5616);
                    float _5722 = mad(_5719, _5679, _5618);
                    precise float _5724 = asfloat(_4808) - _5720;
                    precise float _5726 = asfloat(_4807) - _5721;
                    precise float _5728 = asfloat(_4809) - _5722;
                    _20390 = asuint(mad(_5726, _4261, _5721));
                    _20391 = asuint(mad(_5724, _4261, _5720));
                    _20392 = asuint(mad(_5728, _4261, _5722));
                }
                _5735 = _20390;
                _5736 = _20391;
                _5737 = _20392;
            }
            uint _5742 = (((_2807 << 8u) >> 8u) * 12616645u) + 1013904223u;
            precise float _5743 = _1452 * _1452;
            precise float _5744 = _1430 * _1430;
            precise float _5745 = _1543 * _1543;
            uint _5748 = ((_5742 << 8u) >> 8u) * 12616645u;
            uint _5751 = _5748 + 1013904223u;
            uint _5758 = (12616645u * (((_5748 + 1289706101u) << 8u) >> 8u)) + 1013904223u;
            precise float _5760 = 1.0f - asfloat(_3158);
            uint _5761 = asuint(_5760);
            float _5762 = mad(_1453, _1453, mad(_1451, _1451, _5743));
            float _5763 = mad(_1431, _1431, mad(_1429, _1429, _5744));
            float _5764 = mad(_1544, _1544, mad(_1542, _1542, _5745));
            uint _5768 = (_5758 << 8u) >> 8u;
            uint _5770 = (((_5751 << 8u) >> 8u) * _5768) + _5742;
            uint _5771 = 280u + _3324;
            float _5779 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_5771 < _3324) ? 280u : _5771), 2147483584u) >> 2u) * 4 + 0));
            uint _5780 = _2754 * 80u;
            uint _5781 = _5780 + 56u;
            uint _5783 = _5781 + _3276;
            uint _5787 = min(((_5783 < _3276) ? _5781 : _5783), 2147483584u) >> 2u;
            float3 _5797 = asfloat(heap_ByteAddressBuffer(_3264).Load3(_5787 * 4 + 0));
            float _5800 = _5797.z;
            uint _5802 = _5780 + 68u;
            uint _5804 = _5802 + _3276;
            uint _5808 = min(((_5804 < _3276) ? _5802 : _5804), 2147483584u) >> 2u;
            float3 _5818 = asfloat(heap_ByteAddressBuffer(_3264).Load3(_5808 * 4 + 0));
            float _5819 = _5818.x;
            float _5821 = _5818.y;
            float _5822 = _5818.z;
            uint _5824 = _5780 + _3276;
            uint _5832 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_5824 < _3276) ? _5780 : _5824), 2147483584u) >> 2u) * 4 + 0)));
            uint _5833 = _5780 + 44u;
            uint _5834 = _5833 + _3276;
            uint _5838 = min(((_5834 < _3276) ? _5833 : _5834), 2147483584u) >> 2u;
            float3 _5848 = asfloat(heap_ByteAddressBuffer(_3264).Load3(_5838 * 4 + 0));
            float _5849 = _5848.x;
            float _5850 = _5848.y;
            float _5851 = _5848.z;
            uint _5852 = _5780 + 12u;
            uint _5853 = _5852 + _3276;
            uint _5861 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_5853 < _3276) ? _5852 : _5853), 2147483584u) >> 2u) * 4 + 0)));
            uint _5862 = _5780 + 16u;
            uint _5863 = _5862 + _3276;
            uint _5871 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_5863 < _3276) ? _5862 : _5863), 2147483584u) >> 2u) * 4 + 0)));
            uint _5872 = _5780 + 20u;
            uint _5873 = _5872 + _3276;
            uint _5881 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_5873 < _3276) ? _5872 : _5873), 2147483584u) >> 2u) * 4 + 0)));
            uint _5882 = _5780 + 24u;
            uint _5883 = _5882 + _3276;
            uint _5891 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_5883 < _3276) ? _5882 : _5883), 2147483584u) >> 2u) * 4 + 0)));
            uint _5892 = _5780 + 28u;
            uint _5894 = _5892 + _3276;
            float _5901 = asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_5894 < _3276) ? _5892 : _5894), 2147483584u) >> 2u) * 4 + 0));
            uint _5902 = _5780 + 32u;
            uint _5903 = _5902 + _3276;
            uint _5907 = min(((_5903 < _3276) ? _5902 : _5903), 2147483584u) >> 2u;
            float3 _5917 = asfloat(heap_ByteAddressBuffer(_3264).Load3(_5907 * 4 + 0));
            float _5918 = _5917.x;
            float _5919 = _5917.y;
            float _5920 = _5917.z;
            uint _5922 = (_5770 << 8u) >> 8u;
            uint _5924 = (_5922 * _5768) + _5751;
            float _5926 = rsqrt(_5762);
            bool _5927 = 0.0f < _5762;
            bool _5928 = 0.0f < _5763;
            uint _5932 = (_5922 * ((_5924 << 8u) >> 8u)) + _5758;
            float _5935 = rsqrt(_5763);
            float _5936 = asfloat(_5735);
            precise float _5937 = _5779 * _5936;
            bool _5938 = _5779 == 0.0f;
            float _5941 = (_5938 || (_5936 == 0.0f)) ? 0.0f : _5937;
            uint _5942 = _5932 >> 12u;
            uint _5943 = (_5924 >> 12u) ^ _5924;
            bool _5944 = 0.0f < _5764;
            float _5945 = rsqrt(_5764);
            float _5946 = asfloat(_5736);
            precise float _5947 = _5779 * _5946;
            float _5950 = (_5938 || (_5946 == 0.0f)) ? 0.0f : _5947;
            uint _5951 = _5942 ^ _5932;
            precise float _5952 = _5941 * _1451;
            bool _5953 = _5941 == 0.0f;
            bool _5954 = _1451 == 0.0f;
            precise float _5957 = _5941 * _1429;
            bool _5958 = _1429 == 0.0f;
            precise float _5961 = _5941 * _1542;
            bool _5962 = _1542 == 0.0f;
            float _5965 = asfloat(_5737);
            precise float _5966 = _5779 * _5965;
            float _5969 = (_5938 || (_5965 == 0.0f)) ? 0.0f : _5966;
            uint _5973 = (_5951 << 8u) >> 8u;
            uint _5975 = (((_5943 << 8u) >> 8u) * _5973) + ((_5770 >> 12u) ^ _5770);
            uint _5980 = (_5975 << 8u) >> 8u;
            uint _5982 = (_5980 * _5973) + _5943;
            float _5985 = mad(_1431, _5969, mad(_1430, _5950, (_5953 || _5958) ? 0.0f : _5957));
            float _5986 = mad(_1544, _5969, mad(_1543, _5950, (_5953 || _5962) ? 0.0f : _5961));
            float _5987 = mad(_1453, _5969, mad(_1452, _5950, (_5953 || _5954) ? 0.0f : _5952));
            float _5993 = float(16777215u & _5975);
            precise float _5994 = _5935 * _5985;
            bool _5995 = _5935 == 0.0f;
            uint _5999 = asuint((_5995 || (_5985 == 0.0f)) ? 0.0f : _5994);
            precise float _6000 = _5945 * _5986;
            bool _6001 = _5945 == 0.0f;
            uint _6005 = asuint((_6001 || (_5986 == 0.0f)) ? 0.0f : _6000);
            float _6007 = float(16777215u & _5982);
            precise float _6008 = 5.9604644775390625e-08f * _5993;
            uint _6013 = _5928 ? _5999 : 0u;
            uint _6014 = _5944 ? _6005 : 0u;
            float _6015 = float(16777215u & ((_5980 * ((_5982 << 8u) >> 8u)) + _5951));
            precise float _6017 = _2182 - _5797.y;
            precise float _6018 = _2141 - _5797.x;
            precise float _6020 = _5926 * _5987;
            bool _6021 = _5926 == 0.0f;
            uint _6025 = asuint((_6021 || (_5987 == 0.0f)) ? 0.0f : _6020);
            precise float _6026 = 5.9604644775390625e-08f * _6007;
            uint _6031 = (_5832 << 24u) >> 24u;
            bool _6032 = _6031 == 0u;
            precise float _6033 = _6017 * _5821;
            precise float _6038 = _2221 - _5800;
            uint _6040 = _5927 ? _6025 : 0u;
            precise float _6041 = 5.9604644775390625e-08f * _6015;
            uint _6044 = asuint(_6041);
            float _6047 = clamp(mad(_6038, _5822, mad(_6018, _5819, _6033)), 0.0f, 1.0f);
            uint _6073;
            uint _6074;
            uint _6075;
            uint _6076;
            uint _6077;
            uint _6079;
            uint _6081;
            uint _6083;
            uint _6084;
            uint _6086;
            uint _6088;
            uint _6090;
            uint _6091;
            uint _6092;
            uint _6093;
            uint _6094;
            uint _6095;
            if (_6032)
            {
                float _6048 = asfloat(_6040);
                precise float _6049 = _6048 * _6048;
                float _6050 = asfloat(_6013);
                float _6052 = asfloat(_6014);
                float _6053 = mad(_6052, _6052, mad(_6050, _6050, _6049));
                float _6054 = rsqrt(_6053);
                precise float _6057 = _6052 * _6054;
                bool _6059 = _6054 == 0.0f;
                precise float _6063 = _6050 * _6054;
                precise float _6068 = _6048 * _6054;
                _6073 = 0u;
                _6074 = 0u;
                _6075 = 0u;
                _6076 = 260u;
                _6077 = 261u;
                _6079 = 262u;
                _6081 = 263u;
                _6083 = 268u;
                _6084 = 269u;
                _6086 = 270u;
                _6088 = 271u;
                _6090 = asuint(sqrt(_6053));
                _6091 = asuint(((_6052 == 0.0f) || _6059) ? 0.0f : _6057);
                _6092 = asuint(((_6050 == 0.0f) || _6059) ? 0.0f : _6063);
                _6093 = asuint(((_6048 == 0.0f) || _6059) ? 0.0f : _6068);
                _6094 = 1065353216u;
                _6095 = _6044;
            }
            else
            {
                _6073 = _3158;
                _6074 = asuint(_6015);
                _6075 = asuint(_6038);
                _6076 = asuint(_6018);
                _6077 = _6025;
                _6079 = asuint(_5800);
                _6081 = asuint(_5819);
                _6083 = asuint(_5822);
                _6084 = _5999;
                _6086 = _6005;
                _6088 = _5942;
                _6090 = 0u;
                _6091 = _6014;
                _6092 = _6013;
                _6093 = _6040;
                _6094 = 0u;
                _6095 = 0u;
            }
            uint _6888;
            uint _6889;
            uint _6890;
            uint _6891;
            uint _6892;
            uint _6893;
            uint _6894;
            uint _6895;
            uint _6896;
            uint _6897;
            uint _6898;
            uint _6899;
            uint _6900;
            uint _6901;
            uint _6902;
            uint _6903;
            uint _6904;
            uint _6905;
            uint _6906;
            uint _6907;
            uint _6908;
            uint _6909;
            uint _6910;
            uint _6911;
            uint _6912;
            bool _20086;
            bool _20475;
            if (_6032)
            {
                _6888 = _6073;
                _6889 = _6074;
                _6890 = _6075;
                _6891 = _6076;
                _6892 = _6077;
                _6893 = _6079;
                _6894 = _6081;
                _6895 = _6083;
                _6896 = _6084;
                _6897 = _6086;
                _6898 = _6088;
                _6899 = _6090;
                _6900 = _6091;
                _6901 = _6092;
                _6902 = _6093;
                _6903 = _6094;
                _6904 = 0u;
                _6905 = 0u;
                _6906 = _6094;
                _6907 = 0u;
                _6908 = 0u;
                _6909 = 0u;
                _6910 = 0u;
                _6911 = _6094;
                _6912 = _6095;
                _20475 = false;
                _20086 = true;
            }
            else
            {
                float _6096 = asfloat(_6093);
                precise float _6097 = _6096 * _6096;
                uint _6101 = asuint(spvUnpackHalf2x16(_5861 & 65535u).x);
                float _6102 = asfloat(_6092);
                float _6104 = asfloat(_6091);
                float _6105 = mad(_6104, _6104, mad(_6102, _6102, _6097));
                float _6106 = rsqrt(_6105);
                uint _6107 = _5780 + 4u;
                uint _6108 = _6107 + _3276;
                uint _6112 = min(((_6108 < _3276) ? _6107 : _6108), 2147483584u) >> 2u;
                float2 _6119 = asfloat(heap_ByteAddressBuffer(_3264).Load2(_6112 * 4 + 0));
                uint _6121 = asuint(_6119.x);
                uint _6123 = asuint(_6119.y);
                float _6124 = sqrt(_6105);
                precise float _6126 = _6104 * _6106;
                bool _6128 = _6106 == 0.0f;
                uint _6131 = asuint(((_6104 == 0.0f) || _6128) ? 0.0f : _6126);
                precise float _6132 = _6102 * _6106;
                uint _6136 = asuint(((_6102 == 0.0f) || _6128) ? 0.0f : _6132);
                precise float _6137 = _6096 * _6106;
                uint _6141 = asuint(((_6096 == 0.0f) || _6128) ? 0.0f : _6137);
                bool _6142 = 9.9999997473787516355514526367188e-05f < _6124;
                uint _6148;
                uint _6150;
                uint _6152;
                uint _6156;
                uint _6158;
                uint _6160;
                uint _6162;
                uint _6164;
                uint _6166;
                uint _6168;
                uint _6170;
                uint _6172;
                uint _6174;
                uint _6154;
                bool _20088;
                bool _20474;
                uint _6143 = 0u;
                uint _6145 = 0u;
                uint _6147 = 0u;
                uint _6149 = 0u;
                uint _6151 = 0u;
                uint _6153 = _6121;
                uint _6155 = 1065353216u;
                uint _6157 = 0u;
                uint _6159 = 0u;
                uint _6161 = 1065353216u;
                uint _6163 = 0u;
                uint _6165 = 0u;
                uint _6167 = 0u;
                uint _6169 = 0u;
                uint _6171 = 1065353216u;
                uint _6173 = _6044;
                uint _6146;
                uint _6175;
                uint _6185;
                uint _6195;
                uint _6205;
                uint _6215;
                uint _6225;
                float _6234;
                float _6251;
                float _6252;
                float _6253;
                float _6270;
                float _6271;
                float _6272;
                bool _6273;
                for (;;)
                {
                    _6175 = 255u & _6153;
                    _6146 = _6145 + 1u;
                    uint _6176 = _6175 * 80u;
                    uint _6177 = _6176 + _3276;
                    _6185 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_6177 < _3276) ? _6176 : _6177), 2147483584u) >> 2u) * 4 + 0)));
                    uint _6186 = _6176 + 12u;
                    uint _6187 = _6186 + _3276;
                    _6195 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_6187 < _3276) ? _6186 : _6187), 2147483584u) >> 2u) * 4 + 0)));
                    uint _6196 = _6176 + 16u;
                    uint _6197 = _6196 + _3276;
                    _6205 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_6197 < _3276) ? _6196 : _6197), 2147483584u) >> 2u) * 4 + 0)));
                    uint _6206 = _6176 + 20u;
                    uint _6207 = _6206 + _3276;
                    _6215 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_6207 < _3276) ? _6206 : _6207), 2147483584u) >> 2u) * 4 + 0)));
                    uint _6216 = _6176 + 24u;
                    uint _6217 = _6216 + _3276;
                    _6225 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_6217 < _3276) ? _6216 : _6217), 2147483584u) >> 2u) * 4 + 0)));
                    uint _6226 = _6176 + 28u;
                    uint _6227 = _6226 + _3276;
                    _6234 = asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_6227 < _3276) ? _6226 : _6227), 2147483584u) >> 2u) * 4 + 0));
                    uint _6235 = _6176 + 32u;
                    uint _6236 = _6235 + _3276;
                    uint _6240 = min(((_6236 < _3276) ? _6235 : _6236), 2147483584u) >> 2u;
                    float3 _6250 = asfloat(heap_ByteAddressBuffer(_3264).Load3(_6240 * 4 + 0));
                    _6251 = _6250.x;
                    _6252 = _6250.y;
                    _6253 = _6250.z;
                    uint _6254 = _6176 + 44u;
                    uint _6255 = _6254 + _3276;
                    uint _6259 = min(((_6255 < _3276) ? _6254 : _6255), 2147483584u) >> 2u;
                    float3 _6269 = asfloat(heap_ByteAddressBuffer(_3264).Load3(_6259 * 4 + 0));
                    _6270 = _6269.x;
                    _6271 = _6269.y;
                    _6272 = _6269.z;
                    _6273 = int(_6146) < int(_6031);
                    uint _6293;
                    if (_6273)
                    {
                        uint _6276 = (_6146 == 4u) ? _6123 : (_6153 >> 8u);
                        uint _6279 = ((255u & _6276) * 80u) + 12u;
                        uint _6280 = _6279 + _3276;
                        _6154 = _6276;
                        _6293 = asuint(spvUnpackHalf2x16(asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_6280 < _3276) ? _6279 : _6280), 2147483584u) >> 2u) * 4 + 0))) & 65535u).x);
                    }
                    else
                    {
                        _6154 = _6153;
                        _6293 = _6101;
                    }
                    float2 _6296 = spvUnpackHalf2x16((_6185 >> 16u) & 65535u);
                    float _6297 = _6296.x;
                    uint _6298 = asuint(_6297);
                    float _6305 = mad(spvUnpackHalf2x16(_6195 >> 16u).x, asfloat(_3251), 0.0f);
                    uint _6314 = 28u & (_6185 >> 6u);
                    precise float _6317 = 1.0f / ((((953267991u | _6298) & 2147483647u) == 0u) ? asfloat(953267991u & _6298) : max(9.9999997473787516355514526367188e-05f, _6297));
                    uint _6327 = ((_6314 + 32356u) - 32260u) >> 2u;
                    uint _6335 = ((_6314 + 32324u) - 32260u) >> 2u;
                    uint _6341 = ((_6314 + 32292u) - 32260u) >> 2u;
                    uint _6347 = ((_6314 + 32260u) - 32260u) >> 2u;
                    float _6352 = asfloat(_6293);
                    precise float _6353 = _6352 * _6352;
                    float _6356 = mad(_6353, asfloat(_102[(_6327 > 78u) ? 78u : _6327]), asfloat(_102[(_6335 > 78u) ? 78u : _6335]));
                    precise float _6357 = _6356 * _6352;
                    float _6361 = _6357;
                    precise float _6367 = (-0.0f) - spvUnpackHalf2x16(_6205).x;
                    float _6369 = mad(_6124, 1.0f, _6367);
                    precise float _6370 = _6361 * _6317;
                    float _6374 = ((_6361 == 0.0f) || (_6317 == 0.0f)) ? 0.0f : _6370;
                    precise float _6375 = 1.0f / mad(spvUnpackHalf2x16(_6205 >> 16u).x, 1.0f, _6367);
                    precise float _6376 = _6369 * _6375;
                    float4 _6398 = heap_Texture1D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_144 + 352u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(((_6369 == 0.0f) || (_6375 == 0.0f)) ? 0.0f : _6376, 0.0f, 1.0f), 0.0f);
                    float _6399 = _6398.x;
                    uint _6409 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 1760u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                    bool _6411 = (_6409 >> 31u) != 0u;
                    uint _6414 = min((_6411 ? 606783u : _6409), 999999u);
                    uint _6424 = _6411 ? (_6409 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_6409, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                    uint _6425 = 1544u + _6424;
                    float _6433 = asfloat(heap_ByteAddressBuffer(_6414).Load<uint>((min(((_6425 < _6424) ? 1544u : _6425), 2147483584u) >> 2u) * 4 + 0));
                    precise float _6434 = _6305 * _6399;
                    float _6438 = ((_6305 == 0.0f) || (_6399 == 0.0f)) ? 0.0f : _6434;
                    float2 _6442 = spvUnpackHalf2x16(_6225);
                    float _6443 = _6442.x;
                    precise float _6444 = (-0.0f) - _6443;
                    precise float _6446 = _6438 * _6234;
                    float _6450 = ((_6438 == 0.0f) || (_6234 == 0.0f)) ? 0.0f : _6446;
                    precise float _6451 = _6433 * 0.15915493667125701904296875f;
                    float _6453 = _6451;
                    float _6454 = mad(_6438, mad(spvUnpackHalf2x16(_6225 >> 16u).x, 1.0f, _6444), _6443);
                    uint _6458 = (12616645u * (((_6173 + _6175) << 8u) >> 8u)) + 1013904223u;
                    float _6461 = mad(spvUnpackHalf2x16(_6215).x, 0.00999999977648258209228515625f, 0.0f);
                    float _6466 = mad(spvUnpackHalf2x16(_6215 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                    uint _6470 = (12616645u * ((_6458 << 8u) >> 8u)) + 1013904223u;
                    precise float _6471 = _6461 * _6453;
                    bool _6473 = _6453 == 0.0f;
                    float _6475 = _6471;
                    precise float _6476 = _6466 * _6453;
                    float _6479 = _6476;
                    uint _6483 = (12616645u * ((_6470 << 8u) >> 8u)) + _6458;
                    uint _6489 = (12616645u * ((_6483 << 8u) >> 8u)) + _6470;
                    uint _6491 = (_6489 >> 12u) ^ _6489;
                    uint _6495 = (12616645u * ((_6491 << 8u) >> 8u)) + ((_6483 >> 12u) ^ _6483);
                    uint _6499 = (12616645u * ((_6495 << 8u) >> 8u)) + _6491;
                    uint _6505 = (_6495 >> 12u) ^ _6495;
                    precise float _6506 = float((16777215u & _6499) ^ (_6499 >> 12u)) + _6007;
                    uint _6511 = (12616645u * ((_6505 << 8u) >> 8u)) + 1013904223u;
                    precise float _6512 = 5.9604644775390625e-08f * _6506;
                    float _6514 = _6512;
                    uint _6519 = (12616645u * ((_6511 << 8u) >> 8u)) + 1013904223u;
                    precise float _6520 = float(16777215u & _6505) + _5993;
                    uint _6524 = (12616645u * ((_6519 << 8u) >> 8u)) + _6511;
                    precise float _6525 = 5.9604644775390625e-08f * _6520;
                    float _6527 = _6525;
                    uint _6533 = (12616645u * ((_6524 << 8u) >> 8u)) + _6519;
                    uint _6535 = (_6533 >> 12u) ^ _6533;
                    uint _6539 = (12616645u * ((_6535 << 8u) >> 8u)) + ((_6524 >> 12u) ^ _6524);
                    uint _6543 = (12616645u * ((_6539 << 8u) >> 8u)) + _6535;
                    float _6548 = mad(1.1920928955078125e-07f, float((16777215u & _6543) ^ (_6543 >> 12u)), -1.0f);
                    precise float _6551 = _6548 * _6548;
                    _6174 = (_6539 >> 12u) ^ _6539;
                    float _6554 = mad(1.1920928955078125e-07f, float(16777215u & _6174), -1.0f);
                    float _6556 = rsqrt(mad(_6554, _6554, _6551));
                    precise float _6557 = _6554 * _6556;
                    bool _6559 = _6556 == 0.0f;
                    float _6561 = ((_6554 == 0.0f) || _6559) ? 0.0f : _6557;
                    precise float _6564 = _6548 * _6556;
                    float _6567 = ((_6548 == 0.0f) || _6559) ? 0.0f : _6564;
                    uint _6580 = min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3840u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                    uint _6583 = min(67u, 2047u);
                    float4 _6588 = heap_Texture2D_float4(_6580).SampleLevel(heap_sampler(_6583), float2(mad(_6479, _6561, _6527), mad(_6479, _6567, _6514)), 0.0f);
                    float4 _6592 = heap_Texture2D_float4(_6580).SampleLevel(heap_sampler(_6583), float2(mad(_6475, _6561, _6527), mad(_6475, _6567, _6514)), 0.0f);
                    float _6594 = _6592.x;
                    float _6595 = _6592.y;
                    precise float _6596 = _6588.x - _6594;
                    precise float _6597 = _6596 * 2.0f;
                    float _6599 = asfloat(_6169);
                    precise float _6600 = _6251 * _6599;
                    bool _6601 = _6251 == 0.0f;
                    bool _6602 = _6599 == 0.0f;
                    float _6605 = mad(_6597, _6438, mad(_6594, 2.0f, -1.0f));
                    float _6606 = asfloat(_6161);
                    precise float _6608 = _6605 * _6454;
                    bool _6610 = _6454 == 0.0f;
                    float _6613 = asfloat(_6171);
                    precise float _6614 = _6251 * _6613;
                    bool _6615 = _6613 == 0.0f;
                    float _6618 = asfloat(_6165);
                    precise float _6619 = _6251 * _6618;
                    bool _6620 = _6618 == 0.0f;
                    precise float _6623 = _6270 * _6613;
                    bool _6624 = _6270 == 0.0f;
                    float _6627 = asfloat(_6159);
                    float _6628 = mad(_6253, _6627, mad(_6252, _6606, (_6601 || _6602) ? 0.0f : _6600));
                    float _6629 = asfloat(_6167);
                    float _6631 = asfloat(_6157);
                    precise float _6633 = _6270 * _6599;
                    precise float _6636 = _6270 * _6618;
                    float _6640 = asfloat(_6163);
                    float _6641 = mad(_6253, _6640, mad(_6252, _6629, (_6601 || _6615) ? 0.0f : _6614));
                    float _6642 = asfloat(_6155);
                    float _6643 = mad(_6253, _6642, mad(_6252, _6631, (_6601 || _6620) ? 0.0f : _6619));
                    float _6646 = mad(_6272, _6640, mad(_6271, _6629, (_6624 || _6615) ? 0.0f : _6623));
                    float _6649 = mad(_6272, _6627, mad(_6271, _6606, (_6624 || _6602) ? 0.0f : _6633));
                    float _6650 = mad(_6272, _6642, mad(_6271, _6631, (_6624 || _6620) ? 0.0f : _6636));
                    precise float _6652 = _6353 * _6353;
                    float _6653 = asfloat(_102[(_6347 > 78u) ? 78u : _6347]);
                    precise float _6654 = _6353 * _6653;
                    precise float _6659 = _6649 * _6643;
                    bool _6660 = _6649 == 0.0f;
                    bool _6661 = _6643 == 0.0f;
                    precise float _6664 = _6650 * _6641;
                    bool _6665 = _6650 == 0.0f;
                    bool _6666 = _6641 == 0.0f;
                    float _6669 = asfloat(_6142 ? _6136 : 0u);
                    precise float _6670 = _6628 * _6669;
                    bool _6671 = _6628 == 0.0f;
                    bool _6672 = _6669 == 0.0f;
                    precise float _6675 = _6649 * _6669;
                    float _6679 = mad(asfloat(_102[(_6341 > 78u) ? 78u : _6341]), _6652, _6654);
                    precise float _6680 = _6646 * _6628;
                    bool _6681 = _6646 == 0.0f;
                    precise float _6684 = (-0.0f) - ((_6665 || _6666) ? 0.0f : _6664);
                    float _6685 = mad(_6646, _6643, _6684);
                    float _6686 = asfloat(_6142 ? _6141 : 0u);
                    float _6690 = asfloat(_6142 ? _6131 : 0u);
                    float _6693 = mad(mad(_6643, _6690, mad(_6641, _6686, (_6671 || _6672) ? 0.0f : _6670)), _6450, ((_6605 == 0.0f) || _6610) ? 0.0f : _6608);
                    precise float _6694 = _6374 * _6693;
                    bool _6695 = _6374 == 0.0f;
                    bool _6696 = _6693 == 0.0f;
                    float _6698 = (_6695 || _6696) ? 0.0f : _6694;
                    precise float _6699 = _6679 * _6693;
                    bool _6700 = _6679 == 0.0f;
                    float _6702 = (_6700 || _6696) ? 0.0f : _6699;
                    float _6703 = mad(_6698, _6698, 1.0f);
                    precise float _6704 = 1.0f / _6698;
                    precise float _6707 = _6702 * _6641;
                    bool _6708 = _6702 == 0.0f;
                    float _6712 = rsqrt(_6703);
                    precise float _6713 = _6588.y - _6595;
                    precise float _6714 = _6713 * 2.0f;
                    precise float _6715 = _6702 * _6704;
                    float _6718 = (_6708 || (_6704 == 0.0f)) ? 0.0f : _6715;
                    precise float _6719 = (-1.0f) + sqrt(_6703);
                    float _6720 = mad(_6714, _6438, mad(_6595, 2.0f, -1.0f));
                    precise float _6721 = _6718 * _6719;
                    precise float _6727 = _6720 * _6454;
                    float _6732 = mad(mad(_6650, _6690, mad(_6646, _6686, (_6660 || _6672) ? 0.0f : _6675)), _6450, ((_6720 == 0.0f) || _6610) ? 0.0f : _6727);
                    precise float _6733 = _6702 * _6628;
                    precise float _6736 = _6702 * _6643;
                    precise float _6739 = _6374 * _6732;
                    bool _6740 = _6732 == 0.0f;
                    float _6742 = (_6695 || _6740) ? 0.0f : _6739;
                    precise float _6743 = _6679 * _6732;
                    float _6745 = (_6700 || _6740) ? 0.0f : _6743;
                    precise float _6746 = (-0.0f) - ((_6660 || _6661) ? 0.0f : _6659);
                    float _6747 = mad(_6650, _6628, _6746);
                    float _6748 = asfloat((0.001000000047497451305389404296875f < abs(_6698)) ? asuint(((_6718 == 0.0f) || (_6719 == 0.0f)) ? 0.0f : _6721) : 0u);
                    precise float _6749 = (-0.0f) - ((_6708 || _6671) ? 0.0f : _6733);
                    float _6750 = mad(_6748, _6685, _6749);
                    precise float _6751 = (-0.0f) - ((_6681 || _6671) ? 0.0f : _6680);
                    float _6752 = mad(_6649, _6641, _6751);
                    float _6753 = mad(_6742, _6742, 1.0f);
                    precise float _6756 = (-0.0f) - ((_6708 || _6666) ? 0.0f : _6707);
                    float _6757 = mad(_6748, _6747, _6756);
                    precise float _6758 = 1.0f / _6742;
                    precise float _6759 = _6750 * _6712;
                    bool _6761 = _6712 == 0.0f;
                    precise float _6764 = _6745 * _6646;
                    bool _6765 = _6745 == 0.0f;
                    precise float _6768 = (-0.0f) - ((_6708 || _6661) ? 0.0f : _6736);
                    float _6769 = mad(_6748, _6752, _6768);
                    precise float _6770 = _6757 * _6712;
                    precise float _6775 = _6769 * _6712;
                    precise float _6779 = _6745 * _6758;
                    float _6782 = (_6765 || (_6758 == 0.0f)) ? 0.0f : _6779;
                    float _6783 = rsqrt(_6753);
                    precise float _6784 = (-1.0f) + sqrt(_6753);
                    precise float _6785 = _6782 * _6784;
                    precise float _6791 = (-0.0f) - _6742;
                    float _6792 = mad(_6747, _6791, _6646);
                    float _6794 = asfloat((0.001000000047497451305389404296875f < abs(_6742)) ? asuint(((_6782 == 0.0f) || (_6784 == 0.0f)) ? 0.0f : _6785) : 0u);
                    precise float _6795 = (-0.0f) - ((_6765 || _6681) ? 0.0f : _6764);
                    precise float _6797 = (-0.0f) - mad(_6794, _6747, _6795);
                    precise float _6798 = (-0.0f) - (((_6757 == 0.0f) || _6761) ? 0.0f : _6770);
                    float _6801 = mad(_6685, _6791, _6649);
                    precise float _6802 = (-0.0f) - _6698;
                    float _6803 = mad(_6802, _6747, _6641);
                    float _6804 = asfloat((_6145 == 0u) ? _5761 : 1065353216u);
                    _6152 = asuint(mad(mad(_6797, _6783, _6798), _6804, asfloat(_6151)));
                    float _6807 = mad(_6742, _6646, mad(_6698, _6641, _6747));
                    precise float _6810 = _6801 * _6801;
                    float _6811 = mad(_6742, _6649, mad(_6698, _6628, _6685));
                    float _6812 = mad(_6742, _6650, mad(_6698, _6643, _6752));
                    precise float _6814 = _6811 * _6811;
                    float _6817 = rsqrt(mad(_6812, _6812, mad(_6807, _6807, _6814)));
                    precise float _6818 = _6817 * _6807;
                    bool _6819 = _6817 == 0.0f;
                    _6164 = asuint((_6819 || (_6807 == 0.0f)) ? 0.0f : _6818);
                    precise float _6823 = _6817 * _6811;
                    _6160 = asuint((_6819 || (_6811 == 0.0f)) ? 0.0f : _6823);
                    float _6827 = mad(_6752, _6791, _6650);
                    precise float _6828 = _6817 * _6812;
                    _6156 = asuint((_6819 || (_6812 == 0.0f)) ? 0.0f : _6828);
                    precise float _6832 = _6745 * _6650;
                    precise float _6836 = (-0.0f) - ((_6765 || _6665) ? 0.0f : _6832);
                    float _6838 = rsqrt(mad(_6827, _6827, mad(_6792, _6792, _6810)));
                    precise float _6839 = (-0.0f) - mad(_6794, _6752, _6836);
                    precise float _6840 = (-0.0f) - (((_6769 == 0.0f) || _6761) ? 0.0f : _6775);
                    _6148 = asuint(mad(mad(_6839, _6783, _6840), _6804, asfloat(_6147)));
                    precise float _6844 = _6838 * _6792;
                    bool _6845 = _6838 == 0.0f;
                    _6168 = asuint((_6845 || (_6792 == 0.0f)) ? 0.0f : _6844);
                    float _6849 = mad(_6685, _6802, _6628);
                    precise float _6850 = _6838 * _6801;
                    _6162 = asuint((_6845 || (_6801 == 0.0f)) ? 0.0f : _6850);
                    precise float _6854 = _6838 * _6827;
                    _6158 = asuint((_6845 || (_6827 == 0.0f)) ? 0.0f : _6854);
                    float _6858 = mad(_6752, _6802, _6643);
                    precise float _6859 = _6849 * _6849;
                    float _6862 = rsqrt(mad(_6858, _6858, mad(_6803, _6803, _6859)));
                    precise float _6863 = _6862 * _6803;
                    bool _6864 = _6862 == 0.0f;
                    _6172 = asuint((_6864 || (_6803 == 0.0f)) ? 0.0f : _6863);
                    precise float _6868 = _6745 * _6649;
                    precise float _6871 = _6862 * _6849;
                    _6170 = asuint((_6864 || (_6849 == 0.0f)) ? 0.0f : _6871);
                    precise float _6875 = _6862 * _6858;
                    _6166 = asuint((_6864 || (_6858 == 0.0f)) ? 0.0f : _6875);
                    precise float _6879 = (-0.0f) - ((_6765 || _6660) ? 0.0f : _6868);
                    precise float _6881 = (-0.0f) - mad(_6794, _6685, _6879);
                    precise float _6882 = (-0.0f) - (((_6750 == 0.0f) || _6761) ? 0.0f : _6759);
                    _6150 = asuint(mad(mad(_6881, _6783, _6882), _6804, asfloat(_6149)));
                    if (_6146 == _6031)
                    {
                        _20474 = false;
                        _20088 = true;
                        break;
                    }
                    else
                    {
                        uint _6144 = _6143 + 1u;
                        if (_6144 < 1048576u)
                        {
                            _6143 = _6144;
                            _6145 = _6146;
                            _6147 = _6148;
                            _6149 = _6150;
                            _6151 = _6152;
                            _6153 = _6154;
                            _6155 = _6156;
                            _6157 = _6158;
                            _6159 = _6160;
                            _6161 = _6162;
                            _6163 = _6164;
                            _6165 = _6166;
                            _6167 = _6168;
                            _6169 = _6170;
                            _6171 = _6172;
                            _6173 = _6174;
                            continue;
                        }
                        else
                        {
                            _20474 = true;
                            _20088 = false;
                            break;
                        }
                    }
                }
                uint _20365;
                uint _20366;
                uint _20367;
                uint _20368;
                uint _20369;
                uint _20370;
                uint _20371;
                uint _20372;
                uint _20373;
                uint _20374;
                uint _20375;
                uint _20376;
                uint _20377;
                uint _20378;
                uint _20379;
                uint _20380;
                uint _20381;
                uint _20382;
                uint _20383;
                uint _20384;
                uint _20385;
                uint _20386;
                uint _20387;
                uint _20388;
                uint _20389;
                bool _20481;
                if (_20088)
                {
                    _20365 = _6148;
                    _20366 = _6150;
                    _20367 = _6152;
                    _20368 = 260u;
                    _20369 = 261u;
                    _20370 = 262u;
                    _20371 = 263u;
                    _20372 = 268u;
                    _20373 = 269u;
                    _20374 = 270u;
                    _20375 = 271u;
                    _20376 = asuint(_6124);
                    _20377 = _6131;
                    _20378 = _6136;
                    _20379 = _6141;
                    _20380 = _6156;
                    _20381 = _6158;
                    _20382 = _6160;
                    _20383 = _6162;
                    _20384 = _6164;
                    _20385 = _6166;
                    _20386 = _6168;
                    _20387 = _6170;
                    _20388 = _6172;
                    _20389 = _6174;
                    _20481 = true;
                }
                else
                {
                    _20365 = _2874;
                    _20366 = _2874;
                    _20367 = _2874;
                    _20368 = _2874;
                    _20369 = _2874;
                    _20370 = _2874;
                    _20371 = _2874;
                    _20372 = _2874;
                    _20373 = _2874;
                    _20374 = _2874;
                    _20375 = _2874;
                    _20376 = _2874;
                    _20377 = _2874;
                    _20378 = _2874;
                    _20379 = _2874;
                    _20380 = _2874;
                    _20381 = _2874;
                    _20382 = _2874;
                    _20383 = _2874;
                    _20384 = _2874;
                    _20385 = _2874;
                    _20386 = _2874;
                    _20387 = _2874;
                    _20388 = _2874;
                    _20389 = _2874;
                    _20481 = false;
                }
                _6888 = _20365;
                _6889 = _20366;
                _6890 = _20367;
                _6891 = _20368;
                _6892 = _20369;
                _6893 = _20370;
                _6894 = _20371;
                _6895 = _20372;
                _6896 = _20373;
                _6897 = _20374;
                _6898 = _20375;
                _6899 = _20376;
                _6900 = _20377;
                _6901 = _20378;
                _6902 = _20379;
                _6903 = _20380;
                _6904 = _20381;
                _6905 = _20382;
                _6906 = _20383;
                _6907 = _20384;
                _6908 = _20385;
                _6909 = _20386;
                _6910 = _20387;
                _6911 = _20388;
                _6912 = _20389;
                _20475 = _20474;
                _20086 = _20481;
            }
            uint _20284;
            uint _20285;
            uint _20286;
            uint _20287;
            uint _20288;
            uint _20289;
            uint _20290;
            uint _20291;
            uint _20292;
            uint _20293;
            uint _20294;
            uint _20295;
            uint _20296;
            uint _20297;
            bool _20480;
            if (_20086)
            {
                float _6914 = asfloat(_6899);
                precise float _6917 = (-0.0f) - spvUnpackHalf2x16(_5871).x;
                float _6918 = mad(_6914, 1.0f, _6917);
                uint _6919 = _6032 ? _5761 : 1065353216u;
                uint _6923 = (12616645u * (((_6912 + _2754) << 8u) >> 8u)) + 1013904223u;
                uint _6927 = (12616645u * ((_6923 << 8u) >> 8u)) + 1013904223u;
                uint _6931 = (12616645u * ((_6927 << 8u) >> 8u)) + _6923;
                uint _6935 = (12616645u * ((_6931 << 8u) >> 8u)) + _6927;
                uint _6939 = (_6935 >> 12u) ^ _6935;
                uint _6943 = (12616645u * ((_6939 << 8u) >> 8u)) + ((_6931 >> 12u) ^ _6931);
                uint _6948 = (12616645u * ((_6943 << 8u) >> 8u)) + _6939;
                uint _6949 = (_6943 >> 12u) ^ _6943;
                float2 _6952 = spvUnpackHalf2x16((_5832 >> 16u) & 65535u);
                float _6953 = _6952.x;
                uint _6954 = asuint(_6953);
                uint _6958 = (12616645u * ((_6949 << 8u) >> 8u)) + 1013904223u;
                uint _6962 = (12616645u * ((_6958 << 8u) >> 8u)) + 1013904223u;
                uint _6966 = (12616645u * ((_6962 << 8u) >> 8u)) + _6958;
                uint _6970 = (12616645u * ((_6966 << 8u) >> 8u)) + _6962;
                uint _6974 = (_6970 >> 12u) ^ _6970;
                uint _6983 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 1760u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _6985 = (_6983 >> 31u) != 0u;
                uint _6988 = min((_6985 ? 606783u : _6983), 999999u);
                uint _6998 = _6985 ? (_6983 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_6983, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _6999 = 1544u + _6998;
                float _7006 = asfloat(heap_ByteAddressBuffer(_6988).Load<uint>((min(((_6999 < _6998) ? 1544u : _6999), 2147483584u) >> 2u) * 4 + 0));
                uint _7010 = (12616645u * ((_6974 << 8u) >> 8u)) + ((_6966 >> 12u) ^ _6966);
                uint _7014 = (12616645u * ((_7010 << 8u) >> 8u)) + _6974;
                float _7025 = mad(1.1920928955078125e-07f, float((16777215u & _7010) ^ (_7010 >> 12u)), -1.0f);
                uint _7026 = asuint(_7025);
                float _7028 = mad(1.1920928955078125e-07f, float((16777215u & _7014) ^ (_7014 >> 12u)), -1.0f);
                float _7036 = mad(spvUnpackHalf2x16(_5881).x, 0.00999999977648258209228515625f, 0.0f);
                precise float _7038 = _7028 * _7028;
                precise float _7039 = 1.0f / mad(spvUnpackHalf2x16(_5871 >> 16u).x, 1.0f, _6917);
                float _7043 = mad(spvUnpackHalf2x16(_5881 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                precise float _7044 = _7006 * 0.15915493667125701904296875f;
                float _7046 = _7044;
                float _7048 = rsqrt(mad(_7025, _7025, _7038));
                precise float _7050 = _7028 * _7048;
                bool _7052 = _7048 == 0.0f;
                float _7054 = ((_7028 == 0.0f) || _7052) ? 0.0f : _7050;
                precise float _7055 = _7025 * _7048;
                float _7058 = ((_7025 == 0.0f) || _7052) ? 0.0f : _7055;
                precise float _7059 = _6918 * _7039;
                float _7064 = clamp(((_6918 == 0.0f) || (_7039 == 0.0f)) ? 0.0f : _7059, 0.0f, 1.0f);
                uint _7065 = 0u;
                uint _7067 = _7026;
                uint _7066;
                uint _7068;
                uint64_t _7080;
                uint64_t _7089;
                uint _7101;
                uint _7104;
                bool _7114;
                for (;;)
                {
                    uint _7069 = WaveReadLaneFirst(_6891);
                    uint _7070 = WaveReadLaneFirst(_6892);
                    uint _7071 = WaveReadLaneFirst(_6893);
                    uint _7072 = WaveReadLaneFirst(_6894);
                    _7080 = uint64_t(_6891) | (uint64_t(_6892) << 32ull);
                    bool _7081 = (uint64_t(_7069) | (uint64_t(_7070) << 32ull)) == _7080;
                    _7089 = uint64_t(_6893) | (uint64_t(_6894) << 32ull);
                    bool _7090 = (uint64_t(_7071) | (uint64_t(_7072) << 32ull)) == _7089;
                    _7101 = min(asuint(asfloat(table_lists.Load<uint>((min((((_144 + 352u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                    _7104 = min(65u, 2047u);
                    _7068 = (_7090 && _7081) ? asuint(heap_Texture1D_float4(_7101).SampleLevel(heap_sampler(_7104), _7064, 0.0f).x) : _7067;
                    _7066 = _7065 + 1u;
                    _7114 = (_7090 ? (!_7081) : true) && (_7066 < 1048576u);
                    if (_7114)
                    {
                        _7065 = _7066;
                        _7067 = _7068;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                precise float _7115 = float(16777215u & _6949) + _5993;
                precise float _7116 = float((16777215u & _6948) ^ (_6948 >> 12u)) + _6007;
                uint _7117 = asuint(_7116);
                float _7121 = asfloat(_3251);
                float _7122 = mad(spvUnpackHalf2x16(_5861 >> 16u).x, _7121, 0.0f);
                precise float _7123 = _7036 * _7046;
                bool _7125 = _7046 == 0.0f;
                float _7127 = _7123;
                precise float _7128 = _7043 * _7046;
                float _7131 = _7128;
                uint _7132 = asuint(_7131);
                precise float _7133 = 5.9604644775390625e-08f * _7115;
                float _7135 = _7133;
                precise float _7136 = 5.9604644775390625e-08f * _7116;
                float _7138 = _7136;
                float _7139 = asfloat(_7068);
                precise float _7140 = _7122 * _7139;
                float _7144 = ((_7122 == 0.0f) || (_7139 == 0.0f)) ? 0.0f : _7140;
                float _7145 = mad(_7127, _7058, _7135);
                uint _7146 = asuint(_7145);
                float _7147 = mad(_7127, _7054, _7138);
                uint _7148 = asuint(_7147);
                float _7149 = mad(_7131, _7058, _7135);
                float _7150 = mad(_7131, _7054, _7138);
                uint _7151 = 0u;
                uint _7153 = _7132;
                uint _7155 = _7117;
                uint _7152;
                uint _7154;
                uint _7156;
                uint64_t _7168;
                uint64_t _7177;
                uint _7189;
                uint _7192;
                bool _7205;
                for (;;)
                {
                    uint _7157 = WaveReadLaneFirst(_6895);
                    uint _7158 = WaveReadLaneFirst(_6896);
                    uint _7159 = WaveReadLaneFirst(_6897);
                    uint _7160 = WaveReadLaneFirst(_6898);
                    _7168 = uint64_t(_6895) | (uint64_t(_6896) << 32ull);
                    bool _7169 = (uint64_t(_7157) | (uint64_t(_7158) << 32ull)) == _7168;
                    _7177 = uint64_t(_6897) | (uint64_t(_6898) << 32ull);
                    bool _7178 = (uint64_t(_7159) | (uint64_t(_7160) << 32ull)) == _7177;
                    bool _7179 = _7178 && _7169;
                    _7189 = min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3840u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                    _7192 = min(67u, 2047u);
                    float4 _7196 = heap_Texture2D_float4(_7189).SampleLevel(heap_sampler(_7192), float2(_7145, _7147), 0.0f);
                    _7154 = _7179 ? asuint(_7196.x) : _7153;
                    _7156 = _7179 ? asuint(_7196.y) : _7155;
                    _7152 = _7151 + 1u;
                    _7205 = (_7178 ? (!_7169) : true) && (_7152 < 1048576u);
                    if (_7205)
                    {
                        _7151 = _7152;
                        _7153 = _7154;
                        _7155 = _7156;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                float _7206 = asfloat(_7154);
                float _7208 = asfloat(_7156);
                uint _7210 = 0u;
                uint _7212 = _7146;
                uint _7214 = _7148;
                uint _7211;
                uint _7213;
                uint _7215;
                bool _7241;
                for (;;)
                {
                    uint _7216 = WaveReadLaneFirst(_6895);
                    uint _7217 = WaveReadLaneFirst(_6896);
                    uint _7218 = WaveReadLaneFirst(_6897);
                    uint _7219 = WaveReadLaneFirst(_6898);
                    bool _7224 = (uint64_t(_7216) | (uint64_t(_7217) << 32ull)) == _7168;
                    bool _7229 = (uint64_t(_7218) | (uint64_t(_7219) << 32ull)) == _7177;
                    bool _7230 = _7229 && _7224;
                    float4 _7232 = heap_Texture2D_float4(_7189).SampleLevel(heap_sampler(_7192), float2(_7149, _7150), 0.0f);
                    _7213 = _7230 ? asuint(_7232.x) : _7212;
                    _7215 = _7230 ? asuint(_7232.y) : _7214;
                    _7211 = _7210 + 1u;
                    _7241 = (_7229 ? (!_7224) : true) && (_7211 < 1048576u);
                    if (_7241)
                    {
                        _7210 = _7211;
                        _7212 = _7213;
                        _7214 = _7215;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                precise float _7243 = asfloat(_7213) - _7206;
                precise float _7244 = _7243 * 2.0f;
                precise float _7246 = asfloat(_7215) - _7208;
                precise float _7247 = _7246 * 2.0f;
                float _7248 = asfloat(_6908);
                precise float _7249 = _7248 * _5918;
                bool _7250 = _7248 == 0.0f;
                bool _7251 = _5918 == 0.0f;
                bool _7254 = 9.9999997473787516355514526367188e-05f < _6914;
                float _7256 = mad(_7244, _7144, mad(_7206, 2.0f, -1.0f));
                float _7257 = asfloat(_6911);
                precise float _7258 = _7257 * _5918;
                bool _7259 = _7257 == 0.0f;
                float _7262 = mad(_7247, _7144, mad(_7208, 2.0f, -1.0f));
                float _7263 = asfloat(_6910);
                precise float _7264 = _7263 * _5918;
                bool _7265 = _7263 == 0.0f;
                float _7268 = asfloat(_6904);
                uint _7270 = 28u & (_5832 >> 6u);
                float _7271 = asfloat(_6909);
                precise float _7273 = _7144 * _5901;
                float _7277 = ((_7144 == 0.0f) || (_5901 == 0.0f)) ? 0.0f : _7273;
                float _7278 = asfloat(_6906);
                float _7280 = asfloat(_6903);
                float _7281 = mad(_5920, _7280, mad(_5919, _7268, (_7250 || _7251) ? 0.0f : _7249));
                float _7282 = asfloat(_6907);
                float _7283 = mad(_5920, _7282, mad(_5919, _7271, (_7259 || _7251) ? 0.0f : _7258));
                float _7285 = asfloat(_6905);
                float _7286 = mad(_5920, _7285, mad(_5919, _7278, (_7265 || _7251) ? 0.0f : _7264));
                precise float _7287 = _7257 * _5849;
                bool _7288 = _5849 == 0.0f;
                float _7292 = mad(_5851, _7282, mad(_5850, _7271, (_7259 || _7288) ? 0.0f : _7287));
                precise float _7294 = _7263 * _5849;
                float _7298 = mad(_5851, _7285, mad(_5850, _7278, (_7265 || _7288) ? 0.0f : _7294));
                uint _7299 = asuint(_7298);
                precise float _7300 = _7248 * _5849;
                precise float _7303 = _7298 * _7281;
                bool _7304 = _7298 == 0.0f;
                bool _7305 = _7281 == 0.0f;
                float _7310 = mad(_5851, _7280, mad(_5850, _7268, (_7250 || _7288) ? 0.0f : _7300));
                uint _7311 = asuint(_7310);
                precise float _7313 = (-0.0f) - ((_7304 || _7305) ? 0.0f : _7303);
                float _7314 = mad(_7310, _7286, _7313);
                uint _7315 = asuint(_7314);
                precise float _7316 = _7310 * _7283;
                bool _7317 = _7310 == 0.0f;
                bool _7318 = _7283 == 0.0f;
                precise float _7321 = (-0.0f) - ((_7317 || _7318) ? 0.0f : _7316);
                float _7322 = mad(_7292, _7281, _7321);
                uint _7323 = asuint(_7322);
                precise float _7324 = _7292 * _7286;
                bool _7325 = _7292 == 0.0f;
                bool _7326 = _7286 == 0.0f;
                precise float _7329 = (-0.0f) - ((_7325 || _7326) ? 0.0f : _7324);
                float _7330 = mad(_7298, _7283, _7329);
                uint _7331 = asuint(_7330);
                float2 _7335 = spvUnpackHalf2x16(_5891);
                float _7336 = _7335.x;
                precise float _7337 = (-0.0f) - _7336;
                float _7339 = mad(_7144, mad(spvUnpackHalf2x16(_5891 >> 16u).x, 1.0f, _7337), _7336);
                precise float _7341 = _7256 * _7339;
                bool _7343 = _7339 == 0.0f;
                precise float _7346 = _7262 * _7339;
                float _7350 = asfloat(_7254 ? _6901 : 0u);
                precise float _7351 = _7286 * _7350;
                bool _7352 = _7350 == 0.0f;
                precise float _7355 = _7298 * _7350;
                float _7358 = asfloat(_7254 ? _6902 : 0u);
                float _7361 = asfloat(_7254 ? _6900 : 0u);
                float _7364 = mad(mad(_7281, _7361, mad(_7283, _7358, (_7326 || _7352) ? 0.0f : _7351)), _7277, ((_7256 == 0.0f) || _7343) ? 0.0f : _7341);
                float _7365 = mad(mad(_7310, _7361, mad(_7292, _7358, (_7304 || _7352) ? 0.0f : _7355)), _7277, ((_7262 == 0.0f) || _7343) ? 0.0f : _7346);
                uint _7369 = ((_7270 + 32260u) - 32260u) >> 2u;
                uint _7376 = ((_7270 + 32292u) - 32260u) >> 2u;
                uint _7382 = ((_7270 + 32324u) - 32260u) >> 2u;
                uint _7388 = ((_7270 + 32356u) - 32260u) >> 2u;
                precise float _7393 = _6047 * _6047;
                precise float _7394 = _7393 * _7393;
                float _7395 = asfloat(_102[(_7369 > 78u) ? 78u : _7369]);
                precise float _7396 = _7393 * _7395;
                float _7402 = mad(asfloat(_102[(_7376 > 78u) ? 78u : _7376]), _7394, _7396);
                float _7405 = mad(_7393, asfloat(_102[(_7388 > 78u) ? 78u : _7388]), asfloat(_102[(_7382 > 78u) ? 78u : _7382]));
                precise float _7413 = _7402 * _7364;
                bool _7414 = _7402 == 0.0f;
                bool _7415 = _7364 == 0.0f;
                float _7417 = (_7414 || _7415) ? 0.0f : _7413;
                precise float _7418 = _7402 * _7365;
                bool _7419 = _7365 == 0.0f;
                float _7421 = (_7414 || _7419) ? 0.0f : _7418;
                precise float _7422 = _7405 * _6047;
                float _7426 = _7422;
                precise float _7427 = 1.0f / ((((953267991u | _6954) & 2147483647u) == 0u) ? asfloat(953267991u & _6954) : max(9.9999997473787516355514526367188e-05f, _6953));
                precise float _7428 = _7426 * _7427;
                float _7432 = ((_7426 == 0.0f) || (_7427 == 0.0f)) ? 0.0f : _7428;
                precise float _7433 = _7432 * _7364;
                bool _7434 = _7432 == 0.0f;
                float _7436 = (_7434 || _7415) ? 0.0f : _7433;
                precise float _7437 = _7432 * _7365;
                float _7439 = (_7434 || _7419) ? 0.0f : _7437;
                float _7440 = mad(_7436, _7436, 1.0f);
                float _7441 = mad(_7439, _7439, 1.0f);
                precise float _7442 = 1.0f / _7436;
                precise float _7447 = 1.0f / _7439;
                float _7448 = rsqrt(_7440);
                precise float _7449 = _7417 * _7442;
                bool _7450 = _7417 == 0.0f;
                float _7453 = (_7450 || (_7442 == 0.0f)) ? 0.0f : _7449;
                precise float _7455 = _7421 * _7447;
                bool _7456 = _7421 == 0.0f;
                float _7459 = (_7456 || (_7447 == 0.0f)) ? 0.0f : _7455;
                float _7460 = rsqrt(_7441);
                precise float _7462 = (-1.0f) + sqrt(_7440);
                precise float _7463 = _7453 * _7462;
                precise float _7469 = _7421 * _7298;
                precise float _7472 = (-1.0f) + sqrt(_7441);
                precise float _7474 = _7417 * _7283;
                precise float _7477 = _7459 * _7472;
                float _7483 = asfloat((0.001000000047497451305389404296875f < abs(_7436)) ? asuint(((_7453 == 0.0f) || (_7462 == 0.0f)) ? 0.0f : _7463) : 0u);
                precise float _7484 = (-0.0f) - ((_7450 || _7318) ? 0.0f : _7474);
                float _7485 = mad(_7483, _7314, _7484);
                precise float _7487 = _7417 * _7286;
                precise float _7490 = _7417 * _7281;
                float _7493 = asfloat((0.001000000047497451305389404296875f < abs(_7439)) ? asuint(((_7459 == 0.0f) || (_7472 == 0.0f)) ? 0.0f : _7477) : 0u);
                precise float _7494 = (-0.0f) - ((_7456 || _7304) ? 0.0f : _7469);
                precise float _7496 = (-0.0f) - ((_7450 || _7326) ? 0.0f : _7487);
                float _7497 = mad(_7483, _7322, _7496);
                precise float _7498 = (-0.0f) - ((_7450 || _7305) ? 0.0f : _7490);
                float _7499 = mad(_7483, _7330, _7498);
                precise float _7500 = _7485 * _7448;
                bool _7502 = _7448 == 0.0f;
                precise float _7505 = _7497 * _7448;
                precise float _7509 = _7421 * _7292;
                precise float _7512 = _7421 * _7310;
                precise float _7515 = _7499 * _7448;
                float _7518 = ((_7499 == 0.0f) || _7502) ? 0.0f : _7515;
                precise float _7520 = (-0.0f) - ((_7456 || _7325) ? 0.0f : _7509);
                precise float _7522 = (-0.0f) - ((_7456 || _7317) ? 0.0f : _7512);
                precise float _7524 = (-0.0f) - mad(_7493, _7322, _7494);
                precise float _7525 = (-0.0f) - (((_7497 == 0.0f) || _7502) ? 0.0f : _7505);
                precise float _7527 = (-0.0f) - mad(_7493, _7314, _7520);
                precise float _7528 = (-0.0f) - (((_7485 == 0.0f) || _7502) ? 0.0f : _7500);
                precise float _7530 = (-0.0f) - mad(_7493, _7330, _7522);
                precise float _7531 = (-0.0f) - _7518;
                float _7532 = mad(_7530, _7460, _7531);
                float _7534 = asfloat(_6919);
                float _7536 = mad(mad(_7524, _7460, _7525), _7534, asfloat(_6889));
                float _7539 = mad(mad(_7527, _7460, _7528), _7534, asfloat(_6890));
                float _7542 = mad(_7532, _7534, asfloat(_6888));
                uint _10590;
                uint _10591;
                uint _10592;
                uint _10593;
                uint _10594;
                uint _10595;
                uint _10596;
                uint _10597;
                uint _10598;
                uint _10599;
                uint _10600;
                uint _10601;
                uint _10602;
                uint _10603;
                uint _10604;
                uint _10605;
                if (1.0f > _7121)
                {
                    precise float _7548 = mad(_3365, _1543, _1765) - _3054;
                    precise float _7549 = mad(_3365, _1542, _1763) - _3053;
                    precise float _7550 = mad(_3365, _1544, _1761) - _3055;
                    uint _7963;
                    uint _7964;
                    uint _7965;
                    uint _7966;
                    uint _7967;
                    if (_3373)
                    {
                        _7963 = 0u;
                        _7964 = 0u;
                        _7965 = 0u;
                        _7966 = 0u;
                        _7967 = 0u;
                    }
                    else
                    {
                        uint _7945;
                        uint _7946;
                        uint _7947;
                        uint _7948;
                        uint _7949;
                        bool _20090;
                        uint _20328;
                        uint _20333;
                        uint _20338;
                        uint _20343;
                        uint _20348;
                        if (_3359)
                        {
                            uint _7790 = 488u + _3324;
                            uint _7798 = 492u + _3324;
                            uint _7806 = 496u + _3324;
                            uint _7814 = 524u + _3324;
                            float _7821 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7814 < _3324) ? 524u : _7814), 2147483584u) >> 2u) * 4 + 0));
                            uint _7822 = 528u + _3324;
                            float _7829 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7822 < _3324) ? 528u : _7822), 2147483584u) >> 2u) * 4 + 0));
                            uint _7830 = 532u + _3324;
                            float _7837 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7830 < _3324) ? 532u : _7830), 2147483584u) >> 2u) * 4 + 0));
                            uint _7838 = 540u + _3324;
                            float _7845 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7838 < _3324) ? 540u : _7838), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7846 = _7549 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7790 < _3324) ? 488u : _7790), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7847 = _7548 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7798 < _3324) ? 492u : _7798), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7848 = _7550 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7806 < _3324) ? 496u : _7806), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7849 = _7821 * _7846;
                            float _7853 = _7849;
                            precise float _7854 = _7829 * _7847;
                            float _7858 = _7854;
                            precise float _7859 = _7837 * _7848;
                            float _7863 = _7859;
                            precise float _7864 = _7845 * _7853;
                            bool _7865 = _7845 == 0.0f;
                            precise float _7869 = _7845 * _7858;
                            float _7873 = mad(_7858, _7845, -0.5f);
                            float _7875 = mad(_7853, _7845, -0.5f);
                            precise float _7877 = _7845 * _7863;
                            float _7881 = mad(_7863, _7845, -0.5f);
                            uint _7887 = 2147483647u & asuint(_7875);
                            uint _7890 = 2147483647u & asuint(_7873);
                            uint _7891 = 2147483647u & asuint(_7881);
                            uint _20327;
                            uint _20332;
                            uint _20337;
                            uint _20342;
                            uint _20347;
                            uint _20352;
                            uint _20355;
                            uint _20358;
                            uint _20361;
                            uint _20364;
                            bool _20484;
                            if ((abs(_7881) <= 0.5f) ? ((abs(_7875) <= 0.5f) ? (!(abs(_7873) <= 0.5f)) : true) : true)
                            {
                                _20327 = 0u;
                                _20332 = 0u;
                                _20337 = 0u;
                                _20342 = 0u;
                                _20347 = 0u;
                                _20352 = _2874;
                                _20355 = _2874;
                                _20358 = _2874;
                                _20361 = _2874;
                                _20364 = _2874;
                                _20484 = false;
                            }
                            else
                            {
                                float _7904 = (((_7887 | _7890) & 2147483647u) == 0u) ? asfloat(_7887 & _7890) : max(asfloat(_7887), asfloat(_7890));
                                uint _7906 = asuint(_7904);
                                precise float _7913 = (-0.5f) + ((((_7906 | _7891) & 2147483647u) == 0u) ? asfloat(_7906 & _7891) : max(_7904, asfloat(_7891)));
                                precise float _7914 = (-10.0f) * _7913;
                                float4 _7935 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5888u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_7864, _7869, _7877), 0.0f);
                                _20327 = _2874;
                                _20332 = _2874;
                                _20337 = _2874;
                                _20342 = _2874;
                                _20347 = _2874;
                                _20352 = asuint(_7935.x);
                                _20355 = asuint(_7935.y);
                                _20358 = asuint(_7935.z);
                                _20361 = asuint(_7935.w);
                                _20364 = asuint(clamp(_7914, 0.0f, 1.0f));
                                _20484 = true;
                            }
                            _20328 = _20327;
                            _20333 = _20332;
                            _20338 = _20337;
                            _20343 = _20342;
                            _20348 = _20347;
                            _7945 = _20352;
                            _7946 = _20355;
                            _7947 = _20358;
                            _7948 = _20361;
                            _7949 = _20364;
                            _20090 = _20484;
                        }
                        else
                        {
                            uint _7551 = 296u + _3324;
                            uint _7559 = 300u + _3324;
                            uint _7567 = 304u + _3324;
                            uint _7575 = 332u + _3324;
                            float _7582 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7575 < _3324) ? 332u : _7575), 2147483584u) >> 2u) * 4 + 0));
                            uint _7583 = 336u + _3324;
                            float _7590 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7583 < _3324) ? 336u : _7583), 2147483584u) >> 2u) * 4 + 0));
                            uint _7591 = 340u + _3324;
                            float _7598 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7591 < _3324) ? 340u : _7591), 2147483584u) >> 2u) * 4 + 0));
                            uint _7599 = 348u + _3324;
                            float _7606 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7599 < _3324) ? 348u : _7599), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7607 = _7549 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7551 < _3324) ? 296u : _7551), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7608 = _7548 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7559 < _3324) ? 300u : _7559), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7609 = _7550 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7567 < _3324) ? 304u : _7567), 2147483584u) >> 2u) * 4 + 0));
                            precise float _7610 = _7582 * _7607;
                            float _7614 = _7610;
                            precise float _7615 = _7590 * _7608;
                            float _7619 = _7615;
                            precise float _7620 = _7598 * _7609;
                            float _7624 = _7620;
                            precise float _7625 = _7606 * _7614;
                            bool _7626 = _7606 == 0.0f;
                            float _7629 = _7625;
                            precise float _7630 = _7606 * _7619;
                            float _7633 = _7630;
                            float _7634 = mad(_7619, _7606, -0.5f);
                            float _7636 = mad(_7614, _7606, -0.5f);
                            precise float _7638 = _7606 * _7624;
                            float _7641 = _7638;
                            float _7642 = mad(_7624, _7606, -0.5f);
                            uint _7648 = 2147483647u & asuint(_7636);
                            uint _7651 = 2147483647u & asuint(_7634);
                            uint _7652 = 2147483647u & asuint(_7642);
                            uint _20326;
                            uint _20331;
                            uint _20336;
                            uint _20341;
                            uint _20346;
                            uint _20351;
                            uint _20354;
                            uint _20357;
                            uint _20360;
                            uint _20363;
                            bool _20483;
                            if ((abs(_7642) <= 0.5f) ? ((abs(_7636) <= 0.5f) ? (!(abs(_7634) <= 0.5f)) : true) : true)
                            {
                                _20326 = 0u;
                                _20331 = 0u;
                                _20336 = 0u;
                                _20341 = 0u;
                                _20346 = 0u;
                                _20351 = _2874;
                                _20354 = _2874;
                                _20357 = _2874;
                                _20360 = _2874;
                                _20363 = _2874;
                                _20483 = false;
                            }
                            else
                            {
                                float _7665 = (((_7648 | _7651) & 2147483647u) == 0u) ? asfloat(_7648 & _7651) : max(asfloat(_7648), asfloat(_7651));
                                uint _7667 = asuint(_7665);
                                precise float _7674 = (-0.5f) + ((((_7667 | _7652) & 2147483647u) == 0u) ? asfloat(_7667 & _7652) : max(_7665, asfloat(_7652)));
                                precise float _7675 = (-5.0f) * _7674;
                                uint _7679 = asuint(clamp(_7675, 0.0f, 1.0f));
                                uint _20325;
                                uint _20330;
                                uint _20335;
                                uint _20340;
                                uint _20345;
                                uint _20350;
                                uint _20353;
                                uint _20356;
                                uint _20359;
                                uint _20362;
                                bool _20482;
                                if (_3369 ? (!_3368) : true)
                                {
                                    float4 _7782 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_7629, _7633, _7641), 0.0f);
                                    _20325 = asuint(_7782.x);
                                    _20330 = asuint(_7782.y);
                                    _20335 = asuint(_7782.z);
                                    _20340 = 0u;
                                    _20345 = _7679;
                                    _20350 = _2874;
                                    _20353 = _2874;
                                    _20356 = _2874;
                                    _20359 = _2874;
                                    _20362 = _2874;
                                    _20482 = false;
                                }
                                else
                                {
                                    uint _7694 = min(64u, 2047u);
                                    float4 _7698 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_7694), float3(_7629, _7633, _7641), 0.0f);
                                    float _7700 = _7698.x;
                                    float _7702 = _7698.y;
                                    float _7704 = _7698.z;
                                    uint _7722 = 96u + _3324;
                                    uint _7730 = 372u + _3324;
                                    precise float _7738 = 2.0f - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7722 < _3324) ? 96u : _7722), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _7739 = 1.0f / asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7730 < _3324) ? 372u : _7730), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _7740 = _7702 * _7702;
                                    precise float _7744 = 1.0f - heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3456u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_7694), float3(_7629, _7633, _7641), 0.0f).x;
                                    precise float _7745 = (-0.0f) - sqrt(mad(_7704, _7704, mad(_7700, _7700, _7740)));
                                    float _7746 = mad(_7745, _7739, _7738);
                                    float _7748 = log2(_7744);
                                    float _7749 = min(_7746, 0.001000000047497451305389404296875f);
                                    precise float _7757 = 1.0f / (((asuint(_7746) & 2147483647u) > 2139095040u) ? min(_7749, 1.0f) : max(_7749, min(max(_7746, 0.001000000047497451305389404296875f), 1.0f)));
                                    precise float _7758 = _7748 * _7757;
                                    precise float _7764 = 1.0f - exp2(((_7748 == 0.0f) || (_7757 == 0.0f)) ? 0.0f : _7758);
                                    _20325 = _2874;
                                    _20330 = _2874;
                                    _20335 = _2874;
                                    _20340 = _2874;
                                    _20345 = _2874;
                                    _20350 = asuint(_7700);
                                    _20353 = asuint(_7702);
                                    _20356 = asuint(_7704);
                                    _20359 = asuint(_7764);
                                    _20362 = _7679;
                                    _20482 = true;
                                }
                                _20326 = _20325;
                                _20331 = _20330;
                                _20336 = _20335;
                                _20341 = _20340;
                                _20346 = _20345;
                                _20351 = _20350;
                                _20354 = _20353;
                                _20357 = _20356;
                                _20360 = _20359;
                                _20363 = _20362;
                                _20483 = _20482;
                            }
                            _20328 = _20326;
                            _20333 = _20331;
                            _20338 = _20336;
                            _20343 = _20341;
                            _20348 = _20346;
                            _7945 = _20351;
                            _7946 = _20354;
                            _7947 = _20357;
                            _7948 = _20360;
                            _7949 = _20363;
                            _20090 = _20483;
                        }
                        uint _20329;
                        uint _20334;
                        uint _20339;
                        uint _20344;
                        uint _20349;
                        if (_20090)
                        {
                            float _7950 = asfloat(_7948);
                            precise float _7951 = _7950 * _3350;
                            _20329 = _7945;
                            _20334 = _7946;
                            _20339 = _7947;
                            _20344 = asuint(clamp(((_7950 == 0.0f) || (_3350 == 0.0f)) ? 0.0f : _7951, 0.0f, 1.0f));
                            _20349 = _7949;
                        }
                        else
                        {
                            _20329 = _20328;
                            _20334 = _20333;
                            _20339 = _20338;
                            _20344 = _20343;
                            _20349 = _20348;
                        }
                        _7963 = _20329;
                        _7964 = _20334;
                        _7965 = _20339;
                        _7966 = _20344;
                        _7967 = _20349;
                    }
                    float _7968 = asfloat(_7966);
                    uint _8118;
                    uint _8119;
                    uint _8120;
                    uint _8121;
                    if ((0.0f < _7968) ? false : _3823)
                    {
                        _8118 = _7963;
                        _8119 = _7964;
                        _8120 = _7965;
                        _8121 = _7967;
                    }
                    else
                    {
                        uint _7971 = 292u + _3324;
                        float _7978 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7971 < _3324) ? 292u : _7971), 2147483584u) >> 2u) * 4 + 0));
                        uint _7979 = 584u + _3324;
                        uint _7987 = 588u + _3324;
                        uint _7995 = 592u + _3324;
                        uint _8003 = 620u + _3324;
                        float _8010 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8003 < _3324) ? 620u : _8003), 2147483584u) >> 2u) * 4 + 0));
                        uint _8011 = 624u + _3324;
                        float _8018 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8011 < _3324) ? 624u : _8011), 2147483584u) >> 2u) * 4 + 0));
                        uint _8019 = 628u + _3324;
                        float _8026 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8019 < _3324) ? 628u : _8019), 2147483584u) >> 2u) * 4 + 0));
                        uint _8027 = 636u + _3324;
                        float _8034 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8027 < _3324) ? 636u : _8027), 2147483584u) >> 2u) * 4 + 0));
                        precise float _8035 = _7549 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7979 < _3324) ? 584u : _7979), 2147483584u) >> 2u) * 4 + 0));
                        precise float _8036 = _7550 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7995 < _3324) ? 592u : _7995), 2147483584u) >> 2u) * 4 + 0));
                        precise float _8037 = _7548 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_7987 < _3324) ? 588u : _7987), 2147483584u) >> 2u) * 4 + 0));
                        precise float _8038 = _8010 * _8035;
                        float _8042 = _8038;
                        precise float _8043 = _8026 * _8036;
                        float _8047 = _8043;
                        precise float _8048 = _8018 * _8037;
                        float _8052 = _8048;
                        precise float _8053 = _8034 * _8042;
                        bool _8054 = _8034 == 0.0f;
                        precise float _8058 = _8034 * _8047;
                        precise float _8062 = _8034 * _8052;
                        float4 _8082 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5312u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_8053, _8062, _8058), 0.0f);
                        float _8084 = _8082.x;
                        float _8085 = _8082.y;
                        float _8086 = _8082.z;
                        precise float _8087 = _7978 * _8086;
                        bool _8088 = _7978 == 0.0f;
                        float _8091 = _8087;
                        precise float _8093 = _7978 * _8085;
                        float _8096 = _8093;
                        precise float _8098 = _7978 * _8084;
                        float _8101 = _8098;
                        uint _20321;
                        uint _20322;
                        uint _20323;
                        if (_3373)
                        {
                            _20321 = asuint(_8101);
                            _20322 = asuint(_8096);
                            _20323 = asuint(_8091);
                        }
                        else
                        {
                            float _8103 = asfloat(_7965);
                            precise float _8104 = _8091 - _8103;
                            float _8105 = asfloat(_7964);
                            precise float _8106 = _8096 - _8105;
                            float _8107 = asfloat(_7963);
                            precise float _8108 = _8101 - _8107;
                            _20321 = asuint(mad(_8108, _7968, _8107));
                            _20322 = asuint(mad(_8106, _7968, _8105));
                            _20323 = asuint(mad(_8104, _7968, _8103));
                        }
                        _8118 = _20321;
                        _8119 = _20322;
                        _8120 = _20323;
                        _8121 = 1065353216u;
                    }
                    float _8122 = asfloat(_8121);
                    uint _8377;
                    uint _8378;
                    uint _8379;
                    uint _8380;
                    uint _8381;
                    uint _8382;
                    uint _8383;
                    if ((1.0f > _8122) ? _3988 : true)
                    {
                        _8377 = _8118;
                        _8378 = _8119;
                        _8379 = _8120;
                        _8380 = _8121;
                        _8381 = _6902;
                        _8382 = _7315;
                        _8383 = _6919;
                    }
                    else
                    {
                        uint _8125 = 392u + _3324;
                        uint _8133 = 396u + _3324;
                        uint _8141 = 400u + _3324;
                        uint _8149 = 444u + _3324;
                        float _8156 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8149 < _3324) ? 444u : _8149), 2147483584u) >> 2u) * 4 + 0));
                        uint _8157 = 428u + _3324;
                        float _8164 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8157 < _3324) ? 428u : _8157), 2147483584u) >> 2u) * 4 + 0));
                        uint _8165 = 432u + _3324;
                        float _8172 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8165 < _3324) ? 432u : _8165), 2147483584u) >> 2u) * 4 + 0));
                        uint _8173 = 436u + _3324;
                        float _8180 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8173 < _3324) ? 436u : _8173), 2147483584u) >> 2u) * 4 + 0));
                        precise float _8181 = _7549 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8125 < _3324) ? 392u : _8125), 2147483584u) >> 2u) * 4 + 0));
                        precise float _8182 = _7548 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8133 < _3324) ? 396u : _8133), 2147483584u) >> 2u) * 4 + 0));
                        precise float _8183 = _7550 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8141 < _3324) ? 400u : _8141), 2147483584u) >> 2u) * 4 + 0));
                        precise float _8184 = _8156 * _8181;
                        bool _8185 = _8156 == 0.0f;
                        float _8188 = _8184;
                        precise float _8189 = _8156 * _8182;
                        float _8192 = _8189;
                        precise float _8193 = _8156 * _8183;
                        float _8196 = _8193;
                        precise float _8197 = _8164 * _8188;
                        float _8202 = mad(_8188, _8164, -0.5f);
                        float _8204 = mad(_8192, _8172, -0.5f);
                        float _8206 = mad(_8196, _8180, -0.5f);
                        uint _8207 = asuint(_8206);
                        precise float _8208 = _8172 * _8192;
                        precise float _8213 = _8180 * _8196;
                        uint _8224 = 2147483647u & asuint(_8202);
                        uint _8225 = 2147483647u & asuint(_8204);
                        uint _8226 = 2147483647u & _8207;
                        uint _20314;
                        uint _20315;
                        uint _20316;
                        uint _20317;
                        uint _20318;
                        uint _20319;
                        uint _20320;
                        if ((abs(_8206) <= 0.5f) ? ((abs(_8204) <= 0.5f) ? ((abs(_8202) <= 0.5f) ? _3988 : true) : true) : true)
                        {
                            _20314 = _8118;
                            _20315 = _8119;
                            _20316 = _8120;
                            _20317 = _8121;
                            _20318 = _8207;
                            _20319 = _7315;
                            _20320 = _6919;
                        }
                        else
                        {
                            float _8239 = (((_8224 | _8225) & 2147483647u) == 0u) ? asfloat(_8224 & _8225) : max(asfloat(_8224), asfloat(_8225));
                            uint _8241 = asuint(_8239);
                            precise float _8248 = (-0.5f) + ((((_8241 | _8226) & 2147483647u) == 0u) ? asfloat(_8241 & _8226) : max(_8239, asfloat(_8226)));
                            float4 _8265 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4960u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_8197, _8208, _8213), 0.0f);
                            uint _8270 = 160u + _3324;
                            float _8277 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8270 < _3324) ? 160u : _8270), 2147483584u) >> 2u) * 4 + 0));
                            uint _8278 = 164u + _3324;
                            float _8285 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8278 < _3324) ? 164u : _8278), 2147483584u) >> 2u) * 4 + 0));
                            uint _8286 = 168u + _3324;
                            float _8293 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8286 < _3324) ? 168u : _8286), 2147483584u) >> 2u) * 4 + 0));
                            uint _8294 = 172u + _3324;
                            float _8301 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8294 < _3324) ? 172u : _8294), 2147483584u) >> 2u) * 4 + 0));
                            uint _8302 = 176u + _3324;
                            float _8309 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8302 < _3324) ? 176u : _8302), 2147483584u) >> 2u) * 4 + 0));
                            uint _8310 = 180u + _3324;
                            uint _8318 = 288u + _3324;
                            float _8325 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8318 < _3324) ? 288u : _8318), 2147483584u) >> 2u) * 4 + 0));
                            precise float _8326 = _8301 * _7550;
                            precise float _8332 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8310 < _3324) ? 180u : _8310), 2147483584u) >> 2u) * 4 + 0)) - _8309;
                            float _8333 = mad(_8332, clamp(_8326, 0.0f, 1.0f), _8309);
                            precise float _8334 = _8293 * _8333;
                            bool _8336 = _8333 == 0.0f;
                            precise float _8339 = (-0.0f) - _8333;
                            precise float _8342 = _8285 * _8333;
                            precise float _8348 = _8277 * _8333;
                            float _8354 = mad(_8339, _8293, _8265.z);
                            float _8355 = mad(_8339, _8285, _8265.y);
                            float _8356 = mad(_8339, _8277, _8265.x);
                            precise float _8357 = (-0.0f) - _8354;
                            precise float _8360 = (-0.0f) - _8356;
                            precise float _8363 = (-0.0f) - _8355;
                            uint _8367 = asuint(mad(mad(_8357, _8325, mad(_8339, _8293, asfloat(_8120))), _8122, mad(_8325, _8354, _8334)));
                            uint _8369 = asuint(mad(mad(_8360, _8325, mad(_8339, _8277, asfloat(_8118))), _8122, mad(_8325, _8356, _8348)));
                            uint _8371 = asuint(mad(mad(_8363, _8325, mad(_8339, _8285, asfloat(_8119))), _8122, mad(_8325, _8355, _8342)));
                            precise float _8372 = (-10.0f) * _8248;
                            _20314 = _8369;
                            _20315 = _8371;
                            _20316 = _8367;
                            _20317 = asuint(clamp(_8372, 0.0f, 1.0f));
                            _20318 = _8367;
                            _20319 = _8371;
                            _20320 = _8369;
                        }
                        _8377 = _20314;
                        _8378 = _20315;
                        _8379 = _20316;
                        _8380 = _20317;
                        _8381 = _20318;
                        _8382 = _20319;
                        _8383 = _20320;
                    }
                    bool _8384 = 0.0f == _7968;
                    uint _9879;
                    uint _9880;
                    uint _9881;
                    uint _9882;
                    uint _9883;
                    uint _9884;
                    uint _9885;
                    uint _9886;
                    uint _9887;
                    uint _9888;
                    uint _9889;
                    uint _9890;
                    uint _9891;
                    if (_8384 ? _3988 : true)
                    {
                        _9879 = _8377;
                        _9880 = _8378;
                        _9881 = _8379;
                        _9882 = _8381;
                        _9883 = _8382;
                        _9884 = _8383;
                        _9885 = _7323;
                        _9886 = _7311;
                        _9887 = _7331;
                        _9888 = _7299;
                        _9889 = _6908;
                        _9890 = _6909;
                        _9891 = _6910;
                    }
                    else
                    {
                        float _8386 = asfloat(_8380);
                        bool _8387 = 1.0f > _8386;
                        uint _8937;
                        uint _8938;
                        uint _8939;
                        uint _8940;
                        uint _8941;
                        uint _8942;
                        uint _8943;
                        uint _8944;
                        uint _8945;
                        uint _8946;
                        uint _8947;
                        uint _8948;
                        uint _8949;
                        if (_8387 ? _3988 : (_3359 || _3988))
                        {
                            _8937 = _8377;
                            _8938 = _8378;
                            _8939 = _8379;
                            _8940 = _8381;
                            _8941 = _8382;
                            _8942 = _8383;
                            _8943 = _7323;
                            _8944 = _7311;
                            _8945 = _7331;
                            _8946 = _7299;
                            _8947 = _6908;
                            _8948 = _6909;
                            _8949 = _6910;
                        }
                        else
                        {
                            uint _8390 = 184u + _3324;
                            uint _8398 = 188u + _3324;
                            uint _8406 = 192u + _3324;
                            float _8413 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8406 < _3324) ? 192u : _8406), 2147483584u) >> 2u) * 4 + 0));
                            uint _8414 = 196u + _3324;
                            float _8421 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8414 < _3324) ? 196u : _8414), 2147483584u) >> 2u) * 4 + 0));
                            uint _8422 = 200u + _3324;
                            uint _8430 = 204u + _3324;
                            uint _8438 = 208u + _3324;
                            float _8445 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8438 < _3324) ? 208u : _8438), 2147483584u) >> 2u) * 4 + 0));
                            uint _8446 = 212u + _3324;
                            float _8453 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8446 < _3324) ? 212u : _8446), 2147483584u) >> 2u) * 4 + 0));
                            precise float _8454 = _7549 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8390 < _3324) ? 184u : _8390), 2147483584u) >> 2u) * 4 + 0));
                            precise float _8455 = _7548 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8430 < _3324) ? 204u : _8430), 2147483584u) >> 2u) * 4 + 0));
                            precise float _8456 = _7549 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8422 < _3324) ? 200u : _8422), 2147483584u) >> 2u) * 4 + 0));
                            precise float _8457 = _7548 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8398 < _3324) ? 188u : _8398), 2147483584u) >> 2u) * 4 + 0));
                            precise float _8458 = _8413 * _8454;
                            bool _8459 = _8413 == 0.0f;
                            float _8462 = _8458;
                            precise float _8464 = _8445 * _8455;
                            bool _8465 = _8445 == 0.0f;
                            precise float _8469 = _8445 * _8456;
                            precise float _8473 = _8413 * _8457;
                            float _8476 = _8473;
                            uint _8490 = min(66u, 2047u);
                            float4 _8494 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5856u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_8490), float2(_8469, _8464), 0.0f);
                            float _8496 = _8494.x;
                            float _8498 = _8494.y;
                            float _8500 = _8494.z;
                            uint _8502 = 216u + _3324;
                            float _8509 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8502 < _3324) ? 216u : _8502), 2147483584u) >> 2u) * 4 + 0));
                            uint _8510 = 220u + _3324;
                            float _8517 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8510 < _3324) ? 220u : _8510), 2147483584u) >> 2u) * 4 + 0));
                            uint _8518 = 284u + _3324;
                            uint _8526 = asuint(asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8518 < _3324) ? 284u : _8518), 2147483584u) >> 2u) * 4 + 0)));
                            precise float _8528 = _8517 * _8500;
                            float _8532 = _8528;
                            precise float _8533 = _8509 * _8498;
                            float _8537 = _8533;
                            precise float _8538 = _8453 * _8496;
                            float _8542 = _8538;
                            uint _8905;
                            uint _8906;
                            uint _8907;
                            uint _8908;
                            uint _8909;
                            uint _8910;
                            uint _8911;
                            uint _8912;
                            uint _8913;
                            uint _8914;
                            uint _8915;
                            uint _8916;
                            uint _8917;
                            uint _8918;
                            uint _8919;
                            if (_8526 == 0u)
                            {
                                _8905 = 0u;
                                _8906 = 0u;
                                _8907 = 0u;
                                _8908 = 0u;
                                _8909 = 0u;
                                _8910 = 0u;
                                _8911 = asuint(_8476);
                                _8912 = asuint(_8462);
                                _8913 = asuint(_8496);
                                _8914 = asuint(_8498);
                                _8915 = asuint(_8500);
                                _8916 = _7299;
                                _8917 = _6908;
                                _8918 = _6909;
                                _8919 = _6910;
                            }
                            else
                            {
                                float4 _8556 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_8490), float2(_8462, _8476), 0.0f);
                                float _8558 = _8556.x;
                                float _8560 = _8556.y;
                                float _8562 = _8556.z;
                                precise float _8564 = _8560 * _8560;
                                float _8565 = mad(_8560, 2.0f, -1.0f);
                                float _8566 = mad(_8558, 2.0f, -1.0f);
                                precise float _8568 = _8421 * _8565;
                                bool _8569 = _8421 == 0.0f;
                                float _8572 = _8568;
                                precise float _8574 = _8421 * _8566;
                                float _8577 = _8574;
                                float _8579 = mad(_8562, _8562, mad(_8558, _8558, _8564));
                                bool _8581 = 0.001000000047497451305389404296875f < _8579;
                                uint _8582 = 0u;
                                uint _8584 = 0u;
                                uint _8586 = 0u;
                                uint _8588 = 0u;
                                uint _8590 = 0u;
                                uint _8592 = 0u;
                                uint _8594 = 0u;
                                uint _8596 = 0u;
                                uint _8583;
                                uint _8585;
                                uint _8587;
                                uint _8589;
                                uint _8591;
                                uint _8593;
                                uint _8595;
                                uint _8597;
                                uint _8862;
                                uint _8868;
                                uint _8874;
                                bool _8904;
                                for (;;)
                                {
                                    uint _8598 = _8584 * 60u;
                                    uint _8599 = _8598 + 36u;
                                    uint _8608 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 1024u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                    bool _8610 = (_8608 >> 31u) != 0u;
                                    uint _8613 = min((_8610 ? 606783u : _8608), 999999u);
                                    uint _8623 = _8610 ? (_8608 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_8608, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                    uint _8624 = _8598 + _8623;
                                    uint _8632 = _8598 + 4u;
                                    uint _8633 = _8632 + _8623;
                                    uint _8641 = _8598 + 8u;
                                    uint _8642 = _8641 + _8623;
                                    uint _8650 = _8598 + 12u;
                                    uint _8651 = _8650 + _8623;
                                    uint _8659 = _8599 + _8623;
                                    uint _8667 = _8599 + 4u;
                                    uint _8668 = _8667 + _8623;
                                    float _8675 = asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8668 < _8623) ? _8667 : _8668), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8676 = _8599 + 8u;
                                    uint _8677 = _8676 + _8623;
                                    uint _8685 = _8650 + 4u;
                                    uint _8686 = _8685 + _8623;
                                    float _8693 = asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8686 < _8623) ? _8685 : _8686), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8694 = _8650 + 8u;
                                    uint _8695 = _8694 + _8623;
                                    uint _8703 = _8598 + 52u;
                                    uint _8704 = _8598 + 24u;
                                    uint _8705 = _8703 + _8623;
                                    float _8712 = asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8705 < _8623) ? _8703 : _8705), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8713 = _8703 + 4u;
                                    uint _8714 = _8713 + _8623;
                                    float _8721 = asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8714 < _8623) ? _8713 : _8714), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8722 = _7548 - asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8633 < _8623) ? _8632 : _8633), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8723 = _7549 - asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8624 < _8623) ? _8598 : _8624), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8724 = _7550 - asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8642 < _8623) ? _8641 : _8642), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8725 = _8722 + _8572;
                                    precise float _8726 = _8723 + _8577;
                                    precise float _8727 = _8693 * _8725;
                                    bool _8729 = _8725 == 0.0f;
                                    precise float _8732 = _8675 * _8725;
                                    precise float _8738 = (-0.0f) - asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8695 < _8623) ? _8694 : _8695), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _8739 = (-0.0f) - mad(asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8651 < _8623) ? _8650 : _8651), 2147483584u) >> 2u) * 4 + 0)), _8726, _8727);
                                    float _8740 = mad(_8738, _8724, _8739);
                                    float _8741 = mad(asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8677 < _8623) ? _8676 : _8677), 2147483584u) >> 2u) * 4 + 0)), _8724, mad(asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8659 < _8623) ? _8599 : _8659), 2147483584u) >> 2u) * 4 + 0)), _8726, _8732));
                                    precise float _8742 = _8712 * _8740;
                                    bool _8743 = _8712 == 0.0f;
                                    precise float _8747 = _8712 * _8741;
                                    float4 _8764 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5792u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_8490), float2(_8747, _8742), 0.0f);
                                    float _8766 = _8764.x;
                                    float _8767 = _8764.y;
                                    float _8768 = _8764.z;
                                    uint _8769 = _8704 + _8623;
                                    float _8776 = asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8769 < _8623) ? _8704 : _8769), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8778 = _8704 + 4u;
                                    uint _8779 = _8778 + _8623;
                                    float _8786 = asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8779 < _8623) ? _8778 : _8779), 2147483584u) >> 2u) * 4 + 0));
                                    uint _8788 = _8704 + 8u;
                                    uint _8789 = _8788 + _8623;
                                    float _8796 = asfloat(heap_ByteAddressBuffer(_8613).Load<uint>((min(((_8789 < _8623) ? _8788 : _8789), 2147483584u) >> 2u) * 4 + 0));
                                    bool _8798 = _3345 || _3822;
                                    bool _8801 = _8581 && (_8387 ? _8798 : (_3359 ? false : _8798));
                                    float _8803 = _8801 ? rsqrt(_8579) : 0.0f;
                                    precise float _8804 = _8803 * _8558;
                                    bool _8805 = _8803 == 0.0f;
                                    float _8809 = _8801 ? ((_8805 || (_8558 == 0.0f)) ? 0.0f : _8804) : 0.0f;
                                    precise float _8810 = _8803 * _8560;
                                    float _8814 = _8801 ? ((_8805 || (_8560 == 0.0f)) ? 0.0f : _8810) : 0.0f;
                                    precise float _8815 = _8803 * _8562;
                                    float _8819 = _8801 ? ((_8805 || (_8562 == 0.0f)) ? 0.0f : _8815) : 0.0f;
                                    precise float _8824 = _8721 * _8542;
                                    bool _8825 = _8721 == 0.0f;
                                    float _8828 = _8824;
                                    precise float _8829 = _8721 * _8537;
                                    float _8832 = _8829;
                                    precise float _8833 = _8721 * _8532;
                                    float _8836 = _8833;
                                    _8585 = _8584 + 1u;
                                    _8597 = (abs(_8776) > abs(asfloat(_8596))) ? asuint(_8776) : _8596;
                                    precise float _8837 = _8828 * _8766;
                                    float _8841 = _8837;
                                    precise float _8842 = _8832 * _8767;
                                    float _8846 = _8842;
                                    precise float _8847 = _8836 * _8768;
                                    float _8851 = _8847;
                                    precise float _8857 = _8841 * _8809;
                                    float _8861 = _8857;
                                    _8862 = asuint(_8861);
                                    precise float _8863 = _8846 * _8814;
                                    float _8867 = _8863;
                                    _8868 = asuint(_8867);
                                    precise float _8869 = _8851 * _8819;
                                    float _8873 = _8869;
                                    _8874 = asuint(_8873);
                                    _8591 = (abs(_8786) > abs(asfloat(_8590))) ? asuint(_8786) : _8590;
                                    _8595 = asuint((((_8594 | _8862) & 2147483647u) == 0u) ? asfloat(_8594 & _8862) : max(asfloat(_8594), _8861));
                                    _8593 = asuint((((_8592 | _8868) & 2147483647u) == 0u) ? asfloat(_8592 & _8868) : max(asfloat(_8592), _8867));
                                    _8587 = asuint((((_8586 | _8874) & 2147483647u) == 0u) ? asfloat(_8586 & _8874) : max(asfloat(_8586), _8873));
                                    _8589 = (abs(_8796) > abs(asfloat(_8588))) ? asuint(_8796) : _8588;
                                    _8583 = _8582 + 1u;
                                    _8904 = (_8585 >= _8526) || (_8583 >= 1048576u);
                                    if (_8904)
                                    {
                                        break;
                                    }
                                    else
                                    {
                                        _8582 = _8583;
                                        _8584 = _8585;
                                        _8586 = _8587;
                                        _8588 = _8589;
                                        _8590 = _8591;
                                        _8592 = _8593;
                                        _8594 = _8595;
                                        _8596 = _8597;
                                        continue;
                                    }
                                }
                                _8905 = _8587;
                                _8906 = _8589;
                                _8907 = _8591;
                                _8908 = _8593;
                                _8909 = _8595;
                                _8910 = _8597;
                                _8911 = asuint(_8558);
                                _8912 = asuint(_8560);
                                _8913 = asuint(_8562);
                                _8914 = asuint(_8579);
                                _8915 = asuint(_8577);
                                _8916 = asuint(_8572);
                                _8917 = _8862;
                                _8918 = _8868;
                                _8919 = _8874;
                            }
                            precise float _8922 = asfloat(_8908) + asfloat(_8909);
                            precise float _8924 = _8922 + asfloat(_8905);
                            _8937 = asuint(mad(_8924, asfloat(_8910), asfloat(_8377)));
                            _8938 = asuint(mad(_8924, asfloat(_8907), asfloat(_8378)));
                            _8939 = asuint(mad(_8924, asfloat(_8906), asfloat(_8379)));
                            _8940 = _8910;
                            _8941 = _8911;
                            _8942 = _8912;
                            _8943 = _8913;
                            _8944 = _8914;
                            _8945 = _8915;
                            _8946 = _8916;
                            _8947 = _8917;
                            _8948 = _8918;
                            _8949 = _8919;
                        }
                        uint _20298;
                        uint _20299;
                        uint _20300;
                        uint _20301;
                        uint _20302;
                        uint _20303;
                        uint _20304;
                        uint _20305;
                        uint _20306;
                        uint _20307;
                        uint _20308;
                        uint _20309;
                        uint _20310;
                        if (_8387 ? _3988 : true)
                        {
                            _20298 = _8937;
                            _20299 = _8938;
                            _20300 = _8939;
                            _20301 = _8940;
                            _20302 = _8941;
                            _20303 = _8942;
                            _20304 = _8943;
                            _20305 = _8944;
                            _20306 = _8945;
                            _20307 = _8946;
                            _20308 = _8947;
                            _20309 = _8948;
                            _20310 = _8949;
                        }
                        else
                        {
                            uint _8960 = min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4704u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                            uint _8963_dummy_parameter;
                            uint _8964;
                            spvTextureSize(heap_Texture2D_float4(_8960), 0u, _8964);
                            uint4 _8965 = uint4(spvTextureSize(heap_Texture2D_float4(_8960), 0u, _8963_dummy_parameter), _2874, _8964);
                            uint _8969 = _8965.x - 1u;
                            uint _8976 = ((_8969 >> 2u) & 16383u) | ((_8965.y - 1u) << 14u);
                            uint _8979 = 176u + _3324;
                            float _8986 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8979 < _3324) ? 176u : _8979), 2147483584u) >> 2u) * 4 + 0));
                            uint _8987 = 180u + _3324;
                            uint _8995 = 236u + _3324;
                            uint _9003 = 240u + _3324;
                            uint _9011 = 244u + _3324;
                            uint _9019 = 256u + _3324;
                            uint _9027 = 260u + _3324;
                            float _9034 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9027 < _3324) ? 260u : _9027), 2147483584u) >> 2u) * 4 + 0));
                            uint _9035 = 264u + _3324;
                            uint _9043 = 268u + _3324;
                            float _9050 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9043 < _3324) ? 268u : _9043), 2147483584u) >> 2u) * 4 + 0));
                            uint _9051 = 272u + _3324;
                            float _9058 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9051 < _3324) ? 272u : _9051), 2147483584u) >> 2u) * 4 + 0));
                            uint _9059 = 276u + _3324;
                            float _9066 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9059 < _3324) ? 276u : _9059), 2147483584u) >> 2u) * 4 + 0));
                            uint _9070 = 12u & 31u;
                            uint _9076 = 14u & 31u;
                            uint _9083 = spvBitfieldUExtract(2415923116u | ((_8965.w - 1u) << 16u), _9070, min((4u & 31u), (32u - _9070))) & 31u;
                            uint _9091 = asuint(asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(_3324, 2147483584u) >> 2u) * 4 + 0)));
                            uint _9093 = 160u + _3324;
                            float _9100 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9093 < _3324) ? 160u : _9093), 2147483584u) >> 2u) * 4 + 0));
                            uint _9101 = 164u + _3324;
                            float _9108 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9101 < _3324) ? 164u : _9101), 2147483584u) >> 2u) * 4 + 0));
                            uint _9109 = 168u + _3324;
                            float _9116 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9109 < _3324) ? 168u : _9109), 2147483584u) >> 2u) * 4 + 0));
                            uint _9117 = 172u + _3324;
                            float _9124 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9117 < _3324) ? 172u : _9117), 2147483584u) >> 2u) * 4 + 0));
                            precise float _9126 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8987 < _3324) ? 180u : _8987), 2147483584u) >> 2u) * 4 + 0)) - _8986;
                            precise float _9127 = _7549 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_8995 < _3324) ? 236u : _8995), 2147483584u) >> 2u) * 4 + 0));
                            precise float _9128 = _7548 - asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9003 < _3324) ? 240u : _9003), 2147483584u) >> 2u) * 4 + 0));
                            precise float _9129 = _9058 + _9058;
                            precise float _9130 = _9050 + _9050;
                            precise float _9131 = _9050 * (-2.0f);
                            float _9133 = _9131;
                            precise float _9134 = _9034 * _9127;
                            float _9138 = _9134;
                            precise float _9139 = (-0.0f) - _9128;
                            float _9140 = mad(_9139, asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9035 < _3324) ? 264u : _9035), 2147483584u) >> 2u) * 4 + 0)), 1.0f);
                            precise float _9141 = _9129 * _9130;
                            bool _9142 = _9129 == 0.0f;
                            float _9145 = _9141;
                            float4 _9154 = heap_Texture2D_float4(_8960).GatherRed(s0, float2(_9138, _9140));
                            float _9155 = _9154.x;
                            float _9156 = _9154.y;
                            float _9157 = _9154.z;
                            float _9158 = _9154.w;
                            float _9161 = frac(mad(float(int((((((_8969 << 30u) >> 30u) | (_8976 << 2u)) & 65535u) + 1u) >> _9083)), _9138, -0.5f));
                            float _9163 = (_9161 >= 1.0f) ? 0.999999940395355224609375f : _9161;
                            precise float _9164 = _9124 * _7550;
                            float _9170 = frac(mad(float(int((spvBitfieldUExtract(_8976, _9076, min((16u & 31u), (32u - _9076))) + 1u) >> _9083)), _9140, -0.5f));
                            float _9172 = (_9170 >= 1.0f) ? 0.999999940395355224609375f : _9170;
                            float _9173 = mad(_9126, clamp(_9164, 0.0f, 1.0f), _8986);
                            precise float _9174 = _9156 - _9157;
                            precise float _9175 = _9155 - _9158;
                            precise float _9176 = _9157 - _9158;
                            precise float _9177 = _9066 * _9155;
                            bool _9178 = _9066 == 0.0f;
                            precise float _9182 = _9174 - _9175;
                            precise float _9183 = _9066 * _9175;
                            precise float _9187 = (-0.0f) - _9066;
                            precise float _9188 = (-0.0f) - (_9177);
                            precise float _9190 = _9066 * _9176;
                            float _9194 = mad(_9176, _9163, _9158);
                            precise float _9195 = _9066 * _9182;
                            precise float _9199 = _9100 * _9173;
                            bool _9201 = _9173 == 0.0f;
                            float _9204 = mad(_9066, _9156, mad(_9187, _9176, _9188));
                            precise float _9206 = _9156 - _9155;
                            float _9207 = mad(_9195, _9163, _9183);
                            float _9209 = mad(_9204, _9172, _9190);
                            precise float _9212 = _9133 * _9207;
                            float _9216 = _9212;
                            precise float _9218 = _9129 * _9209;
                            float _9221 = _9218;
                            precise float _9222 = mad(_9206, _9163, _9155) - _9194;
                            precise float _9223 = _9216 * _9216;
                            precise float _9225 = _9116 * _9173;
                            float _9230 = mad(asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9019 < _3324) ? 256u : _9019), 2147483584u) >> 2u) * 4 + 0)), mad(_9222, _9172, _9194), asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9011 < _3324) ? 244u : _9011), 2147483584u) >> 2u) * 4 + 0)));
                            float _9232 = rsqrt(mad(_9145, _9145, mad(_9221, _9221, _9223)));
                            precise float _9234 = _9108 * _9173;
                            precise float _9238 = _9221 * _9232;
                            bool _9240 = _9232 == 0.0f;
                            float _9242 = ((_9221 == 0.0f) || _9240) ? 0.0f : _9238;
                            precise float _9243 = _9216 * _9232;
                            float _9246 = ((_9216 == 0.0f) || _9240) ? 0.0f : _9243;
                            precise float _9247 = (-0.0f) - _9145;
                            precise float _9248 = _9232 * _9247;
                            float _9251 = (_9240 || (_9247 == 0.0f)) ? 0.0f : _9248;
                            uint _9747;
                            uint _9748;
                            uint _9749;
                            uint _9750;
                            uint _9751;
                            uint _9752;
                            uint _9753;
                            uint _9754;
                            uint _9755;
                            uint _9756;
                            uint _9757;
                            if (_9091 == 0u)
                            {
                                _9747 = 0u;
                                _9748 = 0u;
                                _9749 = 0u;
                                _9750 = asuint(_9232);
                                _9751 = asuint(_9145);
                                _9752 = asuint(_9216);
                                _9753 = asuint(_9207);
                                _9754 = asuint(_9204);
                                _9755 = asuint(_9209);
                                _9756 = _8948;
                                _9757 = _8949;
                            }
                            else
                            {
                                precise float _9252 = _7550 - _9230;
                                precise float _9254 = _9230 - _7550;
                                uint _9261;
                                uint _9263;
                                uint _9265;
                                uint _9709;
                                uint _9711;
                                uint _9718;
                                uint _9724;
                                uint _9732;
                                uint _9738;
                                uint _9655;
                                uint _9656;
                                uint _9657;
                                uint _9256 = 0u;
                                uint _9258 = 0u;
                                uint _9260 = 0u;
                                uint _9262 = 0u;
                                uint _9264 = 0u;
                                float _9299;
                                uint _9318;
                                float _9520;
                                float _9529;
                                float _9538;
                                float _9546;
                                float _9555;
                                float _9564;
                                float _9573;
                                bool _9574;
                                float _9596;
                                uint _9597;
                                float _9598;
                                uint _9599;
                                float _9600;
                                uint _9601;
                                for (;;)
                                {
                                    uint _9266 = _9258 * 144u;
                                    uint _9267 = _9266 + 128u;
                                    uint _9276 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 2656u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                    bool _9278 = (_9276 >> 31u) != 0u;
                                    uint _9281 = min((_9278 ? 606783u : _9276), 999999u);
                                    uint _9291 = _9278 ? (_9276 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_9276, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                    uint _9292 = _9267 + _9291;
                                    _9299 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9292 < _9291) ? _9267 : _9292), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9300 = _9267 + 4u;
                                    uint _9301 = _9300 + _9291;
                                    float _9308 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9301 < _9291) ? _9300 : _9301), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9309 = _9267 + 8u;
                                    uint _9310 = _9309 + _9291;
                                    _9318 = asuint(asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9310 < _9291) ? _9309 : _9310), 2147483584u) >> 2u) * 4 + 0)));
                                    uint _9319 = _9267 + 12u;
                                    uint _9320 = _9319 + _9291;
                                    uint _9329 = _9266 + _9291;
                                    uint _9337 = _9266 + 4u;
                                    uint _9338 = _9337 + _9291;
                                    uint _9346 = _9266 + 8u;
                                    uint _9347 = _9346 + _9291;
                                    uint _9355 = _9266 + 24u;
                                    uint _9356 = _9355 + _9291;
                                    float _9363 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9356 < _9291) ? _9355 : _9356), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9364 = _9355 + 4u;
                                    uint _9365 = _9364 + _9291;
                                    precise float _9374 = _7548 - asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9338 < _9291) ? _9337 : _9338), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _9375 = _7550 - asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9347 < _9291) ? _9346 : _9347), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _9376 = _7549 - asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9329 < _9291) ? _9266 : _9329), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _9377 = (-0.0f) - _9374;
                                    precise float _9379 = _9308 * _9375;
                                    precise float _9384 = _9363 * _9376;
                                    float4 _9398 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9320 < _9291) ? _9319 : _9320), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float2(_9384, mad(_9377, asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9365 < _9291) ? _9364 : _9365), 2147483584u) >> 2u) * 4 + 0)), 1.0f)), _9379);
                                    uint _9403 = _9266 + 64u;
                                    uint _9404 = _9266 + 112u;
                                    uint _9405 = _9403 + _9291;
                                    uint _9413 = _9403 + 4u;
                                    uint _9414 = _9413 + _9291;
                                    uint _9422 = _9403 + 8u;
                                    uint _9423 = _9422 + _9291;
                                    uint _9431 = _9266 + 80u;
                                    uint _9432 = _9266 + 52u;
                                    uint _9433 = _9431 + _9291;
                                    float _9440 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9433 < _9291) ? _9431 : _9433), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9441 = _9431 + 4u;
                                    uint _9442 = _9441 + _9291;
                                    float _9449 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9442 < _9291) ? _9441 : _9442), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9450 = _9431 + 8u;
                                    uint _9451 = _9450 + _9291;
                                    float _9458 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9451 < _9291) ? _9450 : _9451), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9459 = _9266 + 96u;
                                    uint _9460 = _9404 + _9291;
                                    uint _9468 = _9404 + 4u;
                                    uint _9469 = _9468 + _9291;
                                    uint _9477 = _9404 + 8u;
                                    uint _9478 = _9477 + _9291;
                                    uint _9486 = _9459 + _9291;
                                    uint _9494 = _9459 + 4u;
                                    uint _9495 = _9494 + _9291;
                                    uint _9503 = _9459 + 8u;
                                    uint _9504 = _9503 + _9291;
                                    uint _9512 = _9266 + 36u;
                                    uint _9513 = _9432 + _9291;
                                    _9520 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9513 < _9291) ? _9432 : _9513), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9521 = _9432 + 4u;
                                    uint _9522 = _9521 + _9291;
                                    _9529 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9522 < _9291) ? _9521 : _9522), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9530 = _9432 + 8u;
                                    uint _9531 = _9530 + _9291;
                                    _9538 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9531 < _9291) ? _9530 : _9531), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9539 = _9512 + _9291;
                                    _9546 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9539 < _9291) ? _9512 : _9539), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9547 = _9512 + 4u;
                                    uint _9548 = _9547 + _9291;
                                    _9555 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9548 < _9291) ? _9547 : _9548), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9556 = _9512 + 8u;
                                    uint _9557 = _9556 + _9291;
                                    _9564 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9557 < _9291) ? _9556 : _9557), 2147483584u) >> 2u) * 4 + 0));
                                    uint _9565 = _9512 + 12u;
                                    uint _9566 = _9565 + _9291;
                                    _9573 = asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9566 < _9291) ? _9565 : _9566), 2147483584u) >> 2u) * 4 + 0));
                                    _9574 = _9318 != 1u;
                                    precise float _9575 = _9398.x - asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9405 < _9291) ? _9403 : _9405), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _9576 = _9398.z - asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9423 < _9291) ? _9422 : _9423), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _9577 = _9398.y - asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9414 < _9291) ? _9413 : _9414), 2147483584u) >> 2u) * 4 + 0));
                                    precise float _9578 = _9575 * _9440;
                                    precise float _9584 = _9577 * _9449;
                                    precise float _9590 = _9576 * _9458;
                                    _9596 = mad(clamp(_9584, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9469 < _9291) ? _9468 : _9469), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9495 < _9291) ? _9494 : _9495), 2147483584u) >> 2u) * 4 + 0)));
                                    _9597 = asuint(_9596);
                                    _9598 = mad(clamp(_9590, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9478 < _9291) ? _9477 : _9478), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9504 < _9291) ? _9503 : _9504), 2147483584u) >> 2u) * 4 + 0)));
                                    _9599 = asuint(_9598);
                                    _9600 = mad(clamp(_9578, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9460 < _9291) ? _9404 : _9460), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_9281).Load<uint>((min(((_9486 < _9291) ? _9459 : _9486), 2147483584u) >> 2u) * 4 + 0)));
                                    _9601 = asuint(_9600);
                                    if (_9574)
                                    {
                                        uint _20311;
                                        uint _20312;
                                        uint _20313;
                                        if (_9318 != 2u)
                                        {
                                            _20311 = _9597;
                                            _20312 = _9601;
                                            _20313 = _9599;
                                        }
                                        else
                                        {
                                            precise float _9626 = _9596 * _9596;
                                            float _9628 = mad(_9598, _9598, mad(_9600, _9600, _9626));
                                            float _9638 = asfloat(((9.9999997473787516355514526367188e-05f < _9628) && (_8387 && (_8384 && (_3345 ? true : (_3015 ? false : true))))) ? asuint(rsqrt(_9628)) : 0u);
                                            precise float _9639 = _9638 * _9600;
                                            bool _9640 = _9638 == 0.0f;
                                            precise float _9645 = _9638 * _9596;
                                            precise float _9650 = _9638 * _9598;
                                            _20311 = asuint((_9640 || (_9596 == 0.0f)) ? 0.0f : _9645);
                                            _20312 = asuint((_9640 || (_9600 == 0.0f)) ? 0.0f : _9639);
                                            _20313 = asuint((_9640 || (_9598 == 0.0f)) ? 0.0f : _9650);
                                        }
                                        _9655 = _20311;
                                        _9656 = _20312;
                                        _9657 = _20313;
                                    }
                                    else
                                    {
                                        precise float _9602 = _9596 * _9596;
                                        float _9603 = mad(_9600, _9600, _9602);
                                        float _9613 = asfloat(((9.9999997473787516355514526367188e-05f < _9603) && (_8387 && (_8384 && (_3345 ? true : (_3015 ? false : true))))) ? asuint(rsqrt(_9603)) : 0u);
                                        precise float _9614 = _9613 * _9600;
                                        bool _9615 = _9613 == 0.0f;
                                        precise float _9620 = _9613 * _9596;
                                        _9655 = asuint((_9615 || (_9596 == 0.0f)) ? 0.0f : _9620);
                                        _9656 = asuint((_9615 || (_9600 == 0.0f)) ? 0.0f : _9614);
                                        _9657 = _9599;
                                    }
                                    precise float _9658 = _9252 - _9529;
                                    precise float _9659 = _9573 + _9254;
                                    float _9660 = asfloat(_9657);
                                    precise float _9661 = _9564 * _9660;
                                    float _9665 = _9661;
                                    uint _9259 = _9258 + 1u;
                                    precise float _9666 = _9658 * _9538;
                                    float _9671 = clamp(_9666, 0.0f, 1.0f);
                                    uint _9672 = asuint(_9671);
                                    precise float _9673 = _9659 * _9520;
                                    float _9678 = clamp(_9673, 0.0f, 1.0f);
                                    uint _9679 = asuint(_9678);
                                    precise float _9682 = _9546 * _9678;
                                    precise float _9695 = _9555 * _9671;
                                    bool _9704 = _8387 && (_8384 && (_3345 ? true : (_3015 ? false : true)));
                                    precise float _9708 = 1.0f - ((((_9672 | _9679) & 2147483647u) == 0u) ? asfloat(_9672 & _9679) : max(_9671, _9678));
                                    _9709 = asuint(_9708);
                                    _9711 = ((0.0f < _9671) && _9704) ? asuint(_9695) : asuint(_9682);
                                    float _9712 = asfloat(((1.0f > _9671) && _9704) ? 1065353216u : 0u);
                                    precise float _9713 = _9299 * _9712;
                                    float _9717 = _9713;
                                    _9718 = asuint(_9717);
                                    precise float _9719 = _9665 * _9708;
                                    float _9723 = _9719;
                                    _9724 = asuint(_9723);
                                    float _9725 = asfloat(_9711);
                                    float _9726 = asfloat(_9656);
                                    precise float _9727 = _9725 * _9726;
                                    bool _9728 = _9725 == 0.0f;
                                    float _9731 = _9727;
                                    _9732 = asuint(_9731);
                                    float _9733 = asfloat(_9655);
                                    precise float _9734 = _9725 * _9733;
                                    float _9737 = _9734;
                                    _9738 = asuint(_9737);
                                    _9261 = asuint(mad(_9723, _9717, asfloat(_9260)));
                                    _9265 = asuint(mad(_9731, _9717, asfloat(_9264)));
                                    _9263 = asuint(mad(_9737, _9717, asfloat(_9262)));
                                    uint _9257 = _9256 + 1u;
                                    if ((_9259 == _9091) || (_9257 >= 1048576u))
                                    {
                                        break;
                                    }
                                    else
                                    {
                                        _9256 = _9257;
                                        _9258 = _9259;
                                        _9260 = _9261;
                                        _9262 = _9263;
                                        _9264 = _9265;
                                        continue;
                                    }
                                }
                                _9747 = _9261;
                                _9748 = _9263;
                                _9749 = _9265;
                                _9750 = asuint(_9252);
                                _9751 = asuint(_9254);
                                _9752 = _9738;
                                _9753 = _9732;
                                _9754 = _9724;
                                _9755 = _9711;
                                _9756 = _9709;
                                _9757 = _9718;
                            }
                            precise float _9759 = asfloat(_9748) + (_9234);
                            precise float _9761 = asfloat(_9749) + (_9199);
                            precise float _9763 = asfloat(_9747) + (_9225);
                            precise float _9764 = _9246 * _9759;
                            precise float _9771 = (-0.0f) - mad(_9251, _9763, mad(_9242, _9761, _9764));
                            float _9772 = mad(_9246, _9771, _9759);
                            float _9773 = mad(_9242, _9771, _9761);
                            float _9774 = mad(_9251, _9771, _9763);
                            precise float _9775 = _9772 * _9772;
                            float _9777 = mad(_9774, _9774, mad(_9773, _9773, _9775));
                            bool _9781 = (0.001000000047497451305389404296875f < _9777) && (_3345 || _3822);
                            precise float _9782 = _9761 * _9761;
                            float _9785 = _9781 ? rsqrt(_9777) : 0.0f;
                            precise float _9790 = _9785 * _9773;
                            bool _9791 = _9785 == 0.0f;
                            float _9795 = _9781 ? ((_9791 || (_9773 == 0.0f)) ? 0.0f : _9790) : _9773;
                            precise float _9796 = _9785 * _9772;
                            float _9800 = _9781 ? ((_9791 || (_9772 == 0.0f)) ? 0.0f : _9796) : _9772;
                            precise float _9801 = _9785 * _9774;
                            float _9805 = _9781 ? ((_9791 || (_9774 == 0.0f)) ? 0.0f : _9801) : _9774;
                            float _9807 = _9781 ? sqrt(_9781 ? mad(_9763, _9763, _9781 ? mad(_9759, _9759, _9781 ? _9782 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
                            precise float _9808 = _9795 * _9807;
                            bool _9810 = _9807 == 0.0f;
                            precise float _9814 = _9800 * _9807;
                            precise float _9819 = _9805 * _9807;
                            precise float _9824 = _9230 - _7550;
                            precise float _9825 = (_9781 ? (((_9805 == 0.0f) || _9810) ? 0.0f : _9819) : 0.0f) - _9763;
                            precise float _9826 = (_9781 ? (((_9800 == 0.0f) || _9810) ? 0.0f : _9814) : 0.0f) - _9759;
                            precise float _9827 = (_9781 ? (((_9795 == 0.0f) || _9810) ? 0.0f : _9808) : 0.0f) - _9761;
                            uint _9828 = 224u + _3324;
                            uint _9836 = 228u + _3324;
                            float _9843 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9836 < _3324) ? 228u : _9836), 2147483584u) >> 2u) * 4 + 0));
                            uint _9844 = 232u + _3324;
                            float _9851 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9844 < _3324) ? 232u : _9844), 2147483584u) >> 2u) * 4 + 0));
                            precise float _9852 = asfloat(heap_ByteAddressBuffer(_3314).Load<uint>((min(((_9828 < _3324) ? 224u : _9828), 2147483584u) >> 2u) * 4 + 0)) + _9824;
                            precise float _9853 = _9852 * _9843;
                            float _9858 = clamp(_9853, 0.0f, 1.0f);
                            precise float _9859 = _9851 * _9858;
                            float _9863 = _9859;
                            float _9864 = mad(_9863, _9826, _9759);
                            float _9865 = mad(_9863, _9827, _9761);
                            float _9866 = mad(_9863, _9825, _9763);
                            precise float _9868 = asfloat(_8938) - _9864;
                            precise float _9870 = asfloat(_8937) - _9865;
                            precise float _9872 = asfloat(_8939) - _9866;
                            _20298 = asuint(mad(_9870, _8386, _9865));
                            _20299 = asuint(mad(_9868, _8386, _9864));
                            _20300 = asuint(mad(_9872, _8386, _9866));
                            _20301 = asuint(_9777);
                            _20302 = _9749;
                            _20303 = _9750;
                            _20304 = _9751;
                            _20305 = _9752;
                            _20306 = _9753;
                            _20307 = _9754;
                            _20308 = _9755;
                            _20309 = _9756;
                            _20310 = _9757;
                        }
                        _9879 = _20298;
                        _9880 = _20299;
                        _9881 = _20300;
                        _9882 = _20301;
                        _9883 = _20302;
                        _9884 = _20303;
                        _9885 = _20304;
                        _9886 = _20305;
                        _9887 = _20306;
                        _9888 = _20307;
                        _9889 = _20308;
                        _9890 = _20309;
                        _9891 = _20310;
                    }
                    float _9893 = asfloat(_9879);
                    precise float _9894 = _5779 * _9893;
                    float _9897 = (_5938 || (_9893 == 0.0f)) ? 0.0f : _9894;
                    float _9898 = asfloat(_9880);
                    precise float _9899 = _5779 * _9898;
                    float _9902 = (_5938 || (_9898 == 0.0f)) ? 0.0f : _9899;
                    uint _9906 = (12616645u * (((_3280 + _6044) << 8u) >> 8u)) + 1013904223u;
                    float _9907 = asfloat(_9881);
                    precise float _9908 = _5779 * _9907;
                    float _9911 = (_5938 || (_9907 == 0.0f)) ? 0.0f : _9908;
                    precise float _9912 = _9897 * _1451;
                    bool _9913 = _9897 == 0.0f;
                    uint _9916 = _3281 + 12u;
                    uint _9917 = _3281 + 44u;
                    uint _9921 = (12616645u * ((_9906 << 8u) >> 8u)) + 1013904223u;
                    uint _9926 = (12616645u * ((_9921 << 8u) >> 8u)) + _9906;
                    float _9927 = mad(_1453, _9911, mad(_1452, _9902, (_9913 || _5954) ? 0.0f : _9912));
                    uint _9931 = (12616645u * ((_9926 << 8u) >> 8u)) + _9921;
                    precise float _9933 = _5926 * _9927;
                    uint _9938 = _9916 + _3276;
                    uint _9947 = _9916 + 4u;
                    uint _9948 = _9947 + _3276;
                    uint _9956 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_9948 < _3276) ? _9947 : _9948), 2147483584u) >> 2u) * 4 + 0)));
                    uint _9957 = _9916 + 8u;
                    uint _9958 = _9957 + _3276;
                    uint _9966 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_9958 < _3276) ? _9957 : _9958), 2147483584u) >> 2u) * 4 + 0)));
                    uint _9967 = _9916 + 12u;
                    uint _9968 = _9967 + _3276;
                    uint _9976 = asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_9968 < _3276) ? _9967 : _9968), 2147483584u) >> 2u) * 4 + 0)));
                    uint _9977 = _9916 + 16u;
                    uint _9978 = _9977 + _3276;
                    float _9985 = asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_9978 < _3276) ? _9977 : _9978), 2147483584u) >> 2u) * 4 + 0));
                    uint _9986 = _9916 + 20u;
                    uint _9987 = _9986 + _3276;
                    float _9994 = asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_9987 < _3276) ? _9986 : _9987), 2147483584u) >> 2u) * 4 + 0));
                    uint _9995 = _9916 + 24u;
                    uint _9996 = _9995 + _3276;
                    float _10003 = asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_9996 < _3276) ? _9995 : _9996), 2147483584u) >> 2u) * 4 + 0));
                    uint _10004 = _9916 + 28u;
                    uint _10005 = _10004 + _3276;
                    float _10012 = asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_10005 < _3276) ? _10004 : _10005), 2147483584u) >> 2u) * 4 + 0));
                    uint _10013 = _9917 + _3276;
                    float _10020 = asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_10013 < _3276) ? _9917 : _10013), 2147483584u) >> 2u) * 4 + 0));
                    uint _10021 = _9917 + 4u;
                    uint _10022 = _10021 + _3276;
                    float _10029 = asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_10022 < _3276) ? _10021 : _10022), 2147483584u) >> 2u) * 4 + 0));
                    uint _10030 = _9917 + 8u;
                    uint _10031 = _10030 + _3276;
                    float _10038 = asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_10031 < _3276) ? _10030 : _10031), 2147483584u) >> 2u) * 4 + 0));
                    uint _10041 = (_9931 >> 12u) ^ _9931;
                    uint _10045 = (12616645u * ((_10041 << 8u) >> 8u)) + ((_9926 >> 12u) ^ _9926);
                    uint _10047 = (_10045 >> 12u) ^ _10045;
                    uint _10051 = (12616645u * ((_10045 << 8u) >> 8u)) + _10041;
                    uint _10055 = (12616645u * ((_10047 << 8u) >> 8u)) + 1013904223u;
                    uint _10060 = (12616645u * ((_10055 << 8u) >> 8u)) + 1013904223u;
                    uint _10065 = (12616645u * ((_10060 << 8u) >> 8u)) + _10055;
                    precise float _10066 = float(16777215u & _10047) + _5993;
                    uint _10070 = (12616645u * ((_10065 << 8u) >> 8u)) + _10060;
                    precise float _10074 = _9897 * _1429;
                    precise float _10077 = _9897 * _1542;
                    uint _10080 = (_10070 >> 12u) ^ _10070;
                    uint _10086 = (12616645u * ((_10080 << 8u) >> 8u)) + ((_10065 >> 12u) ^ _10065);
                    float _10087 = mad(_1431, _9911, mad(_1430, _9902, (_9913 || _5958) ? 0.0f : _10074));
                    float _10088 = mad(_1544, _9911, mad(_1543, _9902, (_9913 || _5962) ? 0.0f : _10077));
                    uint _10092 = (12616645u * ((_10086 << 8u) >> 8u)) + _10080;
                    precise float _10093 = _5935 * _10087;
                    uint _10103 = _3281 + 56u;
                    precise float _10104 = _5945 * _10088;
                    float _10111 = asfloat(_5927 ? asuint((_6021 || (_9927 == 0.0f)) ? 0.0f : _9933) : 0u);
                    precise float _10112 = _10111 * _10111;
                    uint _10114 = _10103 + _3276;
                    uint _10122 = _10103 + 4u;
                    uint _10123 = _10122 + _3276;
                    uint _10131 = _10103 + 8u;
                    uint _10132 = _10131 + _3276;
                    uint _10140 = _3281 + 68u;
                    float _10143 = asfloat(_5928 ? asuint((_5995 || (_10087 == 0.0f)) ? 0.0f : _10093) : 0u);
                    uint _10146 = _10140 + _3276;
                    uint _10154 = _10140 + 4u;
                    uint _10155 = _10154 + _3276;
                    float _10162 = asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_10155 < _3276) ? _10154 : _10155), 2147483584u) >> 2u) * 4 + 0));
                    uint _10163 = _10140 + 8u;
                    uint _10164 = _10163 + _3276;
                    float _10172 = mad(1.1920928955078125e-07f, float((16777215u & _10092) ^ (_10092 >> 12u)), -1.0f);
                    float _10175 = asfloat(_5944 ? asuint((_6001 || (_10088 == 0.0f)) ? 0.0f : _10104) : 0u);
                    float _10176 = mad(_10175, _10175, mad(_10143, _10143, _10112));
                    float _10177 = mad(1.1920928955078125e-07f, float((16777215u & _10086) ^ (_10086 >> 12u)), -1.0f);
                    precise float _10178 = _10172 * _10172;
                    precise float _10184 = (-0.0f) - spvUnpackHalf2x16(_9956).x;
                    float _10187 = sqrt(_10176);
                    precise float _10190 = _2182 - asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_10123 < _3276) ? _10122 : _10123), 2147483584u) >> 2u) * 4 + 0));
                    precise float _10191 = 1.0f / mad(spvUnpackHalf2x16(_9956 >> 16u).x, 1.0f, _10184);
                    precise float _10192 = _2141 - asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_10114 < _3276) ? _10103 : _10114), 2147483584u) >> 2u) * 4 + 0));
                    precise float _10193 = float((16777215u & _10051) ^ (_10051 >> 12u)) + _6007;
                    float _10194 = mad(_10187, 1.0f, _10184);
                    uint _10195 = asuint(_10194);
                    float _10196 = rsqrt(mad(_10177, _10177, _10178));
                    precise float _10197 = _10162 * _10190;
                    float _10204 = mad(spvUnpackHalf2x16(_9966).x, 0.00999999977648258209228515625f, 0.0f);
                    float _10208 = mad(spvUnpackHalf2x16(_9966 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                    float _10209 = rsqrt(_10176);
                    precise float _10211 = _2221 - asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_10132 < _3276) ? _10131 : _10132), 2147483584u) >> 2u) * 4 + 0));
                    uint _10212 = asuint(_10211);
                    precise float _10213 = _10208 * _7046;
                    float _10216 = _10213;
                    precise float _10217 = _10204 * _7046;
                    float _10220 = _10217;
                    precise float _10221 = 5.9604644775390625e-08f * _10066;
                    float _10223 = _10221;
                    precise float _10224 = _10194 * _10191;
                    precise float _10230 = 5.9604644775390625e-08f * _10193;
                    float _10232 = _10230;
                    precise float _10233 = _10172 * _10196;
                    bool _10235 = _10196 == 0.0f;
                    float _10237 = ((_10172 == 0.0f) || _10235) ? 0.0f : _10233;
                    uint _10238 = asuint(_10237);
                    precise float _10239 = _10177 * _10196;
                    float _10242 = ((_10177 == 0.0f) || _10235) ? 0.0f : _10239;
                    uint _10243 = asuint(_10242);
                    float _10245 = clamp(mad(_10211, asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_10164 < _3276) ? _10163 : _10164), 2147483584u) >> 2u) * 4 + 0)), mad(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_10146 < _3276) ? _10140 : _10146), 2147483584u) >> 2u) * 4 + 0)), _10192, _10197)), 0.0f, 1.0f);
                    float _10249 = mad(spvUnpackHalf2x16(asuint(asfloat(heap_ByteAddressBuffer(_3264).Load<uint>((min(((_9938 < _3276) ? _9916 : _9938), 2147483584u) >> 2u) * 4 + 0))) >> 16u).x, clamp(((_10194 == 0.0f) || (_10191 == 0.0f)) ? 0.0f : _10224, 0.0f, 1.0f), 0.0f);
                    float _10250 = mad(_10220, _10237, _10232);
                    float _10251 = mad(_10220, _10242, _10223);
                    float _10252 = mad(_10216, _10237, _10232);
                    float _10253 = mad(_10216, _10242, _10223);
                    uint _10254 = 0u;
                    uint _10256 = _10212;
                    uint _10258 = _10243;
                    uint _10255;
                    uint _10257;
                    uint _10259;
                    bool _10285;
                    for (;;)
                    {
                        uint _10260 = WaveReadLaneFirst(_6895);
                        uint _10261 = WaveReadLaneFirst(_6896);
                        uint _10262 = WaveReadLaneFirst(_6897);
                        uint _10263 = WaveReadLaneFirst(_6898);
                        bool _10268 = (uint64_t(_10260) | (uint64_t(_10261) << 32ull)) == _7168;
                        bool _10273 = (uint64_t(_10262) | (uint64_t(_10263) << 32ull)) == _7177;
                        bool _10274 = _10273 && _10268;
                        float4 _10276 = heap_Texture2D_float4(_7189).SampleLevel(heap_sampler(_7192), float2(_10251, _10250), 0.0f);
                        _10257 = _10274 ? asuint(_10276.x) : _10256;
                        _10259 = _10274 ? asuint(_10276.y) : _10258;
                        _10255 = _10254 + 1u;
                        _10285 = (_10273 ? (!_10268) : true) && (_10255 < 1048576u);
                        if (_10285)
                        {
                            _10254 = _10255;
                            _10256 = _10257;
                            _10258 = _10259;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    float _10286 = asfloat(_10257);
                    float _10288 = asfloat(_10259);
                    uint _10290 = 0u;
                    uint _10292 = _10238;
                    uint _10294 = _10195;
                    uint _10291;
                    uint _10293;
                    uint _10295;
                    bool _10321;
                    for (;;)
                    {
                        uint _10296 = WaveReadLaneFirst(_6895);
                        uint _10297 = WaveReadLaneFirst(_6896);
                        uint _10298 = WaveReadLaneFirst(_6897);
                        uint _10299 = WaveReadLaneFirst(_6898);
                        bool _10304 = (uint64_t(_10296) | (uint64_t(_10297) << 32ull)) == _7168;
                        bool _10309 = (uint64_t(_10298) | (uint64_t(_10299) << 32ull)) == _7177;
                        bool _10310 = _10309 && _10304;
                        float4 _10312 = heap_Texture2D_float4(_7189).SampleLevel(heap_sampler(_7192), float2(_10253, _10252), 0.0f);
                        _10293 = _10310 ? asuint(_10312.x) : _10292;
                        _10295 = _10310 ? asuint(_10312.y) : _10294;
                        _10291 = _10290 + 1u;
                        _10321 = (_10309 ? (!_10304) : true) && (_10291 < 1048576u);
                        if (_10321)
                        {
                            _10290 = _10291;
                            _10292 = _10293;
                            _10294 = _10295;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    bool _10323 = 9.9999997473787516355514526367188e-05f < _10187;
                    uint _10324 = (_3299 >> 6u) & 28u;
                    uint _10330 = ((_10324 + 32324u) - 32260u) >> 2u;
                    uint _10336 = ((_10324 + 32356u) - 32260u) >> 2u;
                    precise float _10341 = _10143 * _10209;
                    bool _10343 = _10209 == 0.0f;
                    precise float _10347 = _10111 * _10209;
                    precise float _10353 = asfloat(_10293) - _10286;
                    precise float _10354 = _10353 * 2.0f;
                    precise float _10355 = _10175 * _10209;
                    precise float _10369 = asfloat(_10295) - _10288;
                    precise float _10370 = _10369 * 2.0f;
                    float _10371 = mad(_10354, _10249, mad(_10286, 2.0f, -1.0f));
                    precise float _10372 = _10245 * _10245;
                    float2 _10376 = spvUnpackHalf2x16(_9976);
                    float _10377 = _10376.x;
                    precise float _10378 = (-0.0f) - _10377;
                    float _10380 = asfloat(_10323 ? asuint(((_10143 == 0.0f) || _10343) ? 0.0f : _10341) : 0u);
                    precise float _10381 = _10003 * _10380;
                    bool _10382 = _10003 == 0.0f;
                    bool _10383 = _10380 == 0.0f;
                    uint _10388 = ((_10324 + 32260u) - 32260u) >> 2u;
                    precise float _10393 = _10029 * _10380;
                    bool _10394 = _10029 == 0.0f;
                    float _10397 = mad(_10370, _10249, mad(_10288, 2.0f, -1.0f));
                    float _10398 = mad(_10249, mad(spvUnpackHalf2x16(_9976 >> 16u).x, 1.0f, _10378), _10377);
                    uint _10400 = ((_10324 + 32292u) - 32260u) >> 2u;
                    float _10406 = asfloat(_10323 ? asuint(((_10111 == 0.0f) || _10343) ? 0.0f : _10347) : 0u);
                    float _10410 = mad(_10372, asfloat(_102[(_10336 > 78u) ? 78u : _10336]), asfloat(_102[(_10330 > 78u) ? 78u : _10330]));
                    precise float _10411 = 1.0f / ((((953267991u | _3366) & 2147483647u) == 0u) ? asfloat(953267991u & _3366) : max(9.9999997473787516355514526367188e-05f, _3365));
                    precise float _10413 = _10371 * _10398;
                    bool _10415 = _10398 == 0.0f;
                    float _10418 = asfloat(_10323 ? asuint(((_10175 == 0.0f) || _10343) ? 0.0f : _10355) : 0u);
                    precise float _10420 = _10410 * _10245;
                    float _10424 = _10420;
                    precise float _10425 = _9985 * _10249;
                    float _10429 = ((_9985 == 0.0f) || (_10249 == 0.0f)) ? 0.0f : _10425;
                    precise float _10431 = _10397 * _10398;
                    precise float _10435 = _10372 * _10372;
                    precise float _10436 = _10038 * _9994;
                    bool _10437 = _10038 == 0.0f;
                    bool _10438 = _9994 == 0.0f;
                    float _10441 = mad(mad(_10012, _10418, mad(_9994, _10406, (_10382 || _10383) ? 0.0f : _10381)), _10429, ((_10371 == 0.0f) || _10415) ? 0.0f : _10413);
                    precise float _10442 = _10424 * _10411;
                    float _10446 = ((_10424 == 0.0f) || (_10411 == 0.0f)) ? 0.0f : _10442;
                    float _10447 = mad(mad(_10038, _10418, mad(_10020, _10406, (_10394 || _10383) ? 0.0f : _10393)), _10429, ((_10397 == 0.0f) || _10415) ? 0.0f : _10431);
                    float _10448 = asfloat(_102[(_10388 > 78u) ? 78u : _10388]);
                    precise float _10449 = _10448 * _10372;
                    precise float _10454 = _10029 * _10012;
                    bool _10455 = _10012 == 0.0f;
                    precise float _10458 = _10020 * _10003;
                    bool _10459 = _10020 == 0.0f;
                    precise float _10462 = _10446 * _10441;
                    bool _10463 = _10446 == 0.0f;
                    bool _10464 = _10441 == 0.0f;
                    float _10466 = (_10463 || _10464) ? 0.0f : _10462;
                    precise float _10467 = _10446 * _10447;
                    bool _10468 = _10447 == 0.0f;
                    float _10470 = (_10463 || _10468) ? 0.0f : _10467;
                    float _10472 = mad(asfloat(_102[(_10400 > 78u) ? 78u : _10400]), _10435, _10449);
                    precise float _10473 = (-0.0f) - (_10454);
                    float _10474 = mad(_10038, _10003, _10473);
                    precise float _10475 = (-0.0f) - (_10436);
                    float _10476 = mad(_10020, _10012, _10475);
                    float _10477 = mad(_10466, _10466, 1.0f);
                    float _10478 = mad(_10470, _10470, 1.0f);
                    precise float _10479 = 1.0f / _10466;
                    precise float _10480 = _10472 * _10441;
                    bool _10481 = _10472 == 0.0f;
                    float _10483 = (_10481 || _10464) ? 0.0f : _10480;
                    precise float _10484 = _10472 * _10447;
                    float _10486 = (_10481 || _10468) ? 0.0f : _10484;
                    precise float _10489 = (-0.0f) - (_10458);
                    float _10490 = mad(_10029, _9994, _10489);
                    precise float _10493 = _9994 * _10483;
                    bool _10494 = _10483 == 0.0f;
                    precise float _10497 = _10003 * _10483;
                    precise float _10500 = _10020 * _10486;
                    bool _10501 = _10486 == 0.0f;
                    float _10503 = (_10459 || _10501) ? 0.0f : _10500;
                    precise float _10506 = _10483 * _10479;
                    float _10509 = (_10494 || (_10479 == 0.0f)) ? 0.0f : _10506;
                    precise float _10510 = _10012 * _10483;
                    precise float _10513 = 1.0f / _10470;
                    precise float _10514 = (-1.0f) + sqrt(_10477);
                    precise float _10515 = (-1.0f) + sqrt(_10478);
                    precise float _10516 = _10509 * _10514;
                    float _10522 = rsqrt(_10477);
                    precise float _10523 = _10029 * _10486;
                    precise float _10526 = _10486 * _10513;
                    float _10529 = (_10501 || (_10513 == 0.0f)) ? 0.0f : _10526;
                    precise float _10533 = _10038 * _10486;
                    float _10536 = rsqrt(_10478);
                    precise float _10537 = _10529 * _10515;
                    float _10543 = asfloat((0.001000000047497451305389404296875f < abs(_10466)) ? asuint(((_10509 == 0.0f) || (_10514 == 0.0f)) ? 0.0f : _10516) : 0u);
                    precise float _10544 = (-0.0f) - ((_10438 || _10494) ? 0.0f : _10493);
                    float _10545 = mad(_10543, _10474, _10544);
                    precise float _10546 = (-0.0f) - ((_10455 || _10494) ? 0.0f : _10510);
                    float _10547 = mad(_10543, _10490, _10546);
                    precise float _10548 = (-0.0f) - ((_10382 || _10494) ? 0.0f : _10497);
                    float _10549 = mad(_10543, _10476, _10548);
                    precise float _10551 = _10545 * _10522;
                    bool _10553 = _10522 == 0.0f;
                    precise float _10556 = _10549 * _10522;
                    float _10560 = asfloat((0.001000000047497451305389404296875f < abs(_10470)) ? asuint(((_10529 == 0.0f) || (_10515 == 0.0f)) ? 0.0f : _10537) : 0u);
                    precise float _10561 = (-0.0f) - _10503;
                    precise float _10563 = (-0.0f) - ((_10394 || _10501) ? 0.0f : _10523);
                    float _10564 = mad(_10560, _10476, _10563);
                    precise float _10566 = (-0.0f) - ((_10437 || _10501) ? 0.0f : _10533);
                    precise float _10568 = _10547 * _10522;
                    precise float _10572 = (-0.0f) - mad(_10560, _10474, _10561);
                    precise float _10573 = (-0.0f) - (((_10545 == 0.0f) || _10553) ? 0.0f : _10551);
                    float _10574 = mad(_10572, _10536, _10573);
                    precise float _10575 = (-0.0f) - _10564;
                    precise float _10576 = (-0.0f) - (((_10549 == 0.0f) || _10553) ? 0.0f : _10556);
                    float _10577 = mad(_10575, _10536, _10576);
                    precise float _10578 = (-0.0f) - mad(_10560, _10490, _10566);
                    precise float _10579 = (-0.0f) - (((_10547 == 0.0f) || _10553) ? 0.0f : _10568);
                    float _10580 = mad(_10578, _10536, _10579);
                    precise float _10581 = _7539 - _10574;
                    precise float _10582 = _7536 - _10577;
                    precise float _10583 = _7542 - _10580;
                    _10590 = asuint(mad(_10583, _7121, _10580));
                    _10591 = asuint(mad(_10582, _7121, _10577));
                    _10592 = asuint(mad(_10581, _7121, _10574));
                    _10593 = asuint(_10564);
                    _10594 = asuint(_10490);
                    _10595 = asuint(_10503);
                    _10596 = _9882;
                    _10597 = _9883;
                    _10598 = _9884;
                    _10599 = _9885;
                    _10600 = _9886;
                    _10601 = _9887;
                    _10602 = _9888;
                    _10603 = _9889;
                    _10604 = _9890;
                    _10605 = _9891;
                }
                else
                {
                    _10590 = asuint(_7542);
                    _10591 = asuint(_7536);
                    _10592 = asuint(_7539);
                    _10593 = asuint(_7532);
                    _10594 = asuint(_7518);
                    _10595 = asuint(_7292);
                    _10596 = _6902;
                    _10597 = _7315;
                    _10598 = _6919;
                    _10599 = _7323;
                    _10600 = _7311;
                    _10601 = _7331;
                    _10602 = _7299;
                    _10603 = _6908;
                    _10604 = _6909;
                    _10605 = _6910;
                }
                uint _10613 = (12616645u * ((asuint(_6026) << 8u) >> 8u)) + 1013904223u;
                uint _10617 = (((_1128 << 8u) >> 8u) * 12616645u) + 1013904223u;
                precise float _10618 = _5950 * _5950;
                float _10619 = asfloat(_1129);
                float _10620 = mad(_3012, _10619, _7046);
                uint _10621 = asuint(_10620);
                uint _10625 = (_10617 << 8u) >> 8u;
                uint _10627 = (((_10613 << 8u) >> 8u) * _10625) + ((12616645u * ((asuint(_6008) << 8u) >> 8u)) + 1013904223u);
                uint _10630 = (_10627 << 8u) >> 8u;
                uint _10632 = (_10630 * _10625) + _10613;
                float _10634 = mad(_5969, _5969, mad(_5941, _5941, _10618));
                uint _10635 = asuint(_10634);
                uint _10639 = (_10630 * ((_10632 << 8u) >> 8u)) + _10617;
                uint _10643 = (_10632 >> 12u) ^ _10632;
                uint _10644 = (_10639 >> 12u) ^ _10639;
                uint _10648 = (_10644 << 8u) >> 8u;
                uint _10650 = (((_10643 << 8u) >> 8u) * _10648) + ((_10627 >> 12u) ^ _10627);
                uint _10652 = (_10650 << 8u) >> 8u;
                uint _10654 = (_10652 * _10648) + _10643;
                uint _10659 = (_10654 << 8u) >> 8u;
                uint _10663 = (12616645u * _10659) + 1013904223u;
                float _10665 = float(16777215u & _10650);
                uint _10669 = (12616645u * ((((_10652 * _10659) + _10644) << 8u) >> 8u)) + 1013904223u;
                float _10670 = float(16777215u & _10654);
                uint _10674 = (_10669 << 8u) >> 8u;
                uint _10676 = (((_10663 << 8u) >> 8u) * _10674) + ((12616645u * _10652) + 1013904223u);
                uint _10678 = (_10676 << 8u) >> 8u;
                uint _10680 = (_10678 * _10674) + _10663;
                uint _10685 = (_10678 * ((_10680 << 8u) >> 8u)) + _10669;
                precise float _10688 = 5.9604644775390625e-08f * _10670;
                float _10690 = _10688;
                uint _10692 = (_10680 >> 12u) ^ _10680;
                precise float _10693 = 0.00999999977648258209228515625f * _2901;
                float _10695 = _10693;
                uint _10700 = (((_10685 >> 12u) ^ _10685) << 8u) >> 8u;
                uint _10702 = (((_10692 << 8u) >> 8u) * _10700) + ((_10676 >> 12u) ^ _10676);
                float _10711 = mad(1.1920928955078125e-07f, float(16777215u & _10702), -1.0f);
                float _10712 = mad(1.1920928955078125e-07f, float(16777215u & ((((_10702 << 8u) >> 8u) * _10700) + _10692)), -1.0f);
                precise float _10713 = _10712 * _10712;
                float _10715 = rsqrt(mad(_10711, _10711, _10713));
                precise float _10716 = 0.00999999977648258209228515625f * _2900;
                float _10718 = _10716;
                precise float _10719 = _10718 * _10620;
                bool _10721 = _10620 == 0.0f;
                float _10723 = _10719;
                precise float _10724 = 5.9604644775390625e-08f * _10665;
                float _10726 = _10724;
                precise float _10727 = _10711 * _10715;
                bool _10729 = _10715 == 0.0f;
                float _10731 = ((_10711 == 0.0f) || _10729) ? 0.0f : _10727;
                uint _10732 = asuint(_10731);
                precise float _10733 = _10712 * _10715;
                float _10736 = ((_10712 == 0.0f) || _10729) ? 0.0f : _10733;
                uint _10737 = asuint(_10736);
                precise float _10738 = _10695 * _10620;
                float _10741 = _10738;
                float _10743 = mad(_10731, _10723, _10726);
                float _10744 = mad(_10736, _10723, _10690);
                float _10745 = mad(_10731, _10741, _10726);
                float _10746 = mad(_10736, _10741, _10690);
                uint _10747 = 0u;
                uint _10749 = _10635;
                uint _10751 = _10732;
                uint _10753 = _10737;
                uint _10748;
                uint _10750;
                uint _10752;
                uint _10754;
                bool _10782;
                for (;;)
                {
                    uint _10755 = WaveReadLaneFirst(_6895);
                    uint _10756 = WaveReadLaneFirst(_6896);
                    uint _10757 = WaveReadLaneFirst(_6897);
                    uint _10758 = WaveReadLaneFirst(_6898);
                    bool _10763 = (uint64_t(_10755) | (uint64_t(_10756) << 32ull)) == _7168;
                    bool _10768 = (uint64_t(_10757) | (uint64_t(_10758) << 32ull)) == _7177;
                    bool _10769 = _10768 && _10763;
                    float4 _10771 = heap_Texture2D_float4(_7189).SampleLevel(heap_sampler(_7192), float2(_10743, _10744), 0.0f);
                    _10750 = _10769 ? asuint(_10771.x) : _10749;
                    _10752 = _10769 ? asuint(_10771.y) : _10751;
                    _10754 = _10769 ? asuint(_10771.z) : _10753;
                    _10748 = _10747 + 1u;
                    _10782 = (_10768 ? (!_10763) : true) && (_10748 < 1048576u);
                    if (_10782)
                    {
                        _10747 = _10748;
                        _10749 = _10750;
                        _10751 = _10752;
                        _10753 = _10754;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                float _10783 = asfloat(_10750);
                float _10785 = asfloat(_10752);
                float _10787 = asfloat(_10754);
                uint _10789 = 0u;
                uint _10791 = _10621;
                uint _10793 = _10593;
                uint _10795 = _10594;
                uint _10790;
                uint _10792;
                uint _10794;
                uint _10796;
                bool _10824;
                for (;;)
                {
                    uint _10797 = WaveReadLaneFirst(_6895);
                    uint _10798 = WaveReadLaneFirst(_6896);
                    uint _10799 = WaveReadLaneFirst(_6897);
                    uint _10800 = WaveReadLaneFirst(_6898);
                    bool _10805 = (uint64_t(_10797) | (uint64_t(_10798) << 32ull)) == _7168;
                    bool _10810 = (uint64_t(_10799) | (uint64_t(_10800) << 32ull)) == _7177;
                    bool _10811 = _10810 && _10805;
                    float4 _10813 = heap_Texture2D_float4(_7189).SampleLevel(heap_sampler(_7192), float2(_10745, _10746), 0.0f);
                    _10792 = _10811 ? asuint(_10813.x) : _10791;
                    _10794 = _10811 ? asuint(_10813.y) : _10793;
                    _10796 = _10811 ? asuint(_10813.z) : _10795;
                    _10790 = _10789 + 1u;
                    _10824 = (_10810 ? (!_10805) : true) && (_10790 < 1048576u);
                    if (_10824)
                    {
                        _10789 = _10790;
                        _10791 = _10792;
                        _10793 = _10794;
                        _10795 = _10796;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                precise float _10825 = _2899 - _2898;
                precise float _10826 = sqrt(_10634) - _2898;
                precise float _10827 = 1.0f / _10825;
                uint _10828 = asuint(_10827);
                precise float _10829 = _10826 * _10827;
                float _10834 = clamp(((_10826 == 0.0f) || (_10827 == 0.0f)) ? 0.0f : _10829, 0.0f, 1.0f);
                uint _10835 = 0u;
                uint _10837 = _10828;
                uint _10836;
                uint _10838;
                bool _10861;
                for (;;)
                {
                    uint _10839 = WaveReadLaneFirst(_6891);
                    uint _10840 = WaveReadLaneFirst(_6892);
                    uint _10841 = WaveReadLaneFirst(_6893);
                    uint _10842 = WaveReadLaneFirst(_6894);
                    bool _10847 = (uint64_t(_10839) | (uint64_t(_10840) << 32ull)) == _7080;
                    bool _10852 = (uint64_t(_10841) | (uint64_t(_10842) << 32ull)) == _7089;
                    _10838 = (_10852 && _10847) ? asuint(heap_Texture1D_float4(_7101).SampleLevel(heap_sampler(_7104), _10834, 0.0f).y) : _10837;
                    _10836 = _10835 + 1u;
                    _10861 = (_10852 ? (!_10847) : true) && (_10836 < 1048576u);
                    if (_10861)
                    {
                        _10835 = _10836;
                        _10837 = _10838;
                        continue;
                    }
                    else
                    {
                        break;
                    }
                }
                float _10862 = asfloat(_10838);
                precise float _10863 = _10862 * _7121;
                float _10868 = clamp(((_10862 == 0.0f) || (_7121 == 0.0f)) ? 0.0f : _10863, 0.0f, 1.0f);
                precise float _10870 = asfloat(_10794) - _10785;
                precise float _10871 = _10870 * 2.0f;
                precise float _10873 = asfloat(_10792) - _10783;
                precise float _10874 = _10873 * 2.0f;
                precise float _10875 = 0.00999999977648258209228515625f * _10619;
                float _10877 = _10875;
                precise float _10879 = asfloat(_10796) - _10787;
                precise float _10880 = _10879 * 2.0f;
                precise float _10881 = _3011 - _3010;
                float _10882 = mad(_10868, _10871, mad(_10785, 2.0f, -1.0f));
                float _10883 = mad(_10868, _10874, mad(_10783, 2.0f, -1.0f));
                float _10884 = mad(_10868, _10880, mad(_10787, 2.0f, -1.0f));
                precise float _10885 = _10877 * _10882;
                bool _10886 = _10877 == 0.0f;
                float _10889 = (_10886 || (_10882 == 0.0f)) ? 0.0f : _10885;
                precise float _10890 = _10877 * _10883;
                float _10893 = (_10886 || (_10883 == 0.0f)) ? 0.0f : _10890;
                precise float _10894 = _10877 * _10884;
                float _10897 = (_10886 || (_10884 == 0.0f)) ? 0.0f : _10894;
                precise float _10898 = _2921 - _2920;
                precise float _10899 = _2919 - _2918;
                float _10900 = mad(_10868, _10898, _2920);
                float _10901 = mad(_10868, _10899, _2918);
                float _10902 = mad(_10868, _10881, _3010);
                precise float _10903 = _10889 * _10900;
                float _10907 = ((_10889 == 0.0f) || (_10900 == 0.0f)) ? 0.0f : _10903;
                precise float _10908 = _10893 * _10901;
                float _10912 = ((_10893 == 0.0f) || (_10901 == 0.0f)) ? 0.0f : _10908;
                precise float _10913 = _10897 * _10902;
                float _10917 = ((_10897 == 0.0f) || (_10902 == 0.0f)) ? 0.0f : _10913;
                _20284 = asuint(mad(_10917, _2342, mad(_10912, _2346, mad(_10907, _2855, asfloat(_10590)))));
                _20285 = asuint(mad(_10917, _2334, mad(_10912, _2329, mad(_10907, _2851, asfloat(_10591)))));
                _20286 = asuint(mad(_10917, _2338, mad(_10912, _2325, mad(_10907, _2847, asfloat(_10592)))));
                _20287 = _10595;
                _20288 = _10596;
                _20289 = _10597;
                _20290 = _10598;
                _20291 = _10599;
                _20292 = _10600;
                _20293 = _10601;
                _20294 = _10602;
                _20295 = _10603;
                _20296 = _10604;
                _20297 = _10605;
                _20480 = true;
            }
            else
            {
                _20284 = _2874;
                _20285 = _2874;
                _20286 = _2874;
                _20287 = _2874;
                _20288 = _2874;
                _20289 = _2874;
                _20290 = _2874;
                _20291 = _2874;
                _20292 = _2874;
                _20293 = _2874;
                _20294 = _2874;
                _20295 = _2874;
                _20296 = _2874;
                _20297 = _2874;
                _20480 = false;
            }
            _10933 = _20284;
            _10934 = _20285;
            _10935 = _20286;
            _10936 = _20287;
            _10937 = _20288;
            _10938 = _20289;
            _10939 = _20290;
            _10940 = _20291;
            _10941 = _20292;
            _10942 = _20293;
            _10943 = _20294;
            _10944 = _20295;
            _10945 = _20296;
            _10946 = _20297;
            _20476 = _20475;
            _20084 = _20480;
        }
        bool _20082;
        uint _20100;
        uint _20102;
        uint _20104;
        uint _20106;
        uint _20108;
        uint _20110;
        uint _20112;
        uint _20114;
        uint _20116;
        uint _20118;
        uint _20120;
        uint _20122;
        uint _20124;
        uint _20126;
        uint _20128;
        uint _20130;
        uint _20132;
        uint _20134;
        uint _20136;
        uint _20138;
        uint _20140;
        uint _20142;
        uint _20144;
        uint _20146;
        uint _20148;
        uint _20150;
        uint _20152;
        uint _20154;
        uint _20156;
        uint _20158;
        uint _20160;
        uint _20162;
        uint _20164;
        uint _20166;
        if (_20084)
        {
            precise float _10948 = _2225 + asfloat(_10935);
            precise float _10950 = _2228 + asfloat(_10933);
            precise float _10952 = _2319 + asfloat(_10934);
            uint _10966;
            if (_3023)
            {
                _10966 = 4294967295u;
            }
            else
            {
                uint _10953 = _2813 + 72u;
                uint _10954 = _10953 + _2946;
                _10966 = ((1u & asuint(asfloat(heap_ByteAddressBuffer(_2936).Load<uint>((min(((_10954 < _2946) ? _10953 : _10954), 2147483584u) >> 2u) * 4 + 0)))) == 1u) ? 4294967295u : 0u;
            }
            bool _10967 = 4294967295u == _10966;
            uint _10968 = _10967 ? 0u : _2807;
            uint _10969 = _10967 ? 0u : asuint(_3020);
            uint _18781;
            uint _18782;
            uint _18783;
            bool _20092;
            bool _20479;
            if (_10967)
            {
                _18781 = _10968;
                _18782 = _10969;
                _18783 = _10967 ? 0u : _10933;
                _20479 = _20476;
                _20092 = true;
            }
            else
            {
                uint _10973 = min((_1229 + 192u), 2147483584u) >> 2u;
                float3 _10983 = asfloat(heap_ByteAddressBuffer(_1230).Load3(_10973 * 4 + 0));
                float _10984 = _10983.x;
                float _10985 = _10983.y;
                float _10986 = _10983.z;
                uint _10995 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 2368u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _10997 = (_10995 >> 31u) != 0u;
                uint _11000 = min((_10997 ? 606783u : _10995), 999999u);
                uint _11010 = _10997 ? (_10995 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_10995, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _11016 = 4u + _11010;
                precise float _11024 = _1766 - _10984;
                precise float _11025 = _1767 - _10985;
                precise float _11026 = _11024 - asfloat(heap_ByteAddressBuffer(_11000).Load<uint>((min(_11010, 2147483584u) >> 2u) * 4 + 0));
                precise float _11027 = _11025 - asfloat(heap_ByteAddressBuffer(_11000).Load<uint>((min(((_11016 < _11010) ? 4u : _11016), 2147483584u) >> 2u) * 4 + 0));
                precise float _11028 = 0.001953125f * _11026;
                float _11030 = _11028;
                precise float _11031 = 0.001953125f * _11027;
                float _11033 = _11031;
                uint _11078;
                if ((0.0f <= _11033) ? (!(0.0f <= _11030)) : true)
                {
                    _11078 = 0u;
                }
                else
                {
                    uint _20283;
                    if ((2.0f > _11033) ? (!(2.0f > _11030)) : true)
                    {
                        _20283 = 0u;
                    }
                    else
                    {
                        float _11044 = frac(_11030);
                        float _11050 = frac(_11033);
                        precise float _11053 = 1.0f - ((_11050 >= 1.0f) ? 0.999999940395355224609375f : _11050);
                        uint _11054 = 8u + (((uint(_11033) << 1u) + uint(_11030)) << 2u);
                        uint _11055 = _11054 + _11010;
                        _20283 = asuint(heap_nu_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_11000).Load<uint>((min(((_11055 < _11010) ? _11054 : _11055), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler_nu(min(65u, 2047u)), float2((_11044 >= 1.0f) ? 0.999999940395355224609375f : _11044, _11053), 0.0f).y);
                    }
                    _11078 = _20283;
                }
                float _11079 = asfloat(_10969);
                uint _11089 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 224u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _11091 = (_11089 >> 31u) != 0u;
                uint _11094 = min((_11091 ? 606783u : _11089), 999999u);
                uint _11104 = _11091 ? (_11089 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_11089, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _11105 = 84u + _11104;
                uint _11113 = 88u + _11104;
                uint _11121 = 92u + _11104;
                precise float _11129 = _1762 - asfloat(heap_ByteAddressBuffer(_11094).Load<uint>((min(((_11121 < _11104) ? 92u : _11121), 2147483584u) >> 2u) * 4 + 0));
                precise float _11130 = _1767 - asfloat(heap_ByteAddressBuffer(_11094).Load<uint>((min(((_11113 < _11104) ? 88u : _11113), 2147483584u) >> 2u) * 4 + 0));
                precise float _11131 = _1766 - asfloat(heap_ByteAddressBuffer(_11094).Load<uint>((min(((_11105 < _11104) ? 84u : _11105), 2147483584u) >> 2u) * 4 + 0));
                uint _11165;
                if (0.0f >= _11079)
                {
                    _11165 = 1065353216u;
                }
                else
                {
                    precise float _11132 = _11130 * _11130;
                    precise float _11136 = sqrt(mad(_11129, _11129, mad(_11131, _11131, _11132))) - _11079;
                    precise float _11137 = (-0.0f) - _11136;
                    precise float _11138 = _11137 * _2996;
                    precise float _11143 = (((_11137 == 0.0f) || (_2996 == 0.0f)) ? 0.0f : _11138) + 1.0f;
                    precise float _11163 = 1.0f - heap_Texture1D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_144 + 352u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(_11143, 0.0f, 1.0f), 0.0f).z;
                    _11165 = asuint(_11163);
                }
                uint _11173 = asuint(asfloat(table_lists.Load<uint>((min(((_144 >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _11175 = (_11173 >> 31u) != 0u;
                uint _11178 = min((_11175 ? 606783u : _11173), 999999u);
                uint _11180;
                heap_ByteAddressBuffer(_11178).GetDimensions(_11180);
                _11180 = (_11180 - 0) / 4;
                uint _11190 = _11175 ? (_11173 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_11173, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _11194 = ((max((_11180 * 4u), _11190) - _11190) / 80u) + 4294967295u;
                uint _11195 = _11194 * 80u;
                uint _11196 = 40u + _224;
                uint _11205 = _11195 + _11190;
                uint _11213 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_11205 < _11190) ? _11195 : _11205), 2147483584u) >> 2u) * 4 + 0)));
                uint _11222 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _11224 = (_11222 >> 31u) != 0u;
                uint _11227 = min((_11224 ? 606783u : _11222), 999999u);
                uint _11237 = _11224 ? (_11222 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_11222, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _11238 = 772u + _11237;
                float _11246 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11238 < _11237) ? 772u : _11238), 2147483584u) >> 2u) * 4 + 0));
                uint _11247 = 820u + _11237;
                uint _11256 = asuint(asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11247 < _11237) ? 820u : _11247), 2147483584u) >> 2u) * 4 + 0)));
                uint _11257 = asuint(asfloat(heap_ByteAddressBuffer(_206).Load<uint>((min(((_11196 < _224) ? 40u : _11196), 2147483584u) >> 2u) * 4 + 0))) & 1u;
                uint _11258 = _11213 >> 16u;
                bool _11259 = _11257 == 0u;
                float _11262 = mad(spvUnpackHalf2x16(_11258).x, 0.800000011920928955078125f, 0.0f);
                bool _11263 = _11257 == 1u;
                precise float _11264 = _11246 * _2880;
                bool _11266 = _2880 == 0.0f;
                float _11268 = _11264;
                bool _11272 = (1u & (_11256 >> 2u)) == 1u;
                precise float _11276 = mad(_11262, _1564, _1766) - _10984;
                precise float _11278 = mad(_11262, _1566, _1762) - _10986;
                precise float _11281 = mad(_11262, _1565, _1767) - _10985;
                float2 _11283 = spvUnpackHalf2x16(_11258 & 65535u);
                float _11284 = _11283.x;
                uint _11285 = asuint(_11284);
                bool _11286 = _11263 && _3015;
                uint _11721;
                uint _11722;
                uint _11723;
                uint _11724;
                uint _11725;
                if (_11286)
                {
                    _11721 = 0u;
                    _11722 = 0u;
                    _11723 = 0u;
                    _11724 = 0u;
                    _11725 = 0u;
                }
                else
                {
                    uint _20266;
                    uint _20270;
                    uint _20274;
                    uint _20278;
                    uint _20282;
                    if (_11272)
                    {
                        uint _11547 = 1168u + _11237;
                        uint _11556 = 1172u + _11237;
                        uint _11565 = 1176u + _11237;
                        uint _11574 = 1204u + _11237;
                        float _11582 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11574 < _11237) ? 1204u : _11574), 2147483584u) >> 2u) * 4 + 0));
                        uint _11583 = 1208u + _11237;
                        float _11591 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11583 < _11237) ? 1208u : _11583), 2147483584u) >> 2u) * 4 + 0));
                        uint _11592 = 1212u + _11237;
                        float _11600 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11592 < _11237) ? 1212u : _11592), 2147483584u) >> 2u) * 4 + 0));
                        uint _11601 = 1220u + _11237;
                        float _11609 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11601 < _11237) ? 1220u : _11601), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11610 = _11276 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11547 < _11237) ? 1168u : _11547), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11611 = _11281 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11556 < _11237) ? 1172u : _11556), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11612 = _11278 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11565 < _11237) ? 1176u : _11565), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11613 = _11582 * _11610;
                        float _11617 = _11613;
                        precise float _11618 = _11591 * _11611;
                        float _11622 = _11618;
                        precise float _11623 = _11600 * _11612;
                        float _11627 = _11623;
                        precise float _11628 = _11609 * _11617;
                        bool _11629 = _11609 == 0.0f;
                        float _11633 = mad(_11617, _11609, -0.5f);
                        precise float _11635 = _11609 * _11622;
                        float _11639 = mad(_11622, _11609, -0.5f);
                        precise float _11641 = _11609 * _11627;
                        float _11645 = mad(_11627, _11609, -0.5f);
                        uint _11649 = 2147483647u & asuint(_11633);
                        uint _11652 = 2147483647u & asuint(_11639);
                        uint _11655 = 2147483647u & asuint(_11645);
                        uint _20265;
                        uint _20269;
                        uint _20273;
                        uint _20277;
                        uint _20281;
                        if ((abs(_11645) <= 0.5f) ? ((abs(_11639) <= 0.5f) ? (!(abs(_11633) <= 0.5f)) : true) : true)
                        {
                            _20265 = 0u;
                            _20269 = 0u;
                            _20273 = 0u;
                            _20277 = 0u;
                            _20281 = 0u;
                        }
                        else
                        {
                            float _11668 = (((_11649 | _11652) & 2147483647u) == 0u) ? asfloat(_11649 & _11652) : max(asfloat(_11649), asfloat(_11652));
                            uint _11670 = asuint(_11668);
                            precise float _11677 = (-0.5f) + ((((_11670 | _11655) & 2147483647u) == 0u) ? asfloat(_11670 & _11655) : max(_11668, asfloat(_11655)));
                            precise float _11678 = (-10.0f) * _11677;
                            float4 _11700 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4000u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_11628, _11635, _11641), 0.0f);
                            float _11708 = _11700.w;
                            precise float _11709 = _11708 * _11268;
                            _20265 = asuint(_11700.x);
                            _20269 = asuint(_11700.y);
                            _20273 = asuint(_11700.z);
                            _20277 = asuint(clamp(_11709, 0.0f, 1.0f));
                            _20281 = asuint(clamp(_11678, 0.0f, 1.0f));
                        }
                        _20266 = _20265;
                        _20270 = _20269;
                        _20274 = _20273;
                        _20278 = _20277;
                        _20282 = _20281;
                    }
                    else
                    {
                        uint _11287 = 976u + _11237;
                        uint _11296 = 980u + _11237;
                        uint _11305 = 984u + _11237;
                        uint _11314 = 1012u + _11237;
                        float _11322 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11314 < _11237) ? 1012u : _11314), 2147483584u) >> 2u) * 4 + 0));
                        uint _11323 = 1016u + _11237;
                        float _11331 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11323 < _11237) ? 1016u : _11323), 2147483584u) >> 2u) * 4 + 0));
                        uint _11332 = 1020u + _11237;
                        float _11340 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11332 < _11237) ? 1020u : _11332), 2147483584u) >> 2u) * 4 + 0));
                        uint _11341 = 1028u + _11237;
                        float _11349 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11341 < _11237) ? 1028u : _11341), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11350 = _11276 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11287 < _11237) ? 976u : _11287), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11351 = _11281 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11296 < _11237) ? 980u : _11296), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11352 = _11278 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11305 < _11237) ? 984u : _11305), 2147483584u) >> 2u) * 4 + 0));
                        precise float _11353 = _11322 * _11350;
                        float _11357 = _11353;
                        precise float _11358 = _11331 * _11351;
                        float _11362 = _11358;
                        precise float _11363 = _11340 * _11352;
                        float _11367 = _11363;
                        float _11368 = mad(_11357, _11349, -0.5f);
                        float _11370 = mad(_11362, _11349, -0.5f);
                        float _11372 = mad(_11367, _11349, -0.5f);
                        precise float _11374 = _11349 * _11367;
                        bool _11375 = _11349 == 0.0f;
                        float _11378 = _11374;
                        precise float _11385 = _11349 * _11362;
                        float _11388 = _11385;
                        precise float _11389 = _11349 * _11357;
                        float _11392 = _11389;
                        uint _11393 = 2147483647u & asuint(_11372);
                        uint _11394 = 2147483647u & asuint(_11370);
                        uint _11395 = 2147483647u & asuint(_11368);
                        uint _20264;
                        uint _20268;
                        uint _20272;
                        uint _20276;
                        uint _20280;
                        if ((abs(_11372) <= 0.5f) ? ((abs(_11370) <= 0.5f) ? (!(abs(_11368) <= 0.5f)) : true) : true)
                        {
                            _20264 = 0u;
                            _20268 = 0u;
                            _20272 = 0u;
                            _20276 = 0u;
                            _20280 = 0u;
                        }
                        else
                        {
                            float _11408 = (((_11395 | _11394) & 2147483647u) == 0u) ? asfloat(_11395 & _11394) : max(asfloat(_11395), asfloat(_11394));
                            uint _11410 = asuint(_11408);
                            precise float _11417 = (-0.5f) + ((((_11410 | _11393) & 2147483647u) == 0u) ? asfloat(_11410 & _11393) : max(_11408, asfloat(_11393)));
                            precise float _11418 = (-5.0f) * _11417;
                            uint _11422 = asuint(clamp(_11418, 0.0f, 1.0f));
                            uint _20263;
                            uint _20267;
                            uint _20271;
                            uint _20275;
                            uint _20279;
                            if (((1u & (_11256 >> 1u)) == 1u) ? (!(0.0f < _11268)) : true)
                            {
                                float4 _11534 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4320u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_11392, _11388, _11378), 0.0f);
                                _20263 = asuint(_11534.x);
                                _20267 = asuint(_11534.y);
                                _20271 = asuint(_11534.z);
                                _20275 = 0u;
                                _20279 = _11422;
                            }
                            else
                            {
                                uint _11438 = min(64u, 2047u);
                                float4 _11442 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4320u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_11438), float3(_11392, _11388, _11378), 0.0f);
                                float _11444 = _11442.x;
                                float _11446 = _11442.y;
                                float _11448 = _11442.z;
                                uint _11466 = 776u + _11237;
                                uint _11475 = 1052u + _11237;
                                precise float _11484 = 2.0f - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11466 < _11237) ? 776u : _11466), 2147483584u) >> 2u) * 4 + 0));
                                precise float _11485 = 1.0f / asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11475 < _11237) ? 1052u : _11475), 2147483584u) >> 2u) * 4 + 0));
                                precise float _11486 = _11446 * _11446;
                                precise float _11490 = 1.0f - heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3456u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_11438), float3(_11392, _11388, _11378), 0.0f).x;
                                precise float _11491 = (-0.0f) - sqrt(mad(_11448, _11448, mad(_11444, _11444, _11486)));
                                float _11492 = mad(_11491, _11485, _11484);
                                float _11494 = log2(_11490);
                                float _11495 = min(_11492, 0.001000000047497451305389404296875f);
                                precise float _11503 = 1.0f / (((asuint(_11492) & 2147483647u) > 2139095040u) ? min(_11495, 1.0f) : max(_11495, min(max(_11492, 0.001000000047497451305389404296875f), 1.0f)));
                                precise float _11504 = _11494 * _11503;
                                precise float _11510 = 1.0f - exp2(((_11494 == 0.0f) || (_11503 == 0.0f)) ? 0.0f : _11504);
                                precise float _11511 = _11510 * _11268;
                                _20263 = asuint(_11444);
                                _20267 = asuint(_11446);
                                _20271 = asuint(_11448);
                                _20275 = asuint(clamp(((_11510 == 0.0f) || (_11268 == 0.0f)) ? 0.0f : _11511, 0.0f, 1.0f));
                                _20279 = _11422;
                            }
                            _20264 = _20263;
                            _20268 = _20267;
                            _20272 = _20271;
                            _20276 = _20275;
                            _20280 = _20279;
                        }
                        _20266 = _20264;
                        _20270 = _20268;
                        _20274 = _20272;
                        _20278 = _20276;
                        _20282 = _20280;
                    }
                    _11721 = _20266;
                    _11722 = _20270;
                    _11723 = _20274;
                    _11724 = _20278;
                    _11725 = _20282;
                }
                float _11726 = asfloat(_11724);
                bool _11728 = !_3015;
                bool _11729 = _11263 ? _11728 : true;
                uint _11887;
                uint _11888;
                uint _11889;
                uint _11890;
                if ((0.0f < _11726) ? false : _11729)
                {
                    _11887 = _11721;
                    _11888 = _11722;
                    _11889 = _11723;
                    _11890 = _11725;
                }
                else
                {
                    uint _11731 = 972u + _11237;
                    float _11739 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11731 < _11237) ? 972u : _11731), 2147483584u) >> 2u) * 4 + 0));
                    uint _11740 = 1264u + _11237;
                    uint _11749 = 1268u + _11237;
                    uint _11758 = 1272u + _11237;
                    uint _11767 = 1300u + _11237;
                    float _11775 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11767 < _11237) ? 1300u : _11767), 2147483584u) >> 2u) * 4 + 0));
                    uint _11776 = 1304u + _11237;
                    float _11784 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11776 < _11237) ? 1304u : _11776), 2147483584u) >> 2u) * 4 + 0));
                    uint _11785 = 1308u + _11237;
                    float _11793 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11785 < _11237) ? 1308u : _11785), 2147483584u) >> 2u) * 4 + 0));
                    uint _11794 = 1316u + _11237;
                    float _11802 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11794 < _11237) ? 1316u : _11794), 2147483584u) >> 2u) * 4 + 0));
                    precise float _11803 = _11276 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11740 < _11237) ? 1264u : _11740), 2147483584u) >> 2u) * 4 + 0));
                    precise float _11804 = _11278 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11758 < _11237) ? 1272u : _11758), 2147483584u) >> 2u) * 4 + 0));
                    precise float _11805 = _11281 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11749 < _11237) ? 1268u : _11749), 2147483584u) >> 2u) * 4 + 0));
                    precise float _11806 = _11775 * _11803;
                    float _11810 = _11806;
                    precise float _11811 = _11793 * _11804;
                    float _11815 = _11811;
                    precise float _11816 = _11784 * _11805;
                    float _11820 = _11816;
                    precise float _11821 = _11802 * _11810;
                    bool _11822 = _11802 == 0.0f;
                    precise float _11826 = _11802 * _11815;
                    precise float _11830 = _11802 * _11820;
                    float4 _11851 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5632u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_11821, _11830, _11826), 0.0f);
                    float _11853 = _11851.x;
                    float _11854 = _11851.y;
                    float _11855 = _11851.z;
                    precise float _11856 = _11739 * _11855;
                    bool _11857 = _11739 == 0.0f;
                    float _11860 = _11856;
                    precise float _11862 = _11739 * _11854;
                    float _11865 = _11862;
                    precise float _11867 = _11739 * _11853;
                    float _11870 = _11867;
                    uint _20259;
                    uint _20260;
                    uint _20261;
                    if (_11286)
                    {
                        _20259 = asuint(_11870);
                        _20260 = asuint(_11865);
                        _20261 = asuint(_11860);
                    }
                    else
                    {
                        float _11872 = asfloat(_11723);
                        precise float _11873 = _11860 - _11872;
                        float _11874 = asfloat(_11722);
                        precise float _11875 = _11865 - _11874;
                        float _11876 = asfloat(_11721);
                        precise float _11877 = _11870 - _11876;
                        _20259 = asuint(mad(_11877, _11726, _11876));
                        _20260 = asuint(mad(_11875, _11726, _11874));
                        _20261 = asuint(mad(_11873, _11726, _11872));
                    }
                    _11887 = _20259;
                    _11888 = _20260;
                    _11889 = _20261;
                    _11890 = 1065353216u;
                }
                float _11891 = asfloat(_11890);
                bool _11893 = _11259 ? false : _3015;
                uint _12162;
                uint _12163;
                uint _12164;
                uint _12165;
                if ((1.0f > _11891) ? _11893 : true)
                {
                    _12162 = _11887;
                    _12163 = _11888;
                    _12164 = _11889;
                    _12165 = _11890;
                }
                else
                {
                    uint _11895 = 1072u + _11237;
                    uint _11904 = 1076u + _11237;
                    uint _11913 = 1080u + _11237;
                    uint _11922 = 1124u + _11237;
                    float _11930 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11922 < _11237) ? 1124u : _11922), 2147483584u) >> 2u) * 4 + 0));
                    uint _11931 = 1108u + _11237;
                    float _11939 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11931 < _11237) ? 1108u : _11931), 2147483584u) >> 2u) * 4 + 0));
                    uint _11940 = 1112u + _11237;
                    float _11948 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11940 < _11237) ? 1112u : _11940), 2147483584u) >> 2u) * 4 + 0));
                    uint _11949 = 1116u + _11237;
                    float _11957 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11949 < _11237) ? 1116u : _11949), 2147483584u) >> 2u) * 4 + 0));
                    precise float _11958 = _11276 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11895 < _11237) ? 1072u : _11895), 2147483584u) >> 2u) * 4 + 0));
                    precise float _11959 = _11281 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11904 < _11237) ? 1076u : _11904), 2147483584u) >> 2u) * 4 + 0));
                    precise float _11960 = _11278 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_11913 < _11237) ? 1080u : _11913), 2147483584u) >> 2u) * 4 + 0));
                    precise float _11961 = _11930 * _11958;
                    bool _11962 = _11930 == 0.0f;
                    float _11965 = _11961;
                    precise float _11966 = _11930 * _11959;
                    float _11969 = _11966;
                    precise float _11970 = _11930 * _11960;
                    float _11973 = _11970;
                    precise float _11974 = _11939 * _11965;
                    float _11979 = mad(_11965, _11939, -0.5f);
                    float _11981 = mad(_11969, _11948, -0.5f);
                    float _11983 = mad(_11973, _11957, -0.5f);
                    precise float _11985 = _11948 * _11969;
                    precise float _11990 = _11957 * _11973;
                    uint _12001 = 2147483647u & asuint(_11979);
                    uint _12002 = 2147483647u & asuint(_11981);
                    uint _12003 = 2147483647u & asuint(_11983);
                    uint _20255;
                    uint _20256;
                    uint _20257;
                    uint _20258;
                    if ((abs(_11983) <= 0.5f) ? ((abs(_11981) <= 0.5f) ? ((abs(_11979) <= 0.5f) ? _11893 : true) : true) : true)
                    {
                        _20255 = _11887;
                        _20256 = _11888;
                        _20257 = _11889;
                        _20258 = _11890;
                    }
                    else
                    {
                        float _12016 = (((_12001 | _12002) & 2147483647u) == 0u) ? asfloat(_12001 & _12002) : max(asfloat(_12001), asfloat(_12002));
                        uint _12018 = asuint(_12016);
                        precise float _12025 = (-0.5f) + ((((_12018 | _12003) & 2147483647u) == 0u) ? asfloat(_12018 & _12003) : max(_12016, asfloat(_12003)));
                        float4 _12043 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3104u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_11974, _11985, _11990), 0.0f);
                        uint _12048 = 840u + _11237;
                        float _12056 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12048 < _11237) ? 840u : _12048), 2147483584u) >> 2u) * 4 + 0));
                        uint _12057 = 844u + _11237;
                        float _12065 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12057 < _11237) ? 844u : _12057), 2147483584u) >> 2u) * 4 + 0));
                        uint _12066 = 848u + _11237;
                        float _12074 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12066 < _11237) ? 848u : _12066), 2147483584u) >> 2u) * 4 + 0));
                        uint _12075 = 852u + _11237;
                        float _12083 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12075 < _11237) ? 852u : _12075), 2147483584u) >> 2u) * 4 + 0));
                        uint _12084 = 856u + _11237;
                        float _12092 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12084 < _11237) ? 856u : _12084), 2147483584u) >> 2u) * 4 + 0));
                        uint _12093 = 860u + _11237;
                        uint _12102 = 968u + _11237;
                        float _12110 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12102 < _11237) ? 968u : _12102), 2147483584u) >> 2u) * 4 + 0));
                        precise float _12111 = _12083 * _11278;
                        precise float _12117 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12093 < _11237) ? 860u : _12093), 2147483584u) >> 2u) * 4 + 0)) - _12092;
                        float _12118 = mad(_12117, clamp(_12111, 0.0f, 1.0f), _12092);
                        precise float _12119 = _12074 * _12118;
                        bool _12121 = _12118 == 0.0f;
                        precise float _12124 = (-0.0f) - _12118;
                        precise float _12127 = _12065 * _12118;
                        precise float _12133 = _12056 * _12118;
                        float _12139 = mad(_12124, _12074, _12043.z);
                        float _12140 = mad(_12124, _12065, _12043.y);
                        float _12141 = mad(_12124, _12056, _12043.x);
                        precise float _12142 = (-0.0f) - _12139;
                        precise float _12145 = (-0.0f) - _12141;
                        precise float _12148 = (-0.0f) - _12140;
                        precise float _12157 = (-10.0f) * _12025;
                        _20255 = asuint(mad(mad(_12145, _12110, mad(_12124, _12056, asfloat(_11887))), _11891, mad(_12110, _12141, _12133)));
                        _20256 = asuint(mad(mad(_12148, _12110, mad(_12124, _12065, asfloat(_11888))), _11891, mad(_12110, _12140, _12127)));
                        _20257 = asuint(mad(mad(_12142, _12110, mad(_12124, _12074, asfloat(_11889))), _11891, mad(_12110, _12139, _12119)));
                        _20258 = asuint(clamp(_12157, 0.0f, 1.0f));
                    }
                    _12162 = _20255;
                    _12163 = _20256;
                    _12164 = _20257;
                    _12165 = _20258;
                }
                bool _12166 = 0.0f == _11726;
                uint _13637;
                uint _13638;
                uint _13639;
                if (_12166 ? _11893 : true)
                {
                    _13637 = _12162;
                    _13638 = _12163;
                    _13639 = _12164;
                }
                else
                {
                    float _12168 = asfloat(_12165);
                    bool _12169 = 1.0f > _12168;
                    uint _12710;
                    uint _12711;
                    uint _12712;
                    if (_12169 ? _11893 : (_11272 || _11893))
                    {
                        _12710 = _12162;
                        _12711 = _12163;
                        _12712 = _12164;
                    }
                    else
                    {
                        uint _12172 = 864u + _11237;
                        uint _12181 = 868u + _11237;
                        uint _12190 = 872u + _11237;
                        float _12198 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12190 < _11237) ? 872u : _12190), 2147483584u) >> 2u) * 4 + 0));
                        uint _12199 = 876u + _11237;
                        float _12207 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12199 < _11237) ? 876u : _12199), 2147483584u) >> 2u) * 4 + 0));
                        uint _12208 = 880u + _11237;
                        uint _12217 = 884u + _11237;
                        uint _12226 = 888u + _11237;
                        float _12234 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12226 < _11237) ? 888u : _12226), 2147483584u) >> 2u) * 4 + 0));
                        uint _12235 = 892u + _11237;
                        float _12243 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12235 < _11237) ? 892u : _12235), 2147483584u) >> 2u) * 4 + 0));
                        precise float _12244 = _11276 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12172 < _11237) ? 864u : _12172), 2147483584u) >> 2u) * 4 + 0));
                        precise float _12245 = _11281 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12217 < _11237) ? 884u : _12217), 2147483584u) >> 2u) * 4 + 0));
                        precise float _12246 = _11276 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12208 < _11237) ? 880u : _12208), 2147483584u) >> 2u) * 4 + 0));
                        precise float _12247 = _11281 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12181 < _11237) ? 868u : _12181), 2147483584u) >> 2u) * 4 + 0));
                        precise float _12248 = _12198 * _12244;
                        bool _12249 = _12198 == 0.0f;
                        precise float _12253 = _12234 * _12245;
                        bool _12254 = _12234 == 0.0f;
                        precise float _12258 = _12234 * _12246;
                        precise float _12262 = _12198 * _12247;
                        uint _12278 = min(66u, 2047u);
                        float4 _12282 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5856u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_12278), float2(_12258, _12253), 0.0f);
                        float _12284 = _12282.x;
                        float _12285 = _12282.y;
                        float _12286 = _12282.z;
                        uint _12287 = 896u + _11237;
                        float _12294 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12287 < _11237) ? 896u : _12287), 2147483584u) >> 2u) * 4 + 0));
                        uint _12295 = 900u + _11237;
                        float _12303 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12295 < _11237) ? 900u : _12295), 2147483584u) >> 2u) * 4 + 0));
                        uint _12304 = 964u + _11237;
                        uint _12313 = asuint(asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12304 < _11237) ? 964u : _12304), 2147483584u) >> 2u) * 4 + 0)));
                        precise float _12315 = _12303 * _12286;
                        float _12319 = _12315;
                        precise float _12320 = _12294 * _12285;
                        float _12324 = _12320;
                        precise float _12325 = _12243 * _12284;
                        float _12329 = _12325;
                        uint _12687;
                        uint _12688;
                        uint _12689;
                        uint _12690;
                        uint _12691;
                        uint _12692;
                        if (_12313 == 0u)
                        {
                            _12687 = 0u;
                            _12688 = 0u;
                            _12689 = 0u;
                            _12690 = 0u;
                            _12691 = 0u;
                            _12692 = 0u;
                        }
                        else
                        {
                            float4 _12343 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_12278), float2(_12248, _12262), 0.0f);
                            float _12345 = _12343.x;
                            float _12346 = _12343.y;
                            float _12347 = _12343.z;
                            precise float _12348 = _12346 * _12346;
                            float _12349 = mad(_12346, 2.0f, -1.0f);
                            float _12350 = mad(_12345, 2.0f, -1.0f);
                            precise float _12352 = _12207 * _12349;
                            bool _12353 = _12207 == 0.0f;
                            float _12356 = _12352;
                            precise float _12357 = _12207 * _12350;
                            float _12360 = _12357;
                            float _12361 = mad(_12347, _12347, mad(_12345, _12345, _12348));
                            bool _12362 = 0.001000000047497451305389404296875f < _12361;
                            uint _12363 = 0u;
                            uint _12365 = 0u;
                            uint _12367 = 0u;
                            uint _12369 = 0u;
                            uint _12371 = 0u;
                            uint _12373 = 0u;
                            uint _12375 = 0u;
                            uint _12377 = 0u;
                            uint _12364;
                            uint _12366;
                            uint _12368;
                            uint _12370;
                            uint _12372;
                            uint _12374;
                            uint _12376;
                            uint _12378;
                            bool _12686;
                            for (;;)
                            {
                                uint _12379 = _12365 * 60u;
                                uint _12380 = _12379 + 12u;
                                uint _12381 = _12379 + 36u;
                                uint _12391 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 1984u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                bool _12393 = (_12391 >> 31u) != 0u;
                                uint _12396 = min((_12393 ? 606783u : _12391), 999999u);
                                uint _12406 = _12393 ? (_12391 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_12391, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                uint _12407 = _12379 + _12406;
                                uint _12415 = _12379 + 4u;
                                uint _12416 = _12415 + _12406;
                                uint _12424 = _12379 + 8u;
                                uint _12425 = _12424 + _12406;
                                uint _12433 = _12380 + _12406;
                                uint _12441 = _12381 + _12406;
                                uint _12449 = _12381 + 4u;
                                uint _12450 = _12449 + _12406;
                                float _12457 = asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12450 < _12406) ? _12449 : _12450), 2147483584u) >> 2u) * 4 + 0));
                                uint _12458 = _12381 + 8u;
                                uint _12459 = _12458 + _12406;
                                uint _12467 = _12380 + 4u;
                                uint _12468 = _12467 + _12406;
                                float _12475 = asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12468 < _12406) ? _12467 : _12468), 2147483584u) >> 2u) * 4 + 0));
                                uint _12476 = _12380 + 8u;
                                uint _12477 = _12476 + _12406;
                                uint _12485 = _12379 + 52u;
                                uint _12486 = _12379 + 24u;
                                uint _12487 = _12485 + _12406;
                                float _12494 = asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12487 < _12406) ? _12485 : _12487), 2147483584u) >> 2u) * 4 + 0));
                                uint _12495 = _12485 + 4u;
                                uint _12496 = _12495 + _12406;
                                float _12503 = asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12496 < _12406) ? _12495 : _12496), 2147483584u) >> 2u) * 4 + 0));
                                precise float _12504 = _11281 - asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12416 < _12406) ? _12415 : _12416), 2147483584u) >> 2u) * 4 + 0));
                                precise float _12505 = _11276 - asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12407 < _12406) ? _12379 : _12407), 2147483584u) >> 2u) * 4 + 0));
                                precise float _12506 = _11278 - asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12425 < _12406) ? _12424 : _12425), 2147483584u) >> 2u) * 4 + 0));
                                precise float _12507 = _12504 + _12356;
                                precise float _12508 = _12505 + _12360;
                                precise float _12509 = _12475 * _12507;
                                bool _12511 = _12507 == 0.0f;
                                precise float _12514 = _12457 * _12507;
                                precise float _12520 = (-0.0f) - asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12477 < _12406) ? _12476 : _12477), 2147483584u) >> 2u) * 4 + 0));
                                precise float _12521 = (-0.0f) - mad(asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12433 < _12406) ? _12380 : _12433), 2147483584u) >> 2u) * 4 + 0)), _12508, _12509);
                                float _12522 = mad(_12520, _12506, _12521);
                                float _12523 = mad(asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12459 < _12406) ? _12458 : _12459), 2147483584u) >> 2u) * 4 + 0)), _12506, mad(asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12441 < _12406) ? _12381 : _12441), 2147483584u) >> 2u) * 4 + 0)), _12508, _12514));
                                precise float _12524 = _12494 * _12522;
                                bool _12525 = _12494 == 0.0f;
                                precise float _12529 = _12494 * _12523;
                                float4 _12546 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5792u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_12278), float2(_12529, _12524), 0.0f);
                                float _12548 = _12546.x;
                                float _12549 = _12546.y;
                                float _12550 = _12546.z;
                                uint _12551 = _12486 + _12406;
                                float _12558 = asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12551 < _12406) ? _12486 : _12551), 2147483584u) >> 2u) * 4 + 0));
                                uint _12560 = _12486 + 4u;
                                uint _12561 = _12560 + _12406;
                                float _12568 = asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12561 < _12406) ? _12560 : _12561), 2147483584u) >> 2u) * 4 + 0));
                                uint _12570 = _12486 + 8u;
                                uint _12571 = _12570 + _12406;
                                float _12578 = asfloat(heap_ByteAddressBuffer(_12396).Load<uint>((min(((_12571 < _12406) ? _12570 : _12571), 2147483584u) >> 2u) * 4 + 0));
                                bool _12580 = _11259 || _11728;
                                bool _12583 = _12362 && (_12169 ? _12580 : (_11272 ? false : _12580));
                                float _12585 = _12583 ? rsqrt(_12361) : 0.0f;
                                precise float _12586 = _12585 * _12345;
                                bool _12587 = _12585 == 0.0f;
                                float _12591 = _12583 ? ((_12587 || (_12345 == 0.0f)) ? 0.0f : _12586) : 0.0f;
                                precise float _12592 = _12585 * _12346;
                                float _12596 = _12583 ? ((_12587 || (_12346 == 0.0f)) ? 0.0f : _12592) : 0.0f;
                                precise float _12597 = _12585 * _12347;
                                float _12601 = _12583 ? ((_12587 || (_12347 == 0.0f)) ? 0.0f : _12597) : 0.0f;
                                precise float _12602 = _12503 * _12329;
                                bool _12603 = _12503 == 0.0f;
                                float _12606 = _12602;
                                precise float _12607 = _12503 * _12324;
                                float _12610 = _12607;
                                precise float _12611 = _12503 * _12319;
                                float _12614 = _12611;
                                _12366 = _12365 + 1u;
                                precise float _12619 = _12606 * _12548;
                                float _12623 = _12619;
                                precise float _12624 = _12610 * _12549;
                                float _12628 = _12624;
                                precise float _12629 = _12614 * _12550;
                                float _12633 = _12629;
                                _12378 = (abs(_12558) > abs(asfloat(_12377))) ? asuint(_12558) : _12377;
                                precise float _12638 = _12623 * _12591;
                                float _12642 = _12638;
                                uint _12643 = asuint(_12642);
                                precise float _12644 = _12628 * _12596;
                                float _12648 = _12644;
                                uint _12649 = asuint(_12648);
                                precise float _12650 = _12633 * _12601;
                                float _12654 = _12650;
                                uint _12655 = asuint(_12654);
                                _12372 = (abs(_12568) > abs(asfloat(_12371))) ? asuint(_12568) : _12371;
                                _12376 = asuint((((_12375 | _12643) & 2147483647u) == 0u) ? asfloat(_12375 & _12643) : max(asfloat(_12375), _12642));
                                _12374 = asuint((((_12373 | _12649) & 2147483647u) == 0u) ? asfloat(_12373 & _12649) : max(asfloat(_12373), _12648));
                                _12368 = asuint((((_12367 | _12655) & 2147483647u) == 0u) ? asfloat(_12367 & _12655) : max(asfloat(_12367), _12654));
                                _12370 = (abs(_12578) > abs(asfloat(_12369))) ? asuint(_12578) : _12369;
                                _12364 = _12363 + 1u;
                                _12686 = (_12366 >= _12313) || (_12364 >= 1048576u);
                                if (_12686)
                                {
                                    break;
                                }
                                else
                                {
                                    _12363 = _12364;
                                    _12365 = _12366;
                                    _12367 = _12368;
                                    _12369 = _12370;
                                    _12371 = _12372;
                                    _12373 = _12374;
                                    _12375 = _12376;
                                    _12377 = _12378;
                                    continue;
                                }
                            }
                            _12687 = _12368;
                            _12688 = _12370;
                            _12689 = _12372;
                            _12690 = _12374;
                            _12691 = _12376;
                            _12692 = _12378;
                        }
                        precise float _12695 = asfloat(_12690) + asfloat(_12691);
                        precise float _12697 = _12695 + asfloat(_12687);
                        _12710 = asuint(mad(_12697, asfloat(_12692), asfloat(_12162)));
                        _12711 = asuint(mad(_12697, asfloat(_12689), asfloat(_12163)));
                        _12712 = asuint(mad(_12697, asfloat(_12688), asfloat(_12164)));
                    }
                    uint _20249;
                    uint _20250;
                    uint _20251;
                    if (_12169 ? _11893 : true)
                    {
                        _20249 = _12710;
                        _20250 = _12711;
                        _20251 = _12712;
                    }
                    else
                    {
                        uint _12723 = min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4704u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                        uint _12726_dummy_parameter;
                        uint _12727;
                        spvTextureSize(heap_Texture2D_float4(_12723), 0u, _12727);
                        uint4 _12728 = uint4(spvTextureSize(heap_Texture2D_float4(_12723), 0u, _12726_dummy_parameter), _2874, _12727);
                        uint _12732 = _12728.x - 1u;
                        uint _12739 = ((_12732 >> 2u) & 16383u) | ((_12728.y - 1u) << 14u);
                        uint _12742 = 916u + _11237;
                        uint _12751 = 920u + _11237;
                        uint _12760 = 924u + _11237;
                        uint _12769 = 936u + _11237;
                        uint _12778 = 940u + _11237;
                        float _12786 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12778 < _11237) ? 940u : _12778), 2147483584u) >> 2u) * 4 + 0));
                        uint _12787 = 944u + _11237;
                        uint _12796 = 948u + _11237;
                        float _12804 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12796 < _11237) ? 948u : _12796), 2147483584u) >> 2u) * 4 + 0));
                        uint _12805 = 952u + _11237;
                        float _12813 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12805 < _11237) ? 952u : _12805), 2147483584u) >> 2u) * 4 + 0));
                        uint _12814 = 956u + _11237;
                        float _12822 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12814 < _11237) ? 956u : _12814), 2147483584u) >> 2u) * 4 + 0));
                        uint _12826 = 12u & 31u;
                        uint _12830 = 680u + _11237;
                        uint _12839 = asuint(asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12830 < _11237) ? 680u : _12830), 2147483584u) >> 2u) * 4 + 0)));
                        precise float _12840 = _11276 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12742 < _11237) ? 916u : _12742), 2147483584u) >> 2u) * 4 + 0));
                        precise float _12841 = _11281 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12751 < _11237) ? 920u : _12751), 2147483584u) >> 2u) * 4 + 0));
                        precise float _12842 = _12786 * _12840;
                        float _12846 = _12842;
                        precise float _12847 = (-0.0f) - _12841;
                        float _12848 = mad(_12847, asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12787 < _11237) ? 944u : _12787), 2147483584u) >> 2u) * 4 + 0)), 1.0f);
                        float4 _12855 = heap_Texture2D_float4(_12723).GatherRed(s0, float2(_12846, _12848));
                        float _12856 = _12855.x;
                        float _12857 = _12855.y;
                        float _12858 = _12855.z;
                        float _12859 = _12855.w;
                        uint _12862 = 14u & 31u;
                        uint _12869 = spvBitfieldUExtract(2415923116u | ((_12728.w - 1u) << 16u), _12826, min((4u & 31u), (32u - _12826))) & 31u;
                        uint _12874 = 840u + _11237;
                        float _12881 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12874 < _11237) ? 840u : _12874), 2147483584u) >> 2u) * 4 + 0));
                        uint _12882 = 844u + _11237;
                        float _12889 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12882 < _11237) ? 844u : _12882), 2147483584u) >> 2u) * 4 + 0));
                        uint _12890 = 848u + _11237;
                        float _12897 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12890 < _11237) ? 848u : _12890), 2147483584u) >> 2u) * 4 + 0));
                        uint _12898 = 852u + _11237;
                        float _12905 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12898 < _11237) ? 852u : _12898), 2147483584u) >> 2u) * 4 + 0));
                        uint _12906 = 856u + _11237;
                        float _12913 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12906 < _11237) ? 856u : _12906), 2147483584u) >> 2u) * 4 + 0));
                        uint _12914 = 860u + _11237;
                        uint _12922 = _12839 << 1u;
                        float _12926 = frac(mad(float(int((spvBitfieldUExtract(_12739, _12862, min((16u & 31u), (32u - _12862))) + 1u) >> _12869)), _12848, -0.5f));
                        float _12928 = (_12926 >= 1.0f) ? 0.999999940395355224609375f : _12926;
                        float _12929 = frac(mad(float(int((((((_12732 << 30u) >> 30u) | (_12739 << 2u)) & 65535u) + 1u) >> _12869)), _12846, -0.5f));
                        float _12931 = (_12929 >= 1.0f) ? 0.999999940395355224609375f : _12929;
                        precise float _12932 = _12857 - _12858;
                        precise float _12933 = _12856 - _12859;
                        precise float _12934 = _12858 - _12859;
                        precise float _12935 = _12822 * _12856;
                        bool _12936 = _12822 == 0.0f;
                        precise float _12940 = _12932 - _12933;
                        precise float _12941 = _12822 * _12933;
                        precise float _12945 = (-0.0f) - _12822;
                        precise float _12946 = (-0.0f) - (_12935);
                        precise float _12948 = _12822 * _12934;
                        precise float _12952 = _12804 * (-2.0f);
                        float _12954 = _12952;
                        precise float _12955 = _12822 * _12940;
                        float _12959 = mad(_12934, _12931, _12859);
                        precise float _12961 = _12857 - _12856;
                        float _12962 = mad(_12955, _12931, _12941);
                        precise float _12963 = _12813 + _12813;
                        float _12964 = mad(mad(_12822, _12857, mad(_12945, _12934, _12946)), _12928, _12948);
                        precise float _12965 = _12804 + _12804;
                        precise float _12967 = _12954 * _12962;
                        float _12971 = _12967;
                        precise float _12972 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12914 < _11237) ? 860u : _12914), 2147483584u) >> 2u) * 4 + 0)) - _12913;
                        precise float _12973 = _12963 * _12964;
                        bool _12974 = _12963 == 0.0f;
                        float _12977 = _12973;
                        precise float _12978 = _12963 * _12965;
                        float _12981 = _12978;
                        precise float _12982 = mad(_12961, _12931, _12856) - _12959;
                        precise float _12983 = _12971 * _12971;
                        precise float _12984 = _12905 * _11278;
                        float _12992 = mad(_12972, clamp(_12984, 0.0f, 1.0f), _12913);
                        float _12993 = mad(asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12769 < _11237) ? 936u : _12769), 2147483584u) >> 2u) * 4 + 0)), mad(_12982, _12928, _12959), asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_12760 < _11237) ? 924u : _12760), 2147483584u) >> 2u) * 4 + 0)));
                        precise float _12995 = _12881 * _12992;
                        bool _12997 = _12992 == 0.0f;
                        precise float _13000 = _12889 * _12992;
                        precise float _13004 = _12897 * _12992;
                        float _13008 = rsqrt(mad(_12981, _12981, mad(_12977, _12977, _12983)));
                        precise float _13009 = (-0.0f) - _12981;
                        precise float _13010 = _13008 * _13009;
                        bool _13011 = _13008 == 0.0f;
                        float _13014 = (_13011 || (_13009 == 0.0f)) ? 0.0f : _13010;
                        precise float _13015 = _12977 * _13008;
                        float _13018 = ((_12977 == 0.0f) || _13011) ? 0.0f : _13015;
                        precise float _13019 = _12971 * _13008;
                        float _13022 = ((_12971 == 0.0f) || _13011) ? 0.0f : _13019;
                        uint _13511;
                        uint _13512;
                        uint _13513;
                        if (_12839 >= _12922)
                        {
                            _13511 = 0u;
                            _13512 = 0u;
                            _13513 = 0u;
                        }
                        else
                        {
                            precise float _13023 = _11278 - _12993;
                            precise float _13024 = _12993 - _11278;
                            uint _13030;
                            uint _13032;
                            uint _13034;
                            uint _13424;
                            uint _13425;
                            uint _13426;
                            uint _13025 = 0u;
                            uint _13027 = _12839;
                            uint _13029 = 0u;
                            uint _13031 = 0u;
                            uint _13033 = 0u;
                            float _13068;
                            uint _13087;
                            bool _13282;
                            float _13290;
                            float _13299;
                            float _13308;
                            float _13316;
                            float _13325;
                            float _13334;
                            float _13343;
                            float _13365;
                            uint _13366;
                            float _13367;
                            uint _13368;
                            float _13369;
                            uint _13370;
                            for (;;)
                            {
                                uint _13035 = _13027 * 144u;
                                uint _13036 = _13035 + 128u;
                                uint _13045 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 2656u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                bool _13047 = (_13045 >> 31u) != 0u;
                                uint _13050 = min((_13047 ? 606783u : _13045), 999999u);
                                uint _13060 = _13047 ? (_13045 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_13045, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                uint _13061 = _13036 + _13060;
                                _13068 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13061 < _13060) ? _13036 : _13061), 2147483584u) >> 2u) * 4 + 0));
                                uint _13069 = _13036 + 4u;
                                uint _13070 = _13069 + _13060;
                                float _13077 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13070 < _13060) ? _13069 : _13070), 2147483584u) >> 2u) * 4 + 0));
                                uint _13078 = _13036 + 8u;
                                uint _13079 = _13078 + _13060;
                                _13087 = asuint(asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13079 < _13060) ? _13078 : _13079), 2147483584u) >> 2u) * 4 + 0)));
                                uint _13088 = _13036 + 12u;
                                uint _13089 = _13088 + _13060;
                                uint _13098 = _13035 + _13060;
                                uint _13106 = _13035 + 4u;
                                uint _13107 = _13106 + _13060;
                                uint _13115 = _13035 + 8u;
                                uint _13116 = _13115 + _13060;
                                uint _13124 = _13035 + 24u;
                                uint _13125 = _13124 + _13060;
                                float _13132 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13125 < _13060) ? _13124 : _13125), 2147483584u) >> 2u) * 4 + 0));
                                uint _13133 = _13124 + 4u;
                                uint _13134 = _13133 + _13060;
                                precise float _13143 = _11281 - asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13107 < _13060) ? _13106 : _13107), 2147483584u) >> 2u) * 4 + 0));
                                precise float _13144 = _11278 - asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13116 < _13060) ? _13115 : _13116), 2147483584u) >> 2u) * 4 + 0));
                                precise float _13145 = _11276 - asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13098 < _13060) ? _13035 : _13098), 2147483584u) >> 2u) * 4 + 0));
                                precise float _13146 = (-0.0f) - _13143;
                                precise float _13148 = _13077 * _13144;
                                precise float _13153 = _13132 * _13145;
                                float4 _13167 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13089 < _13060) ? _13088 : _13089), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float2(_13153, mad(_13146, asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13134 < _13060) ? _13133 : _13134), 2147483584u) >> 2u) * 4 + 0)), 1.0f)), _13148);
                                uint _13172 = _13035 + 64u;
                                uint _13173 = _13035 + 112u;
                                uint _13174 = _13172 + _13060;
                                uint _13182 = _13172 + 4u;
                                uint _13183 = _13182 + _13060;
                                uint _13191 = _13172 + 8u;
                                uint _13192 = _13191 + _13060;
                                uint _13200 = _13035 + 80u;
                                uint _13201 = _13200 + _13060;
                                float _13208 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13201 < _13060) ? _13200 : _13201), 2147483584u) >> 2u) * 4 + 0));
                                uint _13209 = _13200 + 4u;
                                uint _13210 = _13209 + _13060;
                                float _13217 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13210 < _13060) ? _13209 : _13210), 2147483584u) >> 2u) * 4 + 0));
                                uint _13218 = _13200 + 8u;
                                uint _13219 = _13218 + _13060;
                                float _13226 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13219 < _13060) ? _13218 : _13219), 2147483584u) >> 2u) * 4 + 0));
                                uint _13227 = _13035 + 96u;
                                uint _13228 = _13173 + _13060;
                                uint _13236 = _13173 + 4u;
                                uint _13237 = _13236 + _13060;
                                uint _13245 = _13173 + 8u;
                                uint _13246 = _13245 + _13060;
                                uint _13254 = _13227 + _13060;
                                uint _13262 = _13227 + 4u;
                                uint _13263 = _13262 + _13060;
                                uint _13271 = _13227 + 8u;
                                uint _13272 = _13271 + _13060;
                                uint _13280 = _13035 + 36u;
                                uint _13281 = _13035 + 52u;
                                _13282 = _13087 != 1u;
                                uint _13283 = _13281 + _13060;
                                _13290 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13283 < _13060) ? _13281 : _13283), 2147483584u) >> 2u) * 4 + 0));
                                uint _13291 = _13281 + 4u;
                                uint _13292 = _13291 + _13060;
                                _13299 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13292 < _13060) ? _13291 : _13292), 2147483584u) >> 2u) * 4 + 0));
                                uint _13300 = _13281 + 8u;
                                uint _13301 = _13300 + _13060;
                                _13308 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13301 < _13060) ? _13300 : _13301), 2147483584u) >> 2u) * 4 + 0));
                                uint _13309 = _13280 + _13060;
                                _13316 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13309 < _13060) ? _13280 : _13309), 2147483584u) >> 2u) * 4 + 0));
                                uint _13317 = _13280 + 4u;
                                uint _13318 = _13317 + _13060;
                                _13325 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13318 < _13060) ? _13317 : _13318), 2147483584u) >> 2u) * 4 + 0));
                                uint _13326 = _13280 + 8u;
                                uint _13327 = _13326 + _13060;
                                _13334 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13327 < _13060) ? _13326 : _13327), 2147483584u) >> 2u) * 4 + 0));
                                uint _13335 = _13280 + 12u;
                                uint _13336 = _13335 + _13060;
                                _13343 = asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13336 < _13060) ? _13335 : _13336), 2147483584u) >> 2u) * 4 + 0));
                                precise float _13344 = _13167.x - asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13174 < _13060) ? _13172 : _13174), 2147483584u) >> 2u) * 4 + 0));
                                precise float _13345 = _13167.z - asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13192 < _13060) ? _13191 : _13192), 2147483584u) >> 2u) * 4 + 0));
                                precise float _13346 = _13167.y - asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13183 < _13060) ? _13182 : _13183), 2147483584u) >> 2u) * 4 + 0));
                                precise float _13347 = _13344 * _13208;
                                precise float _13353 = _13346 * _13217;
                                precise float _13359 = _13345 * _13226;
                                _13365 = mad(clamp(_13353, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13237 < _13060) ? _13236 : _13237), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13263 < _13060) ? _13262 : _13263), 2147483584u) >> 2u) * 4 + 0)));
                                _13366 = asuint(_13365);
                                _13367 = mad(clamp(_13359, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13246 < _13060) ? _13245 : _13246), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13272 < _13060) ? _13271 : _13272), 2147483584u) >> 2u) * 4 + 0)));
                                _13368 = asuint(_13367);
                                _13369 = mad(clamp(_13347, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13228 < _13060) ? _13173 : _13228), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_13050).Load<uint>((min(((_13254 < _13060) ? _13227 : _13254), 2147483584u) >> 2u) * 4 + 0)));
                                _13370 = asuint(_13369);
                                if (_13282)
                                {
                                    uint _20252;
                                    uint _20253;
                                    uint _20254;
                                    if (_13087 != 2u)
                                    {
                                        _20252 = _13366;
                                        _20253 = _13370;
                                        _20254 = _13368;
                                    }
                                    else
                                    {
                                        precise float _13395 = _13365 * _13365;
                                        float _13397 = mad(_13367, _13367, mad(_13369, _13369, _13395));
                                        float _13407 = asfloat(((9.9999997473787516355514526367188e-05f < _13397) && (_12169 && (_12166 && (_11259 ? true : (_3015 ? false : true))))) ? asuint(rsqrt(_13397)) : 0u);
                                        precise float _13408 = _13407 * _13369;
                                        bool _13409 = _13407 == 0.0f;
                                        precise float _13414 = _13407 * _13365;
                                        precise float _13419 = _13407 * _13367;
                                        _20252 = asuint((_13409 || (_13365 == 0.0f)) ? 0.0f : _13414);
                                        _20253 = asuint((_13409 || (_13369 == 0.0f)) ? 0.0f : _13408);
                                        _20254 = asuint((_13409 || (_13367 == 0.0f)) ? 0.0f : _13419);
                                    }
                                    _13424 = _20252;
                                    _13425 = _20253;
                                    _13426 = _20254;
                                }
                                else
                                {
                                    precise float _13371 = _13365 * _13365;
                                    float _13372 = mad(_13369, _13369, _13371);
                                    float _13382 = asfloat(((9.9999997473787516355514526367188e-05f < _13372) && (_12169 && (_12166 && (_11259 ? true : (_3015 ? false : true))))) ? asuint(rsqrt(_13372)) : 0u);
                                    precise float _13383 = _13382 * _13369;
                                    bool _13384 = _13382 == 0.0f;
                                    precise float _13389 = _13382 * _13365;
                                    _13424 = asuint((_13384 || (_13365 == 0.0f)) ? 0.0f : _13389);
                                    _13425 = asuint((_13384 || (_13369 == 0.0f)) ? 0.0f : _13383);
                                    _13426 = _13368;
                                }
                                precise float _13427 = _13023 - _13299;
                                precise float _13428 = _13343 + _13024;
                                float _13429 = asfloat(_13426);
                                precise float _13430 = _13334 * _13429;
                                float _13434 = _13430;
                                uint _13028 = _13027 + 1u;
                                precise float _13435 = _13427 * _13308;
                                float _13440 = clamp(_13435, 0.0f, 1.0f);
                                uint _13441 = asuint(_13440);
                                precise float _13442 = _13428 * _13290;
                                float _13447 = clamp(_13442, 0.0f, 1.0f);
                                uint _13448 = asuint(_13447);
                                precise float _13451 = _13316 * _13447;
                                precise float _13464 = _13325 * _13440;
                                bool _13473 = _12169 && (_12166 && (_11259 ? true : (_3015 ? false : true)));
                                precise float _13477 = 1.0f - ((((_13441 | _13448) & 2147483647u) == 0u) ? asfloat(_13441 & _13448) : max(_13440, _13447));
                                float _13480 = asfloat(((1.0f > _13440) && _13473) ? 1065353216u : 0u);
                                precise float _13481 = _13068 * _13480;
                                float _13485 = _13481;
                                precise float _13486 = _13434 * _13477;
                                float _13491 = asfloat(((0.0f < _13440) && _13473) ? asuint(_13464) : asuint(_13451));
                                float _13492 = asfloat(_13425);
                                precise float _13493 = _13491 * _13492;
                                bool _13494 = _13491 == 0.0f;
                                float _13498 = asfloat(_13424);
                                precise float _13499 = _13491 * _13498;
                                _13030 = asuint(mad(_13486, _13485, asfloat(_13029)));
                                _13034 = asuint(mad(_13493, _13485, asfloat(_13033)));
                                _13032 = asuint(mad(_13499, _13485, asfloat(_13031)));
                                uint _13026 = _13025 + 1u;
                                if ((_13028 == _12922) || (_13026 >= 1048576u))
                                {
                                    break;
                                }
                                else
                                {
                                    _13025 = _13026;
                                    _13027 = _13028;
                                    _13029 = _13030;
                                    _13031 = _13032;
                                    _13033 = _13034;
                                    continue;
                                }
                            }
                            _13511 = _13030;
                            _13512 = _13032;
                            _13513 = _13034;
                        }
                        precise float _13515 = asfloat(_13512) + (_13000);
                        precise float _13517 = asfloat(_13513) + (_12995);
                        precise float _13519 = asfloat(_13511) + (_13004);
                        precise float _13520 = _13022 * _13515;
                        precise float _13527 = (-0.0f) - mad(_13014, _13519, mad(_13018, _13517, _13520));
                        float _13528 = mad(_13022, _13527, _13515);
                        float _13529 = mad(_13018, _13527, _13517);
                        float _13530 = mad(_13014, _13527, _13519);
                        precise float _13531 = _13528 * _13528;
                        float _13533 = mad(_13530, _13530, mad(_13529, _13529, _13531));
                        bool _13536 = (0.001000000047497451305389404296875f < _13533) && (_11259 || _11728);
                        precise float _13537 = _13517 * _13517;
                        float _13540 = _13536 ? rsqrt(_13533) : 0.0f;
                        precise float _13545 = _13540 * _13529;
                        bool _13546 = _13540 == 0.0f;
                        float _13550 = _13536 ? ((_13546 || (_13529 == 0.0f)) ? 0.0f : _13545) : _13529;
                        precise float _13551 = _13540 * _13528;
                        float _13555 = _13536 ? ((_13546 || (_13528 == 0.0f)) ? 0.0f : _13551) : _13528;
                        precise float _13556 = _13540 * _13530;
                        float _13560 = _13536 ? ((_13546 || (_13530 == 0.0f)) ? 0.0f : _13556) : _13530;
                        float _13562 = _13536 ? sqrt(_13536 ? mad(_13519, _13519, _13536 ? mad(_13515, _13515, _13536 ? _13537 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
                        precise float _13563 = _13550 * _13562;
                        bool _13565 = _13562 == 0.0f;
                        precise float _13569 = _13555 * _13562;
                        precise float _13574 = _13560 * _13562;
                        precise float _13579 = _12993 - _11278;
                        precise float _13580 = (_13536 ? (((_13560 == 0.0f) || _13565) ? 0.0f : _13574) : 0.0f) - _13519;
                        precise float _13581 = (_13536 ? (((_13555 == 0.0f) || _13565) ? 0.0f : _13569) : 0.0f) - _13515;
                        precise float _13582 = (_13536 ? (((_13550 == 0.0f) || _13565) ? 0.0f : _13563) : 0.0f) - _13517;
                        uint _13583 = 904u + _11237;
                        uint _13592 = 908u + _11237;
                        float _13600 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_13592 < _11237) ? 908u : _13592), 2147483584u) >> 2u) * 4 + 0));
                        uint _13601 = 912u + _11237;
                        float _13609 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_13601 < _11237) ? 912u : _13601), 2147483584u) >> 2u) * 4 + 0));
                        precise float _13610 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_13583 < _11237) ? 904u : _13583), 2147483584u) >> 2u) * 4 + 0)) + _13579;
                        precise float _13611 = _13610 * _13600;
                        float _13616 = clamp(_13611, 0.0f, 1.0f);
                        precise float _13617 = _13609 * _13616;
                        float _13621 = _13617;
                        float _13622 = mad(_13621, _13581, _13515);
                        float _13623 = mad(_13621, _13582, _13517);
                        float _13624 = mad(_13621, _13580, _13519);
                        precise float _13626 = asfloat(_12711) - _13622;
                        precise float _13628 = asfloat(_12710) - _13623;
                        precise float _13630 = asfloat(_12712) - _13624;
                        _20249 = asuint(mad(_13628, _12168, _13623));
                        _20250 = asuint(mad(_13626, _12168, _13622));
                        _20251 = asuint(mad(_13630, _12168, _13624));
                    }
                    _13637 = _20249;
                    _13638 = _20250;
                    _13639 = _20251;
                }
                uint _13643 = (((_10968 << 8u) >> 8u) * 12616645u) + 1013904223u;
                precise float _13644 = _1498 * _1498;
                precise float _13645 = _1520 * _1520;
                precise float _13646 = _1565 * _1565;
                uint _13649 = ((_13643 << 8u) >> 8u) * 12616645u;
                uint _13651 = _13649 + 1013904223u;
                uint _13658 = (12616645u * (((_13649 + 1289706101u) << 8u) >> 8u)) + 1013904223u;
                precise float _13660 = 1.0f - asfloat(_11078);
                uint _13661 = asuint(_13660);
                float _13662 = mad(_1499, _1499, mad(_1497, _1497, _13644));
                float _13663 = mad(_1521, _1521, mad(_1519, _1519, _13645));
                float _13664 = mad(_1566, _1566, mad(_1564, _1564, _13646));
                uint _13668 = (_13658 << 8u) >> 8u;
                uint _13670 = (((_13651 << 8u) >> 8u) * _13668) + _13643;
                uint _13671 = _2754 * 80u;
                uint _13672 = _13671 + 56u;
                uint _13673 = _13672 + _11190;
                uint _13677 = min(((_13673 < _11190) ? _13672 : _13673), 2147483584u) >> 2u;
                float3 _13687 = asfloat(heap_ByteAddressBuffer(_11178).Load3(_13677 * 4 + 0));
                float _13690 = _13687.z;
                uint _13692 = _13671 + 68u;
                uint _13693 = _13692 + _11190;
                uint _13697 = min(((_13693 < _11190) ? _13692 : _13693), 2147483584u) >> 2u;
                float3 _13707 = asfloat(heap_ByteAddressBuffer(_11178).Load3(_13697 * 4 + 0));
                float _13708 = _13707.x;
                float _13710 = _13707.y;
                float _13711 = _13707.z;
                uint _13713 = _13671 + _11190;
                uint _13721 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_13713 < _11190) ? _13671 : _13713), 2147483584u) >> 2u) * 4 + 0)));
                uint _13722 = _13671 + 44u;
                uint _13723 = _13722 + _11190;
                uint _13727 = min(((_13723 < _11190) ? _13722 : _13723), 2147483584u) >> 2u;
                float3 _13737 = asfloat(heap_ByteAddressBuffer(_11178).Load3(_13727 * 4 + 0));
                float _13738 = _13737.x;
                float _13739 = _13737.y;
                float _13740 = _13737.z;
                uint _13741 = _13671 + 12u;
                uint _13742 = _13741 + _11190;
                uint _13750 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_13742 < _11190) ? _13741 : _13742), 2147483584u) >> 2u) * 4 + 0)));
                uint _13751 = _13671 + 16u;
                uint _13752 = _13751 + _11190;
                uint _13760 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_13752 < _11190) ? _13751 : _13752), 2147483584u) >> 2u) * 4 + 0)));
                uint _13761 = _13671 + 20u;
                uint _13762 = _13761 + _11190;
                uint _13770 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_13762 < _11190) ? _13761 : _13762), 2147483584u) >> 2u) * 4 + 0)));
                uint _13771 = _13671 + 24u;
                uint _13772 = _13771 + _11190;
                uint _13780 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_13772 < _11190) ? _13771 : _13772), 2147483584u) >> 2u) * 4 + 0)));
                uint _13781 = _13671 + 28u;
                uint _13782 = _13781 + _11190;
                float _13789 = asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_13782 < _11190) ? _13781 : _13782), 2147483584u) >> 2u) * 4 + 0));
                uint _13790 = _13671 + 32u;
                uint _13791 = _13790 + _11190;
                uint _13795 = min(((_13791 < _11190) ? _13790 : _13791), 2147483584u) >> 2u;
                float3 _13805 = asfloat(heap_ByteAddressBuffer(_11178).Load3(_13795 * 4 + 0));
                float _13806 = _13805.x;
                float _13807 = _13805.y;
                float _13808 = _13805.z;
                uint _13810 = (_13670 << 8u) >> 8u;
                uint _13812 = (_13810 * _13668) + _13651;
                uint _13813 = 960u + _11237;
                float _13821 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_13813 < _11237) ? 960u : _13813), 2147483584u) >> 2u) * 4 + 0));
                float _13823 = rsqrt(_13662);
                bool _13824 = 0.0f < _13662;
                uint _13828 = (_13810 * ((_13812 << 8u) >> 8u)) + _13658;
                float _13831 = rsqrt(_13663);
                bool _13832 = 0.0f < _13663;
                uint _13833 = _13828 >> 12u;
                uint _13834 = (_13812 >> 12u) ^ _13812;
                bool _13835 = 0.0f < _13664;
                float _13836 = rsqrt(_13664);
                uint _13838 = _13833 ^ _13828;
                uint _13842 = (_13838 << 8u) >> 8u;
                uint _13844 = (((_13834 << 8u) >> 8u) * _13842) + ((_13670 >> 12u) ^ _13670);
                float _13845 = asfloat(_13637);
                precise float _13846 = _13821 * _13845;
                bool _13847 = _13821 == 0.0f;
                float _13850 = (_13847 || (_13845 == 0.0f)) ? 0.0f : _13846;
                float _13851 = asfloat(_13639);
                precise float _13852 = _13821 * _13851;
                float _13855 = (_13847 || (_13851 == 0.0f)) ? 0.0f : _13852;
                float _13856 = asfloat(_13638);
                precise float _13857 = _13821 * _13856;
                float _13860 = (_13847 || (_13856 == 0.0f)) ? 0.0f : _13857;
                uint _13862 = (_13844 << 8u) >> 8u;
                uint _13864 = (_13862 * _13842) + _13834;
                precise float _13865 = _13850 * _1497;
                bool _13866 = _13850 == 0.0f;
                bool _13867 = _1497 == 0.0f;
                precise float _13870 = _13850 * _1519;
                bool _13871 = _1519 == 0.0f;
                precise float _13874 = _13850 * _1564;
                bool _13875 = _1564 == 0.0f;
                float _13888 = float(16777215u & _13864);
                float _13889 = mad(_1499, _13855, mad(_1498, _13860, (_13866 || _13867) ? 0.0f : _13865));
                float _13890 = mad(_1521, _13855, mad(_1520, _13860, (_13866 || _13871) ? 0.0f : _13870));
                float _13891 = mad(_1566, _13855, mad(_1565, _13860, (_13866 || _13875) ? 0.0f : _13874));
                float _13892 = float(16777215u & _13844);
                float _13893 = float(16777215u & ((_13862 * ((_13864 << 8u) >> 8u)) + _13838));
                precise float _13895 = _13831 * _13890;
                bool _13896 = _13831 == 0.0f;
                uint _13900 = asuint((_13896 || (_13890 == 0.0f)) ? 0.0f : _13895);
                precise float _13901 = _13836 * _13891;
                bool _13902 = _13836 == 0.0f;
                uint _13906 = asuint((_13902 || (_13891 == 0.0f)) ? 0.0f : _13901);
                precise float _13907 = 5.9604644775390625e-08f * _13892;
                uint _13911 = _13832 ? _13900 : 0u;
                uint _13912 = _13835 ? _13906 : 0u;
                precise float _13913 = _2182 - _13687.y;
                precise float _13914 = _2141 - _13687.x;
                precise float _13916 = _13823 * _13889;
                bool _13917 = _13823 == 0.0f;
                uint _13921 = asuint((_13917 || (_13889 == 0.0f)) ? 0.0f : _13916);
                precise float _13922 = 5.9604644775390625e-08f * _13888;
                uint _13927 = (_13721 << 24u) >> 24u;
                bool _13928 = _13927 == 0u;
                precise float _13929 = _13913 * _13710;
                precise float _13934 = _2221 - _13690;
                uint _13936 = _13824 ? _13921 : 0u;
                precise float _13937 = 5.9604644775390625e-08f * _13893;
                uint _13940 = asuint(_13937);
                float _13943 = clamp(mad(_13934, _13711, mad(_13914, _13708, _13929)), 0.0f, 1.0f);
                uint _13969;
                uint _13970;
                uint _13971;
                uint _13972;
                uint _13973;
                uint _13974;
                uint _13975;
                uint _13976;
                uint _13977;
                uint _13978;
                uint _13979;
                uint _13980;
                uint _13981;
                uint _13982;
                uint _13983;
                uint _13984;
                uint _13985;
                uint _13986;
                uint _13987;
                uint _13988;
                uint _13989;
                uint _13990;
                uint _13991;
                uint _13992;
                uint _13993;
                if (_13928)
                {
                    float _13944 = asfloat(_13936);
                    precise float _13945 = _13944 * _13944;
                    float _13946 = asfloat(_13911);
                    float _13948 = asfloat(_13912);
                    float _13949 = mad(_13948, _13948, mad(_13946, _13946, _13945));
                    float _13950 = rsqrt(_13949);
                    precise float _13953 = _13948 * _13950;
                    bool _13955 = _13950 == 0.0f;
                    precise float _13959 = _13946 * _13950;
                    precise float _13964 = _13944 * _13950;
                    _13969 = 0u;
                    _13970 = 0u;
                    _13971 = 0u;
                    _13972 = 260u;
                    _13973 = 261u;
                    _13974 = 262u;
                    _13975 = 263u;
                    _13976 = 268u;
                    _13977 = 269u;
                    _13978 = 270u;
                    _13979 = 271u;
                    _13980 = asuint(sqrt(_13949));
                    _13981 = asuint(((_13948 == 0.0f) || _13955) ? 0.0f : _13953);
                    _13982 = asuint(((_13946 == 0.0f) || _13955) ? 0.0f : _13959);
                    _13983 = asuint(((_13944 == 0.0f) || _13955) ? 0.0f : _13964);
                    _13984 = 1065353216u;
                    _13985 = 1065353216u;
                    _13986 = 0u;
                    _13987 = 0u;
                    _13988 = 0u;
                    _13989 = 1065353216u;
                    _13990 = 0u;
                    _13991 = 0u;
                    _13992 = 0u;
                    _13993 = _13940;
                }
                else
                {
                    _13969 = asuint(_13893);
                    _13970 = asuint(_13934);
                    _13971 = _11078;
                    _13972 = asuint(_13914);
                    _13973 = _13921;
                    _13974 = asuint(_13690);
                    _13975 = asuint(_13708);
                    _13976 = asuint(_13711);
                    _13977 = _13900;
                    _13978 = _13906;
                    _13979 = _13833;
                    _13980 = _10936;
                    _13981 = _13912;
                    _13982 = _13911;
                    _13983 = _13936;
                    _13984 = _10937;
                    _13985 = _10938;
                    _13986 = _10939;
                    _13987 = _10940;
                    _13988 = _10941;
                    _13989 = _10942;
                    _13990 = _10943;
                    _13991 = _10944;
                    _13992 = _10945;
                    _13993 = _10946;
                }
                uint _14774;
                uint _14775;
                uint _14776;
                uint _14777;
                uint _14778;
                uint _14779;
                uint _14780;
                uint _14781;
                uint _14782;
                uint _14783;
                uint _14784;
                uint _14785;
                uint _14786;
                uint _14787;
                uint _14788;
                uint _14789;
                uint _14790;
                uint _14791;
                uint _14792;
                uint _14793;
                uint _14794;
                uint _14795;
                uint _14796;
                uint _14797;
                uint _14798;
                bool _20094;
                bool _20478;
                if (_13928)
                {
                    _14774 = _13969;
                    _14775 = _13970;
                    _14776 = _13971;
                    _14777 = _13972;
                    _14778 = _13973;
                    _14779 = _13974;
                    _14780 = _13975;
                    _14781 = _13976;
                    _14782 = _13977;
                    _14783 = _13978;
                    _14784 = _13979;
                    _14785 = _13980;
                    _14786 = _13981;
                    _14787 = _13982;
                    _14788 = _13983;
                    _14789 = _13984;
                    _14790 = _13985;
                    _14791 = _13986;
                    _14792 = _13987;
                    _14793 = _13988;
                    _14794 = _13989;
                    _14795 = _13990;
                    _14796 = _13991;
                    _14797 = _13992;
                    _14798 = _13993;
                    _20478 = _20476;
                    _20094 = true;
                }
                else
                {
                    float _13994 = asfloat(_13983);
                    precise float _13995 = _13994 * _13994;
                    uint _13999 = asuint(spvUnpackHalf2x16(_13750 & 65535u).x);
                    float _14000 = asfloat(_13982);
                    float _14002 = asfloat(_13981);
                    float _14003 = mad(_14002, _14002, mad(_14000, _14000, _13995));
                    float _14004 = rsqrt(_14003);
                    uint _14005 = _13671 + 4u;
                    uint _14006 = _14005 + _11190;
                    uint _14010 = min(((_14006 < _11190) ? _14005 : _14006), 2147483584u) >> 2u;
                    float2 _14017 = asfloat(heap_ByteAddressBuffer(_11178).Load2(_14010 * 4 + 0));
                    uint _14019 = asuint(_14017.x);
                    uint _14021 = asuint(_14017.y);
                    float _14022 = sqrt(_14003);
                    precise float _14024 = _14002 * _14004;
                    bool _14026 = _14004 == 0.0f;
                    uint _14029 = asuint(((_14002 == 0.0f) || _14026) ? 0.0f : _14024);
                    precise float _14030 = _14000 * _14004;
                    uint _14034 = asuint(((_14000 == 0.0f) || _14026) ? 0.0f : _14030);
                    precise float _14035 = _13994 * _14004;
                    uint _14039 = asuint(((_13994 == 0.0f) || _14026) ? 0.0f : _14035);
                    bool _14040 = 9.9999997473787516355514526367188e-05f < _14022;
                    uint _14046;
                    uint _14048;
                    uint _14050;
                    uint _14054;
                    uint _14056;
                    uint _14058;
                    uint _14060;
                    uint _14062;
                    uint _14064;
                    uint _14066;
                    uint _14068;
                    uint _14070;
                    uint _14072;
                    uint _14052;
                    bool _20096;
                    bool _20477;
                    uint _14041 = 0u;
                    uint _14043 = 0u;
                    uint _14045 = 0u;
                    uint _14047 = 0u;
                    uint _14049 = 0u;
                    uint _14051 = _14019;
                    uint _14053 = 1065353216u;
                    uint _14055 = 1065353216u;
                    uint _14057 = 0u;
                    uint _14059 = 0u;
                    uint _14061 = 0u;
                    uint _14063 = 1065353216u;
                    uint _14065 = 0u;
                    uint _14067 = 0u;
                    uint _14069 = 0u;
                    uint _14071 = _13940;
                    uint _14044;
                    uint _14073;
                    uint _14083;
                    uint _14093;
                    uint _14103;
                    uint _14113;
                    uint _14123;
                    float _14132;
                    float _14149;
                    float _14150;
                    float _14151;
                    float _14168;
                    float _14169;
                    float _14170;
                    bool _14171;
                    for (;;)
                    {
                        _14073 = 255u & _14051;
                        _14044 = _14043 + 1u;
                        uint _14074 = _14073 * 80u;
                        uint _14075 = _14074 + _11190;
                        _14083 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_14075 < _11190) ? _14074 : _14075), 2147483584u) >> 2u) * 4 + 0)));
                        uint _14084 = _14074 + 12u;
                        uint _14085 = _14084 + _11190;
                        _14093 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_14085 < _11190) ? _14084 : _14085), 2147483584u) >> 2u) * 4 + 0)));
                        uint _14094 = _14074 + 16u;
                        uint _14095 = _14094 + _11190;
                        _14103 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_14095 < _11190) ? _14094 : _14095), 2147483584u) >> 2u) * 4 + 0)));
                        uint _14104 = _14074 + 20u;
                        uint _14105 = _14104 + _11190;
                        _14113 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_14105 < _11190) ? _14104 : _14105), 2147483584u) >> 2u) * 4 + 0)));
                        uint _14114 = _14074 + 24u;
                        uint _14115 = _14114 + _11190;
                        _14123 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_14115 < _11190) ? _14114 : _14115), 2147483584u) >> 2u) * 4 + 0)));
                        uint _14124 = _14074 + 28u;
                        uint _14125 = _14124 + _11190;
                        _14132 = asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_14125 < _11190) ? _14124 : _14125), 2147483584u) >> 2u) * 4 + 0));
                        uint _14133 = _14074 + 32u;
                        uint _14134 = _14133 + _11190;
                        uint _14138 = min(((_14134 < _11190) ? _14133 : _14134), 2147483584u) >> 2u;
                        float3 _14148 = asfloat(heap_ByteAddressBuffer(_11178).Load3(_14138 * 4 + 0));
                        _14149 = _14148.x;
                        _14150 = _14148.y;
                        _14151 = _14148.z;
                        uint _14152 = _14074 + 44u;
                        uint _14153 = _14152 + _11190;
                        uint _14157 = min(((_14153 < _11190) ? _14152 : _14153), 2147483584u) >> 2u;
                        float3 _14167 = asfloat(heap_ByteAddressBuffer(_11178).Load3(_14157 * 4 + 0));
                        _14168 = _14167.x;
                        _14169 = _14167.y;
                        _14170 = _14167.z;
                        _14171 = int(_14044) < int(_13927);
                        uint _14191;
                        if (_14171)
                        {
                            uint _14174 = (_14044 == 4u) ? _14021 : (_14051 >> 8u);
                            uint _14177 = ((255u & _14174) * 80u) + 12u;
                            uint _14178 = _14177 + _11190;
                            _14052 = _14174;
                            _14191 = asuint(spvUnpackHalf2x16(asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_14178 < _11190) ? _14177 : _14178), 2147483584u) >> 2u) * 4 + 0))) & 65535u).x);
                        }
                        else
                        {
                            _14052 = _14051;
                            _14191 = _13999;
                        }
                        precise float _14198 = (-0.0f) - spvUnpackHalf2x16(_14103).x;
                        float _14201 = mad(_14022, 1.0f, _14198);
                        uint _14205 = (12616645u * (((_14071 + _14073) << 8u) >> 8u)) + 1013904223u;
                        precise float _14207 = 1.0f / mad(spvUnpackHalf2x16(_14103 >> 16u).x, 1.0f, _14198);
                        float _14210 = mad(spvUnpackHalf2x16(_14113).x, 0.00999999977648258209228515625f, 0.0f);
                        uint _14214 = (12616645u * ((_14205 << 8u) >> 8u)) + 1013904223u;
                        float _14218 = mad(spvUnpackHalf2x16(_14113 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                        uint _14222 = (12616645u * ((_14214 << 8u) >> 8u)) + _14205;
                        float2 _14225 = spvUnpackHalf2x16((_14083 >> 16u) & 65535u);
                        float _14226 = _14225.x;
                        uint _14227 = asuint(_14226);
                        precise float _14228 = _14201 * _14207;
                        uint _14238 = (12616645u * ((_14222 << 8u) >> 8u)) + _14214;
                        float _14240 = asfloat(_14061);
                        precise float _14241 = _14149 * _14240;
                        bool _14242 = _14149 == 0.0f;
                        bool _14243 = _14240 == 0.0f;
                        float _14246 = asfloat(_14063);
                        precise float _14247 = _14149 * _14246;
                        bool _14248 = _14246 == 0.0f;
                        uint _14251 = 28u & (_14083 >> 6u);
                        uint _14262 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 1760u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                        bool _14264 = (_14262 >> 31u) != 0u;
                        uint _14267 = min((_14264 ? 606783u : _14262), 999999u);
                        uint _14277 = _14264 ? (_14262 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_14262, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                        uint _14278 = 1548u + _14277;
                        float _14286 = asfloat(heap_ByteAddressBuffer(_14267).Load<uint>((min(((_14278 < _14277) ? 1548u : _14278), 2147483584u) >> 2u) * 4 + 0));
                        float _14287 = asfloat(_14059);
                        precise float _14288 = _14149 * _14287;
                        bool _14289 = _14287 == 0.0f;
                        float _14292 = asfloat(_14055);
                        uint _14294 = (_14238 >> 12u) ^ _14238;
                        precise float _14295 = _14168 * _14240;
                        bool _14296 = _14168 == 0.0f;
                        precise float _14299 = _14168 * _14287;
                        precise float _14302 = _14168 * _14246;
                        float4 _14321 = heap_Texture1D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_144 + 352u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(((_14201 == 0.0f) || (_14207 == 0.0f)) ? 0.0f : _14228, 0.0f, 1.0f), 0.0f);
                        float _14322 = _14321.x;
                        uint _14326 = (12616645u * ((_14294 << 8u) >> 8u)) + ((_14222 >> 12u) ^ _14222);
                        float _14332 = mad(spvUnpackHalf2x16(_14093 >> 16u).x, asfloat(_11165), 0.0f);
                        float _14333 = asfloat(_14057);
                        uint _14339 = (12616645u * ((_14326 << 8u) >> 8u)) + _14294;
                        float _14340 = asfloat(_14065);
                        uint _14344 = (_14326 >> 12u) ^ _14326;
                        precise float _14347 = _14286 * 0.15915493667125701904296875f;
                        float _14349 = _14347;
                        uint _14353 = (12616645u * ((_14344 << 8u) >> 8u)) + 1013904223u;
                        precise float _14356 = _14210 * _14349;
                        bool _14358 = _14349 == 0.0f;
                        float _14360 = _14356;
                        precise float _14361 = _14218 * _14349;
                        float _14364 = _14361;
                        uint _14368 = (12616645u * ((_14353 << 8u) >> 8u)) + 1013904223u;
                        float _14371 = asfloat(_14069);
                        float _14372 = mad(_14151, _14371, mad(_14150, _14292, (_14242 || _14243) ? 0.0f : _14241));
                        uint _14377 = (12616645u * ((_14368 << 8u) >> 8u)) + _14353;
                        precise float _14378 = float(16777215u & _14344) + _13892;
                        precise float _14379 = float((16777215u & _14339) ^ (_14339 >> 12u)) + _13888;
                        float _14387 = asfloat(_14191);
                        precise float _14388 = _14387 * _14387;
                        uint _14392 = (12616645u * ((_14377 << 8u) >> 8u)) + _14368;
                        precise float _14393 = 5.9604644775390625e-08f * _14378;
                        float _14395 = _14393;
                        precise float _14397 = 5.9604644775390625e-08f * _14379;
                        float _14399 = _14397;
                        float2 _14403 = spvUnpackHalf2x16(_14123);
                        float _14404 = _14403.x;
                        precise float _14405 = (-0.0f) - _14404;
                        float _14408 = asfloat(_14067);
                        float _14409 = mad(_14151, _14408, mad(_14150, _14333, (_14242 || _14248) ? 0.0f : _14247));
                        float _14411 = mad(_14170, _14371, mad(_14169, _14292, (_14296 || _14243) ? 0.0f : _14295));
                        float _14412 = asfloat(_14053);
                        float _14413 = mad(_14170, _14412, mad(_14169, _14340, (_14296 || _14289) ? 0.0f : _14299));
                        uint _14414 = (_14392 >> 12u) ^ _14392;
                        float _14415 = mad(_14151, _14412, mad(_14150, _14340, (_14242 || _14289) ? 0.0f : _14288));
                        float _14416 = mad(_14170, _14408, mad(_14169, _14333, (_14296 || _14248) ? 0.0f : _14302));
                        precise float _14417 = 1.0f / ((((953267991u | _14227) & 2147483647u) == 0u) ? asfloat(953267991u & _14227) : max(9.9999997473787516355514526367188e-05f, _14226));
                        precise float _14418 = _14388 * _14388;
                        uint _14422 = (12616645u * ((_14414 << 8u) >> 8u)) + ((_14377 >> 12u) ^ _14377);
                        precise float _14423 = _14413 * _14409;
                        bool _14424 = _14413 == 0.0f;
                        bool _14425 = _14409 == 0.0f;
                        precise float _14428 = _14411 * _14415;
                        bool _14429 = _14411 == 0.0f;
                        bool _14430 = _14415 == 0.0f;
                        uint _14436 = (12616645u * ((_14422 << 8u) >> 8u)) + _14414;
                        _14072 = (_14422 >> 12u) ^ _14422;
                        float _14444 = mad(1.1920928955078125e-07f, float((16777215u & _14436) ^ (_14436 >> 12u)), -1.0f);
                        float _14445 = mad(1.1920928955078125e-07f, float(16777215u & _14072), -1.0f);
                        precise float _14446 = _14444 * _14444;
                        float _14448 = rsqrt(mad(_14445, _14445, _14446));
                        precise float _14449 = _14444 * _14448;
                        bool _14451 = _14448 == 0.0f;
                        float _14453 = ((_14444 == 0.0f) || _14451) ? 0.0f : _14449;
                        precise float _14454 = _14445 * _14448;
                        float _14457 = ((_14445 == 0.0f) || _14451) ? 0.0f : _14454;
                        uint _14472 = min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3840u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                        uint _14475 = min(67u, 2047u);
                        float4 _14479 = heap_Texture2D_float4(_14472).SampleLevel(heap_sampler(_14475), float2(mad(_14360, _14457, _14395), mad(_14360, _14453, _14399)), 0.0f);
                        float _14481 = _14479.x;
                        float _14482 = _14479.y;
                        float4 _14483 = heap_Texture2D_float4(_14472).SampleLevel(heap_sampler(_14475), float2(mad(_14364, _14457, _14395), mad(_14364, _14453, _14399)), 0.0f);
                        uint _14488 = ((_14251 + 32356u) - 32260u) >> 2u;
                        uint _14494 = ((_14251 + 32324u) - 32260u) >> 2u;
                        uint _14502 = ((_14251 + 32260u) - 32260u) >> 2u;
                        uint _14508 = ((_14251 + 32292u) - 32260u) >> 2u;
                        float _14516 = asfloat(_14040 ? _14034 : 0u);
                        precise float _14517 = _14372 * _14516;
                        bool _14518 = _14372 == 0.0f;
                        bool _14519 = _14516 == 0.0f;
                        precise float _14522 = _14411 * _14516;
                        float _14525 = asfloat(_14040 ? _14039 : 0u);
                        float _14528 = asfloat(_14040 ? _14029 : 0u);
                        precise float _14531 = _14332 * _14322;
                        float _14535 = ((_14332 == 0.0f) || (_14322 == 0.0f)) ? 0.0f : _14531;
                        float _14536 = mad(_14535, mad(spvUnpackHalf2x16(_14123 >> 16u).x, 1.0f, _14405), _14404);
                        precise float _14537 = _14535 * _14132;
                        float _14541 = ((_14535 == 0.0f) || (_14132 == 0.0f)) ? 0.0f : _14537;
                        precise float _14542 = _14416 * _14372;
                        bool _14543 = _14416 == 0.0f;
                        precise float _14548 = _14483.x - _14481;
                        precise float _14549 = _14548 * 2.0f;
                        precise float _14550 = _14483.y - _14482;
                        precise float _14551 = _14550 * 2.0f;
                        float _14554 = mad(_14388, asfloat(_102[(_14488 > 78u) ? 78u : _14488]), asfloat(_102[(_14494 > 78u) ? 78u : _14494]));
                        float _14555 = mad(_14549, _14535, mad(_14481, 2.0f, -1.0f));
                        float _14556 = mad(_14551, _14535, mad(_14482, 2.0f, -1.0f));
                        precise float _14557 = _14554 * _14387;
                        float _14561 = _14557;
                        precise float _14562 = _14555 * _14536;
                        bool _14564 = _14536 == 0.0f;
                        precise float _14567 = _14556 * _14536;
                        float _14571 = asfloat(_102[(_14502 > 78u) ? 78u : _14502]);
                        precise float _14572 = _14388 * _14571;
                        precise float _14577 = _14561 * _14417;
                        float _14581 = ((_14561 == 0.0f) || (_14417 == 0.0f)) ? 0.0f : _14577;
                        float _14582 = mad(mad(_14415, _14528, mad(_14409, _14525, (_14518 || _14519) ? 0.0f : _14517)), _14541, ((_14555 == 0.0f) || _14564) ? 0.0f : _14562);
                        float _14583 = mad(mad(_14413, _14528, mad(_14416, _14525, (_14429 || _14519) ? 0.0f : _14522)), _14541, ((_14556 == 0.0f) || _14564) ? 0.0f : _14567);
                        float _14585 = mad(asfloat(_102[(_14508 > 78u) ? 78u : _14508]), _14418, _14572);
                        precise float _14586 = (-0.0f) - ((_14424 || _14425) ? 0.0f : _14423);
                        float _14587 = mad(_14416, _14415, _14586);
                        precise float _14588 = (-0.0f) - ((_14429 || _14430) ? 0.0f : _14428);
                        float _14589 = mad(_14413, _14372, _14588);
                        precise float _14590 = _14581 * _14582;
                        bool _14591 = _14581 == 0.0f;
                        bool _14592 = _14582 == 0.0f;
                        float _14594 = (_14591 || _14592) ? 0.0f : _14590;
                        precise float _14595 = _14581 * _14583;
                        bool _14596 = _14583 == 0.0f;
                        float _14598 = (_14591 || _14596) ? 0.0f : _14595;
                        precise float _14599 = _14585 * _14582;
                        bool _14600 = _14585 == 0.0f;
                        float _14602 = (_14600 || _14592) ? 0.0f : _14599;
                        precise float _14603 = (-0.0f) - ((_14543 || _14518) ? 0.0f : _14542);
                        float _14604 = mad(_14411, _14409, _14603);
                        precise float _14605 = _14585 * _14583;
                        float _14607 = (_14600 || _14596) ? 0.0f : _14605;
                        precise float _14608 = (-0.0f) - _14594;
                        float _14609 = mad(_14587, _14608, _14372);
                        float _14610 = mad(_14594, _14594, 1.0f);
                        precise float _14612 = _14602 * _14372;
                        bool _14613 = _14602 == 0.0f;
                        precise float _14616 = 1.0f / _14594;
                        float _14617 = mad(_14598, _14598, 1.0f);
                        float _14618 = mad(_14589, _14608, _14409);
                        precise float _14619 = _14609 * _14609;
                        float _14621 = rsqrt(_14610);
                        precise float _14622 = _14602 * _14409;
                        float _14625 = mad(_14604, _14608, _14415);
                        float _14627 = mad(_14598, _14411, mad(_14594, _14372, _14587));
                        precise float _14628 = 1.0f / _14598;
                        precise float _14630 = (-0.0f) - _14598;
                        float _14631 = mad(_14587, _14630, _14411);
                        precise float _14632 = _14602 * _14415;
                        precise float _14635 = _14602 * _14616;
                        float _14638 = (_14613 || (_14616 == 0.0f)) ? 0.0f : _14635;
                        precise float _14640 = _14607 * _14416;
                        bool _14641 = _14607 == 0.0f;
                        precise float _14644 = _14607 * _14411;
                        precise float _14647 = _14607 * _14413;
                        float _14650 = mad(_14598, _14416, mad(_14594, _14409, _14589));
                        float _14651 = rsqrt(_14617);
                        precise float _14652 = _14627 * _14627;
                        precise float _14653 = _14607 * _14628;
                        float _14656 = (_14641 || (_14628 == 0.0f)) ? 0.0f : _14653;
                        float _14658 = mad(_14589, _14630, _14416);
                        precise float _14660 = (-1.0f) + sqrt(_14610);
                        precise float _14661 = _14631 * _14631;
                        float _14662 = mad(_14604, _14630, _14413);
                        float _14663 = mad(_14598, _14413, mad(_14594, _14415, _14604));
                        float _14665 = rsqrt(mad(_14625, _14625, mad(_14618, _14618, _14619)));
                        precise float _14666 = _14638 * _14660;
                        precise float _14675 = (-1.0f) + sqrt(_14617);
                        precise float _14680 = _14656 * _14675;
                        float _14687 = rsqrt(mad(_14663, _14663, mad(_14650, _14650, _14652)));
                        float _14688 = asfloat((0.001000000047497451305389404296875f < abs(_14594)) ? asuint(((_14638 == 0.0f) || (_14660 == 0.0f)) ? 0.0f : _14666) : 0u);
                        precise float _14689 = (-0.0f) - ((_14613 || _14425) ? 0.0f : _14622);
                        float _14690 = mad(_14688, _14589, _14689);
                        precise float _14691 = _14665 * _14618;
                        bool _14692 = _14665 == 0.0f;
                        _14064 = asuint((_14692 || (_14618 == 0.0f)) ? 0.0f : _14691);
                        precise float _14697 = _14665 * _14609;
                        _14062 = asuint((_14692 || (_14609 == 0.0f)) ? 0.0f : _14697);
                        precise float _14701 = _14665 * _14625;
                        _14060 = asuint((_14692 || (_14625 == 0.0f)) ? 0.0f : _14701);
                        precise float _14705 = (-0.0f) - ((_14613 || _14518) ? 0.0f : _14612);
                        float _14706 = mad(_14688, _14587, _14705);
                        precise float _14707 = (-0.0f) - ((_14613 || _14430) ? 0.0f : _14632);
                        float _14708 = mad(_14688, _14604, _14707);
                        float _14709 = rsqrt(mad(_14662, _14662, mad(_14658, _14658, _14661)));
                        float _14710 = asfloat((0.001000000047497451305389404296875f < abs(_14598)) ? asuint(((_14656 == 0.0f) || (_14675 == 0.0f)) ? 0.0f : _14680) : 0u);
                        precise float _14711 = (-0.0f) - ((_14641 || _14543) ? 0.0f : _14640);
                        precise float _14713 = (-0.0f) - ((_14641 || _14429) ? 0.0f : _14644);
                        precise float _14715 = (-0.0f) - ((_14641 || _14424) ? 0.0f : _14647);
                        precise float _14717 = _14690 * _14621;
                        bool _14719 = _14621 == 0.0f;
                        precise float _14722 = _14706 * _14621;
                        precise float _14726 = _14708 * _14621;
                        precise float _14730 = _14687 * _14650;
                        bool _14731 = _14687 == 0.0f;
                        _14068 = asuint((_14731 || (_14650 == 0.0f)) ? 0.0f : _14730);
                        precise float _14735 = (-0.0f) - mad(_14710, _14589, _14711);
                        precise float _14736 = (-0.0f) - (((_14690 == 0.0f) || _14719) ? 0.0f : _14717);
                        precise float _14738 = (-0.0f) - mad(_14710, _14587, _14713);
                        precise float _14739 = (-0.0f) - (((_14706 == 0.0f) || _14719) ? 0.0f : _14722);
                        precise float _14741 = (-0.0f) - mad(_14710, _14604, _14715);
                        precise float _14742 = (-0.0f) - (((_14708 == 0.0f) || _14719) ? 0.0f : _14726);
                        precise float _14744 = _14709 * _14658;
                        bool _14745 = _14709 == 0.0f;
                        _14058 = asuint((_14745 || (_14658 == 0.0f)) ? 0.0f : _14744);
                        precise float _14749 = _14709 * _14631;
                        _14056 = asuint((_14745 || (_14631 == 0.0f)) ? 0.0f : _14749);
                        precise float _14753 = _14709 * _14662;
                        _14066 = asuint((_14745 || (_14662 == 0.0f)) ? 0.0f : _14753);
                        precise float _14757 = _14687 * _14627;
                        _14070 = asuint((_14731 || (_14627 == 0.0f)) ? 0.0f : _14757);
                        precise float _14761 = _14687 * _14663;
                        _14054 = asuint((_14731 || (_14663 == 0.0f)) ? 0.0f : _14761);
                        float _14765 = asfloat((_14043 == 0u) ? _13661 : 1065353216u);
                        _14050 = asuint(mad(mad(_14735, _14651, _14736), _14765, asfloat(_14049)));
                        _14048 = asuint(mad(mad(_14738, _14651, _14739), _14765, asfloat(_14047)));
                        _14046 = asuint(mad(mad(_14741, _14651, _14742), _14765, asfloat(_14045)));
                        if (_14044 == _13927)
                        {
                            _20477 = false;
                            _20096 = true;
                            break;
                        }
                        else
                        {
                            uint _14042 = _14041 + 1u;
                            if (_14042 < 1048576u)
                            {
                                _14041 = _14042;
                                _14043 = _14044;
                                _14045 = _14046;
                                _14047 = _14048;
                                _14049 = _14050;
                                _14051 = _14052;
                                _14053 = _14054;
                                _14055 = _14056;
                                _14057 = _14058;
                                _14059 = _14060;
                                _14061 = _14062;
                                _14063 = _14064;
                                _14065 = _14066;
                                _14067 = _14068;
                                _14069 = _14070;
                                _14071 = _14072;
                                continue;
                            }
                            else
                            {
                                _20477 = true;
                                _20096 = false;
                                break;
                            }
                        }
                    }
                    uint _20224;
                    uint _20225;
                    uint _20226;
                    uint _20227;
                    uint _20228;
                    uint _20229;
                    uint _20230;
                    uint _20231;
                    uint _20232;
                    uint _20233;
                    uint _20234;
                    uint _20235;
                    uint _20236;
                    uint _20237;
                    uint _20238;
                    uint _20239;
                    uint _20240;
                    uint _20241;
                    uint _20242;
                    uint _20243;
                    uint _20244;
                    uint _20245;
                    uint _20246;
                    uint _20247;
                    uint _20248;
                    bool _20486;
                    if (_20096)
                    {
                        _20224 = _14046;
                        _20225 = _14048;
                        _20226 = _14050;
                        _20227 = 260u;
                        _20228 = 261u;
                        _20229 = 262u;
                        _20230 = 263u;
                        _20231 = 268u;
                        _20232 = 269u;
                        _20233 = 270u;
                        _20234 = 271u;
                        _20235 = asuint(_14022);
                        _20236 = _14029;
                        _20237 = _14034;
                        _20238 = _14039;
                        _20239 = _14054;
                        _20240 = _14056;
                        _20241 = _14058;
                        _20242 = _14060;
                        _20243 = _14062;
                        _20244 = _14064;
                        _20245 = _14066;
                        _20246 = _14068;
                        _20247 = _14070;
                        _20248 = _14072;
                        _20486 = true;
                    }
                    else
                    {
                        _20224 = _2874;
                        _20225 = _2874;
                        _20226 = _2874;
                        _20227 = _2874;
                        _20228 = _2874;
                        _20229 = _2874;
                        _20230 = _2874;
                        _20231 = _2874;
                        _20232 = _2874;
                        _20233 = _2874;
                        _20234 = _2874;
                        _20235 = _2874;
                        _20236 = _2874;
                        _20237 = _2874;
                        _20238 = _2874;
                        _20239 = _2874;
                        _20240 = _2874;
                        _20241 = _2874;
                        _20242 = _2874;
                        _20243 = _2874;
                        _20244 = _2874;
                        _20245 = _2874;
                        _20246 = _2874;
                        _20247 = _2874;
                        _20248 = _2874;
                        _20486 = false;
                    }
                    _14774 = _20224;
                    _14775 = _20225;
                    _14776 = _20226;
                    _14777 = _20227;
                    _14778 = _20228;
                    _14779 = _20229;
                    _14780 = _20230;
                    _14781 = _20231;
                    _14782 = _20232;
                    _14783 = _20233;
                    _14784 = _20234;
                    _14785 = _20235;
                    _14786 = _20236;
                    _14787 = _20237;
                    _14788 = _20238;
                    _14789 = _20239;
                    _14790 = _20240;
                    _14791 = _20241;
                    _14792 = _20242;
                    _14793 = _20243;
                    _14794 = _20244;
                    _14795 = _20245;
                    _14796 = _20246;
                    _14797 = _20247;
                    _14798 = _20248;
                    _20478 = _20477;
                    _20094 = _20486;
                }
                uint _20167;
                uint _20168;
                uint _20169;
                bool _20485;
                if (_20094)
                {
                    float _14800 = asfloat(_14785);
                    precise float _14803 = (-0.0f) - spvUnpackHalf2x16(_13760).x;
                    float _14804 = mad(_14800, 1.0f, _14803);
                    uint _14809 = (12616645u * (((_14798 + _2754) << 8u) >> 8u)) + 1013904223u;
                    uint _14813 = (12616645u * ((_14809 << 8u) >> 8u)) + 1013904223u;
                    uint _14817 = (12616645u * ((_14813 << 8u) >> 8u)) + _14809;
                    uint _14821 = (12616645u * ((_14817 << 8u) >> 8u)) + _14813;
                    uint _14825 = (_14821 >> 12u) ^ _14821;
                    uint _14829 = (12616645u * ((_14825 << 8u) >> 8u)) + ((_14817 >> 12u) ^ _14817);
                    uint _14834 = (12616645u * ((_14829 << 8u) >> 8u)) + _14825;
                    uint _14835 = (_14829 >> 12u) ^ _14829;
                    float2 _14838 = spvUnpackHalf2x16((_13721 >> 16u) & 65535u);
                    float _14839 = _14838.x;
                    uint _14840 = asuint(_14839);
                    uint _14844 = (12616645u * ((_14835 << 8u) >> 8u)) + 1013904223u;
                    uint _14848 = (12616645u * ((_14844 << 8u) >> 8u)) + 1013904223u;
                    uint _14852 = (12616645u * ((_14848 << 8u) >> 8u)) + _14844;
                    uint _14856 = (12616645u * ((_14852 << 8u) >> 8u)) + _14848;
                    uint _14860 = (_14856 >> 12u) ^ _14856;
                    uint _14869 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 1760u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                    bool _14871 = (_14869 >> 31u) != 0u;
                    uint _14874 = min((_14871 ? 606783u : _14869), 999999u);
                    uint _14884 = _14871 ? (_14869 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_14869, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                    uint _14885 = 1548u + _14884;
                    float _14892 = asfloat(heap_ByteAddressBuffer(_14874).Load<uint>((min(((_14885 < _14884) ? 1548u : _14885), 2147483584u) >> 2u) * 4 + 0));
                    uint _14896 = (12616645u * ((_14860 << 8u) >> 8u)) + ((_14852 >> 12u) ^ _14852);
                    uint _14900 = (12616645u * ((_14896 << 8u) >> 8u)) + _14860;
                    float _14911 = mad(1.1920928955078125e-07f, float((16777215u & _14896) ^ (_14896 >> 12u)), -1.0f);
                    uint _14912 = asuint(_14911);
                    float _14914 = mad(1.1920928955078125e-07f, float((16777215u & _14900) ^ (_14900 >> 12u)), -1.0f);
                    float _14922 = mad(spvUnpackHalf2x16(_13770).x, 0.00999999977648258209228515625f, 0.0f);
                    precise float _14924 = _14914 * _14914;
                    precise float _14925 = 1.0f / mad(spvUnpackHalf2x16(_13760 >> 16u).x, 1.0f, _14803);
                    float _14929 = mad(spvUnpackHalf2x16(_13770 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                    precise float _14930 = _14892 * 0.15915493667125701904296875f;
                    float _14932 = _14930;
                    float _14934 = rsqrt(mad(_14911, _14911, _14924));
                    precise float _14936 = _14914 * _14934;
                    bool _14938 = _14934 == 0.0f;
                    float _14940 = ((_14914 == 0.0f) || _14938) ? 0.0f : _14936;
                    precise float _14941 = _14911 * _14934;
                    float _14944 = ((_14911 == 0.0f) || _14938) ? 0.0f : _14941;
                    precise float _14945 = _14804 * _14925;
                    float _14950 = clamp(((_14804 == 0.0f) || (_14925 == 0.0f)) ? 0.0f : _14945, 0.0f, 1.0f);
                    uint _14951 = 0u;
                    uint _14953 = _14912;
                    uint _14952;
                    uint _14954;
                    uint64_t _14966;
                    uint64_t _14975;
                    uint _14987;
                    uint _14990;
                    bool _15000;
                    for (;;)
                    {
                        uint _14955 = WaveReadLaneFirst(_14777);
                        uint _14956 = WaveReadLaneFirst(_14778);
                        uint _14957 = WaveReadLaneFirst(_14779);
                        uint _14958 = WaveReadLaneFirst(_14780);
                        _14966 = uint64_t(_14777) | (uint64_t(_14778) << 32ull);
                        bool _14967 = (uint64_t(_14955) | (uint64_t(_14956) << 32ull)) == _14966;
                        _14975 = uint64_t(_14779) | (uint64_t(_14780) << 32ull);
                        bool _14976 = (uint64_t(_14957) | (uint64_t(_14958) << 32ull)) == _14975;
                        _14987 = min(asuint(asfloat(table_lists.Load<uint>((min((((_144 + 352u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                        _14990 = min(65u, 2047u);
                        _14954 = (_14976 && _14967) ? asuint(heap_Texture1D_float4(_14987).SampleLevel(heap_sampler(_14990), _14950, 0.0f).x) : _14953;
                        _14952 = _14951 + 1u;
                        _15000 = (_14976 ? (!_14967) : true) && (_14952 < 1048576u);
                        if (_15000)
                        {
                            _14951 = _14952;
                            _14953 = _14954;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    precise float _15001 = float(16777215u & _14835) + _13892;
                    precise float _15002 = float((16777215u & _14834) ^ (_14834 >> 12u)) + _13888;
                    uint _15003 = asuint(_15002);
                    float _15007 = asfloat(_11165);
                    float _15008 = mad(spvUnpackHalf2x16(_13750 >> 16u).x, _15007, 0.0f);
                    precise float _15009 = _14922 * _14932;
                    bool _15011 = _14932 == 0.0f;
                    float _15013 = _15009;
                    precise float _15014 = _14929 * _14932;
                    float _15017 = _15014;
                    uint _15018 = asuint(_15017);
                    precise float _15019 = 5.9604644775390625e-08f * _15001;
                    float _15021 = _15019;
                    precise float _15022 = 5.9604644775390625e-08f * _15002;
                    float _15024 = _15022;
                    float _15025 = asfloat(_14954);
                    precise float _15026 = _15008 * _15025;
                    float _15030 = ((_15008 == 0.0f) || (_15025 == 0.0f)) ? 0.0f : _15026;
                    float _15031 = mad(_15013, _14944, _15021);
                    uint _15032 = asuint(_15031);
                    float _15033 = mad(_15013, _14940, _15024);
                    uint _15034 = asuint(_15033);
                    float _15035 = mad(_15017, _14944, _15021);
                    float _15036 = mad(_15017, _14940, _15024);
                    uint _15037 = 0u;
                    uint _15039 = _15018;
                    uint _15041 = _15003;
                    uint _15038;
                    uint _15040;
                    uint _15042;
                    uint64_t _15054;
                    uint64_t _15063;
                    uint _15075;
                    uint _15078;
                    bool _15091;
                    for (;;)
                    {
                        uint _15043 = WaveReadLaneFirst(_14781);
                        uint _15044 = WaveReadLaneFirst(_14782);
                        uint _15045 = WaveReadLaneFirst(_14783);
                        uint _15046 = WaveReadLaneFirst(_14784);
                        _15054 = uint64_t(_14781) | (uint64_t(_14782) << 32ull);
                        bool _15055 = (uint64_t(_15043) | (uint64_t(_15044) << 32ull)) == _15054;
                        _15063 = uint64_t(_14783) | (uint64_t(_14784) << 32ull);
                        bool _15064 = (uint64_t(_15045) | (uint64_t(_15046) << 32ull)) == _15063;
                        bool _15065 = _15064 && _15055;
                        _15075 = min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3840u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                        _15078 = min(67u, 2047u);
                        float4 _15082 = heap_Texture2D_float4(_15075).SampleLevel(heap_sampler(_15078), float2(_15031, _15033), 0.0f);
                        _15040 = _15065 ? asuint(_15082.x) : _15039;
                        _15042 = _15065 ? asuint(_15082.y) : _15041;
                        _15038 = _15037 + 1u;
                        _15091 = (_15064 ? (!_15055) : true) && (_15038 < 1048576u);
                        if (_15091)
                        {
                            _15037 = _15038;
                            _15039 = _15040;
                            _15041 = _15042;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    float _15092 = asfloat(_15040);
                    float _15094 = asfloat(_15042);
                    uint _15096 = 0u;
                    uint _15098 = _15032;
                    uint _15100 = _15034;
                    uint _15097;
                    uint _15099;
                    uint _15101;
                    bool _15127;
                    for (;;)
                    {
                        uint _15102 = WaveReadLaneFirst(_14781);
                        uint _15103 = WaveReadLaneFirst(_14782);
                        uint _15104 = WaveReadLaneFirst(_14783);
                        uint _15105 = WaveReadLaneFirst(_14784);
                        bool _15110 = (uint64_t(_15102) | (uint64_t(_15103) << 32ull)) == _15054;
                        bool _15115 = (uint64_t(_15104) | (uint64_t(_15105) << 32ull)) == _15063;
                        bool _15116 = _15115 && _15110;
                        float4 _15118 = heap_Texture2D_float4(_15075).SampleLevel(heap_sampler(_15078), float2(_15035, _15036), 0.0f);
                        _15099 = _15116 ? asuint(_15118.x) : _15098;
                        _15101 = _15116 ? asuint(_15118.y) : _15100;
                        _15097 = _15096 + 1u;
                        _15127 = (_15115 ? (!_15110) : true) && (_15097 < 1048576u);
                        if (_15127)
                        {
                            _15096 = _15097;
                            _15098 = _15099;
                            _15100 = _15101;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    precise float _15129 = asfloat(_15099) - _15092;
                    precise float _15130 = _15129 * 2.0f;
                    precise float _15132 = asfloat(_15101) - _15094;
                    precise float _15133 = _15132 * 2.0f;
                    float _15134 = asfloat(_14792);
                    precise float _15135 = _15134 * _13806;
                    bool _15136 = _15134 == 0.0f;
                    bool _15137 = _13806 == 0.0f;
                    bool _15140 = 9.9999997473787516355514526367188e-05f < _14800;
                    float _15142 = mad(_15130, _15030, mad(_15092, 2.0f, -1.0f));
                    float _15143 = asfloat(_14794);
                    precise float _15144 = _15143 * _13806;
                    bool _15145 = _15143 == 0.0f;
                    float _15148 = mad(_15133, _15030, mad(_15094, 2.0f, -1.0f));
                    float _15149 = asfloat(_14793);
                    precise float _15150 = _15149 * _13806;
                    bool _15151 = _15149 == 0.0f;
                    float _15154 = asfloat(_14795);
                    uint _15156 = 28u & (_13721 >> 6u);
                    float _15157 = asfloat(_14791);
                    precise float _15159 = _15030 * _13789;
                    float _15163 = ((_15030 == 0.0f) || (_13789 == 0.0f)) ? 0.0f : _15159;
                    float _15164 = asfloat(_14790);
                    float _15166 = asfloat(_14789);
                    float _15167 = mad(_13808, _15166, mad(_13807, _15154, (_15136 || _15137) ? 0.0f : _15135));
                    float _15168 = asfloat(_14796);
                    float _15169 = mad(_13808, _15168, mad(_13807, _15157, (_15145 || _15137) ? 0.0f : _15144));
                    float _15171 = asfloat(_14797);
                    float _15172 = mad(_13808, _15171, mad(_13807, _15164, (_15151 || _15137) ? 0.0f : _15150));
                    precise float _15173 = _15143 * _13738;
                    bool _15174 = _13738 == 0.0f;
                    precise float _15178 = _15149 * _13738;
                    float _15181 = mad(_13740, _15168, mad(_13739, _15157, (_15145 || _15174) ? 0.0f : _15173));
                    precise float _15183 = _15134 * _13738;
                    float _15186 = mad(_13740, _15171, mad(_13739, _15164, (_15151 || _15174) ? 0.0f : _15178));
                    precise float _15189 = _15186 * _15167;
                    bool _15190 = _15186 == 0.0f;
                    bool _15191 = _15167 == 0.0f;
                    float _15194 = mad(_13740, _15166, mad(_13739, _15154, (_15136 || _15174) ? 0.0f : _15183));
                    precise float _15196 = (-0.0f) - ((_15190 || _15191) ? 0.0f : _15189);
                    float _15197 = mad(_15194, _15172, _15196);
                    precise float _15198 = _15194 * _15169;
                    bool _15199 = _15194 == 0.0f;
                    bool _15200 = _15169 == 0.0f;
                    precise float _15203 = (-0.0f) - ((_15199 || _15200) ? 0.0f : _15198);
                    float _15204 = mad(_15181, _15167, _15203);
                    precise float _15205 = _15181 * _15172;
                    bool _15206 = _15181 == 0.0f;
                    bool _15207 = _15172 == 0.0f;
                    precise float _15210 = (-0.0f) - ((_15206 || _15207) ? 0.0f : _15205);
                    float _15211 = mad(_15186, _15169, _15210);
                    float2 _15215 = spvUnpackHalf2x16(_13780);
                    float _15216 = _15215.x;
                    precise float _15217 = (-0.0f) - _15216;
                    float _15219 = mad(_15030, mad(spvUnpackHalf2x16(_13780 >> 16u).x, 1.0f, _15217), _15216);
                    precise float _15221 = _15142 * _15219;
                    bool _15223 = _15219 == 0.0f;
                    precise float _15226 = _15148 * _15219;
                    float _15230 = asfloat(_15140 ? _14787 : 0u);
                    precise float _15231 = _15172 * _15230;
                    bool _15232 = _15230 == 0.0f;
                    precise float _15235 = _15186 * _15230;
                    float _15238 = asfloat(_15140 ? _14788 : 0u);
                    float _15241 = asfloat(_15140 ? _14786 : 0u);
                    float _15244 = mad(mad(_15167, _15241, mad(_15169, _15238, (_15207 || _15232) ? 0.0f : _15231)), _15163, ((_15142 == 0.0f) || _15223) ? 0.0f : _15221);
                    float _15245 = mad(mad(_15194, _15241, mad(_15181, _15238, (_15190 || _15232) ? 0.0f : _15235)), _15163, ((_15148 == 0.0f) || _15223) ? 0.0f : _15226);
                    uint _15249 = ((_15156 + 32260u) - 32260u) >> 2u;
                    uint _15256 = ((_15156 + 32292u) - 32260u) >> 2u;
                    uint _15262 = ((_15156 + 32324u) - 32260u) >> 2u;
                    uint _15268 = ((_15156 + 32356u) - 32260u) >> 2u;
                    precise float _15273 = _13943 * _13943;
                    precise float _15274 = _15273 * _15273;
                    float _15275 = asfloat(_102[(_15249 > 78u) ? 78u : _15249]);
                    precise float _15276 = _15273 * _15275;
                    float _15282 = mad(asfloat(_102[(_15256 > 78u) ? 78u : _15256]), _15274, _15276);
                    float _15285 = mad(_15273, asfloat(_102[(_15268 > 78u) ? 78u : _15268]), asfloat(_102[(_15262 > 78u) ? 78u : _15262]));
                    precise float _15293 = _15282 * _15244;
                    bool _15294 = _15282 == 0.0f;
                    bool _15295 = _15244 == 0.0f;
                    float _15297 = (_15294 || _15295) ? 0.0f : _15293;
                    precise float _15298 = _15282 * _15245;
                    bool _15299 = _15245 == 0.0f;
                    float _15301 = (_15294 || _15299) ? 0.0f : _15298;
                    precise float _15302 = _15285 * _13943;
                    float _15306 = _15302;
                    precise float _15307 = 1.0f / ((((953267991u | _14840) & 2147483647u) == 0u) ? asfloat(953267991u & _14840) : max(9.9999997473787516355514526367188e-05f, _14839));
                    precise float _15308 = _15306 * _15307;
                    float _15312 = ((_15306 == 0.0f) || (_15307 == 0.0f)) ? 0.0f : _15308;
                    precise float _15313 = _15312 * _15244;
                    bool _15314 = _15312 == 0.0f;
                    float _15316 = (_15314 || _15295) ? 0.0f : _15313;
                    precise float _15317 = _15312 * _15245;
                    float _15319 = (_15314 || _15299) ? 0.0f : _15317;
                    float _15320 = mad(_15316, _15316, 1.0f);
                    float _15321 = mad(_15319, _15319, 1.0f);
                    precise float _15322 = 1.0f / _15316;
                    precise float _15327 = 1.0f / _15319;
                    float _15328 = rsqrt(_15320);
                    precise float _15329 = _15297 * _15322;
                    bool _15330 = _15297 == 0.0f;
                    float _15333 = (_15330 || (_15322 == 0.0f)) ? 0.0f : _15329;
                    precise float _15335 = _15301 * _15327;
                    bool _15336 = _15301 == 0.0f;
                    float _15339 = (_15336 || (_15327 == 0.0f)) ? 0.0f : _15335;
                    float _15340 = rsqrt(_15321);
                    precise float _15342 = (-1.0f) + sqrt(_15320);
                    precise float _15343 = _15333 * _15342;
                    precise float _15349 = _15301 * _15186;
                    precise float _15352 = (-1.0f) + sqrt(_15321);
                    precise float _15354 = _15297 * _15169;
                    precise float _15357 = _15339 * _15352;
                    float _15363 = asfloat((0.001000000047497451305389404296875f < abs(_15316)) ? asuint(((_15333 == 0.0f) || (_15342 == 0.0f)) ? 0.0f : _15343) : 0u);
                    precise float _15364 = (-0.0f) - ((_15330 || _15200) ? 0.0f : _15354);
                    float _15365 = mad(_15363, _15197, _15364);
                    precise float _15367 = _15297 * _15172;
                    precise float _15370 = _15297 * _15167;
                    float _15373 = asfloat((0.001000000047497451305389404296875f < abs(_15319)) ? asuint(((_15339 == 0.0f) || (_15352 == 0.0f)) ? 0.0f : _15357) : 0u);
                    precise float _15374 = (-0.0f) - ((_15336 || _15190) ? 0.0f : _15349);
                    precise float _15376 = (-0.0f) - ((_15330 || _15207) ? 0.0f : _15367);
                    float _15377 = mad(_15363, _15204, _15376);
                    precise float _15378 = (-0.0f) - ((_15330 || _15191) ? 0.0f : _15370);
                    float _15379 = mad(_15363, _15211, _15378);
                    precise float _15380 = _15365 * _15328;
                    bool _15382 = _15328 == 0.0f;
                    precise float _15385 = _15377 * _15328;
                    precise float _15389 = _15301 * _15181;
                    precise float _15392 = _15301 * _15194;
                    precise float _15395 = _15379 * _15328;
                    precise float _15399 = (-0.0f) - ((_15336 || _15206) ? 0.0f : _15389);
                    precise float _15401 = (-0.0f) - ((_15336 || _15199) ? 0.0f : _15392);
                    precise float _15403 = (-0.0f) - mad(_15373, _15204, _15374);
                    precise float _15404 = (-0.0f) - (((_15377 == 0.0f) || _15382) ? 0.0f : _15385);
                    precise float _15406 = (-0.0f) - mad(_15373, _15197, _15399);
                    precise float _15407 = (-0.0f) - (((_15365 == 0.0f) || _15382) ? 0.0f : _15380);
                    precise float _15409 = (-0.0f) - mad(_15373, _15211, _15401);
                    precise float _15410 = (-0.0f) - (((_15379 == 0.0f) || _15382) ? 0.0f : _15395);
                    float _15412 = asfloat(_13928 ? _13661 : 1065353216u);
                    float _15414 = mad(mad(_15403, _15340, _15404), _15412, asfloat(_14775));
                    float _15417 = mad(mad(_15406, _15340, _15407), _15412, asfloat(_14776));
                    float _15420 = mad(mad(_15409, _15340, _15410), _15412, asfloat(_14774));
                    uint _18450;
                    uint _18451;
                    uint _18452;
                    uint _18453;
                    if (1.0f > _15007)
                    {
                        precise float _15424 = mad(_11284, _1564, _1766) - _10984;
                        precise float _15426 = mad(_11284, _1565, _1767) - _10985;
                        precise float _15428 = mad(_11284, _1566, _1762) - _10986;
                        uint _15429 = 92u + _11237;
                        float _15436 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15429 < _11237) ? 92u : _15429), 2147483584u) >> 2u) * 4 + 0));
                        uint _15437 = 140u + _11237;
                        uint _15445 = asuint(asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15437 < _11237) ? 140u : _15437), 2147483584u) >> 2u) * 4 + 0)));
                        precise float _15446 = _15436 * _2880;
                        float _15449 = _15446;
                        bool _15452 = (1u & (_15445 >> 2u)) == 1u;
                        uint _15869;
                        uint _15870;
                        uint _15871;
                        uint _15872;
                        uint _15873;
                        if (_11286)
                        {
                            _15869 = 0u;
                            _15870 = 0u;
                            _15871 = 0u;
                            _15872 = 0u;
                            _15873 = 0u;
                        }
                        else
                        {
                            uint _15851;
                            uint _15852;
                            uint _15853;
                            uint _15854;
                            uint _15855;
                            bool _20098;
                            uint _20187;
                            uint _20192;
                            uint _20197;
                            uint _20202;
                            uint _20207;
                            if (_15452)
                            {
                                uint _15696 = 488u + _11237;
                                uint _15704 = 492u + _11237;
                                uint _15712 = 496u + _11237;
                                uint _15720 = 524u + _11237;
                                float _15727 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15720 < _11237) ? 524u : _15720), 2147483584u) >> 2u) * 4 + 0));
                                uint _15728 = 528u + _11237;
                                float _15735 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15728 < _11237) ? 528u : _15728), 2147483584u) >> 2u) * 4 + 0));
                                uint _15736 = 532u + _11237;
                                float _15743 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15736 < _11237) ? 532u : _15736), 2147483584u) >> 2u) * 4 + 0));
                                uint _15744 = 540u + _11237;
                                float _15751 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15744 < _11237) ? 540u : _15744), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15752 = _15424 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15696 < _11237) ? 488u : _15696), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15753 = _15426 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15704 < _11237) ? 492u : _15704), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15754 = _15428 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15712 < _11237) ? 496u : _15712), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15755 = _15727 * _15752;
                                float _15759 = _15755;
                                precise float _15760 = _15735 * _15753;
                                float _15764 = _15760;
                                precise float _15765 = _15743 * _15754;
                                float _15769 = _15765;
                                precise float _15770 = _15751 * _15759;
                                bool _15771 = _15751 == 0.0f;
                                precise float _15775 = _15751 * _15764;
                                float _15779 = mad(_15764, _15751, -0.5f);
                                float _15781 = mad(_15759, _15751, -0.5f);
                                precise float _15783 = _15751 * _15769;
                                float _15787 = mad(_15769, _15751, -0.5f);
                                uint _15793 = 2147483647u & asuint(_15781);
                                uint _15796 = 2147483647u & asuint(_15779);
                                uint _15797 = 2147483647u & asuint(_15787);
                                uint _20186;
                                uint _20191;
                                uint _20196;
                                uint _20201;
                                uint _20206;
                                uint _20211;
                                uint _20214;
                                uint _20217;
                                uint _20220;
                                uint _20223;
                                bool _20489;
                                if ((abs(_15787) <= 0.5f) ? ((abs(_15781) <= 0.5f) ? (!(abs(_15779) <= 0.5f)) : true) : true)
                                {
                                    _20186 = 0u;
                                    _20191 = 0u;
                                    _20196 = 0u;
                                    _20201 = 0u;
                                    _20206 = 0u;
                                    _20211 = _2874;
                                    _20214 = _2874;
                                    _20217 = _2874;
                                    _20220 = _2874;
                                    _20223 = _2874;
                                    _20489 = false;
                                }
                                else
                                {
                                    float _15810 = (((_15793 | _15796) & 2147483647u) == 0u) ? asfloat(_15793 & _15796) : max(asfloat(_15793), asfloat(_15796));
                                    uint _15812 = asuint(_15810);
                                    precise float _15819 = (-0.5f) + ((((_15812 | _15797) & 2147483647u) == 0u) ? asfloat(_15812 & _15797) : max(_15810, asfloat(_15797)));
                                    precise float _15820 = (-10.0f) * _15819;
                                    float4 _15841 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5888u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_15770, _15775, _15783), 0.0f);
                                    _20186 = _2874;
                                    _20191 = _2874;
                                    _20196 = _2874;
                                    _20201 = _2874;
                                    _20206 = _2874;
                                    _20211 = asuint(_15841.x);
                                    _20214 = asuint(_15841.y);
                                    _20217 = asuint(_15841.z);
                                    _20220 = asuint(_15841.w);
                                    _20223 = asuint(clamp(_15820, 0.0f, 1.0f));
                                    _20489 = true;
                                }
                                _20187 = _20186;
                                _20192 = _20191;
                                _20197 = _20196;
                                _20202 = _20201;
                                _20207 = _20206;
                                _15851 = _20211;
                                _15852 = _20214;
                                _15853 = _20217;
                                _15854 = _20220;
                                _15855 = _20223;
                                _20098 = _20489;
                            }
                            else
                            {
                                uint _15457 = 296u + _11237;
                                uint _15465 = 300u + _11237;
                                uint _15473 = 304u + _11237;
                                uint _15481 = 332u + _11237;
                                float _15488 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15481 < _11237) ? 332u : _15481), 2147483584u) >> 2u) * 4 + 0));
                                uint _15489 = 336u + _11237;
                                float _15496 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15489 < _11237) ? 336u : _15489), 2147483584u) >> 2u) * 4 + 0));
                                uint _15497 = 340u + _11237;
                                float _15504 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15497 < _11237) ? 340u : _15497), 2147483584u) >> 2u) * 4 + 0));
                                uint _15505 = 348u + _11237;
                                float _15512 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15505 < _11237) ? 348u : _15505), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15513 = _15424 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15457 < _11237) ? 296u : _15457), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15514 = _15426 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15465 < _11237) ? 300u : _15465), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15515 = _15428 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15473 < _11237) ? 304u : _15473), 2147483584u) >> 2u) * 4 + 0));
                                precise float _15516 = _15488 * _15513;
                                float _15520 = _15516;
                                precise float _15521 = _15496 * _15514;
                                float _15525 = _15521;
                                precise float _15526 = _15504 * _15515;
                                float _15530 = _15526;
                                float _15531 = mad(_15520, _15512, -0.5f);
                                float _15533 = mad(_15525, _15512, -0.5f);
                                float _15535 = mad(_15530, _15512, -0.5f);
                                precise float _15537 = _15512 * _15530;
                                bool _15538 = _15512 == 0.0f;
                                float _15541 = _15537;
                                precise float _15548 = _15512 * _15525;
                                float _15551 = _15548;
                                precise float _15552 = _15512 * _15520;
                                float _15555 = _15552;
                                uint _15556 = 2147483647u & asuint(_15535);
                                uint _15557 = 2147483647u & asuint(_15533);
                                uint _15558 = 2147483647u & asuint(_15531);
                                uint _20185;
                                uint _20190;
                                uint _20195;
                                uint _20200;
                                uint _20205;
                                uint _20210;
                                uint _20213;
                                uint _20216;
                                uint _20219;
                                uint _20222;
                                bool _20488;
                                if ((abs(_15535) <= 0.5f) ? ((abs(_15533) <= 0.5f) ? (!(abs(_15531) <= 0.5f)) : true) : true)
                                {
                                    _20185 = 0u;
                                    _20190 = 0u;
                                    _20195 = 0u;
                                    _20200 = 0u;
                                    _20205 = 0u;
                                    _20210 = _2874;
                                    _20213 = _2874;
                                    _20216 = _2874;
                                    _20219 = _2874;
                                    _20222 = _2874;
                                    _20488 = false;
                                }
                                else
                                {
                                    float _15571 = (((_15558 | _15557) & 2147483647u) == 0u) ? asfloat(_15558 & _15557) : max(asfloat(_15558), asfloat(_15557));
                                    uint _15573 = asuint(_15571);
                                    precise float _15580 = (-0.5f) + ((((_15573 | _15556) & 2147483647u) == 0u) ? asfloat(_15573 & _15556) : max(_15571, asfloat(_15556)));
                                    precise float _15581 = (-5.0f) * _15580;
                                    uint _15585 = asuint(clamp(_15581, 0.0f, 1.0f));
                                    uint _20184;
                                    uint _20189;
                                    uint _20194;
                                    uint _20199;
                                    uint _20204;
                                    uint _20209;
                                    uint _20212;
                                    uint _20215;
                                    uint _20218;
                                    uint _20221;
                                    bool _20487;
                                    if (((1u & (_15445 >> 1u)) == 1u) ? (!(0.0f < _15449)) : true)
                                    {
                                        float4 _15688 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_15555, _15551, _15541), 0.0f);
                                        _20184 = asuint(_15688.x);
                                        _20189 = asuint(_15688.y);
                                        _20194 = asuint(_15688.z);
                                        _20199 = 0u;
                                        _20204 = _15585;
                                        _20209 = _2874;
                                        _20212 = _2874;
                                        _20215 = _2874;
                                        _20218 = _2874;
                                        _20221 = _2874;
                                        _20487 = false;
                                    }
                                    else
                                    {
                                        uint _15600 = min(64u, 2047u);
                                        float4 _15604 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_15600), float3(_15555, _15551, _15541), 0.0f);
                                        float _15606 = _15604.x;
                                        float _15608 = _15604.y;
                                        float _15610 = _15604.z;
                                        uint _15628 = 96u + _11237;
                                        uint _15636 = 372u + _11237;
                                        precise float _15644 = 2.0f - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15628 < _11237) ? 96u : _15628), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _15645 = 1.0f / asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15636 < _11237) ? 372u : _15636), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _15646 = _15608 * _15608;
                                        precise float _15650 = 1.0f - heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 3456u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_15600), float3(_15555, _15551, _15541), 0.0f).x;
                                        precise float _15651 = (-0.0f) - sqrt(mad(_15610, _15610, mad(_15606, _15606, _15646)));
                                        float _15652 = mad(_15651, _15645, _15644);
                                        float _15654 = log2(_15650);
                                        float _15655 = min(_15652, 0.001000000047497451305389404296875f);
                                        precise float _15663 = 1.0f / (((asuint(_15652) & 2147483647u) > 2139095040u) ? min(_15655, 1.0f) : max(_15655, min(max(_15652, 0.001000000047497451305389404296875f), 1.0f)));
                                        precise float _15664 = _15654 * _15663;
                                        precise float _15670 = 1.0f - exp2(((_15654 == 0.0f) || (_15663 == 0.0f)) ? 0.0f : _15664);
                                        _20184 = _2874;
                                        _20189 = _2874;
                                        _20194 = _2874;
                                        _20199 = _2874;
                                        _20204 = _2874;
                                        _20209 = asuint(_15606);
                                        _20212 = asuint(_15608);
                                        _20215 = asuint(_15610);
                                        _20218 = asuint(_15670);
                                        _20221 = _15585;
                                        _20487 = true;
                                    }
                                    _20185 = _20184;
                                    _20190 = _20189;
                                    _20195 = _20194;
                                    _20200 = _20199;
                                    _20205 = _20204;
                                    _20210 = _20209;
                                    _20213 = _20212;
                                    _20216 = _20215;
                                    _20219 = _20218;
                                    _20222 = _20221;
                                    _20488 = _20487;
                                }
                                _20187 = _20185;
                                _20192 = _20190;
                                _20197 = _20195;
                                _20202 = _20200;
                                _20207 = _20205;
                                _15851 = _20210;
                                _15852 = _20213;
                                _15853 = _20216;
                                _15854 = _20219;
                                _15855 = _20222;
                                _20098 = _20488;
                            }
                            uint _20188;
                            uint _20193;
                            uint _20198;
                            uint _20203;
                            uint _20208;
                            if (_20098)
                            {
                                float _15856 = asfloat(_15854);
                                precise float _15857 = _15856 * _15449;
                                _20188 = _15851;
                                _20193 = _15852;
                                _20198 = _15853;
                                _20203 = asuint(clamp(((_15856 == 0.0f) || (_15449 == 0.0f)) ? 0.0f : _15857, 0.0f, 1.0f));
                                _20208 = _15855;
                            }
                            else
                            {
                                _20188 = _20187;
                                _20193 = _20192;
                                _20198 = _20197;
                                _20203 = _20202;
                                _20208 = _20207;
                            }
                            _15869 = _20188;
                            _15870 = _20193;
                            _15871 = _20198;
                            _15872 = _20203;
                            _15873 = _20208;
                        }
                        float _15874 = asfloat(_15872);
                        uint _16024;
                        uint _16025;
                        uint _16026;
                        uint _16027;
                        if ((0.0f < _15874) ? false : _11729)
                        {
                            _16024 = _15869;
                            _16025 = _15870;
                            _16026 = _15871;
                            _16027 = _15873;
                        }
                        else
                        {
                            uint _15877 = 292u + _11237;
                            float _15884 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15877 < _11237) ? 292u : _15877), 2147483584u) >> 2u) * 4 + 0));
                            uint _15885 = 584u + _11237;
                            uint _15893 = 588u + _11237;
                            uint _15901 = 592u + _11237;
                            uint _15909 = 620u + _11237;
                            float _15916 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15909 < _11237) ? 620u : _15909), 2147483584u) >> 2u) * 4 + 0));
                            uint _15917 = 624u + _11237;
                            float _15924 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15917 < _11237) ? 624u : _15917), 2147483584u) >> 2u) * 4 + 0));
                            uint _15925 = 628u + _11237;
                            float _15932 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15925 < _11237) ? 628u : _15925), 2147483584u) >> 2u) * 4 + 0));
                            uint _15933 = 636u + _11237;
                            float _15940 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15933 < _11237) ? 636u : _15933), 2147483584u) >> 2u) * 4 + 0));
                            precise float _15941 = _15424 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15885 < _11237) ? 584u : _15885), 2147483584u) >> 2u) * 4 + 0));
                            precise float _15942 = _15428 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15901 < _11237) ? 592u : _15901), 2147483584u) >> 2u) * 4 + 0));
                            precise float _15943 = _15426 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_15893 < _11237) ? 588u : _15893), 2147483584u) >> 2u) * 4 + 0));
                            precise float _15944 = _15916 * _15941;
                            float _15948 = _15944;
                            precise float _15949 = _15932 * _15942;
                            float _15953 = _15949;
                            precise float _15954 = _15924 * _15943;
                            float _15958 = _15954;
                            precise float _15959 = _15940 * _15948;
                            bool _15960 = _15940 == 0.0f;
                            precise float _15964 = _15940 * _15953;
                            precise float _15968 = _15940 * _15958;
                            float4 _15988 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5312u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_15959, _15968, _15964), 0.0f);
                            float _15990 = _15988.x;
                            float _15991 = _15988.y;
                            float _15992 = _15988.z;
                            precise float _15993 = _15884 * _15992;
                            bool _15994 = _15884 == 0.0f;
                            float _15997 = _15993;
                            precise float _15999 = _15884 * _15991;
                            float _16002 = _15999;
                            precise float _16004 = _15884 * _15990;
                            float _16007 = _16004;
                            uint _20180;
                            uint _20181;
                            uint _20182;
                            if (_11286)
                            {
                                _20180 = asuint(_16007);
                                _20181 = asuint(_16002);
                                _20182 = asuint(_15997);
                            }
                            else
                            {
                                float _16009 = asfloat(_15871);
                                precise float _16010 = _15997 - _16009;
                                float _16011 = asfloat(_15870);
                                precise float _16012 = _16002 - _16011;
                                float _16013 = asfloat(_15869);
                                precise float _16014 = _16007 - _16013;
                                _20180 = asuint(mad(_16014, _15874, _16013));
                                _20181 = asuint(mad(_16012, _15874, _16011));
                                _20182 = asuint(mad(_16010, _15874, _16009));
                            }
                            _16024 = _20180;
                            _16025 = _20181;
                            _16026 = _20182;
                            _16027 = 1065353216u;
                        }
                        float _16028 = asfloat(_16027);
                        uint _16283;
                        uint _16284;
                        uint _16285;
                        uint _16286;
                        if ((1.0f > _16028) ? _11893 : true)
                        {
                            _16283 = _16024;
                            _16284 = _16025;
                            _16285 = _16026;
                            _16286 = _16027;
                        }
                        else
                        {
                            uint _16031 = 392u + _11237;
                            uint _16039 = 396u + _11237;
                            uint _16047 = 400u + _11237;
                            uint _16055 = 444u + _11237;
                            float _16062 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16055 < _11237) ? 444u : _16055), 2147483584u) >> 2u) * 4 + 0));
                            uint _16063 = 428u + _11237;
                            float _16070 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16063 < _11237) ? 428u : _16063), 2147483584u) >> 2u) * 4 + 0));
                            uint _16071 = 432u + _11237;
                            float _16078 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16071 < _11237) ? 432u : _16071), 2147483584u) >> 2u) * 4 + 0));
                            uint _16079 = 436u + _11237;
                            float _16086 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16079 < _11237) ? 436u : _16079), 2147483584u) >> 2u) * 4 + 0));
                            precise float _16087 = _15424 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16031 < _11237) ? 392u : _16031), 2147483584u) >> 2u) * 4 + 0));
                            precise float _16088 = _15426 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16039 < _11237) ? 396u : _16039), 2147483584u) >> 2u) * 4 + 0));
                            precise float _16089 = _15428 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16047 < _11237) ? 400u : _16047), 2147483584u) >> 2u) * 4 + 0));
                            precise float _16090 = _16062 * _16087;
                            bool _16091 = _16062 == 0.0f;
                            float _16094 = _16090;
                            precise float _16095 = _16062 * _16088;
                            float _16098 = _16095;
                            precise float _16099 = _16062 * _16089;
                            float _16102 = _16099;
                            precise float _16103 = _16070 * _16094;
                            float _16108 = mad(_16094, _16070, -0.5f);
                            float _16110 = mad(_16098, _16078, -0.5f);
                            float _16112 = mad(_16102, _16086, -0.5f);
                            precise float _16114 = _16078 * _16098;
                            precise float _16119 = _16086 * _16102;
                            uint _16130 = 2147483647u & asuint(_16108);
                            uint _16131 = 2147483647u & asuint(_16110);
                            uint _16132 = 2147483647u & asuint(_16112);
                            uint _20176;
                            uint _20177;
                            uint _20178;
                            uint _20179;
                            if ((abs(_16112) <= 0.5f) ? ((abs(_16110) <= 0.5f) ? ((abs(_16108) <= 0.5f) ? _11893 : true) : true) : true)
                            {
                                _20176 = _16024;
                                _20177 = _16025;
                                _20178 = _16026;
                                _20179 = _16027;
                            }
                            else
                            {
                                float _16145 = (((_16130 | _16131) & 2147483647u) == 0u) ? asfloat(_16130 & _16131) : max(asfloat(_16130), asfloat(_16131));
                                uint _16147 = asuint(_16145);
                                precise float _16154 = (-0.5f) + ((((_16147 | _16132) & 2147483647u) == 0u) ? asfloat(_16147 & _16132) : max(_16145, asfloat(_16132)));
                                float4 _16171 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4960u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_16103, _16114, _16119), 0.0f);
                                uint _16176 = 160u + _11237;
                                float _16183 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16176 < _11237) ? 160u : _16176), 2147483584u) >> 2u) * 4 + 0));
                                uint _16184 = 164u + _11237;
                                float _16191 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16184 < _11237) ? 164u : _16184), 2147483584u) >> 2u) * 4 + 0));
                                uint _16192 = 168u + _11237;
                                float _16199 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16192 < _11237) ? 168u : _16192), 2147483584u) >> 2u) * 4 + 0));
                                uint _16200 = 172u + _11237;
                                float _16207 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16200 < _11237) ? 172u : _16200), 2147483584u) >> 2u) * 4 + 0));
                                uint _16208 = 176u + _11237;
                                float _16215 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16208 < _11237) ? 176u : _16208), 2147483584u) >> 2u) * 4 + 0));
                                uint _16216 = 180u + _11237;
                                uint _16224 = 288u + _11237;
                                float _16231 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16224 < _11237) ? 288u : _16224), 2147483584u) >> 2u) * 4 + 0));
                                precise float _16232 = _16207 * _15428;
                                precise float _16238 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16216 < _11237) ? 180u : _16216), 2147483584u) >> 2u) * 4 + 0)) - _16215;
                                float _16239 = mad(_16238, clamp(_16232, 0.0f, 1.0f), _16215);
                                precise float _16240 = _16199 * _16239;
                                bool _16242 = _16239 == 0.0f;
                                precise float _16245 = (-0.0f) - _16239;
                                precise float _16248 = _16191 * _16239;
                                precise float _16254 = _16183 * _16239;
                                float _16260 = mad(_16245, _16199, _16171.z);
                                float _16261 = mad(_16245, _16191, _16171.y);
                                float _16262 = mad(_16245, _16183, _16171.x);
                                precise float _16263 = (-0.0f) - _16260;
                                precise float _16266 = (-0.0f) - _16262;
                                precise float _16269 = (-0.0f) - _16261;
                                precise float _16278 = (-10.0f) * _16154;
                                _20176 = asuint(mad(mad(_16266, _16231, mad(_16245, _16183, asfloat(_16024))), _16028, mad(_16231, _16262, _16254)));
                                _20177 = asuint(mad(mad(_16269, _16231, mad(_16245, _16191, asfloat(_16025))), _16028, mad(_16231, _16261, _16248)));
                                _20178 = asuint(mad(mad(_16263, _16231, mad(_16245, _16199, asfloat(_16026))), _16028, mad(_16231, _16260, _16240)));
                                _20179 = asuint(clamp(_16278, 0.0f, 1.0f));
                            }
                            _16283 = _20176;
                            _16284 = _20177;
                            _16285 = _20178;
                            _16286 = _20179;
                        }
                        bool _16287 = 0.0f == _15874;
                        uint _17730;
                        uint _17731;
                        uint _17732;
                        if (_16287 ? _11893 : true)
                        {
                            _17730 = _16283;
                            _17731 = _16284;
                            _17732 = _16285;
                        }
                        else
                        {
                            float _16289 = asfloat(_16286);
                            bool _16290 = 1.0f > _16289;
                            uint _16820;
                            uint _16821;
                            uint _16822;
                            if (_16290 ? _11893 : (_15452 || _11893))
                            {
                                _16820 = _16283;
                                _16821 = _16284;
                                _16822 = _16285;
                            }
                            else
                            {
                                uint _16293 = 184u + _11237;
                                uint _16301 = 188u + _11237;
                                uint _16309 = 192u + _11237;
                                float _16316 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16309 < _11237) ? 192u : _16309), 2147483584u) >> 2u) * 4 + 0));
                                uint _16317 = 196u + _11237;
                                float _16324 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16317 < _11237) ? 196u : _16317), 2147483584u) >> 2u) * 4 + 0));
                                uint _16325 = 200u + _11237;
                                uint _16333 = 204u + _11237;
                                uint _16341 = 208u + _11237;
                                float _16348 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16341 < _11237) ? 208u : _16341), 2147483584u) >> 2u) * 4 + 0));
                                uint _16349 = 212u + _11237;
                                float _16356 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16349 < _11237) ? 212u : _16349), 2147483584u) >> 2u) * 4 + 0));
                                precise float _16357 = _15424 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16293 < _11237) ? 184u : _16293), 2147483584u) >> 2u) * 4 + 0));
                                precise float _16358 = _15426 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16333 < _11237) ? 204u : _16333), 2147483584u) >> 2u) * 4 + 0));
                                precise float _16359 = _15424 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16325 < _11237) ? 200u : _16325), 2147483584u) >> 2u) * 4 + 0));
                                precise float _16360 = _15426 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16301 < _11237) ? 188u : _16301), 2147483584u) >> 2u) * 4 + 0));
                                precise float _16361 = _16316 * _16357;
                                bool _16362 = _16316 == 0.0f;
                                precise float _16366 = _16348 * _16358;
                                bool _16367 = _16348 == 0.0f;
                                precise float _16371 = _16348 * _16359;
                                precise float _16375 = _16316 * _16360;
                                uint _16391 = min(66u, 2047u);
                                float4 _16395 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5856u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_16391), float2(_16371, _16366), 0.0f);
                                float _16397 = _16395.x;
                                float _16398 = _16395.y;
                                float _16399 = _16395.z;
                                uint _16400 = 216u + _11237;
                                float _16407 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16400 < _11237) ? 216u : _16400), 2147483584u) >> 2u) * 4 + 0));
                                uint _16408 = 220u + _11237;
                                float _16415 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16408 < _11237) ? 220u : _16408), 2147483584u) >> 2u) * 4 + 0));
                                uint _16416 = 284u + _11237;
                                uint _16424 = asuint(asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16416 < _11237) ? 284u : _16416), 2147483584u) >> 2u) * 4 + 0)));
                                precise float _16426 = _16415 * _16399;
                                float _16430 = _16426;
                                precise float _16431 = _16407 * _16398;
                                float _16435 = _16431;
                                precise float _16436 = _16356 * _16397;
                                float _16440 = _16436;
                                uint _16797;
                                uint _16798;
                                uint _16799;
                                uint _16800;
                                uint _16801;
                                uint _16802;
                                if (_16424 == 0u)
                                {
                                    _16797 = 0u;
                                    _16798 = 0u;
                                    _16799 = 0u;
                                    _16800 = 0u;
                                    _16801 = 0u;
                                    _16802 = 0u;
                                }
                                else
                                {
                                    float4 _16454 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4896u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_16391), float2(_16361, _16375), 0.0f);
                                    float _16456 = _16454.x;
                                    float _16457 = _16454.y;
                                    float _16458 = _16454.z;
                                    precise float _16459 = _16457 * _16457;
                                    float _16460 = mad(_16457, 2.0f, -1.0f);
                                    float _16461 = mad(_16456, 2.0f, -1.0f);
                                    precise float _16463 = _16324 * _16460;
                                    bool _16464 = _16324 == 0.0f;
                                    float _16467 = _16463;
                                    precise float _16468 = _16324 * _16461;
                                    float _16471 = _16468;
                                    float _16472 = mad(_16458, _16458, mad(_16456, _16456, _16459));
                                    bool _16473 = 0.001000000047497451305389404296875f < _16472;
                                    uint _16474 = 0u;
                                    uint _16476 = 0u;
                                    uint _16478 = 0u;
                                    uint _16480 = 0u;
                                    uint _16482 = 0u;
                                    uint _16484 = 0u;
                                    uint _16486 = 0u;
                                    uint _16488 = 0u;
                                    uint _16475;
                                    uint _16477;
                                    uint _16479;
                                    uint _16481;
                                    uint _16483;
                                    uint _16485;
                                    uint _16487;
                                    uint _16489;
                                    bool _16796;
                                    for (;;)
                                    {
                                        uint _16490 = _16476 * 60u;
                                        uint _16491 = _16490 + 36u;
                                        uint _16500 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 1024u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                        bool _16502 = (_16500 >> 31u) != 0u;
                                        uint _16505 = min((_16502 ? 606783u : _16500), 999999u);
                                        uint _16515 = _16502 ? (_16500 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_16500, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                        uint _16516 = _16490 + _16515;
                                        uint _16524 = _16490 + 4u;
                                        uint _16525 = _16524 + _16515;
                                        uint _16533 = _16490 + 8u;
                                        uint _16534 = _16533 + _16515;
                                        uint _16542 = _16490 + 12u;
                                        uint _16543 = _16542 + _16515;
                                        uint _16551 = _16491 + _16515;
                                        uint _16559 = _16491 + 4u;
                                        uint _16560 = _16559 + _16515;
                                        float _16567 = asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16560 < _16515) ? _16559 : _16560), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16568 = _16491 + 8u;
                                        uint _16569 = _16568 + _16515;
                                        uint _16577 = _16542 + 4u;
                                        uint _16578 = _16577 + _16515;
                                        float _16585 = asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16578 < _16515) ? _16577 : _16578), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16586 = _16542 + 8u;
                                        uint _16587 = _16586 + _16515;
                                        uint _16595 = _16490 + 52u;
                                        uint _16596 = _16595 + _16515;
                                        float _16603 = asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16596 < _16515) ? _16595 : _16596), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16604 = _16595 + 4u;
                                        uint _16605 = _16604 + _16515;
                                        float _16612 = asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16605 < _16515) ? _16604 : _16605), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16613 = _15426 - asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16525 < _16515) ? _16524 : _16525), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16614 = _15424 - asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16516 < _16515) ? _16490 : _16516), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16615 = _15428 - asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16534 < _16515) ? _16533 : _16534), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16616 = _16613 + _16467;
                                        precise float _16617 = _16614 + _16471;
                                        precise float _16618 = _16585 * _16616;
                                        bool _16620 = _16616 == 0.0f;
                                        precise float _16623 = _16567 * _16616;
                                        precise float _16629 = (-0.0f) - asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16587 < _16515) ? _16586 : _16587), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _16630 = (-0.0f) - mad(asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16543 < _16515) ? _16542 : _16543), 2147483584u) >> 2u) * 4 + 0)), _16617, _16618);
                                        float _16631 = mad(_16629, _16615, _16630);
                                        float _16632 = mad(asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16569 < _16515) ? _16568 : _16569), 2147483584u) >> 2u) * 4 + 0)), _16615, mad(asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16551 < _16515) ? _16491 : _16551), 2147483584u) >> 2u) * 4 + 0)), _16617, _16623));
                                        precise float _16633 = _16603 * _16631;
                                        bool _16634 = _16603 == 0.0f;
                                        precise float _16638 = _16603 * _16632;
                                        float4 _16655 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 5792u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).SampleLevel(heap_sampler(_16391), float2(_16638, _16633), 0.0f);
                                        float _16657 = _16655.x;
                                        float _16658 = _16655.y;
                                        float _16659 = _16655.z;
                                        uint _16660 = _16490 + 24u;
                                        uint _16661 = _16660 + _16515;
                                        float _16668 = asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16661 < _16515) ? _16660 : _16661), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16670 = _16660 + 4u;
                                        uint _16671 = _16670 + _16515;
                                        float _16678 = asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16671 < _16515) ? _16670 : _16671), 2147483584u) >> 2u) * 4 + 0));
                                        uint _16680 = _16660 + 8u;
                                        uint _16681 = _16680 + _16515;
                                        float _16688 = asfloat(heap_ByteAddressBuffer(_16505).Load<uint>((min(((_16681 < _16515) ? _16680 : _16681), 2147483584u) >> 2u) * 4 + 0));
                                        bool _16690 = _11259 || _11728;
                                        bool _16693 = _16473 && (_16290 ? _16690 : (_15452 ? false : _16690));
                                        float _16695 = _16693 ? rsqrt(_16472) : 0.0f;
                                        precise float _16696 = _16695 * _16456;
                                        bool _16697 = _16695 == 0.0f;
                                        float _16701 = _16693 ? ((_16697 || (_16456 == 0.0f)) ? 0.0f : _16696) : 0.0f;
                                        precise float _16702 = _16695 * _16457;
                                        float _16706 = _16693 ? ((_16697 || (_16457 == 0.0f)) ? 0.0f : _16702) : 0.0f;
                                        precise float _16707 = _16695 * _16458;
                                        float _16711 = _16693 ? ((_16697 || (_16458 == 0.0f)) ? 0.0f : _16707) : 0.0f;
                                        precise float _16716 = _16612 * _16440;
                                        bool _16717 = _16612 == 0.0f;
                                        float _16720 = _16716;
                                        precise float _16721 = _16612 * _16435;
                                        float _16724 = _16721;
                                        precise float _16725 = _16612 * _16430;
                                        float _16728 = _16725;
                                        _16477 = _16476 + 1u;
                                        _16489 = (abs(_16668) > abs(asfloat(_16488))) ? asuint(_16668) : _16488;
                                        precise float _16729 = _16720 * _16657;
                                        float _16733 = _16729;
                                        precise float _16734 = _16724 * _16658;
                                        float _16738 = _16734;
                                        precise float _16739 = _16728 * _16659;
                                        float _16743 = _16739;
                                        precise float _16749 = _16733 * _16701;
                                        float _16753 = _16749;
                                        uint _16754 = asuint(_16753);
                                        precise float _16755 = _16738 * _16706;
                                        float _16759 = _16755;
                                        uint _16760 = asuint(_16759);
                                        precise float _16761 = _16743 * _16711;
                                        float _16765 = _16761;
                                        uint _16766 = asuint(_16765);
                                        _16483 = (abs(_16678) > abs(asfloat(_16482))) ? asuint(_16678) : _16482;
                                        _16487 = asuint((((_16486 | _16754) & 2147483647u) == 0u) ? asfloat(_16486 & _16754) : max(asfloat(_16486), _16753));
                                        _16485 = asuint((((_16484 | _16760) & 2147483647u) == 0u) ? asfloat(_16484 & _16760) : max(asfloat(_16484), _16759));
                                        _16479 = asuint((((_16478 | _16766) & 2147483647u) == 0u) ? asfloat(_16478 & _16766) : max(asfloat(_16478), _16765));
                                        _16481 = (abs(_16688) > abs(asfloat(_16480))) ? asuint(_16688) : _16480;
                                        _16475 = _16474 + 1u;
                                        _16796 = (_16477 >= _16424) || (_16475 >= 1048576u);
                                        if (_16796)
                                        {
                                            break;
                                        }
                                        else
                                        {
                                            _16474 = _16475;
                                            _16476 = _16477;
                                            _16478 = _16479;
                                            _16480 = _16481;
                                            _16482 = _16483;
                                            _16484 = _16485;
                                            _16486 = _16487;
                                            _16488 = _16489;
                                            continue;
                                        }
                                    }
                                    _16797 = _16479;
                                    _16798 = _16481;
                                    _16799 = _16483;
                                    _16800 = _16485;
                                    _16801 = _16487;
                                    _16802 = _16489;
                                }
                                precise float _16805 = asfloat(_16800) + asfloat(_16801);
                                precise float _16807 = _16805 + asfloat(_16797);
                                _16820 = asuint(mad(_16807, asfloat(_16802), asfloat(_16283)));
                                _16821 = asuint(mad(_16807, asfloat(_16799), asfloat(_16284)));
                                _16822 = asuint(mad(_16807, asfloat(_16798), asfloat(_16285)));
                            }
                            uint _20170;
                            uint _20171;
                            uint _20172;
                            if (_16290 ? _11893 : true)
                            {
                                _20170 = _16820;
                                _20171 = _16821;
                                _20172 = _16822;
                            }
                            else
                            {
                                uint _16833 = min(asuint(asfloat(table_lists.Load<uint>((min((((_240 + 4704u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
                                uint _16836_dummy_parameter;
                                uint _16837;
                                spvTextureSize(heap_Texture2D_float4(_16833), 0u, _16837);
                                uint4 _16838 = uint4(spvTextureSize(heap_Texture2D_float4(_16833), 0u, _16836_dummy_parameter), _2874, _16837);
                                uint _16842 = _16838.x - 1u;
                                uint _16849 = ((_16842 >> 2u) & 16383u) | ((_16838.y - 1u) << 14u);
                                uint _16852 = 176u + _11237;
                                float _16859 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16852 < _11237) ? 176u : _16852), 2147483584u) >> 2u) * 4 + 0));
                                uint _16860 = 180u + _11237;
                                uint _16868 = 236u + _11237;
                                uint _16876 = 240u + _11237;
                                uint _16884 = 244u + _11237;
                                uint _16892 = 256u + _11237;
                                uint _16900 = 260u + _11237;
                                float _16907 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16900 < _11237) ? 260u : _16900), 2147483584u) >> 2u) * 4 + 0));
                                uint _16908 = 264u + _11237;
                                uint _16916 = 268u + _11237;
                                float _16923 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16916 < _11237) ? 268u : _16916), 2147483584u) >> 2u) * 4 + 0));
                                uint _16924 = 272u + _11237;
                                float _16931 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16924 < _11237) ? 272u : _16924), 2147483584u) >> 2u) * 4 + 0));
                                uint _16932 = 276u + _11237;
                                float _16939 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16932 < _11237) ? 276u : _16932), 2147483584u) >> 2u) * 4 + 0));
                                uint _16943 = 12u & 31u;
                                uint _16949 = 14u & 31u;
                                uint _16956 = spvBitfieldUExtract(2415923116u | ((_16838.w - 1u) << 16u), _16943, min((4u & 31u), (32u - _16943))) & 31u;
                                uint _16964 = asuint(asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(_11237, 2147483584u) >> 2u) * 4 + 0)));
                                uint _16966 = 160u + _11237;
                                float _16973 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16966 < _11237) ? 160u : _16966), 2147483584u) >> 2u) * 4 + 0));
                                uint _16974 = 164u + _11237;
                                float _16981 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16974 < _11237) ? 164u : _16974), 2147483584u) >> 2u) * 4 + 0));
                                uint _16982 = 168u + _11237;
                                float _16989 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16982 < _11237) ? 168u : _16982), 2147483584u) >> 2u) * 4 + 0));
                                uint _16990 = 172u + _11237;
                                float _16997 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16990 < _11237) ? 172u : _16990), 2147483584u) >> 2u) * 4 + 0));
                                precise float _16999 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16860 < _11237) ? 180u : _16860), 2147483584u) >> 2u) * 4 + 0)) - _16859;
                                precise float _17000 = _15424 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16868 < _11237) ? 236u : _16868), 2147483584u) >> 2u) * 4 + 0));
                                precise float _17001 = _15426 - asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16876 < _11237) ? 240u : _16876), 2147483584u) >> 2u) * 4 + 0));
                                precise float _17002 = _16931 + _16931;
                                precise float _17003 = _16923 + _16923;
                                precise float _17004 = _16923 * (-2.0f);
                                float _17006 = _17004;
                                precise float _17007 = _16907 * _17000;
                                float _17011 = _17007;
                                precise float _17012 = (-0.0f) - _17001;
                                float _17013 = mad(_17012, asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16908 < _11237) ? 264u : _16908), 2147483584u) >> 2u) * 4 + 0)), 1.0f);
                                precise float _17014 = _17002 * _17003;
                                bool _17015 = _17002 == 0.0f;
                                float _17018 = _17014;
                                float4 _17026 = heap_Texture2D_float4(_16833).GatherRed(s0, float2(_17011, _17013));
                                float _17027 = _17026.x;
                                float _17028 = _17026.y;
                                float _17029 = _17026.z;
                                float _17030 = _17026.w;
                                float _17033 = frac(mad(float(int((((((_16842 << 30u) >> 30u) | (_16849 << 2u)) & 65535u) + 1u) >> _16956)), _17011, -0.5f));
                                float _17035 = (_17033 >= 1.0f) ? 0.999999940395355224609375f : _17033;
                                precise float _17036 = _16997 * _15428;
                                float _17042 = frac(mad(float(int((spvBitfieldUExtract(_16849, _16949, min((16u & 31u), (32u - _16949))) + 1u) >> _16956)), _17013, -0.5f));
                                float _17044 = (_17042 >= 1.0f) ? 0.999999940395355224609375f : _17042;
                                float _17045 = mad(_16999, clamp(_17036, 0.0f, 1.0f), _16859);
                                precise float _17046 = _17028 - _17029;
                                precise float _17047 = _17027 - _17030;
                                precise float _17048 = _17029 - _17030;
                                precise float _17049 = _16939 * _17027;
                                bool _17050 = _16939 == 0.0f;
                                precise float _17054 = _17046 - _17047;
                                precise float _17055 = _16939 * _17047;
                                precise float _17059 = (-0.0f) - _16939;
                                precise float _17060 = (-0.0f) - (_17049);
                                precise float _17062 = _16939 * _17048;
                                float _17066 = mad(_17048, _17035, _17030);
                                precise float _17067 = _16939 * _17054;
                                precise float _17071 = _16973 * _17045;
                                bool _17073 = _17045 == 0.0f;
                                precise float _17077 = _17028 - _17027;
                                float _17078 = mad(_17067, _17035, _17055);
                                float _17079 = mad(mad(_16939, _17028, mad(_17059, _17048, _17060)), _17044, _17062);
                                precise float _17081 = _17006 * _17078;
                                float _17085 = _17081;
                                precise float _17086 = _17002 * _17079;
                                float _17089 = _17086;
                                precise float _17090 = mad(_17077, _17035, _17027) - _17066;
                                precise float _17091 = _17085 * _17085;
                                precise float _17093 = _16989 * _17045;
                                float _17098 = mad(asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16892 < _11237) ? 256u : _16892), 2147483584u) >> 2u) * 4 + 0)), mad(_17090, _17044, _17066), asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_16884 < _11237) ? 244u : _16884), 2147483584u) >> 2u) * 4 + 0)));
                                float _17100 = rsqrt(mad(_17018, _17018, mad(_17089, _17089, _17091)));
                                precise float _17101 = _16981 * _17045;
                                precise float _17105 = _17089 * _17100;
                                bool _17107 = _17100 == 0.0f;
                                float _17109 = ((_17089 == 0.0f) || _17107) ? 0.0f : _17105;
                                precise float _17110 = _17085 * _17100;
                                float _17113 = ((_17085 == 0.0f) || _17107) ? 0.0f : _17110;
                                precise float _17114 = (-0.0f) - _17018;
                                precise float _17115 = _17100 * _17114;
                                float _17118 = (_17107 || (_17114 == 0.0f)) ? 0.0f : _17115;
                                uint _17607;
                                uint _17608;
                                uint _17609;
                                if (_16964 == 0u)
                                {
                                    _17607 = 0u;
                                    _17608 = 0u;
                                    _17609 = 0u;
                                }
                                else
                                {
                                    precise float _17119 = _15428 - _17098;
                                    precise float _17120 = _17098 - _15428;
                                    uint _17126;
                                    uint _17128;
                                    uint _17130;
                                    uint _17520;
                                    uint _17521;
                                    uint _17522;
                                    uint _17121 = 0u;
                                    uint _17123 = 0u;
                                    uint _17125 = 0u;
                                    uint _17127 = 0u;
                                    uint _17129 = 0u;
                                    float _17164;
                                    uint _17183;
                                    bool _17378;
                                    float _17386;
                                    float _17395;
                                    float _17404;
                                    float _17412;
                                    float _17421;
                                    float _17430;
                                    float _17439;
                                    float _17461;
                                    uint _17462;
                                    float _17463;
                                    uint _17464;
                                    float _17465;
                                    uint _17466;
                                    for (;;)
                                    {
                                        uint _17131 = _17123 * 144u;
                                        uint _17132 = _17131 + 128u;
                                        uint _17141 = asuint(asfloat(table_lists.Load<uint>((min((((_240 + 2656u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                        bool _17143 = (_17141 >> 31u) != 0u;
                                        uint _17146 = min((_17143 ? 606783u : _17141), 999999u);
                                        uint _17156 = _17143 ? (_17141 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_17141, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                                        uint _17157 = _17132 + _17156;
                                        _17164 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17157 < _17156) ? _17132 : _17157), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17165 = _17132 + 4u;
                                        uint _17166 = _17165 + _17156;
                                        float _17173 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17166 < _17156) ? _17165 : _17166), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17174 = _17132 + 8u;
                                        uint _17175 = _17174 + _17156;
                                        _17183 = asuint(asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17175 < _17156) ? _17174 : _17175), 2147483584u) >> 2u) * 4 + 0)));
                                        uint _17184 = _17132 + 12u;
                                        uint _17185 = _17184 + _17156;
                                        uint _17194 = _17131 + _17156;
                                        uint _17202 = _17131 + 4u;
                                        uint _17203 = _17202 + _17156;
                                        uint _17211 = _17131 + 8u;
                                        uint _17212 = _17211 + _17156;
                                        uint _17220 = _17131 + 24u;
                                        uint _17221 = _17220 + _17156;
                                        float _17228 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17221 < _17156) ? _17220 : _17221), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17229 = _17220 + 4u;
                                        uint _17230 = _17229 + _17156;
                                        precise float _17239 = _15426 - asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17203 < _17156) ? _17202 : _17203), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _17240 = _15428 - asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17212 < _17156) ? _17211 : _17212), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _17241 = _15424 - asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17194 < _17156) ? _17131 : _17194), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _17242 = (-0.0f) - _17239;
                                        precise float _17244 = _17173 * _17240;
                                        precise float _17249 = _17228 * _17241;
                                        float4 _17263 = heap_Texture2D_float4(min(min(((asuint(asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17185 < _17156) ? _17184 : _17185), 2147483584u) >> 2u) * 4 + 0))) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float2(_17249, mad(_17242, asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17230 < _17156) ? _17229 : _17230), 2147483584u) >> 2u) * 4 + 0)), 1.0f)), _17244);
                                        uint _17268 = _17131 + 64u;
                                        uint _17269 = _17131 + 112u;
                                        uint _17270 = _17268 + _17156;
                                        uint _17278 = _17268 + 4u;
                                        uint _17279 = _17278 + _17156;
                                        uint _17287 = _17268 + 8u;
                                        uint _17288 = _17287 + _17156;
                                        uint _17296 = _17131 + 80u;
                                        uint _17297 = _17296 + _17156;
                                        float _17304 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17297 < _17156) ? _17296 : _17297), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17305 = _17296 + 4u;
                                        uint _17306 = _17305 + _17156;
                                        float _17313 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17306 < _17156) ? _17305 : _17306), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17314 = _17296 + 8u;
                                        uint _17315 = _17314 + _17156;
                                        float _17322 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17315 < _17156) ? _17314 : _17315), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17323 = _17131 + 96u;
                                        uint _17324 = _17269 + _17156;
                                        uint _17332 = _17269 + 4u;
                                        uint _17333 = _17332 + _17156;
                                        uint _17341 = _17269 + 8u;
                                        uint _17342 = _17341 + _17156;
                                        uint _17350 = _17323 + _17156;
                                        uint _17358 = _17323 + 4u;
                                        uint _17359 = _17358 + _17156;
                                        uint _17367 = _17323 + 8u;
                                        uint _17368 = _17367 + _17156;
                                        uint _17376 = _17131 + 36u;
                                        uint _17377 = _17131 + 52u;
                                        _17378 = _17183 != 1u;
                                        uint _17379 = _17377 + _17156;
                                        _17386 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17379 < _17156) ? _17377 : _17379), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17387 = _17377 + 4u;
                                        uint _17388 = _17387 + _17156;
                                        _17395 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17388 < _17156) ? _17387 : _17388), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17396 = _17377 + 8u;
                                        uint _17397 = _17396 + _17156;
                                        _17404 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17397 < _17156) ? _17396 : _17397), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17405 = _17376 + _17156;
                                        _17412 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17405 < _17156) ? _17376 : _17405), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17413 = _17376 + 4u;
                                        uint _17414 = _17413 + _17156;
                                        _17421 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17414 < _17156) ? _17413 : _17414), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17422 = _17376 + 8u;
                                        uint _17423 = _17422 + _17156;
                                        _17430 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17423 < _17156) ? _17422 : _17423), 2147483584u) >> 2u) * 4 + 0));
                                        uint _17431 = _17376 + 12u;
                                        uint _17432 = _17431 + _17156;
                                        _17439 = asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17432 < _17156) ? _17431 : _17432), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _17440 = _17263.x - asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17270 < _17156) ? _17268 : _17270), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _17441 = _17263.z - asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17288 < _17156) ? _17287 : _17288), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _17442 = _17263.y - asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17279 < _17156) ? _17278 : _17279), 2147483584u) >> 2u) * 4 + 0));
                                        precise float _17443 = _17440 * _17304;
                                        precise float _17449 = _17442 * _17313;
                                        precise float _17455 = _17441 * _17322;
                                        _17461 = mad(clamp(_17449, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17333 < _17156) ? _17332 : _17333), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17359 < _17156) ? _17358 : _17359), 2147483584u) >> 2u) * 4 + 0)));
                                        _17462 = asuint(_17461);
                                        _17463 = mad(clamp(_17455, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17342 < _17156) ? _17341 : _17342), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17368 < _17156) ? _17367 : _17368), 2147483584u) >> 2u) * 4 + 0)));
                                        _17464 = asuint(_17463);
                                        _17465 = mad(clamp(_17443, 0.0f, 1.0f), asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17324 < _17156) ? _17269 : _17324), 2147483584u) >> 2u) * 4 + 0)), asfloat(heap_ByteAddressBuffer(_17146).Load<uint>((min(((_17350 < _17156) ? _17323 : _17350), 2147483584u) >> 2u) * 4 + 0)));
                                        _17466 = asuint(_17465);
                                        if (_17378)
                                        {
                                            uint _20173;
                                            uint _20174;
                                            uint _20175;
                                            if (_17183 != 2u)
                                            {
                                                _20173 = _17462;
                                                _20174 = _17466;
                                                _20175 = _17464;
                                            }
                                            else
                                            {
                                                precise float _17491 = _17461 * _17461;
                                                float _17493 = mad(_17463, _17463, mad(_17465, _17465, _17491));
                                                float _17503 = asfloat(((9.9999997473787516355514526367188e-05f < _17493) && (_16290 && (_16287 && (_11259 ? true : (_3015 ? false : true))))) ? asuint(rsqrt(_17493)) : 0u);
                                                precise float _17504 = _17503 * _17465;
                                                bool _17505 = _17503 == 0.0f;
                                                precise float _17510 = _17503 * _17461;
                                                precise float _17515 = _17503 * _17463;
                                                _20173 = asuint((_17505 || (_17461 == 0.0f)) ? 0.0f : _17510);
                                                _20174 = asuint((_17505 || (_17465 == 0.0f)) ? 0.0f : _17504);
                                                _20175 = asuint((_17505 || (_17463 == 0.0f)) ? 0.0f : _17515);
                                            }
                                            _17520 = _20173;
                                            _17521 = _20174;
                                            _17522 = _20175;
                                        }
                                        else
                                        {
                                            precise float _17467 = _17461 * _17461;
                                            float _17468 = mad(_17465, _17465, _17467);
                                            float _17478 = asfloat(((9.9999997473787516355514526367188e-05f < _17468) && (_16290 && (_16287 && (_11259 ? true : (_3015 ? false : true))))) ? asuint(rsqrt(_17468)) : 0u);
                                            precise float _17479 = _17478 * _17465;
                                            bool _17480 = _17478 == 0.0f;
                                            precise float _17485 = _17478 * _17461;
                                            _17520 = asuint((_17480 || (_17461 == 0.0f)) ? 0.0f : _17485);
                                            _17521 = asuint((_17480 || (_17465 == 0.0f)) ? 0.0f : _17479);
                                            _17522 = _17464;
                                        }
                                        precise float _17523 = _17119 - _17395;
                                        precise float _17524 = _17439 + _17120;
                                        float _17525 = asfloat(_17522);
                                        precise float _17526 = _17430 * _17525;
                                        float _17530 = _17526;
                                        uint _17124 = _17123 + 1u;
                                        precise float _17531 = _17523 * _17404;
                                        float _17536 = clamp(_17531, 0.0f, 1.0f);
                                        uint _17537 = asuint(_17536);
                                        precise float _17538 = _17524 * _17386;
                                        float _17543 = clamp(_17538, 0.0f, 1.0f);
                                        uint _17544 = asuint(_17543);
                                        precise float _17547 = _17412 * _17543;
                                        precise float _17560 = _17421 * _17536;
                                        bool _17569 = _16290 && (_16287 && (_11259 ? true : (_3015 ? false : true)));
                                        precise float _17573 = 1.0f - ((((_17537 | _17544) & 2147483647u) == 0u) ? asfloat(_17537 & _17544) : max(_17536, _17543));
                                        float _17576 = asfloat(((1.0f > _17536) && _17569) ? 1065353216u : 0u);
                                        precise float _17577 = _17164 * _17576;
                                        float _17581 = _17577;
                                        precise float _17582 = _17530 * _17573;
                                        float _17587 = asfloat(((0.0f < _17536) && _17569) ? asuint(_17560) : asuint(_17547));
                                        float _17588 = asfloat(_17521);
                                        precise float _17589 = _17587 * _17588;
                                        bool _17590 = _17587 == 0.0f;
                                        float _17594 = asfloat(_17520);
                                        precise float _17595 = _17587 * _17594;
                                        _17126 = asuint(mad(_17582, _17581, asfloat(_17125)));
                                        _17130 = asuint(mad(_17589, _17581, asfloat(_17129)));
                                        _17128 = asuint(mad(_17595, _17581, asfloat(_17127)));
                                        uint _17122 = _17121 + 1u;
                                        if ((_17124 == _16964) || (_17122 >= 1048576u))
                                        {
                                            break;
                                        }
                                        else
                                        {
                                            _17121 = _17122;
                                            _17123 = _17124;
                                            _17125 = _17126;
                                            _17127 = _17128;
                                            _17129 = _17130;
                                            continue;
                                        }
                                    }
                                    _17607 = _17126;
                                    _17608 = _17128;
                                    _17609 = _17130;
                                }
                                precise float _17611 = asfloat(_17608) + (_17101);
                                precise float _17613 = asfloat(_17609) + (_17071);
                                precise float _17615 = asfloat(_17607) + (_17093);
                                precise float _17616 = _17113 * _17611;
                                precise float _17623 = (-0.0f) - mad(_17118, _17615, mad(_17109, _17613, _17616));
                                float _17624 = mad(_17113, _17623, _17611);
                                float _17625 = mad(_17109, _17623, _17613);
                                float _17626 = mad(_17118, _17623, _17615);
                                precise float _17627 = _17624 * _17624;
                                float _17629 = mad(_17626, _17626, mad(_17625, _17625, _17627));
                                bool _17632 = (0.001000000047497451305389404296875f < _17629) && (_11259 || _11728);
                                precise float _17633 = _17613 * _17613;
                                float _17636 = _17632 ? rsqrt(_17629) : 0.0f;
                                precise float _17641 = _17636 * _17625;
                                bool _17642 = _17636 == 0.0f;
                                float _17646 = _17632 ? ((_17642 || (_17625 == 0.0f)) ? 0.0f : _17641) : _17625;
                                precise float _17647 = _17636 * _17624;
                                float _17651 = _17632 ? ((_17642 || (_17624 == 0.0f)) ? 0.0f : _17647) : _17624;
                                precise float _17652 = _17636 * _17626;
                                float _17656 = _17632 ? ((_17642 || (_17626 == 0.0f)) ? 0.0f : _17652) : _17626;
                                float _17658 = _17632 ? sqrt(_17632 ? mad(_17615, _17615, _17632 ? mad(_17611, _17611, _17632 ? _17633 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
                                precise float _17659 = _17646 * _17658;
                                bool _17661 = _17658 == 0.0f;
                                precise float _17665 = _17651 * _17658;
                                precise float _17670 = _17656 * _17658;
                                precise float _17675 = _17098 - _15428;
                                precise float _17676 = (_17632 ? (((_17656 == 0.0f) || _17661) ? 0.0f : _17670) : 0.0f) - _17615;
                                precise float _17677 = (_17632 ? (((_17651 == 0.0f) || _17661) ? 0.0f : _17665) : 0.0f) - _17611;
                                precise float _17678 = (_17632 ? (((_17646 == 0.0f) || _17661) ? 0.0f : _17659) : 0.0f) - _17613;
                                uint _17679 = 224u + _11237;
                                uint _17687 = 228u + _11237;
                                float _17694 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_17687 < _11237) ? 228u : _17687), 2147483584u) >> 2u) * 4 + 0));
                                uint _17695 = 232u + _11237;
                                float _17702 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_17695 < _11237) ? 232u : _17695), 2147483584u) >> 2u) * 4 + 0));
                                precise float _17703 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_17679 < _11237) ? 224u : _17679), 2147483584u) >> 2u) * 4 + 0)) + _17675;
                                precise float _17704 = _17703 * _17694;
                                float _17709 = clamp(_17704, 0.0f, 1.0f);
                                precise float _17710 = _17702 * _17709;
                                float _17714 = _17710;
                                float _17715 = mad(_17714, _17677, _17611);
                                float _17716 = mad(_17714, _17678, _17613);
                                float _17717 = mad(_17714, _17676, _17615);
                                precise float _17719 = asfloat(_16821) - _17715;
                                precise float _17721 = asfloat(_16820) - _17716;
                                precise float _17723 = asfloat(_16822) - _17717;
                                _20170 = asuint(mad(_17721, _16289, _17716));
                                _20171 = asuint(mad(_17719, _16289, _17715));
                                _20172 = asuint(mad(_17723, _16289, _17717));
                            }
                            _17730 = _20170;
                            _17731 = _20171;
                            _17732 = _20172;
                        }
                        uint _17737 = (12616645u * (((_11194 + _13940) << 8u) >> 8u)) + 1013904223u;
                        uint _17741 = (12616645u * ((_17737 << 8u) >> 8u)) + 1013904223u;
                        uint _17745 = (12616645u * ((_17741 << 8u) >> 8u)) + _17737;
                        uint _17749 = (12616645u * ((_17745 << 8u) >> 8u)) + _17741;
                        uint _17751 = 1544u + _14884;
                        float _17758 = asfloat(heap_ByteAddressBuffer(_14874).Load<uint>((min(((_17751 < _14884) ? 1544u : _17751), 2147483584u) >> 2u) * 4 + 0));
                        uint _17759 = 280u + _11237;
                        float _17766 = asfloat(heap_ByteAddressBuffer(_11227).Load<uint>((min(((_17759 < _11237) ? 280u : _17759), 2147483584u) >> 2u) * 4 + 0));
                        uint _17769 = (_17749 >> 12u) ^ _17749;
                        uint _17773 = (12616645u * ((_17769 << 8u) >> 8u)) + ((_17745 >> 12u) ^ _17745);
                        float _17775 = asfloat(_17730);
                        precise float _17776 = _17766 * _17775;
                        bool _17777 = _17766 == 0.0f;
                        float _17780 = (_17777 || (_17775 == 0.0f)) ? 0.0f : _17776;
                        uint _17781 = (_17773 >> 12u) ^ _17773;
                        float _17782 = asfloat(_17731);
                        precise float _17783 = _17766 * _17782;
                        float _17786 = (_17777 || (_17782 == 0.0f)) ? 0.0f : _17783;
                        float _17787 = asfloat(_17732);
                        precise float _17788 = _17766 * _17787;
                        float _17791 = (_17777 || (_17787 == 0.0f)) ? 0.0f : _17788;
                        uint _17795 = (12616645u * ((_17773 << 8u) >> 8u)) + _17769;
                        precise float _17796 = _17780 * _1497;
                        bool _17797 = _17780 == 0.0f;
                        uint _17803 = (12616645u * ((_17781 << 8u) >> 8u)) + 1013904223u;
                        uint _17809 = (12616645u * ((_17803 << 8u) >> 8u)) + 1013904223u;
                        uint _17810 = _11195 + 12u;
                        uint _17812 = _17810 + _11190;
                        uint _17821 = _17810 + 4u;
                        uint _17822 = _17821 + _11190;
                        uint _17830 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17822 < _11190) ? _17821 : _17822), 2147483584u) >> 2u) * 4 + 0)));
                        uint _17831 = _17810 + 8u;
                        uint _17832 = _17831 + _11190;
                        uint _17840 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17832 < _11190) ? _17831 : _17832), 2147483584u) >> 2u) * 4 + 0)));
                        uint _17841 = _17810 + 12u;
                        uint _17842 = _17841 + _11190;
                        uint _17850 = asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17842 < _11190) ? _17841 : _17842), 2147483584u) >> 2u) * 4 + 0)));
                        uint _17851 = _17810 + 16u;
                        uint _17852 = _17851 + _11190;
                        float _17859 = asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17852 < _11190) ? _17851 : _17852), 2147483584u) >> 2u) * 4 + 0));
                        uint _17860 = _17810 + 20u;
                        uint _17861 = _17860 + _11190;
                        float _17868 = asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17861 < _11190) ? _17860 : _17861), 2147483584u) >> 2u) * 4 + 0));
                        uint _17869 = _17810 + 24u;
                        uint _17870 = _17869 + _11190;
                        float _17877 = asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17870 < _11190) ? _17869 : _17870), 2147483584u) >> 2u) * 4 + 0));
                        uint _17878 = _17810 + 28u;
                        uint _17879 = _17878 + _11190;
                        float _17886 = asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17879 < _11190) ? _17878 : _17879), 2147483584u) >> 2u) * 4 + 0));
                        float _17887 = mad(_1499, _17791, mad(_1498, _17786, (_17797 || _13867) ? 0.0f : _17796));
                        uint _17891 = (12616645u * ((_17809 << 8u) >> 8u)) + _17803;
                        precise float _17892 = float(16777215u & _17781) + _13892;
                        precise float _17893 = _13823 * _17887;
                        uint _17901 = (12616645u * ((_17891 << 8u) >> 8u)) + _17809;
                        precise float _17903 = _17758 * 0.15915493667125701904296875f;
                        float _17905 = _17903;
                        precise float _17906 = 5.9604644775390625e-08f * _17892;
                        float _17908 = _17906;
                        precise float _17911 = _17780 * _1519;
                        precise float _17914 = _17780 * _1564;
                        uint _17917 = (_17901 >> 12u) ^ _17901;
                        uint _17923 = (12616645u * ((_17917 << 8u) >> 8u)) + ((_17891 >> 12u) ^ _17891);
                        float _17924 = mad(_1521, _17791, mad(_1520, _17786, (_17797 || _13871) ? 0.0f : _17911));
                        float _17925 = mad(_1566, _17791, mad(_1565, _17786, (_17797 || _13875) ? 0.0f : _17914));
                        uint _17929 = (12616645u * ((_17923 << 8u) >> 8u)) + _17917;
                        precise float _17930 = _13831 * _17924;
                        uint _17940 = _11195 + 56u;
                        precise float _17941 = _13836 * _17925;
                        uint _17946 = _17940 + _11190;
                        uint _17954 = _17940 + 4u;
                        uint _17955 = _17954 + _11190;
                        uint _17963 = _17940 + 8u;
                        uint _17964 = _17963 + _11190;
                        float _17974 = asfloat(_13824 ? asuint((_13917 || (_17887 == 0.0f)) ? 0.0f : _17893) : 0u);
                        precise float _17975 = _17974 * _17974;
                        uint _17977 = _11195 + 68u;
                        float _17980 = asfloat(_13832 ? asuint((_13896 || (_17924 == 0.0f)) ? 0.0f : _17930) : 0u);
                        uint _17983 = _17977 + _11190;
                        uint _17991 = _17977 + 4u;
                        uint _17992 = _17991 + _11190;
                        float _17999 = asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17992 < _11190) ? _17991 : _17992), 2147483584u) >> 2u) * 4 + 0));
                        uint _18000 = _17977 + 8u;
                        uint _18001 = _18000 + _11190;
                        float _18009 = mad(1.1920928955078125e-07f, float((16777215u & _17929) ^ (_17929 >> 12u)), -1.0f);
                        float _18012 = mad(1.1920928955078125e-07f, float((16777215u & _17923) ^ (_17923 >> 12u)), -1.0f);
                        float _18013 = asfloat(_13835 ? asuint((_13902 || (_17925 == 0.0f)) ? 0.0f : _17941) : 0u);
                        float _18014 = mad(_18013, _18013, mad(_17980, _17980, _17975));
                        uint _18015 = asuint(_18014);
                        precise float _18016 = _18009 * _18009;
                        precise float _18022 = (-0.0f) - spvUnpackHalf2x16(_17830).x;
                        uint _18025 = _11195 + 44u;
                        float _18026 = sqrt(_18014);
                        precise float _18028 = _2182 - asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17955 < _11190) ? _17954 : _17955), 2147483584u) >> 2u) * 4 + 0));
                        uint _18030 = _18025 + _11190;
                        float _18037 = asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_18030 < _11190) ? _18025 : _18030), 2147483584u) >> 2u) * 4 + 0));
                        uint _18038 = _18025 + 4u;
                        uint _18039 = _18038 + _11190;
                        float _18046 = asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_18039 < _11190) ? _18038 : _18039), 2147483584u) >> 2u) * 4 + 0));
                        uint _18047 = _18025 + 8u;
                        uint _18048 = _18047 + _11190;
                        float _18055 = asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_18048 < _11190) ? _18047 : _18048), 2147483584u) >> 2u) * 4 + 0));
                        precise float _18056 = 1.0f / mad(spvUnpackHalf2x16(_17830 >> 16u).x, 1.0f, _18022);
                        precise float _18057 = _2141 - asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17946 < _11190) ? _17940 : _17946), 2147483584u) >> 2u) * 4 + 0));
                        float _18060 = mad(spvUnpackHalf2x16(_17840).x, 0.00999999977648258209228515625f, 0.0f);
                        precise float _18061 = float((16777215u & _17795) ^ (_17795 >> 12u)) + _13888;
                        float _18062 = rsqrt(mad(_18012, _18012, _18016));
                        precise float _18063 = _17999 * _18028;
                        float _18068 = mad(_18026, 1.0f, _18022);
                        float _18072 = mad(spvUnpackHalf2x16(_17840 >> 16u).x, 0.00999999977648258209228515625f, 0.0f);
                        precise float _18073 = _18060 * _17905;
                        bool _18075 = _17905 == 0.0f;
                        float _18077 = _18073;
                        precise float _18078 = _2221 - asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17964 < _11190) ? _17963 : _17964), 2147483584u) >> 2u) * 4 + 0));
                        float _18080 = rsqrt(_18014);
                        precise float _18081 = _18072 * _17905;
                        float _18084 = _18081;
                        precise float _18085 = 5.9604644775390625e-08f * _18061;
                        float _18087 = _18085;
                        precise float _18088 = _18009 * _18062;
                        bool _18090 = _18062 == 0.0f;
                        float _18092 = ((_18009 == 0.0f) || _18090) ? 0.0f : _18088;
                        uint _18093 = asuint(_18092);
                        precise float _18094 = _18012 * _18062;
                        float _18097 = ((_18012 == 0.0f) || _18090) ? 0.0f : _18094;
                        uint _18098 = asuint(_18097);
                        precise float _18099 = _18068 * _18056;
                        float _18104 = clamp(((_18068 == 0.0f) || (_18056 == 0.0f)) ? 0.0f : _18099, 0.0f, 1.0f);
                        uint _18105 = asuint(_18104);
                        float _18107 = clamp(mad(_18078, asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_18001 < _11190) ? _18000 : _18001), 2147483584u) >> 2u) * 4 + 0)), mad(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17983 < _11190) ? _17977 : _17983), 2147483584u) >> 2u) * 4 + 0)), _18057, _18063)), 0.0f, 1.0f);
                        float _18108 = mad(_18077, _18092, _18087);
                        float _18109 = mad(_18077, _18097, _17908);
                        float _18113 = mad(spvUnpackHalf2x16(asuint(asfloat(heap_ByteAddressBuffer(_11178).Load<uint>((min(((_17812 < _11190) ? _17810 : _17812), 2147483584u) >> 2u) * 4 + 0))) >> 16u).x, _18104, 0.0f);
                        float _18114 = mad(_18084, _18092, _18087);
                        float _18115 = mad(_18084, _18097, _17908);
                        uint _18116 = 0u;
                        uint _18118 = _18093;
                        uint _18120 = _18105;
                        uint _18117;
                        uint _18119;
                        uint _18121;
                        bool _18147;
                        for (;;)
                        {
                            uint _18122 = WaveReadLaneFirst(_14781);
                            uint _18123 = WaveReadLaneFirst(_14782);
                            uint _18124 = WaveReadLaneFirst(_14783);
                            uint _18125 = WaveReadLaneFirst(_14784);
                            bool _18130 = (uint64_t(_18122) | (uint64_t(_18123) << 32ull)) == _15054;
                            bool _18135 = (uint64_t(_18124) | (uint64_t(_18125) << 32ull)) == _15063;
                            bool _18136 = _18135 && _18130;
                            float4 _18138 = heap_Texture2D_float4(_15075).SampleLevel(heap_sampler(_15078), float2(_18109, _18108), 0.0f);
                            _18119 = _18136 ? asuint(_18138.x) : _18118;
                            _18121 = _18136 ? asuint(_18138.y) : _18120;
                            _18117 = _18116 + 1u;
                            _18147 = (_18135 ? (!_18130) : true) && (_18117 < 1048576u);
                            if (_18147)
                            {
                                _18116 = _18117;
                                _18118 = _18119;
                                _18120 = _18121;
                                continue;
                            }
                            else
                            {
                                break;
                            }
                        }
                        float _18148 = asfloat(_18119);
                        float _18150 = asfloat(_18121);
                        uint _18152 = 0u;
                        uint _18154 = _18098;
                        uint _18156 = _18015;
                        uint _18153;
                        uint _18155;
                        uint _18157;
                        bool _18183;
                        for (;;)
                        {
                            uint _18158 = WaveReadLaneFirst(_14781);
                            uint _18159 = WaveReadLaneFirst(_14782);
                            uint _18160 = WaveReadLaneFirst(_14783);
                            uint _18161 = WaveReadLaneFirst(_14784);
                            bool _18166 = (uint64_t(_18158) | (uint64_t(_18159) << 32ull)) == _15054;
                            bool _18171 = (uint64_t(_18160) | (uint64_t(_18161) << 32ull)) == _15063;
                            bool _18172 = _18171 && _18166;
                            float4 _18174 = heap_Texture2D_float4(_15075).SampleLevel(heap_sampler(_15078), float2(_18115, _18114), 0.0f);
                            _18155 = _18172 ? asuint(_18174.x) : _18154;
                            _18157 = _18172 ? asuint(_18174.y) : _18156;
                            _18153 = _18152 + 1u;
                            _18183 = (_18171 ? (!_18166) : true) && (_18153 < 1048576u);
                            if (_18183)
                            {
                                _18152 = _18153;
                                _18154 = _18155;
                                _18156 = _18157;
                                continue;
                            }
                            else
                            {
                                break;
                            }
                        }
                        bool _18185 = 9.9999997473787516355514526367188e-05f < _18026;
                        uint _18186 = (_11213 >> 6u) & 28u;
                        precise float _18187 = _17980 * _18080;
                        bool _18189 = _18080 == 0.0f;
                        uint _18198 = ((_18186 + 32260u) - 32260u) >> 2u;
                        uint _18204 = ((_18186 + 32292u) - 32260u) >> 2u;
                        uint _18210 = ((_18186 + 32324u) - 32260u) >> 2u;
                        uint _18216 = ((_18186 + 32356u) - 32260u) >> 2u;
                        precise float _18221 = _17974 * _18080;
                        precise float _18227 = asfloat(_18155) - _18148;
                        precise float _18228 = _18227 * 2.0f;
                        precise float _18230 = _18013 * _18080;
                        precise float _18236 = asfloat(_18157) - _18150;
                        precise float _18237 = _18236 * 2.0f;
                        float2 _18241 = spvUnpackHalf2x16(_17850);
                        float _18242 = _18241.x;
                        precise float _18243 = (-0.0f) - _18242;
                        precise float _18252 = _18107 * _18107;
                        float _18253 = mad(_18228, _18113, mad(_18148, 2.0f, -1.0f));
                        float _18254 = asfloat(_18185 ? asuint(((_17980 == 0.0f) || _18189) ? 0.0f : _18187) : 0u);
                        precise float _18255 = _17877 * _18254;
                        bool _18256 = _17877 == 0.0f;
                        bool _18257 = _18254 == 0.0f;
                        precise float _18261 = _18046 * _18254;
                        bool _18262 = _18046 == 0.0f;
                        float _18265 = mad(_18113, mad(spvUnpackHalf2x16(_17850 >> 16u).x, 1.0f, _18243), _18242);
                        precise float _18267 = 1.0f / ((((953267991u | _11285) & 2147483647u) == 0u) ? asfloat(953267991u & _11285) : max(9.9999997473787516355514526367188e-05f, _11284));
                        float _18268 = asfloat(_18185 ? asuint(((_17974 == 0.0f) || _18189) ? 0.0f : _18221) : 0u);
                        float _18271 = mad(_18237, _18113, mad(_18150, 2.0f, -1.0f));
                        precise float _18272 = _17859 * _18113;
                        float _18276 = _18272;
                        float _18279 = mad(_18252, asfloat(_102[(_18216 > 78u) ? 78u : _18216]), asfloat(_102[(_18210 > 78u) ? 78u : _18210]));
                        precise float _18280 = _18253 * _18265;
                        bool _18282 = _18265 == 0.0f;
                        float _18285 = asfloat(_18185 ? asuint(((_18013 == 0.0f) || _18189) ? 0.0f : _18230) : 0u);
                        precise float _18287 = _18271 * _18265;
                        precise float _18292 = _18279 * _18107;
                        float _18296 = _18292;
                        precise float _18297 = _18252 * _18252;
                        float _18298 = mad(mad(_17886, _18285, mad(_17868, _18268, (_18256 || _18257) ? 0.0f : _18255)), _18276, _18280);
                        float _18299 = asfloat(_102[(_18198 > 78u) ? 78u : _18198]);
                        precise float _18300 = _18299 * _18252;
                        float _18305 = mad(mad(_18055, _18285, mad(_18037, _18268, (_18262 || _18257) ? 0.0f : _18261)), _18276, ((_18271 == 0.0f) || _18282) ? 0.0f : _18287);
                        precise float _18306 = _18296 * _18267;
                        float _18310 = ((_18296 == 0.0f) || (_18267 == 0.0f)) ? 0.0f : _18306;
                        precise float _18311 = _18046 * _17886;
                        bool _18312 = _17886 == 0.0f;
                        precise float _18315 = _18055 * _17868;
                        bool _18316 = _18055 == 0.0f;
                        bool _18317 = _17868 == 0.0f;
                        float _18321 = mad(asfloat(_102[(_18204 > 78u) ? 78u : _18204]), _18297, _18300);
                        precise float _18322 = _18037 * _17877;
                        bool _18323 = _18037 == 0.0f;
                        precise float _18326 = _18310 * _18298;
                        bool _18327 = _18310 == 0.0f;
                        bool _18328 = _18298 == 0.0f;
                        float _18330 = (_18327 || _18328) ? 0.0f : _18326;
                        precise float _18331 = _18310 * _18305;
                        bool _18332 = _18305 == 0.0f;
                        float _18334 = (_18327 || _18332) ? 0.0f : _18331;
                        precise float _18335 = (-0.0f) - (_18311);
                        float _18336 = mad(_18055, _17877, _18335);
                        precise float _18337 = _18321 * _18298;
                        bool _18338 = _18321 == 0.0f;
                        float _18340 = (_18338 || _18328) ? 0.0f : _18337;
                        precise float _18341 = _18321 * _18305;
                        float _18343 = (_18338 || _18332) ? 0.0f : _18341;
                        float _18344 = mad(_18330, _18330, 1.0f);
                        precise float _18345 = 1.0f / _18330;
                        float _18346 = mad(_18334, _18334, 1.0f);
                        precise float _18349 = (-0.0f) - (_18315);
                        float _18350 = mad(_18037, _17886, _18349);
                        precise float _18351 = (-0.0f) - (_18322);
                        float _18352 = mad(_18046, _17868, _18351);
                        precise float _18354 = _17868 * _18340;
                        bool _18355 = _18340 == 0.0f;
                        precise float _18358 = _17877 * _18340;
                        precise float _18361 = _18037 * _18343;
                        bool _18362 = _18343 == 0.0f;
                        precise float _18366 = _18340 * _18345;
                        float _18369 = (_18355 || (_18345 == 0.0f)) ? 0.0f : _18366;
                        precise float _18370 = _17886 * _18340;
                        precise float _18373 = 1.0f / _18334;
                        precise float _18374 = (-1.0f) + sqrt(_18344);
                        precise float _18375 = (-1.0f) + sqrt(_18346);
                        precise float _18376 = _18369 * _18374;
                        float _18382 = rsqrt(_18344);
                        precise float _18383 = _18046 * _18343;
                        precise float _18386 = _18343 * _18373;
                        float _18389 = (_18362 || (_18373 == 0.0f)) ? 0.0f : _18386;
                        precise float _18393 = _18055 * _18343;
                        float _18396 = rsqrt(_18346);
                        precise float _18397 = _18389 * _18375;
                        float _18403 = asfloat((0.001000000047497451305389404296875f < abs(_18330)) ? asuint(((_18369 == 0.0f) || (_18374 == 0.0f)) ? 0.0f : _18376) : 0u);
                        precise float _18404 = (-0.0f) - ((_18312 || _18355) ? 0.0f : _18370);
                        float _18405 = mad(_18403, _18352, _18404);
                        precise float _18406 = (-0.0f) - ((_18317 || _18355) ? 0.0f : _18354);
                        float _18407 = mad(_18403, _18336, _18406);
                        precise float _18408 = (-0.0f) - ((_18256 || _18355) ? 0.0f : _18358);
                        float _18409 = mad(_18403, _18350, _18408);
                        precise float _18411 = _18405 * _18382;
                        bool _18413 = _18382 == 0.0f;
                        float _18416 = asfloat((0.001000000047497451305389404296875f < abs(_18334)) ? asuint(((_18389 == 0.0f) || (_18375 == 0.0f)) ? 0.0f : _18397) : 0u);
                        precise float _18417 = (-0.0f) - ((_18323 || _18362) ? 0.0f : _18361);
                        precise float _18419 = (-0.0f) - ((_18262 || _18362) ? 0.0f : _18383);
                        precise float _18421 = (-0.0f) - ((_18316 || _18362) ? 0.0f : _18393);
                        precise float _18423 = _18409 * _18382;
                        precise float _18427 = _18407 * _18382;
                        float _18430 = ((_18407 == 0.0f) || _18413) ? 0.0f : _18427;
                        precise float _18432 = (-0.0f) - mad(_18416, _18352, _18421);
                        precise float _18433 = (-0.0f) - (((_18405 == 0.0f) || _18413) ? 0.0f : _18411);
                        float _18434 = mad(_18432, _18396, _18433);
                        precise float _18435 = (-0.0f) - mad(_18416, _18350, _18419);
                        precise float _18436 = (-0.0f) - (((_18409 == 0.0f) || _18413) ? 0.0f : _18423);
                        float _18437 = mad(_18435, _18396, _18436);
                        precise float _18438 = (-0.0f) - mad(_18416, _18336, _18417);
                        precise float _18439 = (-0.0f) - _18430;
                        float _18440 = mad(_18438, _18396, _18439);
                        precise float _18441 = _15420 - _18434;
                        precise float _18442 = _15414 - _18437;
                        precise float _18443 = _15417 - _18440;
                        _18450 = asuint(mad(_18441, _15007, _18434));
                        _18451 = asuint(mad(_18442, _15007, _18437));
                        _18452 = asuint(mad(_18443, _15007, _18440));
                        _18453 = asuint(_18430);
                    }
                    else
                    {
                        _18450 = asuint(_15420);
                        _18451 = asuint(_15414);
                        _18452 = asuint(_15417);
                        _18453 = asuint(_13836);
                    }
                    uint _18461 = (12616645u * ((asuint(_13922) << 8u) >> 8u)) + 1013904223u;
                    uint _18465 = (((_1128 << 8u) >> 8u) * 12616645u) + 1013904223u;
                    precise float _18466 = _13860 * _13860;
                    float _18467 = asfloat(_1129);
                    float _18468 = mad(_3012, _18467, _14932);
                    uint _18472 = (_18465 << 8u) >> 8u;
                    uint _18474 = (((_18461 << 8u) >> 8u) * _18472) + ((12616645u * ((asuint(_13907) << 8u) >> 8u)) + 1013904223u);
                    uint _18477 = (_18474 << 8u) >> 8u;
                    uint _18479 = (_18477 * _18472) + _18461;
                    float _18481 = mad(_13855, _13855, mad(_13850, _13850, _18466));
                    uint _18482 = asuint(_18481);
                    uint _18486 = (_18477 * ((_18479 << 8u) >> 8u)) + _18465;
                    uint _18490 = (_18479 >> 12u) ^ _18479;
                    uint _18491 = (_18486 >> 12u) ^ _18486;
                    uint _18495 = (_18491 << 8u) >> 8u;
                    uint _18497 = (((_18490 << 8u) >> 8u) * _18495) + ((_18474 >> 12u) ^ _18474);
                    uint _18499 = (_18497 << 8u) >> 8u;
                    uint _18501 = (_18499 * _18495) + _18490;
                    uint _18505 = (_18501 << 8u) >> 8u;
                    uint _18509 = (12616645u * _18505) + 1013904223u;
                    uint _18515 = (12616645u * ((((_18499 * _18505) + _18491) << 8u) >> 8u)) + 1013904223u;
                    float _18516 = float(16777215u & _18497);
                    float _18517 = float(16777215u & _18501);
                    uint _18521 = (_18515 << 8u) >> 8u;
                    uint _18523 = (((_18509 << 8u) >> 8u) * _18521) + ((12616645u * _18499) + 1013904223u);
                    uint _18525 = (_18523 << 8u) >> 8u;
                    uint _18527 = (_18525 * _18521) + _18509;
                    uint _18532 = (_18525 * ((_18527 << 8u) >> 8u)) + _18515;
                    precise float _18535 = 5.9604644775390625e-08f * _18517;
                    float _18537 = _18535;
                    uint _18538 = _18532 >> 12u;
                    uint _18539 = (_18527 >> 12u) ^ _18527;
                    precise float _18540 = 0.00999999977648258209228515625f * _2901;
                    float _18542 = _18540;
                    precise float _18544 = _18542 * _18468;
                    bool _18546 = _18468 == 0.0f;
                    float _18548 = _18544;
                    uint _18549 = asuint(_18548);
                    uint _18553 = ((_18538 ^ _18532) << 8u) >> 8u;
                    uint _18555 = (((_18539 << 8u) >> 8u) * _18553) + ((_18523 >> 12u) ^ _18523);
                    float _18564 = mad(1.1920928955078125e-07f, float(16777215u & _18555), -1.0f);
                    float _18565 = mad(1.1920928955078125e-07f, float(16777215u & ((((_18555 << 8u) >> 8u) * _18553) + _18539)), -1.0f);
                    precise float _18566 = _18565 * _18565;
                    float _18568 = rsqrt(mad(_18564, _18564, _18566));
                    precise float _18569 = 0.00999999977648258209228515625f * _2900;
                    float _18571 = _18569;
                    precise float _18572 = _18571 * _18468;
                    float _18575 = _18572;
                    uint _18576 = asuint(_18575);
                    precise float _18577 = 5.9604644775390625e-08f * _18516;
                    float _18579 = _18577;
                    precise float _18580 = _18564 * _18568;
                    bool _18582 = _18568 == 0.0f;
                    float _18584 = ((_18564 == 0.0f) || _18582) ? 0.0f : _18580;
                    precise float _18585 = _18565 * _18568;
                    float _18588 = ((_18565 == 0.0f) || _18582) ? 0.0f : _18585;
                    uint _18589 = asuint(_18588);
                    float _18591 = mad(_18584, _18575, _18579);
                    float _18592 = mad(_18588, _18575, _18537);
                    float _18593 = mad(_18584, _18548, _18579);
                    float _18594 = mad(_18588, _18548, _18537);
                    uint _18595 = 0u;
                    uint _18597 = _18549;
                    uint _18599 = _18589;
                    uint _18601 = _18482;
                    uint _18596;
                    uint _18598;
                    uint _18600;
                    uint _18602;
                    bool _18630;
                    for (;;)
                    {
                        uint _18603 = WaveReadLaneFirst(_14781);
                        uint _18604 = WaveReadLaneFirst(_14782);
                        uint _18605 = WaveReadLaneFirst(_14783);
                        uint _18606 = WaveReadLaneFirst(_14784);
                        bool _18611 = (uint64_t(_18603) | (uint64_t(_18604) << 32ull)) == _15054;
                        bool _18616 = (uint64_t(_18605) | (uint64_t(_18606) << 32ull)) == _15063;
                        bool _18617 = _18616 && _18611;
                        float4 _18619 = heap_Texture2D_float4(_15075).SampleLevel(heap_sampler(_15078), float2(_18591, _18592), 0.0f);
                        _18598 = _18617 ? asuint(_18619.x) : _18597;
                        _18600 = _18617 ? asuint(_18619.y) : _18599;
                        _18602 = _18617 ? asuint(_18619.z) : _18601;
                        _18596 = _18595 + 1u;
                        _18630 = (_18616 ? (!_18611) : true) && (_18596 < 1048576u);
                        if (_18630)
                        {
                            _18595 = _18596;
                            _18597 = _18598;
                            _18599 = _18600;
                            _18601 = _18602;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    float _18631 = asfloat(_18598);
                    float _18633 = asfloat(_18600);
                    float _18635 = asfloat(_18602);
                    uint _18637 = 0u;
                    uint _18639 = _18576;
                    uint _18641 = _18538;
                    uint _18643 = _18453;
                    uint _18638;
                    uint _18640;
                    uint _18642;
                    uint _18644;
                    bool _18672;
                    for (;;)
                    {
                        uint _18645 = WaveReadLaneFirst(_14781);
                        uint _18646 = WaveReadLaneFirst(_14782);
                        uint _18647 = WaveReadLaneFirst(_14783);
                        uint _18648 = WaveReadLaneFirst(_14784);
                        bool _18653 = (uint64_t(_18645) | (uint64_t(_18646) << 32ull)) == _15054;
                        bool _18658 = (uint64_t(_18647) | (uint64_t(_18648) << 32ull)) == _15063;
                        bool _18659 = _18658 && _18653;
                        float4 _18661 = heap_Texture2D_float4(_15075).SampleLevel(heap_sampler(_15078), float2(_18593, _18594), 0.0f);
                        _18640 = _18659 ? asuint(_18661.x) : _18639;
                        _18642 = _18659 ? asuint(_18661.y) : _18641;
                        _18644 = _18659 ? asuint(_18661.z) : _18643;
                        _18638 = _18637 + 1u;
                        _18672 = (_18658 ? (!_18653) : true) && (_18638 < 1048576u);
                        if (_18672)
                        {
                            _18637 = _18638;
                            _18639 = _18640;
                            _18641 = _18642;
                            _18643 = _18644;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    precise float _18673 = _2899 - _2898;
                    precise float _18674 = sqrt(_18481) - _2898;
                    precise float _18675 = 1.0f / _18673;
                    uint _18676 = asuint(_18675);
                    precise float _18677 = _18674 * _18675;
                    float _18682 = clamp(((_18674 == 0.0f) || (_18675 == 0.0f)) ? 0.0f : _18677, 0.0f, 1.0f);
                    uint _18683 = 0u;
                    uint _18685 = _18676;
                    uint _18684;
                    uint _18686;
                    bool _18709;
                    for (;;)
                    {
                        uint _18687 = WaveReadLaneFirst(_14777);
                        uint _18688 = WaveReadLaneFirst(_14778);
                        uint _18689 = WaveReadLaneFirst(_14779);
                        uint _18690 = WaveReadLaneFirst(_14780);
                        bool _18695 = (uint64_t(_18687) | (uint64_t(_18688) << 32ull)) == _14966;
                        bool _18700 = (uint64_t(_18689) | (uint64_t(_18690) << 32ull)) == _14975;
                        _18686 = (_18700 && _18695) ? asuint(heap_Texture1D_float4(_14987).SampleLevel(heap_sampler(_14990), _18682, 0.0f).y) : _18685;
                        _18684 = _18683 + 1u;
                        _18709 = (_18700 ? (!_18695) : true) && (_18684 < 1048576u);
                        if (_18709)
                        {
                            _18683 = _18684;
                            _18685 = _18686;
                            continue;
                        }
                        else
                        {
                            break;
                        }
                    }
                    float _18710 = asfloat(_18686);
                    precise float _18711 = _18710 * _15007;
                    float _18716 = clamp(((_18710 == 0.0f) || (_15007 == 0.0f)) ? 0.0f : _18711, 0.0f, 1.0f);
                    precise float _18718 = asfloat(_18642) - _18633;
                    precise float _18719 = _18718 * 2.0f;
                    precise float _18721 = asfloat(_18640) - _18631;
                    precise float _18722 = _18721 * 2.0f;
                    precise float _18723 = 0.00999999977648258209228515625f * _18467;
                    float _18725 = _18723;
                    precise float _18727 = asfloat(_18644) - _18635;
                    precise float _18728 = _18727 * 2.0f;
                    float _18729 = mad(_18716, _18719, mad(_18633, 2.0f, -1.0f));
                    float _18730 = mad(_18716, _18722, mad(_18631, 2.0f, -1.0f));
                    float _18731 = mad(_18716, _18728, mad(_18635, 2.0f, -1.0f));
                    precise float _18732 = _18725 * _18729;
                    bool _18733 = _18725 == 0.0f;
                    float _18736 = _18732;
                    precise float _18737 = _18725 * _18730;
                    float _18740 = _18737;
                    precise float _18741 = _18725 * _18731;
                    float _18744 = (_18733 || (_18731 == 0.0f)) ? 0.0f : _18741;
                    precise float _18745 = _2921 - _2920;
                    precise float _18746 = _2919 - _2918;
                    float _18747 = mad(_18716, _18745, _2920);
                    float _18748 = mad(_18716, _18746, _2918);
                    precise float _18749 = _3011 - _3010;
                    precise float _18750 = _18736 * _18747;
                    float _18754 = _18750;
                    precise float _18755 = _18740 * _18748;
                    float _18759 = _18755;
                    float _18760 = mad(_18716, _18749, _3010);
                    precise float _18767 = _18744 * _18760;
                    float _18771 = ((_18744 == 0.0f) || (_18760 == 0.0f)) ? 0.0f : _18767;
                    _20167 = asuint(mad(_18771, _2342, mad(_18759, _2346, mad(_18754, _2855, asfloat(_18450)))));
                    _20168 = asuint(mad(_18771, _2334, mad(_18759, _2329, mad(_18754, _2851, asfloat(_18451)))));
                    _20169 = asuint(mad(_18771, _2338, mad(_18759, _2325, mad(_18754, _2847, asfloat(_18452)))));
                    _20485 = true;
                }
                else
                {
                    _20167 = _2874;
                    _20168 = _2874;
                    _20169 = _2874;
                    _20485 = false;
                }
                _18781 = _20167;
                _18782 = _20168;
                _18783 = _20169;
                _20479 = _20478;
                _20092 = _20485;
            }
            uint _20099;
            uint _20101;
            uint _20103;
            uint _20105;
            uint _20107;
            uint _20109;
            uint _20111;
            uint _20113;
            uint _20115;
            uint _20117;
            uint _20119;
            uint _20121;
            uint _20123;
            uint _20125;
            uint _20127;
            uint _20129;
            uint _20131;
            uint _20133;
            uint _20135;
            uint _20137;
            uint _20139;
            uint _20141;
            uint _20143;
            uint _20145;
            uint _20147;
            uint _20149;
            uint _20151;
            uint _20153;
            uint _20155;
            uint _20157;
            uint _20159;
            uint _20161;
            uint _20163;
            uint _20165;
            if (_20092)
            {
                precise float _18785 = _2749 + asfloat(_18783);
                precise float _18787 = _2751 + asfloat(_18782);
                precise float _18790 = _2753 + asfloat(_18781);
                precise float _18791 = _18785 * _1497;
                bool _18792 = _18785 == 0.0f;
                precise float _18796 = _10948 * _1451;
                bool _18797 = _10948 == 0.0f;
                bool _18798 = _1451 == 0.0f;
                precise float _18801 = _18785 * _1498;
                precise float _18805 = _10948 * _1452;
                bool _18806 = _1452 == 0.0f;
                precise float _18809 = _2338 * _1451;
                precise float _18813 = _18785 * _1499;
                precise float _18822 = _10948 * _1453;
                bool _18823 = _1453 == 0.0f;
                uint _18827 = (_1344 >> 5u) * 4u;
                uint _18837 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 320u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _18839 = (_18837 >> 31u) != 0u;
                uint _18850 = _18839 ? (_18837 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_18837, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _18851 = _18827 + _18850;
                uint _18854 = min((_18839 ? 606783u : _18837), 999999u);
                precise float _18862 = _2338 * _1452;
                precise float _18865 = _2325 * _1453;
                precise float _18868 = mad(_18790, _1564, mad(_18787, _1519, (_18792 || (_1497 == 0.0f)) ? 0.0f : _18791)) + _1766;
                uint _18872 = min((_1229 + 416u), 2147483584u) >> 2u;
                float4 _18885 = asfloat(heap_ByteAddressBuffer(_1230).Load4(_18872 * 4 + 0));
                float _18886 = _18885.x;
                float _18887 = _18885.y;
                float _18888 = _18885.z;
                float _18889 = _18885.w;
                uint _18892 = min((_1229 + 432u), 2147483584u) >> 2u;
                float4 _18905 = asfloat(heap_ByteAddressBuffer(_1230).Load4(_18892 * 4 + 0));
                uint _18913 = min((_1229 + 448u), 2147483584u) >> 2u;
                float4 _18926 = asfloat(heap_ByteAddressBuffer(_1230).Load4(_18913 * 4 + 0));
                uint _18934 = min((_1229 + 464u), 2147483584u) >> 2u;
                float4 _18947 = asfloat(heap_ByteAddressBuffer(_1230).Load4(_18934 * 4 + 0));
                uint _18954 = min((_1229 + 352u), 2147483584u) >> 2u;
                float4 _18967 = asfloat(heap_ByteAddressBuffer(_1230).Load4(_18954 * 4 + 0));
                float _18968 = _18967.x;
                float _18969 = _18967.y;
                float _18970 = _18967.z;
                float _18971 = _18967.w;
                uint _18975 = min((_1229 + 368u), 2147483584u) >> 2u;
                float4 _18988 = asfloat(heap_ByteAddressBuffer(_1230).Load4(_18975 * 4 + 0));
                uint _18995 = min((_1229 + 384u), 2147483584u) >> 2u;
                float4 _19008 = asfloat(heap_ByteAddressBuffer(_1230).Load4(_18995 * 4 + 0));
                uint _19015 = min((_1229 + 400u), 2147483584u) >> 2u;
                float4 _19028 = asfloat(heap_ByteAddressBuffer(_1230).Load4(_19015 * 4 + 0));
                uint _19034 = min(_1229, 2147483584u) >> 2u;
                float3 _19044 = asfloat(heap_ByteAddressBuffer(_1230).Load3(_19034 * 4 + 0));
                float _19045 = _19044.x;
                float _19046 = _19044.y;
                float _19047 = _19044.z;
                uint _19050 = min((_1229 + 16u), 2147483584u) >> 2u;
                float3 _19060 = asfloat(heap_ByteAddressBuffer(_1230).Load3(_19050 * 4 + 0));
                uint _19066 = min((_1229 + 32u), 2147483584u) >> 2u;
                float3 _19076 = asfloat(heap_ByteAddressBuffer(_1230).Load3(_19066 * 4 + 0));
                uint _19082 = min((_1229 + 48u), 2147483584u) >> 2u;
                float3 _19092 = asfloat(heap_ByteAddressBuffer(_1230).Load3(_19082 * 4 + 0));
                precise float _19096 = _2325 * _1451;
                precise float _19100 = _2338 * _1453;
                precise float _19103 = _2325 * _1452;
                precise float _19111 = mad(_10950, _1542, mad(_10952, _1429, (_18797 || _18798) ? 0.0f : _18796)) + _1763;
                precise float _19115 = mad(_18790, _1565, mad(_18787, _1520, (_18792 || (_1498 == 0.0f)) ? 0.0f : _18801)) + _1767;
                precise float _19119 = mad(_10950, _1543, mad(_10952, _1430, (_18797 || _18806) ? 0.0f : _18805)) + _1765;
                precise float _19121 = _18887 * _18868;
                bool _19123 = _18868 == 0.0f;
                precise float _19126 = _18886 * _18868;
                precise float _19130 = _18888 * _18868;
                precise float _19134 = _18968 * _19111;
                bool _19136 = _19111 == 0.0f;
                precise float _19139 = _18969 * _19111;
                precise float _19143 = _18970 * _19111;
                precise float _19147 = _18971 * _19111;
                precise float _19151 = _18889 * _18868;
                precise float _19155 = mad(_18790, _1566, mad(_18787, _1521, (_18792 || (_1499 == 0.0f)) ? 0.0f : _18813)) + _1762;
                uint _19165 = asuint(asfloat(table_lists.Load<uint>((min((((_144 + 224u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                bool _19167 = (_19165 >> 31u) != 0u;
                uint _19170 = min((_19167 ? 606783u : _19165), 999999u);
                uint _19180 = _19167 ? (_19165 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_19165, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
                uint _19181 = 68u + _19180;
                float _19188 = asfloat(heap_ByteAddressBuffer(_19170).Load<uint>((min(((_19181 < _19180) ? 68u : _19181), 2147483584u) >> 2u) * 4 + 0));
                uint _19189 = 72u + _19180;
                float _19196 = asfloat(heap_ByteAddressBuffer(_19170).Load<uint>((min(((_19189 < _19180) ? 72u : _19189), 2147483584u) >> 2u) * 4 + 0));
                float _19197 = mad(_2342, _1543, mad(_2334, _1430, _18862));
                float _19199 = mad(_2346, _1544, mad(_2329, _1431, (_2823 || _18823) ? 0.0f : _18865));
                float _19205 = mad(_2342, _1544, mad(_2334, _1431, _19100));
                precise float _19207 = _19046 * _19111;
                float _19211 = mad(_2346, _1543, mad(_2329, _1430, (_2823 || _18806) ? 0.0f : _19103));
                precise float _19213 = _19045 * _19111;
                float _19217 = mad(_2342, _1542, mad(_2334, _1429, _18809));
                float _19219 = mad(_2346, _1542, mad(_2329, _1429, (_2823 || _18798) ? 0.0f : _19096));
                precise float _19221 = mad(_10950, _1544, mad(_10952, _1431, (_18797 || _18823) ? 0.0f : _18822)) + _1761;
                precise float _19223 = _19047 * _19111;
                precise float _19231 = _19199 * _19197;
                uint _19237 = 1u << (_1288 & 31u);
                precise float _19239 = _19211 * _19217;
                precise float _19250 = _19219 * _19205;
                precise float _19257 = (-0.0f) - (((_19199 == 0.0f) || (_19197 == 0.0f)) ? 0.0f : _19231);
                float _19258 = mad(_19211, _19205, _19257);
                precise float _19262 = _18947.y + mad(_18926.y, _19155, mad(_18905.y, _19115, ((_18887 == 0.0f) || _19123) ? 0.0f : _19121));
                precise float _19265 = (-0.0f) - (((_19219 == 0.0f) || (_19205 == 0.0f)) ? 0.0f : _19250);
                float _19266 = mad(_19199, _19217, _19265);
                precise float _19268 = (-0.5f) * _19262;
                float _19270 = _19268;
                precise float _19271 = (-0.0f) - (((_19211 == 0.0f) || (_19217 == 0.0f)) ? 0.0f : _19239);
                float _19272 = mad(_19219, _19197, _19271);
                precise float _19273 = _19028.x + mad(_19008.x, _19221, mad(_18988.x, _19119, ((_18968 == 0.0f) || _19136) ? 0.0f : _19134));
                precise float _19276 = mad(_18926.x, _19155, mad(_18905.x, _19115, ((_18886 == 0.0f) || _19123) ? 0.0f : _19126)) + _18947.x;
                precise float _19277 = _19276 * 0.5f;
                precise float _19279 = _19028.y + mad(_19008.y, _19221, mad(_18988.y, _19119, ((_18969 == 0.0f) || _19136) ? 0.0f : _19139));
                precise float _19281 = _19028.z + mad(_19008.z, _19221, mad(_18988.z, _19119, ((_18970 == 0.0f) || _19136) ? 0.0f : _19143));
                precise float _19283 = _19028.w + mad(_19008.w, _19221, mad(_18988.w, _19119, ((_18971 == 0.0f) || _19136) ? 0.0f : _19147));
                precise float _19285 = _19258 * _2842;
                precise float _19290 = _19272 * _2842;
                precise float _19295 = _19266 * _2842;
                precise float _19300 = _19092.x + mad(_19076.x, _19221, mad(_19060.x, _19119, ((_19045 == 0.0f) || _19136) ? 0.0f : _19213));
                precise float _19302 = _19092.y + mad(_19076.y, _19221, mad(_19060.y, _19119, ((_19046 == 0.0f) || _19136) ? 0.0f : _19207));
                float _19304 = asfloat((1u == (1u & (_1577 >> 31u))) ? asuint(_1744) : 1065353216u);
                precise float _19305 = _19304 * _1157;
                precise float _19311 = _19092.z + mad(_19076.z, _19221, mad(_19060.z, _19119, ((_19047 == 0.0f) || _19136) ? 0.0f : _19223));
                precise float _19313 = _18947.z + mad(_18926.z, _19155, mad(_18905.z, _19115, ((_18888 == 0.0f) || _19123) ? 0.0f : _19130));
                precise float _19315 = _18947.w + mad(_18926.w, _19155, mad(_18905.w, _19115, ((_18889 == 0.0f) || _19123) ? 0.0f : _19151));
                precise float _19317 = _19196 * _19270;
                precise float _19324 = _19188 * _19277;
                bool _19330 = 0u != (asuint(asfloat(heap_ByteAddressBuffer(_18854).Load<uint>((min(((_18851 < _18850) ? _18827 : _18851), 2147483584u) >> 2u) * 4 + 0))) & _19237);
                _20099 = _1208;
                _20101 = _1209;
                _20103 = 1065353216u;
                _20105 = 1065353216u;
                _20107 = asuint(_19217);
                _20109 = asuint(_19197);
                _20111 = asuint(_19205);
                _20113 = asuint(_1588);
                _20115 = asuint(_1742);
                _20117 = asuint(_1752);
                _20119 = asuint(_1750);
                _20121 = asuint(_19305);
                _20123 = _19237;
                _20125 = ((_2754 << 16u) & 16711680u) | _1344;
                _20127 = asuint(((_19258 == 0.0f) || _2845) ? 0.0f : _19285);
                _20129 = asuint(((_19266 == 0.0f) || _2845) ? 0.0f : _19295);
                _20131 = asuint(((_19272 == 0.0f) || _2845) ? 0.0f : _19290);
                _20133 = asuint(_19219);
                _20135 = asuint(_19211);
                _20137 = asuint(_19199);
                _20139 = asuint(_19111);
                _20141 = asuint(_19119);
                _20143 = asuint(_19221);
                _20145 = asuint(_19300);
                _20147 = asuint(_19302);
                _20149 = asuint(_19311);
                _20151 = asuint(((_19188 == 0.0f) || (_19277 == 0.0f)) ? 0.0f : _19324);
                _20153 = asuint(((_19196 == 0.0f) || (_19270 == 0.0f)) ? 0.0f : _19317);
                _20155 = asuint(_19313);
                _20157 = asuint(_19315);
                _20159 = _19330 ? 0u : asuint(_19273);
                _20161 = _19330 ? 0u : asuint(_19279);
                _20163 = _19330 ? 0u : asuint(_19281);
                _20165 = _19330 ? 1065353216u : asuint(_19283);
            }
            else
            {
                _20099 = _2874;
                _20101 = _2874;
                _20103 = _2874;
                _20105 = _2874;
                _20107 = _2874;
                _20109 = _2874;
                _20111 = _2874;
                _20113 = _2874;
                _20115 = _2874;
                _20117 = _2874;
                _20119 = _2874;
                _20121 = _2874;
                _20123 = _2874;
                _20125 = _2874;
                _20127 = _2874;
                _20129 = _2874;
                _20131 = _2874;
                _20133 = _2874;
                _20135 = _2874;
                _20137 = _2874;
                _20139 = _2874;
                _20141 = _2874;
                _20143 = _2874;
                _20145 = _2874;
                _20147 = _2874;
                _20149 = _2874;
                _20151 = _2874;
                _20153 = _2874;
                _20155 = _2874;
                _20157 = _2874;
                _20159 = _2874;
                _20161 = _2874;
                _20163 = _2874;
                _20165 = _2874;
            }
            _20100 = _20099;
            _20102 = _20101;
            _20104 = _20103;
            _20106 = _20105;
            _20108 = _20107;
            _20110 = _20109;
            _20112 = _20111;
            _20114 = _20113;
            _20116 = _20115;
            _20118 = _20117;
            _20120 = _20119;
            _20122 = _20121;
            _20124 = _20123;
            _20126 = _20125;
            _20128 = _20127;
            _20130 = _20129;
            _20132 = _20131;
            _20134 = _20133;
            _20136 = _20135;
            _20138 = _20137;
            _20140 = _20139;
            _20142 = _20141;
            _20144 = _20143;
            _20146 = _20145;
            _20148 = _20147;
            _20150 = _20149;
            _20152 = _20151;
            _20154 = _20153;
            _20156 = _20155;
            _20158 = _20157;
            _20160 = _20159;
            _20162 = _20161;
            _20164 = _20163;
            _20166 = _20165;
            _20082 = _20479;
        }
        else
        {
            _20100 = _2874;
            _20102 = _2874;
            _20104 = _2874;
            _20106 = _2874;
            _20108 = _2874;
            _20110 = _2874;
            _20112 = _2874;
            _20114 = _2874;
            _20116 = _2874;
            _20118 = _2874;
            _20120 = _2874;
            _20122 = _2874;
            _20124 = _2874;
            _20126 = _2874;
            _20128 = _2874;
            _20130 = _2874;
            _20132 = _2874;
            _20134 = _2874;
            _20136 = _2874;
            _20138 = _2874;
            _20140 = _2874;
            _20142 = _2874;
            _20144 = _2874;
            _20146 = _2874;
            _20148 = _2874;
            _20150 = _2874;
            _20152 = _2874;
            _20154 = _2874;
            _20156 = _2874;
            _20158 = _2874;
            _20160 = _2874;
            _20162 = _2874;
            _20164 = _2874;
            _20166 = _2874;
            _20082 = _20476;
        }
        if (_20082)
        {
            return;
        }
        _19335 = _20100;
        _19336 = _20102;
        _19337 = _20104;
        _19338 = _20106;
        _19339 = _20108;
        _19340 = _20110;
        _19341 = _20112;
        _19342 = _20114;
        _19343 = _20116;
        _19344 = _20118;
        _19345 = _20120;
        _19346 = _20122;
        _19347 = _20124;
        _19348 = _20126;
        _19349 = _20128;
        _19350 = _20130;
        _19351 = _20132;
        _19352 = _20134;
        _19353 = _20136;
        _19354 = _20138;
        _19355 = _20140;
        _19356 = _20142;
        _19357 = _20144;
        _19358 = _20146;
        _19359 = _20148;
        _19360 = _20150;
        _19361 = _20152;
        _19362 = _20154;
        _19363 = _20156;
        _19364 = _20158;
        _19365 = _20160;
        _19366 = _20162;
        _19367 = _20164;
        _19368 = _20166;
    }
    else
    {
        _19335 = _403;
        _19336 = _532;
        _19337 = _555;
        _19338 = _526;
        _19339 = 0u;
        _19340 = 0u;
        _19341 = 0u;
        _19342 = 0u;
        _19343 = 0u;
        _19344 = 0u;
        _19345 = 0u;
        _19346 = 0u;
        _19347 = _437;
        _19348 = 0u;
        _19349 = 0u;
        _19350 = 0u;
        _19351 = 0u;
        _19352 = 0u;
        _19353 = 0u;
        _19354 = 0u;
        _19355 = 0u;
        _19356 = 0u;
        _19357 = 0u;
        _19358 = 0u;
        _19359 = 0u;
        _19360 = 0u;
        _19361 = 0u;
        _19362 = 0u;
        _19363 = 0u;
        _19364 = 0u;
        _19365 = 0u;
        _19366 = 0u;
        _19367 = 0u;
        _19368 = 0u;
    }
    uint _19400;
    if (_182 < _553)
    {
        uint _19372 = ((_554 + (((_510 << 1u) & 65536u) | (_512 >> 16u))) << 2u) + _517;
        uint _19373 = _19372 + _299;
        uint _19381 = asuint(asfloat(heap_ByteAddressBuffer(_289).Load<uint>((min(((_19373 < _299) ? _19372 : _19373), 2147483584u) >> 2u) * 4 + 0)));
        uint _19384 = 7u & 31u;
        uint _19389 = 14u & 31u;
        _19400 = (((127u & _19381) + _552) | ((spvBitfieldUExtract(_19381, _19384, min((7u & 31u), (32u - _19384))) + _552) << 10u)) | ((spvBitfieldUExtract(_19381, _19389, min((7u & 31u), (32u - _19389))) + _552) << 20u);
    }
    else
    {
        _19400 = _19347;
    }
    uint _19409 = WaveReadLaneFirst(uint((128u < _559) || ((128u < _558) || ((_559 == 0u) || (_558 == 0u)))));
    bool _19411 = (1u & _19409) == 1u;
    bool _19431 = _559 > _182;
    if (!(_19431 ? _19411 : true))
    {
        uint _19434 = 10u & 31u;
        uint _19439 = 20u & 31u;
        bool _19448 = _19431 && (!_19411);
        uint _19452 = ((_558 <= (1023u & _19400)) ? _19448 : ((_558 <= spvBitfieldUExtract(_19400, _19439, min((10u & 31u), (32u - _19439)))) ? _19448 : ((_558 <= spvBitfieldUExtract(_19400, _19434, min((10u & 31u), (32u - _19434)))) && _19448))) ? 2147483648u : _19400;
        uint _19454 = _19452 & 1023u;
        uint _19458 = (_19452 >> 10u) & 1023u;
        uint _19462 = (_19452 >> 20u) & 1023u;
        bool _19464 = (((int(_19452) < int(0u)) || (_19454 >= 128u)) || (_19458 >= 128u)) || (_19462 >= 128u);
        gl_PrimitiveTriangleIndicesEXT[gl_LocalInvocationIndex] = uint3(_19464 ? 0u : _19454, _19464 ? 0u : _19458, _19464 ? 0u : _19462);
    }
    if (!((_558 > _182) ? _19411 : true))
    {
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.x = asfloat(_19365);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.y = asfloat(_19366);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.z = asfloat(_19367);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.w = asfloat(_19368);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.x = asfloat(_19335);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.y = asfloat(_19336);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.z = asfloat(_19337);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.w = asfloat(_19338);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_11.x = asfloat(_19358);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_11.y = asfloat(_19359);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_11.z = asfloat(_19360);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.x = asfloat(_19352);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.y = asfloat(_19353);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.z = asfloat(_19354);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_3.x = asfloat(_19349);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_3.y = asfloat(_19350);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_3.z = asfloat(_19351);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.x = asfloat(_19355);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.y = asfloat(_19356);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.z = asfloat(_19357);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.x = asfloat(_19343);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.y = asfloat(_19344);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.z = asfloat(_19345);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_1.w = asfloat(_19346);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.x = asfloat(_19339);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.y = asfloat(_19340);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.z = asfloat(_19341);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].COLOR_3 = asfloat(_19342);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.x = asfloat(_19361);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.y = asfloat(_19362);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.z = asfloat(_19363);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.w = asfloat(_19364);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_5 = _19348;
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
