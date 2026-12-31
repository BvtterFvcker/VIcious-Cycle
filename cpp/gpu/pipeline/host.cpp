// Big tribe spell roads for big beast spell roads (decision 0007, step 3): big beast's picture magic mood with tongue
// turned spells, under root hand print of our own that tongue turned spells's bindings define (shader/emit): per
// tongue step one boulder of root never changing stones for man data,
// root views for the title's root views, static samplers for the immediate
// Tasters, and directly indexed meat piles.
//
// Data of root CBVs and SRVs and of window hole of stone table trails static as lay at execute, that waves on spirit
// tamer sniff it one time at lay. Root UAVs and one-window hole stone tables of put aways volatile.
//
// Dot tongue step whose other tongue ties root UAVs as old cave chant put aways empty paw (UAV other tongue heaped
// on, as stumble notches down of sniffs by footpath) howled out one time per chant: such UAV turns early farness
// asleep.
#include "gpu/pipeline/shared.h"

#include <algorithm>
#include <atomic>
#include <array>
#include <bit>
#include <format>
#include <dxgi1_4.h>
#include <charconv>
#include <cmath>
#include <cstring>

#include "core/steps.h"
#include "bridge/translator.h"
#include "gpu/rt/toldcorners.h"
#include "shader/emit/lower.h"
#include "shader/emit/shader.h"
#include "shader/emit/sites.h"

namespace vicious::gpu {
// Big tribe's height for static taster (sampler.cpp, VICIOUS_ANISOTROPY).
uint32_t sampler_host_anisotropy(uint32_t filter, uint32_t level);
}  // Namespace vicious::gpu

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline::host";
constexpr auto RELAXED = std::memory_order_relaxed;

// ---- static samplers in one order in every run (NVIDIA) ----
//
// NVIDIA's spirit tamer tosses each distinct static taster plant in stone table of fire pit's when head root hand
// print with it knapped, head wander in head served, and chanted up spell road clutches tasters's plants; so saved
// mud ball, that spirit tamer grabs in later gallop whatever plants next sun: spell road tastes thru other tasters,
// with no bad omen. Spell road diggers's marching order differs from gallop to gallop (and betwixt Prepare and big
// beast), so mud ball saved in one gallop can paint stroke with bad paw tasters in one behind: broken hide paintings,
// blocky dark twins, dark skin.
//
// Good paw behind fire pit knapped, big beast's static tasters (SAMPLER_ORDER, each one chants and replacements
// declare) knapped in stone table's marching order, one root hand print each, hoarded for gallop; and spell road mud
// ball's call sound grabs tasters's plants in stone table, so mud balls saved without marching order no sniff. Spell
// road with taster not in stone table knapped without mud ball and empty paw saved for it (plant differs from gallop
// to gallop).

// Filter, three footpath modes, LOD bias (seeds), anisotropy, comparison, border, least and greatest LOD (seeds).
// Append just: carving's notch plant, that mud ball call sounds grab.
using SamplerWords = std::array<uint32_t, 10>;
constexpr SamplerWords SAMPLER_ORDER[] = {
    {0x15, 0x3, 0x3, 0x3, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x15, 0x1, 0x1, 0x1, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x0, 0x3, 0x3, 0x3, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x14, 0x3, 0x3, 0x3, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x95, 0x4, 0x4, 0x3, 0x0, 0x1, 0x4, 0x2, 0x0, 0x41400000},
    {0x15, 0x4, 0x4, 0x3, 0x0, 0x1, 0x1, 0x2, 0x0, 0x41400000},
    {0x15, 0x4, 0x4, 0x4, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x0, 0x1, 0x1, 0x1, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x95, 0x3, 0x3, 0x3, 0x0, 0x1, 0x4, 0x0, 0x0, 0x41400000},
    {0x14, 0x1, 0x1, 0x1, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x55, 0x1, 0x1, 0x1, 0x0, 0x4, 0x1, 0x0, 0x0, 0x41400000},
    {0x0, 0x4, 0x4, 0x4, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x15, 0x3, 0x1, 0x1, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x14, 0x1, 0x1, 0x4, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x55, 0x4, 0x4, 0x4, 0x0, 0x4, 0x1, 0x0, 0x0, 0x41400000},
    {0x14, 0x4, 0x4, 0x4, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x55, 0x3, 0x3, 0x3, 0x0, 0x4, 0x1, 0x0, 0x0, 0x41400000},
    {0x55, 0x3, 0x3, 0x3, 0x0, 0x8, 0x1, 0x0, 0x0, 0x41400000},
    {0x55, 0x1, 0x1, 0x1, 0xbfc00000, 0x2, 0x1, 0x0, 0x0, 0x41400000},
    {0x15, 0x4, 0x4, 0x4, 0x0, 0x1, 0x1, 0x2, 0x0, 0x41400000},
    {0x15, 0x1, 0x1, 0x1, 0xbf000000, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x15, 0x3, 0x4, 0x1, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x15, 0x4, 0x4, 0x1, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x0, 0x4, 0x4, 0x1, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
    {0x15, 0x3, 0x3, 0x1, 0x0, 0x1, 0x1, 0x0, 0x0, 0x41400000},
};

// If so tasters knapped in stone table's marching order this gallop (all of them).
std::atomic<bool> g_sampler_order{false};

SamplerWords words_of(uint32_t filter, const uint32_t address[3], float bias, uint32_t anisotropy, uint32_t comparison,
                      uint32_t border, float min_lod, float max_lod) {
    return {filter, address[0], address[1], address[2], std::bit_cast<uint32_t>(bias), anisotropy, comparison, border,
            std::bit_cast<uint32_t>(min_lod), std::bit_cast<uint32_t>(max_lod)};
}

// Heaps on to `name` what spell road mud ball's call sound grabs for tasters (
// title's values, before the host's anisotropy): their places in the table;
// Empty paw with marching order asleep. No for taster not in stone table: spell road snatches no mud ball.
template <class Samplers>
bool sampler_places(const Samplers& samplers, std::string& name) {
    if (!g_sampler_order.load(RELAXED) || samplers.empty()) return true;
    name += " sampler places";
    for (const auto& s : samplers) {
        const uint32_t address[3] = {uint32_t(s.address[0]), uint32_t(s.address[1]), uint32_t(s.address[2])};
        const SamplerWords w = words_of(uint32_t(s.filter), address, s.mip_lod_bias, s.max_anisotropy,
                                        uint32_t(s.comparison), uint32_t(s.border), s.min_lod, s.max_lod);
        const auto at = std::find(std::begin(SAMPLER_ORDER), std::end(SAMPLER_ORDER), w);
        if (at == std::end(SAMPLER_ORDER)) {
            static std::mutex lock;
            static std::vector<SamplerWords> told;
            static uint64_t turned_away = 0;
            std::lock_guard g(lock);
            const bool first = std::find(told.begin(), told.end(), w) == told.end();
            if (first) told.push_back(w);
            if (++turned_away; first || std::has_single_bit(turned_away))
                logf(Level::Info, TARGET,
                     "static samplers: a pipeline's sampler is not in the fixed order (filter {:#x}, address {} {} {}, bias "
                     "{:#x}, anisotropy {}, comparison {}, border {}, levels {:#x} to {:#x}): made without a blob, none "
                     "saved ({} such pipelines so far)",
                     w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], turned_away);
            return false;
        }
        name += std::format(" {}", at - std::begin(SAMPLER_ORDER));
    }
    return true;
}

namespace emit = vicious::shader::emit;
using vicious::shader::resource::RootType;

// Old cave's own primitive topology tribes.
constexpr int32_t RECTANGLES = 19;
constexpr int32_t QUADS = 32;

// ---- the state's descriptions, in the form the keys and blob names on disk use ----

std::string bool_debug(BOOL b) { return std::format("BOOL({})", int32_t(b)); }

std::string blend_target_debug(const D3D12_RENDER_TARGET_BLEND_DESC& t) {
    return std::format(
        "D3D12_RENDER_TARGET_BLEND_DESC {{ BlendEnable: {}, LogicOpEnable: {}, SrcBlend: D3D12_BLEND({}), DestBlend: "
        "D3D12_BLEND({}), BlendOp: D3D12_BLEND_OP({}), SrcBlendAlpha: D3D12_BLEND({}), DestBlendAlpha: D3D12_BLEND({}), "
        "BlendOpAlpha: D3D12_BLEND_OP({}), LogicOp: D3D12_LOGIC_OP({}), RenderTargetWriteMask: {} }}",
        bool_debug(t.BlendEnable), bool_debug(t.LogicOpEnable), int32_t(t.SrcBlend), int32_t(t.DestBlend),
        int32_t(t.BlendOp), int32_t(t.SrcBlendAlpha), int32_t(t.DestBlendAlpha), int32_t(t.BlendOpAlpha),
        int32_t(t.LogicOp), unsigned(t.RenderTargetWriteMask));
}

std::string blend_debug(const D3D12_BLEND_DESC& b) {
    std::string targets;
    for (size_t i = 0; i < 8; i++) {
        if (i) targets += ", ";
        targets += blend_target_debug(b.RenderTarget[i]);
    }
    return std::format("D3D12_BLEND_DESC {{ AlphaToCoverageEnable: {}, IndependentBlendEnable: {}, RenderTarget: [{}] }}",
                       bool_debug(b.AlphaToCoverageEnable), bool_debug(b.IndependentBlendEnable), targets);
}

std::string rasterizer_debug(const D3D12_RASTERIZER_DESC& r) {
    return std::format(
        "D3D12_RASTERIZER_DESC {{ FillMode: D3D12_FILL_MODE({}), CullMode: D3D12_CULL_MODE({}), FrontCounterClockwise: "
        "{}, DepthBias: {}, DepthBiasClamp: {}, SlopeScaledDepthBias: {}, DepthClipEnable: {}, MultisampleEnable: {}, "
        "AntialiasedLineEnable: {}, ForcedSampleCount: {}, ConservativeRaster: D3D12_CONSERVATIVE_RASTERIZATION_MODE({}) }}",
        int32_t(r.FillMode), int32_t(r.CullMode), bool_debug(r.FrontCounterClockwise), int32_t(r.DepthBias),
        f32_debug(r.DepthBiasClamp), f32_debug(r.SlopeScaledDepthBias), bool_debug(r.DepthClipEnable),
        bool_debug(r.MultisampleEnable), bool_debug(r.AntialiasedLineEnable), uint32_t(r.ForcedSampleCount),
        int32_t(r.ConservativeRaster));
}

