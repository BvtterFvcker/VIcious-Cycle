// What leaves the card first when it is full, and what is given back when it
// refuses memory.
//
// Ranks (vicious_gpu_card_rank): a full card has the system move memory of
// ours to the PC's, lowest residency priority first, and the card then reads
// it over the bus. Lowest: textures it only reads. Then what nobody ranked.
// Last: what a frame writes (targets, depth and its twins, what shaders
// write, the buffers on the card, ray tracing's structures, frame
// generation's textures), the larger ones longest: high plus the size in
// steps of 10 MB, which is what the system itself gives a resource of its own
// with a target's, a depth's or a shader's write flag, and gives no heap.
//
// Refusals (vicious_gpu_card_refused): a maker whose memory was refused has
// what stands unused given back (empty heaps, the texture heap kept ready,
// the spares and kept textures of whoever asked to be told) and asks once
// more. No wait for the card in it; the maker holds no lock over it.

#include <wrl/client.h>

#include "gpu/memory/shared.h"

extern "C" uint64_t vicious_d3d12ma_stock_drop(void);

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::cardmem";

constexpr size_t LISTENERS = 8;
std::atomic<void (*)(uint32_t)> g_listeners[LISTENERS];

// The bytes of a heap, or of a resource with memory of its own.
uint64_t bytes_of(ID3D12Device* device, ID3D12Pageable* object) {
    Microsoft::WRL::ComPtr<ID3D12Heap> heap;
    if (SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&heap)))) return heap->GetDesc().SizeInBytes;
    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    if (FAILED(object->QueryInterface(IID_PPV_ARGS(&resource)))) return 0;
    const D3D12_RESOURCE_DESC desc = resource->GetDesc();
    if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) return desc.Width;
    const uint64_t bytes = device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    return bytes == UINT64_MAX ? 0 : bytes;
}

}  // namespace

void card_event(uint32_t event) {
    for (auto& f : g_listeners)
        if (auto* const told = f.load(std::memory_order_acquire)) told(event);
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

void vicious_gpu_card_ranks(void* const* objects, size_t n, uint32_t rank) {
    static ID3D12Device1* const device = [] {
        ID3D12Device1* d = nullptr;
        if (ID3D12Device* const host = host_device()) host->QueryInterface(IID_PPV_ARGS(&d));
        return d;
    }();
    if (!device) return;
    const auto priority = [&](ID3D12Pageable* object) {
        if (rank == VICIOUS_GPU_CARD_READ) return D3D12_RESIDENCY_PRIORITY_LOW;
        const uint64_t steps = bytes_of(device, object) / 10'000'000;
        return D3D12_RESIDENCY_PRIORITY(uint32_t(D3D12_RESIDENCY_PRIORITY_HIGH) |
                                        uint32_t(std::min<uint64_t>(steps, 0xFFFF)));
    };
    constexpr size_t AT_ONCE = 64;
    std::array<ID3D12Pageable*, AT_ONCE> some;
    std::array<D3D12_RESIDENCY_PRIORITY, AT_ONCE> to;
    for (size_t i = 0; i < n;) {
        UINT k = 0;
        for (; i < n && k < AT_ONCE; i++) {
            if (!objects[i]) continue;
            some[k] = static_cast<ID3D12Pageable*>(objects[i]);
            to[k] = priority(some[k]);
            k++;
        }
        if (k != 0) device->SetResidencyPriority(k, some.data(), to.data());
    }
}

void vicious_gpu_card_rank(void* object, uint32_t rank) { vicious_gpu_card_ranks(&object, 1, rank); }

void vicious_gpu_card_listen(void (*f)(uint32_t event)) {
    for (auto& slot : g_listeners) {
        void (*none)(uint32_t) = nullptr;
        if (slot.compare_exchange_strong(none, f, std::memory_order_acq_rel) || none == f) return;
    }
}

int32_t vicious_gpu_card_no_memory(int32_t hr) {
    const uint32_t code = uint32_t(hr);
    return code == 0x8007000E || code == 0x80070008 || code == 0x800705AF ? 1 : 0;
}

int32_t vicious_gpu_card_refused(int32_t hr, uint64_t bytes) {
    if (vicious_gpu_card_no_memory(hr) == 0) return 0;
    const uint64_t gave = heaps_give_back() + vicious_d3d12ma_stock_drop();
    card_event(VICIOUS_GPU_CARD_REFUSED);
    static std::atomic<uint64_t> times{0};
    const uint64_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 8 || n % 256 == 0)
        logf(Level::Warn, TARGET,
             "card memory: {} KB refused ({:#010x}, time {} of the run): {} MB of empty heaps given back, asked once more",
             bytes >> 10, uint32_t(hr), n, gave >> 20);
    return 1;
}

void vicious_gpu_card_warned(void) {
    static std::atomic<uint64_t> next{0};
    const uint64_t now = GetTickCount64();
    uint64_t at = next.load(std::memory_order_relaxed);
    if (now < at || !next.compare_exchange_strong(at, now + 1'000, std::memory_order_relaxed)) return;
    heaps_give_back();
    vicious_d3d12ma_stock_drop();
    card_event(VICIOUS_GPU_CARD_REFUSED);
}

}  // extern "C"
