// VICIOUS_FRAME_AHEAD = report | verify | 1 (unset or 0: off, nothing here
// runs and no hook is placed): the title's render thread goes on into its
// next frame before the card and the landing have finished the frame before,
// as a PC game runs one frame ahead of its card.
//
// What the title waits on: at the end of render frame N, its
// Frame_WaitPrevFrameFence (0x142474740) stores frame N's tagged present
// fence value in a 2-slot ring (0x1475ddb60) and waits for the older one,
// frame N-1's, through Gfx_FenceWaitTagged (call at 0x1424747aa), which
// spins on the fence's memory. The value is signalled by the submit thread
// after the present; in this layer that signal goes into the line behind the
// flights before it (the host's late_signal) and the fence is set when the
// relay has LANDED them (card done, shaders' writes merged into title
// memory, read-backs copied): "done".
//
// The release point ("strict"): the signal of the value is in the line, and
// no flight ahead of it still has anything to land in title memory (no
// declared shader writes, card compare, card-copy ranges, texture or buffer
// read-backs; the host's ahead_strict). From there on the title cannot see
// anything of frame N-1 that is not yet in its memory: the fence itself is
// NOT told early (it is still set at landing), so every other reader of the
// present fence (the drain, the synchronous read-back wait, the wait-all,
// the hang watchdog's polls, the command-chunk reuse) still sees the card's
// real completion. What may still run on the card are flights with nothing
// to land: their reads of copies in the card's memory are protected by a
// queue wait put before the first copy-queue send and the first send on the
// other host queue after a release (the host's copy_send / behind_copies); a
// GPU-side wait, the CPU does not wait.
//
// - report: nothing changes. Per armed frame end (the render thread's own,
//   not the drain's): the wait, the time it still held the thread after the
//   release point (and after the looser point "signal in the line" that the
//   donor layer used), frames that would have been released, how many frames
//   would be unlanded and unpresented then, the copies the barrier would
//   hold.
// - verify: as report; the release decision is made (depth 1) and the
//   must-be-zero counters are kept as if it had been taken, the old wait
//   still acts.
// - 1: the frame-end wait returns at the release point, at most one frame
//   released and not landed (depth 1); with the frame before still unlanded
//   it waits as before. A must-be-zero counter going up puts the rest of the
//   run back on the old wait (one error line).
//
// Must-be-zero (verify, 1): ahead_copy_over_unread (a copy-queue send after
// a release, with the released frame's card work unfinished and no barrier
// in front of it), ahead_landing_after_release (a flight ahead of the
// released value landed something in title memory after the release),
// ahead_marker_out_of_order (a present's low-latency frame number not above
// the last while a frame is released), ahead_over_depth (a release with
// another released frame unlanded), ahead_fence_moved_outside_landing (the
// present fence's value moved by anything but our landing or our direct
// set: the one assumption that keeps the title's other fence readers safe).
#include "gpu/queue/queue.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <format>
#include <limits>
#include <mutex>
#include <utility>

#include "bridge/gpustall.h"

namespace vicious::gpu::queue::ahead {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;
constexpr uint64_t NONE = std::numeric_limits<uint64_t>::max();

std::atomic<uint8_t> SWITCH{0};

const char* name(uint8_t m) {
    static const char* const NAMES[] = {"off", "report", "verify", "1"};
    return NAMES[std::min<uint8_t>(m, 3)];
}

std::atomic<bool> FALLBACK{false};

// 1, and no hazard seen.
bool live() {
    return mode() == ONE && !FALLBACK.load(RELAXED);
}

uint64_t saturating_sub(uint64_t a, uint64_t b) {
    return a > b ? a - b : 0;
}

void fetch_max(std::atomic<uint64_t>& a, uint64_t n) {
    uint64_t now = a.load(RELAXED);
    while (now < n && !a.compare_exchange_weak(now, n, RELAXED)) {
    }
}

// ---- the title's image (the build the hooks checked) ----

// The 2-slot ring of tagged values, its wait index (tail) and write index
// (head), u32 each.
constexpr size_t RING = 0x075d'db60;
constexpr size_t RING_TAIL = 0x075d'db74;
constexpr size_t RING_HEAD = 0x075d'db78;
// Where the title keeps its present fence's ID3D12Fence* (fence object
// 0x1475e0e98, id 0, +0x10).
constexpr size_t PRESENT_FENCE_GLOBAL = 0x075e'0ea8;

std::atomic<size_t> IMAGE{0};
// The title's present fence (our fence object), once a frame end read it.
std::atomic<size_t> PRESENT{0};
// Whether the frame-end pair of hooks is in place (1 refuses without it).
std::atomic<bool> FRAME_END_HOOKED{false};

size_t present() {
    return PRESENT.load(RELAXED);
}

// The present fence's value now (none: not known yet).
std::optional<uint64_t> present_value() {
    const size_t p = present();
    if (p == 0) return std::nullopt;
    return vicious_gpu_fence_value(reinterpret_cast<const void*>(p));
}

// ---- time and counters ----

// Nanoseconds since the first asked, 1 at least (0 stands for "none").
uint64_t now_ns() {
    static const auto epoch = std::chrono::steady_clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - epoch)
                        .count()) +
           1;
}

