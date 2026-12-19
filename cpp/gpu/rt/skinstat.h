// Diagnostics: the peds' sun-tan textures as a run shows them.
//
// The title keeps a pool of two 256x256 R10G10B10A2 textures with unordered
// access, created with no contents. A ped that takes one has it cleared by
// one compute pass (later passes update it), and the ped's skin draws read
// it; a ped with none reads a fallback texture. A texture read before any
// pass wrote it shows whatever the host made it with.
//
// Counted per such texture: draws that read it and commands that write it
// through unordered access, per frame; when each began (by frame, to set
// beside saved frames); reads before any write.
#pragma once

#ifdef VICIOUS_DIAGNOSTICS

#include <windows.h>

#include <d3d12.h>

#include <cstddef>
#include <string_view>

#include "bridge/gpurt.h"

namespace vicious::gpu::rt::skinstat {

inline constexpr std::string_view TARGET = "vicious_gpu::skinstat";

// A draw or dispatch reads texture `resource` (the title's object) through a
// shader resource view; `desc` its host texture's description.
void read(size_t resource, const D3D12_RESOURCE_DESC& desc);
// A command writes texture `resource` through an unordered access view.
void written(size_t resource, const D3D12_RESOURCE_DESC& desc);
// The lines, per frame: one per texture seen.
void line(double frames);

}  // namespace vicious::gpu::rt::skinstat

#endif
