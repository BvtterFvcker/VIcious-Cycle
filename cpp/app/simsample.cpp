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
// A line more says what the title's own draw, dispatch and barrier functions
// cost on the recording and the render threads: how much of their time stands
// under one of them, and there in the title's code, in ours, in the system's
// and the driver's, or asleep, by the function the draw had called.
//
// VICIOUS_SIM_SAMPLES=1 turns it on (off by default); VICIOUS_SIM_SAMPLES_HZ (25 to 1000,
// 250 by default) sets the rate. Each look stops a thread for a few
// microseconds: at 250 a second about a thousandth of its time.
//
// VICIOUS_FREEZE_LOOK=1 (off by default) looks at every thread of the
// process, whoever made it, but only while one frame of the update thread
// has already lasted 100 ms (another number of 30 and more: that many): which
// of them ran and where the others wait, with the processor time, page faults
// and file reads of that frame.

#include "app/simsample.h"

#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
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
#include "hle/waitchain.h"

namespace vicious::app::simsample {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_simsample";

// The top of the stack copied at each look.
constexpr size_t STACK_BYTES = 65536;
// Places named in a line.
constexpr size_t TOP = 16;
constexpr ULONGLONG LINE_MS = 60'000;
// What a sample's place is marked by when it has no function.
constexpr uint32_t NONE = UINT32_MAX;

std::atomic<DWORD> UPDATE_THREAD{0};
std::atomic<DWORD> RENDER_THREAD{0};
// Whether the render thread is in frame_run_render_phases.
std::atomic<bool> PHASES_RUN{false};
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

struct Title {
    uintptr_t base = 0;
    uintptr_t text_lo = 0, text_hi = 0;
    image::Functions functions;
    DWORD hz = 250;
};
Title TITLE;

// The title function holding `address` (its start's offset in the image),
// or the offset itself when the table names none.
uint32_t title_function(uintptr_t address) {
    const uint32_t rva = uint32_t(address - TITLE.base);
    const image::Function* const f = TITLE.functions.holding(rva);
    return f ? f->begin : rva;
}

bool in_title_code(uintptr_t a) { return a >= TITLE.text_lo && a < TITLE.text_hi; }

// Old footprints in the snow lie. Walk the trail back step by step: copy of the snow in hand, each step says where the
// one before it stood. Trail ends or goes off the copy: stop. Bad snow bites: caught, what was walked is kept.
size_t trail_back(CONTEXT* c, const uint8_t* snow, size_t len, uintptr_t* steps, size_t most) {
    const uintptr_t was = c->Rsp, here = reinterpret_cast<uintptr_t>(snow), end = here + len;
    size_t n = 0;
    __try {
        c->Rsp = here;
        while (n < most) {
            // (every hand that points into the old snow points into the copy)
            for (DWORD64* hand = &c->Rax; hand <= &c->R15; ++hand)
                if (hand != &c->Rsp && *hand >= was && *hand < was + len) *hand = *hand - was + here;
            DWORD64 image = 0;
            if (const PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c->Rip, &image, nullptr)) {
                void* data = nullptr;
                DWORD64 frame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c->Rip, f, c, &data, &frame, nullptr);
            } else {
                // No map of this ground: the next print that lies on mapped ground, not far.
                uintptr_t to = 0;
                for (int look = 0; look < 64 && c->Rsp + 8 <= end; ++look) {
                    to = *reinterpret_cast<const uintptr_t*>(c->Rsp);
                    c->Rsp += 8;
                    DWORD64 other = 0;
                    if (to > 0x10000 && RtlLookupFunctionEntry(to, &other, nullptr)) break;
                    to = 0;
                }
                c->Rip = to;
            }
            if (c->Rip == 0 || c->Rsp < here || c->Rsp + 8 > end) break;
            steps[n++] = c->Rip;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return n;
}

// The snow after the walk holds only true steps, nearest first. Nothing walked: left as it was.
size_t only_true_steps(CONTEXT context, std::vector<uint8_t>& stack, size_t copied) {
    uintptr_t steps[256];
    // (big prints lie on sixteen: the copy lies as the old snow lay)
    const size_t off = context.Rsp & 15;
    if (off && copied) std::memmove(stack.data() + off, stack.data(), copied);
    const size_t n = copied ? trail_back(&context, stack.data() + off, copied, steps, std::size(steps)) : 0;
    if (off && n < 2) std::memmove(stack.data(), stack.data() + off, copied);
    if (n < 2) return copied;
    std::memcpy(stack.data(), steps, n * 8);
    return n * 8;
}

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

// Whether a thread that stands at `address`, outside the title, sleeps: one of
// the system's calls that wait.
bool asleep(uintptr_t address) {
    static const std::array<uintptr_t, 9> waits = [] {
        constexpr const char* NAMES[] = {"NtWaitForSingleObject", "NtWaitForMultipleObjects", "NtDelayExecution",
                                         "NtWaitForAlertByThreadId", "NtWaitForKeyedEvent", "NtRemoveIoCompletion",
                                         "NtRemoveIoCompletionEx", "NtSignalAndWaitForSingleObject",
                                         "NtWaitForWorkViaWorkerFactory"};
        std::array<uintptr_t, 9> at{};
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        for (size_t i = 0; i < at.size(); i++) at[i] = reinterpret_cast<uintptr_t>(GetProcAddress(ntdll, NAMES[i]));
        return at;
    }();
    // (The place is the call's own few bytes.)
    return std::any_of(waits.begin(), waits.end(), [&](uintptr_t w) { return w != 0 && address >= w && address < w + 32; });
}

// A thread's (or a kind of threads') places: those it works at, most first and
// in parts of the working samples, then those it sleeps at, in parts of all.
void line(std::string_view thread, const std::map<Place, uint32_t>& counts, uint64_t samples, uint64_t missed,
          double seconds, std::map<uintptr_t, std::string>& names, size_t top = TOP) {
    if (samples == 0) return;
    uint64_t in_title = 0;
    std::vector<std::pair<uint32_t, Place>> work, sleep;
    uint64_t working = 0;
    for (const auto& [p, n] : counts) {
        if (p.outside == 0) in_title += n;
        const bool sleeps = p.outside != 0 && asleep(p.outside);
        (sleeps ? sleep : work).push_back({n, p});
        if (!sleeps) working += n;
    }
    const auto share = [&](uint64_t n) { return 100.0 * double(n) / double(samples); };
    std::string text = std::format(
        "{}: {} samples over {:.0f} s ({} missed): at work {:.1f} %, in the title's code {:.1f} %; at work most:", thread,
        samples, seconds, missed, share(working), share(in_title));
    const auto list = [&](std::vector<std::pair<uint32_t, Place>>& sorted, size_t most, uint64_t of) {
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (size_t i = 0; i < std::min(most, sorted.size()); i++) {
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
            text += std::format(" {:.1f} %", 100.0 * double(n) / double(std::max<uint64_t>(of, 1)));
        }
    };
    list(work, top, working);
    text += "; asleep most:";
    list(sleep, std::min<size_t>(top, 12), samples);
    hle::log(Level::Info, TARGET, text);
}

// Our own program's code, and the functions of it a sample stands in: the
// function it was in when that is not ours, then ours from the innermost on.
struct Ours {
    uintptr_t base = 0, lo = 0, hi = 0;
};
const Ours& ours() {
    static const Ours found = [] {
        Ours o;
        o.base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(o.base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(o.base + size_t(dos->e_lfanew));
        o.lo = o.base + nt->OptionalHeader.BaseOfCode;
        o.hi = o.lo + nt->OptionalHeader.SizeOfCode;
        return o;
    }();
    return found;
}
using OurPlace = std::array<uintptr_t, 5>;

OurPlace our_place_of(uintptr_t rip, const uint8_t* stack, size_t copied) {
    const Ours& o = ours();
    OurPlace p{};
    const auto function = [&](uintptr_t a) {
        DWORD64 image = 0;
        const PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(a, &image, nullptr);
        return f ? uintptr_t(image) + f->BeginAddress : a;
    };
    size_t n = 1;
    if (rip >= o.lo && rip < o.hi) p[n++] = function(rip);
    else p[0] = function(rip);
    for (size_t at = 0; at + 8 <= copied && n < p.size(); at += 8) {
        uintptr_t v = 0;
        std::memcpy(&v, stack + at, 8);
        if (v < o.lo || v >= o.hi) continue;
        const uintptr_t f = function(v);
        if (f != p[n - 1]) p[n++] = f;
    }
    return p;
}

// The title's lighting phase (title+0x15b4aa0 to +0x15b6d84, cut in parts by
// phasesplit.cpp): the call in it a sample stands under (the outermost return
// address on the stack that lies in it), 0 for none.
constexpr uint32_t LIGHTING_LO = 0x15B'4AA0, LIGHTING_HI = 0x15B'6D90;
uint32_t lighting_call(uintptr_t rip, const uint8_t* stack, size_t copied) {
    uint32_t found = 0;
    const auto look = [&](uintptr_t a) {
        const uintptr_t rva = a - TITLE.base;
        if (rva >= LIGHTING_LO && rva < LIGHTING_HI) found = uint32_t(rva);
    };
    look(rip);
    for (size_t at = 0; at + 8 <= copied; at += 8) {
        uintptr_t v = 0;
        std::memcpy(&v, stack + at, 8);
        look(v);
    }
    return found;
}

// The title's functions that put a draw, a dispatch or the barriers gathered
// before one into its list, by their begin in the image.
struct Drawing {
    uint32_t begin;
    uint8_t kind;
};
constexpr std::array<std::string_view, 3> DRAWING_KINDS = {"draws", "dispatches", "barriers outside both"};
constexpr Drawing DRAWING[] = {
    {0xBFA70, 0},   {0x274750, 0},  {0x248CE00, 0}, {0x555E640, 0}, {0x248D000, 0}, {0x248D350, 0}, {0x4E33E10, 0},
    {0x248D1B0, 0}, {0x248D500, 0}, {0x555E800, 0}, {0x56A20, 1},   {0x248CA90, 1}, {0x248CBE0, 1}, {0x13E340, 1},
    {0x94360, 1},   {0x248CD20, 1}, {0x320E0, 2},   {0x4DA61B0, 2}};
// Where in one of them a sample stood: its kind, the title's function it had
// called (its own begin: none), and whose code that was in.
enum Whose : uint8_t { TITLES, OUR_OWN, SYSTEMS, SLEEPS, WHOSE_N };
using DrawPlace = std::array<uint32_t, 3>;

std::optional<DrawPlace> draw_place(uintptr_t rip, const uint8_t* stack, size_t copied) {
    uint32_t called = NONE;
    DrawPlace p{NONE, NONE, 0};
    // (Barriers go out from inside a draw too: then they are the draw's.)
    const auto look = [&](uintptr_t a) {
        if (!in_title_code(a)) return false;
        const uint32_t f = title_function(a);
        for (const Drawing& d : DRAWING) {
            if (d.begin != f) continue;
            if (p[0] == NONE || d.kind != 2) p = {d.kind, called == NONE ? f : called, 0};
            return d.kind != 2;
        }
        called = f;
        return false;
    };
    bool done = look(rip);
    for (size_t at = 0; at + 8 <= copied && !done; at += 8) {
        uintptr_t v = 0;
        std::memcpy(&v, stack + at, 8);
        done = look(v);
    }
    if (p[0] == NONE) return std::nullopt;
    const Ours& o = ours();
    p[2] = in_title_code(rip) ? TITLES : rip >= o.lo && rip < o.hi ? OUR_OWN : asleep(rip) ? SLEEPS : SYSTEMS;
    return p;
}

void drawing_line(std::string_view thread, const std::map<DrawPlace, uint32_t>& counts, uint64_t samples) {
    if (samples == 0) return;
    const auto share = [&](uint64_t n) { return 100.0 * double(n) / double(samples); };
    std::string text = std::format("{}: of {} samples", thread, samples);
    for (uint32_t kind = 0; kind < DRAWING_KINDS.size(); kind++) {
        std::array<uint64_t, WHOSE_N> whose{};
        std::map<uint32_t, uint64_t> called;
        uint64_t sum = 0;
        for (const auto& [p, n] : counts) {
            if (p[0] != kind) continue;
            whose[p[2]] += n;
            called[p[1]] += n;
            sum += n;
        }
        std::vector<std::pair<uint64_t, uint32_t>> sorted;
        for (const auto& [f, n] : called) sorted.push_back({n, f});
        std::sort(sorted.rbegin(), sorted.rend());
        text += std::format("; {} {:.2f} % (the title's code {:.2f}, ours {:.2f}, the system's and the driver's {:.2f}, "
                            "asleep {:.2f}; by the function called:",
                            DRAWING_KINDS[kind], share(sum), share(whose[TITLES]), share(whose[OUR_OWN]),
                            share(whose[SYSTEMS]), share(whose[SLEEPS]));
        for (size_t i = 0; i < std::min<size_t>(24, sorted.size()); i++)
            text += std::format(" title+{} {:.2f}", hle::hex(sorted[i].second), share(sorted[i].first));
        text += ")";
    }
    hle::log(Level::Info, TARGET, text);
}

// The time of each of our functions over all places: alone (the innermost of
// ours) and with what it calls.
void our_sums(std::string_view thread, const std::map<OurPlace, uint32_t>& counts, uint64_t samples, size_t top) {
    if (samples == 0) return;
    std::map<uintptr_t, uint64_t> alone, inside;
    for (const auto& [p, n] : counts) {
        if (p[1]) alone[p[1]] += n;
        for (size_t k = 1; k < p.size() && p[k]; k++)
            if (std::find(p.begin() + 1, p.begin() + k, p[k]) == p.begin() + k) inside[p[k]] += n;
    }
    const auto say = [&](std::string_view what, const std::map<uintptr_t, uint64_t>& sums) {
        std::vector<std::pair<uint64_t, uintptr_t>> sorted;
        for (const auto& [f, n] : sums) sorted.push_back({n, f});
        std::sort(sorted.rbegin(), sorted.rend());
        std::string text = std::format("{} {}:", thread, what);
        for (size_t i = 0; i < std::min(top, sorted.size()); i++)
            text += std::format(" vicious.exe+{} {:.2f} %;", hle::hex(sorted[i].second - ours().base),
                                100.0 * double(sorted[i].first) / double(samples));
        hle::log(Level::Info, TARGET, text);
    };
    say("in our functions alone", alone);
    say("in our functions with their calls", inside);
}

// The places by our own functions, most first.
void our_line(std::string_view thread, const std::map<OurPlace, uint32_t>& counts, uint64_t samples,
              std::map<uintptr_t, std::string>& names, size_t top) {
    if (samples == 0) return;
    std::vector<std::pair<uint32_t, OurPlace>> sorted;
    for (const auto& [p, n] : counts) sorted.push_back({n, p});
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string text = std::format("{} by our functions: {} samples; most:", thread, samples);
    for (size_t i = 0; i < std::min(top, sorted.size()); i++) {
        const auto& [n, p] = sorted[i];
        text += " [";
        if (p[0]) text += outside_name(p[0], names);
        for (size_t k = 1; k < p.size() && p[k]; k++) text += " < vicious.exe+" + hle::hex(p[k] - ours().base);
        text += std::format("] {:.2f} %;", 100.0 * double(n) / double(samples));
    }
    hle::log(Level::Info, TARGET, text);
}

// Our own threads looked at, by the names they gave themselves.
constexpr std::array<const wchar_t*, 2> OWN_NAMES = {L"vicious submit", L"vicious heap pass"};
std::atomic<DWORD> OWN[OWN_NAMES.size()] = {};

void own_threads_find() {
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (all == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 e{};
    e.dwSize = sizeof e;
    const DWORD self = GetCurrentProcessId();
    for (BOOL more = Thread32First(all, &e); more; more = Thread32Next(all, &e)) {
        if (e.th32OwnerProcessID != self) continue;
        const HANDLE t = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, e.th32ThreadID);
        if (!t) continue;
        PWSTR name = nullptr;
        if (SUCCEEDED(GetThreadDescription(t, &name)) && name) {
            for (size_t i = 0; i < OWN_NAMES.size(); i++)
                if (std::wstring_view(name) == OWN_NAMES[i]) OWN[i].store(e.th32ThreadID, std::memory_order_relaxed);
            LocalFree(name);
        }
        CloseHandle(t);
    }
    CloseHandle(all);
}

// The late frames alone: what every thread looked at did in the update
// thread's frames of LATE_MS and more. The looks since its last tick are kept
// until the next one says how long the frame was.
constexpr uint64_t LATE_MS = 80;
constexpr std::array<std::string_view, 6> LATE_GROUPS = {"update thread",      "render thread",        "recording threads",
                                                         "our submit thread", "our heap pass thread", "the title's other threads"};
std::atomic<uint64_t> UPDATE_TICKS{0};
// The group; where it stood; ours from the innermost on; the title's
// functions from the nearest on.
using LatePlace = std::array<uint64_t, 16>;
std::vector<LatePlace> LATE_PENDING;
std::map<LatePlace, uint32_t> LATE_COUNTS;
std::array<uint64_t, LATE_GROUPS.size()> LATE_SAMPLES{};
uint64_t LATE_FRAMES = 0, LATE_TIME = 0;

LatePlace late_place(uint64_t group, uintptr_t rip, const OurPlace& ours_at, const uint8_t* stack, size_t copied) {
    LatePlace p{};
    p[0] = group;
    p[1] = in_title_code(rip) ? 0 : ours_at[0];
    for (size_t i = 0; i < 4; i++) p[2 + i] = in_title_code(rip) ? 0 : ours_at[1 + i];
    size_t n = 6;
    if (in_title_code(rip)) p[n++] = title_function(rip);
    for (size_t o = 0; o + 8 <= copied && n < p.size(); o += 8) {
        uintptr_t v = 0;
        std::memcpy(&v, stack + o, 8);
        if (!in_title_code(v)) continue;
        const uint32_t f = title_function(v);
        if (n == 6 || f != p[n - 1]) p[n++] = f;
    }
    return p;
}

// `most` of `counts` as text, those `of` alone (their first number), most
// first, in per cent of `samples`.
std::string late_text(const std::map<LatePlace, uint32_t>& counts, uint64_t of, uint64_t samples, size_t most,
                      std::map<uintptr_t, std::string>& names) {
    std::vector<std::pair<uint32_t, LatePlace>> sorted;
    for (const auto& [p, n] : counts)
        if (p[0] == of) sorted.push_back({n, p});
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string text;
    for (size_t i = 0; i < std::min(most, sorted.size()); i++) {
        const auto& [n, p] = sorted[i];
        text += " [";
        if (p[1]) text += outside_name(uintptr_t(p[1]), names);
        for (size_t k = 2; k < 6 && p[k]; k++) text += " < vicious.exe+" + hle::hex(p[k] - ours().base);
        text += " |";
        for (size_t k = 6; k < p.size() && p[k]; k++) text += " title+" + hle::hex(p[k]);
        text += std::format("] {:.2f} %;", 100.0 * double(n) / double(std::max<uint64_t>(samples, 1)));
    }
    return text;
}

// Lighting's looks by the call each stood under (its place in the phase) and
// what it stood in there: the calls that take the most are said in full.
std::map<LatePlace, uint32_t> LIGHTING_PLACES;
constexpr size_t LIGHTING_CALLS = 4, LIGHTING_MOST = 70;

// A tick since the last look: the frame it ended, late or not.
void late_ticked() {
    static uint64_t seen = 0;
    static ULONGLONG began = 0;
    const uint64_t ticks = UPDATE_TICKS.load(std::memory_order_relaxed);
    if (ticks == seen) return;
    const ULONGLONG now = GetTickCount64();
    // (More than one tick between two looks: none of them was late.)
    if (began != 0 && ticks == seen + 1 && now - began >= LATE_MS && now - began < 1000) {
        LATE_FRAMES++;
        LATE_TIME += now - began;
        for (const LatePlace& p : LATE_PENDING) {
            LATE_COUNTS[p]++;
            LATE_SAMPLES[p[0]]++;
        }
    }
    LATE_PENDING.clear();
    seen = ticks;
    began = now;
}

void late_lines(std::map<uintptr_t, std::string>& names) {
    if (LATE_FRAMES == 0) return;
    for (size_t g = 0; g < LATE_GROUPS.size(); g++)
        hle::log(Level::Info, TARGET,
                 std::format("late frames ({} of {} ms and more, {:.0f} ms on average): {}: {} samples; most:", LATE_FRAMES,
                             LATE_MS, double(LATE_TIME) / double(LATE_FRAMES), LATE_GROUPS[g], LATE_SAMPLES[g]) +
                     late_text(LATE_COUNTS, g, LATE_SAMPLES[g], 150, names));
    LATE_COUNTS.clear();
    LATE_SAMPLES = {};
    LATE_FRAMES = LATE_TIME = 0;
}

// A thread looked at: where to find its id, and what its looks found.
struct Watched {
    // Its group in the late frames' lines.
    size_t group = 0;
    std::string_view name;
    std::atomic<DWORD>* id = nullptr;
    DWORD held_id = 0;
    HANDLE held = nullptr;
    bool open_failed = false;
    std::map<Place, uint32_t> counts;
    uint64_t samples = 0, missed = 0;
    // Counted by our own functions too.
    bool by_ours = false;
    // (Helper: only which of our caves he stands in.)
    bool ours_only = false;
    std::map<OurPlace, uint32_t> our_counts;
    std::map<uint32_t, uint32_t> lighting;
    std::map<DrawPlace, uint32_t> drawing;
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
    context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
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
    copied = only_true_steps(context, stack, copied);
    w.samples++;
    w.counts[place_of(context.Rip, stack.data(), copied)]++;
    const OurPlace by_ours = our_place_of(context.Rip, stack.data(), copied);
    if (w.by_ours)
        if (const uint32_t call = lighting_call(context.Rip, stack.data(), copied)) {
            w.lighting[call]++;
            LIGHTING_PLACES[late_place(call, context.Rip, by_ours, stack.data(), copied)]++;
        }
    if (w.by_ours)
        if (const auto p = draw_place(context.Rip, stack.data(), copied)) w.drawing[*p]++;
    if ((w.by_ours || w.ours_only) && !in_title_code(context.Rip)) w.our_counts[by_ours]++;
    LATE_PENDING.push_back(late_place(w.group, context.Rip, by_ours, stack.data(), copied));
}

DWORD WINAPI run(void*) {
    SetThreadDescription(GetCurrentThread(), L"vicious thread sampler");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    std::vector<uint8_t> stack(STACK_BYTES + 16);
    std::map<uintptr_t, std::string> names;
    Watched watched[3];
    watched[0].name = "update thread";
    watched[0].id = &UPDATE_THREAD;
    // The render thread apart: while the render phases run, and the rest of the
    // frame, when the recording threads wait for it.
    watched[1].name = "render thread";
    watched[2].name = "render thread outside the render phases";
    for (Watched* w : {&watched[1], &watched[2]}) {
        w->id = &RENDER_THREAD;
        w->by_ours = true;
        w->group = 1;
    }
    // The recording threads: one line for all of them, each function outside
    // the title counted once whoever in the title called it.
    Watched recorders[RECORDERS];
    for (size_t i = 0; i < RECORDERS; i++) {
        recorders[i].name = "recording thread";
        recorders[i].id = &RECORDER[i];
        recorders[i].by_ours = true;
        recorders[i].group = 2;
    }
    Watched own[OWN_NAMES.size()];
    own[0].name = "our submit thread";
    own[1].name = "our heap pass thread";
    for (size_t i = 0; i < OWN_NAMES.size(); i++) {
        own[i].id = &OWN[i];
        own[i].by_ours = true;
        own[i].group = 3 + i;
    }
    ULONGLONG own_at = 0;
    const bool with_recorders = RECORDERS_ON.load(std::memory_order_relaxed);
    // The title's other threads: the list asked again every second, the
    // update, render and recording threads left out of it.
    const bool with_workers = WORKERS_ON.load(std::memory_order_relaxed);
    std::vector<Watched> workers(WORKERS);
    for (size_t i = 0; i < WORKERS; i++) {
        workers[i].name = "title thread";
        workers[i].id = &WORKER[i];
        workers[i].group = 5;
        workers[i].ours_only = true;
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
        late_ticked();
        look(watched[0], stack);
        look(watched[PHASES_RUN.load(std::memory_order_relaxed) ? 1 : 2], stack);
        if (with_recorders) {
            for (Watched& w : recorders) look(w, stack);
            if (const ULONGLONG t = GetTickCount64(); t - own_at >= 5'000) {
                own_at = t;
                own_threads_find();
            }
            for (Watched& w : own) look(w, stack);
        }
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
                if (w.by_ours) {
                    our_line(w.name, w.our_counts, w.samples, names, 160);
                    our_sums(w.name, w.our_counts, w.samples, 60);
                    drawing_line(w.name, w.drawing, w.samples);
                }
                w.counts.clear();
                w.our_counts.clear();
                w.lighting.clear();
                w.drawing.clear();
                w.samples = 0;
                w.missed = 0;
            }
            if (with_recorders) {
                std::map<Place, uint32_t> all;
                uint64_t samples = 0, missed = 0, threads = 0;
                std::map<OurPlace, uint32_t> by_ours;
                std::map<uint32_t, uint32_t> lighting;
                std::map<DrawPlace, uint32_t> drawing;
                for (Watched& w : recorders) {
                    for (const auto& [p, n] : w.drawing) drawing[p] += n;
                    w.drawing.clear();
                    for (const auto& [p, n] : w.our_counts) by_ours[p] += n;
                    w.our_counts.clear();
                    for (const auto& [c, n] : w.lighting) lighting[c] += n;
                    w.lighting.clear();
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
                our_line("recording threads", by_ours, samples, names, 160);
                our_sums("recording threads", by_ours, samples, 90);
                drawing_line("recording threads", drawing, samples);
                {
                    std::vector<std::pair<uint32_t, uint32_t>> sorted;
                    uint64_t sum = 0;
                    for (const auto& [c, n] : lighting) {
                        sorted.push_back({n, c});
                        sum += n;
                    }
                    std::sort(sorted.rbegin(), sorted.rend());
                    std::string text = std::format("lighting by the call it is in: {} samples of {};", sum, samples);
                    for (size_t i = 0; i < std::min<size_t>(80, sorted.size()); i++)
                        text += std::format(" title+{} {:.2f} %;", hle::hex(sorted[i].second),
                                            100.0 * double(sorted[i].first) / double(std::max<uint64_t>(sum, 1)));
                    hle::log(Level::Info, TARGET, text);
                    for (size_t i = 0; i < std::min(LIGHTING_CALLS, sorted.size()); i++)
                        hle::log(Level::Info, TARGET,
                                 std::format("lighting under the call before title+{}: {} samples; most:",
                                             hle::hex(sorted[i].second), sorted[i].first) +
                                     late_text(LIGHTING_PLACES, sorted[i].second, sorted[i].first, LIGHTING_MOST, names));
                    LIGHTING_PLACES.clear();
                }
                for (Watched& w : own) {
                    our_line(w.name, w.our_counts, w.samples, names, 160);
                    our_sums(w.name, w.our_counts, w.samples, 60);
                    w.counts.clear();
                    w.our_counts.clear();
                    w.samples = 0;
                    w.missed = 0;
                }
            }
            if (with_workers) {
                std::map<Place, uint32_t> all;
                std::map<OurPlace, uint32_t> ours;
                uint64_t samples = 0, missed = 0, threads = 0;
                for (Watched& w : workers) {
                    if (w.samples > 0) threads++;
                    for (const auto& [p, n] : w.counts) all[p] += n;
                    for (const auto& [p, n] : w.our_counts) ours[p] += n;
                    w.our_counts.clear();
                    samples += w.samples;
                    missed += w.missed;
                    w.counts.clear();
                    w.samples = 0;
                    w.missed = 0;
                }
                line(std::format("the title's other threads ({}, {} at a look in turn, their samples added up)", threads,
                                 WORKERS_A_LOOK),
                     all, samples, missed, double(now - since) / 1000.0, names, 40);
                our_line("the title's other threads", ours, samples, names, 60);
            }
            late_lines(names);
            since = now;
        }
    }
}

// The long frames, looked at while they last (VICIOUS_FREEZE_LOOK=1).
double FREEZE_MS = 100.0;
constexpr double FREEZE_AGAIN_MS = 9.0;
constexpr size_t FREEZE_LOOKS = 8, FREEZE_REPORTS = 250;
// From this long on every thread is named, below it those that ran.
constexpr double FREEZE_ALL_MS = 150.0;

double clock_ms() {
    static const double each = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return 1000.0 / double(f.QuadPart);
    }();
    LARGE_INTEGER t{};
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) * each;
}