constexpr size_t ENDS = 0;  // armed frame-end waits returned
constexpr size_t WAIT_NS = 1;
constexpr size_t RELEASES = 2;  // released early (1) or would have been
constexpr size_t HOLD_NS = 3;   // of the waits: after the release point
constexpr size_t LOOSE_N = 4;
constexpr size_t LOOSE_NS = 5;
constexpr size_t UNLANDED_SUM = 6;
constexpr size_t UNLANDED_MAX = 7;
constexpr size_t UNPRESENTED_SUM = 8;
constexpr size_t UNPRESENTED_MAX = 9;
constexpr size_t FULL = 10;       // release point reached with the frame before unlanded
constexpr size_t CARD_BUSY = 11;  // released with its card work unfinished
constexpr size_t COPY_BARRIERS = 12;
constexpr size_t COPY_HELD = 13;
constexpr size_t QUEUE_BARRIERS = 14;
constexpr size_t QUEUE_HELD = 15;
constexpr size_t OTHER_WAITS = 16;
constexpr size_t OTHER_POLLS = 17;
constexpr size_t OTHER_WHILE_AHEAD = 18;
constexpr size_t OOO_OTHER = 19;
constexpr size_t GAVE_UP = 20;  // live: 2 s without the release point, the old wait
constexpr size_t Z_COPY = 21;
constexpr size_t Z_LANDING = 22;
constexpr size_t Z_MARKER = 23;
constexpr size_t Z_DEPTH = 24;
constexpr size_t Z_FENCE = 25;
constexpr size_t SAVED_N = 26;   // releases whose frame landed since
constexpr size_t SAVED_NS = 27;  // from the release to that landing
constexpr size_t COUNT = 28;

using Counters = std::atomic<uint64_t>[COUNT];
Counters PERIOD;
Counters TOTAL;

void add(size_t i, uint64_t n) {
    PERIOD[i].fetch_add(n, RELAXED);
    TOTAL[i].fetch_add(n, RELAXED);
}

void most(size_t i, uint64_t n) {
    fetch_max(PERIOD[i], n);
    fetch_max(TOTAL[i], n);
}

// A must-be-zero counter went up.
void hazard(size_t i, const std::string& what) {
    add(i, 1);
    if (mode() == ONE) {
        if (!FALLBACK.exchange(true, RELAXED))
            logf(Level::Error, TARGET,
                 "frame ahead (VICIOUS_FRAME_AHEAD=1): HAZARD: {}; from here on the frame-end wait waits for the "
                 "landing, as without the switch",
                 what);
    } else if (mode() == VERIFY && TOTAL[i].load(RELAXED) <= 8) {
        logf(Level::Warn, TARGET, "frame ahead (VICIOUS_FRAME_AHEAD={}): must be zero: {}", name(mode()), what);
    }
}

// ---- the run's state ----

