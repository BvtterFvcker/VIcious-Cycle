// Two switches over the view table's record-key lock (the descriptor host's
// HostHeap::made, or its stripe with VICIOUS_VIEW_STRIPES), off by default.
// Unset, each hook is one cached load and today's code runs. Nothing here
// enters the shader-cache key.
//
// - VICIOUS_VIEW_HOLD=report (measurement only): every hold of the lock at
//   its four sites (make_from for a draw / a title write / a drain,
//   unmake_shown, apart) timed with two timestamps, from the moment the lock
//   is had to the moment the holder lets it go. An INFO line every 5 s and at
//   exit: holds, holds over 1 / 5 / 20 / 100 ms (by site), the time held over
//   1 ms, and the longest hold with its site, thread class, thread, and the
//   part of it spent making a host texture of the registry (texevents'
//   Hosted::texture, under make_event_found) with that texture's size,
//   levels, format and bytes. Holds under 1 ms get no detail (a count only,
//   added per thread in steps of 256).
// - VICIOUS_TEX_BEFORE_LOCK=report|1: report counts the makings that made a
//   registry texture under the lock (what 1 moves) and their ms, and those
//   that waited under the lock for another thread's make of the same
//   texture. 1: before a making takes the lock, the record is read (a hint:
//   read again under the lock as before), and if it names a registry texture
//   not made yet, that texture is made then, with no lock of ours held
//   (HostHeap::make_ahead). Under the lock the making finds the texture's
//   once-set slot filled. Same texture, same maker label (slot), same heap code;
//   only earlier and outside the lock.
//   Must be zero with 1: a texture made ahead that the making then did not
//   use for another reason than a hold that kept the slot on its old texture
//   (the drain uses it then) or a freed slot held; a making that still made a
//   texture under the lock (a race with a record written between the read
//   and the lock can make one: said apart); a texture made ahead while this
//   thread held a view lock or the registry; a view lock taken while this
//   thread held the texture registry (a lock-order inversion: the order is
//   view lock -> registry).
#include "gpu/resource/views.h"

#include <intrin.h>

#include <algorithm>
#include <chrono>
#include <thread>

#include "bridge/gpupresent.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::resource {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::viewhold";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

std::string trimmed(const char* var) {
    std::string v = env(var);
    size_t a = v.find_first_not_of(" \t\r\n\v\f"), b = v.find_last_not_of(" \t\r\n\v\f");
    return a == std::string::npos ? std::string() : v.substr(a, b - a + 1);
}

// The base of the times that cross to the guards and the mirror's
// sub-timers (ns past it plus one; 0 none).
Clock::time_point base() {
    static const Clock::time_point at = Clock::now();
    return at;
}

uint64_t ns_between(Clock::time_point from, Clock::time_point to) {
    return to > from ? uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(to - from).count()) : 0;
}

uint64_t token(Clock::time_point t) { return ns_between(base(), t) + 1; }

Clock::time_point from_token(uint64_t t) { return base() + std::chrono::nanoseconds(t - 1); }

uint64_t elapsed_ns(Clock::time_point since) { return ns_between(since, Clock::now()); }

void started();

// ---------------------------------------------------------------- switches

// VICIOUS_VIEW_HOLD: 0 off, 1 report, 2 cpu (report plus the holding thread's
// CPU cycles over each hold, QueryThreadCycleTime twice a hold) (read once).
uint8_t hold_mode() {
    static const uint8_t m = [] {
        std::string v = trimmed("VICIOUS_VIEW_HOLD");
        uint8_t picked = 0;
        if (v.empty() || v == "0" || v == "off")
            picked = 0;
        else if (v == "report" || v == "1")
            picked = 1;
        else if (v == "cpu")
            picked = 2;
        else
            logf(Level::Warn, TARGET, "VICIOUS_VIEW_HOLD: report or cpu; anything else is off value={}",
                 views_quoted(v));
        if (picked != 0) {
            logf(Level::Info, TARGET,
                 "VICIOUS_VIEW_HOLD={}: every hold of the view table's record-key lock timed (two timestamps{}); an "
                 "INFO line every 5 s and at exit with holds over 1/5/20/100 ms, parts, the view made, and the "
                 "longest hold's site, thread and texture make",
                 picked == 2 ? "cpu" : "report", picked == 2 ? " and two thread cycle-time reads" : "");
            started();
        }
        return picked;
    }();
    return m;
}

// The parts of a hold are timed (either switch that reads them).
bool timing() { return viewhold_hold_on() || viewhold_outside_mode() != 0; }

// VICIOUS_BUFFER_AHEAD on (bufahead reads it once).
bool bufahead_on() {
    static const bool on = vicious_gpu_bufahead_on() != 0;
    return on;
}

// ---------------------------------------------------------------- sites

constexpr size_t SITES = 5;
constexpr std::array<std::string_view, SITES> SITE_NAMES = {"make for a draw", "make at a write", "make by a drain",
                                                            "unmake", "record write"};

// Hold lengths counted: over 1, 5, 20, 100 ms.
constexpr std::array<uint64_t, 4> BOUNDS_NS = {1'000'000, 5'000'000, 20'000'000, 100'000'000};

// ---------------------------------------------------------------- counters

// Holds (added per thread every 256), holds over each bound by site, ns held
// in holds over 1 ms.
std::atomic<uint64_t> g_holds{0};
std::atomic<uint64_t> g_over[4][SITES];
std::atomic<uint64_t> g_over_ns{0};
// Holds over 1 ms with a texture made (or waited for) in them, and the ns of
// those makes.
std::atomic<uint64_t> g_over_with_make{0};
std::atomic<uint64_t> g_over_make_ns{0};
std::atomic<uint64_t> g_longest_ns{0};
std::atomic<uint64_t> g_longest_run_ns{0};

constexpr size_t NP = 11;
constexpr std::array<std::string_view, NP + 1> PART_NAMES = {
    "record read",
    "freed check",
    "registry judgement",
    "buffer set",
    "texture-object wait",
    "registry texture ask",
    "view checks and other view work",
    "keep",
    "null path",
    "resource fetch",
    "device call",
    "rest",
};

constexpr std::array<std::string_view, 7> VK_NAMES = {"none",
                                                      "constant view",
                                                      "buffer shader view",
                                                      "texture shader view",
                                                      "buffer unordered view",
                                                      "texture unordered view",
                                                      "sampler"};
constexpr std::array<std::string_view, 7> SRC_NAMES = {"none",
                                                       "a buffer's host copy",
                                                       "a texture object's host copy",
                                                       "a host resource",
                                                       "a depth texture's colour twin",
                                                       "a grid buffer of the fed heap",
                                                       "a texture made for placed memory"};

// Holds over 5 ms by the view kind made in them (index = kind).
std::atomic<uint64_t> g_over5_kind[7];
// cpu: holds over 5 ms, their wall ns and the holding thread's CPU ns; those
// with under half their wall time on the CPU (a wait or preemption).
std::atomic<uint64_t> g_over5_cpu_ns{0};
std::atomic<uint64_t> g_over5_wall_ns{0};
std::atomic<uint64_t> g_over5_off_cpu{0};
// Holds over 5 ms: their count and their parts summed, ns.
std::atomic<uint64_t> g_over5_n{0};
std::atomic<uint64_t> g_over5_parts[NP + 1];

// Thread classes (class_code).
constexpr std::array<std::string_view, 14> CLASS_NAMES = {
    "other title (split)",
    "layer (split)",
    "recording (split)",
    "render (split)",
    "submit (split)",
    "main (title sort)",
    "render (title sort)",
    "recording (title sort)",
    "submit (title sort)",
    "job (title sort)",
    "other title (title sort)",
    "submit (inferred from the site)",
    "recording (inferred from the site)",
    "title writer (inferred from the site)",
};

// The last hold of 1 ms+ let go per lock (64 stripes, then the whole lock):
// hold in us << 8 | site << 5 | class; 0 none. A waiter of 5 ms+ reads it
// after its take: the hold it most likely waited behind.
std::atomic<uint64_t> g_last_release[65];
// Waits of 5 ms+ for the lock (timed from just before the take), by waiter
// site; the longest with its waiter and the last hold let go there.
std::atomic<uint64_t> g_waits5[SITES];
std::atomic<uint64_t> g_waits100[SITES];
std::atomic<uint64_t> g_wait_longest_ns{0};

