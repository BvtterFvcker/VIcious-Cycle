// Several submissions to the graphics queue in one ExecuteCommandLists while
// the card has work to spare.
#pragma once

#include <d3d12.h>

#include "gpu/resource/resource.h"

namespace vicious::gpu::host {

// The host's graphics queue `queue` as everything of the layer uses it: kept
// as it is with the switch off.
resource::Com<ID3D12CommandQueue> gather_queue(ID3D12Device* device, resource::Com<ID3D12CommandQueue> queue);

// The queue behind one of gather_queue's, for what takes a queue of the
// runtime's own (the swap chain); any other queue as it is.
ID3D12CommandQueue* gather_real(ID3D12CommandQueue* queue);

// Sends what is held now.
void gather_flush();

// If throw made this sun would go at once: nothing clutched, and fire spirit has at most two calls left to burn.
bool gather_short();

}  // namespace vicious::gpu::host
