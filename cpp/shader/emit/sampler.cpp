#include "shader/emit/sampler.h"

#include <algorithm>

namespace vicious::shader::emit {

StaticSampler StaticSampler::from_words(std::array<uint32_t, 4> w) {
    auto bits = [](uint32_t word, uint32_t at, uint32_t n) { return word >> at & ((1u << n) - 1); };
    // wrap, mirror, clamp, mirror once; the half-border modes have no D3D
    // form and take the nearest
    static constexpr uint32_t ADDRESS[8] = {1, 2, 3, 5, 3, 5, 4, 5};
    const uint32_t mag = bits(w[2], 20, 2), min = bits(w[2], 22, 2), mip = bits(w[2], 26, 2);
    uint32_t reduction = 0;
    switch (bits(w[0], 29, 2)) {
    case 1: reduction = 2; break;
    case 2: reduction = 3; break;
    default: reduction = 0; break;
    }
    StaticSampler s;
    if (mag >= 2 || min >= 2)
        s.filter = 0x55 | reduction << 7;
    else
        s.filter = (min & 1) << 4 | (mag & 1) << 2 | uint32_t(mip == 2) | reduction << 7;
    auto lod = [](uint32_t v) { return float(v) / 256.0f; };
    // (without a mip filter the lowest level allowed is sampled)
    s.min_lod = lod(bits(w[1], 0, 12));
    s.max_lod = mip == 0 ? s.min_lod : std::max(s.min_lod, lod(bits(w[1], 12, 12)));
    for (uint32_t k = 0; k < 3; ++k) s.address[k] = ADDRESS[bits(w[0], 3 * k, 3)];
    s.mip_lod_bias = float(int32_t(bits(w[2], 0, 14) << 18) >> 18) / 256.0f;
    const uint32_t aniso = bits(w[0], 9, 3);
    s.max_anisotropy = 1u << (aniso < 4 ? aniso : 4);
    s.comparison = bits(w[0], 12, 3) + 1;
    // A custom border colour (a table entry) is taken as transparent black.
    s.border = bits(w[3], 30, 2) % 3;
    return s;
}

}  // namespace vicious::shader::emit
