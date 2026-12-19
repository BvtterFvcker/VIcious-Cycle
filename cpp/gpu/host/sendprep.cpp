// VICIOUS_SEND_AS_PREPARED (off by default): a title submission's lists go
// to the host queue in groups, each as soon as it is prepared, instead of
// all of them once the last is prepared.
//
// Why the old path waits (Host::submit): one submission is one flight. Every
// list's steps run first (refreshes gathered into one batch across all
// lists, title buffer copies and Run steps on the CPU, shader writes
// declared); then, for the submission as a whole, the batch is flushed, the
// snapshots of what shaders may write are taken, the card copies' changes,
// the pieces, textures, small sends, the fed heap's copies and tile mappings
// go to the queues ahead of every list, the copy queue is waited for, and
// only then are the lists sent. Each of those is "ahead of everything of
// this submission", so no list can go before the last list's steps have
// run. Inside one submission a later list's steps can also change what an
// earlier list sees: a Run step or a title buffer copy writes title memory,
// and a later refresh puts those bytes into a host copy the earlier list
// reads (on the card, as one submission, the earlier list then reads them
// too).
//
// What this does: the title's lists of one call (those that run at once,
// the queue's submit_cut) are split at title-list boundaries into groups,
// and each group goes through the whole old path as a submission of its own
// (Host::execute_late), the next group being prepared while the card runs
// the first. That is what the layer does when the title makes several
// calls, so the existing rules (flights, landing, waits for the other queue
// and the copy queue, settles) apply unchanged. A cut is made only where the
// prefix is closed against what follows it (checked before anything is
// prepared, with the steps the lists hold):
// - no later list has a step that may write title memory anywhere (Run): it
//   would settle every flight, the early group included;
// - no later title buffer copy writes bytes an earlier list reads;
// - no later list reads on the CPU what an earlier list's shaders (or its
//   read-backs, or its card copies, estimated) write: its preparation would
//   wait for the early group to land;
// - no title list is named twice in the call.
//
// Cuts are aimed at a halving scheme by weight (steps and bytes): with three
// groups the first holds about a quarter, the second a quarter, the last a
// half, so each group's card time covers the next group's preparation (card
// time per list about 0.16 ms against about 0.06 ms of preparation).
//
// - off (unset, 0): one relaxed read in each hook, nothing else.
// - report: behaviour unchanged. The cuts are planned and, in the one
//   submission that runs, the time from each planned group's last list
//   prepared to the send is summed (an upper bound of the gain: the extra
//   per-submission work of more submissions is not taken off; it is shown as
//   outside_steps_ms_per_submission).
// - 1: live. VICIOUS_SEND_AS_PREPARED_PARTS sets the most groups (2-8,
//   default 3). Must be zero: order_violations (a group reached the queue
//   out of order or below an earlier group's fence value),
//   fence_before_last_group (the title signalled the queue while groups of
//   its call were unsent), sent_with_unsent_dependency (at a group's send,
//   with the steps as they were done: a later list writes title memory, or
//   writes what the group read, or reads what it writes).
//
// A line every 5 s and a summary at exit (the stall module's on_exit).
#include "gpu/host/host.h"

#include <algorithm>
#include <charconv>

