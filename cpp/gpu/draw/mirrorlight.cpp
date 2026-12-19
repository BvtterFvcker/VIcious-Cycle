// Hydrogen phase 8.7i: the indirect light of the mirror's reflection.
//
// The mirror's reflection is a second view of the room, drawn through passes
// of its own: its G-buffer (PS_MirrorReflection...Deferred..., render target
// 0 the albedo) and its lighting (PS_MIRROR_PBR_MATERIAL_*, into the
// reflection's light target). Those lighting passes add lamps and sun only:
// the light the room's surfaces get from each other (what the title's screen
// probes and rays give the room itself) never reaches the reflection, which
// comes out far darker than the room, its people near black.
//
// The room's light is kept from the frame: right after the title's program
// that keeps the light visible surfaces send out (CS_CacheScreenSpaceRadiance,
// its image in R11G11B10_FLOAT) a pass averages that image in 64x36 cells and
// a second one folds their mean into a slow mean (a twenty-fifth of the way a
// frame, so a turn into a dark corner is not black at once).
//
// Once a frame, right after the first of the reflection's lighting draws, a
// pass over the light target adds the reflection's albedo times that mean
// times a level: what the room's own surfaces get, as one value. Where
// nothing was drawn into the reflection the albedo is clear and nothing is
// added. No program of the title is changed.
//
// VICIOUS_MIRROR_LIGHT (on; =0 off); VICIOUS_MIRROR_LIGHT_LEVEL=<share>
// scales what is added (default 1).
#include "gpu/draw/draw.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>

#include "gpu/descriptor/host.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"

#pragma comment(lib, "d3dcompiler.lib")

namespace vicious::gpu::draw {

namespace {

using resource::Com;

const Object* title_object(size_t p) { return reinterpret_cast<const Object*>(p); }

bool light_on() {
    static const bool on = [] {
        const bool yes = env("VICIOUS_MIRROR_LIGHT") != "0";
        logf(Level::Info, TARGET,
             "mirror: the room's light is added to the mirror's reflection after its first lighting draw a frame "
             "(VICIOUS_MIRROR_LIGHT) on={}",
             yes);
        return yes;
    }();
    return on;
}

float light_level() {
    static const float level = [] {
        const std::string v = env("VICIOUS_MIRROR_LIGHT_LEVEL");
        float out = 1.0f;
        try {
            if (!v.empty()) out = std::stof(v);
        } catch (...) {
            out = 1.0f;
        }
        if (!(out >= 0.0f && out < 1000.0f)) out = 1.0f;
        return out;
    }();
    return level;
}

// The cells: 64x36 means of the light surfaces send out, then (at CELLS) the
// slow mean.
constexpr uint32_t CELLS_X = 64, CELLS_Y = 36, CELLS = CELLS_X * CELLS_Y;
// The share of the way to the frame's mean the slow mean goes each frame.
constexpr float FOLLOW = 0.04f;

constexpr const char* KEEP_SOURCE = R"hlsl(
#define RS "RootConstants(num32BitConstants=4, b0), DescriptorTable(UAV(u0)), UAV(u1)"
cbuffer C : register(b0) { float follow; float pad0; float pad1; float pad2; };
RWTexture2D<float4> radiance : register(u0);
RWStructuredBuffer<float4> cells : register(u1);
static const float3 LUMA = float3(0.2126, 0.7152, 0.0722);
static const uint CX = 64, CY = 36, CELLS = 64 * 36;
[RootSignature(RS)]
[numthreads(8, 4, 1)]
void keep(uint3 at : SV_DispatchThreadID) {
    if (at.x >= CX || at.y >= CY) return;
    uint w, h;
    radiance.GetDimensions(w, h);
    float3 sum = 0;
    for (uint y = 0; y < 5; y++) for (uint x = 0; x < 5; x++) {
        uint2 p = uint2((float2(at.xy) + (float2(x, y) + 0.5) / 5.0) * float2(w, h) / float2(CX, CY));
        float3 c = max(radiance[min(p, uint2(w - 1, h - 1))].rgb, 0.0);
        c = any(isnan(c)) || any(isinf(c)) ? 0.0 : c;
        // Lamps and glints count, but not for everything.
        sum += c / max(1.0, dot(c, LUMA) / 20.0);
    }
    cells[at.y * CX + at.x] = float4(sum / 25.0, 1.0);
}
[RootSignature(RS)]
[numthreads(1, 1, 1)]
void mean() {
    float3 sum = 0;
    for (uint i = 0; i < CELLS; i++) sum += cells[i].rgb;
    float4 was = cells[CELLS];
    float3 now = sum / CELLS;
    bool kept = was.a > 0.0 && all(was.rgb == was.rgb);
    cells[CELLS] = float4(kept ? lerp(was.rgb, now, follow) : now, 1.0);
}
)hlsl";

constexpr const char* LIGHT_SOURCE = R"hlsl(
#define RS "RootConstants(num32BitConstants=4, b0), DescriptorTable(SRV(t0)), UAV(u1)"
cbuffer C : register(b0) { float level; float sx; float sy; float pad; };
Texture2D<float4> albedo : register(t0);
RWStructuredBuffer<float4> cells : register(u1);
[RootSignature(RS)]
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
[RootSignature(RS)]
float4 ps(float4 pos : SV_Position) : SV_Target0 {
    float3 a = albedo.Load(int3(int2(pos.xy * float2(sx, sy)), 0)).rgb;
    float3 light = max(cells[64 * 36].rgb, 0.0);
    return float4(a * light * level, 0.0);
}
)hlsl";

