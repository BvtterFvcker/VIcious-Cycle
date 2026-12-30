// Records of indirect execution the layer copies before the card reads them.
// Every other record is executed where the title's passes wrote it. Two
// kinds are copied, by a compute shader of ours (HLSL compiled by the
// system's compiler; a 5.1 shader with its root signature apart), into a
// scratch buffer of the list's on the card, the title's records and counts
// left as they are:
// - the record of a dispatch that may ask more groups in x than the host
//   runs (bound_split), written as several of at most 65,535 groups each:
//   only where the card, asked once a run (runs_wide), does not run such a
//   record whole;
// - the records of rectangle draws whose pipeline makes each rectangle from
//   six vertices (six_rects), their counts made six for each three.
//
// Each copy of a recording goes to a place of the list's scratch buffer of
// its own (`HostList::indirect_slot`), which stays in the common state as
// the host copies do: what orders the record's write before our read is the
// title's barrier to execute-indirect, widened to a compute read
// (barriers.cpp's Read::widen), and our write before the fetch one global
// barrier after it (Wait::ClampAfter). The executions that read the scratch
// record no barrier of their own.
//
// Nothing a record asks for is left out or bounded.

#include "gpu/commands/commands.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/pipeline/firstset.h"

// What the frame line and the report read with no call (`GUARD_SEEN` and
// `EXEMPT_ASKED`).
extern "C" {
#ifdef VICIOUS_DIAGNOSTICS
// From the words the check noted in a list's last run (the records that
// asked more than PART groups in a dimension; the largest x one asked; the
// tag of a program one of them was of, its hash's first eight digits),
// since the last report.
std::atomic<uint64_t> vicious_gpu_indirect_exempt_asked[3];
#endif
// The global illumination level the title was given (bridge/hle.h); -1,
// not known, where the settings side is not linked.
int32_t vicious_hle_options_gi_level(void);
int32_t vicious_gpu_options_gi_level_none(void) { return -1; }
// The title's output size (bridge/hle.h); 0, not known, where the settings
// side is not linked.
int32_t vicious_hle_options_output_size(uint32_t* width, uint32_t* height);
int32_t vicious_gpu_options_output_size_none(uint32_t*, uint32_t*) { return 0; }
}
#pragma comment(linker, "/alternatename:vicious_hle_options_output_size=vicious_gpu_options_output_size_none")
#pragma comment(linker, "/alternatename:vicious_hle_options_gi_level=vicious_gpu_options_gi_level_none")

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::indirect";

using resource::Com;

// Written for both compilers `D3DCompile` may be: Microsoft's and, under
// Wine, vkd3d-shader's, which lacks `ByteAddressBuffer`/`RWByteAddressBuffer`
// methods, `[allow_uav_condition]`, and embedded `[RootSignature(...)]`.
// Root SRVs/UAVs take structured word buffers identically.
constexpr std::string_view SOURCE = R"hlsl(
cbuffer Record : register(b0) {
    // 0: draw records of rectangles, their vertex count and first vertex
    // made count / 3 * 6. Else one dispatch, written as this many records
    // of at most 65,535 groups in x each.
    uint parts;
    // In words.
    uint stride;
    uint records;
    // Whether a count buffer bounds the records. (In the check: the
    // program's tag.)
    uint has_count;
};
StructuredBuffer<uint> src : register(t0);
StructuredBuffer<uint> count_buf : register(t1);
RWStructuredBuffer<uint> dst : register(u0);
#ifdef CHECK
RWStructuredBuffer<uint> noted : register(u1);
#endif
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
#ifdef CHECK
    // The check of one dispatch record executed as made: noted[0] counts a
    // record that asks more than 65,535 groups in a dimension, noted[1]
    // takes the largest x, noted[2] the tag of a program whose record did.
    if (parts == 0xffffffffu) {
        if (id.x == 0) {
            uint3 given = uint3(src[0], src[1], src[2]);
            uint was;
            if (max(given.x, max(given.y, given.z)) > 65535u) {
                InterlockedAdd(noted[0], 1u, was);
                InterlockedMax(noted[2], has_count, was);
            }
            InterlockedMax(noted[1], given.x, was);
        }
        return;
    }
#endif
    uint n = has_count != 0 ? min(records, count_buf[0]) : records;
    if (id.x >= n) {
        return;
    }
    uint at = id.x * stride;
    if (parts == 0) {
        // Vertices, instances, first vertex, first instance.
        for (uint off = 0; off < stride; off += 1u) {
            dst[at + off] = off == 0 || off == 2u ? (src[at + off] / 3u) * 6u : src[at + off];
        }
        return;
    }
    for (uint part = 0; part < parts; part++) {
        uint before = part * 65535u;
        dst[part * 3u] = src[0] > before ? min(src[0] - before, 65535u) : 0u;
        dst[part * 3u + 1u] = src[1];
        dst[part * 3u + 2u] = src[2];
    }
}
)hlsl";

// Whether a list was given the clamp's pipeline before (pipeline::set_pipeline).
std::atomic<pipeline::FirstSet> CLAMP_SET{pipeline::FirstSet::None};

