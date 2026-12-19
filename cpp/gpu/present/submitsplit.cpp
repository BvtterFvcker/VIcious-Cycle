// VICIOUS_SUBMIT_SPLIT=report (unset: nothing here runs but one cached load
// per hook): where in the "submit" stage of a frame (origin event to present
// begin, reflex.cpp) the time goes, whose code holds it and whether the
// title's render side is blocked or pre-empted. No change of behaviour.
// Implies the stage columns of VICIOUS_REFLEX_SLEEP=report (the new columns
// follow between_ms); the Reflex mode must be on (it is by default) for
// frames to carry numbers.
//
// Four parts, all keyed by the frame's Reflex number through a ring of 16
// like the stage stamps:
//
// - A, where: first and last draw or dispatch recorded and first and last
//   ExecuteCommandLists, against the origin event; the longest quiet stretch
//   of the render side (no list call of the layer's on any thread and no
//   ExecuteCommandLists, none in progress), where it begins and where it
//   ends against the next flip of the frame heaps. The render side's frame
//   is the one whose token the render thread last posted (frame_posted); a
//   quiet stretch counts from that post at the earliest, so the render
//   side's idle wait between frames is not one.
// - B, whose code: per recording thread, the longest single list call in
//   the layer and the longest time in the title between two calls of the
//   same open list (Reset to Close), the most per frame; and how many
//   threads were at once 3 ms or more in the title inside an open list.
// - C, blocked or pre-empted: QueryThreadCycleTime of every thread seen,
//   read once a frame at present begin, summed per class (recording,
//   render, submit, other title, layer) as ms at the TSC's rate. A thread's
//   class is what it was seen to do: post a frame's token (render), begin a
//   frame at the origin event or call ExecuteCommandLists (submit), record
//   into a list (recording), call a hooked wait or Sleep of the title's
//   (other title), start as one of the layer's frame threads (layer); the
//   highest of those it has done.
// - D, the place of a title wait: the title's WaitForSingleObject(Ex),
//   WaitForMultipleObjects, and contended EnterCriticalSection /
//   AcquireSRWLockExclusive (the hle waits module) of 1 ms or more, by
//   return address and class: a census every 5 s and at exit; per frame the
//   ms such waits took on recording and render threads while a list was
//   open (inside a packet), and the place of the longest.
//
// VICIOUS_SUBMIT_SPLIT=sample adds the sampler (namespace sampler below).
#include <windows.h>

#include <intrin.h>
#include <psapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "bridge/gpupresent.h"
#include "bridge/gpustall.h"
#include "gpu/common.h"
#include "gpu/host/sidecar.h"
#include "gpu/present/floattext.h"

