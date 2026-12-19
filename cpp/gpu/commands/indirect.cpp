// Indirect execution's arguments, bounded before the GPU reads them. The
// title's own compute passes write most of them; a pass we drop or
// translate wrongly leaves whatever the memory held, and a draw of four
// billion vertices or a dispatch past the host's limits runs until the
// host resets the display driver. So active records are copied and clamped
// on the GPU into a device-local scratch buffer, just before execution, by a
// compute shader of ours (HLSL compiled by the system's compiler; a 5.1
// shader with its root signature apart), leaving the title's argument and
// count buffers untouched.
//
// Each clamp of a recording writes a place of the list's scratch buffer
// of its own (`HostList::indirect_slot`), which stays in the common state
// as the host copies do: what orders the record's write before the
// clamp's read is the title's barrier to execute-indirect, widened to the
// clamp's compute read (barriers.cpp's Read::widen), and the clamp's write
// before the fetch one global barrier after it (Wait::ClampAfter). The
// budget's words are touched by atomics only (in the source below),
// between clamps unordered. The executions that read the scratch record no
// barrier of their own.
//
// When a count buffer is given, threads at or past `min(max, count)` return
// immediately without charging the list's budget or reading uninitialized
// tail slots. Each list has a budget (2^27 vertex instances or threads,
// groups counted as 64 threads, mesh groups as 128): active records past it
// run empty, saturating without 32-bit wraparound so a list of thousands of
// garbage records cannot run for seconds either.
//
// shortcut: the bounds (2^24 vertices, 2^26 vertex instances, 65,535
// groups per dimension and 2^20 per dispatch, one-dimensional mesh
// dispatches, the budget) cut legitimate work beyond them; raise them if
// the title needs more.

#include "gpu/commands/commands.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <mutex>

#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"

