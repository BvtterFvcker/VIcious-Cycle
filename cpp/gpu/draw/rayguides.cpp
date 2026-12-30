// What Ray Reconstruction wants to know besides the picture (VICIOUS_RAY_RECONSTRUCTION=1,
// the player's choice; cpp/gpu/present/dlss.cpp hands it on): the surfaces'
// colours, how much they mirror, the way they face with how rough they are, and
// how far away what they mirror is.
//
// The title has all of it. Its surfaces are the six targets bound at once with
// their depth, known by their formats; the camera and how far the mirrored rays
// went stand in the table of the program that joins those rays into a picture.
// Right behind that program the surfaces are sure to be whole and readable, so
// the guides are made there, into textures of the layer's that the upscaler
// reads later in the frame. Water and glass are drawn after the surfaces and
// stand before them: behind the programs that join their rays, their own way
// of facing, roughness and distances take the place of what lies behind.
#ifdef VICIOUS_DIAGNOSTICS
#include "core/tally.h"
#endif
#include "gpu/draw/draw.h"

#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "bridge/gpudraw.h"
#include "bridge/gpuhost.h"
#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "gpu/commands/barriers.h"
#include "gpu/descriptor/host.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::draw {

namespace {

using resource::Com;

const Object* obj(size_t p) { return reinterpret_cast<const Object*>(p); }

constexpr size_t POOL_PICTURES = 8;
constexpr const char* SAID = "vicious_gpu::host";
// The program's own table (root parameter 1) and the one all programs read (0).
constexpr uint32_t DWORDS = 8, DISTANCES_AT = 2, RAYS_AT = 4, CAMERA_AT = 11, DEPTH_AT = 94;
// The same of water (its surface, that one's depth, the rays' distances and words; the frame's numbers all programs
// read, and there what is added to its roughness) and of glass (its layer, among what all programs read).
constexpr uint32_t WATER_AT = 12, WATER_DEPTH_AT = 4, WATER_DISTANCES_AT = 2, WATER_RAYS_AT = 6, FRAME_AT = 129, ROUGHER_AT = 0x264;
constexpr uint32_t GLASS_AT = 117, GLASS_DISTANCES_AT = 2, GLASS_RAYS_AT = 5;
constexpr uint32_t READS = 7, WRITES = 4, VIEWS = READS + WRITES, KEPT_RUNS = 17, PLACES = 192, WORDS = 18, MAKES = 64;
static_assert(VIEWS * KEPT_RUNS <= PLACES && PLACES % 64 == 0);
// The targets' formats: colours, smoothness with the way they face, what they mirror head on, and three more.
constexpr std::array<uint32_t, 6> SURFACES = {29, 28, 28, 28, 28, 28};
constexpr std::array<DXGI_FORMAT, WRITES> MADE = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                  DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16_FLOAT};

