// Buffer objects of the write-combined and coherent heaps that the CPU
// writes and the GPU only reads ("uploaded").
//
// **The class**, decided at gbuf_create_resource 0x14006DC20 (wcheap): the
// creation allocated the object's memory, all of it lies in the
// write-combined heap or in a reservation labelled GPU coherent (regions),
// it has no GPU-write bind (0x80, 0x104, 0x108; a member of a ring made
// inside wcheap's object_rings_making functions is judged without its
// copy-destination bit) and no "the CPU reads this" mark (bit 2 of the GPU's
// kind).
// Whether the API makes a resource for it does not enter. A creation on
// borrowed memory (its memory field set by the caller) starting in one of the
// two heaps is a candidate by the same rule and two more: the API made no
// resource for it inside the creation, and no registered buffer or object
// holds a byte of it (an alias over a live owner); registered at the return,
// its release is seen at gbuf_release 0x144FAFDB0, which names it
// (gbuf_release_parts is passed only memory a buffer owned).
//
// **What is done with it.** The object is registered once (shadow): by the
// API's creation inside the title's call when there is one, else at the
// call's return with count x stride. Its host copy is made at its first use
// (a bind, view or copy that finds it by address), in the card's memory,
// shaped as the copy of memory the GPU owns, and title memory's bytes go up
// to it ahead of the next submission; the whole object goes up again at each
// close of a write lock on it (tex_unlock at entry, mode other than read),
// seen opened or not. Nothing asks the write watch, refreshes, snapshots,
// compares or writes back for it. Its range is not the GPU's: title memory
// stays the truth, for the title and for the layer's own readers of it. A
// list that reads it while a write lock on it is open is noted (the host
// list's note_open_use), and the object's bytes as they are then go up ahead
// of that list's submission. A table's entry of its copy is asked at the
// list's first take of it and again after any write lock on an object opens
// (bufobj_opened): a read under an open lock follows an ask made while that
// lock was open. Its release (gbuf_release_parts at entry) takes its entry
// out however it was registered; lists and waiting uploads keep its copy.
//
// **Leaving the class** (BufLeave): a read lock on it, shader writes a list
// declares on its copy, a copy of the title's into it, a write of the
// layer's into its title memory. The object is mirrored from then on: its
// entry gets a mirrored copy at the next lookup (the shadow's lookup). What
// the operation that found it wrote into the uploaded copy is in neither
// title memory nor that mirrored copy.
//
// **Counts** (bufobj_report, diagnostics builds): objects alive and the
// card's memory their copies hold, creations by heap, candidates left out by
// reason, uploads, objects that left by reason (each said once per reason
// and creation chain), the miss count (asks in the two heaps that find no
// registered object, by who asked and what the address is), the open-lock
// count (lists that used an object while a write lock on it was open, and of
// them those submitted with it still open) and, in diagnostics builds, the
// check: a hash of each object's title bytes at each event, taken again
// where no write lock is open; a difference is a write with no event.
#include "gpu/resource/views.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <thread>

#include "bridge/gpumem.h"
#include "gpu/mirror/shadow.h"
#include "pipeline/hash.h"

namespace vicious::gpu::resource {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::bufobj";
constexpr auto RELAXED = std::memory_order_relaxed;

#ifdef VICIOUS_DIAGNOSTICS
constexpr std::string_view CHECK_TARGET = "vicious_gpu::bufobj::check";
#endif

constexpr std::array<std::string_view, BUF_LEAVES> LEAVE_WORDS = {
    "a read lock",
    "shader writes declared",
    "a copy's destination",
    "a write of the layer's",
};

#ifdef VICIOUS_DIAGNOSTICS
constexpr std::array<std::string_view, BUF_MISSES> MISS_WORDS = {
    "begun inside a registered buffer and ending beyond it",
    "nothing known",
};
#endif

#ifdef VICIOUS_DIAGNOSTICS
// A heap as the log prints it.
std::string_view heap_debug(BufHeap heap) { return heap == BufHeap::WcHeap ? "WcHeap" : "Coherent"; }
#endif

// A saturating sum.
inline size_t sat_add(size_t a, size_t b) { return a > SIZE_MAX - b ? SIZE_MAX : a + b; }

// ----- Counts -----

constexpr size_t CREATED = 0;
constexpr size_t CREATED_BYTES = CREATED + 2;
constexpr size_t BY_API = CREATED_BYTES + 2;
constexpr size_t AT_RETURN = BY_API + 1;
constexpr size_t LEFT_OUT = AT_RETURN + 1;
constexpr size_t RELEASED = LEFT_OUT + BUF_OUTS;
constexpr size_t STALE = RELEASED + 1;
constexpr size_t FIRST_USES = STALE + 1;
constexpr size_t FIRST_BYTES = FIRST_USES + 1;
constexpr size_t CLOSES = FIRST_BYTES + 1;
constexpr size_t CLOSE_BYTES = CLOSES + 1;
constexpr size_t CLOSES_BEFORE_USE = CLOSE_BYTES + 1;
constexpr size_t CLOSES_UNSEEN = CLOSES_BEFORE_USE + 1;
constexpr size_t LOCKS = CLOSES_UNSEEN + 1;
constexpr size_t LEFT = LOCKS + 1;
constexpr size_t USES_OPEN = LEFT + BUF_LEAVES;
constexpr size_t SUBMITTED_OPEN = USES_OPEN + 1;
// By BufMiss (BUF_MISSES).
constexpr size_t MISS = SUBMITTED_OPEN + 1;
constexpr size_t NO_UPLOAD = MISS + BUF_MISSES;
constexpr size_t ARENAS = NO_UPLOAD + 1;
constexpr size_t ARENA_BYTES = ARENAS + 1;
constexpr size_t OWN_UPLOADS = ARENA_BYTES + 1;
constexpr size_t OWN_UPLOAD_BYTES = OWN_UPLOADS + 1;
constexpr size_t CHECKS = OWN_UPLOAD_BYTES + 1;
constexpr size_t CHECK_BYTES = CHECKS + 1;
constexpr size_t CHANGED = CHECK_BYTES + 1;
constexpr size_t UNREADABLE = CHANGED + 1;
constexpr size_t OVERLAID = UNREADABLE + 1;
constexpr size_t DIRECTORY = OVERLAID + 1;
constexpr size_t AT_SUBMIT = DIRECTORY + 1;
constexpr size_t AT_SUBMIT_BYTES = AT_SUBMIT + 1;
// Creations on borrowed memory in the two heaps: in the class by heap
// (count, bytes), left out by BufOut, objects of them released.
constexpr size_t BORROWED_IN = AT_SUBMIT_BYTES + 1;
constexpr size_t BORROWED_IN_BYTES = BORROWED_IN + 2;
constexpr size_t BORROWED_OUT = BORROWED_IN_BYTES + 2;
constexpr size_t BORROWED_RELEASED = BORROWED_OUT + BUF_OUTS;
// The check's sweeps and their time (microseconds), wherever they ran.
constexpr size_t CHECK_SWEEPS = BORROWED_RELEASED + 1;
constexpr size_t CHECK_US = CHECK_SWEEPS + 1;
constexpr size_t N = CHECK_US + 1;

// Since the start.
std::atomic<uint64_t> g_ever[N];

inline void add(size_t what, uint64_t n) { g_ever[what].fetch_add(n, RELAXED); }

// ----- The registry -----

// The objects by start; they do not overlap.
std::shared_mutex g_objects_lock;
std::map<size_t, BufRef> g_objects;
// Whether any object was registered (asked first by the hot paths).
std::atomic<bool> g_any{false};
// Write locks opened on objects so far, counted after the object's own count
// (bufobj_opened).
std::atomic<uint64_t> g_opened{0};

// The objects of `map` sharing a byte with [at, end), from the highest
// start down; `f` false stops.
template <typename F>
void meeting(const std::map<size_t, BufRef>& map, size_t at, size_t end, F&& f) {
    auto it = map.lower_bound(end);
    while (it != map.begin()) {
        --it;
        const BufObject& o = *it->second;
        if (!(o.start + o.len > at)) break;
        if (!f(it->second)) break;
    }
}

#ifdef VICIOUS_DIAGNOSTICS
// ----- The miss count -----

// The misses since the start by who asked and what the address was.
std::mutex g_missed_lock;
std::vector<std::pair<std::pair<std::string_view, uint32_t>, std::array<uint64_t, BUF_MISSES>>> g_missed;

// ----- The open-lock count -----

// An object used under an open lock: bytes, bind, lists that used it
// recorded while a write lock on it was open, of them submitted with it
// still open, its creation chain.
struct OpenUse {
    size_t len;
    uint16_t bind;
    uint64_t lists;
    uint64_t submitted;
    Chain chain;
};
std::mutex g_open_uses_lock;
std::map<size_t, OpenUse> g_open_uses;
#endif

}  // namespace

