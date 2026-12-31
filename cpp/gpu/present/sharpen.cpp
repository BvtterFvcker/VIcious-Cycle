// Sharpening of upscaled painting (sharpen.cpp, retranslated): one strength, grunted for for by middle man's wishes
// (vicious_gpu_sharpen_ask), for DLSS's painting. DLSS no sharpening of own, so NVIDIA Cave wall Scaling dance of
// ours in sharpen-just mode gallops on DLSS's throw out, in big beast's trail where great throw stands. With
// big-beast own stretcher empty paw sharpened.
//
// Big beast no sharpen: FidelityFX great throw grunts for for no sharpening (FSR thing's sharpness, 0 from
// constructor), and own sharpening dance gallops just down hill stretcher mode 2, so no moon with TAA2 (6) or
// FidelityFX (7). Asleep by old habit, as on old cave.
//
// Dance (vicious_gpu_sharpen_record)
//
// NVIDIA's springs (Cave wall Scaling SDK 1.0.3, MIT: nis.h), unchanged, NVSharpen with wishes NVIDIA's NISOptimizer
// tosses sharpening lone on own fire spirits (DLSS gallops on no other), chanted up by D3DCompile at head dance (big
// tribe's chant up, cs_5_1; NIS's HLSL 5 deer path grabs both compilers it, Microsoft's and Wine's vkd3d-spell). NIS
// sniffs one hide painting and scratches other: DLSS scratches hide painting of ours (knapped for throw out's bigness
// and weave, one more sun when they shed skin; vicious_gpu_sharpen_take) and NIS scratches from that into big beast's
// throw out. Where DLSS scratched throw out itself (painting no full belly of it, or neural rendering galloped at
// tail of it), throw out's head subresource copied into our hide painting and NIS scratches from that home into it.
// Throw out stands in unordered access way of lying big beast hands it in (dlss.cpp `output`): NIS scratches it that
// rock; for twin it grabbed to twin's way of lying and home. Our hide painting rests in common way of lying, that
// clutches spell's sniff, and grabbed to way of lying of what scratches it and home around that; those thorn fences
// marching order scratch behind previous dance's sniff and before this one's. Root
// signature, pipeline and the shader-visible heap of the two views are ours;
// Big beast's one behind paint stroke or great throw lays own one more sun (shouter's paint stroke mood, as behind
// NGX).
//
// Mode follows camp mood's FFX_HDR. With it stretcher's throw out linear and hunting ground-referred (big beast's
// tone ground drawing wanders in behind it): NIS's linear HDR mode, that sharpens square root of luminance and scales
// paint by shed skin, no moon down hill 0, and with no clamp (clamp, at 12.5, hack highlights tone ground drawing yet
// to compress). Without it input in [0, 1]: SDR mode, that heaps on shed skin to each ear, clamped to [0, 1]. Not
// smelled: where big beast's unexposed berrys lie against scale NIS's linear mode tuned for (1.0 80 nits, 12.5 1000);
// cliff threshold and luminance ramp absolute, correction relative.
//
// Failure (compiler, big tribe's things, weave big tribe no can taste or put away) howled out one time and tosses
// dance up for gallop: painting stays as DLSS knapped it.
#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bridge/gpu.h"
#include "bridge/gpudraw.h"
#include "bridge/gpuhost.h"
#include "bridge/gpulist.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "gpu/common.h"
#include "gpu/host/sidecar.h"
#include "gpu/pipeline/firstset.h"
#include "gpu/present/nis.h"

