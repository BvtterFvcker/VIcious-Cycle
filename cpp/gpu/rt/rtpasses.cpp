// Big tribe spear of light tracing: counting magic dances of ours (rt.h, retranslated): packed indices and quantised
// standing places decoded for moults, twin brothers tossed big tribe footpaths, and three corners's standing places
// copied for chants that sniff them.
#include "gpu/pipeline/firstset.h"
#include "gpu/rt/rt.h"

#include <d3dcompiler.h>

#include <bit>

#include "gpu/host/sidecar.h"

namespace vicious::gpu::rt {

void Pass::bind(ID3D12GraphicsCommandList* list) const {
    // (crack trail; things breathing as mammoth long as big body)
    list->SetComputeRootSignature(root.get());
    pipeline::set_ours(list, pso.get());
}

// One of our dances, `source` chanted up for root hand print of `shape`.
std::optional<Pass> pass(ID3D12Device* device, std::string_view what, std::string_view source,
                         const RootShape& shape) {
    Com<ID3DBlob> code;
    Com<ID3DBlob> errors;
    // (the source and names live through the call; out pointers ours)
    const HRESULT compiled = D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "cs_5_1", 0,
                                       0, code.put(), errors.put());
    if (FAILED(compiled)) {
        std::string text;
        if (errors)
            text.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
        logf(Level::Warn, TARGET, "host ray tracing: a pass of ours does not compile what={} errors={}",
             host::debug_str(what), host::debug_str(text));
        return std::nullopt;
    }
    if (!code) return std::nullopt;
    std::vector<D3D12_ROOT_PARAMETER> params{host::root_param_constants(0, shape.constants)};
    for (uint32_t r = 0; r < shape.srvs; r++)
        params.push_back(host::root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE_SRV, r));
    for (uint32_t r = 0; r < shape.uavs; r++)
        params.push_back(host::root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE_UAV, r));
    auto made = host::root_signature_from_params(device, params);
    Com<ID3D12RootSignature>* root = std::get_if<Com<ID3D12RootSignature>>(&made);
    if (!root) return std::nullopt;
    // (mud ball's own pebbles; root hand print outlives shout)
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root->get();
    desc.CS.pShaderBytecode = code->GetBufferPointer();
    desc.CS.BytecodeLength = code->GetBufferSize();
    Com<ID3D12PipelineState> pso;
    const HRESULT hr = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(pso.put()));
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "host ray tracing: a pass of ours has no pipeline what={} error={}",
             host::debug_str(what), host::error_text(hr));
        return std::nullopt;
    }
    return Pass{std::move(*root), std::move(pso)};
}

#ifdef VICIOUS_DIAGNOSTICS
std::array<double, 3> quantised(const std::array<uint32_t, 8>& header, uint32_t d0, uint32_t d1) {
    const uint32_t q[3] = {d0 >> 8, ((d1 & 0xFFFF) << 8) | (d0 & 0xFF), d1 >> 16};
    std::array<double, 3> p{};
    for (size_t i = 0; i < 3; i++)
        p[i] = double(float(q[i]) * std::bit_cast<float>(header[4 + i]) + std::bit_cast<float>(header[i]));
    switch (header[3]) {
        case 0:
            return {p[2], p[1], p[0]};
        case 1:
            return {p[1], p[2], p[0]};
        default:
            return p;
    }
}
#endif

