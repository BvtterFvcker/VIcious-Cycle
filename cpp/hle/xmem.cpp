// xmem.dll: console memory, served from host memory. The GPU side works
// from CPU addresses (unified memory), so memory types and bandwidth classes
// change nothing here; what limits addresses (alignment, 2 MiB pages, the
// address bits a title may use) is kept.
//
// Physical pages: on the console, 64 KiB frames a title maps into its own
// reservations, at more than one address if it likes. Here each allocation is
// a pagefile-backed section, a page is a 64 KiB slice of it, and a mapping is
// a view of consecutive slices put in place of a host placeholder.
#include <windows.h>

#include <psapi.h>

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "bridge/loader.h"
#include "core/calltimes.h"
#include "core/commit.h"
#include "hle/common.h"
#include "hle/registry.h"
#include "hle/runtime.h"
#include "hle/gpuside.h"

// The call times (VICIOUS_CALL_TIMES) of the exports below.
namespace ct = vicious::core::calltimes;

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "xmem";

void warn(const std::string& text) { log(Level::Warn, kTarget, text); }
bool debugging() { return enabled(Level::Debug, kTarget); }
void debug(const std::string& text) { log(Level::Debug, kTarget, text); }

constexpr size_t kMiB = size_t(1) << 20;

// Standard memory the title has handed to the system.
std::atomic<size_t> g_transferred{0};

// The console's additions to the host's flags.
// 2 MiB pages; the host reads this bit as large pages, which need a privilege.
constexpr uint32_t kPages2M = 0x2000'0000;
// With kPages2M: 64 KiB pages; the host reads it as AWE memory.
constexpr uint32_t kPages64KBit = 0x40'0000;
constexpr uint32_t kPages64K = kPages2M | kPages64KBit;
// The host's protection constants and PAGE_GUARD; above them the console
// adds GPU access bits, and write-combining and uncached go too (our GPU
// side reads this memory through the CPU).
constexpr uint32_t kHostProtection = 0x1ff;
// XMem flags of memory both processors reach: all of ours.
constexpr uint64_t kGraphics = 3;
// XMem flag bit of 32-bit graphics memory.
constexpr uint64_t kAddress32 = 4;
constexpr uint32_t kMemWriteWatch = 0x20'0000;
constexpr uint32_t kMemCoalescePlaceholders = 0x1;
constexpr uint32_t kMemPreservePlaceholder = 0x2;
constexpr uint32_t kMemReplacePlaceholder = 0x4000;
constexpr uint32_t kMemReservePlaceholder = 0x4'0000;

// The host's functions newer than the SDK floor, by their own types.
struct AddressRequirements {
    void* lowest;
    void* highest;
    size_t alignment;
};
struct ExtendedParameter {
    uint64_t type;  // the low 8 bits: 1, address requirements
    void* pointer;
};
using VirtualAlloc2Fn = void*(WINAPI*)(HANDLE, void*, size_t, ULONG, ULONG, ExtendedParameter*, ULONG);
using MapViewOfFile3Fn = void*(WINAPI*)(HANDLE, HANDLE, void*, ULONG64, size_t, ULONG, ULONG, ExtendedParameter*,
                                        ULONG);
using UnmapViewOfFile2Fn = BOOL(WINAPI*)(HANDLE, void*, ULONG);

VirtualAlloc2Fn virtual_alloc2() {
    static const auto f = host<VirtualAlloc2Fn>("kernelbase.dll", "VirtualAlloc2");
    return f;
}
MapViewOfFile3Fn map_view_of_file3() {
    static const auto f = host<MapViewOfFile3Fn>("kernelbase.dll", "MapViewOfFile3");
    return f;
}
UnmapViewOfFile2Fn unmap_view_of_file2() {
    static const auto f = host<UnmapViewOfFile2Fn>("kernelbase.dll", "UnmapViewOfFile2");
    return f;
}

}  // namespace

// The addresses XMem `flags` allow, first and last: the low 4 GiB for 32-bit
// memory; else from 4 GiB (kept for 32-bit requests, which the title's big
// pools would otherwise crowd out) up to 46 down to 40 bits from the field
// at bit 12, or 40 bits without one: the console keeps title memory there,
// and its ray-tracing structures must be (the title's BVH builder refuses one
// above; the title asks for its GPU heap with no field). Decision 0001.
std::pair<uintptr_t, uintptr_t> xmem_address_range(uint64_t flags) {
    if (flags & kAddress32) return {0, uintptr_t(UINT32_MAX)};
    const uint64_t field = flags >> 12 & 7;
    const unsigned bits = field == 0 ? 40 : unsigned(47 - field);
    return {uintptr_t(1) << 32, (uintptr_t(1) << bits) - 1};
}

namespace {

// ---- physical pages: their sections, places and views ----

constexpr size_t kPage = 64 << 10;
// Page numbers count 4 KiB frames, so a 64 KiB page's is a multiple of 16:
// the title keeps them as 21-bit `number >> 4` and rebuilds them with `<< 4`.
constexpr size_t kFrames = kPage >> 12;
// The most a view grows to by joining its neighbours.
constexpr size_t kViewMost = 64 * kPage;

// The count of pages the title asks for its alias pool, 0 when not known.
std::atomic<size_t> g_alias_pool_pages{0};
// Pages of the pool committed for an access of title memory there.
std::atomic<uint64_t> g_alias_pool_touched{0};

// A section: its handle, which of its pages are committed (a bit each; all of
// them from the start in a section committed whole, and once committed through
// any view a page is committed for all), its bytes, which of its places hold
// a page and where the search for a free one starts, and whether it is the
// alias pool's (whose views stay uncommitted).
struct Section {
    HANDLE handle;
    std::unique_ptr<std::atomic<uint64_t>[]> committed;
    size_t size;
    std::mutex places_lock;
    std::vector<uint64_t> taken;
    size_t next = 0;
    bool pool;
    // Committed whole at its making (the GPU side can open it as a heap).
    bool whole;
    // A number no other section has had (its address is no name: one let go
    // and another made may share it).
    uint64_t serial;

    Section(HANDLE h, size_t bytes, bool is_whole, bool is_pool)
        : handle(h), size(bytes), pool(is_pool), whole(is_whole), serial(next_serial()) {
        const size_t words = (bytes / kPage + 63) / 64;
        committed = std::make_unique<std::atomic<uint64_t>[]>(words);
        for (size_t i = 0; i < words; ++i) committed[i].store(is_whole ? UINT64_MAX : 0, std::memory_order_relaxed);
    }
    static uint64_t next_serial() {
        static std::atomic<uint64_t> next{1};
        return next.fetch_add(1, std::memory_order_relaxed);
    }
    ~Section() { CloseHandle(handle); }
    Section(const Section&) = delete;
    Section& operator=(const Section&) = delete;

    // A place for a page: `wanted` if it is in the section and free, else the
    // first free one. There is one for every page of the allocation, and none
    // is given back.
    size_t take(std::optional<size_t> wanted) {
        const size_t n = size / kPage;
        std::lock_guard guard(places_lock);
        if (taken.empty()) taken.assign((n + 63) / 64, 0);
        auto free = [&](size_t i) { return (taken[i / 64] >> (i % 64) & 1) == 0; };
        size_t at;
        if (wanted && *wanted < n && free(*wanted)) {
            at = *wanted;
        } else {
            while (next < n && !free(next)) ++next;
            at = std::min(next, n > 0 ? n - 1 : 0);
        }
        taken[at / 64] |= uint64_t(1) << (at % 64);
        return at;
    }
};

// A page's place, or what a view starts with: a section and a place in it.
struct Slice {
    std::shared_ptr<Section> section;
    size_t index = 0;
};

// A page the title holds: its section, and its place once it has one.
struct Page {
    std::shared_ptr<Section> section;
    std::optional<size_t> place;
};

// Placeholders known to cover exactly [start, start + len), by start: what
// our own calls left behind. A view taken away with its placeholder kept
// leaves one of exactly its range, a split one of exactly the range split
// out (and, when the split placeholder was known, one of each part left on
// either side). The system never joins placeholders by itself and we never
// ask it to but in `join`. A mapping, or anything that makes a belief
// doubtful, forgets every placeholder it touches; a belief is never trusted:
// a view mapped where one is believed to be, and failing, is mapped again
// after the split the belief spared.
struct Placeholders {
    std::map<uintptr_t, size_t> known;

    bool exact(uintptr_t base, size_t len) const {
        const auto it = known.find(base);
        return it != known.end() && it->second == len;
    }

    void forget(uintptr_t base, size_t len) {
        const uintptr_t end = base + len;
        auto it = known.lower_bound(base);
        if (it != known.begin()) {
            auto before = std::prev(it);
            if (before->first + before->second > base) known.erase(before);
        }
        it = known.lower_bound(base);
        while (it != known.end() && it->first < end) it = known.erase(it);
    }

    void one(uintptr_t base, size_t len) {
        forget(base, len);
        known[base] = len;
    }

