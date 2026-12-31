// Each ExecuteCommandLists costs the card about 0.15 ms between its work and
// the next one's, however far ahead it was sent, and a frame makes about
// thirteen. While the card still has two whole sends to run, a send to the
// graphics queue is held with the fence signals behind it and goes with the
// next ones in one call, their signals behind the last.
//
// The queue the layer holds is an object of its own in front of the
// runtime's: it holds the sends and the signals, and any other use of the
// queue (a wait, tile mappings, the present) sends what is held first, so
// the order on the queue stays the one it was given. Nothing is held past a
// present, for more than HELD_MOST sends, for longer than about 0.7 ms, or
// once the card has only one whole send left to run (a thread of its own sends
// it then): a thread waiting for a held signal waits that much at most. Between the lists of two sends stands a list with one
// barrier for everything, as the end of a call is.
#include "gpu/host/sendgather.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "gpu/commands/barriers.h"
#include "gpu/common.h"

namespace vicious::gpu::host {

namespace {

using resource::Com;

constexpr const char* TARGET = "vicious_gpu::host";

// The sends one call takes at most.
constexpr size_t HELD_MOST = 4;
// How long a send is held at most, in ns.
constexpr uint64_t HELD_NS = 700'000;

class Queue final : public ID3D12CommandQueue {
public:
    explicit Queue(Com<ID3D12CommandQueue> real) : real_(std::move(real)) {}

