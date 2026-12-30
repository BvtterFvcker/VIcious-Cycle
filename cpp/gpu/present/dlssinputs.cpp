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
// What was hidden a frame ago (VICIOUS_DLSS_UNCOVERED, on unless 0): behind a
// post, a sign or a truck that moves over the picture lies ground that came
// into view this frame, and its place a frame ago holds the post. DLSS takes
// some of that along: faint copies of the post beside it, a sign smeared into
// the skyline. The mask is 1 there too: where something at least WHOLE nearer
// lay within a pixel of the place a frame ago (the motion vectors, the last
// frame's depth) and now nothing that near lies within two pixels, or the
// nearest thing there moved by a pixel or more against the place. An edge
// that stands still has the near thing beside it in both frames and is never
// marked, nor is a thing that drives off, itself nearer a frame ago. For it
// the mask's pass keeps each frame's depth, the nearest of 3x3 pixels.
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
// The views of a pass (read, then written), a ring of passes.
constexpr uint32_t READS = 5, WRITES = 2, VIEWS_A_PASS = READS + WRITES, PASSES = 64;
// Our textures: the colour's copy, the vectors', the mask, and the depth of
// this frame and the last in turn.
constexpr size_t COLOUR = 0, VECTORS = 1, MASK = 2, DEPTHS = 3, TEXTURES = 5;
// Most times one of our textures is made anew.
constexpr uint32_t MAKES = 64;

constexpr std::string_view SOURCE = R"(
cbuffer Sizes : register(b0) { uint2 size; uint2 first_last; uint2 second_last; uint have; uint colour; float2 scale; };
Texture2D<float4> first : register(t0);
Texture2D<float4> second : register(t1);
#if MASK == 1
RWTexture2D<unorm float> made : register(u0);
RWTexture2D<float> kept : register(u1);
Texture2D<float> depth : register(t2);
Texture2D<float4> motion : register(t3);
Texture2D<float> before : register(t4);
// How much nearer than what is seen now the thing must have been that hid it.
static const float WHOLE = 1.3;
// (The depth is 0 far off and grows towards the camera; the title marks some pixels by its sign.)
float near_at(int2 at) { return abs(depth.Load(int3(clamp(at, 0, int2(size) - 1), 0))); }
float part(Texture2D<float4> from, uint2 at, uint2 last)
{
    const float v = from.Load(int3(min(at, last), 0)).x;
    return isfinite(v) ? v : 0.0;
}
#elif MASK == 3
RWTexture2D<unorm float> made : register(u0);
Texture2D<float4> picture : register(t2);
float part(Texture2D<float4> from, uint2 at, uint2 last)
{
    const float v = from.Load(int3(min(at, last), 0)).x;
    return isfinite(v) ? v : 0.0;
}
float light(int2 at)
{
    const float v = dot(picture.Load(int3(clamp(at, 0, int2(size) - 1), 0)).rgb, float3(0.2126, 0.7152, 0.0722));
    return isfinite(v) ? max(v, 0.0) : 0.0;
}
#else
RWTexture2D<float4> made : register(u0);
float number(float v) { return isfinite(v) ? (colour != 0 ? max(v, 0.0) : v) : 0.0; }
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= size)) return;
#if MASK == 2
    // The picture stretched: the four pixels round the place, each by its share.
    const float2 at = max((float2(id.xy) + 0.5) * float2(first_last + 1) / float2(size) - 0.5, 0.0);
    const uint2 low = min(uint2(at), first_last), high = min(low + 1, first_last);
    const float2 part = saturate(at - float2(low));
    const float4 top = lerp(first.Load(int3(low, 0)), first.Load(int3(high.x, low.y, 0)), part.x);
    const float4 bottom = lerp(first.Load(int3(low.x, high.y, 0)), first.Load(int3(high, 0)), part.x);
    const float4 v = lerp(top, bottom, part.y);
    made[id.xy] = float4(number(v.x), number(v.y), number(v.z), number(v.w));