    void split(uintptr_t base, size_t len) {
        const uintptr_t end = base + len;
        std::optional<std::pair<uintptr_t, uintptr_t>> holder;
        auto it = known.upper_bound(base);
        if (it != known.begin()) {
            --it;
            const uintptr_t past = it->first + it->second;
            if (past >= end) holder = std::pair{it->first, past};
        }
        one(base, len);
        if (holder) {
            if (holder->first < base) known[holder->first] = base - holder->first;
            if (holder->second > end) known[end] = holder->second - end;
        }
    }
};

struct View {
    size_t len;
    Slice slice;
};

// Page numbers, of 4 KiB pages, are opaque to titles; 0 stays unused. A title
// keeps one as number >> 4 in 21 bits, so none from kNumbersEnd on (128 GiB
// of pages handed out) comes back whole.
constexpr uintptr_t kFirstNumber = 0x10'0000;
constexpr uintptr_t kNumbersEnd = uintptr_t(1) << 25;

struct Physical {
    uintptr_t next_page = kFirstNumber;
    std::unordered_map<uintptr_t, Page> pages;
    // The title's reservations that take physical pages, by base: their length.
    std::map<uintptr_t, size_t> reservations;
    // Mapped views by address.
    std::map<uintptr_t, View> views;
    Placeholders placeholders;

    // `n` pages' numbers in a row, none of them in use, from the last ones
    // given on; past kNumbersEnd from the first again. The first of them.
    uintptr_t numbers(size_t n) {
        uintptr_t at = next_page;
        for (bool again = false;;) {
            if (at + n * kFrames > kNumbersEnd) {
                // (More pages in use than there are numbers: past the end.)
                if (again) return std::max(next_page, kNumbersEnd);
                again = true;
                at = kFirstNumber;
            }
            size_t k = 0;
            while (k < n && !pages.contains(at + k * kFrames)) ++k;
            if (k == n) return at;
            at += (k + 1) * kFrames;
        }
    }

    // Where `page` lives. A page takes its place in its section the first time
    // it is asked for: `wanted` if free, else the first free one. With the place
    // taken from the address (`wanted_at`) the section follows the addresses,
    // and memory consecutive for the title is consecutive in the section,
    // whatever the order it maps an allocation in.
    std::optional<Slice> slice(uintptr_t page, std::optional<size_t> wanted) {
        const auto it = pages.find(page);
        if (it == pages.end()) return std::nullopt;
        Page& p = it->second;
        if (!p.place) p.place = p.section->take(wanted);
        return Slice{p.section, *p.place};
    }

    std::optional<Slice> placed(uintptr_t page) const {
        const auto it = pages.find(page);
        if (it == pages.end() || !it->second.place) return std::nullopt;
        return Slice{it->second.section, *it->second.place};
    }

    // The place that keeps a page at `address` in the order of the addresses:
    // its distance in pages from the start of its reservation.
    std::optional<size_t> wanted_at(uintptr_t address) const {
        auto it = reservations.upper_bound(address);
        if (it == reservations.begin()) return std::nullopt;
        --it;
        if (address >= it->first + it->second) return std::nullopt;
        return (address - it->first) / kPage;
    }

    // The view holding `at`, if any.
    std::map<uintptr_t, View>::iterator view_holding(uintptr_t at) {
        auto it = views.upper_bound(at);
        if (it == views.begin()) return views.end();
        --it;
        return at < it->first + it->second.len ? it : views.end();
    }
    std::map<uintptr_t, View>::const_iterator view_holding(uintptr_t at) const {
        auto it = views.upper_bound(at);
        if (it == views.begin()) return views.end();
        --it;
        return at < it->first + it->second.len ? it : views.end();
    }
};

std::mutex g_physical_lock;
Physical g_physical;

// ---- the GPU side's timing of our memory-map calls ----

enum MapCall : uint32_t { kCallMap = 0, kCallUnmap = 1, kCallSplit = 2 };

// Microseconds in those calls since the start (the frame cap's slow-frame
// lines, vicious_hle_xmem_mapping_us).
std::atomic<uint64_t> g_mapping_us{0};

template <class F>
uintptr_t timed_call(MapCall kind, F&& f) {
    struct Ctx {
        F* f;
    } ctx{&f};
    const auto began = std::chrono::steady_clock::now();
    const uintptr_t result = gpu::mapping_call(
        kind, [](void* c) -> uintptr_t { return uintptr_t((*static_cast<Ctx*>(c)->f)()); }, &ctx);
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began);
    g_mapping_us.fetch_add(uint64_t(std::max<int64_t>(0, us.count())), std::memory_order_relaxed);
    return result;
}

enum ViewShort : uint32_t { kShortSection = 0, kShortPlace = 1, kShortPlaceholders = 2, kShortJoined = 3 };

bool unmap_view(uintptr_t at) {
    return timed_call(kCallUnmap, [&] {
               return unmap_view_of_file2()(GetCurrentProcess(), reinterpret_cast<void*>(at), kMemPreservePlaceholder);
           }) != 0;
}

bool split_placeholder(uintptr_t at, size_t len) {
    return timed_call(kCallSplit, [&] {
               return VirtualFree(reinterpret_cast<void*>(at), len, MEM_RELEASE | kMemPreservePlaceholder) != 0;
           }) != 0;
}

// Whether every page of `pages` is shown at `base` on, page after page, by the
// views now: mapping them there again changes nothing.
bool shown_already(const Physical& physical, uintptr_t base, const uintptr_t* pages, size_t n) {
    for (size_t k = 0; k < n; ++k) {
        const uintptr_t at = base + k * kPage;
        const auto want = physical.placed(pages[k]);
        if (!want) return false;
        const auto it = physical.view_holding(at);
        if (it == physical.views.end()) return false;
        const Slice& s = it->second.slice;
        if (s.section != want->section || s.index + (at - it->first) / kPage != want->index) return false;
    }
    return true;
}

// Commits the section pages a view shows, `slice` and those after it, once
// per page whichever view.
bool commit(uintptr_t base, size_t len, const Slice& slice) {
    if (slice.section->pool) return true;
    const size_t first = slice.index, last = slice.index + (len + kPage - 1) / kPage;
    auto& committed = slice.section->committed;
    bool all = true;
    for (size_t i = first; i < last && all; ++i)
        all = (committed[i / 64].load(std::memory_order_acquire) >> (i % 64) & 1) != 0;
    if (all) return true;
    // The title cannot go on without its pages: ten seconds, in which Windows
    // makes its page file larger, are better than its end.
    constexpr uint32_t PATIENCE_MS = 10'000;
    uint32_t waited = 0;
    if (core::commit(reinterpret_cast<void*>(base), len, PAGE_READWRITE, PATIENCE_MS, &waited)) {
        if (waited != 0)
            warn("physical pages: Windows had no memory for " + std::to_string(len) + " bytes at first; there after " +
                 std::to_string(waited) + " ms");
        for (size_t i = first; i < last; ++i)
            committed[i / 64].fetch_or(uint64_t(1) << (i % 64), std::memory_order_release);
        return true;
    }
    const DWORD error = GetLastError();
    if (error == ERROR_COMMITMENT_LIMIT) {
        std::string message = "vicious: Windows commit limit reached while committing " + std::to_string(len) +
                              " bytes of physical pages: " + os_error_text(error) + ".\n";
        PERFORMANCE_INFORMATION info{};
        info.cb = sizeof info;
        if (K32GetPerformanceInfo(&info, info.cb))
            message += "System commit: " + std::to_string(info.CommitTotal * info.PageSize / kMiB) + " MiB of " +
                       std::to_string(info.CommitLimit * info.PageSize / kMiB) + " MiB in use.\n";
        message += "Close other applications or increase the Windows paging file size, then retry.\n";
        vicious_loader_log_crash(message.data(), message.size());
    } else {
        warn("physical pages: committing failed len=" + std::to_string(len) + " error=" + os_error_text(error));
    }
    return false;
}

bool map(Physical& physical, uintptr_t base, size_t len, const Slice& slice, std::pair<uintptr_t, uintptr_t> fresh);

// Joins the placeholders [base, base + len) lies over into one of exactly
// that range: its first and last page are split out of the placeholders
// holding them, which makes the range's ends placeholder ends, and those
// between are joined. Whether it is one now.
bool join(Physical& physical, uintptr_t base, size_t len) {
    if (physical.placeholders.exact(base, len)) return true;
    for (const uintptr_t edge : {base, base + len - kPage})
        if (split_placeholder(edge, kPage)) physical.placeholders.split(edge, kPage);
    const bool joined = timed_call(kCallSplit, [&] {
                            return VirtualFree(reinterpret_cast<void*>(base), len,
                                               MEM_RELEASE | kMemCoalescePlaceholders) != 0;
                        }) != 0;
    if (joined) physical.placeholders.one(base, len);
    return joined;
}

// Takes the whole view at `at` away, to be mapped again at once as part of a
// longer one: what it shows does not change, and the GPU side is told so.
void lift(Physical& physical, uintptr_t at) {
    const auto it = physical.views.find(at);
    if (it == physical.views.end()) return;
    const size_t size = it->second.len;
    physical.views.erase(it);
    vicious_gpu_watch_view_again(at, size);
    if (unmap_view(at)) physical.placeholders.one(at, size);
    vicious_gpu_watch_view_call(0, size / kPage, physical.views.size());
}

