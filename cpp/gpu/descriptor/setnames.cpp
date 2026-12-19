// `VICIOUS_VIEW_SHAPES=report|verify|1`: views of per-frame memory named
// for their frame, not by a shape kept for the run.
//
// A placed buffer view's record names it by its address and the number of
// its shape (`Views::shape`), and the shapes are kept for the run: the route
// makes 200-420 never-seen shapes a frame, nearly all of views of per-frame
// memory (memory the title hands out anew every frame), and the table is
// full at about frame 16,000. Here such a view, whose shape has no number
// and has not been seen in an earlier frame, is named instead by a slot of a
// ring of RING views and that slot's epoch: its record is of the placed kind
// with the reserved shape number FRAMED_SHAPE, and the 40 bits of the
// address hold the slot and the epoch. The slot holds the whole view. A slot
// is taken again only when no write, read or making of its view has used it
// for SETNAMES_AGE frames (a view of per-frame memory is dead after its
// frame; its record's carried slot, `stage_carry`, serves its binds
// meanwhile), under a new epoch: a record of the old epoch names no view
// from then on, never another, and two records with the same words always
// name the same view (what the host keys its slots and kept views by). A
// shape seen again in a later frame is numbered as today
// (`setnames_recurring`): only shapes of one frame are named so. Views
// outside the per-frame memory, textures, mip handles keep their shapes.
//
// - `report`: the choice is made and counted; every record as today.
// - `verify`: records as today (shapes numbered), and each view that `1`
//   would name gets its ring slot too, kept beside its record's words; at
//   each bind of such a record the ring's view is compared with the view its
//   words name. MUST BE ZERO: views differing; binds of a record whose ring
//   slot was taken again (with `1` that bind would find no view).
// - `1`: such views are named by the ring. MUST BE ZERO: binds of a record
//   whose ring slot was taken again (a null view).
#include <algorithm>
#include <charconv>

#include "gpu/descriptor/descriptor.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::descriptor {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::descriptor::setnames";

constexpr uint32_t RING_BITS = 20;
// Views the ring can hold (about 147 MB at most); it uses `g_limit` of
// them, from 262,144 (about 37 MB), doubled when no slot near the cursor is
// idle long enough (14 % of namings found none at 262,144).
constexpr size_t RING = size_t(1) << RING_BITS;
std::atomic<size_t> g_limit{size_t(1) << 18};
constexpr uint32_t EPOCH_BITS = PLACED_ADDRESS_BITS - RING_BITS;
constexpr size_t RING_PAGE = 1 << 10;
// A placed view as words: whether unordered, the resource description, the
// view's description.
constexpr size_t WORDS = 31;

struct Slot {
    // The epoch times two, plus one while its view is written.
    std::atomic<uint64_t> seq{0};
    // The frame of the last use plus one.
    std::atomic<uint64_t> used{0};
    std::atomic<uint32_t> words[WORDS] = {};
    // (`verify`) The record words the view was written with.
    std::atomic<uint64_t> old{0};
};

std::atomic<Slot*> g_pages[RING / RING_PAGE];
std::mutex g_pages_lock;
std::atomic<uint64_t> g_cursor{0};
// Ring slots given since the start.
std::atomic<uint64_t> g_given{0};

Slot* ring_page(size_t n) {
    Slot* page = g_pages[n].load(std::memory_order_acquire);
    if (page) return page;
    std::lock_guard g(g_pages_lock);
    page = g_pages[n].load(std::memory_order_acquire);
    if (!page) {
        page = new Slot[RING_PAGE];
        g_pages[n].store(page, std::memory_order_release);
    }
    return page;
}

std::optional<std::array<uint32_t, WORDS>> encode(const View& view) {
    if (view.kind != ViewKind::Placed) return std::nullopt;
    std::array<uint32_t, WORDS> w{};
    w[0] = view.placed_unordered() ? 1 : 0;
    std::copy(view.placed_resource(), view.placed_resource() + 14, w.begin() + 1);
    std::copy(view.placed_desc(), view.placed_desc() + 16, w.begin() + 15);
    return w;
}

View decode(const std::array<uint32_t, WORDS>& w) { return View::placed(w[0] != 0, w.data() + 1, w.data() + 15); }

uint64_t now() { return mirror::frame_current() + 1; }

void unmap(uint64_t old, uint64_t idx);

