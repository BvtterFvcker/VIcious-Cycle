// Diagnostics: every buffer creation seen in the two heaps, with what became
// of it (registered, or why not), and the asks that find no registered
// object named by the creation they fall in (the miss count).
//
// The creations are kept from their creation to their release
// (gbuf_release_parts for memory the buffer owned, gbuf_release for borrowed
// memory); one that allocated memory takes the place of every record over
// it. Records on borrowed memory may lie over another's. In diagnostics
// builds each miss is counted by the innermost creation holding its address
// (what became of it, borrowed or not, its creation chain), or, inside none,
// by its 64 KiB page and the ask's title return chain.
#include "gpu/resource/views.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <map>

#include "gpu/mirror/shadow.h"

namespace vicious::gpu::resource {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::bufobj::seen";
constexpr auto RELAXED = std::memory_order_relaxed;

struct Creation {
    size_t len;
    bool borrowed;
    SeenVerdict verdict;
    Chain chain;
    // The creator's bind flags and mem_flags, and whether it ran inside
    // gbuf_ring_fill (a ring member), as the creation hook read them
    // (wcheap's creation_under_way); none: not under way.
    std::optional<std::tuple<uint16_t, uint16_t, bool>> flags;
};

using Key = std::pair<size_t, uint64_t>;

// By start and order of creation.
std::mutex g_lock;
std::map<Key, Creation> g_creations;
std::atomic<uint64_t> g_seq{0};

SeenDesc desc_of(size_t start, const Creation& c) {
    SeenDesc d;
    d.start = start;
    d.len = c.len;
    d.borrowed = c.borrowed;
    d.verdict = c.verdict;
    d.flags = c.flags;
    d.chain = c.chain;
    return d;
}

// Records looked at back from an address (a creation starting before it that
// holds it lies among them: records over one another are few).
constexpr size_t BACK = 64;

// The innermost creation holding `address` among the BACK records starting
// at or below it: its key (none: none holds it).
std::optional<Key> innermost(size_t address) {
    auto it = g_creations.upper_bound(Key{address, UINT64_MAX});
    std::optional<Key> best;
    size_t best_len = 0;
    for (size_t n = 0; n < BACK && it != g_creations.begin(); n++) {
        --it;
        const Creation& c = it->second;
        if (!(address < it->first.first + c.len)) continue;
        // (min_by_key: the first of equal lengths, from the highest down.)
        if (!best || c.len < best_len) {
            best = it->first;
            best_len = c.len;
        }
    }
    return best;
}

// A miss inside a creation: (what became of it, borrowed, its chain).
using InKey = std::tuple<SeenVerdict, bool, Chain>;

struct InRow {
    uint64_t asks = 0;
    // Of them ending past the creation's end, and by how much at most.
    uint64_t crossing = 0;
    size_t over = 0;
    // The last creation's start and bytes.
    size_t start = 0;
    size_t len = 0;
};

// A miss inside no creation: (64 KiB page, the ask's title chain).
using PageKey = std::pair<size_t, Chain>;

struct PageRow {
    uint64_t asks;
    size_t min;
    size_t max;
};

// At most this many page rows; asks beyond them are counted only.
constexpr size_t PAGE_ROWS = 4096;

std::mutex g_inside_lock;
std::map<InKey, InRow> g_inside;
std::mutex g_outside_lock;
std::map<PageKey, PageRow> g_outside;
// Misses inside a creation, inside none, inside none past the page rows.
std::atomic<uint64_t> g_named[3];

// Rows printed per table.
constexpr size_t ROWS = 12;

}  // namespace

std::string seen_verdict_words(SeenVerdict verdict, bool borrowed) {
    std::string_view what;
    switch (verdict.kind) {
    case 0:
        what = verdict.arg == 0 ? "registered (write-combined heap)" : "registered (coherent heap)";
        break;
    case 1:
        what = BUF_OUT_WORDS[std::min<size_t>(verdict.arg, BUF_OUTS - 1)];
        break;
    case 2:
        what = "no class (a texture)";
        break;
    default:
        what = "no class (not decided)";
        break;
    }
    return borrowed ? std::format("borrowed memory, {}", what) : std::string(what);
}

std::string seen_kind_words(const SeenDesc& d) {
    std::string flags;
    if (d.flags) {
        auto [bind, mem_flags, ring] = *d.flags;
        flags = std::format("bind {:#x}, mem_flags {:#x} (CPU's kind {}, GPU's kind {}{}){}", bind, mem_flags,
                            mem_flags & 3, (mem_flags >> 3) & 3,
                            ((mem_flags >> 3) & 2) != 0 ? ", the readback mark" : "", ring ? ", a ring member" : "");
    } else {
        flags = "flags not read";
    }
    return std::format("{}, {}, created by {}", flags, seen_verdict_words(d.verdict, d.borrowed),
                       rings_chain_words(d.chain));
}

