// The host's buffers of its own kinds and the card's memory as the system
// counts it: buffers in the PC's memory that
// shaders write, buffers in the card's memory the CPU maps, unordered-access
// buffers committed or placed in a heap of their own; and the texts the
// device-removal report makes of what the lists noted.
#include "gpu/host/host.h"

#include <algorithm>
#include <mutex>
#include <string>

#include "gpu/commands/hoststall.h"
#include "gpu/memory/shared.h"

namespace vicious::gpu::host {

namespace {

D3D12_RESOURCE_DESC buffer_desc(uint64_t size, D3D12_RESOURCE_FLAGS flags) {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = std::max<uint64_t>(size, 1);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc = {1, 0};
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    return desc;
}

}  // namespace

// ---- the card's memory ----

// VICIOUS_VRAM_RESERVE (1 any card, 0 none; unset: cards with under 10 GiB of
// their own): the card's memory reserved for this process
// (SetVideoMemoryReservation), as much as the system offers, never more than
// its budget for us. Windows moves memory above a reservation to the PC's
// first when the card runs full, and does not always bring it back: the
// frames stayed slow after a short peak until the next start. Looked at once
// a second at most; a thread that finds another looking goes on.
constexpr uint64_t RESERVE_BELOW = uint64_t(10) << 30;
constexpr uint64_t RESERVE_STEP = uint64_t(32) << 20;
constexpr uint64_t RESERVE_SAID = uint64_t(256) << 20;
constexpr uint32_t RESERVE_TRIES = 5;

static bool reserve_on(IDXGIAdapter3* adapter) {
    static const bool on = [&] {
        DXGI_ADAPTER_DESC1 desc{};
        const uint64_t memory = SUCCEEDED(adapter->GetDesc1(&desc)) ? uint64_t(desc.DedicatedVideoMemory) : 0;
        const std::string asked = env("VICIOUS_VRAM_RESERVE");
        // (a part of the PC's memory given to a processor's own graphics is
        // no card's)
        const bool card = memory >= (uint64_t(2) << 30);
        const bool v = asked == "0" ? false : asked == "1" ? true : card && memory < RESERVE_BELOW;
        logf(Level::Info, TARGET,
             "card memory: reserved for this process on cards under {} MB of their own (VICIOUS_VRAM_RESERVE, 0 "
             "turns it off, 1 on for any card) on={} card={} MB",
             RESERVE_BELOW >> 20, v, memory >> 20);
        return v;
    }();
    return on;
}

// The reservation asked anew where what the system offers moved.
static void reserve_look(IDXGIAdapter3* adapter, const DXGI_QUERY_VIDEO_MEMORY_INFO& own) {
    if (!reserve_on(adapter)) return;
    static std::mutex one;
    static uint64_t looked = 0, set = 0;
    static uint32_t refused = 0;
    std::unique_lock held(one, std::try_to_lock);
    if (!held.owns_lock() || refused >= RESERVE_TRIES) return;
    const uint64_t now = GetTickCount64();
    if (looked != 0 && now - looked < 1'000) return;
    looked = now;
    const uint64_t target = std::min(std::max(own.AvailableForReservation, own.CurrentReservation), own.Budget);
    const uint64_t moved = target > set ? target - set : set - target;
    if (target == 0 || (moved < RESERVE_STEP && own.CurrentReservation + RESERVE_STEP >= target)) return;
    const HRESULT hr = adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, target);
    if (FAILED(hr)) {
        if (++refused == 1 || refused == RESERVE_TRIES)
            logf(Level::Warn, TARGET, "card memory: the system refused to reserve {} MB (0x{:08X}), try {} of {}",
                 target >> 20, uint32_t(hr), refused, RESERVE_TRIES);
        return;
    }
    refused = 0;
    logf(moved >= RESERVE_SAID ? Level::Info : Level::Debug, TARGET,
         "card memory: {} MB of the card's own reserved for this process (the system could reserve {} MB, its budget "
         "for us {} MB, held before {} MB)",
         target >> 20, own.AvailableForReservation >> 20, own.Budget >> 20, own.CurrentReservation >> 20);
    set = target;
}

std::optional<std::array<uint64_t, 4>> Host::video_memory() const {
    if (!adapter) return std::nullopt;
    DXGI_QUERY_VIDEO_MEMORY_INFO own{};
    DXGI_QUERY_VIDEO_MEMORY_INFO shared{};
    if (FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &own))) return std::nullopt;
    if (FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &shared))) return std::nullopt;
    reserve_look(adapter.get(), own);
    // The card's budget moved by 256 MB or more since the last look: said
    // at once, with what was in use at the last look, so the log has the
    // moment. (It fell from 11,242 MB to some 10,300 MB with the first world
    // frame in seven runs, and the memory line, seconds later, was the first
    // to show it. The swap chain is made once, at the start.)
    static std::atomic<uint64_t> LAST[3] = {};
    const uint64_t now[3] = {own.Budget, own.CurrentUsage, shared.CurrentUsage};
    uint64_t last[3];
    for (size_t i = 0; i < 3; i++) last[i] = LAST[i].exchange(now[i], std::memory_order_relaxed);
    const uint64_t moved = last[0] > own.Budget ? last[0] - own.Budget : own.Budget - last[0];
    if (last[0] != 0 && moved >= (uint64_t(256) << 20)) {
        logf(Level::Debug, TARGET,
             "card memory: the system changed its budget from {} MB to {} MB (frame {}); at the last look {} MB of "
             "the card's and {} MB of the PC's shared memory were in use",
             last[0] >> 20, own.Budget >> 20, frame_now(), last[1] >> 20, last[2] >> 20);
        log_video_memory("right after that change");
    }
    return std::array<uint64_t, 4>{own.Budget, own.CurrentUsage, shared.Budget, shared.CurrentUsage};
}

