// VICIOUS_RECORD_SIDE: the priority and the processors of the title's
// recording side (its render thread and recording threads, with the title's
// submitting thread and the layer's relay and lander), against its job pools
// and the layer's other frame helpers. A child of placement.cpp, which
// creates and binds the threads this sorts.
//
// What the layer does without it: the title's SetThreadPriority goes to the
// host as asked (the recording threads at normal, 8; the render thread above
// normal, 9; the job pools at highest, 10; main and submit time critical,
// 15); under VICIOUS_CORES=fast every title thread and every frame thread of
// the layer is bound to the same fast processors and the title's masks are
// not passed on.
//
// Values (unset: 1 with the priority part only, measured to cut the long
// frames; `0` or `off`: nothing of this runs, no behaviour change):
// - report: once the world is up (a recording thread exists and 300 frames
//   have begun), every 5 s after and at exit, one line: each class of thread
//   with its count, the base priority and the processors each has now, and
//   the SetThreadPriority / affinity calls the title made on it.
// - verify: the same, with what `1` would set for each class, and the
//   must-be-zero counts.
// - 1: by VICIOUS_RECORD_SIDE_PARTS (priority,reserve; unset, priority only):
//   priority raises the render thread and the recording threads to the job
//   pools' level (highest), at their creation and at every later call of the
//   title on them; reserve binds the record side to the top
//   VICIOUS_RECORD_SIDE_RESERVE (10 to 12, default 10) of the fast processors
//   and the job pools and the layer's other frame helpers to the fast
//   processors left (pool 3 and the low pool to those and the slow cores).
//   reserve needs VICIOUS_CORES=fast on a hybrid host.
//
// VICIOUS_JOB_CAP (default on; 0 off; only with the priority part live):
// the title's job pools are held at above normal (a pool thread's ask for a
// higher level is set to above normal), and the layer's relay and lander,
// which land the submissions sent ahead, are raised to highest, so no job
// thread stands above the threads the frame waits on. The render and
// recording threads stay at highest (the priority part).
//
// How a thread is told apart: every title thread of the frame is made by one
// function that hands CreateThread the same start (a trampoline) and a block
// of {entry, argument, handle}; the entry names the thread (render,
// recording, submit, job worker), and a job worker's argument is its record,
// whose pool (+8) holds the pool's number (+0x10). The main thread is the
// first that placement's title_thread binds; the layer's frame threads are
// named.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "bridge/hle.h"
#include "hle/common.h"
#include "hle/guards/guards.h"
#include "hle/threadname.h"

namespace vicious::hle::record_side {
namespace {

constexpr std::string_view kTarget = "recordside";

enum class Mode { Off, Report, Verify, Live };

std::optional<std::string> env(const char* name) {
    const auto v = guards::env_raw(name);
    if (!v) return std::nullopt;
    return guards::trimmed_copy(*v);
}

Mode mode() {
    static const Mode m = [] {
        const auto v = env("VICIOUS_RECORD_SIDE");
        if (!v) return Mode::Live;
        if (v->empty() || *v == "0" || *v == "off") return Mode::Off;
        if (*v == "report") return Mode::Report;
        if (*v == "verify") return Mode::Verify;
        if (*v == "1") return Mode::Live;
        log(Level::Warn, kTarget, "record side: VICIOUS_RECORD_SIDE=" + *v + " is none of report, verify and 1; off");
        return Mode::Off;
    }();
    return m;
}

bool on() { return mode() != Mode::Off; }

const char* mode_text() {
    switch (mode()) {
    case Mode::Report: return "report";
    case Mode::Verify: return "verify";
    case Mode::Live: return "1";
    default: return "unset";
    }
}

struct Parts {
    bool priority, reserve;
};

std::vector<std::string> words(std::string_view text, std::string_view seps) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i <= text.size()) {
        size_t j = text.find_first_of(seps, i);
        if (j == std::string_view::npos) j = text.size();
        const std::string w = guards::trimmed_copy(text.substr(i, j - i));
        if (!w.empty()) out.push_back(w);
        i = j + 1;
    }
    return out;
}

Parts parts() {
    static const Parts p = [] {
        const auto raw = guards::env_raw("VICIOUS_RECORD_SIDE_PARTS");
        if (!raw) return Parts{true, false};
        Parts out{false, false};
        for (const auto& w : words(*raw, ", +")) {
            if (w == "priority") out.priority = true;
            else if (w == "reserve") out.reserve = true;
            else log(Level::Warn, kTarget, "record side: VICIOUS_RECORD_SIDE_PARTS: " + w + " is neither priority nor reserve; left out");
        }
        return out;
    }();
    return p;
}

std::string parts_text() {
    const Parts p = parts();
    if (p.priority && p.reserve) return "priority,reserve";
    if (p.priority) return "priority";
    if (p.reserve) return "reserve";
    return "none";
}