// `map`, after joining the view to its neighbours: where the view ending at
// `base` shows the places just before `slice`'s in the same section, or the
// view starting at the range's end those just after, that view is taken away
// and one view is mapped over both, up to kViewMost. So the views follow the
// places whatever order the title maps its pages in (its pool at start-up
// goes page by page, tens of thousands of calls, and a view a page would
// leave as many views for every later change to walk).
bool map_joined(Physical& physical, uintptr_t base, size_t len, Slice slice) {
    const std::pair<uintptr_t, uintptr_t> fresh{base, base + len};
    size_t joined = 0;
    // The neighbours taken away for the joined view, as they were.
    struct {
        uintptr_t at;
        size_t len;
        Slice slice;
    } lifted[2]{};
    {
        auto it = physical.views.lower_bound(base);
        if (it != physical.views.begin()) {
            --it;
            const uintptr_t at = it->first;
            const size_t size = it->second.len;
            const Slice& s = it->second.slice;
            if (at + size == base && size + len <= kViewMost && s.section == slice.section &&
                s.index + size / kPage == slice.index) {
                const Slice before = s;
                lifted[joined] = {at, size, before};
                lift(physical, at);
                base = at;
                len += size;
                slice = before;
                ++joined;
            }
        }
    }
    {
        const auto it = physical.views.find(base + len);
        if (it != physical.views.end()) {
            const size_t size = it->second.len;
            const Slice& s = it->second.slice;
            if (size + len <= kViewMost && s.section == slice.section && s.index == slice.index + len / kPage) {
                lifted[joined] = {base + len, size, s};
                lift(physical, base + len);
                len += size;
                ++joined;
            }
        }
    }
    if (joined > 0) {
        gpu::view_short(kShortJoined, joined);
        // One placeholder under the view to be: `map` then maps at once.
        join(physical, base, len);
    }
    if (map(physical, base, len, slice, fresh)) return true;
    // Windows has no memory for the new pages: the neighbours show again what
    // they showed, and only the new range stays unmapped.
    // (Page by page: some may show already, where the mapping came that far.)
    for (size_t k = 0; k < joined; ++k)
        for (size_t at = 0; at < lifted[k].len; at += kPage)
            if (const uintptr_t page = lifted[k].at + at; physical.view_holding(page) == physical.views.end())
                map(physical, page, kPage, Slice{lifted[k].slice.section, lifted[k].slice.index + at / kPage}, {page, page});
    return false;
}

// The bytes a mapping of [from, to) changes with the neighbours map_joined
// may join: the view ending at `from` and the one starting at `to`, where
// they could still grow.
std::pair<uintptr_t, uintptr_t> joins(const Physical& physical, uintptr_t from, uintptr_t to) {
    std::pair<uintptr_t, uintptr_t> reach{from, to};
    auto it = physical.views.lower_bound(from);
    if (it != physical.views.begin()) {
        --it;
        if (it->first + it->second.len == from && it->second.len < kViewMost) reach.first = it->first;
    }
    const auto next = physical.views.find(to);
    if (next != physical.views.end() && next->second.len < kViewMost) reach.second = to + next->second.len;
    return reach;
}

// Maps `slice` and the slices after it over [base, base + len), which must
// lie in one placeholder. `fresh` is the part that shows the title something
// new; the rest showed the same pages a moment ago in a view taken away for
// this one, and the GPU side is told nothing of it but the view.
// (Bad ground, only when the trial fire asks. Else null, and nobody looks.)
std::atomic<bool (*)(uintptr_t at, size_t len)> g_refuses{nullptr};

bool map(Physical& physical, uintptr_t base, size_t len, const Slice& slice, std::pair<uintptr_t, uintptr_t> fresh) {
    auto replace = [&]() -> uintptr_t {
        if (const auto refuses = g_refuses.load(std::memory_order_relaxed); refuses && refuses(base, len)) return 0;
        return timed_call(kCallMap, [&] {
            return map_view_of_file3()(slice.section->handle, GetCurrentProcess(), reinterpret_cast<void*>(base),
                                       ULONG64(slice.index * kPage), len, kMemReplacePlaceholder, PAGE_READWRITE,
                                       nullptr, 0);
        });
    };
    // Where the range is known to be exactly one placeholder (a page mapped
    // before and taken away since), a split would fail and change nothing: the
    // view is mapped without one. If that fails the belief was wrong; it is
    // forgotten and the mapping goes on as it would have.
    uintptr_t view = 0;
    if (physical.placeholders.exact(base, len)) {
        vicious_gpu_vmcalls_mapping_note(4, 1);
        view = replace();
        if (view != base) {
            vicious_gpu_vmcalls_mapping_note(5, 1);
            physical.placeholders.forget(base, len);
        }
    }
    if (view != base) {
        if (split_placeholder(base, len)) physical.placeholders.split(base, len);
        view = replace();
    }
    // A range of several pages may lie over several placeholders: joined into
    // one, which the view replaces.
    if (view != base && len > kPage && join(physical, base, len)) view = replace();
    // Still not: page by page, each inside the placeholder holding it.
    if (view != base && len > kPage) {
        gpu::view_short(kShortPlaceholders, len / kPage);
        // (Old ground: one stone slips, the ones behind it are laid all the same. New ground: stop there.)
        bool all = true;
        for (size_t k = 0; k < len / kPage; ++k) {
            if (map(physical, base + k * kPage, kPage, Slice{slice.section, slice.index + k}, fresh)) continue;
            if (fresh.first != fresh.second) return false;
            all = false;
        }
        return all;
    }
    if (view != base) {
        warn("physical pages: mapping failed address=" + hex(base) + " len=" + std::to_string(len) +
             " error=" + os_error_text(GetLastError()));
        return false;
    }
    // A view now: no placeholder there.
    physical.placeholders.forget(base, len);
    if (!commit(base, len, slice)) {
        if (unmap_view_of_file2()(GetCurrentProcess(), reinterpret_cast<void*>(view), kMemPreservePlaceholder))
            physical.placeholders.one(base, len);
        return false;
    }
    // New contents, read-write: the GPU side's copies no longer guard it.
    const uintptr_t from = std::clamp(fresh.first, base, base + len), to = std::clamp(fresh.second, base, base + len);
    if (from < to) vicious_gpu_watch_remapped(from, to - from);
    // What the range shows now: what the GPU side reads in place, and the
    // addresses that show the same bytes.
    vicious_gpu_titleviews_view(base, len, uintptr_t(slice.section->handle), uint64_t(slice.index * kPage));
    physical.views.insert_or_assign(base, View{len, slice});
    vicious_gpu_watch_view_call(1, len / kPage, physical.views.size());
    return true;
}

// Start and end of the bytes that unmapping [base, base + len) and mapping it
// again change: the range, and the whole of the views reaching out of it.
std::pair<uintptr_t, uintptr_t> reach(const Physical& physical, uintptr_t base, size_t len) {
    const uintptr_t end = len > UINTPTR_MAX - base ? UINTPTR_MAX : base + len;
    if (len == 0) return {base, end};
    std::pair<uintptr_t, uintptr_t> r{base, end};
    const auto holding = physical.view_holding(base);
    if (holding != physical.views.end()) r = {holding->first, std::max(end, holding->first + holding->second.len)};
    auto last = physical.views.lower_bound(end);
    if (last != physical.views.begin()) {
        --last;
        if (last->first >= base + 1) r.second = std::max(r.second, last->first + last->second.len);
    }
    return r;
}

// (Tribe still sleeps on this ground: every stone back in its hole. Slipped ones once more after a breath, then shout.)
void map_again(Physical& physical, uintptr_t base, size_t len, const Slice& slice) {
    if (map(physical, base, len, slice, {base, base})) return;
    Sleep(1);
    size_t missing = 0;
    for (size_t k = 0; k < len / kPage; ++k) {
        const uintptr_t at = base + k * kPage;
        if (physical.view_holding(at) != physical.views.end()) continue;
        if (!map(physical, at, kPage, Slice{slice.section, slice.index + k}, {at, at})) ++missing;
    }
    if (missing != 0)
        warn("physical pages: " + std::to_string(missing) + " pages of a range that stays could not be mapped again address=" +
             hex(base) + " len=" + std::to_string(len));
}

// Returns [base, base + len) to placeholders; views reaching past it are
// mapped again outside it.
void unmap(Physical& physical, uintptr_t base, size_t len) {
    // No bytes: no view to return (the search would still cut the view holding
    // `base` in two there).
    if (len == 0) return;
    const uintptr_t end = base + len;
    // Views do not overlap: the one holding `base`, then those starting inside.
    std::vector<uintptr_t> hit;
    const auto holding = physical.view_holding(base);
    if (holding != physical.views.end()) hit.push_back(holding->first);
    for (auto it = physical.views.lower_bound(base + 1); it != physical.views.end() && it->first < end; ++it)
        hit.push_back(it->first);
    for (const uintptr_t at : hit) {
        const auto it = physical.views.find(at);
        if (it == physical.views.end()) continue;
        const size_t size = it->second.len;
        const Slice slice = it->second.slice;
        physical.views.erase(it);
        // The part that goes shows nothing from here on; the rest is mapped
        // again below at the same addresses and shows what it showed: the GPU
        // side gives up its guards there and is told nothing else, so that no
        // page the title still uses reads as gone for a moment.
        const uintptr_t gone = std::max(at, base), gone_end = std::min(at + size, end);
        vicious_gpu_watch_remapped(gone, gone_end - gone);
        if (at < gone) vicious_gpu_watch_view_again(at, gone - at);
        if (gone_end < at + size) vicious_gpu_watch_view_again(gone_end, at + size - gone_end);
        // A placeholder of exactly the view's range.
        if (unmap_view(at)) physical.placeholders.one(at, size);
        vicious_gpu_watch_view_call(0, size / kPage, physical.views.size());
        const size_t again = (base > at ? base - at : 0) + (at + size > end ? at + size - end : 0);
        if (again > 0) vicious_gpu_watch_view_cut(again / kPage);
        if (at < base) map_again(physical, at, base - at, slice);
        if (at + size > end) map_again(physical, end, at + size - end, Slice{slice.section, slice.index + (end - at) / kPage});
    }
}

