// Streamed memory: the layer's allocator in the title's stream pager's
// place. One arena serves both of the pager's windows: blocks of 64 KiB
// pages from a buddy allocator, small chunks as 4 KiB slots of a page
// (sixteen to a page, CPU and GPU pages apart). Pages are committed when
// handed out and decommitted when given back, unless a storage read still
// writes them (then they rest until it is done). The title's pool counters
// (used, budget, starved, peak) are kept under its own lock.
//
// Hydrogen phase 8.7b.10: the pool's budget follows the card
// (VICIOUS_STREAM_FOLLOW, on unless 0). The title's budget as the run began
// (or as --stream-budget set it) is the most; 8 s with the card's use past
// its target lowers it by a sixteenth, 45 s with 2 GB spare under the target
// raises it by one, never below half of it nor below 2,500 MB (scripted
// scenes crash under that). The category budgets follow in proportion. While
// the card has room nothing changes.
//
// The loan (VICIOUS_STREAM_LOAN, on unless 0): a lowered budget holds the
// title to less than its console gives it. While the title holds the game
// until the streaming around a point is in (bit 1 of its pause reasons),
// a pool full of what it may not give back lets nothing it waits for come
// in, and the title takes that for a deadlock and breaks. In that pause a
// map the lowered budget refuses raises the budget instead: by what the map
// needs and 64 MB more, up to the pool's use and the card's room under its
// target, at most the title's own budget. Once the pause is over the budget
// goes back down to the lowered one at every hand-out and release, never
// under the use.

#include <intrin.h>

#include <bit>
#include <chrono>
#include <map>
#include <set>

#include "bridge/gpumips.h"
#include "gpu/memory/shared.h"
#include "bridge/gpumirror.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::pager";
constexpr size_t PAGE = 64 << 10;
constexpr size_t SLOT = 4 << 10;
constexpr uint64_t BIG = 61442;
constexpr size_t MAX_ORDER = 20;
constexpr size_t CATEGORIES = 10;

enum : size_t {
    BLOCKS_CPU = 0, BLOCKS_GPU = 1, SLOTS_CPU = 2, SLOTS_GPU = 3, FREED_CPU = 5, FREED_GPU = 6, FREED_SLOTS_CPU = 7,
    FREED_SLOTS_GPU = 8, SMALL_PAGES = 10, SMALL_EMPTIED = 11, MADE_SMALL = 12, TRIMS = 13, REFUSED_BUDGET = 14,
    REFUSED_MAPS = 15, REFUSED_ROOM = 16, RESTED = 21, COMMITS = 22, DECOMMITS = 23, SYSTEM_NS = 24,
    IN_FLIGHT_ASKS = 25, IN_FLIGHT_NS = 26, COUNTS = 27
};

std::atomic<uint64_t> g_frame[COUNTS];
std::atomic<uint64_t> g_breaches{0}, g_committed{0}, g_asked{0};
std::atomic<size_t> g_arena[2];
std::atomic<size_t> g_reserved{0};
std::atomic<bool> g_installed{false};
vicious_gpu_pager_title g_title{};
int32_t (*g_in_flight)(size_t, size_t) = nullptr;

// Hand-outs refused for any counted reason since the start, never reset
// (the streaming pressure takes differences).
std::atomic<uint64_t> g_refused_total{0};

void add(size_t i, uint64_t n) {
    g_frame[i].fetch_add(n, std::memory_order_relaxed);
    if (i == REFUSED_BUDGET || i == REFUSED_ROOM || i == REFUSED_MAPS)
        g_refused_total.fetch_add(n, std::memory_order_relaxed);
}

// VICIOUS_PAGER_PENDING_BLOCKS (on unless `0`): a new small page of a map
// is charged with the map's blocks, which are counted only once the whole
// map is handed out: the page is refused if the pool's use, those blocks
// and the page pass the budget. Off: refused only at a use equal to the
// budget, the blocks uncounted (the map's estimate packs slots of the CPU
// and the GPU into one page; the pages cannot share).
bool pending_blocks_on() {
    static const bool ON = [] {
        const bool on = env("VICIOUS_PAGER_PENDING_BLOCKS") != "0";
        logf(Level::Info, TARGET,
             "streamed memory: a map's new small page is charged with the map's blocks not yet counted "
             "(VICIOUS_PAGER_PENDING_BLOCKS) on={}",
             on);
        return on;
    }();
    return ON;
}

uint64_t ns_since(std::chrono::steady_clock::time_point t) {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t).count());
}

template <typename... Args>
void breach(std::format_string<Args...> fmt, Args&&... args) {
    constexpr uint64_t SAID = 64;
    uint64_t n = g_breaches.fetch_add(1, std::memory_order_relaxed);
    if (n < SAID)
        logf(Level::Error, TARGET, "streamed memory: {} (an invariant of the allocator broken; {} so far)",
             std::format(fmt, std::forward<Args>(args)...), n + 1);
    else if (n == SAID)
        log(Level::Error, TARGET, "streamed memory: further broken invariants are counted in the report only");
}

