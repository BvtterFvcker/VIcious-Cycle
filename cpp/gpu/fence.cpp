// Fences: a 64-bit value and the events waiting for it. Signals (the
// title's, and our queues') move one.
#include "gpu/common.h"

#include "bridge/gpumirror.h"
#include "bridge/gpuqueue.h"
#include "core/calltimes.h"

#include <mutex>
#include <utility>
#include <vector>

namespace {

using namespace vicious::gpu;
constexpr std::string_view TARGET = "vicious_gpu::fence";

constexpr Iid FENCE_IIDS[4] = {
    guid(0x0a753dcf, 0xc4d8, 0x4b91, {0xad, 0xf6, 0xbe, 0x5a, 0x60, 0xd9, 0x5a, 0x76}),
    PAGEABLE_IIDS[0], PAGEABLE_IIDS[1], PAGEABLE_IIDS[2]};

struct Fence {
    Object object;
    // Titles also read it straight from memory, at the fence's GPU address.
    std::atomic<uint64_t> value{0};
    uint32_t flags = 0;
    // Events to set once the value reaches theirs (handles as integers).
    std::mutex lock;
    std::vector<std::pair<uint64_t, size_t>> waiters;
};
static_assert(offsetof(Fence, value) == 16);

Fence& fence(const void* self) {
    return *static_cast<Fence*>(const_cast<void*>(self));
}

void set_event(size_t event) {
    vicious::core::calltimes::signalled(uintptr_t(event), vicious::core::calltimes::Signal::FenceSet);
    SetEvent(reinterpret_cast<HANDLE>(event));
}

HRESULT query(const void* self, const uint8_t* iid, const void** out) {
    return answer(FENCE, iid, is(iid, FENCE_IIDS) ? self : nullptr, out);
}
uint32_t release(const void* self) {
    return release_boxed<Fence>(self);
}

// The title's call: the value.
uint64_t completed(const void* self) {
    VICIOUS_GPU_ZONE_FINE("fence: completed value");
    return fence(self).value.load(std::memory_order_acquire);
}

HRESULT set_event_on_completion(const void* self, uint64_t value, void* event) {
    VICIOUS_GPU_ZONE("fence: SetEventOnCompletion");
    Fence& f = fence(self);
    if (event) vicious::core::calltimes::signalled(reinterpret_cast<uintptr_t>(event),
                                                   vicious::core::calltimes::Signal::FenceAsked);
    std::unique_lock waiters(f.lock);
    if (f.value.load(std::memory_order_acquire) >= value) {
        if (event) set_event(reinterpret_cast<size_t>(event));
        return S_OK;
    }
    if (!event) {
        // With submissions sent to the card and not waited for (the host's
        // late sends) the signal may be behind them: they are settled,
        // which sets it.
        if (vicious_gpu_host_late()) {
            waiters.unlock();
            vicious_gpu_host_settle_for_fence();
            if (f.value.load(std::memory_order_acquire) >= value) return S_OK;
        }
        // shortcut: a null event means "block until reached"; nothing can
        // reach it while no GPU work runs, so fail instead of hanging.
        logf(Level::Warn, TARGET, "fence: a blocking wait (no event) is not implemented; refused value={}", value);
        return E_NOTIMPL;
    }
    f.waiters.emplace_back(value, reinterpret_cast<size_t>(event));
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_copystat_fence_asked(reinterpret_cast<size_t>(event));
#endif
    return S_OK;
}

uint32_t creation_flags(const void* self) {
    return fence(self).flags;
}
// Where the value lives (GPU addresses are CPU addresses).
uint64_t gpu_address(const void* self) {
    return reinterpret_cast<uint64_t>(&fence(self).value);
}

// IUnknown 3, object 4, device child 1, fence 3, fence 1 (2, a console one
// among them).
const void* const* functions() {
    static const Table<24> table = [] {
        Table<24> t(FENCE, true);
        t.set(0, &query);
        t.set(2, &release);
        t.set(8, &completed);                // 0x40
        t.set(9, vicious::core::calltimes::timed<&set_event_on_completion, vicious::core::calltimes::Group::Fence>);  // 0x48
        t.set(10, vicious::core::calltimes::timed<&vicious_gpu_fence_signal, vicious::core::calltimes::Group::Fence>);  // 0x50
        t.set(11, &creation_flags);          // 0x58
        t.set(12, &gpu_address);             // 0x60
        return t;
    }();
    return table.slots;
}

}  // namespace

