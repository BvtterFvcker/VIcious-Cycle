// Fog and smoke without pattern of four (VICIOUS_EVEN_FOG=1, man's choice).
//
// Big beast traces one point in four of fog and smoke in sunrise and grabs others from sunrises before. Where glow in
// them drags, wet born and grey differ in pattern that wanders in one more sun each four points. Five points in row
// with chews together 1, 2, 2, 2, 1 it no more: one dance grabs them along rows, two along columns, good paw at tail
// of chant that drops sunrise's fog in one pack. Point far before or at tail of tallys for empty paw, so cliffs of
// what stands in fog stay. Just painting big beast trots on with skin shed, not one it hoards for one behind sunrise,
// so empty paw heaps on up.
#include "gpu/draw/draw.h"

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpuresource.h"
#include "gpu/commands/barriers.h"
#include "gpu/descriptor/host.h"
#include "gpu/mirror/shared.h"
#include "gpu/pipeline/firstset.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::draw {

namespace {

using resource::Com;

const Object* obj(size_t p) { return reinterpret_cast<const Object*>(p); }

// Where chant's stone table (root gift 1) paintings, in totems of eight four pebbles: how far away things, glow in
// fog, how much spied thru it. Tiled form them one further.
constexpr size_t SLOT = 1;
constexpr uint32_t DEPTH_AT = 14, LIGHT_AT = 21, CLEAR_AT = 24, DWORDS = 8;
constexpr DXGI_FORMAT LIGHT = DXGI_FORMAT_R32_UINT, CLEAR = DXGI_FORMAT_R10G10B10A2_UNORM, DEPTH = DXGI_FORMAT_R32_FLOAT;
// Window holes of dance (three sniff, two scratched), two dances gallop, and gallops whose window holes hoarded in
// meat pile: more than sunrises fire spirit at tail of.
constexpr uint32_t VIEWS = 5, KEPT_RUNS = 19;
// (meat pile tosses more than 64 just by full belly sixty-fours.)
constexpr uint32_t PLACES = 192;
static_assert(VIEWS * 2 * KEPT_RUNS <= PLACES && PLACES % 64 == 0);
constexpr const char* SAID = "vicious_gpu::host";
constexpr size_t POOL_PICTURES = 8;
constexpr uint32_t MAKES = 64;

constexpr std::string_view SOURCE = R"hlsl(
#define RS "RootConstants(num32BitConstants=4, b0), DescriptorTable(SRV(t0, numDescriptors=3), UAV(u0, numDescriptors=2))"
cbuffer C : register(b0) { int2 along; uint2 size; };
Texture2D<uint> light : register(t0);
Texture2D<float4> clear : register(t1);
Texture2D<float> depths : register(t2);
RWTexture2D<uint> light_out : register(u0);
RWTexture2D<unorm float4> clear_out : register(u1);

static const float SHARES[5] = { 0.125, 0.25, 0.25, 0.25, 0.125 };
// How far a point may be before or behind, as a part of how far away it is,
// and at least (metres); so far away it is the sky, wherever it is.
static const float FURTHER = 0.1, LEAST = 0.05, SKY = 1e4;

// Nine bits each and one exponent for the three.
float3 unpacked(uint p) {
    return float3(uint3(p, p >> 9, p >> 18) & 511u) * asfloat(((p >> 27) + 103u) << 23);
}
uint packed(float3 c) {
    c = clamp(c, 0.0, 65408.0);
    const float peak = max(asfloat(0x37800000u), max(c.r, max(c.g, c.b)));
    const uint bias = (asuint(peak) + 0x07804000u) & 0x7f800000u;
    precise float3 mantissa = c + asfloat(bias);
    const uint3 m = asuint(mantissa) & 511u;
    return m.r | (m.g << 9) | (m.b << 18) | ((bias << 4) + 0x10000000u);
}

[RootSignature(RS)]
[numthreads(8, 8, 1)]
void main(uint2 id : SV_DispatchThreadID) {
    if (any(id >= size)) return;
    const int2 q = int2(id), last = int2(size) - 1;
    const float depth = depths[q], reach = max(depth * FURTHER, LEAST);
    const float4 own = clear[q];
    float3 lit = 0, through = 0;
    float total = 0;
    [unroll] for (int i = -2; i <= 2; ++i) {
        const int2 p = clamp(q + along * i, int2(0, 0), last);
        const float there = depths[p];
        if (i != 0 && !(abs(there - depth) < reach || min(there, depth) > SKY)) continue;
        lit += SHARES[i + 2] * unpacked(light[p]);
        through += SHARES[i + 2] * clear[p].rgb;
        total += SHARES[i + 2];
    }
    light_out[q] = packed(lit / total);
    // (The last number says how sure the title is of a point, and is its own.)
    clear_out[q] = float4(through / total, own.a);
}
)hlsl";

