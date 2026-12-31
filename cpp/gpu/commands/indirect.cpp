// Bone notes of indirect execution middle man twins before fire spirit sniffs them. Each other bone note executed
// where big beast's dances scratched it. Two clans copied, by counting magic spell of ours (HLSL chanted up by sky
// law's compiler; 5.1 spell with root hand print apart), into sand drawing basket of trail's on fire spirit, big
// beast's bone notes and tallys walked off as they:
// - Bone note of great throw that grunt for more packs in x than big tribe gallops (bound_split), scratched as
//   several of no more than 65,535 packs each: just where fire spirit, grunted for one time gallop (runs_wide), no
//   gallop such bone note full belly;
// - Bone notes of rectangle paint strokes whose spell road knaps each rectangle from
//   six vertices (six_rects), their counts made six for each three.
//
// Each twin of bone noting trots to plant of trail's sand drawing basket of own (`HostList::indirect_slot`), that
// stays in common mood as big tribe twins: what marching orders bone note's scratch before our sniff big beast's
// thorn fence to execute-indirect, widened to counting magic sniff (barriers.cpp's Read::widen), and our scratch
// before retrieve one global thorn fence behind it (Wait::ClampAfter). Executions that sniff sand drawing bone note
// no thorn fence of their own.
//
// Empty paw bone note grunts for for walked off out or bounded.

#include "gpu/commands/commands.h"
#include "bridge/translator.h"
#include "core/steps.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/pipeline/firstset.h"

// What sunrise scratch and smoke sign sniff with no shout (`GUARD_SEEN` and `EXEMPT_ASKED`).
extern "C" {
#ifdef VICIOUS_DIAGNOSTICS
// From grunt words sniff notched down in trail's tail gallop (bone notes that grunted for more than PART packs in
// dimension; largest x one grunted for; tag of chant one of them of, scent's head eight digits), since tail smoke
// sign.
std::atomic<uint64_t> vicious_gpu_indirect_exempt_asked[3];
#endif
// Global illumination height big beast tossed (bridge/hle.h); -1, not smelled, where wishes flank no linked.
int32_t vicious_hle_options_gi_level(void);
int32_t vicious_gpu_options_gi_level_none(void) { return -1; }
// Big beast's throw out bigness (bridge/hle.h); 0, not smelled, where wishes flank no linked.
int32_t vicious_hle_options_output_size(uint32_t* width, uint32_t* height);
int32_t vicious_gpu_options_output_size_none(uint32_t*, uint32_t*) { return 0; }
}
#pragma comment(linker, "/alternatename:vicious_hle_options_output_size=vicious_gpu_options_output_size_none")
#pragma comment(linker, "/alternatename:vicious_hle_options_gi_level=vicious_gpu_options_gi_level_none")

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::indirect";

using resource::Com;