// What the frame line and the report read with no call (`GUARD_SEEN` and
// `EXEMPT_ASKED`).
extern "C" {
// Records the guard found since the last frame line (from the lists' budget
// words 3 and 4, a run late, read where words 5 and 6 are): draw records,
// mesh records. Zero with the guard off.
std::atomic<uint64_t> vicious_gpu_indirect_guard_seen[2];
// Diagnostics, from the budget words of a list's last run (word 7: exempt
// records that asked more than PART groups in a dimension; word 8: the
// largest x one asked; word 9: the tag of a program one of them was of, its
// hash's first eight digits), since the last report.
std::atomic<uint64_t> vicious_gpu_indirect_exempt_asked[3];
}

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
    uint kind;
    uint stride;
    uint records;
    uint args_offset;
    // Bit 0: a count buffer bounds the records. Bit 2: one dispatch,
    // written as SPLIT records of at most 65,535 groups in x each. Bit 3:
    // the check below. Bit 4: draw records of rectangles drawn six
    // vertices each, their vertex count and first vertex count / 3 * 6.
    uint has_count;
    // (In the check: the program's tag.)
    uint count_offset;
};
StructuredBuffer<uint> src_args : register(t0);
StructuredBuffer<uint> count_buf : register(t1);
RWStructuredBuffer<uint> dst_args : register(u0);
// The list's work so far (vertex instances, threads): past the budget,
// records run empty.
RWStructuredBuffer<uint> budget : register(u1);
static const uint BUDGET = 1u << 27;
// Groups of one dispatch; more run empty.
static const uint GROUPS = 1u << 20;
static const uint SPLIT = 2;
// Each group charges the budget once: the costs of its records go here,
// one thread charges their sum, saturating as each record would in lane
// order, and every thread then reads whether its own record fitted. A
// compare and swap per record, 64 threads racing for one word, cost a
// round for each record, and in memory the CPU maps (where the
// budget was) every atomic crosses the bus on a card of its own.
groupshared uint costs[64];
groupshared uint fits[64];
groupshared uint largest_asked;
groupshared uint all_asked;
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID, uint gi : SV_GroupIndex) {
    uint eff_count = records;
    // Bit 3: the check of one dispatch record executed as made (one group,
    // diagnostics): budget word 7 counts a record that asks more than
    // 65,535 groups in a dimension, word 8 takes the largest x, word 9 the
    // tag of a program whose record did. No record is active then: nothing
    // else is charged or written.
    if ((has_count & 8u) != 0) {
        if (id.x == 0) {
            uint at = args_offset / 4u;
            uint3 given = uint3(src_args[at], src_args[at + 1u], src_args[at + 2u]);
            uint was;
            if (max(given.x, max(given.y, given.z)) > 65535u) {
                InterlockedAdd(budget[7], 1u, was);
                InterlockedMax(budget[9], count_offset, was);
            }
            InterlockedMax(budget[8], given.x, was);
        }
        eff_count = 0;
    }
    bool split = (has_count & 4u) != 0;
    bool six = kind == 0 && (has_count & 16u) != 0;
    if ((has_count & 1u) != 0) {
        eff_count = min(eff_count, count_buf[count_offset / 4u]);
    }
    // Threads past the records take part in the group's charge (cost 0)
    // and store nothing.
    bool active = id.x < eff_count;
    uint stride_words = stride / 4u;
    uint src_at = (args_offset / 4u) + id.x * stride_words;
    uint dst_at = id.x * stride_words;
    uint rkind = kind;
    uint cost = 0;
    uint asked = 0;
    uint2 draw_counts = uint2(0, 0);
    uint3 groups = uint3(0, 0, 0);
    if (gi == 0) {
        largest_asked = 0;
        all_asked = 0;
    }
    if (active && rkind <= 1) {
        // Draws: vertex or index count, then instances.
        uint2 want = uint2(src_args[src_at], src_args[src_at + 1u]);
        if (six) {
            want.x = (min(want.x, 1u << 24) / 3u) * 6u;
        }
        uint count = min(want.x, 1u << 24);
        uint instances = min(want.y, (1u << 26) / max(count, 1u));
        cost = count * instances;
        draw_counts = uint2(count, instances);
    } else if (active && rkind == 2) {
        uint3 given = uint3(src_args[src_at], src_args[src_at + 1u], src_args[src_at + 2u]);
        uint3 g = min(given, uint3(65535u, 65535u, 65535u));
        // In parts: one dimension, and not the garbage of an argument
        // nothing wrote.
        if (split && g.y <= 1u && g.z <= 1u && given.x <= SPLIT * 65535u) {
            g.x = given.x;
        }
        // x * y fits 32 bits; the whole count may not.
        if (g.z != 0 && g.x * g.y > GROUPS / g.z) {
            g = uint3(0, 0, 0);
        }
        cost = g.x * g.y * g.z * 64u;
        groups = g;
    } else if (active) {
        // Mesh dispatches: the console's are one-dimensional.
        uint3 g = uint3(src_args[src_at], src_args[src_at + 1u], src_args[src_at + 2u]);
        asked = g.x;
        g = uint3(min(g.x, 65535u), min(g.y, 1u), min(g.z, 1u));
        cost = g.x * g.y * g.z * 128u;
        groups = g;
    }
    costs[gi] = cost;
    GroupMemoryBarrierWithGroupSync();
    if (active && rkind > 2) {
        // Diagnostics, in the budget buffer's next words (below): the
        // largest group count a mesh record asked for, and the groups
        // asked in all.
        uint was;
        InterlockedMax(largest_asked, asked, was);
        InterlockedAdd(all_asked, min(asked, 1u << 24), was);
    }
    // The group's own records: none for a group past a count buffer's
    // count (an execution may ask for thousands and count a few), which
    // touches the budget not at all, as its threads did not before.
    uint first = id.x - gi;
    uint n = eff_count > first ? min(64u, eff_count - first) : 0u;
    if (gi == 0 && n > 0) {
        // What the records charge, from `before` on, in lane order: a
        // record that does not fit whole runs empty and takes the rest.
        // Only the group's own records are walked.
        uint before;
        InterlockedOr(budget[0], 0, before);
        while (before < BUDGET) {
            uint next = before;
            for (uint j = 0; j < n; j++) {
                uint c = costs[j];
                if (c > 0 && next < BUDGET) {
                    next = (BUDGET - next <= c) ? BUDGET : (next + c);
                }
            }
            if (next == before) break;
            uint prev;
            InterlockedCompareExchange(budget[0], before, next, prev);
            if (prev == before) break;
            before = prev;
        }
        uint at = before;
        for (uint k = 0; k < n; k++) {
            uint c = costs[k];
            uint fit = 1;
            if (c > 0) {
                fit = (at < BUDGET && BUDGET - at >= c) ? 1u : 0u;
                at = (at >= BUDGET || BUDGET - at <= c) ? BUDGET : (at + c);
            }
            fits[k] = fit;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (gi == 0 && n > 0) {
        uint was;
        InterlockedMax(budget[1], largest_asked, was);
        InterlockedAdd(budget[2], all_asked, was);
    }
    if (!active) {
        return;
    }
    bool over = fits[gi] == 0;
    {
        // Diagnostics, budget words 5 and 6: the records whose counts
        // leave here other than the title wrote them (5), all (6).
        bool changed;
        if (rkind <= 1) {
            uint2 out2 = over ? uint2(0, 0) : draw_counts;
            uint asked_x = six ? (src_args[src_at] / 3u) * 6u : src_args[src_at];
            changed = out2.x != asked_x || out2.y != src_args[src_at + 1u];
        } else {
            uint3 out3 = over ? uint3(0, 0, 0) : groups;
            changed = out3.x != src_args[src_at] || out3.y != src_args[src_at + 1u] || out3.z != src_args[src_at + 2u];
        }
        uint noted;
        InterlockedAdd(budget[6], 1u, noted);
        if (changed) {
            InterlockedAdd(budget[5], 1u, noted);
        }
    }
    if (rkind <= 1) {
        if (over) {
            draw_counts = uint2(0, 0);
        }
        dst_args[dst_at] = draw_counts.x;
        dst_args[dst_at + 1u] = draw_counts.y;
        for (uint off = 2u; off < stride_words; off += 1u) {
            dst_args[dst_at + off] = src_args[src_at + off];
        }
        if (six) {
            dst_args[dst_at + 2u] = (src_args[src_at + 2u] / 3u) * 6u;
        }
    } else {
        if (over) {
            groups = uint3(0, 0, 0);
        }
        if (split) {
            for (uint part = 0; part < SPLIT; part++) {
                uint before = part * 65535u;
                uint x = groups.x > before ? min(groups.x - before, 65535u) : 0u;
                dst_args[dst_at + part * 3u] = x;
                dst_args[dst_at + part * 3u + 1u] = groups.y;
                dst_args[dst_at + part * 3u + 2u] = groups.z;
            }
            return;
        }
        dst_args[dst_at] = groups.x;
        dst_args[dst_at + 1u] = groups.y;
        dst_args[dst_at + 2u] = groups.z;
        for (uint off = 3u; off < stride_words; off += 1u) {
            dst_args[dst_at + off] = src_args[src_at + off];
        }
    }
}
)hlsl";

struct Clamp {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pso;
};

std::optional<Clamp> make();

const Clamp* clamp() {
    static const std::optional<Clamp> made = make();
    return made ? &*made : nullptr;
}

// The mode of the guard (VICIOUS_INDIRECT_GUARD).
enum class Guard { Off, Report, Live };

// `VICIOUS_INDIRECT_GUARD`: unset or `0`, off (the clamp's source exactly as
// it is); `report`, records from slots the title has not filled (all
// ones) are counted but run as before; `1`, they are counted and run
// empty. A draw record of 2^23 or more vertices or indices an instance, or
// a mesh record over 65,535 groups, is no record of the title's; without
// the guard they run clamped (2^24 vertices; 65,535 mesh groups that read
// through the garbage beside them). Read once; an unknown value is said
// once (off).
Guard guard_mode() {
    static const Guard mode = [] {
        if (!env_set("VICIOUS_INDIRECT_GUARD")) return Guard::Off;
        const std::string v = env("VICIOUS_INDIRECT_GUARD");
        Guard m;
        if (v == "report")
            m = Guard::Report;
        else if (v == "1")
            m = Guard::Live;
        else if (v == "0" || v.empty())
            m = Guard::Off;
        else {
            logf(Level::Warn, TARGET, "VICIOUS_INDIRECT_GUARD: not report, 1 or 0; off value=\"{}\"", v);
            m = Guard::Off;
        }
        if (m != Guard::Off)
            logf(Level::Info, TARGET,
                 "indirect guard (VICIOUS_INDIRECT_GUARD={}): draw records of 2^23 or more vertices an instance and "
                 "mesh records over 65,535 groups (unfilled slots) {}; a line each second that saw one",
                 m == Guard::Live ? "1" : "report", m == Guard::Live ? "run empty" : "are counted, and run as before");
        return m;
    }();
    return mode;
}

// vicious_gpu_indirect_guard_seen since the start, for the line.
std::atomic<uint64_t> GUARD_TOTAL[2];

// Replaces the one place `at` occurs in `s` with `with`.
void replace_once(std::string& s, std::string_view at, std::string_view with) {
    size_t i = s.find(at);
    if (i != std::string::npos) s.replace(i, at.size(), with);
}

size_t occurrences(std::string_view s, std::string_view at) {
    size_t n = 0;
    for (size_t i = s.find(at); i != std::string_view::npos; i = s.find(at, i + at.size())) n++;
    return n;
}

// The clamp's source with the guard (budget word 3 counts draw records,
// word 4 mesh records; live, they run empty), or none with it off: then
// SOURCE as it is.
std::optional<std::string> guarded_source() {
    Guard mode = guard_mode();
    if (mode == Guard::Off) return std::nullopt;
    const char* live = mode == Guard::Live ? "true" : "false";
    constexpr std::string_view draw_at = "        uint count = min(want.x, 1u << 24);\n";
    constexpr std::string_view draw_with =
        "        // VICIOUS_INDIRECT_GUARD: a record of MOST_DRAW vertices or indices an\n"
        "        // instance, or more, is a slot the title has not filled.\n"
        "        if (want.x >= MOST_DRAW) {\n"
        "            uint guard_was;\n"
        "            InterlockedAdd(budget[3], 1u, guard_was);\n"
        "            if (GUARD_LIVE) {\n"
        "                want = uint2(0, 0);\n"
        "            }\n"
        "        }\n"
        "        uint count = min(want.x, 1u << 24);\n";
    constexpr std::string_view mesh_at =
        "        asked = g.x;\n        g = uint3(min(g.x, 65535u), min(g.y, 1u), min(g.z, 1u));\n";
    constexpr std::string_view mesh_with =
        "        // VICIOUS_INDIRECT_GUARD: over the most a dispatch runs is a slot the\n"
        "        // title has not filled (all ones): live, empty and not counted as asked.\n"
        "        if (g.x > 65535u) {\n"
        "            uint guard_was;\n"
        "            InterlockedAdd(budget[4], 1u, guard_was);\n"
        "            if (GUARD_LIVE) {\n"
        "                g = uint3(0, 0, 0);\n"
        "            }\n"
        "        }\n"
        "        asked = g.x;\n"
        "        g = uint3(min(g.x, 65535u), min(g.y, 1u), min(g.z, 1u));\n";
    constexpr std::string_view consts_at = "static const uint GROUPS = 1u << 20;\n";
    const std::string consts_with = std::format(
        "static const uint GROUPS = 1u << 20;\nstatic const uint MOST_DRAW = 1u << 23;\nstatic const bool GUARD_LIVE = "
        "{};\n",
        live);
    if (occurrences(SOURCE, draw_at) != 1 || occurrences(SOURCE, mesh_at) != 1 ||
        occurrences(SOURCE, consts_at) != 1) {
        logf(Level::Warn, TARGET, "indirect guard: the clamp's source did not have the places it goes; guard off");
        return std::nullopt;
    }
    std::string s(SOURCE);
    replace_once(s, consts_at, consts_with);
    replace_once(s, draw_at, draw_with);
    replace_once(s, mesh_at, mesh_with);
    return s;
}

// Constants b0 (six words), SRVs t0..t1, and UAVs u0..u1.
HRESULT root_signature(ID3D12Device* device, Com<ID3D12RootSignature>& out) {
    D3D12_ROOT_PARAMETER params[5] = {};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0;
    params[0].Constants.Num32BitValues = 6;
    const D3D12_ROOT_PARAMETER_TYPE kinds[4] = {D3D12_ROOT_PARAMETER_TYPE_SRV, D3D12_ROOT_PARAMETER_TYPE_SRV,
                                               D3D12_ROOT_PARAMETER_TYPE_UAV, D3D12_ROOT_PARAMETER_TYPE_UAV};
    const UINT registers[4] = {0, 1, 0, 1};
    for (size_t i = 0; i < 4; i++) {
        params[i + 1].ParameterType = kinds[i];
        params[i + 1].Descriptor.ShaderRegister = registers[i];
    }
    for (D3D12_ROOT_PARAMETER& p : params) p.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = 5;
    desc.pParameters = params;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
    Com<ID3DBlob> blob;
    HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, blob.put(), nullptr);
    if (FAILED(hr)) return hr;
    if (!blob) return E_FAIL;
    return device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(out.put()));
}