constexpr std::string_view SOURCE = R"hlsl(
#define RS "RootConstants(num32BitConstants=18, b0), DescriptorTable(SRV(t0, numDescriptors=7, flags=DESCRIPTORS_VOLATILE | DATA_VOLATILE), UAV(u0, numDescriptors=4, flags=DESCRIPTORS_VOLATILE | DATA_VOLATILE))"
bool finite_(float v) { return (asuint(v) & 0x7f800000u) != 0x7f800000u; }
cbuffer Constants : register(b0) {
    uint width;
    uint height;
    float nov;
    uint camera;
    float3 right;
    float scale_x;
    float3 up;
    float scale_y;
    float3 back;
    uint hit;
    float depth_scale;
    float depth_bias;
};
Texture2D<float4> albedo_in : register(t0);
Texture2D<float4> normals_in : register(t1);
Texture2D<float4> rough_in : register(t2);
Texture2D<float4> specular_in : register(t3);
Texture2D<float2> hit_in : register(t4);
Texture2D<uint> owner_in : register(t5);
Texture2D<float> depth_in : register(t6);
RWTexture2D<float4> albedo_out : register(u0);
RWTexture2D<float4> specular_out : register(u1);
RWTexture2D<float4> normals_out : register(u2);
RWTexture2D<float> hit_out : register(u3);
// The way a surface faces: x in the lower and y in the upper 12 bits of green, blue and alpha, folded as an octahedron.
float3 oct24(float3 gba) {
    uint3 b = (uint3)round(saturate(gba) * 255.0);
    uint p = b.x | (b.y << 8) | (b.z << 16);
    float2 e = float2((float)(p & 0xfff), (float)((p >> 12) & 0xfff)) / 2047.5 - 1.0;
    float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
    float t = saturate(-n.z);
    n.x -= n.x >= 0.0 ? t : -t;
    n.y -= n.y >= 0.0 ? t : -t;
    return n;
}
// How much a surface mirrors when seen from an angle (Ray Tracing Gems, chapter 32).
float3 EnvBRDFApprox2(float3 SpecularColor, float alpha, float NoV) {
    NoV = abs(NoV);
    float4 X;
    X.x = 1.f;
    X.y = NoV;
    X.z = NoV * NoV;
    X.w = NoV * X.z;
    float4 Y;
    Y.x = 1.f;
    Y.y = alpha;
    Y.z = alpha * alpha;
    Y.w = alpha * Y.z;
    float2x2 M1 = float2x2(0.99044f, -1.28514f, 1.29678f, -0.755907f);
    float3x3 M2 = float3x3(1.f, 2.92338f, 59.4188f, 20.3225f, -27.0302f, 222.592f, 121.563f, 626.13f, 316.627f);
    float2x2 M3 = float2x2(0.0365463f, 3.32707f, 9.0632f, -9.04756f);
    float3x3 M4 = float3x3(1.f, 3.59685f, -1.36772f, 9.04401f, -16.3174f, 9.22949f, 5.56589f, 19.7886f, -20.2123f);
    float bias = dot(mul(M1, X.xy), Y.xy) * rcp(dot(mul(M2, X.xyw), Y.xyw));
    float scale = dot(mul(M3, X.xy), Y.xy) * rcp(dot(mul(M4, X.xzw), Y.xyw));
    bias *= saturate(SpecularColor.g * 50);
    return mad(SpecularColor, max(0, scale), max(0, bias));
}
// Whether a ray went from here (bit 29: left out for the budget).
bool sent(uint word) {
    return (word & 0x20000000) == 0 && ((hit & 2u) == 0 || (word & 0x80000000) != 0);
}
// Points whose own ray says nothing take the distance of the nearest one on the same surface: up to two away where
// there is a ray for each point, else from the rays around, one for each four.
groupshared uint tile_need_halo;
groupshared float sm_hit[144];
groupshared float sm_z[144];
groupshared float3 sm_n[144];
[RootSignature(RS)]
[numthreads(8, 8, 1)]
void main(uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID, uint3 id : SV_DispatchThreadID) {
    uint corner = gtid.y * 8u + gtid.x;
    if (corner == 0u) {
        tile_need_halo = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    bool in_bounds = id.x < width && id.y < height;
    float4 normal_texel = 0.0;
    float3 albedo = 0.0;
    float3 specular = 0.0;
    bool is_unwritten = false;
    float3 n = float3(0.0, 0.0, 1.0);
    float length_squared = 0.0;
    float n_dot_v = nov;
    float depth_tol = 0.1;
    float z = 0.0;
    float hit_distance = 0.0;
    bool hit_valid = false;
    bool full = false;
    bool need_halo = false;
    uint2 grid = uint2(0, 0);
    if (in_bounds) {
        normal_texel = normals_in[id.xy];
        albedo = albedo_in[id.xy].rgb;
        specular = specular_in[id.xy].rgb;
        is_unwritten = !any(normal_texel.rgb) && !any(albedo) && !any(specular);
        if (!is_unwritten) {
            n = oct24(normal_texel.gba);
            length_squared = dot(n, n);
            n = length_squared > 1e-12 ? n * rsqrt(length_squared) : float3(0.0, 0.0, 1.0);
            if (camera != 0) {
                float2 ndc = float2(((float)id.x + 0.5) / width * 2.0 - 1.0, 1.0 - ((float)id.y + 0.5) / height * 2.0);
                float3 ray = normalize(ndc.x / scale_x * right + ndc.y / scale_y * up - back);
                n_dot_v = saturate(dot(n, -ray));
            }
            depth_tol = 0.01 / max(n_dot_v, 0.1);
            hit_valid = hit != 0 && length_squared > 1e-12;
            if (hit_valid) {
                hit_in.GetDimensions(grid.x, grid.y);
                full = all(grid == uint2(width, height));
                z = depth_scale / (depth_in[id.xy] + depth_bias);
                if (full && finite_(z) && z > 0.0) {
                    uint packed_owner = owner_in[id.xy];
                    bool left_out = (hit & 2u) != 0 && packed_owner != 0xffffffff && (packed_owner & 0xa0000000) == 0xa0000000;
                    if (sent(packed_owner)) {
                        float distance = hit_in[id.xy].x;
                        if ((hit & 2u) != 0 && distance < 0.0) {
                            hit_distance = 65504.0;
                        } else if (finite_(distance) && distance > 0.0 && distance < 65504.0 && any(normal_texel.rgb)) {
                            hit_distance = distance;
                        } else {
                            need_halo = true;
                        }
                    } else if (left_out) {
                        need_halo = true;
                    }
                }
            }
        }
    }
    if (need_halo) {
        tile_need_halo = 1u;
    }
    GroupMemoryBarrierWithGroupSync();
    if (tile_need_halo != 0u) {
        int2 tile_base = int2(gid.xy) * 8 - 2;
        for (uint idx = corner; idx < 144u; idx += 64u) {
            uint ty = idx / 12u;
            uint tx = idx - ty * 12u;
            int2 at = tile_base + int2(tx, ty);
            float sh = 0.0;
            float sz = 0.0;
            float3 sn = 0.0;
            if (at.x >= 0 && at.y >= 0 && at.x < int(width) && at.y < int(height)) {
                uint po = owner_in[at];
                if (sent(po)) {
                    float d = hit_in[at].x;
                    bool gone = (hit & 2u) != 0 && d < 0.0;
                    if (gone || (finite_(d) && d > 0.0 && d < 65504.0)) {
                        float oz = depth_scale / (depth_in[at] + depth_bias);
                        if (finite_(oz) && oz > 0.0) {
                            float4 nt = normals_in[at];
                            if (any(nt.rgb)) {
                                float3 on = oct24(nt.gba);
                                float ol = dot(on, on);
                                if (ol > 1e-12) {
                                    sh = gone ? 65504.0 : d;
                                    sz = oz;
                                    sn = on * rsqrt(ol);
                                }
                            }
                        }
                    }
                }
            }
            sm_hit[ty * 12u + tx] = sh;
            sm_z[ty * 12u + tx] = sz;
            sm_n[ty * 12u + tx] = sn;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (!in_bounds) {
        return;
    }
    if (is_unwritten) {
        albedo_out[id.xy] = float4(0.5, 0.5, 0.5, 1.0);
        specular_out[id.xy] = float4(0.0, 0.0, 0.0, 1.0);
        normals_out[id.xy] = float4(0.0, 0.0, 0.0, 0.0);
        hit_out[id.xy] = 65504.0;
        return;
    }
    if (need_halo) {
        const int2 offsets[24] = {
            int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1),
            int2(-1, -1), int2(-1, 1), int2(1, -1), int2(1, 1),
            int2(-2, 0), int2(2, 0), int2(0, -2), int2(0, 2),
            int2(-2, -1), int2(-2, 1), int2(2, -1), int2(2, 1),
            int2(-1, -2), int2(1, -2), int2(-1, 2), int2(1, 2),
            int2(-2, -2), int2(-2, 2), int2(2, -2), int2(2, 2)
        };
        float best = 32.0;
        int2 local = int2(gtid.xy) + int2(2, 2);
        [loop]
        for (uint i = 0u; i < 24u; ++i) {
            if (i == 8u && hit_distance > 0.0) {
                break;
            }
            int2 at = local + offsets[i];
            float sh = sm_hit[at.y * 12u + at.x];
            if (!(sh > 0.0)) {
                continue;
            }
            float2 delta = float2(offsets[i]);
            float separation = dot(delta, delta);
            float oz = sm_z[at.y * 12u + at.x];
            if (separation >= best || abs(z - oz) > depth_tol * min(z, oz)) {
                continue;
            }
            if (dot(n, sm_n[at.y * 12u + at.x]) > 0.95) {
                hit_distance = sh;
                best = separation;
            }
        }
    } else if (hit_valid && !full && finite_(z) && z > 0.0) {
        // Nothing near says how far: far, not right at the surface.
        const bool far_too = (hit & 4u) != 0;
        if (far_too) {
            hit_distance = 64.0;
        }
        const int2 offsets[9] = {
            int2(0, 0),
            int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1),
            int2(-1, -1), int2(-1, 1), int2(1, -1), int2(1, 1)
        };
        float best = 32.0;
        [loop]
        for (uint i = 0u; i < 9u; ++i) {
            int2 sample_pos = int2(id.xy / 2) + offsets[i];
            if (any(sample_pos < 0) || any(sample_pos >= int2(grid))) {
                continue;
            }
            float distance = hit_in[sample_pos].x;
            // Below 0: the ray met nothing, the sky is mirrored there.
            if (far_too && finite_(distance) && distance < 0.0) {
                distance = 65503.0;
            }
            uint packed_owner = owner_in[sample_pos];
            uint2 owner = uint2(sample_pos * 2) + ((packed_owner >> uint2(24, 25)) & 1);
            bool traced = (packed_owner & 0x20000000) == 0;
            if (!traced || any(owner >= uint2(width, height))
                    || !finite_(distance) || distance <= 0.0 || distance >= 65504.0) {
                continue;
            }
            float2 delta = float2(owner) - float2(id.xy);
            float separation = dot(delta, delta);
            float owner_z = depth_scale / (depth_in[owner] + depth_bias);
            if (separation >= best || !finite_(owner_z) || owner_z <= 0.0
                    || abs(z - owner_z) > depth_tol * min(z, owner_z)) {
                continue;
            }
            float4 owner_texel = normals_in[owner];
            float3 owner_n = oct24(owner_texel.gba);
            float owner_length = dot(owner_n, owner_n);
            if (any(owner_texel.rgb) && owner_length > 1e-12 && dot(n, owner_n) > 0.95 * sqrt(owner_length)) {
                hit_distance = distance;
                best = separation;
                if (i == 0u) {
                    break;
                }
            }
        }
    }
    hit_out[id.xy] = hit_distance;
    float roughness = saturate(rough_in[id.xy].r);
    roughness = 1.0 - roughness;
    float3 x2 = specular * specular;
    specular = x2 * (2.0 - x2);
    specular = EnvBRDFApprox2(specular, roughness * roughness, n_dot_v);
    albedo_out[id.xy] = float4(albedo, 1.0);
    specular_out[id.xy] = float4(specular, 1.0);
    normals_out[id.xy] = float4(n, roughness);
}
)hlsl";

