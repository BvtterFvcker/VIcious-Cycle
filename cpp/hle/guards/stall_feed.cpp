// VICIOUS_FEED_ON_STALL=report|1 (off by default): the title's 30 s watchdog
// fed from a stall watcher too, not only while a pipeline wait is under way
// (the GPU side's pipeline feeder, which the start-up starts).
//
// The watchdog (the loader's watchdog heartbeat) ends the title when its
// heartbeat has not changed for 30 looks a second apart. A long wait of ours
// (the card, the line of submissions, a lock) with no frame begun is not the
// title hanging, and should not end it.
//
// A thread of ours looks once a second. When no frame has begun for AFTER_S
// seconds AND a wait of ours is open (the probe registered with
// vicious_hle_stall_feed_probe):
// - report: nothing is written; the stall and what `1` would feed are counted
//   and said once per stall.
// - 1: the heartbeat is raised by one, as the pipeline feeder does, for at
//   most FEED_MOST_S seconds of one stall (a wait of ours stuck for good still
//   ends the title then).
//
// The probe: whether a wait of ours is open lives in the graphics side's
// stall slots, looked at each second: the feed stops the second no wait of
// ours is open, so a title thread stuck on its own is never fed. With no
// probe registered, `1` feeds nothing and says so once (the stall is still
// counted as in report). When frames come again after a stall that was said,
// a line gives the seconds fed (or, under report, that `1` would have fed).
//
// No must-be-zero counter: the `stall feed:` line says the stalls seen, the
// seconds fed and the longest stall.
#include <windows.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "hle/guards/guards.h"
#include "hle/threadname.h"

namespace vicious::hle::guards {
namespace {

constexpr std::string_view kTarget = "stallfeed";

// Seconds without a frame before the feed is considered.
constexpr uint64_t AFTER_S = 10;
// The most seconds one stall is fed.
constexpr uint64_t FEED_MOST_S = 300;

enum class Mode { Report, Act };

std::optional<Mode> parse(std::string_view v) {
    const std::string t = trimmed_copy(v);
    if (t == "report") return Mode::Report;
    if (t == "1" || t == "on") return Mode::Act;
    return std::nullopt;
}

std::atomic<int32_t (*)(void)> probe{nullptr};
std::atomic<uintptr_t> heartbeat_at{0};
std::atomic<uint64_t> stalls{0}, fed{0}, would{0}, longest_s{0}, capped{0}, started{0};

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (was < v && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}

void watch(Mode mode) {
    vicious::hle::thread_name("vicious-stall-feed", 18);
    uint64_t frame = frames_begun();
    auto since = std::chrono::steady_clock::now();
    uint64_t fed_this = 0, would_this = 0;
    bool said = false, said_no_probe = false;
    while (true) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const uint64_t now = frames_begun();
        const uint64_t s =
            uint64_t(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - since).count());
        if (now != frame) {
            if (said)
                log(Level::Info, kTarget,
                    "stall feed: frames again after " + std::to_string(s) + " s (frame " + std::to_string(frame) +
                        "); fed " + std::to_string(fed_this) + " s, `1` would have fed " + std::to_string(would_this) +
                        " s (report)");
            frame = now;
            since = std::chrono::steady_clock::now();
            fed_this = 0;
            would_this = 0;
            said = false;
            continue;
        }
        if (s < AFTER_S) continue;
        fetch_max(longest_s, s);
        const auto f = probe.load(std::memory_order_acquire);
        // none: no probe; else whether a wait of ours is open.
        const std::optional<bool> ours = f ? std::optional<bool>(f() != 0) : std::nullopt;
        if (!said) stalls.fetch_add(1, std::memory_order_relaxed);
        const std::string ss = std::to_string(s), fs = std::to_string(frame);
        if (ours == false) {
            if (!said)
                log(Level::Info, kTarget,
                    "stall feed: no frame begun for " + ss + " s (frame " + fs +
                        ") and no wait of ours open: not fed (the title's own stall)");
        } else if (mode == Mode::Act && ours == true) {
            if (fed_this < FEED_MOST_S) {
                // The heartbeat of this build of the title, an aligned 8-byte
                // value in its mapped data; the title only stores times there
                // and compares them.
                _InterlockedIncrement64(reinterpret_cast<volatile long long*>(heartbeat_at.load(std::memory_order_relaxed)));
                fed_this += 1;
                fed.fetch_add(1, std::memory_order_relaxed);
                if (!said)
                    log(Level::Warn, kTarget,
                        "stall feed: no frame begun for " + ss + " s (frame " + fs +
                            ") with a wait of ours open: the title's watchdog is fed (at most " +
                            std::to_string(FEED_MOST_S) + " s)");
            } else if (fed_this == FEED_MOST_S) {
                fed_this += 1;
                capped.fetch_add(1, std::memory_order_relaxed);
                log(Level::Warn, kTarget,
                    "stall feed: fed for " + std::to_string(FEED_MOST_S) +
                        " s of this stall; no longer (the watchdog may end the title)");
            }
        } else if (mode == Mode::Act) {
            if (!said_no_probe) {
                said_no_probe = true;
                log(Level::Warn, kTarget,
                    "stall feed: no frame begun for " + ss + " s; no probe of our waits is registered, so nothing is fed");
            }
        } else {
            // As `1` would: at most FEED_MOST_S a stall.
            if (would_this < FEED_MOST_S) {
                would_this += 1;
                would.fetch_add(1, std::memory_order_relaxed);
            }
            if (!said)
                log(Level::Info, kTarget,
                    "stall feed (report): no frame begun for " + ss + " s (frame " + fs + "); a wait of ours open: " +
                        (ours == true ? "yes" : "unknown (no probe)") + "; `1` would feed the watchdog" +
                        (ours ? "" : " only with a probe"));
        }
        said = true;
    }
}

