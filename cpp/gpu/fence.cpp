// Fences: a 64-bit value and the events waiting for it. Signals (the
// title's, and our queues') move one.
#include "gpu/common.h"

#include "bridge/gpumirror.h"
#include "bridge/gpuqueue.h"
#include "core/calltimes.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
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
    // The queues' waits that look at it later (vicious_gpu_fence_watch).
    std::vector<std::pair<uint64_t, std::atomic<bool>*>> watches;
    // Told at every move: the waits without an event.
    std::condition_variable moved;
    // The highest value a queue signal of the title's behind the flights in
    // the air will set (vicious_gpu_fence_asked), lowered when the fence is
    // set back below it.
    std::atomic<uint64_t> asked{0};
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

// A blocking wait (no event) for a
// value that a queue signal behind the flights in the air will set waits for
// that signal, which the relay sets once the flights before it have landed;
// before, every flight in the air was settled, the ones sent after it too
// (an fps drop where the title waits so: a scope, binoculars). A wait that
// does not end within WAIT_SIGNAL_MS settles as before.
constexpr uint64_t WAIT_SIGNAL_MS = 250;
std::atomic<uint64_t> SIGNAL_WAITS[2] = {};  // ended by the signal, settled after all

// Whether the fence reached `value` within WAIT_SIGNAL_MS.
bool wait_for_signal(Fence& f, uint64_t value) {
    static const bool address = vicious_gpu_fence_address_waits();
    const uint64_t until = GetTickCount64() + WAIT_SIGNAL_MS;
    for (;;) {
        const uint64_t seen = f.value.load(std::memory_order_acquire);
        if (seen >= value) return true;
        const uint64_t now = GetTickCount64();
        if (now >= until) return false;
        if (!address || vicious_gpu_fence_wait_address(&f.value, seen, uint32_t(std::min<uint64_t>(until - now, 4))) < 0)
            Sleep(0);
    }
}

// The wait without an event: until the fence stands at `value`.
void block_until(Fence& f, uint64_t value) {
    const auto reached = [&] { return f.value.load(std::memory_order_acquire) >= value; };
    // With submissions sent to the card and not waited for (the host's late
    // sends) the signal may be behind them.
    if (vicious_gpu_host_late() && f.asked.load(std::memory_order_acquire) >= value) {
        const bool met = wait_for_signal(f, value);
        const uint64_t n = SIGNAL_WAITS[met ? 0 : 1].fetch_add(1, std::memory_order_relaxed) + 1;
        if (n == 1 || n == 100 || n == 10000)
            logf(Level::Info, TARGET, "fence: blocking waits {} by the signal in the air so far: {}",
                 met ? "ended" : "not ended (settled after 250 ms)", n);
        if (met) return;
    }
    const auto started = std::chrono::steady_clock::now();
    bool said = false;
    for (;;) {
        // What is in the air is settled, which sets the signals behind it (and
        // ends the run where the card is lost); what the queues hold and may
        // run now runs.
        if (vicious_gpu_host_late()) vicious_gpu_host_settle_for_fence();
        vicious_gpu_queue_release_held(2);
        {
            std::unique_lock held(f.lock);
            if (f.moved.wait_for(held, std::chrono::milliseconds(WAIT_SIGNAL_MS), reached)) return;
        }
        if (!said && std::chrono::steady_clock::now() - started > std::chrono::seconds(2)) {
            said = true;
            logf(Level::Warn, TARGET, "fence: a blocking wait has stood for 2 s value={} now={} asked={}", value,
                 f.value.load(std::memory_order_acquire), f.asked.load(std::memory_order_acquire));
        }
    }
}

