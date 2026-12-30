// Render phases taken longest first.
//
// The title hands its parallel render phases to its recording threads
// through one ring of 128 task pointers under one lock (title+0x9c3ba30;
// the write index at title+0x9c3be48, the read index at +0x9c3be4c, the
// count at +0x9c3be50; a thread pops the slot after the read index). The
// render thread pushes a batch's tasks, waking the recording threads' start
// events as it goes, and the threads take the tasks in the order they were
// pushed: a long phase pushed late starts late and the frame waits for it
// alone. What is placed (each call's five bytes compared first):
//
// - title+0x43c407a, the wake of a recording thread's start event: held back
//   (16 at most; more go out at once) until the batch is in the ring.
// - title+0x43c3b41, the lock at the start of the batch's end: with the lock
//   held and no thread woken yet, the batch's heavy phases (a moving average
//   of 1.2 ms or more) are moved to the ring's head, longest first, at most
//   six and never more than the threads less two, so that two threads always
//   take the rest in the title's order; lighting's first part goes before
//   them whatever its weight.
// - title+0x43c3d58, the render thread's wait for the batch, after the last
//   of the threads' end entries: the held wakes go out here, with the queue
//   lock free and nothing more to push, so that no thread woken meets the
//   render thread at the lock. Where this call is not the known build's they
//   go out at the batch's end, under the lock.
// - title+0x43c430f, a recording thread's run of one task: timed, into a
//   moving average per phase (7/8 the old, 1/8 the new; a sample counts
//   50 ms at most).
// - title+0x43c42ac, a recording thread's lock before it pops: when the head
//   is not ready, the heaviest ready phase is moved before it, so that no
//   thread takes a phase it would only wait in while another could run. Past
//   the batch's first pops, a phase that became ready since the batch's start
//   is moved to the head when it is 3 ms or more and longer than the head,
//   while fewer than the threads less two run such moved phases (less one when
//   it is 6 ms or more). The others keep their order, and nothing moves past
//   an empty slot (the end of a batch).
//
// A phase object: +0 the count it waits on (null: none; below zero: ready),
// +0x8 its function, +0x1c its id. Until a phase has been timed, a weight
// measured in the open world stands for it. The parts of the two phases
// phasesplit.cpp splits have slots and first weights of their own, and a part
// that may not start yet counts as not ready.

#include "app/phaseorder.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "app/phasesplit.h"
#include "app/place.h"
#include "app/simsample.h"
#include "hle/common.h"

