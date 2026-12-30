// (Hunter wakes: says go, and still sits. Count breaths, and say which hand held him.)
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::hle::input::unpause {

namespace {

constexpr std::string_view TARGET = "unpause";
constexpr uint64_t LONG_MS = 400, LATE_MS = 60'000;
constexpr uint32_t SAID_MOST = 60;
// (He sits and nobody touched him: this long is worth a word.)
constexpr uint64_t SILENT_MS = 2'000;
// (Last mouth that said sit, what for, and when.)
std::atomic<uint64_t> g_at{0}, g_when{0};
std::atomic<uint32_t> g_kind{0};

uint64_t now_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

}  // namespace

void asked(uint32_t kind, uint64_t at) {
    g_at.store(at, std::memory_order_relaxed);
    g_kind.store(kind, std::memory_order_relaxed);
    g_when.store(now_ms(), std::memory_order_relaxed);
}

// (One sleep. `last`: last time he said go. `held`: hands since then, each with its breaths.)
struct Sleep {
    bool world = false, down = false, other = false;
    uint64_t last = 0, since = 0, first = 0;
    int32_t requests = 0, most = 0;
    std::string hand;
    std::vector<std::pair<std::string, uint64_t>> held;

    // What to say once he stands; empty: nothing.
    std::string step(uint64_t now, const char* why, bool press, int32_t asked) {
        const bool fresh = press && !down;
        down = press;
        if (!why) {
            std::string out;
            if (world && last != 0 && now - last >= LONG_MS && now - last < LATE_MS && !hand.empty()) {
                held.emplace_back(hand, now - since);
                out = "back in the world " + std::to_string(now - last) + " ms after the last press; held by";
                for (const auto& [name, ms] : held) out += " " + name + " " + std::to_string(ms) + " ms";
                out += "; file requests under way at the press " + std::to_string(requests) + ", at most " +
                       std::to_string(most) + ", now " + std::to_string(asked);
            } else if (world && last == 0 && first != 0 && !other && now - first >= SILENT_MS) {
                out = "the title held the world for " + std::to_string(now - first) + " ms, no menu and no press; file requests under way at its start " +
                      std::to_string(requests) + ", at most " + std::to_string(most) + ", now " + std::to_string(asked);
            }
            world = true;
            other = false;
            last = first = 0;
            hand.clear();
            held.clear();
            return out;
        }
        if (first == 0) {
            first = now;
            requests = most = asked;
        }
        if (std::string_view(why) != "sys_pause") other = true;
        if (fresh) {
            last = since = now;
            requests = most = asked;
            held.clear();
            hand = why;
        } else if (hand != why) {
            if (!hand.empty() && last != 0) held.emplace_back(hand, now - since);
            hand = why;
            since = now;
        }
        most = (std::max)(most, asked);
        return {};
    }
};

void pass(const PadState& pad, const PadState& typed, const Keys& keys, int32_t requests) {
    static Sleep sleep;
    static uint32_t said = 0;
    if (said >= SAID_MOST) return;
    const uint64_t now = now_ms();
    const std::string line = sleep.step(now, look::menu_or_paused(), pad.buttons != 0 || typed.buttons != 0 || !keys.empty(), requests);
    if (line.empty()) return;
    ++said;
    const uint64_t when = g_when.load(std::memory_order_relaxed);
    log(Level::Info, TARGET, when == 0 ? line : line + std::format("; the hold last asked for {} ms ago, kind {}, by title+{:#x}", now - when,
                                                                   g_kind.load(std::memory_order_relaxed), g_at.load(std::memory_order_relaxed)));
}

// For the test: empty when right.
std::string test() {
    Sleep s;
    uint64_t t = 1000;
    if (!s.step(t, "frontend", true, 0).empty() || !s.step(t += 5000, nullptr, false, 0).empty()) return "spoke before the world was there";
    s.step(t += 1000, "menu_pause", false, 3);
    s.step(t += 9000, "menu_pause", true, 5);
    s.step(t += 100, "menu_pause", false, 70);
    s.step(t += 1900, "sys_pause", false, 20);
    const std::string said = s.step(t += 1000, nullptr, false, 2);
    if (said != "back in the world 3000 ms after the last press; held by menu_pause 2000 ms sys_pause 1000 ms; file requests under way at the press 5, at most 70, now 2")
        return "said: " + said;
    s.step(t += 1000, "menu_pause", true, 0);
    if (!s.step(t += 200, nullptr, false, 0).empty()) return "spoke of a short one";
    s.step(t += 1000, "sys_pause", false, 90);
    s.step(t += 1000, "sys_pause", false, 121);
    if (const std::string held_by_title = s.step(t += 1500, nullptr, false, 4);
        held_by_title != "the title held the world for 2500 ms, no menu and no press; file requests under way at its start 90, at most 121, now 4")
        return "said of the title's own hold: " + held_by_title;
    s.step(t += 1000, "map", false, 0);
    s.step(t += 3000, "sys_pause", false, 0);
    if (!s.step(t += 100, nullptr, false, 0).empty()) return "spoke of a map nobody hurried";
    return "";
}

}  // namespace vicious::hle::input::unpause