uint64_t read64(size_t at) { return *reinterpret_cast<volatile uint64_t*>(at); }
void write64(size_t at, uint64_t v) { *reinterpret_cast<volatile uint64_t*>(at) = v; }

uint64_t round64k(uint64_t bytes) { return (bytes + 0xFFFF) & ~uint64_t(0xFFFF); }

// ---- the loan (VICIOUS_STREAM_LOAN) ----

constexpr uint64_t LOAN_STEP = 64ull << 20;
// The title's own pool budget and the lowered one, in bytes (0 while the
// title's own stands: nothing is lent); whether the budget stands past the
// lowered one by a loan; loans made, repaid.
std::atomic<uint64_t> g_own{0}, g_lowered{0};
std::atomic<bool> g_lent{false};
std::atomic<uint64_t> g_loans{0}, g_repaid{0};

bool loan_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_STREAM_LOAN") != "0";
        logf(Level::Info, TARGET,
             "streamed memory: in the title's streaming pause a map the lowered budget refuses raises it, up to the "
             "card's room and the title's own budget, given back after the pause (VICIOUS_STREAM_LOAN) on={}",
             v);
        return v;
    }();
    return on;
}

// Whether the title holds the game until the streaming around a point is in.
bool streaming_pause() {
    if (g_title.pause == 0) return false;
    return (*reinterpret_cast<volatile uint8_t*>(g_title.pause) & 2) != 0;
}

void lower_budget() {
    uint64_t asked = g_asked.load(std::memory_order_relaxed) & ~uint64_t(0xFFFF);
    if (asked == 0) return;
    const auto& t = g_title;
    uint64_t own = read64(t.budget);
    if (own == 0 || asked >= own) {
        logf(Level::Warn, TARGET,
             "streamed memory: the budget asked for (--stream-budget) is not below the title's, which stays asked_mb={} "
             "title_mb={}",
             asked >> 20, own >> 20);
        return;
    }
    std::string was, now;
    for (size_t i = 0; i < CATEGORIES; i++) {
        size_t at = t.categories + i * 8;
        uint64_t c0 = read64(at);
        uint64_t hi = 0, rem = 0;
        uint64_t lo = _umul128(c0, asked, &hi);
        uint64_t c1 = (hi < own ? _udiv128(hi, lo, own, &rem) : c0) & ~uint64_t(0xFFFF);
        write64(at, c1);
        if (i) {
            was += ", ";
            now += ", ";
        }
        was += std::format("{:.1f}", double(c0) / 1048576.0);
        now += std::format("{:.1f}", double(c1) / 1048576.0);
    }
    write64(t.budget, asked);
    g_own.store(own, std::memory_order_relaxed);
    g_lowered.store(asked, std::memory_order_relaxed);
    logf(Level::Info, TARGET,
         "streamed memory: the title's pool budget lowered from {} MB to {} MB (--stream-budget), its category budgets "
         "from {} MB to {} MB",
         own >> 20, asked >> 20, was, now);
}

// The title's pool lock while it lives.
struct Locked {
    Locked() { reinterpret_cast<void(__stdcall*)(size_t)>(g_title.lock_fn)(g_title.lock); }
    ~Locked() { reinterpret_cast<void(__stdcall*)(size_t)>(g_title.unlock_fn)(g_title.lock); }
    Locked(const Locked&) = delete;
    uint64_t used() const { return read64(g_title.used); }
    void set_used(uint64_t v) const { write64(g_title.used, v); }
    uint64_t budget() const { return read64(g_title.budget); }
    void starve() const { *reinterpret_cast<volatile uint8_t*>(g_title.starved) = 1; }
    void peak() const {
        uint64_t u = used();
        if (read64(g_title.peak) < u) write64(g_title.peak, u);
    }
};

// ---- the budget that follows the card ----

constexpr uint64_t FOLLOW_FLOOR = 2500ull << 20;
constexpr uint64_t FOLLOW_SPARE = 2048ull << 20;
constexpr auto FOLLOW_NEAR_FOR = std::chrono::seconds(8);
constexpr auto FOLLOW_SPARE_FOR = std::chrono::seconds(45);
constexpr auto FOLLOW_EVERY = std::chrono::milliseconds(250);

struct Follow {
    std::mutex lock;
    bool taken = false;  // the title's budgets read
    uint64_t base = 0;   // the title's pool budget as the run began
    uint64_t categories[CATEGORIES] = {};
    uint32_t sixteenths = 16;
    uint32_t least = 16;  // the lowest step allowed
    std::optional<std::chrono::steady_clock::time_point> near_since, spare_since;
    std::chrono::steady_clock::time_point looked{};
    uint64_t changes = 0;
};
Follow g_follow;

bool follow_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_STREAM_FOLLOW") != "0";
        logf(Level::Info, TARGET,
             "streamed memory: the pool's budget follows the card (VICIOUS_STREAM_FOLLOW, 0 turns it off) on={}: a "
             "sixteenth less after 8 s past the card's target, one more after 45 s with 2 GB spare; never below "
             "half of the title's nor below 2,500 MB",
             v);
        return v;
    }();
    return on;
}

