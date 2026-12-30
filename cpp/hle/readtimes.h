// How long the drive takes for the files' reads: a read out of Windows' own
// memory takes well under a millisecond, one from the drive more. Counted by
// how long each took and said at the 1,024th, 2,048th, 4,096th ... read, so a
// run tells how many had to wait for the drive and for how long.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <format>

#include "core/log.h"

namespace vicious::hle {

struct ReadTimes {
    using Clock = std::chrono::steady_clock;
    static constexpr uint64_t STEPS_US[4] = {500, 2'000, 10'000, 50'000};
    std::atomic<uint64_t> reads[5]{}, bytes[5]{}, all{0}, us{0}, most_us{0};

    void done(const char* what, Clock::time_point from, uint64_t size) {
        const uint64_t took =
            uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - from).count());
        size_t k = 0;
        while (k < 4 && took >= STEPS_US[k]) ++k;
        reads[k].fetch_add(1, std::memory_order_relaxed);
        bytes[k].fetch_add(size, std::memory_order_relaxed);
        us.fetch_add(took, std::memory_order_relaxed);
        for (uint64_t was = most_us.load(std::memory_order_relaxed);
             was < took && !most_us.compare_exchange_weak(was, took, std::memory_order_relaxed);) {
        }
        const uint64_t n = all.fetch_add(1, std::memory_order_relaxed) + 1;
        constexpr std::string_view TARGET = "vicious_hle::modules::dstorage";
        if (n < 1024 || (n & (n - 1)) != 0 || !core::log_on(core::Area::Full, 3, TARGET)) return;
        const auto part = [&](size_t i) {
            return std::format("{} ({} MB)", reads[i].load(std::memory_order_relaxed),
                               bytes[i].load(std::memory_order_relaxed) >> 20);
        };
        core::log_line(core::Area::Full, 3, TARGET,
                       std::format("tally: reads of {}: {}, {:.0f} ms in all, the longest {:.1f} ms; under 0.5 ms {}, "
                                   "under 2 ms {}, under 10 ms {}, under 50 ms {}, longer {}",
                                   what, n, double(us.load(std::memory_order_relaxed)) / 1e3,
                                   double(most_us.load(std::memory_order_relaxed)) / 1e3, part(0), part(1), part(2),
                                   part(3), part(4)));
    }
};

}  // namespace vicious::hle
