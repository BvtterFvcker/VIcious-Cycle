// Host views made once per record, for the lists of view slots a draw's
// tables are read through (the draw state's `table_lists`).
//
// The title makes a view once, when it makes the resource, and a draw copies
// its 32-byte record into the draw's table. None of the making of the
// record's host view depends on the draw: here a record's host view is made
// once, in a slot of the staged region of the shader-visible view heap made
// first (`stage_use_region`), and a list names that slot itself. The staged
// slot holds its host resource. A list takes no hold of the staged views it
// names: a view that ends waits, its slot and its host resource kept, until
// every list that could have named it has ended (the order of lists, below).
//
// A staged view is the view `host_make` makes for its record until one of
// these, which are all there is:
// - the title releases the resource a table entry's view names
//   (`stage_forgot`): the entry's generation moves;
// - the host copy a buffer view found by address stops being the answer for
//   that address (`stage_changed`: a title buffer registered or unregistered
//   there, a taken copy let go, a window made). A window of memory outside
//   buffers and a texture's host copy are let go only when nothing holds
//   their host resource, and a staged view holds it: they do not change
//   under one;
// - with the texture events or the format views on, the texture a placed
//   texture's view shows changes: its entry is made, replaced or removed at
//   the title's events, or a texture object comes to lie or lies no more at
//   its address (`stage_changed` of the address).
//
// Each is told at its event, and the views it meets answer no more from then
// on: a bind finds none and makes the view again, in another slot (the old
// one ends, below, when it is let go). Nothing is checked at a use.
//
// THE ORDER OF LISTS. A draw state that names staged slots is live (its
// serial, `stage_live_begin`) from its first bind of tables through lists,
// with a serial of a count that only grows, until its submission has run or
// it is reset or dropped. A staged view ends in one of these ways, which are
// all there are: a kept view of a table's entry let go or replaced in its
// entry (`stage_sweep`, a making); a view kept by address taken out of its
// map (a change met it, `stage_sweep`); a view made at a bind that a change
// met while it was made (it was never put where another finds it); a set of
// views of per-frame memory let go by its thread (`FrameSet`). Each first
// makes the view answer no more (the entry's word cleared or replaced and
// its place in the entry with it, the map's entry removed, the set's slots'
// owners cleared), and only then reads the count as its stamp and waits
// (`retire`); its slots go back and its host resources are let go when no
// live list has a serial at or below the stamp. The serial is given and the
// stamp read under one lock (`g_order`): a list made live after the stamp
// sees the view answer no more at its first look, and every list that may
// have looked before is live with a serial at or below the stamp. So what a
// live list found stands until it ends: a slot it named shows the same view,
// and the view (its record, its resolved copy or texture) is read through a
// plain reference, with no lock and no reference count taken for the list
// (`stage_take`, `stage_find`). A list that stays live holds back every view
// that ends after it was made live (the report gives the age of the oldest).
//
// A view the title made of no resource (its own null views, shown where a
// pass binds nothing) is staged as the host's null view of its kind.
//
// Views not staged, made at a single slot of the list's own: views whose
// making is refused (they may be made later), and views when no staging slot
// is free.
//
// VIEWS OF RESOURCES (records of a table entry, `Views`) are kept in a table
// by the entry's index: one word answers the generation it was made for and
// its slot (`stage_quick`). A record's entry is locked while its view is
// made, so it is made once.
//
// VIEWS OF PLACED MEMORY WHOSE END THE LAYER IS TOLD are kept the same way,
// in a table of their own (the placed table): shader views of placed
// textures and of mip handles, and views of the buffers of streamed memory
// (a view the title makes of a buffer object placed in a streamed resource
// names the object's piece). Their records name the view whole and have no
// index of `Views`; the entry is given at the title's write of the view
// (`stage_carry`, `named`) and its number and generation ride in the
// record's carried words, which the title's fills and copies take along. A
// record is not written again when its view's slot changes (a change of what
// lies at the address, the view let go as idle), so it cannot carry the
// slot: it carries the entry, whose word gives the slot of the moment. An
// entry ends when what lies at its address leaves (`stage_left`: the
// registry's entry removed, a mip handle released; a piece released), which
// is what bounds the table: a title writes views of placed memory without
// end, and nothing else says when the last record naming one is gone. A
// view placed at the memory of a texture object ends so only where that
// memory is released; elsewhere its entry stays, as its texture does. A
// record whose entry ended names its view by the path below.
//
// Other views of placed memory that outlive a frame (placed buffers outside
// the graphics heap and the pieces' range, whose end nothing tells; a record
// that carries no entry, or one that ended) are kept in maps by the record's
// words (`g_shared`), and a change finds those it meets by their range
// (`g_ranged_placed`) and says so on the view. All let a view go that no
// list used for IDLE_FRAMES frames (`stage_sweep`).
//
// VIEWS OF PER-FRAME MEMORY are not kept so. A placed buffer view whose
// memory lies in the title's graphics heap (the transient pool and the frame
// heaps: memory the title hands out anew every frame, with a view made over
// it by a device call at each use) is made when the title makes it
// (`stage_carry`), by the calling thread, in a staging slot of that thread's
// set for the frame (`FrameSet`); the record carries the slot, the set and
// the view's place in it, and a bind takes the slot, and the view there
// (`Region::framed`), while the set has it (`Region::owner`). A record
// without one (made before the staging region was, or met by a change since)
// is made by the thread that binds it, in its set, and found again by that
// thread in that frame only. A set ends when its thread has begun another
// frame, and its slots wait together as a staged view's does.
//
// VIEWS OF BYTES OF THE FED HEAP are not made at all: a placed shader view
// the title describes as raw or structured, whose buffer and bytes lie in the
// graphics heap fed in the card's memory, reads the fed heap's one copy at a
// place that stands for the run, whatever the title registers or releases
// (`host_fed_bytes` says why). Its record carries the bytes' address and
// length (`stage_carried_bytes`), and a table's list names them by their
// place in the heap view: no slot, no view, nothing to end. Typed and
// unordered views, views outside the fed heap, and all of them before the
// fed heap's card buffer is made keep the path above (counted by why,
// `stage_ways_add`); so does one whose bytes a list cannot name so, and one
// read by a stage whose program takes its entry as a slot alone, made at a
// bind.
// (structures aligned to a cache line each: the padding is the point)
#pragma warning(disable : 4324)
#include <algorithm>
#include <bit>
#include <deque>
#include <format>
#include <map>
#include <set>
#include <unordered_map>
#include <variant>

#include "bridge/gpudescriptor.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "gpu/descriptor/stage.h"
#include "gpu/mirror/shadow.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/views.h"

namespace vicious::gpu::descriptor {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::descriptor::stage";

using resource::Com;

// Slots a thread takes from the region at a time.
constexpr uint32_t BLOCK = 256;
// Frames after its last use at which a kept view is let go, and how often
// the submitting thread looks.
constexpr uint64_t IDLE_FRAMES = 4;
constexpr uint64_t SWEEP_FRAMES = 4;
// The views of per-frame memory a thread has in one set at most: past it the
// thread begins another set within the frame (a title that presents nothing
// for a long time has no frames to end one).
constexpr size_t FRAMED_MOST = size_t(1) << 15;
// Changes of host copies kept for those that ask what was told since a count
// (`stage_met_since`, `stage_changes_in`).
constexpr size_t LOG = 4096;
// VICIOUS_STAGE_LONG_LOG (on unless `0`): the log keeps LOG_LONG changes
// (24 bytes each, 6 MB when full). While the world streams in, more than LOG
// change between two frames, and the pass over the heap's buffer views,
// told none by `stage_changes_in` then, went over every slot of the heap:
// freezes. `stage_met_since` still looks at the newest MET_SCAN alone, as it
// walks them one by one for each view it is asked about.
constexpr size_t LOG_LONG = size_t(1) << 18;
constexpr size_t MET_SCAN = 4096;
constexpr uint32_t BUFFER = 1;
// Ended views and sets waiting past which `retire` says so once.
constexpr size_t WAITING_MOST = size_t(1) << 16;

// ---- counts for the report (diagnostics builds; nothing otherwise) ----

enum N : size_t {
    // Kept views made: table entries' buffer views, their texture views,
    // placed buffer views, placed texture views (kept by address); the
    // title's null views.
    Made = 0,
    Nulls = 4,
    // Not staged: no staging slot free; the view's making refused, by what
    // it views (`refused_kind`).
    Direct = 5,
    Refused = 6,
    // The record names no view (any more); a kept view of placed memory
    // found at a use with a change having met it.
    Gone = 12,
    Stale = 13,
    // Changes and releases told; views they cleared; views met by a change
    // while they were made.
    Releases = 14,
    Cleared = 15,
    MetWhileMade = 16,
    // Let go by the sweep: kept views of the table, of placed memory.
    LetGo = 17,
    LetGoPlaced = 18,
    // Views of per-frame memory: made at the title's making, its record
    // carrying the slot; found and made at a bind (none carried); sets
    // begun.
    Carried = 19,
    FallbackFound = 20,
    FallbackMade = 21,
    Sets = 22,
    // Placed buffer views made, by `memory_class`: kept, carried.
    PlacedClass = 23,
    CarriedClass = 26,
    // What the changes told looked at: kept views of the table with a range,
    // views of per-frame memory; changes outside the memory of every view of
    // per-frame memory; views kept by address and entries of placed textures
    // with a range; the size classes of the range indexes searched (a class
    // none of whose blocks a change touches is not).
    Looked = 29,
    LookedFramed = 30,
    PastFrames = 31,
    LookedPlaced = 32,
    Searched = 33,
    // Entries of the placed table: given at a view's write, a write of a
    // record that had one, ended at their texture's leaving; binds of a
    // record whose entry had ended.
    Named = 34,
    NamedAgain = 35,
    NamedEnded = 36,
    NamedGone = 37,
    // Of those given or written again: views of pieces of streamed buffers.
    NamedPieces = 38,
    // Ended and waiting for the lists that may name them (`retire`): kept
    // views, sets of views of per-frame memory.
    EndedViews = 39,
    EndedSets = 40,
    // Views kept by address a change met at its event (`stage_changed`):
    // each moved.
    MetPlaced = 41,
    End = 42,
};

#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> g_counts[N::End];
#endif

inline void count_n([[maybe_unused]] size_t n, [[maybe_unused]] uint64_t by) {
#ifdef VICIOUS_DIAGNOSTICS
    g_counts[n].fetch_add(by, std::memory_order_relaxed);
#endif
}
inline void count(size_t n) { count_n(n, 1); }

// ---- the region ----

// A slim reader-writer lock: an entry of the tables holds one, and the
// tables hold millions of entries.
class SlimLock {
public:
    void lock() { AcquireSRWLockExclusive(&l_); }
    bool try_lock() { return TryAcquireSRWLockExclusive(&l_) != 0; }
    void unlock() { ReleaseSRWLockExclusive(&l_); }

private:
    SRWLOCK l_ = SRWLOCK_INIT;
};

// On lines of memory of its own: what recording threads write, kept off the
// lines of what every one of them reads at each view it names (a write to a
// line sends it from the other processors' caches).
template <typename T>
struct alignas(64) Apart {
    T value;
};

struct Region {
    // Held for its slots.
    Com<ID3D12DescriptorHeap> heap;
    uint64_t cpu = 0;
    uint64_t step = 0;
    // The heap's slot of staging slot 0 (the region's first slot in the
    // shader-visible view heap), and how many staging slots there are.
    uint32_t base = 0;
    uint32_t slots = 0;
    // Slots never handed out start here.
    Apart<std::atomic<uint32_t>> next{};
    // The heap's table of raw view shifts (`host_write_shift`).
    Shifts* shifts = nullptr;
    // Slots given back.
    Apart<std::mutex> free_lock{};
    std::vector<uint32_t> free;
    // Of each staging slot, the serial of the set of views of per-frame
    // memory (`FrameSet`) that has it while the view there stands; 0: none
    // (a slot of a kept view, a free one, or a view a change met).
    std::unique_ptr<std::atomic<uint64_t>[]> owner;
    // Of each staging slot, the view of per-frame memory a set made there
    // (`FrameSet::add`, stored before the owner): what a record that carries
    // the slot is found by while its owner is the record's set. Null once
    // the slot went back.
    std::unique_ptr<std::atomic<const Framed*>[]> framed;
};
static_assert(sizeof(std::atomic<uint64_t>) == 8);

// The region of the shader-visible view heap made first (`HostHeap::make`).
std::atomic<Region*> g_region{nullptr};
std::once_flag g_region_once;

Region* region() { return g_region.load(std::memory_order_acquire); }

// Where staging slot `slot` is.
D3D12_CPU_DESCRIPTOR_HANDLE cpu_of(const Region* heap, uint32_t slot) {
    return D3D12_CPU_DESCRIPTOR_HANDLE{size_t(heap->cpu + uint64_t(slot) * heap->step)};
}

// VICIOUS_STAGED_FREE_NULL (on unless `0`): a staging slot given back is
// made null first, so no slot that waits to be made again for its next view
// still names a host resource let go with it. Said once, at the first slot
// given back.
bool staged_free_null_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_STAGED_FREE_NULL") != "0";
        logf(Level::Info, TARGET, "staged views: a slot given back is made null first (VICIOUS_STAGED_FREE_NULL) on={}",
             v);
        return v;
    }();
    return on;
}

// Gives `slots` back to the region.
void give_back_slots(const std::vector<uint32_t>& slots) {
    Region* heap = region();
    if (!heap || slots.empty()) return;
    // (Only after every submission that could read them ended: `retire_later`.)
    if (staged_free_null_on())
        for (const uint32_t slot : slots) host_null_view(cpu_of(heap, slot));
    std::lock_guard g(heap->free_lock.value);
    heap->free.insert(heap->free.end(), slots.begin(), slots.end());
}

// Drops `object` once every submission running now has finished (at once if
// none is).
template <typename T>
void retire_later(T* object) {
    vicious_gpu_retire_with([](void* ctx) { delete static_cast<T*>(ctx); }, object);
}

// Deferred release of a staged slot and its host resource, dropped only after
// every GPU submission started before it has completed on the host fence.
// (The slot used to be given back at once: a slot made again for another view
// while a running submission still read the old one showed black,
// flickering textures.)
struct RetiredStaged {
    uint32_t slot;
    Com<ID3D12Resource> resource;
    ~RetiredStaged() { give_back_slots({slot}); }
};

}  // namespace