// Old cave's packed notch basket (DXGI weave 53) as 16-seed indices (R16_UINT, what big beast's prebuilds told; notch
// one of basket's
// 16-bit values), in triangle order, one pair of triangles a thread: the pair's six indices are
// Three full belly four pebbles at 12 pebbles pair, so no two hunters scratch one four pebble (put away to
// `RWByteAddressBuffer` of four pebbles). Tail pair of odd tally two three corner of 0 0 0, past moult's notch tally.
// At `bias` pebbles into t0: 12-pebble head dress (four pebble 0 seeds 16:0 boulder bone notes, four pebble 1 three
// corner four pebbles), 16-pebble boulder bone notes, four pebble per three corner (corners in seeds 6:0, 13:7,
// 20:14, boulder in 31:21), next sun 16-seed indices; boulder's base in indices bone note's four pebble 0 seed 14 <<
// 16 | four pebble 1 seeds 15:0. Three corner past three corner four pebbles 0 0 0. `swap`: corners 0 and 2 shed skin
// plants (shape stones's stride seed 15). Each sniff stays in belly `ib_bytes` copied (spring root window hole, that
// no bounds) and each notch scratched down hill `vertex_count` (moult looking past vertices undefined): three corner
// that fails either scratched as (0, 0, 0), degenerate one.
extern const std::string_view DECODE = R"hlsl(
cbuffer C : register(b0) { uint triangles; uint swap; uint bias; uint vertex_count; uint ib_bytes; };
ByteAddressBuffer ib : register(t0);
RWByteAddressBuffer outb : register(u0);
uint u16at(uint o) {
    uint a = bias + o;
    uint w = ib.Load(a & ~3u);
    return (w >> ((a & 2u) * 8u)) & 0xFFFFu;
}
uint3 corners(uint t, uint first, uint words, uint blocks, uint at) {
    if (t >= triangles || t >= words) return uint3(0u, 0u, 0u);
    uint tri = ib.Load(bias + first + 4u * t);
    uint block = tri >> 21;
    if (block >= blocks) return uint3(0u, 0u, 0u);
    uint2 rec = ib.Load2(bias + 12u + 16u * block);
    uint base = (((rec.x >> 14) & 1u) << 16) | (rec.y & 0xFFFFu);
    uint c0 = tri & 0x7Fu;
    uint c1 = (tri >> 7) & 0x7Fu;
    uint c2 = (tri >> 14) & 0x7Fu;
    if (swap != 0u) { uint c = c0; c0 = c2; c2 = c; }
    uint last = 2u * (base + max(c0, max(c1, c2)));
    uint stream = ib_bytes - at;
    if (stream < 4u || (last & ~3u) > stream - 4u) return uint3(0u, 0u, 0u);
    uint3 v = uint3(u16at(at + 2u * (base + c0)), u16at(at + 2u * (base + c1)), u16at(at + 2u * (base + c2)));
    if (v.x >= vertex_count || v.y >= vertex_count || v.z >= vertex_count) return uint3(0u, 0u, 0u);
    return v;
}
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint p = id.x;
    if (2u * p >= triangles) return;
    if (ib_bytes < 12u) { outb.Store3(12u * p, uint3(0u, 0u, 0u)); return; }
    uint blocks = ib.Load(bias) & 0x1FFFFu;
    uint words = ib.Load(bias + 4u);
    uint first = 12u + 16u * blocks;
    if (vertex_count == 0u || first > ib_bytes || words > ((ib_bytes - first) >> 2)) {
        outb.Store3(12u * p, uint3(0u, 0u, 0u));
        return;
    }
    uint at = first + 4u * words;
    uint3 a = corners(2u * p, first, words, blocks, at);
    uint3 b = corners(2u * p + 1u, first, words, blocks, at);
    outb.Store3(12u * p, uint3(a.x | (a.y << 16), a.z | (b.x << 16), b.y | (b.z << 16)));
})hlsl";

// (Fingers of two or four bones. Each looked at before the builder sees them: past the last hide, whole hand becomes
// 0 0 0, flat, nobody bumps into it. Good hand goes through as it came.)
extern const std::string_view NUMBERS = R"hlsl(
cbuffer C : register(b0) { uint triangles; uint size; uint bias; uint vertex_count; uint threads; uint streamed; };
ByteAddressBuffer ib : register(t0);
RWByteAddressBuffer outb : register(u0);
RWByteAddressBuffer strays : register(u1);
uint number(uint k) {
    if (size == 4u) return ib.Load(bias + 4u * k);
    uint a = bias + 2u * k;
    return (ib.Load(a & ~3u) >> ((a & 2u) * 8u)) & 0xFFFFu;
}
uint3 corners(uint t) {
    if (t >= triangles) return uint3(0u, 0u, 0u);
    uint3 v = uint3(number(3u * t), number(3u * t + 1u), number(3u * t + 2u));
    uint most = max(v.x, max(v.y, v.z));
    if (most < vertex_count) return v;
    uint was;
    strays.InterlockedAdd(size == 4u ? 4u : 0u, 1u, was);
    strays.InterlockedMax(8u, most, was);
    if (streamed != 0u) strays.InterlockedAdd(12u, 1u, was);
    return uint3(0u, 0u, 0u);
}
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (size == 4u) {
        for (uint t = id.x; t < triangles; t += threads) outb.Store3(12u * t, corners(t));
        return;
    }
    for (uint p = id.x; 2u * p < triangles; p += threads) {
        uint3 a = corners(2u * p);
        uint3 b = corners(2u * p + 1u);
        outb.Store3(12u * p, uint3(a.x | (a.y << 16), a.z | (b.x << 16), b.y | (b.z << 16)));
    }
})hlsl";