// The clamp compiled from `source`.
HRESULT make_from(ID3D12Device* device, std::string_view source, Clamp& out) {
    Com<ID3DBlob> code, errors;
    HRESULT hr = D3DCompile(source.data(), source.size(), "clamp", nullptr, nullptr, "main", "cs_5_1", 0, 0,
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
    if (device) {
        std::optional<std::string> guarded = guarded_source();
        hr = guarded ? make_from(device, *guarded, c) : make_from(device, SOURCE, c);
    }
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "no argument clamp: indirect execution dropped error={:#x}", uint32_t(hr));
        return std::nullopt;
    }
    return c;
}

// Minimum record byte stride for a supported PC indirect argument `kind`.
std::optional<uint32_t> min_stride(uint32_t kind) {
    switch (kind) {
        case 0: return 16;
        case 1: return 20;
        case 2:
        case 10: return 12;
        default: return std::nullopt;
    }
}

// Validates record alignment and returns the scratch byte size
// `stride * records`.
std::optional<uint64_t> validate_layout(uint32_t kind, uint32_t stride, uint32_t records, uint64_t src_offset,
                                        std::optional<uint64_t> count_offset) {
    std::optional<uint32_t> min = min_stride(kind);
    if (!min) return std::nullopt;
    if (stride < *min || stride % 4 != 0 || src_offset % 4 != 0) return std::nullopt;
    if (count_offset && *count_offset % 4 != 0) return std::nullopt;
    uint64_t bytes = uint64_t(stride) * uint64_t(records);
    if (bytes > UINT32_MAX) return std::nullopt;
    return bytes;
}