// (Older SDKs name no high-resolution waitable timer; Windows 10 1803 and
// later take it.)
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace vicious::gpu::present {
namespace {

using vicious::gpu::Level;
using Clock = std::chrono::steady_clock;

constexpr std::string_view TARGET = "vicious_gpu::reflex::split";

// The stage stamps' ring (reflex.cpp RING): a frame's slot is its number
// modulo this.
constexpr size_t RING = 16;

// The CSV columns after between_ms (the frame CSV): the floats, then
// title_wait_at (the place, hex, written apart). The first 17 go before
// title_wait_at; the rest (EXTRA_HEADER) follow it, at the row's end (added
// later; older readers keep their positions).
constexpr size_t COLUMNS = 26;
// The CSV header of the columns after title_wait_at.
constexpr const char* EXTRA_HEADER =
    ",lists_closed,ecl_calls,vm_render_ms,vm_render_n,vm_rec_ms,vm_other_ms,loader_vq_calls,loader_vq_ms,layer_vq_ms";
constexpr const char* NAMES[COLUMNS] = {
    "rec_first",   "rec_last",       "ecl_first",       "ecl_last_end", "ecl_in",       "quiet",
    "quiet_at",    "quiet_to_flip",  "rec_in_layer_long", "rec_in_title_long", "rec_stalled", "rec_cpu",
    "render_cpu",  "submit_cpu",     "other_title_cpu", "layer_cpu",    "title_wait",   "lists_closed",
    "ecl_calls",   "vm_render",      "vm_render_n",     "vm_rec",       "vm_other",     "loader_vq_calls",
    "loader_vq",   "layer_vq",
};

uint8_t mode();

// Whether VICIOUS_SUBMIT_SPLIT=report or sample (report plus the render
// thread's sampler); read once.
bool on() { return mode() != 0; }

// Whether VICIOUS_SUBMIT_SPLIT=sample.
bool sampling() { return mode() == 2; }

// A quiet stretch: no event for this long.
constexpr uint64_t QUIET_MIN = 1'000'000;

uint64_t sat_add(uint64_t a, uint64_t b) { return a > UINT64_MAX - b ? UINT64_MAX : a + b; }
uint64_t sat_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

// An atomic max: the value before.
template <typename T>
T fetch_max(std::atomic<T>& a, T v) {
    T seen = a.load(std::memory_order_relaxed);
    while (seen < v && !a.compare_exchange_weak(seen, v, std::memory_order_relaxed)) {
    }
    return seen;
}

// ---- the sampler's names the rest uses (its body below)

namespace sampler {
// The sampler's period.
constexpr uint64_t PERIOD_US = 250;
// The tables' line, and at exit.
constexpr uint64_t PRINT_S = 60;
// A layer call this long is sampled (second target).
constexpr uint64_t LONG_NS = 2'000'000;
// Threads in long calls sampled per wake at most.
constexpr size_t LONG_PER_WAKE = 4;
// The highest frame whose present began (present_begin).
std::atomic<uint64_t> PRESENTED{0};
// Each frame's verdict by its ring slot: frame << 1 | late.
std::atomic<uint64_t> VERDICT[RING] = {};
std::pair<uintptr_t, uintptr_t> this_thread();
void render_thread();
void stop_and_print();
}  // namespace sampler

void at_exit();

// 0 off, 1 report, 2 sample; read once.
uint8_t mode() {
    static const uint8_t the = [] {
        std::string text = vicious::gpu::env("VICIOUS_SUBMIT_SPLIT");
        std::string_view t = text;
        while (!t.empty() && std::strchr(" \t\r\n\v\f", t.front())) t.remove_prefix(1);
        while (!t.empty() && std::strchr(" \t\r\n\v\f", t.back())) t.remove_suffix(1);
        std::string lower(t);
        for (char& c : lower)
            if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (lower.empty() || lower == "0" || lower == "off") return uint8_t(0);
        if (lower == "report" || lower == "sample") {
            vicious::gpu::log(Level::Info, TARGET,
                              "VICIOUS_SUBMIT_SPLIT=report: the submit stage split by thread and place: frame CSV columns "
                              "after between_ms (the stage columns are on with it), a 5 s INFO line for the late frames and "
                              "a census of the title's waits of 1 ms or more; no change of behaviour");
            vicious_gpu_stall_on_exit([](void*) { at_exit(); }, nullptr);
            if (lower == "sample") {
                vicious::gpu::logf(
                    Level::Info, TARGET,
                    "VICIOUS_SUBMIT_SPLIT=sample: as report, plus a sampler of the render thread (thread "
                    "vicious-split-sampler): every {} us while the render side's quiet stretch has been open {} ms or more "
                    "and the frame's present has not begun, the render thread is suspended for its instruction pointer "
                    "and resumed; the places are filed by the frame's verdict (late or normal); also recording and render "
                    "threads {} ms or more inside one layer call (up to {} a wake), by the call's kind; printed every {} s "
                    "and at exit",
                    sampler::PERIOD_US, QUIET_MIN / 1'000'000, sampler::LONG_NS / 1'000'000, sampler::LONG_PER_WAKE,
                    sampler::PRINT_S);
                return uint8_t(2);
            }
            return uint8_t(1);
        }
        vicious::gpu::logf(Level::Warn, TARGET, "VICIOUS_SUBMIT_SPLIT: {} is none of report and sample; off",
                           vicious::gpu::host::debug_str(lower));
        return uint8_t(0);
    }();
    return the;
}

// Nanoseconds in the stage stamps' time (reflex.cpp).
uint64_t now() { return vicious_gpu_reflex_now_ns(); }

// ---------------------------------------------------------------- threads

// What a thread was seen to do; a thread has the highest it has done (0 in
// Thread::cls: not yet).
enum class Class : uint8_t {
    OtherTitle = 1,
    Layer = 2,
    Recording = 3,
    Render = 4,
    Submit = 5,
};

constexpr const char* CLASS_NAMES[6] = {"-", "other title", "layer", "recording", "render", "submit"};

// The CPU columns' order (NAMES from rec_cpu): the class of each.
constexpr Class CPU_CLASSES[5] = {Class::Recording, Class::Render, Class::Submit, Class::OtherTitle, Class::Layer};

// A thread seen: a handle to read its cycles with, its class, its cycles at
// the last read; since when it is in a call of the layer's (0: not), and
// since when it is in the title with a list open (0: not). One cache line
// each: only its own thread writes the last two, at every call.
struct alignas(64) Thread {
    std::atomic<uintptr_t> handle{0};
    std::atomic<uint8_t> cls{0};
    std::atomic<uint64_t> cycles{0};
    std::atomic<uint64_t> in_call{0};
    std::atomic<uint64_t> open{0};
    // The Kind of the call in_call times.
    std::atomic<uint8_t> in_kind{0};
    // With sample: a handle with suspend and context rights, and the
    // thread's TEB (0: none).
    std::atomic<uintptr_t> target{0};
    std::atomic<uintptr_t> teb{0};
};

constexpr size_t THREADS = 256;
Thread REG[THREADS];
std::atomic<size_t> REGISTERED{0};
// Threads past THREADS: not seen.
std::atomic<uint64_t> NOT_SEEN{0};

std::span<Thread> registered() { return {REG, std::min(REGISTERED.load(std::memory_order_acquire), THREADS)}; }

// This thread's index in REG plus one (0: none yet; UINT16_MAX: none to be
// had) and its class as last raised here.
struct Me {
    uint16_t index;
    uint8_t cls;
};
thread_local Me ME{0, 0};
// The list this thread records into (0: none open) and when its last call of
// the layer on it returned.
struct Open {
    uintptr_t list;
    uint64_t last_exit;
};
thread_local Open OPEN{0, 0};
// Inside a timed list call (nested calls count once).
thread_local bool IN_REC = false;

// This thread, seen doing `cls`: registered the first time.
Thread* me(Class cls) {
    const Me known = ME;
    if (known.index == UINT16_MAX) return nullptr;
    if (known.index != 0) {
        Thread& thread = REG[known.index - 1];
        if (uint8_t(cls) > known.cls) {
            fetch_max(thread.cls, uint8_t(cls));
            ME = Me{known.index, uint8_t(cls)};
        }
        return &thread;
    }
    const size_t at = REGISTERED.fetch_add(1, std::memory_order_relaxed);
    if (at >= THREADS) {
        REGISTERED.store(THREADS, std::memory_order_relaxed);
        NOT_SEEN.fetch_add(1, std::memory_order_relaxed);
        ME = Me{UINT16_MAX, 0};
        return nullptr;
    }
    // A null handle is kept as none.
    HANDLE handle = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentThreadId());
    Thread& thread = REG[at];
    if (sampling()) {
        const auto [target, teb] = sampler::this_thread();
        thread.teb.store(teb, std::memory_order_relaxed);
        thread.target.store(target, std::memory_order_release);
    }
    thread.cls.store(uint8_t(cls), std::memory_order_relaxed);
    thread.handle.store(reinterpret_cast<uintptr_t>(handle), std::memory_order_release);
    ME = Me{uint16_t(at + 1), uint8_t(cls)};
    return &thread;
}

// The TSC's rate, from the time since the first look (none for the first
// half second): QueryThreadCycleTime counts at it.
std::optional<double> tsc_hz() {
    struct Start {
        uint64_t first;
        Clock::time_point at;
    };
    static const Start start{__rdtsc(), Clock::now()};
    const double seconds = std::chrono::duration<double>(Clock::now() - start.at).count();
    if (seconds < 0.5) return std::nullopt;
    return double(sat_sub(__rdtsc(), start.first)) / seconds;
}

// ------------------------------------------------------------- per frame

constexpr size_t REC_FIRST = 0;
constexpr size_t REC_LAST = 1;
constexpr size_t ECL_FIRST = 2;
constexpr size_t ECL_LAST_END = 3;
constexpr size_t ECL_IN = 4;
// Length in µs above bit 40, start in µs (since the stamps' base) below.
constexpr size_t QUIET = 5;
constexpr size_t IN_LAYER = 6;
constexpr size_t IN_TITLE = 7;
constexpr size_t STALLED = 8;
constexpr size_t WAIT_NS = 9;
// µs above bit 32, the place (offset in the title's image plus one) below.
constexpr size_t WAIT_TOP = 10;
// Five: cycles per class in CPU_CLASSES' order.
constexpr size_t CPU = 11;
constexpr size_t LISTS_CLOSED = 16;
constexpr size_t ECL_CALLS = 17;
// ns in the title's memory calls (vm) by the caller's class: render (and
// its calls), recording, others.
constexpr size_t VM_RENDER = 18;
constexpr size_t VM_RENDER_N = 19;
constexpr size_t VM_REC = 20;
constexpr size_t VM_OTHER = 21;
// The render thread's queries in the loader's console-instruction handler
// (loader_query): calls and ns; and ns in the other timed VirtualQuery
// sites on it (vq).
constexpr size_t LOADER_VQ_CALLS = 22;
constexpr size_t LOADER_VQ_NS = 23;
constexpr size_t LAYER_VQ_NS = 24;
constexpr size_t VALUES = 25;

using Values = std::atomic<uint64_t>[VALUES];

struct FrameSlot {
    std::atomic<uint64_t> frame{0};
    Values v = {};
};

FrameSlot FRAMES[RING];
// A slot being emptied for a newer frame.
constexpr uint64_t BUSY = UINT64_MAX;

// The values of `frame`, its slot taken (and emptied) if an older frame
// holds it; null for frame 0, a slot a newer frame holds or one being taken.
std::atomic<uint64_t>* values(uint64_t frame) {
    if (frame == 0) return nullptr;
    FrameSlot& slot = FRAMES[frame % RING];
    uint64_t held = slot.frame.load(std::memory_order_acquire);
    if (held == frame) return slot.v;
    if (held > frame) return nullptr;
    if (!slot.frame.compare_exchange_strong(held, BUSY, std::memory_order_acquire, std::memory_order_relaxed))
        return slot.frame.load(std::memory_order_acquire) == frame ? slot.v : nullptr;
    for (auto& v : slot.v) v.store(0, std::memory_order_relaxed);
    slot.frame.store(frame, std::memory_order_release);
    return slot.v;
}

// The values of `frame` if its slot has them (no taking).
std::atomic<uint64_t>* peek(uint64_t frame) {
    FrameSlot& slot = FRAMES[frame % RING];
    return frame != 0 && slot.frame.load(std::memory_order_acquire) == frame ? slot.v : nullptr;
}

void set_max(std::atomic<uint64_t>& a, uint64_t v) {
    if (a.load(std::memory_order_relaxed) < v) fetch_max(a, v);
}

// The lowest non-zero.
void set_min(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t held = a.load(std::memory_order_relaxed);
    while (held == 0 || v < held) {
        if (a.compare_exchange_weak(held, v, std::memory_order_relaxed, std::memory_order_relaxed)) return;
    }
}

// The render side's frame (the number of the token the render thread last
// posted) and when it was posted; the frame the submit thread is in.
std::atomic<uint64_t> REC_FRAME{0};
std::atomic<uint64_t> REC_START{0};
std::atomic<uint64_t> SUBMIT_FRAME{0};
// The render side's last event (any thread), and the last heap flip.
std::atomic<uint64_t> LAST_EVENT{0};
std::atomic<uint64_t> LAST_FLIP{0};

// Events this close to the last one are not stored (the quiet stretches
// asked for are of a millisecond and more).
constexpr uint64_t THROTTLE = 50'000;
// A thread "stalled" in the title with a list open.
constexpr uint64_t STALL_NS = 3'000'000;
// The title's waits counted.
constexpr uint64_t WAIT_MIN = 1'000'000;

// An event of the render side at `at` (a list call's begin or end, an
// ExecuteCommandLists begin or end, a present's begin); `own`: when the call
// this ends began. A stretch of QUIET_MIN since the last event with no call
// in progress over it is quiet.
void event(uint64_t at, std::optional<uint64_t> own) {
    const uint64_t last = LAST_EVENT.load(std::memory_order_relaxed);
    if (at < sat_add(last, THROTTLE)) return;
    const uint64_t prev = fetch_max(LAST_EVENT, at);
    if (prev == 0 || at < sat_add(prev, QUIET_MIN)) return;
    const auto covered = [&](uint64_t since) { return since != 0 && since <= prev + THROTTLE; };
    if (own && covered(*own)) return;
    for (Thread& t : registered())
        if (covered(t.in_call.load(std::memory_order_relaxed))) return;
    const uint64_t start = std::max(prev, REC_START.load(std::memory_order_relaxed));
    if (at < sat_add(start, QUIET_MIN)) return;
    const uint64_t packed =
        std::min<uint64_t>((at - start) / 1000, (1ull << 24) - 1) << 40 | ((start / 1000) & ((1ull << 40) - 1));
    if (auto* v = values(REC_FRAME.load(std::memory_order_relaxed))) set_max(v[QUIET], packed);
}

// The kinds of the layer's calls timed, for the 5 s line's longest.
enum class Kind : uint8_t {
    // A list call through the draw state (draws, dispatches, binds, tables,
    // constants, targets, indirect).
    State = 0,
    Reset = 1,
    Close = 2,
    Barrier = 3,
    // ExecuteCommandLists (the submit thread's; not in B's columns).
    Execute = 4,
    // The layer's ray-tracing answer recorded into the title's list (the
    // list's with_recording, from the builder hooks).
    Rt = 5,
};
constexpr size_t KINDS = 6;
constexpr const char* KIND_NAMES[KINDS] = {"list state/draw", "list Reset",           "list Close",
                                           "barrier",         "ExecuteCommandLists", "ray-tracing record (with_recording)"};
// The longest call of each kind since the last line, ns.
std::atomic<uint64_t> KIND_LONGEST[KINDS] = {};

Kind kind_of(uint32_t kind) { return kind <= 5 ? Kind(kind) : Kind::Rt; }

// The render thread posted the token of `frame` (reflex.cpp's frame_posted).
void frame_posted(uint64_t frame) {
    vicious_gpu_hoststall_seen(1);
    me(Class::Render);
    REC_START.store(now(), std::memory_order_relaxed);
    REC_FRAME.store(frame, std::memory_order_relaxed);
    values(frame);
    if (sampling()) sampler::render_thread();
}

// The submit thread begins `frame` at the origin event.
void submit_begin(uint64_t frame) {
    me(Class::Submit);
    SUBMIT_FRAME.store(frame, std::memory_order_relaxed);
    values(frame);
}

// The present of `frame` begins (submit thread): the render side's last
// quiet stretch ends here, and the threads' cycles are read.
void present_begin(uint64_t frame) {
    event(now(), std::nullopt);
    if (sampling()) fetch_max(sampler::PRESENTED, frame);
    const std::optional<double> hz = tsc_hz();
    uint64_t sums[5] = {};
    for (Thread& thread : registered()) {
        const uintptr_t handle = thread.handle.load(std::memory_order_acquire);
        if (handle == 0) continue;
        ULONG64 cycles = 0;
        // A thread handle of ours with query rights, kept open.
        if (QueryThreadCycleTime(reinterpret_cast<HANDLE>(handle), &cycles) == 0) continue;
        const uint64_t last = thread.cycles.exchange(cycles, std::memory_order_relaxed);
        const uint8_t cls = thread.cls.load(std::memory_order_relaxed);
        if (last == 0 || cycles < last) continue;
        for (size_t i = 0; i < 5; i++)
            if (uint8_t(CPU_CLASSES[i]) == cls) {
                sums[i] += cycles - last;
                break;
            }
    }
    if (hz)
        if (auto* v = values(frame))
            for (size_t i = 0; i < 5; i++) v[CPU + i].store(sums[i], std::memory_order_relaxed);
}

// A draw or dispatch recorded (the title lists).
void drawn() {
    if (!on()) return;
    const uint64_t at = now();
    if (auto* v = values(REC_FRAME.load(std::memory_order_relaxed))) {
        set_min(v[REC_FIRST], at);
        set_max(v[REC_LAST], at);
    }
}

// The title called the layer on the list `list`: timed until rec_end.
bool rec(const void* list, Kind kind, vicious_gpu_split_timed_t& out) {
    vicious_gpu_hoststall_seen(0);
    if (!on() || std::exchange(IN_REC, true)) return false;
    Thread* thread = me(Class::Recording);
    if (!thread) {
        IN_REC = false;
        return false;
    }
    const uint64_t at = now();
    thread->in_kind.store(uint8_t(kind), std::memory_order_relaxed);
    thread->in_call.store(at, std::memory_order_relaxed);
    thread->open.store(0, std::memory_order_relaxed);
    const Open open = OPEN;
    if (open.list == reinterpret_cast<uintptr_t>(list) && open.last_exit != 0 && kind != Kind::Reset)
        if (auto* v = values(REC_FRAME.load(std::memory_order_relaxed))) {
            const uint64_t gap = sat_sub(at, open.last_exit);
            set_max(v[IN_TITLE], gap);
            if (gap >= STALL_NS) {
                uint64_t others = 0;
                for (Thread& t : registered()) {
                    if (&t == thread) continue;
                    const uint64_t since = t.open.load(std::memory_order_relaxed);
                    if (since != 0 && sat_sub(at, since) >= STALL_NS) others++;
                }
                set_max(v[STALLED], 1 + others);
            }
        }
    event(at, std::nullopt);
    out.began = at;
    out.frame = 0;
    out.list = list;
    out.thread = thread;
    out.kind = uint32_t(kind);
    return true;
}

void rec_end(const vicious_gpu_split_timed_t& t) {
    Thread* thread = static_cast<Thread*>(t.thread);
    const Kind kind = kind_of(t.kind);
    IN_REC = false;
    const uint64_t at = now();
    thread->in_call.store(0, std::memory_order_relaxed);
    const uint64_t took = sat_sub(at, t.began);
    set_max(KIND_LONGEST[size_t(kind)], took);
    if (auto* v = values(REC_FRAME.load(std::memory_order_relaxed))) {
        set_max(v[IN_LAYER], took);
        if (kind == Kind::Close) v[LISTS_CLOSED].fetch_add(1, std::memory_order_relaxed);
    }
    event(at, t.began);
    if (kind == Kind::Close) {
        OPEN = Open{0, 0};
    } else {
        OPEN = Open{reinterpret_cast<uintptr_t>(t.list), at};
        thread->open.store(at, std::memory_order_relaxed);
    }
}

// The title's ExecuteCommandLists begins (the queue's framewaits timing).
bool execute(vicious_gpu_split_timed_t& out) {
    vicious_gpu_hoststall_seen(2);
    if (!on()) return false;
    Thread* thread = me(Class::Submit);
    if (!thread) return false;
    const uint64_t at = now();
    thread->in_kind.store(uint8_t(Kind::Execute), std::memory_order_relaxed);
    thread->in_call.store(at, std::memory_order_relaxed);
    const uint64_t frame = SUBMIT_FRAME.load(std::memory_order_relaxed);
    if (auto* v = values(frame)) set_min(v[ECL_FIRST], at);
    event(at, std::nullopt);
    out.began = at;
    out.frame = frame;
    out.list = nullptr;
    out.thread = thread;
    out.kind = uint32_t(Kind::Execute);
    return true;
}

void execute_end(const vicious_gpu_split_timed_t& t) {
    Thread* thread = static_cast<Thread*>(t.thread);
    const uint64_t at = now();
    thread->in_call.store(0, std::memory_order_relaxed);
    const uint64_t took = sat_sub(at, t.began);
    set_max(KIND_LONGEST[size_t(Kind::Execute)], took);
    if (auto* v = values(t.frame)) {
        set_max(v[ECL_LAST_END], at);
        v[ECL_IN].fetch_add(took, std::memory_order_relaxed);
        v[ECL_CALLS].fetch_add(1, std::memory_order_relaxed);
    }
    event(at, t.began);
}

// Inside a timed memory call (nested calls count once: the scattered
// mapping's runs).
thread_local bool IN_VM = false;

// The title's memory call (mapping physical pages, the write-combined heap's
// commit and decommit) begins: timed until vm_end, by the calling thread's
// class, on the render side's frame. Its start (0: not timed).
uint64_t vm_begin() {
    if (!on() || std::exchange(IN_VM, true)) return 0;
    const uint64_t began = std::max<uint64_t>(now(), 1);
    me(Class::OtherTitle);
    return began;
}

void vm_end(uint64_t began) {
    if (began == 0) return;
    IN_VM = false;
    const uint64_t took = sat_sub(now(), began);
    // The thread vm_begin saw (registered there, or none to be had).
    const Me known = ME;
    const uint8_t cls = known.index != 0 && known.index != UINT16_MAX
                            ? REG[known.index - 1].cls.load(std::memory_order_relaxed)
                            : uint8_t(0);
    if (auto* v = values(REC_FRAME.load(std::memory_order_relaxed))) {
        if (cls == uint8_t(Class::Render)) {
            v[VM_RENDER].fetch_add(took, std::memory_order_relaxed);
            v[VM_RENDER_N].fetch_add(1, std::memory_order_relaxed);
        } else if (cls == uint8_t(Class::Recording)) {
            v[VM_REC].fetch_add(took, std::memory_order_relaxed);
        } else {
            v[VM_OTHER].fetch_add(took, std::memory_order_relaxed);
        }
    }
}

// The places of VirtualQuery timed (vq): the title's XMemVirtualQuery (the
// hle xmem) and the layer's own.
enum class Vq : uint8_t {
    Title = 0,
    // The watch's is_view (its loop of queries, whole).
    WatchIsView = 1,
    WatchUncommittedEnd = 2,
    WatchAccessible = 3,
    WatchWritable = 4,
    // The host's read_sparse, the query only.
    HostReadSparse = 5,
    // The hle xmem's fault handler for reserved pages of the pool.
    XmemFault = 6,
};
constexpr size_t VQ_SITES = 7;
constexpr const char* VQ_NAMES[VQ_SITES] = {
    "XMemVirtualQuery (title)", "watch is_view",     "watch uncommitted_end", "watch accessible",
    "watch writable",           "host read_sparse", "xmem fault handler",
};
// Per site since the start: calls, ns, longest ns (any thread); calls and ns
// on the render thread.
std::atomic<uint64_t> VQ_ALL[VQ_SITES][5] = {};
// The loader's console-instruction handler's queries by why they were asked
// (LOADER_WHY): calls, ns, longest ns; on the render thread calls and ns.
std::atomic<uint64_t> LOADER_ALL[3][5] = {};
constexpr const char* LOADER_WHY[3] = {"writable region, first ask", "writable region, uses ran out",
                                       "next page readable"};
// Per registered thread (index) and why: queries (the last slot: threads not
// registered).
std::atomic<uint64_t> LOADER_BY_THREAD[THREADS + 1][3] = {};
// Queries of 0.1 ms or more whose place could not be noted (the table busy:
// the handler never waits for it).
std::atomic<uint64_t> LOADER_PLACES_BUSY{0};

// The loader's queries of 0.1 ms or more by region base: size, calls, ns,
// longest ns. At most 4,096 places.
std::mutex LOADER_PLACES_LOCK;
std::map<uint64_t, std::array<uint64_t, 4>> LOADER_PLACES;

// Whether this thread is the render thread (no registration).
bool on_render_thread() {
    const Me known = ME;
    return known.index != 0 && known.index != UINT16_MAX &&
           REG[known.index - 1].cls.load(std::memory_order_relaxed) == uint8_t(Class::Render);
}

// The loader's console-instruction handler asked Windows about memory (`why`:
// 0 a writable region not remembered, 1 one whose uses ran out, 2 the next
// page's readability), for `ns`; the answer's region. Runs in the faulting
// thread's exception handler: atomics, a thread-local, and a try-lock only.
void loader_query(uint8_t why_asked, uint64_t ns, uint64_t base, uint64_t size) {
    if (!on()) return;
    const size_t why = std::min<size_t>(why_asked, 2);
    auto& all = LOADER_ALL[why];
    all[0].fetch_add(1, std::memory_order_relaxed);
    all[1].fetch_add(ns, std::memory_order_relaxed);
    fetch_max(all[2], ns);
    const Me known = ME;
    const size_t slot = known.index != 0 && known.index != UINT16_MAX ? size_t(known.index) - 1 : THREADS;
    LOADER_BY_THREAD[slot][why].fetch_add(1, std::memory_order_relaxed);
    if (on_render_thread()) {
        all[3].fetch_add(1, std::memory_order_relaxed);
        all[4].fetch_add(ns, std::memory_order_relaxed);
        if (auto* v = values(REC_FRAME.load(std::memory_order_relaxed))) {
            v[LOADER_VQ_CALLS].fetch_add(1, std::memory_order_relaxed);
            v[LOADER_VQ_NS].fetch_add(ns, std::memory_order_relaxed);
        }
    }
    if (ns >= 100'000) {
        std::unique_lock places(LOADER_PLACES_LOCK, std::try_to_lock);
        if (places.owns_lock()) {
            const size_t n = LOADER_PLACES.size();
            if (auto p = LOADER_PLACES.find(base); p != LOADER_PLACES.end()) {
                p->second[1] += 1;
                p->second[2] += ns;
                p->second[3] = std::max(p->second[3], ns);
            } else if (n < 4096) {
                LOADER_PLACES.emplace(base, std::array<uint64_t, 4>{size, 1, ns, ns});
            }
        } else {
            LOADER_PLACES_BUSY.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

// The title's XMemVirtualQuery calls of 0.1 ms or more by (region base,
// caller): region size, calls, ns, longest ns. At most 4,096 places.
std::mutex VQ_PLACES_LOCK;
std::map<std::pair<uint64_t, uint64_t>, std::array<uint64_t, 4>> VQ_PLACES;

// An image's size from its headers (e_lfanew at 0x3c, SizeOfImage at 0x50
// into the NT headers).
uint64_t image_size(uintptr_t base) {
    uint32_t lfanew, size;
    std::memcpy(&lfanew, reinterpret_cast<const void*>(base + 0x3c), 4);
    std::memcpy(&size, reinterpret_cast<const void*>(base + lfanew + 0x50), 4);
    return size;
}

// The layer exe's range.
std::pair<uint64_t, uint64_t> ours() {
    static const std::pair<uint64_t, uint64_t> range = [] {
        // Our own exe's handle and its headers.
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        return std::pair<uint64_t, uint64_t>(base, base + image_size(base));
    }();
    return range;
}

// The first return address on this thread's stack outside the layer exe (0:
// none in 16 frames).
uint64_t first_outside_ours() {
    const auto [base, end] = ours();
    void* frames[16] = {};
    const size_t n = RtlCaptureStackBackTrace(1, 16, frames, nullptr);
    for (size_t i = 0; i < std::min<size_t>(n, 16); i++) {
        const auto f = uint64_t(reinterpret_cast<uintptr_t>(frames[i]));
        if (f != 0 && !(base <= f && f < end)) return f;
    }
    return 0;
}

std::string utf8_of(const wchar_t* text, size_t n) {
    if (n == 0) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, text, int(n), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(len > 0 ? len : 0), '\0');
    if (len > 0) WideCharToMultiByte(CP_UTF8, 0, text, int(n), out.data(), len, nullptr, nullptr);
    return out;
}

// A module's file name (no folder).
std::string module_name(HMODULE module) {
    wchar_t wide[520];
    const DWORD n = GetModuleFileNameW(module, wide, 520);
    const std::string path = utf8_of(wide, std::min<size_t>(n, 520));
    const size_t cut = path.find_last_of("\\/");
    return cut == std::string::npos ? path : path.substr(cut + 1);
}

std::string ascii_lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return text;
}

// `address` as module+0x... (title for a title image of 64 MB or more,
// vicious for the layer exe), for lines.
std::string place_name(uint64_t address) {
    if (address == 0) return "(unknown)";
    HMODULE module = nullptr;
    // A lookup by address that takes no reference.
    const bool known = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                          reinterpret_cast<LPCWSTR>(address), &module) != 0;
    if (!known || !module) return std::format("{:#x}", address);
    const auto base = uint64_t(reinterpret_cast<uintptr_t>(module));
    if (base == ours().first) return std::format("vicious+{:#x}", address - base);
    // A mapped image's headers.
    const uint64_t size = image_size(uintptr_t(base));
    const std::string name = module_name(module);
    if (ascii_lower(name).starts_with("vicious-image-") && size >= 64ull << 20)
        return std::format("title+{:#x}", address - base);
    return std::format("{}+{:#x}", name, address - base);
}

// A VirtualQuery of `site` that began at `began` ended; the region it
// answered (the title's site: base and size; else 0).
void vq_end(Vq site, uint64_t began, uint64_t base, uint64_t size) {
    const uint64_t took = sat_sub(now(), began);
    auto& all = VQ_ALL[size_t(site)];
    all[0].fetch_add(1, std::memory_order_relaxed);
    all[1].fetch_add(took, std::memory_order_relaxed);
    fetch_max(all[2], took);
    if (on_render_thread()) {
        all[3].fetch_add(1, std::memory_order_relaxed);
        all[4].fetch_add(took, std::memory_order_relaxed);
        if (auto* v = values(REC_FRAME.load(std::memory_order_relaxed)))
            v[LAYER_VQ_NS].fetch_add(took, std::memory_order_relaxed);
    }
    if (site == Vq::Title && took >= 100'000) {
        // The title's caller: the first return address outside the layer exe
        // (still in the export's frame here).
        const uint64_t caller = first_outside_ours();
        std::lock_guard one(VQ_PLACES_LOCK);
        const size_t n = VQ_PLACES.size();
        if (auto p = VQ_PLACES.find({base, caller}); p != VQ_PLACES.end()) {
            p->second[1] += 1;
            p->second[2] += took;
            p->second[3] = std::max(p->second[3], took);
        } else if (n < 4096) {
            VQ_PLACES.emplace(std::pair{base, caller}, std::array<uint64_t, 4>{size, 1, took, took});
        }
    }
}

std::string joined(const std::vector<std::string>& parts, std::string_view with) {
    std::string out;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i) out += with;
        out += parts[i];
    }
    return out;
}