// ----- The object -----

BufObject::BufObject(size_t start_, size_t len_, uint16_t bind_, uint16_t mem_flags_, BufHeap heap_, bool by_api_,
                     bool borrowed_)
    : start(start_), len(len_), bind(bind_), mem_flags(mem_flags_), heap(heap_), by_api(by_api_), borrowed(borrowed_) {
#ifdef VICIOUS_DIAGNOSTICS
    mirror::writers_title_chain(chain.data(), 16);
#endif
}

void BufObject::release() const {
    if (refs_.fetch_sub(1, std::memory_order_acq_rel) == 1) delete this;
}

void BufObject::leave(BufLeave why) const {
    uint8_t expected = 0;
    if (!left.compare_exchange_strong(expected, uint8_t(why), RELAXED, RELAXED)) return;
    add(LEFT + size_t(why) - 1, 1);
    vicious_gpu_stage_changed(uint64_t(start), uint64_t(start + len));
#ifdef VICIOUS_DIAGNOSTICS
    static std::mutex said_lock;
    static std::vector<std::pair<uint8_t, Chain>> said;
    bool first = false;
    {
        std::lock_guard g(said_lock);
        std::pair<uint8_t, Chain> key{uint8_t(why), chain};
        first = std::find(said.begin(), said.end(), key) == said.end();
        if (first) said.push_back(key);
    }
    if (first)
        logf(Level::Warn, TARGET,
             "buffer objects: an object left the class ({}), mirrored from now on (said once per reason and creation "
             "chain; counted) address={:#x} size={} bind={:#x} mem_flags={:#x} heap={} used={} created_by={}",
             LEAVE_WORDS[size_t(why) - 1], start, len, bind, mem_flags, heap_debug(heap), used.load(RELAXED),
             views_quoted(mirror::writers_chain_text(chain.data())));
#endif
}

std::string_view BufObject::left_words() const {
    uint8_t why = left.load(RELAXED);
    return why != 0 ? LEAVE_WORDS[size_t(why) - 1] : std::string_view();
}

// ----- The registry -----

BufRef bufobj_new(size_t start, size_t len, uint16_t bind, uint16_t mem_flags, BufHeap heap, bool by_api,
                  bool borrowed) {
    return BufRef(new BufObject(start, len, bind, mem_flags, heap, by_api, borrowed), true);
}

bool bufobj_any() { return g_any.load(RELAXED); }

void bufobj_registered_over(size_t start, size_t len) {
    if (g_ever[OVERLAID].fetch_add(1, RELAXED) == 0)
        logf(Level::Warn, TARGET,
             "buffer objects: another buffer was registered over an object of the class, whose copy is not its own "
             "(said once; counted) start={:#x} len={}",
             start, len);
}

BufDecided bufobj_decide(uint16_t bind, uint16_t mem_flags, size_t start, size_t len) {
    BufDecided d;
    if (auto out = bufobj_flags_out(bind, mem_flags)) {
        d.out = *out;
        return d;
    }
    if (mirror::regions_in_wc_heap(start, len)) {
        d.ok = true;
        d.heap = BufHeap::WcHeap;
    } else if (mirror::regions_in_coherent(start, len)) {
        d.ok = true;
        d.heap = BufHeap::Coherent;
    } else {
        d.out = BufOut::Elsewhere;
    }
    return d;
}

void bufobj_left_out(BufOut why) { add(LEFT_OUT + size_t(why), 1); }

std::vector<BufRef> bufobj_created(const BufRef& object) {
    std::vector<BufRef> stale;
    {
        std::unique_lock g(g_objects_lock);
        std::vector<size_t> over;
        meeting(g_objects, object->start, object->start + object->len, [&](const BufRef& o) {
            if (o.get() != object.get()) over.push_back(o->start);
            return true;
        });
        for (size_t s : over) {
            auto it = g_objects.find(s);
            if (it == g_objects.end()) continue;
            stale.push_back(std::move(it->second));
            g_objects.erase(it);
        }
        g_objects.insert_or_assign(object->start, object);
        g_any.store(true, RELAXED);
    }
    add(CREATED + size_t(object->heap), 1);
    add(CREATED_BYTES + size_t(object->heap), object->len);
    add(object->by_api ? BY_API : AT_RETURN, 1);
    add(STALE, stale.size());
    // (An object used inside its creation keeps the hash of what went up.)
#ifdef VICIOUS_DIAGNOSTICS
    if (!object->used.load(RELAXED)) bufobj_check_now(*object);
#endif
    return stale;
}