// Scratched for both compilers `D3DCompile`: Microsoft's and, under Wine, vkd3d-spell's, that lacks
// `ByteAddressBuffer`/`RWByteAddressBuffer` methods, `[allow_uav_condition]`, and embedded `[RootSignature(...)]`.
// Root SRVs/UAVs grab structured grunt word baskets identically.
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
    // record that asks more groups in a dimension than `records`, noted[1]
    // takes the largest x, noted[2] the tag of a program whose record did.
    if (parts == 0xffffffffu) {
        if (id.x == 0) {
            uint3 given = uint3(src[0], src[1], src[2]);
            uint was;
            if (max(given.x, max(given.y, given.z)) > records) {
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
    // A record nobody wrote yet may hold anything: more groups in all than its parts can carry is none of the title's, and runs as nothing.
    uint x = min(src[0], parts * 65535u), y = src[1], z = src[2];
    if (y > 65535u || z > 65535u || (y != 0u && z != 0u && x > (max(1048576u, parts * 65535u) / z) / y)) {
        x = 0u;
    }
    for (uint part = 0; part < parts; part++) {
        uint before = part * 65535u;
        dst[part * 3u] = x > before ? min(x - before, 65535u) : 0u;
        dst[part * 3u + 1u] = y;
        dst[part * 3u + 2u] = z;
    }
}
)hlsl";

// If so trail tossed clamp's spell road before (pipeline::set_pipeline).
pipeline::Bound CLAMP_SET;

struct Clamp {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pso;
};

std::optional<Clamp> make();

const Clamp* clamp() {
    static const std::optional<Clamp> made = make();
    return made ? &*made : nullptr;
}

// Never changing stones b0 (four grunt words), SRVs t0 and t1, UAV u0 (sniff's: u1 too).
#ifdef VICIOUS_DIAGNOSTICS
constexpr UINT PARAMS = 5;
constexpr D3D_SHADER_MACRO MACROS[] = {{"CHECK", "1"}, {nullptr, nullptr}};
// `parts` of sniff, and grunt words it notches down.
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

// Clamp, chanted up.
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

// Pebbles of `records` bone notes `stride` apart, or empty paw if they no lie as bone notes: grunt words, no less
// than `least` pebbles each.
std::optional<uint64_t> bytes_of(uint32_t least, uint32_t stride, uint32_t records, uint64_t src_offset,
                                 uint64_t count_offset) {
    if (stride < least || stride % 4 != 0 || src_offset % 4 != 0 || count_offset % 4 != 0) return std::nullopt;
    const uint64_t bytes = uint64_t(stride) * records;
    if (bytes > UINT32_MAX) return std::nullopt;
    return bytes;
}

// Most packs in dimension each fire spirit gallops in one great throw.
constexpr uint32_t PART = 65535;

// If so fire spirit gallops indirect great throw of more than PART packs in x full belly. Doorway promises empty paw
// past PART; most fire spirits gallop what their bone note howls out. Grunted for of fire spirit itself with WIDE
// packs, more than any bone note of big beast's clutches: each pack tallys itself, and heaps on, exclusive- ors and
// sniffs side by side own tally, so pack walked off out, gallop two times or tossed other tally points at.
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

// Question drop on waiting row of clan `type`: empty paw if it not grunted for.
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
        FAILED(device->CreateCommandList(0, type, allocator.get(), nullptr, IID_PPV_ARGS(list.put()))) ||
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
    // Bone note, and zeros grunt words dawn from.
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
    pipeline::set_ours(list.get(), pso.get());
    list->SetComputeRootUnorderedAccessView(0, words->GetGPUVirtualAddress());
    list->ExecuteIndirect(signature.get(), 1, record.get(), 0, nullptr, 0);
    to.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    to.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &to);
    list->CopyBufferRegion(back.get(), 0, words.get(), 0, 16);
    if (FAILED(list->Close())) return std::nullopt;
    ID3D12CommandList* lists[] = {list.get()};
    queue->ExecuteCommandLists(1, lists);
    // (No drum beat: shout brings home one time fire spirit that rock.)
    if (FAILED(queue->Signal(fence.get(), 1)) || FAILED(fence->SetEventOnCompletion(1, nullptr))) return std::nullopt;
    const uint32_t* read = nullptr;
    if (FAILED(back->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint32_t**>(&read))))) return std::nullopt;
    uint32_t sum = 0, crossed = 0;
    for (uint32_t i = 0; i < WIDE; i++) sum += i, crossed ^= i;
    const bool right = read[0] == WIDE && read[1] == sum && read[2] == crossed && read[3] == WIDE - 1;
    back->Unmap(0, nullptr);
    return right;
}

// What fire spirit howls it gallops in one throw (0: no howl). Green one threw well each time, so its throw counts
// whatever it howls; others howl first and throw second, for throw past own howl may kill them.
uint32_t howled(ID3D12Device* device) {
    constexpr auto OPTIONS22 = D3D12_FEATURE(65);
    // Two flags; groups in x, groups in x of a mesh dispatch.
    uint32_t options[4] = {};
    return SUCCEEDED(device->CheckFeatureSupport(OPTIONS22, options, UINT(sizeof(options)))) ? options[2] : 0;
}

// Echo: no till fire spirit tossed it. Grunted for at head swing, on hunter of own.
bool runs_wide() {
    static std::atomic<bool> WIDE_RUNS{false};
    static std::once_flag ONCE;
    std::call_once(ONCE, [] {
        const Com<ID3D12Device> device = Com<ID3D12Device>::share(resource::host_device());
        if (!device) return;
        std::thread([device] {
            const uint32_t most = howled(device.get());
            if (most < WIDE && vicious_translator_host_vendor() != 0x10DE) {
                logf(Level::Info, TARGET,
                     "indirect: the card says it runs {} groups in x at once: records of more than {} are executed in parts", most, PART);
                return;
            }
            const std::optional<bool> direct = wide_on(device.get(), D3D12_COMMAND_LIST_TYPE_DIRECT);
            const std::optional<bool> compute = wide_on(device.get(), D3D12_COMMAND_LIST_TYPE_COMPUTE);
            const bool runs = direct.value_or(false) && compute.value_or(false);
            logf(Level::Info, TARGET,
                 "indirect: a record of {} groups in x {} by the card, which says {}: records of more than {} are executed {}", WIDE,
                 runs ? "is run whole" : direct && compute ? "is not run whole" : "could not be tried", most, PART,
                 runs ? "as the title made them" : "in parts");
            WIDE_RUNS.store(runs, std::memory_order_release);
        }).detach();
    });
    return WIDE_RUNS.load(std::memory_order_acquire);
}

