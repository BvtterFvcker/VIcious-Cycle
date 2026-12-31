// Host copies of title textures made ahead of their first use
// (texahead.cpp).
#pragma once

#include "gpu/resource/resource.h"

namespace vicious::gpu::resource::texahead {

// What a made-ahead texture is made from, and what finds it again: the
// description's fields, the layout, the clear value and the cast list.
using Key = std::vector<uint64_t>;

// A host texture made ahead, and the heap of its own it lies in (none:
// committed).
struct Made {
    Com<ID3D12Resource> texture;
    Com<ID3D12Heap> own_heap;
};

// In the place of a layout: a twin (resource_twin_texture), made in the
// unordered access state its barriers are written with. No layout's number.
constexpr uint32_t TWIN = 0x40000008;

Key key_of(const D3D12_RESOURCE_DESC1& d, uint32_t state, const std::array<uint32_t, 5>* clear,
           const std::vector<uint32_t>& casts);
// One made ahead for `key`, if one is there.
std::optional<Made> take(const Key& key);
// Pup hide painting nobody scratches with fire spirit, all snow: cut out of a snow field that lies there already
// (empty paw: none that rock, knapped as ever).
std::optional<Made> piece(const D3D12_RESOURCE_DESC1& d, uint32_t state);
// How long making one that was not made ahead took on the title's thread.
void missed_took(uint64_t us, const D3D12_RESOURCE_DESC1& d);
// A host copy of this description was needed (`was_ahead`: take gave it):
// what to keep made ahead.
void asked(const Key& key, const D3D12_RESOURCE_DESC1& d, uint32_t state,
           const std::optional<std::array<uint32_t, 5>>& clear, const std::vector<uint32_t>& casts, bool was_ahead);

}  // namespace vicious::gpu::resource::texahead

namespace vicious::gpu::resource {

// The host texture resource_host_texture makes for a title texture outside
// the alias pool, made the same way (a render target's or depth buffer's
// heap of its own where those are on and it has no cast list, else
// committed), for the worker of texahead.cpp; none if the device refuses it
// (resource_host.cpp).
std::optional<texahead::Made> resource_make_unpooled(const D3D12_RESOURCE_DESC1& desc1, uint32_t state,
                                                     const D3D12_CLEAR_VALUE* clear,
                                                     const std::vector<uint32_t>& casts);

}  // namespace vicious::gpu::resource
