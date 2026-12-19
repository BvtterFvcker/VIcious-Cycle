// `VICIOUS_KEPT_ORDER`: the kept store's evictions ordered by the title's own
// signals.
//
// Unset (or `0`, `off`): nothing here runs but one cached load where the
// store keeps, finds or drops a texture; the store drops least recently kept
// first (Store::drop_oldest).
//
// The signal. A mip handle's range carries the title's mip slot of its
// texinfo (TitleSlot: the slot index, the u16 at texinfo+6, and the class's
// level entries). The slot (16 bytes in the array whose pointer is the
// title's `g_tex_mip_slots`) says what the title's streamer wants now: +0 the
// texture (0: released), +11 loads in flight, +12 the levels it requests, +14
// the levels resident. A kept texture of first level entry `f` holds
// `entries - f` levels; a change is answered from it only when the title asks
// for exactly that count again. So each kept texture is put in a tier, read
// when a decision is taken (plain reads; a hint, it may tear):
//
// - REQUESTED: the slot requests exactly its levels and they are not
//   resident, or a load is in flight to them: the next ask is this one.
// - NEAR: requested one level away, or its count is the resident one.
// - UNKNOWN: no slot (no name for the range, a loaded texture), or the
//   title's addresses were refused.
// - FAR: the slot's texture is released, nothing requested, or the request
//   is two levels or more away.
//
// Evicted first: the lowest tier, then the least recently kept. A decision
// scans the kept side oldest first, at least SCAN_MIN textures and until what
// is not REQUESTED covers the bytes to free, at most SCAN_MAX; past the scan
// it is the plain order (counted). A REQUESTED texture is dropped only when
// the budget asks for more than everything else scanned (counted: must be
// zero in a normal flight).
//
// The addresses: the slot array pointer comes from the front end's mip table
// (keyed by the image's hash, every replaced entry compared byte for byte at
// install) and must equal the hook table's (keyed by the same hash): two
// tables of this exact image. Otherwise the signals are refused with a line
// and `1` keeps the plain order. The starved flag and the pressure byte are
// read once a frame as alarms.
//
// `report`: no change of behaviour. Every keep, ask (a change answered from
// a kept texture, or not found), supersede, drop and the store's size after
// each trim are queued (a leaf lock; at most EVENTS_MAX, the rest counted
// lost) and replayed on a thread of their own ("vicious-kept-order", every
// 100 ms) into model stores of names and bytes:
//
// - two at the store's own size (cut to the real store's bytes after every
//   trim that dropped): the plain order (its hits checked against the real
//   ones: the replay's own error) and the title's order. The difference is
//   what the new order would have done: hits gained, MB of makes and
//   uploads saved (the found textures' bytes; uploads are at most that), and
//   the make time behind them (mean frame-thread make from
//   `VICIOUS_TEX_MAKE=report` when set, else an anchor of 0.54 ms for 21
//   makes, said which);
// - eight at fixed caps (256, 512, 1,024, 1,536 MB) under each order: the
//   curve of hit rate against the store's size;
// - every real drop with the tier the new order gave it at the drop, and
//   every later ask of a dropped name (an eviction regretted), by tier.
//
// `1`: the store's drops (the budget's trim and `VICIOUS_KEPT_CAP_MB`'s cap)
// in the title's order; the replay runs as in `report` (its plain-order
// model is then the counterfactual).
//
// Must be zero (both modes, in the line): a kept texture handed back with
// another description (KEPT_OTHER_DESC) or different bytes
// (`VICIOUS_KEPT_CHECK`, diagnostics builds); with `1`, a drop decision that
// took more than 50 us (timed: every trim and cap pass that dropped, on
// whatever thread runs it). A line every 5 s and at exit. No picture change:
// only which released textures stay cached.
#include "gpu/mips/table.h"

#include <algorithm>
#include <format>
#include <system_error>
#include <thread>
#include <tuple>
#include <unordered_set>

#include "bridge/gpumem.h"
#include "bridge/gpustall.h"