#elif MASK == 1
    const float a = (have & 1) != 0 ? part(first, id.xy, first_last) : 0.0;
    const float b = (have & 2) != 0 ? part(second, id.xy, second_last) : 0.0;
    bool fresh = max(a, b) >= 0.25;
    [branch] if ((have & 4) != 0) {
        const int2 at = int2(id.xy);
        float nearest = 0.0;
        [unroll] for (int k = 0; k < 9; k++) nearest = max(nearest, near_at(at + int2(k % 3, k / 3) - 1));
        kept[id.xy] = nearest;
        const float2 own = motion.Load(int3(id.xy, 0)).xy;
        const float2 was = float2(id.xy) + 0.5 + own * scale;
        [branch] if (!fresh && (have & 8) != 0 && all(was >= 0.0) && all(was < float2(size))) {
            const float then = before.Load(int3(int2(was), 0)), seen = near_at(at) * WHOLE;
            [branch] if (then > seen) {
                // The nearest thing beside it now: one that keeps its place there hid nothing.
                float beside = 0.0;
                int2 of = 0;
                [loop] for (int y = -2; y <= 2; y++)
                    for (int x = -2; x <= 2; x++) {
                        const float d = near_at(at + int2(x, y));
                        if (d > beside) { beside = d; of = int2(x, y); }
                    }
                fresh = beside <= seen;
                [branch] if (!fresh) {
                    const float2 its = motion.Load(int3(clamp(at + of, 0, int2(size) - 1), 0)).xy;
                    fresh = length((its - own) * scale) >= 1.0;
                }
            }
        }
    }
    made[id.xy] = fresh ? 1.0 : 0.0;
#elif MASK == 3
    // For Ray Reconstruction, by degrees: the title's masks, and a lone spark among darker points (one lucky ray).
    const float a = (have & 1) != 0 ? part(first, id.xy, first_last) : 0.0;
    const float b = (have & 2) != 0 ? part(second, id.xy, second_last) : 0.0;
    const float here = light(int2(id.xy));
    float spark = 0.0;
    [branch] if (here > 4.0) {
        float around = -here;
        [unroll] for (int k = 0; k < 9; k++) around += light(int2(id.xy) + int2(k % 3, k / 3) - 1);
        spark = saturate((here - 4.0) / 12.0) * 0.85 * saturate((here / max(around / 8.0, 0.25) - 2.5) / 1.5);
    }
    made[id.xy] = saturate(max(max(a, b), spark));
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
    // Bits: 1 and 2 the title's masks, 4 the depth and the motion vectors, 8
    // the last frame's depth.
    uint32_t have;
    uint32_t colour;
    float scale[2];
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

bool uncovered_on() {
    static const bool on = switched("VICIOUS_DLSS_UNCOVERED",
                                    "what something nearer hid a frame ago is taken from the new frame");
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

// The same for the depth in a texture of format `f`, alone or beside a stencil.
DXGI_FORMAT depth_format(DXGI_FORMAT f) {
    if (f == DXGI_FORMAT_R32G8X24_TYPELESS) return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    return f == DXGI_FORMAT_R32_TYPELESS || f == DXGI_FORMAT_R32_FLOAT ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_UNKNOWN;
}

bool plain(const D3D12_RESOURCE_DESC& d) {
    return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.DepthOrArraySize == 1 && d.SampleDesc.Count == 1;
}

void bytes_into(void* ctx, const uint8_t* bytes, size_t len) {
    static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len);
}

struct Passes {
    ComPtr<ID3D12RootSignature> root;
    // 0 the clean copy's, 1 the mask's, 2 the stretched picture's.
    ComPtr<ID3D12PipelineState> pipelines[4];
    ComPtr<ID3D12DescriptorHeap> views;
    size_t cpu = 0;
    uint64_t gpu = 0;
    uint32_t step = 0;
    std::atomic<uint32_t> next{0};
    std::mutex lock;
    ComPtr<ID3D12Resource> made[TEXTURES];
    uint32_t times[TEXTURES] = {};
    uint64_t made_at[TEXTURES] = {};
    // Which of the two depths is written next, and whether the other holds the
    // last frame's.
    uint32_t turn = 0;
    bool kept = false;
};

