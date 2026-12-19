// The views of placed memory the layer keeps for the run, and their bound.
// Every switch is off by default.
//
// A view of placed memory is named in its record by its address and the
// number of its shape (`Views::shape`); the shapes are kept for the run, and
// the route makes 200-420 new ones a frame, so the table of them is full at
// about frame 16,000. From then on a placed view with a new shape is an
// entry of the global view table, which nothing frees, and its record
// carried none of the fast paths (`stage_carry`).
//
// - `VICIOUS_HEAP_BOUND=report`: a line a minute and one at exit (the shapes
//   and how fast they come, which words of the new shapes vary, the view
//   table, the records carried and not, the binds by what they found or made
//   and their time, the stage tables). No behaviour change; the counting is
//   thread-local, the word sampling one in SAMPLE new shapes, the time two
//   time-stamp reads a bind.
// - `VICIOUS_CAP_GUARD=verify|1`, with the line of `report`:
//   - the records of placed buffer views that are table entries (the shapes
//     full) carry as a shape's do: the slot of the view of per-frame memory
//     made at the write, or (`1` only) the place of the bytes of the fed
//     heap; `1` binds by them (`stage_take`, `stage_quick`, `stage_find`),
//     `verify` binds as before and compares, at each bind of such a record,
//     the carried view with the table's (MUST BE ZERO: views differing);
//   - the view table's entries of placed views are bounded: past BOUND of
//     them, an entry no write, read or bind used for BOUND_AGE frames ends
//     (`1`: its generation moves, as a released resource's views do, so a
//     record still naming it names no view, never another; `verify`: only
//     marked). MUST BE ZERO: binds of a record whose entry the bound ended
//     (`verify`: would have ended).
// - `VICIOUS_SHAPE_CAP=<n>`: the shape table is full at `n` shapes instead
//   of 4,194,304, so a short flight reaches the capped state (a test hook;
//   500000 is reached at about minute 2 of a flight).
#include <algorithm>
#include <charconv>
#include <chrono>
#include <format>
#include <unordered_set>

#include "gpu/descriptor/descriptor.h"
#include "gpu/descriptor/stage.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::descriptor {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::descriptor::bound";

// One new shape in this many has its words sampled for the distinct counts.
constexpr uint64_t SAMPLE = 8;

// Ages, in frames since the entry's end, of: binds of a record whose view
// the bound ended and nothing had (the must-be-zero); views found in the
// grave (then pinned). Buckets below 300, 1,800, 3,600, 7,200, 18,000,
// 36,000 frames, and more.
constexpr uint64_t AGE_EDGES[6] = {300, 1800, 3600, 7200, 18000, 36000};
std::atomic<uint64_t> g_ages[2][7];

std::string ages(Ages which) {
    const auto& a = g_ages[size_t(which)];
    std::string s;
    for (size_t k = 0; k < 7; ++k) {
        std::string edge = k < 6 ? std::format("<{}", AGE_EDGES[k]) : std::string("more");
        s += std::format("{}{} {}", k == 0 ? "" : ", ", edge, a[k].load(std::memory_order_relaxed));
    }
    return s;
}

// Paged words by table entry, in pages made as entries reach them:
// lock-free for binds.
constexpr size_t MARK_PAGE = size_t(1) << 12;
constexpr size_t MARK_PAGES = size_t(1) << 14;
struct Paged {
    std::atomic<std::atomic<uint64_t>*> pages[MARK_PAGES] = {};

    std::atomic<uint64_t>* get(uint32_t i) const {
        if (size_t(i) / MARK_PAGE >= MARK_PAGES) return nullptr;
        std::atomic<uint64_t>* p = pages[size_t(i) / MARK_PAGE].load(std::memory_order_acquire);
        return p ? &p[size_t(i) % MARK_PAGE] : nullptr;
    }
    std::atomic<uint64_t>* make(uint32_t i) {
        if (size_t(i) / MARK_PAGE >= MARK_PAGES) return nullptr;
        auto& slot = pages[size_t(i) / MARK_PAGE];
        std::atomic<uint64_t>* p = slot.load(std::memory_order_acquire);
        if (!p) {
            auto* fresh = new std::atomic<uint64_t>[MARK_PAGE]();
            if (slot.compare_exchange_strong(p, fresh, std::memory_order_acq_rel, std::memory_order_acquire)) {
                p = fresh;
            } else {
                delete[] fresh;
            }
        }
        return &p[size_t(i) % MARK_PAGE];
    }
};

