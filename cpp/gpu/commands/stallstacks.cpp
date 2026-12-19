// Every thread's state and stack while no frame begins
// (`VICIOUS_STALL_STACKS=report`; off by default).
//
// Two runs stopped beginning frames for about 30 s and then ended themselves
// (the title's own hang abort, a write to 0 from its watchdog thread), with
// the stall report (stall.cpp) seeing no wait of ours: the stuck thread is
// one of the title's. This says, from the stall watcher (which never
// suspends itself), when no frame has begun for 5, 15 and 25 s (the title
// ends itself at 30 s), for every thread of the process:
//
// - its name, scheduler state and wait reason, how long since it last
//   waited, its priority, and its user and kernel time and context switches
//   over one second (running or blocked);
// - its stack: the thread is suspended only while its context is read and
//   its stack's live part is copied into a buffer allocated beforehand (no
//   allocation, lock or log while it is suspended), resumed at once, and the
//   copy unwound afterwards; each frame `module+offset` (the title's images
//   by their offsets), a frame in the layer's exe with the nearest hook
//   export below it;
// - what a title thread waits on where the layer's hooks see it (the HLE
//   waits and files): the object, the title's call site, since when; for an
//   event or semaphore the last thread that signalled it and when, for a
//   critical section its owner now; and the lines other modules registered
//   (`vicious_gpu_stallstacks_lines_from`: storage requests in flight).
//
// The thread that begins frames comes first, marked. The same dump, once,
// with no one-second delta, runs inside the crash report of the first fatal
// exception during a stall (`crash_lines`): the title's abort comes from its
// watchdog thread, whose own stack the crash report already prints; the
// threads it gave up on are the ones that matter.
//
// Each dump's head line has the wall clock (UTC), the last frame's age and
// the title's watchdog words (heartbeat age, pause, feed-once, open GPU
// sections, quit, kill callback: none / main-waits-for-render / other), read
// only from the image whose addresses are known. Stacks are taken at the
// mark itself; the CPU delta follows a second later.
//
// `VICIOUS_TITLE_STALL_HOLD=report|<seconds>` (off by default): during a stall
// of the title's own (no frame for 10 s, no wait of the layer's open) sets the
// title watchdog's own feed-once byte once a second, for at most the seconds
// given, and says the stall's length and what ended it; `report` only says
// what it would do. Refused (said) for an unknown image.
//
// `VICIOUS_STALL_STACKS=selftest` also dumps once 60 s after the first frame,
// with what it cost, to prove it with no stall. Off, each hook is one relaxed
// load; on, a wait the title makes notes four words in a
// slot of its thread's own.
//
// Short stalls (one long frame), under `VICIOUS_STALL_STACKS=report`: when the
// frame in progress has run `VICIOUS_STALL_STACKS_MS` (120 by default) since
// the last present, one capture of that frame: the title's main and render
// threads' stacks (and the frame-begin thread's), the layer's noted waits,
// and whether a card wait or the present call is open and for how long. At
// most one a frame and SHORT_MOST a run; a line at exit lists them.
//
// Safe for the title: a thread of ours (`vicious-stall-short`) does it; it
// suspends at most three threads, one at a time, each only for a context
// read and a copy of its stack into a buffer it allocated at its start (tens
// of microseconds); it holds no lock while one is suspended (its list is
// locked only after the resume) and neither allocates nor logs then. Which
// threads are main and render is found once, 30 s after the first present,
// between long frames (names, and the render loop's return addresses in each
// thread's stack: one brief suspend per thread).
//
// Per frame (frames.csv, three columns): the longest single card wait, all
// card waits, and the present call, in ms (HEADER).

// (structures aligned to a cache line each: the padding is the point)
#pragma warning(disable : 4324)
#include "gpu/commands/stall.h"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <charconv>
#include <cstring>
#include <format>
#include <mutex>
#include <thread>
#include <tuple>

#include "bridge/gpustall.h"
#include "gpu/common.h"

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::stallstacks";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;
using std::chrono::duration_cast;
using std::chrono::microseconds;
using std::chrono::milliseconds;
using std::chrono::nanoseconds;
using std::chrono::seconds;

std::string trimmed(std::string_view v) {
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t' || v.front() == '\r' || v.front() == '\n'))
        v.remove_prefix(1);
    while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r' || v.back() == '\n'))
        v.remove_suffix(1);
    return std::string(v);
}

std::string join(const std::vector<std::string>& parts, std::string_view with, size_t most = SIZE_MAX) {
    std::string out;
    for (size_t i = 0; i < parts.size() && i < most; i++) {
        if (i > 0) out += with;
        out += parts[i];
    }
    return out;
}

std::string utf8_of(const wchar_t* text, size_t n) {
    if (!text || n == 0) return std::string();
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, int(n), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(bytes > 0 ? bytes : 0), '\0');
    if (bytes > 0) WideCharToMultiByte(CP_UTF8, 0, text, int(n), out.data(), bytes, nullptr, nullptr);
    return out;
}

uint64_t ms_of(nanoseconds d) { return uint64_t(duration_cast<milliseconds>(d).count()); }

// ---------------------------------------------------------------- switch

constexpr uint8_t OFF = 0;
constexpr uint8_t REPORT = 1;
constexpr uint8_t SELFTEST = 2;

uint8_t mode() {
    static const uint8_t m = [] {
        const std::string v = trimmed(env("VICIOUS_STALL_STACKS"));
        const uint8_t picked = v == "report" || v == "1" ? REPORT : v == "selftest" ? SELFTEST : OFF;
        if (picked != OFF)
            logf(Level::Info, TARGET,
                 "stall stacks (VICIOUS_STALL_STACKS={}): every thread's state and stack when no frame has begun for "
                 "5, 15 and 25 s, and a capture of each long frame{}",
                 v, picked == SELFTEST ? "; once more 60 s after the first frame" : "");
        return picked;
    }();
    return m;
}

bool on() { return mode() != OFF; }

// The stall watcher's clock.
Clock::time_point epoch() {
    static const Clock::time_point at = Clock::now();
    return at;
}
uint64_t now_us() { return uint64_t(duration_cast<microseconds>(Clock::now() - epoch()).count()); }
uint64_t now_ms() { return now_us() / 1000; }

// ------------------------------------------------------- title waits

// What a title thread waits on, as a hook of the layer saw it (the numbers
// of the C exports' `Wait`).
enum class TitleWait : uint32_t {
    None = 0,
    // WaitForSingleObject(Ex) (object: the handle; arg: the time-out).
    Single,
    // WaitForMultipleObjects (object: the handle array; arg: count | all << 32).
    Multiple,
    // EnterCriticalSection, the section held by another thread.
    CriticalSection,
    // AcquireSRWLockExclusive, the lock held.
    SrwExclusive,
    // Sleep (arg: the milliseconds).
    Sleep,
    // ReadFile (object: the file; arg: the bytes asked).
    ReadFile,
};
constexpr const char* WAIT_NAMES[7] = {"None", "Single", "Multiple", "CriticalSection", "SrwExclusive", "Sleep",
                                       "ReadFile"};
TitleWait wait_from(uint32_t n) { return n < 7 ? TitleWait(n) : TitleWait::None; }

constexpr size_t WAIT_SLOTS = 1024;

struct alignas(64) WaitSlot {
    std::atomic<uint32_t> thread{0};
    std::atomic<uint32_t> kind{0};
    std::atomic<uint64_t> object{0};
    std::atomic<uint64_t> arg{0};
    std::atomic<uint64_t> caller{0};
    std::atomic<uint64_t> since{0};
};

WaitSlot WAITS[WAIT_SLOTS];
std::atomic<size_t> WAITS_TAKEN{0};
thread_local uint32_t MY_WAIT = UINT32_MAX;