// ---- the exports ----

thread_local bool t_in_scatter = false;

// Diagnostics: an XMemMapPhysicalPages call of `n` pages, mapping them or
// clearing them, by who called: the scattered mapping, or the title from
// where it returns to.
void count_change(size_t n, bool mapping, uintptr_t caller) {
    const uintptr_t image = main_image().value_or(0);
    vicious_gpu_vmcalls_mapping_change(t_in_scatter ? 1 : 0, t_in_scatter ? 0 : caller, t_in_scatter ? 0 : image,
                                    mapping ? 1 : 0, n);
}

// A thread that ranks below normal (the title's streaming thread), raised
// while it changes a mapping: it holds the physical table's lock, and views it
// took away leave a gap that others wait at until they are mapped again, so
// it must not lose its core in between. Its own rank comes back after, unless
// somebody gave it another one meanwhile.
class Raised {
public:
    Raised() : was_(GetThreadPriority(GetCurrentThread())) {
        raised_ = was_ < THREAD_PRIORITY_NORMAL && SetThreadPriority(GetCurrentThread(), kRank);
    }
    ~Raised() {
        if (raised_ && GetThreadPriority(GetCurrentThread()) == kRank) SetThreadPriority(GetCurrentThread(), was_);
    }
    Raised(const Raised&) = delete;
    Raised& operator=(const Raised&) = delete;

private:
    static constexpr int kRank = THREAD_PRIORITY_ABOVE_NORMAL;
    int was_;
    bool raised_;
};

void* map_physical_pages(void* address, size_t n, const uintptr_t* pages, uintptr_t caller) {
    struct Ctx {
        void* address;
        size_t n;
        const uintptr_t* pages;
        uintptr_t caller;
        void* result;
    } ctx{address, n, pages, caller, nullptr};
    // The GPU side times the call to its return, the table's wait included.
    gpu::title_vm(
        [](void* c) {
            Ctx& x = *static_cast<Ctx*>(c);
            const uintptr_t base = uintptr_t(x.address);
            if (vicious_hle_diagnostics()) count_change(x.n, x.pages != nullptr, x.caller);
            const Raised raised;
            std::lock_guard guard(g_physical_lock);
            Physical& physical = g_physical;
            // Pages already shown where the title maps them are left as they are:
            // nothing changes for the title or the GPU side.
            if (x.pages && x.n > 0 && shown_already(physical, base, x.pages, x.n)) {
                vicious_gpu_vmcalls_mapping_note(3, x.n);
                x.result = x.address;
                return;
            }
            // Until the pages are mapped again `unmap` takes whole views away
            // and maps what stays of them; a read of title memory in place must
            // not fall into that gap. The table is held across that wait.
            auto [from, to] = reach(physical, base, x.n * kPage);
            if (x.pages) std::tie(from, to) = joins(physical, from, to);
            struct Inner {
                Ctx* x;
                Physical* physical;
            } inner{&x, &physical};
            gpu::title_memory_remapping(
                from, to - from,
                [](void* c) {
                    Inner& in = *static_cast<Inner*>(c);
                    Ctx& x = *in.x;
                    Physical& physical = *in.physical;
                    const uintptr_t base = uintptr_t(x.address);
                    unmap(physical, base, x.n * kPage);
                    if (!x.pages) {
                        x.result = x.address;
                        return;
                    }
                    // Pages mapped for the first time take their places by their addresses.
                    const auto wanted = physical.wanted_at(base);
                    for (size_t k = 0; k < x.n; ++k)
                        physical.slice(x.pages[k], wanted ? std::optional<size_t>(*wanted + k) : std::nullopt);
                    size_t i = 0;
                    while (i < x.n) {
                        const auto first = physical.placed(x.pages[i]);
                        if (!first) {
                            warn("XMemMapPhysicalPages: unknown page page=" + std::to_string(x.pages[i]));
                            return;
                        }
                        // One view per run of consecutive slices of one section.
                        size_t run = 1;
                        while (i + run < x.n) {
                            const auto s = physical.placed(x.pages[i + run]);
                            if (!s || s->section != first->section || s->index != first->index + run) break;
                            ++run;
                        }
                        if (i + run < x.n) {
                            if (const auto next = physical.placed(x.pages[i + run]))
                                gpu::view_short(next->section == first->section ? kShortPlace : kShortSection, 1);
                        }
                        if (!map_joined(physical, base + i * kPage, run * kPage, *first)) return;
                        i += run;
                    }
                    x.result = x.address;
                },
                &inner);
        },
        &ctx);
    return ctx.result;
}

// The allocation and free routines the title's exe exports as
// __XMemAllocationHooks__: XMemAlloc and XMemFree call them, for the title's
// own calls and its middleware's; the ...Default exports do not.
std::pair<uintptr_t, uintptr_t> allocation_hooks() {
    static std::atomic<uintptr_t> found{0};
    static std::atomic<bool> looked{false};
    if (!looked.load(std::memory_order_acquire)) {
        // Looked up once the title is mapped, which is before it runs.
        const auto base = main_image();
        if (!base) return {0, 0};
        static std::once_flag once;
        std::call_once(once, [&] {
            const auto at = reinterpret_cast<uintptr_t>(
                GetProcAddress(reinterpret_cast<HMODULE>(*base), "__XMemAllocationHooks__"));
            debug(std::string("xmem allocation hooks: looked up found=") + (at != 0 ? "true" : "false"));
            found.store(at, std::memory_order_relaxed);
            looked.store(true, std::memory_order_release);
        });
    }
    const uintptr_t at = found.load(std::memory_order_relaxed);
    if (at == 0) return {0, 0};
    const auto* routines = reinterpret_cast<const uintptr_t*>(at);
    return {routines[0], routines[1]};
}

// XMemAlloc attributes: alignment as log2 (5 bits at 24, 4 bytes and up
// from 2), then the memory type, then bit 33: a 32-bit address.
constexpr uint64_t kAlignmentShift = 24;
constexpr uint64_t kAlloc32 = uint64_t(1) << 33;
// Our block header: the block's size and alignment, just below the pointer.
constexpr size_t kHeader = 2 * sizeof(size_t);

// A VirtualQuery result as the console gives it: the host's structure, then
// the XMem flags and tag.
struct BasicInformation {
    MEMORY_BASIC_INFORMATION host;
    uint64_t flags;
    uint32_t tag_code;
    uint8_t tag[4];
};

// The oldest layout we know; newer titles pass other flag values and read
// the same leading fields.
struct WorkingSet {
    size_t title_limit;
    size_t title_used;
    size_t tools_limit;
    size_t tools_used;
    uint32_t stack_used;
    uint32_t physical_pages;
    size_t gpu_optimal_limit;
    size_t gpu_optimal_used;
    size_t tools_gpu_optimal_limit;
    size_t tools_gpu_optimal_used;
    uint32_t kernel_pool_used;
    uint32_t kernel_pool_limit;
};

// The console's GPU access bits of a protection (read-only, read-write,
// execute, coherent): memory with none of them only the CPU reaches.
constexpr uint32_t kGpuAccessBits = 0x3'f000;

// VICIOUS_LARGE_PAGES=1 (off unless set; read once): a reservation the title
// asks for committed whole, of 2 MiB pages, that only the CPU reaches (the
// GPU side never copies it; large pages cannot be write-watched), its size a
// multiple of GetLargePageMinimum(), is made of large pages: fewer TLB
// misses, and locked in RAM (the RAM lines' private bytes count them). It
// needs the "Lock pages in memory" right (SeLockMemoryPrivilege); without
// it, or where the host refuses, one line and normal pages.
struct LargePages {
    bool on = false;
    size_t minimum = 0;
};