// Of each table entry, the frame the bound last ended it in plus one.
Paged g_ended_at;
// Entries the bound ended (`verify`: would have) since the start.
std::atomic<uint64_t> g_ends{0};
// Of each table entry, the generation the bound ended it at (`verify`:
// would have) above, and the low 32 bits of `g_ends` then below; 0 none.
Paged g_marks;
// Of each table entry, the frame of its last bind plus one, on every path a
// bind takes (the table's, the carried slot's, the fed bytes' of the draw
// state): the bound's judge of use with the writes and reads
// (`Views::used`). The stage table's own word is cleared when its kept view
// is let go, and the carried paths never reach it.
Paged g_used;

struct Switches {
    bool report;
    uint32_t guard;
    size_t cap;
};

std::optional<std::string> read(const char* name) {
    std::string v = env(name);
    size_t a = v.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return std::nullopt;
    size_t b = v.find_last_not_of(" \t\r\n");
    std::string t = v.substr(a, b + 1 - a);
    std::transform(t.begin(), t.end(), t.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
    if (t.empty() || t == "0") return std::nullopt;
    return t;
}

void at_exit();

const Switches& switches() {
    static const Switches s = [] {
        auto heap_bound = read("VICIOUS_HEAP_BOUND");
        bool report = heap_bound && (*heap_bound == "report" || *heap_bound == "1");
        auto cap_guard = read("VICIOUS_CAP_GUARD");
        uint32_t guard = GUARD_OFF;
        if (cap_guard && *cap_guard == "verify") {
            guard = GUARD_VERIFY;
        } else if (cap_guard && (*cap_guard == "1" || *cap_guard == "on")) {
            guard = GUARD_ON;
        }
        size_t cap = SHAPES;
        if (auto v = read("VICIOUS_SHAPE_CAP")) {
            size_t n = 0;
            auto [end, ec] = std::from_chars(v->data(), v->data() + v->size(), n);
            if (ec == std::errc() && end == v->data() + v->size() && n > 0) cap = std::min(n, SHAPES);
        }
        // (The last shape number names the ring's views, `setnames`.)
        bool names = setnames_mode() != NamesMode::Off;
        if (names) cap = std::min(cap, SHAPES - 1);
        if (report || guard != GUARD_OFF || cap != SHAPES || names) {
            logf(Level::Info, TARGET,
                 "VICIOUS_HEAP_BOUND={} VICIOUS_CAP_GUARD={} VICIOUS_SHAPE_CAP={}: placed views' shapes full at {} (of "
                 "{}); the guard keeps the fast paths of records past the cap and bounds the view table's entries of "
                 "placed views at {} (idle {} frames); a line a minute and at exit",
                 report ? "report" : "off", guard_debug(guard), cap, cap, SHAPES, BOUND, BOUND_AGE);
            mirror::on_exit(&at_exit);
        }
        return Switches{report, guard, cap};
    }();
    return s;
}

constexpr size_t N = size_t(BoundCount::End);
std::atomic<uint64_t> g_total[N];

struct Local {
    uint64_t counts[N] = {};
    uint32_t adds = 0;
};
thread_local Local t_local;
// The shape the thread's last write numbered was new (`bound_new_shape`),
// until its record's carry is counted (`bound_carried`).
thread_local bool t_new = false;

// A thread's counts go to the totals after this many adds.
constexpr uint32_t TOGETHER = 256;

// The word groups of a shape, as hashes: width, FirstElement, NumElements,
// stride, format, flags, the view's other words, the resource
// description's other words, the console words after the address.
constexpr size_t GROUPS = 9;
constexpr const char* GROUP_NAMES[GROUPS] = {"width",  "FirstElement",     "NumElements",
                                             "stride", "format",           "flags",
                                             "other view words", "other resource words", "console words"};

thread_local std::optional<std::array<uint64_t, GROUPS>> t_previous;

uint64_t fnv(const uint32_t* words, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t k = 0; k < n; ++k) h = (h ^ uint64_t(words[k])) * 0x100000001b3ull;
    return h;
}