// Bits of the clamp's `has_count`.
constexpr uint32_t IN_PARTS = 4;
// Draw records of rectangles drawn six vertices each (six_rects).
constexpr uint32_t SIX = 16;
#ifdef VICIOUS_DIAGNOSTICS
// The check of a record executed as made (record_check).
constexpr uint32_t CHECK = 8;
#endif

// The programs whose indirect dispatches are executed in parts
// (bound_split): by their writer's arithmetic the record can pass PART
// groups in x at a render size the layer gives. By hash, in order.
constexpr std::string_view OVER[] = {
    "0ea6fac38d096770",  // DenoiseShadowMaskLDSPacked: by content
    "1f1fbd86759b3da2",  // ProjDecalReduceClassification_Scalarized: 129,600 at 2160p
    "2dc364df5d3278b8",  // FinalGather_0_1_1_0: 115,200 at 1440p
    "34992f2b65a789a5",  // TemporalResolve1_Alpha: 129,600 at 2160p
    "559d9f0184e15fe3",  // TraceShadowRays_Checkerboard: by content
    "71883e40620a567a",  // TemporalResolve2_Opaque_FrameStatistics: 129,600 at 2160p
    "940c2635dc1312f4",  // FinalGather_1_1_1_0: 115,200 at 1440p
    "b96880482a17f632",  // ProjDecalReduceClassification_Vectorized
    "c4183d3cbee28e8e",  // ProjDecalResolve_Vectorized
    "cad2edef5ecea3ba",  // Transmission: 129,600 at 2160p
    "e4a9f58e3acfcf7b",  // ProjDecalResolve_Scalarized
};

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