struct Frozen {
    DWORD id = 0;
    HANDLE thread = nullptr;
    std::string name;
    bool alive = false;
    // The processor cycles at the frame's start and at its end.
    ULONG64 first = 0, last = 0;
    std::vector<LatePlace> looks;
    // The cycles at the last look on the way, and those looks with their moments.
    ULONG64 way = 0;
    std::vector<std::pair<double, LatePlace>> on_way;
};

// The render, update and recording threads, looked at every 2 ms or so
// all through a frame: when, and where they stood.
struct Through {
    DWORD id = 0;
    HANDLE thread = nullptr;
    std::vector<std::pair<double, LatePlace>> looks;
};
// One frame in so many below the length is told of too, to compare with.
constexpr uint64_t USUAL_EACH = 40;

// What the process and the PC had used up by one moment.
struct Spent {
    uint64_t faults = 0, reads = 0, read_bytes = 0, process = 0, idle = 0, busy = 0;
};
uint64_t time_of(const FILETIME& t) { return uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime; }
Spent spent_now() {
    Spent s;
    const HANDLE me = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS m{};
    if (K32GetProcessMemoryInfo(me, &m, sizeof m)) s.faults = m.PageFaultCount;
    IO_COUNTERS io{};
    if (GetProcessIoCounters(me, &io)) s.reads = io.ReadOperationCount, s.read_bytes = io.ReadTransferCount;
    FILETIME a{}, b{}, kernel{}, user{};
    if (GetProcessTimes(me, &a, &b, &kernel, &user)) s.process = time_of(kernel) + time_of(user);
    // (The kernel's time holds the idle time.)
    if (GetSystemTimes(&a, &kernel, &user)) s.idle = time_of(a), s.busy = time_of(kernel) + time_of(user) - s.idle;
    return s;
}

