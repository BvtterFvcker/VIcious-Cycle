// VICIOUS_MEM=report|verify|1: one RAM-side manager on a background worker
// (build B2 of RESEARCH-EVICTION-DESIGN-6DEC.md, sections 5b-5f). Off when
// unset: then nothing here runs and shader bytes are plain vectors.
//
// The worker ("vicious mem", below normal priority; never a frame, submit or
// audio thread) reads free RAM once a second, and at once when the system
// signals low memory. Three lines, MB of free RAM (VICIOUS_MEM_LINES=
// enter:leave:red, default 3000:4500:1500): under `enter` it enters
// pressure, over `leave` it leaves it, under `red` it is red (left over
// `enter`). In pressure, at most one pass every 10 s releases, owner by
// owner in the order below, until free RAM passes the middle of `enter` and
// `leave` (3,750 MB by default), 128 MB were released (in red too) or
// 250 ms passed (shader owners: 32 MB, 1,024 items, 100 ms a pass, spill
// writes at background I/O priority, one pack file a kind):
//
// 1. driver shader-cache views out of the working set (drivercache.cpp;
//    clean file pages to the standby list: the driver's next read is a soft
//    fault);
// 2. heap give-back: HeapOptimizeResources on every process heap (their
//    cached free pages decommitted; stops itself after two passes with a
//    heap's call over 30 ms: the call holds that heap's lock);
// 3. EXTRA empty heaps of placed buffers in the PC (upload, read-back,
//    shared: 128 MiB each, heaps.cpp): one spare a kind always kept, none
//    while VICIOUS_HEAP_AHEAD is on, none of a kind that made a heap in the
//    last 120 s (F7: releasing the spare made the frame path make 117 heaps,
//    35 s in all);
// 4. the snapshot pool and reset command allocators down to 2 a kind (R4,
//    the shadow copies' ram_trim_pool, allocators' ram_trim_free);
// 5. shader containers whose translation is made, unread 60 s, oldest
//    first: written to a spill file named by their BLAKE3 and dropped; read
//    back and checked on demand (spill.cpp);
// 6. RED ONLY: translations' host code (DXIL), unread 60 s, the same way.
//
// The refault rule: 30 s after an owner released, what came back is read;
// if a quarter or more came back, that owner waits before its next release
// (20 s, doubling to 5 minutes).
//
// Modes: report prints at each line crossing what each owner WOULD release,
// and does nothing; verify releases as 1 does, and also reads each spill
// file back before dropping the bytes and prints every pass; 1 is live.
// MUST BE ZERO (verify and live): a read after a release that got no bytes
// (used without restore); bytes read back that differ (BLAKE3 against the
// key); bytes let go while another holder had them; view pieces skipped as
// the range was no longer that view; restores on a frame thread (counted;
// containers and translations are read by pipeline makes, which should be
// off the frame threads).
//
// A line every 30 s and at exit: band, free RAM, crossings, passes; MB
// released and MB that came back by owner; restores, their ms (total and
// longest); the longest frame overlapping a pass (gap between two presents).
// No picture change of any kind: no budget, texture, level or streaming
// figure is touched; nothing the title holds is let go.
//
// VICIOUS_MEM_SPILL=<folder>: where spill files go (default the system's
// temporary folder), in vicious-mem-<process id>, removed at exit.
#include "gpu/pipeline/shared.h"

#include <algorithm>

#include "bridge/gpumirror.h"
#include "bridge/gpuqueue.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::memman";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;
using Duration = Clock::duration;
using std::chrono::milliseconds;
using std::chrono::seconds;
using View = std::pair<size_t, size_t>;

constexpr uint64_t MB = uint64_t(1) << 20;
constexpr Duration MIN_GAP = seconds(10);
constexpr Duration LINE_EVERY = seconds(30);
constexpr Duration BACK_AFTER = seconds(30);
// Bytes a pass releases at most, in red too (driver views count, but a view
// is taken whole once begun). Flight F7 (forced red, 256 MB a pass) let
// everything go within minutes, which no session does.
constexpr uint64_t CAP = 128 * MB;
// A pass starts no further owner after this.
constexpr Duration PASS_MS = milliseconds(250);
// Shader owners, each pass: bytes, items, wall time at most (F7: one pass
// wrote 16,204 containers in 132 s).
constexpr uint64_t SHADER_CAP = 32 * MB;
constexpr uint64_t SHADER_ITEMS = 1024;
constexpr Duration SHADER_MS = milliseconds(100);
// Seconds unread before shader bytes may go.
constexpr uint32_t COLD_S = 60;
// How often the views are looked for and each measured again.
constexpr Duration VIEW_LOOK = seconds(60);
// A pass releasing less than this doubles the wait before the next (back-off).
constexpr uint64_t LITTLE = 16 * MB;

