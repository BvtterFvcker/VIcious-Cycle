// `VICIOUS_RAM_ACCOUNT=report`: who holds the process's committed memory, a
// line every 30 s and at exit (`=walk`: an allocation walk every 60 s too).
// Report only: the address-space pass sleeps between slices and takes no
// heap or layer lock.
//
// Also the RAM line (`ramkeep`): `VICIOUS_RAM_KEEP_FREE_MB=report[:MB]`
// says what would be returned when free RAM drops under the figure;
// `VICIOUS_RAM_TRIM=report|1` reports or trims the snapshot pool and reset
// command allocators.

#include <unordered_map>

#include "gpu/memory/shared.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpumips.h"
#include "bridge/gpumirror.h"

#include <psapi.h>

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::ramacct";
constexpr std::string_view KEEP_TARGET = "vicious_gpu::ramkeep";
constexpr uint64_t MB = 1ull << 20;
constexpr uint32_t SLICE = 64;

using Clock = std::chrono::steady_clock;

std::string trimmed_env(const char* name) {
    std::string v = env(name);
    while (!v.empty() && isspace(uint8_t(v.back()))) v.pop_back();
    while (!v.empty() && isspace(uint8_t(v.front()))) v.erase(v.begin());
    return v;
}

enum class Mode { Off, Report, Walk };

Mode mode() {
    static const Mode m = [] {
        std::string v = trimmed_env("VICIOUS_RAM_ACCOUNT");
        if (v == "report" || v == "1") return Mode::Report;
        if (v == "walk") return Mode::Walk;
        return Mode::Off;
    }();
    return m;
}

std::atomic<int64_t> g_default[2];

std::array<uint64_t, 5> process() {
    PROCESS_MEMORY_COUNTERS_EX2 c{};
    c.cb = sizeof c;
    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), c.cb);
    return {uint64_t(c.PrivateUsage), uint64_t(c.WorkingSetSize), uint64_t(c.PrivateWorkingSetSize),
            uint64_t(c.PageFaultCount), uint64_t(c.PeakWorkingSetSize)};
}

std::array<uint64_t, 3> system() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    if (!GlobalMemoryStatusEx(&m)) return {0, 0, 0};
    return {m.ullAvailPhys, m.ullTotalPageFile > m.ullAvailPageFile ? m.ullTotalPageFile - m.ullAvailPageFile : 0,
            m.ullTotalPageFile};
}

bool query(size_t at, MEMORY_BASIC_INFORMATION& m) {
    m = {};
    return VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof m) != 0;
}

double ms_since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

struct Pacer {
    Clock::time_point start = Clock::now(), slice = start;
    uint32_t n = 0;
    uint64_t longest_slice_us = 0;
    uint64_t presents = presented();
    Clock::time_point present_seen = start;
    double longest_frame_ms = 0;

    void poll() {
        uint64_t p = presented();
        if (p != presents) {
            longest_frame_ms = std::max(longest_frame_ms, ms_since(present_seen));
            presents = p;
            present_seen = Clock::now();
        }
    }
    void step() {
        if (++n % SLICE == 0) {
            longest_slice_us = std::max(longest_slice_us, uint64_t(ms_since(slice) * 1e3));
            poll();
            std::this_thread::sleep_for(std::chrono::microseconds(500));
            slice = Clock::now();
        }
    }
    // wall ms, longest slice us, longest frame ms.
    std::tuple<double, uint64_t, double> finish() {
        double wall = ms_since(start);
        longest_slice_us = std::max(longest_slice_us, uint64_t(ms_since(slice) * 1e3));
        auto waited = Clock::now();
        uint64_t before = presents;
        while (presents == before && Clock::now() - waited < std::chrono::seconds(2)) {
            Sleep(1);
            poll();
        }
        if (presents == before) longest_frame_ms = std::max(longest_frame_ms, ms_since(present_seen));
        return {wall, longest_slice_us, longest_frame_ms};
    }
};

using Range = std::pair<size_t, size_t>;

void range_add(void* ctx, size_t base, size_t len) {
    static_cast<std::vector<Range>*>(ctx)->push_back({base, base + len < base ? SIZE_MAX : base + len});
}