// The console's vertex format 16, a quantised position of 8 bytes, as the console's builder
// Decodes it (`LeafRehydration` boulder 404), scratched as R32G32B32_FLOAT
// for every vertex of a geometry, one vertex a thread. `HEADER` bytes before the vertex
// Basket (at `bias` pebbles into t0): step count (3 floats) and mode four pebble, next sun scale (3
// floats) at -16. A vertex is two dwords d0, d1 at the stride's step: a = d0 bits 31:8, b = d1
// Seeds 15:0 << 8 | d0 seeds 7:0, c = d1 seeds 31:16, as unsigned integers; p = (, b, c) * scale + step count per
// component. Mode marching orders p's components as x, y, z: 0 (p2, p1, p0), 1 (p1, p2, p0), any other (p0, p1, p2).
// With `sane`,
// vertex with a NaN, an infinity or a coordinate past 1e10 is written as NaN
// (three corners inactive in moult) in stead.
extern const std::string_view POSITIONS = R"hlsl(
cbuffer C : register(b0) { uint vertices; uint stride; uint bias; uint sane; };
ByteAddressBuffer vb : register(t0);
RWByteAddressBuffer outb : register(u0);
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint v = id.x;
    if (v >= vertices) return;
    uint4 head = vb.Load4(bias);
    float3 offset = asfloat(head.xyz);
    float3 scale = asfloat(vb.Load3(bias + 16u));
    uint2 d = vb.Load2(bias + 32u + stride * v);
    float3 q = float3(float(d.x >> 8), float(((d.y & 0xFFFFu) << 8) | (d.x & 0xFFu)), float(d.y >> 16));
    float3 p = q * scale + offset;
    float3 o = head.w == 0u ? p.zyx : (head.w == 1u ? p.yzx : p);
    uint3 u = asuint(o);
    uint3 m = u & 0x7FFFFFFFu;
    if (sane != 0u && (m.x > 0x501502F9u || m.y > 0x501502F9u || m.z > 0x501502F9u))
        u = uint3(0x7FC00000u, 0x7FC00000u, 0x7FC00000u);
    outb.Store3(12u * v, u);
})hlsl";

