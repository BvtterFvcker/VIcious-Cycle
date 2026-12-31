// (One beast, one herdsman. Second one who comes for it waits till first lets go; he waits no longer than told, then goes
// to it all the same.)
#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <utility>

namespace vicious::app {

class OneHand {
public:
    // (Told how often two came for one beast, and how often second did not get it.)
    struct Tally {
        uint64_t met = 0, ahead = 0;
    };

    // (`tell` hears of a meeting: beast, moon of first, moon of second.)
    template <class Work, class Tell>
    auto alone(uintptr_t beast, uint32_t moon, uint64_t longest_ms, Work&& work, Tell&& tell) {
        Hand& hand = hands_[(beast >> 4 ^ beast >> 12) % HANDS];
        // (Man with full hands waits for nobody: that one could be waiting for him.)
        const bool full = holding();
        const bool mine = full ? grab(hand, beast) == 0 : wait(hand, beast, moon, longest_ms, tell);
        if (mine) hand.moon.store(moon, std::memory_order_relaxed);
        const Let let{mine ? &hand : nullptr, full};
        holding() = true;
        return std::forward<Work>(work)();
    }
    Tally tally() const { return {met_.load(std::memory_order_relaxed), ahead_.load(std::memory_order_relaxed)}; }

private:
    static constexpr size_t HANDS = 256;
    struct alignas(64) Hand {
        std::atomic<uintptr_t> beast{0};
        std::atomic<uint32_t> moon{0};
    };
    // (He lets go however he leaves.)
    struct Let {
        Hand* hand;
        bool full;
        ~Let() {
            holding() = full;
            if (hand) hand->beast.store(0, std::memory_order_release);
        }
    };
    static bool& holding() {
        static thread_local bool full = false;
        return full;
    }
    // (0: got it. Else whose it is.)
    static uintptr_t grab(Hand& hand, uintptr_t beast) {
        uintptr_t none = 0;
        return hand.beast.compare_exchange_strong(none, beast, std::memory_order_acquire, std::memory_order_relaxed) ? 0 : none;
    }
    template <class Tell>
    bool wait(Hand& hand, uintptr_t beast, uint32_t moon, uint64_t longest_ms, Tell& tell) {
        bool met = false;
        uint64_t since = 0;
        for (uint32_t n = 0;; n++) {
            const uintptr_t whose = grab(hand, beast);
            if (whose == 0) return true;
            if (whose == beast && !met) {
                met = true;
                met_.fetch_add(1, std::memory_order_relaxed);
                tell(beast, hand.moon.load(std::memory_order_relaxed), moon);
            }
            if (n < 64) {
                _mm_pause();
                continue;
            }
            const uint64_t now = GetTickCount64();
            if (since == 0) since = now;
            if (now - since >= longest_ms) {
                ahead_.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            if (!SwitchToThread()) Sleep(0);
        }
    }

    Hand hands_[HANDS];
    std::atomic<uint64_t> met_{0}, ahead_{0};
};

}  // Namespace vicious::app