std::vector<BufRef> bufobj_allocated_over(size_t start, size_t len) {
    std::vector<BufRef> stale;
    if (!g_any.load(RELAXED) || len == 0) return stale;
    std::unique_lock g(g_objects_lock);
    std::vector<size_t> over;
    meeting(g_objects, start, start + len, [&](const BufRef& o) {
        over.push_back(o->start);
        return true;
    });
    for (size_t s : over) {
        auto it = g_objects.find(s);
        if (it == g_objects.end()) continue;
        stale.push_back(std::move(it->second));
        g_objects.erase(it);
    }
    add(STALE, stale.size());
    return stale;
}

bool bufobj_meets(size_t start, size_t len) {
    if (!g_any.load(RELAXED)) return false;
    size_t end = sat_add(start, std::max<size_t>(len, 1));
    std::shared_lock g(g_objects_lock);
    bool met = false;
    meeting(g_objects, start, end, [&](const BufRef&) {
        met = true;
        return false;
    });
    return met;
}

bool bufobj_created_borrowed(const BufRef& object) {
    {
        std::unique_lock g(g_objects_lock);
        bool met = false;
        meeting(g_objects, object->start, object->start + object->len, [&](const BufRef&) {
            met = true;
            return false;
        });
        if (met) return false;
        g_objects.insert_or_assign(object->start, object);
        g_any.store(true, RELAXED);
    }
    add(BORROWED_IN + size_t(object->heap), 1);
    add(BORROWED_IN_BYTES + size_t(object->heap), object->len);
#ifdef VICIOUS_DIAGNOSTICS
    bufobj_check_now(*object);
#endif
    return true;
}

void bufobj_borrowed_out(BufOut why) { add(BORROWED_OUT + size_t(why), 1); }

BufRef bufobj_released(size_t start) {
    if (!g_any.load(RELAXED)) return BufRef();
    BufRef gone;
    {
        std::unique_lock g(g_objects_lock);
        auto it = g_objects.find(start);
        if (it == g_objects.end() || it->second->borrowed) return BufRef();
        gone = std::move(it->second);
        g_objects.erase(it);
    }
    add(RELEASED, 1);
    return gone;
}

BufRef bufobj_released_borrowed(size_t start) {
    if (!g_any.load(RELAXED)) return BufRef();
    BufRef gone;
    {
        std::unique_lock g(g_objects_lock);
        auto it = g_objects.find(start);
        if (it == g_objects.end() || !it->second->borrowed) return BufRef();
        gone = std::move(it->second);
        g_objects.erase(it);
    }
    add(BORROWED_RELEASED, 1);
    return gone;
}

BufRef bufobj_at(size_t start) {
    if (!g_any.load(RELAXED)) return BufRef();
    std::shared_lock g(g_objects_lock);
    auto it = g_objects.find(start);
    return it == g_objects.end() ? BufRef() : it->second;
}

BufRef bufobj_holding(size_t address) {
    if (!g_any.load(RELAXED)) return BufRef();
    std::shared_lock g(g_objects_lock);
    auto it = g_objects.upper_bound(address);
    if (it == g_objects.begin()) return BufRef();
    --it;
    const BufObject& o = *it->second;
    return address < o.start + o.len ? it->second : BufRef();
}

bool bufobj_in_one(size_t at, size_t len) {
    BufRef o = bufobj_holding(at);
    return o && o->in_class() && at + std::max<size_t>(len, 1) <= o->start + o->len;
}

void bufobj_leave_over(size_t at, size_t len, BufLeave why) {
    if (!g_any.load(RELAXED) || len == 0) return;
    std::vector<BufRef> hit;
    {
        std::shared_lock g(g_objects_lock);
        meeting(g_objects, at, sat_add(at, len), [&](const BufRef& o) {
            if (o->in_class()) hit.push_back(o);
            return true;
        });
    }
    for (const BufRef& o : hit) o->leave(why);
}

void bufobj_layer_writes(size_t at, size_t len) {
    if (g_any.load(RELAXED)) bufobj_leave_over(at, len, BufLeave::LayerWrite);
}

void bufobj_destination(size_t at, size_t len) {
    if (g_any.load(RELAXED)) bufobj_leave_over(at, len, BufLeave::CopyDest);
}

void bufobj_lock_opened(const BufObject& object) {
    object.open.fetch_add(1, RELAXED);
    g_opened.fetch_add(1, std::memory_order_release);
    object.events.fetch_add(1, RELAXED);
    add(LOCKS, 1);
}

uint64_t bufobj_opened() { return g_opened.load(std::memory_order_acquire); }

bool bufobj_lock_closing(const BufObject& object) {
    uint32_t n = object.open.load(RELAXED);
    bool seen = false;
    while (n > 0) {
        if (object.open.compare_exchange_weak(n, n - 1, RELAXED, RELAXED)) {
            seen = true;
            break;
        }
    }
    object.events.fetch_add(1, RELAXED);
    if (!seen) add(CLOSES_UNSEEN, 1);
    return seen;
}

void bufobj_closed(const BufObject& object, BufClosed how) {
    if (how == BufClosed::BeforeUse) {
        add(CLOSES_BEFORE_USE, 1);
#ifdef VICIOUS_DIAGNOSTICS
        bufobj_check_now(object);
#endif
    }
    (void)object;
}

void bufobj_sent(const BufObject& object, BufSent why, std::span<const uint8_t> bytes) {
    size_t n = why == BufSent::First ? FIRST_USES : CLOSES;
    size_t b = why == BufSent::First ? FIRST_BYTES : CLOSE_BYTES;
    add(n, 1);
    add(b, bytes.size());
#ifdef VICIOUS_DIAGNOSTICS
    bufobj_check_sent(object, bytes);
#endif
    (void)object;
}

void bufobj_directory_declared() { add(DIRECTORY, 1); }

void bufobj_lock_event(const BufObject& object) { object.events.fetch_add(1, RELAXED); }

void bufobj_sent_at_submission(uint64_t bytes) {
    add(AT_SUBMIT, 1);
    add(AT_SUBMIT_BYTES, bytes);
}

void bufobj_no_upload() { add(NO_UPLOAD, 1); }

void bufobj_upload_memory(bool arena, uint64_t bytes) {
    if (arena) {
        add(ARENAS, 1);
        add(ARENA_BYTES, bytes);
    } else {
        add(OWN_UPLOADS, 1);
        add(OWN_UPLOAD_BYTES, bytes);
    }
}

#ifdef VICIOUS_DIAGNOSTICS

// ----- The miss count -----

bool bufobj_counts_miss(size_t address) {
    return mirror::regions_in_wc_heap(address, 0) || mirror::regions_in_coherent(address, 0);
}