const LargePages& large_pages() {
    static const LargePages pages = [] {
        LargePages out;
        if (env_trimmed("VICIOUS_LARGE_PAGES").value_or("") != "1") return out;
        const size_t minimum = GetLargePageMinimum();
        if (minimum == 0) {
            warn("large pages (VICIOUS_LARGE_PAGES=1): the system has none; normal pages");
            return out;
        }
        bool held = false, cut_down = false;
        HANDLE token = nullptr;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
            TOKEN_PRIVILEGES privileges{};
            privileges.PrivilegeCount = 1;
            privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            // AdjustTokenPrivileges succeeds without the right; the last
            // error says whether it was given.
            held = LookupPrivilegeValueW(nullptr, L"SeLockMemoryPrivilege", &privileges.Privileges[0].Luid) &&
                   AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr, nullptr) &&
                   GetLastError() == ERROR_SUCCESS;
            // Admin account started plain: Windows take the right out of the
            // token, given or not. No sign in cures that.
            TOKEN_ELEVATION_TYPE kind = TokenElevationTypeDefault;
            DWORD got = 0;
            cut_down = GetTokenInformation(token, TokenElevationType, &kind, sizeof kind, &got) && kind == TokenElevationTypeLimited;
            CloseHandle(token);
        }
        if (!held) {
            warn(std::string("large pages (VICIOUS_LARGE_PAGES=1): the \"Lock pages in memory\" right (SeLockMemoryPrivilege) is not held (") +
                 (cut_down ? "this is an administrator's account, where Windows holds the right back from every program not started as "
                             "administrator; a standard account that was given the right needs no such start"
                           : "secpol.msc, Local Policies, User Rights Assignment; then sign in again") +
                 "); normal pages");
            return out;
        }
        log(Level::Info, kTarget,
            "large pages (VICIOUS_LARGE_PAGES=1): on, pages of " + std::to_string(minimum >> 10) +
                " KiB, for reservations of 2 MiB pages committed whole that only the CPU reaches");
        out.on = true;
        out.minimum = minimum;
        return out;
    }();
    return pages;
}

std::atomic<size_t> g_large_bytes{0}, g_large_regions{0};
std::atomic<bool> g_large_refused{false};

// A reservation of large pages for xmem_virtual_alloc, where `kind`,
// `protect` and `size` qualify (large_pages()); null where they do not, or
// the host refused one (the caller makes it of normal pages).
void* large_alloc(size_t size, uint32_t asked_kind, uint32_t asked_protect, uint32_t host_kind, uint32_t host_protect,
                  AddressRequirements requirements) {
    if ((asked_kind & (kPages2M | kPages64KBit)) != kPages2M) return nullptr;
    if ((asked_kind & (MEM_RESERVE | MEM_COMMIT)) != (MEM_RESERVE | MEM_COMMIT)) return nullptr;
    if ((asked_protect & kGpuAccessBits) != 0) return nullptr;
    // (Refused once: the PC has none in one piece any more, and looking for
    // them takes Windows long each time.)
    if (g_large_refused.load(std::memory_order_relaxed)) return nullptr;
    const LargePages& pages = large_pages();
    if (!pages.on || size % pages.minimum != 0) return nullptr;
    requirements.alignment = std::max(requirements.alignment, pages.minimum);
    ExtendedParameter parameter{1, &requirements};
    void* at = virtual_alloc2()(GetCurrentProcess(), nullptr, size,
                                (host_kind & ~kMemWriteWatch) | MEM_RESERVE | MEM_COMMIT | MEM_LARGE_PAGES,
                                host_protect, &parameter, 1);
    if (!at) {
        const DWORD error = GetLastError();
        if (!g_large_refused.exchange(true))
            warn("large pages (VICIOUS_LARGE_PAGES=1): the host refused a reservation of " +
                 std::to_string(size / kMiB) + " MiB (error " + std::to_string(error) +
                 "); it and all after it are of normal pages");
        return nullptr;
    }
    const size_t regions = g_large_regions.fetch_add(1) + 1;
    const size_t bytes = g_large_bytes.fetch_add(size) + size;
    if (regions == 1)
        log(Level::Info, kTarget,
            "large pages (VICIOUS_LARGE_PAGES=1): the first reservation of large pages at=" + hex(uintptr_t(at)) +
                " size=" + std::to_string(size / kMiB) + " MiB; the rest are debug lines");
    else if (debugging())
        debug("large pages: reservation at=" + hex(uintptr_t(at)) + " size=" + std::to_string(size / kMiB) +
              " MiB; " + std::to_string(regions) + " reservations, " + std::to_string(bytes / kMiB) +
              " MiB of large pages so far");
    return at;
}

// Address room for the title's largest block (6.5 GiB in one piece below
// 2^40), reserved before the title runs, since DLLs other programs load into
// this one may cut the free addresses up before the title asks. Addresses
// only: no memory is taken. Handed over when a request that large is refused.
constexpr size_t kRoom = size_t(8) << 30;
std::atomic<void*> g_room{nullptr};

// Gives the room back to the system for a refused request of `size` bytes:
// whether there was any, and the request is worth asking again.
bool let_room_go(size_t size) {
    if (size < size_t(1) << 30) return false;
    void* const room = g_room.exchange(nullptr);
    if (!room) return false;
    VirtualFree(room, 0, MEM_RELEASE);
    log(Level::Info, kTarget,
        "address room: no free range for " + std::to_string(size / kMiB) + " MiB; the " + std::to_string(kRoom / kMiB) +
            " MiB kept aside since the start are given up for it");
    return true;
}

// Address room below 4 GiB for the title's 32-bit graphics heap (some 185 MB
// in one piece), kept the same way: overlays and drivers load down there, and
// the title stops at its start where it finds none. Given up for the first
// refused request that must lie there.
constexpr size_t kLowRoom = size_t(256) << 20;
std::atomic<void*> g_low_room{nullptr};

bool let_low_room_go(size_t size) {
    void* const room = g_low_room.exchange(nullptr);
    if (!room) return false;
    VirtualFree(room, 0, MEM_RELEASE);
    log(Level::Info, kTarget,
        "address room: " + std::to_string(size / kMiB) + " MiB below 4 GiB asked for and none free; the " +
            std::to_string(kLowRoom / kMiB) + " MiB kept aside there since the start are given up for it");
    return true;
}

void* WINAPI xmem_virtual_alloc(void* base, size_t size, uint32_t kind, uint64_t flags, uint32_t protect) {
    const uint32_t asked_kind = kind, asked_protect = protect;
    const auto [lowest, highest] = xmem_address_range(flags);
    AddressRequirements requirements{reinterpret_cast<void*>(lowest), reinterpret_cast<void*>(highest),
                                     (kind & (kPages2M | kPages64KBit)) == kPages2M ? 2 * kMiB : 0};
    uint32_t host_protect = (protect & kHostProtection) == 0 ? PAGE_NOACCESS : protect & kHostProtection;
    // A reservation of 64 KiB pages takes physical pages later; on the host
    // only a placeholder can. (Committing part of one later would fail; the
    // title never does.)
    const bool placeholder = (kind & kPages64K) == kPages64K && (kind & MEM_COMMIT) == 0;
    if (placeholder) {
        if (kind & kMemReplacePlaceholder) {
            // Part of a placeholder the title split: it stays one.
            vicious_gpu_regions_reserved(uintptr_t(base), size, asked_kind, flags, asked_protect, 1);
            return base;
        }
        host_protect = PAGE_NOACCESS;
    }
    uint32_t host_kind = kind & ~(kPages2M | kPages64KBit);
    // The write-combined heap is committed as the title allocates from it.
    const bool on_demand = !base && vicious_gpu_wcdemand_on_demand(asked_kind, flags, asked_protect) != 0;
    if (on_demand) host_kind &= ~MEM_COMMIT;
    if (placeholder) host_kind |= MEM_RESERVE | kMemReservePlaceholder;
    ExtendedParameter parameter{1, &requirements};
    // Address requirements apply to reservations at an address of our choice.
    const bool constrained = !base;
    if (constrained) {
        host_kind |= MEM_RESERVE;
        // The GPU side copies only the pages written since its last copy;
        // placeholders cannot be watched (their views are copied whole).
        if (!(host_kind & kMemReservePlaceholder)) host_kind |= kMemWriteWatch;
    }
    // VICIOUS_LARGE_PAGES=1: large pages where the reservation qualifies.
    void* at = constrained && !placeholder && !on_demand
                   ? large_alloc(size, asked_kind, asked_protect, host_kind, host_protect, requirements)
                   : nullptr;
    const auto ask = [&] {
        return virtual_alloc2()(GetCurrentProcess(), base, size, host_kind, host_protect,
                                constrained ? &parameter : nullptr, constrained ? 1 : 0);
    };
    if (!at) at = ask();
    if (!at && constrained && ((flags & kAddress32) ? let_low_room_go(size) : let_room_go(size))) at = ask();
    if (!base && debugging())
        debug("XMemVirtualAlloc: placed by the host size=" + std::to_string(size) + " kind=" + hex(host_kind) +
              " flags=" + hex(flags) + " at=" + hex(uintptr_t(at)));
    if (at) vicious_gpu_regions_reserved(uintptr_t(at), size, asked_kind, flags, asked_protect, base ? 1 : 0);
    if (on_demand && at) vicious_gpu_wcdemand_reserved(uintptr_t(at), size, host_protect);
    // What physical pages are mapped into, for their places.
    if ((host_kind & kMemReservePlaceholder) && at) {
        std::lock_guard guard(g_physical_lock);
        // Those let go of since, whose addresses these are now, go: the title
        // frees them past us.
        auto& all = g_physical.reservations;
        const uintptr_t from = uintptr_t(at);
        auto it = all.upper_bound(from);
        if (it != all.begin())
            if (const auto held = std::prev(it); held->first + held->second > from) it = held;
        while (it != all.end() && it->first < from + size) it = all.erase(it);
        all.emplace(from, size);
    }
    return at;
}

