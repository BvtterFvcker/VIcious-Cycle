// build: -HV 2018
// 559d9f0184e15fe3, compute: CS_TraceShadowRays_Checkerboard, one shadow ray per pixel of each
// checkerboard pair of an 8 x 8 tile, toward a jittered point of the tile's light.
//
// The layer's translation of the console program (its DXIL decompiled), with its
// bindings restored as the translation makes them (README "Bindings": heap views through
// ResourceDescriptorHeap typed as the translation's handles, at the slots the translation reads
// from the table lists, t252 space1; user data b0 space0 12 dwords, [WaveSize(32)]
// [numthreads(32, 1, 1)]) and two changes, both marked where they are:
// - the walk of the console's ray-tracing structure (console 0x14A8-0x20B8) and the root load
//   before it (header +48, 0x143C) are a host ray query of structure view 0, t248 space1
//   (559d9f0184e15fe3.compute.views); the title memory by address (t254, u253) that only they
//   read is not bound;
// - the end, from the tile's sums on: the tile's entry and its 64 depths have group memory of their own.
//   With the tile's values stored as whole bytes the console stores the filled pixel and then the traced
//   one to the same place, so the filled one is lost and its place keeps what another tile left there;
//   here each has its own place, as in the state with two pixels a byte.
// The rest is the translation as it came: every name is a number of the decompile.

#include "upper_product.hlsli"

struct BindlessCBV_1_1_1
{
};

ByteAddressBuffer _47 : register(t252, space1);
// The host top level of structure view 0 (559d9f0184e15fe3.compute.views: table slot 1 +0x60).
RaytracingAccelerationStructure scene : register(t248, space1);