std::optional<std::array<std::array<uint64_t, 4>, 2>> Host::video_memory_groups() const {
    if (!adapter) return std::nullopt;
    DXGI_QUERY_VIDEO_MEMORY_INFO own{};
    DXGI_QUERY_VIDEO_MEMORY_INFO shared{};
    if (FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &own))) return std::nullopt;
    if (FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &shared))) return std::nullopt;
    auto all = [](const DXGI_QUERY_VIDEO_MEMORY_INFO& m) {
        return std::array<uint64_t, 4>{m.Budget, m.CurrentUsage, m.AvailableForReservation, m.CurrentReservation};
    };
    return std::array<std::array<uint64_t, 4>, 2>{all(own), all(shared)};
}

void Host::log_video_memory(std::string_view when) const {
    const auto groups = video_memory_groups();
    if (!groups) return;
    const auto& [own, shared] = *groups;
    logf(Level::Debug, TARGET,
         "video memory as the system counts it, {}: the card's own: budget {} MB, in use {} MB, {} MB could still be "
         "reserved, {} MB reserved; the PC's shared with the card: budget {} MB, in use {} MB, {} MB could still be "
         "reserved, {} MB reserved",
         when, own[0] >> 20, own[1] >> 20, own[2] >> 20, own[3] >> 20, shared[0] >> 20, shared[1] >> 20,
         shared[2] >> 20, shared[3] >> 20);
}

// ---- buffers ----

std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> Host::shared_scratch(Pool pool, uint64_t size,
                                                                            Here at) const {
    const std::string_view file = at.file_name();
    Com<ID3D12Resource> buffer(memory::heaps_buffer(device.get(), memory::HeapKind::Shared, pool, size,
                                                    D3D12_RESOURCE_STATE_COMMON,
                                                    D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, file.data(),
                                                    file.size(), at.line()));
    if (buffer) {
        void* data = nullptr;
        if (SUCCEEDED(buffer->Map(0, nullptr, &data))) return std::make_pair(std::move(buffer), static_cast<uint8_t*>(data));
    }
    return shared_buffer(pool, size, at);
}

