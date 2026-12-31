// Which title memory the title wrote since a host copy took it (decision
// 0007, "Copies of title memory"). The runtime reserves title GPU memory
// with write watching (xmem), so the kernel keeps a dirty bit per 4 KiB
// page; asking for a range's written pages also clears them. Host copies of
// the same memory can overlap (nested buffers, textures in buffers), so
// what one asks is kept here for the others: a journal of each page's last
// write, numbered by the asking.
//
// Physical-page views (xmem's sections) cannot be write-watched. There a
// copy leaves each 64 KiB block it took read-only, and our vectored handler
// takes the first write to it: it notes the block as written and gives the
// write access back. The runtime tells us when it maps or unmaps views
// (watch_remapped), which resets their protection. Blocks found wholly
// uncommitted are skipped while they remain so; one query can confirm a
// whole region, including ordinary reservations between views.
//
// A system call writing into a guarded block fails (none is known to).
//
// One journal lock, not stripes by address: in the long run of 2026-12-09
// (3,802 frame lines) threads waited 0.0 ms a frame for it in every line,
// and the guards' lock 0.0-0.3 ms. Stripes would also let a thread see a
// kernel reset another thread has made but not yet noted.
#include "gpu/mirror/changed.h"
#include "core/clock.h"
#include "gpu/mirror/shared.h"
#include "bridge/gputexevents.h"

#include <array>
#include <condition_variable>
#include <map>
#include <set>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::watch";
constexpr const char* CALLS_TARGET = "vicious_gpu::watch::calls";

// The unit tracked and copied: 64 KiB, the console's page (the kernel's
// 4 KiB pages fold into it). Finer units made the checks of the world's big
// buffers cost more than the copies they saved.
constexpr size_t PAGE = WATCH_PAGE;
// The kernel's page, the unit of its answers.
constexpr size_t KERNEL_PAGE = 4096;
// Guarded blocks of view memory.
constexpr size_t BLOCK = PAGE;

constexpr DWORD WRITE_WATCH_RESET = 1;

using Lock = std::unique_lock<std::mutex>;
constexpr auto RELAXED = std::memory_order_relaxed;

size_t div_ceil(size_t a, size_t b) { return a / b + (a % b != 0); }
size_t sat_add(size_t a, size_t b) { return a > SIZE_MAX - b ? SIZE_MAX : a + b; }

using core::micros_since;

void atomic_min(std::atomic<size_t>& a, size_t v) {
    size_t cur = a.load(RELAXED);
    while (v < cur && !a.compare_exchange_weak(cur, v, RELAXED)) {
    }
}
using core::raise_to;

// Pond of mammoth leafs (xmem's large_alloc). Kernel names whole mammoth leaf for one scratch in it, or no scratch at
// all; so each leaf of ours in it that somebody grunts for is told apart by sum of its pebbles.
constexpr size_t MAMMOTH = (size_t(2) << 20) / PAGE;
struct Pond {
    struct Leaf {
        LastUpload::Sum sum{};
        // Turn it was sniffed, 0 never; and if it differed that sun.
        uint64_t seen = 0;
        bool fresh = false;
    };
    size_t first, last;
    // Turn kernel tail named each mammoth leaf.
    std::vector<uint64_t> told;
    std::vector<Leaf> leafs;
    bool watched = true;
};

struct Journal {
    // Numbers the askings; 0 is "never".
    uint64_t asked = 0;
    // Page number -> the asking that last found it written.
    std::map<size_t, uint64_t> written;
    // Room for the kernel's answer.
    std::vector<ULONG_PTR> found;
    // Page ranges asked ahead for a submission's refreshes (watch_ask_ahead)
    // and the asking that did: writes answers for a range inside one from
    // the journal, without another kernel call.
    std::vector<Range> ahead;
    // Once ahead is sorted by its starts (settle_ahead): of each, the
    // furthest end of it and those before it. Of another length than ahead
    // while ahead grows: ahead is looked through one by one then.
    std::vector<size_t> reach;
    uint64_t ahead_asked = 0;
    // The ahead asking stands for a whole submission (watch_ask_once): no
    // other ahead asking is made, and ahead stays, until watch_ask_once_end.
    bool kept = false;
    std::vector<Pond> ponds;
    uint64_t turns = 0;
};

std::mutex journal_mutex_;
Journal journal_;

// Ranges of one submission closer than this are asked about together:
// walking the pages between them costs less than another kernel call (a
// call that resets written pages costs 30-70 microseconds whatever the
// range).
constexpr size_t AHEAD_GAP = (size_t(8) << 20) / PAGE;
// The most one asking covers (its answer needs 8 bytes per 4 KiB page).
constexpr size_t AHEAD_MAX = (size_t(1) << 30) / PAGE;

struct Guards {
    // Blocks we made read-only.
    std::set<size_t> guarded;
    // Of those, the ones not written since a copy took them.
    std::set<size_t> clean;
    // Blocks already copied as zeros. While they remain wholly uncommitted,
    // the copy can skip hundreds of MB of failing kernel reads per world
    // frame.
    std::set<size_t> absent;
    // Other addresses of guarded blocks' bytes, made read-only with them:
    // alias block -> the guarded blocks whose bytes it shows. The title maps
    // some physical pages twice and writes them through the other address
    // (Bink decodes its video planes 0x600000000 below the textures the GPU
    // samples); guarding only the texture's address saw none of those
    // writes, and the planes changed only at the hash every eighth frame
    // (three decode slots shown in turn, two of them stale).
    std::map<size_t, std::set<size_t>> alias;
    // Guarded block -> its alias blocks (the reverse of alias).
    std::map<size_t, std::set<size_t>> alias_of;
    // Blocks found to be view memory by a guarding, kept until the runtime
    // maps or unmaps them (watch_remapped).
    std::set<size_t> views;
};

std::mutex guards_mutex_;
Guards guards_;

// A guarding walks only the runs of the range's blocks that are not clean
// (guard_view), and the journal finds the asked run that holds a range by a
// binary search over the runs sorted by start (holds_ahead): a frame can ask
// about some 150,000 blocks, nearly all clean, and a submission's askings
// look through hundreds of asked runs thousands of times.

// The runs of blocks of [first, last) not in `clean`, each [from, to): `to`
// is a clean block or `last`.
std::vector<Range> runs_not_clean(const std::set<size_t>& clean, size_t first, size_t last) {
    std::vector<Range> runs;
    size_t at = first;
    for (auto it = clean.lower_bound(first); it != clean.end() && *it < last; ++it) {
        if (*it > at) runs.emplace_back(at, *it);
        at = *it + 1;
    }
    if (at < last) runs.emplace_back(at, last);
    return runs;
}

// The other addresses of a guarded block's bytes. The title shows some
// physical pages at more than one address and writes them through one the
// copy did not take (Guards::alias); the runtime's own writes into physical
// pages are told at every address they show at (xmem's written), so only
// the title's threads' writes are in question. Every other address of a
// guarded block is made read-only too, and a write through one faults and
// marks the block written (protect_aliases): one more protection change
// per alias when the block is guarded, and per alias when it is written.

// Since the start: blocks found to have other views when they were guarded
// (those views were made read-only), guarded blocks noted written because a
// view of their bytes was mapped (watch_views_mapped), and pages left to one
// view because they have more than WATCH_MANY_VIEWS.
std::atomic<uint64_t> aliases_[3];

// Since the last frame-rate line: the time threads waited for the guards'
// lock and the journal's (microseconds), and the waits of 100 us or more.
std::atomic<uint64_t> lock_waits_[4];

// The lock's guard, the wait counted in lock_waits_ (which: 0 the guards,
// 1 the journal) when it is not free at once.
Lock locked(std::mutex& m, size_t which) {
    Lock g(m, std::try_to_lock);
    if (!g.owns_lock()) {
        auto started = std::chrono::steady_clock::now();
        StallNote noted(which == 0 ? Doing::GuardsLock : Doing::JournalLock, 0);
        g.lock();
        uint64_t us = micros_since(started);
        lock_waits_[which].fetch_add(us, RELAXED);
        if (us >= 100) lock_waits_[2 + which].fetch_add(1, RELAXED);
    }
    stall_took(which);
    return g;
}

// Every take of the guards' lock that may change them counts here
// (guards()); a take only to look at them does not (guards_look()). A
// thread's note that a block is no known view stands while the count has not
// moved (known_view_now).
std::atomic<uint64_t> guards_gen_{1};
Lock guards() {
    Lock g = locked(guards_mutex_, 0);
    guards_gen_.fetch_add(1, std::memory_order_release);
    return g;
}
Lock guards_look() { return locked(guards_mutex_, 0); }
Lock journal() { return locked(journal_mutex_, 1); }

// Whether block is known view memory: memory found to be a view stays known
// as one until the runtime changes its mapping.
//
// Physical-page views cannot be write-watched, so every asking of the
// kernel about one fails, and a failing asking costs as much as one that
// answers: under Wine it waits for the lock over the process's memory map,
// which the title's changes of mapping hold (about a millisecond each in
// the world, vmcalls). A texture in view memory was asked about twice
// before its guards were looked at, at every submission that samples it; a
// submission's one asking split runs holding a view in halves until they
// failed alone. So a range whose first block is a known view goes straight
// to the guards (or is answered "not write-watched"), and is left out of
// the askings ahead; nothing else changes: the guards decide what was
// written, as they did after the failing askings.
//
// What is known: blocks a guarding took as a view (by the guards' own
// notes, or is_view), and blocks the guards hold read-only or absent. What
// forgets: watch_remapped over the block. If a block known as a view became
// write-watched memory without the runtime telling us, it is guarded
// instead of watched: writes by the title's threads still fault and are
// noted, and the kernel's are opened by watch_kernel_write_begins.
bool known_view(const Guards& g, size_t block) {
    return g.views.contains(block) || g.guarded.contains(block) || g.absent.contains(block);
}

// known_view without the guards'
// lock where this thread found the block no known view and the guards have
// not been changed since (four blocks a thread, by the low bits). The answer
// is the one the lock would give; known_view only spares a kernel asking that
// would fail, so an answer a change makes old costs that asking and nothing
// else.
thread_local std::array<std::pair<size_t, uint64_t>, 4> not_view_{};

