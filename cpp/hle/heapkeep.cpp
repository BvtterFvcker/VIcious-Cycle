// VICIOUS_HEAPL_KEEP: heap L, the title's small-block CPU heap, left mapped.
//
// How the title runs it: heap L is one reservation of 64 KiB pages over a
// pool of physical pages taken once. A small allocation that lands on a page
// with nothing mapped maps one (title+0x2216940, under the heap's lock 0x71b63b8:
// a page off the title's free list, then XMemMapPhysicalPages of one page).
// Once a frame the main thread (title+0x23cf786, in the frame's kick) runs the
// release, title+0xb18ce0: every page of the listed regions whose counter word
// is back to 0x100 is cleared, its physical page goes back on the free list,
// and the addresses go out in one XMemMapPhysicalPagesScatter of up to 512.
// That is well over a thousand maps and as many unmaps a second, each a view
// swap here under xmem's table.
//
// What a page shows: the free list gives back whichever page is on top, so a
// page mapped again shows some other use's old bytes; the title never relies
// on them, nor touches a page it has released.
//
// Values (unset or 0: nothing here runs):
// - report: the frame's call of the release goes through `site`, which calls
//   it as before; the release's entry counts its other callers. Counted:
//   pages released at the site and elsewhere, heap-L maps, released pages
//   mapped again within 1 / 4 / 20 frames (and with the same physical page),
//   the time in XMemMapPhysicalPages by thread class, the most in a frame;
//   one fresh map in 16 has its bytes looked at.
// - verify: report, and the books of `1` kept as if it ran: pages released
//   at the site and not mapped again are what it would keep; past the
//   budget it would run the release (counted, the as-if set emptied).
// - 1: the release runs only once the listed regions reach
//   VICIOUS_HEAPL_KEEP_REGIONS (256, at most 480: the title lists 512 and
//   its adder checks no bound) or the empty pages reach VICIOUS_HEAPL_KEEP_MB
//   (64 MB); otherwise empty pages stay mapped and the allocator takes them
//   again with no map. Past the budget the title's whole release runs (it has
//   no partial form). The title's own fallback stays: a map that finds the
//   free list empty runs the release (counted).
//
// Memory: heap L's physical pages are committed sections, so an unmap gives
// the host nothing back; keeping a page keeps a view. What is bounded is the
// title's free list.
//
// Must be zero: the release entered from anywhere but the site, a heap-L map
// over an address a view still shows, site calls finding the free list
// empty, listed regions at 480 or more, kept empty pages over the budget
// after the site (1).
//
// The title's threads are sorted into classes for these lines at their
// common start routine (title+0x2215ea0) when this switch or VICIOUS_WC_KEEP is
// on; the GPU side keeps each thread's class.
#include "hle/heapkeep.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/runtime.h"
#include "hle/gpuside.h"

