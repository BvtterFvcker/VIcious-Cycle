// What is done with the card's memory: the budget (the card's own memory less
// what other programs hold and 256 MB, or the launcher's video memory limit
// under it, VICIOUS_VIDEO_MEMORY_MB; the lower `--card-budget`), the one figure
// all of the layer goes by; the target under it heaps grow to, the line copies
// of title memory are placed on the card under, the classes the account's
// pools fall in for the log line.

#include <dxgi1_4.h>

#include <utility>

#include "core/pc.h"
#include "core/steps.h"
#include "core/text.h"
#include "gpu/memory/shared.h"
#include "bridge/gpumirror.h"

// Where frame generation's library is not linked (test_gpu links this
// library alone): no frames generated. Where it is (the game), the linker
// takes its own.
extern "C" uint32_t vicious_gpu_cardmem_generated_each_none(void) { return 0; }
#pragma comment(linker, "/alternatename:vicious_gpu_dlssfg_generated_each=vicious_gpu_cardmem_generated_each_none")

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::cardmem";
constexpr uint64_t MARGIN_LEAST = 256ull << 20;
constexpr uint64_t RESERVE_LEAST = 256ull << 20;
constexpr uint64_t RESERVE_MOST = 1ull << 30;
// A card with less than SMALL_CARD of its own
// memory keeps budget/32 (at least RESERVE_LEAST_SMALL) free near the target
// instead of budget/16 (at least RESERVE_LEAST).
constexpr uint64_t SMALL_CARD = 14ull << 30;
constexpr uint64_t RESERVE_LEAST_SMALL = 128ull << 20;
constexpr uint64_t SHARE_UNDER = 10ull << 30;
// Sharing by need: a placement of the alias pool shares on a
// discrete NVIDIA card of a budget from SHARE_UNDER to under
// SHARE_BY_NEED_UNDER when its members would take more than SHARE_OVER
// percent of the budget with memory of their own each (about a quarter of a
// 12 GB card's budget at native 4K, three tenths at 1440p). Above it a card
// has room for the pool either way.
constexpr uint64_t SHARE_BY_NEED_UNDER = 16ull << 30;
constexpr uint64_t SHARE_OVER = 25;
constexpr uint32_t MOST_TEXTURE_DROP = 2;

enum class Class : size_t { Cache = 0, Placeable, TitleDemand, Required };
const char* const CLASS_NAMES[4] = {"cache", "placeable", "the title's streaming", "required"};

Class class_of(Pool pool) {
    switch (pool) {
    case Pool::Streamed:
    case Pool::Geometry:
        return Class::TitleDemand;
    case Pool::Copies:
    case Pool::Bind:
        return Class::Placeable;
    default:
        return Class::Required;
    }
}

std::atomic<uint64_t> g_asked{0};
std::atomic<uint64_t> g_texture_drop{0};
std::atomic<uint64_t> g_placed_since{0};

// Whether the card has less than SMALL_CARD of its own memory, asked of the
// adapter once the device is made. Said once, when first known.
std::atomic<int32_t> g_small_card{-1};

// The card's own memory in bytes, asked of the adapter once the device is
// made; 0 while there is no device or the adapter does not say.
std::atomic<uint64_t> g_card_own{0};

uint64_t card_own() {
    const uint64_t known = g_card_own.load(std::memory_order_acquire);
    if (known != 0) return known;
    ID3D12Device* device = host_device();
    if (!device) return 0;
    uint64_t own = 0;
    IDXGIFactory4* factory = nullptr;
    IDXGIAdapter1* adapter = nullptr;
    DXGI_ADAPTER_DESC1 desc{};
    HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) hr = factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter));
    if (SUCCEEDED(hr) && SUCCEEDED(adapter->GetDesc1(&desc))) own = core::card_memory(desc.DedicatedVideoMemory);
    release(adapter);
    release(factory);
    if (own != 0) g_card_own.store(own, std::memory_order_release);
    return own;
}

}  // namespace

uint64_t card_own_bytes() { return card_own(); }

// The kept textures' bytes as last told (vicious_gpu_cardmem_kept).
static std::atomic<uint64_t> g_kept{0};

