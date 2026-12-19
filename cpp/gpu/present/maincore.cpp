// A core of the host's own for the title's update thread, the thread that
// runs the game tick (vicious_gpu_reflex_tick_begin): VICIOUS_MAIN_CORE, off
// unless asked.
//
// In heavy scenes the game tick is the frame's bound, the update thread busy
// for most of a hardware thread. On a host with two hardware threads a core
// the scheduler then puts another busy thread beside it most of the time,
// and a thread that shares its core runs slower than one alone. With CPU
// sets (soft: the scheduler keeps to them, the system's own threads may
// still run there) the update thread is given every hardware thread of one
// core, and the process's default sets (every other thread of the process:
// the title's, ours, the driver's) are all the others. The update thread is
// the one that ran 120 ticks in a row; another thread that does so later
// takes the core over.
//
// - VICIOUS_MAIN_CORE=1: the host's last core (the first is where the
//   system's deferred work mostly runs); VICIOUS_MAIN_CORE=<n>, from 2: the
//   host's core n (counted from 1).
// - VICIOUS_MAIN_CORE_AB=<seconds> (10 to 600): the reservation is made and
//   let go by turns, that long each, from the first, so that one run compares
//   the two over the same play. Each turn is logged ("main core: on" /
//   "off").
//
// A host with one hardware thread a core, or with fewer than four cores,
// gets nothing; so does a failing call, said once.
//
// Whether the switch is on or not, a line a minute says how busy the process
// kept the host's hardware threads and how busy the update thread was: the
// numbers that tell whether the tick is the frame's bound.

#include "gpu/present/maincore.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "gpu/common.h"

namespace vicious::gpu::present {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::maincore";

// Ticks in a row from one thread before it is taken for the update thread.
constexpr uint32_t TAKE_AFTER = 120;

using Clock = std::chrono::steady_clock;

struct Set {
    ULONG id = 0;
    uint8_t logical = 0;
    uint8_t core = 0;
};

// The core's CPU set ids and all the others'.
struct Plan {
    std::vector<ULONG> core;
    std::vector<ULONG> rest;
    // The core's logical processors, for the log.
    std::vector<uint8_t> logical;
    std::optional<std::chrono::seconds> every;
};

struct State {
    std::optional<Plan> plan;
    // The thread that ticks, and its ticks in a row.
    DWORD candidate = 0;
    uint32_t run = 0;
    // The thread holding the core (its id and a handle), if any.
    DWORD holder_id = 0;
    HANDLE holder = nullptr;
    // Whether the reservation is in effect now.
    bool on = false;
    // When the current turn began (VICIOUS_MAIN_CORE_AB).
    std::optional<Clock::time_point> turn;
    uint32_t turns = 0;
    bool failed = false;
};

std::mutex LOCK;
std::optional<State> STATE;
std::atomic<bool> OFF{false};

// The CPU line: when it is next due, and the times at the last one.
std::atomic<int64_t> CPU_DUE{0};
std::mutex CPU_LOCK;
struct CpuMark {
    Clock::time_point at;
    uint64_t process = 0;  // 100 ns units, kernel + user
    uint64_t thread = 0;
    DWORD thread_id = 0;
    bool set = false;
};
CpuMark CPU_MARK;

std::string trimmed(std::string v) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!v.empty() && space(v.back())) v.pop_back();
    size_t first = 0;
    while (first < v.size() && space(v[first])) first++;
    return v.substr(first);
}

std::optional<uint64_t> number(const std::string& v) {
    if (v.empty() || v.size() > 9) return std::nullopt;
    uint64_t n = 0;
    for (const char c : v) {
        if (c < '0' || c > '9') return std::nullopt;
        n = n * 10 + uint64_t(c - '0');
    }
    return n;
}

// The switch: none when off, else the core asked (0: the last).
std::optional<size_t> asked() {
    const std::string v = trimmed(env("VICIOUS_MAIN_CORE"));
    if (v.empty() || v == "0") return std::nullopt;
    if (v == "1") return size_t(0);
    if (const std::optional<uint64_t> n = number(v); n && *n >= 2) return size_t(*n);
    log(Level::Warn, TARGET, "VICIOUS_MAIN_CORE: 1, or a core number from 2; this value is ignored");
    return std::nullopt;
}