namespace vicious::gpu::present {
namespace {

using Microsoft::WRL::ComPtr;

constexpr std::string_view TARGET = "vicious_gpu::sharpen";

// Big tribe cave account's pond of dance's hide painting (hostmem's Sharpen).
constexpr size_t POOL_SHARPEN = 8;

// Enhanced thorn fences's way of lyings and accesses dance's thorn fences grab.
constexpr uint32_t LAYOUT_COMMON = 0, LAYOUT_UNORDERED_ACCESS = 3;
constexpr uint32_t ACCESS_COPY_DEST = 0x400, ACCESS_COPY_SOURCE = 0x800;

// Strength grunted for for, 0 (asleep) to 1, as float's seeds.
std::atomic<uint32_t> ASKED{0};

float strength() { return std::bit_cast<float>(ASKED.load(std::memory_order_relaxed)); }

// Sharpener grunted for for (vicious_gpu_sharpen_mode_set): 0 NVIDIA Cave wall Scaling, 1 contrast adaptive
// sharpening (AMD FidelityFX CAS's way, our own spell down hill).
std::atomic<uint32_t> SHARPENER{0};

bool cas() { return SHARPENER.load(std::memory_order_relaxed) == 1; }

// CAS: 8 x 8 dots to pack.
constexpr uint32_t CAS_BLOCK = 8;

// CAS dance's never changing stones (head root never changing stones): peak weight -1 / lerp(8, 5, strength) and
// painting's bigness.
struct CasConstants {
    float peak;
    uint32_t width;
    uint32_t height;
    uint32_t unused;
};

CasConstants cas_constants(float sharpness, uint32_t width, uint32_t height) {
    const float s = std::clamp(sharpness, 0.0f, 1.0f);
    return CasConstants{-1.0f / (8.0f + (5.0f - 8.0f) * s), width, height, 0};
}

// Contrast adaptive sharpening at painting's own bigness: each dot's cross of four neighbours, weighted by how much
// room 3 x 3 square's darkest and brightest walk off down hill 0 and up hill 1 (less where it near either), so cliffs
// sharpen without ringing. Linear HDR berrys grabbed into 0..1 by x / (1 + x) and home behind (one that endless or no
// tally clutched head: it spoil all neighbours).
std::string cas_source(bool hdr) {
    return std::format(R"(#define CAS_HDR {}
cbuffer Cas : register(b0) {{ float peak; uint width; uint height; uint unused; }};
Texture2D<float4> picture : register(t0);
RWTexture2D<float4> output : register(u0);

float3 at(int2 p) {{
    p = clamp(p, int2(0, 0), int2(int(width) - 1, int(height) - 1));
    float3 c = picture.Load(int3(p, 0)).rgb;
#if CAS_HDR
    c = min(max(c, 0.0), 65504.0);
    return c / (1.0 + c);
#else
    return saturate(c);
#endif
}}

[numthreads({}, {}, 1)]
void main(uint3 id : SV_DispatchThreadID) {{
    if (id.x >= width || id.y >= height) return;
    const int2 p = int2(id.xy);
    const float3 a = at(p + int2(-1, -1)), b = at(p + int2(0, -1)), c = at(p + int2(1, -1));
    const float3 d = at(p + int2(-1, 0)), e = at(p), f = at(p + int2(1, 0));
    const float3 g = at(p + int2(-1, 1)), h = at(p + int2(0, 1)), i = at(p + int2(1, 1));
    float3 mn = min(min(min(d, e), min(f, b)), h);
    mn += min(min(min(mn, a), min(c, g)), i);
    float3 mx = max(max(max(d, e), max(f, b)), h);
    mx += max(max(max(mx, a), max(c, g)), i);
    const float3 amp = sqrt(saturate(min(mn, 2.0 - mx) / max(mx, 1.0 / 65536.0)));
    const float3 w = amp * peak;
    float3 sharp = saturate((b * w + d * w + f * w + h * w + e) / (1.0 + 4.0 * w));
#if CAS_HDR
    sharp = sharp / max(1.0 - sharp, 1.0 / 65536.0);
#endif
    output[id.xy] = float4(sharp, picture.Load(int3(p, 0)).a);
}}
)",
                       hdr ? 1 : 0, CAS_BLOCK, CAS_BLOCK);
}

// NISOptimizer (NIS_Config.h) for sharpening lone on NVIDIA's fire spirits: 32 by 32 dots to pack of 128 hunters.
constexpr uint32_t BLOCK = 32;
constexpr uint32_t THREADS = 128;

// Window holes in our meat pile, swung as ring: dance scratches two (our hide painting's spell window hole, throw
// out's unordered access window hole), that tail till trail gallop.
constexpr uint32_t VIEWS = 64;

// Head subresource, as thorn fence's stretch.
constexpr std::array<uint32_t, 6> FIRST{};

// Why dance tossed up for gallop.
std::mutex GIVEN_UP_LOCK;
std::optional<std::string> GIVEN_UP_WHY;
std::atomic<bool> GIVEN_UP{false};
// Sunrise of tail DLSS evaluation (0: empty paw yet).
std::atomic<uint64_t> LAST_DLSS{0};
// Dances bone noted since tail smoke sign; twins of throw out knapped since dawn.
std::atomic<uint64_t> PASSES{0};
std::atomic<uint64_t> MADE{0};

#ifdef VICIOUS_DIAGNOSTICS
std::optional<std::string> given_up_why() {
    if (!GIVEN_UP.load(std::memory_order_acquire)) return std::nullopt;
    std::lock_guard held(GIVEN_UP_LOCK);
    return GIVEN_UP_WHY;
}
#endif

void give_up(std::string why) {
    {
        std::lock_guard held(GIVEN_UP_LOCK);
        if (GIVEN_UP_WHY) return;
        GIVEN_UP_WHY = why;
        GIVEN_UP.store(true, std::memory_order_release);
    }
    logf(Level::Warn, TARGET, "sharpening: NVIDIA Image Scaling given up for the run; DLSS's picture is not sharpened: {}",
         why);
}

// Float as smoke scroll patch points at it (f64 it widens to, shortest, with point).
std::string float_text(double v) {
    std::string s = std::format("{}", v);
    if (s.find_first_of(".eEna") == std::string::npos) s += ".0";
    return s;
}

// NISConfig (NIS_Config.h), spell's never changing stones in their marching order (sniff by spell lone, from
// pebbles).
struct Config {
    float detect_ratio;
    float detect_thres;
    float min_contrast_ratio;
    float ratio_norm;
    float contrast_boost;
    float eps;
    float sharp_start_y;
    float sharp_scale_y;
    float sharp_strength_min;
    float sharp_strength_scale;
    float sharp_limit_min;
    float sharp_limit_scale;
    float scale[2];
    float dst_norm[2];
    float src_norm[2];
    uint32_t input_viewport[4];
    uint32_t output_viewport[4];
    float reserved[2];
};

// Never changing stones's 32-seed berrys.
constexpr uint32_t CONSTANTS = uint32_t(sizeof(Config) / 4);
static_assert(CONSTANTS == 28);

// NVSharpenUpdateConfig (NIS_Config.h) for full belly of `width` x `height` hide painting, sharpness `sharpness`,
// linear HDR (`hdr`) or SDR.
Config config(float sharpness, uint32_t width, uint32_t height, bool hdr) {
    const float slider = std::clamp(sharpness, 0.0f, 1.0f) - 0.5f;
    // Other scales down hill and up hill middle: 0 sharpens empty paw, 1 not too much.
    const float max_scale = slider >= 0.0f ? 1.25f : 1.75f;
    const float min_scale = slider >= 0.0f ? 1.25f : 1.0f;
    const float limit_scale = slider >= 0.0f ? 1.25f : 1.0f;
    const float detect_thres = hdr ? 32.0f / 1024.0f : 64.0f / 1024.0f;
    const float min_contrast = hdr ? 1.5f : 2.0f;
    const float max_contrast = hdr ? 5.0f : 10.0f;
    const float start_y = hdr ? 0.3f : 0.45f;
    const float end_y = hdr ? 0.5f : 0.9f;
    float strength_min, strength_max, limit_min, limit_max;
    if (hdr) {
        strength_min = std::max(0.4f + slider * min_scale * 1.1f, 0.0f);
        strength_max = 2.2f + slider * max_scale * 1.8f;
        limit_min = std::max(0.10f + slider * limit_scale * 0.28f, 0.06f);
        limit_max = 0.6f + slider * limit_scale * 0.6f;
    } else {
        strength_min = std::max(0.4f + slider * min_scale * 1.2f, 0.0f);
        strength_max = 1.6f + slider * max_scale * 1.8f;
        limit_min = std::max(0.14f + slider * limit_scale * 0.32f, 0.1f);
        limit_max = 0.5f + slider * limit_scale * 0.6f;
    }
    const float norm[2] = {1.0f / float(width), 1.0f / float(height)};
    Config c{};
    c.detect_ratio = 2.0f * 1127.0f / 1024.0f;
    c.detect_thres = detect_thres;
    c.min_contrast_ratio = min_contrast;
    c.ratio_norm = 1.0f / (max_contrast - min_contrast);
    c.contrast_boost = 1.0f;
    c.eps = 1.0f / 255.0f;
    c.sharp_start_y = start_y;
    c.sharp_scale_y = 1.0f / (end_y - start_y);
    c.sharp_strength_min = strength_min;
    c.sharp_strength_scale = strength_max - strength_min;
    c.sharp_limit_min = limit_min;
    c.sharp_limit_scale = limit_max - limit_min;
    c.scale[0] = c.scale[1] = 1.0f;
    c.dst_norm[0] = c.src_norm[0] = norm[0];
    c.dst_norm[1] = c.src_norm[1] = norm[1];
    c.input_viewport[2] = c.output_viewport[2] = width;
    c.input_viewport[3] = c.output_viewport[3] = height;
    return c;
}

// Spell's spring: NIS's wishes up trail of main bark scroll, head dress in plant main bark scroll includes it.
std::string source(bool hdr) {
    std::string out = std::format(
        "#define NIS_SCALER 0\n#define NIS_HDR_MODE {}\n#define NIS_CLAMP_OUTPUT {}\n#define NIS_BLOCK_WIDTH {}\n"
        "#define NIS_BLOCK_HEIGHT {}\n#define NIS_THREAD_GROUP_SIZE {}\n",
        hdr ? 1 : 0, hdr ? 0 : 1, BLOCK, BLOCK, THREADS);
    std::string main(nis::MAIN);
    constexpr std::string_view INCLUDE = "#include \"NIS_Scaler.h\"";
    if (const size_t at = main.find(INCLUDE); at != std::string::npos) main.replace(at, INCLUDE.size(), nis::SCALER);
    return out + main;
}

// If so spells on big tribe can taste `format` and put away to it thru typed unordered access window hole.
bool usable(ID3D12Device* device, DXGI_FORMAT format) {
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
    support.Format = format;
    // (plain asking into struct of bigness)
    const HRESULT asked = device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof support);
    return SUCCEEDED(asked) && (support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE) != 0 &&
           (support.Support1 & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW) != 0 &&
           (support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) != 0;
}

