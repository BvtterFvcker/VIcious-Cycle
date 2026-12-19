// The title's write-combined heap committed on demand: the heap's range is
// reserved, each allocation's pages committed when the title's allocator
// hands it out and decommitted when it is freed (pages another live
// allocation shares stay). An access outside a live allocation commits its
// page from a vectored handler, counted.
//
// `VICIOUS_WC_KEEP=report` counts the commits by thread class; `=1` keeps a
// free's pages committed up to `VICIOUS_WC_KEEP_MB` (64), the oldest
// decommitted past it, and an allocation whose pages are all kept takes
// them with no host call.
//
// Also the thread classes and their per-frame time (`ClassFrames`).

#include <map>
#include <set>

#include "bridge/gpupresent.h"
#include "gpu/memory/shared.h"
#include "bridge/gpumirror.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::wcdemand";
constexpr size_t PAGE = 4096;
constexpr size_t COMMITS = 4, COMMIT_NS = 5, DECOMMITS = 6, DECOMMIT_NS = 7;
constexpr size_t C_UNSORTED = 6;
const char* const CLASS_NAMES[7] = {"main", "render", "recording", "submit", "job", "other title", "unsorted"};

std::atomic<size_t> g_allocator{0};
std::atomic<size_t> g_range[2];
std::atomic<size_t> g_protect{0};
std::mutex g_live_lock;
std::map<size_t, size_t> g_live;
std::atomic<uint64_t> g_counts[8];
std::atomic<uint64_t> g_figures_frame{0};
std::atomic<size_t> g_title{0};
thread_local uint8_t t_class = UINT8_MAX;

size_t up(size_t v) { return (v + PAGE - 1) & ~(PAGE - 1); }

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (v > was && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}

bool in_range(size_t at) {
    size_t base = g_range[0].load(std::memory_order_relaxed);
    return base != 0 && base <= at && at < g_range[1].load(std::memory_order_relaxed);
}

size_t thread_class() { return t_class == UINT8_MAX ? C_UNSORTED : std::min<size_t>(t_class, C_UNSORTED); }

uint64_t ns_since(std::chrono::steady_clock::time_point t) {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t).count());
}

// The per-class time a frame.
struct ClassFrames {
    std::atomic<uint64_t> now[7], frame[7], most[7], over[7], most_all[7], over_all[7];
};
static_assert(sizeof(ClassFrames) == 6 * 7 * 8);

void frames_add(ClassFrames& f, size_t cls, uint64_t ns) {
    cls = std::min<size_t>(cls, 6);
    uint64_t frame = frame_now();
    if (f.frame[cls].exchange(frame, std::memory_order_relaxed) != frame) {
        uint64_t done = f.now[cls].exchange(ns, std::memory_order_relaxed);
        fetch_max(f.most[cls], done);
        fetch_max(f.most_all[cls], done);
        if (done >= 4'000'000) {
            f.over[cls].fetch_add(1, std::memory_order_relaxed);
            f.over_all[cls].fetch_add(1, std::memory_order_relaxed);
        }
    } else {
        f.now[cls].fetch_add(ns, std::memory_order_relaxed);
    }
}

void frames_take(ClassFrames& f, size_t cls, bool all, double* most, uint64_t* over) {
    if (all) {
        *most = double(f.most_all[cls].load(std::memory_order_relaxed)) / 1e6;
        *over = f.over_all[cls].load(std::memory_order_relaxed);
    } else {
        *most = double(f.most[cls].exchange(0, std::memory_order_relaxed)) / 1e6;
        *over = f.over[cls].exchange(0, std::memory_order_relaxed);
    }
}

// ---- keep ----

enum class Keep { Off, Report, Live };

Keep keep_mode() {
    static const Keep mode = [] {
        std::string v = env("VICIOUS_WC_KEEP");
        while (!v.empty() && isspace(uint8_t(v.back()))) v.pop_back();
        while (!v.empty() && isspace(uint8_t(v.front()))) v.erase(v.begin());
        if (v.empty() || v == "0") return Keep::Off;
        if (v == "report") return Keep::Report;
        if (v == "1") return Keep::Live;
        logf(Level::Warn, TARGET, "write-combined keep: VICIOUS_WC_KEEP={} is neither report nor 1; off", v);
        return Keep::Off;
    }();
    return mode;
}

size_t keep_budget() {
    static const size_t b = [] {
        size_t mb = 64;
        std::string v = env("VICIOUS_WC_KEEP_MB");
        try {
            if (!v.empty()) mb = std::stoull(v);
        } catch (...) {
        }
        return std::min<size_t>(mb, size_t(1) << 16) << 20;
    }();
    return b;
}

