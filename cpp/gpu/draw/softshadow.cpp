// The edge of a moving shadow, without its dots.
//
// The title's sun shadow mask (R8, the square root of the light, one texel a
// pixel of the render size) has soft edges made by chance: the 18 programs
// that write it (CS_ShadowRenderTiled...) turn a pixel's few depth compares by
// a noise picture's angle, so a pixel of a soft edge is nearly black or nearly
// white, and leave it to the upscaler to average the frames. It does where the
// shadow stands. Where a car takes its shadow along, each frame's edge is new:
// the dots stay in the picture, at the shadow's front and under the bumper.
//
// Right ahead of the first program that reads the mask
// (CS_ShadowRevealTilesInitial) one pass looks at each pixel whose 5x5
// neighbours are not all lit or all dark: their mean light against the mean
// at the same place of the ground a frame ago (the motion vectors). Where it
// changed the shadow moved, and the pixel gets the mean of the neighbours on
// its own surface (the depths on one plane), weighted to the middle. Where it
// did not, and where fewer than 15 of the 25 are on its surface (leaves, wires),
// the pixel stays as the title made it: a standing shadow is as sharp as ever.
//
// The pass writes textures of ours; the mask is copied over from there and is
// back in the layout the title's readers know it in. No program of the title
// is changed. It runs with the native shader set only: the title's own set draws the
// title's own picture. VICIOUS_SOFT_SHADOWS=1 runs it with either, 0 with neither.
#include "gpu/draw/draw.h"

#include <array>
#include <atomic>
#include <format>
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
#include "gpu/resource/resource.h"

namespace vicious::gpu::draw {

namespace {

using resource::Com;

const Object* obj(size_t p) { return reinterpret_cast<const Object*>(p); }

// Where the title's tables hold the views, in dwords: the tile classifier's
// motion vectors (root parameter 1), the first reader's mask and depth (0).
constexpr size_t MOTION_SLOT = 1, MASK_SLOT = 0;
constexpr uint32_t MOTION_AT = 64, MASK_AT = 760, DEPTH_AT = 992;
// Views of a pass (four read, two written), and the passes whose views are
// kept in a heap: more than the frames the card is behind.
constexpr uint32_t VIEWS = 6, KEPT_PASSES = 4;
// Where the pass says what it does: the draws' own name is quiet but for warnings.
constexpr const char* SAID = "vicious_gpu::host";
// The account's pool of the layer's own pictures.
constexpr size_t POOL_PICTURES = 8;
// Most times our textures are made anew.
constexpr uint32_t MAKES = 64;

constexpr std::string_view SOURCE = R"hlsl(
#define RS "RootConstants(num32BitConstants=4, b0), DescriptorTable(SRV(t0, numDescriptors=4), UAV(u0, numDescriptors=2)), StaticSampler(s0, filter=FILTER_MIN_MAG_LINEAR_MIP_POINT, addressU=TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_CLAMP)"
cbuffer C : register(b0) { uint2 size; uint have; uint unused; };
Texture2D<float> mask : register(t0);
Texture2D<float> depth : register(t1);
Texture2D<float2> motion : register(t2);
Texture2D<float> before : register(t3);
RWTexture2D<unorm float> made : register(u0);
RWTexture2D<unorm float> means : register(u1);
SamplerState linear_clamp : register(s0);

// The group's 8x8 pixels and two more on each side.
#define ROW 12
groupshared float light[ROW * ROW];

// The change of the mean from which a pixel is smoothed, and from which wholly.
static const float LEAST = 0.06, WHOLE = 0.2;
static const float WEIGHT[5] = { 1, 4, 6, 4, 1 };

float depth_at(int2 at) { return abs(depth.Load(int3(clamp(at, 0, int2(size) - 1), 0))); }

[RootSignature(RS)]
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 inside : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    const int2 last = int2(size) - 1, from = int2(group.xy) * 8 - 2;
    for (uint k = index; k < ROW * ROW; k += 64) {
        const float v = mask.Load(int3(clamp(from + int2(k % ROW, k / ROW), 0, last), 0));
        light[k] = v * v;
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(id.xy >= size)) return;

