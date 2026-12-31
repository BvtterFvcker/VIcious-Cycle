// Card memory the CPU writes straight into (Resizable BAR), a heap at a time.
//
// Windows makes such heaps where it reports GPU upload heaps: from Windows 11
// 24H2 on, with a card whose memory the CPU sees whole. Where it reports none,
// NVIDIA's driver is asked: its own heap call takes a write-combined heap of
// the PC's kind with a flag that puts it into the card's memory. The driver
// may place such a heap in the PC's memory without a word, so its way counts
// only once a first heap was seen to take room on the card.
#include "gpu/host/host.h"

#include "bridge/gpupresent.h"
#include "core/pc.h"
#include "core/steps.h"

namespace vicious::gpu::host {

// -1 not asked yet, 0 none, 1 Windows', 2 the driver's.
std::atomic<int32_t> gpu_upload_heaps_{-1};

namespace {

constexpr uint64_t MB = 1 << 20;
// The part of the card's memory the CPU sees without Resizable BAR: too
// little for the title's graphics heap, and used by the driver itself.
constexpr uint64_t SMALL_WINDOW = 256 * MB;
// Left free there for the driver.
constexpr uint64_t KEPT_FREE = 32 * MB;
constexpr uint64_t FIRST = 64 * MB;

struct HeapParams {
    uint32_t version = uint32_t(sizeof(HeapParams)) | (1u << 16);
    uint32_t flags = 1;  // in the card's memory the CPU sees
};
using Ask = void*(__cdecl*)(uint32_t);
using Visible = int32_t(__cdecl*)(ID3D12Device*, uint64_t* total, uint64_t* free);
using Make = int32_t(__cdecl*)(ID3D12Device*, const D3D12_HEAP_DESC*, const HeapParams*, REFIID, void**);
Visible visible_ = nullptr;
Make make_ = nullptr;

// (A driver that takes these calls in another shape than the known one is
// one without them.)
bool visible(ID3D12Device* device, uint64_t& total, uint64_t& free) {
    __try {
        return visible_(device, &total, &free) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
int32_t make(ID3D12Device* device, const D3D12_HEAP_DESC* desc, const HeapParams* params, void** heap) {
    __try {
        return make_(device, desc, params, __uuidof(ID3D12Heap), heap);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// `narrow`: pup hole will do.
HRESULT drivers_heap(ID3D12Device* device, uint64_t bytes, Com<ID3D12Heap>& out, bool narrow = false) {
    constexpr uint64_t PLACE = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    bytes = (bytes + PLACE - 1) / PLACE * PLACE;
    uint64_t total = 0, free = 0;
    if (!visible(device, total, free) || (!narrow && total <= SMALL_WINDOW) || free < bytes + KEPT_FREE) return E_OUTOFMEMORY;
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = bytes;
    desc.Properties.Type = D3D12_HEAP_TYPE_CUSTOM;
    desc.Properties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE;
    desc.Properties.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    const HeapParams params;
    void* heap = nullptr;
    if (make(device, &desc, &params, &heap) != 0 || !heap) return E_OUTOFMEMORY;
    out = Com<ID3D12Heap>(static_cast<ID3D12Heap*>(heap));
    return S_OK;
}

// Whether the driver has the calls, the CPU sees more of the card's memory
// than the small window, and a first heap takes its room there.
bool drivers_heaps(ID3D12Device* device, std::string& why) {
    const auto ask = reinterpret_cast<Ask>(vicious_gpu_reflex_interface(nullptr, nullptr));
    if (!ask) return why = "no NVIDIA driver", false;
    visible_ = reinterpret_cast<Visible>(ask(0x26322BC3));
    make_ = reinterpret_cast<Make>(ask(0x924BE9D6));
    if (!visible_ || !make_) return why = "the driver is too old for its own", false;
    uint64_t total = 0, before = 0, after = 0;
    if (!visible(device, total, before)) return why = "the driver gave no figure", false;
    if (total <= SMALL_WINDOW)
        return why = std::format("Resizable BAR is off: the CPU sees {} MB of the card's memory, {} MB of it free",
                                 total / MB, before / MB),
               false;
    Com<ID3D12Heap> first;
    if (FAILED(drivers_heap(device, FIRST, first))) return why = "the driver made none", false;
    if (!visible(device, total, after) || after + FIRST / 2 > before)
        return why = std::format("the driver put it into the PC's memory, {} of {} MB the CPU sees were free",
                                 before / MB, total / MB),
               false;
    why = std::format("the driver's own, {} MB of the card's memory seen by the CPU", total / MB);
    return true;
}

// Pup hole of 256 MB stands open on each fire spirit of this tribe, Resizable BAR or no: too little for big beast's
// meat pile, room for few small bundles nearly each spell sniffs. One pile, cut forward just: bundles live till bones
// white. Rest stays for tamer and other tribes.
constexpr uint64_t WINDOW_LEFT = 64 * MB, WINDOW_TABLES = 48 * MB;
struct Window {
    std::mutex lock;
    Com<ID3D12Heap> heap;
    uint64_t used = 0;
};
Window window_;

void window_open(ID3D12Device* device, std::string& how) {
    if (!core::step_on("M3")) return;
    if (!visible_ || !make_) {
        const auto ask = reinterpret_cast<Ask>(vicious_gpu_reflex_interface(nullptr, nullptr));
        if (!ask) return;
        visible_ = reinterpret_cast<Visible>(ask(0x26322BC3));
        make_ = reinterpret_cast<Make>(ask(0x924BE9D6));
    }
    uint64_t total = 0, before = 0, after = 0;
    if (!visible_ || !make_ || !visible(device, total, before) || before < WINDOW_TABLES + WINDOW_LEFT) return;
    Com<ID3D12Heap> heap;
    if (FAILED(drivers_heap(device, WINDOW_TABLES, heap, true))) return;
    // (It went into Camp's cave: no good to anybody.)
    if (!visible(device, total, after) || after + WINDOW_TABLES / 2 > before) return;
    vicious_gpu_hostmem_card_heap(size_t(Pool::Bind), heap.get());
    vicious_gpu_card_rank(heap.get(), VICIOUS_GPU_CARD_DRAWN);
    std::lock_guard g(window_.lock);
    window_.heap = std::move(heap);
    how += std::format("; the shaders' own tables in {} MB of what the CPU does see", WINDOW_TABLES / MB);
}

}  // namespace

Com<ID3D12Resource> window_buffer(ID3D12Device* device, uint64_t size, uint8_t** data) {
    constexpr uint64_t PLACE = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    std::lock_guard g(window_.lock);
    if (!window_.heap || size == 0 || window_.used + size > WINDOW_TABLES) return {};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Com<ID3D12Resource> buffer;
    void* at = nullptr;
    if (FAILED(device->CreatePlacedResource(window_.heap.get(), window_.used, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(buffer.put()))) ||
        FAILED(buffer->Map(0, nullptr, &at)))
        return {};
    window_.used += (size + PLACE - 1) / PLACE * PLACE;
    *data = static_cast<uint8_t*>(at);
    return buffer;
}

void gpu_upload_heaps_ask(ID3D12Device* device) {
    D3D12_FEATURE_DATA_D3D12_OPTIONS16 options{};
    const bool windows = SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &options, sizeof(options))) &&
                         options.GPUUploadHeapSupported;
    // VICIOUS_CARD_HEAPS=driver: the driver's way where Windows has one too;
    // none: as on a PC without Resizable BAR.
    // =small: as there, but with its 256 MB.
    const std::string asked = core::play_as().no_bar ? "none" : env("VICIOUS_CARD_HEAPS");
    const bool modest = asked == "small";
    std::string how = asked == "none" || modest ? "none, as asked" : "Windows'";
    int32_t has = windows && asked != "none" && !modest ? 1 : 0;
    if (asked == "driver" || (!windows && asked != "none" && !modest)) has = drivers_heaps(device, how) ? 2 : has;
    if (has == 0 && asked != "none") window_open(device, how);
    gpu_upload_heaps_.store(has, std::memory_order_release);
    logf(Level::Info, TARGET,
         "host device: card memory the CPU writes straight into (GPU upload heaps, Resizable BAR) supported={} by "
         "Windows={} ({})",
         has > 0, windows, how);
}

HRESULT card_heap(ID3D12Device* device, Pool pool, uint64_t bytes, Com<ID3D12Heap>& out) {
    HRESULT hr = E_NOTIMPL;
    switch (gpu_upload_heaps_.load(std::memory_order_acquire)) {
    case 1: {
        D3D12_HEAP_DESC desc{};
        desc.SizeInBytes = bytes;
        desc.Properties.Type = D3D12_HEAP_TYPE_GPU_UPLOAD;
        desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
        hr = device->CreateHeap(&desc, IID_PPV_ARGS(out.put()));
        break;
    }
    case 2: hr = drivers_heap(device, bytes, out); break;
    default: break;
    }
    if (SUCCEEDED(hr) && !out) hr = E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) {
        vicious_gpu_hostmem_card_heap(size_t(pool), out.get());
        vicious_gpu_card_rank(out.get(), VICIOUS_GPU_CARD_DRAWN);
    }
    return hr;
}

}  // namespace vicious::gpu::host