std::vector<Range> title_ranges(std::optional<Range> wc, std::optional<Range> arena, uint64_t told) {
    static std::atomic<uint64_t> was{UINT64_MAX};
    static std::mutex lock;
    static std::vector<Range> kept;
    std::lock_guard hold(lock);
    if (was.exchange(told, std::memory_order_relaxed) != told) {
        kept.clear();
        vicious_gpu_regions_reservation_ranges(range_add, &kept);
    }
    std::vector<Range> ranges = kept;
    if (wc) ranges.push_back(*wc);
    if (arena) ranges.push_back(*arena);
    std::sort(ranges.begin(), ranges.end());
    std::vector<Range> merged;
    for (auto [b, e] : ranges) {
        if (!merged.empty() && b <= merged.back().second)
            merged.back().second = std::max(merged.back().second, e);
        else
            merged.push_back({b, e});
    }
    return merged;
}

bool inside(const std::vector<Range>& ranges, size_t at) {
    auto it = std::partition_point(ranges.begin(), ranges.end(), [&](const Range& r) { return r.second <= at; });
    return it != ranges.end() && it->first <= at;
}

struct Others {
    vicious_gpu_ram_others f{};
    std::optional<Range> wc, arena;
    uint64_t wc_fig[6] = {};
    bool has_wc = false;
    uint64_t pager[5] = {};
    bool has_pager = false;
};

Others others() {
    Others r;
    vicious_gpu_pipeline_kept(r.f.kept);
    r.f.given_up = vicious_gpu_mips_given_up_bytes();
    vicious_gpu_shadow_ram_figures(r.f.shadow);
    r.f.told = vicious_gpu_regions_told();
    r.f.has_driver = vicious_gpu_drivercache_figures(r.f.driver);
    r.has_pager = vicious_gpu_pager_ram_figures(r.pager) != 0;
    r.has_wc = vicious_gpu_wcdemand_ram_figures(r.wc_fig) != 0;
    if (r.has_wc) r.wc = Range{size_t(r.wc_fig[0]), size_t(r.wc_fig[1])};
    if (r.has_pager) r.arena = Range{size_t(r.pager[0]), size_t(r.pager[0] + r.pager[1])};
    return r;
}

struct Space {
    uint64_t title_wc = 0, title_arena = 0, title_rest = 0, title_mapped = 0, host_wc = 0, host[3] = {}, mapped = 0,
             image = 0, regions = 0;
    double wall_ms = 0;
    uint64_t slice_us = 0;
    double frame_ms = 0;
};

Space space(const Others& r) {
    auto title = title_ranges(r.wc, r.arena, r.f.told);
    auto in_one = [](const std::optional<Range>& o, size_t at) { return o && o->first <= at && at < o->second; };
    Pacer pacer;
    Space s;
    size_t at = 0;
    MEMORY_BASIC_INFORMATION m;
    while (query(at, m)) {
        pacer.step();
        s.regions++;
        size_t base = size_t(m.BaseAddress);
        size_t end = base + m.RegionSize;
        if (end < base || end <= at) break;
        if (m.State == MEM_COMMIT) {
            uint64_t bytes = m.RegionSize;
            bool in_title = inside(title, base);
            if (m.Type == MEM_PRIVATE && in_title) {
                if (in_one(r.wc, base))
                    s.title_wc += bytes;
                else if (in_one(r.arena, base))
                    s.title_arena += bytes;
                else
                    s.title_rest += bytes;
            } else if (m.Type == MEM_PRIVATE && (m.Protect & PAGE_WRITECOMBINE)) {
                s.host_wc += bytes;
            } else if (m.Type == MEM_PRIVATE) {
                s.host[bytes < MB ? 0 : bytes < 64 * MB ? 1 : 2] += bytes;
            } else if (m.Type == MEM_MAPPED && in_title) {
                s.title_mapped += bytes;
            } else if (m.Type == MEM_MAPPED) {
                s.mapped += bytes;
            } else if (m.Type == MEM_IMAGE) {
                s.image += bytes;
            }
        }
        at = end;
    }
    std::tie(s.wall_ms, s.slice_us, s.frame_ms) = pacer.finish();
    return s;
}

struct Sample {
    bool has_groups = false;
    uint64_t groups[8] = {};
    Space space;
};

std::mutex g_last_lock;
std::optional<Sample> g_last;
std::optional<Clock::time_point> g_start;
std::once_flag g_start_once;
std::atomic<uint64_t> g_faults{0}, g_last_at{0}, g_worst_frame_us{0};

