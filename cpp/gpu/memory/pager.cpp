// Streamed memory: the layer's allocator in the title's stream pager's
// place. One arena serves both of the pager's windows: blocks of 64 KiB
// pages from a buddy allocator, small chunks as 4 KiB slots of a page
// (sixteen to a page, CPU and GPU pages apart). Pages are committed when
// handed out. Given back they stay committed for the next hand-out (`ready`),
// the oldest past `g_ready_most` decommitted, which stops every processor for
// a moment: after both locks are let go, so nobody waits behind it. Pages a
// storage read still writes rest until it is done. The title's pool counters
// (used, budget, starved, peak) are kept under its own lock.
//
// Hydrogen phase 8.7b.10: the pool's budget follows the card
// The title's budget as the run began
// (or as --stream-budget set it) is the most; 8 s with the card's use past
// its target lowers it by a sixteenth, 45 s with 2 GB spare under the target
// raises it by one, never below half of it nor below 2,500 MB (scripted
// scenes crash under that). The category budgets follow in proportion. While
// the card has room nothing changes.
//
// The loan: a lowered budget holds the
// title to less than its console gives it. While the title holds the game
// until the streaming around a point is in (bit 1 of its pause reasons),
// a pool full of what it may not give back lets nothing it waits for come
// in, and the title takes that for a deadlock and breaks. In that pause a
// map the lowered budget refuses raises the budget instead: by what the map
// needs and 64 MB more, up to the pool's use and the card's room under its
// target, at most the title's own budget. A pause still refused after
// LOAN_PATIENCE_MS is lent past the card's room too: a slow moment on a full
// card, not the end of the game. Once the pause is over what of the loan is
// not in use goes at once. The rest is paid back by half of what the title
// gives back and by PAY_A_SECOND: were all of it taken, nothing new would come
// in until the whole loan is back, and the world would stand as the load left
// it. The budget is never under the use, nor under the lowered one. The pause
// menu and its map are lent to as well, MENU_LOAN past the lowered budget and
// never past the card's room: the world stays in the pool behind them, and a
// full one would refuse the map its pictures. (Tribe also sits for other reasons, menu gone: food is awaited, pot full, nobody
// gives back, and he sits out his whole 30 seconds. After LOAN_PATIENCE_MS pot grows by MENU_LOAN, after STANDS_LONG_MS to its
// first size.) So are the loads a title thread
// stands waiting for (load_waited_for), past the card's room too.
//
// A thread that is refused a map is answered at once, however often it asks:
// the one that asks in a loop also ends the loads whose bytes are in, and the
// game stands for as long as that one does.
//
// A save's memory: the title asks its streaming for the memory it builds a
// save or a load in, as for a piece of the world, and gives the save up when
// it has none in time. A full pool refuses that too, so a save's map is lent
// past the budget (`vicious_gpu_pager_save_asked`).

#include <intrin.h>

#include <array>
#include <bit>
#include <chrono>
#include <map>
#include <set>

#include "bridge/gpumips.h"
#include "core/commit.h"
#include "core/pc.h"
#include "gpu/memory/shared.h"
#include "bridge/gpumirror.h"
#include "bridge/gputexevents.h"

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
    IN_FLIGHT_ASKS = 25, IN_FLIGHT_NS = 26, RESTED_SLOTS = 27, COUNTS = 28
};

#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> g_frame[COUNTS];
#endif
std::atomic<uint64_t> g_breaches{0}, g_committed{0}, g_asked{0};
// The bytes of the blocks handed out, the processor's and the card's.
std::atomic<uint64_t> g_held[2];
std::atomic<size_t> g_arena[2];
std::atomic<size_t> g_reserved{0};
std::atomic<bool> g_installed{false};
vicious_gpu_pager_title g_title{};
int32_t (*g_in_flight)(size_t, size_t) = nullptr;

// Hand-outs refused for any counted reason since the start, never reset
// (the streaming pressure takes differences).
std::atomic<uint64_t> g_refused_total{0};

// (The counts of a frame are for the diagnostics' line.)
void add(size_t i, [[maybe_unused]] uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    g_frame[i].fetch_add(n, std::memory_order_relaxed);
#endif
    if (i == REFUSED_BUDGET || i == REFUSED_ROOM || i == REFUSED_MAPS)
        g_refused_total.fetch_add(1, std::memory_order_relaxed);
}

// Adds the time it lives to the count `i`, in ns.
struct Timing {
#ifdef VICIOUS_DIAGNOSTICS
    explicit Timing(size_t i) : count(i) {}
    ~Timing() {
        add(count, uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() -
                                                                                 from)
                                .count()));
    }
    size_t count;
    std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
#else
    explicit Timing(size_t) {}
    ~Timing() {}
#endif
};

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

// A category's budget `whole` where the pool's goes from `own` to `asked`: in
// proportion, but one of CATEGORY_WHOLE or less keeps the title's own. The
// small ones save nothing, and the title's scripts break on what is refused
// there.
constexpr uint64_t CATEGORY_WHOLE = 64ull << 20;
uint64_t category_at(uint64_t whole, uint64_t asked, uint64_t own) {
    if (whole <= CATEGORY_WHOLE || asked >= own) return whole;
    uint64_t hi = 0, rem = 0;
    const uint64_t lo = _umul128(whole, asked, &hi);
    return (hi < own ? _udiv128(hi, lo, own, &rem) : whole) & ~uint64_t(0xFFFF);
}

// ---- the loan ----