uint64_t sat_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }
uint64_t micros(Duration d) { return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(d).count()); }
double ms_of(Duration d) { return std::chrono::duration<double, std::milli>(d).count(); }
void sleep_ms(uint64_t ms) { precise_sleep(ms * 1'000'000ull); }

enum class Mode { Off, Report, Verify, Live };

const char* mode_name(Mode m) {
    switch (m) {
        case Mode::Off: return "Off";
        case Mode::Report: return "Report";
        case Mode::Verify: return "Verify";
        case Mode::Live: return "Live";
    }
    return "Off";
}

// VICIOUS_MEM, read once.
Mode mode() {
    static const Mode m = [] {
        if (!env_set("VICIOUS_MEM")) return Mode::Off;
        const std::string v = env("VICIOUS_MEM");
        const std::string_view s = trim(v);
        if (s == "report") return Mode::Report;
        if (s == "verify") return Mode::Verify;
        if (s == "1") return Mode::Live;
        return Mode::Off;
    }();
    return m;
}

// VICIOUS_MEM_LINES=enter:leave:red in MB; the defaults if unset or not in
// order (red < enter < leave).
std::pair<std::array<uint64_t, 3>, bool> lines() {
    constexpr std::array<uint64_t, 3> DEFAULT = {3000, 4500, 1500};
    if (!env_set("VICIOUS_MEM_LINES")) return {DEFAULT, false};
    const std::string v = env("VICIOUS_MEM_LINES");
    std::vector<uint64_t> n;
    std::string_view rest = trim(v);
    for (;;) {
        const size_t colon = rest.find(':');
        if (const auto x = parse_u64(trim(rest.substr(0, colon)))) n.push_back(*x);
        if (colon == std::string_view::npos) break;
        rest.remove_prefix(colon + 1);
    }
    if (n.size() == 3 && n[2] < n[0] && n[0] < n[1]) return {{n[0], n[1], n[2]}, true};
    logf(Level::Warn, TARGET,
         "VICIOUS_MEM_LINES: not enter:leave:red with red < enter < leave (MB); the defaults are used value={}", v);
    return {DEFAULT, false};
}

// ---- owners

enum class Own : size_t { Views = 0, GiveBack, Spares, Standing, Containers, Translations };

constexpr Own OWNERS[6] = {Own::Views, Own::GiveBack, Own::Spares, Own::Standing, Own::Containers, Own::Translations};

const char* own_name(Own o) {
    switch (o) {
        case Own::Views: return "driver shader-cache views";
        case Own::GiveBack: return "heap give-back";
        case Own::Spares: return "empty PC heaps of placed buffers";
        case Own::Standing: return "snapshot pool and spare command allocators";
        case Own::Containers: return "shader containers";
        case Own::Translations: return "translations' host code";
    }
    return "";
}

const char* own_restore(Own o) {
    switch (o) {
        case Own::Views: return "the driver's next read, a soft fault";
        case Own::GiveBack: return "none (free pages)";
        case Own::Spares: return "a heap made on demand";
        case Own::Standing: return "made again on demand";
        case Own::Containers:
        case Own::Translations: return "read back from the spill file on demand";
    }
    return "";
}

bool red_only(Own o) { return o == Own::Translations; }

std::optional<MemKind> own_kind(Own o) {
    switch (o) {
        case Own::Containers: return MemKind::Container;
        case Own::Translations: return MemKind::Dxil;
        default: return std::nullopt;
    }
}

size_t at(Own o) { return size_t(o); }

// By owner: bytes released, items released, bytes that came back (read 30 s
// after a release), passes it acted in.
std::atomic<uint64_t> rel_[6][4];
// Crossings: enter, leave, red; passes; longest pass us; longest frame
// overlapping a pass us; view pieces skipped (must be 0); wakes by the
// system's low-memory signal; lowest free RAM MB.
std::atomic<uint64_t> fig_[9] = {0, 0, 0, 0, 0, 0, 0, 0, UINT64_MAX};

struct Check {
    Clock::time_point when;
    uint64_t bytes;
    uint64_t items;
    // The baseline for what came back.
    uint64_t base;
};

struct OwnState {
    std::optional<Clock::time_point> not_before;
    Duration delay{0};
    // When, bytes, items, and the baseline for what came back.
    std::optional<Check> check;
};

// The views of the driver's shader cache, as drivercache finds them.
std::vector<View> find_views() { return drivercache_find(); }

struct Worker {
    Mode mode;
    OwnState st[6]{};
    // Driver views taken out (base, length).
    std::vector<View> taken;
    // Heap give-back: passes in a row with a heap's call over 30 ms; off.
    uint32_t slow = 0;
    bool give_back_off = false;
    // The driver's views as last found (the address-space walk runs at most
    // every VIEW_LOOK), when, and when each view was last measured (taken
    // out or found under 16 MB in the working set): a view is not measured
    // again within VIEW_LOOK. Flight F12: with every view out, the walk and
    // the per-64 MiB working-set queries (1 ms pause each) took ~580 ms a
    // pass for nothing, and used the pass's whole time.
    std::vector<View> views;
    std::optional<Clock::time_point> views_found;
    std::vector<std::pair<size_t, Clock::time_point>> view_measured;