    const uint corner = inside.y * ROW + inside.x;
    float sum = 0;
    [unroll] for (uint y = 0; y < 5; y++)
        [unroll] for (uint x = 0; x < 5; x++) sum += light[corner + y * ROW + x];
    const float mean = sum / 25;
    means[id.xy] = mean;
    float value = mask.Load(int3(id.xy, 0));
    [branch] if (have != 0 && sum > 0 && sum < 25) {
        const float2 was = (float2(id.xy) + 0.5 + motion.Load(int3(id.xy, 0))) / float2(size);
        // (What was outside the picture has no past: the upscaler has none either.)
        const float change = any(was != saturate(was))
            ? 1.0
            : saturate((abs(mean - before.SampleLevel(linear_clamp, was, 0)) - LEAST) / (WHOLE - LEAST));
        [branch] if (change > 0) {
            const int2 at = int2(id.xy);
            const float z = depth_at(at);
            // The surface's slope: each way from the nearer of the two neighbours.
            const float right = depth_at(at + int2(1, 0)) - z, left = z - depth_at(at - int2(1, 0));
            const float down = depth_at(at + int2(0, 1)) - z, up = z - depth_at(at - int2(0, 1));
            const float2 slope = float2(abs(right) < abs(left) ? right : left, abs(down) < abs(up) ? down : up);
            float all = 0, weights = 0;
            uint same = 0;
            [loop] for (uint i = 0; i < 25; i++) {
                const int2 to = int2(i % 5, i / 5) - 2;
                if (abs(depth_at(at + to) - (z + dot(slope, float2(to)))) >= z * 0.01 + 1e-9) continue;
                const float w = WEIGHT[to.x + 2] * WEIGHT[to.y + 2];
                all += w * light[corner + i / 5 * ROW + i % 5];
                weights += w;
                same++;
            }
            if (same >= 15) value = sqrt(lerp(value * value, all / weights, change));
        }
    }
    made[id.xy] = value;
}
)hlsl";

// The title's motion vectors, from the last time its classifier of the
// shadow's tiles ran.
std::mutex MOTION_LOCK;
Com<ID3D12Resource> MOTION;

struct Gear {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pass;
    std::mutex lock;
    // The new mask, and the means of this frame and the last in turn.
    Com<ID3D12Resource> made, means[2];
    uint32_t width = 0, height = 0, makes = 0;
    // Passes run, passes run since the textures were made, and the frame of
    // the last.
    uint64_t runs = 0, since_made = 0, frame = UINT64_MAX;
    // Our slots in each host view heap: VIEWS for each of KEPT_PASSES.
    std::unordered_map<const descriptor::HostHeap*, uint32_t> slots;
};

bool wanted() {
    static const bool on = [] {
        const std::string said = env("VICIOUS_SOFT_SHADOWS");
        return said == "1" || (said != "0" && env("VICIOUS_SHADERS") == "native");
    }();
    return on;
}

void bytes_into(void* ctx, const uint8_t* bytes, size_t len) {
    static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len);
}

Gear* gear() {
    static Gear* const made = []() -> Gear* {
        ID3D12Device* device = resource::host_device();
        if (!wanted() || !device) return nullptr;
        std::vector<uint8_t> code;
        int32_t failed = 0;
        // (A refusal is said there.)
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
            logf(Level::Warn, TARGET, "soft shadows: moving shadows keep their dots, the host refused the pass error={}",
                 resource::resource_error_text(hr));
            return nullptr;
        }
        return g.release();
    }();
    return made;
}

// The host texture of the shader view at dword `at` of the table of root
// parameter `slot`; null for any other view.
ID3D12Resource* viewed(const State& state, size_t slot, uint32_t at) {
    const auto view = state.table_view(true, slot, at);
    if (!view || view->kind != descriptor::ViewKind::Shader) return nullptr;
    const void* const r = reinterpret_cast<const void*>(uintptr_t(view->a));
    if (!resource::resource_is_resource(r)) return nullptr;
    ID3D12Resource* const* host = resource::resource_host_resource(static_cast<const Object*>(r));
    return host ? *host : nullptr;
}

// Whether `texture` is one whole picture of format `typed`, or of `typeless`.
bool picture(ID3D12Resource* texture, DXGI_FORMAT typed, DXGI_FORMAT typeless) {
    if (!texture) return false;
    const D3D12_RESOURCE_DESC d = texture->GetDesc();
    return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.DepthOrArraySize == 1 && d.MipLevels == 1 &&
           d.SampleDesc.Count == 1 && (d.Format == typed || d.Format == typeless);
}

