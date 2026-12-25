// The pictures DLSS reads, made ready for it.
//
// Clean copies (VICIOUS_DLSS_CLEAN, on unless 0): a NaN or an infinity in the
// colour or the motion vectors is spread by DLSS over the pixels around it
// and kept in its history: a black square that fades over some frames. DLSS
// reads a copy in which each is 0. The title's textures are never written.
//
// The mask (VICIOUS_DLSS_MASK, on unless 0): the title tells its upscaler
// which pixels show things the motion vectors do not follow (surfaces whose
// picture moves by itself) in two masks, a reactive one and one of transparent
// things. DLSS has one input for it, 1 where the new frame counts for more and
// 0 elsewhere: 1 where either is at least a quarter. (The title writes one half
// or 0: one half lies between two values of its 8 bits, and may be held as the
// lower one.)
//
// Each is one compute pass on the title's list right before DLSS's; the
// passes of a frame run beside each other between one group of barriers and
// one back, so that the card waits for its work before them once and not once
// for each. Our textures rest in the common layout, which holds the shaders'
// reads, and are taken to the unordered access layout and back around the
// writes. Root signature, pipelines and the heap of views are ours; DLSS sets
// its own after, and the title's next draw its own again.
//
// A failure is said once and gives both up for the run: DLSS then reads the
// title's textures, without a mask.
#include "gpu/present/dlssinputs.h"

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bridge/gpu.h"
#include "bridge/gpuhost.h"
#include "bridge/gpulist.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "gpu/common.h"
#include "gpu/host/sidecar.h"

namespace vicious::gpu::present::dlssinputs {
namespace {

using Microsoft::WRL::ComPtr;

constexpr std::string_view TARGET = "vicious_gpu::dlss";
// The account's pool of the layer's own pictures.
constexpr size_t POOL_PICTURES = 8;
constexpr uint32_t BLOCK = 8;
// Three views a pass (two read, one written), a ring of passes.
constexpr uint32_t VIEWS_A_PASS = 3, PASSES = 64;
// Most times one of our textures is made anew.
constexpr uint32_t MAKES = 64;

constexpr std::string_view SOURCE = R"(
cbuffer Sizes : register(b0) { uint2 size; uint2 first_last; uint2 second_last; uint have; uint colour; };
Texture2D<float4> first : register(t0);
Texture2D<float4> second : register(t1);
#if MASK
RWTexture2D<unorm float> made : register(u0);
float part(Texture2D<float4> from, uint2 at, uint2 last)
{
    const float v = from.Load(int3(min(at, last), 0)).x;
    return isfinite(v) ? v : 0.0;
}
#else
RWTexture2D<float4> made : register(u0);
float number(float v) { return isfinite(v) ? (colour != 0 ? max(v, 0.0) : v) : 0.0; }
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= size)) return;
#if MASK
    const float a = (have & 1) != 0 ? part(first, id.xy, first_last) : 0.0;
    const float b = (have & 2) != 0 ? part(second, id.xy, second_last) : 0.0;
    made[id.xy] = max(a, b) >= 0.25 ? 1.0 : 0.0;
#else
    const float4 v = first.Load(int3(id.xy, 0));
    made[id.xy] = float4(number(v.x), number(v.y), number(v.z), number(v.w));
#endif
}
)";

struct Constants {
    uint32_t size[2];
    uint32_t first_last[2];
    uint32_t second_last[2];
    uint32_t have;
    uint32_t colour;
};
constexpr uint32_t CONSTANTS = sizeof(Constants) / 4;

std::atomic<bool> GIVEN_UP{false};

void give_up(const std::string& why) {
    if (GIVEN_UP.exchange(true, std::memory_order_acq_rel)) return;
    logf(Level::Warn, TARGET,
         "DLSS: its pictures are handed over as the title made them, without a mask, for the rest of the run: {}", why);
}

bool switched(const char* name, std::string_view what) {
    const bool on = env(name) != "0";
    logf(Level::Info, TARGET, "DLSS: {} ({}, 0 turns it off) on={}", what, name, on);
    return on;
}

bool clean_on() {
    static const bool on = switched("VICIOUS_DLSS_CLEAN",
                                    "colour and motion vectors copied with every value that is no number made 0");
    return on;
}

