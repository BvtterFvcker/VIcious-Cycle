// VICIOUS_AUDIO_REPORT=gaps: every audio gap, one line each (at most
// kLinesPerWindow per 5 s, the rest counted), a 5 s summary, and eight
// columns at the end of frames.csv (vicious-gpu's audiocsv). Off unless the
// variable is `gaps` (it also turns on the 20 s line).
//
// Two kinds of gap are seen:
// - a device dry-out: the title's WASAPI stream (seen through device.cpp)
//   had nothing queued while started: what the listener hears as a drop-out
//   of everything. Found by polling the stream's padding on the decoder
//   thread every pass (~2 ms), and timed from the padding last seen (the
//   moment it was predicted to run out) to the title's next write;
// - a voice gap: an XMA output ring left empty after a title read while its
//   input had data, until the decoder put a block back. Shorter than one
//   title block (5.33 ms) it is not heard (the title had not come back to
//   read yet): counted only. Longer: one line.
//
// Each line names one cause:
// - `mixer not running`: the title's feeding thread (the one writing the
//   WASAPI buffer; for a voice gap, the reading of rings came after the mixer
//   was away over 12 ms and caught up) was not running; the line says what
//   the thread was found doing when sampled (ready with no processor,
//   waiting on the title, sleeping, a kernel lock);
// - `page fault`: that thread (or, for a voice gap, the decoder) was found in
//   a page wait, or the decoder was blocked in its passes for over half the
//   gap while the process's page faults rose;
// - `XMA decode`: the decoder had not refilled the ring (busy, or not
//   scheduled: its longest rest is given);
// - `device period`: the feeder wrote on its normal beat and the buffer still
//   ran dry: the WASAPI buffer is too short for that beat.
//
// Cost: on the title's threads a clock read and a few atomics per read
// command and per WASAPI call (~50 ns); on the decoder thread per pass (~500
// a second) one padding query, one process memory query and two
// cycle-counter reads (a few microseconds), plus one thread query per 2 ms
// while a feeding thread is silent. The summary says what it measured.
#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "hle/audio/audio.h"
#include "hle/common.h"
#include "hle/gpuside.h"

