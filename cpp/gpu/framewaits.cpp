// Where the title's frame stands in the layer, with the card's time summed
// (`VICIOUS_CARD_TIMES`; nothing otherwise): what the frame line cannot say
// when no thread and not the card is at its limit.
//
// The title's frame is a chain of its own threads: its update thread waits
// for its render thread, which waits for its submit thread's present and
// for the card's fence to reach the frame before's value, while the submit
// thread runs the calls it is posted and waits for the flip event before
// each present. The layer answers three of those: how long each call of
// the title's takes (call), how long the wait for a frame event sleeps
// (slept), and how long after the title's signal of a fence the fence has
// its value (signalled, reached), which is what the render thread reads
// from the fence's memory.
//
// The title's own waits are semaphores between its threads, and polls with
// Sleep: a spin with Sleep(0) on the fence's memory where its render thread
// ends a frame, and Sleep(1) loops where a pool has run out (its transient
// pages, its command lists, its job slots). The Sleep calls are counted by
// the place in the title that made them (sleep_begin), with the time of
// the loop around each: how long the render thread stands at the fence, and
// whether a pool runs out in a frame at all.
//
// When in the frame its threads work is told by what they call: the draws
// they record and the submissions they make, by the millisecond since the
// present before (happened). A stretch of the frame with neither is one in
// which the title records nothing and submits nothing.
#include "gpu/common.h"
#include "bridge/gpumem.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <mutex>
#include <tuple>
#include <vector>

namespace {

using namespace vicious::gpu;
constexpr std::string_view TARGET = "vicious_gpu::framewaits";

constexpr size_t CALLS = 6;
constexpr const char* NAMES[CALLS] = {
    "ExecuteCommandLists",    "a queue's Signal",       "a queue's Wait", "the present", "polls of a frame event",
    "blocking waits for a frame event",
};
constexpr uint32_t CALL_EXECUTE = 0, CALL_PRESENT = 3;
constexpr uint32_t THEN_EXECUTE = 1;

bool times() {
    static const bool on = vicious_gpu_cardzones_times() != 0;
    return on;
}

// Nanoseconds since the first look at the clock here.
uint64_t now() {
    static const auto first = std::chrono::steady_clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - first)
                        .count());
}

// The milliseconds after a present that have a count of their own; what
// happens later is counted in the last.
constexpr size_t SLICES = 48;
// Per what happened and per millisecond since the present before: how many
// since the last report.
std::atomic<uint64_t> g_after_present[2][SLICES];
// When the title's last present began, in now()'s nanoseconds.
std::atomic<uint64_t> g_present_at{0};

// Per call since the last report: calls, their microseconds, the longest
// one's.
std::atomic<uint64_t> g_in[CALLS][3];
// Since the last report: waits for a frame event that slept, and their
// microseconds asleep.
std::atomic<uint64_t> g_slept[2];

// Whether this thread is inside a call counted here: a call of the title's
// that another one makes (the extended form of one) counts once.
thread_local bool t_inside = false;

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t seen = a.load(std::memory_order_relaxed);
    while (seen < v && !a.compare_exchange_weak(seen, v, std::memory_order_relaxed)) {
    }
}

// The title's signals of fences that have not reached their value, and per
// fence (its address) since the last report: signals that reached theirs,
// the microseconds from the signal's call to the value, the longest.
struct Pending {
    size_t fence;
    uint64_t value;
    uint64_t since;
};
std::mutex g_fences_lock;
std::vector<Pending> g_pending;
std::vector<std::pair<size_t, std::array<uint64_t, 3>>> g_sums;
// Signals kept at most: a fence that never takes a value signalled (one
// released, or moved only by a list's write into its memory) is dropped
// from the pending ones here.
constexpr size_t PENDING_MOST = 4096;

// The places in the title that call Sleep, at most, and one more that sums
// the calls of any further place (its `at` stays 0).
constexpr size_t PLACES = 256;
// A place in the title that calls Sleep (its offset in the title's image
// plus one; 0: none yet), and since the last report: its calls, their
// nanoseconds asleep, the nanoseconds between one call's return and the
// next from the same place where that was a loop (LOOP_GAP), and the most
// milliseconds it asked for.
struct Place {
    std::atomic<size_t> at{0};
    std::atomic<uint64_t> sums[4];
};
Place g_sleeps[PLACES + 1];

// The sums of the place `key`, which takes a free one the first time.
std::atomic<uint64_t>* place(size_t key) {
    for (size_t i = 0; i < PLACES; i++) {
        Place& p = g_sleeps[i];
        size_t at = p.at.load(std::memory_order_relaxed);
        if (at == 0) {
            size_t expected = 0;
            at = p.at.compare_exchange_strong(expected, key, std::memory_order_relaxed) ? key : expected;
        }
        if (at == key) return p.sums;
    }
    return g_sleeps[PLACES].sums;
}

