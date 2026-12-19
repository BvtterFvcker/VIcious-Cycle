// The line of submissions sent ahead: the relay's marks and counts, what a flight declared and frees as
// it lands, what lists touch for the order between the host queues, the
// line itself and the settles' counts, the order of the card's copies
// behind the flights, and what blocks a submission until flights land.
#include "gpu/host/host.h"

#include <algorithm>
#include <atomic>
#include <span>
#include <numeric>
#include <shared_mutex>
#include <unordered_set>

namespace vicious::gpu::host {

bool late() {
    static const bool on = !env_set("VICIOUS_GPU_TIMING");
    return on;
}

std::condition_variable RELAY_MOVED;
std::condition_variable LINE_LANDED;
Locked<uint64_t> QUEUE_ORDER;
Locked<std::optional<FetchMark>> RELAY_FETCH;
std::atomic<uint64_t> RELAY_STATS[5] = {};
std::atomic<uint64_t> INFLIGHT_STATS[4] = {};

uint64_t fallback_fetched_mark(bool inflight, uint64_t after, std::optional<uint64_t> landed) {
    if (!inflight) return after;
    if (landed) return std::min(*landed, after);
    return 0;
}

uint32_t inflight_raise(uint32_t landed, uint32_t k) {
    const uint32_t next = k + 1;
    return int32_t(next - landed) > 0 ? next : landed;
}

void inflight_tickets_landed(std::span<const CardPlan* const> plans) {
    auto work = CARD_WORK.lock();
    if (!work->has_value()) return;
    const size_t dwords = size_t(std::get<2>((*work)->differs) / 4);
    if (!(*work)->inflight) return;
    CardInflight& inflight = *(*work)->inflight;
    // The mapping of the tickets; these plans' fetches have run.
    const uint32_t* table = reinterpret_cast<const uint32_t*>(std::get<1>(inflight.table)) + 1;
    for (const CardPlan* plan : plans) {
        if (!plan->inflight) continue;
        for (const CardRange& r : plan->ranges) {
            if (!r.compared) continue;
            for (uint32_t p = 0; p < r.span.pieces; p++) {
                const size_t at = size_t(r.at + p);
                if (at >= dwords) continue;
                const uint32_t k = table[at];
                if (k != INFLIGHT_NONE) inflight.landed = inflight_raise(inflight.landed, k);
            }
        }
    }
    // Every flight still to land was sent after these: what fetches the old
    // way brought up to them concerns none of them.
    if (!plans.empty()) {
        uint64_t last = 0;
        for (const CardPlan* plan : plans) last = std::max(last, plan->sent_as);
        std::erase_if(inflight.brought, [&](const auto& b) { return std::get<3>(b) <= last; });
    }
}

size_t landable(std::span<const std::optional<std::pair<size_t, uint64_t>>> line, std::array<uint64_t, 2> completed) {
    for (size_t i = 0; i < line.size(); i++) {
        if (line[i] && line[i]->second > completed[line[i]->first]) return i;
    }
    return line.size();
}

std::unordered_set<std::pair<size_t, uint32_t>, PairHash> flagged_pieces(
    std::span<const std::tuple<size_t, uint32_t, bool>> flags) {
    std::unordered_set<std::pair<size_t, uint32_t>, PairHash> out;
    for (const auto& [copy, piece, flagged] : flags) {
        if (flagged) out.emplace(copy, piece);
    }
    return out;
}

std::vector<Closed> closed_ranges(std::span<const HostList* const> runs) {
    std::vector<Closed> out;
    for (const HostList* list : runs) {
        auto card_closed = list->card_closed.lock();
        for (const auto& [copy, address, len, from] : *card_closed) {
            const Range range{address, address + len};
            auto found = std::find_if(out.begin(), out.end(), [&](const Closed& c) {
                return c.copy == copy && c.from == from;
            });
            if (found != out.end()) {
                if (std::find(found->ranges.begin(), found->ranges.end(), range) == found->ranges.end()) {
                    found->ranges.push_back(range);
                }
            } else {
                out.push_back(Closed{copy, {range}, from});
            }
        }
    }
    return out;
}

std::vector<std::tuple<size_t, size_t, size_t>> closed_in_line(std::span<const Closed> closed) {
    std::vector<std::tuple<size_t, size_t, size_t>> out;
    for (const Closed& c : closed) {
        for (const auto& [a, b] : c.ranges) out.emplace_back(size_t(c.from.get()), a, b);
    }
    return out;
}

void release(const Flight& flight) {
    std::vector<Declared> all = flight.back;
    for (const Closed& c : flight.closed) {
        auto found = std::find_if(all.begin(), all.end(), [&](const Declared& d) { return d.copy == c.copy; });
        if (found != all.end()) {
            for (const Range& range : c.ranges) {
                if (std::find(found->ranges.begin(), found->ranges.end(), range) != found->ranges.end()) {
                    const uint64_t number = flight.number;
                    mirror::shadow_race(1, [&] {
                        return std::format("flight {}: {} both written and closed, or closed twice", number,
                                           hex_range(range));
                    });
                } else {
                    found->ranges.push_back(range);
                }
            }
        } else {
            all.push_back(Declared{c.copy, c.ranges});
        }
    }
    for (const Declared& d : all) d.copy->copy_back_done(d.ranges);
#ifdef VICIOUS_DIAGNOSTICS
    std::vector<std::pair<const ShadowRef*, Range>> open;
    for (const Declared& d : all) {
        for (const Range& range : d.ranges) {
            if (!d.copy->holds(range)) open.emplace_back(&d.copy, range);
        }
    }
    if (open.empty()) return;
    auto held_line = line();
    for (const auto& [copy, range] : open) {
        std::optional<uint64_t> held;
        for (const Late& item : held_line->line) {
            const Flight* f = std::get_if<Flight>(&item);
            if (!f) continue;
            const bool in_back = std::any_of(f->back.begin(), f->back.end(), [&](const Declared& d) {
                return d.copy == *copy && std::find(d.ranges.begin(), d.ranges.end(), range) != d.ranges.end();
            });
            const bool in_closed = std::any_of(f->closed.begin(), f->closed.end(), [&](const Closed& c) {
                return c.copy == *copy && std::find(c.ranges.begin(), c.ranges.end(), range) != c.ranges.end();
            });
            if (in_back || in_closed) {
                held = f->number;
                break;
            }
        }
        if (held) {
            const uint64_t number = flight.number, later = *held;
            mirror::shadow_race(0, [&] {
                return std::format("flight {} released {}, which flight {} in the air declared", number,
                                   hex_range(range), later);
            });
        }
    }
#endif
}

bool flight_effects(const Sent& sent, std::span<const list::Detached> lists, std::span<const size_t> order) {
    if (!queue::ahead::on()) return false;
    if (sent.card || !sent.back.empty() || !sent.closed.empty() || !sent.backs.empty()) return true;
    for (size_t i : order) {
        auto d = host_of(lists[i])->deferred();
        if (!d->texture_backs.empty() || !d->readback_backs.empty() || !d->backs.empty()) return true;
    }
    return false;
}

// ---- what lists touch ----

Touch Touch::of(std::span<const HostList* const> runs, const CardPlan* card, const PreludeNotes& noted, uint64_t from) {
    Touch t;
    t.from = from;
    auto add = [](FastMap<size_t, std::vector<Range>>& to, size_t shadow, size_t at, size_t end) {
        to[shadow].emplace_back(at, end);
    };
    for (const HostList* list : runs) {
        {
            auto named = list->named.lock();
            for (const auto& [key, n] : *named) t.textures.try_emplace(key, TexUse{false, false}).first->second.write |= n.write;
        }
        {
            auto deferred = list->deferred();
            for (const Step& step : deferred->copies) {
                if (const auto* s = std::get_if<StepRefresh>(&step)) {
                    add(t.reads, size_t(s->shadow.get()), s->address, s->address + s->len);
                } else if (const auto* se = std::get_if<StepExact>(&step)) {
                    add(t.reads, size_t(se->shadow.get()), se->address, se->address + se->len);
                } else if (const auto* sg = std::get_if<StepGpuWrite>(&step)) {
                    add(t.writes, size_t(sg->shadow.get()), sg->address, sg->address + sg->len);
                }
            }
            for (const auto& [key, copy] : deferred->copies_held) t.held.insert(key);
        }
        {
            auto card_declared = list->card_declared.lock();
            for (const auto& [copy, address, len] : *card_declared) {
                add(t.writes, size_t(copy.get()), address, address + len);
            }
        }
        {
            auto card_closed = list->card_closed.lock();
            for (const auto& [copy, address, len, from_copy] : *card_closed) {
                add(t.writes, size_t(copy.get()), address, address + len);
                add(t.steps, size_t(from_copy.get()), address, address + len);
            }
        }
        {
            auto card_reads = list->card_reads.lock();
            for (const auto& [copy, at, end] : *card_reads) add(t.steps, copy, at, end);
        }
    }
    for (size_t key : noted.moves) t.textures.try_emplace(key, TexUse{false, false}).first->second.bracket = true;
    t.fills.insert(noted.read.begin(), noted.read.end());
    if (card) {
        for (const CardRange& r : card->ranges) t.card.insert(size_t(r.shadow.get()));
    }
    for (auto* map : {&t.reads, &t.writes, &t.steps}) {
        for (auto& [key, ranges] : *map) ranges = mirror::shadow_joined(std::move(ranges));
    }
    return t;
}

bool Touch::names(size_t shadow) const {
    return held.contains(shadow) || reads.contains(shadow) || writes.contains(shadow) || steps.contains(shadow) ||
           card.contains(shadow) || fills.contains(shadow);
}

Shared meet(const Touch& a, const Touch& b) {
    Shared s;
    for (const auto& [k, u] : a.textures) {
        auto v = b.textures.find(k);
        if (v == b.textures.end()) continue;
        if (u.write || v->second.write) {
            s.order = true;
            s.textures = true;
        } else if (u.bracket || v->second.bracket) {
            s.order = true;
        }
    }
    for (int side = 0; side < 2; side++) {
        const Touch& x = side == 0 ? a : b;
        const Touch& y = side == 0 ? b : a;
        for (const auto& [k, w] : x.writes) {
            auto r = y.reads.find(k);
            auto rw = y.writes.find(k);
            if ((r != y.reads.end() && ranges_meet(r->second, w)) ||
                (rw != y.writes.end() && ranges_meet(rw->second, w))) {
                s.order = true;
                s.ranges = true;
            }
            auto st = y.steps.find(k);
            if ((st != y.steps.end() && ranges_meet(st->second, w)) || y.card.contains(k) || y.fills.contains(k)) {
                s.order = true;
            }
        }
        for (size_t k : x.fills) {
            if (y.card.contains(k)) {
                s.order = true;
                break;
            }
        }
    }
    if (!a.card.empty() && !b.card.empty()) s.order = true;
    s.held = std::any_of(a.held.begin(), a.held.end(), [&](size_t k) { return b.names(k); }) ||
             std::any_of(b.held.begin(), b.held.end(), [&](size_t k) { return a.names(k); });
    return s;
}

uint32_t untold(const Touch& t, const Touch& newest) {
    uint32_t n = 0;
    for (const auto& [k, u] : t.textures) {
        if (u.bracket && !u.write && !newest.textures.contains(k)) n++;
    }
    return n;
}

uint32_t bracketed(const Touch& t, const Touch& f, uint64_t floor) {
    const bool into = floor > f.from;
    uint32_t n = 0;
    for (const auto& [k, u] : f.textures) {
        if (u.bracket && (into || !u.write) && !t.textures.contains(k)) n++;
    }
    return n;
}

std::pair<uint64_t, std::optional<std::pair<uint64_t, std::array<uint32_t, 2>>>> across(
    size_t queue, const Touch& t, std::span<const std::pair<uint64_t, const Touch*>> flights, uint64_t waited,
    uint64_t floor) {
    uint64_t shared = 0;
    uint64_t pairs[3] = {0, 0, 0};
    uint64_t latest = 0;
    std::array<uint32_t, 2> found{0, 0};
    for (const auto& [fence, other] : flights) {
        if (!other) {
            shared = fence;
            continue;
        }
        const Shared s = meet(t, *other);
        if (s.order) shared = fence;
        pairs[0] += s.textures ? 1 : 0;
        pairs[1] += s.ranges ? 1 : 0;
        pairs[2] += s.held ? 1 : 0;
        if (fence > waited) {
            const uint32_t n = bracketed(t, *other, floor);
            if (n > 0) {
                latest = fence;
                found[1] += n;
            }
        }
    }
    vicious_gpu_queues_unordered(queue, pairs[0], pairs[1], pairs[2]);
    if (!flights.empty() && flights.back().second && flights.back().first > waited) {
        const uint32_t n = untold(t, *flights.back().second);
        if (n > 0) {
            latest = flights.back().first;
            found[0] = n;
        }
    }
    std::optional<std::pair<uint64_t, std::array<uint32_t, 2>>> out;
    if (latest > 0) out.emplace(latest, found);
    return {shared, out};
}

bool ranges_meet(std::span<const Range> ranges, std::span<const Range> other) {
    return std::any_of(other.begin(), other.end(), [&](const Range& r) { return touches(ranges, r.first, r.second); });
}

// ---- the line ----

Locked<Line> LINE;
std::condition_variable LINE_MOVED;

Locked<Line>::Guard line() { return LINE.lock(); }

std::atomic<uint64_t> LATE_STATS[18] = {};
std::atomic<uint64_t> LATE_WAITED[11] = {};

#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> READ_SETTLES[10] = {};
std::atomic<uint64_t> READ_FIRST[8] = {};

void read_first(const Step& step, std::span<const Range> written,
                std::span<const std::tuple<size_t, size_t, size_t>> by_copy) {
    size_t kind = 5, from = 0, len = 0;
    if (const auto* s = std::get_if<StepFill>(&step)) {
        bool only = false;
        if (ShadowRef c = mirror::shadow_find(s->src, s->len)) {
            const size_t owner = size_t(c.get());
            only = std::all_of(by_copy.begin(), by_copy.end(), [&](const auto& e) {
                const auto& [o, a, b] = e;
                return !(a < s->src + s->len && s->src < b) || o == owner;
            });
        }
        kind = only ? 0 : 1;
        from = s->src;
        len = s->len;
    } else if (const auto* sc = std::get_if<StepCopy>(&step)) {
        kind = 2;
        from = sc->src;
        len = sc->len;
    } else if (const auto* sh = std::get_if<StepHostRead>(&step)) {
        kind = 3;
        from = sh->address;
        len = sh->len;
    } else if (const auto* sr = std::get_if<StepRefresh>(&step)) {
        kind = 4;
        from = sr->address;
        len = sr->len;
    } else if (const auto* se = std::get_if<StepExact>(&step)) {
        kind = 4;
        from = se->address;
        len = se->len;
    }
    READ_FIRST[kind].fetch_add(1, std::memory_order_relaxed);
    READ_FIRST[6].fetch_add(len, std::memory_order_relaxed);
    size_t met = 0;
    for (const Range& r : written) {
        if (r.first < from + len && from < r.second) met += r.second - r.first;
    }
    READ_FIRST[7].fetch_add(met, std::memory_order_relaxed);
}

uint64_t ReadSettle::flying() {
    auto held = line();
    return uint64_t(std::count_if(held->line.begin(), held->line.end(),
                                  [](const Late& l) { return std::holds_alternative<Flight>(l); }));
}

ReadSettle ReadSettle::begin(std::span<const HostList* const> runs) {
    READ_SETTLES[1].fetch_add(flying(), std::memory_order_relaxed);
    std::vector<Range> written;
    std::vector<std::tuple<size_t, size_t, size_t>> by_copy;
    {
        auto held = line();
        written = held->written;
        by_copy = held->by_copy;
    }
    std::optional<uint64_t> before;
    uint64_t total = 0;
    for (const HostList* list : runs) {
        auto deferred = list->deferred();
        for (const Step& step : deferred->copies) {
            if (!before && blocked_by_steps(written, by_copy, std::span(&step, 1))) {
                before = total;
                read_first(step, written, by_copy);
            }
            total += 1;
        }
    }
    READ_SETTLES[8].fetch_add(before.value_or(total), std::memory_order_relaxed);
    READ_SETTLES[9].fetch_add(total, std::memory_order_relaxed);
    return ReadSettle{std::chrono::steady_clock::now(), RELAY_STATS[3].load(std::memory_order_relaxed)};
}

void ReadSettle::end() const {
    const uint64_t left = flying();
    READ_SETTLES[0].fetch_add(1, std::memory_order_relaxed);
    READ_SETTLES[2].fetch_add(left, std::memory_order_relaxed);
    READ_SETTLES[3].fetch_add(
        uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count()),
        std::memory_order_relaxed);
    const uint64_t now = RELAY_STATS[3].load(std::memory_order_relaxed);
    READ_SETTLES[4].fetch_add(now > fetching ? now - fetching : 0, std::memory_order_relaxed);
    READ_SETTLES[5].fetch_add(left == 0 ? 1 : 0, std::memory_order_relaxed);
}
#endif