namespace vicious::gpu::mips::order {

namespace {

constexpr const char* TIER_NAMES[4] = {"far", "unknown", "near", "requested now"};

// A decision scans at least this many kept textures, and at most this many.
constexpr size_t SCAN_MIN = 64;
constexpr size_t SCAN_MAX = 1024;
// Events queued at most between two replays.
constexpr size_t EVENTS_MAX = size_t(1) << 20;
// A decision longer than this is counted (must be zero with `1`).
constexpr uint64_t LONG_NS = 50'000;
// The caps of the curve, MB.
constexpr uint64_t CAPS_MB[4] = {256, 512, 1024, 1536};
// Names remembered as dropped (for the regret count) at most.
constexpr size_t GHOSTS_MAX = size_t(1) << 20;
// A frame-thread make's mean when `VICIOUS_TEX_MAKE=report` is not set: 21
// makes a frame took 0.54 ms, measured.
constexpr uint64_t ANCHOR_MAKE_NS = 540'000 / 21;

enum class Mode { Report, Use };

// When the switch was read.
std::mutex g_start_lock;
std::optional<Clock::time_point> g_start;

void set_start(Clock::time_point at) {
    std::lock_guard g(g_start_lock);
    if (!g_start) g_start = at;
}

std::optional<Clock::time_point> start() {
    std::lock_guard g(g_start_lock);
    return g_start;
}

void replay();
void line(bool exit);

void at_exit(void*) {
    replay();
    line(true);
}

void replay_thread() {
    SetThreadDescription(GetCurrentThread(), L"vicious-kept-order");
    auto said = Clock::now();
    for (;;) {
        precise_sleep(100'000'000ull);
        replay();
        if (Clock::now() - said >= std::chrono::seconds(5)) {
            said = Clock::now();
            line(false);
        }
    }
}

// The switch, read once; with it set the report starts then.
std::optional<Mode> mode() {
    static const std::optional<Mode> MODE = []() -> std::optional<Mode> {
        const std::string v = trimmed_lower(env("VICIOUS_KEPT_ORDER"));
        Mode m;
        if (v.empty() || v == "0" || v == "off") return std::nullopt;
        if (v == "report") {
            m = Mode::Report;
        } else if (v == "1" || v == "on") {
            m = Mode::Use;
        } else {
            logf(Level::Warn, ORDER_TARGET, "VICIOUS_KEPT_ORDER: {} is neither report nor 1; off", debug_str(v));
            return std::nullopt;
        }
        set_start(Clock::now());
        logf(Level::Info, ORDER_TARGET,
             "VICIOUS_KEPT_ORDER={}: {}; the store's events replayed into model stores (today's order and the title's, "
             "at the store's own size and at [256, 512, 1024, 1536] MB); a line every 5 s and at exit",
             v,
             m == Mode::Report ? "report only, the store's order is today's (least recently kept first)"
                               : "the kept store drops in the title's order (lowest tier of the title's mip slot first, "
                                 "then least recently kept)");
        vicious_gpu_stall_on_exit(&at_exit, nullptr);
        try {
            std::thread(replay_thread).detach();
        } catch (const std::system_error& e) {
            logf(Level::Warn, ORDER_TARGET,
                 "VICIOUS_KEPT_ORDER: the replay thread was not started (nothing replayed) error={}", e.what());
        }
        return m;
    }();
    return MODE;
}

bool on() { return mode().has_value(); }

// ---- the title ----

// The title's addresses (absolute) the order reads: `g_tex_mip_slots` (a
// pointer to the 16-byte slots), `g_mem_stream_starved`,
// `g_mem_stream_pressure` (a byte each). Each set once, the first given
// staying; never freed.
struct Title {
    size_t slots = 0;
    size_t starved = 0;
    size_t pressure = 0;
};
std::atomic<const Title*> g_title{nullptr};
std::atomic<const std::string*> g_refused{nullptr};

template <typename T>
void set_once(std::atomic<const T*>& at, T value) {
    const T* made = new T(std::move(value));
    const T* none = nullptr;
    if (!at.compare_exchange_strong(none, made, std::memory_order_acq_rel)) delete made;
}

// The slot array's address now; 0 with no title or no array yet.
size_t slot_base() {
    const Title* t = g_title.load(std::memory_order_acquire);
    if (!t) return 0;
    // The title's global pointer (its address checked at install).
    return *reinterpret_cast<const volatile size_t*>(t->slots);
}

// The tier of a kept texture of first level entry `first` whose range had
// `slot`, the slot array at `base`.
uint8_t tier(size_t base, std::optional<TitleSlot> slot, uint32_t first) {
    if (!slot) return TIER_UNKNOWN;
    if (base == 0 || slot->entries <= first) return TIER_UNKNOWN;
    const uint8_t k = uint8_t(std::min<uint32_t>(slot->entries - first, 255));
    const size_t at = base + 16 * size_t(slot->index);
    // The title's slot array and an index the title gave (the u16 at a live
    // texinfo+6, as its own code reads it); plain reads of a slot it may be
    // changing: a hint.
    const uint64_t texture = *reinterpret_cast<const volatile uint64_t*>(at);
    const uint8_t pending = *reinterpret_cast<const volatile uint8_t*>(at + 11);
    const uint8_t requested = *reinterpret_cast<const volatile uint8_t*>(at + 12);
    const uint8_t resident = *reinterpret_cast<const volatile uint8_t*>(at + 14);
    if (texture == 0 || requested == 0) return TIER_FAR;
    if (requested == k && (resident != k || pending > 0)) return TIER_REQUESTED;
    const uint8_t apart = requested > k ? requested - k : k - requested;
    if (apart <= 1 || resident == k) return TIER_NEAR;
    return TIER_FAR;
}

// ---- the store's calls ----

std::atomic<uint64_t> g_decisions{0};
std::atomic<uint64_t> g_decisions_long{0};
std::atomic<uint64_t> g_decision_max_ns{0};
std::atomic<uint64_t> g_decision_ns{0};
// With `1`: drops in the title's order, past the scan in the plain order, and
// of a texture the title requests now.
std::atomic<uint64_t> g_ordered{0};
std::atomic<uint64_t> g_fell_back{0};
std::atomic<uint64_t> g_dropped_requested{0};
// Frames sampled; with the title's starved flag, with its pressure byte.
std::array<std::atomic<uint64_t>, 3> g_frames{};
std::atomic<uint64_t> g_last_frame{UINT64_MAX};
// The real store's kept bytes after its last change of size seen.
std::atomic<uint64_t> g_real_kept{0};

// What the replay takes from the store.
struct Ev {
    enum class Is {
        // A texture of `name` went to the kept side.
        Kept,
        // A change asked for `name`: answered from a kept texture of `bytes`,
        // or not found (`bytes` 0).
        Ask,
        // A kept texture of `name` was replaced by a new one of its name.
        Gone,
        // The store dropped a kept texture; the tier the title's order gave it.
        Dropped,
        // The store's kept bytes after a decision that dropped.
        Size,
    } is = Is::Size;
    Name name;
    uint64_t bytes = 0;
    std::optional<TitleSlot> slot;
    bool hit = false;
    uint8_t tier = 0;
};

std::mutex g_events_lock;
std::vector<Ev>& events() {
    static auto* q = new std::vector<Ev>();
    return *q;
}
std::atomic<uint64_t> g_events_lost{0};

void note(Ev ev) {
    std::lock_guard g(g_events_lock);
    auto& q = events();
    if (q.size() >= EVENTS_MAX) {
        g_events_lost.fetch_add(1, RELAXED);
        return;
    }
    q.push_back(std::move(ev));
}

void raise_to(std::atomic<uint64_t>& at, uint64_t value) {
    uint64_t seen = at.load(RELAXED);
    while (seen < value && !at.compare_exchange_weak(seen, value, RELAXED)) {
    }
}

uint64_t saturating_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

// ---- the replay ----

// A model store: names and bytes, no textures.
struct Model {
    bool title = false;
    // Fixed cap, bytes; none: cut to the real store's size.
    std::optional<uint64_t> cap;
    // By name: since, bytes, slot.
    std::unordered_map<Name, std::tuple<uint64_t, uint64_t, std::optional<TitleSlot>>, NameHash> map;
    std::map<uint64_t, Name> by;
    uint64_t bytes = 0;
    uint64_t tick = 0;
    uint64_t hits = 0;
    uint64_t hit_bytes = 0;
    uint64_t misses = 0;
    // Asks of a name this model dropped.
    uint64_t regret = 0;
    std::unordered_set<Name, NameHash> ghosts;