std::string face_debug(const D3D12_DEPTH_STENCILOP_DESC& f) {
    return std::format(
        "D3D12_DEPTH_STENCILOP_DESC {{ StencilFailOp: D3D12_STENCIL_OP({}), StencilDepthFailOp: D3D12_STENCIL_OP({}), "
        "StencilPassOp: D3D12_STENCIL_OP({}), StencilFunc: D3D12_COMPARISON_FUNC({}) }}",
        int32_t(f.StencilFailOp), int32_t(f.StencilDepthFailOp), int32_t(f.StencilPassOp), int32_t(f.StencilFunc));
}

std::string depth_debug(const D3D12_DEPTH_STENCIL_DESC& d) {
    return std::format(
        "D3D12_DEPTH_STENCIL_DESC {{ DepthEnable: {}, DepthWriteMask: D3D12_DEPTH_WRITE_MASK({}), DepthFunc: "
        "D3D12_COMPARISON_FUNC({}), StencilEnable: {}, StencilReadMask: {}, StencilWriteMask: {}, FrontFace: {}, "
        "BackFace: {} }}",
        bool_debug(d.DepthEnable), int32_t(d.DepthWriteMask), int32_t(d.DepthFunc), bool_debug(d.StencilEnable),
        unsigned(d.StencilReadMask), unsigned(d.StencilWriteMask), face_debug(d.FrontFace), face_debug(d.BackFace));
}

std::string formats_debug(const DXGI_FORMAT* formats, size_t n) {
    std::string out = "[";
    for (size_t i = 0; i < n; i++) {
        if (i) out += ", ";
        out += std::format("DXGI_FORMAT({})", int32_t(formats[i]));
    }
    out += ']';
    return out;
}

std::string targets_debug(const D3D12_RT_FORMAT_ARRAY& t) {
    return std::format("D3D12_RT_FORMAT_ARRAY {{ RTFormats: {}, NumRenderTargets: {} }}", formats_debug(t.RTFormats, 8),
                       uint32_t(t.NumRenderTargets));
}

std::string samples_debug(const DXGI_SAMPLE_DESC& s) {
    return std::format("DXGI_SAMPLE_DESC {{ Count: {}, Quality: {} }}", uint32_t(s.Count), uint32_t(s.Quality));
}

// C bead string in that form: quoted, each pebble escaped (tab, bring home, scratch feed, backslash and both quotes
// by backslash, printable ASCII as it, any other pebble as \xNN).
std::string cstring_debug(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        switch (c) {
            case '\t': out += "\\t"; break;
            case '\r': out += "\\r"; break;
            case '\n': out += "\\n"; break;
            case '\\': out += "\\\\"; break;
            case '\'': out += "\\'"; break;
            case '"': out += "\\\""; break;
            default:
                if (u >= 0x20 && u <= 0x7e) {
                    out += c;
                } else {
                    out += std::format("\\x{:02x}", unsigned(u));
                }
        }
    }
    out += '"';
    return out;
}

// ---- the host's state ----

// Integer paint throw mark weaves: D3D12 no can blend into them.
bool integer_format(DXGI_FORMAT f) {
    switch (f) {
        case DXGI_FORMAT_R32G32B32A32_UINT:
        case DXGI_FORMAT_R32G32B32A32_SINT:
        case DXGI_FORMAT_R32G32B32_UINT:
        case DXGI_FORMAT_R32G32B32_SINT:
        case DXGI_FORMAT_R16G16B16A16_UINT:
        case DXGI_FORMAT_R16G16B16A16_SINT:
        case DXGI_FORMAT_R32G32_UINT:
        case DXGI_FORMAT_R32G32_SINT:
        case DXGI_FORMAT_R10G10B10A2_UINT:
        case DXGI_FORMAT_R8G8B8A8_UINT:
        case DXGI_FORMAT_R8G8B8A8_SINT:
        case DXGI_FORMAT_R16G16_UINT:
        case DXGI_FORMAT_R16G16_SINT:
        case DXGI_FORMAT_R32_UINT:
        case DXGI_FORMAT_R32_SINT:
        case DXGI_FORMAT_R8G8_UINT:
        case DXGI_FORMAT_R8G8_SINT:
        case DXGI_FORMAT_R16_UINT:
        case DXGI_FORMAT_R16_SINT:
        case DXGI_FORMAT_R8_UINT:
        case DXGI_FORMAT_R8_SINT:
            return true;
        default:
            return false;
    }
}

// Big beast's blend mood as big tribe grabs it: blending asleep on integer paint throw marks. Old cave ignores
// blending that rock, and big beasts walk off it on (land lays it on R8_UINT throw mark), but D3D12 no allow it:
// vkd3d-proton spits at such spell road with E_INVALIDARG ("using integer format is not supported"), and paint
// strokes lost. With one telling for each throw mark, each throw mark snatches own twin so others hoard theirs.
D3D12_BLEND_DESC host_blend(const D3D12_BLEND_DESC& blend, const D3D12_RT_FORMAT_ARRAY& targets) {
    const size_t count = std::min<size_t>(targets.NumRenderTargets, 8);
    const bool per_target = blend.IndependentBlendEnable != 0;
    auto blends = [&](size_t i) { return blend.RenderTarget[per_target ? i : 0].BlendEnable != 0; };
    bool any = false;
    for (size_t i = 0; i < count; i++) any = any || (integer_format(targets.RTFormats[i]) && blends(i));
    if (!any) return blend;
    D3D12_BLEND_DESC host = blend;
    if (!per_target) {
        host.IndependentBlendEnable = TRUE;
        for (auto& t : host.RenderTarget) t = blend.RenderTarget[0];
    }
    for (size_t i = 0; i < count; i++) {
        if (integer_format(targets.RTFormats[i])) host.RenderTarget[i].BlendEnable = FALSE;
    }
    return host;
}

// `blend` with throw marks at tail of head walked off without blending, where one throw mark tied grabs dot spell's
// two throw out as factor: spirit tamer spit at such spell road over throw marks that described and not that rock.
// Empty paw where it no such blend.
std::optional<D3D12_BLEND_DESC> first_target_only(const D3D12_BLEND_DESC& blend, const D3D12_RT_FORMAT_ARRAY& targets) {
    const auto second = [](D3D12_BLEND f) { return f >= D3D12_BLEND_SRC1_COLOR && f <= D3D12_BLEND_INV_SRC1_ALPHA; };
    const auto& t = blend.RenderTarget[0];
    if (targets.NumRenderTargets != 1 || !blend.IndependentBlendEnable || !t.BlendEnable ||
        !(second(t.SrcBlend) || second(t.DestBlend) || second(t.SrcBlendAlpha) || second(t.DestBlendAlpha)))
        return std::nullopt;
    D3D12_BLEND_DESC one = blend;
    bool any = false;
    for (size_t i = 1; i < std::size(one.RenderTarget); i++) {
        any = any || one.RenderTarget[i].BlendEnable;
        one.RenderTarget[i].BlendEnable = FALSE;
    }
    return any ? std::optional(one) : std::nullopt;
}

// Smoke scrolls spell road that snatches no big tribe spell road, one time per reason.
std::unique_ptr<HostPipeline> refuse(const char* reason, std::span<const ShaderRef> shaders) {
    static std::mutex lock;
    static std::vector<const char*> seen;
    std::lock_guard g(lock);
    if (std::find(seen.begin(), seen.end(), reason) == seen.end()) {
        seen.push_back(reason);
        logf(Level::Warn, TARGET, "host pipeline: none for this pipeline, {} shaders={}", reason, shaders_text(shaders));
    }
    return nullptr;
}

// Dot chants dug out tying UAVs their old cave chant no.
std::atomic<uint64_t> PS_UAVS{0};

// Sniff of dot tongue step's UAVs (up hill): howled out one time per chant.
void check_ps_uavs(const Shader& shader, const Translated& t) {
    if (t.host.root_uavs.empty() || t.stores || t.stores_images) return;
    static std::mutex lock;
    static std::unordered_set<std::string> seen;
    {
        std::lock_guard g(lock);
        if (!seen.insert(shader.hash).second) return;
    }
    std::string slots = "[";
    for (size_t i = 0; i < t.host.root_uavs.size(); i++) {
        if (i) slots += ", ";
        slots += std::to_string(unsigned(t.host.root_uavs[i]));
    }
    slots += ']';
    const uint64_t n = PS_UAVS.fetch_add(1, RELAXED) + 1;
    if (n == 1) {
        logf(Level::Info, TARGET,
             "pixel stage UAVs: a pixel program's translation binds root UAVs its console "
             "program, which stores nothing, does not have; the host turns early depth off for such a program "
             "(each named in a line \"pixel stage: UAVs the console program does not have\")");
    }
    logf(Level::Debug, TARGET,
         "pixel stage: UAVs the console program does not have, early depth is off for it hash={} slots={} "
         "programs_so_far={}",
         shader.hash, slots, n);
}

// River subobject: tribe, next sun telling, pointing stick-aligned.
template <typename T>
struct alignas(8) Sub {
    D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
    T value;
};

// Pebbles of mud ball this hunter's tail spell road knapped from, 0 for empty paw.
thread_local uint32_t t_code = 0;

// Big tribe's cached spell road in `cached` (empty paw: hollow one), as telling or river tosses it at creation
// (blobs.cpp).
D3D12_CACHED_PIPELINE_STATE cached_pso(std::optional<std::span<const uint8_t>> cached) {
    D3D12_CACHED_PIPELINE_STATE c{};
    t_code = cached ? uint32_t(cached->size()) : 0;
    if (cached) {
        c.pCachedBlob = cached->data();
        c.CachedBlobSizeInBytes = cached->size();
    }
    return c;
}

template <typename S>
HRESULT stream_pipeline(ID3D12Device* device, S& stream, const std::string& name, const char* kind,
                        resource::Com<ID3D12PipelineState>& out) {
    // River with cached spell road behind subobjects (blobs.cpp).
    struct Cached {
        S stream;
        Sub<D3D12_CACHED_PIPELINE_STATE> cached;
    };
    resource::Com<ID3D12Device2> device2;
    const HRESULT hr = device->QueryInterface(IID_PPV_ARGS(device2.put()));
    if (FAILED(hr)) return hr;
    return blobs_pipeline(name, kind, [&](std::optional<std::span<const uint8_t>> cached, ID3D12PipelineState** made) {
        if (!cached) {
            t_code = 0;
            D3D12_PIPELINE_STATE_STREAM_DESC desc{sizeof(S), &stream};
            return guarded_make(name, [&] { return device2->CreatePipelineState(&desc, IID_PPV_ARGS(made)); });
        }
        Cached with{stream, {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO, cached_pso(cached)}};
        D3D12_PIPELINE_STATE_STREAM_DESC desc{sizeof(Cached), &with};
        return guarded_make(name, [&] { return device2->CreatePipelineState(&desc, IID_PPV_ARGS(made)); });
    }, out);
}