Clock::time_point start_at() {
    std::call_once(g_start_once, [] { g_start = Clock::now(); });
    return *g_start;
}

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (v > was && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}

void line(const Sample& s, const char* when) {
    auto mb = [](uint64_t b) { return b / MB; };
    uint64_t now_ms = uint64_t(ms_since(start_at()));
    auto [priv, ws, ws_private, faults, ws_peak] = process();
    auto [free, commit, limit] = system();
    uint64_t faults_was = g_faults.exchange(faults, std::memory_order_relaxed);
    uint64_t faults_since = faults > faults_was ? faults - faults_was : 0;
    uint64_t last_at = g_last_at.exchange(now_ms, std::memory_order_relaxed);
    double secs = std::max(double(now_ms > last_at ? now_ms - last_at : 0) / 1000.0, 0.001);
    uint64_t own = s.has_groups ? s.groups[1] : 0, shared = s.has_groups ? s.groups[5] : 0;
    std::string card = s.has_groups
                           ? std::format("card own use {} of budget {}, PC shared with the card (D3D12 memory in the PC) "
                                         "{} of {}",
                                         mb(s.groups[1]), mb(s.groups[0]), mb(s.groups[5]), mb(s.groups[4]))
                           : std::string("the system gives no card figures");
    Others r = others();
    const Space& sp = s.space;
    uint64_t title_private = sp.title_wc + sp.title_arena + sp.title_rest;
    std::string driver = r.f.has_driver
                             ? std::format("{} views of {} MB, {} resident at the last look, {} taken out since the start",
                                           r.f.driver[0], mb(r.f.driver[1]), mb(r.f.driver[2]), mb(r.f.driver[3]))
                             : std::string("not looked at (VICIOUS_DRIVER_CACHE_TRIM)");
    int64_t unnamed = int64_t(priv) - int64_t(own) - int64_t(shared) - int64_t(title_private);
    std::string wc_part =
        r.has_wc ? std::format(" [by the layer's count {} now, {} at most; {} pages committed outside an allocation, {} "
                               "commits refused]",
                               mb(r.wc_fig[2]), mb(r.wc_fig[3]), r.wc_fig[4], r.wc_fig[5])
                 : std::string();
    std::string arena_part = r.has_pager ? std::format(" [by the layer's count {}; the title's used {} of budget {}]",
                                                         mb(r.pager[2]), mb(r.pager[3]), mb(r.pager[4]))
                                           : std::string();
    logf(Level::Info, TARGET,
         "RAM account (VICIOUS_RAM_ACCOUNT){}, minute {:.1f}, MB: process private {}, working set {} (private part {}, "
         "shared part {}, peak {}), page faults {} since the last line ({:.0f} a second); system free RAM {}, commit {} "
         "of {}; {}; title memory committed private {} (write-combined heap {}{}; streaming arena {}{}; pools and other "
         "reservations {}), mapped there {}; texture pages given up since the start {}; the title's default allocations "
         "alive {} of {} MB (in the process heap); private outside the title: write-combined {}, others in regions "
         "under 1 MiB {}, 1-64 MiB {}, 64 MiB and up {}; mapped elsewhere {}, images {}; shader containers {} of {} MB, "
         "translations {} of {} MB; driver shader cache: {}; UNNAMED {} (private less card own use, PC shared use and "
         "title committed private: the heaps, the layer, the runtime and the driver); pass: {} regions in {:.1f} ms, "
         "longest slice {} us, longest frame overlapping it {:.1f} ms (must be small; run's worst {:.1f} ms)",
         when, double(now_ms) / 60000.0, mb(priv), mb(ws), mb(ws_private), mb(ws > ws_private ? ws - ws_private : 0),
         mb(ws_peak), faults_since, double(faults_since) / secs, mb(free), mb(commit), mb(limit), card, mb(title_private),
         mb(sp.title_wc), wc_part, mb(sp.title_arena), arena_part, mb(sp.title_rest), mb(sp.title_mapped),
         mb(r.f.given_up), g_default[0].load(std::memory_order_relaxed),
         uint64_t(std::max<int64_t>(g_default[1].load(std::memory_order_relaxed), 0)) / MB, mb(sp.host_wc),
         mb(sp.host[0]), mb(sp.host[1]), mb(sp.host[2]), mb(sp.mapped), mb(sp.image), r.f.kept[0], mb(r.f.kept[1]),
         r.f.kept[2], mb(r.f.kept[3]), driver, unnamed / int64_t(MB), sp.regions, sp.wall_ms, sp.slice_us, sp.frame_ms,
         double(g_worst_frame_us.load(std::memory_order_relaxed)) / 1e3);
}

