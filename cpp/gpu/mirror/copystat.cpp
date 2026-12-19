// Diagnostics: where the submission copies of title memory go (which ranges,
// how often, of what memory) and what limits their rate, logged with the
// frame-rate line.
#include "gpu/mirror/shadow.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <psapi.h>

#include <map>
#include <thread>
#include <unordered_map>

#include "bridge/gpu.h"
#include "bridge/gpucommands.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpudraw.h"
#include "bridge/gpuhost.h"
#include "bridge/gpulist.h"
#include "bridge/gpumem.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpurender.h"
#include "bridge/gpuresource.h"
#include "bridge/gpurt.h"
#include "bridge/gputexevents.h"
#include "bridge/gpuviews.h"
#include "bridge/translator.h"

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::copystat";
constexpr auto RELAXED = std::memory_order_relaxed;

// Counters since the last line, by CopyStat (copystat::C's order).
constexpr size_t COUNTERS = 80;
std::atomic<uint64_t> count_[COUNTERS];

size_t at(CopyStat c) { return size_t(c); }

struct PairHash {
    size_t operator()(const std::pair<size_t, size_t>& p) const noexcept {
        return std::hash<size_t>()(p.first) ^ (std::hash<size_t>()(p.second) * 0x9E3779B97F4A7C15ull);
    }
};

// Per source range (start, length): copies, bytes, microseconds, memory type.
struct RangeUse {
    uint64_t n = 0, bytes = 0, us = 0;
    uint32_t kind = 0;
};
std::mutex ranges_lock_;
std::unordered_map<std::pair<size_t, size_t>, RangeUse, PairHash> ranges_;

// Per range copied whole because its memory is not watched (start, length):
// copies and microseconds.
std::mutex whole_lock_;
std::unordered_map<std::pair<size_t, size_t>, std::pair<uint64_t, uint64_t>, PairHash> whole_;

// The longest wait for the card since the last line: microseconds, and what
// ran (lists and pipelines).
std::mutex longest_lock_;
std::pair<uint64_t, std::string> longest_{0, {}};

// The waits for the card since the last line by what ran (lists and
// pipelines): how many, and their microseconds.
std::mutex waits_lock_;
std::unordered_map<std::string, std::pair<uint64_t, uint64_t>> waits_by_work_;

// With VICIOUS_GPU_TIMING: the commands' time on the card since the last line
// by what they ran (a pipeline, or the kind of command): how many, their
// microseconds, and the longest one's.
struct CommandTime {
    uint64_t n = 0, us = 0, longest = 0;
};
std::mutex commands_lock_;
std::unordered_map<std::string, CommandTime> commands_by_work_;

// What the timing run's commands read, as the draw state's placements name
// it. The last four are the host's own buffers of programs that read title
// memory by address or pick buffers from the view heap: the directory of
// title memory by address in the PC's or the card's memory, the fault notes
// (PC memory), the element strides by heap slot in the PC's memory.
constexpr std::array<std::string_view, 9> MEM_WORDS = {"pcw",     "pcb",      "mapped",    "card",      "up",
                                                       "dir-pc", "dir-card", "faults-pc", "strides-pc"};

// The words of MEM_WORDS that a program reads in the PC's memory on its
// common path (every access, not only a miss): host copies there, and our
// directory or stride table there.
constexpr std::array<std::string_view, 4> PC_WORDS = {"pcw", "pcb", "dir-pc", "strides-pc"};

// The timing run's commands by where what they read lives: reading some host
// copy in the PC's memory, the others; then by PC_WORDS, binding anything in
// the PC's memory read on the common path, and the others; then those
// reading each of MEM_WORDS (a command may count in several): how many,
// microseconds.
std::mutex mem_timed_lock_;
std::array<std::pair<uint64_t, uint64_t>, 4 + MEM_WORDS.size()> mem_timed_{};

// How many of the timing run's slowest programs (by card time a frame, as
// the report ranks them) get their bindings said in the report.
constexpr size_t WHERE_COUNT = 24;

// The keys (command_key) of the slowest programs of the last report, whose
// commands note what they bind (copystat_where_note) until the next one.
std::mutex where_wanted_lock_;
std::vector<std::string> where_wanted_;

// What the commands of where_wanted_ bind, by key: the last command's text,
// and how many commands noted one since the last report.
std::mutex where_seen_lock_;
std::unordered_map<std::string, std::pair<std::string, uint64_t>> where_seen_;

// Per range compared after a submission (start, length): times, and the bytes
// of it written back to the title.
std::mutex compared_lock_;
std::unordered_map<std::pair<size_t, size_t>, std::pair<uint64_t, uint64_t>, PairHash> compared_;

// Our own allocations alive now, by size of block (under 4 KiB, to 64 KiB, to
// 1 MiB, larger): bytes, then blocks, as a counting allocator in front of
// the system's heap tells each block here (`own`, `big`; nothing feeds them
// now, so the line shows zeros). The memory map's "process heap segments"
// hold the blocks under about half a megabyte of ours, of the graphics
// runtime and of the
// driver alike (3.5 GB in one run's gameplay, growing by some 2 MB a frame,
// and nothing said whose): this says which part is ours. Bigger blocks are
// allocations of their own in the map.
std::atomic<uint64_t> own_[8];