namespace {

bool small_card() {
    const int32_t known = g_small_card.load(std::memory_order_acquire);
    if (known >= 0) return known == 1;
    ID3D12Device* device = host_device();
    if (!device) return false;
    const uint64_t own = card_own();
    const bool is_small = own > 0 && own < SMALL_CARD;
    int32_t unknown = -1;
    if (g_small_card.compare_exchange_strong(unknown, is_small ? 1 : 0, std::memory_order_acq_rel))
        logf(Level::Info, TARGET,
             "card memory: {} MB of the card's own; the texture heaps' reserve near the target is {}", own >> 20,
             is_small ? "budget/32, at least 128 MB" : "budget/16, at least 256 MB");
    return is_small;
}

constexpr size_t LOOKS = 0, LOOKS_OVER = 1, KEPT_DROPPED = 2, KEPT_DROPPED_BYTES = 3, PAST_TARGET = 4, OWN_HEAP = 5,
                 PLACED = 6, PLACED_SMALL = 7, PLACED_SMALL_SAVED = 8, COUNTS = 9;
std::atomic<uint64_t> g_count[COUNTS];

void add(size_t what, uint64_t n) { g_count[what].fetch_add(n, std::memory_order_relaxed); }

uint64_t mb(uint64_t b) { return b >> 20; }

// VICIOUS_VIDEO_MEMORY_MB (the launcher's pick): the budget the layer goes
// by in place of the system's, up or down, in bytes; 0 when unset. `auto`
// (WINDOWS_FIGURE): Windows' own figure for the game at the first look. A
// value that is no number of MB is said once and left unused.
constexpr uint64_t WINDOWS_FIGURE = UINT64_MAX;
uint64_t video_memory_limit() {
    static const uint64_t limit = [] {
        const std::string v = core::trimmed_lower(env("VICIOUS_VIDEO_MEMORY_MB"));
        if (v.empty()) return uint64_t(0);
        if (v == "auto") return WINDOWS_FIGURE;
        uint64_t mb = 0;
        bool number = v.size() <= 7;
        for (const char c : v) {
            if (c < '0' || c > '9') {
                number = false;
                break;
            }
            mb = mb * 10 + uint64_t(c - '0');
        }
        if (!number || mb == 0) {
            logf(Level::Warn, TARGET, "card memory: VICIOUS_VIDEO_MEMORY_MB={} is not a number of MB; the card's own memory less 256 MB holds",
                 v);
            return uint64_t(0);
        }
        return mb << 20;
    }();
    return limit;
}

// Room the limit leaves below the card's own memory.
constexpr uint64_t LIMIT_BELOW_OWN = 256ull << 20;

// The budget from the card's own memory, the limit and `--card-budget`
// (`asked`, 0 none): the limit, never past what the card has for us, its own
// memory less what other programs hold (cardreal.cpp) and LIMIT_BELOW_OWN;
// with no limit, that. Windows' figure (`system`) stands only while the card's
// own memory is unknown. `--card-budget` lowers either. Said once, at the
// first look.
uint64_t budget_of(uint64_t system, uint64_t asked) {
    uint64_t budget = system;
    const uint64_t own = card_own();
    // (Others at most half the card: a figure past that is no reason to starve.)
    const uint64_t below = LIMIT_BELOW_OWN + std::min(card_real().others, own / 2);
    const uint64_t most = own > below ? own - below : 0;
    // Windows' figure as the limit: the first one seen, kept for the run.
    static const uint64_t first_system = system;
    const uint64_t picked = video_memory_limit();
    const bool windows = picked == WINDOWS_FIGURE;
    const uint64_t limit = windows ? first_system : picked;
    if (limit != 0) budget = most != 0 ? std::min(limit, most) : limit;
    else if (most != 0) budget = most;
    static std::once_flag said;
    std::call_once(said, [&] {
        if (limit != 0)
            logf(Level::Info, TARGET,
                 "card memory: video memory limit {} MB (VICIOUS_VIDEO_MEMORY_MB, the launcher's pick{}){}: the budget is "
                 "{} MB (Windows says {} MB); the card has {} MB of its own",
                 limit >> 20, windows ? ": Windows' figure" : "",
                 most != 0 && limit > most ? ", past the card's own less 256 MB" : "", budget >> 20,
                 system >> 20, own >> 20);
        else
            logf(Level::Info, TARGET,
                 "card memory: no video memory limit set: the budget is the card's own {} MB less 256 MB, {} MB "
                 "(Windows says {} MB)",
                 own >> 20, budget >> 20, system >> 20);
    });
    return asked == 0 ? budget : std::min(budget, asked);
}

// What the budget is, for the lines.
const char* budget_source(const Figures& f) {
    if (g_asked.load(std::memory_order_relaxed) != 0 && f.budget == g_asked.load(std::memory_order_relaxed))
        return " (--card-budget)";
    if (video_memory_limit() != 0) return " (the launcher's limit)";
    return "";
}

// The last look at the card. Each presented frame looks once (pressure_tick);
// in between, and by every other asker, the last look is answered with, until
// it is HELD_MS old. The system takes 12 us to answer and now and then ten
// times that, so one thread asks it, with no lock held, and nobody waits for
// it: meanwhile the others are given the look before.
constexpr uint64_t HELD_MS = 50;

struct Look {
    uint64_t frame = 0;
    uint64_t at = 0;  // GetTickCount64; 0: never looked
    std::optional<Figures> figures;
    uint64_t heaps = 0;
};
std::mutex g_look_lock;
Look g_look;
bool g_looking = false;

// The system's budget for the card taken at once when it rises or when the card's use is at or past it (a
// real overrun); a lower budget otherwise only after it has stayed lower for
// 3 s, then by at most 512 MB a second, down to the highest it showed in
// that time. Short dips (another program's moment, a mode change) no longer
// make the textures' budget drop and the streaming shed what it had.
// Called by `look`, one thread at a time.
uint64_t steady_budget(uint64_t system, uint64_t used) {
    using clock = std::chrono::steady_clock;
    constexpr uint64_t STEP = uint64_t(512) << 20;
    static uint64_t effective = 0;
    static std::optional<std::pair<clock::time_point, uint64_t>> next;
    static std::optional<clock::time_point> last;
    const auto now = clock::now();
    if (last && now - *last > std::chrono::milliseconds(1500)) next.reset();
    last = now;
    // Behind another window the figure drops to next to nothing: what it was
    // holds, or the textures would be thinned for a glance at the desktop.
    // (What another program takes of the card comes off the budget all the same.)
    if (effective != 0 && system < effective && !game_in_front()) {
        next.reset();
        return effective;
    }
    if (effective == 0 || system >= effective || used >= system) {
        // Water line go down drip drip: one shout per big fall, no shout per drip.
        constexpr uint64_t APART = uint64_t(64) << 20;
        static uint64_t shouted = 0;
        if (system >= shouted + APART) shouted = system;
        if (effective != 0 && system < effective && system + APART <= shouted) {
            shouted = system;
            logf(Level::Info, TARGET, "card memory: budget lowered at once to {} MB (in use {} MB: a real overrun)",
                 system >> 20, used >> 20);
        }
        effective = system;
        next.reset();
        return effective;
    }
    if (!next) next = std::pair{now + std::chrono::seconds(3), system};
    next->second = std::max(next->second, system);
    if (now >= next->first) {
        effective = std::max(next->second, effective - std::min(effective, STEP));
        logf(Level::Info, TARGET, "card memory: budget lowered to {} MB after 3 s lower (the system's {} MB)",
             effective >> 20, system >> 20);
        if (effective > system)
            next = std::pair{now + std::chrono::seconds(1), system};
        else
            next.reset();
    }
    return effective;
}

// What Windows is short of an eighth of the memory it has to give (RAM and
// page files), 4 GB at least: the card's memory takes of that too, and with
// none left every allocation of the process fails.
uint64_t commit_short() {
    MEMORYSTATUSEX m{.dwLength = sizeof m};
    if (!core::memory_status(&m)) return 0;
    const uint64_t wanted = std::max<uint64_t>(uint64_t(4) << 30, m.ullTotalPageFile / 8);
    return m.ullAvailPageFile < wanted ? wanted - m.ullAvailPageFile : 0;
}

std::pair<std::optional<Figures>, uint64_t> look(bool new_frame = false) {
    const uint64_t frame = frame_now(), now = GetTickCount64();
    std::unique_lock hold(g_look_lock);
    const bool first = g_look.at == 0;
    if (!first) {
        const bool due = now - g_look.at >= HELD_MS || (new_frame && g_look.frame != frame);
        if (!due || g_looking) return {g_look.figures, g_look.heaps};
        g_looking = true;
        hold.unlock();
    }
    // (The very first look is made under the lock: nobody has one to be given.)
    Look l;
    l.frame = frame;
    l.at = std::max<uint64_t>(now, 1);
    uint64_t v[4];
    if (vicious_gpu_video_memory(v)) {
        Figures f;
        f.system = steady_budget(v[0] - std::min(commit_short(), v[0] / 4), v[1]);
        f.budget = budget_of(f.system, g_asked.load(std::memory_order_relaxed));
        f.used = v[1];
        f.on_card = card_real().ours;
        uint64_t free = 0, room = 0;
        if (texheap_room(free, room)) f.spare = room + g_kept.load(std::memory_order_relaxed);
        f.leaving = vicious_gpu_host_textures_leaving();
        // (No budget is no figure: nothing is bounded by it.)
        if (f.budget != 0) l.figures = f;
    }
    uint64_t heaps = 0, taken = 0;
    l.heaps = texheap_bytes(heaps, taken) ? heaps : 0;
    add(LOOKS, 1);
    if (l.figures && l.figures->used > l.figures->target()) add(LOOKS_OVER, 1);
    if (!first) hold.lock();
    g_look = l;
    g_looking = false;
    g_placed_since.store(0, std::memory_order_relaxed);
    hold.unlock();
    if (l.figures) vicious_gpu_place_looked(l.figures->budget, l.figures->used);
    return {l.figures, l.heaps};
}

// 0 auto, 1 on, 2 off, 3 report, 4 verify, 5 textures, 6 buffers.
int32_t alias_mode() {
    static const int32_t mode = [] {
        std::string v = env("VICIOUS_ALIAS_SHARE");
        int32_t m = v == "1"          ? 1
                    : v == "0"        ? 2
                    : v == "report"   ? 3
                    : v == "verify"   ? 4
                    : v == "textures" ? 5
                    : v == "buffers"  ? 6
                                      : 0;
        static const char* const NAMES[7] = {"Auto", "On", "Off", "Report", "Verify", "Textures", "Buffers"};
        if (m >= 3) {
            const char* what = m == 3 ? "report: nothing shared, the layout made without heaps and counted by class"
                               : m == 4 ? "verify: nothing shared, every page-sharing pair checked against the title's barriers"
                               : m == 5 ? "textures: textures' host copies shared, buffers on their own; the pairs checked"
                                        : "buffers: buffers' host copies shared, every texture with memory of its own (no "
                                          "texture takes another's texels at its edge; more of the card's memory)";
            logf(Level::Info, TARGET,
                 "alias pool (VICIOUS_ALIAS_SHARE): {}; a line every 20 s once a layout is made mode={}", what, NAMES[m]);
        }
        return m;
    }();
    return mode;
}

}  // namespace