void bufobj_missed(size_t address, size_t len, std::string_view file, uint32_t line, BufMiss what) {
    add(MISS + size_t(what), 1);
    seen_missed(address, sat_add(address, std::max<size_t>(len, 1)));
    bool first = false;
    {
        std::lock_guard g(g_missed_lock);
        std::pair<std::string_view, uint32_t> who{file, line};
        auto it = std::find_if(g_missed.begin(), g_missed.end(), [&](const auto& e) { return e.first == who; });
        if (it != g_missed.end()) {
            it->second[size_t(what)] += 1;
            first = it->second[size_t(what)] == 1;
        } else {
            std::array<uint64_t, BUF_MISSES> n{};
            n[size_t(what)] = 1;
            g_missed.push_back({who, n});
            first = true;
        }
    }
    if (first)
        logf(Level::Debug, TARGET,
             "buffer objects: an ask in the two heaps found no registered object ({}; said once per asker and kind; "
             "counted) address={:#x} len={} asked_at={}:{} reservation={}",
             MISS_WORDS[size_t(what)], address, len, file, line,
             views_quoted(mirror::regions_describe(mirror::regions_base_of(address))));
}

// ----- The open-lock count -----

void bufobj_used_open(const BufObject& object) {
    add(USES_OPEN, 1);
    std::lock_guard g(g_open_uses_lock);
    auto [it, _] = g_open_uses.try_emplace(object.start, OpenUse{object.len, object.bind, 0, 0, object.chain});
    it->second.lists += 1;
}

void bufobj_submitting(std::span<const BufObject* const> objects) {
    for (const BufObject* o : objects) {
        if (!o || !(o->lock_open() && o->in_class())) continue;
        add(SUBMITTED_OPEN, 1);
        bool first = false;
        {
            std::lock_guard g(g_open_uses_lock);
            auto [it, _] = g_open_uses.try_emplace(o->start, OpenUse{o->len, o->bind, 0, 0, o->chain});
            it->second.submitted += 1;
            first = it->second.submitted == 1;
        }
        if (first)
            logf(Level::Debug, TARGET,
                 "buffer objects: a list that uses an object was submitted while a write lock on it was open (said "
                 "once per object; counted) address={:#x} size={} bind={:#x} created_by={}",
                 o->start, o->len, o->bind, views_quoted(mirror::writers_chain_text(o->chain.data())));
    }
}

// ----- The check -----
//
// Diagnostics builds: whether each object's title bytes change only at its
// events: each is hashed at its creation, its uploads and the closes before
// its first use, and up to 16 MiB a frame hashed again where no write lock
// is open; a difference is a write with no event.

namespace {

// Title bytes hashed again per frame, at most.
constexpr size_t PER_FRAME = size_t(16) << 20;

// finals' Reader::Check (the check's checksums).
constexpr uint32_t READER_CHECK = 4;

// The hash of `object`'s title bytes now; none if a page of them cannot be
// read.
std::optional<uint64_t> check_read(const BufObject& object) {
    thread_local std::vector<uint8_t> scratch;
    scratch.clear();
    scratch.resize(object.len, 0);
    vicious_gpu_finals_reading(READER_CHECK);
    if (!mirror::read_title(reinterpret_cast<const uint8_t*>(object.start), scratch.data(), scratch.size()))
        return std::nullopt;
    add(CHECK_BYTES, object.len);
    return bufobj_check_hash(scratch);
}

// Where the sweep goes on from, and the frame it last ran in.
std::mutex g_cursor_lock;
std::pair<size_t, uint64_t> g_cursor{0, UINT64_MAX};

// `object`'s title bytes changed with no event: counted, said once per
// creation chain.
void check_changed(const BufObject& object) {
    add(CHANGED, 1);
    static std::mutex said_lock;
    static std::vector<Chain> said;
    bool first = false;
    {
        std::lock_guard g(said_lock);
        first = std::find(said.begin(), said.end(), object.chain) == said.end();
        if (first) said.push_back(object.chain);
    }
    // Taken again: what it holds now is the next judge.
    bufobj_check_now(object);
    if (first)
        logf(Level::Warn, CHECK_TARGET,
             "buffer objects: an object's title bytes changed with no event of the title's (a write with no lock; said "
             "once per creation chain; counted) address={:#x} size={} bind={:#x} mem_flags={:#x} heap={} "
             "created_by={}",
             object.start, object.len, object.bind, object.mem_flags, heap_debug(object.heap),
             views_quoted(mirror::writers_chain_text(object.chain.data())));
}

}  // namespace

uint64_t bufobj_check_hash(std::span<const uint8_t> bytes) {
    vicious::pipeline::Hasher h;
    h.update(bytes.data(), bytes.size());
    std::array<uint8_t, 32> out = h.finish();
    uint64_t v = 0;
    for (size_t i = 0; i < 8; i++) v |= uint64_t(out[i]) << (8 * i);
    return v;
}

void bufobj_check_now(const BufObject& object) {
    uint64_t events = object.events.load(RELAXED);
    std::optional<uint64_t> sum = check_read(object);
    if (!sum) add(UNREADABLE, 1);
    std::lock_guard g(object.check_lock);
    object.check = std::pair{events, sum};
}

void bufobj_check_sent(const BufObject& object, std::span<const uint8_t> bytes) {
    uint64_t events = object.events.load(RELAXED);
    uint64_t h = bufobj_check_hash(bytes);
    std::lock_guard g(object.check_lock);
    object.check = std::pair{events, std::optional<uint64_t>(h)};
}

namespace {

// One sweep, if this frame has had none; false if it had one.
bool sweep_once() {
    uint64_t frame = mirror::frame_current();
    size_t from = 0;
    {
        std::lock_guard g(g_cursor_lock);
        if (g_cursor.second == frame) return false;
        g_cursor.second = frame;
        from = g_cursor.first;
    }
    // The ring members the GPU owns in the write-combined heap, by the same
    // rule.
    mirror::wcheap_check_sweep();
    std::vector<BufRef> due;
    size_t bytes = 0;
    size_t next = 0;
    {
        std::shared_lock g(g_objects_lock);
        bool stopped = false;
        auto visit = [&](std::map<size_t, BufRef>::const_iterator a, std::map<size_t, BufRef>::const_iterator b) {
            for (auto it = a; it != b && !stopped; ++it) {
                if (bytes >= PER_FRAME) {
                    next = it->first;
                    stopped = true;
                    break;
                }
                const BufObject& o = *it->second;
                if (!o.in_class() || o.lock_open()) continue;
                bytes += o.len;
                due.push_back(it->second);
            }
        };
        auto split = g_objects.lower_bound(from);
        visit(split, g_objects.end());
        visit(g_objects.begin(), split);
    }
    {
        std::lock_guard g(g_cursor_lock);
        g_cursor.first = next;
    }
    for (const BufRef& o : due) {
        uint64_t before = o->events.load(RELAXED);
        std::optional<std::pair<uint64_t, std::optional<uint64_t>>> kept;
        {
            std::lock_guard g(o->check_lock);
            kept = o->check;
        }
        if (!kept || !kept->second) continue;
        if (kept->first != before || o->lock_open()) continue;
        std::optional<uint64_t> now = check_read(*o);
        add(CHECKS, 1);
        // The lock state read again after hashing.
        if (o->events.load(RELAXED) != before || o->lock_open() || !o->in_class()) continue;
        if (now && *now != *kept->second) check_changed(*o);
    }
    return true;
}

// sweep_once, its time counted when it swept.
void sweep_timed() {
    const auto began = std::chrono::steady_clock::now();
    if (!sweep_once()) return;
    add(CHECK_SWEEPS, 1);
    add(CHECK_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() -
                                                                                   began)
                               .count()));
}

