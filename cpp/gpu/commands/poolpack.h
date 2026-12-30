// Where the alias pool's members lie in their heap (poolheap.cpp): the least
// room found for things of which some pairs may overlap by so much.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vicious::gpu::commands {

// Sizes and places are in pages of 64 KiB.
struct PoolItem {
    uint32_t pages;
    uint32_t alignment;
    // A place in the title's memory: items of near places share the most.
    uint64_t title_place;
    bool operator==(const PoolItem&) const = default;
};

// The place of each item. `allowed[i * n + j]`, the same both ways round, is
// the most pages items i and j may overlap by; an overlap of no pair is ever
// more. The same items always get the same places, however many threads ran.
std::vector<uint32_t> pool_pack(std::span<const PoolItem> items, std::span<const uint32_t> allowed);

// An item in its place: its pages from and to, and its number.
struct PoolSpot {
    uint32_t from, to, item;
};

// The lowest place for an item of `pages` on `alignment` beside those of
// `there`, item i of which it may overlap by `allowed[i]` pages at the most.
// None if it would end past `room`.
std::optional<uint32_t> pool_fit(std::span<const PoolSpot> there, uint32_t pages, uint32_t alignment,
                                 std::span<const uint32_t> allowed, uint32_t room);

}  // namespace vicious::gpu::commands