    explicit Worker(Mode m) : mode(m) {}

    // The views, found again if the last look is old; whether a view is new.
    bool find() {
        if (views_found && Clock::now() - *views_found < VIEW_LOOK) return false;
        std::vector<View> found = find_views();
        const bool fresh = std::any_of(found.begin(), found.end(), [&](const View& v) {
            return std::find(views.begin(), views.end(), v) == views.end();
        });
        views = std::move(found);
        views_found = Clock::now();
        std::erase_if(view_measured, [&](const auto& m) {
            return std::none_of(views.begin(), views.end(), [&](const View& v) { return v.first == m.first; });
        });
        return fresh;
    }

    // Views not measured within VIEW_LOOK.
    std::vector<View> views_due() const {
        std::vector<View> out;
        const auto now = Clock::now();
        for (const auto& v : views) {
            const bool recent = std::any_of(view_measured.begin(), view_measured.end(), [&](const auto& m) {
                return m.first == v.first && now - m.second < VIEW_LOOK;
            });
            if (!recent) out.push_back(v);
        }
        return out;
    }

    void measured(size_t base) {
        std::erase_if(view_measured, [&](const auto& m) { return m.first == base; });
        view_measured.emplace_back(base, Clock::now());
    }
};

// ---- frame watch
//
// The first build measured "the longest frame overlapping a pass" by
// polling the present count only between owners: the gap it printed was the
// poll spacing, not a frame. Now a watcher thread polls the present count
// every 2 ms while a pass runs and gives each gap that ends then to the
// owner acting (acting_: 0 no pass, owner + 1).

std::atomic<uint64_t> acting_{0};
// Longest gap between two presents ending in the current pass, by owner, us
// (reset at each pass), and the run's by owner.
std::atomic<uint64_t> gap_pass_[6];
std::atomic<uint64_t> gap_run_[6];

uint64_t presented() { return vicious_gpu_queue_frames.load(std::memory_order_relaxed); }

void watcher() {
    uint64_t last = presented();
    auto seen = Clock::now();
    for (;;) {
        const uint64_t acting = acting_.load(RELAXED);
        if (acting == 0) {
            sleep_ms(10);
            last = presented();
            seen = Clock::now();
            continue;
        }
        const uint64_t p = presented();
        if (p != last) {
            const uint64_t us = micros(Clock::now() - seen);
            const size_t o = size_t(acting - 1);
            atomic_raise(gap_pass_[o], us);
            atomic_raise(gap_run_[o], us);
            last = p;
            seen = Clock::now();
        }
        sleep_ms(2);
    }
}

// The pass is over: the frame under way waited for (2 s at most) while the
// last owner stays acting, so a frame the pass held is counted whole.
void pass_end() {
    const uint64_t before = presented();
    const auto t0 = Clock::now();
    while (presented() == before && Clock::now() - t0 < seconds(2)) sleep_ms(1);
    sleep_ms(4);
    acting_.store(0, RELAXED);
}

// The worker's I/O and memory priority lowered around spill writes
// (THREAD_MODE_BACKGROUND_BEGIN/END), so the title's streaming reads go
// first.
void background(bool on) {
    SetThreadPriority(GetCurrentThread(), on ? THREAD_MODE_BACKGROUND_BEGIN : THREAD_MODE_BACKGROUND_END);
}

struct Cold {
    uint32_t last;
    MemPart part;
};

// Shader slots of `kind` in memory and unread COLD_S, oldest first.
std::optional<std::vector<Cold>> cold(MemKind kind) {
    std::vector<MemPart> parts;
    if (!pipeline_mem_parts(parts)) return std::nullopt;
    const uint32_t now = memman_now_s();
    std::vector<Cold> out;
    for (auto& p : parts) {
        if (p.kind == kind && p.slot->resident() && sat_sub(now, p.slot->last_s()) >= COLD_S) {
            const uint32_t last = p.slot->last_s();
            out.push_back(Cold{last, std::move(p)});
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Cold& a, const Cold& b) { return a.last < b.last; });
    return out;
}

uint64_t pool_bytes() {
    uint64_t f[10];
    vicious_gpu_shadow_ram_figures(f);
    return f[9];
}

uint64_t allocators_made() {
    uint64_t f[3];
    vicious_gpu_allocators_ram_figures(f);
    return f[2];
}

std::pair<uint64_t, uint64_t> heaps_pc_made() {
    uint64_t f[2];
    vicious_gpu_heaps_ram_pc_made(f);
    return {f[0], f[1]};
}