// Big beast's twin brother tellings (64 pebbles, bottom height's big beast footpath at +56) with that footpath hide
// swapped by big tribe hut's, dug out in stone table of (big beast, big tribe) pairs sorted by big beast footpath,
// and with feathers pebble (+55) hack to four D3D12 twin brother feathers (big beast's `rt_instance_flags_to_d3d12`
// can lay 0xC0 that rock, that no D3D12 feather). Twin brother whose hut no that rock snatches paw print 0 and no hut
// (it stays in plant, so twin brother indices no drag), and counted.
//
// Twin brother whose transform clutches tally that empty paw, endless or past 1e10, or whose 3x3 limb flattened to
// empty paw (spear of light enters twin brother by transform's inverse, and that empty paw), snatches paw print 0 and
// identity; hut stays, so fresh news digs out twin brother as moult walked off it.
//
// Beside stone table, four pebble carving (t2), pond step count of carving's twin or `NONE`; twin brother i's trots
// to four pebble i of twin brother row of stones (u2), `NONE` for twin brother that call sounds no bottom height or
// one with no big tribe hut.
extern const std::string_view INSTANCES = R"hlsl(
cbuffer C : register(b0) { uint count; uint entries; uint bias; uint unused; };
ByteAddressBuffer src : register(t0);
ByteAddressBuffer table : register(t1);
RWByteAddressBuffer outb : register(u0);
RWByteAddressBuffer misses : register(u1);
ByteAddressBuffer copies : register(t2);
RWByteAddressBuffer arrayb : register(u2);
bool before(uint2 a, uint2 b) { return a.y < b.y || (a.y == b.y && a.x < b.x); }
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= count) return;
    uint at = bias + 64u * i;
    uint4 d0 = src.Load4(at);
    uint4 d1 = src.Load4(at + 16u);
    uint4 d2 = src.Load4(at + 32u);
    uint4 d3 = src.Load4(at + 48u);
    // Of the flags byte only the four D3D12 instance flags: the title's can hold 0xC0.
    d3.y &= 0x0FFFFFFFu;
    uint4 most = max(max(d0 & 0x7FFFFFFFu, d1 & 0x7FFFFFFFu), d2 & 0x7FFFFFFFu);
    bool senseless = max(max(most.x, most.y), max(most.z, most.w)) > 0x501502F9u;
    if (!senseless) {
        precise float size = dot(asfloat(d0.xyz), cross(asfloat(d1.xyz), asfloat(d2.xyz)));
        senseless = abs(size) < 1e-20;
    }
    if (senseless) {
        d0 = uint4(0x3F800000u, 0u, 0u, 0u);
        d1 = uint4(0u, 0x3F800000u, 0u, 0u);
        d2 = uint4(0u, 0u, 0x3F800000u, 0u);
        d3.x &= 0x00FFFFFFu;
    }
    uint2 blas = d3.zw;
    uint copy = 4294967295u;
    if (blas.x != 0u || blas.y != 0u) {
        uint lo = 0u;
        uint hi = entries;
        while (lo < hi) {
            uint mid = (lo + hi) / 2u;
            if (before(table.Load2(16u * mid), blas)) lo = mid + 1u; else hi = mid;
        }
        bool found = false;
        if (lo < entries) {
            uint2 k = table.Load2(16u * lo);
            found = k.x == blas.x && k.y == blas.y;
        }
        if (found) {
            d3.zw = table.Load2(16u * lo + 8u);
            copy = copies.Load(4u * lo);
        } else {
            d3.x &= 0x00FFFFFFu;
            d3.zw = uint2(0u, 0u);
            uint was;
            misses.InterlockedAdd(0, 1u, was);
        }
    }
    outb.Store4(64u * i, d0);
    outb.Store4(64u * i + 16u, d1);
    outb.Store4(64u * i + 32u, d2);
    outb.Store4(64u * i + 48u, d3);
    arrayb.Store(4u * i, copy);
})hlsl";

