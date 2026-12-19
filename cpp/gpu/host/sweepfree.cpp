// VICIOUS_SWEEP (off by default): the sweep of idle host objects without the
// forced settle every SWEEP_SETTLE_MS.
//
// With the present sent ahead, a moment with nothing in the air is made for
// the sweep: one submission waits until every flight has landed, card work
// and copy-back included. The sweep's parts already let go only of what no
// list holds (a list in the air keeps what it names until it is reset) and
// drop it through retire, which waits for the submissions started when it
// was let go. So the sweep can run behind flights and let the finished count
// free what it let go.
//
// - off (unset): as without the switch; two relaxed loads added (in retire
//   and bury) and the mode read once.
// - report: unchanged behaviour. Each forced settle is timed (count, mean,
//   longest, ms a frame), with the flights in the air when it began; what
//   the old sweep then lets go is split by whether a flight in the air named
//   it before the settle: would_retire (a sweep behind the flights would
//   have let it go at the same moment) or would_wait (it would have waited
//   for a later sweep) [estimate: the names are what the flights' lists and
//   notes hold, looked at under the line's lock].
// - verify: at each forced settle the new sweep decides first, with the
//   flights in the air (the windows it lets go are held, not dropped); then
//   the old path acts: the settle, the drop of what was decided, and a pass
//   of the old sweep for what only it lets go. Must be zero:
//   sweep_freed_while_referenced (the new sweep let go of a window a flight
//   in the air names, or one held by more than the table),
//   sweep_used_after_handoff (a window let go was held again by the time it
//   was dropped), sweep_leak (the old sweep let go of a window the new one
//   skipped with no flight naming it, the clock unchanged and no landing
//   under way; otherwise it counts as old_only_unsure).
// - 1: no forced settle; the sweep runs at every submission behind its own
//   gates (as it does with nothing in the air). What it lets go is dropped
//   once the submissions started then, plus VICIOUS_BURY_LAG more (default
//   64; for work recorded and held at queue waits, not yet started), have
//   finished. Must be zero: sweep_freed_while_referenced (at the decision or
//   at the drop), sweep_used_after_handoff, sweep_never_freed (held past
//   twice the lag after its submissions finished), and a memory line.
//
// Every 10 s a line for the last interval and a "sweep summary" line since
// the start (the last one in a log stands as the exit summary: the process
// may end by TerminateProcess, past any exit hook).
#include "gpu/host/host.h"

#include <algorithm>
#include <charconv>