struct Gear {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pass;
    std::mutex lock;
    Com<ID3D12Resource> light, clear;
    uint32_t width = 0, height = 0, makes = 0;
    uint64_t runs = 0;
    std::unordered_map<const descriptor::HostHeap*, uint32_t> slots;
};

bool wanted() {
    static const bool on = env("VICIOUS_EVEN_FOG") == "1";
    return on;
}

void bytes_into(void* ctx, const uint8_t* bytes, size_t len) {
    static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len);
}

// Dance, knapped one time; empty paw where it no can.
Gear* gear() {
    static Gear* const made = []() -> Gear* {
        ID3D12Device* device = resource::host_device();
        if (!wanted() || !device) return nullptr;
        std::vector<uint8_t> code;
        int32_t failed = 0;
        if (vicious_gpu_planes_compile(SOURCE.data(), SOURCE.size(), "main", "cs_5_1", bytes_into, &code, &failed) == 0)
            return nullptr;
        auto g = std::make_unique<Gear>();
        HRESULT hr = device->CreateRootSignature(0, code.data(), code.size(), IID_PPV_ARGS(g->root.put()));
        if (SUCCEEDED(hr)) {
            D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
            d.pRootSignature = g->root.get();
            d.CS = {code.data(), code.size()};
            hr = device->CreateComputePipelineState(&d, IID_PPV_ARGS(g->pass.put()));
        }
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET, "smoother fog: the host refused the pass, the fog stays the title's error={}",
                 resource::resource_error_text(hr));
            return nullptr;
        }
        return g.release();
    }();
    return made;
}

// Hide painting at plant of chant's stone table, full belly and in `format`.
ID3D12Resource* viewed(const State& state, uint32_t at, DXGI_FORMAT format) {
    const auto view = state.table_view(true, SLOT, at * DWORDS);
    if (!view || (view->kind != descriptor::ViewKind::Shader && view->kind != descriptor::ViewKind::Unordered)) return nullptr;
    // (Of telling: weave, flat hide painting, largest bigness.)
    const bool read = view->kind == descriptor::ViewKind::Shader;
    if (!(view->flags & 1) || view->words[0] != uint32_t(format) || view->words[1] != 4 || view->words[read ? 3 : 2] != 0) return nullptr;
    const void* const r = reinterpret_cast<const void*>(uintptr_t(view->a));
    if (!resource::resource_is_resource(r)) return nullptr;
    ID3D12Resource* const* host = resource::resource_host_resource(static_cast<const Object*>(r));
    if (!host || !*host) return nullptr;
    const D3D12_RESOURCE_DESC d = (*host)->GetDesc();
    return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.DepthOrArraySize == 1 && d.SampleDesc.Count == 1 ? *host : nullptr;
}

bool textures_for(Gear& g, ID3D12Device* device, uint32_t width, uint32_t height) {
    if (g.light && g.width == width && g.height == height) return true;
    g.light = {};
    g.clear = {};
    if (g.makes >= MAKES) return false;
    g.makes++;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = width;
    d.Height = height;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    std::array<Com<ID3D12Resource>, 2> made;
    for (size_t i = 0; i < made.size(); ++i) {
        d.Format = i ? CLEAR : LIGHT;
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON,
                                                           nullptr, IID_PPV_ARGS(made[i].put()));
        if (FAILED(hr)) {
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "smoother fog: a texture of {}x{} was refused error={}", width,
                                   height, resource::resource_error_text(hr)));
            g.makes = MAKES;
            return false;
        }
        vicious_gpu_hostmem_committed(POOL_PICTURES, &heap, made[i].get());
        resource::name_host(made[i].get(), [] { return std::string("the evened fog's own"); });
    }
    g.light = std::move(made[0]);
    g.clear = std::move(made[1]);
    g.width = width;
    g.height = height;
    return true;
}

}  // Namespace