const char* private_kind(size_t base, uint32_t protect, uint64_t bytes, const std::vector<Range>& title,
                         const std::vector<size_t>& heaps) {
    if (inside(title, base)) return "title reservations";
    if (std::find(heaps.begin(), heaps.end(), base) != heaps.end()) return "heaps' first segments";
    if (protect & PAGE_WRITECOMBINE) return "write-combined";
    if (bytes < MB) return "others under 1 MiB";
    if (bytes < 4 * MB) return "others 1-4 MiB";
    if (bytes <= 4 * MB + 64 * 1024) return "others of 4 MiB";
    if (bytes < 64 * MB) return "others 4-64 MiB";
    return "others 64 MiB and up";
}

using Before = std::unordered_map<size_t, std::pair<uint64_t, const char*>>;

void walk(Before& before) {
    Others r = others();
    auto title = title_ranges(r.wc, r.arena, r.f.told);
    std::vector<size_t> heap_bases;
    {
        DWORD n = GetProcessHeaps(0, nullptr);
        std::vector<HANDLE> h(size_t(n) + 16);
        DWORD got = GetProcessHeaps(DWORD(h.size()), h.data());
        h.resize(std::min<size_t>(got, h.size()));
        for (HANDLE p : h) heap_bases.push_back(size_t(p));
    }
    Pacer pacer;
    std::unordered_map<size_t, std::pair<uint64_t, uint32_t>> allocs;
    std::unordered_map<size_t, uint64_t> mapped;
    uint64_t image = 0, regions = 0;
    size_t at = 0;
    MEMORY_BASIC_INFORMATION m;
    while (query(at, m)) {
        pacer.step();
        regions++;
        size_t base = size_t(m.BaseAddress), end = base + m.RegionSize;
        if (end < base || end <= at) break;
        if (m.State == MEM_COMMIT) {
            size_t ab = size_t(m.AllocationBase);
            uint64_t bytes = m.RegionSize;
            if (m.Type == MEM_PRIVATE) {
                auto [it, made] = allocs.try_emplace(ab, 0, m.Protect);
                it->second.first += bytes;
                it->second.second |= m.Protect & PAGE_WRITECOMBINE;
            } else if (m.Type == MEM_MAPPED) {
                mapped[ab] += bytes;
            } else if (m.Type == MEM_IMAGE) {
                image += bytes;
            }
        }
        at = end;
    }
    std::vector<std::tuple<const char*, uint64_t, uint64_t>> kinds;
    Before now;
    for (auto& [base, a] : allocs) {
        const char* kind = private_kind(base, a.second, a.first, title, heap_bases);
        now[base] = {a.first, kind};
        auto k = std::find_if(kinds.begin(), kinds.end(), [&](auto& t) { return std::get<0>(t) == kind; });
        if (k != kinds.end()) {
            std::get<1>(*k) += a.first;
            std::get<2>(*k) += 1;
        } else {
            kinds.emplace_back(kind, a.first, 1);
        }
    }
    std::stable_sort(kinds.begin(), kinds.end(), [](auto& x, auto& y) { return std::get<1>(x) > std::get<1>(y); });
    uint64_t driver = 0, driver_views = 0, other_mapped = 0;
    wchar_t name[1024];
    for (auto& [base, bytes] : mapped) {
        pacer.step();
        DWORD n = K32GetMappedFileNameW(GetCurrentProcess(), reinterpret_cast<void*>(base), name, 1024);
        if (n > 0 && vicious_gpu_drivercache_is_driver_cache(reinterpret_cast<const uint16_t*>(name), n)) {
            driver += bytes;
            driver_views++;
        } else {
            other_mapped += bytes;
        }
    }
    auto [wall, slice_us, frame_ms] = pacer.finish();
    fetch_max(g_worst_frame_us, uint64_t(frame_ms * 1e3));
    std::vector<std::tuple<size_t, uint64_t, int64_t, const char*>> grew;
    for (auto& [b, v] : now) {
        auto p = before.find(b);
        int64_t d = int64_t(v.first) - (p == before.end() ? 0 : int64_t(p->second.first));
        if (d > 0) grew.emplace_back(b, v.first, d, v.second);
    }
    bool first = before.empty();
    std::stable_sort(grew.begin(), grew.end(), [](auto& x, auto& y) { return std::get<2>(x) > std::get<2>(y); });
    auto mb = [](uint64_t b) { return b / MB; };
    std::string by, top;
    for (auto& [kind, bytes, count] : kinds) {
        if (!by.empty()) by += ", ";
        by += std::format("{} {} ({})", kind, mb(bytes), count);
    }
    for (size_t i = 0; i < grew.size() && i < 8; i++) {
        auto& [b, bytes, d, kind] = grew[i];
        if (!top.empty()) top += ", ";
        top += std::format("{:#x} {} now {} (+{})", b, kind, mb(bytes), d / int64_t(MB));
    }
    logf(Level::Info, TARGET,
         "RAM walk (VICIOUS_RAM_ACCOUNT=walk), MB: committed private by kind {}; mapped: driver shader cache {} in {} "
         "views, other {}; images {}; {} regions, {} allocations, walked in {:.1f} ms, longest slice {} us, longest frame "
         "overlapping it {:.1f} ms (must be small); the eight allocations that grew most {}: {}",
         by, mb(driver), driver_views, mb(other_mapped), mb(image), regions, allocs.size(), wall, slice_us, frame_ms,
         first ? "(first walk: their size)" : "since the last walk", top);
    before = std::move(now);
}