// One present-fence value (a frame's).
struct Rec {
    uint64_t value = 0;
    // When its signal went into the line (0: not seen), and each host
    // queue's fence value signalled by then (what the card must finish).
    uint64_t pushed = 0;
    std::array<uint64_t, 2> targets{};
    // When the armed frame-end wait for it began, when the release point was
    // reached (0: not while it waited), when the wait returned.
    uint64_t armed = 0;
    uint64_t strict = 0;
    uint64_t returned = 0;
    // Released (1) or would have been (report, verify).
    bool released = false;
};

struct State {
    std::deque<Rec> recs;
    // Per release this period: the microseconds the wait held after it.
    std::vector<uint32_t> holds;
    uint64_t last_line = 0;
    uint64_t presented_at_line = 0;

    Rec& rec(uint64_t value) {
        for (Rec& r : recs)
            if (r.value == value) return r;
        recs.push_back(Rec{value});
        while (recs.size() > 64) recs.pop_front();
        return recs.back();
    }
};

std::mutex STATE_LOCK;
State STATE;

template <typename F>
auto with(F f) {
    std::lock_guard g(STATE_LOCK);
    return f(STATE);
}

// The frame released (or, report / verify, that would have been) and not
// known to have landed yet (0: none), and its host queues' targets.
std::atomic<uint64_t> RELEASED{0};
std::atomic<uint64_t> RELEASED_TARGETS[2];
// When the last release was made (ns, 0 once its landing was counted).
std::atomic<uint64_t> RELEASED_AT{0};
// queue::presented() at the first armed frame end.
std::atomic<uint64_t> PRESENTED_BASE{NONE};
// The release whose copy-queue barrier is in place, and per host queue the
// release whose barrier on that queue is (in-order queues: one each).
std::atomic<uint64_t> COPY_BARRIER_FOR{0};
std::atomic<uint64_t> QUEUE_BARRIER_FOR[2];
// Presents since the last release (frame numbers checked while it is small).
std::atomic<uint64_t> PRESENTS_SINCE{NONE};
// The last low-latency frame number a present carried.
std::atomic<uint64_t> LAST_NUMBER{0};
// Armed frame ends begun (for the unpresented count).
std::atomic<uint64_t> FRAME_ENDS{0};
// The present fence's highest value set by our landing or direct set.
std::atomic<uint64_t> LANDED{0};
std::atomic<bool> LANDED_KNOWN{false};

// The released frame, if it has not landed.
std::optional<std::pair<uint64_t, std::array<uint64_t, 2>>> outstanding() {
    uint64_t v = RELEASED.load(RELAXED);
    if (v == 0) return std::nullopt;
    const std::optional<uint64_t> now = present_value();
    if (now && reached(*now, v)) {
        RELEASED.compare_exchange_strong(v, 0, RELAXED);
        return std::nullopt;
    }
    return std::pair{v, std::array<uint64_t, 2>{RELEASED_TARGETS[0].load(RELAXED), RELEASED_TARGETS[1].load(RELAXED)}};
}

// Wakes the frame-end wait of 1 (a landing, a signal, a direct set).
std::mutex WAKE_LOCK;
uint64_t WAKE_GENERATION = 0;
std::condition_variable WAKE_CV;

void wake() {
    if (mode() != ONE) return;
    {
        std::lock_guard g(WAKE_LOCK);
        WAKE_GENERATION++;
    }
    WAKE_CV.notify_all();
}

// The values the armed frame end on this thread waits for.
thread_local std::array<uint64_t, 2> ARMED{NONE, NONE};
// This thread is in the title's wait called from our frame-end hook.
thread_local bool IN_OURS = false;

bool armed_for(uint64_t value) {
    return ARMED[0] == value || ARMED[1] == value;
}

// ---- lines ----