namespace vicious::hle::heapkeep {
namespace {

constexpr std::string_view kTarget = "heapkeep";

void info(const std::string& text) { log(Level::Info, kTarget, text); }
void warn(const std::string& text) { log(Level::Warn, kTarget, text); }

enum class Mode { Off, Report, Verify, Live };

std::atomic<uint8_t> g_mode{0};

Mode mode() {
    uint8_t m = g_mode.load(std::memory_order_relaxed);
    if (m == 0) {
        const auto v = env_trimmed("VICIOUS_HEAPL_KEEP");
        if (!v || v->empty() || *v == "0") m = 1;
        else if (*v == "report") m = 2;
        else if (*v == "verify") m = 3;
        else if (*v == "1") m = 4;
        else {
            warn("heap L keep: VICIOUS_HEAPL_KEEP=" + *v + " is none of report, verify and 1; off");
            m = 1;
        }
        g_mode.store(m, std::memory_order_relaxed);
    }
    switch (m) {
    case 2: return Mode::Report;
    case 3: return Mode::Verify;
    case 4: return Mode::Live;
    default: return Mode::Off;
    }
}

const char* mode_text() {
    switch (mode()) {
    case Mode::Report: return "report";
    case Mode::Verify: return "verify";
    case Mode::Live: return "1";
    default: return "0";
    }
}

constexpr size_t kPage = 64 << 10;

// The title's places as offsets in its image, and the bytes relied on there.
constexpr uintptr_t kKickSite = 0x23c'f777;
constexpr uint8_t kKickBytes[20] = {0x74, 0x12, 0x48, 0x8b, 0x0d, 0x40, 0x15, 0xe4, 0x07, 0x48,
                                    0x8b, 0x01, 0xff, 0x50, 0x38, 0xe8, 0x55, 0x95, 0x74, 0xfe};
// The frame kick's call of the release.
constexpr uintptr_t kKickCall = 0x23c'f786;
constexpr uint8_t kKickCallBytes[5] = {0xe8, 0x55, 0x95, 0x74, 0xfe};
// The release, as read: its lock, its list, its region layout, the 0x100 test.
constexpr uintptr_t kRelease = 0x0b1'8ce0;
constexpr uint8_t kReleaseBytes[189] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8d, 0x0d, 0xc2,
    0xd6, 0x69, 0x06, 0xe8, 0x45, 0xbe, 0x4e, 0xff, 0x8b, 0x05, 0x1f, 0xe7, 0x69, 0x06, 0x85, 0xc0, 0x75, 0x2a, 0xe8,
    0xb6, 0x00, 0x00, 0x00, 0xc7, 0x05, 0x0c, 0xe7, 0x69, 0x06, 0x00, 0x00, 0x00, 0x00, 0x48, 0x8d, 0x0d, 0x9d, 0xd6,
    0x69, 0x06, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0x5f, 0x5e, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0xe9, 0x81,
    0x4d, 0x28, 0x04, 0x31, 0xf6, 0x48, 0x8d, 0x3d, 0xe8, 0xd6, 0x69, 0x06, 0x31, 0xdb, 0x4c, 0x8b, 0x34, 0xdf, 0x49,
    0x8b, 0x4e, 0x18, 0x66, 0xf0, 0x81, 0x21, 0xff, 0x7f, 0x41, 0x8b, 0x4e, 0x08, 0x41, 0x0f, 0xaf, 0x4e, 0x0c, 0x85,
    0xc9, 0x74, 0x4e, 0x41, 0x89, 0xcf, 0x45, 0x31, 0xe4, 0x45, 0x31, 0xed, 0x49, 0x81, 0xc7, 0xff, 0xff, 0x00, 0x00,
    0x49, 0xc1, 0xef, 0x10, 0x49, 0x8b, 0x4e, 0x18, 0x66, 0xb8, 0x00, 0x01, 0x66, 0xf0, 0x42, 0x0f, 0xb1, 0x74, 0x69,
    0x02, 0x75, 0x13, 0x49, 0x8b, 0x0e, 0x4c, 0x01, 0xe1, 0xe8, 0xda, 0xdc, 0x6f, 0x01, 0x49, 0x8b, 0x46, 0x18, 0x66,
    0xf0, 0xff, 0x08, 0x49, 0xff, 0xc5, 0x49, 0x81, 0xc4, 0x00, 0x00, 0x01, 0x00, 0x4d, 0x39, 0xef, 0x75, 0xcc,
};
// Its prologue (seven pushes and the stack's room), the bytes the entry hook moves.
constexpr size_t kReleasePrologue = 15;
constexpr uintptr_t kLock = 0x71b'63b8;
constexpr uintptr_t kLockEnter = 0x000'4b40;
constexpr uintptr_t kLockLeave = 0x4d9'dab0;
constexpr uintptr_t kListed = 0x71b'6420;
constexpr uintptr_t kListedCount = 0x71b'7420;
constexpr uintptr_t kMappedBegin = 0x71b'63f0;
constexpr uintptr_t kMappedEnd = 0x71b'63f8;
// Physical pages left on the title's free list.
constexpr uintptr_t kFreePages = 0x71b'63d8;
// Heap L's reservation as the title asks for it.
constexpr uint32_t kHeapKind = 0x2040'2000;
constexpr uint64_t kHeapFlags = 0x21;
constexpr uint32_t kHeapProtect = 4;
// The title's region list holds 512; from this many listed, a must-be-zero.
constexpr size_t kListedDanger = 480;

std::atomic<uintptr_t> g_base{0};
// Heap L's reservation, zeros until seen.
std::atomic<uintptr_t> g_heap_lo{0}, g_heap_hi{0};
std::atomic<bool> g_installed{false};

// The thread is inside `site`'s call of the release.
thread_local bool t_in_site = false;

size_t number(const char* name, size_t fallback) {
    const auto v = env_trimmed(name);
    if (!v) return fallback;
    const auto n = parse_unsigned(*v);
    return n ? size_t(*n) : fallback;
}

size_t budget_pages() {
    static const size_t pages = std::clamp<size_t>(number("VICIOUS_HEAPL_KEEP_MB", 64), 1, size_t(1) << 16) *
                                (size_t(1) << 20) / kPage;
    return pages;
}

size_t regions_limit() {
    static const size_t limit = std::clamp<size_t>(number("VICIOUS_HEAPL_KEEP_REGIONS", 256), 1, kListedDanger);
    return limit;
}

// Counters, only ever growing (the lines take differences).
enum Counter : size_t {
    kSiteCalls,
    kSiteNs,
    kSitePages,
    kOtherPages,
    kMaps,
    kFirstMaps,
    kAgain1,
    kAgain4,
    kAgain20,
    kAgainLater,
    kAgainSame,
    kFallback,
    kOverMapped,
    kNoFree,
    kListedHigh,
    kOverBudget,
    kRuns,
    kRunPages,
    kStaleSampled,
    kStaleFound,
    kCounters,
};
std::atomic<uint64_t> g_c[kCounters]{};
void bump(Counter c, uint64_t n = 1) { g_c[c].fetch_add(n, std::memory_order_relaxed); }

// Levels: empty pages kept now and at most (1; as if, verify), listed regions
// at most, pages mapped now, free pages now and least.
std::atomic<uint64_t> g_kept_now{0}, g_kept_max{0}, g_listed_max{0}, g_held_now{0}, g_free_now{0},
    g_free_min{UINT64_MAX};

void raise_to(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (was < v && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {}
}
void lower_to(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (was > v && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {}
}

// The thread classes the GPU side sorts threads into.
constexpr std::array<const char*, 7> kClasses = {"main", "render", "recording", "submit",
                                                 "job",  "other title", "unsorted"};

// Per class, nanoseconds within the frame now, the most in one frame and the
// frames at 4 ms or more, since the last take and since the start.
// Approximate where threads of one class add at the change of frame.
struct ClassFrames {
    std::atomic<uint64_t> now[7]{}, frame[7]{}, most[7]{}, over[7]{}, most_all[7]{}, over_all[7]{};

    void add(size_t c, uint64_t ns) {
        c = std::min<size_t>(c, 6);
        const uint64_t f = gpu::frame();
        if (frame[c].exchange(f, std::memory_order_relaxed) != f) {
            const uint64_t done = now[c].exchange(ns, std::memory_order_relaxed);
            raise_to(most[c], done);
            raise_to(most_all[c], done);
            if (done >= 4'000'000) {
                over[c].fetch_add(1, std::memory_order_relaxed);
                over_all[c].fetch_add(1, std::memory_order_relaxed);
            }
        } else {
            now[c].fetch_add(ns, std::memory_order_relaxed);
        }
    }

    std::pair<double, uint64_t> take(size_t c, bool all) {
        if (all) return {double(most_all[c].load(std::memory_order_relaxed)) / 1e6, over_all[c].load(std::memory_order_relaxed)};
        return {double(most[c].exchange(0, std::memory_order_relaxed)) / 1e6, over[c].exchange(0, std::memory_order_relaxed)};
    }
};

// Per class: heap-L map calls, pages, ns; heap-L unmaps likewise; other
// calls likewise (each run of a scattered mapping is a call).
std::atomic<uint64_t> g_vm[7][9]{};
ClassFrames g_vm_frames;

// One heap-L address: the page last mapped there, the frame it was released
// in (UINT64_MAX while mapped), whether at the site, and the as-if set it
// counts in (verify).
struct Va {
    uintptr_t page = 0;
    uint64_t released = UINT64_MAX;
    bool site = false;
    uint32_t generation = 0;
};

struct Book {
    std::unordered_map<uintptr_t, Va> vas;
    uint32_t generation = 0;
    uint64_t as_if = 0;
};

std::mutex g_book_lock;
std::optional<Book> g_book;

template <class F>
auto with_book(F&& f) {
    std::lock_guard guard(g_book_lock);
    if (!g_book) g_book.emplace();
    return f(*g_book);
}

bool in_heap(uintptr_t at) {
    const uintptr_t lo = g_heap_lo.load(std::memory_order_relaxed);
    return lo != 0 && lo <= at && at < g_heap_hi.load(std::memory_order_relaxed);
}

// ---- the title's threads, sorted at their start routine ----

// Every frame thread of the title starts here with a block whose first word
// is the entry it calls next.
constexpr uintptr_t kTrampoline = 0x221'5ea0;
// push rsi; sub rsp, 0x20 (the loader's TLS rewrite starts after them).
constexpr uint8_t kTrampolinePrologue[5] = {0x56, 0x48, 0x83, 0xec, 0x20};
// Entries and their thread's class: render, recording, submit, job worker.
constexpr std::pair<uintptr_t, size_t> kThreadEntries[4] = {
    {0x23c'efb0, 1}, {0x43c'4140, 2}, {0x248'1e90, 3}, {0x221'c1f0, 4}};
std::atomic<uint64_t> g_sorted[7]{};
std::atomic<uintptr_t> g_base_for_threads{0};

// On the new thread, at the start routine's entry: the class from the
// block's first word, which the routine itself reads next. Nothing else is
// read; a null block is left alone.
void trampoline_entered(vicious_loader_regs_t* regs) {
    const uintptr_t block = uintptr_t(regs->rcx);
    if (block == 0) return;
    const uintptr_t entry = *reinterpret_cast<const volatile uintptr_t*>(block);
    const uintptr_t rva = entry - g_base_for_threads.load(std::memory_order_relaxed);
    size_t c = 5;
    for (const auto& [at, klass] : kThreadEntries)
        if (at == rva) c = klass;
    vicious_gpu_wcdemand_set_thread_class(c);
    g_sorted[c].fetch_add(1, std::memory_order_relaxed);
}

// At the title's first reservation, its start-up: the start routine's first
// five bytes are rewritten while no thread starts through them.
void sort_threads(uintptr_t base) {
    g_base_for_threads.store(base, std::memory_order_relaxed);
    vicious_loader_error_t error{};
    if (vicious_loader_hook_entry(base + kTrampoline, kTrampolinePrologue, sizeof kTrampolinePrologue,
                                  reinterpret_cast<uintptr_t>(&trampoline_entered), &error) == 0)
        info("keep lines: the title's threads sorted at their trampoline (title+0x2215ea0)");
    else
        warn("keep lines: the trampoline not hooked; title threads read \"unsorted\" error=" +
             loader_error_text(error.text, std::min(error.len, sizeof error.text), error.os_error));
}

// ---- the site ----

uintptr_t at(uintptr_t offset) { return g_base.load(std::memory_order_relaxed) + offset; }

size_t held() {
    const uintptr_t end = *reinterpret_cast<const volatile uintptr_t*>(at(kMappedEnd));
    const uintptr_t begin = *reinterpret_cast<const volatile uintptr_t*>(at(kMappedBegin));
    return (end > begin ? end - begin : 0) / 8;
}

struct Counted {
    size_t listed;
    uint64_t empty;
    size_t held;
};

// Under the title's heap lock, taken and left with its own routines as the
// release does: regions listed, their empty pages (counter word 0x100), pages
// mapped.
Counted count() {
    using Lock = void (*)(uintptr_t);
    const auto enter = reinterpret_cast<Lock>(at(kLockEnter));
    const auto leave = reinterpret_cast<Lock>(at(kLockLeave));
    enter(at(kLock));
    const size_t listed = *reinterpret_cast<const volatile uint32_t*>(at(kListedCount));
    const size_t h = held();
    uint64_t empty = 0;
    for (size_t i = 0; i < std::min<size_t>(listed, 512); ++i) {
        const auto* region = reinterpret_cast<const uint8_t*>(
            reinterpret_cast<const volatile uintptr_t*>(at(kListed))[i]);
        if (!region) continue;
        uint32_t a = 0, b = 0;
        std::memcpy(&a, region + 8, 4);
        std::memcpy(&b, region + 0xc, 4);
        const uint64_t bytes = uint64_t(a) * uint64_t(b);
        const size_t pages = size_t((bytes + kPage - 1) / kPage);
        const volatile uint16_t* words = nullptr;
        std::memcpy(&words, region + 0x18, sizeof words);
        if (!words) continue;
        for (size_t p = 0; p < pages; ++p)
            if (words[1 + p] == 0x100) ++empty;
    }
    leave(at(kLock));
    return {listed, empty, h};
}

// In place of the frame kick's call of the release: the main thread, once a
// frame, no arguments and no result.
void site() {
    using Release = void (*)();
    const auto started = std::chrono::steady_clock::now();
    // The main thread: sorted here.
    vicious_gpu_wcdemand_set_thread_class(0);
    const Mode m = mode();
    // The free list's count, read without its lock: a figure.
    const uint64_t free = *reinterpret_cast<const volatile uintptr_t*>(at(kFreePages));
    g_free_now.store(free, std::memory_order_relaxed);
    lower_to(g_free_min, free);
    if (free == 0) bump(kNoFree);
    bump(kSiteCalls);
    bool run = true;
    uint64_t empty = 0;
    if (m == Mode::Live) {
        const Counted c = count();
        empty = c.empty;
        g_held_now.store(c.held, std::memory_order_relaxed);
        raise_to(g_listed_max, c.listed);
        g_kept_now.store(empty, std::memory_order_relaxed);
        raise_to(g_kept_max, empty);
        if (c.listed >= kListedDanger) bump(kListedHigh);
        run = c.listed >= regions_limit() || empty >= budget_pages();
    } else if (m == Mode::Verify) {
        with_book([](Book& book) {
            g_kept_now.store(book.as_if, std::memory_order_relaxed);
            raise_to(g_kept_max, book.as_if);
            if (book.as_if >= budget_pages()) {
                // 1 would run the release now: what it kept goes.
                bump(kRuns);
                bump(kRunPages, book.as_if);
                book.generation += 1;
                book.as_if = 0;
            }
            return 0;
        });
    }
    if (run) {
        const size_t before = held();
        t_in_site = true;
        reinterpret_cast<Release>(at(kRelease))();
        t_in_site = false;
        const size_t after = held();
        g_held_now.store(after, std::memory_order_relaxed);
        if (m == Mode::Live) {
            bump(kRuns);
            bump(kRunPages, before > after ? before - after : 0);
            g_kept_now.store(0, std::memory_order_relaxed);
        }
    } else if (empty > budget_pages()) {
        bump(kOverBudget);
    }
    bump(kSiteNs, uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                               std::chrono::steady_clock::now() - started)
                               .count()));
}

// The release's entry: a caller other than the site.
void release_entered(vicious_loader_regs_t*) {
    if (!t_in_site) bump(kFallback);
}

// Puts `site` in place of the frame kick's call and counts the release's
// other callers. The title's main thread is making its heaps: the frame loop
// and the release run later.
void install(uintptr_t base) {
    if (g_installed.exchange(true, std::memory_order_relaxed)) return;
    const auto* image = reinterpret_cast<const uint8_t*>(base);
    if (std::memcmp(image + kKickSite, kKickBytes, sizeof kKickBytes) != 0 ||
        std::memcmp(image + kRelease, kReleaseBytes, sizeof kReleaseBytes) != 0) {
        warn(std::string("heap L keep (VICIOUS_HEAPL_KEEP=") + mode_text() +
             "): the bytes at 0x1423cf777 or of the release 0x140b18ce0 differ (another build?); only the mapping "
             "calls are counted");
        return;
    }
    g_base.store(base, std::memory_order_relaxed);
    uintptr_t value = 0;
    const int32_t code = vicious_loader_call_site(base + kKickCall, kKickCallBytes, reinterpret_cast<uintptr_t>(&site), &value);
    if (code != 0) {
        g_base.store(0, std::memory_order_relaxed);
        warn("heap L keep: the call at 0x1423cf786 not replaced; only the mapping calls are counted error=" +
             detour_error_text(code, value));
        return;
    }
    vicious_loader_error_t error{};
    if (vicious_loader_hook_entry(base + kRelease, kReleaseBytes, kReleasePrologue,
                                  reinterpret_cast<uintptr_t>(&release_entered), &error) != 0)
        warn("heap L keep: the release's entry not hooked; its other callers are not counted error=" +
             loader_error_text(error.text, std::min(error.len, sizeof error.text), error.os_error));
    std::string what;
    switch (mode()) {
    case Mode::Live:
        what = "the per-frame release runs only at " + std::to_string(regions_limit()) + " listed regions or " +
               std::to_string(budget_pages()) + " empty pages (" + std::to_string(budget_pages() * kPage >> 20) +
               " MB); else empty pages stay mapped";
        break;
    case Mode::Verify:
        what = "the release runs as before; the keep's books run as if live (budget " + std::to_string(budget_pages()) +
               " pages, " + std::to_string(budget_pages() * kPage >> 20) + " MB)";
        break;
    default: what = "the release runs as before through our routine; counted"; break;
    }
    info(std::string("heap L keep (VICIOUS_HEAPL_KEEP=") + mode_text() + "): " + what);
}

// ---- the lines ----

struct Snap {
    uint64_t c[kCounters]{};
    uint64_t vm[7][9]{};
    uint64_t frame = 0;