bool known_view_now(size_t block) {
    const auto& noted = not_view_[block & 3];
    if (noted.first == block && noted.second == guards_gen_.load(std::memory_order_acquire)) return false;
    Lock lock = guards_look();
    const bool known = known_view(guards_, block);
    if (!known) not_view_[block & 3] = {block, guards_gen_.load(std::memory_order_relaxed)};
    return known;
}

size_t count_in(const std::set<size_t>& s, size_t first, size_t last) {
    return size_t(std::distance(s.lower_bound(first), s.lower_bound(last)));
}

#ifdef VICIOUS_DIAGNOSTICS
// Since the last frame line: the kernel askings that took a millisecond or
// more, their microseconds, and the longest asking's. An asking walks page
// tables, some ten microseconds for most ranges; in one run the 2,644
// askings of a frame took 219 ms in the lines where the pass over the
// heap's views ran long, 25-50 ms in the others. These numbers say whether
// a few askings wait for something or all of them are slow.
std::atomic<uint64_t> slow_[3];

void slow(uint64_t us) {
    if (us >= 1000) {
        slow_[0].fetch_add(1, RELAXED);
        slow_[1].fetch_add(us, RELAXED);
    }
    raise_to(slow_[2], us);
}

// ---- every call of the kernel's write watch by the page range it asked ----
//
// So the calls a report counts are named: each range by the host copies'
// spans asked in it and the creation each lies in.
using CallKey = std::tuple<uint8_t, size_t, size_t, bool>;
std::mutex calls_mutex_;
// (site, first page, last page, failed) -> calls since the last report.
std::map<CallKey, uint64_t> calls_;
// (first page, last page) -> the spans (start, end) of the host copies
// asked about in that range since the last report (at most SPANS_KEPT),
// and whether others were left out.
std::mutex covered_mutex_;
std::map<Range, std::pair<std::set<Range>, bool>> covered_;
constexpr size_t SPANS_KEPT = 4;

void calls_note(uint8_t site, size_t first, size_t last, bool failed) {
    std::lock_guard g(calls_mutex_);
    calls_[CallKey{site, first, last, failed}]++;
}

// A host copy's span [start, end) was asked about in the kernel call over
// pages [first, last).
void calls_covered(size_t first, size_t last, size_t start, size_t end) {
    std::lock_guard g(covered_mutex_);
    auto& [spans, more] = covered_[Range{first, last}];
    if (spans.size() < SPANS_KEPT || spans.contains(Range{start, end})) spans.insert(Range{start, end});
    else more = true;
}

// The spans of an asking ahead, each under the page range of ahead (the
// kernel calls that asking made) that holds it.
void calls_covering(const std::vector<Range>& ahead, std::span<const Range> ranges) {
    for (auto [start, end] : ranges) {
        if (start >= end) continue;
        size_t first = start / PAGE, last = div_ceil(end, PAGE);
        for (auto [a, b] : ahead) {
            if (a <= first && last <= b) {
                calls_covered(a, b, start, end);
                break;
            }
        }
    }
}

// A span in words: its start and size, and the creation it lies in (the
// buffer objects' record: start, size, flags, what became of it, its
// creator), or none.
std::string span_words(size_t start, size_t end) {
    std::string at = std::format("{:#x}+{:#x}", start, end - start);
    vicious_gpu_seen_desc d{};
    if (!vicious_gpu_seen_holding(start, &d)) return at + ", in no creation";
    std::string words = sink_to_string(
        [&](vicious_gpu_text_sink sink, void* ctx) { vicious_gpu_seen_words(&d, 0, sink, ctx); });
    if (d.start == start && d.len == end - start) return std::format("{}, the creation of {}", at, words);
    return std::format("{}, in the creation of {}", at, words);
}

// Blocks of write-watched memory made read-only after a refresh took them,
// with the protection they had, only so that the first write to each is a
// fault whose writer can be named (writers_observing). Nothing a copy holds
// depends on them.
std::mutex observed_mutex_;
std::map<size_t, DWORD> observed_;

// Guard faults taken per block since the start.
std::mutex faulted_mutex_;
std::map<size_t, uint64_t> faulted_;

// Gives the blocks of [start, end) made read-only by watch_observe their
// protection back; whether any was.
bool unobserve(size_t start, size_t end) {
    if (!writers_observing()) return false;
    std::lock_guard o(observed_mutex_);
    std::vector<std::pair<size_t, DWORD>> blocks;
    for (auto it = observed_.lower_bound(start / BLOCK), last = observed_.lower_bound(div_ceil(end, BLOCK));
         it != last; ++it)
        blocks.emplace_back(it->first, it->second);
    for (auto [block, protection] : blocks) {
        observed_.erase(block);
        DWORD old = 0;
        // Title memory; only its protection changes.
        VirtualProtect(reinterpret_cast<void*>(block * BLOCK), BLOCK, protection, &old);
    }
    return !blocks.empty();
}
#endif

// A query of the memory at at, timed with the layer's other memory calls.
SIZE_T query(size_t at, MEMORY_BASIC_INFORMATION& info) {
    uint64_t started = vm_clock();
    SIZE_T n = VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof info);
    vm_count_since(Vm::Query, started);
    return n;
}

// A protection change of [at, at + len), timed; true if it was set.
bool protect_range(size_t at, size_t len, DWORD protection) {
    DWORD old = 0;
    uint64_t started = vm_clock();
    // Title view memory; only its protection changes.
    BOOL ok = VirtualProtect(reinterpret_cast<void*>(at), len, protection, &old);
    vm_count_since(Vm::Protect, started);
    return ok != 0;
}

// The kernel's written pages of pages [first, last) into j.found, reset;
// count in: room, out: pages. 0 if answered.
UINT ask_watch(Journal& j, size_t first, size_t last, ULONG_PTR& count) {
    DWORD granularity = 0;
    uint64_t started = vm_clock();
    // The answer buffer holds count entries.
    UINT r = GetWriteWatch(WRITE_WATCH_RESET, reinterpret_cast<void*>(first * PAGE), (last - first) * PAGE,
                           reinterpret_cast<PVOID*>(j.found.data()), &count, &granularity);
    vm_count_since(r == 0 ? Vm::Watch : Vm::WatchFailed, started);
    return r;
}

// The end (exclusive) of the whole uncommitted blocks starting at block.
size_t uncommitted_end(size_t block) {
    VqTimer vq(VQ_WATCH_UNCOMMITTED_END);  // VICIOUS_SUBMIT_SPLIT
    MEMORY_BASIC_INFORMATION info{};
    SIZE_T n = query(block * BLOCK, info);
    if (n != 0 && (info.State == MEM_RESERVE || info.State == MEM_FREE))
        return sat_add(size_t(info.BaseAddress), info.RegionSize) / BLOCK;
    return block;
}

// Whether [start, end) is view memory. The title's views lie in
// placeholders, mapped and unmapped block by block as it streams, so a
// range can begin in a block that is not mapped right now: the first pages
// of the range that are there decide. A range with nothing there counts as
// a view (its blocks are noted absent, and looked at again when the runtime
// maps them).
//
// Looking at the first address only took such a range for "not a view":
// its copy was marked not watched for good and copied whole at every
// refresh, around its unmapped pages (one run: 300 such ranges, 570 MB
// copied a frame for them, 255 copies a frame reading around holes).
bool is_view(size_t start, size_t end) {
    VqTimer vq(VQ_WATCH_IS_VIEW);  // VICIOUS_SUBMIT_SPLIT
    size_t at = start;
    for (;;) {
        MEMORY_BASIC_INFORMATION info{};
        if (query(at, info) == 0) return false;
        if (info.Type == MEM_MAPPED) return true;
        // Committed memory that is no view (the title's heaps, ours).
        if (info.State == MEM_COMMIT) return false;
        // A hole (a placeholder, or free): on to what follows it.
        size_t next = sat_add(size_t(info.BaseAddress), info.RegionSize);
        if (next <= at || next >= end) return true;
        at = next;
    }
}

// Whether at is committed memory that can be read now, or written with
// write (read-only memory is another handler's: a guard's).
bool accessible(size_t at, bool write) {
    VqTimer vq(VQ_WATCH_ACCESSIBLE);  // VICIOUS_SUBMIT_SPLIT
    MEMORY_BASIC_INFORMATION info{};
    SIZE_T n = VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof info);
    bool can = false;
    switch (info.Protect) {
        case PAGE_READWRITE:
        case PAGE_EXECUTE_READWRITE: can = true; break;
        case PAGE_READONLY:
        case PAGE_EXECUTE_READ: can = !write; break;
        default: break;
    }
    return n != 0 && info.State == MEM_COMMIT && can;
}

// Whether at is committed read-write memory now.
bool writable(size_t at) {
    VqTimer vq(VQ_WATCH_WRITABLE);  // VICIOUS_SUBMIT_SPLIT
    MEMORY_BASIC_INFORMATION info{};
    SIZE_T n = VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof info);
    return n != 0 && info.State == MEM_COMMIT && info.Protect == PAGE_READWRITE;
}

std::vector<size_t> aliases_of_block(size_t address) {
    std::vector<size_t> out;
    vicious_gpu_titleviews_aliases(
        address, [](void* ctx, size_t a) { static_cast<std::vector<size_t>*>(ctx)->push_back(a); }, &out);
    return out;
}

// Sets one block's protection; true if it was set.
bool set_block(size_t block, DWORD protection) { return protect_range(block * BLOCK, BLOCK, protection); }

// Sets blocks [from, to)'s protection in one call; true if it was set.
bool set_blocks(size_t from, size_t to, DWORD protection) {
    return protect_range(from * BLOCK, (to - from) * BLOCK, protection);
}

// Blocks the title's own code has a stack in: a block made read-only under
// one ends the process with no word at the next push (Windows has nowhere to
// put the fault). They are learnt from the threads that write to guarded
// blocks (stack_seen) and never guarded, so they are copied anew each time.
std::array<std::atomic<size_t>, 64> stack_blocks_{};
std::atomic<size_t> stacks_{0};

