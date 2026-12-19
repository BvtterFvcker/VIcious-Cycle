// Where the title's update and render threads spend their time: a sampler.
//
// Most slow frames are the title's simulation: the in-game tick
// (frame_game_state_ingame_tick_q) on the update thread, which mostly waits
// on the render side. This says where the update thread and the render
// thread (the one that runs frame_run_render_phases) are when they are
// looked at. About 250 times a second a thread of ours suspends each in
// turn, reads its instruction pointer and the top of its stack into buffers
// made beforehand (no allocation, lock or log while it is suspended) and
// resumes it at once. Afterwards each sample counts for the title function
// it was in (by the image's .pdata) or, outside the title's code, for the
// function it was in (module and offset) together with the two title
// functions the nearest title return addresses on its stack name: who made
// the call or the wait, and who called that. Once a minute a line for each
// thread gives the share of its samples in the title's code and the places
// with the most samples.
//
// The title's other threads (its job workers, streaming, audio and the
// rest, as the title made them) are looked at too, four of them at each
// look in turn (VICIOUS_SIM_SAMPLES_WORKERS, on unless 0): a line a minute
// for all of them added up, each place with the title functions that made
// the call or the wait, so the work the update thread waits on is named.
//
// VICIOUS_SIM_SAMPLES=1 turns it on (off by default); VICIOUS_SIM_SAMPLES_HZ (25 to 1000,
// 250 by default) sets the rate. Each look stops a thread for a few
// microseconds: at 250 a second about a thousandth of its time.

#include "app/simsample.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/image.h"
#include "bridge/hle.h"
#include "hle/common.h"

namespace vicious::app::simsample {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_simsample";

// The top of the stack copied at each look.
constexpr size_t STACK_BYTES = 1024;
// Places named in a line.
constexpr size_t TOP = 16;
constexpr ULONGLONG LINE_MS = 60'000;
// What a sample's place is marked by when it has no function.
constexpr uint32_t NONE = UINT32_MAX;

std::atomic<DWORD> UPDATE_THREAD{0};
std::atomic<DWORD> RENDER_THREAD{0};
// The threads that record the title's command lists, as they are first seen.
constexpr size_t RECORDERS = 16;
std::atomic<DWORD> RECORDER[RECORDERS] = {};
std::atomic<bool> RECORDERS_ON{false};
// The title's other threads, from the list of those it made (placement.cpp);
// looked at this many at a look, in turn.
constexpr size_t WORKERS = 256;
constexpr size_t WORKERS_A_LOOK = 4;
std::atomic<DWORD> WORKER[WORKERS] = {};
std::atomic<bool> WORKERS_ON{false};

struct Function {
    uint32_t begin = 0, end = 0;
};

struct Title {
    uintptr_t base = 0;
    uintptr_t text_lo = 0, text_hi = 0;
    std::vector<Function> functions;
    DWORD hz = 250;
};
Title TITLE;

// The title function holding `address` (its start's offset in the image),
// or the offset itself when the table names none.
uint32_t title_function(uintptr_t address) {
    const uint32_t rva = uint32_t(address - TITLE.base);
    const auto& fs = TITLE.functions;
    auto it = std::upper_bound(fs.begin(), fs.end(), rva, [](uint32_t r, const Function& f) { return r < f.begin; });
    if (it != fs.begin()) {
        --it;
        if (rva >= it->begin && rva < it->end) return it->begin;
    }
    return rva;
}

bool in_title_code(uintptr_t a) { return a >= TITLE.text_lo && a < TITLE.text_hi; }

// A sample's place: in the title, the function's offset (`outside` 0);
// elsewhere the address of the function it was in (or of the instruction,
// when no table names one) and the title functions that called it (the
// nearest, then the next).
struct Place {
    uintptr_t outside = 0;
    uint32_t title = NONE;
    uint32_t caller = NONE;
    bool operator<(const Place& o) const {
        if (outside != o.outside) return outside < o.outside;
        if (title != o.title) return title < o.title;
        return caller < o.caller;
    }
};

Place place_of(uintptr_t rip, const uint8_t* stack, size_t copied) {
    if (in_title_code(rip)) return {0, title_function(rip)};
    Place p;
    DWORD64 image = 0;
    if (const PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(rip, &image, nullptr))
        p.outside = uintptr_t(image) + f->BeginAddress;
    else
        p.outside = rip;
    for (size_t o = 0; o + 8 <= copied; o += 8) {
        uintptr_t v = 0;
        std::memcpy(&v, stack + o, 8);
        if (!in_title_code(v)) continue;
        const uint32_t f = title_function(v);
        if (p.title == NONE) {
            p.title = f;
        } else if (f != p.title) {
            p.caller = f;
            break;
        }
    }
    return p;
}

// `module+offset` for an address outside the title, the module's name kept
// by its base.
std::string outside_name(uintptr_t address, std::map<uintptr_t, std::string>& names) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &module) ||
        !module)
        return hle::hex(address);
    const uintptr_t base = reinterpret_cast<uintptr_t>(module);
    auto it = names.find(base);
    if (it == names.end()) {
        wchar_t path[MAX_PATH] = {};
        const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
        std::string name;
        const wchar_t* last = path;
        for (DWORD i = 0; i < n; i++)
            if (path[i] == L'\\' || path[i] == L'/') last = path + i + 1;
        for (const wchar_t* c = last; *c; c++) name += *c < 128 ? char(*c) : '?';
        it = names.emplace(base, name.empty() ? std::string("?") : name).first;
    }
    return it->second + "+" + hle::hex(address - base);
}

