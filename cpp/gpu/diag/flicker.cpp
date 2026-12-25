// Diagnostics: draws and views that are away for one frame.
//
// A flicker of one frame leaves no trace in the log's averages. Here every
// draw and dispatch is counted by its pipeline, and every empty view by its
// program and slot, in the list that records it; a submitted list's counts go
// into the frame, and at each present the last three frames are compared:
// - a pipeline that drew in the first and the third and in the second not at
//   all, or less than half as often;
// - a view that was empty in the second only.
// Only of what stood still before: a pipeline that drew in each of the last 16
// frames, a view not empty in the last 64. (Some of the title's shadow maps
// are drawn every other frame.) Each is said with its counts and its frame, a
// repeated one at every doubling; every 600 frames a line with the sums.
#include "gpu/diag/flicker.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <format>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "gpu/common.h"

namespace vicious::gpu::diag {
namespace {

constexpr std::string_view TARGET = "vicious_gpu::flicker";
// Lists recorded and not submitted within this many frames are forgotten.
constexpr uint64_t FORGOTTEN = 64;
constexpr uint64_t SUMS_EVERY = 600;
constexpr uint64_t STEADY = 16, NOT_EMPTY = 64;

struct Counts {
    std::unordered_map<const void*, uint32_t> draws;
    std::unordered_map<std::string, uint32_t> empty;
    uint64_t frame = 0;
};

struct Shard {
    std::mutex lock;
    std::unordered_map<uint64_t, Counts> lists;
};
std::array<Shard, 16> SHARDS;
Shard& shard_of(uint64_t list) { return SHARDS[(list * 0x9e3779b97f4a7c15ull) >> 60]; }

std::mutex NAMES_LOCK;
std::unordered_map<const void*, std::string> NAMES;

// Under FRAMES_LOCK: the frame being submitted and the three before it.
std::mutex FRAMES_LOCK;
Counts OPEN;
std::array<Counts, 3> LAST;
std::atomic<uint64_t> FRAME{0};
// For each pipeline of LAST[0], in how many frames in a row it has drawn; the
// frame each view was last empty in.
std::unordered_map<const void*, uint64_t> IN_A_ROW;
std::unordered_map<std::string, uint64_t> EMPTY_AT;
// How often each was away.
std::unordered_map<std::string, uint64_t> TIMES;
uint64_t AWAY[2] = {};

thread_local std::vector<std::string> t_empty;

void say(const std::string& what, const std::string& counts, size_t kind) {
    AWAY[kind] += 1;
    const uint64_t n = TIMES[what] += 1;
    if (!std::has_single_bit(n)) return;
    log(Level::Info, TARGET,
        std::format("{} for one frame: {} {} frame={} times={}", kind == 0 ? "draws away" : "a view empty", what, counts,
                    FRAME.load(std::memory_order_relaxed) - 1, n));
}

}  // namespace

void flicker_empty(std::string_view program, uint8_t slot, uint32_t offset) {
    if (t_empty.size() < 64) t_empty.push_back(std::format("{} slot {} offset {}", program, slot, offset));
}

void flicker_draw(uint64_t list, const void* pipeline, const std::string& name) {
    thread_local std::unordered_set<const void*> named;
    if (named.insert(pipeline).second) {
        std::lock_guard g(NAMES_LOCK);
        NAMES.try_emplace(pipeline, name);
    }
    Shard& s = shard_of(list);
    std::lock_guard g(s.lock);
    Counts& c = s.lists[list];
    c.frame = FRAME.load(std::memory_order_relaxed);
    c.draws[pipeline] += 1;
    for (std::string& e : t_empty) c.empty[std::move(e)] += 1;
    t_empty.clear();
}

void flicker_submitted(uint64_t list) {
    Counts c;
    {
        Shard& s = shard_of(list);
        std::lock_guard g(s.lock);
        const auto it = s.lists.find(list);
        if (it == s.lists.end()) return;
        c = std::move(it->second);
        s.lists.erase(it);
    }
    std::lock_guard g(FRAMES_LOCK);
    for (const auto& [p, n] : c.draws) OPEN.draws[p] += n;
    for (const auto& [e, n] : c.empty) OPEN.empty[e] += n;
}

void flicker_frame() {
    const uint64_t frame = FRAME.fetch_add(1, std::memory_order_relaxed) + 1;
    {
        std::lock_guard g(FRAMES_LOCK);
        LAST[0] = std::move(LAST[1]);
        LAST[1] = std::move(LAST[2]);
        LAST[2] = std::exchange(OPEN, {});
        const auto& [a, b, c] = LAST;
        std::unordered_map<const void*, uint64_t> in_a_row;
        for (const auto& [p, n] : a.draws) {
            const auto it = IN_A_ROW.find(p);
            in_a_row[p] = it == IN_A_ROW.end() ? 1 : it->second + 1;
        }
        IN_A_ROW = std::move(in_a_row);
        // (A frame of a loading screen or a cut has next to nothing.)
        if (a.draws.size() > 50 && b.draws.size() > 50 && c.draws.size() > 50) {
            const auto of = [](const auto& map, const auto& key) {
                const auto it = map.find(key);
                return it == map.end() ? 0u : it->second;
            };
            for (const auto& [p, before] : a.draws) {
                if (IN_A_ROW[p] < STEADY) continue;
                const uint32_t between = of(b.draws, p), after = of(c.draws, p);
                const uint32_t least = std::min(before, after);
                if (between == 0 ? least < 2 : least < 4 || between * 2 >= least) continue;
                std::string name;
                {
                    std::lock_guard n(NAMES_LOCK);
                    name = NAMES[p];
                }
                say(name, std::format("draws={}/{}/{}", before, between, after), 0);
            }
            for (const auto& [e, n] : b.empty) {
                const auto it = EMPTY_AT.find(e);
                const bool lately = it != EMPTY_AT.end() && it->second + NOT_EMPTY >= frame;
                if (!lately && of(c.empty, e) == 0) say(e, std::format("draws={}", n), 1);
            }
        }
        for (const auto& [e, n] : b.empty) EMPTY_AT[e] = frame;
        if (frame % SUMS_EVERY == 0) {
            std::pair<std::string, uint64_t> most;
            for (const auto& [what, n] : TIMES)
                if (n > most.second) most = {what, n};
            log(Level::Info, TARGET,
                std::format("in {} frames: draws away {} times, views empty {} times, {} different ones; most often {} "
                            "times={}",
                            frame, AWAY[0], AWAY[1], TIMES.size(), most.second ? most.first : "none", most.second));
        }
    }
    if (frame % FORGOTTEN != 0) return;
    for (Shard& s : SHARDS) {
        std::lock_guard g(s.lock);
        std::erase_if(s.lists, [&](const auto& l) { return l.second.frame + FORGOTTEN < frame; });
    }
}

}  // namespace vicious::gpu::diag
#endif