std::string or_none(const std::vector<std::string>& parts) { return parts.empty() ? "none" : joined(parts, "; "); }

// The VirtualQuery line (5 s and at exit), since the start.
void vq_line(bool at_exit) {
    const auto site_text = [](const char* name, const std::atomic<uint64_t>(&a)[5]) {
        const uint64_t n = a[0].load(std::memory_order_relaxed), ns = a[1].load(std::memory_order_relaxed),
                       longest = a[2].load(std::memory_order_relaxed), rn = a[3].load(std::memory_order_relaxed),
                       rns = a[4].load(std::memory_order_relaxed);
        return std::format("{} {} calls, {:.1f} ms, longest {:.2f} ms, on the render thread {} calls {:.1f} ms", name, n,
                           double(ns) / 1e6, double(longest) / 1e6, rn, double(rns) / 1e6);
    };
    std::vector<std::string> sites;
    for (size_t i = 0; i < VQ_SITES; i++)
        if (VQ_ALL[i][0].load(std::memory_order_relaxed) != 0) sites.push_back(site_text(VQ_NAMES[i], VQ_ALL[i]));
    std::vector<std::string> loader;
    for (size_t i = 0; i < 3; i++)
        if (LOADER_ALL[i][0].load(std::memory_order_relaxed) != 0)
            loader.push_back(site_text(LOADER_WHY[i], LOADER_ALL[i]));
    if (sites.empty() && loader.empty()) return;
    std::vector<std::pair<size_t, std::array<uint64_t, 3>>> threads;
    for (size_t i = 0; i < THREADS + 1; i++) {
        std::array<uint64_t, 3> c{};
        for (size_t j = 0; j < 3; j++) c[j] = LOADER_BY_THREAD[i][j].load(std::memory_order_relaxed);
        if (c[0] != 0 || c[1] != 0 || c[2] != 0) threads.emplace_back(i, c);
    }
    std::stable_sort(threads.begin(), threads.end(), [](const auto& a, const auto& b) {
        return a.second[0] + a.second[1] + a.second[2] > b.second[0] + b.second[1] + b.second[2];
    });
    std::vector<std::string> by_thread;
    for (size_t k = 0; k < std::min<size_t>(threads.size(), 12); k++) {
        const auto& [i, c] = threads[k];
        const std::string who =
            i < THREADS ? std::format("thread {} ({})", i,
                                      CLASS_NAMES[std::min<size_t>(REG[i].cls.load(std::memory_order_relaxed), 5)])
                        : std::string("threads not seen");
        by_thread.push_back(std::format("{}: first ask {}, uses ran out {}, next page {}", who, c[0], c[1], c[2]));
    }
    std::vector<std::pair<uint64_t, std::array<uint64_t, 4>>> regions;
    {
        std::lock_guard one(LOADER_PLACES_LOCK);
        regions.assign(LOADER_PLACES.begin(), LOADER_PLACES.end());
    }
    std::stable_sort(regions.begin(), regions.end(), [](const auto& a, const auto& b) { return a.second[2] > b.second[2]; });
    std::vector<std::string> heavy;
    for (size_t k = 0; k < std::min<size_t>(regions.size(), 5); k++) {
        const auto& [base, r] = regions[k];
        heavy.push_back(std::format("region {:#x} size {:#x}: {} calls, {:.1f} ms, longest {:.2f} ms", base, r[0], r[1],
                                    double(r[2]) / 1e6, double(r[3]) / 1e6));
    }
    std::vector<std::pair<std::pair<uint64_t, uint64_t>, std::array<uint64_t, 4>>> places;
    {
        std::lock_guard one(VQ_PLACES_LOCK);
        places.assign(VQ_PLACES.begin(), VQ_PLACES.end());
    }
    std::stable_sort(places.begin(), places.end(), [](const auto& a, const auto& b) { return a.second[2] > b.second[2]; });
    std::vector<std::string> top;
    for (size_t k = 0; k < std::min<size_t>(places.size(), 5); k++) {
        const auto& [key, p] = places[k];
        top.push_back(std::format("region {:#x} size {:#x} from {}: {} calls, {:.1f} ms, longest {:.2f} ms", key.first,
                                  p[0], place_name(key.second), p[1], double(p[2]) / 1e6, double(p[3]) / 1e6));
    }
    vicious::gpu::logf(Level::Info, TARGET,
                       "Submit split{}: vicious-loader console-instruction handler's VirtualQuery since the start: {}; by "
                       "thread (asks): {}; its queries of 0.1 ms or more, heaviest 5 regions by time: {} (not noted, table "
                       "busy: {}); other VirtualQuery sites: {}; the title's XMemVirtualQuery of 0.1 ms or more, heaviest 5 "
                       "by time (region, the title's caller): {}",
                       at_exit ? " at exit" : "", or_none(loader), or_none(by_thread), or_none(heavy),
                       LOADER_PLACES_BUSY.load(std::memory_order_relaxed), or_none(sites), or_none(top));
}