namespace vicious::hle::audio::gaps {

std::atomic<uint32_t> pass_owed{0};
std::atomic<uint64_t> title_calls{0};

namespace {

constexpr std::string_view kTarget = "audio_gaps";

using Clock = std::chrono::steady_clock;

// Lines said one by one per 5 s window.
constexpr uint32_t kLinesPerWindow = 20;
// One title mix block (256 samples at 48 kHz): a ring empty for less is not
// heard.
constexpr uint64_t kHeardUs = 5'333;
// A mixer away for longer than this (two blocks and a bit) is "not running".
constexpr uint64_t kMixerAwayUs = 12'000;

// frames.csv's columns (vicious-gpu audiocsv).
enum Column : size_t {
    kDryN = 0,
    kDryUs = 1,
    kVoiceGapN = 2,
    kVoiceGapLongUs = 3,
    kFeedSilentUs = 4,
    kPadMinUs = 5,
    kXmaOwed = 6,
    kPageWaits = 7,
};
void csv_add(Column c, uint64_t by) { vicious_gpu_audiocsv_add(c, by); }
void csv_max(Column c, uint64_t v) { vicious_gpu_audiocsv_max(c, v); }
void csv_min(Column c, uint64_t v) { vicious_gpu_audiocsv_min(c, v); }

uint64_t sat_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

std::string ms1(uint64_t us) { return fixed(double(us) / 1e3, 1); }

// ---- title side ----

// The thread that sends XMA read commands (the title's mixer), its last read,
// and the gap before the current burst of reads (reads come a burst per mix
// block).
std::atomic<uint32_t> g_mix_tid{0};
std::atomic<uint64_t> g_mix_last_us{0};
std::atomic<uint64_t> g_burst_gap_us{0};

struct VoiceGap {
    uint32_t index;
    uint64_t since;
    uint64_t end;
    uint64_t burst_gap;
};

std::mutex g_events_lock;
std::vector<VoiceGap> g_events;

// ---- thread queries ----

// SYSTEM_THREAD_INFORMATION (x64), from NtQueryInformationThread class 40.
struct ThreadInfo {
    int64_t kernel = 0;
    int64_t user = 0;
    int64_t create = 0;
    uint32_t wait_time = 0;
    uintptr_t start = 0;
    uintptr_t client[2] = {};
    int32_t priority = 0;
    int32_t base_priority = 0;
    uint32_t switches = 0;
    uint32_t state = 0;
    uint32_t wait_reason = 0;
};

using NtQit = LONG(WINAPI*)(HANDLE, ULONG, void*, ULONG, ULONG*);
using Qtct = BOOL(WINAPI*)(HANDLE, ULONG64*);

uintptr_t proc_of(const wchar_t* dll, const char* name) {
    // Both modules are always loaded.
    const HMODULE module = GetModuleHandleW(dll);
    return module ? reinterpret_cast<uintptr_t>(GetProcAddress(module, name)) : 0;
}

NtQit nt_query_thread() {
    static const uintptr_t f = proc_of(L"ntdll.dll", "NtQueryInformationThread");
    return reinterpret_cast<NtQit>(f);
}

Qtct cycle_time_fn() {
    static const uintptr_t f = proc_of(L"kernel32.dll", "QueryThreadCycleTime");
    return reinterpret_cast<Qtct>(f);
}

uint64_t cycles_of(HANDLE handle) {
    ULONG64 c = 0;
    if (const auto f = cycle_time_fn()) f(handle, &c);
    return c;
}

// Process page faults so far (all kinds).
uint64_t page_faults() {
    PROCESS_MEMORY_COUNTERS c{};
    c.cb = sizeof c;
    K32GetProcessMemoryInfo(GetCurrentProcess(), &c, c.cb);
    return c.PageFaultCount;
}

// What a sampled thread was doing.
constexpr size_t kRunning = 0;
constexpr size_t kReady = 1;
constexpr size_t kPage = 2;
constexpr size_t kTitleWait = 3;
constexpr size_t kSleeping = 4;
constexpr size_t kKernelLock = 5;
constexpr size_t kOther = 6;
constexpr size_t kUnknown = 7;
constexpr size_t kStates = 8;
constexpr const char* kStateNames[kStates] = {
    "running",  "ready with no processor", "in a page wait", "waiting on the title",
    "sleeping", "in a kernel lock",        "other wait",     "not readable",
};

size_t class_of(uint32_t state, uint32_t reason) {
    switch (state) {
    case 2:
        return kRunning;
    case 1:
    case 3:
    case 7:
        return kReady;
    case 5:
        switch (reason) {
        case 1: case 2: case 8: case 9: case 18: case 19: case 39:
            return kPage;
        case 4: case 11:
            return kSleeping;
        case 6: case 13: case 14: case 15: case 16: case 17: case 21: case 37:
            return kTitleWait;
        case 27: case 28: case 29: case 34: case 35:
            return kKernelLock;
        case 30: case 31: case 32: case 38:
            return kReady;
        default:
            return kOther;
        }
    default:
        return kOther;
    }
}

// The state class of a thread now.
size_t sample(HANDLE handle) {
    const auto f = nt_query_thread();
    if (!f) return kUnknown;
    ThreadInfo info;
    ULONG got = 0;
    const LONG status = f(handle, 40, &info, ULONG(sizeof info), &got);
    return status < 0 ? kUnknown : class_of(info.state, info.wait_reason);
}

// ---- decoder side ----

// One decoder pass.
struct Pass {
    uint64_t start = 0, end = 0, cpu_us = 0, faults = 0;
};

// A silence of a feeding thread (the WASAPI writer, or the XMA reader).
struct Silence {
    // Its last activity before the silence.
    uint64_t since = 0;
    uint32_t tid = 0;
    std::array<uint32_t, kStates> samples{};
    uint64_t sampled_at = 0;
    uint64_t faults0 = 0;
    uint64_t cycles0 = 0;
    // At its end (0: still open).
    uint64_t ended = 0;
    uint64_t cpu_us = 0;
    uint64_t faults = 0;