void line(std::string_view thread, const std::map<Place, uint32_t>& counts, uint64_t samples, uint64_t missed,
          double seconds, std::map<uintptr_t, std::string>& names, size_t top = TOP) {
    if (samples == 0) return;
    uint64_t in_title = 0;
    std::vector<std::pair<uint32_t, Place>> sorted;
    sorted.reserve(counts.size());
    for (const auto& [p, n] : counts) {
        if (p.outside == 0) in_title += n;
        sorted.push_back({n, p});
    }
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    const auto share = [&](uint64_t n) { return 100.0 * double(n) / double(samples); };
    std::string text = std::format(
        "{}: {} samples over {:.0f} s ({} missed): in the title's code {:.1f} %, elsewhere {:.1f} %; most:", thread,
        samples, seconds, missed, share(in_title), share(samples - in_title));
    for (size_t i = 0; i < std::min(top, sorted.size()); i++) {
        const auto& [n, p] = sorted[i];
        text += i ? "; " : " ";
        if (p.outside == 0) {
            text += "title+" + hle::hex(p.title);
        } else {
            text += outside_name(p.outside, names);
            if (p.title == NONE)
                text += " (no title caller)";
            else if (p.caller == NONE)
                text += " (from title+" + hle::hex(p.title) + ")";
            else
                text += " (from title+" + hle::hex(p.title) + " < title+" + hle::hex(p.caller) + ")";
        }
        text += std::format(" {:.1f} %", share(n));
    }
    hle::log(Level::Info, TARGET, text);
}

// A thread looked at: where to find its id, and what its looks found.
struct Watched {
    std::string_view name;
    std::atomic<DWORD>* id = nullptr;
    DWORD held_id = 0;
    HANDLE held = nullptr;
    bool open_failed = false;
    std::map<Place, uint32_t> counts;
    uint64_t samples = 0, missed = 0;
};

// One look at `w`'s thread, with `stack` the buffer for its stack's top.
void look(Watched& w, std::vector<uint8_t>& stack) {
    const DWORD id = w.id->load(std::memory_order_relaxed);
    if (id == 0) return;
    if (id != w.held_id) {
        if (w.held) CloseHandle(w.held);
        w.held = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE, id);
        w.held_id = id;
        if (!w.held && !w.open_failed) {
            w.open_failed = true;
            hle::log(Level::Warn, TARGET, std::string(w.name) + " sampler: the thread could not be opened");
        }
    }
    if (!w.held) return;

    // Nothing allocated, locked or logged from here to the resume.
    CONTEXT context{};
    context.ContextFlags = CONTEXT_CONTROL;
    size_t copied = 0;
    if (SuspendThread(w.held) == DWORD(-1)) {
        w.missed++;
        return;
    }
    const bool got = GetThreadContext(w.held, &context) != 0;
    if (got) {
        MEMORY_BASIC_INFORMATION m{};
        if (VirtualQuery(reinterpret_cast<const void*>(context.Rsp), &m, sizeof m) == sizeof m &&
            m.State == MEM_COMMIT && !(m.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
            const uintptr_t end = reinterpret_cast<uintptr_t>(m.BaseAddress) + m.RegionSize;
            copied = std::min<size_t>(STACK_BYTES, end - context.Rsp);
            std::memcpy(stack.data(), reinterpret_cast<const void*>(context.Rsp), copied);
        }
    }
    ResumeThread(w.held);

    if (!got) {
        w.missed++;
        return;
    }
    w.samples++;
    w.counts[place_of(context.Rip, stack.data(), copied)]++;
}