constexpr std::string_view LAYER_SOURCE = R"hlsl(
#define RS "RootConstants(num32BitConstants=18, b0), DescriptorTable(SRV(t0, numDescriptors=7, flags=DESCRIPTORS_VOLATILE | DATA_VOLATILE), UAV(u0, numDescriptors=4, flags=DESCRIPTORS_VOLATILE | DATA_VOLATILE))"
cbuffer Constants : register(b0) {
    uint width;
    uint height;
    float rougher;
    uint has_owner;
    float3 right;
    float scale_x;
    float3 up;
    float scale_y;
    float3 back;
};
#if WATER
Texture2D<float4> layer_in : register(t0);
Texture2D<float> layer_depth_in : register(t1);
#else
Texture2D<uint2> layer_in : register(t0);
#endif
Texture2D<float2> distance_in : register(t4);
Texture2D<uint> owner_in : register(t5);
Texture2D<float> depth_in : register(t6);
RWTexture2D<float4> albedo_out : register(u0);
RWTexture2D<float4> specular_out : register(u1);
RWTexture2D<float4> normals_out : register(u2);
RWTexture2D<float> hit_out : register(u3);

float3 EnvBRDFApprox2(float3 SpecularColor, float alpha, float NoV) {
    NoV = abs(NoV);
    float4 X;
    X.x = 1.f;
    X.y = NoV;
    X.z = NoV * NoV;
    X.w = NoV * X.z;
    float4 Y;
    Y.x = 1.f;
    Y.y = alpha;
    Y.z = alpha * alpha;
    Y.w = alpha * Y.z;
    float2x2 M1 = float2x2(0.99044f, -1.28514f, 1.29678f, -0.755907f);
    float3x3 M2 = float3x3(1.f, 2.92338f, 59.4188f, 20.3225f, -27.0302f, 222.592f, 121.563f, 626.13f, 316.627f);
    float2x2 M3 = float2x2(0.0365463f, 3.32707f, 9.0632f, -9.04756f);
    float3x3 M4 = float3x3(1.f, 3.59685f, -1.36772f, 9.04401f, -16.3174f, 9.22949f, 5.56589f, 19.7886f, -20.2123f);
    float bias = dot(mul(M1, X.xy), Y.xy) * rcp(dot(mul(M2, X.xyw), Y.xyw));
    float scale = dot(mul(M3, X.xy), Y.xy) * rcp(dot(mul(M4, X.xzw), Y.xyw));
    bias *= saturate(SpecularColor.g * 50);
    return mad(SpecularColor, max(0, scale), max(0, bias));
}
bool finite_(float v) { return (asuint(v) & 0x7f800000u) != 0x7f800000u; }
float3 oct24(uint p) {
    float2 e = float2((float)(p & 0xfff), (float)((p >> 12) & 0xfff)) / 2047.5 - 1.0;
    float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
    float t = saturate(-n.z);
    n.x -= n.x >= 0.0 ? t : -t;
    n.y -= n.y >= 0.0 ? t : -t;
    return normalize(n);
}
// The layer that stands before the surfaces: how it faces, how rough it is, its depth (none: 0).
struct Layer { uint way; float rough, deep; };
Layer layer_at(int2 at) {
    Layer l;
#if WATER
    const uint4 b = (uint4)round(saturate(layer_in[at]) * 255.0);
    l.way = b.x | (b.y << 8) | (b.z << 16);
    l.rough = saturate((b.w & 63u) / 63.0 + (finite_(rougher) ? rougher : 0.0));
    l.deep = l.way != 0u && (b.w & 63u) != 0u ? layer_depth_in[at] : 0.0;
#else
    const uint2 b = layer_in[at];
    l.way = b.x & 0xffffffu;
    l.rough = (float)((b.x >> 24) & 31u) / 31.0;
    l.deep = l.way != 0u ? asfloat(b.y) : 0.0;
#endif
    return l;
}
bool went(int2 at) {
    const uint word = owner_in[at];
#if WATER
    return word != 0xffffffffu && (word & 0x20000000u) == 0u;
#else
    return word != 0xffffffffu && (word & 0xa0000000u) == 0x80000000u;
#endif
}