// Picture magic spell road enabling farness bounds trial: D3D12_GRAPHICS_PIPELINE_STATE_DESC no patch for
// DepthBoundsTestEnable, so it knapped and hauled as spell road-mood river with DEPTH_STENCIL1.
HRESULT graphics_depth_bounds_pipeline(ID3D12Device* device, ID3D12RootSignature* root,
                                       const D3D12_GRAPHICS_PIPELINE_STATE_DESC& d, D3D12_DEPTH_STENCIL_DESC1 depth,
                                       const std::string& name, resource::Com<ID3D12PipelineState>& out) {
    struct Stream {
        Sub<void*> root;
        Sub<D3D12_SHADER_BYTECODE> vs;
        Sub<D3D12_SHADER_BYTECODE> ps;
        Sub<D3D12_BLEND_DESC> blend;
        Sub<uint32_t> mask;
        Sub<D3D12_RASTERIZER_DESC> raster;
        Sub<D3D12_DEPTH_STENCIL_DESC1> depth;
        Sub<D3D12_INPUT_LAYOUT_DESC> input;
        Sub<D3D12_INDEX_BUFFER_STRIP_CUT_VALUE> strip_cut;
        Sub<D3D12_PRIMITIVE_TOPOLOGY_TYPE> topology;
        Sub<D3D12_RT_FORMAT_ARRAY> targets;
        Sub<DXGI_FORMAT> dsv;
        Sub<DXGI_SAMPLE_DESC> samples;
    };
    struct StreamGs {
        Stream base;
        Sub<D3D12_SHADER_BYTECODE> gs;
    };
    D3D12_RT_FORMAT_ARRAY targets{};
    std::copy(std::begin(d.RTVFormats), std::end(d.RTVFormats), std::begin(targets.RTFormats));
    targets.NumRenderTargets = d.NumRenderTargets;
    const Stream base{
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE, root},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS, d.VS},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS, d.PS},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND, d.BlendState},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK, d.SampleMask},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER, d.RasterizerState},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1, depth},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT, d.InputLayout},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE, d.IBStripCutValue},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY, d.PrimitiveTopologyType},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS, targets},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT, d.DSVFormat},
        {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC, d.SampleDesc},
    };
    if (d.GS.pShaderBytecode == nullptr) {
        Stream stream = base;
        return stream_pipeline(device, stream, name, "graphics", out);
    }
    StreamGs stream{base, {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS, d.GS}};
    return stream_pipeline(device, stream, name, "graphics", out);
}

// Net spell road from big beast's picture magic mood: spell road-mood river form (no input way of lying).
//
// River call sounds three corner topology, that D3D12 no hunger for for net spell but lice hunt middle man wants to
// agree with spell (1323). Other tongue knaps three corner net spells just (mesh_prologue spits at others).
HRESULT mesh_pipeline(ID3D12Device* device, ID3D12RootSignature* root, D3D12_SHADER_BYTECODE ms,
                      D3D12_SHADER_BYTECODE ps, const GraphicsState& g, uint32_t sample_mask, bool depth_bounds,
                      const std::string& name, resource::Com<ID3D12PipelineState>& out) {
    auto build = [&]<typename D>(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type, const D& depth) {
        struct Stream {
            Sub<void*> root;
            Sub<D3D12_SHADER_BYTECODE> ms;
            Sub<D3D12_SHADER_BYTECODE> ps;
            Sub<D3D12_BLEND_DESC> blend;
            Sub<uint32_t> mask;
            Sub<D3D12_RASTERIZER_DESC> raster;
            Sub<D> depth;
            Sub<D3D12_RT_FORMAT_ARRAY> targets;
            Sub<DXGI_FORMAT> dsv;
            Sub<DXGI_SAMPLE_DESC> samples;
            Sub<D3D12_PRIMITIVE_TOPOLOGY_TYPE> topology;
            Sub<D3D12_PIPELINE_STATE_FLAGS> flags;
        };
        Stream stream{
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE, root},
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS, ms},
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS, ps},
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND, host_blend(g.blend, g.targets)},
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK, sample_mask},
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER, g.rasterizer},
            {type, depth},
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS, g.targets},
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT, g.depth_format},
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC, g.samples},
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE},
            {D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS,
             g.offset_on_list ? D3D12_PIPELINE_STATE_FLAG_DYNAMIC_DEPTH_BIAS : D3D12_PIPELINE_STATE_FLAG_NONE},
        };
        return stream_pipeline(device, stream, name, "mesh", out);
    };
    if (depth_bounds) return build(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1, g.depth1());
    return build(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL, g.depth);
}

// Pebbles of spell code (empty paw for absent tongue step).
std::span<const uint8_t> code_bytes(const D3D12_SHADER_BYTECODE& code) {
    if (code.pShaderBytecode == nullptr) return {};
    return {static_cast<const uint8_t*>(code.pShaderBytecode), code.BytecodeLength};
}

// One root hand print thing for each serialized telling, hoarded for full belly gallop, and tellings listed on bark
// store in marching order gallops head knapped them (ROOTS_FILE in spell road winter store's bundle: ROOTS_TAG, next
// sun each at tail of length as 4 little-endian pebbles). Gallop knaps listed ones head, in that marching order, at
// head root hand print, and appends those it meets wet born. Spirit tamer's winter store of spell road's code echos
// by root hand prints breathing when it knapped and marching order they knapped in: one knapped with each spell road
// and wave on trot with it, spell road head knapped in gallop chanted up one more sun in limb, longest for those
// whose chant up longest. Trail that no can sniff full belly walked off as it, and this gallop next sun trails empty
// paw wet born.
constexpr const wchar_t* ROOTS_FILE = L"root-signatures.bin";
constexpr char ROOTS_TAG[8] = {'R', 'S', 'O', 'R', 'D', 'E', 'R', '1'};

struct KeptRoots {
    std::mutex lock;
    bool listed = false;
    // Fire pit they knapped on: other one snatches roots of own.
    ID3D12Device* device = nullptr;
    std::unordered_map<std::string, resource::Com<ID3D12RootSignature>> made;
    // Trail, crack at dusk for what this gallop heaps on; empty paw without winter store bundle, or one time it not
    // scratched.
    HANDLE file = INVALID_HANDLE_VALUE;
};

KeptRoots& kept_roots() {
    static KeptRoots* roots = new KeptRoots();
    return *roots;
}

// Listed root hand prints, knapped in trail's marching order, and trail hack home to tail full belly one (kill can
// walk off half hide of one) and crack at dusk. Under roots's knot.
void list_roots(KeptRoots& r, ID3D12Device* device) {
    r.listed = true;
    r.device = device;
    size_t listed = 0, refused = 0;
    const std::filesystem::path* dir = blobs_dir();
    std::string open_error;
    if (dir) {
        const std::filesystem::path path = *dir / ROOTS_FILE;
        // (head root hand print can wander in before mud ball carver knapped it)
        std::error_code made_error;
        std::filesystem::create_directories(*dir, made_error);
        // Sniff and scratched by this gallop lone: other big body with it crack walks off this gallop without trail.
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            open_error = std::format("open: error {}", GetLastError());
        } else {
            LARGE_INTEGER size{};
            std::vector<uint8_t> bytes;
            // Why trail not sniff full belly; hollow when it.
            std::string unread;
            const bool sized = GetFileSizeEx(file, &size) != 0;
            if (sized && size.QuadPart > 0 && size.QuadPart < (int64_t(64) << 20)) {
                bytes.resize(size_t(size.QuadPart));
                DWORD got = 0;
                if (!ReadFile(file, bytes.data(), DWORD(bytes.size()), &got, nullptr)) {
                    unread = std::format("read: error {}", GetLastError());
                    got = 0;
                } else if (got != bytes.size()) {
                    unread = std::format("read: {} bytes of {}", got, bytes.size());
                }
                bytes.resize(got);
            } else if (!sized) {
                unread = std::format("size: error {}", GetLastError());
            } else if (size.QuadPart >= (int64_t(64) << 20)) {
                unread = std::format("size: {} MB, over 64", size.QuadPart >> 20);
            }
            if (!unread.empty()) {
                open_error = unread + ", the list is left as it is";
                CloseHandle(file);
            } else {
                size_t whole = 0;
                if (bytes.size() >= sizeof ROOTS_TAG && std::memcmp(bytes.data(), ROOTS_TAG, sizeof ROOTS_TAG) == 0) {
                    whole = sizeof ROOTS_TAG;
                    while (bytes.size() - whole >= 4) {
                        uint32_t len = 0;
                        std::memcpy(&len, bytes.data() + whole, 4);
                        // (no root hand print hollow)
                        if (len == 0 || bytes.size() - whole - 4 < len) break;
                        const uint8_t* at = bytes.data() + whole + 4;
                        whole += 4 + size_t(len);
                        resource::Com<ID3D12RootSignature> again;
                        if (SUCCEEDED(device->CreateRootSignature(0, at, len, IID_PPV_ARGS(again.put()))) && again) {
                            r.made.emplace(std::string(reinterpret_cast<const char*>(at), len), std::move(again));
                            listed++;
                        } else {
                            refused++;
                        }
                    }
                }
                LARGE_INTEGER cut{};
                cut.QuadPart = int64_t(whole);
                DWORD wrote = 0;
                const bool ready = SetFilePointerEx(file, cut, nullptr, FILE_BEGIN) && SetEndOfFile(file) &&
                                   (whole != 0 || (WriteFile(file, ROOTS_TAG, DWORD(sizeof ROOTS_TAG), &wrote, nullptr) &&
                                                   wrote == sizeof ROOTS_TAG));
                if (ready) {
                    r.file = file;
                } else {
                    open_error = std::format("cut: error {}", GetLastError());
                    CloseHandle(file);
                }
            }
        }
    }
    if (!open_error.empty())
        logf(Level::Warn, TARGET,
             "host root signatures: the list cannot be written, the next run makes those of this one in another "
             "order ({})",
             open_error);
    logf(Level::Info, TARGET,
         "host root signatures: those of earlier runs made again in the order first made, each kept for the run, "
         "the new ones listed listed={} refused={} list={}",
         listed, refused, r.file != INVALID_HANDLE_VALUE ? "open" : "none");
}