// One of the layer's frame threads starts (the host's frame threads).
void layer_thread() {
    vicious_gpu_hoststall_seen(6);
    if (on()) me(Class::Layer);
}

// ----------------------------------------------------------------- waits

// The title's waits counted by place (the hle waits module).
constexpr const char* WAIT_NAMES[5] = {"WaitForSingleObject", "WaitForSingleObjectEx", "WaitForMultipleObjects",
                                       "EnterCriticalSection", "AcquireSRWLockExclusive"};

// A place of a wait: key (place plus one in bits 0-31, the wait's kind in
// 32-39, the waiting thread's class in 40-47; 0: free), since the last line:
// waits, ns, longest ns, of them with a list open on a recording or render
// thread; since the start: waits, ns, longest, with a list open.
struct Place {
    std::atomic<uint64_t> key{0};
    std::atomic<uint64_t> now[4] = {};
    std::atomic<uint64_t> all[4] = {};
};

constexpr size_t PLACES = 256;
Place PLACES_SEEN[PLACES + 1];

Place& place(uint64_t key) {
    for (size_t i = 0; i < PLACES; i++) {
        Place& p = PLACES_SEEN[i];
        uint64_t at = p.key.load(std::memory_order_relaxed);
        if (at == 0) {
            uint64_t expected = 0;
            at = p.key.compare_exchange_strong(expected, key, std::memory_order_relaxed, std::memory_order_relaxed)
                     ? key
                     : expected;
        }
        if (at == key) return p;
    }
    return PLACES_SEEN[PLACES];
}

// A thread of the title's called a hooked wait or Sleep: seen as one.
void title_thread_seen() {
    if (on()) me(Class::OtherTitle);
}

// The title waits (`kind`, from `at`: the return address's offset in its
// image, 0 below it), the wait made since `began` (steady ns). Only with on.
void title_wait_end(size_t at, uint32_t kind_number, uint64_t began) {
    const auto now_ns = uint64_t(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count());
    const uint64_t took = sat_sub(now_ns, began);
    if (took < WAIT_MIN) return;
    // The thread title_wait_begin saw.
    Thread* thread = me(Class::OtherTitle);
    const uint8_t cls = thread ? thread->cls.load(std::memory_order_relaxed) : uint8_t(0);
    const bool render_side = cls == uint8_t(Class::Recording) || cls == uint8_t(Class::Render);
    const bool in_list = render_side && OPEN.list != 0;
    // (A place 4 GB or more past the image's base is outside it.)
    const uint64_t spot = at < 0xFFFF'FFF0 ? uint64_t(at) + 1 : 1;
    const uint64_t kind = std::min<uint32_t>(kind_number, 4);
    const uint64_t key = spot | kind << 32 | uint64_t(cls) << 40;
    Place& p = place(key);
    for (auto* sums : {&p.now, &p.all}) {
        (*sums)[0].fetch_add(1, std::memory_order_relaxed);
        (*sums)[1].fetch_add(took, std::memory_order_relaxed);
        fetch_max((*sums)[2], took);
        (*sums)[3].fetch_add(in_list ? 1 : 0, std::memory_order_relaxed);
    }
    if (in_list)
        if (auto* v = values(REC_FRAME.load(std::memory_order_relaxed))) {
            v[WAIT_NS].fetch_add(took, std::memory_order_relaxed);
            set_max(v[WAIT_TOP], std::min<uint64_t>(took / 1000, UINT32_MAX) << 32 | spot);
        }
}

using Census = std::vector<std::pair<uint64_t, std::array<uint64_t, 4>>>;

// The census's entries, heaviest first, taken from `now` (emptied) or `all`.
Census census(bool all) {
    Census places;
    for (Place& p : PLACES_SEEN) {
        std::array<uint64_t, 4> sums{};
        for (size_t i = 0; i < 4; i++)
            sums[i] = all ? p.all[i].load(std::memory_order_relaxed) : p.now[i].exchange(0, std::memory_order_relaxed);
        if (sums[0] > 0) places.emplace_back(p.key.load(std::memory_order_relaxed), sums);
    }
    std::stable_sort(places.begin(), places.end(), [](const auto& a, const auto& b) { return a.second[1] > b.second[1]; });
    return places;
}

std::string describe(const Census& places, bool render_side) {
    std::vector<std::string> named;
    for (const auto& [key, sums] : places) {
        if (named.size() >= 12) break;
        const auto cls = uint8_t(key >> 40);
        if (render_side && cls != uint8_t(Class::Recording) && cls != uint8_t(Class::Render)) continue;
        const uint64_t spot = key & 0xFFFF'FFFF;
        const std::string at = spot == 0   ? std::string("further places")
                               : spot == 1 ? std::string("outside the title's image")
                                           : std::format("+{:#x}", spot - 1);
        const uint64_t kind = (key >> 32) & 0xFF;
        const uint64_t class_at = key >> 40;
        named.push_back(std::format("{} {} ({}) {} waits, {:.1f} ms, longest {:.2f}, with a list open {}", at,
                                    kind < 5 ? WAIT_NAMES[kind] : "?", class_at < 6 ? CLASS_NAMES[class_at] : "?",
                                    sums[0], double(sums[1]) / 1e6, double(sums[2]) / 1e6, sums[3]));
    }
    return named.empty() ? std::string("none") : joined(named, "; ");
}

void at_exit() {
    // First: the sampler stopped and the render thread surely running (a
    // thread left suspended may hold the allocator this summary needs).
    if (sampling()) sampler::stop_and_print();
    vq_line(true);
    const Census places = census(true);
    vicious::gpu::logf(Level::Info, TARGET,
                       "VICIOUS_SUBMIT_SPLIT: summary at exit: the title's waits of 1 ms or more by place (return "
                       "address, kind, thread class), heaviest of {} places by total ms: {}; on the render side "
                       "(recording and render threads): {}",
                       places.size(), describe(places, false), describe(places, true));
}