// The most the textures'
// line (target) is lowered by for copies of title buffers. Those copies' line
// (placeline) lies a little over the textures', which fill the card up to
// theirs once the world is loaded: a big title buffer copied after that is
// refused the card (vicious_gpu_cardmem_copy_refused) and stays in the PC's
// memory, its reads going over the bus. The room follows what is refused: the
// most bytes refused within one second of the last COPY_ROOM_HOLD_S, none
// where nothing was. So textures give way only while buffers ask, and no card
// memory stands empty for them.
constexpr uint64_t COPY_ROOM_MOST = 512ull << 20;

// The bytes refused in each of the last seconds, a slot a second.
constexpr uint64_t COPY_ROOM_HOLD_S = 10;
struct CopyRefusals {
    std::mutex lock;
    std::array<std::pair<uint64_t, uint64_t>, COPY_ROOM_HOLD_S> seconds{};  // which second (from 1), its bytes
};
static CopyRefusals g_copy_refusals;
static std::atomic<uint64_t> g_copy_refused_last{0};  // the second of the last refusal, 0 for none yet

static uint64_t steady_second() {
    return uint64_t(std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count()) +
           1;
}

// A copy of `bytes` was refused the card's memory.
static void copy_refused(uint64_t bytes) {
    const uint64_t now = steady_second();
    uint64_t sum = 0;
    {
        std::lock_guard g(g_copy_refusals.lock);
        auto& [second, held] = g_copy_refusals.seconds[now % COPY_ROOM_HOLD_S];
        if (second != now) {
            second = now;
            held = 0;
        }
        held += bytes;
        sum = held;
    }
    const uint64_t last = g_copy_refused_last.exchange(now, std::memory_order_relaxed);
    static std::atomic<uint32_t> said{0};
    if ((last == 0 || now - last >= COPY_ROOM_HOLD_S) && said.fetch_add(1, std::memory_order_relaxed) < 20)
        logf(Level::Info, TARGET,
             "card memory: a copy of a title buffer refused the card ({} MB); the textures make room (at most {} MB) "
             "until none is refused for {} s",
             sum >> 20, COPY_ROOM_MOST >> 20, COPY_ROOM_HOLD_S);
}