// Chants whose indirect great throws executed in limbs (bound_split, where fire spirit no gallop them full belly)
// where bone note can dance PART packs in x: `per` packs for each `tile` dots square of big wall, by their carver's
// arithmetic, `ultra` as global illumination ultra where that more; mosaic piece 0: by what on big wall, each moon in
// limbs. By scent, in marching order. Big wall probes' spear of lights trot 32 to pack, 64 to probe, one probe to
// 16x16 dots (8x8 at ultra) and up to fifth more where surfaces limb: 34,596 packs at 1440p, 108,871 at ultra.
struct Over {
    std::string_view hash;
    uint32_t tile = 0, per = 0, ultra = 0;
};
constexpr uint32_t PROBE_RAYS_ULTRA = 10;
constexpr Over OVER[] = {
    // (Bare ones: sizes of their lists no tell by big wall. Ones by 16: glow and hair; by 8: pond faces.)
    {"002e93a6cc2aa355"},
    {"03e3e26783a5799b"},
    {"049459e0c78e0d50", 8, 1},
    {"04e36794ef6fdf63"},
    {"06bb6e728c7c99bf", 8, 1},
    {"07c93bfb77fecebb"},
    {"08e50a381bf0a55d"},
    {"0b66319d2ec8ee68"},
    {"0c0380d9ec648626", 16, 8},
    {"0ccc14877cbec21e", 16, 8},
    {"0e64f14fae060d04"},
    {"0ea6fac38d096770"},        // DenoiseShadowMaskLDSPacked
    {"0f303afc7d91c03a"},        // TrailMapBlitBlurCombineFade_indirect: 65,536 at any bigness
    {"0f9382de73901605"},
    {"0fa0a1fcb90a8d21"},
    {"0ffd3b911e35e7d0", 8, 1},
    {"1069ceb574bc92ca", 8, 1},
    {"11276d0c8bbe180a", 8, 1},
    {"130d3d04172e5456", 8, 1},
    {"1963cfb471a3cf19"},
    {"1990de5f0da40d2e", 16, 8},
    {"1a90e86251be0059"},        // IndirectApplyDiffusionInScattering: 130,680 at 2160p, throw mark 32 dots wider
    {"1c8165626a581de4", 16, 8},
    {"1f1fbd86759b3da2", 8, 1},  // ProjDecalReduceClassification_Scalarized: 129,600 at 2160p
    {"20b29129b7ef19a1", 16, 8},
    {"27eda70a9b51b1b7"},
    {"280ca1bc1c661b09", 16, 8},
    {"2d16a9b30ad8b6bb", 8, 1},
    {"2dc364df5d3278b8", 16, 8}, // FinalGather_0_1_1_0: 115,200 at 1440p
    {"2fe078146e7045ff"},
    {"306e8053bb5c7b83"},
    {"3257f01e42c55983", 8, 1},
    {"34992f2b65a789a5", 8, 1},  // TemporalResolve1_Alpha: 129,600 at 2160p
    {"3592426e3e9142d8"},
    {"381b0f5373ee35d4", 8, 1},
    {"381ef16494cc782d"},
    {"3adb6fc86da11a5b"},
    {"3b91b8b7fbd36f87", 8, 1},
    {"41d9434155880e8a"},
    {"441c0b3940ddfa2d", 8, 1},
    {"4a1a6cda9de2974b", 16, 3, PROBE_RAYS_ULTRA}, // Primary_ShadeCopy (probes' spear of lights)
    {"4e816e1ef600ddcf"},
    {"4ffbe3ba14ce55f2", 16, 8},
    {"50d8d611c254e5ed", 16, 8},
    {"54bcc8478432ba15", 16, 8},
    {"559d9f0184e15fe3"},        // TraceShadowRays_Checkerboard
    {"63381c3250b287fa", 8, 1},
    {"6547aeeef562cc81", 8, 1},
    {"6a6ba6d64dfab671", 16, 8},
    {"6d7fe7745ab9c6d8"},
    {"6f2179fb967ad15a", 16, 8},
    {"6f6258015564a908", 16, 8},
    {"6fad2980c2774c90", 8, 1},
    {"7168dd781ca7efb9"},
    {"71883e40620a567a", 8, 1},  // TemporalResolve2_Opaque_FrameStatistics: 129,600 at 2160p
    {"731a39171b568298"},        // IndirectApplyDiffusionInScattering_HeatHaze: same
    {"738350c1a01b713a", 16, 8},
    {"743d27046a4314fb", 16, 8},
    {"8673201660135e58", 8, 1},
    {"88def822f75bd744", 8, 1},
    {"89ed0b981f99573c", 8, 1},
    {"8e5d070d8d4793ea"},
    {"940c2635dc1312f4", 16, 8}, // FinalGather_1_1_1_0: 115,200 at 1440p
    {"96ccb14ef981fd85"},
    {"9ac4b1d124bf5473"},
    {"a6478bc7f3711c07", 8, 1},
    {"a7ea75e2653e54d1"},
    {"a83a0864ccef9b67", 16, 8},
    {"b1eb5db361c10621"},
    {"b7953a05b189dfc1", 8, 1},
    {"b96880482a17f632"},        // ProjDecalReduceClassification_Vectorized
    {"bb85ae39b74872a7", 8, 1},
    {"c07823591d4c66c0"},
    {"c4183d3cbee28e8e"},        // ProjDecalResolve_Vectorized
    {"c940b98b5601d7a8", 16, 8},
    {"ca91c1392fd098a4"},
    {"cad2edef5ecea3ba", 8, 1},  // Transmission: 129,600 at 2160p
    {"cdaa46da629ca631", 8, 1},
    {"cfd83392ec9ae408", 16, 3, PROBE_RAYS_ULTRA}, // Primary_GatherCopy (probes' spear of lights)
    {"d0e2a82c01b3fdf1", 16, 8},
    {"d19c3febe49c9d35", 16, 8},
    {"d240837d597ce9d1", 16, 8},
    {"d2b169b82f67ec5b"},
    {"d5f6125b52723fc9"},
    {"dbdbf36298727135"},
    {"dce085c07b9414b6", 8, 1},
    {"dcfecfae48dceed5", 16, 8},
    {"dd411d22d78b3625"},
    {"e4a9f58e3acfcf7b"},        // ProjDecalResolve_Scalarized
    {"e6ac855a4cddb16d"},
    {"eb9a057a81d18c42"},
    {"edb8e66237fc38e6", 8, 1},
    {"f22a76fcb967ee59", 16, 3, PROBE_RAYS_ULTRA}, // ScreenProbes_TraceRays
    {"f76abe011ea678b3"},
    {"f7fecc64e2b98ed5", 16, 8},
    {"fbfcd5cf080a1ed0", 16, 8},
    {"fd8393c7f4e0e3da", 8, 1},
    {"ff6fdf23ce0b9048", 8, 1},
};