// Every thread of the process but the lookers, their handles kept.
void frozen_find(std::vector<Frozen>& threads) {
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (all == INVALID_HANDLE_VALUE) return;
    for (Frozen& t : threads) t.alive = false;
    THREADENTRY32 e{};
    e.dwSize = sizeof e;
    const DWORD self = GetCurrentProcessId(), me = GetCurrentThreadId();
    for (BOOL more = Thread32First(all, &e); more; more = Thread32Next(all, &e)) {
        if (e.th32OwnerProcessID != self || e.th32ThreadID == me) continue;
        auto it = std::find_if(threads.begin(), threads.end(), [&](const Frozen& t) { return t.id == e.th32ThreadID; });
        if (it == threads.end()) {
            Frozen t;
            t.id = e.th32ThreadID;
            t.thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE,
                                  t.id);
            if (!t.thread) continue;
            threads.push_back(std::move(t));
            it = threads.end() - 1;
        }
        it->alive = true;
        PWSTR name = nullptr;
        if (it->name.empty() && SUCCEEDED(GetThreadDescription(it->thread, &name)) && name) {
            for (const wchar_t* c = name; *c; c++) it->name += *c < 128 ? char(*c) : '?';
            LocalFree(name);
        }
    }
    CloseHandle(all);
    std::erase_if(threads, [](const Frozen& t) {
        if (!t.alive) CloseHandle(t.thread);
        return !t.alive;
    });
}

