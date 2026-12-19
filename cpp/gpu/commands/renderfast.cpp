// Small render-side CPU fast paths, each behind its own switch, with a
// report mode. Hydrogen phase 8.4b: the heap tables' cache and the batched
// list recycling are on unless set to 0; the ray-tracing build flags stay
// off unless set.
//
// - VICIOUS_FAST_HEAP_TABLES=report|1: a draw state's last answer of its
//   view shifts and heap buffers tables, keyed by the host list and the
//   bound title heaps and dropped when heaps are set, answers before the
//   heap lookup. `report`: the lookups are counted with how many the cache
//   would have answered, and every one it would have is compared with the
//   lookup's answer; `1`: it answers, and 1 in 256 of its answers is looked
//   up all the same and compared. A differing answer is counted (must be
//   zero) and said. Unset: `1`. Under `1` the strides table is also kept by the list
//   before the once-per-list check: a second view heap bound later in a
//   list keeps its table until the list has run.
// - VICIOUS_RT_FAST_TRACE=0|1|all: the ray tracing structure builds' flags.
//   `0`: the title's (counted); `1`: PREFER_FAST_TRACE in place of
//   PREFER_FAST_BUILD on top levels and on bottom levels built without
//   ALLOW_UPDATE; `all`: on every build. At the prebuild and the build
//   alike, so the sizes the title is told fit. Same geometry, same picture.
// - VICIOUS_OPT_LIST_REUSE=report|1: recycling gives back a submission's
//   host lists and draw states under one take of each pool lock instead of
//   one (states) and two (lists) per list. Unset: `1`.
//
// Unset, each hook is one cached load.
#include "gpu/commands/renderfast.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "bridge/gpu.h"
#include "bridge/gpumem.h"
#include "bridge/gpurender.h"
#include "gpu/common.h"

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::renderfast";

using Count = std::atomic<uint64_t>;
constexpr auto RELAXED = std::memory_order_relaxed;

std::string_view trimmed(std::string_view s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

uint64_t frame_now() { return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(RELAXED); }

uint64_t elapsed_ms() {
    static const auto AT = std::chrono::steady_clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - AT).count());
}

// Frames since the line before, at least one.
double frames_since(Count& last) {
    const uint64_t frame = frame_now();
    const uint64_t before = last.exchange(frame, RELAXED);
    return double(std::max<uint64_t>(frame > before ? frame - before : 0, 1));
}

// True once every 5 s, for one caller.
bool five_seconds(Count& last_ms) {
    const uint64_t now = elapsed_ms();
    uint64_t last = last_ms.load(RELAXED);
    return now - std::min(now, last) >= 5000 && last_ms.compare_exchange_strong(last, now, RELAXED, RELAXED);
}

// ---- VICIOUS_FAST_HEAP_TABLES ----

// Lookups the slow way; of them, those the cache would have answered or
// answered under a sample; the cache's answers returned; answers that
// differed from the lookup (must be zero).
Count ASKED, WOULD, ANSWERED, DIFFERED, DIFFERED_RUN;
// Answers not yet added to ANSWERED; the sample counter.
thread_local uint32_t ANSWERS = 0;
thread_local uint32_t SAMPLE = 0;
Count HT_LINE_MS, HT_LINE_FRAME;

void heap_tables_line(const char* when);

uint8_t heap_tables_mode() {
    static const uint8_t MODE = [] {
        const std::string raw = env("VICIOUS_FAST_HEAP_TABLES");
        const std::string_view v = trimmed(raw);
        uint8_t m = 0;
        if (v == "0") {
            m = 0;
        } else if (v == "report") {
            m = 1;
        } else if (v.empty() || v == "1") {
            m = 2;
        } else {
            logf(Level::Warn, TARGET, "VICIOUS_FAST_HEAP_TABLES: report or 1; anything else is off value={}", v);
        }
        if (m != 0) {
            logf(Level::Info, TARGET,
                 "heap tables (VICIOUS_FAST_HEAP_TABLES={}, 0 turns it off): {}; a line every 5 s and at exit",
                 v.empty() ? std::string_view("1") : v,
                 m == 2 ? "the draw state's cache answers, 1 in 256 answers compared with the lookup; the strides "
                          "table kept before the once-per-list check"
                        : "lookups counted with what the cache would have answered, each such answer compared (report "
                          "only)");
            vicious_gpu_on_exit([] { heap_tables_line("at exit, since the last line"); });
        }
        return m;
    }();
    return MODE;
}