// A host view in a staging slot, with the host resource it shows. Its slot
// is given back and its resource let go when its kept view is dropped,
// which only the order of lists does (`retire`).
struct Staged {
    uint32_t slot = 0;
    // The slot's index in its heap.
    uint32_t index = 0;
    Com<ID3D12Resource> resource;
    // Diagnostics: what its making noted, for the stages that read it.
    uint8_t why = 0;

    Staged() = default;
    Staged(const Staged&) = delete;
    Staged& operator=(const Staged&) = delete;
    ~Staged() {
        // A running GPU submission may still read this slot and resource:
        // defer both giving the slot back and releasing the resource until
        // the host fence passes the latest started submission.
        retire_later(new RetiredStaged{slot, std::move(resource)});
    }
};

// A kept view: a record's staged view, the one all threads name.
struct Kept {
    Staged staged;
    View view;
    // The record's words (generation above, `i` below).
    uint64_t key = 0;
    // The addresses whose changes the view is made again for (`range_of`).
    std::optional<std::pair<uint64_t, uint64_t>> range;
    // The change count when its making began: every change up to it was
    // there for the making to see.
    uint64_t stamp = 0;
    // Kept by address (`g_shared`): a change told since its making met
    // `range` (`stage_changed`, which finds the view in `g_ranged_placed`).
    // It answers no more.
    std::atomic<bool> met{false};
    // Of a buffer view: the host copy it reads, resolved at its making after
    // `stamp` was taken. It stands while the view answers. It holds the copy
    // no longer than `staged` holds the copy's buffer.
    std::optional<Resolved> resolved;
    // Of a texture view: what a use of it finds it to be (`TextureUse`),
    // found at its making after `stamp` was taken and after its host view
    // was made. It stands while the view answers: each event that makes it
    // another makes the view again. It holds the host copy whose texture
    // `staged` holds already, and no more: a view whose host side has a twin
    // keeps none, and its uses find it again.
    std::optional<TextureUse> texture;
    // Kept by address: the frame of its last use plus one.
    std::atomic<uint64_t> used{0};
};

// A view of per-frame memory in a slot of a set (`FrameSet`).
struct Framed {
    View view;
    // Its staging slot, and the slot's index in its heap.
    uint32_t slot = 0;
    uint32_t index = 0;
    // The view's memory: a change told that meets it makes the view again.
    std::pair<uint64_t, uint64_t> range{};
    // The change count when its making began.
    uint64_t stamp = 0;
    // The host copy it reads, resolved at its making after `stamp` was
    // taken (as `Kept::resolved`).
    std::optional<Resolved> resolved;
    uint8_t why = 0;
};

Resolved::Resolved(mirror::ShadowRef c, uint64_t a, uint64_t l) : copy(std::move(c)), address(a), len(l) {
    // The copy's handle for the answers (`Taken`'s), held as
    // long as the view.
    if (copy) arc = mirror::shadow_arc(copy.get());
}
Resolved::Resolved(Resolved&& o) noexcept
    : copy(std::move(o.copy)), address(o.address), len(o.len), arc(std::exchange(o.arc, nullptr)) {}
Resolved& Resolved::operator=(Resolved&& o) noexcept {
    if (this != &o) {
        if (arc) mirror::shadow_arc_drop(arc);
        copy = std::move(o.copy);
        address = o.address;
        len = o.len;
        arc = std::exchange(o.arc, nullptr);
    }
    return *this;
}
Resolved::~Resolved() {
    if (arc) mirror::shadow_arc_drop(arc);
}

namespace {

// ---- sets of views of per-frame memory ----

struct SetInner {
    std::vector<uint32_t> slots;
    std::vector<Com<ID3D12Resource>> resources;
    // Its views, by their place in the set (what a record carries).
    std::vector<std::shared_ptr<Framed>> framed;
};

// Sets not yet ended, now (the slots they hold are counted from
// `g_open_sets` when asked, not at each view made); sets given back after
// they ended and slots they held, since the start.
std::atomic<uint64_t> g_sets[4];
std::atomic<uint64_t> g_serials{1};

class FrameSet;
// The sets not ended: what a change looks through (`stage_changed`).
std::mutex g_open_sets_lock;
std::vector<std::weak_ptr<FrameSet>> g_open_sets;
// The memory every set's views lie in, since the start: from the lowest
// start to the highest end. A change outside it looks through no set.
std::atomic<uint64_t> g_framed_from{UINT64_MAX};
std::atomic<uint64_t> g_framed_to{0};

void retire_set(SetInner inner);

// The staging slots of the views one thread made of per-frame memory while
// it had this set (one frame of its views, or FRAMED_MOST), the views, and
// the host resources they show, each once. The thread holds its current set
// (and a change looking through the sets, for the while it looks): when it
// lets go, the set ends, its slots answering no more, and its slots, views
// and resources wait together as a staged view does (`retire`).
class FrameSet {
public:
    // Its number, never 0 and never another set's: what a record that
    // carries one of its slots names it by.
    const uint64_t serial;
    std::mutex lock;
    SetInner inner;

    FrameSet() : serial(g_serials.fetch_add(1, std::memory_order_relaxed)) {}

    static std::shared_ptr<FrameSet> make() {
        g_sets[0].fetch_add(1, std::memory_order_relaxed);
        auto set = std::make_shared<FrameSet>();
        std::lock_guard g(g_open_sets_lock);
        std::erase_if(g_open_sets, [](const std::weak_ptr<FrameSet>& s) { return s.expired(); });
        g_open_sets.push_back(set);
        return set;
    }

    // The set has `framed`, in its slot, showing `resource`: its place in
    // the set. The slot is the set's from here on (`Region::owner`), and the
    // view is found there (`Region::framed`, stored first: a bind that finds
    // the owner finds the view).
    std::pair<std::shared_ptr<Framed>, uint32_t> add(Region* heap, std::shared_ptr<Framed> framed,
                                                     Com<ID3D12Resource> resource) {
        uint32_t slot = framed->slot;
        // Before it is among the set's views: a change that does not find
        // it there, or that found its memory outside all the sets' views,
        // was told before the making's check (`Mine::frame`). (Each only
        // ever moves outward: one that holds the range already is left
        // unwritten, as nearly every view finds it.)
        if (framed->range.first < g_framed_from.load(std::memory_order_seq_cst)) {
            uint64_t was = g_framed_from.load(std::memory_order_seq_cst);
            while (framed->range.first < was &&
                   !g_framed_from.compare_exchange_weak(was, framed->range.first, std::memory_order_seq_cst)) {
            }
        }
        if (framed->range.second > g_framed_to.load(std::memory_order_seq_cst)) {
            uint64_t was = g_framed_to.load(std::memory_order_seq_cst);
            while (framed->range.second > was &&
                   !g_framed_to.compare_exchange_weak(was, framed->range.second, std::memory_order_seq_cst)) {
            }
        }
        heap->framed[slot].store(framed.get(), std::memory_order_release);
        heap->owner[slot].store(serial, std::memory_order_release);
        std::lock_guard g(lock);
        inner.slots.push_back(slot);
        if (resource && std::none_of(inner.resources.begin(), inner.resources.end(),
                                     [&](const Com<ID3D12Resource>& r) { return r.get() == resource.get(); }))
            inner.resources.push_back(std::move(resource));
        inner.framed.push_back(framed);
        return {framed, uint32_t(inner.framed.size() - 1)};
    }

    // The slots it has.
    size_t len() {
        std::lock_guard g(lock);
        return inner.slots.size();
    }

    // The set ends: its slots answer no more (their owners cleared), and
    // only then do they wait, with its views and resources (`retire`).
    ~FrameSet() {
        SetInner taken = std::move(inner);
        g_sets[0].fetch_sub(1, std::memory_order_relaxed);
        if (Region* heap = region()) {
            for (uint32_t slot : taken.slots) heap->owner[slot].store(0, std::memory_order_release);
        }
        retire_set(std::move(taken));
    }
};

// ---- the order of lists ----

// What ended and waits (`retire`): a kept view (its staged slot and host
// resource go when it is dropped, `Staged`), or a set of views of per-frame
// memory with its slots and resources. Given back when the last list that
// may name it has ended: the slots are given back and the resources let go
// then.
struct Ended {
    std::shared_ptr<Kept> kept;
    std::unique_ptr<SetInner> set;
};

// Deferred release of a per-frame view set's slots and resources after the
// GPU fence passes all in-flight submissions.
struct RetiredSet {
    std::vector<uint32_t> slots;
    std::vector<Com<ID3D12Resource>> resources;
    ~RetiredSet() { give_back_slots(slots); }
};

// An ended set given back.
void give_back(Ended& ended) {
    if (!ended.set) return;
    SetInner inner = std::move(*ended.set);
    ended.set.reset();
    g_sets[2].fetch_add(1, std::memory_order_relaxed);
    g_sets[3].fetch_add(inner.slots.size(), std::memory_order_relaxed);
    if (Region* heap = region()) {
        for (uint32_t slot : inner.slots) heap->framed[slot].store(nullptr, std::memory_order_relaxed);
    }
    inner.framed.clear();
    // A running GPU submission may still read these slots and resources.
    if (!inner.slots.empty() || !inner.resources.empty())
        retire_later(new RetiredSet{std::move(inner.slots), std::move(inner.resources)});
}

// The count of lists made live, the live lists, and what ended and waits for
// them. The serial is given and the stamp read under this lock, which is what
// orders a list made live against a view that ended: whichever took the lock
// first, the other sees what it did. It is taken once per live list at each
// end of its life, and once per staged view or set that ends; what is given
// back is dropped after it is let go.
struct Order {
    // The last serial given (0: none yet).
    uint64_t serial = 0;
    // The serials of the live lists.
    std::set<uint64_t> live;
    // What ended, with its stamp (`serial` when it ended), in the order of
    // the stamps.
    std::deque<std::pair<uint64_t, Ended>> ended;

    // What may be given back now: what ended with a stamp below every live
    // list's serial (no list that could have found it is live).
    std::vector<Ended> ready() {
        uint64_t oldest = live.empty() ? UINT64_MAX : *live.begin();
        std::vector<Ended> out;
        while (!ended.empty() && ended.front().first < oldest) {
            out.push_back(std::move(ended.front().second));
            ended.pop_front();
        }
        return out;
    }
};
std::mutex g_order_lock;
Order g_order;

// Gives back what `ready` returned, after the order's lock.
void give_back_all(std::vector<Ended>& ready) {
    for (Ended& e : ready) give_back(e);
    ready.clear();
}

// Each of `ended`, which answers no more to any look begun from now on (the
// caller made it so before this call: "the order of lists"), waits from now
// on: stamped with the last serial given, it is given back once no live list
// has a serial at or below the stamp (at once if none has). A kept view that
// leaves the last place a look finds it is let go here and nowhere else.
void retire_all(std::vector<Ended> ended) {
    std::vector<Ended> ready;
    {
        std::lock_guard g(g_order_lock);
        uint64_t stamp = g_order.serial;
        for (Ended& e : ended) {
            count(e.kept ? N::EndedViews : N::EndedSets);
            g_order.ended.emplace_back(stamp, std::move(e));
        }
        ready = g_order.ready();
        // (A list that stays live holds back everything that ends after it:
        // said once.)
        if (g_order.ended.size() > WAITING_MOST) {
            static std::once_flag once;
            uint64_t age = g_order.serial - (g_order.live.empty() ? g_order.serial : *g_order.live.begin());
            size_t waiting = g_order.ended.size();
            std::call_once(once, [&] {
                logf(Level::Warn, TARGET,
                     "staged views: ended views and sets wait for a list made live that many lists ago, their slots "
                     "are not given back while it is live waiting={} lists={}",
                     waiting, age);
            });
        }
    }
    give_back_all(ready);
}

void retire(std::shared_ptr<Kept> kept) {
    std::vector<Ended> one(1);
    one[0].kept = std::move(kept);
    retire_all(std::move(one));
}

void retire_set(SetInner inner) {
    std::vector<Ended> one(1);
    one[0].set = std::make_unique<SetInner>(std::move(inner));
    retire_all(std::move(one));
}

// ---- changes ----

// Changes of the host copies buffer views find by address: a count (read
// with no call, `vicious_gpu_stage_seq`), and the last
// LOG of them as (count after it, start, end).
std::atomic_ref<uint64_t> seq_ref() { return std::atomic_ref<uint64_t>(vicious_gpu_stage_seq); }
std::atomic_ref<uint64_t> moved_ref() { return std::atomic_ref<uint64_t>(vicious_gpu_stage_moved); }
std::mutex g_changes_lock;
std::deque<std::array<uint64_t, 3>> g_changes;

void moved_now() { moved_ref().fetch_add(1, std::memory_order_release); }

// The newest MET_SCAN changes at most are looked at (all of them while the
// log holds no more, as with VICIOUS_STAGE_LONG_LOG=0).
bool met_since_locked(uint64_t stamp, uint64_t start, uint64_t end) {
    const size_t scan = std::min(g_changes.size(), MET_SCAN);
    if (scan != 0 && g_changes[g_changes.size() - scan][0] > stamp + 1) return true;
    size_t looked = 0;
    for (auto it = g_changes.rbegin(); it != g_changes.rend() && looked < scan && (*it)[0] > stamp; ++it, ++looked)
        if ((*it)[1] < end && start < (*it)[2]) return true;
    return false;
}

// How many changes the log keeps (VICIOUS_STAGE_LONG_LOG). Said once, at the
// first change.
size_t log_most() {
    static const size_t most = [] {
        const bool on = env("VICIOUS_STAGE_LONG_LOG") != "0";
        logf(Level::Info, TARGET,
             "staged views: the log of changed host copies keeps {} (VICIOUS_STAGE_LONG_LOG) on={} scanned={}",
             on ? LOG_LONG : LOG, on, MET_SCAN);
        return on ? LOG_LONG : LOG;
    }();
    return most;
}

// ---- the tables ----

// The kept views of table entries, by the entry's index, in pages made at
// their first use. The key is the first word: the look at a record's slot
// (`quick`) reads it with no call.
struct Entry {
    // The record words it answers and its slot: the generation (with
    // TEXTURE for what it views) above, the heap slot below; 0 none.
    std::atomic<uint64_t> key{0};
    // The frame of its last use plus one (written at most once a frame,
    // `touch`); 0: it holds no view.
    std::atomic<uint64_t> used{0};
    // Where `kept` is, for a bind to read with no lock (`kept_answering`):
    // stored before the key that names its slot, and cleared or replaced
    // before the view is let go (`retire`); null none.
    std::atomic<const Kept*> view{nullptr};
    // Of an entry of the placed table: the generation it is given out at (0:
    // never given), moved when it ends (`stage_left`).
    std::atomic<uint32_t> generation{0};
    // Its kept view, made and let go under this lock.
    SlimLock lock;
    std::shared_ptr<Kept> kept;
};
static_assert(offsetof(Entry, key) == 0);

constexpr size_t PAGE = VICIOUS_GPU_STAGE_PAGE;
constexpr size_t PAGES = VICIOUS_GPU_STAGE_PAGES;

// Entries by index, in pages made at their first use; the pages are the C
// side's `vicious_gpu_stage_pages` (0 the table, 1 the placed table).
struct Table {
    size_t which;