std::optional<uint64_t> heaps_spare_pc() {
    uint64_t bytes = 0;
    if (vicious_gpu_heaps_ram_spare_pc(&bytes) == 0) return std::nullopt;
    return bytes;
}

uint64_t process_private() {
    uint64_t p[5];
    vicious_gpu_ramacct_process(p);
    return p[0];
}

uint64_t system_free() {
    uint64_t s[3];
    vicious_gpu_ramacct_system(s);
    return s[0];
}

// What an owner could release now, bytes; nullopt not known (or busy).
std::optional<uint64_t> size(Own own) {
    switch (own) {
        case Own::Views: {
            uint64_t sum = 0;
            for (const auto& [b, l] : find_views()) sum += drivercache_resident(b, l);
            return sum;
        }
        case Own::GiveBack: return std::nullopt;
        case Own::Spares: return heaps_spare_pc();
        case Own::Standing: return pool_bytes();
        case Own::Containers:
        case Own::Translations: {
            const auto kind = own_kind(own);
            if (!kind) return std::nullopt;
            const auto c = cold(*kind);
            if (!c) return std::nullopt;
            uint64_t sum = 0;
            for (const auto& x : *c) sum += x.part.slot->len();
            return sum;
        }
    }
    return std::nullopt;
}

// Released by one owner: bytes, items, a note.
struct Released {
    uint64_t bytes;
    uint64_t items;
    std::string note;
};

// HeapOptimizeResources on every heap of the process: heaps, the longest
// call in us.
std::pair<size_t, uint64_t> give_back() {
    // HEAP_OPTIMIZE_RESOURCES_INFORMATION, version 1.
    struct Optimize {
        DWORD version;
        DWORD flags;
    };
    const Optimize info{1, 0};
    std::vector<HANDLE> heaps(256);
    const size_t n = std::min(size_t(GetProcessHeaps(DWORD(heaps.size()), heaps.data())), heaps.size());
    uint64_t longest = 0;
    for (size_t i = 0; i < n; ++i) {
        const auto t0 = Clock::now();
        // A heap of this process and a sized structure; the call takes that
        // heap's own lock (HeapOptimizeResources, class 3).
        HeapSetInformation(heaps[i], static_cast<HEAP_INFORMATION_CLASS>(3), const_cast<Optimize*>(&info),
                           sizeof info);
        longest = std::max(longest, micros(Clock::now() - t0));
    }
    return {n, longest};
}

Released release(Worker& w, Own own, uint64_t want) {
    const bool verify = w.mode == Mode::Verify;
    switch (own) {
        case Own::Views: {
            w.find();
            const auto due = w.views_due();
            uint64_t bytes = 0, items = 0, skipped = 0;
            for (const auto& [base, len] : due) {
                if (bytes >= want) break;
                const uint64_t before = drivercache_resident(base, len);
                w.measured(base);
                if (before < 16 * MB) continue;
                skipped += drivercache_take_out(base, len);
                const uint64_t after = drivercache_resident(base, len);
                bytes += sat_sub(before, after);
                items += 1;
                const View v{base, len};
                if (std::find(w.taken.begin(), w.taken.end(), v) == w.taken.end()) w.taken.push_back(v);
            }
            fig_[6].fetch_add(skipped, RELAXED);
            return Released{bytes, items,
                            std::format("{} views of {} known, pieces skipped {} (must be 0)", items, w.views.size(),
                                        skipped)};
        }
        case Own::GiveBack: {
            if (w.give_back_off) return Released{0, 0, "off (two passes with a heap's call over 30 ms)"};
            const uint64_t before = process_private();
            const auto [heaps, longest_us] = give_back();
            const uint64_t after = process_private();
            w.slow = longest_us > 30'000 ? w.slow + 1 : 0;
            if (w.slow >= 2) {
                w.give_back_off = true;
                log(Level::Warn, TARGET,
                    "VICIOUS_MEM: heap give-back: two passes with a heap's call over 30 ms; no more give-back");
            }
            return Released{sat_sub(before, after), uint64_t(heaps),
                            std::format("{} heaps, longest call {:.1f} ms (private before/after)", heaps,
                                        double(longest_us) / 1e3)};
        }
        case Own::Spares: {
            uint64_t out[2];
            if (vicious_gpu_heaps_ram_release_spare_pc(out) == 0) return Released{0, 0, "busy"};
            return Released{out[0], out[1], std::format("{} heaps", out[1])};
        }
        case Own::Standing: {
            const uint64_t pool = vicious_gpu_shadow_ram_trim_pool();
            const uint64_t allocators = vicious_gpu_allocators_ram_trim_free(2);
            return Released{pool, allocators,
                            std::format("pool {} MB, {} allocators (bytes not known)", pool / MB, allocators)};
        }
        case Own::Containers:
        case Own::Translations: {
            const MemKind kind = *own_kind(own);
            auto cands = cold(kind);
            if (!cands) return Released{0, 0, "shader table busy"};
            uint64_t bytes = 0, items = 0, skips = 0;
            const auto t0 = Clock::now();
            want = std::min(want, SHADER_CAP);
            const char* why = "nothing more cold";
            background(true);
            for (const auto& c : *cands) {
                if (bytes >= want) {
                    why = "MB cap";
                    break;
                }
                if (items >= SHADER_ITEMS) {
                    why = "item cap";
                    break;
                }
                if (Clock::now() - t0 >= SHADER_MS) {
                    why = "time cap";
                    break;
                }
                uint64_t n = 0;
                Skip skip = Skip::Busy;
                if (c.part.slot->release(kind, verify, n, skip)) {
                    bytes += n;
                    items += 1;
                } else {
                    skips += 1;
                }
                if ((items + skips) % 32 == 0) sleep_ms(1);
            }
            background(false);
            return Released{bytes, items,
                            std::format("{} let go, {} skipped (held, busy or file), stopped by {} after {:.1f} ms",
                                        items, skips, why, ms_of(Clock::now() - t0))};
        }
    }
    return Released{0, 0, ""};
}

