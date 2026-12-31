// DLSS 5, NVIDIA's neural rendering, over painting DLSS just upscaled.
//
// Opt-in, with man's own bark scroll: nvngx_dlssnr.dll no limb of this chant. Launcher lays VICIOUS_DLSS5_DIR to
// bundle it in when man turned row on; unset, empty paw this rock gallops. NGX hauls bark scroll itself, sniffs
// NVIDIA's hand print on it and decides by fire spirit and spirit tamer: where it spits at, painting stays as DLSS
// knapped it and smoke scroll and choice wall howl out why.
//
// Far drums sniffs painting as big wall points at one, 0 to 1 and gamma coded, and DLSS scratches big beast's linear
// HDR glow. So three steps on big beast's trail, good paw behind DLSS's evaluation and before sharpening:
//
// 1. "shown": glow compressed by largest ear (hue stays) and
//    gamma coded, into a picture of ours;
// 2. Far drums, from that painting into two one of ours;
// 3. "back": glow sun times what far drums skin shed, ear by ear,
//    measured between the two pictures. Black stays black, and lamps keep
//    their brightness past 1.
//
// Throw out that no HDR such painting old news: it trots in and wanders in home as it.
//
// Feature and two paintings knapped at head evaluation of throw out bigness and one more sun when bigness sheds skin;
// trail that swung them hoards them till it gallop.
//
// Far drums rests, and DLSS's painting stays as it, beside sunrise litter unlocked past what fire spirit on own feet
// (two in one pack can hang fire spirit), and as fire spirit no room for it (Room).
#include "gpu/pipeline/firstset.h"
#include "gpu/present/neural.h"

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <atomic>
#include <format>
#include <memory>
#include <string_view>
#include <vector>

#include "bridge/gpudraw.h"
#include "bridge/gpuhost.h"
#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "gpu/common.h"
#include "gpu/host/sidecar.h"
#include "gpu/present/dlssparts.h"

namespace vicious::gpu::present {
namespace {

using Microsoft::WRL::ComPtr;
using nvngx::Map;
using nvngx::Ngx;
using nvngx::Params;
using nvngx::succeeded;

constexpr std::string_view TARGET = "vicious_gpu::neural";

// Big tribe cave account's pond of our paintings (hostmem's Sharpen).
constexpr size_t POOL_PICTURES = 8;

constexpr int32_t NGX_FEATURE_NEURAL_RENDERING = 18;
// NGX's max fineness.
constexpr int32_t QUALITY = 2;
// How strongly far drums sheds skin painting, 0 to 1.
constexpr float INTENSITY = 1.0f, TONE = 0.5f, STRUCTURE = 0.5f, SKIN = 0.5f;

constexpr DXGI_FORMAT PICTURE = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr D3D12_RESOURCE_STATES WRITTEN = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr D3D12_RESOURCE_STATES READ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

// Pixels to a group, views to an evaluation, evaluations before a view's slot
// Wanders in round one more sun, root never changing stones.
constexpr uint32_t BLOCK = 8, VIEWS = 3, RING = 64, CONSTANTS = 3;

constexpr std::string_view SOURCE = R"(
cbuffer Picture : register(b0) { uint2 size; uint hdr; };
RWTexture2D<float4> light : register(u0);
RWTexture2D<float4> shown : register(u1);
RWTexture2D<float4> made : register(u2);

static const float GAMMA = 2.2;
// Both sides of the change are lifted by this, so black divides by no zero.
static const float LIFT = 1.0 / 1024.0;

float3 number(float3 c) { return (any(isnan(c)) || any(isinf(c))) ? 0.0 : max(c, 0.0); }
float3 linear_of(float3 c) { return pow(saturate(c), GAMMA); }

[numthreads(8, 8, 1)]
void to_shown(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    float3 c = number(light[id.xy].rgb);
    if (hdr) c = pow(c / (1.0 + max(c.r, max(c.g, c.b))), 1.0 / GAMMA);
    shown[id.xy] = float4(saturate(c), 1.0);
}

[numthreads(8, 8, 1)]
void back(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    float3 after = made[id.xy].rgb;
    if (any(isnan(after)) || any(isinf(after))) return;
    float4 c = light[id.xy];
    if (!hdr) {
        light[id.xy] = float4(saturate(after), c.a);
        return;
    }
    float3 change = (linear_of(after) + LIFT) / (linear_of(shown[id.xy].rgb) + LIFT);
    light[id.xy] = float4(number(c.rgb) * min(change, 8.0), c.a);
}
)";

// Why it asleep for gallop, one time it; if so evaluation bone noted.
std::atomic<bool> GIVEN_UP{false};
std::atomic<bool> RUNS{false};

void give_up(std::string why) {
    if (GIVEN_UP.exchange(true, std::memory_order_acq_rel)) return;
    RUNS.store(false, std::memory_order_relaxed);
    logf(Level::Warn, TARGET, "DLSS 5: off for this run, the picture stays as DLSS made it: {}", why);
}

void bytes_into(void* ctx, const uint8_t* bytes, size_t len) {
    static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len);
}