[RootSignature(RS)]
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= width || id.y >= height) return;
    const Layer l = layer_at(int2(id.xy));
    // (Nearer is more. The layer is before the surface, or is it.)
    if (!(l.deep > 0.0) || l.deep < abs(depth_in[id.xy]) * 0.999) return;
    const float3 n = oct24(l.way);
    const float2 ndc = float2(((float)id.x + 0.5) / width * 2.0 - 1.0, 1.0 - ((float)id.y + 0.5) / height * 2.0);
    const float n_dot_v = saturate(dot(n, -normalize(ndc.x / scale_x * right + ndc.y / scale_y * up - back)));
    uint2 grid;
    distance_in.GetDimensions(grid.x, grid.y);
    const int2 center = int2(min(id.xy * grid / uint2(width, height), grid - 1)), step = int2(uint2(width, height) / max(grid, 1u));
    float far_off = distance_in[center].x;
    if (!finite_(far_off) || (has_owner != 0u && !went(center))) far_off = 0.0;
    if (far_off == 0.0) {
        // The nearest ray beside it that began on the same layer.
        float best = 16.0;
        [loop] for (int y = -2; y <= 2; ++y)
            [loop] for (int x = -2; x <= 2; ++x) {
                const int2 at = center + int2(x, y), seen = int2(id.xy) + int2(x, y) * step;
                const float apart = float(x * x + y * y);
                if (apart >= best || any(at < 0) || any(at >= int2(grid)) || any(seen < 0) || any(seen >= int2(width, height))) continue;
                if (has_owner != 0u && !went(at)) continue;
                const float d = distance_in[at].x;
                if (d == 0.0 || !finite_(d)) continue;
                const Layer other = layer_at(seen);
                if (!(other.deep > 0.0)) continue;
#if !WATER
                if (dot(n, oct24(other.way)) <= 0.95) continue;
#endif
                far_off = d;
                best = apart;
            }
    }
    const float3 mirrors = EnvBRDFApprox2(WATER ? 0.02 : 0.04, l.rough * l.rough, n_dot_v);
    specular_out[id.xy] = float4(mirrors, 1.0);
    normals_out[id.xy] = float4(n, l.rough);
    hit_out[id.xy] = far_off < 0.0 ? 65504.0 : far_off;
#if !WATER
    // What lies behind the pane counts less, the more the pane mirrors: its edges are not looked for in what is mirrored.
    const float most = saturate(max(mirrors.r, max(mirrors.g, mirrors.b)));
    const float4 a = albedo_out[id.xy];
    albedo_out[id.xy] = float4(a.rgb * saturate(1.0 - saturate(most * 2.5 + 0.35 * (1.0 - l.rough))), a.a);
#endif
}
)hlsl";

using Matrix = std::array<float, 16>;
constexpr size_t CAMERA_BYTES = 480;

struct Camera {
    uint64_t frame = 0;
    uint32_t width = 0, height = 0;
    Matrix to_view{}, to_picture{}, back{};
    std::array<float, 2> jitter{};
};
struct Surfaces {
    std::array<Com<ID3D12Resource>, 3> textures;
    uint32_t width = 0, height = 0;
    uint64_t frame = 0;
};
struct Gear {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pass;
    // Of glass and of water; null: the host refused it (said).
    Com<ID3D12PipelineState> layers[2];
    std::mutex lock;
    std::array<Com<ID3D12Resource>, WRITES> guides;
    uint32_t width = 0, height = 0, makes = 0;
    uint64_t made_at = 0;
    bool refused = false;
    // The frame the guides were made in last, and its camera.
    uint64_t frame = 0, runs = 0;
    Camera camera;
    std::unordered_map<const descriptor::HostHeap*, uint32_t> slots;
};
// The title's rays are raw now, none taken from the picture (vicious_gpu_ray_guides_raw).
std::atomic<bool> RAW{false};
std::mutex SURFACES_LOCK;
Surfaces SEEN;

bool wanted() { return vicious_gpu_dlss_rays_wanted() != 0; }

void bytes_into(void* ctx, const uint8_t* bytes, size_t len) {
    static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len);
}

// Null: not asked for, or the host refused the pass (said).
Gear* gear() {
    static Gear* const made = []() -> Gear* {
        ID3D12Device* device = resource::host_device();
        if (!device) return nullptr;
        std::vector<uint8_t> code;
        int32_t failed = 0;
        if (vicious_gpu_planes_compile(SOURCE.data(), SOURCE.size(), "main", "cs_5_1", bytes_into, &code, &failed) == 0)
            return nullptr;
        auto g = std::make_unique<Gear>();
        HRESULT hr = device->CreateRootSignature(0, code.data(), code.size(), IID_PPV_ARGS(g->root.put()));
        if (SUCCEEDED(hr)) {
            D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
            d.pRootSignature = g->root.get();
            d.CS = {code.data(), code.size()};
            hr = device->CreateComputePipelineState(&d, IID_PPV_ARGS(g->pass.put()));
        }
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET, "Ray Reconstruction: the host refused the pass for its guides, DLSS goes on without them error={}",
                 resource::resource_error_text(hr));
            return nullptr;
        }
        for (int water = 0; water < 2; ++water) {
            const std::string text = "#define WATER " + std::to_string(water) + "\n" + std::string(LAYER_SOURCE);
            hr = E_FAIL;
            if (vicious_gpu_planes_compile(text.data(), text.size(), "main", "cs_5_1", bytes_into, &code, &failed) != 0) {
                D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
                d.pRootSignature = g->root.get();
                d.CS = {code.data(), code.size()};
                hr = device->CreateComputePipelineState(&d, IID_PPV_ARGS(g->layers[water].put()));
            }
            if (FAILED(hr))
                logf(Level::Warn, TARGET, "Ray Reconstruction: goes without the guides of {} error={}", water ? "water" : "glass",
                     resource::resource_error_text(hr));
        }
        return g.release();
    }();
    return made;
}