// Where `thread` stands now.
std::optional<LatePlace> stands(HANDLE thread, std::vector<uint8_t>& stack) {
    // Nothing allocated, locked or logged from here to the resume.
    CONTEXT context{};
    context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    size_t copied = 0;
    if (SuspendThread(thread) == DWORD(-1)) return std::nullopt;
    const bool got = GetThreadContext(thread, &context) != 0;
    if (got) {
        MEMORY_BASIC_INFORMATION m{};
        if (VirtualQuery(reinterpret_cast<const void*>(context.Rsp), &m, sizeof m) == sizeof m &&
            m.State == MEM_COMMIT && !(m.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
            const uintptr_t end = reinterpret_cast<uintptr_t>(m.BaseAddress) + m.RegionSize;
            copied = std::min<size_t>(STACK_BYTES, end - context.Rsp);
            std::memcpy(stack.data(), reinterpret_cast<const void*>(context.Rsp), copied);
        }
    }
    ResumeThread(thread);
    if (!got) return std::nullopt;
    copied = only_true_steps(context, stack, copied);
    LatePlace p{};
    const bool title = in_title_code(context.Rip);
    const OurPlace by_ours = our_place_of(context.Rip, stack.data(), copied);
    for (size_t i = 0; i < by_ours.size() && !title; i++) p[1 + i] = by_ours[i];
    size_t n = 6;
    if (title) p[n++] = title_function(context.Rip);
    for (size_t o = 0; o + 8 <= copied && n < p.size(); o += 8) {
        uintptr_t v = 0;
        std::memcpy(&v, stack.data() + o, 8);
        if (!in_title_code(v)) continue;
        const uint32_t f = title_function(v);
        if (n == 6 || f != p[n - 1]) p[n++] = f;
    }
    return p;
}

void frozen_look(Frozen& t, std::vector<uint8_t>& stack) {
    if (const auto p = stands(t.thread, stack)) t.looks.push_back(*p);
}

// Small workers too, not just the big ones. Only who moved since last time is looked at: one that sleeps still stands
// where it stood. Big ones have their own look, skip.
void workers_look(std::vector<Frozen>& threads, const std::vector<Through>& big, std::vector<uint8_t>& stack) {
    for (Frozen& t : threads) {
        ULONG64 cycles = 0;
        if (t.on_way.size() >= 4096 || !QueryThreadCycleTime(t.thread, &cycles) || cycles == t.way) continue;
        t.way = cycles;
        if (std::any_of(big.begin(), big.end(), [&](const Through& b) { return b.id == t.id; })) continue;
        const double when = clock_ms();
        if (const auto p = stands(t.thread, stack)) t.on_way.push_back({when, *p});
    }
}
void through_look(std::vector<Through>& all, std::vector<uint8_t>& stack) {
    all.resize(2 + RECORDERS);
    for (size_t i = 0; i < 2 + RECORDERS; i++) {
        Through& t = all[i];
        const DWORD id = (i == 0 ? RENDER_THREAD : i == 1 ? UPDATE_THREAD : RECORDER[i - 2]).load(std::memory_order_relaxed);
        if (id == 0) continue;
        if (id != t.id) {
            if (t.thread) CloseHandle(t.thread);
            t.thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, id);
            t.id = id;
        }
        if (!t.thread || t.looks.size() >= 4096) continue;
        const double when = clock_ms();
        if (const auto p = stands(t.thread, stack)) t.looks.push_back({when, *p});
    }
}