    std::atomic_ref<void*> page_ref(size_t p) const {
        return std::atomic_ref<void*>(vicious_gpu_stage_pages[which][p]);
    }
    // Entry `i`, its page made now if it is not yet; none past the table.
    Entry* entry(uint32_t i) const {
        size_t p = size_t(i) / PAGE;
        if (p >= PAGES) return nullptr;
        auto ref = page_ref(p);
        auto* page = static_cast<Entry*>(ref.load(std::memory_order_acquire));
        if (!page) {
            auto* fresh = new Entry[PAGE];
            void* expected = nullptr;
            if (ref.compare_exchange_strong(expected, fresh, std::memory_order_acq_rel, std::memory_order_acquire)) {
                page = fresh;
            } else {
                delete[] fresh;
                page = static_cast<Entry*>(expected);
            }
        }
        return &page[size_t(i) % PAGE];
    }
    // Entry `i`, if its page is made.
    Entry* made(uint32_t i) const {
        size_t p = size_t(i) / PAGE;
        if (p >= PAGES) return nullptr;
        auto* page = static_cast<Entry*>(page_ref(p).load(std::memory_order_acquire));
        return page ? &page[size_t(i) % PAGE] : nullptr;
    }
    Entry* page(size_t p) const { return static_cast<Entry*>(page_ref(p).load(std::memory_order_acquire)); }
};

const Table TABLE{0};
// The entries of the views of placed memory whose end is told (shader views
// of placed textures and of mip handles, views of the pieces of streamed
// buffers), by the number their records carry (`named`).
const Table PLACED_TABLE{1};
// The flag of `Entry::key` in the generation's kind bits (0 for a table
// entry): the view is of a texture.
constexpr uint32_t TEXTURE = VICIOUS_GPU_STAGE_TEXTURE;

// Whether the entry key `key` answers for records of `generation`.
bool answers(uint64_t key, uint32_t generation) {
    return key != 0 && (uint32_t(key >> 32) & ~TEXTURE) == generation;
}

// Hashes a record's two words; and the keys of the maps: pointers, addresses
// and small numbers, each word mixed once.
struct KeyHash {
    uint64_t h = 0;
    void write(uint64_t x) {
        uint64_t m = (h ^ x ^ (x >> 32)) * 0x9E3779B97F4A7C15ull;
        h = m ^ (m >> 29);
    }
    size_t operator()(uint64_t x) const {
        KeyHash k;
        k.write(x);
        return size_t(k.h);
    }
};
template <typename T>
using Map = std::unordered_map<uint64_t, T, KeyHash>;

// The ranges of the kept views that have one, for `stage_changed`: by the
// view's id (`K`) what is kept with it and the range, and by the bit length
// of the range's size the (start, id) pairs in order, so a change looks in
// each size only at the starts that can reach it.
template <typename K, typename T>
class Ranged {
public:
    // What was kept with `id` before, if it had a range.
    std::optional<T> insert(K id, T with, uint64_t from, uint64_t to) {
        auto was = remove(id);
        size_t c = class_of(from, to);
        if (by_start_.size() <= c) by_start_.resize(c + 1);
        by_start_[c].insert({from, id});
        auto [first, last] = blocks(c, from, to);
        for (uint64_t block = first; block <= last; ++block) near_[near_key(c, block)] += 1;
        by_id_.insert_or_assign(id, Item{std::move(with), from, to});
        return was;
    }

    // What was kept with `id`, if it had a range.
    std::optional<T> remove(K id) {
        auto it = by_id_.find(id);
        if (it == by_id_.end()) return std::nullopt;
        Item item = std::move(it->second);
        by_id_.erase(it);
        size_t c = class_of(item.from, item.to);
        by_start_[c].erase({item.from, id});
        auto [first, last] = blocks(c, item.from, item.to);
        for (uint64_t block = first; block <= last; ++block) {
            auto n = near_.find(near_key(c, block));
            if (n != near_.end() && --n->second == 0) near_.erase(n);
        }
        return std::move(item.with);
    }

    // `f` for the ids whose range meets `[start, end)`, with what is kept
    // with them; the number of ids looked at, and of classes searched.
    template <typename F>
    std::pair<uint64_t, uint64_t> meeting(uint64_t start, uint64_t end, F&& f) const {
        // A change over more of a class's blocks than this is not asked
        // block by block: the class's starts are searched.
        constexpr uint64_t FEW = 4;
        uint64_t looked = 0, searched = 0;
        for (size_t c = 0; c < by_start_.size(); ++c) {
            const auto& starts = by_start_[c];
            if (starts.empty()) continue;
            // (A range that meets the change shares an address with it, so a
            // block of the class: one counted in `near_`.)
            auto [first, last] = blocks(c, start, end);
            if (last - first < FEW) {
                bool none = true;
                for (uint64_t block = first; block <= last && none; ++block)
                    none = !near_.contains(near_key(c, block));
                if (none) continue;
            }
            searched += 1;
            uint64_t reach = c < 64 ? (uint64_t(1) << c) - 1 : UINT64_MAX;
            uint64_t low = start > reach ? start - reach : 0;
            auto it = starts.lower_bound({low, K{}});
            auto stop = starts.lower_bound({end, K{}});
            for (; it != stop; ++it) {
                looked += 1;
                auto found = by_id_.find(it->second);
                if (found != by_id_.end() && start < found->second.to) f(it->second, found->second.with);
            }
        }
        return {looked, searched};
    }

    size_t len() const { return by_id_.size(); }

private:
    struct Item {
        T with;
        uint64_t from;
        uint64_t to;
    };
    // A range of this class is shorter than 2^class bytes.
    static size_t class_of(uint64_t from, uint64_t to) {
        uint64_t size = std::max<uint64_t>(to > from ? to - from : 0, 1);
        return size_t(64 - std::countl_zero(size));
    }
    // The first and the last of `c`'s blocks that `[from, to)` touches.
    static std::pair<uint64_t, uint64_t> blocks(size_t c, uint64_t from, uint64_t to) {
        auto block = [&](uint64_t at) { return c < 64 ? at >> c : uint64_t(0); };
        uint64_t last = std::max(to > 0 ? to - 1 : 0, from);
        return {block(from), block(last)};
    }
    struct NearKey {
        size_t c;
        uint64_t block;
        bool operator==(const NearKey&) const = default;
    };
    struct NearHash {
        size_t operator()(const NearKey& k) const {
            KeyHash h;
            h.write(uint64_t(k.c));
            h.write(k.block);
            return size_t(h.h);
        }
    };
    static NearKey near_key(size_t c, uint64_t block) { return NearKey{c, block}; }

    std::unordered_map<K, Item> by_id_;
    std::vector<std::set<std::pair<uint64_t, K>>> by_start_;
    // Per class, the blocks of 2^class bytes a range of the class touches
    // (two at most: it is shorter than a block), each with the number of
    // ranges that touch it. A change that touches none of them meets no
    // range of the class, and the class's starts are not searched for it:
    // most changes meet nothing, and a search of every class at each was
    // what a change cost.
    std::unordered_map<NearKey, uint32_t, NearHash> near_;
};

// The table's kept views with a range: by entry index, with the generation
// the view answers.
std::mutex g_ranged_lock;
std::optional<Ranged<uint32_t, uint32_t>> g_ranged;
// The same of the placed table's.
std::mutex g_ranged_entries_lock;
std::optional<Ranged<uint32_t, uint32_t>> g_ranged_entries;

// Which records name which entries of the placed table.
struct NamedEntries {
    // By the record's words (generation above, `i` below): the entry and the
    // generation it was given out at.
    Map<std::pair<uint32_t, uint32_t>> by_record;
    // By the address the view names (a mip handle's value, for a view of
    // one): the entries given out there, with their records' words.
    std::map<uint64_t, std::vector<std::pair<uint32_t, uint64_t>>> by_place;
    std::vector<uint32_t> free;
    // Entries never given out start here.
    uint32_t next = 0;
};
std::mutex g_named_lock;
std::optional<NamedEntries> g_named;

// The entry of the placed table for the record words `key` of a view of what
// lies at `place` (a placed texture, a mip handle, a piece of a streamed
// buffer), given now if the record has none: its number and generation.
// Called at the title's write of the view; none when the table is full.
std::optional<std::pair<uint32_t, uint32_t>> named(uint64_t key, uint64_t place) {
    std::lock_guard g(g_named_lock);
    if (!g_named) g_named.emplace();
    NamedEntries& n = *g_named;
    auto found = n.by_record.find(key);
    if (found != n.by_record.end()) {
        count(N::NamedAgain);
        return found->second;
    }
    uint32_t i = 0;
    if (!n.free.empty()) {
        i = n.free.back();
        n.free.pop_back();
    } else {
        i = n.next;
        if (!PLACED_TABLE.entry(i)) return std::nullopt;
        n.next += 1;
    }
    Entry* e = PLACED_TABLE.entry(i);
    if (!e) return std::nullopt;
    // (Moved under this lock alone, here and in `stage_left`: 1 at the
    // first.)
    uint32_t generation = std::max<uint32_t>(e->generation.load(std::memory_order_acquire), 1);
    e->generation.store(generation, std::memory_order_release);
    n.by_record.insert_or_assign(key, std::make_pair(i, generation));
    n.by_place[place].emplace_back(i, key);
    count(N::Named);
    return std::make_pair(i, generation);
}

// The kept views of placed memory, in SHARDS maps by the record's hash. A
// record's map is locked while its view is made, so it is made once.
constexpr size_t SHARDS = 64;
struct Shard {
    std::mutex lock;
    std::optional<Map<std::shared_ptr<Kept>>> map;
};
Shard g_shared[SHARDS];
// The views of `g_shared` with a range: by the record's words, with the view.
// A view is put here and taken out with its map locked, where it is put into
// and taken out of the map (the map's lock first, then this one;
// `stage_changed` takes this one alone). A view taken out is let go once this
// lock is let go, after it ended out of its map (`retire`).
std::mutex g_ranged_placed_lock;
std::optional<Ranged<uint64_t, std::shared_ptr<Kept>>> g_ranged_placed;

// Takes the view kept under record words `key` out of `g_ranged_placed`,
// for the caller to let go. Called with the record's map locked.
std::shared_ptr<Kept> unranged(uint64_t key) {
    std::lock_guard g(g_ranged_placed_lock);
    if (!g_ranged_placed) return nullptr;
    auto was = g_ranged_placed->remove(key);
    return was ? std::move(*was) : nullptr;
}

// The map of `g_shared` the record `key` is in.
Shard& shard(uint64_t key) {
    KeyHash h;
    h.write(key);
    return g_shared[size_t(h.h >> 40) % SHARDS];
}

// Whether `[start, end)` lies in one of `runs`.
bool within(const std::vector<std::pair<uint64_t, uint64_t>>& runs, uint64_t start, uint64_t end) {
    return std::any_of(runs.begin(), runs.end(), [&](const auto& r) { return start >= r.first && end <= r.second; });
}

#ifdef VICIOUS_DIAGNOSTICS
// Where the memory `[start, end)` of a placed buffer view lies, by whose
// lifetime it has in the title: 0 the transient pool (a page is used again
// only once the GPU passed the submission that released it), 1 elsewhere in
// the graphics heap (`heap`, its runs: the frame heaps, dead at the flip that
// selects their buffer again, and the pools and record regions beside them,
// which stay), 2 anywhere else (buffer objects' memory, streamed data).
size_t memory_class(const std::vector<std::pair<uint64_t, uint64_t>>& heap, uint64_t start, uint64_t end) {
    if (vicious_gpu_regions_in_execute_read(size_t(start), size_t(end - start)) != 0) return 0;
    if (within(heap, start, end)) return 1;
    return 2;
}
#endif

// ---- carried words ----

// A slot carried in a record (`stage_carry`).
struct CarriedAt {
    uint32_t index;
    uint32_t slot;
    uint64_t serial;
    // Its view's place in the set (below FRAMED_MOST).
    uint32_t position;
};

// The words a record carries for a view of per-frame memory: its staging
// slot, its set's serial (two words), its place in the set, and a check of
// them all with the record's own.
std::array<uint32_t, 5> carried_words(const Record& r, const CarriedAt& c) {
    uint32_t words[4] = {c.slot, uint32_t(c.serial), uint32_t(c.serial >> 32), c.position};
    KeyHash h;
    h.write(uint64_t(r.generation) << 32 | uint64_t(r.i));
    h.write(uint64_t(words[0]) | uint64_t(words[1]) << 32);
    h.write(uint64_t(words[2]) | uint64_t(words[3]) << 32);
    return {words[0], words[1], words[2], words[3], uint32_t(h.h >> 32) | 1};
}

// The place a record carries for an entry of the placed table in place of a
// slot: the words before it are the entry's number and its generation. Above
// a set's places.
constexpr uint32_t ENTRY = VICIOUS_GPU_STAGE_CARRY_ENTRY;

// The words a record carries for entry `i` of the placed table at
// `generation`, in the form of `carried_words`.
std::array<uint32_t, 5> entry_words(const Record& r, uint32_t i, uint32_t generation) {
    return carried_words(r, CarriedAt{0, i, uint64_t(generation), ENTRY});
}

// The entry of the placed table record `r` carries and its generation, if
// it carries one.
std::optional<std::pair<uint32_t, uint32_t>> carried_entry(const Record& r) {
    auto [i, generation, hi, position, check] = r.carried;
    if (check == 0 || position != ENTRY || hi != 0) return std::nullopt;
    if (entry_words(r, i, generation)[4] != check) return std::nullopt;
    return std::make_pair(i, generation);
}

// The place a record carries for bytes of the fed heap in place of a slot:
// the words before it are their length and their address.
constexpr uint32_t BYTES = VICIOUS_GPU_STAGE_CARRY_BYTES;

// The words a record carries for a view of the `len` bytes at `at` of the fed
// heap (`host_fed_bytes`), in the form of `carried_words`.
std::array<uint32_t, 5> bytes_words(const Record& r, uint64_t at, uint32_t len) {
    return carried_words(r, CarriedAt{0, len, at, BYTES});
}

// The slot record `r` carries, if it carries one whose set has it still.
std::optional<CarriedAt> carried(const Record& r) {
    auto [slot, lo, hi, position, check] = r.carried;
    if (check == 0 || position == ENTRY || position == BYTES) return std::nullopt;
    Region* heap = region();
    if (!heap) return std::nullopt;
    if (uint64_t(heap->base) + slot > UINT32_MAX) return std::nullopt;
    CarriedAt c{heap->base + slot, slot, uint64_t(lo) | uint64_t(hi) << 32, position};
    if (carried_words(r, c)[4] != check || c.serial == 0) return std::nullopt;
    if (slot >= heap->slots) return std::nullopt;
    if (heap->owner[slot].load(std::memory_order_acquire) != c.serial) return std::nullopt;
    return c;
}

// The frame number a use is noted at.
uint64_t now() { return mirror::frame_current() + 1; }

// A use at frame `now` noted in `used`: written only if it is another
// frame's, so a view's word is written once a frame, not at every use.
void touch(std::atomic<uint64_t>& used, uint64_t at) {
    if (used.load(std::memory_order_relaxed) != at) used.store(at, std::memory_order_relaxed);
}

}  // namespace

