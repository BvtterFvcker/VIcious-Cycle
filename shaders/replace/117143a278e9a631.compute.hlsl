// 117143a278e9a631, compute: the title's screen-space bent cones (CS_ScreenSpaceBentConesCheckerboard), with
// ray-traced contact occlusion on top of the title's own: ray-traced ambient occlusion. Used only with
// VICIOUS_AO=rt (the launcher's ambient occlusion choice, 117143a278e9a631.compute.views `when`); otherwise
// the translation runs.
//
// Made from the layer's translation turned into HLSL (dxil-spirv, then SPIRV-Cross; README "From a
// translation"), translated with this host's view-heap limits (null slot 999999, title slots to 606782, the
// heap view at 606783), with its bindings restored as the translation makes them: heap views through
// ResourceDescriptorHeap typed as the translation's handles, the table lists t252 space1, the slot shifts
// t253 space1, user data b0 space0 (8 dwords), the immediate samplers s0 and s1 space0. Its legacy multiplies
// are plain where neither operand can be infinite or NaN (87 of 216 sites), as in the other rewrites.
//
// What the program does, and what changed:
//
// - Each thread works out one pixel of a checkerboard (the even pixel of its pair on even rows, the odd one on
//   odd rows) and fills the other from its neighbours by depth (the second half, unchanged). Per pixel it
//   writes a vector of the world's axes, from the camera: the direction the pixel is open to (the bent
//   normal) scaled by how open it is (visibility 0.01 to 1), to the R10G10B10A2 target the title's lighting
//   reads, and per 8x8 tile its classification. Pixels of the sky and those the tile flags leave out get 0.
// - The title's estimate, kept whole: one slice of horizons per pixel, four depth samples a side, at a
//   direction from the blue noise it reads per pixel and frame; its bent normal (the direction) is written
//   as it is. On top, what the depth buffer cannot show (contact under cars and wheels, at feet, in tight
//   corners, things at the screen's edge or behind others): two short rays per pixel from the pixel's
//   position (the camera's ray to it times its depth, through the view-to-world rotation the title's own
//   bent normal goes through: the title's structures are built around the camera), lifted off the surface
//   along the g-buffer's normal, cosine-distributed about that normal, each turned by the same blue noise
//   (new each frame: the title's temporal filter evens them out), as long as the title's occlusion radius
//   at that depth up to CONTACT_RANGE. A ray that hits counts t / length open, one that misses counts open;
//   their mean, at CONTACT_STRENGTH, scales the title's visibility: never brighter than the title's, open
//   ground exactly as the title's.
// - The structures: t248 and t249 space1 are the title's two (the world's and the near one), taken from the
//   ray-traced visibility pass 6d7fe7745ab9c6d8 (views 0 and 1), which runs before this one each frame
//   (README "Ray tracing", `from`); with the instance masks the title's ray-traced shadows give each
//   (0x40 the world's, 0x80 the near one's), opaque, first hit, back faces culled.
//
// Every other name is a number of the decompile. VICIOUS_SHADER_REPLACE_OFF=117143a278e9a631 runs the
// translation even with VICIOUS_AO=rt.

ByteAddressBuffer table_lists : register(t252, space1);
ByteAddressBuffer view_shifts : register(t253, space1);
cbuffer UserData : register(b0, space0)
{
    float4 user_m0[2] : packoffset(c0);
};
SamplerState s0 : register(s0, space0);
SamplerState s1 : register(s1, space0);

// The views the code takes from the view heap by index, typed as the translation's handles.
Buffer<float4> heap_Buffer_float4(uint i) { Buffer<float4> r = ResourceDescriptorHeap[i]; return r; }
ByteAddressBuffer heap_ByteAddressBuffer(uint i) { ByteAddressBuffer r = ResourceDescriptorHeap[i]; return r; }
RWTexture2D<float4> heap_RWTexture2D_float4(uint i) { RWTexture2D<float4> r = ResourceDescriptorHeap[i]; return r; }
Texture2D<float4> heap_Texture2D_float4(uint i) { Texture2D<float4> r = ResourceDescriptorHeap[i]; return r; }

static uint _283;

// The title's ray-tracing structures, from 6d7fe7745ab9c6d8's views 0 (the world's) and 1 (the near one).
RaytracingAccelerationStructure rt_world : register(t248, space1);
RaytracingAccelerationStructure rt_near : register(t249, space1);

// The distance along `d` (unit) from `o` to the first surface either structure holds within `tmax`, or tmax.
float ray_hit(float3 o, float3 d, float tmax)
{
    RayDesc r;
    r.Origin = o;
    r.Direction = d;
    r.TMin = 0.0f;
    r.TMax = tmax;
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES |
             RAY_FLAG_CULL_BACK_FACING_TRIANGLES> q;
    q.TraceRayInline(rt_world, RAY_FLAG_NONE, 0x40u, r);
    q.Proceed();
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) return q.CommittedRayT();
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES |
             RAY_FLAG_CULL_BACK_FACING_TRIANGLES> n;
    n.TraceRayInline(rt_near, RAY_FLAG_NONE, 0x80u, r);
    n.Proceed();
    if (n.CommittedStatus() == COMMITTED_TRIANGLE_HIT) return n.CommittedRayT();
    return tmax;
}

// The longest contact ray (world units, metres) and how much of the rays' occlusion is applied.
static const float CONTACT_RANGE = 1.0f;
static const float CONTACT_STRENGTH = 0.6f;

// How open the point at `p` with normal `nrm` (unit) is to contact range (0 to 1), from two rays as long as
// the occlusion radius `radius` up to CONTACT_RANGE, blue noise `noise` (two bytes); `depth` the pixel's depth.
float contact_open(float3 p, float3 nrm, float radius, float depth, uint noise)
{
    // An orthonormal frame about the normal (branchless, any normal).
    const float sgn = nrm.z >= 0.0f ? 1.0f : -1.0f;
    const float a = -1.0f / (sgn + nrm.z);
    const float b = nrm.x * nrm.y * a;
    const float3 t1 = float3(1.0f + sgn * nrm.x * nrm.x * a, sgn * b, -sgn * nrm.x);
    const float3 t2 = float3(b, sgn + nrm.y * nrm.y * a, -nrm.y);
    const float3 o = p + nrm * (0.03f + 0.002f * depth);
    const float r = clamp(radius, 0.05f, CONTACT_RANGE);
    const float n0 = (float(noise & 255u) + 0.5f) / 256.0f;
    const float n1 = (float((noise >> 8) & 255u) + 0.5f) / 256.0f;
    float open = 0.0f;
    [unroll] for (uint i = 0; i < 2; i++) {
        // Two strata of the azimuth, the elevation's from the second noise byte by the golden ratio.
        const float u = (float(i) + n0) * 0.5f;
        const float v = frac(n1 + 0.618034f * float(i));
        const float phi = 6.2831853f * u;
        const float s = sqrt(v), c = sqrt(1.0f - v);
        const float3 d = normalize(t1 * (cos(phi) * s) + t2 * (sin(phi) * s) + nrm * c);
        open += min(ray_hit(o, d, r) / r, 1.0f);
    }
    return open * 0.5f;
}


static uint3 gl_WorkGroupID;
static uint3 gl_LocalInvocationID;
struct SPIRV_Cross_Input
{
    uint3 gl_WorkGroupID : SV_GroupID;
    uint3 gl_LocalInvocationID : SV_GroupThreadID;
};

groupshared uint _46[384];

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

