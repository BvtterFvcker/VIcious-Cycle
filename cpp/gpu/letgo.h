// Card memory given back lately, by address: a ring of the last ones, read when the card is stuck or
// lost, so that its report can say whether memory of a piece of work went while the work still ran.
//
// (Trail of empty huts. Hunter lost: look which hut was pulled down after he went in.)
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <string>

#include "gpu/common.h"

namespace vicious::gpu::letgo {

struct Gone {
    std::atomic<uint64_t> turn{0}, at{0}, len{0};
    std::atomic<const char*> what{nullptr};
};

inline constexpr uint64_t KEPT = 16384;
inline std::array<Gone, KEPT> RING{};
inline std::atomic<uint64_t> NEXT{1};

// VICIOUS_CRASH_LOGGER=1 (the launcher's "GPU crash reporting"): this ring and the lists' ray tracing
// pieces are kept. Unset or 0: neither.
inline bool on() {
    static const bool v = env_wanted("VICIOUS_CRASH_LOGGER");
    return v;
}

// VICIOUS_LOSE_CARD=1: a trial of the lost card's report. The card is given up at the second minute's
// line, and every piece of the lists in flight is said as if the card stood in it.
inline bool trial() {
    static const bool v = on() && env_wanted("VICIOUS_LOSE_CARD");
    return v;
}

// Now, in this ring's own time: every giving back is one tick.
inline uint64_t now() { return NEXT.load(std::memory_order_relaxed); }

// `len` bytes of card addresses from `at` go back; `what` they were (a literal).
inline void gone(uint64_t at, uint64_t len, const char* what) {
    if (at == 0 || len == 0 || !on()) return;
    const uint64_t turn = NEXT.fetch_add(1, std::memory_order_relaxed);
    Gone& g = RING[size_t(turn % KEPT)];
    // (Name off first: half a mark is no mark.)
    g.turn.store(0, std::memory_order_release);
    g.at.store(at, std::memory_order_relaxed);
    g.len.store(len, std::memory_order_relaxed);
    g.what.store(what, std::memory_order_relaxed);
    g.turn.store(turn, std::memory_order_release);
}

// What of [from, to) went back at or after `since`, newest first, at most three; empty for none.
inline std::string said(uint64_t from, uint64_t to, uint64_t since) {
    std::string out;
    const uint64_t next = now();
    uint32_t found = 0;
    for (uint64_t turn = next; turn-- > since && next - turn <= KEPT && found < 3;) {
        const Gone& g = RING[size_t(turn % KEPT)];
        if (g.turn.load(std::memory_order_acquire) != turn) continue;
        const uint64_t at = g.at.load(std::memory_order_relaxed), len = g.len.load(std::memory_order_relaxed);
        const char* what = g.what.load(std::memory_order_relaxed);
        if (!what || at >= to || from >= at + len) continue;
        out += std::format("{}{} {:#x}+{:#x}", found++ == 0 ? " GIVEN BACK MEANWHILE: " : ", ", what, at, len);
    }
    return out;
}

// Whether the ring still holds everything given back since `since`.
inline bool whole(uint64_t since) { return now() - since <= KEPT; }

}  // namespace vicious::gpu::letgo