std::string place_text(const LatePlace& p, std::map<uintptr_t, std::string>& names) {
    std::string text = "[";
    if (p[1]) text += outside_name(uintptr_t(p[1]), names);
    for (size_t k = 2; k < 6 && p[k]; k++) text += " < vicious.exe+" + hle::hex(p[k] - ours().base);
    text += " |";
    for (size_t k = 6; k < p.size() && p[k]; k++) text += " title+" + hle::hex(p[k]);
    return text + "]";
}

void frozen_say(std::vector<Frozen>& threads, const Spent& before, double ms,
                std::map<uintptr_t, std::string>& names) {
    const Spent now = spent_now();
    for (Frozen& t : threads) QueryThreadCycleTime(t.thread, &t.last);
    const double wall = std::max(ms, 1.0) * 10'000.0;
    hle::log(Level::Info, TARGET,
             std::format("a long frame (VICIOUS_FREEZE_LOOK): {:.0f} ms; in it {} page faults, {} file reads of {:.1f} MB, "
                         "{:.1f} threads' worth of processor time for the game, {:.1f} for everything else on the PC",
                         ms, now.faults - before.faults, now.reads - before.reads,
                         double(now.read_bytes - before.read_bytes) / 1048576.0,
                         double(now.process - before.process) / wall,
                         (double(now.busy - before.busy) - double(now.process - before.process)) / wall));
    // The threads that ran most first; those that ran the same cycles (none)
    // at the same places together.
    std::vector<Frozen*> sorted;
    for (Frozen& t : threads)
        if (!t.looks.empty()) sorted.push_back(&t);
    std::sort(sorted.begin(), sorted.end(),
              [](const Frozen* a, const Frozen* b) { return a->last - a->first > b->last - b->first; });
    std::map<std::string, size_t> still;
    for (const Frozen* t : sorted) {
        std::string text;
        for (size_t i = 0; i < t->looks.size(); i++) {
            const LatePlace& p = t->looks[i];
            if (i > 0 && p == t->looks[i - 1]) {
                text += " =";
                continue;
            }
            text += " " + place_text(p, names);
        }
        const double mega = double(t->last - t->first) / 1e6;
        const std::string who = t->id == UPDATE_THREAD.load(std::memory_order_relaxed)   ? "update thread"
                                : t->id == RENDER_THREAD.load(std::memory_order_relaxed) ? "render thread"
                                                                                         : t->name;
        if (mega < 1.0) {
            if (ms >= FREEZE_ALL_MS || who == "update thread" || who == "render thread" || who == "vicious submit")
                still[who + text]++;
            continue;
        }
        hle::log(Level::Info, TARGET,
                 std::format("  long frame, thread {} \"{}\": {:.1f} million cycles;{}", t->id, who, mega, text));
    }
    for (const auto& [text, n] : still)
        hle::log(Level::Info, TARGET, std::format("  long frame, {} that did not run: {}", n, text));
}

