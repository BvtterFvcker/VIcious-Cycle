// `VICIOUS_CARD_WAIT` (`1` by default): the release build's waits for the
// card (a synchronous submission's wait, the host's `wait_card`).
//
// - `0`: one wait with no end.
// - `report`: the same wait, timed; a line once a minute (when there were
//   any) counts the waits over 100 ms, 1 s and 5 s and names the longest.
// - `1` (or unset): timed as `report`, and waited in 1 s slices: after each, a removed
//   device ends the wait (the caller's removal path, or the host's `fail`);
//   past `VICIOUS_CARD_WAIT_BOUND_S` seconds (30 by default, the title's
//   watchdog time; 0: no bound) the wait is said with what it waited for and
//   the run ends through the host's `fail`.
//
// Off, nothing is timed: the mode is read once and kept.
#include <windows.h>

#include <d3d12.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <format>
#include <optional>
#include <string>

#include "bridge/gpumem.h"
#include "bridge/gpustall.h"
#include "gpu/host/sidecar.h"

namespace vicious::gpu::host::cardwait {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

std::string trimmed(std::string_view v) {
    const size_t from = v.find_first_not_of(" \t\r\n");
    if (from == std::string_view::npos) return {};
    return std::string(v.substr(from, v.find_last_not_of(" \t\r\n") - from + 1));
}

// `VICIOUS_CARD_WAIT_BOUND_S`: the longest a wait may take under `1` (in
// seconds; none for 0).
std::optional<uint64_t> bound() {
    static const uint64_t BOUND = [] {
        if (!env_set("VICIOUS_CARD_WAIT_BOUND_S")) return uint64_t(30);
        const std::string v = trimmed(env("VICIOUS_CARD_WAIT_BOUND_S"));
        // A u64: an optional '+', digits only.
        std::string_view digits = v;
        if (!digits.empty() && digits.front() == '+') digits.remove_prefix(1);
        uint64_t s = 0;
        const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), s);
        if (digits.empty() || ec != std::errc() || end != digits.data() + digits.size()) return uint64_t(30);
        return s;
    }();
    if (BOUND == 0) return std::nullopt;
    return BOUND;
}

// Waits over 100 ms, over 1 s, over 5 s; the longest (us) since the last
// line; the last line's time (ms since `epoch`).
std::atomic<uint64_t> OVER[3];
std::atomic<uint64_t> LONGEST_US{0};
std::atomic<uint64_t> LINE_MS{0};
// Waits timed, and the longest (us), over the whole run.
std::atomic<uint64_t> WAITS{0};
std::atomic<uint64_t> LONGEST_RUN_US{0};

void fetch_max(std::atomic<uint64_t>& a, uint64_t n) {
    uint64_t now = a.load(RELAXED);
    while (now < n && !a.compare_exchange_weak(now, n, RELAXED)) {
    }
}

// The end-of-run line (the stall module's exit summaries): the run's waits
// and the longest, and the counts since the last minute's line.
void at_exit(void*) {
    logf(Level::Info, TARGET,
         "card waits (VICIOUS_CARD_WAIT): summary at exit: {} waits timed, the longest {:.1f} ms; since the last "
         "minute's line {} over 100 ms, {} over 1 s, {} over 5 s",
         WAITS.load(RELAXED), double(LONGEST_RUN_US.load(RELAXED)) / 1e3, OVER[0].load(RELAXED),
         OVER[1].load(RELAXED), OVER[2].load(RELAXED));
}

std::chrono::steady_clock::time_point epoch() {
    static const auto AT = std::chrono::steady_clock::now();
    return AT;
}

uint64_t elapsed_us(std::chrono::steady_clock::time_point since) {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - since).count());
}

