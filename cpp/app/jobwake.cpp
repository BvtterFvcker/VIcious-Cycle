// The title's job workers woken at the main thread's task-graph joins.
//
// VICIOUS_JOIN_WAKE=0|off|report|1|on|all (unset: 1 on CPUs with 12 or more
// logical threads, off below): when the title's main thread enters a task
// graph join (title+0x5098940) with the graph not done, job workers asleep
// while work sits queued in pools 0 and 1 are woken by the title's own wake
// loop (title+0x4da4240), instead of waiting for whatever signals them next.
//
// Why: the main thread spends a large part of each frame parked in such
// joins. The wake loop wakes min(ceil(weight / 16), workers) less the
// workers whose busy flag is set, and a flag is set when the worker is
// signalled, before its thread runs: a signalled worker that has not run yet
// stands for a queued job while others sleep, and nothing looks again while
// the main thread waits.
//
// - report: nothing woken; a line every 5 s counts the joins, how many had
//   queued work while a worker slept, and their lengths.
// - 1 / on: at such a join each of pools 0 and 1 asks the wake loop for
//   min(busy + queued, workers) workers (it signals that less the busy); a
//   line a minute.
// - all: every worker of pools 0 and 1 is asked for.
// - 0 / off: nothing placed.
//
// No job runs that would not, and no order changes: only when the same
// workers wake. Every byte relied on is compared first, against the one
// known build; on any difference nothing is placed.
//
// VICIOUS_JOB_POOLS_LOG (on unless 0): each job pool as the title makes it
// (its index and what its maker was given), and at the first join every
// pool's worker count, against this PC's logical threads.
//
// VICIOUS_JOB_BATCH_SCALE=<n> (2 to 64; unset: 4; 0, 1 or off: as the title
// has it): the frame task graph's pool of parallel-for batch contexts is
// made with n times the count the title's config gives it, at most 4,096.
// Each batch of a parallel-for takes one context (0x9660 bytes) from a free
// list made once at boot; when every context is taken the next batch stops
// the title on its assert (int3 at title+0x8f67e7), as a heavy frame with
// the job workers short of CPU can. Four times is about 150 KB more per
// context the config gives. The title's size lookup (title+0x50cef40, used
// for every pool's size) is not detoured: the pool maker's one call of it
// (title+0x5ada160) is retargeted, so no other pool's size changes.
// VICIOUS_JOB_BATCH_LOG=1: a line every 5 s with the contexts in use and the
// peak (sampled every 2 ms).
//
// VICIOUS_JOB_WORKERS=<n> (unset: as the title makes them): pools 0 and 1,
// the ones the joins wait on, are made with n workers (at most this PC's
// logical threads and 64) where their maker is given a count of 2 or more
// below n. A pool of one worker runs its jobs in order and is left as it is.

#include "app/jobwake.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <thread>

#include "bridge/loader.h"
#include "hle/common.h"