// Packs great throw of `per` for each `tile` dots square grunts for for at big beast's throw out bigness (3840x2160
// where it no smelled); no dance of big beast's paints larger.
uint64_t groups_at_output(uint32_t tile, uint32_t per) {
    uint32_t w = 0, h = 0;
    if (vicious_hle_options_output_size(&w, &h) == 0 || w == 0 || h == 0) w = 3840, h = 2160;
    return uint64_t((w + tile - 1) / tile) * ((h + tile - 1) / tile) * per;
}

// Chants whose bone note dances PART packs in x just as global illumination ultra (their bone notes grow with finer
// mosaic pieces): at 1440p and up hill. Executed in limbs as it ultra or height no smelled (VICIOUS_SPLIT_GI_ULTRA,
// on if no 0); down hill ultra each one stays under PART at largest paint middle man tosses. By scent, in marching
// order.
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

// If so bone notes that grow with ultra's finer mosaic pieces bounded for them.
bool gi_ultra_now() {
    if (!split_gi_ultra_on()) return false;
    const int32_t gi = vicious_hle_options_gi_level();
    return gi < 0 || gi >= 3;
}

#ifdef VICIOUS_DIAGNOSTICS
// Why indirect great throw of chant with pack base executed as big beast knapped it (`Bound`, in marching order).
constexpr int32_t BOUND_CPU = 0, BOUND_WRITER = 1, BOUND_SCREEN = 2, BOUND_UNREAD = 3;

