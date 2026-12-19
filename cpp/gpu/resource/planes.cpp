// The display planes of a present, drawn into the window's back buffer.
//
// The title hands the display one or two planes with each present
// (`frame_end`): its back buffer, and, where its video settings ask for a
// user interface of its own size (its Series S preset does), a second
// back buffer that its HUD phase draws the whole interface into: start
// screen, menus, map, HUD (`pass_rphase_hud_postfx_q`; with one plane it
// draws the interface into a target of its own and lays that over its
// back buffer itself). Each plane covers the whole screen (the placement
// it passes is the constant 0, 0, 1, 1) whatever its size, and the
// console's display lays them over each other.
//
// Here the window's back buffer is the screen: every plane is drawn over
// all of it, stretched if it is of another size, in the order the title
// gives them, the first as it is and each later one blended over what is
// there by its alpha. The blend takes the plane's colours as already
// weighted by its alpha (one, one minus alpha): that is what blending
// interface elements into a cleared target leaves in it.
//
// Not read in the title: the blend its own one-plane path uses for the
// same picture. Under an HDR output mode `frame_end` gives the interface
// first: the present puts the picture first (hostshow.cpp), and an 8-bit
// plane drawn over an HDR10 picture is turned from SDR into PQ (`pq_of`).
#include "bridge/gpupresent.h"
#include "gpu/resource/resource.h"

#include <cfloat>
#include <string>

namespace vicious::gpu::resource {

namespace {

constexpr std::string_view PLANES_TARGET = "vicious_gpu::planes";

// Whether the swap chain presents HDR10 (hdr.cpp sets it as it tells the
// swap chain).
std::atomic<bool> HDR10{false};

constexpr std::string_view SOURCE = R"hlsl(
Texture2D<float4> plane : register(t0);
SamplerState stretch : register(s0);
struct Corner {
    float4 at : SV_Position;
    float2 uv : TEXCOORD0;
};
Corner corner(uint i : SV_VertexID) {
    Corner c;
    c.uv = float2(float(i & 1), float(i >> 1)) * 2.0;
    c.at = float4(c.uv.x * 2.0 - 1.0, 1.0 - c.uv.y * 2.0, 0.0, 1.0);
    return c;
}
float4 texel(Corner c) : SV_Target {
    return plane.Sample(stretch, c.uv);
}
// A plane larger than the target: each target pixel is the average of the
// plane's texels under its footprint, each weighted by how much of it is
// covered (an area filter). The footprint in texels is the uv's step from
// one target pixel to the next times the plane's size (uv runs 0..1 over
// the target).
float4 area(Corner c) : SV_Target {
    uint w, h;
    plane.GetDimensions(w, h);
    float2 size = float2(w, h);
    float2 step = float2(abs(ddx(c.uv.x)), abs(ddy(c.uv.y))) * size;
    float2 lo = c.uv * size - 0.5 * step;
    float2 hi = lo + step;
    int2 first = int2(floor(lo));
    int2 last = min(int2(ceil(hi)) - 1, first + 7);
    int2 most = int2(w, h) - 1;
    float4 sum = 0.0;
    float total = 0.0;
    [loop] for (int y = first.y; y <= last.y; ++y) {
        float wy = max(min(hi.y, y + 1.0) - max(lo.y, float(y)), 0.0);
        [loop] for (int x = first.x; x <= last.x; ++x) {
            float wx = max(min(hi.x, x + 1.0) - max(lo.x, float(x)), 0.0);
            float k = wx * wy;
            sum += k * plane.Load(int3(clamp(int2(x, y), int2(0, 0), most), 0));
            total += k;
        }
    }
    return sum / max(total, 1e-6);
}
// An SDR colour of an 8-bit plane (weighted by its alpha, gamma-encoded) for
// an HDR10 target: PQ over BT.2020 with its white at WHITE nits (the hdr_menu
// setting, hdr.cpp), weighted by its alpha again.
float4 pq_of(float4 c) {
    float3 straight = c.a > 0.0 ? saturate(c.rgb / c.a) : 0.0;
    float3 lin = pow(straight, 2.2);
    float3 wide = float3(dot(float3(0.6274039, 0.3292830, 0.0433131), lin),
                         dot(float3(0.0690973, 0.9195404, 0.0113623), lin),
                         dot(float3(0.0163914, 0.0880133, 0.8955953), lin));
    float3 y = pow(saturate(wide * (WHITE / 10000.0)), 0.1593017578125);
    float3 p = pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), 78.84375);
    return float4(p * c.a, c.a);
}
float4 texel_pq(Corner c) : SV_Target {
    return pq_of(texel(c));
}
float4 area_pq(Corner c) : SV_Target {
    return pq_of(area(c));
}
)hlsl";

