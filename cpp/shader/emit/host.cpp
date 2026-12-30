// Host D3D12 checks for emitted shaders (host.h).
#include "shader/emit/host.h"

#include <dxgi1_6.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <optional>

#include "shader/dxbc/dxbc.h"
#include "shader/emit/env.h"
#include "shader/emit/shader.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

namespace vicious::shader::emit::host {

namespace {

// The system's text for an HRESULT, without the line end it closes with.
std::string err(HRESULT hr) {
    char* text = nullptr;
    const DWORD n = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                       FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, DWORD(hr), 0, reinterpret_cast<char*>(&text), 0, nullptr);
    std::string s;
    if (n != 0 && text) {
        s.assign(text, n);
        while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) s.pop_back();
    }
    if (text) LocalFree(text);
    return s;
}

// What the stage declares that a pipeline must match.
bool sig(const std::vector<uint8_t>& dxil, uint32_t fourcc, std::vector<SigElement>& out, std::string& error) {
    try {
        const auto c = dxbc::Container::parse(dxil);
        const dxbc::Part* p = c.part(fourcc);
        out = p ? read_signature(p->data) : std::vector<SigElement>{};
        return true;
    } catch (const ir::Error& e) {
        error = error_text(e);
        return false;
    }
}

DXGI_FORMAT format(const SigElement& e) {
    const size_t i = size_t(std::clamp<uint8_t>(e.cols, 1, 4)) - 1;
    static constexpr DXGI_FORMAT f[] = {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32_FLOAT,
                                        DXGI_FORMAT_R32G32B32A32_FLOAT};
    static constexpr DXGI_FORMAT s[] = {DXGI_FORMAT_R32_SINT, DXGI_FORMAT_R32G32_SINT, DXGI_FORMAT_R32G32B32_SINT,
                                        DXGI_FORMAT_R32G32B32A32_SINT};
    static constexpr DXGI_FORMAT u[] = {DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32G32_UINT, DXGI_FORMAT_R32G32B32_UINT,
                                        DXGI_FORMAT_R32G32B32A32_UINT};
    return e.comp == 9 ? f[i] : e.comp == 4 ? s[i] : u[i];
}

DXGI_FORMAT target_format(const SigElement& e) {
    return e.comp == 9 ? DXGI_FORMAT_R32G32B32A32_FLOAT
           : e.comp == 4 ? DXGI_FORMAT_R32G32B32A32_SINT
                         : DXGI_FORMAT_R32G32B32A32_UINT;
}

D3D12_RASTERIZER_DESC rasterizer() {
    D3D12_RASTERIZER_DESC r{};
    r.FillMode = D3D12_FILL_MODE_SOLID;
    r.CullMode = D3D12_CULL_MODE_NONE;
    r.DepthClipEnable = TRUE;
    return r;
}

// The targets, depth and stencil the pixel shader's outputs need.
void targets_of(const std::vector<SigElement>& outputs, D3D12_RT_FORMAT_ARRAY& targets, DXGI_FORMAT& dsv,
                D3D12_DEPTH_STENCIL_DESC& depth) {
    for (const auto& o : outputs) {
        if (o.kind != 16) continue;
        const size_t n = o.row.value_or(0);
        targets.RTFormats[n] = target_format(o);
        targets.NumRenderTargets = std::max<UINT>(targets.NumRenderTargets, UINT(n + 1));
    }
    if (std::any_of(outputs.begin(), outputs.end(), [](const SigElement& o) { return o.kind >= 17 && o.kind <= 19; })) {
        dsv = DXGI_FORMAT_D32_FLOAT;
        depth.DepthEnable = TRUE;
        depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        depth.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    }
    if (std::any_of(outputs.begin(), outputs.end(), [](const SigElement& o) { return o.kind == 20; })) {
        dsv = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
        depth.StencilEnable = TRUE;
    }
}

