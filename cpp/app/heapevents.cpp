// The title's statements that a range of its graphics heap is written, heard
// for the heap as a card buffer (cpp\gpu\mirror\heapfeed.cpp): each detour
// turns its function's arguments into byte ranges of title memory and tells
// the feed. The table for the build is vicious_game_hooks_heap_events. What
// the feed does with a range is its own.
#include "app/heapevents.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "app/place.h"
#include "app/title.h"
#include "bridge/game.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupresent.h"
#include "core/smalllock.h"
#include "hle/common.h"

namespace vicious::app::heap_events {

namespace {

using hle::hex;
using hle::Level;
using Table = vicious_game_hooks_heap_events;

constexpr std::string_view TARGET = "app_heap_events";

// The feed's events (cpp\gpu\mirror\heapfeed.cpp's numbering).
enum Event : uint8_t {
    WRITE_BACK = 0,
    FLIP_EVENT = 1,
    TRANSIENT_RELEASE = 2,
    TRANSIENT_KICK = 3,
    TRANSIENT_RETIRED = 4,
    MATERIAL = 5,
    RECORD_POOL = 6,
    INSTANCE_LISTS = 7,
};

bool on() { return vicious_gpu_heapfeed_on() != 0; }
void written(size_t address, size_t len, Event event) { vicious_gpu_heapfeed_written(address, len, event); }
// (Whole mammoth: tribe carries. Small hare: feed itself says "carry alone".)
void written_wide(size_t address, size_t len, Event event) {
    const size_t one[2] = {address, len};
    vicious_gpu_heapfeed_written_many(one, 1, event);
}

// Ranges of one event, told together at the end of a walk: the feed writes
// them on several threads while this one goes on.
// (The lists keep their room for the thread's next batch; one batch at a
// time uses them.)
struct Ranges {
    explicit Ranges(std::vector<size_t>& room) : at(room) { at.clear(); }
    std::vector<size_t>& at;  // address and bytes, by turns
    void add(size_t address, size_t len) {
        at.push_back(address);
        at.push_back(len);
    }
    void tell(Event event) const {
        if (!at.empty()) vicious_gpu_heapfeed_written_many(at.data(), at.size() / 2, event);
    }
};

// The build's table and the image's base, set before the first detour is
// placed.
const Table* TABLE = nullptr;
size_t IMAGE = 0;

const Table* table() { return TABLE; }

// The functions as they were, one per hook, by the indices below.
std::atomic<uintptr_t> ORIGINALS[18];
constexpr size_t WRITEBACK = 0;
constexpr size_t FLIP = 1;
constexpr size_t ENQUEUE_LISTS = 2;
constexpr size_t ENQUEUE_BATCH = 3;
constexpr size_t KICK = 4;
constexpr size_t KICK_ASYNC = 5;
constexpr size_t END_PHASE_SUBMIT = 6;
constexpr size_t MATERIAL_CREATE = 7;
constexpr size_t MATERIAL_SET_PARAM = 8;
constexpr size_t MATERIAL_SET_TEXTURE = 9;
constexpr size_t MATERIAL_REBUILD_TEXTURES = 10;
constexpr size_t MATERIAL_BIND = 11;
constexpr size_t RECORD_REBUILD = 12;
constexpr size_t DRAWPACKET_BUILD = 13;
constexpr size_t DISCARD_BATCH = 14;
constexpr size_t VIEW_FINISH = 15;
constexpr size_t MATERIAL_COPY_PARAM = 16;
#ifdef VICIOUS_DIAGNOSTICS
constexpr size_t HIT_RECORD = 17;
#endif

// Slot `row` holds the function as it was, of type F (stored by the detour
// before the hook could be reached).
template <class F>
F original(size_t row) {
    return reinterpret_cast<F>(ORIGINALS[row].load(std::memory_order_acquire));
}

// A field of a title structure; `address` is readable for a T.
template <class T>
T load(size_t address) {
    return get<T>(address);
}

// A title global, which other threads may store meanwhile (a single aligned
// load).
template <class T>
T global(size_t address) {
    return *reinterpret_cast<const volatile T*>(address);
}

// What the detours saw that the reading of the title's code says does not
// happen, since the start, by the indices below: a walk of a page chain
// longer than the pool has pages (stopped there); a page or a kept cursor
// outside the transient pool or its page (not marked); a page's mark below
// its cursor, so of an earlier lifetime of the page (ignored); the bytes by
// which a context's cursor at the nested enqueue of a kick and of an end of
// phase stood below its cursor at the outer entry less the trim; the
// transient bytes allocated inside an async kick. And how often a material's
// bind ended while a setter of material instances ran on another thread, and
// of those how often the setter was of the bound material, so that the bind
// waited for it (setters_done).
#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> SEEN[8];
#endif
constexpr size_t WALK_STOPPED = 0;
constexpr size_t OUTSIDE = 1;
constexpr size_t STALE_MARK = 2;
constexpr size_t KICK_BELOW_TRIM = 3;
constexpr size_t END_PHASE_BELOW_TRIM = 4;
constexpr size_t ASYNC_KICK_ALLOCATED = 5;
constexpr size_t BIND_WHILE_SETTING = 6;
constexpr size_t BIND_WAITED = 7;

void seen([[maybe_unused]] size_t what, [[maybe_unused]] uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    SEEN[what].fetch_add(n, std::memory_order_relaxed);
#endif
}

#ifdef VICIOUS_DIAGNOSTICS
// The flips between two lines of SEEN.
constexpr uint64_t FLIPS_PER_LINE = 300;
std::atomic<uint64_t> FLIPS{0};
#endif

// A walk's bound where the title gives none (the entries of a batch, and the
// pages before the pool is known): a guard against a wrong offset on a title
// thread, far above what a batch holds.
constexpr size_t WALK_GUARD = size_t(1) << 16;

// The transient pool as `transient_pool_init` made it, and per page the
// cursor its holder had at its last kick (0: none since its last release).
struct Pool {
    size_t base = 0;
    size_t page = 0;
    uint32_t shift = 0;
    std::unique_ptr<std::atomic<size_t>[]> marks;
    size_t count = 0;

