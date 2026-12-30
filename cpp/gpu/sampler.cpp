// Samplers as the host describes them, from the console's sampler
// description (`CreateSamplerX`), which names the hardware's sampler
// fields. (Immediate samplers in shader code come decoded with the
// translation.)
#include "bridge/gpumem.h"
#include "gpu/common.h"

#include <d3d12.h>

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <optional>
#include <string>

namespace {

using vicious::gpu::env;
using vicious::gpu::Level;
using vicious::gpu::logf;

constexpr const char* TARGET = "vicious_gpu::sampler";

// The description's second LOD bias is added to the first: the game puts its
// upscaler's there, and without it textures are softer under an upscaler. The title marks the samplers its upscaler
// sharpens with a second bias below 0 and nothing in the first, and writes
// there log2 of the render size over the output's, less one, held at -2: -1
// at the output's size (its temporal filter's own, the consoles' at their
// 1/1), -1.58 at two thirds (DLSS Quality), -2 at half and below. Fine
// regular textures (shirts' weave, awnings, grilles, sand) then stand in
// moire patterns under DLSS. Such a bias is held at the title's own of the
// output's size, so every DLSS mode samples textures as the console's 1/1
// render does; DLAA and the output's size are untouched.
constexpr float UPSCALER_BIAS = -1.0f;

// The host's LOD bias for the description's two: the second held to the
// console field's range (-2 to 1.9375), the sum to the host's (-16 to
// 15.99). A second that is not a number adds nothing. A second below 0 is
// the upscaler's (UPSCALER_BIAS).
float level_bias(float first, float second) {
    if (std::isnan(second)) second = 0.0f;
    second = std::clamp(second, -2.0f, 1.9375f);
    second = std::max(second, UPSCALER_BIAS);
    if (second == 0.0f) return first;
    return std::clamp(first + second, -16.0f, 15.99f);
}

// VICIOUS_ANISOTROPY=<2..16> (off unless set; a trailing x is allowed):
// samplers the title made anisotropic filter at this level at least (the
// title asks for 2x to 8x). Sharper ground and road textures at flat angles;
// samplers that are not anisotropic stay as they are. Said once.
std::optional<uint32_t> anisotropy_floor() {
    static const std::optional<uint32_t> floor = [] {
        std::string v = env("VICIOUS_ANISOTROPY");
        size_t a = 0, b = v.size();
        while (a < b && (v[a] == ' ' || v[a] == '\t')) a++;
        while (b > a && (v[b - 1] == ' ' || v[b - 1] == '\t')) b--;
        while (b > a && (v[b - 1] == 'x' || v[b - 1] == 'X')) b--;
        v = v.substr(a, b - a);
        std::optional<uint32_t> n;
        if (!v.empty() && v.size() <= 2 && std::all_of(v.begin(), v.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            const uint32_t k = uint32_t(std::stoul(v));
            if (k >= 2 && k <= 16) n = k;
        }
        if (n)
            logf(Level::Info, TARGET, "samplers: anisotropic ones filter at {}x at least (VICIOUS_ANISOTROPY)", *n);
        else
            logf(Level::Info, TARGET,
                 "samplers: anisotropic ones filter at the title's level (VICIOUS_ANISOTROPY unset, or not 2 to 16)");
        return n;
    }();
    return floor;
}

// The level a sampler filters at on the host: the title's `level`, raised to
// the floor when the sampler is anisotropic (its filter says so and its level
// is over 1).
uint32_t raised(uint32_t level, bool anisotropic) {
    const auto floor = anisotropy_floor();
    if (!floor || !anisotropic || level <= 1) return level;
    return std::min<uint32_t>(std::max(level, *floor), 16);
}

// Whether the host filters anisotropically and still takes one mip level, as
// the console does for a sampler described so (D3D12_FILTER_MIN_MAG_ANISOTROPIC_
// MIP_POINT); such a sampler blends the levels otherwise.
bool aniso_with_point_mips() {
    static const bool takes = [] {
        auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
        if (!device) return false;
        D3D12_FEATURE_DATA_D3D12_OPTIONS19 options{};
        const bool yes =
            SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS19, &options, sizeof options)) &&
            options.AnisoFilterWithPointMipSupported;
        logf(Level::Info, TARGET, "samplers: anisotropic ones of one mip level are made as such: {}", yes);
        return yes;
    }();
    return takes;
}

