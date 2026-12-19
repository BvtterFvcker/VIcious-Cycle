// The host's command allocators, pooled by kind (direct, copy, compute). A
// list opened takes a lease of an allocator not recording now; a thread
// keeps the allocators it took this frame and records into them again, so
// lists of one frame share few allocators. An allocator goes back reset to
// its kind's free pool once no lease holds it and its thread let it go (a
// new frame, or the thread's end).

#include <memory>

#include "gpu/memory/shared.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::allocators";
constexpr size_t DIRECT = 0, COPY = 1, COMPUTE = 2;
const D3D12_COMMAND_LIST_TYPE KINDS[3] = {D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_TYPE_COPY,
                                          D3D12_COMMAND_LIST_TYPE_COMPUTE};

constexpr size_t USED = 0, RESET = 1, LISTS = 2, SKIPPED = 3, ALIVE = 4;
std::atomic<uint64_t> g_counts[5];
std::atomic<uint64_t> g_made{0};
#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> g_untouched{0};
#endif
// Hydrogen phase 8.4b: host lists not sent as they did no work.
std::atomic<uint64_t> g_dropped{0};
// The same count for the fps line, taken by its own reader.
std::atomic<uint64_t> g_dropped_shown{0};

struct Pooled {
    ID3D12CommandAllocator* allocator;
    size_t kind;
    std::mutex lock;
    uint32_t leases = 0;
    bool recording = false;
    bool taken = false;
    uint64_t frame = 0;
    Pooled(ID3D12CommandAllocator* a, size_t kind) : allocator(a), kind(kind) {}
    ~Pooled() {
        release(allocator);
        g_counts[ALIVE].fetch_sub(1, std::memory_order_relaxed);
    }
};
using Shared = std::shared_ptr<Pooled>;

std::mutex g_free_lock;
std::vector<Shared> g_free[3];

void free_one(Shared pooled) {
    HRESULT hr = pooled->allocator->Reset();
    if (FAILED(hr)) fail(std::format("a command allocator did not reset ({:#x})", uint32_t(hr)));
    g_counts[RESET].fetch_add(1, std::memory_order_relaxed);
    size_t kind = pooled->kind;
    std::lock_guard hold(g_free_lock);
    g_free[kind].push_back(std::move(pooled));
}

struct Lease {
    Shared pooled;
    std::atomic<bool> recording{true};
};

// The allocators this thread took this frame.
struct Taken {
    uint64_t frame = 0;
    std::vector<Shared> by_kind[3];
    void let_go() {
        for (auto& v : by_kind) {
            for (auto& pooled : v) {
                std::unique_lock hold(pooled->lock);
                pooled->taken = false;
                if (pooled->leases == 0) {
                    hold.unlock();
                    free_one(pooled);
                }
            }
            v.clear();
        }
    }
    ~Taken();
};

thread_local bool t_taken_gone = false;
Taken::~Taken() {
    let_go();
    t_taken_gone = true;
}
thread_local Taken t_taken;

bool claim(Pooled& pooled, uint64_t frame) {
    std::lock_guard hold(pooled.lock);
    if (pooled.recording) return false;
    pooled.recording = true;
    pooled.leases += 1;
    if (pooled.frame != frame) {
        pooled.frame = frame;
        g_counts[USED].fetch_add(1, std::memory_order_relaxed);
    }
    return true;
}

Shared take(size_t kind, bool taken) {
    Shared pooled;
    {
        std::lock_guard hold(g_free_lock);
        if (!g_free[kind].empty()) {
            pooled = std::move(g_free[kind].back());
            g_free[kind].pop_back();
        }
    }
    if (!pooled) {
        ID3D12Device* device = host_device();
        if (!device) return nullptr;
        static constexpr std::string_view WHAT[3] = {"command allocator", "copy command allocator",
                                                     "compute command allocator"};
        static constexpr std::string_view FILE = __FILE__;
        vicious_gpu_made_at(WHAT[kind].data(), WHAT[kind].size(), FILE.data(), FILE.size(), __LINE__, 0);
        ID3D12CommandAllocator* allocator = nullptr;
        if (FAILED(device->CreateCommandAllocator(KINDS[kind], IID_PPV_ARGS(&allocator))) || !allocator) return nullptr;
        g_counts[ALIVE].fetch_add(1, std::memory_order_relaxed);
        g_made.fetch_add(1, std::memory_order_relaxed);
        pooled = std::make_shared<Pooled>(allocator, kind);
    }
    std::lock_guard hold(pooled->lock);
    pooled->taken = taken;
    return pooled;
}

// A lease of an allocator of `kind`, claimed for recording; null if none.
Lease* lease_of(size_t kind) {
    uint64_t frame = presented();
    Shared pooled;
    if (!t_taken_gone) {
        Taken& taken = t_taken;
        if (taken.frame != frame) {
            taken.let_go();
            taken.frame = frame;
        }
        for (auto& p : taken.by_kind[kind])
            if (claim(*p, frame)) {
                pooled = p;
                break;
            }
        if (!pooled) {
            pooled = take(kind, true);
            if (!pooled) return nullptr;
            claim(*pooled, frame);
            taken.by_kind[kind].push_back(pooled);
        }
    } else {
        pooled = take(kind, false);
        if (!pooled) return nullptr;
        claim(*pooled, frame);
    }
    auto* lease = new Lease{std::move(pooled)};
    g_counts[LISTS].fetch_add(1, std::memory_order_relaxed);
    return lease;
}

void lease_drop(Lease* lease) {
    Shared pooled = std::move(lease->pooled);
    bool recording = lease->recording.load(std::memory_order_relaxed);
    delete lease;
    std::unique_lock hold(pooled->lock);
    if (recording) pooled->recording = false;
    pooled->leases -= 1;
    if (pooled->leases == 0 && !pooled->taken) {
        hold.unlock();
        free_one(std::move(pooled));
    }
}

}  // namespace

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