DWORD WINAPI run(void*) {
    SetThreadDescription(GetCurrentThread(), L"vicious thread sampler");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    std::vector<uint8_t> stack(STACK_BYTES);
    std::map<uintptr_t, std::string> names;
    Watched watched[2];
    watched[0].name = "update thread";
    watched[0].id = &UPDATE_THREAD;
    watched[1].name = "render thread";
    watched[1].id = &RENDER_THREAD;
    // The recording threads: one line for all of them, each function outside
    // the title counted once whoever in the title called it.
    Watched recorders[RECORDERS];
    for (size_t i = 0; i < RECORDERS; i++) {
        recorders[i].name = "recording thread";
        recorders[i].id = &RECORDER[i];
    }
    const bool with_recorders = RECORDERS_ON.load(std::memory_order_relaxed);
    // The title's other threads: the list asked again every second, the
    // update, render and recording threads left out of it.
    const bool with_workers = WORKERS_ON.load(std::memory_order_relaxed);
    std::vector<Watched> workers(WORKERS);
    for (size_t i = 0; i < WORKERS; i++) {
        workers[i].name = "title thread";
        workers[i].id = &WORKER[i];
    }
    std::vector<uint32_t> listed(WORKERS);
    size_t worker_count = 0, worker_next = 0;
    ULONGLONG listed_at = 0;
    const DWORD period = std::max<DWORD>(1, 1000 / TITLE.hz);
    ULONGLONG since = GetTickCount64();
    for (;;) {
        Sleep(period);
        if (UPDATE_THREAD.load(std::memory_order_relaxed) == 0) {
            since = GetTickCount64();
            continue;
        }
        for (Watched& w : watched) look(w, stack);
        if (with_recorders)
            for (Watched& w : recorders) look(w, stack);
        if (with_workers) {
            if (const ULONGLONG t = GetTickCount64(); t - listed_at >= 1000) {
                listed_at = t;
                const size_t n = vicious_hle_title_threads(listed.data(), listed.size());
                worker_count = 0;
                for (size_t i = 0; i < n; i++) {
                    const DWORD id = listed[i];
                    bool other = id != UPDATE_THREAD.load(std::memory_order_relaxed) &&
                                 id != RENDER_THREAD.load(std::memory_order_relaxed);
                    for (size_t r = 0; other && r < RECORDERS; r++)
                        if (RECORDER[r].load(std::memory_order_relaxed) == id) other = false;
                    if (other) WORKER[worker_count++].store(id, std::memory_order_relaxed);
                }
                for (size_t i = worker_count; i < WORKERS; i++) WORKER[i].store(0, std::memory_order_relaxed);
            }
            for (size_t k = 0; k < std::min(WORKERS_A_LOOK, worker_count); k++) {
                look(workers[worker_next % worker_count], stack);
                worker_next = (worker_next + 1) % worker_count;
            }
        }
        const ULONGLONG now = GetTickCount64();
        if (now - since >= LINE_MS) {
            for (Watched& w : watched) {
                line(w.name, w.counts, w.samples, w.missed, double(now - since) / 1000.0, names);
                w.counts.clear();
                w.samples = 0;
                w.missed = 0;
            }
            if (with_recorders) {
                std::map<Place, uint32_t> all;
                uint64_t samples = 0, missed = 0, threads = 0;
                for (Watched& w : recorders) {
                    if (w.samples > 0) threads++;
                    for (const auto& [p, n] : w.counts)
                        all[p.outside == 0 ? p : Place{p.outside, NONE, NONE}] += n;
                    samples += w.samples;
                    missed += w.missed;
                    w.counts.clear();
                    w.samples = 0;
                    w.missed = 0;
                }
                line(std::format("recording threads ({}, their samples added up)", threads), all, samples, missed,
                     double(now - since) / 1000.0, names, 40);
            }
            if (with_workers) {
                std::map<Place, uint32_t> all;
                uint64_t samples = 0, missed = 0, threads = 0;
                for (Watched& w : workers) {
                    if (w.samples > 0) threads++;
                    for (const auto& [p, n] : w.counts) all[p] += n;
                    samples += w.samples;
                    missed += w.missed;
                    w.counts.clear();
                    w.samples = 0;
                    w.missed = 0;
                }
                line(std::format("the title's other threads ({}, {} at a look in turn, their samples added up)", threads,
                                 WORKERS_A_LOOK),
                     all, samples, missed, double(now - since) / 1000.0, names, 40);
            }
            since = now;
        }
    }
}

}  // namespace

