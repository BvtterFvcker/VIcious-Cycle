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
//   VICIOUS_PHASE_ORDER_AHEAD of them (6, never more than the threads less
//   two, so that two threads always take the rest in the title's order);
//   then the held wakes go out.
// - title+0x43c430f, a recording thread's run of one task: timed, into a
//   moving average per phase (7/8 the old, 1/8 the new; a sample counts
//   50 ms at most).
// - title+0x43c42ac, a recording thread's lock before it pops
//   (VICIOUS_PHASE_ORDER_LATE, on unless 0): past the batch's first pops, a
//   phase that became ready since the batch's start is moved to the head when
//   the head is not ready, or when it is 3 ms or more and longer than the
//   head; the others keep their order, nothing moves past an empty slot (the
//   end of a batch), and only while fewer than the threads less two run
//   such moved phases.
//
// A phase object: +0 the count it waits on (null: none; below zero: ready),
// +0x8 its function, +0x1c its id. Until a phase has been timed, a weight
// measured in the open world stands for it. The parts of the two phases
// phasesplit.cpp splits have slots and first weights of their own, and
// phase 11's second part counts as not ready until the first has started.

#include "app/phaseorder.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <optional>
#include <string>
#include <utility>

#include "app/phasesplit.h"
#include "app/simsample.h"
#include "bridge/loader.h"
#include "hle/common.h"

