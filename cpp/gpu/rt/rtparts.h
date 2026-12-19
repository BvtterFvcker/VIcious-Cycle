// Host ray tracing: the parts of the bottom levels alive now (rtmap.cpp
// `live`) from the structure map's entries. Header only and generic over what
// the entries hold, so tests\gpu builds it with plain values.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vicious::gpu::rt {

// One entry of the map, in the map's order: whether it is a top level, its
// title address and host card address, its place in the arrays, its buffer,
// and what it holds (none where null).
template <typename B, typename L, typename S, typename R>
struct PartItem {
    bool top;
    uint64_t address;
    uint64_t gpu;
    uint32_t offset;
    const B* buffer;
    const L* lease;
    const S* span;
    const R* range;
};

// The table and offsets have one item per bottom level; the hold lists and
// ranges hold only the present values.
template <typename B, typename L, typename S, typename R>
struct Parts {
    std::vector<uint64_t> table;
    std::vector<uint32_t> offsets;
    std::vector<B> buffers;
    std::vector<L> leases;
    std::vector<S> spans;
    std::vector<R> ranges;
};

// The parts of `items`, `count` of them bottom levels.
template <typename B, typename L, typename S, typename R>
Parts<B, L, S, R> parts_of(std::span<const PartItem<B, L, S, R>> items, size_t count) {
    Parts<B, L, S, R> p;
    p.table.reserve(count * 2);
    p.offsets.reserve(count);
    p.buffers.reserve(count);
    p.leases.reserve(count);
    p.spans.reserve(count);
    p.ranges.reserve(count);
    for (const PartItem<B, L, S, R>& i : items) {
        if (i.top) continue;
        p.table.push_back(i.address);
        p.table.push_back(i.gpu);
        p.offsets.push_back(i.offset);
        p.buffers.push_back(*i.buffer);
        if (i.lease) p.leases.push_back(*i.lease);
        if (i.span) p.spans.push_back(*i.span);
        if (i.range) p.ranges.push_back(*i.range);
    }
    return p;
}

}  // namespace vicious::gpu::rt
