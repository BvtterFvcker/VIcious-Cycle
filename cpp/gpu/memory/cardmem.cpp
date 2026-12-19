// What is done with the card's memory: the budget (the card's own memory less
// 256 MB, or the launcher's video memory limit under it,
// VICIOUS_VIDEO_MEMORY_MB; the lower `--card-budget`), the target under it heaps grow to, the line copies
// of title memory are placed on the card under, the classes the account's
// pools fall in for the log line.
//
// `VICIOUS_CARD_LINE=1`: once the card's use reaches 6,300 MB, loose copies
// of title memory held by nothing are let go after 1.5 s idle instead of
// their usual time, until the use is back under 85 % of the budget.

#include <dxgi1_4.h>

#include <thread>

#include "core/steps.h"
#include "gpu/memory/shared.h"
#include "bridge/gpumirror.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::cardmem";
constexpr uint64_t MARGIN_LEAST = 256ull << 20;
constexpr uint64_t RESERVE_LEAST = 256ull << 20;
constexpr uint64_t RESERVE_MOST = 1ull << 30;
// VICIOUS_SMALL_CARD_RESERVE: a card with less than SMALL_CARD of its own
// memory keeps budget/32 (at least RESERVE_LEAST_SMALL) free near the target
// instead of budget/16 (at least RESERVE_LEAST).
constexpr uint64_t SMALL_CARD = 14ull << 30;
constexpr uint64_t RESERVE_LEAST_SMALL = 128ull << 20;
constexpr uint64_t SHARE_UNDER = 10ull << 30;
// VICIOUS_ALIAS_SHARE_BY_NEED: a placement of the alias pool shares on a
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
std::atomic<uint64_t> g_over_budget{0}, g_over_budget_most{0};
std::atomic<uint64_t> g_texture_drop{0};
std::atomic<bool> g_texture_drop_placed{false};
std::atomic<uint64_t> g_placed_since{0};

// VICIOUS_CARD_PLACE_ATOMIC (on unless `0`): a copy's place on the card is
// checked against the line and added to what was placed since the last look
// in one step (`vicious_gpu_cardmem_may_place`). Checked and added apart, two
// threads that both saw room both placed, together past the line. Said once,
// at the first place asked.
bool place_atomic_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_CARD_PLACE_ATOMIC") != "0";
        logf(Level::Info, TARGET,
             "card memory: a copy's place checked against the line and counted in one step "
             "(VICIOUS_CARD_PLACE_ATOMIC) on={}",
             v);
        return v;
    }();
    return on;
}

// Whether the card has less than SMALL_CARD of its own memory, asked of the
// adapter once the device is made (VICIOUS_SMALL_CARD_RESERVE, on unless
// `0`; off, no card is small). Said once, when first known.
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
    if (SUCCEEDED(hr) && SUCCEEDED(adapter->GetDesc1(&desc))) own = uint64_t(desc.DedicatedVideoMemory);
    release(adapter);
    release(factory);
    if (own != 0) g_card_own.store(own, std::memory_order_release);
    return own;
}

bool small_card() {
    const int32_t known = g_small_card.load(std::memory_order_acquire);
    if (known >= 0) return known == 1;
    ID3D12Device* device = host_device();
    if (!device) return false;
    const bool on = env("VICIOUS_SMALL_CARD_RESERVE") != "0";
    const uint64_t own = on ? card_own() : 0;
    const bool is_small = on && own > 0 && own < SMALL_CARD;
    int32_t unknown = -1;
    if (g_small_card.compare_exchange_strong(unknown, is_small ? 1 : 0, std::memory_order_acq_rel))
        logf(Level::Info, TARGET,
             "card memory: {} MB of the card's own; the texture heaps' reserve near the target is {} "
             "(VICIOUS_SMALL_CARD_RESERVE) on={} small={}",
             own >> 20, is_small ? "budget/32, at least 128 MB" : "budget/16, at least 256 MB", on, is_small);
    return is_small;
}

constexpr size_t LOOKS = 0, LOOKS_OVER = 1, KEPT_DROPPED = 2, KEPT_DROPPED_BYTES = 3, PAST_TARGET = 4, OWN_HEAP = 5,
                 PLACED = 6, PLACED_SMALL = 7, PLACED_SMALL_SAVED = 8, COUNTS = 9;