WaitSlot* wait_slot() {
    if (MY_WAIT == UINT32_MAX) {
        const uint32_t i = uint32_t(std::min(WAITS_TAKEN.fetch_add(1, RELAXED), WAIT_SLOTS));
        if (i < WAIT_SLOTS) WAITS[i].thread.store(GetCurrentThreadId(), RELAXED);
        MY_WAIT = i;
    }
    return MY_WAIT < WAIT_SLOTS ? &WAITS[MY_WAIT] : nullptr;
}

// A title thread begins a wait of `kind` on `object` from `caller` (the
// return address into the title): noted in its slot until the end puts back
// the kind it held (`before`).
size_t title_wait(uint32_t kind, size_t object, uint64_t arg, size_t caller, uint32_t* before) {
    if (!on()) return 0;
    WaitSlot* s = wait_slot();
    if (!s) return 0;
    *before = s->kind.load(RELAXED);
    s->object.store(object, RELAXED);
    s->arg.store(arg, RELAXED);
    s->caller.store(caller, RELAXED);
    s->since.store(now_ms(), RELAXED);
    s->kind.store(uint32_t(wait_from(kind)), RELAXED);
    return reinterpret_cast<size_t>(s);
}

// Last signal of an object (SetEvent, ReleaseSemaphore): its handle, the
// signalling thread and caller, when; by the handle's hash.
std::atomic<uint64_t> SIGNAL[STALL_SIGNALS][4];

// A title thread signals `object` from `caller`.
void signalled(size_t object, size_t caller) {
    if (!on()) return;
    auto& s = SIGNAL[signal_index(object)];
    s[0].store(object, RELAXED);
    s[1].store(GetCurrentThreadId(), RELAXED);
    s[2].store(caller, RELAXED);
    s[3].store(now_ms(), RELAXED);
}

// Failed ReadFile calls (the title retries a failed synchronous read
// forever): count, last error, when.
std::atomic<uint64_t> READ_FAILS[3];

void read_failed(uint32_t error) {
    if (!on()) return;
    READ_FAILS[0].fetch_add(1, RELAXED);
    READ_FAILS[1].store(error, RELAXED);
    READ_FAILS[2].store(now_ms(), RELAXED);
}

// -------------------------------------------------- registered sources

constexpr size_t LINES_MOST = 8;
struct Lines {
    std::atomic<vicious_gpu_lines_maker> make{nullptr};
    std::atomic<void*> ctx{nullptr};
};
Lines LINES[LINES_MOST];
std::atomic<size_t> LINES_TAKEN{0};

// The layer's hook exports (entry, name), to name frames in the layer.
std::atomic<bool> NAMES_SET{false};
std::atomic<bool> NAMES_READY{false};
vicious_gpu_names_maker NAMES_MAKE = nullptr;
void* NAMES_CTX = nullptr;

// The thread that begins frames (stall's start, each frame).
std::atomic<uint32_t> FRAME_THREAD{0};

// -------------------------------------------------------- the title image

// The title image the watchdog words are read from: its base when its hash
// is the one whose addresses are known, else 0.
std::atomic<size_t> TITLE_BASE{0};
// The hash given when it was not the known one (said by the hold).
std::mutex TITLE_OTHER_LOCK;
std::string& TITLE_OTHER = *new std::string();
bool TITLE_OTHER_SET = false;
// The image whose watchdog addresses are known.
constexpr std::string_view KNOWN_IMAGE = "b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93";

// The title's watchdog words (image offsets, `Thread_Watchdog1Hz`
// 0x142215a60): heartbeat (a QPC value) qword, pause byte (bit 0), feed-once
// byte (bit 0), open GPU-work sections dword, quit byte, kill callback qword.
constexpr size_t WD_HEARTBEAT = 0x71b6338;
constexpr size_t WD_PAUSE = 0x71b6330;
constexpr size_t WD_FEED = 0x71b6331;
constexpr size_t WD_SECTIONS = 0x71b6334;
constexpr size_t WD_QUIT = 0x71b6340;
constexpr size_t WD_CALLBACK = 0x71b6348;
// The callback `Frame_KickRenderAndWait` sets around the main thread's wait
// for the render thread (0x1423cf620).
constexpr size_t CB_RENDER_WAIT = 0x23cf620;
// Return addresses in the render thread's loop (0x1423cf104, 0x1423cf2d3,
// 0x1423cf4f2), seen in its stack each frame.
constexpr size_t RENDER_LOOP[3] = {0x23cf104, 0x23cf2d3, 0x23cf4f2};

std::optional<std::string> title_other() {
    std::lock_guard<std::mutex> hold(TITLE_OTHER_LOCK);
    if (!TITLE_OTHER_SET) return std::nullopt;
    return TITLE_OTHER;
}

// The word at `at` if its page is committed and readable.
std::optional<uint64_t> read_word(size_t at) {
    if (at == 0 || at % 8 != 0) return std::nullopt;
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof(info)) == 0) return std::nullopt;
    if (info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0 || info.Protect == 0)
        return std::nullopt;
    // Committed and readable, checked above; an aligned word stays in its page.
    return *reinterpret_cast<const volatile uint64_t*>(at);
}

// The watchdog words as one text.
std::string watchdog_text() {
    const size_t base = TITLE_BASE.load(RELAXED);
    if (base == 0) {
        if (auto h = title_other())
            return std::format("title watchdog: not read (image {} is not the known one)", *h);
        return "title watchdog: not read (no title image given)";
    }
    const auto hb = read_word(base + WD_HEARTBEAT);
    const auto bytes = read_word(base + WD_PAUSE);
    const auto quit = read_word(base + WD_QUIT);
    const auto cb = read_word(base + WD_CALLBACK);
    if (!hb || !bytes || !quit || !cb) return "title watchdog: words not readable";
    LARGE_INTEGER now{}, freq{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    const std::string age =
        freq.QuadPart > 0
            ? std::format("{:.2f} s", double(int64_t(uint64_t(now.QuadPart) - *hb)) / double(freq.QuadPart))
            : std::string("?");
    const size_t c = size_t(*cb);
    std::string callback;
    if (c == 0)
        callback = "none (the main thread is in no wait the title guards)";
    else if (c == base + CB_RENDER_WAIT)
        callback = "main-waits-for-render";
    else
        callback = std::format("other ({})", c > base ? std::format("title+{:#x}", c - base) : std::format("{:#x}", c));
    return std::format(
        "title watchdog: heartbeat age {}, pause {}, feed-once {}, open GPU sections {}, quit {}, kill callback {}", age,
        *bytes & 1, (*bytes >> ((WD_FEED - WD_PAUSE) * 8)) & 1, uint32_t(*bytes >> ((WD_SECTIONS - WD_PAUSE) * 8)),
        *quit & 1, callback);
}

// The wall clock in UTC, to the millisecond.
std::string utc_now() {
    int64_t all = duration_cast<milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    if (all < 0) all = 0;
    const int64_t secs = all / 1000, ms = all % 1000;
    const int64_t days = secs / 86400, rest = secs % 86400;
    const Civil c = civil_from_days(days);
    return std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03} UTC", c.year, c.month, c.day, rest / 3600,
                       rest / 60 % 60, rest % 60, ms);
}

// -------------------------------------------------------- the hold

// VICIOUS_TITLE_STALL_HOLD: 0 off, UINT64_MAX report, else the most seconds
// to feed.
uint64_t hold() {
    static const uint64_t h = [] {
        const std::string v = trimmed(env("VICIOUS_TITLE_STALL_HOLD"));
        uint64_t n = 0;
        if (v == "report") {
            n = UINT64_MAX;
        } else if (!v.empty()) {
            const auto [end, err] = std::from_chars(v.data(), v.data() + v.size(), n);
            if (err != std::errc() || end != v.data() + v.size()) n = 0;
        }
        if (n != 0)
            logf(Level::Info, TARGET, "title stall hold (VICIOUS_TITLE_STALL_HOLD): {}",
                 n == UINT64_MAX ? std::string("report: says what it would do, feeds nothing")
                                 : std::format("feeds the title's watchdog for at most {} s of a stall of its own", n));
        return n;
    }();
    return h;
}