bool guides_for(Gear& g, ID3D12Device* device, uint32_t width, uint32_t height) {
    if (g.guides[0] && g.width == width && g.height == height) return true;
    g.guides = {};
    g.frame = 0;
    // (Many hides fast: stop. Long rest between: count from one again. Told no by cave: no stays no.)
    const uint64_t now = GetTickCount64();
    if (now - g.made_at > 5000) g.makes = 0;
    if (g.refused || g.makes >= MAKES) return false;
    g.made_at = now;
    if (++g.makes == MAKES)
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "Ray Reconstruction: the size changed {} times in quick turn, it rests", MAKES));
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = width;
    d.Height = height;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    std::array<Com<ID3D12Resource>, WRITES> made;
    for (size_t i = 0; i < WRITES; ++i) {
        d.Format = MADE[i];
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON,
                                                           nullptr, IID_PPV_ARGS(made[i].put()));
        if (FAILED(hr)) {
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "Ray Reconstruction: a guide of {}x{} was refused error={}", width,
                                   height, resource::resource_error_text(hr)));
            g.refused = true;
            return false;
        }
        vicious_gpu_hostmem_committed(POOL_PICTURES, &heap, made[i].get());
        resource::name_host(made[i].get(), [] { return std::string("a guide of Ray Reconstruction"); });
    }
    g.guides = std::move(made);
    g.width = width;
    g.height = height;
    return true;
}

// Whether a camera is the one of a picture of this size moved by `jitter` points.
bool moved_as(const std::array<float, 2>& own, const float jitter[2], uint32_t width, uint32_t height) {
    return std::abs(own[0] * float(width) * -0.5f - jitter[0]) < 0.015f && std::abs(own[1] * float(height) * 0.5f - jitter[1]) < 0.015f;
}

// The title's camera out of its 480 bytes, and the axes from the camera to the
// world; none where the numbers are no camera's.
std::optional<std::pair<Camera, Matrix>> camera_of(const std::array<float, CAMERA_BYTES / 4>& w) {
    Matrix turned, projection, back;
    std::memcpy(turned.data(), &w[0], 64);
    std::memcpy(projection.data(), &w[16], 64);
    std::memcpy(back.data(), &w[32], 64);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            float along = 0.0f;
            for (int k = 0; k < 3; ++k) along += turned[i * 4 + k] * turned[j * 4 + k];
            if (!(std::abs(along - (i == j ? 1.0f : 0.0f)) < 1e-3f)) return std::nullopt;
            if (!(std::abs(turned[i * 4 + j] - back[j * 4 + i]) < 1e-3f)) return std::nullopt;
        }
    for (const float v : projection)
        if (!std::isfinite(v)) return std::nullopt;
    for (int i = 48; i < 51; ++i)
        if (!std::isfinite(w[i])) return std::nullopt;
    if (!(projection[0] > 0.0f && projection[5] > 0.0f && projection[11] == -1.0f && projection[15] == 0.0f)) return std::nullopt;
    Camera c;
    c.jitter = {projection[8], projection[9]};
    projection[8] = projection[9] = 0.0f;
    c.to_picture = projection;
    c.to_view = turned;
    for (int axis = 0; axis < 3; ++axis) {
        float to = 0.0f;
        for (int i = 0; i < 3; ++i) to += w[48 + i] * turned[i * 4 + axis];
        c.to_view[12 + axis] = to;
    }
    return std::make_pair(c, back);
}

// The two records of the view the title draws with, a frame each in turn: the
// projection as it is (+0), moved for the picture (+0x40), and the camera's axes
// and place in the world (+0xc0).
std::atomic<uintptr_t> VIEWS_AT[2]{};
constexpr size_t VIEW_FLOATS = 0x100 / 4;

// The camera of the picture moved by `jitter` points. The lists of a frame are
// recorded beside each other, and the one with the upscaler mostly before the
// one whose program joins the mirrored rays and has the camera bound; the
// title's own records hold it all along.
std::optional<Camera> camera_drawn(const float jitter[2], uint32_t width, uint32_t height) {
    for (const auto& at : VIEWS_AT) {
        const uintptr_t from = at.load(std::memory_order_relaxed);
        if (!from) continue;
        std::array<float, VIEW_FLOATS> v;
        std::memcpy(v.data(), reinterpret_cast<const void*>(from), sizeof v);
        const float* const moved = &v[0x40 / 4];
        const float* const axes = &v[0xc0 / 4];
        if (!moved_as({moved[8], moved[9]}, jitter, width, height)) continue;
        if (!(moved[0] > 0.0f && moved[5] > 0.0f && moved[11] == -1.0f && moved[15] == 0.0f)) continue;
        Camera c;
        std::memcpy(c.to_picture.data(), moved, 64);
        c.to_picture[8] = c.to_picture[9] = 0.0f;
        // (The record counts depth from the near plane on; the picture's own is the other way round.)
        for (int k = 0; k < 4; ++k) c.to_picture[k * 4 + 2] = moved[k * 4 + 3] - moved[k * 4 + 2];
        c.jitter = {moved[8], moved[9]};
        c.width = width;
        c.height = height;
        c.to_view[15] = c.back[15] = 1.0f;
        bool sound = true;
        for (int k = 0; k < 3; ++k) {
            float along = 0.0f, to = 0.0f;
            for (int i = 0; i < 3; ++i) {
                c.back[k * 4 + i] = c.to_view[i * 4 + k] = axes[k * 4 + i];
                along += axes[k * 4 + i] * axes[k * 4 + i];
                to -= axes[12 + i] * axes[k * 4 + i];
            }
            c.to_view[12 + k] = to;
            sound &= std::abs(along - 1.0f) < 1e-3f && std::isfinite(to);
        }
        if (sound) return c;
    }
    return std::nullopt;
}