// The host's CPU sets in processor group 0.
std::vector<Set> cpu_sets() {
    ULONG length = 0;
    GetSystemCpuSetInformation(nullptr, 0, &length, GetCurrentProcess(), 0);
    if (length == 0) return {};
    std::vector<uint8_t> buffer(length);
    if (!GetSystemCpuSetInformation(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buffer.data()), length, &length,
                                    GetCurrentProcess(), 0))
        return {};
    std::vector<Set> out;
    // SYSTEM_CPU_SET_INFORMATION: Size, Type, then for a CPU set (type 0)
    // Id at 8, Group at 12, LogicalProcessorIndex at 14, CoreIndex at 15.
    for (size_t at = 0; at + 16 <= length;) {
        uint32_t size = 0, kind = 0;
        std::memcpy(&size, buffer.data() + at, 4);
        std::memcpy(&kind, buffer.data() + at + 4, 4);
        if (size < 16) break;
        if (kind == 0) {
            uint32_t id = 0;
            uint16_t group = 0;
            std::memcpy(&id, buffer.data() + at + 8, 4);
            std::memcpy(&group, buffer.data() + at + 12, 2);
            if (group == 0) out.push_back({id, buffer[at + 14], buffer[at + 15]});
        }
        at += size;
    }
    return out;
}

// The core to keep and every other set, or why there is none.
std::optional<Plan> pick(size_t which, std::string& why) {
    const std::vector<Set> sets = cpu_sets();
    std::vector<uint8_t> cores;
    for (const Set& s : sets) cores.push_back(s.core);
    std::sort(cores.begin(), cores.end());
    cores.erase(std::unique(cores.begin(), cores.end()), cores.end());
    if (cores.size() < 4) {
        why = std::to_string(cores.size()) + " cores";
        return std::nullopt;
    }
    if (sets.size() < cores.size() * 2) {
        why = "one hardware thread a core";
        return std::nullopt;
    }
    uint8_t core = cores.back();
    if (which != 0) {
        if (which > cores.size()) {
            why = "no core " + std::to_string(which) + " of " + std::to_string(cores.size());
            return std::nullopt;
        }
        core = cores[which - 1];
    }
    Plan plan;
    if (const std::optional<uint64_t> s = number(trimmed(env("VICIOUS_MAIN_CORE_AB"))))
        plan.every = std::chrono::seconds(std::clamp<uint64_t>(*s, 10, 600));
    for (const Set& s : sets) {
        if (s.core == core) {
            plan.core.push_back(s.id);
            plan.logical.push_back(s.logical);
        } else {
            plan.rest.push_back(s.id);
        }
    }
    return plan;
}

// Puts the reservation in effect (`on`) or lets it go; false on a failing call.
bool apply(const Plan& plan, HANDLE holder, bool on) {
    const BOOL process = on ? SetProcessDefaultCpuSets(GetCurrentProcess(), plan.rest.data(), ULONG(plan.rest.size()))
                            : SetProcessDefaultCpuSets(GetCurrentProcess(), nullptr, 0);
    const BOOL thread = on ? SetThreadSelectedCpuSets(holder, plan.core.data(), ULONG(plan.core.size()))
                           : SetThreadSelectedCpuSets(holder, nullptr, 0);
    return process && thread;
}

std::string logical_list(const std::vector<uint8_t>& logical) {
    std::string out = "[";
    for (size_t i = 0; i < logical.size(); i++) out += (i ? ", " : "") + std::to_string(logical[i]);
    return out + "]";
}