namespace vicious::app::phaseorder {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_phaseorder";

// The title's addresses, offsets in the image (this build only).
constexpr uintptr_t LOCK = 0x4E9'B640;      // the queue lock's lock
constexpr uintptr_t UNLOCK = 0x4E9'B630;    // and its unlock
constexpr uintptr_t SET_EVENT = 0x5930;     // the title's SetEvent
constexpr uintptr_t RUN_TASK = 0x43C'4370;  // a recording thread's run of one task
constexpr uintptr_t WAIT_FOR = 0x17'84D0;    // the title's wait for one event
constexpr uintptr_t RING = 0x9C3'BA30;      // 128 task pointers
constexpr uintptr_t WRITE_AT = 0x9C3'BE48;
constexpr uintptr_t READ_AT = 0x9C3'BE4C;
constexpr uintptr_t COUNT_AT = 0x9C3'BE50;
constexpr size_t RING_LEN = 128;

struct Site {
    uintptr_t rva;
    uint8_t bytes[5];
};
constexpr Site BATCH_LOCK{0x43C'3B41, {0xE8, 0xFA, 0x7A, 0xAD, 0x00}};
constexpr Site PUSH_LOCK{0x43C'3C77, {0xE8, 0xC4, 0x79, 0xAD, 0x00}};
constexpr Site END_LOCK{0x43C'3150, {0xE8, 0xEB, 0x84, 0xAD, 0x00}};
constexpr Site WAKE{0x43C'407A, {0xE8, 0xB1, 0x18, 0xC4, 0xFB}};
constexpr Site BATCH_WAIT{0x43C'3D58, {0xE8, 0x73, 0x47, 0xDB, 0xFB}};
constexpr Site POP_LOCK{0x43C'42AC, {0xE8, 0x8F, 0x73, 0xAD, 0x00}};
constexpr Site RUN{0x43C'430F, {0xE8, 0x5C, 0x00, 0x00, 0x00}};
constexpr Site ALONE{0x43C'3F6E, {0xE8, 0x1D, 0xF9, 0xFF, 0xFF}};

// A batch's phases at or past this moving average are moved ahead at its
// start; a phase that became ready later, at or past the second.
constexpr uint32_t HEAVY_US = 1'200;
constexpr uint32_t LATE_HEAVY_US = 3'000;
constexpr uint32_t LATE_LONGEST_US = 6'000;
// Frames between two lines of what was reordered.
constexpr uint64_t LINE_EVERY = 1'800;

// The most phases a batch's start moves ahead.
constexpr size_t MOST_AHEAD = 6;

// Set at install, before any hook that reads them is placed.
uintptr_t BASE = 0;
uint32_t WORKERS = 0;
size_t AHEAD = 0;
// The recording threads that keep the title's order while the others take
// heavy phases first.
constexpr uint32_t KEEP = 2;
bool PLACED = false;
bool WAIT_PLACED = false;
bool TIMES = false;  // VICIOUS_PHASE_TIMES

// Wakes held back, on the render thread alone.
std::array<uintptr_t, 16> HELD{};
size_t HELD_LEN = 0;
// This batch has been put in order (its wakes may still be held).
bool ORDERED = false;

// Moving averages in microseconds, by phase and function; the parts of the
// split phases have the last ones.
constexpr size_t SLOTS = 512;
constexpr size_t PARTS_FROM = SLOTS - phasesplit::PARTS_SPLIT;
std::array<std::atomic<uint32_t>, SLOTS> AVERAGE_US{};
std::array<std::atomic<uint64_t>, PARTS_FROM> SLOT_KEYS{};  // 0: free

// With the queue lock held: this batch's pops so far, and how many of its
// first pops take the phases moved ahead at its start.
uint32_t BATCH_POPS = 0;
uint32_t BATCH_AHEAD = 0;
// Moved phases running or about to (each gives its count back when it ends).
std::atomic<uint32_t> MOVED_RUNNING{0};
thread_local bool MOVED_HERE = false;

#ifdef VICIOUS_DIAGNOSTICS
// For the log, with the queue lock held.
uint64_t BATCHES_ORDERED = 0, PHASES_AHEAD = 0, LATE_MOVES = 0, UNREADY_SKIPS = 0;
#endif

template <class T>
T at(uintptr_t address) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(address), sizeof v);
    return v;
}

size_t index_at(uintptr_t address) { return *reinterpret_cast<const volatile uint32_t*>(address); }

// The count a phase waits on (another thread may change it).
int32_t wait_count(uintptr_t count) {
    return std::atomic_ref<int32_t>(*reinterpret_cast<int32_t*>(count)).load(std::memory_order_acquire);
}

uint64_t now_us() {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

void average_add(size_t slot, uint32_t us) {
    const uint32_t sample = std::min<uint32_t>(us, 50'000);
    const uint32_t old = AVERAGE_US[slot].load(std::memory_order_relaxed);
    AVERAGE_US[slot].store(old == 0 ? sample : uint32_t((uint64_t(old) * 7 + sample) >> 3), std::memory_order_relaxed);
}

// A phase's time in tenths of a millisecond, measured in the open world, by
// its function (and id where one function runs several phases): what stands
// for it until it has been timed here.
uint16_t first_weight(uint32_t id, uintptr_t rva) {
    switch (rva) {
    case 0x015B'4AA0: return 230;  // phase 1, lighting
    case 0x0125'8AD0: return 100;  // phase 11, scene, water, reflections
    case 0x00F0'8D20: return 95;   // phase 76
    case 0x0111'C540: return id == 25 ? 92 : id == 24 ? 62 : 37;  // phases 25, 24, 23
    case 0x0093'CD10: return 79;   // phase 78
    case 0x00DC'0120: return 59;   // phase 69
    case 0x00FD'2D80: return 57;   // phase 67
    case 0x0047'DF60: return id == 84 ? 55 : 25;
    case 0x004A'DB60: return 41;  // phase 15, post effects
    case 0x0135'3D40: return 36;  // phase 65
    case 0x00D3'AC60: return 34;  // phase 36
    case 0x00C0'2530: return 30;  // phase 58
    case 0x0130'4DD0: return 28;  // phase 14
    case 0x011C'E190: return 25;  // phase 74
    case 0x0107'CBB0: return 24;  // phase 18
    case 0x0115'44B0: return 22;  // phase 13
    case 0x0122'D9C0: return 20;  // phase 42
    case 0x00D0'1B10: return 19;  // phase 81
    case 0x0065'7280: return 14;  // phase 21, paraboloid shadows
    default: return 0;
    }
}

// The average's slot of a phase, taken at its first run and its own from then
// on (the title has fewer than a hundred phases).
size_t slot_of(uintptr_t rva, uint32_t id) {
    const uint64_t key = uint64_t(rva) << 32 | id;
    size_t slot = size_t(((id * 0x9E37'79B9u) ^ (uint32_t(rva >> 4) * 0x85EB'CA6Bu)) * uint64_t(PARTS_FROM) >> 32);
    for (size_t tries = 0; tries < PARTS_FROM; tries++) {
        uint64_t there = SLOT_KEYS[slot].load(std::memory_order_relaxed);
        if (there == key || (there == 0 && (SLOT_KEYS[slot].compare_exchange_strong(there, key, std::memory_order_relaxed) ||
                                            there == key)))
            return slot;
        slot = slot + 1 == PARTS_FROM ? 0 : slot + 1;
    }
    return slot;
}

// A phase as the order sees it.
struct Phase {
    uintptr_t rva;  // its function, in the image
    uint32_t id;
    phasesplit::Part part;
    size_t slot;  // its moving average's

    explicit Phase(uintptr_t phase)
        : rva(at<uintptr_t>(phase + 0x08) - BASE), id(at<uint32_t>(phase + 0x1C)), part(phasesplit::part_of(phase, rva, id)) {
        const size_t split = size_t(part) - 1;  // (None wraps past them)
        slot = split < phasesplit::PARTS_SPLIT ? PARTS_FROM + split : slot_of(rva, id);
    }
    // Its moving average, else its first weight, in microseconds.
    uint32_t weight() const {
        const uint32_t average = AVERAGE_US[slot].load(std::memory_order_relaxed);
        if (average != 0) return average;
        return slot >= PARTS_FROM ? phasesplit::first_weight(part) : uint32_t(first_weight(id, rva)) * 100;
    }
};

// Whether the count `phase` waits on lets it run.
bool wait_over(uintptr_t phase) {
    const uintptr_t count = at<uintptr_t>(phase);
    return count == 0 || wait_count(count) < 0;
}

// VICIOUS_PHASE_TIMES=1 (measuring runs): when each phase of a batch ran on
// the recording threads, against the batch's first start; every TIMES_EVERY
// batches a line of how long a batch took on them, how many were busy, and
// the longest phases with where in the batch they ran, how often each was the
// last to end and how long the batch waited for it alone.
constexpr uint64_t TIMES_EVERY = 240;
struct Ran {
    size_t slot = 0;
    uint32_t id = 0;
    uintptr_t rva = 0;
    uint64_t start = 0, end = 0;
};
struct PhaseSum {
    uint32_t id = 0;
    uintptr_t rva = 0;
    uint64_t runs = 0, took = 0, start = 0, end = 0, last = 0, alone = 0;
    // Batches it was not ready at the start of, when it was seen ready, and
    // after the end of which phase (its number: times).
    uint64_t held = 0, held_to = 0;
    std::map<uint32_t, uint64_t> after;
};
// A phase not ready at its batch's start: the count it waits on, and the run
// whose end first found it ready.
struct Kept {
    size_t slot = 0;
    uintptr_t count = 0;
    uint64_t ready = 0;
    uint32_t after = 0;
};
std::mutex TIMES_LOCK;
std::vector<Ran> TIMES_BATCH;
std::vector<Kept> TIMES_KEPT;
std::map<size_t, PhaseSum> TIMES_SUMS;
uint64_t TIMES_BATCHES = 0, TIMES_SPAN = 0, TIMES_BUSY = 0;

void times_ran(size_t slot, uint32_t id, uintptr_t rva, uint64_t start, uint64_t end) {
    std::lock_guard g(TIMES_LOCK);
    TIMES_BATCH.push_back(Ran{slot, id, rva, start, end});
    for (Kept& k : TIMES_KEPT)
        if (k.ready == 0 && wait_count(k.count) < 0) {
            k.ready = end;
            k.after = id;
        }
}

void times_kept(size_t slot, uintptr_t count) {
    std::lock_guard g(TIMES_LOCK);
    TIMES_KEPT.push_back(Kept{slot, count, 0, 0});
}

// A new batch is in the ring: the one before has run.
void times_batch() {
    std::lock_guard g(TIMES_LOCK);
    if (TIMES_BATCH.size() < 8) {
        TIMES_KEPT.clear();
        return;
    }
    uint64_t first = UINT64_MAX, last = 0, before = 0;
    const Ran* final = nullptr;
    for (const Ran& r : TIMES_BATCH) {
        first = std::min(first, r.start);
        if (r.end >= last) {
            before = last;
            last = r.end;
            final = &r;
        } else {
            before = std::max(before, r.end);
        }
    }
    for (const Ran& r : TIMES_BATCH) {
        PhaseSum& sum = TIMES_SUMS[r.slot];
        sum.id = r.id;
        sum.rva = r.rva;
        sum.runs++;
        sum.took += r.end - r.start;
        sum.start += r.start - first;
        sum.end += r.end - first;
        TIMES_BUSY += r.end - r.start;
        if (&r == final) {
            sum.last++;
            sum.alone += last - before;
        }
    }
    for (const Kept& k : TIMES_KEPT) {
        PhaseSum& sum = TIMES_SUMS[k.slot];
        sum.held++;
        if (k.ready == 0) continue;
        sum.held_to += k.ready > first ? k.ready - first : 0;
        sum.after[k.after]++;
    }
    TIMES_KEPT.clear();
    TIMES_SPAN += last - first;
    TIMES_BATCH.clear();
    if (++TIMES_BATCHES % TIMES_EVERY != 0) return;
    std::vector<PhaseSum> by;
    for (const auto& [slot, sum] : TIMES_SUMS) by.push_back(sum);
    std::sort(by.begin(), by.end(), [](const PhaseSum& a, const PhaseSum& b) { return a.took > b.took; });
    const double n = double(TIMES_EVERY);
    std::string line = std::format("phase times (VICIOUS_PHASE_TIMES): {} batches, {:.1f} ms each on the recording threads, "
                                   "{:.1f} of {} busy;",
                                   TIMES_EVERY, double(TIMES_SPAN) / n / 1000.0,
                                   double(TIMES_BUSY) / double(std::max<uint64_t>(TIMES_SPAN, 1)),
                                   WORKERS);
    for (size_t i = 0; i < by.size() && i < 22; i++) {
        const PhaseSum& a = by[i];
        if (a.runs == 0) continue;
        const double runs = double(a.runs) * 1000.0;
        line += std::format(" phase {} (title+{:#x}) {:.1f} ms, {:.1f} to {:.1f}", a.id, a.rva, double(a.took) / runs,
                            double(a.start) / runs, double(a.end) / runs);
        if (a.last != 0) line += std::format(", last {} times, {:.1f} ms alone", a.last, double(a.alone) / double(a.last) / 1000.0);
        if (a.held != 0) {
            const auto most = std::max_element(a.after.begin(), a.after.end(),
                                               [](const auto& x, const auto& y) { return x.second < y.second; });
            line += std::format(", not ready at the start {} times, ready at {:.1f}", a.held, double(a.held_to) / double(a.held) / 1000.0);
            if (most != a.after.end()) line += std::format(" after phase {} ({} times)", most->first, most->second);
        }
        line += ";";
    }
    hle::log(Level::Info, TARGET, line);
    TIMES_SUMS.clear();
    TIMES_SPAN = TIMES_BUSY = 0;
}

// Chief walk alone (VICIOUS_PHASE_TIMES=1). Chief do own chores, then sit by path till all hunters home, then chores
// again. Each chore one notch: when begun, when done. 240 suns, then say it round the fire in walking order.
struct Chore {
    uint32_t id = 0;
    uintptr_t rva = 0;  // (0: sit and wait for hunters)
    uint64_t start = 0, end = 0;
};
struct ChoreSum {
    uint64_t runs = 0, took = 0, start = 0, most = 0, long_ones = 0, long_took = 0;
};
std::vector<Chore> CHORES;  // (chief only)
std::map<std::tuple<uintptr_t, uint32_t, uint32_t>, ChoreSum> CHORE_SUMS;
uint64_t CHORE_FRAMES = 0, CHORE_SPAN = 0, CHORE_BETWEEN = 0, CHORE_LAST = 0;

void chore_done(uint32_t id, uintptr_t rva, uint64_t start, uint64_t end) {
    // Sit, stand, sit: one sit.
    if (rva == 0 && !CHORES.empty() && CHORES.back().rva == 0 && start - CHORES.back().end < 300) {
        CHORES.back().end = end;
        return;
    }
    CHORES.push_back(Chore{id, rva, start, end});
}

uint64_t run_alone(uintptr_t phase) {
    const uint32_t id = at<uint32_t>(phase + 0x1C);
    const uintptr_t rva = at<uintptr_t>(phase + 0x08) - BASE;
    const uint64_t start = now_us();
    const uint64_t result = reinterpret_cast<uint64_t (*)(uintptr_t)>(BASE + 0x43C'3890)(phase);
    chore_done(id, rva, start, now_us());
    return result;
}

void chores_over() {
    if (CHORES.empty()) return;
    const uint64_t first = CHORES.front().start, last = CHORES.back().end;
    if (CHORE_LAST != 0) CHORE_BETWEEN += first - CHORE_LAST;
    CHORE_LAST = last;
    CHORE_SPAN += last - first;
    std::map<std::pair<uintptr_t, uint32_t>, uint32_t> seen;
    for (const Chore& c : CHORES) {
        ChoreSum& s = CHORE_SUMS[{c.rva, c.id, seen[{c.rva, c.id}]++}];
        const uint64_t took = c.end - c.start;
        s.runs++;
        s.took += took;
        s.start += c.start - first;
        s.most = std::max(s.most, took);
        if (took >= 4'000) s.long_ones++, s.long_took += took;
    }
    CHORES.clear();
    if (++CHORE_FRAMES % TIMES_EVERY != 0) return;
    struct Row {
        uintptr_t rva;
        uint32_t id;
        ChoreSum sum;
    };
    std::vector<Row> rows;
    uint64_t small_ones = 0, small_took = 0;
    for (const auto& [key, sum] : CHORE_SUMS) {
        if (sum.took < 100 * TIMES_EVERY) {
            small_ones++;
            small_took += sum.took;
        } else {
            rows.push_back(Row{std::get<0>(key), std::get<1>(key), sum});
        }
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.sum.start * b.sum.runs < b.sum.start * a.sum.runs; });
    const double n = double(TIMES_EVERY) * 1000.0;
    std::string line = std::format("phase times: the render thread's own way, {} frames: {:.1f} ms in its phases, {:.1f} ms between;", TIMES_EVERY,
                                   double(CHORE_SPAN) / n, double(CHORE_BETWEEN) / n);
    for (const Row& r : rows) {
        line += std::format(" at {:.1f} ", double(r.sum.start) / double(r.sum.runs) / 1000.0);
        line += r.rva == 0 ? std::string("waits") : std::format("phase {} (title+{:#x})", r.id, r.rva);
        line += std::format(" {:.2f} ms a frame, at most {:.1f}", double(r.sum.took) / n, double(r.sum.most) / 1000.0);
        if (r.sum.long_ones != 0) line += std::format(", {} of 4 ms and more", r.sum.long_ones);
        line += ";";
    }
    line += std::format(" {} smaller ones {:.2f} ms", small_ones, double(small_took) / n);
    hle::log(Level::Info, TARGET, line);
    CHORE_SUMS.clear();
    CHORE_SPAN = CHORE_BETWEEN = 0;
}

// Whether the phase of `task` is ready, and if so its weight.
std::pair<bool, uint32_t> evaluate(uintptr_t task) {
    const uintptr_t phase = at<uintptr_t>(task);
    if (phase == 0) return {true, 0};
    if (!wait_over(phase)) return {false, 0};
    const Phase p(phase);
    if (!phasesplit::may_start(p.part)) return {false, 0};
    return {true, p.weight()};
}

using One = uintptr_t (*)(uintptr_t);

void flush_held() {
    const auto set_event = reinterpret_cast<One>(BASE + SET_EVENT);
    for (size_t i = 0; i < HELD_LEN; i++) set_event(HELD[i]);
    HELD_LEN = 0;
    ORDERED = false;
}

// The ring holds 128: a push of the title's that finds it full throws its entry
// away, and the frame waits for that phase until the title's watchdog ends the
// run. Each of the three pushes takes the queue lock right before it looks, so
// the lock is given back full only after this long.
constexpr auto ROOM_MOST = std::chrono::seconds(10);

// With the queue lock held, before a push: until the ring has room, the lock
// is let go for the recording threads to pop (the held wakes first: one of
// those may be the thread to do it).
void room_in_ring(uintptr_t lock) {
    if (index_at(BASE + COUNT_AT) < RING_LEN) return;
    flush_held();
    const auto from = std::chrono::steady_clock::now();
    for (uint32_t turn = 0;
         index_at(BASE + COUNT_AT) >= RING_LEN && std::chrono::steady_clock::now() - from < ROOM_MOST; turn++) {
        reinterpret_cast<One>(BASE + UNLOCK)(lock);
        if (turn < 64)
            std::this_thread::yield();
        else
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        reinterpret_cast<One>(BASE + LOCK)(lock);
    }
    static std::atomic<uint32_t> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) < 8)
        hle::log(Level::Warn, TARGET,
                 std::format("phase order: the title's queue of render phases was full; the next phase waited {:.1f} ms "
                             "for room (the first 8 are said)",
                             std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count()));
}

// In place of the queue lock's lock at title+0x43c3c77 and title+0x43c3150,
// before a push of a phase and before the threads' last entries.
uintptr_t push_lock(uintptr_t lock) {
    const uintptr_t result = reinterpret_cast<One>(BASE + LOCK)(lock);
    room_in_ring(lock);
    return result;
}

// In place of the call of the title's SetEvent at title+0x43c407a, a
// recording thread's start event: held back until the batch is in the ring.
uintptr_t hold_wake(uintptr_t event) {
    if (ORDERED) flush_held();  // (the batch before went without its wait)
    if (!PLACED || HELD_LEN == HELD.size()) return reinterpret_cast<One>(BASE + SET_EVENT)(event);
    HELD[HELD_LEN++] = event;
    return 1;
}

// The ring of tasks, with the queue lock held: from its head, `count` of them.
struct Ring {
    uintptr_t* const tasks = reinterpret_cast<uintptr_t*>(BASE + RING);
    const size_t read = index_at(BASE + READ_AT);
    const size_t count = index_at(BASE + COUNT_AT);
    uintptr_t& operator[](size_t j) const { return tasks[(read + 1 + j) % RING_LEN]; }
};

// A batch is in the ring and no thread has it yet: its heavy phases to the
// head, longest first, lighting's first part before them.
void order_batch() {
    if (TIMES) times_batch();
    BATCH_POPS = BATCH_AHEAD = 0;
    // (MOVED_RUNNING is not cleared: a moved phase of the last batch still
    // running gives its count back when it ends.)
    const Ring ring;
    const size_t count = ring.count;
    if (count < 2 || count > 120 || (ring.read + count) % RING_LEN != index_at(BASE + WRITE_AT) % RING_LEN) return;
    struct Pick {
        uint32_t weight;
        uint32_t at;
    };
    std::array<Pick, MOST_AHEAD> picks;  // longest first, the batch's order among equals
    size_t n = 0;
    for (uint32_t j = 0; j < count; j++) {
        const uintptr_t phase = ring[j] != 0 ? at<uintptr_t>(ring[j]) : 0;
        if (phase == 0) continue;
        const bool over = wait_over(phase);
        const Phase p(phase);
        if (TIMES && !over) times_kept(p.slot, at<uintptr_t>(phase));
        const uint32_t weight = p.part == phasesplit::Part::A1                  ? UINT32_MAX
                                : over && phasesplit::may_start(p.part) ? p.weight()
                                                                                : 0;
        if (weight < HEAVY_US) continue;
        size_t k = n;
        for (; k > 0 && picks[k - 1].weight < weight; k--)
            if (k < AHEAD) picks[k] = picks[k - 1];
        if (k >= AHEAD) continue;
        picks[k] = {weight, j};
        n = std::min(n + 1, AHEAD);
    }
    if (n == 0) return;
    // The moves here count against the late moves' limit from the start.
    BATCH_AHEAD = uint32_t(n);
    MOVED_RUNNING.fetch_add(uint32_t(n), std::memory_order_acq_rel);
    std::array<uintptr_t, MOST_AHEAD> ahead;
    std::bitset<RING_LEN> moved;
    for (size_t k = 0; k < n; k++) {
        ahead[k] = ring[picks[k].at];
        moved.set(picks[k].at);
    }
    // The others close up towards the batch's end, in their order.
    for (size_t from = count, to = count; from-- > 0;)
        if (!moved[from]) ring[--to] = ring[from];
    for (size_t k = 0; k < n; k++) ring[k] = ahead[k];
#ifdef VICIOUS_DIAGNOSTICS
    BATCHES_ORDERED++;
    PHASES_AHEAD += n;
#endif
}

// In place of the queue lock's lock at title+0x43c3b41, at the batch's end
// before each recording thread's end entry: the lock, and at the first of
// them the batch put in order.
uintptr_t batch_lock(uintptr_t lock) {
    const uintptr_t result = reinterpret_cast<One>(BASE + LOCK)(lock);
    if (HELD_LEN != 0 && !ORDERED) {
        order_batch();
        ORDERED = true;
        if (!WAIT_PLACED) flush_held();
    }
    room_in_ring(lock);
    return result;
}

// In place of the render thread's wait at title+0x43c3d58: the held wakes,
// then the wait.
uintptr_t batch_wait(uintptr_t event) {
    flush_held();
    if (!TIMES) return reinterpret_cast<One>(BASE + WAIT_FOR)(event);
    const uint64_t start = now_us();
    const uintptr_t result = reinterpret_cast<One>(BASE + WAIT_FOR)(event);
    chore_done(0, 0, start, now_us());
    return result;
}

// In place of the queue lock's lock at title+0x43c42ac, before a recording
// thread pops the ring's head: the lock, then maybe a phase that became
// ready since the batch's start moved to the head.
uintptr_t late_pick(uintptr_t lock) {
    const uintptr_t result = reinterpret_cast<One>(BASE + LOCK)(lock);
    const Ring ring;
    if (!PLACED || ring.count == 0) return result;
    // This pop's place in the batch: the first ones take the phases moved
    // ahead at its start.
    const uint32_t pop = BATCH_POPS++;
    if (pop < BATCH_AHEAD) {
        MOVED_HERE = true;
        return result;
    }
    if (ring.count == 1 || ring.count > 120 || ring[0] == 0) return result;
    // (A head that is not ready would hold this thread waiting: any phase that
    // is ready goes before it, at every pop.)
    const auto [head_ready, head_weight] = evaluate(ring[0]);
    uint32_t least = 0;
    if (head_ready) {
        // The batch's first round of pops as the start left it.
        if (pop < WORKERS) return result;
        // KEEP threads always take the head as it is, one less when a phase of
        // LATE_LONGEST_US and more waits (its own end is often the batch's).
        const uint32_t moved = MOVED_RUNNING.load(std::memory_order_acquire);
        if (moved + KEEP - 1 >= WORKERS) return result;
        least = std::max(moved + KEEP >= WORKERS ? LATE_LONGEST_US : LATE_HEAVY_US, head_weight + 1);
    }
    size_t best = 0;
    // An empty slot ends the batch: nothing moves past it.
    for (size_t j = 1; j < ring.count && ring[j] != 0; j++) {
        const auto [ready, weight] = evaluate(ring[j]);
        if (!ready || weight < least) continue;
        best = j;
        least = weight + 1;
    }
    if (best == 0) return result;
    // The slots before it move one on, in their order.
    const uintptr_t task = ring[best];
    for (size_t k = best; k > 0; k--) ring[k] = ring[k - 1];
    ring[0] = task;
    MOVED_RUNNING.fetch_add(1, std::memory_order_acq_rel);
    MOVED_HERE = true;
#ifdef VICIOUS_DIAGNOSTICS
    (head_ready ? LATE_MOVES : UNREADY_SKIPS)++;
#endif
    return result;
}

// In place of the call of a recording thread's run of one task at
// title+0x43c430f: the run, timed into the phase's moving average.
uint64_t run_task(uintptr_t task, uintptr_t context, uintptr_t second, uintptr_t fourth) {
    // This recording thread, for the sampler's look at the recording threads
    // (once per thread).
    simsample::record_tick();
    const auto run = reinterpret_cast<uint64_t (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t)>(BASE + RUN_TASK);
    const auto moved_ran = [] {
        if (std::exchange(MOVED_HERE, false)) MOVED_RUNNING.fetch_sub(1, std::memory_order_acq_rel);
    };
    const uintptr_t phase = task != 0 ? at<uintptr_t>(task) : 0;
    if (phase == 0) {
        const uint64_t result = run(task, context, second, fourth);
        moved_ran();
        return result;
    }
    // (The title frees the phase with its run.)
    const Phase p(phase);
    // The split phases' parts and the phases the frame waits on
    // (phasesplit.cpp): this thread's part, its waits and priority.
    phasesplit::run_begin(p.part);
    const uint64_t start = now_us();
    const uint64_t result = run(task, context, second, fourth);
    const uint32_t took = uint32_t(std::min<uint64_t>(now_us() - start, UINT32_MAX));
    average_add(p.slot, took);
    if (TIMES) times_ran(p.slot, p.id, p.rva, start, start + took);
    moved_ran();
    phasesplit::run_end(p.part, took);
    return result;
}

}  // namespace

void install(uintptr_t base, size_t workers) {
    BASE = base;
    WORKERS = uint32_t(workers);
    AHEAD = std::min(MOST_AHEAD, WORKERS > KEEP ? size_t(WORKERS - KEEP) : 0);
    TIMES = hle::env_trimmed("VICIOUS_PHASE_TIMES").value_or("") == "1";
    const auto call = [&](const Site& site, place::Hook hook, const char* what) {
        const std::string why = place::call(base + site.rva, site.bytes, hook);
        if (!why.empty())
            hle::log(Level::Warn, TARGET, "phase order: " + place::at_text(what, site.rva) + " not placed: " + why);
        return why.empty();
    };
    // A task's run first: the pop's moves give their count back at its end.
    // Until all four are in, each only does what the title's call does.
    if (!call(RUN, &run_task, "a task's run")) {
        hle::log(Level::Warn, TARGET, "phase order: the title's order kept, no phase split");
        return;
    }
    // The two longest phases split, and the phases the frame waits on first:
    // with each run seen here.
    phasesplit::install(base);
    PLACED = call(BATCH_LOCK, &batch_lock, "the lock at a batch's end") && call(WAKE, &hold_wake, "a recording thread's wake") &&
             call(POP_LOCK, &late_pick, "a recording thread's pop");
    WAIT_PLACED = PLACED && call(BATCH_WAIT, &batch_wait, "the wait for a batch");
    call(PUSH_LOCK, &push_lock, "the lock at a phase's push");
    call(END_LOCK, &push_lock, "the lock at the threads' end");
    if (TIMES) call(ALONE, &run_alone, "a phase the render thread runs itself");
    hle::log(PLACED ? Level::Info : Level::Warn, TARGET,
             PLACED ? "phase order: the " + std::to_string(workers) +
                          " recording threads take a batch's heavy render phases first (at most " + std::to_string(AHEAD) +
                          " moved ahead; the wakes go out once the batch is in), phases ready later moved up"
                    : std::string("phase order: the title's order kept"));
}

void frame_end() {
    flush_held();
    if (TIMES) chores_over();
#ifdef VICIOUS_DIAGNOSTICS
    static uint64_t frames = 0;
    if (++frames % LINE_EVERY != 0 || !PLACED) return;
    hle::log(Level::Info, TARGET,
             std::format("phase order: {} batches reordered ({} phases moved ahead), {} moved up late, {} picked over a "
                         "head not ready, in {} frames",
                         BATCHES_ORDERED, PHASES_AHEAD, LATE_MOVES, UNREADY_SKIPS, frames));
#endif
}

}  // namespace vicious::app::phaseorder