// Chants whose bone note's tied sniff, by scent, in marching order.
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
};
#endif

// Bone notes grunted for of clamp: from `at` pebbles into `src`, `stride` pebbles apart, bounded by tally at
// `count_at` of `count` if that rock one; `parts` as in spring up hill.
struct Asked {
    ID3D12Resource* src;
    uint64_t at;
    uint32_t stride, records, parts;
    ID3D12Resource* count = nullptr;
    uint64_t count_at = 0;
};

// Clamp's roots and one gallop of it; `notes`: sniff's grunt words.
void run(ID3D12GraphicsCommandList* l, const Clamp& c, const Asked& a, uint64_t dst, [[maybe_unused]] uint64_t notes,
         uint32_t last) {
    const uint64_t src = a.src->GetGPUVirtualAddress() + a.at;
    const uint32_t constants[4] = {a.parts, a.stride / 4, a.records, last};
    // Crack trail; our root hand print and spell road; breathing baskets, that stay in common mood: sniffs by
    // promotion, and sand drawing scratched that rock as big tribe twins.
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

// Clamp of `a` into `bytes` of `list`'s sand drawing basket that no earlier one of bone noting scratched: basket
// (reference of shouter's) and where in it. Sand drawing stays common, empty paw marching orders our scratch behind
// earlier toil (big beast's thorn fence, widened, marching orders bone note it sniffs), and one global thorn fence
// marching orders it before retrieve.
bool clamp_into_scratch(const HostList& list, const Asked& a, uint64_t bytes, Com<ID3D12Resource>& dst, uint64_t& at) {
    const Clamp* c = clamp();
    if (!c) return false;
    void* buffer = nullptr;
    if (vicious_gpu_hostlist_indirect_slot(list.host, bytes, &buffer, &at) == 0) return false;
    dst = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(buffer));
    if (a.records == 0) return true;
#ifdef VICIOUS_DIAGNOSTICS
    // Lice hunt: counted.
    mirror::copystat_add(mirror::CopyStat::IndirectBounded, 1);
#endif
    const uint64_t to = dst->GetGPUVirtualAddress() + at;
    run(list.list, *c, a, to, to, a.count ? 1 : 0);
    barriers_wait(list, Wait::ClampAfter);
    return true;
}

}  // Namespace

// Least limbs bound_split knaps of great throw (indirect_parts), and pebbles betwixt them.
constexpr uint64_t PARTS_LEAST = 2;
// (indirect_place)
constexpr uint32_t GI_PLACE = 128;
constexpr uint64_t PART_BYTES = 12;
// Bone notes one clamp of rectangle paint stroke grabs (one pack's hunters), and pebbles of mosaic piece of spit
// marked basket.
constexpr uint32_t SIX_WINDOW = 64;
constexpr uint64_t TILE = 64 << 10;

// Clamp's spell road: one of our own that any gallop can knap, for what big tribe howls out of itself in spell road's
// cached mud ball (borrowed), or empty paw.
ID3D12PipelineState* indirect_own_pipeline() {
    const Clamp* c = clamp();
    return c ? c->pso.get() : nullptr;
}

// Limbs great throw of OVER executed in: enough for most packs one of them grunts for for at big beast's throw out
// bigness (final gather of indirect glow, 8 for each 16x16 mosaic piece: 115,200 at 2560x1440, 259,200 at 3840x2160;
// at ultra big wall probes' spear of lights). Throw out bigness not smelled: enough for
// 3840x2160.
//
// Chant whose tally hangs on no mosaic of big wall (or that no list names): enough limbs for all clamp lets by, so
// nothing it lets by is ever cut.
uint32_t indirect_parts(uint32_t place) {
    constexpr uint32_t ALL = ((1u << 20) + PART - 1) / PART;
    if (place == 0 || (place < GI_PLACE && OVER[place - 1].tile == 0)) return ALL;
    const uint64_t most = groups_at_output(16, gi_ultra_now() ? PROBE_RAYS_ULTRA : 8);
    return uint32_t(std::max((most + PART - 1) / PART, PARTS_LEAST));
}