namespace vicious::gpu::host::sendprep {

namespace {

inline constexpr std::string_view TARGET = "vicious_gpu::host::sendprep";

constexpr uint8_t OFF = 0;
constexpr uint8_t REPORT = 1;
constexpr uint8_t LIVE = 2;

// A call below this weight (steps and 64 KiB units of bytes) is not split.
constexpr uint64_t MIN_WEIGHT = 256;

// Boundaries looked at and found not closed, at most, in one call.
constexpr size_t MAX_TRIES = 4;

// The counters, since the start.
constexpr size_t CALLS = 0;
constexpr size_t SMALL = 1;
constexpr size_t SPLIT = 2;
constexpr size_t GROUPS = 3;
constexpr size_t EARLY = 4;
constexpr size_t ADVANCE_US = 5;
constexpr size_t SUBMITS = 6;
constexpr size_t OUTSIDE_US = 7;
constexpr size_t PLAN_US = 8;
// Cut-offs: a boundary where a cut was due and could not be made, by the
// first reason found (in this order).
constexpr size_t CUT_TWICE = 9;
constexpr size_t CUT_RUN = 10;
constexpr size_t CUT_TITLE_WRITE = 11;
constexpr size_t CUT_READ_REFRESH = 12;
constexpr size_t CUT_READ_FILL = 13;
constexpr size_t CUT_READ_HOST = 14;
constexpr size_t CUT_READ_COPY = 15;
constexpr size_t MISSED = 16;
constexpr size_t LATER_BLOCKED = 17;
constexpr size_t UNMATCHED = 18;
constexpr size_t ORDER_BAD = 19;
constexpr size_t SIGNAL_EARLY = 20;
constexpr size_t DEP_UNSENT = 21;
constexpr size_t N = 22;

std::atomic<uint64_t> TOTAL[N] = {};
std::atomic<uint64_t> FIRST_FRAME{0};

void add(size_t i, uint64_t n) { TOTAL[i].fetch_add(n, std::memory_order_relaxed); }

std::string_view trimmed(std::string_view v) {
    while (!v.empty() && (v.front() == ' ' || (v.front() >= '\t' && v.front() <= '\r'))) v.remove_prefix(1);
    while (!v.empty() && (v.back() == ' ' || (v.back() >= '\t' && v.back() <= '\r'))) v.remove_suffix(1);
    return v;
}

const char* name(uint8_t m) {
    switch (m) {
        case REPORT: return "report";
        case LIVE: return "1";
        default: return "off";
    }
}

// VICIOUS_SEND_AS_PREPARED_PARTS: the most groups a call is split into.
size_t parts() {
    static const size_t value = [] {
        const std::string v = env("VICIOUS_SEND_AS_PREPARED_PARTS");
        std::string_view t = trimmed(v);
        if (t.size() > 1 && t.front() == '+') t.remove_prefix(1);
        size_t n = 3;
        size_t parsed = 0;
        const auto [end, ec] = std::from_chars(t.data(), t.data() + t.size(), parsed);
        if (ec == std::errc() && end == t.data() + t.size() && !t.empty()) n = parsed;
        return std::clamp<size_t>(n, 2, 8);
    }();
    return value;
}

void at_exit();

// The switch's value, read once.
uint8_t mode() {
    static const uint8_t value = [] {
        const std::string v = env("VICIOUS_SEND_AS_PREPARED");
        const std::string_view t = trimmed(v);
        uint8_t m = OFF;
        if (t.empty() || t == "0") {
            m = OFF;
        } else if (t == "report") {
            m = REPORT;
        } else if (t == "1") {
            m = LIVE;
        } else {
            logf(Level::Warn, TARGET, "VICIOUS_SEND_AS_PREPARED: report or 1; anything else is off value={}",
                 debug_str(t));
            m = OFF;
        }
        if (m != OFF) {
            FIRST_FRAME.store(mirror::frame_current(), std::memory_order_relaxed);
            vicious_gpu_stall_on_exit([](void*) { at_exit(); }, nullptr);
            logf(Level::Info, TARGET, "send as prepared: {} mode={} parts={} min_weight={}",
                 m == REPORT ? "groups planned and timed, behaviour unchanged"
                             : "each group of a submission goes to the queue once prepared",
                 debug_str(name(m)), parts(), MIN_WEIGHT);
        }
        return m;
    }();
    return value;
}

// Says a must-be-zero event, the first few times.
void said(std::string_view counter, const std::string& what) {
    static std::atomic<uint64_t> SAID{0};
    if (SAID.fetch_add(1, std::memory_order_relaxed) < 40) {
        logf(Level::Warn, TARGET, "send as prepared (VICIOUS_SEND_AS_PREPARED={}): {}: {}", name(mode()), counter, what);
    }
}

const char* reason_name(size_t r) {
    switch (r) {
        case CUT_TWICE: return "a list named twice";
        case CUT_RUN: return "a later step may write title memory anywhere";
        case CUT_TITLE_WRITE: return "a later title buffer copy writes what an earlier list reads";
        case CUT_READ_REFRESH: return "a later refresh of another copy over what an earlier list's shaders write";
        case CUT_READ_FILL: return "a later fill reads what an earlier list writes";
        case CUT_READ_HOST: return "a later read on the CPU of what an earlier list writes";
        case CUT_READ_COPY: return "a later title buffer copy touches what an earlier list writes";
        default: return "?";
    }
}

// Read kinds of a list's steps.
constexpr uint8_t K_REFRESH = 0;
constexpr uint8_t K_FILL = 1;
constexpr uint8_t K_HOST = 2;
constexpr uint8_t K_COPY = 3;

using Owned = std::tuple<size_t, size_t, size_t>;

// What a title list's host lists do at submission, as the checks need it.
struct Summary {
    uint64_t weight = 0;
    // A step that may write title memory anywhere.
    bool run = false;
    // What its steps read: (copy for a refresh, else 0; from; to; kind).
    std::vector<std::tuple<size_t, size_t, size_t, uint8_t>> reads;
    // What it writes for later preparation to see: shaders' declared
    // writes, read-backs, card copies (owner, from, to; owner 0 matches
    // every copy).
    std::vector<Owned> writes;
    // Title memory its buffer copies write (from, to).
    std::vector<Range> title_writes;
};

// The flights' writes in the air, joined, and by copy.
struct InAir {
    const std::vector<Range>* written = nullptr;
    const std::vector<Owned>* by_copy = nullptr;
};

size_t key_of(const ShadowRef& copy) { return size_t(reinterpret_cast<uintptr_t>(copy.get())); }

// The summary of `hosts` (one title list's host lists). With `line` (the
// flights' writes in the air, joined, and by copy), what planning may take
// to the card is counted among the writes: copies that meet the flights'
// writes, and the bytes other copies' flights write under a refresh (a
// refresh followed by card copies closes them as that copy's writes).
Summary summary(std::span<const HostList* const> hosts, std::optional<InAir> line) {
    Summary s;
    for (const HostList* h : hosts) {
        if (!h) continue;
        auto d = h->deferred();
        s.weight += 1;
        for (const Step& step : d->copies) {
            s.weight += 1;
            if (const auto* c = std::get_if<StepCopy>(&step)) {
                s.weight += uint64_t(c->len >> 16);
                s.reads.emplace_back(0, c->src, c->src + c->len, K_COPY);
                s.reads.emplace_back(0, c->dst, c->dst + c->len, K_COPY);
                s.title_writes.emplace_back(c->dst, c->dst + c->len);
                if (line && (touches(*line->written, c->src, c->src + c->len) ||
                             touches(*line->written, c->dst, c->dst + c->len))) {
                    s.writes.emplace_back(0, c->dst, c->dst + c->len);
                }
            } else if (const auto* f = std::get_if<StepFill>(&step)) {
                s.weight += uint64_t(f->len >> 16);
                s.reads.emplace_back(0, f->src, f->src + f->len, K_FILL);
            } else if (const auto* hr = std::get_if<StepHostRead>(&step)) {
                s.reads.emplace_back(0, hr->address, hr->address + hr->len, K_HOST);
            } else if (const auto* r = std::get_if<StepRefresh>(&step)) {
                const size_t from = r->address;
                const size_t to = r->address + r->len;
                const size_t mine = key_of(r->shadow);
                s.reads.emplace_back(mine, from, to, K_REFRESH);
                if (line && touches_other(*line->written, *line->by_copy, mine, from, to)) {
                    for (const auto& [o, a, b] : *line->by_copy) {
                        if (o != mine && a < to && from < b) s.writes.emplace_back(o, std::max(a, from), std::min(b, to));
                    }
                }
            } else if (const auto* e = std::get_if<StepExact>(&step)) {
                s.reads.emplace_back(key_of(e->shadow), e->address, e->address + e->len, K_REFRESH);
            } else if (const auto* w = std::get_if<StepGpuWrite>(&step)) {
                s.writes.emplace_back(key_of(w->shadow), w->address, w->address + w->len);
            } else if (std::holds_alternative<StepRun>(step)) {
                s.run = true;
            }
        }
        for (const auto& [buffer, at, dims] : d->backs) {
            const auto [row, rows, pitch] = dims;
            if (row > 0 && rows > 0) {
                const size_t span = sat_add(sat_mul(rows - 1, pitch), row);
                s.writes.emplace_back(0, at, sat_add(at, span));
            }
        }
    }
    return s;
}

// The host lists of title list `list`.
std::vector<const HostList*> hosts_of(const void* list) {
    std::vector<const HostList*> out;
    for (const list::OwnedHost* o : list::host_lists_of(list)) out.push_back(static_cast<const HostList*>(o->get()));
    return out;
}

// The prefix's writes and reads, joined, for the checks of what follows.
struct Prefix {
    std::vector<Range> written;
    std::vector<Owned> by_copy;
    std::vector<Range> read;