namespace vicious::gpu::host::sweepfree {

namespace {

inline constexpr std::string_view TARGET = "vicious_gpu::host::sweepfree";

std::string_view trimmed(std::string_view v) {
    while (!v.empty() && (v.front() == ' ' || (v.front() >= '\t' && v.front() <= '\r'))) v.remove_prefix(1);
    while (!v.empty() && (v.back() == ' ' || (v.back() >= '\t' && v.back() <= '\r'))) v.remove_suffix(1);
    return v;
}

const char* name(uint8_t m) {
    switch (m) {
        case REPORT: return "report";
        case VERIFY: return "verify";
        case LIVE: return "1";
        default: return "off";
    }
}

// VICIOUS_BURY_LAG: submissions beyond those started that what the sweep
// lets go waits for, under 1.
uint64_t lag() {
    static const uint64_t value = [] {
        const std::string v = env("VICIOUS_BURY_LAG");
        std::string_view t = trimmed(v);
        if (t.size() > 1 && t.front() == '+') t.remove_prefix(1);
        uint64_t parsed = 0;
        const auto [end, ec] = std::from_chars(t.data(), t.data() + t.size(), parsed);
        return !t.empty() && ec == std::errc() && end == t.data() + t.size() ? parsed : uint64_t(64);
    }();
    return value;
}

// The counters, since the start.
constexpr size_t FORCED = 0;
constexpr size_t SETTLE_US = 1;
constexpr size_t FLIGHTS_AT_SETTLE = 2;
constexpr size_t WOULD_RETIRE = 3;
constexpr size_t WOULD_WAIT = 4;
constexpr size_t OTHER = 5;
constexpr size_t DECIDED = 6;
constexpr size_t DECIDED_BYTES = 7;
constexpr size_t OLD_ONLY_DEFERRED = 8;
constexpr size_t OLD_ONLY_UNSURE = 9;
constexpr size_t FREED_WHILE_REF = 10;
constexpr size_t USED_AFTER_HANDOFF = 11;
constexpr size_t LEAK = 12;
constexpr size_t SWEEPS = 13;
constexpr size_t SWEEP_US = 14;
constexpr size_t LET_GO = 15;
constexpr size_t LET_GO_BYTES = 16;
constexpr size_t FREED = 17;
constexpr size_t UNLOOKED = 18;
constexpr size_t N = 19;

std::atomic<uint64_t> TOTAL[N] = {};
// The longest settle and sweep (us): since the last line, and since the
// start.
std::atomic<uint64_t> MAX_NOW[2] = {};
std::atomic<uint64_t> MAX_ALL[2] = {};
// The highest sweep_never_freed seen at a line.
std::atomic<uint64_t> NEVER_FREED_MAX{0};
std::atomic<uint64_t> FIRST_FRAME{0};

void add(size_t i, uint64_t n) { TOTAL[i].fetch_add(n, std::memory_order_relaxed); }

void longest(size_t i, uint64_t us) {
    atomic_raise(MAX_NOW[i], us);
    atomic_raise(MAX_ALL[i], us);
}

std::array<uint64_t, N> totals() {
    std::array<uint64_t, N> out{};
    for (size_t i = 0; i < N; i++) out[i] = TOTAL[i].load(std::memory_order_relaxed);
    return out;
}

void summary_line(std::string_view when);

// The end-of-run summary (registered when the switch is on): the "sweep
// summary" line once more, at exit.
void at_exit() { summary_line(" (at exit)"); }

// Says a must-be-zero event, the first few times.
void said(std::string_view counter, const std::string& what) {
    static std::atomic<uint64_t> SAID{0};
    if (SAID.fetch_add(1, std::memory_order_relaxed) < 40) {
        logf(Level::Warn, TARGET, "sweep (VICIOUS_SWEEP={}): {}: {}", name(mode()), counter, what);
    }
}

// What a pass of the sweep handed to retire on this thread.

constexpr uint8_t NONE = 0;
// Looked at and passed on to retire as without the switch.
constexpr uint8_t COUNT = 1;
// Kept here, not retired.
constexpr uint8_t HOLD = 2;

// An object a sweep let go, as it was when it was let go.
struct Taken {
    std::optional<Retired> object;
    // A host copy of title memory: its pointer, its buffer's, the buffer's
    // IUnknown; 0 for anything else.
    size_t shadow = 0;
    size_t buffer = 0;
    size_t unknown = 0;
    uint64_t bytes = 0;
    // Held by nothing else when let go (the copy's count and its buffer's).
    bool alone = true;
};

thread_local uint8_t CAPTURE = NONE;
thread_local std::vector<Taken> TAKEN;
// Threads in a pass: none, and retire looks no further.
std::atomic<size_t> ARMED{0};

// Whether only the reference let go held the copy and only the copy its
// buffer: no other holder, and no reference of the buffer but the copy's.
bool alone(const ShadowRef& s) {
    return s->holders() == 1 && (!s->buffer || references(s->buffer.get()) == 1);
}

// The pointers a flight or list may name a copy by: the copy, its buffer,
// the buffer's IUnknown.
std::array<size_t, 3> pointers(const ShadowRef& s) {
    size_t unknown = 0;
    if (s->buffer) {
        IUnknown* u = nullptr;
        // A plain query of a live buffer; the identity pointer stays valid
        // while the buffer lives.
        if (SUCCEEDED(s->buffer->QueryInterface(IID_PPV_ARGS(&u))) && u) {
            unknown = size_t(reinterpret_cast<uintptr_t>(u));
            u->Release();
        }
    }
    return {size_t(reinterpret_cast<uintptr_t>(s.get())), size_t(reinterpret_cast<uintptr_t>(s->buffer.get())),
            unknown};
}

Taken look(const Retired& object) {
    Taken t;
    if (const ShadowRef* s = object.shadow(); s && *s) {
        t.alone = alone(*s);
        const auto [shadow, buffer, unknown] = pointers(*s);
        t.shadow = shadow;
        t.buffer = buffer;
        t.unknown = unknown;
        // A plain query of a live buffer.
        t.bytes = (*s)->buffer ? (*s)->buffer->GetDesc().Width : 0;
    }
    return t;
}

// Runs `f` with this thread's retirements looked at (`how`), and returns
// what it let go.
template <typename F>
std::vector<Taken> pass(uint8_t how, F&& f) {
    ARMED.fetch_add(1, std::memory_order_relaxed);
    CAPTURE = how;
    f();
    CAPTURE = NONE;
    ARMED.fetch_sub(1, std::memory_order_relaxed);
    return std::exchange(TAKEN, {});
}

// What a list holds, into `set`; 1 if its state was busy (not looked at).
uint64_t list_names(const HostList* list, std::unordered_set<size_t>& set) {
    if (!list) return 0;
    auto d = list->deferred_.try_lock();
    if (!d) return 1;
    for (const auto& [key, copy] : (*d)->copies_held) set.insert(key);
    for (size_t id : (*d)->kept_ids) set.insert(id);
    for (const auto& readback : (*d)->readbacks) {
        set.insert(size_t(reinterpret_cast<uintptr_t>(std::get<0>(readback).get())));
    }
    return 0;
}

}  // namespace

// What the flights in the air, and the landed lists not yet reset, name: the
// copies they declare and close, the copies and objects their touches note,
// and what their lists hold.
struct Names {
    std::unordered_set<size_t> set;
    // Flights in the air.
    uint64_t flights = 0;
    // The relay was landing flights (out of the line, not yet landed: not in
    // `set`).
    bool landing = false;