std::string make(ID3D12Device* device, Passes& p) {
    D3D12_DESCRIPTOR_RANGE ranges[2]{};
    ranges[0] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, READS, 0, 0, 0};
    ranges[1] = {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, WRITES, 0, 0, READS};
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
    // (Fourth spear only for other hunter. Breaks: his loss alone, three stay good.)
    const int spears = vicious_gpu_dlss_rays_wanted() != 0 ? 4 : 3;
    for (int k = 0; k < spears; k++) {
        const std::string text = std::format("#define MASK {}\n{}", k, SOURCE);
        std::vector<uint8_t> code;
        int32_t failed = 0;
        const bool compiled = vicious_gpu_planes_compile(text.data(), text.size(), "main", "cs_5_1", bytes_into, &code, &failed) != 0;
        if (!compiled && k < 3) return "a pass did not compile: " + host::error_text(failed);
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = p.root.Get();
        pipeline.CS = {code.data(), code.size()};
        hr = compiled ? device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&p.pipelines[k])) : HRESULT(failed);
        if (FAILED(hr) && k < 3) return "a pipeline: " + host::error_text(hr);
        if (!p.pipelines[k])
            logf(Level::Warn, TARGET, "Ray Reconstruction: its mask could not be made, it goes without error={}", host::error_text(hr));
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
    // (Long rest between: count from one again.)
    const uint64_t now = GetTickCount64();
    if (now - p.made_at[which] > 5000) p.times[which] = 0;
    p.made_at[which] = now;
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
    constexpr const char* WHAT[TEXTURES] = {"colour", "motion vectors", "mask", "depth", "depth"};
    logf(Level::Info, TARGET, "DLSS: a texture for its {} made size={}x{} format={}", WHAT[which], width, height,
         int32_t(format));
    p.made[which] = made;
    return made;
}