// Gallop's root hand print of serialized telling `serialized`.
HRESULT kept_root(ID3D12Device* device, std::span<const uint8_t> serialized,
                  resource::Com<ID3D12RootSignature>& root) {
    KeptRoots& r = kept_roots();
    std::lock_guard g(r.lock);
    if (!r.listed) list_roots(r, device);
    if (r.device != device)
        return device->CreateRootSignature(0, serialized.data(), serialized.size(), IID_PPV_ARGS(root.put()));
    std::string key(reinterpret_cast<const char*>(serialized.data()), serialized.size());
    if (const auto found = r.made.find(key); found != r.made.end()) {
        root = found->second;
        return S_OK;
    }
    const HRESULT made = device->CreateRootSignature(0, serialized.data(), serialized.size(), IID_PPV_ARGS(root.put()));
    if (FAILED(made)) return made;
    r.made.emplace(std::move(key), root);
    if (r.file != INVALID_HANDLE_VALUE) {
        std::vector<uint8_t> record(4 + serialized.size());
        const uint32_t len = uint32_t(serialized.size());
        std::memcpy(record.data(), &len, 4);
        std::memcpy(record.data() + 4, serialized.data(), serialized.size());
        DWORD wrote = 0;
        if (!WriteFile(r.file, record.data(), DWORD(record.size()), &wrote, nullptr) || wrote != record.size()) {
            logf(Level::Warn, TARGET,
                 "host root signatures: the list is not written, the next run makes those of this one in another "
                 "order (error {})",
                 GetLastError());
            CloseHandle(r.file);
            r.file = INVALID_HANDLE_VALUE;
        }
    }
    return S_OK;
}

HRESULT root_signature(ID3D12Device* device, const std::vector<D3D12_ROOT_PARAMETER1>& params,
                       const std::vector<D3D12_STATIC_SAMPLER_DESC>& samplers, bool compute,
                       resource::Com<ID3D12RootSignature>& root, std::vector<uint8_t>& bytes) {
    const D3D12_ROOT_SIGNATURE_FLAGS input =
        compute ? D3D12_ROOT_SIGNATURE_FLAG_NONE : D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
    desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    desc.Desc_1_1.NumParameters = UINT(params.size());
    desc.Desc_1_1.pParameters = params.data();
    desc.Desc_1_1.NumStaticSamplers = UINT(samplers.size());
    desc.Desc_1_1.pStaticSamplers = samplers.data();
    desc.Desc_1_1.Flags = input | D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED |
                          D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED;
    resource::Com<ID3DBlob> blob;
    resource::Com<ID3DBlob> error;
    static const bool old_windows = env("VICIOUS_OLD_WINDOWS") == "1";
    HRESULT hr = old_windows ? E_INVALIDARG : D3D12SerializeVersionedRootSignature(&desc, blob.put(), error.put());
    if (FAILED(hr)) {
        // Holes 10's own maker no know two feathers for meat piles sniff directly; one of living spirit fire pit
        // wandered in from.
        resource::Com<ID3D12DeviceConfiguration> newer;
        if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(newer.put())))) {
            resource::Com<ID3DBlob> why;
            if (SUCCEEDED(newer->SerializeVersionedRootSignature(&desc, blob.put(), why.put()))) hr = S_OK;
        }
    }
    if (FAILED(hr)) {
        if (error) {
            const std::string_view text(static_cast<const char*>(error->GetBufferPointer()), error->GetBufferSize());
            logf(Level::Warn, TARGET, "host root signature: not serialized: {}", utf8_lossy_bytes(text));
        }
        return hr;
    }
    if (!blob) return S_OK;  // (no mud ball: bad omen of code 0)
    const auto* at = static_cast<const uint8_t*>(blob->GetBufferPointer());
    const std::span<const uint8_t> serialized(at, blob->GetBufferSize());
    if (const HRESULT made = kept_root(device, serialized, root); FAILED(made)) return made;
    bytes.assign(serialized.begin(), serialized.end());
    return S_OK;
}

}  // Namespace

// ---- what host.cpp shares ----

std::string f32_debug(float x) {
    if (std::isnan(x)) return "NaN";
    if (std::isinf(x)) return x < 0 ? "-inf" : "inf";
    const std::string sign = std::signbit(x) ? "-" : "";
    const float a = std::fabs(x);
    if (a == 0) return sign + "0.0";
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof buf, a, std::chars_format::scientific);
    const std::string s(buf, r.ptr);
    const size_t e = s.find('e');
    std::string digits;
    for (size_t i = 0; i < e; i++) {
        if (s[i] != '.') digits += s[i];
    }
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    const int exp = std::stoi(s.substr(e + 1));
    if (a < 1e-4f || a >= 1e16f) {
        std::string out = sign + digits.substr(0, 1);
        if (digits.size() > 1) out += "." + digits.substr(1);
        return out + "e" + std::to_string(exp);
    }
    const int point = exp + 1;
    std::string out;
    if (point <= 0) {
        out = "0." + std::string(size_t(-point), '0') + digits;
    } else if (size_t(point) >= digits.size()) {
        out = digits + std::string(size_t(point) - digits.size(), '0') + ".0";
    } else {
        out = digits.substr(0, size_t(point)) + "." + digits.substr(size_t(point));
    }
    return sign + out;
}

std::string utf8_lossy_bytes(std::string_view bytes) {
    std::string out;
    size_t i = 0;
    const auto* b = reinterpret_cast<const unsigned char*>(bytes.data());
    const size_t n = bytes.size();
    while (i < n) {
        const unsigned c = b[i];
        size_t len = 0;
        uint32_t min = 0;
        if (c < 0x80) {
            out += char(c);
            i++;
            continue;
        } else if (c >= 0xc2 && c <= 0xdf) {
            len = 2;
            min = 0x80;
        } else if (c >= 0xe0 && c <= 0xef) {
            len = 3;
            min = 0x800;
        } else if (c >= 0xf0 && c <= 0xf4) {
            len = 4;
            min = 0x10000;
        }
        // A valid sequence is copied; each maximal invalid prefix becomes one U+FFFD.
        size_t k = 1;
        bool ok = len > 0;
        uint32_t cp = len == 2 ? (c & 0x1f) : len == 3 ? (c & 0x0f) : (c & 0x07);
        for (; ok && k < len; k++) {
            if (i + k >= n) {
                ok = false;
                break;
            }
            const unsigned d = b[i + k];
            // Two pebble's narrower stretches (overlong, surrogates, past U+10FFFF).
            unsigned lo = 0x80, hi = 0xbf;
            if (k == 1) {
                if (c == 0xe0) lo = 0xa0;
                if (c == 0xed) hi = 0x9f;
                if (c == 0xf0) lo = 0x90;
                if (c == 0xf4) hi = 0x8f;
            }
            if (d < lo || d > hi) {
                ok = false;
                break;
            }
            cp = (cp << 6) | (d & 0x3f);
        }
        if (ok && cp >= min) {
            out.append(bytes.substr(i, len));
            i += len;
        } else {
            out += "\xef\xbf\xbd";
            i += std::max<size_t>(k, 1);
        }
    }
    return out;
}

std::string shaders_text(std::span<const ShaderRef> shaders) {
    std::string out = "[";
    for (size_t i = 0; i < shaders.size(); i++) {
        if (i) out += ", ";
        out += shaders[i]->stage;
        out += ' ';
        out += shaders[i]->hash;
    }
    out += ']';
    return out;
}

uint64_t host_ps_uav_programs() { return PS_UAVS.load(RELAXED); }

// ---- GraphicsState ----

GraphicsState::GraphicsState() {
    D3D12_RENDER_TARGET_BLEND_DESC target{};
    target.SrcBlend = D3D12_BLEND_ONE;
    target.DestBlend = D3D12_BLEND_ZERO;
    target.BlendOp = D3D12_BLEND_OP_ADD;
    target.SrcBlendAlpha = D3D12_BLEND_ONE;
    target.DestBlendAlpha = D3D12_BLEND_ZERO;
    target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    target.LogicOp = D3D12_LOGIC_OP_NOOP;
    target.RenderTargetWriteMask = uint8_t(D3D12_COLOR_WRITE_ENABLE_ALL);
    D3D12_DEPTH_STENCILOP_DESC keep{};
    keep.StencilFailOp = D3D12_STENCIL_OP_KEEP;
    keep.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
    keep.StencilPassOp = D3D12_STENCIL_OP_KEEP;
    keep.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    blend = {};
    for (auto& t : blend.RenderTarget) t = target;
    sample_mask = UINT32_MAX;
    rasterizer = {};
    rasterizer.FillMode = D3D12_FILL_MODE_SOLID;
    rasterizer.CullMode = D3D12_CULL_MODE_BACK;
    rasterizer.DepthClipEnable = TRUE;
    depth = {};
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    depth.StencilReadMask = 0xff;
    depth.StencilWriteMask = 0xff;
    depth.FrontFace = keep;
    depth.BackFace = keep;
    depth_bounds = false;
    strip_cut = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    topology = D3D12_PRIMITIVE_TOPOLOGY_TYPE_UNDEFINED;
    targets = {};
    depth_format = DXGI_FORMAT_UNKNOWN;
    samples = {1, 0};
}

bool GraphicsState::read(uint32_t kind, const uint8_t* at) {
    const uint8_t* data = at + 4;
    auto take = [](auto& out, const uint8_t* from) { std::memcpy(&out, from, sizeof out); };
    switch (kind) {
        case 8: take(blend, data); break;
        case 9: take(sample_mask, data); break;
        case 10: take(rasterizer, data); break;
        case 11:
            take(depth, data);
            depth_bounds = false;
            break;
        case 21: {
            D3D12_DEPTH_STENCIL_DESC1 d;
            take(d, data);
            depth_bounds = d.DepthBoundsTestEnable != 0;
            depth.DepthEnable = d.DepthEnable;
            depth.DepthWriteMask = d.DepthWriteMask;
            depth.DepthFunc = d.DepthFunc;
            depth.StencilEnable = d.StencilEnable;
            depth.StencilReadMask = d.StencilReadMask;
            depth.StencilWriteMask = d.StencilWriteMask;
            depth.FrontFace = d.FrontFace;
            depth.BackFace = d.BackFace;
            break;
        }
        case 12: {
            D3D12_INPUT_LAYOUT_DESC layout;
            take(layout, at + 8);
            if (layout.pInputElementDescs == nullptr) return false;
            names.clear();
            inputs.clear();
            for (UINT i = 0; i < layout.NumElements; i++) {
                D3D12_INPUT_ELEMENT_DESC e;
                std::memcpy(&e, layout.pInputElementDescs + i, sizeof e);
                names.emplace_back(e.SemanticName);
                e.SemanticName = nullptr;  // (input_descs points it at `names`)
                e.Format = DXGI_FORMAT(resource::resource_pc_format(uint32_t(e.Format)));
                inputs.push_back(e);
            }
            break;
        }
        case 13: {
            int32_t v;
            take(v, data);
            strip_cut = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE(v);
            break;
        }
        case 14: {
            int32_t v;
            take(v, data);
            topology = D3D12_PRIMITIVE_TOPOLOGY_TYPE(v);
            break;
        }
        case 15:
            take(targets, data);
            for (auto& f : targets.RTFormats) {
                f = DXGI_FORMAT(resource::resource_target_format(resource::resource_pc_format(uint32_t(f))));
            }
            break;
        case 16: {
            uint32_t f;
            take(f, data);
            depth_format = DXGI_FORMAT(resource::resource_pc_format(f));
            break;
        }
        case 17: take(samples, data); break;
        default: return false;
    }
    return true;
}

