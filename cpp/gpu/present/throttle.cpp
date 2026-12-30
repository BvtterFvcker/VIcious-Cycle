// The throttle bar: how far the mouse wheel has set the gas or the brake of a
// vehicle (cpp\hle\input\bindings.cpp), a slim bar over the title's own map in
// the lower left. A small premultiplied picture drawn by the processor when
// the level changes, laid over the frame by the planes' blending pass
// (planes.cpp). With none shown a present reads one number.
// (Fire water in a hollow bone, lying on the hunting map. Push less, water runs back.)
#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "gpu/common.h"

namespace vicious::gpu::present {
namespace {

using Microsoft::WRL::ComPtr;

constexpr std::string_view TARGET = "vicious_gpu::throttle";
// The upload pool of the layer's memory account (cpp\gpu\memory\shared.h).
constexpr size_t POOL_UPLOAD = 9;

// Where it stands and its size, in pixels of a picture 1,080 high; the room
// around it is its dark edge's.
constexpr float LEFT = 33, TOP = 788, WIDE = 416, TALL = 9, ROOM = 2;

struct Colour {
    float r, g, b;
};
constexpr Colour GAS = {176, 38, 255}, BRAKE = {240, 238, 244}, TRACK = {214, 190, 232}, SHADE = {0, 0, 0};

// Which shows (0 none, 1 the gas, 2 the brake) << 16 | its level of 65,535.
std::atomic<uint32_t> WANTED{0};

// How far (x, y) is outside a pill of `w` x `h` whose corner is (0, 0).
float outside(float x, float y, float w, float h) {
    const float r = h * 0.5f, dx = std::max(std::fabs(x - w * 0.5f) - (w * 0.5f - r), 0.0f), dy = y - r;
    return std::sqrt(dx * dx + dy * dy) - r;
}

// What the bar looks like at one moment: how full, how far from the gas's
// colour to the brake's, and how much of it is there at all (0 to 1 each).
struct Moment {
    float level = 0, tint = 0, seen = 0;
};

// The bar as premultiplied BGRA, `width` x `height`, at `k` pixels for one.
std::vector<uint8_t> painted(const Moment& m, uint32_t width, uint32_t height, float k) {
    std::vector<uint8_t> out(size_t(width) * height * 4);
    const float w = WIDE * k, h = TALL * k, room = ROOM * k;
    // A fill shorter than it is high comes and goes as a round spot.
    const float full = std::max(w * m.level, h), there = std::clamp(w * m.level / h, 0.0f, 1.0f);
    const Colour fill = {GAS.r + (BRAKE.r - GAS.r) * m.tint, GAS.g + (BRAKE.g - GAS.g) * m.tint, GAS.b + (BRAKE.b - GAS.b) * m.tint};
    const auto inside = [](float d) { return std::clamp(0.5f - d, 0.0f, 1.0f); };
    for (uint32_t y = 0; y < height; ++y) {
        const float py = float(y) + 0.5f - room;
        uint8_t* const row = out.data() + size_t(y) * width * 4;
        int before = 0;
        for (uint32_t x = 0; x < width; ++x) {
            const float px = float(x) + 0.5f - room;
            // Along the straight parts every column is the one before it.
            // (Middle of the bone is all one meat. Chew once.)
            const int part = px > h && px < full - h ? 1 : px > full + room + h && px < w - h ? 2 : 0;
            uint8_t* const to = row + size_t(x) * 4;
            if (part != 0 && part == before) {
                std::memcpy(to, to - 4, 4);
                continue;
            }
            before = part;
            float c[3] = {0, 0, 0}, a = 0;
            const auto lay = [&](Colour of, float cover) {
                const float keep = 1.0f - cover;
                c[0] = of.r * cover + c[0] * keep, c[1] = of.g * cover + c[1] * keep, c[2] = of.b * cover + c[2] * keep;
                a = cover + a * keep;
            };
            const float bar = outside(px, py, w, h);
            lay(SHADE, 0.30f * inside(bar - k));
            lay(TRACK, 0.40f * inside(bar));
            lay(fill, there * inside(outside(px, py, full, h)));
            for (size_t i = 0; i < 3; ++i) to[2 - i] = uint8_t(std::lround(std::clamp(c[i] * m.seen, 0.0f, 255.0f)));
            to[3] = uint8_t(std::lround(std::clamp(a * m.seen, 0.0f, 1.0f) * 255.0f));
        }
    }
    return out;
}

// The bar on its way: it glides to what is wanted and fades in and out, by
// the clock and not by the frame.
struct Glide {
    float level = 0, tint = 0, there = 0;
    uint32_t which = 0;
    std::chrono::steady_clock::time_point last{};