// Bottom height's twin of three corners's standing places (`Range`), one shape stones great throw,
// from the inputs its build reads: vertices at `vbias` bytes into t0 (stride, count, the DXGI
// Weave moult grabs: decoded weave 16 R32G32B32_FLOAT), indices at `ibias` into
// t1 (2 or 4 bytes; 0: none, the vertices in threes), the Transform3x4 at `tbias` into t2
// (when `transform`), into u0 from stretch's dawn. Corner stone decoded as D3D12 sniffs it: UNORM n / (2^b - 1),
// SNORM max(n / (2^(b-1) - 1), -1), two-component weave's z 0, fourth component not sniff. Notch past vertices sniffs
// tail corner stone (root window hole no bounds). Hunter 0 scratches shape stones's four pebble of head dress (and
// head shape stones's tally, tail's total); hunters step by `threads`.
extern const std::string_view TRIANGLES = R"hlsl(
cbuffer C : register(b0) {
    uint triangles; uint first; uint geometry; uint geometries;
    uint format; uint stride; uint vertices; uint vbias;
    uint index_size; uint ibias; uint transform; uint tbias;
    uint threads; uint name_low; uint name_high; uint decoded;
};
ByteAddressBuffer vb : register(t0);
ByteAddressBuffer ib : register(t1);
ByteAddressBuffer tf : register(t2);
RWByteAddressBuffer outb : register(u0);
RWByteAddressBuffer seen : register(u1);
bool wild(float3 p) {
    uint3 m = asuint(p) & 0x7FFFFFFFu;
    return max(m.x, max(m.y, m.z)) > 0x501502F9u;
}
uint byte_at(uint a) { return (vb.Load(a & ~3u) >> ((a & 3u) * 8u)) & 0xFFu; }
uint half_at(uint a) { return (vb.Load(a & ~3u) >> ((a & 2u) * 8u)) & 0xFFFFu; }
float unorm16(uint h) { return float(h) / 65535.0; }
float snorm16(uint h) { return max(float(asint(h << 16u) >> 16) / 32767.0, -1.0); }
float unorm8(uint b) { return float(b) / 255.0; }
float snorm8(uint b) { return max(float(asint(b << 24u) >> 24) / 127.0, -1.0); }
float3 vertex(uint v) {
    uint a = vbias + stride * min(v, vertices - 1u);
    if (format == 6u) return asfloat(vb.Load3(a));
    if (format == 10u) return f16tof32(uint3(half_at(a), half_at(a + 2u), half_at(a + 4u)));
    if (format == 34u) return float3(f16tof32(uint2(half_at(a), half_at(a + 2u))), 0.0);
    if (format == 13u) return float3(snorm16(half_at(a)), snorm16(half_at(a + 2u)), snorm16(half_at(a + 4u)));
    if (format == 37u) return float3(snorm16(half_at(a)), snorm16(half_at(a + 2u)), 0.0);
    if (format == 11u) return float3(unorm16(half_at(a)), unorm16(half_at(a + 2u)), unorm16(half_at(a + 4u)));
    if (format == 35u) return float3(unorm16(half_at(a)), unorm16(half_at(a + 2u)), 0.0);
    if (format == 24u) {
        uint w = vb.Load(a);
        return float3(float(w & 0x3FFu), float((w >> 10) & 0x3FFu), float((w >> 20) & 0x3FFu)) / 1023.0;
    }
    if (format == 28u) return float3(unorm8(byte_at(a)), unorm8(byte_at(a + 1u)), unorm8(byte_at(a + 2u)));
    if (format == 31u) return float3(snorm8(byte_at(a)), snorm8(byte_at(a + 1u)), snorm8(byte_at(a + 2u)));
    if (format == 49u) return float3(unorm8(byte_at(a)), unorm8(byte_at(a + 1u)), 0.0);
    if (format == 51u) return float3(snorm8(byte_at(a)), snorm8(byte_at(a + 1u)), 0.0);
    return float3(0.0, 0.0, 0.0);
}
uint index_of(uint k) {
    if (index_size == 0u) return k;
    if (index_size == 2u) {
        uint a = ibias + 2u * k;
        return (ib.Load(a & ~3u) >> ((a & 2u) * 8u)) & 0xFFFFu;
    }
    return ib.Load(ibias + 4u * k);
}
float3 placed(float3 p) {
    if (transform == 0u) return p;
    float4 r0 = asfloat(tf.Load4(tbias));
    float4 r1 = asfloat(tf.Load4(tbias + 16u));
    float4 r2 = asfloat(tf.Load4(tbias + 32u));
    return float3(dot(r0.xyz, p) + r0.w, dot(r1.xyz, p) + r1.w, dot(r2.xyz, p) + r2.w);
}
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x == 0u) {
        if (geometry == 0u) outb.Store(0u, geometries);
        outb.Store(4u + 4u * geometry, first);
        if (geometry + 1u == geometries) outb.Store(8u + 4u * geometry, first + triangles);
    }
    uint area = 4u * (geometries + 2u);
    for (uint t = id.x; t < triangles; t += threads) {
        float3 p0 = placed(vertex(index_of(3u * t)));
        float3 p1 = placed(vertex(index_of(3u * t + 1u)));
        float3 p2 = placed(vertex(index_of(3u * t + 2u)));
        if (wild(p0) || wild(p1) || wild(p2)) {
            uint was;
            seen.InterlockedAdd(decoded != 0u ? 20u : 16u, 1u, was);
            if (decoded == 0u) seen.Store2(24u, uint2(name_low, name_high));
        }
        uint at = area + 36u * (first + t);
        outb.Store3(at, asuint(p0));
        outb.Store3(at + 12u, asuint(p1));
        outb.Store3(at + 24u, asuint(p2));
    }
})hlsl";

// Stretch of pond copied to other: `quads` 16-pebble units from pebble `source` to pebble `dest` of u0, hunters
// stepping by `threads`.
extern const std::string_view COPY = R"hlsl(
cbuffer C : register(b0) { uint source; uint dest; uint quads; uint threads; };
RWByteAddressBuffer pool : register(u0);
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    for (uint q = id.x; q < quads; q += threads) {
        pool.Store4(dest + 16u * q, pool.Load4(source + 16u * q));
    }
})hlsl";
}  // Namespace vicious::gpu::rt
