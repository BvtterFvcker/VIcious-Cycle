// The call times' slots and lines (calltimes.h).
#include "core/calltimes.h"

#include <windows.h>

#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "core/log.h"

namespace vicious::core::calltimes {

std::atomic<uint8_t> STATE{0};

namespace {

using Clock = std::chrono::steady_clock;
constexpr auto RELAXED = std::memory_order_relaxed;
constexpr std::string_view TARGET = "vicious_gpu::calltimes";

// How often the lines are written, seconds.
constexpr int EVERY_S = 5;
// How many threads have a line of their own.
constexpr size_t THREADS = 6;
// How many groups a thread's line names.
constexpr size_t TOP = 5;

constexpr size_t GROUPS = size_t(Group::Count);
constexpr const char* NAMES[GROUPS] = {
    "list recording",
    "list barriers/copies/clears/queries/reset/close",
    "ExecuteCommandLists",
    "queue Signal",
    "queue Wait",
    "present",
    "frame event wait",
    "fence calls",
    "views and descriptor copies",
    "resources, heaps, Map",
    "pipelines",
    "Reflex sleep",
    "the title's Sleep",
    "guarded-write faults",
    "XMem",
    "audio",
    "files",
};

// Per group: calls, nanoseconds inside, nanoseconds of those waiting; then
// for the game tick on this thread: ticks, their nanoseconds, the nanoseconds
// inside our calls during them and of those waiting.
constexpr size_t TICKS = GROUPS * 3;
constexpr size_t SUMS = GROUPS * 3 + 4;

// A thread's sums, on cache lines of its own: only the thread writes them (a
// load and a plain store), the lines' thread only reads.
struct alignas(64) Slot {
    std::atomic<uint32_t> thread{0};
    std::atomic<uint64_t> sums[SUMS]{};
};

// Threads with a slot at most; later ones are not counted.
constexpr uint32_t SLOTS = 256;
Slot* const SLOT = new Slot[SLOTS];
std::atomic<uint32_t> TAKEN{0};

// The title's blocking waits by object, per slot: its thread's first
// WAIT_ROWS objects, each with its waits and nanoseconds, and every later
// object together in the last row. Only the thread writes its rows.
constexpr size_t WAIT_ROWS = 16;
// (aligned to a cache line each: the padding is the point)
#pragma warning(push)
#pragma warning(disable : 4324)
struct alignas(64) WaitRows {
    std::atomic<uintptr_t> object[WAIT_ROWS + 1]{};
    std::atomic<uint64_t> count[WAIT_ROWS + 1]{};
    std::atomic<uint64_t> ns[WAIT_ROWS + 1]{};
};
#pragma warning(pop)
WaitRows* const WAITS = new WaitRows[SLOTS];

// Who set each object last (`signalled`), by object: a table that keeps the
// first SIGNALS objects it is told of.
constexpr size_t SIGNALS = 4096;
struct SignalRow {
    std::atomic<uintptr_t> object{0};
    std::atomic<uint32_t> thread{0};
    std::atomic<uint8_t> how{0};
    std::atomic<uint8_t> fence{0};
    std::atomic<uint64_t> sets{0};
};
SignalRow* const SIGNAL = new SignalRow[SIGNALS];

// `object`'s row (made when `make`; none when the table is full near it).
SignalRow* signal_row(uintptr_t object, bool make) {
    size_t i = size_t(uint64_t(object >> 2) * 0x9E3779B97F4A7C15ull >> 52) & (SIGNALS - 1);
    for (size_t k = 0; k < 32; ++k, i = (i + 1) & (SIGNALS - 1)) {
        uintptr_t o = SIGNAL[i].object.load(RELAXED);
        if (o == object) return &SIGNAL[i];
        if (o != 0) continue;
        if (!make) return nullptr;
        if (SIGNAL[i].object.compare_exchange_strong(o, object, RELAXED) || o == object) return &SIGNAL[i];
    }
    return nullptr;
}

// What a thread has open: its call and wait nesting, since when, what it
// waited so far in the open call, and whether it is in a game tick.
struct Here {
    uint32_t slot = UINT32_MAX;
    uint32_t calls = 0;
    Group group = Group::Record;
    Clock::time_point began{};
    uint32_t waits = 0;
    Clock::time_point wait_began{};
    uint64_t waited = 0;
    bool ticking = false;
    Clock::time_point tick_began{};
};
thread_local Here HERE;

uint64_t ns(Clock::duration d) { return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(d).count()); }

// This thread's slot, taken the first time (none past SLOTS).
Slot* slot(Here& h) {
    if (h.slot == UINT32_MAX) {
        h.slot = std::min(TAKEN.fetch_add(1, RELAXED), SLOTS);
        if (h.slot < SLOTS) SLOT[h.slot].thread.store(GetCurrentThreadId(), RELAXED);
    }
    return h.slot < SLOTS ? &SLOT[h.slot] : nullptr;
}

void add(Slot& s, size_t i, uint64_t n) { s.sums[i].store(s.sums[i].load(RELAXED) + n, RELAXED); }

void line(std::string_view text) { log_line(Area::Full, 3, TARGET, text); }

using Sums = std::array<uint64_t, SUMS>;

uint64_t inside(const Sums& s) {
    uint64_t n = 0;
    for (size_t g = 0; g < GROUPS; ++g) n += s[g * 3 + 1];
    return n;
}
uint64_t waited(const Sums& s) {
    uint64_t n = 0;
    for (size_t g = 0; g < GROUPS; ++g) n += s[g * 3 + 2];
    return n;
}
uint64_t calls(const Sums& s) {
    uint64_t n = 0;
    for (size_t g = 0; g < GROUPS; ++g) n += s[g * 3];
    return n;
}

// A thread over the five seconds: its id, name, whether it is ours, its sums
// and its processor time in nanoseconds (if it could be read).
struct Seen {
    uint32_t id = 0;
    std::string name;
    bool ours = false;
    Sums sums{};
    std::optional<uint64_t> cpu;
    // The title's waits over the five seconds: by object (0: the objects
    // past its rows), waits and nanoseconds; and all of them.
    std::vector<std::tuple<uintptr_t, uint64_t, uint64_t>> waits;
    uint64_t wait_ns = 0;
};

std::string group_text(size_t g, const uint64_t* sum, double frames) {
    const double ms = 1e6 * frames;
    return std::format("{} {:.2f} ({:.2f} waiting, {:.0f} calls)", NAMES[g], double(sum[1]) / ms, double(sum[2]) / ms,
                       double(sum[0]) / frames);
}

void lines(const std::vector<Seen>& threads, double frames) {
    const auto ms = [&](uint64_t n) { return double(n) / 1e6 / frames; };
    std::vector<const Seen*> title;
    for (const Seen& t : threads)
        if (!t.ours && calls(t.sums) > 0) title.push_back(&t);
    if (title.empty()) return;
    std::array<std::array<uint64_t, 3>, GROUPS> groups{};
    std::array<uint64_t, 4> tick{};
    uint64_t in = 0, wait = 0;
    for (const Seen* t : title) {
        for (size_t g = 0; g < GROUPS; ++g)
            for (size_t k = 0; k < 3; ++k) groups[g][k] += t->sums[g * 3 + k];
        for (size_t k = 0; k < 4; ++k) tick[k] += t->sums[TICKS + k];
        in += inside(t->sums);
        wait += waited(t->sums);
    }
    std::vector<size_t> order;
    for (size_t g = 0; g < GROUPS; ++g)
        if (groups[g][0] > 0) order.push_back(g);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return groups[a][1] > groups[b][1]; });
    std::string by_group;
    for (const size_t g : order) {
        if (!by_group.empty()) by_group += ", ";
        by_group += group_text(g, groups[g].data(), frames);
    }
    std::string ticks = "no game tick timed";
    if (tick[0] > 0) {
        const auto per = [&](uint64_t n) { return double(n) / 1e6 / double(tick[0]); };
        ticks = std::format(
            "game tick (timed at the tick hook) {:.2f} ms, {:.2f} a frame; of it the update thread inside our calls "
            "{:.2f} ms ({:.2f} waiting), the game's own {:.2f} ms",
            per(tick[1]), double(tick[0]) / frames, per(tick[2]), per(tick[3]),
            per(tick[1] > tick[2] ? tick[1] - tick[2] : 0));
    }
    line(std::format("call times (VICIOUS_CALL_TIMES), ms a frame over {:.0f} frames: the title's {} threads inside "
                     "our calls {:.2f} ({:.2f} of it waiting); {}; by group (ms, of it waiting, calls a frame): {}",
                     frames, title.size(), ms(in), ms(wait), ticks, by_group));
    std::stable_sort(title.begin(), title.end(),
                     [](const Seen* a, const Seen* b) { return inside(a->sums) > inside(b->sums); });
    for (size_t i = 0; i < title.size() && i < THREADS; ++i) {
        const Seen& t = *title[i];
        std::vector<size_t> own;
        for (size_t g = 0; g < GROUPS; ++g)
            if (t.sums[g * 3] > 0) own.push_back(g);
        std::stable_sort(own.begin(), own.end(),
                         [&](size_t a, size_t b) { return t.sums[a * 3 + 1] > t.sums[b * 3 + 1]; });
        std::string top;
        for (size_t k = 0; k < own.size() && k < TOP; ++k) {
            if (!top.empty()) top += ", ";
            top += group_text(own[k], &t.sums[own[k] * 3], frames);
        }
        line(std::format("call times: thread {}{}{}, ms a frame: inside our calls {:.2f} ({:.2f} waiting, {:.0f} "
                         "calls), processor time {}; the heaviest: {}",
                         t.id, t.name.empty() ? std::string() : " \"" + t.name + "\"",
                         t.sums[TICKS] > 0 ? " (runs the game tick)" : "", ms(inside(t.sums)), ms(waited(t.sums)),
                         double(calls(t.sums)) / frames,
                         t.cpu ? std::format("{:.2f}", ms(*t.cpu)) : std::string("unknown"), top));
    }
}