static uint64_t copy_room() {
    const uint64_t last = g_copy_refused_last.load(std::memory_order_relaxed);
    if (last == 0) return 0;
    const uint64_t now = steady_second();
    if (now - last >= COPY_ROOM_HOLD_S) return 0;
    uint64_t room = 0;
    std::lock_guard g(g_copy_refusals.lock);
    for (const auto& [second, held] : g_copy_refusals.seconds)
        if (second != 0 && now - second < COPY_ROOM_HOLD_S) room = std::max(room, held);
    return std::min(room, COPY_ROOM_MOST);
}

// The margin under a limit the player picked is less by what Windows' figure
// leaves over that limit, never under MARGIN_LEAST: a peak past it is still far
// from where Windows pages.
uint64_t Figures::margin() const {
    const uint64_t whole = budget / 16;
    const uint64_t over = system > budget ? system - budget : 0;
    return std::max(whole > over ? whole - over : 0, MARGIN_LEAST);
}
uint64_t Figures::target() const {
    const uint64_t under = margin() + copy_room() + (card_real().spilled != 0 ? reserve() : 0);
    return budget > under ? budget - under : 0;
}

uint64_t Figures::reserve() const {
    if (small_card()) return std::clamp(budget / 32, RESERVE_LEAST_SMALL, RESERVE_MOST);
    return std::clamp(budget / 16, RESERVE_LEAST, RESERVE_MOST);
}

std::optional<Figures> figures() { return look().first; }

bool game_in_front() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

// Whether `bytes` more of heaps stay under a line of the card's figures.
static bool fits_under(uint64_t bytes, uint64_t (Figures::*line)() const) {
    auto [f, at_look] = look();
    if (!f) return true;
    uint64_t heaps = 0, taken = 0;
    uint64_t grown = texheap_bytes(heaps, taken) && heaps > at_look ? heaps - at_look : 0;
    // (With the copies placed since that look: they take the same room.)
    return f->used + grown + g_placed_since.load(std::memory_order_relaxed) + bytes <= (*f.*line)();
}

bool may_grow(uint64_t bytes) { return fits_under(bytes, &Figures::target); }
bool may_keep_ready(uint64_t bytes) { return fits_under(bytes, &Figures::full); }