    static Names now() {
        Names n;
        uint64_t unlooked = 0;
        {
            auto held = line();
            for (const Late& item : held->line) {
                const Flight* flight = std::get_if<Flight>(&item);
                if (!flight) continue;
                n.flights += 1;
                for (const Declared& d : flight->back) n.set.insert(size_t(reinterpret_cast<uintptr_t>(d.copy.get())));
                for (const Closed& c : flight->closed) {
                    n.set.insert(size_t(reinterpret_cast<uintptr_t>(c.copy.get())));
                    n.set.insert(size_t(reinterpret_cast<uintptr_t>(c.from.get())));
                }
                if (const Touch* touch = flight->touch.get()) {
                    for (const auto& [key, ranges] : touch->reads) n.set.insert(key);
                    for (const auto& [key, ranges] : touch->writes) n.set.insert(key);
                    for (const auto& [key, ranges] : touch->steps) n.set.insert(key);
                    n.set.insert(touch->held.begin(), touch->held.end());
                    n.set.insert(touch->card.begin(), touch->card.end());
                    n.set.insert(touch->fills.begin(), touch->fills.end());
                }
                for (const list::Detached& l : flight->lists) unlooked += list_names(host_of(l), n.set);
            }
            for (const auto& [at, lists, order] : held->landed) {
                for (const list::Detached& l : lists) unlooked += list_names(host_of(l), n.set);
            }
            for (const auto& [owner, a, b] : held->by_copy) n.set.insert(owner);
            n.landing = held->settling;
        }
        n.set.erase(0);
        if (unlooked > 0) add(UNLOOKED, unlooked);
        return n;
    }

    bool named(const std::array<size_t, 3>& p) const {
        return p[0] != 0 && std::any_of(p.begin(), p.end(), [&](size_t v) { return v != 0 && set.contains(v); });
    }