// What came back of an owner's release, read 30 s after it (bytes; nullopt
// not known), and whether the refault rule applies: a quarter or more of
// the bytes, or of the items for allocators and heaps, made again.
std::optional<std::pair<uint64_t, bool>> back_now(const Worker& w, Own own, uint64_t released, uint64_t items,
                                                  uint64_t baseline) {
    const auto by_bytes = [&](uint64_t back) {
        return std::optional<std::pair<uint64_t, bool>>({back, released > 0 && back * 4 >= released});
    };
    switch (own) {
        case Own::Views: {
            const auto views = find_views();
            uint64_t back = 0;
            for (const auto& t : w.taken) {
                if (std::find(views.begin(), views.end(), t) != views.end()) back += drivercache_resident(t.first, t.second);
            }
            return by_bytes(back);
        }
        case Own::GiveBack: return std::nullopt;
        case Own::Spares: {
            const uint64_t back = std::min(sat_sub(heaps_pc_made().first, baseline), released);
            return std::pair<uint64_t, bool>{back, back > 0};
        }
        case Own::Standing: {
            const uint64_t again = sat_sub(allocators_made(), baseline);
            const uint64_t pool = std::min(pool_bytes(), released);
            return std::pair<uint64_t, bool>{
                pool, (items > 0 && again * 4 >= items) || (released > 0 && pool * 4 >= released)};
        }
        case Own::Containers:
        case Own::Translations: {
            const auto kind = own_kind(own);
            if (!kind) return std::nullopt;
            return by_bytes(sat_sub(spill_stats(*kind)[S_WITHIN_30S_BYTES], baseline));
        }
    }
    return std::nullopt;
}

uint64_t baseline(Own own) {
    switch (own) {
        case Own::Spares: return heaps_pc_made().first;
        case Own::Standing: return allocators_made();
        case Own::Containers:
        case Own::Translations: {
            const auto kind = own_kind(own);
            return kind ? spill_stats(*kind)[S_WITHIN_30S_BYTES] : 0;
        }
        default: return 0;
    }
}

// ---- worker

enum class Band : uint64_t { Normal = 0, Pressure = 1, Red = 2 };

const char* band_name(Band b) {
    switch (b) {
        case Band::Normal: return "Normal";
        case Band::Pressure: return "Pressure";
        case Band::Red: return "Red";
    }
    return "Normal";
}

// Passes skipped by the back-off (counted once a 10 s slot), back-offs reset.
std::atomic<uint64_t> backoff_[2];
// The band now, for the lines (Band's number).
std::atomic<uint64_t> band_{0};