std::string seen_words(const SeenDesc& d) {
    return std::format("{} B at {:#x}, {}", d.len, d.start, seen_kind_words(d));
}

void seen_seen(size_t start, size_t len, bool borrowed, SeenVerdict verdict, const BufObject* object) {
    if (len == 0) return;
    Chain chain{};
    if (object)
        chain = object->chain;
    else
        mirror::writers_title_chain(chain.data(), 16);
    std::optional<std::tuple<uint16_t, uint16_t, bool>> flags = mirror::wcheap_creation_under_way();
    uint64_t seq = g_seq.fetch_add(1, RELAXED);
    size_t end = start > SIZE_MAX - len ? SIZE_MAX : start + len;
    std::lock_guard g(g_lock);
    if (!borrowed) {
        // Memory just allocated: what was recorded over it is gone.
        std::vector<Key> gone;
        auto it = g_creations.lower_bound(Key{end, 0});
        for (size_t n = 0; n < 64 && it != g_creations.begin(); n++) {
            --it;
            if (it->first.first + it->second.len > start) gone.push_back(it->first);
        }
        for (const Key& k : gone) g_creations.erase(k);
    }
    g_creations.insert_or_assign(Key{start, seq}, Creation{len, borrowed, verdict, chain, flags});
}

std::optional<SeenDesc> seen_holding(size_t address) {
    std::lock_guard g(g_lock);
    std::optional<Key> k = innermost(address);
    if (!k) return std::nullopt;
    return desc_of(k->first, g_creations.at(*k));
}

std::pair<std::vector<SeenDesc>, size_t> seen_meeting(size_t from, size_t to, size_t most) {
    std::lock_guard g(g_lock);
    std::vector<SeenDesc> v;
    size_t n = 0;
    size_t before = 0;
    auto it = g_creations.lower_bound(Key{to, 0});
    while (it != g_creations.begin()) {
        --it;
        const Key& k = it->first;
        const Creation& c = it->second;
        if (k.first < from) {
            before += 1;
            if (before > BACK) break;
            if (k.first + c.len <= from) continue;
        }
        n += 1;
        if (v.size() < most) v.push_back(desc_of(k.first, c));
    }
    std::reverse(v.begin(), v.end());
    return {std::move(v), n};
}