HostShader stub(bool pixel, std::vector<SigElement> outputs) {
    Shader s(pixel);
    const size_t b = s.entry;
    for (size_t id = 0; id < outputs.size(); ++id) {
        const SigElement& e = outputs[id];
        for (uint8_t col = 0; col < e.cols; ++col) {
            const bool f = e.comp == 9;
            const V zero = f ? s.m.f32(0) : s.m.i32(0);
            const V a0 = s.m.i32(uint32_t(id));
            const V a1 = s.m.i32(0);
            const V a2 = s.m.i8(col);
            s.op(b, f ? "storeOutput.f32" : "storeOutput.i32", Attr::NoUnwind, s.t.void_, 5, {a0, a1, a2, zero});
        }
    }
    for (auto& e : outputs) e.usage = uint8_t((1u << e.cols) - 1);
    s.outputs = std::move(outputs);
    s.m.terminate(b, Term::ret());
    HostShader out;
    out.stage = pixel ? native::HwStage::Ps : native::HwStage::Vs;
    out.dxil = s.finish();
    return out;
}

}  // namespace

bool Host::make(Host& out, std::string& error) {
    const auto w = env_var("VICIOUS_WARP");
    const bool warp = w && *w == "1";
    // VICIOUS_D3D12_DEBUG: the debug layer, whose messages a refused
    // pipeline's error then carries.
    if (env_var("VICIOUS_D3D12_DEBUG")) {
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))) && debug) debug->EnableDebugLayer();
    }
    ComPtr<ID3D12Device> device;
    HRESULT hr;
    if (warp) {
        ComPtr<IDXGIFactory4> factory;
        if (FAILED(hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) return error = err(hr), false;
        ComPtr<IDXGIAdapter> adapter;
        if (FAILED(hr = factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)))) return error = err(hr), false;
        if (FAILED(hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))))
            return error = err(hr), false;
    } else {
        if (FAILED(hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))))
            return error = err(hr), false;
        // A machine without a graphics card gives the software adapter as
        // its default device: that is no hardware device, and is refused as
        // where there is none.
        if (device) {
            ComPtr<IDXGIFactory4> factory;
            if (FAILED(hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) return error = err(hr), false;
            ComPtr<IDXGIAdapter1> adapter;
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) &&
                SUCCEEDED(adapter->GetDesc1(&desc)) &&
                ((desc.Flags & 2) != 0 || (desc.VendorId == 0x1414 && desc.DeviceId == 0x8c)))
                return error = "the default device is the software adapter", false;
        }
    }
    if (!device) return error = "no device", false;
    D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_6};
    if (FAILED(hr = device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof sm)))
        return error = err(hr), false;
    if (sm.HighestShaderModel < D3D_SHADER_MODEL_6_6) {
        char text[64];
        std::snprintf(text, sizeof text, "the device supports SM %#x only", unsigned(sm.HighestShaderModel));
        return error = text, false;
    }
    out.device = std::move(device);
    return true;
}

bool Host::root_signature(const HostShader& vs, const HostShader& ps, ComPtr<ID3D12RootSignature>& out,
                          std::string& error) const {
    return root_signature_for({{&vs, D3D12_SHADER_VISIBILITY_VERTEX}, {&ps, D3D12_SHADER_VISIBILITY_PIXEL}}, out,
                              error);
}

