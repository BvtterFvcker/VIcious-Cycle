// A lock for things one thread uses nearly always (a command list while it is
// recorded): taking and giving it back is one compare and one store in place,
// a quarter of what std::mutex costs. As with std::mutex here, the thread that
// has it may take it again. A thread that finds it taken looks a few times and
// then sleeps until it is given back.
#pragma once

#include <windows.h>

#include <intrin.h>

#include <atomic>
#include <cstdint>

#include "core/spins.h"

#pragma comment(lib, "synchronization.lib")

namespace vicious::core {

class SmallLock {
public:
    SmallLock() = default;
    SmallLock(const SmallLock&) = delete;
    SmallLock& operator=(const SmallLock&) = delete;

    void lock() {
        const uint32_t me = self();
        uint32_t held = 0;
        if (owner_.compare_exchange_strong(held, me, std::memory_order_acquire, std::memory_order_relaxed)) return;
        if (held == me)
            ++again_;
        else
            wait(me);
    }

    bool try_lock() {
        const uint32_t me = self();
        uint32_t held = 0;
        if (owner_.compare_exchange_strong(held, me, std::memory_order_acquire, std::memory_order_relaxed)) return true;
        if (held != me) return false;
        ++again_;
        return true;
    }

    void unlock() {
        if (again_ != 0) {
            --again_;
            return;
        }
        owner_.store(0, std::memory_order_release);
        if (waiting_.load(std::memory_order_relaxed) != 0) WakeByAddressSingle(&owner_);
    }

private:
    // This thread's id, from its own block.
    static uint32_t self() { return __readgsdword(0x48); }

    // (The sleep ends after a millisecond in any case: a waiter counted just
    // after the holder looked for one is not lost.)
    __declspec(noinline) void wait(uint32_t me) {
        static const uint32_t looks = spins(64);
        for (uint32_t turn = 0;; ++turn) {
            uint32_t held = owner_.load(std::memory_order_relaxed);
            if (held == 0) {
                if (owner_.compare_exchange_strong(held, me, std::memory_order_acquire, std::memory_order_relaxed))
                    return;
                continue;
            }
            if (turn < looks) {
                _mm_pause();
                continue;
            }
            waiting_.fetch_add(1, std::memory_order_relaxed);
            WaitOnAddress(&owner_, &held, sizeof held, 1);
            waiting_.fetch_sub(1, std::memory_order_relaxed);
        }
    }

    std::atomic<uint32_t> owner_{0};
    std::atomic<uint32_t> waiting_{0};
    uint32_t again_ = 0;  // (its holder's)
};

}  // namespace vicious::core