namespace vicious::app::jobwake {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_jobwake";

// Logical threads from which VICIOUS_JOIN_WAKE is on when unset.
constexpr unsigned AUTO_THREADS = 12;

// The one build whose bytes these are.
constexpr std::string_view KNOWN_BLAKE3 = "b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93";

// The join's entry: `push rsi; sub rsp, 0x20`.
constexpr uintptr_t WAIT_RESET = 0x0509'8940;
constexpr uint8_t WAIT_RESET_PROLOGUE[] = {0x56, 0x48, 0x83, 0xec, 0x20};
// The join's end, `mov dword [rcx+0x48], 0` (rcx = the graph), then `jmp`.
constexpr uintptr_t WAIT_END = 0x0509'8990;
constexpr uint8_t WAIT_END_BYTES[] = {0xc7, 0x41, 0x48, 0x00, 0x00, 0x00, 0x00};
constexpr uint8_t WAIT_END_AFTER[] = {0xeb, 0xb3};
// The wake loop (rcx = pool, edx = workers asked for, busy ones included),
// compared whole: it is called.
constexpr uintptr_t WAKE_WORKERS = 0x04da'4240;
constexpr uint8_t WAKE_BYTES[150] = {
    0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x20, 0x8b, 0x71, 0x14, 0x48, 0x85, 0xf6, 0x74, 0x79,
    0x48, 0x8b, 0x01, 0x39, 0xf2, 0x49, 0x89, 0xf0, 0x0f, 0x4d, 0xd6, 0x49, 0xc1, 0xe0, 0x06, 0x45, 0x31, 0xc9,
    0x66, 0x66, 0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46, 0x8b, 0x54, 0x08, 0x10, 0x49,
    0x83, 0xc1, 0x40, 0x44, 0x29, 0xd2, 0x4d, 0x39, 0xc8, 0x75, 0xef, 0x85, 0xd2, 0x7e, 0x46, 0xbf, 0x01, 0x00,
    0x00, 0x00, 0xbb, 0x10, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x01, 0x44, 0x8b, 0x04, 0x18, 0x45, 0x85, 0xc0, 0x75,
    0x20, 0xc7, 0x04, 0x18, 0x01, 0x00, 0x00, 0x00, 0xff, 0xca, 0x49, 0x89, 0xce, 0x48, 0x8b, 0x44, 0x18, 0x08,
    0x89, 0xd5, 0x48, 0x89, 0xc1, 0xe8, 0x7a, 0x16, 0x26, 0xfb, 0x4c, 0x89, 0xf1, 0x89, 0xea, 0x48, 0x39, 0xf7,
    0x73, 0x0b, 0x48, 0xff, 0xc7, 0x48, 0x83, 0xc3, 0x40, 0x85, 0xd2, 0x7f, 0xc4, 0x48, 0x83, 0xc4, 0x20, 0x5b,
    0x5d, 0x5f, 0x5e, 0x41, 0x5e, 0xc3,
};
// The pool maker: pool i at title+0x71bfd00 + i * 0x40 (the evidence of the
// layout read below); its first five bytes (`mov eax, ecx; mov r8, rdx`)
// are where the pool line's hook goes.
constexpr uintptr_t CREATE_POOL = 0x0582'cab0;
constexpr uint8_t CREATE_POOL_BYTES[21] = {0x89, 0xc8, 0x49, 0x89, 0xd0, 0x89, 0xca, 0x48, 0x8d, 0x0d, 0x42,
                                           0x32, 0x99, 0x01, 0x48, 0xc1, 0xe0, 0x06, 0x48, 0x01, 0xc1};
// A queue's empty test: push cursor +0, pop cursor +4.
constexpr uintptr_t QUEUE_EMPTY = 0x04d9'da50;
constexpr uint8_t QUEUE_EMPTY_BYTES[11] = {0x8b, 0x01, 0x8b, 0x49, 0x04, 0x39, 0xc8, 0x0f, 0x94, 0xc0, 0xc3};
constexpr uintptr_t POOLS = 0x071b'fd00;
constexpr uintptr_t POOL_STRIDE = 0x40;
// The most pools the worker count line walks.
constexpr size_t MOST_POOLS = 16;
// The world join's return address (its call at title+0x67b774): the thread
// that makes it is the main thread.
constexpr uint64_t MAIN_JOIN_RET = 0x0067'b779;
// Joins longer than this are counted apart.
constexpr uint64_t MARK_US = 12'000;

enum class Mode : uint32_t { Off = 0, Report = 1, Queued = 2, All = 3 };

std::atomic<uint32_t> g_mode{0};
std::atomic<uintptr_t> g_base{0};
std::atomic<uint32_t> g_main_tid{0};
std::atomic<bool> g_pools_said{false};
bool g_pools_log = true;
// VICIOUS_JOB_WORKERS: the workers pools 0 and 1 are made with (0: as the
// title makes them).
uint32_t g_workers = 0;

// Joins with the graph not done, of them with queued work while a worker
// slept, wake calls, workers asked to wake, joins ended, of them over
// MARK_US, microseconds in all.
std::array<std::atomic<uint64_t>, 7> g_counts{};
LARGE_INTEGER g_freq{};
LARGE_INTEGER g_started{};

// The join this thread is in: graph, microseconds since the start.
thread_local uint64_t t_open_graph = 0;
thread_local uint64_t t_open_at = 0;

Mode mode() { return Mode(g_mode.load(std::memory_order_relaxed)); }

uint64_t now_us() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return uint64_t((now.QuadPart - g_started.QuadPart) * 1'000'000 / g_freq.QuadPart);
}