std::string card_line(const vicious_gpu_account& a, uint64_t kept) {
    uint64_t c[COUNTS];
    for (size_t i = 0; i < COUNTS; i++) c[i] = g_count[i].exchange(0, std::memory_order_relaxed);
    auto f = figures();
    if (!f) return "; the card's budget: the system reports no figures, so nothing is bounded";
    uint64_t by[4] = {};
    for (auto [pool, bytes] : largest(a, Place::Card)) by[size_t(class_of(pool))] += bytes;
    kept = std::min(kept, by[size_t(Class::TitleDemand)]);
    by[size_t(Class::TitleDemand)] -= kept;
    by[size_t(Class::Cache)] += kept + a.free[size_t(Place::Card)];
    uint64_t named = by[0] + by[1] + by[2] + by[3];
    by[size_t(Class::Required)] += f->used > named ? f->used - named : 0;
    std::string classes;
    for (size_t i = 0; i < 4; i++) {
        if (i) classes += ", ";
        classes += std::format("{} {}", CLASS_NAMES[i], mb(by[i]));
    }
    std::string heaps;
    uint64_t blocks = 0, pooled = 0, all = 0;
    uint64_t spare = 0, room = 0;
    if (texheap_blocks(blocks, pooled, all) && texheap_room(spare, room))
        heaps = std::format("; the streamed textures' heaps: {} of {} MB, {} MB in heaps of one texture, {} MB free "
                            "(the trim counts {} MB as room)",
                            blocks, mb(texheap_block()), mb(all > pooled ? all - pooled : 0), mb(spare), mb(room));
    uint64_t target = f->target();
    return std::format(
        "; the card's budget: target {} of a budget of {}{}, the use {} it by {} ({} of ours really on the card, {} held "
        "by other programs); by class: {} (what no pool names is "
        "with the required){}; since the last line: {} of {} looks over the target, {} kept textures dropped for it ({} "
        "MB), {} textures placed in a heap made past it, {} given a heap of their own; of {} streamed textures placed "
        "{} tightly, {} MB less than on 64 KiB",
        mb(target), mb(f->budget), budget_source(*f), f->used > target ? "over" : "under",
        mb(f->used > target ? f->used - target : target - f->used), mb(f->on_card), mb(card_real().others), classes, heaps, c[LOOKS_OVER], c[LOOKS],
        c[KEPT_DROPPED], mb(c[KEPT_DROPPED_BYTES]), c[PAST_TARGET], c[OWN_HEAP], c[PLACED], c[PLACED_SMALL],
        mb(c[PLACED_SMALL_SAVED]));
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

void vicious_gpu_cardmem_ask(uint64_t budget) {
    g_asked.store(budget, std::memory_order_relaxed);
    if (budget)
        logf(Level::Info, TARGET, "card memory: budget {} MB (--card-budget); the lower of it and the system's holds",
             budget >> 20);
}

int32_t vicious_gpu_cardmem_figures(vicious_gpu_figures* out) {
    auto f = figures();
    if (!f) return 0;
    *out = {f->budget, f->system, f->used, f->full(), f->on_card};
    return 1;
}

uint64_t vicious_gpu_cardmem_own(void) { return card_own(); }

uint64_t vicious_gpu_cardmem_target(const vicious_gpu_figures* f) { return Figures{f->budget, f->system, f->used}.target(); }
uint64_t vicious_gpu_cardmem_reserve(const vicious_gpu_figures* f) {
    return Figures{f->budget, f->system, f->used}.reserve();
}

int32_t vicious_gpu_cardmem_full(const vicious_gpu_figures* f) {
    return f->used > f->full || card_real().spilled != 0 ? 1 : 0;
}

void vicious_gpu_cardmem_ask_texture_drop(uint32_t levels) {
    levels = std::min(levels, MOST_TEXTURE_DROP);
    if (g_texture_drop.exchange(levels, std::memory_order_relaxed) != levels)
        logf(Level::Info, TARGET, "card memory: streamed textures {} levels below the title's choice", levels);
}

// ---- the streaming pressure ----
//
// How far the streamed textures are thinned below the title's choice, by
// distance (the hook on the title's choice of bands moves the far ones
// nearer), so the title's streamed pool and the card hold
// what is near and needed now. The title's streaming is sized for a
// console's memory: on a small card its pool fills, and the title retries
// the loads refused at the pool's budget without end, each under its pager's
// lock, the refused models (roads, faces) left out meanwhile. Thinning far
// textures gives that room to what is near, which the title then streams by
// its own jobs.
//
// Stepped once a presented frame: up one level after RAISE_FRAMES frames in
// a row with refusals or the card's use past its target (RAISE_FRAMES_FULL
// where what is needed does not fit the card, and to SPILL_LEAST at once where
// memory of ours was moved off it). The title gives textures back over
// seconds, so the card's use alone raises it again only after SETTLE_FRAMES:
// what the last level gives back is seen first. It goes down one after a
// calm of LOWER_BEATS sixtieths of a second without refusals while the level is over what
// the card's figures ask for (`floor`: none under the target). A full pool
// does not hold the level: a pool that takes what it is asked has room for
// one step, and one that then refuses raises it again. The calm asked for
// doubles when a lowering is undone inside its window (BOUNCE_BEATS, twice
// that from level 3 or 4), once for a lowering and up to MOST_BOUNCES
// doublings, and halves for every whole window a lowering holds, at any level.
// The card's use alone, past its target or past Windows' budget, raises it to
// CARD_OVER_MOST and holds there, so near textures stay sharp: of that use the
// heaps' free room and the kept textures are given back without thinning.
// Where what is needed does not fit, or Windows has moved memory of ours out
// (hitches of seconds), it goes on to MOST_PRESSURE. A card with room stays at
// 0, where nothing changes.

namespace {

constexpr uint32_t MOST_PRESSURE = 4;
constexpr uint32_t CARD_OVER_MOST = 2;
constexpr uint32_t RAISE_FRAMES = 8, RAISE_FRAMES_FULL = 2;
constexpr uint32_t SETTLE_FRAMES = 60;
constexpr uint32_t SPILL_LEAST = 3;
// The calm and the windows go by the clock, in sixtieths of a second: a game at
// 30 frames gets its detail back as soon as one at 60.
constexpr uint32_t LOWER_BEATS = 450;
// With ROOMY free under the target and the title's pool under 90 %.
constexpr uint32_t LOWER_BEATS_ROOMY = 150;
constexpr uint64_t ROOMY = 256ull << 20;
// (By sun stick ten breaths, as many as who counts sunrises had at 30 of them. Before: half of it below height 3.)
uint32_t bounce_beats() {
    static const uint32_t beats = vicious::core::step_on("C2") ? 600 : 300;
    return beats;
}
uint32_t bounce_beats_high() { return vicious::core::step_on("C2") ? bounce_beats() : 2 * bounce_beats(); }
// (Height goes up one at a time, a breath apart: big beast needs that long to toss home what height before let go. Before:
// each eight sunrises, and three at once when Holes took cave of ours. Fire spirit truly fat still goes quick.)
bool one_by_one() {
    static const bool on = vicious::core::step_on("C1");
    return on;
}
// One sunrise's most (tenth of two): stall no calm.
constexpr uint32_t BEATS_MOST = 6;
constexpr uint32_t MOST_BOUNCES = 3;
constexpr uint64_t PRESSURE_SUMMARY_FRAMES = 900;

struct PressureSample {
    uint64_t refused;
    bool card_known;
    bool card_over;
    bool card_over_budget;
    bool roomy;
    // What is needed is past where the card is full; memory was moved off it.
    bool full;
    bool spilled;
};

struct Pressure {
    // `since_lower`: sixtieths since tail lowering (UINT32_MAX: empty paw, or it counted as undone); `window`: how
    // mammoth long that one tallys as undone by raise.
    uint32_t level = 0, hot = 0, calm = 0, bounces = 0, since_lower = UINT32_MAX, window = 600;
    // Sixtieths since tail raise, up to SETTLE_FRAMES.
    uint32_t since_raise = SETTLE_FRAMES;

    // `beats`: the sixtieths of a second since the step before, 1 at least.
    std::optional<uint32_t> step(const PressureSample& s, uint32_t beats) {
        if (since_lower != UINT32_MAX) {
            const uint32_t windows = since_lower / window;
            since_lower += beats;
            if (since_lower / window != windows && bounces > 0) bounces--;
        }
        since_raise = std::min(since_raise + (one_by_one() ? beats : 1), SETTLE_FRAMES);
        const bool at_once = one_by_one() ? s.full : s.refused > 0 || s.spilled;
        const uint32_t card_cap = s.full || (s.spilled && !one_by_one()) ? MOST_PRESSURE : CARD_OVER_MOST;
        const bool card_pressed = (s.card_over || s.card_over_budget) && level < card_cap;
        if (s.refused > 0 || card_pressed) {
            calm = 0;
            hot++;
            if (hot >= (s.full || s.spilled ? RAISE_FRAMES_FULL : RAISE_FRAMES) && level < MOST_PRESSURE &&
                (at_once || since_raise >= SETTLE_FRAMES)) {
                hot = since_raise = 0;
                if (since_lower <= window) bounces = std::min(bounces + 1, MOST_BOUNCES);
                since_lower = UINT32_MAX;
                level = s.spilled && !one_by_one() ? std::max(level + 1, SPILL_LEAST) : level + 1;
                return level;
            }
            return std::nullopt;
        }
        hot = 0;
        // What the card's figures ask for by themselves (none known: the level holds).
        const uint32_t floor = !s.card_known                       ? MOST_PRESSURE
                               : s.card_over || s.card_over_budget ? card_cap
                                                                   : 0;
        if (level <= floor) {
            calm = 0;
            return std::nullopt;
        }
        calm += beats;
        if (calm >= ((s.roomy ? LOWER_BEATS_ROOMY : LOWER_BEATS) << bounces)) {
            calm = 0;
            window = level >= 3 ? bounce_beats_high() : bounce_beats();
            level--;
            since_lower = 0;
            return level;
        }
        return std::nullopt;
    }
};

// clock on wall counts, not flipbook. slow flip, same wait. every page one at
// least; page too early borrows from the next (two at most), or sixty runs fast
// (Now by sun stick alone: leaf in same sixtieth is none, at 120 leafs too.)
uint32_t beats_to(uint64_t now, uint64_t& then) {
    static const bool stick = vicious::core::step_on("C2");
    if (stick) {
        if (then == 0) then = now;
        return now <= then ? 0 : uint32_t(std::min<uint64_t>(now - std::exchange(then, now), BEATS_MOST));
    }
    if (then == 0 || now <= then) {
        then = then == 0 ? now : std::min(then + 1, now + 2);
        return 1;
    }
    return uint32_t(std::min<uint64_t>(now - std::exchange(then, now), BEATS_MOST));
}

std::atomic<uint32_t> g_pressure_level{0};
std::mutex g_pressure_lock;
Pressure g_pressure;
uint64_t g_pressure_beat = 0;

// (under g_pressure_lock)
uint32_t pressure_beats() {
    const auto since = std::chrono::steady_clock::now().time_since_epoch();
    const uint64_t us = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(since).count());
    return beats_to(us * 60 / 1'000'000, g_pressure_beat);
}
uint64_t g_pressure_seen = 0, g_pressure_frames = 0, g_pressure_refusing = 0;

// ---- the step-down ladder ----
//
// A level
// from 0 (nothing given up) to LADDER_TOP, from the card's use against its
// budget, looked at each frame: past the ceiling (the budget less half
// the target's margin) it
// climbs a step, again only after LADDER_CLIMB_MS, so one frame's peak cannot
// run it to the top; it comes down a step after LADDER_CALM_MS in a row under
// the leave line (the budget less three quarters
// of that margin), and holds between the two
// lines. Both lie over the textures' line (Figures::target, the budget less a
// 16th), which the streamed textures fill the card to and hold it at: a line
// under it would be passed for good once the world is loaded. The first
// step goes by the card's whole use, the two that thin textures by what is
// needed (Figures::needed): free room in the heaps is no reason to thin. The
// steps, each kept while the level is at or past it:
// 1. textures made ahead paused (resource/texahead.cpp);
// 2. far streamed textures thinned at least to the pressure's level 2;
// 3. thinned to its last level.
// Kept and parked textures are not on it: their own trim gives back what the
// use is past the textures' line by, each frame (mips/kept.cpp).
// Never on it: the render size, the upscaler and its mode, frame generation,
// and the title's settings (shadows, ray tracing), which are the player's.
constexpr uint64_t LADDER_CLIMB_MS = 1000, LADDER_CALM_MS = 5000;
constexpr uint32_t LADDER_TOP = 3;
uint64_t ladder_ceiling(const Figures& f) { return f.budget - std::min(f.budget, f.margin() / 2); }
uint64_t ladder_leave(const Figures& f) { return f.budget - std::min(f.budget, f.margin() / 4 * 3); }
std::atomic<uint32_t> g_ladder{0};
struct LadderState {
    uint64_t climbed_ms = 0;
    uint64_t calm_since_ms = 0;
    bool calm = false;
    uint64_t changes = 0;
    uint64_t looked_ms = 0;
};
LadderState g_ladder_state;
std::mutex g_ladder_lock;

const char* ladder_step_name(uint32_t level) {
    switch (level) {
    case 0: return "nothing given up";
    case 1: return "textures made ahead paused";
    case 2: return "far streamed textures thinned to level 2";
    default: return "far streamed textures thinned to the last level";
    }
}

void ladder_tick() {
    const std::optional<Figures> card = figures();
    if (!card || card->budget == 0) return;
    std::unique_lock g(g_ladder_lock, std::try_to_lock);
    if (!g.owns_lock()) return;
    LadderState& l = g_ladder_state;
    const uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::steady_clock::now().time_since_epoch())
                                      .count());
    // (Tribe that stood still is not calm: that long is taken off. And on top step, that thins most, between two scratches
    // is good enough after twice wait, else it stands there for good.)
    static const bool by_stick = vicious::core::step_on("C2");
    constexpr uint64_t LOOK_APART_MS = 100;
    if (const uint64_t before = std::exchange(l.looked_ms, now); by_stick && before != 0 && now - before > LOOK_APART_MS)
        l.calm_since_ms += now - before - LOOK_APART_MS;
    const uint64_t ceiling = ladder_ceiling(*card);
    const uint64_t leave = ladder_leave(*card);
    const uint32_t level = g_ladder.load(std::memory_order_relaxed);
    uint32_t to = level;
    // The use the next step up goes by, and the one the step stood on does.
    const uint64_t climb = level >= 1 ? card->pressing() : card->used;
    const uint64_t stand = level >= 2 ? card->pressing() : card->used;
    if (climb > ceiling) {
        l.calm = false;
        if (level < LADDER_TOP && (l.climbed_ms == 0 || now - l.climbed_ms >= LADDER_CLIMB_MS)) {
            to = level + 1;
            l.climbed_ms = now;
        }
    } else if (stand < leave || (by_stick && level == LADDER_TOP)) {
        if (!l.calm) {
            l.calm = true;
            l.calm_since_ms = now;
        }
        if (level > 0 && now - l.calm_since_ms >= (stand < leave ? LADDER_CALM_MS : 2 * LADDER_CALM_MS)) {
            to = level - 1;
            l.calm_since_ms = now;
        }
    } else {
        l.calm = false;
    }
    if (to == level) return;
    g_ladder.store(to, std::memory_order_relaxed);
    l.changes += 1;
    logf(Level::Info, TARGET,
         "card memory: the step-down ladder {} to {} of {} ({}); the card {} MB used, {} MB needed, {} MB leaving, ceiling {} MB, "
         "leave line {} MB, budget {} MB (change {} of the run)",
         to > level ? "up" : "down", to, LADDER_TOP, ladder_step_name(to), card->used >> 20,
         card->needed() >> 20, card->leaving >> 20, ceiling >> 20, leave >> 20, card->budget >> 20, l.changes);
}

}  // namespace

