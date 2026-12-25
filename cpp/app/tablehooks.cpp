// The title's descriptor tables, heard where the title makes and binds them
// (Hydrogen phase 8.4a; the front end's hooks, retranslated).
//
// - The two functions that fill a transient descriptor table (graphics,
//   async compute): the function fills the table, then the layer is told the
//   table and its layout, for the bind that follows on this thread
//   (cpp\gpu\descriptor\tablefill.cpp). With them the title's array of
//   persistent tables is placed. Without them (another build, or a detour
//   not placed) no transient table is described and every draw or dispatch
//   that reads one is dropped: the layer has no other way to a table's
//   contents.
// - The two functions that bind a global block's shared table (graphics,
//   compute): one thread at a time in them for each block while the block's
//   byte says its table is not written this frame. The first thread rewrites
//   the table and sets the byte; the others wait, find the byte set and bind
//   the address alone, so no thread rewrites a table another already records
//   draws from. A bind that finds the byte set takes no lock: the byte is set
//   after the last entry is written. The title takes no lock here: two
//   threads that find the byte clear both rewrite the table, and a rewrite
//   first writes the entry of the render slot's state as the null view, then
//   a view of a fresh copy there. The console's card reads the entries when
//   the lists run, after every rewrite; the layer reads them as each draw is
//   recorded, where a draw on one thread met another thread's rewrite and
//   read that entry as null for one frame.
// - The frame arenas: a bind that copies its table into the frame arena before the title's init has sized the arenas finds the
//   arena's state word zero; the copy finds no room and the allocator stops
//   at its breakpoint (int3 at title+0x31f50: without a debugger the process
//   ends), about once in a few hundred starts, a few seconds in. Binds
//   before the arenas are set up are usual (some 1.5 s of them at each
//   start); those that copy nothing go on. One that copies (the title's own
//   test: its thread slot's flags have bit 3) waits for the word, 1 ms
//   sleeps, at most 10 s, then goes on as before. Once a bind finds the word
//   set nothing more is read.
#include "app/heapevents.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <immintrin.h>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "app/place.h"
#include "app/title.h"
#include "bridge/game.h"
#include "bridge/gpudescriptor.h"
#include "bridge/loader.h"
#include "hle/common.h"

