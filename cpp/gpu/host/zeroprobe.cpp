// The start probe of the card's float minimum and maximum (as
// the host device is made).
//
// The translator writes the console's v_max_f32 and v_min_f32 as DXIL's FMax
// and FMin. The console takes -0 for less than +0; where the host's own
// operations do too, nothing more is needed (VICIOUS_ORDERED_ZEROS, on unless
// 0: NVIDIA's and AMD's cards do); elsewhere every such operation that may
// meet two zeros carries a step that gives them the console's order. This
// probe asks the card itself, once, as the host device is made and before any
// shader is translated: one group of one thread computes the maximum and the
// minimum of +0 and -0 in both orders (shaders/probe/zeros.compute.hlsl). If
// the card's answers are not +0, +0, -0, -0, VICIOUS_ORDERED_ZEROS is set to
// 0 for this run, so every translation keeps the step, and the translations
// kept on disk are those made with it (the switch is part of their key). A
// switch set by hand is left as it is. Any failure of the probe itself keeps
// the switch as it was, and is said.
#include "gpu/host/zeroprobe.h"

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <format>
#include <string>

#include "gpu/common.h"
#include "gpu/pipeline/firstset.h"
#include "zero_probe_dxil.h"

namespace vicious::gpu::host {

namespace {

using Microsoft::WRL::ComPtr;

constexpr const char* TARGET = "vicious_gpu::zeroprobe";
constexpr uint32_t POSITIVE_ZERO = 0x0000'0000, NEGATIVE_ZERO = 0x8000'0000;
// max(+0, -0), max(-0, +0), min(+0, -0), min(-0, +0) as the console gives them.
constexpr uint32_t CONSOLE[4] = {POSITIVE_ZERO, POSITIVE_ZERO, NEGATIVE_ZERO, NEGATIVE_ZERO};
constexpr UINT64 BYTES = sizeof CONSOLE;

ComPtr<ID3D12Resource> buffer(ID3D12Device* device, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_FLAGS flags,
                              D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES props{};
    props.Type = heap;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = BYTES;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    ComPtr<ID3D12Resource> r;
    if (FAILED(device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&r))))
        return nullptr;
    return r;
}

// Poke card down `queue`: four grunt back, or which poke go bad.
bool ask(ID3D12Device* device, ID3D12CommandQueue* queue, uint32_t out[4], std::string& failed) {
    const auto fail = [&](const char* what, HRESULT hr) {
        failed = std::format("{} ({:#010x})", what, uint32_t(hr));
        return false;
    };
    ComPtr<ID3D12RootSignature> signature;
    HRESULT hr = device->CreateRootSignature(0, ZERO_PROBE_DXIL, sizeof ZERO_PROBE_DXIL, IID_PPV_ARGS(&signature));
    if (FAILED(hr)) return fail("root signature", hr);
    D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = signature.Get();
    pd.CS = {ZERO_PROBE_DXIL, sizeof ZERO_PROBE_DXIL};
    ComPtr<ID3D12PipelineState> pipeline;
    if (FAILED(hr = device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&pipeline)))) return fail("pipeline", hr);
    auto written = buffer(device, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto read = buffer(device, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!written || !read) return fail("buffers", E_OUTOFMEMORY);
    ComPtr<ID3D12CommandAllocator> allocator;
    if (FAILED(hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))))
        return fail("allocator", hr);
    ComPtr<ID3D12GraphicsCommandList> list;
    if (FAILED(hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                              IID_PPV_ARGS(&list))))
        return fail("list", hr);
    const uint32_t zeros[4] = {POSITIVE_ZERO, NEGATIVE_ZERO, 0, 0};
    list->SetComputeRootSignature(signature.Get());
    pipeline::set_ours(list.Get(), pipeline.Get());
    list->SetComputeRoot32BitConstants(0, 4, zeros, 0);
    list->SetComputeRootUnorderedAccessView(1, written->GetGPUVirtualAddress());
    list->Dispatch(1, 1, 1);
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = written.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &b);
    list->CopyBufferRegion(read.Get(), 0, written.Get(), 0, BYTES);
    if (FAILED(hr = list->Close())) return fail("list close", hr);
    ComPtr<ID3D12Fence> fence;
    if (FAILED(hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) return fail("fence", hr);
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    // Spear gone. No grunt back = card maybe still chew: all meat stay by fire
    // till big sleep, nobody take.
    const auto unanswered = [&](const char* what, HRESULT why) {
        (void)signature.Detach();
        (void)pipeline.Detach();
        (void)written.Detach();
        (void)read.Detach();
        (void)allocator.Detach();
        (void)list.Detach();
        (void)fence.Detach();
        return fail(what, why);
    };
    if (FAILED(hr = queue->Signal(fence.Get(), 1))) return unanswered("signal", hr);
    if (fence->GetCompletedValue() < 1) {
        const HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!done) return unanswered("event", HRESULT_FROM_WIN32(GetLastError()));
        hr = fence->SetEventOnCompletion(1, done);
        const DWORD waited = SUCCEEDED(hr) ? WaitForSingleObject(done, 5000) : WAIT_FAILED;
        // (Bell card may yet hit: no smash bell.)
        if (waited != WAIT_OBJECT_0) return FAILED(hr) ? unanswered("fence event", hr) : unanswered("the card's answer within 5 s", E_FAIL);
        CloseHandle(done);
    }
    void* mapped = nullptr;
    const D3D12_RANGE range{0, size_t(BYTES)};
    if (FAILED(hr = read->Map(0, &range, &mapped)) || !mapped) return fail("map", hr);
    std::memcpy(out, mapped, BYTES);
    const D3D12_RANGE none{0, 0};
    read->Unmap(0, &none);
    return true;
}

}  // namespace

void zero_probe(ID3D12Device* device, ID3D12CommandQueue* queue) {
    wchar_t given[8];
    SetLastError(ERROR_SUCCESS);
    if (GetEnvironmentVariableW(L"VICIOUS_ORDERED_ZEROS", given, 8) != 0 ||
        GetLastError() != ERROR_ENVVAR_NOT_FOUND) {
        log(Level::Info, TARGET, "zeros: VICIOUS_ORDERED_ZEROS set by hand; the card not asked");
        return;
    }
    uint32_t got[4]{};
    std::string failed;
    if (!ask(device, queue, got, failed)) {
        logf(Level::Warn, TARGET,
             "zeros: the card's float minimum and maximum could not be asked: {}; VICIOUS_ORDERED_ZEROS stays on",
             failed);
        return;
    }
    const std::string answers = std::format("max(+0,-0)={:#x} max(-0,+0)={:#x} min(+0,-0)={:#x} min(-0,+0)={:#x}",
                                            got[0], got[1], got[2], got[3]);
    if (std::memcmp(got, CONSOLE, BYTES) == 0) {
        logf(Level::Info, TARGET,
             "zeros: the card's float minimum and maximum order -0 below +0 as the console's: {} "
             "(VICIOUS_ORDERED_ZEROS on)",
             answers);
        return;
    }
    SetEnvironmentVariableW(L"VICIOUS_ORDERED_ZEROS", L"0");
    logf(Level::Warn, TARGET,
         "zeros: the card's float minimum and maximum do not order two zeros as the console's: {}; "
         "VICIOUS_ORDERED_ZEROS=0 for this run, every maximum and minimum that may meet two zeros keeps its own step",
         answers);
}

}  // namespace vicious::gpu::host