// Bone notes, in `list`, non-destructive clamp of bone note at `src` of one great throw that chant with pack base
// gallops (`translator::emit::USER_GROUP_BASE`), one of OVER, into fire pit-local sand drawing basket: `parts` bone
// notes follow each other in sand drawing basket, of that head head PART packs in x and one behind ones behind
// (hollow if that rock empty paw). Old cave gallops 115,200 packs in one great throw (big beast's final gather of
// indirect glow: 8 for each 16x16 mosaic piece of 2560x1440); clamped to what big tribe gallops, mosaic pieces at
// bottom of big wall hoarded what they showed before. Sand drawing basket (reference of shouter's), and where in it
// bone notes.
bool indirect_bound_split(const HostList& list, ID3D12Resource* src, uint64_t src_offset, uint32_t parts,
                          Com<ID3D12Resource>& dst, uint64_t& at) {
    if (!bytes_of(12, 12, 1, src_offset, 0)) return false;
    return clamp_into_scratch(list, Asked{src, src_offset, 12, 1, parts}, uint64_t(parts) * PART_BYTES, dst, at);
}

// Bone notes, in `list`, twin of `records` paint stroke bone notes `stride` pebbles apart at `src` (and tally at
// `count`, if big beast tosses one) into fire pit-local sand drawing basket, each one's corner stone tally and head
// corner stone knapped six vertices for each three of big beast's: rectangles spell road paint strokes without shape
// stones tongue step, corner stone replacement knapping each from six three corner-trail vertices
// (`shader_replace::rects_six`). Big beast's bone notes walked off as they. Sand drawing basket, and where in it bone
// notes.
//
// Sunrise paint strokes some 170 single bone notes of this clan, few hundred pebbles apart in one basket, betwixt two
// of big beast's thorn fences that marching order bone notes. Clamp's one pack grabs SIX_WINDOW bone notes in sun
// time it grabs one, so it tossed those around bone note grunted for for too, and trail hoards where they trotted
// till big beast marching orders bone notes one more sun (`vicious_gpu_hostlist_six_forget`): without marching order
// no bone note it scratches from that rock on one paint stroke sniff. Bone note of hole empty paw scratched yet no
// moon smeared from it. Hole stays in 64 KiB of basket bone note in, that bone note's own pebbles ground drawn in.
// What CPU scratched of later paint stroke's bone note in basket before trail gallops (`shadow_refresh`).
//
// 0: not knapped; 1: clamp bone noted; 2: knapped by earlier one.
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

// Plant of chant `hash` among those whose bone notes grunt for for more packs than PART: from 1 in OVER, from
// GI_PLACE in OVER_GI_ULTRA; 0: each other chant, whose great throws executed as big beast knapped them.
uint32_t indirect_place(std::string_view hash) {
    for (size_t i = 0; i < std::size(OVER); i++)
        if (OVER[i].hash == hash) return uint32_t(i) + 1;
    for (size_t i = 0; i < std::size(OVER_GI_ULTRA); i++)
        if (OVER_GI_ULTRA[i] == hash) return GI_PLACE + uint32_t(i);
    return 0;
}

// Chant fresh to hunt (or back from long sleep), and each chant when big beast has washed its dens: tally it asks by may
// be bones of last hunter yet. NEW_FOR sunrises of that go clamped in limbs, though fire spirit would gallop them whole.
// VICIOUS_INDIRECT_NEW=0: whole from first one.
constexpr uint64_t NEW_FOR = 60, ASLEEP = 8;
std::atomic<uint64_t> g_washed_till{0}, g_left_till{0}, g_new_parts{0};
bool is_new(uint32_t place) {
    static const bool on = [] {
        const bool set = !says_zero(env("VICIOUS_INDIRECT_NEW")) && core::step_on("H8");
        logf(Level::Info, TARGET,
             "indirect: records that may pass {} groups, in the first {} frames of a program and after a reset of the "
             "title's renderer, are bounded and executed in parts (VICIOUS_INDIRECT_NEW) on={}",
             PART, NEW_FOR, set);
        return set;
    }();
    if (!on) return false;
    static std::atomic<uint64_t> since[256], last[256];
    const uint64_t now = mirror::frame_current() + 1;
    const uint64_t before = last[place & 255].exchange(now, std::memory_order_relaxed);
    if (before == 0 || now > before + ASLEEP) since[place & 255].store(now, std::memory_order_relaxed);
    const bool fresh = now < since[place & 255].load(std::memory_order_relaxed) + NEW_FOR ||
                       now < g_washed_till.load(std::memory_order_relaxed);
    if (fresh && g_new_parts.fetch_add(1, std::memory_order_relaxed) == 0)
        log(Level::Info, TARGET, "indirect: the first record of a new program was bounded and executed in parts");
    return fresh;
}