// The fields both forms share.
struct Fields {
    // Point 0, bilinear 1, anisotropic point 2, anisotropic bilinear 3.
    uint32_t mag, min;
    // None 0, point 1, linear 2.
    uint32_t mip;
    // Plain 0, minimum 1, maximum 2.
    uint32_t mode;
    // Host address modes.
    uint32_t address[3];
    uint32_t anisotropy;
    // Host comparison function.
    uint32_t compare;
    float min_lod, max_lod, bias;
    float border[4];

    vicious_gpu_sampler_desc host() const {
        auto linear = [](uint32_t f) { return uint32_t(f == 1 || f == 3); };
        bool aniso = mag >= 2 || min >= 2;
        // The console compares when the instruction says so, with the
        // sampler's function; the host needs a comparison sampler for that.
        // A sampler given a real test (less ... greater-or-equal) is one;
        // never, always and none are plain samplers.
        constexpr uint32_t LESS = 2, GREATER_EQUAL = 7;
        bool compares = compare >= LESS && compare <= GREATER_EQUAL;
        // (A real test wins over a minimum or maximum mode, which has none.)
        uint32_t reduction = compares ? 1 : mode == 1 ? 2 : mode == 2 ? 3 : 0;
        uint32_t filter = aniso ? (mip == 1 && aniso_with_point_mips() ? 0x54u : 0x55u) : (linear(min) << 4 | linear(mag) << 2 | uint32_t(mip == 2));
        vicious_gpu_sampler_desc d{};
        d.filter = int32_t(reduction << 7 | filter);
        for (int i = 0; i < 3; i++) d.address[i] = int32_t(address[i]);
        d.bias = bias;
        d.anisotropy = aniso ? raised(std::clamp<uint32_t>(anisotropy, 1, 16), true) : 1;
        d.compare = int32_t(std::max<uint32_t>(compare, 1));
        for (int i = 0; i < 4; i++) d.border[i] = border[i];
        d.min_lod = min_lod;
        // Without a mip filter the console samples mip 0 only.
        d.max_lod = mip == 0 ? min_lod : max_lod;
        return d;
    }
};

}  // namespace

namespace vicious::gpu {

// The level a static sampler of a root signature filters at on the host
// (pipeline/host.cpp): VICIOUS_ANISOTROPY raises the anisotropic ones (the
// filter D3D12_FILTER_ANISOTROPIC, 0x55, and its comparison, minimum and
// maximum forms). The root signature is part of a blob's name, so a pipeline
// the switch changes is saved as another blob, and the blobs saved without it
// stay good for a start without it.
uint32_t sampler_host_anisotropy(uint32_t filter, uint32_t level) { return raised(level, (filter & 0x7e) == 0x54); }

}  // namespace vicious::gpu

extern "C" {

// The console's sampler description (27 words): flags, magnification,
// minification, mip and depth filters, filter mode, three address modes,
// minimum and maximum LOD, LOD bias, secondary bias, anisotropy, its bias
// and threshold, comparison, border color, then tuning words.
void vicious_gpu_sampler_console(const uint32_t* words, vicious_gpu_sampler_desc* out) {
    auto f = [&](int i) { return std::bit_cast<float>(words[i]); };
    Fields fields{};
    fields.mag = words[1];
    fields.min = words[2];
    fields.mip = words[3];
    fields.mode = words[5];
    fields.address[0] = words[6];
    fields.address[1] = words[7];
    fields.address[2] = words[8];
    fields.min_lod = f(9);
    fields.max_lod = f(10);
    fields.bias = level_bias(f(11), f(12));
    fields.anisotropy = words[13];
    fields.compare = words[16];
    for (int i = 0; i < 4; i++) fields.border[i] = f(17 + i);
    *out = fields.host();
}

}  // extern "C"
