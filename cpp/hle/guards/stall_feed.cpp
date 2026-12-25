// The title's 30 s watchdog fed from a stall watcher too, not only while a
// pipeline wait is under way (the GPU side's pipeline feeder, which the
// start-up starts).
//
// The watchdog (the loader's watchdog heartbeat) ends the title when its
// heartbeat has not changed for 30 looks a second apart. A long wait of ours
// (the card, the line of submissions, a lock) with no frame begun is not the
// title hanging, and should not end it.
//
// A thread of ours looks once a second. When no frame has begun for AFTER_S
// seconds and a wait of ours is open (the start's `ours_open`, the graphics
// side's stall slots), the heartbeat is raised by one, as the pipeline feeder
// does, for at most FEED_MOST_S seconds of one stall (a wait of ours stuck for
// good still ends the title then). The feed stops the second no wait of ours
// is open, so a title thread stuck on its own is never fed.
//
// No must-be-zero counter: the `stall feed:` lines say each stall seen, the
// seconds fed and the longest one.
#include <windows.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "hle/guards/guards.h"
#include "hle/lifecycle.h"
#include "hle/threadname.h"

namespace vicious::hle::guards {
namespace {

constexpr std::string_view kTarget = "stallfeed";

// Seconds without a frame before the feed is considered.
constexpr uint64_t AFTER_S = 10;
// The most seconds one stall is fed.
constexpr uint64_t FEED_MOST_S = 300;

std::atomic<uint64_t> stalls{0}, fed{0}, longest_s{0}, capped{0}, started{0};

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (was < v && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}

void watch(uintptr_t heartbeat, int32_t (*ours_open)(void)) {
    vicious::hle::thread_name("vicious-stall-feed", 18);
    uint64_t frame = frames_begun();
    auto since = std::chrono::steady_clock::now();
    uint64_t fed_this = 0;
    bool said = false;
    while (true) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const uint64_t now = frames_begun();
        const uint64_t s =
            uint64_t(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - since).count());
        if (now != frame) {
            if (said)
                log(Level::Info, kTarget,
                    "stall feed: frames again after " + std::to_string(s) + " s (frame " + std::to_string(frame) + "); fed " +
                        std::to_string(fed_this) + " s");
            frame = now;
            since = std::chrono::steady_clock::now();
            fed_this = 0;
            said = false;
            continue;
        }
        close_if_frozen();
        if (s < AFTER_S) continue;
        fetch_max(longest_s, s);
        if (!said) stalls.fetch_add(1, std::memory_order_relaxed);
        const std::string where = std::to_string(s) + " s (frame " + std::to_string(frame) + ")";
        if (ours_open() == 0) {
            if (!said)
                log(Level::Info, kTarget,
                    "stall feed: no frame begun for " + where + " and no wait of ours open: not fed (the title's own stall)");
        } else if (fed_this < FEED_MOST_S) {
            // The heartbeat of this build of the title, an aligned 8-byte
            // value in its mapped data; the title only stores times there and
            // compares them.
            _InterlockedIncrement64(reinterpret_cast<volatile long long*>(heartbeat));
            fed_this += 1;
            fed.fetch_add(1, std::memory_order_relaxed);
            if (!said)
                log(Level::Warn, kTarget,
                    "stall feed: no frame begun for " + where + " with a wait of ours open: the title's watchdog is fed (at most " +
                        std::to_string(FEED_MOST_S) + " s)");
        } else if (fed_this == FEED_MOST_S) {
            fed_this += 1;
            capped.fetch_add(1, std::memory_order_relaxed);
            log(Level::Warn, kTarget,
                "stall feed: fed for " + std::to_string(FEED_MOST_S) + " s of this stall; no longer (the watchdog may end the title)");
        }
        said = true;
    }
}

std::string text() {
    return "stalls over " + std::to_string(AFTER_S) + " s seen " + std::to_string(stalls.load()) + ", seconds fed " +
           std::to_string(fed.load()) + ", stalls fed to the cap " + std::to_string(capped.load()) + ", longest stall " +
           std::to_string(longest_s.load()) + " s";
}

}  // namespace

// Starts the watcher for the title's watchdog heartbeat at `heartbeat`;
// `ours_open`: nonzero while a wait of ours is open.
void stall_feed_start(uintptr_t heartbeat, int32_t (*ours_open)(void)) {
    if (heartbeat == 0 || started.exchange(1, std::memory_order_relaxed) != 0) return;
    log(Level::Info, kTarget,
        "stall feed: after " + std::to_string(AFTER_S) + " s with no frame begun and a wait of ours open, the title's watchdog "
            "is fed once a second, at most " + std::to_string(FEED_MOST_S) + " s a stall");
    std::thread(watch, heartbeat, ours_open).detach();
}

// The end-of-run summary (nothing when not started).
void stall_feed_at_exit() {
    if (started.load(std::memory_order_relaxed) != 0) log(Level::Info, kTarget, "stall feed: summary: " + text());
}

}  // namespace vicious::hle::guards

// ---- the C exports ----

extern "C" void vicious_hle_stall_feed_start(uintptr_t heartbeat, int32_t (*ours_open)(void)) {
    vicious::hle::guards::stall_feed_start(heartbeat, ours_open);
}