// ---- what the flights in the air write, for threads outside the line ----

namespace {

struct InAir {
    std::shared_mutex lock;
    std::vector<Range> written;
    std::vector<std::tuple<size_t, size_t, size_t>> by_copy;
    // Bumped (under the lock) at each change: a reader's own copy of the
    // ranges is current while its version is this one.
    std::atomic<uint64_t> version{1};
};

// VICIOUS_INAIR_COPIES (on unless 0): the recording threads read the ranges
// from a copy of their own, taken again only after a change, instead of
// taking the shared lock at every check.
bool inair_copies_on() {
    static const bool on = [] {
        const std::string v = env("VICIOUS_INAIR_COPIES");
        const bool o = v != "0";
        logf(Level::Info, TARGET, "flights: in-air writes read from each thread's own copy (VICIOUS_INAIR_COPIES) on={}", o);
        return o;
    }();
    return on;
}

// A recording thread's copy of the ranges in the air.
struct InAirCopy {
    uint64_t version = 0;
    std::vector<Range> written;
    std::vector<std::tuple<size_t, size_t, size_t>> by_copy;
};

InAir& in_air() {
    static InAir at;
    return at;
}

}  // namespace

void in_air_changed(std::span<const Range> written, std::span<const std::tuple<size_t, size_t, size_t>> by_copy) {
    InAir& now = in_air();
    std::unique_lock guard(now.lock);
    now.written.assign(written.begin(), written.end());
    now.by_copy.assign(by_copy.begin(), by_copy.end());
    now.version.fetch_add(1, std::memory_order_release);
}

