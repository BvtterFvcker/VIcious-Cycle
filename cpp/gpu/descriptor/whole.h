// A view put into its slot in one piece.
//
// AMD card can read slot while the runtime still write view there: half old,
// half new, texture of no size, card lost. So on those cards the view gets made
// in small heap of the CPU's own first, then copied over whole. Other cards:
// written in place as ever. VICIOUS_VIEWS_APART=1 or 0 picks by hand.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include "bridge/translator.h"
#include "gpu/common.h"

namespace vicious::gpu::descriptor {

class Whole {
public:
    // Takes the place of `at` in the call that makes the view; the copy happens
    // when the whole statement is done.
    Whole(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE at) : device_(device), slot_(at), made_(at) {
        if (apart()) [[unlikely]] made_ = bench(device, at);
    }
    ~Whole() {
        if (made_.ptr != slot_.ptr) [[unlikely]]
            device_->CopyDescriptorsSimple(1, slot_, made_, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }
    Whole(const Whole&) = delete;
    Whole& operator=(const Whole&) = delete;
    operator D3D12_CPU_DESCRIPTOR_HANDLE() const { return made_; }
    // Nothing was made: slot stays as it is.
    void leave() { made_ = slot_; }

private:
    static bool apart() {
        static const bool on = [] {
            const auto v = env("VICIOUS_VIEWS_APART");
            return v == "1" || (v != "0" && vicious_translator_host_vendor() == 0x1002);
        }();
        return on;
    }
    // One place for each thread; the slot itself where no heap comes.
    static D3D12_CPU_DESCRIPTOR_HANDLE bench(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE at) {
        static thread_local Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap;
        if (!heap) {
            const D3D12_DESCRIPTOR_HEAP_DESC one{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
            if (FAILED(device->CreateDescriptorHeap(&one, IID_PPV_ARGS(heap.GetAddressOf())))) return at;
        }
        return heap->GetCPUDescriptorHandleForHeapStart();
    }

    ID3D12Device* device_;
    D3D12_CPU_DESCRIPTOR_HANDLE slot_, made_;
};

}  // namespace vicious::gpu::descriptor