    size_t dominant() const {
        size_t best = kUnknown;
        uint32_t most = 0;
        for (size_t i = 0; i < kStates; ++i)
            if (samples[i] > most) {
                best = i;
                most = samples[i];
            }
        return best;
    }
    std::string samples_text() const {
        std::string out;
        for (size_t i = 0; i < kStates; ++i) {
            if (samples[i] == 0) continue;
            if (!out.empty()) out += ", ";
            out += std::string(kStateNames[i]) + " " + std::to_string(samples[i]);
        }
        return out.empty() ? "not sampled" : out;
    }
};

// An open device dry-out.
struct Dry {
    uint64_t start;
    uint64_t feed_last;
    uint64_t pad_at_write_us;
    uint32_t owed;
    uint64_t frame;
    double frame_running_ms;
    double last_frame_ms;
};

enum Cause : size_t { kMixerNotRunning = 0, kXmaDecode = 1, kPageFault = 2, kDevicePeriod = 3 };
constexpr size_t kCauses = 4;
constexpr const char* kCauseNames[kCauses] = {"mixer not running", "XMA decode", "page fault", "device period"};

struct Window {
    std::array<uint64_t, kCauses> dry_n{};
    uint64_t dry_us = 0, dry_long = 0;
    std::array<uint64_t, kCauses> voice_n{};
    uint64_t voice_long = 0, voice_short = 0;
    uint64_t feed_silences = 0, feed_silent_long = 0;
    uint64_t mix_silences = 0, mix_silent_long = 0;
    std::array<uint64_t, 2> page_waits{};
    uint64_t blocked_us = 0;
    uint32_t said = 0, unsaid = 0;
    uint64_t cost_us = 0, passes = 0;
};

enum Which : size_t { kFeed = 0, kMix = 1 };

// Cycles per microsecond of the thread cycle counter, measured once (a 2 ms
// spin).
double calibrate() {
    const auto t = Clock::now();
    const uint64_t c = cycles_self();
    while (std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t).count() < 2'000) YieldProcessor();
    const double cycles = double(sat_sub(cycles_self(), c));
    const double us =
        double(std::max<int64_t>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t).count(), 1));
    return cycles > 0.0 ? cycles / us : 3'000.0;
}

struct State {
    std::array<Pass, 64> passes{};
    size_t next = 0;
    double cycles_per_us;
    uint64_t faults_now;
    uint64_t frame;
    uint64_t frame_at;
    uint64_t last_frame_us = 0;
    std::unordered_map<uint32_t, HANDLE> handles;
    std::optional<Silence> feed, feed_prev, mix;
    uint64_t last_pad_at = 0, last_pad_us = 0;
    std::optional<Dry> dry;
    Window window;
    Clock::time_point window_at;

    State() {
        cycles_per_us = calibrate();
        log(Level::Info, kTarget,
            "audio gaps (VICIOUS_AUDIO_REPORT=gaps): on; a line per gap (at most " + std::to_string(kLinesPerWindow) +
                " per 5 s), a summary every 5 s, columns aud_* at the end of frames.csv cycles_per_us=" +
                fixed(cycles_per_us, 0));
        faults_now = page_faults();
        frame = gpu::frame();
        frame_at = now_us();
        window_at = Clock::now();
    }

    HANDLE handle(uint32_t tid) {
        auto it = handles.find(tid);
        if (it != handles.end()) return it->second;
        // A thread of this process; the handle is kept for the run.
        const HANDLE h = OpenThread(THREAD_QUERY_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION, FALSE, tid);
        handles.emplace(tid, h);
        return h;
    }

    uint64_t cpu_us(uint64_t cycles) const { return uint64_t(double(cycles) / cycles_per_us); }

