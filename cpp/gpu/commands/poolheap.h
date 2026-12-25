// The title's alias pool on the host (poolheap.cpp), and the `verify`
// mode's shadow copies of its textures (poolheap_bytes.cpp).
#pragma once

#include "gpu/commands/commands.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::commands {

// `VICIOUS_ALIAS_SHARE` (`vicious_gpu_cardmem_alias_mode`).
enum class AliasMode : int32_t { Auto = 0, On = 1, Off = 2, Report = 3, Verify = 4, Textures = 5, Buffers = 6 };

// ---- poolheap.cpp ----

void poolheap_member(size_t object, size_t address, size_t end, const D3D12_RESOURCE_DESC& desc,
                     std::vector<uint32_t> casts);
void poolheap_gone(size_t object, size_t address);
std::optional<std::pair<resource::Com<ID3D12Heap>, uint64_t>> poolheap_texture(size_t address,
                                                                               const D3D12_RESOURCE_DESC& desc);
std::optional<std::pair<resource::Com<ID3D12Heap>, uint64_t>> poolheap_buffer(size_t address, uint64_t size);
void poolheap_refused();
bool poolheap_hold(ID3D12Resource* resource, ID3D12Heap* heap);
bool poolheap_same(const D3D12_RESOURCE_DESC& a, const D3D12_RESOURCE_DESC& b);

// Where a texture lies in the shadow heaps of the current placement's
// layout: the heap, the offset, the description laid out, the placement,
// and its texture peers there.
struct ShadowPlace {
    resource::Com<ID3D12Heap> heap;
    uint64_t offset = 0;
    D3D12_RESOURCE_DESC desc{};
    uint64_t placement = 0;
    std::vector<size_t> peers;
};
std::optional<ShadowPlace> poolheap_shadow_place(size_t address);

// The checks (`verify`, `textures`).
// (The checks are the diagnostics build's.)
#ifdef VICIOUS_DIAGNOSTICS
bool poolheap_checking();
#else
constexpr bool poolheap_checking() { return false; }
#endif
void poolheap_barrier_texture(size_t object, bool from_undefined, bool discard, uint32_t after);
void poolheap_texture_copy(size_t object, resource::HostTexture* copy);
void poolheap_barrier_buffer(size_t object, bool fresh);
void poolheap_listed(uint64_t list);
void poolheap_list_cleared(uint64_t list);
void poolheap_submitted(uint64_t list, uint8_t queue);

// ---- poolheap_bytes.cpp ----

// A texture barrier of a submitted list on a laid-out member, in
// submission order.
struct BytesSeen {
    uint64_t list = 0;
    size_t address = 0;
    size_t object = 0;
    bool into_use = false;
    uint32_t after = 0;
    resource::HostRef copy;
};
// The figures the self-check needs.
struct BytesTotals {
    uint64_t compared = 0;
    uint64_t differ = 0;
    uint64_t differ_after_peer = 0;
    uint64_t handovers_compared = 0;
};
// What runs behind a submission's lists (opaque).
struct BytesWork;

bool poolheap_bytes_on();
void poolheap_bytes_shadow_heap_made(uint64_t bytes);
void poolheap_bytes_shadow_heap_refused();
void poolheap_bytes_submitted(std::vector<BytesSeen> events);
void poolheap_bytes_gone(size_t object, size_t address);
// The mirrors and compares behind `runs`, the lists of one submission (host
// lists), or null.
BytesWork* poolheap_bytes_behind(const void* const* runs, size_t n);
void poolheap_bytes_record(const BytesWork& work, ID3D12GraphicsCommandList* list);
// Each takes the work back.
void poolheap_bytes_recorded(uint64_t last, BytesWork* work);
void poolheap_bytes_not_recorded(BytesWork* work);
void poolheap_bytes_landed(uint64_t list);
BytesTotals poolheap_bytes_totals();
void poolheap_bytes_line();

}  // namespace vicious::gpu::commands