void line(uint64_t free, std::string_view when) {
    const uint64_t b = band_.load(RELAXED);
    const Band band = b == 0 ? Band::Normal : b == 1 ? Band::Pressure : Band::Red;
    uint64_t f[9];
    for (size_t i = 0; i < 9; ++i) f[i] = fig_[i].load(RELAXED);
    std::string owners;
    for (const Own o : OWNERS) {
        const auto& r = rel_[at(o)];
        if (!owners.empty()) owners += "; ";
        owners += std::format(
            "{} {} MB released ({} items, {} passes), {} MB came back, longest frame ending while it acted {:.1f} ms",
            own_name(o), r[0].load(RELAXED) / MB, r[1].load(RELAXED), r[3].load(RELAXED), r[2].load(RELAXED) / MB,
            double(gap_run_[at(o)].load(RELAXED)) / 1e3);
    }
    const auto restores = [](MemKind k) {
        const auto s = spill_stats(k);
        return std::format(
            "{} {} ({} MB, {:.1f} ms in all, longest {:.1f} ms; {} on a frame thread, {} off the worker; within 30 s "
            "of the release {} MB)",
            k == MemKind::Container ? "containers" : "translations", s[S_RESTORED], s[S_RESTORED_BYTES] / MB,
            double(s[S_RESTORE_US]) / 1e3, double(s[S_RESTORE_US_MAX]) / 1e3, s[S_ON_FRAME], s[S_OFF_WORKER],
            s[S_WITHIN_30S_BYTES] / MB);
    };
    const auto c = spill_stats(MemKind::Container);
    const auto d = spill_stats(MemKind::Dxil);
    const auto zero = [&](size_t i) { return c[i] + d[i]; };
    uint64_t longest_gap = 0;
    for (const auto& g : gap_run_) longest_gap = std::max(longest_gap, g.load(RELAXED));
    logf(Level::Info, TARGET,
         "VICIOUS_MEM ({}){}: band {}, free RAM {} MB (lowest {}); crossings enter {} leave {} red {}; passes {} "
         "(longest {:.1f} ms); by owner: {}; restores: {}; {}; spill files {} (bad {}), releases skipped as held {}; "
         "MUST BE ZERO: used without restore {}, bytes differ after restore {}, let go while held {}, view pieces "
         "skipped {}; MUST BE SMALL: PC heaps made again within 60 s of a release {}; longest frame overlapping a pass "
         "{:.1f} ms; low-memory signals {}; passes skipped by back-off {}, back-offs reset {}",
         mode_name(mode()), when, band_name(band), free / MB, f[8] == UINT64_MAX ? std::string("-") : std::to_string(f[8]),
         f[0], f[1], f[2], f[3], double(f[4]) / 1e3, owners, restores(MemKind::Container), restores(MemKind::Dxil),
         zero(S_FILES), zero(S_FILE_BAD), zero(S_SKIP_HELD), zero(S_NO_RESTORE), zero(S_DIFFER),
         zero(S_HELD_AT_RELEASE), f[6], heaps_pc_made().second, double(longest_gap) / 1e3, f[7],
         backoff_[0].load(RELAXED), backoff_[1].load(RELAXED));
}

void at_exit() {
    line(system_free(), " at exit");
    spill_clean();
}

// A line crossed: said, and in report what each owner would release.
void crossing(const Worker& w, Band was, Band now, uint64_t free) {
    if (now == Band::Pressure && was == Band::Normal) {
        fig_[0].fetch_add(1, RELAXED);
    } else if (now == Band::Normal) {
        fig_[1].fetch_add(1, RELAXED);
    } else if (now == Band::Red) {
        fig_[2].fetch_add(1, RELAXED);
    }
    std::string would;
    if (w.mode == Mode::Report && now != Band::Normal) {
        const auto t0 = Clock::now();
        std::string parts;
        for (const Own o : OWNERS) {
            if (now != Band::Red && red_only(o)) continue;
            const auto s = size(o);
            if (!parts.empty()) parts += ", ";
            parts += std::format("{} {} (restore: {})", own_name(o),
                                 s ? std::format("{} MB", *s / MB) : std::string("? MB (not known before it runs)"),
                                 own_restore(o));
        }
        would = std::format("; it WOULD release, in order: {}; nothing done (report; sizes read in {} ms)", parts,
                            std::chrono::duration_cast<milliseconds>(Clock::now() - t0).count());
    }
    logf(Level::Info, TARGET, "VICIOUS_MEM: line crossed, {} -> {}, free RAM {} MB{}", band_name(was), band_name(now),
         free / MB, would);
}