bool Host::root_signature_for(const std::vector<std::pair<const HostShader*, D3D12_SHADER_VISIBILITY>>& stages,
                              ComPtr<ID3D12RootSignature>& out, std::string& error) const {
    std::vector<D3D12_ROOT_PARAMETER1> params;
    for (const auto& [s, vis] : stages) {
        D3D12_ROOT_PARAMETER1 p{};
        p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p.Constants.ShaderRegister = 0;
        p.Constants.RegisterSpace = USER_DATA_SPACE;
        p.Constants.Num32BitValues = std::max<uint32_t>(s->user_data_dwords(), 1);
        p.ShaderVisibility = vis;
        params.push_back(p);
    }
    // By slot, then kind: 0 CBV, 1 SRV, 2 UAV.
    std::vector<std::pair<uint8_t, uint8_t>> views;
    for (const auto& [s, vis] : stages) {
        for (const uint8_t r : s->root_cbvs) views.emplace_back(r, uint8_t(0));
        for (const uint8_t r : s->root_srvs) views.emplace_back(r, uint8_t(1));
        for (const uint8_t r : s->root_uavs) views.emplace_back(r, uint8_t(2));
    }
    std::sort(views.begin(), views.end());
    views.erase(std::unique(views.begin(), views.end()), views.end());
    for (const auto& [slot, kind] : views) {
        D3D12_ROOT_PARAMETER1 p{};
        p.ParameterType = kind == 1   ? D3D12_ROOT_PARAMETER_TYPE_SRV
                          : kind == 2 ? D3D12_ROOT_PARAMETER_TYPE_UAV
                                      : D3D12_ROOT_PARAMETER_TYPE_CBV;
        p.Descriptor.ShaderRegister = slot;
        p.Descriptor.RegisterSpace = ROOT_CBV_SPACE;
        p.Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_NONE;
        p.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params.push_back(p);
    }
    for (const auto& [s, vis] : stages) {
        if (s->table_cbvs.empty() && s->table_srvs.empty()) continue;
        D3D12_ROOT_PARAMETER1 p{};
        p.ShaderVisibility = vis;
        for (const auto& c : s->table_cbvs) {
            p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            p.Descriptor.ShaderRegister = std::get<0>(c);
            p.Descriptor.RegisterSpace = TABLE_CBV_SPACE;
            p.Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_NONE;
            params.push_back(p);
        }
        for (const auto& c : s->table_srvs) {
            p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            p.Descriptor.ShaderRegister = std::get<0>(c);
            p.Descriptor.RegisterSpace = TABLE_CBV_SPACE;
            p.Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_NONE;
            params.push_back(p);
        }
        p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p.Constants.ShaderRegister = TABLE_CBV_ROWS;
        p.Constants.RegisterSpace = TABLE_CBV_SPACE;
        p.Constants.Num32BitValues = 1 + UINT(s->table_srvs.size());
        params.push_back(p);
    }
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    for (const auto& [s, vis] : stages) {
        for (size_t n = 0; n < s->static_samplers.size(); ++n) {
            const StaticSampler& d = s->static_samplers[n];
            D3D12_STATIC_SAMPLER_DESC x{};
            x.Filter = D3D12_FILTER(d.filter);
            x.AddressU = D3D12_TEXTURE_ADDRESS_MODE(d.address[0]);
            x.AddressV = D3D12_TEXTURE_ADDRESS_MODE(d.address[1]);
            x.AddressW = D3D12_TEXTURE_ADDRESS_MODE(d.address[2]);
            x.MipLODBias = d.mip_lod_bias;
            x.MaxAnisotropy = d.max_anisotropy;
            x.ComparisonFunc = D3D12_COMPARISON_FUNC(d.comparison);
            x.BorderColor = D3D12_STATIC_BORDER_COLOR(d.border);
            x.MinLOD = d.min_lod;
            x.MaxLOD = d.max_lod;
            x.ShaderRegister = UINT(n);
            x.RegisterSpace = SAMPLER_SPACE;
            x.ShaderVisibility = vis;
            samplers.push_back(x);
        }
    }
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
    desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    desc.Desc_1_1.NumParameters = UINT(params.size());
    desc.Desc_1_1.pParameters = params.data();
    desc.Desc_1_1.NumStaticSamplers = UINT(samplers.size());
    desc.Desc_1_1.pStaticSamplers = samplers.data();
    desc.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
                          D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED |
                          D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED;
    ComPtr<ID3DBlob> blob, errors;
    HRESULT hr = D3D12SerializeVersionedRootSignature(&desc, &blob, &errors);
    if (FAILED(hr)) return error = err(hr), false;
    if (!blob) return error = "no root signature blob", false;
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&out));
    if (FAILED(hr)) return error = err(hr), false;
    return true;
}

bool Host::compute_pipeline(const HostShader& cs, Pipeline& out, std::string& error) const {
    if (!root_signature_for({{&cs, D3D12_SHADER_VISIBILITY_ALL}}, out.root, error)) return false;
    return compute_pipeline_with(out.root.Get(), cs.dxil, out.pso, error);
}

bool Host::compute_pipeline_with(ID3D12RootSignature* root, const std::vector<uint8_t>& cs,
                                 ComPtr<ID3D12PipelineState>& out, std::string& error) const {
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root;
    desc.CS = {cs.data(), cs.size()};
    const HRESULT hr = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&out));
    if (FAILED(hr)) return error = explained(hr), false;
    return true;
}