// Whether the stall watcher has work here (either switch on).
bool watching() { return on() || hold() != 0; }

// A title-side stall is held from this long without a frame.
constexpr nanoseconds HOLD_FROM = seconds(10);

struct Hold {
    // Feeding (or, in report, would be) since the stall reached HOLD_FROM.
    bool active = false;
    uint64_t feeds = 0;
    std::optional<Clock::time_point> last;
    bool bound_said = false;
    bool refused_said = false;
};

// Each tick: during a stall of the title's own (no frame for HOLD_FROM, no
// wait of the layer's open), sets the title's feed-once byte once a second,
// for at most the switch's seconds; says the stall's length and what ended
// it.
void hold_tick(Hold& h, uint64_t frame, nanoseconds stalled) {
    const uint64_t bound = hold();
    if (bound == 0) return;
    const bool report = bound == UINT64_MAX;
    const uint64_t stalled_s = uint64_t(duration_cast<seconds>(stalled).count());
    if (stalled.count() == 0) {
        if (h.active) {
            logf(Level::Warn, TARGET,
                 "title stall hold: frames resumed after the stall of the title's own (frame {}); {} feeds{}", frame,
                 h.feeds, report ? " would have been made (report)" : " made");
            to_stalls_log({std::format("{} title stall hold: frames resumed, {} feeds", utc_now(), h.feeds)});
        }
        const bool refused = h.refused_said;
        h = Hold{};
        h.refused_said = refused;
        return;
    }
    if (stalled < HOLD_FROM || stall_wait_open()) return;
    const size_t base = TITLE_BASE.load(RELAXED);
    if (base == 0) {
        if (!h.refused_said) {
            h.refused_said = true;
            const auto other = title_other();
            logf(Level::Warn, TARGET, "title stall hold: refused: {}",
                 other ? std::format("image {} is not the known one", *other) : std::string("no title image given"));
        }
        return;
    }
    const uint64_t held_s = uint64_t(duration_cast<seconds>(stalled - HOLD_FROM).count());
    if (!h.active) {
        h.active = true;
        logf(Level::Warn, TARGET,
             "title stall hold: a stall of the title's own ({} s, frame {}, no wait of ours open): {} the watchdog's "
             "feed-once byte once a second for at most {} s; {}",
             stalled_s, frame, report ? "would set (report)" : "setting", report ? 0 : bound, watchdog_text());
    }
    if (!report && held_s >= bound) {
        if (!h.bound_said) {
            h.bound_said = true;
            logf(Level::Warn, TARGET,
                 "title stall hold: bound of {} s reached after {} s without a frame; feeding stops, the title's "
                 "watchdog ends the run about 30 s on",
                 bound, stalled_s);
            to_stalls_log({std::format("{} title stall hold: bound {} s reached at {} s", utc_now(), bound, stalled_s)});
        }
        return;
    }
    if (h.last && Clock::now() - *h.last < seconds(1)) return;
    h.last = Clock::now();
    h.feeds++;
    if (!report) {
        // The known image's feed-once byte (a writable data byte the watchdog
        // reads and clears each second); set as its own event 0x25 handler
        // sets it.
        std::atomic_ref<uint8_t>(*reinterpret_cast<uint8_t*>(base + WD_FEED)).fetch_or(1, RELAXED);
    }
    if (h.feeds % 10 == 1)
        logf(Level::Warn, TARGET, "title stall hold: {} s without a frame, {} feeds{}; {}", stalled_s, h.feeds,
             report ? " (report: none made)" : "", watchdog_text());
}

// ---------------------------------------------- threads of the process

using QueryThread = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
using QuerySystem = LONG(NTAPI*)(ULONG, PVOID, ULONG, PULONG);

struct Ntdll {
    QueryThread query_thread;
    QuerySystem query_system;
};

const Ntdll* ntdll() {
    static const std::optional<Ntdll> nt = []() -> std::optional<Ntdll> {
        HMODULE module = GetModuleHandleW(L"ntdll.dll");
        if (!module) return std::nullopt;
        FARPROC thread = GetProcAddress(module, "NtQueryInformationThread");
        FARPROC system = GetProcAddress(module, "NtQuerySystemInformation");
        if (!thread || !system) return std::nullopt;
        return Ntdll{reinterpret_cast<QueryThread>(reinterpret_cast<void*>(thread)),
                     reinterpret_cast<QuerySystem>(reinterpret_cast<void*>(system))};
    }();
    return nt ? &*nt : nullptr;
}

// A thread as the system's process list has it.
struct ThreadInfo {
    uint32_t id = 0;
    // 100 ns units.
    uint64_t kernel = 0;
    uint64_t user = 0;
    // The tick the thread last began to wait.
    uint32_t wait_tick = 0;
    int32_t priority = 0;
    int32_t base_priority = 0;
    uint32_t switches = 0;
    uint32_t state = 0;
    uint32_t reason = 0;

    std::string state_text() const {
        static constexpr const char* STATES[10] = {
            "initialized", "ready",      "RUNNING",        "standby",   "terminated",
            "waiting",     "transition", "deferred-ready", "gate-wait", "waiting-for-swap",
        };
        static constexpr const char* REASONS[39] = {
            "Executive",       "FreePage",          "PageIn",          "PoolAllocation",   "DelayExecution",
            "Suspended",       "UserRequest",       "WrExecutive",     "WrFreePage",       "WrPageIn",
            "WrPoolAllocation", "WrDelayExecution", "WrSuspended",     "WrUserRequest",    "WrEventPair",
            "WrQueue",         "WrLpcReceive",      "WrLpcReply",      "WrVirtualMemory",  "WrPageOut",
            "WrRendezvous",    "WrKeyedEvent",      "WrTerminated",    "WrProcessInSwap",  "WrCpuRateControl",
            "WrCalloutStack",  "WrKernel",          "WrResource",      "WrPushLock",       "WrMutex",
            "WrQuantumEnd",    "WrDispatchInt",     "WrPreempted",     "WrYieldExecution", "WrFastMutex",
            "WrGuardedMutex",  "WrRundown",         "WrAlertByThreadId", "WrDeferredPreempt",
        };
        const char* s = state < 10 ? STATES[state] : "state?";
        if (state == 5) return std::format("{} ({})", s, reason < 39 ? REASONS[reason] : "reason?");
        return s;
    }

    // How long since the thread last began to wait, from the system's tick
    // (KUSER_SHARED_DATA's tick count and multiplier).
    std::string waited_text() const {
        if (wait_tick == 0) return "?";
        // KUSER_SHARED_DATA is mapped read-only at 0x7ffe0000 in every
        // process: TickCountMultiplier at +4, TickCount at +0x320.
        const uint32_t multiplier = *reinterpret_cast<const volatile uint32_t*>(size_t(0x7ffe0004));
        const uint32_t now = *reinterpret_cast<const volatile uint32_t*>(size_t(0x7ffe0320));
        const uint32_t ticks = now - wait_tick;
        const uint64_t ms = (uint64_t(ticks) * uint64_t(multiplier)) >> 24;
        if (multiplier == 0 || ms > 86400000) return "?";
        return std::format("{} ms ago", ms);
    }
};