// VICIOUS_BUFOBJ_CHECK_THREAD (on unless 0): the sweep runs on a thread of its
// own, woken by the submissions instead of run by them, so the submit thread
// hashes nothing (the sweep hashes up to 16 MiB a frame, 25-55 ms of a
// frame's submissions when they ran it). What it reads and compares is the
// same either way: each object is held while hashed and its events and lock
// read again after; the title's threads write meanwhile in both cases.
bool check_thread_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_BUFOBJ_CHECK_THREAD") != "0";
        logf(Level::Info, TARGET,
             "buffer objects: the check's sweep on a thread of its own, the submissions only wake it "
             "(VICIOUS_BUFOBJ_CHECK_THREAD) on={}",
             v);
        return v;
    }();
    return on;
}

// The check's thread. Made at the first ask and never destroyed (as the heap
// pass's); at the run's exit it sweeps no more, and the exit waits for a
// sweep under way (up to a second), so none reads the objects' table while
// the exit takes things down.
class CheckThread {
public:
    static CheckThread& get() {
        static CheckThread* made = new CheckThread();
        return *made;
    }

    // Wakes the thread for this frame's sweep; false if it is not running
    // (the caller sweeps itself) or the run is ending (nobody sweeps).
    bool ask(bool& ending) {
        std::lock_guard g(lock_);
        ending = stop_;
        if (stop_ || !running_) return false;
        asked_ = true;
        work_.notify_one();
        return true;
    }

    // The run's exit: no more sweeps; one under way is waited for.
    void stop() {
        std::unique_lock g(lock_);
        stop_ = true;
        work_.notify_one();
        done_.wait_for(g, std::chrono::seconds(1), [&] { return !busy_; });
    }

private:
    CheckThread() {
        try {
            std::thread([this] { loop(); }).detach();
            running_ = true;
        } catch (const std::exception& e) {
            logf(Level::Warn, TARGET,
                 "buffer objects: the check's thread could not be started, the submissions sweep "
                 "(VICIOUS_BUFOBJ_CHECK_THREAD) error={}",
                 e.what());
        }
        if (running_) vicious_gpu_on_exit([] { CheckThread::get().stop(); });
    }

    void loop() {
        SetThreadDescription(GetCurrentThread(), L"vicious buffer check");
        for (;;) {
            {
                std::unique_lock g(lock_);
                work_.wait(g, [&] { return asked_ || stop_; });
                if (stop_) return;
                asked_ = false;
                busy_ = true;
            }
            // A sweep that throws is said; the next ask sweeps again.
            try {
                sweep_timed();
            } catch (const std::exception& e) {
                logf(Level::Error, TARGET, "buffer objects: the check's sweep on its thread failed error={}",
                     e.what());
            } catch (...) {
                logf(Level::Error, TARGET, "buffer objects: the check's sweep on its thread failed");
            }
            {
                std::lock_guard g(lock_);
                busy_ = false;
            }
            done_.notify_all();
        }
    }

    std::mutex lock_;
    std::condition_variable work_, done_;
    bool running_ = false, asked_ = false, busy_ = false, stop_ = false;
};

}  // namespace

void bufobj_check_frame() {
    if (check_thread_on()) {
        bool ending = false;
        if (CheckThread::get().ask(ending) || ending) return;
    }
    sweep_timed();
}

// ----- The report -----

