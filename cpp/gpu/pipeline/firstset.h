// A pipeline's first time on a list.
#pragma once

#include <d3d12.h>

#include <atomic>

namespace vicious::gpu::pipeline {

// How far a pipeline's first time is.
enum class FirstSet : uint8_t { None, Under, Done };

// Sets `pso` on `list`, an open one. At a pipeline's first time the driver gets the pipeline ready for the card, 1.5 ms on
// average and up to 28, and two threads at it at once can fault inside
// NVIDIA's driver: one does it, whoever else wants that pipeline meanwhile
// waits. Of one made in play its worker does it (make.cpp, first_use).
inline void set_pipeline(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pso, std::atomic<FirstSet>& set) {
    FirstSet was = set.load(std::memory_order_acquire);
    while (was != FirstSet::Done) {
        if (was == FirstSet::None && set.compare_exchange_strong(was, FirstSet::Under, std::memory_order_acquire)) {
            list->SetPipelineState(pso);
            set.store(FirstSet::Done, std::memory_order_release);
            set.notify_all();
            return;
        }
        if (was == FirstSet::Under) set.wait(was, std::memory_order_acquire);
        was = set.load(std::memory_order_acquire);
    }
    list->SetPipelineState(pso);
}

}  // namespace vicious::gpu::pipeline
