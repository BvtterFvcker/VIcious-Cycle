// What our threads are waiting for when the title stops making frames.
//
// Each thread that waits at one of our locks or conditions notes what it
// waits for in a slot of its own (`note`: a word, an address or number, and
// since when), and puts back what it noted before when the wait ends. The
// noting is a few atomic stores, made only where a thread is about to block
// (a lock found held, a condition waited on), so it costs nothing on the
// paths that do not wait.
//
// A thread of ours (`start`) looks at the frame count every 100 ms. When no
// frame has begun for `VICIOUS_STALL_S` seconds (20 by default; 0 turns it
// off) it says, once per stall, every slot that is not idle: the thread (its
// id and name), what it waits for, where, and for how long; and the state of
// the locks it can look at without waiting (the guards' and the journal's:
// held or free, and the thread that last took each). One run stopped for
// 4 min 30 s with nothing said; this says who waits for whom.
//
// It also keeps the layer's end-of-run summaries (`stall_on_exit`), run once
// at the C runtime's exit or by the runtime's own summary.

// (structures aligned to a cache line each: the padding is the point)
#pragma warning(disable : 4324)
#include "gpu/commands/stall.h"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <format>
#include <mutex>
#include <thread>

#include "bridge/gpu.h"
#include "bridge/gpumem.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpustall.h"
#include "gpu/common.h"

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::stall";
constexpr auto RELAXED = std::memory_order_relaxed;

constexpr const char* DOING_NAMES[DOINGS] = {
    "Nothing",     "Idle",    "GuardsLock", "JournalLock", "ReadingWait",  "ChangeWait",
    "Handler",     "CardWait", "LineWait",  "WideWait",    "PipelineWait", "PipelineMake",
};

Doing doing_from(uint32_t n) { return n < DOINGS ? Doing(n) : Doing::Nothing; }
const char* doing_name(Doing d) { return DOING_NAMES[size_t(d)]; }

// Threads with a slot at most; later ones note nothing.
constexpr size_t SLOTS = 256;

// A cache line of its own: only its thread writes it, and a slot shared a
// line with two others before (each store of one thread took the line from
// the others).
struct alignas(64) Slot {
    // The thread's id (0: free).
    std::atomic<uint32_t> thread{0};
    std::atomic<uint32_t> what{0};
    std::atomic<uint64_t> arg{0};
    // Milliseconds on the report's clock, as COARSE had it.
    std::atomic<uint64_t> since{0};
#ifdef VICIOUS_DIAGNOSTICS
    // Notes made (`note`) and locks taken (`took`) by the thread (only the
    // thread itself counts, with a plain store).
    std::atomic<uint64_t> counts[2]{};
#endif
};

Slot SLOT[SLOTS];

// The report's clock in milliseconds as the thread that watches for stalls
// last read it (every 100 ms): what a note stores, with no clock read of its
// own. One run: 8,346 notes and 26,239 locks taken a frame, each with a read
// of the clock.
std::atomic<uint64_t> COARSE{0};
std::atomic<uint32_t> TAKEN{0};

// This thread's slot (UINT32_MAX: none yet; SLOTS: none left).
thread_local uint32_t MINE = UINT32_MAX;