namespace vicious::app::table_hooks {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_table_hooks";
constexpr auto RELAXED = std::memory_order_relaxed;

// ---- global tables ----

// The bind functions as they were; the title's byte per block and how many
// blocks there are; the lock of each block, held by the thread that rewrites
// its table; first binds that found another thread holding it, and those
// inside another block's that went on without it.
std::atomic<uintptr_t> g_binds[2];
std::atomic<uintptr_t> g_written{0};
std::atomic<size_t> g_blocks{0};
constexpr size_t TABLE_LOCKS = 64;
struct alignas(64) TableLock {
    std::mutex lock;
};
TableLock g_table_locks[TABLE_LOCKS];
std::atomic<uint64_t> g_unlocked{0};
// The blocks whose locks this thread holds, a bit each (a block's setter may
// bind another block).
thread_local uint64_t t_held = 0;
// The block whose first bind this thread is in.
thread_local size_t t_outer = SIZE_MAX;
constexpr auto BLOCK_SPIN = std::chrono::microseconds(500);
constexpr auto NESTED_CAP = std::chrono::milliseconds(20);

// The frame arena's state word a bind copies a table into, the
// image's flags of which thread slots copy, the two TLS offsets whose bytes
// add up to the slot; whether a bind found the arena set up; binds before
// that which copied nothing, and which could not be read (taken to copy).
// The places are this build's (the arenas' init at title+0xcc8570 and each
// frame's turn at title+0x2678548 set the word; the test is in the table
// writer the binds call, title+0x4e310f0).
constexpr size_t FRAME_ARENA = 0x77A'E348, COPY_FLAGS = 0x8FC'F880, COPY_SLOT[2] = {0x1294, 0x1110};
constexpr auto ARENA_CAP = std::chrono::seconds(10);
std::atomic<uintptr_t> g_arena{0}, g_copy_flags{0};
std::atomic<bool> g_arena_set{false};
std::atomic<uint64_t> g_early{0}, g_unread{0};

// Whether a bind on this thread copies its table into the frame arena now
// (the title's own test); none when it cannot be read.
int copies_now() {
    const size_t array = size_t(__readgsqword(0x58));
    if (array == 0) return -1;
    const uint32_t index = vicious_loader_title_tls_index();
    const size_t block = *reinterpret_cast<const size_t*>(array + size_t(index == UINT32_MAX ? 0 : index) * 8);
    if (block == 0) return -1;
    const size_t slot = size_t(*reinterpret_cast<const volatile uint8_t*>(block + COPY_SLOT[0])) +
                        size_t(*reinterpret_cast<const volatile uint8_t*>(block + COPY_SLOT[1]));
    const uint32_t flags = reinterpret_cast<const volatile uint32_t*>(g_copy_flags.load(RELAXED))[slot];
    return (flags & 8) != 0 ? 1 : 0;
}

void arena_wait() {
    const uintptr_t at = g_arena.load(RELAXED);
    const auto state = [at] { return *reinterpret_cast<const volatile uint64_t*>(at) != 0; };
    if (state()) {
        if (!g_arena_set.exchange(true, RELAXED))
            hle::log(Level::Info, TARGET,
                     "global tables: the title's frame arenas are set up; " + std::to_string(g_early.load(RELAXED)) +
                         " binds before that copied nothing, " + std::to_string(g_unread.load(RELAXED)) +
                         " could not be read");
        return;
    }
    switch (copies_now()) {
    case 0: g_early.fetch_add(1, RELAXED); return;
    case 1: break;
    default: g_unread.fetch_add(1, RELAXED); break;
    }
    const auto start = std::chrono::steady_clock::now();
    while (!state() && std::chrono::steady_clock::now() - start < ARENA_CAP)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    char waited[32];
    std::snprintf(waited, sizeof waited, "%.1f",
                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    if (state())
        hle::log(Level::Info, TARGET,
                 std::string("global tables: a bind that copies its table came before the title had set up its frame "
                             "arenas; it waited ") + waited + " ms for them");
    else
        hle::log(Level::Warn, TARGET,
                 std::string("global tables: a bind that copies its table came before the title had set up its frame "
                             "arenas, and after ") + waited + " ms they still are not; the bind goes on");
}

// VICIOUS_PHASE_TIMES=1 (measuring runs): the first binds' time by block, as
// the lock's holder and waiting for it; a line every BINDS_EVERY of them.
constexpr uint64_t BINDS_EVERY = 4096;
struct BlockTime {
    uint64_t binds = 0, written_since = 0, inside = 0, held_us = 0, waited_us = 0;
};
std::mutex g_times_lock;
std::map<size_t, BlockTime> g_times;
// Which block's first bind ran inside which one's (outer, inner).
std::map<std::pair<size_t, size_t>, uint64_t> g_times_nested;
uint64_t g_times_binds = 0;
bool binds_timed() {
    static const bool on = [] {
        const auto v = hle::env_trimmed("VICIOUS_PHASE_TIMES");
        return v && *v == "1";
    }();
    return on;
}
void bind_time(size_t index, bool written_since, bool inside, size_t outer, uint64_t held_us, uint64_t waited_us) {
    std::string text;
    {
        std::lock_guard g(g_times_lock);
        BlockTime& t = g_times[index];
        t.binds++;
        t.written_since += written_since;
        t.inside += inside;
        t.held_us += held_us;
        t.waited_us += waited_us;
        if (inside) g_times_nested[{outer, index}]++;
        if (++g_times_binds % BINDS_EVERY != 0) return;
        text = "global tables (VICIOUS_PHASE_TIMES): " + std::to_string(BINDS_EVERY) +
               " first binds; by block: binds (found written after the wait, inside another), held ms, waited ms:";
        std::vector<std::pair<uint64_t, size_t>> by;
        for (const auto& [i, b] : g_times) by.push_back({b.held_us + b.waited_us, i});
        std::sort(by.rbegin(), by.rend());
        for (size_t k = 0; k < by.size() && k < 24; k++) {
            const BlockTime& b = g_times[by[k].second];
            char line[128];
            std::snprintf(line, sizeof line, " %zu: %llu (%llu, %llu) %.1f %.1f;", by[k].second,
                          (unsigned long long)b.binds, (unsigned long long)b.written_since, (unsigned long long)b.inside,
                          double(b.held_us) / 1000.0, double(b.waited_us) / 1000.0);
            text += line;
        }
        text += " inside (outer > inner: times):";
        for (const auto& [pair, n] : g_times_nested)
            text += " " + std::to_string(pair.first) + " > " + std::to_string(pair.second) + ": " + std::to_string(n) + ";";
        g_times.clear();
        g_times_nested.clear();
    }
    hle::log(Level::Info, TARGET, text);
}
uint64_t tick_us() {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

bool block_written(size_t index) {
    return index < g_blocks.load(RELAXED) &&
           (reinterpret_cast<const volatile uint8_t*>(g_written.load(RELAXED))[index] & 1) != 0;
}

// The lock of block `index`, for its first bind of the frame; none when
// another thread wrote its table meanwhile, or this thread holds it already.
// Asked for a little while before the thread sleeps on it: a table takes
// 0.1 to 0.5 ms. A thread that holds another block's lock never
// sleeps on this one, and after NESTED_CAP goes on without it: two threads
// that each want what the other holds would wait for ever.
std::unique_lock<std::mutex> block_lock(size_t index) {
    std::mutex& m = g_table_locks[index % TABLE_LOCKS].lock;
    if (t_held & (uint64_t(1) << (index % TABLE_LOCKS))) return {};
    std::unique_lock held(m, std::try_to_lock);
    if (held.owns_lock()) return held;
    const auto start = std::chrono::steady_clock::now();
    for (;;) {
        for (int i = 0; i < 32; i++) {
            if (block_written(index)) return {};
            _mm_pause();
        }
        if (held.try_lock()) return held;
        const auto past = std::chrono::steady_clock::now() - start;
        if (past < BLOCK_SPIN) continue;
        if (t_held == 0) {
            held.lock();
            return held;
        }
        if (past >= NESTED_CAP) {
            if (std::has_single_bit(g_unlocked.fetch_add(1, RELAXED) + 1))
                hle::log(Level::Warn, TARGET,
                         "global tables: block " + std::to_string(index) +
                             "'s first bind inside another's found it held for 20 ms; it goes on without its lock");
            return {};
        }
        std::this_thread::yield();
    }
}

template <int N>
uint64_t global_table_bound(uint64_t context, uint64_t block) {
    using Fn = uint64_t (*)(uint64_t, uint64_t);
    const auto original = reinterpret_cast<Fn>(g_binds[N].load(std::memory_order_acquire));
    if (!g_arena_set.load(RELAXED)) arena_wait();
    const size_t index = size_t(uint32_t(block));
    if (block_written(index)) return original(context, block);
    const uint64_t asked = binds_timed() ? tick_us() : 0;
    std::unique_lock<std::mutex> held = block_lock(index);
    const uint64_t got = asked ? tick_us() : 0;
    // Another thread wrote it meanwhile: the address alone, with no lock.
    const bool since = block_written(index);
    if (since && held.owns_lock()) held.unlock();
    const uint64_t before = t_held;
    if (held.owns_lock()) t_held |= uint64_t(1) << (index % TABLE_LOCKS);
    const size_t outer = std::exchange(t_outer, index);
    const uint64_t result = original(context, block);
    t_outer = outer;
    t_held = before;
    if (held.owns_lock()) held.unlock();
    if (asked) bind_time(index, since, outer != SIZE_MAX, outer, tick_us() - got, got - asked);
    return result;
}

// ---- descriptor table fills ----

// The two fill functions as they were (graphics, async compute).
std::atomic<uintptr_t> g_fills[2];

// In place of a fill `fn(binding block, layout, table)`; it returns nothing,
// and rax is passed back as it comes.
template <int N>
uint64_t table_filled(uint64_t block, uint64_t layout, uint64_t table) {
    using Fn = uint64_t (*)(uint64_t, uint64_t, uint64_t);
    const auto original = reinterpret_cast<Fn>(g_fills[N].load(std::memory_order_acquire));
    const uint64_t result = original(block, layout, table);
    vicious_gpu_tablefill_filled(table, layout);
    return result;
}

void global_tables(std::string_view blake3_hex, size_t base) {
    constexpr const char* WITHOUT = "threads that record may rewrite a shared table of views while another reads it";
    const vicious_game_hooks_hooks* h = hooks_for(blake3_hex);
    if (!h || !h->global_tables.some) {
        hle::log(Level::Warn, TARGET, std::string("hook: none for this build (global tables): ") + WITHOUT);
        return;
    }
    const vicious_game_hooks_global_tables& t = h->global_tables.value;
    g_written.store(base + t.written, RELAXED);
    g_blocks.store(t.blocks, RELAXED);
    g_copy_flags.store(base + COPY_FLAGS, RELAXED);
    g_arena.store(base + FRAME_ARENA, RELAXED);
    place::hooked(TARGET, base, "desc_global_table_bind_gfx_q", t.binds[0], &global_table_bound<0>, g_binds[0],
                  "global tables", WITHOUT);
    place::hooked(TARGET, base, "desc_global_table_bind_compute_q", t.binds[1], &global_table_bound<1>, g_binds[1],
                  "global tables", WITHOUT);
}

void descriptor_tables(std::string_view blake3_hex, size_t base) {
    constexpr const char* WITHOUT = "every draw or dispatch that reads a transient descriptor table is dropped";
    const vicious_game_hooks_hooks* h = hooks_for(blake3_hex);
    if (!h || !h->descriptor_tables.some) {
        hle::log(Level::Error, TARGET, std::string("hook: none for this build (descriptor table fills): ") + WITHOUT);
        return;
    }
    const vicious_game_hooks_descriptor_tables& t = h->descriptor_tables.value;
    vicious_gpu_tablefill_persistent_tables(base + t.objects, t.count, base + t.made, t.layout_at, t.table_at);
    place::hooked(TARGET, base, "descriptor_table_fill", t.fills[0], &table_filled<0>, g_fills[0], "descriptor tables",
                  WITHOUT, Level::Error);
    place::hooked(TARGET, base, "cctx_descriptor_table_fill_impl", t.fills[1], &table_filled<1>, g_fills[1],
                  "descriptor tables", WITHOUT, Level::Error);
}

}  // namespace

void install(std::string_view blake3_hex, size_t base) {
    global_tables(blake3_hex, base);
    descriptor_tables(blake3_hex, base);
}

}  // namespace vicious::app::table_hooks