// The class of own_ a block of size bytes counts in.
size_t block_class(size_t size) {
    if (size < 0x1000) return 0;
    if (size < 0x1'0000) return 1;
    if (size < 0x10'0000) return 2;
    return 3;
}

void own(size_t size, bool made) {
    size_t c = block_class(size);
    if (made) {
        own_[c].fetch_add(size, RELAXED);
        own_[4 + c].fetch_add(1, RELAXED);
    } else {
        own_[c].fetch_sub(size, RELAXED);
        own_[4 + c].fetch_sub(1, RELAXED);
    }
}

// Our own blocks of BIG bytes and more alive now: where each is (0: none) and
// its bytes. The memory map lists the process's big allocations by size
// without saying whose they are (one run: one of 544 MB, one of 401 MB, two of
// 174 MB, two of 115 MB); the sizes here say which of them are ours.
std::atomic<size_t> big_at_[64];
std::atomic<uint64_t> big_bytes_[64];
constexpr size_t BIG = size_t(32) << 20;

// A block of BIG bytes or more was made at at, or released there.
void big(void* at, size_t size, bool made) {
    if (size < BIG) return;
    for (size_t i = 0; i < 64; i++) {
        if (made) {
            size_t none = 0;
            if (big_at_[i].compare_exchange_strong(none, size_t(at), RELAXED, RELAXED)) {
                big_bytes_[i].store(size, RELAXED);
                return;
            }
        } else if (big_at_[i].load(RELAXED) == size_t(at)) {
            big_bytes_[i].store(0, RELAXED);
            big_at_[i].store(0, RELAXED);
            return;
        }
    }
}

// The sizes of our own big blocks alive, largest first, in MB.
std::string big_blocks() {
    std::vector<uint64_t> sizes;
    for (auto& b : big_bytes_)
        if (uint64_t v = b.load(RELAXED); v != 0) sizes.push_back(v);
    std::sort(sizes.begin(), sizes.end(), std::greater<>());
    std::string text;
    for (uint64_t b : sizes) {
        if (!text.empty()) text += ", ";
        text += std::format("{:.2f}", double(b) / double(1 << 20));
    }
    return text.empty() ? "none" : text;
}

PROCESS_MEMORY_COUNTERS process_counters() {
    PROCESS_MEMORY_COUNTERS c{};
    c.cb = sizeof c;
    K32GetProcessMemoryInfo(GetCurrentProcess(), &c, c.cb);
    return c;
}

// The process's memory in bytes: in physical memory, and committed (private
// bytes).
std::pair<uint64_t, uint64_t> process_memory() {
    PROCESS_MEMORY_COUNTERS c = process_counters();
    return {uint64_t(c.WorkingSetSize), uint64_t(c.PagefileUsage)};
}

// The PC's memory in bytes: physical memory free, and what is left to commit.
std::pair<uint64_t, uint64_t> system_memory() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    GlobalMemoryStatusEx(&m);
    return {m.ullAvailPhys, m.ullAvailPageFile};
}

// Asks which of the pages in asked are in physical memory and adds the bytes
// each stands for (kind, bytes) to its kind.
void in_memory(std::vector<PSAPI_WORKING_SET_EX_INFORMATION>& asked, std::vector<std::pair<size_t, uint64_t>>& stands,
               std::array<uint64_t, 10>& present) {
    if (K32QueryWorkingSetEx(GetCurrentProcess(), asked.data(), DWORD(asked.size() * sizeof asked[0]))) {
        for (size_t i = 0; i < asked.size(); i++)
            // Bit 0 of the answer: the page is in the process's memory.
            if (asked[i].VirtualAttributes.Flags & 1) present[stands[i].first] += stands[i].second;
    }
    asked.clear();
    stands.clear();
}

// Logs what the process has committed by kind, from a walk of its address
// space, and how much of each kind is in physical memory (one page in sixteen
// is asked about). The kinds tell the title's own memory from ours: the
// title's heaps and page views lie at console addresses (below 1 TiB),
// everything the host allocates lies far above. One run, seen from outside at
// 18.0 GB private: 4.6 GB the title's heaps, 2.6 GB in 162 segments of the
// process heap, 2.7 GB in 707 allocations of 4 MiB (windows of title memory),
// 0.46 GB the pipeline library's file; mapped and so not private: 6.2 GB the
// title's page pool, 2.0 GB the driver's shader cache file.
// shortcut: the walk takes about 0.6 s on a thread of its own, and a query of
// a region of gigabytes holds up other threads' memory calls for its length
// (89 ms for the 6.2 GB pool), so it runs with every sixth memory line only.
void log_memory_map() {
    static constexpr std::array<const char*, 10> KINDS = {
        "the title's heaps (private, console addresses)",
        "views of the title's pages (mapped, console addresses)",
        "the title's page pool (mapped, 1 GB and more)",
        "process heap segments (private, 15.8 MB each)",
        "windows of title memory and other 4 MiB allocations",
        "write-combined (buffers shared with the card)",
        "other private allocations of 1 MB and more",
        "other private allocations under 1 MB",
        "files and other mappings at host addresses",
        "programs and libraries",
    };
    // Console addresses lie below this.
    constexpr size_t HOST = size_t(1) << 40;
    // One page asked about stands for this much.
    constexpr size_t STEP = 64 << 10;
    auto started = std::chrono::steady_clock::now();
    // Allocation, start, bytes, committed, type, protection.
    struct Region {
        size_t base, start, size;
        bool committed;
        DWORD type, protect;
    };
    std::vector<Region> regions;
    size_t at = 0;
    for (;;) {
        MEMORY_BASIC_INFORMATION m{};
        if (VirtualQuery(reinterpret_cast<const void*>(at), &m, sizeof m) == 0) break;
        if (m.State != MEM_FREE)
            regions.push_back({size_t(m.AllocationBase), size_t(m.BaseAddress), m.RegionSize, m.State == MEM_COMMIT,
                               m.Type, m.Protect});
        size_t base = size_t(m.BaseAddress);
        size_t next = base > SIZE_MAX - m.RegionSize ? SIZE_MAX : base + m.RegionSize;
        if (next <= at) break;
        at = next;
    }
    // Each allocation's whole size, reserved parts included.
    std::unordered_map<size_t, size_t> whole;
    for (const Region& r : regions) whole[r.base] += r.size;
    auto whole_of = [&](size_t base) {
        auto it = whole.find(base);
        return it == whole.end() ? size_t(0) : it->second;
    };
    auto kind = [&](const Region& r) -> size_t {
        size_t size = whole_of(r.base);
        bool console = r.base < HOST;
        if (r.type == MEM_IMAGE) return 9;
        if (r.type == MEM_MAPPED) {
            if (!console) return 8;
            return size >= (size_t(1) << 30) ? 2 : 1;
        }
        if (console) return 0;
        if (size == 0xfd'0000) return 3;
        if (size == (size_t(4) << 20)) return 4;
        if (r.protect & PAGE_WRITECOMBINE) return 5;
        if (size >= (size_t(1) << 20)) return 6;
        return 7;
    };
    std::array<uint64_t, 10> committed{}, present{};
    std::vector<PSAPI_WORKING_SET_EX_INFORMATION> asked;
    asked.reserve(4096);
    std::vector<std::pair<size_t, uint64_t>> stands;
    stands.reserve(4096);
    for (const Region& r : regions) {
        if (!r.committed) continue;
        size_t k = kind(r);
        committed[k] += r.size;
        for (size_t offset = 0; offset < r.size; offset += STEP) {
            PSAPI_WORKING_SET_EX_INFORMATION a{};
            a.VirtualAddress = reinterpret_cast<void*>(r.start + offset);
            asked.push_back(a);
            stands.emplace_back(k, std::min(STEP, r.size - offset));
            if (asked.size() == 4096) in_memory(asked, stands, present);
        }
    }
    if (!asked.empty()) in_memory(asked, stands, present);
    std::string text;
    for (size_t k = 0; k < KINDS.size(); k++) {
        if (committed[k] == 0) continue;
        if (!text.empty()) text += "; ";
        text += std::format("{} {} MB ({} MB in memory)", KINDS[k], committed[k] >> 20, present[k] >> 20);
    }
    logf(Level::Debug, TARGET, "memory map ({} regions, {} ms): {}", regions.size(),
         std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count(),
         text);
    // The private allocations the kinds above leave as "other" (and the
    // write-combined ones), grouped by their size: the sizes name their owners
    // (the pipeline library's file to the byte, a snapshot buffer of a title
    // heap's size, the driver's blocks). Committed bytes by allocation first,
    // then allocations by (kind, whole size).
    std::unordered_map<size_t, std::pair<size_t, uint64_t>> by_allocation;
    for (const Region& r : regions) {
        if (!r.committed) continue;
        size_t k = kind(r);
        if (k == 5 || k == 6) by_allocation.try_emplace(r.base, k, 0).first->second.second += r.size;
    }
    std::map<std::pair<size_t, size_t>, std::pair<uint64_t, uint64_t>> grouped;
    for (const auto& [base, kb] : by_allocation) {
        auto& g = grouped[{kb.first, whole_of(base)}];
        g.first++;
        g.second += kb.second;
    }
    std::vector<std::pair<std::pair<size_t, size_t>, std::pair<uint64_t, uint64_t>>> groups(grouped.begin(),
                                                                                         grouped.end());
    std::stable_sort(groups.begin(), groups.end(),
                     [](const auto& a, const auto& b) { return a.second.second > b.second.second; });
    std::string biggest;
    size_t said = std::min<size_t>(groups.size(), 20);
    for (size_t i = 0; i < said; i++) {
        auto [ks, nb] = groups[i];
        if (!biggest.empty()) biggest += "; ";
        biggest += std::format("{} of {:.2f} MB{}: {} MB", nb.first, double(ks.second) / double(1 << 20),
                               ks.first == 5 ? " write-combined" : "", nb.second >> 20);
    }
    logf(Level::Debug, TARGET,
         "memory map, other private allocations by size, the {} biggest groups of {} (committed): {}", said,
         groups.size(), biggest);
}

double mib(uint64_t v) { return double(v) / double(1 << 20); }

// The modules' reports, in the frame line's order. Bvh, Dlss, Sharpen,
// DlssFg, Rt, LoopReport and AskWhy keep their places in the list; their
// reports are called where they are printed (cpp\gpu\rt\bvh.cpp,
// cpp\gpu\present\sharpen.cpp, cpp\gpu\rt\rtreport.cpp, ...).
enum class ModuleReport : uint32_t {
    DrawWindow,
    Barriers,
    Passes,
    RootSize,
    PipelineBlobs,
    PipelineLiveQuads,
    DrawInput,
    PipelineLaneReads,
    PipelineLdsMeetings,
    ShaderReplace,
    Bvh,
    Dlss,
    Sharpen,
    DlssFg,
    Rt,
    LoopReport,
    Query,
    TexEvents,
    FormatViews,
    Halves,
    Finals,
    AskWhy,
    PoolHeap,
};

// A module's report, over `frames` frames (diagnostics builds).
void module_report(ModuleReport which, [[maybe_unused]] double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    switch (which) {
        case ModuleReport::DrawWindow: vicious_gpu_draw_window_report(frames); break;
        case ModuleReport::Barriers: vicious_gpu_barriers_report(frames); break;
        case ModuleReport::Passes: vicious_gpu_passes_report(frames); break;
        case ModuleReport::RootSize: vicious_gpu_rootsize_report(frames); break;
        case ModuleReport::PipelineBlobs: vicious_gpu_pipeline_blobs_report(); break;
        case ModuleReport::PipelineLiveQuads: vicious_gpu_pipeline_live_quads_report(); break;
        case ModuleReport::DrawInput: vicious_gpu_draw_input_report(frames); break;
        case ModuleReport::PipelineLaneReads: vicious_gpu_pipeline_lane_reads_report(); break;
        case ModuleReport::PipelineLdsMeetings: vicious_gpu_pipeline_lds_meetings_report(); break;
        case ModuleReport::ShaderReplace: vicious_replace_report(); break;
        case ModuleReport::Query: vicious_gpu_query_report(frames); break;
        case ModuleReport::TexEvents: vicious_gpu_texevents_report(frames); break;
        case ModuleReport::FormatViews: vicious_gpu_formatviews_report(frames); break;
        case ModuleReport::Halves: vicious_gpu_halves_report(frames); break;
        case ModuleReport::Finals: vicious_gpu_finals_report(frames); break;
        case ModuleReport::PoolHeap: vicious_gpu_poolheap_report(); break;
        default: break;
    }
#else
    (void)which;
#endif
}

// What the memory line takes from the other modules: the host textures and
// copies made (resource.cpp's counters 3 and 4), the host's objects and
// lists, the card's memory, the pipelines and views kept, the heap views
// bound elsewhere, the placed textures and their fillers. Zeros in a build
// without diagnostics.
vicious_gpu_memory_figures memory_figures() {
    vicious_gpu_memory_figures f{};
#ifdef VICIOUS_DIAGNOSTICS
    for (uint32_t i = 0; i < 2; i++) f.host_textures[i] = vicious_gpu_resource_counter(3, i, 0, 0);
    vicious_gpu_hostdev_counts(f.made, f.alive, f.lists);
    f.copies_made = vicious_gpu_resource_counter(4, 0, 0, 0);
    if (!vicious_gpu_hostdev_get() || vicious_gpu_video_memory(f.card) == 0)
        std::fill(std::begin(f.card), std::end(f.card), uint64_t(0));
    vicious_gpu_pipeline_kept(f.kept);
    vicious_gpu_descriptor_views_kept(f.views);
    f.heap_views_elsewhere = vicious_gpu_draw_heap_views_elsewhere.load(std::memory_order_relaxed);
    f.placed_textures = vicious_gpu_resource_placed_textures();
    f.placed_filler_twins = vicious_gpu_resource_placed_filler_twins();
#endif
    return f;
}

// The kinds and sizes the census counts by (resource's KINDS and SIZES).
constexpr std::array<const char*, 4> TEXTURE_KINDS = {"depth", "render target", "unordered access only",
                                                      "none of these"};
constexpr std::array<const char*, 5> TEXTURE_SIZES = {"under 1 MiB", "1 to 4 MiB", "4 to 16 MiB", "16 to 64 MiB",
                                                      "64 MiB and over"};

// The title textures' host copies (the census) as the bridge gives them.
struct Census {
    vicious_gpu_census figures{};
    std::vector<std::pair<uint64_t, std::string>> largest;
    std::vector<PoolTexture> in_pool;
    std::vector<PoolResource> pool_all;
};

Census census() {
    Census c;
    vicious_gpu_resource_census(
        &c.figures,
        [](void* ctx, uint64_t bytes, const uint8_t* what, size_t len) {
            static_cast<Census*>(ctx)->largest.emplace_back(bytes,
                                                            std::string(reinterpret_cast<const char*>(what), len));
        },
        [](void* ctx, size_t start, size_t end, uint64_t host, uint32_t kind) {
            Census* c = static_cast<Census*>(ctx);
            if (kind == UINT32_MAX) c->in_pool.push_back(PoolTexture{start, end, host});
            else c->pool_all.push_back(PoolResource{kind, start, end, host});
        },
        &c);
    return c;
}

// Logs what the title textures' host copies are (the census): by where the
// title's object lies, its kind and the host copy's size; the largest; and
// the depth textures' twins, made with their texture, set against those ever
// asked for.
void log_texture_kinds(const Census& census) {
    const vicious_gpu_census& c = census.figures;
    auto place = [&](const uint64_t (&by)[4][5][2]) {
        uint64_t all[2] = {};
        std::string kinds;
        for (size_t k = 0; k < TEXTURE_KINDS.size(); k++) {
            uint64_t n = 0, bytes = 0;
            std::string sizes;
            for (size_t s = 0; s < TEXTURE_SIZES.size(); s++) {
                n += by[k][s][0];
                bytes += by[k][s][1];
                if (by[k][s][0] == 0) continue;
                if (!sizes.empty()) sizes += ", ";
                sizes += std::format("{} {} {:.1f} MiB", TEXTURE_SIZES[s], by[k][s][0], mib(by[k][s][1]));
            }
            all[0] += n;
            all[1] += bytes;
            if (n == 0) continue;
            if (!kinds.empty()) kinds += ", ";
            kinds += std::format("{} {} {:.1f} MiB ({})", TEXTURE_KINDS[k], n, mib(bytes), sizes);
        }
        return std::format("{} {:.1f} MiB: {}", all[0], mib(all[1]), kinds.empty() ? "none" : kinds);
    };
    logf(Level::Debug, TARGET,
         "memory of textures, host copies by place, kind and size: in the alias pool {}; outside the alias pool {}; "
         "no host copy yet: in the alias pool {} ({:.1f} MiB of title memory), outside it {} ({:.1f} MiB)",
         place(c.by[0]), place(c.by[1]), c.unmade[0][0], mib(c.unmade[0][1]), c.unmade[1][0], mib(c.unmade[1][1]));
    std::string largest;
    for (const auto& [bytes, what] : census.largest) {
        if (!largest.empty()) largest += "; ";
        largest += what;
    }
    logf(Level::Debug, TARGET, "memory of textures, the {} largest host copies: {}", census.largest.size(), largest);
    const uint64_t* t = c.twins;
    logf(Level::Debug, TARGET,
         "memory of textures, depth twins: {} colour twins {:.1f} MiB, {} depth plane twins {:.1f} MiB, {} through "
         "buffers {:.1f} MiB; asked for an unordered access view or barrier since made: {} colour twins {:.1f} MiB, "
         "{} depth plane twins {:.1f} MiB; depth textures none of whose twins was ever asked for: {}, their twins and "
         "through buffers {:.1f} MiB",
         t[0], mib(t[1]), t[2], mib(t[3]), t[4], mib(t[5]), t[6], mib(t[7]), t[8], mib(t[9]), t[10], mib(t[11]));
}

// Logs where the memory is: the process and the PC, then what this layer holds
// by kind (alive now), then the host buffers made since the start.
void log_memory() {
    auto mb = [](uint64_t v) { return mib(v); };
    auto [working, priv] = process_memory();
    auto [free_bytes, left] = system_memory();
    std::array<uint64_t, 6> copies = shadow_memory();
    std::array<uint64_t, 3> windows = shadow_windows();
    Census textures_now = census();
    const uint64_t* counts = textures_now.figures.counts;
    const vicious_gpu_memory_figures f = memory_figures();
    // Everything the system says of the two memory groups, beside the budget
    // and use the lines below print.
    vicious_gpu_log_video_memory();
    // What else holds memory: the map, on a thread of its own, with every sixth
    // line; and what the shader table keeps.
    static std::atomic<uint64_t> lines{0};
    static std::atomic<bool> walking{false};
    if (lines.fetch_add(1, RELAXED) % 6 == 5 && !walking.exchange(true, RELAXED)) {
        try {
            std::thread([] {
                SetThreadDescription(GetCurrentThread(), L"vicious-memory-map");
                log_memory_map();
                walking.store(false, RELAXED);
            }).detach();
        } catch (...) {
            walking.store(false, RELAXED);
        }
    }
    logf(Level::Debug, TARGET,
         "memory kept beside the lines below: {} shader containers {:.0f} MB, {} translations {:.0f} MB", f.kept[0],
         mb(f.kept[1]), f.kept[2], mb(f.kept[3]));
    logf(Level::Debug, TARGET,
         "memory of textures: {} title textures have no host copy yet ({:.0f} MB of title memory); host copies the "
         "host renders to or writes: {} alive {:.0f} MB; host copies the title fills: {} alive {:.0f} MB ({} of them "
         "placed); {} host copies made in all; the card: {:.0f} MB in use of a budget of {:.0f} MB, {:.0f} MB of the "
         "PC's memory shared with it in use",
         counts[2], mb(counts[3]), counts[0], mb(counts[1]), counts[4], mb(counts[5]), counts[6], f.copies_made,
         mb(f.card[1]), mb(f.card[0]), mb(f.card[3]));
    log_texture_kinds(textures_now);
    regions_log_pool(textures_now.in_pool, textures_now.pool_all);
    module_report(ModuleReport::PoolHeap, 0.0);
    logf(Level::Debug, TARGET,
         "memory let go since the start: {} windows outside buffers {:.0f} MB; of the windows alive, {:.0f} MB lie "
         "between the lowest and highest address asked for in each",
         windows[0], mb(windows[1]), mb(windows[2]));
    logf(Level::Debug, TARGET,
         "memory: {:.0f} MB private ({:.0f} MB of it in memory; the PC has {:.0f} MB free and {:.0f} MB left to "
         "commit); host copies of title memory: {} alive {:.0f} MB, of them {} windows outside buffers {:.0f} MB; "
         "snapshot buffers kept: {} reserving {:.0f} MB; host textures: {} alive {:.0f} MB, {} placed in title "
         "memory; made so far: {} upload buffers {:.0f} MB, {} shared buffers {:.0f} MB, {} card buffers {:.0f} MB",
         mb(priv), mb(working), mb(free_bytes), mb(left), copies[0], mb(copies[1]), copies[2], mb(copies[3]),
         copies[4], mb(copies[5]), f.host_textures[0], mb(f.host_textures[1]), f.placed_textures, f.made[0],
         mb(f.made[1]), f.made[2], mb(f.made[3]), f.made[4], mb(f.made[5]));
    logf(Level::Debug, TARGET,
         "memory, placed textures: {} of them were asked for again with other filler words in their description (one "
         "resource and host copy each since the filler left the key)",
         f.placed_filler_twins);
    // What the line above leaves open: what is alive of the buffers "made so
    // far", what the windows hold and what holds them, and what our own code
    // has allocated.
    std::array<uint64_t, 7> window = shadow_window_use();
    std::array<uint64_t, 8> own_now{};
    for (size_t i = 0; i < 8; i++) own_now[i] = own_[i].load(RELAXED);
    const uint64_t* alive = f.alive;
    const uint64_t* views = f.views;
    logf(Level::Debug, TARGET,
         "memory, what holds it: {} host lists alive; their scratch memory: {} chunks {:.0f} MB, of them {} chunks "
         "{:.0f} MB spare ({} taken from the spare ones so far); their other upload buffers: {} alive {:.0f} MB; "
         "windows outside buffers: {:.0f} MB of their pages ever copied, {} shown by descriptor slots {:.0f} MB, {} "
         "held by lists or the pass over the heap {:.0f} MB, {} asked for without a length {:.0f} MB; buffer views of "
         "the heap whose slot showed another copy than the one brought up to date: {}; distinct views kept: {} ({} "
         "free) {:.0f} MB; our own allocations: {:.0f} MB in {} blocks (under 4 KiB {:.0f} MB in {}, to 64 KiB {:.0f} "
         "MB in {}, to 1 MiB {:.0f} MB in {}, larger {:.0f} MB in {})",
         alive[0], alive[1], mb(alive[2]), alive[3], mb(alive[4]), alive[5], alive[6], mb(alive[7]), mb(window[0]),
         window[1], mb(window[2]), window[3], mb(window[4]), window[5], mb(window[6]), f.heap_views_elsewhere,
         views[0], views[1], mb(views[2]), mb(own_now[0] + own_now[1] + own_now[2] + own_now[3]),
         own_now[4] + own_now[5] + own_now[6] + own_now[7], mb(own_now[0]), own_now[4], mb(own_now[1]), own_now[5],
         mb(own_now[2]), own_now[6], mb(own_now[3]), own_now[7]);
    // Round 2: what the view table still holds and what goes around it, what
    // host lists cost, the card's share that is the layer's own or the title's
    // no more, and which big blocks are ours.
    const uint64_t* lists = f.lists;
    logf(Level::Debug, TARGET,
         "memory, more: views named whole in their records since the start: {} constant buffer views, {} views of "
         "placed memory; of the view table's entries {} are constant buffer views and {} views of placed memory; "
         "shapes of placed views kept: {}; host lists: {} made by the host, {} preludes made for them, private bytes "
         "grew {:.0f} MB while lists were made; twins of depth textures: {:.0f} MB; host copies of placed textures "
         "whose title memory is not mapped any more (estimate): {:.0f} MB, of them still shown by a descriptor slot "
         "{:.0f} MB; our own blocks of 32 MB and more, in MB: {}",
         views[6], views[7], views[3], views[4], views[5], lists[0], lists[1], double(int64_t(lists[2])) / double(1 << 20),
         mb(counts[7]), mb(counts[8]), mb(counts[9]), big_blocks());
    // Round 3: whether windows hold the same memory more than once (they can,
    // once they are cut finer than 4 MiB), and how many host lists the title
    // made and never used.
    logf(Level::Debug, TARGET,
         "memory, windows: the {:.0f} MB of windows lie over {:.0f} MB of title memory (the rest is memory that is in "
         "more than one window, and is copied once for each); host lists never reset since they were made: {}",
         mb(copies[3]), mb(shadow_window_cover()), lists[3]);
}

// Microseconds since the first call.
uint64_t now_us() {
    static const auto epoch = std::chrono::steady_clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - epoch)
                        .count());
}