// This process's threads from NtQuerySystemInformation
// (SystemProcessInformation; SYSTEM_PROCESS_INFORMATION is 0x100 bytes, then
// its SYSTEM_THREAD_INFORMATION entries of 0x50).
std::optional<std::vector<ThreadInfo>> threads() {
    const Ntdll* nt = ntdll();
    if (!nt) return std::nullopt;
    const uint64_t pid = GetCurrentProcessId();
    size_t size = size_t(4) << 20;
    std::vector<uint64_t> buf;
    for (;;) {
        buf.assign(size / 8, 0);
        ULONG need = 0;
        const LONG status = nt->query_system(5, buf.data(), ULONG(size), &need);
        if (status == 0) break;
        // STATUS_INFO_LENGTH_MISMATCH
        if (uint32_t(status) != 0xC0000004u || size >= (size_t(64) << 20)) return std::nullopt;
        size = std::max(size_t(need) + (size_t(1) << 20), size * 2);
    }
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(buf.data());
    auto at = [&](size_t off) {
        uint64_t v;
        std::memcpy(&v, bytes + off, 8);
        return v;
    };
    auto at32 = [&](size_t off) {
        uint32_t v;
        std::memcpy(&v, bytes + off, 4);
        return v;
    };
    size_t off = 0;
    for (;;) {
        if (off + 0x100 > size) return std::nullopt;
        const size_t next = at32(off);
        const size_t count = at32(off + 4);
        if (at(off + 0x50) == pid) {
            std::vector<ThreadInfo> list;
            list.reserve(count);
            for (size_t i = 0; i < count; i++) {
                const size_t t = off + 0x100 + i * 0x50;
                if (t + 0x50 > size) break;
                ThreadInfo info;
                info.kernel = at(t);
                info.user = at(t + 8);
                info.wait_tick = at32(t + 0x18);
                info.id = uint32_t(at(t + 0x30));
                info.priority = int32_t(at32(t + 0x38));
                info.base_priority = int32_t(at32(t + 0x3c));
                info.switches = at32(t + 0x40);
                info.state = at32(t + 0x44);
                info.reason = at32(t + 0x48);
                list.push_back(info);
            }
            return list;
        }
        if (next == 0) return std::nullopt;
        off += next;
    }
}

// ----------------------------------------------------------- the dump

struct Health {
    size_t threads = 0;
    size_t stacks = 0;
    uint64_t suspends = 0;
    uint64_t longest_us = 0;
    uint64_t total_us = 0;
    uint64_t suspend_failed = 0;
    uint64_t context_failed = 0;
};

// Frames kept per thread.
constexpr size_t MAX_FRAMES = 48;
// Stack bytes copied per thread; a slack of zeros after it covers the reads
// of a frame that ends past the copy.
constexpr size_t COPY = size_t(256) << 10;
constexpr size_t SLACK = size_t(64) << 10;

struct Module {
    size_t base = 0;
    size_t size = 0;
    std::string name;
};

// The loaded modules from the loader's list, read without its lock (a stuck
// thread may hold it).
std::vector<Module> modules() {
    std::vector<Module> list;
    // The PEB's loader data and its in-load-order list (LDR_DATA_TABLE_ENTRY:
    // DllBase +0x30, SizeOfImage +0x40, BaseDllName +0x58: length, then the
    // buffer at +0x60); read as it stands.
    const size_t peb = size_t(__readgsqword(0x60));
    const size_t ldr = *reinterpret_cast<const size_t*>(peb + 0x18);
    if (ldr == 0) return list;
    const size_t head = ldr + 0x10;
    size_t link = *reinterpret_cast<const size_t*>(head);
    while (link != head && link != 0 && list.size() < 2048) {
        Module m;
        m.base = *reinterpret_cast<const size_t*>(link + 0x30);
        m.size = *reinterpret_cast<const uint32_t*>(link + 0x40);
        const size_t len = *reinterpret_cast<const uint16_t*>(link + 0x58) / 2;
        const wchar_t* text = *reinterpret_cast<const wchar_t* const*>(link + 0x60);
        m.name = utf8_of(text, len);
        list.push_back(std::move(m));
        link = *reinterpret_cast<const size_t*>(link);
    }
    return list;
}

struct Caught;
Caught catch_threads();

// Modules and hook names, to name addresses.
struct Places {
    std::vector<Module> modules;
    std::optional<size_t> own;
    std::vector<std::pair<size_t, std::string>> names;

    static Places make() {
        Places p;
        p.modules = commands::modules();
        const size_t me = reinterpret_cast<size_t>(&catch_threads);
        for (size_t i = 0; i < p.modules.size(); i++) {
            if (me >= p.modules[i].base && me < p.modules[i].base + p.modules[i].size) {
                p.own = i;
                break;
            }
        }
        if (NAMES_READY.load(std::memory_order_acquire)) {
            NAMES_MAKE(
                NAMES_CTX,
                [](void* ctx, size_t entry, const uint8_t* name, size_t len) {
                    static_cast<std::vector<std::pair<size_t, std::string>>*>(ctx)->emplace_back(
                        entry, std::string(reinterpret_cast<const char*>(name), name ? len : 0));
                },
                &p.names);
        }
        std::sort(p.names.begin(), p.names.end());
        return p;
    }

    std::string locate(uint64_t at) const {
        const size_t pc = size_t(at);
        for (size_t i = 0; i < modules.size(); i++) {
            const Module& m = modules[i];
            if (pc < m.base || pc >= m.base + m.size) continue;
            std::string s = std::format("{}+{:#x}", m.name, pc - m.base);
            if (own && *own == i) {
                const size_t k = size_t(std::partition_point(names.begin(), names.end(),
                                                             [&](const auto& n) { return n.first <= pc; }) -
                                        names.begin());
                if (k > 0 && pc - names[k - 1].first < 0x4000)
                    s += std::format(" (nearest hook below: {}+{:#x})", names[k - 1].second, pc - names[k - 1].first);
            }
            return s;
        }
        return std::format("{:#x}", pc);
    }
};

// One thread as caught at the mark.
struct Caught1 {
    ThreadInfo info;
    std::string name;
    size_t start = 0;
    std::vector<uint64_t> frames;
    // Why there is no stack (null: the frames are it).
    const char* error = nullptr;
    std::string ours;
    std::string theirs;
};

struct Caught {
    Places places;
    std::vector<Caught1> threads;
    uint32_t frame_thread = 0;
    std::string submitting;
    Health health;
    // Lines of registered modules and the read failures, at the mark.
    std::vector<std::string> extra;
    Clock::duration took{};
};

std::string description(HANDLE thread) {
    PWSTR name = nullptr;
    if (FAILED(GetThreadDescription(thread, &name)) || !name) return std::string();
    size_t len = 0;
    while (len < 256 && name[len] != 0) len++;
    std::string text = utf8_of(name, len);
    LocalFree(name);
    return text;
}

size_t start_of(HANDLE thread) {
    const Ntdll* nt = ntdll();
    if (!nt) return 0;
    size_t start = 0;
    // ThreadQuerySetWin32StartAddress (9): one pointer.
    nt->query_thread(thread, 9, &start, 8, nullptr);
    return start;
}

// Unwinds a thread's stack from its copy: register values that point into
// the copied range are moved into the copy, before each step and after it (a
// frame register popped from the stack holds the original address).
void unwind_copy(const CONTEXT& context, const std::vector<uint64_t>& copy, size_t copied,
                 std::vector<uint64_t>& frames) {
    CONTEXT c = context;
    const uint64_t orig = c.Rsp;
    const uint64_t base = reinterpret_cast<uint64_t>(copy.data());
    const uint64_t end = base + copied;
    auto moved = [&](uint64_t v) { return v >= orig && v < orig + copied ? v - orig + base : v; };
    auto relocate = [&](CONTEXT& x) {
        for (DWORD64* r : {&x.Rsp, &x.Rbp, &x.Rbx, &x.Rsi, &x.Rdi, &x.R12, &x.R13, &x.R14, &x.R15}) *r = moved(*r);
    };
    frames.push_back(c.Rip);
    if (copied == 0) return;
    relocate(c);
    while (frames.size() < MAX_FRAMES) {
        if (c.Rsp < base || c.Rsp + 8 > end) break;
        DWORD64 image = 0;
        PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry(c.Rip, &image, nullptr);
        if (!entry) {
            // Rsp is inside the copy.
            c.Rip = *reinterpret_cast<const uint64_t*>(c.Rsp);
            c.Rsp += 8;
        } else {
            // The context is ours and its stack reads land in the copy (or
            // its zeroed slack).
            PVOID data = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, entry, &c, &data, &frame, nullptr);
        }
        relocate(c);
        if (c.Rip == 0) break;
        frames.push_back(c.Rip);
    }
}

