// Diagnostics: why the refreshes of host copies ask what was written
// (`VICIOUS_ASK_WHY=1`, diagnostics builds; off by default). Nothing here
// changes what the layer does.
//
// The unit is one call of `Shadow::update` (or the exact path, by size,
// which never asks) from the submission's batch (hostbatch.cpp). The batch
// merges every refresh step of one copy between two flushes into one span:
// those steps are the unit's members. Each step carries who scheduled it and
// how many bytes the title's call declares the reader may read (Ask); a
// unit's tag is its first member's.
//
// Per unit: the reservation of its span (regions), whether and how often it
// asked, the ranges it asked about and their time, the bytes said written
// (pages copied as never copied or written since), or why it asked nothing;
// the bytes asked about split by the members' declared bytes and by what the
// title's events say about them (the write-combined heap's buffers, from the
// registry wcheap keeps; the coherent heap's by the creation holding them,
// seen_*), and the one reason. Per host copy the same classes, and the
// creation at its start in either heap; every copy that asked about 0.1 MB
// a frame or more is listed, and every copy that asked at all by the kind
// of creation at its start. Logged in the frame lines (askwhy_report).
#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "gpu/common.h"
#include "gpu/mirror/shadow.h"
#include "gpu/mirror/shared.h"
#include "gpu/queue/queue.h"
#include "gpu/resource/views.h"

