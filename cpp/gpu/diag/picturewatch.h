// Diagnostics: the pictures shown, watched for flicker, black frames and holes (picturewatch.cpp).
#pragma once

#ifdef VICIOUS_DIAGNOSTICS
#include <d3d12.h>

#include <cstdint>

namespace vicious::gpu::diag {

// VICIOUS_PICTURE_WATCH: 1 watches, 2 asks for the capture key's dump at a find too.
bool picture_watch_on();
// The picture of `frame`, copied into `buffer` by the list the fence value `flown` ends. Takes a count of its own.
void picture_watch_take(ID3D12Resource* buffer, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint, uint64_t flown, uint64_t frame);

}  // namespace vicious::gpu::diag
#endif