uint64_t now_ms() {
    static const auto start = std::chrono::steady_clock::now();
    return uint64_t(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}

// COARSE, or the clock itself while nothing keeps it (the watching thread
// not started, or VICIOUS_STALL_S=0).
uint64_t coarse() {
    const uint64_t at = COARSE.load(RELAXED);
    return at == 0 ? now_ms() : at;
}

Slot* slot() {
    if (MINE == UINT32_MAX) {
        const uint32_t i = std::min(TAKEN.fetch_add(1, RELAXED), uint32_t(SLOTS));
        if (i < SLOTS) SLOT[i].thread.store(GetCurrentThreadId(), RELAXED);
        MINE = i;
    }
    return MINE < SLOTS ? &SLOT[MINE] : nullptr;
}

size_t taken() { return std::min(size_t(TAKEN.load(RELAXED)), SLOTS); }

#ifdef VICIOUS_TRACY
// The profiler's zone of each note.
const vicious_tracy_location_t* zone_at(Doing what) {
    static const vicious_tracy_location_t at[DOINGS] = {
        {"nothing", "stall", __FILE__, __LINE__, 0},
        {"idle", "stall", __FILE__, __LINE__, 0},
        {"wait: the guards' lock", "stall", __FILE__, __LINE__, 0},
        {"wait: the write-watch journal's lock", "stall", __FILE__, __LINE__, 0},
        {"wait: reading in place while the mapping changes", "stall", __FILE__, __LINE__, 0},
        {"wait: a mapping change until reads in place end", "stall", __FILE__, __LINE__, 0},
        {"guard fault: a write to a guarded block", "stall", __FILE__, __LINE__, 0},
        {"wait: the card (a fence)", "stall", __FILE__, __LINE__, 0},
        {"wait: the line of flights", "stall", __FILE__, __LINE__, 0},
        {"wait: the other threads' refresh jobs", "stall", __FILE__, __LINE__, 0},
        {"pipeline: wait for another thread's", "stall", __FILE__, __LINE__, 0},
        {"pipeline: make here", "stall", __FILE__, __LINE__, 0},
    };
    return &at[size_t(what)];
}

// The profiler's zones of the notes made, innermost last (a note's zone
// ends when it is put back).
struct KeptZone {
    vicious_tracy_zone_t zone{};
    bool open = false;
};
thread_local std::vector<KeptZone> KEPT_ZONES;
#endif

// Notes in this thread's slot that it is doing `what` (at `arg`) until
// `undo`: plain stores into the thread's own cache line, the time from
// COARSE. `before` keeps what the slot was; 0 if the thread has no slot.
int32_t note(uint32_t what_n, uint64_t arg, uint64_t before[3]) {
    const Doing what = doing_from(what_n);
    Slot* s = slot();
    if (!s) return 0;
#ifdef VICIOUS_DIAGNOSTICS
    s->counts[0].store(s->counts[0].load(RELAXED) + 1, RELAXED);
#endif
    before[0] = s->what.load(RELAXED);
    before[1] = s->arg.load(RELAXED);
    before[2] = s->since.load(RELAXED);
    s->arg.store(arg, RELAXED);
    s->since.store(coarse(), RELAXED);
    s->what.store(uint32_t(what), RELAXED);
#ifdef VICIOUS_TRACY
    KeptZone z;
    if (what != Doing::Nothing && vicious_tracy_connected()) {
        z.zone = vicious_tracy_zone_begin(zone_at(what));
        z.open = true;
    }
    KEPT_ZONES.push_back(z);
#endif
    return 1;
}

// Puts the slot back as `note` found it.
void undo(const uint64_t before[3]) {
#ifdef VICIOUS_TRACY
    if (!KEPT_ZONES.empty()) {
        const KeptZone z = KEPT_ZONES.back();
        KEPT_ZONES.pop_back();
        if (z.open) vicious_tracy_zone_end(z.zone);
    }
#endif
    if (Slot* s = slot()) {
        s->what.store(uint32_t(before[0]), RELAXED);
        s->arg.store(before[1], RELAXED);
        s->since.store(before[2], RELAXED);
    }
}

// Diagnostics: notes made and locks taken since the last call, all
// threads: summed from the slots.
void notes(uint64_t out[2]) {
#ifdef VICIOUS_DIAGNOSTICS
    static std::atomic<uint64_t> last[2];
    const size_t n = taken();
    for (size_t i = 0; i < 2; i++) {
        uint64_t all = 0;
        for (size_t k = 0; k < n; k++) all += SLOT[k].counts[i].load(RELAXED);
        const uint64_t before = last[i].exchange(all, RELAXED);
        out[i] = all > before ? all - before : 0;
    }
#else
    out[0] = out[1] = 0;
#endif
}

// The thread that last took a lock of the write watch (0 the guards', 1 the
// journal's), and when (COARSE).
std::atomic<uint64_t> TAKER[2][2];

// This thread took lock `which` of TAKER. Stored only where it changes: a
// thread that takes the lock again and again within the same tenth of a
// second reads the line and leaves it shared.
void took(size_t which) {
#ifdef VICIOUS_DIAGNOSTICS
    if (Slot* s = slot()) s->counts[1].store(s->counts[1].load(RELAXED) + 1, RELAXED);
#endif
    if (which > 1) return;
    const uint64_t thread = GetCurrentThreadId(), at = coarse();
    if (TAKER[which][0].load(RELAXED) != thread) TAKER[which][0].store(thread, RELAXED);
    if (TAKER[which][1].load(RELAXED) != at) TAKER[which][1].store(at, RELAXED);
}

// The seconds without a new frame after which the stall is said
// (VICIOUS_STALL_S, 20 by default; 0: never).
uint64_t after_s() {
    static const uint64_t s = [] {
        const std::string v = env("VICIOUS_STALL_S");
        uint64_t n = 20;
        if (!v.empty()) {
            uint64_t parsed = 0;
            const auto [end, err] = std::from_chars(v.data(), v.data() + v.size(), parsed);
            if (err == std::errc() && end == v.data() + v.size()) n = parsed;
            logf(Level::Info, TARGET, "stall report (VICIOUS_STALL_S): {}",
                 n == 0 ? std::string("off") : std::format("after {} s without a frame begun", n));
        }
        return n;
    }();
    return s;
}

// ---- the end-of-run summaries ----

// One summary: a routine, or one run through `call(ctx)`.
struct Exit {
    void (*plain)() = nullptr;
    vicious_gpu_call call = nullptr;
    void* ctx = nullptr;
};

// The layer's end-of-run summary lines, in the order asked. Never destroyed:
// the exit hook and threads still running at exit read it after the C
// runtime's own objects are gone.
std::mutex EXITS_LOCK;
std::vector<Exit>& EXITS = *new std::vector<Exit>();
std::atomic<bool> EXITS_DONE{false};

// The runtime's whole summary (which runs the ones above itself), what the
// C runtime's exit runs; the first one given stays.
std::atomic<bool> FIRST_SET{false};
vicious_gpu_call FIRST_CALL = nullptr;
void* FIRST_CTX = nullptr;
std::atomic<bool> FIRST_READY{false};

void add_exit(const Exit& e) {
    std::lock_guard<std::mutex> hold(EXITS_LOCK);
    EXITS.push_back(e);
}

// Every end-of-run summary (stall_on_exit's: card waits, frame CSV), once a
// run; later calls do nothing. A summary that throws ends only itself.
void exit_summaries() {
    if (EXITS_DONE.exchange(true, RELAXED)) return;
    std::vector<Exit> fns;
    {
        std::lock_guard<std::mutex> hold(EXITS_LOCK);
        fns = EXITS;
    }
    for (const Exit& e : fns) {
        try {
            if (e.plain)
                e.plain();
            else if (e.call)
                e.call(e.ctx);
        } catch (...) {
        }
    }
}

// At the C runtime's exit: registered at the first frame, after the loader's
// own exit function (which ends every other thread and detaches the title's
// images), so it runs before that one, with every thread still there.
void __cdecl at_crt_exit() {
    try {
        if (FIRST_READY.load(std::memory_order_acquire))
            FIRST_CALL(FIRST_CTX);
        else
            exit_summaries();
    } catch (...) {
    }
}

// ---- every thread's stack ----

// What prints every thread's stack (`vicious_loader::dump_stacks`, given
// through the C export); the first one given stays.
std::atomic<bool> STACKS_SET{false};
std::atomic<bool> STACKS_READY{false};
vicious_gpu_call STACKS_CALL = nullptr;
void* STACKS_CTX = nullptr;

// Every thread's stack, once per run: where each thread waits during a stall
// (at a lock of ours, the title's, or in the system). At the second report
// of a stall, three times VICIOUS_STALL_S without a frame: a title that has
// stopped for good says nothing else, and on some systems no debugger
// attaches from outside. VICIOUS_STACKS (diagnostics builds) prints them at
// set times instead.
void stacks(std::string_view why) {
    static std::atomic<bool> done{false};
    if (!STACKS_READY.load(std::memory_order_acquire)) return;
    if (done.exchange(true, RELAXED)) return;
    logf(Level::Warn, TARGET, "stall: {}; every thread's stack follows (said once)", why);
    STACKS_CALL(STACKS_CTX);
}

// ---- the report ----

// Says what every thread with a slot is waiting for, and the locks' state,
// under `why`.
void say(std::string_view why) {
    const uint64_t now = now_ms();
    std::vector<std::string> lines;
    size_t idle = 0;
    for (size_t i = 0; i < taken(); i++) {
        const Slot& s = SLOT[i];
        const Doing what = doing_from(s.what.load(RELAXED));
        if (what == Doing::Nothing) continue;
        if (what == Doing::Idle) {
            idle++;
            continue;
        }
        const uint32_t thread = s.thread.load(RELAXED);
        const uint64_t since = s.since.load(RELAXED);
        lines.push_back(std::format("thread {} \"{}\": {} at {:#x} for {} ms", thread, thread_name(thread),
                                    doing_name(what), s.arg.load(RELAXED), now > since ? now - since : 0));
    }
    // What waiting queues hold: a title thread may wait for a fence whose
    // signal a queue holds behind a wait (queue.cpp held_report).
    std::vector<std::string> queues;
    vicious_gpu_queue_held_report(
        [](void* ctx, const uint8_t* text, size_t len) {
            static_cast<std::vector<std::string>*>(ctx)->emplace_back(reinterpret_cast<const char*>(text), len);
        },
        &queues);
    int32_t guards = 0, journal = 0;
    const std::string locks = sunk_text(
        [&](vicious_gpu_text_sink sink, void* ctx) { vicious_gpu_watch_locks_state(&guards, &journal, sink, ctx); });
    auto taker = [&](size_t w) {
        const uint64_t t = TAKER[w][0].load(RELAXED), at = TAKER[w][1].load(RELAXED);
        return std::format("last taken by thread {} \"{}\" {} ms ago", t, thread_name(uint32_t(t)),
                           now > at ? now - at : 0);
    };
    const std::string head = std::format(
        "stall: {}; {}; {} threads of ours noted a wait ({} more idle); guards' lock {} ({}), journal's {} ({}); {}",
        why, host_submitting_now(), lines.size(), idle, guards != 0 ? "held" : "free", taker(0),
        journal != 0 ? "held" : "free", taker(1), locks);
    // Into a file of its own first (stalls.log in VICIOUS_DATA_DIR): if what
    // stopped the title is the log itself (a writer that no longer reads the
    // output), the lines below never come out.
    std::vector<std::string> file{head};
    for (const std::string& l : lines) file.push_back("  " + l);
    for (const std::string& l : queues) file.push_back("  " + l);
    to_stalls_log(file);
    log(Level::Warn, TARGET, head);
    for (const std::string& l : lines) logf(Level::Warn, TARGET, "  stall: {}", l);
    for (const std::string& l : queues) logf(Level::Warn, TARGET, "  stall: {}", l);
}

// The stall report's lines and then the stacks, even if a stall printed
// them once before (for a bound that ends the run, VICIOUS_CARD_WAIT).
void stacks_now(std::string_view why) {
    say(why);
    if (!STACKS_READY.load(std::memory_order_acquire)) {
        logf(Level::Warn, TARGET, "stall: {}; no stack printer registered", why);
        return;
    }
    logf(Level::Warn, TARGET, "stall: {}; every thread's stack follows", why);
    STACKS_CALL(STACKS_CTX);
}

// The thread that watches for stalls.
void watch() {
    SetThreadDescription(GetCurrentThread(), L"vicious-stall");
    uint64_t frame = frame_now();
    auto since = std::chrono::steady_clock::now();
    // Said at the time, and once more at three times it (what moved between
    // the two tells a slow wait from a stuck one).
    int said = 0;
    for (;;) {
        precise_sleep(100'000'000);
        try {
            COARSE.store(now_ms(), RELAXED);
            vicious_gpu_host_tick();
            const uint64_t now = frame_now();
            const bool moved = now != frame;
            if (moved) {
                frame = now;
                since = std::chrono::steady_clock::now();
                said = 0;
            }
            // VICIOUS_STALL_STACKS: states and stacks at 5, 15 and 25 s.
            const std::chrono::nanoseconds stalled =
                moved ? std::chrono::nanoseconds(0)
                      : std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - since);
            stallstacks_tick(frame, stalled);
            if (moved || after_s() == 0) continue;
            const uint64_t s =
                uint64_t(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - since)
                             .count());
            if ((said == 0 && s >= after_s()) || (said == 1 && s >= 3 * after_s())) {
                said++;
                say(std::format("no frame begun for {} s (frame {})", s, frame));
                if (said == 2) stacks("still no frame");
            }
        } catch (...) {
        }
    }
}

}  // namespace