void bufobj_report(double frames) {
    static std::mutex last_lock;
    static std::array<uint64_t, N> last{};
    std::array<uint64_t, N> ever{};
    for (size_t i = 0; i < N; i++) ever[i] = g_ever[i].load(RELAXED);
    std::array<uint64_t, N> d{};
    {
        std::lock_guard g(last_lock);
        for (size_t i = 0; i < N; i++) d[i] = ever[i] - last[i];
        last = ever;
    }
    auto per = [&](size_t i) { return double(d[i]) / frames; };
    auto mb = [&](size_t i) { return double(d[i]) / 1e6 / frames; };
    uint64_t alive = 0, alive_bytes = 0, left = 0, left_bytes = 0, used = 0;
    uint64_t borrowed = 0, borrowed_bytes = 0;
    {
        std::shared_lock g(g_objects_lock);
        for (const auto& [_, o] : g_objects) {
            if (o->in_class()) {
                alive += 1;
                alive_bytes += o->len;
                used += o->used.load(RELAXED) ? 1 : 0;
            } else {
                left += 1;
                left_bytes += o->len;
            }
        }
    }
    std::array<uint64_t, 2> copies = mirror::shadow_uploaded_copies();
    logf(Level::Debug, TARGET,
         "  buffer objects: now {} in the class ({:.1f} MB), {} of them used, {} copies holding {:.1f} MB of the "
         "card's memory (each on 64 KiB); {} registered that left the class ({:.1f} MB); per frame created in the "
         "write-combined heap {:.1f} ({:.2f} MB), in the coherent heap {:.1f} ({:.2f} MB); registered by the API's "
         "creation {:.1f}, at the creation's return {:.1f}; candidates left out: a GPU-write bind {:.1f}, the readback "
         "mark {:.1f}, memory elsewhere {:.1f}, readback objects (the GPU's) {:.1f}; released {:.1f}; since the start "
         "{} objects let go at a creation over them (release not seen; expected 0), {} other buffers registered over "
         "an object (expected 0)",
         alive, double(alive_bytes) / 1e6, used, copies[0], double(copies[1]) / 1e6, left, double(left_bytes) / 1e6,
         per(CREATED + size_t(BufHeap::WcHeap)), mb(CREATED_BYTES + size_t(BufHeap::WcHeap)),
         per(CREATED + size_t(BufHeap::Coherent)), mb(CREATED_BYTES + size_t(BufHeap::Coherent)), per(BY_API),
         per(AT_RETURN), per(LEFT_OUT + size_t(BufOut::GpuWrite)), per(LEFT_OUT + size_t(BufOut::Readback)),
         per(LEFT_OUT + size_t(BufOut::Elsewhere)), per(LEFT_OUT + size_t(BufOut::ReadbackObject)), per(RELEASED), ever[STALE],
         ever[OVERLAID]);
    {
        std::shared_lock g(g_objects_lock);
        for (const auto& [_, o] : g_objects) {
            if (!o->borrowed) continue;
            borrowed += 1;
            borrowed_bytes += o->len;
        }
    }
    std::string outs;
    for (size_t i = 0; i < BUF_OUTS; i++) {
        if (i) outs += ", ";
        outs += std::format("{} {:.2f} ({} since the start)", BUF_OUT_WORDS[i], per(BORROWED_OUT + i),
                            ever[BORROWED_OUT + i]);
    }
    logf(Level::Debug, TARGET,
         "  buffer objects on borrowed memory (a creation's memory field set by its caller, in the two heaps): now {} "
         "registered ({:.3f} MB); per frame in the class in the write-combined heap {:.2f} ({:.3f} MB), in the "
         "coherent heap {:.2f} ({:.3f} MB), since the start {}; left out: {}; released {:.2f} ({} since the start)",
         borrowed, double(borrowed_bytes) / 1e6, per(BORROWED_IN + size_t(BufHeap::WcHeap)),
         mb(BORROWED_IN_BYTES + size_t(BufHeap::WcHeap)), per(BORROWED_IN + size_t(BufHeap::Coherent)),
         mb(BORROWED_IN_BYTES + size_t(BufHeap::Coherent)), ever[BORROWED_IN] + ever[BORROWED_IN + 1], outs,
         per(BORROWED_RELEASED), ever[BORROWED_RELEASED]);
    logf(Level::Debug, TARGET,
         "  buffer objects per frame, uploads from title memory: first uses {:.1f} ({:.2f} MB), at a write lock's "
         "close {:.1f} ({:.2f} MB); closes before the first use (nothing sent) {:.1f}; write locks opened {:.1f}, "
         "closes with no lock seen open {:.1f}; uploads with no upload memory {:.1f}; upload arenas made {:.2f} "
         "({:.2f} MB), uploads with a buffer of their own {:.2f} ({:.2f} MB); since the start {} first uses, {} "
         "closes sent up; sent at the submission of a list that used the object under an open lock {:.1f} ({:.2f} "
         "MB)",
         per(FIRST_USES), mb(FIRST_BYTES), per(CLOSES), mb(CLOSE_BYTES), per(CLOSES_BEFORE_USE), per(LOCKS),
         per(CLOSES_UNSEEN), per(NO_UPLOAD), per(ARENAS), mb(ARENA_BYTES), per(OWN_UPLOADS), mb(OWN_UPLOAD_BYTES),
         ever[FIRST_USES], ever[CLOSES], per(AT_SUBMIT), mb(AT_SUBMIT_BYTES));
    std::string leaves;
    for (size_t i = 0; i < BUF_LEAVES; i++) {
        if (i) leaves += ", ";
        leaves += std::format("{} {:.2f} ({} since the start)", LEAVE_WORDS[i], per(LEFT + i), ever[LEFT + i]);
    }
    logf(Level::Debug, TARGET,
         "  buffer objects that left the class, per frame by reason (expected 0): {}; objects' copies in the "
         "by-address directory when a program that stores by address was recorded (not taken as a write) {:.1f} ({} "
         "since the start)",
         leaves, per(DIRECTORY), ever[DIRECTORY]);
    std::string misses;
    for (size_t i = 0; i < BUF_MISSES; i++) {
        if (i) misses += ", ";
        misses += std::format("{} {:.1f} ({} since the start)", MISS_WORDS[i], per(MISS + i), ever[MISS + i]);
    }
    std::string by;
    {
        std::vector<std::pair<std::pair<std::string_view, uint32_t>, std::array<uint64_t, BUF_MISSES>>> rows;
        {
            std::lock_guard g(g_missed_lock);
            rows = g_missed;
        }
        std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
            return a.second[0] + a.second[1] > b.second[0] + b.second[1];
        });
        for (size_t i = 0; i < rows.size() && i < 12; i++) {
            if (i) by += ", ";
            by += std::format("{}:{} {}/{}", rows[i].first.first, rows[i].first.second, rows[i].second[0],
                              rows[i].second[1]);
        }
    }
    logf(Level::Debug, TARGET,
         "  buffer objects, the miss count (asks in the two heaps that found no registered object) per frame: {}; by "
         "who asked since the start (crossing/unknown): {}",
         misses, by.empty() ? std::string("none") : by);
    seen_report();
    std::string objects;
    {
        std::vector<std::pair<size_t, OpenUse>> rows;
        {
            std::lock_guard g(g_open_uses_lock);
            rows.assign(g_open_uses.begin(), g_open_uses.end());
        }
        std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
            return std::pair(a.second.submitted, a.second.lists) > std::pair(b.second.submitted, b.second.lists);
        });
        for (size_t i = 0; i < rows.size() && i < 10; i++) {
            if (i) objects += "; ";
            const OpenUse& v = rows[i].second;
            objects += std::format("{:#x} {} bytes bind {:#x}: {} lists, {} submitted open, created by {}",
                                   rows[i].first, v.len, v.bind, v.lists, v.submitted,
                                   mirror::writers_chain_text(v.chain.data()));
        }
    }
    logf(Level::Debug, TARGET,
         "  buffer objects, the open-lock count: lists recorded using an object while a write lock on it was open, "
         "per frame {:.2f}, since the start {}; of them submitted with it still open since the start {} (their "
         "objects go up at that submission); by object: {}",
         per(USES_OPEN), ever[USES_OPEN], ever[SUBMITTED_OPEN], objects.empty() ? std::string("none") : objects);
    rings_report();
    logf(Level::Debug, TARGET,
         "  buffer objects checked per frame: {:.0f} objects hashed again ({:.1f} MB read for hashes in all) in "
         "{:.2f} sweeps of {:.1f} ms each, {}; since the start {} objects whose title bytes changed with no event "
         "(expected 0), {} hashes not taken (bytes not readable)",
         per(CHECKS), mb(CHECK_BYTES), per(CHECK_SWEEPS),
         d[CHECK_SWEEPS] ? double(d[CHECK_US]) / 1000.0 / double(d[CHECK_SWEEPS]) : 0.0,
         check_thread_on() ? "on their own thread (VICIOUS_BUFOBJ_CHECK_THREAD)" : "on the submit thread",
         ever[CHANGED], ever[UNREADABLE]);
}

#endif  // VICIOUS_DIAGNOSTICS

// ----- Text -----

std::string views_quoted(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 2);
    out += '"';
    for (char c : text) {
        unsigned char u = static_cast<unsigned char>(c);
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\0':
            out += "\\0";
            break;
        default:
            if (u < 0x20 || u == 0x7f)
                out += std::format("\\u{{{:x}}}", u);
            else
                out += c;
        }
    }
    out += '"';
    return out;
}

}  // namespace vicious::gpu::resource