template <typename T>
T read(uintptr_t at) {
    return *reinterpret_cast<const volatile T*>(at);
}

struct Pool {
    uint32_t workers;
    uint32_t busy;
    uint32_t queued;
};

// Pool `i`: workers, busy flags set, jobs queued; nothing where it is not
// made or does not look as the title makes it. The pool objects are in the
// image's data; the arrays they point to are made once at start and kept.
std::optional<Pool> pool(size_t i) {
    const uintptr_t p = g_base.load(std::memory_order_relaxed) + POOLS + i * POOL_STRIDE;
    const uintptr_t workers = read<uintptr_t>(p);
    const uintptr_t queues = read<uintptr_t>(p + 8);
    const uint32_t index = read<uint32_t>(p + 0x10);
    const uint32_t n = read<uint32_t>(p + 0x14);
    const int32_t levels = read<int32_t>(p + 0x18);
    if (workers == 0 || queues == 0 || index != i || n < 1 || n > 64 || levels < 0 || levels >= 16)
        return std::nullopt;
    Pool out{n, 0, 0};
    for (uint32_t k = 0; k < n; k++) out.busy += std::min<uint32_t>(read<uint32_t>(workers + k * 0x40 + 0x10), 1);
    for (int32_t l = 0; l <= levels; l++) {
        const uintptr_t q = queues + uintptr_t(l) * 0x6008;
        const uint32_t d = read<uint32_t>(q) - read<uint32_t>(q + 4);
        if (d <= 2048) out.queued += d;
    }
    return out;
}

// Every pool's worker count, once.
void say_pools() {
    if (!g_pools_log || g_pools_said.exchange(true, std::memory_order_relaxed)) return;
    std::string text;
    uint32_t total = 0;
    for (size_t i = 0; i < MOST_POOLS; i++) {
        const auto p = pool(i);
        if (!p) continue;
        text += std::format(" pool{}={}", i, p->workers);
        total += p->workers;
    }
    hle::log(Level::Info, TARGET,
             std::format("job pools: worker counts{} (total {}) logical_threads={}", text.empty() ? " none" : text,
                         total, std::thread::hardware_concurrency()));
}

void entered(vicious_loader_regs_t* regs) {
    const uint64_t graph = regs->rcx;
    if (graph == 0) return;
    const uint32_t tid = GetCurrentThreadId();
    const uint32_t main = g_main_tid.load(std::memory_order_relaxed);
    if (main == 0) {
        if (regs->ret - g_base.load(std::memory_order_relaxed) != MAIN_JOIN_RET) return;
        g_main_tid.store(tid, std::memory_order_relaxed);
        say_pools();
    } else if (main != tid) {
        return;
    }
    // The graph the title is about to read +0x48 of; +0xb0 is in the same
    // object.
    const uint32_t count = read<uint32_t>(graph + 0x48);
    const uint32_t nodes = read<uint32_t>(graph + 0xb0);
    if (count == 0 || nodes == 0) return;
    g_counts[0].fetch_add(1, std::memory_order_relaxed);
    const Mode m = mode();
    bool helped = false;
    for (size_t i = 0; i < 2; i++) {
        const auto p = pool(i);
        if (!p) continue;
        if (p->queued > 0 && p->busy < p->workers) helped = true;
        const uint32_t ask = m == Mode::All ? p->workers : std::min(p->busy + p->queued, p->workers);
        if ((m == Mode::Queued || m == Mode::All) && ask > p->busy) {
            g_counts[2].fetch_add(1, std::memory_order_relaxed);
            g_counts[3].fetch_add(ask - p->busy, std::memory_order_relaxed);
            // The wake loop was compared whole at install; the pool was just
            // read as made.
            using Wake = void (*)(uint64_t, uint32_t);
            const uintptr_t base = g_base.load(std::memory_order_relaxed);
            reinterpret_cast<Wake>(base + WAKE_WORKERS)(uint64_t(base + POOLS + i * POOL_STRIDE), ask);
        }
    }
    if (helped) g_counts[1].fetch_add(1, std::memory_order_relaxed);
    t_open_graph = graph;
    t_open_at = now_us();
}

