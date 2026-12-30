// The depth offset of the sun's shadow maps, set on the list in place of being made into each
// pipeline. (make.cpp, drawbind.cpp)
#pragma once

#include <bit>
#include <cstdint>
#include <optional>

#include <d3d12.h>

namespace vicious::gpu::pipeline {

// A depth offset with no constant part: its clamp and its slope, as bits.
//
// The title makes every pipeline that draws into the sun's shadow maps sixteen
// times, for four maps at each of four shadow settings, and only these two
// numbers differ. Where the host can set them on the list they are one host
// pipeline, made with none (KnownState::shared), and each of the title's keeps
// its own two for the draw (State::bind). The lists on disk keep the title's
// own keys.
struct DepthOffset {
    uint32_t clamp = 0, slope = 0;
    bool operator==(const DepthOffset&) const = default;
};

// Takes the offset out of `r` and gives it, where it is one of those: the sun's
// shadow maps alone are 16 bits deep, with a clamp and a slope and no constant
// part. Any other stays as it is.
inline std::optional<DepthOffset> take_offset(D3D12_RASTERIZER_DESC& r, DXGI_FORMAT depth) {
    if (depth != DXGI_FORMAT_D16_UNORM || r.DepthBias != 0 || r.DepthBiasClamp == 0 || r.SlopeScaledDepthBias == 0)
        return std::nullopt;
    const DepthOffset own{std::bit_cast<uint32_t>(r.DepthBiasClamp), std::bit_cast<uint32_t>(r.SlopeScaledDepthBias)};
    r.DepthBiasClamp = 0;
    r.SlopeScaledDepthBias = 0;
    return own;
}

}  // namespace vicious::gpu::pipeline