namespace {

// This thread's copy of the ranges, taken again when they changed.
const InAirCopy& in_air_copy() {
    thread_local InAirCopy mine;
    InAir& now = in_air();
    if (mine.version != now.version.load(std::memory_order_acquire)) {
        std::shared_lock guard(now.lock);
        mine.written.assign(now.written.begin(), now.written.end());
        mine.by_copy.assign(now.by_copy.begin(), now.by_copy.end());
        mine.version = now.version.load(std::memory_order_relaxed);
    }
    return mine;
}

bool only_owner(std::span<const std::tuple<size_t, size_t, size_t>> by_copy, size_t owner, size_t from, size_t to) {
    return std::all_of(by_copy.begin(), by_copy.end(), [&](const auto& e) {
        const auto& [o, a, b] = e;
        return !(a < to && from < b) || o == owner;
    });
}

}  // namespace

bool flights_write(size_t from, size_t to) {
    if (inair_copies_on()) return touches(in_air_copy().written, from, to);
    InAir& now = in_air();
    std::shared_lock guard(now.lock);
    return touches(now.written, from, to);
}

bool flights_write_only(const mirror::Shadow* copy, size_t from, size_t to) {
    const size_t owner = size_t(copy);
    if (inair_copies_on()) return only_owner(in_air_copy().by_copy, owner, from, to);
    InAir& now = in_air();
    std::shared_lock guard(now.lock);
    return only_owner(now.by_copy, owner, from, to);
}