// ---------------------------------------------------------------- reading

// The frame `frame`'s columns (NAMES) against its origin event at `origin`
// (stage stamps' ns, 0: none) into `out`, NaN where there is nothing; and
// the place of its longest wait (offset plus one, 0: none).
uint32_t columns(uint64_t frame, uint64_t origin, float* out) {
    for (size_t i = 0; i < COLUMNS; i++) out[i] = std::numeric_limits<float>::quiet_NaN();
    std::atomic<uint64_t>* v = peek(frame);
    if (!v) return 0;
    uint64_t a[VALUES];
    for (size_t i = 0; i < VALUES; i++) a[i] = v[i].load(std::memory_order_relaxed);
    const auto ms = [](uint64_t ns) { return float(double(ns)) / 1e6f; };
    const auto since_origin = [&](uint64_t at) {
        if (at != 0 && origin != 0) return float(double(int64_t(at) - int64_t(origin))) / 1e6f;
        return std::numeric_limits<float>::quiet_NaN();
    };
    out[0] = since_origin(a[REC_FIRST]);
    out[1] = since_origin(a[REC_LAST]);
    out[2] = since_origin(a[ECL_FIRST]);
    out[3] = since_origin(a[ECL_LAST_END]);
    out[4] = ms(a[ECL_IN]);
    const uint64_t quiet = (a[QUIET] >> 40) * 1000, quiet_start = (a[QUIET] & ((1ull << 40) - 1)) * 1000;
    out[5] = ms(quiet);
    if (quiet != 0) {
        out[6] = since_origin(quiet_start);
        // The flip after the origin event is the next frame's: on a frame
        // presented after it (a late one) it is known here.
        const uint64_t flip = LAST_FLIP.load(std::memory_order_relaxed);
        if (flip > origin && origin != 0)
            out[7] = float(double(int64_t(flip) - int64_t(quiet_start + quiet))) / 1e6f;
    }
    out[8] = ms(a[IN_LAYER]);
    out[9] = ms(a[IN_TITLE]);
    out[10] = float(a[STALLED]);
    if (const std::optional<double> hz = tsc_hz()) {
        bool any = false;
        for (size_t i = 0; i < 5; i++) any = any || a[CPU + i] != 0;
        if (any)
            for (size_t i = 0; i < 5; i++) out[11 + i] = float(double(a[CPU + i]) / *hz * 1000.0);
    }
    out[16] = ms(a[WAIT_NS]);
    out[17] = float(a[LISTS_CLOSED]);
    out[18] = float(a[ECL_CALLS]);
    out[19] = ms(a[VM_RENDER]);
    out[20] = float(a[VM_RENDER_N]);
    out[21] = ms(a[VM_REC]);
    out[22] = ms(a[VM_OTHER]);
    out[23] = float(a[LOADER_VQ_CALLS]);
    out[24] = ms(a[LOADER_VQ_NS]);
    out[25] = ms(a[LAYER_VQ_NS]);
    return uint32_t(a[WAIT_TOP] & 0xFFFF'FFFF);
}

float median_of(std::vector<float> v) {
    if (v.empty()) return std::numeric_limits<float>::quiet_NaN();
    std::sort(v.begin(), v.end(), [](float a, float b) { return float_total_less(a, b); });
    return v[v.size() / 2];
}

float mean_of(const std::vector<float>& v) {
    if (v.empty()) return std::numeric_limits<float>::quiet_NaN();
    float sum = 0.0f;
    for (float x : v) sum += x;
    return sum / float(v.size());
}

// The 5 s INFO line: for the late frames, the mean of each column against
// its median over the window, and a hint of the cause; the census of the
// title's waits since the last line; the longest layer call by kind.
void line(std::span<const vicious_gpu_split_seen_t> frames) {
    std::vector<const vicious_gpu_split_seen_t*> late;
    for (const auto& f : frames)
        if (f.late_some != 0) late.push_back(&f);
    float medians[COLUMNS], means[COLUMNS];
    for (size_t i = 0; i < COLUMNS; i++) {
        std::vector<float> all, of_late;
        for (const auto& f : frames)
            if (std::isfinite(f.values[i])) all.push_back(f.values[i]);
        for (const auto* f : late)
            if (std::isfinite(f->values[i])) of_late.push_back(f->values[i]);
        medians[i] = median_of(std::move(all));
        means[i] = mean_of(of_late);
    }
    std::vector<float> excesses, late_intervals, intervals;
    for (const auto* f : late) {
        excesses.push_back(f->late);
        late_intervals.push_back(f->interval);
    }
    for (const auto& f : frames) intervals.push_back(f.interval);
    const float excess = mean_of(excesses);
    const float ratio = mean_of(late_intervals) / median_of(std::move(intervals));
    std::string held;
    for (size_t i = 0; i < COLUMNS; i++)
        held += std::format("{} {}/{}, ", NAMES[i], float_fixed(means[i], 2), float_fixed(medians[i], 2));
    // A class's CPU is up when its late mean is over what the longer interval
    // alone gives, by 5 ms (or a tenth) more.
    const auto up = [&](size_t i) {
        const float m = means[11 + i], d = medians[11 + i];
        return std::isfinite(m) && std::isfinite(d) && m > d * std::fmax(ratio, 1.0f) + std::fmax(0.1f * d, 5.0f);
    };
    std::vector<std::string> classes_up;
    for (size_t i = 0; i < 5; i++)
        if (up(i)) classes_up.emplace_back(NAMES[11 + i]);
    const bool quiet_big = means[5] - std::fmax(medians[5], 0.0f) >= 0.5f * excess;
    const bool layer_long = means[8] - medians[8] >= 0.5f * excess;
    const char* hint = late.empty()                       ? "-"
                       : up(0) || layer_long              ? "recorder busy"
                       : quiet_big && (up(3) || up(4))    ? "quiet gap, other class CPU up"
                       : quiet_big                        ? "quiet gap, all flat"
                                                          : "no quiet gap";
    std::vector<std::pair<uint32_t, uint32_t>> places;
    for (const auto* f : late) {
        if (f->wait_at == 0) continue;
        auto p = std::find_if(places.begin(), places.end(), [&](const auto& p) { return p.first == f->wait_at; });
        if (p != places.end()) p->second += 1;
        else places.emplace_back(f->wait_at, 1);
    }
    std::stable_sort(places.begin(), places.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::vector<std::string> late_places;
    for (size_t k = 0; k < std::min<size_t>(places.size(), 6); k++) {
        const auto [at, n] = places[k];
        late_places.push_back(at == 1 ? std::format("outside the title's image x{}", n)
                                      : std::format("+{:#x} x{}", at - 1, n));
    }
    std::vector<std::string> longest;
    for (size_t i = 0; i < KINDS; i++)
        longest.push_back(
            std::format("{} {:.2f}", KIND_NAMES[i], double(KIND_LONGEST[i].exchange(0, std::memory_order_relaxed)) / 1e6));
    size_t counts[6] = {};
    for (Thread& t : registered()) counts[std::min<size_t>(t.cls.load(std::memory_order_relaxed), 5)] += 1;
    size_t late_waits = 0;
    for (const auto* f : late)
        if (f->wait_at != 0) late_waits++;
    const uint64_t not_seen = NOT_SEEN.load(std::memory_order_relaxed);
    const std::string hint_text = std::string_view(hint) == "no quiet gap" ? " (slowed, or the tail after rec_last)" : "";
    vicious::gpu::logf(
        Level::Info, TARGET,
        "Submit split (VICIOUS_SUBMIT_SPLIT) over {} frames: late frames {} ({} ms on average, interval {}x the median); "
        "their mean / the 5 s median (ms; rec_stalled threads): {}hint: {}{}; classes up: {}; late frames with a wait "
        "of 1 ms or more inside a list on the render side: {} ({}); longest layer call by kind (ms): {}; threads seen: "
        "recording {}, render {}, submit {}, other title {}, layer {}{}",
        frames.size(), late.size(), float_fixed(excess, 2, true), float_fixed(ratio, 2), held, hint, hint_text,
        classes_up.empty() ? std::string("none") : joined(classes_up, ", "), late_waits,
        late_places.empty() ? std::string("-") : joined(late_places, ", "), joined(longest, ", "),
        counts[size_t(Class::Recording)], counts[size_t(Class::Render)], counts[size_t(Class::Submit)],
        counts[size_t(Class::OtherTitle)], counts[size_t(Class::Layer)],
        not_seen == 0 ? std::string() : std::format(", {} more not seen (table full)", not_seen));
    vq_line(false);
    const Census census_now = census(false);
    if (!census_now.empty())
        vicious::gpu::logf(Level::Info, TARGET,
                           "Submit split: the title's waits of 1 ms or more since the last line by place (return "
                           "address, kind, thread class), heaviest of {} by total ms: {}; on the render side: {}",
                           census_now.size(), describe(census_now, false), describe(census_now, true));
}

// The verdict of `frame`'s row (reflex.cpp's stages at the present: late
// when its interval is 12 ms or more over the running median): the sampler
// files the frame's samples by it.
void verdict(uint64_t frame, bool late) {
    if (sampling() && frame != 0)
        sampler::VERDICT[frame % RING].store(frame << 1 | (late ? 1 : 0), std::memory_order_release);
}

// ----------------------------------------------------------------- sampler

// VICIOUS_SUBMIT_SPLIT=sample: a thread (vicious-split-sampler, time
// critical) wakes every PERIOD_US on a high-resolution waitable timer and
// takes two kinds of sample:
//
// - the render thread while the render side is quiet (no layer list call on
//   any thread for 1 ms or more, none in progress, the frame's present not
//   begun); filed by the frame's verdict (late or normal) once its row is
//   made (verdict);
// - any recording or render thread 2 ms or more inside one timed layer call
//   (Thread::in_call), at most LONG_PER_WAKE a wake; filed at once by the
//   call's kind, with the thread's running share between two samples of the
//   same call (its cycle counter against the clock).
//
// A sample suspends the thread, reads its context (CONTEXT_CONTROL: Rip,
// Rsp) and copies up to SCAN stack words from Rsp up (within the thread's
// committed stack, from its TEB), and resumes it. Between suspend and
// resume: GetThreadContext, GetExitCodeThread, plain loads and atomics; no
// allocation, lock or log (the suspended thread may hold the allocator or a
// logging lock). With the thread running, the first KEEP words that fall
// inside a title image or the layer exe are kept: a leaf in a system module
// still names the title or layer function above it. Tables, module names and
// lines are made with no thread suspended.
namespace sampler {

// Render-thread samples a frame holds at most (a 64 ms stretch).
constexpr size_t PER_FRAME = 256;
// Stack words copied per sample, and kept (title or layer code).
constexpr size_t SCAN = 64;
constexpr size_t KEEP = 8;
// A wake this late (past its due time) is an overrun.
constexpr auto OVERRUN = std::chrono::milliseconds(1);
// Places printed per list.
constexpr size_t TOP = 20;

// The render thread: its id (0: none yet) and a handle with suspend, context
// and query rights.
std::atomic<uint32_t> TID{0};
std::atomic<uintptr_t> HANDLE_HELD{0};
// Frames posted by another thread than the first render thread.
std::atomic<uint64_t> MOVED{0};

// The handle of the thread the sampler holds suspended (0: none): whoever
// takes it resumes the thread, once (the sampler, or the exit).
std::atomic<uintptr_t> SUSPENDED{0};
std::atomic<bool> STOP{false};
std::atomic<bool> RUNNING{false};

// Health (must-be-zero: SUSPENDS - RESUMES, RESUME_FAILED).
std::atomic<uint64_t> SUSPENDS{0};
std::atomic<uint64_t> RESUMES{0};
std::atomic<uint64_t> SUSPEND_FAILED{0};
std::atomic<uint64_t> RESUME_FAILED{0};
std::atomic<uint64_t> CONTEXT_FAILED{0};
// Stack not read: Rsp outside the committed stack or misaligned, or the
// thread gone.
std::atomic<uint64_t> STACK_SKIPPED{0};
std::atomic<uint64_t> OVERRUNS{0};
std::atomic<uint64_t> WAKES{0};
// The longest suspend-to-resume, measured around it (µs).
std::atomic<uint64_t> LONGEST_US{0};
// Suspend-to-resume windows of 1 ms or more.
std::atomic<uint64_t> SLOW_WINDOWS{0};
// Frames whose samples lost their verdict (the ring went round) and samples
// dropped at a full frame buffer.
std::atomic<uint64_t> UNFILED{0};
std::atomic<uint64_t> FULL{0};
std::atomic<uint64_t> RESUMED_AT_EXIT{0};
// Long calls seen with no handle to sample them by.
std::atomic<uint64_t> LONG_NO_HANDLE{0};
// The wait used: 1 high-resolution timer, 2 the precise sleep.
std::atomic<uint32_t> WAIT_KIND{0};

// The calling thread's handle with suspend, context and query rights (0:
// refused) and its TEB.
std::pair<uintptr_t, uintptr_t> this_thread() {
    // A null handle is kept as none.
    HANDLE handle =
        OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, GetCurrentThreadId());
    // This thread's TEB address (NT_TIB.Self).
    const auto teb = uintptr_t(__readgsqword(0x30));
    return {reinterpret_cast<uintptr_t>(handle), teb};
}

void run(uintptr_t handle, uintptr_t teb);

// The render thread posted a frame (frame_posted): the first time, its
// handle is kept and the sampler starts.
void render_thread() {
    const uint32_t self = GetCurrentThreadId();
    uint32_t first = 0;
    if (!TID.compare_exchange_strong(first, self, std::memory_order_relaxed, std::memory_order_relaxed)) {
        if (first != self) MOVED.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    const auto [handle, teb] = this_thread();
    if (handle == 0) {
        vicious::gpu::logf(Level::Warn, TARGET,
                           "VICIOUS_SUBMIT_SPLIT=sample: the render thread could not be opened; no sampler error={}",
                           vicious::gpu::host::os_error_text(GetLastError()));
        return;
    }
    HANDLE_HELD.store(handle, std::memory_order_release);
    RUNNING.store(true, std::memory_order_release);
    try {
        std::thread([handle, teb] {
            SetThreadDescription(GetCurrentThread(), L"vicious-split-sampler");
            run(handle, teb);
            RUNNING.store(false, std::memory_order_release);
        }).detach();
        vicious::gpu::logf(Level::Info, TARGET,
                           "VICIOUS_SUBMIT_SPLIT=sample: the render thread is sampled from now on thread={}", self);
    } catch (const std::system_error& e) {
        RUNNING.store(false, std::memory_order_release);
        vicious::gpu::logf(Level::Warn, TARGET, "VICIOUS_SUBMIT_SPLIT=sample: the sampler thread could not start error={}",
                           e.what());
    }
}

// The frame of an open quiet stretch at `at` (stage stamps' ns), if any: the
// render side's frame, its present not begun, no layer list call or
// ExecuteCommandLists for QUIET_MIN and none in progress.
std::optional<uint64_t> quiet(uint64_t at) {
    const uint64_t frame = REC_FRAME.load(std::memory_order_relaxed);
    if (frame == 0 || PRESENTED.load(std::memory_order_relaxed) >= frame) return std::nullopt;
    const uint64_t start = std::max(LAST_EVENT.load(std::memory_order_relaxed), REC_START.load(std::memory_order_relaxed));
    if (start == 0 || at < sat_add(start, QUIET_MIN)) return std::nullopt;
    for (Thread& t : registered())
        if (t.in_call.load(std::memory_order_relaxed) != 0) return std::nullopt;
    return frame;
}

// Stack words copied from a suspended thread.
struct Stack {
    uint64_t words[SCAN];
    size_t n;
};

// Resumes the thread marked suspended, if any (once: the mark is taken
// first).
bool resume_marked() {
    const uintptr_t handle = SUSPENDED.exchange(0, std::memory_order_acq_rel);
    if (handle == 0) return false;
    for (int i = 0; i < 3; i++) {
        // Our handle with suspend rights; this resume matches one successful
        // suspend.
        if (ResumeThread(reinterpret_cast<HANDLE>(handle)) != DWORD(-1)) {
            RESUMES.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        RESUME_FAILED.fetch_add(1, std::memory_order_relaxed);
    }
    // The thread may stay suspended: stop sampling.
    STOP.store(true, std::memory_order_relaxed);
    return false;
}

// One sample of the thread `handle` (TEB `teb`): its Rip, and its stack
// words into `stack`. Nothing between suspend and resume allocates, locks or
// logs.
std::optional<uint64_t> sample(uintptr_t handle, uintptr_t teb, CONTEXT& context, Stack& stack) {
    stack.n = 0;
    const HANDLE thread = reinterpret_cast<HANDLE>(handle);
    const Clock::time_point before = Clock::now();
    // Our handle with suspend rights.
    if (SuspendThread(thread) == DWORD(-1)) {
        // Not suspended: never resumed for it.
        SUSPEND_FAILED.fetch_add(1, std::memory_order_relaxed);
        return std::nullopt;
    }
    SUSPENDED.store(handle, std::memory_order_release);
    SUSPENDS.fetch_add(1, std::memory_order_relaxed);
    context.ContextFlags = CONTEXT_CONTROL;
    // A suspended thread of ours with context rights; an aligned CONTEXT.
    const bool got = GetThreadContext(thread, &context) != 0;
    std::optional<uint64_t> out;
    if (got) {
        const uint64_t rip = context.Rip, rsp = context.Rsp;
        DWORD code = 0;
        // A suspended live thread's TEB and its committed stack (TEB StackBase
        // at +8, StackLimit at +0x10) are mapped.
        const bool alive = GetExitCodeThread(thread, &code) != 0 && code == STILL_ACTIVE;
        if (alive && teb != 0) {
            // The thread's TEB while it lives.
            const uint64_t base = *reinterpret_cast<const volatile uint64_t*>(teb + 8);
            const uint64_t limit = *reinterpret_cast<const volatile uint64_t*>(teb + 0x10);
            if (rsp % 8 == 0 && rsp >= limit && sat_add(rsp, 8) <= base) {
                const size_t n = std::min<size_t>(size_t((base - rsp) / 8), SCAN);
                // Within the thread's committed stack.
                const auto* words = reinterpret_cast<const volatile uint64_t*>(rsp);
                for (size_t i = 0; i < n; i++) stack.words[i] = words[i];
                stack.n = n;
            } else {
                STACK_SKIPPED.fetch_add(1, std::memory_order_relaxed);
            }
        } else {
            STACK_SKIPPED.fetch_add(1, std::memory_order_relaxed);
        }
        out = rip;
    } else {
        CONTEXT_FAILED.fetch_add(1, std::memory_order_relaxed);
    }
    resume_marked();
    const auto took = uint64_t(
        std::max<int64_t>(0, std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - before).count()));
    fetch_max(LONGEST_US, took);
    if (took >= 1000) SLOW_WINDOWS.fetch_add(1, std::memory_order_relaxed);
    return out;
}

// A sample as filed: Rip, the word at Rsp (0: not read), the first KEEP
// stack words inside a title image or the layer exe (0: none).
struct Sample {
    uint64_t rip = 0;
    uint64_t top = 0;
    uint64_t code[KEEP] = {};
};

// A frame's render-thread samples, until its verdict.
struct Buffer {
    uint64_t frame = 0;
    size_t n = 0;
    std::unique_ptr<Sample[]> samples = std::make_unique<Sample[]>(PER_FRAME);
};

// Per registered thread: the long call last sampled (its start), the
// thread's cycles and the clock then (ns).
struct Seen {
    uint64_t call = 0;
    uint64_t cycles = 0;
    uint64_t at = 0;
};

enum class ModuleKind {
    // A title image (the loader's vicious-image-* copies).
    Title,
    // The layer's own executable.
    Layer,
    // ntdll, kernel32, kernelbase, win32u.
    System,
    // Another module.
    Other,
    // Memory of no module (an allocation; e.g. the loader's stubs).
    Anonymous,
};

struct Module {
    uintptr_t base;
    uintptr_t end;
    ModuleKind kind;
    std::string name;
};

// A loaded module: its range from its headers, its file name, its kind.
Module describe_module(HMODULE module) {
    const auto base = reinterpret_cast<uintptr_t>(module);
    // A mapped image's headers (PE32+).
    const auto size = uintptr_t(image_size(base));
    std::string name = module_name(module);
    const std::string lower = ascii_lower(name);
    // Our own executable's handle.
    const auto self = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    ModuleKind kind;
    if (base == self) kind = ModuleKind::Layer;
    else if (lower.starts_with("vicious-image-")) kind = ModuleKind::Title;
    else if (lower == "ntdll.dll" || lower == "kernel32.dll" || lower == "kernelbase.dll" || lower == "win32u.dll")
        kind = ModuleKind::System;
    else kind = ModuleKind::Other;
    return Module{base, base + std::max<uintptr_t>(size, 1), kind, std::move(name)};
}

// The module holding `address` (Windows' loader list; the title's images are
// loaded by it), else the committed region holding it.
std::optional<Module> find(uintptr_t address) {
    HMODULE module = nullptr;
    // A lookup by address that takes no reference.
    const bool known = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                          reinterpret_cast<LPCWSTR>(address), &module) != 0;
    if (known && module) return describe_module(module);
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &info, sizeof info) == 0 || info.State != MEM_COMMIT)
        return std::nullopt;
    const auto base = reinterpret_cast<uintptr_t>(info.BaseAddress);
    return Module{base, base + info.RegionSize, ModuleKind::Anonymous, std::string()};
}