// One pass (verify and live): owners in order until free RAM passes the
// target or CAP bytes went.
uint64_t pass(Worker& w, bool red, uint64_t target, Duration wait) {
    const auto t0 = Clock::now();
    for (auto& g : gap_pass_) g.store(0, RELAXED);
    const uint64_t free0 = system_free();
    uint64_t total = 0;
    std::string parts;
    const auto add_part = [&](std::string part) {
        if (!parts.empty()) parts += "; ";
        parts += part;
    };
    for (const Own own : OWNERS) {
        if (red_only(own) && !red) continue;
        if (w.st[at(own)].not_before && Clock::now() < *w.st[at(own)].not_before) {
            add_part(std::format("{}: waits (refault rule)", own_name(own)));
            continue;
        }
        const uint64_t free = system_free();
        if (free >= target || total >= CAP || Clock::now() - t0 >= PASS_MS) break;
        const uint64_t want = std::min(target - free, CAP - total);
        const uint64_t base = baseline(own);
        acting_.store(uint64_t(at(own)) + 1, RELAXED);
        Released r = release(w, own, want);
        if (r.bytes > 0 || r.items > 0) {
            auto& rel = rel_[at(own)];
            rel[0].fetch_add(r.bytes, RELAXED);
            rel[1].fetch_add(r.items, RELAXED);
            rel[3].fetch_add(1, RELAXED);
            w.st[at(own)].check = Check{Clock::now(), r.bytes, r.items, base};
        }
        total += r.bytes;
        add_part(std::format("{}: {} MB ({})", own_name(own), r.bytes / MB, r.note));
    }
    const uint64_t us = micros(Clock::now() - t0);
    pass_end();
    uint64_t gaps[6];
    for (size_t i = 0; i < 6; ++i) gaps[i] = gap_pass_[i].load(RELAXED);
    const double frame_ms = double(*std::max_element(std::begin(gaps), std::end(gaps))) / 1e3;
    std::string by_owner;
    for (const Own o : OWNERS) {
        if (gaps[at(o)] == 0) continue;
        if (!by_owner.empty()) by_owner += ", ";
        by_owner += std::format("{} {:.1f}", own_name(o), double(gaps[at(o)]) / 1e3);
    }
    fig_[3].fetch_add(1, RELAXED);
    atomic_raise(fig_[4], us);
    const uint64_t free1 = system_free();
    if (w.mode == Mode::Verify || fig_[3].load(RELAXED) <= 3 || total >= 64 * MB) {
        logf(Level::Info, TARGET,
             "VICIOUS_MEM pass{}: free RAM {} -> {} MB (target {}), released {} MB in {:.1f} ms; {}; longest frame "
             "overlapping it {:.1f} ms (by owner acting when it ended, ms: {})",
             red ? " (red)" : "", free0 / MB, free1 / MB, target / MB, total / MB, double(us) / 1e3, parts, frame_ms,
             by_owner);
    }
    if (total < LITTLE && wait > MIN_GAP) {
        logf(Level::Info, TARGET, "VICIOUS_MEM: passes releasing under {} MB: next pass in {} s (back-off)", LITTLE / MB,
             std::chrono::duration_cast<seconds>(wait).count());
    }
    return total;
}

Mode run_mode = Mode::Off;
std::array<uint64_t, 3> run_lines{};

void run() {
    const Mode m = run_mode;
    const uint64_t enter = run_lines[0], leave = run_lines[1], red = run_lines[2];
    spill_worker_thread();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    // Plain creation; the handle lives for the run.
    const HANDLE low = CreateMemoryResourceNotification(LowMemoryResourceNotification);
    const uint64_t target = (enter + leave) / 2;
    Worker w(m);
    Band band = Band::Normal;
    std::optional<Clock::time_point> last_pass;
    // Back-off: the wait before the next pass (10 s; doubled after a pass
    // releasing under LITTLE, to 300 s), free RAM at the last pass, the last
    // 10 s slot looked at while backing off.
    Duration wait = MIN_GAP;
    uint64_t free_at_pass = 0;
    auto slot = Clock::now();
    auto said = Clock::now();
    std::vector<uint64_t> priv;
    auto sampled = Clock::now();
    std::optional<Clock::time_point> alarmed;
    const auto since = [](Clock::time_point t) { return Clock::now() - t; };
    for (;;) {
        if (band == Band::Normal && low != nullptr) {
            if (WaitForSingleObject(low, 1000) == WAIT_OBJECT_0) {
                fig_[7].fetch_add(1, RELAXED);
                // The signal stays up while memory is low: never spin on it.
                sleep_ms(1000);
            }
        } else {
            sleep_ms(1000);
        }
        const uint64_t free = system_free();
        atomic_lower(fig_[8], free / MB);
        const Band was = band;
        if (band == Band::Normal && free < red) {
            band = Band::Red;
        } else if (band == Band::Normal && free < enter) {
            band = Band::Pressure;
        } else if (band == Band::Pressure && free > leave) {
            band = Band::Normal;
        } else if (band == Band::Pressure && free < red) {
            band = Band::Red;
        } else if (band == Band::Red && free > leave) {
            band = Band::Normal;
        } else if (band == Band::Red && free > enter) {
            band = Band::Pressure;
        }
        if (band != was) crossing(w, was, band, free);
        // What came back, 30 s after each release; the refault rule.
        for (const Own own : OWNERS) {
            OwnState& st = w.st[at(own)];
            if (!st.check || since(st.check->when) < BACK_AFTER) continue;
            const Check check = *st.check;
            const auto back = back_now(w, own, check.bytes, check.items, check.base);
            st.check.reset();
            if (!back) continue;
            const auto [came, refault] = *back;
            rel_[at(own)][2].fetch_add(came, RELAXED);
            if (refault) {
                st.delay = std::clamp(st.delay * 2, Duration(seconds(20)), Duration(seconds(300)));
                st.not_before = Clock::now() + st.delay;
                logf(Level::Info, TARGET,
                     "VICIOUS_MEM: {}: {} of {} MB ({} items) came back within 30 s; next release in {} s at the "
                     "earliest (refault rule)",
                     own_name(own), came / MB, check.bytes / MB, check.items,
                     std::chrono::duration_cast<seconds>(st.delay).count());
            } else {
                st.delay = Duration::zero();
            }
        }
        const bool acts = m == Mode::Verify || m == Mode::Live;
        if (band != Band::Normal && acts && (!last_pass || since(*last_pass) >= MIN_GAP)) {
            // Backing off: once a 10 s slot, either a reset (free RAM fell
            // 512 MB since the last pass, a new driver view, an extra empty
            // PC heap, or 16 MB+ in the snapshot pool) or a skip, counted.
            if (wait > MIN_GAP && last_pass && since(*last_pass) < wait && since(slot) >= MIN_GAP) {
                slot = Clock::now();
                const bool step = sat_sub(free_at_pass, free) >= 512 * MB;
                const bool fresh = w.find() || heaps_spare_pc().value_or(0) > 0 || pool_bytes() >= LITTLE;
                if (step || fresh) {
                    wait = MIN_GAP;
                    backoff_[1].fetch_add(1, RELAXED);
                    logf(Level::Info, TARGET, "VICIOUS_MEM: back-off reset ({})",
                         step ? "free RAM fell 512 MB or more" : "an owner has new bytes to release");
                } else {
                    backoff_[0].fetch_add(1, RELAXED);
                }
            }
        }
        if (band != Band::Normal && acts && (!last_pass || since(*last_pass) >= wait)) {
            last_pass = Clock::now();
            free_at_pass = free;
            const Duration next = std::clamp(wait * 2, Duration(seconds(20)), Duration(seconds(300)));
            const uint64_t released = pass(w, band == Band::Red, target, next);
            wait = released < LITTLE ? next : MIN_GAP;
            slot = Clock::now();
        }
        // The rate alarm: private rising over 100 MB a minute three minutes running.
        if (since(sampled) >= seconds(60)) {
            sampled = Clock::now();
            priv.push_back(process_private());
            if (priv.size() > 4) priv.erase(priv.begin());
            bool rising = priv.size() == 4;
            for (size_t i = 1; rising && i < priv.size(); ++i) rising = priv[i] > priv[i - 1] + 100 * MB;
            if (rising && (!alarmed || since(*alarmed) >= seconds(300))) {
                alarmed = Clock::now();
                logf(Level::Info, TARGET,
                     "VICIOUS_MEM rate alarm: process private {} -> {} MB in three minutes (over 100 MB a minute): a "
                     "grower no release can hold; see the RAM account and heap track lines",
                     priv[0] / MB, priv[3] / MB);
            }
        }
        band_.store(uint64_t(band), RELAXED);
        if (since(said) >= LINE_EVERY) {
            said = Clock::now();
            line(free, "");
        }
    }
}

}  // namespace