bool fill_late() { return late(); }

std::atomic<uint64_t> FILL_LATE[6] = {};
std::atomic<uint64_t> CONSTANTS_IN_PLACE{0};
std::atomic<uint64_t> CARD_CONSTANTS[12] = {};

// ---- the card's copies in queue order behind the flights ----

bool copy_late() { return late(); }

bool refresh_late() { return late(); }

thread_local std::vector<CardCopy> CARD_COPIES;
thread_local std::unordered_map<size_t, Planned> PLANNED;

bool planned(const Step& step) { return !PLANNED.empty() && PLANNED.contains(size_t(&step)); }

std::atomic<uint64_t> CARD_ORDER[10] = {};
std::atomic<uint64_t> RECHECK[9] = {};

#ifdef VICIOUS_DIAGNOSTICS
namespace {

std::string copy_place(const mirror::Shadow& c) {
    return std::format("{:#x}+{:#x}{}", c.start, c.len, c.card ? " on the card" : "");
}

std::vector<std::string> met_words(std::span<const std::tuple<size_t, size_t, size_t>> by_copy,
                                   const std::function<bool(size_t, size_t)>& meets) {
    std::vector<std::string> met;
    for (const auto& [o, a, b] : by_copy) {
        if (meets(a, b)) met.push_back(std::format("{:#x}..{:#x} by {:#x}", a, b, o));
    }
    return met;
}

}  // namespace

void say_blocked_copy(const HostList& list, size_t dst, size_t src, size_t len,
                      std::span<const std::tuple<size_t, size_t, size_t>> by_copy, const char* why) {
    static Locked<std::vector<std::tuple<size_t, size_t, size_t>>> said;
    {
        auto s = said.lock();
        const auto key = std::make_tuple(dst, src, len);
        if (s->size() >= 24 || std::find(s->begin(), s->end(), key) != s->end()) return;
        s->push_back(key);
    }
    auto span = [&](size_t at) -> std::optional<std::string> {
        ShadowRef c = mirror::shadow_find(at, len);
        if (!c) return std::nullopt;
        return copy_place(*c);
    };
    const auto met = met_words(by_copy, [&](size_t a, size_t b) {
        return (a < src + len && src < b) || (a < dst + len && dst < b);
    });
    std::vector<std::string> pipelines;
    {
        auto names = list.pipelines.lock();
        for (const std::string& n : *names) {
            if (pipelines.size() >= 4) break;
            pipelines.push_back(n);
        }
    }
    logf(Level::Debug, TARGET,
         "settles: a title buffer copy reads or writes bytes flights' shaders write (the first 24) dst={:#x} src={:#x} "
         "len={} source={} destination={} met={} pipelines={} on_card={} why_not={}",
         dst, src, len, debug_opt_str(span(src)), debug_opt_str(span(dst)), debug_str_list(met),
         debug_str_list(pipelines), why == nullptr, debug_str(why ? why : ""));
}