// Distinct frames a shape of per-frame memory must be seen in before it is
// numbered (`VICIOUS_VIEW_SHAPES_FRAMES`, default 8, at least 2, at most
// 255). With 2, 15 shapes a frame were numbered, nearly all views of the fed
// heap whose width and element count vary, seen in two frames and never
// again.
uint64_t frames_to_number() {
    static const uint64_t k = [] {
        std::string v = env("VICIOUS_VIEW_SHAPES_FRAMES");
        size_t a = v.find_first_not_of(" \t\r\n");
        size_t b = v.find_last_not_of(" \t\r\n");
        uint64_t n = 0;
        if (a != std::string::npos) {
            auto [end, ec] = std::from_chars(v.data() + a, v.data() + b + 1, n);
            if (ec == std::errc() && end == v.data() + b + 1 && n >= 2) return std::min<uint64_t>(n, 255);
        }
        return uint64_t(8);
    }();
    return k;
}

// Of each shape hash's place, the top 32 bits of the hash, the number of
// distinct frames it was seen in (8 bits, saturating) and the low 24 bits of
// the frame it was last seen in, for `setnames_recurring`.
constexpr uint32_t SEEN_BITS = 20;
std::atomic<uint64_t> g_seen[size_t(1) << SEEN_BITS];

// (`verify`) Shapes numbered only because `verify` keeps records as today,
// where `1` would have named the view by the ring: a later write of the
// shape decides as if it had no number.
std::atomic<uint64_t> g_shadow_only[SHAPES / 64];

// (`verify`) Ring names by the record words a view was written with.
constexpr size_t SHARDS = 64;
struct Shard {
    std::mutex lock;
    std::optional<std::unordered_map<uint64_t, uint64_t>> map;
};
Shard g_map[SHARDS];

Shard& shard(uint64_t words) { return g_map[size_t((words * 0x9E3779B97F4A7C15ull) >> 58) % SHARDS]; }

// (`verify`) The slot `idx` taken again: the words written with its old view
// no longer map to it.
void unmap(uint64_t old, uint64_t idx) {
    Shard& s = shard(old);
    std::lock_guard g(s.lock);
    if (!s.map) return;
    auto it = s.map->find(old);
    if (it != s.map->end() && (it->second & (RING - 1)) == idx) s.map->erase(it);
}

}  // namespace

const char* names_mode_debug(NamesMode m) {
    switch (m) {
        case NamesMode::Report:
            return "Report";
        case NamesMode::Verify:
            return "Verify";
        case NamesMode::On:
            return "On";
        default:
            return "Off";
    }
}