// VICIOUS_RECORD_SIDE_CYCLE=<seconds> with VICIOUS_RECORD_SIDE=1: once the
// world is up, the arms in turn, each for that long.
std::optional<uint64_t> cycle() {
    static const std::optional<uint64_t> c = []() -> std::optional<uint64_t> {
        const auto t = env("VICIOUS_RECORD_SIDE_CYCLE");
        if (!t || t->empty() || *t == "0") return std::nullopt;
        const auto s = parse_unsigned(*t);
        if (s && mode() == Mode::Live && *s >= 5 && *s <= 3600) return *s;
        if (s && mode() != Mode::Live) {
            log(Level::Warn, kTarget, "record side: VICIOUS_RECORD_SIDE_CYCLE is only for VICIOUS_RECORD_SIDE=1; no cycle");
            return std::nullopt;
        }
        log(Level::Warn, kTarget, "record side: VICIOUS_RECORD_SIDE_CYCLE=" + *t + " is not 5 to 3600 seconds; no cycle");
        return std::nullopt;
    }();
    return c;
}

std::atomic<size_t> arm{0};
constexpr size_t ARM_PRIORITY = 1, ARM_RESERVE = 2, ARM_WIDE = 4, ARM_BOOST = 8, ARMS = 16;

bool boost_cycle() {
    static const bool b = [] {
        const auto t = env("VICIOUS_RECORD_SIDE_BOOST");
        if (!t || t->empty() || *t == "0") return false;
        if (*t == "cycle") {
            if (!cycle())
                log(Level::Warn, kTarget,
                    "record side: VICIOUS_RECORD_SIDE_BOOST=cycle needs VICIOUS_RECORD_SIDE=1 with VICIOUS_RECORD_SIDE_CYCLE; no boost arm");
            return cycle().has_value();
        }
        log(Level::Warn, kTarget, "record side: VICIOUS_RECORD_SIDE_BOOST=" + *t + " is not cycle; no boost arm");
        return false;
    }();
    return b;
}

bool pools_wide() {
    static const bool w = [] {
        const auto t = env("VICIOUS_RECORD_SIDE_POOLS");
        if (!t || t->empty() || *t == "fast") return false;
        if (*t == "wide") return true;
        log(Level::Warn, kTarget, "record side: VICIOUS_RECORD_SIDE_POOLS=" + *t + " is neither fast nor wide; fast");
        return false;
    }();
    return w;
}

const char* pools_text() { return pools_wide() ? "wide" : "fast"; }

const std::vector<size_t>& arm_order() {
    static const std::vector<size_t> order = [] {
        std::vector<size_t> o{0, ARM_PRIORITY, ARM_RESERVE, ARM_PRIORITY | ARM_RESERVE};
        if (pools_wide()) {
            o.push_back(ARM_RESERVE | ARM_WIDE);
            o.push_back(ARM_PRIORITY | ARM_RESERVE | ARM_WIDE);
        }
        if (boost_cycle()) o.push_back(ARM_BOOST);
        return o;
    }();
    return order;
}

bool wide_now() { return cycle() ? (arm.load() & ARM_WIDE) != 0 : pools_wide(); }

const char* arm_name(size_t a) {
    if (a == 0) return "off";
    if (a == ARM_PRIORITY) return "priority";
    if (a == ARM_RESERVE) return "reserve";
    if (a == (ARM_RESERVE | ARM_WIDE)) return "reserve-wide";
    if (a == (ARM_PRIORITY | ARM_RESERVE | ARM_WIDE)) return "both-wide";
    if (a == ARM_BOOST) return "boost";
    return "both";
}

std::atomic<uint64_t> refused_boost{0}, refused_binds{0}, refused_priorities{0}, would_undo{0}, not_classified{0};
std::atomic<uint64_t> arm_refused_boost[ARMS], arm_ms[ARMS], arm_refused_binds[ARMS], arm_refused_priorities[ARMS],
    arm_would_undo[ARMS], arm_mixed[ARMS];
std::mutex arm_since_lock;
std::optional<std::chrono::steady_clock::time_point> arm_since;
std::atomic<bool> prologue_unknown{false};

void count(std::atomic<uint64_t>& global, std::atomic<uint64_t> (&per_arm)[ARMS]) {
    global.fetch_add(1, std::memory_order_relaxed);
    if (cycle()) per_arm[arm.load()].fetch_add(1, std::memory_order_relaxed);
}