// A title image's or the layer exe's range.
struct Code {
    uint64_t base;
    uint64_t end;
    ModuleKind kind;
};

// The modules (and module-less regions) seen, looked up with no thread
// suspended; the title images and the layer exe apart, for the stack words.
struct Modules {
    std::vector<Module> all;
    std::vector<Code> code;

    // Adds every module the process has loaded (at the start and at each
    // line: the title's images are loaded before its render thread runs).
    void enumerate() {
        std::vector<HMODULE> handles(1024);
        DWORD needed = 0;
        // A buffer of its size in bytes.
        if (K32EnumProcessModules(GetCurrentProcess(), handles.data(), DWORD(handles.size() * sizeof(HMODULE)),
                                  &needed) == 0)
            return;
        const size_t n = std::min<size_t>(needed / sizeof(HMODULE), handles.size());
        for (size_t i = 0; i < n; i++) {
            const auto base = reinterpret_cast<uintptr_t>(handles[i]);
            if (base == 0) continue;
            if (std::any_of(all.begin(), all.end(), [&](const Module& m) { return m.base == base; })) continue;
            add(describe_module(handles[i]));
        }
    }

    void add(Module module) {
        if (module.kind == ModuleKind::Title || module.kind == ModuleKind::Layer)
            code.push_back(Code{module.base, module.end, module.kind});
        all.push_back(std::move(module));
    }