std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> Host::shared_buffer(Pool pool, uint64_t size,
                                                                            Here at) const {
    made_at("shared buffer", size, at);
    MADE[2].fetch_add(1, std::memory_order_relaxed);
    MADE[3].fetch_add(size, std::memory_order_relaxed);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_CUSTOM;
    heap.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK;
    heap.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
    const D3D12_RESOURCE_DESC desc = buffer_desc(size, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    Com<ID3D12Resource> buffer;
    void* data = nullptr;
    // (VICIOUS_HOST_STALL: the creation and the map timed apart.)
    HRESULT hr = S_OK;
    {
        auto t = commands::hoststall_begin(commands::Kind::SharedCreate, size);
        hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                             IID_PPV_ARGS(buffer.put()));
    }
    if (SUCCEEDED(hr)) {
        if (!buffer) {
            hr = E_POINTER;
        } else {
            auto t = commands::hoststall_begin(commands::Kind::SharedMap, size);
            hr = buffer->Map(0, nullptr, &data);
        }
    }
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "host buffers: no shared buffer error={} size={}", HostError{hr, {}}.text(), size);
        return std::nullopt;
    }
    vicious_gpu_hostmem_committed(size_t(pool), &heap, buffer.get());
    note_buffer("shared", buffer.get(), size);
    return std::make_pair(std::move(buffer), static_cast<uint8_t*>(data));
}

std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> Host::card_mapped_buffer(Pool pool, uint64_t size) const {
    return card_mapped_buffer_as(pool, size, false);
}

std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> Host::card_mapped_buffer_as(Pool pool, uint64_t size,
                                                                                    bool uav) const {
    static const bool supported = [this] {
        D3D12_FEATURE_DATA_D3D12_OPTIONS16 options{};
        return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &options, sizeof(options))) &&
               options.GPUUploadHeapSupported;
    }();
    if (!supported) return std::nullopt;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_GPU_UPLOAD;
    const D3D12_RESOURCE_DESC desc =
        buffer_desc(size, uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE);
    Com<ID3D12Resource> buffer;
    void* data = nullptr;
    auto t = commands::hoststall_begin(commands::Kind::CardMapped, size);  // VICIOUS_HOST_STALL
    HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON,
                                                 nullptr, IID_PPV_ARGS(buffer.put()));
    if (SUCCEEDED(hr)) hr = buffer ? buffer->Map(0, nullptr, &data) : E_POINTER;
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "host buffers: no buffer in the card's memory that the CPU maps error={} size={}",
             HostError{hr, {}}.text(), size);
        return std::nullopt;
    }
    vicious_gpu_hostmem_committed(size_t(pool), &heap, buffer.get());
    note_buffer("mapped in the card's memory", buffer.get(), size);
    return std::make_pair(std::move(buffer), static_cast<uint8_t*>(data));
}

Com<ID3D12Resource> Host::uav_buffer(Pool pool, uint64_t size, Here at) const {
    made_at("card buffer", size, at);
    MADE[4].fetch_add(1, std::memory_order_relaxed);
    MADE[5].fetch_add(size, std::memory_order_relaxed);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    const D3D12_RESOURCE_DESC desc = buffer_desc(size, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    Com<ID3D12Resource> buffer;
    auto t = commands::hoststall_begin(commands::Kind::CardBuffer, size);  // VICIOUS_HOST_STALL
    const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON,
                                                       nullptr, IID_PPV_ARGS(buffer.put()));
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "host buffers: no unordered-access buffer error={} size={}", HostError{hr, {}}.text(),
             size);
        return {};
    }
    if (buffer) {
        vicious_gpu_hostmem_committed(size_t(pool), &heap, buffer.get());
        note_buffer("unordered access", buffer.get(), size);
    }
    return buffer;
}