// The way back from the end of the frame [began, ended]: the update thread's
// last wait, the thread that ended it, that one's last wait before, and so on.
void frozen_way(const std::vector<Frozen>& threads, const std::vector<Through>& through, double began, double ended,
                std::map<uintptr_t, std::string>& names) {
    // Where the looks found a thread between two moments, the most first.
    const auto inside = [&](DWORD id, double from, double to) {
        if (to - from < 2.0) return;
        const auto say = [&](const std::vector<std::pair<double, LatePlace>>& looks) {
            std::map<LatePlace, uint32_t> at;
            uint32_t all = 0;
            for (const auto& [when, p] : looks)
                if (when >= from && when <= to) at[p]++, all++;
            std::vector<std::pair<uint32_t, LatePlace>> sorted;
            for (const auto& [p, n] : at) sorted.push_back({n, p});
            std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            std::string line;
            for (const auto& [n, p] : sorted) line += std::format(" {}x {}", n, place_text(p, names));
            hle::log(Level::Info, TARGET, std::format("  long frame, in it {} looks:{}", all, line));
        };
        for (const Through& t : through)
            if (t.id == id) return say(t.looks);
        for (const Frozen& t : threads)
            if (t.id == id && !t.on_way.empty()) return say(t.on_way);
    };
    const auto who = [&](DWORD id) -> std::string {
        if (id == UPDATE_THREAD.load(std::memory_order_relaxed)) return "update thread";
        if (id == RENDER_THREAD.load(std::memory_order_relaxed)) return "render thread";
        for (const Frozen& t : threads)
            if (t.id == id) return t.name.empty() ? std::to_string(id) : t.name;
        return std::to_string(id);
    };
    const auto text = [](const hle::waitchain::Places& p) {
        std::string s;
        uint32_t before = 0;
        for (const uintptr_t v : p) {
            const uint32_t f = v ? title_function(v) : 0;
            if (f && f != before) s += (s.empty() ? "title+" : " title+") + hle::hex(f);
            before = f;
        }
        return s;
    };
    DWORD thread = UPDATE_THREAD.load(std::memory_order_relaxed);
    double at = ended;
    for (size_t link = 1; link <= 24; link++) {
        const auto w = hle::waitchain::last_of(thread, began, at);
        if (!w) {
            hle::log(Level::Info, TARGET,
                     std::format("  long frame, way back {}: \"{}\" ran {:.1f} ms, from the frame's start on", link,
                                 who(thread), at - began));
            inside(thread, began, at);
            return;
        }
        hle::log(Level::Info, TARGET,
                 std::format("  long frame, way back {}: \"{}\" ran {:.1f} ms to {:.1f}, after {:.1f} ms asleep at [{}], "
                             "ended by \"{}\" at [{}]",
                             link, who(thread), at - w->ended, at - began, w->ended - w->began, text(w->at),
                             w->by ? who(w->by) : std::string("nobody known"), text(w->from)));
        inside(thread, w->ended, at);
        // (Ended by a timeout, the card or a thread of Windows: what the
        // thread did before it slept.)
        at = w->by && w->signalled < at ? w->signalled : w->began;
        if (w->by) thread = w->by;
        if (at <= began) return;
    }
}

