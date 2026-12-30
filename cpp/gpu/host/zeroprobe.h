#pragma once

struct ID3D12CommandQueue;
struct ID3D12Device;

namespace vicious::gpu::host {

// Asks the card once whether its float minimum and maximum order -0 below +0
// as the console's do, and sets VICIOUS_ORDERED_ZEROS=0 for the run when they
// do not (zeroprobe.cpp). As the host device
// is made, before any shader is translated.
// Ask go down `queue`: first big fire, nobody else on it yet.
void zero_probe(ID3D12Device* device, ID3D12CommandQueue* queue);

}  // namespace vicious::gpu::host
