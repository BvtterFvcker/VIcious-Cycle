// The log's filter and writer (log.h has the form and the levels).
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <format>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "bridge/core.h"
#include "core/log.h"
#include "core/text.h"

namespace vicious::core {

namespace {

using namespace std::chrono_literals;

// ---- the filter ----

struct Directive {
    std::string target;
    int32_t level = 0;
};

struct Filter {
    // Directives naming a target, and the level of a bare directive (the
    // targets none names): 0 off.
    std::vector<Directive> named;
    int32_t rest = 0;
    int32_t most = 0;
};

// Without VICIOUS_LOG. Hut for play scratches on bark scroll just how fast mammoth trots, what fire pit holds, which
// chants were made, dawn and dusk of gallop, and all that went wrong. Hut for looking scratches all.
#ifdef VICIOUS_DIAGNOSTICS
constexpr std::string_view DEFAULT = "info,vicious=debug";
#else
constexpr std::string_view DEFAULT =
    "warn,vicious.=info,vicious::defaults=info,vicious_gpu::host=info,vicious_gpu::pipeline::make=info,vicious_gpu::pipeline::make::keep=warn,"
    "vicious_gpu::pipeline::make::bulk=warn,vicious::prepare=info,vicious::steps=info,"
    "vicious_hle::modules::lifecycle=info,vicious_gpu::stallstacks=error";
#endif

std::string env_text(const wchar_t* name) {
    wchar_t small[512];
    DWORD n = GetEnvironmentVariableW(name, small, DWORD(std::size(small)));
    std::wstring w;
    if (n == 0) return {};
    if (n < std::size(small)) {
        w.assign(small, n);
    } else {
        w.resize(n);
        n = GetEnvironmentVariableW(name, w.data(), n);
        w.resize(n);
    }
    return utf8(w);
}

// A level's name (any case): 0 off ... 5 trace; -1 not a level.
int32_t level_named(std::string_view v) {
    constexpr std::string_view NAMES[] = {"off", "error", "warn", "info", "debug", "trace"};
    for (int32_t i = 0; i < 6; i++) {
        const std::string_view n = NAMES[i];
        if (v.size() != n.size()) continue;
        bool same = true;
        for (size_t k = 0; k < n.size() && same; k++) same = char(v[k] | 0x20) == n[k];
        if (same) return i;
    }
    return -1;
}

// VICIOUS_LOG's directives; none where one is not understood (the default
// is used then, as before).
std::optional<Filter> parse(std::string_view text) {
    Filter f;
    while (!text.empty()) {
        const size_t comma = text.find(',');
        const std::string d = trimmed(text.substr(0, comma));
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        if (d.empty()) continue;
        const size_t eq = d.find('=');
        if (eq != std::string::npos) {
            const std::string target = trimmed(d.substr(0, eq));
            const int32_t level = level_named(trimmed(d.substr(eq + 1)));
            if (level < 0 || target.empty()) return std::nullopt;
            f.named.push_back({target, level});
        } else if (const int32_t level = level_named(d); level >= 0) {
            f.rest = level;
        } else {
            if (d.find(' ') != std::string::npos) return std::nullopt;
            f.named.push_back({d, 5});
        }
    }
    return f;
}

Filter make_filter() {
    const std::string v = env_text(L"VICIOUS_LOG");
    std::optional<Filter> f;
    if (!trimmed(v).empty()) f = parse(v);
    if (!f) f = parse(DEFAULT);
#ifndef VICIOUS_DIAGNOSTICS
    // A release build: info and above, whatever is asked.
    f->rest = std::min(f->rest, 3);
    for (Directive& d : f->named) d.level = std::min(d.level, 3);
#endif
    f->most = f->rest;
    for (const Directive& d : f->named) f->most = std::max(f->most, d.level);
    return *f;
}

const Filter& filter() {
    static const Filter f = make_filter();
    return f;
}

// The level a target is logged at: the longest named target that begins
// it, else the bare level. (Name with a dot at its end: that one alone, not its children.)
int32_t level_for(std::string_view path) {
    const Filter& f = filter();
    int32_t level = f.rest;
    size_t best = 0;
    bool found = false;
    for (const Directive& d : f.named) {
        const bool alone = d.target.back() == '.';
        const bool its = alone ? path == std::string_view(d.target).substr(0, d.target.size() - 1) : path.starts_with(d.target);
        if (its && (!found || d.target.size() > best)) {
            best = d.target.size();
            level = d.level;
            found = true;
        }
    }
    return level;
}

// ---- the writer ----

// Lines go out in batches of about this much, or FLUSH_EVERY after the first
// of a batch came.
constexpr size_t BATCH = 64 * 1024;
constexpr auto FLUSH_EVERY = 20ms;
// The most that waits for a drive that does not answer: lines past it are left
// out and counted, and the count is said when the drive is back.
constexpr size_t MOST_PENDING = 16 * 1024 * 1024;

struct Out {
    // The lines not yet written.
    std::mutex lock;
    std::string pending;
    uint64_t left_out = 0;
    // A line that must not wait for its batch is among them.
    bool urgent = false;
    std::condition_variable wake;
    // Held while a batch is taken and written, so batches keep their order.
    std::timed_mutex writing;
    HANDLE handle = INVALID_HANDLE_VALUE;
    // After the final flush (the C runtime's exit), or without a writer
    // thread: each line is written as it comes.
    std::atomic<bool> direct{false};
};

// Never destroyed: lines may come while the C runtime ends.
Out& out() {
    static Out* o = new Out();
    return *o;
}

void write_all(HANDLE h, const std::string& s) {
    if (h == INVALID_HANDLE_VALUE || h == nullptr) return;
    size_t at = 0;
    while (at < s.size()) {
        DWORD n = 0;
        const DWORD want = DWORD(std::min<size_t>(s.size() - at, size_t(1) << 20));
        if (!WriteFile(h, s.data() + at, want, &n, nullptr) || n == 0) return;
        at += n;
    }
}

// The pending lines written. `bounded`: at the end of the run or in a crash,
// where a thread that ended may hold a lock; each lock is waited for a
// while, and the lines are written without the order lock if it does not
// come (nothing is written if the pending lock does not). The lines are then
// written where they lie: a crash may leave the heap locked for good.
void drain(Out& o, bool bounded) {
    std::unique_lock<std::timed_mutex> order(o.writing, std::defer_lock);
    std::unique_lock<std::mutex> hold(o.lock, std::defer_lock);
    if (bounded) {
        (void)order.try_lock_for(200ms);
        for (int i = 0; i < 200 && !hold.try_lock(); i++) Sleep(1);
        if (!hold.owns_lock()) return;
        write_all(o.handle, o.pending);
        o.pending.clear();
        return;
    }
    order.lock();
    std::string batch;
    hold.lock();
    batch.swap(o.pending);
    o.urgent = false;
    const uint64_t left_out = std::exchange(o.left_out, 0);
    hold.unlock();
    if (left_out != 0)
        std::format_to(std::back_inserter(batch), "log: {} lines were left out here, the drive did not take them in time\n",
                       left_out);
    if (!batch.empty()) write_all(o.handle, batch);
}

// Young fire: word go all way into rock, not only top sand. Sky fall blue, sand
// blow off, rock stay. Old fire (past YOUNG): sand enough. Hole that is no rock
// (pipe): never push, he sit and wait for mouth.
constexpr ULONGLONG YOUNG = 20'000, PUSH_EVERY = 100;

void writer_thread() {
    Out& o = out();
    const bool rock = GetFileType(o.handle) == FILE_TYPE_DISK;
    const ULONGLONG lit = GetTickCount64();
    ULONGLONG pushed = 0;
    for (;;) {
        {
            std::unique_lock<std::mutex> hold(o.lock);
            o.wake.wait(hold, [&] { return !o.pending.empty(); });
            o.wake.wait_for(hold, FLUSH_EVERY, [&] { return o.urgent || o.pending.size() >= BATCH; });
        }
        drain(o, false);
        const ULONGLONG now = GetTickCount64();
        if (!rock || now - lit > YOUNG) continue;
        if (now - pushed < PUSH_EVERY) {
            Sleep(DWORD(PUSH_EVERY - (now - pushed)));
            drain(o, false);
        }
        FlushFileBuffers(o.handle);
        pushed = GetTickCount64();
    }
}

// At the C runtime's exit (registered at the log's start, so it runs after
// the exit functions registered later, the end-of-run summaries'): what is
// pending goes out, and every later line is written as it comes.
void __cdecl at_exit() {
    Out& o = out();
    drain(o, true);
    o.direct.store(true, std::memory_order_release);
}

void start() {
    static std::once_flag once;
    std::call_once(once, [] {
        Out& o = out();
        o.handle = GetStdHandle(STD_ERROR_HANDLE);
        std::atexit(at_exit);
        try {
            std::thread(writer_thread).detach();
        } catch (...) {
            o.direct.store(true, std::memory_order_release);
        }
    });
}

void push(std::string&& line, bool urgent) {
    start();
    Out& o = out();
    if (o.direct.load(std::memory_order_acquire)) {
        std::unique_lock<std::timed_mutex> order(o.writing, std::defer_lock);
        (void)order.try_lock_for(200ms);
        {
            std::unique_lock<std::mutex> hold(o.lock, std::defer_lock);
            for (int i = 0; i < 200 && !hold.try_lock(); i++) Sleep(1);
            if (hold.owns_lock() && !o.pending.empty()) {
                line.insert(0, o.pending);
                o.pending.clear();
            }
        }
        write_all(o.handle, line);
        return;
    }
    bool wake = false;
    {
        std::lock_guard<std::mutex> hold(o.lock);
        wake = o.pending.empty();
        if (o.pending.size() + line.size() > MOST_PENDING) {
            o.left_out++;
            return;
        }
        o.pending += line;
        o.urgent |= urgent;
        wake |= urgent || o.pending.size() >= BATCH;
    }
    // (an error goes out at once, by the writer: no thread of the game waits
    // for the drive; a crash writes what is pending itself)
    if (wake) o.wake.notify_one();
}

// ---- the line ----

std::atomic<vicious_core_log_tap_t> TAP{nullptr};

std::atomic<uint32_t> THREADS{0};

uint32_t thread_number() {
    thread_local uint32_t n = 0;
    if (n == 0) n = THREADS.fetch_add(1, std::memory_order_relaxed) + 1;
    return n;
}

void stamp(std::string& line) {
    FILETIME ft;
    GetSystemTimePreciseAsFileTime(&ft);
    SYSTEMTIME st;
    FileTimeToSystemTime(&ft, &st);
    const uint64_t ticks = (uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    std::format_to(std::back_inserter(line), "{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:06}Z", st.wYear, st.wMonth,
                   st.wDay, st.wHour, st.wMinute, st.wSecond, (ticks / 10) % 1'000'000);
}

constexpr std::string_view LEVELS[] = {"", "ERROR", " WARN", " INFO", "DEBUG", "TRACE"};

void write_line(int32_t level, std::string_view path, std::string_view text) {
    level = std::clamp(level, 1, 5);
    std::string line;
    line.reserve(48 + path.size() + text.size());
    stamp(line);
    line += ' ';
    line += LEVELS[level];
    std::format_to(std::back_inserter(line), " ThreadId({:02}) ", thread_number());
    line += path;
    line += ": ";
    line += text;
    line += '\n';
    push(std::move(line), level == 1);
}

}  // namespace

bool log_on(Area area, int32_t level, std::string_view target) {
    if (level > filter().most) return false;
    return level <= level_for(log_path(area, target));
}

void log_line(Area area, int32_t level, std::string_view target, std::string_view text) {
    const std::string_view path = log_path(area, target);
    if (const vicious_core_log_tap_t tap = TAP.load(std::memory_order_acquire))
        tap(level, path.data(), path.size(), text.data(), text.size());
    if (std::clamp(level, 1, 5) > level_for(path)) return;
    write_line(level, path, text);
}

void log_flush() { drain(out(), true); }
void log_ending(bool ends) { out().direct.store(ends, std::memory_order_release); }

void log_start() {
    (void)filter();
    start();
}

std::string log_thread_text() {
    std::string name = "unnamed";
    PWSTR text = nullptr;
    if (SUCCEEDED(GetThreadDescription(GetCurrentThread(), &text)) && text) {
        if (*text) name = utf8(text);
        LocalFree(text);
    }
    return std::format("{} ThreadId({:02})", name, thread_number());
}

}  // namespace vicious::core

extern "C" void vicious_core_log_tap(vicious_core_log_tap_t tap) {
    vicious::core::TAP.store(tap, std::memory_order_release);
}