std::string Host::explained(HRESULT hr) const {
    std::string text = err(hr);
    ComPtr<ID3D12InfoQueue> queue;
    if (FAILED(device.As(&queue))) return text;
    // Each message is read into a buffer of the size the queue asks for,
    // aligned for the message header.
    const UINT64 count = queue->GetNumStoredMessages();
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T len = 0;
        queue->GetMessage(i, nullptr, &len);
        std::vector<uint64_t> buffer((len + 7) / 8);
        auto* message = reinterpret_cast<D3D12_MESSAGE*>(buffer.data());
        if (SUCCEEDED(queue->GetMessage(i, message, &len))) {
            const SIZE_T n = message->DescriptionByteLength > 0 ? message->DescriptionByteLength - 1 : 0;
            text += " | ";
            text.append(message->pDescription, n);
        }
    }
    queue->ClearStoredMessages();
    return text;
}

bool Host::pipeline(const HostShader& vs, const HostShader& ps, Pipeline& out, std::string& error) const {
    if (!root_signature(vs, ps, out.root, error)) return false;
    return pipeline_with(out.root.Get(), vs.dxil, ps.dxil, out.pso, error);
}

bool Host::pipeline_with(ID3D12RootSignature* root, const std::vector<uint8_t>& vs, const std::vector<uint8_t>& ps,
                         ComPtr<ID3D12PipelineState>& out, std::string& error) const {
    std::vector<SigElement> inputs;
    if (!sig(vs, dxbc::ISG1, inputs, error)) return false;
    std::vector<D3D12_INPUT_ELEMENT_DESC> layout;
    for (const auto& e : inputs) {
        if (e.kind != 0) continue;
        D3D12_INPUT_ELEMENT_DESC d{};
        d.SemanticName = e.name.c_str();
        d.SemanticIndex = e.index;
        d.Format = format(e);
        d.InputSlot = 0;
        d.AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
        d.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
        d.InstanceDataStepRate = 0;
        layout.push_back(d);
    }
    std::vector<SigElement> outputs;
    if (!sig(ps, dxbc::OSG1, outputs, error)) return false;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root;
    desc.VS = {vs.data(), vs.size()};
    desc.PS = {ps.data(), ps.size()};
    desc.SampleMask = UINT_MAX;
    desc.RasterizerState = rasterizer();
    desc.InputLayout = {layout.data(), UINT(layout.size())};
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.SampleDesc = {1, 0};
    for (auto& rt : desc.BlendState.RenderTarget) rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    D3D12_RT_FORMAT_ARRAY targets{};
    targets_of(outputs, targets, desc.DSVFormat, desc.DepthStencilState);
    std::copy(std::begin(targets.RTFormats), std::end(targets.RTFormats), std::begin(desc.RTVFormats));
    desc.NumRenderTargets = targets.NumRenderTargets;
    const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&out));
    if (FAILED(hr)) return error = err(hr), false;
    return true;
}

bool Host::mesh_pipeline(const HostShader& ms, const HostShader& ps, Pipeline& out, std::string& error) const {
    if (!root_signature_for({{&ms, D3D12_SHADER_VISIBILITY_MESH}, {&ps, D3D12_SHADER_VISIBILITY_PIXEL}}, out.root,
                            error))
        return false;
    return mesh_pipeline_with(out.root.Get(), ms.dxil, ps.dxil, out.pso, error);
}