struct Shown {
    ID3D12Resource* texture = nullptr;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    uint32_t width = 0, height = 0;
};
Shown read_at(const State& state, size_t slot, uint32_t at) {
    const auto view = state.table_view(true, slot, at * DWORDS);
    if (!view || view->kind != descriptor::ViewKind::Shader) return {};
    const void* const r = reinterpret_cast<const void*>(uintptr_t(view->a));
    if (!resource::resource_is_resource(r)) return {};
    ID3D12Resource* const* host = resource::resource_host_resource(static_cast<const Object*>(r));
    if (!host || !*host) return {};
    const D3D12_RESOURCE_DESC d = (*host)->GetDesc();
    if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.DepthOrArraySize != 1 || d.SampleDesc.Count != 1) return {};
    return {*host, view->flags & 1 ? DXGI_FORMAT(view->words[0]) : d.Format, uint32_t(d.Width), d.Height};
}

using ReadFrom = std::array<std::pair<ID3D12Resource*, DXGI_FORMAT>, READS>;

// The next places for a pass's views in the heap the title's tables stand in. Under the gear's lock.
std::optional<uint32_t> places_for(Gear& g, descriptor::HostHeap* heap) {
    auto it = g.slots.find(heap);
    if (it == g.slots.end()) {
        const auto taken = heap->take_dynamic(PLACES);
        if (!taken) {
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "Ray Reconstruction: no places free in the table's heap for its guides"));
            return std::nullopt;
        }
        it = g.slots.emplace(heap, *taken).first;
    }
    return it->second + uint32_t(g.runs++ % KEPT_RUNS) * VIEWS;
}

// One pass over the picture, from what it reads into the guides, which rest readable before and after.
void record_pass(const HostList& list, const Gear& g, ID3D12PipelineState* pass, descriptor::HostHeap& heap, uint32_t first, const ReadFrom& reads,
                 const std::array<Com<ID3D12Resource>, WRITES>& guides, const std::array<uint32_t, WORDS>& words, uint32_t width, uint32_t height) {
    ID3D12Device* const device = resource::host_device();
    for (uint32_t k = 0; k < READS; ++k) {
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format = reads[k].second;
        v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        v.Texture2D.MipLevels = 1;
        if (reads[k].first) list.keep(reads[k].first);
        device->CreateShaderResourceView(reads[k].first, &v, heap.cpu_at(first + k));
    }
    using namespace commands;
    Texture to_write[WRITES], at_rest[WRITES];
    for (uint32_t k = 0; k < WRITES; ++k) {
        ID3D12Resource* const t = guides[k].get();
        list.keep(t);
        D3D12_UNORDERED_ACCESS_VIEW_DESC v{};
        v.Format = MADE[k];
        v.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(t, nullptr, &v, heap.cpu_at(first + READS + k));
        to_write[k] = barriers_layer_whole(t, {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_COMMON, ACCESS_UNORDERED_ACCESS},
                                           {LAYOUT_COMMON, LAYOUT_UNORDERED_ACCESS}, 0);
        at_rest[k] = barriers_layer_whole(t, {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_UNORDERED_ACCESS, ACCESS_COMMON},
                                          {LAYOUT_UNORDERED_ACCESS, LAYOUT_COMMON}, 0);
    }
    ID3D12GraphicsCommandList* const l = list.list;
    barriers_record_layer(l, nullptr, 0, to_write, WRITES);
    l->SetComputeRootSignature(g.root.get());
    l->SetPipelineState(pass);
    l->SetComputeRoot32BitConstants(0, WORDS, words.data(), 0);
    l->SetComputeRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{heap.gpu_handle(first)});
    l->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    barriers_record_layer(l, nullptr, 0, at_rest, WRITES);
}

}  // namespace

// At a bind of targets: the title's surfaces are noted, if these are they.
void State::note_surfaces() {
    if (target_views.size() != SURFACES.size() || !depth_view || !wanted()) return;
    Surfaces s;
    for (size_t i = 0; i < SURFACES.size(); ++i)
        if (target_views[i].desc[0] != SURFACES[i]) return;
    for (size_t i = 0; i < s.textures.size(); ++i) {
        ID3D12Resource* const* host = resource::resource_host_resource(static_cast<const Object*>(target_views[i].resource));
        if (!host || !*host) return;
        const D3D12_RESOURCE_DESC d = (*host)->GetDesc();
        if (i != 0 && (d.Width != s.width || d.Height != s.height)) return;
        s.width = uint32_t(d.Width);
        s.height = d.Height;
        s.textures[i] = Com<ID3D12Resource>::share(*host);
    }
    s.frame = mirror::frame_current();
    std::lock_guard hold(SURFACES_LOCK);
    SEEN = std::move(s);
}