constexpr uint64_t LOAN_STEP = 64ull << 20;
constexpr uint64_t LOAN_PATIENCE_MS = 1'000;
// Since when a loan is refused in the title's pause (GetTickCount64; 0: none is).
std::atomic<uint64_t> g_loan_refused{0};
// The title's own pool budget and the lowered one, in bytes (0 while the
// title's own stands: nothing is lent); whether the budget stands past the
// lowered one by a loan; loans made, repaid.
std::atomic<uint64_t> g_own{0}, g_lowered{0};
std::atomic<bool> g_lent{false};
std::atomic<uint64_t> g_loans{0}, g_repaid{0};
// Under the title's pool lock: the last payment (GetTickCount64; 0: none since
// the loan), and what is owed but is not a whole page yet.
constexpr uint64_t PAY_A_SECOND = 1ull << 20;
uint64_t g_paid_at = 0, g_owed = 0;
constexpr uint64_t MENU_LOAN = 384ull << 20;
constexpr uint64_t STANDS_LONG_MS = 5'000;
// (How much more than now the pot may hold while tribe sits `waited` for food.)
constexpr uint64_t stands_room(uint64_t lowered, uint64_t own, uint64_t used, uint64_t room, uint64_t waited) {
    if (waited < LOAN_PATIENCE_MS) return room;
    const uint64_t most = waited >= STANDS_LONG_MS ? own : std::min(own, lowered + MENU_LOAN);
    return std::max(room, most > used ? most - used : 0);
}
// (The long sit of 12-29: pot of 2,734 with 2,904 in it, his own 3,977.)
static_assert(stands_room(2734ull << 20, 3977ull << 20, 2904ull << 20, 0, 999) == 0);
static_assert(stands_room(2734ull << 20, 3977ull << 20, 2904ull << 20, 0, 1000) == 214ull << 20);
static_assert(stands_room(2734ull << 20, 3977ull << 20, 2904ull << 20, 300ull << 20, 1000) == 300ull << 20);
static_assert(stands_room(2734ull << 20, 3977ull << 20, 3118ull << 20, 0, 4999) == 0);
static_assert(stands_room(2734ull << 20, 3977ull << 20, 3118ull << 20, 0, 5000) == 859ull << 20);
// A menu counts after this long without one: a world's load sets the same mark.
constexpr uint64_t MENU_PLAYED_MS = 3'000;
std::atomic<bool> g_menu{false};
// The milliseconds of play so far: the clock stands still while the player is
// in the menu.
struct Played {
    std::mutex lock;
    uint64_t ms = 0;
    uint64_t looked = 0;
    // Since when no menu shows, and whether that ever lasted.
    uint64_t since = 0;
    bool before = false;
};
Played g_played;

// Whether the title holds the game until the streaming around a point is in.
bool streaming_pause() {
    if (g_title.pause == 0) return false;
    return (*reinterpret_cast<volatile uint8_t*>(g_title.pause) & 2) != 0;
}

// (Menu or map is up.)
bool menu_open() { return g_title.menu != 0 && *reinterpret_cast<volatile uint8_t*>(g_title.menu) != 0; }

// (Tribe sits, whatever for, and no menu is up.)
bool title_stands() { return g_title.pause != 0 && *reinterpret_cast<volatile uint8_t*>(g_title.pause) != 0 && !menu_open(); }