std::string thread_text(uint32_t id);

// What set `object` last, as the wait lines say it.
std::string signal_text(uintptr_t object, uint32_t tick_thread) {
    if (object == 0) return "other objects";
    const SignalRow* r = signal_row(object, false);
    const uint8_t how = r ? r->how.load(RELAXED) : 0;
    const bool fence = r && r->fence.load(RELAXED) != 0;
    const uint32_t by = r ? r->thread.load(RELAXED) : 0;
    const std::string who = by == 0 ? std::string() : thread_text(by) + (by == tick_thread ? " (the tick's)" : "");
    if (fence) {
        if (how == uint8_t(Signal::FenceSet)) return "a title fence's completion event, last set by the layer on " + who;
        return "a title fence's completion event, not set by the layer yet";
    }
    if (how == uint8_t(Signal::TitleSet)) return "last set by the title's SetEvent on " + who;
    if (how == uint8_t(Signal::TitleRelease)) return "last released by the title's ReleaseSemaphore on " + who;
    return "never seen set (not by a call the layer sees)";
}

// The wait lines: the thread that runs the game tick and the two other
// title threads that waited longest, each with its objects by time.
void wait_lines(const std::vector<Seen>& threads, double frames) {
    const auto ms = [&](uint64_t n) { return double(n) / 1e6 / frames; };
    uint32_t tick_thread = 0;
    for (const Seen& t : threads)
        if (t.sums[TICKS] > 0) tick_thread = t.id;
    std::vector<const Seen*> shown;
    for (const Seen& t : threads)
        if (t.id == tick_thread) shown.push_back(&t);
    std::vector<const Seen*> others;
    for (const Seen& t : threads)
        if (!t.ours && t.id != tick_thread && t.wait_ns > 0) others.push_back(&t);
    std::stable_sort(others.begin(), others.end(), [](const Seen* a, const Seen* b) { return a->wait_ns > b->wait_ns; });
    for (size_t i = 0; i < others.size() && i < 2; ++i) shown.push_back(others[i]);
    for (const Seen* t : shown) {
        if (t->wait_ns == 0) {
            line(std::format("call times: the title's waits on thread {}{}: none the layer sees", thread_text(t->id),
                             t->id == tick_thread ? " (runs the game tick)" : ""));
            continue;
        }
        auto rows = t->waits;
        std::stable_sort(rows.begin(), rows.end(),
                         [](const auto& a, const auto& b) { return std::get<2>(a) > std::get<2>(b); });
        uint64_t count = 0;
        for (const auto& row : rows) count += std::get<1>(row);
        std::string objects;
        for (size_t k = 0; k < rows.size() && k < 4; ++k) {
            const auto& [object, n, spent] = rows[k];
            if (!objects.empty()) objects += "; ";
            objects += std::format("{} {:.2f} ms ({:.1f} waits): {}",
                                   object == 0 ? std::string("the rest") : std::format("object {:#x}", object),
                                   ms(spent), double(n) / frames, signal_text(object, tick_thread));
        }
        line(std::format("call times: the title's waits on thread {}{}, ms a frame: {:.2f} in {:.1f} waits{}{}",
                         thread_text(t->id), t->id == tick_thread ? " (runs the game tick)" : "", ms(t->wait_ns),
                         double(count) / frames, objects.empty() ? "" : "; the longest: ", objects));
    }
}