    Model(bool title_, std::optional<uint64_t> cap_) : title(title_), cap(cap_) {}

    std::optional<uint64_t> take(const Name& name) {
        auto it = map.find(name);
        if (it == map.end()) return std::nullopt;
        const auto [since, b, _] = it->second;
        map.erase(it);
        by.erase(since);
        bytes = saturating_sub(bytes, b);
        return b;
    }

    void kept(const Name& name, uint64_t b, std::optional<TitleSlot> slot, size_t base) {
        take(name);
        ghosts.erase(name);
        if (cap && b > *cap) return;
        tick += 1;
        map.insert_or_assign(name, std::tuple{tick, b, slot});
        by.insert_or_assign(tick, name);
        bytes += b;
        if (cap) shrink_to(*cap, base);
    }

    // An ask: the bytes found, none for a miss.
    std::optional<uint64_t> ask(const Name& name) {
        if (const auto b = take(name)) {
            hits += 1;
            hit_bytes += *b;
            return b;
        }
        misses += 1;
        if (ghosts.erase(name) > 0) regret += 1;
        return std::nullopt;
    }

    void evict(uint64_t since) {
        auto it = by.find(since);
        if (it == by.end()) return;
        const Name name = it->second;
        by.erase(it);
        if (auto m = map.find(name); m != map.end()) {
            bytes = saturating_sub(bytes, std::get<1>(m->second));
            map.erase(m);
        }
        if (ghosts.size() >= GHOSTS_MAX) ghosts.clear();
        ghosts.insert(name);
    }

