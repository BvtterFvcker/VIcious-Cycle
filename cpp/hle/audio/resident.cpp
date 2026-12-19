// VICIOUS_AUDIO_LOCK=report|1: the audio path's memory kept resident, so a
// working set trimmed late in a session does not page it out (off unless
// set).
//
// What is covered, by kind: the APU heap blocks (XMA input packets, output
// rings, context arrays: what the decoder and the title's mixer touch every
// block), the decoders' PCM queues (decode state), the WASAPI render buffer
// pages the title writes (staging), and the stacks of the audio threads
// (decoder, the title's XMA reader, the title's WASAPI feeder; the top 256 KiB
// each). At most VICIOUS_AUDIO_LOCK_MB (default and most: 64) in all; what
// does not fit is counted.
//
// - report: changes nothing. Counts the MB that would be locked, by kind, and
//   every 5 s how many sampled pages of those ranges were out of the working
//   set (each such page is a fault waiting to happen on an audio thread).
//   Page waits seen on the audio threads are in the VICIOUS_AUDIO_REPORT=gaps
//   lines.
// - 1: once, the process's minimum working set is raised by the cap plus
//   16 MB (soft limits; no privilege is asked for: refused, it is said and
//   the locks may then fail, each said), heap blocks are allocated on whole
//   pages, and each range is locked with VirtualLock (heap blocks unlocked
//   when freed). Must be zero: lock_failed (each failure is said with its
//   error) and lock_lost (pages locked by us that the 5 s check finds not
//   locked).
#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "hle/audio/audio.h"
#include "hle/common.h"