constexpr size_t K_COMMITS = 0, K_DECOMMITS = 3, K_HITS = 6, K_KEEPS = 8;
std::atomic<uint64_t> g_stat[7][10];
ClassFrames g_wc_frames;
std::atomic<uint64_t> g_mbz[3];
std::atomic<uint64_t> g_kept_now{0}, g_kept_max{0}, g_served{0};

void keep_note(size_t field, uint64_t bytes, uint64_t ns) {
    size_t c = thread_class();
    g_stat[c][field].fetch_add(1, std::memory_order_relaxed);
    g_stat[c][field + 1].fetch_add(bytes, std::memory_order_relaxed);
    g_stat[c][field + 2].fetch_add(ns, std::memory_order_relaxed);
    frames_add(g_wc_frames, c, ns);
}

void keep_count(size_t field, uint64_t bytes) {
    size_t c = thread_class();
    g_stat[c][field].fetch_add(1, std::memory_order_relaxed);
    g_stat[c][field + 1].fetch_add(bytes, std::memory_order_relaxed);
}

struct Kept {
    std::vector<uint64_t> bits;
    std::map<size_t, std::pair<size_t, uint64_t>> ranges;  // start -> (end, age)
    std::set<std::pair<uint64_t, size_t>> ages;
    size_t bytes = 0;
    uint64_t next = 0;

    std::pair<size_t, size_t> pages(size_t from, size_t to) {
        size_t base = g_range[0].load(std::memory_order_relaxed);
        if (bits.empty()) {
            size_t n = (g_range[1].load(std::memory_order_relaxed) - base) / PAGE;
            bits.assign((n + 63) / 64, 0);
        }
        size_t most = bits.size() * 64;
        return {std::min((from - base) / PAGE, most), std::min((to - base) / PAGE, most)};
    }
    void mark(size_t from, size_t to, bool on) {
        auto [a, b] = pages(from, to);
        for (size_t i = a; i < b; i++) {
            if (on)
                bits[i / 64] |= uint64_t(1) << (i % 64);
            else
                bits[i / 64] &= ~(uint64_t(1) << (i % 64));
        }
    }
    bool all(size_t from, size_t to) {
        auto [a, b] = pages(from, to);
        if (b - a != (to - from) / PAGE) return false;
        for (size_t i = a; i < b; i++)
            if (!((bits[i / 64] >> (i % 64)) & 1)) return false;
        return true;
    }
    void insert(size_t start, size_t end, uint64_t age) {
        ranges[start] = {end, age};
        ages.insert({age, start});
        bytes += end - start;
    }
    void take(size_t from, size_t to) {
        std::vector<std::tuple<size_t, size_t, uint64_t>> hit;
        auto it = ranges.lower_bound(from);
        if (it != ranges.begin()) {
            auto before = std::prev(it);
            if (before->second.first > from) hit.emplace_back(before->first, before->second.first, before->second.second);
        }
        for (; it != ranges.end() && it->first < to; ++it) hit.emplace_back(it->first, it->second.first, it->second.second);
        for (auto [s, e, age] : hit) {
            ranges.erase(s);
            ages.erase({age, s});
            bytes -= e - s;
            if (s < from) insert(s, from, age);
            if (e > to) insert(to, e, age);
        }
    }
    void keep(size_t from, size_t to) {
        take(from, to);
        insert(from, to, next++);
    }
    std::optional<std::pair<size_t, size_t>> oldest() {
        if (ages.empty()) return std::nullopt;
        auto [age, start] = *ages.begin();
        ages.erase(ages.begin());
        auto it = ranges.find(start);
        if (it == ranges.end()) return std::nullopt;
        size_t end = it->second.first;
        ranges.erase(it);
        bytes -= end - start;
        return std::pair{start, end};
    }
};

std::mutex g_kept_lock;
Kept g_kept;

bool committed(size_t from, size_t to) {
    size_t at = from;
    while (at < to) {
        MEMORY_BASIC_INFORMATION info{};
        if (VirtualQuery(reinterpret_cast<void*>(at), &info, sizeof info) == 0 || info.State != MEM_COMMIT) return false;
        at = size_t(info.BaseAddress) + std::max<size_t>(info.RegionSize, PAGE);
    }
    return true;
}