void ended(vicious_loader_regs_t* regs) {
    const uint64_t graph = regs->rcx;
    if (t_open_graph == 0 || t_open_graph != graph) return;
    t_open_graph = 0;
    const uint64_t us = now_us() - std::min(now_us(), t_open_at);
    g_counts[4].fetch_add(1, std::memory_order_relaxed);
    g_counts[6].fetch_add(us, std::memory_order_relaxed);
    if (us >= MARK_US) g_counts[5].fetch_add(1, std::memory_order_relaxed);
}

// The pool maker's entry: the pool's index (ecx) and what it was given
// (rdx; where that is readable memory, its first eight words).
void pool_made(vicious_loader_regs_t* regs) {
    const uint32_t index = uint32_t(regs->rcx);
    const uint64_t given = regs->rdx;
    if (g_workers != 0 && index <= 1 && given >= 2 && given < g_workers) {
        regs->rdx = g_workers;
        hle::log(Level::Info, TARGET,
                 std::format("job pools: pool {} made with {} workers instead of {} (VICIOUS_JOB_WORKERS)", index,
                             g_workers, given));
    }
    std::string words;
    MEMORY_BASIC_INFORMATION mbi{};
    if (given >= 0x10000 && VirtualQuery(reinterpret_cast<const void*>(given), &mbi, sizeof mbi) == sizeof mbi &&
        mbi.State == MEM_COMMIT && (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ |
                                                   PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY)) != 0 &&
        !(mbi.Protect & PAGE_GUARD) &&
        given + 32 <= uint64_t(uintptr_t(mbi.BaseAddress)) + mbi.RegionSize) {
        for (size_t k = 0; k < 8; k++) words += std::format(" {:#x}", read<uint32_t>(uintptr_t(given) + k * 4));
    }
    hle::log(Level::Info, TARGET,
             std::format("job pools: the title makes pool {} given={:#x}{}{}", index, given,
                         words.empty() ? "" : " words:", words));
}

// ---- VICIOUS_JOB_BATCH_SCALE: the frame task graph's batch contexts ----

constexpr uintptr_t BATCH_SIZE_CALL = 0x05ad'a160;
constexpr uint8_t BATCH_SIZE_CALL_BYTES[5] = {0xe8, 0xdb, 0x4d, 0x5f, 0xff};
constexpr uintptr_t BATCH_LOOKUP = 0x050c'ef40;
constexpr uint32_t BATCH_HASH = 0x2b86'8553;
constexpr uintptr_t BATCH_POOL = 0x099a'ad38;
constexpr uintptr_t BATCH_ELEMENT_SIZE_AT = 0x8, BATCH_COUNT_AT = 0xc, BATCH_IN_USE_AT = 0x10;
constexpr uint32_t BATCH_ELEMENT = 0x9660;
constexpr uint32_t BATCH_MOST = 4096;
constexpr uint32_t BATCH_MOST_SCALE = 64;
constexpr uint32_t BATCH_DEFAULT_SCALE = 4;

std::atomic<uintptr_t> g_batch_lookup{0};
std::atomic<uint32_t> g_batch_scale{1};

double batch_mib(uint32_t count) { return double(uint64_t(count) * BATCH_ELEMENT) / double(1 << 20); }

// A node of the title's pool-size config: a chained hash table, `buckets`
// pointers, the bucket `hash % buckets`.
struct ConfigNode {
    uint32_t hash;
    uint32_t value;
    const ConfigNode* next;
};

