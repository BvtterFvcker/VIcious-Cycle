// (Flat rock of texspares.cpp, with nothing of fire spirit in it: what lies there, by order it came and by shape.)
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace vicious::gpu::resource {

using RockShape = std::array<uint64_t, 4>;

template <typename T>
struct Rock {
    struct Lies {
        RockShape shape{};
        T it{};
        uint64_t bytes = 0;
        const void* cave = nullptr;
        int of = -1;  // cave's clan
        uint64_t since = 0;
    };
    std::map<uint64_t, Lies> all;
    std::map<RockShape, std::vector<uint64_t>> by_shape;
    uint64_t next = 0, bytes = 0;

    void put(Lies l) {
        by_shape[l.shape].push_back(++next);
        bytes += l.bytes;
        all.emplace(next, std::move(l));
    }
    Lies off(typename std::map<uint64_t, Lies>::iterator at) {
        Lies gone = std::move(at->second);
        const auto of = by_shape.find(gone.shape);
        auto& row = of->second;
        row.erase(std::find(row.begin(), row.end(), at->first));
        if (row.empty()) by_shape.erase(of);
        all.erase(at);
        bytes -= gone.bytes;
        return gone;
    }
    // (Last that came of this shape.)
    std::optional<Lies> take(const RockShape& shape) {
        const auto of = by_shape.find(shape);
        if (of == by_shape.end()) return std::nullopt;
        return off(all.find(of->second.back()));
    }
    // (Too much, too many, or lay long enough: oldest off.)
    std::vector<Lies> over(uint64_t now, uint64_t most, size_t many, uint64_t rests) {
        std::vector<Lies> gone;
        while (!all.empty() && (bytes > most || all.size() > many || now - all.begin()->second.since >= rests)) gone.push_back(off(all.begin()));
        return gone;
    }
    // (Oldest few of one clan.)
    std::vector<Lies> give(int of, uint64_t enough, size_t many) {
        std::vector<Lies> gone;
        uint64_t had = 0;
        for (auto at = all.begin(); at != all.end() && had < enough && gone.size() < many;) {
            const auto it = at++;
            if (it->second.of != of) continue;
            had += it->second.bytes;
            gone.push_back(off(it));
        }
        return gone;
    }
    // (Tightest one of clan that leaves hole for so much; oldest of those.)
    std::optional<Lies> hole(int of, uint64_t least) {
        auto best = all.end();
        for (auto at = all.begin(); at != all.end(); ++at)
            if (at->second.of == of && at->second.bytes >= least && (best == all.end() || at->second.bytes < best->second.bytes)) best = at;
        if (best == all.end()) return std::nullopt;
        return off(best);
    }
    // (All that lie in these caves.)
    std::vector<Lies> from(const void* const* caves, size_t n) {
        std::vector<Lies> gone;
        for (auto at = all.begin(); at != all.end();) {
            const auto it = at++;
            if (std::find(caves, caves + n, it->second.cave) != caves + n) gone.push_back(off(it));
        }
        return gone;
    }
};

}  // namespace vicious::gpu::resource