    void shrink_to(uint64_t target, size_t base) {
        if (bytes <= target) return;
        if (title) {
            const uint64_t need = bytes - target;
            auto at = by.begin();
            const auto order = victims(
                base,
                [&](Candidate& out) {
                    for (; at != by.end(); ++at) {
                        auto e = map.find(at->second);
                        if (e == map.end()) continue;
                        out = Candidate{at->first, std::get<1>(e->second), std::get<2>(e->second), at->second.first};
                        ++at;
                        return true;
                    }
                    return false;
                },
                need);
            for (const auto& [_, since] : order) {
                if (bytes <= target) break;
                evict(since);
            }
        }
        while (bytes > target) {
            if (by.empty()) break;
            evict(by.begin()->first);
        }
    }
};

// Everything the replay counts, since the start.
struct Tot {
    uint64_t asks = 0;
    uint64_t real_hits = 0;
    uint64_t real_hit_bytes = 0;
    // Real drops and their bytes, by the tier the title's order gave them.
    std::array<uint64_t, 4> dropped{};
    uint64_t dropped_bytes = 0;
    // Asks of a name the real store dropped, by that tier, and their bytes
    // (the dropped texture's).
    std::array<uint64_t, 4> regret{};
    uint64_t regret_bytes = 0;
    // The two models at the store's own size: hits, hit bytes, regrets.
    std::array<std::array<uint64_t, 3>, 2> same{};
};

struct Replay {
    std::vector<Model> same;
    std::vector<Model> caps;
    std::unordered_map<Name, std::pair<uint8_t, uint64_t>, NameHash> ghosts;
    Tot tot;
    // The line's last totals and when.
    Tot last;
    Clock::time_point last_at;
};

std::mutex g_replay_lock;
// Made at the first replay and never freed (the exit's line may run late).
Replay* g_replay = nullptr;

// Takes the queued events into the models.
void replay() {
    std::vector<Ev> taken;
    {
        std::lock_guard g(g_events_lock);
        taken.swap(events());
    }
    std::lock_guard g(g_replay_lock);
    if (!g_replay) {
        g_replay = new Replay();
        g_replay->same.emplace_back(false, std::nullopt);
        g_replay->same.emplace_back(true, std::nullopt);
        for (uint64_t mb : CAPS_MB) {
            g_replay->caps.emplace_back(false, mb << 20);
            g_replay->caps.emplace_back(true, mb << 20);
        }
        g_replay->last_at = start().value_or(Clock::now());
    }
    Replay& r = *g_replay;
    if (taken.empty()) return;
    const size_t base = slot_base();
    auto each = [&](auto f) {
        for (Model& m : r.same) f(m);
        for (Model& m : r.caps) f(m);
    };
    for (const Ev& ev : taken) {
        switch (ev.is) {
            case Ev::Is::Kept:
                r.ghosts.erase(ev.name);
                each([&](Model& m) { m.kept(ev.name, ev.bytes, ev.slot, base); });
                break;
            case Ev::Is::Ask:
                r.tot.asks += 1;
                if (ev.hit) {
                    r.tot.real_hits += 1;
                    r.tot.real_hit_bytes += ev.bytes;
                } else if (auto it = r.ghosts.find(ev.name); it != r.ghosts.end()) {
                    const auto [t, b] = it->second;
                    r.ghosts.erase(it);
                    r.tot.regret[std::min<uint8_t>(t, 3)] += 1;
                    r.tot.regret_bytes += b;
                }
                each([&](Model& m) { m.ask(ev.name); });
                break;
            case Ev::Is::Gone:
                each([&](Model& m) { m.take(ev.name); });
                break;
            case Ev::Is::Dropped:
                r.tot.dropped[std::min<uint8_t>(ev.tier, 3)] += 1;
                r.tot.dropped_bytes += ev.bytes;
                if (r.ghosts.size() >= GHOSTS_MAX) r.ghosts.clear();
                r.ghosts.insert_or_assign(ev.name, std::pair{ev.tier, ev.bytes});
                break;
            case Ev::Is::Size:
                for (Model& m : r.same) m.shrink_to(ev.bytes, base);
                break;
        }
    }
    for (size_t i = 0; i < r.same.size(); i++) r.tot.same[i] = {r.same[i].hits, r.same[i].hit_bytes, r.same[i].regret};
}

// The mean frame-thread make in ns and where it comes from.
std::pair<uint64_t, const char*> make_ns() {
    uint64_t n = 0, ns = 0;
    if (vicious_gpu_texmake_frame_makes(&n, &ns) != 0 && n > 0) return {ns / n, "measured (VICIOUS_TEX_MAKE=report)"};
    return {ANCHOR_MAKE_NS, "the Z11 anchor, 0.54 ms for 21 makes; set VICIOUS_TEX_MAKE=report to measure"};
}

// The line: the window since the last one (per minute), or at exit the
// totals since the start; the curve since the start in both.
void line(bool exit) {
    const std::optional<Mode> m = mode();
    if (!m) return;
    std::unique_lock g(g_replay_lock, std::defer_lock);
    if (exit) {
        if (!g.try_lock()) {
            log(Level::Info, ORDER_TARGET, "kept order (VICIOUS_KEPT_ORDER) at exit: the replay is busy; no line");
            return;
        }
    } else {
        g.lock();
    }
    if (!g_replay) return;
    Replay& r = *g_replay;
    const auto now = Clock::now();
    Tot base;
    Clock::time_point since = r.last_at;
    if (exit) {
        since = start().value_or(r.last_at);
    } else {
        base = r.last;
    }
    const Tot t = r.tot;
    r.last = t;
    r.last_at = now;
    const double seconds = now > since ? std::chrono::duration<double>(now - since).count() : 0.0;
    const double minutes = std::max(seconds, 1.0) / 60.0;
    auto d = [](uint64_t a, uint64_t b) { return saturating_sub(a, b); };
    const uint64_t asks = d(t.asks, base.asks);
    const uint64_t real = d(t.real_hits, base.real_hits);
    const double real_mb = double(d(t.real_hit_bytes, base.real_hit_bytes)) / 1048576.0;
    const uint64_t today = d(t.same[0][0], base.same[0][0]);
    const uint64_t title = d(t.same[1][0], base.same[1][0]);
    const double today_mb = double(d(t.same[0][1], base.same[0][1])) / 1048576.0;
    const double title_mb = double(d(t.same[1][1], base.same[1][1])) / 1048576.0;
    auto pct = [&](uint64_t h) { return asks == 0 ? 0.0 : 100.0 * double(h) / double(asks); };
    const int64_t gained = int64_t(title) - int64_t(today);
    const double gained_mb = title_mb - today_mb;
    const auto [make, make_from] = make_ns();
    const double make_ms = double(gained) * double(make) / 1e6;
    std::array<uint64_t, 4> dropped{}, regret{};
    uint64_t dropped_sum = 0, regret_sum = 0;
    for (size_t i = 0; i < 4; i++) {
        dropped[i] = d(t.dropped[i], base.dropped[i]);
        regret[i] = d(t.regret[i], base.regret[i]);
        dropped_sum += dropped[i];
        regret_sum += regret[i];
    }
    auto tiers = [](const std::array<uint64_t, 4>& v) {
        std::string out;
        for (size_t i = 0; i < 4; i++) out += std::format("{}{} {}", i ? ", " : "", TIER_NAMES[i], v[i]);
        return out;
    };
    std::string curve;
    for (size_t i = 0; i < 4; i++) {
        const Model& a = r.caps[2 * i];
        const Model& b = r.caps[2 * i + 1];
        const double all = double(std::max<uint64_t>(a.hits + a.misses, 1));
        curve += std::format("{}{} MB {:.1f} / {:.1f}", i ? "; " : "", CAPS_MB[i], 100.0 * double(a.hits) / all,
                             100.0 * double(b.hits) / all);
    }
    const uint64_t decisions = g_decisions.load(RELAXED);
    const double mean_us = double(g_decision_ns.load(RELAXED)) / double(std::max<uint64_t>(decisions, 1)) / 1e3;
    const uint64_t other_desc = g_wrong[KEPT_OTHER_DESC].load(RELAXED);
    const uint64_t different = g_wrong[KEPT_DIFFERENT].load(RELAXED);
    std::string signals;
    if (g_title.load(std::memory_order_acquire)) {
        signals = "the title's mip slots read";
    } else if (const std::string* why = g_refused.load(std::memory_order_acquire)) {
        signals = std::format("REFUSED ({})", *why);
    } else {
        signals = "not yet given (no install)";
    }
    logf(Level::Info, ORDER_TARGET,
         "kept order (VICIOUS_KEPT_ORDER={}){}: signals: {}; {}: kept-store asks {} (real: from a kept texture {} = "
         "{:.1f} %, {:.1f} MB; missed {:.1f} %); replay at the store's own size: today's order {} hits ({:.1f} %, "
         "replay check against the real {}), the title's order {} ({:.1f} %): {:+} hits, {:+.1f} MB of makes and "
         "uploads saved ({:+.1f} MB a minute), {:+.1f} ms of make time ({:+.2f} ms a minute; {:.1f} us a make, {}); "
         "real drops {} ({:.1f} MB) by the title's tier at the drop: {}; later asked again (regretted) {} ({:.1f} MB): "
         "{}; the title-order model's regrets {}, today's model's {}; decisions that dropped since the start {} (mean "
         "{:.1f} us, longest {:.1f} us, over 50 us {} [must be 0 with =1]); with =1 drops in the title's order {}, past "
         "the scan in today's order {}, of a texture requested now {} [must be 0]; must be 0: names found with another "
         "description {}, found bytes different (VICIOUS_KEPT_CHECK) {}; title alarms since the start: frames {}, "
         "starved {}, under pressure {}; kept now {} MB; events lost {}; cap curve since the start, hit % today's order "
         "/ the title's: {}",
         *m == Mode::Report ? "report" : "1", exit ? " at exit" : "", signals,
         exit ? "since the start" : "since the last line", asks, real, pct(real), real_mb, 100.0 - pct(real), today,
         pct(today), real, title, pct(title), gained, gained_mb, gained_mb / minutes, make_ms, make_ms / minutes,
         double(make) / 1e3, make_from, dropped_sum, double(d(t.dropped_bytes, base.dropped_bytes)) / 1048576.0,
         tiers(dropped), regret_sum, double(d(t.regret_bytes, base.regret_bytes)) / 1048576.0, tiers(regret),
         d(t.same[1][2], base.same[1][2]), d(t.same[0][2], base.same[0][2]), decisions, mean_us,
         double(g_decision_max_ns.load(RELAXED)) / 1e3, g_decisions_long.load(RELAXED), g_ordered.load(RELAXED),
         g_fell_back.load(RELAXED), g_dropped_requested.load(RELAXED), other_desc, different,
         g_frames[0].load(RELAXED), g_frames[1].load(RELAXED), g_frames[2].load(RELAXED),
         g_real_kept.load(RELAXED) >> 20, g_events_lost.load(RELAXED), curve);
}

}  // namespace

// The front end's install, after its table for this image's hash was found
// and every entry compared: the image at `base`, its mip slot pointer at
// `slots_rva` by the mip table, and the hook table's (slot pointer, starved
// flag, pressure byte) for the same hash, none if that table does not know
// the image. Off: nothing.
void signals(size_t base, size_t slots_rva, std::optional<std::array<size_t, 3>> hooks) {
    if (!on()) return;
    auto refuse = [](std::string why) {
        logf(Level::Warn, ORDER_TARGET, "VICIOUS_KEPT_ORDER: the title's signals are refused: {}; =1 keeps today's order",
             why);
        set_once(g_refused, std::move(why));
    };
    if (!hooks) {
        refuse("the hook table does not know this image (its hash)");
    } else if ((*hooks)[0] != slots_rva) {
        refuse(std::format("the two tables of this image disagree on the mip slot pointer (title+{:#x} by the mip "
                           "table, title+{:#x} by the hook table)",
                           slots_rva, (*hooks)[0]));
    } else {
        const size_t starved = (*hooks)[1], pressure = (*hooks)[2];
        set_once(g_title, Title{base + slots_rva, base + starved, base + pressure});
        logf(Level::Info, ORDER_TARGET,
             "VICIOUS_KEPT_ORDER: the title's mip slots read at title+{:#x} (both tables of this image agree), the "
             "starved flag at title+{:#x} and the pressure byte at title+{:#x}",
             slots_rva, starved, pressure);
    }
}

std::optional<size_t> use_base() {
    if (mode() != Mode::Use) return std::nullopt;
    const size_t base = slot_base();
    if (base == 0) return std::nullopt;
    return base;
}

std::vector<std::pair<uint8_t, uint64_t>> victims(size_t base, const std::function<bool(Candidate&)>& next,
                                                  uint64_t need) {
    std::vector<std::pair<uint8_t, uint64_t>> v;
    uint64_t covered = 0;
    Candidate c;
    while (next(c)) {
        if (v.size() >= SCAN_MAX) break;
        const uint8_t t = tier(base, c.slot, c.first);
        if (t < TIER_REQUESTED) covered += c.bytes;
        v.emplace_back(t, c.since);
        if (v.size() >= SCAN_MIN && covered >= need) break;
    }
    std::sort(v.begin(), v.end());
    return v;
}

std::optional<Clock::time_point> begin() {
    if (!on()) return std::nullopt;
    return Clock::now();
}

void decided(std::optional<Clock::time_point> from, uint64_t n, uint64_t ordered, uint64_t fell_back,
             uint64_t requested, uint64_t kept) {
    if (!from) return;
    if (n == 0) return;
    const uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - *from).count());
    g_decisions.fetch_add(1, RELAXED);
    g_decision_ns.fetch_add(ns, RELAXED);
    raise_to(g_decision_max_ns, ns);
    if (ns > LONG_NS) g_decisions_long.fetch_add(1, RELAXED);
    g_ordered.fetch_add(ordered, RELAXED);
    g_fell_back.fetch_add(fell_back, RELAXED);
    g_dropped_requested.fetch_add(requested, RELAXED);
    g_real_kept.store(kept, RELAXED);
    Ev ev;
    ev.is = Ev::Is::Size;
    ev.bytes = kept;
    note(std::move(ev));
}