Buffer<float4> heap_buf(uint i) { Buffer<float4> r = ResourceDescriptorHeap[i]; return r; }
// A table's constant view, by its dword of the table's list (t252): with the top bit set its constants lie in
// the heap view (the raw view of the title's graphics heap as the card reads it in place, at the view heap
// slot after the null slot that ends the title's slots) at the offset in its low 28 bits times 16; otherwise
// the dword is the slot of a raw view that begins at them. Row `row` of them (16 bytes).
static const uint HEAP_VIEW_SLOT = 606783u;
float4 table_cbv(uint e, uint row)
{
    bool placed = (e >> 31u) != 0u;
    ByteAddressBuffer b = ResourceDescriptorHeap[min(placed ? HEAP_VIEW_SLOT : e, 999999u)];
    return asfloat(b.Load4((placed ? (e << 4u) : 0u) + (row << 4u)));
}
RWBuffer<float4> heap_rwbuf(uint i) { RWBuffer<float4> r = ResourceDescriptorHeap[i]; return r; }
RWTexture2D<float4> heap_rwtex2d(uint i) { RWTexture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
// The bytes (0, 4, 8 or 12) by which the raw view at each host view heap slot begins before the
// console's view (vicious_shader::emit::SLOT_SHIFTS, t253 space1): added to every byte offset through a
// view from the heap, except where the sum passes 2^32, as the translation does.
ByteAddressBuffer view_shifts : register(t253, space1);
uint shifted(uint slot, uint off) { uint s = view_shifts.Load<uint>(min(slot, 2097151u) * 4); uint b = off + s; return b < s ? off : b; }
ByteAddressBuffer heap_srv_raw(uint i) { ByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_tex2d(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
RWByteAddressBuffer heap_uav_raw(uint i) { RWByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }

cbuffer _58_60 : register(b0, space0)
{
    float4 _60_m0[3] : packoffset(c0);
};

SamplerState _63 : register(s0, space0);

static uint3 gl_WorkGroupID;
static uint gl_LocalInvocationIndex;
struct SPIRV_Cross_Input
{
    uint3 gl_WorkGroupID : SV_GroupID;
    uint gl_LocalInvocationIndex : SV_GroupIndex;
};

groupshared uint g_entry;     // the tile's entry, from its first lane to all
groupshared uint g_depth[64]; // half floats: the view depth of each traced pixel (x, y) at y + 8 x, above zero
                              // where the light reaches it; 0 for the pixels not traced

// The depth at a traced neighbour. Past the tile's left and upper edge there is none: 0, which no pixel is near to.
float tile_depth(int x, int y)
{
    return (x < 0 || y < 0) ? 0.0f : f16tof32(g_depth[y + 8 * x]);
}


float2 spvUnpackHalf2x16(uint value)
{
    return f16tof32(uint2(value & 0xffff, value >> 16));
}

void comp_main()
{
    uint4 _80 = asuint(_60_m0[1u]);
    uint _85 = WaveReadLaneFirst(gl_LocalInvocationIndex);
    uint _90 = (_85 & 4294967264u) + WaveGetLaneIndex();
    uint _91 = _90 % 4u;
    uint _94 = (_90 / 4u) % 8u;
    uint _96 = _80.y;
    uint _104 = min((((_96 + 128u) >> 5u) << 2u), 2147483584u);
    uint _117 = min(asuint(asfloat(_47.Load<uint>(((_96 + 224u) >> 5u) << 2u))), 999999u);
    uint _120 = _80.x;
    uint _128 = min(((_120 >> 5u) << 2u), 2147483584u);
    uint _133 = min((((_120 + 864u) >> 5u) << 2u), 2147483584u);
    uint _138 = min((((_120 + 3520u) >> 5u) << 2u), 2147483584u);
    uint _174 = min(((gl_WorkGroupID.x + _80.w) * 8u), 2147483584u) >> 2u;
    uint _176 = heap_uav_raw(_117).Load<uint>(shifted(_117, _174 * 4 + 0));
    uint _179 = heap_uav_raw(_117).Load<uint>(shifted(_117, (_174 + 1u) * 4 + 0));
    float2 _183 = asfloat(uint2(_176, _179));
    uint _185 = asuint(_183.x);
    uint _187 = asuint(_183.y);
    bool _189 = (_94 << 2u) == (-_91);
    uint _190 = WaveReadLaneFirst(_187);
    uint _191 = WaveReadLaneFirst(_185);
    uint _215 = min(asuint(asfloat(_47.Load<uint>(((_120 + 768u) >> 5u) << 2u))), 999999u);
    uint _224 = asuint(asfloat(heap_srv_raw(_215).Load<uint>(shifted(_215, (min(1520u, 2147483584u) >> 2u) * 4 + 0))));
    uint _225 = _190 & 2047u;
    uint _229 = (_190 >> 11u) & 2047u;
    uint _230 = _225 << 3u;
    uint _232 = (_229 << 3u) + _94;
    uint _233 = ((_190 >> 22u) & 511u) << 9u;
    float _235 = float(_232);
    precise float _236 = 0.5f + _235;
    uint _239 = 1u & (_224 ^ _94);
    uint _241 = (_91 << 1u) | _239;
    uint _242 = _230 + _241;
    float4 _252 = heap_tex2d(min(asuint(asfloat(_47.Load<uint>(((_120 + 4672u) >> 5u) << 2u))), 999999u)).Load(int3(uint2(_242, _232), 0u));
    float4 _276 = heap_tex2d(min(asuint(asfloat(_47.Load<uint>(((_120 + 4000u) >> 5u) << 2u))), 999999u)).Load(int3(uint2(_242, _232), 0u));
    float _278 = _276.x;
    uint _279 = asuint(_278);
    float4 _291 = heap_tex2d(min(asuint(asfloat(_47.Load<uint>(((_120 + 5056u) >> 5u) << 2u))), 999999u)).Load(int3(uint2(_242, _232), 0u));
    uint _294 = asuint(_291.x);
    float _295 = _291.y;
    float _297 = _291.z;
    uint _298 = asuint(_297);
    uint _317 = min(asuint(asfloat(_47.Load<uint>((_104 >> 2u) * 4 + 0))), 999999u);
    float _342 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(68u, 2147483584u) >> 2u) * 4 + 0)));
    uint _361 = min(8u, 2147483584u);
    uint _366 = min(12u, 2147483584u);
    uint _372 = min(16u, 2147483584u);
    float _408 = float(_242);
    uint _414 = min(asuint(asfloat(_47.Load<uint>((_133 >> 2u) * 4 + 0))), 999999u);
    uint4 words_233_151 = heap_srv_raw(_414).Load4(shifted(_414, (min(_233, 2147483584u) >> 2u) * 4 + 0));
    float _420 = asfloat(words_233_151.x);
    float _426 = asfloat(words_233_151.y);
    float _432 = asfloat(words_233_151.z);
    uint _439 = asuint(asfloat(words_233_151.w));
    precise float _440 = 0.5f + _408;
    precise float _442 = 255.0f * _252.y;
    precise float _444 = 255.0f * _252.z;
    precise float _445 = 255.0f * _252.w;
    precise float _446 = 255.0f * _276.w;
    uint _447 = asuint(_446);
    precise float _448 = 255.0f * heap_tex2d(min(asuint(asfloat(_47.Load<uint>(((_120 + 2336u) >> 5u) << 2u))), 999999u)).Load(int3(uint2(_242, _232), 0u)).w;
    uint _453 = (uint(_444) << 8u) | uint(_442);
    precise float _463 = 0.00024420025874860584735870361328125f * float(4095u & _453);
    precise float _465 = 0.00024420025874860584735870361328125f * float((((uint(_445) << 16u) | _453) >> 12u) & 4095u);
    precise float _466 = _463 * 2.0f;
    precise float _468 = _466 + (-1.0f);
    precise float _470 = _465 * 2.0f;
    precise float _471 = _470 + (-1.0f);
    precise float _473 = 1.0f - abs(_468);
    precise float _478 = _473 - abs(_471);
    precise float _479 = (-0.0f) - _478;
    float _487 = clamp(((asuint(_479) & 2147483647u) == 0u) ? _479 : max(_479, _479), 0.0f, 1.0f);
    precise float _488 = (-0.0f) - _487;
    precise float _491 = _471 + ((0.0f <= _471) ? _488 : _487);
    precise float _494 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(76u, 2147483584u) >> 2u) * 4 + 0))) * _440;
    precise float _495 = _468 + ((0.0f <= _468) ? _488 : _487);
    precise float _496 = _491 * _491;
    precise float _497 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(80u, 2147483584u) >> 2u) * 4 + 0))) * _236;
    precise float _498 = _494 * 2.0f;
    precise float _499 = _498 + (-1.0f);
    precise float _500 = 255.0f * _276.z;
    precise float _501 = _495 * _495;
    precise float _502 = _501 + _496;
    precise float _503 = _497 * (-2.0f);
    precise float _505 = _503 + 1.0f;
    precise float _507 = _478 * _478;
    precise float _508 = _507 + _502;
    precise float _509 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(44u, 2147483584u) >> 2u) * 4 + 0))) * _505;
    precise float _510 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(32u, 2147483584u) >> 2u) * 4 + 0))) * _505;
    precise float _511 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(20u, 2147483584u) >> 2u) * 4 + 0))) * _505;
    float _512 = rsqrt(_508);
    precise float _514 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(28u, 2147483584u) >> 2u) * 4 + 0))) * _499;
    precise float _515 = _514 + _510;
    precise float _516 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (_372 >> 2u) * 4 + 0))) * _499;
    precise float _517 = _516 + _511;
    precise float _518 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(40u, 2147483584u) >> 2u) * 4 + 0))) * _499;
    precise float _519 = _518 + _509;
    uint _520 = 31u & uint(_448);
    precise float _521 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(36u, 2147483584u) >> 2u) * 4 + 0))) + _515;
    precise float _522 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(24u, 2147483584u) >> 2u) * 4 + 0))) + _517;
    precise float _523 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(48u, 2147483584u) >> 2u) * 4 + 0))) + _519;
    uint _525 = (uint(_446) << 8u) | uint(_500);
    precise float _526 = _478 * _512;
    uint _527 = asuint(_526);
    precise float _528 = _491 * _512;
    uint _529 = asuint(_528);
    precise float _530 = _495 * _512;
    uint _531 = asuint(_530);
    uint _591;
    if (0u != _520)
    {
        uint _6605;
        if (1u != _520)
        {
            uint _6604;
            if (2u != _520)
            {
                uint _6603;
                if (3u != _520)
                {
                    uint _6602;
                    if (4u != _520)
                    {
                        uint _6601;
                        if (5u != _520)
                        {
                            uint _6600;
                            if (6u != _520)
                            {
                                uint _6599;
                                if (7u != _520)
                                {
                                    uint _6598;
                                    if (8u != _520)
                                    {
                                        uint _6597;
                                        if (9u != _520)
                                        {
                                            uint _6596;
                                            if (10u != _520)
                                            {
                                                uint _6595;
                                                if (11u != _520)
                                                {
                                                    uint _6594;
                                                    if (12u != _520)
                                                    {
                                                        uint _6593;
                                                        if (28u != _520)
                                                        {
                                                            uint _6592;
                                                            if (29u != _520)
                                                            {
                                                                uint _6591;
                                                                if (13u != _520)
                                                                {
                                                                    uint _6590;
                                                                    if (14u != _520)
                                                                    {
                                                                        uint _6589;
                                                                        if (15u != _520)
                                                                        {
                                                                            uint _6588;
                                                                            if (16u != _520)
                                                                            {
                                                                                uint _6587;
                                                                                if (17u != _520)
                                                                                {
                                                                                    uint _6586;
                                                                                    if (18u != _520)
                                                                                    {
                                                                                        uint _6585;
                                                                                        if (19u != _520)
                                                                                        {
                                                                                            uint _6584;
                                                                                            if (20u != _520)
                                                                                            {
                                                                                                uint _6583;
                                                                                                if (21u != _520)
                                                                                                {
                                                                                                    uint _6582;
                                                                                                    if (22u != _520)
                                                                                                    {
                                                                                                        uint _6581;
                                                                                                        if (23u != _520)
                                                                                                        {
                                                                                                            bool _570 = 24u != _520;
                                                                                                            bool _574 = 25u != _520;
                                                                                                            bool _578 = _570 && _574;
                                                                                                            _6581 = _578 ? ((_570 && (_574 && (26u != _520))) ? (_578 ? ((_570 && (_574 && (27u == _520))) ? 135184u : 0u) : asuint(_491)) : 135168u) : (_570 ? 33280u : 32832u);
                                                                                                        }
                                                                                                        else
                                                                                                        {
                                                                                                            _6581 = 576u;
                                                                                                        }
                                                                                                        _6582 = _6581;
                                                                                                    }
                                                                                                    else
                                                                                                    {
                                                                                                        _6582 = 1570u;
                                                                                                    }
                                                                                                    _6583 = _6582;
                                                                                                }
                                                                                                else
                                                                                                {
                                                                                                    _6583 = 1058u;
                                                                                                }
                                                                                                _6584 = _6583;
                                                                                            }
                                                                                            else
                                                                                            {
                                                                                                _6584 = 10u;
                                                                                            }
                                                                                            _6585 = _6584;
                                                                                        }
                                                                                        else
                                                                                        {
                                                                                            _6585 = 44u;
                                                                                        }
                                                                                        _6586 = _6585;
                                                                                    }
                                                                                    else
                                                                                    {
                                                                                        _6586 = 12u;
                                                                                    }
                                                                                    _6587 = _6586;
                                                                                }
                                                                                else
                                                                                {
                                                                                    _6587 = 4097u;
                                                                                }
                                                                                _6588 = _6587;
                                                                            }
                                                                            else
                                                                            {
                                                                                _6588 = 3u;
                                                                            }
                                                                            _6589 = _6588;
                                                                        }
                                                                        else
                                                                        {
                                                                            _6589 = 98305u;
                                                                        }
                                                                        _6590 = _6589;
                                                                    }
                                                                    else
                                                                    {
                                                                        _6590 = 32769u;
                                                                    }
                                                                    _6591 = _6590;
                                                                }
                                                                else
                                                                {
                                                                    _6591 = 5u;
                                                                }
                                                                _6592 = _6591;
                                                            }
                                                            else
                                                            {
                                                                _6592 = 8224u;
                                                            }
                                                            _6593 = _6592;
                                                        }
                                                        else
                                                        {
                                                            _6593 = 262144u;
                                                        }
                                                        _6594 = _6593;
                                                    }
                                                    else
                                                    {
                                                        _6594 = 98304u;
                                                    }
                                                    _6595 = _6594;
                                                }
                                                else
                                                {
                                                    _6595 = 32768u;
                                                }
                                                _6596 = _6595;
                                            }
                                            else
                                            {
                                                _6596 = 16384u;
                                            }
                                            _6597 = _6596;
                                        }
                                        else
                                        {
                                            _6597 = 512u;
                                        }
                                        _6598 = _6597;
                                    }
                                    else
                                    {
                                        _6598 = 4096u;
                                    }
                                    _6599 = _6598;
                                }
                                else
                                {
                                    _6599 = 8u;
                                }
                                _6600 = _6599;
                            }
                            else
                            {
                                _6600 = 128u;
                            }
                            _6601 = _6600;
                        }
                        else
                        {
                            _6601 = 16u;
                        }
                        _6602 = _6601;
                    }
                    else
                    {
                        _6602 = 64u;
                    }
                    _6603 = _6602;
                }
                else
                {
                    _6603 = 2u;
                }
                _6604 = _6603;
            }
            else
            {
                _6604 = 4u;
            }
            _6605 = _6604;
        }
        else
        {
            _6605 = 1u;
        }
        _591 = _6605;
    }
    else
    {
        _591 = 0u;
    }
    precise float _605 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (_366 >> 2u) * 4 + 0))) + 1.0f;
    precise float _606 = 1.0f - _276.y;
    uint _607 = asuint(_606);
    precise float _608 = _605 - heap_tex2d(min(asuint(asfloat(_47.Load<uint>((_138 >> 2u) * 4 + 0))), 999999u)).Load(int3(uint2(_242, _232), 0u)).x;
    uint _609 = 128u & _591;
    precise float _610 = 1.0f / _608;
    precise float _611 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (_361 >> 2u) * 4 + 0))) * _610;
    precise float _612 = _521 * _611;
    precise float _613 = _523 * _611;
    precise float _614 = _522 * _611;
    precise float _615 = _614 + 0.0f;
    precise float _617 = _612 + 0.0f;
    uint _618 = asuint(_617);
    precise float _619 = _613 + 0.0f;
    bool _621 = 0u == _609;
    uint _1296;
    uint _1297;
    uint _1298;
    uint _1299;
    uint _1300;
    uint _1301;
    uint _1302;
    uint _1303;
    uint _1305;
    uint _1306;
    uint _1307;
    if (_621)
    {
        float4 _630 = heap_tex2d(min(asuint(asfloat(_47.Load<uint>(((_120 + 3008u) >> 5u) << 2u))), 999999u)).Load(int3(uint2(_242, _232), 0u));
        float _632 = _630.y;
        uint _633 = asuint(_632);
        float _634 = _630.z;
        float _635 = _630.w;
        uint _636 = 9216u & _591;
        bool _638 = 0u == _636;
        uint _677;
        uint _678;
        if (_638)
        {
            uint _639 = 5u & _591;
            bool _640 = 5u == _639;
            uint _641 = _640 ? _591 : 0u;
            uint _6572;
            uint _6580;
            if (_640)
            {
                _6572 = _639;
                _6580 = _641;
            }
            else
            {
                uint _642 = 32769u & _591;
                bool _643 = 32769u == _642;
                uint _644 = _643 ? _591 : _641;
                uint _6571;
                uint _6579;
                if (_643)
                {
                    _6571 = _642;
                    _6579 = _644;
                }
                else
                {
                    uint _645 = 3u & _591;
                    bool _646 = 3u == _645;
                    uint _647 = _646 ? _591 : _644;
                    uint _6570;
                    uint _6578;
                    if (_646)
                    {
                        _6570 = _645;
                        _6578 = _647;
                    }
                    else
                    {
                        uint _648 = 4097u & _591;
                        bool _649 = 4097u == _648;
                        uint _650 = _649 ? _591 : _647;
                        uint _6569;
                        uint _6577;
                        if (_649)
                        {
                            _6569 = _648;
                            _6577 = _650;
                        }
                        else
                        {
                            uint _651 = 12u & _591;
                            bool _652 = 12u == _651;
                            uint _656;
                            uint _657;
                            if (_652)
                            {
                                uint _653 = 16u | _591;
                                _656 = _653;
                                _657 = (0.0f < _635) ? _653 : _591;
                            }
                            else
                            {
                                _656 = _651;
                                _657 = _650;
                            }
                            uint _6568;
                            uint _6576;
                            if (_652)
                            {
                                _6568 = _656;
                                _6576 = _657;
                            }
                            else
                            {
                                uint _658 = 10u & _591;
                                bool _659 = 10u == _658;
                                uint _663;
                                uint _664;
                                if (_659)
                                {
                                    uint _660 = 16u | _591;
                                    _663 = _660;
                                    _664 = (0.0f < _635) ? _660 : _591;
                                }
                                else
                                {
                                    _663 = _658;
                                    _664 = _657;
                                }
                                uint _6567;
                                uint _6575;
                                if (_659)
                                {
                                    _6567 = _663;
                                    _6575 = _664;
                                }
                                else
                                {
                                    uint _665 = 32832u & _591;
                                    uint _6566;
                                    uint _6574;
                                    if (32832u != _665)
                                    {
                                        uint _667 = 21009u & _591;
                                        uint _6565;
                                        uint _6573;
                                        if (0u == _667)
                                        {
                                            uint _672 = 16u | _591;
                                            _6565 = _672;
                                            _6573 = ((0u != _591) && (0.0f < _635)) ? _672 : _591;
                                        }
                                        else
                                        {
                                            _6565 = _667;
                                            _6573 = _591;
                                        }
                                        _6566 = _6565;
                                        _6574 = _6573;
                                    }
                                    else
                                    {
                                        _6566 = _665;
                                        _6574 = _591;
                                    }
                                    _6567 = _6566;
                                    _6575 = _6574;
                                }
                                _6568 = _6567;
                                _6576 = _6575;
                            }
                            _6569 = _6568;
                            _6577 = _6576;
                        }
                        _6570 = _6569;
                        _6578 = _6577;
                    }
                    _6571 = _6570;
                    _6579 = _6578;
                }
                _6572 = _6571;
                _6580 = _6579;
            }
            _677 = _6572;
            _678 = _6580;
        }
        else
        {
            _677 = _294;
            _678 = 0u;
        }
        uint _6510;
        uint _6511;
        uint _6515;
        uint _6516;
        uint _6517;
        uint _6519;
        uint _6520;
        uint _6521;
        if (_638)
        {
            _6510 = _527;
            _6511 = _529;
            _6515 = _636;
            _6516 = _607;
            _6517 = _633;
            _6519 = 0u;
            _6520 = _531;
            _6521 = _678;
        }
        else
        {
            precise float _706 = _342 * _235;
            precise float _707 = _706 + _408;
            uint _710 = uint(_707);
            uint _718 = asuint(heap_buf(min(asuint(asfloat(_47.Load<uint>(((_120 + 416u) >> 5u) << 2u))), 999999u)).Load(min((_710 >> 5u), 134217727u)).x);
            float4 _719 = heap_tex2d(min(asuint(asfloat(_47.Load<uint>(((_120 + 3488u) >> 5u) << 2u))), 999999u)).Load(int3(uint2(_242, _232), 0u));
            uint _725 = (1u << (_710 & 31u)) & _718;
            precise float _726 = 255.0f * _719.x;
            precise float _727 = 255.0f * _719.y;
            precise float _728 = 255.0f * _719.z;
            precise float _729 = 1.0f - _719.w;
            uint _730 = asuint(_729);
            uint _734 = (uint(_727) << 8u) | uint(_726);
            precise float _743 = 0.00024420025874860584735870361328125f * float(4095u & _734);
            precise float _744 = 0.00024420025874860584735870361328125f * float((((uint(_728) << 16u) | _734) >> 12u) & 4095u);
            precise float _745 = _743 * 2.0f;
            precise float _746 = _745 + (-1.0f);
            precise float _747 = _744 * 2.0f;
            precise float _748 = _747 + (-1.0f);
            precise float _750 = 1.0f - abs(_746);
            precise float _753 = _750 - abs(_748);
            precise float _754 = (-0.0f) - _753;
            float _760 = clamp(((asuint(_754) & 2147483647u) == 0u) ? _754 : max(_754, _754), 0.0f, 1.0f);
            precise float _761 = (-0.0f) - _760;
            precise float _764 = _748 + ((0.0f <= _748) ? _761 : _760);
            precise float _767 = _764 * _764;
            precise float _768 = _746 + ((0.0f <= _746) ? _761 : _760);
            precise float _769 = _768 * _768;
            precise float _770 = _769 + _767;
            precise float _771 = _753 * _753;
            precise float _772 = _771 + _770;
            float _773 = rsqrt(_772);
            precise float _775 = _753 * _773;
            uint _776 = asuint(_775);
            precise float _777 = _764 * _773;
            uint _778 = asuint(_777);
            precise float _779 = _768 * _773;
            uint _780 = asuint(_779);
            bool _781 = 0u == (8192u & _591);
            uint _1170;
            uint _1171;
            uint _1172;
            uint _1173;
            uint _1174;
            uint _1175;
            uint _1176;
            uint _1177;
            uint _1178;
            uint _1179;
            uint _1181;
            uint _1182;
            uint _1183;
            uint _1184;
            uint _1185;
            if (_781)
            {
                uint _6536;
                uint _6537;
                uint _6538;
                uint _6539;
                uint _6540;
                uint _6541;
                uint _6542;
                uint _6543;
                uint _6544;
                uint _6545;
                uint _6547;
                uint _6548;
                uint _6549;
                uint _6550;
                uint _6551;
                if (1u == (1u & (_591 >> 10u)))
                {
                    precise float _785 = 255.0f * _278;
                    precise float _786 = 255.0f * _295;
                    precise float _788 = 255.0f * asfloat(_677);
                    uint _793 = uint(_786);
                    uint _797 = ((_793 << 8u) & 1792u) | uint(_788);
                    uint _798 = 8u & _793;
                    precise float _799 = 1.0f - _635;
                    bool _803 = 2047u != _797;
                    uint _980;
                    uint _981;
                    uint _982;
                    uint _983;
                    uint _984;
                    uint _985;
                    uint _987;
                    uint _988;
                    uint _989;
                    uint _990;
                    uint _991;
                    uint _992;
                    uint _993;
                    if (_803)
                    {
                        uint _814 = min(asuint(asfloat(_47.Load<uint>(((_120 + 992u) >> 5u) << 2u))), 999999u);
                        uint _815 = _797 * 32u;
                        uint _818 = min(_815, 2147483584u) >> 2u;
                        float3 _829 = asfloat(heap_srv_raw(_814).Load3(shifted(_814, _818 * 4 + 0)));
                        float _830 = _829.x;
                        float _831 = _829.y;
                        float _832 = _829.z;
                        uint _833 = asuint(_832);
                        uint _836 = min((_815 + 12u), 2147483584u) >> 2u;
                        float3 _846 = asfloat(heap_srv_raw(_814).Load3(shifted(_814, _836 * 4 + 0)));
                        float _847 = _846.x;
                        uint _848 = asuint(_847);
                        float _849 = _846.y;
                        uint _850 = asuint(_849);
                        float _851 = _846.z;
                        uint _852 = asuint(_851);
                        precise float _853 = _831 * _849;
                        precise float _854 = _830 * _847;
                        precise float _855 = _854 + _853;
                        precise float _856 = _832 * _851;
                        precise float _857 = _856 + _855;
                        precise float _858 = (-0.0f) - _849;
                        precise float _859 = _858 * _857;
                        precise float _860 = _859 + _831;
                        precise float _861 = (-0.0f) - _847;
                        precise float _862 = _861 * _857;
                        precise float _863 = _862 + _830;
                        precise float _864 = (-0.0f) - _851;
                        precise float _865 = _864 * _857;
                        precise float _866 = _865 + _832;
                        precise float _867 = _860 * _860;
                        precise float _868 = _863 * _863;
                        precise float _869 = _868 + _867;
                        precise float _870 = _866 * _866;
                        precise float _871 = _870 + _869;
                        float _872 = rsqrt(_871);
                        precise float _873 = _863 * _872;
                        uint _874 = asuint(_873);
                        precise float _875 = _830 * _851;
                        precise float _876 = _860 * _872;
                        uint _877 = asuint(_876);
                        precise float _878 = _832 * _849;
                        precise float _879 = _866 * _872;
                        uint _880 = asuint(_879);
                        precise float _881 = (-0.0f) - _875;
                        precise float _882 = _832 * _847;
                        precise float _883 = _882 + _881;
                        precise float _884 = (-0.0f) - _878;
                        precise float _885 = _831 * _851;
                        precise float _886 = _885 + _884;
                        precise float _887 = _831 * _847;
                        precise float _888 = _883 * _883;
                        precise float _889 = (-0.0f) - _887;
                        precise float _890 = _830 * _849;
                        precise float _891 = _890 + _889;
                        precise float _892 = _886 * _886;
                        precise float _893 = _892 + _888;
                        precise float _894 = _891 * _891;
                        precise float _895 = _894 + _893;
                        float _896 = rsqrt(_895);
                        precise float _897 = _896 * _886;
                        uint _898 = asuint(_897);
                        precise float _899 = _896 * _883;
                        uint _900 = asuint(_899);
                        precise float _901 = _896 * _891;
                        uint _902 = asuint(_901);
                        uint _6552;
                        uint _6553;
                        uint _6554;
                        uint _6555;
                        uint _6556;
                        uint _6557;
                        uint _6558;
                        uint _6559;
                        uint _6560;
                        uint _6561;
                        uint _6562;
                        uint _6563;
                        uint _6564;
                        if (1.0f > _297)
                        {
                            uint4 _919 = asuint(table_cbv(asuint(asfloat(_47.Load<uint>(((_120 + 5568u) >> 5u) << 2u))), 3u));
                            precise float _935 = 1.0f - _297;
                            float _936 = asfloat(_919.w);
                            precise float _937 = _936 * _632;
                            precise float _938 = _936 * _634;
                            float4 _942 = heap_tex2d(min(asuint(asfloat(_47.Load<uint>(((_120 + 1472u) >> 5u) << 2u))), 999999u)).SampleLevel(_63, float2(_937, _938), 0.0f);
                            precise float _946 = _942.y * 2.0f;
                            precise float _947 = _946 + (-1.0f);
                            precise float _948 = _942.x * 2.0f;
                            precise float _949 = _948 + (-1.0f);
                            float _950 = asfloat(_919.z);
                            precise float _951 = _950 * _947;
                            precise float _952 = _950 * _949;
                            precise float _953 = _899 * _951;
                            precise float _954 = _897 * _951;
                            precise float _955 = _901 * _951;
                            precise float _956 = _876 * _952;
                            precise float _957 = _956 + _953;
                            precise float _958 = _873 * _952;
                            precise float _959 = _958 + _954;
                            precise float _960 = _879 * _952;
                            precise float _961 = _960 + _955;
                            precise float _962 = _935 * _957;
                            precise float _963 = _962 + _528;
                            precise float _964 = _935 * _959;
                            precise float _965 = _964 + _530;
                            precise float _966 = _935 * _961;
                            precise float _967 = _966 + _526;
                            precise float _968 = _963 * _963;
                            precise float _969 = _965 * _965;
                            precise float _970 = _969 + _968;
                            precise float _971 = _967 * _967;
                            precise float _972 = _971 + _970;
                            float _973 = rsqrt(_972);
                            precise float _974 = _973 * _965;
                            precise float _976 = _973 * _963;
                            precise float _978 = _973 * _967;
                            _6552 = asuint(_978);
                            _6553 = _880;
                            _6554 = asuint(_974);
                            _6555 = _848;
                            _6556 = _850;
                            _6557 = _852;
                            _6558 = _874;
                            _6559 = _902;
                            _6560 = _900;
                            _6561 = _833;
                            _6562 = asuint(_976);
                            _6563 = _877;
                            _6564 = _898;
                        }
                        else
                        {
                            _6552 = _527;
                            _6553 = _880;
                            _6554 = _531;
                            _6555 = _848;
                            _6556 = _850;
                            _6557 = _852;
                            _6558 = _874;
                            _6559 = _902;
                            _6560 = _900;
                            _6561 = _833;
                            _6562 = _529;
                            _6563 = _877;
                            _6564 = _898;
                        }
                        _980 = _6552;
                        _981 = _6553;
                        _982 = _6554;
                        _983 = _6555;
                        _984 = _6556;
                        _985 = _6557;
                        _987 = _6558;
                        _988 = _6559;
                        _989 = _6560;
                        _990 = _6561;
                        _991 = _6562;
                        _992 = _6563;
                        _993 = _6564;
                    }
                    else
                    {
                        _980 = _527;
                        _981 = 0u;
                        _982 = _531;
                        _983 = 0u;
                        _984 = 0u;
                        _985 = 1065353216u;
                        _987 = 1065353216u;
                        _988 = 0u;
                        _989 = 1065353216u;
                        _990 = 0u;
                        _991 = _529;
                        _992 = 0u;
                        _993 = 0u;
                    }
                    float _994 = asfloat(_991);
                    precise float _995 = _777 - _994;
                    float _996 = asfloat(_982);
                    precise float _997 = _779 - _996;
                    float _998 = asfloat(_980);
                    precise float _999 = _775 - _998;
                    float _1000 = asfloat((0u == _798) ? _298 : 0u);
                    precise float _1003 = _729 * _995;
                    precise float _1004 = _1003 + _994;
                    precise float _1005 = _729 * _997;
                    precise float _1006 = _1005 + _996;
                    precise float _1007 = _729 * _999;
                    precise float _1008 = _1007 + _998;
                    precise float _1009 = _1004 * _1004;
                    precise float _1010 = _1006 * _1006;
                    precise float _1011 = _1010 + _1009;
                    precise float _1012 = _1008 * _1008;
                    precise float _1013 = _1012 + _1011;
                    float _1014 = rsqrt(_1013);
                    precise float _1015 = _1006 * _1014;
                    precise float _1017 = _1004 * _1014;
                    precise float _1019 = _1008 * _1014;
                    uint _1146;
                    uint _1147;
                    uint _1148;
                    uint _1149;
                    uint _1151;
                    uint _1152;
                    uint _1153;
                    if ((0.01960784383118152618408203125f < _1000) ? (!_803) : true)
                    {
                        _1146 = _447;
                        _1147 = _633;
                        _1148 = _981;
                        _1149 = 1u | _591;
                        _1151 = _527;
                        _1152 = _529;
                        _1153 = _531;
                    }
                    else
                    {
                        precise float _1025 = _634 * 2.0f;
                        precise float _1026 = _1025 + (-1.0f);
                        precise float _1027 = _632 * 2.0f;
                        precise float _1028 = _1027 + (-1.0f);
                        uint4 _1042 = asuint(table_cbv(asuint(asfloat(_47.Load<uint>(((_120 + 5568u) >> 5u) << 2u))), 5u));
                        precise float _1047 = _1026 * asfloat(_989);
                        precise float _1048 = _1026 * _1026;
                        precise float _1050 = _1026 * asfloat(_993);
                        precise float _1052 = _1026 * asfloat(_988);
                        precise float _1054 = _1028 * asfloat(_992);
                        precise float _1055 = _1054 + _1047;
                        precise float _1056 = _1028 * _1028;
                        precise float _1057 = _1056 + _1048;
                        precise float _1059 = _1028 * asfloat(_987);
                        precise float _1060 = _1059 + _1050;
                        precise float _1062 = _1028 * asfloat(_981);
                        precise float _1063 = _1062 + _1052;
                        precise float _1064 = _1055 * _1055;
                        precise float _1066 = _1060 * _1060;
                        precise float _1067 = _1066 + _1064;
                        precise float _1068 = _1063 * _1063;
                        precise float _1069 = _1068 + _1067;
                        precise float _1072 = sqrt(_1057) * asfloat(_1042.x);
                        precise float _1076 = (-0.0f) - rsqrt(_1069);
                        float _1077 = asfloat(_984);
                        precise float _1078 = (-0.0f) - _1077;
                        precise float _1079 = _1055 * _1076;
                        precise float _1080 = _1079 + _1078;
                        float _1081 = asfloat(_983);
                        precise float _1082 = (-0.0f) - _1081;
                        precise float _1083 = _1060 * _1076;
                        precise float _1084 = _1083 + _1082;
                        float _1085 = asfloat(_985);
                        precise float _1086 = (-0.0f) - _1085;
                        precise float _1087 = _1063 * _1076;
                        precise float _1088 = _1087 + _1086;
                        precise float _1090 = asfloat(_1042.z) * log2(clamp(_1072, 0.0f, 1.0f));
                        float _1091 = asfloat(_1042.y);
                        precise float _1092 = _1091 * _1080;
                        precise float _1093 = _1092 + _1077;
                        precise float _1094 = _1091 * _1084;
                        precise float _1095 = _1094 + _1081;
                        precise float _1096 = _1091 * _1088;
                        precise float _1097 = _1096 + _1085;
                        float _1098 = exp2(_1090);
                        precise float _1099 = _1077 - _1093;
                        precise float _1100 = _1081 - _1095;
                        precise float _1101 = _1099 * _1098;
                        precise float _1102 = _1101 + _1093;
                        precise float _1103 = _1085 - _1097;
                        precise float _1104 = _1100 * _1098;
                        precise float _1105 = _1104 + _1095;
                        precise float _1106 = _1102 * _1102;
                        precise float _1107 = _1103 * _1098;
                        precise float _1108 = _1107 + _1097;
                        precise float _1109 = _1105 * _1105;
                        precise float _1110 = _1109 + _1106;
                        precise float _1111 = _1108 * _1108;
                        precise float _1112 = _1111 + _1110;
                        float _1113 = rsqrt(_1112);
                        precise float _1114 = (-0.0f) - _528;
                        precise float _1115 = _1102 * _1113;
                        precise float _1116 = _1115 + _1114;
                        precise float _1117 = (-0.0f) - _530;
                        precise float _1118 = _1105 * _1113;
                        precise float _1119 = _1118 + _1117;
                        precise float _1121 = (-0.0f) - _526;
                        precise float _1122 = _1108 * _1113;
                        precise float _1123 = _1122 + _1121;
                        precise float _1124 = _1000 * _1116;
                        precise float _1125 = _1124 + _528;
                        precise float _1127 = _1000 * _1119;
                        precise float _1128 = _1127 + _530;
                        precise float _1129 = _1125 * _1125;
                        precise float _1130 = _1000 * _1123;
                        precise float _1131 = _1130 + _526;
                        precise float _1133 = _1128 * _1128;
                        precise float _1134 = _1133 + _1129;
                        precise float _1135 = _1131 * _1131;
                        precise float _1136 = _1135 + _1134;
                        float _1137 = rsqrt(_1136);
                        precise float _1138 = _1137 * _1128;
                        precise float _1140 = _1137 * _1125;
                        precise float _1142 = _1137 * _1131;
                        _1146 = asuint(_1119);
                        _1147 = asuint(_1131);
                        _1148 = asuint(_1125);
                        _1149 = 2053u | _591;
                        _1151 = asuint(_1142);
                        _1152 = asuint(_1140);
                        _1153 = asuint(_1138);
                    }
                    _6536 = asuint(_1015);
                    _6537 = _1146;
                    _6538 = _798;
                    _6539 = asuint(_799);
                    _6540 = _1147;
                    _6541 = _1148;
                    _6542 = asuint(_1019);
                    _6543 = (uint(_785) >> 6u) & 1u;
                    _6544 = _1149;
                    _6545 = _730;
                    _6547 = _1151;
                    _6548 = _1152;
                    _6549 = _1153;
                    _6550 = _990;
                    _6551 = asuint(_1017);
                }
                else
                {
                    _6536 = _780;
                    _6537 = _447;
                    _6538 = _677;
                    _6539 = _607;
                    _6540 = _633;
                    _6541 = _279;
                    _6542 = _776;
                    _6543 = 0u;
                    _6544 = _591;
                    _6545 = 0u;
                    _6547 = _527;
                    _6548 = _529;
                    _6549 = _531;
                    _6550 = 0u;
                    _6551 = _778;
                }
                _1170 = _6536;
                _1171 = _6537;
                _1172 = _6538;
                _1173 = _6539;
                _1174 = _6540;
                _1175 = _6541;
                _1176 = _6542;
                _1177 = _6543;
                _1178 = _6544;
                _1179 = _6545;
                _1181 = _6547;
                _1182 = _6548;
                _1183 = _6549;
                _1184 = _6550;
                _1185 = _6551;
            }
            else
            {
                _1170 = _780;
                _1171 = _447;
                _1172 = _677;
                _1173 = _607;
                _1174 = _633;
                _1175 = _279;
                _1176 = _776;
                _1177 = _718;
                _1178 = asuint(_773);
                _1179 = asuint(_764);
                _1181 = 0u;
                _1182 = 0u;
                _1183 = 0u;
                _1184 = 0u;
                _1185 = _778;
            }
            uint _1236;
            uint _1237;
            uint _1238;
            uint _1239;
            uint _1240;
            uint _1241;
            uint _1242;
            uint _1243;
            uint _1244;
            uint _1245;
            if (_781)
            {
                _1236 = _1170;
                _1237 = _1173;
                _1238 = _1176;
                _1239 = _1177;
                _1240 = _1178;
                _1241 = _1179;
                _1242 = _1181;
                _1243 = _1182;
                _1244 = _1183;
                _1245 = _1185;
            }
            else
            {
                precise float _1187 = 255.0f * asfloat(_1172);
                bool _1188 = 0u != _725;
                uint _1189 = 16u | _591;
                bool _1194 = 0u != ((uint(_1187) & 128u) | _725);
                precise float _1196 = 255.0f * asfloat(_1175);
                uint _1204 = _1194 ? (((_1194 ? uint(asfloat(_1194 ? asuint(_1196) : _1171)) : _1171) >> 6u) & 1u) : 0u;
                precise float _1205 = 1.0f - _635;
                uint _1206 = asuint(_1205);
                uint _6526;
                uint _6527;
                uint _6528;
                uint _6529;
                uint _6530;
                uint _6531;
                uint _6532;
                uint _6533;
                uint _6534;
                uint _6535;
                if (_1188)
                {
                    precise float _1208 = asfloat(_1185) - _528;
                    precise float _1210 = asfloat(_1170) - _530;
                    precise float _1212 = asfloat(_1176) - _526;
                    float _1213 = asfloat(_1188 ? _730 : 0u);
                    precise float _1214 = _1208 * _1213;
                    precise float _1215 = _1214 + _528;
                    precise float _1216 = _1210 * _1213;
                    precise float _1217 = _1216 + _530;
                    precise float _1218 = _1212 * _1213;
                    precise float _1219 = _1218 + _526;
                    precise float _1220 = _1215 * _1215;
                    precise float _1221 = _1217 * _1217;
                    precise float _1222 = _1221 + _1220;
                    precise float _1223 = _1219 * _1219;
                    precise float _1224 = _1223 + _1222;
                    float _1225 = rsqrt(_1224);
                    precise float _1226 = _1217 * _1225;
                    precise float _1228 = _1215 * _1225;
                    precise float _1230 = _1219 * _1225;
                    _6526 = asuint(_1226);
                    _6527 = _1206;
                    _6528 = asuint(_1230);
                    _6529 = _1204;
                    _6530 = _1189;
                    _6531 = _730;
                    _6532 = _527;
                    _6533 = _529;
                    _6534 = _531;
                    _6535 = asuint(_1228);
                }
                else
                {
                    _6526 = _1170;
                    _6527 = _1206;
                    _6528 = _1176;
                    _6529 = _1204;
                    _6530 = _1189;
                    _6531 = 0u;
                    _6532 = _527;
                    _6533 = _529;
                    _6534 = _531;
                    _6535 = _1185;
                }
                _1236 = _6526;
                _1237 = _6527;
                _1238 = _6528;
                _1239 = _6529;
                _1240 = _6530;
                _1241 = _6531;
                _1242 = _6532;
                _1243 = _6533;
                _1244 = _6534;
                _1245 = _6535;
            }
            uint _1246 = 1024u & _1240;
            uint _1283;
            uint _1284;
            uint _1285;
            uint _1286;
            if (0u != (_1246 | _725))
            {
                precise float _1250 = 1.0f - _635;
                uint _1253 = (0u != _1246) ? asuint(_1250) : _1237;
                uint _6522;
                uint _6523;
                uint _6524;
                uint _6525;
                if (0u != _1239)
                {
                    float _1256 = asfloat(_1243);
                    precise float _1257 = asfloat(_1245) - _1256;
                    float _1259 = asfloat(_1244);
                    precise float _1260 = asfloat(_1236) - _1259;
                    float _1261 = asfloat(_1241);
                    precise float _1262 = _1257 * _1261;
                    precise float _1263 = _1262 + _1256;
                    float _1265 = asfloat(_1242);
                    precise float _1266 = asfloat(_1238) - _1265;
                    precise float _1267 = _1260 * _1261;
                    precise float _1268 = _1267 + _1259;
                    precise float _1269 = _1263 * _1263;
                    precise float _1270 = _1266 * _1261;
                    precise float _1271 = _1270 + _1265;
                    precise float _1272 = _1268 * _1268;
                    precise float _1273 = _1272 + _1269;
                    precise float _1274 = _1271 * _1271;
                    precise float _1275 = _1274 + _1273;
                    float _1276 = rsqrt(_1275);
                    precise float _1277 = _1268 * _1276;
                    precise float _1279 = _1263 * _1276;
                    precise float _1281 = _1271 * _1276;
                    _6522 = _1253;
                    _6523 = asuint(_1281);
                    _6524 = asuint(_1279);
                    _6525 = asuint(_1277);
                }
                else
                {
                    _6522 = _1253;
                    _6523 = _1242;
                    _6524 = _1243;
                    _6525 = _1244;
                }
                _1283 = _6522;
                _1284 = _6523;
                _1285 = _6524;
                _1286 = _6525;
            }
            else
            {
                _1283 = _1237;
                _1284 = _1242;
                _1285 = _1243;
                _1286 = _1244;
            }
            _6510 = _1284;
            _6511 = _1285;
            _6515 = _725;
            _6516 = _1283;
            _6517 = _1174;
            _6519 = _1184;
            _6520 = _1286;
            _6521 = _1240;
        }
        _1296 = _6510;
        _1297 = _6511;
        _1298 = 0u;
        _1299 = 1065353216u;
        _1300 = 0u;
        _1301 = _6515;
        _1302 = _6516;
        _1303 = _6517;
        _1305 = _6519;
        _1306 = _6520;
        _1307 = _6521;
    }
    else
    {
        _1296 = _527;
        _1297 = _529;
        _1298 = _294;
        _1299 = asuint(_295);
        _1300 = _298;
        _1301 = asuint(_291.w);
        _1302 = _607;
        _1303 = _609;
        _1305 = 0u;
        _1306 = _531;
        _1307 = _591;
    }
    uint _1346;
    uint _1347;
    uint _1348;
    uint _1349;
    uint _1350;
    if (_621)
    {
        _1346 = _1298;
        _1347 = _1299;
        _1348 = _1300;
        _1349 = _1301;
        _1350 = _1303;
    }
    else
    {
        precise float _1309 = asfloat(_1300) * 2.0f;
        precise float _1310 = _1309 + (-1.0f);
        precise float _1312 = asfloat(_1301) * 2.0f;
        precise float _1313 = _1312 + (-1.0f);
        precise float _1315 = 1.0f - abs(_1310);
        precise float _1318 = _1315 - abs(_1313);
        precise float _1320 = (-0.0f) - _1318;
        float _1326 = clamp(((asuint(_1320) & 2147483647u) == 0u) ? _1320 : max(_1320, _1320), 0.0f, 1.0f);
        precise float _1327 = (-0.0f) - _1326;
        float _1328 = (0.0f <= _1313) ? _1327 : _1326;
        precise float _1331 = _1313 + _1328;
        precise float _1333 = _1310 + ((0.0f <= _1310) ? _1327 : _1326);
        precise float _1334 = _1331 * _1331;
        precise float _1335 = _1333 * _1333;
        precise float _1336 = _1335 + _1334;
        precise float _1337 = _1318 * _1318;
        precise float _1338 = _1337 + _1336;
        float _1339 = rsqrt(_1338);
        precise float _1340 = _1331 * _1339;
        precise float _1342 = _1333 * _1339;
        precise float _1344 = _1318 * _1339;
        _1346 = asuint(_1342);
        _1347 = asuint(_1344);
        _1348 = asuint(_1340);
        _1349 = asuint(_1318);
        _1350 = asuint(_1328);
    }
    bool _1351 = _342 <= _408;
    bool _1352 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (min(72u, 2147483584u) >> 2u) * 4 + 0))) <= _235;
    uint _1357;
    uint _1358;
    uint _1359;
    uint _1361;
    if (_1351 ? false : (!_1352))
    {
        _1357 = asuint(_615);
        _1358 = _1349;
        _1359 = _1350;
        _1361 = _1305;
    }
    else
    {
        _1357 = _233 + 16u;
        _1358 = 0u;
        _1359 = 3296329728u;
        _1361 = 0u;
    }
    uint traced_depth = 0u;
    uint _5110;
    uint _5111;
    uint _5112;
    if (_1351 || _1352)
    {
        _5110 = _1358;
        _5111 = _1359;
        _5112 = _1361;
    }
    else
    {
        precise float _1365 = _426 - _617;
        uint _1371 = min(asuint(asfloat(_47.Load<uint>((_133 >> 2u) * 4 + 0))), 999999u);
        uint _1378 = asuint(asfloat(heap_srv_raw(_1371).Load<uint>(shifted(_1371, (min((_233 + 136u), 2147483584u) >> 2u) * 4 + 0))));
        float _1379 = asfloat(_1357);
        precise float _1380 = _420 - _1379;
        precise float _1381 = _432 - _619;
        uint _1382 = _233 + 16u;
        precise float _1383 = _1365 * _1365;
        uint3 words_1382_1422 = heap_srv_raw(_1371).Load3(shifted(_1371, (min(_1382, 2147483584u) >> 2u) * 4 + 0));
        uint _1389 = asuint(asfloat(words_1382_1422.x));
        uint _1396 = asuint(asfloat(words_1382_1422.y));
        uint _1403 = asuint(asfloat(words_1382_1422.z));
        precise float _1404 = _1380 * _1380;
        precise float _1405 = _1404 + _1383;
        precise float _1406 = _1381 * _1381;
        precise float _1407 = _1406 + _1405;
        float2 _1412 = spvUnpackHalf2x16(_1378 & 65535u);
        float _1413 = _1412.x;
        precise float _1419 = spvUnpackHalf2x16((_1378 >> 16u) & 65535u).x - _1413;
        precise float _1421 = sqrt(_1407) - _1413;
        precise float _1422 = 1.0f / _1419;
        precise float _1423 = _1421 * _1422;
        uint _5033;
        uint _5034;
        if ((_1403 & 268435456u) == 0u)
        {
            _5033 = 1065353216u;
            _5034 = 3296329728u;
        }
        else
        {
            uint _1437 = asuint(heap_tex2d(min(asuint(asfloat(_47.Load<uint>(((_120 + 1728u) >> 5u) << 2u))), 999999u)).Load(int3(uint2(_242, _232), 0u)).y);
            float2 _1440 = spvUnpackHalf2x16(_1396 & 65535u);
            float _1441 = _1440.x;
            float2 _1443 = spvUnpackHalf2x16((_1396 >> 16u) & 65535u);
            float _1444 = _1443.x;
            float2 _1447 = spvUnpackHalf2x16(_1403 & 65535u);
            float _1448 = _1447.x;
            uint _1454 = min(asuint(asfloat(_47.Load<uint>((_133 >> 2u) * 4 + 0))), 999999u);
            precise float _1463 = _1444 * _1444;
            precise float _1467 = _1441 * _1441;
            precise float _1468 = _1467 + _1463;
            precise float _1472 = _1448 * _1448;
            precise float _1473 = _1472 + _1468;
            float _1474 = rsqrt(_1473);
            precise float _1479 = 0.0039215688593685626983642578125f * float((asuint(asfloat(heap_srv_raw(_1454).Load<uint>(shifted(_1454, (min((_233 + 64u), 2147483584u) >> 2u) * 4 + 0)))) >> 24u) & 255u);
            precise float _1481 = _1444 * _1474;
            precise float _1482 = _1441 * _1474;
            precise float _1483 = _1448 * _1474;
            precise float _1484 = _1481 * _1479;
            precise float _1485 = _1484 + _426;
            precise float _1487 = _1482 * _1479;
            precise float _1488 = _1487 + _420;
            precise float _1489 = _1483 * _1479;
            precise float _1490 = _1489 + _432;
            precise float _1491 = _1485 - _617;
            precise float _1495 = _1488 - _1379;
            precise float _1497 = _1490 - _619;
            precise float _1498 = _1491 * _1491;
            uint _1500 = ((1.0f > asfloat(_1302)) && (1u == (1u & (_1307 >> 10u)))) ? (522239u & _1307) : _1307;
            precise float _1501 = _1495 * _1495;
            precise float _1502 = _1501 + _1498;
            precise float _1505 = _1497 * _1497;
            precise float _1506 = _1505 + _1502;
            uint _1507 = asuint(_1506);
            float _1511 = rsqrt(_1506);
            bool _1514 = 1u == (1u & (_1500 >> 4u));
            float _1515 = sqrt(_1506);
            bool _1516 = 1u == (1u & (_1500 >> 7u));
            precise float _1517 = _1491 * _1511;
            precise float _1519 = _1497 * _1511;
            uint _1522 = 3u & _1437;
            precise float _1523 = _1495 * _1511;
            bool _1526 = 1u != _1522;
            bool _1528 = (0u == (128u & _1307)) || (5u == (7u & _1437));
            uint _1767;
            uint _1768;
            uint _1769;
            uint _1771;
            if ((_1389 & 261632u) == 261632u)
            {
                _1767 = asuint(_440);
                _1768 = asuint(_1523);
                _1769 = asuint(_1517);
                _1771 = asuint(_1519);
            }
            else
            {
                precise float _1533 = 0.5f * _440;
                precise float _1537 = 1.0f / _1515;
                uint _1543 = (12616645u * ((uint(_236) << 8u) >> 8u)) + 1013904223u;
                precise float _1549 = _1497 * _1537;
                uint _1552 = 1013904223u + ((_224 & 16777215u) * 12616645u);
                uint _1556 = (_1552 << 8u) >> 8u;
                uint _1558 = (((_1543 << 8u) >> 8u) * _1556) + ((12616645u * ((uint(_1533) << 8u) >> 8u)) + 1013904223u);
                uint _1560 = (_1558 << 8u) >> 8u;
                uint _1562 = (_1560 * _1556) + _1543;
                uint _1566 = (_1562 >> 12u) ^ _1562;
                uint _1570 = (_1560 * ((_1562 << 8u) >> 8u)) + _1552;
                uint _1582 = min(asuint(asfloat(_47.Load<uint>((_128 >> 2u) * 4 + 0))), 999999u);
                uint _1593 = (((_1570 >> 12u) ^ _1570) << 8u) >> 8u;
                uint _1595 = (((_1566 << 8u) >> 8u) * _1593) + ((_1558 >> 12u) ^ _1558);
                precise float _1610 = 1.0f / ((((953267991u | _1507) & 2147483647u) == 0u) ? asfloat(953267991u & _1507) : max(9.9999997473787516355514526367188e-05f, _1506));
                precise float _1612 = 5.9604644775390625e-08f * float(16777215u & ((((_1595 << 8u) >> 8u) * _1593) + _1566));
                precise float _1614 = _1612 * 2.0f;
                precise float _1615 = _1614 + (-1.0f);
                bool _1622 = 0.9900000095367431640625f > abs(_1549);
                precise float _1625 = asfloat(heap_srv_raw(_1582).Load<uint>(shifted(_1582, (min(((((_1389 >> 9u) & 511u) * 136u) + 96u), 2147483584u) >> 2u) * 4 + 0))) * spvUnpackHalf2x16((_439 >> 16u) & 65535u).x;
                precise float _1628 = 5.9604644775390625e-08f * float(16777215u & _1595);
                precise float _1630 = 0.3333333432674407958984375f * _1625;
                uint _1632 = asuint(_1630);
                float _1633 = asfloat(_1622 ? 0u : 1065353216u);
                precise float _1634 = _1549 * _1633;
                precise float _1635 = _1628 * 2.0f;
                precise float _1636 = _1635 + (-1.0f);
                float _1646 = (((1008981770u | _1632) & 2147483647u) == 0u) ? asfloat(1008981770u & _1632) : max(0.00999999977648258209228515625f, _1630);
                precise float _1647 = _1646 * _1646;
                precise float _1648 = _1647 * _1610;
                float _1649 = sqrt(_1648);
                precise float _1650 = _1495 * _1537;
                precise float _1652 = _1491 * _1537;
                float _1653 = asfloat(_1622 ? 1065353216u : 0u);
                precise float _1654 = (-0.0f) - _1634;
                precise float _1655 = _1650 * _1653;
                precise float _1656 = _1655 + _1654;
                precise float _1657 = _1652 * _1653;
                precise float _1658 = (-0.0f) * _1650;
                precise float _1659 = _1656 * _1656;
                precise float _1660 = (-0.0f) - _1657;
                precise float _1661 = _1549 * 0.0f;
                precise float _1662 = _1661 + _1660;
                precise float _1663 = _1652 * _1633;
                precise float _1664 = _1663 + _1658;
                precise float _1665 = _1662 * _1662;
                precise float _1666 = _1665 + _1659;
                precise float _1667 = _1664 * _1664;
                precise float _1668 = _1667 + _1666;
                float _1669 = rsqrt(_1668);
                precise float _1670 = _1669 * _1662;
                precise float _1671 = _1669 * _1656;
                precise float _1672 = _1669 * _1664;
                precise float _1674 = _1652 * _1670;
                uint _1675 = asuint(_1674);
                precise float _1676 = _1549 * _1671;
                precise float _1677 = _1650 * _1672;
                precise float _1678 = (-0.0f) - _1674;
                precise float _1679 = _1650 * _1671;
                precise float _1680 = _1679 + _1678;
                precise float _1681 = (-0.0f) - _1676;
                precise float _1682 = _1652 * _1672;
                precise float _1683 = _1682 + _1681;
                precise float _1684 = (-0.0f) - _1677;
                precise float _1685 = _1549 * _1670;
                precise float _1686 = _1685 + _1684;
                bool _1689 = abs(_1636) > abs(_1615);
                precise float _1690 = 1.0f / _1636;
                precise float _1694 = _1615 * asfloat(_1689 ? asuint(_1690) : _1675);
                uint _1696 = _1689 ? asuint(_1694) : asuint(_1615);
                float _1697 = asfloat(_1696);
                precise float _1698 = 0.785398185253143310546875f * _1697;
                bool _1702 = !_1689;
                precise float _1703 = 1.0f / _1697;
                precise float _1707 = _1636 * asfloat(_1702 ? asuint(_1703) : asuint(_1495));
                precise float _1712 = asfloat(_1702 ? asuint(_1707) : asuint(_1628)) * (-0.785398185253143310546875f);
                precise float _1714 = _1712 + 1.57079637050628662109375f;
                float _1718 = asfloat(_1702 ? asuint(_1714) : (_1689 ? asuint(_1698) : _1675));
                precise float _1719 = 0.15915493667125701904296875f * _1718;
                precise float _1722 = (-0.0f) - trunc(_1719);
                precise float _1723 = _1718 * 0.15915493667125701904296875f;
                precise float _1724 = _1723 + _1722;
                precise float _1726 = _1724 - round(_1724);
                float _1728 = (_1724 == 0.0f) ? _1724 : _1726;
                precise float _1729 = _1728 * 6.283185482025146484375f;
                float _1732 = abs(_1728);
                float _1739 = asfloat(_1702 ? _1696 : asuint(_1636));
                precise float _1740 = _1739 * ((_1732 == 0.5f) ? 0.0f : sin(_1729));
                precise float _1741 = _1739 * ((_1732 == 0.25f) ? 0.0f : cos(_1729));
                precise float _1742 = _1649 * _1740;
                precise float _1743 = _1649 * _1741;
                precise float _1744 = _1742 * _1742;
                precise float _1745 = _1743 * _1743;
                precise float _1746 = _1745 + _1744;
                precise float _1747 = 1.0f - _1746;
                float _1748 = sqrt(_1747);
                precise float _1749 = _1650 * _1748;
                precise float _1750 = _1652 * _1748;
                precise float _1751 = _1549 * _1748;
                precise float _1752 = _1670 * _1743;
                precise float _1753 = _1752 + _1749;
                precise float _1754 = _1671 * _1743;
                precise float _1755 = _1754 + _1750;
                precise float _1756 = _1672 * _1743;
                precise float _1757 = _1756 + _1751;
                precise float _1758 = _1683 * _1742;
                precise float _1759 = _1758 + _1753;
                precise float _1761 = _1686 * _1742;
                precise float _1762 = _1761 + _1755;
                precise float _1764 = _1680 * _1742;
                precise float _1765 = _1764 + _1757;
                _1767 = asuint(_1650);
                _1768 = asuint(_1759);
                _1769 = asuint(_1762);
                _1771 = asuint(_1765);
            }
            uint _1823;
            if (65535u != _525)
            {
                uint _1783 = min(asuint(asfloat(_47.Load<uint>(((_120 + 1344u) >> 5u) << 2u))), 999999u);
                uint _1793 = min(asuint(asfloat(_47.Load<uint>(((_120 + 224u) >> 5u) << 2u))), 999999u);
                uint _1812 = asuint(asfloat(heap_srv_raw(_1793).Load<uint>(shifted(_1793, (min((((asuint(asfloat(heap_srv_raw(_1783).Load<uint>(shifted(_1783, (min(((_525 * 48u) + 12u), 2147483584u) >> 2u) * 4 + 0)))) >> 16u) * 32u) + 24u), 2147483584u) >> 2u) * 4 + 0))));
                precise float _1818 = 0.0039215688593685626983642578125f * float((_1812 >> 24u) & 255u);
                _1823 = (0u == (4194304u & _1812)) ? asuint(_1818) : 1028443341u;
            }
            else
            {
                _1823 = 0u;
            }
            float _1824 = asfloat(_1769);
            float _1825 = asfloat(_1528 ? _1297 : _1348);
            precise float _1826 = _1824 * _1825;
            float _1827 = asfloat(_1768);
            float _1828 = asfloat(_1528 ? _1306 : _1346);
            precise float _1829 = _1827 * _1828;
            precise float _1830 = _1829 + _1826;
            float _1831 = asfloat(_1771);
            float _1832 = asfloat(_1528 ? _1296 : _1347);
            precise float _1833 = _1831 * _1832;
            precise float _1834 = _1833 + _1830;
            bool _1835 = 0.0f > _1834;
            bool _1839 = _1514 ? (_1516 ? _1835 : (_1526 && _1835)) : (_1516 && _1835);
            precise float _1840 = (-0.0f) - _1828;
            precise float _1841 = 0.100000001490116119384765625f * _1840;
            precise float _1843 = _1841 + _1379;
            uint _1845 = _1839 ? asuint(_1843) : _1357;
            precise float _1846 = (-0.0f) - _1825;
            precise float _1847 = 0.100000001490116119384765625f * _1846;
            precise float _1848 = _1847 + _617;
            uint _1850 = _1839 ? asuint(_1848) : _618;
            precise float _1851 = (-0.0f) - _1832;
            precise float _1852 = 0.100000001490116119384765625f * _1851;
            precise float _1853 = _1852 + _619;
            uint _1855 = _1839 ? asuint(_1853) : asuint(_619);
            uint _1856 = _1839 ? 3184315597u : _1823;
            uint _1858 = _1839 ? 0u : _1767;
            bool _1859 = !_1835;
            bool _1863 = _1514 ? (_1516 ? _1859 : (_1526 ? _1859 : true)) : (_1516 ? _1859 : true);
            precise float _1864 = 0.5f * _611;
            precise float _1868 = 0.004999999888241291046142578125f * asfloat(_1863 ? asuint(_1864) : _1858);
            precise float _1870 = _1868 + 0.0f;
            uint _1874 = _1863 ? ((1u == _1522) ? 0u : (_1863 ? asuint(_1870) : _1858)) : _1858;
            float _1885 = (((990057071u | _1874) & 2147483647u) == 0u) ? asfloat(990057071u & _1874) : max(0.00200000009499490261077880859375f, asfloat(_1874));
            uint _1887 = asuint(_1885);
            float _1899 = asfloat(_1863 ? asuint((((_1887 | _1856) & 2147483647u) == 0u) ? asfloat(_1887 & _1856) : max(_1885, asfloat(_1856))) : _1856);
            precise float _1901 = _1832 * _1899;
            precise float _1902 = _1901 + asfloat(_1855);
            uint _1904 = _1863 ? asuint(_1902) : _1855;
            precise float _1906 = _1825 * _1899;
            precise float _1907 = _1906 + asfloat(_1850);
            uint _1909 = _1863 ? asuint(_1907) : _1850;
            precise float _1911 = _1828 * _1899;
            precise float _1912 = _1911 + asfloat(_1845);
            uint _1914 = _1863 ? asuint(_1912) : _1845;
            bool _1917 = 0u != (_1863 ? (1u ^ (_1863 ? uint((1u == (1u & (_1500 >> 10u))) || _1859) : _1858)) : _1858);
            uint _6463;
            uint _6464;
            if (countbits(WaveActiveBallot(!_1917).x) != 0u)
            {
                uint _1925 = _233 + 496u;
                uint _1932 = min(asuint(asfloat(_47.Load<uint>((_133 >> 2u) * 4 + 0))), 999999u);
                precise float _1968 = _1515 - spvUnpackHalf2x16(asuint(asfloat(heap_srv_raw(_1932).Load<uint>(shifted(_1932, (min((_233 + 104u), 2147483584u) >> 2u) * 4 + 0)))) & 65535u).x;
                uint _1969 = asuint(_1968);
                uint _2213;
                if (asuint(asfloat(heap_srv_raw(_1932).Load<uint>(shifted(_1932, (min((_1925 + 12u), 2147483584u) >> 2u) * 4 + 0)))) == 0u)
                {
                    _2213 = _1969;
                }
                else
                {
                    uint _1970 = _233 + 448u;
                    uint _1972 = _233 + 480u;
                    uint _1979 = min(asuint(asfloat(_47.Load<uint>((_133 >> 2u) * 4 + 0))), 999999u);
                    uint4 words_1970_1702 = heap_srv_raw(_1979).Load4(shifted(_1979, (min(_1970, 2147483584u) >> 2u) * 4 + 0));
                    float _1985 = asfloat(words_1970_1702.x);
                    float _1991 = asfloat(words_1970_1702.y);
                    float _1997 = asfloat(words_1970_1702.z);
                    float _2003 = asfloat(words_1970_1702.w);
                    float _2009 = asfloat(heap_srv_raw(_1979).Load<uint>(shifted(_1979, (min((_1970 + 16u), 2147483584u) >> 2u) * 4 + 0)));
                    float _2015 = asfloat(heap_srv_raw(_1979).Load<uint>(shifted(_1979, (min((_1970 + 20u), 2147483584u) >> 2u) * 4 + 0)));
                    float _2021 = asfloat(heap_srv_raw(_1979).Load<uint>(shifted(_1979, (min((_1970 + 24u), 2147483584u) >> 2u) * 4 + 0)));
                    float _2027 = asfloat(heap_srv_raw(_1979).Load<uint>(shifted(_1979, (min((_1970 + 28u), 2147483584u) >> 2u) * 4 + 0)));
                    uint4 words_1972_1710 = heap_srv_raw(_1979).Load4(shifted(_1979, (min(_1972, 2147483584u) >> 2u) * 4 + 0));
                    float _2032 = asfloat(words_1972_1710.x);
                    float _2038 = asfloat(words_1972_1710.y);
                    float _2044 = asfloat(words_1972_1710.z);
                    float _2050 = asfloat(words_1972_1710.w);
                    uint4 _2064 = asuint(table_cbv(asuint(asfloat(_47.Load<uint>(((_96 + 448u) >> 5u) << 2u))), 12u));
                    precise float _2068 = _1985 * _1827;
                    precise float _2069 = _2009 * _1827;
                    precise float _2070 = _2032 * _1827;
                    precise float _2071 = _1991 * _1824;
                    precise float _2072 = _2071 + _2068;
                    precise float _2073 = _2015 * _1824;
                    precise float _2074 = _2073 + _2069;
                    precise float _2075 = _2038 * _1824;
                    precise float _2076 = _2075 + _2070;
                    precise float _2077 = _1997 * _1831;
                    precise float _2078 = _2077 + _2072;
                    precise float _2079 = _2021 * _1831;
                    precise float _2080 = _2079 + _2074;
                    precise float _2081 = _2044 * _1831;
                    precise float _2082 = _2081 + _2076;
                    precise float _2083 = 1.0f / _2078;
                    precise float _2086 = asfloat(_1914) - asfloat(_2064.x);
                    precise float _2089 = asfloat(_1909) - asfloat(_2064.y);
                    precise float _2092 = asfloat(_1904) - asfloat(_2064.z);
                    precise float _2093 = 1.0f / _2080;
                    precise float _2094 = asfloat(heap_srv_raw(_1932).Load<uint>(shifted(_1932, (min(_1925, 2147483584u) >> 2u) * 4 + 0))) + _2086;
                    precise float _2095 = asfloat(heap_srv_raw(_1932).Load<uint>(shifted(_1932, (min((_1925 + 4u), 2147483584u) >> 2u) * 4 + 0))) + _2089;
                    precise float _2096 = asfloat(heap_srv_raw(_1932).Load<uint>(shifted(_1932, (min((_1925 + 8u), 2147483584u) >> 2u) * 4 + 0))) + _2092;
                    precise float _2098 = 1.0f / _2082;
                    precise float _2099 = _1985 * _2094;
                    precise float _2100 = _2009 * _2094;
                    precise float _2101 = _2032 * _2094;
                    precise float _2102 = _1991 * _2095;
                    precise float _2103 = _2102 + _2099;
                    precise float _2104 = _2015 * _2095;
                    precise float _2105 = _2104 + _2100;
                    precise float _2106 = _2038 * _2095;
                    precise float _2107 = _2106 + _2101;
                    precise float _2108 = _1997 * _2096;
                    precise float _2109 = _2108 + _2103;
                    precise float _2110 = _2021 * _2096;
                    precise float _2111 = _2110 + _2105;
                    precise float _2112 = _2044 * _2096;
                    precise float _2113 = _2112 + _2107;
                    precise float _2114 = (-0.0f) - _2003;
                    precise float _2115 = _2114 - _2109;
                    precise float _2116 = (-0.0f) - _2027;
                    precise float _2117 = _2116 - _2111;
                    precise float _2118 = (-0.0f) - _2050;
                    precise float _2119 = _2118 - _2113;
                    precise float _2120 = _2003 - _2109;
                    precise float _2121 = _2027 - _2111;
                    precise float _2122 = _2050 - _2113;
                    precise float _2123 = _2115 * _2083;
                    uint _2124 = asuint(_2123);
                    precise float _2125 = _2117 * _2093;
                    uint _2126 = asuint(_2125);
                    precise float _2127 = _2119 * _2098;
                    uint _2128 = asuint(_2127);
                    precise float _2129 = _2120 * _2083;
                    uint _2130 = asuint(_2129);
                    precise float _2131 = _2121 * _2093;
                    uint _2132 = asuint(_2131);
                    precise float _2133 = _2122 * _2098;
                    uint _2134 = asuint(_2133);
                    uint _2136 = _2124 | _2130;
                    bool _2138 = (_2136 & 2147483647u) == 0u;
                    float _2140 = _2138 ? asfloat(_2136) : min(_2123, _2129);
                    uint _2141 = asuint(_2140);
                    uint _2143 = _2126 | _2132;
                    bool _2145 = (_2143 & 2147483647u) == 0u;
                    float _2147 = _2145 ? asfloat(_2143) : min(_2125, _2131);
                    uint _2148 = asuint(_2147);
                    uint _2150 = _2128 | _2134;
                    bool _2152 = (_2150 & 2147483647u) == 0u;
                    float _2154 = _2152 ? asfloat(_2150) : min(_2127, _2133);
                    uint _2155 = asuint(_2154);
                    float _2159 = _2138 ? asfloat(_2124 & _2130) : max(_2123, _2129);
                    float _2164 = _2145 ? asfloat(_2126 & _2132) : max(_2125, _2131);
                    float _2169 = _2152 ? asfloat(_2128 & _2134) : max(_2127, _2133);
                    float _2177 = (((_2141 | _2148) & 2147483647u) == 0u) ? asfloat(_2141 & _2148) : max(_2140, _2147);
                    uint _2179 = asuint(_2177);
                    float _2185 = (((_2179 | _2155) & 2147483647u) == 0u) ? asfloat(_2179 & _2155) : max(_2177, _2154);
                    uint _2188 = asuint(_2159) | asuint(_2164);
                    float _2192 = ((_2188 & 2147483647u) == 0u) ? asfloat(_2188) : min(_2159, _2164);
                    uint _2195 = asuint(_2192) | asuint(_2169);
                    uint _2201 = (!((((_2195 & 2147483647u) == 0u) ? asfloat(_2195) : min(_2192, _2169)) < _2185)) ? asuint(_2185) : 3212836864u;
                    float _2203 = asfloat(_2201);
                    uint _2205 = _1969 | _2201;
                    _2213 = (!(0.0f <= _2203)) ? _1969 : asuint(((_2205 & 2147483647u) == 0u) ? asfloat(_2205) : min(_1968, _2203));
                }
                precise float _2219 = (-0.0f) - _1899;
                precise float _2222 = _2219 * abs(_1834);
                precise float _2223 = _2222 + asfloat(_1917 ? 0u : _2213);
                uint _2224 = asuint(_2223);
                // The walk (console 0x14A8-0x20B8) as a host ray query; the root load before it (header
                // +48, 0x143C) is the constant 1, so the root test's skip is gone and an empty top level
                // gives a miss through the query. The ray as the walk's node tests take it: origin v11
                // v14 v13, direction v28 v20 v59 (copies of v18 v19 v53), t min 0, t max v15. Flags 0x15
                // (FORCE_OPAQUE: the triangle path reads no opacity; ACCEPT_FIRST_HIT_AND_END_SEARCH: a
                // commit ends the walk; CULL_BACK_FACING_TRIANGLES: cull multiplier 1), instance mask
                // 0xC0 (instance +48 > 0x3FFFFFFF). A lane traces where every component of the ray is
                // ordered and t max > 0: the walk takes a triangle at 0 <= t < t max (0x1E98, 0x1EB0), so a
                // lane whose t max is 0 or less (those of s1, whose t max is computed from 0) can take
                // none; it leaves with a miss, as on the console. (The translator's sites trace where
                // t min <= t max; the query's interval is closed, so at t max = 0 it could take a
                // triangle at 0.)
                float rq_tmax = asfloat(_2224);
                float3 rq_origin = float3(asfloat(_1914), asfloat(_1909), asfloat(_1904));
                float3 rq_direction = float3(_1827, _1824, _1831);
                bool rq_hit = false;
                float rq_t = 0.0f;
                if ((0.0f < rq_tmax) && all(isfinite(rq_origin)) && all(isfinite(rq_direction)) && any(rq_direction != 0.0f))
                {
                    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_CULL_BACK_FACING_TRIANGLES | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
                    RayDesc rq_ray = { rq_origin, 0.0f, rq_direction, rq_tmax };
                    rq.TraceRayInline(scene, RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_CULL_BACK_FACING_TRIANGLES, 0xC0u, rq_ray);
                    while (rq.Proceed())
                    {
                    }
                    rq_hit = rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
                    if (rq_hit) { rq_t = rq.CommittedRayT(); }
                }
                _6463 = (_1917 || rq_hit) ? 0u : 1065353216u;
                _6464 = rq_hit ? asuint(rq_t) : 3296329728u;
            }
            else
            {
                _6463 = 0u;
                _6464 = 3296329728u;
            }
            _5033 = _6463;
            _5034 = _6464;
        }
        uint _5043 = asuint(mad(asfloat((0.5f > asfloat(_5033)) ? 3212836864u : 1065353216u), _611, 0.0f));
        uint _5046 = _5043 & 2147483647u;
        uint _5047 = _5046 - 939524096u;
        uint _5053 = ((_5047 + 4095u) + ((_5047 >> 13u) & 1u)) >> 13u;
        uint _5059 = _5046 >> 23u;
        uint _5060 = 126u - _5059;
        uint _5063 = (_5060 > 31u) ? 31u : _5060;
        uint _5069 = (_5059 == 0u) ? 0u : ((_5046 & 8388607u) | 8388608u);
        uint _5070 = _5069 >> _5063;
        uint _5071 = _5063 - 1u;
        traced_depth = (((_5046 > 2139095040u) ? (((_5046 >> 13u) & 1023u) | 32256u) : ((_5046 < 947912704u) ? (_5070 + (((_5069 >> _5071) & 1u) & (uint((_5069 & ((1u << _5071) - 1u)) != 0u) | (_5070 & 1u)))) : ((_5046 == 2139095040u) ? 31744u : ((_5053 >= 31744u) ? 31744u : _5053)))) | ((_5043 >> 16u) & 32768u)) & 65535u;
        _5110 = _5033;
        _5111 = _5034;
        _5112 = asuint(clamp(_1423, 0.0f, 1.0f));
    }
    precise float _5114 = _426 - _612;
    precise float _5115 = _420 - _614;
    uint _5120 = min((((_120 + 5696u) >> 5u) << 2u), 2147483584u);
    precise float _5132 = _432 - _613;
    uint _5138 = min(asuint(asfloat(_47.Load<uint>((_133 >> 2u) * 4 + 0))), 999999u);
    precise float _5146 = _5114 * _5114;
    float _5149 = asfloat(_5111);
    float _5159 = mad(spvUnpackHalf2x16(_439 >> 16u).x, 0.3333333432674407958984375f, 0.0f);
    float _5160 = rsqrt(mad(_5132, _5132, mad(_5115, _5115, (_5114 == 0.0f) ? 0.0f : _5146)));
    float _5161 = asfloat(asuint(table_cbv(asuint(asfloat(_47.Load<uint>((_5120 >> 2u) * 4 + 0))), 12u)).x);
    precise float _5162 = _5161 * _611;
    precise float _5170 = 1.0f / (((_5161 == 0.0f) || (_611 == 0.0f)) ? 0.0f : _5162);
    uint _5177 = min(asuint(asfloat(_47.Load<uint>((_128 >> 2u) * 4 + 0))), 999999u);
    float _5183 = asfloat(heap_srv_raw(_5177).Load<uint>(shifted(_5177, (min(((((asuint(asfloat(heap_srv_raw(_5138).Load<uint>(shifted(_5138, ((_233 + 16u) >> 2u) * 4 + 0)))) >> 9u) & 511u) * 136u) + 96u), 2147483584u) >> 2u) * 4 + 0)));
    precise float _5184 = _5149 * _5160;
    float _5188 = ((_5149 == 0.0f) || (_5160 == 0.0f)) ? 0.0f : _5184;
    precise float _5189 = _5183 * _5159;
    float _5193 = ((_5183 == 0.0f) || (_5159 == 0.0f)) ? 0.0f : _5189;
    uint _5194 = asuint(_5193);
    float _5201 = (((1008981770u | _5194) & 2147483647u) == 0u) ? asfloat(1008981770u & _5194) : max(0.00999999977648258209228515625f, _5193);
    precise float _5202 = _5188 * _5201;
    float _5206 = ((_5188 == 0.0f) || (_5201 == 0.0f)) ? 0.0f : _5202;
    float _5211 = ((asuint(_5206) & 2147483647u) == 0u) ? 0.0f : max(0.0f, _5206);
    precise float _5212 = _5211 * _5170;
    float _5221 = WaveActiveMin(asfloat((((-1000.0f) < _5149) || ((-1000.0f) > _5149)) ? asuint(((_5211 == 0.0f) || (_5170 == 0.0f)) ? 0.0f : _5212) : 1176256512u));
    uint _5261;
    if ((_190 >> 31u) == 0u)
    {
        uint _5238 = min(asuint(asfloat(_47.Load<uint>((_133 >> 2u) * 4 + 0))), 999999u);
        _5261 = ((!(4.0f < asfloat(((10000.0f < _5221) || (10000.0f > _5221)) ? asuint(float(uint(_5221))) : 0u))) || (((asuint(asfloat(heap_srv_raw(_5238).Load<uint>(shifted(_5238, (min((_233 + 140u), 2147483584u) >> 2u) * 4 + 0)))) >> 1u) & 1u) != 0u)) ? 4294967295u : 0u;
    }
    else
    {
        _5261 = 4294967295u;
    }
    // Every pixel of the tile has one lane that stores it.
    g_depth[_94 + (_241 << 3u)] = traced_depth;
    g_depth[_94 + ((1u ^ _241) << 3u)] = 0u;
    const uint state = asuint(table_cbv(asuint(asfloat(_47.Load<uint>((_5120 >> 2u) * 4 + 0))), 8u)).z;
    const bool pairs = (state & 1u) != 0u; // the atlas keeps two pixels of four bits in a byte
    const float steps = pairs ? 15.0f : 255.0f;
    const float base = asfloat(_5112);
    precise float _5275 = asfloat(_5110) + base;
    const float light = clamp(_5275, 0.0f, 1.0f);
    const bool flat = WaveActiveMin(light) == WaveActiveMax(light);
    const float sum = WaveActiveSum(light);
    precise float _5311 = light * light;
    const float squares = WaveActiveSum(_5311);
    // The tile's first lane decides for the tile: an entry of 256 and more is a place in the atlas, less is the
    // light of the whole tile.
    if (_189)
    {
        const bool unfiltered = 4294967295u == _5261;
        const uint counters = min(asuint(asfloat(_47.Load<uint>(((_96 + 160u) >> 5u) << 2u))), 999999u);
        const uint _5324 = min(asuint(asfloat(_47.Load<uint>(((_96 + 64u) >> 5u) << 2u))), 999999u);
        const uint _5326 = (asuint(asfloat(heap_srv_raw(_5138).Load<uint>(shifted(_5138, (min((_233 + 84u), 2147483584u) >> 2u) * 4 + 0)))) & 511u) << 3u;
        const int2 corner = asint(heap_srv_raw(_5324).Load2(shifted(_5324, (min(_5326, 2147483584u) >> 2u) * 4 + 0)));
        const uint2 tile = uint2(corner / 8) + uint2(_225, _229);
        uint entry = _191;
        uint record = 0u; // the filter's record of the tile: its first word, 0 for none
        if (255u < _191)
        {
            record = unfiltered ? 0u : ((((tile.y & 1023u) | 2048u) << 14u) | (tile.x & 16383u));
        }
        else
        {
            precise float mean = 0.03125f * sum;
            precise float _5384 = mean * mean;
            precise float _5385 = (-0.0f) - _5384;
            precise float _5386 = squares * 0.03125f;
            precise float _5387 = _5386 + _5385;
            uint place = 4294967295u;
            if (!flat && heap_rwbuf(counters)[3u].x < _5387)
            {
                heap_uav_raw(counters).InterlockedAdd(shifted(counters, 0u), 1u, place);
                if (asuint(table_cbv(asuint(asfloat(_47.Load<uint>((_5120 >> 2u) * 4 + 0))), 5u)).y > place)
                {
                    uint before;
                    heap_uav_raw(counters).InterlockedMax(shifted(counters, 4u), place, before);
                    record = unfiltered ? 0u : ((((tile.y << 14u) & 16760832u) | (tile.x & 16383u)) | 33554432u);
                }
                else
                {
                    place = 4294967295u;
                }
            }
            uint kept;
            if (place != 4294967295u)
            {
                entry = 256u + place;
                kept = entry;
            }
            else
            {
                precise float _5520 = mean * steps;
                precise float _5521 = _5520 + 0.5f;
                entry = uint(_5521);
                precise float _5531 = 1.0f / steps;
                const float now = float(entry);
                const float old = float(_191);
                precise float _5547 = now * _5531;
                precise float _5552 = old * _5531;
                const uint _5557 = (asuint(asfloat(heap_srv_raw(_5138).Load<uint>(shifted(_5138, ((_233 + 16u) >> 2u) * 4 + 0)))) >> 9u) & 511u;
                float _5596 = 1.0f;
                if (_5557 != 511u)
                {
                    precise float _5573 = 1.0f - asfloat(heap_srv_raw(_5177).Load<uint>(shifted(_5177, (min(((_5557 * 136u) + 104u), 2147483584u) >> 2u) * 4 + 0)));
                    precise float _5574 = _5573 * 2.0f;
                    _5596 = clamp(_5574, 0.0f, 1.0f);
                }
                precise float _5579 = (-1.0f) + _5547;
                precise float _5593 = 0.0039215688593685626983642578125f * _5579;
                precise float _5597 = _5593 * _5596;
                const float _5605 = mad(_5597, float((asuint(asfloat(heap_srv_raw(_5138).Load<uint>(shifted(_5138, (min((_233 + 96u), 2147483584u) >> 2u) * 4 + 0)))) >> 24u) & 255u), 1.0f);
                precise float _5606 = _5552 * _5605;
                kept = uint(mad(steps, _5606, 0.5f));
            }
            heap_rwtex2d(min(asuint(asfloat(_47.Load<uint>(((_96 + 384u) >> 5u) << 2u))), 999999u))[tile] = asfloat(kept).xxxx;
        }
        if (record != 0u)
        {
            uint at;
            heap_uav_raw(counters).InterlockedAdd(shifted(counters, 16u), 1u, at);
            const uint records = min(asuint(asfloat(_47.Load<uint>(((_96 + 192u) >> 5u) << 2u))), 999999u);
            heap_uav_raw(records).Store3(shifted(records, min(at * 12u, 2147483584u)), uint3(record, (_229 << 16u) | _225, 0u));
        }
        g_entry = entry;
    }
    // Every lane meets here: the entry and the depths are written above and read below.
    GroupMemoryBarrierWithGroupSync();
    const uint entry = g_entry;
    if (256u > entry)
    {
        return;
    }
    // The pixel beside the traced one takes the part of light of the traced pixels around it that lie at its depth.
    const uint beside = 1u ^ _241;
    const float near_z = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (_361 >> 2u) * 4 + 0)));
    precise float _5886 = asfloat(heap_srv_raw(_317).Load<uint>(shifted(_317, (_366 >> 2u) * 4 + 0))) + 1.0f;
    precise float _5923 = _5886 - heap_tex2d(min(asuint(asfloat(_47.Load<uint>((_138 >> 2u) * 4 + 0))), 999999u)).Load(int3(uint2(_230 + beside, _232), 0u)).x;
    precise float _5926 = 1.0f / _5923;
    precise float _5927 = near_z * _5926;
    precise float _5936 = (-0.0f) - (((near_z == 0.0f) || (_5926 == 0.0f)) ? 0.0f : _5927);
    const int2 at = int2(beside, _94);
    const float4 around = float4(tile_depth(at.x, min(at.y + 1, 7)), tile_depth(at.x, at.y - 1), tile_depth(at.x - 1, at.y), tile_depth(min(at.x + 1, 7), at.y));
    precise float4 _5910 = 1.0f / abs(around);
    const bool4 far_off = 0.02500000037252902984619140625f < abs(mad(_5936.xxxx, _5910, 1.0f));
    const float weight = float(countbits((far_off.x ? 0u : 1u) | (far_off.y ? 0u : 2u) | (far_off.z ? 0u : 4u) | (far_off.w ? 0u : 8u)));
    float share = light;
    if (0.0f < weight)
    {
        const float lit = float(countbits((!far_off.x && 0.0f < around.x ? 1u : 0u) | (!far_off.y && 0.0f < around.y ? 2u : 0u) | (!far_off.z && 0.0f < around.z ? 4u : 0u) | (!far_off.w && 0.0f < around.w ? 8u : 0u)));
        precise float _5968 = 1.0f / weight;
        precise float _5988 = _5968 * lit;
        share = _5988;
    }
    precise float _5996 = share + base;
    const float filled = clamp(_5996, 0.0f, 1.0f);
    // The tile's place in the atlas: rows of tiles, each 8 pixels high and 4 or 8 bytes wide.
    const uint row = asuint(table_cbv(asuint(asfloat(_47.Load<uint>((_5120 >> 2u) * 4 + 0))), 5u)).x;
    const uint across = pairs ? 4u : 8u;
    const uint place = entry - 256u;
    const uint down = quotient(place, row);
    const uint2 texel = uint2(across * (place - down * row), (down << 3u) + _94);
    const uint atlas = min(asuint(asfloat(_47.Load<uint>(((_96 + 320u) >> 5u) << 2u))), 999999u);
    if (!pairs)
    {
        heap_rwtex2d(atlas)[texel + uint2(beside, 0u)] = asfloat(uint(mad(255.0f, filled, 0.5f))).xxxx;
        heap_rwtex2d(atlas)[texel + uint2(_241, 0u)] = asfloat(uint(mad(255.0f, light, 0.5f))).xxxx;
        return;
    }
    // What the tile held before: one light for the whole tile, or two pixels of four bits.
    precise float _5711 = 1.0f / steps;
    precise float _5724 = float(_191) * _5711;
    float2 old = _5724.xx;
    if (_191 >= 256u)
    {
        const uint old_place = _191 - 256u;
        const uint old_down = quotient(old_place, row);
        const uint word = asuint(heap_rwtex2d(atlas)[uint2(across * (old_place - old_down * row) + _91, (old_down << 3u) + _94)].x);
        precise float2 _5785 = 0.066666670143604278564453125f * float2(15u & word, (word >> 4u) & 15u);
        old = _5785;
    }
    const uint _6021 = (asuint(asfloat(heap_srv_raw(_5138).Load<uint>(shifted(_5138, ((_233 + 16u) >> 2u) * 4 + 0)))) >> 9u) & 511u;
    float _6079 = asfloat(998277249u);
    if (_6021 != 511u)
    {
        precise float _6037 = 1.0f - asfloat(heap_srv_raw(_5177).Load<uint>(shifted(_5177, (min(((_6021 * 136u) + 104u), 2147483584u) >> 2u) * 4 + 0)));
        precise float _6038 = _6037 * 2.0f;
        precise float _6040 = 0.0039215688593685626983642578125f * clamp(_6038, 0.0f, 1.0f);
        _6079 = _6040;
    }
    precise float _6080 = _6079 * float((asuint(asfloat(heap_srv_raw(_5138).Load<uint>(shifted(_5138, (min((_233 + 96u), 2147483584u) >> 2u) * 4 + 0)))) >> 24u) & 255u);
    // x the pixel of the lower four bits, y the one beside it.
    precise float2 _6047 = (-1.0f) + ((0u != _239) ? float2(filled, light) : float2(light, filled));
    const float2 _6085 = mad(_6080.xx, _6047, 1.0f);
    precise float2 _6088 = _6085 * old;
    const uint2 four = uint2(mad(15.0f, clamp(_6088, 0.0f, 1.0f), 0.5f));
    const float4 both = asfloat((four.y << 4u) | four.x).xxxx;
    const uint second = min(asuint(asfloat(_47.Load<uint>(((_96 + 352u) >> 5u) << 2u))), 999999u);
    heap_rwtex2d(atlas)[texel + uint2(_91, 0u)] = both;
    heap_rwtex2d(second)[texel + uint2(_91, 0u)] = both;
}

[WaveSize(32)]
[numthreads(32, 1, 1)]
void main(SPIRV_Cross_Input stage_input)
{
    gl_WorkGroupID = stage_input.gl_WorkGroupID;
    gl_LocalInvocationIndex = stage_input.gl_LocalInvocationIndex;
    comp_main();
}