std::vector<uint8_t> compile(const char* source, const char* entry, const char* target) {
    Com<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompile(source, std::strlen(source), "vicious-mirror", nullptr, nullptr, entry, target, 0, 0,
                                  code.put(), errors.put());
    if (FAILED(hr) || !code) {
        std::string text;
        if (errors) text.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
        logf(Level::Warn, TARGET, "mirror: a shader of the mirror's light did not compile entry={} error={}", entry,
             text);
        return {};
    }
    const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
    return std::vector<uint8_t>(bytes, bytes + code->GetBufferSize());
}

// What the passes are made of, made once (none: the host refused; nothing is
// added then).
struct Gear {
    Com<ID3D12RootSignature> keep_root;
    Com<ID3D12PipelineState> keep;
    Com<ID3D12PipelineState> mean;
    Com<ID3D12RootSignature> light_root;
    std::vector<uint8_t> vs, ps;
    // The cells, in the card's memory.
    Com<ID3D12Resource> cells;
    std::mutex lock;
    // The light pass's pipelines by the light draw's target formats (8
    // colours, then depth).
    std::map<std::array<uint32_t, 9>, Com<ID3D12PipelineState>> lights;
    // Per host view heap: our slot in it, and what it shows (resource, format).
    struct Slot {
        uint32_t index = 0;
        ID3D12Resource* shown = nullptr;
        uint32_t format = 0;
    };
    std::unordered_map<const descriptor::HostHeap*, Slot> albedo_slots, radiance_slots;
};

Gear* gear() {
    static Gear* made = []() -> Gear* {
        ID3D12Device* device = resource::host_device();
        if (!device) return nullptr;
        auto g = std::make_unique<Gear>();
        const auto keep = compile(KEEP_SOURCE, "keep", "cs_5_1");
        const auto mean = compile(KEEP_SOURCE, "mean", "cs_5_1");
        g->vs = compile(LIGHT_SOURCE, "vs", "vs_5_1");
        g->ps = compile(LIGHT_SOURCE, "ps", "ps_5_1");
        if (keep.empty() || mean.empty() || g->vs.empty() || g->ps.empty()) return nullptr;
        HRESULT hr = device->CreateRootSignature(0, keep.data(), keep.size(), IID_PPV_ARGS(g->keep_root.put()));
        if (SUCCEEDED(hr))
            hr = device->CreateRootSignature(0, g->ps.data(), g->ps.size(), IID_PPV_ARGS(g->light_root.put()));
        for (const auto* code : {&keep, &mean}) {
            if (FAILED(hr)) break;
            D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
            d.pRootSignature = g->keep_root.get();
            d.CS = {code->data(), code->size()};
            hr = device->CreateComputePipelineState(&d, IID_PPV_ARGS((code == &keep ? g->keep : g->mean).put()));
        }
        if (SUCCEEDED(hr)) {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC d{};
            d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            d.Width = uint64_t(CELLS + 1) * 16;
            d.Height = 1;
            d.DepthOrArraySize = 1;
            d.MipLevels = 1;
            d.SampleDesc.Count = 1;
            d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_CREATE_NOT_ZEROED, &d,
                                                 D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(g->cells.put()));
        }
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET, "mirror: no light for the mirror's reflection, the host refused its passes error={}",
                 resource::resource_error_text(hr));
            return nullptr;
        }
        resource::name_host(g->cells.get(), [] { return std::string("the room's light for the mirror"); });
        return g.release();
    }();
    return made;
}