// Records the clamp, the records written from `dst_at` bytes into `dst`,
// with no barrier and no transition (record_passes). `how`: IN_PARTS, one
// dispatch in parts (bound_split); 0, not. False, with nothing recorded, if
// the layout or the addresses do not fit the clamp.
bool record_clamp_at(const Clamp& c, ID3D12GraphicsCommandList* l, ID3D12Resource* dst, uint64_t dst_at,
                     uint64_t budget, ID3D12Resource* src, uint64_t src_offset, ID3D12Resource* count_buffer,
                     std::optional<uint64_t> count_offset, uint32_t kind, uint32_t stride, uint32_t records,
                     uint32_t how) {
    std::optional<uint64_t> bytes = validate_layout(kind, stride, records, src_offset, count_offset);
    if (!bytes) return false;
    uint64_t src_base = src->GetGPUVirtualAddress();
    uint64_t dst_gpu = dst->GetGPUVirtualAddress() + dst_at;
    if (src_base % 4 != 0 || dst_gpu % 4 != 0 || budget % 4 != 0) return false;
    uint64_t src_gpu;
    uint32_t args_offset;
    if (src_offset <= UINT64_MAX - *bytes && src_offset + *bytes <= UINT32_MAX) {
        src_gpu = src_base;
        args_offset = uint32_t(src_offset);
    } else {
        if (src_base > UINT64_MAX - src_offset) return false;
        src_gpu = src_base + src_offset;
        args_offset = 0;
    }
    uint64_t count_gpu = src_gpu;
    uint32_t has_count = 0, count_at = 0;
    if (count_buffer && count_offset) {
        uint64_t base = count_buffer->GetGPUVirtualAddress();
        if (base % 4 != 0) return false;
        uint64_t off = *count_offset;
        if (off <= UINT64_MAX - 4 && off + 4 <= UINT32_MAX) {
            count_gpu = base;
            has_count = 1;
            count_at = uint32_t(off);
        } else {
            if (base > UINT64_MAX - off) return false;
            count_gpu = base + off;
            has_count = 1;
            count_at = 0;
        }
    }
    const uint32_t constants[6] = {kind, stride, records, args_offset, has_count | how, count_at};
#ifdef VICIOUS_DIAGNOSTICS
    // Diagnostics: counted.
    mirror::copystat_add(mirror::CopyStat::IndirectBounded, 1);
#endif
    // An open list; our root signature and pipeline; live source, count,
    // scratch destination, and budget buffers. `src` and `count` stay in
    // `COMMON` / `GENERIC_READ` via implicit buffer promotion, and the
    // scratch destination stays `COMMON`, as the host copies do.
    if (records == 0) return true;
    l->SetComputeRootSignature(c.root.get());
    l->SetPipelineState(c.pso.get());
    l->SetComputeRootUnorderedAccessView(4, budget);
    l->SetComputeRoot32BitConstants(0, 6, constants, 0);
    l->SetComputeRootShaderResourceView(1, src_gpu);
    l->SetComputeRootShaderResourceView(2, count_gpu);
    l->SetComputeRootUnorderedAccessView(3, dst_gpu);
    l->Dispatch((records + 63) / 64, 1, 1);
    return true;
}