// Our textures at the mask's size (under the gear's lock). False if the host
// refused one, or the size changed too often.
bool textures_for(Gear& g, ID3D12Device* device, uint32_t width, uint32_t height) {
    if (g.made && g.width == width && g.height == height) return true;
    g.made = {};
    g.since_made = 0;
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
    d.Format = DXGI_FORMAT_R8_UNORM;
    d.SampleDesc.Count = 1;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    std::array<Com<ID3D12Resource>, 3> made;
    for (auto& t : made) {
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON,
                                                           nullptr, IID_PPV_ARGS(t.put()));
        if (FAILED(hr)) {
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "soft shadows: a texture of {}x{} was refused error={}", width,
                                   height, resource::resource_error_text(hr)));
            g.makes = MAKES;
            return false;
        }
        vicious_gpu_hostmem_committed(POOL_PICTURES, &heap, t.get());
        resource::name_host(t.get(), [] { return std::string("the moving shadows' own"); });
    }
    g.made = std::move(made[0]);
    g.means[0] = std::move(made[1]);
    g.means[1] = std::move(made[2]);
    g.width = width;
    g.height = height;
    return true;
}

}  // namespace

// At the title's classifier of the shadow's tiles, which reads the frame's
// motion vectors: they are noted.
void State::note_motion() {
    if (!wanted()) return;
    ID3D12Resource* const texture = viewed(*this, MOTION_SLOT, MOTION_AT);
    if (!picture(texture, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R16G16_TYPELESS)) {
        VICIOUS_DRAW_ONCE(logf(Level::Info, SAID, "soft shadows: no motion vectors where they are looked for"));
        return;
    }
    std::lock_guard hold(MOTION_LOCK);
    if (MOTION.get() != texture) MOTION = Com<ID3D12Resource>::share(texture);
}