double unix_ms() {
    return std::chrono::duration<double, std::milli>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string n(const std::atomic<uint64_t>& a) { return std::to_string(a.load(std::memory_order_relaxed)); }

std::string arm_counts(size_t a) {
    return "refused binds " + n(arm_refused_binds[a]) + ", refused priority sets " + n(arm_refused_priorities[a]) +
           ", title calls that would have undone " + n(arm_would_undo[a]) + ", mixed classes at its ends " + n(arm_mixed[a]) +
           (boost_cycle() ? ", refused boost sets " + n(arm_refused_boost[a]) : std::string());
}

uint32_t reserve_count() {
    static const uint32_t r = [] {
        const auto t = env("VICIOUS_RECORD_SIDE_RESERVE");
        if (!t || t->empty()) return 10u;
        const auto v = parse_unsigned(*t);
        if (v && *v >= 10 && *v <= 12) return uint32_t(*v);
        log(Level::Warn, kTarget, "record side: VICIOUS_RECORD_SIDE_RESERVE=" + *t + " is not 10 to 12; 10");
        return 10u;
    }();
    return r;
}

struct Sets {
    uint64_t record, rest, rest_slow;
};

// The sets reserve binds to, or why there are none.
const std::pair<std::optional<Sets>, const char*>& split() {
    static const std::pair<std::optional<Sets>, const char*> s = []() -> std::pair<std::optional<Sets>, const char*> {
        size_t fast_mask = 0;
        if (!vicious_hle_placement_bound_to(&fast_mask))
            return {std::nullopt, "nothing is bound: VICIOUS_CORES is not fast, or the host is not hybrid"};
        const uint64_t fast = fast_mask;
        uint32_t left = reserve_count();
        if (uint32_t(__popcnt64(fast)) < left + 2) return {std::nullopt, "fewer fast processors than the reserve and two"};
        uint64_t record = 0;
        for (int bit = 63; bit >= 0 && left > 0; --bit)
            if ((fast >> bit) & 1) {
                record |= 1ull << bit;
                --left;
            }
        const uint64_t rest = fast & ~record;
        size_t slow = 0;
        if (!vicious_hle_placement_slow_cores(&slow)) slow = 0;
        return {Sets{record, rest, rest | slow}, nullptr};
    }();
    return s;
}

bool live_priority() { return cycle() ? (arm.load() & ARM_PRIORITY) != 0 : mode() == Mode::Live && parts().priority; }
bool live_reserve() {
    const bool wanted = cycle() ? (arm.load() & ARM_RESERVE) != 0 : mode() == Mode::Live && parts().reserve;
    return wanted && split().first.has_value();
}

std::string listed(uint64_t mask) {
    std::string out(256, '\0');
    while (true) {
        const size_t len = vicious_hle_placement_listed(mask, out.data(), out.size());
        if (len <= out.size()) {
            out.resize(len);
            return out;
        }
        out.resize(len);
    }
}

enum Class : uint32_t {
    Main, Render, Recorder, Submit, Pool0, Pool1, Pool3, PoolLow, Relay, Lander, Helper,
    OtherTitle, TitleTask, Direct, Unknown, LayerUnknown, kClasses
};

const char* class_name(uint32_t c) {
    static const char* names[kClasses] = {"main",   "render",      "recording",       "submit",       "pool0",
                                          "pool1",  "pool3",       "low pool",        "relay",        "lander",
                                          "layer helpers", "other title", "layer-run title", "title direct",
                                          "unrecognised title", "unrecognised layer"};
    return c < kClasses ? names[c] : "unrecognised layer";
}
bool frame_class(uint32_t c) { return c <= Helper; }
bool unrecognised(uint32_t c) { return c == Unknown || c == LayerUnknown; }

constexpr int32_t THREAD_HIGHEST = 2;
constexpr int32_t THREAD_ABOVE_NORMAL = 1;

bool job_cap() {
    static const bool on = [] {
        const auto raw = guards::env_raw("VICIOUS_JOB_CAP");
        const bool yes = !(raw && (*raw == "0" || *raw == "off"));
        log(Level::Info, kTarget,
            yes ? std::string("job cap: the title's job pools held at above normal, the layer's relay and lander at "
                             "highest, while the record side's priority part is live (VICIOUS_JOB_CAP=0 turns it off)")
               : std::string("job cap: off (VICIOUS_JOB_CAP=0)"));
        return yes;
    }();
    return on;
}

bool pool_class(uint32_t c) { return c == Pool0 || c == Pool1 || c == Pool3 || c == PoolLow; }
constexpr int32_t ERROR_RETURN = 0x7fff'ffff;

std::optional<int32_t> mapped_priority(uint32_t c) {
    if (c == Render || c == Recorder) return THREAD_HIGHEST;
    if ((c == Relay || c == Lander) && job_cap()) return THREAD_HIGHEST;
    return std::nullopt;
}

// A job pool thread's ask held at above normal (VICIOUS_JOB_CAP); none where
// the ask is no higher or the cap is off.
std::atomic<uint64_t> capped_asks{0};
std::optional<int32_t> capped_priority(uint32_t c, std::optional<int32_t> asked) {
    if (!pool_class(c) || !asked || *asked <= THREAD_ABOVE_NORMAL || !job_cap()) return std::nullopt;
    if (capped_asks.fetch_add(1) == 0)
        log(Level::Info, kTarget,
            std::string("job cap: first pool thread held: asked ") + std::to_string(*asked) + ", set to above normal (" +
                class_name(c) + ")");
    return THREAD_ABOVE_NORMAL;
}

std::optional<uint64_t> mapped_mask(uint32_t c) {
    const auto& [sets, why] = split();
    if (!sets) return std::nullopt;
    switch (c) {
    case Render: case Recorder: case Submit: case Relay: case Lander: return sets->record;
    case Pool0: case Pool1:
        if (wide_now()) return sets->rest_slow;
        return sets->rest;
    case Helper: return sets->rest;
    case Pool3: case PoolLow: return sets->rest_slow;
    default: return std::nullopt;
    }
}

// The title's addresses, as offsets from its image.
constexpr size_t TRAMPOLINE = 0x2215ea0;
constexpr uint8_t TRAMPOLINE_BYTES[21] = {0x56, 0x48, 0x83, 0xec, 0x20, 0x65, 0x48, 0x8b, 0x14, 0x25, 0x58,
                                          0x00, 0x00, 0x00, 0x48, 0x89, 0xce, 0x48, 0x8b, 0x41, 0x10};
constexpr size_t RENDER = 0x23cefb0, RECORDER = 0x43c4140, SUBMIT = 0x2481e90, JOB_WORKER = 0x221c1f0;
constexpr size_t OTHER_TITLE[23] = {0x2215a60, 0x5b94c00, 0x5c60800, 0x43adc30, 0x25a56f0, 0x2592c40, 0x25785c0, 0x442fa80,
                                    0x3a1a180, 0x3a1a500, 0x43b1350, 0x41eb4f0, 0x41ec190, 0x5b6bf10, 0x28c70a0, 0x2a8b060,
                                    0x2a8b700, 0x33a45c0, 0x3da3d60, 0x41ea2b0, 0x41f18b0, 0x2217090, 0x2218c60};

std::optional<uint64_t> read_u64(uintptr_t at) {
    uint64_t v;
    if (at == 0 || !guards::safe_read(at, &v, 8)) return std::nullopt;
    return v;
}
std::optional<uint32_t> read_u32(uintptr_t at) {
    uint32_t v;
    if (at == 0 || !guards::safe_read(at, &v, 4)) return std::nullopt;
    return v;
}

void trampoline_checked(uintptr_t base) {
    static std::once_flag once;
    std::call_once(once, [base] {
        uint8_t b[21];
        const bool ok = guards::safe_read(base + TRAMPOLINE, b, sizeof b);
        const auto same = [&](size_t from, size_t to) { return std::memcmp(b + from, TRAMPOLINE_BYTES + from, to - from) == 0; };
        const uint8_t nop4[4] = {0x0F, 0x1F, 0x40, 0x00};
        if (ok && same(0, 21)) {
            log(Level::Info, kTarget, "record side: the title's thread trampoline at title+" + hex(TRAMPOLINE) + " is as in the exe");
        } else if (ok && same(0, 5) && b[5] == 0xE8 && std::memcmp(b + 10, nop4, 4) == 0 && same(14, 21)) {
            log(Level::Info, kTarget,
                "record side: the title's thread trampoline at title+" + hex(TRAMPOLINE) +
                    " is as in the exe, its TLS load redirected by the loader");
        } else {
            prologue_unknown.store(true);
            log(Level::Warn, kTarget,
                "record side: the title's thread trampoline at title+" + hex(TRAMPOLINE) +
                    " has other bytes than the exe's; its threads are still sorted by their entry (unknown entries count as unrecognised) found=" +
                    (ok ? guards::hex_bytes(b, 21) : std::string("unreadable")) + " expected=" + guards::hex_bytes(TRAMPOLINE_BYTES, 21));
        }
    });
}

struct Known {
    uint32_t klass;
    HANDLE handle;
    bool creation_call;
    std::optional<int32_t> asked;
};

std::mutex threads_lock;
std::unordered_map<uint32_t, Known> threads;
std::atomic<uint64_t> seen[kClasses], priority_calls[kClasses], affinity_calls[kClasses], unsorted_calls[2];
std::mutex lists_lock;
std::vector<std::string> unrecognised_list;
std::vector<size_t> direct_list;

uint64_t unrecognised_count() { return seen[Unknown].load() + seen[LayerUnknown].load(); }

std::string thread_name() {
    PWSTR d = nullptr;
    std::string out;
    if (SUCCEEDED(GetThreadDescription(GetCurrentThread(), &d)) && d) {
        out = utf8(d);
        LocalFree(d);
    }
    return out;
}

int32_t class_base() {
    switch (GetPriorityClass(GetCurrentProcess())) {
    case 0x40: return 4;
    case 0x4000: return 6;
    case 0x8000: return 10;
    case 0x80: return 13;
    case 0x100: return 24;
    default: return 8;
    }
}

int32_t base_priority(int32_t base, int32_t relative) {
    const bool realtime = base >= 16;
    if (relative == 15) return realtime ? 31 : 15;
    if (relative == -15) return realtime ? 16 : 1;
    return base + relative;
}

struct Now {
    uint32_t live = 0;
    std::map<int32_t, uint32_t> priorities;
    std::map<uint64_t, uint32_t> masks;
};

std::map<uint32_t, Now> now() {
    const int32_t base = class_base();
    std::map<uint32_t, Now> out;
    std::lock_guard g(threads_lock);
    for (const auto& [id, k] : threads) {
        if (!k.handle) continue;
        DWORD code = 0;
        if (!GetExitCodeThread(k.handle, &code) || code != STILL_ACTIVE) continue;
        Now& e = out[k.klass];
        e.live += 1;
        const int p = GetThreadPriority(k.handle);
        if (p != ERROR_RETURN) e.priorities[base_priority(base, p)] += 1;
        GROUP_AFFINITY ga{};
        if (GetThreadGroupAffinity(k.handle, &ga)) e.masks[uint64_t(ga.Mask)] += 1;
    }
    return out;
}

template <class K>
std::string counted(const std::map<K, uint32_t>& m) {
    if (m.empty()) return "-";
    std::string out;
    for (const auto& [k, c] : m) out += (out.empty() ? "" : " ") + std::to_string(k) + "x" + std::to_string(c);
    return out;
}

void apply_arm() {
    std::vector<std::tuple<HANDLE, uint32_t, std::optional<int32_t>>> list;
    {
        std::lock_guard g(threads_lock);
        for (const auto& [id, k] : threads)
            if (k.handle) list.emplace_back(k.handle, k.klass, k.asked);
    }
    const bool priority = live_priority(), reserve = live_reserve();
    for (const auto& [handle, klass, asked] : list) {
        DWORD code = 0;
        if (!GetExitCodeThread(handle, &code) || code != STILL_ACTIVE) continue;
        if (const auto mapped = mapped_priority(klass)) {
            const std::optional<int32_t> to = priority ? mapped : asked;
            if (to && !SetThreadPriority(handle, *to)) count(refused_priorities, arm_refused_priorities);
        } else if (const auto capped = capped_priority(klass, asked)) {
            const std::optional<int32_t> to = priority ? capped : asked;
            if (to && !SetThreadPriority(handle, *to)) count(refused_priorities, arm_refused_priorities);
        }
        if (const auto mapped = mapped_mask(klass)) {
            const bool layer = klass == Relay || klass == Lander || klass == Helper;
            uint32_t side;
            std::optional<size_t> mask;
            if (reserve) {
                side = 2;
                mask = size_t(*mapped);
            } else {
                side = layer ? 1 : 0;
                size_t m = 0;
                if (vicious_hle_placement_bound_to(&m)) mask = m;
            }
            if (mask && !vicious_hle_placement_bind_mask(handle, side, *mask)) count(refused_binds, arm_refused_binds);
        }
    }
    if (boost_cycle()) {
        const bool disable = (arm.load() & ARM_BOOST) == 0 && vicious_hle_placement_boost_disabled_as_passed() != 0;
        if (!vicious_hle_placement_set_boost(disable ? 1 : 0)) count(refused_boost, arm_refused_boost);
    }
}

void end_arm(const char* label) {
    const size_t a = arm.load();
    std::optional<std::chrono::steady_clock::time_point> since;
    {
        std::lock_guard g(arm_since_lock);
        since = arm_since;
    }
    if (!since) return;
    const uint64_t ms = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - *since).count());
    arm_ms[a].fetch_add(ms);
    const auto nw = now();
    uint64_t mixed = 0;
    for (uint32_t c = 0; c < kClasses; ++c)
        if (frame_class(c)) {
            const auto it = nw.find(c);
            if (it != nw.end() && it->second.priorities.size() > 1) ++mixed;
        }
    arm_mixed[a].fetch_add(mixed);
    log(Level::Info, kTarget,
        std::string("record side cycle: arm ") + arm_name(a) + " ended (" + label + ") after " + fixed(double(ms) / 1000.0, 1) +
            " s, frame " + std::to_string(guards::frames_begun()) + ", unix_ms " + fixed(unix_ms(), 3) +
            "; in it, all its stretches: " + fixed(double(arm_ms[a].load()) / 1000.0, 1) + " s; must be zero: " + arm_counts(a) +
            ", unrecognised (whole run) " + std::to_string(unrecognised_count()));
}