    // The barrier lists and the thread that ends a hold; false: the queue is
    // used as it is.
    bool start(ID3D12Device* device) {
        if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator_.put()))))
            return false;
        for (auto& b : between_) {
            if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.get(), nullptr,
                                                 IID_PPV_ARGS(b.put()))))
                return false;
            const bool recorded = commands::barriers_sync_on(b.get());
            if (FAILED(b->Close()) || !recorded) return false;
        }
        try {
            std::thread([this] {
                SetThreadDescription(GetCurrentThread(), L"vicious send hold");
                watch();
            }).detach();
        } catch (const std::system_error&) {
            return false;
        }
        return true;
    }

    ID3D12CommandQueue* real() const { return real_.get(); }

    void flush() {
        std::lock_guard held(lock_);
        send();
    }

    bool is_short() {
        std::lock_guard held(lock_);
        return sends_ == 0 && !busy();
    }

    // IUnknown. The object is the host's, which lives as long as the program.
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (id == __uuidof(IUnknown) || id == __uuidof(ID3D12Object) || id == __uuidof(ID3D12DeviceChild) ||
            id == __uuidof(ID3D12Pageable) || id == __uuidof(ID3D12CommandQueue)) {
            AddRef();
            *out = static_cast<ID3D12CommandQueue*>(this);
            return S_OK;
        }
        flush();
        return real_->QueryInterface(id, out);
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return refs_.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG STDMETHODCALLTYPE Release() override { return refs_.fetch_sub(1, std::memory_order_acq_rel) - 1; }

    // ID3D12Object, ID3D12DeviceChild.
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID id, UINT* size, void* data) override {
        return real_->GetPrivateData(id, size, data);
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID id, UINT size, const void* data) override {
        return real_->SetPrivateData(id, size, data);
    }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID id, const IUnknown* data) override {
        return real_->SetPrivateDataInterface(id, data);
    }
    HRESULT STDMETHODCALLTYPE SetName(LPCWSTR name) override { return real_->SetName(name); }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID id, void** out) override { return real_->GetDevice(id, out); }

    // ID3D12CommandQueue.
    void STDMETHODCALLTYPE UpdateTileMappings(ID3D12Resource* resource, UINT regions,
                                              const D3D12_TILED_RESOURCE_COORDINATE* starts,
                                              const D3D12_TILE_REGION_SIZE* sizes, ID3D12Heap* heap, UINT ranges,
                                              const D3D12_TILE_RANGE_FLAGS* flags, const UINT* offsets,
                                              const UINT* counts, D3D12_TILE_MAPPING_FLAGS how) override {
        std::lock_guard held(lock_);
        send(TILES);
        real_->UpdateTileMappings(resource, regions, starts, sizes, heap, ranges, flags, offsets, counts, how);
    }
    void STDMETHODCALLTYPE CopyTileMappings(ID3D12Resource* dst, const D3D12_TILED_RESOURCE_COORDINATE* dst_start,
                                            ID3D12Resource* src, const D3D12_TILED_RESOURCE_COORDINATE* src_start,
                                            const D3D12_TILE_REGION_SIZE* size, D3D12_TILE_MAPPING_FLAGS how) override {
        std::lock_guard held(lock_);
        send();
        real_->CopyTileMappings(dst, dst_start, src, src_start, size, how);
    }
    void STDMETHODCALLTYPE ExecuteCommandLists(UINT count, ID3D12CommandList* const* lists) override {
        if (count == 0) return;
        std::lock_guard held(lock_);
        if (sends_ != 0) lists_.push_back(between_[sends_ - 1].get());
        lists_.insert(lists_.end(), lists, lists + count);
        sends_++;
        if (!busy()) {
            send(FREE);
            return;
        }
        if (sends_ >= HELD_MOST) {
            send(FULL);
            return;
        }
        if (sends_ == 1) {
            holds_++;
            began_ = std::chrono::steady_clock::now();
            held_.notify_one();
        }
    }
    void STDMETHODCALLTYPE SetMarker(UINT kind, const void* data, UINT size) override {
        std::lock_guard held(lock_);
        send();
        real_->SetMarker(kind, data, size);
    }
    void STDMETHODCALLTYPE BeginEvent(UINT kind, const void* data, UINT size) override {
        std::lock_guard held(lock_);
        send();
        real_->BeginEvent(kind, data, size);
    }
    void STDMETHODCALLTYPE EndEvent() override {
        std::lock_guard held(lock_);
        send();
        real_->EndEvent();
    }
    HRESULT STDMETHODCALLTYPE Signal(ID3D12Fence* fence, UINT64 value) override {
        std::lock_guard held(lock_);
        if (sends_ == 0) {
            const HRESULT hr = real_->Signal(fence, value);
            if (SUCCEEDED(hr)) signalled(fence, value);
            return hr;
        }
        // (Of two signals of one fence behind one call the later one says
        // both.)
        // (Two drums beat in turn: look at all drums, not last only.)
        const auto same = std::find_if(signals_.rbegin(), signals_.rend(), [&](const auto& s) { return s.first.get() == fence; });
        if (same != signals_.rend() && same->second <= value) {
            same->second = value;
        } else {
            signals_.emplace_back(Com<ID3D12Fence>::share(fence), value);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Wait(ID3D12Fence* fence, UINT64 value) override {
        std::lock_guard held(lock_);
        send(WAIT);
        return real_->Wait(fence, value);
    }
    HRESULT STDMETHODCALLTYPE GetTimestampFrequency(UINT64* frequency) override {
        return real_->GetTimestampFrequency(frequency);
    }
    HRESULT STDMETHODCALLTYPE GetClockCalibration(UINT64* gpu, UINT64* cpu) override {
        return real_->GetClockCalibration(gpu, cpu);
    }
#if defined(_MSC_VER) || !defined(_WIN32)
    D3D12_COMMAND_QUEUE_DESC STDMETHODCALLTYPE GetDesc() override { return real_->GetDesc(); }
#else
    D3D12_COMMAND_QUEUE_DESC* STDMETHODCALLTYPE GetDesc(D3D12_COMMAND_QUEUE_DESC* out) override {
        return real_->GetDesc(out);
    }
#endif

private:
    // ---- under lock_

    // Whether the card still has the last two calls whole to run: the signal
    // behind the one before them is not reached.
    bool busy() const {
        const auto& [fence, value] = calls_[at_ % calls_.size()];
        return fence && fence->GetCompletedValue() < value;
    }

    // A signal behind the last call reached the queue.
    void signalled(ID3D12Fence* fence, uint64_t value) {
        if (!unsignalled_) return;
        unsignalled_ = false;
        calls_[at_ % calls_.size()] = {Com<ID3D12Fence>::share(fence), value};
        at_++;
    }

    // Why what is held goes.
    enum Why { FREE, FULL, LONG, HUNGRY, WAIT, TILES, OTHER, WHYS };

    void send(Why why = OTHER) {
        if (sends_ == 0) return;
        whys_[why]++;
        real_->ExecuteCommandLists(UINT(lists_.size()), lists_.data());
        calls_made_++;
        sends_made_ += sends_;
        unsignalled_ = true;
        for (const auto& [fence, value] : signals_) {
            // (A signal fails only with the device removed, which the next
            // call to it says.)
            if (SUCCEEDED(real_->Signal(fence.get(), value))) signalled(fence.get(), value);
        }
        lists_.clear();
        signals_.clear();
        sends_ = 0;
        if (calls_made_ >= 20'000) {
            logf(Level::Debug, TARGET,
                 "submissions: {} sends of the last ones went in {} calls: {} with the card short of work, {} full, {} "
                 "held long enough, {} as the card came to its last one, {} at a wait, {} at tile mappings, {} at a present "
                 "or another use",
                 sends_made_, calls_made_, whys_[FREE], whys_[FULL], whys_[LONG], whys_[HUNGRY], whys_[WAIT],
                 whys_[TILES], whys_[OTHER]);
            calls_made_ = sends_made_ = 0;
            whys_ = {};
        }
    }

    // ---- the thread that ends a hold

    // (Two things end the wait: sun has moved enough, or beast has only one leg of meat left before it. Then throw
    // what is in hand. Beast must not chew air.)
    void watch() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        const HANDLE sun =
            CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        const HANDLE leg = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        uint64_t seen = 0;
        for (;;) {
            std::pair<Com<ID3D12Fence>, uint64_t> next;
            std::chrono::steady_clock::time_point began;
            {
                std::unique_lock held(lock_);
                held_.wait(held, [&] { return sends_ != 0 && holds_ != seen; });
                seen = holds_;
                began = began_;
                next = calls_[(at_ + 1) % calls_.size()];
            }
            const Why why = rest(sun, leg, next.first.get(), next.second, began);
            next = {};
            std::lock_guard held(lock_);
            if (holds_ == seen) send(why);
        }
    }

    Why rest(HANDLE sun, HANDLE leg, ID3D12Fence* fence, uint64_t value, std::chrono::steady_clock::time_point began) {
        const auto left = [&] {
            const int64_t gone =
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - began).count();
            return gone < int64_t(HELD_NS) ? int64_t(HELD_NS) - gone : 0;
        };
        if (!sun || !leg || !fence || FAILED(fence->SetEventOnCompletion(value, leg))) {
            if (const int64_t ns = left(); ns > 0) precise_sleep(uint64_t(ns));
            return LONG;
        }
        LARGE_INTEGER due;
        due.QuadPart = -std::max<int64_t>((left() + 99) / 100, 1);
        if (!SetWaitableTimer(sun, &due, 0, nullptr, nullptr, FALSE)) return LONG;
        const HANDLE both[2] = {leg, sun};
        // (Old beat of an older hold may still sit in the drum: ask the beast itself.)
        while (WaitForMultipleObjects(2, both, FALSE, INFINITE) == WAIT_OBJECT_0)
            if (fence->GetCompletedValue() >= value) return HUNGRY;
        return LONG;
    }

    const Com<ID3D12CommandQueue> real_;
    std::atomic<ULONG> refs_{1};
    Com<ID3D12CommandAllocator> allocator_;
    std::array<Com<ID3D12GraphicsCommandList>, HELD_MOST - 1> between_;

    std::mutex lock_;
    std::condition_variable held_;
    // What is held: the lists of `sends_` sends, the signals behind them.
    std::vector<ID3D12CommandList*> lists_;
    std::vector<std::pair<Com<ID3D12Fence>, uint64_t>> signals_;
    size_t sends_ = 0;
    // Holds begun.
    uint64_t holds_ = 0;
    std::chrono::steady_clock::time_point began_{};
    // The signals behind the last three calls, the oldest at `at_`, and
    // whether the last call has none yet.
    std::array<std::pair<Com<ID3D12Fence>, uint64_t>, 3> calls_;
    size_t at_ = 0;
    bool unsignalled_ = false;
    uint64_t calls_made_ = 0, sends_made_ = 0;
    std::array<uint64_t, WHYS> whys_{};
};

// The one made (the host's graphics queue).
std::atomic<Queue*> GATHERED{nullptr};

}  // namespace

Com<ID3D12CommandQueue> gather_queue(ID3D12Device* device, Com<ID3D12CommandQueue> queue) {
    if (!queue) return queue;
    // Kept for the program's life, as the host is.
    auto* made = new Queue(queue);
    if (!made->start(device)) {
        log(Level::Warn, TARGET, "submissions: not gathered: the lists between them or their thread were not made");
        return queue;
    }
    GATHERED.store(made, std::memory_order_release);
    return Com<ID3D12CommandQueue>(made);
}

ID3D12CommandQueue* gather_real(ID3D12CommandQueue* queue) {
    Queue* made = GATHERED.load(std::memory_order_acquire);
    return made && queue == made ? made->real() : queue;
}

void gather_flush() {
    if (Queue* made = GATHERED.load(std::memory_order_acquire)) made->flush();
}

bool gather_short() {
    Queue* made = GATHERED.load(std::memory_order_acquire);
    return !made || made->is_short();
}

}  // namespace vicious::gpu::host