void stall_on_exit(void (*f)()) {
    Exit e;
    e.plain = f;
    add_exit(e);
}

uint64_t stall_now_ms() { return now_ms(); }

std::optional<std::string> stall_noted(uint32_t thread) {
    for (size_t i = 0; i < taken(); i++) {
        const Slot& s = SLOT[i];
        if (s.thread.load(RELAXED) != thread) continue;
        const Doing what = doing_from(s.what.load(RELAXED));
        if (what == Doing::Nothing) return std::nullopt;
        const uint64_t now = now_ms(), since = s.since.load(RELAXED);
        return std::format("{} at {:#x} for {} ms", doing_name(what), s.arg.load(RELAXED), now > since ? now - since : 0);
    }
    return std::nullopt;
}

std::string stall_noted_all() {
    const uint64_t now = now_ms();
    std::string out;
    for (size_t i = 0; i < taken(); i++) {
        const Slot& s = SLOT[i];
        const Doing what = doing_from(s.what.load(RELAXED));
        if (what == Doing::Nothing || what == Doing::Idle) continue;
        const uint64_t since = s.since.load(RELAXED);
        if (!out.empty()) out += ", ";
        out += std::format("{} {} {} ms", s.thread.load(RELAXED), doing_name(what), now > since ? now - since : 0);
    }
    return out.empty() ? std::string("none") : out;
}

