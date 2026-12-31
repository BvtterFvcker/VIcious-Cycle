#include "gpu/rt/toldcorners.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "bridge/gpupresent.h"
#include "bridge/translator.h"
#include "core/steps.h"
#include "gpu/common.h"
#include "shader/emit/corners.h"
#include "shader/emit/env.h"
#include "shader/emit/sites.h"

namespace vicious::gpu::rt {

namespace {

using Microsoft::WRL::ComPtr;
constexpr const char* WATCH = "vicious_gpu::toldcorners";

using Prebuild = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO;
using Postbuild = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC;

// Library's own rows for hut's moult: as D3D12's, each shape in 248 pebbles, and one more flag.
constexpr uint32_t CORNERS_KEPT = 0x200;
struct Shape {
    uint32_t type, flags;
    union {
        D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC triangles;
        uint8_t room[240];
    };
};
struct Inputs {
    uint32_t type, flags, count, layout, step;
    const Shape* shapes;
};
struct Moult {
    uint64_t to;
    Inputs in;
    uint64_t from, scratch;
};
struct PrebuildAsk {
    uint32_t version;
    const Inputs* in;
    Prebuild* out;
};
struct BuildAsk {
    uint32_t version;
    const Moult* moult;
    uint32_t afters;
    const Postbuild* after;
};
static_assert(sizeof(Shape) == 248 && sizeof(Inputs) == 32 && sizeof(Moult) == 56 && sizeof(PrebuildAsk) == 24 &&
              sizeof(BuildAsk) == 32);
template <typename T>
constexpr uint32_t FIRST_FORM = uint32_t(sizeof(T)) | 1u << 16;

// Library's tricks by their numbers for nvapi_QueryInterface.
struct Tricks {
    int32_t (*slot)(ID3D12Device*, uint32_t slot, uint32_t space) = nullptr;
    int32_t (*prebuild)(ID3D12Device5*, PrebuildAsk*) = nullptr;
    int32_t (*build)(ID3D12GraphicsCommandList4*, const BuildAsk*) = nullptr;
    bool all() const { return slot && prebuild && build; }
};

const Tricks& tricks() {
    static const Tricks found = [] {
        Tricks t;
        using Query = void* (*)(uint32_t);
        const auto query =
            reinterpret_cast<Query>(vicious_gpu_reflex_interface([](void*, const uint8_t*, size_t) {}, nullptr));
        if (!query) return t;
        // NvAPI_D3D12_SetNvShaderExtnSlotSpaceLocalThread, ..GetRaytracingAccelerationStructurePrebuildInfoEx,
        // ..BuildRaytracingAccelerationStructureEx
        t.slot = reinterpret_cast<decltype(t.slot)>(query(0x43D867C0));
        t.prebuild = reinterpret_cast<decltype(t.prebuild)>(query(0x8D025B77));
        t.build = reinterpret_cast<decltype(t.build)>(query(0xE24EAD45));
        return t;
    }();
    return found;
}

std::atomic<bool> g_on{false};

// `in` in library's rows; no where any shape is no triangles.
bool rows(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& in, std::vector<Shape>& shapes, Inputs& out) {
    if (in.Type != D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL || in.NumDescs == 0) return false;
    const bool pointed = in.DescsLayout == D3D12_ELEMENTS_LAYOUT_ARRAY_OF_POINTERS;
    if (pointed ? !in.ppGeometryDescs : !in.pGeometryDescs) return false;
    shapes.resize(in.NumDescs);
    for (uint32_t i = 0; i < in.NumDescs; i++) {
        const D3D12_RAYTRACING_GEOMETRY_DESC& g = pointed ? *in.ppGeometryDescs[i] : in.pGeometryDescs[i];
        if (g.Type != D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES) return false;
        Shape& s = shapes[i];
        std::memset(&s, 0, sizeof s);
        s.type = uint32_t(g.Type);
        s.flags = uint32_t(g.Flags);
        s.triangles = g.Triangles;
    }
    out = Inputs{uint32_t(in.Type), uint32_t(in.Flags) | CORNERS_KEPT, in.NumDescs, uint32_t(D3D12_ELEMENTS_LAYOUT_ARRAY),
                 uint32_t(sizeof(Shape)), shapes.data()};
    return true;
}

bool ask_prebuild(ID3D12Device5* device, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& in, Prebuild* info) {
    thread_local std::vector<Shape> shapes;
    Inputs told{};
    if (!rows(in, shapes, told)) return false;
    PrebuildAsk ask{FIRST_FORM<PrebuildAsk>, &told, info};
    return tricks().prebuild(device, &ask) == 0 && info->ResultDataMaxSizeInBytes != 0;
}

bool ask_build(ID3D12GraphicsCommandList4* list, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC& d,
               const Postbuild* after) {
    thread_local std::vector<Shape> shapes;
    Moult moult{d.DestAccelerationStructureData, {}, d.SourceAccelerationStructureData, d.ScratchAccelerationStructureData};
    if (!rows(d.Inputs, shapes, moult.in)) return false;
    const BuildAsk ask{FIRST_FORM<BuildAsk>, &moult, after ? 1u : 0u, after};
    return tricks().build(list, &ask) == 0;
}

ComPtr<ID3D12Resource> basket(ID3D12Device* device, D3D12_HEAP_TYPE heap, uint64_t bytes, D3D12_RESOURCE_FLAGS flags,
                              D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES props{};
    props.Type = heap;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    ComPtr<ID3D12Resource> r;
    if (FAILED(device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&r))))
        return nullptr;
    return r;
}