// ---- what a list takes ----

uint32_t Taken::index() const { return kept ? kept->staged.index : framed->index; }
const View& Taken::view() const { return kept ? kept->view : framed->view; }
const Resolved* Taken::resolved() const {
    if (kept) return kept->resolved && kept->range ? &*kept->resolved : nullptr;
    return framed->resolved ? &*framed->resolved : nullptr;
}
uint64_t Taken::stamp() const { return kept ? kept->stamp : framed->stamp; }
std::pair<uint64_t, uint64_t> Taken::range() const {
    if (kept) return kept->range.value_or(std::pair<uint64_t, uint64_t>{0, 0});
    return framed->range;
}
const TextureUse* Taken::texture() const { return kept && kept->texture ? &*kept->texture : nullptr; }
uint8_t Taken::why() const { return kept ? kept->staged.why : framed->why; }

namespace {

Taken taken_kept(const Kept* kept, Found found, bool made) {
    Taken t;
    t.kept = kept;
    t.found = found;
    t.made = made;
    return t;
}

Taken taken_framed(const Framed* framed, Found found, bool made) {
    Taken t;
    t.framed = framed;
    t.found = found;
    t.made = made;
    return t;
}

// The addresses whose changes (`stage_changed`) `view` is made again for:
// the title memory a buffer view's host copy is found by; the address of a
// placed texture (for the title's texture events, and for the format views:
// a view in another format there is a view of the texture the host writes
// there, while one does); none for another view of a texture.
std::optional<std::pair<uint64_t, uint64_t>> range_of(const View& view) {
    auto saturating = [](uint64_t a, uint64_t b) { return a + b < a ? UINT64_MAX : a + b; };
    switch (view.kind) {
        case ViewKind::Placed: {
            uint64_t address = view.placed_address();
            const uint32_t* resource = view.placed_resource();
            if (!view.placed_unordered() && resource[0] != BUFFER) return std::make_pair(address, saturating(address, 1));
            if (resource[0] == BUFFER) {
                uint64_t len = uint64_t(resource[4]) | uint64_t(resource[5]) << 32;
                return std::make_pair(address, saturating(address, std::max<uint64_t>(len, 1)));
            }
            return std::nullopt;
        }
        case ViewKind::Shader:
        case ViewKind::Unordered: {
            auto bytes = resource::resource_buffer_bytes(reinterpret_cast<const Object*>(uintptr_t(view.a)));
            if (!bytes) return std::nullopt;
            uint64_t data = uint64_t(uintptr_t(bytes->first));
            return std::make_pair(data, saturating(data, std::max<uint64_t>(bytes->second, 1)));
        }
        default:
            return std::nullopt;
    }
}

// What a view whose making was refused views, for the report: a shader view
// of a texture (0) or of a buffer (1), an unordered view of a texture (2) or
// of a buffer (3), a placed buffer view (4), a placed texture view (5).
size_t refused_kind(const View& view) {
    auto buffer = [&]() -> size_t {
        return resource::resource_buffer_bytes(reinterpret_cast<const Object*>(uintptr_t(view.a))).has_value() ? 1 : 0;
    };
    switch (view.kind) {
        case ViewKind::Shader:
            return buffer();
        case ViewKind::Unordered:
            return 2 + buffer();
        case ViewKind::Placed:
            return view.placed_resource()[0] == BUFFER ? 4 : 5;
        default:
            return 5;
    }
}

// Whether `view` is one the list makes itself (`Got::Other`).
bool is_other(const View& view) {
    return view.kind == ViewKind::Constant || view.kind == ViewKind::Sampler || view.kind == ViewKind::ConsoleSampler;
}

// ---- a thread's own ----

void graphics_heap_runs(std::vector<std::pair<uint64_t, uint64_t>>& out) {
    out.clear();
    vicious_gpu_regions_graphics_heap(
        [](void* ctx, size_t from, size_t to) {
            static_cast<std::vector<std::pair<uint64_t, uint64_t>>*>(ctx)->emplace_back(uint64_t(from), uint64_t(to));
        },
        &out);
}

using FramedAt = std::pair<std::shared_ptr<Framed>, uint32_t>;

// A thread's own: the staging slots it took and has not used, its set of
// views of per-frame memory, and the views it made at a bind in that set.
struct Mine {
    std::vector<uint32_t> slots;
    std::shared_ptr<FrameSet> set;
    // The frame it began `set` in.
    uint64_t framed_in = 0;
    // The views of per-frame memory it made at a bind since it began `set`,
    // by record words.
    Map<std::shared_ptr<Framed>> fallback;
    // The views it made in `set`.
    size_t made = 0;
    // The graphics heap's runs, as of `heap_told` reservations told.
    std::vector<std::pair<uint64_t, uint64_t>> heap;
    uint64_t heap_told = UINT64_MAX;

    // Before a view of per-frame memory is made or looked for: another set
    // at a new frame, and the graphics heap's runs as told.
    void begin() {
        uint64_t frame = mirror::frame_current();
        if (frame != framed_in || made >= FRAMED_MOST) next_set(frame);
        uint64_t told = vicious_gpu_regions_told();
        if (told != heap_told) {
            heap_told = told;
            graphics_heap_runs(heap);
        }
    }

    // Ends the thread's set of views of per-frame memory and begins another:
    // the old set ends when the thread lets go of it (its slots wait for the
    // lists that may name them, `retire`), and a record that carries none of
    // the new set's is made again in it.
    void next_set(uint64_t frame) {
        framed_in = frame;
        if (made == 0) return;
        made = 0;
        fallback.clear();
        set = FrameSet::make();
        count(N::Sets);
    }

    // A staging slot: one of the thread's, or of a block newly taken.
    std::optional<uint32_t> slot(Region* region) {
        if (!slots.empty()) {
            uint32_t s = slots.back();
            slots.pop_back();
            return s;
        }
        {
            std::lock_guard g(region->free_lock.value);
            size_t n = std::min<size_t>(region->free.size(), BLOCK);
            slots.insert(slots.end(), region->free.end() - ptrdiff_t(n), region->free.end());
            region->free.resize(region->free.size() - n);
        }
        if (slots.empty()) {
            uint32_t first = region->next.value.fetch_add(BLOCK, std::memory_order_relaxed);
            if (uint64_t(first) + BLOCK > region->slots) {
                region->next.value.fetch_sub(BLOCK, std::memory_order_relaxed);
                static std::once_flag once;
                uint32_t all = region->slots;
                std::call_once(once, [&] {
                    logf(Level::Warn, TARGET,
                         "staged views: the staged region is full; views are made at single slots of their lists "
                         "slots={}",
                         all);
                });
                return std::nullopt;
            }
            for (uint32_t s = first; s < first + BLOCK; ++s) slots.push_back(s);
        }
        uint32_t s = slots.back();
        slots.pop_back();
        return s;
    }