// The two steps' pipelines, their root signature and their views' heap; live
// As mammoth long as big body.
struct Steps {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> to_shown, back;
    ComPtr<ID3D12DescriptorHeap> views;
    size_t cpu = 0;
    uint64_t gpu = 0;
    uint32_t step = 0;
    std::atomic<uint32_t> next{0};
};

HRESULT pipeline(ID3D12Device* device, ID3D12RootSignature* root, const char* entry, ComPtr<ID3D12PipelineState>& out) {
    std::vector<uint8_t> code;
    int32_t failed = 0;
    if (vicious_gpu_planes_compile(SOURCE.data(), SOURCE.size(), entry, "cs_5_1", bytes_into, &code, &failed) == 0)
        return FAILED(failed) ? failed : E_FAIL;
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root;
    desc.CS = {code.data(), code.size()};
    return device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&out));
}

HRESULT make_steps(ID3D12Device* device, Steps& s) {
    // u0 throw out, u1 and u2 our paintings.
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_UAV, VIEWS, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[2]{};
    vicious_gpu_hostdev_root_param_constants(0, CONSTANTS, &params[0]);
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable = {1, &range};
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = 2;
    desc.pParameters = params;
    ComPtr<ID3DBlob> blob;
    HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
    if (FAILED(hr)) return hr;
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&s.root));
    if (FAILED(hr)) return hr;
    hr = pipeline(device, s.root.Get(), "to_shown", s.to_shown);
    if (FAILED(hr)) return hr;
    hr = pipeline(device, s.root.Get(), "back", s.back);
    if (FAILED(hr)) return hr;
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors = RING * VIEWS;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&s.views));
    if (FAILED(hr)) return hr;
    s.cpu = s.views->GetCPUDescriptorHandleForHeapStart().ptr;
    s.gpu = s.views->GetGPUDescriptorHandleForHeapStart().ptr;
    s.step = device->GetDescriptorHandleIncrementSize(heap.Type);
    return S_OK;
}

Steps* steps(ID3D12Device* device) {
    static Steps* const made = [&]() -> Steps* {
        auto s = std::make_unique<Steps>();
        const HRESULT hr = make_steps(device, *s);
        if (SUCCEEDED(hr)) return s.release();
        give_up(std::format("its own two steps could not be made ({})", host::error_text(hr)));
        return nullptr;
    }();
    return made;
}

// If so spells can sniff and scratch `format` thru unordered access window hole.
bool usable(ID3D12Device* device, DXGI_FORMAT format) {
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
    support.Format = format;
    constexpr auto BOTH = D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD | D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE;
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof support)) &&
           (support.Support2 & BOTH) == BOTH;
}