    bool names(const Taken& t) const { return named({t.shadow, t.buffer, t.unknown}); }
};

// A forced settle under report or verify, from before it to after.
struct Forced {
    uint8_t mode = OFF;
    Names names;
    uint64_t moment = 0;
    // verify: what the new sweep let go before the settle, held.
    std::vector<Taken> decided;
};

// The switch's value, read once.
uint8_t mode() {
    static const uint8_t value = [] {
        const std::string v = env("VICIOUS_SWEEP");
        const std::string_view t = trimmed(v);
        uint8_t m = OFF;
        if (t.empty() || t == "0") {
            m = OFF;
        } else if (t == "report") {
            m = REPORT;
        } else if (t == "verify") {
            m = VERIFY;
        } else if (t == "1") {
            m = LIVE;
        } else {
            logf(Level::Warn, TARGET, "VICIOUS_SWEEP: report, verify or 1; anything else is off value={}",
                 debug_str(t));
            m = OFF;
        }
        if (m != OFF) {
            FIRST_FRAME.store(mirror::frame_current(), std::memory_order_relaxed);
            vicious_gpu_stall_on_exit([](void*) { at_exit(); }, nullptr);
            const char* what = m == REPORT   ? "forced settles timed, behaviour unchanged"
                               : m == VERIFY ? "the new sweep decides behind the flights, the forced settle still acts"
                                             : "no forced settle; what the sweep lets go waits for the finished count";
            logf(Level::Info, TARGET, "sweep: {} mode={} settle_every_ms={} bury_lag={}", what, debug_str(name(m)),
                 SWEEP_SETTLE_MS, lag());
        }
        return m;
    }();
    return value;
}

// From retire: `object` back if it is to be retired as usual, none if a pass
// of the sweep on this thread keeps it.
std::optional<Retired> taken(Retired object) {
    if (ARMED.load(std::memory_order_relaxed) == 0) return object;
    const uint8_t how = CAPTURE;
    if (how == NONE) return object;
    Taken seen = look(object);
    if (how == HOLD) {
        seen.object = std::move(object);
        TAKEN.push_back(std::move(seen));
        return std::nullopt;
    }
    TAKEN.push_back(std::move(seen));
    return object;
}

// Before a forced settle: none but under report and verify. Under verify the
// new sweep decides here, with the flights in the air. The caller hands it to
// forced_settled.
Forced* forced_begins(uint8_t m) {
    if (m != REPORT && m != VERIFY) return nullptr;
    auto forced = std::make_unique<Forced>();
    forced->mode = m;
    forced->names = Names::now();
    forced->moment = moment();
    if (m == VERIFY) {
        forced->decided = pass(HOLD, [] { mirror::shadow_let_go_idle(); });
        for (const Taken& t : forced->decided) {
            add(DECIDED, 1);
            add(DECIDED_BYTES, t.bytes);
            const bool named = forced->names.names(t);
            if (t.shadow != 0 && (!t.alone || named)) {
                add(FREED_WHILE_REF, 1);
                said("sweep_freed_while_referenced",
                     std::format("a window of {} KiB let go with {} flights in the air: held by others {}, named by a "
                                 "flight {}",
                                 t.bytes >> 10, forced->names.flights, !t.alone, named));
            }
        }
    }
    return forced.release();
}

// After the forced settle of `forced` (forced_begins'), which took `settled`:
// the old sweep, looked at.
void forced_settled(Forced* forced_raw, std::chrono::nanoseconds settled) {
    std::unique_ptr<Forced> forced(forced_raw);
    if (!forced) return;
    const uint64_t us =
        uint64_t(std::max<int64_t>(std::chrono::duration_cast<std::chrono::microseconds>(settled).count(), 0));
    add(FORCED, 1);
    add(SETTLE_US, us);
    add(FLIGHTS_AT_SETTLE, forced->names.flights);
    longest(0, us);
    if (forced->mode == REPORT) {
        for (const Taken& t : pass(COUNT, [] { sweep(); })) {
            add(t.shadow == 0 ? OTHER : forced->names.names(t) ? WOULD_WAIT : WOULD_RETIRE, 1);
        }
        return;
    }
    // verify: the old path acts. Nothing is in the air: what the new sweep
    // let go is dropped as the old sweep's would be.
    for (Taken& t : forced->decided) {
        if (!t.object) continue;
        if (const ShadowRef* s = t.object->shadow(); s && *s && !alone(*s)) {
            add(USED_AFTER_HANDOFF, 1);
            said("sweep_used_after_handoff",
                 std::format("a window of {} KiB was held again after it was let go", t.bytes >> 10));
        }
        retire_held(std::move(*t.object));
    }
    // What only the old sweep lets go, with nothing in the air.
    const bool moved = moment() != forced->moment;
    for (const Taken& t : pass(COUNT, [] { mirror::shadow_let_go_idle(); })) {
        if (t.shadow == 0) continue;
        if (forced->names.names(t)) {
            add(OLD_ONLY_DEFERRED, 1);
        } else if (moved || forced->names.landing) {
            add(OLD_ONLY_UNSURE, 1);
        } else {
            add(LEAK, 1);
            said("sweep_leak", std::format("the old sweep let go of a window of {} KiB the new one skipped, named by "
                                           "no flight",
                                           t.bytes >> 10));
        }
    }
    sweep();
}

namespace {

// An object the sweep let go under 1, until the submission `tag` has
// finished.
struct Penned {
    uint64_t tag = 0;
    Retired object;
    uint64_t bytes = 0;
};

Locked<std::vector<Penned>> PEN;
std::atomic<size_t> PEN_LEN{0};

}  // namespace

// 1: the sweep, with flights in the air or not, at every submission (its
// parts keep their own gates).
void live_sweep() {
    const auto at = std::chrono::steady_clock::now();
    std::vector<Taken> let_go = pass(HOLD, [] { sweep(); });
    const uint64_t us = uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - at).count());
    add(SWEEPS, 1);
    add(SWEEP_US, us);
    longest(1, us);
    if (let_go.empty()) return;
    std::optional<Names> names;
    if (std::any_of(let_go.begin(), let_go.end(), [](const Taken& t) { return t.shadow != 0; })) names = Names::now();
    const uint64_t tag = STARTED.load(std::memory_order_acquire) + lag();
    auto pen = PEN.lock();
    for (Taken& t : let_go) {
        add(LET_GO, 1);
        add(LET_GO_BYTES, t.bytes);
        if (t.shadow != 0 && (!t.alone || (names && names->names(t)))) {
            add(FREED_WHILE_REF, 1);
            said("sweep_freed_while_referenced",
                 std::format("a window of {} KiB let go while held by others ({}) or named by a flight in the air",
                             t.bytes >> 10, !t.alone));
        }
        if (t.object) {
            pen->push_back(Penned{tag, std::move(*t.object), t.bytes});
            t.object.reset();
        }
    }
    PEN_LEN.store(pen->size(), std::memory_order_relaxed);
}