void line(Counters& c, uint64_t frames, std::vector<uint32_t>& holds, bool total) {
    uint64_t v[COUNT];
    for (size_t i = 0; i < COUNT; i++) v[i] = total ? c[i].load(RELAXED) : c[i].exchange(0, RELAXED);
    const uint8_t m = mode();
    const auto per = [](uint64_t n, uint64_t d) { return d == 0 ? 0.0 : double(n) / double(d); };
    std::sort(holds.begin(), holds.end());
    const uint32_t p90 = holds.empty() ? 0 : holds[std::min(holds.size() * 9 / 10, holds.size() - 1)];
    const uint32_t max = holds.empty() ? 0 : holds.back();
    const char* what = m == ONE ? "released early" : "would be released";
    const std::string zero =
        m == REPORT ? std::string()
                    : std::format("; must be zero: ahead_copy_over_unread={} ahead_landing_after_release={} "
                                  "ahead_marker_out_of_order={} ahead_over_depth={} "
                                  "ahead_fence_moved_outside_landing={}",
                                  v[Z_COPY], v[Z_LANDING], v[Z_MARKER], v[Z_DEPTH], v[Z_FENCE]);
    logf(Level::Info, TARGET,
         "frame ahead (VICIOUS_FRAME_AHEAD={}){}: presents={} frame_end_waits={} wait_mean_ms={:.2f} {}={} "
         "hold_after_release_mean_ms={:.2f} p90_ms={:.2f} max_ms={:.2f} hold_ms_a_frame={:.2f}; looser point (signal in "
         "the line): hold_mean_ms={:.2f} hold_ms_a_frame={:.2f}; release_to_landing_mean_ms={:.2f}; release point with "
         "the frame before unlanded={} released_card_busy={} unlanded_at_release_mean={:.2f} max={} "
         "unpresented_at_release_mean={:.2f} max={}; copy_barriers={} copy_barriers_holding={} queue_barriers={} "
         "queue_barriers_holding={}; title's other present-fence waits={} polls={} of them while a frame is "
         "released={}; out_of_order_presents_not_ahead={} gave_up_2s={}{}{}",
         name(m), total ? " summary at exit" : " last 5 s", frames, v[ENDS], per(v[WAIT_NS], v[ENDS]) / 1e6, what,
         v[RELEASES], per(v[HOLD_NS], v[RELEASES]) / 1e6, double(p90) / 1e3, double(max) / 1e3,
         per(v[HOLD_NS], frames) / 1e6, per(v[LOOSE_NS], v[LOOSE_N]) / 1e6, per(v[LOOSE_NS], frames) / 1e6,
         per(v[SAVED_NS], v[SAVED_N]) / 1e6, v[FULL], v[CARD_BUSY], per(v[UNLANDED_SUM], v[RELEASES]),
         v[UNLANDED_MAX], per(v[UNPRESENTED_SUM], v[RELEASES]), v[UNPRESENTED_MAX], v[COPY_BARRIERS], v[COPY_HELD],
         v[QUEUE_BARRIERS], v[QUEUE_HELD], v[OTHER_WAITS], v[OTHER_POLLS], v[OTHER_WHILE_AHEAD], v[OOO_OTHER],
         v[GAVE_UP], zero, FALLBACK.load(RELAXED) ? " (fallen back to the old wait)" : "");
}

// The present fence's value must never be ahead of what our landing set.
void check_fence() {
    if (!LANDED_KNOWN.load(RELAXED) || mode() == REPORT) return;
    const std::optional<uint64_t> now = present_value();
    const uint64_t landed_then = LANDED.load(RELAXED);
    if (!now) return;
    if (*now != landed_then && !reached(landed_then, *now)) {
        // Moved again by our landing meanwhile?
        const uint64_t landed = LANDED.load(RELAXED);
        if (*now != landed && !reached(landed, *now)) {
            hazard(Z_FENCE,
                   std::format("the present fence holds {:#x}, ahead of the {:#x} our landing set", *now, landed));
            LANDED.store(*now, RELAXED);
        }
    }
}

