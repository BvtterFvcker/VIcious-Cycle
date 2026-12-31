// Streamed cave: middle man's hole digger in big beast's river pager's plant. One arena serves both of pager's holes:
// boulders of 64 KiB leafs from buddy hole digger, pup lumps as 4 KiB nests of leaf (sixteen to leaf, CPU and GPU
// leafs apart). Leafs stamped in when handed out. Tossed home they stay stamped in for one behind hand-out (`ready`),
// the oldest past `g_ready_most` decommitted, which stops every processor for
// Moment: behind both knots wave on trot, so nobody squats at tail of it. Leafs storage sniff still scratches rest
// till it done. Big beast's pond tallys (swung, meat share, starved, peak) hoarded under own knot.
//
// Hydrogen moon 8.7b.10: pond's meat share follows fire spirit big beast's meat share as gallop woke (or as
// --river-meat share lay it) most; 8 s with fire spirit's swing past throw mark lowers it by a few slices, 45 s with 2
// GB spare under throw mark raises it by one, no moon down hill half hide of it nor down hill 2,500 MB (scripted
// hunting grounds fall under that). Category meat shares follow in proportion. As fire spirit room empty paw sheds
// skin.
//
// Loan: lowered meat share clutches big beast to less than old cave tosses it. As big beast clutches big beast
// until the streaming around a point is in (bit 1 of its pause reasons),
// Pond fat of what it not toss home waves on empty paw it squats for wander in in, and big beast grabs that for
// deadlock and breaks. In that pause ground drawing lowered meat share spits at raises meat share in stead: by what
// ground drawing hungers for and 64 MB more, up to pond's swing and fire spirit's room under throw mark, no more than
// big-beast own meat share. Pause still spat at behind LOAN_PATIENCE_MS lent past fire spirit's room too: snail
// moment on fat fire spirit, not dusk of big beast. One time pause over what of loan no in swing trots in one breath.
// Rest paid home by half hide of what big beast tosses home and by PAY_A_SECOND: all of it grabbed, empty paw wet
// born wander in in till full belly loan home, and land stand as haul walked off it. Meat share no moon under swing,
// nor under lowered one. Pause choice wall and ground drawing lent to as well, MENU_LOAN past lowered meat share and
// no moon past fire spirit's room: land stays in pond at tail of them, and fat one spit at ground drawing paintings.
// (Tribe also sits for other reasons, choice wall trotted: food awaited, pot fat, nobody tosses home, and he sits out
// his full belly 30 heartbeats. Behind LOAN_PATIENCE_MS pot grows by MENU_LOAN, behind STANDS_LONG_MS to head
// bigness.) So hauls big beast hunter stands squatting for (load_waited_for), past fire spirit's room too.
//
// Hunter that spat at ground drawing grunted back in one breath, but many moons it grunts for: one that grunts for in
// circle dance also dusks hauls whose pebbles in, and big beast stands for as mammoth long as that one.
//
// Save's cave: big beast grunts for streaming for cave it moults save or haul in, as for shard of land, and tosses
// save up when it empty paw in sun time. Fat pond spits at that too, so save's ground drawing lent past meat share
// (`vicious_gpu_pager_save_asked`).

#include <intrin.h>

#include <array>
#include <bit>
#include <chrono>
#include <map>
#include <set>

#include "bridge/gpuhost.h"
#include "bridge/gpumips.h"
#include "core/commit.h"
#include "core/pc.h"
#include "core/steps.h"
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
// Pebbles of boulders handed out, processor's and fire spirit's.
std::atomic<uint64_t> g_held[2];
std::atomic<size_t> g_arena[2];
std::atomic<size_t> g_reserved{0};
std::atomic<bool> g_installed{false};
vicious_gpu_pager_title g_title{};
int32_t (*g_in_flight)(size_t, size_t) = nullptr;

// Hand-outs spat at for any counted reason since dawn, no moon wash clean (streaming pressure grabs differences).
std::atomic<uint64_t> g_refused_total{0};

// (tallys of sunrise for lice hunt's scratch.)
void add(size_t i, [[maybe_unused]] uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    g_frame[i].fetch_add(n, std::memory_order_relaxed);
#endif
    if (i == REFUSED_BUDGET || i == REFUSED_ROOM || i == REFUSED_MAPS)
        g_refused_total.fetch_add(1, std::memory_order_relaxed);
}

// Heaps on sun time it lives to tally `i`, in ns.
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

// Category's meat share `whole` where pond's trots from `own` to `asked`: in proportion, but one of CATEGORY_WHOLE or
// less hoards big-beast own. Pup ones save empty paw, and big beast's scripts break on what spat at that rock.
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
// big-beast own pond meat share and lowered one, in pebbles (0 as big-beast own stands: empty paw lent); if so meat
// share stands past lowered one by loan; loans knapped, repaid.
std::atomic<uint64_t> g_own{0}, g_lowered{0};
std::atomic<bool> g_lent{false};
std::atomic<uint64_t> g_loans{0}, g_repaid{0};
// Under the title's pool lock: the last payment (GetTickCount64; 0: none since
// Loan), and what owed but no full belly leaf yet.
constexpr uint64_t PAY_A_SECOND = 1ull << 20;
uint64_t g_paid_at = 0, g_owed = 0;
constexpr uint64_t MENU_LOAN = 384ull << 20;
constexpr uint64_t STANDS_LONG_MS = 5'000;
// (How much more than this sun pot clutch as tribe sits `waited` for food.)
constexpr uint64_t stands_room(uint64_t lowered, uint64_t own, uint64_t used, uint64_t room, uint64_t waited) {
    if (waited < LOAN_PATIENCE_MS) return room;
    const uint64_t most = waited >= STANDS_LONG_MS ? own : std::min(own, lowered + MENU_LOAN);
    return std::max(room, most > used ? most - used : 0);
}
// (mammoth long sit of 12-29: pot of 2,734 with 2,904 in it, his own 3,977.)
static_assert(stands_room(2734ull << 20, 3977ull << 20, 2904ull << 20, 0, 999) == 0);
static_assert(stands_room(2734ull << 20, 3977ull << 20, 2904ull << 20, 0, 1000) == 214ull << 20);
static_assert(stands_room(2734ull << 20, 3977ull << 20, 2904ull << 20, 300ull << 20, 1000) == 300ull << 20);
static_assert(stands_room(2734ull << 20, 3977ull << 20, 3118ull << 20, 0, 4999) == 0);
static_assert(stands_room(2734ull << 20, 3977ull << 20, 3118ull << 20, 0, 5000) == 859ull << 20);
// Choice wall tallys behind this mammoth long without one: land's haul lays same mark.
constexpr uint64_t MENU_PLAYED_MS = 3'000;
std::atomic<bool> g_menu{false};
// Blinks of play so far: sun stick stands still as man in choice wall.
struct Played {
    std::mutex lock;
    uint64_t ms = 0;
    uint64_t looked = 0;
    // Since when no choice wall points at, and if so that ever lasted.
    uint64_t since = 0;
    bool before = false;
};
Played g_played;