namespace vicious::gpu {

HRESULT fence_create(const void*, uint64_t initial, uint32_t flags, const uint8_t* iid, const void** out) {
    logf(Level::Debug, TARGET, "fence: made initial={} flags={}", initial, flags);
    auto* f = new Fence;
    f->object.functions = functions();
    f->value.store(initial, std::memory_order_relaxed);
    f->flags = flags;
    return hand_out(FENCE, f, iid, FENCE_IIDS, out);
}

}  // namespace vicious::gpu

extern "C" {

// The value, for the layer's own looks.
uint64_t vicious_gpu_fence_value(const void* self) {
    return fence(self).value.load(std::memory_order_acquire);
}

// VICIOUS_FENCE_WAIT: the title's fence wait waits on the value's address.
static std::atomic<bool> g_address_waits{false};
static HMODULE synch_module() {
    static const HMODULE m = [] {
        HMODULE h = GetModuleHandleW(L"api-ms-win-core-synch-l1-2-0.dll");
        return h ? h : LoadLibraryW(L"api-ms-win-core-synch-l1-2-0.dll");
    }();
    return m;
}
using WakeAddress = void(WINAPI*)(PVOID);
static WakeAddress wake_address() {
    static const WakeAddress wake =
        synch_module() ? reinterpret_cast<WakeAddress>(GetProcAddress(synch_module(), "WakeByAddressAll")) : nullptr;
    return wake;
}
using WaitAddress = BOOL(WINAPI*)(volatile VOID*, PVOID, SIZE_T, DWORD);
static WaitAddress wait_address() {
    static const WaitAddress wait =
        synch_module() ? reinterpret_cast<WaitAddress>(GetProcAddress(synch_module(), "WaitOnAddress")) : nullptr;
    return wait;
}

bool vicious_gpu_fence_address_waits(void) {
    if (!wake_address() || !wait_address()) return false;
    g_address_waits.store(true, std::memory_order_release);
    return true;
}

int32_t vicious_gpu_fence_wait_address(const void* value, uint64_t observed, uint32_t ms) {
    const WaitAddress wait = wait_address();
    if (!wait) return -1;
    return wait(const_cast<void*>(value), &observed, 8, ms) ? 1 : 0;
}

// Moves the fence to `value` and sets the events that waited for it.
void vicious_gpu_fence_set(const void* self, uint64_t value) {
    Fence& f = fence(self);
    std::lock_guard waiters(f.lock);
    f.value.store(value, std::memory_order_release);
    if (g_address_waits.load(std::memory_order_acquire))
        if (const WakeAddress wake = wake_address()) wake(&f.value);
    vicious_gpu_framewaits_reached(reinterpret_cast<size_t>(self), value);
    std::erase_if(f.waiters, [&](const std::pair<uint64_t, size_t>& w) {
        bool reached = w.first <= value;
        if (reached) {
            set_event(w.second);
#ifdef VICIOUS_DIAGNOSTICS
            vicious_gpu_copystat_fence_set(w.second);
#endif
        }
        return reached;
    });
}

vicious_gpu_hresult vicious_gpu_fence_signal(const void* self, uint64_t value) {
    vicious_gpu_fence_set(self, value);
    // A queue may have waited for it: what it held runs now (released by
    // the fence, 2).
    vicious_gpu_queue_release_held(0, 2);
    return S_OK;
}

}  // extern "C"