    // The passes overlapping [from, to): wall in passes, CPU in them, page
    // faults across them, and the longest rest between two of them.
    std::array<uint64_t, 4> passes_over(uint64_t from, uint64_t to) const {
        std::vector<Pass> v;
        for (const Pass& p : passes)
            if (p.end > from && p.start < to && p.end > 0) v.push_back(p);
        std::stable_sort(v.begin(), v.end(), [](const Pass& a, const Pass& b) { return a.start < b.start; });
        uint64_t wall = 0, cpu = 0;
        for (const Pass& p : v) {
            wall += std::min(p.end, to) - std::max(p.start, from);
            cpu += p.cpu_us;
        }
        const uint64_t faults = v.empty() ? 0 : sat_sub(v.back().faults, v.front().faults);
        uint64_t rest = v.empty() ? to - from : sat_sub(v.front().start, from);
        for (size_t i = 1; i < v.size(); ++i) rest = std::max(rest, sat_sub(v[i].start, v[i - 1].end));
        if (!v.empty()) rest = std::max(rest, sat_sub(to, v.back().end));
        return {wall, cpu, faults, rest};
    }

    void frame_text(uint64_t now, uint64_t& f, double& running, double& last) const {
        f = frame;
        running = double(sat_sub(now, frame_at)) / 1e3;
        last = double(last_frame_us) / 1e3;
    }

    void say(const std::string& text) {
        if (window.said < kLinesPerWindow) {
            ++window.said;
            log(Level::Info, kTarget, "audio gap (VICIOUS_AUDIO_REPORT=gaps): " + text);
        } else {
            ++window.unsaid;
        }
    }
};

std::mutex g_state_lock;
std::optional<State> g_state;

void voice_gaps(State& st) {
    std::vector<VoiceGap> events;
    {
        std::lock_guard g(g_events_lock);
        events.swap(g_events);
    }
    for (const VoiceGap& e : events) {
        const uint64_t len = sat_sub(e.end, e.since);
        if (len < kHeardUs) {
            ++st.window.voice_short;
            continue;
        }
        csv_add(kVoiceGapN, 1);
        csv_max(kVoiceGapLongUs, len);
        st.window.voice_long = std::max(st.window.voice_long, len);
        const auto [wall, cpu, faults, rest] = st.passes_over(e.since, e.end);
        const uint64_t blocked = sat_sub(wall, cpu);
        Cause cause;
        std::string why;
        if (e.burst_gap > kMixerAwayUs) {
            cause = kMixerNotRunning;
            why = "the read that emptied it came after the mixer was away " + ms1(e.burst_gap) + " ms";
        } else if (blocked * 2 > len && faults > 0) {
            cause = kPageFault;
            why = "the decoder was blocked " + ms1(blocked) + " ms in its passes while page faults rose " +
                  std::to_string(faults);
        } else if (cpu * 2 > len) {
            cause = kXmaDecode;
            why = "the decoder was busy (" + ms1(cpu) + " ms of processor)";
        } else {
            cause = kXmaDecode;
            why = "the decoder was not running (longest rest " + ms1(rest) + " ms)";
        }
        ++st.window.voice_n[cause];
        uint64_t frame;
        double running, last;
        st.frame_text(e.end, frame, running, last);
        const uint32_t owed = pass_owed.load(std::memory_order_relaxed);
        st.say("voice " + std::to_string(e.index) + " ring empty " + ms1(len) + " ms, cause: " + kCauseNames[cause] +
               ": " + why + "; decoder in passes " + ms1(wall) + " ms (processor " + ms1(cpu) +
               " ms), process page faults +" + std::to_string(faults) + "; frame " + std::to_string(frame) +
               " running " + fixed(running, 1) + " ms (the one before " + fixed(last, 1) + " ms); XMA blocks owed " +
               std::to_string(owed) + "; mixer thread " + hex(g_mix_tid.load(std::memory_order_relaxed)));
    }
}