void run() {
    start_at();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    std::optional<Clock::time_point> walked;
    Before before;
    for (;;) {
        Sample s;
        s.has_groups = vicious_gpu_video_memory_groups(s.groups) != 0;
        s.space = space(others());
        fetch_max(g_worst_frame_us, uint64_t(s.space.frame_ms * 1e3));
        line(s, "");
        {
            std::lock_guard hold(g_last_lock);
            g_last = s;
        }
        if (mode() == Mode::Walk && (!walked || Clock::now() - *walked >= std::chrono::seconds(60))) {
            walked = Clock::now();
            walk(before);
        }
        std::this_thread::sleep_for(std::chrono::seconds(30));
    }
}

void at_exit() {
    std::optional<Sample> last;
    if (g_last_lock.try_lock()) {
        last = g_last;
        g_last_lock.unlock();
    }
    if (last) line(*last, " (at exit; address-space and card figures as of the last line)");
}

// ---- the RAM line ----

constexpr uint64_t DEFAULT_FREE_MB = 3000;

std::pair<bool, uint64_t> keep() {
    std::string v = trimmed_env("VICIOUS_RAM_KEEP_FREE_MB");
    if (v.empty() && !env_set("VICIOUS_RAM_KEEP_FREE_MB")) return {false, DEFAULT_FREE_MB};
    auto figure = [](std::string_view s) -> std::optional<uint64_t> {
        uint64_t n = 0;
        if (s.empty()) return std::nullopt;
        for (char ch : s) {
            if (ch < '0' || ch > '9') return std::nullopt;
            n = n * 10 + uint64_t(ch - '0');
        }
        return n > 0 ? std::optional(n) : std::nullopt;
    };
    size_t colon = v.find(':');
    if (colon != std::string::npos && v.substr(0, colon) == "report")
        return {true, figure(std::string_view(v).substr(colon + 1)).value_or(DEFAULT_FREE_MB)};
    if (v == "report") return {true, DEFAULT_FREE_MB};
    auto n = figure(v);
    return n ? std::pair{true, *n} : std::pair{false, DEFAULT_FREE_MB};
}

enum class Trim { Off, Report, Live };

Trim trim_mode() {
    std::string v = trimmed_env("VICIOUS_RAM_TRIM");
    if (v == "report") return Trim::Report;
    if (v == "1") return Trim::Live;
    return Trim::Off;
}

std::atomic<uint64_t> g_fig[7] = {0, UINT64_MAX, 0, 0, 0, 0, 0};

uint64_t pc_of(const vicious_gpu_account& a, Pool p) { return a.pools[size_t(p)][size_t(Place::Pc)]; }