// Suspends `thread`, reads its context and copies its stack's live part into
// `copy`, resumes it; then unwinds the copy into `frames`. Null, or why not.
const char* capture(HANDLE thread, std::vector<uint64_t>& copy, std::vector<uint64_t>& frames, Health& h) {
    const Ntdll* nt = ntdll();
    if (!nt) return "ntdll functions not found";
    size_t info[6] = {};
    // THREAD_BASIC_INFORMATION (0x30 bytes) into `info`.
    const LONG status = nt->query_thread(thread, 0, info, 0x30, nullptr);
    const size_t teb = info[1];
    if (status != 0 || teb == 0) return "no TEB";
    // The TEB of a live thread of this process: NT_TIB's stack base at +8,
    // its limit at +0x10.
    const uint64_t high = *reinterpret_cast<const volatile uint64_t*>(teb + 8);
    const uint64_t low = *reinterpret_cast<const volatile uint64_t*>(teb + 0x10);
    CONTEXT context{};
    context.ContextFlags = CONTEXT_FULL;
    size_t copied = 0;
    const auto began = Clock::now();
    // Between suspend and resume: a context read, a copy into memory
    // allocated before, a clock read; no allocation, lock or log.
    if (SuspendThread(thread) == DWORD(-1)) {
        h.suspend_failed++;
        return "suspend refused";
    }
    const bool got = GetThreadContext(thread, &context) != 0;
    if (got) {
        const uint64_t rsp = context.Rsp;
        if (rsp % 8 == 0 && rsp >= low && rsp < high) {
            copied = size_t(std::min<uint64_t>(high - rsp, COPY));
            std::memcpy(copy.data(), reinterpret_cast<const void*>(rsp), copied);
        }
    }
    ResumeThread(thread);
    const uint64_t us = uint64_t(duration_cast<microseconds>(Clock::now() - began).count());
    h.suspends++;
    h.total_us += us;
    h.longest_us = std::max(h.longest_us, us);
    if (!got) {
        h.context_failed++;
        return "context not read";
    }
    const size_t slack = std::min(copied / 8 + SLACK / 8, copy.size());
    std::fill(copy.begin() + ptrdiff_t(copied / 8), copy.begin() + ptrdiff_t(slack), 0);
    unwind_copy(context, copy, copied, frames);
    return nullptr;
}

std::string signal_text(size_t object, const Places& places) {
    const auto& s = SIGNAL[signal_index(object)];
    const uint64_t thread = s[1].load(RELAXED), caller = s[2].load(RELAXED), at = s[3].load(RELAXED);
    if (s[0].load(RELAXED) != object || at == 0) return ", no signal of it seen";
    const uint64_t now = now_ms();
    return std::format(", last signalled by thread {} \"{}\" from {} {} ms ago", thread, thread_name(uint32_t(thread)),
                       places.locate(caller), now > at ? now - at : 0);
}

// The title wait noted for `thread`, with what is known of its object.
std::string title_wait_text(uint32_t thread, const Places& places) {
    const size_t n = std::min(WAITS_TAKEN.load(RELAXED), WAIT_SLOTS);
    const WaitSlot* s = nullptr;
    for (size_t i = 0; i < n; i++) {
        if (WAITS[i].thread.load(RELAXED) == thread) {
            s = &WAITS[i];
            break;
        }
    }
    if (!s) return std::string();
    const TitleWait kind = wait_from(s->kind.load(RELAXED));
    if (kind == TitleWait::None) return std::string();
    const size_t object = size_t(s->object.load(RELAXED));
    const uint64_t arg = s->arg.load(RELAXED);
    const uint64_t now = now_ms(), since = s->since.load(RELAXED);
    std::string text = std::format("; title wait: {} on {:#x} (arg {:#x}) from {} for {} ms", WAIT_NAMES[size_t(kind)],
                                   object, arg, places.locate(s->caller.load(RELAXED)), now > since ? now - since : 0);
    switch (kind) {
    case TitleWait::Single:
        text += signal_text(object, places);
        break;
    case TitleWait::Multiple: {
        const size_t count = size_t(std::min<uint64_t>(arg & 0xffffffffu, 8));
        for (size_t i = 0; i < count; i++) {
            if (auto h = read_word(object + 8 * i))
                text += std::format(" [{}: {:#x}{}]", i, *h, signal_text(size_t(*h), places));
        }
        break;
    }
    case TitleWait::CriticalSection: {
        // RTL_CRITICAL_SECTION: LockCount +8, RecursionCount +0xc,
        // OwningThread +0x10.
        const auto counts = read_word(object + 8);
        const auto owner = read_word(object + 0x10);
        if (counts && owner) {
            const uint32_t o = uint32_t(*owner);
            text += std::format(", owner thread {} \"{}\" (lock count {}, recursion {})", o, thread_name(o),
                                int32_t(uint32_t(*counts)), int32_t(uint32_t(*counts >> 32)));
        }
        break;
    }
    case TitleWait::SrwExclusive:
        if (auto word = read_word(object)) text += std::format(", lock word {:#x}", *word);
        break;
    default:
        break;
    }
    return text;
}

// Every thread's state, waits and stack now.
Caught catch_threads() {
    const auto began = Clock::now();
    Health h;
    const uint32_t me = GetCurrentThreadId();
    Places places = Places::make();
    const std::vector<ThreadInfo> now = threads().value_or(std::vector<ThreadInfo>{});
    const uint32_t frame_thread = FRAME_THREAD.load(RELAXED);
    h.threads = now.size();
    // Allocated before any thread is suspended.
    std::vector<uint64_t> copy((COPY + SLACK) / 8, 0);
    std::vector<Caught1> list;
    list.reserve(now.size());
    for (const ThreadInfo& t : now) {
        Caught1 c;
        c.info = t;
        if (auto n = stall_noted(t.id)) c.ours = "; layer wait: " + *n;
        c.theirs = title_wait_text(t.id, places);
        HANDLE handle = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, t.id);
        if (handle) {
            c.name = description(handle);
            c.start = start_of(handle);
        }
        if (!handle) {
            c.error = "not opened";
        } else if (t.id == me) {
            c.error = "this thread: not suspended";
        } else {
            c.frames.reserve(MAX_FRAMES);
            c.error = capture(handle, copy, c.frames, h);
        }
        if (!c.error) h.stacks++;
        if (handle) CloseHandle(handle);
        list.push_back(std::move(c));
    }
    std::vector<std::string> extra;
    const uint64_t fails = READ_FAILS[0].load(RELAXED);
    if (fails > 0) {
        const uint64_t at = READ_FAILS[2].load(RELAXED), now_at = now_ms();
        extra.push_back(std::format("stall stacks: title ReadFile failures {}, last error {} {} ms ago", fails,
                                    READ_FAILS[1].load(RELAXED), now_at > at ? now_at - at : 0));
    }
    const size_t registered = std::min(LINES_TAKEN.load(RELAXED), LINES_MOST);
    for (size_t i = 0; i < registered; i++) {
        const vicious_gpu_lines_maker make = LINES[i].make.load(std::memory_order_acquire);
        if (!make) continue;
        try {
            make(
                LINES[i].ctx.load(RELAXED),
                [](void* ctx, const uint8_t* text, size_t len) {
                    static_cast<std::vector<std::string>*>(ctx)->push_back(
                        "stall stacks: " + std::string(reinterpret_cast<const char*>(text), text ? len : 0));
                },
                &extra);
        } catch (...) {
        }
    }
    extra.push_back("stall stacks: audio/XMA work: no state of it is registered with this report");
    Caught out;
    out.places = std::move(places);
    out.threads = std::move(list);
    out.frame_thread = frame_thread;
    out.submitting = host_submitting_now();
    out.health = h;
    out.extra = std::move(extra);
    out.took = Clock::now() - began;
    return out;
}