void begin_arm(size_t a) {
    arm.store(a);
    {
        std::lock_guard g(arm_since_lock);
        arm_since = std::chrono::steady_clock::now();
    }
    apply_arm();
    log(Level::Info, kTarget,
        std::string("record side cycle: arm ") + arm_name(a) + " begins at frame " + std::to_string(guards::frames_begun()) +
            ", unix_ms " + fixed(unix_ms(), 3) +
            " (the frame CSV's elapsed_ms = unix_ms less the unix_ms of its log line)");
}

void cycle_exit() {
    if (!cycle()) return;
    end_arm("at exit");
    {
        std::lock_guard g(arm_since_lock);
        arm_since.reset();
    }
    for (const size_t a : arm_order())
        log(Level::Info, kTarget,
            std::string("record side cycle at exit: arm ") + arm_name(a) + ": " + fixed(double(arm_ms[a].load()) / 1000.0, 1) +
                " s in all; must be zero: " + arm_counts(a));
}

std::string line(const char* label) {
    const auto nw = now();
    const int32_t base = class_base();
    std::string text = std::string("record side (VICIOUS_RECORD_SIDE=") + mode_text() + ", parts " +
                       (cycle() ? "cycle " + std::to_string(*cycle()) + " s, arm now " + arm_name(arm.load()) : parts_text()) +
                       ", pools " + pools_text() + ", " + label + "): prio = base priority (process class base " +
                       std::to_string(base) +
                       "), cpus = processors bound; calls = the title's SetThreadPriority/affinity calls on the class since start";
    std::vector<const char*> mixed;
    for (uint32_t c = 0; c < kClasses; ++c) {
        const uint64_t s = seen[c].load(), p = priority_calls[c].load(), a = affinity_calls[c].load();
        if (!frame_class(c) && s == 0 && p == 0 && a == 0) continue;
        const auto it = nw.find(c);
        const Now empty;
        const Now& nn = it == nw.end() ? empty : it->second;
        if (frame_class(c) && nn.priorities.size() > 1) mixed.push_back(class_name(c));
        std::map<std::string, uint32_t> cpus;
        for (const auto& [m, k] : nn.masks) cpus[listed(m)] += k;
        std::string cpus_text;
        for (const auto& [m, k] : cpus) cpus_text += (cpus_text.empty() ? "" : " ") + ("[" + m + "]x" + std::to_string(k));
        if (cpus_text.empty()) cpus_text = "-";
        text += std::string("; ") + class_name(c) + " " + std::to_string(nn.live) + "/" + std::to_string(s) + ": prio " +
                counted(nn.priorities) + " cpus " + cpus_text + " calls " + std::to_string(p) + "/" + std::to_string(a);
        if (mode() == Mode::Verify || mode() == Mode::Live) {
            const char* verb = mode() == Mode::Verify ? "would set" : "set";
            const bool with_priority = cycle() ? live_priority() : parts().priority;
            const bool with_reserve = cycle() ? live_reserve() : parts().reserve;
            const auto pr = with_priority ? mapped_priority(c) : std::nullopt;
            const auto mk = with_reserve ? mapped_mask(c) : std::nullopt;
            if (pr || mk)
                text += std::string(" (") + verb + " prio " + (pr ? std::to_string(base_priority(base, *pr)) : std::string("as is")) +
                        " cpus " + (mk ? "[" + listed(*mk) + "]" : std::string("as is")) + ")";
        }
    }
    if (unsorted_calls[0].load() || unsorted_calls[1].load())
        text += "; calls on unsorted threads " + n(unsorted_calls[0]) + "/" + n(unsorted_calls[1]);
    std::string names, direct;
    {
        std::lock_guard g(lists_lock);
        for (const auto& u : unrecognised_list) names += (names.empty() ? "" : ", ") + u;
        for (const size_t d : direct_list) direct += (direct.empty() ? "" : " ") + hex(d);
    }
    if (!direct.empty()) text += "; direct starts " + direct;
    if (parts().reserve && mode() != Mode::Report) {
        const auto& [sets, why] = split();
        if (sets)
            text += "; reserve " + std::to_string(reserve_count()) + ", pools " + pools_text() + ": record side [" + listed(sets->record) +
                    "], pools and helpers [" + listed(sets->rest) + "] (pools 0 and 1 now [" +
                    listed(wide_now() ? sets->rest_slow : sets->rest) + "]), pool 3 and low pool [" + listed(sets->rest_slow) + "]";
        else
            text += std::string("; reserve off (") + why + ")";
    }
    const std::string unclassified = n(not_classified);
    const uint64_t un = unrecognised_count();
    const std::string unrec = un == 0 ? "0" : std::to_string(un) + " (" + names + ")";
    std::string mixed_text = "0";
    if (!mixed.empty()) {
        std::string m;
        for (const char* x : mixed) m += (m.empty() ? "" : ", ") + std::string(x);
        mixed_text = std::to_string(mixed.size()) + " (" + m + ")";
    }
    switch (mode()) {
    case Mode::Report: text += "; unrecognised " + unrec + ", frame side not sorted " + unclassified; break;
    case Mode::Verify:
        text += "; must be zero: unrecognised " + unrec + ", frame side not sorted " + unclassified + ", mixed " + mixed_text;
        break;
    case Mode::Live:
        text += "; must be zero: unrecognised " + unrec + ", frame side not sorted " + unclassified + ", refused binds " +
                n(refused_binds) + ", refused priority sets " + n(refused_priorities) + ", title calls that would have undone " +
                n(would_undo) + ", mixed " + mixed_text;
        break;
    default: break;
    }
    if (boost_cycle())
        text += ", refused boost sets " + n(refused_boost) + "; process wake boost now " + vicious_hle_placement_boost_now_text();
    return text;
}