bool stall_wait_open() {
    for (size_t i = 0; i < taken(); i++) {
        const Doing what = doing_from(SLOT[i].what.load(RELAXED));
        if (what != Doing::Nothing && what != Doing::Idle) return true;
    }
    return false;
}

std::string thread_name(uint32_t thread) {
    HANDLE handle = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, thread);
    if (!handle) return std::string();
    std::string name;
    PWSTR text = nullptr;
    if (SUCCEEDED(GetThreadDescription(handle, &text)) && text) {
        int n = 0;
        while (n < 256 && text[n] != 0) n++;
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, n, nullptr, 0, nullptr, nullptr);
        if (bytes > 0) {
            name.resize(size_t(bytes));
            WideCharToMultiByte(CP_UTF8, 0, text, n, name.data(), bytes, nullptr, nullptr);
        }
        LocalFree(text);
    }
    CloseHandle(handle);
    return name;
}

void to_stalls_log(const std::vector<std::string>& lines) {
    if (!env_set("VICIOUS_DATA_DIR")) return;
    std::wstring dir(260, L'\0');
    for (;;) {
        const DWORD got = GetEnvironmentVariableW(L"VICIOUS_DATA_DIR", dir.data(), DWORD(dir.size()));
        if (got < dir.size()) {
            dir.resize(got);
            break;
        }
        dir.resize(got);
    }
    const std::filesystem::path path = std::filesystem::path(dir) / L"stalls.log";
    FILE* file = _wfopen(path.c_str(), L"ab");
    if (!file) return;
    for (const std::string& l : lines) {
        std::fwrite(l.data(), 1, l.size(), file);
        std::fputc('\n', file);
    }
    std::fclose(file);
}