bool kept_take(size_t from, size_t to) {
    {
        std::lock_guard hold(g_kept_lock);
        g_kept.take(from, to);
        g_kept_now.store(g_kept.bytes, std::memory_order_relaxed);
        if (!g_kept.all(from, to)) return false;
    }
    keep_count(K_HITS, to - from);
    if (g_served.fetch_add(1, std::memory_order_relaxed) % 64 == 0 && !committed(from, to))
        g_mbz[2].fetch_add(1, std::memory_order_relaxed);
    return true;
}

void keep_range(const std::map<size_t, size_t>& live, size_t from, size_t to) {
    keep_count(K_KEEPS, to - from);
    size_t budget = keep_budget();
    std::lock_guard hold(g_kept_lock);
    Kept& k = g_kept;
    k.keep(from, to);
    while (k.bytes > budget) {
        auto o = k.oldest();
        if (!o) break;
        auto [s, e] = *o;
        auto it = live.lower_bound(e);
        if (it != live.begin()) {
            auto before = std::prev(it);
            if (up(before->first + before->second) > s) {
                g_mbz[0].fetch_add(1, std::memory_order_relaxed);
                continue;
            }
        }
        auto started = std::chrono::steady_clock::now();
        VirtualFree(reinterpret_cast<void*>(s), e - s, MEM_DECOMMIT);
        uint64_t ns = ns_since(started);
        g_counts[DECOMMIT_NS].fetch_add(ns, std::memory_order_relaxed);
        g_counts[DECOMMITS].fetch_add(1, std::memory_order_relaxed);
        keep_note(K_DECOMMITS, e - s, ns);
        k.mark(s, e, false);
    }
    if (k.bytes > budget) g_mbz[1].fetch_add(1, std::memory_order_relaxed);
    g_kept_now.store(k.bytes, std::memory_order_relaxed);
    fetch_max(g_kept_max, k.bytes);
}

struct Snap {
    uint64_t stat[7][10] = {};
    uint64_t frame = 0;
};

Snap snap() {
    Snap s;
    for (size_t c = 0; c < 7; c++)
        for (size_t f = 0; f < 10; f++) s.stat[c][f] = g_stat[c][f].load(std::memory_order_relaxed);
    s.frame = frame_now();
    return s;
}

std::string keep_line(const char* label, const Snap& since, bool all) {
    Snap now = snap();
    double frames = double(std::max<uint64_t>(now.frame > since.frame ? now.frame - since.frame : 0, 1));
    auto d = [&](size_t c, size_t f) {
        return double(now.stat[c][f] > since.stat[c][f] ? now.stat[c][f] - since.stat[c][f] : 0);
    };
    auto sum = [&](size_t f) {
        double s = 0;
        for (size_t c = 0; c < 7; c++) s += d(c, f);
        return s;
    };
    auto mb = [&](double b) { return b / frames / 1048576.0; };
    std::string by;
    for (size_t c = 0; c < 7; c++) {
        double calls = d(c, K_COMMITS) + d(c, K_DECOMMITS) + d(c, K_HITS) + d(c, K_KEEPS);
        double most;
        uint64_t over;
        frames_take(g_wc_frames, c, all, &most, &over);
        if (calls == 0.0) continue;
        if (!by.empty()) by += "; ";
        by += std::format(
            "{} commits/decommits {:.1f}/{:.1f} {:.3f} ms (most {:.2f} ms in a frame, {} frames >= 4 ms), kept/served "
            "{:.1f}/{:.1f}",
            CLASS_NAMES[c], d(c, K_COMMITS) / frames, d(c, K_DECOMMITS) / frames,
            (d(c, K_COMMITS + 2) + d(c, K_DECOMMITS + 2)) / frames / 1e6, most, over, d(c, K_KEEPS) / frames,
            d(c, K_HITS) / frames);
    }
    bool live = keep_mode() == Keep::Live;
    return std::format(
        "write-combined keep (VICIOUS_WC_KEEP={}) {}: {:.0f} frames; a frame: commits {:.1f} ({:.2f} MB, {:.3f} ms), "
        "decommits {:.1f} ({:.2f} MB, {:.3f} ms), frees kept {:.1f} ({:.2f} MB), allocations served from kept {:.1f} "
        "({:.2f} MB); by thread: {}; kept {:.1f} MB (most {:.1f}, budget {}); must be zero: kept range under a live "
        "allocation at a trim {}, kept over the budget after a trim {}, served pages not committed {} (1 in 64 checked), "
        "commits refused {}",
        live ? "1" : "report", label, frames, sum(K_COMMITS) / frames, mb(sum(K_COMMITS + 1)),
        sum(K_COMMITS + 2) / frames / 1e6, sum(K_DECOMMITS) / frames, mb(sum(K_DECOMMITS + 1)),
        sum(K_DECOMMITS + 2) / frames / 1e6, sum(K_KEEPS) / frames, mb(sum(K_KEEPS + 1)), sum(K_HITS) / frames,
        mb(sum(K_HITS + 1)), by.empty() ? std::string("none") : by,
        double(g_kept_now.load(std::memory_order_relaxed)) / 1048576.0,
        double(g_kept_max.load(std::memory_order_relaxed)) / 1048576.0,
        live ? std::format("{} MB", keep_budget() >> 20) : std::string("none: report"),
        g_mbz[0].load(std::memory_order_relaxed), g_mbz[1].load(std::memory_order_relaxed),
        g_mbz[2].load(std::memory_order_relaxed), g_counts[3].load(std::memory_order_relaxed));
}