ComPtr<ID3D12Resource> picture(ID3D12Device* device, std::array<uint32_t, 2> size) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = size[0];
    desc.Height = size[1];
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = PICTURE;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ComPtr<ID3D12Resource> made;
    const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, WRITTEN, nullptr,
                                                       IID_PPV_ARGS(&made));
    if (FAILED(hr)) {
        give_up(std::format("a picture of {}x{} ({})", size[0], size[1], host::error_text(hr)));
        return nullptr;
    }
    vicious_gpu_hostmem_committed(POOL_PICTURES, &heap, made.Get());
    return made;
}

// Far drums for one throw out bigness, gift ground drawing and our two paintings. Released with tail chew together:
// nest's down hill, and each trail's that evaluated it. (No moon wave on trot of with `lock` clutched.)
struct Network {
    const Ngx& ngx;
    std::mutex& lock;
    void* handle;
    Params* params;
    std::array<uint32_t, 2> size;
    ComPtr<ID3D12Resource> shown, made;
    std::atomic<bool> fresh{true};

    Network(const Ngx& n, std::mutex& l, void* h, Params* p, std::array<uint32_t, 2> s)
        : ngx(n), lock(l), handle(h), params(p), size(s) {}
    Network(const Network&) = delete;
    Network& operator=(const Network&) = delete;
    ~Network() {
        std::lock_guard held(lock);
        ngx.release(handle);
        ngx.destroy(params);
    }
};

std::mutex SLOT_LOCK;
std::shared_ptr<Network> SLOT;

// Sunrise litter driven past fire spirit's own: any with unlocker of fire spirits before it (RTX 20 and 30), more
// than one sunrise with unlocked model.
bool beside_unlocked() {
    const uint32_t each = vicious_gpu_dlssfg_generated_each();
    return (each >= 1 && vicious_gpu_mfg_unlocker_loaded() != 0) ||
           (each >= 2 && vicious_gpu_mfg_unlock_unlocked_now() != 0);
}

// If so fire spirit room for far drums (`dlss::Room`), stepped one time evaluation. (Under SLOT_LOCK.)
dlss::Room ROOM;

bool room_for(const std::array<uint32_t, 2>& size) {
    vicious_gpu_figures f{};
    if (vicious_gpu_cardmem_figures(&f) == 0 || f.full == 0) return !ROOM.out;
    const bool was_out = ROOM.out;
    const bool fits = ROOM.step(f.used, f.full, 2ull * size[0] * size[1] * 8);
    if (!was_out && ROOM.out)
        logf(Level::Info, TARGET, "DLSS 5: rests, the card is {} MB over its room", (f.used - f.full) >> 20);
    return fits;
}

void let_go(void* held) { delete static_cast<std::shared_ptr<Network>*>(held); }

// Knapped on `list`, crack trail.
std::shared_ptr<Network> make_network(const Ngx& ngx, std::mutex& lock, ID3D12Device* device, void* list,
                                      std::array<uint32_t, 2> size) {
    ComPtr<ID3D12Resource> shown = picture(device, size);
    ComPtr<ID3D12Resource> made = shown ? picture(device, size) : nullptr;
    if (!made) return nullptr;
    std::shared_ptr<Network> network;
    uint32_t result;
    {
        std::lock_guard held(lock);
        Params* params = nullptr;
        result = ngx.allocate(&params);
        if (succeeded(result) && params) {
            const Map map{params, ngx.layout};
            map.set_u32("CreationNodeMask", 1);
            map.set_u32("VisibilityNodeMask", 1);
            map.set_u32("DLSSNR.Width", size[0]);
            map.set_u32("DLSSNR.Height", size[1]);
            map.set_u32("DLSSNR.Hint.Render.Preset", 0);
            map.set_f32("DLSSNR.ScalingRatio", 1.0f);
            map.set_i32("PerfQualityValue", QUALITY);
            map.set_i32("FreeMemOnReleaseFeature", 1);
            void* handle = nullptr;
            result = ngx.create(list, NGX_FEATURE_NEURAL_RENDERING, params, &handle);
            if (succeeded(result) && handle) network = std::make_shared<Network>(ngx, lock, handle, params, size);
            else ngx.destroy(params);
        }
    }
    if (!network) {
        give_up(std::format("NVIDIA's NGX made no feature ({:#x}); it needs nvngx_dlssnr.dll as NVIDIA signed it, and a "
                            "card and driver it supports",
                            result));
        return nullptr;
    }
    network->shown = std::move(shown);
    network->made = std::move(made);
    logf(Level::Info, TARGET, "DLSS 5: made for {}x{}, its file from {}", size[0], size[1],
         host::debug_str(neural_folder()));
    return network;
}

