// build: -HV 2018
// df4b2c7798c14c90, mesh: a mesh program of the scene's main draw into three targets and depth (paired with pixel d9fcb8a4425fc59b); among the costliest programs of a frame by the card's own timing.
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
//   operand that makes the product 0). 163 of 608 sites plain.
// - The program tells the card its own vertex and triangle counts, known before any vertex is worked on, in
//   place of the declared 128 and 128 with the rest of the triangles empty: the card neither sets up nor
//   stores the outputs a small meshlet does not have.
// - Words that stand side by side in a view come in one read of two to four, where the first of them was read; what
//   a loop reads at an address no turn changes is read once before it.
// - `precise` stays: the positions come out exactly as the title's other programs that draw the same
//   vertices make them.
//
// Every name is a number of the decompile. VICIOUS_SHADER_REPLACE_OFF=df4b2c7798c14c90 runs the translation
// instead.

#include "upper_product.hlsli"
ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);
ByteAddressBuffer root_t3 : register(t3, space1);
#define USER_ZERO 17
#include "user_rows.hlsli"
SamplerState s0 : register(s0, space0);

// The views the code takes from the view heap by index, typed as the translation's handles.
Buffer<float4> heap_Buffer_float4(uint i) { Buffer<float4> r = ResourceDescriptorHeap[i]; return r; }
ByteAddressBuffer heap_ByteAddressBuffer(uint i) { ByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }
Texture1D<float4> heap_Texture1D_float4(uint i) { Texture1D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_Texture2D_float4(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture3D<float4> heap_Texture3D_float4(uint i) { Texture3D<float4> r = ResourceDescriptorHeap[i]; return r; }
// A byte's place in a view that begins at `base`: a sum past the end of 32 bits leaves the offset alone.
uint in_view(uint offset, uint base) { return min(max(offset, offset + base), 2147483584u) & ~3u; }
// The word of a table's list for the entry `words` past the table's first.
uint in_list(uint table, uint bytes) { return min(((table >> 5u) << 2u) + bytes, 2147483584u) & ~3u; }
SamplerState heap_sampler(uint i) { SamplerState r = SamplerDescriptorHeap[i]; return r; }

static uint _4217;


static uint3 gl_WorkGroupID;
static uint gl_LocalInvocationIndex;
struct SPIRV_Cross_Input
{
    uint3 gl_WorkGroupID : SV_GroupID;
    uint gl_LocalInvocationIndex : SV_GroupIndex;
};

struct gl_MeshPerVertexEXT
{
    float gl_ClipDistance[1] : SV_ClipDistance0;
    float4 gl_Position : SV_Position0;
    nointerpolation uint4 TEXCOORD : TEXCOORD0;
    float4 TEXCOORD_1 : TEXCOORD1;
    float4 TEXCOORD_2 : TEXCOORD2;
    float2 TEXCOORD_4 : TEXCOORD4;
    float2 TEXCOORD_5 : TEXCOORD5;
    float3 TEXCOORD_6 : TEXCOORD6;
    float TEXCOORD_7 : TEXCOORD7;
};

uint2 spvTextureSize(Texture2D<float4> Tex, uint Level, out uint Param)
{
    uint2 ret;
    Tex.GetDimensions(Level, ret.x, ret.y, Param);
    return ret;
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

void mesh_main(inout uint3 gl_PrimitiveTriangleIndicesEXT[128], inout gl_MeshPerVertexEXT gl_MeshVerticesEXT[128])
{
    uint4 _118 = user_row(2u);
    uint _119 = _118.y;
    uint _120 = gl_LocalInvocationIndex & 63u;
    uint _133 = 24u & 31u;
    uint _140 = (_120 < 32u) ? 0u : (_120 - 32u);
    uint _148 = (gl_WorkGroupID.x * 128u) >> 7u;
    uint4 _152 = user_row(3u);
    uint _153 = _152.y;
    uint _154 = _153 >> 29u;
    uint _157 = (spvBitfieldUExtract((gl_LocalInvocationIndex >> 6u) << 24u, _133, min((4u & 31u), (32u - _133))) << 6u) + (countbits((_140 >= 32u) ? 4294967295u : ((1u << (_140 & 31u)) - 1u)) + countbits((_120 >= 32u) ? 4294967295u : ((1u << (_120 & 31u)) - 1u)));
    const uint4 w1 = table_lists.Load4(in_list(_119, 4u));
    uint _175 = asuint(asfloat(w1.z));
    bool _177 = (_175 >> 31u) != 0u;
    uint _181 = min((_177 ? 606783u : _175), 999999u);
    uint _199 = _177 ? (_175 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_175, 2097151u) << 2u)));
    uint _205 = asuint(asfloat(heap_ByteAddressBuffer(_181).Load<uint>(_199 + 0u)));
    uint _214 = asuint(asfloat(w1.x));
    bool _216 = (_214 >> 31u) != 0u;
    uint _219 = min((_216 ? 606783u : _214), 999999u);
    uint _229 = _216 ? (_214 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_214, 2097151u) << 2u)));
    uint _230 = 20u + _229;
    uint _240 = asuint(asfloat(heap_ByteAddressBuffer(_219).Load<uint>(_229 + 20u))) * 48u;
    uint _242 = _240 | 8u;
    uint _244 = _240 + 24u;
    uint _245 = _118.x;
    const uint4 w4 = table_lists.Load4(in_list(_245, 344u));
    uint _255 = asuint(asfloat(w4.w));
    bool _257 = (_255 >> 31u) != 0u;
    uint _260 = min((_257 ? 606783u : _255), 999999u);
    uint _270 = _257 ? (_255 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_255, 2097151u) << 2u)));
    uint _271 = _242 + _270;
    uint _280 = _244 + _270;
    bool _289 = _154 == 0u;
    uint _384;
    uint _385;
    uint _386;
    uint _387;
    if (_289)
    {
        _384 = _148;
        _385 = _148;
        _386 = 0u;
        _387 = 0u;
    }
    else
    {
        uint _296 = _148 << (_154 & 31u);
        uint _297 = 12u + _199;
        uint _306 = asuint(asfloat(heap_ByteAddressBuffer(_181).Load<uint>(_199 + 12u)));
        uint _307 = _306 & 127u;
        uint _310 = 7u & 31u;
        uint _313 = spvBitfieldUExtract(_306, _310, min((7u & 31u), (32u - _310)));
        uint _314 = _307 + 1u;
        uint _319 = _313 + 1u;
        uint64_t _339 = uint64_t(_157);
        uint _343 = quotient(uint(_339), _314);
        uint _346 = _157 - (_343 * _314);
        bool _347 = _314 <= _346;
        uint _348 = _347 ? (1u + _343) : _343;
        uint _353 = (_314 <= (_347 ? (_346 - _314) : _346)) ? (1u + _348) : _348;
        uint _372 = quotient(uint(_339), _319);
        uint _375 = _157 - (_372 * _319);
        bool _376 = _319 <= _375;
        uint _377 = _376 ? (1u + _372) : _372;
        _384 = _296;
        _385 = _296 + _353;
        _386 = _353;
        _387 = (_319 <= (_376 ? (_375 - _319) : _375)) ? (1u + _377) : _377;
    }
    uint _388 = _205 & 131071u;
    uint _412 = quotient(_385, _388);
    uint _414 = _385 - (_412 * _388);
    bool _416 = _388 <= _414;
    uint _417 = _416 ? (1u + _412) : _412;
    uint _419 = _416 ? (_414 - _388) : _414;
    bool _421 = _388 <= _419;
    uint _468;
    if (((_153 & 134217728u) == 0u) || _289)
    {
        _468 = 0u;
    }
    else
    {
        uint _430 = (_153 << 2u) & 536870908u;
        uint _441 = asuint(asfloat(w4.x));
        bool _443 = (_441 >> 31u) != 0u;
        uint _446 = min((_443 ? 606783u : _441), 999999u);
        uint _456 = _443 ? (_441 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_441, 2097151u) << 2u)));
        uint _457 = _430 + _456;
        _468 = asuint(asfloat(heap_ByteAddressBuffer(_446).Load<uint>((min(max(_430, _457), 2147483584u) >> 2u) * 4 + 0))) >> 15u;
    }
    uint _470 = 4u + _199;
    uint _479 = 12u + ((_421 ? (_419 - _388) : _419) << 4u);
    uint _480 = _479 + _199;
    uint _484 = min(max(_479, _480), 2147483584u) >> 2u;
    float2 _492 = asfloat(heap_ByteAddressBuffer(_181).Load2(_484 * 4 + 0));
    uint _494 = asuint(_492.x);
    uint _496 = asuint(_492.y);
    uint _501 = ((_205 << 4u) & 2097136u) | 12u;
    uint _506 = 127u & _494;
    uint _508 = 7u & 31u;
    uint _511 = spvBitfieldUExtract(_494, _508, min((7u & 31u), (32u - _508)));
    uint _516 = ((_494 << 2u) & 65536u) | (65535u & _496);
    uint _517 = 1u + _506;
    uint _518 = 1u + _511;
    uint _522 = (_516 << 1u) + (_501 + (asuint(asfloat(heap_ByteAddressBuffer(_181).Load<uint>(_199 + 4u))) << 2u));
    uint _536;
    uint _537;
    uint _538;
    uint _539;
    uint _540;
    uint _541;
    if (_289)
    {
        _536 = 0u;
        _537 = _518;
        _538 = _157;
        _539 = _506;
        _540 = _517;
        _541 = _157;
    }
    else
    {
        uint _527 = _384 + (1u << (_154 & 31u));
        uint _530 = ((_527 < _468) ? _527 : _468) - _384;
        uint _532 = _518 * _387;
        _536 = _517 * _387;
        _537 = _530 * _518;
        _538 = _157 - _532;
        _539 = _532;
        _540 = _530 * _517;
        _541 = _157 - (_517 * _386);
    }
    uint _542 = WaveReadLaneFirst(_540);
    uint _543 = WaveReadLaneFirst(_537);
    bool no_outputs = ((_542 == 0u) || (_543 == 0u)) || ((_542 > 128u) || (_543 > 128u));
    uint triangles_out = no_outputs ? 0u : _543;
    SetMeshOutputCounts(no_outputs ? 0u : _542, triangles_out);
    if (gl_LocalInvocationIndex < triangles_out)
    {
        gl_PrimitiveTriangleIndicesEXT[gl_LocalInvocationIndex] = uint3(0u, 0u, 0u);
    }
    uint _13514;
    uint _13515;
    uint _13516;
    uint _13517;
    uint _13518;
    uint _13519;
    uint _13520;
    uint _13521;
    uint _13522;
    uint _13523;
    uint _13524;
    uint _13525;
    uint _13526;
    uint _13527;
    uint _13528;
    uint _13529;
    uint _13530;
    uint _13531;
    uint _13532;
    uint _13533;
    uint _13534;
    uint _13535;
    if (_157 < _540)
    {
        uint _546 = (_541 << 1u) + _522;
        const uint4 w9 = root_t3.Load4(0u);
        uint _552 = asuint(asfloat(w9.x));
        uint _558 = asuint(asfloat(w9.y));
        uint _564 = asuint(asfloat(w9.z));
        uint _570 = asuint(asfloat(w9.w));
        uint _571 = 2147483644u & _546;
        uint _574 = _571 + _199;
        uint _582 = asuint(asfloat(heap_ByteAddressBuffer(_181).Load<uint>((min(max(_571, _574), 2147483584u) >> 2u) * 4 + 0)));
        const uint4 w10 = root_t3.Load4(96u);
        uint _607 = asuint(asfloat(w10.w));
        const uint4 w11 = root_t3.Load4(112u);
        float _631 = asfloat(w11.w);
        uint _646 = (((1u == (1u & (_546 >> 1u))) ? (_582 >> 16u) : (65535u & _582)) << 8u) >> 8u;
        uint _650 = min(((((((_552 >> 3u) & 60u) << 8u) >> 8u) * _646) + ((_552 >> 7u) & 33554428u)), 2147483584u) >> 2u;
        float2 _657 = asfloat(root_t3.Load2(_650 * 4 + 0));
        uint _659 = asuint(_657.x);
        uint _661 = asuint(_657.y);
        uint _662 = _661 << 8u;
        uint _676 = asuint(mad(float(_661 >> 16u), asfloat(w11.z), asfloat(w10.z)));
        uint _680 = asuint(mad(float(((_659 & 255u) | (((_662 >> 8u) & 255u) << 8u)) | (((_662 >> 16u) & 255u) << 16u)), asfloat(w11.y), asfloat(w10.y)));
        uint _682 = asuint(mad(float(_659 >> 8u), asfloat(w11.x), asfloat(w10.x)));
        uint _687;
        uint _688;
        uint _689;
        if (_607 == 0u)
        {
            _687 = _680;
            _688 = _676;
            _689 = _682;
        }
        else
        {
            bool _683 = _607 == 1u;
            _687 = _683 ? _676 : _680;
            _688 = _683 ? _680 : _682;
            _689 = _683 ? _682 : _676;
        }
        uint _703 = asuint(asfloat(root_t3.Load<uint>((min(((((((_564 >> 3u) & 60u) << 8u) >> 8u) * _646) + ((_564 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0)));
        bool _704 = int(0u) > int(_703);
        uint _845;
        uint _846;
        uint _847;
        uint _848;
        uint _849;
        uint _850;
        if (_704)
        {
            uint _709 = 10u & 31u;
            float _715 = mad(0.00195503421127796173095703125f, float(1023u & _703), -1.0f);
            float _718 = mad(0.00195503421127796173095703125f, float(spvBitfieldUExtract(_703, _709, min((10u & 31u), (32u - _709)))), -1.0f);
            precise float _720 = 1.0f - abs(_715);
            precise float _723 = _720 - abs(_718);
            precise float _724 = (-0.0f) - _723;
            uint _733 = asuint(clamp(((asuint(_724) & 2147483647u) == 0u) ? _724 : max(_724, _724), 0.0f, 1.0f));
            uint _734 = _733 ^ 2147483648u;
            precise float _739 = asfloat((0.0f <= _718) ? _734 : _733) + _718;
            uint _742 = 20u & 31u;
            precise float _747 = asfloat((0.0f <= _715) ? _734 : _733) + _715;
            precise float _748 = _739 * _739;
            float _751 = mad(float(spvBitfieldUExtract(_703, _742, min((10u & 31u), (32u - _742)))), 0.00614192150533199310302734375f, -3.1415927410125732421875f);
            precise float _755 = 0.15915493667125701904296875f * _751;
            float _759 = rsqrt(mad(_723, _723, mad(_747, _747, _748)));
            precise float _761 = _759 * _723;
            bool _762 = _759 == 0.0f;
            float _765 = (_762 || (_723 == 0.0f)) ? 0.0f : _761;
            precise float _767 = _739 * _759;
            float _770 = ((_739 == 0.0f) || _762) ? 0.0f : _767;
            precise float _772 = (-0.0f) - trunc(_755);
            float _773 = mad(_751, 0.15915493667125701904296875f, _772);
            precise float _774 = _747 * _759;
            float _777 = ((_747 == 0.0f) || _762) ? 0.0f : _774;
            float _783 = asfloat((0.0f <= _765) ? 1065353216u : 3212836864u);
            precise float _786 = _773 - round(_773);
            float _788 = (_773 == 0.0f) ? _773 : _786;
            precise float _789 = _788 * 6.283185482025146484375f;
            float _792 = abs(_788);
            float _795 = (_792 == 0.5f) ? 0.0f : sin(_789);
            precise float _796 = _783 * _777;
            bool _797 = _783 == 0.0f;
            bool _798 = _777 == 0.0f;
            float _800 = _796;
            precise float _801 = 1.0f / mad(_759, _723, _783);
            float _805 = (_792 == 0.25f) ? 0.0f : cos(_789);
            precise float _806 = _770 * _801;
            bool _807 = _770 == 0.0f;
            bool _808 = _801 == 0.0f;
            float _810 = (_807 || _808) ? 0.0f : _806;
            precise float _811 = _801 * _777;
            precise float _814 = _810 * _777;
            float _817 = ((_810 == 0.0f) || _798) ? 0.0f : _814;
            precise float _818 = (-0.0f) - _783;
            float _819 = mad(_810, _770, _818);
            precise float _821 = _817 * _795;
            bool _822 = _817 == 0.0f;
            bool _823 = _795 == 0.0f;
            precise float _826 = _819 * _795;
            precise float _830 = _783 * _817;
            precise float _833 = _770 * _795;
            precise float _836 = (-0.0f) - ((_822 || _823) ? 0.0f : _821);
            precise float _839 = (-0.0f) - (((_819 == 0.0f) || _823) ? 0.0f : _826);
            precise float _842 = (-0.0f) - (_833);
            _845 = asuint(_770);
            _846 = asuint(_777);
            _847 = asuint(_765);
            _848 = asuint(mad(_800, _805, _842));
            _849 = asuint(mad((_797 || _822) ? 0.0f : _830, _805, _839));
            _850 = asuint(mad(mad((_808 || _798) ? 0.0f : _811, _800, -1.0f), _805, _836));
        }
        else
        {
            _845 = 0u;
            _846 = 0u;
            _847 = 0u;
            _848 = 0u;
            _849 = 0u;
            _850 = 0u;
        }
        uint _959;
        uint _960;
        uint _961;
        uint _962;
        uint _963;
        uint _964;
        if (_704)
        {
            _959 = _845;
            _960 = _846;
            _961 = _847;
            _962 = _848;
            _963 = _849;
            _964 = _850;
        }
        else
        {
            uint _852 = 16u & 31u;
            uint _859 = 23u & 31u;
            float _869 = mad(0.007843137718737125396728515625f, float(_703 & 255u), -1.0f);
            float _873 = mad(0.007843137718737125396728515625f, float((_703 >> 8u) & 255u), -1.0f);
            float _874 = mad(0.015748031437397003173828125f, float(spvBitfieldUExtract(_703, _852, min((7u & 31u), (32u - _852))) & 255u), -1.0f);
            precise float _877 = 1.0f - abs(_869);
            float _878 = mad(0.015748031437397003173828125f, float(spvBitfieldUExtract(_703, _859, min((7u & 31u), (32u - _859))) & 255u), -1.0f);
            precise float _881 = 1.0f - abs(_874);
            precise float _883 = _877 - abs(_873);
            precise float _885 = _881 - abs(_878);
            precise float _886 = (-0.0f) - _883;
            uint _893 = asuint(clamp(((asuint(_886) & 2147483647u) == 0u) ? _886 : max(_886, _886), 0.0f, 1.0f));
            precise float _894 = (-0.0f) - _885;
            uint _901 = asuint(clamp(((asuint(_894) & 2147483647u) == 0u) ? _894 : max(_894, _894), 0.0f, 1.0f));
            uint _902 = _893 ^ 2147483648u;
            precise float _906 = asfloat((0.0f <= _873) ? _902 : _893) + _873;
            uint _907 = _901 ^ 2147483648u;
            precise float _911 = asfloat((0.0f <= _878) ? _907 : _901) + _878;
            precise float _915 = asfloat((0.0f <= _869) ? _902 : _893) + _869;
            precise float _917 = _906 * _906;
            precise float _918 = _911 * _911;
            precise float _920 = asfloat((0.0f <= _874) ? _907 : _901) + _874;
            float _925 = rsqrt(mad(_883, _883, mad(_915, _915, _917)));
            float _926 = rsqrt(mad(_885, _885, mad(_920, _920, _918)));
            precise float _927 = _915 * _925;
            bool _929 = _925 == 0.0f;
            precise float _933 = _906 * _925;
            precise float _938 = _925 * _883;
            precise float _943 = _920 * _926;
            bool _945 = _926 == 0.0f;
            precise float _949 = _911 * _926;
            precise float _954 = _926 * _885;
            _959 = asuint(((_906 == 0.0f) || _929) ? 0.0f : _933);
            _960 = asuint(((_915 == 0.0f) || _929) ? 0.0f : _927);
            _961 = asuint((_929 || (_883 == 0.0f)) ? 0.0f : _938);
            _962 = asuint((_945 || (_885 == 0.0f)) ? 0.0f : _954);
            _963 = asuint(((_911 == 0.0f) || _945) ? 0.0f : _949);
            _964 = asuint(((_920 == 0.0f) || _945) ? 0.0f : _943);
        }
        uint _975 = (((((_558 >> 3u) & 60u) << 8u) >> 8u) * _646) + ((_558 >> 7u) & 33554428u);
        uint _979 = (1u == (1u & (_703 >> 30u))) ? 3212836864u : 1065353216u;
        uint _1029;
        uint _1030;
        uint _1031;
        uint _1032;
        if ((_558 & 15u) != 6u)
        {
            uint _1007 = min(_975, 2147483584u) >> 2u;
            float4 _1020 = asfloat(root_t3.Load4(_1007 * 4 + 0));
            _1029 = asuint(_1020.x);
            _1030 = asuint(_1020.y);
            _1031 = asuint(_1020.z);
            _1032 = asuint(_1020.w);
        }
        else
        {
            uint _985 = asuint(asfloat(root_t3.Load<uint>((min(_975, 2147483584u) >> 2u) * 4 + 0)));
            precise float _988 = float(_985 & 255u) / 255.0f;
            precise float _994 = float((_985 >> 8u) & 255u) / 255.0f;
            precise float _999 = float((_985 >> 16u) & 255u) / 255.0f;
            precise float _1004 = float((_985 >> 24u) & 255u) / 255.0f;
            _1029 = asuint(_988);
            _1030 = asuint(_994);
            _1031 = asuint(_999);
            _1032 = asuint(_1004);
        }
        uint _1038 = asuint(asfloat(root_t3.Load<uint>((min(48u, 2147483584u) >> 2u) * 4 + 0)));
        uint _1056 = asuint(asfloat(root_t3.Load<uint>((min(((((((_1038 >> 3u) & 60u) << 8u) >> 8u) * _646) + ((_1038 >> 7u) & 33554428u)), 2147483584u) >> 2u) * 4 + 0)));
        precise float _1059 = float(_1056 & 255u) / 255.0f;
        precise float _1063 = float((_1056 >> 8u) & 255u) / 255.0f;
        precise float _1067 = float((_1056 >> 16u) & 255u) / 255.0f;
        uint _1072 = (((((_570 >> 3u) & 60u) << 8u) >> 8u) * _646) + ((_570 >> 7u) & 33554428u);
        uint _1119;
        uint _1120;
        if ((_570 & 15u) != 2u)
        {
            uint _1093 = asuint(asfloat(root_t3.Load<uint>((min(_1072, 2147483584u) >> 2u) * 4 + 0)));
            precise float _1098 = float(int(uint(int((_1093 & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _1100 = max(_1098, -1.0f);
            precise float _1106 = float(int(uint(int(((_1093 >> 16u) & 65535u) << 16u) >> int(16u)))) / 32767.0f;
            float _1107 = max(_1106, -1.0f);
            precise float _1108 = _631 * _1100;
            precise float _1114 = _631 * _1107;
            _1119 = asuint(_1108);
            _1120 = asuint(_1114);
        }
        else
        {
            uint _1076 = min(_1072, 2147483584u) >> 2u;
            float2 _1083 = asfloat(root_t3.Load2(_1076 * 4 + 0));
            _1119 = asuint(_1083.x);
            _1120 = asuint(_1083.y);
        }
        uint _1121 = (asuint(asfloat(heap_ByteAddressBuffer(_260).Load<uint>((min(max(_242, _271), 2147483584u) >> 2u) * 4 + 0))) >> 16u) << 6u;
        uint _1122 = (asuint(asfloat(heap_ByteAddressBuffer(_260).Load<uint>((min(max(_244, _280), 2147483584u) >> 2u) * 4 + 0))) >> 16u) * 912u;
        uint _1124 = _1121 | 28u;
        uint _1127 = _1121 | 12u;
        const uint3 w5 = table_lists.Load3(in_list(_245, 240u));
        uint _1137 = asuint(asfloat(w5.x));
        bool _1139 = (_1137 >> 31u) != 0u;
        uint _1142 = min((_1139 ? 606783u : _1137), 999999u);
        uint _1152 = _1139 ? (_1137 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_1137, 2097151u) << 2u)));
        const uint4 w12 = heap_ByteAddressBuffer(_1142).Load4(in_view(_1122 + 124u, _1152));
        float _1170 = asfloat(w12.y);
        float _1179 = asfloat(w12.z);
        uint _1189 = asuint(asfloat(w12.w));
        uint _1190 = (_421 ? (1u + _417) : _417) * 4u;
        const uint4 w2 = table_lists.Load4(in_list(_119, 20u));
        uint _1200 = asuint(asfloat(w2.y));
        bool _1202 = (_1200 >> 31u) != 0u;
        uint _1213 = _1202 ? (_1200 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_1200, 2097151u) << 2u)));
        uint _1214 = _1190 + _1213;
        uint _1217 = min((_1202 ? 606783u : _1200), 999999u);
        uint _1224 = asuint(asfloat(heap_ByteAddressBuffer(_1217).Load<uint>((min(max(_1190, _1214), 2147483584u) >> 2u) * 4 + 0)));
        uint _1232 = asuint(asfloat(table_lists.Load<uint>((min(((_118.z >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _1234 = (_1232 >> 31u) != 0u;
        uint _1237 = _1234 ? (_1232 << 4u) : 0u;
        uint _1238 = min((_1234 ? 606783u : _1232), 999999u);
        uint _1242 = min((_1237 + 192u), 2147483584u) >> 2u;
        float2 _1249 = asfloat(heap_ByteAddressBuffer(_1238).Load2(_1242 * 4 + 0));
        uint _1251 = asuint(_1249.x);
        float _1252 = _1249.y;
        const uint2 w6 = table_lists.Load2(in_list(_245, 112u));
        uint _1262 = asuint(asfloat(w6.y));
        bool _1264 = (_1262 >> 31u) != 0u;
        uint _1267 = min((_1264 ? 606783u : _1262), 999999u);
        uint _1277 = _1264 ? (_1262 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_1262, 2097151u) << 2u)));
        const uint2 w13 = heap_ByteAddressBuffer(_1267).Load2(in_view(_1124, _1277));
        float _1285 = asfloat(w13.x);
        precise float _1348 = asfloat(w13.y) - _1285;
        float _1352 = float((_1224 >> 16u) & 255u);
        uint _1353 = (65535u & _1224) * 16u;
        uint _1363 = asuint(asfloat(w1.y));
        bool _1365 = (_1363 >> 31u) != 0u;
        uint _1376 = _1365 ? (_1363 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_1363, 2097151u) << 2u)));
        uint _1380 = min((_1365 ? 606783u : _1363), 999999u);
        const uint4 w14 = heap_ByteAddressBuffer(_1380).Load4(in_view(_1353, _1376));
        uint _1387 = asuint(asfloat(w14.x));
        uint _1397 = asuint(asfloat(w14.y));
        uint _1407 = asuint(asfloat(w14.z));
        uint _1417 = asuint(asfloat(w14.w));
        precise float _1418 = 0.0039215688593685626983642578125f * _1352;
        uint _1422 = asuint(_1418);
        float _1425 = float((_1407 >> 24u) & 255u);
        uint _1427 = 8u & 31u;
        float _1433 = float((_1407 >> 8u) & 255u);
        float _1436 = float((_1407 >> 16u) & 255u);
        uint _1442 = ((spvBitfieldUExtract(_1417, _1427, min((8u & 31u), (32u - _1427)))) / 72u);
        float _1448 = float((_1387 << 16u) >> 16u);
        float _1450 = float(_1387 >> 16u);
        float _1458 = float(_1407 & 255u);
        precise float _1459 = 1.525902189314365386962890625e-05f * _1450;
        float _1463 = mad(0.007843137718737125396728515625f, float((_1397 >> 16u) & 255u), -1.0f);
        precise float _1464 = 1.525902189314365386962890625e-05f * _1448;
        uint _1467 = (((_1417 << 16u) >> 24u) - ((_1442 << 6u) + (_1442 << 3u))) * 48u;
        uint _1477 = asuint(asfloat(table_lists.Load<uint>(((_245 + 256u) >> 5u) << 2u)));
        bool _1479 = (_1477 >> 31u) != 0u;
        uint _1490 = _1479 ? (_1477 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_1477, 2097151u) << 2u)));
        uint _1491 = _1467 + _1490;
        uint _1494 = min((_1479 ? 606783u : _1477), 999999u);
        uint _1497 = min(max(_1467, _1491), 2147483584u) >> 2u;
        float3 _1507 = asfloat(heap_ByteAddressBuffer(_1494).Load3(_1497 * 4 + 0));
        float _1508 = _1507.x;
        float _1509 = _1507.y;
        float _1510 = _1507.z;
        uint _1511 = _1467 + 16u;
        uint _1512 = _1511 + _1490;
        uint _1516 = min(max(_1511, _1512), 2147483584u) >> 2u;
        float3 _1526 = asfloat(heap_ByteAddressBuffer(_1494).Load3(_1516 * 4 + 0));
        float _1527 = _1526.x;
        float _1528 = _1526.y;
        float _1529 = _1526.z;
        uint _1530 = _1467 + 32u;
        uint _1531 = _1530 + _1490;
        uint _1535 = min(max(_1530, _1531), 2147483584u) >> 2u;
        float3 _1545 = asfloat(heap_ByteAddressBuffer(_1494).Load3(_1535 * 4 + 0));
        float _1546 = _1545.x;
        float _1547 = _1545.y;
        float _1548 = _1545.z;
        float _1554 = float((_1397 << 16u) >> 16u);
        precise float _1555 = 0.0039215688593685626983642578125f * _1458;
        float _1557 = _1555;
        precise float _1558 = 0.0039215688593685626983642578125f * _1425;
        precise float _1561 = 0.0039215688593685626983642578125f * _1433;
        float _1563 = _1561;
        float _1564 = mad(0.007843137718737125396728515625f, float((_1397 >> 24u) & 255u), -1.0f);
        precise float _1566 = 1.525902189314365386962890625e-05f * _1554;
        const uint3 w15 = heap_ByteAddressBuffer(_1267).Load3(in_view(_1127, _1277));
        const uint3 w16 = heap_ByteAddressBuffer(_1267).Load3(in_view(_1121, _1277));
        float _1569 = mad(_1464, asfloat(w15.x), asfloat(w16.x));
        uint _1570 = asuint(_1569);
        float _1571 = mad(_1558, _1348, _1285);
        float _1573 = mad(_1459, asfloat(w15.y), asfloat(w16.y));
        uint _1574 = asuint(_1573);
        precise float _1575 = (-0.0f) - _1564;
        precise float _1577 = _1564 * _1564;
        float _1578 = mad(_1566, asfloat(w15.z), asfloat(w16.z));
        uint _1579 = asuint(_1578);
        float _1583 = ((asuint(_1571) & 2147483647u) == 0u) ? 0.0f : max(0.0f, _1571);
        precise float _1585 = (-0.0f) - _1463;
        float _1586 = mad(_1585, _1463, mad(_1575, _1564, 1.0f));
        uint _1587 = asuint(_1586);
        float _1588 = mad(_1463, _1463, _1577);
        precise float _1589 = 0.0039215688593685626983642578125f * _1436;
        float _1591 = _1589;
        float _1592 = mad(_1179, _1583, -0.100000001490116119384765625f);
        float _1603 = (((953267991u | _1587) & 2147483647u) == 0u) ? asfloat(953267991u & _1587) : max(9.9999997473787516355514526367188e-05f, _1586);
        float _1604 = rsqrt(_1588);
        precise float _1605 = _1179 * _1583;
        float _1610 = mad(_1179, _1583, -0.25f);
        float _1612 = asfloat(_689);
        precise float _1613 = _1583 * _1612;
        float _1616 = _1613;
        precise float _1617 = 4.999999523162841796875f * _1592;
        float _1621 = clamp(_1617, 0.0f, 1.0f);
        float _1622 = sqrt(_1603);
        precise float _1624 = (-0.0f) - _1592;
        precise float _1625 = _1624 * 4.999999523162841796875f;
        precise float _1628 = (_1625) + 1.0f;
        float _1629 = clamp(_1628, 0.0f, 1.0f);
        float _1630 = asfloat((asuint(asfloat(w12.x)) == 0u) ? asuint(_1583) : 1065353216u);
        float _1631 = asfloat(_688);
        precise float _1632 = _1630 * _1631;
        float _1636 = _1632;
        float _1637 = asfloat(_687);
        precise float _1638 = _1630 * _1637;
        float _1641 = _1638;
        bool _1642 = _1251 == 0u;
        float _1643 = sqrt(_1588);
        precise float _1644 = _1575 * _1604;
        bool _1646 = _1604 == 0.0f;
        float _1648 = ((_1575 == 0.0f) || _1646) ? 0.0f : _1644;
        precise float _1649 = _1463 * _1604;
        bool _1650 = _1463 == 0.0f;
        float _1652 = (_1650 || _1646) ? 0.0f : _1649;
        precise float _1653 = 1.0f - _1622;
        precise float _1654 = _1648 * _1648;
        bool _1655 = 1.0f > _1622;
        precise float _1656 = _1652 * _1652;
        precise float _1657 = _1643 * _1652;
        bool _1658 = _1643 == 0.0f;
        bool _1659 = _1652 == 0.0f;
        uint _1662 = asuint((_1658 || _1659) ? 0.0f : _1657);
        precise float _1663 = _1648 * _1653;
        bool _1664 = _1648 == 0.0f;
        float _1667 = (_1664 || (_1653 == 0.0f)) ? 0.0f : _1663;
        precise float _1670 = _1648 * _1643;
        uint _1673 = asuint((_1664 || _1658) ? 0.0f : _1670);
        uint _1677 = 1065353216u | asuint(_1622);
        float _1681 = ((_1677 & 2147483647u) == 0u) ? asfloat(_1677) : min(1.0f, _1622);
        precise float _1682 = _1667 * _1652;
        uint _1692 = _1655 ? _1662 : 0u;
        precise float _1695 = (-0.0f) - asfloat(_1655 ? _1662 : 2147483648u);
        precise float _1696 = _1695 * _1508;
        bool _1697 = _1695 == 0.0f;
        bool _1698 = _1508 == 0.0f;
        float _1701 = asfloat(_1655 ? asuint(mad(_1654, _1653, _1622)) : 1065353216u);
        precise float _1702 = _1701 * _1508;
        bool _1703 = _1701 == 0.0f;
        float _1706 = asfloat(_1655 ? asuint(((_1667 == 0.0f) || _1659) ? 0.0f : _1682) : 0u);
        precise float _1707 = _1706 * _1508;
        bool _1708 = _1706 == 0.0f;
        precise float _1711 = _1695 * _1527;
        bool _1712 = _1527 == 0.0f;
        precise float _1715 = _1701 * _1527;
        float _1718 = asfloat(_1655 ? _1673 : 0u);
        precise float _1720 = _1706 * _1527;
        precise float _1723 = _1695 * _1546;
        bool _1724 = _1546 == 0.0f;
        float _1728 = asfloat(_1655 ? asuint(mad(_1656, _1653, _1622)) : 1065353216u);
        float _1731 = mad(_1510, _1681, mad(_1509, _1718, (_1697 || _1698) ? 0.0f : _1696));
        precise float _1732 = _1701 * _1546;
        precise float _1735 = _1706 * _1546;
        precise float _1742 = (-0.0f) - asfloat(_1655 ? _1673 : 2147483648u);
        float _1743 = mad(_1510, _1742, mad(_1509, _1728, (_1708 || _1698) ? 0.0f : _1707));
        float _1744 = asfloat(_1692);
        float _1745 = mad(_1510, _1744, mad(_1509, _1706, (_1703 || _1698) ? 0.0f : _1702));
        float _1746 = mad(_1529, _1681, mad(_1528, _1718, (_1697 || _1712) ? 0.0f : _1711));
        precise float _1747 = _1636 * _1731;
        bool _1748 = _1636 == 0.0f;
        bool _1749 = _1731 == 0.0f;
        float _1754 = mad(_1548, _1681, mad(_1547, _1718, (_1697 || _1724) ? 0.0f : _1723));
        float _1755 = mad(_1529, _1744, mad(_1528, _1706, (_1703 || _1712) ? 0.0f : _1715));
        precise float _1756 = _1636 * _1745;
        bool _1757 = _1745 == 0.0f;
        float _1760 = mad(_1529, _1742, mad(_1528, _1728, (_1708 || _1712) ? 0.0f : _1720));
        precise float _1761 = _1636 * _1743;
        bool _1762 = _1743 == 0.0f;
        float _1765 = mad(_1641, _1746, (_1748 || _1749) ? 0.0f : _1747);
        float _1766 = mad(_1548, _1744, mad(_1547, _1706, (_1703 || _1724) ? 0.0f : _1732));
        float _1767 = mad(_1641, _1755, (_1748 || _1757) ? 0.0f : _1756);
        float _1768 = mad(_1548, _1742, mad(_1547, _1728, (_1708 || _1724) ? 0.0f : _1735));
        float _1769 = mad(_1641, _1760, (_1748 || _1762) ? 0.0f : _1761);
        float _1770 = mad(_1616, _1754, _1765);
        precise float _1771 = 2.8571426868438720703125f * _1610;
        float _1775 = clamp(_1771, 0.0f, 1.0f);
        float _1776 = mad(_1616, _1766, _1767);
        precise float _1777 = _1767 + _1569;
        float _1779 = mad(_1616, _1768, _1769);
        precise float _1780 = _1769 + _1573;
        precise float _1782 = _1770 + _1578;
        precise float _1784 = _1616 * _1754;
        bool _1785 = _1616 == 0.0f;
        bool _1786 = _1754 == 0.0f;
        precise float _1789 = _1776 + _1569;
        precise float _1790 = _1779 + _1573;
        uint _1831;
        uint _1832;
        uint _1833;
        if (_1642)
        {
            _1831 = asuint(_1780);
            _1832 = asuint(_1777);
            _1833 = asuint(_1782);
        }
        else
        {
            float4 _1810 = heap_Buffer_float4(min(asuint(asfloat(w2.x)), 999999u)).Load(min(uint(int(mad(255.0f, asfloat(_1032), 0.5f))), 134217727u));
            float _1811 = _1810.x;
            float _1812 = _1810.y;
            precise float _1813 = _1630 * _1811;
            float _1816 = _1813;
            precise float _1817 = _1630 * _1812;
            float _1820 = _1817;
            precise float _1829 = mad(_1820, _1746, mad(_1816, _1731, (_1785 || _1786) ? 0.0f : _1784)) + _1578;
            _1831 = asuint(mad(_1820, _1760, mad(_1816, _1743, _1573)));
            _1832 = asuint(mad(_1820, _1755, mad(_1816, _1745, _1569)));
            _1833 = asuint(_1829);
        }
        uint _1843 = asuint(asfloat(table_lists.Load<uint>(((_245 + 2528u) >> 5u) << 2u)));
        bool _1845 = (_1843 >> 31u) != 0u;
        uint _1848 = min((_1845 ? 606783u : _1843), 999999u);
        uint _1858 = _1845 ? (_1843 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_1843, 2097151u) << 2u)));
        const uint4 w17 = heap_ByteAddressBuffer(_1848).Load4(in_view(128u, _1858));
        float _1866 = asfloat(w17.x);
        uint _1894 = 144u + _1858;
        precise float _1903 = _1866 * 0.5f;
        precise float _1906 = 1.0f / _1866;
        float _1907 = asfloat(_1832);
        precise float _1908 = _1907 - asfloat(w17.y);
        float _1909 = asfloat(_1831);
        precise float _1910 = _1909 - asfloat(w17.z);
        precise float _1911 = 1.0f / (_1903);
        precise float _1912 = 10.0f * _1906;
        float _1916 = mad(10.0f, _1906, -1.0f);
        precise float _1917 = _1908 * _1911;
        bool _1919 = _1911 == 0.0f;
        float _1921 = ((_1908 == 0.0f) || _1919) ? 0.0f : _1917;
        precise float _1922 = _1910 * _1911;
        float _1925 = ((_1910 == 0.0f) || _1919) ? 0.0f : _1922;
        precise float _1927 = 1.0f / (_1912);
        precise float _1929 = _1916 + abs(_1921);
        precise float _1931 = _1916 + abs(_1925);
        precise float _1932 = (-0.0f) - _1929;
        precise float _1933 = _1932 * _1927;
        bool _1935 = _1927 == 0.0f;
        precise float _1938 = (((_1932 == 0.0f) || _1935) ? 0.0f : _1933) + 1.0f;
        float _1939 = clamp(_1938, 0.0f, 1.0f);
        precise float _1941 = (-0.0f) - _1931;
        precise float _1942 = _1941 * _1927;
        precise float _1946 = (((_1941 == 0.0f) || _1935) ? 0.0f : _1942) + 1.0f;
        float _1947 = clamp(_1946, 0.0f, 1.0f);
        uint _1950 = asuint(_1939) | asuint(_1947);
        float _1954 = ((_1950 & 2147483647u) == 0u) ? asfloat(_1950) : min(_1939, _1947);
        uint _2122;
        uint _2123;
        uint _2124;
        uint _2125;
        uint _2126;
        uint _2127;
        uint _2128;
        uint _2129;
        if (0.0f < _1954)
        {
            precise float _1956 = 0.5f - asfloat(heap_ByteAddressBuffer(_1848).Load<uint>(_1858 + 144u));
            precise float _1957 = asfloat(w17.w) + 0.5f;
            float4 _1982 = heap_Texture2D_float4(min(asuint(asfloat(w2.w)), 999999u)).SampleLevel(heap_sampler(min(66u, 2047u)), float2(mad(0.5f, _1921, _1957), mad(-0.5f, _1925, _1956)), 0.0f);
            float _1984 = _1982.x;
            uint _1985 = asuint(_1984);
            float _1986 = _1982.y;
            uint _1987 = asuint(_1986);
            float _1988 = _1982.z;
            float _1989 = _1982.w;
            precise float _1990 = 1.0f - _1984;
            precise float _1991 = 1.0f - _1986;
            precise float _1992 = 1.0f - _1988;
            uint _2088;
            uint _2089;
            uint _2090;
            if (((0.0f < _1989) || (0.0f > _1989)) || (((0.0f < _1986) || (0.0f > _1986)) || ((0.0f < _1984) || (0.0f > _1984))))
            {
                _2088 = 0u;
                _2089 = _1987;
                _2090 = _1985;
            }
            else
            {
                uint _2030 = (12616645u * ((_1574 << 8u) >> 8u)) + 1013904223u;
                uint _2034 = (12616645u * ((_1579 << 8u) >> 8u)) + 1013904223u;
                uint _2038 = (_2034 << 8u) >> 8u;
                uint _2040 = (((_2030 << 8u) >> 8u) * _2038) + ((12616645u * ((_1570 << 8u) >> 8u)) + 1013904223u);
                uint _2042 = (_2040 << 8u) >> 8u;
                uint _2044 = (_2042 * _2038) + _2030;
                uint _2049 = (_2042 * ((_2044 << 8u) >> 8u)) + _2034;
                uint _2054 = (_2044 >> 12u) ^ _2044;
                uint _2059 = (((_2049 >> 12u) ^ _2049) << 8u) >> 8u;
                uint _2061 = (((_2054 << 8u) >> 8u) * _2059) + ((_2040 >> 12u) ^ _2040);
                float _2071 = mad(1.1920928955078125e-07f, float(16777215u & _2061), -1.0f);
                float _2073 = mad(1.1920928955078125e-07f, float(16777215u & ((((_2061 << 8u) >> 8u) * _2059) + _2054)), -1.0f);
                precise float _2074 = _2073 * _2073;
                float _2076 = rsqrt(mad(_2071, _2071, _2074));
                precise float _2077 = _2071 * _2076;
                bool _2079 = _2076 == 0.0f;
                precise float _2083 = _2073 * _2076;
                _2088 = uint(1.0f == _1988);
                _2089 = asuint(((_2073 == 0.0f) || _2079) ? 0.0f : _2083);
                _2090 = asuint(((_2071 == 0.0f) || _2079) ? 0.0f : _2077);
            }
            precise float _2091 = 8.0f * _1988;
            uint _2097 = ((_1605) >= _1989) ? asuint(_2091) : 0u;
            float _2098 = asfloat(_2097);
            float _2103 = clamp(((_2097 & 2147483647u) == 0u) ? _2098 : max(_2098, _2098), 0.0f, 1.0f);
            precise float _2104 = _2103 * _1954;
            float _2108 = _2104;
            bool _2112 = (0.0f < _2108) || (0.0f > _2108);
            _2122 = asuint(_2112 ? mad(asfloat(_2089), 2.0f, -1.0f) : 1.0f);
            _2123 = asuint(_2112 ? mad(asfloat(_2090), 2.0f, -1.0f) : 1.0f);
            _2124 = asuint(_2108);
            _2125 = 1u ^ uint(((0.0f < _1992) || (0.0f > _1992)) ? true : (((0.0f < _1991) || (0.0f > _1991)) ? true : (((0.0f < _1990) || (0.0f > _1990)) ? true : ((-0.0f) != _1989))));
            _2126 = _2088;
            _2127 = _2090;
            _2128 = _1985;
            _2129 = _1987;
        }
        else
        {
            _2122 = 1065353216u;
            _2123 = 1065353216u;
            _2124 = 0u;
            _2125 = 0u;
            _2126 = 0u;
            _2127 = asuint(_1925);
            _2128 = 0u;
            _2129 = 0u;
        }
        uint _2142 = asuint(asfloat(w2.z));
        bool _2144 = (_2142 >> 31u) != 0u;
        uint _2147 = min((_2144 ? 606783u : _2142), 999999u);
        uint _2157 = _2144 ? (_2142 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_2142, 2097151u) << 2u)));
        float _2162 = asfloat(heap_ByteAddressBuffer(_2147).Load<uint>(_2157 + 0u));
        const uint4 w24 = heap_ByteAddressBuffer(_2147).Load4(in_view(4u, _2157));
        float _2170 = asfloat(w24.x);
        float _2178 = asfloat(w24.y);
        float _2186 = asfloat(w24.w);
        const uint4 w25 = heap_ByteAddressBuffer(_2147).Load4(in_view(20u, _2157));
        float _2194 = asfloat(w25.x);
        float _2202 = asfloat(w25.y);
        float _2210 = asfloat(w25.w);
        const uint4 w26 = heap_ByteAddressBuffer(_2147).Load4(in_view(36u, _2157));
        float _2219 = asfloat(w26.x);
        float _2228 = asfloat(w26.y);
        float _2236 = asfloat(w26.w);
        const uint4 w27 = heap_ByteAddressBuffer(_2147).Load4(in_view(52u, _2157));
        float _2245 = asfloat(w27.x);
        float _2254 = asfloat(w27.y);
        const uint2 w3 = table_lists.Load2(in_list(_119, 36u));
        uint _2264 = asuint(asfloat(w3.y));
        bool _2266 = (_2264 >> 31u) != 0u;
        uint _2269 = _2266 ? (_2264 << 4u) : 0u;
        uint _2270 = min((_2266 ? 606783u : _2264), 999999u);
        uint _2273 = min(_2269, 2147483584u) >> 2u;
        float3 _2283 = asfloat(heap_ByteAddressBuffer(_2270).Load3(_2273 * 4 + 0));
        uint _2289 = min((_2269 + 16u), 2147483584u) >> 2u;
        float3 _2299 = asfloat(heap_ByteAddressBuffer(_2270).Load3(_2289 * 4 + 0));
        uint _2305 = min((_2269 + 32u), 2147483584u) >> 2u;
        float3 _2315 = asfloat(heap_ByteAddressBuffer(_2270).Load3(_2305 * 4 + 0));
        uint _2321 = min((_2269 + 48u), 2147483584u) >> 2u;
        float3 _2331 = asfloat(heap_ByteAddressBuffer(_2270).Load3(_2321 * 4 + 0));
        float _2341 = mad(_2228, _1782, mad(_2202, _1780, mad(_2178, _1777, _2254)));
        float _2342 = mad(_2219, _1782, mad(_2194, _1780, mad(_2170, _1777, _2245)));
        float _2343 = mad(_2210, _1782, mad(_2186, _1780, mad(_2162, _1777, _2236)));
        uint _2344 = asuint(_2343);
        float _2351 = mad(_2283.y, _2343, mad(_2299.y, _2342, mad(_2315.y, _2341, _2331.y)));
        float _2353 = mad(_2283.x, _2343, mad(_2299.x, _2342, mad(_2315.x, _2341, _2331.x)));
        uint _2354 = asuint(_2353);
        float _2355 = mad(_2283.z, _2343, mad(_2299.z, _2342, mad(_2315.z, _2341, _2331.z)));
        precise float _2356 = _2351 * _2351;
        float _2358 = mad(_2355, _2355, mad(_2353, _2353, _2356));
        uint _2359 = asuint(_2358);
        float _2360 = sqrt(_2358);
        uint _2622;
        uint _2623;
        uint _2624;
        uint _2625;
        if (int(_1189) < int(1u))
        {
            _2622 = 1u;
            _2623 = _2359;
            _2624 = _2344;
            _2625 = asuint(_2351);
        }
        else
        {
            uint _2367;
            uint _2369;
            uint _2371;
            uint _2373;
            uint _2375;
            uint _2377;
            uint _2379;
            bool _13990;
            uint _13993;
            uint _13995;
            uint _13997;
            uint _13999;
            uint _14001;
            uint _14003;
            uint _14005;
            uint _14007;
            uint _14009;
            uint _14011;
            uint _14013;
            uint _14015;
            uint _14017;
            uint _14019;
            uint _14021;
            uint _2364 = 0u;
            uint _2366 = _2359;
            uint _2368 = _2344;
            uint _2370 = _2354;
            uint _2372 = _2127;
            uint _2374 = _1692;
            uint _2376 = _2128;
            uint _2378 = _2129;
            uint _2380;
            uint _2392;
            uint _2402;
            bool _2404;
            for (;;)
            {
                _2380 = _2364 << 4u;
                uint _2383 = _1122 + (_2380 + 148u);
                const uint2 w32 = heap_ByteAddressBuffer(_1142).Load2(in_view(_2383, _1152));
                _2392 = asuint(asfloat(w32.x));
                _2402 = asuint(asfloat(w32.y));
                _2404 = (_2402 | _2392) == 0u;
                if (_2404)
                {
                    _2367 = _2366;
                    _2369 = _2368;
                    _2371 = _2370;
                    _2373 = _2372;
                    _2375 = _2374;
                    _2377 = _2376;
                    _2379 = _2378;
                }
                else
                {
                    uint _2406 = _1122 + (_2380 + 140u);
                    bool _2407 = _2392 == 0u;
                    const uint2 w33 = heap_ByteAddressBuffer(_1142).Load2(in_view(_2406, _1152));
                    float _2432 = mad(-512.0f, float(int(asuint(asfloat(w33.x)))), _1777);
                    float _2434 = mad(-512.0f, float(int(asuint(asfloat(w33.y)))), _1780);
                    uint _2435 = (1u == (1u & uint(_2407))) ? 4294967295u : 0u;
                    precise float _2436 = 0.001953125f * _2432;
                    float _2439 = _2436;
                    float _2441 = mad(-0.001953125f, _2434, 1.0f);
                    uint _2483;
                    uint _2484;
                    uint _2485;
                    if (_2407)
                    {
                        _2483 = 0u;
                        _2484 = 1065353216u;
                        _2485 = 0u;
                    }
                    else
                    {
                        float4 _2461 = heap_Texture2D_float4(min(min(((_2392 << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), float2(mad(0.00194549560546875f, _2432, 0.001953125f), mad(-0.00194549560546875f, _2434, 0.998046875f)), 0.0f);
                        float _2465 = mad(_2461.y, 2.0f, -1.0f);
                        float _2467 = mad(_2461.x, 2.0f, -1.0f);
                        precise float _2469 = (-0.0f) - _2465;
                        precise float _2471 = (-0.0f) - _2467;
                        float _2472 = mad(_2471, _2467, mad(_2469, _2465, 1.0f));
                        uint _2473 = asuint(_2472);
                        _2483 = asuint(_2467);
                        _2484 = asuint(sqrt((((953267991u | _2473) & 2147483647u) == 0u) ? asfloat(953267991u & _2473) : max(9.9999997473787516355514526367188e-05f, _2472)));
                        _2485 = asuint(_2465);
                    }
                    uint _2521;
                    uint _2522;
                    uint _2523;
                    if (_2402 == 0u)
                    {
                        _2521 = 0u;
                        _2522 = 1065353216u;
                        _2523 = 0u;
                    }
                    else
                    {
                        float4 _2499 = heap_Texture2D_float4(min(min(((_2402 << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), float2(mad(0.00194549560546875f, _2432, 0.001953125f), mad(-0.00194549560546875f, _2434, 0.998046875f)), 0.0f);
                        float _2503 = mad(_2499.y, 2.0f, -1.0f);
                        float _2505 = mad(_2499.x, 2.0f, -1.0f);
                        precise float _2507 = (-0.0f) - _2503;
                        precise float _2509 = (-0.0f) - _2505;
                        float _2510 = mad(_2509, _2505, mad(_2507, _2503, 1.0f));
                        uint _2511 = asuint(_2510);
                        _2521 = asuint(_2503);
                        _2522 = asuint(sqrt((((953267991u | _2511) & 2147483647u) == 0u) ? asfloat(953267991u & _2511) : max(9.9999997473787516355514526367188e-05f, _2510)));
                        _2523 = asuint(_2505);
                    }
                    float _2528 = clamp(((asuint(_2439) & 2147483647u) == 0u) ? _2439 : max(_2439, _2439), 0.0f, 1.0f);
                    bool _2537 = (clamp(((asuint(_2441) & 2147483647u) == 0u) ? _2441 : max(_2441, _2441), 0.0f, 1.0f) == _2441) && (_2528 == _2439);
                    if (_2537)
                    {
                        _13990 = true;
                        _13993 = _4217;
                        _13995 = _4217;
                        _13997 = _4217;
                        _13999 = _4217;
                        _14001 = _4217;
                        _14003 = _4217;
                        _14005 = _4217;
                        _14007 = _2435;
                        _14009 = _2483;
                        _14011 = _2484;
                        _14013 = _2485;
                        _14015 = _2521;
                        _14017 = _2522;
                        _14019 = _2523;
                        _14021 = _2537 ? 4294967295u : asuint(_2528);
                        break;
                    }
                    _2367 = _2483;
                    _2369 = _2484;
                    _2371 = _2485;
                    _2373 = _2435;
                    _2375 = _2521;
                    _2377 = _2522;
                    _2379 = _2523;
                }
                uint _2365 = _2364 + 1u;
                if (int(_2365) >= int(_1189))
                {
                    _13990 = false;
                    _13993 = _2367;
                    _13995 = _2369;
                    _13997 = _2371;
                    _13999 = _2373;
                    _14001 = _2375;
                    _14003 = _2377;
                    _14005 = _2379;
                    _14007 = _4217;
                    _14009 = _4217;
                    _14011 = _4217;
                    _14013 = _4217;
                    _14015 = _4217;
                    _14017 = _4217;
                    _14019 = _4217;
                    _14021 = _4217;
                    break;
                }
                else
                {
                    _2364 = _2365;
                    _2366 = _2367;
                    _2368 = _2369;
                    _2370 = _2371;
                    _2372 = _2373;
                    _2374 = _2375;
                    _2376 = _2377;
                    _2378 = _2379;
                    continue;
                }
            }
            uint _2543;
            uint _2544;
            uint _2545;
            uint _2546;
            uint _2547;
            uint _2548;
            uint _2549;
            uint _2550;
            if (_13990)
            {
                _2543 = _14009;
                _2544 = _14011;
                _2545 = _14013;
                _2546 = _14007;
                _2547 = _14015;
                _2548 = _14017;
                _2549 = _14019;
                _2550 = _14021;
            }
            else
            {
                _2543 = _13993;
                _2544 = _13995;
                _2545 = _13997;
                _2546 = _13999;
                _2547 = _14001;
                _2548 = _14003;
                _2549 = _14005;
                _2550 = 0u;
            }
            bool _2551 = 4294967295u == _2550;
            uint _2616;
            uint _2617;
            uint _2618;
            uint _2619;
            if (_2551)
            {
                bool _2552 = 0u != _2402;
                bool _2553 = 4294967295u == _2546;
                float _2554 = asfloat(_2545);
                precise float _2555 = 0.0f - _2554;
                uint _2556 = asuint(_2555);
                bool _2557 = !_2552;
                uint _14119;
                uint _14120;
                uint _14121;
                if (_2553 ? false : _2557)
                {
                    _14119 = _2543;
                    _14120 = _2544;
                    _14121 = _2556;
                }
                else
                {
                    uint _2610;
                    uint _2611;
                    uint _2612;
                    if (_2553 ? _2552 : false)
                    {
                        _2610 = _2547;
                        _2611 = _2548;
                        _2612 = _2549;
                    }
                    else
                    {
                        const uint2 w18 = heap_ByteAddressBuffer(_1848).Load2(in_view(164u, _1858));
                        float _2569 = asfloat(w18.y);
                        uint _14122;
                        uint _14123;
                        uint _14124;
                        if ((_2569 <= 0.0f) && (_2553 ? (_2553 && _2557) : (_2553 || _2552)))
                        {
                            _14122 = _2556;
                            _14123 = _2544;
                            _14124 = _2543;
                        }
                        else
                        {
                            precise float _2575 = 1.0f / _2569;
                            float _2577 = asfloat(_2543);
                            precise float _2578 = asfloat(_2549) - _2577;
                            precise float _2588 = _2360 - asfloat(w18.x);
                            precise float _2589 = _2588 * _2575;
                            float _2594 = clamp(((_2588 == 0.0f) || (_2575 == 0.0f)) ? 0.0f : _2589, 0.0f, 1.0f);
                            precise float _2596 = asfloat(_2547) + _2554;
                            float _2598 = asfloat(_2544);
                            precise float _2599 = asfloat(_2548) - _2598;
                            precise float _2602 = (-0.0f) - _2554;
                            _14122 = asuint(mad(_2594, _2596, _2602));
                            _14123 = asuint(mad(_2594, _2599, _2598));
                            _14124 = asuint(mad(_2594, _2578, _2577));
                        }
                        _2610 = _14122;
                        _2611 = _14123;
                        _2612 = _14124;
                    }
                    _14119 = _2612;
                    _14120 = _2611;
                    _14121 = _2610;
                }
                _2616 = 0u;
                _2617 = _14119;
                _2618 = _14120;
                _2619 = _14121;
            }
            else
            {
                _2616 = asuint(_2360);
                _2617 = _2543;
                _2618 = _2544;
                _2619 = _2402;
            }
            _2622 = (!_2551) ? 1u : _2616;
            _2623 = _2617;
            _2624 = _2618;
            _2625 = _2619;
        }
        bool _2626 = 0u != _2622;
        uint _2632 = min((_1237 + 160u), 2147483584u) >> 2u;
        float4 _2645 = asfloat(heap_ByteAddressBuffer(_1238).Load4(_2632 * 4 + 0));
        float _2646 = _2645.x;
        float _2647 = _2645.y;
        float _2648 = _2645.z;
        float _2649 = _2645.w;
        uint _2655 = asuint(asfloat(heap_ByteAddressBuffer(_1848).Load<uint>(_1858 + 0u)));
        precise float _2657 = (-0.5f) + asfloat(_2626 ? 1065353216u : _2624);
        uint _2667 = asuint(asfloat(w6.x));
        bool _2669 = (_2667 >> 31u) != 0u;
        uint _2672 = min((_2669 ? 606783u : _2667), 999999u);
        uint _2682 = _2669 ? (_2667 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_2667, 2097151u) << 2u)));
        const uint2 w34 = heap_ByteAddressBuffer(_2672).Load2(in_view(92u, _2682));
        float _2691 = asfloat(w34.x);
        float _2692 = asfloat(_2626 ? 0u : _2625);
        float _2693 = mad(_2648, _2692, _1768);
        float _2694 = asfloat(_2626 ? 0u : _2623);
        float _2695 = mad(_2648, _2694, _1766);
        precise float _2696 = _2648 * _2692;
        bool _2697 = _2648 == 0.0f;
        uint _2701 = 140u + _2682;
        uint _2709 = asuint(asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 140u)));
        precise float _2711 = _2693 * _2693;
        precise float _2713 = _2647 * _2657;
        uint _2718 = asuint(((_2647 == 0.0f) || (_2657 == 0.0f)) ? 0.0f : _2713);
        bool _2719 = (1u & (_2655 >> 1u)) == 1u;
        precise float _2720 = _2648 * _2694;
        uint _2725 = _2719 ? _1032 : _1030;
        uint _2726 = _2719 ? asuint(_1067) : _1031;
        float _2728 = rsqrt(mad(_1754, _1754, mad(_2695, _2695, _2711)));
        precise float _2733 = _2728 * _1754;
        bool _2734 = _2728 == 0.0f;
        float _2736 = (_2734 || _1786) ? 0.0f : _2733;
        precise float _2737 = _2695 * _2728;
        float _2740 = ((_2695 == 0.0f) || _2734) ? 0.0f : _2737;
        precise float _2741 = _2693 * _2728;
        float _2744 = ((_2693 == 0.0f) || _2734) ? 0.0f : _2741;
        precise float _2746 = _2691 * _2646;
        float _2750 = _2746;
        precise float _2751 = _2736 * _1743;
        bool _2752 = _2736 == 0.0f;
        float _2755 = asfloat(_2124);
        precise float _2759 = (-0.0f) - ((_2752 || _1762) ? 0.0f : _2751);
        float _2760 = mad(_2744, _1731, _2759);
        precise float _2761 = _2744 * _1745;
        bool _2762 = _2744 == 0.0f;
        precise float _2766 = (-0.0f) - ((_2762 || _1757) ? 0.0f : _2761);
        float _2767 = mad(_2740, _1743, _2766);
        precise float _2768 = _2740 * _1731;
        bool _2769 = _2740 == 0.0f;
        precise float _2772 = (-0.0f) - ((_2769 || _1749) ? 0.0f : _2768);
        float _2773 = mad(_2736, _1745, _2772);
        precise float _2774 = _2767 * _2744;
        precise float _2778 = (-0.0f) - (((_2767 == 0.0f) || _2762) ? 0.0f : _2774);
        float _2779 = mad(_2773, _2736, _2778);
        precise float _2780 = _2760 * _2736;
        precise float _2784 = (-0.0f) - (((_2760 == 0.0f) || _2752) ? 0.0f : _2780);
        float _2785 = mad(_2767, _2740, _2784);
        precise float _2786 = _2773 * _2740;
        precise float _2790 = (-0.0f) - (((_2773 == 0.0f) || _2769) ? 0.0f : _2786);
        float _2791 = mad(_2760, _2744, _2790);
        uint _3232;
        uint _3233;
        uint _3234;
        uint _3235;
        uint _3236;
        if ((_2709 & 4u) == 0u)
        {
            const uint3 w35 = heap_ByteAddressBuffer(_2672).Load3(in_view(332u, _2682));
            float _3004 = asfloat(w35.x);
            float _3013 = asfloat(w35.y);
            float _3022 = asfloat(w35.z);
            uint _3023 = 348u + _2682;
            float _3031 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 348u));
            const uint3 w36 = heap_ByteAddressBuffer(_2672).Load3(in_view(296u, _2682));
            precise float _3032 = _1780 - asfloat(w36.y);
            precise float _3033 = _1777 - asfloat(w36.x);
            precise float _3034 = _1782 - asfloat(w36.z);
            precise float _3035 = _3013 * _3032;
            float _3039 = ((_3013 == 0.0f) || (_3032 == 0.0f)) ? 0.0f : _3035;
            precise float _3040 = _3004 * _3033;
            float _3044 = ((_3004 == 0.0f) || (_3033 == 0.0f)) ? 0.0f : _3040;
            precise float _3045 = _3022 * _3034;
            float _3049 = ((_3022 == 0.0f) || (_3034 == 0.0f)) ? 0.0f : _3045;
            precise float _3050 = _3031 * _3039;
            bool _3051 = _3031 == 0.0f;
            float _3054 = (_3051 || (_3039 == 0.0f)) ? 0.0f : _3050;
            float _3055 = mad(_3039, _3031, -0.5f);
            precise float _3057 = _3031 * _3044;
            float _3060 = (_3051 || (_3044 == 0.0f)) ? 0.0f : _3057;
            float _3061 = mad(_3044, _3031, -0.5f);
            precise float _3063 = _3031 * _3049;
            float _3066 = (_3051 || (_3049 == 0.0f)) ? 0.0f : _3063;
            float _3067 = mad(_3049, _3031, -0.5f);
            uint _3069 = 2147483647u & asuint(_3055);
            uint _3076 = 2147483647u & asuint(_3061);
            uint _3077 = 2147483647u & asuint(_3067);
            uint _14105;
            uint _14108;
            uint _14111;
            uint _14114;
            uint _14117;
            if ((abs(_3067) <= 0.5f) ? ((abs(_3061) <= 0.5f) ? (!(abs(_3055) <= 0.5f)) : true) : true)
            {
                _14105 = 0u;
                _14108 = 0u;
                _14111 = 0u;
                _14114 = 0u;
                _14117 = 0u;
            }
            else
            {
                float _3090 = (((_3076 | _3069) & 2147483647u) == 0u) ? asfloat(_3076 & _3069) : max(asfloat(_3076), asfloat(_3069));
                uint _3092 = asuint(_3090);
                precise float _3099 = (-0.5f) + ((((_3092 | _3077) & 2147483647u) == 0u) ? asfloat(_3092 & _3077) : max(_3090, asfloat(_3077)));
                precise float _3100 = (-5.0f) * _3099;
                uint _3105 = asuint(clamp(_3100, 0.0f, 1.0f));
                uint _14104;
                uint _14107;
                uint _14110;
                uint _14113;
                uint _14116;
                if ((0.0f < _2750) ? (!((1u & (_2709 >> 1u)) == 1u)) : true)
                {
                    float4 _3219 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 3936u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_3060, _3054, _3066), 0.0f);
                    _14104 = _3105;
                    _14107 = 0u;
                    _14110 = asuint(_3219.x);
                    _14113 = asuint(_3219.y);
                    _14116 = asuint(_3219.z);
                }
                else
                {
                    uint _3121 = min(64u, 2047u);
                    float4 _3125 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 3936u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(_3121), float3(_3060, _3054, _3066), 0.0f);
                    float _3127 = _3125.x;
                    float _3129 = _3125.y;
                    float _3131 = _3125.z;
                    uint _3158 = 372u + _2682;
                    precise float _3167 = 2.0f - asfloat(w34.y);
                    precise float _3168 = 1.0f / asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 372u));
                    precise float _3169 = _3129 * _3129;
                    precise float _3173 = 1.0f - heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 3456u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(_3121), float3(_3060, _3054, _3066), 0.0f).x;
                    precise float _3174 = (-0.0f) - sqrt(mad(_3131, _3131, mad(_3127, _3127, _3169)));
                    float _3175 = mad(_3174, _3168, _3167);
                    float _3177 = log2(_3173);
                    float _3178 = min(_3175, 0.001000000047497451305389404296875f);
                    precise float _3188 = 1.0f / (((asuint(_3175) & 2147483647u) > 2139095040u) ? min(_3178, 1.0f) : max(_3178, min(max(_3175, 0.001000000047497451305389404296875f), 1.0f)));
                    precise float _3189 = _3177 * _3188;
                    precise float _3195 = 1.0f - exp2(((_3177 == 0.0f) || (_3188 == 0.0f)) ? 0.0f : _3189);
                    precise float _3196 = _3195 * _2750;
                    _14104 = _3105;
                    _14107 = asuint(clamp(((_3195 == 0.0f) || (_2750 == 0.0f)) ? 0.0f : _3196, 0.0f, 1.0f));
                    _14110 = asuint(_3127);
                    _14113 = asuint(_3129);
                    _14116 = asuint(_3131);
                }
                _14105 = _14104;
                _14108 = _14107;
                _14111 = _14110;
                _14114 = _14113;
                _14117 = _14116;
            }
            _3232 = _14105;
            _3233 = _14108;
            _3234 = _14111;
            _3235 = _14114;
            _3236 = _14117;
        }
        else
        {
            const uint3 w37 = heap_ByteAddressBuffer(_2672).Load3(in_view(524u, _2682));
            float _2827 = asfloat(w37.x);
            float _2836 = asfloat(w37.y);
            float _2845 = asfloat(w37.z);
            uint _2846 = 540u + _2682;
            float _2854 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 540u));
            const uint3 w38 = heap_ByteAddressBuffer(_2672).Load3(in_view(488u, _2682));
            precise float _2855 = _1780 - asfloat(w38.y);
            precise float _2856 = _1777 - asfloat(w38.x);
            precise float _2857 = _1782 - asfloat(w38.z);
            precise float _2858 = _2836 * _2855;
            float _2862 = ((_2836 == 0.0f) || (_2855 == 0.0f)) ? 0.0f : _2858;
            precise float _2863 = _2827 * _2856;
            float _2867 = ((_2827 == 0.0f) || (_2856 == 0.0f)) ? 0.0f : _2863;
            precise float _2868 = _2845 * _2857;
            float _2872 = ((_2845 == 0.0f) || (_2857 == 0.0f)) ? 0.0f : _2868;
            precise float _2873 = _2854 * _2862;
            bool _2874 = _2854 == 0.0f;
            float _2878 = mad(_2862, _2854, -0.5f);
            precise float _2880 = _2854 * _2867;
            float _2884 = mad(_2867, _2854, -0.5f);
            precise float _2886 = _2854 * _2872;
            float _2890 = mad(_2872, _2854, -0.5f);
            uint _2892 = 2147483647u & asuint(_2878);
            uint _2899 = 2147483647u & asuint(_2884);
            uint _2900 = 2147483647u & asuint(_2890);
            uint _14103;
            uint _14106;
            uint _14109;
            uint _14112;
            uint _14115;
            if ((abs(_2890) <= 0.5f) ? ((abs(_2884) <= 0.5f) ? (!(abs(_2878) <= 0.5f)) : true) : true)
            {
                _14103 = 0u;
                _14106 = 0u;
                _14109 = 0u;
                _14112 = 0u;
                _14115 = 0u;
            }
            else
            {
                float _2913 = (((_2899 | _2892) & 2147483647u) == 0u) ? asfloat(_2899 & _2892) : max(asfloat(_2899), asfloat(_2892));
                uint _2915 = asuint(_2913);
                precise float _2922 = (-0.5f) + ((((_2915 | _2900) & 2147483647u) == 0u) ? asfloat(_2915 & _2900) : max(_2913, asfloat(_2900)));
                precise float _2923 = (-10.0f) * _2922;
                float4 _2948 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 5888u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3((_2874 || (_2867 == 0.0f)) ? 0.0f : _2880, (_2874 || (_2862 == 0.0f)) ? 0.0f : _2873, (_2874 || (_2872 == 0.0f)) ? 0.0f : _2886), 0.0f);
                float _2956 = _2948.w;
                precise float _2957 = _2956 * _2750;
                _14103 = asuint(clamp(_2923, 0.0f, 1.0f));
                _14106 = asuint(clamp(((_2956 == 0.0f) || (_2750 == 0.0f)) ? 0.0f : _2957, 0.0f, 1.0f));
                _14109 = asuint(_2948.x);
                _14112 = asuint(_2948.y);
                _14115 = asuint(_2948.z);
            }
            _3232 = _14103;
            _3233 = _14106;
            _3234 = _14109;
            _3235 = _14112;
            _3236 = _14115;
        }
        float _3237 = asfloat(_3233);
        uint _3379;
        uint _3380;
        uint _3381;
        uint _3382;
        if (0.0f < _3237)
        {
            uint _3239 = 292u + _2682;
            float _3247 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 292u));
            const uint3 w39 = heap_ByteAddressBuffer(_2672).Load3(in_view(620u, _2682));
            float _3283 = asfloat(w39.x);
            float _3292 = asfloat(w39.y);
            float _3301 = asfloat(w39.z);
            uint _3302 = 636u + _2682;
            float _3310 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 636u));
            const uint3 w40 = heap_ByteAddressBuffer(_2672).Load3(in_view(584u, _2682));
            precise float _3311 = _1777 - asfloat(w40.x);
            precise float _3312 = _1782 - asfloat(w40.z);
            precise float _3313 = _1780 - asfloat(w40.y);
            precise float _3314 = _3283 * _3311;
            float _3318 = ((_3283 == 0.0f) || (_3311 == 0.0f)) ? 0.0f : _3314;
            precise float _3319 = _3301 * _3312;
            float _3323 = ((_3301 == 0.0f) || (_3312 == 0.0f)) ? 0.0f : _3319;
            precise float _3324 = _3292 * _3313;
            float _3328 = ((_3292 == 0.0f) || (_3313 == 0.0f)) ? 0.0f : _3324;
            precise float _3329 = _3310 * _3318;
            bool _3330 = _3310 == 0.0f;
            precise float _3334 = _3310 * _3323;
            precise float _3338 = _3310 * _3328;
            float4 _3359 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 5312u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3((_3330 || (_3318 == 0.0f)) ? 0.0f : _3329, (_3330 || (_3328 == 0.0f)) ? 0.0f : _3338, (_3330 || (_3323 == 0.0f)) ? 0.0f : _3334), 0.0f);
            float _3364 = asfloat(_3234);
            precise float _3365 = (-0.0f) - _3364;
            float _3367 = asfloat(_3235);
            precise float _3368 = (-0.0f) - _3367;
            float _3370 = asfloat(_3236);
            precise float _3371 = (-0.0f) - _3370;
            _3379 = 1065353216u;
            _3380 = asuint(mad(mad(_3359.z, _3247, _3371), _3237, _3370));
            _3381 = asuint(mad(mad(_3359.x, _3247, _3365), _3237, _3364));
            _3382 = asuint(mad(mad(_3359.y, _3247, _3368), _3237, _3367));
        }
        else
        {
            _3379 = _3232;
            _3380 = _3236;
            _3381 = _3234;
            _3382 = _3235;
        }
        float _3383 = asfloat(_3379);
        uint _3649;
        uint _3650;
        uint _3651;
        uint _3652;
        if (1.0f > _3383)
        {
            const uint4 w41 = heap_ByteAddressBuffer(_2672).Load4(in_view(432u, _2682));
            float _3420 = asfloat(w41.w);
            uint _3421 = 428u + _2682;
            float _3429 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 428u));
            float _3438 = asfloat(w41.x);
            float _3447 = asfloat(w41.y);
            const uint3 w42 = heap_ByteAddressBuffer(_2672).Load3(in_view(392u, _2682));
            precise float _3448 = _1777 - asfloat(w42.x);
            precise float _3449 = _1780 - asfloat(w42.y);
            precise float _3450 = _1782 - asfloat(w42.z);
            precise float _3451 = _3420 * _3448;
            bool _3452 = _3420 == 0.0f;
            float _3455 = (_3452 || (_3448 == 0.0f)) ? 0.0f : _3451;
            precise float _3456 = _3420 * _3449;
            float _3459 = (_3452 || (_3449 == 0.0f)) ? 0.0f : _3456;
            precise float _3460 = _3420 * _3450;
            float _3463 = (_3452 || (_3450 == 0.0f)) ? 0.0f : _3460;
            precise float _3464 = _3429 * _3455;
            float _3469 = mad(_3455, _3429, -0.5f);
            float _3471 = mad(_3459, _3438, -0.5f);
            float _3473 = mad(_3463, _3447, -0.5f);
            precise float _3475 = _3438 * _3459;
            precise float _3480 = _3447 * _3463;
            uint _3491 = 2147483647u & asuint(_3469);
            uint _3492 = 2147483647u & asuint(_3471);
            uint _3493 = 2147483647u & asuint(_3473);
            uint _14099;
            uint _14100;
            uint _14101;
            uint _14102;
            if ((abs(_3473) <= 0.5f) ? ((abs(_3471) <= 0.5f) ? (!(abs(_3469) <= 0.5f)) : true) : true)
            {
                _14099 = _3379;
                _14100 = _3380;
                _14101 = _3381;
                _14102 = _3382;
            }
            else
            {
                float _3506 = (((_3491 | _3492) & 2147483647u) == 0u) ? asfloat(_3491 & _3492) : max(asfloat(_3491), asfloat(_3492));
                uint _3508 = asuint(_3506);
                precise float _3515 = (-0.5f) + ((((_3508 | _3493) & 2147483647u) == 0u) ? asfloat(_3508 & _3493) : max(_3506, asfloat(_3493)));
                float4 _3533 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 4960u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(((_3429 == 0.0f) || (_3455 == 0.0f)) ? 0.0f : _3464, ((_3438 == 0.0f) || (_3459 == 0.0f)) ? 0.0f : _3475, ((_3447 == 0.0f) || (_3463 == 0.0f)) ? 0.0f : _3480), 0.0f);
                const uint4 w43 = heap_ByteAddressBuffer(_2672).Load4(in_view(160u, _2682));
                float _3545 = asfloat(w43.x);
                float _3553 = asfloat(w43.y);
                float _3561 = asfloat(w43.z);
                float _3570 = asfloat(w43.w);
                const uint2 w44 = heap_ByteAddressBuffer(_2672).Load2(in_view(176u, _2682));
                float _3579 = asfloat(w44.x);
                uint _3589 = 288u + _2682;
                float _3597 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 288u));
                precise float _3598 = _3570 * _1782;
                precise float _3604 = asfloat(w44.y) - _3579;
                float _3605 = mad(_3604, clamp(((_3570 == 0.0f) || (_1782 == 0.0f)) ? 0.0f : _3598, 0.0f, 1.0f), _3579);
                precise float _3606 = _3561 * _3605;
                bool _3608 = _3605 == 0.0f;
                precise float _3611 = (-0.0f) - _3605;
                precise float _3614 = _3553 * _3605;
                precise float _3620 = _3545 * _3605;
                float _3626 = mad(_3611, _3561, _3533.z);
                float _3627 = mad(_3611, _3553, _3533.y);
                float _3628 = mad(_3611, _3545, _3533.x);
                precise float _3629 = (-0.0f) - _3626;
                precise float _3632 = (-0.0f) - _3628;
                precise float _3635 = (-0.0f) - _3627;
                precise float _3644 = (-10.0f) * _3515;
                _14099 = asuint(clamp(_3644, 0.0f, 1.0f));
                _14100 = asuint(mad(mad(_3629, _3597, mad(_3611, _3561, asfloat(_3380))), _3383, mad(_3597, _3626, ((_3561 == 0.0f) || _3608) ? 0.0f : _3606)));
                _14101 = asuint(mad(mad(_3632, _3597, mad(_3611, _3545, asfloat(_3381))), _3383, mad(_3597, _3628, ((_3545 == 0.0f) || _3608) ? 0.0f : _3620)));
                _14102 = asuint(mad(mad(_3635, _3597, mad(_3611, _3553, asfloat(_3382))), _3383, mad(_3597, _3627, ((_3553 == 0.0f) || _3608) ? 0.0f : _3614)));
            }
            _3649 = _14099;
            _3650 = _14100;
            _3651 = _14101;
            _3652 = _14102;
        }
        else
        {
            _3649 = _3379;
            _3650 = _3380;
            _3651 = _3381;
            _3652 = _3382;
        }
        uint _5097;
        uint _5098;
        uint _5099;
        if (0.0f == _3237)
        {
            const uint4 w45 = heap_ByteAddressBuffer(_2672).Load4(in_view(192u, _2682));
            float _3679 = asfloat(w45.x);
            float _3688 = asfloat(w45.y);
            const uint4 w46 = heap_ByteAddressBuffer(_2672).Load4(in_view(208u, _2682));
            float _3715 = asfloat(w46.x);
            float _3724 = asfloat(w46.y);
            const uint4 w47 = heap_ByteAddressBuffer(_2672).Load4(in_view(176u, _2682));
            precise float _3725 = _1777 - asfloat(w47.z);
            precise float _3726 = _1780 - asfloat(w45.w);
            precise float _3727 = _1777 - asfloat(w45.z);
            precise float _3728 = _1780 - asfloat(w47.w);
            precise float _3729 = _3679 * _3725;
            bool _3730 = _3679 == 0.0f;
            precise float _3734 = _3715 * _3726;
            bool _3735 = _3715 == 0.0f;
            precise float _3739 = _3715 * _3727;
            precise float _3743 = _3679 * _3728;
            uint _3760 = min(66u, 2047u);
            const uint3 w7 = table_lists.Load3(in_list(_245, 724u));
            float4 _3764 = heap_Texture2D_float4(min(asuint(asfloat(w7.z)), 999999u)).SampleLevel(heap_sampler(_3760), float2((_3735 || (_3727 == 0.0f)) ? 0.0f : _3739, (_3735 || (_3726 == 0.0f)) ? 0.0f : _3734), 0.0f);
            float _3766 = _3764.x;
            float _3767 = _3764.y;
            float _3768 = _3764.z;
            float _3777 = asfloat(w46.z);
            float _3786 = asfloat(w46.w);
            const uint4 w48 = heap_ByteAddressBuffer(_2672).Load4(in_view(272u, _2682));
            uint _3804 = asuint(asfloat(w48.w));
            precise float _3806 = _3786 * _3768;
            float _3810 = ((_3786 == 0.0f) || (_3768 == 0.0f)) ? 0.0f : _3806;
            precise float _3811 = _3777 * _3767;
            float _3815 = ((_3777 == 0.0f) || (_3767 == 0.0f)) ? 0.0f : _3811;
            precise float _3816 = _3724 * _3766;
            float _3820 = ((_3724 == 0.0f) || (_3766 == 0.0f)) ? 0.0f : _3816;
            uint _4176;
            uint _4177;
            uint _4178;
            uint _4179;
            uint _4180;
            uint _4181;
            if (_3804 == 0u)
            {
                _4176 = 0u;
                _4177 = 0u;
                _4178 = 0u;
                _4179 = 0u;
                _4180 = 0u;
                _4181 = 0u;
            }
            else
            {
                float4 _3835 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 4896u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(_3760), float2((_3730 || (_3725 == 0.0f)) ? 0.0f : _3729, (_3730 || (_3728 == 0.0f)) ? 0.0f : _3743), 0.0f);
                float _3837 = _3835.x;
                float _3838 = _3835.y;
                float _3839 = _3835.z;
                precise float _3840 = _3838 * _3838;
                float _3841 = mad(_3838, 2.0f, -1.0f);
                float _3842 = mad(_3837, 2.0f, -1.0f);
                precise float _3844 = _3688 * _3841;
                bool _3845 = _3688 == 0.0f;
                float _3848 = (_3845 || (_3841 == 0.0f)) ? 0.0f : _3844;
                precise float _3849 = _3688 * _3842;
                float _3852 = (_3845 || (_3842 == 0.0f)) ? 0.0f : _3849;
                float _3853 = mad(_3839, _3839, mad(_3837, _3837, _3840));
                bool _3854 = 0.001000000047497451305389404296875f < _3853;
                uint _3857 = 0u;
                uint _3859 = 0u;
                uint _3861 = 0u;
                uint _3863 = 0u;
                uint _3865 = 0u;
                uint _3867 = 0u;
                uint _3869 = 0u;
                uint _3858;
                uint _3860;
                uint _3862;
                uint _3864;
                uint _3866;
                uint _3868;
                uint _3870;
                bool _4175;
                uint _3882 = asuint(asfloat(table_lists.Load<uint>(((_245 + 1024u) >> 5u) << 2u)));
                bool _3884 = (_3882 >> 31u) != 0u;
                uint _3887 = min((_3884 ? 606783u : _3882), 999999u);
                uint _3897 = _3884 ? (_3882 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_3882, 2097151u) << 2u)));
                float _4074 = _3854 ? rsqrt(_3853) : 0.0f;
                precise float _4075 = _4074 * _3837;
                bool _4076 = _4074 == 0.0f;
                float _4080 = _3854 ? ((_4076 || (_3837 == 0.0f)) ? 0.0f : _4075) : 0.0f;
                precise float _4081 = _4074 * _3838;
                float _4085 = _3854 ? ((_4076 || (_3838 == 0.0f)) ? 0.0f : _4081) : 0.0f;
                precise float _4086 = _4074 * _3839;
                float _4090 = _3854 ? ((_4076 || (_3839 == 0.0f)) ? 0.0f : _4086) : 0.0f;
                for (;;)
                {
                    uint _3871 = _3857 * 60u;
                    const uint4 w74 = heap_ByteAddressBuffer(_3887).Load4(in_view(_3871 + 32u, _3897));
                    float _3949 = asfloat(w74.z);
                    const uint4 w75 = heap_ByteAddressBuffer(_3887).Load4(in_view(_3871 + 16u, _3897));
                    float _3967 = asfloat(w75.x);
                    const uint2 w76 = heap_ByteAddressBuffer(_3887).Load2(in_view(_3871 + 52u, _3897));
                    float _3986 = asfloat(w76.x);
                    float _3995 = asfloat(w76.y);
                    const uint4 w77 = heap_ByteAddressBuffer(_3887).Load4(in_view(_3871, _3897));
                    precise float _3996 = _1780 - asfloat(w77.y);
                    precise float _3997 = _1777 - asfloat(w77.x);
                    precise float _3998 = _1782 - asfloat(w77.z);
                    precise float _3999 = _3996 + _3848;
                    precise float _4000 = _3997 + _3852;
                    precise float _4001 = _3967 * _3999;
                    bool _4003 = _3999 == 0.0f;
                    precise float _4006 = _3949 * _3999;
                    precise float _4012 = (-0.0f) - asfloat(w75.y);
                    precise float _4013 = (-0.0f) - mad(asfloat(w77.w), _4000, ((_3967 == 0.0f) || _4003) ? 0.0f : _4001);
                    float _4014 = mad(_4012, _3998, _4013);
                    float _4015 = mad(asfloat(w74.w), _3998, mad(asfloat(w74.y), _4000, ((_3949 == 0.0f) || _4003) ? 0.0f : _4006));
                    precise float _4016 = _3986 * _4014;
                    bool _4017 = _3986 == 0.0f;
                    precise float _4021 = _3986 * _4015;
                    float4 _4039 = heap_Texture2D_float4(min(asuint(asfloat(w7.x)), 999999u)).SampleLevel(heap_sampler(_3760), float2((_4017 || (_4015 == 0.0f)) ? 0.0f : _4021, (_4017 || (_4014 == 0.0f)) ? 0.0f : _4016), 0.0f);
                    float _4041 = _4039.x;
                    float _4042 = _4039.y;
                    float _4043 = _4039.z;
                    float _4051 = asfloat(w75.z);
                    float _4061 = asfloat(w75.w);
                    float _4071 = asfloat(w74.x);
                    precise float _4095 = _3995 * _3820;
                    bool _4096 = _3995 == 0.0f;
                    float _4099 = (_4096 || (_3820 == 0.0f)) ? 0.0f : _4095;
                    precise float _4100 = _3995 * _3815;
                    float _4103 = (_4096 || (_3815 == 0.0f)) ? 0.0f : _4100;
                    precise float _4104 = _3995 * _3810;
                    float _4107 = (_4096 || (_3810 == 0.0f)) ? 0.0f : _4104;
                    _3858 = _3857 + 1u;
                    _3870 = (abs(_4051) > abs(asfloat(_3869))) ? asuint(_4051) : _3869;
                    precise float _4108 = _4099 * _4041;
                    float _4112 = ((_4099 == 0.0f) || (_4041 == 0.0f)) ? 0.0f : _4108;
                    precise float _4113 = _4103 * _4042;
                    float _4117 = ((_4103 == 0.0f) || (_4042 == 0.0f)) ? 0.0f : _4113;
                    precise float _4118 = _4107 * _4043;
                    float _4122 = ((_4107 == 0.0f) || (_4043 == 0.0f)) ? 0.0f : _4118;
                    precise float _4128 = _4112 * _4080;
                    float _4132 = ((_4112 == 0.0f) || (_4080 == 0.0f)) ? 0.0f : _4128;
                    uint _4133 = asuint(_4132);
                    precise float _4134 = _4117 * _4085;
                    float _4138 = ((_4117 == 0.0f) || (_4085 == 0.0f)) ? 0.0f : _4134;
                    uint _4139 = asuint(_4138);
                    precise float _4140 = _4122 * _4090;
                    float _4144 = ((_4122 == 0.0f) || (_4090 == 0.0f)) ? 0.0f : _4140;
                    uint _4145 = asuint(_4144);
                    _3864 = (abs(_4061) > abs(asfloat(_3863))) ? asuint(_4061) : _3863;
                    _3868 = asuint((((_3867 | _4133) & 2147483647u) == 0u) ? asfloat(_3867 & _4133) : max(asfloat(_3867), _4132));
                    _3866 = asuint((((_3865 | _4139) & 2147483647u) == 0u) ? asfloat(_3865 & _4139) : max(asfloat(_3865), _4138));
                    _3860 = asuint((((_3859 | _4145) & 2147483647u) == 0u) ? asfloat(_3859 & _4145) : max(asfloat(_3859), _4144));
                    _3862 = (abs(_4071) > abs(asfloat(_3861))) ? asuint(_4071) : _3861;
                    _4175 = _3858 >= _3804;
                    if (_4175)
                    {
                        break;
                    }
                    else
                    {
                        _3857 = _3858;
                        _3859 = _3860;
                        _3861 = _3862;
                        _3863 = _3864;
                        _3865 = _3866;
                        _3867 = _3868;
                        _3869 = _3870;
                        continue;
                    }
                }
                _4176 = _3860;
                _4177 = _3862;
                _4178 = _3864;
                _4179 = _3866;
                _4180 = _3868;
                _4181 = _3870;
            }
            precise float _4184 = asfloat(_4179) + asfloat(_4180);
            precise float _4186 = _4184 + asfloat(_4176);
            float _4189 = mad(_4186, asfloat(_4181), asfloat(_3651));
            float _4193 = mad(_4186, asfloat(_4178), asfloat(_3652));
            float _4197 = mad(_4186, asfloat(_4177), asfloat(_3650));
            float _4199 = asfloat(_3649);
            uint _14093;
            uint _14094;
            uint _14095;
            if (1.0f > _4199)
            {
                uint _4211 = min(asuint(asfloat(table_lists.Load<uint>(((_245 + 4704u) >> 5u) << 2u))), 999999u);
                uint _4214_dummy_parameter;
                uint _4215;
                spvTextureSize(heap_Texture2D_float4(_4211), 0u, _4215);
                uint4 _4216 = uint4(spvTextureSize(heap_Texture2D_float4(_4211), 0u, _4214_dummy_parameter), _4217, _4215);
                uint _4221 = _4216.x - 1u;
                uint _4230 = ((_4221 >> 2u) & 16383u) | ((_4216.y - 1u) << 14u);
                float _4241 = asfloat(w47.x);
                const uint4 w49 = heap_ByteAddressBuffer(_2672).Load4(in_view(256u, _2682));
                float _4293 = asfloat(w49.y);
                float _4311 = asfloat(w49.w);
                float _4320 = asfloat(w48.x);
                float _4329 = asfloat(w48.y);
                uint _4333 = 12u & 31u;
                uint _4339 = 14u & 31u;
                uint _4346 = spvBitfieldUExtract(2415923116u | ((_4216.w - 1u) << 16u), _4333, min((4u & 31u), (32u - _4333))) & 31u;
                uint _4354 = asuint(asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 0u)));
                const uint4 w50 = heap_ByteAddressBuffer(_2672).Load4(in_view(160u, _2682));
                float _4363 = asfloat(w50.x);
                float _4371 = asfloat(w50.y);
                float _4379 = asfloat(w50.z);
                float _4387 = asfloat(w50.w);
                precise float _4389 = asfloat(w47.y) - _4241;
                const uint4 w51 = heap_ByteAddressBuffer(_2672).Load4(in_view(224u, _2682));
                precise float _4390 = _1777 - asfloat(w51.w);
                const uint2 w52 = heap_ByteAddressBuffer(_2672).Load2(in_view(240u, _2682));
                precise float _4391 = _1780 - asfloat(w52.x);
                precise float _4392 = _4320 + _4320;
                precise float _4393 = _4311 + _4311;
                precise float _4394 = _4311 * (-2.0f);
                float _4397 = _4394;
                precise float _4398 = _4293 * _4390;
                float _4402 = ((_4293 == 0.0f) || (_4390 == 0.0f)) ? 0.0f : _4398;
                precise float _4403 = (-0.0f) - _4391;
                float _4404 = mad(_4403, asfloat(w49.z), 1.0f);
                precise float _4405 = _4392 * _4393;
                bool _4406 = _4392 == 0.0f;
                float _4409 = _4405;
                float4 _4417 = heap_Texture2D_float4(_4211).GatherRed(s0, float2(_4402, _4404));
                float _4418 = _4417.x;
                float _4419 = _4417.y;
                float _4420 = _4417.z;
                float _4421 = _4417.w;
                float _4424 = frac(mad(float(int((((((_4221 << 30u) >> 30u) | (_4230 << 2u)) & 65535u) + 1u) >> _4346)), _4402, -0.5f));
                float _4426 = (_4424 >= 1.0f) ? 0.999999940395355224609375f : _4424;
                precise float _4428 = _4387 * _1782;
                float _4434 = frac(mad(float(int((spvBitfieldUExtract(_4230, _4339, min((16u & 31u), (32u - _4339))) + 1u) >> _4346)), _4404, -0.5f));
                float _4436 = (_4434 >= 1.0f) ? 0.999999940395355224609375f : _4434;
                float _4437 = mad(_4389, clamp(((_4387 == 0.0f) || (_1782 == 0.0f)) ? 0.0f : _4428, 0.0f, 1.0f), _4241);
                precise float _4438 = _4419 - _4420;
                precise float _4439 = _4418 - _4421;
                precise float _4440 = _4420 - _4421;
                precise float _4441 = _4329 * _4418;
                bool _4442 = _4329 == 0.0f;
                precise float _4446 = _4438 - _4439;
                precise float _4447 = _4329 * _4439;
                precise float _4451 = (-0.0f) - _4329;
                precise float _4452 = (-0.0f) - ((_4442 || (_4418 == 0.0f)) ? 0.0f : _4441);
                precise float _4454 = _4329 * _4440;
                precise float _4458 = _4329 * _4446;
                precise float _4463 = _4419 - _4418;
                float _4464 = mad((_4442 || (_4446 == 0.0f)) ? 0.0f : _4458, _4426, (_4442 || (_4439 == 0.0f)) ? 0.0f : _4447);
                float _4465 = mad(mad(_4329, _4419, mad(_4451, _4440, _4452)), _4436, (_4442 || (_4440 == 0.0f)) ? 0.0f : _4454);
                precise float _4467 = _4397 * _4464;
                float _4471 = ((_4397 == 0.0f) || (_4464 == 0.0f)) ? 0.0f : _4467;
                float _4472 = mad(_4440, _4426, _4421);
                precise float _4473 = _4392 * _4465;
                float _4476 = (_4406 || (_4465 == 0.0f)) ? 0.0f : _4473;
                precise float _4477 = _4363 * _4437;
                bool _4479 = _4437 == 0.0f;
                precise float _4482 = _4379 * _4437;
                precise float _4486 = _4471 * _4471;
                precise float _4487 = mad(_4463, _4426, _4418) - _4472;
                float _4491 = mad(asfloat(w49.x), mad(_4487, _4436, _4472), asfloat(w52.y));
                float _4492 = rsqrt(mad(_4409, _4409, mad(_4476, _4476, _4486)));
                precise float _4493 = _4371 * _4437;
                precise float _4497 = _4476 * _4492;
                bool _4499 = _4492 == 0.0f;
                float _4501 = ((_4476 == 0.0f) || _4499) ? 0.0f : _4497;
                precise float _4502 = _4471 * _4492;
                float _4505 = ((_4471 == 0.0f) || _4499) ? 0.0f : _4502;
                precise float _4506 = (-0.0f) - _4409;
                precise float _4507 = _4492 * _4506;
                float _4510 = (_4499 || (_4506 == 0.0f)) ? 0.0f : _4507;
                uint _4985;
                uint _4986;
                uint _4987;
                if (_4354 == 0u)
                {
                    _4985 = 0u;
                    _4986 = 0u;
                    _4987 = 0u;
                }
                else
                {
                    precise float _4511 = _1782 - _4491;
                    precise float _4512 = _4491 - _1782;
                    uint _4518;
                    uint _4520;
                    uint _4522;
                    uint _4904;
                    uint _4905;
                    uint _4906;
                    uint _4515 = 0u;
                    uint _4517 = 0u;
                    uint _4519 = 0u;
                    uint _4521 = 0u;
                    float _4557;
                    uint _4576;
                    bool _4772;
                    float _4780;
                    float _4789;
                    float _4798;
                    float _4806;
                    float _4815;
                    float _4824;
                    float _4833;
                    float _4855;
                    uint _4856;
                    float _4857;
                    uint _4858;
                    float _4859;
                    uint _4860;
                    uint _4534 = asuint(asfloat(table_lists.Load<uint>(((_245 + 2656u) >> 5u) << 2u)));
                    bool _4536 = (_4534 >> 31u) != 0u;
                    uint _4539 = min((_4536 ? 606783u : _4534), 999999u);
                    uint _4549 = _4536 ? (_4534 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_4534, 2097151u) << 2u)));
                    for (;;)
                    {
                        uint _4523 = _4515 * 144u;
                        const uint4 w78 = heap_ByteAddressBuffer(_4539).Load4(in_view(_4523 + 128u, _4549));
                        _4557 = asfloat(w78.x);
                        float _4566 = asfloat(w78.y);
                        _4576 = asuint(asfloat(w78.z));
                        const uint4 w79 = heap_ByteAddressBuffer(_4539).Load4(in_view(_4523 + 24u, _4549));
                        float _4621 = asfloat(w79.x);
                        const uint3 w80 = heap_ByteAddressBuffer(_4539).Load3(in_view(_4523, _4549));
                        precise float _4632 = _1780 - asfloat(w80.y);
                        precise float _4633 = _1782 - asfloat(w80.z);
                        precise float _4634 = _1777 - asfloat(w80.x);
                        precise float _4635 = (-0.0f) - _4632;
                        precise float _4637 = _4566 * _4633;
                        precise float _4642 = _4621 * _4634;
                        float4 _4656 = heap_Texture2D_float4(min(min(((asuint(asfloat(w78.w)) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float2(((_4621 == 0.0f) || (_4634 == 0.0f)) ? 0.0f : _4642, mad(_4635, asfloat(w79.y), 1.0f)), ((_4566 == 0.0f) || (_4633 == 0.0f)) ? 0.0f : _4637);
                        const uint3 w81 = heap_ByteAddressBuffer(_4539).Load3(in_view(_4523 + 80u, _4549));
                        float _4698 = asfloat(w81.x);
                        float _4707 = asfloat(w81.y);
                        float _4716 = asfloat(w81.z);
                        _4772 = _4576 != 1u;
                        const uint4 w82 = heap_ByteAddressBuffer(_4539).Load4(in_view(_4523 + 48u, _4549));
                        _4780 = asfloat(w82.y);
                        _4789 = asfloat(w82.z);
                        _4798 = asfloat(w82.w);
                        _4806 = asfloat(w79.w);
                        const uint2 w83 = heap_ByteAddressBuffer(_4539).Load2(in_view(_4523 + 40u, _4549));
                        _4815 = asfloat(w83.x);
                        _4824 = asfloat(w83.y);
                        _4833 = asfloat(w82.x);
                        const uint3 w84 = heap_ByteAddressBuffer(_4539).Load3(in_view(_4523 + 64u, _4549));
                        precise float _4834 = _4656.x - asfloat(w84.x);
                        precise float _4835 = _4656.z - asfloat(w84.z);
                        precise float _4836 = _4656.y - asfloat(w84.y);
                        precise float _4837 = _4834 * _4698;
                        precise float _4843 = _4836 * _4707;
                        precise float _4849 = _4835 * _4716;
                        const uint3 w85 = heap_ByteAddressBuffer(_4539).Load3(in_view(_4523 + 112u, _4549));
                        const uint3 w86 = heap_ByteAddressBuffer(_4539).Load3(in_view(_4523 + 96u, _4549));
                        _4855 = mad(clamp(((_4836 == 0.0f) || (_4707 == 0.0f)) ? 0.0f : _4843, 0.0f, 1.0f), asfloat(w85.y), asfloat(w86.y));
                        _4856 = asuint(_4855);
                        _4857 = mad(clamp(((_4835 == 0.0f) || (_4716 == 0.0f)) ? 0.0f : _4849, 0.0f, 1.0f), asfloat(w85.z), asfloat(w86.z));
                        _4858 = asuint(_4857);
                        _4859 = mad(clamp(((_4834 == 0.0f) || (_4698 == 0.0f)) ? 0.0f : _4837, 0.0f, 1.0f), asfloat(w85.x), asfloat(w86.x));
                        _4860 = asuint(_4859);
                        if (_4772)
                        {
                            uint _14096;
                            uint _14097;
                            uint _14098;
                            if (_4576 != 2u)
                            {
                                _14096 = _4856;
                                _14097 = _4860;
                                _14098 = _4858;
                            }
                            else
                            {
                                precise float _4880 = _4855 * _4855;
                                float _4882 = mad(_4857, _4857, mad(_4859, _4859, _4880));
                                float _4887 = asfloat((9.9999997473787516355514526367188e-05f < _4882) ? asuint(rsqrt(_4882)) : 0u);
                                precise float _4888 = _4887 * _4859;
                                bool _4889 = _4887 == 0.0f;
                                precise float _4894 = _4887 * _4855;
                                precise float _4899 = _4887 * _4857;
                                _14096 = asuint((_4889 || (_4855 == 0.0f)) ? 0.0f : _4894);
                                _14097 = asuint((_4889 || (_4859 == 0.0f)) ? 0.0f : _4888);
                                _14098 = asuint((_4889 || (_4857 == 0.0f)) ? 0.0f : _4899);
                            }
                            _4904 = _14096;
                            _4905 = _14097;
                            _4906 = _14098;
                        }
                        else
                        {
                            precise float _4861 = _4855 * _4855;
                            float _4862 = mad(_4859, _4859, _4861);
                            float _4867 = asfloat((9.9999997473787516355514526367188e-05f < _4862) ? asuint(rsqrt(_4862)) : 0u);
                            precise float _4868 = _4867 * _4859;
                            bool _4869 = _4867 == 0.0f;
                            precise float _4874 = _4867 * _4855;
                            _4904 = asuint((_4869 || (_4855 == 0.0f)) ? 0.0f : _4874);
                            _4905 = asuint((_4869 || (_4859 == 0.0f)) ? 0.0f : _4868);
                            _4906 = _4858;
                        }
                        precise float _4907 = _4511 - _4789;
                        precise float _4908 = _4833 + _4512;
                        float _4909 = asfloat(_4906);
                        precise float _4910 = _4824 * _4909;
                        float _4914 = ((_4824 == 0.0f) || (_4909 == 0.0f)) ? 0.0f : _4910;
                        uint _4516 = _4515 + 1u;
                        precise float _4915 = _4907 * _4798;
                        float _4920 = clamp(((_4907 == 0.0f) || (_4798 == 0.0f)) ? 0.0f : _4915, 0.0f, 1.0f);
                        uint _4921 = asuint(_4920);
                        precise float _4922 = _4908 * _4780;
                        float _4927 = clamp(((_4908 == 0.0f) || (_4780 == 0.0f)) ? 0.0f : _4922, 0.0f, 1.0f);
                        uint _4928 = asuint(_4927);
                        precise float _4931 = _4806 * _4927;
                        precise float _4944 = _4815 * _4920;
                        precise float _4952 = 1.0f - ((((_4921 | _4928) & 2147483647u) == 0u) ? asfloat(_4921 & _4928) : max(_4920, _4927));
                        float _4954 = asfloat((1.0f > _4920) ? 1065353216u : 0u);
                        precise float _4955 = _4557 * _4954;
                        float _4959 = _4955;
                        precise float _4960 = _4914 * _4952;
                        float _4965 = asfloat((0.0f < _4920) ? asuint(_4944) : asuint(_4931));
                        float _4966 = asfloat(_4905);
                        precise float _4967 = _4965 * _4966;
                        bool _4968 = _4965 == 0.0f;
                        float _4972 = asfloat(_4904);
                        precise float _4973 = _4965 * _4972;
                        _4518 = asuint(mad(((_4914 == 0.0f) || (_4952 == 0.0f)) ? 0.0f : _4960, _4959, asfloat(_4517)));
                        _4522 = asuint(mad((_4968 || (_4966 == 0.0f)) ? 0.0f : _4967, _4959, asfloat(_4521)));
                        _4520 = asuint(mad((_4968 || (_4972 == 0.0f)) ? 0.0f : _4973, _4959, asfloat(_4519)));
                        if (_4516 == _4354)
                        {
                            break;
                        }
                        else
                        {
                            _4515 = _4516;
                            _4517 = _4518;
                            _4519 = _4520;
                            _4521 = _4522;
                            continue;
                        }
                    }
                    _4985 = _4518;
                    _4986 = _4520;
                    _4987 = _4522;
                }
                precise float _4989 = asfloat(_4986) + (((_4371 == 0.0f) || _4479) ? 0.0f : _4493);
                precise float _4991 = asfloat(_4987) + (((_4363 == 0.0f) || _4479) ? 0.0f : _4477);
                precise float _4993 = asfloat(_4985) + (((_4379 == 0.0f) || _4479) ? 0.0f : _4482);
                precise float _4994 = _4505 * _4989;
                precise float _5001 = (-0.0f) - mad(_4510, _4993, mad(_4501, _4991, ((_4505 == 0.0f) || (_4989 == 0.0f)) ? 0.0f : _4994));
                float _5002 = mad(_4505, _5001, _4989);
                float _5003 = mad(_4501, _5001, _4991);
                float _5004 = mad(_4510, _5001, _4993);
                precise float _5005 = _5002 * _5002;
                float _5007 = mad(_5004, _5004, mad(_5003, _5003, _5005));
                bool _5008 = 0.001000000047497451305389404296875f < _5007;
                precise float _5009 = _4991 * _4991;
                float _5012 = _5008 ? rsqrt(_5007) : 0.0f;
                precise float _5017 = _5012 * _5003;
                bool _5018 = _5012 == 0.0f;
                float _5022 = _5008 ? ((_5018 || (_5003 == 0.0f)) ? 0.0f : _5017) : _5003;
                precise float _5023 = _5012 * _5002;
                float _5027 = _5008 ? ((_5018 || (_5002 == 0.0f)) ? 0.0f : _5023) : _5002;
                precise float _5028 = _5012 * _5004;
                float _5032 = _5008 ? ((_5018 || (_5004 == 0.0f)) ? 0.0f : _5028) : _5004;
                float _5034 = _5008 ? sqrt(_5008 ? mad(_4993, _4993, _5008 ? mad(_4989, _4989, _5008 ? _5009 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
                precise float _5035 = _5022 * _5034;
                bool _5037 = _5034 == 0.0f;
                precise float _5041 = _5027 * _5034;
                precise float _5046 = _5032 * _5034;
                precise float _5051 = _4491 - _1782;
                precise float _5052 = (_5008 ? (((_5032 == 0.0f) || _5037) ? 0.0f : _5046) : 0.0f) - _4993;
                precise float _5053 = (_5008 ? (((_5027 == 0.0f) || _5037) ? 0.0f : _5041) : 0.0f) - _4989;
                precise float _5054 = (_5008 ? (((_5022 == 0.0f) || _5037) ? 0.0f : _5035) : 0.0f) - _4991;
                float _5063 = asfloat(w51.y);
                float _5072 = asfloat(w51.z);
                precise float _5073 = asfloat(w51.x) + _5051;
                precise float _5074 = _5073 * _5063;
                float _5079 = clamp(((_5073 == 0.0f) || (_5063 == 0.0f)) ? 0.0f : _5074, 0.0f, 1.0f);
                precise float _5080 = _5072 * _5079;
                float _5084 = _5080;
                float _5085 = mad(_5084, _5052, _4993);
                float _5086 = mad(_5084, _5054, _4991);
                float _5087 = mad(_5084, _5053, _4989);
                precise float _5088 = _4197 - _5085;
                precise float _5089 = _4189 - _5086;
                precise float _5090 = _4193 - _5087;
                _14093 = asuint(mad(_5088, _4199, _5085));
                _14094 = asuint(mad(_5089, _4199, _5086));
                _14095 = asuint(mad(_5090, _4199, _5087));
            }
            else
            {
                _14093 = asuint(_4197);
                _14094 = asuint(_4189);
                _14095 = asuint(_4193);
            }
            _5097 = _14093;
            _5098 = _14094;
            _5099 = _14095;
        }
        else
        {
            _5097 = _3650;
            _5098 = _3651;
            _5099 = _3652;
        }
        uint _5100 = 280u + _2682;
        float _5108 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 280u));
        uint _5111 = min((_1237 + 64u), 2147483584u) >> 2u;
        float2 _5118 = asfloat(heap_ByteAddressBuffer(_1238).Load2(_5111 * 4 + 0));
        float _5119 = _5118.x;
        float _5122 = asfloat(_5099);
        precise float _5123 = _5108 * _5122;
        bool _5124 = _5108 == 0.0f;
        float _5127 = (_5124 || (_5122 == 0.0f)) ? 0.0f : _5123;
        float _5128 = asfloat(_5098);
        precise float _5129 = _5108 * _5128;
        float _5132 = (_5124 || (_5128 == 0.0f)) ? 0.0f : _5129;
        float _5133 = asfloat(_5097);
        precise float _5134 = _5108 * _5133;
        float _5137 = (_5124 || (_5133 == 0.0f)) ? 0.0f : _5134;
        bool _5138 = asuint(_5118.y) == 0u;
        precise float _5139 = _5127 * _5127;
        float _5141 = mad(_5137, _5137, mad(_5132, _5132, _5139));
        float _5146 = asfloat((0.001000000047497451305389404296875f < _5141) ? asuint(rsqrt(_5141)) : 0u);
        precise float _5147 = _5146 * _5132;
        bool _5148 = _5146 == 0.0f;
        float _5151 = (_5148 || (_5132 == 0.0f)) ? 0.0f : _5147;
        uint _5152 = asuint(_5151);
        precise float _5153 = _5146 * _5127;
        float _5156 = (_5148 || (_5127 == 0.0f)) ? 0.0f : _5153;
        uint _5157 = asuint(_5156);
        precise float _5158 = _5146 * _5137;
        float _5161 = (_5148 || (_5137 == 0.0f)) ? 0.0f : _5158;
        uint _5162 = asuint(_5161);
        uint _5557;
        uint _5558;
        uint _5559;
        if (_5138)
        {
            _5557 = 0u;
            _5558 = 0u;
            _5559 = 0u;
        }
        else
        {
            uint _5170 = (12616645u * ((_1574 << 8u) >> 8u)) + 1013904223u;
            uint _5174 = (12616645u * ((_2725 << 8u) >> 8u)) + 1013904223u;
            uint _5178 = (12616645u * ((_1579 << 8u) >> 8u)) + 1013904223u;
            uint _5184 = (((_5170 << 8u) >> 8u) * ((_5174 << 8u) >> 8u)) + ((12616645u * ((_1570 << 8u) >> 8u)) + 1013904223u);
            float _5186 = asfloat(_1029);
            precise float _5187 = 0.00999999977648258209228515625f * _5186;
            float _5190 = _5187;
            uint _5192 = (_5184 << 8u) >> 8u;
            uint _5196 = (_5192 * ((_5178 << 8u) >> 8u)) + _5170;
            uint _5199 = (_5196 << 8u) >> 8u;
            uint _5201 = (_5192 * _5199) + _5178;
            uint _5212 = asuint(asfloat(table_lists.Load<uint>(((_245 + 1760u) >> 5u) << 2u)));
            bool _5214 = (_5212 >> 31u) != 0u;
            uint _5217 = min((_5214 ? 606783u : _5212), 999999u);
            uint _5227 = _5214 ? (_5212 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_5212, 2097151u) << 2u)));
            uint _5228 = 1544u + _5227;
            float _5236 = asfloat(heap_ByteAddressBuffer(_5217).Load<uint>(_5227 + 1544u));
            uint _5241 = (_5199 * ((_5201 << 8u) >> 8u)) + _5174;
            uint _5242 = (_5196 >> 12u) ^ _5196;
            uint _5245 = min((_1237 + 80u), 2147483584u) >> 2u;
            float4 _5258 = asfloat(heap_ByteAddressBuffer(_1238).Load4(_5245 * 4 + 0));
            float _5259 = _5258.x;
            float _5261 = _5258.z;
            float _5262 = _5258.w;
            uint _5265 = min((_1237 + 96u), 2147483584u) >> 2u;
            float4 _5278 = asfloat(heap_ByteAddressBuffer(_1238).Load4(_5265 * 4 + 0));
            float _5279 = _5278.x;
            float _5281 = _5278.z;
            uint _5286 = min((_1237 + 112u), 2147483584u) >> 2u;
            float3 _5296 = asfloat(heap_ByteAddressBuffer(_1238).Load3(_5286 * 4 + 0));
            float _5297 = _5296.x;
            float _5299 = _5296.z;
            uint _5301 = (_5201 >> 12u) ^ _5201;
            uint _5302 = (_5241 >> 12u) ^ _5241;
            uint _5308 = (((_5242 << 8u) >> 8u) * ((_5302 << 8u) >> 8u)) + ((_5184 >> 12u) ^ _5184);
            precise float _5309 = _5236 * 0.15915493667125701904296875f;
            float _5311 = _5309;
            uint _5313 = (_5308 << 8u) >> 8u;
            uint _5317 = (_5313 * ((_5301 << 8u) >> 8u)) + _5242;
            precise float _5321 = 0.00999999977648258209228515625f * _5261;
            float _5323 = _5321;
            precise float _5324 = _5258.y - _5259;
            uint _5326 = (_5317 << 8u) >> 8u;
            uint _5330 = (12616645u * _5326) + 1013904223u;
            precise float _5332 = _5323 * _5311;
            precise float _5337 = _5323 * _5186;
            uint _5341 = (((_5313 * _5326) + _5301) << 8u) >> 8u;
            uint _5345 = (12616645u * _5341) + 1013904223u;
            precise float _5346 = 1.0f / _5324;
            precise float _5347 = sqrt(_5141) - _5259;
            float _5348 = mad(_5299, _5337, _5332);
            uint _5352 = (12616645u * ((((_5326 * _5341) + _5302) << 8u) >> 8u)) + 1013904223u;
            precise float _5353 = 0.00999999977648258209228515625f * _5262;
            float _5355 = _5353;
            float _5356 = float(16777215u & _5317);
            float _5357 = float(16777215u & _5308);
            precise float _5358 = _5278.w - _5281;
            uint _5364 = (((_5330 << 8u) >> 8u) * ((_5352 << 8u) >> 8u)) + ((12616645u * _5313) + 1013904223u);
            precise float _5365 = _5355 * _5311;
            precise float _5369 = _5347 * _5346;
            precise float _5375 = _5355 * _5186;
            precise float _5378 = 5.9604644775390625e-08f * _5357;
            float _5381 = _5378;
            uint _5383 = (_5364 << 8u) >> 8u;
            uint _5387 = (_5383 * ((_5345 << 8u) >> 8u)) + _5330;
            precise float _5388 = 5.9604644775390625e-08f * _5356;
            float _5390 = _5388;
            float4 _5409 = heap_Texture1D_float4(min(asuint(asfloat(w3.x)), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(((_5347 == 0.0f) || (_5346 == 0.0f)) ? 0.0f : _5369, 0.0f, 1.0f), 0.0f);
            float _5410 = _5409.y;
            float _5411 = mad(_5299, _5375, _5365);
            uint _5414 = (_5387 << 8u) >> 8u;
            uint _5416 = (_5383 * _5414) + _5345;
            precise float _5418 = _5296.y - _5297;
            precise float _5419 = _5278.y - _5279;
            uint _5424 = (_5414 * ((_5416 << 8u) >> 8u)) + _5352;
            uint _5425 = (_5387 >> 12u) ^ _5387;
            uint _5435 = (((_5425 << 8u) >> 8u) * ((((_5424 >> 12u) ^ _5424) << 8u) >> 8u)) + ((_5364 >> 12u) ^ _5364);
            float _5446 = mad(1.1920928955078125e-07f, float(16777215u & _5435), -1.0f);
            float _5447 = mad(1.1920928955078125e-07f, float(16777215u & ((((_5435 << 8u) >> 8u) * ((((_5416 >> 12u) ^ _5416) << 8u) >> 8u)) + _5425)), -1.0f);
            precise float _5448 = _5447 * _5447;
            float _5450 = rsqrt(mad(_5446, _5446, _5448));
            precise float _5451 = _5447 * _5450;
            bool _5453 = _5450 == 0.0f;
            float _5455 = ((_5447 == 0.0f) || _5453) ? 0.0f : _5451;
            precise float _5456 = _5446 * _5450;
            float _5459 = ((_5446 == 0.0f) || _5453) ? 0.0f : _5456;
            uint _5474 = min(asuint(asfloat(table_lists.Load<uint>(((_245 + 3840u) >> 5u) << 2u))), 999999u);
            uint _5477 = min(67u, 2047u);
            float4 _5482 = heap_Texture2D_float4(_5474).SampleLevel(heap_sampler(_5477), float2(mad(_5348, _5459, _5381), mad(_5348, _5455, _5390)), 0.0f);
            float _5484 = _5482.x;
            float _5485 = _5482.y;
            float _5486 = _5482.z;
            float4 _5487 = heap_Texture2D_float4(_5474).SampleLevel(heap_sampler(_5477), float2(mad(_5411, _5459, _5381), mad(_5411, _5455, _5390)), 0.0f);
            float _5492 = mad(_5410, _5418, _5297);
            float _5493 = mad(_5410, _5358, _5281);
            precise float _5494 = _5190 * _5492;
            bool _5495 = _5190 == 0.0f;
            float _5498 = (_5495 || (_5492 == 0.0f)) ? 0.0f : _5494;
            precise float _5499 = _5190 * _5493;
            float _5502 = (_5495 || (_5493 == 0.0f)) ? 0.0f : _5499;
            precise float _5505 = _5487.y - _5485;
            precise float _5506 = _5505 * 2.0f;
            precise float _5507 = _5487.x - _5484;
            precise float _5508 = _5507 * 2.0f;
            float _5509 = mad(_5410, _5419, _5279);
            float _5510 = mad(_5410, _5506, mad(_5485, 2.0f, -1.0f));
            precise float _5512 = _5487.z - _5486;
            precise float _5513 = _5512 * 2.0f;
            float _5514 = mad(_5410, _5508, mad(_5484, 2.0f, -1.0f));
            precise float _5515 = _5190 * _5509;
            float _5518 = (_5495 || (_5509 == 0.0f)) ? 0.0f : _5515;
            precise float _5519 = _5498 * _5510;
            float _5523 = ((_5498 == 0.0f) || (_5510 == 0.0f)) ? 0.0f : _5519;
            float _5524 = mad(_5410, _5513, mad(_5486, 2.0f, -1.0f));
            precise float _5525 = _5502 * _5514;
            float _5529 = ((_5502 == 0.0f) || (_5514 == 0.0f)) ? 0.0f : _5525;
            precise float _5530 = _5523 * _1755;
            bool _5531 = _5523 == 0.0f;
            precise float _5535 = _5523 * _1760;
            precise float _5539 = _5523 * _1746;
            precise float _5543 = _5518 * _5524;
            float _5547 = ((_5518 == 0.0f) || (_5524 == 0.0f)) ? 0.0f : _5543;
            _5557 = asuint(mad(_5547, _1754, mad(_5529, _1731, (_5531 || (_1746 == 0.0f)) ? 0.0f : _5539)));
            _5558 = asuint(mad(_5547, _1768, mad(_5529, _1743, (_5531 || (_1760 == 0.0f)) ? 0.0f : _5535)));
            _5559 = asuint(mad(_5547, _1766, mad(_5529, _1745, (_5531 || (_1755 == 0.0f)) ? 0.0f : _5530)));
        }
        uint _5562 = min((_1237 + 112u), 2147483584u) >> 2u;
        float4 _5575 = asfloat(heap_ByteAddressBuffer(_1238).Load4(_5562 * 4 + 0));
        float _5576 = _5575.x;
        float _5578 = _5575.z;
        bool _5581 = asuint(_5575.w) == 0u;
        uint _6128;
        uint _6129;
        uint _6130;
        uint _6131;
        if (_5581)
        {
            _6128 = _5162;
            _6129 = _5152;
            _6130 = _5157;
            _6131 = 0u;
        }
        else
        {
            precise float _5582 = _1766 + _1569;
            precise float _5584 = _1768 + _1573;
            precise float _5586 = _1754 + _1578;
            uint _5591 = (12616645u * ((_2725 << 8u) >> 8u)) + 1013904223u;
            uint _5599 = (12616645u * ((asuint(_5584) << 8u) >> 8u)) + 1013904223u;
            uint _5603 = (12616645u * ((asuint(_5586) << 8u) >> 8u)) + 1013904223u;
            uint _5609 = (((_5599 << 8u) >> 8u) * ((_5591 << 8u) >> 8u)) + ((12616645u * ((asuint(_5582) << 8u) >> 8u)) + 1013904223u);
            float _5610 = asfloat(_2726);
            precise float _5611 = 1.0f - _5610;
            float _5612 = sqrt(_5141);
            uint _5614 = (_5609 << 8u) >> 8u;
            uint _5618 = (_5614 * ((_5603 << 8u) >> 8u)) + _5599;
            uint _5623 = (_5618 << 8u) >> 8u;
            uint _5625 = (_5614 * _5623) + _5603;
            uint _5631 = (_5623 * ((_5625 << 8u) >> 8u)) + _5591;
            uint _5632 = (_5618 >> 12u) ^ _5618;
            uint _5642 = asuint(asfloat(table_lists.Load<uint>(((_245 + 1760u) >> 5u) << 2u)));
            bool _5644 = (_5642 >> 31u) != 0u;
            uint _5647 = min((_5644 ? 606783u : _5642), 999999u);
            uint _5657 = _5644 ? (_5642 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_5642, 2097151u) << 2u)));
            uint _5658 = 1544u + _5657;
            float _5665 = asfloat(heap_ByteAddressBuffer(_5647).Load<uint>(_5657 + 1544u));
            uint _5668 = min((_1237 + 128u), 2147483584u) >> 2u;
            float4 _5681 = asfloat(heap_ByteAddressBuffer(_1238).Load4(_5668 * 4 + 0));
            float _5682 = _5681.x;
            float _5683 = _5681.y;
            float _5684 = _5681.z;
            float _5685 = _5681.w;
            uint _5688 = min((_1237 + 144u), 2147483584u) >> 2u;
            float4 _5701 = asfloat(heap_ByteAddressBuffer(_1238).Load4(_5688 * 4 + 0));
            float _5702 = _5701.x;
            float _5704 = _5701.z;
            float _5705 = _5701.w;
            uint _5707 = (_5625 >> 12u) ^ _5625;
            uint _5708 = (_5631 >> 12u) ^ _5631;
            uint _5714 = (((_5632 << 8u) >> 8u) * ((_5708 << 8u) >> 8u)) + ((_5609 >> 12u) ^ _5609);
            uint _5716 = (_5714 << 8u) >> 8u;
            uint _5720 = (_5716 * ((_5707 << 8u) >> 8u)) + _5632;
            precise float _5724 = _5665 * 0.15915493667125701904296875f;
            float _5726 = _5724;
            precise float _5727 = 0.00999999977648258209228515625f * _5684;
            float _5729 = _5727;
            uint _5731 = (_5720 << 8u) >> 8u;
            uint _5735 = (12616645u * _5731) + 1013904223u;
            precise float _5736 = 0.00999999977648258209228515625f * _5685;
            float _5738 = _5736;
            float _5739 = float(16777215u & _5714);
            uint _5741 = (((_5716 * _5731) + _5707) << 8u) >> 8u;
            uint _5745 = (12616645u * _5741) + 1013904223u;
            precise float _5747 = 5.9604644775390625e-08f * _5739;
            float _5749 = _5747;
            uint _5753 = (12616645u * ((((_5731 * _5741) + _5708) << 8u) >> 8u)) + 1013904223u;
            float _5754 = float(16777215u & _5720);
            uint _5760 = (((_5735 << 8u) >> 8u) * ((_5753 << 8u) >> 8u)) + ((12616645u * _5716) + 1013904223u);
            precise float _5761 = 5.9604644775390625e-08f * _5754;
            float _5763 = _5761;
            uint _5765 = (_5760 << 8u) >> 8u;
            uint _5769 = (_5765 * ((_5745 << 8u) >> 8u)) + _5735;
            uint _5772 = (_5769 << 8u) >> 8u;
            uint _5774 = (_5765 * _5772) + _5745;
            uint _5780 = (_5772 * ((_5774 << 8u) >> 8u)) + _5753;
            uint _5781 = (_5769 >> 12u) ^ _5769;
            uint _5789 = (((_5781 << 8u) >> 8u) * ((((_5780 >> 12u) ^ _5780) << 8u) >> 8u)) + ((_5760 >> 12u) ^ _5760);
            precise float _5800 = _5729 * _5611;
            precise float _5805 = _5729 * _5726;
            precise float _5809 = _5738 * _5726;
            float _5814 = mad(1.1920928955078125e-07f, float(16777215u & _5789), -1.0f);
            precise float _5815 = _5683 - _5682;
            precise float _5816 = _5738 * _5611;
            float _5819 = mad(_5704, _5800, _5805);
            precise float _5821 = _5612 - _5682;
            precise float _5822 = 1.0f / _5815;
            float _5823 = mad(_5704, _5816, _5809);
            precise float _5824 = _5705 + 1.0f;
            float _5825 = mad(1.1920928955078125e-07f, float(16777215u & ((((_5789 << 8u) >> 8u) * ((((_5774 >> 12u) ^ _5774) << 8u) >> 8u)) + _5781)), -1.0f);
            precise float _5826 = _5824 * _5610;
            float _5830 = _5826;
            precise float _5831 = _5821 * _5822;
            precise float _5837 = _5825 * _5825;
            float _5857 = rsqrt(mad(_5814, _5814, _5837));
            precise float _5858 = _5814 * _5857;
            bool _5860 = _5857 == 0.0f;
            float _5862 = ((_5814 == 0.0f) || _5860) ? 0.0f : _5858;
            precise float _5863 = _5825 * _5857;
            float _5866 = ((_5825 == 0.0f) || _5860) ? 0.0f : _5863;
            uint _5880 = min(asuint(asfloat(table_lists.Load<uint>(((_245 + 3840u) >> 5u) << 2u))), 999999u);
            uint _5883 = min(67u, 2047u);
            float4 _5887 = heap_Texture2D_float4(_5880).SampleLevel(heap_sampler(_5883), float2(mad(_5819, _5862, _5749), mad(_5819, _5866, _5763)), 0.0f);
            float _5889 = _5887.z;
            precise float _5893 = _5705 + _5610;
            precise float _5894 = _5702 * _5889;
            float _5898 = ((_5702 == 0.0f) || (_5889 == 0.0f)) ? 0.0f : _5894;
            precise float _5899 = (-0.0f) - _5898;
            float _5901 = mad(heap_Texture1D_float4(min(asuint(asfloat(w3.x)), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(((_5821 == 0.0f) || (_5822 == 0.0f)) ? 0.0f : _5831, 0.0f, 1.0f), 0.0f).x, mad(heap_Texture2D_float4(_5880).SampleLevel(heap_sampler(_5883), float2(mad(_5823, _5862, _5749), mad(_5823, _5866, _5763)), 0.0f).z, _5701.y, _5899), _5898);
            precise float _5902 = 1.0f / _5893;
            precise float _5903 = _5830 * _5901;
            float _5907 = ((_5830 == 0.0f) || (_5901 == 0.0f)) ? 0.0f : _5903;
            precise float _5908 = _5907 * _5902;
            float _5912 = ((_5907 == 0.0f) || (_5902 == 0.0f)) ? 0.0f : _5908;
            uint _14089;
            uint _14090;
            uint _14091;
            uint _14092;
            if ((_2655 & 4u) != 0u)
            {
                _14089 = _5162;
                _14090 = _5152;
                _14091 = _5157;
                _14092 = asuint(_5912);
            }
            else
            {
                precise float _5914 = 0.15915493667125701904296875f * _5726;
                precise float _5916 = _1612 - _1170;
                uint _5918 = 220u + _1858;
                const uint4 w19 = heap_ByteAddressBuffer(_1848).Load4(in_view(224u, _1858));
                float _5933 = asfloat(w19.x);
                float _5941 = asfloat(w19.y);
                float _5949 = asfloat(w19.z);
                const uint3 w53 = heap_ByteAddressBuffer(_2672).Load3(in_view(160u, _2682));
                float _5957 = asfloat(w53.x);
                float _5965 = asfloat(w53.y);
                float _5973 = asfloat(w53.z);
                const uint2 w20 = heap_ByteAddressBuffer(_1848).Load2(in_view(240u, _1858));
                float _5989 = asfloat(w20.x);
                precise float _5998 = _5941 * _5726;
                float _6001 = _5998;
                precise float _6002 = (-0.0f) - trunc(_5914);
                float _6003 = mad(_5726, 0.15915493667125701904296875f, _6002);
                precise float _6004 = _1179 - _1170;
                float _6005 = mad(asfloat(heap_ByteAddressBuffer(_1848).Load<uint>(_1858 + 220u)), _5815, _5682);
                precise float _6006 = _5156 - _5965;
                precise float _6007 = _5965 * _6001;
                precise float _6012 = _5957 * _6001;
                precise float _6017 = _6003 - round(_6003);
                float _6019 = (_6003 == 0.0f) ? _6003 : _6017;
                precise float _6020 = _6019 * 6.283185482025146484375f;
                float _6022 = abs(_6019);
                precise float _6025 = _5151 - _5957;
                float _6026 = mad(_5989, _6006, _5965);
                precise float _6027 = (-0.0f) - (_6007);
                precise float _6029 = (-0.0f) - (_6012);
                precise float _6034 = _5612 - _6005;
                precise float _6035 = _5161 - _5973;
                float _6036 = mad(_5989, _6025, _5957);
                float4 _6054 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 4064u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(min(66u, 2047u)), float2(mad(_5933, _1569, _6029), mad(_5933, _1573, _6027)), 0.0f);
                float _6056 = _6054.x;
                float _6057 = _6054.y;
                precise float _6059 = 1.0f / _6004;
                float _6061 = mad(_5989, _6035, _5973);
                precise float _6063 = _6057 - _6056;
                precise float _6064 = _6054.z - _6057;
                precise float _6065 = _5916 * _6059;
                float _6072 = log2(clamp(((_5916 == 0.0f) || (_6059 == 0.0f)) ? 0.0f : _6065, 0.0f, 1.0f));
                precise float _6073 = _5683 - _6005;
                float _6074 = mad(mad(mad((_6022 == 0.5f) ? 0.0f : sin(_6020), 0.5f, 0.5f), _6064, _6063), mad((_6022 == 0.25f) ? 0.0f : cos(_6020), 0.5f, 0.5f), _6056);
                precise float _6075 = 1.0f / _6073;
                float _6076 = mad(asfloat(w19.w), _6074, 1.0f);
                precise float _6077 = _6076 * _6072;
                precise float _6082 = _6026 * _6026;
                precise float _6083 = _6034 * _6075;
                float _6088 = clamp(((_6034 == 0.0f) || (_6075 == 0.0f)) ? 0.0f : _6083, 0.0f, 1.0f);
                float _6089 = exp2(((_6076 == 0.0f) || (_6072 == 0.0f)) ? 0.0f : _6077);
                precise float _6091 = _6074 * _6088;
                float _6095 = _6091;
                precise float _6097 = _6095 * _6089;
                float _6101 = ((_6095 == 0.0f) || (_6089 == 0.0f)) ? 0.0f : _6097;
                float _6102 = rsqrt(mad(_6061, _6061, mad(_6036, _6036, _6082)));
                precise float _6103 = (-0.0f) - _6101;
                precise float _6105 = _5949 * _6101;
                precise float _6112 = _6061 * _6102;
                bool _6114 = _6102 == 0.0f;
                precise float _6118 = _6026 * _6102;
                precise float _6123 = _6036 * _6102;
                _14089 = asuint(((_6061 == 0.0f) || _6114) ? 0.0f : _6112);
                _14090 = asuint(((_6036 == 0.0f) || _6114) ? 0.0f : _6123);
                _14091 = asuint(((_6026 == 0.0f) || _6114) ? 0.0f : _6118);
                _14092 = asuint(mad(asfloat(w20.y), mad(_6103, _5949, _5912), ((_5949 == 0.0f) || (_6101 == 0.0f)) ? 0.0f : _6105));
            }
            _6128 = _14089;
            _6129 = _14090;
            _6130 = _14091;
            _6131 = _14092;
        }
        const uint2 w54 = heap_ByteAddressBuffer(_2672).Load2(in_view(772u, _2682));
        float _6140 = asfloat(w54.x);
        uint _6141 = 820u + _2682;
        uint _6150 = asuint(asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 820u)));
        precise float _6151 = _6140 * _2646;
        float _6154 = _6151;
        uint _6595;
        uint _6596;
        uint _6597;
        uint _6598;
        uint _6599;
        if ((_6150 & 4u) == 0u)
        {
            const uint3 w55 = heap_ByteAddressBuffer(_2672).Load3(in_view(1012u, _2682));
            float _6370 = asfloat(w55.x);
            float _6379 = asfloat(w55.y);
            float _6388 = asfloat(w55.z);
            uint _6389 = 1028u + _2682;
            float _6397 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 1028u));
            const uint3 w56 = heap_ByteAddressBuffer(_2672).Load3(in_view(976u, _2682));
            precise float _6398 = _1777 - asfloat(w56.x);
            precise float _6399 = _1780 - asfloat(w56.y);
            precise float _6400 = _1782 - asfloat(w56.z);
            precise float _6401 = _6370 * _6398;
            float _6405 = ((_6370 == 0.0f) || (_6398 == 0.0f)) ? 0.0f : _6401;
            precise float _6406 = _6379 * _6399;
            float _6410 = ((_6379 == 0.0f) || (_6399 == 0.0f)) ? 0.0f : _6406;
            precise float _6411 = _6388 * _6400;
            float _6415 = ((_6388 == 0.0f) || (_6400 == 0.0f)) ? 0.0f : _6411;
            precise float _6416 = _6397 * _6405;
            bool _6417 = _6397 == 0.0f;
            float _6420 = (_6417 || (_6405 == 0.0f)) ? 0.0f : _6416;
            float _6421 = mad(_6405, _6397, -0.5f);
            precise float _6423 = _6397 * _6410;
            float _6426 = (_6417 || (_6410 == 0.0f)) ? 0.0f : _6423;
            float _6427 = mad(_6410, _6397, -0.5f);
            precise float _6429 = _6397 * _6415;
            float _6432 = (_6417 || (_6415 == 0.0f)) ? 0.0f : _6429;
            float _6433 = mad(_6415, _6397, -0.5f);
            uint _6437 = 2147483647u & asuint(_6421);
            uint _6440 = 2147483647u & asuint(_6427);
            uint _6443 = 2147483647u & asuint(_6433);
            uint _14076;
            uint _14079;
            uint _14082;
            uint _14085;
            uint _14088;
            if ((abs(_6433) <= 0.5f) ? ((abs(_6427) <= 0.5f) ? (!(abs(_6421) <= 0.5f)) : true) : true)
            {
                _14076 = 0u;
                _14079 = 0u;
                _14082 = 0u;
                _14085 = 0u;
                _14088 = 0u;
            }
            else
            {
                float _6456 = (((_6437 | _6440) & 2147483647u) == 0u) ? asfloat(_6437 & _6440) : max(asfloat(_6437), asfloat(_6440));
                uint _6458 = asuint(_6456);
                precise float _6465 = (-0.5f) + ((((_6458 | _6443) & 2147483647u) == 0u) ? asfloat(_6458 & _6443) : max(_6456, asfloat(_6443)));
                precise float _6466 = (-5.0f) * _6465;
                uint _6470 = asuint(clamp(_6466, 0.0f, 1.0f));
                uint _14075;
                uint _14078;
                uint _14081;
                uint _14084;
                uint _14087;
                if (((1u & (_6150 >> 1u)) == 1u) ? (!(0.0f < _6154)) : true)
                {
                    float4 _6582 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 4320u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(_6420, _6426, _6432), 0.0f);
                    _14075 = asuint(_6582.x);
                    _14078 = asuint(_6582.y);
                    _14081 = asuint(_6582.z);
                    _14084 = 0u;
                    _14087 = _6470;
                }
                else
                {
                    uint _6486 = min(64u, 2047u);
                    float4 _6490 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 4320u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(_6486), float3(_6420, _6426, _6432), 0.0f);
                    float _6492 = _6490.x;
                    float _6494 = _6490.y;
                    float _6496 = _6490.z;
                    uint _6523 = 1052u + _2682;
                    precise float _6532 = 2.0f - asfloat(w54.y);
                    precise float _6533 = 1.0f / asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 1052u));
                    precise float _6534 = _6494 * _6494;
                    precise float _6538 = 1.0f - heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 3456u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(_6486), float3(_6420, _6426, _6432), 0.0f).x;
                    precise float _6539 = (-0.0f) - sqrt(mad(_6496, _6496, mad(_6492, _6492, _6534)));
                    float _6540 = mad(_6539, _6533, _6532);
                    float _6542 = log2(_6538);
                    float _6543 = min(_6540, 0.001000000047497451305389404296875f);
                    precise float _6551 = 1.0f / (((asuint(_6540) & 2147483647u) > 2139095040u) ? min(_6543, 1.0f) : max(_6543, min(max(_6540, 0.001000000047497451305389404296875f), 1.0f)));
                    precise float _6552 = _6542 * _6551;
                    precise float _6558 = 1.0f - exp2(((_6542 == 0.0f) || (_6551 == 0.0f)) ? 0.0f : _6552);
                    precise float _6559 = _6558 * _6154;
                    _14075 = asuint(_6492);
                    _14078 = asuint(_6494);
                    _14081 = asuint(_6496);
                    _14084 = asuint(clamp(((_6558 == 0.0f) || (_6154 == 0.0f)) ? 0.0f : _6559, 0.0f, 1.0f));
                    _14087 = _6470;
                }
                _14076 = _14075;
                _14079 = _14078;
                _14082 = _14081;
                _14085 = _14084;
                _14088 = _14087;
            }
            _6595 = _14076;
            _6596 = _14079;
            _6597 = _14082;
            _6598 = _14085;
            _6599 = _14088;
        }
        else
        {
            const uint3 w57 = heap_ByteAddressBuffer(_2672).Load3(in_view(1204u, _2682));
            float _6196 = asfloat(w57.x);
            float _6205 = asfloat(w57.y);
            float _6214 = asfloat(w57.z);
            uint _6215 = 1220u + _2682;
            float _6223 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 1220u));
            const uint3 w58 = heap_ByteAddressBuffer(_2672).Load3(in_view(1168u, _2682));
            precise float _6224 = _1777 - asfloat(w58.x);
            precise float _6225 = _1780 - asfloat(w58.y);
            precise float _6226 = _1782 - asfloat(w58.z);
            precise float _6227 = _6196 * _6224;
            float _6231 = ((_6196 == 0.0f) || (_6224 == 0.0f)) ? 0.0f : _6227;
            precise float _6232 = _6205 * _6225;
            float _6236 = ((_6205 == 0.0f) || (_6225 == 0.0f)) ? 0.0f : _6232;
            precise float _6237 = _6214 * _6226;
            float _6241 = ((_6214 == 0.0f) || (_6226 == 0.0f)) ? 0.0f : _6237;
            precise float _6242 = _6223 * _6231;
            bool _6243 = _6223 == 0.0f;
            float _6247 = mad(_6231, _6223, -0.5f);
            precise float _6249 = _6223 * _6236;
            float _6253 = mad(_6236, _6223, -0.5f);
            precise float _6255 = _6223 * _6241;
            float _6259 = mad(_6241, _6223, -0.5f);
            uint _6263 = 2147483647u & asuint(_6247);
            uint _6266 = 2147483647u & asuint(_6253);
            uint _6269 = 2147483647u & asuint(_6259);
            uint _14074;
            uint _14077;
            uint _14080;
            uint _14083;
            uint _14086;
            if ((abs(_6259) <= 0.5f) ? ((abs(_6253) <= 0.5f) ? (!(abs(_6247) <= 0.5f)) : true) : true)
            {
                _14074 = 0u;
                _14077 = 0u;
                _14080 = 0u;
                _14083 = 0u;
                _14086 = 0u;
            }
            else
            {
                float _6282 = (((_6263 | _6266) & 2147483647u) == 0u) ? asfloat(_6263 & _6266) : max(asfloat(_6263), asfloat(_6266));
                uint _6284 = asuint(_6282);
                precise float _6291 = (-0.5f) + ((((_6284 | _6269) & 2147483647u) == 0u) ? asfloat(_6284 & _6269) : max(_6282, asfloat(_6269)));
                precise float _6292 = (-10.0f) * _6291;
                float4 _6314 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 4000u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3((_6243 || (_6231 == 0.0f)) ? 0.0f : _6242, (_6243 || (_6236 == 0.0f)) ? 0.0f : _6249, (_6243 || (_6241 == 0.0f)) ? 0.0f : _6255), 0.0f);
                float _6322 = _6314.w;
                precise float _6323 = _6322 * _6154;
                _14074 = asuint(_6314.x);
                _14077 = asuint(_6314.y);
                _14080 = asuint(_6314.z);
                _14083 = asuint(clamp(((_6322 == 0.0f) || (_6154 == 0.0f)) ? 0.0f : _6323, 0.0f, 1.0f));
                _14086 = asuint(clamp(_6292, 0.0f, 1.0f));
            }
            _6595 = _14074;
            _6596 = _14077;
            _6597 = _14080;
            _6598 = _14083;
            _6599 = _14086;
        }
        float _6600 = asfloat(_6598);
        uint _6742;
        uint _6743;
        uint _6744;
        uint _6745;
        if (0.0f < _6600)
        {
            uint _6602 = 972u + _2682;
            float _6610 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 972u));
            const uint3 w59 = heap_ByteAddressBuffer(_2672).Load3(in_view(1300u, _2682));
            float _6646 = asfloat(w59.x);
            float _6655 = asfloat(w59.y);
            float _6664 = asfloat(w59.z);
            uint _6665 = 1316u + _2682;
            float _6673 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 1316u));
            const uint3 w60 = heap_ByteAddressBuffer(_2672).Load3(in_view(1264u, _2682));
            precise float _6674 = _1777 - asfloat(w60.x);
            precise float _6675 = _1782 - asfloat(w60.z);
            precise float _6676 = _1780 - asfloat(w60.y);
            precise float _6677 = _6646 * _6674;
            float _6681 = ((_6646 == 0.0f) || (_6674 == 0.0f)) ? 0.0f : _6677;
            precise float _6682 = _6664 * _6675;
            float _6686 = ((_6664 == 0.0f) || (_6675 == 0.0f)) ? 0.0f : _6682;
            precise float _6687 = _6655 * _6676;
            float _6691 = ((_6655 == 0.0f) || (_6676 == 0.0f)) ? 0.0f : _6687;
            precise float _6692 = _6673 * _6681;
            bool _6693 = _6673 == 0.0f;
            precise float _6697 = _6673 * _6686;
            precise float _6701 = _6673 * _6691;
            float4 _6722 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 5632u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3((_6693 || (_6681 == 0.0f)) ? 0.0f : _6692, (_6693 || (_6691 == 0.0f)) ? 0.0f : _6701, (_6693 || (_6686 == 0.0f)) ? 0.0f : _6697), 0.0f);
            float _6727 = asfloat(_6595);
            precise float _6728 = (-0.0f) - _6727;
            float _6730 = asfloat(_6596);
            precise float _6731 = (-0.0f) - _6730;
            float _6733 = asfloat(_6597);
            precise float _6734 = (-0.0f) - _6733;
            _6742 = asuint(mad(mad(_6722.x, _6610, _6728), _6600, _6727));
            _6743 = asuint(mad(mad(_6722.y, _6610, _6731), _6600, _6730));
            _6744 = asuint(mad(mad(_6722.z, _6610, _6734), _6600, _6733));
            _6745 = 1065353216u;
        }
        else
        {
            _6742 = _6595;
            _6743 = _6596;
            _6744 = _6597;
            _6745 = _6599;
        }
        float _6746 = asfloat(_6745);
        uint _7015;
        uint _7016;
        uint _7017;
        uint _7018;
        if (1.0f > _6746)
        {
            const uint4 w61 = heap_ByteAddressBuffer(_2672).Load4(in_view(1112u, _2682));
            float _6783 = asfloat(w61.w);
            uint _6784 = 1108u + _2682;
            float _6792 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 1108u));
            float _6801 = asfloat(w61.x);
            float _6810 = asfloat(w61.y);
            const uint3 w62 = heap_ByteAddressBuffer(_2672).Load3(in_view(1072u, _2682));
            precise float _6811 = _1777 - asfloat(w62.x);
            precise float _6812 = _1780 - asfloat(w62.y);
            precise float _6813 = _1782 - asfloat(w62.z);
            precise float _6814 = _6783 * _6811;
            bool _6815 = _6783 == 0.0f;
            float _6818 = (_6815 || (_6811 == 0.0f)) ? 0.0f : _6814;
            precise float _6819 = _6783 * _6812;
            float _6822 = (_6815 || (_6812 == 0.0f)) ? 0.0f : _6819;
            precise float _6823 = _6783 * _6813;
            float _6826 = (_6815 || (_6813 == 0.0f)) ? 0.0f : _6823;
            precise float _6827 = _6792 * _6818;
            float _6832 = mad(_6818, _6792, -0.5f);
            float _6834 = mad(_6822, _6801, -0.5f);
            float _6836 = mad(_6826, _6810, -0.5f);
            precise float _6838 = _6801 * _6822;
            precise float _6843 = _6810 * _6826;
            uint _6854 = 2147483647u & asuint(_6832);
            uint _6855 = 2147483647u & asuint(_6834);
            uint _6856 = 2147483647u & asuint(_6836);
            uint _14070;
            uint _14071;
            uint _14072;
            uint _14073;
            if ((abs(_6836) <= 0.5f) ? ((abs(_6834) <= 0.5f) ? (!(abs(_6832) <= 0.5f)) : true) : true)
            {
                _14070 = _6742;
                _14071 = _6743;
                _14072 = _6744;
                _14073 = _6745;
            }
            else
            {
                float _6869 = (((_6854 | _6855) & 2147483647u) == 0u) ? asfloat(_6854 & _6855) : max(asfloat(_6854), asfloat(_6855));
                uint _6871 = asuint(_6869);
                precise float _6878 = (-0.5f) + ((((_6871 | _6856) & 2147483647u) == 0u) ? asfloat(_6871 & _6856) : max(_6869, asfloat(_6856)));
                float4 _6896 = heap_Texture3D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 3104u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float3(((_6792 == 0.0f) || (_6818 == 0.0f)) ? 0.0f : _6827, ((_6801 == 0.0f) || (_6822 == 0.0f)) ? 0.0f : _6838, ((_6810 == 0.0f) || (_6826 == 0.0f)) ? 0.0f : _6843), 0.0f);
                const uint4 w63 = heap_ByteAddressBuffer(_2672).Load4(in_view(840u, _2682));
                float _6909 = asfloat(w63.x);
                float _6918 = asfloat(w63.y);
                float _6927 = asfloat(w63.z);
                float _6936 = asfloat(w63.w);
                const uint2 w64 = heap_ByteAddressBuffer(_2672).Load2(in_view(856u, _2682));
                float _6945 = asfloat(w64.x);
                uint _6955 = 968u + _2682;
                float _6963 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 968u));
                precise float _6964 = _6936 * _1782;
                precise float _6970 = asfloat(w64.y) - _6945;
                float _6971 = mad(_6970, clamp(((_6936 == 0.0f) || (_1782 == 0.0f)) ? 0.0f : _6964, 0.0f, 1.0f), _6945);
                precise float _6972 = _6927 * _6971;
                bool _6974 = _6971 == 0.0f;
                precise float _6977 = (-0.0f) - _6971;
                precise float _6980 = _6918 * _6971;
                precise float _6986 = _6909 * _6971;
                float _6992 = mad(_6977, _6927, _6896.z);
                float _6993 = mad(_6977, _6918, _6896.y);
                float _6994 = mad(_6977, _6909, _6896.x);
                precise float _6995 = (-0.0f) - _6992;
                precise float _6998 = (-0.0f) - _6994;
                precise float _7001 = (-0.0f) - _6993;
                precise float _7010 = (-10.0f) * _6878;
                _14070 = asuint(mad(mad(_6998, _6963, mad(_6977, _6909, asfloat(_6742))), _6746, mad(_6963, _6994, ((_6909 == 0.0f) || _6974) ? 0.0f : _6986)));
                _14071 = asuint(mad(mad(_7001, _6963, mad(_6977, _6918, asfloat(_6743))), _6746, mad(_6963, _6993, ((_6918 == 0.0f) || _6974) ? 0.0f : _6980)));
                _14072 = asuint(mad(mad(_6995, _6963, mad(_6977, _6927, asfloat(_6744))), _6746, mad(_6963, _6992, ((_6927 == 0.0f) || _6974) ? 0.0f : _6972)));
                _14073 = asuint(clamp(_7010, 0.0f, 1.0f));
            }
            _7015 = _14070;
            _7016 = _14071;
            _7017 = _14072;
            _7018 = _14073;
        }
        else
        {
            _7015 = _6742;
            _7016 = _6743;
            _7017 = _6744;
            _7018 = _6745;
        }
        uint _8457;
        uint _8458;
        uint _8459;
        if (0.0f == _6600)
        {
            const uint4 w65 = heap_ByteAddressBuffer(_2672).Load4(in_view(864u, _2682));
            float _7046 = asfloat(w65.z);
            float _7055 = asfloat(w65.w);
            const uint4 w66 = heap_ByteAddressBuffer(_2672).Load4(in_view(880u, _2682));
            float _7082 = asfloat(w66.z);
            float _7091 = asfloat(w66.w);
            precise float _7092 = _1777 - asfloat(w65.x);
            precise float _7093 = _1780 - asfloat(w66.y);
            precise float _7094 = _1777 - asfloat(w66.x);
            precise float _7095 = _1780 - asfloat(w65.y);
            precise float _7096 = _7046 * _7092;
            bool _7097 = _7046 == 0.0f;
            precise float _7101 = _7082 * _7093;
            bool _7102 = _7082 == 0.0f;
            precise float _7106 = _7082 * _7094;
            precise float _7110 = _7046 * _7095;
            uint _7126 = min(66u, 2047u);
            const uint3 w8 = table_lists.Load3(in_list(_245, 724u));
            float4 _7130 = heap_Texture2D_float4(min(asuint(asfloat(w8.z)), 999999u)).SampleLevel(heap_sampler(_7126), float2((_7102 || (_7094 == 0.0f)) ? 0.0f : _7106, (_7102 || (_7093 == 0.0f)) ? 0.0f : _7101), 0.0f);
            float _7132 = _7130.x;
            float _7133 = _7130.y;
            float _7134 = _7130.z;
            const uint4 w67 = heap_ByteAddressBuffer(_2672).Load4(in_view(896u, _2682));
            float _7142 = asfloat(w67.x);
            float _7151 = asfloat(w67.y);
            const uint4 w68 = heap_ByteAddressBuffer(_2672).Load4(in_view(952u, _2682));
            uint _7170 = asuint(asfloat(w68.w));
            precise float _7172 = _7151 * _7134;
            float _7176 = ((_7151 == 0.0f) || (_7134 == 0.0f)) ? 0.0f : _7172;
            precise float _7177 = _7142 * _7133;
            float _7181 = ((_7142 == 0.0f) || (_7133 == 0.0f)) ? 0.0f : _7177;
            precise float _7182 = _7091 * _7132;
            float _7186 = ((_7091 == 0.0f) || (_7132 == 0.0f)) ? 0.0f : _7182;
            uint _7540;
            uint _7541;
            uint _7542;
            uint _7543;
            uint _7544;
            uint _7545;
            if (_7170 == 0u)
            {
                _7540 = 0u;
                _7541 = 0u;
                _7542 = 0u;
                _7543 = 0u;
                _7544 = 0u;
                _7545 = 0u;
            }
            else
            {
                float4 _7200 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 4896u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(_7126), float2((_7097 || (_7092 == 0.0f)) ? 0.0f : _7096, (_7097 || (_7095 == 0.0f)) ? 0.0f : _7110), 0.0f);
                float _7202 = _7200.x;
                float _7203 = _7200.y;
                float _7204 = _7200.z;
                precise float _7205 = _7203 * _7203;
                float _7206 = mad(_7203, 2.0f, -1.0f);
                float _7207 = mad(_7202, 2.0f, -1.0f);
                precise float _7209 = _7055 * _7206;
                bool _7210 = _7055 == 0.0f;
                float _7213 = (_7210 || (_7206 == 0.0f)) ? 0.0f : _7209;
                precise float _7214 = _7055 * _7207;
                float _7217 = (_7210 || (_7207 == 0.0f)) ? 0.0f : _7214;
                float _7218 = mad(_7204, _7204, mad(_7202, _7202, _7205));
                bool _7219 = 0.001000000047497451305389404296875f < _7218;
                uint _7222 = 0u;
                uint _7224 = 0u;
                uint _7226 = 0u;
                uint _7228 = 0u;
                uint _7230 = 0u;
                uint _7232 = 0u;
                uint _7234 = 0u;
                uint _7223;
                uint _7225;
                uint _7227;
                uint _7229;
                uint _7231;
                uint _7233;
                uint _7235;
                bool _7539;
                uint _7247 = asuint(asfloat(w5.z));
                bool _7249 = (_7247 >> 31u) != 0u;
                uint _7252 = min((_7249 ? 606783u : _7247), 999999u);
                uint _7262 = _7249 ? (_7247 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_7247, 2097151u) << 2u)));
                float _7438 = _7219 ? rsqrt(_7218) : 0.0f;
                precise float _7439 = _7438 * _7202;
                bool _7440 = _7438 == 0.0f;
                float _7444 = _7219 ? ((_7440 || (_7202 == 0.0f)) ? 0.0f : _7439) : 0.0f;
                precise float _7445 = _7438 * _7203;
                float _7449 = _7219 ? ((_7440 || (_7203 == 0.0f)) ? 0.0f : _7445) : 0.0f;
                precise float _7450 = _7438 * _7204;
                float _7454 = _7219 ? ((_7440 || (_7204 == 0.0f)) ? 0.0f : _7450) : 0.0f;
                for (;;)
                {
                    uint _7236 = _7222 * 60u;
                    const uint4 w87 = heap_ByteAddressBuffer(_7252).Load4(in_view(_7236 + 32u, _7262));
                    float _7314 = asfloat(w87.z);
                    const uint4 w88 = heap_ByteAddressBuffer(_7252).Load4(in_view(_7236 + 16u, _7262));
                    float _7332 = asfloat(w88.x);
                    const uint2 w89 = heap_ByteAddressBuffer(_7252).Load2(in_view(_7236 + 52u, _7262));
                    float _7350 = asfloat(w89.x);
                    float _7359 = asfloat(w89.y);
                    const uint4 w90 = heap_ByteAddressBuffer(_7252).Load4(in_view(_7236, _7262));
                    precise float _7360 = _1780 - asfloat(w90.y);
                    precise float _7361 = _1777 - asfloat(w90.x);
                    precise float _7362 = _1782 - asfloat(w90.z);
                    precise float _7363 = _7360 + _7213;
                    precise float _7364 = _7361 + _7217;
                    precise float _7365 = _7332 * _7363;
                    bool _7367 = _7363 == 0.0f;
                    precise float _7370 = _7314 * _7363;
                    precise float _7376 = (-0.0f) - asfloat(w88.y);
                    precise float _7377 = (-0.0f) - mad(asfloat(w90.w), _7364, ((_7332 == 0.0f) || _7367) ? 0.0f : _7365);
                    float _7378 = mad(_7376, _7362, _7377);
                    float _7379 = mad(asfloat(w87.w), _7362, mad(asfloat(w87.y), _7364, ((_7314 == 0.0f) || _7367) ? 0.0f : _7370));
                    precise float _7380 = _7350 * _7378;
                    bool _7381 = _7350 == 0.0f;
                    precise float _7385 = _7350 * _7379;
                    float4 _7402 = heap_Texture2D_float4(min(asuint(asfloat(w8.x)), 999999u)).SampleLevel(heap_sampler(_7126), float2((_7381 || (_7379 == 0.0f)) ? 0.0f : _7385, (_7381 || (_7378 == 0.0f)) ? 0.0f : _7380), 0.0f);
                    float _7404 = _7402.x;
                    float _7405 = _7402.y;
                    float _7406 = _7402.z;
                    float _7415 = asfloat(w88.z);
                    float _7425 = asfloat(w88.w);
                    float _7435 = asfloat(w87.x);
                    precise float _7459 = _7359 * _7186;
                    bool _7460 = _7359 == 0.0f;
                    float _7463 = (_7460 || (_7186 == 0.0f)) ? 0.0f : _7459;
                    precise float _7464 = _7359 * _7181;
                    float _7467 = (_7460 || (_7181 == 0.0f)) ? 0.0f : _7464;
                    precise float _7468 = _7359 * _7176;
                    float _7471 = (_7460 || (_7176 == 0.0f)) ? 0.0f : _7468;
                    _7223 = _7222 + 1u;
                    _7235 = (abs(_7415) > abs(asfloat(_7234))) ? asuint(_7415) : _7234;
                    precise float _7472 = _7463 * _7404;
                    float _7476 = ((_7463 == 0.0f) || (_7404 == 0.0f)) ? 0.0f : _7472;
                    precise float _7477 = _7467 * _7405;
                    float _7481 = ((_7467 == 0.0f) || (_7405 == 0.0f)) ? 0.0f : _7477;
                    precise float _7482 = _7471 * _7406;
                    float _7486 = ((_7471 == 0.0f) || (_7406 == 0.0f)) ? 0.0f : _7482;
                    precise float _7492 = _7476 * _7444;
                    float _7496 = ((_7476 == 0.0f) || (_7444 == 0.0f)) ? 0.0f : _7492;
                    uint _7497 = asuint(_7496);
                    precise float _7498 = _7481 * _7449;
                    float _7502 = ((_7481 == 0.0f) || (_7449 == 0.0f)) ? 0.0f : _7498;
                    uint _7503 = asuint(_7502);
                    precise float _7504 = _7486 * _7454;
                    float _7508 = ((_7486 == 0.0f) || (_7454 == 0.0f)) ? 0.0f : _7504;
                    uint _7509 = asuint(_7508);
                    _7229 = (abs(_7425) > abs(asfloat(_7228))) ? asuint(_7425) : _7228;
                    _7233 = asuint((((_7232 | _7497) & 2147483647u) == 0u) ? asfloat(_7232 & _7497) : max(asfloat(_7232), _7496));
                    _7231 = asuint((((_7230 | _7503) & 2147483647u) == 0u) ? asfloat(_7230 & _7503) : max(asfloat(_7230), _7502));
                    _7225 = asuint((((_7224 | _7509) & 2147483647u) == 0u) ? asfloat(_7224 & _7509) : max(asfloat(_7224), _7508));
                    _7227 = (abs(_7435) > abs(asfloat(_7226))) ? asuint(_7435) : _7226;
                    _7539 = _7223 >= _7170;
                    if (_7539)
                    {
                        break;
                    }
                    else
                    {
                        _7222 = _7223;
                        _7224 = _7225;
                        _7226 = _7227;
                        _7228 = _7229;
                        _7230 = _7231;
                        _7232 = _7233;
                        _7234 = _7235;
                        continue;
                    }
                }
                _7540 = _7225;
                _7541 = _7227;
                _7542 = _7229;
                _7543 = _7231;
                _7544 = _7233;
                _7545 = _7235;
            }
            precise float _7548 = asfloat(_7543) + asfloat(_7544);
            precise float _7550 = _7548 + asfloat(_7540);
            float _7553 = mad(_7550, asfloat(_7545), asfloat(_7015));
            float _7557 = mad(_7550, asfloat(_7542), asfloat(_7016));
            float _7561 = mad(_7550, asfloat(_7541), asfloat(_7017));
            float _7563 = asfloat(_7018);
            uint _14064;
            uint _14065;
            uint _14066;
            if (1.0f > _7563)
            {
                uint _7574 = min(asuint(asfloat(table_lists.Load<uint>(((_245 + 4704u) >> 5u) << 2u))), 999999u);
                uint _7577_dummy_parameter;
                uint _7578;
                spvTextureSize(heap_Texture2D_float4(_7574), 0u, _7578);
                uint4 _7579 = uint4(spvTextureSize(heap_Texture2D_float4(_7574), 0u, _7577_dummy_parameter), _4217, _7578);
                uint _7583 = _7579.x - 1u;
                uint _7590 = ((_7583 >> 2u) & 16383u) | ((_7579.y - 1u) << 14u);
                const uint4 w69 = heap_ByteAddressBuffer(_2672).Load4(in_view(936u, _2682));
                float _7637 = asfloat(w69.y);
                float _7655 = asfloat(w69.w);
                float _7664 = asfloat(w68.x);
                float _7673 = asfloat(w68.y);
                uint _7677 = 12u & 31u;
                uint _7681 = 680u + _2682;
                uint _7690 = asuint(asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 680u)));
                const uint4 w70 = heap_ByteAddressBuffer(_2672).Load4(in_view(912u, _2682));
                precise float _7691 = _1777 - asfloat(w70.y);
                precise float _7692 = _1780 - asfloat(w70.z);
                precise float _7693 = _7637 * _7691;
                float _7697 = ((_7637 == 0.0f) || (_7691 == 0.0f)) ? 0.0f : _7693;
                precise float _7698 = (-0.0f) - _7692;
                float _7699 = mad(_7698, asfloat(w69.z), 1.0f);
                float4 _7706 = heap_Texture2D_float4(_7574).GatherRed(s0, float2(_7697, _7699));
                float _7707 = _7706.x;
                float _7708 = _7706.y;
                float _7709 = _7706.z;
                float _7710 = _7706.w;
                uint _7713 = 14u & 31u;
                uint _7720 = spvBitfieldUExtract(2415923116u | ((_7579.w - 1u) << 16u), _7677, min((4u & 31u), (32u - _7677))) & 31u;
                const uint4 w71 = heap_ByteAddressBuffer(_2672).Load4(in_view(840u, _2682));
                float _7732 = asfloat(w71.x);
                float _7740 = asfloat(w71.y);
                float _7748 = asfloat(w71.z);
                float _7756 = asfloat(w71.w);
                const uint2 w72 = heap_ByteAddressBuffer(_2672).Load2(in_view(856u, _2682));
                float _7764 = asfloat(w72.x);
                uint _7773 = _7690 << 1u;
                float _7777 = frac(mad(float(int((spvBitfieldUExtract(_7590, _7713, min((16u & 31u), (32u - _7713))) + 1u) >> _7720)), _7699, -0.5f));
                float _7779 = (_7777 >= 1.0f) ? 0.999999940395355224609375f : _7777;
                float _7780 = frac(mad(float(int((((((_7583 << 30u) >> 30u) | (_7590 << 2u)) & 65535u) + 1u) >> _7720)), _7697, -0.5f));
                float _7782 = (_7780 >= 1.0f) ? 0.999999940395355224609375f : _7780;
                precise float _7783 = _7708 - _7709;
                precise float _7784 = _7707 - _7710;
                precise float _7785 = _7709 - _7710;
                precise float _7786 = _7673 * _7707;
                bool _7787 = _7673 == 0.0f;
                precise float _7791 = _7783 - _7784;
                precise float _7792 = _7673 * _7784;
                precise float _7796 = (-0.0f) - _7673;
                precise float _7797 = (-0.0f) - ((_7787 || (_7707 == 0.0f)) ? 0.0f : _7786);
                precise float _7799 = _7673 * _7785;
                precise float _7803 = _7655 * (-2.0f);
                float _7805 = _7803;
                precise float _7806 = _7673 * _7791;
                float _7810 = mad(_7785, _7782, _7710);
                precise float _7812 = _7708 - _7707;
                float _7813 = mad((_7787 || (_7791 == 0.0f)) ? 0.0f : _7806, _7782, (_7787 || (_7784 == 0.0f)) ? 0.0f : _7792);
                precise float _7814 = _7664 + _7664;
                float _7815 = mad(mad(_7673, _7708, mad(_7796, _7785, _7797)), _7779, (_7787 || (_7785 == 0.0f)) ? 0.0f : _7799);
                precise float _7816 = _7655 + _7655;
                precise float _7818 = _7805 * _7813;
                float _7822 = ((_7805 == 0.0f) || (_7813 == 0.0f)) ? 0.0f : _7818;
                precise float _7823 = asfloat(w72.y) - _7764;
                precise float _7824 = _7814 * _7815;
                bool _7825 = _7814 == 0.0f;
                float _7828 = (_7825 || (_7815 == 0.0f)) ? 0.0f : _7824;
                precise float _7829 = _7814 * _7816;
                float _7832 = _7829;
                precise float _7833 = mad(_7812, _7782, _7707) - _7810;
                precise float _7834 = _7822 * _7822;
                precise float _7835 = _7756 * _1782;
                float _7843 = mad(_7823, clamp(((_7756 == 0.0f) || (_1782 == 0.0f)) ? 0.0f : _7835, 0.0f, 1.0f), _7764);
                float _7844 = mad(asfloat(w69.x), mad(_7833, _7779, _7810), asfloat(w70.w));
                precise float _7846 = _7732 * _7843;
                bool _7848 = _7843 == 0.0f;
                precise float _7851 = _7740 * _7843;
                precise float _7855 = _7748 * _7843;
                float _7859 = rsqrt(mad(_7832, _7832, mad(_7828, _7828, _7834)));
                precise float _7860 = (-0.0f) - _7832;
                precise float _7861 = _7859 * _7860;
                bool _7862 = _7859 == 0.0f;
                float _7865 = (_7862 || (_7860 == 0.0f)) ? 0.0f : _7861;
                precise float _7866 = _7828 * _7859;
                float _7869 = ((_7828 == 0.0f) || _7862) ? 0.0f : _7866;
                precise float _7870 = _7822 * _7859;
                float _7873 = ((_7822 == 0.0f) || _7862) ? 0.0f : _7870;
                uint _8346;
                uint _8347;
                uint _8348;
                if (_7690 >= _7773)
                {
                    _8346 = 0u;
                    _8347 = 0u;
                    _8348 = 0u;
                }
                else
                {
                    precise float _7874 = _1782 - _7844;
                    precise float _7875 = _7844 - _1782;
                    uint _7881;
                    uint _7883;
                    uint _7885;
                    uint _8265;
                    uint _8266;
                    uint _8267;
                    uint _7878 = _7690;
                    uint _7880 = 0u;
                    uint _7882 = 0u;
                    uint _7884 = 0u;
                    float _7919;
                    uint _7938;
                    bool _8133;
                    float _8141;
                    float _8150;
                    float _8159;
                    float _8167;
                    float _8176;
                    float _8185;
                    float _8194;
                    float _8216;
                    uint _8217;
                    float _8218;
                    uint _8219;
                    float _8220;
                    uint _8221;
                    uint _7896 = asuint(asfloat(table_lists.Load<uint>(((_245 + 2656u) >> 5u) << 2u)));
                    bool _7898 = (_7896 >> 31u) != 0u;
                    uint _7901 = min((_7898 ? 606783u : _7896), 999999u);
                    uint _7911 = _7898 ? (_7896 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_7896, 2097151u) << 2u)));
                    for (;;)
                    {
                        uint _7886 = _7878 * 144u;
                        const uint4 w91 = heap_ByteAddressBuffer(_7901).Load4(in_view(_7886 + 128u, _7911));
                        _7919 = asfloat(w91.x);
                        float _7928 = asfloat(w91.y);
                        _7938 = asuint(asfloat(w91.z));
                        const uint4 w92 = heap_ByteAddressBuffer(_7901).Load4(in_view(_7886 + 24u, _7911));
                        float _7983 = asfloat(w92.x);
                        const uint3 w93 = heap_ByteAddressBuffer(_7901).Load3(in_view(_7886, _7911));
                        precise float _7994 = _1780 - asfloat(w93.y);
                        precise float _7995 = _1782 - asfloat(w93.z);
                        precise float _7996 = _1777 - asfloat(w93.x);
                        precise float _7997 = (-0.0f) - _7994;
                        precise float _7999 = _7928 * _7995;
                        precise float _8004 = _7983 * _7996;
                        float4 _8018 = heap_Texture2D_float4(min(min(((asuint(asfloat(w91.w)) << 5u) >> 5u), 606782u), 999999u)).SampleLevel(heap_sampler(min(64u, 2047u)), float2(((_7983 == 0.0f) || (_7996 == 0.0f)) ? 0.0f : _8004, mad(_7997, asfloat(w92.y), 1.0f)), ((_7928 == 0.0f) || (_7995 == 0.0f)) ? 0.0f : _7999);
                        const uint3 w94 = heap_ByteAddressBuffer(_7901).Load3(in_view(_7886 + 80u, _7911));
                        float _8059 = asfloat(w94.x);
                        float _8068 = asfloat(w94.y);
                        float _8077 = asfloat(w94.z);
                        _8133 = _7938 != 1u;
                        const uint4 w95 = heap_ByteAddressBuffer(_7901).Load4(in_view(_7886 + 48u, _7911));
                        _8141 = asfloat(w95.y);
                        _8150 = asfloat(w95.z);
                        _8159 = asfloat(w95.w);
                        _8167 = asfloat(w92.w);
                        const uint2 w96 = heap_ByteAddressBuffer(_7901).Load2(in_view(_7886 + 40u, _7911));
                        _8176 = asfloat(w96.x);
                        _8185 = asfloat(w96.y);
                        _8194 = asfloat(w95.x);
                        const uint3 w97 = heap_ByteAddressBuffer(_7901).Load3(in_view(_7886 + 64u, _7911));
                        precise float _8195 = _8018.x - asfloat(w97.x);
                        precise float _8196 = _8018.z - asfloat(w97.z);
                        precise float _8197 = _8018.y - asfloat(w97.y);
                        precise float _8198 = _8195 * _8059;
                        precise float _8204 = _8197 * _8068;
                        precise float _8210 = _8196 * _8077;
                        const uint3 w98 = heap_ByteAddressBuffer(_7901).Load3(in_view(_7886 + 112u, _7911));
                        const uint3 w99 = heap_ByteAddressBuffer(_7901).Load3(in_view(_7886 + 96u, _7911));
                        _8216 = mad(clamp(((_8197 == 0.0f) || (_8068 == 0.0f)) ? 0.0f : _8204, 0.0f, 1.0f), asfloat(w98.y), asfloat(w99.y));
                        _8217 = asuint(_8216);
                        _8218 = mad(clamp(((_8196 == 0.0f) || (_8077 == 0.0f)) ? 0.0f : _8210, 0.0f, 1.0f), asfloat(w98.z), asfloat(w99.z));
                        _8219 = asuint(_8218);
                        _8220 = mad(clamp(((_8195 == 0.0f) || (_8059 == 0.0f)) ? 0.0f : _8198, 0.0f, 1.0f), asfloat(w98.x), asfloat(w99.x));
                        _8221 = asuint(_8220);
                        if (_8133)
                        {
                            uint _14067;
                            uint _14068;
                            uint _14069;
                            if (_7938 != 2u)
                            {
                                _14067 = _8217;
                                _14068 = _8221;
                                _14069 = _8219;
                            }
                            else
                            {
                                precise float _8241 = _8216 * _8216;
                                float _8243 = mad(_8218, _8218, mad(_8220, _8220, _8241));
                                float _8248 = asfloat((9.9999997473787516355514526367188e-05f < _8243) ? asuint(rsqrt(_8243)) : 0u);
                                precise float _8249 = _8248 * _8220;
                                bool _8250 = _8248 == 0.0f;
                                precise float _8255 = _8248 * _8216;
                                precise float _8260 = _8248 * _8218;
                                _14067 = asuint((_8250 || (_8216 == 0.0f)) ? 0.0f : _8255);
                                _14068 = asuint((_8250 || (_8220 == 0.0f)) ? 0.0f : _8249);
                                _14069 = asuint((_8250 || (_8218 == 0.0f)) ? 0.0f : _8260);
                            }
                            _8265 = _14067;
                            _8266 = _14068;
                            _8267 = _14069;
                        }
                        else
                        {
                            precise float _8222 = _8216 * _8216;
                            float _8223 = mad(_8220, _8220, _8222);
                            float _8228 = asfloat((9.9999997473787516355514526367188e-05f < _8223) ? asuint(rsqrt(_8223)) : 0u);
                            precise float _8229 = _8228 * _8220;
                            bool _8230 = _8228 == 0.0f;
                            precise float _8235 = _8228 * _8216;
                            _8265 = asuint((_8230 || (_8216 == 0.0f)) ? 0.0f : _8235);
                            _8266 = asuint((_8230 || (_8220 == 0.0f)) ? 0.0f : _8229);
                            _8267 = _8219;
                        }
                        precise float _8268 = _7874 - _8150;
                        precise float _8269 = _8194 + _7875;
                        float _8270 = asfloat(_8267);
                        precise float _8271 = _8185 * _8270;
                        float _8275 = ((_8185 == 0.0f) || (_8270 == 0.0f)) ? 0.0f : _8271;
                        uint _7879 = _7878 + 1u;
                        precise float _8276 = _8268 * _8159;
                        float _8281 = clamp(((_8268 == 0.0f) || (_8159 == 0.0f)) ? 0.0f : _8276, 0.0f, 1.0f);
                        uint _8282 = asuint(_8281);
                        precise float _8283 = _8269 * _8141;
                        float _8288 = clamp(((_8269 == 0.0f) || (_8141 == 0.0f)) ? 0.0f : _8283, 0.0f, 1.0f);
                        uint _8289 = asuint(_8288);
                        precise float _8292 = _8167 * _8288;
                        precise float _8305 = _8176 * _8281;
                        precise float _8313 = 1.0f - ((((_8282 | _8289) & 2147483647u) == 0u) ? asfloat(_8282 & _8289) : max(_8281, _8288));
                        float _8315 = asfloat((1.0f > _8281) ? 1065353216u : 0u);
                        precise float _8316 = _7919 * _8315;
                        float _8320 = _8316;
                        precise float _8321 = _8275 * _8313;
                        float _8326 = asfloat((0.0f < _8281) ? asuint(_8305) : asuint(_8292));
                        float _8327 = asfloat(_8266);
                        precise float _8328 = _8326 * _8327;
                        bool _8329 = _8326 == 0.0f;
                        float _8333 = asfloat(_8265);
                        precise float _8334 = _8326 * _8333;
                        _7881 = asuint(mad(((_8275 == 0.0f) || (_8313 == 0.0f)) ? 0.0f : _8321, _8320, asfloat(_7880)));
                        _7885 = asuint(mad((_8329 || (_8327 == 0.0f)) ? 0.0f : _8328, _8320, asfloat(_7884)));
                        _7883 = asuint(mad((_8329 || (_8333 == 0.0f)) ? 0.0f : _8334, _8320, asfloat(_7882)));
                        if (_7879 == _7773)
                        {
                            break;
                        }
                        else
                        {
                            _7878 = _7879;
                            _7880 = _7881;
                            _7882 = _7883;
                            _7884 = _7885;
                            continue;
                        }
                    }
                    _8346 = _7881;
                    _8347 = _7883;
                    _8348 = _7885;
                }
                precise float _8350 = asfloat(_8347) + (((_7740 == 0.0f) || _7848) ? 0.0f : _7851);
                precise float _8352 = asfloat(_8348) + (((_7732 == 0.0f) || _7848) ? 0.0f : _7846);
                precise float _8354 = asfloat(_8346) + (((_7748 == 0.0f) || _7848) ? 0.0f : _7855);
                precise float _8355 = _7873 * _8350;
                precise float _8362 = (-0.0f) - mad(_7865, _8354, mad(_7869, _8352, ((_7873 == 0.0f) || (_8350 == 0.0f)) ? 0.0f : _8355));
                float _8363 = mad(_7873, _8362, _8350);
                float _8364 = mad(_7869, _8362, _8352);
                float _8365 = mad(_7865, _8362, _8354);
                precise float _8366 = _8363 * _8363;
                float _8368 = mad(_8365, _8365, mad(_8364, _8364, _8366));
                bool _8369 = 0.001000000047497451305389404296875f < _8368;
                precise float _8370 = _8352 * _8352;
                float _8373 = _8369 ? rsqrt(_8368) : 0.0f;
                precise float _8378 = _8373 * _8364;
                bool _8379 = _8373 == 0.0f;
                float _8383 = _8369 ? ((_8379 || (_8364 == 0.0f)) ? 0.0f : _8378) : _8364;
                precise float _8384 = _8373 * _8363;
                float _8388 = _8369 ? ((_8379 || (_8363 == 0.0f)) ? 0.0f : _8384) : _8363;
                precise float _8389 = _8373 * _8365;
                float _8393 = _8369 ? ((_8379 || (_8365 == 0.0f)) ? 0.0f : _8389) : _8365;
                float _8395 = _8369 ? sqrt(_8369 ? mad(_8354, _8354, _8369 ? mad(_8350, _8350, _8369 ? _8370 : 0.0f) : 0.0f) : 0.0f) : 0.0f;
                precise float _8396 = _8383 * _8395;
                bool _8398 = _8395 == 0.0f;
                precise float _8402 = _8388 * _8395;
                precise float _8407 = _8393 * _8395;
                precise float _8412 = _7844 - _1782;
                precise float _8413 = (_8369 ? (((_8393 == 0.0f) || _8398) ? 0.0f : _8407) : 0.0f) - _8354;
                precise float _8414 = (_8369 ? (((_8388 == 0.0f) || _8398) ? 0.0f : _8402) : 0.0f) - _8350;
                precise float _8415 = (_8369 ? (((_8383 == 0.0f) || _8398) ? 0.0f : _8396) : 0.0f) - _8352;
                float _8424 = asfloat(w67.w);
                float _8432 = asfloat(w70.x);
                precise float _8433 = asfloat(w67.z) + _8412;
                precise float _8434 = _8433 * _8424;
                float _8439 = clamp(((_8433 == 0.0f) || (_8424 == 0.0f)) ? 0.0f : _8434, 0.0f, 1.0f);
                precise float _8440 = _8432 * _8439;
                float _8444 = _8440;
                float _8445 = mad(_8444, _8413, _8354);
                float _8446 = mad(_8444, _8414, _8350);
                float _8447 = mad(_8444, _8415, _8352);
                precise float _8448 = _7561 - _8445;
                precise float _8449 = _7557 - _8446;
                precise float _8450 = _7553 - _8447;
                _14064 = asuint(mad(_8450, _7563, _8447));
                _14065 = asuint(mad(_8449, _7563, _8446));
                _14066 = asuint(mad(_8448, _7563, _8445));
            }
            else
            {
                _14064 = asuint(_7553);
                _14065 = asuint(_7557);
                _14066 = asuint(_7561);
            }
            _8457 = _14064;
            _8458 = _14065;
            _8459 = _14066;
        }
        else
        {
            _8457 = _7015;
            _8458 = _7016;
            _8459 = _7017;
        }
        uint _8460 = 960u + _2682;
        float _8468 = asfloat(heap_ByteAddressBuffer(_2672).Load<uint>(_2682 + 960u));
        float _8469 = asfloat(_8457);
        precise float _8470 = _8468 * _8469;
        bool _8471 = _8468 == 0.0f;
        float _8474 = (_8471 || (_8469 == 0.0f)) ? 0.0f : _8470;
        float _8475 = asfloat(_8458);
        precise float _8476 = _8468 * _8475;
        float _8479 = (_8471 || (_8475 == 0.0f)) ? 0.0f : _8476;
        float _8480 = asfloat(_8459);
        precise float _8481 = _8468 * _8480;
        float _8484 = (_8471 || (_8480 == 0.0f)) ? 0.0f : _8481;
        precise float _8485 = _8479 * _8479;
        float _8487 = mad(_8484, _8484, mad(_8474, _8474, _8485));
        float _8492 = asfloat((0.001000000047497451305389404296875f < _8487) ? asuint(rsqrt(_8487)) : 0u);
        precise float _8493 = _8492 * _8474;
        bool _8494 = _8492 == 0.0f;
        float _8497 = (_8494 || (_8474 == 0.0f)) ? 0.0f : _8493;
        uint _8498 = asuint(_8497);
        precise float _8499 = _8492 * _8484;
        float _8502 = (_8494 || (_8484 == 0.0f)) ? 0.0f : _8499;
        uint _8503 = asuint(_8502);
        precise float _8504 = _8492 * _8479;
        float _8507 = (_8494 || (_8479 == 0.0f)) ? 0.0f : _8504;
        uint _8508 = asuint(_8507);
        uint _8880;
        uint _8881;
        uint _8882;
        if (_5138)
        {
            _8880 = 0u;
            _8881 = 0u;
            _8882 = 0u;
        }
        else
        {
            uint _8516 = (12616645u * ((_1574 << 8u) >> 8u)) + 1013904223u;
            uint _8520 = (12616645u * ((_2725 << 8u) >> 8u)) + 1013904223u;
            uint _8524 = (12616645u * ((_1579 << 8u) >> 8u)) + 1013904223u;
            precise float _8525 = _5575.y - _5576;
            uint _8531 = (((_8516 << 8u) >> 8u) * ((_8520 << 8u) >> 8u)) + ((12616645u * ((_1570 << 8u) >> 8u)) + 1013904223u);
            float _8533 = asfloat(_1029);
            precise float _8534 = 0.00999999977648258209228515625f * _8533;
            float _8536 = _8534;
            uint _8538 = (_8531 << 8u) >> 8u;
            uint _8542 = (_8538 * ((_8524 << 8u) >> 8u)) + _8516;
            uint _8545 = (_8542 << 8u) >> 8u;
            uint _8547 = (_8538 * _8545) + _8524;
            uint _8557 = asuint(asfloat(table_lists.Load<uint>(((_245 + 1760u) >> 5u) << 2u)));
            bool _8559 = (_8557 >> 31u) != 0u;
            uint _8562 = min((_8559 ? 606783u : _8557), 999999u);
            uint _8572 = _8559 ? (_8557 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_8557, 2097151u) << 2u)));
            uint _8573 = 1548u + _8572;
            float _8581 = asfloat(heap_ByteAddressBuffer(_8562).Load<uint>(_8572 + 1548u));
            uint _8586 = (_8545 * ((_8547 << 8u) >> 8u)) + _8520;
            uint _8587 = (_8542 >> 12u) ^ _8542;
            uint _8590 = min((_1237 + 80u), 2147483584u) >> 2u;
            float4 _8603 = asfloat(heap_ByteAddressBuffer(_1238).Load4(_8590 * 4 + 0));
            float _8604 = _8603.x;
            float _8606 = _8603.z;
            float _8607 = _8603.w;
            uint _8610 = min((_1237 + 96u), 2147483584u) >> 2u;
            float4 _8623 = asfloat(heap_ByteAddressBuffer(_1238).Load4(_8610 * 4 + 0));
            float _8624 = _8623.x;
            float _8626 = _8623.z;
            uint _8630 = (_8547 >> 12u) ^ _8547;
            uint _8631 = (_8586 >> 12u) ^ _8586;
            uint _8637 = (((_8587 << 8u) >> 8u) * ((_8631 << 8u) >> 8u)) + ((_8531 >> 12u) ^ _8531);
            precise float _8638 = _8581 * 0.15915493667125701904296875f;
            float _8640 = _8638;
            uint _8642 = (_8637 << 8u) >> 8u;
            uint _8646 = (_8642 * ((_8630 << 8u) >> 8u)) + _8587;
            precise float _8650 = 0.00999999977648258209228515625f * _8606;
            float _8652 = _8650;
            precise float _8653 = 0.00999999977648258209228515625f * _8607;
            float _8655 = _8653;
            uint _8657 = (_8646 << 8u) >> 8u;
            uint _8661 = (12616645u * _8657) + 1013904223u;
            precise float _8663 = _8652 * _8640;
            precise float _8668 = _8652 * _8533;
            uint _8672 = (((_8642 * _8657) + _8630) << 8u) >> 8u;
            precise float _8675 = _8603.y - _8604;
            precise float _8676 = _8655 * _8640;
            precise float _8680 = _8655 * _8533;
            uint _8684 = (12616645u * _8672) + 1013904223u;
            uint _8688 = (12616645u * ((((_8657 * _8672) + _8631) << 8u) >> 8u)) + 1013904223u;
            precise float _8689 = 1.0f / _8675;
            float _8690 = float(16777215u & _8637);
            float _8691 = mad(_5578, _8680, _8676);
            precise float _8692 = sqrt(_8487) - _8604;
            uint _8698 = (((_8661 << 8u) >> 8u) * ((_8688 << 8u) >> 8u)) + ((12616645u * _8642) + 1013904223u);
            float _8699 = float(16777215u & _8646);
            precise float _8700 = 5.9604644775390625e-08f * _8690;
            float _8702 = _8700;
            float _8703 = mad(_5578, _8668, _8663);
            precise float _8704 = _8623.w - _8626;
            uint _8706 = (_8698 << 8u) >> 8u;
            uint _8710 = (_8706 * ((_8684 << 8u) >> 8u)) + _8661;
            precise float _8711 = 5.9604644775390625e-08f * _8699;
            float _8713 = _8711;
            precise float _8714 = _8692 * _8689;
            precise float _8721 = _8623.y - _8624;
            uint _8723 = (_8710 << 8u) >> 8u;
            uint _8725 = (_8706 * _8723) + _8684;
            float4 _8742 = heap_Texture1D_float4(min(asuint(asfloat(w3.x)), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(((_8692 == 0.0f) || (_8689 == 0.0f)) ? 0.0f : _8714, 0.0f, 1.0f), 0.0f);
            float _8743 = _8742.y;
            uint _8749 = (_8723 * ((_8725 << 8u) >> 8u)) + _8688;
            uint _8751 = (_8710 >> 12u) ^ _8710;
            uint _8760 = (((_8751 << 8u) >> 8u) * ((((_8749 >> 12u) ^ _8749) << 8u) >> 8u)) + ((_8698 >> 12u) ^ _8698);
            float _8771 = mad(1.1920928955078125e-07f, float(16777215u & _8760), -1.0f);
            float _8772 = mad(1.1920928955078125e-07f, float(16777215u & ((((_8760 << 8u) >> 8u) * ((((_8725 >> 12u) ^ _8725) << 8u) >> 8u)) + _8751)), -1.0f);
            precise float _8773 = _8772 * _8772;
            float _8775 = rsqrt(mad(_8771, _8771, _8773));
            precise float _8776 = _8772 * _8775;
            bool _8778 = _8775 == 0.0f;
            float _8780 = ((_8772 == 0.0f) || _8778) ? 0.0f : _8776;
            precise float _8781 = _8771 * _8775;
            float _8784 = ((_8771 == 0.0f) || _8778) ? 0.0f : _8781;
            uint _8798 = min(asuint(asfloat(table_lists.Load<uint>(((_245 + 3840u) >> 5u) << 2u))), 999999u);
            uint _8801 = min(67u, 2047u);
            float4 _8805 = heap_Texture2D_float4(_8798).SampleLevel(heap_sampler(_8801), float2(mad(_8703, _8784, _8702), mad(_8703, _8780, _8713)), 0.0f);
            float _8807 = _8805.x;
            float _8808 = _8805.y;
            float _8809 = _8805.z;
            float4 _8810 = heap_Texture2D_float4(_8798).SampleLevel(heap_sampler(_8801), float2(mad(_8691, _8784, _8702), mad(_8691, _8780, _8713)), 0.0f);
            float _8815 = mad(_8743, _8525, _5576);
            float _8816 = mad(_8743, _8704, _8626);
            precise float _8817 = _8536 * _8815;
            bool _8818 = _8536 == 0.0f;
            float _8821 = (_8818 || (_8815 == 0.0f)) ? 0.0f : _8817;
            precise float _8824 = _8810.y - _8808;
            precise float _8825 = _8824 * 2.0f;
            precise float _8826 = _8810.x - _8807;
            precise float _8827 = _8826 * 2.0f;
            float _8828 = mad(_8743, _8721, _8624);
            precise float _8830 = _8810.z - _8809;
            precise float _8831 = _8830 * 2.0f;
            float _8832 = mad(_8743, _8825, mad(_8808, 2.0f, -1.0f));
            precise float _8833 = _8536 * _8816;
            float _8836 = (_8818 || (_8816 == 0.0f)) ? 0.0f : _8833;
            float _8837 = mad(_8743, _8827, mad(_8807, 2.0f, -1.0f));
            precise float _8838 = _8536 * _8828;
            float _8841 = (_8818 || (_8828 == 0.0f)) ? 0.0f : _8838;
            float _8842 = mad(_8743, _8831, mad(_8809, 2.0f, -1.0f));
            precise float _8843 = _8821 * _8832;
            float _8847 = ((_8821 == 0.0f) || (_8832 == 0.0f)) ? 0.0f : _8843;
            precise float _8848 = _8836 * _8837;
            float _8852 = ((_8836 == 0.0f) || (_8837 == 0.0f)) ? 0.0f : _8848;
            precise float _8853 = _8847 * _1755;
            bool _8854 = _8847 == 0.0f;
            precise float _8858 = _8847 * _1760;
            precise float _8862 = _8847 * _1746;
            precise float _8866 = _8841 * _8842;
            float _8870 = ((_8841 == 0.0f) || (_8842 == 0.0f)) ? 0.0f : _8866;
            _8880 = asuint(mad(_8870, _1754, mad(_8852, _1731, (_8854 || (_1746 == 0.0f)) ? 0.0f : _8862)));
            _8881 = asuint(mad(_8870, _1768, mad(_8852, _1743, (_8854 || (_1760 == 0.0f)) ? 0.0f : _8858)));
            _8882 = asuint(mad(_8870, _1766, mad(_8852, _1745, (_8854 || (_1755 == 0.0f)) ? 0.0f : _8853)));
        }
        uint _9428;
        uint _9429;
        uint _9430;
        uint _9431;
        if (_5581)
        {
            _9428 = 0u;
            _9429 = _8503;
            _9430 = _8498;
            _9431 = _8508;
        }
        else
        {
            precise float _8883 = _1766 + _1569;
            precise float _8885 = _1768 + _1573;
            precise float _8887 = _1754 + _1578;
            uint _8892 = (12616645u * ((_2725 << 8u) >> 8u)) + 1013904223u;
            uint _8900 = (12616645u * ((asuint(_8885) << 8u) >> 8u)) + 1013904223u;
            uint _8904 = (12616645u * ((asuint(_8887) << 8u) >> 8u)) + 1013904223u;
            uint _8910 = (((_8900 << 8u) >> 8u) * ((_8892 << 8u) >> 8u)) + ((12616645u * ((asuint(_8883) << 8u) >> 8u)) + 1013904223u);
            float _8911 = asfloat(_2726);
            precise float _8912 = 1.0f - _8911;
            float _8913 = sqrt(_8487);
            uint _8915 = (_8910 << 8u) >> 8u;
            uint _8919 = (_8915 * ((_8904 << 8u) >> 8u)) + _8900;
            uint _8924 = (_8919 << 8u) >> 8u;
            uint _8926 = (_8915 * _8924) + _8904;
            uint _8932 = (_8924 * ((_8926 << 8u) >> 8u)) + _8892;
            uint _8934 = (_8919 >> 12u) ^ _8919;
            uint _8943 = asuint(asfloat(table_lists.Load<uint>(((_245 + 1760u) >> 5u) << 2u)));
            bool _8945 = (_8943 >> 31u) != 0u;
            uint _8948 = min((_8945 ? 606783u : _8943), 999999u);
            uint _8958 = _8945 ? (_8943 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_8943, 2097151u) << 2u)));
            uint _8959 = 1548u + _8958;
            float _8966 = asfloat(heap_ByteAddressBuffer(_8948).Load<uint>(_8958 + 1548u));
            uint _8969 = min((_1237 + 128u), 2147483584u) >> 2u;
            float4 _8982 = asfloat(heap_ByteAddressBuffer(_1238).Load4(_8969 * 4 + 0));
            float _8983 = _8982.x;
            float _8984 = _8982.y;
            float _8985 = _8982.z;
            float _8986 = _8982.w;
            uint _8989 = min((_1237 + 144u), 2147483584u) >> 2u;
            float4 _9002 = asfloat(heap_ByteAddressBuffer(_1238).Load4(_8989 * 4 + 0));
            float _9003 = _9002.x;
            float _9005 = _9002.z;
            float _9006 = _9002.w;
            uint _9008 = (_8926 >> 12u) ^ _8926;
            uint _9009 = (_8932 >> 12u) ^ _8932;
            uint _9015 = (((_8934 << 8u) >> 8u) * ((_9009 << 8u) >> 8u)) + ((_8910 >> 12u) ^ _8910);
            uint _9017 = (_9015 << 8u) >> 8u;
            uint _9021 = (_9017 * ((_9008 << 8u) >> 8u)) + _8934;
            precise float _9025 = _8966 * 0.15915493667125701904296875f;
            float _9027 = _9025;
            precise float _9028 = 0.00999999977648258209228515625f * _8985;
            float _9030 = _9028;
            uint _9032 = (_9021 << 8u) >> 8u;
            uint _9036 = (12616645u * _9032) + 1013904223u;
            precise float _9038 = 0.00999999977648258209228515625f * _8986;
            float _9040 = _9038;
            precise float _9041 = _9030 * _9027;
            uint _9047 = (((_9017 * _9032) + _9008) << 8u) >> 8u;
            precise float _9050 = _9030 * _8912;
            float _9054 = float(16777215u & _9021);
            uint _9056 = (12616645u * _9047) + 1013904223u;
            precise float _9057 = _9040 * _9027;
            uint _9064 = (12616645u * ((((_9032 * _9047) + _9009) << 8u) >> 8u)) + 1013904223u;
            precise float _9065 = _9040 * _8912;
            precise float _9068 = _8984 - _8983;
            float _9069 = mad(_9005, _9050, _9041);
            precise float _9070 = _8913 - _8983;
            uint _9076 = (((_9036 << 8u) >> 8u) * ((_9064 << 8u) >> 8u)) + ((12616645u * _9017) + 1013904223u);
            float _9077 = mad(_9005, _9065, _9057);
            float _9078 = float(16777215u & _9015);
            precise float _9079 = 5.9604644775390625e-08f * _9054;
            float _9081 = _9079;
            uint _9083 = (_9076 << 8u) >> 8u;
            uint _9087 = (_9083 * ((_9056 << 8u) >> 8u)) + _9036;
            precise float _9089 = 5.9604644775390625e-08f * _9078;
            float _9091 = _9089;
            uint _9093 = (_9087 << 8u) >> 8u;
            uint _9095 = (_9083 * _9093) + _9056;
            uint _9101 = (_9093 * ((_9095 << 8u) >> 8u)) + _9064;
            uint _9102 = (_9087 >> 12u) ^ _9087;
            precise float _9107 = 1.0f / _9068;
            uint _9113 = (((_9102 << 8u) >> 8u) * ((((_9101 >> 12u) ^ _9101) << 8u) >> 8u)) + ((_9076 >> 12u) ^ _9076);
            precise float _9114 = _9006 + 1.0f;
            precise float _9122 = _9070 * _9107;
            precise float _9128 = _9006 + _8911;
            precise float _9129 = _9114 * _8911;
            float _9133 = _9129;
            precise float _9154 = 1.0f / _9128;
            float _9156 = mad(1.1920928955078125e-07f, float(16777215u & _9113), -1.0f);
            float _9157 = mad(1.1920928955078125e-07f, float(16777215u & ((((_9113 << 8u) >> 8u) * ((((_9095 >> 12u) ^ _9095) << 8u) >> 8u)) + _9102)), -1.0f);
            precise float _9158 = _9157 * _9157;
            float _9160 = rsqrt(mad(_9156, _9156, _9158));
            precise float _9161 = _9157 * _9160;
            bool _9163 = _9160 == 0.0f;
            float _9165 = ((_9157 == 0.0f) || _9163) ? 0.0f : _9161;
            precise float _9166 = _9156 * _9160;
            float _9169 = ((_9156 == 0.0f) || _9163) ? 0.0f : _9166;
            uint _9183 = min(asuint(asfloat(table_lists.Load<uint>(((_245 + 3840u) >> 5u) << 2u))), 999999u);
            uint _9186 = min(67u, 2047u);
            float4 _9190 = heap_Texture2D_float4(_9183).SampleLevel(heap_sampler(_9186), float2(mad(_9069, _9169, _9091), mad(_9069, _9165, _9081)), 0.0f);
            float _9192 = _9190.z;
            precise float _9196 = _9003 * _9192;
            float _9200 = ((_9003 == 0.0f) || (_9192 == 0.0f)) ? 0.0f : _9196;
            precise float _9201 = (-0.0f) - _9200;
            float _9203 = mad(heap_Texture1D_float4(min(asuint(asfloat(w3.x)), 999999u)).SampleLevel(heap_sampler(min(65u, 2047u)), clamp(((_9070 == 0.0f) || (_9107 == 0.0f)) ? 0.0f : _9122, 0.0f, 1.0f), 0.0f).x, mad(heap_Texture2D_float4(_9183).SampleLevel(heap_sampler(_9186), float2(mad(_9077, _9169, _9091), mad(_9077, _9165, _9081)), 0.0f).z, _9002.y, _9201), _9200);
            precise float _9204 = _9133 * _9203;
            float _9208 = ((_9133 == 0.0f) || (_9203 == 0.0f)) ? 0.0f : _9204;
            precise float _9209 = _9208 * _9154;
            float _9213 = ((_9208 == 0.0f) || (_9154 == 0.0f)) ? 0.0f : _9209;
            uint _14060;
            uint _14061;
            uint _14062;
            uint _14063;
            if ((_2655 & 4u) != 0u)
            {
                _14060 = asuint(_9213);
                _14061 = _8503;
                _14062 = _8498;
                _14063 = _8508;
            }
            else
            {
                precise float _9215 = _1612 - _1170;
                uint _9216 = 220u + _1858;
                const uint4 w21 = heap_ByteAddressBuffer(_1848).Load4(in_view(224u, _1858));
                float _9231 = asfloat(w21.x);
                float _9239 = asfloat(w21.y);
                float _9247 = asfloat(w21.z);
                const uint3 w73 = heap_ByteAddressBuffer(_2672).Load3(in_view(840u, _2682));
                float _9255 = asfloat(w73.x);
                float _9263 = asfloat(w73.y);
                float _9271 = asfloat(w73.z);
                const uint2 w22 = heap_ByteAddressBuffer(_1848).Load2(in_view(240u, _1858));
                float _9287 = asfloat(w22.x);
                precise float _9296 = _9239 * _9027;
                float _9299 = _9296;
                precise float _9300 = _9263 * _9299;
                precise float _9305 = _9255 * _9299;
                precise float _9309 = (-0.0f) - (_9300);
                precise float _9311 = (-0.0f) - (_9305);
                float4 _9329 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>(((_245 + 4064u) >> 5u) << 2u))), 999999u)).SampleLevel(heap_sampler(min(66u, 2047u)), float2(mad(_9231, _1569, _9311), mad(_9231, _1573, _9309)), 0.0f);
                float _9331 = _9329.x;
                float _9332 = _9329.y;
                precise float _9334 = 0.15915493667125701904296875f * _9027;
                precise float _9337 = (-0.0f) - trunc(_9334);
                float _9338 = mad(_9027, 0.15915493667125701904296875f, _9337);
                precise float _9339 = _1179 - _1170;
                precise float _9341 = _9338 - round(_9338);
                float _9343 = (_9338 == 0.0f) ? _9338 : _9341;
                precise float _9344 = _9343 * 6.283185482025146484375f;
                float _9346 = abs(_9343);
                precise float _9352 = 1.0f / _9339;
                precise float _9355 = _9215 * _9352;
                float _9361 = mad(asfloat(heap_ByteAddressBuffer(_1848).Load<uint>(_1858 + 220u)), _9068, _8983);
                float _9362 = log2(clamp(((_9215 == 0.0f) || (_9352 == 0.0f)) ? 0.0f : _9355, 0.0f, 1.0f));
                precise float _9363 = _8984 - _9361;
                precise float _9364 = _8913 - _9361;
                precise float _9365 = 1.0f / _9363;
                precise float _9366 = _9364 * _9365;
                float _9371 = clamp(((_9364 == 0.0f) || (_9365 == 0.0f)) ? 0.0f : _9366, 0.0f, 1.0f);
                precise float _9372 = _9332 - _9331;
                precise float _9373 = _9329.z - _9332;
                precise float _9374 = _8497 - _9255;
                float _9376 = mad(_9287, _9374, _9255);
                float _9377 = mad(mad(mad((_9346 == 0.5f) ? 0.0f : sin(_9344), 0.5f, 0.5f), _9373, _9372), mad((_9346 == 0.25f) ? 0.0f : cos(_9344), 0.5f, 0.5f), _9331);
                precise float _9378 = _8507 - _9263;
                float _9379 = mad(asfloat(w21.w), _9377, 1.0f);
                float _9380 = mad(_9287, _9378, _9263);
                precise float _9381 = _9377 * _9371;
                float _9385 = _9381;
                precise float _9386 = _9379 * _9362;
                precise float _9391 = _9380 * _9380;
                precise float _9392 = _8502 - _9271;
                float _9393 = exp2(((_9379 == 0.0f) || (_9362 == 0.0f)) ? 0.0f : _9386);
                float _9395 = mad(_9287, _9392, _9271);
                precise float _9397 = _9385 * _9393;
                float _9401 = ((_9385 == 0.0f) || (_9393 == 0.0f)) ? 0.0f : _9397;
                float _9402 = rsqrt(mad(_9395, _9395, mad(_9376, _9376, _9391)));
                precise float _9403 = (-0.0f) - _9401;
                precise float _9405 = _9247 * _9401;
                precise float _9412 = _9395 * _9402;
                bool _9414 = _9402 == 0.0f;
                precise float _9418 = _9380 * _9402;
                precise float _9423 = _9376 * _9402;
                _14060 = asuint(mad(asfloat(w22.y), mad(_9403, _9247, _9213), ((_9247 == 0.0f) || (_9401 == 0.0f)) ? 0.0f : _9405));
                _14061 = asuint(((_9395 == 0.0f) || _9414) ? 0.0f : _9412);
                _14062 = asuint(((_9376 == 0.0f) || _9414) ? 0.0f : _9423);
                _14063 = asuint(((_9380 == 0.0f) || _9414) ? 0.0f : _9418);
            }
            _9428 = _14060;
            _9429 = _14061;
            _9430 = _14062;
            _9431 = _14063;
        }
        float _9432 = asfloat(_6131);
        float _9433 = asfloat((0.85000002384185791015625f >= _2755) ? 1065353216u : 0u);
        precise float _9434 = _9432 * _9433;
        bool _9436 = _9433 == 0.0f;
        float _9438 = ((_9432 == 0.0f) || _9436) ? 0.0f : _9434;
        float _9439 = asfloat(_9428);
        precise float _9440 = _9439 * _9433;
        float _9443 = ((_9439 == 0.0f) || _9436) ? 0.0f : _9440;
        float _9444 = asfloat(_5559);
        precise float _9445 = _9444 + _1569;
        float _9446 = asfloat(_5558);
        precise float _9447 = _9446 + _1573;
        float _9448 = asfloat(_5557);
        precise float _9449 = _9448 + _1578;
        float _9451 = mad(_9438, asfloat(_6130), _1768);
        float _9453 = mad(_9438, asfloat(_6129), _1766);
        float _9455 = mad(_9443, asfloat(_9431), _1768);
        float _9457 = mad(_9443, asfloat(_9430), _1766);
        float _9459 = mad(_9438, asfloat(_6128), _1754);
        precise float _9460 = _9451 * _9451;
        float _9462 = mad(_9443, asfloat(_9429), _1754);
        precise float _9463 = _9455 * _9455;
        float _9464 = asfloat(_960);
        precise float _9465 = _2785 * _9464;
        bool _9466 = _2785 == 0.0f;
        bool _9467 = _9464 == 0.0f;
        float _9470 = asfloat(_964);
        precise float _9471 = _2785 * _9470;
        bool _9472 = _9470 == 0.0f;
        precise float _9476 = _2779 * _9464;
        bool _9477 = _2779 == 0.0f;
        precise float _9481 = _2779 * _9470;
        float _9484 = asfloat(_959);
        float _9487 = asfloat(_963);
        precise float _9490 = _2791 * _9464;
        bool _9491 = _2791 == 0.0f;
        float _9495 = rsqrt(mad(_9459, _9459, mad(_9453, _9453, _9460)));
        precise float _9497 = _2791 * _9470;
        float _9500 = asfloat(_961);
        float _9501 = mad(_9500, _2744, mad(_9484, _2773, (_9466 || _9467) ? 0.0f : _9465));
        float _9502 = asfloat(_962);
        float _9503 = mad(_9502, _2744, mad(_9487, _2773, (_9466 || _9472) ? 0.0f : _9471));
        float _9504 = rsqrt(mad(_9462, _9462, mad(_9457, _9457, _9463)));
        float _9507 = mad(_9500, _2740, mad(_9484, _2760, (_9477 || _9467) ? 0.0f : _9476));
        precise float _9508 = _9501 * _9501;
        precise float _9509 = _9495 * _9453;
        bool _9510 = _9495 == 0.0f;
        float _9514 = mad(_9502, _2740, mad(_9487, _2760, (_9477 || _9472) ? 0.0f : _9481));
        precise float _9515 = _9503 * _9503;
        float _9516 = mad(_9500, _2736, mad(_9484, _2767, (_9491 || _9467) ? 0.0f : _9490));
        precise float _9518 = _9504 * _9457;
        bool _9519 = _9504 == 0.0f;
        precise float _9523 = _9504 * _9455;
        precise float _9527 = _9504 * _9462;
        float _9532 = mad(_9502, _2736, mad(_9487, _2767, (_9491 || _9472) ? 0.0f : _9497));
        precise float _9534 = _9495 * _9451;
        bool _9535 = _9451 == 0.0f;
        precise float _9539 = _9445 + mad(_1616, (_9510 || (_9453 == 0.0f)) ? 0.0f : _9509, _1767);
        uint _9540 = asuint(_9539);
        precise float _9541 = _1779 * _1564;
        bool _9543 = _1564 == 0.0f;
        precise float _9548 = _9495 * _9459;
        float _9555 = rsqrt(mad(_9516, _9516, mad(_9507, _9507, _9508)));
        precise float _9558 = asfloat(_8882) + _1569;
        precise float _9561 = asfloat(_8881) + _1573;
        float _9562 = rsqrt(mad(_9532, _9532, mad(_9514, _9514, _9515)));
        precise float _9564 = asfloat(_8880) + _1578;
        precise float _9566 = _9449 + mad(_1616, (_9510 || (_9459 == 0.0f)) ? 0.0f : _9548, _1765);
        uint _9567 = asuint(_9566);
        precise float _9568 = _9561 + mad(_1616, (_9519 || (_9455 == 0.0f)) ? 0.0f : _9523, _1769);
        uint _9569 = asuint(_9568);
        precise float _9570 = _9447 + mad(_1616, (_9510 || _9535) ? 0.0f : _9534, _1769);
        uint _9571 = asuint(_9570);
        precise float _9572 = _9558 + mad(_1616, (_9519 || (_9457 == 0.0f)) ? 0.0f : _9518, _1767);
        uint _9573 = asuint(_9572);
        precise float _9574 = _9564 + mad(_1616, (_9519 || (_9462 == 0.0f)) ? 0.0f : _9527, _1765);
        uint _9575 = asuint(_9574);
        precise float _9576 = _9555 * _9507;
        bool _9577 = _9555 == 0.0f;
        uint _9581 = asuint((_9577 || (_9507 == 0.0f)) ? 0.0f : _9576);
        precise float _9582 = _9555 * _9501;
        uint _9586 = asuint((_9577 || (_9501 == 0.0f)) ? 0.0f : _9582);
        precise float _9587 = _9555 * _9516;
        uint _9591 = asuint((_9577 || (_9516 == 0.0f)) ? 0.0f : _9587);
        precise float _9592 = _9562 * _9514;
        bool _9593 = _9562 == 0.0f;
        float _9596 = (_9593 || (_9514 == 0.0f)) ? 0.0f : _9592;
        precise float _9597 = _9562 * _9503;
        float _9600 = (_9593 || (_9503 == 0.0f)) ? 0.0f : _9597;
        precise float _9601 = _9562 * _9532;
        float _9604 = (_9593 || (_9532 == 0.0f)) ? 0.0f : _9601;
        precise float _9605 = (-0.0f) - mad(_1770, _1622, mad(_1776, _1463, ((_1779 == 0.0f) || _9543) ? 0.0f : _9541));
        float _9606 = mad(_9605, _1463, _1789);
        float _9607 = mad(_9605, _1564, _1790);
        float _9608 = mad(_9605, _1622, _1782);
        uint _12052;
        uint _12053;
        uint _12054;
        uint _12055;
        uint _12056;
        uint _12057;
        if (1.0f > _1629)
        {
            uint _9610 = _1122 + 20u;
            uint _9611 = _9610 + _1152;
            uint _9619 = asuint(asfloat(heap_ByteAddressBuffer(_1142).Load<uint>((min(max(_9610, _9611), 2147483584u) >> 2u) * 4 + 0)));
            uint _10251;
            uint _10252;
            uint _10253;
            uint _10254;
            uint _10255;
            if (int(_9619) < int(1u))
            {
                _10251 = 1041865114u;
                _10252 = 0u;
                _10253 = 1065353216u;
                _10254 = 1065353216u;
                _10255 = 0u;
            }
            else
            {
                precise float _9621 = 1.0f - _1775;
                precise float _9622 = 1.0f - _1252;
                uint _9623 = asuint(_9622);
                precise float _9624 = 0.100000001490116119384765625f * _9621;
                uint _9628 = asuint(_9624);
                bool _9629 = _1251 != 0u;
                float4 _9637 = asfloat(uint4(_4217, _4217, _4217, heap_ByteAddressBuffer(_1238).Load<uint>(((min((_1237 + 240u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
                float _9638 = _9637.w;
                bool _9641 = (_9638 < 0.0f) || (_9638 > 0.0f);
                uint _9648;
                uint _9650;
                uint _9652;
                uint _9654;
                uint _9656;
                uint _9644 = 0u;
                uint _9646 = 1041865114u;
                uint _9649 = 0u;
                uint _9651 = 1065353216u;
                uint _9653 = 1065353216u;
                uint _9655 = 0u;
                uint _9690;
                uint _9706;
                uint _9716;
                uint _9725;
                float _9733;
                float _9742;
                float _9751;
                uint _9752;
                float _9760;
                bool _9762;
                uint _9701 = asuint(asfloat(table_lists.Load<uint>(((_245 + 1376u) >> 5u) << 2u)));
                bool _9703 = (_9701 >> 31u) != 0u;
                for (;;)
                {
                    uint _9659 = _9644 + (uint(int(_9644) >> int(31u)) >> 30u);
                    uint _9663 = _1122 + ((_9659 & 4294967292u) + 24u);
                    uint _9664 = _9663 + _1152;
                    uint _9672 = asuint(asfloat(heap_ByteAddressBuffer(_1142).Load<uint>((min(max(_9663, _9664), 2147483584u) >> 2u) * 4 + 0)));
                    uint _9676 = ((_9644 - (_9659 & 536870908u)) << 3u) | 524288u;
                    uint _9679 = (_9676 >> 16u) & 127u;
                    uint _9680 = _9676 & 31u;
                    uint _9683 = _9680 & 31u;
                    _9690 = ((_9679 >= 32u) ? (_9672 >> _9680) : spvBitfieldUExtract(_9672, _9683, min(((_9679 & 31u) & 31u), (32u - _9683)))) * 60u;
                    _9706 = min((_9703 ? 606783u : _9701), 999999u);
                    _9716 = _9703 ? (_9701 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_9701, 2097151u) << 2u)));
                    const uint4 w100 = heap_ByteAddressBuffer(_9706).Load4(in_view(_9690 + 44u, _9716));
                    _9725 = asuint(asfloat(w100.w));
                    const uint3 w101 = heap_ByteAddressBuffer(_9706).Load3(in_view(_9690, _9716));
                    _9733 = asfloat(w101.x);
                    _9742 = asfloat(w101.y);
                    _9751 = asfloat(w101.z);
                    _9752 = _9690 + 12u;
                    const uint4 w102 = heap_ByteAddressBuffer(_9706).Load4(in_view(_9752, _9716));
                    _9760 = asfloat(w102.x);
                    _9762 = (_9725 & 2u) == 0u;
                    if (_9762)
                    {
                        precise float _10017 = _9742 - _1909;
                        float _10026 = asfloat(w102.y);
                        float _10044 = asfloat(w102.w);
                        precise float _10046 = _9733 - _1907;
                        precise float _10067 = _10017 * _10017;
                        float _10069 = asfloat(_1833);
                        precise float _10070 = _9751 - _10069;
                        bool _10072 = _9751 <= _10069;
                        float _10074 = mad(_10046, _10046, _10067);
                        precise float _10076 = 1.0f / _10044;
                        precise float _10078 = asfloat(w102.z) - asfloat(((_9725 & 8u) == 0u) ? _9628 : 0u);
                        precise float _10079 = _10026 * _1909;
                        bool _10080 = _10026 == 0.0f;
                        float _10084 = rsqrt(_10074);
                        float _10085 = asfloat(_10072 ? 0u : asuint(_10070));
                        float _10089 = clamp(mad(_10078, _10076, -1.0f), 0.0f, 1.0f);
                        precise float _10090 = (-0.0f) - _9742;
                        precise float _10093 = _10084 * _10017;
                        bool _10094 = _10084 == 0.0f;
                        precise float _10101 = _10084 * _10046;
                        precise float _10107 = (-0.0f) - mad(_10089, -0.5f, 0.75f);
                        float _10108 = mad(_10107, _10044, _10078);
                        uint _10109 = asuint(_10108);
                        precise float _10110 = (-0.5f) * _10089;
                        precise float _10114 = (-0.0f) - _9733;
                        float _10115 = mad(_10114, _9760, mad(_10090, _10026, mad(_9760, _1907, (_10080 || (_1909 == 0.0f)) ? 0.0f : _10079)));
                        uint _10116 = asuint(_10115);
                        bool _10120 = abs(_10115) > abs(_10108);
                        float _10130 = asfloat(_10120 ? ((((0.0f < _10115) || (0.0f > _10115)) && _10120) ? (_10120 ? (1065353216u | (2147483648u & _10116)) : _10109) : 0u) : _10116);
                        float _10131 = asfloat(2147483647u & _10109);
                        precise float _10132 = _10130 * _10131;
                        precise float _10138 = _10069 - _9751;
                        precise float _10139 = _1909 - _9742;
                        float _10140 = asfloat(_10072 ? 0u : 1065353216u);
                        precise float _10141 = _10140 * _10138;
                        float _10145 = ((_10140 == 0.0f) || (_10138 == 0.0f)) ? 0.0f : _10141;
                        precise float _10146 = _1907 - _9733;
                        precise float _10147 = (-0.0f) - (_10120 ? (((_10130 == 0.0f) || (_10131 == 0.0f)) ? 0.0f : _10132) : _10130);
                        float _10148 = mad(_10147, _10026, _10139);
                        precise float _10149 = _10145 * _10145;
                        float _10150 = mad(_10147, _9760, _10146);
                        float _10153 = sqrt(mad(_10150, _10150, mad(_10148, _10148, _10149)));
                        uint _10192;
                        if (0.0f < _10153)
                        {
                            precise float _10155 = (-0.25f) + (_10110);
                            precise float _10156 = 1.0f / _10153;
                            precise float _10158 = 1.0f / asfloat(_9629 ? asuint(asfloat(w100.y)) : asuint(asfloat(w100.x)));
                            precise float _10159 = _10148 * _10156;
                            bool _10161 = _10156 == 0.0f;
                            float _10163 = ((_10148 == 0.0f) || _10161) ? 0.0f : _10159;
                            precise float _10164 = _10150 * _10156;
                            precise float _10168 = _10026 * _10163;
                            precise float _10175 = (-0.0f) - mad(abs(mad(_9760, ((_10150 == 0.0f) || _10161) ? 0.0f : _10164, (_10080 || (_10163 == 0.0f)) ? 0.0f : _10168)), _10155, 1.0f);
                            float _10176 = mad(_10175, _10044, _10153);
                            precise float _10177 = _10176 * _10158;
                            float _10182 = clamp(((_10176 == 0.0f) || (_10158 == 0.0f)) ? 0.0f : _10177, 0.0f, 1.0f);
                            uint _10185 = 1065353216u | asuint(_10182);
                            precise float _10190 = 1.0f - (((_10185 & 2147483647u) == 0u) ? asfloat(_10185) : min(1.0f, _10182));
                            _10192 = asuint(_10190);
                        }
                        else
                        {
                            _10192 = 1065353216u;
                        }
                        uint _10193 = _9690 + 28u;
                        float _10194 = min(0.20000000298023223876953125f, 1.0f);
                        float _10201 = ((_9623 & 2147483647u) > 2139095040u) ? min(_10194, _9622) : max(_10194, min(max(0.20000000298023223876953125f, 1.0f), _9622));
                        uint _10202 = _10193 + _9716;
                        float _10209 = asfloat(heap_ByteAddressBuffer(_9706).Load<uint>((min(((_10202 < _9716) ? _10193 : _10202), 2147483584u) >> 2u) * 4 + 0));
                        float _10212 = asfloat(_10192);
                        precise float _10213 = _10209 * _10212;
                        float _10217 = _10213;
                        precise float _10219 = _10209 * _10217;
                        float _10222 = _10219;
                        precise float _10223 = _10222 * _10201;
                        uint _10229 = ((_9725 & 4u) == 0u) ? asuint(_10217) : asuint(_10223);
                        float _10231 = asfloat(_9649);
                        float _10232 = asfloat(_10229);
                        bool _10233 = _10231 > _10232;
                        _9648 = _10233 ? _9646 : asuint(sqrt(mad(_10085, _10085, _10074)));
                        _9650 = asuint((((_9649 | _10229) & 2147483647u) == 0u) ? asfloat(_9649 & _10229) : max(_10231, _10232));
                        _9652 = _10233 ? _9651 : asuint((_10094 || (_10017 == 0.0f)) ? 0.0f : _10093);
                        _9654 = _10233 ? _9653 : asuint((_10094 || (_10046 == 0.0f)) ? 0.0f : _10101);
                        _9656 = uint(0u != (_10233 ? _9655 : (_9725 & 1u)));
                    }
                    else
                    {
                        uint _14051;
                        uint _14053;
                        uint _14055;
                        uint _14057;
                        uint _14059;
                        if (_9641)
                        {
                            precise float _9763 = _9742 * _1564;
                            precise float _9767 = _9607 * _1564;
                            precise float _9775 = mad(_9751, _1622, mad(_9733, _1463, _9763)) - mad(_9608, _1622, mad(_9606, _1463, ((_9607 == 0.0f) || _9543) ? 0.0f : _9767));
                            uint _14050;
                            uint _14052;
                            uint _14054;
                            uint _14056;
                            uint _14058;
                            if ((-0.20000000298023223876953125f) <= _9775)
                            {
                                precise float _9778 = _9742 - _1909;
                                float _9787 = asfloat(w102.y);
                                float _9805 = asfloat(w102.w);
                                precise float _9808 = _9733 - _1907;
                                precise float _9829 = _9778 * _9778;
                                float _9831 = asfloat(_1833);
                                precise float _9832 = _9751 - _9831;
                                bool _9834 = _9751 <= _9831;
                                float _9836 = mad(_9808, _9808, _9829);
                                precise float _9838 = 1.0f / _9805;
                                precise float _9840 = asfloat(w102.z) - asfloat(((_9725 & 8u) == 0u) ? _9628 : 0u);
                                precise float _9841 = _9787 * _1909;
                                bool _9842 = _9787 == 0.0f;
                                float _9846 = rsqrt(_9836);
                                float _9847 = asfloat(_9834 ? 0u : asuint(_9832));
                                float _9851 = clamp(mad(_9840, _9838, -1.0f), 0.0f, 1.0f);
                                precise float _9852 = (-0.0f) - _9742;
                                precise float _9856 = _9846 * _9778;
                                bool _9857 = _9846 == 0.0f;
                                precise float _9864 = _9846 * _9808;
                                precise float _9870 = (-0.0f) - mad(_9851, -0.5f, 0.75f);
                                float _9871 = mad(_9870, _9805, _9840);
                                uint _9872 = asuint(_9871);
                                precise float _9873 = (-0.5f) * _9851;
                                precise float _9877 = (-0.0f) - _9733;
                                float _9878 = mad(_9877, _9760, mad(_9852, _9787, mad(_9760, _1907, (_9842 || (_1909 == 0.0f)) ? 0.0f : _9841)));
                                uint _9879 = asuint(_9878);
                                bool _9883 = abs(_9878) > abs(_9871);
                                float _9893 = asfloat(_9883 ? ((((0.0f < _9878) || (0.0f > _9878)) && _9883) ? (_9883 ? (1065353216u | (2147483648u & _9879)) : _9872) : 0u) : _9879);
                                float _9894 = asfloat(2147483647u & _9872);
                                precise float _9895 = _9893 * _9894;
                                precise float _9901 = _9831 - _9751;
                                precise float _9902 = _1909 - _9742;
                                float _9903 = asfloat(_9834 ? 0u : 1065353216u);
                                precise float _9904 = _9903 * _9901;
                                float _9908 = ((_9903 == 0.0f) || (_9901 == 0.0f)) ? 0.0f : _9904;
                                precise float _9909 = _1907 - _9733;
                                precise float _9910 = (-0.0f) - (_9883 ? (((_9893 == 0.0f) || (_9894 == 0.0f)) ? 0.0f : _9895) : _9893);
                                float _9911 = mad(_9910, _9787, _9902);
                                precise float _9912 = _9908 * _9908;
                                float _9913 = mad(_9910, _9760, _9909);
                                float _9916 = sqrt(mad(_9913, _9913, mad(_9911, _9911, _9912)));
                                uint _9955;
                                if (0.0f < _9916)
                                {
                                    precise float _9918 = 1.0f / _9916;
                                    precise float _9919 = (-0.25f) + (_9873);
                                    precise float _9921 = 1.0f / asfloat(_9629 ? asuint(asfloat(w100.y)) : asuint(asfloat(w100.x)));
                                    precise float _9922 = _9911 * _9918;
                                    bool _9924 = _9918 == 0.0f;
                                    float _9926 = ((_9911 == 0.0f) || _9924) ? 0.0f : _9922;
                                    precise float _9927 = _9913 * _9918;
                                    precise float _9931 = _9787 * _9926;
                                    precise float _9938 = (-0.0f) - mad(abs(mad(_9760, ((_9913 == 0.0f) || _9924) ? 0.0f : _9927, (_9842 || (_9926 == 0.0f)) ? 0.0f : _9931)), _9919, 1.0f);
                                    float _9939 = mad(_9938, _9805, _9916);
                                    precise float _9940 = _9939 * _9921;
                                    float _9945 = clamp(((_9939 == 0.0f) || (_9921 == 0.0f)) ? 0.0f : _9940, 0.0f, 1.0f);
                                    uint _9948 = 1065353216u | asuint(_9945);
                                    precise float _9953 = 1.0f - (((_9948 & 2147483647u) == 0u) ? asfloat(_9948) : min(1.0f, _9945));
                                    _9955 = asuint(_9953);
                                }
                                else
                                {
                                    _9955 = 1065353216u;
                                }
                                uint _9956 = _9690 + 28u;
                                float _9957 = min(0.20000000298023223876953125f, 1.0f);
                                float _9965 = ((_9623 & 2147483647u) > 2139095040u) ? min(_9957, _9622) : max(_9957, min(max(0.20000000298023223876953125f, 1.0f), _9622));
                                uint _9966 = _9956 + _9716;
                                float _9973 = asfloat(heap_ByteAddressBuffer(_9706).Load<uint>((min(((_9966 < _9716) ? _9956 : _9966), 2147483584u) >> 2u) * 4 + 0));
                                float _9976 = asfloat(_9955);
                                precise float _9977 = _9973 * _9976;
                                float _9981 = _9977;
                                precise float _9983 = _9973 * _9981;
                                float _9986 = _9983;
                                precise float _9987 = _9986 * _9965;
                                uint _9993 = ((_9725 & 4u) == 0u) ? asuint(_9981) : asuint(_9987);
                                float _9995 = asfloat(_9649);
                                float _9996 = asfloat(_9993);
                                bool _9997 = _9995 > _9996;
                                _14050 = _9997 ? _9646 : asuint(sqrt(mad(_9847, _9847, _9836)));
                                _14052 = asuint((((_9649 | _9993) & 2147483647u) == 0u) ? asfloat(_9649 & _9993) : max(_9995, _9996));
                                _14054 = _9997 ? _9651 : asuint((_9857 || (_9778 == 0.0f)) ? 0.0f : _9856);
                                _14056 = _9997 ? _9653 : asuint((_9857 || (_9808 == 0.0f)) ? 0.0f : _9864);
                                _14058 = uint(0u != (_9997 ? _9655 : (_9725 & 1u)));
                            }
                            else
                            {
                                _14050 = _9646;
                                _14052 = _9649;
                                _14054 = _9651;
                                _14056 = _9653;
                                _14058 = _9655;
                            }
                            _14051 = _14050;
                            _14053 = _14052;
                            _14055 = _14054;
                            _14057 = _14056;
                            _14059 = _14058;
                        }
                        else
                        {
                            _14051 = _9646;
                            _14053 = _9649;
                            _14055 = _9651;
                            _14057 = _9653;
                            _14059 = _9655;
                        }
                        _9648 = _14051;
                        _9650 = _14053;
                        _9652 = _14055;
                        _9654 = _14057;
                        _9656 = _14059;
                    }
                    uint _9645 = _9644 + 1u;
                    if (_9645 == _9619)
                    {
                        break;
                    }
                    else
                    {
                        _9644 = _9645;
                        _9646 = _9648;
                        _9649 = _9650;
                        _9651 = _9652;
                        _9653 = _9654;
                        _9655 = _9656;
                        continue;
                    }
                }
                _10251 = _9648;
                _10252 = _9650;
                _10253 = _9652;
                _10254 = _9654;
                _10255 = _9656;
            }
            bool _10256 = _1251 != 0u;
            uint _10316;
            uint _10317;
            if (_1642)
            {
                _10316 = _960;
                _10317 = _959;
            }
            else
            {
                precise float _10257 = (-7823.30029296875f) * _1063;
                precise float _10261 = 12.98980045318603515625f * _1063;
                float _10264 = mad(1298.9801025390625f, _1063, _10257);
                precise float _10266 = (-0.0f) - (_10261);
                float _10267 = mad(78.233001708984375f, _1063, _10266);
                precise float _10269 = 0.15915493667125701904296875f * _10264;
                precise float _10272 = 0.15915493667125701904296875f * _10267;
                precise float _10277 = (-0.0f) - trunc(_10269);
                float _10278 = mad(_10264, 0.15915493667125701904296875f, _10277);
                precise float _10279 = (-0.0f) - trunc(_10272);
                float _10280 = mad(_10267, 0.15915493667125701904296875f, _10279);
                precise float _10282 = _10278 - round(_10278);
                float _10284 = (_10278 == 0.0f) ? _10278 : _10282;
                precise float _10285 = _10284 * 6.283185482025146484375f;
                float _10289 = (abs(_10284) == 0.5f) ? 0.0f : sin(_10285);
                precise float _10291 = _10280 - round(_10280);
                float _10293 = (_10280 == 0.0f) ? _10280 : _10291;
                precise float _10294 = _10293 * 6.283185482025146484375f;
                float _10298 = (abs(_10293) == 0.5f) ? 0.0f : sin(_10294);
                precise float _10299 = 43758.546875f * _10289;
                precise float _10303 = 43758.546875f * _10298;
                float _10306 = frac(_10299);
                float _10309 = frac(_10303);
                precise float _10312 = 0.5f - ((_10306 >= 1.0f) ? 0.999999940395355224609375f : _10306);
                precise float _10314 = 0.5f - ((_10309 >= 1.0f) ? 0.999999940395355224609375f : _10309);
                _10316 = asuint(_10312);
                _10317 = asuint(_10314);
            }
            bool _10319 = !_10256;
            bool _10320 = (0u != _10255) && _10319;
            uint _10325 = _1122 + _1152;
            uint _10333 = asuint(asfloat(heap_ByteAddressBuffer(_1142).Load<uint>((min(max(_1122, _10325), 2147483584u) >> 2u) * 4 + 0)));
            uint _10728;
            uint _10729;
            uint _10730;
            if (int(_10333) < int(1u))
            {
                _10728 = _9540;
                _10729 = _9571;
                _10730 = _9567;
            }
            else
            {
                float _10335 = mad(_1775, 0.5f, 1.0f);
                precise float _10336 = 1.0f - _1252;
                uint _10337 = asuint(_10336);
                precise float _10338 = 0.0500000007450580596923828125f + _9608;
                float4 _10347 = asfloat(uint4(_4217, _4217, _4217, heap_ByteAddressBuffer(_1238).Load<uint>(((min((_1237 + 240u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
                float _10348 = _10347.w;
                bool _10351 = (_10348 < 0.0f) || (_10348 > 0.0f);
                uint _10357;
                uint _10359;
                uint _10361;
                uint _10354 = 0u;
                uint _10356 = _9540;
                uint _10358 = _9571;
                uint _10360 = _9567;
                uint _10393;
                uint _10408;
                uint _10418;
                uint _10427;
                bool _10432;
                uint _10403 = asuint(asfloat(table_lists.Load<uint>(((_245 + 1376u) >> 5u) << 2u)));
                bool _10405 = (_10403 >> 31u) != 0u;
                for (;;)
                {
                    uint _10364 = _10354 + (uint(int(_10354) >> int(31u)) >> 30u);
                    uint _10367 = _1122 + ((_10364 & 4294967292u) + 4u);
                    uint _10368 = _10367 + _1152;
                    uint _10376 = asuint(asfloat(heap_ByteAddressBuffer(_1142).Load<uint>((min(max(_10367, _10368), 2147483584u) >> 2u) * 4 + 0)));
                    uint _10380 = ((_10354 - (_10364 & 536870908u)) << 3u) | 524288u;
                    uint _10382 = (_10380 >> 16u) & 127u;
                    uint _10383 = _10380 & 31u;
                    uint _10386 = _10383 & 31u;
                    _10393 = ((_10382 >= 32u) ? (_10376 >> _10383) : spvBitfieldUExtract(_10376, _10386, min(((_10382 & 31u) & 31u), (32u - _10386)))) * 60u;
                    _10408 = min((_10405 ? 606783u : _10403), 999999u);
                    _10418 = _10405 ? (_10403 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_10403, 2097151u) << 2u)));
                    const uint2 w103 = heap_ByteAddressBuffer(_10408).Load2(in_view(_10393 + 52u, _10418));
                    _10427 = asuint(asfloat(w103.y));
                    _10432 = ((1u & (_10427 >> 1u)) == 1u) && (!_10351);
                    if (_10432)
                    {
                        _10357 = _10356;
                        _10359 = _10358;
                        _10361 = _10360;
                    }
                    else
                    {
                        const uint4 w104 = heap_ByteAddressBuffer(_10408).Load4(in_view(_10393 + 16u, _10418));
                        float _10476 = asfloat(w104.x);
                        float _10485 = asfloat(w104.y);
                        float _10495 = asfloat(w104.z);
                        float _10505 = asfloat(w104.w);
                        bool _10509 = (_10427 & 8u) == 0u;
                        const uint4 w105 = heap_ByteAddressBuffer(_10408).Load4(in_view(_10393, _10418));
                        precise float _10510 = asfloat(w105.y) - _1909;
                        precise float _10511 = asfloat(w105.x) - _1907;
                        uint _10529 = 148u + _1858;
                        precise float _10537 = _10485 * _10335;
                        precise float _10543 = _10510 * _10510;
                        precise float _10544 = _10495 * _10335;
                        bool _10549 = _10505 < 0.0f;
                        float _10551 = mad(_10511, _10511, _10543);
                        float _10553 = rsqrt(_10551);
                        float _10555 = asfloat(_10509 ? asuint(_10495) : asuint(_10544));
                        precise float _10556 = asfloat(_10509 ? asuint(_10485) : asuint(_10537)) - _10555;
                        precise float _10558 = _10553 * _10510;
                        bool _10559 = _10553 == 0.0f;
                        float _10562 = (_10559 || (_10510 == 0.0f)) ? 0.0f : _10558;
                        precise float _10563 = _10553 * _10511;
                        float _10566 = (_10559 || (_10511 == 0.0f)) ? 0.0f : _10563;
                        precise float _10567 = _10476 * _10562;
                        precise float _10572 = (-0.0f) - asfloat(heap_ByteAddressBuffer(_1848).Load<uint>(_1858 + 148u));
                        const uint2 w106 = heap_ByteAddressBuffer(_10408).Load2(in_view(_10393 + 32u, _10418));
                        float _10573 = mad(_10562, _10572, asfloat(w106.y));
                        float _10574 = mad(_10572, _10566, asfloat(w106.x));
                        float _10575 = mad(asfloat(w105.w), _10566, ((_10476 == 0.0f) || (_10562 == 0.0f)) ? 0.0f : _10567);
                        precise float _10584 = _10575 * _10575;
                        precise float _10586 = _10573 * _10573;
                        precise float _10587 = 1.0f / mad(_10584, _10556, _10555);
                        precise float _10589 = 1.0f / asfloat(w103.x);
                        precise float _10590 = (-0.0f) - sqrt(_10551);
                        float _10592 = clamp(mad(_10590, _10587, 1.0f), 0.0f, 1.0f);
                        float _10593 = rsqrt(mad(_10574, _10574, _10586));
                        precise float _10595 = asfloat(w105.z) - asfloat(_1833);
                        precise float _10596 = _10592 * _1067;
                        float _10600 = _10596;
                        precise float _10601 = (-0.0f) - _10595;
                        precise float _10602 = _10601 * _10589;
                        precise float _10607 = (((_10601 == 0.0f) || (_10589 == 0.0f)) ? 0.0f : _10602) + 1.0f;
                        float _10608 = clamp(_10607, 0.0f, 1.0f);
                        float _10609 = abs(_10505);
                        precise float _10610 = _10600 * _10609;
                        float _10614 = _10610;
                        precise float _10615 = _10574 * _10593;
                        bool _10617 = _10593 == 0.0f;
                        uint _10620 = asuint(((_10574 == 0.0f) || _10617) ? 0.0f : _10615);
                        precise float _10621 = _10573 * _10593;
                        uint _10625 = asuint(((_10573 == 0.0f) || _10617) ? 0.0f : _10621);
                        precise float _10626 = _10614 * _10608;
                        float _10630 = _10626;
                        uint _14047;
                        uint _14048;
                        uint _14049;
                        if (0.0f < _10630)
                        {
                            float _10637 = asfloat(_10549 ? (_10625 ^ 2147483648u) : _10625);
                            precise float _10638 = _1564 * _10637;
                            float _10642 = min(0.20000000298023223876953125f, 1.0f);
                            float _10649 = ((_10337 & 2147483647u) > 2139095040u) ? min(_10642, _10336) : max(_10642, min(max(0.20000000298023223876953125f, 1.0f), _10336));
                            precise float _10650 = _10505 * _10630;
                            float _10654 = _10650;
                            precise float _10656 = 1.33333337306976318359375f * _10630;
                            float _10660 = asfloat(_10549 ? (_10620 ^ 2147483648u) : _10620);
                            float _10661 = mad(_1463, _10660, (_9543 || (_10637 == 0.0f)) ? 0.0f : _10638);
                            precise float _10663 = _10654 * _10649;
                            float _10669 = asfloat(_10356);
                            precise float _10670 = _9606 - _10669;
                            precise float _10671 = (-0.0f) - _10661;
                            float _10672 = mad(_10671, _1564, _10637);
                            float _10673 = mad(_10671, _1463, _10660);
                            precise float _10674 = _1622 * _10661;
                            float _10678 = ((_1622 == 0.0f) || (_10661 == 0.0f)) ? 0.0f : _10674;
                            uint _10679 = ((_10427 & 4u) == 0u) ? asuint(_10630) : asuint(_10663);
                            float _10680 = asfloat(_10358);
                            precise float _10681 = _9607 - _10680;
                            precise float _10682 = _10672 * _10672;
                            float _10683 = asfloat(_10360);
                            precise float _10684 = _10338 - _10683;
                            float _10685 = mad(clamp(_10656, 0.0f, 1.0f), -0.5f, 1.0f);
                            float _10686 = asfloat(_10679);
                            float _10691 = clamp(((_10679 & 2147483647u) == 0u) ? _10686 : max(_10686, _10686), 0.0f, 1.0f);
                            precise float _10694 = _1616 * _10678;
                            float _10698 = rsqrt(mad(_10678, _10678, mad(_10673, _10673, _10682)));
                            precise float _10699 = _10698 * _1616;
                            float _10702 = ((_10698 == 0.0f) || _1785) ? 0.0f : _10699;
                            precise float _10703 = (-0.0f) - ((_1785 || (_10678 == 0.0f)) ? 0.0f : _10694);
                            precise float _10705 = _10702 * _10673;
                            bool _10706 = _10702 == 0.0f;
                            precise float _10710 = _10702 * _10672;
                            _14047 = asuint(mad(_10691, mad((_10706 || (_10673 == 0.0f)) ? 0.0f : _10705, _10685, _10670), _10669));
                            _14048 = asuint(mad(_10691, mad((_10706 || (_10672 == 0.0f)) ? 0.0f : _10710, _10685, _10681), _10680));
                            _14049 = asuint(mad(_10691, mad(_10703, _10698, _10684), _10683));
                        }
                        else
                        {
                            _14047 = _10356;
                            _14048 = _10358;
                            _14049 = _10360;
                        }
                        _10357 = _14047;
                        _10359 = _14048;
                        _10361 = _14049;
                    }
                    uint _10355 = _10354 + 1u;
                    if (_10355 == _10333)
                    {
                        break;
                    }
                    else
                    {
                        _10354 = _10355;
                        _10356 = _10357;
                        _10358 = _10359;
                        _10360 = _10361;
                        continue;
                    }
                }
                _10728 = _10357;
                _10729 = _10359;
                _10730 = _10361;
            }
            precise float _10731 = 0.9900000095367431640625f * _1621;
            float _10734 = _10731;
            float _10735 = asfloat(_10252);
            precise float _10736 = _10734 * _10735;
            float _10740 = _10736;
            uint _10842;
            uint _10843;
            uint _10844;
            if (0.0f < _10740)
            {
                float _10742 = asfloat(_10320 ? (_10253 ^ 2147483648u) : _10317);
                precise float _10743 = _1564 * _10742;
                float _10747 = asfloat(_10729);
                precise float _10748 = _10747 - _1573;
                float _10749 = asfloat(_10728);
                precise float _10750 = _10749 - _1569;
                float _10751 = asfloat(_10730);
                precise float _10752 = _10751 - _1578;
                float _10753 = asfloat(_10320 ? (_10254 ^ 2147483648u) : _10316);
                float _10754 = mad(_1463, _10753, (_9543 || (_10742 == 0.0f)) ? 0.0f : _10743);
                precise float _10755 = _10748 * _1564;
                precise float _10759 = (-1.0f) + _10751;
                float _10760 = asfloat(_10251);
                precise float _10761 = 6.666666507720947265625f * _10760;
                precise float _10766 = (-0.0f) - _10754;
                float _10767 = mad(_10766, _1564, _10742);
                float _10769 = mad(_10766, _1463, _10753);
                precise float _10770 = _1622 * _10754;
                float _10774 = ((_1622 == 0.0f) || (_10754 == 0.0f)) ? 0.0f : _10770;
                precise float _10775 = 1.33333337306976318359375f * _10740;
                precise float _10779 = _10767 * _10767;
                float _10780 = mad(_10752, _1622, mad(_10750, _1463, ((_10748 == 0.0f) || _9543) ? 0.0f : _10755));
                precise float _10784 = _10767 * _1616;
                float _10787 = ((_10767 == 0.0f) || _1785) ? 0.0f : _10784;
                float _10788 = mad(clamp(_10775, 0.0f, 1.0f), -0.5f, 1.0f);
                precise float _10790 = (-0.0f) - _10780;
                float _10791 = mad(_1622, _10790, _10751);
                precise float _10793 = mad(_1629, -0.00999999977648258209228515625f, 0.02999999932944774627685546875f) - _10751;
                precise float _10794 = _10769 * _1616;
                float _10797 = ((_10769 == 0.0f) || _1785) ? 0.0f : _10794;
                precise float _10798 = _10780 * _1463;
                bool _10799 = _10780 == 0.0f;
                uint _10804 = _1579 | asuint(_10791);
                float _10808 = ((_10804 & 2147483647u) == 0u) ? asfloat(_10804) : min(_1578, _10791);
                precise float _10809 = _1616 * _10774;
                precise float _10813 = _10780 * _1564;
                float _10816 = rsqrt(mad(_10774, _10774, mad(_10769, _10769, _10779)));
                precise float _10817 = _10793 + _10808;
                precise float _10818 = _10791 - _10808;
                precise float _10819 = _10759 + clamp(_10761, 0.0f, 1.0f);
                precise float _10820 = _10787 * _10816;
                bool _10822 = _10816 == 0.0f;
                precise float _10825 = (-0.0f) - ((_1785 || (_10774 == 0.0f)) ? 0.0f : _10809);
                precise float _10827 = _10797 * _10816;
                precise float _10831 = (-0.0f) - ((_10799 || _9543) ? 0.0f : _10813);
                precise float _10834 = (-0.0f) - ((_10799 || _1650) ? 0.0f : _10798);
                _10842 = asuint(mad(mad(((_10797 == 0.0f) || _10822) ? 0.0f : _10827, _10788, _10834), _10740, _10749));
                _10843 = asuint(mad(mad(((_10787 == 0.0f) || _10822) ? 0.0f : _10820, _10788, _10831), _10740, _10747));
                _10844 = asuint(mad(mad(_10818, _1629, mad(_10825, _10816, _10817)), _10740, _10819));
            }
            else
            {
                _10842 = _10728;
                _10843 = _10729;
                _10844 = _10730;
            }
            uint _10845 = _1122 + 60u;
            uint _10846 = _10845 + _1152;
            uint _10854 = asuint(asfloat(heap_ByteAddressBuffer(_1142).Load<uint>((min(max(_10845, _10846), 2147483584u) >> 2u) * 4 + 0)));
            uint _11477;
            uint _11478;
            uint _11479;
            uint _11480;
            uint _11481;
            if (int(_10854) < int(1u))
            {
                _11477 = 1041865114u;
                _11478 = 0u;
                _11479 = 1065353216u;
                _11480 = 1065353216u;
                _11481 = 0u;
            }
            else
            {
                precise float _10856 = 1.0f - _1775;
                precise float _10857 = 1.0f - _1252;
                uint _10858 = asuint(_10857);
                precise float _10859 = 0.100000001490116119384765625f * _10856;
                uint _10862 = asuint(_10859);
                float4 _10870 = asfloat(uint4(_4217, _4217, _4217, heap_ByteAddressBuffer(_1238).Load<uint>(((min((_1237 + 240u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
                float _10871 = _10870.w;
                bool _10874 = (_10871 < 0.0f) || (_10871 > 0.0f);
                uint _10880;
                uint _10882;
                uint _10884;
                uint _10886;
                uint _10888;
                uint _10877 = 0u;
                uint _10879 = 1041865114u;
                uint _10881 = 0u;
                uint _10883 = 1065353216u;
                uint _10885 = 1065353216u;
                uint _10887 = 0u;
                uint _10920;
                uint _10936;
                uint _10946;
                uint _10955;
                float _10963;
                float _10972;
                float _10981;
                uint _10982;
                float _10990;
                bool _10992;
                uint _10931 = asuint(asfloat(table_lists.Load<uint>(((_245 + 1280u) >> 5u) << 2u)));
                bool _10933 = (_10931 >> 31u) != 0u;
                for (;;)
                {
                    uint _10891 = _10877 + (uint(int(_10877) >> int(31u)) >> 30u);
                    uint _10894 = _1122 + ((_10891 & 4294967292u) + 64u);
                    uint _10895 = _10894 + _1152;
                    uint _10903 = asuint(asfloat(heap_ByteAddressBuffer(_1142).Load<uint>((min(max(_10894, _10895), 2147483584u) >> 2u) * 4 + 0)));
                    uint _10907 = ((_10877 - (_10891 & 536870908u)) << 3u) | 524288u;
                    uint _10909 = (_10907 >> 16u) & 127u;
                    uint _10910 = _10907 & 31u;
                    uint _10913 = _10910 & 31u;
                    _10920 = ((_10909 >= 32u) ? (_10903 >> _10910) : spvBitfieldUExtract(_10903, _10913, min(((_10909 & 31u) & 31u), (32u - _10913)))) * 60u;
                    _10936 = min((_10933 ? 606783u : _10931), 999999u);
                    _10946 = _10933 ? (_10931 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_10931, 2097151u) << 2u)));
                    const uint4 w107 = heap_ByteAddressBuffer(_10936).Load4(in_view(_10920 + 44u, _10946));
                    _10955 = asuint(asfloat(w107.w));
                    const uint3 w108 = heap_ByteAddressBuffer(_10936).Load3(in_view(_10920, _10946));
                    _10963 = asfloat(w108.x);
                    _10972 = asfloat(w108.y);
                    _10981 = asfloat(w108.z);
                    _10982 = _10920 + 12u;
                    const uint4 w109 = heap_ByteAddressBuffer(_10936).Load4(in_view(_10982, _10946));
                    _10990 = asfloat(w109.x);
                    _10992 = (_10955 & 2u) == 0u;
                    if (_10992)
                    {
                        precise float _11243 = _10972 - _1909;
                        float _11252 = asfloat(w109.y);
                        float _11270 = asfloat(w109.w);
                        precise float _11272 = _10963 - _1907;
                        precise float _11293 = _11243 * _11243;
                        float _11295 = asfloat(_1833);
                        precise float _11296 = _10981 - _11295;
                        bool _11298 = _10981 <= _11295;
                        float _11300 = mad(_11272, _11272, _11293);
                        precise float _11302 = 1.0f / _11270;
                        precise float _11304 = asfloat(w109.z) - asfloat(((_10955 & 8u) == 0u) ? _10862 : 0u);
                        precise float _11305 = _11252 * _1909;
                        bool _11306 = _11252 == 0.0f;
                        float _11310 = rsqrt(_11300);
                        float _11311 = asfloat(_11298 ? 0u : asuint(_11296));
                        float _11315 = clamp(mad(_11304, _11302, -1.0f), 0.0f, 1.0f);
                        precise float _11316 = (-0.0f) - _10972;
                        precise float _11319 = _11310 * _11243;
                        bool _11320 = _11310 == 0.0f;
                        precise float _11327 = _11310 * _11272;
                        precise float _11333 = (-0.0f) - mad(_11315, -0.5f, 0.75f);
                        float _11334 = mad(_11333, _11270, _11304);
                        uint _11335 = asuint(_11334);
                        precise float _11336 = (-0.5f) * _11315;
                        precise float _11340 = (-0.0f) - _10963;
                        float _11341 = mad(_11340, _10990, mad(_11316, _11252, mad(_10990, _1907, (_11306 || (_1909 == 0.0f)) ? 0.0f : _11305)));
                        uint _11342 = asuint(_11341);
                        bool _11346 = abs(_11341) > abs(_11334);
                        float _11356 = asfloat(_11346 ? ((((0.0f < _11341) || (0.0f > _11341)) && _11346) ? (_11346 ? (1065353216u | (2147483648u & _11342)) : _11335) : 0u) : _11342);
                        float _11357 = asfloat(2147483647u & _11335);
                        precise float _11358 = _11356 * _11357;
                        precise float _11364 = _11295 - _10981;
                        precise float _11365 = _1909 - _10972;
                        float _11366 = asfloat(_11298 ? 0u : 1065353216u);
                        precise float _11367 = _11366 * _11364;
                        float _11371 = ((_11366 == 0.0f) || (_11364 == 0.0f)) ? 0.0f : _11367;
                        precise float _11372 = _1907 - _10963;
                        precise float _11373 = (-0.0f) - (_11346 ? (((_11356 == 0.0f) || (_11357 == 0.0f)) ? 0.0f : _11358) : _11356);
                        float _11374 = mad(_11373, _11252, _11365);
                        precise float _11375 = _11371 * _11371;
                        float _11376 = mad(_11373, _10990, _11372);
                        float _11379 = sqrt(mad(_11376, _11376, mad(_11374, _11374, _11375)));
                        uint _11418;
                        if (0.0f < _11379)
                        {
                            precise float _11381 = (-0.25f) + (_11336);
                            precise float _11382 = 1.0f / _11379;
                            precise float _11384 = 1.0f / asfloat(_10256 ? asuint(asfloat(w107.y)) : asuint(asfloat(w107.x)));
                            precise float _11385 = _11374 * _11382;
                            bool _11387 = _11382 == 0.0f;
                            float _11389 = ((_11374 == 0.0f) || _11387) ? 0.0f : _11385;
                            precise float _11390 = _11376 * _11382;
                            precise float _11394 = _11252 * _11389;
                            precise float _11401 = (-0.0f) - mad(abs(mad(_10990, ((_11376 == 0.0f) || _11387) ? 0.0f : _11390, (_11306 || (_11389 == 0.0f)) ? 0.0f : _11394)), _11381, 1.0f);
                            float _11402 = mad(_11401, _11270, _11379);
                            precise float _11403 = _11402 * _11384;
                            float _11408 = clamp(((_11402 == 0.0f) || (_11384 == 0.0f)) ? 0.0f : _11403, 0.0f, 1.0f);
                            uint _11411 = 1065353216u | asuint(_11408);
                            precise float _11416 = 1.0f - (((_11411 & 2147483647u) == 0u) ? asfloat(_11411) : min(1.0f, _11408));
                            _11418 = asuint(_11416);
                        }
                        else
                        {
                            _11418 = 1065353216u;
                        }
                        uint _11419 = _10920 + 28u;
                        float _11420 = min(0.20000000298023223876953125f, 1.0f);
                        float _11427 = ((_10858 & 2147483647u) > 2139095040u) ? min(_11420, _10857) : max(_11420, min(max(0.20000000298023223876953125f, 1.0f), _10857));
                        uint _11428 = _11419 + _10946;
                        float _11435 = asfloat(heap_ByteAddressBuffer(_10936).Load<uint>((min(((_11428 < _10946) ? _11419 : _11428), 2147483584u) >> 2u) * 4 + 0));
                        float _11438 = asfloat(_11418);
                        precise float _11439 = _11435 * _11438;
                        float _11443 = _11439;
                        precise float _11445 = _11435 * _11443;
                        float _11448 = _11445;
                        precise float _11449 = _11448 * _11427;
                        uint _11455 = ((_10955 & 4u) == 0u) ? asuint(_11443) : asuint(_11449);
                        float _11457 = asfloat(_10881);
                        float _11458 = asfloat(_11455);
                        bool _11459 = _11457 > _11458;
                        _10880 = _11459 ? _10879 : asuint(sqrt(mad(_11311, _11311, _11300)));
                        _10882 = asuint((((_10881 | _11455) & 2147483647u) == 0u) ? asfloat(_10881 & _11455) : max(_11457, _11458));
                        _10884 = _11459 ? _10883 : asuint((_11320 || (_11243 == 0.0f)) ? 0.0f : _11319);
                        _10886 = _11459 ? _10885 : asuint((_11320 || (_11272 == 0.0f)) ? 0.0f : _11327);
                        _10888 = uint(0u != (_11459 ? _10887 : (_10955 & 1u)));
                    }
                    else
                    {
                        uint _14038;
                        uint _14040;
                        uint _14042;
                        uint _14044;
                        uint _14046;
                        if (_10874)
                        {
                            precise float _10993 = _10972 * _1564;
                            precise float _10997 = _9607 * _1564;
                            precise float _11005 = mad(_10981, _1622, mad(_10963, _1463, _10993)) - mad(_9608, _1622, mad(_9606, _1463, ((_9607 == 0.0f) || _9543) ? 0.0f : _10997));
                            uint _14037;
                            uint _14039;
                            uint _14041;
                            uint _14043;
                            uint _14045;
                            if ((-0.20000000298023223876953125f) <= _11005)
                            {
                                precise float _11007 = _10972 - _1909;
                                float _11016 = asfloat(w109.y);
                                float _11034 = asfloat(w109.w);
                                precise float _11036 = _10963 - _1907;
                                precise float _11057 = _11007 * _11007;
                                float _11059 = asfloat(_1833);
                                precise float _11060 = _10981 - _11059;
                                bool _11062 = _10981 <= _11059;
                                float _11064 = mad(_11036, _11036, _11057);
                                precise float _11066 = 1.0f / _11034;
                                precise float _11068 = asfloat(w109.z) - asfloat(((_10955 & 8u) == 0u) ? _10862 : 0u);
                                precise float _11069 = _11016 * _1909;
                                bool _11070 = _11016 == 0.0f;
                                float _11074 = rsqrt(_11064);
                                float _11075 = asfloat(_11062 ? 0u : asuint(_11060));
                                float _11079 = clamp(mad(_11068, _11066, -1.0f), 0.0f, 1.0f);
                                precise float _11080 = (-0.0f) - _10972;
                                precise float _11083 = _11074 * _11007;
                                bool _11084 = _11074 == 0.0f;
                                precise float _11091 = _11074 * _11036;
                                precise float _11097 = (-0.0f) - mad(_11079, -0.5f, 0.75f);
                                float _11098 = mad(_11097, _11034, _11068);
                                uint _11099 = asuint(_11098);
                                precise float _11100 = (-0.5f) * _11079;
                                precise float _11104 = (-0.0f) - _10963;
                                float _11105 = mad(_11104, _10990, mad(_11080, _11016, mad(_10990, _1907, (_11070 || (_1909 == 0.0f)) ? 0.0f : _11069)));
                                uint _11106 = asuint(_11105);
                                bool _11110 = abs(_11105) > abs(_11098);
                                float _11120 = asfloat(_11110 ? ((((0.0f < _11105) || (0.0f > _11105)) && _11110) ? (_11110 ? (1065353216u | (2147483648u & _11106)) : _11099) : 0u) : _11106);
                                float _11121 = asfloat(2147483647u & _11099);
                                precise float _11122 = _11120 * _11121;
                                precise float _11128 = _11059 - _10981;
                                precise float _11129 = _1909 - _10972;
                                float _11130 = asfloat(_11062 ? 0u : 1065353216u);
                                precise float _11131 = _11130 * _11128;
                                float _11135 = ((_11130 == 0.0f) || (_11128 == 0.0f)) ? 0.0f : _11131;
                                precise float _11136 = _1907 - _10963;
                                precise float _11137 = (-0.0f) - (_11110 ? (((_11120 == 0.0f) || (_11121 == 0.0f)) ? 0.0f : _11122) : _11120);
                                float _11138 = mad(_11137, _11016, _11129);
                                precise float _11139 = _11135 * _11135;
                                float _11140 = mad(_11137, _10990, _11136);
                                float _11143 = sqrt(mad(_11140, _11140, mad(_11138, _11138, _11139)));
                                uint _11182;
                                if (0.0f < _11143)
                                {
                                    precise float _11145 = 1.0f / _11143;
                                    precise float _11146 = (-0.25f) + (_11100);
                                    precise float _11148 = 1.0f / asfloat(_10256 ? asuint(asfloat(w107.y)) : asuint(asfloat(w107.x)));
                                    precise float _11149 = _11138 * _11145;
                                    bool _11151 = _11145 == 0.0f;
                                    float _11153 = ((_11138 == 0.0f) || _11151) ? 0.0f : _11149;
                                    precise float _11154 = _11140 * _11145;
                                    precise float _11158 = _11016 * _11153;
                                    precise float _11165 = (-0.0f) - mad(abs(mad(_10990, ((_11140 == 0.0f) || _11151) ? 0.0f : _11154, (_11070 || (_11153 == 0.0f)) ? 0.0f : _11158)), _11146, 1.0f);
                                    float _11166 = mad(_11165, _11034, _11143);
                                    precise float _11167 = _11166 * _11148;
                                    float _11172 = clamp(((_11166 == 0.0f) || (_11148 == 0.0f)) ? 0.0f : _11167, 0.0f, 1.0f);
                                    uint _11175 = 1065353216u | asuint(_11172);
                                    precise float _11180 = 1.0f - (((_11175 & 2147483647u) == 0u) ? asfloat(_11175) : min(1.0f, _11172));
                                    _11182 = asuint(_11180);
                                }
                                else
                                {
                                    _11182 = 1065353216u;
                                }
                                uint _11183 = _10920 + 28u;
                                float _11184 = min(0.20000000298023223876953125f, 1.0f);
                                float _11191 = ((_10858 & 2147483647u) > 2139095040u) ? min(_11184, _10857) : max(_11184, min(max(0.20000000298023223876953125f, 1.0f), _10857));
                                uint _11192 = _11183 + _10946;
                                float _11199 = asfloat(heap_ByteAddressBuffer(_10936).Load<uint>((min(((_11192 < _10946) ? _11183 : _11192), 2147483584u) >> 2u) * 4 + 0));
                                float _11202 = asfloat(_11182);
                                precise float _11203 = _11199 * _11202;
                                float _11207 = _11203;
                                precise float _11209 = _11199 * _11207;
                                float _11212 = _11209;
                                precise float _11213 = _11212 * _11191;
                                uint _11219 = ((_10955 & 4u) == 0u) ? asuint(_11207) : asuint(_11213);
                                float _11221 = asfloat(_10881);
                                float _11222 = asfloat(_11219);
                                bool _11223 = _11221 > _11222;
                                _14037 = _11223 ? _10879 : asuint(sqrt(mad(_11075, _11075, _11064)));
                                _14039 = asuint((((_10881 | _11219) & 2147483647u) == 0u) ? asfloat(_10881 & _11219) : max(_11221, _11222));
                                _14041 = _11223 ? _10883 : asuint((_11084 || (_11007 == 0.0f)) ? 0.0f : _11083);
                                _14043 = _11223 ? _10885 : asuint((_11084 || (_11036 == 0.0f)) ? 0.0f : _11091);
                                _14045 = uint(0u != (_11223 ? _10887 : (_10955 & 1u)));
                            }
                            else
                            {
                                _14037 = _10879;
                                _14039 = _10881;
                                _14041 = _10883;
                                _14043 = _10885;
                                _14045 = _10887;
                            }
                            _14038 = _14037;
                            _14040 = _14039;
                            _14042 = _14041;
                            _14044 = _14043;
                            _14046 = _14045;
                        }
                        else
                        {
                            _14038 = _10879;
                            _14040 = _10881;
                            _14042 = _10883;
                            _14044 = _10885;
                            _14046 = _10887;
                        }
                        _10880 = _14038;
                        _10882 = _14040;
                        _10884 = _14042;
                        _10886 = _14044;
                        _10888 = _14046;
                    }
                    uint _10878 = _10877 + 1u;
                    if (_10878 == _10854)
                    {
                        break;
                    }
                    else
                    {
                        _10877 = _10878;
                        _10879 = _10880;
                        _10881 = _10882;
                        _10883 = _10884;
                        _10885 = _10886;
                        _10887 = _10888;
                        continue;
                    }
                }
                _11477 = _10880;
                _11478 = _10882;
                _11479 = _10884;
                _11480 = _10886;
                _11481 = _10888;
            }
            uint _11536;
            uint _11537;
            if (_10256)
            {
                precise float _11482 = (-7823.30029296875f) * _1063;
                precise float _11485 = 12.98980045318603515625f * _1063;
                float _11487 = mad(1298.9801025390625f, _1063, _11482);
                precise float _11488 = (-0.0f) - (_11485);
                float _11489 = mad(78.233001708984375f, _1063, _11488);
                precise float _11490 = 0.15915493667125701904296875f * _11487;
                precise float _11493 = 0.15915493667125701904296875f * _11489;
                precise float _11498 = (-0.0f) - trunc(_11490);
                float _11499 = mad(_11487, 0.15915493667125701904296875f, _11498);
                precise float _11500 = (-0.0f) - trunc(_11493);
                float _11501 = mad(_11489, 0.15915493667125701904296875f, _11500);
                precise float _11503 = _11499 - round(_11499);
                float _11505 = (_11499 == 0.0f) ? _11499 : _11503;
                precise float _11506 = _11505 * 6.283185482025146484375f;
                float _11510 = (abs(_11505) == 0.5f) ? 0.0f : sin(_11506);
                precise float _11512 = _11501 - round(_11501);
                float _11514 = (_11501 == 0.0f) ? _11501 : _11512;
                precise float _11515 = _11514 * 6.283185482025146484375f;
                float _11519 = (abs(_11514) == 0.5f) ? 0.0f : sin(_11515);
                precise float _11520 = 43758.546875f * _11510;
                precise float _11523 = 43758.546875f * _11519;
                float _11526 = frac(_11520);
                float _11529 = frac(_11523);
                precise float _11532 = 0.5f - ((_11526 >= 1.0f) ? 0.999999940395355224609375f : _11526);
                precise float _11534 = 0.5f - ((_11529 >= 1.0f) ? 0.999999940395355224609375f : _11529);
                _11536 = asuint(_11534);
                _11537 = asuint(_11532);
            }
            else
            {
                _11536 = _959;
                _11537 = _960;
            }
            uint _11538 = _1122 + 40u;
            bool _11540 = (0u != _11481) && _10319;
            uint _11545 = _11538 + _1152;
            uint _11553 = asuint(asfloat(heap_ByteAddressBuffer(_1142).Load<uint>((min(max(_11538, _11545), 2147483584u) >> 2u) * 4 + 0)));
            uint _11946;
            uint _11947;
            uint _11948;
            if (int(_11553) < int(1u))
            {
                _11946 = _9569;
                _11947 = _9575;
                _11948 = _9573;
            }
            else
            {
                float _11555 = mad(_1775, 0.5f, 1.0f);
                precise float _11556 = 1.0f - _1252;
                uint _11557 = asuint(_11556);
                precise float _11558 = 0.0500000007450580596923828125f + _9608;
                float4 _11566 = asfloat(uint4(_4217, _4217, _4217, heap_ByteAddressBuffer(_1238).Load<uint>(((min((_1237 + 240u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
                float _11567 = _11566.w;
                bool _11570 = (_11567 < 0.0f) || (_11567 > 0.0f);
                uint _11576;
                uint _11578;
                uint _11580;
                uint _11573 = 0u;
                uint _11575 = _9569;
                uint _11577 = _9575;
                uint _11579 = _9573;
                uint _11612;
                uint _11627;
                uint _11637;
                uint _11646;
                bool _11651;
                uint _11622 = asuint(asfloat(table_lists.Load<uint>(((_245 + 1280u) >> 5u) << 2u)));
                bool _11624 = (_11622 >> 31u) != 0u;
                for (;;)
                {
                    uint _11583 = _11573 + (uint(int(_11573) >> int(31u)) >> 30u);
                    uint _11586 = _1122 + ((_11583 & 4294967292u) + 44u);
                    uint _11587 = _11586 + _1152;
                    uint _11595 = asuint(asfloat(heap_ByteAddressBuffer(_1142).Load<uint>((min(max(_11586, _11587), 2147483584u) >> 2u) * 4 + 0)));
                    uint _11599 = ((_11573 - (_11583 & 536870908u)) << 3u) | 524288u;
                    uint _11601 = (_11599 >> 16u) & 127u;
                    uint _11602 = _11599 & 31u;
                    uint _11605 = _11602 & 31u;
                    _11612 = ((_11601 >= 32u) ? (_11595 >> _11602) : spvBitfieldUExtract(_11595, _11605, min(((_11601 & 31u) & 31u), (32u - _11605)))) * 60u;
                    _11627 = min((_11624 ? 606783u : _11622), 999999u);
                    _11637 = _11624 ? (_11622 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_11622, 2097151u) << 2u)));
                    const uint2 w110 = heap_ByteAddressBuffer(_11627).Load2(in_view(_11612 + 52u, _11637));
                    _11646 = asuint(asfloat(w110.y));
                    _11651 = ((1u & (_11646 >> 1u)) == 1u) && (!_11570);
                    if (_11651)
                    {
                        _11576 = _11575;
                        _11578 = _11577;
                        _11580 = _11579;
                    }
                    else
                    {
                        const uint4 w111 = heap_ByteAddressBuffer(_11627).Load4(in_view(_11612 + 16u, _11637));
                        float _11695 = asfloat(w111.x);
                        float _11704 = asfloat(w111.y);
                        float _11714 = asfloat(w111.z);
                        float _11724 = asfloat(w111.w);
                        bool _11728 = (_11646 & 8u) == 0u;
                        const uint4 w112 = heap_ByteAddressBuffer(_11627).Load4(in_view(_11612, _11637));
                        precise float _11729 = asfloat(w112.y) - _1909;
                        precise float _11730 = asfloat(w112.x) - _1907;
                        uint _11748 = 148u + _1858;
                        precise float _11756 = _11704 * _11555;
                        precise float _11762 = _11729 * _11729;
                        precise float _11763 = _11714 * _11555;
                        bool _11768 = _11724 < 0.0f;
                        float _11770 = mad(_11730, _11730, _11762);
                        float _11772 = rsqrt(_11770);
                        float _11774 = asfloat(_11728 ? asuint(_11714) : asuint(_11763));
                        precise float _11775 = asfloat(_11728 ? asuint(_11704) : asuint(_11756)) - _11774;
                        precise float _11777 = _11772 * _11729;
                        bool _11778 = _11772 == 0.0f;
                        float _11781 = (_11778 || (_11729 == 0.0f)) ? 0.0f : _11777;
                        precise float _11782 = _11772 * _11730;
                        float _11785 = (_11778 || (_11730 == 0.0f)) ? 0.0f : _11782;
                        precise float _11786 = _11695 * _11781;
                        precise float _11791 = (-0.0f) - asfloat(heap_ByteAddressBuffer(_1848).Load<uint>(_1858 + 148u));
                        const uint2 w113 = heap_ByteAddressBuffer(_11627).Load2(in_view(_11612 + 32u, _11637));
                        float _11792 = mad(_11781, _11791, asfloat(w113.y));
                        float _11793 = mad(_11791, _11785, asfloat(w113.x));
                        float _11794 = mad(asfloat(w112.w), _11785, ((_11695 == 0.0f) || (_11781 == 0.0f)) ? 0.0f : _11786);
                        precise float _11803 = _11794 * _11794;
                        precise float _11805 = _11792 * _11792;
                        precise float _11806 = 1.0f / mad(_11803, _11775, _11774);
                        precise float _11808 = 1.0f / asfloat(w110.x);
                        precise float _11809 = (-0.0f) - sqrt(_11770);
                        float _11811 = clamp(mad(_11809, _11806, 1.0f), 0.0f, 1.0f);
                        float _11812 = rsqrt(mad(_11793, _11793, _11805));
                        precise float _11814 = asfloat(w112.z) - asfloat(_1833);
                        precise float _11815 = _11811 * _1067;
                        float _11819 = _11815;
                        precise float _11820 = (-0.0f) - _11814;
                        precise float _11821 = _11820 * _11808;
                        precise float _11826 = (((_11820 == 0.0f) || (_11808 == 0.0f)) ? 0.0f : _11821) + 1.0f;
                        float _11827 = clamp(_11826, 0.0f, 1.0f);
                        float _11828 = abs(_11724);
                        precise float _11829 = _11819 * _11828;
                        float _11833 = _11829;
                        precise float _11834 = _11793 * _11812;
                        bool _11836 = _11812 == 0.0f;
                        uint _11839 = asuint(((_11793 == 0.0f) || _11836) ? 0.0f : _11834);
                        precise float _11840 = _11792 * _11812;
                        uint _11844 = asuint(((_11792 == 0.0f) || _11836) ? 0.0f : _11840);
                        precise float _11845 = _11833 * _11827;
                        float _11849 = _11845;
                        uint _14034;
                        uint _14035;
                        uint _14036;
                        if (0.0f < _11849)
                        {
                            float _11856 = asfloat(_11768 ? (_11844 ^ 2147483648u) : _11844);
                            precise float _11857 = _1564 * _11856;
                            float _11861 = min(0.20000000298023223876953125f, 1.0f);
                            float _11868 = ((_11557 & 2147483647u) > 2139095040u) ? min(_11861, _11556) : max(_11861, min(max(0.20000000298023223876953125f, 1.0f), _11556));
                            precise float _11869 = _11724 * _11849;
                            float _11873 = _11869;
                            precise float _11875 = 1.33333337306976318359375f * _11849;
                            float _11878 = asfloat(_11768 ? (_11839 ^ 2147483648u) : _11839);
                            float _11879 = mad(_1463, _11878, (_9543 || (_11856 == 0.0f)) ? 0.0f : _11857);
                            precise float _11881 = _11873 * _11868;
                            float _11887 = asfloat(_11579);
                            precise float _11888 = _9606 - _11887;
                            precise float _11889 = (-0.0f) - _11879;
                            float _11890 = mad(_11889, _1564, _11856);
                            float _11891 = mad(_11889, _1463, _11878);
                            precise float _11892 = _1622 * _11879;
                            float _11896 = ((_1622 == 0.0f) || (_11879 == 0.0f)) ? 0.0f : _11892;
                            uint _11897 = ((_11646 & 4u) == 0u) ? asuint(_11849) : asuint(_11881);
                            float _11898 = asfloat(_11575);
                            precise float _11899 = _9607 - _11898;
                            precise float _11900 = _11890 * _11890;
                            float _11901 = asfloat(_11577);
                            precise float _11902 = _11558 - _11901;
                            float _11903 = mad(clamp(_11875, 0.0f, 1.0f), -0.5f, 1.0f);
                            float _11904 = asfloat(_11897);
                            float _11909 = clamp(((_11897 & 2147483647u) == 0u) ? _11904 : max(_11904, _11904), 0.0f, 1.0f);
                            precise float _11912 = _1616 * _11896;
                            float _11916 = rsqrt(mad(_11896, _11896, mad(_11891, _11891, _11900)));
                            precise float _11917 = _11916 * _1616;
                            float _11920 = ((_11916 == 0.0f) || _1785) ? 0.0f : _11917;
                            precise float _11921 = (-0.0f) - ((_1785 || (_11896 == 0.0f)) ? 0.0f : _11912);
                            precise float _11923 = _11920 * _11891;
                            bool _11924 = _11920 == 0.0f;
                            precise float _11928 = _11920 * _11890;
                            _14034 = asuint(mad(_11909, mad((_11924 || (_11890 == 0.0f)) ? 0.0f : _11928, _11903, _11899), _11898));
                            _14035 = asuint(mad(_11909, mad(_11921, _11916, _11902), _11901));
                            _14036 = asuint(mad(_11909, mad((_11924 || (_11891 == 0.0f)) ? 0.0f : _11923, _11903, _11888), _11887));
                        }
                        else
                        {
                            _14034 = _11575;
                            _14035 = _11577;
                            _14036 = _11579;
                        }
                        _11576 = _14034;
                        _11578 = _14035;
                        _11580 = _14036;
                    }
                    uint _11574 = _11573 + 1u;
                    if (_11574 == _11553)
                    {
                        break;
                    }
                    else
                    {
                        _11573 = _11574;
                        _11575 = _11576;
                        _11577 = _11578;
                        _11579 = _11580;
                        continue;
                    }
                }
                _11946 = _11576;
                _11947 = _11578;
                _11948 = _11580;
            }
            float _11949 = asfloat(_11478);
            precise float _11950 = _10734 * _11949;
            float _11953 = _11950;
            uint _14028;
            uint _14029;
            uint _14030;
            uint _14031;
            uint _14032;
            uint _14033;
            if (0.0f < _11953)
            {
                float _11955 = asfloat(_11540 ? (_11479 ^ 2147483648u) : _11536);
                precise float _11956 = _1564 * _11955;
                float _11960 = asfloat(_11946);
                precise float _11961 = _11960 - _1573;
                float _11962 = asfloat(_11948);
                precise float _11963 = _11962 - _1569;
                float _11964 = asfloat(_11947);
                precise float _11965 = _11964 - _1578;
                float _11966 = asfloat(_11540 ? (_11480 ^ 2147483648u) : _11537);
                float _11967 = mad(_1463, _11966, (_9543 || (_11955 == 0.0f)) ? 0.0f : _11956);
                precise float _11968 = _11961 * _1564;
                precise float _11973 = (-1.0f) + _11964;
                precise float _11974 = (-0.0f) - _11967;
                float _11975 = mad(_11974, _1564, _11955);
                float _11977 = mad(_11974, _1463, _11966);
                precise float _11978 = _1622 * _11967;
                float _11982 = ((_1622 == 0.0f) || (_11967 == 0.0f)) ? 0.0f : _11978;
                precise float _11983 = mad(_1629, -0.00999999977648258209228515625f, 0.02999999932944774627685546875f) - _11964;
                precise float _11984 = _11975 * _11975;
                float _11985 = mad(_11965, _1622, mad(_11963, _1463, ((_11961 == 0.0f) || _9543) ? 0.0f : _11968));
                precise float _11986 = 1.33333337306976318359375f * _11953;
                precise float _11990 = _11975 * _1616;
                float _11993 = ((_11975 == 0.0f) || _1785) ? 0.0f : _11990;
                float _11994 = asfloat(_11477);
                precise float _11995 = 6.666666507720947265625f * _11994;
                precise float _12000 = (-0.0f) - _11985;
                float _12001 = mad(_1622, _12000, _11964);
                precise float _12003 = _11977 * _1616;
                float _12006 = ((_11977 == 0.0f) || _1785) ? 0.0f : _12003;
                precise float _12007 = _11985 * _1463;
                bool _12008 = _11985 == 0.0f;
                float _12011 = mad(clamp(_11986, 0.0f, 1.0f), -0.5f, 1.0f);
                uint _12014 = _1579 | asuint(_12001);
                float _12018 = ((_12014 & 2147483647u) == 0u) ? asfloat(_12014) : min(_1578, _12001);
                precise float _12019 = _1616 * _11982;
                precise float _12023 = _11985 * _1564;
                float _12026 = rsqrt(mad(_11982, _11982, mad(_11977, _11977, _11984)));
                precise float _12027 = _11983 + _12018;
                precise float _12028 = _12001 - _12018;
                precise float _12029 = _11973 + clamp(_11995, 0.0f, 1.0f);
                precise float _12030 = _12006 * _12026;
                bool _12032 = _12026 == 0.0f;
                precise float _12035 = _11993 * _12026;
                precise float _12039 = (-0.0f) - ((_1785 || (_11982 == 0.0f)) ? 0.0f : _12019);
                precise float _12041 = (-0.0f) - ((_12008 || _1650) ? 0.0f : _12007);
                precise float _12043 = (-0.0f) - ((_12008 || _9543) ? 0.0f : _12023);
                _14028 = _10842;
                _14029 = _10843;
                _14030 = asuint(mad(mad(((_11993 == 0.0f) || _12032) ? 0.0f : _12035, _12011, _12043), _11953, _11960));
                _14031 = asuint(mad(mad(_12028, _1629, mad(_12039, _12026, _12027)), _11953, _12029));
                _14032 = asuint(mad(mad(((_12006 == 0.0f) || _12032) ? 0.0f : _12030, _12011, _12041), _11953, _11962));
                _14033 = _10844;
            }
            else
            {
                _14028 = _10842;
                _14029 = _10843;
                _14030 = _11946;
                _14031 = _11947;
                _14032 = _11948;
                _14033 = _10844;
            }
            _12052 = _14028;
            _12053 = _14029;
            _12054 = _14030;
            _12055 = _14031;
            _12056 = _14032;
            _12057 = _14033;
        }
        else
        {
            _12052 = _9540;
            _12053 = _9571;
            _12054 = _9569;
            _12055 = _9575;
            _12056 = _9573;
            _12057 = _9567;
        }
        precise float _12058 = _5119 * _2755;
        float _12062 = _12058;
        precise float _12063 = 2.099999904632568359375f * _1067;
        float _12067 = clamp(_12063, 0.0f, 1.0f);
        precise float _12068 = _12062 * _12067;
        float _12072 = _12068;
        uint _12218;
        uint _12220;
        uint _12221;
        uint _12222;
        uint _12223;
        uint _12224;
        if (0u == _2125)
        {
            uint _14022;
            uint _14023;
            uint _14024;
            uint _14025;
            uint _14026;
            uint _14027;
            if ((0.0f < _12072) || (0.0f > _12072))
            {
                float _12076 = asfloat(_2122);
                precise float _12077 = _1564 * _12076;
                float _12081 = asfloat(_12053);
                precise float _12082 = _12081 - _1573;
                float _12083 = asfloat(_12054);
                precise float _12084 = _12083 - _1573;
                float _12085 = asfloat(_12052);
                precise float _12086 = _12085 - _1569;
                float _12087 = asfloat(_12056);
                precise float _12088 = _12087 - _1569;
                float _12089 = asfloat(_2123);
                float _12090 = mad(_1463, _12089, (_9543 || (_12076 == 0.0f)) ? 0.0f : _12077);
                precise float _12091 = _12082 * _1564;
                precise float _12095 = _12084 * _1564;
                float _12099 = asfloat(_12057);
                precise float _12100 = _12099 - _1578;
                float _12101 = asfloat(_12055);
                precise float _12102 = _12101 - _1578;
                precise float _12103 = (-0.0f) - _12090;
                float _12104 = mad(_12103, _1564, _12076);
                float _12107 = mad(_12103, _1463, _12089);
                precise float _12108 = _12104 * _12104;
                float _12111 = mad(_12100, _1622, mad(_12086, _1463, ((_12082 == 0.0f) || _9543) ? 0.0f : _12091));
                float _12112 = mad(_12102, _1622, mad(_12088, _1463, ((_12084 == 0.0f) || _9543) ? 0.0f : _12095));
                precise float _12113 = _1622 * _12090;
                float _12117 = ((_1622 == 0.0f) || (_12090 == 0.0f)) ? 0.0f : _12113;
                precise float _12120 = _12107 * _1616;
                float _12123 = ((_12107 == 0.0f) || _1785) ? 0.0f : _12120;
                precise float _12124 = (-0.0f) - _12111;
                float _12125 = mad(_1622, _12124, _12099);
                precise float _12127 = 1.33333337306976318359375f * _12072;
                precise float _12132 = (-0.0f) - _12117;
                precise float _12133 = _1616 * _12132;
                float _12136 = (_1785 || (_12132 == 0.0f)) ? 0.0f : _12133;
                precise float _12137 = _12104 * _1616;
                float _12140 = ((_12104 == 0.0f) || _1785) ? 0.0f : _12137;
                precise float _12141 = (-0.0f) - _12112;
                float _12142 = mad(_1622, _12141, _12101);
                float _12144 = asfloat((0u != _2126) ? 0u : asuint(mad(_1629, -0.00999999977648258209228515625f, 0.02999999932944774627685546875f)));
                precise float _12145 = _12144 - _12099;
                precise float _12146 = _12144 - _12101;
                float _12147 = rsqrt(mad(_12117, _12117, mad(_12107, _12107, _12108)));
                uint _12149 = _1579 | asuint(_12125);
                float _12153 = ((_12149 & 2147483647u) == 0u) ? asfloat(_12149) : min(_1578, _12125);
                uint _12155 = _1579 | asuint(_12142);
                float _12159 = ((_12155 & 2147483647u) == 0u) ? asfloat(_12155) : min(_1578, _12142);
                precise float _12160 = _12111 * _1463;
                bool _12161 = _12111 == 0.0f;
                precise float _12164 = _12112 * _1463;
                bool _12165 = _12112 == 0.0f;
                float _12168 = mad(clamp(_12127, 0.0f, 1.0f), -0.5f, 1.0f);
                precise float _12169 = _12145 + _12153;
                precise float _12170 = _12146 + _12159;
                precise float _12171 = _12111 * _1564;
                precise float _12174 = _12112 * _1564;
                precise float _12177 = _12123 * _12147;
                bool _12179 = _12147 == 0.0f;
                float _12181 = ((_12123 == 0.0f) || _12179) ? 0.0f : _12177;
                precise float _12182 = _12125 - _12153;
                precise float _12184 = _12140 * _12147;
                float _12187 = ((_12140 == 0.0f) || _12179) ? 0.0f : _12184;
                precise float _12189 = _12142 - _12159;
                precise float _12190 = (-0.0f) - ((_12161 || _1650) ? 0.0f : _12160);
                precise float _12193 = (-0.0f) - ((_12161 || _9543) ? 0.0f : _12171);
                precise float _12195 = (-0.0f) - ((_12165 || _1650) ? 0.0f : _12164);
                precise float _12197 = (-0.0f) - ((_12165 || _9543) ? 0.0f : _12174);
                _14022 = asuint(mad(mad(_12182, _1629, mad(_12136, _12147, _12169)), _12072, _12099));
                _14023 = asuint(mad(mad(_12181, _12168, _12190), _12072, _12085));
                _14024 = asuint(mad(mad(_12187, _12168, _12193), _12072, _12081));
                _14025 = asuint(mad(mad(_12187, _12168, _12197), _12072, _12083));
                _14026 = asuint(mad(mad(_12189, _1629, mad(_12136, _12147, _12170)), _12072, _12101));
                _14027 = asuint(mad(mad(_12181, _12168, _12195), _12072, _12087));
            }
            else
            {
                _14022 = _12057;
                _14023 = _12052;
                _14024 = _12053;
                _14025 = _12054;
                _14026 = _12055;
                _14027 = _12056;
            }
            _12218 = _14022;
            _12220 = _14023;
            _12221 = _14024;
            _12222 = _14025;
            _12223 = _14026;
            _12224 = _14027;
        }
        else
        {
            _12218 = 3315353600u;
            _12220 = _12052;
            _12221 = _12053;
            _12222 = _12054;
            _12223 = _12055;
            _12224 = _12056;
        }
        precise float _12225 = _9600 * _9600;
        uint _12232 = asuint(mad(mad(_1557, _1557, -1.0f), _1059, 1.0f));
        uint _12234 = asuint(mad(mad(_1563, _1563, -1.0f), _1059, 1.0f));
        uint _12236 = asuint(mad(mad(_1591, _1591, -1.0f), _1059, 1.0f));
        float _12238 = rsqrt(mad(_9604, _9604, mad(_9596, _9596, _12225)));
        const uint4 w23 = heap_ByteAddressBuffer(_1848).Load4(in_view(204u, _1858));
        float _12246 = asfloat(w23.x);
        float _12262 = asfloat(w23.w);
        precise float _12265 = _12238 * _9600;
        bool _12266 = _12238 == 0.0f;
        uint _12270 = asuint((_12266 || (_9600 == 0.0f)) ? 0.0f : _12265);
        precise float _12271 = asfloat(w23.y) - _12246;
        precise float _12272 = sqrt(_5141) - _12246;
        precise float _12273 = _2649 * _12262;
        float _12277 = _12273;
        precise float _12278 = 1.0f / _12271;
        precise float _12279 = _12272 * _12278;
        float _12284 = clamp(((_12272 == 0.0f) || (_12278 == 0.0f)) ? 0.0f : _12279, 0.0f, 1.0f);
        precise float _12286 = _12238 * _9596;
        uint _12290 = asuint((_12266 || (_9596 == 0.0f)) ? 0.0f : _12286);
        precise float _12291 = _12238 * _9604;
        uint _12295 = asuint((_12266 || (_9604 == 0.0f)) ? 0.0f : _12291);
        precise float _12296 = _12277 * _12284;
        uint _12370;
        uint _12371;
        if ((_2655 & 8u) == 0u)
        {
            _12370 = asuint(_12284);
            _12371 = 1065353216u;
        }
        else
        {
            precise float _12301 = _9446 * _9446;
            float _12304 = rsqrt(mad(_9448, _9448, mad(_9444, _9444, _12301)));
            precise float _12313 = _12304 * _9444;
            bool _12314 = _12304 == 0.0f;
            precise float _12318 = 90.0f - asfloat(w23.z);
            precise float _12320 = 0.002777777612209320068359375f * _12318;
            precise float _12325 = (-0.0f) - trunc(_12320);
            float _12326 = mad(0.002777777612209320068359375f, _12318, _12325);
            precise float _12327 = _12304 * _9446;
            float _12330 = (_12314 || (_9446 == 0.0f)) ? 0.0f : _12327;
            precise float _12331 = _12304 * _9448;
            precise float _12336 = _12326 - round(_12326);
            float _12338 = (_12326 == 0.0f) ? _12326 : _12336;
            precise float _12339 = _12338 * 6.283185482025146484375f;
            precise float _12344 = _12330 * _9451;
            float _12349 = abs((abs(_12338) == 0.25f) ? 0.0f : cos(_12339));
            uint _12351 = asuint(_12349);
            precise float _12360 = 1.0f / ((((981668463u | _12351) & 2147483647u) == 0u) ? asfloat(981668463u & _12351) : max(0.001000000047497451305389404296875f, _12349));
            float _12362 = abs(mad((_12314 || (_9448 == 0.0f)) ? 0.0f : _12331, _9459, mad((_12314 || (_9444 == 0.0f)) ? 0.0f : _12313, _9453, ((_12330 == 0.0f) || _9535) ? 0.0f : _12344)));
            precise float _12363 = _12362 * _12360;
            _12370 = asuint(_12360);
            _12371 = asuint(clamp(((_12362 == 0.0f) || (_12360 == 0.0f)) ? 0.0f : _12363, 0.0f, 1.0f));
        }
        precise float _12372 = ((_2697 || (_2692 == 0.0f)) ? 0.0f : _2696) + _1564;
        precise float _12373 = ((_2697 || (_2694 == 0.0f)) ? 0.0f : _2720) + _1463;
        uint _12377 = _12232 & 2147483647u;
        uint _12378 = _12377 - 939524096u;
        uint _12386 = ((_12378 + 4095u) + ((_12378 >> 13u) & 1u)) >> 13u;
        uint _12392 = _12377 >> 23u;
        uint _12393 = 126u - _12392;
        uint _12396 = (_12393 > 31u) ? 31u : _12393;
        uint _12402 = (_12392 == 0u) ? 0u : ((_12377 & 8388607u) | 8388608u);
        uint _12403 = _12402 >> _12396;
        uint _12404 = _12396 - 1u;
        uint _12433 = _979 & 2147483647u;
        uint _12434 = _12433 - 939524096u;
        uint _12439 = ((_12434 + 4095u) + ((_12434 >> 13u) & 1u)) >> 13u;
        uint _12444 = _12433 >> 23u;
        uint _12445 = 126u - _12444;
        uint _12447 = (_12445 > 31u) ? 31u : _12445;
        uint _12451 = (_12444 == 0u) ? 0u : ((_12433 & 8388607u) | 8388608u);
        uint _12452 = _12451 >> _12447;
        uint _12453 = _12447 - 1u;
        uint _12477 = _12234 & 2147483647u;
        uint _12478 = _12477 - 939524096u;
        uint _12483 = ((_12478 + 4095u) + ((_12478 >> 13u) & 1u)) >> 13u;
        uint _12488 = _12477 >> 23u;
        uint _12489 = 126u - _12488;
        uint _12491 = (_12489 > 31u) ? 31u : _12489;
        uint _12495 = (_12488 == 0u) ? 0u : ((_12477 & 8388607u) | 8388608u);
        uint _12496 = _12495 >> _12491;
        uint _12497 = _12491 - 1u;
        uint _12522 = _12236 & 2147483647u;
        uint _12523 = _12522 - 939524096u;
        uint _12528 = ((_12523 + 4095u) + ((_12523 >> 13u) & 1u)) >> 13u;
        uint _12533 = _12522 >> 23u;
        uint _12534 = 126u - _12533;
        uint _12536 = (_12534 > 31u) ? 31u : _12534;
        uint _12540 = (_12533 == 0u) ? 0u : ((_12522 & 8388607u) | 8388608u);
        uint _12541 = _12540 >> _12536;
        uint _12542 = _12536 - 1u;
        uint _12567 = _1422 & 2147483647u;
        uint _12568 = _12567 - 939524096u;
        uint _12573 = ((_12568 + 4095u) + ((_12568 >> 13u) & 1u)) >> 13u;
        uint _12578 = _12567 >> 23u;
        uint _12579 = 126u - _12578;
        uint _12581 = (_12579 > 31u) ? 31u : _12579;
        uint _12585 = (_12578 == 0u) ? 0u : ((_12567 & 8388607u) | 8388608u);
        uint _12586 = _12585 >> _12581;
        uint _12587 = _12581 - 1u;
        float _12609 = asfloat(_12220);
        float _12612 = rsqrt(mad(_12373, _12373, mad(_12372, _12372, _1603)));
        float _12617 = asfloat(_12221);
        uint _12622 = _9591 & 2147483647u;
        uint _12623 = _12622 - 939524096u;
        uint _12628 = ((_12623 + 4095u) + ((_12623 >> 13u) & 1u)) >> 13u;
        uint _12633 = _12622 >> 23u;
        uint _12634 = 126u - _12633;
        uint _12636 = (_12634 > 31u) ? 31u : _12634;
        uint _12640 = (_12633 == 0u) ? 0u : ((_12622 & 8388607u) | 8388608u);
        uint _12641 = _12640 >> _12636;
        uint _12642 = _12636 - 1u;
        uint _12667 = _9581 & 2147483647u;
        uint _12668 = _12667 - 939524096u;
        uint _12673 = ((_12668 + 4095u) + ((_12668 >> 13u) & 1u)) >> 13u;
        uint _12678 = _12667 >> 23u;
        uint _12679 = 126u - _12678;
        uint _12681 = (_12679 > 31u) ? 31u : _12679;
        uint _12685 = (_12678 == 0u) ? 0u : ((_12667 & 8388607u) | 8388608u);
        uint _12686 = _12685 >> _12681;
        uint _12687 = _12681 - 1u;
        precise float _12763 = _12612 * _12373;
        bool _12764 = _12612 == 0.0f;
        float _12767 = (_12764 || (_12373 == 0.0f)) ? 0.0f : _12763;
        precise float _12768 = _12612 * _12372;
        float _12771 = (_12764 || (_12372 == 0.0f)) ? 0.0f : _12768;
        precise float _12772 = _12612 * _1622;
        float _12775 = (_12764 || (_1622 == 0.0f)) ? 0.0f : _12772;
        uint _12779 = min((_2269 + 352u), 2147483584u) >> 2u;
        float4 _12792 = asfloat(heap_ByteAddressBuffer(_2270).Load4(_12779 * 4 + 0));
        float _12793 = _12792.x;
        float _12794 = _12792.y;
        float _12795 = _12792.z;
        float _12796 = _12792.w;
        uint _12800 = min((_2269 + 368u), 2147483584u) >> 2u;
        float4 _12813 = asfloat(heap_ByteAddressBuffer(_2270).Load4(_12800 * 4 + 0));
        uint _12821 = min((_2269 + 384u), 2147483584u) >> 2u;
        float4 _12834 = asfloat(heap_ByteAddressBuffer(_2270).Load4(_12821 * 4 + 0));
        uint _12841 = min((_2269 + 400u), 2147483584u) >> 2u;
        float4 _12854 = asfloat(heap_ByteAddressBuffer(_2270).Load4(_12841 * 4 + 0));
        precise float _12909 = abs(_12771) + abs(_12767);
        float _12913 = asfloat(_12218);
        float _12914 = mad(_2210, _12913, mad(_2186, _12617, mad(_2162, _12609, _2236)));
        float _12915 = mad(_2219, _12913, mad(_2194, _12617, mad(_2170, _12609, _2245)));
        float _12916 = mad(_2228, _12913, mad(_2202, _12617, mad(_2178, _12609, _2254)));
        precise float _12918 = _12909 + abs(_12775);
        uint _12922 = min((_2269 + 416u), 2147483584u) >> 2u;
        float4 _12932 = asfloat(uint4(heap_ByteAddressBuffer(_2270).Load<uint>(_12922 * 4 + 0), heap_ByteAddressBuffer(_2270).Load<uint>((_12922 + 1u) * 4 + 0), _4217, heap_ByteAddressBuffer(_2270).Load<uint>((_12922 + 3u) * 4 + 0)));
        float _12933 = _12932.x;
        float _12934 = _12932.y;
        float _12935 = _12932.w;
        uint _12938 = min((_2269 + 432u), 2147483584u) >> 2u;
        float4 _12948 = asfloat(uint4(heap_ByteAddressBuffer(_2270).Load<uint>(_12938 * 4 + 0), heap_ByteAddressBuffer(_2270).Load<uint>((_12938 + 1u) * 4 + 0), _4217, heap_ByteAddressBuffer(_2270).Load<uint>((_12938 + 3u) * 4 + 0)));
        uint _12955 = min((_2269 + 448u), 2147483584u) >> 2u;
        float4 _12965 = asfloat(uint4(heap_ByteAddressBuffer(_2270).Load<uint>(_12955 * 4 + 0), heap_ByteAddressBuffer(_2270).Load<uint>((_12955 + 1u) * 4 + 0), _4217, heap_ByteAddressBuffer(_2270).Load<uint>((_12955 + 3u) * 4 + 0)));
        uint _12972 = min((_2269 + 464u), 2147483584u) >> 2u;
        float4 _12982 = asfloat(uint4(heap_ByteAddressBuffer(_2270).Load<uint>(_12972 * 4 + 0), heap_ByteAddressBuffer(_2270).Load<uint>((_12972 + 1u) * 4 + 0), _4217, heap_ByteAddressBuffer(_2270).Load<uint>((_12972 + 3u) * 4 + 0)));
        uint _12994 = asuint(asfloat(w1.w));
        bool _12996 = (_12994 >> 31u) != 0u;
        uint _12999 = min((_12996 ? 606783u : _12994), 999999u);
        uint _13009 = _12996 ? (_12994 << 4u) : asuint(asfloat(view_shifts.Load<uint>(min(_12994, 2097151u) << 2u)));
        const uint2 w114 = heap_ByteAddressBuffer(_12999).Load2(in_view(68u, _13009));
        float _13017 = asfloat(w114.x);
        float _13025 = asfloat(w114.y);
        uint _13028 = _12290 & 2147483647u;
        uint _13029 = _13028 - 939524096u;
        uint _13034 = ((_13029 + 4095u) + ((_13029 >> 13u) & 1u)) >> 13u;
        uint _13039 = _13028 >> 23u;
        uint _13040 = 126u - _13039;
        uint _13042 = (_13040 > 31u) ? 31u : _13040;
        uint _13046 = (_13039 == 0u) ? 0u : ((_13028 & 8388607u) | 8388608u);
        uint _13047 = _13046 >> _13042;
        uint _13048 = _13042 - 1u;
        uint _13073 = _12295 & 2147483647u;
        uint _13074 = _13073 - 939524096u;
        uint _13079 = ((_13074 + 4095u) + ((_13074 >> 13u) & 1u)) >> 13u;
        uint _13084 = _13073 >> 23u;
        uint _13085 = 126u - _13084;
        uint _13087 = (_13085 > 31u) ? 31u : _13085;
        uint _13091 = (_13084 == 0u) ? 0u : ((_13073 & 8388607u) | 8388608u);
        uint _13092 = _13091 >> _13087;
        uint _13093 = _13087 - 1u;
        precise float _13116 = 1.0f / _12918;
        uint _13120 = _9586 & 2147483647u;
        uint _13121 = _13120 - 939524096u;
        uint _13126 = ((_13121 + 4095u) + ((_13121 >> 13u) & 1u)) >> 13u;
        uint _13131 = _13120 >> 23u;
        uint _13132 = 126u - _13131;
        uint _13134 = (_13132 > 31u) ? 31u : _13132;
        uint _13138 = (_13131 == 0u) ? 0u : ((_13120 & 8388607u) | 8388608u);
        uint _13139 = _13138 >> _13134;
        uint _13140 = _13134 - 1u;
        uint _13166 = asuint(mad(_12296, asfloat(_12371), 0.0f));
        uint _13169 = _13166 & 2147483647u;
        uint _13170 = _13169 - 939524096u;
        uint _13175 = ((_13170 + 4095u) + ((_13170 >> 13u) & 1u)) >> 13u;
        uint _13180 = _13169 >> 23u;
        uint _13181 = 126u - _13180;
        uint _13183 = (_13181 > 31u) ? 31u : _13181;
        uint _13187 = (_13180 == 0u) ? 0u : ((_13169 & 8388607u) | 8388608u);
        uint _13188 = _13187 >> _13183;
        uint _13189 = _13183 - 1u;
        uint _13214 = _12270 & 2147483647u;
        uint _13215 = _13214 - 939524096u;
        uint _13220 = ((_13215 + 4095u) + ((_13215 >> 13u) & 1u)) >> 13u;
        uint _13225 = _13214 >> 23u;
        uint _13226 = 126u - _13225;
        uint _13228 = (_13226 > 31u) ? 31u : _13226;
        uint _13232 = (_13225 == 0u) ? 0u : ((_13214 & 8388607u) | 8388608u);
        uint _13233 = _13232 >> _13228;
        uint _13234 = _13228 - 1u;
        uint _13260 = _2718 & 2147483647u;
        uint _13261 = _13260 - 939524096u;
        uint _13266 = ((_13261 + 4095u) + ((_13261 >> 13u) & 1u)) >> 13u;
        uint _13271 = _13260 >> 23u;
        uint _13272 = 126u - _13271;
        uint _13274 = (_13272 > 31u) ? 31u : _13272;
        uint _13278 = (_13271 == 0u) ? 0u : ((_13260 & 8388607u) | 8388608u);
        uint _13279 = _13278 >> _13274;
        uint _13280 = _13274 - 1u;
        precise float _13304 = _12793 * _12914;
        bool _13306 = _12914 == 0.0f;
        precise float _13309 = _12794 * _12914;
        float _13313 = asfloat(_12224);
        precise float _13315 = _12771 * _13116;
        bool _13317 = _13116 == 0.0f;
        precise float _13320 = (-0.0f) - _13116;
        precise float _13321 = _12775 * _13320;
        uint _13327 = asuint(clamp(((_12775 == 0.0f) || (_13320 == 0.0f)) ? 0.0f : _13321, 0.0f, 1.0f));
        precise float _13328 = _12767 * _13116;
        float _13333 = asfloat(_12222);
        float _13339 = asfloat(_12223);
        const uint3 w28 = heap_ByteAddressBuffer(_2147).Load3(in_view(96u, _2157));
        const uint3 w29 = heap_ByteAddressBuffer(_2147).Load3(in_view(80u, _2157));
        const uint3 w30 = heap_ByteAddressBuffer(_2147).Load3(in_view(112u, _2157));
        float _13340 = mad(asfloat(w28.x), _13339, mad(asfloat(w29.x), _13333, mad(asfloat(w27.w), _13313, asfloat(w30.x))));
        uint _13341 = _13327 ^ 2147483648u;
        const uint2 w31 = heap_ByteAddressBuffer(_2147).Load2(in_view(68u, _2157));
        float _13346 = mad(asfloat(w28.y), _13339, mad(asfloat(w29.y), _13333, mad(asfloat(w31.x), _13313, asfloat(w30.y))));
        float _13350 = mad(asfloat(w28.z), _13339, mad(asfloat(w29.z), _13333, mad(asfloat(w31.y), _13313, asfloat(w30.z))));
        precise float _13351 = _12854.x + mad(_12834.x, _12916, mad(_12813.x, _12915, ((_12793 == 0.0f) || _13306) ? 0.0f : _13304));
        precise float _13353 = _12933 * _13340;
        bool _13355 = _13340 == 0.0f;
        precise float _13358 = _12795 * _12914;
        float _13363 = mad(_12767, _13116, asfloat((0.0f <= (((_12767 == 0.0f) || _13317) ? 0.0f : _13328)) ? _13327 : _13341));
        uint _13366 = asuint(mad(mad(_12771, _13116, asfloat((0.0f <= (((_12771 == 0.0f) || _13317) ? 0.0f : _13315)) ? _13327 : _13341)), 0.5f, 0.5f));
        uint _13369 = _13366 & 2147483647u;
        uint _13370 = _13369 - 939524096u;
        uint _13375 = ((_13370 + 4095u) + ((_13370 >> 13u) & 1u)) >> 13u;
        uint _13380 = _13369 >> 23u;
        uint _13381 = 126u - _13380;
        uint _13383 = (_13381 > 31u) ? 31u : _13381;
        uint _13387 = (_13380 == 0u) ? 0u : ((_13369 & 8388607u) | 8388608u);
        uint _13388 = _13387 >> _13383;
        uint _13389 = _13383 - 1u;
        precise float _13411 = _12934 * _13340;
        uint _13418 = asuint(mad(_13363, 0.5f, 0.5f));
        uint _13421 = _13418 & 2147483647u;
        uint _13422 = _13421 - 939524096u;
        uint _13427 = ((_13422 + 4095u) + ((_13422 >> 13u) & 1u)) >> 13u;
        uint _13432 = _13421 >> 23u;
        uint _13433 = 126u - _13432;
        uint _13435 = (_13433 > 31u) ? 31u : _13433;
        uint _13439 = (_13432 == 0u) ? 0u : ((_13421 & 8388607u) | 8388608u);
        uint _13440 = _13439 >> _13435;
        uint _13441 = _13435 - 1u;
        precise float _13471 = _12796 * _12914;
        precise float _13475 = _12935 * _13340;
        precise float _13481 = mad(_12965.x, _13350, mad(_12948.x, _13346, ((_12933 == 0.0f) || _13355) ? 0.0f : _13353)) + _12982.x;
        precise float _13482 = _13481 * 0.5f;
        precise float _13485 = _12982.y + mad(_12965.y, _13350, mad(_12948.y, _13346, ((_12934 == 0.0f) || _13355) ? 0.0f : _13411));
        precise float _13488 = _12854.y + mad(_12834.y, _12916, mad(_12813.y, _12915, ((_12794 == 0.0f) || _13306) ? 0.0f : _13309));
        precise float _13492 = (-0.5f) * _13485;
        float _13494 = _13492;
        precise float _13495 = _12854.z + mad(_12834.z, _12916, mad(_12813.z, _12915, ((_12795 == 0.0f) || _13306) ? 0.0f : _13358));
        precise float _13497 = _12854.w + mad(_12834.w, _12916, mad(_12813.w, _12915, ((_12796 == 0.0f) || _13306) ? 0.0f : _13471));
        precise float _13499 = _12982.w + mad(_12965.w, _13350, mad(_12948.w, _13346, ((_12935 == 0.0f) || _13355) ? 0.0f : _13475));
        precise float _13501 = _13025 * _13494;
        precise float _13507 = _13017 * _13482;
        _13514 = asuint(((_13017 == 0.0f) || (_13482 == 0.0f)) ? 0.0f : _13507);
        _13515 = asuint(((_13025 == 0.0f) || (_13494 == 0.0f)) ? 0.0f : _13501);
        _13516 = _1119;
        _13517 = _1120;
        _13518 = _12270;
        _13519 = (((((_12477 > 2139095040u) ? (((_12477 >> 13u) & 1023u) | 32256u) : ((_12477 < 947912704u) ? (_12496 + (((_12495 >> _12497) & 1u) & (uint((_12495 & ((1u << _12497) - 1u)) != 0u) | (_12496 & 1u)))) : ((_12477 == 2139095040u) ? 31744u : ((_12483 >= 31744u) ? 31744u : _12483)))) | ((_12234 >> 16u) & 32768u)) & 65535u) << 16u) | ((((asuint(_1564) & 4294901760u) | ((((_12377 > 2139095040u) ? (((_12377 >> 13u) & 1023u) | 32256u) : ((_12377 < 947912704u) ? (_12403 + (((_12402 >> _12404) & 1u) & (uint((_12402 & ((1u << _12404) - 1u)) != 0u) | (_12403 & 1u)))) : ((_12377 == 2139095040u) ? 31744u : ((_12386 >= 31744u) ? 31744u : _12386)))) | ((_12232 >> 16u) & 32768u)) & 65535u)) << 16u) >> 16u);
        _13520 = (((((_12567 > 2139095040u) ? (((_12567 >> 13u) & 1023u) | 32256u) : ((_12567 < 947912704u) ? (_12586 + (((_12585 >> _12587) & 1u) & (uint((_12585 & ((1u << _12587) - 1u)) != 0u) | (_12586 & 1u)))) : ((_12567 == 2139095040u) ? 31744u : ((_12573 >= 31744u) ? 31744u : _12573)))) | ((_1422 >> 16u) & 32768u)) & 65535u) << 16u) | ((((_12370 & 4294901760u) | ((((_12522 > 2139095040u) ? (((_12522 >> 13u) & 1023u) | 32256u) : ((_12522 < 947912704u) ? (_12541 + (((_12540 >> _12542) & 1u) & (uint((_12540 & ((1u << _12542) - 1u)) != 0u) | (_12541 & 1u)))) : ((_12522 == 2139095040u) ? 31744u : ((_12528 >= 31744u) ? 31744u : _12528)))) | ((_12236 >> 16u) & 32768u)) & 65535u)) << 16u) >> 16u);
        _13521 = (((asuint(_13116) & 4294901760u) | (((_13369 > 2139095040u) ? (((_13369 >> 13u) & 1023u) | 32256u) : ((_13369 < 947912704u) ? (_13388 + (((_13387 >> _13389) & 1u) & (uint((_13387 & ((1u << _13389) - 1u)) != 0u) | (_13388 & 1u)))) : ((_13369 == 2139095040u) ? 31744u : ((_13375 >= 31744u) ? 31744u : _13375)))) | ((_13366 >> 16u) & 32768u))) << 16u) | ((((asuint(_13363) & 4294901760u) | (((_13421 > 2139095040u) ? (((_13421 >> 13u) & 1023u) | 32256u) : ((_13421 < 947912704u) ? (_13440 + (((_13439 >> _13441) & 1u) & (uint((_13439 & ((1u << _13441) - 1u)) != 0u) | (_13440 & 1u)))) : ((_13421 == 2139095040u) ? 31744u : ((_13427 >= 31744u) ? 31744u : _13427)))) | ((_13418 >> 16u) & 32768u))) << 16u) >> 16u);
        _13522 = ((((_12433 > 2139095040u) ? (((_12433 >> 13u) & 1023u) | 32256u) : ((_12433 < 947912704u) ? (_12452 + (((_12451 >> _12453) & 1u) & (uint((_12451 & ((1u << _12453) - 1u)) != 0u) | (_12452 & 1u)))) : ((_12433 == 2139095040u) ? 31744u : ((_12439 >= 31744u) ? 31744u : _12439)))) | ((_979 >> 16u) & 32768u)) & 65535u) << 16u;
        _13523 = (((_12234 & 4294901760u) | ((((_12667 > 2139095040u) ? (((_12667 >> 13u) & 1023u) | 32256u) : ((_12667 < 947912704u) ? (_12686 + (((_12685 >> _12687) & 1u) & (uint((_12685 & ((1u << _12687) - 1u)) != 0u) | (_12686 & 1u)))) : ((_12667 == 2139095040u) ? 31744u : ((_12673 >= 31744u) ? 31744u : _12673)))) | ((_9581 >> 16u) & 32768u)) & 65535u)) & 65535u) | (((((_13120 > 2139095040u) ? (((_13120 >> 13u) & 1023u) | 32256u) : ((_13120 < 947912704u) ? (_13139 + (((_13138 >> _13140) & 1u) & (uint((_13138 & ((1u << _13140) - 1u)) != 0u) | (_13139 & 1u)))) : ((_13120 == 2139095040u) ? 31744u : ((_13126 >= 31744u) ? 31744u : _13126)))) | ((_9586 >> 16u) & 32768u)) & 65535u) << 16u);
        _13524 = (((_12236 & 4294901760u) | ((((_12622 > 2139095040u) ? (((_12622 >> 13u) & 1023u) | 32256u) : ((_12622 < 947912704u) ? (_12641 + (((_12640 >> _12642) & 1u) & (uint((_12640 & ((1u << _12642) - 1u)) != 0u) | (_12641 & 1u)))) : ((_12622 == 2139095040u) ? 31744u : ((_12628 >= 31744u) ? 31744u : _12628)))) | ((_9591 >> 16u) & 32768u)) & 65535u)) & 65535u) | ((((_13169 > 2139095040u) ? (((_13169 >> 13u) & 1023u) | 32256u) : ((_13169 < 947912704u) ? (_13188 + (((_13187 >> _13189) & 1u) & (uint((_13187 & ((1u << _13189) - 1u)) != 0u) | (_13188 & 1u)))) : ((_13169 == 2139095040u) ? 31744u : ((_13175 >= 31744u) ? 31744u : _13175)))) | ((_13166 >> 16u) & 32768u)) << 16u);
        _13525 = (((_12290 & 4294901760u) | ((((_13028 > 2139095040u) ? (((_13028 >> 13u) & 1023u) | 32256u) : ((_13028 < 947912704u) ? (_13047 + (((_13046 >> _13048) & 1u) & (uint((_13046 & ((1u << _13048) - 1u)) != 0u) | (_13047 & 1u)))) : ((_13028 == 2139095040u) ? 31744u : ((_13034 >= 31744u) ? 31744u : _13034)))) | ((_12290 >> 16u) & 32768u)) & 65535u)) & 65535u) | (((((_13214 > 2139095040u) ? (((_13214 >> 13u) & 1023u) | 32256u) : ((_13214 < 947912704u) ? (_13233 + (((_13232 >> _13234) & 1u) & (uint((_13232 & ((1u << _13234) - 1u)) != 0u) | (_13233 & 1u)))) : ((_13214 == 2139095040u) ? 31744u : ((_13220 >= 31744u) ? 31744u : _13220)))) | ((_12270 >> 16u) & 32768u)) & 65535u) << 16u);
        _13526 = (((_12295 & 4294901760u) | ((((_13073 > 2139095040u) ? (((_13073 >> 13u) & 1023u) | 32256u) : ((_13073 < 947912704u) ? (_13092 + (((_13091 >> _13093) & 1u) & (uint((_13091 & ((1u << _13093) - 1u)) != 0u) | (_13092 & 1u)))) : ((_13073 == 2139095040u) ? 31744u : ((_13079 >= 31744u) ? 31744u : _13079)))) | ((_12295 >> 16u) & 32768u)) & 65535u)) & 65535u) | (((((_13260 > 2139095040u) ? (((_13260 >> 13u) & 1023u) | 32256u) : ((_13260 < 947912704u) ? (_13279 + (((_13278 >> _13280) & 1u) & (uint((_13278 & ((1u << _13280) - 1u)) != 0u) | (_13279 & 1u)))) : ((_13260 == 2139095040u) ? 31744u : ((_13266 >= 31744u) ? 31744u : _13266)))) | ((_2718 >> 16u) & 32768u)) & 65535u) << 16u);
        _13527 = asuint(_13351);
        _13528 = asuint(_13488);
        _13529 = asuint(_13495);
        _13530 = asuint(_13497);
        _13531 = ((-5000.0f) > _12913) ? 3212836864u : 0u;
        _13532 = _12220;
        _13533 = _12221;
        _13534 = _12218;
        _13535 = asuint(_13499);
    }
    else
    {
        _13514 = _387;
        _13515 = _516;
        _13516 = _539;
        _13517 = _511;
        _13518 = _522;
        _13519 = 0u;
        _13520 = 0u;
        _13521 = 0u;
        _13522 = 0u;
        _13523 = 0u;
        _13524 = 0u;
        _13525 = 0u;
        _13526 = 0u;
        _13527 = 0u;
        _13528 = 0u;
        _13529 = 0u;
        _13530 = 0u;
        _13531 = 0u;
        _13532 = 0u;
        _13533 = 0u;
        _13534 = 0u;
        _13535 = 0u;
    }
    uint _13567;
    if (_157 < _537)
    {
        uint _13539 = ((_538 + (((_494 << 1u) & 65536u) | (_496 >> 16u))) << 2u) + _501;
        uint _13540 = _13539 + _199;
        uint _13548 = asuint(asfloat(heap_ByteAddressBuffer(_181).Load<uint>((min(max(_13539, _13540), 2147483584u) >> 2u) * 4 + 0)));
        uint _13551 = 7u & 31u;
        uint _13556 = 14u & 31u;
        _13567 = (((127u & _13548) + _536) | ((spvBitfieldUExtract(_13548, _13551, min((7u & 31u), (32u - _13551))) + _536) << 10u)) | ((spvBitfieldUExtract(_13548, _13556, min((7u & 31u), (32u - _13556))) + _536) << 20u);
    }
    else
    {
        _13567 = _13518;
    }
    uint _13576 = WaveReadLaneFirst(uint((128u < _543) || ((128u < _542) || ((_543 == 0u) || (_542 == 0u)))));
    bool _13578 = (1u & _13576) == 1u;
    bool _13598 = _543 > _157;
    if (!(_13598 ? _13578 : true))
    {
        uint _13601 = 10u & 31u;
        uint _13606 = 20u & 31u;
        bool _13615 = _13598 && (!_13578);
        uint _13619 = ((_542 <= (1023u & _13567)) ? _13615 : ((_542 <= spvBitfieldUExtract(_13567, _13606, min((10u & 31u), (32u - _13606)))) ? _13615 : ((_542 <= spvBitfieldUExtract(_13567, _13601, min((10u & 31u), (32u - _13601)))) && _13615))) ? 2147483648u : _13567;
        uint _13621 = _13619 & 1023u;
        uint _13625 = (_13619 >> 10u) & 1023u;
        uint _13629 = (_13619 >> 20u) & 1023u;
        bool _13631 = (((int(_13619) < int(0u)) || (_13621 >= 128u)) || (_13625 >= 128u)) || (_13629 >= 128u);
        gl_PrimitiveTriangleIndicesEXT[gl_LocalInvocationIndex] = uint3(_13631 ? 0u : _13621, _13631 ? 0u : _13625, _13631 ? 0u : _13629);
    }
    if (!((_542 > _157) ? _13578 : true))
    {
        float _13639 = asfloat(_13531);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_ClipDistance[0u] = _13639;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_ClipDistance[0u] = _13639;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.x = asfloat(_13527);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.y = asfloat(_13528);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.z = asfloat(_13529);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].gl_Position.w = asfloat(_13530);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.x = asfloat(_13514);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_4.y = asfloat(_13515);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_5.x = asfloat(_13516);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_5.y = asfloat(_13517);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.x = asfloat(_13532);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.y = asfloat(_13533);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_6.z = asfloat(_13534);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_7 = asfloat(_13535);
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.x = _13519;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.y = _13520;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.z = _13521;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD.w = _13522;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.x = spvUnpackHalf2x16(_13523).x;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.y = spvUnpackHalf2x16(_13523 >> 16u).x;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.z = spvUnpackHalf2x16(_13524).x;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_1.w = spvUnpackHalf2x16(_13524 >> 16u).x;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.x = spvUnpackHalf2x16(_13525).x;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.y = spvUnpackHalf2x16(_13525 >> 16u).x;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.z = spvUnpackHalf2x16(_13526).x;
        gl_MeshVerticesEXT[gl_LocalInvocationIndex].TEXCOORD_2.w = spvUnpackHalf2x16(_13526 >> 16u).x;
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