    const Module* of(uintptr_t address) {
        if (address == 0) return nullptr;
        for (const Module& m : all)
            if (m.base <= address && address < m.end) return &m;
        std::optional<Module> found = find(address);
        if (!found) return nullptr;
        add(std::move(*found));
        return &all.back();
    }

    // Whether `word` lies in a title image or the layer exe (no lookup).
    std::optional<ModuleKind> code_kind(uint64_t word) const {
        for (const Code& c : code)
            if (c.base <= word && word < c.end) return c.kind;
        return std::nullopt;
    }

    // A sample from `rip` and the stack copied with it.
    Sample filed(uint64_t rip, const Stack& stack) const {
        Sample s;
        s.rip = rip;
        s.top = stack.n > 0 ? stack.words[0] : 0;
        size_t slot = 0;
        for (size_t i = 0; i < stack.n && slot < KEEP; i++)
            if (code_kind(stack.words[i])) s.code[slot++] = stack.words[i];
        return s;
    }

    // The main title image: the largest of the title's images (the last of
    // equals).
    const Module* title() const {
        const Module* best = nullptr;
        for (const Module& m : all)
            if (m.kind == ModuleKind::Title && (!best || m.end - m.base >= best->end - best->base)) best = &m;
        return best;
    }

    std::string name(uint64_t address) {
        if (address == 0) return "(none)";
        const Module* main = title();
        const uintptr_t title_base = main ? main->base : 0;
        const bool has_title = main != nullptr;
        const Module* m = of(uintptr_t(address));
        if (!m) return std::format("other {:#x}", address);
        if (m->kind == ModuleKind::Anonymous) return std::format("anon {:#x}", address);
        std::string label;
        if (m->kind == ModuleKind::Title && has_title && m->base == title_base) label = "title";
        else if (m->kind == ModuleKind::Layer) label = "vicious";
        else label = m->name;
        return std::format("{}+{:#x}", label, uintptr_t(address) - m->base);
    }
};

