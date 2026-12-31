// Which of the PC's processor cores the layer's and the title's busiest
// threads run on (the core roles and the loader cores, below), and a line a
// minute that says how busy the process kept the PC's hardware threads and
// how busy the title's update thread was: whether the game tick is the
// frame's bound.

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

// A role's calls in a row from one thread before it is taken for the role.
constexpr uint32_t TAKE_AFTER = 120;

using Clock = std::chrono::steady_clock;

struct Set {
    ULONG id = 0;
    uint8_t logical = 0;
    uint8_t core = 0;
    uint8_t cache = 0;  // its last-level cache's index
    uint8_t efficiency = 0;  // its core's class: higher is faster
};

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
            // LastLevelCacheIndex at 16, EfficiencyClass at 18.
            if (group == 0 && size >= 20)
                out.push_back({id, buffer[at + 14], buffer[at + 15], buffer[at + 16], buffer[at + 18]});
            else if (group == 0)
                out.push_back({id, buffer[at + 14], buffer[at + 15], 0, 0});
        }
        at += size;
    }
    return out;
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

// ---- The core roles: the two serial threads of a
// frame each on cores of their own.
//
// The render thread (the one that runs the title's render phases) and the
// submitting thread (the one that calls ExecuteCommandLists) are the frame's
// serial work: when one shares a core with a busy thread it runs slower, and
// when the two share a core with each other both do. Each gets soft CPU
// sets (the scheduler keeps to them, the system may still run there): the
// first hardware thread of every other core of one cache group of the
// host's fastest class, the render thread from the group's first core, the
// submitting thread from its second, so the two never share a core and
// neither shares its core's other hardware thread with the other. The group
// is the one with the most such cores.
// A thread takes a role after 120 of the role's calls in a row; one
// thread that does both keeps the render role. Every other thread keeps all
// of the process's processors (the layer's helpers already run below normal
// priority). A host with fewer than six cores, no second hardware thread on
// any core, or fewer than four cores in its best group gets nothing.

constexpr size_t ROLES = 2;  // 0 the render thread, 1 the submitting thread
constexpr const char* ROLE_NAME[ROLES] = {"render", "submitting"};

struct RoleHold {
    DWORD candidate = 0;
    uint32_t run = 0;
    DWORD holder_id = 0;
    HANDLE holder = nullptr;
};

struct Roles {
    std::vector<ULONG> sets[ROLES];
    std::vector<uint8_t> logical[ROLES];
    RoleHold hold[ROLES];
    bool failed = false;
};

std::mutex ROLES_LOCK;
std::optional<std::optional<Roles>> ROLES_STATE;  // outer: looked at yet; inner: a plan
std::atomic<bool> ROLES_OFF{false};

struct Core {
    uint8_t index;
    uint8_t cache;
    uint8_t efficiency;
    std::vector<std::pair<uint8_t, ULONG>> threads;  // logical processor, set id
};

std::vector<Core> cores_of(const std::vector<Set>& sets) {
    std::vector<Core> cores;
    for (const Set& s : sets) {
        auto it = std::find_if(cores.begin(), cores.end(), [&](const Core& c) { return c.index == s.core; });
        if (it == cores.end()) {
            cores.push_back({s.core, s.cache, s.efficiency, {}});
            it = cores.end() - 1;
        }
        it->threads.emplace_back(s.logical, s.id);
    }
    for (Core& c : cores) std::sort(c.threads.begin(), c.threads.end());
    std::sort(cores.begin(), cores.end(),
              [](const Core& a, const Core& b) { return a.threads.front().first < b.threads.front().first; });
    return cores;
}

// The host's fastest class, the cache group with the most cores of that class
// (the first of equals), and how many those are.
struct Group {
    uint8_t fastest = 0;
    std::optional<uint8_t> cache;
    size_t cores = 0;
};
Group best_group(const std::vector<Core>& cores) {
    Group g;
    for (const Core& c : cores) g.fastest = std::max(g.fastest, c.efficiency);
    for (const Core& c : cores) {
        if (c.efficiency != g.fastest) continue;
        const size_t n = size_t(std::count_if(cores.begin(), cores.end(), [&](const Core& d) {
            return d.efficiency == g.fastest && d.cache == c.cache;
        }));
        if (n > g.cores) {
            g.cores = n;
            g.cache = c.cache;
        }
    }
    return g;
}

std::optional<Roles> roles_plan(std::string& why) {
    std::vector<Core> cores = cores_of(cpu_sets());
    if (cores.size() < 6) {
        why = std::to_string(cores.size()) + " cores";
        return std::nullopt;
    }
    if (std::none_of(cores.begin(), cores.end(), [](const Core& c) { return c.threads.size() >= 2; })) {
        why = "one hardware thread a core";
        return std::nullopt;
    }
    const auto [fastest, group, most] = best_group(cores);
    if (!group || most < 4) {
        why = std::to_string(most) + " cores in the best cache group";
        return std::nullopt;
    }
    Roles plan;
    size_t k = 0;
    for (const Core& c : cores) {
        if (c.efficiency != fastest || c.cache != *group) continue;
        const size_t role = k++ % ROLES;
        plan.sets[role].push_back(c.threads.front().second);
        plan.logical[role].push_back(c.threads.front().first);
    }
    return plan;
}