    void take(const Summary& s) {
        std::vector<Range> writes;
        writes.reserve(s.writes.size());
        for (const auto& [o, a, b] : s.writes) writes.emplace_back(a, b);
        join_ranges(written, writes);
        join_copy_ranges(by_copy, s.writes);
        std::vector<Range> reads;
        reads.reserve(s.reads.size());
        for (const auto& [o, a, b, kind] : s.reads) reads.emplace_back(a, b);
        join_ranges(read, reads);
    }
};

// Whether `copy`'s refresh of [from, to) meets a write of another copy
// (owner 0, a read-back or a card copy of unknown copy, is another to every
// copy: a copy is never at address 0).
bool meets_other(const Prefix& p, size_t copy, size_t from, size_t to) {
    return touches_other(p.written, p.by_copy, copy, from, to);
}

// Why `rest` is not closed against the prefix `p`, if it is not.
std::optional<size_t> rest_reason(const Prefix& p, std::span<const Summary> rest) {
    if (std::any_of(rest.begin(), rest.end(), [](const Summary& s) { return s.run; })) return CUT_RUN;
    for (const Summary& s : rest) {
        for (const auto& [a, b] : s.title_writes) {
            if (touches(p.read, a, b)) return CUT_TITLE_WRITE;
        }
    }
    if (p.written.empty()) return std::nullopt;
    for (const Summary& s : rest) {
        for (const auto& [copy, a, b, kind] : s.reads) {
            const bool hit = kind == K_REFRESH ? meets_other(p, copy, a, b) : touches(p.written, a, b);
            if (hit) {
                switch (kind) {
                    case K_REFRESH: return CUT_READ_REFRESH;
                    case K_FILL: return CUT_READ_FILL;
                    case K_HOST: return CUT_READ_HOST;
                    default: return CUT_READ_COPY;
                }
            }
        }
    }
    return std::nullopt;
}

// The groups of a call: title-list boundaries [0, .., n], and per title list
// its host lists' count.
struct Plan {
    std::vector<size_t> bounds;
    std::vector<size_t> hosts;
};

// Plans the cuts of `lists` (the call's lists that run at once).
Plan plan(std::span<const void* const> lists) {
    const size_t n = lists.size();
    std::vector<std::vector<const HostList*>> hosts;
    hosts.reserve(n);
    for (const void* l : lists) hosts.push_back(hosts_of(l));
    std::vector<size_t> counts;
    counts.reserve(n);
    for (const auto& h : hosts) counts.push_back(h.size());
    Plan whole{{0, n}, counts};
    if (n < 2) {
        add(SMALL, 1);
        return whole;
    }
    for (size_t i = 1; i < n; i++) {
        if (lists[i] && std::find(lists.begin(), lists.begin() + ptrdiff_t(i), lists[i]) != lists.begin() + ptrdiff_t(i)) {
            add(CUT_TWICE, 1);
            return whole;
        }
    }
    std::vector<Range> written;
    std::vector<Owned> by_copy;
    {
        auto held = line();
        written = held->written;
        by_copy = held->by_copy;
    }
    std::vector<Summary> sums;
    sums.reserve(n);
    for (const auto& h : hosts) sums.push_back(summary(h, InAir{&written, &by_copy}));
    uint64_t total = 0;
    for (const Summary& s : sums) total += s.weight;
    if (total < MIN_WEIGHT) {
        add(SMALL, 1);
        return whole;
    }
    const size_t p = parts();
    std::vector<uint64_t> targets;
    for (size_t k = 1; k < p; k++) targets.push_back(total >> (p - k));
    std::vector<size_t> bounds{0};
    size_t t = 0;
    uint64_t weight = 0;
    Prefix prefix;
    size_t tries = 0;
    for (size_t j = 1; j < n; j++) {
        weight += sums[j - 1].weight;
        prefix.take(sums[j - 1]);
        if (t >= targets.size() || weight < targets[t]) continue;
        if (const std::optional<size_t> why = rest_reason(prefix, std::span<const Summary>(sums).subspan(j))) {
            add(*why, 1);
            // Each look scans what follows: a few, then the rest goes as one
            // group.
            if (++tries >= MAX_TRIES) break;
        } else {
            bounds.push_back(j);
            while (t < targets.size() && weight >= targets[t]) t++;
        }
    }
    add(MISSED, uint64_t(targets.size() - t));
    bounds.push_back(n);
    return Plan{std::move(bounds), std::move(counts)};
}

using Clock = std::chrono::steady_clock;

uint64_t micros(Clock::duration d) {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(d).count());
}

// The call this thread is sending, for the hooks in Host::submit.
struct Call {
    uint8_t mode = OFF;
    // The call's title lists (live: the later groups' are still on them).
    const void* const* lists = nullptr;
    size_t n = 0;
    std::vector<size_t> bounds;
    // Report: where each group's runs end in the one submission.
    std::vector<size_t> run_ends;
    // Live: the group being submitted.
    size_t group = 0;
    // The last group sent, and the fence value behind it.
    std::optional<std::pair<size_t, uint64_t>> last_sent;
    // Live: when each group was sent.
    std::vector<Clock::time_point> sends;
    // The submission under way: its start, and each run's preparation's end.
    std::optional<Clock::time_point> begun;
    std::vector<Clock::time_point> prepared;
};

thread_local std::optional<Call> CALL;

// Live: the title queue of the call being split (0: none) and its groups not
// yet sent, for title_signal.
std::atomic<size_t> CALL_QUEUE{0};
std::atomic<size_t> PENDING{0};

// Clears this thread's call when the send is over, however it ends.
struct Clear {
    Clear() = default;
    Clear(const Clear&) = delete;
    Clear& operator=(const Clear&) = delete;
    ~Clear() { CALL.reset(); }
};

void say(const std::array<uint64_t, N>& d, double frames, std::string_view when) {
    auto per = [&](uint64_t n) { return double(n) / frames; };
    auto ms = [&](uint64_t us) { return double(us) / 1e3 / frames; };
    const double outside = d[SUBMITS] == 0 ? 0.0 : double(d[OUTSIDE_US]) / 1e3 / double(d[SUBMITS]);
    logf(Level::Info, TARGET,
         "send as prepared (VICIOUS_SEND_AS_PREPARED={}) {}: frames={:.0} calls={} split_calls={} small_calls={} "
         "groups_per_frame={:.2} sent_early_per_frame={:.2} ms_gained_per_frame={:.2} ({}) "
         "outside_steps_ms_per_submission={:.3} submissions={} plan_check_ms_per_frame={:.3} "
         "later_groups_waited_for_flights={} unmatched={}; cut-offs: named_twice={} run={} title_write={} read_refresh={} "
         "read_fill={} read_host={} read_copy={} targets_missed={}; must be zero: order_violations={} "
         "fence_before_last_group={} sent_with_unsent_dependency={}",
         name(mode()), when, frames, d[CALLS], d[SPLIT], d[SMALL], per(d[GROUPS]), per(d[EARLY]), ms(d[ADVANCE_US]),
         mode() == REPORT ? "upper bound: planned groups' last list prepared to the send"
                          : "early groups on the queue ahead of their call's last",
         outside, d[SUBMITS], ms(d[PLAN_US]), d[LATER_BLOCKED], d[UNMATCHED], d[CUT_TWICE], d[CUT_RUN],
         d[CUT_TITLE_WRITE], d[CUT_READ_REFRESH], d[CUT_READ_FILL], d[CUT_READ_HOST], d[CUT_READ_COPY], d[MISSED],
         d[ORDER_BAD], d[SIGNAL_EARLY], d[DEP_UNSENT]);
}

std::array<uint64_t, N> totals() {
    std::array<uint64_t, N> out{};
    for (size_t i = 0; i < N; i++) out[i] = TOTAL[i].load(std::memory_order_relaxed);
    return out;
}

// The summary since the start, at exit.
void at_exit() {
    const std::array<uint64_t, N> total = totals();
    const uint64_t now = mirror::frame_current();
    const uint64_t first = FIRST_FRAME.load(std::memory_order_relaxed);
    const double frames = double(std::max<uint64_t>(now > first ? now - first : 0, 1));
    say(total, frames, "summary since start (at exit)");
}

// The interval's line every 5 s; called at each call with the switch on.
void line_due() {
    static std::atomic<uint64_t> LINE_MS{0};
    struct Shown {
        std::array<uint64_t, N> total{};
        uint64_t frame = 0;
        uint64_t ms = 0;
    };
    static std::mutex SHOWN_LOCK;
    static Shown SHOWN;
    const uint64_t now = now_ms();
    uint64_t last = LINE_MS.load(std::memory_order_relaxed);
    if (now < last + 5'000 || !LINE_MS.compare_exchange_strong(last, now, std::memory_order_relaxed)) return;
    const std::array<uint64_t, N> total = totals();
    const uint64_t frame = mirror::frame_current();
    std::array<uint64_t, N> d{};
    double frames = 1.0;
    double secs = 0.0;
    {
        std::lock_guard<std::mutex> held(SHOWN_LOCK);
        for (size_t i = 0; i < N; i++) d[i] = total[i] > SHOWN.total[i] ? total[i] - SHOWN.total[i] : 0;
        const uint64_t since = SHOWN.ms == 0 ? FIRST_FRAME.load(std::memory_order_relaxed) : SHOWN.frame;
        secs = double(SHOWN.ms == 0 ? 0 : (now > SHOWN.ms ? now - SHOWN.ms : 0)) / 1e3;
        SHOWN = Shown{total, frame, std::max<uint64_t>(now, 1)};
        frames = double(std::max<uint64_t>(frame > since ? frame - since : 0, 1));
    }
    say(d, frames, std::format("last {:.0} s", secs));
}

}  // namespace

// From the queue's submit_cut, for the lists of a call that run at once,
// sent ahead (host::late): false with the switch off (the caller sends them
// as before), else they are sent here.
bool execute(const Host& host, std::span<const void* const> lists, size_t queue, size_t title_queue) {
    const uint8_t m = mode();
    if (m == OFF) return false;
    line_due();
    add(CALLS, 1);
    const auto planning = Clock::now();
    Plan planned = plan(lists);
    add(PLAN_US, micros(Clock::now() - planning));
    const size_t groups = planned.bounds.size() - 1;
    const Clear clear;
    if (m == REPORT) {
        auto [taken, order] = list::detach(lists);
        std::vector<size_t> run_ends;
        run_ends.reserve(groups);
        size_t at = 0;
        for (size_t g = 0; g < groups; g++) {
            for (size_t k = planned.bounds[g]; k < planned.bounds[g + 1]; k++) at += planned.hosts[k];
            run_ends.push_back(at);
        }
        bool in_order = at == order.size();
        for (size_t i = 0; in_order && i < order.size(); i++) in_order = order[i] == i;
        if (in_order) {
            Call call;
            call.mode = m;
            call.lists = lists.data();
            call.n = lists.size();
            call.bounds = std::move(planned.bounds);
            call.run_ends = std::move(run_ends);
            CALL.emplace(std::move(call));
        } else {
            add(UNMATCHED, 1);
        }
        host.execute_late(std::move(taken), std::move(order), queue, {0, 0});
        return true;
    }
    // Live.
    size_t expected = 0;
    const bool tracked =
        groups > 1 && CALL_QUEUE.compare_exchange_strong(expected, title_queue, std::memory_order_relaxed);
    if (tracked) PENDING.store(groups, std::memory_order_relaxed);
    {
        Call call;
        call.mode = m;
        call.lists = lists.data();
        call.n = lists.size();
        call.bounds = planned.bounds;
        CALL.emplace(std::move(call));
    }
    for (size_t g = 0; g < groups; g++) {
        if (CALL) CALL->group = g;
        auto [taken, order] =
            list::detach(lists.subspan(planned.bounds[g], planned.bounds[g + 1] - planned.bounds[g]));
        host.execute_late(std::move(taken), std::move(order), queue, {0, 0});
        if (tracked) PENDING.fetch_sub(1, std::memory_order_relaxed);
    }
    if (tracked) CALL_QUEUE.store(0, std::memory_order_relaxed);
    std::vector<Clock::time_point> sends;
    if (CALL) sends = std::exchange(CALL->sends, {});
    add(GROUPS, sends.size());
    if (sends.size() > 1) {
        add(SPLIT, 1);
        add(EARLY, sends.size() - 1);
        const auto last = sends.back();
        uint64_t advance = 0;
        for (size_t i = 0; i + 1 < sends.size(); i++) advance += micros(last - sends[i]);
        add(ADVANCE_US, advance);
    }
    return true;
}

// Host::submit, on entry.
void begin() {
    if (mode() == OFF) return;
    if (CALL) {
        CALL->begun = Clock::now();
        CALL->prepared.clear();
    }
}

// Host::submit: a run's steps have run.
void prepared() {
    if (mode() == OFF) return;
    if (CALL) CALL->prepared.push_back(Clock::now());
}

// Host::submit: the submission's preparing waits for flights or settles them
// (a read of what they write, a step that may write title memory, a stale
// refresh under their writes, a fill's wait, the card's compare results
// low). Counted for the later groups of a split call: the cost the checks did
// not foresee.
void blocked() {
    if (mode() != LIVE) return;
    if (CALL && CALL->group > 0) add(LATER_BLOCKED, 1);
}

// Host::submit: `runs` went to host queue `queue` with `fence` signalled
// behind them.
void sent(size_t queue, uint64_t fence, std::span<const HostList* const> runs) {
    if (mode() == OFF) return;
    const auto now = Clock::now();
    const auto checking = Clock::now();
    [&] {
        if (!CALL) return;
        Call& call = *CALL;
        if (call.begun) {
            const auto begun = *call.begun;
            call.begun.reset();
            const Clock::duration outside = call.prepared.empty()
                                                ? now - begun
                                                : (call.prepared.front() - begun) + (now - call.prepared.back());
            add(SUBMITS, 1);
            add(OUTSIDE_US, micros(outside));
        }
        if (call.mode == REPORT) {
            const size_t groups = call.run_ends.size();
            add(GROUPS, groups);
            if (groups > 1) {
                add(SPLIT, 1);
                add(EARLY, groups - 1);
            }
            if (call.prepared.size() != runs.size() || call.run_ends.empty() || call.run_ends.back() != runs.size()) {
                add(UNMATCHED, 1);
                return;
            }
            uint64_t advance = 0;
            for (size_t k = 0; k + 1 < groups; k++) {
                const size_t end = call.run_ends[k];
                if (end > 0) advance += micros(now - call.prepared[end - 1]);
            }
            add(ADVANCE_US, advance);
            return;
        }
        // Live: in order, above the group before.
        const size_t g = call.group;
        if (call.last_sent) {
            const auto [before, value] = *call.last_sent;
            if (g <= before || fence <= value) {
                add(ORDER_BAD, 1);
                said("order_violations", std::format("group {} sent after group {} (fence {} after {}) on host queue {}",
                                                     g, before, fence, value, queue));
            }
        }
        call.last_sent = std::make_pair(g, fence);
        call.sends.push_back(now);
        // What follows, with this group's steps as they were done.
        const size_t end = g + 1 < call.bounds.size() ? call.bounds[g + 1] : call.n;
        if (end >= call.n) return;
        // The call's title lists, alive for the call (execute holds them);
        // the later groups' are not detached yet.
        const std::span<const void* const> rest_lists(call.lists + end, call.n - end);
        Prefix p;
        p.take(summary(runs, std::nullopt));
        // The writes as declared at preparing: shaders', card copies', closed
        // ranges (as the other copy's), read-backs.
        const std::vector<Declared> declared = declared_writes(runs);
        const std::vector<Closed> closed = closed_ranges(runs);
        std::vector<Owned> more;
        for (const Declared& d : declared) {
            const size_t o = key_of(d.copy);
            for (const auto& [a, b] : d.ranges) more.emplace_back(o, a, b);
        }
        for (const Owned& c : closed_in_line(closed)) more.push_back(c);
        std::vector<Range> joined;
        joined.reserve(more.size());
        for (const auto& [o, a, b] : more) joined.emplace_back(a, b);
        join_ranges(p.written, joined);
        join_copy_ranges(p.by_copy, more);
        std::vector<Summary> rest;
        rest.reserve(rest_lists.size());
        for (const void* l : rest_lists) rest.push_back(summary(hosts_of(l), std::nullopt));
        if (const std::optional<size_t> why = rest_reason(p, rest)) {
            add(DEP_UNSENT, 1);
            said("sent_with_unsent_dependency",
                 std::format("group {} of {}: {}", g, call.bounds.size() - 1, reason_name(*why)));
        }
    }();
    if (mode() == LIVE) add(PLAN_US, micros(Clock::now() - checking));
}

// The queue's signal: the title signals queue `title_queue`.
void title_signal(size_t title_queue) {
    if (mode() != LIVE) return;
    if (title_queue != 0 && CALL_QUEUE.load(std::memory_order_relaxed) == title_queue &&
        PENDING.load(std::memory_order_relaxed) > 0) {
        add(SIGNAL_EARLY, 1);
        said("fence_before_last_group",
             std::format("{} groups of the call unsent", PENDING.load(std::memory_order_relaxed)));
    }
}

}  // namespace vicious::gpu::host::sendprep

// sendprep::execute of title lists `lists` to host queue `to` (the title's
// queue `title_queue`): 1 if it took them; 0 without a host, or if the send
// failed with an exception.
extern "C" int32_t vicious_gpu_sendprep_execute(const void* const* lists, size_t n, size_t to, size_t title_queue) {
    using namespace vicious::gpu::host;
    const Host* h = host();
    if (!h) return 0;
    const std::span<const void* const> items =
        n == 0 || !lists ? std::span<const void* const>() : std::span<const void* const>(lists, n);
    // Its plan reads what the lists ask (a heap pass still on its thread
    // adds to that).
    vicious::gpu::draw::heap_pass_join(nullptr);
    try {
        return sendprep::execute(*h, items, to, title_queue) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

// sendprep::title_signal: the title's queue `title_queue` signals.
extern "C" void vicious_gpu_sendprep_title_signal(size_t title_queue) {
    try {
        vicious::gpu::host::sendprep::title_signal(title_queue);
    } catch (...) {
    }
}