// When the last frame was presented and when the last submission returned
// (now_us), and whether a list call and a submission followed that present
// yet.
std::atomic<uint64_t> presented_at_{0};
std::atomic<uint64_t> submitted_at_{0};
std::atomic<bool> recorded_since_{true};
std::atomic<bool> submitted_since_{true};

// What a thread that submits did between its submissions and in them
// (microseconds; list calls in nanoseconds).
struct Submitter {
    uint64_t submissions = 0;
    // From a submission's return to the next one's call: wall time, of it the
    // thread running (user, kernel), and inside our list calls.
    uint64_t between = 0, between_user = 0, between_kernel = 0, between_ours = 0;
    // Waiting for the submission lock itself; from holding it to the preparing
    // (settles for flights in the air, the sweep: these two were once one
    // figure, "waiting for the submission lock"); running inside submissions;
    // their wall time in all.
    uint64_t lock = 0, before = 0, inside_user = 0, inside_kernel = 0, inside_wall = 0;
};

// By thread: the submitting threads, and list-call time (nanoseconds, calls)
// of every recording thread.
std::mutex submitters_lock_;
std::vector<std::pair<uint32_t, Submitter>> submitters_;
std::mutex recorders_lock_;
std::vector<std::tuple<uint32_t, uint64_t, uint64_t>> recorders_;

