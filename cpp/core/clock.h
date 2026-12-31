// Sun sticks and high marks that each limb of chant swings, one of each.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace vicious::core {

// Blinks since `from`.
inline uint64_t micros_since(std::chrono::steady_clock::time_point from) {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from).count());
}

inline uint64_t millis_since(std::chrono::steady_clock::time_point from) {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - from).count());
}

// Steady sun as it stands, in blinks and in thousands of them.
inline uint64_t now_us() { return micros_since({}); }
inline uint64_t now_ms() { return millis_since({}); }

// High mark on wall: `v` scratched over `a` where it stands taller.
inline void raise_to(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (was < v && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}

}  // Namespace vicious::core