void dry_out(State& st, const Dry& d, uint64_t end) {
    const uint64_t len = sat_sub(end, d.start);
    const uint64_t period = std::max<uint64_t>(device::period_us.load(std::memory_order_relaxed), 1);
    const uint64_t silent = d.feed_last > 0 ? sat_sub(d.start, d.feed_last) : 0;
    // The feeder's silence that holds the dry-out's start.
    const Silence* silence = nullptr;
    for (const auto* s : {&st.feed, &st.feed_prev})
        if (*s && (*s)->since <= d.start && ((*s)->ended == 0 || (*s)->ended >= d.start)) {
            silence = &**s;
            break;
        }
    Cause cause;
    std::string why;
    if (d.feed_last > 0 && silent <= period * 3 / 2 + 2'000) {
        cause = kDevicePeriod;
        why = "the feeder wrote " + ms1(silent) + " ms before (its beat: period " + ms1(period) + " ms) leaving " +
              ms1(d.pad_at_write_us) + " ms queued";
    } else if (silence && silence->samples[kPage] > 0) {
        cause = kPageFault;
        why = "the feeder was found in a page wait";
    } else {
        const char* doing = silence ? kStateNames[silence->dominant()] : "not sampled";
        cause = kMixerNotRunning;
        why = "the feeder was silent " + ms1(silent) + " ms, mostly " + doing;
    }
    ++st.window.dry_n[cause];
    st.window.dry_us += len;
    st.window.dry_long = std::max(st.window.dry_long, len);
    csv_add(kDryN, 1);
    csv_add(kDryUs, len);
    const std::string samples = silence ? silence->samples_text() : "not sampled";
    const uint64_t cpu = silence ? silence->cpu_us : 0, faults = silence ? silence->faults : 0;
    const uint32_t tid = silence ? silence->tid : device::feed_tid.load(std::memory_order_relaxed);
    const auto [wall, dcpu, f_unused, r_unused] = st.passes_over(d.start, end);
    (void)f_unused;
    (void)r_unused;
    st.say("device dry " + ms1(len) + " ms, cause: " + kCauseNames[cause] + ": " + why + "; feeder thread " + hex(tid) +
           " sampled: " + samples + "; its processor over the silence " + ms1(cpu) + " ms, process page faults +" +
           std::to_string(faults) + "; frame " + std::to_string(d.frame) + " running " + fixed(d.frame_running_ms, 1) +
           " ms (the one before " + fixed(d.last_frame_ms, 1) + " ms); XMA blocks owed " + std::to_string(d.owed) +
           ", decoder in passes " + ms1(wall) + " ms (processor " + ms1(dcpu) + " ms); padding at the last write " +
           ms1(d.pad_at_write_us) + " ms, device period " + ms1(period) + " ms, buffer " +
           ms1(device::buffer_us.load(std::memory_order_relaxed)) + " ms");
}