// This thread's last submission: when it returned (now_us) and the thread's
// processor time then (user, kernel).
thread_local std::optional<std::array<uint64_t, 3>> left_;
// The thread's processor time when its running submission was called, and
// the time then (now_us).
thread_local std::array<uint64_t, 3> entered_{};
// List-call nanoseconds of this thread since its last submission.
thread_local uint64_t ours_ = 0;
// List-call time not yet added to recorders_ (nanoseconds, calls).
thread_local std::pair<uint64_t, uint64_t> unsent_{0, 0};

uint32_t thread_id() { return GetCurrentThreadId(); }

uint64_t micros(FILETIME t) { return ((uint64_t(t.dwHighDateTime) << 32) | uint64_t(t.dwLowDateTime)) / 10; }

// This thread's processor time so far (user, kernel), in microseconds.
std::pair<uint64_t, uint64_t> thread_times() {
    FILETIME created{}, exited{}, kernel{}, user{};
    GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user);
    return {micros(user), micros(kernel)};
}

// The process's processor time so far (user, kernel), in microseconds.
std::pair<uint64_t, uint64_t> process_times() {
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    return {micros(user), micros(kernel)};
}

Submitter& submitter(std::vector<std::pair<uint32_t, Submitter>>& all, uint32_t id) {
    for (auto& s : all)
        if (s.first == id) return s.second;
    all.emplace_back(id, Submitter{});
    return all.back().second;
}

uint64_t sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

uint64_t page_faults() { return uint64_t(process_counters().PageFaultCount); }

// What a command's note is summed under: its pipeline ("[compute ...]",
// "[mesh ..., pixel ...]") with the command's first word, or without a
// pipeline its first two words.
std::string command_key(std::string_view op) {
    std::string_view head = op.substr(0, std::min(op.size(), op.find(" | ")));
    std::string_view word = head.substr(0, std::min(head.size(), head.find(' ')));
    size_t a = head.find('['), b = head.find(']');
    if (a != std::string_view::npos && b != std::string_view::npos && a < b)
        return std::format("{} {}", word, head.substr(a, b - a + 1));
    // The first two pieces split at single spaces, joined by one.
    size_t first = head.find(' ');
    if (first == std::string_view::npos) return std::string(head);
    size_t second = head.find(' ', first + 1);
    return std::string(head.substr(0, second == std::string_view::npos ? head.size() : second));
}

// At most n characters of text (UTF-8).
std::string_view chars(std::string_view text, size_t n) {
    size_t at = 0, seen = 0;
    while (at < text.size()) {
        if ((uint8_t(text[at]) & 0xC0) != 0x80) {
            if (seen == n) break;
            seen++;
        }
        at++;
    }
    return text.substr(0, at);
}

// The calling thread is one of ours (the relay).
thread_local bool own_thread_ = false;

// The title's fence events: who asked for each that was not set at once, and
// when (now_us).
std::mutex fence_asks_lock_;
std::vector<std::tuple<size_t, uint64_t, uint32_t>> fence_asks_;
// Since the last report: events set that had waited, their microseconds, the
// longest, those set by a thread of ours (behind flights); frames in which an
// event was set between the present and the first list call, the
// microseconds from that event to the call, those where the call was on the
// thread that had asked for the event.
std::atomic<uint64_t> fence_stats_[7];
// By the thread that asked: events, microseconds until they were set.
std::mutex fence_askers_lock_;
std::vector<std::tuple<uint32_t, uint64_t, uint64_t>> fence_askers_;
// The last event set that had waited: when, and the thread that asked.
std::mutex fence_last_lock_;
std::pair<uint64_t, uint32_t> fence_last_set_{0, 0};

// The first list call after a present began at began (now_us).
void first_call_after_present(uint64_t began) {
    std::pair<uint64_t, uint32_t> last;
    {
        std::lock_guard g(fence_last_lock_);
        last = fence_last_set_;
    }
    auto [set, asker] = last;
    if (set > presented_at_.load(RELAXED) && set <= began) {
        fence_stats_[4].fetch_add(1, RELAXED);
        fence_stats_[5].fetch_add(began - set, RELAXED);
        fence_stats_[6].fetch_add(asker == thread_id() ? 1 : 0, RELAXED);
    }
}