void unsorted_warning() {
    const uint64_t render = seen[Render].load(), recording = seen[Recorder].load();
    if (render > 0 && recording > 0) return;
    not_classified.fetch_add(1);
    log(Level::Warn, kTarget,
        "record side: NOT WORKING: the title's frame side is not sorted (render threads " + std::to_string(render) +
            ", recording threads " + std::to_string(recording) + "; title direct " + n(seen[Direct]) + ", unrecognised " +
            std::to_string(unrecognised_count()) +
            (prologue_unknown.load() ? "; the trampoline's bytes were not the exe's" : "") + "): nothing of VICIOUS_RECORD_SIDE=" +
            mode_text() + " applies to them");
}

void at_crt_exit() {
    try {
        log(Level::Info, kTarget, line("at exit"));
        cycle_exit();
    } catch (...) {
    }
}

// The class of a thread a title image creates with `start` and `parameter`,
// and a detail (the entry's offset in the title, or the start).
std::pair<uint32_t, size_t> title_class(uintptr_t start, uintptr_t parameter) {
    const uintptr_t base = vicious_hle_main_image();
    if (base == 0) return {Direct, start};
    if (start != base + TRAMPOLINE) return {Direct, start - base};
    trampoline_checked(base);
    const auto entry = read_u64(parameter);
    if (!entry) return {Unknown, 0};
    const size_t rva = size_t(*entry - base);
    if (rva == RENDER) return {Render, rva};
    if (rva == RECORDER) return {Recorder, rva};
    if (rva == SUBMIT) return {Submit, rva};
    if (rva == JOB_WORKER) {
        std::optional<uint32_t> pool;
        if (const auto record = read_u64(parameter + 8))
            if (const auto p = read_u64(uintptr_t(*record) + 8)) pool = read_u32(uintptr_t(*p) + 0x10);
        if (pool == 0u) return {Pool0, rva};
        if (pool == 1u) return {Pool1, rva};
        if (pool == 2u) return {PoolLow, rva};
        if (pool == 3u) return {Pool3, rva};
        return {Unknown, rva};
    }
    if (std::find(std::begin(OTHER_TITLE), std::end(OTHER_TITLE), rva) != std::end(OTHER_TITLE)) return {OtherTitle, rva};
    return {Unknown, rva};
}