// VICIOUS_SMALL_BUFFERS_PLACED (on unless `0`): uav_piece places its
// buffers in a standing heap. Said once, at the first.
bool small_buffers_placed_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_SMALL_BUFFERS_PLACED") != "0";
        logf(Level::Info, TARGET,
             "host buffers: small buffers made in play (the indirect budget, uploaded buffer objects) are pieces of a "
             "standing heap where one fits (VICIOUS_SMALL_BUFFERS_PLACED) on={}",
             v);
        return v;
    }();
    return on;
}

Com<ID3D12Resource> Host::uav_piece(Pool pool, uint64_t size, Here at) const {
    if (small_buffers_placed_on()) {
        const std::string_view file = at.file_name();
        Com<ID3D12Resource> buffer(memory::heaps_buffer(device.get(), memory::HeapKind::Card, pool, size,
                                                        D3D12_RESOURCE_STATE_COMMON,
                                                        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, file.data(),
                                                        file.size(), at.line()));
        if (buffer) return buffer;
    }
    return uav_buffer(pool, size, at);
}

// A heap of `lead + size` bytes with the buffer placed `lead` into it, so a
// further buffer placed in the heap can also begin below the first one's
// first byte.
std::optional<std::pair<Com<ID3D12Resource>, Com<ID3D12Heap>>> Host::uav_buffer_in_heap(Pool pool, uint64_t size,
                                                                                       uint64_t lead, Here at) const {
    made_at("card buffer", size, at);
    MADE[4].fetch_add(1, std::memory_order_relaxed);
    MADE[5].fetch_add(size, std::memory_order_relaxed);
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = std::max<uint64_t>(lead + size, 1);
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    desc.Alignment = 0;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    Com<ID3D12Heap> heap;
    HRESULT hr = S_OK;
    {
        auto t = commands::hoststall_begin(commands::Kind::CardHeap, lead + size);  // VICIOUS_HOST_STALL
        hr = device->CreateHeap(&desc, IID_PPV_ARGS(heap.put()));
    }
    if (FAILED(hr) || !heap) {
        logf(Level::Warn, TARGET, "host buffers: no heap in the card's memory for an unordered-access buffer size={}",
             lead + size);
        return std::nullopt;
    }
    vicious_gpu_hostmem_heap(size_t(pool), heap.get());
    Com<ID3D12Resource> buffer = uav_buffer_from(heap.get(), lead, size);
    if (!buffer) return std::nullopt;
    note_buffer("unordered access, over a heap of its own", buffer.get(), size);
    return std::make_pair(std::move(buffer), std::move(heap));
}

std::atomic<int32_t> gpu_upload_heaps_{-1};

std::optional<Host::MappedInHeap> Host::mapped_buffer_in_heap(Pool pool, uint64_t size, uint64_t lead,
                                                              Here at) const {
    if (gpu_upload_heaps_.load(std::memory_order_acquire) != 1) return std::nullopt;
    made_at("card buffer", size, at);
    MADE[4].fetch_add(1, std::memory_order_relaxed);
    MADE[5].fetch_add(size, std::memory_order_relaxed);
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = std::max<uint64_t>(lead + size, 1);
    desc.Properties.Type = D3D12_HEAP_TYPE_GPU_UPLOAD;
    desc.Alignment = 0;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    MappedInHeap made;
    HRESULT hr = S_OK;
    {
        auto t = commands::hoststall_begin(commands::Kind::CardHeap, lead + size);  // VICIOUS_HOST_STALL
        hr = device->CreateHeap(&desc, IID_PPV_ARGS(made.heap.put()));
    }
    if (FAILED(hr) || !made.heap) {
        logf(Level::Warn, TARGET, "host buffers: no GPU upload heap error={} size={}", HostError{hr, {}}.text(),
             lead + size);
        return std::nullopt;
    }
    vicious_gpu_hostmem_heap(size_t(pool), made.heap.get());
    made.buffer = uav_buffer_from(made.heap.get(), lead, size);
    if (!made.buffer) return std::nullopt;
    void* data = nullptr;
    hr = made.buffer->Map(0, nullptr, &data);
    if (FAILED(hr) || !data) {
        logf(Level::Warn, TARGET, "host buffers: a buffer in a GPU upload heap not mapped error={} size={}",
             HostError{hr, {}}.text(), size);
        return std::nullopt;
    }
    made.data = static_cast<uint8_t*>(data);
    note_buffer("unordered access, mapped, over a GPU upload heap of its own", made.buffer.get(), size);
    return made;
}