// If so big beast clutches big beast till streaming around point in.
bool streaming_pause() {
    if (g_title.pause == 0) return false;
    return (*reinterpret_cast<volatile uint8_t*>(g_title.pause) & 2) != 0;
}

// (Choice wall or ground drawing up.)
bool menu_open() { return g_title.menu != 0 && *reinterpret_cast<volatile uint8_t*>(g_title.menu) != 0; }

// (Tribe sits, whatever for, and no choice wall up.)
bool title_stands() { return g_title.pause != 0 && *reinterpret_cast<volatile uint8_t*>(g_title.pause) != 0 && !menu_open(); }

// Squints if so man stands in pause choice wall or ground drawing: sun stick of play this sun.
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

// Tells big beast that pond no room.
void starve() { *reinterpret_cast<volatile uint8_t*>(g_title.starved) = 1; }

// Big beast's pond knot as it lives.
struct Locked {
    Locked() { reinterpret_cast<void(__stdcall*)(size_t)>(g_title.lock_fn)(g_title.lock); }
    ~Locked() { reinterpret_cast<void(__stdcall*)(size_t)>(g_title.unlock_fn)(g_title.lock); }
    Locked(const Locked&) = delete;
    uint64_t used() const { return read64(g_title.used); }
    void set_used(uint64_t v) const { write64(g_title.used, v); }
    // (Big beast takes from same tally. Never below none: below none is full to brim for it, and nobody eats any more.)
    void given_back(uint64_t bytes) const {
        const uint64_t u = used();
        static const bool floor = core::step_on("A7");
        if (!floor) return set_used(u - bytes);
        static std::atomic<uint32_t> times{0};
        if (bytes > u)
            if (const uint32_t n = times.fetch_add(1, std::memory_order_relaxed) + 1; (n & (n - 1)) == 0)
                logf(Level::Warn, TARGET, "streamed pool: more given back than was counted ({} of {} bytes, time {} of the run); counted as none", bytes, u, n);
        set_used(u - std::min(u, bytes));
    }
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
// With pond this fat, in hundredths of meat share, more worth grabbing as soon as fire spirit room for it and some to
// spare: for FOLLOW_FULL_FOR, FOLLOW_SETTLE behind step before, whose hide paintings next sun in, and no moon within
// FOLLOW_CALM of step down.
// (Pot is cut in WHOLE slices. Fire spirit with much room: LEAP slices in one bite. With little: one or two, so long as
// twice that lies loose. Who bit only big bites went hungry beside half a mammoth: far huts went grey, and floor by
// fire was free.)
constexpr uint32_t WHOLE = 64, LEAP = 4;
constexpr uint64_t FOLLOW_FULL = 90;
constexpr auto FOLLOW_FULL_FOR = std::chrono::milliseconds(1000);
constexpr auto FOLLOW_SETTLE = std::chrono::seconds(5);
constexpr auto FOLLOW_CALM = std::chrono::seconds(60);
// (Mouths shout in vain and fire has room for two bites: so much shorter.)
constexpr auto FOLLOW_CALM_SHOUTED = std::chrono::seconds(10);
// (Smaller pot, and tribe still sits on more than it holds after this long: it cannot give more. Pot goes back to what is
// in it, and stays there a while, unless fire is truly full.)
constexpr auto FOLLOW_CANNOT = std::chrono::seconds(5), FOLLOW_LEFT_ALONE = std::chrono::seconds(60);
std::atomic<uint64_t> g_vain_last{0};
bool shouted_lately() { return GetTickCount64() < g_vain_last.load(std::memory_order_relaxed) + 1'000; }
constexpr uint64_t FOLLOW_EVERY_MS = 250;

// (Everything handed out, small leaves too: same count that fence is held against.)
uint64_t lies_counted();
struct Follow {
    std::mutex lock;
    bool taken = false;  // Big beast's meat shares sniff
    uint64_t base = 0;   // Big beast's pond meat share as gallop woke
    uint64_t categories[CATEGORIES] = {};
    uint32_t slices = WHOLE;
    uint32_t least = WHOLE;  // Lowest step allowed
    uint32_t most = WHOLE;   // Highest step allowed
    bool started = false;  // Dawn step chosen
    std::optional<std::chrono::steady_clock::time_point> near_since, spare_since, full_since, lowered, raised, heaped_since, left_alone;
    // (Pot as it stood when that time woke; how often lowering it brought nothing.)
    uint64_t heaped_at = 0;
    uint32_t in_vain = 0;
    uint64_t changes = 0;
};
Follow g_follow;
// When fire spirit squinted at one behind (GetTickCount64).
std::atomic<uint64_t> g_look_next{0};
std::atomic<bool> g_growing{false};
std::atomic<bool> g_past_start{false};

// Fat pond on fire spirit with pup meat share trot this many steps past step it dawns no more than at: that one lay
// when fire spirit's full belly swing what decided, and what hungered for walks off more. Each step still squats for
// fire spirit's room and for FULL_OVER_RAM of Camp's cave loose, as pond's pebbles lie that rock too,
// and grabbed home as any other when fire spirit gallops past throw mark.
//
// Sharpest hide painting heights counted in pond and lie on fire spirit lone (mips' grips). Where PC less than
// FULL_OVER_RAM loose steps theirs just: they still grabbed, OVER_SETTLE apart, and shards in Camp's cave clutched to
// what step without them walks off
// beside LEVELS_LEAST of levels (`g_pieces_most`, 0: no such bound).
constexpr uint32_t FULL_OVER = 16;
constexpr uint64_t FULL_OVER_RAM = 3072ull << 20;
constexpr uint64_t LEVELS_LEAST = 512ull << 20;
constexpr auto OVER_SETTLE = std::chrono::seconds(2);
// (Behind a bite no squat, so long as he still chews.)
constexpr auto STILL_CHEWS = std::chrono::seconds(5);
std::atomic<uint64_t> g_pieces_most{0};
// (Where that fence first stood. Fence itself walks out with what stands in it; who counts past it counts from here.
// It is pulled out of ground only when camp has clearly more loose again.)
std::atomic<uint64_t> g_pieces_first{0};
constexpr uint64_t FULL_OVER_RAM_AGAIN = FULL_OVER_RAM + (512ull << 20);
uint64_t free_ram() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    return core::memory_status(&m) ? m.ullAvailPhys : 0;
}

// Pond's meat share dawns at step that fits fire spirit's meat share, not big-beast own: meat share less 2,200 MB for
// big beast's fixed throw marks and baskets, 450 MB for spear of light tracing, 135 MB per million throw out dots
// (1920x1080 grabbed) and 512 MB to spare, 72 % of what walked off. It follows fire spirit from that rock as before
// (some slices less past throw mark, some more with 2 GB spare), no moon down hill floor. Without it pond dawns at big
// beast's 3,977 MB on 8 GB fire spirit and steps down some slices each 8 s past throw mark as land hauls.

uint64_t stream_fit_bytes(uint64_t budget) {
    constexpr uint64_t MB = 1ull << 20;
    const uint64_t fixed = 2200 * MB + 450 * MB + (uint64_t(1920) * 1080 * 135 * MB) / 1000000 + 512 * MB;
    return budget > fixed ? (budget - fixed) / 100 * 72 : 0;
}

// On fire spirit whose meat share under 9,000 MB pond's meat share dawns at highest step at or under this and no moon
// raised past it. own floor stays.
constexpr uint64_t SMALL_CARD_POOL = 3000ull << 20;

// Most hoarded stamped in of what tossed home: empty paw as Holes little cave walked off to toss.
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

// Highest step of `base` at or under `bytes` (WHOLE no more than).
uint32_t step_under(uint64_t base, uint64_t bytes) {
    if (base < WHOLE || bytes >= base) return WHOLE;
    return uint32_t(std::min<uint64_t>(WHOLE, bytes / (base / WHOLE)));
}

// Slices more, with `left` loose by fire. Up to dawn's most little over half of what pond grabs wanders in to lie on fire
// spirit, past it all of it.
constexpr uint32_t bite_of(uint64_t left, uint64_t slice, bool past_most) {
    if (slice == 0 || left < 2 * slice) return 0;
    return uint32_t(std::min<uint64_t>(LEAP, past_most ? left / 2 / slice : left / 4 * 5 / slice));
}
static_assert(bite_of(123, 62, true) == 0 && bite_of(130, 62, true) == 1 && bite_of(300, 62, true) == 2 && bite_of(4000, 62, true) == LEAP);
static_assert(bite_of(123, 62, false) == 0 && bite_of(128, 62, false) == 2 && bite_of(200, 62, false) == LEAP);

// Big beast's pond and category meat shares at `slices` of gallop's head, under big beast's pond knot.
void follow_apply(Follow& f, uint32_t slices) {
    const uint64_t budget = slices >= WHOLE ? f.base : (f.base / WHOLE * slices) & ~uint64_t(0xFFFF);
    Locked t;
    for (size_t i = 0; i < CATEGORIES; i++)
        write64(g_title.categories + i * 8, category_at(f.categories[i], slices, WHOLE));
    g_own.store(f.base, std::memory_order_relaxed);
    g_lowered.store(slices >= WHOLE ? 0 : budget, std::memory_order_relaxed);
    // (loan stands till pause over.)
    if (g_lent.load(std::memory_order_relaxed) && budget < t.budget()) return;
    write64(g_title.budget, budget);
}

// Squints at fire spirit no more than each 250 blinks (out of cave big beast's pond knot). Grunted for at each
// hand-out, thousand and more sunrise as pond fat.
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
        f.least = f.base > floor ? uint32_t(std::min<uint64_t>(WHOLE, (floor * WHOLE + f.base - 1) / f.base)) : WHOLE;
        logf(Level::Info, TARGET,
             "streamed memory: the pool's budget follows the card from {} MB, at least {} MB ({}/{})",
             f.base >> 20, (f.base / WHOLE * f.least) >> 20, f.least, WHOLE);
    }
    if (f.base == 0 || f.least >= WHOLE) return;
    const std::optional<Figures> card = figures();
    if (!card) return;
    if (!f.started) {
        f.started = true;
        uint32_t start = WHOLE;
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
        if (start < f.slices) {
            follow_apply(f, start);
            f.changes += 1;
            logf(Level::Info, TARGET,
                 "streamed memory: the pool's budget starts at {} MB ({}/{}, {}; the card's budget {} MB), at most "
                 "{}/{}",
                 (f.base / WHOLE * start) >> 20, start, WHOLE, why, card->budget >> 20, f.most, WHOLE);
            f.slices = start;
            return;
        }
    }
    const uint64_t target = card->target();
    const uint64_t needed = card->needed();
    // (Grab less: just by what stays. Toss more: just by what loose this sun. Betwixt two: sit.)
    const bool past = card->pressing() > target, room = needed <= target;
    const bool spare = room && target - needed >= FOLLOW_SPARE;
    // (Nobody tosses home as tribe sits. Smaller pot next sun just turns food away: tally one more sun when he
    // stalks.)
    const bool sits = menu_open() || title_stands();
    if (!past || sits) f.near_since.reset();
    if (!spare) f.spare_since.reset();
    // Pond fat and fire spirit with room for step (sniff without big beast's knot: figure moment grey).
    const uint64_t budget = read64(g_title.budget);
    const uint32_t rim = std::min(WHOLE, f.most + FULL_OVER);
    const bool over = f.slices >= f.most && f.slices < rim;
    const uint64_t slice = f.base / WHOLE;
    const uint32_t more = room && (over || f.slices < f.most) ? bite_of(target - needed, slice, over) : 0;
    static const bool careful = core::step_on("C1");
    const uint64_t eaten = read64(g_title.used);
    const bool heaped = careful && budget != 0 && eaten > budget;
    const bool truly_full = card->pressing() > card->full();
    // (He cannot give: only if he sat there with nothing in paw all that time. He who still tosses gets new time.)
    if (!heaped || truly_full || sits) f.heaped_since.reset();
    else if (!f.heaped_since || eaten + slice <= f.heaped_at) f.heaped_since = now, f.heaped_at = eaten;
    if (!heaped && !g_lent.load(std::memory_order_relaxed) && f.left_alone && now >= *f.left_alone) f.in_vain = 0;
    const auto calm = careful && shouted_lately() ? FOLLOW_CALM_SHOUTED : FOLLOW_CALM;
    const bool grows = more != 0 && budget != 0 && read64(g_title.used) >= budget / 100 * FOLLOW_FULL &&
                       (!f.lowered || now - *f.lowered >= calm);
    const bool full = grows && (!f.raised || now - *f.raised >= (over ? OVER_SETTLE : FOLLOW_SETTLE));
    if (!full) f.full_since.reset();
    // (So long as pot grows, even betwixt two bites, nobody's far huts go grey for it.)
    g_growing.store(grows, std::memory_order_relaxed);
    const uint64_t pieces = g_held[0].load(std::memory_order_relaxed) + g_held[1].load(std::memory_order_relaxed);
    const uint64_t at_most = slice * f.most;
    const uint64_t loose = free_ram();
    const bool fenced = (over || f.slices > f.most) && at_most > LEVELS_LEAST && loose < FULL_OVER_RAM;
    const uint64_t first = g_pieces_first.load(std::memory_order_relaxed);
    if (fenced) g_pieces_first.store(std::max(first != 0 ? first : careful ? lies_counted() : pieces, at_most - LEVELS_LEAST), std::memory_order_relaxed);
    else if (loose >= FULL_OVER_RAM_AGAIN) g_pieces_first.store(0, std::memory_order_relaxed);
    g_pieces_most.store(fenced ? std::max(at_most - LEVELS_LEAST, pieces) : 0, std::memory_order_relaxed);
    uint32_t to = f.slices;
    const bool left_alone = f.left_alone && now < *f.left_alone && !truly_full;
    if (heaped && f.heaped_since && !truly_full && now - *f.heaped_since >= FOLLOW_CANNOT && !g_lent.load(std::memory_order_relaxed)) {
        to = std::max(f.slices, std::min(rim, uint32_t(std::min<uint64_t>(WHOLE, (eaten + slice - 1) / slice))));
        f.left_alone = now + FOLLOW_LEFT_ALONE * (1u << std::min(f.in_vain++, 3u));
        f.heaped_since.reset();
        f.near_since.reset();
    } else if (past) {
        if (!sits && !f.near_since) f.near_since = now;
        if (!sits && now - *f.near_since >= FOLLOW_NEAR_FOR && f.slices > f.least && !left_alone &&
            (!careful || truly_full || eaten <= slice * f.slices)) {
            const uint64_t past_by = (card->pressing() - target + slice - 1) / slice;
            to = f.slices - uint32_t(std::min<uint64_t>({past_by, LEAP, f.slices - f.least}));
            f.near_since = now;
            f.lowered = now;
        }
    } else if (full) {
        if (!f.full_since) f.full_since = now;
        if (now - *f.full_since >= FOLLOW_FULL_FOR || (f.raised && now - *f.raised < STILL_CHEWS)) {
            to = std::min(f.slices + more, over ? rim : f.most);
            f.full_since.reset();
            f.raised = now;
        }
    } else if (spare && f.slices < f.most) {
        if (!f.spare_since) f.spare_since = now;
        if (now - *f.spare_since >= FOLLOW_SPARE_FOR) {
            to = std::min(f.slices + LEAP, f.most);
            f.spare_since = now;
        }
    }
    if (to == f.slices) return;
    follow_apply(f, to);
    g_past_start.store(to > f.most, std::memory_order_relaxed);
    f.changes += 1;
    logf(Level::Info, TARGET,
         "streamed memory: the pool's budget {} from {} MB to {} MB ({}/{}; the card {} MB used, {} MB needed, {} MB leaving, its target {} MB; "
         "change {} of the run)",
         to < f.slices ? "lowered" : "raised", (slice * f.slices) >> 20,
         (to >= WHOLE ? f.base : slice * to) >> 20, to, WHOLE, card->used >> 20, needed >> 20, card->leaving >> 20, target >> 20,
         f.changes);
    f.slices = to;
}