uint32_t title_thread_class() {
    static std::atomic<bool> first{true};
    return first.exchange(false) ? Main : TitleTask;
}

uint32_t frame_thread_class() {
    const std::string name = thread_name();
    if (name == "vicious-relay") return Relay;
    if (name == "vicious-land") return Lander;
    if (name == "vicious-late-wait" || name == "vicious-value-wait" || name == "vicious-textures" || name == "vicious-frame-pacer")
        return Helper;
    if (name.starts_with("vicious-wide-") || name.starts_with("vicious-pipelines-urgent-")) return Helper;
    return LayerUnknown;
}

void register_thread(HANDLE thread, uint32_t klass, size_t detail, bool creation_call) {
    const DWORD id = GetThreadId(thread);
    if (id == 0) return;
    if (klass >= kClasses) klass = LayerUnknown;
    HANDLE handle = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), thread, GetCurrentProcess(), &handle, 0, FALSE, DUPLICATE_SAME_ACCESS)) handle = nullptr;
    seen[klass].fetch_add(1);
    // The layer's relay and lander are registered as each starts, with no
    // later ask of the title's: their level is set here (VICIOUS_JOB_CAP).
    if ((klass == Relay || klass == Lander) && live_priority())
        if (const auto p = mapped_priority(klass))
            if (!SetThreadPriority(handle ? handle : thread, *p)) count(refused_priorities, arm_refused_priorities);
    {
        std::lock_guard g(lists_lock);
        if (unrecognised(klass) && unrecognised_list.size() < 8) {
            if (klass == LayerUnknown) {
                const std::string nm = thread_name();
                unrecognised_list.push_back("layer '" + (nm.empty() ? std::string("unnamed") : nm) + "'");
            } else {
                unrecognised_list.push_back("title+" + hex(detail));
            }
        }
        if (klass == Direct && direct_list.size() < 8 && std::find(direct_list.begin(), direct_list.end(), detail) == direct_list.end())
            direct_list.push_back(detail);
    }
    std::lock_guard g(threads_lock);
    const auto it = threads.find(id);
    if (it != threads.end() && it->second.handle) CloseHandle(it->second.handle);
    threads[id] = Known{klass, handle, creation_call, std::nullopt};
}

