// Great throw broken in two between two of big beast's trails, so fire spirit chews front half while thrower still
// packs back half.
#pragma once

#include <chrono>
#include <vector>

#include "gpu/list/list.h"

namespace vicious::gpu::host {

// One throw as thrower holds it. Knapped, it looks if break pays and if back half can walk alone; if so front trails
// leave `lists` and `order` and lie here, and what stays in both is back half. Dropped, it learns what packing cost.
class SendCut {
public:
    SendCut(std::vector<list::Detached>& lists, std::vector<size_t>& order, size_t queue);
    ~SendCut();
    SendCut(const SendCut&) = delete;
    SendCut& operator=(const SendCut&) = delete;

    bool cut() const { return !order.empty(); }

    std::vector<list::Detached> lists;
    std::vector<size_t> order;

private:
    size_t weight_ = 0;
    std::chrono::steady_clock::time_point began_;
};

}  // Namespace vicious::gpu::host