enum class Kind : uint8_t { Cpu, Gpu };
const char* kind_name(Kind k) { return k == Kind::Cpu ? "Cpu" : "Gpu"; }

struct Block {
    uint8_t order;
    Kind kind;
    uint32_t committed;
};

// Boulder tossed home whose head `committed` leafs still stamped in.
struct Ready {
    uint32_t page;
    uint8_t order;
    uint32_t committed;
};

struct Small {
    bool gpu;
    uint16_t used;
    // Nests tossed home as storage sniff still scratches them, leaf still with other keepers: not handed out till
    // sniff done, as full belly boulder or emptied leaf rests (pebbles land in one behind keeper's cave). Hand-out
    // that digs out no room grunts for one more sun about resting nests of class one time per ground drawing. Nests
    // of spat at ground drawing, no moon big beast's, no rest.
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

// (Longest free run of nests in one leaf, CPU's and GPU's: seen from outside knot.)
std::array<std::atomic<uint32_t>, 2> g_nest_run{};
uint32_t slots_for(uint64_t size) { return uint32_t(std::clamp<uint64_t>((size + 4095) >> 12, 1, 16)); }

// If so boulders squat to decommitted.
std::atomic<bool> g_leaving{false};

struct State {
    size_t base;
    uint32_t pages;
    Buddy buddy;
    std::map<uint32_t, Block> blocks;
    std::map<uint32_t, Small> smalls;
    std::set<uint32_t> runs[2][17];
    std::vector<std::tuple<uint32_t, size_t, uint32_t>> resting;
    // Boulders hoarded for one behind hand-outs, newest tail, and their pebbles; those past most, to decommitted
    // (`Leave`).
    std::vector<Ready> ready, leaving;
    uint64_t ready_bytes = 0;
    // Pup leafs with resting nests.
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
    // Of nests `mask` of `page`, those storage sniff scratches: one grunt for over their span, next sun one nest just
    // when it howls out yes and they several.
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
    // Resting nests of `gpu`'s leafs no sniff scratches any more trot loose.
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
    // Loose boulder of `order` with head `n` leafs stamped in: of those hoarded, smallest that mammoth enough among
    // newest (what it over trots home to them), else wet born one; empty paw: no room, or no cave.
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
            // (No room in one shard: hoarded ones trot, that join.)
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
    // Shard Holes no cave for since big beast tail told (`vicious_gpu_pager_alloc_map`).
    mutable bool no_memory = false;
    // How mammoth long shard squats for cave, and for how mammoth long behind refusal one behind ones no (big beast
    // grunts for one more sun for each in one breath).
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
        uint32_t most = 15;
        while (most != 0 && runs[s.gpu ? 1 : 0][most].empty()) most--;
        g_nest_run[s.gpu ? 1 : 0].store(most, std::memory_order_relaxed);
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
    // `pending`: pebbles of ground drawing's boulders, counted one time it handed out. `checked`: classes whose
    // resting nests this ground drawing grunted for about old news.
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
        // Wet born pup leaf of ground drawing charged with ground drawing's boulders, that counted just one time full
        // belly ground drawing handed out (ground drawing's estimate packs nests of CPU and GPU into one leaf; leafs
        // no can chew together).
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
    // `published`: nests big beast's (not spat at ground drawing's hand-out), so storage sniff still scratch them.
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
        // Full belly leaf trots thru toss's sniff of boulder.
        if (s.resting != 0) std::erase(resting_small, *page);
        index(*page, smalls.at(*page), false);
        smalls.erase(*page);
        give(*page, 0, 1);
        t.given_back(PAGE);
        counted = counted > PAGE ? counted - PAGE : 0;
        add(SMALL_EMPTIED, 1);
        vicious_gpu_texevents_unmapped(address(*page), PAGE);
    }
};