std::array<uint64_t, GROUPS> groups(const Shape& shape) {
    const auto& res = shape.resource;
    const auto& rest = shape.rest;
    // The view's words but the address (`shape_of`): a shader view's
    // format, dimension, mapping, pad, FirstElement (two), NumElements,
    // stride, flags, pad; an unordered view's format, dimension,
    // FirstElement (two), NumElements, stride, counter offset (two), flags,
    // pad; then the console words.
    const uint32_t* first = nullptr;
    uint32_t num = 0, stride = 0;
    uint32_t other[4];
    if (shape.unordered) {
        first = &rest[2];
        num = rest[4];
        stride = rest[5];
        uint32_t o[4] = {rest[1], rest[6], rest[7], rest[9]};
        std::copy(o, o + 4, other);
    } else {
        first = &rest[4];
        num = rest[6];
        stride = rest[7];
        uint32_t o[4] = {rest[1], rest[2], rest[3], rest[9]};
        std::copy(o, o + 4, other);
    }
    std::array<uint32_t, 14> res_other = res;
    res_other[4] = 0;
    res_other[5] = 0;
    return {
        fnv(&res[4], 2),
        fnv(first, 2),
        uint64_t(num),
        uint64_t(stride),
        uint64_t(rest[0]),
        uint64_t(rest[8]),
        fnv(other, 4) ^ uint64_t(shape.unordered ? 1 : 0),
        fnv(res_other.data(), 14),
        fnv(&rest[10], 4),
    };
}

// The distinct values of the sampled new shapes' groups and addresses since
// the last line.
struct Distinct {
    uint64_t sampled = 0;
    std::vector<std::unordered_set<uint64_t>> sets;
};
std::mutex g_distinct_lock;
std::optional<Distinct> g_distinct;
std::atomic<uint64_t> g_new_seen{0};

// The shapes the full table refused this minute (hashes), for the would-be
// new shapes.
std::mutex g_refused_lock;
std::optional<std::unordered_set<uint64_t>> g_refused;

BoundCount differ(size_t k) { return BoundCount(size_t(BoundCount::Differ0) + k); }

// The figures of a line, and of the line before.
using Clock = std::chrono::steady_clock;
struct Line {
    Clock::time_point at;
    Clock::time_point started;
    uint64_t tsc;
    uint64_t frame;
    std::array<uint64_t, N> totals;
    uint64_t shapes;
    uint64_t list;
    uint64_t placed;
};
std::mutex g_last_lock;
std::optional<Line> g_last;

void line(bool exit);

void at_exit() { line(true); }