struct Clamp {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pso;
};

std::optional<Clamp> make();

const Clamp* clamp() {
    static const std::optional<Clamp> made = make();
    return made ? &*made : nullptr;
}

// Constants b0 (four words), SRVs t0 and t1, UAV u0 (the check's: u1 too).
#ifdef VICIOUS_DIAGNOSTICS
constexpr UINT PARAMS = 5;
constexpr D3D_SHADER_MACRO MACROS[] = {{"CHECK", "1"}, {nullptr, nullptr}};
// The `parts` of the check, and the words it notes.
constexpr uint32_t CHECK = UINT32_MAX;
#else
constexpr UINT PARAMS = 4;
constexpr D3D_SHADER_MACRO MACROS[] = {{nullptr, nullptr}};
#endif
HRESULT root_signature(ID3D12Device* device, Com<ID3D12RootSignature>& out) {
    D3D12_ROOT_PARAMETER params[5] = {};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0;
    params[0].Constants.Num32BitValues = 4;
    const D3D12_ROOT_PARAMETER_TYPE kinds[4] = {D3D12_ROOT_PARAMETER_TYPE_SRV, D3D12_ROOT_PARAMETER_TYPE_SRV,
                                               D3D12_ROOT_PARAMETER_TYPE_UAV, D3D12_ROOT_PARAMETER_TYPE_UAV};
    const UINT registers[4] = {0, 1, 0, 1};
    for (size_t i = 0; i < 4; i++) {
        params[i + 1].ParameterType = kinds[i];
        params[i + 1].Descriptor.ShaderRegister = registers[i];
    }
    for (D3D12_ROOT_PARAMETER& p : params) p.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = PARAMS;
    desc.pParameters = params;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
    Com<ID3DBlob> blob;
    HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, blob.put(), nullptr);
    if (FAILED(hr)) return hr;
    if (!blob) return E_FAIL;
    return device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(out.put()));
}

// The clamp, compiled.
HRESULT make_from(ID3D12Device* device, Clamp& out) {
    Com<ID3DBlob> code, errors;
    HRESULT hr = D3DCompile(SOURCE.data(), SOURCE.size(), "clamp", MACROS, nullptr, "main", "cs_5_1", 0, 0,
                            code.put(), errors.put());
    if (FAILED(hr)) {
        if (errors) {
            std::string_view text(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            logf(Level::Warn, TARGET, "argument clamp: its shader did not compile: {}", text);
        }
        return hr;
    }
    if (!code) return E_FAIL;
    hr = root_signature(device, out.root);
    if (FAILED(hr)) return hr;
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = out.root.get();
    desc.CS.pShaderBytecode = code->GetBufferPointer();
    desc.CS.BytecodeLength = code->GetBufferSize();
    return device->CreateComputePipelineState(&desc, IID_PPV_ARGS(out.pso.put()));
}

std::optional<Clamp> make() {
    ID3D12Device* device = resource::host_device();
    HRESULT hr = E_FAIL;
    Clamp c;
    if (device) hr = make_from(device, c);
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "no argument clamp: indirect execution dropped error={:#x}", uint32_t(hr));
        return std::nullopt;
    }
    return c;
}

// The bytes of `records` records `stride` apart, or none if they do not lie
// as records do: words, at least `least` bytes each.
std::optional<uint64_t> bytes_of(uint32_t least, uint32_t stride, uint32_t records, uint64_t src_offset,
                                 uint64_t count_offset) {
    if (stride < least || stride % 4 != 0 || src_offset % 4 != 0 || count_offset % 4 != 0) return std::nullopt;
    const uint64_t bytes = uint64_t(stride) * records;
    if (bytes > UINT32_MAX) return std::nullopt;
    return bytes;
}

// The most groups in a dimension every card runs in one dispatch.
constexpr uint32_t PART = 65535;

// Whether the card runs an indirect dispatch of more than PART groups in x
// whole. The interface promises none past PART; most cards run what their
// record says. Asked of the card itself with WIDE groups, more than any
// record of the title's holds: each group counts itself, and adds, exclusive-
// ors and compares its own number, so a group left out, run twice or given
// another number shows.
constexpr uint32_t WIDE = 1u << 20;
constexpr std::string_view WIDE_SOURCE = R"hlsl(
RWByteAddressBuffer said : register(u0);
[numthreads(1, 1, 1)]
void main(uint3 group : SV_GroupID) {
    said.InterlockedAdd(0, 1);
    said.InterlockedAdd(4, group.x);
    said.InterlockedXor(8, group.x);
    said.InterlockedMax(12, group.x);
}
)hlsl";

Com<ID3D12Resource> small_buffer(ID3D12Device* device, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags,
                                 D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = 256;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    Com<ID3D12Resource> out;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                               IID_PPV_ARGS(out.put()))))
        out = {};
    return out;
}