// Looks whether the player stands in the pause menu or the map: the clock of
// play now.
uint64_t menu_look() {
    Played& p = g_played;
    std::lock_guard hold(p.lock);
    const uint64_t now = GetTickCount64();
    const bool there = menu_open();
    if (there) {
        p.since = 0;
    } else {
        if (p.since == 0) p.since = now;
        p.before = p.before || now - p.since >= MENU_PLAYED_MS;
    }
    const bool menu = there && p.before;
    if (!menu && p.looked != 0) p.ms += now - p.looked;
    p.looked = now;
    g_menu.store(menu, std::memory_order_relaxed);
    return p.ms;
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
        const uint64_t c0 = read64(at), c1 = category_at(c0, asked, own);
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

// Tells the title that its pool had no room.
void starve() { *reinterpret_cast<volatile uint8_t*>(g_title.starved) = 1; }

// The title's pool lock while it lives.
struct Locked {
    Locked() { reinterpret_cast<void(__stdcall*)(size_t)>(g_title.lock_fn)(g_title.lock); }
    ~Locked() { reinterpret_cast<void(__stdcall*)(size_t)>(g_title.unlock_fn)(g_title.lock); }
    Locked(const Locked&) = delete;
    uint64_t used() const { return read64(g_title.used); }
    void set_used(uint64_t v) const { write64(g_title.used, v); }
    uint64_t budget() const { return read64(g_title.budget); }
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
// With the pool this full, in hundredths of its budget, a step more is worth
// taking as soon as the card has room for it and some to spare: past
// FOLLOW_ROOM of room for FOLLOW_FULL_FOR (a step is some 250 MB of the pool
// and little over half of that on the card), FOLLOW_SETTLE after the step
// before, whose textures are then in, and never within FOLLOW_CALM of a step
// down.
constexpr uint64_t FOLLOW_FULL = 90;
constexpr uint64_t FOLLOW_ROOM = 192ull << 20;
constexpr auto FOLLOW_FULL_FOR = std::chrono::milliseconds(1000);
constexpr auto FOLLOW_SETTLE = std::chrono::seconds(5);
constexpr auto FOLLOW_CALM = std::chrono::seconds(60);
constexpr uint64_t FOLLOW_EVERY_MS = 250;

struct Follow {
    std::mutex lock;
    bool taken = false;  // the title's budgets read
    uint64_t base = 0;   // the title's pool budget as the run began
    uint64_t categories[CATEGORIES] = {};
    uint32_t sixteenths = 16;
    uint32_t least = 16;  // the lowest step allowed
    uint32_t most = 16;   // the highest step allowed
    bool started = false;  // the start step chosen
    std::optional<std::chrono::steady_clock::time_point> near_since, spare_since, full_since, lowered, raised;
    uint64_t changes = 0;
};
Follow g_follow;
// When the card is looked at next (GetTickCount64).
std::atomic<uint64_t> g_look_next{0};
std::atomic<bool> g_growing{false};
std::atomic<bool> g_past_start{false};

// A full pool on a card with a small budget may go this many steps past the
// step it starts at most at: that one was set when the card's whole use was
// what decided, and what is needed leaves more. Each step still waits for the
// card's room (FOLLOW_ROOM) and for FULL_OVER_RAM of the PC's memory free, as
// the pool's bytes lie there too, and is taken back as any other when the
// card runs past its target.
//
// The sharpest texture levels are counted in the pool and lie on the card
// alone (the mips' handles). Where the PC has less than FULL_OVER_RAM free the
// steps are theirs only: they are still taken, OVER_SETTLE apart, and the
// pieces in the PC's memory are held to what the step without them leaves
// beside LEVELS_LEAST of levels (`g_pieces_most`, 0: no such bound).
constexpr uint32_t FULL_OVER = 4;
constexpr uint64_t FULL_OVER_RAM = 3072ull << 20;
constexpr uint64_t LEVELS_LEAST = 512ull << 20;
constexpr auto OVER_SETTLE = std::chrono::seconds(2);
// A step past the start's most is some 250 MB, all of which may come to lie on the card: taken with twice that free.
constexpr uint64_t OVER_ROOM = 512ull << 20;
std::atomic<uint64_t> g_pieces_most{0};
uint64_t free_ram() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    return core::memory_status(&m) ? m.ullAvailPhys : 0;
}

// The pool's budget starts at the step
// that fits the card's budget, instead of the title's own: the budget less
// 2,200 MB for the title's fixed targets and buffers, 450 MB for ray
// tracing, 135 MB per million output pixels (1920x1080 taken) and 512 MB to
// spare, 72 % of what is left. It follows the card from there as before (a
// sixteenth less past the target, one more with 2 GB spare), never below the
// floor. Without it the pool starts at the title's 3,977 MB on an 8 GB card
// and steps down a sixteenth each 8 s past the target while the world loads.

uint64_t stream_fit_bytes(uint64_t budget) {
    constexpr uint64_t MB = 1ull << 20;
    const uint64_t fixed = 2200 * MB + 450 * MB + (uint64_t(1920) * 1080 * 135 * MB) / 1000000 + 512 * MB;
    return budget > fixed ? (budget - fixed) / 100 * 72 : 0;
}

// On a card whose budget is under 9,000 MB the pool's budget starts at the
// highest step at or under this and is never raised past it. Its own floor
// stays.
constexpr uint64_t SMALL_CARD_POOL = 3000ull << 20;

// The most kept committed of what was given back: none while Windows has
// little memory left to give.
constexpr uint64_t READY_MOST = 128ull << 20, READY_FEW = 32ull << 20;
std::atomic<uint64_t> g_ready_most{READY_MOST};
void ready_look() {
    MEMORYSTATUSEX m{.dwLength = sizeof m};
    if (!core::memory_status(&m)) return;
    g_ready_most.store(m.ullAvailPageFile < 4ull << 30   ? 0
                       : m.ullAvailPageFile < 8ull << 30 ? READY_FEW
                                                         : READY_MOST,
                       std::memory_order_relaxed);
}

// The highest step of `base` at or under `bytes` (16 at most).
uint32_t step_under(uint64_t base, uint64_t bytes) {
    if (base < 16 || bytes >= base) return 16;
    return uint32_t(std::min<uint64_t>(16, bytes / (base / 16)));
}

// The title's pool and category budgets at `sixteenths` of the run's first,
// under the title's pool lock.
void follow_apply(Follow& f, uint32_t sixteenths) {
    const uint64_t budget = sixteenths >= 16 ? f.base : (f.base / 16 * sixteenths) & ~uint64_t(0xFFFF);
    Locked t;
    for (size_t i = 0; i < CATEGORIES; i++)
        write64(g_title.categories + i * 8, category_at(f.categories[i], sixteenths, 16));
    g_own.store(f.base, std::memory_order_relaxed);
    g_lowered.store(sixteenths >= 16 ? 0 : budget, std::memory_order_relaxed);
    // (A loan stands until the pause is over.)
    if (g_lent.load(std::memory_order_relaxed) && budget < t.budget()) return;
    write64(g_title.budget, budget);
}

// Looks at the card at most every 250 ms (outside the title's pool lock).
// Asked at every hand-out, a thousand and more a frame while the pool is full.
void follow_card() {
    const uint64_t ms = GetTickCount64();
    if (ms < g_look_next.load(std::memory_order_relaxed)) return;
    if (!g_installed.load(std::memory_order_relaxed) || g_arena[1].load(std::memory_order_relaxed) == 0) return;
    Follow& f = g_follow;
    std::unique_lock hold(f.lock, std::try_to_lock);
    if (!hold.owns_lock()) return;
    if (ms < g_look_next.load(std::memory_order_relaxed)) return;
    g_look_next.store(ms + FOLLOW_EVERY_MS, std::memory_order_relaxed);
    ready_look();
    (void)menu_look();
    const auto now = std::chrono::steady_clock::now();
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
    if (!f.started) {
        f.started = true;
        uint32_t start = 16;
        const char* why = "";
        if (card->budget < (9000ull << 20)) {
            f.most = std::max(f.least, step_under(f.base, SMALL_CARD_POOL));
            start = f.most;
            why = "a small card's cap";
        }
        const uint32_t fit = std::max(f.least, step_under(f.base, stream_fit_bytes(card->budget)));
        if (fit < start) {
            start = fit;
            why = "what fits the card";
        }
        if (start < f.sixteenths) {
            follow_apply(f, start);
            f.changes += 1;
            logf(Level::Info, TARGET,
                 "streamed memory: the pool's budget starts at {} MB ({}/16, {}; the card's budget {} MB), at most "
                 "{}/16",
                 (f.base / 16 * start) >> 20, start, why, card->budget >> 20, f.most);
            f.sixteenths = start;
            return;
        }
    }
    const uint64_t target = card->target();
    const uint64_t needed = card->needed();
    // (Take less: only by what stays. Give more: only by what is free now. Between the two: sit.)
    const bool past = card->pressing() > target, room = needed <= target;
    const bool spare = room && target - needed >= FOLLOW_SPARE;
    // (Nobody gives back while tribe sits. Smaller pot then only turns food away: count again when he walks.)
    const bool sits = menu_open() || title_stands();
    if (!past || sits) f.near_since.reset();
    if (!spare) f.spare_since.reset();
    // The pool full and the card with room for a step (read without the
    // title's lock: a figure a moment old does).
    const uint64_t budget = read64(g_title.budget);
    const bool over = f.sixteenths >= f.most && f.sixteenths < std::min(16u, f.most + FULL_OVER);
    const bool full = room && (over || f.sixteenths < f.most) && budget != 0 &&
                      target - needed >= (over ? OVER_ROOM : std::max(FOLLOW_ROOM, f.base / 20)) &&
                      read64(g_title.used) >= budget / 100 * FOLLOW_FULL && (!f.lowered || now - *f.lowered >= FOLLOW_CALM) &&
                      (!f.raised || now - *f.raised >= (over ? OVER_SETTLE : FOLLOW_SETTLE));
    if (!full) f.full_since.reset();
    g_growing.store(full, std::memory_order_relaxed);
    const uint64_t pieces = g_held[0].load(std::memory_order_relaxed) + g_held[1].load(std::memory_order_relaxed);
    const uint64_t at_most = f.base / 16 * f.most;
    g_pieces_most.store((over || f.sixteenths > f.most) && at_most > LEVELS_LEAST && free_ram() < FULL_OVER_RAM
                            ? std::max(at_most - LEVELS_LEAST, pieces)
                            : 0,
                        std::memory_order_relaxed);
    uint32_t to = f.sixteenths;
    if (past) {
        if (!sits && !f.near_since) f.near_since = now;
        if (!sits && now - *f.near_since >= FOLLOW_NEAR_FOR && f.sixteenths > f.least) {
            to = f.sixteenths - 1;
            f.near_since = now;
            f.lowered = now;
        }
    } else if (full) {
        if (!f.full_since) f.full_since = now;
        if (now - *f.full_since >= FOLLOW_FULL_FOR) {
            to = f.sixteenths + 1;
            f.full_since.reset();
            f.raised = now;
            g_growing.store(false, std::memory_order_relaxed);
        }
    } else if (spare && f.sixteenths < f.most) {
        if (!f.spare_since) f.spare_since = now;
        if (now - *f.spare_since >= FOLLOW_SPARE_FOR) {
            to = f.sixteenths + 1;
            f.spare_since = now;
        }
    }
    if (to == f.sixteenths) return;
    follow_apply(f, to);
    g_past_start.store(to > f.most, std::memory_order_relaxed);
    f.changes += 1;
    logf(Level::Info, TARGET,
         "streamed memory: the pool's budget {} from {} MB to {} MB ({}/16; the card {} MB used, {} MB needed, {} MB leaving, its target {} MB; "
         "change {} of the run)",
         to < f.sixteenths ? "lowered" : "raised", (f.base / 16 * f.sixteenths) >> 20,
         (to >= 16 ? f.base : f.base / 16 * to) >> 20, to, card->used >> 20, needed >> 20, card->leaving >> 20, target >> 20,
         f.changes);
    f.sixteenths = to;
}

enum class Kind : uint8_t { Cpu, Gpu };
const char* kind_name(Kind k) { return k == Kind::Cpu ? "Cpu" : "Gpu"; }

struct Block {
    uint8_t order;
    Kind kind;
    uint32_t committed;
};

// A block given back whose first `committed` pages are still committed.
struct Ready {
    uint32_t page;
    uint8_t order;
    uint32_t committed;
};

struct Small {
    bool gpu;
    uint16_t used;
    // Slots given back while a storage read still writes them, the page still
    // with other owners: not handed out until the read is done, as a whole
    // block or emptied page rests (its bytes would land in the next owner's
    // memory). A hand-out that finds no room asks again about the resting
    // slots of its class once per map. Slots of a refused map, never the
    // title's, do not rest.
    uint16_t resting = 0;
    uint16_t occupied() const { return uint16_t(used | resting); }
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

// Whether blocks wait to be decommitted.
std::atomic<bool> g_leaving{false};

struct State {
    size_t base;
    uint32_t pages;
    Buddy buddy;
    std::map<uint32_t, Block> blocks;
    std::map<uint32_t, Small> smalls;
    std::set<uint32_t> runs[2][17];
    std::vector<std::tuple<uint32_t, size_t, uint32_t>> resting;
    // The blocks kept for the next hand-outs, newest last, and their bytes;
    // those past the most, to be decommitted (`Leave`).
    std::vector<Ready> ready, leaving;
    uint64_t ready_bytes = 0;
    // Small pages with resting slots.
    std::vector<uint32_t> resting_small;
    uint64_t counted = 0;

    State(size_t b, uint32_t p) : base(b), pages(p), buddy(p) {}

    size_t address(uint32_t page) const { return base + size_t(page) * PAGE; }
    std::optional<uint32_t> page_of(size_t address) const {
        if (address < base) return std::nullopt;
        uint32_t page = uint32_t((address - base) / PAGE);
        return page < pages ? std::optional(page) : std::nullopt;
    }
    bool written(uint32_t page, size_t order) const { return written_range(address(page), PAGE << order); }
    bool written_range(size_t at, size_t len) const {
        if (!g_in_flight) return false;
        add(IN_FLIGHT_ASKS, 1);
        const Timing timing(IN_FLIGHT_NS);
        return g_in_flight(at, len) != 0;
    }
    // Of the slots `mask` of `page`, those a storage read writes: one ask
    // over their span, then one a slot only when it says yes and they are
    // several.
    uint16_t written_slots(uint32_t page, uint16_t mask) const {
        if (mask == 0) return 0;
        const size_t at = address(page);
        const uint32_t first = uint32_t(std::countr_zero(mask));
        const uint32_t end = 16 - uint32_t(std::countl_zero(mask));
        if (!written_range(at + first * SLOT, size_t(end - first) * SLOT)) return 0;
        if (end == first + 1) return mask;
        uint16_t written_ = 0;
        for (uint32_t i = first; i < end; i++) {
            const uint16_t bit = uint16_t(1u << i);
            if ((mask & bit) && written_range(at + i * SLOT, SLOT)) written_ |= bit;
        }
        return written_;
    }
    // Resting slots of `gpu`'s pages no read writes any more go free.
    void settle_slots(bool gpu) {
        std::vector<uint32_t> small_pages = std::move(resting_small);
        resting_small.clear();
        for (uint32_t page : small_pages) {
            auto it = smalls.find(page);
            if (it == smalls.end()) continue;
            Small s = it->second;
            if (s.gpu == gpu) {
                const uint16_t still = written_slots(page, s.resting);
                if (still != s.resting) {
                    s.resting = still;
                    set_small(page, s);
                }
            }
            if (s.resting != 0) resting_small.push_back(page);
        }
    }
    void give(uint32_t page, size_t order, uint32_t committed) {
        if (written(page, order)) {
            resting.emplace_back(page, order, committed);
            add(RESTED, 1);
        } else {
            keep({page, uint8_t(order), committed});
        }
    }
    void keep(Ready r) {
        ready.push_back(r);
        ready_bytes += uint64_t(r.committed) * PAGE;
        const uint64_t most = g_ready_most.load(std::memory_order_relaxed);
        size_t gone = 0;
        for (; gone < ready.size() && ready_bytes > most; gone++)
            ready_bytes -= uint64_t(ready[gone].committed) * PAGE;
        leaving.insert(leaving.end(), ready.begin(), ready.begin() + ptrdiff_t(gone));
        ready.erase(ready.begin(), ready.begin() + ptrdiff_t(gone));
        g_leaving.store(!leaving.empty(), std::memory_order_relaxed);
    }
    // A free block of `order` with its first `n` pages committed: of those
    // kept, the smallest that is large enough among the newest (what it has
    // over goes back to them), else a new one; none: no room, or no memory.
    std::optional<Ready> take(size_t order, uint32_t n) {
        constexpr size_t LOOKED_AT = 32;
        size_t best = SIZE_MAX;
        for (size_t i = ready.size(), k = 0; i-- > 0 && k < LOOKED_AT; k++) {
            if (ready[i].order < order || (best != SIZE_MAX && ready[i].order >= ready[best].order)) continue;
            best = i;
            if (ready[i].order == order) break;
        }
        Ready got{};
        if (best != SIZE_MAX) {
            got = ready[best];
            ready.erase(ready.begin() + ptrdiff_t(best));
            ready_bytes -= uint64_t(got.committed) * PAGE;
            while (got.order > order) {
                got.order--;
                const uint32_t half = 1u << got.order;
                const Ready rest{got.page + half, got.order, got.committed > half ? got.committed - half : 0};
                got.committed = std::min(got.committed, half);
                if (rest.committed == 0) {
                    buddy.give(rest.page, rest.order);
                } else {
                    ready.push_back(rest);
                    ready_bytes += uint64_t(rest.committed) * PAGE;
                }
            }
        } else {
            auto page = buddy.take(order);
            // (No room in one piece: the kept ones go, which may join.)
            if (!page && !ready.empty()) {
                for (const Ready& r : std::exchange(ready, {})) {
                    decommit(r.page, r.committed);
                    buddy.give(r.page, r.order);
                }
                ready_bytes = 0;
                page = buddy.take(order);
            }
            if (!page) return std::nullopt;
            got = {*page, uint8_t(order), 0};
        }
        if (got.committed < n) {
            if (!commit(got.page + got.committed, n - got.committed)) {
                if (got.committed == 0) buddy.give(got.page, got.order);
                else keep(got);
                return std::nullopt;
            }
            got.committed = n;
        }
        return got;
    }
    void settle() {
        if (resting.empty()) return;
        auto was = std::move(resting);
        resting.clear();
        for (auto [page, order, committed] : was) {
            if (written(page, order)) {
                resting.emplace_back(page, order, committed);
            } else {
                keep({page, uint8_t(order), committed});
            }
        }
    }
    // A piece Windows had no memory for since the title was last told
    // (`vicious_gpu_pager_alloc_map`).
    mutable bool no_memory = false;
    // How long a piece waits for memory, and for how long after a refusal the
    // next ones do not (the title asks again for each at once).
    static constexpr uint32_t PATIENCE_MS = 140, AFTER_REFUSAL_MS = 2'000;
    mutable ULONGLONG refused_at = 0;

    bool commit(uint32_t page, uint32_t n) const {
        const size_t at = address(page), len = size_t(n) * PAGE;
        void* done;
        {
            const Timing timing(SYSTEM_NS);
            const bool lately = refused_at != 0 && GetTickCount64() - refused_at < AFTER_REFUSAL_MS;
            done = core::commit(reinterpret_cast<void*>(at), len, PAGE_READWRITE, lately ? 0 : PATIENCE_MS);
        }
        if (!done) {
            const DWORD error = GetLastError();
            if (core::lacks_memory(error)) {
                no_memory = true;
                refused_at = GetTickCount64();
            }
            static std::atomic<uint32_t> said{0};
            if (said.fetch_add(1, std::memory_order_relaxed) >= 16) return false;
            logf(Level::Error, TARGET,
                 "streamed memory: the host refused to commit pages of the arena; the hand-out is refused at={:#x} "
                 "len={:#x} error={} (the first 16 said)",
                 at, len, error);
            return false;
        }
        add(COMMITS, 1);
        g_committed.fetch_add(len, std::memory_order_relaxed);
        return true;
    }
    void decommit(uint32_t page, uint32_t n) const {
        const size_t at = address(page), len = size_t(n) * PAGE;
        bool done;
        {
            const Timing timing(SYSTEM_NS);
            done = VirtualFree(reinterpret_cast<void*>(at), len, MEM_DECOMMIT) != 0;
        }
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
        settle();
        const auto got = take(order_for(bytes), uint32_t(round64k(bytes) / PAGE));
        if (!got) {
            add(REFUSED_ROOM, 1);
            return std::nullopt;
        }
        blocks[got->page] = Block{got->order, kind, got->committed};
        counted += round64k(bytes);
        g_held[size_t(kind)].fetch_add(round64k(bytes), std::memory_order_relaxed);
        return address(got->page);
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
        g_held[size_t(kind)].fetch_sub(round64k(bytes), std::memory_order_relaxed);
        vicious_gpu_pieces_released(address_, PAGE << b.order);
        vicious_gpu_rt_released(address_, PAGE << b.order);
        return b;
    }
    void index(uint32_t page, Small s, bool on) {
        const uint16_t occupied = s.occupied();
        size_t run = occupied == UINT16_MAX ? 0 : longest_free(occupied).second;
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
    // `pending`: the bytes of the map's blocks, counted once it is handed out.
    // `checked`: the classes whose resting slots this map asked about
    // already.
    std::optional<size_t> slots(const Locked& t, uint32_t n, bool gpu, uint64_t pending, bool checked[2]) {
        if (n <= 15) {
            auto page_with_run = [&]() -> std::optional<uint32_t> {
                std::optional<uint32_t> found;
                for (size_t run = n; run <= 16; run++) {
                    auto& set = runs[gpu ? 1 : 0][run];
                    if (!set.empty() && (!found || *set.begin() < *found)) found = *set.begin();
                }
                return found;
            };
            std::optional<uint32_t> found = page_with_run();
            if (!found && !resting_small.empty() && !checked[gpu ? 1 : 0]) {
                checked[gpu ? 1 : 0] = true;
                settle_slots(gpu);
                found = page_with_run();
            }
            if (found) {
                Small s = smalls.at(*found);
                uint32_t slot = *first_fit(s.occupied(), n);
                s.used |= uint16_t(((1u << n) - 1) << slot);
                set_small(*found, s);
                return address(*found) + slot * SLOT;
            }
        }
        // A new small page of a map is charged with the map's blocks, which are
        // counted only once the whole map is handed out (the map's estimate packs
        // slots of the CPU and the GPU into one page; the pages cannot share).
        if (t.used() + pending + PAGE > t.budget()) {
            add(REFUSED_BUDGET, 1);
            return std::nullopt;
        }
        settle();
        const auto got = take(0, 1);
        if (!got) {
            add(REFUSED_ROOM, 1);
            return std::nullopt;
        }
        t.set_used(t.used() + PAGE);
        counted += PAGE;
        set_small(got->page, Small{gpu, uint16_t((1u << n) - 1)});
        add(SMALL_PAGES, 1);
        return address(got->page);
    }
    // `published`: the slots were the title's (not a refused map's
    // hand-out), so a storage read may still write them.
    void unslot(const Locked& t, size_t address_, uint32_t n, const char* what, bool published) {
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
                g_held[size_t(b->second.kind)].fetch_sub(PAGE, std::memory_order_relaxed);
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
            const uint16_t written_ = published ? written_slots(*page, mask) : 0;
            if (written_ != 0) {
                if (s.resting == 0) resting_small.push_back(*page);
                s.resting |= written_;
                add(RESTED_SLOTS, uint64_t(std::popcount(written_)));
            }
            set_small(*page, s);
            return;
        }
        // The whole page goes through give's check of the block.
        if (s.resting != 0) std::erase(resting_small, *page);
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

// At the end of a hand-out or a give-back, its locks let go: decommits the
// blocks past the most kept, which are free to hand out only then. (Made before
// the locks, so that it ends after them.)
struct Leave {
    Leave() = default;
    Leave(const Leave&) = delete;
    ~Leave() {
        if (!g_leaving.load(std::memory_order_relaxed)) return;
        std::vector<Ready> gone;
        {
            std::lock_guard hold(g_state_lock);
            gone.swap(g_state->leaving);
            g_leaving.store(false, std::memory_order_relaxed);
        }
        for (const Ready& r : gone) g_state->decommit(r.page, r.committed);
        std::lock_guard hold(g_state_lock);
        for (const Ready& r : gone) g_state->buddy.give(r.page, r.order);
    }
};

// A title thread that must have a load's record while every one is taken looks
// for a free one each millisecond, with no end (app/loadwait.cpp tells of each
// look). A full pool refuses the loads that hold the records, and what would
// give memory back can be that thread's own work.
constexpr uint64_t LOAD_WAIT_MS = 10, LOAD_WAIT_SAID_MS = 100;
// Looks further apart than this are two waits.
constexpr uint64_t LOAD_WAIT_APART_MS = 50;
std::atomic<uint64_t> g_load_since{0}, g_load_looked{0}, g_load_waits{0};
std::atomic<bool> g_load_said{false};

// Whether a thread stands there now, for LOAD_WAIT_MS at least.
bool load_waited_for() {
    const uint64_t looked = g_load_looked.load(std::memory_order_relaxed);
    return looked != 0 && looked >= g_load_since.load(std::memory_order_relaxed) + LOAD_WAIT_MS &&
           GetTickCount64() < looked + LOAD_WAIT_APART_MS;
}

// The loan: the card's room under its target, if a loan may be
// asked (a lowered budget, the title's streaming pause or its menu, figures of
// the card), read before the title's pool lock.
std::optional<uint64_t> loan_room() {
    const uint64_t lowered = g_lowered.load(std::memory_order_relaxed);
    if (lowered == 0) return std::nullopt;
    if (load_waited_for()) return g_own.load(std::memory_order_relaxed);
    const bool pause = streaming_pause(), stands = !pause && title_stands();
    if (!pause && !stands && !g_menu.load(std::memory_order_relaxed)) return std::nullopt;
    const std::optional<Figures> card = figures();
    if (!card) return std::nullopt;
    const uint64_t since = g_loan_refused.load(std::memory_order_relaxed);
    if (pause && since != 0 && GetTickCount64() - since >= LOAN_PATIENCE_MS) return g_own.load(std::memory_order_relaxed);
    const uint64_t target = card->target(), needed = card->needed(), room = target > needed ? target - needed : 0;
    if (pause) return room;
    if (stands)
        return stands_room(lowered, g_own.load(std::memory_order_relaxed), read64(g_title.used), room, since != 0 ? GetTickCount64() - since : 0);
    const uint64_t most = lowered + MENU_LOAN, used = read64(g_title.used);
    // (Nothing to lend: as with no menu.)
    if (room == 0 || used >= most) return std::nullopt;
    return std::min(room, most - used);
}

// (Who waits for food while tribe sits, told apart by how much each eats. Under the title's pool lock.)
struct Hungry {
    std::array<uint64_t, 512> who{};
    uint32_t count = 0;
    uint64_t bytes = 0, most = 0;
    void add(uint64_t virtuals, uint64_t physicals, uint64_t total) {
        const uint64_t key = (total | virtuals << 48 | physicals << 56) + 1;
        size_t at = size_t(key * 0x9E37'79B9'7F4A'7C15ull >> 55);
        for (int tries = 0; tries < 8; ++tries, at = (at + 1) % who.size()) {
            if (who[at] == key) return;
            if (who[at] != 0) continue;
            who[at] = key;
            count += 1;
            bytes += total;
            most = std::max(most, total);
            return;
        }
    }
};
Hungry g_hungry;

// The budget the title is to have while nothing is lent.
uint64_t unlent() {
    const uint64_t lowered = g_lowered.load(std::memory_order_relaxed);
    return lowered != 0 ? lowered : g_own.load(std::memory_order_relaxed);
}

// The loan: once the pause is over, the budget back down to the one before it
// (the head of this file); `freed`: what the title has just given back. Under
// the title's pool lock.
void repay(const Locked& t, uint64_t freed = 0) {
    if (title_stands() || streaming_pause() || load_waited_for()) return;
    if (g_menu.load(std::memory_order_relaxed) && g_lent.load(std::memory_order_relaxed)) return;
    g_loan_refused.store(0, std::memory_order_relaxed);
    if (g_hungry.count != 0) g_hungry = Hungry{};
    if (!g_lent.load(std::memory_order_relaxed)) return;
    const uint64_t own = unlent(), budget = t.budget(), used = t.used(), now = GetTickCount64();
    const uint64_t least = std::max(own, round64k(used));
    const uint64_t from = g_paid_at == 0 ? std::min(budget, std::max(own, round64k(used + freed))) : budget;
    // (A second's payment at most at once: a pool that stood still for long
    // would else owe more than the title gives back, and take all of it.)
    g_owed += freed / 2 + (g_paid_at == 0 ? 0 : PAY_A_SECOND * std::min<uint64_t>(now - g_paid_at, 1000) / 1000);
    g_paid_at = now;
    uint64_t to = least;
    if (least > own && from > least && from - least > g_owed) to = from - (g_owed & ~uint64_t(0xFFFF));
    g_owed = to == least ? 0 : g_owed & 0xFFFF;
    if (to != budget) write64(g_title.budget, to);
    if (to <= own) {
        g_lent.store(false, std::memory_order_relaxed);
        const uint64_t n = g_repaid.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n <= 8 || n % 64 == 0)
            logf(Level::Info, TARGET,
                 "streamed memory: what was lent is paid back; the pool's budget is at {} MB again (loan {} of the run)",
                 to >> 20, n);
    }
}

// The loan: raises the budget so that `need` more bytes fit, up to
// the pool's use and `room` (the card's), at most the title's own budget.
// Whether they fit then. Under the title's pool lock.
bool lend(const Locked& t, uint64_t need, uint64_t room) {
    const uint64_t used = t.used(), own = g_own.load(std::memory_order_relaxed);
    if (own == 0) return false;
    const uint64_t ceiling = std::max(std::min(own, used + room) & ~uint64_t(0xFFFF), used);
    if (used + need > ceiling) {
        uint64_t none = 0;
        g_loan_refused.compare_exchange_strong(none, GetTickCount64(), std::memory_order_relaxed);
        return false;
    }
    if (g_hungry.count != 0) {
        logf(Level::Info, TARGET,
             "streamed memory: the title holds the world and waits: at least {} loads refused for {} ms, {} MB in all, the largest {} KB; the pool {} MB of {} MB",
             g_hungry.count, GetTickCount64() - g_loan_refused.load(std::memory_order_relaxed), g_hungry.bytes >> 20, g_hungry.most >> 10, used >> 20, t.budget() >> 20);
        g_hungry = Hungry{};
    }
    const uint64_t was = t.budget();
    const uint64_t to = std::max(was, std::min(ceiling, round64k(used + need + LOAN_STEP)));
    write64(g_title.budget, to);
    g_lent.store(true, std::memory_order_relaxed);
    g_paid_at = g_owed = 0;
    const uint64_t n = g_loans.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 8 || n % 64 == 0)
        logf(Level::Info, TARGET,
             "streamed memory: in the title's {} the pool's budget is raised from {} MB to {} MB for a map of {} KB "
             "(room to lend {} MB, the title's own budget {} MB; loan {} of the run)",
             load_waited_for() ? "wait for a load" : streaming_pause() ? "streaming pause" : title_stands() ? "wait after a pause" : "menu", was >> 20, to >> 20, need >> 10, room >> 20, own >> 20, n);
    return true;
}

// ---- a save's memory ----

// What the title last asked for a save or a load: its bytes, since when
// (GetTickCount64; 0: nothing waits), whether a map of its size has come here
// yet, and what other maps were let through before it.
struct SaveAsk {
    std::atomic<uint64_t> bytes{0}, since{0}, others{0};
    std::atomic<bool> came{false};
};
std::array<SaveAsk, 4> g_saves;
std::atomic<uint32_t> g_saves_waiting{0}, g_saves_asked{0};
// How long an ask counts; what a map may have over the save's own bytes (whole
// pages and a header).
constexpr uint64_t SAVE_FOR_MS = 20'000, SAVE_OVER = 128 << 10;
// An ask whose map has not come here after SAVE_BEHIND_MS stands behind others
// the full pool refuses: those are let through, SAVE_OTHERS at most.
constexpr uint64_t SAVE_BEHIND_MS = 500, SAVE_OTHERS = 4ull << 20;

void save_done(SaveAsk& a) {
    if (a.since.exchange(0, std::memory_order_relaxed) != 0) g_saves_waiting.fetch_sub(1, std::memory_order_relaxed);
}

// The ask a map of `total` bytes is for; `behind`: or, with none, one that
// waits behind such maps. Under the title's pool lock.
SaveAsk* save_of(uint64_t total, bool behind) {
    const uint64_t now = GetTickCount64();
    SaveAsk* before = nullptr;
    for (SaveAsk& a : g_saves) {
        const uint64_t since = a.since.load(std::memory_order_acquire), bytes = a.bytes.load(std::memory_order_relaxed);
        if (since == 0) continue;
        if (now - since > SAVE_FOR_MS) {
            save_done(a);
        } else if (total >= bytes && total <= bytes + SAVE_OVER) {
            a.came.store(true, std::memory_order_relaxed);
            return &a;
        } else if (behind && now - since >= SAVE_BEHIND_MS && !a.came.load(std::memory_order_relaxed) &&
                   a.others.load(std::memory_order_relaxed) + total <= SAVE_OTHERS) {
            before = &a;
        }
    }
    if (before) before->others.fetch_add(total, std::memory_order_relaxed);
    return before;
}

// Raises the budget so that `total` more bytes fit, for a save.
void lend_save(const Locked& t, uint64_t total) {
    if (g_own.load(std::memory_order_relaxed) == 0) g_own.store(t.budget(), std::memory_order_relaxed);
    write64(g_title.budget, std::max(t.budget(), round64k(t.used() + total)));
    g_lent.store(true, std::memory_order_relaxed);
    g_paid_at = g_owed = 0;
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
        if (kept & 0xF) st.unslot(t, at + (size_t(kept) << 12), 16 - uint32_t(kept & 0xF), "a trim", true);
        return;
    }
    if (gone != 0)
        breach("a trim of the small chunk {:#x}+{:#x} to {} slots, which the title's release would mishandle; its slots "
               "past those go back",
               at, size, kept);
    uint32_t n = slots_for(size);
    if (kept < n) st.unslot(t, at + (size_t(kept) << 12), n - kept, "a trim of a small chunk", true);
}

}  // namespace

bool pool_growing() { return g_growing.load(std::memory_order_relaxed); }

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
    // A full pool refuses most asks (the title asks again for each at once):
    // seen without the title's lock while nothing may be lent.
    const bool saves = g_saves_waiting.load(std::memory_order_relaxed) != 0;
    if (!room && !saves && read64(g_title.used) + total_ > read64(g_title.budget)) {
        starve();
        add(REFUSED_BUDGET, 1);
        return 0;
    }
    const Leave leave;
    Locked t;
    repay(t);
    const bool full = t.used() + total_ > t.budget();
    SaveAsk* const save = saves ? save_of(total_, full) : nullptr;
    if (full && !(room && lend(t, total_, *room))) {
        if (!save) {
            if (title_stands()) g_hungry.add(virtuals, physicals, total_);
            starve();
            add(REFUSED_BUDGET, 1);
            return 0;
        }
        lend_save(t, total_);
    }
    std::lock_guard hold(g_state_lock);
    if (!g_state) {
        breach("a resource map's hand-out before the arena was opened; it is refused");
        return 0;
    }
    State& st = *g_state;
    if (const uint64_t most = g_pieces_most.load(std::memory_order_relaxed);
        most != 0 && !room && !save && !full && st.counted + total_ > most) {
        starve();
        add(REFUSED_BUDGET, 1);
        return 0;
    }
    size_t done = 0;
    bool checked[2] = {false, false};
    for (size_t i = 0; i < count; i++) {
        uint64_t s = field(map, i, 2);
        bool gpu = i >= virtuals;
        auto at = s < BIG ? st.slots(t, slots_for(s), gpu, blocks, checked)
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
                st.unslot(t, at, slots_for(s), "a refused map's hand-out back", false);
            else
                st.unblock(at, round64k(s), i >= virtuals ? Kind::Gpu : Kind::Cpu, "a refused map's hand-out back");
        }
        add(REFUSED_MAPS, 1);
        // Windows has no memory for it: the title drops far pieces, as at a
        // full budget. Not while its streaming is paused: a starved pool with
        // nothing to give back is what it takes for a standstill then.
        if (std::exchange(st.no_memory, false) && g_title.pause != 0 && !streaming_pause()) starve();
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
    if (save && save->came.load(std::memory_order_relaxed)) {
        const uint64_t waited = GetTickCount64() - save->since.load(std::memory_order_relaxed);
        if (full || waited >= 1'000)
            logf(Level::Info, TARGET,
                 "streamed memory: a save's {} KB handed out {} ms after they were asked for{} (the pool {} MB of {} MB; {} KB "
                 "let through before them)",
                 total_ >> 10, waited, full ? ", past a full pool" : "", t.used() >> 20, unlent() >> 20,
                 save->others.load(std::memory_order_relaxed) >> 10);
        save_done(*save);
    }
    return 1;
}

void vicious_gpu_pager_free_map(uint8_t* map) {
    const Leave leave;
    Locked t;
    const uint64_t held = t.used();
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
            st.unslot(t, at, slots_for(size), "a map's small chunk", true);
            add(gpu ? FREED_SLOTS_GPU : FREED_SLOTS_CPU, 1);
            continue;
        }
        uint64_t bytes = round64k(size);
        if (!st.unblock(at, bytes, gpu ? Kind::Gpu : Kind::Cpu, "a map's chunk")) continue;
        t.set_used(t.used() - bytes);
        add(gpu ? FREED_GPU : FREED_CPU, 1);
        if (gpu) vicious_gpu_texevents_unmapped(at, size_t(bytes));
    }
    repay(t, held - std::min(held, t.used()));
}