Com<ID3D12Resource> Host::uav_buffer_from(ID3D12Heap* heap, uint64_t from, uint64_t size, bool tight) const {
    // D3D12_RESOURCE_FLAG_USE_TIGHT_ALIGNMENT: newer than the Windows SDK's
    // headers, taken by the runtime shipped beside the executable.
    constexpr auto USE_TIGHT_ALIGNMENT = D3D12_RESOURCE_FLAGS(0x400);
    const D3D12_RESOURCE_DESC desc = buffer_desc(
        size, tight ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | USE_TIGHT_ALIGNMENT
                    : D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    Com<ID3D12Resource> buffer;
    HRESULT hr = S_OK;
    {
        auto t = commands::hoststall_begin(commands::Kind::CardPlaced, size);  // VICIOUS_HOST_STALL
        hr = device->CreatePlacedResource(heap, from, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                          IID_PPV_ARGS(buffer.put()));
    }
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "host buffers: no unordered-access buffer placed in its heap error={} from={} size={}",
             HostError{hr, {}}.text(), from, size);
        return {};
    }
    return buffer;
}

// ---- the device-removal report's texts ----

std::string last_notes(std::span<const HostList* const> runs) {
    std::string text;
    for (size_t i = 0; i < runs.size(); i++) {
        auto notes = runs[i]->notes.lock();
        const size_t from = notes->size() > 6 ? notes->size() - 6 : 0;
        for (size_t k = from; k < notes->size(); k++)
            text += std::format("; list {} of {}, of its {}: {}", i, runs.size(), notes->size(), (*notes)[k].first);
    }
    return text;
}

std::string fault_in(uint64_t va, std::pair<uint64_t, uint64_t> range) {
    const auto [start, bytes] = range;
    const uint64_t end = start + bytes;
    if (va < start) return std::format(" (fault {:#x} below its source)", start - va);
    if (va < end) return std::format(" (fault at source +{:#x})", va - start);
    return std::format(" (fault {:#x} past its source's end)", va - end);
}

std::string in_flight(std::span<const D3D12_AUTO_BREADCRUMB_OP> history,
                      std::span<const std::pair<uint32_t, std::string>> markers, size_t done) {
    auto barrier = [](D3D12_AUTO_BREADCRUMB_OP op) { return op == D3D12_AUTO_BREADCRUMB_OP_RESOURCEBARRIER; };
    size_t from = 0;
    for (size_t i = done; i-- > 0;) {
        if (barrier(history[i])) {
            from = i + 1;
            break;
        }
    }
    size_t to = history.size();
    for (size_t i = done; i < history.size(); i++) {
        if (barrier(history[i])) {
            to = std::max(i, done + 1);
            break;
        }
    }
    std::string text = std::format(", commands {}..{} between its barriers:", from, to);
    size_t shown = 0;
    // From just before the command the GPU had not finished: the first
    // twelve after the barrier named draws long done when a list of 79 mesh
    // draws stopped at its 45th.
    for (size_t i = std::max(from, done > 4 ? done - 4 : 0); i < to; i++) {
        const auto op = history[i];
        if (op == D3D12_AUTO_BREADCRUMB_OP_SETMARKER || shown == 12) continue;
        shown++;
        std::string_view marker = "no marker";
        if (i > 0 && history[i - 1] == D3D12_AUTO_BREADCRUMB_OP_SETMARKER) {
            for (const auto& [at, s] : markers) {
                if (size_t(at) == i - 1) {
                    marker = s;
                    break;
                }
            }
        }
        text += std::format("; command {} (op {}): {}", i, int32_t(op), marker);
    }
    return text;
}

}  // namespace vicious::gpu::host