void created(HANDLE thread, uint32_t klass) {
    if (!live_priority()) return;
    if (const auto p = mapped_priority(klass))
        if (!SetThreadPriority(thread, *p)) count(refused_priorities, arm_refused_priorities);
}

std::optional<std::pair<uint32_t, bool>> lookup(HANDLE thread, bool priority_call, std::optional<int32_t> asked) {
    const DWORD id = GetThreadId(thread);
    std::lock_guard g(threads_lock);
    const auto it = threads.find(id);
    if (it == threads.end()) return std::nullopt;
    const bool creation = it->second.creation_call;
    if (priority_call) {
        it->second.creation_call = false;
        if (asked) it->second.asked = asked;
    }
    return std::pair{it->second.klass, creation};
}

int32_t title_priority(HANDLE thread, int32_t asked) {
    // (Background mode begin/end is no level: as asked, and not kept.)
    const bool level = asked != 0x10000 && asked != 0x20000;
    const auto found = lookup(thread, true, level ? std::optional<int32_t>(asked) : std::nullopt);
    if (!found) {
        unsorted_calls[0].fetch_add(1);
        return SetThreadPriority(thread, asked);
    }
    const auto [klass, creation] = *found;
    priority_calls[klass].fetch_add(1);
    const auto p = live_priority() && level ? mapped_priority(klass) : std::nullopt;
    if (!p) {
        const auto capped = live_priority() && level ? capped_priority(klass, asked) : std::nullopt;
        if (!capped) return SetThreadPriority(thread, asked);
        const BOOL done = SetThreadPriority(thread, *capped);
        if (!done) count(refused_priorities, arm_refused_priorities);
        return done;
    }
    if (asked != *p && !creation) count(would_undo, arm_would_undo);
    const BOOL done = SetThreadPriority(thread, *p);
    if (!done) count(refused_priorities, arm_refused_priorities);
    return done;
}

void title_affinity(HANDLE thread) {
    if (const auto f = lookup(thread, false, std::nullopt)) affinity_calls[f->first].fetch_add(1);
    else unsorted_calls[1].fetch_add(1);
}