void device_poll(State& st, uint64_t now, uint32_t owed) {
    uint64_t pad_us = 0;
    if (!device::poll_padding_us(&pad_us)) {
        st.dry.reset();
        st.last_pad_at = 0;
        return;
    }
    csv_min(kPadMinUs, pad_us);
    if (pad_us > 0) {
        if (st.dry) {
            const Dry d = *st.dry;
            st.dry.reset();
            const uint64_t wrote = device::feed_last_us.load(std::memory_order_relaxed);
            const uint64_t end = wrote > d.start ? std::min(wrote, now) : now;
            dry_out(st, d, end);
        }
        st.last_pad_at = now;
        st.last_pad_us = pad_us;
        return;
    }
    // Empty. Not counted just after the stream started (nothing written yet).
    if (st.dry || sat_sub(now, device::started_at_us.load(std::memory_order_relaxed)) < 50'000) return;
    const uint64_t start = st.last_pad_at > 0 ? std::min(st.last_pad_at + st.last_pad_us, now) : now;
    uint64_t frame;
    double running, last;
    st.frame_text(now, frame, running, last);
    st.dry = Dry{start,
                 device::feed_last_us.load(std::memory_order_relaxed),
                 device::pad_at_write_us.load(std::memory_order_relaxed),
                 owed,
                 frame,
                 running,
                 last};
}

// Samples a silent thread every 2 ms; closes the silence when it acts again.
// Returns the closed silence.
std::optional<Silence> track(State& st, Which which, uint64_t now, uint64_t last, uint32_t tid, uint64_t threshold,
                             bool live) {
    std::optional<Silence>& slot = which == kFeed ? st.feed : st.mix;
    const std::optional<Silence> open = slot;
    std::optional<Silence> out, next;
    if (open && (open->since != last || !live)) {
        Silence s = *open;
        const HANDLE h = st.handle(s.tid);
        s.ended = s.since != last ? last : now;
        s.cpu_us = st.cpu_us(sat_sub(cycles_of(h), s.cycles0));
        s.faults = sat_sub(st.faults_now, s.faults0);
        out = s;
    } else if (open) {
        Silence s = *open;
        if (sat_sub(now, s.sampled_at) >= 2'000) {
            const size_t klass = sample(st.handle(s.tid));
            ++s.samples[klass];
            s.sampled_at = now;
            if (klass == kPage) {
                csv_add(kPageWaits, 1);
                ++st.window.page_waits[which];
            }
        }
        next = s;
    } else if (live && last != 0 && tid != 0 && sat_sub(now, last) > threshold) {
        const HANDLE h = st.handle(tid);
        Silence s;
        s.since = last;
        s.tid = tid;
        s.faults0 = st.faults_now;
        s.cycles0 = cycles_of(h);
        const size_t klass = sample(h);
        ++s.samples[klass];
        s.sampled_at = now;
        if (klass == kPage) {
            csv_add(kPageWaits, 1);
            ++st.window.page_waits[which];
        }
        next = s;
    }
    slot = next;
    return out;
}

void feeder(State& st, uint64_t now) {
    const uint64_t period = device::period_us.load(std::memory_order_relaxed);
    const uint64_t threshold = std::max<uint64_t>(period * 3 / 2, 8'000);
    const uint64_t last = device::feed_last_us.load(std::memory_order_relaxed);
    const bool live = device::started.load(std::memory_order_relaxed);
    if (const auto s =
            track(st, kFeed, now, last, device::feed_tid.load(std::memory_order_relaxed), threshold, live)) {
        const uint64_t len = sat_sub(s->ended, s->since);
        ++st.window.feed_silences;
        st.window.feed_silent_long = std::max(st.window.feed_silent_long, len);
        csv_max(kFeedSilentUs, len);
        st.feed_prev = s;
    }
}

void mixer(State& st, uint64_t now, uint32_t active) {
    const uint64_t last = g_mix_last_us.load(std::memory_order_relaxed);
    if (const auto s =
            track(st, kMix, now, last, g_mix_tid.load(std::memory_order_relaxed), kMixerAwayUs, active > 0)) {
        const uint64_t len = sat_sub(s->ended, s->since);
        ++st.window.mix_silences;
        st.window.mix_silent_long = std::max(st.window.mix_silent_long, len);
    }
}

void summary(State& st) {
    const Window w = st.window;
    st.window = Window{};
    const double secs =
        std::max(std::chrono::duration<double>(Clock::now() - st.window_at).count(), 0.001);
    st.window_at = Clock::now();
    const auto by = [](const std::array<uint64_t, kCauses>& n) {
        std::string s;
        for (size_t i = 0; i < kCauses; ++i) {
            if (i) s += ", ";
            s += std::string(kCauseNames[i]) + " " + std::to_string(n[i]);
        }
        return s;
    };
    uint64_t dry_total = 0, voice_total = 0;
    for (const uint64_t n : w.dry_n) dry_total += n;
    for (const uint64_t n : w.voice_n) voice_total += n;
    log(Level::Info, kTarget,
        "audio gaps (VICIOUS_AUDIO_REPORT=gaps, last " + fixed(secs, 1) + " s): device dry-outs " +
            std::to_string(dry_total) + " (" + ms1(w.dry_us) + " ms in all, longest " + ms1(w.dry_long) +
            " ms) by cause: " + by(w.dry_n) + "; voice rings empty 5.3 ms+ " + std::to_string(voice_total) +
            " (longest " + ms1(w.voice_long) + " ms) by cause: " + by(w.voice_n) +
            "; voice rings empty under 5.3 ms (not heard) " + std::to_string(w.voice_short) + "; feeder silences " +
            std::to_string(w.feed_silences) + " (longest " + ms1(w.feed_silent_long) +
            " ms); mixer silences over 12 ms " + std::to_string(w.mix_silences) + " (longest " +
            ms1(w.mix_silent_long) + " ms); samples in a page wait: feeder " + std::to_string(w.page_waits[0]) +
            ", mixer " + std::to_string(w.page_waits[1]) + "; decoder blocked in passes " + ms1(w.blocked_us) +
            " ms; " + device::summary_text() + "; gap lines not said " + std::to_string(w.unsaid) + "; report cost " +
            fixed(double(w.cost_us) / secs, 0) + " us a second on the decoder thread over " +
            std::to_string(w.passes) + " passes, " +
            std::to_string(title_calls.exchange(0, std::memory_order_relaxed)) + " calls on the title's threads");
}

}  // namespace

// Whether VICIOUS_AUDIO_REPORT=gaps (read once; the GPU side reads the same
// variable for its frames.csv columns).
bool on() {
    static const bool v = [] {
        const auto value = env_trimmed("VICIOUS_AUDIO_REPORT");
        return value && equal_ignoring_ascii_case(*value, "gaps");
    }();
    return v;
}

uint64_t read_command() {
    const uint64_t now = now_us();
    const uint64_t prev = g_mix_last_us.exchange(now, std::memory_order_relaxed);
    if (prev != 0 && sat_sub(now, prev) > 3'000) g_burst_gap_us.store(now - prev, std::memory_order_relaxed);
    g_mix_tid.store(GetCurrentThreadId(), std::memory_order_relaxed);
    title_calls.fetch_add(1, std::memory_order_relaxed);
    return g_burst_gap_us.load(std::memory_order_relaxed);
}

void voice_refilled(uint32_t index, uint64_t since, uint64_t burst_gap) {
    const uint64_t end = now_us();
    std::lock_guard g(g_events_lock);
    g_events.push_back(VoiceGap{index, since, end, burst_gap});
}

uint64_t cycles_self() { return cycles_of(GetCurrentThread()); }

void after_pass(uint64_t start, uint64_t cycles0, uint32_t active) {
    const auto t = Clock::now();
    std::lock_guard guard(g_state_lock);
    if (!g_state) g_state.emplace();
    State& st = *g_state;
    const uint64_t end = now_us();
    st.faults_now = page_faults();
    const uint64_t cpu = st.cpu_us(sat_sub(cycles_self(), cycles0));
    st.passes[st.next % st.passes.size()] = Pass{start, end, cpu, st.faults_now};
    ++st.next;
    ++st.window.passes;
    st.window.blocked_us += sat_sub(sat_sub(end, start), cpu);
    const uint32_t owed = pass_owed.load(std::memory_order_relaxed);
    csv_max(kXmaOwed, owed);
    // Frames begun (the title's frame waits).
    const uint64_t frame = gpu::frame();
    if (frame != st.frame) {
        st.last_frame_us = sat_sub(end, st.frame_at);
        st.frame = frame;
        st.frame_at = end;
    }
    voice_gaps(st);
    device_poll(st, end, owed);
    feeder(st, end);
    mixer(st, end, active);
    st.window.cost_us += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t).count());
    if (Clock::now() - st.window_at >= std::chrono::seconds(5)) summary(st);
}

}  // namespace vicious::hle::audio::gaps