// The format a shader reads a texture of format `f` as, for numbers in
// [0, 1] or floats; unknown for any other.
DXGI_FORMAT read_format(DXGI_FORMAT f) {
    switch (f) {
        case DXGI_FORMAT_R32G32B32A32_TYPELESS: return DXGI_FORMAT_R32G32B32A32_FLOAT;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        case DXGI_FORMAT_R32G32_TYPELESS: return DXGI_FORMAT_R32G32_FLOAT;
        case DXGI_FORMAT_R16G16_TYPELESS: return DXGI_FORMAT_R16G16_FLOAT;
        case DXGI_FORMAT_R32_TYPELESS: return DXGI_FORMAT_R32_FLOAT;
        case DXGI_FORMAT_R16_TYPELESS: return DXGI_FORMAT_R16_FLOAT;
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_R8G8_TYPELESS: return DXGI_FORMAT_R8G8_UNORM;
        case DXGI_FORMAT_R8_TYPELESS: return DXGI_FORMAT_R8_UNORM;
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R32G32_FLOAT:
        case DXGI_FORMAT_R16G16_FLOAT:
        case DXGI_FORMAT_R11G11B10_FLOAT:
        case DXGI_FORMAT_R32_FLOAT:
        case DXGI_FORMAT_R16_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_UNORM:
        case DXGI_FORMAT_R16G16_UNORM:
        case DXGI_FORMAT_R16_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8_UNORM:
        case DXGI_FORMAT_R8_UNORM: return f;
        default: return DXGI_FORMAT_UNKNOWN;
    }
}

bool holds_floats(DXGI_FORMAT f) {
    switch (f) {
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R32G32_FLOAT:
        case DXGI_FORMAT_R16G16_FLOAT:
        case DXGI_FORMAT_R11G11B10_FLOAT:
        case DXGI_FORMAT_R32_FLOAT:
        case DXGI_FORMAT_R16_FLOAT: return true;
        default: return false;
    }
}

bool plain(const D3D12_RESOURCE_DESC& d) {
    return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.DepthOrArraySize == 1 && d.SampleDesc.Count == 1;
}

void bytes_into(void* ctx, const uint8_t* bytes, size_t len) {
    static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len);
}

struct Passes {
    ComPtr<ID3D12RootSignature> root;
    // 0 the clean copy's, 1 the mask's.
    ComPtr<ID3D12PipelineState> pipelines[2];
    ComPtr<ID3D12DescriptorHeap> views;
    size_t cpu = 0;
    uint64_t gpu = 0;
    uint32_t step = 0;
    std::atomic<uint32_t> next{0};
    // What was made last: the colour's copy, the vectors' and the mask.
    std::mutex lock;
    ComPtr<ID3D12Resource> made[3];
    uint32_t times[3] = {};
};

std::string make(ID3D12Device* device, Passes& p) {
    D3D12_DESCRIPTOR_RANGE ranges[2]{};
    ranges[0] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
    ranges[1] = {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 2};
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants = {0, 0, CONSTANTS};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable = {2, ranges};
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = 2;
    desc.pParameters = params;
    ComPtr<ID3DBlob> blob;
    HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
    if (SUCCEEDED(hr))
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&p.root));
    if (FAILED(hr)) return "the root signature: " + host::error_text(hr);
    for (int k = 0; k < 2; k++) {
        const std::string text = std::format("#define MASK {}\n{}", k, SOURCE);
        std::vector<uint8_t> code;
        int32_t failed = 0;
        if (vicious_gpu_planes_compile(text.data(), text.size(), "main", "cs_5_1", bytes_into, &code, &failed) == 0)
            return "a pass did not compile: " + host::error_text(failed);
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = p.root.Get();
        pipeline.CS = {code.data(), code.size()};
        hr = device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&p.pipelines[k]));
        if (FAILED(hr)) return "a pipeline: " + host::error_text(hr);
    }
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors = VIEWS_A_PASS * PASSES;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&p.views));
    if (FAILED(hr)) return "the heap of views: " + host::error_text(hr);
    p.cpu = p.views->GetCPUDescriptorHandleForHeapStart().ptr;
    p.gpu = p.views->GetGPUDescriptorHandleForHeapStart().ptr;
    p.step = device->GetDescriptorHandleIncrementSize(heap.Type);
    return {};
}

Passes* passes(ID3D12Device* device) {
    static Passes* const made = [&]() -> Passes* {
        auto* p = new Passes();
        const std::string why = make(device, *p);
        if (why.empty()) return p;
        give_up(why);
        delete p;
        return nullptr;
    }();
    return made;
}

