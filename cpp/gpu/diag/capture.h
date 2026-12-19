// Diagnostics: presented frames saved as pictures (VICIOUS_CAPTURE), and in
// builds with diagnostics a captured frame's operations, targets, a grid of
// cells per draw and the bytes draws read (capture.cpp). The C++ callers
// reach it through the C functions of bridge/gpuhost.h, gpudrawtables.h,
// gpupipeline.h, gpuqueue.h and gpudraw.h.
#pragma once

#include <windows.h>
#include <d3d12.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "bridge/gpudrawtables.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::host {
class HostList;
}

namespace vicious::gpu::diag {

// The folder frames go to, if capturing.
const std::filesystem::path* capture_folder();
// The capture key (F7): this frame is captured whole, with its targets.
void capture_key();
// Frames listed in VICIOUS_CAPTURE_FRAMES, asked for on demand, or the
// world's first frames (VICIOUS_CAPTURE_WORLD).
bool capture_listed(uint64_t n);
// At the present of `frame`: the draws run on the host so far.
void capture_frame_drew(uint64_t frame, uint64_t drawn);
// Whether frame `n` is saved.
bool capture_wanted(uint64_t n);
// 8-bit RGBA or BGRA rows (`pitch` bytes apart) saved at half size as
// `<name>.png` / `frame-<n>.png`.
void capture_save_as(const std::string& name, uint32_t width, uint32_t height, size_t pitch, bool bgra,
                     const uint8_t* rows);
void capture_save(uint64_t n, uint32_t width, uint32_t height, size_t pitch, bool bgra, const uint8_t* rows);
// A copy of subresource `sub` of `texture` (in the copy-source state)
// recorded into a readback buffer.
std::optional<std::pair<resource::Com<ID3D12Resource>, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> capture_read_back_of(
    ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* texture, uint32_t sub);
// A frame read back (8-bit colour only) saved.
void capture_save_read_back(uint64_t frame, ID3D12Resource* buffer, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint);

#ifdef VICIOUS_DIAGNOSTICS
// A line of a captured frame's `frame-<n>-ops.txt` (`what` made only then).
void capture_op(size_t list, const std::function<std::string()>& what);
// The number of the last line this thread added; set back after notes
// that do not count.
uint64_t capture_last_op();
void capture_keep_op(uint64_t last);
// A title texture the frame being built renders to or writes.
void capture_note_target(const void* resource);
// At the present of `frame`: the noted targets, cells and bytes saved.
void capture_dump_targets(uint64_t frame);
// VICIOUS_DUMP_DRAW_BYTES's entries in a dumped frame: `each` takes each
// hash and its follows; false when none.
bool capture_bytes_wanted(
    const std::function<void(const std::string&, const std::vector<vicious_gpu_capture_follow>&)>& each);
// Before a draw (line `op`): each view's title bytes now, and copies of the
// host's into the readback buffer recorded on `list`.
void capture_draw_bytes(const host::HostList& list, uint64_t op, std::string stage, std::vector<std::string> notes,
                        const vicious_gpu_byte_view* views, size_t views_n);
// A grid of pixels of a bound 8-bit colour target copied; its first slot.
std::optional<uint64_t> capture_probe_cells(ID3D12GraphicsCommandList* list, ID3D12Resource* texture);
void capture_cells_of_draw(uint64_t op, size_t target, uint64_t before, uint64_t after);
// A grid of a presented picture copied, and whether it was all near black.
resource::Com<ID3D12Resource> capture_probe(ID3D12Device* device, ID3D12GraphicsCommandList* list,
                                            ID3D12Resource* texture);
bool capture_black(ID3D12Resource* buffer);
// The brightest probed channel of the last frames, oldest first.
std::string capture_recent_levels();
#endif

}  // namespace vicious::gpu::diag