// The title's pool and category budgets at `sixteenths` of the run's first,
// under the title's pool lock.
void follow_apply(Follow& f, uint32_t sixteenths) {
    const uint64_t budget = sixteenths >= 16 ? f.base : (f.base / 16 * sixteenths) & ~uint64_t(0xFFFF);
    Locked t;
    for (size_t i = 0; i < CATEGORIES; i++) {
        const uint64_t c0 = f.categories[i];
        const uint64_t c1 = sixteenths >= 16 ? c0 : (c0 / 16 * sixteenths) & ~uint64_t(0xFFFF);
        write64(g_title.categories + i * 8, c1);
    }
    g_own.store(f.base, std::memory_order_relaxed);
    g_lowered.store(sixteenths >= 16 ? 0 : budget, std::memory_order_relaxed);
    // (VICIOUS_STREAM_LOAN: a loan stands until the pause is over.)
    if (g_lent.load(std::memory_order_relaxed) && budget < t.budget()) return;
    write64(g_title.budget, budget);
}

// Looks at the card at most every 250 ms (outside the title's pool lock).
void follow_card() {
    if (!g_installed.load(std::memory_order_relaxed) || g_arena[1].load(std::memory_order_relaxed) == 0) return;
    if (!follow_on()) return;
    Follow& f = g_follow;
    std::unique_lock hold(f.lock, std::try_to_lock);
    if (!hold.owns_lock()) return;
    const auto now = std::chrono::steady_clock::now();
    if (now - f.looked < FOLLOW_EVERY) return;
    f.looked = now;
    if (!f.taken) {
        f.taken = true;
        f.base = read64(g_title.budget);
        for (size_t i = 0; i < CATEGORIES; i++) f.categories[i] = read64(g_title.categories + i * 8);
        const uint64_t floor = std::max(f.base / 2, FOLLOW_FLOOR);
        f.least = f.base > floor ? uint32_t(std::min<uint64_t>(16, (floor * 16 + f.base - 1) / f.base)) : 16;
        logf(Level::Info, TARGET,
             "streamed memory: the pool's budget follows the card from {} MB, at least {} MB ({}/16)",
             f.base >> 20, (f.base / 16 * f.least) >> 20, f.least);
    }
    if (f.base == 0 || f.least >= 16) return;
    const std::optional<Figures> card = figures();
    if (!card) return;
    const uint64_t target = card->target();
    const bool past = card->used > target;
    const bool spare = !past && target - card->used >= FOLLOW_SPARE;
    if (!past) f.near_since.reset();
    if (!spare) f.spare_since.reset();
    uint32_t to = f.sixteenths;
    if (past) {
        if (!f.near_since) f.near_since = now;
        if (now - *f.near_since >= FOLLOW_NEAR_FOR && f.sixteenths > f.least) {
            to = f.sixteenths - 1;
            f.near_since = now;
        }
    } else if (spare && f.sixteenths < 16) {
        if (!f.spare_since) f.spare_since = now;
        if (now - *f.spare_since >= FOLLOW_SPARE_FOR) {
            to = f.sixteenths + 1;
            f.spare_since = now;
        }
    }
    if (to == f.sixteenths) return;
    follow_apply(f, to);
    f.changes += 1;
    logf(Level::Info, TARGET,
         "streamed memory: the pool's budget {} from {} MB to {} MB ({}/16; the card {} MB used, its target {} MB; "
         "change {} of the run)",
         to < f.sixteenths ? "lowered" : "raised", (f.base / 16 * f.sixteenths) >> 20,
         (to >= 16 ? f.base : f.base / 16 * to) >> 20, to, card->used >> 20, target >> 20, f.changes);
    f.sixteenths = to;
}

enum class Kind : uint8_t { Cpu, Gpu };
const char* kind_name(Kind k) { return k == Kind::Cpu ? "Cpu" : "Gpu"; }

struct Block {
    uint8_t order;
    Kind kind;
    uint32_t committed;
};

struct Small {
    bool gpu;
    uint16_t used;
};

std::pair<uint32_t, uint32_t> longest_free(uint16_t used) {
    std::pair<uint32_t, uint32_t> best{0, 0};
    uint32_t at = 0, run = 0;
    for (uint32_t slot = 0; slot < 16; slot++) {
        if (!((used >> slot) & 1)) {
            if (run == 0) at = slot;
            run++;
            if (run > best.second) best = {at, run};
        } else {
            run = 0;
        }
    }
    return best;
}

std::optional<uint32_t> first_fit(uint16_t used, uint32_t n) {
    uint16_t mask = uint16_t((1u << n) - 1);
    for (uint32_t slot = 0; slot + n <= 16; slot++)
        if (!(used & uint16_t(mask << slot))) return slot;
    return std::nullopt;
}