// Opens `list` (closed) on a lease of an allocator of `kind`.
int32_t vicious_gpu_allocators_open(size_t kind, void* list, void** lease) {
    Lease* l = lease_of(kind);
    if (!l) return E_OUTOFMEMORY;
    HRESULT hr = static_cast<ID3D12GraphicsCommandList*>(list)->Reset(l->pooled->allocator, nullptr);
    if (FAILED(hr)) {
        lease_drop(l);
        return hr;
    }
    *lease = l;
    return S_OK;
}

// A new list of `kind`, open, on a lease.
int32_t vicious_gpu_allocators_create(size_t kind, void* device, void** lease, void** list) {
    Lease* l = lease_of(kind);
    if (!l) return E_OUTOFMEMORY;
    ID3D12GraphicsCommandList* made = nullptr;
    HRESULT hr = static_cast<ID3D12Device*>(device)->CreateCommandList(0, KINDS[kind], l->pooled->allocator, nullptr,
                                                                         IID_PPV_ARGS(&made));
    if (FAILED(hr) || !made) {
        lease_drop(l);
        return FAILED(hr) ? hr : E_FAIL;
    }
    *lease = l;
    *list = made;
    return S_OK;
}

// A new list of `kind`, closed, on no allocator.
int32_t vicious_gpu_allocators_closed_list(size_t kind, void* device, void** list) {
    ID3D12Device4* device4 = nullptr;
    HRESULT asked = static_cast<ID3D12Device*>(device)->QueryInterface(IID_PPV_ARGS(&device4));
    if (FAILED(asked) || !device4) return FAILED(asked) ? asked : E_NOINTERFACE;
    ID3D12GraphicsCommandList* made = nullptr;
    HRESULT hr = device4->CreateCommandList1(0, KINDS[kind], D3D12_COMMAND_LIST_FLAG_NONE, IID_PPV_ARGS(&made));
    device4->Release();
    if (FAILED(hr) || !made) return FAILED(hr) ? hr : E_FAIL;
    *list = made;
    return S_OK;
}

// The lease's list was closed: its allocator may record another.
void vicious_gpu_allocators_lease_closed(void* lease) {
    auto* l = static_cast<Lease*>(lease);
    if (l->recording.exchange(false, std::memory_order_relaxed)) {
        std::lock_guard hold(l->pooled->lock);
        l->pooled->recording = false;
    }
}

void vicious_gpu_allocators_lease_drop(void* lease) { lease_drop(static_cast<Lease*>(lease)); }

void vicious_gpu_allocators_ram_figures(uint64_t out[3]) {
    size_t free = 0;
    {
        std::lock_guard hold(g_free_lock);
        for (auto& v : g_free) free += v.size();
    }
    out[0] = g_counts[ALIVE].load(std::memory_order_relaxed);
    out[1] = free;
    out[2] = g_made.load(std::memory_order_relaxed);
}

// Lets go of free allocators past `keep` of each kind: how many.
uint64_t vicious_gpu_allocators_ram_trim_free(size_t keep) {
    std::vector<Shared> gone;
    {
        std::lock_guard hold(g_free_lock);
        for (auto& v : g_free) {
            size_t cut = v.size() > keep ? v.size() - keep : 0;
            gone.insert(gone.end(), std::make_move_iterator(v.begin()), std::make_move_iterator(v.begin() + cut));
            v.erase(v.begin(), v.begin() + cut);
        }
    }
    return gone.size();
}

void vicious_gpu_allocators_skipped(void) { g_counts[SKIPPED].fetch_add(1, std::memory_order_relaxed); }

void vicious_gpu_allocators_dropped(void) {
    g_dropped.fetch_add(1, std::memory_order_relaxed);
    g_dropped_shown.fetch_add(1, std::memory_order_relaxed);
}

uint64_t vicious_gpu_allocators_dropped_take(void) { return g_dropped_shown.exchange(0, std::memory_order_relaxed); }

void vicious_gpu_allocators_sent_untouched(void) {
#ifdef VICIOUS_DIAGNOSTICS
    g_untouched.fetch_add(1, std::memory_order_relaxed);
#endif
}

void vicious_gpu_allocators_log(double frames) {
    uint64_t c[4];
    for (size_t i = 0; i < 4; i++) c[i] = g_counts[i].exchange(0, std::memory_order_relaxed);
    size_t free = 0;
    {
        std::lock_guard hold(g_free_lock);
        for (auto& v : g_free) free += v.size();
    }
#ifdef VICIOUS_DIAGNOSTICS
    std::string untouched = std::format(
        "; host lists sent that hold no work (no draw, dispatch, copy, clear, texture state or bottom-of-pipe write) "
        "{:.1}",
        double(g_untouched.exchange(0, std::memory_order_relaxed)) / frames);
#else
    std::string untouched;
#endif
    logf(Level::Debug, TARGET,
         "command allocators a frame: {:.1} recorded into, {:.1} lists opened on them ({:.1} an allocator), {:.1} "
         "reset; {} alive, {} of them reset and free; host lists not sent as they held nothing {:.1}, as they did no "
         "work {:.1}{}",
         double(c[USED]) / frames, double(c[LISTS]) / frames, double(c[LISTS]) / double(std::max<uint64_t>(c[USED], 1)),
         double(c[RESET]) / frames, g_counts[ALIVE].load(std::memory_order_relaxed), free, double(c[SKIPPED]) / frames,
         double(g_dropped.exchange(0, std::memory_order_relaxed)) / frames, untouched);
}

}  // extern "C"