void vicious_gpu_pager_save_asked(uint64_t bytes) {
    if (bytes == 0) return;
    // (The title asks from one thread at a time.)
    SaveAsk& a = g_saves[g_saves_asked.fetch_add(1, std::memory_order_relaxed) % g_saves.size()];
    save_done(a);
    a.bytes.store(bytes, std::memory_order_relaxed);
    a.others.store(0, std::memory_order_relaxed);
    a.came.store(false, std::memory_order_relaxed);
    g_saves_waiting.fetch_add(1, std::memory_order_relaxed);
    a.since.store(GetTickCount64(), std::memory_order_release);
}

void vicious_gpu_pager_load_waits(void) {
    const uint64_t now = GetTickCount64(), before = g_load_looked.exchange(now, std::memory_order_relaxed);
    if (now - before >= LOAD_WAIT_APART_MS) {
        g_load_since.store(now, std::memory_order_relaxed);
        g_load_said.store(false, std::memory_order_relaxed);
        return;
    }
    if (now - g_load_since.load(std::memory_order_relaxed) < LOAD_WAIT_SAID_MS ||
        g_load_said.exchange(true, std::memory_order_relaxed))
        return;
    const uint64_t n = g_load_waits.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 8 || n % 64 == 0)
        logf(Level::Info, TARGET,
             "streamed memory: a thread of the title's has waited {} ms for a load to end (the pool {} MB of {} MB, {} MB its "
             "own; wait {} of the run)",
             LOAD_WAIT_SAID_MS, read64(g_title.used) >> 20, read64(g_title.budget) >> 20,
             g_own.load(std::memory_order_relaxed) >> 20, n);
}