bool Host::mesh_pipeline_with(ID3D12RootSignature* root, const std::vector<uint8_t>& ms,
                              const std::vector<uint8_t>& ps, ComPtr<ID3D12PipelineState>& out,
                              std::string& error) const {
    // A stream subobject: its type, then its description, pointer-aligned.
    struct alignas(8) RootSub {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
        ID3D12RootSignature* v;
    };
    struct alignas(8) CodeSub {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
        D3D12_SHADER_BYTECODE v;
    };
// (The subobjects are 8-byte aligned on purpose, as D3D12 reads the stream.)
#pragma warning(push)
#pragma warning(disable : 4324)
    struct alignas(8) BlendSub {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
        D3D12_BLEND_DESC v;
    };
    struct alignas(8) MaskSub {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
        UINT v;
    };
    struct alignas(8) RasterSub {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
        D3D12_RASTERIZER_DESC v;
    };
    struct alignas(8) DepthSub {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
        D3D12_DEPTH_STENCIL_DESC v;
    };
    struct alignas(8) TargetsSub {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
        D3D12_RT_FORMAT_ARRAY v;
    };
    struct alignas(8) FormatSub {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
        DXGI_FORMAT v;
    };
    struct alignas(8) SamplesSub {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
        DXGI_SAMPLE_DESC v;
    };
#pragma warning(pop)
    struct Stream {
        RootSub root;
        CodeSub ms, ps;
        BlendSub blend;
        MaskSub mask;
        RasterSub raster;
        DepthSub depth;
        TargetsSub targets;
        FormatSub dsv;
        SamplesSub samples;
    };
    std::vector<SigElement> outputs;
    if (!sig(ps, dxbc::OSG1, outputs, error)) return false;
    D3D12_BLEND_DESC blend{};
    for (auto& rt : blend.RenderTarget) rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    D3D12_RT_FORMAT_ARRAY targets{};
    D3D12_DEPTH_STENCIL_DESC depth{};
    DXGI_FORMAT dsv = DXGI_FORMAT_UNKNOWN;
    targets_of(outputs, targets, dsv, depth);
    Stream stream{};
    stream.root = {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE, root};
    stream.ms = {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS, {ms.data(), ms.size()}};
    stream.ps = {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS, {ps.data(), ps.size()}};
    stream.blend = {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND, blend};
    stream.mask = {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK, UINT_MAX};
    stream.raster = {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER, rasterizer()};
    stream.depth = {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL, depth};
    stream.targets = {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS, targets};
    stream.dsv = {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT, dsv};
    stream.samples = {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC, {1, 0}};
    D3D12_PIPELINE_STATE_STREAM_DESC desc{sizeof stream, &stream};
    ComPtr<ID3D12Device2> device2;
    HRESULT hr = device.As(&device2);
    if (FAILED(hr)) return error = err(hr), false;
    hr = device2->CreatePipelineState(&desc, IID_PPV_ARGS(&out));
    if (FAILED(hr)) return error = err(hr), false;
    return true;
}

bool stub_vs(const HostShader& ps, HostShader& out, std::string& error) {
    std::vector<SigElement> inputs;
    if (!sig(ps.dxil, dxbc::ISG1, inputs, error)) return false;
    std::vector<SigElement> outputs;
    for (auto& e : inputs)
        if (e.kind == 0 || e.kind == 3 || e.kind == 6 || e.kind == 7) outputs.push_back(std::move(e));
    if (std::none_of(outputs.begin(), outputs.end(), [](const SigElement& e) { return e.kind == 3; })) {
        uint32_t row = 0;
        for (const auto& e : outputs)
            if (e.row) row = std::max(row, *e.row + 1);
        SigElement pos;
        pos.name = "SV_Position";
        pos.index = 0;
        pos.kind = 3;
        pos.comp = 9;
        pos.interp = 4;
        pos.row = row;
        pos.col = 0;
        pos.cols = 4;
        pos.usage = 0;
        pos.half = false;
        outputs.push_back(std::move(pos));
    }
    out = stub(false, std::move(outputs));
    return true;
}

HostShader stub_ps() {
    SigElement target;
    target.name = "SV_Target";
    target.index = 0;
    target.kind = 16;
    target.comp = 9;
    target.interp = 0;
    target.row = 0;
    target.col = 0;
    target.cols = 4;
    target.usage = 0;
    target.half = false;
    return stub(true, {target});
}

}  // namespace vicious::shader::emit::host

namespace vicious::shader::emit {

uint32_t host_device_vendor(void* device, uint32_t* id) {
    if (!device) return 0;
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) return 0;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    const LUID luid = static_cast<ID3D12Device*>(device)->GetAdapterLuid();
    if (FAILED(factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(&adapter)))) return 0;
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(adapter->GetDesc1(&desc))) return 0;
    if (id) *id = desc.DeviceId;
    return desc.VendorId;
}

bool host_device_halves(void* device) {
    if (!device) return false;
    D3D12_FEATURE_DATA_D3D12_OPTIONS4 o{};
    return SUCCEEDED(static_cast<ID3D12Device*>(device)->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS4, &o, sizeof o)) &&
           o.Native16BitShaderOpsSupported;
}

}  // namespace vicious::shader::emit