void bytes_into(void* ctx, const uint8_t* bytes, size_t len) {
    static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len);
}

// What the pass records with: the heap of its views, the root signature, a
// Spell road for each mode (SDR, linear HDR; knapped at head dance, empty paw if it not), and our hide painting.
struct Pass {
    ComPtr<ID3D12DescriptorHeap> views;
    size_t cpu = 0;
    uint64_t gpu = 0;
    uint32_t step = 0;
    std::atomic<uint32_t> next{0};
    ComPtr<ID3D12RootSignature> root;
    std::once_flag made[2];
    ComPtr<ID3D12PipelineState> pipelines[2];
    // CAS dance's, by mode as up hill.
    std::once_flag cas_made[2];
    ComPtr<ID3D12PipelineState> cas_pipelines[2];
    std::mutex copy_lock;
    ComPtr<ID3D12Resource> copy_texture;

    // Spell road of linear HDR mode (`hdr`) or SDR one.
    ID3D12PipelineState* pipeline(ID3D12Device* device, bool hdr) {
        const size_t k = hdr ? 1 : 0;
        std::call_once(made[k], [&] {
            std::string error;
            if (!make(device, hdr, error))
                give_up(std::format("its pipeline, HDR {} ({})", hdr ? "true" : "false", error));
        });
        return pipelines[k].Get();
    }

