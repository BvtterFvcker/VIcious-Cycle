#pragma once

#include <cstdint>

struct ID3D12CommandQueue;
struct ID3D12Device;
struct ID3D12Device5;
struct ID3D12GraphicsCommandList4;
struct D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC;
struct D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS;
struct D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC;
struct D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO;

namespace vicious::gpu::rt {

// Corners of triangles rays strike, told by NVIDIA's own library out of huts it built (shader/emit/corners.h), so no
// second set of them lies in pond. VICIOUS_STEP_I12=0: pond as before. Before any spell is turned: builds small
// hut of one triangle down `queue`, strikes it, and holds told corners against true ones, seed for seed; just when all
// nine are same does run use them.
void told_probe(ID3D12Device* device, ID3D12CommandQueue* queue);
bool told_on();

// Bigness and moult of bottom hut whose corners can be told. No: hut holds other things than triangles, or library said
// no; caller takes plain way.
bool told_prebuild(ID3D12Device5* device, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& in,
                   D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO* info);
bool told_build(ID3D12GraphicsCommandList4* list, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC& desc,
                const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC* after);

// While it lives, pipelines this hunter makes may hold spells that ask (`asks`; else it does nothing).
class ToldSlot {
public:
    ToldSlot(ID3D12Device* device, bool asks);
    ~ToldSlot();
    ToldSlot(const ToldSlot&) = delete;
    ToldSlot& operator=(const ToldSlot&) = delete;

private:
    ID3D12Device* device_ = nullptr;
};

}  // Namespace vicious::gpu::rt