// ----- The exports: the mirror's and the C names -----

using namespace vicious::gpu::resource;

namespace {

const BufObject* object_of(const void* object) { return static_cast<const BufObject*>(object); }

const void* object_out(BufRef object) { return object.take(); }

BufHeap heap_at(uint8_t heap) { return heap == 0 ? BufHeap::WcHeap : BufHeap::Coherent; }

BufOut out_at(uint8_t why) { return why <= 4 ? BufOut(why) : BufOut::ReadbackObject; }

#ifdef VICIOUS_DIAGNOSTICS
SeenVerdict verdict_at(uint32_t kind, uint64_t arg) {
    switch (kind) {
    case 0:
        return SeenVerdict::registered(heap_at(uint8_t(arg)));
    case 1:
        return SeenVerdict::out(out_at(uint8_t(arg)));
    case 2:
        return SeenVerdict::texture();
    default:
        return SeenVerdict::undecided();
    }
}

vicious_gpu_seen_desc seen_desc_c(const SeenDesc& d) {
    vicious_gpu_seen_desc c{};
    c.start = d.start;
    c.len = d.len;
    c.borrowed = d.borrowed ? 1 : 0;
    c.verdict_kind = d.verdict.kind;
    c.verdict_arg = d.verdict.kind <= 1 ? d.verdict.arg : 0;
    if (d.flags) {
        c.flags_read = 1;
        c.bind = std::get<0>(*d.flags);
        c.mem = std::get<1>(*d.flags);
        c.ring = std::get<2>(*d.flags) ? 1 : 0;
    }
    for (size_t i = 0; i < VIEWS_CHAIN_DEPTH; i++) c.chain[i] = d.chain[i];
    return c;
}

SeenDesc seen_desc_of(const vicious_gpu_seen_desc& c) {
    SeenDesc d;
    d.start = c.start;
    d.len = c.len;
    d.borrowed = c.borrowed != 0;
    d.verdict = verdict_at(c.verdict_kind, c.verdict_arg);
    if (c.flags_read != 0) d.flags = std::tuple<uint16_t, uint16_t, bool>{c.bind, c.mem, c.ring != 0};
    for (size_t i = 0; i < VIEWS_CHAIN_DEPTH; i++) d.chain[i] = c.chain[i];
    return d;
}
#endif

}  // namespace