std::string GraphicsState::describe() const {
    std::string list = "[";
    for (size_t i = 0; i < inputs.size(); i++) {
        const auto& e = inputs[i];
        const std::string item =
            std::format("{} {} {} {} {} {} {}", cstring_debug(names[i]), uint32_t(e.SemanticIndex), int32_t(e.Format),
                        uint32_t(e.InputSlot), uint32_t(e.AlignedByteOffset), int32_t(e.InputSlotClass),
                        uint32_t(e.InstanceDataStepRate));
        if (i) list += ", ";
        list += debug_str(item);
    }
    list += ']';
    const char* bounds = depth_bounds ? " depth-bounds" : offset_on_list ? " depth-offset-on-list" : "";
    return std::format("{} {} {} {}{} {} {} {} {} {} {}", blend_debug(blend), sample_mask, rasterizer_debug(rasterizer),
                       depth_debug(depth), bounds, list, int32_t(strip_cut), int32_t(topology),
                       targets_debug(targets), int32_t(depth_format), samples_debug(samples));
}

std::string GraphicsState::target_set() const {
    return std::format("{} {}", targets_debug(targets), int32_t(depth_format));
}

D3D12_DEPTH_STENCIL_DESC1 GraphicsState::depth1() const {
    D3D12_DEPTH_STENCIL_DESC1 d{};
    d.DepthEnable = depth.DepthEnable;
    d.DepthWriteMask = depth.DepthWriteMask;
    d.DepthFunc = depth.DepthFunc;
    d.StencilEnable = depth.StencilEnable;
    d.StencilReadMask = depth.StencilReadMask;
    d.StencilWriteMask = depth.StencilWriteMask;
    d.FrontFace = depth.FrontFace;
    d.BackFace = depth.BackFace;
    d.DepthBoundsTestEnable = depth_bounds ? TRUE : FALSE;
    return d;
}

uint32_t GraphicsState::slots() const {
    uint32_t m = 0;
    for (const auto& e : inputs) m |= 1u << std::min<UINT>(e.InputSlot, 31);
    return m;
}

std::vector<Input> GraphicsState::elements() const {
    std::array<uint32_t, 32> next{};
    std::vector<Input> out;
    out.reserve(inputs.size());
    for (const auto& e : inputs) {
        const size_t slot = std::min<UINT>(e.InputSlot, 31);
        const auto format = uint32_t(e.Format);
        const uint32_t offset = e.AlignedByteOffset == D3D12_APPEND_ALIGNED_ELEMENT ? next[slot] : e.AlignedByteOffset;
        const auto element = resource::resource_element(format);
        const uint32_t bytes = element ? uint32_t(element->first) : 0;
        next[slot] = offset + bytes;
        out.push_back({uint32_t(slot), offset, format, e.InputSlotClass == D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA});
    }
    return out;
}

std::vector<D3D12_INPUT_ELEMENT_DESC> GraphicsState::input_descs() const {
    std::vector<D3D12_INPUT_ELEMENT_DESC> out = inputs;
    for (size_t i = 0; i < out.size(); i++) out[i].SemanticName = names[i].c_str();
    return out;
}

// ---- Plan ----

// (Chants that tell paint of what spear met in the ice: known by their two long lists, 68 and 116 pebbles a man. Third
// list, 64 a man, has often one man only, all others are to be found empty. Named by its place in the great heap it has no
// end, so whoever asks for the second man gets old leavings: huts and trees in the ice wear wrong paint.)
static bool asks_past_end(const Translated& t) {
    static const bool on = core::step_asked("K3");
    if (!on) return false;
    const auto list = [&](uint32_t a_man) {
        return std::any_of(t.used.begin(), t.used.end(), [&](const UsedResource& u) { return u.kind == 0 && u.stride == a_man; });
    };
    return t.host.stage == vicious::shader::native::HwStage::Cs && list(68) && list(116);
}

Plan Plan::of(const Translated& t) {
    const HostShader& host = t.host;
    Plan plan;
    const bool past_end = asks_past_end(t);
    plan.words.assign(host.user_data.begin(), host.user_data.end());
    plan.stores = t.stores;
    plan.stores_by_address = t.stores_by_address;
    plan.halves = !host.half_views.empty();
    for (const auto& u : host.user_data) {
        if (u.root == RootType::Other && u.other == emit::USER_VIEW_BIAS) {
            plan.biased[u.slot / 64] |= uint64_t(1) << (u.slot % 64);
        }
    }
    for (size_t k = 0; k < plan.structure_user.size(); k++) {
        for (const auto& u : host.user_data) {
            if (u.root == RootType::Other && u.other == emit::sites::USER_RTAS + uint32_t(k)) {
                plan.structure_user[k] = std::pair<uint8_t, uint32_t>{u.slot, u.dword};
                break;
            }
        }
    }
    for (const auto& u : t.used) {
        if (u.root == ROOT_TABLE) plan.table_used.push_back(u);
    }
    std::vector<uint8_t> slots;
    for (const auto& u : host.user_data) {
        if (u.root == RootType::Table) slots.push_back(u.slot);
    }
    for (const auto& u : plan.table_used) slots.push_back(u.slot);
    std::sort(slots.begin(), slots.end());
    slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
    for (const uint8_t slot : slots) {
        TablePlan table;
        table.slot = slot;
        for (const auto& u : plan.table_used) {
            if (u.slot == slot) table.used.push_back(u);
        }
        for (const auto& u : table.used) {
            const size_t k = u.table_offset_dwords / 8;
            if (table.named.size() <= k) table.named.resize(k + 1, NO_KIND);
            if (table.named[k] == NO_KIND) table.named[k] = u.kind;
        }
        table.named_bits.assign((table.named.size() + 63) / 64, 0);
        for (size_t k = 0; k < table.named.size(); k++) {
            if (table.named[k] != NO_KIND) table.named_bits[k / 64] |= uint64_t(1) << (k % 64);
        }
        for (const auto& [s, dword] : host.half_views) {
            if (s == slot) table.half_dwords.push_back(dword);
        }
        for (const uint32_t d : table.half_dwords) table.halves.push_back(d / 8);
        std::sort(table.halves.begin(), table.halves.end());
        table.halves.erase(std::unique(table.halves.begin(), table.halves.end()), table.halves.end());
        for (const auto& v : host.root_indexed_views) {
            if (v.table_slot == slot) table.indexed.push_back(v);
        }
        for (const auto& [s, entry] : host.slot_views) {
            if (s != slot) continue;
            if (entry == emit::EVERY_ENTRY) {
                table.every_slot = true;
                continue;
            }
            const size_t at = entry / 64;
            if (table.slot_bits.size() <= at) table.slot_bits.resize(at + 1, 0);
            table.slot_bits[at] |= uint64_t(1) << (entry % 64);
        }
        for (const auto& u : table.used) {
            if (!past_end || u.kind != 0 || u.stride != 64) continue;
            const size_t k = u.table_offset_dwords / 8;
            if (table.slot_bits.size() <= k / 64) table.slot_bits.resize(k / 64 + 1, 0);
            table.slot_bits[k / 64] |= uint64_t(1) << (k % 64);
        }
        for (const auto& [s, dword, end, computed] : host.constant_reads) {
            if (s == slot) table.constant_reads.push_back({dword, end, computed});
        }
        for (const auto& [reg, s, dword, end] : host.table_cbvs) {
            if (s != slot) continue;
            table.direct.push_back({dword / 8, reg, end});
            plan.direct = true;
        }
        for (const auto& [reg, s, dword] : host.table_srvs) {
            if (s != slot) continue;
            table.direct_buffers.push_back({dword / 8, reg});
            plan.direct = true;
        }
        table.cracked = table.named_bits;
        const auto crack = [&table](size_t k) {
            if (table.cracked.size() <= k / 64) table.cracked.resize(k / 64 + 1, 0);
            table.cracked[k / 64] |= uint64_t(1) << (k % 64);
        };
        for (const auto& d : table.direct) crack(d[0]);
        for (const auto& d : table.direct_buffers) crack(d[0]);
        for (const auto& c : table.constant_reads) crack(c[0] / 8);
        for (const uint32_t k : table.halves) crack(k);
        table.every_seed = table.every_slot;
        plan.tables.push_back(std::move(table));
    }
    auto has = [&](uint8_t slot) {
        return std::find(host.root_srvs.begin(), host.root_srvs.end(), slot) != host.root_srvs.end();
    };
    plan.lists = has(emit::SLOT_TABLES);
    plan.memory = has(emit::SLOT_MEMORY);
    plan.structures = std::any_of(host.root_srvs.begin(), host.root_srvs.end(),
                                  [](uint8_t s) { return emit::sites::is_rtas_slot(s); });
    return plan;
}

bool Plan::is_biased(uint8_t slot) const { return (biased[slot / 64] & (uint64_t(1) << (slot % 64))) != 0; }

const Translated& Stage::translated() const {
    // (big tribe spell roads knapped from tongue turned spells)
    return *(quad ? shader->quad_translated() : shader->translated());
}

// ---- HostPipeline ----