void stack_seen(size_t rsp) {
    // (a thread's or a fiber's own stack is no memory of the title's)
    const auto* const tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
    if (rsp >= size_t(tib->StackLimit) - BLOCK && rsp < size_t(tib->StackBase)) return;
    for (const size_t block : {rsp / BLOCK - 1, rsp / BLOCK}) {
        const size_t n = std::min(stacks_.load(std::memory_order_acquire), stack_blocks_.size());
        bool known = false;
        for (size_t i = 0; i < n; i++) known = known || stack_blocks_[i].load(RELAXED) == block;
        if (known) continue;
        // (under the guards' lock: one writer)
        if (n < stack_blocks_.size()) {
            stack_blocks_[n].store(block, RELAXED);
            stacks_.store(n + 1, std::memory_order_release);
        }
        if (n == 0)
            logf(Level::Info, TARGET, "guards: a stack of the title's own lies in its memory at {:#x}: never made read-only", rsp);
    }
}

bool holds_stack(size_t block) {
    const size_t n = stacks_.load(std::memory_order_acquire);
    for (size_t i = 0; i < n; i++)
        if (stack_blocks_[i].load(RELAXED) == block) return true;
    return false;
}

// Makes the other addresses of the guarded blocks among [from, to)
// read-only too (Guards::alias), so that a write through any of them faults
// and marks the block written.
void protect_aliases(Guards& g, size_t from, size_t to) {
    for (size_t block = from; block < to; block++) {
        if (!g.guarded.contains(block)) continue;
        auto aliases = aliases_of_block(block * BLOCK);
        if (aliases.size() >= WATCH_MANY_VIEWS) {
            aliases_[2].fetch_add(1, RELAXED);
            continue;
        }
        if (!aliases.empty() && !g.alias_of.contains(block)) aliases_[0].fetch_add(1, RELAXED);
        for (size_t alias : aliases) {
            size_t a = alias / BLOCK;
            // Read-only already: guarded itself, or an alias of another.
            bool read_only = g.guarded.contains(a) || g.alias.contains(a);
            if (!read_only && (holds_stack(a) || !set_block(a, PAGE_READONLY))) continue;
            g.alias[a].insert(block);
            g.alias_of[block].insert(a);
        }
    }
}

// Forgets the alias links of guarded block block, giving write access back
// to aliases that guard nothing else (and are not guarded blocks). The
// number of aliases whose protection changed.
size_t release_aliases(Guards& g, size_t block) {
    size_t opened = 0;
    auto links = g.alias_of.find(block);
    if (links == g.alias_of.end()) return 0;
    std::set<size_t> aliases = std::move(links->second);
    g.alias_of.erase(links);
    for (size_t a : aliases) {
        auto shown = g.alias.find(a);
        if (shown == g.alias.end()) continue;
        shown->second.erase(block);
        if (shown->second.empty()) {
            g.alias.erase(shown);
            if (!g.guarded.contains(a)) opened += set_block(a, PAGE_READWRITE) ? 1 : 0;
        }
    }
    return opened;
}

// Makes blocks [from, to) read-only and notes them guarded and clean; block
// by block if they span views, leaving out any that fail, and noting those
// not committed (unmapped) absent.
void protect(Guards& g, size_t from, size_t to) {
    VICIOUS_GPU_ZONE("guards: protect blocks");
    auto note = [&](size_t a, size_t b) {
        for (size_t block = a; block < b; block++) {
            g.guarded.insert(block);
            g.clean.insert(block);
        }
    };
    bool stacks = false;
    if (stacks_.load(RELAXED) != 0)
        for (size_t block = from; block < to && !stacks; block++) stacks = holds_stack(block);
    if (!stacks && set_blocks(from, to, PAGE_READONLY)) {
        note(from, to);
    } else {
        for (size_t block = from; block < to; block++) {
            if (stacks && holds_stack(block)) continue;
            if (set_block(block, PAGE_READONLY)) note(block, block + 1);
            else if (block < uncommitted_end(block)) g.absent.insert(block);
        }
    }
    protect_aliases(g, from, to);
}

// open's notes; the blocks to give write access back to are put in to_open.
bool open_into(Guards& g, size_t start, size_t end, std::vector<size_t>& to_open) {
    size_t first = start / BLOCK, last = div_ceil(end, BLOCK);
    std::vector<size_t> blocks(g.guarded.lower_bound(first), g.guarded.lower_bound(last));
    // Aliases in the range: the guarded blocks whose bytes they show are
    // written as well.
    for (auto it = g.alias.lower_bound(first), to = g.alias.lower_bound(last); it != to; ++it)
        blocks.insert(blocks.end(), it->second.begin(), it->second.end());
    bool opened = false;
    for (size_t block : blocks) {
        if (g.guarded.erase(block)) {
            g.clean.erase(block);
            // A block we made read-only.
            to_open.push_back(block);
            opened = true;
        }
        // Written: its aliases need no guard until it is guarded again.
        // Leaving them guarded for a write of ours at the block's own
        // address made the relay's protection changes fewer (one run: about
        // 7,000 a frame to 2,000-2,900) but their time did not fall: the
        // calls it saved were the cheap ones.
        opened |= release_aliases(g, block) > 0;
    }
    return opened;
}

// Gives write access back to to_open (blocks open_into took off the
// guards), one protection change per run of adjoining blocks.
void open_blocks(std::vector<size_t>& to_open) {
    VICIOUS_GPU_ZONE("guards: open blocks");
    if (to_open.empty()) return;
    std::sort(to_open.begin(), to_open.end());
    to_open.erase(std::unique(to_open.begin(), to_open.end()), to_open.end());
    size_t i = 0;
    while (i < to_open.size()) {
        size_t k = i + 1;
        while (k < to_open.size() && to_open[k] == to_open[k - 1] + 1) k++;
        // One call for the run; block by block if it spans views and fails
        // (as protect does when it guards).
        if (!set_blocks(to_open[i], to_open[k - 1] + 1, PAGE_READWRITE)) {
            for (size_t b = i; b < k; b++) set_block(to_open[b], PAGE_READWRITE);
        }
        i = k;
    }
}

// Gives write access back to the guarded blocks of [start, end) and notes
// them written; true if any was guarded. Under the guards' lock.
bool open(Guards& g, size_t start, size_t end) {
    std::vector<size_t> to_open;
    bool opened = open_into(g, start, end, to_open);
    open_blocks(to_open);
    return opened;
}

// ---- the handler of writes to guarded blocks ----

LONG CALLBACK on_write(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD* r = info->ExceptionRecord;
    constexpr ULONG_PTR WRITE = 1;
    if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->NumberParameters < 2 ||
        r->ExceptionInformation[0] != WRITE)
        return EXCEPTION_CONTINUE_SEARCH;
    size_t at = size_t(r->ExceptionInformation[1]);
    StallNote noted(Doing::Handler, at);
    // Held across both checks: another thread may have opened the block
    // since this one faulted, and a copy may have guarded it again since
    // (then it is ours again, not read-only for some other reason).
    Lock g = guards();
#ifdef VICIOUS_DIAGNOSTICS
    // A block read-only only to name its writer (watch_observe): it has its
    // protection back; a guard on it is still opened below. Under the
    // guards' lock, which watch_observe holds while it makes blocks
    // read-only: asked before it, a thread that waited here for the lock
    // found the block made read-only again behind its answer, by a refresh
    // that followed another thread's write to the same block, and passed
    // the fault on as the title's own.
    bool observed = unobserve(at, at + 1);
