// Immediate samplers: the console's four sampler words (the GPU's public
// SQ_IMG_SAMP_WORD0-3 layout) as a D3D12 static sampler.
//   word 0: address modes x y z (bits 0-8, three each), log2 of the maximum
//           anisotropy (9-11), comparison function (12-14), reduction (29-30:
//           filtering, minimum, maximum)
//   word 1: minimum and maximum LOD (0-11, 12-23, unsigned 4.8)
//   word 2: LOD bias (0-13, signed 5.8), magnification and minification
//           filters (20-21, 22-23: point, linear, anisotropic point,
//           anisotropic linear), mip filter (26-27: none, point, linear)
//   word 3: border colour (30-31: transparent black, opaque black, opaque
//           white, custom)
// The comparison is the sampling instruction's: every console sampler names
// one (D3D's default, less or equal, when unused).
#pragma once

#include <array>
#include <cstdint>

namespace vicious::shader::emit {

inline constexpr uint32_t ADDRESS_BORDER = 4;

// A static sampler in D3D12 numbers (D3D12_FILTER, _TEXTURE_ADDRESS_MODE,
// _COMPARISON_FUNC, _STATIC_BORDER_COLOR).
struct StaticSampler {
    uint32_t filter = 0;
    std::array<uint32_t, 3> address{};  // U, V, W
    float mip_lod_bias = 0;
    uint32_t max_anisotropy = 0;
    uint32_t comparison = 0;
    uint32_t border = 0;
    float min_lod = 0;
    float max_lod = 0;

    static StaticSampler from_words(std::array<uint32_t, 4> w);
    bool operator==(const StaticSampler&) const = default;
};

}  // namespace vicious::shader::emit
