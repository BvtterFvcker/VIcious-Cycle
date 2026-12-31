// (Fire and those who wait at it: firstset.h.)
#include "gpu/pipeline/firstset.h"

#include <algorithm>

#include "core/spins.h"
#include "core/steps.h"

#pragma comment(lib, "synchronization.lib")

namespace vicious::gpu::pipeline {
namespace {

struct alignas(64) Seat {
    SRWLOCK lock = SRWLOCK_INIT;
};
Seat g_marks[256];
Seat g_fire;
std::atomic<uint32_t> g_waiting{0};
std::atomic<uint64_t> g_stood{0}, g_stood_n{0};

// (Free seat is taken at once and nobody counts; only who finds it warm looks at sun twice.)
void sit(SRWLOCK& lock) {
    if (TryAcquireSRWLockExclusive(&lock)) return;
    const uint64_t came = __rdtsc();
    AcquireSRWLockExclusive(&lock);
    g_stood.fetch_add(__rdtsc() - came, std::memory_order_relaxed);
    g_stood_n.fetch_add(1, std::memory_order_relaxed);
}

}  // namespace

void rest_measured() {
    if (!core::step_on("B3")) return;
    LARGE_INTEGER per{}, from{}, now{};
    QueryPerformanceFrequency(&per);
    // (Three looks, middle one counts: hunter may be pushed from fire in middle of one. Sun no processor has: guess stays.)
    std::array<uint64_t, 3> looks{};
    for (uint64_t& look : looks) {
        QueryPerformanceCounter(&from);
        const uint64_t came = __rdtsc();
        do {
            _mm_pause();
            QueryPerformanceCounter(&now);
        } while (now.QuadPart - from.QuadPart < per.QuadPart / 2'000);
        look = (__rdtsc() - came) * uint64_t(per.QuadPart / 1'000) / uint64_t(now.QuadPart - from.QuadPart);
    }
    std::ranges::sort(looks);
    if (looks[1] >= 500'000 && looks[1] <= 8'000'000) resting.store(looks[1], std::memory_order_relaxed);
}

Stood stood_take() { return {g_stood.exchange(0, std::memory_order_relaxed), g_stood_n.exchange(0, std::memory_order_relaxed)}; }

void Bound::give() {
    last.store((__rdtsc() | 2) & ~uint64_t(1), std::memory_order_release);
    if (g_waiting.load(std::memory_order_relaxed) != 0) WakeByAddressAll(&last);
}

// (Look a few times, then lie down. Up again after one millisecond whoever shouts or not.)
__declspec(noinline) uint64_t Bound::wait() {
    static const uint32_t looks = core::spins(256);
    const uint64_t came = __rdtsc();
    g_stood_n.fetch_add(1, std::memory_order_relaxed);
    for (uint32_t turn = 0;; ++turn) {
        uint64_t was = last.load(std::memory_order_relaxed);
        if ((was & 1) == 0) {
            if (last.compare_exchange_strong(was, was | 1, std::memory_order_acquire, std::memory_order_relaxed)) {
                g_stood.fetch_add(__rdtsc() - came, std::memory_order_relaxed);
                return was;
            }
            continue;
        }
        if (turn < looks) {
            _mm_pause();
            continue;
        }
        g_waiting.fetch_add(1, std::memory_order_relaxed);
        WaitOnAddress(&last, &was, sizeof was, 1);
        g_waiting.fetch_sub(1, std::memory_order_relaxed);
    }
}

// (Marks go up in order, fire comes last: nobody waits for a mark with fire in hand.)
AtFire::AtFire(const Bound& spear, bool rested) : spear_(spear), rested_(rested) {
    for (uint8_t k = 0; k < spear.marks; k++) sit(g_marks[spear.stones[k]].lock);
    if (rested_) sit(g_fire.lock);
}

AtFire::~AtFire() {
    if (rested_) ReleaseSRWLockExclusive(&g_fire.lock);
    for (uint8_t k = spear_.marks; k-- > 0;) ReleaseSRWLockExclusive(&g_marks[spear_.stones[k]].lock);
}

void set_ours(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pso) {
    static const bool always = core::step_on("B3");
    if (!always && !tips.load(std::memory_order_relaxed)) return list->SetPipelineState(pso);
    sit(g_fire.lock);
    list->SetPipelineState(pso);
    ReleaseSRWLockExclusive(&g_fire.lock);
}

}  // namespace vicious::gpu::pipeline