// Our texture `which` at this size and format: the one made last, or a new
// one (the lists that name the old one keep it).
ComPtr<ID3D12Resource> ours(ID3D12Device* device, Passes& p, size_t which, uint64_t width, uint32_t height,
                            DXGI_FORMAT format) {
    std::lock_guard held(p.lock);
    if (p.made[which]) {
        const D3D12_RESOURCE_DESC d = p.made[which]->GetDesc();
        if (d.Width == width && d.Height == height && d.Format == format) return p.made[which];
    }
    // (Pictures of two sizes in turn would make one a frame.)
    if (++p.times[which] > MAKES) {
        give_up(std::format("its pictures changed their size {} times", MAKES));
        return nullptr;
    }
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc = {1, 0};
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> made;
    const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON,
                                                       nullptr, IID_PPV_ARGS(&made));
    if (FAILED(hr) || !made) {
        give_up(std::format("a texture of {}x{}, format {}: {}", width, height, int32_t(format), host::error_text(hr)));
        return nullptr;
    }
    vicious_gpu_hostmem_committed(POOL_PICTURES, &heap, made.Get());
    constexpr const char* WHAT[3] = {"colour", "motion vectors", "mask"};
    logf(Level::Info, TARGET, "DLSS: a texture for its {} made size={}x{} format={}", WHAT[which], width, height,
         int32_t(format));
    p.made[which] = made;
    return made;
}

struct Read {
    ID3D12Resource* texture = nullptr;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

// A pass: `pipeline` (0 the clean copy's, 1 the mask's) reads the two, writes
// `to`.
struct Pass {
    uint32_t pipeline = 0;
    Read reads[2];
    ComPtr<ID3D12Resource> to;
    Constants c{};
};

// The first `n` of `todo` on `list`, beside each other. False if there was no
// list to record into.
bool run(const void* list, ID3D12Device* device, Passes& p, const Pass (&todo)[3], uint32_t n) {
    vicious_gpu_host_list parts{};
    vicious_gpu_hostlist_parts(list, &parts);
    auto* l = static_cast<ID3D12GraphicsCommandList*>(parts.list);
    if (!l) return false;
    D3D12_TEXTURE_BARRIER there[3]{}, back[3]{};
    uint32_t slots[3] = {};
    for (uint32_t k = 0; k < n; k++) {
        const Pass& pass = todo[k];
        slots[k] = p.next.fetch_add(1, std::memory_order_relaxed) % PASSES * VIEWS_A_PASS;
        const auto cpu = [&](uint32_t at) {
            return D3D12_CPU_DESCRIPTOR_HANDLE{p.cpu + size_t(slots[k] + at) * p.step};
        };
        constexpr std::string_view BY = "as a view of the passes before DLSS";
        for (uint32_t i = 0; i < 2; i++) {
            const Read& from = pass.reads[i];
            D3D12_SHADER_RESOURCE_VIEW_DESC read{};
            read.Format = from.texture ? from.format : DXGI_FORMAT_R8_UNORM;
            read.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            read.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            read.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(from.texture, &read, cpu(i));
            if (from.texture)
                vicious_gpu_shows_wrote(cpu(i).ptr, from.texture, reinterpret_cast<const uint8_t*>(BY.data()), BY.size());
        }
        ID3D12Resource* to = pass.to.Get();
        D3D12_UNORDERED_ACCESS_VIEW_DESC write{};
        write.Format = to->GetDesc().Format;
        write.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(to, nullptr, &write, cpu(2));
        vicious_gpu_shows_wrote(cpu(2).ptr, to, reinterpret_cast<const uint8_t*>(BY.data()), BY.size());
        there[k].SyncBefore = D3D12_BARRIER_SYNC_ALL;
        there[k].SyncAfter = D3D12_BARRIER_SYNC_COMPUTE_SHADING;
        there[k].AccessBefore = D3D12_BARRIER_ACCESS_COMMON;
        there[k].AccessAfter = D3D12_BARRIER_ACCESS_UNORDERED_ACCESS;
        there[k].LayoutBefore = D3D12_BARRIER_LAYOUT_COMMON;
        there[k].LayoutAfter = D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS;
        there[k].pResource = to;
        there[k].Subresources = {0, 1, 0, 1, 0, 1};
        back[k] = there[k];
        std::swap(back[k].SyncBefore, back[k].SyncAfter);
        std::swap(back[k].AccessBefore, back[k].AccessAfter);
        std::swap(back[k].LayoutBefore, back[k].LayoutAfter);
    }
    vicious_gpu_barriers_record_textures(l, there, n);
    ID3D12DescriptorHeap* heaps[] = {p.views.Get()};
    l->SetDescriptorHeaps(1, heaps);
    l->SetComputeRootSignature(p.root.Get());
    for (uint32_t k = 0; k < n; k++) {
        const Pass& pass = todo[k];
        if (k == 0 || todo[k - 1].pipeline != pass.pipeline) l->SetPipelineState(p.pipelines[pass.pipeline].Get());
        l->SetComputeRoot32BitConstants(0, CONSTANTS, &pass.c, 0);
        l->SetComputeRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{p.gpu + uint64_t(slots[k]) * p.step});
        l->Dispatch((pass.c.size[0] + BLOCK - 1) / BLOCK, (pass.c.size[1] + BLOCK - 1) / BLOCK, 1);
    }
    vicious_gpu_barriers_record_textures(l, back, n);
    for (uint32_t k = 0; k < n; k++) vicious_gpu_list_keep(list, todo[k].to.Get());
    return true;
}

