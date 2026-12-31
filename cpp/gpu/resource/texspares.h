// (Skins nobody wears any more, laid on one flat rock a moment for next hunter of same shape. Spy texspares.cpp.)
#pragma once

#include <d3d12.h>

#include <cstdint>
#include <optional>

#include "gpu/resource/resource.h"

namespace vicious::gpu::resource {

// (Whether skin of this telling may lie on rock at all.)
bool texspares_fits(const D3D12_RESOURCE_DESC& desc, uint64_t bytes);
// (Skin with mood it stands in, tossed: goes on rock once no hunt sniffs it any more.)
void texspares_toss(const D3D12_RESOURCE_DESC& desc, uint64_t bytes, int32_t mood, Com<ID3D12Resource> skin);
struct TexSpare {
    Com<ID3D12Resource> skin;
    uint64_t bytes = 0;
    int32_t mood = 0;
};
// (How much of caves lies on rock now.)
uint64_t texspares_bytes();
// (How much of it lies in each of these caves.)
void texspares_in(ID3D12Heap* const* caves, size_t n, uint64_t* bytes);
// (What lay too long walks on fire, though nothing new falls on rock.)
void texspares_rest();
// (Last one tossed of this shape.)
std::optional<TexSpare> texspares_take(const D3D12_RESOURCE_DESC& desc);

}  // namespace vicious::gpu::resource