// Every committed page reports graphics memory and no tag: all of it is
// GPU-reachable here (the title's BVH builder, the only caller, wants
// graphics memory).
BOOL WINAPI xmem_virtual_query(HANDLE process, const void* address, BasicInformation* out) {
    struct Ctx {
        HANDLE process;
        const void* address;
        BasicInformation* out;
    } ctx{process, address, out};
    return gpu::title_vq(
        0,
        [](void* c, uint64_t* base, uint64_t* size) -> int32_t {
            Ctx& x = *static_cast<Ctx*>(c);
            if (VirtualQueryEx(x.process, x.address, &x.out->host, sizeof(MEMORY_BASIC_INFORMATION)) == 0) return 0;
            *base = uint64_t(uintptr_t(x.out->host.BaseAddress));
            *size = uint64_t(x.out->host.RegionSize);
            x.out->flags = x.out->host.State == MEM_COMMIT ? kGraphics : 0;
            x.out->tag_code = 0;
            std::memset(x.out->tag, 0, sizeof x.out->tag);
            return 1;
        },
        &ctx);
}

// A block of at least WATCHED_FROM from the system allocator comes from write-watched memory
// below 2^40 instead of the host heap. The host heap is not write-watched,
// so a title buffer in it was copied whole at every refresh; the title's
// committed resources take their memory here (its allocation hook passes
// the graphics allocator's blocks on), and one such buffer of 21 MB was
// read whole about twice a frame for a fraction of a MB that had changed.
// Such a block is not recorded as a reservation of the title's (it is the
// allocator's, made and freed many times), and frees as it was made.

// Blocks of 1 MiB and more come from write-watched memory, so a refresh
// copies only their written pages.
constexpr size_t WATCHED_FROM = size_t(1) << 20;

// The blocks taken from write-watched memory, by address: their sizes as
// counted.
std::mutex g_watched_lock;
std::unordered_map<uintptr_t, size_t> g_watched_blocks;

void* watched_block(size_t size, size_t align) {
    if (size < WATCHED_FROM || align > 2 * kMiB) return nullptr;
    const VirtualAlloc2Fn alloc = virtual_alloc2();
    if (!alloc) return nullptr;
    const auto [lowest, highest] = xmem_address_range(0);
    AddressRequirements requirements{reinterpret_cast<void*>(lowest), reinterpret_cast<void*>(highest),
                                     align > kPage ? 2 * kMiB : 0};
    ExtendedParameter parameter{1, &requirements};
    void* at = alloc(GetCurrentProcess(), nullptr, size, MEM_RESERVE | MEM_COMMIT | kMemWriteWatch, PAGE_READWRITE,
                     &parameter, 1);
    if (!at) return nullptr;
    {
        std::lock_guard guard(g_watched_lock);
        g_watched_blocks.emplace(uintptr_t(at), size);
    }
    return at;
}

// Whether `address` was a watched block, freed now.
bool free_watched_block(void* address) {
    // Watched blocks start on 64 KiB; most host-heap blocks do not.
    if (uintptr_t(address) & (kPage - 1)) return false;
    {
        std::lock_guard guard(g_watched_lock);
        const auto it = g_watched_blocks.find(uintptr_t(address));
        if (it == g_watched_blocks.end()) return false;
        g_watched_blocks.erase(it);
    }
    VirtualFree(address, 0, MEM_RELEASE);
    return true;
}

// The system allocator behind XMemAlloc.
void* WINAPI xmem_alloc_default(size_t size, uint64_t attributes) {
    if (attributes & kAlloc32)
        return xmem_virtual_alloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, kGraphics | kAddress32, PAGE_READWRITE);
    // An alignment of at least 16 leaves room for the header.
    const size_t align = size_t(1) << std::max<uint64_t>(attributes >> kAlignmentShift & 0x1f, 4);
    // A big block from write-watched memory below 2^40 (zeroed, as committed
    // pages are).
    if (void* at = watched_block(size, align)) return at;
    if (size > SIZE_MAX - align) return nullptr;
    const size_t bytes = size + align;
    if (bytes > size_t(PTRDIFF_MAX) - (align - 1)) return nullptr;
    // (The host heap's addresses lie above 2^40, unlike the console's; nothing
    // seen builds ray-tracing structures in this memory.)
    auto* block = static_cast<uint8_t*>(_aligned_malloc(bytes, align));
    if (!block) return nullptr;
    uint8_t* user = block + align;
    const size_t header[2] = {bytes, align};
    std::memcpy(user - kHeader, header, sizeof header);
    return user;
}

// Frees what xmem_alloc_default returned, given the same attributes.
void WINAPI xmem_free_default(void* address, uint64_t attributes) {
    if (!address) return;
    if (attributes & kAlloc32) {
        VirtualFree(address, 0, MEM_RELEASE);
        return;
    }
    if (free_watched_block(address)) return;
    auto* user = static_cast<uint8_t*>(address);
    size_t header[2];
    std::memcpy(header, user - kHeader, sizeof header);
    _aligned_free(user - header[1]);
}

// The title's general allocator, for middleware too: its hook if it has one.
void* WINAPI xmem_alloc(size_t size, uint64_t attributes) {
    const uintptr_t hook = allocation_hooks().first;
    if (!hook) return xmem_alloc_default(size, attributes);
    return reinterpret_cast<void*(WINAPI*)(size_t, uint64_t)>(hook)(size, attributes);
}

void WINAPI xmem_free(void* address, uint64_t attributes) {
    const uintptr_t hook = allocation_hooks().second;
    if (!hook) return xmem_free_default(address, attributes);
    reinterpret_cast<void(WINAPI*)(void*, uint64_t)>(hook)(address, attributes);
}

// A retail console has no tools memory.
BOOL WINAPI xmem_is_tools_mem_available() { return FALSE; }

// `count` is in and out (pages wanted, pages given); all or nothing here.
BOOL WINAPI xmem_allocate_physical_pages(uint64_t flags, size_t* count, uintptr_t* pages) {
    if (!count || !pages) return FALSE;
    const size_t n = *count;
    if (n == 0 || n > SIZE_MAX / kPage) return FALSE;
    const size_t size = n * kPage;
    // A pagefile-backed section of `size` bytes, committed whole. On Windows
    // that is charged to the commit limit at once, and the title asks for 6.1
    // GiB at a time, which a busy host may not have: then a reserved section,
    // its pages committed when first mapped (`commit`).
    auto make = [&](DWORD kind) {
        return CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE | kind, DWORD(uint64_t(size) >> 32),
                                  DWORD(size), nullptr);
    };
    const bool pool = n == g_alias_pool_pages.load(std::memory_order_relaxed);
    HANDLE handle = pool ? make(SEC_RESERVE) : make(SEC_COMMIT);
    const bool whole = !pool && handle;
    if (!whole && !pool) {
        warn("physical pages: a section could not be committed whole, made reserved with its pages committed as they "
             "are mapped n=" + std::to_string(n) + " error=" + os_error_text(GetLastError()));
        handle = make(SEC_RESERVE);
    }
    if (!handle) {
        warn("XMemAllocatePhysicalPages: failed n=" + std::to_string(n) + " error=" + os_error_text(GetLastError()));
        *count = 0;
        return FALSE;
    }
    if (debugging()) debug("XMemAllocatePhysicalPages: allocated n=" + std::to_string(n) + " flags=" + hex(flags));
    auto section = std::make_shared<Section>(handle, size, whole, pool);
    std::lock_guard guard(g_physical_lock);
    const uintptr_t first = g_physical.numbers(n);
    // A line every 16 GiB handed out: how far a run gets through the numbers.
    static uint64_t given = 0;
    const uint64_t before = given / (uint64_t(16) << 30);
    given += size;
    if (given / (uint64_t(16) << 30) != before || first < g_physical.next_page)
        log(Level::Info, kTarget,
            "physical pages: handed out so far " + std::to_string(given >> 30) + " GiB, " +
                std::to_string(g_physical.pages.size()) + " pages in use; the next numbers from " + std::to_string(first) +
                " of " + std::to_string(kNumbersEnd));
    g_physical.next_page = first + n * kFrames;
    for (size_t index = 0; index < n; ++index) {
        const uintptr_t number = first + index * kFrames;
        g_physical.pages.insert_or_assign(number, Page{section, std::nullopt});
        pages[index] = number;
    }
    return TRUE;
}

// Pages still mapped stay readable through their views until unmapped.
BOOL WINAPI xmem_free_physical_pages(size_t n, const uintptr_t* pages) {
    if (!pages) return FALSE;
    std::lock_guard guard(g_physical_lock);
    for (size_t i = 0; i < n; ++i) g_physical.pages.erase(pages[i]);
    return TRUE;
}

// Maps `n` pages at `address`, in place of what is mapped there; null `pages`
// unmaps. Returns `address`, or null if a page or the host fails.
__declspec(noinline) void* WINAPI xmem_map_physical_pages(void* address, size_t n, const uintptr_t* pages) {
    return map_physical_pages(address, n, pages, uintptr_t(_ReturnAddress()));
}