// The clean copy of `texture` (`which`: 0 the colour, 1 the motion vectors)
// as a pass. False where it is read as it is.
bool cleaning(ID3D12Device* device, Passes& p, ID3D12Resource* texture, uint32_t which, Pass& out) {
    if (!texture) return false;
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    const DXGI_FORMAT format = read_format(desc.Format);
    if (!plain(desc) || !holds_floats(format)) return false;
    out.to = ours(device, p, which, desc.Width, desc.Height, format);
    if (!out.to) return false;
    out.pipeline = 0;
    out.reads[0] = {texture, format};
    out.c.size[0] = uint32_t(desc.Width);
    out.c.size[1] = desc.Height;
    out.c.colour = which == 0 ? 1 : 0;
    return true;
}

// The title's two masks as one, of the colour's size, as a pass. False
// without a mask that can be read.
bool masking(ID3D12Device* device, Passes& p, ID3D12Resource* colour, void* const (&given)[2], Pass& out) {
    const D3D12_RESOURCE_DESC size = colour->GetDesc();
    out.c.size[0] = uint32_t(size.Width);
    out.c.size[1] = size.Height;
    uint32_t* last[2] = {out.c.first_last, out.c.second_last};
    for (uint32_t i = 0; i < 2; i++) {
        auto* texture = static_cast<ID3D12Resource*>(given[i]);
        if (!texture) continue;
        const D3D12_RESOURCE_DESC d = texture->GetDesc();
        const DXGI_FORMAT format = read_format(d.Format);
        if (!plain(d) || format == DXGI_FORMAT_UNKNOWN) {
            static std::atomic<bool> said{false};
            if (!said.exchange(true, std::memory_order_relaxed))
                logf(Level::Warn, TARGET, "DLSS: a mask of the title's has a format not read (said once) format={}",
                     int32_t(d.Format));
            continue;
        }
        out.reads[i] = {texture, format};
        last[i][0] = uint32_t(d.Width) - 1;
        last[i][1] = d.Height - 1;
        out.c.have |= 1u << i;
    }
    if (out.c.have == 0) return false;
    out.pipeline = 1;
    out.to = ours(device, p, 2, size.Width, size.Height, DXGI_FORMAT_R8_UNORM);
    return out.to != nullptr;
}

}  // namespace

bool mask_on() {
    static const bool on = switched("VICIOUS_DLSS_MASK",
                                    "the title's masks of surfaces that move by themselves handed to DLSS as one");
    return on;
}

Pictures ready(const void* list, void* colour, void* vectors, void* reactive, void* transparent) {
    const Pictures as_given{colour, vectors, nullptr};
    if (!colour || GIVEN_UP.load(std::memory_order_acquire)) return as_given;
    const bool masked = (reactive || transparent) && mask_on();
    if (!masked && !clean_on()) return as_given;
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    Passes* p = device ? passes(device) : nullptr;
    if (!p) return as_given;
    Pass todo[3];
    uint32_t n = 0;
    Pictures out = as_given;
    if (clean_on()) {
        if (cleaning(device, *p, static_cast<ID3D12Resource*>(colour), 0, todo[n])) out.colour = todo[n++].to.Get();
        if (cleaning(device, *p, static_cast<ID3D12Resource*>(vectors), 1, todo[n])) out.vectors = todo[n++].to.Get();
    }
    void* const given[2] = {reactive, transparent};
    if (masked && masking(device, *p, static_cast<ID3D12Resource*>(colour), given, todo[n])) out.mask = todo[n++].to.Get();
    if (n == 0 || !run(list, device, *p, todo, n)) return as_given;
    return out;
}

}  // namespace vicious::gpu::present::dlssinputs