    static Snap now() {
        Snap s;
        for (size_t i = 0; i < kCounters; ++i) s.c[i] = g_c[i].load(std::memory_order_relaxed);
        for (size_t k = 0; k < 7; ++k)
            for (size_t f = 0; f < 9; ++f) s.vm[k][f] = g_vm[k][f].load(std::memory_order_relaxed);
        s.frame = gpu::frame();
        return s;
    }
};

uint64_t less(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

std::string line(const char* label, const Snap& since, bool all) {
    const Snap now = Snap::now();
    const double frames = double(std::max<uint64_t>(less(now.frame, since.frame), 1));
    auto d = [&](Counter i) { return less(now.c[i], since.c[i]); };
    const double calls = double(std::max<uint64_t>(d(kSiteCalls), 1));
    // Not waited for: at exit a thread ended holding it would hang the line.
    std::string pending = "?", pending_old = "?";
    if (g_book_lock.try_lock()) {
        if (g_book) {
            const uint64_t f = gpu::frame();
            uint64_t p = 0, o = 0;
            for (const auto& [_, v] : g_book->vas) {
                if (v.released == UINT64_MAX) continue;
                ++p;
                if (less(f, v.released) > 20) ++o;
            }
            pending = std::to_string(p);
            pending_old = std::to_string(o);
        }
        g_book_lock.unlock();
    }
    const uint64_t again = d(kAgain1) + d(kAgain4) + d(kAgain20) + d(kAgainLater);
    std::string by;
    for (size_t k = 0; k < kClasses.size(); ++k) {
        auto v = [&](size_t f) { return double(less(now.vm[k][f], since.vm[k][f])); };
        const auto [most, over] = g_vm_frames.take(k, all);
        if (v(0) + v(3) + v(6) == 0.0) continue;
        if (!by.empty()) by += "; ";
        by += std::string(kClasses[k]) + " heap-L map " + fixed(v(0) / frames, 1) + "/" + fixed(v(2) / frames / 1e6, 3) +
              " ms, heap-L unmap " + fixed(v(3) / frames, 1) + " (" + fixed(v(4) / frames, 1) + " pages)/" +
              fixed(v(5) / frames / 1e6, 3) + " ms, other " + fixed(v(6) / frames, 1) + " (" + fixed(v(7) / frames, 1) +
              " pages)/" + fixed(v(8) / frames / 1e6, 3) + " ms, most " + fixed(most, 2) + " ms in a frame, " +
              std::to_string(over) + " frames >= 4 ms";
    }
    const uint64_t free_min = g_free_min.load(std::memory_order_relaxed);
    std::string part;
    switch (mode()) {
    case Mode::Live:
        part = "kept: empty pages " + std::to_string(g_kept_now.load(std::memory_order_relaxed)) + " (most " +
               std::to_string(g_kept_max.load(std::memory_order_relaxed)) + ", budget " + std::to_string(budget_pages()) +
               " = " + std::to_string(budget_pages() * kPage >> 20) + " MB), listed regions most " +
               std::to_string(g_listed_max.load(std::memory_order_relaxed)) + " (limit " +
               std::to_string(regions_limit()) + "), releases run " + std::to_string(d(kRuns)) + " (" +
               std::to_string(d(kRunPages)) + " pages unmapped)";
        break;
    case Mode::Verify:
        part = "as if 1: kept " + std::to_string(g_kept_now.load(std::memory_order_relaxed)) + " pages (most " +
               std::to_string(g_kept_max.load(std::memory_order_relaxed)) + ", budget " + std::to_string(budget_pages()) +
               "), releases it would run " + std::to_string(d(kRuns)) + " (" + std::to_string(d(kRunPages)) + " pages)";
        break;
    default: part = "nothing changed"; break;
    }
    const char* state = g_base.load(std::memory_order_relaxed) != 0     ? "in place"
                        : g_heap_lo.load(std::memory_order_relaxed) == 0 ? "heap L not seen yet"
                                                                         : "NOT in place";
    std::string sorted;
    for (size_t k = 0; k < 6; ++k) {
        if (k) sorted += ", ";
        sorted += std::string(kClasses[k]) + " " + std::to_string(g_sorted[k].load(std::memory_order_relaxed));
    }
    return std::string("heap L keep (VICIOUS_HEAPL_KEEP=") + mode_text() + ") " + label + ": " + fixed(frames, 0) +
           " frames, site " + std::to_string(d(kSiteCalls)) + " (" + state + "; " +
           fixed(double(d(kSiteNs)) / calls / 1e6, 3) + " ms a call, main thread); a frame: released at the site " +
           fixed(double(d(kSitePages)) / frames, 1) + " pages, elsewhere " + fixed(double(d(kOtherPages)) / frames, 1) +
           ", heap-L maps " + fixed(double(d(kMaps)) / frames, 1) + " (first maps " + std::to_string(d(kFirstMaps)) +
           "); released then mapped again within 1 / 4 / 20 / later frames: " + std::to_string(d(kAgain1)) + " / " +
           std::to_string(d(kAgain4)) + " / " + std::to_string(d(kAgain20)) + " / " + std::to_string(d(kAgainLater)) +
           " (same physical page " + fixed(again > 0 ? double(d(kAgainSame)) * 100.0 / double(again) : 0.0, 0) +
           " %), not mapped again yet " + pending + " (" + pending_old +
           " of them over 20 frames); calls by thread (a frame: calls/ms): " + (by.empty() ? "none" : by) +
           "; heap L: pages mapped " + std::to_string(g_held_now.load(std::memory_order_relaxed)) + ", free pages " +
           std::to_string(g_free_now.load(std::memory_order_relaxed)) + " (least " +
           std::to_string(free_min == UINT64_MAX ? 0 : free_min) + "); " + part + "; old bytes at a fresh map: " +
           std::to_string(d(kStaleFound)) + " of " + std::to_string(d(kStaleSampled)) +
           " looked at; must be zero: release outside the site " + std::to_string(d(kFallback)) +
           ", heap-L map over a shown page " + std::to_string(d(kOverMapped)) + ", site calls with no free page " +
           std::to_string(d(kNoFree)) + ", listed regions >= " + std::to_string(kListedDanger) + " " +
           std::to_string(d(kListedHigh)) + ", kept over the budget after the site " + std::to_string(d(kOverBudget)) +
           "; threads sorted at the trampoline: " + sorted;
}

void at_exit_line() { info(line("at exit (whole run)", Snap{}, true)); }

// The 5 s line and the line at exit, started once.
void lines() {
    static std::once_flag once;
    std::call_once(once, [] {
        info(std::string("heap L keep (VICIOUS_HEAPL_KEEP=") + mode_text() + "): budget " +
             std::to_string(budget_pages() * kPage >> 20) + " MB, regions " + std::to_string(regions_limit()) +
             "; a line every 5 s and at exit");
        std::thread([] {
            SetThreadDescription(GetCurrentThread(), L"vicious-heapl-keep");
            Snap since = Snap::now();
            for (;;) {
                Sleep(5000);
                info(line("5 s", since, false));
                since = Snap::now();
            }
        }).detach();
        std::atexit(at_exit_line);
    });
}

}  // namespace

bool on() { return mode() != Mode::Off; }

void reserved(uintptr_t at_, size_t size, uint32_t kind, uint64_t flags, uint32_t protect) {
    static std::atomic<bool> told{false};
    if (!told.load(std::memory_order_relaxed)) {
        if (const auto base = main_image()) {
            // The thread classes of the keep lines.
            vicious_gpu_wcdemand_title_image(*base);
            told.store(true, std::memory_order_relaxed);
            // Either keep switch: the title's threads sorted at their start.
            const auto wc = env_trimmed("VICIOUS_WC_KEEP");
            if (on() || (wc && !wc->empty() && *wc != "0")) sort_threads(*base);
        }
    }
    if (!on()) return;
    lines();
    if (kind != kHeapKind || flags != kHeapFlags || protect != kHeapProtect || g_heap_lo.load(std::memory_order_relaxed) != 0)
        return;
    g_heap_hi.store(at_ + size, std::memory_order_relaxed);
    g_heap_lo.store(at_, std::memory_order_relaxed);
    info("heap L keep: heap L's reservation seen at=" + hex(at_) + " size=" + std::to_string(size));
    if (const auto base = main_image()) install(*base);
}

Timed::Timed(uintptr_t base, size_t n, bool unmap) {
    if (!on()) return;
    active_ = true;
    kind_ = in_heap(base) ? (unmap ? 1 : 0) : 2;
    pages_ = n;
    started_ = std::chrono::steady_clock::now();
}

Timed::~Timed() {
    if (!active_) return;
    const uint64_t ns = uint64_t(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started_).count());
    const size_t k = std::min<size_t>(vicious_gpu_wcdemand_thread_class(), 6);
    g_vm[k][kind_ * 3].fetch_add(1, std::memory_order_relaxed);
    g_vm[k][kind_ * 3 + 1].fetch_add(pages_, std::memory_order_relaxed);
    g_vm[k][kind_ * 3 + 2].fetch_add(ns, std::memory_order_relaxed);
    g_vm_frames.add(k, ns);
}