// The title's fence events, and by the thread that asked for them.
void log_threads(double frames) {
    auto per = [&](uint64_t us) { return double(us) / 1e3 / frames; };
    std::array<uint64_t, 7> fence{};
    for (size_t i = 0; i < 7; i++) fence[i] = fence_stats_[i].exchange(0, RELAXED);
    std::vector<std::tuple<uint32_t, uint64_t, uint64_t>> askers;
    {
        std::lock_guard g(fence_askers_lock_);
        askers.swap(fence_askers_);
    }
    std::stable_sort(askers.begin(), askers.end(),
                     [](const auto& a, const auto& b) { return std::get<2>(a) > std::get<2>(b); });
    std::string asked;
    for (size_t i = 0; i < std::min<size_t>(askers.size(), 6); i++) {
        auto [id, n, us] = askers[i];
        if (!asked.empty()) asked += ", ";
        asked += std::format("thread {} {:.1f} events {:.1f} ms", id, double(n) / frames, per(us));
    }
    double waited = double(std::max<uint64_t>(fence[0], 1)), followed = double(std::max<uint64_t>(fence[4], 1));
    logf(Level::Debug, TARGET,
         "  the title's fence events per frame: {:.1f} asked for a value not reached yet, set {:.1f} ms after the "
         "asking on average ({:.1f} ms in all, the longest since the last line {:.1f} ms), {:.1f} of them by a thread "
         "of ours landing flights (fence signals sent ahead wait for the flights before them); by the thread that "
         "asked: {}; an event was set between a present and the first list call after it in {:.0f}% of frames, the "
         "call {:.1f} ms after it on average, on the thread that had asked for it in {:.0f}% of those",
         double(fence[0]) / frames, double(fence[1]) / 1e3 / waited, per(fence[1]), double(fence[2]) / 1e3,
         double(fence[3]) / frames, asked.empty() ? "none" : asked, 100.0 * double(fence[4]) / frames,
         double(fence[5]) / 1e3 / followed, 100.0 * double(fence[6]) / followed);
}

}  // namespace

// ---- the counters and what the copies' callers note

void copystat_add(CopyStat c, uint64_t n) { count_[at(c)].fetch_add(n, RELAXED); }

// Counter c since the last copystat_log took it (for the profiler's plots).
uint64_t copystat_count(CopyStat c) { return count_[at(c)].load(RELAXED); }

// len bytes at src, memory that is not watched, were copied whole in us.
void copystat_whole(size_t src, size_t len, uint64_t us) {
    copystat_add(CopyStat::WholeUs, us);
    std::lock_guard g(whole_lock_);
    auto& e = whole_[{src, len}];
    e.first++;
    e.second += us;
}

// len bytes at src were compared after a submission and written of them put
// back into title memory.
void copystat_compared(size_t src, size_t len, size_t written) {
    regions_compared(src, len, written);
    std::lock_guard g(compared_lock_);
    auto& e = compared_[{src, len}];
    e.first++;
    e.second += written;
}

// A copy of len bytes from src (memory type kind) took us.
void copystat_range(size_t src, size_t len, uint64_t us, uint32_t kind) {
    regions_refreshed(src, len, us);
    std::lock_guard g(ranges_lock_);
    auto [it, made] = ranges_.try_emplace({src, len});
    if (made) it->second.kind = kind;
    it->second.n++;
    it->second.bytes += len;
    it->second.us += us;
}

// Whether the command whose note is op is one of the slowest programs of the
// last report: then its key, and the caller says what it binds
// (copystat_where_note).
std::optional<std::string> copystat_where_wanted(std::string_view op) {
    std::lock_guard g(where_wanted_lock_);
    if (where_wanted_.empty()) return std::nullopt;
    std::string key = command_key(op);
    if (std::find(where_wanted_.begin(), where_wanted_.end(), key) == where_wanted_.end()) return std::nullopt;
    return key;
}

// What a command of a slowest program binds (copystat_where_wanted).
void copystat_where_note(std::string key, std::string text) {
    std::lock_guard g(where_seen_lock_);
    auto& e = where_seen_[std::move(key)];
    e.first = std::move(text);
    e.second++;
}

// A command took ms on the card (timing run). op is its note: the kind and
// size first, then the pipeline in brackets, then what it binds.
void copystat_command_took(std::string_view op, double ms) {
    uint64_t us = uint64_t(ms * 1e3);
    // By where what it reads lives (the draw state's placements, the note's
    // "{mem ...}").
    if (size_t found = op.rfind("{mem "); found != std::string_view::npos) {
        std::string_view rest = op.substr(found + 5);
        std::string_view list = rest.substr(0, std::min(rest.size(), rest.find('}')));
        auto has = [&](std::string_view w) {
            size_t from = 0;
            for (;;) {
                size_t comma = list.find(',', from);
                std::string_view part = list.substr(from, comma == std::string_view::npos ? list.size() - from : comma - from);
                if (part == w) return true;
                if (comma == std::string_view::npos) return false;
                from = comma + 1;
            }
        };
        bool pc = has("pcw") || has("pcb");
        bool any_pc = std::any_of(PC_WORDS.begin(), PC_WORDS.end(), has);
        std::lock_guard g(mem_timed_lock_);
        auto add = [&](size_t i) {
            mem_timed_[i].first++;
            mem_timed_[i].second += us;
        };
        add(pc ? 0 : 1);
        add(any_pc ? 2 : 3);
        for (size_t i = 0; i < MEM_WORDS.size(); i++)
            if (has(MEM_WORDS[i])) add(4 + i);
    }
    std::lock_guard g(commands_lock_);
    CommandTime& e = commands_by_work_[command_key(op)];
    e.n++;
    e.us += us;
    e.longest = std::max(e.longest, us);
}

// The card was waited for us for a submission; what names it.
void copystat_card_waited(uint64_t us, std::string what) {
    CopyStat n, t;
    if (us < 2'000) {
        n = CopyStat::CardUnder2;
        t = CopyStat::CardUnder2Us;
    } else if (us < 8'000) {
        n = CopyStat::Card2To8;
        t = CopyStat::Card2To8Us;
    } else if (us < 32'000) {
        n = CopyStat::Card8To32;
        t = CopyStat::Card8To32Us;
    } else {
        n = CopyStat::CardOver32;
        t = CopyStat::CardOver32Us;
    }
    copystat_add(n, 1);
    copystat_add(t, us);
    // Every submission is named (some forty a frame): the same lists run every
    // frame, and the eight longest waits of a line were one list eight times.
    {
        std::lock_guard g(waits_lock_);
        auto& e = waits_by_work_[what];
        e.first++;
        e.second += us;
    }
    std::lock_guard g(longest_lock_);
    if (us > longest_.first) longest_ = {us, std::move(what)};
}

// A list call on this thread that took ns has returned.
void copystat_recorded(uint64_t ns) {
    copystat_add(CopyStat::RecordCalls, 1);
    copystat_add(CopyStat::RecordNs, ns);
    if (!recorded_since_.load(RELAXED) && !recorded_since_.exchange(true, RELAXED)) {
        uint64_t began = sub(now_us(), ns / 1000);
        copystat_add(CopyStat::UntilRecordUs, sub(began, presented_at_.load(RELAXED)));
        first_call_after_present(began);
    }
    ours_ += ns;
    uint64_t unsent = unsent_.first + ns, calls = unsent_.second + 1;
    // By thread, a couple of milliseconds at a time.
    if (unsent < 2'000'000) {
        unsent_ = {unsent, calls};
        return;
    }
    unsent_ = {0, 0};
    uint32_t id = thread_id();
    std::lock_guard g(recorders_lock_);
    for (auto& r : recorders_) {
        if (std::get<0>(r) == id) {
            std::get<1>(r) += unsent;
            std::get<2>(r) += calls;
            return;
        }
    }
    recorders_.emplace_back(id, unsent, calls);
}

// A submission is called on this thread (before it waits for the submission
// lock).
void copystat_submission_begins() {
    uint64_t now = now_us();
    if (!submitted_since_.load(RELAXED) && !submitted_since_.exchange(true, RELAXED))
        copystat_add(CopyStat::UntilSubmitUs, sub(now, presented_at_.load(RELAXED)));
    auto [user, kernel] = thread_times();
    entered_ = {user, kernel, now};
    uint64_t ours = std::exchange(ours_, 0);
    if (left_) {
        auto [left, u, k] = *left_;
        std::lock_guard g(submitters_lock_);
        Submitter& s = submitter(submitters_, thread_id());
        s.between += sub(now, left);
        s.between_user += sub(user, u);
        s.between_kernel += sub(kernel, k);
        s.between_ours += ours;
    }
}

// The submission returns; it waited lock microseconds for the submission lock,
// and before from then until its preparing began.
void copystat_submission_ends(uint64_t lock, uint64_t before) {
    uint64_t now = now_us();
    submitted_at_.store(now, RELAXED);
    auto [user, kernel] = thread_times();
    auto [u, k, called] = entered_;
    left_ = std::array<uint64_t, 3>{now, user, kernel};
    ours_ = 0;
    std::lock_guard g(submitters_lock_);
    Submitter& s = submitter(submitters_, thread_id());
    s.submissions++;
    s.lock += lock;
    s.before += before;
    s.inside_user += sub(user, u);
    s.inside_kernel += sub(kernel, k);
    s.inside_wall += sub(now, called);
}

// The title calls its present (before our own copy to the window runs).
void copystat_present_begins() { copystat_add(CopyStat::TailUs, sub(now_us(), submitted_at_.load(RELAXED))); }