void would(uint64_t free, uint64_t figure) {
    auto mb = [](uint64_t b) { return b / MB; };
    auto p = process();
    Others r = others();
    uint64_t r2;
    const char* r2_how;
    if (r.f.has_driver) {
        r2 = r.f.driver[2];
        r2_how = "at the driver cache's last look";
    } else {
        r2 = p[1] > p[2] ? p[1] - p[2] : 0;
        r2_how = "the working set's shared part, the most it can be";
    }
    uint64_t alloc[3];
    vicious_gpu_allocators_ram_figures(alloc);
    uint64_t r7 = r.f.kept[1] + r.f.kept[3];
    vicious_gpu_account a = account_now();
    uint64_t r6 = pc_of(a, Pool::Copies);
    uint64_t arena = r.has_pager ? r.pager[2] : 0;
    uint64_t r5 = arena > r.f.given_up ? arena - r.f.given_up : 0;
    uint64_t sure = r2 + r.f.shadow[9] + r7;
    fetch_max(g_fig[2], mb(sure));
    logf(Level::Info, KEEP_TARGET,
         "RAM line (VICIOUS_RAM_KEEP_FREE_MB=report): free RAM {} MB, under {} MB; it WOULD return, in order of cost: R2 "
         "driver shader-cache views {} MB ({}); R4 snapshot pool {} MB in {} buffers, {} reset command allocators "
         "(bytes not known); R7 shader containers and translations {} MB; then by what the account shows: R6 the "
         "layer's copies in the PC {} MB (staging twins among them: the most), R5 streaming arena committed less "
         "texture pages given up {} MB (the most); sure part (R2 + R4 pool + R7) {} MB; process private {} MB, working "
         "set {} MB; nothing done (report)",
         mb(free), figure, mb(r2), r2_how, mb(r.f.shadow[9]), r.f.shadow[8], alloc[1], mb(r7), mb(r6), mb(r5), mb(sure),
         mb(p[0]), mb(p[1]));
}

void standing_line() {
    auto mb = [](uint64_t b) { return b / MB; };
    Others r = others();
    uint64_t alloc[3];
    vicious_gpu_allocators_ram_figures(alloc);
    vicious_gpu_account a = account_now();
    logf(Level::Info, KEEP_TARGET,
         "RAM trim (VICIOUS_RAM_TRIM=report): standing memory held: snapshot pool {} MB in {} buffers; command "
         "allocators {} alive, {} reset and free, {} made since the start; upload and staging in the PC {} MB, "
         "read-backs {} MB (not trimmed: counted only); free in the layer's heaps in the PC {} MB",
         mb(r.f.shadow[9]), r.f.shadow[8], alloc[0], alloc[1], alloc[2], mb(pc_of(a, Pool::Upload)),
         mb(pc_of(a, Pool::ReadBack)), mb(a.free[1]));
}

uint64_t trim_now(uint64_t free_before) {
    auto mb = [](uint64_t b) { return b / MB; };
    auto t0 = Clock::now();
    uint64_t private_before = process()[0];
    uint64_t pool = vicious_gpu_shadow_ram_trim_pool();
    uint64_t released = vicious_gpu_allocators_ram_trim_free(2);
    uint64_t alloc[3];
    vicious_gpu_allocators_ram_figures(alloc);
    uint64_t private_after = process()[0];
    uint64_t free_after = system()[0];
    g_fig[3].fetch_add(1, std::memory_order_relaxed);
    g_fig[4].fetch_add(mb(pool), std::memory_order_relaxed);
    g_fig[5].fetch_add(released, std::memory_order_relaxed);
    logf(Level::Info, KEEP_TARGET,
         "RAM trim (VICIOUS_RAM_TRIM=1): free RAM {} MB under the figure: snapshot pool {} MB given back, {} reset "
         "command allocators released (2 of each kind kept); process private {} -> {} MB ({} MB returned), free RAM {} "
         "-> {} MB; {} us",
         mb(free_before), mb(pool), released, mb(private_before), mb(private_after),
         (int64_t(private_before) - int64_t(private_after)) / int64_t(MB), mb(free_before), mb(free_after),
         uint64_t(ms_since(t0) * 1e3));
    return alloc[2];
}