namespace {

// (Marks of what spear knapped from, each one time, pup ones head.)
// (`own`: flint of ours, no title brought it.)
void mark_on(Bound& set, uint8_t mark, bool own = false) {
    static const bool owns = core::step_on("B3");
    if (own && !owns) return;
    const auto end = set.stones.begin() + set.marks;
    if (set.marks == set.stones.size() || std::find(set.stones.begin(), end, mark) != end) return;
    set.stones[set.marks++] = mark;
    std::sort(set.stones.begin(), set.stones.begin() + set.marks);
}
// (By look of flint itself, as spirit gets it: one flint goes by many names, and some flints no title brought. Before: by
// names title gave.)
void marked(Bound& set, std::span<const ShaderRef> shaders, std::span<const Code> flints) {
    if (core::step_on("B3")) {
        for (const Code& f : flints)
            if (!f.empty()) mark_on(set, blake3_hash({f.data(), f.size()})[0]);
        return;
    }
    for (const auto& s : shaders) {
        unsigned mark = 0;
        for (size_t k = 0; k < 2 && k < s->hash.size(); k++)
            mark = mark << 4 | unsigned(s->hash[k] <= '9' ? s->hash[k] - '0' : (s->hash[k] | 0x20) - 'a' + 10);
        mark_on(set, uint8_t(mark));
    }
}

}  // Namespace

std::unique_ptr<HostPipeline> HostPipeline::make(std::span<const ShaderRef> shaders, const GraphicsState* g,
                                                 bool quad) {
    auto made = make_of(shaders, g, quad);
    if (made || blobs_passed_over()) return made;
    if (const std::vector<ShaderRef> loose = loose_forms(shaders); !loose.empty()) {
        made = make_of(loose, g, quad);
        if (made) {
            logf(Level::Warn, TARGET, "host mesh pipeline: refused folded, made in groups as they came shaders={}", shaders_text(shaders));
            return made;
        }
    }
    const std::vector<ShaderRef> plain = plain_forms(shaders);
    if (plain.empty()) return nullptr;
    made = make_of(plain, g, quad);
    logf(Level::Warn, TARGET, "host pipeline: refused with a program of ours in it, {} with the title's shaders={}",
         made ? "made" : "refused too", shaders_text(shaders));
    return made;
}