// A frame was presented.
void copystat_presented() {
    copystat_add(CopyStat::Frames, 1);
    presented_at_.store(now_us(), RELAXED);
    recorded_since_.store(false, RELAXED);
    submitted_since_.store(false, RELAXED);
}

// The calling thread is one of ours (the relay): fence events it sets are
// counted as set by us, behind flights.
void copystat_own_thread() { own_thread_ = true; }

// The title asked for event at a fence value not reached yet.
void copystat_fence_asked(size_t event) {
    std::lock_guard g(fence_asks_lock_);
    std::erase_if(fence_asks_, [&](const auto& a) { return std::get<0>(a) == event; });
    fence_asks_.emplace_back(event, now_us(), thread_id());
}

// The fence reached the value event waited for: it is set now.
void copystat_fence_set(size_t event) {
    uint64_t now = now_us();
    std::optional<std::tuple<size_t, uint64_t, uint32_t>> ask;
    {
        std::lock_guard g(fence_asks_lock_);
        auto it = std::find_if(fence_asks_.begin(), fence_asks_.end(),
                               [&](const auto& a) { return std::get<0>(a) == event; });
        if (it != fence_asks_.end()) {
            ask = *it;
            // (swap_remove)
            *it = fence_asks_.back();
            fence_asks_.pop_back();
        }
    }
    if (!ask) return;
    auto [unused, asked, asker] = *ask;
    uint64_t waited = sub(now, asked);
    fence_stats_[0].fetch_add(1, RELAXED);
    fence_stats_[1].fetch_add(waited, RELAXED);
    uint64_t was = fence_stats_[2].load(RELAXED);
    while (waited > was && !fence_stats_[2].compare_exchange_weak(was, waited, RELAXED)) {
    }
    if (own_thread_) fence_stats_[3].fetch_add(1, RELAXED);
    {
        std::lock_guard g(fence_askers_lock_);
        auto it = std::find_if(fence_askers_.begin(), fence_askers_.end(),
                               [&](const auto& a) { return std::get<0>(a) == asker; });
        if (it != fence_askers_.end()) {
            std::get<1>(*it) += 1;
            std::get<2>(*it) += waited;
        } else {
            fence_askers_.emplace_back(asker, 1, waited);
        }
    }
    std::lock_guard g(fence_last_lock_);
    fence_last_set_ = {now, asker};
}