// Two Sleep calls from one place on one thread are passes of one loop when
// the second comes this soon after the first returned: the title's polls
// test a word and sleep again.
constexpr uint64_t LOOP_GAP_NS = 100'000;

// This thread's last Sleep counted: the place, and when it returned (key 0:
// none); and the one in progress.
thread_local size_t t_last_key = 0;
thread_local uint64_t t_last_returned = 0;
thread_local size_t t_sleep_key = 0;
thread_local uint64_t t_sleep_began = 0;

// The report's line for the title's Sleep calls.
void sleeps(double frames) {
    struct Row {
        size_t at;
        uint64_t s[4];
    };
    std::vector<Row> places;
    for (Place& p : g_sleeps) {
        Row r{p.at.load(std::memory_order_relaxed), {}};
        for (int i = 0; i < 4; i++) r.s[i] = p.sums[i].exchange(0, std::memory_order_relaxed);
        if (r.s[0] > 0) places.push_back(r);
    }
    if (places.empty()) return;
    std::stable_sort(places.begin(), places.end(),
                     [](const Row& a, const Row& b) { return a.s[1] + a.s[2] > b.s[1] + b.s[2]; });
    auto ms = [&](uint64_t ns) { return double(ns) / 1e6 / frames; };
    uint64_t all = 0;
    for (const Row& r : places) all += r.s[1] + r.s[2];
    std::string named;
    for (size_t i = 0; i < places.size() && i < 12; i++) {
        const Row& r = places[i];
        std::string where = r.at == 0   ? std::string("further places")
                            : r.at == 1 ? std::string("below the title's image")
                                        : std::format("+{:#x}", r.at - 1);
        if (!named.empty()) named += "; ";
        named += std::format("{} Sleep({}) {:.1f} calls, {:.3f} ms asleep, {:.3f} ms between the calls of a loop", where,
                             r.s[3], double(r.s[0]) / frames, ms(r.s[1]), ms(r.s[2]));
    }
    logf(Level::Info, TARGET,
         "the title's own Sleep calls (VICIOUS_CARD_TIMES), per frame over {:.0f} frames, by the place in the title's "
         "image that called (the return address; the heaviest of {} places, {:.2f} ms in all of them, threads added "
         "up): {}",
         frames, places.size(), ms(all), named);
}

}  // namespace