std::atomic<uint64_t> g_count[COUNTS];

void add(size_t what, uint64_t n) { g_count[what].fetch_add(n, std::memory_order_relaxed); }

uint64_t mb(uint64_t b) { return b >> 20; }

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (v > was && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}

std::string lower_trim(std::string v) {
    while (!v.empty() && isspace(uint8_t(v.back()))) v.pop_back();
    size_t i = 0;
    while (i < v.size() && isspace(uint8_t(v[i]))) i++;
    v.erase(0, i);
    for (auto& ch : v) ch = char(tolower(uint8_t(ch)));
    return v;
}

// VICIOUS_VIDEO_MEMORY_MB (the launcher's pick): the budget the layer goes
// by in place of the system's, up or down, in bytes; 0 when unset. `auto`
// (WINDOWS_FIGURE): Windows' own figure for the game at the first look. A
// value that is no number of MB is said once and left unused.
constexpr uint64_t WINDOWS_FIGURE = UINT64_MAX;
uint64_t video_memory_limit() {
    static const uint64_t limit = [] {
        const std::string v = lower_trim(env("VICIOUS_VIDEO_MEMORY_MB"));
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
// (`asked`, 0 none): the limit, never past the card's own memory less
// LIMIT_BELOW_OWN; with no limit, the card's own memory less LIMIT_BELOW_OWN.
// Windows' figure (`system`) is only said: it moves with what other programs
// hold, and the card's memory is what the budget is of. `--card-budget`
// lowers either. Only when the card's own memory is unknown does Windows'
// figure stand. Said once, at the first look.
uint64_t budget_of(uint64_t system, uint64_t asked) {
    uint64_t budget = system;
    const uint64_t own = card_own();
    const uint64_t most = own > LIMIT_BELOW_OWN ? own - LIMIT_BELOW_OWN : 0;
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

// `VICIOUS_CARD_RESERVE_MB`: 0 off, 1 report, else the reserve in bytes + 2.
void reserve_line(bool exit);
void reserve_exit() { reserve_line(true); }
void reserve_every() {
    for (;;) {
        Sleep(5000);
        reserve_line(false);
    }
}

uint64_t reserve_switch() {
    static const uint64_t mode = [] {
        std::string v = lower_trim(env("VICIOUS_CARD_RESERVE_MB"));
        if (v.empty() || v == "0" || v == "off") return uint64_t(0);
        uint64_t m;
        if (v == "report") {
            m = 1;
        } else {
            uint64_t n = 0;
            bool ok = !v.empty() && v.find_first_not_of("0123456789") == std::string::npos;
            if (ok) {
                try {
                    n = std::stoull(v);
                } catch (...) {
                    ok = false;
                }
            }
            if (!ok || n < 1 || n > 4096) {
                logf(Level::Warn, TARGET, "VICIOUS_CARD_RESERVE_MB: \"{}\" is not report or 1-4096 MB; off", v);
                return uint64_t(0);
            }
            m = (n << 20) + 2;
        }
        logf(Level::Info, TARGET, "VICIOUS_CARD_RESERVE_MB={}: {}; an INFO line every 5 s and at exit", v,
             m == 1 ? std::string("report only")
                    : std::format("the texture heaps' reserve near the target is {} MB", (m - 2) >> 20));
        on_exit(reserve_exit);
        if (!spawn("vicious-reserve-report", reserve_every))
            log(Level::Warn, TARGET,
                "VICIOUS_CARD_RESERVE_MB: the report thread was not started (line at exit only)");
        return m;
    }();
    return mode;
}

constexpr auto HELD = std::chrono::milliseconds(50);

struct Look {
    uint64_t frame = 0;
    std::optional<std::chrono::steady_clock::time_point> at;
    std::optional<Figures> figures;
    uint64_t heaps = 0;
};
std::mutex g_look_lock;
Look g_look;

// VICIOUS_VRAM_HYSTERESIS (on unless 0): the system's budget for the card
// taken at once when it rises or when the card's use is at or past it (a
// real overrun); a lower budget otherwise only after it has stayed lower for
// 3 s, then by at most 512 MB a second, down to the highest it showed in
// that time. Short dips (another program's moment, a mode change) no longer
// make the textures' budget drop and the streaming shed what it had.
// Called by `look` under its lock.
uint64_t steady_budget(uint64_t system, uint64_t used) {
    static const bool on = [] {
        const std::string v = env("VICIOUS_VRAM_HYSTERESIS");
        const bool o = v != "0";
        logf(Level::Info, TARGET,
             "card memory: the budget lowered only after 3 s lower or a real overrun (VICIOUS_VRAM_HYSTERESIS) on={}", o);
        return o;
    }();
    if (!on) return system;
    using clock = std::chrono::steady_clock;
    constexpr uint64_t STEP = uint64_t(512) << 20;
    static uint64_t effective = 0;
    static std::optional<std::pair<clock::time_point, uint64_t>> next;
    static std::optional<clock::time_point> last;
    const auto now = clock::now();
    if (last && now - *last > std::chrono::milliseconds(1500)) next.reset();
    last = now;
    if (effective == 0 || system >= effective || used >= system) {
        if (effective != 0 && system < effective)
            logf(Level::Info, TARGET, "card memory: budget lowered at once to {} MB (in use {} MB: a real overrun)",
                 system >> 20, used >> 20);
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

std::pair<std::optional<Figures>, uint64_t> look() {
    uint64_t frame = frame_now();
    std::lock_guard hold(g_look_lock);
    Look& l = g_look;
    if (l.at && l.frame == frame && std::chrono::steady_clock::now() - *l.at < HELD) return {l.figures, l.heaps};
    uint64_t asked = g_asked.load(std::memory_order_relaxed);
    uint64_t v[4];
    if (vicious_gpu_video_memory(v)) {
        Figures f;
        f.system = steady_budget(v[0], v[1]);
        f.budget = budget_of(f.system, asked);
        f.used = v[1];
        l.figures = f;
    } else {
        l.figures.reset();
    }
    uint64_t heaps = 0, taken = 0;
    l.heaps = texheap_bytes(heaps, taken) ? heaps : 0;
    g_placed_since.store(0, std::memory_order_relaxed);
    l.frame = frame;
    l.at = std::chrono::steady_clock::now();
    add(LOOKS, 1);
    if (l.figures && l.figures->used > l.figures->target()) add(LOOKS_OVER, 1);
    if (l.figures && l.figures->used > l.figures->budget && reserve_switch() != 0) {
        g_over_budget.fetch_add(1, std::memory_order_relaxed);
        fetch_max(g_over_budget_most, l.figures->used - l.figures->budget);
    }
    if (l.figures) vicious_gpu_place_looked(l.figures->budget, l.figures->system, l.figures->used);
    return {l.figures, l.heaps};
}

void reserve_line(bool exit) {
    static std::mutex last_lock;
    static uint64_t last[4];
    uint64_t mode = reserve_switch();
    if (mode == 0) return;
    uint64_t blocks = 0, pooled = 0, all = 0;
    texheap_blocks(blocks, pooled, all);
    uint64_t now[4] = {texheap_past_target_all.load(std::memory_order_relaxed),
                       texheap_refused.load(std::memory_order_relaxed),
                       g_over_budget.load(std::memory_order_relaxed), blocks};
    uint64_t before[4] = {};
    {
        std::lock_guard hold(last_lock);
        if (!exit) std::copy(last, last + 4, before);
        std::copy(now, now + 4, last);
    }
    auto f = figures();
    if (!f) {
        log(Level::Info, TARGET, "card reserve (VICIOUS_CARD_RESERVE_MB): the system reports no figures");
        return;
    }
    uint64_t heaps = 0, taken = 0;
    texheap_bytes(heaps, taken);
    uint64_t free = heaps > taken ? heaps - taken : 0;
    uint64_t want = f->used + f->reserve(), target = f->target();
    uint64_t asked = want > target ? want - target : 0;
    uint64_t top = std::max(f->used, target);
    logf(Level::Info, TARGET,
         "card reserve (VICIOUS_CARD_RESERVE_MB={}){}: budget {} (the system's {}), in use {}, target {}; the margin "
         "(budget less target) {} MB, of it unused now {} MB; the reserve {} MB (today's would be {} MB), the texture "
         "heaps {} MB with {} MB free ({} MB of it the reserve, {} MB asked free now: use + reserve - target); pool "
         "heaps {} ({:+} since the last line), textures placed in a heap made past the target {}; must be zero: "
         "textures refused {}, looks with the use over the budget {} (most over {} MB, since the start {})",
         mode == 1 ? std::string("report") : std::to_string((mode - 2) >> 20), exit ? " at exit, counts since the start" : "",
         mb(f->budget), mb(f->system), mb(f->used), mb(target), mb(f->budget > target ? f->budget - target : 0),
         mb(f->budget > top ? f->budget - top : 0), mb(f->reserve()), mb(f->default_reserve()), mb(heaps), mb(free),
         mb(std::min(free, f->reserve())), mb(asked), now[3], int64_t(now[3]) - int64_t(before[3]), now[0] - before[0],
         now[1] - before[1], now[2] - before[2], mb(g_over_budget_most.load(std::memory_order_relaxed)), now[2]);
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

// ---- `VICIOUS_CARD_LINE` ----

constexpr uint64_t CARD_LINE = 6300ull << 20;
constexpr uint64_t CARD_LINE_IDLE_MS = 1500;
std::atomic<bool> g_line_passed{false};
std::atomic<uint64_t> g_line_sweeps{0};

bool card_line_on() {
    static const bool on = [] {
        bool set = env("VICIOUS_CARD_LINE") == "1";
        if (set)
            logf(Level::Info, TARGET,
                 "VICIOUS_CARD_LINE=1: from {} MB of the card's use, loose copies of title memory held by nothing go "
                 "after {} ms idle, until the use is under 85 % of the budget",
                 CARD_LINE >> 20, CARD_LINE_IDLE_MS);
        return set;
    }();
    return on;
}

}  // namespace

uint64_t Figures::target() const {
    uint64_t margin = std::max(budget / 16, MARGIN_LEAST);
    return budget > margin ? budget - margin : 0;
}
uint64_t Figures::default_reserve() const {
    if (small_card()) return std::clamp(budget / 32, RESERVE_LEAST_SMALL, RESERVE_MOST);
    return std::clamp(budget / 16, RESERVE_LEAST, RESERVE_MOST);
}
uint64_t Figures::reserve() const {
    uint64_t m = reserve_switch();
    return m >= 2 ? m - 2 : default_reserve();
}

std::optional<Figures> figures() { return look().first; }

bool may_grow(uint64_t bytes) {
    auto [f, at_look] = look();
    if (!f) return true;
    uint64_t heaps = 0, taken = 0;
    uint64_t grown = texheap_bytes(heaps, taken) && heaps > at_look ? heaps - at_look : 0;
    return f->used + grown + bytes <= f->target();
}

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
                            blocks, mb(TEXHEAP_BLOCK), mb(all > pooled ? all - pooled : 0), mb(spare), mb(room));
    uint64_t target = f->target();
    std::string line_text;
    if (card_line_on())
        line_text = std::format("; card line (VICIOUS_CARD_LINE): {}, {} sweeps past it since the last line",
                                g_line_passed.load(std::memory_order_relaxed) ? "passed" : "not passed",
                                g_line_sweeps.exchange(0, std::memory_order_relaxed));
    return std::format(
        "; the card's budget: target {} of a budget of {}{}, the use {} it by {}; by class: {} (what no pool names is "
        "with the required){}; since the last line: {} of {} looks over the target, {} kept textures dropped for it ({} "
        "MB), {} textures placed in a heap made past it, {} given a heap of their own; of {} streamed textures placed "
        "{} on 4 KiB, {} MB less than at 64 KiB{}",
        mb(target), mb(f->budget), budget_source(*f), f->used > target ? "over" : "under",
        mb(f->used > target ? f->used - target : target - f->used), classes, heaps, c[LOOKS_OVER], c[LOOKS],
        c[KEPT_DROPPED], mb(c[KEPT_DROPPED_BYTES]), c[PAST_TARGET], c[OWN_HEAP], c[PLACED], c[PLACED_SMALL],
        mb(c[PLACED_SMALL_SAVED]), line_text);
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
    *out = {f->budget, f->system, f->used};
    return 1;
}

uint64_t vicious_gpu_cardmem_own(void) { return card_own(); }

uint64_t vicious_gpu_cardmem_target(const vicious_gpu_figures* f) { return Figures{f->budget, f->system, f->used}.target(); }
uint64_t vicious_gpu_cardmem_reserve(const vicious_gpu_figures* f) {
    return Figures{f->budget, f->system, f->used}.reserve();
}

void vicious_gpu_cardmem_ask_texture_drop(uint32_t levels) {
    levels = std::min(levels, MOST_TEXTURE_DROP);
    if (g_texture_drop.exchange(levels, std::memory_order_relaxed) != levels)
        logf(Level::Info, TARGET, "card memory: streamed textures {} levels below the title's choice", levels);
}

uint32_t vicious_gpu_cardmem_texture_drop(void) { return uint32_t(g_texture_drop.load(std::memory_order_relaxed)); }

// ---- VICIOUS_STREAM_PRESSURE: the streaming pressure ----
//
// How far the streamed textures are thinned below the title's choice, by
// distance (adaptive_drop), so the title's streamed pool and the card hold
// what is near and needed now. The title's streaming is sized for a
// console's memory: on a small card its pool fills, and the title retries
// the loads refused at the pool's budget without end, each under its pager's
// lock, the refused models (roads, faces) left out meanwhile. Thinning far
// textures gives that room to what is near, which the title then streams by
// its own jobs.
//
// Stepped once a presented frame: up one level after RAISE_FRAMES frames in
// a row with refusals or the card's use past its target; down one after a
// calm of LOWER_FRAMES frames (no refusals, the pool under nine tenths of its
// budget, the card under its target), the calm asked for doubling each time
// a lowering is undone soon after (BOUNCE_FRAMES), up to MOST_BOUNCES
// doublings. The card past its target alone raises it to CARD_OVER_MOST and
// holds there so near textures stay sharp; past Windows' budget for the card
// (paging into system memory, multi-second hitches) it goes on to
// MOST_PRESSURE. A card with room stays at 0, where nothing changes.
// VICIOUS_STREAM_PRESSURE=0 turns it off (the texture detail alone).

namespace {

constexpr uint32_t MOST_PRESSURE = 4;
constexpr uint32_t CARD_OVER_MOST = 2;
constexpr uint32_t RAISE_FRAMES = 8;
constexpr uint32_t LOWER_FRAMES = 450;
constexpr uint32_t BOUNCE_FRAMES = 300;
constexpr uint32_t MOST_BOUNCES = 3;
constexpr uint64_t PRESSURE_SUMMARY_FRAMES = 900;

// The levels the pressure `level` takes off a texture in `band`: the
// farthest bands first, the nearest last.
//   level   bands 0-1 (far)   band 2   band 3 (near)
//   0       0                 0        0
//   1       1                 0        0
//   2       1                 1        0
//   3       2                 1        1 (0 with near_sharp)
//   4       2                 2        2 (1 with near_sharp)
// VICIOUS_NEAR_TEXTURES_SHARP (step 8.7s, on unless `0`): the nearest band
// keeps one level more, so what is held or worn stays sharp and the far
// bands give the room.
bool near_sharp() {
    static const bool on =
        vicious::core::step_on("8.7s", "VICIOUS_NEAR_TEXTURES_SHARP", "the nearest textures one level sharper under pressure");
    return on;
}

uint32_t adaptive_drop(uint32_t level, uint32_t band) {
    const bool distant = band <= 1;
    if (band >= 3 && level >= 3 && near_sharp()) return level - 3;
    switch (level) {
    case 0: return 0;
    case 1: return distant ? 1 : 0;
    case 2: return band <= 2 ? 1 : 0;
    case 3: return 1 + (distant ? 1 : 0);
    default: return MOST_TEXTURE_DROP;
    }
}

struct PressureSample {
    uint64_t refused;
    uint64_t pool_milli;
    bool card_over;
    bool card_over_budget;
};

struct Pressure {
    uint32_t level = 0, hot = 0, calm = 0, bounces = 0, since_lower = UINT32_MAX;

    std::optional<uint32_t> step(const PressureSample& s) {
        if (since_lower != UINT32_MAX) since_lower++;
        const uint32_t card_cap = s.card_over_budget ? MOST_PRESSURE : CARD_OVER_MOST;
        const bool card_pressed = (s.card_over || s.card_over_budget) && level < card_cap;
        if (s.refused > 0 || card_pressed) {
            calm = 0;
            hot++;
            if (hot >= RAISE_FRAMES && level < MOST_PRESSURE) {
                hot = 0;
                if (since_lower <= BOUNCE_FRAMES) bounces = std::min(bounces + 1, MOST_BOUNCES);
                level++;
                return level;
            }
            return std::nullopt;
        }
        hot = 0;
        if (s.pool_milli >= 900 || ((s.card_over || s.card_over_budget) && level <= card_cap)) {
            // Full but taking what it asks: hold.
            calm = 0;
            return std::nullopt;
        }
        calm++;
        if (level > 0 && calm >= (LOWER_FRAMES << bounces)) {
            calm = 0;
            level--;
            since_lower = 0;
            if (level == 0 && bounces > 0) bounces--;
            return level;
        }
        return std::nullopt;
    }
};

std::atomic<uint32_t> g_pressure_level{0};
std::mutex g_pressure_lock;
Pressure g_pressure;
uint64_t g_pressure_seen = 0, g_pressure_frames = 0;
std::atomic<uint64_t> g_band_calls{0};

bool pressure_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_STREAM_PRESSURE") != "0";
        logf(Level::Info, TARGET,
             "card memory: far streamed textures thinned while the title's pool is refused or the card is past its "
             "target, further past Windows' budget (VICIOUS_STREAM_PRESSURE, 0 turns it off) on={}",
             v);
        return v;
    }();
    return on;
}

}  // namespace

uint32_t vicious_gpu_cardmem_band_drop(uint32_t band) {
    const uint32_t chosen = uint32_t(g_texture_drop.load(std::memory_order_relaxed));
    if (!pressure_on()) return chosen;
    g_band_calls.fetch_add(1, std::memory_order_relaxed);
    return std::max(chosen, adaptive_drop(g_pressure_level.load(std::memory_order_relaxed), band));
}

void vicious_gpu_cardmem_pressure_tick(void) {
    if (!pressure_on()) return;
    uint64_t sample[3] = {};
    if (vicious_gpu_pager_pressure_sample(sample) == 0) return;
    std::unique_lock g(g_pressure_lock, std::try_to_lock);
    if (!g.owns_lock()) return;
    const uint64_t refused = sample[0] - std::min(sample[0], g_pressure_seen);
    g_pressure_seen = sample[0];
    const uint64_t used = sample[1], budget = sample[2];
    const std::optional<Figures> card = figures();
    const bool card_over = card && card->used > card->target();
    // Past Windows' budget for the card: the system's figure when it is under ours (a video memory limit picked
    // above what Windows gives leaves ours higher), where Windows starts paging the card's memory into system
    // memory and frames stall for hundreds of ms. VICIOUS_STREAM_PRESSURE_SYSTEM=0: our budget alone, as before.
    static const bool by_system = [] {
        const bool v = env("VICIOUS_STREAM_PRESSURE_SYSTEM") != "0";
        logf(Level::Info, TARGET,
             "streaming pressure: past Windows' budget counts from the lower of ours and Windows' figure "
             "(VICIOUS_STREAM_PRESSURE_SYSTEM, 0: ours alone) on={}",
             v);
        return v;
    }();
    const bool card_over_budget =
        card && card->used > (by_system ? std::min(card->budget, card->system) : card->budget);
    const uint64_t pool_milli = budget == 0 ? 0 : used * 1000 / budget;
    if (++g_pressure_frames % PRESSURE_SUMMARY_FRAMES == 0)
        logf(Level::Info, TARGET,
             "streaming pressure: level {} of {}; the pool {} MB of {} MB; refused since the last step {}; the card {} "
             "MB used, target {} MB, budget {} MB; bands chosen {}",
             g_pressure.level, MOST_PRESSURE, used >> 20, budget >> 20, refused, card ? card->used >> 20 : 0,
             card ? card->target() >> 20 : 0, card ? card->budget >> 20 : 0,
             g_band_calls.load(std::memory_order_relaxed));
    if (const auto level = g_pressure.step({refused, pool_milli, card_over, card_over_budget})) {
        g_pressure_level.store(*level, std::memory_order_relaxed);
        logf(Level::Info, TARGET,
             "streaming pressure: far streamed textures thinned to level {} of {} (0: as the title chooses); the "
             "nearest keep their detail longest. pool {} MB of {} MB, refused {}, card past its target {}, past "
             "Windows' budget {}",
             *level, MOST_PRESSURE, used >> 20, budget >> 20, refused, card_over, card_over_budget);
    }
}
void vicious_gpu_cardmem_texture_drop_placed(void) { g_texture_drop_placed.store(true, std::memory_order_relaxed); }
// The texture detail's line for the menu: empty when it takes effect.
const char* vicious_gpu_cardmem_texture_drop_status(void) {
    return g_texture_drop_placed.load(std::memory_order_relaxed)
               ? ""
               : "not in effect: the title's band choice is not the layer's on this build";
}

int32_t vicious_gpu_cardmem_may_grow(uint64_t bytes) { return may_grow(bytes) ? 1 : 0; }

int32_t vicious_gpu_cardmem_may_place(uint64_t bytes) {
    auto f = figures();
    if (!f) return 1;
    const uint64_t line = vicious_gpu_place_line_for(f->budget);
    if (place_atomic_on()) {
        // Checked against the count it is added to: a count moved by another
        // thread since it was read is checked again.
        uint64_t since = g_placed_since.load(std::memory_order_relaxed);
        do {
            if (f->used + since + bytes > line) return 0;
        } while (!g_placed_since.compare_exchange_weak(since, since + bytes, std::memory_order_relaxed));
        return 1;
    }
    bool may = f->used + g_placed_since.load(std::memory_order_relaxed) + bytes <= line;
    if (may) g_placed_since.fetch_add(bytes, std::memory_order_relaxed);
    return may ? 1 : 0;
}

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

// VICIOUS_ALIAS_SHARE_BY_NEED (on unless `0`; only where VICIOUS_ALIAS_SHARE
// is not set): whether a placement of the alias pool may still share by
// what it needs: a discrete NVIDIA card (its own memory, vendor 0x10DE) of
// a budget from 10 GB to under 16 GB, where it does not share by the budget
// alone.
int32_t vicious_gpu_cardmem_may_share_by_need(void) {
    if (alias_mode() != 0) return 0;
    static const bool ON = [] {
        const bool on = env("VICIOUS_ALIAS_SHARE_BY_NEED") != "0";
        logf(Level::Info, TARGET,
             "alias pool: on an NVIDIA card of 10 to 16 GB, a placement whose members would take over {}% of the "
             "budget with memory of their own each shares its memory (VICIOUS_ALIAS_SHARE_BY_NEED) on={}",
             SHARE_OVER, on);
        return on;
    }();
    if (!ON) return 0;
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
             "memory of their own each (over {}%); every later placement shares too (VICIOUS_ALIAS_SHARE_BY_NEED)",
             own >> 20, f->budget >> 20, SHARE_OVER);
    return 1;
}

int32_t vicious_gpu_cardmem_alias_mode(void) { return alias_mode(); }
uint64_t vicious_gpu_cardmem_placed_since(void) { return g_placed_since.load(std::memory_order_relaxed); }
void vicious_gpu_cardmem_add(size_t what, uint64_t n) {
    if (what < COUNTS) add(what, n);
}

uint64_t vicious_gpu_cardmem_card_line_idle_ms(uint64_t ms) {
    if (!card_line_on()) return ms;
    auto f = figures();
    if (!f) return ms;
    bool passed = g_line_passed.load(std::memory_order_relaxed);
    if (!passed && f->used >= CARD_LINE) passed = true;
    else if (passed && f->used < f->budget / 100 * 85) passed = false;
    g_line_passed.store(passed, std::memory_order_relaxed);
    if (!passed) return ms;
    g_line_sweeps.fetch_add(1, std::memory_order_relaxed);
    return std::min(ms, CARD_LINE_IDLE_MS);
}

}  // extern "C"