// Whether `value`'s frame is at the release point now; if so (depth 1
// allowing) it is released (`take`: 1, the caller returns) or recorded as
// would-be (report / verify, the counters as if).
bool try_release(uint64_t value, bool take) {
    const size_t fence = present();
    if (fence == 0) return false;
    if (vicious_gpu_host_ahead_strict(fence, value) != 1) return false;
    // Depth 1: another released frame unlanded waits.
    if (const auto other = outstanding(); other && other->first != value) {
        add(FULL, 1);
        return false;
    }
    uint64_t completed[2] = {};
    vicious_gpu_host_ahead_completed(completed);
    const uint64_t now = now_ns();
    const auto released = with([&](State& s) -> std::optional<std::pair<std::array<uint64_t, 2>, uint64_t>> {
        Rec& r = s.rec(value);
        // (Its signal not seen with the present fence known: no targets for
        // the barriers, so not released.)
        if (r.released || r.armed == 0 || r.returned != 0 || r.pushed == 0) return std::nullopt;
        r.released = true;
        r.strict = now;
        const std::array<uint64_t, 2> targets = r.targets;
        uint64_t unlanded = 0;
        for (const Rec& x : s.recs) {
            if (x.pushed == 0) continue;
            const std::optional<uint64_t> p = present_value();
            if (p && !reached(*p, x.value)) unlanded++;
        }
        return std::pair{targets, unlanded};
    });
    if (!released) return false;
    const auto [targets, unlanded] = *released;
    // The render thread's frame ends (this one counted) against the presents
    // made since the first armed one: the frames it has finished that are not
    // on the screen yet, as it goes on into the next.
    const uint64_t presented_now = presented();
    const uint64_t unpresented = saturating_sub(
        FRAME_ENDS.load(RELAXED),
        saturating_sub(presented_now, std::min(PRESENTED_BASE.load(RELAXED), presented_now)));
    add(UNPRESENTED_SUM, unpresented);
    most(UNPRESENTED_MAX, unpresented);
    add(RELEASES, 1);
    add(UNLANDED_SUM, unlanded);
    most(UNLANDED_MAX, unlanded);
    if (completed[0] < targets[0] || completed[1] < targets[1]) add(CARD_BUSY, 1);
    if (const auto other = outstanding(); other && other->first != value)
        hazard(Z_DEPTH,
               std::format("frame value {:#x} released with {:#x} released and not landed", value, other->first));
    for (size_t i = 0; i < 2; i++) RELEASED_TARGETS[i].store(targets[i], RELAXED);
    RELEASED.store(value, RELAXED);
    RELEASED_AT.store(now, RELAXED);
    PRESENTS_SINCE.store(0, RELAXED);
    return take;
}

// (report / verify) The newest armed wait that has not returned: whether it
// is at the release point now; records the would-release.
void evaluate() {
    if (mode() == ONE) return;
    const std::optional<uint64_t> pending = with([](State& s) -> std::optional<uint64_t> {
        for (auto r = s.recs.rbegin(); r != s.recs.rend(); ++r)
            if (r->armed != 0 && r->returned == 0 && !r->released) return r->value;
        return std::nullopt;
    });
    if (pending) try_release(*pending, false);
}

void at_exit(void*) {
    exit_summary();
}

}  // namespace

uint8_t mode() {
    const uint8_t v = SWITCH.load(RELAXED);
    if (v != 0) return uint8_t(v - 1);
    std::string raw = env("VICIOUS_FRAME_AHEAD");
    const size_t from = raw.find_first_not_of(" \t\r\n");
    raw = from == std::string::npos ? std::string() : raw.substr(from, raw.find_last_not_of(" \t\r\n") - from + 1);
    uint8_t m = OFF;
    if (raw.empty() || raw == "0" || raw == "off")
        m = OFF;
    else if (raw == "report")
        m = REPORT;
    else if (raw == "verify")
        m = VERIFY;
    else if (raw == "1")
        m = ONE;
    else
        logf(Level::Warn, TARGET, "frame ahead (VICIOUS_FRAME_AHEAD): `{}` is not report, verify or 1; off", raw);
    SWITCH.store(uint8_t(m + 1), RELAXED);
    if (m != OFF) {
        static std::once_flag once;
        std::call_once(once, [m] {
            vicious_gpu_stall_on_exit(&at_exit, nullptr);
            logf(Level::Info, TARGET, "frame ahead (VICIOUS_FRAME_AHEAD={}): {}", name(m),
                 m == REPORT   ? "measuring only; the title's frame-end wait is unchanged"
                 : m == VERIFY ? "release decided and checked; the title's frame-end wait still acts"
                               : "the frame-end wait returns at the release point, one frame ahead at most");
        });
    }
    return m;
}

// The hooks are placed in the image mapped at `base` (a build whose bytes
// were checked at every place used here).
void image(size_t base) {
    IMAGE.store(base, RELAXED);
}