// Logs the counters per frame, and the ranges that took most bytes. The
// counters run from line to line, so they are divided by the frames presented
// since the last line, not by frames (the frames of the last second or more:
// a 4 s frame after an unlogged 4 s frame showed two frames' counts as one's).
void copystat_log(double frames_given) {
    uint64_t counted = count_[at(CopyStat::Frames)].exchange(0, RELAXED);
    double frames = counted > 0 ? double(counted) : frames_given;
    static std::atomic<uint64_t> faults_seen{0};
    uint64_t faults_now = page_faults();
    uint64_t faults = faults_now - std::min(faults_seen.exchange(faults_now, RELAXED), faults_now);
    std::array<double, COUNTERS> c{};
    for (size_t i = 0; i < COUNTERS; i++) c[i] = double(count_[i].exchange(0, RELAXED)) / frames;
    auto C = [&](CopyStat s) { return c[at(s)]; };
    auto mb = [](double v) { return v / 1e6; };
    auto ms = [](double v) { return v / 1e3; };
    using S = CopyStat;
    logf(Level::Debug, TARGET,
         "copies per frame: {:.1f} submissions; {:.0f} title copies {:.1f} MB; {:.0f} refreshes {:.1f} MB, {:.0f} "
         "skipped {:.1f} MB; {:.0f} runs {:.1f} ms; {:.0f} queries {:.2f} ms, moves {:.2f} ms, {:.2f} MB unmapped; "
         "{:.0f} page faults; {:.0f} watches {:.2f} ms, {:.1f} MB checked, {:.1f} MB unchanged; {:.1f} fallbacks; "
         "{:.0f} guard faults",
         C(S::Submissions), C(S::Copies), mb(C(S::CopyBytes)), C(S::Refreshes), mb(C(S::RefreshBytes)), C(S::Skipped),
         mb(C(S::SkippedBytes)), C(S::Runs), ms(C(S::RunUs)), C(S::Queries), ms(C(S::QueryUs)), ms(C(S::MoveUs)),
         mb(C(S::Unmapped)), double(faults) / frames, C(S::Watches), ms(C(S::WatchUs)), mb(C(S::Checked)),
         mb(C(S::Unchanged)), C(S::Fallbacks), C(S::GuardFaults));
    logf(Level::Debug, TARGET,
         "recording per frame ({:.0f} frames): {:.0f} list calls {:.1f} ms (all recording threads); {:.1f} ms waiting "
         "for pipelines; dynamic slots: {:.0f} runs asked, {:.0f} refused, {:.1f} ms searching; notes {:.1f} ms; "
         "shader-written ranges: {:.0f} steps in {:.1f} submissions, snapshots {:.1f} ms, {:.1f} MB compared back; "
         "sparse reads {:.1f} ms; guards {:.1f} ms; {:.1f} MB copied whole (memory not watched); {:.1f} frame waits "
         "sleeping {:.1f} ms (all threads); ranges of shaders that cannot store to buffers: {:.0f} steps {:.1f} MB "
         "left out",
         frames, C(S::RecordCalls), C(S::RecordNs) / 1e6, ms(C(S::PipelineWaitUs)), C(S::DynamicAsked),
         C(S::DynamicRefused), C(S::DynamicNs) / 1e6, C(S::NoteNs) / 1e6, C(S::GpuWrites), C(S::BackSubmissions),
         ms(C(S::SnapshotUs)), mb(C(S::BackCompared)), ms(C(S::SparseUs)), ms(C(S::GuardUs)), mb(C(S::WholeBytes)),
         C(S::PaceWaits), ms(C(S::PaceUs)), C(S::GpuWritesLeftOut), mb(C(S::GpuWritesLeftOutBytes)));
    std::array<uint64_t, 3> aliases = watch_aliases();
    logf(Level::Debug, TARGET,
         "other views of guarded blocks, since the start: {} blocks guarded with other views of their bytes, {} noted "
         "written because a view of their bytes was mapped, {} pages of more than {} views guarded at one address",
         aliases[0], aliases[1], aliases[2], WATCH_MANY_VIEWS);
    // Where the wall clock of a frame goes: the phases of a frame, the
    // processor time of the whole process, and what each submitting and
    // recording thread did.
    static std::mutex cpu_lock;
    static std::pair<uint64_t, uint64_t> cpu_last{0, 0};
    double user = 0, kernel = 0;
    {
        auto [u, k] = process_times();
        std::lock_guard g(cpu_lock);
        user = double(sub(u, cpu_last.first)) / 1e3 / frames;
        kernel = double(sub(k, cpu_last.second)) / 1e3 / frames;
        cpu_last = {u, k};
    }
    logf(Level::Debug, TARGET,
         "frame account per frame: after a present {:.1f} ms until the first list call and {:.1f} ms until the first "
         "submission; {:.1f} ms from the last submission to the present call; lists reset in {:.1f} ms; the process "
         "ran {:.0f} ms user + {:.0f} ms kernel on all threads; what shaders wrote: {:.1f} ms finding {:.0f} pieces "
         "that differ, {:.1f} ms putting them back; {:.1f} held submissions run at the present with their waits not "
         "met; waits for memory values: {:.0f} looks {:.1f} ms; {:.0f} host lists made {:.1f} ms, {:.0f} dropped at "
         "their landing as not run by their submission and {:.0f} as over the idle pool's bounds; {:.0f} parts of "
         "held submissions ran alone that the next part could have run with",
         ms(C(S::UntilRecordUs)), ms(C(S::UntilSubmitUs)), ms(C(S::TailUs)), C(S::ResetNs) / 1e6, user, kernel,
         ms(C(S::BackScanUs)), C(S::BackDiffer), ms(C(S::BackSyncUs)), C(S::Forced), C(S::WaitChecks),
         C(S::WaitCheckNs) / 1e6, C(S::HostLists), C(S::HostListNs) / 1e6, C(S::HostListsNotRun), C(S::HostListsOver),
         C(S::PartsTogether));
    // What is copied whole, largest first: memory nobody tells us about.
    std::vector<std::pair<std::pair<size_t, size_t>, std::pair<uint64_t, uint64_t>>> whole;
    {
        std::lock_guard g(whole_lock_);
        whole.assign(whole_.begin(), whole_.end());
        whole_.clear();
    }
    std::stable_sort(whole.begin(), whole.end(), [](const auto& a, const auto& b) {
        return uint64_t(a.first.second) * a.second.first > uint64_t(b.first.second) * b.second.first;
    });
    logf(Level::Debug, TARGET, "  copied whole (memory not watched): {:.1f} ms per frame in {} ranges; the largest follow",
         ms(C(S::WholeUs)), whole.size());
    for (size_t i = 0; i < std::min<size_t>(whole.size(), 6); i++) {
        auto [range, use] = whole[i];
        auto [src, len] = range;
        logf(Level::Debug, TARGET, "  copied whole from {:#x}+{:#x}: {:.1f}x/frame, {:.2f} MB/frame, {:.2f} ms/frame",
             src, len, double(use.first) / frames, double(uint64_t(len) * use.first) / 1e6 / frames,
             double(use.second) / 1e3 / frames);
    }
    // The waiting for the card: many short waits or a few long ones, how much
    // of it is for submissions the title gets nothing back from, and the
    // longest one.
    std::pair<uint64_t, std::string> longest;
    {
        std::lock_guard g(longest_lock_);
        longest = std::exchange(longest_, {0, {}});
    }
    logf(Level::Debug, TARGET,
         "  waiting for the card per frame: {:.1f} submissions under 2 ms ({:.1f} ms), {:.1f} of 2-8 ms ({:.1f} ms), "
         "{:.1f} of 8-32 ms ({:.1f} ms), {:.1f} longer ({:.1f} ms); {:.1f} submissions hand nothing back to the title "
         "({:.1f} ms of the waiting); the longest since the last line: {:.1f} ms, {}",
         C(S::CardUnder2), ms(C(S::CardUnder2Us)), C(S::Card2To8), ms(C(S::Card2To8Us)), C(S::Card8To32),
         ms(C(S::Card8To32Us)), C(S::CardOver32), ms(C(S::CardOver32Us)), C(S::NothingBack), ms(C(S::NothingBackUs)),
         double(longest.first) / 1e3, longest.second);
    {
        std::vector<std::pair<std::string, std::pair<uint64_t, uint64_t>>> by;
        {
            std::lock_guard g(waits_lock_);
            by.assign(waits_by_work_.begin(), waits_by_work_.end());
            waits_by_work_.clear();
        }
        std::stable_sort(by.begin(), by.end(),
                         [](const auto& a, const auto& b) { return a.second.second > b.second.second; });
        for (size_t i = 0; i < std::min<size_t>(by.size(), 12); i++)
            logf(Level::Debug, TARGET, "  the card's time by what ran: {:.1f} ms a frame in {:.1f} submissions a frame: {}",
                 double(by[i].second.second) / 1e3 / frames, double(by[i].second.first) / frames,
                 chars(by[i].first, 700));
    }
    std::vector<std::pair<std::string, CommandTime>> by;
    {
        std::lock_guard g(commands_lock_);
        by.assign(commands_by_work_.begin(), commands_by_work_.end());
        commands_by_work_.clear();
    }
    std::stable_sort(by.begin(), by.end(), [](const auto& a, const auto& b) { return a.second.us > b.second.us; });
    // All of them together, and by their first word: the forty lines below are
    // the heaviest only (100 of 226 ms waited in one run), and what the
    // commands do not account for is the layer's own lists (the card copies'
    // passes, preludes) and the waits themselves.
    if (!by.empty()) {
        std::vector<std::tuple<std::string, uint64_t, uint64_t>> kinds;
        for (const auto& [what, t] : by) {
            std::string word(std::string_view(what).substr(0, std::min(what.size(), what.find(' '))));
            auto it = std::find_if(kinds.begin(), kinds.end(), [&](const auto& k) { return std::get<0>(k) == word; });
            if (it != kinds.end()) {
                std::get<1>(*it) += t.n;
                std::get<2>(*it) += t.us;
            } else {
                kinds.emplace_back(std::move(word), t.n, t.us);
            }
        }
        std::stable_sort(kinds.begin(), kinds.end(),
                         [](const auto& a, const auto& b) { return std::get<2>(a) > std::get<2>(b); });
        uint64_t all = 0;
        std::string text;
        for (const auto& [word, n, us] : kinds) {
            all += us;
            if (!text.empty()) text += ", ";
            text += std::format("{} {:.1f} ms in {:.0f}", word, double(us) / 1e3 / frames, double(n) / frames);
        }
        logf(Level::Debug, TARGET,
             "  the card's time by command (timing run), all {} kinds together: {:.1f} ms a frame; by first word: {}",
             by.size(), double(all) / 1e3 / frames, text);
    }
    if (!by.empty()) {
        std::vector<vicious_gpu_command_time> times;
        times.reserve(by.size());
        for (const auto& [what, t] : by)
            times.push_back({reinterpret_cast<const uint8_t*>(what.data()), what.size(), t.n, t.us, t.longest});
        vicious_gpu_bvh_timing_line(times.data(), times.size(), frames);
        std::array<std::pair<uint64_t, uint64_t>, 4 + MEM_WORDS.size()> mem{};
        {
            std::lock_guard g(mem_timed_lock_);
            mem = std::exchange(mem_timed_, {});
        }
        auto part = [&](std::pair<uint64_t, uint64_t> v) {
            return std::format("{:.1f} ms in {:.0f}", double(v.second) / 1e3 / frames, double(v.first) / frames);
        };
        std::string words;
        for (size_t i = 0; i < MEM_WORDS.size(); i++) {
            if (!words.empty()) words += ", ";
            words += std::format("{} {}", MEM_WORDS[i], part(mem[4 + i]));
        }
        logf(Level::Debug, TARGET,
             "  the card's time by where commands' buffers live (timing run): reading host copies in the PC's memory "
             "{}, the rest {}; binding anything in the PC's memory that they read on every access (a copy, our "
             "directory of title memory by address or our stride table there) {}, binding none {}; by what they read "
             "(a command counts under each): {} (pcw: windows in the PC's memory, pcb: title buffers' copies there, "
             "mapped: windows mapped in the card's memory, card: copies in the card's memory, up: constant buffers "
             "filled in scratch memory, dir-pc/dir-card: our directory of title memory by address, read before every "
             "access by address, faults-pc: our fault notes, written only where an access finds no copy, strides-pc: "
             "our element strides by heap slot, read before every access through a view picked from the heap; views "
             "picked from the heap by index are not looked at)",
             part(mem[0]), part(mem[1]), part(mem[2]), part(mem[3]), words);
    }
    // The slowest programs' bindings, noted by their commands since the last
    // report; and those whose commands note them until the next.
    std::vector<std::string> wanted;
    for (size_t i = 0; i < std::min(by.size(), WHERE_COUNT); i++) wanted.push_back(by[i].first);
    std::unordered_map<std::string, std::pair<std::string, uint64_t>> seen;
    {
        std::lock_guard g(where_seen_lock_);
        seen.swap(where_seen_);
    }
    for (size_t rank = 0; rank < std::min(by.size(), WHERE_COUNT); rank++) {
        const auto& [what, t] = by[rank];
        auto it = seen.find(what);
        if (it == seen.end()) continue;
        logf(Level::Debug, TARGET,
             "  where the slowest programs' memory is (timing run) #{}: {}: {:.2f} ms a frame in {:.1f} commands a "
             "frame ({} noted since the last report; the last one): {}",
             rank + 1, what, double(t.us) / 1e3 / frames, double(t.n) / frames, it->second.second, it->second.first);
    }
    {
        std::lock_guard g(where_wanted_lock_);
        where_wanted_ = std::move(wanted);
    }
    for (size_t i = 0; i < std::min<size_t>(by.size(), 40); i++)
        logf(Level::Debug, TARGET,
             "  the card's time by command (timing run): {:.2f} ms a frame in {:.1f} commands a frame, the longest "
             "{:.2f} ms: {}",
             double(by[i].second.us) / 1e3 / frames, double(by[i].second.n) / frames,
             double(by[i].second.longest) / 1e3, by[i].first);
    logf(Level::Debug, TARGET,
         "  waits for every earlier shader write, per frame: {:.0f} for the title's barrier groups, {:.0f} for its "
         "barriers on buffers; {:.0f} indirect commands bounded (a dispatch of ours between two such waits each)",
         C(S::WaitsForGroups), C(S::WaitsForBuffers), C(S::IndirectBounded));
    if (C(S::TimedGroups) > 0.0)
        logf(Level::Debug, TARGET,
             "  the timing run's waits past the timed commands, per frame: {:.1f} lists waited for on their own; "
             "{:.1f} ms in the first list of each submission (with the card copies' list sent ahead of it), {:.1f} ms "
             "in the others (submission and wake-up, each list's start); {:.0f} commands past a list's {} timestamps, "
             "not timed",
             C(S::TimedGroups), ms(C(S::TimedOutsideFirstUs)), ms(C(S::TimedOutsideUs)), C(S::UntimedCommands),
             vicious_gpu_host_stamps());
    for (ModuleReport r : {ModuleReport::DrawWindow, ModuleReport::Barriers, ModuleReport::Passes, ModuleReport::RootSize,
                         ModuleReport::PipelineBlobs, ModuleReport::PipelineLiveQuads, ModuleReport::DrawInput})
        module_report(r, frames);
    shadow_kept_report(frames);
    heapfeed_report(frames);
    for (ModuleReport r : {ModuleReport::PipelineLaneReads, ModuleReport::PipelineLdsMeetings, ModuleReport::ShaderReplace})
        module_report(r, frames);
    writers_report();
    vicious_gpu_vmcalls_report(frames);
    pieces_report(frames);
    vicious_gpu_bvh_report(frames);
    vicious_gpu_dlss_report(frames);
    vicious_gpu_sharpen_report(frames);
    vicious_gpu_dlssfg_report(frames);
    vicious_gpu_rt_report(frames);
    vicious_gpu_loopreport_report();
    for (ModuleReport r : {ModuleReport::Query, ModuleReport::TexEvents, ModuleReport::FormatViews, ModuleReport::Halves})
        module_report(r, frames);
    copyback_report(frames);
    // What is compared after submissions, largest first, and how much of it
    // shaders had written.
    std::vector<std::pair<std::pair<size_t, size_t>, std::pair<uint64_t, uint64_t>>> compared;
    {
        std::lock_guard g(compared_lock_);
        compared.assign(compared_.begin(), compared_.end());
        compared_.clear();
    }
    std::stable_sort(compared.begin(), compared.end(), [](const auto& a, const auto& b) {
        return uint64_t(a.first.second) * a.second.first > uint64_t(b.first.second) * b.second.first;
    });
    logf(Level::Debug, TARGET, "  compared after submissions: {} ranges; the largest follow", compared.size());
    for (size_t i = 0; i < std::min<size_t>(compared.size(), 8); i++) {
        auto [range, use] = compared[i];
        auto [src, len] = range;
        logf(Level::Debug, TARGET,
             "  compared {:#x}+{:#x}: {:.1f}x/frame, {:.2f} MB/frame, {:.3f} MB/frame of it written back", src, len,
             double(use.first) / frames, double(uint64_t(len) * use.first) / 1e6 / frames,
             double(use.second) / 1e6 / frames);
    }
    std::vector<std::pair<uint32_t, Submitter>> submitters;
    {
        std::lock_guard g(submitters_lock_);
        submitters.swap(submitters_);
    }
    std::stable_sort(submitters.begin(), submitters.end(),
                     [](const auto& a, const auto& b) { return a.second.submissions > b.second.submissions; });
    for (size_t i = 0; i < std::min<size_t>(submitters.size(), 4); i++) {
        auto [id, s] = submitters[i];
        auto per = [&](uint64_t v) { return double(v) / 1e3 / frames; };
        logf(Level::Debug, TARGET,
             "  thread {} submitted {:.1f}x/frame: between its submissions {:.1f} ms (running {:.1f} ms user + {:.1f} "
             "ms kernel; {:.1f} ms in list calls), in them {:.1f} ms (running {:.1f} ms user + {:.1f} ms kernel; "
             "{:.1f} ms waiting for the submission lock itself, {:.1f} ms from holding it to the preparing: settles "
             "for flights in the air and the sweep)",
             id, double(s.submissions) / frames, per(s.between), per(s.between_user), per(s.between_kernel),
             double(s.between_ours) / 1e6 / frames, per(s.inside_wall), per(s.inside_user), per(s.inside_kernel),
             per(s.lock), per(s.before));
    }
    std::vector<std::tuple<uint32_t, uint64_t, uint64_t>> recorders;
    {
        std::lock_guard g(recorders_lock_);
        recorders.swap(recorders_);
    }
    std::stable_sort(recorders.begin(), recorders.end(),
                     [](const auto& a, const auto& b) { return std::get<1>(a) > std::get<1>(b); });
    std::string busiest;
    for (size_t i = 0; i < std::min<size_t>(recorders.size(), 6); i++) {
        auto [id, ns, calls] = recorders[i];
        if (!busiest.empty()) busiest += ", ";
        busiest += std::format("thread {} {:.0f} ms in {:.0f} calls", id, double(ns) / 1e6 / frames, double(calls) / frames);
    }
    logf(Level::Debug, TARGET, "  list calls by thread: {} threads; {}", recorders.size(), busiest);
    log_threads(frames);
    log_memory();
    std::vector<std::pair<std::pair<size_t, size_t>, RangeUse>> ranges;
    {
        std::lock_guard g(ranges_lock_);
        ranges.assign(ranges_.begin(), ranges_.end());
        ranges_.clear();
    }
    // The same ranges by their time: what a refresh costs is mostly its askings
    // of the write watch and the guards, not its bytes.
    {
        uint64_t n = 0, us = 0;
        for (const auto& [range, use] : ranges) {
            n += use.n;
            us += use.us;
        }
        auto by_time = ranges;
        std::stable_sort(by_time.begin(), by_time.end(), [](const auto& a, const auto& b) { return a.second.us > b.second.us; });
        uint64_t top = 0;
        for (size_t i = 0; i < std::min<size_t>(by_time.size(), 10); i++) top += by_time[i].second.us;
        uint64_t quick_us = 0, quick_n = 0;
        for (const auto& [range, use] : by_time) {
            if (use.us < 1000 * std::max<uint64_t>(use.n, 1)) {
                quick_us += use.us;
                quick_n += use.n;
            }
        }
        logf(Level::Debug, TARGET,
             "  refreshed ranges: {} distinct, {:.0f} refreshes {:.1f} ms a frame; the ten slowest {:.1f} ms of it; "
             "under 1 ms a refresh: {:.1f} ms in {:.0f}",
             by_time.size(), double(n) / frames, double(us) / 1e3 / frames, double(top) / 1e3 / frames,
             double(quick_us) / 1e3 / frames, double(quick_n) / frames);
        for (size_t i = 0; i < std::min<size_t>(by_time.size(), 10); i++) {
            auto [range, use] = by_time[i];
            logf(Level::Debug, TARGET, "  slow refresh of {:#x}+{:#x}: {:.1f}x/frame, {:.2f} MB/frame asked, {:.2f} ms/frame",
                 range.first, range.second, double(use.n) / frames, double(use.bytes) / 1e6 / frames,
                 double(use.us) / 1e3 / frames);
        }
    }
    std::stable_sort(ranges.begin(), ranges.end(), [](const auto& a, const auto& b) { return a.second.bytes > b.second.bytes; });
    for (size_t i = 0; i < std::min<size_t>(ranges.size(), 10); i++) {
        auto [range, use] = ranges[i];
        MEMORY_BASIC_INFORMATION info{};
        VirtualQuery(reinterpret_cast<const void*>(range.first), &info, sizeof info);
        logf(Level::Debug, TARGET, "  copied from {:#x}+{:#x} (memory {:#x}): {:.1f}x/frame, {:.2f} MB/frame, {:.2f} ms/frame",
             range.first, range.second, uint32_t(info.Type), double(use.n) / frames, double(use.bytes) / 1e6 / frames,
             double(use.us) / 1e3 / frames);
    }
    regions_log(frames);
    module_report(ModuleReport::Finals, frames);
    shadow_padded_report(frames);
    askwhy_report(frames);
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// The C exports of copystat (diagnostics builds). c: the
// counter by copystat::C's value.
void vicious_gpu_copystat_add(uint32_t c, uint64_t n) {
    if (c < COUNTERS) count_[c].fetch_add(n, RELAXED);
}
uint64_t vicious_gpu_copystat_count(uint32_t c) { return c < COUNTERS ? count_[c].load(RELAXED) : 0; }
void vicious_gpu_copystat_compared(size_t src, size_t len, size_t written) { copystat_compared(src, len, written); }
void vicious_gpu_copystat_range(size_t src, size_t len, uint64_t us, uint32_t kind) {
    copystat_range(src, len, us, kind);
}
// The key into out (cap bytes, op_len suffice) and its length; SIZE_MAX when
// the command is not wanted.
size_t vicious_gpu_copystat_where_wanted(const uint8_t* op, size_t op_len, uint8_t* out, size_t cap) {
    auto key = copystat_where_wanted({reinterpret_cast<const char*>(op), op_len});
    if (!key) return SIZE_MAX;
    size_t n = std::min(key->size(), cap);
    std::memcpy(out, key->data(), n);
    return n;
}
void vicious_gpu_copystat_where_note(const uint8_t* key, size_t key_len, const uint8_t* text, size_t text_len) {
    copystat_where_note(std::string(reinterpret_cast<const char*>(key), key_len),
                        std::string(reinterpret_cast<const char*>(text), text_len));
}
void vicious_gpu_copystat_command_took(const uint8_t* op, size_t op_len, double ms) {
    copystat_command_took({reinterpret_cast<const char*>(op), op_len}, ms);
}
void vicious_gpu_copystat_card_waited(uint64_t us, const uint8_t* what, size_t what_len) {
    copystat_card_waited(us, std::string(reinterpret_cast<const char*>(what), what_len));
}
void vicious_gpu_copystat_recorded(uint64_t ns) { copystat_recorded(ns); }
void vicious_gpu_copystat_submission_begins(void) { copystat_submission_begins(); }
void vicious_gpu_copystat_submission_ends(uint64_t lock, uint64_t before) { copystat_submission_ends(lock, before); }
void vicious_gpu_copystat_present_begins(void) { copystat_present_begins(); }
void vicious_gpu_copystat_presented(void) { copystat_presented(); }
void vicious_gpu_copystat_own_thread(void) { copystat_own_thread(); }
void vicious_gpu_copystat_fence_asked(size_t event) { copystat_fence_asked(event); }
void vicious_gpu_copystat_fence_set(size_t event) { copystat_fence_set(event); }
void vicious_gpu_copystat_log(double frames) { copystat_log(frames); }

}  // extern "C"

#endif  // VICIOUS_DIAGNOSTICS