HRESULT set_event_on_completion(const void* self, uint64_t value, void* event) {
    VICIOUS_GPU_ZONE("fence: SetEventOnCompletion");
    Fence& f = fence(self);
    if (event) vicious::core::calltimes::signalled(reinterpret_cast<uintptr_t>(event),
                                                   vicious::core::calltimes::Signal::FenceAsked);
    std::unique_lock waiters(f.lock);
    if (f.value.load(std::memory_order_acquire) >= value) {
        waiters.unlock();
        if (event) set_event(reinterpret_cast<size_t>(event));
        return S_OK;
    }
    if (!event) {
        waiters.unlock();
        block_until(f, value);
        return S_OK;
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
        t.set(9, vicious::core::calltimes::method<&set_event_on_completion, vicious::core::calltimes::Group::Fence>());  // 0x48
        t.set(10, vicious::core::calltimes::method<&vicious_gpu_fence_signal, vicious::core::calltimes::Group::Fence>());  // 0x50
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

// The title's fence wait waits on the value's address.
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
    if (wait(const_cast<void*>(value), &observed, 8, ms)) return 1;
    return GetLastError() == ERROR_TIMEOUT ? 0 : -1;
}

void vicious_gpu_fence_asked(const void* self, uint64_t value) {
    std::atomic<uint64_t>& asked = fence(self).asked;
    uint64_t was = asked.load(std::memory_order_relaxed);
    while (was < value && !asked.compare_exchange_weak(was, value, std::memory_order_acq_rel)) {
    }
}

// The title's events a fence's move sets, after the fence's lock is let go:
// who wakes at one asks the fence at once.
class Wakes {
public:
    Wakes() = default;
    Wakes(const Wakes&) = delete;
    Wakes& operator=(const Wakes&) = delete;
    ~Wakes() {
        for (size_t i = 0; i < std::min(n_, FIRST); i++) set(first_[i]);
        for (size_t event : more_) set(event);
    }
    void add(size_t event) {
        if (n_ < FIRST) first_[n_] = event;
        else more_.push_back(event);
        n_++;
    }

private:
    static void set(size_t event) {
        set_event(event);
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_copystat_fence_set(event);
#endif
    }
    static constexpr size_t FIRST = 8;
    size_t first_[FIRST];
    size_t n_ = 0;
    std::vector<size_t> more_;
};

// With the fence's lock held: it stands at `value`, and who waits for that is
// told, the title's own reads of the value first, its events with `wakes`.
static void moved_to(Fence& f, const void* self, uint64_t value, Wakes& wakes) {
    // Set back: a signal asked above it no longer covers a wait for it.
    if (value < f.value.load(std::memory_order_relaxed)) {
        uint64_t was = f.asked.load(std::memory_order_relaxed);
        while (was > value && !f.asked.compare_exchange_weak(was, value, std::memory_order_acq_rel)) {
        }
    }
    f.value.store(value, std::memory_order_release);
    if (g_address_waits.load(std::memory_order_acquire))
        if (const WakeAddress wake = wake_address()) wake(&f.value);
    vicious_gpu_framewaits_reached(reinterpret_cast<size_t>(self), value);
    std::erase_if(f.waiters, [&](const std::pair<uint64_t, size_t>& w) {
        if (w.first > value) return false;
        wakes.add(w.second);
        return true;
    });
    for (const auto& [least, met] : f.watches)
        if (least <= value) met->store(true, std::memory_order_release);
    f.moved.notify_all();
}

void vicious_gpu_fence_set(const void* self, uint64_t value) {
    Fence& f = fence(self);
    Wakes wakes;
    std::lock_guard held(f.lock);
    moved_to(f, self, value, wakes);
}

void vicious_gpu_fence_reached(const void* self, uint64_t value) {
    Fence& f = fence(self);
    Wakes wakes;
    std::lock_guard held(f.lock);
    const uint64_t now = f.value.load(std::memory_order_relaxed);
    if (value >= now) return moved_to(f, self, value, wakes);
    // Who waited for `value` was told when the fence passed it.
    vicious_gpu_framewaits_reached(reinterpret_cast<size_t>(self), value);
    static std::atomic<bool> said{false};
    if (!said.exchange(true, std::memory_order_relaxed))
        logf(Level::Info, TARGET, "fence: a queue's signal below what the fence has (said once) value={} now={}", value, now);
}

void vicious_gpu_fence_watch(const void* self, uint64_t value, void* met) {
    Fence& f = fence(self);
    auto* const flag = static_cast<std::atomic<bool>*>(met);
    std::lock_guard held(f.lock);
    if (f.value.load(std::memory_order_relaxed) >= value) flag->store(true, std::memory_order_release);
    f.watches.emplace_back(value, flag);
}

void vicious_gpu_fence_unwatch(const void* self, const void* met) {
    Fence& f = fence(self);
    std::lock_guard held(f.lock);
    std::erase_if(f.watches, [&](const auto& w) { return w.second == met; });
}

vicious_gpu_hresult vicious_gpu_fence_signal(const void* self, uint64_t value) {
    vicious_gpu_fence_set(self, value);
    // A queue may have waited for it: what it held runs now (released by
    // the fence, 2).
    vicious_gpu_queue_release_held(2);
    return S_OK;
}

}  // extern "C"
