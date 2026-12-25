// The upload memory's arenas (cpp\gpu\memory\staging.cpp): which go while the
// PC is short of memory, and that a piece's arena keeps its number then. The
// buffers are stand-ins: only their references are counted.
#include <d3d12.h>

#include <cstdint>
#include <cstdio>

#include "bridge/gpumem.h"

// What the test's vicious_gpu_finished answers (test_gpu.cpp).
uint64_t test_finished = 0;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

struct Buffer final : ID3D12Resource {
    ULONG references = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override { return --references; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT*, void*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetName(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID, void**) override { return E_NOINTERFACE; }
    HRESULT STDMETHODCALLTYPE Map(UINT, const D3D12_RANGE*, void**) override { return E_NOTIMPL; }
    void STDMETHODCALLTYPE Unmap(UINT, const D3D12_RANGE*) override {}
    D3D12_RESOURCE_DESC STDMETHODCALLTYPE GetDesc() override { return {}; }
    D3D12_GPU_VIRTUAL_ADDRESS STDMETHODCALLTYPE GetGPUVirtualAddress() override { return 0; }
    HRESULT STDMETHODCALLTYPE WriteToSubresource(UINT, const D3D12_BOX*, const void*, UINT, UINT) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE ReadFromSubresource(void*, UINT, UINT, UINT, const D3D12_BOX*) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetHeapProperties(D3D12_HEAP_PROPERTIES*, D3D12_HEAP_FLAGS*) override {
        return E_NOTIMPL;
    }
};

constexpr size_t BUFFERS = 4;
Buffer buffers[BUFFERS];
size_t made = 0;
// The arenas' memory is asked for only while the test runs.
bool asked = false;

// An arena more, and a small piece cut (from the arena being cut from).
vicious_gpu_piece with_new_arena(void* staging) {
    vicious_gpu_piece piece{};
    void* arena = vicious_gpu_staging_make(staging, 256, 0);
    check(arena && vicious_gpu_staging_cut_with(staging, 256, &arena, &piece) == 1 && !arena,
          "a new arena is taken and a piece cut");
    return piece;
}

vicious_gpu_piece cut(void* staging, uint64_t len) {
    vicious_gpu_piece piece{};
    uint64_t want[2] = {};
    check(vicious_gpu_staging_cut(staging, len, &piece, want) == 1, "a piece is cut from what there is");
    return piece;
}

}  // namespace

// The test's vicious_gpu_upload_buffer (test_gpu.cpp).
int32_t test_upload_buffer(void** buffer, uint8_t** data) {
    // (Nothing is written into a piece here: where it lies is all that counts.)
    static uint8_t memory;
    if (!asked || made == BUFFERS) return 0;
    *buffer = &buffers[made++];
    *data = &memory;
    return 1;
}

void test_staging_arenas() {
    constexpr uint64_t MOST = 16ull << 20;  // the largest piece: two fill an arena
    asked = true;
    void* staging = vicious_gpu_staging_new("test", 4, [](void*, int32_t, uint64_t) {}, nullptr);

    for (int i = 0; i < 3; i++) check(with_new_arena(staging).arena == 0, "the first arena is cut from while it has room");
    check(vicious_gpu_staging_give_back(staging) == &buffers[2], "of two free arenas one goes");
    check(vicious_gpu_staging_give_back(staging) == nullptr, "one spare arena stays");
    check(buffers[2].references == 1, "its last reference is the caller's");

    check(cut(staging, MOST).arena == 0, "the arena being cut from stayed");
    const vicious_gpu_piece next = cut(staging, MOST);
    check(next.arena == 1 && next.buffer == &buffers[1] && next.offset == 0, "the spare one is cut from next");
    check(vicious_gpu_staging_give_back(staging) == nullptr, "an arena whose pieces wait stays");

    const vicious_gpu_piece after = with_new_arena(staging);
    check(after.arena == 1 && after.buffer == &buffers[1], "a new arena in the place of the one that went: no number moves");

    for (int i = 0; i < 4; i++) vicious_gpu_staging_taken(staging, 0, 7);
    test_finished = 6;
    check(vicious_gpu_staging_give_back(staging) == nullptr, "one the card still reads stays");
    test_finished = 7;
    check(vicious_gpu_staging_give_back(staging) == &buffers[3], "once it has finished there is one to spare");
    const vicious_gpu_piece again = cut(staging, MOST);
    check(again.arena == 0 && again.offset == 0, "a finished arena is cut from again from its start");

    test_finished = 0;
    asked = false;
}

int test_staging_failures() { return failures; }