namespace vicious::gpu::mirror {

#ifndef VICIOUS_DIAGNOSTICS

bool askwhy_switch() { return false; }
void askwhy_busy(uint64_t) {}
void askwhy_finals(uint64_t) {}
void askwhy_asked(uint64_t, uint64_t, uint64_t) {}
void askwhy_said(uint64_t) {}
void askwhy_whole(uint64_t) {}
void askwhy_begin() {}
void askwhy_end(const Shadow&, size_t, size_t, const std::vector<std::tuple<size_t, size_t, Ask>>&, bool) {}
void askwhy_report(double) {}

#else

namespace {

constexpr std::string_view TARGET = "vicious_gpu::askwhy";

using Range = std::pair<size_t, size_t>;

constexpr size_t ASK_WHOS = 17;
constexpr const char* WHO_WORDS[ASK_WHOS] = {
    "root SRV with an engine size",
    "root SRV without a size",
    "root CBV",
    "root UAV",
    "vertex buffer",
    "index buffer",
    "table SRV",
    "table UAV",
    "table CBV",
    "table view of another kind",
    "view heap picked by index (declared: the span of the copy's views)",
    "indirect arguments",
    "title copy source",
    "title copy destination",
    "fill or copy on the card",
    "ray-tracing builder range",
    "ray-tracing whole copy",
};
size_t who_at(Who w) { return std::min<size_t>(size_t(w), ASK_WHOS - 1); }

// ----- The unit in progress, per thread -----

struct Record {
    bool open = false;
    std::vector<Range> asked;
    uint64_t ask_us = 0;
    // Bytes copied as never copied or said written.
    uint64_t said = 0;
    // Bytes copied whole with nothing asked (not watched).
    uint64_t whole = 0;
    // Bytes left alone under shader writes.
    uint64_t busy = 0;
    // Bytes in final ranges (held or copied once).
    uint64_t finals = 0;
};
thread_local Record t_record;

// ----- Intervals -----

// Sorted, joined.
std::vector<Range> joined(std::vector<Range> v) {
    std::erase_if(v, [](const Range& r) { return r.first >= r.second; });
    std::sort(v.begin(), v.end());
    std::vector<Range> out;
    out.reserve(v.size());
    for (const auto& [a, b] : v) {
        if (!out.empty() && a <= out.back().second)
            out.back().second = std::max(out.back().second, b);
        else
            out.emplace_back(a, b);
    }
    return out;
}

// `a` without `b` (both sorted and joined).
std::vector<Range> minus(const std::vector<Range>& a, const std::vector<Range>& b) {
    std::vector<Range> out;
    for (const auto& [x, y] : a) {
        size_t at = x;
        for (const auto& [p, q] : b) {
            if (q <= x) continue;
            if (p >= y) break;
            if (p > at) out.emplace_back(at, p);
            at = std::max(at, q);
        }
        if (at < y) out.emplace_back(at, y);
    }
    return out;
}

// Bytes of [a, b) inside `v` (sorted and joined).
uint64_t over(const std::vector<Range>& v, size_t a, size_t b) {
    auto it = std::partition_point(v.begin(), v.end(), [&](const Range& r) { return r.second <= a; });
    uint64_t n = 0;
    for (; it != v.end() && it->first < b; ++it) n += std::min(it->second, b) - std::max(it->first, a);
    return n;
}

// ----- Classes -----

// What the title's events say about bytes asked about.
constexpr size_t EVENTS = 17;
constexpr size_t E_NEVER_UAV = 0, E_NEVER = 1, E_INIT = 2, E_INIT_OURS = 3, E_OPEN = 4, E_FINAL = 5,
                 E_LOCKED_OURS = 6, E_LOCKED_OTHER = 7, E_NO_BUFFER = 8, E_ELSEWHERE = 9;
// The coherent heap, by the innermost creation holding the bytes: a buffer
// object in the class, one that left it, a creation left out for a
// GPU-write bind or for the readback mark, another creation, none.
constexpr size_t E_COH_OBJECT = 10, E_COH_LEFT = 11, E_COH_GPU = 12, E_COH_READBACK = 13, E_COH_OTHER = 14,
                 E_COH_NONE = 15;
// The coherent heap, in a readback object: the GPU's, so asked only through
// another copy over it.
constexpr size_t E_COH_RB_OBJECT = 16;
constexpr const char* EVENT_WORDS[EVENTS] = {
    "no CPU write since creation, GPU-write bind",
    "no CPU write since creation",
    "initial data only",
    "initial data only, ended by a write of ours",
    "inside an open lock",
    "final",
    "write-locked, ended by a write of ours",
    "write-locked, other",
    "in no heap buffer the creation hook saw",
    "elsewhere",
    "coherent heap, in a buffer object of the class",
    "coherent heap, in a buffer object that left the class",
    "coherent heap, in a creation left out for a GPU-write bind",
    "coherent heap, in a creation left out for the readback mark",
    "coherent heap, in another creation",
    "coherent heap, in no creation seen",
    "coherent heap, in a readback object",
};
using Events = std::array<uint64_t, EVENTS>;

// The buffer object at `start` of `len` bytes, if there is one.
resource::BufRef object_of(size_t start, size_t len) {
    resource::BufRef o = resource::bufobj_at(start);
    if (o && o->len != len) return {};
    return o;
}

// The class in the coherent heap of bytes the creation `d` holds.
size_t coherent_class(const std::optional<resource::SeenDesc>& d) {
    if (!d) return E_COH_NONE;
    if (d->verdict.kind == 0) {
        resource::BufRef o = object_of(d->start, d->len);
        if (!o) return E_COH_OTHER;
        return o->in_class() ? E_COH_OBJECT : E_COH_LEFT;
    }
    if (d->verdict.kind == 1) {
        switch (resource::BufOut(d->verdict.arg)) {
            case resource::BufOut::GpuWrite: return E_COH_GPU;
            case resource::BufOut::Readback: return E_COH_READBACK;
            case resource::BufOut::ReadbackObject: return E_COH_RB_OBJECT;
            default: return E_COH_OTHER;
        }
    }
    return E_COH_OTHER;
}

// Bytes of [a, b) by EVENTS.
void events(size_t a, size_t b, Events& out) {
    const std::vector<Range> wc = regions_wc_heap_parts(a, b);
    uint64_t in_wc = 0;
    for (const auto& r : wc) in_wc += r.second - r.first;
    const uint64_t rest = (b - a) - in_wc;
    if (rest > 0) {
        std::vector<Range> coherent;
        for (const Range& r : minus({{a, b}}, wc))
            if (regions_in_coherent(r.first, r.second - r.first)) coherent.push_back(r);
        if (!coherent.empty()) {
            uint64_t in_coherent = 0;
            for (const auto& [p, q] : coherent)
                for (const auto& [x, y, d] : resource::seen_pieces(p, q)) {
                    out[coherent_class(d)] += y - x;
                    in_coherent += y - x;
                }
            out[E_ELSEWHERE] += rest - std::min(in_coherent, rest);
        } else {
            out[E_ELSEWHERE] += rest;
        }
    }
    if (wc.empty()) return;
    // The pieces of the heap's parts, each with its buffer's class: 0 none
    // seen, 1 never written (GPU-write bind), 2 never written, 3 initial data
    // only, 4 write-locked.
    std::vector<Range> pieces;
    std::vector<uint8_t> kinds;
    for (const auto& [x, y] : wc) {
        size_t at = x;
        for (const vicious_gpu_wcheap_buf& buf : wcheap_meeting(x, y)) {
            const size_t p = std::max(buf.memory, x), q = std::min(buf.memory + buf.len, y);
            if (p > at) {
                pieces.emplace_back(at, p);
                kinds.push_back(0);
            }
            pieces.emplace_back(p, q);
            uint8_t kind = 4;
            if (buf.write_locks == 0) kind = buf.initial_data ? 3 : ((buf.bind & 0x80) ? 1 : 2);
            kinds.push_back(kind);
            at = q;
        }
        if (at < y) {
            pieces.emplace_back(at, y);
            kinds.push_back(0);
        }
    }
    const std::vector<std::array<size_t, 3>> states = wcheap_states(pieces.data(), pieces.size());
    for (size_t i = 0; i < pieces.size() && i < states.size(); ++i) {
        const uint64_t n = pieces[i].second - pieces[i].first;
        uint64_t fin = states[i][0], open = states[i][1], ours = states[i][2];
        switch (kinds[i]) {
            case 0: out[E_NO_BUFFER] += n; break;
            case 1: out[E_NEVER_UAV] += n; break;
            case 2: out[E_NEVER] += n; break;
            case 3:
                ours = std::min(ours, n);
                out[E_INIT_OURS] += ours;
                out[E_INIT] += n - ours;
                break;
            default:
                open = std::min(open, n);
                fin = std::min(fin, n - open);
                ours = std::min(ours, n - open - fin);
                out[E_OPEN] += open;
                out[E_FINAL] += fin;
                out[E_LOCKED_OURS] += ours;
                out[E_LOCKED_OTHER] += n - open - fin - ours;
                break;
        }
    }
}

// Why a unit asked nothing.
constexpr size_t NONES = 8;
constexpr const char* NONE_WORDS[NONES] = {
    "owned by the GPU",
    "by size (copied whole)",
    "nothing of the copy",
    "not watched (copied whole)",
    "wholly final",
    "wholly under shader writes",
    "final and under shader writes",
    "other",
};
// The one reason of a unit that asked.
constexpr size_t REASONS = 6;
constexpr const char* REASON_WORDS[REASONS] = {
    "only beyond its declared bytes",
    "only buffers with no CPU write seen since creation",
    "only bytes ended by a write of ours",
    "only bytes in no known buffer or chunk",
    "only inside an open lock",
    "mixed",
};
// What a mixed one holds.
constexpr size_t MIX = 6;
constexpr const char* MIX_WORDS[MIX] = {"beyond declared",    "no CPU write", "ended by ours",
                                        "no buffer or chunk", "open lock",    "other"};

// ----- Counts -----

// Per (reservation, who).
struct Row {
    uint64_t units = 0, asking = 0, askings = 0, ask_us = 0, refreshed = 0, declared = 0, unknown_units = 0;
    // Asked bytes: inside the declared, size unknown, beyond the declared
    // inside a member, between the members.
    std::array<uint64_t, 4> asked{};
    uint64_t repeats = 0, repeats_asked = 0, repeats_nothing = 0, merged = 0, merged_mixed = 0;
};

// Per reservation.
struct Res {
    uint64_t units = 0;
    // Distinct copies per frame, summed over frames.
    uint64_t copies = 0;
    std::array<uint64_t, NONES> nones{};
    Events events{};
    std::array<uint64_t, REASONS> reasons{};
    std::array<uint64_t, MIX> mix{};
};

// Per host copy.
struct CopyRow {
    uint64_t start = 0, len = 0;
    bool window = false;
    size_t base = 0;
    uint64_t units = 0, askings = 0;
    // Distinct ranges per frame, summed over frames.
    uint64_t ranges = 0;
    uint64_t asked = 0, said = 0;
    std::array<uint64_t, ASK_WHOS> who{};
    Events events{};
    // The creation at its start when first seen in the report's span, and
    // the creations meeting it.
    bool looked = false;
    std::optional<resource::SeenDesc> at_start;
    size_t creations = 0;
};

struct PairHash {
    size_t operator()(const std::pair<size_t, size_t>& k) const { return k.first * 1000003u ^ k.second; }
};
struct TripleHash {
    size_t operator()(const std::tuple<uint64_t, size_t, size_t>& k) const {
        return size_t(std::get<0>(k)) * 1000003u ^ std::get<1>(k) * 31 ^ std::get<2>(k);
    }
};

struct Stats {
    // By (reservation, who).
    std::unordered_map<std::pair<size_t, size_t>, Row, PairHash> rows;
    std::unordered_map<size_t, Res> res;
    std::unordered_map<uint64_t, CopyRow> copies;
    // The frame the sets are of, and (copy, from, to) and (reservation,
    // copy) seen in it.
    uint64_t frame = 0;
    std::unordered_set<std::tuple<uint64_t, size_t, size_t>, TripleHash> ranges;
    std::unordered_set<std::pair<size_t, size_t>, PairHash> seen;
    // Since the start: units, units that asked, askings, asking µs, bytes
    // asked, repeats that asked for nothing.
    std::array<uint64_t, 6> ever{};
};

std::mutex STATS_LOCK;
Stats& STATS = *new Stats();

double mb(uint64_t bytes, double frames) { return double(bytes) / 1e6 / frames; }

}  // namespace

bool askwhy_switch() {
    static const bool on = [] {
        const bool v = env("VICIOUS_ASK_WHY") == "1";
        if (v)
            log(Level::Debug, TARGET,
                "why refreshes ask (VICIOUS_ASK_WHY=1): every refresh of a host copy is classified by who asked for "
                "it, its declared bytes and the title's events over the bytes it asks about (diagnostics)");
        return v;
    }();
    return on;
}

void askwhy_busy(uint64_t bytes) {
    if (askwhy_on() && t_record.open) t_record.busy += bytes;
}
void askwhy_finals(uint64_t bytes) {
    if (askwhy_on() && t_record.open) t_record.finals += bytes;
}
void askwhy_asked(uint64_t first, uint64_t last, uint64_t us) {
    if (askwhy_on() && t_record.open) {
        t_record.asked.emplace_back(size_t(first), size_t(last));
        t_record.ask_us += us;
    }
}
void askwhy_said(uint64_t bytes) {
    if (askwhy_on() && t_record.open) t_record.said += bytes;
}
void askwhy_whole(uint64_t bytes) {
    if (askwhy_on() && t_record.open) t_record.whole += bytes;
}

void askwhy_begin() {
    Record& r = t_record;
    r.asked.clear();
    r.ask_us = r.said = r.whole = r.busy = r.finals = 0;
    r.open = true;
}

void askwhy_end(const Shadow& shadow, size_t from, size_t to,
                const std::vector<std::tuple<size_t, size_t, Ask>>& members, bool exact) {
    Record record;
    if (!exact) {
        record = std::move(t_record);
        t_record = Record{};
    }
    const uint64_t start = shadow.start, len = shadow.len;
    from = std::max(from, size_t(start));
    to = std::min(to, size_t(start + len));
    if (members.empty()) return;
    const size_t who = who_at(std::get<2>(members.front()).who);
    const size_t base = regions_base_of(from);
    // The members' declared bytes, the bytes of those without a size, and
    // all their bytes.
    std::vector<Range> known_v, unknown_v, all_v;
    for (const auto& [a, n, ask] : members) {
        if (ask.declared != UINT64_MAX) {
            const uint64_t d = std::min<uint64_t>(ask.declared, SIZE_MAX);
            known_v.emplace_back(a, a > SIZE_MAX - d ? SIZE_MAX : a + size_t(d));
        } else {
            unknown_v.emplace_back(a, a + n);
        }
        all_v.emplace_back(a, a + n);
    }
    const std::vector<Range> known = joined(known_v);
    const std::vector<Range> unknown = minus(joined(unknown_v), known);
    all_v.insert(all_v.end(), known.begin(), known.end());
    const std::vector<Range> all = joined(all_v);
    std::array<uint64_t, 4> split{};
    Events by_event{};
    uint64_t asked_bytes = 0;
    for (const auto& [a, b] : record.asked) {
        const uint64_t n = b - a;
        asked_bytes += n;
        const uint64_t inside = over(known, a, b);
        const uint64_t sizeless = over(unknown, a, b);
        const uint64_t between = n - std::min(over(all, a, b), n);
        split[0] += inside;
        split[1] += sizeless;
        split[3] += between;
        const uint64_t taken = inside + sizeless + between;
        split[2] += n > taken ? n - taken : 0;
        events(a, b, by_event);
    }
    const bool asked = !record.asked.empty();
    std::optional<size_t> none;
    if (!asked) {
        const bool owned = shadow.owned && !shadow.uploaded && !shadow.fed;
        if (owned)
            none = 0;
        else if (exact)
            none = 1;
        else if (from >= to)
            none = 2;
        else if (record.whole > 0)
            none = 3;
        else if (record.finals > 0 && record.busy > 0)
            none = 6;
        else if (record.finals > 0)
            none = 4;
        else if (record.busy > 0)
            none = 5;
        else
            none = 7;
    }
    std::optional<std::pair<size_t, std::array<bool, MIX>>> reason;
    if (asked) {
        const uint64_t beyond = split[2] + split[3];
        const uint64_t never = by_event[E_NEVER_UAV] + by_event[E_NEVER];
        const uint64_t ours = by_event[E_INIT_OURS] + by_event[E_LOCKED_OURS];
        const uint64_t nothing = by_event[E_NO_BUFFER] + by_event[E_COH_NONE];
        const uint64_t open = by_event[E_OPEN];
        const uint64_t sum = never + ours + nothing + open;
        const uint64_t other = asked_bytes > sum ? asked_bytes - sum : 0;
        const uint64_t v[5] = {beyond, never, ours, nothing, open};
        size_t only = 5;
        for (size_t i = 0; i < 5; ++i)
            if (v[i] >= asked_bytes && asked_bytes > 0) {
                only = i;
                break;
            }
        reason = std::pair{only, std::array<bool, MIX>{beyond > 0, never > 0, ours > 0, nothing > 0, open > 0,
                                                        other > 0}};
    }
    const bool merged = members.size() > 1;
    bool mixed = false;
    bool unknown_size = false;
    for (const auto& [a, n, ask] : members) {
        mixed = mixed || who_at(ask.who) != who;
        unknown_size = unknown_size || ask.declared == UINT64_MAX;
    }
    const uint64_t declared = over(known, from, to);
    const uint64_t frame = queue::presented();
    std::lock_guard hold(STATS_LOCK);
    Stats& s = STATS;
    if (s.frame != frame) {
        s.frame = frame;
        s.ranges.clear();
        s.seen.clear();
    }
    const bool repeat = !s.ranges.insert({shadow.id, from, to}).second;
    const bool new_copy = s.seen.insert({base, size_t(shadow.id)}).second;
    Row& row = s.rows[{base, who}];
    row.units += 1;
    row.asking += asked;
    row.askings += record.asked.size();
    row.ask_us += record.ask_us;
    row.refreshed += to > from ? to - from : 0;
    row.declared += declared;
    row.unknown_units += unknown_size;
    for (size_t i = 0; i < 4; ++i) row.asked[i] += split[i];
    if (repeat) {
        row.repeats += 1;
        if (asked) {
            row.repeats_asked += 1;
            if (record.said == 0) {
                row.repeats_nothing += 1;
                s.ever[5] += 1;
            }
        }
    }
    row.merged += merged;
    row.merged_mixed += mixed;
    Res& res = s.res[base];
    res.units += 1;
    res.copies += new_copy;
    if (none) res.nones[*none] += 1;
    for (size_t i = 0; i < EVENTS; ++i) res.events[i] += by_event[i];
    if (reason) {
        res.reasons[reason->first] += 1;
        if (reason->first == 5)
            for (size_t i = 0; i < MIX; ++i) res.mix[i] += reason->second[i];
    }
    CopyRow& c = s.copies[shadow.id];
    c.start = start;
    c.len = len;
    c.window = shadow.window;
    c.base = base;
    if (!c.looked) {
        const size_t s0 = size_t(start), e0 = size_t(start + len);
        c.looked = true;
        c.at_start = resource::seen_holding(s0);
        c.creations = resource::seen_meeting(s0, e0, 0).second;
    }
    for (size_t i = 0; i < EVENTS; ++i) c.events[i] += by_event[i];
    c.units += 1;
    c.askings += record.asked.size();
    c.ranges += !repeat;
    c.asked += asked_bytes;
    c.said += record.said;
    c.who[who] += 1;
    const uint64_t add[5] = {1, uint64_t(asked), record.asked.size(), record.ask_us, asked_bytes};
    for (size_t i = 0; i < 5; ++i) s.ever[i] += add[i];
}

void askwhy_report(double frames) {
    if (!askwhy_on()) return;
    decltype(Stats::rows) rows_map;
    decltype(Stats::res) res_map;
    decltype(Stats::copies) copies_map;
    std::array<uint64_t, 6> ever{};
    {
        std::lock_guard hold(STATS_LOCK);
        rows_map.swap(STATS.rows);
        res_map.swap(STATS.res);
        copies_map.swap(STATS.copies);
        ever = STATS.ever;
    }
    auto per = [&](uint64_t n) { return double(n) / frames; };
    uint64_t units = 0, distinct = 0;
    for (const auto& [_, r] : res_map) {
        units += r.units;
        distinct += r.copies;
    }
    auto sum = [&](auto f) {
        uint64_t n = 0;
        for (const auto& [_, r] : rows_map) n += f(r);
        return n;
    };
    logf(Level::Debug, TARGET,
         "  why refreshes ask (VICIOUS_ASK_WHY), per frame: {:.0f} refreshes (calls of Shadow::update and take_exact, "
         "each the merged steps of one copy) of {:.0f} distinct host copies ({:.1f} a copy), {:.0f} asked what was "
         "written in {:.0f} askings, {:.1f} ms, about {:.1f} MB; {:.0f} repeat a (copy, range) refreshed earlier in "
         "the frame, {:.0f} of those asked, {:.0f} of those found nothing written (asked for nothing); since the "
         "start {} refreshes, {} that asked, {} askings in {:.0f} ms about {:.0f} MB, {} repeats asked for nothing",
         per(units), per(distinct), distinct > 0 ? double(units) / double(distinct) : 0.0,
         per(sum([](const Row& r) { return r.asking; })), per(sum([](const Row& r) { return r.askings; })),
         double(sum([](const Row& r) { return r.ask_us; })) / 1e3 / frames,
         mb(sum([](const Row& r) { return r.asked[0] + r.asked[1] + r.asked[2] + r.asked[3]; }), frames),
         per(sum([](const Row& r) { return r.repeats; })), per(sum([](const Row& r) { return r.repeats_asked; })),
         per(sum([](const Row& r) { return r.repeats_nothing; })), ever[0], ever[1], ever[2], double(ever[3]) / 1e3,
         double(ever[4]) / 1e6, ever[5]);
    if (!wcheap_any_buffer())
        log(Level::Debug, TARGET,
            "  why refreshes ask: no creation of a write-combined heap buffer was seen (the hooks may not be placed "
            "for this build): its bytes count as in no buffer");
    // Rows by (reservation, who), most asking time first.
    std::vector<std::pair<std::pair<size_t, size_t>, Row>> rows(rows_map.begin(), rows_map.end());
    std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
        return a.second.ask_us != b.second.ask_us ? a.second.ask_us > b.second.ask_us : a.second.units > b.second.units;
    });
    std::unordered_map<size_t, std::string> names;
    auto name = [&](size_t base) -> std::string {
        auto it = names.find(base);
        if (it == names.end()) it = names.emplace(base, regions_describe(base)).first;
        return it->second;
    };
    for (const auto& [key, r] : rows) {
        logf(Level::Debug, TARGET,
             "  ask-why {} | {}: {:.1f} refreshes, {:.1f} asking ({:.1f} askings, {:.2f} ms); {:.2f} MB refreshed, "
             "{:.2f} MB declared, {:.1f} with a size unknown; asked about {:.2f} MB inside the declared, {:.2f} MB "
             "beyond it in its refreshes, {:.2f} MB between merged refreshes, {:.2f} MB with the size unknown; {:.1f} "
             "repeats in the frame ({:.1f} asked, {:.1f} for nothing); {:.1f} merged from several refreshes ({:.1f} "
             "with other askers)",
             name(key.first), WHO_WORDS[key.second], per(r.units), per(r.asking), per(r.askings),
             double(r.ask_us) / 1e3 / frames, mb(r.refreshed, frames), mb(r.declared, frames), per(r.unknown_units),
             mb(r.asked[0], frames), mb(r.asked[2], frames), mb(r.asked[3], frames), mb(r.asked[1], frames),
             per(r.repeats), per(r.repeats_asked), per(r.repeats_nothing), per(r.merged), per(r.merged_mixed));
    }
    // Per reservation, most refreshes first.
    std::vector<std::pair<size_t, Res>> res(res_map.begin(), res_map.end());
    std::stable_sort(res.begin(), res.end(), [](const auto& a, const auto& b) { return a.second.units > b.second.units; });
    auto list = [&](const char* const* words, const uint64_t* v, size_t n) {
        std::string s;
        for (size_t i = 0; i < n; ++i)
            if (v[i] > 0) s += std::format("{}{} {:.1f}", s.empty() ? "" : ", ", words[i], per(v[i]));
        return s.empty() ? std::string("none") : s;
    };
    for (const auto& [base, r] : res) {
        logf(Level::Debug, TARGET,
             "  ask-why {}: {:.1f} refreshes of {:.1f} distinct copies a frame; asked nothing: {}; the one reason of "
             "those that asked: {}{}",
             name(base), per(r.units), per(r.copies), list(NONE_WORDS, r.nones.data(), NONES),
             list(REASON_WORDS, r.reasons.data(), REASONS),
             r.reasons[5] > 0 ? std::format(" (mixed holding: {})", list(MIX_WORDS, r.mix.data(), MIX)) : std::string());
        if (std::any_of(r.events.begin(), r.events.end(), [](uint64_t n) { return n > 0; })) {
            auto e = [&](size_t i) { return mb(r.events[i], frames); };
            logf(Level::Debug, TARGET,
                 "  ask-why {}: MB asked about by the title's events: write-combined heap: no CPU write since "
                 "creation, GPU-write bind {:.2f}, without it {:.2f}; initial data only, never locked {:.2f} (and "
                 "ended by a write of ours {:.2f}); write-locked: inside an open lock {:.2f}, final {:.2f}, ended by a "
                 "write of ours {:.2f}, other {:.2f}; in no buffer the creation hook saw {:.2f}; coherent heap: in a "
                 "buffer object of the class {:.2f}, in one that left it {:.2f}, in a creation left out for a "
                 "GPU-write bind {:.2f}, for the readback mark {:.2f}, in a readback object {:.2f}, in another "
                 "creation {:.2f}, in no creation seen {:.2f}; elsewhere {:.2f}",
                 name(base), e(E_NEVER_UAV), e(E_NEVER), e(E_INIT), e(E_INIT_OURS), e(E_OPEN), e(E_FINAL),
                 e(E_LOCKED_OURS), e(E_LOCKED_OTHER), e(E_NO_BUFFER), e(E_COH_OBJECT), e(E_COH_LEFT), e(E_COH_GPU),
                 e(E_COH_READBACK), e(E_COH_RB_OBJECT), e(E_COH_OTHER), e(E_COH_NONE), e(E_ELSEWHERE));
        }
    }
    // Every copy that asked about 0.1 MB a frame or more, most bytes first,
    // with the creation at its start and its bytes by class.
    auto class_words = [&](const Events& v) {
        std::string s;
        for (size_t i = 0; i < EVENTS; ++i)
            if (v[i] > 0) s += std::format("{}{} {:.3f}", s.empty() ? "" : ", ", EVENT_WORDS[i], mb(v[i], frames));
        return s.empty() ? std::string("none") : s;
    };
    auto object_words = [&](const resource::SeenDesc& d) -> std::string {
        resource::BufRef o = object_of(d.start, d.len);
        if (!o) return {};
        const std::string_view why = o->left_words();
        return why.empty() ? std::string("; a buffer object in the class")
                           : std::format("; a buffer object that left the class by {}", why);
    };
    std::vector<std::pair<uint64_t, CopyRow>> copies;
    for (auto& [id, c] : copies_map)
        if (c.askings > 0) copies.emplace_back(id, c);
    std::stable_sort(copies.begin(), copies.end(), [](const auto& a, const auto& b) {
        return a.second.asked != b.second.asked ? a.second.asked > b.second.asked : a.second.askings > b.second.askings;
    });
    size_t listed = 0;
    for (const auto& [_, c] : copies) listed += mb(c.asked, frames) >= 0.1;
    logf(Level::Debug, TARGET,
         "  ask-why copies: {} host copies asked; the {} that asked about 0.1 MB a frame or more follow, then every "
         "copy that asked by the creation at its start",
         copies.size(), listed);
    auto top_of = [](const std::array<uint64_t, ASK_WHOS>& who) {
        size_t top = 0;
        for (size_t i = 1; i < ASK_WHOS; ++i)
            if (who[i] >= who[top]) top = i;
        return std::pair{top, who[top]};
    };
    for (size_t k = 0; k < listed; ++k) {
        const auto& [id, c] = copies[k];
        const auto [top, n] = top_of(c.who);
        const size_t start = size_t(c.start);
        std::string creation;
        if (c.at_start) {
            const resource::SeenDesc& d = *c.at_start;
            creation = std::format("; the creation at its start: {}{}", resource::seen_words(d), object_words(d));
            const std::vector<vicious_gpu_wcheap_buf> met = wcheap_meeting(start, start + 1);
            if (!met.empty() && met.front().memory == d.start) {
                const vicious_gpu_wcheap_buf& b = met.front();
                creation += std::format("; in the heap's registry: initial data {}, {} write locks{}",
                                        b.initial_data ? "yes" : "no", b.write_locks,
                                        b.taken ? std::format(", the GPU's ({} sent up at unlocks)", b.lock_uploads)
                                                : std::string());
            }
        } else {
            creation = "; no creation seen at its start";
        }
        logf(Level::Debug, TARGET,
             "  ask-why copy {} {:#x}+{:#x} ({}, in {}): per frame {:.1f} refreshes, {:.1f} askings, {:.1f} distinct "
             "ranges, {:.2f} MB asked about, {:.3f} MB said written; asked for most by {} ({:.0f}%); MB asked about "
             "by class: {}{}; {} creations meet the copy",
             id, c.start, c.len, c.window ? "a window outside buffers" : "a buffer", name(c.base), per(c.units),
             per(c.askings), per(c.ranges), mb(c.asked, frames), mb(c.said, frames), WHO_WORDS[top],
             c.units > 0 ? double(n) * 100.0 / double(c.units) : 0.0, class_words(c.events), creation, c.creations);
    }
    // Every copy that asked, by the kind of creation at its start (alike but
    // for start and size) and reservation.
    struct Group {
        uint64_t copies = 0, units = 0, askings = 0, asked = 0, said = 0;
        Events events{};
        std::array<uint64_t, ASK_WHOS> who{};
        std::pair<uint64_t, uint64_t> len{UINT64_MAX, 0};
        // Copies whose span holds more than the creation at its start.
        uint64_t wider = 0, in_class = 0;
        std::map<std::string, uint64_t> left;
        std::optional<std::string> kind;
    };
    // By reservation and the creation's kind in words (empty: none seen).
    std::map<std::pair<size_t, std::string>, Group> groups;
    for (const auto& [_, c] : copies) {
        const std::string kind = c.at_start ? "k" + resource::seen_kind_words(*c.at_start) : std::string();
        Group& g = groups[{c.base, kind}];
        if (c.at_start && !g.kind) g.kind = resource::seen_kind_words(*c.at_start);
        g.copies += 1;
        g.units += c.units;
        g.askings += c.askings;
        g.asked += c.asked;
        g.said += c.said;
        for (size_t i = 0; i < EVENTS; ++i) g.events[i] += c.events[i];
        for (size_t i = 0; i < ASK_WHOS; ++i) g.who[i] += c.who[i];
        g.len = {std::min(g.len.first, c.len), std::max(g.len.second, c.len)};
        if (c.at_start) {
            const resource::SeenDesc& d = *c.at_start;
            g.wider += c.start < d.start || c.start + c.len > d.start + d.len;
            if (resource::BufRef o = object_of(d.start, d.len)) {
                const std::string_view why = o->left_words();
                if (why.empty())
                    g.in_class += 1;
                else
                    g.left[std::string(why)] += 1;
            }
        }
    }
    std::vector<std::pair<size_t, const Group*>> order;
    for (const auto& [key, g] : groups) order.emplace_back(key.first, &g);
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) {
        return a.second->askings != b.second->askings ? a.second->askings > b.second->askings
                                                      : a.second->asked > b.second->asked;
    });
    for (const auto& [base, gp] : order) {
        const Group& g = *gp;
        const auto [top, n] = top_of(g.who);
        uint64_t left_n = 0;
        std::string left;
        for (const auto& [w, k] : g.left) {
            left_n += k;
            left += std::format("{}{} that left it by {}", left.empty() ? "" : ", ", k, w);
        }
        const std::string objects =
            g.in_class + left_n == 0
                ? std::string()
                : std::format("; buffer objects: {} in the class{}{}", g.in_class, left.empty() ? "" : ", ", left);
        logf(Level::Debug, TARGET,
             "  ask-why by creation, in {}: {} copies of {} asked, per frame {:.1f} refreshes, {:.1f} askings, {:.2f} "
             "MB asked about, {:.3f} MB said written; asked for most by {} ({:.0f}%); MB asked about by class: {}; "
             "{}{} ({} copies span more than it)",
             name(base), g.copies,
             g.len.first == g.len.second ? std::format("{} B", g.len.first)
                                         : std::format("{} to {} B", g.len.first, g.len.second),
             per(g.units), per(g.askings), mb(g.asked, frames), mb(g.said, frames), WHO_WORDS[top],
             g.units > 0 ? double(n) * 100.0 / double(g.units) : 0.0, class_words(g.events),
             g.kind ? std::format("the creation at their start: {}", *g.kind)
                    : std::string("no creation seen at their start"),
             objects, g.wider);
    }
}

#endif  // VICIOUS_DIAGNOSTICS

}  // namespace vicious::gpu::mirror