struct Buddy {
    std::vector<std::set<uint32_t>> free;
    explicit Buddy(uint32_t pages) : free(MAX_ORDER + 1) {
        uint32_t at = 0;
        while (at < pages) {
            uint32_t order = 0;
            for (int k = int(MAX_ORDER); k >= 0; k--) {
                if (at % (1u << k) == 0 && uint64_t(at) + (1ull << k) <= pages) {
                    order = uint32_t(k);
                    break;
                }
            }
            free[order].insert(at);
            at += 1u << order;
        }
    }
    std::optional<uint32_t> take(size_t order) {
        std::optional<std::pair<size_t, uint32_t>> best;
        for (size_t k = order; k <= MAX_ORDER; k++)
            if (!free[k].empty() && (!best || *free[k].begin() < best->second)) best = {k, *free[k].begin()};
        if (!best) return std::nullopt;
        auto [k, at] = *best;
        free[k].erase(at);
        while (k > order) {
            k--;
            free[k].insert(at + (1u << k));
        }
        return at;
    }
    void give(uint32_t at, size_t order) {
        while (order < MAX_ORDER) {
            uint32_t buddy = at ^ (1u << order);
            if (!free[order].erase(buddy)) break;
            at = std::min(at, buddy);
            order++;
        }
        free[order].insert(at);
    }
};

size_t order_for(uint64_t bytes) {
    uint64_t pages = std::max<uint64_t>((bytes + PAGE - 1) / PAGE, 1);
    return size_t(std::countr_zero(std::bit_ceil(pages)));
}

uint32_t slots_for(uint64_t size) { return uint32_t(std::clamp<uint64_t>((size + 4095) >> 12, 1, 16)); }

struct State {
    size_t base;
    uint32_t pages;
    Buddy buddy;
    std::map<uint32_t, Block> blocks;
    std::map<uint32_t, Small> smalls;
    std::set<uint32_t> runs[2][17];
    std::vector<std::tuple<uint32_t, size_t, uint32_t>> resting;
    uint64_t counted = 0;

    State(size_t b, uint32_t p) : base(b), pages(p), buddy(p) {}

