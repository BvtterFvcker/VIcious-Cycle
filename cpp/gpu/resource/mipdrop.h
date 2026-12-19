// The texture mip drop: host copies of large block-compressed textures
// start one or more levels down, so their most detailed level never takes
// card memory. The title's views keep their own first level; texture
// events move every view, of every dimension, to the copy's levels
// (`from_level` in texevents), so a view of level 0 shows the copy's first.
//
// `VICIOUS_TEXTURE_MIP_DROP` (levels left off, 0-3; default 1; 0: off) and
// `VICIOUS_TEXTURE_MIP_DROP_MIN_SIZE` (the smallest side that has them left
// off; default 1024), read with env() when a shape is first worked out.
#pragma once

#include <algorithm>
#include <cstdint>

#include "gpu/resource/resource.h"

namespace vicious::gpu::resource {

// DXGI block-compressed formats (BC1-BC7): the title's world textures.
// Others (interface atlases, look-up tables, plain colour) keep every level.
inline bool mip_drop_block_compressed(uint32_t format) {
    return (format >= 70 && format <= 84) || (format >= 94 && format <= 99);
}

// The levels a host copy of `d` leaves off under a drop of `drop` levels
// for sides of `min_side` and more: 0 for anything but a block-compressed
// 2D texture (or array) with both sides that large, and for render
// targets, depth and unordered-access textures, which the card draws or
// writes. At least two levels always stay.
inline uint32_t mip_drop_levels(const ResourceDesc& d, uint32_t drop, uint64_t min_side) {
    constexpr uint32_t TEXTURE_2D = 3;
    constexpr uint32_t DRAWN = 0x1 | 0x2 | 0x4;
    if (drop == 0 || d.dimension != TEXTURE_2D || d.width < min_side || uint64_t(d.height) < min_side ||
        !mip_drop_block_compressed(d.format) || (d.flags & DRAWN) != 0 || d.sample_count > 1 || d.mip_levels < 3)
        return 0;
    return std::min({drop, 3u, uint32_t(d.mip_levels) - 2});
}

// The first level texture events upload for a view of the placed texture
// with description key `key` (14 words) that starts at `first`: `first`,
// or the rule's first level where that is further down. A mip handle's
// texture (`handle`) keeps `first`: its levels come from the handle's reads
// and card copies, not from title memory. The rule is named in the log
// once, at the first call.
uint32_t texture_mip_drop_first(const uint32_t* key, uint32_t first, bool handle);
inline uint32_t texture_mip_drop_first(const Words& key, uint32_t first, bool handle) {
    return texture_mip_drop_first(key.data(), first, handle);
}

}  // namespace vicious::gpu::resource