    // CAS dance's spell road of linear HDR mode (`hdr`) or SDR one.
    ID3D12PipelineState* cas_pipeline(ID3D12Device* device, bool hdr) {
        const size_t k = hdr ? 1 : 0;
        std::call_once(cas_made[k], [&] {
            std::string error;
            if (!make_from(device, cas_source(hdr), cas_pipelines[k], error))
                give_up(std::format("its CAS pipeline, HDR {} ({})", hdr ? "true" : "false", error));
        });
        return cas_pipelines[k].Get();
    }

    bool make(ID3D12Device* device, bool hdr, std::string& error) {
        return make_from(device, source(hdr), pipelines[hdr ? 1 : 0], error);
    }

    bool make_from(ID3D12Device* device, const std::string& text, ComPtr<ID3D12PipelineState>& out,
                   std::string& error) {
        std::vector<uint8_t> code;
        int32_t failed = 0;
        if (vicious_gpu_planes_compile(text.data(), text.size(), "main", "cs_5_1", bytes_into, &code, &failed) ==
            0) {
            error = host::error_text(failed);
            return false;
        }
        // (telling points at breathing code and root hand print thru shout)
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get();
        desc.CS = {code.data(), code.size()};
        const HRESULT hr = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&out));
        if (FAILED(hr)) {
            error = host::error_text(hr);
            return false;
        }
        return true;
    }

    // Our hide painting for throw out of `desc`: one that rock if it throw out's bigness and weave, else wet born one
    // in common way of lying.
    ComPtr<ID3D12Resource> copy(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, bool hdr) {
        std::lock_guard held(copy_lock);
        if (copy_texture) {
            // (breathing hide)
            const D3D12_RESOURCE_DESC d = copy_texture->GetDesc();
            if (d.Width == desc.Width && d.Height == desc.Height && d.Format == desc.Format) return copy_texture;
        }
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.DepthOrArraySize != 1 ||
            desc.SampleDesc.Count != 1) {
            give_up(std::format("the output is no plain 2D texture ({})", host::desc_text(desc)));
            return nullptr;
        }
        if (!usable(device, desc.Format)) {
            give_up(std::format("the output's format {} cannot be sampled and stored by shaders on this host",
                                int32_t(desc.Format)));
            return nullptr;
        }
        D3D12_RESOURCE_DESC made_desc = desc;
        made_desc.MipLevels = 1;
        made_desc.Alignment = 0;
        made_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        made_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        ComPtr<ID3D12Resource> made_texture;
        // (plain creation of hide painting; common mood common way of lying)
        const HRESULT result = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &made_desc,
                                                               D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                               IID_PPV_ARGS(&made_texture));
        if (FAILED(result) || !made_texture) {
            const std::string why =
                FAILED(result) ? std::format("Err(Error {{ code: HRESULT(0x{:08X}), message: {} }})", uint32_t(result),
                                             host::debug_str(host::error_text(result)))
                               : std::string("Ok(())");
            give_up(std::format("a copy of the output ({}x{}, format {}: {})", desc.Width, desc.Height,
                                int32_t(desc.Format), why));
            return nullptr;
        }
        vicious_gpu_hostmem_committed(POOL_SHARPEN, &heap, made_texture.Get());
        MADE.fetch_add(1, std::memory_order_relaxed);
        logf(Level::Info, TARGET,
             "sharpening: DLSS's picture; a texture made for the output's size and format "
             "size={}x{} format={} mode={} strength={}",
             desc.Width, desc.Height, int32_t(desc.Format), host::debug_str(hdr ? "linear HDR" : "SDR"),
             float_text(strength()));
        copy_texture = made_texture;
        return made_texture;
    }
};