// The clamp into `list`'s scratch buffer `dst` from `at` bytes on, a place
// no earlier clamp of the recording wrote (`HostList::indirect_slot`): the
// scratch stays common, nothing orders the clamp's write after earlier
// work (the title's barrier, widened, orders the record it reads), and one
// global barrier orders it before the fetch.
bool clamp_into_at(const HostList& list, const Clamp& c, ID3D12Resource* dst, uint64_t at, uint64_t budget,
                   ID3D12Resource* src, uint64_t src_offset, ID3D12Resource* count_buffer,
                   std::optional<uint64_t> count_offset, uint32_t kind, uint32_t stride, uint32_t records,
                   uint32_t how) {
    bool recorded = record_clamp_at(c, list.list, dst, at, budget, src, src_offset, count_buffer, count_offset, kind,
                                    stride, records, how);
    if (recorded) barriers_wait(list, Wait::ClampAfter);
    return recorded;
}

// The list's budget words and a scratch place of `bytes` (a reference of
// the caller's in `dst`).
bool budget_and_slot(const HostList& list, uint64_t bytes, uint64_t& budget, Com<ID3D12Resource>& dst,
                     uint64_t& at) {
    if (vicious_gpu_hostlist_budget(list.host, &budget) == 0) return false;
    void* buffer = nullptr;
    if (vicious_gpu_hostlist_indirect_slot(list.host, bytes, &buffer, &at) == 0) return false;
    dst = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(buffer));
    return true;
}

}  // namespace

// The parts bound_split makes of a dispatch, the most groups of each, and
// the bytes between them.
constexpr uint32_t SPLIT = 2;
constexpr uint32_t PART = 65535;
constexpr uint64_t PART_BYTES = 12;