// What the hooks made of the frame-end pair (the call of the wait replaced
// and its one armed caller redirected).
void frame_end_hooked(bool placed) {
    FRAME_END_HOOKED.store(placed, RELAXED);
    if (!placed && mode() == ONE)
        logf(Level::Warn, TARGET,
             "frame ahead (VICIOUS_FRAME_AHEAD=1): the frame-end wait is not hooked; nothing is released");
}

// ---- from the hooks (cpp\app\hooks.cpp) ----

// Frame_RenderEndOfFrame calls Frame_WaitPrevFrameFence(param) (the one call
// that is armed; the drain's is not): the values it will wait for.
void armed(uint64_t param) {
    if (!on()) return;
    const size_t base = IMAGE.load(RELAXED);
    if (base == 0) return;
    // Words of the title's data in its image (the build checked), read as
    // its own function is about to read them, on its render thread.
    const uint32_t head = *reinterpret_cast<const volatile uint32_t*>(base + RING_HEAD);
    const uint32_t tail = *reinterpret_cast<const volatile uint32_t*>(base + RING_TAIL);
    const uint64_t slot0 = *reinterpret_cast<const volatile uint64_t*>(base + RING);
    const uint64_t slot1 = *reinterpret_cast<const volatile uint64_t*>(base + RING + 8);
    const size_t fence = *reinterpret_cast<const volatile size_t*>(base + PRESENT_FENCE_GLOBAL);
    if (fence != 0 && PRESENT.exchange(fence, RELAXED) != fence && !LANDED_KNOWN.exchange(true, RELAXED))
        LANDED.store(vicious_gpu_fence_value(reinterpret_cast<const void*>(fence)), RELAXED);
    std::array<uint64_t, 2> waits = ring_waits(head, tail, {slot0, slot1}, param);
    for (uint64_t& w : waits)
        if (w >> 56 != 0) w = NONE;
    ARMED = waits;
    if (FRAME_ENDS.fetch_add(1, RELAXED) == 0) PRESENTED_BASE.store(presented(), RELAXED);
    const uint64_t now = now_ns();
    with([&](State& s) {
        for (uint64_t w : waits) {
            if (w == NONE) continue;
            Rec& r = s.rec(w);
            if (r.armed == 0) r.armed = now;
        }
    });
    evaluate();
}

// The title's frame-end wait for `value` is about to run (in place of its
// call): whether it is met now without the title's wait (1 at the release
// point; the caller then does not call it). Otherwise the caller calls the
// title's wait, between our_wait(true) and (false).
bool frame_end(uint64_t value) {
    if (!on()) return false;
    if (value == NONE || !armed_for(value)) return false;
    check_fence();
    if (!live() || !FRAME_END_HOOKED.load(RELAXED)) return false;
    // 1: wait here, for the release point or for the landing.
    const auto began = std::chrono::steady_clock::now();
    for (;;) {
        uint64_t generation;
        {
            std::lock_guard g(WAKE_LOCK);
            generation = WAKE_GENERATION;
        }
        const std::optional<uint64_t> now = present_value();
        if (!now || reached(*now, value)) return false;
        if (try_release(value, true)) return true;
        if (std::chrono::steady_clock::now() - began >= std::chrono::seconds(2)) {
            add(GAVE_UP, 1);
            return false;
        }
        std::unique_lock lock(WAKE_LOCK);
        if (WAKE_GENERATION == generation) WAKE_CV.wait_for(lock, std::chrono::milliseconds(1));
    }
}

// Around the title's own wait called from the frame-end hook.
void our_wait(bool inside) {
    IN_OURS = inside;
}