extern "C" {

// `what` happens now.
void vicious_gpu_framewaits_happened(uint32_t what) {
    if (!times()) return;
    uint64_t at = g_present_at.load(std::memory_order_relaxed);
    uint64_t t = now();
    uint64_t ms = (t > at ? t - at : 0) / 1'000'000;
    g_after_present[what & 1][std::min<uint64_t>(ms, SLICES - 1)].fetch_add(1, std::memory_order_relaxed);
}

// The title made the call `what` on this thread: timed until the token is
// done.
uint64_t vicious_gpu_framewaits_call(uint32_t what) {
    if (!times()) return 0;
    if (t_inside) return 0;
    t_inside = true;
    if (what == CALL_PRESENT)
        g_present_at.store(now(), std::memory_order_relaxed);
    else if (what == CALL_EXECUTE)
        vicious_gpu_framewaits_happened(THEN_EXECUTE);
    return ((now() + 1) << 3) | what;
}

void vicious_gpu_framewaits_done(uint64_t token) {
    if (token == 0) return;
    t_inside = false;
    uint32_t what = uint32_t(token & 7);
    uint64_t since = (token >> 3) - 1;
    uint64_t t = now();
    uint64_t us = (t > since ? t - since : 0) / 1000;
    auto& sum = g_in[what];
    sum[0].fetch_add(1, std::memory_order_relaxed);
    sum[1].fetch_add(us, std::memory_order_relaxed);
    fetch_max(sum[2], us);
}

// A wait for a frame event slept `us` microseconds.
void vicious_gpu_framewaits_slept(uint64_t us) {
    if (us > 0 && times()) {
        g_slept[0].fetch_add(1, std::memory_order_relaxed);
        g_slept[1].fetch_add(us, std::memory_order_relaxed);
    }
}

// The title called a queue's Signal of `fence` to `value`.
void vicious_gpu_framewaits_signalled(size_t fence, uint64_t value) {
    if (!times()) return;
    std::lock_guard hold(g_fences_lock);
    if (g_pending.size() >= PENDING_MOST) g_pending.clear();
    g_pending.push_back({fence, value, now()});
}

// `fence` has taken `value`: the title's signals of it up to there have
// what they asked for.
void vicious_gpu_framewaits_reached(size_t fence, uint64_t value) {
    if (!times()) return;
    std::lock_guard hold(g_fences_lock);
    uint64_t t = now();
    std::erase_if(g_pending, [&](const Pending& p) {
        if (p.fence != fence || p.value > value) return false;
        uint64_t us = (t > p.since ? t - p.since : 0) / 1000;
        auto it = std::find_if(g_sums.begin(), g_sums.end(), [&](const auto& s) { return s.first == fence; });
        if (it == g_sums.end()) {
            g_sums.push_back({fence, {0, 0, 0}});
            it = g_sums.end() - 1;
        }
        auto& sum = it->second;
        sum[0] += 1;
        sum[1] += us;
        sum[2] = std::max(sum[2], us);
        return true;
    });
}

// The title calls Sleep from `at` (the return address's offset in its
// image; 0: from below it): 1 when the call is timed (end it with
// vicious_gpu_framewaits_sleep_end), 0 when not.
uint64_t vicious_gpu_framewaits_sleep_begin(size_t at) {
    if (!times()) return 0;
    size_t key = at + 1;
    std::atomic<uint64_t>* sums = place(key);
    uint64_t began = now();
    if (t_last_key == key) {
        uint64_t gap = began > t_last_returned ? began - t_last_returned : 0;
        if (gap < LOOP_GAP_NS) sums[2].fetch_add(gap, std::memory_order_relaxed);
    }
    t_sleep_key = key;
    t_sleep_began = began;
    return 1;
}

void vicious_gpu_framewaits_sleep_end(uint64_t token, uint32_t ms) {
    if (token == 0) return;
    std::atomic<uint64_t>* sums = place(t_sleep_key);
    uint64_t returned = now();
    sums[0].fetch_add(1, std::memory_order_relaxed);
    sums[1].fetch_add(returned > t_sleep_began ? returned - t_sleep_began : 0, std::memory_order_relaxed);
    fetch_max(sums[3], ms);
    t_last_key = t_sleep_key;
    t_last_returned = returned;
}

// Behind the report of the card's time: the sums here since the last
// report, `frames` being the frames of that time.
void vicious_gpu_framewaits_report(double frames) {
    sleeps(frames);
    // A frame's count in each millisecond, as far as the last that has one.
    auto by_ms = [&](uint32_t what, int decimals) {
        std::vector<uint64_t> counts;
        for (auto& c : g_after_present[what]) counts.push_back(c.exchange(0, std::memory_order_relaxed));
        while (!counts.empty() && counts.back() == 0) counts.pop_back();
        std::string text;
        for (uint64_t n : counts) {
            if (!text.empty()) text += ' ';
            text += decimals == 0 ? std::format("{:.0f}", double(n) / frames) : std::format("{:.1f}", double(n) / frames);
        }
        return text;
    };
    std::string draws = by_ms(0, 0), executes = by_ms(1, 1);
    if (!draws.empty())
        logf(Level::Info, TARGET,
             "the title's frame by the millisecond after its present (VICIOUS_CARD_TIMES), per frame over {:.0f} "
             "frames, from the first millisecond on (the {}th has all that came later): draws and dispatches "
             "recorded: {}; ExecuteCommandLists begun: {}",
             frames, SLICES, draws, executes);
    std::string calls;
    for (size_t i = 0; i < CALLS; i++) {
        uint64_t n = g_in[i][0].exchange(0, std::memory_order_relaxed);
        uint64_t us = g_in[i][1].exchange(0, std::memory_order_relaxed);
        uint64_t longest = g_in[i][2].exchange(0, std::memory_order_relaxed);
        if (n == 0) continue;
        if (!calls.empty()) calls += "; ";
        calls += std::format("{} {:.2f} ({:.1f}, {:.2f})", NAMES[i], double(us) / 1e3 / frames, double(n) / frames,
                             double(longest) / 1e3);
    }
    uint64_t slept = g_slept[0].exchange(0, std::memory_order_relaxed);
    uint64_t slept_us = g_slept[1].exchange(0, std::memory_order_relaxed);
    std::vector<std::pair<size_t, std::array<uint64_t, 3>>> sums;
    {
        std::lock_guard hold(g_fences_lock);
        sums.swap(g_sums);
    }
    std::stable_sort(sums.begin(), sums.end(), [](const auto& a, const auto& b) { return a.second[0] > b.second[0]; });
    std::string fences;
    for (const auto& [fence, s] : sums) {
        if (!fences.empty()) fences += "; ";
        fences += std::format("{:#x} {:.1f} a frame, {:.2f} ms on average, {:.2f} at most", fence, double(s[0]) / frames,
                              double(s[1]) / 1e3 / double(std::max<uint64_t>(s[0], 1)), double(s[2]) / 1e3);
    }
    if (calls.empty() && fences.empty()) return;
    logf(Level::Info, TARGET,
         "the title's frame in the layer (VICIOUS_CARD_TIMES), per frame over {:.0f} frames: its calls as ms inside "
         "(calls a frame, the longest in ms): {}; of the waits for a frame event {:.1f} a frame slept, {:.2f} ms; from "
         "the title's signal of a fence to the fence's value: {}",
         frames, calls, double(slept) / frames, double(slept_us) / 1e3 / frames,
         fences.empty() ? std::string("none signalled") : fences);
}

}  // extern "C"