/// Views of planes, in a heap of ours used as a ring: a view lasts until
/// its list has run, and a present records one for each plane it draws.
constexpr uint32_t PLANE_VIEWS = 64;

/// What [`planes_record`] says a view it wrote is, to the descriptor
/// watch (`shows`).
constexpr std::string_view PLANE_VIEW_BY = "as a pass's view of a plane";

/// One of the planes' pipelines: by target format, blending, area filter
/// (else the stretch) and SDR turned into PQ; null: the host refused.
struct PlanePipeline {
    DXGI_FORMAT format;
    bool blend;
    bool area;
    bool pq;
    ID3D12PipelineState* pipeline;
};

/// What the planes are drawn with: the heap of their views, the root
/// signature, and a pipeline for each back buffer format, blending or not.
/// Made once and kept for the program.
struct PlanePass {
    ID3D12DescriptorHeap* views = nullptr;
    size_t cpu = 0;
    uint64_t gpu = 0;
    uint32_t step = 0;
    std::atomic<uint32_t> next{0};
    ID3D12RootSignature* root = nullptr;
    std::mutex lock;
    std::vector<PlanePipeline> made;

    ID3D12PipelineState* pipeline(ID3D12Device* device, DXGI_FORMAT format, bool blend, bool area, bool pq);
    bool make(ID3D12Device* device, DXGI_FORMAT format, bool blend, bool area, bool pq, ID3D12PipelineState** out,
              HRESULT& error) const;
};

/// White on an HDR10 target, in nits.
std::atomic<double> WHITE_NITS{203.0};

/// One of our shaders of `SOURCE` compiled (`host::compile`, which
/// says a refusal): its code, or the error's code.
bool compile_plane_shader(const char* entry, const char* target, std::vector<uint8_t>& code, HRESULT& error) {
    int32_t e = 0;
    auto sink = [](void* ctx, const uint8_t* bytes, size_t len) {
        static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len);
    };
    const std::string source =
        "#define WHITE " + std::to_string(WHITE_NITS.load(std::memory_order_relaxed)) + "\n" + std::string(SOURCE);
    if (vicious_gpu_planes_compile(source.data(), source.size(), entry, target, sink, &code,
                                        &e) != 0)
        return true;
    error = e;
    return false;
}

/// The host's d3d12.dll export `name`, as `cpp\gpu\root.cpp` finds it.
FARPROC plane_host_export(const char* name) {
    HMODULE module = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module ? GetProcAddress(module, name) : nullptr;
}

/// Makes the pass on `device`, or the error's code.
HRESULT make_plane_pass(ID3D12Device* device, PlanePass*& out) {
    const D3D12_DESCRIPTOR_HEAP_TYPE kind = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    range.BaseShaderRegister = 0;
    range.RegisterSpace = 0;
    range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER param{};
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    param.DescriptorTable.NumDescriptorRanges = 1;
    param.DescriptorTable.pDescriptorRanges = &range;
    param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    sampler.MaxLOD = FLT_MAX;
    sampler.ShaderRegister = 0;
    sampler.RegisterSpace = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = 1;
    desc.pParameters = &param;
    desc.NumStaticSamplers = 1;
    desc.pStaticSamplers = &sampler;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    using Serialize = HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**,
                                       ID3DBlob**);
    static const FARPROC serialize = plane_host_export("D3D12SerializeRootSignature");
    if (!serialize) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    ID3DBlob* blob = nullptr;
    HRESULT hr = reinterpret_cast<Serialize>(serialize)(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
    if (FAILED(hr)) return hr;
    if (!blob) return S_OK;  // the error with no code (a blob that never came)
    ID3D12RootSignature* root = nullptr;
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root));
    blob->Release();
    if (FAILED(hr)) return hr;
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = kind;
    heap.NumDescriptors = PLANE_VIEWS;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    heap.NodeMask = 0;
    ID3D12DescriptorHeap* views = nullptr;
    hr = device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&views));
    if (FAILED(hr)) {
        root->Release();
        return hr;
    }
    auto* made = new PlanePass;
    made->cpu = views->GetCPUDescriptorHandleForHeapStart().ptr;
    made->gpu = views->GetGPUDescriptorHandleForHeapStart().ptr;
    made->step = device->GetDescriptorHandleIncrementSize(kind);
    made->views = views;
    made->root = root;
    out = made;
    return S_OK;
}