// The frame-end wait for `value` returned: met early (`early`) or by the
// landing.
void frame_end_returned(uint64_t value, bool early) {
    if (!on()) return;
    if (!armed_for(value)) return;
    for (uint64_t& w : ARMED)
        if (w == value) w = NONE;
    const uint64_t now = now_ns();
    const uint64_t presented_now = presented();
    with([&](State& s) {
        Rec& r = s.rec(value);
        if (r.armed == 0 || r.returned != 0) return;
        r.returned = now;
        const Rec rec = r;
        add(ENDS, 1);
        add(WAIT_NS, saturating_sub(now, rec.armed));
        if (rec.released && !early) {
            // Decided (report / verify) while the wait went on.
            const uint64_t hold = saturating_sub(now, std::max(rec.strict, rec.armed));
            add(HOLD_NS, hold);
            s.holds.push_back(uint32_t(std::min<uint64_t>(hold / 1000, std::numeric_limits<uint32_t>::max())));
        } else if (early) {
            s.holds.push_back(0);
        }
        // The looser point: the signal in the line.
        if (rec.pushed != 0 && rec.pushed < now) {
            add(LOOSE_N, 1);
            add(LOOSE_NS, saturating_sub(now, std::max(rec.pushed, rec.armed)));
        }
        if (saturating_sub(now, s.last_line) >= 5'000'000'000) {
            const uint64_t since = saturating_sub(presented_now, s.presented_at_line);
            s.presented_at_line = presented_now;
            s.last_line = now;
            std::vector<uint32_t> holds = std::exchange(s.holds, {});
            line(PERIOD, since, holds, false);
        }
    });
}

// Another title wait (`which` 0: Gfx_FenceWaitTagged not from the frame end;
// 1: a poll, Gfx_FenceIsComplete) for the tagged value `tagged`.
void other_read(size_t which, uint64_t tagged) {
    if (!on() || IN_OURS || tagged >> 56 != 0 || tagged == NONE) return;
    add(which == 0 ? OTHER_WAITS : OTHER_POLLS, 1);
    if (outstanding()) add(OTHER_WHILE_AHEAD, 1);
    check_fence();
}

// ---- from the queues and the host ----

// (the host's late_signal) A signal of `fence` to `value` went into the line,
// with `targets` each host queue's fence value signalled by then.
void pushed(size_t fence, uint64_t value, std::array<uint64_t, 2> targets) {
    if (fence != present() || fence == 0) return;
    const uint64_t now = now_ns();
    with([&](State& s) {
        Rec& r = s.rec(value);
        r.pushed = now;
        r.targets = targets;
    });
    evaluate();
    wake();
}

// The present fence (or another) was set to `value` by our landing or at
// once at its signal: what the title may now see.
void fence_set(size_t fence, uint64_t value) {
    if (fence == 0 || fence != present()) return;
    // Called BEFORE the fence takes the value, so that no reader finds it
    // ahead of this.
    uint64_t landed = LANDED.load(RELAXED);
    while (!reached(landed, value) && !LANDED.compare_exchange_weak(landed, value, RELAXED)) {
    }
    LANDED_KNOWN.store(true, RELAXED);
    const uint64_t released = RELEASED.load(RELAXED);
    if (released != 0 && reached(value, released)) {
        const uint64_t at = RELEASED_AT.exchange(0, RELAXED);
        if (at != 0) {
            add(SAVED_N, 1);
            add(SAVED_NS, saturating_sub(now_ns(), at));
        }
    }
}

// After the relay landed a batch of flights (and set what was behind them):
// the release point may have come, a wait may be over.
void relay_landed() {
    evaluate();
    wake();
}

// (the host's copy_send, `completed` the host queues' fence values) A send to
// the copy queue: the host queues' values it must wait for first (1: the
// barrier after a release; once per release, the queue keeps order).
std::optional<std::array<uint64_t, 2>> copy_barrier(std::array<uint64_t, 2> completed) {
    const auto out = outstanding();
    if (!out) return std::nullopt;
    const auto& [value, targets] = *out;
    if (COPY_BARRIER_FOR.load(RELAXED) == value) return std::nullopt;
    COPY_BARRIER_FOR.store(value, RELAXED);
    add(COPY_BARRIERS, 1);
    const bool unfinished = completed[0] < targets[0] || completed[1] < targets[1];
    if (!unfinished) return std::nullopt;
    add(COPY_HELD, 1);
    // verify / report put none (nothing was released); 1 puts it even after
    // a fall back (a frame released before it is still in the air).
    if (mode() == ONE) return targets;
    return std::nullopt;
}