void keep_every() {
    Snap since = snap();
    for (;;) {
        Sleep(5000);
        log(Level::Info, TARGET, keep_line("5 s", since, false));
        since = snap();
    }
}

void keep_exit() { log(Level::Info, TARGET, keep_line("at exit (whole run)", Snap{}, true)); }

void keep_lines() {
    if (keep_mode() == Keep::Off) return;
    static std::once_flag once;
    std::call_once(once, [] {
        bool live = keep_mode() == Keep::Live;
        logf(Level::Info, TARGET, "write-combined keep (VICIOUS_WC_KEEP={}): {}; a line every 5 s and at exit",
             live ? "1" : "report",
             live ? std::format("a free's pages stay committed up to {} MB (VICIOUS_WC_KEEP_MB), the oldest decommitted "
                                "past it; an allocation whose pages are all committed takes them with no host call",
                                keep_budget() >> 20)
                  : std::string("the heap's commits and decommits counted by thread class; nothing changed"));
        spawn("vicious-wc-keep", keep_every);
        on_exit(keep_exit);
    });
}

LONG CALLBACK outside(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD& r = *info->ExceptionRecord;
    if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r.NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
    size_t what = r.ExceptionInformation[0], at = r.ExceptionInformation[1];
    if (what > 1 || !in_range(at)) return EXCEPTION_CONTINUE_SEARCH;
    size_t page = at & ~(PAGE - 1);
    if (!VirtualAlloc(reinterpret_cast<void*>(page), PAGE, MEM_COMMIT, DWORD(g_protect.load(std::memory_order_relaxed))))
        return EXCEPTION_CONTINUE_SEARCH;
    if (g_counts[2].fetch_add(1, std::memory_order_relaxed) < 8)
        logf(Level::Warn, TARGET,
             "write-combined heap: an access outside a live allocation, its page committed at={:#x} code={:#x} write={}",
             at, size_t(r.ExceptionAddress), what == 1);
    return EXCEPTION_CONTINUE_EXECUTION;
}

void install() {
    static std::once_flag once;
    std::call_once(once, [] { AddVectoredExceptionHandler(1, outside); });
}

// The submit split's measure of a host memory call while it lives.
struct Vm {
    uint64_t began = vicious_gpu_split_vm_begin();
    ~Vm() {
        if (began) vicious_gpu_split_vm_end(began);
    }
};

}  // namespace