bool memman_tracks() { return mode() != Mode::Off; }

uint32_t memman_now_s() {
    static const auto start = Clock::now();
    return uint32_t(std::chrono::duration_cast<seconds>(Clock::now() - start).count()) + 1;
}

void memman_start() {
    const Mode m = mode();
    if (m == Mode::Off) return;
    const auto [l, set] = lines();
    const uint64_t enter = l[0], leave = l[1], red = l[2];
    const std::optional<std::string> spill_dir = m == Mode::Report ? std::nullopt : spill_prepare();
    std::string owners;
    for (const Own o : OWNERS) {
        if (!owners.empty()) owners += ", ";
        owners += own_name(o);
        if (red_only(o)) owners += " (red only)";
    }
    logf(Level::Info, TARGET,
         "VICIOUS_MEM={}: RAM manager on its own worker; lines enter {} / leave {} / red {} MB of free RAM{}; owners in "
         "order: {}; spill folder {}",
         m == Mode::Report   ? "report (what it WOULD release at each line crossing; nothing done)"
         : m == Mode::Verify ? "verify (releases, reads each spill back, checks every restore)"
                             : "1 (live)",
         enter, leave, red, set ? " (VICIOUS_MEM_LINES)" : "", owners,
         spill_dir ? *spill_dir : std::string("none (report)"));
    if (m != Mode::Report && env_set("VICIOUS_RAM_TRIM") && trim(env("VICIOUS_RAM_TRIM")) == "1") {
        log(Level::Warn, TARGET,
            "VICIOUS_MEM with VICIOUS_RAM_TRIM=1: both trim the snapshot pool and allocators; fly one of them");
    }
    on_exit(at_exit);
    if (m != Mode::Report) spawn("vicious mem watch", watcher);
    run_mode = m;
    run_lines = {enter * MB, leave * MB, red * MB};
    spawn("vicious mem", run);
}

}  // namespace vicious::gpu::pipeline

using namespace vicious::gpu::pipeline;

extern "C" {

void vicious_gpu_memman_start(void) { memman_start(); }

}  // extern "C"