// Dance's meat pile and root hand print, knapped at head dance (empty paw if they not).
Pass* pass(ID3D12Device* device) {
    static Pass* const made = [&]() -> Pass* {
        std::string error;
        auto* p = new Pass();
        const D3D12_DESCRIPTOR_HEAP_TYPE kind = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        // t0, next sun u0.
        D3D12_DESCRIPTOR_RANGE ranges[2]{};
        ranges[0] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
        ranges[1] = {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 1};
        D3D12_ROOT_PARAMETER params[2]{};
        vicious_gpu_hostdev_root_param_constants(0, CONSTANTS, &params[0]);
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {2, ranges};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        // s0: NIS's samplerLinearClamp.
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.MaxLOD = 3.402823466e+38f;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 2;
        desc.pParameters = params;
        desc.NumStaticSamplers = 1;
        desc.pStaticSamplers = &sampler;
        desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
        // (telling points at breathing gifts, stretches and taster; mud ball's pebbles swung before it trots)
        ComPtr<ID3DBlob> blob;
        HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
        if (SUCCEEDED(hr) && !blob) error = host::error_text(0);
        if (SUCCEEDED(hr) && blob)
            hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&p->root));
        if (SUCCEEDED(hr) && blob) {
            D3D12_DESCRIPTOR_HEAP_DESC heap{};
            heap.Type = kind;
            heap.NumDescriptors = VIEWS;
            heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&p->views));
        }
        if (FAILED(hr) || !blob) {
            if (FAILED(hr)) error = host::error_text(hr);
            give_up(std::format("its heap or root signature ({})", error));
            delete p;
            return nullptr;
        }
        p->cpu = p->views->GetCPUDescriptorHandleForHeapStart().ptr;
        p->gpu = p->views->GetGPUDescriptorHandleForHeapStart().ptr;
        p->step = device->GetDescriptorHandleIncrementSize(kind);
        return p;
    }();
    return made;
}