void line(bool exit) {
    Clock::time_point now = Clock::now();
    uint64_t tsc = bound_ticks();
    uint64_t frame = mirror::frame_current();
    std::array<uint64_t, N> totals{};
    for (size_t i = 0; i < N; ++i) totals[i] = g_total[i].load(std::memory_order_relaxed);
    // The view table (lengths only).
    // (At exit a thread ended in it may hold the lock: then no line.)
    auto figures = descriptor_views_figures(exit);
    if (!figures) return;
    const ViewsFigures& v = *figures;
    uint64_t shapes = v.shapes, list = v.list, placed = v.placed;
    auto [table_pages, placed_pages, waiting, live, sets] = stage_bound_figures();
    std::optional<Distinct> distinct;
    {
        std::unique_lock d(g_distinct_lock, std::try_to_lock);
        if (d.owns_lock()) {
            distinct = std::move(g_distinct);
            g_distinct.reset();
        }
    }
    {
        std::unique_lock r(g_refused_lock, std::try_to_lock);
        if (r.owns_lock()) g_refused.reset();
    }
    std::unique_lock last(g_last_lock, std::try_to_lock);
    if (!last.owns_lock()) return;
    Line prev = g_last ? *g_last : Line{now, now, tsc, frame, {}, 0, 0, 0};
    g_last.reset();
    double secs = std::max(std::chrono::duration<double>(now - prev.at).count(), 1e-3);
    double frames = double(std::max<uint64_t>(frame > prev.frame ? frame - prev.frame : 0, 1));
    double tick_ms = secs * 1e3 / double(std::max<uint64_t>(tsc - prev.tsc, 1));
    auto d = [&](BoundCount c) { return totals[size_t(c)] - prev.totals[size_t(c)]; };
    auto per = [&](BoundCount c) { return double(d(c)) / frames; };
    auto ms = [&](BoundCount c) { return double(d(c)) * tick_ms / frames; };
    auto total = [&](BoundCount c) { return totals[size_t(c)]; };
    uint64_t cap = bound_cap();
    uint64_t new_shapes = shapes > prev.shapes ? shapes - prev.shapes : 0;
    double rate = double(new_shapes) / frames;
    std::string to_cap;
    if (shapes >= cap) {
        to_cap = "reached";
    } else if (rate > 0.0) {
        double f = double(cap - shapes) / rate;
        to_cap = std::format("in ~{:.0f} frames (~{:.1f} min at this minute's frame rate)", f, f / frames * secs / 60.0);
    } else {
        to_cap = "never at this rate";
    }
    std::string words;
    if (!distinct) {
        words = "none sampled";
    } else {
        words = std::format("{} sampled (1 in {}): distinct", distinct->sampled, SAMPLE);
        for (size_t k = 0; k < GROUPS; ++k) words += std::format(" {} {},", GROUP_NAMES[k], distinct->sets[k].size());
        words += std::format(" addresses {}", distinct->sets[GROUPS].size());
    }
    std::string differs;
    for (size_t k = 0; k < GROUPS; ++k) differs += std::format(" {} {},", GROUP_NAMES[k], d(differ(k)));
    uint32_t guard = bound_guard();
    double minute = std::chrono::duration<double>(now - prev.started).count() / 60.0;
    uint64_t shape_mib = ((shapes + 1023) / 1024 * 1024) * 120 >> 20;
    uint64_t other_entries = list > v.free ? list - v.free : 0;
    other_entries = other_entries > v.placed_all ? other_entries - v.placed_all : 0;
    std::string text = std::format(
        "heap bound (VICIOUS_HEAP_BOUND){}, minute {:.1f}, frame {} (+{:.0f}): SHAPES {} of {} ({:.1f} %, {} MiB), +{} = "
        "{:.0f} a frame, cap {} | NEW SHAPES: {}; differing from the thread's previous new shape:{} none {}; by the "
        "record's carry: per-frame slot {:.1f}, fed bytes {:.1f}, piece {:.1f}, texture entry {:.1f}, lost at the cap "
        "{:.1f}, other {:.1f} a frame | VIEW TABLE: {} entries (+{}), index {}, free {}, placed entries {} (+{}; queued "
        "{}; bound {}), ~{} MB | RECORDS a frame: carried slot {:.0f}, fed bytes {:.0f}, piece entry {:.1f}, texture "
        "entry {:.1f}, LOST AT THE CAP {:.0f}, none {:.0f} ",
        exit ? " at exit" : "", minute, frame, frames, shapes, cap, double(shapes) * 100.0 / double(std::max<uint64_t>(cap, 1)),
        shape_mib, new_shapes, rate, to_cap, words, differs, d(BoundCount::DifferNone), per(BoundCount::NewFramed),
        per(BoundCount::NewBytes), per(BoundCount::NewPieces), per(BoundCount::NewNamed), per(BoundCount::NewLost),
        per(BoundCount::NewNone), list, int64_t(list) - int64_t(prev.list), v.index, v.free, placed,
        int64_t(placed) - int64_t(prev.placed), v.queued, BOUND, v.list_bytes >> 20, per(BoundCount::CarryFramed),
        per(BoundCount::CarryBytes), per(BoundCount::CarryPieces), per(BoundCount::CarryNamed),
        per(BoundCount::CarryLost), per(BoundCount::CarryNone));
    text += std::format(
        "| BINDS a frame: carried {:.0f}, table found {:.0f} (placed {:.0f}), told entries found {:.0f}, own or by "
        "address found {:.0f}; MADE in the table {:.1f} (placed views {:.1f}), told entries {:.1f}, own or by address "
        "{:.1f}; single slot {:.1f}, refused {:.1f}, gone {:.1f}, list's own {:.0f}; ms a frame in binds {:.2f}, in binds "
        "that made a view {:.2f} (table entries' placed views {:.2f}) | STAGE: table pages {}, told-entry pages {}, "
        "ended waiting {}, live lists {}, sets alive {} ",
        per(BoundCount::TakeCarried), per(BoundCount::TakeTable), per(BoundCount::TakeTablePlaced),
        per(BoundCount::TakeEntry), per(BoundCount::TakeFallback), per(BoundCount::MadeTable),
        per(BoundCount::MadeTablePlaced), per(BoundCount::MadeEntry), per(BoundCount::MadeFallback),
        per(BoundCount::TakeDirect), per(BoundCount::TakeRefused), per(BoundCount::TakeGone),
        per(BoundCount::TakeOther), ms(BoundCount::TicksAll), ms(BoundCount::TicksMade),
        ms(BoundCount::TicksMadePlaced), table_pages, placed_pages, waiting, live, sets);
    text += std::format(
        "| GUARD {}: carried slot {:.1f}, bytes {:.1f} (would {:.1f}), served {:.1f}, checked {:.1f}, VIEWS DIFFERING {} "
        "(must be 0); bound ended {} (kept for use {}), BINDS OF ENDED ENTRIES NOT RECOVERED {} (must be 0), reads "
        "elsewhere not recovered {}, recovered from the grave {} (would {}), grave holds {} (let go {} this minute), "
        "pinned {}, kept for good {} (used past {} frames after making), placed entries free {}; AGES in frames since "
        "the end: NOT RECOVERED [{}], grave hits [{}]; would-be new shapes past the cap {:.1f} a frame; entries not of "
        "placed views {} ",
        guard_debug(guard), per(BoundCount::GuardFramed), per(BoundCount::GuardBytes),
        per(BoundCount::GuardBytesWould), per(BoundCount::GuardServed), per(BoundCount::GuardChecked),
        total(BoundCount::GuardDiffer), total(BoundCount::BoundEnded), total(BoundCount::BoundKept),
        total(BoundCount::BoundUsed), total(BoundCount::BoundRead), total(BoundCount::BoundRecovered),
        total(BoundCount::BoundWouldRecover), v.grave, d(BoundCount::GraveLeft), v.pinned, v.kept_good, SPAN,
        v.placed_free, ages(Ages::Lost), ages(Ages::GraveHit), per(BoundCount::WouldShape), other_entries);
    text += std::format(
        "| SET NAMES {} (VICIOUS_VIEW_SHAPES): named by the ring {:.1f} a frame (would be {:.1f}), shapes seen again and "
        "numbered {:.1f}, ring slots given {}, ring full {} (fell back to a numbered shape), ring uses {} slots (grown {} "
        "times); TABLE GROWTH {:.1f} shapes a frame this minute; binds checked {:.1f} a frame, RING VIEWS DIFFERING {} "
        "(must be 0), BINDS OF RETAKEN NAMES {} verify / {} live (must be 0)",
        names_mode_debug(setnames_mode()), per(BoundCount::NameMade), per(BoundCount::NameWould),
        per(BoundCount::NamePromoted), setnames_given(), total(BoundCount::NameRingFull), setnames_limit(),
        total(BoundCount::NameRingGrown), rate, per(BoundCount::NameChecked), total(BoundCount::NameDiffer),
        total(BoundCount::NameGoneVerify), total(BoundCount::NameGone));
    log(Level::Info, TARGET, text);
    g_last = Line{now, prev.started, tsc, frame, totals, shapes, list, placed};
}

}  // namespace