    size_t address(uint32_t page) const { return base + size_t(page) * PAGE; }
    std::optional<uint32_t> page_of(size_t address) const {
        if (address < base) return std::nullopt;
        uint32_t page = uint32_t((address - base) / PAGE);
        return page < pages ? std::optional(page) : std::nullopt;
    }
    bool written(uint32_t page, size_t order) const {
        if (!g_in_flight) return false;
        auto started = std::chrono::steady_clock::now();
        bool w = g_in_flight(address(page), PAGE << order) != 0;
        add(IN_FLIGHT_ASKS, 1);
        add(IN_FLIGHT_NS, ns_since(started));
        return w;
    }
    void give(uint32_t page, size_t order, uint32_t committed) {
        if (written(page, order)) {
            resting.emplace_back(page, order, committed);
            add(RESTED, 1);
        } else {
            decommit(page, committed);
            buddy.give(page, order);
        }
    }
    void settle() {
        if (resting.empty()) return;
        auto was = std::move(resting);
        resting.clear();
        for (auto [page, order, committed] : was) {
            if (written(page, order)) {
                resting.emplace_back(page, order, committed);
            } else {
                decommit(page, committed);
                buddy.give(page, order);
            }
        }
    }
    bool commit(uint32_t page, uint32_t n) const {
        auto started = std::chrono::steady_clock::now();
        size_t at = address(page), len = size_t(n) * PAGE;
        void* done = VirtualAlloc(reinterpret_cast<void*>(at), len, MEM_COMMIT, PAGE_READWRITE);
        add(SYSTEM_NS, ns_since(started));
        if (!done) {
            logf(Level::Error, TARGET,
                 "streamed memory: the host refused to commit pages of the arena; the hand-out is refused at={:#x} "
                 "len={:#x} error={}",
                 at, len, GetLastError());
            return false;
        }
        add(COMMITS, 1);
        g_committed.fetch_add(len, std::memory_order_relaxed);
        return true;
    }
    void decommit(uint32_t page, uint32_t n) const {
        auto started = std::chrono::steady_clock::now();
        size_t at = address(page), len = size_t(n) * PAGE;
        bool done = VirtualFree(reinterpret_cast<void*>(at), len, MEM_DECOMMIT) != 0;
        add(SYSTEM_NS, ns_since(started));
        if (!done) {
            logf(Level::Error, TARGET,
                 "streamed memory: the host refused to decommit pages of the arena; they stay committed at={:#x} "
                 "len={:#x} error={}",
                 at, len, GetLastError());
            return;
        }
        add(DECOMMITS, 1);
        g_committed.fetch_sub(len, std::memory_order_relaxed);
    }
    std::optional<size_t> block(uint64_t bytes, Kind kind) {
        size_t order = order_for(bytes);
        settle();
        auto page = buddy.take(order);
        if (!page) {
            add(REFUSED_ROOM, 1);
            return std::nullopt;
        }
        uint32_t committed = uint32_t(round64k(bytes) / PAGE);
        if (!commit(*page, committed)) {
            buddy.give(*page, order);
            add(REFUSED_ROOM, 1);
            return std::nullopt;
        }
        blocks[*page] = Block{uint8_t(order), kind, committed};
        counted += round64k(bytes);
        return address(*page);
    }
    std::optional<Block> unblock(size_t address_, uint64_t bytes, Kind kind, const char* what) {
        auto page = page_of(address_);
        if (page && address(*page) != address_) page.reset();
        auto it = page ? blocks.find(*page) : blocks.end();
        if (it == blocks.end()) {
            breach("{}: {:#x}+{:#x} is no block handed out; nothing is given back", what, address_, bytes);
            return std::nullopt;
        }
        Block b = it->second;
        if (b.kind != kind || (PAGE << b.order) < round64k(bytes)) {
            breach("{}: {:#x}+{:#x} does not match the block handed out there ({}, {:#x} bytes); nothing is given back",
                   what, address_, bytes, kind_name(b.kind), PAGE << b.order);
            return std::nullopt;
        }
        blocks.erase(it);
        give(*page, b.order, b.committed);
        counted = counted > round64k(bytes) ? counted - round64k(bytes) : 0;
        vicious_gpu_pieces_released(address_, PAGE << b.order);
        vicious_gpu_rt_released(address_, PAGE << b.order);
        return b;
    }
    void index(uint32_t page, Small s, bool on) {
        size_t run = s.used == UINT16_MAX ? 0 : longest_free(s.used).second;
        if (run == 0) return;
        auto& set = runs[s.gpu ? 1 : 0][run];
        if (on)
            set.insert(page);
        else
            set.erase(page);
    }
    void set_small(uint32_t page, Small s) {
        auto it = smalls.find(page);
        if (it != smalls.end()) {
            index(page, it->second, false);
            it->second = s;
        } else {
            smalls.emplace(page, s);
        }
        index(page, s, true);
    }
    // `pending`: the bytes of the map's blocks, counted once it is handed out
    // (VICIOUS_PAGER_PENDING_BLOCKS).
    std::optional<size_t> slots(const Locked& t, uint32_t n, bool gpu, uint64_t pending) {
        if (n <= 15) {
            std::optional<uint32_t> found;
            for (size_t run = n; run <= 16; run++) {
                auto& set = runs[gpu ? 1 : 0][run];
                if (!set.empty() && (!found || *set.begin() < *found)) found = *set.begin();
            }
            if (found) {
                Small s = smalls.at(*found);
                uint32_t slot = *first_fit(s.used, n);
                s.used |= uint16_t(((1u << n) - 1) << slot);
                set_small(*found, s);
                return address(*found) + slot * SLOT;
            }
        }
        if (pending_blocks_on() ? t.used() + pending + PAGE > t.budget() : t.used() == t.budget()) {
            add(REFUSED_BUDGET, 1);
            return std::nullopt;
        }
        settle();
        auto page = buddy.take(0);
        if (!page) {
            add(REFUSED_ROOM, 1);
            return std::nullopt;
        }
        if (!commit(*page, 1)) {
            buddy.give(*page, 0);
            add(REFUSED_ROOM, 1);
            return std::nullopt;
        }
        t.set_used(t.used() + PAGE);
        counted += PAGE;
        set_small(*page, Small{gpu, uint16_t((1u << n) - 1)});
        add(SMALL_PAGES, 1);
        return address(*page);
    }
    void unslot(const Locked& t, size_t address_, uint32_t n, const char* what) {
        auto page = page_of(address_);
        if (!page) {
            breach("{}: {:#x} is outside the arena; nothing is given back", what, address_);
            return;
        }
        uint32_t slot = uint32_t((address_ - address(*page)) / SLOT);
        if (n == 0 || slot + n > 16 || address_ % SLOT != 0) {
            breach("{}: {} slots from {:#x} do not lie in one small page; nothing is given back", what, n, address_);
            return;
        }
        if (!smalls.count(*page)) {
            auto b = blocks.find(*page);
            if (b != blocks.end() && b->second.order == 0) {
                bool gpu = b->second.kind == Kind::Gpu;
                blocks.erase(b);
                set_small(*page, Small{gpu, UINT16_MAX});
                add(MADE_SMALL, 1);
            } else {
                breach("{}: {} slots from {:#x}, a page that is no small page; nothing is given back", what, n,
                       address_);
                return;
            }
        }
        Small s = smalls.at(*page);
        uint16_t mask = uint16_t(((1u << n) - 1) << slot);
        if ((s.used & mask) != mask) {
            breach("{}: {} slots from {:#x}, of which some were not handed out (page {:#06x}); nothing is given back",
                   what, n, address_, s.used);
            return;
        }
        s.used &= uint16_t(~mask);
        vicious_gpu_pieces_released(address_, size_t(n) << 12);
        vicious_gpu_rt_released(address_, size_t(n) << 12);
        if (s.used != 0) {
            set_small(*page, s);
            return;
        }
        index(*page, smalls.at(*page), false);
        smalls.erase(*page);
        give(*page, 0, 1);
        t.set_used(t.used() - PAGE);
        counted = counted > PAGE ? counted - PAGE : 0;
        add(SMALL_EMPTIED, 1);
        vicious_gpu_texevents_unmapped(address(*page), PAGE);
    }
};