/// The pass, made at the first draw (said once if it cannot be).
PlanePass* plane_pass(ID3D12Device* device) {
    static PlanePass* const made = [device]() -> PlanePass* {
        PlanePass* p = nullptr;
        HRESULT hr = make_plane_pass(device, p);
        if (p) return p;
        logf(Level::Warn, PLANES_TARGET,
             "present planes: nothing to draw them with, only the first is shown, if it has the window's size "
             "error={}",
             planes_error_text(hr));
        return nullptr;
    }();
    return made;
}

/// The pipeline that draws into a target of `format`, blending over it
/// (`blend`) or not, with the area filter (`area`, for a plane larger
/// than the target) or the stretch.
ID3D12PipelineState* PlanePass::pipeline(ID3D12Device* device, DXGI_FORMAT format, bool blend, bool area, bool pq) {
    std::lock_guard g(lock);
    for (const PlanePipeline& m : made)
        if (m.format == format && m.blend == blend && m.area == area && m.pq == pq) return m.pipeline;
    ID3D12PipelineState* state = nullptr;
    HRESULT error = S_OK;
    if (!make(device, format, blend, area, pq, &state, error)) {
        state = nullptr;
        logf(Level::Warn, PLANES_TARGET,
             "present planes: no pipeline to draw one, it is not shown error={} format={} blend={} area={}",
             planes_error_text(error), int32_t(format), blend, area);
    }
    made.push_back(PlanePipeline{format, blend, area, pq, state});
    return state;
}

bool PlanePass::make(ID3D12Device* device, DXGI_FORMAT format, bool blend, bool area, bool pq,
                     ID3D12PipelineState** out, HRESULT& error) const {
    std::vector<uint8_t> vs, ps;
    if (!compile_plane_shader("corner", "vs_5_1", vs, error)) return false;
    const char* entry = area ? (pq ? "area_pq" : "area") : (pq ? "texel_pq" : "texel");
    if (!compile_plane_shader(entry, "ps_5_1", ps, error)) return false;
    D3D12_BLEND_DESC blending{};
    D3D12_RENDER_TARGET_BLEND_DESC& t = blending.RenderTarget[0];
    t.BlendEnable = blend ? TRUE : FALSE;
    t.SrcBlend = D3D12_BLEND_ONE;
    t.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    t.BlendOp = D3D12_BLEND_OP_ADD;
    t.SrcBlendAlpha = D3D12_BLEND_ONE;
    t.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    t.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    t.LogicOp = D3D12_LOGIC_OP_NOOP;
    t.RenderTargetWriteMask = UINT8(D3D12_COLOR_WRITE_ENABLE_ALL);
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root;
    desc.VS = D3D12_SHADER_BYTECODE{vs.data(), vs.size()};
    desc.PS = D3D12_SHADER_BYTECODE{ps.data(), ps.size()};
    desc.BlendState = blending;
    desc.SampleMask = UINT_MAX;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    for (DXGI_FORMAT& f : desc.RTVFormats) f = DXGI_FORMAT_UNKNOWN;
    desc.RTVFormats[0] = format;
    desc.SampleDesc = DXGI_SAMPLE_DESC{1, 0};
    error = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(out));
    return SUCCEEDED(error) && *out;
}

}  // namespace

