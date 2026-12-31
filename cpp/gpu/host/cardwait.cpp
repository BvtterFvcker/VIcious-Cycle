// The waits for the card, in slices of a second: after each the device is
// asked whether it is still there, so a lost card ends the run with its reason
// and never leaves it standing. A card that is there but has not finished
// after BOUND leaves every thread's stack; past bound() it ends the run too.
#include <windows.h>

#include <d3d12.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <string>

#include "bridge/gpudraw.h"
#include "bridge/gpumem.h"
#include "bridge/gpurt.h"
#include "bridge/gpustall.h"
#include "bridge/gputitlelist.h"
#include "gpu/cardfence.h"
#include "gpu/host/sidecar.h"

namespace vicious::gpu::host::cardwait {

namespace {

using Clock = std::chrono::steady_clock;

constexpr auto RELAXED = std::memory_order_relaxed;
constexpr auto SLOW = std::chrono::seconds(5);
constexpr auto BOUND = std::chrono::seconds(30);

// (Big cave spirit take sleeping card back after own moons. Leave before = no name of beast. So sit moons plus five.)
std::chrono::seconds bound() {
    static const std::chrono::seconds most = [] {
        const auto value = [](const wchar_t* name, DWORD otherwise) {
            DWORD v = 0, n = sizeof v;
            return RegGetValueW(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Control\GraphicsDrivers)", name,
                                RRF_RT_REG_DWORD, nullptr, &v, &n) == ERROR_SUCCESS
                       ? v
                       : otherwise;
        };
        if (value(L"TdrLevel", 3) == 0) return std::chrono::seconds(BOUND);
        const DWORD delay = std::min<DWORD>(value(L"TdrDelay", 2), 120);
        return std::max(std::chrono::seconds(BOUND), std::chrono::seconds(delay + 5));
    }();
    return most;
}

// The waits of the run, those over 100 ms and over a second, and the longest.
std::atomic<uint64_t> WAITS{0}, LONG{0}, VERY_LONG{0}, LONGEST_US{0};

uint64_t micros(Clock::duration d) { return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(d).count()); }

void count(std::string_view what, uint64_t us) {
    if (WAITS.fetch_add(1, RELAXED) == 0)
        vicious_gpu_stall_on_exit(
            [](void*) {
                logf(Level::Info, TARGET, "card waits: {} in the run, {} over 100 ms, {} over 1 s, the longest {:.1f} ms",
                     WAITS.load(RELAXED), LONG.load(RELAXED), VERY_LONG.load(RELAXED), double(LONGEST_US.load(RELAXED)) / 1e3);
#ifndef VICIOUS_DIAGNOSTICS
                // (Measuring moult tells and washes these each few suns itself.)
                uint64_t rays = 0, hollow = 0;
                vicious_gpu_rt_kept(&rays, &hollow);
                logf(Level::Info, TARGET,
                     "kept whole: {} draws and {} dispatches; left out: {} of them, {} indirect ones, {} with rays; rays before any structure was built: {}",
                     vicious_gpu_draw_drawn(), vicious_gpu_draw_dispatched(), vicious_gpu_draw_dropped_now(), vicious_gpu_list_take_indirect(), rays, hollow);
#endif
            },
            nullptr);
    uint64_t most = LONGEST_US.load(RELAXED);
    while (most < us && !LONGEST_US.compare_exchange_weak(most, us, RELAXED)) {
    }
    if (us > 100'000) LONG.fetch_add(1, RELAXED);
    if (us > 1'000'000) {
        VERY_LONG.fetch_add(1, RELAXED);
        logf(Level::Warn, TARGET, "card wait: over 1 s what={} ms={}", debug_str(what), us / 1000);
    }
}

bool removed() {
    auto* device = vicious_gpu_host_present() != 0 ? static_cast<ID3D12Device*>(vicious_gpu_host_device()) : nullptr;
    return device && FAILED(device->GetDeviceRemovedReason());
}

}  // namespace

bool wait(ID3D12Fence* fence, uint64_t value, HANDLE event, std::string_view what, const std::function<void()>& slow) {
    const auto started = Clock::now();
    bool said = false, stacks = false;
    if (const HRESULT hr = fence->SetEventOnCompletion(value, event); FAILED(hr) && !removed())
        fail(std::format("card wait: {} could not wait for the card ({})", what, error_text(hr)));
    for (;;) {
        // (A set event alone is no answer: a lost card sets them all.)
        const DWORD ended = WaitForSingleObject(event, 1000);
        const uint64_t reached = fence->GetCompletedValue();
        if (reached == CARD_LOST) return false;
        if (reached >= value) break;
        // A lost card whose fences stay where they were (vkd3d-proton with its
        // fault report on).
        if (removed()) fail(std::format("host GPU device removed while {} waited for the card", what));
        if (ended == WAIT_FAILED) fail(std::format("card wait: {} has no event to wait on", what));
        const auto stood = Clock::now() - started;
        if (stood >= SLOW && !said) {
            said = true;
            logf(Level::Warn, TARGET, "card wait: not ended after {} s what={}", micros(stood) / 1'000'000, debug_str(what));
            if (slow) slow();
        }
        if (stood >= BOUND) {
            const std::string why = std::format("card wait: {} not ended after {} s", what, micros(stood) / 1'000'000);
            if (!stacks) vicious_gpu_stall_stacks_now(reinterpret_cast<const uint8_t*>(why.data()), why.size());
            stacks = true;
            if (stood < bound()) continue;
            fail(std::format("{}; host submissions started {}, finished {}", why, vicious_gpu_started(),
                             vicious_gpu_finished()));
        }
    }
    count(what, micros(Clock::now() - started));
    return true;
}

}  // namespace vicious::gpu::host::cardwait