const char* guard_debug(uint32_t g) {
    switch (g) {
        case GUARD_VERIFY:
            return "Verify";
        case GUARD_ON:
            return "On";
        default:
            return "Off";
    }
}

void bound_age(Ages which, uint64_t frames) {
    size_t b = 0;
    while (b < 6 && frames >= AGE_EDGES[b]) ++b;
    g_ages[size_t(which)][b].fetch_add(1, std::memory_order_relaxed);
}

// Frames since the bound last ended entry `i` (0 if never).
uint64_t bound_since_end(uint32_t i) {
    std::atomic<uint64_t>* p = g_ended_at.get(i);
    uint64_t at = p ? p->load(std::memory_order_relaxed) : 0;
    if (at == 0) return 0;
    uint64_t now = mirror::frame_current() + 1;
    return std::max<uint64_t>(now > at ? now - at : 0, 1);
}

// The bound ends table entry `i` at `generation` (0: the mark cleared).
void bound_mark(uint32_t i, uint32_t generation) {
    if (size_t(i) / MARK_PAGE >= MARK_PAGES) return;
    if (generation == 0) {
        if (std::atomic<uint64_t>* p = g_marks.get(i)) p->store(0, std::memory_order_relaxed);
        return;
    }
    std::atomic<uint64_t>* p = g_marks.make(i);
    uint64_t n = g_ends.fetch_add(1, std::memory_order_relaxed) + 1;
    p->store(uint64_t(generation) << 32 | (n & 0xFFFFFFFF), std::memory_order_relaxed);
    g_ended_at.make(i)->store(mirror::frame_current() + 1, std::memory_order_relaxed);
}

