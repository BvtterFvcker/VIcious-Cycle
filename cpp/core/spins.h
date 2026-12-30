// Counted spins, at one length on every processor.
//
// The counts are chosen where a pause takes about 13 ns (65 cycles). Intel's
// since the 12th generation take about 140 cycles: the same count there holds
// a processor twice as long before the thread sleeps, so it is halved.
#pragma once

#include <immintrin.h>

#include <algorithm>
#include <chrono>
#include <cstdint>

namespace vicious::core {

// The time of a pause here, in ns: the shortest of a few tries, taken once.
inline double pause_ns() {
    static const double ns = [] {
        using Clock = std::chrono::steady_clock;
        double least = 1e9;
        for (int turn = 0; turn < 5; ++turn) {
            const auto from = Clock::now();
            for (int i = 0; i < 512; ++i) _mm_pause();
            least = (std::min)(least, std::chrono::duration<double, std::nano>(Clock::now() - from).count());
        }
        return least / 512;
    }();
    return ns;
}

// `count` pauses, or half where one takes as long as two.
inline uint32_t spins(uint32_t count) { return pause_ns() > 21.0 && count > 1 ? count / 2 : count; }

// (Sleeper by the fire puts one ear on this drum: beat on it ends the nap. Null: only the sun ends it.)
inline thread_local const volatile uint32_t* rest_ear = nullptr;

}  // namespace vicious::core