void heap_tables_line(const char* when) {
    const double frames = frames_since(HT_LINE_FRAME);
    const uint64_t asked = ASKED.exchange(0, RELAXED), would = WOULD.exchange(0, RELAXED),
                   answered = ANSWERED.exchange(0, RELAXED), differed = DIFFERED.exchange(0, RELAXED);
    logf(Level::Info, TARGET,
         "heap tables (VICIOUS_FAST_HEAP_TABLES) per frame, {} ({:.0f} frames): lookups {:.1f}, of them the cache had "
         "the answer {:.1f} ({}); answered by the cache {:.1f} (counted in steps of 1,024 a thread); answers that "
         "differed {} (must be 0; {} in the run)",
         when, frames, double(asked) / frames, double(would) / frames,
         heap_tables_mode() == 2 ? "the sampled compares" : "would have answered", double(answered) / frames, differed,
         DIFFERED_RUN.load(RELAXED));
}

void heap_tables_maybe_line() {
    if (five_seconds(HT_LINE_MS)) heap_tables_line("the last 5 s");
}

// ---- VICIOUS_RT_FAST_TRACE ----

// -1: unset (nothing counted); 0 the title's flags, counted; 1 top levels
// and never-refitted bottom levels; 2 every build.
void rt_line(const char* when);

int8_t rt_mode() {
    static const int8_t MODE = []() -> int8_t {
        const std::string raw = env("VICIOUS_RT_FAST_TRACE");
        const std::string_view v = trimmed(raw);
        int8_t m = -1;
        if (v.empty()) return -1;
        if (v == "0" || v == "report") {
            m = 0;
        } else if (v == "1") {
            m = 1;
        } else if (v == "all" || v == "2") {
            m = 2;
        } else {
            logf(Level::Warn, TARGET, "VICIOUS_RT_FAST_TRACE: 0, 1 or all; anything else is unset value={}", v);
            return -1;
        }
        constexpr const char* WHAT[3] = {
            "the title's build flags (builds counted)",
            "PREFER_FAST_TRACE on top levels and on bottom levels built without ALLOW_UPDATE",
            "PREFER_FAST_TRACE on every build",
        };
        logf(Level::Info, TARGET, "host ray tracing: VICIOUS_RT_FAST_TRACE={} {}; a line every 5 s and at exit", v,
             WHAT[m]);
        vicious_gpu_on_exit([] { rt_line("at exit, since the last line"); });
        return m;
    }();
    return MODE;
}

// Builds by kind: top full, top update, bottom refittable full, bottom
// never-refitted full, bottom update; then those whose flags were changed.
Count RT_BUILDS[5];
Count RT_CHANGED, RT_LINE_MS, RT_LINE_FRAME;
// The (level, title flags) pairs said so far (at most 32 said).
std::mutex RT_SEEN_LOCK;
std::vector<std::pair<bool, uint32_t>> RT_SEEN;

void rt_line(const char* when) {
    const double frames = frames_since(RT_LINE_FRAME);
    double b[5];
    double sum = 0.0;
    for (size_t i = 0; i < 5; ++i) {
        b[i] = double(RT_BUILDS[i].exchange(0, RELAXED)) / frames;
        sum += b[i];
    }
    const double changed = double(RT_CHANGED.exchange(0, RELAXED)) / frames;
    const int8_t m = rt_mode();
    logf(Level::Info, TARGET,
         "host ray tracing (VICIOUS_RT_FAST_TRACE={}) per frame, {} ({:.0f} frames): builds {:.2f} (top levels {:.2f} "
         "full and {:.2f} updates; bottom levels {:.2f} full refittable, {:.2f} full never refitted, {:.2f} updates); "
         "built with PREFER_FAST_TRACE by the switch {:.2f}",
         m == 1 ? "1" : m == 2 ? "all" : "0", when, frames, sum, b[0], b[1], b[2], b[3], b[4], changed);
}