void frame_sample(uint64_t frame) {
    if (!on() || g_last_frame.exchange(frame, RELAXED) == frame) return;
    const Title* t = g_title.load(std::memory_order_acquire);
    if (!t) return;
    // The title's globals (addresses checked at install).
    const uint8_t starved = *reinterpret_cast<const volatile uint8_t*>(t->starved);
    const uint8_t pressure = *reinterpret_cast<const volatile uint8_t*>(t->pressure);
    g_frames[0].fetch_add(1, RELAXED);
    g_frames[1].fetch_add(starved != 0 ? 1 : 0, RELAXED);
    g_frames[2].fetch_add(pressure != 0 ? 1 : 0, RELAXED);
}

void kept(const Name& name, uint64_t bytes, std::optional<TitleSlot> slot, uint64_t kept_bytes) {
    if (!on()) return;
    g_real_kept.store(kept_bytes, RELAXED);
    Ev ev;
    ev.is = Ev::Is::Kept;
    ev.name = name;
    ev.bytes = bytes;
    ev.slot = slot;
    note(std::move(ev));
}

void asked(const Name& name, bool hit, uint64_t bytes) {
    if (!on()) return;
    Ev ev;
    ev.is = Ev::Is::Ask;
    ev.name = name;
    ev.hit = hit;
    ev.bytes = bytes;
    note(std::move(ev));
}

void gone(const Name& name) {
    if (!on()) return;
    Ev ev;
    ev.is = Ev::Is::Gone;
    ev.name = name;
    note(std::move(ev));
}

void dropped(const Name& name, uint64_t bytes, std::optional<TitleSlot> slot, std::optional<uint8_t> tier_given) {
    if (!on()) return;
    Ev ev;
    ev.is = Ev::Is::Dropped;
    ev.name = name;
    ev.bytes = bytes;
    ev.tier = tier_given ? *tier_given : tier(slot_base(), slot, name.first);
    note(std::move(ev));
}

}  // namespace vicious::gpu::mips::order