// From host's bury: drops what the sweep let go under 1 whose submissions
// have finished, looked at once more.
void bury(uint64_t finished) {
    if (PEN_LEN.load(std::memory_order_relaxed) == 0) return;
    std::vector<Penned> due;
    {
        auto pen = PEN.lock();
        std::vector<Penned> keep;
        for (Penned& p : *pen) (p.tag <= finished ? due : keep).push_back(std::move(p));
        *pen = std::move(keep);
        PEN_LEN.store(pen->size(), std::memory_order_relaxed);
    }
    if (due.empty()) return;
    std::optional<Names> names;
    if (std::any_of(due.begin(), due.end(), [](const Penned& p) { return p.object.shadow() != nullptr; })) {
        names = Names::now();
    }
    for (Penned& p : due) {
        if (const ShadowRef* s = p.object.shadow(); s && *s) {
            if (!alone(*s)) {
                add(USED_AFTER_HANDOFF, 1);
                said("sweep_used_after_handoff",
                     std::format("a window of {} KiB was held again after it was let go", p.bytes >> 10));
            }
            if (names && names->named(pointers(*s))) {
                add(FREED_WHILE_REF, 1);
                said("sweep_freed_while_referenced",
                     std::format("a window of {} KiB dropped while a flight in the air names it", p.bytes >> 10));
            }
        }
        add(FREED, 1);
        p.object = Retired();
    }
}