// Build preferences where VICIOUS_RT_FAST_TRACE asks none: PREFER_FAST_BUILD
// on top levels (built again every frame: their build time counts more;
// `VICIOUS_RT_FAST_BUILD_TLAS=0` leaves the title's) and PREFER_FAST_TRACE on
// bottom levels built without ALLOW_UPDATE (built once, traced every frame;
// `VICIOUS_RT_PREFER_STATIC_TRACE=0` leaves the title's). Neither changes
// what a ray hits.
std::pair<bool, bool> rt_build_policy() {
    static const std::pair<bool, bool> both = [] {
        auto on = [](const char* name) {
            const std::string raw = env(name);
            const std::string_view v = trimmed(raw);
            return !(v == "0" || v == "off" || v == "false" || v == "no");
        };
        const std::pair<bool, bool> p{on("VICIOUS_RT_FAST_BUILD_TLAS"), on("VICIOUS_RT_PREFER_STATIC_TRACE")};
        logf(Level::Info, TARGET,
             "host ray tracing: build preferences fast_build_top_levels={} (VICIOUS_RT_FAST_BUILD_TLAS) "
             "fast_trace_static_bottom_levels={} (VICIOUS_RT_PREFER_STATIC_TRACE)",
             p.first, p.second);
        return p;
    }();
    return both;
}

// ---- VICIOUS_OPT_LIST_REUSE ----

// Host lists taken from the idle pool, made new; recycles, lists given
// back, pool-lock takes made by recycling and what one take per pool would
// have made.
Count LISTS_REUSED, LISTS_MADE, RECYCLES, RECYCLED;
Count RECYCLE_TAKES[2];
Count LISTS_LINE_MS, LISTS_LINE_FRAME;

void lists_line(const char* when);

uint8_t list_reuse_mode() {
    static const uint8_t MODE = [] {
        const std::string raw = env("VICIOUS_OPT_LIST_REUSE");
        const std::string_view v = trimmed(raw);
        uint8_t m = 0;
        if (v == "0") {
            m = 0;
        } else if (v == "report") {
            m = 1;
        } else if (v.empty() || v == "1") {
            m = 2;
        } else {
            logf(Level::Warn, TARGET, "VICIOUS_OPT_LIST_REUSE: report or 1; anything else is off value={}", v);
        }
        if (m != 0) {
            logf(Level::Info, TARGET,
                 "list reuse (VICIOUS_OPT_LIST_REUSE={}, 0 turns it off): {}; a line every 5 s and at exit",
                 v.empty() ? std::string_view("1") : v,
                 m == 2 ? "recycling takes the pool locks once per submission" : "counted only");
            vicious_gpu_on_exit([] { lists_line("at exit, since the last line"); });
        }
        return m;
    }();
    return MODE;
}

void lists_line(const char* when) {
    const double frames = frames_since(LISTS_LINE_FRAME);
    const auto per = [&](Count& c) { return double(c.exchange(0, RELAXED)) / frames; };
    const double reused = per(LISTS_REUSED), made = per(LISTS_MADE), recycles = per(RECYCLES),
                 recycled = per(RECYCLED), takes = per(RECYCLE_TAKES[0]), batched = per(RECYCLE_TAKES[1]);
    logf(Level::Info, TARGET,
         "list reuse (VICIOUS_OPT_LIST_REUSE) per frame, {} ({:.0f} frames): host lists reused {:.1f}, made new {:.1f}; "
         "recycles {:.1f} giving back {:.1f} lists with {:.1f} pool-lock takes ({:.1f} at one take per pool)",
         when, frames, reused, made, recycles, recycled, takes, batched);
}

}  // namespace

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;
using vicious::gpu::Level;
using vicious::gpu::logf;

