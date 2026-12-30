// The title's job workers woken when they are needed, and woken sooner.
//
// At the main thread's waits: the main thread spends a large part of each
// frame parked in task graph joins (title+0x5098940). The title's wake loop
// (title+0x4da4240) wakes min(ceil(weight / 16), workers) less the workers
// whose busy flag is set, and a flag is set when the worker is signalled,
// before its thread runs: a signalled worker that has not run yet stands for a
// queued job while others sleep, and nothing looks again while the main thread
// waits. So when the main thread enters a join with the graph not done, or
// its other wait, for an object (title+0x5df640, the call to the title's
// infinite-wait thunk title+0x1784d0), each of pools 0 and 1 asks the wake
// loop for min(busy + queued, workers) workers, which signals that less the
// busy; work queued in pool 0 past its workers also wakes workers of the pool
// it hands its overflow to (the pool named at pool 0 +0x28). On processors
// with 12 or more logical threads. No job runs that would not, and no order
// changes: only when the same workers wake.
//
// Before a worker's sleep: a worker about to wait on its event (at
// title+0x221c3b9, `mov rcx, [rsi+0x18]; call title+0x1784d0`, rsi its slot)
// first looks at its wake flag (slot+0x10, which the wake loop sets before it
// signals the event) for a moment, and goes back to work at once if a waker
// set it: a worker woken that soon skips the kernel's round trip. While the
// render phases run (every core busy) it does not. The event stays the sleep:
// a signal left on it is taken by the next wait, which then finds nothing and
// sleeps again, as after any early wake. A thread that comes back from the
// look 64 times in a row sleeps on its event once.
//
// The batch contexts: each batch of a parallel-for of the frame task graph
// takes one context (0x9660 bytes) from a free list made once at boot; when
// every context is taken the next batch stops the title on its assert (int3
// at title+0x8f67e7), as a heavy frame with the job workers short of CPU can.
// The pool is made with four times the count the title's config gives it,
// about 150 KB more per context. The title's size lookup (title+0x50cef40,
// used for every pool's size) is not detoured: the pool maker's one call of
// it (title+0x5ada160) is retargeted, so no other pool's size changes. Should
// those run out as well, the take that met the empty list waits at its assert
// for a context to come back, five seconds at most, and looks again.
//
// Every byte relied on is compared first, against the one known build; on any
// difference nothing is placed. A build with diagnostics counts the waits and
// the wakes, a line a minute, and with VICIOUS_JOB_BATCH_LOG=1 the contexts in
// use (sampled every 2 ms), a line every 5 s.
#include "app/jobwake.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <immintrin.h>
#include <optional>
#include <string>
#include <thread>

#include "app/place.h"
#include "bridge/loader.h"
#include "core/pc.h"
#include "core/spins.h"
#include "hle/common.h"