std::mutex g_state_lock;
std::unique_ptr<State> g_state;

// VICIOUS_STREAM_LOAN: the card's room under its target, if a loan may be
// asked (a lowered budget, the title's streaming pause, figures of the
// card), read before the title's pool lock.
std::optional<uint64_t> loan_room() {
    if (g_lowered.load(std::memory_order_relaxed) == 0 || !streaming_pause() || !loan_on()) return std::nullopt;
    const std::optional<Figures> card = figures();
    if (!card) return std::nullopt;
    const uint64_t target = card->target();
    return target > card->used ? target - card->used : 0;
}

// VICIOUS_STREAM_LOAN: once the pause is over, the budget back down to the
// lowered one, never under the use. Under the title's pool lock.
void repay(const Locked& t) {
    if (!g_lent.load(std::memory_order_relaxed) || streaming_pause()) return;
    const uint64_t lowered = g_lowered.load(std::memory_order_relaxed);
    const uint64_t budget = t.budget();
    const uint64_t to = std::min(budget, std::max(lowered, round64k(t.used())));
    if (to != budget) write64(g_title.budget, to);
    if (to <= lowered || lowered == 0) {
        g_lent.store(false, std::memory_order_relaxed);
        const uint64_t n = g_repaid.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n <= 8 || n % 64 == 0)
            logf(Level::Info, TARGET,
                 "streamed memory: the streaming pause is over; the pool's budget is back at {} MB (loan {} of the "
                 "run repaid)",
                 to >> 20, n);
    }
}

// VICIOUS_STREAM_LOAN: raises the budget so that `need` more bytes fit, up to
// the pool's use and `room` (the card's), at most the title's own budget.
// Whether they fit then. Under the title's pool lock.
bool lend(const Locked& t, uint64_t need, uint64_t room) {
    const uint64_t used = t.used(), own = g_own.load(std::memory_order_relaxed);
    if (own == 0) return false;
    const uint64_t ceiling = std::max(std::min(own, used + room) & ~uint64_t(0xFFFF), used);
    if (used + need > ceiling) return false;
    const uint64_t was = t.budget();
    const uint64_t to = std::max(was, std::min(ceiling, round64k(used + need + LOAN_STEP)));
    write64(g_title.budget, to);
    g_lent.store(true, std::memory_order_relaxed);
    const uint64_t n = g_loans.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 8 || n % 64 == 0)
        logf(Level::Info, TARGET,
             "streamed memory: in the title's streaming pause the pool's budget is raised from {} MB to {} MB for a "
             "map of {} KB (the card's room {} MB, the title's own budget {} MB; loan {} of the run)",
             was >> 20, to >> 20, need >> 10, room >> 20, own >> 20, n);
    return true;
}


uint64_t* chunk(uint8_t* map, size_t i) { return reinterpret_cast<uint64_t*>(map + 16 + 24 * i); }
uint64_t field(uint8_t* map, size_t i, size_t f) {
    uint64_t v;
    std::memcpy(&v, chunk(map, i) + f, 8);
    return v;
}
void set_field(uint8_t* map, size_t i, size_t f, uint64_t v) { std::memcpy(chunk(map, i) + f, &v, 8); }

void trim(State& st, const Locked& t, size_t at, uint64_t size, uint16_t kept) {
    add(TRIMS, 1);
    uint64_t keep = ((uint64_t(kept) << 12) + 0xFFFF) & 0x1FFF0000;
    uint64_t gone = ((size + 4095) & ~uint64_t(0xFFFF)) - keep;
    if (size >= BIG) {
        auto page = st.page_of(at);
        if (page && st.address(*page) != at) page.reset();
        auto b = page ? st.blocks.find(*page) : st.blocks.end();
        if (b == st.blocks.end()) {
            breach("a trim of {:#x}+{:#x}, which is no block; nothing is given back", at, size);
            return;
        }
        if (b->second.order != 0 || gone != 0) {
            breach("a trim of {:#x}+{:#x} to {} slots, a block of {} pages: not a shape the title makes; the chunk is "
                   "kept whole",
                   at, size, kept, 1u << b->second.order);
            return;
        }
        if (kept & 0xF) st.unslot(t, at + (size_t(kept) << 12), 16 - uint32_t(kept & 0xF), "a trim");
        return;
    }
    if (gone != 0)
        breach("a trim of the small chunk {:#x}+{:#x} to {} slots, which the title's release would mishandle; its slots "
               "past those go back",
               at, size, kept);
    uint32_t n = slots_for(size);
    if (kept < n) st.unslot(t, at + (size_t(kept) << 12), n - kept, "a trim of a small chunk");
}

}  // namespace

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

int32_t vicious_gpu_pager_meets_window(uint64_t at, uint64_t len) {
    uint64_t base = g_arena[0].load(std::memory_order_relaxed), size = g_reserved.load(std::memory_order_relaxed);
    uint64_t end = at + std::max<uint64_t>(len, 1);
    if (end < at) end = UINT64_MAX;
    return size != 0 && at < base + size && base < end;
}