void keep_exit() {
    uint64_t f[7];
    for (size_t i = 0; i < 7; i++) f[i] = g_fig[i].load(std::memory_order_relaxed);
    logf(Level::Info, KEEP_TARGET,
         "RAM line at exit: looks under the figure {} (lowest free RAM {} MB), the most it would have returned (sure "
         "part) {} MB; trims {}, MB returned by the snapshot pool {}, command allocators released {}, made again within "
         "30 s of a trim {}",
         f[0], f[1] == UINT64_MAX ? std::string("-") : std::to_string(f[1]), f[2], f[3], f[4], f[5], f[6]);
}

struct KeepRun {
    bool report;
    uint64_t figure;
    Trim trim;
};
KeepRun g_keep_run{};

void keep_loop() {
    auto [report, figure, trim] = g_keep_run;
    std::optional<Clock::time_point> said, standing;
    std::optional<std::pair<Clock::time_point, uint64_t>> trimmed;
    auto every = std::chrono::seconds(30);
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(10));
        uint64_t free = system()[0];
        bool under = free < figure * MB;
        if (report && under) {
            g_fig[0].fetch_add(1, std::memory_order_relaxed);
            uint64_t low = g_fig[1].load(std::memory_order_relaxed);
            while (free / MB < low && !g_fig[1].compare_exchange_weak(low, free / MB, std::memory_order_relaxed)) {
            }
            if (!said || Clock::now() - *said >= every) {
                said = Clock::now();
                would(free, figure);
            }
        }
        if (trim == Trim::Report && (!standing || Clock::now() - *standing >= every)) {
            standing = Clock::now();
            standing_line();
        }
        if (trimmed && Clock::now() - trimmed->first >= every) {
            uint64_t alloc[3];
            vicious_gpu_allocators_ram_figures(alloc);
            uint64_t again = alloc[2] > trimmed->second ? alloc[2] - trimmed->second : 0;
            g_fig[6].fetch_add(again, std::memory_order_relaxed);
            logf(Level::Info, KEEP_TARGET,
                 "RAM trim (VICIOUS_RAM_TRIM=1): command allocators made again in the 30 s after the trim {}", again);
            trimmed.reset();
        }
        if (trim == Trim::Live && under && !trimmed) trimmed = std::pair{Clock::now(), trim_now(free)};
    }
}

void keep_start() {
    auto [report, figure] = keep();
    Trim trim = trim_mode();
    if (!report && trim == Trim::Off) return;
    logf(Level::Info, KEEP_TARGET, "RAM line: VICIOUS_RAM_KEEP_FREE_MB {} (figure {} MB), VICIOUS_RAM_TRIM {}",
         report ? "report (what it would return; nothing done)" : "off", figure,
         trim == Trim::Off      ? "off"
         : trim == Trim::Report ? "report"
                                : "1 (snapshot pool and reset command allocators trimmed under the figure)");
    on_exit(keep_exit);
    g_keep_run = {report, figure, trim};
    spawn("vicious ram keep", keep_loop);
}

}  // namespace

void ramacct_second() {
    static std::once_flag started;
    std::call_once(started, [] {
        if (mode() != Mode::Off) {
            bool w = mode() == Mode::Walk;
            logf(Level::Info, TARGET,
                 "VICIOUS_RAM_ACCOUNT={}: who holds the process's committed memory, a line every 30 s and at exit{} "
                 "(report only; no heap or layer lock taken)",
                 w ? "walk" : "report", w ? ", an allocation walk every 60 s" : "");
            on_exit(at_exit);
            spawn("vicious ram account", run);
        }
        vicious_gpu_drivercache_start();
        vicious_gpu_memman_start();
        keep_start();
        vicious_gpu_heaptrack_start();
    });
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

void vicious_gpu_ramacct_title_default(intptr_t bytes) {
    if (mode() == Mode::Off) return;
    g_default[0].fetch_add(bytes > 0 ? 1 : bytes < 0 ? -1 : 0, std::memory_order_relaxed);
    g_default[1].fetch_add(int64_t(bytes), std::memory_order_relaxed);
}

void vicious_gpu_ramacct_process(uint64_t out[5]) {
    auto p = process();
    std::copy(p.begin(), p.end(), out);
}

void vicious_gpu_ramacct_system(uint64_t out[3]) {
    auto s = system();
    std::copy(s.begin(), s.end(), out);
}

}  // extern "C"