// Ahead of the first program that reads the shadow mask, already bound: the
// pass, once a frame. True if it was recorded: the list has its state then,
// not the title's.
bool State::soften_shadows(const HostList& list) {
    Gear* const g = gear();
    if (!g || heaps[0] == 0) return false;
    ID3D12Resource* const mask = viewed(*this, MASK_SLOT, MASK_AT);
    ID3D12Resource* const depths = viewed(*this, MASK_SLOT, DEPTH_AT);
    const Com<ID3D12Resource> motion = [] {
        std::lock_guard hold(MOTION_LOCK);
        return MOTION;
    }();
    if (!picture(mask, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_TYPELESS) ||
        !picture(depths, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_TYPELESS) || !motion) {
        VICIOUS_DRAW_ONCE(logf(Level::Info, SAID, "soft shadows: no mask, depth or motion vectors where they are "
                                                    "looked for, the shadows stay as they are"));
        return false;
    }
    const D3D12_RESOURCE_DESC size = mask->GetDesc();
    for (ID3D12Resource* const other : {depths, motion.get()}) {
        const D3D12_RESOURCE_DESC d = other->GetDesc();
        if (d.Width != size.Width || d.Height != size.Height) return false;
    }
    descriptor::HostHeap* const heap = descriptor::descriptor_heap(obj(heaps[0])).host();
    ID3D12Device* const device = resource::host_device();
    if (!heap || !device) return false;

    const uint32_t width = uint32_t(size.Width), height = size.Height;
    const uint64_t frame = mirror::frame_current();
    Com<ID3D12Resource> made, means, before;
    uint32_t first = 0;
    uint32_t words[4] = {width, height, 0, 0};
    {
        std::lock_guard hold(g->lock);
        if (g->frame == frame || !textures_for(*g, device, width, height)) return false;
        auto it = g->slots.find(heap);
        if (it == g->slots.end()) {
            const auto taken = heap->take_dynamic(VIEWS * KEPT_PASSES);
            if (!taken) return false;
            it = g->slots.emplace(heap, *taken).first;
        }
        first = it->second + uint32_t(g->runs % KEPT_PASSES) * VIEWS;
        made = g->made;
        means = g->means[g->runs & 1];
        before = g->means[(g->runs & 1) ^ 1];
        words[2] = g->since_made > 0 ? 1 : 0;
        g->runs++;
        g->since_made++;
        g->frame = frame;
    }
    struct Shown {
        ID3D12Resource* texture;
        DXGI_FORMAT format;
    };
    const Shown shown[VIEWS] = {{mask, DXGI_FORMAT_R8_UNORM},           {depths, DXGI_FORMAT_R32_FLOAT},
                                {motion.get(), DXGI_FORMAT_R16G16_FLOAT}, {before.get(), DXGI_FORMAT_R8_UNORM},
                                {made.get(), DXGI_FORMAT_R8_UNORM},     {means.get(), DXGI_FORMAT_R8_UNORM}};
    for (uint32_t k = 0; k < VIEWS; k++) {
        list.keep(shown[k].texture);
        if (k < 4) {
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};
            v.Format = shown[k].format;
            v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            v.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(shown[k].texture, &v, heap->cpu_at(first + k));
        } else {
            D3D12_UNORDERED_ACCESS_VIEW_DESC v{};
            v.Format = shown[k].format;
            v.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
            device->CreateUnorderedAccessView(shown[k].texture, nullptr, &v, heap->cpu_at(first + k));
        }
    }

    using namespace commands;
    // (The mask is in the layout the title's readers have it in; ours rest in
    // the common one.)
    const Texture to_write[2] = {
        barriers_layer_whole(made.get(), {SYNC_COPY, SYNC_COMPUTE_SHADING}, {ACCESS_COMMON, ACCESS_UNORDERED_ACCESS},
                             {LAYOUT_COMMON, LAYOUT_UNORDERED_ACCESS}, 0),
        barriers_layer_whole(means.get(), {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING},
                             {ACCESS_COMMON, ACCESS_UNORDERED_ACCESS}, {LAYOUT_COMMON, LAYOUT_UNORDERED_ACCESS}, 0)};
    const Texture to_copy[3] = {
        barriers_layer_whole(made.get(), {SYNC_COMPUTE_SHADING, SYNC_COPY}, {ACCESS_UNORDERED_ACCESS, ACCESS_COPY_SOURCE},
                             {LAYOUT_UNORDERED_ACCESS, LAYOUT_COPY_SOURCE}, 0),
        barriers_layer_whole(means.get(), {SYNC_COMPUTE_SHADING, SYNC_COMPUTE_SHADING},
                             {ACCESS_UNORDERED_ACCESS, ACCESS_COMMON}, {LAYOUT_UNORDERED_ACCESS, LAYOUT_COMMON}, 0),
        barriers_layer_whole(mask, {SYNC_ALL_SHADING, SYNC_COPY}, {ACCESS_SHADER_RESOURCE, ACCESS_COPY_DEST},
                             {LAYOUT_GENERIC_READ, LAYOUT_COPY_DEST}, 0)};
    const Texture back[2] = {
        barriers_layer_whole(made.get(), {SYNC_COPY, SYNC_COPY}, {ACCESS_COPY_SOURCE, ACCESS_COMMON},
                             {LAYOUT_COPY_SOURCE, LAYOUT_COMMON}, 0),
        barriers_layer_whole(mask, {SYNC_COPY, SYNC_ALL_SHADING | SYNC_COPY},
                             {ACCESS_COPY_DEST, ACCESS_SHADER_RESOURCE | ACCESS_COPY_SOURCE},
                             {LAYOUT_COPY_DEST, LAYOUT_GENERIC_READ}, 0)};
    ID3D12GraphicsCommandList* const l = list.list;
    barriers_record_layer(l, nullptr, 0, to_write, 2);
    l->SetComputeRootSignature(g->root.get());
    l->SetPipelineState(g->pass.get());
    l->SetComputeRoot32BitConstants(0, 4, words, 0);
    l->SetComputeRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{heap->gpu_handle(first)});
    l->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    barriers_record_layer(l, nullptr, 0, to_copy, 3);
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = mask;
    from.pResource = made.get();
    to.Type = from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    barriers_record_layer(l, nullptr, 0, back, 2);
    // The title's own compute state again at its next bind.
    host_pipeline = 0;
    host_roots[1] = 0;
    static std::atomic<bool> said{false};
    if (!said.exchange(true, std::memory_order_relaxed))
        logf(Level::Info, SAID, "soft shadows: the edges of moving sun shadows smoothed size={}x{}", width, height);
    return true;
}

}  // namespace vicious::gpu::draw

extern "C" void vicious_gpu_draw_shadow_programs(void) { vicious::gpu::draw::gear(); }