// One page at each address; null `pages`, or a page number 0, unmaps.
// Addresses that follow one another and are all mapped or all cleared go
// to the mapping as one run: one view for pages that also follow one another
// in their section, one call to take a run away. (A view per page made tens
// of thousands of views. A later change of one page of a run takes its view
// away whole and maps the rest again; a title thread touching the rest in
// that moment waits in the GPU side's fault handler.)
BOOL WINAPI xmem_map_physical_pages_scatter(void* const* addresses, size_t n, const uintptr_t* pages) {
    struct Ctx {
        void* const* addresses;
        size_t n;
        const uintptr_t* pages;
        BOOL result;
    } ctx{addresses, n, pages, FALSE};
    gpu::title_vm(
        [](void* c) {
            Ctx& x = *static_cast<Ctx*>(c);
            if (!x.addresses) return;
            auto address = [&](size_t i) { return uintptr_t(x.addresses[i]); };
            auto clear = [&](size_t i) { return !x.pages || x.pages[i] == 0; };
            if (vicious_hle_diagnostics()) {
                size_t runs = 0;
                for (size_t i = 0; i < x.n; ++i)
                    if (i == 0 || address(i) != address(i - 1) + kPage || clear(i) != clear(i - 1)) ++runs;
                vicious_gpu_vmcalls_mapping_note(0, 1);
                vicious_gpu_vmcalls_mapping_note(1, x.n);
                vicious_gpu_vmcalls_mapping_note(2, runs);
            }
            // The runs' calls are counted as the scattered mapping's.
            struct Scattering {
                Scattering() { t_in_scatter = true; }
                ~Scattering() { t_in_scatter = false; }
            } scattering;
            const Raised raised;
            // Pages shown already where the title maps them stay out of the runs
            // (a run with one inside would be taken away and mapped again whole).
            std::vector<bool> shown(x.n);
            {
                std::lock_guard guard(g_physical_lock);
                for (size_t i = 0; i < x.n; ++i)
                    shown[i] = !clear(i) && shown_already(g_physical, address(i), x.pages + i, 1);
            }
            size_t i = 0;
            while (i < x.n) {
                if (shown[i]) {
                    vicious_gpu_vmcalls_mapping_note(3, 1);
                    ++i;
                    continue;
                }
                size_t run = 1;
                while (i + run < x.n && !shown[i + run] && address(i + run) == address(i) + run * kPage &&
                       clear(i + run) == clear(i))
                    ++run;
                const uintptr_t* page = clear(i) ? nullptr : x.pages + i;
                if (!map_physical_pages(x.addresses[i], run, page, 0)) return;
                i += run;
            }
            x.result = TRUE;
        },
        &ctx);
    return ctx.result;
}

// The title's budget, and our process's commit as what it uses. No tools
// memory: a retail console. (All fields are filled whatever the flags ask
// for, and use is not split by bandwidth class.)
BOOL WINAPI xmem_get_working_set_statistics(uint32_t which, WorkingSet* out) {
    if (!out) return FALSE;
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof counters;
    K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, counters.cb);
    size_t gpu_optimal = 0, standard = 0;
    gpu::title_memory(&gpu_optimal, &standard);
    WorkingSet stats{};
    stats.title_limit = gpu_optimal + standard - g_transferred.load(std::memory_order_relaxed);
    stats.title_used = counters.PagefileUsage;
    stats.gpu_optimal_limit = gpu_optimal;
    // What the title is told, at the first asking and every 1,024th: "used" is
    // all the process has committed, the layer's own memory and the card's
    // included, so a title that budgets its streaming from these believes it
    // is far over its limit.
    static std::atomic<uint64_t> asked{0};
    const uint64_t a = asked.fetch_add(1, std::memory_order_relaxed);
    if (a % 1024 == 0)
        log(Level::Info, kTarget,
            "title memory: the title asked how much it uses asked=" + std::to_string(a + 1) + " which=" +
                std::to_string(which) + " limit_mb=" + std::to_string(stats.title_limit >> 20) + " used_mb=" +
                std::to_string(stats.title_used >> 20));
    *out = stats;
    return TRUE;
}

// Hands title memory (standard, in 2 MiB pages) to the system. The other
// transfers involve tools memory, which a retail console has none of.
BOOL WINAPI xmem_transfer_memory(uint32_t kind, size_t size) {
    constexpr uint32_t kTitleToSystem = 0;
    if (debugging()) debug("XMemTransferMemory: called kind=" + std::to_string(kind) + " size=" + std::to_string(size));
    if (size == 0) return TRUE;
    const size_t step = 2 * kMiB;
    if (size > SIZE_MAX - (step - 1)) return FALSE;
    size = (size + step - 1) / step * step;
    size_t gpu_optimal = 0, standard = 0;
    gpu::title_memory(&gpu_optimal, &standard);
    if (kind != kTitleToSystem) return FALSE;
    size_t was = g_transferred.load(std::memory_order_relaxed);
    for (;;) {
        if (was > SIZE_MAX - size || was + size > standard) return FALSE;
        if (g_transferred.compare_exchange_weak(was, was + size, std::memory_order_relaxed)) return TRUE;
    }
}

// The alias pool: a reserved page of a mapped view, accessed by the title,
// is committed. Whether the page is the pool's is read from the host's own
// record of it, with no lock: the table is held across a whole change of
// mapping, a wait for readers included, and a fault passed on while it is
// held is one no later handler serves. A reserved page of a mapped view,
// outside a change of mapping, is a page of the pool: only this module makes
// sections; a section committed whole has no reserved page; one made reserved
// has every page of a view committed before the change mapping it ends; and
// during a change a fault inside it is waited out by the GPU side's handler,
// registered later and so called first. The state test also leaves a
// committed page, whatever protection another part set on it, alone.
LONG WINAPI alias_pool_touched(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD& r = *info->ExceptionRecord;
    if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r.NumberParameters < 2 || r.ExceptionInformation[0] > 1)
        return EXCEPTION_CONTINUE_SEARCH;
    const uintptr_t at = r.ExceptionInformation[1];
    const uintptr_t page = at & ~uintptr_t(0xfff);
    struct Ctx {
        uintptr_t page;
        MEMORY_BASIC_INFORMATION info;
    } ctx{page, {}};
    const bool known = gpu::title_vq(
                           6,
                           [](void* c, uint64_t*, uint64_t*) -> int32_t {
                               Ctx& x = *static_cast<Ctx*>(c);
                               return VirtualQuery(reinterpret_cast<void*>(x.page), &x.info, sizeof x.info) != 0;
                           },
                           &ctx) != 0;
    if (!known || ctx.info.Type != MEM_MAPPED || ctx.info.State != MEM_RESERVE) return EXCEPTION_CONTINUE_SEARCH;
    // The pool's pages are never marked committed in their section (`commit`
    // returns at once for the pool), so none is left unset for it to trust.
    if (!VirtualAlloc(reinterpret_cast<void*>(page), 0x1000, MEM_COMMIT, PAGE_READWRITE))
        return EXCEPTION_CONTINUE_SEARCH;
    const uint64_t n = g_alias_pool_touched.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 8 || (n & (n - 1)) == 0)
        warn("alias pool: the title accessed its memory, the page committed n=" + std::to_string(n) + " at=" + hex(at) +
             " code=" + hex(uintptr_t(r.ExceptionAddress)) + " write=" + (r.ExceptionInformation[0] == 1 ? "true" : "false"));
    return EXCEPTION_CONTINUE_EXECUTION;
}

}  // namespace

// (Trial fire: this ground refuses. Null: all ground good.)
void xmem_test_refuses(bool (*refuses)(uintptr_t at, size_t len)) { g_refuses.store(refuses, std::memory_order_relaxed); }

void* xmem_keep_room() {
    if (void* const kept = g_room.load()) return kept;
    {
        AddressRequirements low{nullptr, reinterpret_cast<void*>(uintptr_t(UINT32_MAX)), 0};
        ExtendedParameter parameter{1, &low};
        g_low_room.store(virtual_alloc2()(GetCurrentProcess(), nullptr, kLowRoom, MEM_RESERVE, PAGE_NOACCESS, &parameter, 1));
        if (!g_low_room.load())
            warn("address room: no free range of " + std::to_string(kLowRoom / kMiB) + " MiB below 4 GiB at the start");
    }
    // At the top of the title's addresses, away from where the system places
    // its requests; anywhere among them where that is taken.
    for (const uintptr_t lowest : {uintptr_t(1) << 39, uintptr_t(1) << 32}) {
        AddressRequirements requirements{reinterpret_cast<void*>(lowest),
                                         reinterpret_cast<void*>((uintptr_t(1) << 40) - 1), 2 * kMiB};
        ExtendedParameter parameter{1, &requirements};
        if (void* const at = virtual_alloc2()(GetCurrentProcess(), nullptr, kRoom, MEM_RESERVE, PAGE_NOACCESS,
                                              &parameter, 1)) {
            g_room.store(at);
            return at;
        }
    }
    warn("address room: no free range of " + std::to_string(kRoom / kMiB) + " MiB for the title's largest block");
    return nullptr;
}

// ---- the title's own frees of address space ----

// Tells whether an address lies in memory of our allocator (none: not asked).
std::atomic<int32_t (*)(uintptr_t)> g_own_memory{nullptr};

