// The order a long Prepare makes its pipelines in. (make.cpp)
#pragma once

#include <algorithm>
#include <cstdint>
#include <numeric>
#include <unordered_set>
#include <vector>

namespace vicious::gpu::pipeline {

// The places of `sizes` (the bytes of each pipeline's largest program) in the
// order to make them: first those that bring a program none before them has,
// then the rest, each part with the largest first and equal ones as they
// stood. So every program is begun early and by one worker, and what is left
// for the end is small. `each_program(i, f)` calls `f` with each program of
// pipeline `i`.
template <typename Each>
std::vector<uint32_t> big_first(const std::vector<uint64_t>& sizes, Each&& each_program) {
    std::vector<uint32_t> by_size(sizes.size());
    std::iota(by_size.begin(), by_size.end(), 0u);
    std::stable_sort(by_size.begin(), by_size.end(), [&](uint32_t a, uint32_t b) { return sizes[a] > sizes[b]; });
    std::vector<uint32_t> order, rest;
    order.reserve(sizes.size());
    std::unordered_set<uintptr_t> met;
    for (const uint32_t i : by_size) {
        bool brings = false;
        each_program(i, [&](uintptr_t program) { brings |= met.insert(program).second; });
        (brings ? order : rest).push_back(i);
    }
    order.insert(order.end(), rest.begin(), rest.end());
    return order;
}

}  // namespace vicious::gpu::pipeline