    Moment step(uint32_t wanted, std::chrono::steady_clock::time_point now) {
        // (Hidden until now, it starts with a short step whatever the time since.)
        const float s = std::clamp(std::chrono::duration<float>(now - last).count(), 0.0f, there <= 0.0f ? 0.016f : 0.1f);
        last = now;
        const uint32_t to = wanted >> 16;
        const float goal = float(wanted & 0xFFFF) / 65535.0f;
        if (to != 0) {
            // It starts where the pedal was: all the way down.
            if (there <= 0.0f) level = 1.0f, tint = to == 2 ? 1.0f : 0.0f;
            which = to;
            const float near_by = 1.0f - std::exp(-s / 0.07f);
            level += (goal - level) * near_by, tint += ((to == 2 ? 1.0f : 0.0f) - tint) * near_by;
            if (std::fabs(goal - level) < 0.0005f) level = goal;
            there = std::min(there + s / 0.18f, 1.0f);
        } else {
            there = std::max(there - s / 0.35f, 0.0f);
        }
        return {level, tint, there * there * (3.0f - 2.0f * there)};
    }
};
Glide GLIDE;
// Whether it is still fading out.
std::atomic<bool> FADES{false};

// The card's copy, and what is in it.
struct Card {
    ComPtr<ID3D12Resource> texture;
    uint32_t width = 0, height = 0;
    // The moment it holds, in steps an eye cannot tell apart.
    uint64_t holds = 0;
    bool readable = false;
};
std::mutex LOCK;
Card CARD;

void turn(ID3D12GraphicsCommandList* list, ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    list->ResourceBarrier(1, &b);
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;
using vicious::gpu::Level;

extern "C" {

void vicious_gpu_throttle(int32_t which, float level) {
    const bool shows = which == 1 || which == 2;
    WANTED.store(shows ? uint32_t(which) << 16 | uint32_t(std::lround(std::clamp(level, 0.0f, 1.0f) * 65535.0f)) : 0u,
                 std::memory_order_release);
}

int32_t vicious_gpu_throttle_shown(void) {
    return WANTED.load(std::memory_order_acquire) != 0 || FADES.load(std::memory_order_acquire) ? 1 : 0;
}

int32_t vicious_gpu_throttle_record(const void* host, void* device_ptr, void* list_ptr, void* back, int32_t format,
                                    const uint32_t* picture, void (*each)(void* ctx, void* resource), void* ctx) {
    const uint32_t wanted = WANTED.load(std::memory_order_acquire);
    if ((wanted == 0 && !FADES.load(std::memory_order_acquire)) || !device_ptr || !list_ptr || !back || !picture || !each) return 0;
    auto* device = static_cast<ID3D12Device*>(device_ptr);
    auto* list = static_cast<ID3D12GraphicsCommandList*>(list_ptr);
    const float k = float(picture[3]) / 1080.0f;
    const uint32_t width = uint32_t(std::ceil((WIDE + 2 * ROOM) * k)), height = uint32_t(std::ceil((TALL + 2 * ROOM) * k));
    const int32_t left = int32_t(std::lround((LEFT - ROOM) * k)), top = int32_t(std::lround((TOP - ROOM) * k));
    if (k < 0.2f || uint32_t(left) + width > picture[2]) return 0;
    std::lock_guard held(LOCK);
    const Moment m = GLIDE.step(wanted, std::chrono::steady_clock::now());
    FADES.store(m.seen > 0.0f, std::memory_order_release);
    if (m.seen <= 0.0f) return 0;
    const auto step_of = [](float v, float steps) { return uint64_t(std::lround(v * steps)); };
    const uint64_t holds = 1ull << 63 | step_of(m.level, 16383) << 32 | step_of(m.tint, 255) << 16 | step_of(m.seen, 255);
    Card& c = CARD;
    if (!c.texture || c.width != width || c.height != height) {
        // The one before lives on with the lists that draw it.
        if (c.texture) each(ctx, c.texture.Detach());
        c = Card{};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_TYPELESS;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                           nullptr, IID_PPV_ARGS(&c.texture));
        if (FAILED(hr) || !c.texture) {
            static std::atomic<bool> said{false};
            if (!said.exchange(true))
                logf(Level::Warn, TARGET, "throttle bar: no texture of {}x{} for it; it is not shown error=0x{:08X}", width, height,
                     uint32_t(hr));
            c = Card{};
            return 0;
        }
        vicious_gpu_hostmem_committed(POOL_UPLOAD, &heap, c.texture.Get());
        c.width = width;
        c.height = height;
    }
    if (c.holds != holds) {
        const uint64_t align = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
        const uint64_t pitch = (uint64_t(width) * 4 + align - 1) / align * align;
        void* resource = nullptr;
        uint8_t* data = nullptr;
        if (vicious_gpu_upload_buffer(POOL_UPLOAD, pitch * height, &resource, &data) == 0 || !resource || !data) {
            if (resource) static_cast<ID3D12Resource*>(resource)->Release();
            if (!c.readable) return 0;
        } else {
            const std::vector<uint8_t> pixels = painted(m, width, height, k);
            for (uint32_t y = 0; y < height; ++y)
                std::memcpy(data + size_t(y * pitch), pixels.data() + size_t(y) * width * 4, size_t(width) * 4);
            auto* buffer = static_cast<ID3D12Resource*>(resource);
            if (c.readable) turn(list, c.texture.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION from{}, to{};
            from.pResource = buffer;
            from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            from.PlacedFootprint.Footprint = {DXGI_FORMAT_B8G8R8A8_UNORM, width, height, 1, uint32_t(pitch)};
            to.pResource = c.texture.Get();
            to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            turn(list, c.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            c.readable = true;
            c.holds = holds;
            // Kept until the list has run.
            each(ctx, buffer);
        }
    }
    // (A float back buffer holds linear values.)
    const DXGI_FORMAT viewed =
        DXGI_FORMAT(format) == DXGI_FORMAT_R16G16B16A16_FLOAT ? DXGI_FORMAT_B8G8R8A8_UNORM_SRGB : DXGI_FORMAT_B8G8R8A8_UNORM;
    const uint32_t place[4] = {picture[0] + uint32_t(left), picture[1] + uint32_t(top), width, height};
    if (vicious_gpu_planes_record_in(host, device, list, back, place, format, c.texture.Get(), int32_t(viewed), 1) == 0) return 0;
    c.texture->AddRef();
    each(ctx, c.texture.Get());
    static std::atomic<bool> told{false};
    if (!told.exchange(true)) logf(Level::Info, "vicious_gpu::host", "throttle bar: shown at {},{} {}x{}", place[0], place[1], width, height);
    return 1;
}

}  // extern "C"