void say_blocked_refresh(const mirror::Shadow& copy, size_t from, size_t to,
                         std::span<const std::tuple<size_t, size_t, size_t>> by_copy, const char* why) {
    static Locked<std::vector<std::tuple<uint64_t, size_t, size_t>>> said;
    {
        auto s = said.lock();
        const auto key = std::make_tuple(uint64_t(copy.start), from, to);
        if (s->size() >= 24 || std::find(s->begin(), s->end(), key) != s->end()) return;
        s->push_back(key);
    }
    const auto met = met_words(by_copy, [&](size_t a, size_t b) { return a < to && from < b; });
    logf(Level::Debug, TARGET,
         "settles: a refresh meets bytes another copy's shaders write (the first 24) copy={} id={:#x} "
         "range={:#x}..{:#x} met={} on_card={} why_not={}",
         copy_place(copy), size_t(&copy), from, to, debug_str_list(met), why == nullptr, debug_str(why ? why : ""));
}
#endif

void plan_card_order(std::span<const HostList* const> runs) {
    VICIOUS_GPU_ZONE("plan_card_order");
    PLANNED.clear();
    CARD_COPIES.clear();
    if (!(copy_late() || refresh_late() || fill_late())) return;
    const bool card = CARD_WORK.lock()->has_value();
    std::vector<Range> written;
    std::vector<std::tuple<size_t, size_t, size_t>> by_copy;
    std::vector<std::pair<size_t, ShadowRef>> owners;
    {
        auto held = line();
        if (held->written.empty()) return;
        auto own = [&](const ShadowRef& shadow) {
            const size_t key = size_t(shadow.get());
            if (std::none_of(owners.begin(), owners.end(), [&](const auto& o) { return o.first == key; })) {
                owners.emplace_back(key, shadow);
            }
        };
        for (const Late& item : held->line) {
            const Flight* flight = std::get_if<Flight>(&item);
            if (!flight) continue;
            for (const Declared& d : flight->back) own(d.copy);
            for (const Closed& c : flight->closed) own(c.from);
        }
        written = held->written;
        by_copy = held->by_copy;
    }
    auto any_written = [&](size_t from, size_t to) { return touches(written, from, to); };
    struct Item {
        size_t list;
        size_t at;
        uint8_t kind;
        size_t from;
        size_t to;
        size_t src;
        ShadowRef shadow;
    };
    std::vector<Item> items;
    for (size_t i = 0; i < runs.size(); i++) {
        auto deferred = runs[i]->deferred();
        for (const Step& step : deferred->copies) {
            const size_t at = size_t(&step);
            auto item = [&](uint8_t kind, size_t from, size_t len, size_t src, ShadowRef shadow) {
                items.push_back(Item{i, at, kind, from, from + len, src, std::move(shadow)});
            };
            if (const auto* s = std::get_if<StepCopy>(&step)) {
                item(0, s->dst, s->len, s->src, {});
            } else if (const auto* sf = std::get_if<StepFill>(&step)) {
                item(1, sf->src, sf->len, sf->dst, {});
            } else if (const auto* sr = std::get_if<StepRefresh>(&step)) {
                item(2, sr->address, sr->len, 0, sr->shadow);
            } else if (const auto* se = std::get_if<StepExact>(&step)) {
                item(3, se->address, se->len, 0, se->shadow);
            } else if (const auto* sh = std::get_if<StepHostRead>(&step)) {
                item(3, sh->address, sh->len, 0, {});
            } else if (const auto* sg = std::get_if<StepGpuWrite>(&step)) {
                item(4, sg->address, sg->len, 0, sg->shadow);
            } else if (std::holds_alternative<StepRun>(step)) {
                item(5, 0, 0, 0, {});
            }
        }
    }
    std::unordered_map<size_t, std::vector<std::tuple<size_t, size_t, size_t>>> gpu_writes;
    for (const Item& t : items) {
        if (t.kind == 4 && t.shadow) gpu_writes[size_t(t.shadow.get())].emplace_back(t.list, t.from, t.to);
    }
    auto shaders_write = [&](size_t copy, size_t before_list, size_t from, size_t to) {
        auto w = gpu_writes.find(copy);
        if (w == gpu_writes.end()) return false;
        return std::any_of(w->second.begin(), w->second.end(), [&](const auto& e) {
            const auto& [l, a, b] = e;
            return l < before_list && a < to && from < b;
        });
    };
    if (std::any_of(items.begin(), items.end(), [](const Item& t) { return t.kind == 5; })) return;
    if (fill_late()) {
        const size_t met = size_t(std::count_if(items.begin(), items.end(), [&](const Item& t) {
            return t.kind == 1 && any_written(t.from, t.to);
        }));
        FILL_LATE[3].fetch_add(met, std::memory_order_relaxed);
    }
    auto one_owner = [&](size_t from, size_t to) -> std::optional<size_t> {
        std::optional<size_t> first;
        for (const auto& [o, a, b] : by_copy) {
            if (!(a < to && from < b)) continue;
            if (!first) {
                first = o;
            } else if (o != *first) {
                return std::nullopt;
            }
        }
        return first;
    };
    auto usable = [](const mirror::Shadow& c, size_t from, size_t len) {
        return !c.fed && c.offset_in(from).has_value() && c.left(from) >= len;
    };
    auto key = [](const ShadowRef& c) { return size_t(c.get()); };
    std::unordered_map<size_t, Planned> plan;
    std::vector<size_t> reads;
    std::vector<size_t> writes;
    auto take = [&](std::span<const size_t> from, size_t to) {
        const bool met = std::any_of(from.begin(), from.end(), [&](size_t f) {
            return std::find(writes.begin(), writes.end(), f) != writes.end() || f == to;
        });
        if (met || std::find(reads.begin(), reads.end(), to) != reads.end()) return false;
        reads.insert(reads.end(), from.begin(), from.end());
        writes.push_back(to);
        return true;
    };
    for (size_t n = 0; n < items.size(); n++) {
        const Item& t = items[n];
        if (t.kind == 1 && fill_late()) {
            const size_t src = t.from, len = t.to - t.from, dst = t.src;
            if (!any_written(src, src + len)) continue;
            bool planned_fill = false;
            if (auto owner = one_owner(src, src + len)) {
                ShadowRef shadow = mirror::shadow_find(src, len);
                if (shadow && key(shadow) == *owner && usable(*shadow, src, len)) {
                    if (auto from = shadow->offset_in(src)) {
                        if (auto chunk = runs[t.list]->fill_chunk(dst, len)) {
                            if (!shaders_write(*owner, t.list, src, src + len)) {
                                plan[t.at] = PlannedFill{shadow, std::move(chunk->first), chunk->second, *from, t.list,
                                                         src, src + len};
                                planned_fill = true;
                            }
                        }
                    }
                }
            }
            if (!planned_fill) plan[t.at] = PlannedWait{t.list, src, src + len};
        } else if (t.kind == 0 && copy_late() && card) {
            const size_t dst = t.from, src = t.src, len = t.to - t.from;
            if (!any_written(src, src + len) && !any_written(dst, dst + len)) continue;
            const char* why = nullptr;
            std::optional<Planned> made;
            [&] {
                if (touches(written, dst, dst + len)) {
                    why = "flights write its destination";
                    return;
                }
                ShadowRef source = mirror::shadow_find(src, len);
                if (!source) {
                    why = "no host copy of its source";
                    return;
                }
                ShadowRef dest = mirror::shadow_find(dst, len);
                if (!dest) {
                    why = "no host copy of its destination";
                    return;
                }
                if (!usable(*source, src, len) || !usable(*dest, dst, len) || key(source) == key(dest)) {
                    why = "the fed heap's copy, too short, or the same copy";
                    return;
                }
                for (const auto& [o, a, b] : by_copy) {
                    if (a < src + len && src < b && o != key(source)) {
                        why = "another copy's shaders write its source";
                        return;
                    }
                }
                std::vector<std::tuple<ShadowRef, size_t, size_t>> extra;
                for (size_t m = 0; m < items.size(); m++) {
                    if (m == n) continue;
                    const Item& u = items[m];
                    if (m > n && u.kind == 0 && u.src < dst + len && dst < u.src + (u.to - u.from)) {
                        why = "another title buffer copy after it reads its destination";
                        return;
                    }
                    if (!(u.from < dst + len && dst < u.to)) continue;
                    if ((u.kind == 2 || u.kind == 4) && u.shadow && key(u.shadow) == key(dest)) continue;
                    if (u.kind == 1 && m < n && !(fill_late() && any_written(u.from, u.to))) continue;
                    if ((u.kind == 2 || u.kind == 3) && m < n) continue;
                    if (u.kind == 2 && u.shadow) {
                        const ShadowRef& c = u.shadow;
                        if (key(c) == key(source)) {
                            why = "its source's copy holds its destination's bytes";
                            return;
                        }
                        if (std::any_of(extra.begin(), extra.end(), [&](const auto& e) { return key(std::get<0>(e)) == key(c); })) {
                            continue;
                        }
                        const size_t start = size_t(c->start), cn = size_t(c->len);
                        const size_t a = std::max(dst, start), b = std::min(dst + len, start + cn);
                        if (a >= b || !usable(*c, a, b - a)) {
                            why = "another copy over its destination is the fed heap's, or too short";
                            return;
                        }
                        extra.emplace_back(c, a, b);
                        continue;
                    }
                    switch (u.kind) {
                        case 4: why = "another copy's shaders write its destination in this submission"; return;
                        case 0: why = "another title buffer copy writes its destination"; return;
                        case 1: why = "a fill after it reads its destination"; return;
                        case 3: why = "a texture, a read on the CPU or an exact refresh after it reads its destination"; return;
                        default: why = "another step of the submission touches its destination"; return;
                    }
                }
                std::vector<size_t> tos{key(dest)};
                for (const auto& e : extra) tos.push_back(key(std::get<0>(e)));
                const bool met = std::any_of(tos.begin(), tos.end(), [&](size_t to) {
                    return to == key(source) || std::find(reads.begin(), reads.end(), to) != reads.end();
                });
                if (met || std::find(writes.begin(), writes.end(), key(source)) != writes.end()) {
                    why = "its copies meet another card copy of the list";
                    return;
                }
                const size_t from_key = key(source);
                for (size_t to : tos) take(std::span(&from_key, 1), to);
                made = PlannedCopy{std::move(source), std::move(dest), src, len, std::move(extra)};
            }();
#ifdef VICIOUS_DIAGNOSTICS
            say_blocked_copy(*runs[t.list], dst, src, len, by_copy, made ? nullptr : why);
#endif
            if (made) {
                plan[t.at] = std::move(*made);
            } else {
                CARD_ORDER[2].fetch_add(1, std::memory_order_relaxed);
            }
        } else if (t.kind == 2 && refresh_late() && card) {
            if (!t.shadow) continue;
            const ShadowRef& copy = t.shadow;
            const size_t from = t.from, to = t.to;
            const size_t mine = key(copy);
            if (!touches_other(written, by_copy, mine, from, to)) continue;
            const char* why = nullptr;
            std::optional<Planned> made;
            [&] {
                std::vector<std::tuple<ShadowRef, size_t, size_t>> pieces;
                std::vector<size_t> sources;
                for (const auto& [o, wa, wb] : by_copy) {
                    if (!(o != mine && wa < to && from < wb)) continue;
                    const size_t a = std::max(wa, from), b = std::min(wb, to);
                    if (o == 0) {
                        why = "a read-back writes those bytes";
                        return;
                    }
                    for (const auto& [p, c, d] : by_copy) {
                        if (p != o && c < b && a < d) {
                            why = "two copies' shaders write the same bytes";
                            return;
                        }
                    }
                    auto w = std::find_if(owners.begin(), owners.end(), [&](const auto& e) { return e.first == o; });
                    if (w == owners.end()) {
                        why = "the writing flight is being landed";
                        return;
                    }
                    const ShadowRef& source = w->second;
                    if (!usable(*source, a, b - a) || !usable(*copy, a, b - a)) {
                        why = "the fed heap's copy, or too short";
                        return;
                    }
                    if (shaders_write(mine, SIZE_MAX, a, b)) {
                        why = "its own shaders write those bytes in this submission";
                        return;
                    }
                    sources.push_back(o);
                    pieces.emplace_back(source, a, b);
                }
                if (!take(sources, mine)) {
                    why = "its copies meet another card copy of the list";
                    return;
                }
                made = PlannedRefresh{std::move(pieces)};
            }();
#ifdef VICIOUS_DIAGNOSTICS
            say_blocked_refresh(*copy, from, to, by_copy, made ? nullptr : why);
#endif
            if (made) {
                plan[t.at] = std::move(*made);
            } else {
                CARD_ORDER[5].fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
    PLANNED = std::move(plan);
}

bool recheck_plan() {
    auto stale = [](mirror::Shadow& w, size_t a, size_t n, size_t kind) {
        auto why = w.stale_why(a, n);
        if (!why) return false;
        RECHECK[kind * 3 + *why].fetch_add(1, std::memory_order_relaxed);
        return true;
    };
    const size_t before = PLANNED.size();
    std::vector<std::pair<size_t, Planned>> waits;
    for (auto it = PLANNED.begin(); it != PLANNED.end();) {
        bool keep = true;
        if (const auto* p = std::get_if<PlannedCopy>(&it->second)) {
            keep = !stale(*p->source, p->src, p->len, 0);
        } else if (const auto* pf = std::get_if<PlannedFill>(&it->second)) {
            if (stale(*pf->shadow, pf->src_from, pf->src_to - pf->src_from, 2)) {
                waits.emplace_back(it->first, PlannedWait{pf->list, pf->src_from, pf->src_to});
                keep = false;
            }
        } else if (const auto* pr = std::get_if<PlannedRefresh>(&it->second)) {
            bool any = false;
            for (const auto& [w, a, b] : pr->pieces) any = stale(*w, a, b - a, 1) || any;
            keep = !any;
        }
        it = keep ? std::next(it) : PLANNED.erase(it);
    }
    const size_t dropped = before - PLANNED.size();
    CARD_ORDER[6].fetch_add(dropped, std::memory_order_relaxed);
    for (auto& [at, wait] : waits) PLANNED.emplace(at, std::move(wait));
    return before > PLANNED.size();
}

// ---- ranges ----

bool touches(std::span<const Range> ranges, size_t from, size_t to) {
    if (from >= to) return false;
    auto at = std::partition_point(ranges.begin(), ranges.end(), [&](const Range& r) { return r.second <= from; });
    return at != ranges.end() && at->first < to;
}

bool touches_other(std::span<const Range> written, std::span<const std::tuple<size_t, size_t, size_t>> by_copy,
                   size_t copy, size_t from, size_t to) {
    return touches(written, from, to) && std::any_of(by_copy.begin(), by_copy.end(), [&](const auto& e) {
               const auto& [owner, a, b] = e;
               return owner != copy && a < to && b > from;
           });
}

void join_ranges(std::vector<Range>& ranges, std::span<const Range> more) {
    for (const Range& r : more) {
        if (r.first < r.second) ranges.push_back(r);
    }
    std::sort(ranges.begin(), ranges.end());
    std::vector<Range> out;
    out.reserve(ranges.size());
    for (const auto& [from, to] : ranges) {
        if (!out.empty() && from <= out.back().second) {
            out.back().second = std::max(out.back().second, to);
        } else {
            out.emplace_back(from, to);
        }
    }
    ranges = std::move(out);
}

void join_copy_ranges(std::vector<std::tuple<size_t, size_t, size_t>>& ranges,
                      std::span<const std::tuple<size_t, size_t, size_t>> more) {
    for (const auto& r : more) {
        if (std::get<1>(r) < std::get<2>(r)) ranges.push_back(r);
    }
    std::sort(ranges.begin(), ranges.end());
    std::vector<std::tuple<size_t, size_t, size_t>> out;
    out.reserve(ranges.size());
    for (const auto& [owner, from, to] : ranges) {
        if (!out.empty() && std::get<0>(out.back()) == owner && from <= std::get<2>(out.back())) {
            std::get<2>(out.back()) = std::max(std::get<2>(out.back()), to);
        } else {
            out.emplace_back(owner, from, to);
        }
    }
    ranges = std::move(out);
}

// ---- what blocks a submission until flights land ----

bool flying() {
    if (!late()) return false;
    auto held = line();
    return held->settling ||
           std::any_of(held->line.begin(), held->line.end(), [](const Late& l) { return std::holds_alternative<Flight>(l); });
}

std::optional<size_t> late_blocked(std::span<const HostList* const> runs) {
    VICIOUS_GPU_ZONE("late_blocked");
    std::vector<Range> written;
    std::vector<std::tuple<size_t, size_t, size_t>> by_copy;
    {
        auto held = line();
        if (held->written.empty()) return std::nullopt;
        written = held->written;
        by_copy = held->by_copy;
    }
    return blocked_by(written, by_copy, runs, true);
}

std::optional<std::pair<size_t, std::optional<size_t>>> blocked_by_steps(
    std::span<const Range> written, std::span<const std::tuple<size_t, size_t, size_t>> by_copy,
    std::span<const Step> steps) {
    if (written.empty()) return std::nullopt;
    auto any_written = [&](size_t from, size_t to) { return touches(written, from, to); };
    std::optional<std::optional<size_t>> read_stat;
    for (const Step& step : steps) {
        if (const auto* s = std::get_if<StepCopy>(&step)) {
            if (planned(step)) continue;
            if (!read_stat && (any_written(s->src, s->src + s->len) || any_written(s->dst, s->dst + s->len))) {
                read_stat = std::optional<size_t>(15);
            }
        } else if (const auto* sf = std::get_if<StepFill>(&step)) {
            if (!read_stat && !planned(step) && any_written(sf->src, sf->src + sf->len)) read_stat = std::optional<size_t>(16);
        } else if (const auto* sh = std::get_if<StepHostRead>(&step)) {
            if (!read_stat && any_written(sh->address, sh->address + sh->len)) read_stat = std::optional<size_t>(16);
        } else if (const auto* sr = std::get_if<StepRefresh>(&step)) {
            if (!read_stat && !planned(step) &&
                touches_other(written, by_copy, size_t(sr->shadow.get()), sr->address, sr->address + sr->len)) {
                read_stat = std::optional<size_t>(17);
            }
        } else if (const auto* se = std::get_if<StepExact>(&step)) {
            if (!read_stat && touches_other(written, by_copy, size_t(se->shadow.get()), se->address, se->address + se->len)) {
                read_stat = std::optional<size_t>(17);
            }
        } else if (std::holds_alternative<StepRun>(step)) {
            return std::make_pair(WHY_RUN, std::optional<size_t>());
        }
    }
    if (!read_stat) return std::nullopt;
    return std::make_pair(WHY_READ, *read_stat);
}

std::optional<size_t> blocked_by(std::span<const Range> written,
                                 std::span<const std::tuple<size_t, size_t, size_t>> by_copy,
                                 std::span<const HostList* const> runs, bool count) {
    if (written.empty()) return std::nullopt;
    std::optional<std::optional<size_t>> read_stat;
    for (const HostList* list : runs) {
        auto deferred = list->deferred();
        if (auto found = blocked_by_steps(written, by_copy, deferred->copies)) {
            if (found->first == WHY_RUN) return WHY_RUN;
            if (!read_stat) read_stat = found->second;
        }
    }
    if (read_stat) {
        if (count && *read_stat) LATE_STATS[**read_stat].fetch_add(1, std::memory_order_relaxed);
        return WHY_READ;
    }
    return std::nullopt;
}

bool stale_under_flights(std::span<const HostList* const> runs) {
    std::vector<std::tuple<ShadowRef, size_t, size_t>> spans;
    for (const HostList* list : runs) {
        auto deferred = list->deferred();
        for (const Step& step : deferred->copies) {
            const ShadowRef* shadow = nullptr;
            size_t address = 0, len = 0;
            if (const auto* s = std::get_if<StepRefresh>(&step)) {
                shadow = &s->shadow;
                address = s->address;
                len = s->len;
            } else if (const auto* se = std::get_if<StepExact>(&step)) {
                shadow = &se->shadow;
                address = se->address;
                len = se->len;
            }
            if (!shadow || !(*shadow)->writes_pending()) continue;
            auto found = std::find_if(spans.begin(), spans.end(), [&](const auto& e) { return std::get<0>(e) == *shadow; });
            if (found != spans.end()) {
                std::get<1>(*found) = std::min(std::get<1>(*found), address);
                std::get<2>(*found) = std::max(std::get<2>(*found), address + len);
            } else {
                spans.emplace_back(*shadow, address, address + len);
            }
        }
    }
    size_t runs_left = 512;
    for (auto& [shadow, from, to] : spans) {
        if (shadow->merge_under_writes(from, to - from, runs_left)) return true;
    }
    return false;
}

// ---- said at a device removal ----

void log_removal_context() {
    static std::atomic<bool> said{false};
    if (said.exchange(true, std::memory_order_relaxed)) return;
    logf(Level::Error, TARGET, "device removal: {}", removal_context());
    auto held = LINE.try_lock();
    if (!held) {
        log(Level::Error, TARGET,
            "device removal: the line of flights sent ahead was held by another thread; its flights are not said");
        return;
    }
    const std::vector<const Flight*> flights = flights_of(**held);
    if (!flights.empty()) say_flights(flights, "in the line at the removal", 0, true);
}

}  // namespace vicious::gpu::host