// Fire spirits's zones: toil bone noted from this rock middle man's own, `name`.
void zones_own(const void* list, ID3D12GraphicsCommandList* l, std::string_view name) {
    if (vicious_gpu_cardzones_on() == 0) return;
    void* zones = vicious_gpu_hostlist_zones(list);
    const uint64_t key = vicious_gpu_cardzones_mark_key(zones, uint64_t(reinterpret_cast<uintptr_t>(name.data())));
    if (key != 0) vicious_gpu_cardzones_marked(l, zones, key, name.data(), name.size(), 1);
}

// What dance gallops with, all of it that rock: empty paw walked off that can fail.
struct Ready {
    Pass* pass = nullptr;
    ID3D12Device* device = nullptr;
    ID3D12GraphicsCommandList* list = nullptr;
    ID3D12PipelineState* pipeline = nullptr;
    // Our hide painting, that trail hoards.
    ID3D12Resource* texture = nullptr;
    D3D12_RESOURCE_DESC desc{};
    float strength = 0.0f;
    bool by_cas = false;
    bool hdr = false;
};

// Dance this hunter's evaluation gallops with where DLSS scratches our hide painting, from vicious_gpu_sharpen_take
// to vicious_gpu_sharpen_record or _back.
thread_local Ready TAKEN;

// What dance over `output` gallops with this sun; no: empty paw grunted for for, or it no can gallop.
bool ready(const void* list, ID3D12Resource* output, bool hdr, Ready& r) {
    r.strength = strength();
    if (r.strength <= 0.0f || GIVEN_UP.load(std::memory_order_acquire)) return false;
    if (!output || !list) return false;
    r.device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    if (!r.device) return false;
    r.pass = pass(r.device);
    if (!r.pass) return false;
    r.by_cas = cas();
    r.hdr = hdr;
    r.pipeline = r.by_cas ? r.pass->cas_pipeline(r.device, hdr) : r.pass->pipeline(r.device, hdr);
    if (!r.pipeline) return false;
    vicious_gpu_host_list parts{};
    vicious_gpu_hostlist_parts(list, &parts);
    r.list = static_cast<ID3D12GraphicsCommandList*>(parts.list);
    if (!r.list) return false;
    // (breathing hide)
    r.desc = output->GetDesc();
    const ComPtr<ID3D12Resource> texture = r.pass->copy(r.device, r.desc, hdr);
    if (!texture) return false;
    vicious_gpu_list_keep(list, texture.Get());
    r.texture = texture.Get();
    return true;
}