// Whether [at, at + size) (0: the piece Windows has at `at`) holds memory of
// our allocator. It lies in the same address space as what the title reserves
// itself, so a range the title frees twice can be ours by the second time.
bool holds_own_memory(uintptr_t at, size_t size) {
    const auto own = g_own_memory.load(std::memory_order_acquire);
    if (!own || !at) return false;
    if (size == 0) {
        MEMORY_BASIC_INFORMATION info{};
        if (VirtualQuery(reinterpret_cast<void*>(at), &info, sizeof info) == 0 || info.State == MEM_FREE) return false;
        size = info.RegionSize;
    }
    // Our allocator takes its memory in pieces of far more than 64 KiB.
    const size_t step = std::max<size_t>(64u << 10, size / 1024);
    for (size_t i = 0; i < size; i += step)
        if (own(at + i)) return true;
    return own(at + size - 1) != 0;
}

// The title's VirtualFree: passed on, but for a range that is our
// allocator's, which is refused: Windows would take it away from under
// objects of ours. Also names the release of a reservation of physical pages
// that is in pieces by then, of which Windows lets go of the first only.
BOOL WINAPI virtual_free(void* at, size_t size, DWORD kind) {
    using F = BOOL(WINAPI*)(void*, size_t, DWORD);
    static const F f = host<F>("kernel32.dll", "VirtualFree");
    const uintptr_t from = uintptr_t(at);
    if (holds_own_memory(from, size)) {
        static std::atomic<uint64_t> times{0};
        const uint64_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
        if ((n & (n - 1)) == 0)
            warn("VirtualFree: the title freed memory of ours, refused count=" + std::to_string(n) + " at=" + hex(from) +
                 " size=" + std::to_string(size) + " kind=" + hex(kind));
        SetLastError(ERROR_INVALID_ADDRESS);
        return FALSE;
    }
    if (kind == MEM_RELEASE && size == 0) {
        size_t whole = 0;
        {
            std::lock_guard guard(g_physical_lock);
            const auto it = g_physical.reservations.find(from);
            if (it != g_physical.reservations.end()) whole = it->second;
        }
        MEMORY_BASIC_INFORMATION info{};
        if (whole != 0 && VirtualQuery(at, &info, sizeof info) != 0 && info.RegionSize < whole) {
            static std::atomic<uint64_t> times{0};
            const uint64_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
            if (n <= 8 || (n & (n - 1)) == 0)
                log(Level::Info, kTarget, "VirtualFree: the title released a reservation that is in pieces count=" + std::to_string(n) +
                          " at=" + hex(from) + " reserved=" + std::to_string(whole) +
                          " first_piece=" + std::to_string(info.RegionSize) + " state=" + hex(info.State));
        }
    }
    return f(at, size, kind);
}

const Module& xmem_module() {
    static const Module m{
        "xmem",
        {"xmem.dll", "api-ms-win-core-memory-*", "kernel32.dll", "kernelbase.dll"},
        {
            exported("VirtualFree", virtual_free),
            exported("XMemAlloc", ct::timed<&xmem_alloc, ct::Group::Memory>),
            exported("XMemFree", ct::timed<&xmem_free, ct::Group::Memory>),
            exported("XMemAllocDefault", ct::timed<&xmem_alloc_default, ct::Group::Memory>),
            exported("XMemFreeDefault", ct::timed<&xmem_free_default, ct::Group::Memory>),
            exported("XMemIsToolsMemAvailable", ct::timed<&xmem_is_tools_mem_available, ct::Group::Memory>),
            exported("XMemAllocatePhysicalPages", ct::timed<&xmem_allocate_physical_pages, ct::Group::Memory>),
            exported("XMemFreePhysicalPages", ct::timed<&xmem_free_physical_pages, ct::Group::Memory>),
            exported("XMemMapPhysicalPages", ct::timed<&xmem_map_physical_pages, ct::Group::Memory>),
            exported("XMemMapPhysicalPagesScatter", ct::timed<&xmem_map_physical_pages_scatter, ct::Group::Memory>),
            exported("XMemVirtualAlloc", ct::timed<&xmem_virtual_alloc, ct::Group::Memory>),
            exported("XMemVirtualQuery", ct::timed<&xmem_virtual_query, ct::Group::Memory>),
            exported("XMemGetWorkingSetStatistics", ct::timed<&xmem_get_working_set_statistics, ct::Group::Memory>),
            exported("XMemTransferMemory", ct::timed<&xmem_transfer_memory, ct::Group::Memory>),
        },
    };
    return m;
}

}  // namespace vicious::hle

using namespace vicious::hle;

extern "C" {

void vicious_hle_xmem_own_memory(int32_t (*holds)(uintptr_t address)) { g_own_memory.store(holds, std::memory_order_release); }

// For our own callers (the app's reservations, the GPU side's allocator).
void* vicious_hle_xmem_virtual_alloc(void* base, size_t size, uint32_t kind, uint64_t flags, uint32_t protect) {
    return xmem_virtual_alloc(base, size, kind, flags, protect);
}
void* vicious_hle_xmem_alloc(size_t size, uint64_t attributes) { return xmem_alloc(size, attributes); }
void vicious_hle_xmem_free(void* address, uint64_t attributes) { xmem_free(address, attributes); }

// The title's alias pool is the allocation of `count` physical pages (the
// count the build's hooks gave the title). Its targets and buffers live on
// the card only and nothing reads or writes their bytes in title memory, so
// its pages are a reserved section whose views stay uncommitted: addresses
// for the title to place resources at, and no memory. An access there all
// the same commits its page, with a warning that counts them. Called before
// the title runs.
void vicious_hle_xmem_alias_pool_pages(size_t count) {
    g_alias_pool_pages.store(count, std::memory_order_relaxed);
    static std::once_flag once;
    std::call_once(once, [] { AddVectoredExceptionHandler(1, alias_pool_touched); });
}

// Each 64 KiB page of [from, to) a view shows now, as its address and the
// physical page it shows (its section and its place there), for the alias
// pool's layout and its diagnostics line. 0, with nothing listed, while a
// mapping call holds the table: the askers hold locks of the GPU side's and
// do not wait (a mapping call waits for the title memory's readers under
// the table's lock).
int32_t vicious_hle_xmem_mapped_pages(uintptr_t from, uintptr_t to,
                                      void (*push)(void* context, uintptr_t at, uintptr_t section, size_t index),
                                      void* context) {
    std::unique_lock guard(g_physical_lock, std::try_to_lock);
    if (!guard.owns_lock()) return 0;
    const Physical& physical = g_physical;
    uintptr_t first = from;
    {
        auto it = physical.views.upper_bound(from);
        if (it != physical.views.begin()) {
            --it;
            if (it->first + it->second.len > from) first = it->first;
        }
    }
    for (auto it = physical.views.lower_bound(first); it != physical.views.end() && it->first < to; ++it) {
        const uintptr_t base = it->first;
        const size_t len = it->second.len;
        const uintptr_t section = uintptr_t(it->second.slice.section.get());
        uintptr_t at = base < from ? base + (from - base + kPage - 1) / kPage * kPage : base;
        for (; at < std::min(base + len, to); at += kPage) push(context, at, section, it->second.slice.index + (at - base) / kPage);
    }
    return 1;
}

// Where [address, address + len) is shown from, when views back to back show
// all of it from one section committed whole that is not the alias pool's,
// its pages in the section's order (one view, or several the title mapped
// one after another, as a heap over reservations of its own): the section's
// serial, its bytes and the range's offset in it, and with `handle` set a
// handle of the section the caller owns (duplicated here, under the table's
// lock, so the section cannot go in between). 1 then; -1 while a mapping
// call holds the table (the caller may ask again); else why not: 0 no view
// at its start, -2 a gap with no view, -3 views of several sections, -4 the
// section's pages out of order, -5 the alias pool's or a section not
// committed whole.
int32_t vicious_hle_xmem_shown_from(uintptr_t address, size_t len, uint64_t* serial, uint64_t* size, uint64_t* offset,
                                    void** handle) {
    if (!len || !serial || !size || !offset) return 0;
    std::unique_lock guard(g_physical_lock, std::try_to_lock);
    if (!guard.owns_lock()) return -1;
    const Physical& physical = g_physical;
    auto it = physical.views.upper_bound(address);
    if (it == physical.views.begin()) return 0;
    --it;
    const uintptr_t base = it->first;
    const View& view = it->second;
    if (address - base >= view.len) return 0;
    const Section& section = *view.slice.section;
    if (section.pool || !section.whole) return -5;
    // The views after it, back to back, of the same section, its places in
    // order.
    const uintptr_t end = address + len;
    uintptr_t at = base + view.len;
    size_t place = view.slice.index + view.len / kPage;
    for (auto next = std::next(it); at < end; ++next) {
        if (next == physical.views.end() || next->first != at) return -2;
        if (next->second.slice.section.get() != &section) return -3;
        if (next->second.slice.index != place) return -4;
        at += next->second.len;
        place += next->second.len / kPage;
    }
    if (handle) {
        HANDLE own = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), section.handle, GetCurrentProcess(), &own, 0, FALSE,
                             DUPLICATE_SAME_ACCESS))
            return 0;
        *handle = own;
    }
    *serial = section.serial;
    *size = section.size;
    *offset = uint64_t(view.slice.index) * kPage + (address - base);
    return 1;
}

uint64_t vicious_hle_xmem_mapping_us(void) { return g_mapping_us.load(std::memory_order_relaxed); }

}  // extern "C"
