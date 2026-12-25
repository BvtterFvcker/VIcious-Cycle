// Memory asked of Windows, and asked again where it has none just now
// (core/commit.h).
#include "core/commit.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <new>
#include <thread>

namespace vicious::core {

namespace {

constexpr uint32_t FIRST_PAUSE_MS = 20, LONGEST_PAUSE_MS = 500;

std::atomic<void (*)()> GIVERS[4] = {};

// The givers, one round at a time, on a thread of its own.
void give_back() {
    static std::atomic<bool> under_way{false};
    if (under_way.exchange(true, std::memory_order_acq_rel)) return;
    try {
        std::thread([] {
            for (const auto& giver : GIVERS) {
                try {
                    if (const auto f = giver.load(std::memory_order_acquire)) f();
                } catch (const std::bad_alloc&) {
                    // (none for what the giver does either: the next one)
                }
            }
            under_way.store(false, std::memory_order_release);
        }).detach();
    } catch (...) {
        // (no memory for the thread either: the pauses alone have to do)
        under_way.store(false, std::memory_order_release);
    }
}

}  // namespace

bool lacks_memory(uint32_t error) { return error == ERROR_COMMITMENT_LIMIT || error == ERROR_NOT_ENOUGH_MEMORY; }

void* commit(void* at, size_t len, uint32_t protect, uint32_t patience_ms, uint32_t* waited_ms) {
    uint32_t waited = 0, pause = FIRST_PAUSE_MS;
    for (;;) {
        void* const got = VirtualAlloc(at, len, MEM_COMMIT, protect);
        const DWORD error = got ? ERROR_SUCCESS : GetLastError();
        if (waited_ms) *waited_ms = waited;
        if (got || !lacks_memory(error) || waited >= patience_ms) {
            if (!got) SetLastError(error);
            return got;
        }
        give_back();
        const uint32_t now = std::min(pause, patience_ms - waited);
        Sleep(now);
        waited += now;
        pause = std::min(pause * 2, LONGEST_PAUSE_MS);
    }
}

void on_no_memory(void (*give)()) {
    for (auto& giver : GIVERS) {
        void (*none)() = nullptr;
        if (giver.compare_exchange_strong(none, give, std::memory_order_acq_rel) || none == give) return;
    }
}

}  // namespace vicious::core