struct Wait {
    uint64_t ns;
    uint32_t site;
    uint8_t cls;
    std::string thread;
    uint32_t lock;
    // g_last_release read after the take.
    uint64_t behind;
};
std::mutex g_wait_longest_lock;
std::optional<Wait> g_wait_longest;

// A registry texture made (or waited for) under a hold, on this thread.
struct Make {
    uint64_t ns;
    // This thread made it (else it waited for another's make).
    bool here;
    uint64_t width;
    uint32_t height;
    uint16_t depth;
    uint16_t levels;
    int32_t format;
    uint64_t bytes;
};

// The longest hold's detail since the last line.
struct Detail {
    uint64_t ns;
    uint32_t site;
    std::string_view cls;
    std::string thread;
    std::optional<Make> make;
    // Its parts (ViewHoldPart), ns; the last is the rest.
    std::array<uint64_t, NP + 1> parts;
    // It began with a wait for the lock of this many ns.
    uint64_t waited;
    // The view made in it (the last, if several).
    std::optional<ViewMade> view;
    // cpu: the holding thread's CPU ns over the hold.
    std::optional<uint64_t> cpu;
    // The fetch's own parts (ViewHoldFetchPart).
    std::array<uint64_t, VIEWHOLD_NS_SUB> subs;
};
std::mutex g_longest_lock;
std::optional<Detail> g_longest;

// VICIOUS_TEX_BEFORE_LOCK counters.
enum B : size_t {
    // Under the lock: makes made here (what 1 moves), their ns; waits for
    // another's make, their ns.
    UnderMade,
    UnderMadeNs,
    UnderWaited,
    UnderWaitedNs,
    // 1: records read ahead; registry textures found not made.
    Peeks,
    Found,
    // Made ahead here, their ns; found made by another meanwhile (waited),
    // their ns.
    AheadMade,
    AheadNs,
    AheadWaited,
    AheadWaitedNs,
    // Made ahead and used by the making; unused: the hold kept the old
    // texture, a freed slot held, other (must be zero).
    Used,
    UnusedKept,
    UnusedFreed,
    UnusedOther,
    // Must be zero: made ahead under a view lock or the registry; a view lock
    // taken while holding the registry.
    BAheadUnderLock,
    Inversion,
    BN,
};
std::atomic<uint64_t> g_bc[BN];
std::atomic<uint64_t> g_bc_total[BN];
std::atomic<uint64_t> g_under_longest_ns{0};
std::atomic<uint64_t> g_ahead_longest_ns{0};
// Run maxima of the two above (for the exit line, which says "the whole
// run").
std::atomic<uint64_t> g_under_run_longest_ns{0};
std::atomic<uint64_t> g_ahead_run_longest_ns{0};

void badd(B b, uint64_t n) {
    g_bc[b].fetch_add(n, RELAXED);
    g_bc_total[b].fetch_add(n, RELAXED);
}

// View locks this thread holds (with a guard: either switch on).
thread_local uint32_t t_depth = 0;
// Inside texevents' with_registry (either switch on).
thread_local uint32_t t_in_registry = 0;
// Holds not yet added to g_holds.
thread_local uint32_t t_takes = 0;
// The make under the hold now (viewhold_under_make).
thread_local std::optional<Make> t_made;
// 1: the texture made ahead for the making now (its Hosted's address; 0
// none) and whether a hold kept / a freed slot held.
thread_local size_t t_ahead = 0;
thread_local uint8_t t_ahead_why = 0;
// The last part mark of the hold now (VICIOUS_VIEW_HOLD), and its parts.
thread_local std::optional<Clock::time_point> t_last;
thread_local std::array<uint64_t, NP> t_parts{};
// The view made in the hold now (viewhold_view_made).
thread_local std::optional<ViewMade> t_view;
// cpu: the thread's cycle count at the hold's take.
thread_local uint64_t t_cycles = 0;
// VICIOUS_VIEW_OUTSIDE_LOCK=verify|1: the record key and resource identity
// the fetch ahead found (0: none), and the identity the making's own fetch
// found under the lock.
thread_local uint64_t t_prep_key = 0;
thread_local size_t t_prep_id = 0;
thread_local size_t t_under_id = 0;
thread_local bool t_prep_changed = false;

// The calling thread's CPU cycles (0 if not read).
uint64_t thread_cycles() {
    ULONG64 c = 0;
    return QueryThreadCycleTime(GetCurrentThread(), &c) ? uint64_t(c) : 0;
}

// The TSC's rate (cycle-time units per second), from the time since the
// first ask (none for the first half second).
std::optional<double> tsc_hz() {
    static const std::pair<uint64_t, Clock::time_point> start{__rdtsc(), Clock::now()};
    double seconds = std::chrono::duration<double>(Clock::now() - start.second).count();
    if (seconds < 0.5) return std::nullopt;
    uint64_t now = __rdtsc();
    return double(now > start.first ? now - start.first : 0) / seconds;
}

// ---------------------------------------------------------------- the fetch's own parts

constexpr std::array<std::string_view, VIEWHOLD_NS_SUB> SUB_NAMES = {
    "table read lock (wait)",
    "table write lock (wait)",
    "copy creation",
    "of it the card buffer",
    "upload memory made",
    "first upload (bytes read and queued)",
    "windows lock (wait)",
    "of creation the fed heap's lock (wait)",
};
// Parts whose thread CPU time is read (work; rare).
constexpr bool is_work(ViewHoldFetchPart s) {
    return s == ViewHoldFetchPart::Create || s == ViewHoldFetchPart::Card || s == ViewHoldFetchPart::UploadAlloc ||
           s == ViewHoldFetchPart::Copy;
}
constexpr size_t sub_index(ViewHoldFetchPart s) { return size_t(s); }

// A holder's site in our code: its file and line.
using HoldSite = std::pair<std::string_view, uint32_t>;

struct Behind {
    uint64_t wait;
    std::optional<std::tuple<HoldSite, bool, uint64_t>> holder;
};

thread_local bool t_sub_on = false;
thread_local std::array<uint64_t, VIEWHOLD_NS_SUB> t_subs{};
// Thread cycles of the work parts of the fetch now.
thread_local std::array<uint64_t, VIEWHOLD_NS_SUB> t_subs_cpu{};
// The fetch now made a copy (ViewHoldFetchPart::Create reached).
thread_local bool t_created = false;
// The longest table-lock wait of the fetch now of 100 us+, and what it
// waited behind: the last hold of 100 us+ let go during it (its site, write
// or read, ns held), or none such (many short holds).
thread_local std::optional<Behind> t_behind;

// A fetch part under way.
struct SubT {
    ViewHoldFetchPart sub;
    Clock::time_point start;
    uint64_t cycles;
};