std::string planes_error_text(HRESULT code) {
    // As the host's own error text: the system's message for the code (a
    // code with the NT bit from ntdll's), then the code.
    DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    DWORD id = DWORD(code);
    HMODULE module = nullptr;
    if ((id & 0x10000000u) == 0x10000000u) {
        id ^= 0x10000000u;
        flags |= FORMAT_MESSAGE_FROM_HMODULE;
        module = LoadLibraryExA("ntdll.dll", nullptr, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    }
    wchar_t* buffer = nullptr;
    DWORD size = FormatMessageW(flags, module, id, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::string message;
    if (buffer && size > 0) {
        while (size > 0 && (buffer[size - 1] == 32 || (buffer[size - 1] >= 9 && buffer[size - 1] <= 13))) size--;
        int n = WideCharToMultiByte(CP_UTF8, 0, buffer, int(size), nullptr, 0, nullptr, nullptr);
        if (n > 0) {
            message.resize(size_t(n));
            WideCharToMultiByte(CP_UTF8, 0, buffer, int(size), message.data(), n, nullptr, nullptr);
        }
    }
    if (buffer) LocalFree(buffer);
    std::string hex = std::format("0x{:08X}", uint32_t(code));
    return message.empty() ? hex : std::format("{} ({})", message, hex);
}

bool planes_area(uint64_t plane_width, uint32_t plane_height, uint32_t width, uint32_t height) {
    return plane_width > uint64_t(width) || plane_height > height;
}

bool planes_record(const void* host, ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* back,
                   uint32_t width, uint32_t height, DXGI_FORMAT format, ID3D12Resource* plane, DXGI_FORMAT viewed,
                   bool blend) {
    PlanePass* p = plane_pass(device);
    if (!p) return false;
    // A plane larger than the target either way is scaled down with the
    // area filter; any other with the stretch, as always (with the window's
    // picture the size of the largest plane, as unless `VICIOUS_PRESENT_SIZE`
    // is `output`, no plane is larger).
    D3D12_RESOURCE_DESC of = plane->GetDesc();
    bool area = planes_area(of.Width, of.Height, width, height);
    // An 8-bit plane over an HDR10 picture: its SDR colours in PQ, read as
    // the gamma-encoded values they hold.
    const bool eight = viewed == DXGI_FORMAT_R8G8B8A8_UNORM || viewed == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
                       viewed == DXGI_FORMAT_B8G8R8A8_UNORM || viewed == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    const bool pq = blend && eight && format == DXGI_FORMAT_R10G10B10A2_UNORM && HDR10.load(std::memory_order_relaxed);
    if (pq && viewed == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) viewed = DXGI_FORMAT_R8G8B8A8_UNORM;
    if (pq && viewed == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) viewed = DXGI_FORMAT_B8G8R8A8_UNORM;
    ID3D12PipelineState* pipeline = p->pipeline(device, format, blend, area, pq);
    if (!pipeline) return false;
    uint32_t slot = p->next.fetch_add(1, std::memory_order_relaxed) % PLANE_VIEWS;
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = viewed;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MostDetailedMip = 0;
    view.Texture2D.MipLevels = 1;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{p->cpu + size_t(slot * p->step)};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu{p->gpu + uint64_t(slot * p->step)};
    D3D12_CPU_DESCRIPTOR_HANDLE target{vicious_gpu_planes_target(host, back)};
    device->CreateShaderResourceView(plane, &view, cpu);
    vicious_gpu_shows_wrote(cpu.ptr, plane, reinterpret_cast<const uint8_t*>(PLANE_VIEW_BY.data()), PLANE_VIEW_BY.size());
    ID3D12DescriptorHeap* heaps[1] = {p->views};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootSignature(p->root);
    list->SetPipelineState(pipeline);
    list->SetGraphicsRootDescriptorTable(0, gpu);
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    D3D12_VIEWPORT viewport{0.0f, 0.0f, float(width), float(height), 0.0f, 1.0f};
    list->RSSetViewports(1, &viewport);
    D3D12_RECT scissor{0, 0, LONG(width), LONG(height)};
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
    return true;
}

}  // namespace vicious::gpu::resource

using namespace vicious::gpu::resource;

extern "C" {

void vicious_gpu_planes_white(double nits) { WHITE_NITS.store(nits, std::memory_order_relaxed); }

void vicious_gpu_planes_hdr10(int32_t on) { HDR10.store(on != 0, std::memory_order_relaxed); }

int32_t vicious_gpu_planes_record(const void* host, void* device, void* list, void* back, uint32_t width,
                                  uint32_t height, int32_t format, void* plane, int32_t viewed, int32_t blend) {
    return planes_record(host, static_cast<ID3D12Device*>(device), static_cast<ID3D12GraphicsCommandList*>(list),
                         static_cast<ID3D12Resource*>(back), width, height, DXGI_FORMAT(format),
                         static_cast<ID3D12Resource*>(plane), DXGI_FORMAT(viewed), blend != 0)
               ? 1
               : 0;
}

}  // extern "C"