std::optional<uint32_t> config_entry(const ConfigNode* const* table, uint32_t buckets, uint32_t hash) {
    if (buckets == 0 || !table) return std::nullopt;
    for (const ConfigNode* n = table[hash % buckets]; n; n = n->next)
        if (n->hash == hash) return n->value;
    return std::nullopt;
}

// In place of the pool maker's call of the size lookup (table, buckets,
// hash, default) -> count: the lookup as it is, then for the batch pool's
// hash the scale, said once.
uint32_t batch_size_looked_up(uintptr_t table, uint32_t buckets, uint32_t hash, uint32_t dflt) {
    using Lookup = uint32_t (*)(uintptr_t, uint32_t, uint32_t, uint32_t);
    const uint32_t count = reinterpret_cast<Lookup>(g_batch_lookup.load(std::memory_order_acquire))(table, buckets, hash, dflt);
    if (hash != BATCH_HASH) return count;
    const auto entry = config_entry(reinterpret_cast<const ConfigNode* const*>(table), buckets, hash);
    const std::string said = !entry ? "no entry: the default"
                             : *entry == UINT32_MAX ? "an entry of -1: the default"
                                                    : std::format("an entry of {}", *entry);
    const uint32_t scale = g_batch_scale.load(std::memory_order_relaxed);
    const uint32_t made = scale > 1 ? std::max(count, uint32_t(std::min<uint64_t>(uint64_t(count) * scale, BATCH_MOST)))
                                    : count;
    hle::log(Level::Info, TARGET,
             std::format("job batches: the title's config gives the frame task graph's batch contexts {} ({}, default "
                         "{}; {} MiB); made with {} ({} MiB) (VICIOUS_JOB_BATCH_SCALE={})",
                         count, said, dflt, hle::fixed(batch_mib(count), 1), made, hle::fixed(batch_mib(made), 1),
                         scale));
    return made;
}

void batch_lines(uintptr_t base) {
    std::thread([base] {
        SetThreadDescription(GetCurrentThread(), L"vicious job batches line");
        uint32_t count = 0, now = 0, peak = 0, full = 0;
        bool seen = false;
        ULONGLONG last = GetTickCount64();
        for (;;) {
            const uintptr_t pool = read<uintptr_t>(base + BATCH_POOL);
            if (pool != 0) {
                if (read<uint32_t>(pool + BATCH_ELEMENT_SIZE_AT) != BATCH_ELEMENT) {
                    hle::log(Level::Warn, TARGET, "job batches: the pool's element size is not 0x9660; no more lines");
                    return;
                }
                seen = true;
                count = read<uint32_t>(pool + BATCH_COUNT_AT);
                now = read<uint32_t>(pool + BATCH_IN_USE_AT);
                peak = std::max(peak, now);
                if (count != 0 && now >= count) full++;
            } else if (!seen) {
                Sleep(50);
            }
            if (GetTickCount64() - last >= 5'000) {
                if (seen)
                    hle::log(Level::Info, TARGET,
                             std::format("job batches: {} of {} batch contexts in use, peak {} in the last 5 s "
                                         "(sampled every 2 ms){}",
                                         now, count, peak,
                                         full ? std::format("; every context taken in {} samples", full) : ""));
                peak = full = 0;
                last = GetTickCount64();
            }
            Sleep(2);
        }
    }).detach();
}