namespace vicious::hle::audio::resident {

namespace {

constexpr std::string_view kTarget = "audio_lock";

constexpr size_t kPage = 4096;
constexpr size_t kKinds = 4;
constexpr const char* kKindNames[kKinds] = {"APU heap", "decode state", "WASAPI staging", "thread stacks"};

size_t round_up(size_t v, size_t to) { return (v + to - 1) / to * to; }

size_t cap() {
    static const size_t v = [] {
        uint64_t mb = 64;
        if (const auto text = env_trimmed("VICIOUS_AUDIO_LOCK_MB"))
            if (const auto n = parse_unsigned(*text)) mb = *n;
        return size_t(std::clamp<uint64_t>(mb, 1, 64)) << 20;
    }();
    return v;
}

struct Locks {
    // Bytes counted (report: would be locked; 1: locked), by kind.
    std::array<uint64_t, kKinds> bytes{};
    // Bytes past the cap, by kind.
    std::array<uint64_t, kKinds> over{};
    // Heap blocks counted: start to length (page multiple).
    std::map<uintptr_t, size_t> heap;
    // Pages counted of the other kinds.
    std::unordered_set<uintptr_t> pages;
    // Ranges of the other kinds, for the check.
    std::vector<std::pair<uintptr_t, size_t>> ranges;
    bool raised = false;
    uint64_t failed = 0;
    size_t check_from = 0;
};

std::mutex g_lock;
std::optional<Locks> g_locks;

Locks& locks_made() {
    if (!g_locks) g_locks.emplace();
    return *g_locks;
}

uint64_t total(const Locks& l) {
    uint64_t t = 0;
    for (const uint64_t b : l.bytes) t += b;
    return t;
}

// Once, before the first lock: the minimum working set raised by the cap plus
// 16 MB (soft limits).
void raise(Locks& l) {
    if (l.raised) return;
    l.raised = true;
    SIZE_T min = 0, max = 0;
    DWORD flags = 0;
    const HANDLE self = GetCurrentProcess();
    bool ok = GetProcessWorkingSetSizeEx(self, &min, &max, &flags) != 0;
    if (ok) {
        const size_t new_min = min + cap() + (size_t(16) << 20);
        const size_t new_max = std::max<size_t>(max, new_min + (size_t(16) << 20));
        ok = SetProcessWorkingSetSizeEx(self, new_min, new_max,
                                        QUOTA_LIMITS_HARDWS_MIN_DISABLE | QUOTA_LIMITS_HARDWS_MAX_DISABLE) != 0;
    }
    if (ok) {
        log(Level::Info, kTarget,
            "audio lock: the process's minimum working set raised (soft limits) before_min_mb=" +
                std::to_string(min >> 20) + " raised_by_mb=" + std::to_string((cap() + (size_t(16) << 20)) >> 20));
    } else {
        const DWORD error = GetLastError();
        log(Level::Warn, kTarget,
            "audio lock: the minimum working set could not be raised; locks may fail (each is said) error=" +
                std::to_string(error));
    }
}

// VirtualLock of a page range; a failure is counted and said.
bool lock_range(Locks& l, uintptr_t at, size_t len, size_t kind) {
    raise(l);
    // Committed memory of this process (a live block, a stack, a mapped buffer).
    if (VirtualLock(reinterpret_cast<void*>(at), len)) return true;
    const DWORD error = GetLastError();
    ++l.failed;
    log(Level::Warn, kTarget,
        "audio lock: VirtualLock failed (lock_failed, must be 0) error=" + std::to_string(error) +
            " kind=" + as_quoted(kKindNames[kind]) + " kb=" + std::to_string(len >> 10) + " at=" + hex(at));
    return false;
}

const char* mode_name(Mode m) {
    switch (m) {
    case Mode::Report:
        return "Report";
    case Mode::On:
        return "On";
    default:
        return "Off";
    }
}

std::string mb2(uint64_t b) { return fixed(double(b) / double(uint64_t(1) << 20), 2); }

}  // namespace

Mode mode() {
    static const Mode v = [] {
        Mode m = Mode::Off;
        const auto value = env_trimmed("VICIOUS_AUDIO_LOCK");
        if (!value || value->empty() || *value == "0" || *value == "off")
            m = Mode::Off;
        else if (*value == "report")
            m = Mode::Report;
        else if (*value == "1" || *value == "on")
            m = Mode::On;
        else
            log(Level::Warn, kTarget, "VICIOUS_AUDIO_LOCK=" + *value + ": not report or 1; off");
        if (m != Mode::Off)
            log(Level::Info, kTarget,
                "audio lock (VICIOUS_AUDIO_LOCK): APU heap blocks, decoder PCM queues, WASAPI render buffer pages "
                "and audio thread stacks; a line every 5 s while voices play mode=" +
                    std::string(mode_name(m)) + " cap_mb=" + std::to_string(cap() >> 20));
        return m;
    }();
    return v;
}

// Whole pages with the lock on (so unlocking one never unlocks a neighbour's
// page).
void heap_layout(size_t& size, size_t& align) {
    if (mode() == Mode::On) {
        size = round_up(std::max<size_t>(size, 1), kPage);
        align = std::max(align, kPage);
    }
}

void heap_block(uintptr_t at, size_t len) {
    const Mode m = mode();
    if (m == Mode::Off) return;
    len = round_up(len, kPage);
    std::lock_guard g(g_lock);
    Locks& l = locks_made();
    if (total(l) + len > cap()) {
        l.over[kHeap] += len;
        return;
    }
    if (m == Mode::On && !lock_range(l, at, len, kHeap)) return;
    l.heap.insert_or_assign(at, len);
    l.bytes[kHeap] += len;
}

void heap_unblock(uintptr_t at) {
    const Mode m = mode();
    if (m == Mode::Off) return;
    std::lock_guard g(g_lock);
    if (!g_locks) return;
    Locks& l = *g_locks;
    const auto it = l.heap.find(at);
    if (it == l.heap.end()) return;
    const size_t len = it->second;
    l.heap.erase(it);
    l.bytes[kHeap] -= len;
    // A range this module locked, still allocated.
    if (m == Mode::On) VirtualUnlock(reinterpret_cast<void*>(at), len);
}

// A range of another kind; its pages counted (and locked) once, never
// unlocked.
void region(size_t kind, uintptr_t at, size_t len) {
    const Mode m = mode();
    if (m == Mode::Off || len == 0) return;
    const uintptr_t first = at & ~uintptr_t(kPage - 1);
    const uintptr_t end = round_up(at + len, kPage);
    std::lock_guard g(g_lock);
    Locks& l = locks_made();
    uintptr_t page = first;
    while (page < end) {
        // Runs of pages not yet counted.
        if (l.pages.contains(page)) {
            page += kPage;
            continue;
        }
        const uintptr_t run = page;
        while (page < end && !l.pages.contains(page)) page += kPage;
        const size_t bytes = page - run;
        if (total(l) + bytes > cap()) {
            l.over[kind] += bytes;
            continue;
        }
        if (m == Mode::On && !lock_range(l, run, bytes, kind)) continue;
        for (uintptr_t p = run; p < page; p += kPage) l.pages.insert(p);
        l.ranges.emplace_back(run, bytes);
        l.bytes[kind] += bytes;
    }
}

// The calling thread's stack, its top 256 KiB of committed pages; once a
// thread.
void this_thread_stack() {
    thread_local bool done = false;
    if (mode() == Mode::Off) return;
    if (std::exchange(done, true)) return;
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    if (high <= low) return;
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<void*>(high - kPage), &info, sizeof info) == 0) return;
    // The committed run that holds the stack's top.
    const uintptr_t top_cut = high > (256u << 10) ? high - (256u << 10) : 0;
    const uintptr_t base = std::max({uintptr_t(info.BaseAddress), top_cut, uintptr_t(low)});
    region(kStack, base, high - base);
}