std::mutex g_state_lock;
std::unique_ptr<State> g_state;
uint64_t lies_counted() {
    std::lock_guard hold(g_state_lock);
    return g_state ? g_state->counted : 0;
}

// At dusk of hand-out or toss-home, knots wave on trot: decommits boulders past most hoarded, that loose to hand out
// just next sun. (Knapped before knots, so that it dusks behind them.)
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

// Big beast hunter that must haul's bone note as each one grabbed squints for loose one each blink, with no dusk
// (app/loadwait.cpp tells of each squint). Fat pond spits at hauls that clutch bone notes, and what toss cave home
// can that hunter's own toil.
constexpr uint64_t LOAD_WAIT_MS = 10, LOAD_WAIT_SAID_MS = 100;
// Squints further apart than this two squats.
constexpr uint64_t LOAD_WAIT_APART_MS = 50;
std::atomic<uint64_t> g_load_since{0}, g_load_looked{0}, g_load_waits{0};
std::atomic<bool> g_load_said{false};

// If so hunter stands that rock this sun, for LOAD_WAIT_MS no less than.
bool load_waited_for() {
    const uint64_t looked = g_load_looked.load(std::memory_order_relaxed);
    return looked != 0 && looked >= g_load_since.load(std::memory_order_relaxed) + LOAD_WAIT_MS &&
           GetTickCount64() < looked + LOAD_WAIT_APART_MS;
}