std::vector<std::tuple<size_t, size_t, std::optional<SeenDesc>>> seen_pieces(size_t from, size_t to) {
    std::vector<SeenDesc> meet = seen_meeting(from, to, 64).first;
    std::vector<std::tuple<size_t, size_t, std::optional<SeenDesc>>> out;
    if (meet.empty()) {
        out.emplace_back(from, to, std::nullopt);
        return out;
    }
    std::vector<size_t> cuts{from, to};
    for (const SeenDesc& d : meet) {
        cuts.push_back(std::clamp(d.start, from, to));
        cuts.push_back(std::clamp(d.start + d.len, from, to));
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    for (size_t i = 0; i + 1 < cuts.size(); i++) {
        size_t a = cuts[i], b = cuts[i + 1];
        std::optional<SeenDesc> d;
        for (const SeenDesc& m : meet) {
            if (!(m.start <= a && b <= m.start + m.len)) continue;
            // (min_by_key: the first of equal lengths.)
            if (!d || m.len < d->len) d = m;
        }
        if (!out.empty() && std::get<1>(out.back()) == a && std::get<2>(out.back()) == d)
            std::get<1>(out.back()) = b;
        else
            out.emplace_back(a, b, d);
    }
    return out;
}

void seen_gone(size_t start, bool borrowed) {
    std::lock_guard g(g_lock);
    auto it = g_creations.lower_bound(Key{start, 0});
    while (it != g_creations.end() && it->first.first == start) {
        if (it->second.borrowed == borrowed)
            it = g_creations.erase(it);
        else
            ++it;
    }
}

void seen_missed(size_t address, size_t end) {
    struct Hit {
        size_t start, len;
        SeenVerdict verdict;
        bool borrowed;
        Chain chain;
    };
    std::optional<Hit> hit;
    {
        std::lock_guard g(g_lock);
        if (std::optional<Key> k = innermost(address)) {
            const Creation& c = g_creations.at(*k);
            hit = Hit{k->first, c.len, c.verdict, c.borrowed, c.chain};
        }
    }
    if (hit) {
        g_named[0].fetch_add(1, RELAXED);
        std::lock_guard g(g_inside_lock);
        InRow& row = g_inside[InKey{hit->verdict, hit->borrowed, hit->chain}];
        row.asks += 1;
        if (end > hit->start + hit->len) {
            row.crossing += 1;
            row.over = std::max(row.over, end - (hit->start + hit->len));
        }
        row.start = hit->start;
        row.len = hit->len;
    } else {
        Chain chain{};
        mirror::writers_title_chain(chain.data(), 48);
        size_t size = end - address;
        std::lock_guard g(g_outside_lock);
        PageKey key{address >> 16, chain};
        if (auto it = g_outside.find(key); it != g_outside.end()) {
            it->second.asks += 1;
            it->second.min = std::min(it->second.min, size);
            it->second.max = std::max(it->second.max, size);
            g_named[1].fetch_add(1, RELAXED);
        } else if (g_outside.size() < PAGE_ROWS) {
            g_outside.emplace(key, PageRow{1, size, size});
            g_named[1].fetch_add(1, RELAXED);
        } else {
            g_named[2].fetch_add(1, RELAXED);
        }
    }
}

void seen_report() {
    size_t now = 0;
    std::map<std::pair<SeenVerdict, bool>, std::pair<uint64_t, uint64_t>> by;
    {
        std::lock_guard g(g_lock);
        for (const auto& [_, c] : g_creations) {
            auto& e = by[{c.verdict, c.borrowed}];
            e.first += 1;
            e.second += c.len;
        }
        now = g_creations.size();
    }
    std::vector<std::pair<std::pair<SeenVerdict, bool>, std::pair<uint64_t, uint64_t>>> kinds(by.begin(), by.end());
    std::stable_sort(kinds.begin(), kinds.end(),
                     [](const auto& a, const auto& b) { return a.second.first > b.second.first; });
    std::string kinds_text;
    for (size_t i = 0; i < kinds.size(); i++) {
        if (i) kinds_text += ", ";
        kinds_text += std::format("{} {} ({:.1f} MB)", seen_verdict_words(kinds[i].first.first, kinds[i].first.second),
                                  kinds[i].second.first, double(kinds[i].second.second) / 1e6);
    }
    logf(Level::Debug, TARGET,
         "  buffer objects, creations seen in the two heaps and not released: {}; by what became of them: {}", now,
         kinds.empty() ? std::string("none") : kinds_text);
    std::string inside;
    {
        std::lock_guard g(g_inside_lock);
        std::vector<std::pair<const InKey*, const InRow*>> rows;
        for (const auto& [k, r] : g_inside) rows.emplace_back(&k, &r);
        std::stable_sort(rows.begin(), rows.end(),
                         [](const auto& a, const auto& b) { return a.second->asks > b.second->asks; });
        for (size_t i = 0; i < rows.size() && i < ROWS; i++) {
            if (i) inside += "; ";
            const auto& [verdict, borrowed, chain] = *rows[i].first;
            const InRow& r = *rows[i].second;
            inside += std::format("{} asks ({} ending past its end, by up to {} B): {}, {} B at {:#x}, created by {}",
                                  r.asks, r.crossing, r.over, seen_verdict_words(verdict, borrowed), r.len, r.start,
                                  rings_chain_words(chain));
        }
    }
    std::string outside;
    {
        std::lock_guard g(g_outside_lock);
        std::vector<std::pair<const PageKey*, const PageRow*>> rows;
        for (const auto& [k, r] : g_outside) rows.emplace_back(&k, &r);
        std::stable_sort(rows.begin(), rows.end(),
                         [](const auto& a, const auto& b) { return a.second->asks > b.second->asks; });
        for (size_t i = 0; i < rows.size() && i < ROWS; i++) {
            if (i) outside += "; ";
            const auto& [page, chain] = *rows[i].first;
            const PageRow& r = *rows[i].second;
            outside += std::format("page {:#x}: {} asks of {} to {} B, asked by {}", page << 16, r.asks, r.min, r.max,
                                   rings_chain_words(chain));
        }
    }
    logf(Level::Debug, TARGET,
         "  buffer objects, the misses named since the start: {} inside a creation seen in the two heaps, {} inside "
         "none ({} more past {} page rows, not named); by the creation they fall in, the {} most: {}",
         g_named[0].load(RELAXED), g_named[1].load(RELAXED), g_named[2].load(RELAXED), PAGE_ROWS, ROWS,
         inside.empty() ? std::string("none") : inside);
    logf(Level::Debug, TARGET,
         "  buffer objects, the misses inside no creation since the start by 64 KiB page and the ask's title chain, "
         "the {} most: {}",
         ROWS, outside.empty() ? std::string("none") : outside);
}

}  // namespace vicious::gpu::resource

#endif  // VICIOUS_DIAGNOSTICS
