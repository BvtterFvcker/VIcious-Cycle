// The card's time held at the present, for VICIOUS_FRAME_TIMING
// (frametiming.cpp; asked for only with that switch): a timestamp on the
// graphics queue, which the swap chain presents on, right before the swap
// chain's Present and one right behind it. Frame generation blocks that
// queue until its work has run, so the pair's length is its time. Each stamp
// is a small list of its own, recorded once and sent again when the card is
// done with it; the pairs are read at later presents.
#include <windows.h>

#include <d3d12.h>

#include <algorithm>
#include <array>
#include <memory>
#include <mutex>
#include <optional>

#include "bridge/gpumem.h"
#include "gpu/host/frametiming.h"
#include "gpu/host/host.h"
#include "gpu/host/sidecar.h"

namespace vicious::gpu::host::presentq {

namespace {

// Pairs in the ring.
constexpr uint32_t RING = 64;

struct Pair {
    // Before the present, behind it.
    Com<ID3D12GraphicsCommandList> lists[2];
    // What the fence reaches once both have run; 0: not sent, or read.
    uint64_t value = 0;
};

struct Stamps {
    Com<ID3D12QueryHeap> heap;
    Com<ID3D12Resource> back;
    const uint64_t* at = nullptr;
    Com<ID3D12CommandAllocator> allocator;
    Com<ID3D12Fence> fence;
    uint64_t sent = 0;
    uint64_t frequency = 0;
    std::array<Pair, RING> pairs;
    uint32_t next = 0;
    // The pair whose first stamp was sent for the present being made.
    std::optional<uint32_t> open;
};

std::mutex& LOCK = *new std::mutex();
// The ring, once it is made (under LOCK).
Stamps* MADE = nullptr;

// The ring with its lists recorded; the error where something was not made.
HRESULT make(ID3D12Device* device, ID3D12CommandQueue* queue, Stamps& s) {
    const D3D12_QUERY_HEAP_DESC heap{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2 * RING, 0};
    HRESULT hr = device->CreateQueryHeap(&heap, IID_PPV_ARGS(s.heap.put()));
    if (FAILED(hr)) return hr;
    D3D12_HEAP_PROPERTIES readback{};
    readback.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = 2 * RING * sizeof(uint64_t);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc = {1, 0};
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                         IID_PPV_ARGS(s.back.put()));
    if (FAILED(hr)) return hr;
    vicious_gpu_hostmem_committed(11, &readback, s.back.get());  // Pool::Diagnostics
    // A read-back buffer may stay mapped.
    void* at = nullptr;
    hr = s.back->Map(0, nullptr, &at);
    if (FAILED(hr)) return hr;
    s.at = static_cast<const uint64_t*>(at);
    hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(s.fence.put()));
    if (FAILED(hr)) return hr;
    hr = queue->GetTimestampFrequency(&s.frequency);
    if (FAILED(hr)) return hr;
    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(s.allocator.put()));
    if (FAILED(hr)) return hr;
    for (uint32_t i = 0; i < 2 * RING; i++) {
        Com<ID3D12GraphicsCommandList>& list = s.pairs[i / 2].lists[i % 2];
        hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, s.allocator.get(), nullptr,
                                       IID_PPV_ARGS(list.put()));
        if (FAILED(hr)) return hr;
        // An open list; our heap and buffer, the index inside them.
        list->EndQuery(s.heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, i);
        list->ResolveQueryData(s.heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, i, 1, s.back.get(), uint64_t(i) * 8);
        hr = list->Close();
        if (FAILED(hr)) return hr;
    }
    return S_OK;
}

// The ring, made at the first present with the switch on and kept for the
// run; null without it. Under LOCK.
Stamps* stamps(ID3D12Device* device, ID3D12CommandQueue* queue) {
    static Stamps* const made = [=]() -> Stamps* {
        auto s = std::make_unique<Stamps>();
        if (const HRESULT hr = make(device, queue, *s); FAILED(hr)) {
            logf(Level::Warn, TARGET, "frame timing: no timestamps at the present error={}", error_text(hr));
            return nullptr;
        }
        return s.release();
    }();
    return made;
}

void send(ID3D12CommandQueue* queue, const Pair& pair, size_t which) {
    ID3D12CommandList* lists[1] = {pair.lists[which].get()};
    queue->ExecuteCommandLists(1, lists);
}

}  // namespace

void before_present(ID3D12Device* device, ID3D12CommandQueue* queue) {
    std::lock_guard held(LOCK);
    Stamps* s = MADE = stamps(device, queue);
    if (!s) return;
    // The pairs the card is done with.
    const uint64_t reached = s->fence->GetCompletedValue();
    for (uint32_t k = 0; k < RING; k++) {
        const uint32_t i = (s->next + k) % RING;
        Pair& pair = s->pairs[i];
        if (pair.value == 0 || pair.value > reached) continue;
        pair.value = 0;
        // (A pair across a removed device reads nonsense: more than a second
        // is left out.)
        const uint64_t a = s->at[2 * i], b = s->at[2 * i + 1];
        if (b >= a && b - a < s->frequency) frametiming::present_held(a, b, s->frequency);
    }
    // (No pair free: this present is not timed.)
    s->open.reset();
    if (s->pairs[s->next].value != 0) return;
    s->open = s->next;
    s->next = (s->next + 1) % RING;
    send(queue, s->pairs[*s->open], 0);
}

void after_present(ID3D12CommandQueue* queue) {
    std::lock_guard held(LOCK);
    Stamps* s = MADE;
    if (!s || !s->open) return;
    Pair& pair = s->pairs[*s->open];
    s->open.reset();
    send(queue, pair, 1);
    if (SUCCEEDED(queue->Signal(s->fence.get(), s->sent + 1))) s->sent++;
    pair.value = std::max<uint64_t>(s->sent, 1);
}

}  // namespace vicious::gpu::host::presentq

using namespace vicious::gpu::host;

extern "C" {

void vicious_gpu_presentq_before_present(void* device, void* queue) {
    presentq::before_present(static_cast<ID3D12Device*>(device), static_cast<ID3D12CommandQueue*>(queue));
}
void vicious_gpu_presentq_after_present(void* queue) { presentq::after_present(static_cast<ID3D12CommandQueue*>(queue)); }

}  // extern "C"