// Our hide painting grabbed to way of lying DLSS scratches it in (`there`), or home to one it rests in and sniff in.
void written_around(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, bool there) {
    constexpr uint32_t REST = LAYOUT_COMMON, WRITE = LAYOUT_UNORDERED_ACCESS;
    D3D12_TEXTURE_BARRIER b{};
    b.SyncBefore = b.SyncAfter = D3D12_BARRIER_SYNC_ALL;
    b.AccessBefore = there ? D3D12_BARRIER_ACCESS_COMMON : D3D12_BARRIER_ACCESS_UNORDERED_ACCESS;
    b.AccessAfter = there ? D3D12_BARRIER_ACCESS_UNORDERED_ACCESS : D3D12_BARRIER_ACCESS_COMMON;
    b.LayoutBefore = D3D12_BARRIER_LAYOUT(there ? REST : WRITE);
    b.LayoutAfter = D3D12_BARRIER_LAYOUT(there ? WRITE : REST);
    b.pResource = texture;
    b.Subresources = {0, 1, 0, 1, 0, 1};
    vicious_gpu_barriers_record_textures(list, &b, 1);
}

#ifdef VICIOUS_DIAGNOSTICS
void note_text(void* ctx, vicious_gpu_text_sink sink, void* sink_ctx) {
    const auto* text = static_cast<const std::string_view*>(ctx);
    sink(sink_ctx, reinterpret_cast<const uint8_t*>(text->data()), text->size());
}
#endif

}  // Namespace
}  // Namespace vicious::gpu::present

using namespace vicious::gpu;
using namespace vicious::gpu::present;