// Our slot in `heap` of `slots`, made to show `resource` in `format` by
// `write` when it showed another (a slot of ours the card reads only in the
// passes here, written again only when what it shows changes).
template <typename W>
std::optional<uint32_t> slot_for(std::unordered_map<const descriptor::HostHeap*, Gear::Slot>& slots,
                                 descriptor::HostHeap* heap, ID3D12Resource* resource, uint32_t format, W&& write) {
    auto it = slots.find(heap);
    if (it == slots.end()) {
        const auto index = heap->take_dynamic(1);
        if (!index) return std::nullopt;
        it = slots.emplace(heap, Gear::Slot{*index, nullptr, 0}).first;
    }
    if (it->second.shown != resource || it->second.format != format) {
        write(heap->cpu_at(it->second.index));
        it->second.shown = resource;
        it->second.format = format;
    }
    return it->second.index;
}

// The reflection's albedo, from the last G-buffer draw of the reflection:
// the title's resource and its view's format.
std::atomic<size_t> ALBEDO{0};
std::atomic<uint32_t> ALBEDO_FORMAT{0};
// The frame the light was added in last; whether the room's light was kept.
std::atomic<uint64_t> DONE{UINT64_MAX};
std::atomic<bool> KEPT{false};
std::atomic<uint64_t> ADDED{0};
std::atomic<uint64_t> KEEPS{0};

void uav_barrier(ID3D12GraphicsCommandList* l, ID3D12Resource* r) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b.UAV.pResource = r;
    l->ResourceBarrier(1, &b);
}

// The format a render target view `v` of title resource `resource` draws in.
uint32_t target_format(const descriptor::RtvRecord& v, size_t resource) {
    if (auto d = v.target_desc(); d && d->Format != DXGI_FORMAT_UNKNOWN) return uint32_t(d->Format);
    if (resource) {
        if (ID3D12Resource* const* host = resource::resource_host_resource(title_object(resource)); host && *host)
            return uint32_t((*host)->GetDesc().Format);
    }
    return 0;
}

}  // namespace