// The clamp's pipeline: one of our own that any run can make, for what the
// host says of itself in a pipeline's cached blob (borrowed), or null.
ID3D12PipelineState* indirect_own_pipeline() {
    const Clamp* c = clamp();
    return c ? c->pso.get() : nullptr;
}

// Records, in `list`, the non-destructive clamp of the record at `src` of
// one dispatch that a program with a group base runs
// (`translator::emit::USER_GROUP_BASE`), one of OVER, into a
// device-local scratch buffer (record_clamp_at): SPLIT records follow each
// other in the scratch buffer, of which the first has the first PART groups
// in x and the next the ones after (empty if there are none). The console
// runs 115,200 groups in one dispatch (the title's final gather of indirect
// light: 8 for each 16x16 tile of 2560x1440); clamped to what the host
// runs, the tiles at the bottom of the screen kept what they showed before.
// The scratch buffer (a reference of the caller's), and where in it the
// records are.
bool indirect_bound_split(const HostList& list, ID3D12Resource* src, uint64_t src_offset,
                          Com<ID3D12Resource>& dst, uint64_t& at) {
    if (!validate_layout(2, 12, 1, src_offset, std::nullopt)) return false;
    const Clamp* c = clamp();
    if (!c) return false;
    uint64_t budget = 0;
    if (!budget_and_slot(list, uint64_t(SPLIT) * PART_BYTES, budget, dst, at)) return false;
    return clamp_into_at(list, *c, dst.get(), at, budget, src, src_offset, nullptr, std::nullopt, 2, 12, 1,
                         IN_PARTS);
}

// Records, in `list`, the copy of `records` draw records `stride` bytes
// apart at `src` (and the count at `count`, if the title gives one) into a
// device-local scratch buffer (record_clamp_at), each one's vertex count
// and first vertex made six vertices for each three of the title's:
// rectangles a pipeline draws without the geometry stage, its vertex
// replacement making each from six triangle-list vertices
// (`shader_replace::rects_six`). The title's records are left as
// they are. The scratch buffer, and where in it the records are.
bool indirect_six_rects(const HostList& list, ID3D12Resource* src, uint64_t src_offset, uint32_t stride,
                        uint32_t records, ID3D12Resource* count, uint64_t count_offset, Com<ID3D12Resource>& dst,
                        uint64_t& at) {
    std::optional<uint64_t> counted = count ? std::optional<uint64_t>(count_offset) : std::nullopt;
    std::optional<uint64_t> bytes = validate_layout(0, stride, records, src_offset, counted);
    if (!bytes) return false;
    const Clamp* c = clamp();
    if (!c) return false;
    uint64_t budget = 0;
    if (!budget_and_slot(list, *bytes, budget, dst, at)) return false;
    return clamp_into_at(list, *c, dst.get(), at, budget, src, src_offset, count, counted, 0, stride, records, SIX);
}