namespace vicious::app::phaseorder {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_phaseorder";

constexpr std::string_view BUILD = "b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93";

// The title's addresses, offsets in the image (this build only).
constexpr uintptr_t LOCK = 0x4E9'B640;      // the queue lock's lock
constexpr uintptr_t SET_EVENT = 0x5930;     // the title's SetEvent
constexpr uintptr_t RUN_TASK = 0x43C'4370;  // a recording thread's run of one task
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
constexpr Site WAKE{0x43C'407A, {0xE8, 0xB1, 0x18, 0xC4, 0xFB}};
constexpr Site POP_LOCK{0x43C'42AC, {0xE8, 0x8F, 0x73, 0xAD, 0x00}};
constexpr Site RUN{0x43C'430F, {0xE8, 0x5C, 0x00, 0x00, 0x00}};

// A batch's phases at or past this moving average are moved ahead at its
// start; a phase that became ready later, at or past the second.
constexpr uint32_t HEAVY_US = 1'200;
constexpr uint32_t LATE_HEAVY_US = 3'000;
// Frames between two lines of what was reordered.
constexpr uint64_t LINE_EVERY = 1'800;

std::atomic<uintptr_t> BASE{0};
std::atomic<size_t> WORKERS{5};
std::atomic<bool> ACTIVE{false};
// The pop's hook is placed: only then are the moves at a batch's start counted.
std::atomic<bool> LATE_ON{false};
// Moving averages by (phase id, function) when the late moves are asked for,
// else by phase id alone. Set before any hook is placed.
bool KEY_BY_FUNCTION = false;
// How many of a batch's heavy phases go ahead at its start.
size_t AHEAD = 6;

// Wakes held back, on the render thread alone.
std::array<std::atomic<uintptr_t>, 16> HELD{};
std::atomic<size_t> HELD_LEN{0};

// Moving averages in microseconds (slots 0..498 by phase and function, or
// 0..127 by id).
std::array<std::atomic<uint32_t>, 512> AVERAGE_US{};

// This batch's pops so far, and how many of its first pops take the phases
// moved ahead at its start.
std::atomic<uint32_t> BATCH_POPS{0};
std::atomic<uint32_t> BATCH_AHEAD{0};
// Moved phases running now (each gives its count back when it ends).
std::atomic<uint32_t> MOVED_RUNNING{0};
thread_local bool MOVED_HERE = false;

// For the log.
std::atomic<uint64_t> BATCHES_ORDERED{0};
std::atomic<uint64_t> PHASES_AHEAD{0};
std::atomic<uint64_t> LATE_MOVES{0};
std::atomic<uint64_t> UNREADY_SKIPS{0};
std::atomic<uint64_t> WAITING_BATCHES{0};
std::atomic<uint64_t> FRAMES{0};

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
    static const auto start = std::chrono::steady_clock::now();
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
}

void average_add(size_t slot, uint32_t us) {
    const uint32_t sample = std::min<uint32_t>(us, 50'000);
    std::atomic<uint32_t>& cell = AVERAGE_US[slot & 0x1FF];
    const uint32_t old = cell.load(std::memory_order_relaxed);
    cell.store(old == 0 ? sample : uint32_t((uint64_t(old) * 7 + sample) >> 3), std::memory_order_relaxed);
}

size_t slot_of(uintptr_t base, uintptr_t function, uint32_t id) {
    if (!KEY_BY_FUNCTION) return size_t(id) & 0x7F;
    const size_t rva = function - base;
    const size_t h = ((size_t(id) * 0x9E37'79B9ull) ^ ((rva >> 4) * 0x85EB'CA6Bull)) >> 4;
    return h % 499;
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

// A phase's moving average slot: a split phase's part, or a phase split this
// frame, has its own (phasesplit.cpp).
size_t phase_slot(uintptr_t base, uintptr_t phase) {
    const uintptr_t function = at<uintptr_t>(phase + 0x08);
    if (const std::optional<size_t> part = phasesplit::slot(phase, function - base)) return *part;
    return slot_of(base, function, at<uint32_t>(phase + 0x1C));
}

// A ready phase's weight in microseconds: its moving average, else its
// first weight.
uint32_t weight_of(uintptr_t base, uintptr_t phase) {
    const uintptr_t function = at<uintptr_t>(phase + 0x08);
    const uint32_t id = at<uint32_t>(phase + 0x1C);
    const uint32_t average = AVERAGE_US[phase_slot(base, phase)].load(std::memory_order_relaxed);
    if (average > 0) return average;
    if (const std::optional<uint32_t> part = phasesplit::first_weight(phase, function - base)) return *part;
    return uint32_t(first_weight(id, function - base)) * 100;
}

// Whether the phase is ready, and if so its weight.
std::pair<bool, uint32_t> evaluate(uintptr_t phase, uintptr_t base) {
    if (phase == 0) return {true, 0};
    const uintptr_t count = at<uintptr_t>(phase);
    if (count != 0 && wait_count(count) >= 0) return {false, 0};
    if (!phasesplit::may_start(phase)) return {false, 0};
    return {true, weight_of(base, phase)};
}

using One = uintptr_t (*)(uintptr_t);

void flush_held() {
    if (HELD_LEN.load(std::memory_order_relaxed) == 0) return;
    const size_t n = HELD_LEN.exchange(0, std::memory_order_acq_rel);
    if (n == 0) return;
    const uintptr_t base = BASE.load(std::memory_order_acquire);
    const auto set_event = reinterpret_cast<One>(base + SET_EVENT);
    for (size_t i = 0; i < std::min(n, HELD.size()); i++)
        if (const uintptr_t event = HELD[i].load(std::memory_order_acquire)) set_event(event);
}

// In place of the call of the title's SetEvent at title+0x43c407a, a
// recording thread's start event: held back until the batch is in the ring.
uintptr_t hold_wake(uintptr_t event) {
    const uintptr_t base = BASE.load(std::memory_order_relaxed);
    const auto set_event = reinterpret_cast<One>(base + SET_EVENT);
    if (!ACTIVE.load(std::memory_order_acquire)) return set_event(event);
    const size_t i = HELD_LEN.load(std::memory_order_relaxed);
    if (i >= HELD.size()) return set_event(event);
    HELD[i].store(event, std::memory_order_release);
    HELD_LEN.store(i + 1, std::memory_order_release);
    return 1;
}

// In place of the queue lock's lock at title+0x43c3b41, the start of a
// batch's end: the lock, then (while it is held and no thread is woken) the
// batch's heavy phases moved to the ring's head, then the held wakes.
uintptr_t batch_lock(uintptr_t lock) {
    const uintptr_t base = BASE.load(std::memory_order_relaxed);
    const uintptr_t result = reinterpret_cast<One>(base + LOCK)(lock);
    if (HELD_LEN.load(std::memory_order_acquire) == 0 || !ACTIVE.load(std::memory_order_acquire)) return result;
    BATCH_POPS.store(0, std::memory_order_release);
    BATCH_AHEAD.store(0, std::memory_order_release);
    // (MOVED_RUNNING is not cleared: a moved phase of the last batch still
    // running gives its count back when it ends.)

    auto* const ring = reinterpret_cast<uintptr_t*>(base + RING);
    const size_t write = index_at(base + WRITE_AT);
    const size_t read = index_at(base + READ_AT);
    const size_t count = index_at(base + COUNT_AT);
    if (count > 1 && count <= 120 && (read + count) % RING_LEN == write % RING_LEN) {
        struct Task {
            uintptr_t ptr = 0;
            uint32_t weight = 0;
            uint8_t at = 0;
        };
        std::array<Task, RING_LEN> tasks{};
        uint32_t waiting = 0, ready = 0, zero = 0, above = 0;
        for (size_t j = 0; j < count; j++) {
            const uintptr_t ptr = ring[(read + 1 + j) % RING_LEN];
            uint32_t weight = 0;
            if (ptr != 0) {
                const uintptr_t phase = at<uintptr_t>(ptr);
                if (phase != 0) {
                    const uintptr_t wait = at<uintptr_t>(phase);
                    bool counts = true;
                    if (wait != 0) {
                        waiting++;
                        const int32_t v = wait_count(wait);
                        if (v < 0) {
                            ready++;
                        } else {
                            (v == 0 ? zero : above)++;
                            counts = false;
                        }
                    }
                    if (counts && phasesplit::may_start(phase)) weight = weight_of(base, phase);
                }
            }
            tasks[j] = {ptr, weight, uint8_t(j)};
        }
        if (waiting > 0) {
            const uint64_t n = WAITING_BATCHES.fetch_add(1, std::memory_order_relaxed) + 1;
            if (n == 1 || n == 5 || n == 200 || n == 2000)
                hle::log(Level::Debug, TARGET,
                         "phase order: batch " + std::to_string(n) + ": " + std::to_string(count) + " queued, " +
                             std::to_string(waiting) + " waiting on another (" + std::to_string(ready) + " ready, " +
                             std::to_string(zero) + " at zero, " + std::to_string(above) + " above); " +
                             std::to_string(LATE_MOVES.load(std::memory_order_relaxed)) + " moved up late, " +
                             std::to_string(UNREADY_SKIPS.load(std::memory_order_relaxed)) +
                             " picked over a head not ready");
        }

        std::array<Task, RING_LEN> heavy{};
        size_t heavy_n = 0;
        for (size_t j = 0; j < count; j++)
            if (tasks[j].weight >= HEAVY_US) heavy[heavy_n++] = tasks[j];
        std::sort(heavy.begin(), heavy.begin() + heavy_n, [](const Task& a, const Task& b) {
            return a.weight != b.weight ? a.weight > b.weight : a.at < b.at;
        });
        const size_t take = std::min(heavy_n, AHEAD);
        // The moves here count against the late moves' limit from the start.
        if (LATE_ON.load(std::memory_order_acquire)) {
            BATCH_AHEAD.store(uint32_t(take), std::memory_order_release);
            MOVED_RUNNING.fetch_add(uint32_t(take), std::memory_order_acq_rel);
        }
        if (take > 0) {
            std::array<bool, RING_LEN> chosen{};
            std::array<uintptr_t, RING_LEN> out{};
            size_t n = 0;
            for (size_t j = 0; j < take; j++) {
                chosen[heavy[j].at] = true;
                out[n++] = heavy[j].ptr;
            }
            for (size_t j = 0; j < count; j++)
                if (!chosen[j]) out[n++] = tasks[j].ptr;
            for (size_t j = 0; j < count; j++) ring[(read + 1 + j) % RING_LEN] = out[j];
            BATCHES_ORDERED.fetch_add(1, std::memory_order_relaxed);
            PHASES_AHEAD.fetch_add(take, std::memory_order_relaxed);
        }
    }
    flush_held();
    return result;
}

// In place of the queue lock's lock at title+0x43c42ac, before a recording
// thread pops the ring's head: the lock, then maybe a phase that became
// ready since the batch's start moved to the head.
uintptr_t late_pick(uintptr_t lock) {
    const uintptr_t base = BASE.load(std::memory_order_relaxed);
    const uintptr_t result = reinterpret_cast<One>(base + LOCK)(lock);
    if (!ACTIVE.load(std::memory_order_acquire)) return result;

    // This pop's place in the batch: the first ones take the phases moved
    // ahead at its start.
    const uint32_t pop = BATCH_POPS.fetch_add(1, std::memory_order_acq_rel);
    if (pop < BATCH_AHEAD.load(std::memory_order_acquire)) {
        MOVED_HERE = true;
        return result;
    }
    const size_t count = index_at(base + COUNT_AT);
    if (count <= 1 || count > 120) return result;
    const size_t read = index_at(base + READ_AT);
    auto* const ring = reinterpret_cast<uintptr_t*>(base + RING);
    const size_t head = (read + 1) % RING_LEN;
    const uintptr_t head_ptr = ring[head];
    if (head_ptr == 0) return result;
    const size_t workers = WORKERS.load(std::memory_order_relaxed);
    // The batch's first round of pops as the start left it.
    if (size_t(pop) < workers) return result;
    // Two threads always take the head as it is.
    if (MOVED_RUNNING.load(std::memory_order_acquire) >= uint32_t(workers > 2 ? workers - 2 : 0)) return result;

    const auto [head_ready, head_weight] = evaluate(at<uintptr_t>(head_ptr), base);
    size_t best = 0;
    uint32_t best_weight = 0;
    for (size_t j = 1; j < count; j++) {
        const uintptr_t ptr = ring[(read + 1 + j) % RING_LEN];
        // An empty slot ends the batch: nothing moves past it.
        if (ptr == 0) break;
        const auto [ready, weight] = evaluate(at<uintptr_t>(ptr), base);
        if (ready && weight > best_weight) {
            best_weight = weight;
            best = j;
        }
    }
    if (best == 0 || (head_ready && (best_weight < LATE_HEAVY_US || best_weight <= head_weight))) return result;
    const uintptr_t best_ptr = ring[(read + 1 + best) % RING_LEN];
    // The slots before it move one on, in their order.
    for (size_t k = best; k >= 1; k--) ring[(read + 1 + k) % RING_LEN] = ring[(read + k) % RING_LEN];
    ring[head] = best_ptr;
    MOVED_RUNNING.fetch_add(1, std::memory_order_acq_rel);
    MOVED_HERE = true;
    (head_ready ? LATE_MOVES : UNREADY_SKIPS).fetch_add(1, std::memory_order_relaxed);
    return result;
}

// In place of the call of a recording thread's run of one task at
// title+0x43c430f: the run, timed into the phase's moving average.
uint64_t run_task(uintptr_t task, uintptr_t context, uintptr_t second, uintptr_t fourth) {
    // This recording thread, for the sampler's look at the recording threads
    // (once per thread).
    simsample::record_tick();
    const uintptr_t base = BASE.load(std::memory_order_relaxed);
    std::optional<size_t> slot;
    const uintptr_t phase = task != 0 ? at<uintptr_t>(task) : 0;
    if (phase != 0) slot = phase_slot(base, phase);
    // The split phases' parts and the phases the frame waits on
    // (phasesplit.cpp): this thread's part, its waits and priority.
    const phasesplit::Run split = phasesplit::run_begin(phase);
    const uint64_t start = slot ? now_us() : 0;
    const uint64_t result =
        reinterpret_cast<uint64_t (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t)>(base + RUN_TASK)(task, context,
                                                                                                      second, fourth);
    const uint32_t took = slot ? uint32_t(std::min<uint64_t>(now_us() - start, UINT32_MAX)) : 0;
    if (slot) average_add(*slot, took);
    phasesplit::run_end(split, took);
    if (std::exchange(MOVED_HERE, false)) {
        uint32_t v = MOVED_RUNNING.load(std::memory_order_acquire);
        while (v > 0 && !MOVED_RUNNING.compare_exchange_weak(v, v - 1, std::memory_order_acq_rel)) {
        }
    }
    return result;
}

std::optional<size_t> ahead_asked(size_t most) {
    const std::optional<std::string> text = hle::env_trimmed("VICIOUS_PHASE_ORDER_AHEAD");
    if (!text || text->empty()) return std::min<size_t>(6, most);
    size_t n = 0;
    for (const char c : *text) {
        if (c < '0' || c > '9' || n > 1000) return std::nullopt;
        n = n * 10 + size_t(c - '0');
    }
    return std::min(n, most);
}

}  // namespace

void install(std::string_view blake3_hex, uintptr_t base, size_t workers) {
    if (const auto v = hle::env_trimmed("VICIOUS_PHASE_ORDER"); v && *v == "0") {
        hle::log(Level::Info, TARGET,
                 "phase order: off (VICIOUS_PHASE_ORDER=0): the recording threads take the render phases in the "
                 "title's order");
        return;
    }
    if (blake3_hex != BUILD) {
        hle::log(Level::Info, TARGET, "phase order: not known for this build; the title's order kept");
        return;
    }
    const size_t most = workers > 2 ? workers - 2 : 0;
    const std::optional<size_t> ahead = ahead_asked(most);
    if (!ahead) {
        hle::log(Level::Warn, TARGET,
                 "phase order: VICIOUS_PHASE_ORDER_AHEAD is not a count; " + std::to_string(std::min<size_t>(6, most)) +
                     " used");
    }
    AHEAD = ahead.value_or(std::min<size_t>(6, most));
    const auto late_switch = hle::env_trimmed("VICIOUS_PHASE_ORDER_LATE");
    const bool late = !(late_switch && *late_switch == "0");
    KEY_BY_FUNCTION = late;
    BASE.store(base, std::memory_order_release);
    WORKERS.store(workers, std::memory_order_release);

    const auto place = [&](const Site& site, uintptr_t hook, const char* what) {
        uintptr_t value = 0;
        const int32_t code = vicious_loader_call_site(base + site.rva, site.bytes, hook, &value);
        if (code == 0) return true;
        hle::log(Level::Warn, TARGET,
                 std::string("phase order: ") + what + " at title+" + hex(site.rva) +
                     " not placed: " + hle::detour_error_text(code, value));
        return false;
    };
    // The batch's lock first: until the wakes are held too it only locks.
    if (!place(BATCH_LOCK, reinterpret_cast<uintptr_t>(&batch_lock), "the lock at a batch's end") ||
        !place(WAKE, reinterpret_cast<uintptr_t>(&hold_wake), "a recording thread's wake")) {
        hle::log(Level::Warn, TARGET, "phase order: the title's order kept");
        return;
    }
    const bool timed = place(RUN, reinterpret_cast<uintptr_t>(&run_task), "a task's run");
    // The pop's moves give their count back at the run's end: only with it.
    const bool late_placed =
        late && timed && place(POP_LOCK, reinterpret_cast<uintptr_t>(&late_pick), "a recording thread's pop");
    LATE_ON.store(late_placed, std::memory_order_release);
    ACTIVE.store(true, std::memory_order_release);
    // The two longest phases split, and the phases the frame waits on first:
    // with each run seen here.
    if (timed)
        phasesplit::install(base);
    else
        hle::log(Level::Warn, TARGET, "phase split: not placed (a task's run is not seen)");
    hle::log(Level::Info, TARGET,
             "phase order: the " + std::to_string(workers) +
                 " recording threads take a batch's heavy render phases first (at most " + std::to_string(AHEAD) +
                 " moved ahead, VICIOUS_PHASE_ORDER_AHEAD; the wakes go out once the batch is in), timed " +
                 (timed ? "yes" : "no (first weights only)") + ", phases ready later moved up " +
                 (late_placed ? "yes" : late ? "no (not placed)" : "no (VICIOUS_PHASE_ORDER_LATE=0)") +
                 " (VICIOUS_PHASE_ORDER=0 keeps the title's order)");
}

void frame_end() {
    if (!ACTIVE.load(std::memory_order_acquire)) return;
    flush_held();
    const uint64_t frame = FRAMES.fetch_add(1, std::memory_order_relaxed) + 1;
    if (frame % LINE_EVERY != 0) return;
    hle::log(Level::Info, TARGET,
             "phase order: " + std::to_string(BATCHES_ORDERED.load(std::memory_order_relaxed)) +
                 " batches reordered (" + std::to_string(PHASES_AHEAD.load(std::memory_order_relaxed)) +
                 " phases moved ahead), " + std::to_string(LATE_MOVES.load(std::memory_order_relaxed)) +
                 " moved up late, " + std::to_string(UNREADY_SKIPS.load(std::memory_order_relaxed)) +
                 " picked over a head not ready, in " + std::to_string(frame) + " frames");
}

}  // namespace vicious::app::phaseorder