namespace vicious::app::jobwake {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_jobwake";

// Logical threads from which the main thread's waits wake the workers.
constexpr unsigned ENOUGH_THREADS = 12;

// The join's entry: `push rsi; sub rsp, 0x20`.
constexpr uintptr_t WAIT_RESET = 0x0509'8940;
constexpr uint8_t WAIT_RESET_PROLOGUE[] = {0x56, 0x48, 0x83, 0xec, 0x20};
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
// The pool maker, which gives pool i's place: title+0x71bfd00 + i * 0x40.
constexpr uintptr_t CREATE_POOL = 0x0582'cab0;
constexpr uint8_t CREATE_POOL_BYTES[21] = {0x89, 0xc8, 0x49, 0x89, 0xd0, 0x89, 0xca, 0x48, 0x8d, 0x0d, 0x42,
                                           0x32, 0x99, 0x01, 0x48, 0xc1, 0xe0, 0x06, 0x48, 0x01, 0xc1};
// A queue's empty test: push cursor +0, pop cursor +4.
constexpr uintptr_t QUEUE_EMPTY = 0x04d9'da50;
constexpr uint8_t QUEUE_EMPTY_BYTES[11] = {0x8b, 0x01, 0x8b, 0x49, 0x04, 0x39, 0xc8, 0x0f, 0x94, 0xc0, 0xc3};
constexpr uintptr_t POOLS = 0x071b'fd00;
constexpr uintptr_t POOL_STRIDE = 0x40;
// The world join's return address (its call at title+0x67b774): the thread
// that makes it is the main thread.
constexpr uint64_t MAIN_JOIN_RET = 0x0067'b779;
// The main thread's wait for an object: the function, compared whole, and
// its call of the infinite-wait thunk (`mov edx, -1; jmp [rip+x]`).
constexpr uintptr_t DESC_WAIT_FN = 0x005d'f600;
constexpr uint8_t DESC_WAIT_BODY[81] = {
    0x56, 0x48, 0x83, 0xec, 0x20, 0x41, 0x0f, 0xb6, 0xc0, 0x48, 0x8d, 0x04, 0x80, 0x83, 0x7c, 0x81, 0x08,
    0x00, 0x78, 0x37, 0x8a, 0x44, 0x81, 0x10, 0x84, 0xc0, 0x78, 0x2f, 0x0f, 0xb6, 0xc0, 0x48, 0x89, 0xd6,
    0xc1, 0xe0, 0x04, 0x8b, 0x0c, 0x02, 0x85, 0xc9, 0x74, 0x1f, 0x48, 0x01, 0xc6, 0xb9, 0x00, 0x00, 0x00,
    0x80, 0xf0, 0x0f, 0xc1, 0x0e, 0x85, 0xc9, 0x74, 0x09, 0x48, 0x8b, 0x4e, 0x08, 0xe8, 0x8b, 0x8e, 0xb9,
    0xff, 0xc7, 0x06, 0x00, 0x00, 0x00, 0x00, 0x48, 0x83, 0xc4, 0x20, 0x5e, 0xc3};
constexpr uintptr_t DESC_WAIT_CALL = 0x005d'f640;
constexpr uint8_t DESC_WAIT_CALL_BYTES[5] = {0xe8, 0x8b, 0x8e, 0xb9, 0xff};
constexpr uintptr_t WAIT_THUNK = 0x0017'84d0;
constexpr uint8_t WAIT_THUNK_BYTES[12] = {0xba, 0xff, 0xff, 0xff, 0xff, 0x48, 0xff, 0x25, 0x44, 0xb6, 0x61, 0x06};
// Pool 0's overflow pool, at pool +0x28.
constexpr uintptr_t POOL_LINK = 0x28;

std::atomic<uintptr_t> g_base{0};
std::atomic<uint32_t> g_main_tid{0};

void warn(const std::string& text) { hle::log(Level::Warn, TARGET, text); }
void info(const std::string& text) { hle::log(Level::Info, TARGET, text); }

#ifdef VICIOUS_DIAGNOSTICS
// Joins with the graph not done, object waits, wake calls, workers asked to
// wake; workers' waits ended by the look at the flag, waits slept.
enum Count { JOINS, OBJECT_WAITS, WAKES, ASKED, QUICK, LEFT, SLEPT, COUNTS };
struct alignas(64) Counter {
    std::atomic<uint64_t> n{0};
};
std::array<Counter, COUNTS> g_counts{};
void count(Count c, uint64_t n = 1) { g_counts[c].n.fetch_add(n, std::memory_order_relaxed); }
#endif

template <typename T>
T read(uintptr_t at) {
    return *reinterpret_cast<const volatile T*>(at);
}

struct Pool {
    uintptr_t slots = 0;   // the workers' slots, 64 bytes each
    uint32_t workers = 0;  // 0: not made, or not as the title makes it
    uint32_t queued = 0;   // jobs
};

// Pool `i`. The pool objects are in the image's data; the arrays they point to
// are made once at start and kept.
Pool pool(uintptr_t base, size_t i) {
    const uintptr_t p = base + POOLS + i * POOL_STRIDE;
    const uintptr_t slots = read<uintptr_t>(p);
    const uintptr_t queues = read<uintptr_t>(p + 8);
    const uint32_t index = read<uint32_t>(p + 0x10);
    const uint32_t n = read<uint32_t>(p + 0x14);
    const int32_t levels = read<int32_t>(p + 0x18);
    if (slots == 0 || queues == 0 || index != i || n < 1 || n > 64 || levels < 0 || levels >= 16) return {};
    Pool out{slots, n, 0};
    for (int32_t l = 0; l <= levels; l++) {
        const uintptr_t q = queues + uintptr_t(l) * 0x6008;
        const uint32_t d = read<uint32_t>(q) - read<uint32_t>(q + 4);
        if (d <= 2048) out.queued += d;
    }
    return out;
}

// The pool's workers whose busy flag is set.
uint32_t busy(const Pool& p) {
    uint32_t n = 0;
    for (uint32_t k = 0; k < p.workers; k++) n += read<uint32_t>(p.slots + k * 0x40 + 0x10) != 0;
    return n;
}

// Workers of pool `i` woken by the title's wake loop for `jobs` more jobs than
// its busy ones have; the jobs past its workers.
uint32_t wake(uintptr_t base, size_t i, const Pool& p, uint32_t jobs) {
    if (jobs == 0 || p.workers == 0) return 0;
    const uint32_t working = busy(p);
    const uint32_t ask = std::min(working + jobs, p.workers);
    if (ask > working) {
#ifdef VICIOUS_DIAGNOSTICS
        count(WAKES);
        count(ASKED, ask - working);
#endif
        // The wake loop was compared whole at install.
        reinterpret_cast<void (*)(uintptr_t, uint32_t)>(base + WAKE_WORKERS)(base + POOLS + i * POOL_STRIDE, ask);
    }
    return working + jobs - ask;
}

// Wakes the workers for the work queued in pools 0 and 1, and for pool 0's
// work past its workers those of the pool that work goes to.
void wake_for_queued() {
    const uintptr_t base = g_base.load(std::memory_order_relaxed);
    const Pool first = pool(base, 0), second = pool(base, 1);
    uint32_t jobs = second.queued;
    if (const uint32_t past = wake(base, 0, first, first.queued); past != 0) {
        const uintptr_t link = read<uintptr_t>(base + POOLS + POOL_LINK) - (base + POOLS);
        if (link == POOL_STRIDE)
            jobs = std::max(jobs, past);
        else if (link == 2 * POOL_STRIDE || link == 3 * POOL_STRIDE)
            wake(base, link / POOL_STRIDE, pool(base, link / POOL_STRIDE), past);
    }
    wake(base, 1, second, jobs);
}

// The main thread enters a join.
void entered(vicious_loader_regs_t* regs) {
    const uint64_t graph = regs->rcx;
    if (graph == 0) return;
    const uint32_t tid = GetCurrentThreadId();
    const uint32_t main = g_main_tid.load(std::memory_order_relaxed);
    if (main != tid) {
        // The world's join names the main thread, once.
        if (main != 0 || regs->ret - g_base.load(std::memory_order_relaxed) != MAIN_JOIN_RET) return;
        uint32_t none = 0;
        if (!g_main_tid.compare_exchange_strong(none, tid, std::memory_order_relaxed)) return;
    }
    // The graph the title is about to read +0x48 of; +0xb0 is in the same
    // object.
    if (read<uint32_t>(graph + 0x48) == 0 || read<uint32_t>(graph + 0xb0) == 0) return;
#ifdef VICIOUS_DIAGNOSTICS
    count(JOINS);
#endif
    wake_for_queued();
}

// In place of the main thread's call of the infinite-wait thunk at
// title+0x5df640: the workers woken as at a join, then the wait.
uint32_t desc_wait(uintptr_t handle) {
    if (g_main_tid.load(std::memory_order_relaxed) == GetCurrentThreadId()) {
#ifdef VICIOUS_DIAGNOSTICS
        count(OBJECT_WAITS);
#endif
        wake_for_queued();
    }
    return reinterpret_cast<uint32_t (*)(uintptr_t)>(g_base.load(std::memory_order_relaxed) + WAIT_THUNK)(handle);
}

// ---- the frame task graph's batch contexts ----

constexpr uintptr_t BATCH_SIZE_CALL = 0x05ad'a160;
constexpr uint8_t BATCH_SIZE_CALL_BYTES[5] = {0xe8, 0xdb, 0x4d, 0x5f, 0xff};
constexpr uintptr_t BATCH_LOOKUP = 0x050c'ef40;
constexpr uint32_t BATCH_HASH = 0x2b86'8553;
constexpr uint32_t BATCH_ELEMENT = 0x9660;
constexpr uint32_t BATCH_SCALE = 4;
constexpr uint32_t BATCH_MOST = 4096;

// In place of the pool maker's call of the size lookup (table, buckets, hash,
// default): the title's answer; for the batch contexts' hash four times it, at
// most 4,096, said once.
uint32_t batch_size_looked_up(uintptr_t table, uint32_t buckets, uint32_t hash, uint32_t dflt) {
    using Lookup = uint32_t (*)(uintptr_t, uint32_t, uint32_t, uint32_t);
    const uint32_t count =
        reinterpret_cast<Lookup>(g_base.load(std::memory_order_relaxed) + BATCH_LOOKUP)(table, buckets, hash, dflt);
    if (hash != BATCH_HASH) return count;
    const uint32_t made = std::max(count, uint32_t(std::min<uint64_t>(uint64_t(count) * BATCH_SCALE, BATCH_MOST)));
    info(std::format("job batches: the title asks for {} batch contexts of its frame task graph, made with {} ({} MiB)",
                     count, made, hle::fixed(double(uint64_t(made) * BATCH_ELEMENT) / double(1 << 20), 1)));
    return made;
}

// The pool, and its free list's head: a count of changes above the index of
// the first free context, or of none.
constexpr uintptr_t BATCH_POOL = 0x099a'ad38;
constexpr uintptr_t BATCH_FREE_AT = 0x20;
constexpr uint32_t BATCH_NONE = 0x1'fffe;
// The take: where it reads the pool and the head, as bytes, and its assert.
constexpr uintptr_t BATCH_TAKE = 0x008f'6607, BATCH_ASSERT = 0x008f'67e7;
constexpr uint8_t BATCH_TAKE_BYTES[] = {0x48, 0x8b, 0x0d, 0x2a, 0x47, 0x0b, 0x09, 0x48, 0x8b,
                                        0x41, 0x20, 0x3d, 0xfe, 0xff, 0x01, 0x00, 0x0f, 0x84};
// What the take keeps in rsi until it has a context: the assert is met with it
// for an empty list only (its other way there has the pool's address in rsi).
constexpr uint64_t BATCH_TAKE_RSI = 0xffff'ffff'0000'0000;
constexpr uint32_t BATCH_PATIENCE_MS = 5'000;

// Takes that waited, the longest wait, those given up: said by a thread of
// their own, which sleeps on the event.
std::atomic<uint32_t> g_batch_waits{0}, g_batch_longest{0}, g_batch_lost{0};
HANDLE g_batch_waited = nullptr;

LONG CALLBACK batch_pool_empty(EXCEPTION_POINTERS* e) {
    const EXCEPTION_RECORD& r = *e->ExceptionRecord;
    if (r.ExceptionCode != EXCEPTION_BREAKPOINT || r.ExceptionFlags != 0) return EXCEPTION_CONTINUE_SEARCH;
    const uintptr_t base = g_base.load(std::memory_order_relaxed);
    if (reinterpret_cast<uintptr_t>(r.ExceptionAddress) != base + BATCH_ASSERT) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT& c = *e->ContextRecord;
    if (uint32_t(c.Rax) != BATCH_NONE || c.Rsi != BATCH_TAKE_RSI) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD last_error = GetLastError();
    const uintptr_t pool = *reinterpret_cast<const volatile uintptr_t*>(base + BATCH_POOL);
    const auto* const head = reinterpret_cast<const volatile uint64_t*>(pool + BATCH_FREE_AT);
    const ULONGLONG from = GetTickCount64();
    uint32_t waited = 0;
    bool free = uint32_t(*head) != BATCH_NONE;
    while (!free && waited < BATCH_PATIENCE_MS) {
        Sleep(1);
        waited = uint32_t(GetTickCount64() - from);
        free = uint32_t(*head) != BATCH_NONE;
    }
    g_batch_waits.fetch_add(1, std::memory_order_relaxed);
    uint32_t longest = g_batch_longest.load(std::memory_order_relaxed);
    while (longest < waited && !g_batch_longest.compare_exchange_weak(longest, waited, std::memory_order_relaxed)) {
    }
    if (!free) g_batch_lost.fetch_add(1, std::memory_order_relaxed);
    SetEvent(g_batch_waited);
    SetLastError(last_error);
    if (!free) return EXCEPTION_CONTINUE_SEARCH;
    c.Rip = base + BATCH_TAKE;
    return EXCEPTION_CONTINUE_EXECUTION;
}

void batch_guard(uintptr_t base) {
    constexpr uint8_t INT3[] = {0xcc};
    if (!place::same(base + BATCH_TAKE, BATCH_TAKE_BYTES) || !place::same(base + BATCH_ASSERT, INT3))
        return warn(std::format("job batches: the take at title+{:#x} is not the known bytes; an empty pool is not waited for",
                                BATCH_TAKE));
    g_batch_waited = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (g_batch_waited == nullptr) return warn("job batches: no event; an empty pool is not waited for");
    std::thread([] {
        SetThreadDescription(GetCurrentThread(), L"vicious job batches guard");
        for (;;) {
            WaitForSingleObject(g_batch_waited, INFINITE);
            warn(std::format("job batches: every batch context was taken; {} takes waited so far, the longest {} ms, {} "
                             "given up after {} ms",
                             g_batch_waits.load(std::memory_order_relaxed),
                             g_batch_longest.load(std::memory_order_relaxed),
                             g_batch_lost.load(std::memory_order_relaxed), BATCH_PATIENCE_MS));
            Sleep(1'000);
        }
    }).detach();
    AddVectoredExceptionHandler(1, batch_pool_empty);
}

#ifdef VICIOUS_DIAGNOSTICS
constexpr uintptr_t BATCH_ELEMENT_SIZE_AT = 0x8, BATCH_COUNT_AT = 0xc, BATCH_IN_USE_AT = 0x10;

// VICIOUS_JOB_BATCH_LOG=1: the contexts in use.
void batch_lines(uintptr_t base) {
    SetThreadDescription(GetCurrentThread(), L"vicious job batches line");
    uint32_t count = 0, now = 0, peak = 0, full = 0;
    ULONGLONG last = GetTickCount64();
    for (;; Sleep(2)) {
        const uintptr_t pool = read<uintptr_t>(base + BATCH_POOL);
        if (pool == 0) continue;
        if (read<uint32_t>(pool + BATCH_ELEMENT_SIZE_AT) != BATCH_ELEMENT)
            return warn("job batches: the pool's element size is not 0x9660; no more lines");
        count = read<uint32_t>(pool + BATCH_COUNT_AT);
        now = read<uint32_t>(pool + BATCH_IN_USE_AT);
        peak = std::max(peak, now);
        if (count != 0 && now >= count) full++;
        if (GetTickCount64() - last < 5'000) continue;
        info(std::format("job batches: {} of {} batch contexts in use, peak {} in the last 5 s (sampled every 2 ms); "
                         "every context taken in {} samples",
                         now, count, peak, full));
        peak = full = 0;
        last = GetTickCount64();
    }
}

void count_lines() {
    SetThreadDescription(GetCurrentThread(), L"vicious join wake line");
    for (;;) {
        Sleep(60'000);
        uint64_t d[COUNTS];
        for (size_t i = 0; i < COUNTS; i++) d[i] = g_counts[i].n.exchange(0, std::memory_order_relaxed);
        info(std::format("job workers in the last minute: the main thread's joins {} and object waits {} made {} wake "
                         "calls for {} workers; workers' waits {} ended by the look at their flag, {} by a job left in "
                         "the queue, {} slept",
                         d[JOINS], d[OBJECT_WAITS], d[WAKES], d[ASKED], d[QUICK], d[LEFT], d[SLEPT]));
    }
}
#endif

// ---- the workers' look before their event wait ----

constexpr uintptr_t WORKER_WAIT = 0x0221'c3b9;
constexpr uint8_t WORKER_WAIT_BYTES[9] = {0x48, 0x8b, 0x4e, 0x18, 0xe8, 0x0e, 0xc1, 0xf5, 0xfd};
constexpr uint32_t QUICK_MOST = 64;
constexpr uint32_t LOOKS = 128;  // (`core::spins`)
// On a line of its own: every worker reads it before every sleep.
alignas(64) std::atomic<bool> g_render_phases{false};

// Whether a job stands ready in `pool`, as the title's own look for one
// (title+0x4d9d9f0) finds it, without taking it: its queues from the highest
// priority down, each with the number of the next to take at +4 and a mark
// per place from +8, which is one past the place's number once the job is in.
bool job_ready(uintptr_t pool) {
    constexpr size_t QUEUE = 0x6008;
    constexpr uint32_t PLACES = 0x800;
    const auto word = [](uintptr_t at) {
        return std::atomic_ref<uint32_t>(*reinterpret_cast<uint32_t*>(at)).load(std::memory_order_acquire);
    };
    const uintptr_t queues = read<uintptr_t>(pool + 8);
    for (int32_t i = int32_t(word(pool + 0x18)); i >= 0; i--) {
        const uintptr_t queue = queues + size_t(i) * QUEUE;
        const uint32_t next = word(queue + 4);
        if (word(queue) != next && word(queue + 8 + size_t(next % PLACES) * 4) == next + 1) return true;
    }
    return false;
}

// The title's own order leaves a hole: a job is put in the queue by plain
// stores, and the workers that are busy are counted by plain loads, which the
// processor may let pass them. A worker that has just said it is idle and
// found nothing is counted busy then, and nobody runs the job until something
// else wakes one. So the last thing before the sleep is one more look, at the
// worker's pool and at the one it helps (its +0x30).
bool job_left(uintptr_t slot) {
    const uintptr_t pool = read<uintptr_t>(slot + 8);
    if (pool == 0) return false;
    const uintptr_t helped = read<uintptr_t>(pool + 0x30);
    return job_ready(pool) || (helped != 0 && job_ready(helped));
}

uint64_t worker_wait(uintptr_t slot) {
    thread_local uint32_t t_quick = 0;
    if (!g_render_phases.load(std::memory_order_relaxed) && t_quick < QUICK_MOST) {
        const auto* flag = reinterpret_cast<const volatile uint32_t*>(slot + 0x10);
        static const uint32_t looks = core::spins(LOOKS);
        for (uint32_t i = 0; i < looks; i++) {
            if (*flag != 0) {
                t_quick++;
#ifdef VICIOUS_DIAGNOSTICS
                count(QUICK);
#endif
                return 0;  // as the event wait's "signalled"
            }
            _mm_pause();
        }
    }
    if (t_quick < QUICK_MOST && job_left(slot)) {
        t_quick++;
        // Busy, as after a wake.
        std::atomic_ref<uint32_t>(*reinterpret_cast<uint32_t*>(slot + 0x10)).exchange(1, std::memory_order_acq_rel);
#ifdef VICIOUS_DIAGNOSTICS
        count(LEFT);
#endif
        return 0;
    }
    t_quick = 0;
#ifdef VICIOUS_DIAGNOSTICS
    count(SLEPT);
#endif
    core::rest_ear = reinterpret_cast<const volatile uint32_t*>(slot + 0x10);
    const uint64_t woke = reinterpret_cast<uint64_t (*)(uintptr_t)>(g_base.load(std::memory_order_relaxed) + WAIT_THUNK)(
        read<uintptr_t>(slot + 0x18));
    core::rest_ear = nullptr;
    return woke;
}

void worker_look(uintptr_t base) {
    // mov rcx, rsi; jmp [rip+0]; the routine's address.
    uint8_t stub[17] = {0x48, 0x89, 0xf1, 0xff, 0x25, 0x00, 0x00, 0x00, 0x00};
    const uint64_t to = reinterpret_cast<uint64_t>(&worker_wait);
    std::memcpy(stub + 9, &to, 8);
    if (const std::string why = place::stub(base + WORKER_WAIT, WORKER_WAIT_BYTES, stub); !why.empty())
        return warn("job workers: their event wait left as it is: " + why);
    info(std::format("job workers: up to {} looks at the wake flag before the event wait, none while the render phases "
                     "run",
                     LOOKS));
}

// The main thread's waits.
void join_wake(uintptr_t base) {
    const unsigned logical = core::processors();
    if (logical < ENOUGH_THREADS)
        return info(std::format("join wake: the title's own way on {} logical threads", logical));
    const struct {
        const char* what;
        uintptr_t at;
        place::Code code;
    } checks[] = {{"the pool maker", CREATE_POOL, CREATE_POOL_BYTES},
                  {"the queue-empty test", QUEUE_EMPTY, QUEUE_EMPTY_BYTES},
                  {"the wake loop", WAKE_WORKERS, WAKE_BYTES}};
    for (const auto& c : checks)
        if (!place::same(base + c.at, c.code))
            return warn(std::format("join wake: {} at title+{:#x} is not the known bytes; nothing placed", c.what, c.at));
    vicious_loader_error_t error{};
    if (vicious_loader_hook_entry(base + WAIT_RESET, WAIT_RESET_PROLOGUE, sizeof WAIT_RESET_PROLOGUE,
                                  reinterpret_cast<uintptr_t>(&entered), &error) != 0)
        return warn("join wake: the join's entry not hooked (" +
                    hle::loader_error_text(error.text, std::min(error.len, sizeof error.text), error.os_error) + ")");
    info(std::format("join wake: the main thread's joins wake the workers their queued work needs ({} logical threads)",
                     logical));
    const std::string why = place::same(base + DESC_WAIT_FN, DESC_WAIT_BODY)
                                ? place::call(base + DESC_WAIT_CALL, DESC_WAIT_CALL_BYTES, &desc_wait)
                                : "not the known bytes";
    if (!why.empty()) warn(std::format("join wake: the object wait at title+{:#x} left as it is: {}", DESC_WAIT_CALL, why));
}

}  // namespace

void render_phases(bool on) { g_render_phases.store(on, std::memory_order_relaxed); }

void install(std::string_view hash, uintptr_t base) {
    if (!place::known_build(hash)) return warn("job workers: not this build's addresses; nothing placed");
    g_base.store(base, std::memory_order_relaxed);
    if (const std::string why = place::call(base + BATCH_SIZE_CALL, BATCH_SIZE_CALL_BYTES, &batch_size_looked_up);
        !why.empty())
        warn(std::format("job batches: the pool maker's size lookup at title+{:#x} left as it is: {}", BATCH_SIZE_CALL, why));
    batch_guard(base);
    // The waits go to the infinite-wait thunk themselves.
    if (!place::same(base + WAIT_THUNK, WAIT_THUNK_BYTES))
        return warn(std::format("job workers: the wait at title+{:#x} is not the known bytes; no wait hooked", WAIT_THUNK));
    worker_look(base);
    join_wake(base);
#ifdef VICIOUS_DIAGNOSTICS
    std::thread(count_lines).detach();
    if (hle::env_trimmed("VICIOUS_JOB_BATCH_LOG").value_or("") == "1") std::thread(batch_lines, base).detach();
#endif
}

}  // namespace vicious::app::jobwake