// The caught threads as lines: the frame-begin, main and render threads
// first, marked; with `after`, each thread's CPU over the second since.
template <typename Out>
void render(std::string_view why, const Caught& c, const std::vector<ThreadInfo>* after, Out&& out) {
    const size_t base = TITLE_BASE.load(RELAXED);
    auto is_render = [&](const Caught1& t) {
        if (base == 0 || t.error) return false;
        for (uint64_t pc : t.frames)
            for (size_t o : RENDER_LOOP)
                if (size_t(pc) == base + o) return true;
        return false;
    };
    auto rank = [&](const Caught1& t) {
        if (t.info.id == c.frame_thread) return 0;
        if (t.name == "title-main") return 1;
        if (is_render(t)) return 2;
        return 3;
    };
    std::vector<const Caught1*> order;
    for (const Caught1& t : c.threads) order.push_back(&t);
    std::stable_sort(order.begin(), order.end(), [&](const Caught1* a, const Caught1* b) {
        return std::make_pair(rank(*a), a->info.id) < std::make_pair(rank(*b), b->info.id);
    });
    out(std::format("stall stacks: {}: {} threads; frame-begin thread {}; {}", why, order.size(), c.frame_thread,
                    c.submitting));
    for (const Caught1* tp : order) {
        const Caught1& t = *tp;
        std::string marks;
        if (t.info.id == c.frame_thread) marks += " <<< FRAME-BEGIN THREAD";
        if (t.name == "title-main") marks += " <<< TITLE MAIN THREAD";
        if (is_render(t)) marks += " <<< TITLE RENDER THREAD";
        std::string delta;
        if (after) {
            for (const ThreadInfo& a : *after) {
                if (a.id != t.info.id) continue;
                const ThreadInfo& b = t.info;
                const uint64_t user = a.user > b.user ? a.user - b.user : 0;
                const uint64_t kernel = a.kernel > b.kernel ? a.kernel - b.kernel : 0;
                const uint32_t switches = a.switches - b.switches;
                delta = std::format("; over the next 1 s: user {:.1f} ms, kernel {:.1f} ms, {} switches ({}), then {}",
                                    double(user) / 1e4, double(kernel) / 1e4, switches,
                                    user + kernel > 100000 ? "RUNNING"
                                    : switches > 0         ? "waking"
                                                           : "BLOCKED",
                                    a.state_text());
                break;
            }
        }
        out(std::format("stall stacks: thread {} \"{}\"{}: {} prio {}/{}, last waited {}{}; start {}{}{}", t.info.id,
                        t.name, marks, t.info.state_text(), t.info.priority, t.info.base_priority, t.info.waited_text(),
                        delta, c.places.locate(t.start), t.ours, t.theirs));
        if (!t.error) {
            for (size_t i = 0; i < t.frames.size(); i++)
                out(std::format("    #{:<2} {}", i, c.places.locate(t.frames[i])));
        } else {
            out(std::format("    (no stack: {})", t.error));
        }
    }
    for (const std::string& l : c.extra) out(l);
}

// -------------------------------------------------------- the watcher

// Stacks taken; the states and CPU delta follow a second later.
struct Pending {
    std::string why;
    std::string head;
    Clock::time_point at;
    uint64_t frame = 0;
    Caught caught;
    Clock::duration cost{};
};

struct State {
    uint8_t said = 0;
    bool selftest_done = false;
    Clock::time_point started;
    std::optional<Pending> pending;
    Hold hold;
};

std::mutex STATE_LOCK;
// Never destroyed: the watcher thread runs until the process ends.
std::optional<State>& STATE = *new std::optional<State>();
// How long no frame has begun, as the watcher last saw it (ms).
std::atomic<uint64_t> STALLED_MS{0};
// A dump is running (the watcher's or a crash report's).
std::atomic<bool> DUMPING{false};

// The head line: wall clock, last frame, the title's watchdog words.
std::string head_line(nanoseconds stalled) {
    return std::format("{}; last frame begun {} ms ago; {}", utc_now(), ms_of(stalled), watchdog_text());
}

// The second half of a dump, a second after its stacks: states, CPU delta,
// then everything printed.
void finish(const Pending& p, uint64_t frame_now) {
    const auto began = Clock::now();
    const std::vector<ThreadInfo> after = threads().value_or(std::vector<ThreadInfo>{});
    const std::string moved =
        frame_now != p.frame
            ? std::format("a frame began during the second after the stacks (now frame {})", frame_now)
            : std::string("no frame began during the second after the stacks");
    std::vector<std::string> lines;
    render(std::format("{}; {}; {}", p.why, p.head, moved), p.caught, &after,
           [&](std::string l) { lines.push_back(std::move(l)); });
    const Health& h = p.caught.health;
    const auto cost = p.cost + (Clock::now() - began);
    lines.push_back(std::format(
        "stall stacks: done: {} threads, {} stacks; suspended {} times, longest {} us, all {} us; failed to suspend "
        "{}, to read a context {}; stacks taken in {:.1f} ms at the mark, the dump took {:.1f} ms of the watcher in all "
        "(the 1 s between the two time samples not counted)",
        h.threads, h.stacks, h.suspends, h.longest_us, h.total_us, h.suspend_failed, h.context_failed,
        std::chrono::duration<double, std::milli>(p.caught.took).count(),
        std::chrono::duration<double, std::milli>(cost).count()));
    to_stalls_log(lines);
    for (const std::string& l : lines) log(Level::Warn, TARGET, l);
}

void tick(uint64_t frame, nanoseconds stalled) {
    if (!watching()) return;
    STALLED_MS.store(ms_of(stalled), RELAXED);
    std::lock_guard<std::mutex> lock(STATE_LOCK);
    if (!STATE) {
        // Resolved now, long before any stall.
        (void)ntdll();
        STATE.emplace();
        STATE->started = Clock::now();
    }
    State& state = *STATE;
    hold_tick(state.hold, frame, stalled);
    if (!on()) return;
    if (stalled.count() == 0) state.said = 0;
    if (state.pending && Clock::now() - state.pending->at >= seconds(1)) {
        const Pending p = std::move(*state.pending);
        state.pending.reset();
        finish(p, frame);
    }
    if (state.pending) return;
    const uint64_t s = uint64_t(duration_cast<seconds>(stalled).count());
    static constexpr uint64_t MARKS[3] = {5, 15, 25};
    std::string why;
    if (state.said < 3 && s >= MARKS[state.said]) {
        state.said++;
        why = std::format("no frame begun for {} s (frame {}; the title ends itself at about 30 s)", s, frame);
    } else if (mode() == SELFTEST && !state.selftest_done && Clock::now() - state.started >= seconds(60)) {
        state.selftest_done = true;
        why = std::format("selftest at 60 s after the first frame (frame {}, no stall)", frame);
    } else {
        return;
    }
    if (DUMPING.exchange(true, RELAXED)) return;
    const auto began = Clock::now();
    // The head and the stacks now, at the mark; the times a second later.
    std::string head = head_line(stalled);
    Caught caught = catch_threads();
    DUMPING.store(false, RELAXED);
    Pending p;
    p.why = std::move(why);
    p.head = std::move(head);
    p.at = Clock::now();
    p.frame = frame;
    p.caught = std::move(caught);
    p.cost = Clock::now() - began;
    state.pending = std::move(p);
}

// For the crash report: once, when the exception comes during a stall of 5 s
// or more, every thread's state and stack (no one-second delta).
void crash_lines(vicious_gpu_text_sink sink, void* ctx) {
    static std::atomic<bool> done{false};
    auto out = [&](const std::string& l) { sink(ctx, reinterpret_cast<const uint8_t*>(l.data()), l.size()); };
    if (!on() || STALLED_MS.load(RELAXED) < 5000 || done.exchange(true, RELAXED)) return;
    if (DUMPING.exchange(true, RELAXED)) {
        out("stall stacks: the watcher's dump is running; none here");
        return;
    }
    const nanoseconds stalled = milliseconds(STALLED_MS.load(RELAXED));
    const std::string head = head_line(stalled);
    const Caught caught = catch_threads();
    DUMPING.store(false, RELAXED);
    render(std::format("fatal exception during a stall; {}", head), caught, nullptr,
           [&](const std::string& l) { out(l); });
    out(std::format("stall stacks: done: {} threads, {} stacks, longest suspend {} us", caught.health.threads,
                    caught.health.stacks, caught.health.longest_us));
}