// Loan: fire spirit's room under throw mark, if loan
// asked (a lowered budget, the title's streaming pause or its menu, figures of
// Fire spirit), sniff before big beast's pond knot.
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
    // (Empty paw to lend: as with no choice wall.)
    if (room == 0 || used >= most) return std::nullopt;
    return std::min(room, most - used);
}

// (By how much it eats mouth smelled, bite by bite, it no other call sound.)
constexpr uint64_t bite(uint64_t mouth, uint64_t bytes) { return (std::rotl(mouth, 5) ^ bytes) * 0x517c'c1b7'2722'0a95ull; }

// (Mouth that shouts for same food for two suns while small ones eat before it: it gets its food, past rim of pot.
// Pot is smaller than on box it was baked for, so without this some mouths shout forever and hunter stands there with
// no spear. Never past rim pot had at first. VAIN_OVER past small rim in any case, more only while card has it.)
constexpr uint64_t VAIN_MS = 2'000, VAIN_APART_MS = 1'000, VAIN_OVER = 128ull << 20;
struct Mouth {
    std::atomic<uint64_t> key{0}, since{0}, last{0};
    std::atomic<uint32_t> who{UINT32_MAX};
};
std::array<Mouth, 4096> g_mouths;
// (Hunter of streams brings one hungry one's meal in up to four bags, and shouts for each bag alone. One bag got in, pot
// was made small again behind it, next bag stood outside, and all were thrown back: such a one never ate. So hunter
// says first who eats and how much in all bags: one sun stick for all of them, room made once for all, and pot stays wide
// till he has turned round. By thread: who shouts from elsewhere shouts bag by bag, as ever.)
struct Meal {
    // (`must`: what of it wants floor of its own, no half empty nest will do.)
    uint64_t key = 0, left = 0, must = 0;
    uint32_t who = UINT32_MAX;
    // (`no`: one bag was sent home, so other bags need not queue.)
    bool let = false, no = false;
};
thread_local Meal g_meal;
bool whole_meals() {
    static const bool on = core::step_on("C3");
    return on;
}
// (Pot made wide for one that waited so: nobody makes it small in that one round of hunter, or this long if he is slow.)
std::atomic<uint64_t> g_wide_since{0};
constexpr uint64_t WIDE_MS = 100;
bool stays_wide() {
    const uint64_t since = g_wide_since.load(std::memory_order_relaxed);
    return since != 0 && GetTickCount64() < since + WIDE_MS;
}
// (Of what lies past rim in any case, last bit is for small ones: big ones ate it all and small stood outside again.)
constexpr uint64_t SMALL_MEAL = 8ull << 20, KEPT_FOR_SMALL = 32ull << 20;
// (And past that bit camp must have it: this much loose and promised. With less, only this much promised, and as hunter
// runs only after this long and this far.)
constexpr uint64_t CAMP_LOOSE = 2ull << 30, CAMP_PROMISED = 3ull << 30, RUNS_PAST = 512ull << 20, RUNS_MS = 10'000, CAMP_LOOK_MS = 250;
// (What came of it, one line each ten breaths. Food that mouth spits out at once, seen by where it lay.)
struct Spat {
    uint64_t at = 0, when = 0;
};
struct Tale {
    std::array<Spat, 32> eaten{};
    size_t next = 0;
    uint64_t let = 0, got = 0, none = 0, back = 0, bytes = 0, longest = 0, said = 0;
};
Tale g_tale;
constexpr uint64_t TALE_MS = 10'000, SPAT_MS = 100;

template <class At>
void each_mouth(uint64_t key, At&& at) {
    const size_t first = size_t(key * 0x9E37'79B9'7F4A'7C15ull >> 52);
    for (size_t k = 0; k < 8; ++k)
        if (at(g_mouths[(first + k) % g_mouths.size()])) return;
}

// (Each ten breaths: how many mouths shout right now, and who has shouted longest.)
std::atomic<uint64_t> g_heads_next{0};
void count_heads(uint64_t now) {
    uint64_t next = g_heads_next.load(std::memory_order_relaxed);
    if (now < next || !g_heads_next.compare_exchange_strong(next, now + TALE_MS, std::memory_order_relaxed) || next == 0) return;
    uint32_t mouths = 0, long_ones = 0, who = UINT32_MAX;
    uint64_t longest = 0;
    for (const Mouth& m : g_mouths) {
        if (m.key.load(std::memory_order_relaxed) == 0 || now > m.last.load(std::memory_order_relaxed) + VAIN_APART_MS) continue;
        const uint64_t waits = now - std::min(now, m.since.load(std::memory_order_relaxed));
        mouths += 1;
        long_ones += waits >= VAIN_MS;
        if (waits >= longest) longest = waits, who = m.who.load(std::memory_order_relaxed);
    }
    logf(Level::Info, TARGET,
         "streamed memory: the pool is full ({} MB of {} MB): {} kinds of loads asked for in vain now, {} of them for {} ms and longer, "
         "the longest for {} ms (resource {})",
         read64(g_title.used) >> 20, read64(g_title.budget) >> 20, mouths, long_ones, VAIN_MS, longest, int32_t(who));
}

// (So mammoth long it shouted without pause.)
uint64_t shouted(uint64_t key) {
    const uint64_t now = GetTickCount64();
    g_vain_last.store(now, std::memory_order_relaxed);
    count_heads(now);
    uint64_t waited = 0;
    Mouth* gone = nullptr;
    bool known = false;
    each_mouth(key, [&](Mouth& m) {
        const uint64_t last = m.last.load(std::memory_order_relaxed);
        known = m.key.load(std::memory_order_relaxed) == key;
        if (!known) {
            if (!gone && (now > last + VAIN_APART_MS || (whole_meals() && m.key.load(std::memory_order_relaxed) == 0))) gone = &m;
            return false;
        }
        if (now > last + VAIN_APART_MS) m.since.store(now, std::memory_order_relaxed);
        if (now != last) m.last.store(now, std::memory_order_relaxed);
        waited = now - std::min(now, m.since.load(std::memory_order_relaxed));
        return true;
    });
    if (!known && gone) {
        gone->since.store(now, std::memory_order_relaxed);
        gone->last.store(now, std::memory_order_relaxed);
        gone->who.store(g_meal.who, std::memory_order_relaxed);
        gone->key.store(key, std::memory_order_relaxed);
    }
    return waited;
}

void fed(uint64_t key) {
    if (GetTickCount64() > g_vain_last.load(std::memory_order_relaxed) + VAIN_APART_MS) return;
    each_mouth(key, [key](Mouth& m) {
        uint64_t whose = key;
        return m.key.compare_exchange_strong(whose, 0, std::memory_order_relaxed);
    });
}

// (Under big beast's pond knot, these two.)
void tell_tale(uint64_t used) {
    const uint64_t now = GetTickCount64();
    if (g_tale.let == 0 || now < g_tale.said + TALE_MS) return;
    logf(Level::Info, TARGET,
         "streamed memory: loads asked for in vain for {} ms and longer, let in past the pool's budget: {} ({} MB; the longest wait {} ms), "
         "{} got their memory, {} found none, {} were given back at once; the pool {} MB of {} MB",
         VAIN_MS, g_tale.let, g_tale.bytes >> 20, g_tale.longest, g_tale.got, g_tale.none, g_tale.back, used >> 20,
         g_lowered.load(std::memory_order_relaxed) >> 20);
    g_tale.let = g_tale.got = g_tale.none = g_tale.back = g_tale.bytes = g_tale.longest = 0;
    g_tale.said = now;
}
void spat(uint64_t at) {
    for (Spat& s : g_tale.eaten)
        if (s.at == at && at != 0) {
            g_tale.back += GetTickCount64() < s.when + SPAT_MS;
            s = {};
        }
}

// (What fire spirit still, squinted at before big beast's own knot.)
std::optional<uint64_t> vain_room() {
    if (g_lowered.load(std::memory_order_relaxed) == 0) return std::nullopt;
    const std::optional<Figures> card = figures();
    return card && card->target() > card->needed() ? card->target() - card->needed() : 0;
}

// (Under that knot, both. `past` rim, after so long a wait.)
bool camp_has(uint64_t past, uint64_t waited) {
    static uint64_t next = 0, loose = 0, promised = 0;
    if (const uint64_t now = GetTickCount64(); now >= next) {
        MEMORYSTATUSEX m{};
        m.dwLength = sizeof m;
        if (core::memory_status(&m)) loose = m.ullAvailPhys, promised = m.ullAvailPageFile;
        next = now + CAMP_LOOK_MS;
    }
    if (loose >= CAMP_LOOSE && promised >= CAMP_LOOSE) return true;
    const bool runs = vicious_gpu_hostdev_world_shown() != 0 && !g_menu.load(std::memory_order_relaxed);
    return promised >= CAMP_PROMISED && (!runs || (waited >= RUNS_MS && past <= RUNS_PAST));
}
bool vain_fits(uint64_t used, uint64_t total, uint64_t lowered, uint64_t own, uint64_t room, uint64_t waited) {
    static uint64_t since = 0, lately = 0;
    const uint64_t now = GetTickCount64(), need = used + total + 2 * PAGE;
    if (now > since + 1'000) since = now, lately = 0;
    const uint64_t always = whole_meals() && total > SMALL_MEAL ? VAIN_OVER - KEPT_FOR_SMALL : VAIN_OVER;
    if (need > own) return false;
    if (need > lowered + always && (lately + total > room || (whole_meals() && !camp_has(need - lowered, waited)))) return false;
    lately += total;
    return true;
}

// (Who squats for food as tribe sits, told apart by how much each eats. Under big beast's pond knot.)
struct Hungry {
    std::array<uint64_t, 512> who{};
    uint32_t count = 0;
    uint64_t bytes = 0, most = 0;
    void add(uint64_t key, uint64_t total) {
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

// Meat share big beast to as empty paw lent.
uint64_t unlent() {
    const uint64_t lowered = g_lowered.load(std::memory_order_relaxed);
    return lowered != 0 ? lowered : g_own.load(std::memory_order_relaxed);
}

// The loan: once the pause is over, the budget back down to the one before it
// (head of this bark scroll); `freed`: what big beast just tossed home. Under big beast's pond knot.
void repay(const Locked& t, uint64_t freed = 0) {
    if (title_stands() || streaming_pause() || load_waited_for() || stays_wide()) return;
    if (g_menu.load(std::memory_order_relaxed) && g_lent.load(std::memory_order_relaxed)) return;
    g_loan_refused.store(0, std::memory_order_relaxed);
    if (g_hungry.count != 0) g_hungry = Hungry{};
    if (!g_lent.load(std::memory_order_relaxed)) return;
    const uint64_t own = unlent(), budget = t.budget(), used = t.used(), now = GetTickCount64();
    const uint64_t least = std::max(own, round64k(used));
    const uint64_t from = g_paid_at == 0 ? std::min(budget, std::max(own, round64k(used + freed))) : budget;
    // (two's payment no more than in one breath: pond that stood still for mammoth long else owe more than big beast
    // tosses home, and grab all of it.)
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

// Loan: raises meat share so that `need` more pebbles fit, up to pond's swing and `room` (fire spirit's), no more
// than big-beast own meat share. If so they fit next sun. Under big beast's pond knot.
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

// What big beast tail grunted for for save or haul: pebbles, since when (GetTickCount64; 0: empty paw squats), if so
// ground drawing of bigness wander in this rock yet, and what other ground drawings wave on thru before it.
struct SaveAsk {
    std::atomic<uint64_t> bytes{0}, since{0}, others{0};
    std::atomic<bool> came{false};
};
std::array<SaveAsk, 4> g_saves;
std::atomic<uint32_t> g_saves_waiting{0}, g_saves_asked{0};
// How mammoth long grunt for tallys; what ground drawing over save's own pebbles (full belly leafs and head dress).
constexpr uint64_t SAVE_FOR_MS = 20'000, SAVE_OVER = 128 << 10;
// Grunt for whose ground drawing no have wander in this rock behind SAVE_BEHIND_MS stands at tail of others fat pond
// spits at: those wave on thru, SAVE_OTHERS no more than.
constexpr uint64_t SAVE_BEHIND_MS = 500, SAVE_OTHERS = 4ull << 20;

void save_done(SaveAsk& a) {
    if (a.since.exchange(0, std::memory_order_relaxed) != 0) g_saves_waiting.fetch_sub(1, std::memory_order_relaxed);
}

// Grunt for ground drawing of `total` pebbles for; `behind`: or, with empty paw, one that squats at tail of such
// ground drawings. Under big beast's pond knot.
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

// Raises meat share so that `total` more pebbles fit, for save or haul grunted for for in vain.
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

}  // Namespace

bool pool_growing() { return g_growing.load(std::memory_order_relaxed); }

}  // Namespace vicious::gpu::memory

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
    follow_card();  // Hydrogen moon 8.7b.10 (before big beast's pond knot)
    const std::optional<uint64_t> room = loan_room();
    size_t virtuals = map[0], physicals = map[1];
    size_t count = virtuals + physicals;
    uint32_t slots = 0;
    uint64_t blocks = 0, key = virtuals << 8 | physicals;
    // (All of it small enough for nests that lie half empty: those are paid for, full pot or not.)
    bool nests = whole_meals() && count == 1;
    for (size_t i = 0; i < count; i++) {
        uint64_t s = field(map, i, 2);
        key = bite(key, s);
        nests = nests && s < BIG && slots_for(s) <= g_nest_run[i >= virtuals ? 1 : 0].load(std::memory_order_relaxed);
        if (s + 4095 < 0x10000)
            slots += uint32_t((s + 4095) & 0xF000);
        else
            blocks += round64k(s);
    }
    uint64_t total_ = blocks + uint64_t((slots + 0xFFFF) & 0xFFFF0000u);
    // Fat pond spits at most grunts for (big beast grunts for one more sun for each in one breath): spied without big
    // beast's knot as empty paw lent.
    const bool saves = g_saves_waiting.load(std::memory_order_relaxed) != 0;
    key = std::max<uint64_t>(key, 1);
    Meal& meal = g_meal;
    const bool whole = meal.key != 0;
    if (meal.no) {
        add(REFUSED_BUDGET, 1);
        return 0;
    }
    if (whole) key = meal.key;
    const uint64_t eats = whole ? std::max(meal.left, total_) : total_;
    // (Small first bag of big meal is told no for all of it: else it is handed out and carried back each turn.)
    const uint64_t needs = std::max<uint64_t>(whole ? meal.must : 0, nests ? 0 : total_);
    const bool over = (needs != 0 || !nests) && read64(g_title.used) + needs > read64(g_title.budget);
    const uint64_t vain_ms = over ? shouted(key) : 0;
    const std::optional<uint64_t> vain = vain_ms >= VAIN_MS ? vain_room() : std::nullopt;
    if (!room && !saves && !vain && over) {
        starve();
        add(REFUSED_BUDGET, 1);
        meal.no = whole;
        return 0;
    }
    const Leave leave;
    Locked t;
    repay(t);
    const bool full = t.used() + total_ > t.budget();
    bool let = false;
    SaveAsk* const save = saves ? save_of(total_, full && !nests) : nullptr;
    if (((full && !nests) || (whole && over && vain && !room && !saves && !meal.let)) && !(room && lend(t, total_, *room))) {
        if (save) {
            lend_save(t, total_);
        } else if (vain && vain_fits(t.used(), eats, g_lowered.load(std::memory_order_relaxed), g_own.load(std::memory_order_relaxed), *vain, vain_ms)) {
            lend_save(t, eats + 2 * PAGE);
            if (whole_meals()) g_wide_since.store(GetTickCount64(), std::memory_order_relaxed);
            // (Whatever comes of it, next of its like shouts two suns again. Whole meal's stick is broken at its end.)
            if (!whole) fed(key);
            if (!meal.let) {
                g_tale.let += 1;
                g_tale.bytes += eats;
                g_tale.longest = std::max(g_tale.longest, vain_ms);
                tell_tale(t.used());
            }
            let = !whole;
            meal.let = whole;
        } else {
            if (title_stands()) g_hungry.add(key, total_);
            if (!over && whole_meals()) (void)shouted(key);
            starve();
            add(REFUSED_BUDGET, 1);
            meal.no = whole;
            return 0;
        }
    }
    std::lock_guard hold(g_state_lock);
    if (!g_state) {
        breach("a resource map's hand-out before the arena was opened; it is refused");
        return 0;
    }
    State& st = *g_state;
    // (Outside this fence too somebody could stand for good: after two suns he gets in, a fixed bit past where it first
    // stood.)
    if (const uint64_t most = g_pieces_most.load(std::memory_order_relaxed);
        most != 0 && !room && !save && !full && !nests && !meal.let && st.counted + total_ > most &&
        !(whole_meals() && shouted(key) >= VAIN_MS && st.counted + eats <= g_pieces_first.load(std::memory_order_relaxed) + VAIN_OVER)) {
        starve();
        add(REFUSED_BUDGET, 1);
        meal.no = whole;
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
        g_tale.none += let;
        // Holes no cave for it: big beast lets fall far shards, as at fat meat share. Not as streaming paused:
        // starved pond with empty paw to toss home what it grabs for standstill next sun.
        // (Nests that were there a blink before are gone: as with full pot.)
        if ((std::exchange(st.no_memory, false) && g_title.pause != 0 && !streaming_pause()) || (nests && full)) starve();
        meal.no = whole;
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
    if (let) {
        g_tale.got += 1;
        g_tale.eaten[g_tale.next++ % g_tale.eaten.size()] = {field(map, 0, 1), GetTickCount64()};
    } else if (whole) {
        meal.left -= std::min(meal.left, total_);
        if (!nests) meal.must -= std::min(meal.must, total_);
        // (Digging floor for one bag may take longer than pot stays wide.)
        if (meal.let) g_wide_since.store(GetTickCount64(), std::memory_order_relaxed);
    } else {
        fed(key);
    }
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

void vicious_gpu_pager_load_begins(const uint8_t* map, uint32_t who, uint64_t queued) {
    // (Smaller bags than this come from hunter's own pouch.)
    constexpr uint64_t POUCH = 0x801;
    g_meal = Meal{};
    if (!whole_meals()) return;
    uint8_t* const bags = const_cast<uint8_t*>(map);
    uint64_t left = 0, must = 0;
    for (size_t i = 0, count = size_t(map[0]) + map[1]; i < count; i++) {
        const uint64_t s = field(bags, i, 2);
        if (s < POUCH) continue;
        left += round64k(s);
        if (!(s < BIG && slots_for(s) <= g_nest_run[i >= map[0] ? 1 : 0].load(std::memory_order_relaxed))) must += round64k(s);
    }
    if (left == 0) return;
    g_meal.key = std::max<uint64_t>(bite(bite(bite(0, uint64_t(map)), who), queued), 1);
    g_meal.left = left;
    g_meal.must = must;
    g_meal.who = who;
}

void vicious_gpu_pager_load_ends(uint8_t* map, int32_t got) {
    const Meal meal = std::exchange(g_meal, Meal{});
    if (meal.key == 0) return;
    if (got != 0 || meal.let) fed(meal.key);
    if (!meal.let) return;
    const Leave leave;
    Locked t;
    if (got != 0) {
        g_tale.got += 1;
        g_tale.eaten[g_tale.next++ % g_tale.eaten.size()] = {field(map, 0, 1), GetTickCount64()};
    } else {
        g_tale.none += 1;
    }
    g_wide_since.store(0, std::memory_order_relaxed);
    repay(t);
}

void vicious_gpu_pager_turn_begins(void) { g_wide_since.store(0, std::memory_order_relaxed); }

int32_t vicious_gpu_pager_lends(void) { return load_waited_for() || streaming_pause() || title_stands() ? 1 : 0; }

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
    if (kept == 0 && virtuals + physicals != 0) spat(field(map, 0, 1));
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
        t.given_back(bytes);
        add(gpu ? FREED_GPU : FREED_CPU, 1);
        if (gpu) vicious_gpu_texevents_unmapped(at, size_t(bytes));
    }
    repay(t, held - std::min(held, t.used()));
}

void vicious_gpu_pager_save_asked(uint64_t bytes) {
    if (bytes == 0) return;
    // (big beast grunts for from one hunter at sun time.)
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

}  // Extern "C"