// Behind the program that joins the mirrored rays, whose table still stands.
// Leaves the list's compute state to be sent again.
void State::ray_guides(const HostList& list) {
    if (!wanted() || heaps[0] == 0) return;
    Gear* const g = gear();
    if (!g) return;
    const Shown reach = read_at(*this, 1, DISTANCES_AT), rays = read_at(*this, 1, RAYS_AT), deep = read_at(*this, 0, DEPTH_AT);
    const auto constants = table_view(true, 1, CAMERA_AT * DWORDS);
    const uint64_t frame = mirror::frame_current();
    Surfaces s;
    {
        std::lock_guard hold(SURFACES_LOCK);
        s = SEEN;
    }
    // (Lists of a frame are recorded beside each other.)
    if (!s.textures[0] || !deep.texture || deep.width != s.width || deep.height != s.height ||
        (frame > s.frame ? frame - s.frame : s.frame - frame) > 2) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "Ray Reconstruction: the title's surfaces are not found (depth {}x{}, surfaces {}x{})",
                               deep.width, deep.height, s.width, s.height));
        return;
    }
    const uint32_t width = s.width, height = s.height;
    std::array<float, CAMERA_BYTES / 4> numbers;
    std::optional<std::pair<Camera, Matrix>> camera;
    if (constants && constants->kind == descriptor::ViewKind::Constant && constants->b >= CAMERA_BYTES) {
        const auto from = mirror::pieces_readable_unwritten(constants->a, mirror::PieceReader::Constants);
        if (from && mirror::read_title(reinterpret_cast<const uint8_t*>(uintptr_t(*from)), reinterpret_cast<uint8_t*>(numbers.data()), CAMERA_BYTES))
            camera = camera_of(numbers);
    }
    if (!camera) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "Ray Reconstruction: the title's camera is not found"));
        return;
    }
    const bool half = reach.width == (width + 1) / 2 && reach.height == (height + 1) / 2, whole = reach.width == width && reach.height == height;
    const bool distances = (half || whole) && rays.width == reach.width && rays.height == reach.height &&
                           reach.format == DXGI_FORMAT_R16G16_FLOAT && rays.format == DXGI_FORMAT_R32_UINT;
    if (!distances)
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "Ray Reconstruction: how far mirrored rays went is not found ({}x{} format {}, {}x{} format {})",
                               reach.width, reach.height, uint32_t(reach.format), rays.width, rays.height, uint32_t(rays.format)));
    descriptor::HostHeap* const heap = descriptor::descriptor_heap(obj(heaps[0])).host();
    ID3D12Device* const device = resource::host_device();
    if (!heap || !device) return;

    const Matrix& picture = camera->first.to_picture;
    const Matrix& back = camera->second;
    std::array<uint32_t, WORDS> words{width, height, std::bit_cast<uint32_t>(0.5f), 1};
    for (int row = 0; row < 3; ++row)
        for (int k = 0; k < 3; ++k) words[4 + 4 * row + k] = std::bit_cast<uint32_t>(back[row * 4 + k]);
    words[7] = std::bit_cast<uint32_t>(picture[0]);
    words[11] = std::bit_cast<uint32_t>(picture[5]);
    // (VICIOUS_RAY_FAR=0: at half size a mirrored sky is told as nothing, as before.)
    static const uint32_t FAR_TOO = vicious::gpu::env("VICIOUS_RAY_FAR") == "0" ? 0 : 4;
    words[15] = !distances ? 0 : (whole && RAW.load(std::memory_order_relaxed) ? 3 : 1) | FAR_TOO;
    words[16] = std::bit_cast<uint32_t>(picture[14]);
    words[17] = std::bit_cast<uint32_t>(picture[10]);

    std::array<Com<ID3D12Resource>, WRITES> guides;
    uint32_t first = 0;
    {
        std::lock_guard hold(g->lock);
        if (!guides_for(*g, device, width, height)) return;
        const auto places = places_for(*g, heap);
        if (!places) return;
        first = *places;
        Camera& c = g->camera;
        c = camera->first;
        c.back = camera->second;
        c.frame = frame;
        c.width = width;
        c.height = height;
        g->frame = frame;
        guides = g->guides;
    }
    const ReadFrom reads = {{{s.textures[0].get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB},
                          {s.textures[1].get(), DXGI_FORMAT_R8G8B8A8_UNORM},
                          {s.textures[1].get(), DXGI_FORMAT_R8G8B8A8_UNORM},
                          {s.textures[2].get(), DXGI_FORMAT_R8G8B8A8_UNORM},
                          {distances ? reach.texture : nullptr, DXGI_FORMAT_R16G16_FLOAT},
                          {distances ? rays.texture : nullptr, DXGI_FORMAT_R32_UINT},
                          {deep.texture, deep.format}}};
    record_pass(list, *g, g->pass.get(), *heap, first, reads, guides, words, width, height);
    host_pipeline = 0;
    host_roots[1] = 0;
    static std::atomic<bool> said{false};
    if (!said.exchange(true, std::memory_order_relaxed))
        logf(Level::Info, SAID, "Ray Reconstruction: its guides are made size={}x{} mirrored rays={}x{}", width, height, reach.width, reach.height);
}