std::string subs_text(const std::array<uint64_t, VIEWHOLD_NS_SUB>& s) {
    std::string out;
    for (size_t i = 0; i < VIEWHOLD_NS_SUB; i++) {
        if (s[i] < 1'000) continue;
        if (!out.empty()) out += ", ";
        out += std::format("{} {:.3f} ms", SUB_NAMES[i], double(s[i]) / 1e6);
    }
    return out.empty() ? std::string("none over 1 us") : out;
}

// ---- the copy table's holders (the shadow's buffers / buffers_mut)

// The last hold of the copy table of 100 us+ let go: site, write, ns, when.
struct TableHold {
    HoldSite site;
    bool write;
    uint64_t ns;
    Clock::time_point at;
};
std::mutex g_table_last_lock;
std::optional<TableHold> g_table_last;

// Holders of the copy table by site: holds of 1 ms+ (n, ns, longest), and
// fetches of 1 ms+ that waited behind one of theirs (n, ns waited).
struct Holder {
    HoldSite site;
    bool write;
    uint64_t long_n = 0;
    uint64_t long_ns = 0;
    uint64_t longest = 0;
    uint64_t behind_n = 0;
    uint64_t behind_ns = 0;
};
std::mutex g_holders_lock;
std::vector<Holder> g_holders;
// Fetches of 1 ms+ whose table wait was behind no hold of 100 us+ (many
// short ones), and their wait.
std::atomic<uint64_t> g_behind_short[2];

template <typename F>
void holder_add(HoldSite site, bool write, F&& f) {
    std::lock_guard g(g_holders_lock);
    for (Holder& h : g_holders) {
        if (h.site == site && h.write == write) {
            f(h);
            return;
        }
    }
    if (g_holders.size() >= 32) return;
    Holder h{site, write};
    f(h);
    g_holders.push_back(h);
}

// A table wait of `ns` from `began`: what it waited behind, kept if the
// fetch's longest.
void behind_note(Clock::time_point began, uint64_t ns) {
    if (t_behind && t_behind->wait >= ns) return;
    std::optional<TableHold> last;
    {
        std::lock_guard g(g_table_last_lock);
        last = g_table_last;
    }
    Behind b{ns, std::nullopt};
    if (last && last->at >= began) b.holder = std::tuple{last->site, last->write, last->ns};
    t_behind = b;
}

std::optional<SubT> sub(ViewHoldFetchPart s) {
    if (!(viewhold_hold_on() || viewhold_outside_ahead() || bufahead_on()) || !t_sub_on) return std::nullopt;
    if (s == ViewHoldFetchPart::Create) t_created = true;
    if (!(viewhold_hold_on() || bufahead_on())) return std::nullopt;
    uint64_t cycles = is_work(s) ? thread_cycles() : 0;
    return SubT{s, Clock::now(), cycles};
}

void sub_end(const SubT& t) {
    uint64_t ns = elapsed_ns(t.start);
    t_subs[sub_index(t.sub)] += ns;
    if (t.cycles != 0) {
        uint64_t now = thread_cycles();
        t_subs_cpu[sub_index(t.sub)] += now > t.cycles ? now - t.cycles : 0;
    }
    if ((t.sub == ViewHoldFetchPart::TableRead || t.sub == ViewHoldFetchPart::TableWrite) && ns >= 100'000)
        behind_note(t.start, ns);
}

// ---- one fetch

// Fetches of 1 ms+ (VICIOUS_VIEW_HOLD): count, of them ahead of the lock,
// wall ns, parts summed, work parts' CPU cycles summed.
std::atomic<uint64_t> g_fetch1_n{0};
std::atomic<uint64_t> g_fetch1_ahead{0};
std::atomic<uint64_t> g_fetch1_ns{0};
std::atomic<uint64_t> g_fetch1_subs[VIEWHOLD_NS_SUB];
std::atomic<uint64_t> g_fetch1_cpu[VIEWHOLD_NS_SUB];
std::atomic<uint64_t> g_fetch_longest_ns{0};

struct FetchDetail {
    uint64_t ns;
    bool ahead;
    std::string thread;
    std::array<uint64_t, VIEWHOLD_NS_SUB> subs;
    std::array<uint64_t, VIEWHOLD_NS_SUB> cpu;
    std::optional<Behind> behind;
};
std::mutex g_fetch_longest_lock;
std::optional<FetchDetail> g_fetch_longest;

// The calling thread as the log names it (`name ThreadId(nn)`).
std::string thread_text() { return vicious::core::log_thread_text(); }

std::string_view file_name(std::string_view path) {
    size_t at = path.find_last_of("/\\");
    return at == std::string_view::npos ? path : path.substr(at + 1);
}

// Wall and CPU of the work parts, and the waits, as text.
std::string split_text(const std::array<uint64_t, VIEWHOLD_NS_SUB>& subs,
                       const std::array<uint64_t, VIEWHOLD_NS_SUB>& cpu, uint64_t wall) {
    auto ms = [](uint64_t ns) { return double(ns) / 1e6; };
    std::optional<double> hz = tsc_hz();
    auto on_cpu = [&](ViewHoldFetchPart p) {
        return hz ? std::format("{:.3f} ms on the CPU", double(cpu[sub_index(p)]) / *hz * 1e3)
                  : std::string("CPU not read yet");
    };
    using S = ViewHoldFetchPart;
    uint64_t waits = subs[sub_index(S::TableRead)] + subs[sub_index(S::TableWrite)] +
                     subs[sub_index(S::WindowsLock)] + subs[sub_index(S::FedLock)];
    uint64_t top = subs[sub_index(S::TableRead)] + subs[sub_index(S::TableWrite)] + subs[sub_index(S::WindowsLock)] +
                   subs[sub_index(S::Create)] + subs[sub_index(S::UploadAlloc)] + subs[sub_index(S::Copy)];
    return std::format(
        "WAITING {:.3f} ms (table read lock {:.3f}, table write lock {:.3f}, windows lock {:.3f}, fed heap lock "
        "{:.3f}); WORK: copy creation {:.3f} ms ({}), of it card buffer {:.3f} ms ({}), upload memory {:.3f} ms ({}), "
        "first upload {:.3f} ms ({}); the rest (record, handle, table search, other) {:.3f} ms",
        ms(waits), ms(subs[sub_index(S::TableRead)]), ms(subs[sub_index(S::TableWrite)]),
        ms(subs[sub_index(S::WindowsLock)]), ms(subs[sub_index(S::FedLock)]), ms(subs[sub_index(S::Create)]),
        on_cpu(S::Create), ms(subs[sub_index(S::Card)]), on_cpu(S::Card), ms(subs[sub_index(S::UploadAlloc)]),
        on_cpu(S::UploadAlloc), ms(subs[sub_index(S::Copy)]), on_cpu(S::Copy), ms(wall > top ? wall - top : 0));
}

std::string behind_text(const std::optional<Behind>& b) {
    if (!b) return "no table wait of 100 us+";
    if (!b->holder)
        return std::format("its table wait {:.3f} ms was behind no hold of 100 us+ (many short ones)",
                           double(b->wait) / 1e6);
    const auto& [site, write, held] = *b->holder;
    return std::format("its table wait {:.3f} ms was behind a {} hold of {:.3f} ms at {}:{}", double(b->wait) / 1e6,
                       write ? "write" : "read", double(held) / 1e6, file_name(site.first), site.second);
}

// The fetch line (VICIOUS_VIEW_HOLD).
void fetch_line(std::string_view when) {
    auto ms = [](uint64_t ns) { return double(ns) / 1e6; };
    uint64_t n = g_fetch1_n.exchange(0, RELAXED);
    uint64_t ahead = g_fetch1_ahead.exchange(0, RELAXED);
    uint64_t wall = g_fetch1_ns.exchange(0, RELAXED);
    std::array<uint64_t, VIEWHOLD_NS_SUB> subs{}, cpu{};
    for (size_t i = 0; i < VIEWHOLD_NS_SUB; i++) {
        subs[i] = g_fetch1_subs[i].exchange(0, RELAXED);
        cpu[i] = g_fetch1_cpu[i].exchange(0, RELAXED);
    }
    g_fetch_longest_ns.store(0, RELAXED);
    std::optional<FetchDetail> longest;
    {
        std::lock_guard g(g_fetch_longest_lock);
        longest = std::exchange(g_fetch_longest, std::nullopt);
    }
    uint64_t short0 = g_behind_short[0].exchange(0, RELAXED);
    uint64_t short1 = g_behind_short[1].exchange(0, RELAXED);
    std::vector<Holder> holders;
    {
        std::lock_guard g(g_holders_lock);
        holders = std::exchange(g_holders, {});
    }
    std::stable_sort(holders.begin(), holders.end(), [](const Holder& a, const Holder& b) {
        return b.behind_ns + b.long_ns < a.behind_ns + a.long_ns;
    });
    std::string holders_text;
    for (size_t i = 0; i < holders.size() && i < 6; i++) {
        const Holder& h = holders[i];
        if (i) holders_text += "; ";
        holders_text += std::format(
            "{}:{} {} holds of 1 ms+ {} ({:.3f} ms, longest {:.3f} ms), fetches of 1 ms+ waiting behind it {} ({:.3f} "
            "ms)",
            file_name(h.site.first), h.site.second, h.write ? "write" : "read", h.long_n, ms(h.long_ns),
            ms(h.longest), h.behind_n, ms(h.behind_ns));
    }
    std::string longest_text =
        longest ? std::format("{:.3f} ms {} (thread {}): {}; {}", ms(longest->ns),
                              longest->ahead ? "ahead of the lock" : "under the view lock", longest->thread,
                              split_text(longest->subs, longest->cpu, longest->ns), behind_text(longest->behind))
                : std::string("none of 1 ms+");
    logf(Level::Info, TARGET,
         "view hold fetch split (VICIOUS_VIEW_HOLD) {}: resource fetches of 1 ms+ {} ({} of them ahead of the lock), "
         "{:.3f} ms: {}; behind short table holds only {} ({:.3f} ms); COPY TABLE HOLDERS: {}; LONGEST FETCH {}",
         when, n, ahead, ms(wall), split_text(subs, cpu, wall), short0, ms(short1),
         holders_text.empty() ? std::string("no hold of 1 ms+ and no wait behind one") : holders_text, longest_text);
}

// ---------------------------------------------------------------- VICIOUS_VIEW_OUTSIDE_LOCK

enum O : size_t {
    // Under the lock: makings whose resource fetch took 1 ms+ (report: what 1
    // moves; verify/1: must be near 0), their fetch ns; all fetch ns.
    UnderSlow,
    UnderSlowNs,
    UnderNs,
    // Ahead: fetches, their ns, those of 1 ms+, their ns; records skipped
    // (slot unchanged, by its key).
    Ahead,
    OAheadNs,
    AheadSlow,
    AheadSlowNs,
    Skipped,
    // verify|1: the record changed between the read ahead and the lock (the
    // making made from the new one, as always).
    Changed,
    // Must be zero: the making's own fetch found another resource than the
    // fetch ahead, its record unchanged.
    Differs,
    // verify|1: compares made (same record, both fetched).
    Compared,
    // Must be zero: a fetch ahead with a view lock or the registry held.
    OAheadUnderLock,
    // Fetches ahead that made a copy / found it made; their table-lock waits
    // (ns); records skipped because this thread fetched the same record ahead
    // lately (viewhold_ahead_seen).
    AheadMadeNew,
    AheadFoundMade,
    AheadTableWaitNs,
    SeenSkip,
    ON,
};

std::atomic<uint64_t> g_oc[ON];
std::atomic<uint64_t> g_oc_total[ON];
std::atomic<uint64_t> g_out_longest_under{0};
std::atomic<uint64_t> g_out_longest_ahead{0};
// The run's own maxima of the two above (the 5 s ones are swapped to 0 by
// each line).
std::atomic<uint64_t> g_out_run_longest_under{0};
std::atomic<uint64_t> g_out_run_longest_ahead{0};

// Hot counters of this thread not yet added (hot_add), and adds.
thread_local std::array<uint64_t, ON> t_hot{};
thread_local uint32_t t_hot_n = 0;
// VICIOUS_VIEW_OUTSIDE_LOCK=verify|1: records this thread fetched ahead
// lately (key, frame), by a hash of the key.
thread_local std::vector<std::pair<uint64_t, uint64_t>> t_seen;

// Counts of every fetch ahead or skip: added to the shared counters per
// thread in steps of 256 (no shared cache line per record; at exit up to 255
// a thread may be missing).
void hot_add(O o, uint64_t n) {
    t_hot[o] += n;
    if (++t_hot_n >= 256) {
        for (size_t i = 0; i < ON; i++) {
            if (t_hot[i] == 0) continue;
            g_oc[i].fetch_add(t_hot[i], RELAXED);
            g_oc_total[i].fetch_add(t_hot[i], RELAXED);
        }
        t_hot = {};
        t_hot_n = 0;
    }
}

void oadd(O o, uint64_t n) {
    g_oc[o].fetch_add(n, RELAXED);
    g_oc_total[o].fetch_add(n, RELAXED);
}

// The per-thread seen cache on (VICIOUS_VIEW_OUTSIDE_LOCK_SEEN, default on
// with verify|1; 0 off).
bool seen_on() {
    static const bool v = trimmed("VICIOUS_VIEW_OUTSIDE_LOCK_SEEN") != "0";
    return v;
}

constexpr size_t SEEN_SLOTS = 1024;
// A record fetched ahead this many frames ago is fetched again (its copy may
// have been let go; the making under the lock fetches it anyway).
constexpr uint64_t SEEN_FRAMES = 60;

// verify|1: the fetch ahead of `key` found its resource.
void seen_note(uint64_t key) {
    if (!seen_on()) return;
    uint64_t frame = mirror::frame_current();
    if (t_seen.empty()) t_seen.resize(SEEN_SLOTS, {0, 0});
    t_seen[viewhold_seen_slot(key)] = {key, frame};
}

// ---------------------------------------------------------------- the hold

// A wait of 5 ms+ for lock `lock` at `site`: counted; the longest kept with
// the last hold of 1 ms+ let go on that lock (most likely the one waited
// behind; with several waiters, a chain).
uint8_t class_code(uint32_t site);

void waited_long(uint32_t site, uint32_t lock, uint64_t ns) {
    g_waits5[site].fetch_add(1, RELAXED);
    if (ns >= BOUNDS_NS[3]) g_waits100[site].fetch_add(1, RELAXED);
    if (mirror::atomic_raise(g_wait_longest_ns, ns) < ns) {
        Wait w{ns, site, class_code(site), thread_text(), lock,
               g_last_release[std::min<uint32_t>(lock, 64)].load(RELAXED)};
        std::lock_guard g(g_wait_longest_lock);
        if (!g_wait_longest || g_wait_longest->ns < ns) g_wait_longest = std::move(w);
    }
}

// A packed g_last_release as text.
std::string release_text(uint64_t v) {
    if (v == 0) return "no hold of 1 ms+ let go on that lock before";
    size_t site = size_t((v >> 5) & 7);
    size_t cls = size_t(v & 31);
    return std::format("the last hold of 1 ms+ let go there: {:.3f} ms at {} on {}", double(v >> 8) / 1e3,
                       site < SITES ? SITE_NAMES[site] : std::string_view("?"),
                       cls < CLASS_NAMES.size() ? CLASS_NAMES[cls] : std::string_view("?"));
}

// The calling thread's class: the submit split's sort, else the title's
// thread sort, else inferred from the site (an index in CLASS_NAMES).
uint8_t class_code(uint32_t site) {
    int32_t c = vicious_gpu_split_this_class();
    if (c >= 1 && c <= 5) return uint8_t(c - 1);
    // (wcdemand: main, render, recording, submit, job, other title, unsorted.)
    size_t w = vicious_gpu_wcdemand_thread_class();
    if (w < 6) return uint8_t(5 + w);
    switch (ViewHoldSite(site)) {
    case ViewHoldSite::MakeDrain:
    case ViewHoldSite::Unmake:
        return 11;
    case ViewHoldSite::MakeDraw:
        return 12;
    default:
        return 13;
    }
}

// ---------------------------------------------------------------- the line

// A view made, as text.
std::string view_text(const std::optional<ViewMade>& v) {
    if (!v) return "none made by `make` (a registry texture, structure, null or none)";
    std::string what = std::format("{} of {} format {}", v->kind < VK_NAMES.size() ? VK_NAMES[v->kind] : "?",
                                   v->source < SRC_NAMES.size() ? SRC_NAMES[v->source] : "?", v->format);
    if (v->dimension == 1 || v->height == 0)
        return std::format("{}, {:.2f} MB buffer", what, double(v->width) / 1048576.0);
    return std::format("{}, dimension {} {}x{}x{}", what, v->dimension, v->width, v->height, v->depth);
}

// Hold parts as text (ms each, those not 0).
std::string parts_text(const std::array<uint64_t, NP + 1>& p) {
    std::string out;
    for (size_t i = 0; i <= NP; i++) {
        if (p[i] < 1'000) continue;
        if (!out.empty()) out += ", ";
        out += std::format("{} {:.3f} ms", PART_NAMES[i], double(p[i]) / 1e6);
    }
    return out.empty() ? std::string("none over 1 us") : out;
}

Clock::time_point epoch() {
    static const Clock::time_point at = Clock::now();
    return at;
}

std::atomic<uint64_t> g_line_frame{0};
std::mutex g_line_at_lock;
std::optional<Clock::time_point> g_line_at;

void line(bool exit) {
    Clock::time_point now = Clock::now();
    double secs = 0;
    {
        std::lock_guard g(g_line_at_lock);
        Clock::time_point from = g_line_at ? *g_line_at : epoch();
        secs = std::chrono::duration<double>(now > from ? now - from : Clock::duration::zero()).count();
        g_line_at = now;
    }
    uint64_t frame = mirror::frame_current();
    uint64_t before = g_line_frame.exchange(frame, RELAXED);
    uint64_t frames = std::max<uint64_t>(frame > before ? frame - before : 0, 1);
    std::string_view when = exit ? "at exit, since the last line" : "the last 5 s";
    auto ms = [](uint64_t ns) { return double(ns) / 1e6; };
    if (viewhold_hold_on()) {
        uint64_t holds = g_holds.exchange(0, RELAXED);
        std::array<std::array<uint64_t, SITES>, 4> over{};
        for (size_t i = 0; i < 4; i++)
            for (size_t s = 0; s < SITES; s++) over[i][s] = g_over[i][s].exchange(0, RELAXED);
        uint64_t over_ns = g_over_ns.exchange(0, RELAXED);
        uint64_t with_make = g_over_with_make.exchange(0, RELAXED);
        uint64_t make_ns = g_over_make_ns.exchange(0, RELAXED);
        g_longest_ns.store(0, RELAXED);
        std::optional<Detail> longest;
        {
            std::lock_guard g(g_longest_lock);
            longest = std::exchange(g_longest, std::nullopt);
        }
        auto by_site = [](const std::array<uint64_t, SITES>& row) {
            std::string out;
            for (size_t s = 0; s < SITES; s++) {
                if (row[s] == 0) continue;
                if (!out.empty()) out += ", ";
                out += std::format("{} {}", SITE_NAMES[s], row[s]);
            }
            return out.empty() ? std::string("none") : out;
        };
        auto total = [](const std::array<uint64_t, SITES>& row) {
            uint64_t t = 0;
            for (uint64_t v : row) t += v;
            return t;
        };
        std::string longest_text;
        if (!longest) {
            longest_text = "no hold over 1 ms";
        } else {
            const Detail& d = *longest;
            std::string cpu = d.cpu ? std::format("CPU time of the thread in it {:.3f} ms ({:.0f} %)", ms(*d.cpu),
                                                  double(*d.cpu) * 100.0 / double(std::max<uint64_t>(d.ns, 1)))
                                    : std::string("CPU time not read (VICIOUS_VIEW_HOLD=cpu)");
            std::string make =
                d.make ? std::format("{:.3f} ms of it {} a registry texture {}x{}x{} {} levels format {} {:.2f} MB",
                                     ms(d.make->ns), d.make->here ? "making" : "waiting for another thread's make of",
                                     d.make->width, d.make->height, d.make->depth, d.make->levels, d.make->format,
                                     double(d.make->bytes) / 1048576.0)
                       : std::string("no registry texture made in it (0.000 ms)");
            longest_text = std::format(
                "{:.3f} ms at {} on {} (thread {}; its own take waited {:.3f} ms); {}; parts: {}; fetch parts: {}; "
                "view: {}; {}",
                ms(d.ns), SITE_NAMES[d.site], d.cls, d.thread, ms(d.waited), cpu, parts_text(d.parts),
                subs_text(d.subs), view_text(d.view), make);
        }
        logf(Level::Info, TARGET,
             "view hold (VICIOUS_VIEW_HOLD) {} ({:.1f} s, {} frames): {} holds (counted per thread in steps of 256); "
             "over 1 ms {} ({}), over 5 ms {} ({}), over 20 ms {} ({}), over 100 ms {} ({}); held in holds over 1 ms "
             "{:.3f} ms, of them {} with a registry texture made or waited for, {:.3f} ms of that; LONGEST {}",
             when, secs, frames, holds, total(over[0]), by_site(over[0]), total(over[1]), by_site(over[1]),
             total(over[2]), by_site(over[2]), total(over[3]), by_site(over[3]), ms(over_ns), with_make, ms(make_ns),
             longest_text);
        // Holds over 5 ms by part; waits over 5 ms and the longest wait.
        uint64_t n5 = g_over5_n.exchange(0, RELAXED);
        std::array<uint64_t, NP + 1> parts5{};
        for (size_t i = 0; i <= NP; i++) parts5[i] = g_over5_parts[i].exchange(0, RELAXED);
        std::array<uint64_t, SITES> w5{}, w100{};
        for (size_t s = 0; s < SITES; s++) {
            w5[s] = g_waits5[s].exchange(0, RELAXED);
            w100[s] = g_waits100[s].exchange(0, RELAXED);
        }
        g_wait_longest_ns.store(0, RELAXED);
        std::optional<Wait> wait;
        {
            std::lock_guard g(g_wait_longest_lock);
            wait = std::exchange(g_wait_longest, std::nullopt);
        }
        std::string wait_text =
            wait ? std::format("{:.3f} ms by {} on {} (thread {}) for {}; {}", ms(wait->ns), SITE_NAMES[wait->site],
                               wait->cls < CLASS_NAMES.size() ? CLASS_NAMES[wait->cls] : std::string_view("?"),
                               wait->thread,
                               wait->lock >= 64 ? std::string("the whole lock") : std::format("stripe {}", wait->lock),
                               release_text(wait->behind))
                 : std::string("no wait over 5 ms");
        std::string kinds_text;
        for (size_t k = 0; k < 7; k++) {
            uint64_t v = g_over5_kind[k].exchange(0, RELAXED);
            if (v == 0) continue;
            if (!kinds_text.empty()) kinds_text += ", ";
            kinds_text += std::format("{} {}", VK_NAMES[k], v);
        }
        uint64_t cpu5 = g_over5_cpu_ns.exchange(0, RELAXED);
        uint64_t wall5 = g_over5_wall_ns.exchange(0, RELAXED);
        uint64_t off5 = g_over5_off_cpu.exchange(0, RELAXED);
        std::string cpu_text =
            hold_mode() == 2
                ? std::format("on the CPU {:.3f} of {:.3f} ms ({:.0f} %), {} of them under half on the CPU (a wait or "
                              "preemption)",
                              ms(cpu5), ms(wall5), double(cpu5) * 100.0 / double(std::max<uint64_t>(wall5, 1)), off5)
                : std::string("CPU time not read (VICIOUS_VIEW_HOLD=cpu)");
        logf(Level::Info, TARGET,
             "view hold (VICIOUS_VIEW_HOLD) {}: holds over 5 ms {}, by the view made: {}; {}; their time by part: {}; "
             "WAITS for the take over 5 ms {} ({}), over 100 ms {} ({}); LONGEST WAIT {}",
             when, n5, kinds_text.empty() ? std::string("none") : kinds_text, cpu_text, parts_text(parts5), total(w5),
             by_site(w5), total(w100), by_site(w100), wait_text);
        fetch_line(when);
        if (exit)
            logf(Level::Info, TARGET,
                 "view hold (VICIOUS_VIEW_HOLD): summary at exit: the longest hold of the run {:.3f} ms",
                 ms(g_longest_run_ns.load(RELAXED)));
    }
    uint8_t m = viewhold_before_mode();
    if (m != 0) {
        std::array<uint64_t, BN> c{};
        for (size_t i = 0; i < BN; i++) c[i] = exit ? g_bc_total[i].load(RELAXED) : g_bc[i].exchange(0, RELAXED);
        uint64_t under_long = g_under_longest_ns.exchange(0, RELAXED);
        uint64_t ahead_long = g_ahead_longest_ns.exchange(0, RELAXED);
        if (exit) {
            under_long = std::max(g_under_run_longest_ns.load(RELAXED), under_long);
            ahead_long = std::max(g_ahead_run_longest_ns.load(RELAXED), ahead_long);
        }
        std::string_view what = exit ? "at exit, the whole run" : when;
        if (m == 1)
            logf(Level::Info, TARGET,
                 "tex before lock (VICIOUS_TEX_BEFORE_LOCK=report) {}: makings that made a registry texture under the "
                 "view lock (would be moved by =1) {} taking {:.3f} ms, longest {:.3f} ms; makings that waited under "
                 "the lock for another thread's make of it {} taking {:.3f} ms; view lock taken while holding the "
                 "registry {} (must be zero)",
                 what, c[UnderMade], ms(c[UnderMadeNs]), ms(under_long), c[UnderWaited], ms(c[UnderWaitedNs]),
                 c[Inversion]);
        else
            logf(Level::Info, TARGET,
                 "tex before lock (VICIOUS_TEX_BEFORE_LOCK=1) {}: records read ahead {}, registry textures found "
                 "unmade {}; made ahead (no lock held) {} taking {:.3f} ms, longest {:.3f} ms; found being made by "
                 "another {} waiting {:.3f} ms; made ahead and used by the making {}; unused: a hold kept the old "
                 "texture (the drain uses it) {}, a freed slot held {}, other {} (must be zero); still made under the "
                 "lock {} taking {:.3f} ms (must be zero; a record written between the read ahead and the lock can "
                 "make one), waited under the lock for another's make {} taking {:.3f} ms; made ahead under a view "
                 "lock or the registry {} (must be zero); view lock taken while holding the registry {} (must be "
                 "zero)",
                 what, c[Peeks], c[Found], c[AheadMade], ms(c[AheadNs]), ms(ahead_long), c[AheadWaited],
                 ms(c[AheadWaitedNs]), c[Used], c[UnusedKept], c[UnusedFreed], c[UnusedOther], c[UnderMade],
                 ms(c[UnderMadeNs]), c[UnderWaited], ms(c[UnderWaitedNs]), c[BAheadUnderLock], c[Inversion]);
    }
    uint8_t om = viewhold_outside_mode();
    if (om != 0) {
        std::array<uint64_t, ON> c{};
        for (size_t i = 0; i < ON; i++) c[i] = exit ? g_oc_total[i].load(RELAXED) : g_oc[i].exchange(0, RELAXED);
        uint64_t under_long = g_out_longest_under.exchange(0, RELAXED);
        uint64_t ahead_long = g_out_longest_ahead.exchange(0, RELAXED);
        // At exit: the run's own maxima (counts are run totals already).
        if (exit) {
            under_long = std::max(g_out_run_longest_under.load(RELAXED), under_long);
            ahead_long = std::max(g_out_run_longest_ahead.load(RELAXED), ahead_long);
        }
        std::string_view what = exit ? "at exit, the whole run (longest = run maximum)" : when;
        uint64_t inversions = g_bc_total[Inversion].load(RELAXED);
        if (om == 1)
            logf(Level::Info, TARGET,
                 "view outside lock (VICIOUS_VIEW_OUTSIDE_LOCK=report) {}: resource fetch under the view lock {:.3f} "
                 "ms in all; makings whose fetch took 1 ms+ (would be moved by =1) {} taking {:.3f} ms, longest "
                 "{:.3f} ms",
                 what, ms(c[UnderNs]), c[UnderSlow], ms(c[UnderSlowNs]), ms(under_long));
        else
            logf(Level::Info, TARGET,
                 "view outside lock (VICIOUS_VIEW_OUTSIDE_LOCK={}) {}: fetched ahead (no lock held) {} taking {:.3f} "
                 "ms, of 1 ms+ {} taking {:.3f} ms, longest {:.3f} ms; records skipped (slot shows them) {}; under "
                 "the lock: fetch {:.3f} ms in all, of 1 ms+ {} taking {:.3f} ms, longest {:.3f} ms (should be near "
                 "0); record changed between the read ahead and the lock {} (made from the new one); compared {}, the "
                 "making's resource differs from the one fetched ahead {} (must be zero); fetched ahead under a view "
                 "lock or the registry {} (must be zero); view lock taken while holding the registry {} in the run "
                 "(must be zero); fetches ahead that made a copy {} / found it made {}, their table-lock waits {:.3f} "
                 "ms; records skipped as fetched ahead by this thread lately (VICIOUS_VIEW_OUTSIDE_LOCK_SEEN, {}) {} "
                 "(hot counts added per thread in steps of 256)",
                 om == 2 ? "verify" : "1", what, c[Ahead], ms(c[OAheadNs]), c[AheadSlow], ms(c[AheadSlowNs]),
                 ms(ahead_long), c[Skipped], ms(c[UnderNs]), c[UnderSlow], ms(c[UnderSlowNs]), ms(under_long),
                 c[Changed], c[Compared], c[Differs], c[OAheadUnderLock], inversions, c[AheadMadeNew],
                 c[AheadFoundMade], ms(c[AheadTableWaitNs]), seen_on() ? "on" : "off", c[SeenSkip]);
    }
}

void line_at_exit() { line(true); }

// The first switch on: the reporting thread and the exit line.
void started() {
    static std::once_flag once;
    std::call_once(once, [] {
        (void)epoch();
        mirror::on_exit(line_at_exit);
        try {
            std::thread([] {
                SetThreadDescription(GetCurrentThread(), L"vicious-viewhold-report");
                for (;;) {
                    std::this_thread::sleep_for(std::chrono::seconds(5));
                    line(false);
                }
            }).detach();
        } catch (const std::exception& e) {
            logf(Level::Warn, TARGET,
                 "VICIOUS_VIEW_HOLD / VICIOUS_TEX_BEFORE_LOCK: no report thread (line at exit only) error={}",
                 e.what());
        }
    });
}

}  // namespace

// ---------------------------------------------------------------- switches

bool viewhold_hold_on() { return hold_mode() != 0; }

uint8_t viewhold_outside_mode() {
    static const uint8_t m = [] {
        std::string v = trimmed("VICIOUS_VIEW_OUTSIDE_LOCK");
        uint8_t picked = 0;
        if (v.empty() || v == "0" || v == "off")
            picked = 0;
        else if (v == "report")
            picked = 1;
        else if (v == "verify")
            picked = 2;
        else if (v == "1" || v == "on")
            picked = 3;
        else
            logf(Level::Warn, TARGET, "VICIOUS_VIEW_OUTSIDE_LOCK: report, verify or 1; anything else is off value={}",
                 views_quoted(v));
        if (picked != 0) {
            static constexpr std::array<std::string_view, 4> NAMES = {"", "report", "verify", "1"};
            logf(Level::Info, TARGET, "VICIOUS_VIEW_OUTSIDE_LOCK={}: {}; an INFO line every 5 s and at exit",
                 NAMES[picked],
                 picked == 1 ? "the resource fetch (host copy, buffer copy, placed texture) of view makings timed "
                               "under the view lock (no change)"
                             : "a view making's resource is fetched (made on first use) before the view lock is "
                               "taken, with no lock held; the view is made under the lock as before");
            started();
        }
        return picked;
    }();
    return m;
}

bool viewhold_outside_ahead() { return viewhold_outside_mode() >= 2; }

uint8_t viewhold_before_mode() {
    static const uint8_t m = [] {
        std::string v = trimmed("VICIOUS_TEX_BEFORE_LOCK");
        uint8_t picked = 0;
        if (v.empty() || v == "0" || v == "off")
            picked = 0;
        else if (v == "report")
            picked = 1;
        else if (v == "1" || v == "on")
            picked = 2;
        else
            logf(Level::Warn, TARGET, "VICIOUS_TEX_BEFORE_LOCK: report or 1; anything else is off value={}",
                 views_quoted(v));
        if (picked != 0) {
            logf(Level::Info, TARGET, "VICIOUS_TEX_BEFORE_LOCK={}: {}; an INFO line every 5 s and at exit",
                 picked == 2 ? "1" : "report",
                 picked == 2
                     ? "a registry texture a making will show is made before the view lock is taken, with no lock held"
                     : "makes of registry textures under the view lock counted (no change)");
            started();
        }
        return picked;
    }();
    return m;
}

bool viewhold_before_lock() { return viewhold_before_mode() == 2; }

bool viewhold_any() { return viewhold_hold_on() || viewhold_before_mode() != 0 || viewhold_outside_mode() != 0; }

// ---------------------------------------------------------------- the view made

bool viewhold_wants_view() { return viewhold_hold_on() && t_depth > 0; }

void viewhold_view_made(const ViewMade& view) { t_view = view; }

void viewhold_view_source(uint8_t source) {
    if (t_view) t_view->source = source;
}

// ---------------------------------------------------------------- the fetch's own parts

std::pair<uint64_t, uint64_t> viewhold_sub_kept(ViewHoldFetchPart part) {
    (void)base();
    std::optional<SubT> t = sub(part);
    if (!t) return {0, 0};
    return {token(t->start), t->cycles};
}

void viewhold_sub_kept_end(ViewHoldFetchPart part, uint64_t began, uint64_t cycles) {
    if (began != 0) sub_end(SubT{part, from_token(began), cycles});
}

void viewhold_subs_on(bool on) {
    t_sub_on = on;
    if (on) t_subs = {};
}

std::array<uint64_t, VIEWHOLD_NS_SUB> viewhold_subs_take() { return std::exchange(t_subs, {}); }

bool viewhold_holding() { return t_depth > 0; }

bool viewhold_table_timed() { return viewhold_hold_on(); }

void viewhold_table_let_go(std::string_view file, uint32_t line_, bool write, uint64_t ns) {
    if (ns < 100'000) return;
    Clock::time_point now = Clock::now();
    HoldSite site{file, line_};
    {
        std::lock_guard g(g_table_last_lock);
        g_table_last = TableHold{site, write, ns, now};
    }
    if (ns >= BOUNDS_NS[0])
        holder_add(site, write, [&](Holder& h) {
            h.long_n += 1;
            h.long_ns += ns;
            h.longest = std::max(h.longest, ns);
        });
}

bool viewhold_fetch_timer(vicious_gpu_viewhold_fetch* out) {
    if (!(viewhold_hold_on() || viewhold_outside_ahead())) return false;
    out->start = viewhold_hold_on() ? token(Clock::now()) : 0;
    out->outer_on = std::exchange(t_sub_on, true) ? 1 : 0;
    std::array<uint64_t, VIEWHOLD_NS_SUB> outer = std::exchange(t_subs, {});
    for (size_t i = 0; i < VIEWHOLD_NS_SUB; i++) out->outer[i] = outer[i];
    out->outer_created = std::exchange(t_created, false) ? 1 : 0;
    t_subs_cpu = {};
    t_behind.reset();
    return true;
}

void viewhold_fetch_end(const vicious_gpu_viewhold_fetch& fetch) {
    using S = ViewHoldFetchPart;
    std::array<uint64_t, VIEWHOLD_NS_SUB> subs = t_subs;
    bool created = t_created;
    // The hold's own account (its longest detail) keeps the fetch's parts.
    std::array<uint64_t, VIEWHOLD_NS_SUB> outer{};
    for (size_t i = 0; i < VIEWHOLD_NS_SUB; i++) outer[i] = fetch.outer[i] + subs[i];
    t_subs = outer;
    t_sub_on = fetch.outer_on != 0;
    t_created = fetch.outer_created != 0 || created;
    bool ahead = t_depth == 0;
    if (ahead && viewhold_outside_ahead()) {
        hot_add(created ? AheadMadeNew : AheadFoundMade, 1);
        uint64_t waited =
            subs[sub_index(S::TableRead)] + subs[sub_index(S::TableWrite)] + subs[sub_index(S::WindowsLock)];
        if (waited != 0) hot_add(AheadTableWaitNs, waited);
    }
    if (fetch.start == 0) return;
    uint64_t ns = elapsed_ns(from_token(fetch.start));
    if (ns < BOUNDS_NS[0]) return;
    std::array<uint64_t, VIEWHOLD_NS_SUB> cpu = std::exchange(t_subs_cpu, {});
    std::optional<Behind> behind = std::exchange(t_behind, std::nullopt);
    g_fetch1_n.fetch_add(1, RELAXED);
    if (ahead) g_fetch1_ahead.fetch_add(1, RELAXED);
    g_fetch1_ns.fetch_add(ns, RELAXED);
    for (size_t i = 0; i < VIEWHOLD_NS_SUB; i++) {
        if (subs[i] != 0) g_fetch1_subs[i].fetch_add(subs[i], RELAXED);
        if (cpu[i] != 0) g_fetch1_cpu[i].fetch_add(cpu[i], RELAXED);
    }
    if (behind) {
        if (behind->holder) {
            const auto& [site, write, _] = *behind->holder;
            uint64_t wait = behind->wait;
            holder_add(site, write, [&](Holder& h) {
                h.behind_n += 1;
                h.behind_ns += wait;
            });
        } else {
            g_behind_short[0].fetch_add(1, RELAXED);
            g_behind_short[1].fetch_add(behind->wait, RELAXED);
        }
    }
    if (mirror::atomic_raise(g_fetch_longest_ns, ns) < ns) {
        FetchDetail d{ns, ahead, thread_text(), subs, cpu, behind};
        std::lock_guard g(g_fetch_longest_lock);
        if (!g_fetch_longest || g_fetch_longest->ns < ns) g_fetch_longest = std::move(d);
    }
}

// ---------------------------------------------------------------- VICIOUS_VIEW_OUTSIDE_LOCK

bool viewhold_ahead_seen(uint64_t key) {
    if (!seen_on()) return false;
    uint64_t frame = mirror::frame_current();
    bool hit = false;
    if (!t_seen.empty()) {
        const auto& [k, f] = t_seen[viewhold_seen_slot(key)];
        hit = k == key && (frame > f ? frame - f : 0) < SEEN_FRAMES;
    }
    if (hit) hot_add(SeenSkip, 1);
    return hit;
}

void viewhold_outside_skipped() { hot_add(Skipped, 1); }

void viewhold_outside_fetched(uint64_t key, size_t id, uint64_t ns) {
    if (t_depth > 0 || t_in_registry > 0) oadd(OAheadUnderLock, 1);
    hot_add(Ahead, 1);
    hot_add(OAheadNs, ns);
    if (ns >= BOUNDS_NS[0]) {
        oadd(AheadSlow, 1);
        oadd(AheadSlowNs, ns);
    }
    if (ns > g_out_longest_ahead.load(RELAXED)) {
        mirror::atomic_raise(g_out_longest_ahead, ns);
        mirror::atomic_raise(g_out_run_longest_ahead, ns);
    }
    if (id != 0) seen_note(key);
    t_prep_key = key;
    t_prep_id = id;
}

void viewhold_record_read(uint64_t key) {
    if (viewhold_outside_ahead() && t_prep_id != 0 && t_prep_key != key) t_prep_changed = true;
}

void viewhold_fetched(size_t id) {
    if (viewhold_outside_ahead() && t_depth > 0 && t_under_id == 0) t_under_id = id;
}

void viewhold_outside_clear() {
    t_prep_key = 0;
    t_prep_id = 0;
    t_under_id = 0;
    t_prep_changed = false;
}

// ---------------------------------------------------------------- the hold

uint64_t viewhold_asking() { return viewhold_hold_on() ? token(Clock::now()) : 0; }

void viewhold_mark(ViewHoldPart part) {
    if (!timing()) return;
    if (!t_last) return;
    Clock::time_point now = Clock::now();
    t_parts[size_t(part)] += ns_between(*t_last, now);
    t_last = now;
}

bool viewhold_held(ViewHoldSite site, uint32_t lock, uint64_t asked, vicious_gpu_viewhold_guard* out) {
    if (!viewhold_any()) return false;
    std::optional<Clock::time_point> start;
    if (timing()) start = Clock::now();
    uint64_t waited = asked != 0 && start ? ns_between(from_token(asked), *start) : 0;
    uint32_t s = uint32_t(site);
    if (waited >= BOUNDS_NS[1]) waited_long(s, lock, waited);
    if (start) {
        t_last = start;
        t_parts = {};
        t_view.reset();
        t_under_id = 0;
        if (viewhold_hold_on()) {
            t_sub_on = true;
            t_subs = {};
        }
        if (hold_mode() == 2) t_cycles = thread_cycles();
    }
    if (t_in_registry > 0) {
        badd(Inversion, 1);
        static std::atomic<bool> said{false};
        if (!said.exchange(true, RELAXED))
            logf(Level::Error, TARGET,
                 "VICIOUS_TEX_BEFORE_LOCK/VICIOUS_VIEW_HOLD: a view lock was taken by a thread holding the texture "
                 "registry (order is view lock -> registry; said once, counted) site={}",
                 views_quoted(SITE_NAMES[s]));
    }
    t_depth += 1;
    t_made.reset();
    out->start = start ? token(*start) : 0;
    out->site = s;
    out->lock = lock;
    out->waited = waited;
    return true;
}

void viewhold_held_end(const vicious_gpu_viewhold_guard& held) {
    t_depth = t_depth > 0 ? t_depth - 1 : 0;
    std::optional<Make> made = std::exchange(t_made, std::nullopt);
    if (held.start == 0) return;
    t_last.reset();
    uint64_t ns = elapsed_ns(from_token(held.start));
    std::optional<ViewMade> view = std::exchange(t_view, std::nullopt);
    std::array<uint64_t, VIEWHOLD_NS_SUB> subs{};
    if (viewhold_hold_on()) {
        t_sub_on = false;
        subs = std::exchange(t_subs, {});
    }
    // VICIOUS_VIEW_OUTSIDE_LOCK: the fetch under the lock; verify|1 the
    // compare with the fetch ahead.
    uint8_t om = viewhold_outside_mode();
    if (om != 0) {
        uint64_t fetch = t_parts[size_t(ViewHoldPart::Fetch)];
        hot_add(UnderNs, fetch);
        if (fetch >= BOUNDS_NS[0]) {
            oadd(UnderSlow, 1);
            oadd(UnderSlowNs, fetch);
        }
        mirror::atomic_raise(g_out_longest_under, fetch);
        mirror::atomic_raise(g_out_run_longest_under, fetch);
        if (om >= 2) {
            size_t prep = t_prep_id;
            size_t under = std::exchange(t_under_id, 0);
            if (std::exchange(t_prep_changed, false)) {
                oadd(Changed, 1);
            } else if (prep != 0 && under != 0) {
                oadd(Compared, 1);
                if (prep != under) oadd(Differs, 1);
            }
            t_prep_id = 0;
        }
    }
    if (!viewhold_hold_on()) return;
    std::optional<uint64_t> cpu;
    if (hold_mode() == 2) {
        uint64_t now = thread_cycles();
        uint64_t c = now > t_cycles ? now - t_cycles : 0;
        if (std::optional<double> hz = tsc_hz()) cpu = uint64_t(double(c) / *hz * 1e9);
    }
    if (++t_takes >= 256) {
        g_holds.fetch_add(t_takes, RELAXED);
        t_takes = 0;
    }
    if (ns < BOUNDS_NS[0]) return;
    uint8_t cls = class_code(held.site);
    g_last_release[std::min<uint32_t>(held.lock, 64)].store(
        (std::min<uint64_t>(ns / 1000, uint64_t(1) << 55) << 8) | (uint64_t(held.site) << 5) | uint64_t(cls),
        RELAXED);
    std::array<uint64_t, NP + 1> parts{};
    uint64_t sum = 0;
    for (size_t i = 0; i < NP; i++) {
        parts[i] = t_parts[i];
        sum += t_parts[i];
    }
    parts[NP] = ns > sum ? ns - sum : 0;
    if (ns >= BOUNDS_NS[1]) {
        g_over5_n.fetch_add(1, RELAXED);
        for (size_t i = 0; i <= NP; i++) g_over5_parts[i].fetch_add(parts[i], RELAXED);
        g_over5_kind[std::min<size_t>(view ? view->kind : 0, 6)].fetch_add(1, RELAXED);
        if (cpu) {
            g_over5_cpu_ns.fetch_add(*cpu, RELAXED);
            g_over5_wall_ns.fetch_add(ns, RELAXED);
            if (*cpu < ns / 2) g_over5_off_cpu.fetch_add(1, RELAXED);
        }
    }
    for (size_t i = 0; i < BOUNDS_NS.size(); i++)
        if (ns >= BOUNDS_NS[i]) g_over[i][held.site].fetch_add(1, RELAXED);
    g_over_ns.fetch_add(ns, RELAXED);
    if (made) {
        g_over_with_make.fetch_add(1, RELAXED);
        g_over_make_ns.fetch_add(made->ns, RELAXED);
    }
    mirror::atomic_raise(g_longest_run_ns, ns);
    if (mirror::atomic_raise(g_longest_ns, ns) < ns) {
        Detail d{ns, held.site, CLASS_NAMES[cls], thread_text(), made, parts, held.waited, view, cpu, subs};
        std::lock_guard g(g_longest_lock);
        if (!g_longest || g_longest->ns < ns) g_longest = std::move(d);
    }
}

bool viewhold_in_registry() {
    if (!viewhold_any()) return false;
    t_in_registry += 1;
    return true;
}

void viewhold_in_registry_end() { t_in_registry = t_in_registry > 0 ? t_in_registry - 1 : 0; }

// ---------------------------------------------------------------- makes under the lock

bool viewhold_time_make(bool unmade) { return unmade && viewhold_any() && t_depth > 0; }

void viewhold_under_make(uint64_t ns, bool here, const D3D12_RESOURCE_DESC& desc, std::optional<uint64_t> bytes) {
    if (here) {
        badd(UnderMade, 1);
        badd(UnderMadeNs, ns);
        mirror::atomic_raise(g_under_longest_ns, ns);
        mirror::atomic_raise(g_under_run_longest_ns, ns);
    } else {
        badd(UnderWaited, 1);
        badd(UnderWaitedNs, ns);
    }
    // (More than one in a hold: the ns added, the last texture's shape.)
    uint64_t total = (t_made ? t_made->ns : 0) + ns;
    t_made = Make{total,
                  here,
                  desc.Width,
                  desc.Height,
                  desc.DepthOrArraySize,
                  desc.MipLevels,
                  int32_t(desc.Format),
                  bytes.value_or(0)};
}

// ---------------------------------------------------------------- 1: made ahead

void viewhold_peeked(bool found) {
    badd(Peeks, 1);
    if (found) badd(Found, 1);
}

void viewhold_ahead(size_t hosted, uint64_t ns, bool here) {
    if (t_depth > 0 || t_in_registry > 0) badd(BAheadUnderLock, 1);
    if (here) {
        badd(AheadMade, 1);
        badd(AheadNs, ns);
        mirror::atomic_raise(g_ahead_longest_ns, ns);
        mirror::atomic_raise(g_ahead_run_longest_ns, ns);
        t_ahead = hosted;
        t_ahead_why = 0;
    } else {
        badd(AheadWaited, 1);
        badd(AheadWaitedNs, ns);
    }
}

void viewhold_used(size_t hosted) {
    if (t_ahead != 0 && t_ahead == hosted) {
        t_ahead = 0;
        badd(Used, 1);
    }
}

void viewhold_kept(uint8_t why) {
    if (t_ahead != 0) t_ahead_why = why;
}

bool viewhold_ahead_check() {
    if (!viewhold_before_lock()) return false;
    t_ahead = 0;
    t_ahead_why = 0;
    return true;
}

void viewhold_ahead_check_end() {
    if (std::exchange(t_ahead, size_t(0)) == 0) return;
    switch (std::exchange(t_ahead_why, uint8_t(0))) {
    case 1:
        badd(UnusedKept, 1);
        break;
    case 2:
        badd(UnusedFreed, 1);
        break;
    default:
        badd(UnusedOther, 1);
        break;
    }
}

}  // namespace vicious::gpu::resource

// ---------------------------------------------------------------- the exports

using namespace vicious::gpu::resource;

namespace {

ViewHoldFetchPart sub_at(uint32_t sub) { return sub <= 6 ? ViewHoldFetchPart(sub) : ViewHoldFetchPart::FedLock; }

}  // namespace

extern "C" {

// The mirror's C++ (gpumirror.h).

// viewhold's timing of a sub-hold: its start (0: not timed); `cycles` the
// thread's at the start (0: not counted).
uint64_t vicious_gpu_viewhold_sub_begin(uint32_t sub, uint64_t* cycles) {
    auto [began, c] = viewhold_sub_kept(sub_at(sub));
    *cycles = c;
    return began;
}

void vicious_gpu_viewhold_sub_end(uint32_t sub, uint64_t began, uint64_t cycles) {
    viewhold_sub_kept_end(sub_at(sub), began, cycles);
}

int32_t vicious_gpu_viewhold_holding(void) { return viewhold_holding() ? 1 : 0; }

void vicious_gpu_viewhold_subs_on(int32_t on) { viewhold_subs_on(on != 0); }

void vicious_gpu_viewhold_subs_take(uint64_t* out, size_t n) {
    std::array<uint64_t, VIEWHOLD_NS_SUB> subs = viewhold_subs_take();
    for (size_t i = 0; i < n && i < subs.size(); i++) out[i] = subs[i];
}

int32_t vicious_gpu_viewhold_table_timed(void) { return viewhold_table_timed() ? 1 : 0; }

// A take of the copy table at `file:line` (`write`) held `ns`, let go.
void vicious_gpu_viewhold_table_let_go(const uint8_t* file, size_t file_len, uint32_t line, int32_t write,
                                            uint64_t ns) {
    viewhold_table_let_go(std::string_view(reinterpret_cast<const char*>(file), file_len), line, write != 0, ns);
}

}  // extern "C"