NamesMode setnames_mode() {
    static const NamesMode mode = [] {
        std::string v = env("VICIOUS_VIEW_SHAPES");
        size_t a = v.find_first_not_of(" \t\r\n");
        size_t b = v.find_last_not_of(" \t\r\n");
        std::string t = a == std::string::npos ? std::string() : v.substr(a, b + 1 - a);
        std::transform(t.begin(), t.end(), t.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
        NamesMode m = NamesMode::Off;
        if (t == "report") {
            m = NamesMode::Report;
        } else if (t == "verify") {
            m = NamesMode::Verify;
        } else if (t == "1" || t == "on") {
            m = NamesMode::On;
        }
        if (m != NamesMode::Off) {
            logf(Level::Info, TARGET,
                 "VICIOUS_VIEW_SHAPES={}: placed buffer views of per-frame memory whose shape is new and of one frame "
                 "are named by a ring of {} views (a slot taken again after {} idle frames) instead of a shape kept for "
                 "the run",
                 names_mode_debug(m), RING, SETNAMES_AGE);
        }
        return m;
    }();
    return mode;
}

// A ring name for `view` (written with record words `old` in `verify`): the
// 40 bits a record holds in the place of the address. None if no slot near
// the cursor is idle long enough.
std::optional<uint64_t> setnames_name(const View& view, uint64_t old) {
    auto words = encode(view);
    if (!words) return std::nullopt;
    uint64_t at = now();
    for (int tries = 0; tries < 192; ++tries) {
        // (No idle slot in 64 looks: the ring grows, while it can.)
        if (tries > 0 && tries % 64 == 0) {
            size_t limit = g_limit.load(std::memory_order_relaxed);
            if (limit >= RING) break;
            if (g_limit.compare_exchange_strong(limit, limit * 2, std::memory_order_relaxed))
                bound_add_now(BoundCount::NameRingGrown);
        }
        size_t idx = size_t(g_cursor.fetch_add(1, std::memory_order_relaxed) % g_limit.load(std::memory_order_relaxed));
        Slot& s = ring_page(idx / RING_PAGE)[idx % RING_PAGE];
        uint64_t seq = s.seq.load(std::memory_order_acquire);
        if (seq & 1) continue;
        uint64_t used = s.used.load(std::memory_order_relaxed);
        if (used != 0 && used + SETNAMES_AGE > at) continue;
        uint64_t epoch = ((seq >> 1) + 1) & ((uint64_t(1) << EPOCH_BITS) - 1);
        if (epoch == 0) epoch = 1;
        if (!s.seq.compare_exchange_strong(seq, epoch << 1 | 1, std::memory_order_acq_rel, std::memory_order_relaxed))
            continue;
        uint64_t was = s.old.exchange(old, std::memory_order_relaxed);
        if (was != 0) unmap(was, idx);
        for (size_t k = 0; k < WORDS; ++k) s.words[k].store((*words)[k], std::memory_order_relaxed);
        s.used.store(at, std::memory_order_relaxed);
        s.seq.store(epoch << 1, std::memory_order_release);
        g_given.fetch_add(1, std::memory_order_relaxed);
        return epoch << RING_BITS | uint64_t(idx);
    }
    bound_add_now(BoundCount::NameRingFull);
    return std::nullopt;
}

// The view ring name `name` (40 bits) names; none if its slot was taken
// again since.
std::optional<View> setnames_view(uint64_t name) {
    size_t idx = size_t(name & (RING - 1));
    uint64_t epoch = name >> RING_BITS;
    Slot* page = g_pages[idx / RING_PAGE].load(std::memory_order_acquire);
    if (!page) return std::nullopt;
    Slot& s = page[idx % RING_PAGE];
    uint64_t seq = s.seq.load(std::memory_order_acquire);
    if (seq != epoch << 1) return std::nullopt;
    std::array<uint32_t, WORDS> w{};
    for (size_t k = 0; k < WORDS; ++k) w[k] = s.words[k].load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (s.seq.load(std::memory_order_relaxed) != seq) return std::nullopt;
    uint64_t at = now();
    if (s.used.load(std::memory_order_relaxed) != at) s.used.store(at, std::memory_order_relaxed);
    return decode(w);
}

// The slots the ring uses now.
size_t setnames_limit() { return g_limit.load(std::memory_order_relaxed); }

// Ring slots given since the start.
uint64_t setnames_given() { return g_given.load(std::memory_order_relaxed); }

// Whether the shape whose hash is `h` has been seen in `frames_to_number`
// distinct frames, this one included (and so is numbered as today); notes it
// seen in this one. A collision of hashes only numbers a shape, or names one
// more view by the ring.
bool setnames_recurring(uint64_t h) {
    std::atomic<uint64_t>& place = g_seen[size_t(h >> 8) & ((size_t(1) << SEEN_BITS) - 1)];
    uint64_t frame = mirror::frame_current() & 0xFFFFFF;
    uint64_t mine = h >> 32 << 32;
    uint64_t was = place.load(std::memory_order_relaxed);
    for (;;) {
        uint64_t count;
        if (was >> 32 << 32 != mine) {
            count = 1;
        } else if ((was & 0xFFFFFF) == frame) {
            count = (was >> 24) & 0xFF;
        } else {
            count = std::min<uint64_t>(((was >> 24) & 0xFF) + 1, 255);
        }
        if (place.compare_exchange_weak(was, mine | count << 24 | frame, std::memory_order_relaxed))
            return count >= frames_to_number();
    }
}

bool setnames_shadow_only(uint32_t n) {
    return (g_shadow_only[n / 64].load(std::memory_order_relaxed) & (uint64_t(1) << (n % 64))) != 0;
}

void setnames_set_shadow_only(uint32_t n, bool on) {
    uint64_t bit = uint64_t(1) << (n % 64);
    if (on) {
        g_shadow_only[n / 64].fetch_or(bit, std::memory_order_relaxed);
    } else {
        g_shadow_only[n / 64].fetch_and(~bit, std::memory_order_relaxed);
    }
}

// (`verify`) The record words `old` name a view `1` names by `name`.
void setnames_map(uint64_t old, uint64_t name) {
    Shard& s = shard(old);
    std::lock_guard g(s.lock);
    if (!s.map) s.map.emplace();
    s.map->insert_or_assign(old, name);
}

// (`verify`) At a bind of a record with words `old` naming `current` (its
// view as today): if `1` would have named it by the ring, its view there is
// compared (must be the same), and a slot taken again since is counted (must
// be none).
void setnames_check(uint64_t old, const std::function<std::optional<View>()>& current) {
    uint64_t name = 0;
    {
        Shard& s = shard(old);
        std::lock_guard g(s.lock);
        if (!s.map) return;
        auto it = s.map->find(old);
        if (it == s.map->end()) return;
        name = it->second;
    }
    bound_add(BoundCount::NameChecked);
    auto v = setnames_view(name);
    if (!v) {
        bound_add_now(BoundCount::NameGoneVerify);
        return;
    }
    auto c = current();
    if (!c || !(*c == *v)) bound_add_now(BoundCount::NameDiffer);
}

}  // namespace vicious::gpu::descriptor