void comp_main()
{
    uint4 _72 = asuint(user_m0[1u]);
    uint _73 = _72.y;
    uint _76 = (gl_WorkGroupID.x << 3u) + gl_LocalInvocationID.x;
    uint _78 = (gl_WorkGroupID.y << 3u) + gl_LocalInvocationID.y;
    uint _79 = _76 << 1u;
    float _80 = float(_78);
    uint _82 = (_78 & 1u) | _79;
    float _83 = float(_82);
    uint _103 = asuint(asfloat(table_lists.Load<uint>((min((((_73 + 288u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _107 = (_103 >> 31u) != 0u;
    uint _112 = _107 ? (_103 << 4u) : 0u;
    uint _113 = min((_107 ? 606783u : _103), 999999u);
    uint _120 = min((_112 + 16u), 2147483584u) >> 2u;
    float4 _133 = asfloat(heap_ByteAddressBuffer(_113).Load4(_120 * 4 + 0));
    float _136 = _133.z;
    float _137 = _133.w;
    uint _147 = asuint(asfloat(table_lists.Load<uint>((min((((_73 + 32u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    bool _149 = (_147 >> 31u) != 0u;
    uint _152 = min((_149 ? 606783u : _147), 999999u);
    uint _168 = _149 ? (_147 << 4u) : asuint(asfloat(view_shifts.Load<uint>((min((min(_147, 2097151u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
    uint _169 = 8u + _168;
    float _177 = asfloat(heap_ByteAddressBuffer(_152).Load<uint>((min(((_169 < _168) ? 8u : _169), 2147483584u) >> 2u) * 4 + 0));
    uint _178 = 12u + _168;
    uint _187 = 68u + _168;
    float _195 = asfloat(heap_ByteAddressBuffer(_152).Load<uint>((min(((_187 < _168) ? 68u : _187), 2147483584u) >> 2u) * 4 + 0));
    uint _196 = 72u + _168;
    precise float _205 = _136 * _83;
    precise float _206 = _137 * _80;
    precise float _207 = _195 * _205;
    precise float _208 = asfloat(heap_ByteAddressBuffer(_152).Load<uint>((min(((_196 < _168) ? 72u : _196), 2147483584u) >> 2u) * 4 + 0)) * _206;
    uint _209 = uint(_207);
    uint _210 = uint(_208);
    precise float _211 = asfloat(heap_ByteAddressBuffer(_152).Load<uint>((min(((_178 < _168) ? 12u : _178), 2147483584u) >> 2u) * 4 + 0)) + 1.0f;
    uint _214 = 1u ^ _82;
    uint _215 = _72.x;
    uint _226 = min(asuint(asfloat(table_lists.Load<uint>((min((((_215 + 3008u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
    uint _234 = WaveReadLaneFirst(asuint(_211));
    float _235 = asfloat(_234);
    float _236 = abs(heap_Texture2D_float4(_226).Load(int3(uint2(_209, _210), 0u)).x);
    precise float _237 = _235 - _236;
    precise float _238 = 1.0f / _237;
    uint _241 = (gl_LocalInvocationID.y + (gl_LocalInvocationID.x << 3u)) << 4u;
    precise float _242 = _177 * _238;
    bool _243 = _177 == 0.0f;
    float _247 = (_243 || (_238 == 0.0f)) ? 0.0f : _242;
    uint _248 = asuint(_247);
    uint _249 = _241 >> 2u;
    _46[_249] = 0u;
    uint _253 = (_241 + 4u) >> 2u;
    _46[_253] = 0u;
    uint _256 = (_241 + 8u) >> 2u;
    _46[_256] = 0u;
    uint _259 = (_241 + 12u) >> 2u;
    _46[_259] = 0u;
    uint _321;
    if (_236 != 0.0f)
    {
        uint _271 = asuint(asfloat(table_lists.Load<uint>((min((((_215 + 3936u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _273 = (_271 >> 31u) != 0u;
        uint _277 = min((_273 ? 606783u : _271), 999999u);
        uint _282 = min(((_273 ? (_271 << 4u) : 0u) + 2512u), 2147483584u) >> 2u;
        float4 _291 = asfloat(uint4(_283, _283, heap_ByteAddressBuffer(_277).Load<uint>((_282 + 2u) * 4 + 0), heap_ByteAddressBuffer(_277).Load<uint>((_282 + 3u) * 4 + 0)));
        uint _3440;
        if ((asuint(_291.w) == 0u) || (asuint(_291.z) == 0u))
        {
            _3440 = 0u;
        }
        else
        {
            _3440 = (0u != asuint(heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_215 + 1792u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).Load(int3(uint2(_209 >> 4u, _210 >> 4u), 0u)).x)) ? 4294967295u : 0u;
        }
        _321 = _3440;
    }
    else
    {
        _321 = 4294967295u;
    }
    bool _322 = 4294967295u == _321;
    uint _2327;
    uint _2328;
    uint _2329;
    if (_322)
    {
        _2327 = 0u;
        _2328 = 0u;
        _2329 = 0u;
    }
    else
    {
        precise float _323 = 0.0199999995529651641845703125f * _247;
        bool _325 = _247 == 0.0f;
        float _326 = _323;
        uint _344 = min((_112 + 192u), 2147483584u) >> 2u;
        float4 _355 = asfloat(uint4(_283, heap_ByteAddressBuffer(_113).Load<uint>((_344 + 1u) * 4 + 0), heap_ByteAddressBuffer(_113).Load<uint>((_344 + 2u) * 4 + 0), heap_ByteAddressBuffer(_113).Load<uint>((_344 + 3u) * 4 + 0)));
        float _356 = _355.y;
        float _367 = asfloat(heap_ByteAddressBuffer(_113).Load<uint>((min((_112 + 208u), 2147483584u) >> 2u) * 4 + 0));
        uint _371 = 1092616192u | asuint(_326);
        float _377 = ((_371 & 2147483647u) == 0u) ? asfloat(_371) : min(10.0f, _326);
        precise float _378 = 1.0f / _247;
        precise float _379 = 0.5f + _83;
        precise float _381 = 0.5f + _80;
        precise float _382 = 1.44269502162933349609375f * _377;
        float _386 = exp2(_382);
        float _387 = exp2(mad(-1.44269502162933349609375f, _377, 0.0f));
        precise float _392 = _386 + _387;
        precise float _393 = _386 - _387;
        precise float _394 = 1.0f / _392;
        precise float _395 = _393 * _394;
        float _396 = clamp(_395, 0.0f, 1.0f);
        precise float _397 = _396 * _396;
        uint _413 = asuint(asfloat(table_lists.Load<uint>((min((((_73 + 256u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0)));
        bool _415 = (_413 >> 31u) != 0u;
        uint _418 = _415 ? (_413 << 4u) : 0u;
        uint _419 = min((_415 ? 606783u : _413), 999999u);
        uint _424 = min((_418 + 160u), 2147483584u) >> 2u;
        float3 _434 = asfloat(heap_ByteAddressBuffer(_419).Load3(_424 * 4 + 0));
        float _435 = _434.x;
        float4 _451 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_73 + 96u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).Load(int3(uint2(_82, _78), 0u));
        float _453 = _451.x;
        float _454 = _451.y;
        float _455 = _451.z;
        float _456 = _451.w;
        uint _475 = asuint(heap_Buffer_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_215 + 1536u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).Load(min((((127u & _82) | (16256u & (_78 << 7u))) | ((asuint(asfloat(uint3(_283, _283, heap_ByteAddressBuffer(_113).Load<uint>(((min((_112 + 32u), 2147483584u) >> 2u) + 2u) * 4 + 0))).z) << 14u) & 114688u)), 134217727u)).x);
        uint _479 = min((_418 + 128u), 2147483584u) >> 2u;
        float3 _489 = asfloat(heap_ByteAddressBuffer(_419).Load3(_479 * 4 + 0));
        float _490 = _489.x;
        uint _496 = min((_418 + 144u), 2147483584u) >> 2u;
        float3 _506 = asfloat(heap_ByteAddressBuffer(_419).Load3(_496 * 4 + 0));
        float _507 = _506.x;
        uint _529 = min(_418, 2147483584u) >> 2u;
        float3 _539 = asfloat(heap_ByteAddressBuffer(_419).Load3(_529 * 4 + 0));
        float _541 = _539.y;
        uint _545 = min((_418 + 16u), 2147483584u) >> 2u;
        float3 _555 = asfloat(heap_ByteAddressBuffer(_419).Load3(_545 * 4 + 0));
        float _557 = _555.y;
        precise float _559 = 1.0f / asfloat(uint2(_283, heap_ByteAddressBuffer(_419).Load<uint>(((min((_418 + 80u), 2147483584u) >> 2u) + 1u) * 4 + 0))).y;
        precise float _561 = 1.0f / asfloat(heap_ByteAddressBuffer(_419).Load<uint>((min((_418 + 64u), 2147483584u) >> 2u) * 4 + 0));
        precise float _563 = _559 + _559;
        uint _565 = WaveReadLaneFirst(asuint(_559));
        precise float _566 = _561 + _561;
        uint _568 = WaveReadLaneFirst(asuint(_563));
        uint _569 = WaveReadLaneFirst(asuint(_566));
        precise float _570 = 255.0f * _454;
        precise float _574 = 255.0f * _453;
        precise float _577 = 255.0f * _456;
        precise float _580 = 255.0f * _455;
        uint _588 = (uint(_570) << 8u) | uint(_574);
        uint _590 = 7u & 31u;
        precise float _601 = float(spvBitfieldUExtract(uint(_577), _590, min((1u & 31u), (32u - _590))) & 255u) * 0.5f;
        uint _607 = 12u & 31u;
        float _611 = mad(0.0004884005174972116947174072265625f, float(4095u & _588), -1.0f);
        uint _616 = WaveReadLaneFirst(asuint(_561));
        precise float _618 = 1.0f - abs(_611);
        float _620 = mad(0.0004884005174972116947174072265625f, float(spvBitfieldUExtract((uint(_580) << 16u) | _588, _607, min((12u & 31u), (32u - _607)))), -1.0f);
        precise float _622 = _618 - abs(_620);
        precise float _624 = (-0.0f) - _622;
        uint _632 = asuint(clamp(((asuint(_624) & 2147483647u) == 0u) ? _624 : max(_624, _624), 0.0f, 1.0f));
        uint _633 = _632 ^ 2147483648u;
        uint _638 = min((_418 + 32u), 2147483584u) >> 2u;
        float3 _648 = asfloat(heap_ByteAddressBuffer(_419).Load3(_638 * 4 + 0));
        float _650 = _648.y;
        precise float _653 = asfloat((0.0f <= _620) ? _633 : _632) + _620;
        precise float _655 = _653 * _653;
        precise float _657 = asfloat((0.0f <= _611) ? _633 : _632) + _611;
        float _660 = rsqrt(mad(_622, _622, mad(_657, _657, _655)));
        precise float _661 = _657 * _660;
        bool _663 = _660 == 0.0f;
        float _665 = ((_657 == 0.0f) || _663) ? 0.0f : _661;
        precise float _666 = _653 * _660;
        float _669 = ((_653 == 0.0f) || _663) ? 0.0f : _666;
        precise float _673 = _660 * _622;
        float _676 = (_663 || (_622 == 0.0f)) ? 0.0f : _673;
        precise float _677 = _137 * _381;
        bool _678 = _137 == 0.0f;
        precise float _682 = _435 * _665;
        bool _684 = _665 == 0.0f;
        precise float _687 = _507 * _665;
        precise float _691 = _490 * _665;
        float _695 = asfloat(((0.0f < _601) || (0.0f > _601)) ? asuint(_355.w) : asuint(_355.z));
        precise float _696 = _356 * _695;
        float _700 = _696;
        float4 _710 = asfloat(uint4(_283, _283, _283, heap_ByteAddressBuffer(_113).Load<uint>(((min((_112 + 240u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
        float _711 = _710.w;
        float _715 = min(_700, 1.0f);
        float _726 = (((asuint(_700) & 2147483647u) > 2139095040u) || ((asuint(_367) & 2147483647u) > 2139095040u)) ? min(_715, _367) : max(_715, min(max(_700, 1.0f), _367));
        float _728 = mad(_506.z, _676, mad(_506.y, _669, _687));
        float _729 = mad(_489.z, _676, mad(_489.y, _669, _691));
        precise float _730 = (-0.0f) - _726;
        precise float _732 = _136 * _379;
        bool _733 = _136 == 0.0f;
        float _737 = asfloat(_568);
        precise float _739 = (-0.0f) - asfloat(_565);
        float _740 = mad(_737, _677, _739);
        float _741 = mad(_397, mad(_356, _695, _730), _726);
        precise float _744 = 0.5f + float((_475 >> 8u) & 255u);
        float _745 = asfloat(_569);
        precise float _747 = (-0.0f) - asfloat(_616);
        float _748 = mad(_732, _745, _747);
        precise float _749 = _740 * _247;
        float _752 = ((_740 == 0.0f) || _325) ? 0.0f : _749;
        precise float _753 = 0.5f + float(_475 & 255u);
        precise float _754 = _711 * _378;
        float _758 = ((_711 == 0.0f) || (_378 == 0.0f)) ? 0.0f : _754;
        float _763 = mad(0.0061359233222901821136474609375f, _753, 1.57079637050628662109375f);
        precise float _766 = _748 * _247;
        float _769 = ((_748 == 0.0f) || _325) ? 0.0f : _766;
        float _770 = frac(mad(0.00390625f, _744, 3.0f));
        float _774 = frac(mad(0.00390625f, _744, 1.0f));
        precise float _777 = ((_774 >= 1.0f) ? 0.999999940395355224609375f : _774) * 0.5f;
        precise float _778 = 0.15915493667125701904296875f * _763;
        precise float _782 = _769 * _769;
        precise float _785 = (-0.0f) - trunc(_778);
        float _786 = mad(_763, 0.15915493667125701904296875f, _785);
        precise float _787 = ((_770 >= 1.0f) ? 0.999999940395355224609375f : _770) + 1.0f;
        precise float _788 = _787 * 0.5f;
        precise float _789 = _777 * _777;
        precise float _790 = 0.0009765625f * _753;
        precise float _794 = (-0.0f) - _247;
        precise float _796 = _788 * _788;
        float _797 = mad(_789, _741, 1.2999999523162841796875f);
        float _800 = rsqrt(mad(_794, _794, mad(_752, _752, _782)));
        float _801 = mad(_796, _741, 1.2999999523162841796875f);
        precise float _802 = (-0.0f) - trunc(_790);
        float _803 = mad(0.0009765625f, _753, _802);
        precise float _806 = 0.00390625f * _744;
        precise float _810 = _803 - round(_803);
        float _812 = (_803 == 0.0f) ? _803 : _810;
        precise float _813 = _812 * 6.283185482025146484375f;
        float _816 = abs(_812);
        float _818 = (_816 == 0.5f) ? 0.0f : sin(_813);
        float _819 = frac(mad(0.00390625f, _744, 2.0f));
        float _822 = frac(_806);
        precise float _825 = ((_822 >= 1.0f) ? 0.999999940395355224609375f : _822) * 0.5f;
        precise float _826 = _794 * _800;
        bool _828 = _800 == 0.0f;
        bool _829 = (_794 == 0.0f) || _828;
        float _830 = _829 ? 0.0f : _826;
        float _834 = (_816 == 0.25f) ? 0.0f : cos(_813);
        precise float _835 = ((_819 >= 1.0f) ? 0.999999940395355224609375f : _819) + 1.0f;
        precise float _836 = _835 * 0.5f;
        precise float _837 = _825 * _825;
        precise float _838 = _818 * _830;
        bool _839 = _818 == 0.0f;
        bool _840 = _830 == 0.0f;
        float _842 = (_839 || _840) ? 0.0f : _838;
        precise float _843 = _836 * _836;
        float _844 = mad(_837, _741, 1.2999999523162841796875f);
        precise float _845 = _830 * _834;
        bool _846 = _834 == 0.0f;
        float _848 = (_840 || _846) ? 0.0f : _845;
        float _849 = mad(_843, _741, 1.2999999523162841796875f);
        precise float _850 = _844 * _818;
        bool _851 = _844 == 0.0f;
        precise float _854 = _844 * _834;
        precise float _858 = _786 - round(_786);
        float _860 = (_786 == 0.0f) ? _786 : _858;
        precise float _861 = _860 * 6.283185482025146484375f;
        float _863 = abs(_860);
        float _865 = (_863 == 0.5f) ? 0.0f : sin(_861);
        precise float _866 = _728 * _848;
        bool _867 = _728 == 0.0f;
        bool _868 = _848 == 0.0f;
        precise float _871 = _848 * _848;
        float _872 = round(_850);
        float _873 = round(_854);
        float _876 = (_863 == 0.25f) ? 0.0f : cos(_861);
        precise float _877 = _849 * _834;
        bool _878 = _849 == 0.0f;
        precise float _881 = _849 * _818;
        precise float _884 = _381 - _872;
        precise float _885 = _379 - _873;
        precise float _886 = _797 * _865;
        bool _887 = _797 == 0.0f;
        bool _888 = _865 == 0.0f;
        float _891 = round(_877);
        precise float _892 = _873 + _379;
        float _893 = round(_881);
        precise float _894 = _872 + _381;
        precise float _895 = _801 * _876;
        bool _896 = _801 == 0.0f;
        bool _897 = _876 == 0.0f;
        precise float _900 = _797 * _876;
        precise float _903 = _801 * _865;
        precise float _906 = _379 - _891;
        precise float _907 = _891 + _379;
        float _908 = round(_895);
        float _909 = round(_900);
        float _910 = round(_903);
        float _911 = round(_886);
        precise float _912 = _381 - _893;
        precise float _913 = _379 - _908;
        precise float _914 = _379 - _909;
        precise float _915 = _908 + _379;
        precise float _916 = _909 + _379;
        precise float _917 = (-0.0f) - _769;
        precise float _918 = _800 * _917;
        float _921 = (_828 || (_917 == 0.0f)) ? 0.0f : _918;
        precise float _922 = _381 - _910;
        precise float _923 = _381 - _911;
        precise float _924 = _893 + _381;
        precise float _925 = _910 + _381;
        precise float _926 = _911 + _381;
        precise float _927 = (-0.0f) - _752;
        precise float _928 = _800 * _927;
        float _931 = (_828 || (_927 == 0.0f)) ? 0.0f : _928;
        precise float _932 = _818 * _921;
        bool _933 = _921 == 0.0f;
        precise float _938 = _865 * _921;
        precise float _941 = _865 * _830;
        float _943 = (_888 || _840) ? 0.0f : _941;
        precise float _944 = (-0.0f) - ((_839 || _933) ? 0.0f : _932);
        float _945 = mad(_834, _931, _944);
        precise float _946 = _136 * _916;
        float _949 = _946;
        precise float _950 = _137 * _926;
        float _953 = _950;
        precise float _954 = (-0.0f) - ((_888 || _933) ? 0.0f : _938);
        float _955 = mad(_876, _931, _954);
        precise float _956 = _136 * _915;
        float _959 = _956;
        precise float _960 = (-0.0f) - mad(_434.z, _676, mad(_434.y, _669, _682));
        float _961 = mad(_960, _945, mad(_729, _842, (_867 || _868) ? 0.0f : _866));
        precise float _964 = _137 * _925;
        float _967 = _964;
        precise float _968 = _136 * _914;
        float _971 = _968;
        precise float _972 = _137 * _923;
        float _975 = _972;
        precise float _976 = _961 * _848;
        bool _977 = _961 == 0.0f;
        precise float _980 = _961 * _842;
        precise float _984 = _945 * _961;
        precise float _988 = _830 * _876;
        float _990 = (_840 || _897) ? 0.0f : _988;
        precise float _992 = _136 * _913;
        float _995 = _992;
        precise float _996 = _137 * _922;
        float _999 = _996;
        precise float _1000 = _136 * _885;
        float _1003 = _1000;
        precise float _1004 = _990 * _990;
        precise float _1005 = _728 * _990;
        bool _1006 = _990 == 0.0f;
        precise float _1011 = _137 * _884;
        float _1014 = _1011;
        precise float _1015 = _136 * _906;
        float _1018 = _1015;
        float _1021 = asfloat(1597463007u - uint(int(asuint(mad(_945, _945, mad(_842, _842, _871)))) >> int(1u)));
        precise float _1022 = (-0.0f) - ((_977 || (_842 == 0.0f)) ? 0.0f : _980);
        float _1023 = mad(_1021, _1022, _729);
        precise float _1024 = _137 * _912;
        float _1027 = _1024;
        precise float _1028 = _136 * _892;
        float _1031 = _1028;
        float _1034 = mad(_960, _955, mad(_729, _943, (_867 || _1006) ? 0.0f : _1005));
        precise float _1035 = _137 * _894;
        float _1038 = _1035;
        precise float _1039 = _136 * _907;
        float _1042 = _1039;
        precise float _1043 = _137 * _924;
        float _1046 = _1043;
        precise float _1048 = _1034 * _990;
        bool _1049 = _1034 == 0.0f;
        precise float _1052 = _1034 * _943;
        precise float _1056 = _955 * _1034;
        precise float _1060 = _800 * _794;
        precise float _1062 = (_829 ? 0.0f : _1060) + 1.0f;
        float _1064 = asfloat(1597463007u - uint(int(asuint(mad(_955, _955, mad(_943, _943, _1004)))) >> int(1u)));
        precise float _1065 = (-0.0f) - _728;
        float _1066 = mad((_1049 || _1006) ? 0.0f : _1048, _1064, _1065);
        float _1067 = mad((_977 || _868) ? 0.0f : _976, _1021, _1065);
        uint _1077 = min(asuint(asfloat(table_lists.Load<uint>((min((((_73 + 160u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
        precise float _1090 = (-0.0f) - ((_1049 || (_943 == 0.0f)) ? 0.0f : _1052);
        float _1091 = mad(_1090, _1064, _729);
        precise float _1092 = (-0.0f) - (((_955 == 0.0f) || _1049) ? 0.0f : _1056);
        float _1093 = mad(_1092, _1064, _960);
        precise float _1094 = (-0.0f) - (((_945 == 0.0f) || _977) ? 0.0f : _984);
        float _1095 = mad(_1094, _1021, _960);
        precise float _1098 = _865 * _931;
        bool _1099 = _931 == 0.0f;
        precise float _1102 = _1066 * _931;
        bool _1103 = _1066 == 0.0f;
        float _1106 = mad(_876, _921, (_888 || _1099) ? 0.0f : _1098);
        precise float _1108 = (-0.0f) - _1106;
        float _1109 = mad(_931, _1108, _865);
        float _1110 = mad(_1093, _830, mad(_1091, _921, (_1103 || _1099) ? 0.0f : _1102));
        precise float _1111 = _235 - heap_Texture2D_float4(_1077).SampleLevel(s0, float2(_949, _953), 0.0f).x;
        precise float _1112 = 1.0f / _1111;
        precise float _1113 = _177 * _1112;
        float _1116 = (_243 || (_1112 == 0.0f)) ? 0.0f : _1113;
        float _1117 = mad(_177, _1112, _794);
        float _1118 = mad(mad(_737, _953, _739), _1116, _927);
        float _1119 = mad(mad(_745, _949, _747), _1116, _917);
        precise float _1125 = _1118 * _1118;
        precise float _1126 = _1118 * _931;
        float _1134 = mad(_1117, _830, mad(_1119, _921, ((_1118 == 0.0f) || _1099) ? 0.0f : _1126));
        float _1135 = abs(_1117);
        precise float _1136 = _1135 * _758;
        bool _1138 = _758 == 0.0f;
        float _1140 = ((_1135 == 0.0f) || _1138) ? 0.0f : _1136;
        precise float _1142 = _1140 * _1140;
        precise float _1145 = _235 - heap_Texture2D_float4(_1077).SampleLevel(s0, float2(_959, _967), 0.0f).x;
        precise float _1146 = 1.0f / _1145;
        precise float _1147 = _177 * _1146;
        float _1150 = (_243 || (_1146 == 0.0f)) ? 0.0f : _1147;
        float _1151 = mad(_177, _1146, _794);
        float _1152 = mad(mad(_737, _967, _739), _1150, _927);
        float _1153 = mad(mad(_745, _959, _747), _1150, _917);
        precise float _1154 = _1152 * _1152;
        precise float _1155 = _1152 * _931;
        float _1163 = mad(_1151, _830, mad(_1153, _921, ((_1152 == 0.0f) || _1099) ? 0.0f : _1155));
        float _1164 = abs(_1151);
        precise float _1165 = _1164 * _758;
        float _1168 = ((_1164 == 0.0f) || _1138) ? 0.0f : _1165;
        precise float _1170 = _1066 * _1066;
        precise float _1171 = _1109 * _1066;
        precise float _1176 = _1168 * _1168;
        precise float _1181 = _830 * _1106;
        float _1185 = mad(_1093, _1093, mad(_1091, _1091, _1170));
        precise float _1186 = (-0.0f) - ((_840 || (_1106 == 0.0f)) ? 0.0f : _1181);
        float _1187 = mad(_1186, _1093, mad(mad(_921, _1108, _876), _1091, ((_1109 == 0.0f) || _1103) ? 0.0f : _1171));
        float _1189 = rsqrt(_1185);
        float _1190 = sqrt(_1185);
        precise float _1191 = _1110 * _1189;
        float _1196 = clamp(((_1110 == 0.0f) || (_1189 == 0.0f)) ? 0.0f : _1191, 0.0f, 1.0f);
        float _1197 = abs(_1196);
        precise float _1198 = 1.0f - _1197;
        float _1203 = sqrt(_1198);
        float _1206 = mad(_1197, mad(_1197, mad(-0.0187292993068695068359375f, _1197, 0.074261002242565155029296875f), -0.212114393711090087890625f), 1.570728778839111328125f);
        precise float _1208 = _1203 * _1206;
        precise float _1210 = (-0.0f) - _1203;
        float _1222 = asfloat(((0.0f < _1187) || (0.0f > _1187)) ? (1065353216u | (2147483648u & asuint(_1187))) : 0u);
        float _1223 = asfloat((!(0.0f <= _1196)) ? asuint(mad(_1210, _1206, 3.1415927410125732421875f)) : asuint(_1208));
        float _1224 = mad(_1222, _1223, 1.57079637050628662109375f);
        precise float _1225 = 0.15915493667125701904296875f * _1224;
        precise float _1229 = (-0.0f) - trunc(_1225);
        float _1230 = mad(_1224, 0.15915493667125701904296875f, _1229);
        float _1231 = asfloat(1597463007u - uint(int(asuint(mad(_1117, _1117, mad(_1119, _1119, _1125)))) >> int(1u)));
        precise float _1232 = _1231 * _1134;
        precise float _1238 = _1230 - round(_1230);
        float _1240 = (_1230 == 0.0f) ? _1230 : _1238;
        precise float _1241 = _1240 * 6.283185482025146484375f;
        float _1245 = (abs(_1240) == 0.25f) ? 0.0f : cos(_1241);
        precise float _1246 = (-0.0f) - _1231;
        float _1248 = asfloat(1597463007u - uint(int(asuint(mad(_1151, _1151, mad(_1153, _1153, _1154)))) >> int(1u)));
        precise float _1249 = (-0.0f) - _1248;
        float _1251 = mad(mad(_1134, _1246, _1245), clamp(_1142, 0.0f, 1.0f), ((_1231 == 0.0f) || (_1134 == 0.0f)) ? 0.0f : _1232);
        uint _1252 = asuint(_1251);
        float _1253 = mad(_1222, _1223, -1.57079637050628662109375f);
        precise float _1255 = 0.15915493667125701904296875f * _1253;
        precise float _1259 = (-0.0f) - trunc(_1255);
        float _1260 = mad(_1253, 0.15915493667125701904296875f, _1259);
        precise float _1261 = _1248 * _1163;
        precise float _1266 = (-0.0f) - _1222;
        precise float _1269 = _1260 - round(_1260);
        float _1271 = (_1260 == 0.0f) ? _1260 : _1269;
        precise float _1272 = _1271 * 6.283185482025146484375f;
        float _1276 = (abs(_1271) == 0.25f) ? 0.0f : cos(_1272);
        float _1277 = mad(mad(_1249, _1163, _1245), clamp(_1176, 0.0f, 1.0f), ((_1248 == 0.0f) || (_1163 == 0.0f)) ? 0.0f : _1261);
        uint _1278 = asuint(_1277);
        float _1286 = (((_1252 | 3212836864u) & 2147483647u) == 0u) ? asfloat(_1252 & 3212836864u) : max(_1251, -1.0f);
        uint _1288 = asuint(_1286);
        float _1294 = (((_1288 | _1278) & 2147483647u) == 0u) ? asfloat(_1288 & _1278) : max(_1286, _1277);
        precise float _1300 = _235 - heap_Texture2D_float4(_1077).SampleLevel(s0, float2(_971, _975), 0.0f).x;
        precise float _1301 = 1.0f / _1300;
        precise float _1302 = _177 * _1301;
        float _1305 = (_243 || (_1301 == 0.0f)) ? 0.0f : _1302;
        float _1306 = mad(_177, _1301, _794);
        float _1307 = mad(mad(_737, _975, _739), _1305, _927);
        float _1308 = mad(mad(_745, _971, _747), _1305, _917);
        precise float _1309 = _1067 * _931;
        bool _1310 = _1067 == 0.0f;
        precise float _1313 = _1307 * _1307;
        precise float _1314 = _1307 * _931;
        float _1321 = mad(_1095, _830, mad(_1023, _921, (_1310 || _1099) ? 0.0f : _1309));
        float _1324 = mad(_1306, _830, mad(_1308, _921, ((_1307 == 0.0f) || _1099) ? 0.0f : _1314));
        float _1325 = abs(_1306);
        precise float _1326 = _1325 * _758;
        float _1329 = ((_1325 == 0.0f) || _1138) ? 0.0f : _1326;
        precise float _1331 = _1329 * _1329;
        float _1334 = asfloat(1597463007u - uint(int(asuint(mad(_1306, _1306, mad(_1308, _1308, _1313)))) >> int(1u)));
        precise float _1335 = _1334 * _1324;
        precise float _1340 = (-0.0f) - _1334;
        float _1342 = mad(mad(_1324, _1340, _1276), clamp(_1331, 0.0f, 1.0f), ((_1334 == 0.0f) || (_1324 == 0.0f)) ? 0.0f : _1335);
        uint _1343 = asuint(_1342);
        precise float _1349 = _235 - heap_Texture2D_float4(_1077).SampleLevel(s0, float2(_995, _999), 0.0f).x;
        precise float _1350 = 1.0f / _1349;
        precise float _1351 = _177 * _1350;
        float _1354 = (_243 || (_1350 == 0.0f)) ? 0.0f : _1351;
        float _1355 = mad(mad(_737, _999, _739), _1354, _927);
        float _1356 = mad(mad(_745, _995, _747), _1354, _917);
        float _1357 = mad(_177, _1350, _794);
        precise float _1358 = _1355 * _1355;
        precise float _1359 = _1355 * _931;
        float _1363 = abs(_1357);
        precise float _1364 = _1363 * _758;
        float _1367 = ((_1363 == 0.0f) || _1138) ? 0.0f : _1364;
        float _1372 = mad(_1357, _830, mad(_1356, _921, ((_1355 == 0.0f) || _1099) ? 0.0f : _1359));
        precise float _1373 = _1367 * _1367;
        float _1377 = asfloat(1597463007u - uint(int(asuint(mad(_1357, _1357, mad(_1356, _1356, _1358)))) >> int(1u)));
        precise float _1378 = _1377 * _1372;
        precise float _1383 = (-0.0f) - _1377;
        float _1385 = mad(mad(_1383, _1372, _1276), clamp(_1373, 0.0f, 1.0f), ((_1377 == 0.0f) || (_1372 == 0.0f)) ? 0.0f : _1378);
        uint _1386 = asuint(_1385);
        float _1393 = (((_1343 | 3212836864u) & 2147483647u) == 0u) ? asfloat(_1343 & 3212836864u) : max(_1342, -1.0f);
        uint _1395 = asuint(_1393);
        float _1401 = (((_1395 | _1386) & 2147483647u) == 0u) ? asfloat(_1395 & _1386) : max(_1393, _1385);
        precise float _1402 = _1401 * _1401;
        precise float _1406 = (-0.0f) - mad(-0.698131024837493896484375f, _1402, -0.872663974761962890625f);
        float _1407 = mad(_1406, _1401, mad(_1266, _1223, -1.57079637050628662109375f));
        uint _1408 = asuint(_1407);
        float _1417 = (((3217625051u | _1408) & 2147483647u) == 0u) ? asfloat(3217625051u & _1408) : max(-1.57079637050628662109375f, _1407);
        precise float _1418 = _1294 * _1294;
        precise float _1419 = 0.15915493667125701904296875f * _1417;
        float _1424 = mad(mad(-0.698131024837493896484375f, _1418, -0.872663974761962890625f), _1294, mad(_1266, _1223, 1.57079637050628662109375f));
        float _1426 = mad(_1222, _1223, _1417);
        precise float _1427 = (-0.0f) - trunc(_1419);
        float _1428 = mad(_1417, 0.15915493667125701904296875f, _1427);
        uint _1430 = 1070141403u | asuint(_1424);
        float _1435 = ((_1430 & 2147483647u) == 0u) ? asfloat(_1430) : min(1.57079637050628662109375f, _1424);
        precise float _1437 = _1428 - round(_1428);
        float _1439 = (_1428 == 0.0f) ? _1428 : _1437;
        precise float _1440 = _1439 * 6.283185482025146484375f;
        precise float _1445 = 0.15915493667125701904296875f * _1435;
        float _1448 = mad(_1222, _1223, _1435);
        precise float _1450 = _1448 + _1426;
        precise float _1451 = _1450 * 2.0f;
        precise float _1452 = (-0.0f) - trunc(_1445);
        float _1453 = mad(_1435, 0.15915493667125701904296875f, _1452);
        precise float _1454 = _818 * _931;
        precise float _1458 = _1453 - round(_1453);
        float _1460 = (_1453 == 0.0f) ? _1453 : _1458;
        precise float _1461 = _1460 * 6.283185482025146484375f;
        float _1466 = mad(_834, _921, (_839 || _1099) ? 0.0f : _1454);
        precise float _1467 = _830 * _1466;
        precise float _1471 = ((abs(_1460) == 0.5f) ? 0.0f : sin(_1461)) + ((abs(_1439) == 0.5f) ? 0.0f : sin(_1440));
        precise float _1472 = _1067 * _1067;
        float _1474 = mad(_1095, _1095, mad(_1023, _1023, _1472));
        float _1475 = rsqrt(_1474);
        float _1476 = sqrt(_1474);
        precise float _1477 = _1321 * _1475;
        float _1482 = clamp(((_1321 == 0.0f) || (_1475 == 0.0f)) ? 0.0f : _1477, 0.0f, 1.0f);
        precise float _1483 = (-0.0f) - _1466;
        float _1484 = mad(_931, _1483, _818);
        float _1485 = abs(_1482);
        precise float _1487 = _1484 * _1067;
        float _1494 = mad(_1485, mad(_1485, mad(-0.0187292993068695068359375f, _1485, 0.074261002242565155029296875f), -0.212114393711090087890625f), 1.570728778839111328125f);
        precise float _1495 = (-0.0f) - ((_840 || (_1466 == 0.0f)) ? 0.0f : _1467);
        float _1496 = mad(_1495, _1095, mad(mad(_921, _1483, _834), _1023, ((_1484 == 0.0f) || _1310) ? 0.0f : _1487));
        precise float _1498 = 1.0f - _1485;
        float _1501 = sqrt(_1498);
        precise float _1507 = _1501 * _1494;
        precise float _1509 = (-0.0f) - _1501;
        bool _1513 = (-1.0f) < _830;
        float _1514 = asfloat(((0.0f < _1496) || (0.0f > _1496)) ? (1065353216u | (2147483648u & asuint(_1496))) : 0u);
        float _1515 = asfloat((!(0.0f <= _1482)) ? asuint(mad(_1509, _1494, 3.1415927410125732421875f)) : asuint(_1507));
        float _1516 = mad(_1514, _1515, -1.57079637050628662109375f);
        precise float _1517 = 0.15915493667125701904296875f * _1516;
        precise float _1521 = (-0.0f) - trunc(_1517);
        float _1522 = mad(_1516, 0.15915493667125701904296875f, _1521);
        precise float _1523 = _1222 * _1223;
        float _1527 = ((_1222 == 0.0f) || (_1223 == 0.0f)) ? 0.0f : _1523;
        precise float _1529 = _1522 - round(_1522);
        float _1531 = (_1522 == 0.0f) ? _1522 : _1529;
        precise float _1532 = _1531 * 6.283185482025146484375f;
        float _1536 = (abs(_1531) == 0.25f) ? 0.0f : cos(_1532);
        precise float _1537 = (-0.0f) - _1527;
        float _1538 = mad(3.0f, _1426, _1537);
        float _1539 = mad(3.0f, _1448, _1537);
        float _1540 = mad(_1426, 2.0f, _1537);
        float _1541 = mad(_1222, _1223, _1426);
        float _1542 = mad(_1448, 2.0f, _1537);
        precise float _1543 = 0.15915493667125701904296875f * _1538;
        precise float _1546 = 0.15915493667125701904296875f * _1539;
        float _1549 = mad(_1222, _1223, _1448);
        precise float _1552 = (-0.0f) - trunc(_1543);
        float _1553 = mad(_1538, 0.15915493667125701904296875f, _1552);
        precise float _1554 = (-0.0f) - trunc(_1546);
        float _1555 = mad(_1539, 0.15915493667125701904296875f, _1554);
        precise float _1557 = _1553 - round(_1553);
        float _1559 = (_1553 == 0.0f) ? _1553 : _1557;
        precise float _1560 = _1559 * 6.283185482025146484375f;
        float _1562 = abs(_1559);
        precise float _1569 = _1555 - round(_1555);
        float _1571 = (_1555 == 0.0f) ? _1555 : _1569;
        precise float _1572 = _1571 * 6.283185482025146484375f;
        float _1574 = abs(_1571);
        precise float _1580 = (-0.0f) - ((_1562 == 0.25f) ? 0.0f : cos(_1560));
        precise float _1583 = mad(8.0f, _1196, _1580) - ((_1574 == 0.25f) ? 0.0f : cos(_1572));
        precise float _1584 = 0.15915493667125701904296875f * _1541;
        precise float _1588 = (-0.0f) - trunc(_1584);
        float _1589 = mad(_1541, 0.15915493667125701904296875f, _1588);
        precise float _1590 = 0.15915493667125701904296875f * _1549;
        precise float _1594 = _1589 - round(_1589);
        float _1596 = (_1589 == 0.0f) ? _1589 : _1594;
        precise float _1597 = _1596 * 6.283185482025146484375f;
        float _1599 = abs(_1596);
        precise float _1606 = (-0.0f) - trunc(_1590);
        float _1607 = mad(_1549, 0.15915493667125701904296875f, _1606);
        precise float _1609 = _1607 - round(_1607);
        float _1611 = (_1607 == 0.0f) ? _1607 : _1609;
        precise float _1612 = _1611 * 6.283185482025146484375f;
        float _1614 = abs(_1611);
        precise float _1620 = ((_1614 == 0.5f) ? 0.0f : sin(_1612)) + ((_1599 == 0.5f) ? 0.0f : sin(_1597));
        precise float _1621 = ((_1614 == 0.25f) ? 0.0f : cos(_1612)) + ((_1599 == 0.25f) ? 0.0f : cos(_1597));
        precise float _1622 = 0.15915493667125701904296875f * _1527;
        float _1625 = mad(-3.0f, _1621, _1583);
        precise float _1629 = (-0.083333335816860198974609375f) * _1625;
        float _1632 = _1629;
        precise float _1633 = (-0.0f) - trunc(_1622);
        float _1634 = mad(_1527, 0.15915493667125701904296875f, _1633);
        precise float _1636 = _1634 - round(_1634);
        float _1638 = (_1634 == 0.0f) ? _1634 : _1636;
        precise float _1639 = _1638 * 6.283185482025146484375f;
        float _1643 = (abs(_1638) == 0.5f) ? 0.0f : sin(_1639);
        precise float _1644 = (-0.0f) - ((_1562 == 0.5f) ? 0.0f : sin(_1560));
        precise float _1647 = mad(16.0f, _1643, _1644) - ((_1574 == 0.5f) ? 0.0f : sin(_1572));
        float _1649 = mad(6.0f, _1471, mad(-3.0f, _1620, _1647));
        precise float _1651 = 0.083333335816860198974609375f * _1649;
        float _1654 = _1651;
        precise float _1655 = _1654 * _865;
        bool _1656 = _1654 == 0.0f;
        float _1658 = (_1656 || _888) ? 0.0f : _1655;
        precise float _1662 = _1654 * _876;
        float _1664 = (_1656 || _897) ? 0.0f : _1662;
        precise float _1666 = _235 - heap_Texture2D_float4(_1077).SampleLevel(s0, float2(_1003, _1014), 0.0f).x;
        precise float _1667 = 1.0f / _1666;
        precise float _1668 = _177 * _1667;
        float _1671 = (_243 || (_1667 == 0.0f)) ? 0.0f : _1668;
        float _1672 = mad(_177, _1667, _794);
        float _1673 = mad(mad(_737, _1014, _739), _1671, _927);
        float _1674 = mad(mad(_745, _1003, _747), _1671, _917);
        precise float _1675 = _1673 * _1673;
        precise float _1676 = _1673 * _931;
        float _1684 = mad(_1672, _830, mad(_1674, _921, ((_1673 == 0.0f) || _1099) ? 0.0f : _1676));
        float _1685 = abs(_1672);
        precise float _1686 = _1685 * _758;
        float _1689 = ((_1685 == 0.0f) || _1138) ? 0.0f : _1686;
        precise float _1691 = _1689 * _1689;
        float _1694 = asfloat(1597463007u - uint(int(asuint(mad(_1672, _1672, mad(_1674, _1674, _1675)))) >> int(1u)));
        precise float _1695 = _1694 * _1684;
        precise float _1700 = (-0.0f) - _1694;
        float _1703 = mad(mad(_1684, _1700, _1536), clamp(_1691, 0.0f, 1.0f), ((_1694 == 0.0f) || (_1684 == 0.0f)) ? 0.0f : _1695);
        uint _1704 = asuint(_1703);
        precise float _1709 = _235 - heap_Texture2D_float4(_1077).SampleLevel(s0, float2(_1018, _1027), 0.0f).x;
        precise float _1710 = 1.0f / _1709;
        precise float _1711 = _177 * _1710;
        float _1714 = (_243 || (_1710 == 0.0f)) ? 0.0f : _1711;
        float _1715 = mad(_177, _1710, _794);
        float _1716 = mad(mad(_737, _1027, _739), _1714, _927);
        float _1717 = mad(mad(_745, _1018, _747), _1714, _917);
        precise float _1718 = _1716 * _1716;
        precise float _1719 = _1716 * _931;
        float _1730 = mad(_1715, _830, mad(_1717, _921, ((_1716 == 0.0f) || _1099) ? 0.0f : _1719));
        float _1731 = abs(_1715);
        precise float _1732 = _1731 * _758;
        float _1735 = ((_1731 == 0.0f) || _1138) ? 0.0f : _1732;
        precise float _1737 = _1735 * _1735;
        float _1745 = asfloat(1597463007u - uint(int(asuint(mad(_1715, _1715, mad(_1717, _1717, _1718)))) >> int(1u)));
        precise float _1746 = _1745 * _1730;
        precise float _1751 = (-0.0f) - _1745;
        float _1754 = mad(_1514, _1515, 1.57079637050628662109375f);
        float _1755 = mad(mad(_1751, _1730, _1536), clamp(_1737, 0.0f, 1.0f), ((_1745 == 0.0f) || (_1730 == 0.0f)) ? 0.0f : _1746);
        uint _1756 = asuint(_1755);
        float _1763 = (((_1704 | 3212836864u) & 2147483647u) == 0u) ? asfloat(_1704 & 3212836864u) : max(_1703, -1.0f);
        uint _1765 = asuint(_1763);
        float _1771 = (((_1765 | _1756) & 2147483647u) == 0u) ? asfloat(_1765 & _1756) : max(_1763, _1755);
        precise float _1773 = _235 - heap_Texture2D_float4(_1077).SampleLevel(s0, float2(_1042, _1046), 0.0f).x;
        precise float _1774 = 1.0f / _1773;
        precise float _1775 = 0.15915493667125701904296875f * _1754;
        precise float _1779 = _177 * _1774;
        float _1782 = (_243 || (_1774 == 0.0f)) ? 0.0f : _1779;
        precise float _1783 = (-0.0f) - trunc(_1775);
        float _1784 = mad(_1754, 0.15915493667125701904296875f, _1783);
        precise float _1785 = (-0.0f) - _1514;
        precise float _1787 = _235 - heap_Texture2D_float4(_1077).SampleLevel(s0, float2(_1031, _1038), 0.0f).x;
        precise float _1789 = _1784 - round(_1784);
        float _1791 = (_1784 == 0.0f) ? _1784 : _1789;
        precise float _1792 = _1791 * 6.283185482025146484375f;
        float _1796 = (abs(_1791) == 0.25f) ? 0.0f : cos(_1792);
        precise float _1797 = 1.0f / _1787;
        precise float _1798 = _177 * _1797;
        float _1801 = (_243 || (_1797 == 0.0f)) ? 0.0f : _1798;
        float _1802 = mad(_177, _1797, _794);
        float _1803 = mad(mad(_737, _1038, _739), _1801, _927);
        float _1804 = mad(mad(_745, _1031, _747), _1801, _917);
        float _1805 = mad(mad(_737, _1046, _739), _1782, _927);
        float _1806 = mad(mad(_745, _1042, _747), _1782, _917);
        float _1807 = abs(_1802);
        precise float _1808 = _1807 * _758;
        float _1811 = ((_1807 == 0.0f) || _1138) ? 0.0f : _1808;
        precise float _1812 = _1803 * _1803;
        precise float _1813 = _1803 * _931;
        precise float _1817 = _1805 * _931;
        precise float _1821 = _1811 * _1811;
        float _1828 = mad(_1802, _830, mad(_1804, _921, ((_1803 == 0.0f) || _1099) ? 0.0f : _1813));
        float _1829 = mad(_177, _1774, _794);
        precise float _1831 = _1805 * _1805;
        float _1832 = abs(_1829);
        precise float _1833 = _1832 * _758;
        float _1836 = ((_1832 == 0.0f) || _1138) ? 0.0f : _1833;
        float _1837 = mad(_1829, _830, mad(_1806, _921, ((_1805 == 0.0f) || _1099) ? 0.0f : _1817));
        precise float _1840 = _1836 * _1836;
        float _1842 = asfloat(1597463007u - uint(int(asuint(mad(_1802, _1802, mad(_1804, _1804, _1812)))) >> int(1u)));
        precise float _1843 = _1842 * _1828;
        precise float _1850 = (-0.0f) - _1842;
        float _1853 = mad(mad(_1828, _1850, _1796), clamp(_1821, 0.0f, 1.0f), ((_1842 == 0.0f) || (_1828 == 0.0f)) ? 0.0f : _1843);
        uint _1854 = asuint(_1853);
        float _1856 = asfloat(1597463007u - uint(int(asuint(mad(_1829, _1829, mad(_1806, _1806, _1831)))) >> int(1u)));
        precise float _1857 = _1856 * _1837;
        precise float _1862 = (-0.0f) - _1856;
        float _1864 = mad(mad(_1862, _1837, _1796), clamp(_1840, 0.0f, 1.0f), ((_1856 == 0.0f) || (_1837 == 0.0f)) ? 0.0f : _1857);
        uint _1865 = asuint(_1864);
        precise float _1866 = _1771 * _1771;
        float _1874 = (((_1854 | 3212836864u) & 2147483647u) == 0u) ? asfloat(_1854 & 3212836864u) : max(_1853, -1.0f);
        uint _1876 = asuint(_1874);
        float _1882 = (((_1876 | _1865) & 2147483647u) == 0u) ? asfloat(_1876 & _1865) : max(_1874, _1864);
        precise float _1884 = _1882 * _1882;
        precise float _1885 = (-0.0f) - mad(-0.698131024837493896484375f, _1866, -0.872663974761962890625f);
        float _1886 = mad(_1885, _1771, mad(_1785, _1515, -1.57079637050628662109375f));
        uint _1887 = asuint(_1886);
        float _1895 = (((3217625051u | _1887) & 2147483647u) == 0u) ? asfloat(3217625051u & _1887) : max(-1.57079637050628662109375f, _1886);
        float _1896 = mad(mad(-0.698131024837493896484375f, _1884, -0.872663974761962890625f), _1882, mad(_1785, _1515, 1.57079637050628662109375f));
        float _1898 = mad(_1514, _1515, _1895);
        precise float _1899 = _1514 * _1515;
        float _1903 = ((_1514 == 0.0f) || (_1515 == 0.0f)) ? 0.0f : _1899;
        uint _1905 = 1070141403u | asuint(_1896);
        float _1909 = ((_1905 & 2147483647u) == 0u) ? asfloat(_1905) : min(1.57079637050628662109375f, _1896);
        precise float _1910 = (-0.0f) - _1903;
        float _1911 = mad(_1898, 2.0f, _1910);
        float _1912 = mad(3.0f, _1898, _1910);
        precise float _1913 = 0.15915493667125701904296875f * _1903;
        float _1916 = mad(_1514, _1515, _1909);
        precise float _1917 = 0.15915493667125701904296875f * _1911;
        float _1921 = mad(_1916, 2.0f, _1910);
        precise float _1923 = (-0.0f) - trunc(_1917);
        float _1924 = mad(_1911, 0.15915493667125701904296875f, _1923);
        precise float _1925 = 0.15915493667125701904296875f * _1921;
        precise float _1929 = _1924 - round(_1924);
        float _1931 = (_1924 == 0.0f) ? _1924 : _1929;
        precise float _1932 = _1931 * 6.283185482025146484375f;
        precise float _1938 = (-0.0f) - trunc(_1925);
        float _1939 = mad(_1921, 0.15915493667125701904296875f, _1938);
        float _1940 = mad(3.0f, _1916, _1910);
        precise float _1941 = (-0.0f) - trunc(_1913);
        float _1942 = mad(_1903, 0.15915493667125701904296875f, _1941);
        precise float _1943 = _1916 + _1898;
        precise float _1944 = _1943 * 2.0f;
        float _1945 = mad(_1514, _1515, _1898);
        precise float _1947 = _1939 - round(_1939);
        float _1949 = (_1939 == 0.0f) ? _1939 : _1947;
        precise float _1950 = _1949 * 6.283185482025146484375f;
        float _1955 = mad(_1514, _1515, _1916);
        precise float _1957 = _1942 - round(_1942);
        float _1959 = (_1942 == 0.0f) ? _1942 : _1957;
        precise float _1960 = _1959 * 6.283185482025146484375f;
        float _1964 = (abs(_1959) == 0.5f) ? 0.0f : sin(_1960);
        precise float _1965 = 0.15915493667125701904296875f * _1955;
        precise float _1968 = (-0.0f) - ((abs(_1931) == 0.25f) ? 0.0f : cos(_1932));
        precise float _1969 = _1968 - ((abs(_1949) == 0.25f) ? 0.0f : cos(_1950));
        precise float _1970 = 0.15915493667125701904296875f * _1912;
        precise float _1976 = (-0.0f) - trunc(_1965);
        float _1977 = mad(_1955, 0.15915493667125701904296875f, _1976);
        float _1978 = mad(_1944, _1964, mad(2.0f, _1482, _1969));
        precise float _1979 = (-0.0f) - trunc(_1970);
        float _1980 = mad(_1912, 0.15915493667125701904296875f, _1979);
        precise float _1981 = 0.15915493667125701904296875f * _1895;
        precise float _1985 = _1980 - round(_1980);
        float _1987 = (_1980 == 0.0f) ? _1980 : _1985;
        precise float _1988 = _1987 * 6.283185482025146484375f;
        float _1990 = abs(_1987);
        precise float _1997 = (-0.0f) - trunc(_1981);
        float _1998 = mad(_1895, 0.15915493667125701904296875f, _1997);
        precise float _1999 = 0.15915493667125701904296875f * _1909;
        precise float _2002 = (-0.0f) - ((_1990 == 0.5f) ? 0.0f : sin(_1988));
        precise float _2004 = 0.15915493667125701904296875f * _1945;
        precise float _2009 = _1998 - round(_1998);
        float _2011 = (_1998 == 0.0f) ? _1998 : _2009;
        precise float _2012 = _2011 * 6.283185482025146484375f;
        precise float _2017 = (-0.0f) - ((_1990 == 0.25f) ? 0.0f : cos(_1988));
        precise float _2020 = (-0.0f) - trunc(_2004);
        float _2021 = mad(_1945, 0.15915493667125701904296875f, _2020);
        precise float _2023 = _1977 - round(_1977);
        float _2025 = (_1977 == 0.0f) ? _1977 : _2023;
        precise float _2026 = _2025 * 6.283185482025146484375f;
        float _2028 = abs(_2025);
        precise float _2032 = _2021 - round(_2021);
        float _2034 = (_2021 == 0.0f) ? _2021 : _2032;
        precise float _2035 = _2034 * 6.283185482025146484375f;
        float _2037 = abs(_2034);
        precise float _2043 = ((_2028 == 0.5f) ? 0.0f : sin(_2026)) + ((_2037 == 0.5f) ? 0.0f : sin(_2035));
        precise float _2044 = _921 * _921;
        float _2048 = mad(_931, _931, _2044);
        float _2049 = rsqrt(_2048);
        precise float _2050 = ((_2028 == 0.25f) ? 0.0f : cos(_2026)) + ((_2037 == 0.25f) ? 0.0f : cos(_2035));
        precise float _2051 = 0.15915493667125701904296875f * _1940;
        float _2054 = sqrt(_2048);
        precise float _2056 = _931 * _2049;
        bool _2057 = _2049 == 0.0f;
        float _2059 = (_1099 || _2057) ? 0.0f : _2056;
        precise float _2060 = (-0.0f) - _921;
        precise float _2061 = _2060 * _2049;
        float _2064 = ((_2060 == 0.0f) || _2057) ? 0.0f : _2061;
        precise float _2065 = (-0.0f) - trunc(_2051);
        float _2066 = mad(_1940, 0.15915493667125701904296875f, _2065);
        precise float _2067 = _2059 * _1062;
        bool _2068 = _2059 == 0.0f;
        float _2071 = (_2068 || (_1062 == 0.0f)) ? 0.0f : _2067;
        precise float _2072 = _2059 * _2059;
        precise float _2073 = _2064 * _2064;
        precise float _2074 = _2071 * _2064;
        bool _2076 = _2064 == 0.0f;
        precise float _2080 = _2054 * _2064;
        bool _2081 = _2054 == 0.0f;
        uint _2084 = asuint((_2081 || _2076) ? 0.0f : _2080);
        precise float _2085 = _2059 * _2054;
        uint _2088 = asuint((_2068 || _2081) ? 0.0f : _2085);
        precise float _2089 = (-0.0f) - trunc(_1999);
        float _2090 = mad(_1909, 0.15915493667125701904296875f, _2089);
        precise float _2092 = _2066 - round(_2066);
        float _2094 = (_2066 == 0.0f) ? _2066 : _2092;
        precise float _2095 = _2094 * 6.283185482025146484375f;
        float _2097 = abs(_2094);
        precise float _2101 = (-0.0f) - _830;
        precise float _2108 = _2090 - round(_2090);
        float _2110 = (_2090 == 0.0f) ? _2090 : _2108;
        precise float _2111 = _2110 * 6.283185482025146484375f;
        precise float _2120 = ((abs(_2110) == 0.5f) ? 0.0f : sin(_2111)) + ((abs(_2011) == 0.5f) ? 0.0f : sin(_2012));
        precise float _2121 = mad(16.0f, _1964, _2002) - ((_2097 == 0.5f) ? 0.0f : sin(_2095));
        uint _2124 = asuint(_2101) | 1065353216u;
        float _2128 = ((_2124 & 2147483647u) == 0u) ? asfloat(_2124) : min(_2101, 1.0f);
        precise float _2130 = mad(8.0f, _1482, _2017) - ((_2097 == 0.25f) ? 0.0f : cos(_2095));
        float _2133 = asfloat(_1513 ? asuint(((_2071 == 0.0f) || _2076) ? 0.0f : _2074) : 0u);
        precise float _2134 = _1664 * _2133;
        bool _2135 = _1664 == 0.0f;
        bool _2136 = _2133 == 0.0f;
        float _2139 = mad(6.0f, _2120, mad(-3.0f, _2043, _2121));
        float _2140 = mad(-3.0f, _2050, _2130);
        precise float _2141 = 1.0f - _1190;
        float _2143 = asfloat(_1513 ? asuint(mad(_2073, _1062, _2101)) : 1065353216u);
        precise float _2145 = 0.083333335816860198974609375f * _2139;
        float _2147 = _2145;
        precise float _2148 = (-0.083333335816860198974609375f) * _2140;
        float _2150 = _2148;
        precise float _2152 = 1.0f - _1476;
        precise float _2154 = (-0.0f) - asfloat(_1513 ? _2088 : 2147483648u);
        float _2155 = mad(_1632, _2154, mad(_1658, _2143, (_2135 || _2136) ? 0.0f : _2134));
        precise float _2156 = _2147 * _834;
        bool _2157 = _2147 == 0.0f;
        float _2159 = (_2157 || _846) ? 0.0f : _2156;
        precise float _2160 = _2147 * _818;
        float _2162 = (_2157 || _839) ? 0.0f : _2160;
        float _2163 = mad(0.1500000059604644775390625f, _2141, _1190);
        float _2165 = mad(0.1500000059604644775390625f, _2152, _1476);
        precise float _2166 = 0.15915493667125701904296875f * _1540;
        precise float _2169 = _2159 * _2133;
        bool _2170 = _2159 == 0.0f;
        float _2173 = asfloat(_1513 ? asuint(mad(_2072, _1062, _2101)) : 1065353216u);
        precise float _2174 = _2159 * _2173;
        bool _2175 = _2173 == 0.0f;
        precise float _2178 = _2155 * _2163;
        bool _2180 = _2163 == 0.0f;
        precise float _2186 = _1664 * _2173;
        precise float _2189 = (-0.0f) - trunc(_2166);
        float _2190 = mad(_1540, 0.15915493667125701904296875f, _2189);
        float _2192 = asfloat(_1513 ? _2084 : 0u);
        float _2193 = mad(_2150, _2192, mad(_2162, _2133, (_2170 || _2175) ? 0.0f : _2174));
        precise float _2196 = _2190 - round(_2190);
        float _2198 = (_2190 == 0.0f) ? _2190 : _2196;
        precise float _2199 = _2198 * 6.283185482025146484375f;
        float _2204 = mad(mad(_2150, _2154, mad(_2162, _2143, (_2170 || _2136) ? 0.0f : _2169)), _2165, ((_2155 == 0.0f) || _2180) ? 0.0f : _2178);
        precise float _2206 = (-0.0f) - asfloat(_1513 ? _2084 : 2147483648u);
        precise float _2207 = _1664 * _2206;
        bool _2208 = _2206 == 0.0f;
        precise float _2211 = _2159 * _2206;
        precise float _2214 = _2193 * _2165;
        bool _2216 = _2165 == 0.0f;
        precise float _2220 = _1978 * _2165;
        float _2224 = asfloat(_1513 ? _2088 : 0u);
        precise float _2227 = 0.15915493667125701904296875f * _1542;
        float _2230 = mad(mad(_1632, _2192, mad(_1658, _2133, (_2135 || _2175) ? 0.0f : _2186)), _2163, ((_2193 == 0.0f) || _2216) ? 0.0f : _2214);
        precise float _2231 = _557 * _2204;
        bool _2233 = _2204 == 0.0f;
        float _2236 = mad(_1632, _2128, mad(_1658, _2224, (_2135 || _2208) ? 0.0f : _2207));
        precise float _2239 = _650 * _2204;
        precise float _2243 = _2236 * _2163;
        precise float _2247 = (-0.0f) - trunc(_2227);
        float _2248 = mad(_1542, 0.15915493667125701904296875f, _2247);
        precise float _2249 = (-0.0f) - (((_650 == 0.0f) || _2233) ? 0.0f : _2239);
        float _2251 = mad(mad(_2150, _2128, mad(_2162, _2224, (_2170 || _2208) ? 0.0f : _2211)), _2165, ((_2236 == 0.0f) || _2180) ? 0.0f : _2243);
        precise float _2253 = _2248 - round(_2248);
        float _2255 = (_2248 == 0.0f) ? _2248 : _2253;
        precise float _2256 = _2255 * 6.283185482025146484375f;
        precise float _2261 = (-0.0f) - _648.z;
        float _2262 = mad(_2261, _2251, mad(_648.x, _2230, _2249));
        precise float _2263 = (-0.0f) - ((abs(_2198) == 0.25f) ? 0.0f : cos(_2199));
        precise float _2264 = _2263 - ((abs(_2255) == 0.25f) ? 0.0f : cos(_2256));
        precise float _2265 = (-0.0f) - (((_557 == 0.0f) || _2233) ? 0.0f : _2231);
        precise float _2268 = (-0.0f) - _555.z;
        float _2269 = mad(_2268, _2251, mad(_555.x, _2230, _2265));
        float _2271 = mad(mad(_1451, _1643, mad(2.0f, _1196, _2264)), _2163, ((_1978 == 0.0f) || _2216) ? 0.0f : _2220);
        precise float _2272 = 0.125f * _2271;
        float _2275 = _2272;
        uint _2276 = asuint(_2275);
        precise float _2277 = _541 * _2204;
        float _2289 = (((1008981770u | _2276) & 2147483647u) == 0u) ? asfloat(1008981770u & _2276) : max(0.00999999977648258209228515625f, _2275);
        precise float _2290 = (-0.0f) - (((_541 == 0.0f) || _2233) ? 0.0f : _2277);
        precise float _2292 = _2269 * _2269;
        precise float _2293 = (-0.0f) - _539.z;
        float _2294 = mad(_2293, _2251, mad(_539.x, _2230, _2290));
        precise float _2295 = _2269 * _2289;
        bool _2297 = _2289 == 0.0f;
        float _2299 = ((_2269 == 0.0f) || _2297) ? 0.0f : _2295;
        precise float _2301 = _2294 * _2289;
        float _2304 = ((_2294 == 0.0f) || _2297) ? 0.0f : _2301;
        precise float _2306 = _2262 * _2289;
        float _2309 = ((_2262 == 0.0f) || _2297) ? 0.0f : _2306;
        float _2310 = rsqrt(mad(_2262, _2262, mad(_2294, _2294, _2292)));
        precise float _2311 = _2299 * _2310;
        bool _2313 = _2310 == 0.0f;
        precise float _2317 = _2304 * _2310;
        precise float _2322 = _2309 * _2310;
        // The title's bent normal scaled by its visibility, as it writes it.
        const float title_y = ((_2299 == 0.0f) || _2313) ? 0.0f : _2311;
        const float title_x = ((_2304 == 0.0f) || _2313) ? 0.0f : _2317;
        const float title_z = ((_2309 == 0.0f) || _2313) ? 0.0f : _2322;
        // Traced: the pixel's position from the camera (view x, y up, z back through the view-to-world rotation
        // _539, _555, _648, as the bent normal goes below), its g-buffer normal (_665, _669, _676), the title's
        // radius at its depth (_741), its blue noise (_475).
        const float3 view_at = float3(_769, -_752, -_247);
        const float3 world_at = float3(dot(_539, view_at), dot(_555, view_at), dot(_648, view_at));
        float3 nrm = float3(_665, _669, _676);
        nrm = dot(nrm, nrm) > 1e-8f ? normalize(nrm) : float3(0.0f, 0.0f, 1.0f);
        const float open = contact_open(world_at, nrm, _741, _247, _475);
        // The title's visibility (its length, 0.01 and up) scaled down by the contact occlusion, no lower
        // than its floor of 0.01.
        const float vis = length(float3(title_x, title_y, title_z));
        const float scale = vis > 0.0f ? max(lerp(1.0f, open, CONTACT_STRENGTH), 0.01f / vis) : 1.0f;
        _2327 = asuint(title_y * scale);
        _2328 = asuint(title_x * scale);
        _2329 = asuint(title_z * scale);
    }
    _46[_256] = _2329;
    _46[_259] = _248;
    _46[_249] = _2328;
    _46[_253] = _2327;
    AllMemoryBarrierWithGroupSync();
    float _2331 = asfloat(_2328);
    precise float _2332 = _2331 * _2331;
    uint _2333 = 76u + _168;
    float _2341 = asfloat(heap_ByteAddressBuffer(_152).Load<uint>((min(((_2333 < _168) ? 76u : _2333), 2147483584u) >> 2u) * 4 + 0));
    uint _2342 = 80u + _168;
    float _2349 = asfloat(heap_ByteAddressBuffer(_152).Load<uint>((min(((_2342 < _168) ? 80u : _2342), 2147483584u) >> 2u) * 4 + 0));
    float _2351 = asfloat(_2327);
    precise float _2353 = _136 * float(_214);
    float _2354 = asfloat(_2329);
    float _2356 = sqrt(mad(_2354, _2354, mad(_2351, _2351, _2332)));
    uint _2357 = asuint(_2356);
    precise float _2358 = _195 * _2353;
    uint _2832;
    uint _2833;
    uint _2834;
    uint _2835;
    uint _2836;
    uint _2837;
    uint _2838;
    if (_322)
    {
        _2832 = _2357;
        _2833 = 0u;
        _2834 = 0u;
        _2835 = 0u;
        _2836 = _2357;
        _2837 = 0u;
        _2838 = 0u;
    }
    else
    {
        uint _2363 = 7u & _76;
        uint _2364 = 7u & _78;
        uint _2365 = 56u + _168;
        float _2373 = asfloat(heap_ByteAddressBuffer(_152).Load<uint>((min(((_2365 < _168) ? 56u : _2365), 2147483584u) >> 2u) * 4 + 0));
        uint _2376 = (int(_2363) < int(0u)) ? _2363 : 0u;
        uint _2378 = (int(_2363) > int(0u)) ? _2363 : 0u;
        uint _2380 = (int(_2378) < int(7u)) ? _2378 : 7u;
        uint _2384 = (int(_2364) < int(0u)) ? _2364 : 0u;
        uint _2386 = (int(_2364) > int(0u)) ? _2364 : 0u;
        uint _2388 = (int(_2386) < int(7u)) ? _2386 : 7u;
        uint _2390 = (int(_2384) > int(_2388)) ? _2384 : _2388;
        uint _2392 = ((int(_2376) > int(_2380)) ? _2376 : _2380) << 3u;
        uint _2395 = (_2390 + _2392) << 4u;
        uint _2398 = (_2395 + 12u) >> 2u;
        precise float _2402 = _211 - abs(heap_Texture2D_float4(_226).Load(int3(uint2(uint(_2358), _210), 0u)).x);
        precise float _2403 = 1.0f / _2402;
        precise float _2404 = _177 * _2403;
        float _2407 = (_243 || (_2403 == 0.0f)) ? 0.0f : _2404;
        float _2408 = asfloat(_46[_2398]);
        uint _2501;
        uint _2502;
        uint _2503;
        uint _2504;
        uint _2505;
        uint _2506;
        uint _2507;
        if (_2373 > _2408)
        {
            precise float _2430 = _2408 - _2407;
            precise float _2431 = 1.0f / ((((925353388u | _46[_2398]) & 2147483647u) == 0u) ? asfloat(925353388u & _46[_2398]) : max(9.9999997473787516355514526367188e-06f, _2408));
            float _2432 = abs(_2430);
            precise float _2433 = _2432 * _2431;
            float _2438 = asfloat(_46[_2395 >> 2u]);
            precise float _2439 = _2438 * _2438;
            precise float _2440 = (-0.0f) - (((_2432 == 0.0f) || (_2431 == 0.0f)) ? 0.0f : _2433);
            precise float _2441 = 6.666666507720947265625f * _2440;
            precise float _2445 = (_2441) + 1.0f;
            float _2446 = clamp(_2445, 0.0f, 1.0f);
            float _2448 = asfloat(_46[(_2395 + 4u) >> 2u]);
            precise float _2450 = _2446 * _2438;
            bool _2451 = _2446 == 0.0f;
            float _2454 = _2450;
            precise float _2455 = _2446 * _2448;
            float _2458 = _2455;
            float _2459 = asfloat(_46[(_2395 + 8u) >> 2u]);
            precise float _2460 = _2446 * _2459;
            float _2463 = _2460;
            float _2464 = mad(_2459, _2459, mad(_2448, _2448, _2439));
            float _2465 = rsqrt(_2464);
            float _2466 = sqrt(_2464);
            uint _2467 = asuint(_2466);
            precise float _2468 = _2454 * _2465;
            bool _2470 = _2465 == 0.0f;
            precise float _2474 = _2458 * _2465;
            precise float _2479 = _2463 * _2465;
            uint _2485 = _2357 | _2467;
            bool _2487 = (_2485 & 2147483647u) == 0u;
            precise float _2491 = _2466 * _2446;
            _2501 = asuint(_2487 ? asfloat(_2485) : min(_2356, _2466));
            _2502 = asuint(_2446);
            _2503 = asuint(((_2458 == 0.0f) || _2470) ? 0.0f : _2474);
            _2504 = asuint(((_2454 == 0.0f) || _2470) ? 0.0f : _2468);
            _2505 = asuint(_2487 ? asfloat(_2357 & _2467) : max(_2356, _2466));
            _2506 = asuint(((_2463 == 0.0f) || _2470) ? 0.0f : _2479);
            _2507 = asuint(((_2466 == 0.0f) || _2451) ? 0.0f : _2491);
        }
        else
        {
            _2501 = _2357;
            _2502 = 0u;
            _2503 = 0u;
            _2504 = 0u;
            _2505 = _2357;
            _2506 = 0u;
            _2507 = 0u;
        }
        uint _2508 = (4294967295u + (2u & (~(_78 << 1u)))) + _2363;
        uint _2510 = (int(_2508) < int(0u)) ? _2508 : 0u;
        uint _2512 = (int(_2508) > int(0u)) ? _2508 : 0u;
        uint _2514 = (int(_2512) < int(7u)) ? _2512 : 7u;
        uint _2519 = (_2390 + (((int(_2510) > int(_2514)) ? _2510 : _2514) << 3u)) << 4u;
        uint _2521 = (_2519 + 12u) >> 2u;
        float _2524 = asfloat(_46[_2521]);
        uint _2612;
        uint _2613;
        uint _2614;
        uint _2615;
        uint _2616;
        uint _2617;
        uint _2618;
        if (_2373 > _2524)
        {
            precise float _2537 = _2524 - _2407;
            precise float _2545 = 1.0f / ((((925353388u | _46[_2521]) & 2147483647u) == 0u) ? asfloat(925353388u & _46[_2521]) : max(9.9999997473787516355514526367188e-06f, _2524));
            float _2546 = abs(_2537);
            precise float _2547 = _2546 * _2545;
            float _2552 = asfloat(_46[_2519 >> 2u]);
            precise float _2553 = _2552 * _2552;
            precise float _2554 = (-0.0f) - (((_2546 == 0.0f) || (_2545 == 0.0f)) ? 0.0f : _2547);
            precise float _2555 = 6.666666507720947265625f * _2554;
            precise float _2558 = (_2555) + 1.0f;
            float _2559 = clamp(_2558, 0.0f, 1.0f);
            float _2560 = asfloat(_46[(_2519 + 4u) >> 2u]);
            precise float _2562 = _2559 * _2552;
            bool _2563 = _2559 == 0.0f;
            precise float _2567 = _2559 * _2560;
            float _2571 = asfloat(_46[(_2519 + 8u) >> 2u]);
            float _2572 = mad(_2571, _2571, mad(_2560, _2560, _2553));
            precise float _2573 = _2559 * _2571;
            precise float _2578 = _2559 + asfloat(_2502);
            float _2580 = rsqrt(_2572);
            float _2581 = sqrt(_2572);
            uint _2582 = asuint(_2581);
            uint _2597 = _2501 | _2582;
            _2612 = asuint(((_2597 & 2147483647u) == 0u) ? asfloat(_2597) : min(asfloat(_2501), _2581));
            _2613 = asuint(_2578);
            _2614 = asuint(mad(_2567, _2580, asfloat(_2503)));
            _2615 = asuint(mad(_2562, _2580, asfloat(_2504)));
            _2616 = asuint((((_2505 | _2582) & 2147483647u) == 0u) ? asfloat(_2505 & _2582) : max(asfloat(_2505), _2581));
            _2617 = asuint(mad(_2573, _2580, asfloat(_2506)));
            _2618 = asuint(mad(_2581, _2559, asfloat(_2507)));
        }
        else
        {
            _2612 = _2501;
            _2613 = _2502;
            _2614 = _2503;
            _2615 = _2504;
            _2616 = _2505;
            _2617 = _2506;
            _2618 = _2507;
        }
        uint _2619 = 1u + _2364;
        uint _2621 = (int(_2619) < int(0u)) ? _2619 : 0u;
        uint _2623 = (int(_2619) > int(0u)) ? _2619 : 0u;
        uint _2625 = (int(_2623) < int(7u)) ? _2623 : 7u;
        uint _2629 = (((int(_2621) > int(_2625)) ? _2621 : _2625) + _2392) << 4u;
        uint _2631 = (_2629 + 12u) >> 2u;
        float _2634 = asfloat(_46[_2631]);
        uint _2722;
        uint _2723;
        uint _2724;
        uint _2725;
        uint _2726;
        uint _2727;
        uint _2728;
        if (_2373 > _2634)
        {
            precise float _2647 = _2634 - _2407;
            precise float _2655 = 1.0f / ((((925353388u | _46[_2631]) & 2147483647u) == 0u) ? asfloat(925353388u & _46[_2631]) : max(9.9999997473787516355514526367188e-06f, _2634));
            float _2656 = abs(_2647);
            precise float _2657 = _2656 * _2655;
            float _2662 = asfloat(_46[_2629 >> 2u]);
            precise float _2663 = _2662 * _2662;
            precise float _2664 = (-0.0f) - (((_2656 == 0.0f) || (_2655 == 0.0f)) ? 0.0f : _2657);
            precise float _2665 = 6.666666507720947265625f * _2664;
            precise float _2668 = (_2665) + 1.0f;
            float _2669 = clamp(_2668, 0.0f, 1.0f);
            float _2670 = asfloat(_46[(_2629 + 4u) >> 2u]);
            precise float _2672 = _2669 * _2662;
            bool _2673 = _2669 == 0.0f;
            precise float _2677 = _2669 * _2670;
            float _2681 = asfloat(_46[(_2629 + 8u) >> 2u]);
            float _2682 = mad(_2681, _2681, mad(_2670, _2670, _2663));
            precise float _2683 = _2669 * _2681;
            precise float _2688 = _2669 + asfloat(_2613);
            float _2690 = rsqrt(_2682);
            float _2691 = sqrt(_2682);
            uint _2692 = asuint(_2691);
            uint _2707 = _2612 | _2692;
            _2722 = asuint(((_2707 & 2147483647u) == 0u) ? asfloat(_2707) : min(asfloat(_2612), _2691));
            _2723 = asuint(_2688);
            _2724 = asuint(mad(_2677, _2690, asfloat(_2614)));
            _2725 = asuint(mad(_2672, _2690, asfloat(_2615)));
            _2726 = asuint((((_2616 | _2692) & 2147483647u) == 0u) ? asfloat(_2616 & _2692) : max(asfloat(_2616), _2691));
            _2727 = asuint(mad(_2683, _2690, asfloat(_2617)));
            _2728 = asuint(mad(_2691, _2669, asfloat(_2618)));
        }
        else
        {
            _2722 = _2612;
            _2723 = _2613;
            _2724 = _2614;
            _2725 = _2615;
            _2726 = _2616;
            _2727 = _2617;
            _2728 = _2618;
        }
        uint _2729 = 4294967295u + _2364;
        uint _2731 = (int(_2729) < int(0u)) ? _2729 : 0u;
        uint _2733 = (int(_2729) > int(0u)) ? _2729 : 0u;
        uint _2735 = (int(_2733) < int(7u)) ? _2733 : 7u;
        uint _2739 = (((int(_2731) > int(_2735)) ? _2731 : _2735) + _2392) << 4u;
        uint _2741 = (_2739 + 12u) >> 2u;
        float _2744 = asfloat(_46[_2741]);
        uint _3433;
        uint _3434;
        uint _3435;
        uint _3436;
        uint _3437;
        uint _3438;
        uint _3439;
        if (_2373 > _2744)
        {
            precise float _2753 = _2744 - _2407;
            precise float _2765 = 1.0f / ((((925353388u | _46[_2741]) & 2147483647u) == 0u) ? asfloat(925353388u & _46[_2741]) : max(9.9999997473787516355514526367188e-06f, _2744));
            float _2766 = abs(_2753);
            precise float _2767 = _2766 * _2765;
            float _2772 = asfloat(_46[_2739 >> 2u]);
            precise float _2773 = _2772 * _2772;
            precise float _2774 = (-0.0f) - (((_2766 == 0.0f) || (_2765 == 0.0f)) ? 0.0f : _2767);
            precise float _2775 = 6.666666507720947265625f * _2774;
            precise float _2778 = (_2775) + 1.0f;
            float _2779 = clamp(_2778, 0.0f, 1.0f);
            float _2780 = asfloat(_46[(_2739 + 4u) >> 2u]);
            precise float _2782 = _2779 * _2772;
            bool _2783 = _2779 == 0.0f;
            precise float _2787 = _2779 * _2780;
            float _2791 = asfloat(_46[(_2739 + 8u) >> 2u]);
            precise float _2792 = _2779 * _2791;
            float _2796 = mad(_2791, _2791, mad(_2780, _2780, _2773));
            precise float _2798 = _2779 + asfloat(_2723);
            float _2800 = rsqrt(_2796);
            float _2801 = sqrt(_2796);
            uint _2802 = asuint(_2801);
            uint _2817 = _2722 | _2802;
            _3433 = asuint(((_2817 & 2147483647u) == 0u) ? asfloat(_2817) : min(asfloat(_2722), _2801));
            _3434 = asuint(_2798);
            _3435 = asuint(mad(_2787, _2800, asfloat(_2724)));
            _3436 = asuint(mad(_2782, _2800, asfloat(_2725)));
            _3437 = asuint((((_2726 | _2802) & 2147483647u) == 0u) ? asfloat(_2726 & _2802) : max(asfloat(_2726), _2801));
            _3438 = asuint(mad(_2792, _2800, asfloat(_2727)));
            _3439 = asuint(mad(_2801, _2779, asfloat(_2728)));
        }
        else
        {
            _3433 = _2722;
            _3434 = _2723;
            _3435 = _2724;
            _3436 = _2725;
            _3437 = _2726;
            _3438 = _2727;
            _3439 = _2728;
        }
        _2832 = _3433;
        _2833 = _3434;
        _2834 = _3435;
        _2835 = _3436;
        _2836 = _3437;
        _2837 = _3438;
        _2838 = _3439;
    }
    float _2839 = asfloat(_2833);
    uint _2896;
    uint _2897;
    uint _2898;
    if (0.0f < _2839)
    {
        precise float _2841 = 1.0f / _2839;
        float _2842 = asfloat(_2834);
        precise float _2843 = _2842 * _2841;
        bool _2845 = _2841 == 0.0f;
        float _2847 = ((_2842 == 0.0f) || _2845) ? 0.0f : _2843;
        float _2848 = asfloat(_2835);
        precise float _2849 = _2848 * _2841;
        float _2852 = ((_2848 == 0.0f) || _2845) ? 0.0f : _2849;
        float _2853 = asfloat(_2837);
        precise float _2854 = _2853 * _2841;
        float _2857 = ((_2853 == 0.0f) || _2845) ? 0.0f : _2854;
        float _2858 = asfloat(_2838);
        precise float _2859 = _2858 * _2841;
        float _2862 = ((_2858 == 0.0f) || _2845) ? 0.0f : _2859;
        precise float _2863 = _2847 * _2847;
        precise float _2864 = _2862 * _2847;
        bool _2865 = _2862 == 0.0f;
        float _2868 = (_2865 || (_2847 == 0.0f)) ? 0.0f : _2864;
        precise float _2869 = _2862 * _2857;
        float _2872 = (_2865 || (_2857 == 0.0f)) ? 0.0f : _2869;
        precise float _2874 = _2862 * _2852;
        float _2877 = (_2865 || (_2852 == 0.0f)) ? 0.0f : _2874;
        float _2879 = rsqrt(mad(_2857, _2857, mad(_2852, _2852, _2863)));
        precise float _2880 = _2877 * _2879;
        bool _2882 = _2879 == 0.0f;
        precise float _2886 = _2868 * _2879;
        precise float _2891 = _2872 * _2879;
        _2896 = asuint(((_2877 == 0.0f) || _2882) ? 0.0f : _2880);
        _2897 = asuint(((_2868 == 0.0f) || _2882) ? 0.0f : _2886);
        _2898 = asuint(((_2872 == 0.0f) || _2882) ? 0.0f : _2891);
    }
    else
    {
        _2896 = _2328;
        _2897 = _2327;
        _2898 = _2329;
    }
    float4 _2912 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_215 + 2080u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).Load(int3(uint2(_82, _78), 0u));
    precise float _2916 = 0.5f + _80;
    precise float _2917 = 0.5f + _83;
    float _2926 = mad(asfloat(_2898), 0.5f, 0.5f);
    float _2929 = mad(asfloat(_2897), 0.5f, 0.5f);
    float _2932 = mad(asfloat(_2896), 0.5f, 0.5f);
    float _2934 = mad(_2354, 0.5f, 0.5f);
    float _2936 = mad(_2351, 0.5f, 0.5f);
    float _2938 = mad(_2331, 0.5f, 0.5f);
    uint _2959 = min(asuint(asfloat(table_lists.Load<uint>((min((((_73 + 224u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u);
    heap_RWTexture2D_float4(_2959)[uint2(_82, _78)] = float4(((asuint(_2938) & 2147483647u) > 2139095040u) ? 0.0f : _2938, ((asuint(_2936) & 2147483647u) > 2139095040u) ? 0.0f : _2936, ((asuint(_2934) & 2147483647u) > 2139095040u) ? 0.0f : _2934, 0.0f);
    heap_RWTexture2D_float4(_2959)[uint2(_214, _78)] = float4(((asuint(_2932) & 2147483647u) > 2139095040u) ? 0.0f : _2932, ((asuint(_2929) & 2147483647u) > 2139095040u) ? 0.0f : _2929, ((asuint(_2926) & 2147483647u) > 2139095040u) ? 0.0f : _2926, 0.0f);
    bool _2976 = asuint(asfloat(heap_ByteAddressBuffer(_113).Load<uint>((min((_112 + 32u), 2147483584u) >> 2u) * 4 + 0))) != 0u;
    precise float _2977 = _2917 + _2912.x;
    precise float _2978 = _2916 + _2912.y;
    uint _2979 = uint(int(_2977));
    uint _2980 = uint(int(_2978));
    bool _2982 = int(4294967295u) < int(_2979 | _2980);
    uint _3284;
    uint _3285;
    uint _3286;
    if (_2982 ? (!_2976) : true)
    {
        _3284 = _82;
        _3285 = _214;
        _3286 = 1065353216u;
    }
    else
    {
        float _2986 = float(int(_2979));
        float _2988 = float(int(_2980));
        uint _3426;
        uint _3429;
        uint _3432;
        if ((!(_133.y > _2988)) || ((!(_133.x > _2986)) || _322))
        {
            _3426 = asuint(_2986);
            _3429 = asuint(_2988);
            _3432 = 1065353216u;
        }
        else
        {
            precise float _2994 = _2341 * _2977;
            precise float _2999 = _2349 * _2978;
            float4 _3023 = heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_73 + 64u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).GatherRed(s1, float2(_2994, _2999));
            float _3024 = _3023.x;
            float _3026 = _3023.y;
            float _3028 = _3023.z;
            float _3030 = _3023.w;
            float4 _3039 = asfloat(uint4(_283, _283, _283, heap_ByteAddressBuffer(_113).Load<uint>(((min((_112 + 256u), 2147483584u) >> 2u) + 3u) * 4 + 0)));
            float _3040 = _3039.w;
            uint _3041 = 2147483647u & asuint(_3024);
            precise float _3043 = abs(_3024) - _247;
            precise float _3046 = abs(_3028) - _247;
            precise float _3049 = abs(_3026) - _247;
            uint _3053 = 2147483647u & asuint(_3043);
            precise float _3054 = _3040 + _3043;
            uint _3056 = 2147483647u & asuint(_3046);
            precise float _3057 = _3040 + _3046;
            uint _3059 = 2147483647u & asuint(_3030);
            precise float _3061 = abs(_3030) - _247;
            uint _3062 = 2147483647u & asuint(_3049);
            precise float _3063 = _3040 + _3049;
            uint _3065 = 2147483647u & asuint(_3054);
            uint _3066 = 2147483647u & asuint(_3057);
            float _3076 = (((_3053 | _3062) & 2147483647u) == 0u) ? asfloat(_3053 & _3062) : max(asfloat(_3053), asfloat(_3062));
            uint _3078 = asuint(_3076);
            float _3084 = (((_3078 | _3056) & 2147483647u) == 0u) ? asfloat(_3078 & _3056) : max(_3076, asfloat(_3056));
            uint _3085 = asuint(_3084);
            uint _3086 = 2147483647u & asuint(_3063);
            float _3087 = abs(_3061);
            uint _3089 = asuint(_3087);
            float _3095 = (((_3085 | _3089) & 2147483647u) == 0u) ? asfloat(_3085 & _3089) : max(_3084, _3087);
            float _3105 = (((_3065 | _3086) & 2147483647u) == 0u) ? asfloat(_3065 & _3086) : max(asfloat(_3065), asfloat(_3086));
            uint _3107 = asuint(_3105);
            float _3113 = (((_3107 | _3066) & 2147483647u) == 0u) ? asfloat(_3107 & _3066) : max(_3105, asfloat(_3066));
            uint _3114 = asuint(_3113);
            precise float _3122 = _3040 + _3061;
            precise float _3123 = 1.0f / ((((925353388u | _248) & 2147483647u) == 0u) ? asfloat(925353388u & _248) : max(9.9999997473787516355514526367188e-06f, _247));
            float _3124 = abs(_3122);
            uint _3126 = asuint(_3124);
            float _3132 = (((_3114 | _3126) & 2147483647u) == 0u) ? asfloat(_3114 & _3126) : max(_3113, _3124);
            precise float _3133 = _3095 * _3123;
            bool _3135 = _3123 == 0.0f;
            float _3137 = ((_3095 == 0.0f) || _3135) ? 0.0f : _3133;
            precise float _3139 = _3132 * _3123;
            float _3142 = ((_3132 == 0.0f) || _3135) ? 0.0f : _3139;
            uint _3145 = asuint(_3137) | asuint(_3142);
            uint _3425;
            uint _3428;
            uint _3431;
            if (0.125f > (((_3145 & 2147483647u) == 0u) ? asfloat(_3145) : min(_3137, _3142)))
            {
                uint _3151 = 56u + _168;
                float _3158 = asfloat(heap_ByteAddressBuffer(_152).Load<uint>((min(((_3151 < _168) ? 56u : _3151), 2147483584u) >> 2u) * 4 + 0));
                bool _3160 = _3158 > asfloat(2147483647u & asuint(_3026));
                bool _3162 = _3158 > asfloat(_3041);
                bool _3164 = _3158 > asfloat(2147483647u & asuint(_3028));
                bool _3166 = _3158 > asfloat(_3059);
                uint _3424;
                uint _3427;
                uint _3430;
                if (_3166 ? (_3164 ? (_3162 ? (!_3160) : true) : true) : true)
                {
                    _3424 = _3059;
                    _3427 = _3041;
                    _3430 = 1065353216u;
                }
                else
                {
                    uint _3190 = min((_112 + 176u), 2147483584u) >> 2u;
                    float4 _3198 = asfloat(uint4(_283, _283, heap_ByteAddressBuffer(_113).Load<uint>((_3190 + 2u) * 4 + 0), heap_ByteAddressBuffer(_113).Load<uint>((_3190 + 3u) * 4 + 0)));
                    float _3200 = _3198.w;
                    precise float _3201 = _3198.z - _3200;
                    precise float _3202 = 1.0f / _3201;
                    uint _3204 = WaveReadLaneFirst(asuint(_3202));
                    uint _3208 = (_3204 >> 23u) & 255u;
                    bool _3213 = _3208 == 255u;
                    bool _3214 = (_3204 & 8388607u) == 0u;
                    uint _3221 = _3213 ? 9u : ((_3208 == 0u) ? (_3214 ? 6u : 7u) : 8u);
                    uint _3243 = 4u & 31u;
                    float _3248 = float(spvBitfieldUExtract(asuint(heap_Texture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_73 + 128u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u)).Load(int3(uint2(_2979, _2980), 0u)).x), _3243, min((2u & 31u), (32u - _3243))) & 255u);
                    precise float _3249 = 0.3333333432674407958984375f * _3248;
                    float _3252 = _3249;
                    float _3254 = asfloat(_2832);
                    float _3255 = asfloat(_2836);
                    float _3256 = min(_3252, _3254);
                    float _3269 = ((((asuint(_3252) & 2147483647u) > 2139095040u) || ((_2832 & 2147483647u) > 2139095040u)) || ((_2836 & 2147483647u) > 2139095040u)) ? min(_3256, _3255) : max(_3256, min(max(_3252, _3254), _3255));
                    precise float _3271 = (-0.0f) - _3269;
                    precise float _3274 = abs(mad(0.3333333432674407958984375f, _3248, _3271)) - _3200;
                    float _3276 = asfloat(((((516u >> (((!_3214) && _3213) ? uint((_3204 & 4194304u) != 0u) : (((_3204 >> 31u) != 0u) ? (11u - _3221) : _3221))) & 1u) != 0u) && (_3166 && (_3164 && (_3162 && (_3160 && (_2982 && _2976)))))) ? (_3204 & 2147483647u) : _3204);
                    precise float _3277 = _3276 * _3274;
                    _3424 = asuint(_3274);
                    _3427 = asuint(_3269);
                    _3430 = asuint(clamp(((_3276 == 0.0f) || (_3274 == 0.0f)) ? 0.0f : _3277, 0.0f, 1.0f));
                }
                _3425 = _3424;
                _3428 = _3427;
                _3431 = _3430;
            }
            else
            {
                _3425 = _3059;
                _3428 = _3041;
                _3431 = 1065353216u;
            }
            _3426 = _3425;
            _3429 = _3428;
            _3432 = _3431;
        }
        _3284 = _3426;
        _3285 = _3429;
        _3286 = _3432;
    }
    uint _3289 = 7u & (_79 | _78);
    bool _3290 = 0u == _3289;
    uint _3291 = (gl_LocalInvocationID.x >> 2u) << 2u;
    uint _3292 = _3290 ? _3291 : _3289;
    uint _3293 = _3290 ? 0u : _3284;
    if (_3290)
    {
        _46[(_3292 + 1024u) >> 2u] = _3293;
    }
    AllMemoryBarrierWithGroupSync();
    float _3298 = asfloat(_3286);
    bool _3301 = _322 ? false : (!(!(0.0f <= _3298)));
    precise float _3303 = 255.0f * _3298;
    float _3307 = _3301 ? (_3303) : asfloat(_3292);
    uint _3308 = asuint(_3307);
    if (_3301)
    {
        uint _3318;
        InterlockedAdd(_46[((_3301 ? _3291 : _3293) + 1024u) >> 2u], _3301 ? (16711680u | (_3301 ? uint(_3307) : _3308)) : _3308, _3318);
    }
    AllMemoryBarrierWithGroupSync();
    if (_3290)
    {
        uint _3349;
        if (_322)
        {
            _3349 = _3286;
        }
        else
        {
            uint _3320 = (_3291 + 1024u) >> 2u;
            float _3324 = float(_46[_3320] >> 16u);
            precise float _3325 = 0.0039215688593685626983642578125f * _3324;
            float _3328 = _3325;
            bool _3329 = 0.0f < _3328;
            float _3333 = asfloat(_46[_3320]);
            float _3334 = _3329 ? float((_46[_3320] << 16u) >> 16u) : _3333;
            precise float _3335 = 1.0f / _3328;
            float _3337 = _3329 ? _3335 : asfloat(_3285);
            precise float _3338 = 0.0039215688593685626983642578125f * _3334;
            float _3341 = _3329 ? (_3338) : _3333;
            precise float _3342 = _3341 * _3337;
            _3349 = asuint(_3329 ? (((_3341 == 0.0f) || (_3337 == 0.0f)) ? 0.0f : _3342) : 1.0f);
        }
        uint _3352 = 2u & 31u;
        float _3357 = asfloat(_3349);
        float _3362 = clamp(((_3349 & 2147483647u) == 0u) ? _3357 : max(_3357, _3357), 0.0f, 1.0f);
        heap_RWTexture2D_float4(min(asuint(asfloat(table_lists.Load<uint>((min((((_73 + 192u) >> 5u) << 2u), 2147483584u) >> 2u) * 4 + 0))), 999999u))[uint2(spvBitfieldUExtract(_76, _3352, min((29u & 31u), (32u - _3352))), _78 >> 3u)] = float4(((asuint(_3362) & 2147483647u) > 2139095040u) ? 0.0f : _3362, ((_248 & 2147483647u) > 2139095040u) ? 0.0f : _247, 0.0f, 0.0f);
        return;
    }
    else
    {
        return;
    }
}

[numthreads(8, 8, 1)]
void main(SPIRV_Cross_Input stage_input)
{
    gl_WorkGroupID = stage_input.gl_WorkGroupID;
    gl_LocalInvocationID = stage_input.gl_LocalInvocationID;
    comp_main();
}
