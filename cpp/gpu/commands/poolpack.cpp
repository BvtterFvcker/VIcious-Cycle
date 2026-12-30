// Each item in turn goes to the lowest place the ones before it leave it. How
// much room that takes is a matter of the order alone, so orders are tried:
// first by place in the title's memory for the big items and by size for the
// rest, then small changes of the best so far, on CHAINS lines of their own.
// Of a Series S's 644 members (1,555 MiB with memory of their own each) the
// order by size takes 994 MiB with places at the ends of others only, 852
// with every place looked at, and the orders tried here some 640.

#include "gpu/commands/poolpack.h"
#include "core/pc.h"

#include <algorithm>
#include <atomic>
#include <numeric>
#include <random>
#include <thread>
#include <utility>

namespace vicious::gpu::commands {

namespace {

constexpr uint32_t NONE = UINT32_MAX;
// The big items, whose order is tried: those of 1 MiB and more. The smaller
// ones come after them and take what is left.
constexpr uint32_t BIG = 16;
// Where the first order goes from the title's places to sizes.
constexpr uint32_t FIRST_BY_PLACE[] = {16, 32, 64, 96, 128, 192, 256};
constexpr size_t CHAINS = 16, LEGS = 8, TRIES = 60;

using Spot = PoolSpot;
using Order = std::vector<uint32_t>;

// The lowest place for an item of `size` pages beside `there` (pool_fit).
int64_t lowest(std::span<const Spot> there, int64_t size, int64_t step, const uint32_t* with) {
    thread_local std::vector<std::pair<int64_t, int64_t>> barred;
    // The places at which it would overlap one there by too much lie
    // between two bounds, for each.
    barred.clear();
    for (const Spot& s : there) {
        const int64_t may = with[s.item];
        if (std::min(size, int64_t(s.to) - s.from) > may)
            barred.emplace_back(int64_t(s.from) + may - size, int64_t(s.to) - may);
    }
    std::sort(barred.begin(), barred.end());
    int64_t at = 0;
    for (const auto& [after, before] : barred) {
        if (after >= at) break;
        if (before > at) at = (before + step - 1) / step * step;
    }
    return at;
}

struct Packer {
    std::span<const PoolItem> items;
    std::span<const uint32_t> allowed;

    // The places of `order`'s items, and the room they take; NONE as soon as
    // that is over `most`.
    uint32_t pack(const Order& order, uint32_t most, std::vector<Spot>& spots) const {
        spots.clear();
        uint32_t top = 0;
        for (const uint32_t i : order) {
            const int64_t size = items[i].pages, step = std::max(items[i].alignment, 1u);
            const int64_t at = lowest(spots, size, step, &allowed[size_t(i) * items.size()]);
            spots.push_back({uint32_t(at), uint32_t(at + size), i});
            top = std::max(top, uint32_t(at + size));
            if (top > most) return NONE;
        }
        return top;
    }
};

// One line of tries from `order`, which becomes the best of them.
void try_orders(const Packer& packer, Order& order, uint32_t& room, uint32_t seed) {
    std::mt19937 random(seed);
    std::vector<Spot> spots, tried;
    Order now = order, next;
    uint32_t room_now = packer.pack(now, NONE, spots);
    for (size_t t = 0; t < TRIES; t++) {
        next = now;
        for (uint32_t moves = 1 + random() % 3; moves != 0; moves--) {
            size_t from = random() % next.size();
            // (two times in five the highest of six, which the room hangs on)
            if (random() % 5 < 2) {
                Spot high{};
                for (int k = 0; k < 6; k++)
                    if (const Spot& s = spots[random() % spots.size()]; s.to > high.to) high = s;
                from = size_t(std::find(next.begin(), next.end(), high.item) - next.begin());
            }
            const size_t to = random() % 4 != 0 ? random() % (from + 1) : random() % next.size();
            const uint32_t item = next[from];
            next.erase(next.begin() + ptrdiff_t(from));
            next.insert(next.begin() + ptrdiff_t(to), item);
        }
        const uint32_t took = packer.pack(next, room_now, tried);
        if (took == NONE) continue;
        std::swap(now, next);
        std::swap(spots, tried);
        room_now = took;
    }
    if (room_now < room) {
        room = room_now;
        order = std::move(now);
    }
}

}  // namespace

std::optional<uint32_t> pool_fit(std::span<const PoolSpot> there, uint32_t pages, uint32_t alignment,
                                 std::span<const uint32_t> allowed, uint32_t room) {
    const int64_t at = lowest(there, pages, std::max(alignment, 1u), allowed.data());
    if (at + pages > room) return std::nullopt;
    return uint32_t(at);
}

std::vector<uint32_t> pool_pack(std::span<const PoolItem> items, std::span<const uint32_t> allowed) {
    const Packer packer{items, allowed};
    std::vector<uint32_t> places(items.size(), 0);
    if (items.empty()) return places;
    Order by_size(items.size());
    std::iota(by_size.begin(), by_size.end(), 0u);
    std::stable_sort(by_size.begin(), by_size.end(), [&](uint32_t a, uint32_t b) {
        return items[a].pages != items[b].pages ? items[a].pages > items[b].pages : items[a].title_place < items[b].title_place;
    });
    const auto is_big = [&](uint32_t i) { return items[i].pages >= BIG; };
    const auto middle = std::stable_partition(by_size.begin(), by_size.end(), is_big);
    Order rest(middle, by_size.end()), big(by_size.begin(), middle);
    std::vector<Spot> spots;
    if (big.size() > 2) {
        Order best = big;
        uint32_t room = packer.pack(best, NONE, spots);
        for (const uint32_t from : FIRST_BY_PLACE) {
            Order order = big;
            const auto end = std::stable_partition(order.begin(), order.end(),
                                                   [&](uint32_t i) { return items[i].pages >= from; });
            std::stable_sort(order.begin(), end, [&](uint32_t a, uint32_t b) { return items[a].title_place < items[b].title_place; });
            if (const uint32_t took = packer.pack(order, room, spots); took < room) {
                room = took;
                best = std::move(order);
            }
        }
        std::vector<Order> orders(CHAINS, best);
        std::vector<uint32_t> rooms(CHAINS, room);
        const size_t threads = std::clamp<size_t>(core::processors(), 1, CHAINS);
        for (size_t leg = 0; leg < LEGS; leg++) {
            std::atomic<size_t> next{0};
            const auto run = [&] {
                for (size_t k; (k = next.fetch_add(1)) < CHAINS;)
                    try_orders(packer, orders[k], rooms[k], uint32_t(leg * CHAINS + k + 1));
            };
            {
                std::vector<std::jthread> others;
                for (size_t t = 1; t < threads; t++) others.emplace_back(run);
                run();
            }
            // Half of the lines go on from the best one.
            const size_t first = size_t(std::min_element(rooms.begin(), rooms.end()) - rooms.begin());
            best = orders[first];
            room = rooms[first];
            std::fill_n(orders.begin(), CHAINS / 2, best);
            std::fill_n(rooms.begin(), CHAINS / 2, room);
        }
        big = std::move(best);
    }
    big.insert(big.end(), rest.begin(), rest.end());
    packer.pack(big, NONE, spots);
    for (const Spot& s : spots) places[s.item] = s.from;
    return places;
}

}  // namespace vicious::gpu::commands