// The question put on a queue of kind `type`: none if it could not be asked.
std::optional<bool> wide_on(ID3D12Device* device, D3D12_COMMAND_LIST_TYPE type) {
    Com<ID3DBlob> code, errors, blob;
    if (FAILED(D3DCompile(WIDE_SOURCE.data(), WIDE_SOURCE.size(), "wide", nullptr, nullptr, "main", "cs_5_1", 0, 0,
                          code.put(), errors.put())))
        return std::nullopt;
    D3D12_ROOT_PARAMETER param{};
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    D3D12_ROOT_SIGNATURE_DESC root_desc{};
    root_desc.NumParameters = 1;
    root_desc.pParameters = &param;
    Com<ID3D12RootSignature> root;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, blob.put(), nullptr)) ||
        FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                           IID_PPV_ARGS(root.put()))))
        return std::nullopt;
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature = root.get();
    pipeline.CS = {code->GetBufferPointer(), code->GetBufferSize()};
    D3D12_INDIRECT_ARGUMENT_DESC argument{};
    argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
    D3D12_COMMAND_SIGNATURE_DESC signature_desc{};
    signature_desc.ByteStride = 12;
    signature_desc.NumArgumentDescs = 1;
    signature_desc.pArgumentDescs = &argument;
    D3D12_COMMAND_QUEUE_DESC queue_desc{};
    queue_desc.Type = type;
    Com<ID3D12PipelineState> pso;
    Com<ID3D12CommandSignature> signature;
    Com<ID3D12CommandQueue> queue;
    Com<ID3D12CommandAllocator> allocator;
    Com<ID3D12GraphicsCommandList> list;
    Com<ID3D12Fence> fence;
    if (FAILED(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(pso.put()))) ||
        FAILED(device->CreateCommandSignature(&signature_desc, nullptr, IID_PPV_ARGS(signature.put()))) ||
        FAILED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(queue.put()))) ||
        FAILED(device->CreateCommandAllocator(type, IID_PPV_ARGS(allocator.put()))) ||
        FAILED(device->CreateCommandList(0, type, allocator.get(), pso.get(), IID_PPV_ARGS(list.put()))) ||
        FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.put()))))
        return std::nullopt;
    const auto words = small_buffer(device, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                    D3D12_RESOURCE_STATE_COMMON);
    const auto back = small_buffer(device, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE,
                                   D3D12_RESOURCE_STATE_COPY_DEST);
    const auto record = small_buffer(device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE,
                                     D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!words || !back || !record) return std::nullopt;
    uint32_t* asked = nullptr;
    if (FAILED(record->Map(0, nullptr, reinterpret_cast<void**>(&asked)))) return std::nullopt;
    // The record, and the zeros the words start from.
    const uint32_t start[8] = {WIDE, 1, 1, 0, 0, 0, 0, 0};
    std::copy(std::begin(start), std::end(start), asked);
    record->Unmap(0, nullptr);
    D3D12_RESOURCE_BARRIER to{};
    to.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    to.Transition.pResource = words.get();
    to.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    to.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    list->CopyBufferRegion(words.get(), 0, record.get(), 16, 16);
    list->ResourceBarrier(1, &to);
    list->SetComputeRootSignature(root.get());
    list->SetComputeRootUnorderedAccessView(0, words->GetGPUVirtualAddress());
    list->ExecuteIndirect(signature.get(), 1, record.get(), 0, nullptr, 0);
    to.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    to.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &to);
    list->CopyBufferRegion(back.get(), 0, words.get(), 0, 16);
    if (FAILED(list->Close())) return std::nullopt;
    ID3D12CommandList* lists[] = {list.get()};
    queue->ExecuteCommandLists(1, lists);
    // (No event: the call returns once the card is there.)
    if (FAILED(queue->Signal(fence.get(), 1)) || FAILED(fence->SetEventOnCompletion(1, nullptr))) return std::nullopt;
    const uint32_t* read = nullptr;
    if (FAILED(back->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint32_t**>(&read))))) return std::nullopt;
    uint32_t sum = 0, crossed = 0;
    for (uint32_t i = 0; i < WIDE; i++) sum += i, crossed ^= i;
    const bool right = read[0] == WIDE && read[1] == sum && read[2] == crossed && read[3] == WIDE - 1;
    back->Unmap(0, nullptr);
    return right;
}

// The answer: no until the card has given it. Asked at the first use, on a
// thread of its own.
bool runs_wide() {
    static std::atomic<bool> WIDE_RUNS{false};
    static std::once_flag ONCE;
    std::call_once(ONCE, [] {
        const Com<ID3D12Device> device = Com<ID3D12Device>::share(resource::host_device());
        if (!device) return;
        std::thread([device] {
            const std::optional<bool> direct = wide_on(device.get(), D3D12_COMMAND_LIST_TYPE_DIRECT);
            const std::optional<bool> compute = wide_on(device.get(), D3D12_COMMAND_LIST_TYPE_COMPUTE);
            const bool runs = direct.value_or(false) && compute.value_or(false);
            logf(Level::Info, TARGET,
                 "indirect: a record of {} groups in x {} by the card: records of more than {} are executed {}", WIDE,
                 runs ? "is run whole" : direct && compute ? "is not run whole" : "could not be tried", PART,
                 runs ? "as the title made them" : "in parts");
            WIDE_RUNS.store(runs, std::memory_order_release);
        }).detach();
    });
    return WIDE_RUNS.load(std::memory_order_acquire);
}