int32_t vicious_gpu_pager_in_arena(size_t at, size_t len) {
    size_t base = g_arena[0].load(std::memory_order_relaxed), size = g_arena[1].load(std::memory_order_relaxed);
    return size != 0 && at >= base && at + len >= at && at + len <= base + size;
}

void vicious_gpu_pager_install(const vicious_gpu_pager_title* title, int32_t (*in_flight)(size_t, size_t),
                               uint64_t budget) {
    if (!g_installed.exchange(true)) {
        g_title = *title;
        g_in_flight = in_flight;
    }
    g_asked.store(budget, std::memory_order_relaxed);
}

void vicious_gpu_pager_open(size_t base, size_t len) {
    uint32_t pages = uint32_t(len / PAGE);
    g_reserved.store(len, std::memory_order_relaxed);
    g_arena[0].store(base, std::memory_order_relaxed);
    g_arena[1].store(size_t(pages) * PAGE, std::memory_order_relaxed);
    {
        std::lock_guard hold(g_state_lock);
        g_state = std::make_unique<State>(base, pages);
    }
    lower_budget();
    logf(Level::Debug, TARGET,
         "streamed memory: the layer's allocator serves the pager's hand-outs from this arena (both of the pager's "
         "windows) base={:#x} len={:#x}",
         base, size_t(pages) * PAGE);
    vicious_gpu_rt_window_opened(base, len);
}

void vicious_gpu_pager_not_reserved(size_t len) {
    logf(Level::Error, TARGET, "streamed memory: the arena could not be reserved; the pager's windows stay unset len={:#x}",
         len);
}

int32_t vicious_gpu_pager_alloc_map(uint8_t* map) {
    follow_card();  // Hydrogen phase 8.7b.10 (before the title's pool lock)
    const std::optional<uint64_t> room = loan_room();
    Locked t;
    repay(t);
    size_t virtuals = map[0], physicals = map[1];
    size_t count = virtuals + physicals;
    uint32_t slots = 0;
    uint64_t blocks = 0;
    for (size_t i = 0; i < count; i++) {
        uint64_t s = field(map, i, 2);
        if (s + 4095 < 0x10000)
            slots += uint32_t((s + 4095) & 0xF000);
        else
            blocks += round64k(s);
    }
    uint64_t total_ = blocks + uint64_t((slots + 0xFFFF) & 0xFFFF0000u);
    if (t.used() + total_ > t.budget() && !(room && lend(t, total_, *room))) {
        t.starve();
        add(REFUSED_BUDGET, 1);
        return 0;
    }
    std::lock_guard hold(g_state_lock);
    if (!g_state) {
        breach("a resource map's hand-out before the arena was opened; it is refused");
        return 0;
    }
    State& st = *g_state;
    size_t done = 0;
    for (size_t i = 0; i < count; i++) {
        uint64_t s = field(map, i, 2);
        bool gpu = i >= virtuals;
        auto at = s < BIG ? st.slots(t, slots_for(s), gpu, blocks)
                          : st.block(round64k(s), gpu ? Kind::Gpu : Kind::Cpu);
        if (!at) break;
        set_field(map, i, 1, *at);
        done++;
    }
    if (done < count) {
        for (size_t i = done; i-- > 0;) {
            uint64_t s = field(map, i, 2);
            size_t at = size_t(field(map, i, 1));
            if (s < BIG)
                st.unslot(t, at, slots_for(s), "a refused map's hand-out back");
            else
                st.unblock(at, round64k(s), i >= virtuals ? Kind::Gpu : Kind::Cpu, "a refused map's hand-out back");
        }
        add(REFUSED_MAPS, 1);
        return 0;
    }
    for (size_t i = 0; i < count; i++) {
        uint64_t s = field(map, i, 2);
        bool gpu = i >= virtuals;
        if (s >= BIG) {
            t.set_used(t.used() + round64k(s));
            add(gpu ? BLOCKS_GPU : BLOCKS_CPU, 1);
        } else {
            add(gpu ? SLOTS_GPU : SLOTS_CPU, 1);
        }
    }
    t.peak();
    std::memcpy(map + 8, map + 24, 8);
    return 1;
}