struct PairHash {
    size_t operator()(const std::pair<uint64_t, uint64_t>& p) const {
        return std::hash<uint64_t>()(p.first) ^ (std::hash<uint64_t>()(p.second) * 0x9E37'79B9'7F4A'7C15ull);
    }
};

using Counts = std::unordered_map<uint64_t, uint64_t>;
using PairCounts = std::unordered_map<std::pair<uint64_t, uint64_t>, uint64_t, PairHash>;

struct Table {
    uint64_t samples = 0;
    uint64_t frames = 0;
    // Samples in ntdll, kernel32, kernelbase, win32u.
    uint64_t system = 0;
    // By Rip.
    Counts exact;
    // By Rip's 4 KiB page (all but the system modules).
    Counts pages;
    // The system-module samples by the word at Rsp (a leaf's return address;
    // 0: not read).
    Counts callers;
    // By the first stack word in a title image / in the layer exe (0: none
    // among the words kept).
    Counts first_title;
    Counts first_layer;
    // The system-module samples by (Rip, the first stack word in a title
    // image or the layer exe): each system call with the code that made it.
    PairCounts system_by_code;
};

// Long-call samples of one call kind.
struct Long {
    uint64_t samples = 0;
    // Running share between two samples of the same call: sum, count.
    double share_sum = 0.0;
    uint64_t share_n = 0;
    Counts exact;
    Counts callers;
    Counts first_title;
    Counts first_layer;
    PairCounts system_by_code;
};

struct Tables {
    Table late;
    Table normal;
    Long long_calls[KINDS];
};

// Locked only with no thread suspended (filing, lines).
std::mutex TABLES_LOCK;
Tables TABLES;

// The sampler's module cache, handed over at its end for the exit's line.
std::mutex PARKED_LOCK;
std::optional<Modules> PARKED;

// Counts a sample's first title-image and first layer-exe stack word (0:
// none).
void count_code(const Sample& s, const Modules& modules, Counts& first_title, Counts& first_layer) {
    const auto first = [&](ModuleKind want) -> uint64_t {
        for (uint64_t w : s.code)
            if (w != 0 && modules.code_kind(w) == want) return w;
        return 0;
    };
    first_title[first(ModuleKind::Title)] += 1;
    first_layer[first(ModuleKind::Layer)] += 1;
}

// Samples up to LONG_PER_WAKE recording or render threads that are LONG_NS
// or more inside one layer call, from `turn` on (round robin); the next
// turn.
size_t long_calls(uint64_t at_now, size_t turn, std::vector<Seen>& seen, CONTEXT& context, Stack& stack,
                  Modules& modules) {
    const std::span<Thread> threads = registered();
    if (threads.empty()) return 0;
    const std::optional<double> hz = tsc_hz();
    size_t taken = 0;
    size_t next = turn;
    for (size_t step = 0; step < threads.size(); step++) {
        const size_t i = (turn + step) % threads.size();
        Thread& t = threads[i];
        const uint64_t call = t.in_call.load(std::memory_order_relaxed);
        const uint8_t cls = t.cls.load(std::memory_order_relaxed);
        if (call == 0 || at_now < sat_add(call, LONG_NS) ||
            (cls != uint8_t(Class::Recording) && cls != uint8_t(Class::Render)))
            continue;
        const uintptr_t target = t.target.load(std::memory_order_acquire);
        if (target == 0) {
            LONG_NO_HANDLE.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        const uint8_t kind = t.in_kind.load(std::memory_order_relaxed);
        // The running share since this call's last sample (cycles at the TSC
        // rate against the clock); read with the thread running.
        ULONG64 cycles = 0;
        // Our handle with query rights.
        const bool read = QueryThreadCycleTime(reinterpret_cast<HANDLE>(target), &cycles) != 0;
        const uint64_t at = now();
        const Seen last = seen[i];
        std::optional<double> share;
        if (hz && read && last.call == call && at > last.at && cycles >= last.cycles)
            share = (double(cycles - last.cycles) / *hz) / (double(at - last.at) / 1e9);
        seen[i] = Seen{call, read ? uint64_t(cycles) : 0, at};
        if (const std::optional<uint64_t> rip = sample(target, t.teb.load(std::memory_order_relaxed), context, stack)) {
            // The call may have ended meanwhile: filed all the same (the place
            // shows it).
            const Sample s = modules.filed(*rip, stack);
            const Module* m = modules.of(uintptr_t(*rip));
            const bool system = m && m->kind == ModuleKind::System;
            std::lock_guard one(TABLES_LOCK);
            Long& entry = TABLES.long_calls[std::min<size_t>(kind, KINDS - 1)];
            entry.samples += 1;
            if (share) {
                entry.share_sum += std::fmin(*share, 1.0);
                entry.share_n += 1;
            }
            entry.exact[*rip] += 1;
            if (system) {
                entry.callers[s.top] += 1;
                entry.system_by_code[{*rip, s.code[0]}] += 1;
            }
            count_code(s, modules, entry.first_title, entry.first_layer);
        }
        next = i + 1;
        taken += 1;
        if (taken >= LONG_PER_WAKE) break;
    }
    return next;
}

// Files each buffered frame whose verdict has come.
void file(std::vector<Buffer>& buffers, Modules& modules) {
    for (Buffer& buffer : buffers) {
        if (buffer.n == 0) continue;
        const uint64_t held = VERDICT[buffer.frame % RING].load(std::memory_order_acquire);
        const uint64_t frame = held >> 1;
        const bool late = (held & 1) == 1;
        if (frame < buffer.frame) continue;
        if (frame > buffer.frame) {
            UNFILED.fetch_add(1, std::memory_order_relaxed);
        } else {
            std::lock_guard one(TABLES_LOCK);
            Table& table = late ? TABLES.late : TABLES.normal;
            table.frames += 1;
            for (size_t k = 0; k < buffer.n; k++) {
                const Sample& s = buffer.samples[k];
                table.samples += 1;
                table.exact[s.rip] += 1;
                const Module* m = modules.of(uintptr_t(s.rip));
                if (m && m->kind == ModuleKind::System) {
                    table.system += 1;
                    table.callers[s.top] += 1;
                    table.system_by_code[{s.rip, s.code[0]}] += 1;
                } else {
                    table.pages[s.rip & ~uint64_t(0xFFF)] += 1;
                }
                count_code(s, modules, table.first_title, table.first_layer);
            }
        }
        buffer.n = 0;
    }
}

void print(Modules& modules, bool at_exit);

void run(uintptr_t handle, uintptr_t teb) {
    // Time critical: a suspend window must not be pre-empted (above normal
    // once gave one window of 25.6 ms). The thread sleeps between wakes, so
    // it takes little.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    // An unnamed timer, no attributes.
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    WAIT_KIND.store(timer ? 1 : 2, std::memory_order_relaxed);
    std::vector<Buffer> buffers(RING);
    auto context = std::make_unique<CONTEXT>();
    std::memset(context.get(), 0, sizeof(CONTEXT));
    Stack stack{};
    std::vector<Seen> seen(THREADS);
    Modules modules;
    modules.enumerate();
    Clock::time_point next_print = Clock::now() + std::chrono::seconds(PRINT_S);
    Clock::time_point due = Clock::now();
    size_t turn = 0;
    while (!STOP.load(std::memory_order_relaxed)) {
        if (!timer) {
            vicious::gpu::precise_sleep(PERIOD_US * 1000);
        } else {
            // Relative, in 100 ns units.
            LARGE_INTEGER when;
            when.QuadPart = -int64_t(PERIOD_US * 10);
            // Our timer; no completion routine.
            SetWaitableTimer(timer, &when, 0, nullptr, nullptr, FALSE);
            WaitForSingleObject(timer, 50);
        }
        const Clock::time_point woke = Clock::now();
        WAKES.fetch_add(1, std::memory_order_relaxed);
        if (woke > due + OVERRUN) OVERRUNS.fetch_add(1, std::memory_order_relaxed);
        due = woke + std::chrono::microseconds(PERIOD_US);
        const uint64_t at = now();
        // First target: the render thread in a quiet stretch.
        if (const std::optional<uint64_t> frame = quiet(at)) {
            Buffer& buffer = buffers[*frame % RING];
            if (buffer.frame != *frame) {
                if (buffer.n != 0) UNFILED.fetch_add(1, std::memory_order_relaxed);
                buffer.frame = *frame;
                buffer.n = 0;
            }
            if (buffer.n >= PER_FRAME) {
                FULL.fetch_add(1, std::memory_order_relaxed);
            } else if (const std::optional<uint64_t> rip = sample(handle, teb, *context, stack)) {
                buffer.samples[buffer.n] = modules.filed(*rip, stack);
                buffer.n += 1;
            }
        } else {
            // Second target: threads long in one layer call.
            turn = long_calls(at, turn, seen, *context, stack, modules);
        }
        file(buffers, modules);
        if (woke >= next_print) {
            next_print = woke + std::chrono::seconds(PRINT_S);
            modules.enumerate();
            print(modules, false);
        }
    }
    if (timer) CloseHandle(timer);
    std::lock_guard one(PARKED_LOCK);
    PARKED = std::move(modules);
}

std::string percent(uint64_t n, uint64_t of) {
    return std::format("{:.1f} %", double(n) * 100.0 / double(std::max<uint64_t>(of, 1)));
}

// The heaviest TOP of `counts` as `place n (share %)` against `of`.
std::string heaviest(const Counts& counts, uint64_t of, Modules& modules) {
    std::vector<std::pair<uint64_t, uint64_t>> places(counts.begin(), counts.end());
    std::sort(places.begin(), places.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    std::vector<std::string> text;
    for (size_t k = 0; k < std::min(places.size(), TOP); k++) {
        const auto [key, n] = places[k];
        text.push_back(std::format("{} {} ({})", modules.name(key), n, percent(n, of)));
    }
    return text.empty() ? std::string("-") : joined(text, ", ");
}

// The heaviest TOP of `counts` by (system place, first code word) as `place
// <- code n (share %)` against `of`.
std::string heaviest_pairs(const PairCounts& counts, uint64_t of, Modules& modules) {
    std::vector<std::pair<std::pair<uint64_t, uint64_t>, uint64_t>> places(counts.begin(), counts.end());
    std::sort(places.begin(), places.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    std::vector<std::string> text;
    for (size_t k = 0; k < std::min(places.size(), TOP); k++) {
        const auto& [key, n] = places[k];
        text.push_back(std::format("{} <- {} {} ({})", modules.name(key.first), modules.name(key.second), n,
                                   percent(n, of)));
    }
    return text.empty() ? std::string("-") : joined(text, ", ");
}

void print(Modules& modules, bool at_exit) {
    std::lock_guard one(TABLES_LOCK);
    const Tables& tables = TABLES;
    const uint64_t suspends = SUSPENDS.load(std::memory_order_relaxed);
    const uint64_t resumes = RESUMES.load(std::memory_order_relaxed);
    std::vector<std::string> lists;
    const std::pair<const char*, const Table*> both[2] = {{"late frames", &tables.late},
                                                          {"normal frames", &tables.normal}};
    for (const auto& [what, table] : both) {
        lists.push_back(std::format(
            "render thread in quiet stretches, {}: {} samples in {} frames ({} in system modules); places: {}; pages "
            "(4 KiB, system modules apart): {}; callers of the system-module samples (word at Rsp): {}; system calls by "
            "the first title or layer stack word above them: {}; first title-image stack word: {}; first layer-exe "
            "stack word: {}",
            what, table->samples, table->frames, table->system, heaviest(table->exact, table->samples, modules),
            heaviest(table->pages, table->samples, modules), heaviest(table->callers, table->system, modules),
            heaviest_pairs(table->system_by_code, table->system, modules),
            heaviest(table->first_title, table->samples, modules),
            heaviest(table->first_layer, table->samples, modules)));
    }
    for (size_t kind = 0; kind < KINDS; kind++) {
        const Long& l = tables.long_calls[kind];
        if (l.samples == 0) continue;
        lists.push_back(std::format(
            "threads {} ms or more in one layer call, {}: {} samples, running share {} (of {} pairs); places: {}; "
            "callers of the system-module samples (word at Rsp): {}; system calls by the first title or layer stack "
            "word above them: {}; first title-image stack word: {}; first layer-exe stack word: {}",
            LONG_NS / 1'000'000, KIND_NAMES[kind], l.samples,
            l.share_n == 0 ? std::string("-") : std::format("{:.0f} %", l.share_sum * 100.0 / double(l.share_n)),
            l.share_n, heaviest(l.exact, l.samples, modules), heaviest(l.callers, l.samples, modules),
            heaviest_pairs(l.system_by_code, l.samples, modules), heaviest(l.first_title, l.samples, modules),
            heaviest(l.first_layer, l.samples, modules)));
    }
    std::vector<std::string> images;
    for (const Module& m : modules.all)
        if (m.kind == ModuleKind::Title || m.kind == ModuleKind::Layer)
            images.push_back(std::format("{} at {:#x} size {:#x}", m.name, m.base, m.end - m.base));
    uint64_t long_total = 0;
    for (const Long& l : tables.long_calls) long_total += l.samples;
    const uint32_t wait_kind = WAIT_KIND.load(std::memory_order_relaxed);
    const char* wait_name = wait_kind == 1 ? "high-resolution timer" : wait_kind == 2 ? "thread sleep" : "not started";
    vicious::gpu::logf(
        Level::Info, TARGET,
        "Submit split sampler (VICIOUS_SUBMIT_SPLIT=sample){}: render thread samples in quiet stretches: {} (late "
        "frames {}, normal {}); long-call samples {}; health: suspends {}, resumes {}, suspended without resume {} "
        "(must be 0), suspend failed {}, resume failed {} (must be 0), context failed {}, stack not read {}, overruns "
        "{} of {} wakes ({}), longest suspend-to-resume {} us, windows of 1 ms or more {}, frames unfiled {}, samples "
        "dropped at a full frame {}, frames posted by another thread {}, long calls with no handle {}, resumed at exit "
        "{}; images ('title' = the largest): {}",
        at_exit ? " at exit" : "", tables.late.samples + tables.normal.samples, tables.late.samples,
        tables.normal.samples, long_total, suspends, resumes, sat_sub(suspends, resumes),
        SUSPEND_FAILED.load(std::memory_order_relaxed), RESUME_FAILED.load(std::memory_order_relaxed),
        CONTEXT_FAILED.load(std::memory_order_relaxed), STACK_SKIPPED.load(std::memory_order_relaxed),
        OVERRUNS.load(std::memory_order_relaxed), WAKES.load(std::memory_order_relaxed), wait_name,
        LONGEST_US.load(std::memory_order_relaxed), SLOW_WINDOWS.load(std::memory_order_relaxed),
        UNFILED.load(std::memory_order_relaxed), FULL.load(std::memory_order_relaxed),
        MOVED.load(std::memory_order_relaxed), LONG_NO_HANDLE.load(std::memory_order_relaxed),
        RESUMED_AT_EXIT.load(std::memory_order_relaxed), images.empty() ? std::string("-") : joined(images, ", "));
    for (const std::string& list : lists) vicious::gpu::logf(Level::Info, TARGET, "Submit split sampler, {}", list);
}

// At exit: the sampler stopped (waited for up to half a second), a thread
// it left suspended resumed, then the tables printed.
void stop_and_print() {
    STOP.store(true, std::memory_order_relaxed);
    const Clock::time_point waited = Clock::now();
    while (RUNNING.load(std::memory_order_acquire) && Clock::now() - waited < std::chrono::milliseconds(500)) {
        _mm_pause();
        std::this_thread::yield();
    }
    if (resume_marked()) RESUMED_AT_EXIT.fetch_add(1, std::memory_order_relaxed);
    if (HANDLE_HELD.load(std::memory_order_acquire) == 0) {
        vicious::gpu::log(Level::Info, TARGET,
                          "Submit split sampler (VICIOUS_SUBMIT_SPLIT=sample) at exit: the render thread was never "
                          "seen; no samples");
        return;
    }
    Modules modules;
    {
        std::lock_guard one(PARKED_LOCK);
        if (PARKED) {
            modules = std::move(*PARKED);
            PARKED.reset();
        }
    }
    modules.enumerate();
    print(modules, true);
}

}  // namespace sampler

}  // namespace
}  // namespace vicious::gpu::present

// ---------------------------------------------------------------- the C calls

using namespace vicious::gpu::present;

extern "C" int32_t vicious_gpu_split_on(void) { return on() ? 1 : 0; }

extern "C" const char* vicious_gpu_split_extra_header(void) { return EXTRA_HEADER; }

// For VICIOUS_TEX_MAKE (texheap.cpp) and the other class readers: the
// calling thread's class as this split has seen it (1 other title, 2 layer,
// 3 recording, 4 render, 5 submit; 0: not seen, or the split is off). A
// thread-local read only; registers nothing.
extern "C" int32_t vicious_gpu_split_this_class(void) {
    const Me known = ME;
    return known.index == 0 || known.index == UINT16_MAX ? 0 : int32_t(known.cls);
}

extern "C" void vicious_gpu_split_layer_thread(void) { layer_thread(); }

extern "C" void vicious_gpu_split_drawn(void) { drawn(); }

extern "C" int32_t vicious_gpu_split_rec(const void* list, uint32_t kind, vicious_gpu_split_timed_t* out) {
    return rec(list, kind_of(kind), *out) ? 1 : 0;
}

extern "C" void vicious_gpu_split_rec_end(const vicious_gpu_split_timed_t* timed) { rec_end(*timed); }

extern "C" int32_t vicious_gpu_split_execute(vicious_gpu_split_timed_t* out) { return execute(*out) ? 1 : 0; }

extern "C" void vicious_gpu_split_execute_end(const vicious_gpu_split_timed_t* timed) { execute_end(*timed); }

extern "C" uint64_t vicious_gpu_split_vm_begin(void) { return vm_begin(); }

extern "C" void vicious_gpu_split_vm_end(uint64_t began) { vm_end(began); }

// A VirtualQuery of `site` (0 the title's, 1-4 the watch's, 5 the host's
// read_sparse, others the xmem fault handler's): its start, 0 when off.
// Does not register the thread (a layer thread stays unseen).
extern "C" uint64_t vicious_gpu_split_vq_begin(uint32_t site) {
    (void)site;
    return on() ? std::max<uint64_t>(now(), 1) : 0;
}

extern "C" void vicious_gpu_split_vq_end(uint32_t site, uint64_t began, uint64_t base, uint64_t size) {
    if (began != 0) vq_end(site <= 5 ? Vq(site) : Vq::XmemFault, began, base, size);
}

extern "C" void vicious_gpu_split_loader_query(uint8_t why, uint64_t ns, uint64_t base, uint64_t size) {
    loader_query(why, ns, base, size);
}

extern "C" void vicious_gpu_split_title_thread_seen(void) { title_thread_seen(); }

// The title's wait begins (only with the split on): the thread seen as the
// title's, the wait's start (steady ns) for vicious_gpu_split_title_wait_end.
extern "C" uint64_t vicious_gpu_split_title_wait_begin(void) {
    me(Class::OtherTitle);
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count());
}

extern "C" void vicious_gpu_split_title_wait_end(size_t at, uint32_t kind, uint64_t began) {
    title_wait_end(at, kind, began);
}

// Reflex's calls (reflex.cpp: the stage stamps, the frame numbers and the 5 s
// summary), with plain values.

extern "C" void vicious_gpu_split_columns(uint64_t frame, uint64_t origin, float* out, uint32_t* wait_at) {
    *wait_at = columns(frame, origin, out);
}

extern "C" void vicious_gpu_split_verdict(uint64_t frame, int32_t late) { verdict(frame, late != 0); }

extern "C" void vicious_gpu_split_line(const vicious_gpu_split_seen_t* frames, size_t n) {
    line(n == 0 ? std::span<const vicious_gpu_split_seen_t>() : std::span<const vicious_gpu_split_seen_t>(frames, n));
}

// The update thread flipped the frame heaps (a tick's first flip).
extern "C" void vicious_gpu_split_flipped(uint64_t at) { LAST_FLIP.store(at, std::memory_order_relaxed); }

extern "C" void vicious_gpu_split_frame_posted(uint64_t frame) { frame_posted(frame); }

extern "C" void vicious_gpu_split_submit_begin(uint64_t frame) { submit_begin(frame); }

extern "C" void vicious_gpu_split_present_begin(uint64_t frame) { present_begin(frame); }