// Every 5 s from the decoder thread: up to 1024 pages of the counted ranges
// checked; the line.
void tick() {
    static std::mutex at_lock;
    static std::optional<std::chrono::steady_clock::time_point> at;
    const Mode m = mode();
    if (m == Mode::Off) return;
    {
        std::lock_guard g(at_lock);
        const auto now = std::chrono::steady_clock::now();
        if (at && now - *at < std::chrono::seconds(5)) return;
        at = now;
    }
    std::vector<uintptr_t> pages;
    std::array<uint64_t, kKinds> bytes{}, over{};
    uint64_t failed = 0;
    {
        std::lock_guard g(g_lock);
        if (!g_locks) return;
        Locks& l = *g_locks;
        std::vector<uintptr_t> all;
        for (const auto& [start, len] : l.heap)
            for (uintptr_t p = start; p < start + len; p += kPage) all.push_back(p);
        for (const auto& [start, len] : l.ranges)
            for (uintptr_t p = start; p < start + len; p += kPage) all.push_back(p);
        const size_t from = all.empty() ? 0 : l.check_from % all.size();
        l.check_from = from + 1024;
        const size_t take = std::min<size_t>(all.size(), 1024);
        pages.reserve(take);
        for (size_t i = 0; i < take; ++i) pages.push_back(all[(from + i) % all.size()]);
        bytes = l.bytes;
        over = l.over;
        failed = l.failed;
    }
    std::vector<PSAPI_WORKING_SET_EX_INFORMATION> query(pages.size());
    for (size_t i = 0; i < pages.size(); ++i) query[i].VirtualAddress = reinterpret_cast<void*>(pages[i]);
    uint64_t out = 0, lost = 0;
    if (!query.empty() &&
        K32QueryWorkingSetEx(GetCurrentProcess(), query.data(),
                             DWORD(query.size() * sizeof(PSAPI_WORKING_SET_EX_INFORMATION)))) {
        for (const auto& q : query) {
            const uintptr_t attributes = q.VirtualAttributes.Flags;
            const bool valid = (attributes & 1) != 0;
            const bool locked = ((attributes >> 22) & 1) != 0;
            out += valid ? 0 : 1;
            lost += m == Mode::On && !locked ? 1 : 0;
        }
    }
    std::string kinds, over_text;
    uint64_t sum = 0;
    for (size_t i = 0; i < kKinds; ++i) {
        sum += bytes[i];
        if (i) kinds += ", ";
        kinds += std::string(kKindNames[i]) + " " + mb2(bytes[i]);
        if (over[i] > 0) {
            if (!over_text.empty()) over_text += ", ";
            over_text += std::string(kKindNames[i]) + " " + mb2(over[i]);
        }
    }
    const bool on = m == Mode::On;
    log(Level::Info, kTarget,
        std::string("audio lock (VICIOUS_AUDIO_LOCK=") + (on ? "1" : "report") + "): MB " +
            (on ? "locked" : "that would be locked") + " " + mb2(sum) + " in all (cap " +
            std::to_string(cap() >> 20) + ") by kind: " + kinds + "; past the cap MB: " +
            (over_text.empty() ? "none" : over_text) + "; of " + std::to_string(pages.size()) + " sampled pages " +
            std::to_string(out) + " out of the working set" +
            (on ? ", lock_lost " + std::to_string(lost) + " (must be 0)" : std::string()) + "; lock_failed " +
            std::to_string(failed) + " (must be 0)");
}

}  // namespace vicious::hle::audio::resident