// (the host's copy_send, after copy_barrier) A copy-queue send with the
// released frame's card work unfinished and no barrier in front of it.
void copy_sent(std::array<uint64_t, 2> completed) {
    const auto out = outstanding();
    if (!out) return;
    const auto& [value, targets] = *out;
    if (COPY_BARRIER_FOR.load(RELAXED) != value && (completed[0] < targets[0] || completed[1] < targets[1]))
        hazard(Z_COPY, std::format("a copy-queue send after the release of {:#x}, its card work unfinished, with no "
                                   "wait in front",
                                   value));
}

// (the host's behind_copies) A send to host queue `queue`: the other queue's
// value it must wait for first (1, once per release).
std::optional<uint64_t> queue_barrier(size_t queue, std::array<uint64_t, 2> completed) {
    const auto out = outstanding();
    if (!out) return std::nullopt;
    const auto& [value, targets] = *out;
    if (queue >= 2) return std::nullopt;
    std::atomic<uint64_t>& slot = QUEUE_BARRIER_FOR[queue];
    if (slot.load(RELAXED) == value) return std::nullopt;
    slot.store(value, RELAXED);
    // The other host queue.
    const size_t other = 1 - queue;
    add(QUEUE_BARRIERS, 1);
    if (completed[other] >= targets[other]) return std::nullopt;
    add(QUEUE_HELD, 1);
    if (mode() == ONE) return targets[other];
    return std::nullopt;
}

// (the host's relay, as a batch is taken to land) `effects_before`: whether the
// batch lands something in title memory from a flight ahead of the released
// value's signal.
void landing(bool (*effects_before)(void* ctx, size_t fence, uint64_t value), void* ctx) {
    const auto out = outstanding();
    if (!out) return;
    const uint64_t value = out->first;
    const size_t fence = present();
    if (fence != 0 && effects_before(ctx, fence, value))
        hazard(Z_LANDING,
               std::format("a flight ahead of the released value {:#x} landed into title memory after the release",
                           value));
}

// (queue.cpp present) The low-latency frame number the present carries (0:
// the mode is off).
void present_number(uint64_t number) {
    const uint64_t since = PRESENTS_SINCE.load(RELAXED);
    if (since != NONE) PRESENTS_SINCE.store(since + 1, RELAXED);
    if (number == 0) return;
    const uint64_t last = LAST_NUMBER.exchange(number, RELAXED);
    if (last != 0 && number <= last) {
        // While a frame is released or was within the last two presents. In
        // `verify` nothing is released (the title's wait still acts), so a
        // step back there is the title's own and is counted with the others.
        if (mode() == ONE && (outstanding() || since < 3))
            hazard(Z_MARKER,
                   std::format("a present carries frame number {} after {} while a frame is released", number, last));
        else
            add(OOO_OTHER, 1);
    }
}

// The "frame ahead ... summary at exit" line (totals since the start; the
// p90 and max of the hold are those of the last period). Once a run; also
// registered with the layer's exit summaries when the switch is on.
void exit_summary() {
    static std::atomic<bool> DONE{false};
    if (!on() || DONE.exchange(true, RELAXED)) return;
    std::vector<uint32_t> holds = with([](State& s) { return std::exchange(s.holds, {}); });
    line(TOTAL, presented(), holds, true);
}

}  // namespace vicious::gpu::queue::ahead

using namespace vicious::gpu::queue;

extern "C" {

uint8_t vicious_gpu_ahead_mode(void) { return ahead::mode(); }
void vicious_gpu_ahead_image(size_t base) { ahead::image(base); }
void vicious_gpu_ahead_frame_end_hooked(int32_t placed) { ahead::frame_end_hooked(placed != 0); }
void vicious_gpu_ahead_armed(uint64_t param) { ahead::armed(param); }
int32_t vicious_gpu_ahead_frame_end(uint64_t value) { return ahead::frame_end(value) ? 1 : 0; }
void vicious_gpu_ahead_our_wait(int32_t inside) { ahead::our_wait(inside != 0); }
void vicious_gpu_ahead_frame_end_returned(uint64_t value, int32_t early) { ahead::frame_end_returned(value, early != 0); }
void vicious_gpu_ahead_other_read(size_t which, uint64_t tagged) { ahead::other_read(which, tagged); }

}  // extern "C"