// A thread's creation time and processor time so far (100 ns ticks) and its
// name.
struct ThreadTimes {
    uint64_t created = 0;
    uint64_t time = 0;
    std::string name;
};
std::optional<ThreadTimes> thread_times(uint32_t id) {
    const HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (!h) return std::nullopt;
    FILETIME created{}, exited{}, kernel{}, user{};
    const auto ticks = [](FILETIME t) { return (uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    std::optional<ThreadTimes> out;
    if (GetThreadTimes(h, &created, &exited, &kernel, &user)) {
        ThreadTimes t;
        t.created = ticks(created);
        t.time = ticks(kernel) + ticks(user);
        PWSTR text = nullptr;
        if (SUCCEEDED(GetThreadDescription(h, &text)) && text) {
            const int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
            if (n > 1) {
                t.name.resize(size_t(n - 1));
                WideCharToMultiByte(CP_UTF8, 0, text, -1, t.name.data(), n, nullptr, nullptr);
            }
            LocalFree(text);
        }
        out = std::move(t);
    }
    CloseHandle(h);
    return out;
}

// Our own threads by their names.
bool ours(std::string_view name) {
    return name.starts_with("vicious") || name.starts_with("dstorage") || name.starts_with("pass recorder");
}

// `id` and, if it has one, its name in quotes.
std::string thread_text(uint32_t id) {
    const std::optional<ThreadTimes> t = thread_times(id);
    return t && !t->name.empty() ? std::format("{} \"{}\"", id, t->name) : std::format("{}", id);
}

// Every thread of the process: its creation time and processor time so far
// (100 ns ticks), by id.
std::unordered_map<uint32_t, std::pair<uint64_t, uint64_t>> process_threads() {
    std::unordered_map<uint32_t, std::pair<uint64_t, uint64_t>> out;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    const DWORD self = GetCurrentProcessId();
    THREADENTRY32 e{};
    e.dwSize = sizeof e;
    for (BOOL more = Thread32First(snap, &e); more; more = Thread32Next(snap, &e)) {
        if (e.th32OwnerProcessID != self) continue;
        if (const std::optional<ThreadTimes> t = thread_times(e.th32ThreadID))
            out[e.th32ThreadID] = {t->created, t->time};
    }
    CloseHandle(snap);
    return out;
}

// The busiest threads by processor time over the five seconds, the
// layer's calls or not: the top BUSIEST, with what each spent inside our
// calls when it has a slot.
constexpr size_t BUSIEST = 10;
void busiest_line(const std::unordered_map<uint32_t, std::pair<uint64_t, uint64_t>>& now,
                  const std::unordered_map<uint32_t, std::pair<uint64_t, uint64_t>>& before,
                  const std::vector<Seen>& seen, double frames) {
    std::vector<std::pair<uint32_t, uint64_t>> busy;
    uint64_t all = 0;
    for (const auto& [id, times] : now) {
        const auto it = before.find(id);
        if (it == before.end() || it->second.first != times.first) continue;
        const uint64_t cpu_ns = (times.second > it->second.second ? times.second - it->second.second : 0) * 100;
        all += cpu_ns;
        busy.emplace_back(id, cpu_ns);
    }
    if (busy.empty()) return;
    std::stable_sort(busy.begin(), busy.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string text;
    for (size_t i = 0; i < busy.size() && i < BUSIEST; ++i) {
        const auto [id, cpu_ns] = busy[i];
        std::string inside_text;
        for (const Seen& t : seen)
            if (t.id == id) {
                inside_text = std::format(" (inside our calls {:.2f}{})", double(inside(t.sums)) / 1e6 / frames,
                                          t.sums[TICKS] > 0 ? ", runs the game tick" : "");
            }
        if (!text.empty()) text += ", ";
        text += std::format("{} {:.2f}{}", thread_text(id), double(cpu_ns) / 1e6 / frames, inside_text);
    }
    line(std::format("call times: the busiest threads, processor ms a frame: {}; all {} threads {:.2f}", text,
                     busy.size(), double(all) / 1e6 / frames));
}

std::atomic<uint64_t> FRAMES{0};

void run() {
    SetThreadDescription(GetCurrentThread(), L"vicious-call-times");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    // By slot: its sums at the last look, and its thread's creation and
    // processor time.
    std::vector<Sums> last(SLOTS, Sums{});
    std::vector<std::optional<std::pair<uint64_t, uint64_t>>> last_cpu(SLOTS);
    // By slot and wait row: the waits and nanoseconds at the last look.
    std::vector<std::array<std::pair<uint64_t, uint64_t>, WAIT_ROWS + 1>> last_waits(SLOTS);
    auto threads_before = process_threads();
    uint64_t frames_before = FRAMES.load(RELAXED);
    for (;;) {
        Sleep(EVERY_S * 1000);
        const uint64_t frames_now = FRAMES.load(RELAXED);
        const double frames = double(frames_now - frames_before);
        frames_before = frames_now;
        const uint32_t taken = std::min(TAKEN.load(RELAXED), SLOTS);
        std::vector<Seen> seen;
        for (uint32_t i = 0; i < taken; ++i) {
            const uint32_t id = SLOT[i].thread.load(RELAXED);
            if (id == 0) continue;
            Sums now{};
            for (size_t k = 0; k < SUMS; ++k) now[k] = SLOT[i].sums[k].load(RELAXED);
            Seen s;
            s.id = id;
            for (size_t k = 0; k < SUMS; ++k) s.sums[k] = now[k] - last[i][k];
            last[i] = now;
            const std::optional<ThreadTimes> t = thread_times(id);
            // Processor time since the last look, of the same thread (not a
            // later one with its id).
            if (t && last_cpu[i] && last_cpu[i]->first == t->created)
                s.cpu = (t->time > last_cpu[i]->second ? t->time - last_cpu[i]->second : 0) * 100;
            last_cpu[i] = t ? std::optional(std::pair{t->created, t->time}) : std::nullopt;
            if (t) s.name = t->name;
            s.ours = ours(s.name);
            const WaitRows& w = WAITS[i];
            for (size_t r = 0; r <= WAIT_ROWS; ++r) {
                const uint64_t n = w.count[r].load(RELAXED), spent = w.ns[r].load(RELAXED);
                auto& [n_before, spent_before] = last_waits[i][r];
                if (n > n_before) {
                    const uint64_t d = spent > spent_before ? spent - spent_before : 0;
                    s.waits.emplace_back(r < WAIT_ROWS ? w.object[r].load(RELAXED) : 0, n - n_before, d);
                    s.wait_ns += d;
                }
                n_before = n;
                spent_before = spent;
            }
            seen.push_back(std::move(s));
        }
        auto threads_now = process_threads();
        if (frames < 1.0) {
            threads_before = std::move(threads_now);
            continue;
        }
        lines(seen, frames);
        wait_lines(seen, frames);
        busiest_line(threads_now, threads_before, seen, frames);
        threads_before = std::move(threads_now);
    }
}

}  // namespace

bool look() {
    char v[8]{};
    const DWORD n = GetEnvironmentVariableA("VICIOUS_CALL_TIMES", v, sizeof v);
    const bool on = n > 0 && n < sizeof v && !(n == 1 && v[0] == '0');
    STATE.store(on ? 2 : 1, RELAXED);
    return on;
}

bool opened(Group group) {
    Here& h = HERE;
    h.calls += 1;
    if (h.calls == 1) {
        h.group = group;
        h.began = Clock::now();
        h.waited = 0;
    }
    return true;
}

void closed() {
    Here& h = HERE;
    if (h.calls == 0) return;
    h.calls -= 1;
    if (h.calls != 0) return;
    const uint64_t in = ns(Clock::now() - h.began);
    // A wait still open (its guard outlives the call) counts up to now.
    const uint64_t w = std::min(h.waited, in);
    if (Slot* s = slot(h)) {
        const size_t g = size_t(h.group) * 3;
        add(*s, g, 1);
        add(*s, g + 1, in);
        add(*s, g + 2, w);
        if (h.ticking) {
            add(*s, TICKS + 2, in);
            add(*s, TICKS + 3, w);
        }
    }
    h.waited = 0;
}

bool wait_began() {
    Here& h = HERE;
    if (h.calls == 0) return false;
    h.waits += 1;
    if (h.waits == 1) h.wait_began = Clock::now();
    return true;
}

void wait_ended() {
    Here& h = HERE;
    if (h.waits == 0) return;
    h.waits -= 1;
    if (h.waits == 0) h.waited += ns(Clock::now() - h.wait_began);
}

void tick(bool begin) {
    if (!on()) return;
    Here& h = HERE;
    if (begin) {
        h.ticking = true;
        h.tick_began = Clock::now();
    } else if (h.ticking) {
        h.ticking = false;
        if (Slot* s = slot(h)) {
            add(*s, TICKS, 1);
            add(*s, TICKS + 1, ns(Clock::now() - h.tick_began));
        }
    }
}

void waited_on(uintptr_t object, uint64_t n) {
    if (!on() || object == 0) return;
    Here& h = HERE;
    if (!slot(h)) return;
    WaitRows& w = WAITS[h.slot];
    size_t row = WAIT_ROWS;
    for (size_t i = 0; i < WAIT_ROWS; ++i) {
        const uintptr_t o = w.object[i].load(RELAXED);
        if (o == object) {
            row = i;
            break;
        }
        if (o == 0) {
            w.object[i].store(object, RELAXED);
            row = i;
            break;
        }
    }
    w.count[row].store(w.count[row].load(RELAXED) + 1, RELAXED);
    w.ns[row].store(w.ns[row].load(RELAXED) + n, RELAXED);
}

void signalled(uintptr_t object, Signal how) {
    if (!on() || object == 0) return;
    SignalRow* r = signal_row(object, true);
    if (!r) return;
    if (how == Signal::FenceAsked) {
        r->fence.store(1, RELAXED);
        return;
    }
    r->thread.store(GetCurrentThreadId(), RELAXED);
    r->how.store(uint8_t(how), RELAXED);
    r->sets.fetch_add(1, RELAXED);
}

void frame() {
    if (!on()) return;
    FRAMES.fetch_add(1, RELAXED);
    static std::once_flag started;
    std::call_once(started, [] {
        try {
            std::thread(run).detach();
            line(std::format("call times: lines every {} s (VICIOUS_CALL_TIMES)", EVERY_S));
        } catch (...) {
            log_line(Area::Full, 2, TARGET, "call times: their thread was not made");
        }
    });
}

}  // namespace vicious::core::calltimes