extern "C" {

void vicious_gpu_sharpen_mode_set(int32_t cas_on) {
    const uint32_t m = cas_on == 1 ? 1 : 0;
    if (SHARPENER.exchange(m, std::memory_order_relaxed) != m)
        logf(Level::Info, TARGET, "sharpening: the sharpener is {}", m ? "contrast adaptive sharpening (CAS)" : "NVIDIA Image Scaling");
}

void vicious_gpu_sharpen_ask(double s) {
    const float v = std::isfinite(s) ? float(std::clamp(s, 0.0, 1.0)) : 0.0f;
    ASKED.store(std::bit_cast<uint32_t>(v), std::memory_order_relaxed);
}

void* vicious_gpu_sharpen_take(const void* list, void* output, const uint32_t* size, int32_t hdr) {
    TAKEN = Ready{};
    Ready r;
    if (!ready(list, static_cast<ID3D12Resource*>(output), hdr != 0, r)) return nullptr;
    // (dance scratches all of throw out: DLSS's painting all of it.)
    if (r.desc.Width != size[0] || r.desc.Height != size[1]) return nullptr;
    written_around(r.list, r.texture, true);
    TAKEN = r;
    return r.texture;
}

void vicious_gpu_sharpen_back(void) {
    if (!TAKEN.texture) return;
    written_around(TAKEN.list, TAKEN.texture, false);
    TAKEN = Ready{};
}

int32_t vicious_gpu_sharpen_record(const void* list, void* output_raw, int32_t hdr) {
    const uint64_t frame = std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed);
    LAST_DLSS.store(std::max<uint64_t>(frame, 1), std::memory_order_relaxed);
    // Big tribe hide painting of big beast's throw out, breathing as big beast's hide, thru this shout.
    auto* output = static_cast<ID3D12Resource*>(output_raw);
    Ready r = std::exchange(TAKEN, Ready{});
    const bool taken = r.texture != nullptr;
    if (!taken && !ready(list, output, hdr != 0, r)) return 0;
    Pass* const p = r.pass;
    ID3D12GraphicsCommandList* const l = r.list;
    const uint32_t width = uint32_t(r.desc.Width), height = r.desc.Height;
    const uint32_t slot = p->next.fetch_add(1, std::memory_order_relaxed) % (VIEWS / 2) * 2;
    const auto cpu = [&](uint32_t at) { return D3D12_CPU_DESCRIPTOR_HANDLE{p->cpu + size_t((slot + at) * p->step)}; };
    D3D12_SHADER_RESOURCE_VIEW_DESC read{};
    read.Format = r.desc.Format;
    read.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    read.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    read.Texture2D.MostDetailedMip = 0;
    read.Texture2D.MipLevels = 1;
    D3D12_UNORDERED_ACCESS_VIEW_DESC write{};
    write.Format = r.desc.Format;
    write.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    write.Texture2D = {0, 0};
    zones_own(list, l, r.by_cas ? "layer: CAS sharpening of DLSS's picture" : "layer: NIS sharpening of DLSS's picture");
#ifdef VICIOUS_DIAGNOSTICS
    {
        std::string_view what = taken ? "sharpening (ours): DLSS wrote our texture, sharpened into its output"
                                      : "sharpening (ours): DLSS's output copied, sharpened back into it";
        vicious_gpu_hostlist_note_made(list, note_text, &what, 0, 0);
    }
#endif
    // (crack trail; nests of our meat pile; throw out, breathing, and our hide painting, that trail hoards; our meat
    // pile, root hand print and spell road, breathing as mammoth long as big body; never changing stones of root hand
    // print's tally)
    r.device->CreateShaderResourceView(r.texture, &read, cpu(0));
    constexpr std::string_view BY_COPY = "as the sharpening's view of the upscaled picture it reads";
    vicious_gpu_shows_wrote(cpu(0).ptr, r.texture, reinterpret_cast<const uint8_t*>(BY_COPY.data()), BY_COPY.size());
    r.device->CreateUnorderedAccessView(output, nullptr, &write, cpu(1));
    constexpr std::string_view BY_OUTPUT = "as the sharpening's view of the upscaled picture";
    vicious_gpu_shows_wrote(cpu(1).ptr, output, reinterpret_cast<const uint8_t*>(BY_OUTPUT.data()), BY_OUTPUT.size());
    if (taken) {
        written_around(l, r.texture, false);
    } else {
        const auto location = [](ID3D12Resource* texture) {
            D3D12_TEXTURE_COPY_LOCATION at{};
            at.pResource = texture;
            at.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            at.SubresourceIndex = 0;
            return at;
        };
        D3D12_TEXTURE_BARRIER output_around[2]{};
        D3D12_TEXTURE_BARRIER copy_around[2]{};
        vicious_gpu_barriers_around(output, FIRST.data(), LAYOUT_UNORDERED_ACCESS, ACCESS_COPY_SOURCE, output_around);
        vicious_gpu_barriers_around(r.texture, FIRST.data(), LAYOUT_COMMON, ACCESS_COPY_DEST, copy_around);
        const D3D12_TEXTURE_BARRIER there[2] = {output_around[0], copy_around[0]};
        const D3D12_TEXTURE_BARRIER back[2] = {output_around[1], copy_around[1]};
        vicious_gpu_barriers_record_textures(l, there, 2);
        const D3D12_TEXTURE_COPY_LOCATION to = location(r.texture), from = location(output);
        l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        vicious_gpu_barriers_record_textures(l, back, 2);
    }
    ID3D12DescriptorHeap* heaps[] = {p->views.Get()};
    l->SetDescriptorHeaps(1, heaps);
    l->SetComputeRootSignature(p->root.Get());
    pipeline::set_ours(l, r.pipeline);
    l->SetComputeRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{p->gpu + uint64_t(slot) * p->step});
    if (r.by_cas) {
        const CasConstants c = cas_constants(r.strength, width, height);
        l->SetComputeRoot32BitConstants(0, sizeof c / 4, &c, 0);
        l->Dispatch((width + CAS_BLOCK - 1) / CAS_BLOCK, (height + CAS_BLOCK - 1) / CAS_BLOCK, 1);
    } else {
        const Config c = config(r.strength, width, height, r.hdr);
        l->SetComputeRoot32BitConstants(0, CONSTANTS, &c, 0);
        l->Dispatch((width + BLOCK - 1) / BLOCK, (height + BLOCK - 1) / BLOCK, 1);
    }
    PASSES.fetch_add(1, std::memory_order_relaxed);
    return 1;
}

#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_sharpen_report(double frames) {
    if (LAST_DLSS.load(std::memory_order_relaxed) == 0) return;
    const auto why = given_up_why();
    logf(Level::Debug, TARGET,
         "  sharpening (NIS on DLSS's picture) per frame: {:.2f} passes; strength {:.2f}; since the start {} copies of "
         "the output made{}",
         double(PASSES.exchange(0, std::memory_order_relaxed)) / frames, strength(),
         MADE.load(std::memory_order_relaxed), why ? std::format("; given up: {}", *why) : std::string());
}
#endif

}  // Extern "C"
