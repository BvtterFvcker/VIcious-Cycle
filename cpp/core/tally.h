// What a kind of call costs in play: how many there were, their time and the
// longest of them, said in the log at the 1,024th, 2,048th, 4,096th ... call,
// so a run of any length leaves a handful of lines.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <format>
#include <string_view>

#include "core/log.h"

namespace vicious::core {

class Tally {
public:
    using Clock = std::chrono::steady_clock;
    // One call that began at `from` and is over now; `parts` of the work in it.
    void done(std::string_view target, std::string_view what, Clock::time_point from, uint64_t parts = 1) {
        const auto now = Clock::now();
        const uint64_t took = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(now - from).count());
        ns_.fetch_add(took, std::memory_order_relaxed);
        parts_.fetch_add(parts, std::memory_order_relaxed);
        for (uint64_t was = most_.load(std::memory_order_relaxed);
             was < took && !most_.compare_exchange_weak(was, took, std::memory_order_relaxed);) {
        }
        const uint64_t n = calls_.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n == 1) began_.store(from.time_since_epoch().count(), std::memory_order_relaxed);
        if (n < 1024 || (n & (n - 1)) != 0) return;
        const Area area = target.find("::") == std::string_view::npos ? Area::Gpu : Area::Full;
        if (!log_on(area, 4, target)) return;
        const double s = std::chrono::duration<double>(now.time_since_epoch() -
                                                       Clock::duration(began_.load(std::memory_order_relaxed)))
                             .count();
        log_line(area, 4, target,
                 std::format("tally: {}: {} calls ({} parts) in {:.0f} s took {:.1f} ms, the longest {:.2f} ms", what, n,
                             parts_.load(std::memory_order_relaxed), s,
                             double(ns_.load(std::memory_order_relaxed)) / 1e6,
                             double(most_.load(std::memory_order_relaxed)) / 1e6));
    }

private:
    std::atomic<uint64_t> calls_{0}, parts_{0}, ns_{0}, most_{0};
    std::atomic<int64_t> began_{0};
};

}  // namespace vicious::core
