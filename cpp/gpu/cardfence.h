// What a fence of the card's answers, asked in one place.
#pragma once

#include <d3d12.h>

#include <cstdint>

namespace vicious::gpu {

// What every fence answers once the card is lost.
constexpr uint64_t CARD_LOST = UINT64_MAX;

// How far the card has come on `fence`: 0 once it is lost, so that work it
// never finished does not count as done.
inline uint64_t card_reached(ID3D12Fence* fence) {
    const uint64_t value = fence->GetCompletedValue();
    return value == CARD_LOST ? 0 : value;
}

// Whether the card has run what was sent before `value` was signalled.
inline bool card_passed(ID3D12Fence* fence, uint64_t value) { return card_reached(fence) >= value; }

}  // namespace vicious::gpu