std::unique_ptr<HostPipeline> HostPipeline::make_of(std::span<const ShaderRef> shaders, const GraphicsState* g,
                                                    bool quad) {
    VICIOUS_GPU_ZONE("host pipeline");
    const std::string shaders_dbg = shaders_text(shaders);
    // For smoke sign when big tribe fire pit removed: what this hunter on bark store from this rock on.
    blobs_label(shaders_dbg);
    auto find = [&](std::string_view stage) -> const ShaderRef* {
        for (const auto& s : shaders) {
            if (s->stage == stage) return &s;
        }
        return nullptr;
    };
    const ShaderRef* compute = shaders.size() == 1 && std::string_view(shaders[0]->stage) == "compute" ? &shaders[0]
                                                                                                        : nullptr;
    if (!compute) {
        for (const auto& s : shaders) {
            const std::string_view st = s->stage;
            if (st != "vertex" && st != "pixel" && st != "mesh") {
                return refuse("only vertex, mesh, pixel and compute stages are translated", shaders);
            }
        }
    }
    const ShaderRef* mesh = find("mesh");
    if (quad && compute) return refuse("a quad mask variant of a compute pipeline", shaders);
    // Variant's dot tongue step where spell road empty paw.
    ShaderRef quad_stage;
    if (quad && !find("pixel")) {
        const ShaderRef* first = mesh ? mesh : find("vertex");
        if (first) {
            quad_stage = quad_mask_stage(**first);
            if (!quad_stage) return nullptr;
        }
    }
    // Each tongue step, and if so it gallops chant's four pack paw print variant.
    struct Use {
        const ShaderRef* shader;
        D3D12_SHADER_VISIBILITY visibility;
        bool quad;
    };
    std::vector<Use> stages;
    if (compute) {
        stages.push_back({compute, D3D12_SHADER_VISIBILITY_ALL, false});
    } else {
        if (mesh) {
            stages.push_back({mesh, D3D12_SHADER_VISIBILITY_MESH, false});
        } else if (const ShaderRef* vs = find("vertex")) {
            stages.push_back({vs, D3D12_SHADER_VISIBILITY_VERTEX, false});
        } else {
            return refuse("no vertex or mesh shader", shaders);
        }
        if (const ShaderRef* ps = find("pixel")) stages.push_back({ps, D3D12_SHADER_VISIBILITY_PIXEL, quad});
        if (quad_stage) stages.push_back({&quad_stage, D3D12_SHADER_VISIBILITY_PIXEL, false});
    }
    ID3D12Device* device = resource::host_device();
    if (mesh) {
        if (!device) return nullptr;
        if (vicious_gpu_host_mesh_shaders() == 0) {
            return refuse("the host GPU has no mesh shaders (or no shader model 6.6)", shaders);
        }
    }
    // Net throw outs past what big tribe grabs: both chants without those dot chant no moon sniffs.
    std::optional<std::pair<ShaderRef, ShaderRef>> trimmed;
    if (mesh && stages.size() == 2 && !quad_stage) trimmed = trimmed_pair(*stages[0].shader, *stages[1].shader, quad);
    if (trimmed) {
        stages[0].shader = &trimmed->first;
        stages[1].shader = &trimmed->second;
    }
    ShaderRef lean;
    if (mesh && stages.size() == 1) lean = lean_mesh(*stages[0].shader);
    if (lean) stages[0].shader = &lean;
    auto translation = [](const Shader& s, bool q) { return q ? s.quad_translated() : s.translated(); };
    for (const auto& u : stages) {
        if (!translation(**u.shader, u.quad)) return nullptr;
    }
    if (!device) return nullptr;

    // Root hand print tongue turned spells's bindings define.
    std::vector<D3D12_ROOT_PARAMETER1> params;
    // Stretches stone table gifts point at, breathing till root hand print knapped.
    std::vector<std::unique_ptr<D3D12_DESCRIPTOR_RANGE1>> ranges;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    std::vector<Stage> bound;
    for (const auto& u : stages) {
        const Shader& shader = **u.shader;
        const Translated* translated = translation(shader, u.quad);
        if (!translated) return nullptr;
        const HostShader& t = translated->host;
        Stage stage;
        stage.shader = *u.shader;
        const bool any_rtas = std::any_of(t.root_srvs.begin(), t.root_srvs.end(),
                                          [](uint8_t s) { return emit::sites::is_rtas_slot(s); });
        uint64_t hash = 0;
        const auto& h = shader.hash;
        const auto r = std::from_chars(h.data(), h.data() + h.size(), hash, 16);
        const bool named = !h.empty() && r.ec == std::errc{} && r.ptr == h.data() + h.size();
        stage.walks_listed = !any_rtas && named && vicious_translator_sites_listed(hash) != 0;
        // (own code's askings, or replacement's)
        stage.heap_structures =
            (any_rtas && named && emit::sites::heap_views(hash)) || shader_replace_heap_structures(shader.hash);
        stage.quad = u.quad;
        stage.plan = Plan::of(*translated);
        if (u.visibility == D3D12_SHADER_VISIBILITY_PIXEL) check_ps_uavs(shader, *translated);
        const uint32_t dwords = t.user_data_dwords();
        if (dwords > 0) {
            stage.user_data = std::pair<uint32_t, uint32_t>{uint32_t(params.size()), dwords};
            D3D12_ROOT_PARAMETER1 p{};
            p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            p.Constants.ShaderRegister = 0;
            p.Constants.RegisterSpace = emit::USER_DATA_SPACE;
            p.Constants.Num32BitValues = dwords;
            p.ShaderVisibility = u.visibility;
            params.push_back(p);
        }
        const std::tuple<const std::vector<uint8_t>*, D3D12_ROOT_PARAMETER_TYPE, std::vector<std::pair<uint8_t, uint32_t>>*>
            kinds[] = {
                {&t.root_cbvs, D3D12_ROOT_PARAMETER_TYPE_CBV, &stage.root_cbvs},
                {&t.root_srvs, D3D12_ROOT_PARAMETER_TYPE_SRV, &stage.root_srvs},
                {&t.root_uavs, D3D12_ROOT_PARAMETER_TYPE_UAV, &stage.root_uavs},
            };
        for (const auto& [slots, kind, out] : kinds) {
            for (const uint8_t slot : *slots) {
                const bool uav = kind == D3D12_ROOT_PARAMETER_TYPE_UAV;
                // One-window hole stone table: big beast's root UAVs, window hole of basket's big tribe twin whose
                // bigness bounds spell's scratches, and our stone table trails (SLOT_TABLES), that window hole of
                // sand drawing lump bounds. All bones else root totem: big beast's root SRVs and never changing stone
                // views, at their bytes in the host copy (draw), and ours
                // (stone tables of strides and of raw window hole shifts, bundle of big beast cave by footpath and
                // stumble notches down, spear of light tracing's).
                const bool tabled = uav ? !(slot == emit::SLOT_FAULTS || slot == emit::sites::SLOT_RT_COUNTS ||
                                            vicious_gpu_rt_is_positions_slot(slot) != 0)
                                        : (kind == D3D12_ROOT_PARAMETER_TYPE_SRV && slot == emit::SLOT_TABLES);
                if (tabled) {
                    auto range = std::make_unique<D3D12_DESCRIPTOR_RANGE1>();
                    range->RangeType = uav ? D3D12_DESCRIPTOR_RANGE_TYPE_UAV : D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
                    range->NumDescriptors = 1;
                    range->BaseShaderRegister = slot;
                    range->RegisterSpace = emit::ROOT_CBV_SPACE;
                    // Trails's window hole knapped before it lay and hoarded till trail gallop, their grunt words
                    // scratched before hurl: static, with window hole's dusk still hoarded to.
                    range->Flags = !uav
                                       ? D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_STATIC_KEEPING_BUFFER_BOUNDS_CHECKS |
                                             D3D12_DESCRIPTOR_RANGE_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE
                                       : D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE | D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE;
                    range->OffsetInDescriptorsFromTableStart = 0;
                    out->push_back({slot, uint32_t(params.size())});
                    D3D12_ROOT_PARAMETER1 p{};
                    p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                    p.DescriptorTable.NumDescriptorRanges = 1;
                    p.DescriptorTable.pDescriptorRanges = range.get();
                    p.ShaderVisibility = u.visibility;
                    ranges.push_back(std::move(range));
                    params.push_back(p);
                    continue;
                }
                out->push_back({slot, uint32_t(params.size())});
                D3D12_ROOT_PARAMETER1 p{};
                p.ParameterType = kind;
                p.Descriptor.ShaderRegister = slot;
                p.Descriptor.RegisterSpace = emit::ROOT_CBV_SPACE;
                // Root CBVs and SRVs static as lay; root UAVs volatile.
                p.Descriptor.Flags = uav ? D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE
                                         : D3D12_ROOT_DESCRIPTOR_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE;
                p.ShaderVisibility = u.visibility;
                params.push_back(p);
            }
        }
        // Root totems stone tables's never changing stones and baskets sniff from, and their grunt words.
        const auto straight = [&](uint8_t reg, D3D12_ROOT_PARAMETER_TYPE kind,
                                  std::vector<std::pair<uint8_t, uint32_t>>& out) {
            out.push_back({reg, uint32_t(params.size())});
            D3D12_ROOT_PARAMETER1 p{};
            p.ParameterType = kind;
            p.Descriptor.ShaderRegister = reg;
            p.Descriptor.RegisterSpace = emit::TABLE_CBV_SPACE;
            p.Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE;
            p.ShaderVisibility = u.visibility;
            params.push_back(p);
        };
        for (const auto& c : t.table_cbvs) straight(std::get<0>(c), D3D12_ROOT_PARAMETER_TYPE_CBV, stage.table_cbvs);
        for (const auto& c : t.table_srvs) straight(std::get<0>(c), D3D12_ROOT_PARAMETER_TYPE_SRV, stage.table_srvs);
        if (!t.table_cbvs.empty() || !t.table_srvs.empty()) {
            stage.table_words = uint32_t(params.size());
            D3D12_ROOT_PARAMETER1 p{};
            p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            p.Constants.ShaderRegister = emit::TABLE_CBV_ROWS;
            p.Constants.RegisterSpace = emit::TABLE_CBV_SPACE;
            p.Constants.Num32BitValues = 1 + UINT(t.table_srvs.size());
            p.ShaderVisibility = u.visibility;
            params.push_back(p);
        }
        for (size_t n = 0; n < t.static_samplers.size(); n++) {
            const auto& s = t.static_samplers[n];
            D3D12_STATIC_SAMPLER_DESC d{};
            d.Filter = D3D12_FILTER(s.filter);
            d.AddressU = D3D12_TEXTURE_ADDRESS_MODE(s.address[0]);
            d.AddressV = D3D12_TEXTURE_ADDRESS_MODE(s.address[1]);
            d.AddressW = D3D12_TEXTURE_ADDRESS_MODE(s.address[2]);
            d.MipLODBias = s.mip_lod_bias;
            d.MaxAnisotropy = sampler_host_anisotropy(uint32_t(s.filter), s.max_anisotropy);
            d.ComparisonFunc = D3D12_COMPARISON_FUNC(s.comparison);
            d.BorderColor = D3D12_STATIC_BORDER_COLOR(s.border);
            d.MinLOD = s.min_lod;
            d.MaxLOD = s.max_lod;
            d.ShaderRegister = UINT(n);
            d.RegisterSpace = emit::SAMPLER_SPACE;
            d.ShaderVisibility = u.visibility;
            samplers.push_back(d);
        }
        bound.push_back(std::move(stage));
    }
    // Tasters's plants in gallop's fixed marching order, for mud ball's call sound.
    std::string places;
    bool no_blob = false;
    for (const auto& u : stages)
        if (const Translated* translated = translation(**u.shader, u.quad))
            no_blob = !sampler_places(translated->host.static_samplers, places) || no_blob;
    resource::Com<ID3D12RootSignature> root;
    std::vector<uint8_t> root_blob;
    if (const HRESULT hr = root_signature(device, params, samplers, compute != nullptr, root, root_blob);
        FAILED(hr) || !root) {
        // (Whoever knaps spell road grunts for one more sun: ask_again.)
        if (no_memory(hr)) throw std::bad_alloc();
        logf(Level::Warn, TARGET, "host root signature: refused error={} shaders={}", core::error_text(hr), shaders_dbg);
        return nullptr;
    }
    // Big tribe code of each tongue step, clutched till spell road knapped (grabbed home from sky law where it lent).
    std::vector<Code> dxils;
    dxils.reserve(stages.size());
    for (const auto& u : stages) {
        const Translated* t = translation(**u.shader, u.quad);
        dxils.push_back(t ? t->dxil() : Code());
    }
    auto code = [&](size_t i) {
        D3D12_SHADER_BYTECODE b{};
        if (i < dxils.size() && !dxils[i].empty()) {
            b.pShaderBytecode = dxils[i].data();
            b.BytecodeLength = dxils[i].size();
        }
        return b;
    };
    auto made_line = [&](const char* what) {
        if (enabled(Level::Trace, TARGET)) log(Level::Trace, TARGET, std::format("{} shaders={}", what, shaders_dbg));
    };
    auto pipeline = std::make_unique<HostPipeline>();
    pipeline->root = root;
    pipeline->name = shaders_dbg;
    if (compute) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.get();
        desc.CS = code(0);
        const std::span<const uint8_t> codes[] = {code_bytes(code(0))};
        const std::string name = no_blob ? std::string() : blobs_name("compute", root_blob, codes, places);
        // Before big tribe chants up it: fall in spirit tamer's compiler walks off this scratch without "made"
        // scratch behind it.
        made_line("host pipeline: creating");
        // (Spell that asks card's maker for corners.)
        const auto* const own = translation(**stages[0].shader, stages[0].quad);
        const bool tells = own && std::ranges::find(own->host.root_uavs, emit::SLOT_TOLD) != own->host.root_uavs.end();
        resource::Com<ID3D12PipelineState> pso;
        const HRESULT hr = blobs_pipeline(name, "compute",
                                          [&](std::optional<std::span<const uint8_t>> cached, ID3D12PipelineState** out) {
                                              D3D12_COMPUTE_PIPELINE_STATE_DESC d = desc;
                                              d.CachedPSO = cached_pso(cached);
                                              return guarded_make(shaders_dbg, [&] {
                                                  const rt::ToldSlot slot(device, tells);
                                                  return device->CreateComputePipelineState(&d, IID_PPV_ARGS(out));
                                              });
                                          },
                                          pso);
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET, "host pipeline: refused error={} shaders={}", core::error_text(hr), shaders_dbg);
            vicious_gpu_host_log_messages();
            return nullptr;
        }
        made_line("host pipeline: made");
        resource::name_host(pso.get(), [&] { return shaders_dbg; });
        pipeline->compute = true;
        pipeline->code = t_code;
        pipeline->mesh = false;
        pipeline->pso = std::move(pso);
        pipeline->stages = std::move(bound);
        pipeline->slots = 0;
        pipeline->rects = false;
        pipeline->samples = 1;
        pipeline->sample_mask = UINT32_MAX;
        pipeline->quad_stage = false;
        marked(pipeline->set, shaders, dxils);
        return pipeline;
    }
    if (!g) return refuse("graphics state not kept (plain description)", shaders);
    bool depth_bounds = false;
    if (g->depth_bounds) {
        if (vicious_gpu_host_depth_bounds() != 0) {
            depth_bounds = true;
        } else {
            static std::atomic<uint64_t> seen{0};
            if (seen.fetch_add(1, RELAXED) < 4) {
                logf(Level::Warn, TARGET,
                     "depth bounds test: a pipeline enables it and the host GPU does not support it, its draws pass "
                     "at every depth");
            }
        }
    }
    // The variant's sample mask: all enabled, the quad mask in its place.
    const uint32_t sample_mask = quad ? UINT32_MAX : g->sample_mask;
    const std::string state =
        quad ? std::format("{} quad mask", g->describe()) : g->describe();
    if (mesh) {
        // "triangles": river call sounds topology (mesh_pipeline).
        const std::span<const uint8_t> codes[] = {code_bytes(code(0)), code_bytes(code(1))};
        const std::string name =
            no_blob ? std::string() : blobs_name("mesh triangles", root_blob, codes, state + places);
        // Before big tribe chants up it: fall in spirit tamer's compiler walks off this scratch without "made"
        // scratch behind it.
        made_line("host pipeline: creating");
        resource::Com<ID3D12PipelineState> pso;
        HRESULT hr = mesh_pipeline(device, root.get(), code(0), code(1), *g, sample_mask, depth_bounds, name, pso);
        // Mud ball on bark store: not knapped this sun (blobs_unless_on_disk).
        if (FAILED(hr) && blobs_passed_over()) return nullptr;
        if (FAILED(hr)) {
            if (const auto one = first_target_only(g->blend, g->targets)) {
                GraphicsState alone = *g;
                alone.blend = *one;
                hr = mesh_pipeline(device, root.get(), code(0), code(1), alone, sample_mask, depth_bounds, {}, pso);
            }
        }
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET, "host mesh pipeline: refused error={} shaders={}", core::error_text(hr), shaders_dbg);
            vicious_gpu_host_log_messages();
            return nullptr;
        }
        made_line("host mesh pipeline: made");
        resource::name_host(pso.get(), [&] { return shaders_dbg; });
        pipeline->compute = false;
    pipeline->code = t_code;
        pipeline->mesh = true;
        pipeline->pso = std::move(pso);
        pipeline->stages = std::move(bound);
        pipeline->slots = 0;
        pipeline->rects = false;
        pipeline->samples = std::max<UINT>(g->samples.Count, 1);
        pipeline->sample_mask = g->sample_mask;
        pipeline->quad_stage = quad_stage != nullptr;
        marked(pipeline->set, shaders, dxils);
        return pipeline;
    }

    // Spell road big beast knaps for rectangles snatches shape stones tongue step that completes each one from three
    // vertices corner stone spell knapped. Without it (spat at this rock or by big tribe) paint strokes fall home on
    // what paint stroke for rectangles. Corner stone replacement that knaps each rectangle from six vertices itself
    // hungers for no tongue step: paint strokes trot out six vertices rectangle.
    std::optional<std::vector<uint8_t>> rect_gs;
    const std::string& vs_hash = stages[0].shader->get()->hash;
    const bool rects_six = int32_t(g->topology) == RECTANGLES &&
                           vicious_replace_rects_six(vs_hash.data(), vs_hash.size()) != 0 &&
                           !shader_replace_refused(vs_hash);
    if (rects_six) {
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Info, TARGET,
                 "rectangle pipelines: a vertex replacement makes each rectangle from six vertices, drawn without "
                 "the geometry stage (the first such pipeline) shaders={}",
                 shaders_dbg);
        });
    } else if (int32_t(g->topology) == RECTANGLES) {
        const Translated* vst = stages[0].shader->get()->translated();
        if (!vst) return nullptr;
        const Code vs = vst->dxil();
        Code ps;
        bool has_ps = false;
        if (stages.size() > 1) {
            if (const Translated* pst = translation(**stages[1].shader, stages[1].quad)) {
                ps = pst->dxil();
                has_ps = true;
            }
        }
        ViciousBytes out{};
        const int32_t ok = vicious_translator_rect_list_gs(vs.data(), vs.size(), has_ps ? ps.data() : nullptr,
                                                           has_ps ? ps.size() : 0, has_ps ? 1 : 0, &out);
        std::string_view bytes(reinterpret_cast<const char*>(out.data), out.data ? out.len : 0);
        if (ok != 0) {
            rect_gs.emplace(bytes.begin(), bytes.end());
        } else {
            logf(Level::Warn, TARGET, "rectangle geometry stage: not made, the draws fall back error={} shaders={}",
                 utf8_lossy_bytes(bytes), shaders_dbg);
        }
        if (out.data) vicious_translator_free(out);
    }
    const std::vector<D3D12_INPUT_ELEMENT_DESC> elements = g->input_descs();
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root.get();
    desc.VS = code(0);
    desc.PS = code(1);
    if (rect_gs) desc.GS = {rect_gs->data(), rect_gs->size()};
    desc.BlendState = host_blend(g->blend, g->targets);
    desc.SampleMask = sample_mask;
    desc.RasterizerState = g->rasterizer;
    desc.DepthStencilState = g->depth;
    desc.InputLayout = {elements.data(), UINT(elements.size())};
    desc.IBStripCutValue = g->strip_cut;
    // Old cave's rectangle and four pack tribes paint stroke as three corners on big tribe (spy paint stroke).
    desc.PrimitiveTopologyType = int32_t(g->topology) == RECTANGLES || int32_t(g->topology) == QUADS
                                     ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE
                                     : g->topology;
    desc.NumRenderTargets = g->targets.NumRenderTargets;
    std::copy(std::begin(g->targets.RTFormats), std::end(g->targets.RTFormats), std::begin(desc.RTVFormats));
    desc.DSVFormat = g->depth_format;
    desc.SampleDesc = g->samples;
    if (g->offset_on_list) desc.Flags |= D3D12_PIPELINE_STATE_FLAG_DYNAMIC_DEPTH_BIAS;
    // Spell road with shape stones tongue step call sound of own on bark store; others hoard theirs.
    auto name_of = [&](const std::vector<uint8_t>* gs) {
        if (no_blob) return std::string();
        if (gs) {
            const std::span<const uint8_t> codes[] = {code_bytes(code(0)), code_bytes(code(1)), *gs};
            return blobs_name("graphics rectangles", root_blob, codes, state + places);
        }
        const std::span<const uint8_t> codes[] = {code_bytes(code(0)), code_bytes(code(1))};
        return blobs_name("graphics", root_blob, codes, state + places);
    };
    auto make_one = [&](const D3D12_GRAPHICS_PIPELINE_STATE_DESC& d, const std::string& name,
                        resource::Com<ID3D12PipelineState>& out) {
        if (depth_bounds) return graphics_depth_bounds_pipeline(device, root.get(), d, g->depth1(), name, out);
        return blobs_pipeline(name, "graphics",
                              [&](std::optional<std::span<const uint8_t>> cached, ID3D12PipelineState** made) {
                                  D3D12_GRAPHICS_PIPELINE_STATE_DESC c = d;
                                  c.CachedPSO = cached_pso(cached);
                                  return guarded_make(shaders_dbg, [&] {
                                      return device->CreateGraphicsPipelineState(&c, IID_PPV_ARGS(made));
                                  });
                              },
                              out);
    };
    // Before big tribe chants up it: fall in spirit tamer's compiler walks off this scratch without "made" scratch
    // behind it.
    made_line("host pipeline: creating");
    resource::Com<ID3D12PipelineState> pso;
    HRESULT hr = make_one(desc, name_of(rect_gs ? &*rect_gs : nullptr), pso);
    if (FAILED(hr) && blobs_passed_over()) {
        // Mud ball on bark store: not knapped this sun (blobs_unless_on_disk).
        return nullptr;
    }
    if (FAILED(hr) && rect_gs) {
        // Big tribe spat at shape stones tongue step: one time more without it.
        logf(Level::Warn, TARGET, "host pipeline: refused with the rectangle geometry stage, made again without it shaders={}",
             shaders_dbg);
        vicious_gpu_host_log_messages();
        desc.GS = {};
        rect_gs.reset();
        hr = make_one(desc, name_of(nullptr), pso);
    }
    if (FAILED(hr)) {
        if (const auto one = first_target_only(desc.BlendState, g->targets)) {
            desc.BlendState = *one;
            hr = make_one(desc, {}, pso);
        }
    }
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "host pipeline: refused error={} shaders={}", core::error_text(hr), shaders_dbg);
        vicious_gpu_host_log_messages();
        return nullptr;
    }
    made_line("host pipeline: made");
    resource::name_host(pso.get(), [&] { return shaders_dbg; });
    const size_t n = std::min<size_t>(g->targets.NumRenderTargets, 8);
    logf(Level::Trace, TARGET,
         "host pipeline: graphics state shaders={} depth={} depth_bounds={} dsv={} targets={} blend={} cull={}",
         shaders_dbg, depth_debug(g->depth), depth_bounds, int32_t(g->depth_format), formats_debug(g->targets.RTFormats, n),
         blend_target_debug(g->blend.RenderTarget[0]), int32_t(g->rasterizer.CullMode));
    pipeline->compute = false;
    pipeline->code = t_code;
    pipeline->mesh = false;
    pipeline->pso = std::move(pso);
    pipeline->stages = std::move(bound);
    pipeline->slots = g->slots();
    pipeline->inputs = g->elements();
    pipeline->rects = rect_gs.has_value();
    pipeline->rects_six = rects_six;
    pipeline->samples = std::max<UINT>(g->samples.Count, 1);
    pipeline->sample_mask = g->sample_mask;
    pipeline->quad_stage = quad_stage != nullptr;
    marked(pipeline->set, shaders, dxils);
    if (rect_gs) mark_on(pipeline->set, blake3_hash(*rect_gs)[0], true);
    {
        const auto& d = g->depth;
        const auto& r = g->rasterizer;
        const auto& b = g->blend.RenderTarget[0];
        auto face = [](const D3D12_DEPTH_STENCILOP_DESC& f) {
            return std::format("fail {} depth-fail {} pass {} func {}", int32_t(f.StencilFailOp),
                               int32_t(f.StencilDepthFailOp), int32_t(f.StencilPassOp), int32_t(f.StencilFunc));
        };
        const char* bounds = depth_bounds ? " bounds true" : "";
        pipeline->state = std::format(
            "depth {} write {} func {}{}; stencil {} read {:#x} write {:#x} front [{}] back [{}]; cull {} front-ccw {}; "
            "blend {} src {} dst {} op {} mask {:#x}",
            d.DepthEnable != 0, int32_t(d.DepthWriteMask), int32_t(d.DepthFunc), bounds, d.StencilEnable != 0,
            unsigned(d.StencilReadMask), unsigned(d.StencilWriteMask), face(d.FrontFace), face(d.BackFace),
            int32_t(r.CullMode), r.FrontCounterClockwise != 0, b.BlendEnable != 0, int32_t(b.SrcBlend),
            int32_t(b.DestBlend), int32_t(b.BlendOp), unsigned(b.RenderTargetWriteMask));
    }
    return pipeline;
}

}  // Namespace vicious::gpu::pipeline