void start() {
    if (!on()) return;
    const Parts p = parts();
    std::string what;
    if (mode() == Mode::Report) {
        what = "the title's frame threads are sorted and counted; nothing is changed";
    } else if (mode() == Mode::Verify) {
        what = "as report, with what 1 would set; nothing is changed";
    } else {
        if (p.priority) what = "render and recording threads at the job pools' level (highest), held there; ";
        if (!p.reserve) {
            what += "no reserve";
        } else if (const auto& [sets, why] = split(); sets) {
            what += "record side bound to [" + listed(sets->record) + "], job pools and layer helpers to [" + listed(sets->rest) +
                    "] (pools 0 and 1 to [" + listed(pools_wide() ? sets->rest_slow : sets->rest) + "] under pools " + pools_text() +
                    "), pool 3 and the low pool to [" + listed(sets->rest_slow) + "]";
        } else {
            what += std::string("reserve off: ") + why;
        }
    }
    log(Level::Info, kTarget,
        std::string("record side (VICIOUS_RECORD_SIDE=") + mode_text() + ", parts " + parts_text() + ", pools " + pools_text() +
            "): " + what + "; a line once the world is up, every 5 s and at exit");
    if (mode() == Mode::Live && p.reserve && !split().first)
        log(Level::Warn, kTarget,
            std::string("record side: VICIOUS_RECORD_SIDE_PARTS has reserve, but ") + split().second + "; the reserve is not live");
    if (const auto seconds = cycle()) {
        const std::string s = std::to_string(*seconds);
        log(Level::Info, kTarget,
            "record side cycle (VICIOUS_RECORD_SIDE_CYCLE=" + s + "): the arm is off until the world is up, then off, priority, reserve, both" +
                (pools_wide() ? ", reserve-wide, both-wide (VICIOUS_RECORD_SIDE_POOLS=wide)" : "") +
                (boost_cycle() ? ", boost (VICIOUS_RECORD_SIDE_BOOST=cycle: the process's wake boost on, else as off; set with "
                                 "SetProcessPriorityBoost on the layer's own process at each switch)"
                               : "") +
                ", " + s + " s each, again and again (VICIOUS_RECORD_SIDE_PARTS is not read); a line at each switch with the frame begun (vicious_gpu::frame::current) and unix_ms" +
                (split().first ? "" : "; the reserve cannot be live here, so reserve = off and both = priority"));
    }
    std::thread([] {
        vicious::hle::thread_name("vicious-record-side", 19);
        bool said = false;
        auto last = std::chrono::steady_clock::now(), arm_began = last;
        size_t step = 0;
        while (true) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            if (!said) {
                // (Or, with nothing sorted as recording, 900 frames: the lines
                // then say loudly that the frame side is not sorted.)
                const uint64_t frames = guards::frames_begun();
                if ((seen[Recorder].load() > 0 && frames >= 300) || frames >= 900) {
                    said = true;
                    last = std::chrono::steady_clock::now();
                    unsorted_warning();
                    log(Level::Info, kTarget, line("world up"));
                    if (cycle()) {
                        step = 0;
                        begin_arm(arm_order()[0]);
                        arm_began = std::chrono::steady_clock::now();
                    }
                }
                continue;
            }
            if (const auto seconds = cycle(); seconds && std::chrono::steady_clock::now() - arm_began >= std::chrono::seconds(*seconds)) {
                end_arm("its time is up");
                step = (step + 1) % arm_order().size();
                begin_arm(arm_order()[step]);
                arm_began = std::chrono::steady_clock::now();
            }
            if (std::chrono::steady_clock::now() - last >= std::chrono::seconds(5)) {
                last = std::chrono::steady_clock::now();
                unsorted_warning();
                log(Level::Info, kTarget, line("5 s"));
            }
        }
    }).detach();
    std::atexit(&at_crt_exit);
}

}  // namespace
}  // namespace vicious::hle::record_side

// ---- for placement.cpp ----

using namespace vicious::hle::record_side;

extern "C" int32_t vicious_hle_record_on(void) { return on() ? 1 : 0; }
extern "C" int32_t vicious_hle_record_live_mask(uint32_t klass, size_t* mask) {
    if (!live_reserve()) return 0;
    const auto m = mapped_mask(klass);
    if (!m) return 0;
    *mask = size_t(*m);
    return 1;
}
extern "C" void vicious_hle_record_bind_refused(void) { count(refused_binds, arm_refused_binds); }
extern "C" uint32_t vicious_hle_record_frame_thread_class(void) { return frame_thread_class(); }
extern "C" uint32_t vicious_hle_record_title_thread_class(void) { return title_thread_class(); }
extern "C" void vicious_hle_record_title_class(uintptr_t start, uintptr_t parameter, uint32_t* klass, size_t* detail) {
    const auto [c, d] = title_class(start, parameter);
    *klass = c;
    *detail = d;
}
extern "C" void vicious_hle_record_register(void* thread, uint32_t klass, size_t detail, int32_t creation_call) {
    register_thread(thread, klass, detail, creation_call != 0);
}
extern "C" void vicious_hle_record_created(void* thread, uint32_t klass) { created(thread, klass); }
extern "C" void vicious_hle_record_title_affinity(void* thread) { title_affinity(thread); }
extern "C" int32_t vicious_hle_record_title_priority(void* thread, int32_t priority) { return title_priority(thread, priority); }
extern "C" int32_t vicious_hle_record_boost_cycle(void) { return boost_cycle() ? 1 : 0; }
extern "C" int32_t vicious_hle_record_boost_arm_now(void) { return boost_cycle() && (arm.load() & ARM_BOOST) != 0 ? 1 : 0; }
extern "C" void vicious_hle_record_boost_call_held(void) { count(would_undo, arm_would_undo); }
extern "C" void vicious_hle_record_start(void) { start(); }