void start(uintptr_t base, const std::vector<titlecpu::Section>& sections) {
    // Off unless asked for (VICIOUS_SIM_SAMPLES=1): each look stops the
    // threads it samples for a moment, so measuring runs only.
    if (const auto v = hle::env_trimmed("VICIOUS_SIM_SAMPLES"); !v || v->empty() || *v == "0") {
        hle::log(Level::Info, TARGET, "update thread sampler: off (VICIOUS_SIM_SAMPLES=1 turns it on)");
        return;
    }
    const titlecpu::Section* text = nullptr;
    const titlecpu::Section* pdata = nullptr;
    for (const auto& s : sections) {
        if (image::same_name(s.name, ".text")) text = &s;
        if (image::same_name(s.name, ".pdata")) pdata = &s;
    }
    if (!text) {
        hle::log(Level::Warn, TARGET, "update thread sampler: the title has no .text; not started");
        return;
    }
    TITLE.base = base;
    TITLE.text_lo = base + text->rva;
    TITLE.text_hi = base + text->rva + text->size;
    if (pdata) {
        for (size_t o = 0; o + 12 <= pdata->size; o += 12) {
            uint32_t b = 0, e = 0;
            std::memcpy(&b, reinterpret_cast<const void*>(base + pdata->rva + o), 4);
            std::memcpy(&e, reinterpret_cast<const void*>(base + pdata->rva + o + 4), 4);
            if (e > b && b >= text->rva && e <= text->rva + text->size) TITLE.functions.push_back({b, e});
        }
        std::sort(TITLE.functions.begin(), TITLE.functions.end(),
                  [](const Function& a, const Function& b) { return a.begin < b.begin; });
    }
    if (const auto v = hle::env_trimmed("VICIOUS_SIM_SAMPLES_HZ"); v && !v->empty()) {
        DWORD hz = 0;
        bool digits = v->size() <= 4;
        for (const char c : *v) {
            if (c < '0' || c > '9') digits = false;
            else hz = hz * 10 + DWORD(c - '0');
        }
        if (digits) TITLE.hz = std::clamp<DWORD>(hz, 25, 1000);
        else hle::log(Level::Warn, TARGET, "update thread sampler: VICIOUS_SIM_SAMPLES_HZ is not a number; 250 used");
    }
    {
        const auto v = hle::env_trimmed("VICIOUS_SIM_SAMPLES_RECORDERS");
        RECORDERS_ON.store(!(v && *v == "0"), std::memory_order_relaxed);
        hle::log(Level::Info, TARGET,
                 std::format("update thread sampler: the threads that record the title's command lists sampled too "
                             "(VICIOUS_SIM_SAMPLES_RECORDERS) on={}",
                             RECORDERS_ON.load(std::memory_order_relaxed)));
    }
    {
        const auto v = hle::env_trimmed("VICIOUS_SIM_SAMPLES_WORKERS");
        WORKERS_ON.store(!(v && *v == "0"), std::memory_order_relaxed);
        hle::log(Level::Info, TARGET,
                 std::format("update thread sampler: the title's other threads (its job workers and the rest) sampled "
                             "too, {} at a look in turn (VICIOUS_SIM_SAMPLES_WORKERS) on={}",
                             WORKERS_A_LOOK, WORKERS_ON.load(std::memory_order_relaxed)));
    }
    const HANDLE thread = CreateThread(nullptr, 64 * 1024, &run, nullptr, 0, nullptr);
    if (!thread) {
        hle::log(Level::Warn, TARGET, "update thread sampler: its thread was not made");
        return;
    }
    CloseHandle(thread);
    hle::log(Level::Info, TARGET,
             std::format("update thread sampler: {} looks a second at the thread that runs the in-game tick, a line a "
                         "minute of where it and the render thread were ({} title functions known) "
                         "(VICIOUS_SIM_SAMPLES=1)",
                         TITLE.hz, TITLE.functions.size()));
}

void tick() {
    const DWORD me = GetCurrentThreadId();
    if (UPDATE_THREAD.load(std::memory_order_relaxed) != me) UPDATE_THREAD.store(me, std::memory_order_relaxed);
}

void render_tick() {
    const DWORD me = GetCurrentThreadId();
    if (RENDER_THREAD.load(std::memory_order_relaxed) != me) RENDER_THREAD.store(me, std::memory_order_relaxed);
}

void record_tick() {
    // (Noted once the sampler looks at recording threads: a task run before
    // it started is not the thread's last.)
    thread_local bool noted = false;
    if (noted) return;
    if (!RECORDERS_ON.load(std::memory_order_relaxed)) return;
    noted = true;
    const DWORD me = GetCurrentThreadId();
    for (auto& slot : RECORDER) {
        DWORD empty = 0;
        if (slot.load(std::memory_order_relaxed) == me) return;
        if (slot.compare_exchange_strong(empty, me, std::memory_order_relaxed)) return;
    }
}

}  // namespace vicious::app::simsample