    // Makes `view`, a placed buffer view of per-frame memory `range`, in a
    // slot of the thread's set: it and its place in the set; what the list's
    // entry is instead if it cannot.
    std::variant<FramedAt, Got> frame(Region* region, const View& view, std::pair<uint64_t, uint64_t> range) {
        auto s = slot(region);
        if (!s) {
            count(N::Direct);
            return Got::of(Got::Direct, view);
        }
        uint32_t at = *s;
        // Before the making: a change it does not see comes after.
        uint64_t stamp = seq_ref().load(std::memory_order_seq_cst);
#ifdef VICIOUS_DIAGNOSTICS
        resource::nullviews_clear();
        resource::nullviews_path(resource::NULLVIEWS_PATH_LIST);
#endif
        auto made_view = host_make(view, cpu_of(region, at));
        if (!made_view) {
            slots.push_back(at);
            count(N::Refused + refused_kind(view));
            return Got::of(Got::Refused, view);
        }
        host_write_shift(region->shifts, region->base + at, made_view->shift);
#ifdef VICIOUS_DIAGNOSTICS
        if (made_view->resource) host_shown_after_let_go(made_view->resource.get(), region->base + at, "a staged view");
        drawstat::add(drawstat::FINDS + drawstat::FIND_KINDS - 1, 1);
#endif
        // As for a kept view (`make_kept`).
        auto framed = std::make_shared<Framed>();
        framed->view = view;
        framed->slot = at;
        framed->index = region->base + at;
        framed->range = range;
        framed->stamp = stamp;
        if (auto by = host_buffer_copy_by(view)) {
            uint64_t end = by->by_at + std::max<uint64_t>(by->by_len, 1);
            if (by->by_at >= range.first && (end < by->by_at ? UINT64_MAX : end) <= range.second)
                framed->resolved.emplace(std::move(by->copy), by->at, by->len);
        }
#ifdef VICIOUS_DIAGNOSTICS
        framed->why = resource::nullviews_last();
#endif
        FramedAt added = set->add(region, std::move(framed), std::move(made_view->resource));
        made += 1;
        // A change told while it was made that meets it: its slot is not its
        // set's. (A change told after this look finds it in its set.)
        if (seq_ref().load(std::memory_order_seq_cst) != stamp && stage_met_since(stamp, range.first, range.second)) {
            uint64_t serial = set->serial;
            if (region->owner[at].compare_exchange_strong(serial, 0, std::memory_order_acq_rel, std::memory_order_relaxed))
                moved_now();
            count(N::MetWhileMade);
        }
        return added;
    }
};

struct MineBox {
    std::mutex lock;
    Mine mine;
};
std::mutex g_mines_lock;
std::vector<std::shared_ptr<MineBox>> g_mines;

MineBox& mine_box() {
    thread_local std::shared_ptr<MineBox> mine = [] {
        auto m = std::make_shared<MineBox>();
        m->mine.set = FrameSet::make();
        std::lock_guard g(g_mines_lock);
        g_mines.push_back(m);
        return m;
    }();
    return *mine;
}

// `f` with the calling thread's own locked (by that thread, and by the
// submitting thread's sweep, which only tries).
template <typename F>
auto with_mine(F&& f) {
    MineBox& m = mine_box();
    std::lock_guard g(m.lock);
    return f(m.mine);
}

// ---- finding and making ----

// The view of per-frame memory in carried slot `c` of a record, whose set had
// it at `carried`'s look. That look was a live list's: the slot and the view
// there stay until the list ends, so the view found by the slot
// (`Region::framed`, stored before the owner) is the set's.
std::optional<Taken> take_carried(const CarriedAt& c) {
    Region* heap = region();
    if (!heap || c.slot >= heap->slots) return std::nullopt;
    const Framed* framed = heap->framed[c.slot].load(std::memory_order_acquire);
    if (!framed || framed->slot != c.slot) return std::nullopt;
    return taken_framed(framed, Found::Carried, false);
}

// Whether kept view `k` is the one an entry whose key is `key` answers with
// for records of `generation` (`words`: of an entry of the placed table, the
// record's words, whose view it must be).
bool kept_answers(const Kept& k, uint64_t key, uint32_t generation, std::optional<uint64_t> words) {
    if (!answers(key, generation) || k.staged.index != uint32_t(key)) return false;
    return words ? k.key == *words : uint32_t(k.key >> 32) == generation;
}

// The kept view entry `e` answers with, its key being `key`, as
// `kept_answers`: read from the entry's place for it (`Entry::view`) with no
// lock. For a live list's look: a view whose place it read is let go only
// after it ends.
const Kept* kept_answering(const Entry& e, uint64_t key, uint32_t generation, std::optional<uint64_t> words) {
    if (!answers(key, generation)) return nullptr;
    const Kept* kept = e.view.load(std::memory_order_acquire);
    return kept && kept_answers(*kept, key, generation, words) ? kept : nullptr;
}

// Puts `kept`, made under entry `e`'s lock, in the entry under key `fresh`:
// its place first, then the key, so a bind that reads the key finds the
// place. The view it replaces, if any: it answers no more once this returns,
// and the caller retires it (`retire`).
std::shared_ptr<Kept> put_kept(Entry& e, const std::shared_ptr<Kept>& kept, uint64_t fresh, uint64_t at) {
    std::shared_ptr<Kept> old = std::exchange(e.kept, kept);
    e.view.store(kept.get(), std::memory_order_release);
    e.used.store(at, std::memory_order_relaxed);
    uint64_t was = e.key.exchange(fresh, std::memory_order_acq_rel);
    if (was != 0 && was != fresh) moved_now();
    return old;
}

// Makes `view`'s host view in a staging slot, as a kept view of record words
// `key`; what the list's entry is instead if it cannot.
std::variant<std::shared_ptr<Kept>, Got> make_kept(const View& view, uint64_t key) {
    Region* heap = region();
    if (!heap) {
        count(N::Direct);
        return Got::of(Got::Direct, view);
    }
    auto s = with_mine([&](Mine& m) { return m.slot(heap); });
    if (!s) {
        count(N::Direct);
        return Got::of(Got::Direct, view);
    }
    uint32_t slot = *s;
    D3D12_CPU_DESCRIPTOR_HANDLE at = cpu_of(heap, slot);
    // Before the making: a change it does not see comes after.
    uint64_t stamp = seq_ref().load(std::memory_order_seq_cst);
    bool null = stage_of_nothing(view);
#ifdef VICIOUS_DIAGNOSTICS
    resource::nullviews_clear();
    resource::nullviews_path(resource::NULLVIEWS_PATH_LIST);
#endif
    // With the bytes its raw view begins early by, for the slot's entry in
    // the heap's table of shifts.
    Com<ID3D12Resource> shown;
    if (auto made_view = host_make(view, at)) {
        host_write_shift(heap->shifts, heap->base + slot, made_view->shift);
#ifdef VICIOUS_DIAGNOSTICS
        if (made_view->resource) host_shown_after_let_go(made_view->resource.get(), heap->base + slot, "a staged view");
#endif
        shown = std::move(made_view->resource);
    } else if (null) {
        // The title's own null view: the host's null view of its kind, staged
        // like any other.
        host_null_for(view, at);
        host_write_shift(heap->shifts, heap->base + slot, 0);
    } else {
        with_mine([&](Mine& m) { m.slots.push_back(slot); });
        count(N::Refused + refused_kind(view));
        return Got::of(Got::Refused, view);
    }
    auto range = range_of(view);
    bool placed = view.kind == ViewKind::Placed;
    bool buffer = range.has_value() &&
                  !(view.kind == ViewKind::Placed && !view.placed_unordered() && view.placed_resource()[0] != BUFFER);
    if (null) {
        count(N::Nulls);
    } else {
        count(N::Made + (placed ? 2 : 0) + (buffer ? 0 : 1));
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (range && placed && buffer && !null) {
        size_t cls = with_mine([&](Mine& m) { return memory_class(m.heap, range->first, range->second); });
        count(N::PlacedClass + cls);
    }
    // The bind path's finds (`drawstat::FINDS`): a buffer view's making finds
    // its copy, and resolving it below again.
    if (buffer) drawstat::add(drawstat::FINDS + drawstat::FIND_KINDS - 1, 1);
#endif
    auto kept = std::make_shared<Kept>();
    // The copy the view reads, as `readable` would resolve it now (after
    // `stamp`: a change it does not see comes after), if the memory it was
    // found by lies in `range`, whose changes make the view again (not so
    // for a view that begins past its buffer's end, found by its own range).
    if (range && buffer) {
        if (auto by = host_buffer_copy_by(view)) {
            uint64_t end = by->by_at + std::max<uint64_t>(by->by_len, 1);
            if (by->by_at >= range->first && (end < by->by_at ? UINT64_MAX : end) <= range->second)
                kept->resolved.emplace(std::move(by->copy), by->at, by->len);
        }
    }
    // Of a texture view, what a use of it finds it to be, as `readable`
    // would find it now (after `stamp`, and after its host view made its host
    // copy): kept if it holds no host resource but the one the view's own
    // holds.
    if (!buffer && !null) {
        if (auto t = host_texture_use(view)) {
            if (!t->side.twin && (!t->side.copy || t->side.copy->texture.get() == shown.get())) {
                kept->texture = std::move(*t);
                kept->texture->lend();
            }
        }
    }
    kept->staged.slot = slot;
    kept->staged.index = heap->base + slot;
    kept->staged.resource = std::move(shown);
#ifdef VICIOUS_DIAGNOSTICS
    kept->staged.why = resource::nullviews_last();
#endif
    kept->view = view;
    kept->key = key;
    kept->range = range;
    kept->stamp = stamp;
    return kept;
}

// Whether a change told after `stamp` met `range`.
bool met_after(uint64_t stamp, const std::optional<std::pair<uint64_t, uint64_t>>& range) {
    if (!range || seq_ref().load(std::memory_order_seq_cst) == stamp) return false;
    return stage_met_since(stamp, range->first, range->second);
}

// The kept view of entry `e` (number `i`) at `generation`, made now from
// `view` under the entry's lock (`held`, let go here), with record words
// `key`; `ranged`: the table's index of ranges. Its key, in `fresh`.
Got make_in_entry(Entry& e, uint32_t i, uint32_t generation, const View& view, uint64_t key, std::mutex& ranged_lock,
                  std::optional<Ranged<uint32_t, uint32_t>>& ranged, std::unique_lock<SlimLock>& held, uint64_t at,
                  uint64_t& fresh) {
    auto made = make_kept(view, key);
    if (std::holds_alternative<Got>(made)) return std::get<Got>(made);
    std::shared_ptr<Kept> kept = std::move(std::get<std::shared_ptr<Kept>>(made));
    uint32_t flags = host_is_texture_view(kept->view) ? TEXTURE : 0;
    fresh = uint64_t(generation | flags) << 32 | uint64_t(kept->staged.index);
    const Kept* shown = kept.get();
    std::shared_ptr<Kept> old;
    {
        std::lock_guard rg(ranged_lock);
        if (!ranged) ranged.emplace();
        // A change told while it was made (after the stamp) that meets it:
        // this bind uses it, no other finds it, and it ends now, counted as
        // moved (the list that takes its word is taken again at its next
        // bind). (A change told after this look finds it in `ranged` and
        // clears the key.)
        if (met_after(kept->stamp, kept->range)) {
            moved_now();
            count(N::MetWhileMade);
            retire(std::move(kept));
            fresh = 0;
            return Got::staged(taken_kept(shown, Found::Table, true));
        }
        if (kept->range) {
            ranged->insert(i, generation, kept->range->first, kept->range->second);
        } else {
            ranged->remove(i);
        }
        old = put_kept(e, kept, fresh, at);
    }
    held.unlock();
    if (old) retire(std::move(old));
    return Got::staged(taken_kept(shown, Found::Table, true));
}

// The kept view of table entry `i` at `generation`, found or made now.
Got take_kept(uint32_t i, uint32_t generation) {
    uint64_t at = now();
    Entry* e = TABLE.entry(i);
    if (!e) {
        // Past the table: made at a single slot of the list's.
        auto view = descriptor_view_at(i, generation);
        if (!view) return Got{};
        if (is_other(*view)) return Got::of(Got::Other, *view);
        count(N::Direct);
        return Got::of(Got::Direct, *view);
    }
    if (const Kept* kept = kept_answering(*e, e->key.load(std::memory_order_acquire), generation, std::nullopt)) {
        touch(e->used, at);
        return Got::staged(taken_kept(kept, Found::Table, false));
    }
    // Made here, under the entry's lock (once, whoever asks meanwhile).
    std::unique_lock held(e->lock);
    uint64_t key = e->key.load(std::memory_order_acquire);
    if (e->kept && kept_answers(*e->kept, key, generation, std::nullopt)) {
        touch(e->used, at);
        return Got::staged(taken_kept(e->kept.get(), Found::Table, false));
    }
    auto view = descriptor_view_at(i, generation);
    if (!view) {
        count(N::Gone);
        return Got{};
    }
    if (is_other(*view)) return Got::of(Got::Other, *view);
    uint64_t fresh = 0;
    Got got = make_in_entry(*e, i, generation, *view, uint64_t(generation) << 32 | uint64_t(i), g_ranged_lock, g_ranged,
                            held, at, fresh);
    // Its resource released while it was made (`stage_forgot` found its key
    // not yet there): forgotten here.
    if (fresh != 0 && !descriptor_view_at(i, generation) &&
        e->key.compare_exchange_strong(fresh, 0, std::memory_order_acq_rel, std::memory_order_relaxed))
        moved_now();
    return got;
}

Got take_placed(uint32_t i, uint32_t generation, bool make);

// The staged view of placed record `r`, which carries no slot of a view of
// per-frame memory: the kept view of the entry it carries (the placed
// table), found, or with `make` made now, as `take_kept` does a table
// entry's; by the record's words (`take_placed`) if it carries no entry or
// one that ended.
Got take_entry(const Record& r, bool make) {
    auto carried_at = carried_entry(r);
    if (!carried_at) return take_placed(r.i, r.generation, make);
    auto [i, generation] = *carried_at;
    Entry* e = PLACED_TABLE.made(i);
    if (!e) return take_placed(r.i, r.generation, make);
    uint64_t words = uint64_t(r.generation) << 32 | uint64_t(r.i);
    uint64_t at = now();
    if (const Kept* kept = kept_answering(*e, e->key.load(std::memory_order_acquire), generation, words)) {
        touch(e->used, at);
        return Got::staged(taken_kept(kept, Found::Table, false));
    }
    // Made here, under the entry's lock (once, whoever asks meanwhile).
    std::unique_lock held(e->lock);
    uint64_t key = e->key.load(std::memory_order_acquire);
    if (e->kept && kept_answers(*e->kept, key, generation, words)) {
        touch(e->used, at);
        return Got::staged(taken_kept(e->kept.get(), Found::Table, false));
    }
    // The entry ended since the record was written (`stage_left`): the
    // record names its view by its words.
    if (e->generation.load(std::memory_order_acquire) != generation) {
        held.unlock();
        count(N::NamedGone);
        return take_placed(r.i, r.generation, make);
    }
    if (!make) return Got{};
    auto view = descriptor_view_at(r.i, r.generation);
    if (!view) {
        count(N::Gone);
        return Got{};
    }
    uint64_t fresh = 0;
    Got got = make_in_entry(*e, i, generation, *view, words, g_ranged_entries_lock, g_ranged_entries, held, at, fresh);
    // The entry ended while its view was made (`stage_left` found its key
    // not yet there): forgotten here.
    if (fresh != 0 && e->generation.load(std::memory_order_acquire) != generation &&
        e->key.compare_exchange_strong(fresh, 0, std::memory_order_acq_rel, std::memory_order_relaxed))
        moved_now();
    return got;
}

// The staged view of placed record `i`, `generation` that carries no slot
// (or one its set has no more): of per-frame memory, the binding thread's own
// view in its set, else a kept view of placed memory; found, or with `make`
// made now.
Got take_placed(uint32_t i, uint32_t generation, bool make) {
    uint64_t key = uint64_t(generation) << 32 | uint64_t(i);
    auto framed = with_mine([&](Mine& m) -> std::optional<Got> {
        m.begin();
        auto address = descriptor_placed_address(i, generation);
        if (!address || !within(m.heap, *address, *address + 1)) return std::nullopt;
        Region* heap = region();
        if (!heap) return std::nullopt;
        auto f = m.fallback.find(key);
        if (f != m.fallback.end() && heap->owner[f->second->slot].load(std::memory_order_acquire) == m.set->serial) {
            count(N::FallbackFound);
            return Got::staged(taken_framed(f->second.get(), Found::Fallback, false));
        }
        if (!make) return Got{};
        // Made again in another slot if a change met it (the old one stays
        // its set's until the set goes).
        auto view = descriptor_view_at(i, generation);
        if (!view) return std::nullopt;
        auto range = range_of(*view);
        if (!range || !within(m.heap, range->first, range->second)) return std::nullopt;
        if (!(view->kind == ViewKind::Placed && view->placed_resource()[0] == BUFFER)) return std::nullopt;
        auto made = m.frame(heap, *view, *range);
        if (std::holds_alternative<Got>(made)) return std::get<Got>(made);
        std::shared_ptr<Framed> made_framed = std::get<FramedAt>(made).first;
        count(N::FallbackMade);
        Got got = Got::staged(taken_framed(made_framed.get(), Found::Fallback, true));
        m.fallback.insert_or_assign(key, std::move(made_framed));
        return got;
    });
    if (framed) return *framed;
    // (A placed texture, or a view that runs past the heap: kept across
    // frames, by address.)
    uint64_t at = now();
    Shard& s = shard(key);
    std::unique_lock held(s.lock);
    if (!s.map) s.map.emplace();
    auto found = s.map->find(key);
    if (found != s.map->end()) {
        // (A change that met its range said so on it, `stage_changed`.)
        if (!found->second->met.load(std::memory_order_acquire)) {
            touch(found->second->used, at);
            return Got::staged(taken_kept(found->second.get(), Found::Fallback, false));
        }
        // Out of its map and its index, it ends.
        std::shared_ptr<Kept> stale = std::move(found->second);
        s.map->erase(found);
        std::shared_ptr<Kept> ranged = unranged(key);
        retire(std::move(stale));
        ranged.reset();
        count(N::Stale);
    }
    if (!make) return Got{};
    auto view = descriptor_view_at(i, generation);
    if (!view) {
        count(N::Gone);
        return Got{};
    }
    auto made = make_kept(*view, key);
    if (std::holds_alternative<Got>(made)) return std::get<Got>(made);
    std::shared_ptr<Kept> kept = std::move(std::get<std::shared_ptr<Kept>>(made));
    const Kept* shown = kept.get();
    if (kept->range) {
        std::shared_ptr<Kept> was;
        {
            std::lock_guard rg(g_ranged_placed_lock);
            // A change told while it was made (after the stamp) that meets
            // it: this bind uses it, no other finds it, and it ends now,
            // counted as moved. (A change told after this look finds it in
            // the index and says so on it.)
            if (met_after(kept->stamp, kept->range)) {
                moved_now();
                count(N::MetWhileMade);
                retire(std::move(kept));
                return Got::staged(taken_kept(shown, Found::Fallback, true));
            }
            // (One left in the index under the record's words is in no map:
            // no look finds it.)
            if (!g_ranged_placed) g_ranged_placed.emplace();
            auto old = g_ranged_placed->insert(key, kept, kept->range->first, kept->range->second);
            if (old) was = std::move(*old);
        }
        if (was) retire(std::move(was));
    }
    kept->used.store(at, std::memory_order_relaxed);
    // (None is there: the map was found without one, under its lock.)
    auto [slot_at, fresh] = s.map->try_emplace(key, kept);
    if (!fresh) retire(std::exchange(slot_at->second, kept));
    return Got::staged(taken_kept(shown, Found::Fallback, true));
}

// Counts a bind (`stage_take`) by what it got, with its ticks (`bound`).
void took(const Record& r, const Got& got, uint64_t ticks) {
    bound_add_n(BoundCount::TicksAll, ticks);
    uint32_t kind = r.generation >> KIND_SHIFT;
    switch (got.kind) {
        case Got::Staged: {
            const Taken& t = got.taken;
            bool placed = kind == 0 && t.view().kind == ViewKind::Placed;
            if (!t.made) {
                if (t.found == Found::Carried) {
                    bound_add(BoundCount::TakeCarried);
                } else if (t.found == Found::Table && kind == 0) {
                    bound_add(BoundCount::TakeTable);
                    if (placed) bound_add(BoundCount::TakeTablePlaced);
                } else if (t.found == Found::Table) {
                    bound_add(BoundCount::TakeEntry);
                } else {
                    bound_add(BoundCount::TakeFallback);
                }
            } else if (t.found == Found::Table && kind == 0) {
                bound_add(BoundCount::MadeTable);
                if (placed) {
                    bound_add(BoundCount::MadeTablePlaced);
                    bound_add_n(BoundCount::TicksMadePlaced, ticks);
                }
            } else if (t.found == Found::Table) {
                bound_add(BoundCount::MadeEntry);
            } else {
                bound_add(BoundCount::MadeFallback);
            }
            if (t.made) bound_add_n(BoundCount::TicksMade, ticks);
            break;
        }
        case Got::Direct:
            bound_add(BoundCount::TakeDirect);
            break;
        case Got::Refused:
            bound_add(BoundCount::TakeRefused);
            break;
        case Got::Gone:
            bound_add(BoundCount::TakeGone);
            break;
        case Got::Other:
            bound_add(BoundCount::TakeOther);
            break;
    }
}

Got take_any(const Record& r) {
    switch (r.generation >> KIND_SHIFT) {
        case 0: {
            uint32_t guard = bound_guard();
            if (guard != GUARD_OFF) {
                bound_touch(r.i);
                // A table entry's record of a view of per-frame memory (the
                // shapes full) that carries its slot: bound by it (`1`), or
                // its view checked against the table's (`verify`).
                if (auto c = carried(r)) {
                    if (auto taken = take_carried(*c)) {
                        if (guard == GUARD_ON) {
                            bound_add(BoundCount::GuardServed);
                            return Got::staged(*taken);
                        }
                        bound_add(BoundCount::GuardChecked);
                        auto view = descriptor_view_at(r.i, r.generation);
                        if (!view || !(*view == taken->view())) bound_add_now(BoundCount::GuardDiffer);
                    }
                }
                // A bind of a record whose entry the bound would have ended
                // (`verify`): its view from the grave if the grave would still
                // have it, else a null view (must be none).
                if (guard == GUARD_VERIFY) {
                    auto [marked, in_grave] = bound_marked(r.i);
                    if (marked == r.generation)
                        bound_add_now(in_grave ? BoundCount::BoundWouldRecover : BoundCount::BoundUsed);
                }
            }
            Got got = take_kept(r.i, r.generation);
            // (`1`: a bind of a record whose entry the bound ended and whose
            // view the grave no longer has: must be none.) (Exact: an entry
            // the bound ended is only ever given again to a placed view and
            // moves its generation only by the bound.)
            if (guard == GUARD_ON && got.kind == Got::Gone && bound_marked(r.i).first != 0) {
                bound_add_now(BoundCount::BoundUsed);
                bound_age(Ages::Lost, bound_since_end(r.i));
            }
            return got;
        }
        case RECORD_PLACED: {
            // (`VICIOUS_VIEW_SHAPES=verify`: a record `1` would name by the
            // ring has its ring view checked against its own.)
            if (setnames_mode() == NamesMode::Verify) {
                setnames_check(uint64_t(r.generation) << 32 | uint64_t(r.i),
                               [&] { return descriptor_view_at(r.i, r.generation); });
            }
            if (auto c = carried(r)) {
                if (auto taken = take_carried(*c)) return Got::staged(*taken);
            }
            Got got = take_entry(r, true);
            // A record named by the ring whose slot was taken again: must be
            // none (`setnames`).
            if (got.kind == Got::Gone && descriptor_is_ring_named(r.i, r.generation))
                bound_add_now(BoundCount::NameGone);
            return got;
        }
        case RECORD_MIP:
            return take_entry(r, true);
        default:
            return Got{};
    }
}

// `stage_carry`, with what it carried (`bound`).
//
// With `VICIOUS_CAP_GUARD`, a placed buffer view whose record is a table
// entry (the shapes full, `Views::shape`) carries as one named by its shape
// does: the slot of its view of per-frame memory, made now (its set and the
// record's words checked as for any), and with `1` the place of bytes of the
// fed heap (`verify` carries none: the draw names carried bytes whatever the
// record's kind). A view of a piece keeps none: its entry is found by a
// shape's record only.
std::pair<std::array<uint32_t, 5>, Carry> carry_counted(const View& view, uint32_t i, uint32_t generation) {
    constexpr std::array<uint32_t, 5> NONE{};
    if (view.kind != ViewKind::Placed) return {NONE, Carry::None};
    bool unordered = view.placed_unordered();
    const uint32_t* resource = view.placed_resource();
    Record r{i, generation, {}};
    auto entry = [&](uint64_t place) -> std::pair<std::array<uint32_t, 5>, Carry> {
        if (auto n = named(uint64_t(generation) << 32 | uint64_t(i), place))
            return {entry_words(r, n->first, n->second), Carry::Named};
        return {NONE, Carry::None};
    };
    uint32_t kind = generation >> KIND_SHIFT;
    if (resource[0] != BUFFER) {
        auto range = range_of(view);
        if (range && !unordered && (kind == RECORD_PLACED || kind == RECORD_MIP)) return entry(range->first);
        if (kind == 0 && !unordered) return {NONE, Carry::Lost};
        return {NONE, Carry::None};
    }
    uint32_t guard = bound_guard();
    if (kind != RECORD_PLACED && (kind != 0 || guard == GUARD_OFF))
        return {NONE, kind == 0 ? Carry::Lost : Carry::None};
    auto range = range_of(view);
    if (!range) return {NONE, Carry::None};
    // A view of a piece: the piece's release ends it.
    if (vicious_gpu_pieces_holds(range->first, 1) != 0) {
        if (kind == 0) return {NONE, Carry::Lost};
        count(N::NamedPieces);
        return {entry(range->first).first, Carry::Pieces};
    }
    // A view of bytes of the fed heap: the record carries where they lie, and
    // no view of them is made here.
    Way way = Way::Unordered;
    if (!unordered) {
        FedBytes fed = host_fed_bytes(resource, view.placed_desc());
        if (fed.ok && (kind == RECORD_PLACED || guard == GUARD_ON)) {
            stage_ways_add(Way::Bytes);
            if (kind == 0) bound_add(BoundCount::GuardBytes);
            return {bytes_words(r, fed.at, fed.len), Carry::Bytes};
        }
        if (fed.ok) {
            bound_add(BoundCount::GuardBytesWould);
            return {NONE, Carry::Lost};
        }
        way = fed.why == NotFed::Typed ? Way::Typed : Way::Outside;
    }
    stage_ways_add(way);
    Region* heap = region();
    if (!heap) return {NONE, Carry::None};
    auto words = with_mine([&](Mine& m) -> std::optional<std::array<uint32_t, 5>> {
        m.begin();
        if (!within(m.heap, range->first, range->second)) return std::nullopt;
        auto made = m.frame(heap, view, *range);
        if (std::holds_alternative<Got>(made)) return std::nullopt;
        const FramedAt& framed = std::get<FramedAt>(made);
        count(N::Carried);
#ifdef VICIOUS_DIAGNOSTICS
        count(N::CarriedClass + memory_class(m.heap, range->first, range->second));
#endif
        return carried_words(r, CarriedAt{framed.first->index, framed.first->slot, m.set->serial, framed.second});
    });
    if (!words) return {NONE, Carry::None};
    if (kind == 0) bound_add(BoundCount::GuardFramed);
    return {*words, Carry::Framed};
}

}  // namespace

// ---- the region ----

void stage_use_region(ID3D12DescriptorHeap* heap, uint64_t cpu, uint32_t step, uint32_t base, uint32_t slots,
                      Shifts* shifts) {
    bool made = false;
    std::call_once(g_region_once, [&] {
        auto* r = new Region();
        r->heap = Com<ID3D12DescriptorHeap>::share(heap);
        r->cpu = cpu + uint64_t(base) * step;
        r->step = step;
        r->base = base;
        r->slots = slots;
        r->shifts = shifts;
        r->owner = std::make_unique<std::atomic<uint64_t>[]>(slots);
        r->framed = std::make_unique<std::atomic<const Framed*>[]>(slots);
        g_region.store(r, std::memory_order_release);
        made = true;
    });
    if (!made) {
        log(Level::Warn, TARGET,
            "staged views: a second shader-visible view heap, the lists of its tables name single slots, not staged "
            "views");
    }
}

bool stage_region_in(ID3D12DescriptorHeap* heap) {
    Region* r = region();
    return r && r->heap.get() == heap;
}

std::optional<size_t> stage_numbered(uint32_t index) {
    Region* r = region();
    if (!r || index < r->base || index - r->base >= r->slots) return std::nullopt;
    return size_t(index - r->base);
}

// ---- the order of lists ----

// Its serial, given now if it is not live: the next of the count, its place
// among the live lists taken under the same lock.
uint64_t stage_live_begin(uint64_t serial) {
    if (serial != 0) return serial;
    std::lock_guard g(g_order_lock);
    g_order.serial += 1;
    g_order.live.insert(g_order.serial);
    return g_order.serial;
}

// It is live no more: what ended and waited only for it is given back.
void stage_live_end(uint64_t serial) {
    if (serial == 0) return;
    std::vector<Ended> ready;
    {
        std::lock_guard g(g_order_lock);
        g_order.live.erase(serial);
        ready = g_order.ready();
    }
    give_back_all(ready);
}

// ---- changes ----

// The host copy that answers for addresses in `[start, end)` may be another
// from now on: the staged buffer views there answer no more and are made
// again at their next use, and the answers the draw states keep are dropped.
// Called with the copies' table locked: it takes no lock a making holds while
// it finds a copy.
void stage_changed(uint64_t start, uint64_t end) {
    if (end <= start) return;
    {
        std::lock_guard g(g_changes_lock);
        // Under the lock: the log's counts are in order. (After the change
        // itself: a making that began after this count saw the change.)
        uint64_t seq = seq_ref().fetch_add(1, std::memory_order_seq_cst) + 1;
        if (g_changes.size() >= log_most()) g_changes.pop_front();
        g_changes.push_back({seq, start, end});
    }
    // The kept views whose range it meets: their entries answer no more.
    // (After the count: a making that does not find this here sees it in the
    // log, `take_kept`.)
    {
        std::lock_guard g(g_ranged_lock);
        if (g_ranged) {
            auto [looked, searched] = g_ranged->meeting(start, end, [](uint32_t i, uint32_t generation) {
                if (Entry* e = TABLE.made(i)) {
                    uint64_t key = e->key.load(std::memory_order_acquire);
                    if (answers(key, generation) &&
                        e->key.compare_exchange_strong(key, 0, std::memory_order_acq_rel, std::memory_order_relaxed)) {
                        moved_now();
                        count(N::Cleared);
                    }
                }
            });
            count_n(N::Looked, looked);
            count_n(N::Searched, searched);
        }
    }
    // The same for the entries of placed textures and mip handles.
    {
        std::lock_guard g(g_ranged_entries_lock);
        if (g_ranged_entries) {
            auto [looked, searched] = g_ranged_entries->meeting(start, end, [](uint32_t i, uint32_t generation) {
                if (Entry* e = PLACED_TABLE.made(i)) {
                    uint64_t key = e->key.load(std::memory_order_acquire);
                    if (answers(key, generation) &&
                        e->key.compare_exchange_strong(key, 0, std::memory_order_acq_rel, std::memory_order_relaxed)) {
                        moved_now();
                        count(N::Cleared);
                    }
                }
            });
            count_n(N::LookedPlaced, looked);
            count_n(N::Searched, searched);
        }
    }
    // The views kept by address whose range it meets: said on the view, which
    // answers no more (`take_placed` makes it again at its next use), and
    // counted after, as a cleared key is: a list whose word names its slot is
    // taken again at its next bind. Once a view: one met already was counted
    // by the change that met it. (After the count, as above. Nothing is
    // dropped here: the index lets go of a view only where its map does.)
    {
        std::lock_guard g(g_ranged_placed_lock);
        if (g_ranged_placed) {
            auto [looked, searched] =
                g_ranged_placed->meeting(start, end, [](uint64_t, const std::shared_ptr<Kept>& kept) {
                    if (!kept->met.exchange(true, std::memory_order_acq_rel)) {
                        moved_now();
                        count(N::MetPlaced);
                    }
                });
            count_n(N::LookedPlaced, looked);
            count_n(N::Searched, searched);
        }
    }
    // The views of per-frame memory it meets: their slots are their sets' no
    // more. None lies outside the memory the sets' views have lain in. (Read
    // after the count: a view made there meanwhile sees the change in the
    // log, `FrameSet::add`.)
    if (g_framed_from.load(std::memory_order_seq_cst) >= end || g_framed_to.load(std::memory_order_seq_cst) <= start) {
        count(N::PastFrames);
        return;
    }
    Region* heap = region();
    if (!heap) return;
    std::vector<std::shared_ptr<FrameSet>> sets;
    {
        std::lock_guard g(g_open_sets_lock);
        for (const auto& w : g_open_sets)
            if (auto s = w.lock()) sets.push_back(std::move(s));
    }
    for (const auto& set : sets) {
        std::lock_guard g(set->lock);
        count_n(N::LookedFramed, set->inner.framed.size());
        for (const auto& f : set->inner.framed) {
            if (!(f->range.first < end && start < f->range.second)) continue;
            uint64_t serial = set->serial;
            if (heap->owner[f->slot].compare_exchange_strong(serial, 0, std::memory_order_acq_rel,
                                                             std::memory_order_relaxed)) {
                moved_now();
                count(N::Cleared);
            }
        }
    }
}

// How often a record's staged slot as `stage_quick` gives it, or as
// `stage_take` finds it by the record's words, may have stopped being that
// slot: an entry's key cleared or replaced, a slot's set owner cleared, a
// view kept by address met by a change, a view met by a change while it was
// made (its bind's word), each counted after the store. While the count is
// the same, a slot `stage_quick` gave for a record is the one it gives, and a
// view kept by address `stage_take` found answers still (a table's list
// walked again when it moved). A set that ends clears its slots' owners
// uncounted, and a view kept by address let go as idle (`stage_sweep`) ends
// uncounted: a slot a live list named shows the same view until the list
// ends, and nothing met it, so the list's word for it stands. Read before the
// `stage_quick` loads it is to stand for.
uint64_t stage_moved() { return moved_ref().load(std::memory_order_acquire); }

// The count of changes told (`stage_changed`): an answer of the copies' find
// taken while it was this count is what the find gives while it still is.
uint64_t stage_seq() { return seq_ref().load(std::memory_order_seq_cst); }

// The changes told with counts in `(after, upto]` as (start, end); none if
// the log no longer has them all. With `upto` a count read before a copy was
// found (`stage_seq`), the changes that copy does not show are those of later
// counts.
std::optional<std::vector<std::pair<uint64_t, uint64_t>>> stage_changes_in(uint64_t after, uint64_t upto) {
    std::vector<std::pair<uint64_t, uint64_t>> out;
    if (upto <= after) return out;
    std::lock_guard g(g_changes_lock);
    if (g_changes.empty() || g_changes.front()[0] > after + 1) return std::nullopt;
    for (auto it = g_changes.rbegin(); it != g_changes.rend(); ++it) {
        if ((*it)[0] > upto) continue;
        if ((*it)[0] <= after) break;
        out.emplace_back((*it)[1], (*it)[2]);
    }
    return out;
}

// Whether a change told after `stamp` met `[start, end)`; true too if the log
// no longer has them all.
bool stage_met_since(uint64_t stamp, uint64_t start, uint64_t end) {
    std::lock_guard g(g_changes_lock);
    return met_since_locked(stamp, start, end);
}

// What lay in `[start, end)` lies there no more (the texture events: the
// registry's entries there removed, a mip handle released; the pieces: a
// piece released): the entries of the placed table given out for views that
// begin there end. Their numbers are given out again at another generation,
// so a record that still carries one finds it ended and names its view by
// its words (`take_placed`). Takes no lock a making holds: the view an entry
// holds goes at the next `stage_sweep`, or when the entry's next view is
// made.
void stage_left(uint64_t start, uint64_t end) {
    std::lock_guard g(g_named_lock);
    if (!g_named) return;
    NamedEntries& n = *g_named;
    std::vector<uint64_t> places;
    for (auto it = n.by_place.lower_bound(start); it != n.by_place.end() && it->first < end; ++it)
        places.push_back(it->first);
    for (uint64_t place : places) {
        auto node = n.by_place.extract(place);
        for (auto [i, key] : node.mapped()) {
            n.by_record.erase(key);
            if (Entry* e = PLACED_TABLE.made(i)) {
                // The generation first: a making that stores its view after
                // this looks at it again and clears what it stored
                // (`take_entry`).
                uint32_t generation = e->generation.load(std::memory_order_acquire);
                e->generation.store(generation >= GENERATIONS ? 1 : generation + 1, std::memory_order_release);
                if (e->key.exchange(0, std::memory_order_acq_rel) != 0) moved_now();
            }
            n.free.push_back(i);
            count(N::NamedEnded);
        }
    }
}

// The title released a resource whose views were table entries
// (`descriptor_forget`): entry `i`'s view of `generation` answers no more.
// Called with the view table locked.
void stage_forgot(uint32_t i, uint32_t generation) {
    count(N::Releases);
    if (Entry* e = TABLE.made(i)) {
        uint64_t key = e->key.load(std::memory_order_acquire);
        if (answers(key, generation) &&
            e->key.compare_exchange_strong(key, 0, std::memory_order_acq_rel, std::memory_order_relaxed)) {
            moved_now();
            count(N::Cleared);
        }
    }
}

// ---- what a bind takes ----

// The slot of the view record `r` names, if a kept view of the table answers
// for it or it carries the slot of a view of per-frame memory whose set still
// has it: one load each. (A bind whose list named the slot already names it
// so; the first use in a list asks `stage_take`.)
std::optional<Quick> stage_quick(const Record& r, bool touch) {
    switch (r.generation >> KIND_SHIFT) {
        case 0: {
            // (`VICIOUS_CAP_GUARD=1`: a table entry's record of a view of
            // per-frame memory carries its slot as a shape's does.) (With the
            // guard every bind is a use of the entry, for its bound.)
            uint32_t guard = bound_guard();
            if (touch && guard != GUARD_OFF) bound_touch(r.i);
            if (guard == GUARD_ON) {
                if (auto c = carried(r)) return Quick{c->index, false, true};
            }
            Entry* e = TABLE.made(r.i);
            if (!e) return std::nullopt;
            uint64_t key = e->key.load(std::memory_order_acquire);
            if (!answers(key, r.generation)) return std::nullopt;
            return Quick{uint32_t(key), (uint32_t(key >> 32) & TEXTURE) != 0, false};
        }
        case RECORD_PLACED:
        case RECORD_MIP: {
            if (r.generation >> KIND_SHIFT == RECORD_PLACED) {
                if (auto c = carried(r)) return Quick{c->index, false, true};
            }
            auto entry = carried_entry(r);
            if (!entry) return std::nullopt;
            Entry* e = PLACED_TABLE.made(entry->first);
            if (!e) return std::nullopt;
            uint64_t key = e->key.load(std::memory_order_acquire);
            if (!answers(key, entry->second)) return std::nullopt;
            return Quick{uint32_t(key), (uint32_t(key >> 32) & TEXTURE) != 0, false};
        }
        default:
            return std::nullopt;
    }
}

// The bytes of the fed heap record `r` carries, their address and length, if
// it carries any: a list names them by their place in the heap view.
std::optional<std::pair<uint64_t, uint32_t>> stage_carried_bytes(const Record& r) {
    auto [len, lo, hi, position, check] = r.carried;
    if (check == 0 || position != BYTES) return std::nullopt;
    uint64_t at = uint64_t(lo) | uint64_t(hi) << 32;
    if (bytes_words(r, at, len)[4] != check) return std::nullopt;
    // (A table entry's record bound by its bytes: a use of the entry, for the
    // bound.)
    if (r.generation >> KIND_SHIFT == 0 && bound_guard() != GUARD_OFF) bound_touch(r.i);
    return std::make_pair(at, len);
}

#ifdef VICIOUS_DIAGNOSTICS
// Whether heap slot `index` is a slot of the sets' whose set ended and which
// still waits with its view (its owner cleared by the set's end, its view not
// yet let go by its giving back): it waits until no list live at the end is
// live, so a list live since before reads the same view at it.
bool stage_of_ended_set(uint32_t index) {
    Region* heap = region();
    if (!heap || index < heap->base || index - heap->base >= heap->slots) return false;
    uint32_t slot = index - heap->base;
    return heap->owner[slot].load(std::memory_order_acquire) == 0 &&
           heap->framed[slot].load(std::memory_order_acquire) != nullptr;
}
#endif

// The entry of a table's list for record `r` (no constant buffer view: those
// are the draw's): its staged view, found or made now, for the list `live`,
// which is live (`stage_live_begin`): what it gives stands until that list
// ends. Nothing is taken for the list: no lock of what is found, no
// reference count.
Got stage_take(const Record& r, uint64_t live) {
    (void)live;
    if (!bound_counting()) return take_any(r);
    uint64_t t0 = bound_ticks();
    Got got = take_any(r);
    took(r, got, bound_ticks() - t0);
    return got;
}

// The staged view record `r` names, if there is one now; none made. For the
// list `live`, as `stage_take`.
std::optional<Taken> stage_find(const Record& r, uint64_t live) {
    (void)live;
    auto staged = [](Got got) -> std::optional<Taken> {
        if (got.kind == Got::Staged) return got.taken;
        return std::nullopt;
    };
    switch (r.generation >> KIND_SHIFT) {
        case 0: {
            if (bound_guard() != GUARD_OFF) bound_touch(r.i);
            if (bound_guard() == GUARD_ON) {
                if (auto c = carried(r)) {
                    if (auto taken = take_carried(*c)) return taken;
                }
            }
            Entry* e = TABLE.made(r.i);
            if (!e) return std::nullopt;
            const Kept* kept = kept_answering(*e, e->key.load(std::memory_order_acquire), r.generation, std::nullopt);
            if (!kept) return std::nullopt;
            return taken_kept(kept, Found::Table, false);
        }
        case RECORD_PLACED: {
            if (auto c = carried(r)) {
                if (auto taken = take_carried(*c)) return taken;
            }
            return staged(take_entry(r, false));
        }
        case RECORD_MIP:
            return staged(take_entry(r, false));
        default:
            return std::nullopt;
    }
}

// (`VICIOUS_VIEW_SHAPES`) Whether `view`, a placed buffer view, lies in the
// title's graphics heap (per-frame memory, as `stage_carry` makes its slot).
bool stage_per_frame(const View& view) {
    auto range = range_of(view);
    if (!range) return false;
    return with_mine([&](Mine& m) {
        m.begin();
        return within(m.heap, range->first, range->second);
    });
}

// At the title's making of `view`, a placed view whose record words are `i`,
// `generation`: a view of per-frame memory (a placed buffer view whose memory
// lies in the graphics heap) is made now, by the calling thread, in a slot of
// its set, unless it reads bytes of the fed heap, of which none is made
// (`bytes_words`); the words its record carries for either
// (`Record::carried`). A shader view of a placed texture or of a mip handle,
// and a view of a piece of a streamed buffer, is given its entry of the
// placed table, and its record carries that (`named`; its host view is made
// at its first use). Zero words for any other view, or one not made (no
// staging region yet, no slot free, refused).
std::array<uint32_t, 5> stage_carry(const View& view, uint32_t i, uint32_t generation) {
    auto [words, how] = carry_counted(view, i, generation);
    bound_carried(how);
    return words;
}

// Whether `view` is one the title made of no resource: a null view of its
// own. It keeps one for each kind of view a shader declares (shader and
// unordered views of 1D, 2D, cube or 2D array, and 3D textures and of
// buffers), and its tables show them where a pass binds nothing.
bool stage_of_nothing(const View& view) {
    return (view.kind == ViewKind::Shader || view.kind == ViewKind::Unordered) && view.a == 0;
}

// The frame of the last bind of table entry `i`'s kept view plus one, 0 none
// since its last let-go.
uint64_t stage_entry_used(uint32_t i) {
    Entry* e = TABLE.made(i);
    return e ? e->used.load(std::memory_order_relaxed) : 0;
}

// For the bound's line (`bound`): pages of the table and of the placed table
// made, ended views and sets waiting, live lists, sets not ended.
std::array<uint64_t, 5> stage_bound_figures() {
    auto pages = [](const Table& t) {
        uint64_t n = 0;
        for (size_t p = 0; p < PAGES; ++p) n += t.page(p) ? 1 : 0;
        return n;
    };
    uint64_t waiting = 0, live = 0;
    {
        std::unique_lock g(g_order_lock, std::try_to_lock);
        if (g.owns_lock()) {
            waiting = g_order.ended.size();
            live = g_order.live.size();
        }
    }
    return {pages(TABLE), pages(PLACED_TABLE), waiting, live, g_sets[0].load(std::memory_order_relaxed)};
}

// Every SWEEP_FRAMES frames: lets go of the kept views no list used for
// IDLE_FRAMES frames and of those that answer no more, and ends the sets of
// threads that make views no more. Called before a submission starts, by the
// thread that submits.
void stage_sweep() {
    static std::atomic<uint64_t> swept{0};
    uint64_t frame = mirror::frame_current();
    uint64_t last = swept.load(std::memory_order_relaxed);
    if (frame < last + SWEEP_FRAMES ||
        !swept.compare_exchange_strong(last, frame, std::memory_order_relaxed, std::memory_order_relaxed))
        return;
    bound_tick();
    uint64_t at = frame + 1;
    struct Pass {
        const Table* table;
        std::mutex* lock;
        std::optional<Ranged<uint32_t, uint32_t>>* ranged;
        size_t let_go;
    };
    const Pass passes[2] = {{&TABLE, &g_ranged_lock, &g_ranged, N::LetGo},
                            {&PLACED_TABLE, &g_ranged_entries_lock, &g_ranged_entries, N::LetGoPlaced}};
    for (const Pass& pass : passes) {
        for (size_t p = 0; p < PAGES; ++p) {
            Entry* page = pass.table->page(p);
            if (!page) continue;
            for (size_t n = 0; n < PAGE; ++n) {
                Entry& e = page[n];
                uint64_t used = e.used.load(std::memory_order_relaxed);
                if (used == 0) continue;
                uint64_t key = e.key.load(std::memory_order_acquire);
                if (key != 0 && (used + IDLE_FRAMES >= at || !e.key.compare_exchange_strong(
                                                                 key, 0, std::memory_order_acq_rel,
                                                                 std::memory_order_relaxed)))
                    continue;
                if (key != 0) moved_now();
                // (Busy: a making; looked at again next time.)
                std::unique_lock held(e.lock, std::try_to_lock);
                if (!held.owns_lock()) continue;
                if (e.key.load(std::memory_order_acquire) != 0) continue;
                e.used.store(0, std::memory_order_relaxed);
                // Its key cleared, then its place: it answers no more, and
                // ends.
                e.view.store(nullptr, std::memory_order_release);
                std::shared_ptr<Kept> kept = std::move(e.kept);
                e.kept.reset();
                if (kept) {
                    count(pass.let_go);
                    retire(std::move(kept));
                }
                // Under the entry's lock: a making of it inserts its range so.
                std::lock_guard rg(*pass.lock);
                if (*pass.ranged) (*pass.ranged)->remove(uint32_t(p * PAGE + n));
            }
        }
    }
    for (Shard& s : g_shared) {
        // (Retired and let go after the locks.)
        std::vector<std::shared_ptr<Kept>> gone;
        std::vector<std::shared_ptr<Kept>> unindexed;
        {
            std::lock_guard g(s.lock);
            if (s.map) {
                for (auto it = s.map->begin(); it != s.map->end();) {
                    if (it->second->used.load(std::memory_order_relaxed) + IDLE_FRAMES < at) {
                        gone.push_back(std::move(it->second));
                        it = s.map->erase(it);
                    } else {
                        ++it;
                    }
                }
                if (std::any_of(gone.begin(), gone.end(), [](const auto& k) { return k->range.has_value(); })) {
                    std::lock_guard rg(g_ranged_placed_lock);
                    if (g_ranged_placed) {
                        for (const auto& k : gone) {
                            if (!k->range) continue;
                            if (auto was = g_ranged_placed->remove(k->key)) unindexed.push_back(std::move(*was));
                        }
                    }
                }
                count_n(N::LetGoPlaced, gone.size());
            }
        }
        // Out of their map and its index, they end.
        std::vector<Ended> ended(gone.size());
        for (size_t k = 0; k < gone.size(); ++k) ended[k].kept = std::move(gone[k]);
        if (!ended.empty()) retire_all(std::move(ended));
        unindexed.clear();
    }
    // Threads that make views of per-frame memory no more: their sets end.
    std::vector<std::shared_ptr<MineBox>> mines;
    {
        std::lock_guard g(g_mines_lock);
        mines = g_mines;
    }
    for (const auto& mine : mines) {
        std::unique_lock g(mine->lock, std::try_to_lock);
        if (!g.owns_lock()) continue;
        if (frame >= mine->mine.framed_in + 4 * SWEEP_FRAMES) mine->mine.next_set(frame);
    }
}

// ---- ways ----

// The counts of `Way`. The title's recording threads make tens of thousands
// of these views a frame: each thread counts for itself and adds to the
// totals WAYS_TOGETHER at a time (a report is short of what threads still
// hold), and only where a report is printed (a diagnostics build, or with the
// card's time), as the tables' fills count.
namespace {

constexpr size_t WAYS = size_t(Way::Outside) + 1;
std::atomic<uint64_t> g_ways[WAYS];
struct WaysLocal {
    uint64_t counts[WAYS] = {};
    uint32_t adds = 0;
};
thread_local WaysLocal t_ways;
// A thread's counts go to the totals after this many.
constexpr uint32_t WAYS_TOGETHER = 256;

// The counts since the last call with `seen`, per frame, as text.
std::string ways_text(std::mutex& lock, std::array<uint64_t, WAYS>& seen, double frames) {
    double v[WAYS];
    {
        std::lock_guard g(lock);
        for (size_t i = 0; i < WAYS; ++i) {
            uint64_t now_total = g_ways[i].load(std::memory_order_relaxed);
            uint64_t n = now_total - seen[i];
            seen[i] = now_total;
            v[i] = double(n) / std::max(frames, 1.0);
        }
    }
    return std::format(
        "{:.0f} of bytes of the fed heap, no view made (their records carry the bytes' place); made as views: {:.0f} "
        "typed, {:.0f} unordered, {:.0f} outside the fed heap",
        v[size_t(Way::Bytes)], v[size_t(Way::Typed)], v[size_t(Way::Unordered)], v[size_t(Way::Outside)]);
}

}  // namespace

void stage_ways_add(Way way) {
#ifndef VICIOUS_DIAGNOSTICS
    if (vicious_gpu_cardzones_times() == 0) return;
#endif
    WaysLocal& l = t_ways;
    l.counts[size_t(way)] += 1;
    l.adds += 1;
    if (l.adds == WAYS_TOGETHER) {
        l.adds = 0;
        for (size_t i = 0; i < WAYS; ++i) {
            if (l.counts[i] == 0) continue;
            g_ways[i].fetch_add(l.counts[i], std::memory_order_relaxed);
            l.counts[i] = 0;
        }
    }
}

#ifdef VICIOUS_DIAGNOSTICS
// The diagnostics report's line.
void stage_ways_line(double frames) {
    static std::mutex lock;
    static std::array<uint64_t, WAYS> seen{};
    logf(Level::Debug, "vicious_gpu::descriptor::stage::ways", "  placed buffer views at the title's making per frame: {}",
         ways_text(lock, seen, frames));
}
#endif

// Behind the report of the card's time (`VICIOUS_CARD_TIMES`): the counts
// since the last report, `frames` being the frames of that time.
void stage_ways_report(double frames) {
    static std::mutex lock;
    static std::array<uint64_t, WAYS> seen{};
    logf(Level::Info, "vicious_gpu::descriptor::stage::ways",
         "placed buffer views at the title's making (VICIOUS_CARD_TIMES), per frame over {:.0f} frames: {}", frames,
         ways_text(lock, seen, frames));
}

#ifdef VICIOUS_DIAGNOSTICS
// The report's lines (diagnostics builds).
void stage_line(double frames) {
    host_shifts_line(frames);
    descriptor_shapes_line(frames);
    descriptor_records_line(frames);
    std::array<uint64_t, N::End> c{};
    for (size_t i = 0; i < N::End; ++i) c[i] = g_counts[i].exchange(0, std::memory_order_relaxed);
    auto per = [&](size_t n) { return double(c[n]) / frames; };
    static std::atomic<uint64_t> seen{0};
    uint64_t all_changes = seq_ref().load(std::memory_order_relaxed);
    uint64_t changes = all_changes - seen.exchange(all_changes, std::memory_order_relaxed);
    auto kept_in = [](const Table& t) {
        uint64_t n = 0;
        for (size_t p = 0; p < PAGES; ++p) {
            Entry* page = t.page(p);
            if (!page) continue;
            for (size_t k = 0; k < PAGE; ++k) n += page[k].key.load(std::memory_order_relaxed) != 0 ? 1 : 0;
        }
        return n;
    };
    uint64_t kept = kept_in(TABLE);
    uint64_t kept_named = kept_in(PLACED_TABLE);
    uint64_t named_now = 0;
    {
        std::lock_guard g(g_named_lock);
        named_now = g_named ? g_named->by_record.size() : 0;
    }
    logf(Level::Debug, TARGET,
         "  entries of views of placed memory whose end is told (placed textures, mip handles, pieces of streamed "
         "buffers) per frame: {:.1f} given at a view's write and {:.1f} writes of a record that had one ({:.1f} of both "
         "views of pieces), {:.1f} ended at the leaving of what they view, {:.1f} binds of a record whose entry had "
         "ended (named by its words); now {} entries, {} with a kept view",
         per(N::Named), per(N::NamedAgain), per(N::NamedPieces), per(N::NamedEnded), per(N::NamedGone), named_now,
         kept_named);
    // The views kept by address, by what they view and where: these are the
    // ones a bind still searches for (`take_placed`).
    {
        uint32_t all = 0, textures = 0, unordered = 0, in_buffer = 0, in_pieces = 0, window = 0, owned = 0, fed = 0,
                 unresolved = 0;
        for (Shard& s : g_shared) {
            std::lock_guard g(s.lock);
            if (!s.map) continue;
            for (const auto& [key, k] : *s.map) {
                all += 1;
                bool texture = host_is_texture_view(k->view);
                textures += texture ? 1 : 0;
                unordered += k->view.kind == ViewKind::Placed && k->view.placed_unordered() ? 1 : 0;
                bool is_window = false, is_owned = false, is_fed = false;
                if (k->resolved && k->resolved->copy) {
                    is_window = k->resolved->copy->window;
                    is_owned = k->resolved->copy->owned;
                    is_fed = k->resolved->copy->fed;
                }
                if (k->range) {
                    in_buffer += mirror::shadow_extent(k->range->first).has_value() ? 1 : 0;
                    in_pieces += vicious_gpu_pieces_holds(k->range->first, 1) != 0 ? 1 : 0;
                }
                window += is_window ? 1 : 0;
                owned += is_owned ? 1 : 0;
                fed += is_fed ? 1 : 0;
                unresolved += !(is_window || is_owned || is_fed) && !texture ? 1 : 0;
            }
        }
        logf(Level::Debug, TARGET,
             "  views kept by address now (a bind searches for each): {} in all, {} of textures, {} unordered; {} begin "
             "inside a title buffer registered at its address, {} in the range of the streamed buffers' pieces; by "
             "their host copy: {} a window of memory outside buffers, {} a buffer the GPU owns, {} the fed heap's, {} "
             "of buffers with another copy or none resolved",
             all, textures, unordered, in_buffer, in_pieces, window, owned, fed, unresolved);
    }
    size_t ranged = 0, ranged_placed = 0, placed = 0;
    {
        std::lock_guard g(g_ranged_lock);
        ranged = g_ranged ? g_ranged->len() : 0;
    }
    {
        std::lock_guard g(g_ranged_placed_lock);
        ranged_placed = g_ranged_placed ? g_ranged_placed->len() : 0;
    }
    for (Shard& s : g_shared) {
        std::lock_guard g(s.lock);
        placed += s.map ? s.map->size() : 0;
    }
    uint64_t taken = 0, back = 0, slots = 0;
    if (Region* heap = region()) {
        taken = heap->next.value.load(std::memory_order_relaxed);
        std::lock_guard g(heap->free_lock.value);
        back = heap->free.size();
        slots = heap->slots;
    }
    uint64_t refused = 0;
    for (size_t k = 0; k < 6; ++k) refused += c[N::Refused + k];
    logf(Level::Debug, TARGET,
         "  staged views per frame: {:.0f} kept views made (table entries' buffer views {:.0f} and texture views "
         "{:.0f}, placed buffer views {:.0f} and placed texture views {:.0f} kept by address, the title's null views "
         "{:.0f}), {:.0f} made at a single slot (no staging slot), {:.0f} refused by their making (shader views of "
         "textures {:.0f} and of buffers {:.0f}, unordered views of textures {:.0f} and of buffers {:.0f}, placed buffer "
         "views {:.0f}, placed texture views {:.0f}), {:.0f} records naming no view; {:.1f} changes and {:.1f} releases "
         "of resources with views told ({:.1f} of the changes outside the memory of all views of per-frame memory; the "
         "changes searched {:.1f} size classes of the kept views' ranges and looked at {:.1f} kept views of table "
         "entries, {:.1f} kept by address and {:.1f} views of per-frame memory), {:.1f} staged views they cleared at "
         "the event and {:.1f} kept by address they met at the event, {:.1f} met by one while made, {:.1f} kept by "
         "address found met at a use; let go {:.1f} kept views of table entries and {:.1f} kept by address (idle {} "
         "frames, or cleared); now {} kept views of table entries ({} with a range), {} kept by address ({} with a "
         "range), {} of {} staging slots handed out ({} given back)",
         per(N::Made + 0) + per(N::Made + 1) + per(N::Made + 2) + per(N::Made + 3) + per(N::Nulls), per(N::Made + 0),
         per(N::Made + 1), per(N::Made + 2), per(N::Made + 3), per(N::Nulls), per(N::Direct), double(refused) / frames,
         per(N::Refused + 0), per(N::Refused + 1), per(N::Refused + 2), per(N::Refused + 3), per(N::Refused + 4),
         per(N::Refused + 5), per(N::Gone), double(changes) / frames, per(N::Releases), per(N::PastFrames),
         per(N::Searched), per(N::Looked), per(N::LookedPlaced), per(N::LookedFramed), per(N::Cleared),
         per(N::MetPlaced), per(N::MetWhileMade), per(N::Stale), per(N::LetGo), per(N::LetGoPlaced), IDLE_FRAMES, kept,
         ranged, placed, ranged_placed, taken, slots, back);
    uint64_t alive = g_sets[0].load(std::memory_order_relaxed);
    uint64_t given_back = g_sets[2].load(std::memory_order_relaxed);
    uint64_t given = g_sets[3].load(std::memory_order_relaxed);
    size_t held = 0;
    {
        std::vector<std::shared_ptr<FrameSet>> open;
        {
            std::lock_guard g(g_open_sets_lock);
            for (const auto& w : g_open_sets)
                if (auto s = w.lock()) open.push_back(std::move(s));
        }
        for (const auto& set : open) held += set->len();
    }
    logf(Level::Debug, TARGET,
         "  views of per-frame memory per frame (placed buffer views in the title's graphics heap, in a slot of a "
         "thread's set for the frame): {:.0f} made at the title's making of the view, its record carrying the slot (in "
         "the transient pool {:.0f}, elsewhere in the graphics heap {:.0f}); {:.0f} made at a bind (no slot carried, or "
         "one a change met) and {:.0f} found again so; placed buffer views kept by address, by where their memory "
         "lies: transient pool {:.0f}, elsewhere in the graphics heap {:.0f}, anywhere else {:.0f}; {:.1f} sets begun; "
         "now {} sets not ended with {} slots; since the start {} sets given back with {} slots",
         per(N::Carried), per(N::CarriedClass + 0), per(N::CarriedClass + 1), per(N::FallbackMade),
         per(N::FallbackFound), per(N::PlacedClass + 0), per(N::PlacedClass + 1), per(N::PlacedClass + 2),
         per(N::Sets), alive, held, given_back, given);
    uint64_t waiting = 0, live = 0, serial = 0;
    std::optional<uint64_t> oldest;
    {
        std::lock_guard g(g_order_lock);
        waiting = g_order.ended.size();
        live = g_order.live.size();
        if (!g_order.live.empty()) oldest = *g_order.live.begin();
        serial = g_order.serial;
    }
    std::string oldest_text = oldest ? std::format("made live {} lists ago", serial - *oldest) : std::string("none");
    static std::atomic<uint64_t> serial_seen{0};
    uint64_t made_live = serial - serial_seen.exchange(serial, std::memory_order_relaxed);
    logf(Level::Debug, TARGET,
         "  the order of lists (staged views are given back only when no list that may name them is live) per frame: "
         "{:.0f} lists made live, {:.0f} kept views and {:.1f} sets of views of per-frame memory ended; now {} wait, {} "
         "lists are live, the oldest {}",
         double(made_live) / frames, per(N::EndedViews), per(N::EndedSets), waiting, live, oldest_text);
    stage_ways_line(frames);
}
#endif

}  // namespace vicious::gpu::descriptor

// ---- the draw state's C exports (bridge/gpudescriptor.h) ----

using namespace vicious::gpu::descriptor;

namespace {

static_assert(sizeof(Record) == sizeof(vicious_gpu_descriptor_record));

}  // namespace

extern "C" {

// The pages of the two tables of kept views, the change count and the moved
// count.
alignas(64) void* vicious_gpu_stage_pages[2][VICIOUS_GPU_STAGE_PAGES] = {};
alignas(64) uint64_t vicious_gpu_stage_seq = 0;
alignas(64) uint64_t vicious_gpu_stage_moved = 0;

uint64_t vicious_gpu_stage_live_begin(uint64_t serial) { return stage_live_begin(serial); }

void vicious_gpu_stage_live_end(uint64_t serial) { stage_live_end(serial); }

void vicious_gpu_stage_ways_report(double frames) { stage_ways_report(frames); }

#ifdef VICIOUS_DIAGNOSTICS

void vicious_gpu_stage_line(double frames) { stage_line(frames); }
#endif

}  // extern "C"