// After a draw of the reflection's G-buffer (the albedo noted) or of its
// lighting (the room's light added, the first time a frame).
void State::mirror_after_draw(const HostList& list) {
    if (!light_on()) return;
    if (mirror_role == pipeline::MIRROR_GBUFFER) {
        if (!targets.empty() && targets[0] != 0 && !target_views.empty()) {
            const uint32_t format = target_format(target_views[0], targets[0]);
            if (format != 0) {
                ALBEDO.store(targets[0], std::memory_order_relaxed);
                ALBEDO_FORMAT.store(format, std::memory_order_relaxed);
            }
        }
        return;
    }
    const uint64_t frame = mirror::frame_current();
    if (DONE.load(std::memory_order_relaxed) == frame || !KEPT.load(std::memory_order_relaxed)) return;
    const size_t albedo_object = ALBEDO.load(std::memory_order_relaxed);
    const uint32_t albedo_format = ALBEDO_FORMAT.load(std::memory_order_relaxed);
    Gear* g = gear();
    if (!g || albedo_object == 0 || viewports.empty() || heaps[0] == 0) return;
    ID3D12Resource* const* albedo_host = resource::resource_host_resource(title_object(albedo_object));
    if (!albedo_host || !*albedo_host) return;
    ID3D12Resource* albedo = *albedo_host;
    descriptor::HostHeap* heap = descriptor::descriptor_heap(title_object(heaps[0])).host();
    if (!heap) return;
    ID3D12Device* device = resource::host_device();
    if (!device) return;
    // The light draw's targets' formats.
    std::array<uint32_t, 9> formats{};
    const size_t n = std::min<size_t>(target_views.size(), 8);
    for (size_t i = 0; i < n; ++i) formats[i] = target_format(target_views[i], i < targets.size() ? targets[i] : 0);
    if (depth_view) {
        if (auto d = depth_view->depth_desc()) formats[8] = uint32_t(d->Format);
    }
    if (n == 0 || formats[0] == 0) return;
    Com<ID3D12PipelineState> pso;
    std::optional<uint32_t> slot;
    {
        std::lock_guard hold(g->lock);
        if (DONE.load(std::memory_order_relaxed) == frame) return;
        auto it = g->lights.find(formats);
        if (it == g->lights.end()) {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
            d.pRootSignature = g->light_root.get();
            d.VS = {g->vs.data(), g->vs.size()};
            d.PS = {g->ps.data(), g->ps.size()};
            d.BlendState.IndependentBlendEnable = TRUE;
            for (size_t i = 0; i < 8; ++i) {
                auto& rt = d.BlendState.RenderTarget[i];
                // Target 0 gets the light added; the others stay as they are.
                rt.BlendEnable = i == 0;
                rt.SrcBlend = D3D12_BLEND_ONE;
                rt.DestBlend = D3D12_BLEND_ONE;
                rt.BlendOp = D3D12_BLEND_OP_ADD;
                rt.SrcBlendAlpha = D3D12_BLEND_ZERO;
                rt.DestBlendAlpha = D3D12_BLEND_ONE;
                rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
                rt.LogicOp = D3D12_LOGIC_OP_NOOP;
                rt.RenderTargetWriteMask = i == 0 ? uint8_t(D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN |
                                                            D3D12_COLOR_WRITE_ENABLE_BLUE)
                                                  : 0;
            }
            d.SampleMask = UINT_MAX;
            d.DepthStencilState.DepthEnable = FALSE;
            d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
            d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            d.DepthStencilState.StencilEnable = FALSE;
            d.DepthStencilState.FrontFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
                                             D3D12_COMPARISON_FUNC_ALWAYS};
            d.DepthStencilState.BackFace = d.DepthStencilState.FrontFace;
            d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            d.RasterizerState.DepthClipEnable = TRUE;
            d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            d.NumRenderTargets = UINT(n);
            for (size_t i = 0; i < n; ++i) d.RTVFormats[i] = DXGI_FORMAT(formats[i]);
            d.DSVFormat = DXGI_FORMAT(formats[8]);
            d.SampleDesc.Count = 1;
            Com<ID3D12PipelineState> made;
            const HRESULT hr = device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(made.put()));
            if (FAILED(hr)) {
                VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                       "mirror: the light pass's pipeline was refused for the light draw's targets "
                                       "format0={} error={}",
                                       formats[0], resource::resource_error_text(hr)));
                DONE.store(frame, std::memory_order_relaxed);
                return;
            }
            it = g->lights.emplace(formats, std::move(made)).first;
        }
        pso = it->second;
        slot = slot_for(g->albedo_slots, heap, albedo, albedo_format, [&](D3D12_CPU_DESCRIPTOR_HANDLE at) {
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};
            v.Format = DXGI_FORMAT(albedo_format);
            v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            v.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(albedo, &v, at);
        });
        if (!slot) return;
        DONE.store(frame, std::memory_order_relaxed);
    }
    const D3D12_RESOURCE_DESC size = albedo->GetDesc();
    const D3D12_VIEWPORT& v = viewports[0];
    const float w = std::max(v.Width, 1.0f), h = std::max(v.Height, 1.0f);
    const float words[4] = {light_level(), float(size.Width) / w, float(size.Height) / h, 0.0f};
    list.keep(albedo);
    ID3D12GraphicsCommandList* l = list.list;
    // The albedo was drawn earlier in the frame and the lighting draw just
    // made reads it (a state a pixel shader reads); the cells were written by
    // the passes after the radiance.
    uav_barrier(l, g->cells.get());
    l->SetGraphicsRootSignature(g->light_root.get());
    l->SetPipelineState(pso.get());
    l->SetGraphicsRoot32BitConstants(0, 4, words, 0);
    l->SetGraphicsRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{heap->gpu_handle(*slot)});
    l->SetGraphicsRootUnorderedAccessView(2, g->cells->GetGPUVirtualAddress());
    l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    l->DrawInstanced(3, 1, 0, 0);
    // The title's own state again at its next draw: pipeline, root signature
    // and every argument, topology.
    host_pipeline = 0;
    host_roots[0] = 0;
    sent_known &= uint8_t(~SENT_TOPOLOGY);
    if (topology_set) set_topology(list, topology);
    if (ADDED.fetch_add(1, std::memory_order_relaxed) == 0) {
        const uint64_t aw = size.Width;
        const uint32_t ah = size.Height;
        logf(Level::Info, TARGET,
             "mirror: the room's light added to the mirror's reflection (VICIOUS_MIRROR_LIGHT) level={} view={}x{} "
             "albedo={}x{} format={}",
             light_level(), w, h, aw, ah, albedo_format);
    }
}