// The interval's line, the summary line and (under 1) the memory line, every
// 10 s. Called at each submission with the switch on.
void line_due() {
    static std::atomic<uint64_t> LINE_MS{0};
    struct Shown {
        std::array<uint64_t, N> total{};
        uint64_t frame = 0;
        uint64_t ms = 0;
    };
    static Locked<Shown> SHOWN;
    const uint64_t now = now_ms();
    uint64_t last = LINE_MS.load(std::memory_order_relaxed);
    if (now < last + 10'000 || !LINE_MS.compare_exchange_strong(last, now, std::memory_order_relaxed)) return;
    const uint8_t m = mode();
    const std::array<uint64_t, N> total = totals();
    const uint64_t frame = mirror::frame_current();
    std::array<uint64_t, N> d{};
    double frames = 1.0;
    double secs = 0.0;
    {
        auto shown = SHOWN.lock();
        for (size_t i = 0; i < N; i++) d[i] = total[i] > shown->total[i] ? total[i] - shown->total[i] : 0;
        const uint64_t since = shown->ms == 0 ? FIRST_FRAME.load(std::memory_order_relaxed) : shown->frame;
        secs = double(shown->ms == 0 ? now : (now > shown->ms ? now - shown->ms : 0)) / 1e3;
        *shown = Shown{total, frame, std::max<uint64_t>(now, 1)};
        frames = double(std::max<uint64_t>(frame > since ? frame - since : 0, 1));
    }
    const uint64_t max_now[2] = {MAX_NOW[0].exchange(0, std::memory_order_relaxed),
                                 MAX_NOW[1].exchange(0, std::memory_order_relaxed)};
    auto ms = [](uint64_t us) { return double(us) / 1e3; };
    auto mean = [](uint64_t us, uint64_t n) { return n == 0 ? 0.0 : double(us) / 1e3 / double(n); };
    auto mb = [](uint64_t b) { return double(b) / double(1 << 20); };
    // The pen (under 1): its objects, bytes, and those overdue.
    uint64_t pen_n = 0;
    uint64_t pen_bytes = 0;
    uint64_t never_freed = 0;
    {
        const uint64_t finished = FINISHED.load(std::memory_order_relaxed);
        const uint64_t slack = 2 * std::max<uint64_t>(lag(), 8);
        auto pen = PEN.lock();
        pen_n = pen->size();
        for (const Penned& p : *pen) {
            pen_bytes += p.bytes;
            if (p.tag + slack <= finished) never_freed++;
        }
    }
    atomic_raise(NEVER_FREED_MAX, never_freed);
    if (m == REPORT) {
        logf(Level::Info, TARGET,
             "sweep (VICIOUS_SWEEP=report) last {:.0} s: forced_settles={} settle_mean_ms={:.2} settle_max_ms={:.2} "
             "settle_ms_per_frame={:.3} frames={:.0} flights_at_settle_mean={:.1}; after the settles the old sweep let go "
             "would_retire={} would_wait={} other_retired={} (windows by whether a flight in the air named them before the "
             "settle, estimate) lists_unlooked={}",
             secs, d[FORCED], mean(d[SETTLE_US], d[FORCED]), ms(max_now[0]), ms(d[SETTLE_US]) / frames, frames,
             d[FORCED] == 0 ? 0.0 : double(d[FLIGHTS_AT_SETTLE]) / double(d[FORCED]), d[WOULD_RETIRE], d[WOULD_WAIT],
             d[OTHER], d[UNLOOKED]);
    } else if (m == VERIFY) {
        logf(Level::Info, TARGET,
             "sweep (VICIOUS_SWEEP=verify) last {:.0} s: forced_settles={} settle_mean_ms={:.2} settle_max_ms={:.2} "
             "settle_ms_per_frame={:.3} frames={:.0} decided={} decided_mb={:.1} old_only_deferred={} old_only_unsure={} "
             "lists_unlooked={}; must be zero: sweep_freed_while_referenced={} sweep_used_after_handoff={} sweep_leak={}",
             secs, d[FORCED], mean(d[SETTLE_US], d[FORCED]), ms(max_now[0]), ms(d[SETTLE_US]) / frames, frames,
             d[DECIDED], mb(d[DECIDED_BYTES]), d[OLD_ONLY_DEFERRED], d[OLD_ONLY_UNSURE], d[UNLOOKED],
             d[FREED_WHILE_REF], d[USED_AFTER_HANDOFF], d[LEAK]);
    } else {
        logf(Level::Info, TARGET,
             "sweep (VICIOUS_SWEEP=1) last {:.0} s: forced_settles=0 sweeps={} sweep_ms_per_frame={:.3} sweep_max_ms={:.2} "
             "frames={:.0} let_go={} let_go_mb={:.1} freed={} pen={} pen_mb={:.1} bury_lag={} lists_unlooked={}; "
             "must be zero: sweep_freed_while_referenced={} sweep_used_after_handoff={} sweep_never_freed={}",
             secs, d[SWEEPS], ms(d[SWEEP_US]) / frames, ms(max_now[1]), frames, d[LET_GO], mb(d[LET_GO_BYTES]),
             d[FREED], pen_n, mb(pen_bytes), lag(), d[UNLOOKED], d[FREED_WHILE_REF], d[USED_AFTER_HANDOFF],
             never_freed);
        const size_t retired_waiting = RETIRED.lock()->size();
        logf(Level::Info, TARGET,
             "sweep memory (VICIOUS_SWEEP=1): private_resident_mb={:.0} pen={} pen_mb={:.1} retired_waiting={} "
             "let_go_total={} let_go_total_mb={:.1} freed_total={} started={} finished={}",
             mb(private_resident()), pen_n, mb(pen_bytes), retired_waiting, total[LET_GO], mb(total[LET_GO_BYTES]),
             total[FREED], STARTED.load(std::memory_order_relaxed), FINISHED.load(std::memory_order_relaxed));
    }
    summary_line("");
}

namespace {

// The "sweep summary (VICIOUS_SWEEP=x) since start" line; `when` follows
// "since start".
void summary_line(std::string_view when) {
    const uint8_t m = mode();
    const std::array<uint64_t, N> total = totals();
    const uint64_t frame = mirror::frame_current();
    auto ms = [](uint64_t us) { return double(us) / 1e3; };
    auto mean = [](uint64_t us, uint64_t n) { return n == 0 ? 0.0 : double(us) / 1e3 / double(n); };
    const uint64_t first = FIRST_FRAME.load(std::memory_order_relaxed);
    const double all_frames = double(std::max<uint64_t>(frame > first ? frame - first : 0, 1));
    logf(Level::Info, TARGET,
         "sweep summary (VICIOUS_SWEEP={}) since start{}:forced_settles={} settle_total_ms={:.1} settle_mean_ms={:.2} "
         "settle_max_ms={:.2} settle_ms_per_frame={:.3} frames={:.0} would_retire={} would_wait={} other_retired={} "
         "decided={} old_only_deferred={} old_only_unsure={} sweeps={} sweep_total_ms={:.1} sweep_max_ms={:.2} let_go={} "
         "freed={} lists_unlooked={}; must be zero: sweep_freed_while_referenced={} sweep_used_after_handoff={} sweep_leak={} "
         "sweep_never_freed_max={}",
         name(m), when, total[FORCED], ms(total[SETTLE_US]), mean(total[SETTLE_US], total[FORCED]),
         ms(MAX_ALL[0].load(std::memory_order_relaxed)), ms(total[SETTLE_US]) / all_frames, all_frames,
         total[WOULD_RETIRE], total[WOULD_WAIT], total[OTHER], total[DECIDED], total[OLD_ONLY_DEFERRED],
         total[OLD_ONLY_UNSURE], total[SWEEPS], ms(total[SWEEP_US]), ms(MAX_ALL[1].load(std::memory_order_relaxed)),
         total[LET_GO], total[FREED], total[UNLOOKED], total[FREED_WHILE_REF], total[USED_AFTER_HANDOFF], total[LEAK],
         NEVER_FREED_MAX.load(std::memory_order_relaxed));
}

}  // namespace

}  // namespace vicious::gpu::host::sweepfree