DWORD WINAPI freeze_run(void*) {
    SetThreadDescription(GetCurrentThread(), L"vicious long frame look");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    std::vector<uint8_t> stack(STACK_BYTES + 16);
    std::map<uintptr_t, std::string> names;
    std::vector<Frozen> threads;
    uint64_t seen = 0;
    std::vector<Through> through;
    size_t looks = 0, reports = 0, usual = 0;
    double began = clock_ms(), looked = 0, found = 0;
    Spent before = spent_now();
    while (reports < FREEZE_REPORTS) {
        Sleep(2);
        const uint64_t ticks = UPDATE_TICKS.load(std::memory_order_relaxed);
        const double now = clock_ms();
        if (ticks != seen) {
            if (looks > 0) {
                frozen_say(threads, before, now - began, names);
                frozen_way(threads, through, began, now, names);
                for (Frozen& t : threads) t.looks.clear();
                looks = 0;
                reports++;
            } else if (ticks % USUAL_EACH == 0 && ticks == seen + 1 && now - began < FREEZE_MS && usual < FREEZE_REPORTS) {
                usual++;
                hle::log(Level::Info, TARGET, std::format("a usual frame (VICIOUS_FREEZE_LOOK): {:.0f} ms", now - began));
                frozen_way(threads, through, began, now, names);
            }
            for (Through& t : through) t.looks.clear();
            for (Frozen& t : threads) t.on_way.clear();
            seen = ticks;
            began = clock_ms();
            before = spent_now();
            // (Found between two frames: the list is there when one stands.)
            if (began - found >= 5'000.0) {
                found = began;
                frozen_find(threads);
            }
            for (Frozen& t : threads) QueryThreadCycleTime(t.thread, &t.first);
            continue;
        }
        if (ticks != 0) through_look(through, stack);
        // (only in the frame that will be told as a usual one: many looks)
        if (ticks != 0 && (ticks + 1) % USUAL_EACH == 0) workers_look(threads, through, stack);
        if (ticks == 0 || now - began < FREEZE_MS || looks >= FREEZE_LOOKS) continue;
        if (looks > 0 && now - looked < FREEZE_AGAIN_MS) continue;
        looked = now;
        looks++;
        for (Frozen& t : threads) frozen_look(t, stack);
    }
    for (Frozen& t : threads) CloseHandle(t.thread);
    for (Through& t : through)
        if (t.thread) CloseHandle(t.thread);
    return 0;
}