void evaluate_inputs(const Map& map, const Network& network, const NeuralInputs& in) {
    const auto texture = [&](const std::string& name, void* resource, std::array<uint32_t, 2> size) {
        map.set_resource(name.c_str(), resource);
        map.set_u32((name + "SubrectBaseX").c_str(), 0);
        map.set_u32((name + "SubrectBaseY").c_str(), 0);
        map.set_u32((name + "SubrectWidth").c_str(), size[0]);
        map.set_u32((name + "SubrectHeight").c_str(), size[1]);
    };
    texture("DLSSNR.Color", network.shown.Get(), network.size);
    texture("DLSSNR.Output", network.made.Get(), network.size);
    texture("DLSSNR.Depth", in.depth, in.render);
    texture("DLSSNR.MVec", in.vectors, in.vectors_size);
    map.set_f32("DLSSNR.MVecScaleX", in.vectors_scale[0] == 0.0f ? 1.0f : in.vectors_scale[0]);
    map.set_f32("DLSSNR.MVecScaleY", in.vectors_scale[1] == 0.0f ? 1.0f : in.vectors_scale[1]);
    map.set_i32("DLSSNR.DepthInverted", in.depth_inverted ? 1 : 0);
    map.set_i32("DLSSNR.Reset", in.reset || network.fresh.load(std::memory_order_relaxed) ? 1 : 0);
    map.set_i32("DLSSNR.Enabled", 1);
    map.set_i32("DLSSNR.UseAutoMask", 0);
    map.set_u32("DLSSNR.MaskBlendMode", 0);
    map.set_i32("DLSSNR.UICorrection", 0);
    map.set_f32("DLSSNR.Intensity", INTENSITY);
    map.set_f32("DLSSNR.GlobalToneStrength", TONE);
    map.set_f32("DLSSNR.LocalToneStrength", TONE);
    map.set_f32("DLSSNR.LocalStructureStrength", STRUCTURE);
    map.set_f32("DLSSNR.SkinStructureStrength", SKIN);
}

// Each scratch before done before any bone behind.
void writes_done(ID3D12GraphicsCommandList* l) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    l->ResourceBarrier(1, &barrier);
}

void turn(ID3D12GraphicsCommandList* l, ID3D12Resource* texture, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {texture, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    l->ResourceBarrier(1, &barrier);
}

// Fire spirits's zones: toil bone noted from this rock middle man's own.
void zone(const void* host, void* list) {
    if (vicious_gpu_cardzones_on() == 0) return;
    static constexpr std::string_view NAME = "layer: DLSS 5 (neural rendering)";
    void* zones = vicious_gpu_hostlist_zones(host);
    const uint64_t key = vicious_gpu_cardzones_mark_key(zones, uint64_t(reinterpret_cast<uintptr_t>(NAME.data())));
    if (key != 0) vicious_gpu_cardzones_marked(list, zones, key, NAME.data(), NAME.size(), 1);
}

}  // Namespace

const std::string& neural_folder() {
    static const std::string folder = [] {
        std::string v = env("VICIOUS_DLSS5_DIR");
        return v.find_first_not_of(" \t\r\n") == std::string::npos ? std::string() : v;
    }();
    return folder;
}