// After the title's program that keeps the light visible surfaces send out:
// that light kept in the cells and folded into the slow mean.
void State::radiance_after_dispatch(const HostList& list, const HostPipeline& p) {
    if (!light_on()) return;
    // Its image: the unordered view at dword 16 of the table of root
    // parameter 1.
    constexpr uint8_t SLOT = 1;
    constexpr uint32_t DWORD_AT = 16;
    bool uses = false;
    for (const auto& st : p.stages)
        for (const auto& u : st.translated().used)
            if (u.kind == 3 && u.root == 2 && u.slot == SLOT && u.table_offset_dwords == DWORD_AT) uses = true;
    if (!uses) {
        VICIOUS_DRAW_ONCE(logf(Level::Info, TARGET, "mirror: the radiance program names its image elsewhere; no room's "
                                                    "light for the mirror"));
        return;
    }
    const auto& rs = roots_ref(true);
    if (SLOT >= rs.size() || rs[SLOT].kind != Root::Kind::Table || heaps[0] == 0) return;
    const auto view = descriptor::descriptor_view(rs[SLOT].a + uint64_t(DWORD_AT) * 4);
    if (!view || view->kind != descriptor::ViewKind::Unordered) return;
    ID3D12Resource* const* host = resource::resource_host_resource(title_object(size_t(view->a)));
    if (!host || !*host) return;
    ID3D12Resource* image = *host;
    const D3D12_RESOURCE_DESC desc = image->GetDesc();
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.Format != DXGI_FORMAT_R11G11B10_FLOAT) {
        const uint32_t f = uint32_t(desc.Format);
        VICIOUS_DRAW_ONCE(
            logf(Level::Info, TARGET, "mirror: the radiance image is of another format, not kept format={}", f));
        return;
    }
    Gear* g = gear();
    descriptor::HostHeap* heap = descriptor::descriptor_heap(title_object(heaps[0])).host();
    ID3D12Device* device = resource::host_device();
    if (!g || !heap || !device) return;
    std::optional<uint32_t> slot;
    {
        std::lock_guard hold(g->lock);
        slot = slot_for(g->radiance_slots, heap, image, uint32_t(desc.Format), [&](D3D12_CPU_DESCRIPTOR_HANDLE at) {
            D3D12_UNORDERED_ACCESS_VIEW_DESC v{};
            v.Format = DXGI_FORMAT_R11G11B10_FLOAT;
            v.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
            device->CreateUnorderedAccessView(image, nullptr, &v, at);
        });
    }
    if (!slot) return;
    list.keep(image);
    ID3D12GraphicsCommandList* l = list.list;
    const float words[4] = {FOLLOW, 0.0f, 0.0f, 0.0f};
    // The title's program has just written the image as an unordered view:
    // it is in that state.
    uav_barrier(l, image);
    l->SetComputeRootSignature(g->keep_root.get());
    l->SetComputeRoot32BitConstants(0, 4, words, 0);
    l->SetComputeRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{heap->gpu_handle(*slot)});
    l->SetComputeRootUnorderedAccessView(2, g->cells->GetGPUVirtualAddress());
    l->SetPipelineState(g->keep.get());
    l->Dispatch(CELLS_X / 8, CELLS_Y / 4, 1);
    uav_barrier(l, g->cells.get());
    l->SetPipelineState(g->mean.get());
    l->Dispatch(1, 1, 1);
    uav_barrier(l, g->cells.get());
    // The title's own compute state again at its next dispatch.
    host_pipeline = 0;
    host_roots[1] = 0;
    KEPT.store(true, std::memory_order_relaxed);
    if (KEEPS.fetch_add(1, std::memory_order_relaxed) == 0) {
        const uint64_t iw = desc.Width;
        const uint32_t ih = desc.Height;
        logf(Level::Info, TARGET, "mirror: the room's light kept from the radiance image for the mirror image={}x{}",
             iw, ih);
    }
}

}  // namespace vicious::gpu::draw