// The programs whose indirect dispatches are executed in parts (bound_split,
// where the card does not run them whole) where the record can pass PART
// groups in x: `per` groups
// for each `tile` pixels square of the screen, by their writer's
// arithmetic, `ultra` while global illumination is ultra where that is
// more; tile 0: by what is on the screen, always in parts. By hash, in
// order. The screen probes' rays go 32 to a group, 64 to a probe, one probe
// to 16x16 pixels (8x8 at ultra) and up to a fifth more where surfaces
// part: 34,596 groups at 1440p, 108,871 at ultra.
struct Over {
    std::string_view hash;
    uint32_t tile = 0, per = 0, ultra = 0;
};
constexpr uint32_t PROBE_RAYS_ULTRA = 10;
constexpr Over OVER[] = {
    {"0ea6fac38d096770"},        // DenoiseShadowMaskLDSPacked
    {"0f303afc7d91c03a"},        // TrailMapBlitBlurCombineFade_indirect: 65,536 at any size
    {"1a90e86251be0059"},        // IndirectApplyDiffusionInScattering: 130,680 at 2160p, its target 32 pixels wider
    {"1f1fbd86759b3da2", 8, 1},  // ProjDecalReduceClassification_Scalarized: 129,600 at 2160p
    {"2dc364df5d3278b8", 16, 8}, // FinalGather_0_1_1_0: 115,200 at 1440p
    {"34992f2b65a789a5", 8, 1},  // TemporalResolve1_Alpha: 129,600 at 2160p
    {"4a1a6cda9de2974b", 16, 3, PROBE_RAYS_ULTRA}, // Primary_ShadeCopy (the probes' rays)
    {"559d9f0184e15fe3"},        // TraceShadowRays_Checkerboard
    {"71883e40620a567a", 8, 1},  // TemporalResolve2_Opaque_FrameStatistics: 129,600 at 2160p
    {"731a39171b568298"},        // IndirectApplyDiffusionInScattering_HeatHaze: the same
    {"940c2635dc1312f4", 16, 8}, // FinalGather_1_1_1_0: 115,200 at 1440p
    {"b96880482a17f632"},        // ProjDecalReduceClassification_Vectorized
    {"c4183d3cbee28e8e"},        // ProjDecalResolve_Vectorized
    {"cad2edef5ecea3ba", 8, 1},  // Transmission: 129,600 at 2160p
    {"cfd83392ec9ae408", 16, 3, PROBE_RAYS_ULTRA}, // Primary_GatherCopy (the probes' rays)
    {"e4a9f58e3acfcf7b"},        // ProjDecalResolve_Scalarized
    {"f22a76fcb967ee59", 16, 3, PROBE_RAYS_ULTRA}, // ScreenProbes_TraceRays
};

// The groups a dispatch of `per` for each `tile` pixels square asks for at
// the title's output size (3840x2160 where it is not known); no pass of the
// title's renders larger.
uint64_t groups_at_output(uint32_t tile, uint32_t per) {
    uint32_t w = 0, h = 0;
    if (vicious_hle_options_output_size(&w, &h) == 0 || w == 0 || h == 0) w = 3840, h = 2160;
    return uint64_t((w + tile - 1) / tile) * ((h + tile - 1) / tile) * per;
}

// The programs whose record passes PART groups in x only while global
// illumination is ultra (their records grow with its finer tiles): at 1440p
// and above. Executed in parts while it is ultra or its level is not known
// (VICIOUS_SPLIT_GI_ULTRA, on unless 0); below ultra every one stays under
// PART at the largest render the layer gives. By hash, in order.
constexpr std::string_view OVER_GI_ULTRA[] = {
    "0873f80dd84a3c5c",  // CS_RaytraceShadows_Mixed: 116,177 at 2160p
    "09a73f5bcb3ee2e8",  // CS_RayBudgeting_Fill: 80,172 at 2160p
    "4031c6c05fa7ec48",  // CS_TemporalResolveOpaque_FrameStatistics: 80,172 at 2160p
    "f41afb810c1e29c6",  // CS_GenerateShaderBins_Tiled: 66,360 at 1440p, 160,344 at 2160p
};

bool split_gi_ultra_on() {
    static const bool on = [] {
        const std::string v = env("VICIOUS_SPLIT_GI_ULTRA");
        const bool set = v != "0" && v != "off";
        logf(Level::Info, TARGET,
             "indirect: seven ray-traced lighting programs whose records pass 65,535 groups at global illumination "
             "ultra are executed in parts while it is ultra (VICIOUS_SPLIT_GI_ULTRA) on={}",
             set);
        return set;
    }();
    return on;
}

// Whether the records that grow with ultra's finer tiles are bounded for them.
bool gi_ultra_now() {
    if (!split_gi_ultra_on()) return false;
    const int32_t gi = vicious_hle_options_gi_level();
    return gi < 0 || gi >= 3;
}