extern "C" {

int32_t vicious_gpu_bufobj_any(void) { return bufobj_any() ? 1 : 0; }

const void* vicious_gpu_bufobj_at(size_t start) { return object_out(bufobj_at(start)); }

const void* vicious_gpu_bufobj_holding(size_t address) { return object_out(bufobj_holding(address)); }

const void* vicious_gpu_bufobj_new(size_t start, size_t len, uint16_t bind, uint16_t mem, uint8_t heap,
                                        bool by_api, bool borrowed) {
    return object_out(bufobj_new(start, len, bind, mem, heap_at(heap), by_api, borrowed));
}

const void* vicious_gpu_bufobj_released(size_t start) { return object_out(bufobj_released(start)); }

const void* vicious_gpu_bufobj_released_borrowed(size_t start) {
    return object_out(bufobj_released_borrowed(start));
}

void vicious_gpu_bufobj_clone(const void* object) { object_of(object)->retain(); }

void vicious_gpu_bufobj_release(const void* object) {
    if (object) object_of(object)->release();
}

int32_t vicious_gpu_bufobj_in_class(const void* object) { return object_of(object)->in_class() ? 1 : 0; }

int32_t vicious_gpu_bufobj_lock_open(const void* object) { return object_of(object)->lock_open() ? 1 : 0; }

size_t vicious_gpu_bufobj_start(const void* object) { return object_of(object)->start; }

size_t vicious_gpu_bufobj_len(const void* object) { return object_of(object)->len; }

// 1 with the heap in `value`; 0 with why it is left out.
int32_t vicious_gpu_bufobj_decide(uint16_t bind, uint16_t mem, size_t start, size_t len, uint8_t* value) {
    BufDecided d = bufobj_decide(bind, mem, start, len);
    *value = d.ok ? uint8_t(d.heap) : uint8_t(d.out);
    return d.ok ? 1 : 0;
}

void vicious_gpu_bufobj_left_out(uint8_t why) { bufobj_left_out(out_at(why)); }

void vicious_gpu_bufobj_borrowed_out(uint8_t why) { bufobj_borrowed_out(out_at(why)); }

// The stale objects each go to `stale` with a count of the receiver's.
void vicious_gpu_bufobj_created(const void* object, vicious_gpu_object_sink stale, void* ctx) {
    for (BufRef& gone : bufobj_created(BufRef(object_of(object), false))) stale(ctx, gone.take());
}

void vicious_gpu_bufobj_allocated_over(size_t start, size_t len, vicious_gpu_object_sink stale, void* ctx) {
    for (BufRef& gone : bufobj_allocated_over(start, len)) stale(ctx, gone.take());
}

int32_t vicious_gpu_bufobj_created_borrowed(const void* object) {
    return bufobj_created_borrowed(BufRef(object_of(object), false)) ? 1 : 0;
}

int32_t vicious_gpu_bufobj_meets(size_t start, size_t len) { return bufobj_meets(start, len) ? 1 : 0; }

void vicious_gpu_bufobj_leave(const void* object, uint8_t why) {
    BufLeave w = why == 1 ? BufLeave::ReadLock
                 : why == 2 ? BufLeave::ShaderWrites
                 : why == 3 ? BufLeave::CopyDest
                            : BufLeave::LayerWrite;
    object_of(object)->leave(w);
}

void vicious_gpu_bufobj_leave_shader_writes(const void* object) {
    object_of(object)->leave(BufLeave::ShaderWrites);
}

void vicious_gpu_bufobj_lock_opened(const void* object) { bufobj_lock_opened(*object_of(object)); }

int32_t vicious_gpu_bufobj_lock_closing(const void* object) {
    return bufobj_lock_closing(*object_of(object)) ? 1 : 0;
}

void vicious_gpu_bufobj_closed(const void* object, uint8_t how) {
    bufobj_closed(*object_of(object), how == 0 ? BufClosed::Sent : BufClosed::BeforeUse);
}

void vicious_gpu_bufobj_registered_over(size_t start, size_t len) { bufobj_registered_over(start, len); }

int32_t vicious_gpu_bufobj_counts_miss(size_t address) {
#ifdef VICIOUS_DIAGNOSTICS
    return bufobj_counts_miss(address) ? 1 : 0;
#else
    (void)address;
    return 0;
#endif
}

// `file` and `line`: where the C++ side asked (std::source_location).
void vicious_gpu_bufobj_missed(size_t address, size_t len, const uint8_t* file, size_t file_len, uint32_t line,
                                    uint32_t what) {
#ifdef VICIOUS_DIAGNOSTICS
    bufobj_missed(address, len, std::string_view(reinterpret_cast<const char*>(file), file_len), line,
                  what == 0 ? BufMiss::Crossing : BufMiss::Unknown);
#else
    (void)address, (void)len, (void)file, (void)file_len, (void)line, (void)what;
#endif
}

void vicious_gpu_bufobj_no_upload(void) { bufobj_no_upload(); }

void vicious_gpu_bufobj_sent(const void* object, uint32_t why, const uint8_t* bytes, size_t len) {
    bufobj_sent(*object_of(object), why == 0 ? BufSent::First : BufSent::Close,
                std::span<const uint8_t>(bytes, bytes ? len : 0));
}

void vicious_gpu_bufobj_first_use(const void* object) { object_of(object)->first_use(); }

void vicious_gpu_bufobj_upload_memory(int32_t arena, uint64_t bytes) { bufobj_upload_memory(arena != 0, bytes); }

void vicious_gpu_bufobj_directory_declared(void) { bufobj_directory_declared(); }

void vicious_gpu_bufobj_layer_writes(size_t at, size_t len) { bufobj_layer_writes(at, len); }

void vicious_gpu_bufobj_chain(const void* object, uint64_t* out) {
#ifdef VICIOUS_DIAGNOSTICS
    const Chain& chain = object_of(object)->chain;
    for (size_t i = 0; i < VIEWS_CHAIN_DEPTH; i++) out[i] = chain[i];
#else
    (void)object, (void)out;
#endif
}

void vicious_gpu_bufobj_rings_used(const void* object, uint64_t address, uint64_t asked, uint64_t len,
                                        uint32_t who) {
#ifdef VICIOUS_DIAGNOSTICS
    rings_used(*object_of(object), address, asked, len, vicious::gpu::mirror::who_words(vicious::gpu::mirror::Who(who)));
#else
    (void)object, (void)address, (void)asked, (void)len, (void)who;
#endif
}

void vicious_gpu_bufobj_seen(size_t start, size_t len, int32_t borrowed, uint32_t kind, uint64_t arg,
                                  const void* object) {
#ifdef VICIOUS_DIAGNOSTICS
    seen_seen(start, len, borrowed != 0, verdict_at(kind, arg), object ? object_of(object) : nullptr);
#else
    (void)start, (void)len, (void)borrowed, (void)kind, (void)arg, (void)object;
#endif
}

void vicious_gpu_bufobj_seen_gone(size_t memory, int32_t borrowed) {
#ifdef VICIOUS_DIAGNOSTICS
    seen_gone(memory, borrowed != 0);
#else
    (void)memory, (void)borrowed;
#endif
}

void vicious_gpu_bufobj_report(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    bufobj_report(frames);
#else
    (void)frames;
#endif
}

uint64_t vicious_gpu_bufobj_check_hash(const uint8_t* bytes, size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    return bufobj_check_hash(std::span<const uint8_t>(bytes, bytes ? len : 0));
#else
    (void)bytes, (void)len;
    return 0;
#endif
}

int32_t vicious_gpu_seen_holding(size_t start, vicious_gpu_seen_desc* out) {
#ifdef VICIOUS_DIAGNOSTICS
    std::optional<SeenDesc> d = seen_holding(start);
    if (!d) return 0;
    *out = seen_desc_c(*d);
    return 1;
#else
    (void)start, (void)out;
    return 0;
#endif
}

// How many creations meet [from, to).
size_t vicious_gpu_seen_meeting(size_t from, size_t to) {
#ifdef VICIOUS_DIAGNOSTICS
    return seen_meeting(from, to, 0).second;
#else
    (void)from, (void)to;
    return 0;
#endif
}

// The creation in words: whole, or by its kind only (kind_only).
void vicious_gpu_seen_words(const vicious_gpu_seen_desc* desc, int32_t kind_only, vicious_gpu_text_sink sink,
                                 void* ctx) {
#ifdef VICIOUS_DIAGNOSTICS
    SeenDesc d = seen_desc_of(*desc);
    std::string words = kind_only != 0 ? seen_kind_words(d) : seen_words(d);
    sink(ctx, reinterpret_cast<const uint8_t*>(words.data()), words.size());
#else
    (void)desc, (void)kind_only, (void)sink, (void)ctx;
#endif
}

// 1 if a buffer object holds `at`, with its state; its reason for having
// left the class (static text) or null.
int32_t vicious_gpu_object_state(size_t at, int32_t* in_class, int32_t* lock_open, const uint8_t** left,
                                      size_t* left_len) {
#ifdef VICIOUS_DIAGNOSTICS
    BufRef o = bufobj_holding(at);
    if (!o) return 0;
    std::string_view words = o->left_words();
    *in_class = o->in_class() ? 1 : 0;
    *lock_open = o->lock_open() ? 1 : 0;
    *left = words.empty() ? nullptr : reinterpret_cast<const uint8_t*>(words.data());
    *left_len = words.size();
    return 1;
#else
    (void)at, (void)in_class, (void)lock_open, (void)left, (void)left_len;
    return 0;
#endif
}

// 0 if the frame is known to lie outside the title's two rings' code.
int32_t vicious_gpu_rings_in_title(uint64_t frame) {
#ifdef VICIOUS_DIAGNOSTICS
    return rings_in_title(frame) != std::optional<bool>(false) ? 1 : 0;
#else
    (void)frame;
    return 1;
#endif
}

// ---- the C exports ----

void vicious_gpu_bufobj_destination(size_t at, size_t len) { bufobj_destination(at, len); }

void vicious_gpu_bufobj_used_open(const void* object) {
#ifdef VICIOUS_DIAGNOSTICS
    bufobj_used_open(*object_of(object));
#else
    (void)object;
#endif
}

void vicious_gpu_bufobj_rings_watch(const vicious_gpu_ring_watch* watch) {
#ifdef VICIOUS_DIAGNOSTICS
    RingWatch w;
    if (watch->has_tls) w.tls_index = watch->tls_index;
    w.flags_at = watch->flags_at;
    w.flags_mask = watch->flags_mask;
    w.live_counter = watch->live_counter;
    w.snapshot_counter = watch->snapshot_counter;
    rings_watch(w);
#else
    (void)watch;
#endif
}

void vicious_gpu_bufobj_rings_opened(size_t name, size_t ring, int32_t member, const size_t* members, uint8_t count,
                                     uint64_t counter) {
#ifdef VICIOUS_DIAGNOSTICS
    std::array<size_t, 3> m{members[0], members[1], members[2]};
    rings_opened(name, ring, member < 0 ? std::nullopt : std::optional<uint8_t>(uint8_t(member)), m, count, counter);
#else
    (void)name, (void)ring, (void)member, (void)members, (void)count, (void)counter;
#endif
}

}  // extern "C"