// Behind the program that joins the rays of water, or of glass: their own
// surface into the guides, where it stands before the others.
void State::ray_guides_before(const HostList& list, bool water) {
    if (!wanted() || heaps[0] == 0) return;
    Gear* const g = gear();
    if (!g || !g->layers[water]) return;
    const char* const what = water ? "water" : "glass";
    const Shown layer = water ? read_at(*this, 1, WATER_AT) : read_at(*this, 0, GLASS_AT);
    const Shown layer_deep = water ? read_at(*this, 1, WATER_DEPTH_AT) : Shown{};
    const Shown reach = read_at(*this, 1, water ? WATER_DISTANCES_AT : GLASS_DISTANCES_AT);
    Shown rays = read_at(*this, 1, water ? WATER_RAYS_AT : GLASS_RAYS_AT);
    const Shown deep = read_at(*this, 0, DEPTH_AT);
    const uint32_t width = layer.width, height = layer.height;
    const auto sized = [&](const Shown& s, uint32_t part) { return s.texture && s.width == (width + part - 1) / part && s.height == (height + part - 1) / part; };
    if (!layer.texture || layer.format != (water ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R32G32_UINT) ||
        (water && (!sized(layer_deep, 1) || layer_deep.format != DXGI_FORMAT_R32_FLOAT)) || !sized(deep, 1) ||
        !(sized(reach, 1) || sized(reach, 2)) || reach.format != DXGI_FORMAT_R16G16_FLOAT) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                               "Ray Reconstruction: goes without the guides of {}: {}x{} format {}, depth {}x{} format {}, distances {}x{} format {}",
                               what, width, height, uint32_t(layer.format), layer_deep.width, layer_deep.height, uint32_t(layer_deep.format),
                               reach.width, reach.height, uint32_t(reach.format)));
        return;
    }
    if (rays.width != reach.width || rays.height != reach.height || rays.format != DXGI_FORMAT_R32_UINT) rays = {};
    float rougher = 0.0f;
    if (water) {
        const auto view = table_view(true, 0, FRAME_AT * DWORDS);
        if (view && view->kind == descriptor::ViewKind::Constant && view->b >= ROUGHER_AT + 4) {
            const auto from = mirror::pieces_readable_unwritten(view->a + ROUGHER_AT, mirror::PieceReader::Constants);
            if (!from || !mirror::read_title(reinterpret_cast<const uint8_t*>(uintptr_t(*from)), reinterpret_cast<uint8_t*>(&rougher), 4) ||
                !std::isfinite(rougher))
                rougher = 0.0f;
        }
    }
    descriptor::HostHeap* const heap = descriptor::descriptor_heap(obj(heaps[0])).host();
    if (!heap || !resource::host_device()) return;
    const uint64_t frame = mirror::frame_current();
    std::array<uint32_t, WORDS> words{width, height, std::bit_cast<uint32_t>(rougher), rays.texture ? 1u : 0u};
    std::array<Com<ID3D12Resource>, WRITES> guides;
    uint32_t first = 0;
    {
        std::lock_guard hold(g->lock);
        // (Water list told before stone list, some suns. Card still walks stone first, then water, on same wall: so
        // paint of last two suns is good too, only eye stands where it stood.)
        const uint64_t behind = frame > g->frame ? frame - g->frame : g->frame - frame;
#ifdef VICIOUS_DIAGNOSTICS
        static core::Tally laid;
        laid.done(TARGET, "water or glass for the guides, of them told before the surfaces of their frame",
                  core::Tally::Clock::now(), behind != 0 ? 1 : 0);
#endif
        if (!g->guides[0] || g->width != width || g->height != height || g->frame == 0 || behind > 2) {
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "Ray Reconstruction: {} came before the surfaces' guides (frame {} and {})", what, frame, g->frame));
            return;
        }
        const Camera& c = g->camera;
        for (int row = 0; row < 3; ++row)
            for (int k = 0; k < 3; ++k) words[4 + 4 * row + k] = std::bit_cast<uint32_t>(c.back[row * 4 + k]);
        words[7] = std::bit_cast<uint32_t>(c.to_picture[0]);
        words[11] = std::bit_cast<uint32_t>(c.to_picture[5]);
        const auto places = places_for(*g, heap);
        if (!places) return;
        first = *places;
        guides = g->guides;
    }
    const ReadFrom reads = {{{layer.texture, layer.format},
                          {layer_deep.texture, DXGI_FORMAT_R32_FLOAT},
                          {nullptr, DXGI_FORMAT_R8G8B8A8_UNORM},
                          {nullptr, DXGI_FORMAT_R8G8B8A8_UNORM},
                          {reach.texture, DXGI_FORMAT_R16G16_FLOAT},
                          {rays.texture, DXGI_FORMAT_R32_UINT},
                          {deep.texture, deep.format}}};
    record_pass(list, *g, g->layers[water].get(), *heap, first, reads, guides, words, width, height);
    host_pipeline = 0;
    host_roots[1] = 0;
    static std::atomic<bool> said[2]{};
    if (!said[water].exchange(true, std::memory_order_relaxed))
        logf(Level::Info, SAID, "Ray Reconstruction: knows of {} size={}x{} rays={}x{}", what, width, height, reach.width, reach.height);
}

}  // namespace vicious::gpu::draw

extern "C" void vicious_gpu_ray_guides_views(uintptr_t one, uintptr_t other) {
    vicious::gpu::draw::VIEWS_AT[0].store(one, std::memory_order_relaxed);
    vicious::gpu::draw::VIEWS_AT[1].store(other, std::memory_order_relaxed);
}

extern "C" void vicious_gpu_ray_guides_raw(int32_t on) {
    vicious::gpu::draw::RAW.store(on != 0, std::memory_order_relaxed);
}

// (Each guide comes with a reference, the caller's to let go.)
extern "C" int32_t vicious_gpu_ray_guides_get(const uint32_t render[2], const float jitter[2], vicious_gpu_ray_guides* out) {
    using namespace vicious::gpu;
    using namespace vicious::gpu::draw;
    Gear* const g = wanted() ? gear() : nullptr;
    if (!g) return 0;
    const uint64_t now = mirror::frame_current();
    std::lock_guard hold(g->lock);
    if (!g->guides[0] || g->width != render[0] || g->height != render[1] || g->frame == 0) return 0;
    const std::optional<Camera> exact = camera_drawn(jitter, render[0], render[1]);
    const Camera& c = exact ? *exact : g->camera;
    // Said once: how far the title's record is from the camera the program that joins the rays had bound for the same picture.
    static bool compared = false;
    if (!compared && exact && g->camera.frame == now && moved_as(g->camera.jitter, jitter, render[0], render[1])) {
        compared = true;
        float axes = 0.0f, place = 0.0f, shape = 0.0f;
        for (int i = 0; i < 12; ++i) axes = (std::max)(axes, std::abs(exact->to_view[i] - g->camera.to_view[i]));
        for (int i = 12; i < 15; ++i) place = (std::max)(place, std::abs(exact->to_view[i] - g->camera.to_view[i]));
        for (int i = 0; i < 16; ++i) shape = (std::max)(shape, std::abs(exact->to_picture[i] - g->camera.to_picture[i]));
        logf(Level::Info, "vicious_gpu::host", "Ray Reconstruction: the title's own camera against the bound one of the same picture: axes {:.5f}, place {:.4f} m, projection {:.5f} apart",
             axes, place, shape);
    }
    if (!exact && (c.frame == 0 || c.width != render[0] || c.height != render[1])) return 0;
    for (uint32_t i = 0; i < WRITES; ++i) {
        g->guides[i]->AddRef();
        out->guides[i] = g->guides[i].get();
    }
    std::memcpy(out->world_to_view, c.to_view.data(), 64);
    std::memcpy(out->view_to_picture, c.to_picture.data(), 64);
    out->age = now > g->frame ? now - g->frame : 0;
    out->exact = exact ? 1 : 0;
    return 1;
}
