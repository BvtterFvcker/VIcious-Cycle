// A thing that may never happen, counted: said in the log at its 1st, 2nd,
// 4th, 8th ... time, so a run tells whether it happens and how often, and a
// thing that never does costs one test of a flag.
#pragma once

#include <atomic>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "core/log.h"

namespace vicious::core {

// (`target`: a short target of the graphics layer's, or a whole module path.)
struct Look {
    std::atomic<uint64_t> times{0};
    // One more; `more()` gives what the line adds (called only when it is said).
    template <class More>
    void seen(std::string_view target, std::string_view what, More&& more) {
        const uint64_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
        if ((n & (n - 1)) != 0) return;
        const Area area = target.find("::") == std::string_view::npos ? Area::Gpu : Area::Full;
        if (log_on(area, 3, target)) log_line(area, 3, target, std::format("look: {}: {} so far{}", what, n, std::string(more())));
    }
    void seen(std::string_view target, std::string_view what) {
        seen(target, what, [] { return std::string(); });
    }
};

}  // namespace vicious::core