// Three corners round z axis whose numbers fill all their seeds, two shapes of them so both shape and triangle count.
constexpr float TRUE_CORNERS[2][9] = {
    {40.1234567f, 3.3333333f, 9.1415926f, 41.7182818f, 4.4142135f, 9.7320508f, 40.6180339f, 5.7071067f, 9.5772156f},
    {-1.2345678f, -0.8765432f, 5.4321098f, 1.7654321f, -0.6543219f, 5.1234567f, -0.1111111f, 1.3579135f, 5.9876543f}};
constexpr uint64_t ANSWER = 40;

struct Trial {
    ComPtr<ID3D12RootSignature> roots;
    ComPtr<ID3D12PipelineState> spell;
    ComPtr<ID3D12DescriptorHeap> nothing;
    ComPtr<ID3D12Resource> corners, twins, hut, above, scratch, written, read;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList4> list;
    ComPtr<ID3D12Fence> fence;
};

bool strike(ID3D12Device* device, ID3D12CommandQueue* queue, uint32_t out[10], std::string& failed) {
    const auto fail = [&](const char* what, HRESULT hr) {
        failed = std::format("{} ({:#010x})", what, uint32_t(hr));
        return false;
    };
    namespace emit = shader::emit;
    // (Held by pointer: when no answer comes home card may still chew on all of it, and it stays.)
    auto t = std::make_unique<Trial>();
    ComPtr<ID3D12Device5> d5;
    HRESULT hr = device->QueryInterface(IID_PPV_ARGS(&d5));
    if (FAILED(hr)) return fail("device", hr);
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, emit::SLOT_TOLD, emit::ROOT_CBV_SPACE, 0};
    D3D12_ROOT_PARAMETER p[3]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    p[0].Descriptor = {emit::sites::SLOT_RTAS, emit::ROOT_CBV_SPACE};
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    p[1].Descriptor = {emit::sites::SLOT_POOL, emit::ROOT_CBV_SPACE};
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[2].DescriptorTable = {1, &range};
    D3D12_ROOT_SIGNATURE_DESC rd{3, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob, why;
    if (FAILED(hr = D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &why)) ||
        FAILED(hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&t->roots))))
        return fail("root signature", hr);
    const std::vector<uint8_t> code = emit::corners_trial();
    D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = t->roots.Get();
    pd.CS = {code.data(), code.size()};
    {
        const ToldSlot slot(device, true);
        if (FAILED(hr = device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&t->spell)))) return fail("pipeline", hr);
    }
    const D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    if (FAILED(hr = device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&t->nothing)))) return fail("descriptor heap", hr);
    D3D12_UNORDERED_ACCESS_VIEW_DESC none{};
    none.Format = DXGI_FORMAT_R32_TYPELESS;
    none.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    none.Buffer.NumElements = 1;
    none.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
    device->CreateUnorderedAccessView(nullptr, nullptr, &none, t->nothing->GetCPUDescriptorHandleForHeapStart());

    constexpr auto NONE = D3D12_RESOURCE_FLAG_NONE;
    constexpr auto SCRATCHED = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    constexpr auto GIVEN = D3D12_RESOURCE_STATE_GENERIC_READ;
    constexpr auto HUT = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    t->corners = basket(device, D3D12_HEAP_TYPE_UPLOAD, 256, NONE, GIVEN);
    t->twins = basket(device, D3D12_HEAP_TYPE_UPLOAD, 256, NONE, GIVEN);
    if (!t->corners || !t->twins) return fail("buffers", E_OUTOFMEMORY);
    const auto lay = [](ID3D12Resource* to, const void* from, size_t n) {
        void* at = nullptr;
        const D3D12_RANGE unread{0, 0};
        if (FAILED(to->Map(0, &unread, &at)) || !at) return false;
        std::memcpy(at, from, n);
        to->Unmap(0, nullptr);
        return true;
    };
    D3D12_RAYTRACING_GEOMETRY_DESC shapes[2]{};
    for (uint32_t i = 0; i < 2; i++) {
        shapes[i].Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        shapes[i].Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        shapes[i].Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        shapes[i].Triangles.VertexCount = 3;
        shapes[i].Triangles.VertexBuffer = {t->corners->GetGPUVirtualAddress() + 36 * i, 12};
    }
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC low{}, high{};
    low.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    low.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE |
                       D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION;
    low.Inputs.NumDescs = 2;
    low.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    low.Inputs.pGeometryDescs = shapes;
    high.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    high.Inputs.NumDescs = 1;
    high.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    high.Inputs.InstanceDescs = t->twins->GetGPUVirtualAddress();
    Prebuild lowest{}, top{};
    if (!ask_prebuild(d5.Get(), low.Inputs, &lowest)) return fail("size of a structure", E_FAIL);
    d5->GetRaytracingAccelerationStructurePrebuildInfo(&high.Inputs, &top);
    const uint64_t half = (std::max(lowest.ScratchDataSizeInBytes, top.ScratchDataSizeInBytes) + 255) & ~255ull;
    constexpr auto FREE = D3D12_RESOURCE_STATE_COMMON;
    t->hut = basket(device, D3D12_HEAP_TYPE_DEFAULT, lowest.ResultDataMaxSizeInBytes, SCRATCHED, HUT);
    t->above = basket(device, D3D12_HEAP_TYPE_DEFAULT, top.ResultDataMaxSizeInBytes, SCRATCHED, HUT);
    t->scratch = basket(device, D3D12_HEAP_TYPE_DEFAULT, half * 2, SCRATCHED, FREE);
    t->written = basket(device, D3D12_HEAP_TYPE_DEFAULT, 256, SCRATCHED, FREE);
    t->read = basket(device, D3D12_HEAP_TYPE_READBACK, 256, NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!t->hut || !t->above || !t->scratch || !t->written || !t->read) return fail("buffers", E_OUTOFMEMORY);
    D3D12_RAYTRACING_INSTANCE_DESC twin{};
    twin.Transform[0][0] = twin.Transform[1][1] = twin.Transform[2][2] = 1.0f;
    twin.InstanceMask = 0xFF;
    twin.AccelerationStructure = t->hut->GetGPUVirtualAddress();
    if (!lay(t->corners.Get(), TRUE_CORNERS, sizeof TRUE_CORNERS) || !lay(t->twins.Get(), &twin, sizeof twin))
        return fail("map", E_FAIL);
    if (FAILED(hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&t->allocator))))
        return fail("allocator", hr);
    if (FAILED(hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, t->allocator.Get(), nullptr,
                                              IID_PPV_ARGS(&t->list))))
        return fail("list", hr);
    ID3D12GraphicsCommandList4* const l = t->list.Get();
    D3D12_RESOURCE_BARRIER all{};
    all.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    low.DestAccelerationStructureData = t->hut->GetGPUVirtualAddress();
    low.ScratchAccelerationStructureData = t->scratch->GetGPUVirtualAddress();
    if (!ask_build(l, low, nullptr)) return l->Close(), fail("build of a structure", E_FAIL);
    l->ResourceBarrier(1, &all);
    high.DestAccelerationStructureData = t->above->GetGPUVirtualAddress();
    high.ScratchAccelerationStructureData = t->scratch->GetGPUVirtualAddress() + half;
    l->BuildRaytracingAccelerationStructure(&high, 0, nullptr);
    l->ResourceBarrier(1, &all);
    ID3D12DescriptorHeap* heaps[] = {t->nothing.Get()};
    l->SetDescriptorHeaps(1, heaps);
    l->SetComputeRootSignature(t->roots.Get());
    l->SetPipelineState(t->spell.Get());
    l->SetComputeRootShaderResourceView(0, t->above->GetGPUVirtualAddress());
    l->SetComputeRootUnorderedAccessView(1, t->written->GetGPUVirtualAddress());
    l->SetComputeRootDescriptorTable(2, t->nothing->GetGPUDescriptorHandleForHeapStart());
    l->Dispatch(1, 1, 1);
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = t->written.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    l->ResourceBarrier(1, &b);
    l->CopyBufferRegion(t->read.Get(), 0, t->written.Get(), 0, ANSWER);
    if (FAILED(hr = l->Close())) return fail("list close", hr);
    if (FAILED(hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&t->fence)))) return fail("fence", hr);
    ID3D12CommandList* lists[] = {l};
    queue->ExecuteCommandLists(1, lists);
    const auto unanswered = [&](const char* what, HRESULT code_) {
        (void)t.release();
        return fail(what, code_);
    };
    if (FAILED(hr = queue->Signal(t->fence.Get(), 1))) return unanswered("signal", hr);
    const auto began = std::chrono::steady_clock::now();
    while (t->fence->GetCompletedValue() < 1) {
        if (std::chrono::steady_clock::now() - began > std::chrono::seconds(5))
            return unanswered("the card's answer within 5 s", E_FAIL);
        Sleep(1);
    }
    if (FAILED(hr = device->GetDeviceRemovedReason())) return unanswered("device", hr);
    void* at = nullptr;
    const D3D12_RANGE whole{0, size_t(ANSWER)};
    if (FAILED(hr = t->read->Map(0, &whole, &at)) || !at) return fail("map", hr);
    std::memcpy(out, at, ANSWER);
    const D3D12_RANGE unwritten{0, 0};
    t->read->Unmap(0, &unwritten);
    return true;
}

}  // Namespace