void batch_install(uintptr_t base) {
    uint32_t scale = BATCH_DEFAULT_SCALE;
    if (const auto v = hle::env_trimmed("VICIOUS_JOB_BATCH_SCALE")) {
        std::string w = *v;
        std::transform(w.begin(), w.end(), w.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (w.empty() || w == "off" || w == "false" || w == "no") {
            scale = 1;
        } else if (const auto n = hle::parse_unsigned(w)) {
            scale = *n <= 1 ? 1 : uint32_t(std::min<uint64_t>(*n, BATCH_MOST_SCALE));
        } else {
            hle::log(Level::Warn, TARGET,
                     "job batches: VICIOUS_JOB_BATCH_SCALE=" + w + " is not a whole number from 0 to 64; the pool is "
                     "made as the title has it");
            scale = 1;
        }
    }
    const bool log = hle::env_trimmed("VICIOUS_JOB_BATCH_LOG").value_or("") == "1";
    if (scale <= 1 && !log) {
        hle::log(Level::Info, TARGET, "job batches: as the title makes them (VICIOUS_JOB_BATCH_SCALE)");
        return;
    }
    g_batch_lookup.store(base + BATCH_LOOKUP, std::memory_order_release);
    g_batch_scale.store(scale, std::memory_order_relaxed);
    uintptr_t value = 0;
    const int32_t code = vicious_loader_call_site(base + BATCH_SIZE_CALL, BATCH_SIZE_CALL_BYTES,
                                                  reinterpret_cast<uintptr_t>(&batch_size_looked_up), &value);
    if (code != 0) {
        hle::log(Level::Warn, TARGET,
                 std::format("job batches: the pool maker's size lookup at title+{:#x} not placed ({}); the pool is "
                             "made as the title has it",
                             BATCH_SIZE_CALL, hle::detour_error_text(code, value)));
        return;
    }
    hle::log(Level::Info, TARGET,
             std::format("job batches: the pool maker's size lookup at title+{:#x} retargeted, scale {}",
                         BATCH_SIZE_CALL, scale));
    if (log) batch_lines(base);
}

void line_thread(Mode m) {
    std::thread([m] {
        SetThreadDescription(GetCurrentThread(), L"vicious join wake line");
        std::array<uint64_t, 7> before{};
        const DWORD every = m == Mode::Report ? 5'000 : 60'000;
        for (;;) {
            Sleep(every);
            std::array<uint64_t, 7> d{};
            for (size_t i = 0; i < 7; i++) {
                const uint64_t now = g_counts[i].load(std::memory_order_relaxed);
                d[i] = now - before[i];
                before[i] = now;
            }
            hle::log(Level::Info, TARGET,
                     std::format("join wake: main-thread joins with the graph not done {} (work queued while a "
                                 "worker slept in {}); wake calls {}, workers asked {}; joins ended {}, over 12 ms "
                                 "{}, mean {} ms",
                                 d[0], d[1], d[2], d[3], d[4], d[5],
                                 hle::fixed(d[4] ? double(d[6]) / double(d[4]) / 1000.0 : 0.0, 2)));
        }
    }).detach();
}

bool bytes_at(uintptr_t at, const uint8_t* want, size_t n) {
    return std::memcmp(reinterpret_cast<const void*>(at), want, n) == 0;
}

std::string error_of(const vicious_loader_error_t& e) {
    return hle::loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error);
}

}  // namespace