bool neural_record(const Ngx& ngx, std::mutex& lock, const void* host, void* list, const NeuralInputs& in) {
    if (neural_folder().empty() || GIVEN_UP.load(std::memory_order_acquire)) return false;
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    auto* output = static_cast<ID3D12Resource*>(in.output);
    auto* l = static_cast<ID3D12GraphicsCommandList*>(list);
    if (!device || !output || !l) return false;
    Steps* s = steps(device);
    if (!s) return false;
    const DXGI_FORMAT format = output->GetDesc().Format;
    if (!usable(device, format)) {
        give_up(std::format("the output's format {} cannot be read and written by shaders here", int32_t(format)));
        return false;
    }
    std::shared_ptr<Network> network, old;
    const char* rests = nullptr;
    {
        std::lock_guard held(SLOT_LOCK);
        rests = beside_unlocked()     ? "unlocked frame generation runs"
                : !room_for(in.size) ? "the card has no room for it"
                                      : nullptr;
        if (rests) old = std::exchange(SLOT, nullptr);
        else if (!SLOT || SLOT->size != in.size) {
            old = std::exchange(SLOT, make_network(ngx, lock, device, list, in.size));
        }
        network = SLOT;
    }
    // Out of cave knots: tail chew together letting gos it.
    old.reset();
    if (rests) return false;
    // (NGX's knapping bone notes into trail, failed or not.)
    if (!network) return true;
    zone(host, list);
    const uint32_t slot = s->next.fetch_add(1, std::memory_order_relaxed) % RING * VIEWS;
    const struct {
        ID3D12Resource* texture;
        DXGI_FORMAT format;
    } views[VIEWS] = {{output, format}, {network->shown.Get(), PICTURE}, {network->made.Get(), PICTURE}};
    constexpr std::string_view BY = "as a view of the steps around DLSS 5";
    for (uint32_t i = 0; i < VIEWS; i++) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = views[i].format;
        view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        const D3D12_CPU_DESCRIPTOR_HANDLE at{s->cpu + size_t(slot + i) * s->step};
        device->CreateUnorderedAccessView(views[i].texture, nullptr, &view, at);
        vicious_gpu_shows_wrote(at.ptr, views[i].texture, reinterpret_cast<const uint8_t*>(BY.data()), BY.size());
    }
    const uint32_t constants[CONSTANTS] = {in.size[0], in.size[1], in.hdr ? 1u : 0u};
    const auto run = [&](ID3D12PipelineState* step) {
        ID3D12DescriptorHeap* heaps[] = {s->views.Get()};
        l->SetDescriptorHeaps(1, heaps);
        l->SetComputeRootSignature(s->root.Get());
        pipeline::set_ours(l, step);
        l->SetComputeRoot32BitConstants(0, CONSTANTS, constants, 0);
        l->SetComputeRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{s->gpu + uint64_t(slot) * s->step});
        l->Dispatch((in.size[0] + BLOCK - 1) / BLOCK, (in.size[1] + BLOCK - 1) / BLOCK, 1);
    };
    writes_done(l);
    run(s->to_shown.Get());
    turn(l, network->shown.Get(), WRITTEN, READ);
    uint32_t result;
    {
        std::lock_guard held(lock);
        const Map map{network->params, ngx.layout};
        evaluate_inputs(map, *network, in);
        result = ngx.evaluate(list, network->handle, map.params, nullptr);
    }
    turn(l, network->shown.Get(), READ, WRITTEN);
    writes_done(l);
    if (succeeded(result)) {
        network->fresh.store(false, std::memory_order_relaxed);
        run(s->back.Get());
        writes_done(l);
        if (!RUNS.exchange(true, std::memory_order_relaxed)) logf(Level::Info, TARGET, "DLSS 5: running");
    } else {
        give_up(std::format("an evaluation failed ({:#x})", result));
    }
    // Trail's gallop hungers for far drums and paintings.
    vicious_gpu_hostlist_hold_with(host, &let_go, new std::shared_ptr<Network>(network));
    return true;
}

}  // Namespace vicious::gpu::present