// The page faults of the whole program, by who took them and in what memory
// (VICIOUS_FAULT_LOOK=1): Windows keeps a list of them for a program that asks
// for its own; it is read a few hundred times a second and told every 20 s.
// New ground is soft, first foot sinks in. This one writes down whose foot, and on which ground.
DWORD WINAPI fault_run(void*) {
    SetThreadDescription(GetCurrentThread(), L"vicious fault look");
    std::vector<PSAPI_WS_WATCH_INFORMATION_EX> list(32 * 1024);
    std::map<uintptr_t, uint64_t> who, where;
    std::map<uintptr_t, std::string> names;
    uint64_t all = 0, lost = 0;
    double from = clock_ms() / 1000;
    for (;;) {
        Sleep(2);
        DWORD bytes = DWORD(list.size() * sizeof list[0]);
        if (K32GetWsChangesEx(GetCurrentProcess(), list.data(), &bytes)) {
            for (const auto& f : list) {
                if (!f.BasicInfo.FaultingPc) break;
                const uintptr_t pc = reinterpret_cast<uintptr_t>(f.BasicInfo.FaultingPc);
                DWORD64 image = 0;
                const PRUNTIME_FUNCTION fn = pc >> 47 ? nullptr : RtlLookupFunctionEntry(pc, &image, nullptr);
                who[pc >> 47 ? 1 : in_title_code(pc) ? TITLE.base + title_function(pc) : fn ? uintptr_t(image) + fn->BeginAddress : pc]++;
                if (all++ % 8) continue;
                MEMORY_BASIC_INFORMATION m{};
                const uintptr_t va = reinterpret_cast<uintptr_t>(f.BasicInfo.FaultingVa) & ~uintptr_t(0xFFF);
                if (VirtualQuery(reinterpret_cast<void*>(va), &m, sizeof m)) where[reinterpret_cast<uintptr_t>(m.AllocationBase)]++;
            }
        } else if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
            lost++;
        }
        const double now = clock_ms() / 1000;
        if (now - from < 20) continue;
        std::string text = std::format("page faults (VICIOUS_FAULT_LOOK): {:.0f} a second in the last {:.0f} s, {} lists too long to read; taken by:",
                                       double(all) / (now - from), now - from, lost);
        const auto most = [&](std::map<uintptr_t, uint64_t>& of, size_t n, auto name) {
            std::vector<std::pair<uint64_t, uintptr_t>> by;
            uint64_t sum = 0;
            for (const auto& [at, c] : of) by.push_back({c, at}), sum += c;
            std::sort(by.rbegin(), by.rend());
            for (size_t i = 0; i < std::min(n, by.size()); i++)
                text += std::format(" {} {:.1f} %;", name(by[i].second), 100.0 * double(by[i].first) / double(sum));
            of.clear();
        };
        most(who, 24, [&](uintptr_t at) { return at == 1 ? std::string("Windows itself") : outside_name(at, names); });
        text += " in memory of:";
        most(where, 12, [&](uintptr_t at) {
            MEMORY_BASIC_INFORMATION m{};
            if (!VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof m) || m.State == MEM_FREE) return hle::hex(at) + " (gone)";
            uint64_t len = 0;
            for (uintptr_t p = at; VirtualQuery(reinterpret_cast<void*>(p), &m, sizeof m) && reinterpret_cast<uintptr_t>(m.AllocationBase) == at; p += m.RegionSize) len += m.RegionSize;
            return std::format("{} ({} MB, {})", hle::hex(at), len >> 20, m.Type == MEM_MAPPED ? "a file's or shared" : m.Type == MEM_IMAGE ? "a program's" : "private");
        });
        hle::log(Level::Info, TARGET, text);
        all = lost = 0;
        from = now;
    }
}

bool asked(const char* name) {
    const auto v = hle::env_trimmed(name);
    return v && !v->empty() && *v != "0";
}

}  // namespace

void start(uintptr_t base, const std::vector<image::Section>& sections) {
    // Off unless asked for (VICIOUS_SIM_SAMPLES=1): each look stops the
    // threads it samples for a moment, so measuring runs only.
    const bool samples = asked("VICIOUS_SIM_SAMPLES"), freezes = asked("VICIOUS_FREEZE_LOOK"), faults = asked("VICIOUS_FAULT_LOOK");
    if (!samples) hle::log(Level::Info, TARGET, "update thread sampler: off (VICIOUS_SIM_SAMPLES=1 turns it on)");
    if (!samples && !freezes && !faults) return;
    TITLE.functions = image::functions(base, sections);
    if (TITLE.functions.text_end == 0) {
        hle::log(Level::Warn, TARGET, "update thread sampler: the title has no .text; not started");
        return;
    }
    TITLE.base = base;
    TITLE.text_lo = base + TITLE.functions.text_begin;
    TITLE.text_hi = base + TITLE.functions.text_end;
    if (freezes) {
        const auto v = hle::env_trimmed("VICIOUS_FREEZE_LOOK");
        if (const int ms = std::atoi(v->c_str()); ms >= 30) FREEZE_MS = double(std::min(ms, 5'000));
        hle::waitchain::start(TITLE.text_lo, TITLE.text_hi);
        RECORDERS_ON.store(true, std::memory_order_relaxed);
        const HANDLE thread = CreateThread(nullptr, 64 * 1024, &freeze_run, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
        hle::log(Level::Info, TARGET,
                 std::format("every thread looked at while a frame lasts more than {:.0f} ms (VICIOUS_FREEZE_LOOK) on={}",
                             FREEZE_MS, thread != nullptr));
    }
    if (faults) {
        const bool on = K32InitializeProcessForWsWatch(GetCurrentProcess()) != 0;
        const HANDLE thread = on ? CreateThread(nullptr, 64 * 1024, &fault_run, nullptr, 0, nullptr) : nullptr;
        if (thread) CloseHandle(thread);
        hle::log(Level::Info, TARGET, std::format("the page faults looked at (VICIOUS_FAULT_LOOK) on={}", thread != nullptr));
    }
    if (!samples) return;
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
                         TITLE.hz, TITLE.functions.all.size()));
}

void tick() {
    UPDATE_TICKS.fetch_add(1, std::memory_order_relaxed);
    const DWORD me = GetCurrentThreadId();
    if (UPDATE_THREAD.load(std::memory_order_relaxed) != me) UPDATE_THREAD.store(me, std::memory_order_relaxed);
}

void render_tick() {
    const DWORD me = GetCurrentThreadId();
    if (RENDER_THREAD.load(std::memory_order_relaxed) != me) RENDER_THREAD.store(me, std::memory_order_relaxed);
}

void render_phases(bool on) { PHASES_RUN.store(on, std::memory_order_relaxed); }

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
