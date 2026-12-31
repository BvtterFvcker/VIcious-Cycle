// The process's memory, as the driver cache's looks ask for it; their start and
// that of the layer's own programs, from the host's once-a-second call; whether
// the PC has little RAM free.

#include "gpu/memory/shared.h"

#include <psapi.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include "bridge/gpudraw.h"
#include "bridge/gpulist.h"
#include "bridge/gpumem.h"
#include "bridge/gpupipeline.h"
#include "core/pc.h"

namespace vicious::gpu::memory {

namespace {

// The layer's own programs that are not made while the device is set up: made
// here, or the first draw or dispatch that needs one compiles it on the thread
// that records.
void own_programs_start() {
    std::thread([] {
        SetThreadDescription(GetCurrentThread(), L"vicious own programs");
        const auto timed = [](void (*make)()) {
            const auto began = std::chrono::steady_clock::now();
            make();
            const auto took = std::chrono::steady_clock::now() - began;
            return std::chrono::duration_cast<std::chrono::milliseconds>(took).count();
        };
        const auto indirect = timed(vicious_gpu_indirect_programs);
        const auto mirror = timed(vicious_gpu_draw_mirror_programs);
        const auto shadows = timed(vicious_gpu_draw_shadow_programs);
        logf(Level::Info, "vicious_gpu::host",
             "the layer's own programs are made at the start ms={} indirect={} mirror={} moving shadows={}",
             indirect + mirror + shadows, indirect, mirror, shadows);
    }).detach();
}

}  // namespace

void ramacct_second() {
    static std::once_flag started;
    std::call_once(started, [] {
        vicious_gpu_drivercache_start();
        own_programs_start();
    });
}

}  // namespace vicious::gpu::memory

extern "C" {

// Private bytes, working set, its private part, page faults, its peak.
void vicious_gpu_ramacct_process(uint64_t out[5]) {
    PROCESS_MEMORY_COUNTERS_EX2 c{};
    c.cb = sizeof c;
    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), c.cb);
    out[0] = uint64_t(c.PrivateUsage);
    out[1] = uint64_t(c.WorkingSetSize);
    out[2] = uint64_t(c.PrivateWorkingSetSize);
    out[3] = uint64_t(c.PageFaultCount);
    out[4] = uint64_t(c.PeakWorkingSetSize);
}

void vicious_gpu_ramacct_promised(uint64_t out[2]) {
    PROCESS_MEMORY_COUNTERS c{};
    c.cb = sizeof c;
    K32GetProcessMemoryInfo(GetCurrentProcess(), &c, c.cb);
    out[0] = uint64_t(c.PagefileUsage);
    out[1] = uint64_t(c.PeakPagefileUsage);
}

// Whether the PC is short of memory: under 1 GiB of RAM free (what Windows can
// hand out at once, its file cache included), or under 2 GiB it can still
// promise (RAM and page file together), until there are twice both. Asked of it
// every 250 ms at most: what is kept in the PC's memory only to save time is
// let go then, and none is made.
int32_t vicious_gpu_ram_short(void) {
    constexpr uint64_t FREE = 1ull << 30, PROMISE = 2ull << 30, EVERY_MS = 250;
    static std::atomic<uint64_t> next{0};
    static std::atomic<int32_t> few{0};
    const uint64_t now = GetTickCount64();
    uint64_t at = next.load(std::memory_order_relaxed);
    if (now >= at && next.compare_exchange_strong(at, now + EVERY_MS, std::memory_order_relaxed)) {
        MEMORYSTATUSEX m{.dwLength = sizeof m};
        const uint64_t times = few.load(std::memory_order_relaxed) != 0 ? 2 : 1;
        if (vicious::core::memory_status(&m))
            few.store(m.ullAvailPhys < times * FREE || m.ullAvailPageFile < times * PROMISE ? 1 : 0,
                      std::memory_order_relaxed);
    }
    return few.load(std::memory_order_relaxed);
}

// If so other bank carries `bytes` more and 512 MB stay dry behind them. (For what lies there instead of on full fire
// spirit: laid on fire spirit past its brim it eats as much of what Holes can promise, and pushes other hides out.)
int32_t vicious_gpu_ram_left(uint64_t bytes) {
    constexpr uint64_t DRY = 512ull << 20;
    MEMORYSTATUSEX m{.dwLength = sizeof m};
    if (!vicious::core::memory_status(&m)) return 1;
    return m.ullAvailPhys >= bytes + DRY && m.ullAvailPageFile >= bytes + DRY ? 1 : 0;
}

}  // extern "C"