// ------------------------------------------- short stalls (one long frame)

// Captures a run at most.
constexpr size_t SHORT_MOST = 40;

std::atomic<uint64_t> PRESENTS{0};
std::atomic<uint64_t> LAST_PRESENT_US{0};
std::atomic<uint64_t> FRAME_CARD_LONG_US{0};
std::atomic<uint64_t> FRAME_CARD_SUM_US{0};
std::atomic<uint64_t> FRAME_PRESENT_US{0};
// A card wait / the present call open since (us; 0: none).
std::atomic<uint64_t> IN_CARD_SINCE_US{0};
std::atomic<uint64_t> IN_PRESENT_SINCE_US{0};
// The present count a capture was taken at, and the frame's whole length
// once the next present came (us).
std::atomic<uint64_t> CAPTURED_AT{UINT64_MAX};
std::atomic<uint64_t> CAPTURED_FINAL_US{0};
std::atomic<uint64_t> SHORT_SKIPPED[3];

// A card wait (1) or the present call (2) begins.
uint64_t timed_begin(uint32_t which) {
    if (!on()) return 0;
    const uint64_t at = std::max<uint64_t>(now_us(), 1);
    (which == 1 ? IN_CARD_SINCE_US : IN_PRESENT_SINCE_US).store(at, RELAXED);
    return at;
}

void timed_end(uint32_t which, uint64_t at) {
    if (at == 0) return;
    const uint64_t now = now_us();
    const uint64_t took = now > at ? now - at : 0;
    if (which == 1) {
        raise_to(FRAME_CARD_LONG_US, took);
        FRAME_CARD_SUM_US.fetch_add(took, RELAXED);
        IN_CARD_SINCE_US.store(0, RELAXED);
    } else {
        FRAME_PRESENT_US.fetch_add(took, RELAXED);
        IN_PRESENT_SINCE_US.store(0, RELAXED);
    }
}

// The threshold (VICIOUS_STALL_STACKS_MS, 120 by default).
uint64_t short_ms() {
    static const uint64_t ms = [] {
        const std::string v = trimmed(env("VICIOUS_STALL_STACKS_MS"));
        uint64_t n = 0;
        const auto [end, err] = std::from_chars(v.data(), v.data() + v.size(), n);
        return v.empty() || err != std::errc() || end != v.data() + v.size() || n == 0 ? uint64_t(120) : n;
    }();
    return ms;
}

struct Role {
    const char* label;
    uint32_t tid;
    HANDLE handle;
};

struct ShortCapture {
    uint64_t present = 0;
    uint64_t at_ms = 0;
    std::optional<double> final_ms;
    std::string top;
};

std::mutex SHORT_LOCK;
// Never destroyed: the short-stall thread runs until the process ends.
std::vector<ShortCapture>& SHORT = *new std::vector<ShortCapture>();

// Finds the main thread (by name) and the render thread (by its loop's
// return addresses), keeping a handle to each.
void identify(std::vector<Role>& roles, std::vector<uint64_t>& copy) {
    const uint32_t me = GetCurrentThreadId();
    const size_t base = TITLE_BASE.load(RELAXED);
    Health h;
    std::vector<uint64_t> frames;
    frames.reserve(MAX_FRAMES);
    auto has_label = [&](std::string_view label) {
        return std::any_of(roles.begin(), roles.end(), [&](const Role& r) { return label == r.label; });
    };
    for (const ThreadInfo& t : threads().value_or(std::vector<ThreadInfo>{})) {
        if (t.id == me || std::any_of(roles.begin(), roles.end(), [&](const Role& r) { return r.tid == t.id; }))
            continue;
        HANDLE handle = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, t.id);
        if (!handle) continue;
        const char* role = nullptr;
        if (description(handle) == "title-main") {
            role = "title-main";
        } else if (base != 0 && !has_label("title-render")) {
            frames.clear();
            if (!capture(handle, copy, frames, h)) {
                for (uint64_t pc : frames)
                    for (size_t o : RENDER_LOOP)
                        if (size_t(pc) == base + o) role = "title-render";
            }
        }
        if (role && !has_label(role))
            roles.push_back(Role{role, t.id, handle});
        else
            CloseHandle(handle);
    }
    std::vector<std::string> found;
    for (const Role& r : roles) found.push_back(std::format("{} {}", r.label, r.tid));
    logf(Level::Info, TARGET, "stall stacks (short): threads found: {}; {} suspends, longest {} us", join(found, ", "),
         h.suspends, h.longest_us);
}

// The thread that watches each frame's length.
void short_watch() {
    SetThreadDescription(GetCurrentThread(), L"vicious-stall-short");
    const uint64_t threshold = short_ms() * 1000;
    std::vector<Role> roles;
    uint32_t tries = 0;
    auto next_try = Clock::now() + seconds(30);
    // Allocated once, before any suspend.
    std::vector<uint64_t> copy((COPY + SLACK) / 8, 0);
    std::vector<uint64_t> frames[3];
    for (auto& f : frames) f.reserve(MAX_FRAMES);
    uint64_t done_for = UINT64_MAX;
    logf(Level::Info, TARGET, "stall stacks (short): a capture when a frame runs {} ms (VICIOUS_STALL_STACKS_MS), {} at most",
         short_ms(), SHORT_MOST);
    for (;;) {
        try {
            const uint64_t final_us = CAPTURED_FINAL_US.exchange(0, RELAXED);
            if (final_us != 0) {
                std::lock_guard<std::mutex> hold(SHORT_LOCK);
                if (!SHORT.empty()) SHORT.back().final_ms = double(final_us) / 1e3;
            }
            const uint64_t last = LAST_PRESENT_US.load(RELAXED), now = now_us();
            const uint64_t age = now > last ? now - last : 0;
            if (last == 0 || age < threshold) {
                if (tries < 5 && roles.size() < 2 && Clock::now() >= next_try && age < threshold / 2) {
                    tries++;
                    next_try = Clock::now() + seconds(60);
                    identify(roles, copy);
                }
                const uint64_t wait = last == 0 ? 50000 : std::clamp<uint64_t>(threshold - age, 2000, 50000);
                precise_sleep(wait * 1000);
                continue;
            }
            const uint64_t present = PRESENTS.load(RELAXED);
            if (done_for == present) {
                precise_sleep(20'000'000);
                continue;
            }
            done_for = present;
            {
                std::lock_guard<std::mutex> hold(SHORT_LOCK);
                if (SHORT.size() >= SHORT_MOST) {
                    SHORT_SKIPPED[0].fetch_add(1, RELAXED);
                    continue;
                }
            }
            if (DUMPING.exchange(true, RELAXED)) {
                SHORT_SKIPPED[1].fetch_add(1, RELAXED);
                continue;
            }
            // The open waits now, then the stacks (each thread a moment).
            const uint64_t card = IN_CARD_SINCE_US.load(RELAXED);
            const uint64_t call = IN_PRESENT_SINCE_US.load(RELAXED);
            Health h;
            const uint32_t frame_thread = FRAME_THREAD.load(RELAXED);
            std::vector<std::tuple<const char*, uint32_t, const char*>> taken;
            taken.reserve(3);
            for (size_t i = 0; i < roles.size() && i < 3; i++) {
                frames[i].clear();
                const char* got = capture(roles[i].handle, copy, frames[i], h);
                taken.emplace_back(roles[i].label, roles[i].tid, got);
            }
            if (frame_thread != 0 && taken.size() < 3 &&
                !std::any_of(roles.begin(), roles.end(), [&](const Role& r) { return r.tid == frame_thread; })) {
                HANDLE handle = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE,
                                           frame_thread);
                if (handle) {
                    const size_t i = taken.size();
                    frames[i].clear();
                    const char* got = capture(handle, copy, frames[i], h);
                    taken.emplace_back("frame-begin", frame_thread, got);
                    CloseHandle(handle);
                }
            }
            DUMPING.store(false, RELAXED);
            CAPTURED_AT.store(present, RELAXED);
            if (taken.empty()) SHORT_SKIPPED[2].fetch_add(1, RELAXED);
            // Printed after every resume.
            const uint64_t at = now_us();
            auto open = [&](uint64_t since, std::string_view what) {
                if (since == 0) return std::format("{}: none open", what);
                return std::format("{}: open {:.1f} ms", what, double(at > since ? at - since : 0) / 1e3);
            };
            const Places places = Places::make();
            std::vector<std::string> lines{std::format(
                "stall stacks (short): present {}: frame running {:.1f} ms at {}; {}; {}; {}; layer waits: {}; suspends "
                "{}, longest {} us",
                present, double(age) / 1e3, utc_now(), open(card, "card wait"), open(call, "present call"),
                host_submitting_now(), stall_noted_all(), h.suspends, h.longest_us)};
            std::vector<std::string> top;
            for (size_t i = 0; i < taken.size(); i++) {
                const auto& [label, tid, got] = taken[i];
                if (!got) {
                    std::vector<std::string> all;
                    for (size_t k = 0; k < frames[i].size() && k < 20; k++) all.push_back(places.locate(frames[i][k]));
                    top.push_back(std::format("{}: {}", label, join(all, " < ", 4)));
                    lines.push_back(std::format("  {} {}: {}", label, tid, join(all, " < ")));
                } else {
                    lines.push_back(std::format("  {} {}: no stack ({})", label, tid, got));
                }
            }
            to_stalls_log(lines);
            for (const std::string& l : lines) log(Level::Warn, TARGET, l);
            ShortCapture capture_line;
            capture_line.present = present;
            capture_line.at_ms = now_ms();
            capture_line.top = join(top, " | ");
            std::lock_guard<std::mutex> hold(SHORT_LOCK);
            SHORT.push_back(std::move(capture_line));
        } catch (...) {
            DUMPING.store(false, RELAXED);
        }
    }
}