bool told_on() { return g_on.load(std::memory_order_relaxed); }

void told_probe(ID3D12Device* device, ID3D12CommandQueue* queue) {
    const auto stay = [](std::string_view why) {
        logf(Level::Info, WATCH, "ray tracing: the corners of hit triangles are read from the copies in the pool: {}", why);
    };
    if (!core::step_on("I12")) return stay("VICIOUS_STEP_I12=0");
    if (vicious_translator_host_vendor() != 0x10DE) return stay("not an NVIDIA card");
    if (shader::emit::spells_by_hand()) return stay("the hand-written shaders read the pool");
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 rays{};
    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &rays, sizeof rays)) ||
        rays.RaytracingTier < D3D12_RAYTRACING_TIER_1_1)
        return stay("no ray queries on the card");
    if (!tricks().all()) return stay("the driver has no calls for it");
    uint32_t got[10]{};
    std::string failed;
    const auto began = std::chrono::steady_clock::now();
    if (!strike(device, queue, got, failed)) {
        logf(Level::Warn, WATCH, "ray tracing: the driver's own corners could not be tried: {}; the copies stay", failed);
        return;
    }
    if (got[0] != 1 || std::memcmp(got + 1, TRUE_CORNERS[1], sizeof TRUE_CORNERS[1]) != 0) {
        logf(Level::Warn, WATCH,
             "ray tracing: the driver's own corners are not the true ones (hit {}, first word {:#010x}); the copies stay",
             got[0], got[1]);
        return;
    }
    g_on.store(true, std::memory_order_relaxed);
    shader::emit::set_corners_told();
    logf(Level::Info, WATCH,
         "ray tracing: the corners of hit triangles come from the driver, the same bit for bit in a test of {:.1f} ms; "
         "no copies of them are made (VICIOUS_STEP_I12=0 turns it off)",
         std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
}

bool told_prebuild(ID3D12Device5* device, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& in, Prebuild* info) {
    return told_on() && ask_prebuild(device, in, info);
}

bool told_build(ID3D12GraphicsCommandList4* list, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC& desc,
                const Postbuild* after) {
    if (!told_on()) return false;
    if (ask_build(list, desc, after)) return true;
    if (desc.Inputs.Type == D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL && desc.Inputs.NumDescs != 0) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            logf(Level::Warn, WATCH, "ray tracing: a structure was built without its corners kept; rays that hit it read none");
    }
    return false;
}

ToldSlot::ToldSlot(ID3D12Device* device, bool asks) {
    if (asks && tricks().slot && tricks().slot(device, shader::emit::SLOT_TOLD, shader::emit::ROOT_CBV_SPACE) == 0)
        device_ = device;
}

ToldSlot::~ToldSlot() {
    if (device_) tricks().slot(device_, UINT32_MAX, 0);
}

}  // Namespace vicious::gpu::rt