// A bind of table entry `i` now.
void bound_touch(uint32_t i) {
    std::atomic<uint64_t>* used = g_used.make(i);
    if (!used) return;
    uint64_t now = mirror::frame_current() + 1;
    if (used->load(std::memory_order_relaxed) != now) used->store(now, std::memory_order_relaxed);
}

// The frame of table entry `i`'s last bind plus one; 0 none.
uint64_t bound_last_bind(uint32_t i) {
    std::atomic<uint64_t>* p = g_used.get(i);
    return p ? p->load(std::memory_order_relaxed) : 0;
}

// The generation the bound ended entry `i` at (0 none), and whether its
// view is still among the last GRAVE ended (`1` finds it then).
std::pair<uint32_t, bool> bound_marked(uint32_t i) {
    std::atomic<uint64_t>* p = g_marks.get(i);
    if (!p) return {0, false};
    uint64_t v = p->load(std::memory_order_relaxed);
    uint64_t since = ((g_ends.load(std::memory_order_relaxed) & 0xFFFFFFFF) - (v & 0xFFFFFFFF)) & 0xFFFFFFFF;
    return {uint32_t(v >> 32), since < GRAVE};
}

// Whether anything is counted (any switch of this module on).
bool bound_counting() {
    const Switches& s = switches();
    return s.report || s.guard != GUARD_OFF || setnames_mode() != NamesMode::Off;
}

uint32_t bound_guard() { return switches().guard; }

// The number of shapes at which the table is full.
size_t bound_cap() { return switches().cap; }

void bound_add(BoundCount c) { bound_add_n(c, 1); }

void bound_add_n(BoundCount c, uint64_t n) {
    Local& l = t_local;
    l.counts[size_t(c)] += n;
    l.adds += 1;
    if (l.adds >= TOGETHER) {
        l.adds = 0;
        for (size_t k = 0; k < N; ++k) {
            uint64_t v = l.counts[k];
            if (v == 0) continue;
            l.counts[k] = 0;
            g_total[k].fetch_add(v, std::memory_order_relaxed);
        }
    }
}

// Straight to the totals: the must-be-zero counts and the rare ones.
void bound_add_now(BoundCount c) { g_total[size_t(c)].fetch_add(1, std::memory_order_relaxed); }

