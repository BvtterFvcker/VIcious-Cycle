// `VICIOUS_FRAME_TIMING=1` (off by default): a line a real frame (frametiming.cpp).
#pragma once

#include <d3d12.h>

#include <cstdint>
#include <optional>

namespace vicious::gpu::host::frametiming {

// The switch (read once).
bool on();

// Around the upscaler's call on the caller's open list: a timestamp before
// (its pair's slot, none without the switch or room) and one after.
std::optional<uint32_t> upscale_begin(ID3D12GraphicsCommandList* list);
void upscale_end(ID3D12GraphicsCommandList* list, uint32_t slot);

// The presenting queue's timestamps around a present, read back (presentq.cpp):
// its ticks and the queue's ticks a second.
void present_held(uint64_t begin, uint64_t end, uint64_t frequency);

// At each present: the pairs that have run read, the lines said.
void frame();

}  // namespace vicious::gpu::host::frametiming