// Whether an indirect dispatch of program `hash` is executed as the title
// made it, and why (BOUND_*): every program but those of OVER (-1).
int32_t indirect_bounded(std::string_view hash) {
    if (std::binary_search(std::begin(OVER), std::end(OVER), hash)) return -1;
    auto it = std::lower_bound(std::begin(BOUNDED), std::end(BOUNDED), hash,
                               [](const Bounded& b, std::string_view h) { return b.hash < h; });
    return it != std::end(BOUNDED) && it->hash == hash ? it->bound : BOUND_UNREAD;
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: in `list`, before the execution of the record at `src` of a
// program indirect_bounded exempts, one group of the clamp's pipeline that
// reads the record and notes in the list's budget words whether a dimension
// passes PART (word 7) and the largest x (word 8). It writes no record and
// charges no budget: no barrier after it. The title's barrier that orders
// the clamp's read of a record (barriers.cpp's Read::widen) orders it.
// Replaces the list's compute root signature and pipeline (callers bind
// theirs after). False, with nothing recorded, if the record or the clamp
// is not there.
bool indirect_record_check(const HostList& list, ID3D12Resource* src, uint64_t src_offset, uint32_t tag) {
    std::optional<uint64_t> bytes = validate_layout(2, 12, 1, src_offset, std::nullopt);
    if (!bytes) return false;
    const Clamp* c = clamp();
    uint64_t budget = 0;
    if (!c || vicious_gpu_hostlist_budget(list.host, &budget) == 0) return false;
    uint64_t base = src->GetGPUVirtualAddress();
    uint64_t src_gpu;
    uint32_t args_offset;
    if (src_offset <= UINT64_MAX - *bytes && src_offset + *bytes <= UINT32_MAX) {
        src_gpu = base;
        args_offset = uint32_t(src_offset);
    } else {
        src_gpu = base + src_offset;
        args_offset = 0;
    }
    if (src_gpu % 4 != 0 || budget % 4 != 0) return false;
    list.note_op("check (ours, the group counts of a record executed as made by its count's bound)");
    const uint32_t constants[6] = {2u, 12, 1, args_offset, CHECK, tag};
    // An open list; our root signature and pipeline; the record's buffer and
    // the list's budget words, live. Nothing is written but the budget's
    // words 7 and 8, by atomics.
    ID3D12GraphicsCommandList* l = list.list;
    l->SetComputeRootSignature(c->root.get());
    l->SetPipelineState(c->pso.get());
    l->SetComputeRootUnorderedAccessView(4, budget);
    l->SetComputeRoot32BitConstants(0, 6, constants, 0);
    l->SetComputeRootShaderResourceView(1, src_gpu);
    l->SetComputeRootShaderResourceView(2, src_gpu);
    // Not written in the check mode.
    l->SetComputeRootUnorderedAccessView(3, budget);
    l->Dispatch(1, 1, 1);
    return true;
}
#endif

// The frame line's guard part (every second): taken and said when the
// second saw a record, with the guard on.
void indirect_guard_line(double frames) {
    Guard mode = guard_mode();
    if (mode == Guard::Off) return;
    uint64_t seen[2], total[2];
    for (size_t i = 0; i < 2; i++) seen[i] = vicious_gpu_indirect_guard_seen[i].exchange(0, std::memory_order_relaxed);
    if (seen[0] == 0 && seen[1] == 0) return;
    for (size_t i = 0; i < 2; i++) total[i] = GUARD_TOTAL[i].fetch_add(seen[i], std::memory_order_relaxed) + seen[i];
    logf(Level::Info, TARGET,
         "indirect guard (VICIOUS_INDIRECT_GUARD={}): unfilled records {} per frame: draws {:.1f}, mesh {:.1f} (since "
         "start: draws {}, mesh {})",
         mode == Guard::Live ? "1" : "report", mode == Guard::Live ? "run empty" : "that would be rejected",
         double(seen[0]) / std::max(frames, 1.0), double(seen[1]) / std::max(frames, 1.0), total[0], total[1]);
}

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

extern "C" {

// The pipeline's blob check (gpupipeline.h): the clamp's pipeline, borrowed.
void* vicious_gpu_indirect_own_pipeline(void) { return indirect_own_pipeline(); }

int32_t vicious_gpu_indirect_bound_split(const vicious_gpu_host_list* list, void* src, uint64_t offset, void** dst,
                                         uint64_t* at) {
    vicious::gpu::resource::Com<ID3D12Resource> out;
    uint64_t place = 0;
    if (!indirect_bound_split(HostList::of(list), static_cast<ID3D12Resource*>(src), offset, out, place)) return 0;
    *dst = out.detach();
    *at = place;
    return 1;
}

int32_t vicious_gpu_indirect_six_rects(const vicious_gpu_host_list* list, void* src, uint64_t offset, uint32_t stride,
                                       uint32_t records, void* count, uint64_t count_offset, void** dst,
                                       uint64_t* at) {
    vicious::gpu::resource::Com<ID3D12Resource> out;
    uint64_t place = 0;
    if (!indirect_six_rects(HostList::of(list), static_cast<ID3D12Resource*>(src), offset, stride, records,
                            static_cast<ID3D12Resource*>(count), count_offset, out, place))
        return 0;
    *dst = out.detach();
    *at = place;
    return 1;
}

int32_t vicious_gpu_indirect_bounded(const char* hash, size_t len) { return indirect_bounded({hash, len}); }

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

void vicious_gpu_indirect_guard_line(double frames) { indirect_guard_line(frames); }

}  // extern "C"