// The end-of-run line of the captures.
void short_exit() {
    std::lock_guard<std::mutex> hold(SHORT_LOCK);
    logf(Level::Warn, TARGET,
         "stall stacks (short): summary at exit: {} captures (frames over {} ms); skipped: {} over the limit of {}, {} "
         "while a dump ran, {} with no thread known",
         SHORT.size(), short_ms(), SHORT_SKIPPED[0].load(RELAXED), SHORT_MOST, SHORT_SKIPPED[1].load(RELAXED),
         SHORT_SKIPPED[2].load(RELAXED));
    for (const ShortCapture& c : SHORT)
        logf(Level::Warn, TARGET, "stall stacks (short):   present {} at {:.1f} s, frame {} ms: {}", c.present,
             double(c.at_ms) / 1e3, c.final_ms ? std::format("{:.1f}", *c.final_ms) : std::string("?"), c.top);
}

// A present returned.
void presented() {
    if (!on()) return;
    const uint64_t now = now_us();
    const uint64_t n = PRESENTS.fetch_add(1, RELAXED) + 1;
    const uint64_t last = LAST_PRESENT_US.exchange(now, RELAXED);
    if (CAPTURED_AT.load(RELAXED) == n - 1) CAPTURED_FINAL_US.store(std::max<uint64_t>(now > last ? now - last : 0, 1), RELAXED);
    static std::atomic<bool> started{false};
    if (!started.load(RELAXED) && !started.exchange(true)) {
        stall_on_exit(short_exit);
        std::thread(short_watch).detach();
    }
}

}  // namespace

bool stallstacks_on() { return on(); }
bool stallstacks_watching() { return watching(); }
void stallstacks_frame_thread(uint32_t thread) { FRAME_THREAD.store(thread, RELAXED); }
void stallstacks_tick(uint64_t frame, std::chrono::nanoseconds stalled) { tick(frame, stalled); }

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

// ---- the C exports (`stallstacks`) ----

extern "C" {

int32_t vicious_gpu_stallstacks_on(void) { return on() ? 1 : 0; }
// The frame CSV header's columns (static, NUL-terminated).
const char* vicious_gpu_stallstacks_header(void) { return ",card_wait_long_ms,card_wait_ms,present_call_ms"; }

uint64_t vicious_gpu_stallstacks_now_ms(void) { return now_ms(); }

size_t vicious_gpu_stallstacks_title_wait(uint32_t kind, size_t object, uint64_t arg, size_t caller, uint32_t* before) {
    return title_wait(kind, object, arg, caller, before);
}

void vicious_gpu_stallstacks_title_wait_end(size_t slot, uint32_t before) {
    if (slot) reinterpret_cast<WaitSlot*>(slot)->kind.store(before, RELAXED);
}

void vicious_gpu_stallstacks_signalled(size_t object, size_t caller) { signalled(object, caller); }

void vicious_gpu_stallstacks_read_failed(uint32_t error) { read_failed(error); }

// Adds `make`'s lines to every dump: lines of a module's own state
// (outstanding requests and their ages). It must not block (try its locks).
void vicious_gpu_stallstacks_lines_from(vicious_gpu_lines_maker make, void* ctx) {
    if (!make) return;
    const size_t i = LINES_TAKEN.fetch_add(1, RELAXED);
    if (i < LINES_MOST) {
        LINES[i].ctx.store(ctx, RELAXED);
        LINES[i].make.store(make, std::memory_order_release);
    }
}

void vicious_gpu_stallstacks_names_from(vicious_gpu_names_maker make, void* ctx) {
    if (!make || NAMES_SET.exchange(true)) return;
    NAMES_MAKE = make;
    NAMES_CTX = ctx;
    NAMES_READY.store(true, std::memory_order_release);
}

// The title's main image (BLAKE3, base): the watchdog words are read, and the
// hold writes, only when the hash is the known one.
void vicious_gpu_stallstacks_title_image(const uint8_t* blake3, size_t len, size_t base) {
    const std::string hash(reinterpret_cast<const char*>(blake3), blake3 ? len : 0);
    bool known = hash.size() == KNOWN_IMAGE.size();
    for (size_t i = 0; known && i < hash.size(); i++) {
        const char a = hash[i] >= 'A' && hash[i] <= 'Z' ? char(hash[i] - 'A' + 'a') : hash[i];
        known = a == KNOWN_IMAGE[i];
    }
    if (known) {
        TITLE_BASE.store(base, RELAXED);
        return;
    }
    std::lock_guard<std::mutex> hold(TITLE_OTHER_LOCK);
    if (!TITLE_OTHER_SET) {
        TITLE_OTHER = hash;
        TITLE_OTHER_SET = true;
    }
}

void vicious_gpu_stallstacks_crash_lines(vicious_gpu_text_sink out, void* ctx) {
    if (out) crash_lines(out, ctx);
}

uint64_t vicious_gpu_stallstacks_timed_begin(uint32_t which) { return timed_begin(which); }

void vicious_gpu_stallstacks_timed_end(uint32_t which, uint64_t at) { timed_end(which, at); }

void vicious_gpu_stallstacks_presented(void) { presented(); }

int32_t vicious_gpu_stallstacks_columns(float out[3]) {
    if (!on()) return 0;
    out[0] = float(FRAME_CARD_LONG_US.exchange(0, RELAXED)) / 1e3f;
    out[1] = float(FRAME_CARD_SUM_US.exchange(0, RELAXED)) / 1e3f;
    out[2] = float(FRAME_PRESENT_US.exchange(0, RELAXED)) / 1e3f;
    return 1;
}

}  // extern "C"