bool wcdemand_figures(uint64_t counts[4], double rates[4]) {
    if (g_range[0].load(std::memory_order_relaxed) == 0) return false;
    uint64_t now = presented();
    uint64_t was = g_figures_frame.exchange(now, std::memory_order_relaxed);
    double frames = double(std::max<uint64_t>(now > was ? now - was : 0, 1));
    const size_t at[4] = {COMMITS, COMMIT_NS, DECOMMITS, DECOMMIT_NS};
    for (size_t i = 0; i < 4; i++) {
        double n = double(g_counts[at[i]].exchange(0, std::memory_order_relaxed)) / frames;
        rates[i] = (at[i] == COMMIT_NS || at[i] == DECOMMIT_NS) ? n / 1e6 : n;
    }
    for (size_t i = 0; i < 4; i++) counts[i] = g_counts[i].load(std::memory_order_relaxed);
    return true;
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

void vicious_gpu_wcdemand_arm(size_t allocator) { g_allocator.store(allocator, std::memory_order_relaxed); }

int32_t vicious_gpu_wcdemand_on_demand(uint32_t kind, uint64_t flags, uint32_t protect) {
    return g_allocator.load(std::memory_order_relaxed) != 0 && vicious_gpu_regions_is_wc_heap(kind, flags, protect) ? 1 : 0;
}

void vicious_gpu_wcdemand_reserved(size_t base, size_t len, uint32_t protect) {
    g_protect.store(protect, std::memory_order_relaxed);
    g_range[1].store(base + len, std::memory_order_relaxed);
    g_range[0].store(base, std::memory_order_relaxed);
    install();
    keep_lines();
}

void vicious_gpu_wcdemand_allocated(size_t allocator, size_t at, size_t len) {
    if (at == 0 || allocator != g_allocator.load(std::memory_order_relaxed) || !in_range(at)) return;
    Vm vm;
    len = std::max<size_t>(len, 1);
    size_t from = at & ~(PAGE - 1), to = up(at + len);
    std::lock_guard hold(g_live_lock);
    g_live[at] = len;
    Keep keep = keep_mode();
    if (keep == Keep::Live && kept_take(from, to)) {
        uint64_t now = g_counts[0].fetch_add(to - from, std::memory_order_relaxed) + (to - from);
        fetch_max(g_counts[1], now);
        return;
    }
    auto started = std::chrono::steady_clock::now();
    void* done = VirtualAlloc(reinterpret_cast<void*>(from), to - from, MEM_COMMIT,
                              DWORD(g_protect.load(std::memory_order_relaxed)));
    uint64_t ns = ns_since(started);
    g_counts[COMMIT_NS].fetch_add(ns, std::memory_order_relaxed);
    g_counts[COMMITS].fetch_add(1, std::memory_order_relaxed);
    if (keep != Keep::Off) keep_note(K_COMMITS, to - from, ns);
    if (!done) {
        DWORD error = GetLastError();
        g_counts[3].fetch_add(1, std::memory_order_relaxed);
        logf(Level::Error, TARGET, "write-combined heap: an allocation's pages could not be committed at={:#x} len={} error={}",
             at, len, error);
        return;
    }
    if (keep == Keep::Live) {
        std::lock_guard k(g_kept_lock);
        g_kept.mark(from, to, true);
    }
    uint64_t now = g_counts[0].fetch_add(to - from, std::memory_order_relaxed) + (to - from);
    fetch_max(g_counts[1], now);
}

void vicious_gpu_wcdemand_freeing(size_t allocator, size_t at) {
    if (at == 0 || allocator != g_allocator.load(std::memory_order_relaxed) || !in_range(at)) return;
    Vm vm;
    std::lock_guard hold(g_live_lock);
    auto found = g_live.find(at);
    if (found == g_live.end()) return;
    size_t len = found->second;
    g_live.erase(found);
    auto above_it = g_live.lower_bound(at);
    size_t below = 0;
    if (above_it != g_live.begin()) {
        auto b = std::prev(above_it);
        below = b->first + b->second;
    }
    size_t above = above_it == g_live.end() ? SIZE_MAX : above_it->first;
    size_t from = std::max(at & ~(PAGE - 1), up(below));
    size_t to = std::min(up(at + len), above & ~(PAGE - 1));
    g_counts[0].fetch_sub(up(at + len) - (at & ~(PAGE - 1)), std::memory_order_relaxed);
    if (from >= to) return;
    Keep keep = keep_mode();
    if (keep == Keep::Live) {
        keep_range(g_live, from, to);
        return;
    }
    auto started = std::chrono::steady_clock::now();
    VirtualFree(reinterpret_cast<void*>(from), to - from, MEM_DECOMMIT);
    uint64_t ns = ns_since(started);
    g_counts[DECOMMIT_NS].fetch_add(ns, std::memory_order_relaxed);
    g_counts[DECOMMITS].fetch_add(1, std::memory_order_relaxed);
    if (keep != Keep::Off) keep_note(K_DECOMMITS, to - from, ns);
}

int32_t vicious_gpu_wcdemand_ram_figures(uint64_t out[6]) {
    size_t base = g_range[0].load(std::memory_order_relaxed);
    if (base == 0) return 0;
    out[0] = base;
    out[1] = g_range[1].load(std::memory_order_relaxed);
    for (size_t i = 0; i < 4; i++) out[2 + i] = g_counts[i].load(std::memory_order_relaxed);
    return 1;
}

void vicious_gpu_wcdemand_title_image(size_t base) {
    if (base != 0) g_title.store(base, std::memory_order_relaxed);
}
void vicious_gpu_wcdemand_set_thread_class(size_t cls) { t_class = uint8_t(std::min<size_t>(cls, C_UNSORTED)); }
size_t vicious_gpu_wcdemand_thread_class(void) { return thread_class(); }

}  // extern "C"