struct Read {
    ID3D12Resource* texture = nullptr;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

// A pass: `pipeline` (0 the clean copy's, 1 the mask's, 2 the stretched
// picture's, 3 the mask's for Ray Reconstruction) reads `reads`, writes
// `to` (null: none there).
struct Pass {
    uint32_t pipeline = 0;
    Read reads[READS];
    ComPtr<ID3D12Resource> to[WRITES];
    // The one of ours it reads.
    ComPtr<ID3D12Resource> before;
    Constants c{};
};

// The first `n` of `todo` on `list`, beside each other. False if there was no
// list to record into.
bool run(const void* list, ID3D12Device* device, Passes& p, const Pass (&todo)[3], uint32_t n) {
    vicious_gpu_host_list parts{};
    vicious_gpu_hostlist_parts(list, &parts);
    auto* l = static_cast<ID3D12GraphicsCommandList*>(parts.list);
    if (!l) return false;
    D3D12_TEXTURE_BARRIER there[3 * WRITES]{}, back[3 * WRITES]{};
    uint32_t slots[3] = {}, written = 0;
    for (uint32_t k = 0; k < n; k++) {
        const Pass& pass = todo[k];
        slots[k] = p.next.fetch_add(1, std::memory_order_relaxed) % PASSES * VIEWS_A_PASS;
        const auto cpu = [&](uint32_t at) {
            return D3D12_CPU_DESCRIPTOR_HANDLE{p.cpu + size_t(slots[k] + at) * p.step};
        };
        constexpr std::string_view BY = "as a view of the passes before DLSS";
        for (uint32_t i = 0; i < READS; i++) {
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
        for (uint32_t i = 0; i < WRITES; i++) {
            ID3D12Resource* to = pass.to[i].Get();
            D3D12_UNORDERED_ACCESS_VIEW_DESC write{};
            write.Format = to ? to->GetDesc().Format : DXGI_FORMAT_R32_FLOAT;
            write.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
            device->CreateUnorderedAccessView(to, nullptr, &write, cpu(READS + i));
            if (!to) continue;
            vicious_gpu_shows_wrote(cpu(READS + i).ptr, to, reinterpret_cast<const uint8_t*>(BY.data()), BY.size());
            D3D12_TEXTURE_BARRIER& b = there[written];
            b.SyncBefore = D3D12_BARRIER_SYNC_ALL;
            b.SyncAfter = D3D12_BARRIER_SYNC_COMPUTE_SHADING;
            b.AccessBefore = D3D12_BARRIER_ACCESS_COMMON;
            b.AccessAfter = D3D12_BARRIER_ACCESS_UNORDERED_ACCESS;
            b.LayoutBefore = D3D12_BARRIER_LAYOUT_COMMON;
            b.LayoutAfter = D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS;
            b.pResource = to;
            b.Subresources = {0, 1, 0, 1, 0, 1};
            back[written] = b;
            std::swap(back[written].SyncBefore, back[written].SyncAfter);
            std::swap(back[written].AccessBefore, back[written].AccessAfter);
            std::swap(back[written].LayoutBefore, back[written].LayoutAfter);
            written++;
        }
    }
    vicious_gpu_barriers_record_textures(l, there, written);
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
    vicious_gpu_barriers_record_textures(l, back, written);
    for (uint32_t k = 0; k < n; k++)
        for (ID3D12Resource* const one : {todo[k].to[0].Get(), todo[k].to[1].Get(), todo[k].before.Get()})
            if (one) vicious_gpu_list_keep(list, one);
    return true;
}

// The clean copy of `texture` (`which`: COLOUR or VECTORS)
// as a pass. False where it is read as it is.
bool cleaning(ID3D12Device* device, Passes& p, ID3D12Resource* texture, uint32_t which, Pass& out) {
    if (!texture) return false;
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    const DXGI_FORMAT format = read_format(desc.Format);
    if (!plain(desc) || !holds_floats(format)) return false;
    out.to[0] = ours(device, p, which, desc.Width, desc.Height, format);
    if (!out.to[0]) return false;
    out.pipeline = 0;
    out.reads[0] = {texture, format};
    out.c.size[0] = uint32_t(desc.Width);
    out.c.size[1] = desc.Height;
    out.c.colour = which == COLOUR ? 1 : 0;
    return true;
}

// The depth and the motion vectors for the mask's pass, this frame's depth kept
// and the last one's read. Nothing where they cannot be had.
void uncovering(ID3D12Device* device, Passes& p, const Given& given, Pass& out) {
    auto* depth = static_cast<ID3D12Resource*>(given.depth);
    auto* vectors = static_cast<ID3D12Resource*>(given.vectors);
    if (!depth || !vectors || !uncovered_on()) return;
    const D3D12_RESOURCE_DESC d = depth->GetDesc(), v = vectors->GetDesc();
    const DXGI_FORMAT seen = depth_format(d.Format), moves = read_format(v.Format);
    if (!plain(d) || !plain(v) || seen == DXGI_FORMAT_UNKNOWN || !holds_floats(moves) ||
        d.Width != out.c.size[0] || d.Height != out.c.size[1] || v.Width != d.Width || v.Height != d.Height) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            logf(Level::Info, TARGET,
                 "DLSS: what comes into view is not marked: depth {}x{} format {}, motion vectors {}x{} format {}",
                 d.Width, d.Height, int32_t(d.Format), v.Width, v.Height, int32_t(v.Format));
        return;
    }
    // (The frame whose depth is kept now, and whether the last one's was.)
    uint32_t turn;
    bool kept;
    ComPtr<ID3D12Resource> last;
    {
        std::lock_guard held(p.lock);
        kept = std::exchange(p.kept, false) && !given.reset;
        turn = p.turn ^= 1;
        last = p.made[DEPTHS + (turn ^ 1)];
    }
    out.to[1] = ours(device, p, DEPTHS + turn, d.Width, d.Height, DXGI_FORMAT_R32_FLOAT);
    if (!out.to[1]) return;
    out.reads[2] = {depth, seen};
    out.reads[3] = {vectors, moves};
    out.c.scale[0] = given.scale[0];
    out.c.scale[1] = given.scale[1];
    out.c.have |= 4;
    if (kept && last) {
        const D3D12_RESOURCE_DESC l = last->GetDesc();
        if (l.Width == d.Width && l.Height == d.Height) {
            out.before = last;
            out.reads[4] = {last.Get(), DXGI_FORMAT_R32_FLOAT};
            out.c.have |= 8;
        }
    }
    std::lock_guard held(p.lock);
    p.kept = true;
}

// The mask, of the colour's size, as a pass: the title's two as one, and what
// came into view. False with nothing it could be made of.
bool masking(ID3D12Device* device, Passes& p, ID3D12Resource* colour, const Given& given, Pass& out) {
    const D3D12_RESOURCE_DESC size = colour->GetDesc();
    out.c.size[0] = uint32_t(size.Width);
    out.c.size[1] = size.Height;
    uint32_t* last[2] = {out.c.first_last, out.c.second_last};
    for (uint32_t i = 0; i < 2; i++) {
        auto* texture = static_cast<ID3D12Resource*>(given.masks[i]);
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
    if (given.rays) {
        // (It finds what comes into view by itself.)
        const DXGI_FORMAT format = read_format(size.Format);
        if (!plain(size) || format == DXGI_FORMAT_UNKNOWN || !p.pipelines[3]) return false;
        out.reads[2] = {colour, format};
        out.pipeline = 3;
    } else {
        uncovering(device, p, given, out);
        if (out.c.have == 0) return false;
        out.pipeline = 1;
    }
    out.to[0] = ours(device, p, MASK, size.Width, size.Height, DXGI_FORMAT_R8_UNORM);
    return out.to[0] != nullptr;
}

}  // namespace

bool mask_on() {
    static const bool on = switched("VICIOUS_DLSS_MASK",
                                    "the title's masks of surfaces that move by themselves handed to DLSS as one");
    return on;
}

bool stretched(const void* list, void* colour, const uint32_t (&render)[2], void* to, const uint32_t (&size)[2]) {
    auto* const from = static_cast<ID3D12Resource*>(colour);
    auto* const out = static_cast<ID3D12Resource*>(to);
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    Passes* p = device && from && out ? passes(device) : nullptr;
    vicious_gpu_host_list parts{};
    vicious_gpu_hostlist_parts(list, &parts);
    auto* l = static_cast<ID3D12GraphicsCommandList*>(parts.list);
    if (!p || !l) return false;
    const D3D12_RESOURCE_DESC f = from->GetDesc(), t = out->GetDesc();
    const DXGI_FORMAT reads = read_format(f.Format), writes = read_format(t.Format);
    if (!plain(f) || !plain(t) || reads == DXGI_FORMAT_UNKNOWN || writes == DXGI_FORMAT_UNKNOWN ||
        (t.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0 || render[0] == 0 || render[1] == 0)
        return false;
    Constants c{};
    c.size[0] = uint32_t(std::min<uint64_t>(size[0], t.Width));
    c.size[1] = std::min(size[1], t.Height);
    c.first_last[0] = uint32_t(std::min<uint64_t>(render[0], f.Width)) - 1;
    c.first_last[1] = std::min(render[1], f.Height) - 1;
    const uint32_t slot = p->next.fetch_add(1, std::memory_order_relaxed) % PASSES * VIEWS_A_PASS;
    const auto cpu = [&](uint32_t at) { return D3D12_CPU_DESCRIPTOR_HANDLE{p->cpu + size_t(slot + at) * p->step}; };
    constexpr std::string_view BY = "as a view of the picture stretched without DLSS";
    for (uint32_t i = 0; i < READS; i++) {
        D3D12_SHADER_RESOURCE_VIEW_DESC read{};
        read.Format = i == 0 ? reads : DXGI_FORMAT_R8_UNORM;
        read.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        read.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        read.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(i == 0 ? from : nullptr, &read, cpu(i));
    }
    for (uint32_t i = 0; i < WRITES; i++) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC write{};
        write.Format = i == 0 ? writes : DXGI_FORMAT_R32_FLOAT;
        write.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(i == 0 ? out : nullptr, nullptr, &write, cpu(READS + i));
    }
    vicious_gpu_shows_wrote(cpu(0).ptr, from, reinterpret_cast<const uint8_t*>(BY.data()), BY.size());
    vicious_gpu_shows_wrote(cpu(READS).ptr, out, reinterpret_cast<const uint8_t*>(BY.data()), BY.size());
    ID3D12DescriptorHeap* heaps[] = {p->views.Get()};
    l->SetDescriptorHeaps(1, heaps);
    l->SetComputeRootSignature(p->root.Get());
    l->SetPipelineState(p->pipelines[2].Get());
    l->SetComputeRoot32BitConstants(0, CONSTANTS, &c, 0);
    l->SetComputeRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{p->gpu + uint64_t(slot) * p->step});
    l->Dispatch((c.size[0] + BLOCK - 1) / BLOCK, (c.size[1] + BLOCK - 1) / BLOCK, 1);
    return true;
}

Pictures ready(const void* list, const Given& given) {
    const Pictures as_given{given.colour, given.vectors, nullptr};
    if (!given.colour || GIVEN_UP.load(std::memory_order_acquire)) return as_given;
    if (!mask_on() && !clean_on()) return as_given;
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    Passes* p = device ? passes(device) : nullptr;
    if (!p) return as_given;
    Pass todo[3];
    uint32_t n = 0;
    Pictures out = as_given;
    auto* const colour = static_cast<ID3D12Resource*>(given.colour);
    if (clean_on()) {
        if (cleaning(device, *p, colour, COLOUR, todo[n])) out.colour = todo[n++].to[0].Get();
        if (cleaning(device, *p, static_cast<ID3D12Resource*>(given.vectors), VECTORS, todo[n]))
            out.vectors = todo[n++].to[0].Get();
    }
    if (mask_on() && masking(device, *p, colour, given, todo[n])) out.mask = todo[n++].to[0].Get();
    if (n == 0 || !run(list, device, *p, todo, n)) return as_given;
    return out;
}

}  // namespace vicious::gpu::present::dlssinputs