// The calling thread numbered `shape` new (`Views::shape`), for a view at
// `address`.
void bound_new_shape(const Shape& shape, uint64_t address) {
    if (!bound_counting()) return;
    t_new = true;
    auto g = groups(shape);
    if (t_previous) {
        bool any = false;
        for (size_t k = 0; k < GROUPS; ++k) {
            if (g[k] != (*t_previous)[k]) {
                any = true;
                bound_add_n(differ(k), 1);
            }
        }
        if (!any) bound_add(BoundCount::DifferNone);
    }
    t_previous = g;
    if (g_new_seen.fetch_add(1, std::memory_order_relaxed) % SAMPLE != 0) return;
    std::unique_lock lock(g_distinct_lock, std::try_to_lock);
    if (!lock.owns_lock()) return;
    if (!g_distinct) {
        g_distinct.emplace();
        g_distinct->sets.resize(GROUPS + 1);
    }
    g_distinct->sampled += 1;
    for (size_t k = 0; k < GROUPS; ++k) g_distinct->sets[k].insert(g[k]);
    g_distinct->sets[GROUPS].insert(address);
}

// The table is full and did not number `shape` (hash `h`), of a view at
// `address`: the first time in the minute it counts and is sampled as a new
// shape would be.
void bound_would_shape(const Shape& shape, uint64_t h, uint64_t address) {
    if (!bound_counting()) return;
    bool fresh = false;
    {
        std::unique_lock lock(g_refused_lock, std::try_to_lock);
        if (lock.owns_lock()) {
            if (!g_refused) g_refused.emplace();
            fresh = g_refused->insert(h).second;
        }
    }
    if (fresh) {
        bound_add(BoundCount::WouldShape);
        bound_new_shape(shape, address);
    }
}

// Counts a record's carry (and, if the write numbered a new shape, the new
// shape's).
void bound_carried(Carry c) {
    if (!bound_counting()) return;
    bool fresh_shape = t_new;
    t_new = false;
    static constexpr BoundCount ALL[6] = {BoundCount::CarryFramed, BoundCount::CarryBytes, BoundCount::CarryPieces,
                                          BoundCount::CarryNamed,  BoundCount::CarryLost,  BoundCount::CarryNone};
    static constexpr BoundCount FRESH[6] = {BoundCount::NewFramed, BoundCount::NewBytes, BoundCount::NewPieces,
                                            BoundCount::NewNamed,  BoundCount::NewLost,  BoundCount::NewNone};
    bound_add(ALL[size_t(c)]);
    if (fresh_shape) bound_add(FRESH[size_t(c)]);
}

// Shapes WARNed at: the quarters of the cap reached.
void bound_shapes_reached(size_t shapes) {
    static std::once_flag once[4];
    size_t cap = bound_cap();
    constexpr size_t percents[4] = {50, 75, 90, 100};
    for (size_t k = 0; k < 4; ++k) {
        size_t percent = percents[k];
        size_t at = cap / 100 * percent;
        if (shapes == std::max<size_t>(at, 1) || (percent == 100 && shapes == cap)) {
            std::call_once(once[k], [&] {
                const char* why = "";
                if (percent == 100) {
                    switch (bound_guard()) {
                        case GUARD_VERIFY:
                            why = ": new shapes are table entries; the guard carries their slots and checks them "
                                  "(verify)";
                            break;
                        case GUARD_ON:
                            why = ": new shapes are table entries; the guard keeps their fast paths and bounds them";
                            break;
                        default:
                            why = ": new shapes are table entries from now on, without fast paths, kept for the run";
                            break;
                    }
                }
                logf(Level::Warn, TARGET, "placed views' shapes {} % of the cap{} shapes={} cap={} frame={}", percent,
                     why, shapes, cap, mirror::frame_current());
            });
        }
    }
}

// Every few frames, from the submitting thread (`stage_sweep`): the line
// once a minute.
void bound_tick() {
    if (!bound_counting()) return;
    Clock::time_point now = Clock::now();
    {
        std::unique_lock last(g_last_lock, std::try_to_lock);
        if (!last.owns_lock()) return;
        if (g_last) {
            if (std::chrono::duration_cast<std::chrono::seconds>(now - g_last->at).count() < 60) return;
        } else {
            g_last = Line{now, now, bound_ticks(), mirror::frame_current(), {}, 0, 0, 0};
            return;
        }
    }
    line(false);
}

}  // namespace vicious::gpu::descriptor