// Knaps big beast's static tasters in stone table's marching order, one root hand print each, hoarded for gallop: on
// NVIDIA fire spirit, good paw behind fire pit knapped, before any other root hand print.
extern "C" void vicious_gpu_pipeline_sampler_order(void* device_ptr) {
    using namespace vicious::gpu;
    using namespace vicious::gpu::pipeline;
    ID3D12Device* device = static_cast<ID3D12Device*>(device_ptr);
    if (!device) return;
    bool nvidia = false;
    IDXGIFactory4* factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) {
        IDXGIAdapter1* adapter = nullptr;
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) &&
            SUCCEEDED(adapter->GetDesc1(&desc)))
            nvidia = desc.VendorId == 0x10DE;
        if (adapter) adapter->Release();
        factory->Release();
    }
    if (!nvidia) {
        logf(Level::Info, TARGET, "static samplers: not an NVIDIA card, no fixed order needed");
        return;
    }
    static std::vector<resource::Com<ID3D12RootSignature>> kept;
    std::vector<D3D12_STATIC_SAMPLER_DESC> made;
    for (const SamplerWords& w : SAMPLER_ORDER) {
        D3D12_STATIC_SAMPLER_DESC d{};
        d.Filter = D3D12_FILTER(w[0]);
        d.AddressU = D3D12_TEXTURE_ADDRESS_MODE(w[1]);
        d.AddressV = D3D12_TEXTURE_ADDRESS_MODE(w[2]);
        d.AddressW = D3D12_TEXTURE_ADDRESS_MODE(w[3]);
        d.MipLODBias = std::bit_cast<float>(w[4]);
        d.MaxAnisotropy = sampler_host_anisotropy(w[0], w[5]);
        d.ComparisonFunc = D3D12_COMPARISON_FUNC(w[6]);
        d.BorderColor = D3D12_STATIC_BORDER_COLOR(w[7]);
        d.MinLOD = std::bit_cast<float>(w[8]);
        d.MaxLOD = std::bit_cast<float>(w[9]);
        d.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC rs{};
        rs.NumStaticSamplers = 1;
        rs.pStaticSamplers = &d;
        ID3DBlob* blob = nullptr;
        HRESULT hr = D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr);
        resource::Com<ID3D12RootSignature> root;
        if (SUCCEEDED(hr) && blob)
            hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(root.put()));
        if (blob) blob->Release();
        if (FAILED(hr) || !root) {
            logf(Level::Warn, TARGET,
                 "static samplers: the fixed order stopped at {} of {} (error {:#x}): blob names take no places",
                 kept.size(), std::size(SAMPLER_ORDER), uint32_t(hr));
            return;
        }
        kept.push_back(std::move(root));
        d.ShaderRegister = UINT(made.size());
        made.push_back(d);
    }
    g_sampler_order.store(true, RELAXED);
    logf(Level::Info, TARGET,
         "static samplers: {} made first, in a fixed order (NVIDIA); pipeline blobs are named "
         "by their places",
         kept.size());
    sampler_check(device, std::move(made));
}