// ---- The loader cores: the storage workers beside the
// frame, not among it.
//
// A processor of two chips or more has a shared cache for each. The storage
// workers unpack hundreds of megabytes in the frames that bring new places:
// among the frame's threads they take the other half of their cores and wash
// their cache out, and the render and recording threads then run at half
// speed. So they are given (soft sets, as the roles') every processor outside
// the cache group the roles above are in; the frame's threads may run
// anywhere. A host with one cache group, or fewer than four cores outside the
// best one, binds nothing.
std::vector<ULONG> loader_sets(std::string& which) {
    const std::vector<Core> cores = cores_of(cpu_sets());
    const Group best = best_group(cores);
    if (!best.cache || best.cores < 4) return {};
    std::vector<ULONG> sets;
    std::vector<uint8_t> logical;
    size_t outside = 0;
    for (const Core& c : cores) {
        if (c.cache == *best.cache) continue;
        outside++;
        for (const auto& [l, id] : c.threads) {
            logical.push_back(l);
            sets.push_back(id);
        }
    }
    if (outside < 4) return {};
    which = logical_list(logical);
    return sets;
}

const std::vector<ULONG>& loader_sets_now() {
    static const std::vector<ULONG> sets = [] {
        std::string which;
        std::vector<ULONG> s = loader_sets(which);
        log(Level::Info, TARGET,
            s.empty() ? std::string("loader cores: the storage workers keep every core (one group of cores)")
                      : "loader cores: the storage workers on logical processors " + which);
        return s;
    }();
    return sets;
}

void loader_cores() {
    const std::vector<ULONG>& sets = loader_sets_now();
    if (!sets.empty()) SetThreadSelectedCpuSets(GetCurrentThread(), sets.data(), ULONG(sets.size()));
}

// Hunter whose short toil paint hunter stops for: big tables he sniffs lie warm in sunrise's winter store pack, so he
// hunts there too. Where big tribe has one pack for all, or few in best one, he goes anywhere.
void frame_cores() {
    static const std::vector<ULONG> sets = [] {
        std::vector<ULONG> s;
        const std::vector<Core> cores = cores_of(cpu_sets());
        const Group best = best_group(cores);
        if (!best.cache || best.cores < 4 || best.cores == cores.size()) return s;
        for (const Core& c : cores)
            if (c.cache == *best.cache && c.efficiency == best.fastest)
                for (const auto& [_, id] : c.threads) s.push_back(id);
        return s;
    }();
    if (!sets.empty()) SetThreadSelectedCpuSets(GetCurrentThread(), sets.data(), ULONG(sets.size()));
}

void core_role_tick(size_t role) {
    if (ROLES_OFF.load(std::memory_order_relaxed)) return;
    std::lock_guard guard(ROLES_LOCK);
    if (!ROLES_STATE) {
        std::string why;
        std::optional<Roles> plan = roles_plan(why);
        if (!plan)
            log(Level::Warn, TARGET, "core roles: the serial threads get no cores of their own (" + why + ")");
        else
            log(Level::Info, TARGET,
                "core roles: the render thread on logical processors " +
                    logical_list(plan->logical[0]) + ", the submitting thread on " + logical_list(plan->logical[1]) +
                    ", each taken by the thread that makes 120 of the role's calls in a row");
        ROLES_STATE = std::move(plan);
    }
    if (!*ROLES_STATE || (*ROLES_STATE)->failed) {
        ROLES_OFF.store(true, std::memory_order_relaxed);
        return;
    }
    Roles& r = **ROLES_STATE;
    RoleHold& h = r.hold[role];
    const DWORD me = GetCurrentThreadId();
    if (me == h.candidate) {
        if (h.run < UINT32_MAX) h.run++;
    } else {
        h.candidate = me;
        h.run = 1;
    }
    if ((h.holder && h.holder_id == me) || h.run < TAKE_AFTER) return;
    // One thread doing both keeps the render role.
    if (role == 1 && r.hold[0].holder && r.hold[0].holder_id == me) return;
    if (h.holder) {
        SetThreadSelectedCpuSets(h.holder, nullptr, 0);
        CloseHandle(h.holder);
        h.holder = nullptr;
    }
    if (role == 0 && r.hold[1].holder && r.hold[1].holder_id == me) {
        // The submitting thread turned out to run the render phases too.
        CloseHandle(r.hold[1].holder);
        r.hold[1].holder = nullptr;
        r.hold[1].holder_id = 0;
    }
    const HANDLE handle = OpenThread(THREAD_SET_LIMITED_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION, FALSE, me);
    if (!handle || !SetThreadSelectedCpuSets(handle, r.sets[role].data(), ULONG(r.sets[role].size()))) {
        log(Level::Warn, TARGET, "core roles: the system refused the CPU sets; the serial threads keep every core");
        if (handle) CloseHandle(handle);
        for (RoleHold& o : r.hold)
            if (o.holder) {
                SetThreadSelectedCpuSets(o.holder, nullptr, 0);
                CloseHandle(o.holder);
                o.holder = nullptr;
            }
        r.failed = true;
        return;
    }
    h.holder = handle;
    h.holder_id = me;
    log(Level::Info, TARGET,
        std::format("core roles: the {} thread is thread {} (logical processors {})", ROLE_NAME[role], me,
                    logical_list(r.logical[role])));
}

}  // namespace

void update_thread_tick() { cpu_line(); }

}  // namespace vicious::gpu::present

extern "C" void vicious_gpu_loader_cores(void) { vicious::gpu::present::loader_cores(); }

extern "C" void vicious_gpu_frame_cores(void) { vicious::gpu::present::frame_cores(); }

extern "C" uint32_t vicious_gpu_loader_core_count(void) {
    return uint32_t(vicious::gpu::present::loader_sets_now().size());
}

extern "C" void vicious_gpu_core_role_tick(uint32_t role) {
    if (role < 2) vicious::gpu::present::core_role_tick(role);
}