void install(const std::string& hash, uintptr_t base) {
    QueryPerformanceFrequency(&g_freq);
    QueryPerformanceCounter(&g_started);
    const unsigned logical = std::thread::hardware_concurrency();
    g_pools_log = hle::env_trimmed("VICIOUS_JOB_POOLS_LOG").value_or("1") != "0";
    if (const auto w = hle::env_trimmed("VICIOUS_JOB_WORKERS")) {
        if (const auto n = hle::parse_unsigned(*w); n && *n >= 2)
            g_workers = uint32_t(std::min<uint64_t>({*n, 64, std::max(logical, 2u)}));
        else if (!w->empty() && *w != "0")
            hle::log(Level::Warn, TARGET, "job pools: VICIOUS_JOB_WORKERS=" + *w + " is not 2 to 64; not used");
    }

    std::string raw = hle::env_trimmed("VICIOUS_JOIN_WAKE").value_or("");
    std::transform(raw.begin(), raw.end(), raw.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    Mode m;
    if (raw.empty())
        m = logical >= AUTO_THREADS ? Mode::Queued : Mode::Off;
    else if (raw == "0" || raw == "off" || raw == "false" || raw == "no")
        m = Mode::Off;
    else if (raw == "report")
        m = Mode::Report;
    else if (raw == "1" || raw == "on" || raw == "true" || raw == "yes")
        m = Mode::Queued;
    else if (raw == "all")
        m = Mode::All;
    else {
        hle::log(Level::Warn, TARGET,
                 "join wake (VICIOUS_JOIN_WAKE=" + raw + "): not 0, report, 1 or all; nothing placed");
        return;
    }
    auto refused = [](const std::string& why) {
        hle::log(Level::Warn, TARGET, "join wake (VICIOUS_JOIN_WAKE): refused: " + why + "; nothing placed");
    };
    std::string lower = hash;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (lower != KNOWN_BLAKE3) return refused("the image " + hash + " is not the known build");
    // The batch contexts' call site is compared on its own.
    batch_install(base);
    if (m == Mode::Off && !g_pools_log) {
        hle::log(Level::Info, TARGET, "join wake (VICIOUS_JOIN_WAKE): off");
        return;
    }
    struct Check {
        const char* what;
        uintptr_t at;
        const uint8_t* want;
        size_t n;
    };
    const Check checks[] = {
        {"the pool maker", CREATE_POOL, CREATE_POOL_BYTES, sizeof CREATE_POOL_BYTES},
        {"the queue-empty test", QUEUE_EMPTY, QUEUE_EMPTY_BYTES, sizeof QUEUE_EMPTY_BYTES},
        {"the wake loop", WAKE_WORKERS, WAKE_BYTES, sizeof WAKE_BYTES},
        {"the join's end", WAIT_END, WAIT_END_BYTES, sizeof WAIT_END_BYTES},
        {"after the join's end", WAIT_END + sizeof WAIT_END_BYTES, WAIT_END_AFTER, sizeof WAIT_END_AFTER},
    };
    for (const Check& c : checks)
        if (!bytes_at(base + c.at, c.want, c.n))
            return refused(std::format("{} at title+{:#x} is not the known bytes", c.what, c.at));
    g_base.store(base, std::memory_order_relaxed);

    vicious_loader_error_t error{};
    // The pool line (and VICIOUS_JOB_WORKERS): the maker's first five bytes,
    // two whole instructions.
    if ((g_pools_log || g_workers != 0) &&
        vicious_loader_hook_entry(base + CREATE_POOL, CREATE_POOL_BYTES, 5, reinterpret_cast<uintptr_t>(&pool_made),
                                  &error) != 0)
        hle::log(Level::Warn, TARGET, "job pools: the pool maker not hooked (" + error_of(error) + ")");

    if (m == Mode::Off) {
        // The worker counts a minute in, with nothing placed at the join.
        if (g_pools_log)
            std::thread([] {
                Sleep(60'000);
                say_pools();
            }).detach();
        hle::log(Level::Info, TARGET, "join wake (VICIOUS_JOIN_WAKE): off");
        return;
    }
    error = {};
    if (vicious_loader_hook_entry(base + WAIT_RESET, WAIT_RESET_PROLOGUE, sizeof WAIT_RESET_PROLOGUE,
                                  reinterpret_cast<uintptr_t>(&entered), &error) != 0)
        return refused("the join's entry not hooked (" + error_of(error) + ")");
    error = {};
    if (vicious_loader_hook_entry(base + WAIT_END, WAIT_END_BYTES, sizeof WAIT_END_BYTES,
                                  reinterpret_cast<uintptr_t>(&ended), &error) != 0)
        hle::log(Level::Warn, TARGET,
                 "join wake: the join's end not hooked (" + error_of(error) + "); join lengths not counted");
    g_mode.store(uint32_t(m), std::memory_order_relaxed);
    const char* name = m == Mode::Report ? "report" : m == Mode::Queued ? "1" : "all";
    hle::log(Level::Info, TARGET,
             std::format("join wake (VICIOUS_JOIN_WAKE): placed at the title's task-graph join mode={} "
                         "logical_threads={} (0 turns it off)",
                         name, logical));
    line_thread(m);
}

}  // namespace vicious::app::jobwake