#ifdef VICIOUS_DIAGNOSTICS
// Why an indirect dispatch of a program with a group base is executed as
// the title made it (`Bound`, in its order).
constexpr int32_t BOUND_CPU = 0, BOUND_WRITER = 1, BOUND_SCREEN = 2, BOUND_UNREAD = 3;

// The programs whose record's bound is read, by hash, in order.
struct Bounded {
    std::string_view hash;
    int32_t bound;
};
constexpr Bounded BOUNDED[] = {
    {"0184869d6e47e5fa", BOUND_WRITER},  // Gather_Classified_8
    {"037ba4fa5aecbf89", BOUND_WRITER},  // Gather_Classified_15
    {"06796b9a23b4a7b1", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified13
    {"0a4eca09cad151c0", BOUND_WRITER},  // Gather_Classified_31
    {"0d6e8ac93ccea91b", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified6
    {"13f18b271bfdaca6", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified28
    {"1ac5f63486c4698b", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified30
    {"20ab5ea44cad8dca", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified3
    {"26cf79a814c4a7c8", BOUND_WRITER},  // Gather_Classified_25
    {"2854b7f2e22168ed", BOUND_SCREEN},  // NearPlaneTileClassificationSingleRender_UseEarlyOut
    {"2862e80ae0bfbd1f", BOUND_WRITER},  // Gather_Classified_5
    {"2d1a812e23c2b70f", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified11
    {"2dc1a06791036e46", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified8
    {"374e035a642e7955", BOUND_SCREEN},  // NearPlaneTileClassificationSingleRender_BoundsCheck_UseEarlyOut
    {"38c735dff962d023", BOUND_WRITER},  // Sweep
    {"3b471c122be79b3e", BOUND_CPU},  // BatchCullMeshlets
    {"481d8caa494c661c", BOUND_WRITER},  // Gather_Classified_22
    {"4a88a9732b2f30c4", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified10
    {"4c97c2ac777ebc3c", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified5
    {"4c9cd93d98b9347f", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified15
    {"4fed4bf6248dbea2", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified29
    {"542917a7b1af4dcd", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified21
    {"5b919f378a79b1a1", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified19
    {"5d31643ffcd84085", BOUND_WRITER},  // Gather_Classified_27
    {"5d6ccbb896943e8f", BOUND_SCREEN},  // NearPlaneTileClassificationSingleRender
    {"5e197ce95da2d6ad", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified22
    {"63381c3250b287fa", BOUND_SCREEN},  // SpatialFilter_Std
    {"6697dff15287e544", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified16
    {"6f47c21364591991", BOUND_SCREEN},  // NearPlaneTileClassificationSingleRender_BoundsCheck
    {"7398df71d31fc190", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified4
    {"756fa3f4e4b4e935", BOUND_WRITER},  // Gather_Classified_29
    {"764ca63daec9c616", BOUND_CPU},  // BatchCullMeshlets_ParaboloidShadows
    {"776d835da5ffa646", BOUND_WRITER},  // Gather_Classified_18
    {"782e8e19cfa21ce1", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified12
    {"7a071f906f98311b", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified20
    {"7c1419b5888b6d38", BOUND_WRITER},  // Gather_Classified_4
    {"7cd148448c6f5f5e", BOUND_SCREEN},  // ClearTileSingleRender
    {"84eafa50504bc9ef", BOUND_WRITER},  // Gather_Classified_16
    {"85f8e9aba7fde2a6", BOUND_WRITER},  // Gather_Classified_20
    {"87df99711607dd60", BOUND_WRITER},  // Gather_Classified_19
    {"8a7b68076089f7a8", BOUND_WRITER},  // Gather_Classified_17
    {"8bbcbda6008eaa37", BOUND_WRITER},  // Gather_Classified_2
    {"8d0899ce5fcf72a7", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified9
    {"90f66a7ce8cd6085", BOUND_WRITER},  // Gather_Classified_7
    {"9146291b38ea9ce1", BOUND_CPU},  // BatchCullInitArgs
    {"915ed81ea580a276", BOUND_WRITER},  // Gather_Classified_3
    {"919bafe017d59512", BOUND_WRITER},  // Gather_Classified_11
    {"95233550c259a69e", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified31
    {"962a7cfc5520cf4f", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified7
    {"982f3cccd5c04294", BOUND_WRITER},  // ReconstructRaymarchClassifiedNoAlpha
    {"9c15f00bc28065f6", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified0
    {"9c6637ef8c1f1d96", BOUND_WRITER},  // Gather_Classified_13
    {"a76402b7158613cf", BOUND_WRITER},  // Gather_Classified_23
    {"a9983f75e1e974a1", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified14
    {"aa1b3f9d32f16240", BOUND_SCREEN},  // FillTileSingleRender
    {"ab8bd5a9904baf76", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified2
    {"b3077d23eaff71b8", BOUND_WRITER},  // Gather_Classified_14
    {"b461734931c923ed", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified18
    {"b4939788e50c1ed7", BOUND_WRITER},  // Gather_Classified_12
    {"b90ad53ea8b086b0", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified26
    {"bba90b2f0ff2eada", BOUND_WRITER},  // Gather_Classified_9
    {"bc6ca78d5425c179", BOUND_WRITER},  // Gather_Classified_1
    {"c33149466b5352ed", BOUND_WRITER},  // Gather_Classified_28
    {"c5c4a7e31b5aa399", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified27
    {"c7feccae4e01e454", BOUND_WRITER},  // Gather_Classified_0
    {"ce30cb330ef34306", BOUND_WRITER},  // Gather_Classified_10
    {"d1934235b4c1a802", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified17
    {"d6328cc01ebc6026", BOUND_SCREEN},  // FillTileSingleRender_BoundsCheck
    {"d650520811a54b13", BOUND_SCREEN},  // ClearTileSingleRender_BoundsCheck
    {"d9978c76c746d809", BOUND_WRITER},  // ReconstructRaymarchClassifiedFull
    {"dafaedf3b3cf3c09", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified1
    {"db18772fff8e2c62", BOUND_WRITER},  // Gather_Classified_21
    {"dd1a1a8167ae636e", BOUND_WRITER},  // Gather_Classified_24
    {"df3aef23e6df0b24", BOUND_WRITER},  // Gather_Classified_6
    {"e1efefa86dc88889", BOUND_WRITER},  // ComputeTimestep
    {"e5008781a83e9e6d", BOUND_WRITER},  // Gather_Classified_26
    {"e510f34f4e2abadb", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified23
    {"e71c92f2a86c8760", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified24
    {"e8dae012dd07a9ba", BOUND_CPU},  // BatchCullMeshlets_ParaboloidShadows_Prev
    {"ede59e0c382bd4d9", BOUND_WRITER},  // Gather_Classified_30
    {"fb251bdc3c450bd3", BOUND_WRITER},  // GatherRaymarchedLocalLightsClassified25
    {"fc5e66f8f873d3bb", BOUND_CPU},  // BatchCullMeshlets_Prev
    {"ff6fdf23ce0b9048", BOUND_SCREEN},  // SpatialFilter
};
#endif

// Records asked of the clamp: from `at` bytes into `src`, `stride` bytes
// apart, bounded by the count at `count_at` of `count` if there is one;
// `parts` as in the source above.
struct Asked {
    ID3D12Resource* src;
    uint64_t at;
    uint32_t stride, records, parts;
    ID3D12Resource* count = nullptr;
    uint64_t count_at = 0;
};

// The clamp's roots and one run of it; `notes`: the check's words.
void run(ID3D12GraphicsCommandList* l, const Clamp& c, const Asked& a, uint64_t dst, [[maybe_unused]] uint64_t notes,
         uint32_t last) {
    const uint64_t src = a.src->GetGPUVirtualAddress() + a.at;
    const uint32_t constants[4] = {a.parts, a.stride / 4, a.records, last};
    // An open list; our root signature and pipeline; live buffers, which
    // stay in the common state: reads are by promotion, and the scratch is
    // written there as the host copies are.
    l->SetComputeRootSignature(c.root.get());
    pipeline::set_pipeline(l, c.pso.get(), CLAMP_SET);
    l->SetComputeRoot32BitConstants(0, 4, constants, 0);
    l->SetComputeRootShaderResourceView(1, src);
    l->SetComputeRootShaderResourceView(2, a.count ? a.count->GetGPUVirtualAddress() + a.count_at : src);
    l->SetComputeRootUnorderedAccessView(3, dst);
#ifdef VICIOUS_DIAGNOSTICS
    l->SetComputeRootUnorderedAccessView(4, notes);
#endif
    l->Dispatch((a.records + 63) / 64, 1, 1);
}

// The clamp of `a` into `bytes` of `list`'s scratch buffer that no earlier
// one of the recording wrote: the buffer (a reference of the caller's) and
// where in it. The scratch stays common, nothing orders our write after
// earlier work (the title's barrier, widened, orders the record it reads),
// and one global barrier orders it before the fetch.
bool clamp_into_scratch(const HostList& list, const Asked& a, uint64_t bytes, Com<ID3D12Resource>& dst, uint64_t& at) {
    const Clamp* c = clamp();
    if (!c) return false;
    void* buffer = nullptr;
    if (vicious_gpu_hostlist_indirect_slot(list.host, bytes, &buffer, &at) == 0) return false;
    dst = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(buffer));
    if (a.records == 0) return true;
#ifdef VICIOUS_DIAGNOSTICS
    // Diagnostics: counted.
    mirror::copystat_add(mirror::CopyStat::IndirectBounded, 1);
#endif
    const uint64_t to = dst->GetGPUVirtualAddress() + at;
    run(list.list, *c, a, to, to, a.count ? 1 : 0);
    barriers_wait(list, Wait::ClampAfter);
    return true;
}

}  // namespace

// The least parts bound_split makes of a dispatch (indirect_parts), and the
// bytes between them.
constexpr uint64_t PARTS_LEAST = 2;
constexpr uint64_t PART_BYTES = 12;
// The records one clamp of a rectangle draw takes (one group's threads), and
// the bytes of a tile of a reserved buffer.
constexpr uint32_t SIX_WINDOW = 64;
constexpr uint64_t TILE = 64 << 10;

// The clamp's pipeline: one of our own that any run can make, for what the
// host says of itself in a pipeline's cached blob (borrowed), or null.
ID3D12PipelineState* indirect_own_pipeline() {
    const Clamp* c = clamp();
    return c ? c->pso.get() : nullptr;
}

// The parts a dispatch of OVER is executed in: enough for the most groups one
// of them asks for at the title's output size (the final gather of indirect
// light, 8 for each 16x16 tile: 115,200 at 2560x1440, 259,200 at 3840x2160;
// at ultra the screen probes' rays). The output size not known: enough for
// 3840x2160.
uint32_t indirect_parts() {
    const uint64_t most = groups_at_output(16, gi_ultra_now() ? PROBE_RAYS_ULTRA : 8);
    return uint32_t(std::max((most + PART - 1) / PART, PARTS_LEAST));
}

// Records, in `list`, the non-destructive clamp of the record at `src` of
// one dispatch that a program with a group base runs
// (`translator::emit::USER_GROUP_BASE`), one of OVER, into a
// device-local scratch buffer: `parts` records follow each
// other in the scratch buffer, of which the first has the first PART groups
// in x and the next the ones after (empty if there are none). The console
// runs 115,200 groups in one dispatch (the title's final gather of indirect
// light: 8 for each 16x16 tile of 2560x1440); clamped to what the host
// runs, the tiles at the bottom of the screen kept what they showed before.
// The scratch buffer (a reference of the caller's), and where in it the
// records are.
bool indirect_bound_split(const HostList& list, ID3D12Resource* src, uint64_t src_offset, uint32_t parts,
                          Com<ID3D12Resource>& dst, uint64_t& at) {
    if (!bytes_of(12, 12, 1, src_offset, 0)) return false;
    return clamp_into_scratch(list, Asked{src, src_offset, 12, 1, parts}, uint64_t(parts) * PART_BYTES, dst, at);
}

// Records, in `list`, the copy of `records` draw records `stride` bytes
// apart at `src` (and the count at `count`, if the title gives one) into a
// device-local scratch buffer, each one's vertex count
// and first vertex made six vertices for each three of the title's:
// rectangles a pipeline draws without the geometry stage, its vertex
// replacement making each from six triangle-list vertices
// (`shader_replace::rects_six`). The title's records are left as
// they are. The scratch buffer, and where in it the records are.
//
// A frame draws some 170 single records of this kind, a few hundred bytes
// apart in one buffer, between two of the title's barriers that order
// records. The clamp's one group takes SIX_WINDOW records in the time it
// takes one, so it is given those around the record asked for too, and the
// list keeps where they went until the title orders records again
// (`vicious_gpu_hostlist_six_forget`): without its order no record it
// writes from there on is one a draw may read. A record of the window
// nothing wrote yet is never drawn from it. The window stays in the 64 KiB
// of the buffer the record is in, which the record's own bytes are mapped
// in. What the CPU wrote of a later draw's record is in the buffer before
// the list runs (`shadow_refresh`).
//
// 0: not made; 1: a clamp was recorded; 2: made by an earlier one.
int32_t indirect_six_rects(const HostList& list, ID3D12Resource* src, uint64_t src_offset, uint32_t stride,
                        uint32_t records, ID3D12Resource* count, uint64_t count_offset, Com<ID3D12Resource>& dst,
                        uint64_t& at) {
    std::optional<uint64_t> bytes = bytes_of(16, stride, records, src_offset, count ? count_offset : 0);
    if (!bytes) return 0;
    const bool window = records == 1 && !count;
    if (window) {
        void* made = nullptr;
        if (vicious_gpu_hostlist_six_at(list.host, src, src_offset, stride, &made, &at) != 0) {
            dst = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(made));
            return 2;
        }
    }
    uint64_t first = src_offset, back = 0;
    if (window) {
        const uint64_t start = src_offset / TILE * TILE;
        const uint64_t end = std::min<uint64_t>(start + TILE, src->GetDesc().Width);
        back = std::min<uint64_t>((src_offset - start) / stride, SIX_WINDOW / 2) * stride;
        first = src_offset - back;
        if (end > first) records = uint32_t(std::clamp<uint64_t>((end - first) / stride, back / stride + 1, SIX_WINDOW));
        *bytes = uint64_t(stride) * records;
    }
    if (!clamp_into_scratch(list, Asked{src, first, stride, records, 0, count, count_offset}, *bytes, dst, at)) return 0;
    if (window) vicious_gpu_hostlist_six_made(list.host, src, first, *bytes, stride, dst.get(), at);
    at += back;
    return 1;
}

// The place of program `hash` among those whose records may ask for more
// groups than PART: from 1 in OVER, from GI_PLACE in OVER_GI_ULTRA; 0: every
// other program, whose dispatches are executed as the title made them.
constexpr uint32_t GI_PLACE = 128;
uint32_t indirect_place(std::string_view hash) {
    for (size_t i = 0; i < std::size(OVER); i++)
        if (OVER[i].hash == hash) return uint32_t(i) + 1;
    for (size_t i = 0; i < std::size(OVER_GI_ULTRA); i++)
        if (OVER_GI_ULTRA[i] == hash) return GI_PLACE + uint32_t(i);
    return 0;
}

// Whether a program at `place` is executed in parts: its record can pass
// PART at the output size and the lighting level set now, and the card does
// not run such a record whole.
bool indirect_in_parts(uint32_t place) {
    if (place == 0 || runs_wide()) return false;
    if (place >= GI_PLACE) return gi_ultra_now();
    const Over& over = OVER[place - 1];
    const uint32_t per = over.ultra != 0 && gi_ultra_now() ? over.ultra : over.per;
    return over.tile == 0 || groups_at_output(over.tile, per) > PART;
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: in `list`, before the execution of the record at `src` of a
// program executed as made, one group of the clamp's pipeline that
// reads the record and notes in the list's words (`HostList::check_words`)
// whether a dimension passes PART and the largest x. It writes no record:
// no barrier after it. The title's barrier that orders the clamp's read of
// a record (barriers.cpp's Read::widen) orders it. Replaces the list's
// compute root signature and pipeline (callers bind theirs after). False,
// with nothing recorded, if the record or the clamp is not there.
// Nor where the card runs any record whole: there is nothing to look for.
bool indirect_record_check(const HostList& list, ID3D12Resource* src, uint64_t src_offset, uint32_t tag) {
    if (runs_wide()) return false;
    if (!bytes_of(12, 12, 1, src_offset, 0)) return false;
    const Clamp* c = clamp();
    uint64_t words = 0;
    if (!c || vicious_gpu_hostlist_check_words(list.host, &words) == 0) return false;
    list.note_op("check (ours, the group counts of a record executed as made by its count's bound)");
    run(list.list, *c, Asked{src, src_offset, 12, 1, CHECK}, words, words, tag);
    return true;
}
#endif

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

extern "C" {

// The pipeline's blob check (gpupipeline.h): the clamp's pipeline, borrowed.
void* vicious_gpu_indirect_own_pipeline(void) { return indirect_own_pipeline(); }

uint32_t vicious_gpu_indirect_parts(void) { return indirect_parts(); }

int32_t vicious_gpu_indirect_bound_split(const vicious_gpu_host_list* list, void* src, uint64_t offset, uint32_t parts,
                                         void** dst, uint64_t* at) {
    vicious::gpu::resource::Com<ID3D12Resource> out;
    uint64_t place = 0;
    if (!indirect_bound_split(HostList::of(list), static_cast<ID3D12Resource*>(src), offset, parts, out, place)) return 0;
    *dst = out.detach();
    *at = place;
    return 1;
}

int32_t vicious_gpu_indirect_six_rects(const vicious_gpu_host_list* list, void* src, uint64_t offset, uint32_t stride,
                                       uint32_t records, void* count, uint64_t count_offset, void** dst,
                                       uint64_t* at) {
    vicious::gpu::resource::Com<ID3D12Resource> out;
    uint64_t place = 0;
    const int32_t made = indirect_six_rects(HostList::of(list), static_cast<ID3D12Resource*>(src), offset, stride,
                                            records, static_cast<ID3D12Resource*>(count), count_offset, out, place);
    if (made == 0) return 0;
    *dst = out.detach();
    *at = place;
    return made;
}

uint32_t vicious_gpu_indirect_place(const char* hash, size_t len) { return indirect_place({hash, len}); }

int32_t vicious_gpu_indirect_in_parts(uint32_t place) { return indirect_in_parts(place) ? 1 : 0; }

int32_t vicious_gpu_indirect_bounded(const char* hash, size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    const std::string_view name{hash, len};
    if (indirect_place(name) != 0) return BOUND_SCREEN;
    const auto it = std::lower_bound(std::begin(BOUNDED), std::end(BOUNDED), name,
                                     [](const Bounded& b, std::string_view h) { return b.hash < h; });
    return it != std::end(BOUNDED) && it->hash == name ? it->bound : BOUND_UNREAD;
#else
    (void)hash, (void)len;
    return 0;
#endif
}

int32_t vicious_gpu_indirect_record_check(const vicious_gpu_host_list* list, void* src, uint64_t offset,
                                          uint32_t tag) {
#ifdef VICIOUS_DIAGNOSTICS
    return indirect_record_check(HostList::of(list), static_cast<ID3D12Resource*>(src), offset, tag) ? 1 : 0;
#else
    (void)list;
    (void)src;
    (void)offset;
    (void)tag;
    return 0;
#endif
}

// The clamp made, and the card asked about wide records, before a list needs
// either.
void vicious_gpu_indirect_programs(void) {
    clamp();
    runs_wide();
}

}  // extern "C"