// At tail of chant that drops sunrise's fog in one pack, whose paintings still as it scratched them (`further`: how
// many plants stone table them on). Walks off trail's counting magic mood to hurled one more sun.
void State::even_fog(const HostList& list, uint32_t further) {
    Gear* const g = gear();
    if (!g || heaps[0] == 0) return;
    ID3D12Resource* const light = viewed(*this, LIGHT_AT + further, LIGHT);
    ID3D12Resource* const clear = viewed(*this, CLEAR_AT + further, CLEAR);
    ID3D12Resource* const depths = viewed(*this, DEPTH_AT + further, DEPTH);
    descriptor::HostHeap* const heap = descriptor::descriptor_heap(obj(heaps[0])).host();
    ID3D12Device* const device = resource::host_device();
    if (!light || !clear || !depths) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "smoother fog: not the pictures looked for (light {}, clearness {}, depth {}), the "
                                                    "fog stays the title's", light != nullptr, clear != nullptr, depths != nullptr));
        return;
    }
    if (!heap || !device) return;
    const D3D12_RESOURCE_DESC size = light->GetDesc();
    for (ID3D12Resource* const other : {clear, depths}) {
        const D3D12_RESOURCE_DESC d = other->GetDesc();
        if (d.Width != size.Width || d.Height != size.Height) {
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "smoother fog: pictures of two sizes ({}x{} and {}x{}), the fog stays the title's",
                                   size.Width, size.Height, d.Width, d.Height));
            return;
        }
    }
    const uint32_t width = uint32_t(size.Width), height = size.Height;
    Com<ID3D12Resource> own_light, own_clear;
    uint32_t first = 0;
    {
        std::lock_guard hold(g->lock);
        if (!textures_for(*g, device, width, height)) return;
        auto it = g->slots.find(heap);
        if (it == g->slots.end()) {
            const auto taken = heap->take_dynamic(PLACES);
            if (!taken) {
                VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "smoother fog: no {} places free in the table's heap, the fog stays the title's", PLACES));
                return;
            }
            it = g->slots.emplace(heap, *taken).first;
        }
        first = it->second + uint32_t(g->runs++ % KEPT_RUNS) * VIEWS * 2;
        own_light = g->light;
        own_clear = g->clear;
    }
    ID3D12Resource* const shown[2][VIEWS] = {{light, clear, depths, own_light.get(), own_clear.get()},
                                             {own_light.get(), own_clear.get(), depths, light, clear}};
    constexpr DXGI_FORMAT FORMATS[VIEWS] = {LIGHT, CLEAR, DEPTH, LIGHT, CLEAR};
    for (uint32_t pass = 0; pass < 2; pass++)
        for (uint32_t k = 0; k < VIEWS; k++) {
            list.keep(shown[pass][k]);
            const auto at = heap->cpu_at(first + pass * VIEWS + k);
            if (k < 3) {
                D3D12_SHADER_RESOURCE_VIEW_DESC v{};
                v.Format = FORMATS[k];
                v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                v.Texture2D.MipLevels = 1;
                device->CreateShaderResourceView(shown[pass][k], &v, at);
            } else {
                D3D12_UNORDERED_ACCESS_VIEW_DESC v{};
                v.Format = FORMATS[k];
                v.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
                device->CreateUnorderedAccessView(shown[pass][k], nullptr, &v, at);
            }
        }

    using namespace commands;
    // Scratched by chant, next sun sniff by one; and home.
    const auto to_read = [](ID3D12Resource* t) {
        return barriers_layer_whole(t, {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_UNORDERED_ACCESS, ACCESS_SHADER_RESOURCE},
                                    {LAYOUT_UNORDERED_ACCESS, LAYOUT_SHADER_RESOURCE}, 0);
    };
    const auto to_write = [](ID3D12Resource* t) {
        return barriers_layer_whole(t, {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_SHADER_RESOURCE, ACCESS_UNORDERED_ACCESS},
                                    {LAYOUT_SHADER_RESOURCE, LAYOUT_UNORDERED_ACCESS}, 0);
    };
    const auto from_common = [](ID3D12Resource* t) {
        return barriers_layer_whole(t, {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_COMMON, ACCESS_UNORDERED_ACCESS},
                                    {LAYOUT_COMMON, LAYOUT_UNORDERED_ACCESS}, 0);
    };
    const auto to_common = [](ID3D12Resource* t) {
        return barriers_layer_whole(t, {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING}, {ACCESS_SHADER_RESOURCE, ACCESS_COMMON},
                                    {LAYOUT_SHADER_RESOURCE, LAYOUT_COMMON}, 0);
    };
    const Texture before[4] = {to_read(light), to_read(clear), from_common(own_light.get()), from_common(own_clear.get())};
    const Texture between[4] = {to_read(own_light.get()), to_read(own_clear.get()), to_write(light), to_write(clear)};
    const Texture after[2] = {to_common(own_light.get()), to_common(own_clear.get())};
    ID3D12GraphicsCommandList* const l = list.list;
    l->SetComputeRootSignature(g->root.get());
    pipeline::set_ours(l, g->pass.get());
    for (uint32_t pass = 0; pass < 2; pass++) {
        const uint32_t words[4] = {pass == 0, pass == 1, width, height};
        barriers_record_layer(l, nullptr, 0, pass ? between : before, 4);
        l->SetComputeRoot32BitConstants(0, 4, words, 0);
        l->SetComputeRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{heap->gpu_handle(first + pass * VIEWS)});
        l->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    }
    barriers_record_layer(l, nullptr, 0, after, 2);
    host_pipeline = 0;
    host_roots[1] = 0;
    static std::atomic<bool> said{false};
    if (!said.exchange(true, std::memory_order_relaxed))
        logf(Level::Info, SAID, "smoother fog: fog and smoke evened out size={}x{}", width, height);
}

}  // Namespace vicious::gpu::draw