extern "C" {

uint32_t vicious_gpu_renderfast_heap_tables_mode(void) { return heap_tables_mode(); }

uint32_t vicious_gpu_renderfast_heap_table(uint64_t cached_id, size_t cached_heap0, size_t cached_heap1,
                                           uint64_t cached_gpu, uint64_t id, size_t heap0, size_t heap1,
                                           uint64_t* answer) {
    const uint8_t mode = heap_tables_mode();
    if (mode == 0) return VICIOUS_GPU_FAST_OFF;
    const bool hit = cached_id == id && cached_heap0 == heap0 && cached_heap1 == heap1 && cached_gpu != 0;
    *answer = hit ? cached_gpu : 0;
    if (mode == 2 && hit) {
        const bool sampled = (++SAMPLE) % 256 == 0;
        if (!sampled) {
            const uint32_t n = ANSWERS + 1;
            if (n >= 1024) {
                ANSWERED.fetch_add(n, RELAXED);
                ANSWERS = 0;
                heap_tables_maybe_line();
            } else {
                ANSWERS = n;
            }
            return VICIOUS_GPU_FAST_ANSWER;
        }
    }
    return hit ? VICIOUS_GPU_FAST_ASK_HIT : VICIOUS_GPU_FAST_ASK;
}

void vicious_gpu_renderfast_heap_table_fill(int32_t had, uint64_t cached, uint64_t id, uint64_t gpu) {
    ASKED.fetch_add(1, RELAXED);
    if (had) {
        WOULD.fetch_add(1, RELAXED);
        if (cached != gpu) {
            DIFFERED.fetch_add(1, RELAXED);
            if (DIFFERED_RUN.fetch_add(1, RELAXED) < 8) {
                logf(Level::Error, TARGET,
                     "heap tables (VICIOUS_FAST_HEAP_TABLES): the cache's answer differs from the lookup (must not "
                     "happen) id={} cached={:#x} looked_up={:#x}",
                     id, cached, gpu);
            }
        }
    }
    heap_tables_maybe_line();
}

uint32_t vicious_gpu_renderfast_rt_flags(int32_t top, uint32_t flags) {
    const int8_t m = rt_mode();
    if (m > 0) return fast_trace_flags(uint8_t(m), top != 0, flags);
    const auto [fast_build_top, trace_static] = rt_build_policy();
    if (top != 0 && fast_build_top) return (flags & ~RT_PREFER_FAST_TRACE) | RT_PREFER_FAST_BUILD;
    if (top == 0 && trace_static && (flags & (RT_ALLOW_UPDATE | RT_PERFORM_UPDATE)) == 0)
        return (flags & ~RT_PREFER_FAST_BUILD) | RT_PREFER_FAST_TRACE;
    return flags;
}

void vicious_gpu_renderfast_rt_built(int32_t top_in, uint32_t flags) {
    const int8_t mode = rt_mode();
    if (mode < 0) return;
    const bool top = top_in != 0;
    const bool update = (flags & RT_PERFORM_UPDATE) != 0;
    const size_t kind = top ? (update ? 1 : 0) : update ? 4 : (flags & RT_ALLOW_UPDATE) != 0 ? 2 : 3;
    RT_BUILDS[kind].fetch_add(1, RELAXED);
    const uint32_t host = fast_trace_flags(uint8_t(mode), top, flags);
    if (host != flags) RT_CHANGED.fetch_add(1, RELAXED);
    {
        std::lock_guard g(RT_SEEN_LOCK);
        const std::pair<bool, uint32_t> pair{top, flags};
        if (std::find(RT_SEEN.begin(), RT_SEEN.end(), pair) == RT_SEEN.end() && RT_SEEN.size() < 32) {
            RT_SEEN.push_back(pair);
            logf(Level::Info, TARGET,
                 "host ray tracing (VICIOUS_RT_FAST_TRACE): {} {} with the title's flags {:#x} built with {:#x}{}",
                 top ? "top level" : "bottom level", update ? "update" : "build", flags, mode == 0 ? flags : host,
                 mode != 0 && host != flags ? " (changed)" : "");
        }
    }
    if (five_seconds(RT_LINE_MS)) rt_line("the last 5 s");
}

uint32_t vicious_gpu_renderfast_list_reuse_mode(void) { return list_reuse_mode(); }

void vicious_gpu_renderfast_list_taken(int32_t reused) {
    if (list_reuse_mode() == 0) return;
    (reused ? LISTS_REUSED : LISTS_MADE).fetch_add(1, RELAXED);
}

void vicious_gpu_renderfast_list_recycled(size_t lists, uint64_t takes, uint64_t batched) {
    RECYCLES.fetch_add(1, RELAXED);
    RECYCLED.fetch_add(lists, RELAXED);
    RECYCLE_TAKES[0].fetch_add(takes, RELAXED);
    RECYCLE_TAKES[1].fetch_add(batched, RELAXED);
    if (five_seconds(LISTS_LINE_MS)) lists_line("the last 5 s");
}

}  // extern "C"