void change(uintptr_t base, size_t n, const uintptr_t* pages, bool shown) {
    if (!in_heap(base) || n == 0) return;
    const uint64_t frame = gpu::frame();
    const bool verify = mode() == Mode::Verify;
    const bool in_site = t_in_site;
    with_book([&](Book& book) {
        for (size_t k = 0; k < n; ++k) {
            const uintptr_t va = base + k * kPage;
            if (!pages) {
                const uint32_t generation = book.generation;
                Va& e = book.vas.try_emplace(va).first->second;
                if (e.released != UINT64_MAX) continue;
                e.released = frame;
                e.site = in_site;
                e.generation = generation;
                if (in_site) {
                    bump(kSitePages);
                    if (verify) book.as_if += 1;
                } else {
                    bump(kOtherPages);
                }
                continue;
            }
            const uintptr_t page = pages[k];
            bump(kMaps);
            if (k == 0 && shown) bump(kOverMapped);
            const uint32_t generation = book.generation;
            const auto found = book.vas.find(va);
            if (found == book.vas.end()) {
                bump(kFirstMaps);
                book.vas.emplace(va, Va{page, UINT64_MAX, false, 0});
                continue;
            }
            Va& e = found->second;
            if (e.released == UINT64_MAX) {
                e.page = page;
                continue;
            }
            const uint64_t after = less(frame, e.released);
            bump(after <= 1 ? kAgain1 : after <= 4 ? kAgain4 : after <= 20 ? kAgain20 : kAgainLater);
            if (e.page == page) bump(kAgainSame);
            const bool counted = verify && e.site && e.generation == generation;
            e.released = UINT64_MAX;
            e.page = page;
            if (counted && book.as_if > 0) book.as_if -= 1;
        }
        return 0;
    });
}

void mapped(uintptr_t base, size_t n) {
    static std::atomic<uint64_t> seen{0};
    if (!in_heap(base) || n == 0 || seen.fetch_add(1, std::memory_order_relaxed) % 16 != 0) return;
    // The page just mapped and committed; the title has not been given it yet.
    const auto* words = reinterpret_cast<const uint64_t*>(base);
    bump(kStaleSampled);
    for (size_t i = 0; i < kPage / 8; ++i) {
        if (words[i] != 0) {
            bump(kStaleFound);
            break;
        }
    }
}

}  // namespace vicious::hle::heapkeep