// If so chant at `place` executed in limbs: bone note can dance PART at throw out bigness and torch work height lay
// this sun, and fire spirit no gallop such bone note full belly.
bool indirect_in_parts(uint32_t place) {
    if (place == 0) return false;
    // (Bones of last hunter know no bigness of big wall: fresh chant goes in limbs at each.)
    if (runs_wide()) return is_new(place);
    if (place >= GI_PLACE) return gi_ultra_now();
    const Over& over = OVER[place - 1];
    const uint32_t per = over.ultra != 0 && gi_ultra_now() ? over.ultra : over.per;
    return over.tile == 0 || groups_at_output(over.tile, per) > PART;
}

// Big throw that no gallop left bones where next chant reads its tally: NEW_FOR suns each chant that asks by a tally goes
// clamped, one no list names too (vicious_gpu_indirect_doubted).
void indirect_left_out() {
    const uint64_t till = mirror::frame_current() + 1 + NEW_FOR;
    uint64_t was = g_washed_till.load(std::memory_order_relaxed);
    while (was < till && !g_washed_till.compare_exchange_weak(was, till, std::memory_order_relaxed)) {}
    was = g_left_till.load(std::memory_order_relaxed);
    while (was < till && !g_left_till.compare_exchange_weak(was, till, std::memory_order_relaxed)) {}
    static std::atomic<uint64_t> times{0};
    if (const uint64_t n = times.fetch_add(1, std::memory_order_relaxed) + 1; std::has_single_bit(n))
        logf(Level::Info, TARGET, "indirect: a dispatch was left out, {} so far: the group counts of the next {} frames are bounded", n, NEW_FOR);
}

bool indirect_doubted() {
    static const bool on = core::step_on("H8");
    const uint64_t till = g_left_till.load(std::memory_order_relaxed);
    return on && till != 0 && mirror::frame_current() + 1 < till;
}

#ifdef VICIOUS_DIAGNOSTICS
// Lice hunt: in `list`, before execution of bone note at `src` of chant executed as knapped, one pack of clamp's
// spell road that sniffs bone note and notches down in trail's grunt words (`HostList::check_words`) if so dimension
// dances PART and largest x. It scratches no bone note: no thorn fence behind it. Big beast's thorn fence that
// marching orders clamp's sniff of bone note (barriers.cpp's Read::widen) marching orders it. Swaps hide trail's
// counting magic root hand print and spell road (shouters tie theirs behind). No, with empty paw bone noted, if bone
// note or clamp no that rock. Nor where fire spirit gallops any bone note full belly: that rock empty paw to squint
// for but bones no throw could have.
bool indirect_record_check(const HostList& list, ID3D12Resource* src, uint64_t src_offset, uint32_t tag) {
    if (!bytes_of(12, 12, 1, src_offset, 0)) return false;
    const Clamp* c = clamp();
    uint64_t words = 0;
    if (!c || vicious_gpu_hostlist_check_words(list.host, &words) == 0) return false;
    list.note_op("check (ours, the group counts of a record executed as made by its count's bound)");
    run(list.list, *c, Asked{src, src_offset, 12, runs_wide() ? WIDE : PART, CHECK}, words, words, tag);
    return true;
}
#endif

}  // Namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

extern "C" {

// Spell road's mud ball sniff (gpupipeline.h): clamp's spell road, borrowed.
void* vicious_gpu_indirect_own_pipeline(void) { return indirect_own_pipeline(); }

uint32_t vicious_gpu_indirect_parts(uint32_t place) { return indirect_parts(place); }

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

void vicious_gpu_indirect_left_out(void) { indirect_left_out(); }
int32_t vicious_gpu_indirect_doubted(void) { return indirect_doubted() ? 1 : 0; }

void vicious_gpu_indirect_reset(void) {
    g_washed_till.store(vicious::gpu::mirror::frame_current() + 1 + NEW_FOR, std::memory_order_relaxed);
}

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

// Clamp knapped, and fire spirit grunted for about wide bone notes, before trail hungers for either.
void vicious_gpu_indirect_programs(void) {
    clamp();
    runs_wide();
}

}  // Extern "C"