std::string text() {
    return "stalls over " + std::to_string(AFTER_S) + " s seen " + std::to_string(stalls.load()) + ", seconds fed " +
           std::to_string(fed.load()) + ", seconds `1` would feed (report) " + std::to_string(would.load()) +
           ", stalls fed to the cap " + std::to_string(capped.load()) + ", longest stall " +
           std::to_string(longest_s.load()) + " s, probe " + (probe.load() ? "registered" : "not registered");
}

}  // namespace

// Starts the watcher if VICIOUS_FEED_ON_STALL is set, for the title's
// watchdog heartbeat at `heartbeat`.
void stall_feed_start(uintptr_t heartbeat) {
    const auto mode = parse(env_raw("VICIOUS_FEED_ON_STALL").value_or(""));
    if (!mode) return;
    if (heartbeat == 0 || started.exchange(1, std::memory_order_relaxed) != 0) return;
    heartbeat_at.store(heartbeat, std::memory_order_relaxed);
    const bool act = *mode == Mode::Act;
    log(Level::Info, kTarget,
        std::string("stall feed (VICIOUS_FEED_ON_STALL=") + (act ? "1" : "report") + "): after " +
            std::to_string(AFTER_S) + " s with no frame begun and a wait of ours open, " +
            (act ? "the title's watchdog is fed once a second, at most " + std::to_string(FEED_MOST_S) + " s a stall"
                 : std::string("counted and said only")) +
            "; probe of our waits " +
            (probe.load() ? "registered" : "NOT registered (nothing is fed; stalls are still counted)"));
    std::thread(watch, *mode).detach();
}

// The end-of-run summary (nothing when not started).
void stall_feed_at_exit() {
    if (started.load(std::memory_order_relaxed) != 0) log(Level::Info, kTarget, "stall feed: summary: " + text());
}

}  // namespace vicious::hle::guards

// ---- the C exports ----

// Registers `f`: nonzero while a wait of ours is open. The first one stays.
extern "C" void vicious_hle_stall_feed_probe(int32_t (*f)(void)) {
    int32_t (*none)(void) = nullptr;
    vicious::hle::guards::probe.compare_exchange_strong(none, f, std::memory_order_acq_rel);
}

extern "C" void vicious_hle_stall_feed_start(uintptr_t heartbeat) { vicious::hle::guards::stall_feed_start(heartbeat); }