#endif
    if (guards_.guarded.contains(at / BLOCK) || guards_.alias.contains(at / BLOCK)) stack_seen(size_t(info->ContextRecord->Rsp));
    if (open(guards_, at, at + 1)) {
        // The writer log takes the locks of the title's events: not under
        // the guards'.
        g.unlock();
#ifdef VICIOUS_DIAGNOSTICS
        copystat_add(CopyStat::GuardFaults, 1);
        {
            std::lock_guard f(faulted_mutex_);
            faulted_[at / BLOCK]++;
        }
        writers_fault(info->ContextRecord, at);
#endif
        return EXCEPTION_CONTINUE_EXECUTION;
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (observed) {
        g.unlock();
        writers_fault(info->ContextRecord, at);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
#endif
    return writable(at) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}

// Registers the handler that takes writes to guarded blocks, once, ahead of
// the crash reporter's.
void install() {
    static std::once_flag once;
    // The handler only touches our guard state and protections.
    std::call_once(once, [] { AddVectoredExceptionHandler(1, on_write); });
}

// For view memory: the pages of [start, end)'s blocks written since they
// were last guarded (all of a block's pages), guarding them again before
// the caller copies them. Under the guards' lock throughout.
std::vector<size_t> guard_view(size_t start, size_t end) {
    VICIOUS_GPU_ZONE_FINE("guards: guard a view");
    install();
    Lock lock = guards();
    Guards& g = guards_;
    std::vector<size_t> written;
    std::optional<size_t> run;
    size_t first = start / BLOCK, last = div_ceil(end, BLOCK);
    // Over each run of blocks not clean, up to and with its end (a clean
    // block or `last`, where a run of blocks to protect closes). What the
    // walk adds to the clean set lies in the run it stands in.
    size_t uncommitted_until = first;
    for (auto [from, to] : runs_not_clean(g.clean, first, last)) {
        for (size_t block = from; block <= to; block++) {
            bool opening = block < to;
            if (opening && g.absent.contains(block)) {
                // Ordinary commits need no runtime mapping notification. Reuse
                // this asking's query for the following blocks in the same
                // region.
                if (block >= uncommitted_until) uncommitted_until = uncommitted_end(block);
                opening = block >= uncommitted_until;
                if (opening) g.absent.erase(block);
            }
            if (opening) {
                for (size_t p = block * BLOCK / PAGE; p < (block + 1) * BLOCK / PAGE; p++) written.push_back(p);
                if (g.guarded.contains(block)) {
                    // Written through the runtime, still read-only.
                    g.clean.insert(block);
                    // A view of its bytes mapped since (watch_views_mapped) is
                    // guarded now (none changes if all are read-only already).
                    protect_aliases(g, block, block + 1);
                } else {
                    if (!run) run = block;
                    continue;
                }
            }
            if (run) {
                protect(g, *run, block);
                run.reset();
            }
        }
    }
    return written;
}

// For view memory: the pages of [start, end)'s blocks written since they
// were last guarded, guarding them again before the caller copies them.
// nullopt if the memory is not a view.
std::optional<std::vector<size_t>> guard(size_t start, size_t end) {
    VICIOUS_GPU_ZONE_FINE("guards: guard a range");
    // A range whose first block the guards hold already (read-only by our
    // hand, or noted absent) is a view: no question to Windows. The
    // question walks the page tables to the end of the pages that share the
    // first one's state, and a guarded view is one long run of read-only
    // pages: 0.6 ms for the title's 174 MB heap, 16 times a frame, and most
    // of the 68 ms a frame of "guards".
    const bool known = known_view_now(start / BLOCK);
    if (!known && !is_view(start, end)) return std::nullopt;
    {
        Lock lock = guards();
        if (!guards_.views.contains(start / BLOCK)) {
            for (size_t b = start / BLOCK, last = div_ceil(end, BLOCK); b < last; b++) guards_.views.insert(b);
        }
    }
    return guard_view(start, end);
}

// The journal's `kept` as it is, read without its lock (written with it,
// under the lock, so a look here answers as a look under the lock at that
// moment would): the callers that only act while a submission's asking
// stands, or only while none does, skip the lock and their preparation.
std::atomic<bool> kept_now_{false};

bool holds_ahead(const Journal& j, size_t first, size_t last) {
    // Sorted and settled: of the runs that start at or
    // before `first`, the furthest end reaches `last`.
    if (j.reach.size() == j.ahead.size() && j.ahead.size() >= 8) {
        const auto after =
            std::partition_point(j.ahead.begin(), j.ahead.end(), [&](const Range& r) { return r.first <= first; });
        const size_t n = size_t(after - j.ahead.begin());
        return n > 0 && j.reach[n - 1] >= last;
    }
    for (auto [a, b] : j.ahead)
        if (a <= first && last <= b) return true;
    return false;
}

// The asked runs are all in: sorted by start, with their reach.
void settle_ahead(Journal& j) {
    j.reach.clear();
    std::sort(j.ahead.begin(), j.ahead.end());
    j.reach.reserve(j.ahead.size());
    size_t most = 0;
    for (const auto& r : j.ahead) j.reach.push_back(most = std::max(most, r.second));
}

void collect(const Journal& j, size_t first, size_t last, std::vector<std::pair<size_t, uint64_t>>& out) {
    out.clear();
    for (auto it = j.written.lower_bound(first); it != j.written.end() && it->first < last; ++it)
        out.emplace_back(it->first, it->second);
}

Pond* pond_of(Journal& j, size_t first, size_t last) {
    for (Pond& p : j.ponds)
        if (first >= p.first && last <= p.last) return &p;
    return nullptr;
}

// Leafs [first, last) of pond that differ from when they were sniffed before, notched down scratched at `now`. Kernel is
// asked (and its marks swept) before pebbles are sniffed: what is scratched betwixt shows next sun. Leaf that differed
// is told one sun more: who twinned it may have grabbed pebbles younger than its sum, and big beast laid old ones back.
void ask_pond(Journal& j, Pond& pond, size_t first, size_t last, uint64_t now) {
    VICIOUS_GPU_ZONE_FINE("write watch: large pages, by content");
    const uint64_t turn = ++j.turns;
    const size_t from = first / MAMMOTH * MAMMOTH, to = div_ceil(last, MAMMOTH) * MAMMOTH;
    ULONG_PTR count = (to - from) * PAGE / KERNEL_PAGE;
    if (j.found.size() < count) j.found.resize(count);
    if (pond.watched && ask_watch(j, from, to, count) == 0) {
        for (size_t k = 0; k < count; k++) pond.told[(size_t(j.found[k]) / PAGE - pond.first) / MAMMOTH] = turn;
    } else {
        pond.watched = false;
        std::fill(pond.told.begin() + (from - pond.first) / MAMMOTH, pond.told.begin() + (to - pond.first) / MAMMOTH, turn);
    }
    for (size_t leaf = first; leaf < last; leaf++) {
        Pond::Leaf& l = pond.leafs[leaf - pond.first];
        if (l.seen != 0 && pond.told[(leaf - pond.first) / MAMMOTH] <= l.seen) continue;
        const LastUpload::Sum sum = LastUpload::supported()
                                        ? LastUpload::sum_of(reinterpret_cast<const uint8_t*>(leaf * PAGE), PAGE)
                                        : LastUpload::Sum{turn, 0};
        const bool other = l.seen == 0 || sum != l.sum;
        if (other || l.fresh) j.written[leaf] = now;
        l = {sum, turn, other};
    }
}

// Asks the kernel for the written pages of pages [first, last) and notes
// them in the journal under the ahead asking; false (and nothing changed)
// if the range is not write-watched memory of one reservation.
bool ask_kernel(Journal& j, size_t first, size_t last) {
    VICIOUS_GPU_ZONE("write watch: GetWriteWatch over the asked run");
    if (Pond* const pond = pond_of(j, first, last)) {
        ask_pond(j, *pond, first, last, j.ahead_asked);
        return true;
    }
    ULONG_PTR count = (last - first) * PAGE / KERNEL_PAGE;
    if (j.found.size() < count) j.found.resize(count);
#ifdef VICIOUS_DIAGNOSTICS
    auto started = std::chrono::steady_clock::now();
#endif
    bool failed = ask_watch(j, first, last, count) != 0;
#ifdef VICIOUS_DIAGNOSTICS
    calls_note(0, first, last, failed);
#endif
    if (failed) return false;
#ifdef VICIOUS_DIAGNOSTICS
    uint64_t us = micros_since(started);
    copystat_add(CopyStat::Watches, 1);
    copystat_add(CopyStat::WatchUs, us);
    slow(us);
#endif
    uint64_t now = j.ahead_asked;
    for (size_t k = 0; k < count; k++) j.written[size_t(j.found[k]) / PAGE] = now;
    return true;
}

// One kernel asking for pieces (page ranges in order); by halves if it
// fails, as a run across two reservations or into memory that is not
// write-watched does. A piece alone is left to watch_writes.
void ask_run(Journal& j, std::span<const Range> pieces) {
    if (pieces.size() < 2) return;
    size_t first = pieces[0].first;
    size_t last = first;
    for (auto& p : pieces) last = std::max(last, p.second);
    if (ask_kernel(j, first, last)) {
        j.ahead.emplace_back(first, last);
        return;
    }
    size_t half = pieces.size() / 2;
    ask_run(j, pieces.first(half));
    ask_run(j, pieces.subspan(half));
}

// ---- reads of title memory in place and changes of its mapping ----
//
// They keep apart where their bytes meet.
//
// The runtime does not change a mapping in one step. To unmap one page of a
// view it unmaps the whole view and maps what stays again (xmem's unmap),
// and a view it maps is a reservation until the next call commits it (map,
// then commit). For that moment pages the title never gave up are
// "reserved, never committed", and a thread reading them in place takes an
// access violation: two runs, in a read of a texture's memory that had
// asked whether it was all mapped and been told yes. Asking cannot help;
// not changing the mapping while such a read is under way does.
//
// Only where their bytes meet, not whatever memory each touches: with one
// lock over all of title memory each read in place waited for every change
// of mapping anywhere, and each change for the read under way. While the
// world streams in the title changes mappings 650-1,100 times a frame, many
// a page at a time (XMemMapPhysicalPagesScatter maps each page on its own).
// With the one lock the refreshes waited 203 ms of an 801 ms frame for
// title memory to hold still; holding only the bytes touched, 0 ms of a 486
// ms frame (medians, a pair of runs).
//
// Reads come by the thousand a frame and changes by the dozen, so a read
// takes no lock while no change is under way or waits: its thread writes the
// range into a slot of its own and looks at the count of changes after it. A
// change raises that count and looks at the slots after it. Both in the one
// order all threads agree on: either the read sees the change and goes to the
// list below, or the change sees the read and waits for it.

struct Spans {
    // To tell them apart.
    uint64_t next = 0;
    // Reads under way that are in no slot (begun beside a change, a thread's
    // second, a thread's without a slot): number, start and end.
    std::vector<std::tuple<uint64_t, size_t, size_t>> reads;
    // Changes: number, start, end, and whether under way (else waiting for
    // the reads over its bytes to end; no read begins over them meanwhile,
    // so that one read after another cannot keep a change waiting).
    std::vector<std::tuple<uint64_t, size_t, size_t, bool>> changes;
    // Threads waiting on spans_left_.
    size_t waiting = 0;
};

std::mutex spans_mutex_;
Spans spans_;
// Told when a read or a change ends while a thread waits.
std::condition_variable spans_left_;

// A thread's one read under way: its start and end (end 0: none).
struct alignas(128) ReadSlot {
    std::atomic<size_t> from{0}, end{0};
    std::atomic<bool> taken{false};
};
ReadSlot read_slots_[128];
// Changes of mapping under way or waiting.
std::atomic<uint32_t> changes_{0};
std::atomic<uint64_t> changes_over_{0};
// What a read's number has set when it is in a slot (the rest: which).
constexpr uint64_t IN_SLOT = uint64_t(1) << 63;

// This thread's slot (null: none yet, or none was free), given back when the
// thread ends.
thread_local ReadSlot* own_slot_ = nullptr;
thread_local bool slot_asked_ = false;
struct SlotHome {
    ~SlotHome() {
        if (ReadSlot* slot = std::exchange(own_slot_, nullptr)) slot->taken.store(false, std::memory_order_release);
    }
    void take() {
        slot_asked_ = true;
        for (ReadSlot& slot : read_slots_)
            if (!slot.taken.load(RELAXED) && !slot.taken.exchange(true, std::memory_order_acquire)) {
                own_slot_ = &slot;
                return;
            }
    }
};
thread_local SlotHome slot_home_;

// The read in `slot` has ended: a change that waits looks again.
void slot_end(ReadSlot& slot) {
    slot.end.store(0);
    if (changes_.load() == 0) return;
    Lock s(spans_mutex_);
    if (spans_.waiting > 0) spans_left_.notify_all();
}

// A read of [at, end) begun without a lock: its number, or 0 where it has to
// go by the list.
uint64_t slot_read(size_t at, size_t end) {
    if (!slot_asked_) slot_home_.take();
    ReadSlot* const slot = own_slot_;
    if (!slot || end == 0 || slot->end.load(RELAXED) != 0 || changes_.load() != 0) return 0;
    slot->from.store(at, RELAXED);
    slot->end.store(end);
    if (changes_.load() == 0) return IN_SLOT | uint64_t(slot - read_slots_);
    slot_end(*slot);
    return 0;
}

// Waits until a read or a change ends (what: a read waiting, or a change,
// at at).
void spans_wait(Lock& s, Doing what, size_t at) {
    StallNote noted(what, at);
    spans_.waiting++;
    spans_left_.wait(s);
    spans_.waiting--;
}

// Whether [a, b) and [c, d) share a byte.
bool meet(size_t a, size_t b, size_t c, size_t d) { return a < d && c < b; }

bool change_meets(size_t at, size_t end) {
    return std::any_of(spans_.changes.begin(), spans_.changes.end(),
                       [&](const auto& c) { return meet(std::get<1>(c), std::get<2>(c), at, end); });
}

uint64_t span_read(size_t at, size_t end) {
    spans_.next++;
    spans_.reads.emplace_back(spans_.next, at, end);
    return spans_.next;
}

void span_end(uint64_t id, bool change) {
    Lock s(spans_mutex_);
    if (change) {
        std::erase_if(spans_.changes, [&](const auto& c) { return std::get<0>(c) == id; });
    } else {
        auto& reads = spans_.reads;
        auto it = std::find_if(reads.begin(), reads.end(), [&](const auto& r) { return std::get<0>(r) == id; });
        if (it != reads.end()) {
            *it = reads.back();
            reads.pop_back();
        }
    }
    if (spans_.waiting > 0) spans_left_.notify_all();
}

// Since the last frame-rate line: changes of title memory's mapping, the
// microseconds they waited for reads in place, and those they were under
// way.
std::atomic<uint64_t> remaps_[3];

// Since the last frame-rate line: views of title memory mapped and the pages
// they show, views taken away and their pages, of those the views taken
// away for a part of them only (the rest mapped again) and the pages mapped
// again; then the faults of title threads in such a view's gap, waited out
// and run again, and those that found the change ended and the address
// mapped again (on_gap); then the views that ended where the next page was
// of another section, where it was not at the next place of the same
// section, and the pages mapped one by one for lying over placeholders that
// could not be joined; then the views taken away to be mapped again as part
// of a longer one.
std::atomic<uint64_t> view_calls_[12];
// The lowest and the end of the highest address a change of mapping ever
// held: a fault outside is not a gap's.
std::atomic<size_t> changed_[2] = {SIZE_MAX, 0};
// The runtime's views of title memory alive now.
std::atomic<uint64_t> views_alive_{0};

// The changes of mapping this thread has under way or waits to make.
thread_local uint32_t changing_ = 0;

// Windows cannot cut a mapped view: to change one page of a view of several,
// the runtime takes the whole view away and maps the rest again where it
// was, and for that moment the rest is not mapped either. On the console
// those pages never stop being mapped. A thread that touches one of them in
// the gap faults; this handler waits until the change over the address has
// ended and has the instruction run again. The change may have ended before
// the handler looks (the fault takes its time to get here; one run died of a
// read whose page was mapped again by then): an address inside what changes
// ever held that can be read, or written, now is run again too. Anything
// else is not ours and goes on to the next handler.
LONG CALLBACK on_gap(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD* r = info->ExceptionRecord;
    if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
    // (The thread that makes a change touches none of its bytes.)
    if (changing_ != 0) return EXCEPTION_CONTINUE_SEARCH;
    constexpr ULONG_PTR READ = 0, WRITE = 1;
    ULONG_PTR what = r->ExceptionInformation[0];
    size_t at = size_t(r->ExceptionInformation[1]);
    if ((what != READ && what != WRITE) || at < changed_[0].load(RELAXED) || at >= changed_[1].load(RELAXED))
        return EXCEPTION_CONTINUE_SEARCH;
    auto held = [&] {
        return std::any_of(spans_.changes.begin(), spans_.changes.end(),
                           [&](const auto& c) { return std::get<1>(c) <= at && at < std::get<2>(c); });
    };
    Lock s(spans_mutex_);
    if (held()) {
        while (held()) spans_wait(s, Doing::Handler, at);
        s.unlock();
        view_calls_[6].fetch_add(1, RELAXED);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    // Looked at under the spans' lock: no change begins meanwhile.
    bool again = accessible(at, what == WRITE);
    s.unlock();
    if (again) {
        view_calls_[7].fetch_add(1, RELAXED);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void install_gap() {
    static std::once_flag once;
    // The handler only reads the spans and waits on them.
    std::call_once(once, [] { AddVectoredExceptionHandler(1, on_gap); });
}

// The views told of [at, at + len) are forgotten and its guards given up
// (watch_remapped, watch_view_again).
void unguarded(size_t at, size_t len) {
    // The views the runtime told us of there are no longer what it shows.
    vicious_gpu_titleviews_gone(at, len);
    size_t first = at / BLOCK, last = div_ceil(sat_add(at, len), BLOCK);
#ifdef VICIOUS_DIAGNOSTICS
    // Other bytes now, with their own protection.
    if (writers_observing()) {
        std::lock_guard o(observed_mutex_);
        observed_.erase(observed_.lower_bound(first), observed_.lower_bound(last));
    }
#endif
    Lock lock = guards();
    Guards& g = guards_;
    g.absent.erase(g.absent.lower_bound(first), g.absent.lower_bound(last));
    g.views.erase(g.views.lower_bound(first), g.views.lower_bound(last));
    std::vector<size_t> blocks(g.guarded.lower_bound(first), g.guarded.lower_bound(last));
    for (size_t block : blocks) {
        g.guarded.erase(block);
        g.clean.erase(block);
        // Its aliases elsewhere still show the old pages, read-only by us.
        size_t opened = release_aliases(g, block);
#ifdef VICIOUS_DIAGNOSTICS
        vm_aliases_released(opened);
#else
        (void)opened;
#endif
    }
    // Aliases mapped anew here are read-write and show other bytes now.
    std::vector<size_t> aliases;
    for (auto it = g.alias.lower_bound(first), to = g.alias.lower_bound(last); it != to; ++it)
        aliases.push_back(it->first);
    for (size_t a : aliases) {
        auto shown = g.alias.find(a);
        if (shown == g.alias.end()) continue;
        std::set<size_t> blocks_shown = std::move(shown->second);
        g.alias.erase(shown);
        for (size_t block : blocks_shown) {
            auto links = g.alias_of.find(block);
            if (links == g.alias_of.end()) continue;
            links->second.erase(a);
            if (links->second.empty()) g.alias_of.erase(links);
        }
    }
}

// What has to come before a write of ours into title memory [at, at + len):
// what is final there stops being so, and its guarded blocks are opened. It
// tells no consumer of the bytes: watch_write_told does, once they are in.
void write_begins(size_t at, size_t len) {
    // Not final any longer (finals): the guards see this write.
    vicious_gpu_finals_written(at, len, 0);
    // The length is the title's (fread's size times count, saturated).
    size_t end = sat_add(at, len);
    Lock lock = guards();
    open(guards_, at, end);
#ifdef VICIOUS_DIAGNOSTICS
    unobserve(at, end);
#endif
}

}  // namespace

// Asks the kernel about many ranges (start, end) at once, before the
// watch_writes of each: ranges close together are one asking, and
// watch_writes then answers from the journal until watch_ask_ahead_done.
// The world's submissions refresh thousands of host copies (6,664 askings a
// frame, 456 ms, in one run). Ranges that are not write-watched, or lie
// alone, are left to watch_writes.
bool watch_kept() { return kept_now_.load(std::memory_order_acquire); }

void watch_ask_ahead(std::span<const Range> ranges) {
    VICIOUS_GPU_ZONE("write watch: ask ahead");
    // The submission's one asking stands: what it does not hold is left to
    // watch_writes (as below, under the lock).
    if (watch_kept()) return;
    std::vector<Range> pieces;
    pieces.reserve(ranges.size());
    for (auto [start, end] : ranges)
        if (start < end) pieces.emplace_back(start / PAGE, div_ceil(end, PAGE));
    // Known views would fail the asking of every run they are in: left to
    // watch_writes, which guards them.
    {
        Lock lock = guards_look();
        size_t before = pieces.size();
        std::erase_if(pieces, [&](const Range& p) { return known_view(guards_, p.first); });
        for (size_t i = pieces.size(); i < before; i++) vm_spared();
    }
    if (pieces.size() < 2) return;
    std::sort(pieces.begin(), pieces.end());
    Lock lock = journal();
    Journal& j = journal_;
    // The submission's one asking stands (watch_ask_once): what it does not
    // hold is left to watch_writes.
    if (j.kept) return;
    j.asked++;
    j.ahead_asked = j.asked;
    j.ahead.clear();
    j.reach.clear();
    size_t i = 0;
    while (i < pieces.size()) {
        size_t first = pieces[i].first;
        size_t last = pieces[i].second;
        size_t k = i + 1;
        while (k < pieces.size() && pieces[k].first <= last + AHEAD_GAP &&
               std::max(last, pieces[k].second) - first <= AHEAD_MAX) {
            last = std::max(last, pieces[k].second);
            k++;
        }
        ask_run(j, std::span<const Range>(pieces).subspan(i, k - i));
        i = k;
    }
    settle_ahead(j);
#ifdef VICIOUS_DIAGNOSTICS
    calls_covering(j.ahead, ranges);
#endif
}

// The submission's refreshes are done: watch_writes asks the kernel again.
void watch_ask_ahead_done() {
    if (watch_kept()) return;
    Lock lock = journal();
    if (!journal_.kept) {
        journal_.ahead.clear();
        journal_.reach.clear();
    }
}

// The submission's one asking stands no longer: its refreshes are done, or
// title memory was written in a way the journal was not told.
void watch_ask_once_end() {
    if (!kept_now_.load(std::memory_order_acquire)) return;
    Lock lock = journal();
    if (journal_.kept) {
        journal_.kept = false;
        kept_now_.store(false, std::memory_order_release);
        journal_.ahead.clear();
        journal_.reach.clear();
    }
}

// A submission asks the kernel once, before its first refresh, about every
// range its lists refresh: asks about ranges as watch_ask_ahead does, and
// lets that asking stand until watch_ask_once_end.
//
// A submission's refreshes are done in groups, between the title's own
// buffer copies (each copy flushes the refreshes recorded before it), and
// every group asked the kernel again: 2,644 askings a frame, 70 a
// submission. The journal answers all of them from one asking made when the
// submission starts (one run, with card buffers: 375-450 ms a frame against
// 573-647, the picture unchanged over four minutes).
//
// What changes: memory the title's other threads write while the submission
// is being prepared is seen by the next submission's asking, not by this
// one's later groups. What this submission's lists read was written before
// they were submitted, so before the asking. Our own writes into title
// memory while preparing are told to the journal (watch_wrote) or end the
// asking (watch_ask_once_end).
void watch_ask_once(std::span<const Range> ranges) {
    VICIOUS_GPU_ZONE("write watch: one asking");
    watch_ask_once_end();
    watch_ask_ahead(ranges);
    Lock lock = journal();
    Journal& j = journal_;
    if (j.ahead.empty()) {
        // watch_ask_ahead asked nothing (fewer than two ranges).
        j.asked++;
        j.ahead_asked = j.asked;
    } else if (j.ahead_asked != j.asked) {
        // (Other scout went out between our two looks, his count is higher. What we see now is newer than his: count on
        // from him, or his stone looks old to him for ever.)
        j.ahead_asked = ++j.asked;
    }
    // watch_ask_ahead leaves a range that lies alone to watch_writes, which
    // asks once per flush: with one asking for the submission that was every
    // such range asked again at each of its 70 flushes (one run: 2,300
    // askings a frame with the switch on, as without it). They are asked
    // here, once; what is not write-watched stays with watch_writes.
    // (the known views of all of them under one take of the guards' lock)
    std::vector<uint8_t> views(ranges.size());
    std::vector<Range> rest;
    rest.reserve(ranges.size());
    {
        Lock g = guards_look();
        for (size_t i = 0; i < ranges.size(); i++)
            if (ranges[i].first < ranges[i].second) views[i] = known_view(guards_, ranges[i].first / PAGE) ? 1 : 0;
    }
    for (size_t i = 0; i < ranges.size(); i++) {
        const auto [start, end] = ranges[i];
        if (start >= end) continue;
        size_t first = start / PAGE, last = div_ceil(end, PAGE);
        const bool view = views[i] != 0;
        if (view) {
            vm_spared();
            continue;
        }
        if (!holds_ahead(j, first, last)) rest.emplace_back(first, last);
    }
    // By start, the longest first: a range inside the last one asked is held
    // by it (one asked before it and holding it ends before the last one
    // does), and the ahead asking's runs are looked up while they are sorted.
    std::sort(rest.begin(), rest.end(), [](const Range& a, const Range& b) {
        return a.first != b.first ? a.first < b.first : a.second > b.second;
    });
    std::optional<Range> covered;
    for (const auto [first, last] : rest) {
        if (covered && covered->first <= first && last <= covered->second) continue;
        if (ask_kernel(j, first, last)) {
            j.ahead.emplace_back(first, last);
            covered = Range{first, last};
        }
    }
    settle_ahead(j);
    j.kept = !j.ahead.empty();
    kept_now_.store(j.kept, std::memory_order_release);
#ifdef VICIOUS_DIAGNOSTICS
    calls_covering(j.ahead, ranges);
#endif
}

// We wrote title memory [at, at + len) while a submission's one asking
// stands (the title's buffer copies, done at submission): its pages count as
// written after that asking, so the refreshes that follow copy them.
void watch_wrote(size_t at, size_t len) {
    if (len == 0 || !kept_now_.load(std::memory_order_acquire)) return;
    Lock lock = journal();
    Journal& j = journal_;
    if (!j.kept || len == 0) return;
    j.asked++;
    uint64_t now = j.asked;
    j.ahead_asked = now;
    for (size_t page = at / PAGE, last = div_ceil(sat_add(at, len), PAGE); page < last; page++)
        j.written[page] = now;
}

std::optional<uint64_t> watch_asked(size_t start, size_t end, std::vector<std::pair<size_t, uint64_t>>& out) {
    size_t first = start / PAGE, last = div_ceil(end, PAGE);
    Lock lock = journal();
    if (!holds_ahead(journal_, first, last)) return std::nullopt;
    collect(journal_, first, last, out);
    return journal_.ahead_asked;
}

std::optional<uint64_t> watch_writes(size_t start, size_t end, std::vector<std::pair<size_t, uint64_t>>& out,
                                     bool anew) {
    VICIOUS_GPU_ZONE_FINE("write watch: writes in a range");
    size_t first = start / PAGE, last = div_ceil(end, PAGE);
    Lock lock = journal();
    Journal& j = journal_;
    // Asked ahead with the submission's other ranges: the journal has it.
    if (!anew && holds_ahead(j, first, last)) {
        collect(j, first, last, out);
        return j.ahead_asked;
    }
    if (Pond* const pond = pond_of(j, first, last)) {
        ask_pond(j, *pond, first, last, ++j.asked);
        collect(j, first, last, out);
        return j.asked;
    }
    ULONG_PTR count = (last - first) * PAGE / KERNEL_PAGE;
    if (j.found.size() < count) j.found.resize(count);
#ifdef VICIOUS_DIAGNOSTICS
    auto started = std::chrono::steady_clock::now();
#endif
    // A known view: the asking would fail.
    const bool view = known_view_now(first);
    if (view) vm_spared();
    bool failed = view || ask_watch(j, first, last, count) != 0;
#ifdef VICIOUS_DIAGNOSTICS
    if (!view) {
        calls_note(1, first, last, failed);
        calls_covered(first, last, start, end);
    }
#endif
    std::vector<size_t> guarded;
    if (failed) {
        count = 0;
#ifdef VICIOUS_DIAGNOSTICS
        auto guarding = std::chrono::steady_clock::now();
#endif
        auto written = guard(first * PAGE, last * PAGE);
#ifdef VICIOUS_DIAGNOSTICS
        copystat_add(CopyStat::GuardUs, micros_since(guarding));
#endif
        if (!written) return std::nullopt;
        guarded = std::move(*written);
    }
#ifdef VICIOUS_DIAGNOSTICS
    {
        uint64_t us = micros_since(started);
        copystat_add(CopyStat::Watches, 1);
        copystat_add(CopyStat::WatchUs, us);
        slow(us);
    }
#endif
    j.asked++;
    uint64_t now = j.asked;
    for (size_t k = 0; k < count; k++) j.written[size_t(j.found[k]) / PAGE] = now;
    for (size_t page : guarded) j.written[page] = now;
    collect(j, first, last, out);
    return now;
}

// xmem dug pond of mammoth leafs for big beast at [at, at + len), both on footing of mammoth leaf; and lets it go.
void watch_pond(size_t at, size_t len) {
    Pond pond{.first = at / PAGE, .last = (at + len) / PAGE};
    pond.told.resize((pond.last - pond.first) / MAMMOTH);
    pond.leafs.resize(pond.last - pond.first);
    Lock lock = journal();
    journal_.ponds.push_back(std::move(pond));
}

void watch_pond_gone(size_t at) {
    Lock lock = journal();
    std::erase_if(journal_.ponds, [&](const Pond& p) { return p.first == at / PAGE; });
}

std::array<uint64_t, 3> watch_slow_asks() {
#ifdef VICIOUS_DIAGNOSTICS
    return {slow_[0].exchange(0, RELAXED), slow_[1].exchange(0, RELAXED), slow_[2].exchange(0, RELAXED)};
#else
    return {0, 0, 0};
#endif
}

// The runtime mapped a view at [at, at + len) of bytes that other views show
// (titleviews' title_memory_view): it is read-write, so a guarded block at
// another address of the same bytes can be written through it unseen. Such
// blocks are noted written (no protection changes: they stay read-only, and
// their next check reports them and guards the new view).
void watch_views_mapped(size_t at, size_t len) {
    if (len == 0) return;
    std::vector<size_t> others;
    for (size_t block = at / BLOCK, last = div_ceil(sat_add(at, len), BLOCK); block < last; block++) {
        auto aliases = aliases_of_block(block * BLOCK);
        if (aliases.size() < WATCH_MANY_VIEWS)
            for (size_t a : aliases) others.push_back(a / BLOCK);
    }
    if (others.empty()) return;
    Lock lock = guards();
    for (size_t block : others) {
        if (guards_.guarded.contains(block) && guards_.clean.erase(block)) aliases_[1].fetch_add(1, RELAXED);
    }
}

// Whether every block of [at, at + len) is one we made read-only ourselves
// (protect: a VirtualProtect to PAGE_READONLY that succeeded, so all its
// pages were committed, and no guard page or other protection of the
// title's is left on them) and that has not been remapped since:
// watch_remapped takes a block off before the runtime changes its mapping,
// under a watch_remapping that a caller holding watch_reading_now over the
// range excludes. Opening a block (open_into) takes it off before making it
// read-write. So while the caller holds that reading, the bytes can be read
// in place with no fault and no side effect (safecopy).
//
// What it assumes, as the guards do: the title changes the protection of
// view memory only through the runtime (no protection call of the title's
// on a guarded block: one would already break the guards).
//
// Not if the guards' lock is held (by this thread, or another): the caller
// reads through the kernel.
//
// 0 if it is; else why not: 1 the guards' lock is held, 2 some block is view
// memory the guards know but not read-only by us now (open for writing,
// absent, an alias), 3 some block is memory the guards do not keep
// (write-watched heaps, windows outside title memory, anything else).
uint8_t watch_read_only_why(size_t at, size_t len) {
    if (len == 0) return 3;
    size_t first = at / BLOCK, last = div_ceil(sat_add(at, len), BLOCK);
    Lock lock(guards_mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return 1;
    const Guards& g = guards_;
    if (count_in(g.guarded, first, last) == last - first) return 0;
    for (size_t b = first; b < last; b++) {
        bool known = g.guarded.contains(b) || g.absent.contains(b) || g.views.contains(b) || g.alias.contains(b) ||
                     g.alias_of.contains(b);
        if (!known) return 3;
    }
    return 2;
}

// Before our writes into title memory at ranges (address, length), all
// their guarded blocks are given write access back together, one protection
// change per run of adjoining blocks across all of them; the watch_writing
// of each that follows then finds nothing to open.
//
// What shaders wrote goes back by 64 KiB piece (927 pieces a frame in one
// run); opened piece by piece, each protection change waited for the lock
// over the process's memory map that the title's changes of mapping hold
// under Wine (vmcalls). What it costs: a piece opened ahead whose bytes turn
// out to need no write counts as written at its copy's next refresh, which
// then copies it once more.
void watch_opening(std::span<const Range> ranges) {
    // What shaders wrote goes back there: not final any longer (finals).
    for (auto [at, len] : ranges) vicious_gpu_finals_written(at, len, 1);
    Lock lock = guards();
    // Every opening under one hold (a block taken off the guards here is
    // read-only until open_blocks below, and a write to it meanwhile must
    // find the lock held).
    std::vector<size_t> to_open;
    for (auto [at, len] : ranges) open_into(guards_, at, sat_add(at, len), to_open);
    open_blocks(to_open);
}

// Before our own write into title memory [at, at + len) through the kernel
// (which does not fault into our handler): opens its guarded blocks. The
// consumers are told (watch_write_told) when what it returns is dropped, so
// it is held until the bytes are in, whole or in part.
WatchWriting watch_writing(size_t at, size_t len) {
    write_begins(at, len);
    return WatchWriting(at, len);
}

// A write of ours into title memory [at, at + len) is done (after
// write_begins): the consumers that take the bytes at their own pace are
// told. Each reads title memory when it acts, so told before the bytes are
// in, one that acts meanwhile takes them half written and nothing tells it
// again.
void watch_write_told(size_t at, size_t len) {
    // Textures of the title's events (texevents) there: counted, and
    // uploaded again.
    vicious_gpu_texevents_ours(at, len);
    // In the heap fed in the card's memory: the bytes go up to it too.
    heapfeed_layer_wrote(at, len);
}

// watch_writing and then our own write into title memory [at, at + len)
// (write_mapped of what shaders wrote), with the guards' lock held from the
// opening until the bytes are in. write may store only runs of the range
// (shadow's merge of what the card changed): the range is what is told and
// opened, once.
//
// Between the two another thread's guarding (guard: a refresh, the
// submission's asking) could find the blocks just opened, report them
// written, and make them read-only again, before our bytes went in. Under
// Wine the write (a read of our own process into the title page, which
// checks the page is writable first) then failed, piece by piece, and what
// the shaders wrote never reached title memory; on Windows the kernel's
// write goes through a read-only page and no guard sees it, so the copies
// that took the block before it keep the old bytes. Either way for good:
// the block stays clean.
void watch_our_write_raw(size_t at, size_t len, void (*write)(void*), void* ctx) {
    // What shaders wrote, put back: not final any longer (finals; a title
    // copy done here was told so already).
    vicious_gpu_finals_written(at, len, 1);
    // Buffer objects of bufobj's class there leave it.
    vicious_gpu_bufobj_layer_writes(at, len);
    // Textures of the title's events (texevents) there: what the card wrote
    // through a view of the memory is in title memory only now, so they are
    // counted and uploaded again, as for watch_writing.
    vicious_gpu_texevents_ours(at, len);
    size_t end = sat_add(at, len);
    {
        Lock lock = guards();
        open(guards_, at, end);
#ifdef VICIOUS_DIAGNOSTICS
        unobserve(at, end);
#endif
        write(ctx);
    }
    // In the heap fed in the card's memory: the bytes go up to it too.
    heapfeed_layer_wrote(at, len);
}

// Before the runtime writes title memory [at, at + len) (a file read into
// it, a storage read and its decode into the destination): the guarded
// blocks are opened and nothing is told yet. watch_kernel_wrote follows when
// the bytes are in.
void watch_kernel_write_begins(size_t at, size_t len) { write_begins(at, len); }

// After watch_kernel_write_begins: the runtime's write into title memory
// [at, at + len) is done, whole or in part.
void watch_kernel_wrote(size_t at, size_t len) { watch_write_told(at, len); }

// A view of title memory ended short n times (or pages) for why (0 the next
// page is of another section, 1 of the same section not at the next place,
// 2 placeholders that could not be joined: mapped one by one, 3 not short:
// a neighbouring view taken away and mapped again as part of this one).
void watch_view_short(uint32_t why, size_t n) { view_calls_[8 + std::min<uint32_t>(why, 3)].fetch_add(n, RELAXED); }

// The runtime mapped (map) or took away a view of pages pages of title
// memory, and alive views are mapped now.
void watch_view_call(bool map, size_t pages, size_t alive) {
    size_t i = map ? 0 : 2;
    view_calls_[i].fetch_add(1, RELAXED);
    view_calls_[i + 1].fetch_add(pages, RELAXED);
    views_alive_.store(alive, RELAXED);
}

// The runtime took a view away for a part of it only and maps again pages of
// it again where they were.
void watch_view_cut(size_t again) {
    view_calls_[4].fetch_add(1, RELAXED);
    view_calls_[5].fetch_add(again, RELAXED);
}

// The runtime is about to map, unmap or move physical pages of title memory
// [at, at + len): until what it returns is dropped, no read of those bytes
// in place is under way and none begins (watch_reading). Taken around the
// whole change, the unmapping and the mapping again, over all the bytes
// whose mapping it changes.
//
// The caller (XMemMapPhysicalPages) holds its mapping table across this
// wait, so one change waiting for a reader holds up every other mapping
// call; the time spent here shows as "ms of them waiting for reads in place"
// in the mapping line of the frame report.
WatchRemapping watch_remapping(size_t at, size_t len) {
    install_gap();
    atomic_min(changed_[0], at);
    raise_to(changed_[1], sat_add(at, len));
    changing_++;
    auto started = std::chrono::steady_clock::now();
    uint64_t id;
    {
        size_t end = sat_add(at, len);
        Lock s(spans_mutex_);
        id = ++spans_.next;
        spans_.changes.emplace_back(id, at, end, false);
        changes_.fetch_add(1);
        auto blocked = [&] {
            for (const ReadSlot& r : read_slots_)
                if (const size_t to = r.end.load(); to != 0 && meet(r.from.load(RELAXED), to, at, end)) return true;
            for (auto& r : spans_.reads)
                if (meet(std::get<1>(r), std::get<2>(r), at, end)) return true;
            for (auto& c : spans_.changes)
                if (std::get<3>(c) && meet(std::get<1>(c), std::get<2>(c), at, end)) return true;
            return false;
        };
        while (blocked()) spans_wait(s, Doing::ChangeWait, at);
        for (auto& c : spans_.changes)
            if (std::get<0>(c) == id) std::get<3>(c) = true;
    }
    remaps_[0].fetch_add(1, RELAXED);
    remaps_[1].fetch_add(micros_since(started), RELAXED);
    return WatchRemapping(id, std::chrono::steady_clock::now().time_since_epoch().count());
}

void watch_remapping_end(uint64_t id, int64_t since) {
    int64_t now = std::chrono::steady_clock::now().time_since_epoch().count();
    auto took = std::chrono::steady_clock::duration(now - since);
    remaps_[2].fetch_add(uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(took).count()), RELAXED);
    changing_ = changing_ ? changing_ - 1 : 0;
    span_end(id, true);
    changes_over_.fetch_add(1);
    changes_.fetch_sub(1);
}

// For reading title memory [at, at + len) in place: until what it returns
// is dropped, the runtime changes no mapping of those bytes, so memory found
// mapped stays mapped. Not to be taken twice by one thread, nor held across
// anything that maps title memory.
WatchReading watch_reading(size_t at, size_t len) {
    size_t end = sat_add(at, len);
    if (const uint64_t id = slot_read(at, end)) return WatchReading(id);
    Lock s(spans_mutex_);
    while (change_meets(at, end)) spans_wait(s, Doing::ReadingWait, at);
    return WatchReading(span_read(at, end));
}

// watch_reading if it can be had at once: empty while the runtime changes a
// mapping of those bytes (or waits to), for a caller that has another way to
// read and would rather not wait.
WatchReading watch_reading_now(size_t at, size_t len) {
    size_t end = sat_add(at, len);
    if (const uint64_t id = slot_read(at, end)) return WatchReading(id);
    Lock s(spans_mutex_);
    if (change_meets(at, end)) return WatchReading(0);
    return WatchReading(span_read(at, end));
}

// Changes of a mapping that are over: a reader takes it before its read.
uint64_t watch_changes_over() { return changes_over_.load(); }

// After a read of title memory [at, at + len) found a page missing: whether a
// change of a mapping ran beside the read, so the bytes may have been away
// only for the change (`over`: watch_changes_over before the read). One that
// still goes on there is waited for, 2 ms at most: the caller may hold what
// the change itself needs.
bool watch_change_met(size_t at, size_t len, uint64_t over) {
    if (watch_changes_over() != over) return true;
    if (changes_.load() == 0) return watch_changes_over() != over;
    const size_t end = sat_add(at, len);
    {
        Lock s(spans_mutex_);
        if (!change_meets(at, end)) return watch_changes_over() != over;
    }
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(2);
    for (;;) {
        {
            Lock s(spans_mutex_);
            if (!change_meets(at, end)) return true;
        }
        if (std::chrono::steady_clock::now() >= until) return true;
        std::this_thread::yield();
    }
}

void watch_reading_end(uint64_t id) {
    if ((id & IN_SLOT) != 0)
        slot_end(read_slots_[id & ~IN_SLOT]);
    else if (id != 0)
        span_end(id, false);
}

// The runtime mapped or unmapped title memory [at, at + len): what it shows
// is new and read-write, so it is no longer guarded (nor known unmapped).
// Title memory in place there is made again at its next ask (nativeplace.cpp).
void nativeplace_remapped(size_t at, size_t len);

void watch_remapped(size_t at, size_t len) {
    vicious_gpu_finals_remapped(at, len);
    nativeplace_remapped(at, len);
#ifdef VICIOUS_DIAGNOSTICS
    Remapped counted(len);
#endif
    unguarded(at, len);
}

// The runtime takes the view over title memory [at, at + len) away and maps
// the same pages again at the same addresses, as a part of another view
// (Windows cannot cut a mapped view or make one longer: to change a page
// beside these the runtime takes their view away whole). What the bytes
// show does not change, for the title or for the card: no placed texture
// arrives or goes. Only the protection is the new view's, read-write: the
// guards there are given up, and the views the runtime told us of are
// forgotten until it tells them again. Called before the view goes.
void watch_view_again(size_t at, size_t len) { unguarded(at, len); }

#ifdef VICIOUS_DIAGNOSTICS
// A refresh asked about title memory [start, end): with writers_observing,
// its blocks that are not view memory (which has its guards) are made
// read-only until their next write.
//
// A write the kernel makes for the title into such a block fails, as into a
// guarded one; the runtime's own are announced (watch_writing), and one that
// races a refresh on another thread can still find the block read-only
// again.
void watch_observe(size_t start, size_t end) {
    if (!writers_observing() || start >= end) return;
    Lock lock = guards();
    const Guards& g = guards_;
    std::lock_guard o(observed_mutex_);
    for (size_t block = start / BLOCK, last = div_ceil(end, BLOCK); block < last; block++) {
        if (g.guarded.contains(block) || g.absent.contains(block) || g.views.contains(block) ||
            observed_.contains(block))
            continue;
        DWORD old = 0;
        // Title memory; only its protection changes.
        if (!VirtualProtect(reinterpret_cast<void*>(block * BLOCK), BLOCK, PAGE_READONLY, &old)) continue;
        if (old == PAGE_READWRITE) {
            observed_[block] = old;
        } else {
            // Not plain read-write memory: as it was.
            VirtualProtect(reinterpret_cast<void*>(block * BLOCK), BLOCK, old, &old);
        }
    }
}
#else
void watch_observe(size_t, size_t) {}
#endif

// For the stall watch: whether the guards' lock and the journal's are held
// now, and what can be seen without waiting (reads in place and changes of
// mapping).
void watch_locks_state(bool& guards_held, bool& journal_held, std::string& text) {
    {
        Lock g(guards_mutex_, std::try_to_lock);
        guards_held = !g.owns_lock();
    }
    {
        Lock j(journal_mutex_, std::try_to_lock);
        journal_held = !j.owns_lock();
    }
    Lock s(spans_mutex_, std::try_to_lock);
    if (!s.owns_lock()) {
        text = "the spans' lock held";
        return;
    }
    std::string reads, changes;
    for (size_t i = 0; i < spans_.reads.size() && i < 6; i++) {
        auto& [id, a, b] = spans_.reads[i];
        reads += std::format("{}({:x}, {:x}, {:x})", i ? ", " : "", id, a, b);
    }
    for (size_t i = 0; i < spans_.changes.size() && i < 6; i++) {
        auto& [id, a, b, under_way] = spans_.changes[i];
        changes += std::format("{}({:x}, {:x}, {:x}, {})", i ? ", " : "", id, a, b, under_way);
    }
    size_t in_slots = 0;
    for (const ReadSlot& r : read_slots_) in_slots += r.end.load(RELAXED) != 0;
    text = std::format("reads in place {} and {} (first [{}]), changes of mapping [{}], threads waiting {}", in_slots,
                       spans_.reads.size(), reads, changes, spans_.waiting);
}

// Diagnostics: the ranges asked most since the last report, with where they
// lie and the copies asked about in them;
// the blocks that took the most guard faults.
void watch_calls_report(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    {
        std::vector<std::pair<uint64_t, size_t>> most;
        uint64_t all = 0;
        size_t blocks = 0;
        {
            std::lock_guard f(faulted_mutex_);
            blocks = faulted_.size();
            for (auto [block, n] : faulted_) {
                all += n;
                most.emplace_back(n, block);
            }
        }
        if (all > 0) {
            size_t shown = std::min<size_t>(most.size(), 8);
            std::partial_sort(most.begin(), most.begin() + ptrdiff_t(shown), most.end(), std::greater<>());
            std::string words;
            for (size_t i = 0; i < shown; i++)
                words += std::format("{}{:#x} {}", i ? ", " : "", most[i].second * BLOCK, most[i].first);
            logf(Level::Debug, TARGET, "  guard faults since the start: {} over {} blocks; the most: {}", all, blocks,
                 words);
        }
    }
    std::map<CallKey, uint64_t> map;
    std::map<Range, std::pair<std::set<Range>, bool>> covered;
    {
        std::lock_guard g(calls_mutex_);
        map.swap(calls_);
    }
    {
        std::lock_guard g(covered_mutex_);
        covered.swap(covered_);
    }
    if (map.empty()) return;
    uint64_t total = 0;
    for (auto& [k, n] : map) total += n;
    std::vector<std::pair<CallKey, uint64_t>> rows(map.begin(), map.end());
    std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    size_t distinct = rows.size();
    std::string words;
    for (size_t i = 0; i < rows.size() && i < 16; i++) {
        auto [site, first, last, failed] = rows[i].first;
        size_t start = first * PAGE, len = (last - first) * PAGE;
        std::string copies = "no copy named";
        auto c = covered.find(Range{first, last});
        if (c != covered.end() && !c->second.first.empty()) {
            copies = "copies ";
            bool any = false;
            for (auto [a, b] : c->second.first) {
                copies += (any ? " | " : "") + span_words(a, b);
                any = true;
            }
            if (c->second.second) copies += " | and others";
        }
        words += std::format("{}{:.2f} a frame {:#x}+{:#x} {} ({}{}; {})", i ? "; " : "",
                             double(rows[i].second) / frames, start, len,
                             site == 0 ? "in the submission's one asking" : "by a refresh alone",
                             regions_describe(regions_base_of(start)), failed ? ", refused by the kernel" : "", copies);
    }
    logf(Level::Debug, CALLS_TARGET,
         "  write watch calls by the range asked, per frame {:.1f} over {} distinct ranges; the most asked: {}",
         double(total) / frames, distinct, words);
#else
    (void)frames;
#endif
}

std::array<uint64_t, 3> watch_aliases() {
    return {aliases_[0].load(RELAXED), aliases_[1].load(RELAXED), aliases_[2].load(RELAXED)};
}

std::array<uint64_t, 4> watch_lock_waits_take() {
    std::array<uint64_t, 4> out;
    for (size_t i = 0; i < 4; i++) out[i] = lock_waits_[i].exchange(0, RELAXED);
    return out;
}

std::array<uint64_t, 3> watch_remaps_take() {
    std::array<uint64_t, 3> out;
    for (size_t i = 0; i < 3; i++) out[i] = remaps_[i].exchange(0, RELAXED);
    return out;
}

std::array<uint64_t, 12> watch_view_calls_take() {
    std::array<uint64_t, 12> out;
    for (size_t i = 0; i < 12; i++) out[i] = view_calls_[i].exchange(0, RELAXED);
    return out;
}

uint64_t watch_views_alive() { return views_alive_.load(RELAXED); }

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

namespace {

}  // namespace

extern "C" {

void vicious_gpu_watch_wrote(size_t at, size_t len) { watch_wrote(at, len); }
void vicious_gpu_watch_pond(size_t at, size_t len) { watch_pond(at, len); }
void vicious_gpu_watch_pond_gone(size_t at) { watch_pond_gone(at); }
void vicious_gpu_watch_kernel_write_begins(size_t at, size_t len) { watch_kernel_write_begins(at, len); }
void vicious_gpu_watch_kernel_wrote(size_t at, size_t len) { watch_kernel_wrote(at, len); }
void vicious_gpu_watch_remapping_begin(size_t at, size_t len, uint64_t* id, int64_t* since) {
    WatchRemapping r = watch_remapping(at, len);
    r.release(*id, *since);
}
void vicious_gpu_watch_remapping_end(uint64_t id, int64_t since) { watch_remapping_end(id, since); }
uint64_t vicious_gpu_watch_reading_begin(size_t at, size_t len) { return watch_reading(at, len).release(); }
void vicious_gpu_watch_reading_end(uint64_t id) { watch_reading_end(id); }
void vicious_gpu_watch_remapped(size_t at, size_t len) { watch_remapped(at, len); }
void vicious_gpu_watch_view_again(size_t at, size_t len) { watch_view_again(at, len); }
void vicious_gpu_watch_view_short(uint32_t why, size_t n) { watch_view_short(why, n); }
void vicious_gpu_watch_view_call(int32_t map, size_t pages, size_t alive) { watch_view_call(map != 0, pages, alive); }
void vicious_gpu_watch_view_cut(size_t again) { watch_view_cut(again); }
void vicious_gpu_watch_locks_state(int32_t* guards_held, int32_t* journal_held, vicious_gpu_text_sink sink, void* ctx) {
    bool g = false, j = false;
    std::string text;
    watch_locks_state(g, j, text);
    *guards_held = g;
    *journal_held = j;
    sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}
void vicious_gpu_watch_lock_waits_take(uint64_t* out) {
    auto v = watch_lock_waits_take();
    std::copy(v.begin(), v.end(), out);
}
void vicious_gpu_watch_remaps_take(uint64_t* out) {
    auto v = watch_remaps_take();
    std::copy(v.begin(), v.end(), out);
}
void vicious_gpu_watch_view_calls_take(uint64_t* out) {
    auto v = watch_view_calls_take();
    std::copy(v.begin(), v.end(), out);
}
uint64_t vicious_gpu_watch_views_alive(void) { return watch_views_alive(); }
void vicious_gpu_watch_slow_asks(uint64_t* out) {
    auto v = watch_slow_asks();
    std::copy(v.begin(), v.end(), out);
}

}  // extern "C"