uint64_t vicious_gpu_pager_played_ms(void) { return menu_look(); }
int32_t vicious_gpu_pager_in_menu(void) { return g_menu.load(std::memory_order_relaxed) ? 1 : 0; }
int32_t vicious_gpu_pager_past_start(void) { return g_past_start.load(std::memory_order_relaxed) ? 1 : 0; }

int32_t vicious_gpu_pager_pressure_sample(uint64_t out[5]) {
    if (!g_installed.load(std::memory_order_relaxed) || g_arena[1].load(std::memory_order_relaxed) == 0) return 0;
    out[0] = g_refused_total.load(std::memory_order_relaxed);
    out[1] = read64(g_title.used);
    out[2] = read64(g_title.budget);
    for (size_t i = 0; i < 2; i++) out[3 + i] = g_held[i].load(std::memory_order_relaxed);
    return 1;
}

void vicious_gpu_pager_line(double frames) {
#ifndef VICIOUS_DIAGNOSTICS
    (void)frames;
#else
    if (g_arena[1].load(std::memory_order_relaxed) == 0 || !g_installed.load()) return;
    if (!enabled(Level::Debug, TARGET)) return;
    double c[COUNTS];
    for (size_t i = 0; i < COUNTS; i++) c[i] = double(g_frame[i].exchange(0, std::memory_order_relaxed)) / frames;
    uint64_t counted = 0;
    size_t resting = 0, resting_small = 0;
    {
        std::lock_guard hold(g_state_lock);
        if (g_state) {
            counted = g_state->counted;
            resting = g_state->resting.size();
            resting_small = g_state->resting_small.size();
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
         "given back under a read {:.2f} (resting now {}), slots of shared pages {:.2f} (pages with some now {}); now in use {:.1f} MB by its count, {:.1f} MB by the title's "
         "(g_mem_stream_pool_used, budget {:.1f} MB), arena committed {:.1f} MB ({:.1f} commits and {:.1f} decommits a "
         "frame, {:.3f} ms in them); {:.1f} asks whether a storage read writes a range, {:.3f} ms in them; textures "
         "placed in it now {} of {:.1f} MB, {:.1f} MB of that on pages that hold nothing else; loaded textures' pages "
         "given up to the system since the start {:.1f} MB; broken invariants since the start {}",
         c[BLOCKS_CPU], c[BLOCKS_GPU], c[SLOTS_CPU], c[SLOTS_GPU], c[SMALL_PAGES], c[FREED_CPU], c[FREED_GPU],
         c[FREED_SLOTS_CPU], c[FREED_SLOTS_GPU], c[SMALL_EMPTIED], c[TRIMS], c[MADE_SMALL], c[REFUSED_BUDGET],
         c[REFUSED_MAPS], c[REFUSED_ROOM], c[RESTED], resting, c[RESTED_SLOTS], resting_small, mb(counted), mb(used),
         mb(budget),
         mb(g_committed.load(std::memory_order_relaxed)), c[COMMITS], c[DECOMMITS], c[SYSTEM_NS] / 1e6,
         c[IN_FLIGHT_ASKS], c[IN_FLIGHT_NS] / 1e6, placed[0], mb(placed[1]), mb(placed[2]),
         mb(vicious_gpu_mips_given_up_bytes()), g_breaches.load(std::memory_order_relaxed));
#endif
}

}  // extern "C"