// The wait in 1 s slices, with the removed-device check and the bound.
Ended sliced(HANDLE event, std::string_view what, std::chrono::steady_clock::time_point started) {
    for (;;) {
        // An event of ours.
        if (WaitForSingleObject(event, 1000) != WAIT_TIMEOUT) return Ended::Set;
        // A plain query.
        if (vicious_gpu_host_present() != 0) {
            auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
            if (device && FAILED(device->GetDeviceRemovedReason())) {
                logf(Level::Error, TARGET, "card wait: the host device was removed while waiting what={} ms={}",
                     debug_str(what), elapsed_us(started) / 1000);
                return Ended::Removed;
            }
        }
        if (const std::optional<uint64_t> b = bound(); b && elapsed_us(started) >= *b * 1'000'000) {
            const uint64_t secs = elapsed_us(started) / 1'000'000;
            // Who waits for whom, and every thread's stack, before the end.
            const std::string why =
                std::format("card wait: {} at its bound ({} s, VICIOUS_CARD_WAIT_BOUND_S)", what, secs);
            vicious_gpu_stall_stacks_now(reinterpret_cast<const uint8_t*>(why.data()), why.size());
            fail(std::format("card wait: {} not ended after {} s (VICIOUS_CARD_WAIT_BOUND_S); host submissions "
                             "started {}, finished {}",
                             what, elapsed_us(started) / 1'000'000, vicious_gpu_started(),
                             vicious_gpu_finished()));
        }
    }
}

// Counts a wait of `us`, and says the minute's line when it is due.
void count(std::string_view what, uint64_t us) {
    WAITS.fetch_add(1, RELAXED);
    fetch_max(LONGEST_RUN_US, us);
    if (us > 100'000) {
        OVER[0].fetch_add(1, RELAXED);
        if (us > 1'000'000) {
            OVER[1].fetch_add(1, RELAXED);
            logf(Level::Warn, TARGET, "card wait: over 1 s what={} ms={}", debug_str(what), us / 1000);
        }
        if (us > 5'000'000) OVER[2].fetch_add(1, RELAXED);
    }
    fetch_max(LONGEST_US, us);
    const uint64_t now = elapsed_us(epoch()) / 1000;
    uint64_t last = LINE_MS.load(RELAXED);
    if (now - std::min(now, last) >= 60'000 && LINE_MS.compare_exchange_strong(last, now, RELAXED)) {
        uint64_t over[3];
        for (size_t i = 0; i < 3; i++) over[i] = OVER[i].exchange(0, RELAXED);
        const uint64_t longest = LONGEST_US.exchange(0, RELAXED);
        logf(Level::Info, TARGET,
             "card waits (VICIOUS_CARD_WAIT) over the last minute: {} over 100 ms, {} over 1 s, {} over 5 s; the "
             "longest {:.1f} ms",
             over[0], over[1], over[2], double(longest) / 1e3);
    }
}

}  // namespace

// The switch's value: 0 off, 1 `report`, 2 `1`.
uint8_t mode() {
    static const uint8_t MODE = [] {
        const std::string v = trimmed(env("VICIOUS_CARD_WAIT"));
        uint8_t m = 0;
        if (v.empty())
            m = 2;
        else if (v == "0")
            m = 0;
        else if (v == "report")
            m = 1;
        else if (v == "1")
            m = 2;
        else
            logf(Level::Warn, TARGET, "VICIOUS_CARD_WAIT: report or 1; anything else is off value={}", debug_str(v));
        if (m != 0) {
            const std::optional<uint64_t> b = bound();
            logf(Level::Info, TARGET, "card waits: timed{} mode={} bound_s={}",
                 m == 2 ? ", in 1 s slices with a removed-device check and a bound" : " (report only)", debug_str(v),
                 b ? *b : 0);
            vicious_gpu_stall_on_exit(&at_exit, nullptr);
        }
        return m;
    }();
    return MODE;
}

// Waits for `event` (set by the card at a fence value) as the switch says;
// `what` names the wait in lines. Only called with the switch on.
Ended wait(void* event, std::string_view what) {
    const auto started = std::chrono::steady_clock::now();
    Ended ended = Ended::Set;
    if (mode() == 2) {
        ended = sliced(static_cast<HANDLE>(event), what, started);
    } else {
        // An event of ours.
        WaitForSingleObject(static_cast<HANDLE>(event), INFINITE);
    }
    count(what, elapsed_us(started));
    return ended;
}

}  // namespace vicious::gpu::host::cardwait

using namespace vicious::gpu::host;