uint64_t filetime(const FILETIME& f) { return (uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime; }

// Once a minute, on the update thread: the process's CPU time and the update
// thread's since the last line, against the time that passed.
void cpu_line() {
    const Clock::time_point now = Clock::now();
    if (now.time_since_epoch().count() < CPU_DUE.load(std::memory_order_relaxed)) return;
    std::lock_guard guard(CPU_LOCK);
    if (now.time_since_epoch().count() < CPU_DUE.load(std::memory_order_relaxed)) return;
    CPU_DUE.store((now + std::chrono::seconds(60)).time_since_epoch().count(), std::memory_order_relaxed);
    FILETIME created{}, exited{}, kernel{}, user{};
    uint64_t process = 0, thread = 0;
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        process = filetime(kernel) + filetime(user);
    if (GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user))
        thread = filetime(kernel) + filetime(user);
    const DWORD me = GetCurrentThreadId();
    if (CPU_MARK.set) {
        const double wall = std::chrono::duration<double>(now - CPU_MARK.at).count() * 1e7;
        static const DWORD hardware = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        if (wall > 0) {
            std::string text = std::format("cpu: the process kept {:.1f} of {} hardware threads busy",
                                           double(process - CPU_MARK.process) / wall, hardware);
            if (me == CPU_MARK.thread_id)
                text += std::format(", the update thread {:.2f} of one", double(thread - CPU_MARK.thread) / wall);
            text += std::format(", over {:.0f} s", wall / 1e7);
            log(Level::Info, TARGET, text);
        }
    }
    CPU_MARK = {now, process, thread, me, true};
}

}  // namespace

void main_core_tick() {
    cpu_line();
    if (OFF.load(std::memory_order_relaxed)) return;
    std::lock_guard guard(LOCK);
    if (!STATE) {
        State fresh;
        if (const std::optional<size_t> which = asked()) {
            std::string why;
            fresh.plan = pick(*which, why);
            if (!fresh.plan) log(Level::Warn, TARGET, "VICIOUS_MAIN_CORE: no core is kept (" + why + ")");
        }
        STATE = std::move(fresh);
    }
    State& s = *STATE;
    if (!s.plan || s.failed) {
        OFF.store(true, std::memory_order_relaxed);
        return;
    }
    const DWORD me = GetCurrentThreadId();
    if (me == s.candidate) {
        if (s.run < UINT32_MAX) s.run++;
    } else {
        s.candidate = me;
        s.run = 1;
    }
    const bool held_by_me = s.holder && s.holder_id == me;
    if (!held_by_me && s.run >= TAKE_AFTER) {
        // Another thread (or none) held it: let it go there, take it here.
        if (s.holder) {
            if (s.on) apply(*s.plan, s.holder, false);
            CloseHandle(s.holder);
            log(Level::Info, TARGET,
                "main core: the update thread changed (" + std::to_string(s.holder_id) + " to " + std::to_string(me) +
                    ")");
            s.holder = nullptr;
        }
        const HANDLE handle = OpenThread(THREAD_SET_LIMITED_INFORMATION, FALSE, me);
        if (!handle) {
            log(Level::Warn, TARGET, "VICIOUS_MAIN_CORE: the update thread could not be opened; no core is kept");
            s.failed = true;
            return;
        }
        s.holder = handle;
        s.holder_id = me;
        s.on = false;
        s.turn.reset();
    }
    if (!s.holder) return;
    const Plan& plan = *s.plan;
    bool want = true;
    if (plan.every && s.turn) want = Clock::now() - *s.turn >= *plan.every ? !s.on : s.on;
    if (want == s.on && s.turn) return;
    if (!apply(plan, s.holder, want)) {
        log(Level::Warn, TARGET, "VICIOUS_MAIN_CORE: the system refused the CPU sets; no core is kept");
        apply(plan, s.holder, false);
        s.failed = true;
        return;
    }
    s.on = want;
    s.turn = Clock::now();
    s.turns++;
    log(Level::Info, TARGET,
        "main core: " + std::string(want ? "on" : "off") + " (VICIOUS_MAIN_CORE, turn " + std::to_string(s.turns) +
            "): the update thread " + (want ? "alone on" : "shares again") + " logical processors " +
            logical_list(plan.logical) +
            (plan.every ? ", turns of " + std::to_string(plan.every->count()) + " s" : std::string()));
}

}  // namespace vicious::gpu::present