std::string host_submitting_now() {
    return sunk_text([](vicious_gpu_text_sink sink, void* ctx) { vicious_gpu_host_submitting_now(sink, ctx); });
}

uint64_t frame_now() { return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(RELAXED); }

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

// ---- the C exports (`stall`) ----

extern "C" {

int32_t vicious_gpu_stall_doing(uint32_t what, uint64_t arg, uint64_t before[3]) { return note(what, arg, before); }
void vicious_gpu_stall_undo(const uint64_t before[3]) { undo(before); }

void vicious_gpu_stall_took(uint32_t which) { took(which); }

void vicious_gpu_stall_notes(uint64_t out[2]) { notes(out); }

int32_t vicious_gpu_stall_our_wait_open(void) { return stall_wait_open() ? 1 : 0; }

void vicious_gpu_stall_on_exit(vicious_gpu_call call, void* ctx) {
    Exit e;
    e.call = call;
    e.ctx = ctx;
    add_exit(e);
}

// The C++ modules' end-of-run summaries (each module's shared.h on_exit).
void vicious_gpu_on_exit(void (*f)(void)) { stall_on_exit(f); }

void vicious_gpu_stall_exit_summaries(void) { exit_summaries(); }

void vicious_gpu_stall_exit_summary_from(vicious_gpu_call call, void* ctx) {
    if (!call || FIRST_SET.exchange(true)) return;
    FIRST_CALL = call;
    FIRST_CTX = ctx;
    FIRST_READY.store(true, std::memory_order_release);
}

void vicious_gpu_stall_stacks_with(vicious_gpu_call call, void* ctx) {
    if (!call || STACKS_SET.exchange(true)) return;
    STACKS_CALL = call;
    STACKS_CTX = ctx;
    STACKS_READY.store(true, std::memory_order_release);
}

void vicious_gpu_stall_stacks_now(const uint8_t* why, size_t len) {
    stacks_now(std::string_view(reinterpret_cast<const char*>(why), why ? len : 0));
}

// At each frame begun (on the thread that begins frames).
void vicious_gpu_stall_start(void) {
    static std::atomic<bool> exit_hooked{false};
    static std::atomic<bool> watching{false};
    if (!exit_hooked.load(RELAXED) && !exit_hooked.exchange(true)) std::atexit(at_crt_exit);
    // The thread that begins frames, for VICIOUS_STALL_STACKS.
    if (stallstacks_on()) stallstacks_frame_thread(GetCurrentThreadId());
    if (after_s() == 0 && !stallstacks_watching()) return;
    if (watching.load(RELAXED) || watching.exchange(true)) return;
    COARSE.store(now_ms(), RELAXED);
    std::thread(watch).detach();
}

}  // extern "C"