uint32_t vicious_gpu_cardmem_ladder_level(void) { return g_ladder.load(std::memory_order_relaxed); }

void vicious_gpu_cardmem_kept(uint64_t bytes) { g_kept.store(bytes, std::memory_order_relaxed); }

uint32_t vicious_gpu_cardmem_band_level(uint32_t* drop) {
    *drop = uint32_t(g_texture_drop.load(std::memory_order_relaxed));
    const uint32_t ladder = g_ladder.load(std::memory_order_relaxed);
    const uint32_t least = ladder >= 3 ? MOST_PRESSURE : ladder >= 2 ? 2u : 0u;
    return std::max(g_pressure_level.load(std::memory_order_relaxed), least);
}

#ifdef VICIOUS_DIAGNOSTICS
namespace {
// The card's worst since the last summary line: frames past the target and
// past where it is full, and the least room.
struct Worst {
    uint32_t past_target = 0, past_full = 0;
    int64_t least_room = INT64_MAX;
} g_worst;
}  // namespace
#endif
void vicious_gpu_cardmem_pressure_tick(void) {
    look(true);
    ladder_tick();
    uint64_t sample[5] = {};
    if (vicious_gpu_pager_pressure_sample(sample) == 0) return;
    std::unique_lock g(g_pressure_lock, std::try_to_lock);
    if (!g.owns_lock()) return;
    uint64_t refused = sample[0] - std::min(sample[0], g_pressure_seen);
    g_pressure_seen = sample[0];
    if (refused != 0) g_pressure_refusing++;
    if (pool_growing()) refused = 0;
    const uint64_t used = sample[1], budget = sample[2];
    const std::optional<Figures> card = figures();
    const CardReal real = card_real();
    // (Short for blink: mark sinks by what is held back for it, and that alone made cave look over.)
    const uint64_t kept_back = card && one_by_one() && real.spilled != 0 && !real.short_long ? card->reserve() : 0;
    const bool card_over = card && card->pressing() > card->target() + kept_back;
    const bool roomy = card && card->needed() <= card->target() && card->target() - card->needed() >= ROOMY && used < budget / 100 * 90;
    // Past where fire spirit fat, Holes leafs cave into sky law cave and sunrises stall for hundreds of blinks.
    // (What stands loose and what is hoarded goes first, that takes breaths: just what is truly needed over brim is over at
    // once, all together after five of them.)
    static uint64_t brim_since = 0;
    const uint64_t ms = GetTickCount64();
    const bool brim = card && card->used > card->full();
    if (!brim) brim_since = 0;
    else if (brim_since == 0) brim_since = ms;
    const bool spilled = one_by_one() ? real.short_long : real.spilled != 0;
    const bool card_over_budget =
        spilled || (one_by_one() ? card && (card->pressing() > card->full() || (brim && ms - brim_since >= 5'000)) : brim);
#ifdef VICIOUS_DIAGNOSTICS
    if (card) {
        g_worst.past_target += card_over;
        g_worst.past_full += card_over_budget;
        g_worst.least_room = std::min(g_worst.least_room, int64_t(card->full()) - int64_t(card->used));
    }
    if (g_pressure_frames % PRESSURE_SUMMARY_FRAMES == PRESSURE_SUMMARY_FRAMES - 1) {
        const Worst w = std::exchange(g_worst, {});
        if (w.least_room != INT64_MAX)
            logf(Level::Info, TARGET, "card memory's worst of the last {} frames: past the target in {}, past where it is full in {}, least room {} MB",
                 PRESSURE_SUMMARY_FRAMES, w.past_target, w.past_full, w.least_room / (1 << 20));
    }
#endif
    if (++g_pressure_frames % PRESSURE_SUMMARY_FRAMES == 0)
        logf(Level::Info, TARGET,
             "streaming pressure: level {} of {}; the pool {} MB of {} MB; refused in this frame {}, in {} of the last "
             "{}; in the pool {} MB for the card, {} MB for the processor; the card {} MB used, {} MB needed, target {} MB, "
             "budget {} MB",
             g_pressure.level, MOST_PRESSURE, used >> 20, budget >> 20, refused, std::exchange(g_pressure_refusing, 0),
             PRESSURE_SUMMARY_FRAMES, sample[4] >> 20, sample[3] >> 20, card ? card->used >> 20 : 0, card ? card->needed() >> 20 : 0,
             card ? card->target() >> 20 : 0, card ? card->budget >> 20 : 0);
    if (const auto level = g_pressure.step({refused, card.has_value(), card_over, card_over_budget, roomy,
                                             card && card->pressing() > card->full(), spilled}, pressure_beats())) {
        g_pressure_level.store(*level, std::memory_order_relaxed);
        logf(Level::Info, TARGET,
             "streaming pressure: far streamed textures thinned to level {} of {} (0: as the title chooses); the "
             "nearest keep their detail longest. pool {} MB of {} MB, refused {}, card past its target {}, past "
             "Windows' budget {}, {} MB leaving",
             *level, MOST_PRESSURE, used >> 20, budget >> 20, refused, card_over, card_over_budget,
             card ? card->leaving >> 20 : 0);
    }
}

int32_t vicious_gpu_cardmem_may_grow(uint64_t bytes) { return may_grow(bytes) ? 1 : 0; }

int32_t vicious_gpu_cardmem_may_place(uint64_t bytes) {
    auto f = figures();
    if (!f) return 1;
    const uint64_t line = vicious_gpu_place_line_for(f->budget);
    // Checked against the count it is added to: a count moved by another
    // thread since it was read is checked again (two threads that both saw
    // room would both place, together past the line).
    uint64_t since = g_placed_since.load(std::memory_order_relaxed);
    do {
        if (f->used + since + bytes > line) return 0;
    } while (!g_placed_since.compare_exchange_weak(since, since + bytes, std::memory_order_relaxed));
    return 1;
}

void vicious_gpu_cardmem_copy_refused(uint64_t bytes) { copy_refused(bytes); }

int32_t vicious_gpu_cardmem_share_pool(void) {
    int32_t mode = alias_mode();
    if (mode == 1 || mode == 5 || mode == 6) return 1;
    if (mode != 0) return 0;
    static std::atomic<int32_t> by_budget{-1};
    int32_t known = by_budget.load(std::memory_order_relaxed);
    if (known >= 0) return known;
    auto f = figures();
    if (!f) return 0;
    int32_t share = f->budget < SHARE_UNDER ? 1 : 0;
    int32_t none = -1;
    by_budget.compare_exchange_strong(none, share, std::memory_order_relaxed);
    return by_budget.load(std::memory_order_relaxed);
}

// Only where VICIOUS_ALIAS_SHARE is not set: whether a placement of the alias pool may still share by
// what it needs: a discrete NVIDIA card (its own memory, vendor 0x10DE) of
// a budget from 10 GB to under 16 GB, where it does not share by the budget
// alone.
int32_t vicious_gpu_cardmem_may_share_by_need(void) {
    if (alias_mode() != 0) return 0;
    static std::atomic<int32_t> nvidia{-1};
    int32_t known = nvidia.load(std::memory_order_acquire);
    if (known < 0) {
        ID3D12Device* device = host_device();
        if (!device) return 0;
        IDXGIFactory4* factory = nullptr;
        IDXGIAdapter1* adapter = nullptr;
        DXGI_ADAPTER_DESC1 desc{};
        HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr)) hr = factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter));
        const bool yes = SUCCEEDED(hr) && SUCCEEDED(adapter->GetDesc1(&desc)) && desc.VendorId == 0x10DE &&
                         desc.DedicatedVideoMemory != 0;
        release(adapter);
        release(factory);
        known = yes ? 1 : 0;
        nvidia.store(known, std::memory_order_release);
    }
    if (known != 1) return 0;
    auto f = figures();
    if (!f) return 0;
    return f->budget >= SHARE_UNDER && f->budget < SHARE_BY_NEED_UNDER ? 1 : 0;
}

// Whether a placement whose members come to `own` bytes with memory of their
// own each shares by its need (vicious_gpu_cardmem_may_share_by_need); once
// one does, every later one does (`own` 0: only asks whether one did).
int32_t vicious_gpu_cardmem_share_by_need(uint64_t own) {
    static std::atomic<bool> by_need{false};
    if (by_need.load(std::memory_order_acquire)) return 1;
    if (own == 0 || vicious_gpu_cardmem_may_share_by_need() == 0) return 0;
    auto f = figures();
    if (!f || own <= f->budget / 100 * SHARE_OVER) return 0;
    if (!by_need.exchange(true, std::memory_order_acq_rel))
        logf(Level::Info, TARGET,
             "alias pool: shares its memory by its need: its members would take {} MB of a budget of {} MB with "
             "memory of their own each (over {}%); every later placement shares too",
             own >> 20, f->budget >> 20, SHARE_OVER);
    return 1;
}

int32_t vicious_gpu_cardmem_alias_mode(void) { return alias_mode(); }
void vicious_gpu_cardmem_add(size_t what, uint64_t n) {
    if (what < COUNTS) add(what, n);
}

}  // extern "C"