void vicious_gpu_pager_free_map(uint8_t* map) {
    Locked t;
    repay(t);
    size_t virtuals = map[0], physicals = map[1];
    uint16_t kept;
    std::memcpy(&kept, map + 2, 2);
    std::lock_guard hold(g_state_lock);
    if (!g_state) {
        breach("a resource map's release before the arena was opened; nothing is given back");
        return;
    }
    State& st = *g_state;
    size_t first_physical = virtuals;
    if (kept != 0 && virtuals != 0) {
        size_t i = virtuals - 1;
        trim(st, t, size_t(field(map, i, 1)), field(map, i, 2), kept);
        virtuals--;
    } else if (kept != 0) {
        breach("a map with a page count and no virtual chunk; the count is not read");
    }
    if (kept != 0 && physicals != 0)
        breach("a map with a page count and {} physical chunks: the title's release walks its chunks from the first to "
               "one before the last, as here",
               physicals);
    for (size_t i = 0; i < virtuals + physicals; i++) {
        size_t at = size_t(field(map, i, 1));
        uint64_t size = field(map, i, 2);
        bool gpu = i >= first_physical;
        if (size < BIG) {
            st.unslot(t, at, slots_for(size), "a map's small chunk");
            add(gpu ? FREED_SLOTS_GPU : FREED_SLOTS_CPU, 1);
            continue;
        }
        uint64_t bytes = round64k(size);
        if (!st.unblock(at, bytes, gpu ? Kind::Gpu : Kind::Cpu, "a map's chunk")) continue;
        t.set_used(t.used() - bytes);
        add(gpu ? FREED_GPU : FREED_CPU, 1);
        if (gpu) vicious_gpu_texevents_unmapped(at, size_t(bytes));
    }
}

// base, len, committed, the title's used and budget; 0 before the arena.
int32_t vicious_gpu_pager_pressure_sample(uint64_t out[3]) {
    if (!g_installed.load(std::memory_order_relaxed) || g_arena[1].load(std::memory_order_relaxed) == 0) return 0;
    out[0] = g_refused_total.load(std::memory_order_relaxed);
    out[1] = read64(g_title.used);
    out[2] = read64(g_title.budget);
    return 1;
}

int32_t vicious_gpu_pager_ram_figures(uint64_t out[5]) {
    size_t len = g_arena[1].load(std::memory_order_relaxed);
    if (len == 0 || !g_installed.load()) return 0;
    out[0] = g_arena[0].load(std::memory_order_relaxed);
    out[1] = len;
    out[2] = g_committed.load(std::memory_order_relaxed);
    out[3] = read64(g_title.used);
    out[4] = read64(g_title.budget);
    return 1;
}

void vicious_gpu_pager_line(double frames) {
    if (g_arena[1].load(std::memory_order_relaxed) == 0 || !g_installed.load()) return;
    if (!enabled(Level::Debug, TARGET)) return;
    double c[COUNTS];
    for (size_t i = 0; i < COUNTS; i++) c[i] = double(g_frame[i].exchange(0, std::memory_order_relaxed)) / frames;
    uint64_t counted = 0;
    size_t resting = 0;
    {
        std::lock_guard hold(g_state_lock);
        if (g_state) {
            counted = g_state->counted;
            resting = g_state->resting.size();
        }
    }
    uint64_t used = read64(g_title.used), budget = read64(g_title.budget);
    auto mb = [](uint64_t b) { return double(b) / 1048576.0; };
    uint64_t placed[3] = {};
    vicious_gpu_texevents_placed_in(g_arena[0].load(std::memory_order_relaxed),
                                    g_arena[1].load(std::memory_order_relaxed), placed);
    logf(Level::Debug, TARGET,
         "streamed memory per frame (the layer's allocator): handed out {:.1f} CPU blocks, {:.1f} GPU blocks, {:.1f} "
         "CPU slot runs, {:.1f} GPU slot runs ({:.1f} new small pages); given back {:.1f} CPU blocks, {:.1f} GPU "
         "blocks, {:.1f} CPU slot runs, {:.1f} GPU slot runs ({:.1f} small pages emptied, {:.2f} trims, {:.2f} blocks "
         "made small pages); refused {:.2f} for the budget, {:.2f} maps undone, {:.2f} for room in the arena; blocks "
         "given back under a read {:.2f} (resting now {}); now in use {:.1f} MB by its count, {:.1f} MB by the title's "
         "(g_mem_stream_pool_used, budget {:.1f} MB), arena committed {:.1f} MB ({:.1f} commits and {:.1f} decommits a "
         "frame, {:.3f} ms in them); {:.1f} asks whether a storage read writes a block, {:.3f} ms in them; textures "
         "placed in it now {} of {:.1f} MB, {:.1f} MB of that on pages that hold nothing else; loaded textures' pages "
         "given up to the system since the start {:.1f} MB; broken invariants since the start {}",
         c[BLOCKS_CPU], c[BLOCKS_GPU], c[SLOTS_CPU], c[SLOTS_GPU], c[SMALL_PAGES], c[FREED_CPU], c[FREED_GPU],
         c[FREED_SLOTS_CPU], c[FREED_SLOTS_GPU], c[SMALL_EMPTIED], c[TRIMS], c[MADE_SMALL], c[REFUSED_BUDGET],
         c[REFUSED_MAPS], c[REFUSED_ROOM], c[RESTED], resting, mb(counted), mb(used), mb(budget),
         mb(g_committed.load(std::memory_order_relaxed)), c[COMMITS], c[DECOMMITS], c[SYSTEM_NS] / 1e6,
         c[IN_FLIGHT_ASKS], c[IN_FLIGHT_NS] / 1e6, placed[0], mb(placed[1]), mb(placed[2]),
         mb(vicious_gpu_mips_given_up_bytes()), g_breaches.load(std::memory_order_relaxed));
}

}  // extern "C"