    // The mark of the page at `memory`, if it is a page of the pool.
    std::atomic<size_t>* mark(size_t memory) const {
        const size_t offset = memory - base;
        // (A page is a power of two; `shift` is its bits.)
        if ((offset & (page - 1)) != 0) return nullptr;
        const size_t i = offset >> shift;
        return i < count ? &marks[i] : nullptr;
    }
    // No page has a mark: each next one goes up whole.
    void forget() const {
        for (size_t i = 0; i < count; i++) marks[i].store(0, std::memory_order_relaxed);
    }
};

// The detours' own state: how far each frame heap's write-back job went (per
// heap of the table's written_back, the base it wrote back from, the end of
// its range and the title's frame count then; base 0: none since the last
// flip), and the transient pages' marks. The job writes on its thread and the
// flip reads on the update thread; a page's mark is set by its context's
// thread at a kick and taken by the enqueuing or discarding thread at its
// release, which follows the page's retirement. The enqueues and the discard
// are the only releases of a page to the free list.
std::mutex HEAPS_LOCK;
struct Wrote {
    size_t base = 0;
    size_t end = 0;
    uint64_t frame = 0;
};
Wrote HEAPS[3];
std::atomic<uint64_t> LATE_JOBS{0};
std::mutex POOL_LOCK;
std::atomic<Pool*> POOL{nullptr};

// The write-back job wrote heap `i` back from its base to `end`, while the
// title's frame count was `frame`.
void job_wrote(size_t i, size_t base, size_t end, uint64_t frame) {
    std::lock_guard l(HEAPS_LOCK);
    HEAPS[i] = {base, end, frame};
}

// Where the job's range of heap `i` ended, if it was of the buffer at `base`
// and of frame `frame`; forgotten either way (the flip moves the heap on).
// The title counts a frame, starts its job and turns the heaps, and nothing
// keeps the turn from being first: a job that comes after it writes the next
// frame's heap back while that is still being filled. The count at its write
// is then not the count at that heap's own flip, and the heap goes up whole.
std::optional<size_t> job_end(size_t i, size_t base, uint64_t frame) {
    Wrote was;
    {
        std::lock_guard l(HEAPS_LOCK);
        was = std::exchange(HEAPS[i], {});
    }
    if (was.base != base || base == 0) return std::nullopt;
    if (was.frame == frame) return was.end;
    // The first ten, then every thousandth.
    const uint64_t n = LATE_JOBS.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 10 || n % 1000 == 0)
        hle::log(Level::Info, TARGET,
                 "heap events: frame heap " + std::to_string(i + 1) + " was written back by the job of an earlier frame (" +
                     std::to_string(n) + " so far): it goes up whole");
    return std::nullopt;
}

// The transient pool, once the title has made it.
const Pool* pool(const Table& t, size_t image) {
    if (const Pool* p = POOL.load(std::memory_order_acquire)) return p;
    const auto& tp = t.transient;
    // The title's globals, aligned, in its mapped image; written once by
    // `transient_pool_init` before any page is handed out.
    const size_t base = global<uint64_t>(image + tp.pool_base);
    const size_t page = global<uint32_t>(image + tp.page_size);
    const size_t count = global<uint32_t>(image + tp.page_count);
    if (base == 0 || count == 0 || !std::has_single_bit(page)) return nullptr;
    std::lock_guard l(POOL_LOCK);
    if (const Pool* p = POOL.load(std::memory_order_acquire)) return p;
    // Kept for the process.
    Pool* p = new Pool();
    p->base = base;
    p->page = page;
    p->shift = uint32_t(std::countr_zero(page));
    p->count = count;
    p->marks = std::make_unique<std::atomic<size_t>[]>(count);
    for (size_t i = 0; i < count; i++) p->marks[i].store(0, std::memory_order_relaxed);
    POOL.store(p, std::memory_order_release);
    return p;
}

#ifdef VICIOUS_DIAGNOSTICS
// The line of what the detours saw (SEEN).
void print_seen() {
    const auto n = [](size_t i) { return std::to_string(SEEN[i].load(std::memory_order_relaxed)); };
    hle::log(Level::Debug, TARGET,
             "heap events: since the start: page walks stopped at the pool's length " + n(WALK_STOPPED) +
                 ", pages or cursors outside the pool " + n(OUTSIDE) + ", marks of a page's earlier lifetime " +
                 n(STALE_MARK) + "; bytes below the trimmed cursor at the nested enqueue: kicks " +
                 n(KICK_BELOW_TRIM) + ", ends of phase " + n(END_PHASE_BELOW_TRIM) +
                 "; transient bytes allocated inside an async kick " + n(ASYNC_KICK_ALLOCATED) +
                 "; material binds ended while a material setter ran " + n(BIND_WHILE_SETTING) +
                 ", waiting for a setter of the bound material " + n(BIND_WAITED));
}
#endif

// In place of `xmem_cache_writeback_range(address, len)`: the range is
// final; a range from the current base of a heap the job writes back is the
// job's (no other writer starts there), and its end is that heap's mark.
// The function itself writes the processor's caches back line by line, for a
// card that reads past them. Here the card's bytes are copies the processor
// makes, or are read through its caches: nothing is written back, and what
// the function returns is the last byte's address, as its own first
// instruction has it.
uint64_t written_back(size_t address, size_t len) {
    if (!on()) return original<uint64_t (*)(size_t, size_t)>(WRITEBACK)(address, len);
    if (const Table* t = table()) {
        const auto& g = t->frame_heaps;
        if (address != 0 && address == global<uint64_t>(IMAGE + g.gpupool) && len == global<uint64_t>(IMAGE + g.gpupool_size))
            vicious_gpu_heapfeed_lasting(address, len);
        if (len > 0) written_wide(address, len, WRITE_BACK);
        for (size_t i = 0; i < 3; i++) {
            // The title's global, eight bytes per heap.
            const size_t base = global<uint64_t>(IMAGE + g.base + 8 * g.written_back[i]);
            if (base != 0 && base == address)
                job_wrote(i, base, address + len, global<uint64_t>(IMAGE + g.frame_count));
        }
    }
    return address + len - 1;
}

#ifdef VICIOUS_DIAGNOSTICS
// The names of the buffers of frame heaps 1 to 5, by heap and buffer slot,
// for the check's report.
constexpr std::string_view FRAME_HEAP_BUFFERS[5][3] = {
    {"frame heap 1, buffer 0", "frame heap 1, buffer 1", "frame heap 1, buffer 2"},
    {"frame heap 2, buffer 0", "frame heap 2, buffer 1", "frame heap 2, buffer 2"},
    {"frame heap 3, buffer 0", "frame heap 3, buffer 1", "frame heap 3, buffer 2"},
    {"frame heap 4, buffer 0", "frame heap 4, buffer 1", "frame heap 4, buffer 2"},
    {"frame heap 5, buffer 0", "frame heap 5, buffer 1", "frame heap 5, buffer 2"},
};
constexpr std::string_view GPUPOOL_NAME = "the gpupool region";

vicious_gpu_heapfeed_region region(std::string_view name, size_t from, size_t to) {
    return {reinterpret_cast<const uint8_t*>(name.data()), name.size(), from, to};
}
#endif

// `t` is the table of the image at `image`, whose frame heaps and pool are
// laid out.
void flip_ranges(const Table& t, size_t image) {
    const auto& f = t.frame_heaps;
    const uint64_t frame = global<uint64_t>(image + f.frame_count);
    for (size_t i = 0; i < 3; i++) {
        const size_t heap = f.written_back[i];
        // Eight bytes per heap each; the state's low dword is the bottom
        // cursor.
        const size_t base = global<uint64_t>(image + f.base + 8 * heap);
        const uint64_t state = global<uint64_t>(image + f.state + 8 * heap);
        const size_t start = job_end(i, base, frame).value_or(base);
        const size_t end = base + size_t(uint32_t(state));
        if (base != 0 && end > start) written_wide(start, end - start, FLIP_EVENT);
    }
    static std::vector<size_t> cards;  // the flip has one thread
    cards.clear();
    for (const size_t heap : f.cards) {
        // A u32 per heap each and the heap's buffer slots.
        const size_t count = std::min<size_t>(global<uint32_t>(image + f.counts + 4 * heap), f.buffer_slots);
        const size_t size = global<uint32_t>(image + f.sizes + 4 * heap);
        for (size_t slot = 0; slot < count; slot++) {
            const size_t buffer = global<uint64_t>(image + f.buffers + f.buffer_stride * heap + 8 * slot);
            if (buffer != 0 && size != 0) {
                cards.push_back(buffer);
                cards.push_back(buffer + size);
            }
        }
    }
    vicious_gpu_heapfeed_cards_own(cards.data(), cards.size() / 2);
#ifdef VICIOUS_DIAGNOSTICS
    // The heap's parts by name, for the check's report: every buffer of frame
    // heaps 1 to 5 and the gpupool region.
    std::vector<vicious_gpu_heapfeed_region> parts;
    for (size_t heap = 1; heap < 6; heap++) {
        // As above.
        const size_t count = std::min<size_t>(global<uint32_t>(image + f.counts + 4 * heap), f.buffer_slots);
        const size_t size = global<uint32_t>(image + f.sizes + 4 * heap);
        for (size_t slot = 0; slot < std::min<size_t>(count, 3); slot++) {
            const size_t buffer = global<uint64_t>(image + f.buffers + f.buffer_stride * heap + 8 * slot);
            if (buffer != 0 && size != 0) parts.push_back(region(FRAME_HEAP_BUFFERS[heap - 1][slot], buffer, buffer + size));
        }
    }
    // The gpupool region's address and size.
    const size_t gpupool = global<uint64_t>(image + f.gpupool);
    const size_t bytes = global<uint64_t>(image + f.gpupool_size);
    if (gpupool != 0 && bytes != 0) parts.push_back(region(GPUPOOL_NAME, gpupool, gpupool + bytes));
    vicious_gpu_heapfeed_regions(parts.data(), parts.size());
#endif
    const auto& tp = t.transient;
    const size_t transient = global<uint64_t>(image + tp.pool_base);
    const size_t transient_bytes = global<uint64_t>(image + tp.pool_size);
    vicious_gpu_heapfeed_transient_pool(transient, transient + transient_bytes);
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_heapfeed_flipped();
#endif
}

// In place of `frameheap_flip()`: before the function, the bottom-up ranges
// of heaps 1 to 3 that the job did not write back (from its mark, or from the
// base without one, to the bottom cursor), the buffers of heaps 4 and 5 as
// the card's own, the transient pool, and the flip.
uint64_t flipping() {
    const auto f = original<uint64_t (*)()>(FLIP);
    // The tick's frame is built: its number goes to the render thread.
    vicious_gpu_reflex_frame_built();
    if (!on()) return f();
    if (const Table* t = table()) {
        // The table's globals of this image; the flip runs on the update
        // thread with the render thread idle, so each heap's base and cursors
        // are those of the ending frame.
        flip_ranges(*t, IMAGE);
#ifdef VICIOUS_DIAGNOSTICS
        const uint64_t flips = FLIPS.fetch_add(1, std::memory_order_relaxed) + 1;
        if (flips % FLIPS_PER_LINE == 0) print_seen();
#endif
    }
    return f();
}

// Each page on one chain of a batch's entries: the chain whose head is at
// `head_at` of an entry and whose link is at `next_at` of a page record.
// `batch` is a submit batch the title passed to an enqueue or a discard,
// alive for the call, laid out as the table says; `t` is the table of the
// image at `image`. `each(pool, memory, page size)`.
template <class F>
void walk_pages(const Table& t, size_t image, size_t batch, size_t head_at, size_t next_at, F each) {
    const auto& tp = t.transient;
    const Pool* p = pool(t, image);
    // The title's global.
    const size_t page = p ? p->page : size_t(global<uint32_t>(image + tp.page_size));
    if (batch == 0 || page == 0) return;
    // A page is on one chain at a time.
    const size_t most = p ? p->count : WALK_GUARD;
    size_t entries = 0, pages = 0;
    // The batch's entries and their page chains, each ending at 0, every link
    // read only when not 0.
    size_t entry = load<uint64_t>(batch + tp.batch_entries_at);
    while (entry != 0) {
        entries++;
        if (entries > WALK_GUARD) {
            seen(WALK_STOPPED, 1);
            // (the pages not reached keep marks of what they held)
            if (p) p->forget();
            return;
        }
        size_t record = load<uint64_t>(entry + head_at);
        while (record != 0) {
            pages++;
            if (pages > most) {
                seen(WALK_STOPPED, 1);
                if (p) p->forget();
                return;
            }
            each(p, size_t(load<uint64_t>(record + tp.page_memory_at)), page);
            record = load<uint64_t>(record + next_at);
        }
        entry = load<uint64_t>(entry + tp.entry_next_at);
    }
}

// Each page on the freed chains of a batch's entries, the pages the title
// releases with the batch.
template <class F>
void walk_freed(const Table& t, size_t image, size_t batch, F each) {
    walk_pages(t, image, batch, t.transient.entry_freed_at, t.transient.page_next_at, each);
}

// One released page at `memory`, `page` bytes: its range goes to `into`.
void release_page(const Pool* p, size_t memory, size_t page, Ranges& into) {
    if (memory == 0) {
        seen(OUTSIDE, 1);
        return;
    }
    const size_t end = memory + page;
    size_t mark = 0;
    if (std::atomic<size_t>* m = p ? p->mark(memory) : nullptr)
        mark = m->exchange(0, std::memory_order_acq_rel);
    else
        seen(OUTSIDE, 1);
    size_t top = end;
    if (mark != 0) {
        if (mark >= memory && mark <= end) {
            top = mark;
        } else {
            seen(STALE_MARK, 1);
        }
    }
    if (top > memory) into.add(memory, top - memory);
}

// The pages on the freed chains of a batch's entries are final: each goes up
// whole, or below its mark if it was kicked (the bytes above went up at the
// kicks), and its mark is forgotten.
void release_freed(const Table& t, size_t image, size_t batch) {
    static thread_local std::vector<size_t> room;
    Ranges released(room);
    walk_freed(t, image, batch,
               [&](const Pool* p, size_t memory, size_t page) { release_page(p, memory, page, released); });
    released.tell(TRANSIENT_RELEASE);
}

// What a keep-enqueue's context holds at its nested enqueue: its kept page's
// memory (0: none), and the page it kept at its keep-enqueue before with the
// cursor it had there, if it has left that page since.
struct Held {
    size_t kept = 0;
    std::optional<std::pair<size_t, size_t>> left;
};

// Per context (its page state's address): the page it kept at its last
// keep-enqueue of the graphics queue and its cursor there, which is that
// page's mark until the page is released.
// (In parts by the context's address, each with a lock of its own: every
// recording thread asks at each of its keep-enqueues.)
struct alignas(64) LastKept {
    core::SmallLock lock;
    std::unordered_map<size_t, std::pair<size_t, size_t>> pages;
};
LastKept* const LAST_KEPT = new LastKept[16];

// The pages a batch of the graphics queue names, at its enqueue. Its freed
// pages are final (release_freed). So are the pages its context retired and
// still holds: a context changes page when the current one is full and drops
// only its own reference to the old one (`transient_alloc_new_page`), while
// every constants block bound from it keeps one until its slot is bound
// again or the context closes (`gctx_release_slot_page_refs`, which no kick
// calls). Such a page is on no freed chain and is not the kept page, and the
// lists a kick enqueues read it: with the map on screen the
// post-processing chain's constants lie at the top of a task's first page,
// the map's draws fill the pages after it, and the kick that follows posts
// the chain's lists, whose constants the card then read as the page's
// earlier lifetime had left them (one run: in 174 of 299 map frames, the
// title's bytes right at the bind and at the submission). The title names
// those pages at the enqueue: every page first taken since the context's
// enqueue before is on a chain of the batch's entries
// (`transient_page_take`), and the one other page written since then is the
// page kept there, which the layer knows by its mark. Each that is neither
// freed nor kept goes up, whole, or below its mark: nothing but the CPU
// writes a page of the pool, and below a retired page's last cursor lie
// bytes no list of this lifetime reads. Its release later sends it again.
void enqueue_pages(const Table& t, size_t image, size_t batch, const Held& held) {
    const auto& tp = t.transient;
    static thread_local std::vector<size_t> freed, room;
    freed.clear();
    Ranges released(room);
    walk_freed(t, image, batch, [&](const Pool* p, size_t memory, size_t page) {
        freed.push_back(memory);
        release_page(p, memory, page, released);
    });
    released.tell(TRANSIENT_RELEASE);
    std::sort(freed.begin(), freed.end());
    Ranges retired(room);
    walk_pages(t, image, batch, tp.entry_taken_at, tp.page_next_taken_at, [&](const Pool*, size_t memory, size_t page) {
        if (memory != 0 && memory != held.kept && !std::binary_search(freed.begin(), freed.end(), memory))
            retired.add(memory, page);
    });
    retired.tell(TRANSIENT_RETIRED);
    // The page kept at the keep-enqueue before, left since and not released
    // with this batch (its mark is still that cursor).
    if (held.left) {
        const auto [memory, cursor] = *held.left;
        if (cursor > memory) {
            const Pool* p = pool(t, image);
            if (std::atomic<size_t>* mark = p ? p->mark(memory) : nullptr;
                mark && mark->load(std::memory_order_acquire) == cursor)
                written(memory, cursor - memory, TRANSIENT_RETIRED);
        }
    }
}

// A context's page state as it stands.
struct PageState {
    // The page record (0: no page), the page's memory and the cursor.
    size_t record = 0;
    size_t memory = 0;
    size_t cursor = 0;
    // The bytes left below the cursor.
    size_t left = 0;
};

// `cmdbuf` is a context's page state, laid out as `t` says.
PageState page_state(const Table& t, size_t cmdbuf) {
    const auto& tp = t.transient;
    PageState s;
    s.record = load<uint64_t>(cmdbuf + tp.page_at);
    s.memory = s.record == 0 ? 0 : size_t(load<uint64_t>(s.record + tp.page_memory_at));
    s.cursor = load<uint64_t>(cmdbuf + tp.cursor_at);
    s.left = load<uint32_t>(cmdbuf + tp.left_at);
    return s;
}

// Where a cursor stands after the trim before a keep-enqueue.
size_t trimmed(const Table& t, const PageState& state) {
    return state.cursor - std::min(state.cursor % t.transient.trim, state.left);
}

// The kept page of `cmdbuf` as it stands: from its cursor up to its mark, or
// to its end without one, is final, and the mark moves to the cursor. The
// state read, if the context has a page in the pool.
std::optional<PageState> kept(const Table& t, size_t image, size_t cmdbuf) {
    const PageState state = page_state(t, cmdbuf);
    if (state.record == 0) return std::nullopt;
    const Pool* p = pool(t, image);
    if (!p) return std::nullopt;
    const size_t end = state.memory + p->page;
    if (state.memory == 0 || state.cursor < state.memory || state.cursor > end) {
        seen(OUTSIDE, 1);
        return std::nullopt;
    }
    // A page outside the pool has no mark: its kicks and its release each
    // tell it whole.
    size_t previous = 0;
    if (std::atomic<size_t>* mark = p->mark(state.memory))
        previous = mark->exchange(state.cursor, std::memory_order_acq_rel);
    else
        seen(OUTSIDE, 1);
    size_t top = end;
    if (previous != 0) {
        if (previous >= state.cursor && previous <= end) {
            top = previous;
        } else {
            seen(STALE_MARK, 1);
        }
    }
    if (top > state.cursor) written(state.cursor, top - state.cursor, TRANSIENT_KICK);
    return state;
}

// A keep-enqueue of the graphics queue running on this thread: its context's
// page state, that state at the outer function's entry, and the count of
// SEEN for the cursor's fall beyond the trim.
struct Keeping {
    size_t cmdbuf;
    PageState entry;
    size_t below_trim;
};

// The keep-enqueue this thread is in, until the nested enqueue takes it or
// the outer function returns.
thread_local std::optional<Keeping> KEEPING;

// The note of a keep-enqueue, cleared when the outer function returns.
class KeepNote {
public:
    explicit KeepNote(const Keeping& keeping) : was_(std::exchange(KEEPING, keeping)) {}
    ~KeepNote() { KEEPING = was_; }
    KeepNote(const KeepNote&) = delete;
    KeepNote& operator=(const KeepNote&) = delete;

private:
    std::optional<Keeping> was_;
};

// At the nested enqueue of a keep-enqueue on this thread (after the list
// close and the trim, before anything is posted): the kept page from the
// cursor as it stands now, and how far the cursor fell beyond the trim since
// the outer entry, on the same page. What the context holds, for
// enqueue_pages.
Held kept_at_enqueue(const Table& t, size_t image, const Keeping& keeping) {
    const std::optional<PageState> now = kept(t, image, keeping.cmdbuf);
    std::optional<std::pair<size_t, size_t>> before;
    {
        LastKept& kept_here = LAST_KEPT[keeping.cmdbuf * 0x9E37'79B9'7F4A'7C15ull >> 60];
        std::lock_guard l(kept_here.lock);
        if (!now) {
            kept_here.pages.erase(keeping.cmdbuf);
            return Held{};
        }
        const auto [e, first] = kept_here.pages.try_emplace(keeping.cmdbuf, now->memory, now->cursor);
        if (!first) before = std::exchange(e->second, {now->memory, now->cursor});
    }
    if (now->record == keeping.entry.record) {
        const size_t expected = trimmed(t, keeping.entry);
        if (now->cursor < expected) seen(keeping.below_trim, expected - now->cursor);
    }
    Held held;
    held.kept = now->memory;
    if (before && before->first != now->memory) held.left = before;
    return held;
}

// In place of `frame_gpuqueue_enqueue_lists(batch, ...)`: a keep-enqueue
// this thread is in reports its context's kept page; the batch's freed pages
// are final, and the pages its context retired and still holds
// (enqueue_pages); then the function.
uint64_t enqueueing_lists(size_t batch, size_t b, size_t c) {
    const auto f = original<uint64_t (*)(size_t, size_t, size_t)>(ENQUEUE_LISTS);
    if (!on()) return f(batch, b, c);
    if (const Table* t = table()) {
        // The context of the keep-enqueue this call is nested in, on this
        // thread.
        const std::optional<Keeping> keeping = std::exchange(KEEPING, std::nullopt);
        const Held held = keeping ? kept_at_enqueue(*t, IMAGE, *keeping) : Held{};
        // The batch the title passed, alive for this call.
        enqueue_pages(*t, IMAGE, batch, held);
    }
    return f(batch, b, c);
}

// In place of `frame_gpuqueue_enqueue_batch(queue, batch, ...)`: the batch's
// freed pages are final; then the function.
uint64_t enqueueing_batch(size_t queue, size_t batch, size_t c) {
    const auto f = original<uint64_t (*)(size_t, size_t, size_t)>(ENQUEUE_BATCH);
    if (!on()) return f(queue, batch, c);
    if (const Table* t = table()) release_freed(*t, IMAGE, batch);
    return f(queue, batch, c);
}

// In place of `frame_gpuqueue_discard_batch_items_q(queue, batch)`: the pages
// on the batch's freed chains go back to the free list unexecuted; nothing
// goes up (no list reads them), and their marks are forgotten so that none
// outlives the release. Then the function.
uint64_t discarding(size_t queue, size_t batch) {
    const auto f = original<uint64_t (*)(size_t, size_t)>(DISCARD_BATCH);
    if (!on()) return f(queue, batch);
    if (const Table* t = table()) {
        walk_freed(*t, IMAGE, batch, [](const Pool* p, size_t memory, size_t) {
            if (std::atomic<size_t>* mark = p ? p->mark(memory) : nullptr) mark->store(0, std::memory_order_release);
        });
    }
    return f(queue, batch);
}

// In place of `gctx_kick_q(cmdbuf, &token, ctx)`: the kick is noted on this
// thread for the nested `frame_gpuqueue_enqueue_lists`, which reports the
// kept page after the close and the trim; then the function.
uint64_t kicking(size_t cmdbuf, size_t token, size_t ctx) {
    const auto f = original<uint64_t (*)(size_t, size_t, size_t)>(KICK);
    if (!on()) return f(cmdbuf, token, ctx);
    const Table* t = table();
    if (!t) return f(cmdbuf, token, ctx);
    // The context's page state the title passed, alive for this call.
    const KeepNote note(Keeping{cmdbuf, page_state(*t, cmdbuf), KICK_BELOW_TRIM});
    return f(cmdbuf, token, ctx);
}

// In place of `gctx_end_phase_submit(ctx)`: when the context's flag says it
// enqueues, as kicking for its page state; then the function.
uint64_t phase_submitting(size_t ctx) {
    const auto f = original<uint64_t (*)(size_t)>(END_PHASE_SUBMIT);
    if (!on()) return f(ctx);
    const Table* t = table();
    // The context the title passed, alive for this call: its flag byte and
    // its page state.
    if (!t || load<uint8_t>(ctx + t->transient.submit_flag_at) != t->transient.submit_flag) return f(ctx);
    const size_t cmdbuf = ctx + t->transient.context_cmdbuf_at;
    const KeepNote note(Keeping{cmdbuf, page_state(*t, cmdbuf), END_PHASE_BELOW_TRIM});
    return f(ctx);
}

// In place of `cctx_kick_async_q(cmdbuf, &token, cctx)`: the kept page from
// its cursor at entry is final (the batch may be enqueued on another thread
// before the function returns); then the function, and if the cursor fell
// beyond the trim meanwhile on the same page, those bytes too, counted, with
// the mark lowered to the cursor.
uint64_t kicking_async(size_t cmdbuf, size_t token, size_t cctx) {
    const auto f = original<uint64_t (*)(size_t, size_t, size_t)>(KICK_ASYNC);
    if (!on()) return f(cmdbuf, token, cctx);
    const Table* t = table();
    if (!t) return f(cmdbuf, token, cctx);
    // The context's page state the title passed, alive for this call and
    // after it (its context's).
    const std::optional<PageState> entry = kept(*t, IMAGE, cmdbuf);
    const uint64_t result = f(cmdbuf, token, cctx);
    if (entry) {
        const PageState now = page_state(*t, cmdbuf);
        const size_t expected = trimmed(*t, *entry);
        if (now.record == entry->record && now.cursor < expected) {
            written(now.cursor, entry->cursor - now.cursor, TRANSIENT_KICK);
            const Pool* p = pool(*t, IMAGE);
            if (std::atomic<size_t>* mark = p ? p->mark(entry->memory) : nullptr)
                mark->store(now.cursor, std::memory_order_release);
            seen(ASYNC_KICK_ALLOCATED, expected - now.cursor);
        }
    }
    return result;
}

// A material's instances as its structures hold them now: S, the handles H
// (0: none), the blocks n and the table's slots t.
struct Instances {
    size_t shader = 0;
    size_t handles = 0;
    size_t blocks = 0;
    size_t slots = 0;
};

// `material` is 0 or a material the title passed, alive for the call, laid
// out as `t` says.
std::optional<Instances> instances(const Table& t, size_t material) {
    const auto& m = t.materials;
    if (material == 0) return std::nullopt;
    // P at +0, S at P+0, each read only when not 0.
    const size_t p = load<uint64_t>(material);
    if (p == 0) return std::nullopt;
    const size_t shader = load<uint64_t>(p);
    if (shader == 0) return std::nullopt;
    Instances of;
    of.shader = shader;
    of.handles = load<uint64_t>(material + m.handles_at);
    of.blocks = load<uint8_t>(shader + m.block_count_at);
    of.slots = load<uint8_t>(p + m.table_slots_at);
    return of;
}

// The instances, if the material has handles.
std::optional<Instances> with_handles(const Table& t, size_t material) {
    std::optional<Instances> of = instances(t, material);
    if (of && of->handles == 0) return std::nullopt;
    return of;
}

// Handle `i` of the instances (its pointer at +0).
size_t handle(const Table& t, const Instances& of, size_t i) { return of.handles + t.materials.handle * i; }

// `of` was read by instances with handles; handle `i` exists.
uint64_t stamp(const Table& t, const Instances& of, size_t i) {
    return load<uint64_t>(handle(t, of, i) + t.materials.stamp_at);
}

// Block `k`'s instance is final.
void block_written(const Table& t, const Instances& of, size_t k) {
    if (k >= of.blocks) return;
    // Handle k of n, and the shader's sizes (u16 each), read only when not 0.
    const size_t sizes = load<uint64_t>(of.shader + t.materials.block_sizes_at);
    if (sizes == 0) return;
    const size_t size = load<uint16_t>(sizes + 2 * k);
    const size_t ptr = load<uint64_t>(handle(t, of, k));
    if (ptr != 0 && size != 0) written(ptr, size, MATERIAL);
}

// The texture-index table's instance is final.
void table_written(const Table& t, const Instances& of) {
    if (of.slots == 0) return;
    // With slots, the handles are n + 1 and the table's is H[n].
    const size_t ptr = load<uint64_t>(handle(t, of, of.blocks));
    if (ptr != 0) written(ptr, t.materials.table_slot * of.slots, MATERIAL);
}

// The setters of a material's instances in flight, which can be inside their
// function while another thread binds that material
// (`gbuf_material_set_cb_param_q`, `gbuf_material_set_texture_index_q`,
// `gbuf_material_rebuild_texture_indices_q`), by the material each was
// passed, one entry per setter. A setter that replaces a stamped instance
// stores the new handle before it fills the new instance (set_texture_index:
// handle @0x144F66A7D, copy of the old table @0x144F66A8E, the slot
// @0x144F66A2D; rebuild: handle @0x14249A909, the table @0x14249A929;
// set_cb_param: handle @0x144F969E6, the block @0x144F96A0A), and one that
// finds the instance unstamped writes it in place; neither holds anything
// against a bind. A bind in between binds and stamps the handle as it then
// stands, and the bytes the bind's detour took are of an instance still
// being written. The card reads them when the list that bound them executes,
// which can come before the setter's own announcement at its return; on the
// console the card reads memory at that moment, long after the setter is
// done. So a bind whose material has a setter in flight ends only when that
// setter's announcement is queued (setters_done): what was queued for the
// bind is then complete, the setter's copy taken after the bind's and
// applied after it. The setters take only the pool's free-list lock
// (`xmem_matcb_pool_free_deferred`, held by it and the deferred-free tick for
// a few stores, never across a wait) and the current thread's allocator, and
// their detours the feed's lock (never held across a wait); none of them
// waits for a recording thread, and none calls a bind, so a waiting bind
// cannot hold up what it waits for. The other two writers of the pool are
// not among them: every caller found of the instances' creation
// (`gbuf_material_cb_instances_create_q`) and of the copy of a parameter
// (`gbuf_material_copy_param_q`, which takes texture slot references before
// it runs the texture-index setter, itself counted) passes a material
// placed, cloned or made in the same call.
std::mutex SETTERS_LOCK;
std::vector<size_t>& SETTERS = *new std::vector<size_t>();
std::condition_variable& SETTERS_DONE = *new std::condition_variable();

// How many entries SETTERS holds: read by every bind with no lock, so that
// binds take the lock only while some setter is in flight.
std::atomic<size_t> SETTING{0};

// A setter of the material's instances in flight on this thread, from before
// its function to after its announcement.
class Setting {
public:
    // Entered before the title's function: the count's increment is a locked
    // instruction, so it is visible before any store or load of the function
    // (the handle's store, the stamp's test).
    explicit Setting(size_t material) : material_(material) {
        std::lock_guard l(SETTERS_LOCK);
        SETTERS.push_back(material);
        SETTING.fetch_add(1, std::memory_order_seq_cst);
    }
    // Left after the setter's announcement is queued.
    ~Setting() {
        {
            std::lock_guard l(SETTERS_LOCK);
            if (auto e = std::find(SETTERS.begin(), SETTERS.end(), material_); e != SETTERS.end()) {
                *e = SETTERS.back();
                SETTERS.pop_back();
            }
            SETTING.fetch_sub(1, std::memory_order_seq_cst);
        }
        SETTERS_DONE.notify_all();
    }
    Setting(const Setting&) = delete;
    Setting& operator=(const Setting&) = delete;

private:
    size_t material_;
};

// At the end of a bind of `material`, with a setter in flight somewhere:
// waits until no setter of `material` is (its announcement is queued).
void setters_done(size_t material) {
    seen(BIND_WHILE_SETTING, 1);
    std::unique_lock l(SETTERS_LOCK);
    const auto setting = [&] { return std::find(SETTERS.begin(), SETTERS.end(), material) != SETTERS.end(); };
    if (!setting()) return;
    seen(BIND_WAITED, 1);
    SETTERS_DONE.wait(l, [&] { return !setting(); });
}

// Twin brothers of skin at `material`, as carver walked off them.
void material_written(size_t material, bool blocks) {
    const Table* t = table();
    if (!t) return;
    // The material the title passed to the writer, alive at its return; the
    // handles read only when not 0.
    const std::optional<Instances> of = with_handles(*t, material);
    if (!of) return;
    if (blocks)
        for (size_t k = 0; k < of->blocks; k++) block_written(*t, *of, k);
    table_written(*t, *of);
}

// In place of `gbuf_material_cb_instances_create_q(material)`: the function,
// then every block and the table.
uint64_t material_created(size_t material) {
    const auto f = original<uint64_t (*)(size_t)>(MATERIAL_CREATE);
    if (!on()) return f(material);
    const uint64_t result = f(material);
    material_written(material, true);
    return result;
}

// In place of `gbuf_material_set_cb_param_q(material, param, source, size)`:
// the function, then the parameter's block (its handle read after the
// function, which may have replaced it); parameter 0 writes nothing. A
// setter in flight (Setting) from before the function to after the block.
uint64_t material_param_set(size_t material, size_t param_arg, size_t source, size_t size) {
    const auto f = original<uint64_t (*)(size_t, size_t, size_t, size_t)>(MATERIAL_SET_PARAM);
    if (!on()) return f(material, param_arg, source, size);
    const Setting setting(material);
    const uint64_t result = f(material, param_arg, source, size);
    // A byte, in the low byte of its register.
    const size_t param = param_arg & 0xff;
    const Table* t = table();
    if (param != 0 && t) {
        const auto& m = t->materials;
        // The material the title passed, alive at the return: its shader's
        // parameter table (read only when not 0) and the block it names.
        if (const std::optional<Instances> of = with_handles(*t, material)) {
            const size_t params = load<uint64_t>(of->shader + m.params_at);
            if (params != 0) {
                const uint16_t k = load<uint16_t>(params + m.param_stride * (param - 1) + m.param_block_at);
                block_written(*t, *of, k);
            }
        }
    }
    return result;
}

// In place of `gbuf_material_copy_param_q(material, param, source, source
// param)`: the function, then, for a constant parameter, its block, which the
// function wrote whole in place whatever the instance's stamp.
uint64_t material_param_copied(size_t material, size_t param_arg, size_t source, size_t source_param) {
    const auto f = original<uint64_t (*)(size_t, size_t, size_t, size_t)>(MATERIAL_COPY_PARAM);
    if (!on()) return f(material, param_arg, source, source_param);
    const uint64_t result = f(material, param_arg, source, source_param);
    // A byte, in the low byte of its register.
    const size_t param = param_arg & 0xff;
    const Table* t = table();
    if (param != 0 && t) {
        const auto& m = t->materials;
        // The material the title passed, alive at the return: its shader's
        // parameter table (read only when not 0), the parameter's kind and
        // the block it names.
        if (const std::optional<Instances> of = with_handles(*t, material)) {
            const size_t params = load<uint64_t>(of->shader + m.params_at);
            if (params != 0) {
                const size_t record = params + m.param_stride * (param - 1);
                if (load<uint8_t>(record + m.param_kind_at) == m.param_constant)
                    block_written(*t, *of, load<uint16_t>(record + m.param_block_at));
            }
        }
    }
    return result;
}

// In place of `gbuf_material_set_texture_index_q(material, slot)`: the
// function, then the table; its value passed back. A setter in flight
// (Setting) from before the function to after the table.
uint64_t material_texture_set(size_t material, size_t slot) {
    const auto f = original<uint64_t (*)(size_t, size_t)>(MATERIAL_SET_TEXTURE);
    if (!on()) return f(material, slot);
    const Setting setting(material);
    const uint64_t result = f(material, slot);
    material_written(material, false);
    return result;
}

// In place of `gbuf_material_rebuild_texture_indices_q(material)`: the
// function, then the table. A setter in flight (Setting) from before the
// function to after the table.
uint64_t material_textures_rebuilt(size_t material) {
    const auto f = original<uint64_t (*)(size_t)>(MATERIAL_REBUILD_TEXTURES);
    if (!on()) return f(material);
    const Setting setting(material);
    const uint64_t result = f(material);
    material_written(material, false);
    return result;
}

#ifdef VICIOUS_DIAGNOSTICS
// The places a material's table is looked at (vicious_gpu tableslots).
constexpr size_t TABLESLOTS_BIND = 0;
constexpr size_t TABLESLOTS_HIT = 1;

// Diagnostics: the title names the texture-index table of `material` for the
// card at `place`; its slots as they stand are counted by what each names
// (vicious_gpu tableslots). `of` was read by instances of `material` with
// handles.
void table_looked(size_t place, size_t material, const Instances& of) {
    const Table* t = table();
    if (!t || of.slots == 0) return;
    // With slots the table's handle is H[n], and its instance holds that many
    // slots; the title's global.
    const size_t ptr = load<uint64_t>(handle(*t, of, of.blocks));
    if (ptr == 0) return;
    const uint64_t base = global<uint64_t>(IMAGE + t->materials.view_index_base);
    uint32_t slots[256] = {};
    const size_t n = std::min<size_t>(of.slots, 256);
    for (size_t i = 0; i < n; i++) slots[i] = load<uint32_t>(ptr + t->materials.table_slot * i);
    vicious_gpu_tableslots_table(place, material, ptr, base, slots, n);
}
#endif

// In place of `gbuf_material_bind_instances_q(material, ctx, descriptor)`:
// each handle the descriptor names whose stamp is 0 (bound for the first
// time since it was written; a later writer of a stamped handle replaces it)
// is final; then the function, which reads the handles again, binds and
// stamps them all; then, while a setter of the material is in flight, the
// wait for its announcement (setters_done). The function's stamps and the
// load of SETTING are kept in order by a full fence: a setter that the load
// does not see had not entered when the stamps were stored, so its stamp
// test finds them and it writes a new instance this bind did not name; one
// that published a handle this bind read had entered before (the title's
// stores and loads keep their order on x86-64, and the entry is a locked
// instruction). Once per draw: a load per named handle when there is
// nothing to copy, the fence, and a load of the count.
uint64_t material_binding(size_t material, size_t ctx, size_t descriptor) {
    const auto f = original<uint64_t (*)(size_t, size_t, size_t)>(MATERIAL_BIND);
    if (!on() || descriptor == 0) return f(material, ctx, descriptor);
    if (const Table* t = table()) {
        const auto& m = t->materials;
        // The material and the descriptor the title passed, alive for this
        // call: the descriptor's bytes as the table lays them out, the
        // handles it names (which the function stamps).
        if (const std::optional<Instances> of = with_handles(*t, material)) {
            const uint8_t root = load<uint8_t>(descriptor + m.bind_root_at);
            const uint8_t view = load<uint8_t>(descriptor + m.bind_view_at);
            if ((root != m.no_root_constant || view != 0) && of->slots != 0) {
#ifdef VICIOUS_DIAGNOSTICS
                table_looked(TABLESLOTS_BIND, material, *of);
#endif
                if (stamp(*t, *of, of->blocks) == 0) table_written(*t, *of);
            }
            const size_t textures = load<uint8_t>(descriptor + m.bind_textures_at);
            const size_t blocks_at = descriptor + m.bind_textures_at + 1 + textures;
            const size_t named = load<uint8_t>(blocks_at);
            for (size_t j = 0; j < named; j++) {
                const size_t k = load<uint8_t>(blocks_at + 1 + j);
                if (k < of->blocks && stamp(*t, *of, k) == 0) block_written(*t, *of, k);
            }
        }
    }
    const uint64_t result = f(material, ctx, descriptor);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (SETTING.load(std::memory_order_relaxed) != 0) setters_done(material);
    return result;
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics, in place of the hit records' builder `sub_144EE0570`: the
// function, then the material's table when the record names it.
uint64_t hit_record_built(size_t geometry, size_t record, size_t a3, size_t a4, size_t a5, size_t a6) {
    const auto f = original<uint64_t (*)(size_t, size_t, size_t, size_t, size_t, size_t)>(HIT_RECORD);
    const uint64_t result = f(geometry, record, a3, a4, a5, a6);
    const Table* t = table();
    if (t && geometry != 0 && record != 0) {
        // The geometry and the record the title passed, alive for this call;
        // the material at the geometry's +0, as the function read it.
        if (load<uint32_t>(record + t->hit_table_at) != 0) {
            const size_t material = load<uint64_t>(geometry);
            if (const std::optional<Instances> of = with_handles(*t, material))
                table_looked(TABLESLOTS_HIT, material, *of);
        }
    }
    return result;
}
#endif

// In place of `gpupool_record48_rebuild_q(set)`: whether it writes a record
// is read at entry; then the function, and the record it wrote, by the index
// it returns (passed back).
uint64_t record_rebuilt(size_t set) {
    const auto f = original<uint64_t (*)(size_t)>(RECORD_REBUILD);
    if (!on()) return f(set);
    const Table* t = table();
    if (!t) return f(set);
    const auto& r = t->record_pool;
    // The set the title passed, alive for this call.
    const bool writes = set != 0 && load<int64_t>(set + r.rebuild_at) < 0;
    const uint64_t result = f(set);
    if (writes) {
        // The title's global, the pool's descriptor (read only when not 0):
        // its records' base and stride.
        const size_t pool_at = global<uint64_t>(IMAGE + r.pool);
        if (pool_at != 0) {
            const size_t records = load<uint64_t>(pool_at + r.records_at);
            const size_t stride = load<uint32_t>(pool_at + r.stride_at);
            const size_t index = size_t(result & r.index_mask);
            if (records != 0) written(records + index * stride, r.record, RECORD_POOL);
        }
    }
    return result;
}

// In place of `drawpacket_build(item, model, a, b, e)` (the fifth on the
// stack, passed on there): the function, then the item's 92-byte draw
// record, which it writes on every path after its write-backs.
uint64_t drawpacket_built(size_t item, size_t model, uint64_t a, uint64_t b, uint64_t e) {
    const auto f = original<uint64_t (*)(size_t, size_t, uint64_t, uint64_t, uint64_t)>(DRAWPACKET_BUILD);
    if (!on()) return f(item, model, a, b, e);
    const uint64_t result = f(item, model, a, b, e);
    const Table* t = table();
    if (item != 0 && t) {
        // The item the title passed; its caller uses it after the call, so it
        // is alive at the return.
        const size_t record = load<uint64_t>(item + t->draw_record_at);
        if (record != 0) written(record, t->draw_record, WRITE_BACK);
    }
    return result;
}

// The drawpacket item of `entity` for `view` with sub-item 0, as the title's
// `pass_entity_view_item_find(entity, view, 0)` finds it; 0 if it has none.
// `entity` is an entity the title's list for the view names, alive while the
// view's finish job runs, laid out as `t` says.
size_t view_item(const Table& t, size_t entity, uint32_t view) {
    const auto& v = t.view_items;
    // The entity's count of items and their addresses, each item's key read
    // only when the address is not 0.
    const size_t count = std::min<size_t>(load<uint32_t>(entity + v.item_count_at), v.items_most);
    for (size_t i = 0; i < count; i++) {
        const size_t item = load<uint64_t>(entity + v.items_at + 8 * i);
        if (item == 0) continue;
        const uint32_t key = load<uint32_t>(item + v.item_key_at);
        if (key >> v.view_shift == view && ((key >> v.sub_shift) & v.sub_mask) == 0) return item;
    }
    return 0;
}

// In place of `frameheap_view_finish_fill_items(vis)`: the function, then the
// per-LOD instance lists of the items it filled, final now: the items of the
// view's CPU-path entities, each list whole (as many entries as the item's
// draw record says; the function fills a part).
uint64_t view_finished(size_t vis) {
    const auto f = original<uint64_t (*)(size_t)>(VIEW_FINISH);
    if (!on()) return f(vis);
    const uint64_t result = f(vis);
    const Table* t = table();
    if (!t || vis == 0) return result;
    const auto& v = t->view_items;
    // The view the title passed, alive at the return (its finish job goes on
    // with it); the view's list of CPU-path instances, which the function has
    // just walked and no other thread changes while the view's job runs; each
    // entity and item as the function read them.
    const int32_t view = load<int32_t>(vis + v.view_at);
    if (view < 0) return result;
    const size_t list = IMAGE + v.lists + v.list_stride * size_t(view);
    const size_t count = global<uint32_t>(list + v.count_at);
    const size_t entries = global<uint64_t>(list + v.entries_at);
    if (entries == 0) return result;
    // Consecutive entries of one entity are the rule: its item is told once.
    size_t last = 0, told = 0;
    for (size_t i = 0; i < std::min(count, WALK_GUARD); i++) {
        const size_t entity = load<uint64_t>(entries + v.entry * i + v.entry_entity_at);
        if (entity == 0 || entity == last || (load<uint8_t>(entity + v.skip_at) & v.skip_bit) != 0) continue;
        last = entity;
        const size_t item = view_item(*t, entity, uint32_t(view));
        if (item == 0 || item == told) continue;
        told = item;
        const size_t record = load<uint64_t>(item + t->draw_record_at);
        if (record == 0) continue;
        const size_t bytes = size_t(load<uint32_t>(record + v.record_count_at)) * v.list_entry;
        for (size_t lod = 0; lod < v.lods; lod++) {
            const size_t lod_list = load<uint64_t>(item + v.lod_lists_at + 8 * lod);
            if (lod_list != 0 && bytes != 0) written(lod_list, bytes, INSTANCE_LISTS);
        }
    }
    if (count > WALK_GUARD) seen(WALK_STOPPED, 1);
    return result;
}

}  // namespace

void heap_events(std::string_view blake3_hex, size_t base) {
    const vicious_game_hooks_hooks* h = hooks_for(blake3_hex);
    if (!h || !h->heap_events.some) {
        hle::log(Level::Warn, TARGET, "hook: none for this build (heap events); the graphics heap is not fed");
        return;
    }
    TABLE = &h->heap_events.value;
    IMAGE = base;
    const Table& e = *TABLE;
    struct Detour {
        const char* name;
        const vicious_game_hooks_function* f;
        place::Hook hook;
        size_t row;
    };
    // The enqueues and the discard first, which take what the kicks note and
    // mark; the flip before the write-back, whose marks it takes. Until the
    // feed is told the hooks are in, each placed hook only calls the
    // function.
    const Detour detours[] = {
        {"frame_gpuqueue_enqueue_lists", &e.enqueue_lists, &enqueueing_lists, ENQUEUE_LISTS},
        {"frame_gpuqueue_enqueue_batch", &e.enqueue_batch, &enqueueing_batch, ENQUEUE_BATCH},
        {"frame_gpuqueue_discard_batch_items_q", &e.discard_batch, &discarding, DISCARD_BATCH},
        {"gctx_kick_q", &e.kick, &kicking, KICK},
        {"gctx_end_phase_submit", &e.end_phase_submit, &phase_submitting, END_PHASE_SUBMIT},
        {"cctx_kick_async_q", &e.kick_async, &kicking_async, KICK_ASYNC},
        {"frameheap_flip", &e.flip, &flipping, FLIP},
        {"xmem_cache_writeback_range", &e.writeback, &written_back, WRITEBACK},
        {"gbuf_material_cb_instances_create_q", &e.material_create, &material_created, MATERIAL_CREATE},
        {"gbuf_material_set_cb_param_q", &e.material_set_param, &material_param_set, MATERIAL_SET_PARAM},
        {"gbuf_material_copy_param_q", &e.material_copy_param, &material_param_copied, MATERIAL_COPY_PARAM},
        {"gbuf_material_set_texture_index_q", &e.material_set_texture, &material_texture_set, MATERIAL_SET_TEXTURE},
        {"gbuf_material_rebuild_texture_indices_q", &e.material_rebuild_textures, &material_textures_rebuilt, MATERIAL_REBUILD_TEXTURES},
        {"gbuf_material_bind_instances_q", &e.material_bind, &material_binding, MATERIAL_BIND},
        {"gpupool_record48_rebuild_q", &e.record_rebuild, &record_rebuilt, RECORD_REBUILD},
        {"drawpacket_build", &e.drawpacket_build, &drawpacket_built, DRAWPACKET_BUILD},
        {"frameheap_view_finish_fill_items", &e.view_finish, &view_finished, VIEW_FINISH},
    };
    for (const Detour& d : detours)
        if (!place::hooked(TARGET, base, d.name, *d.f, d.hook, ORIGINALS[d.row], "heap events",
                           "the hooks after it are not placed and the graphics heap is not fed (heap events)"))
            return;
#ifdef VICIOUS_DIAGNOSTICS
    // Diagnostics: the hit records' builder, for the slots their material
    // tables name (vicious_gpu tableslots). Nothing rests on it.
    place::hooked(TARGET, base, "the hit records' builder", e.hit_record, &hit_record_built, ORIGINALS[HIT_RECORD],
                  "material tables' slots", {}, Level::Debug);
#endif
    vicious_gpu_heapfeed_hooked();
    hle::log(Level::Debug, TARGET,
             "hook: heap events: all of its hooks in; the title's statements that a range of the graphics heap is written "
             "are heard");
}

}  // namespace vicious::app::heap_events
