// The title's write-combined heap: a buffer there is final from the end of a
// write of the title's to the next one. The mechanism is the final ranges'
// (finals, class WcHeap); this file holds what the title's calls
// say.
//
// What the title says. A buffer lies in the heap when its creator's cpu_kind
// (mem_flags & 3) is 0 or 1 and gbuf_create_resource (0x14006DC20) allocated
// its memory (xmem_alloc_gpu_memory 0x142474690 -> xmem_alloc_from_wc_heap;
// mem_flags bit 2 says so). Every CPU write to such a buffer the analysis
// found is inside a window that ends at tex_unlock (0x144E8ABE0): a
// gbuf_ring_lock_write (0x145121550) or a tex_lock (0x145121690) window, or
// the initial-data copy inside gbuf_create_resource. The unlock carries the
// whole locked range (the lock's pointer and size, the whole buffer); its
// written range is never set. A buffer's memory goes back to the heap through
// gbuf_release_parts (0x144FAFE10), which names it.
//
// What is done with it. The front end detours those functions (the game's
// hooks, per build). A write lock opened over the heap ends what is final
// there and is noted open (wcheap_locked); its unlock (wcheap_unlocking)
// makes the locked part of the buffer final with a new generation, if the
// lock was seen open, it was a write lock (mode 2) and this was its last
// opener. A creation with initial data makes the buffer final
// (wcheap_created); one without, and a release (wcheap_released), end what is
// final there. Only ranges in the heap's reservation (regions_in_wc_heap) are
// touched; ranges that never had an event are as before.
//
// Diagnostics builds count the events and classify the heap's refreshes in
// the frame lines (wcheap_report); VICIOUS_WCHEAP_FINAL_CHECK=1 checks that a
// final range's bytes do not change (finals).
//
// Buffers the GPU writes (with the hooks above). A buffer gbuf_create_resource
// allocates in the heap with the unordered-access bind (0x80) or a
// copy-destination bind (0x104, 0x108), that is not a readback ring (bit 2 of
// the GPU's kind, (mem_flags >> 3) & 2) and not a ring member (made inside
// gbuf_ring_fill 0x1424959D0, through which every buffer ring makes its
// members, whatever their bind), is the GPU's from its creation to its
// release, as the alias pool is (regions_take): its host copy is a buffer in
// the card's memory that nothing refreshes, snapshots, compares or writes
// back. So are the members with that bind of the rings made inside three
// functions (wcheap_taken_rings_making): the shallow-water simulation's two
// rings (sub_145D158A0), which no CPU code writes or locks after their
// creation; the ray-tracing scene objects' instance rings
// (gbuf_rtobj_create_instance_rings_q); and the rings of
// gbuf_ring_create_rw_uav3_q, ring 14AB1A5A8+0x10 and the per-view record
// writer's ring. The CPU writes the last three under the ring lock and
// unlocks before the work that reads them is recorded, shaders rewrite them
// in place and later shaders read them, and no CPU code reads them. The
// members of the rings made inside wcheap_object_rings_making's functions
// (the rec64 ring, gbuf_rec64_ring_create: bind 0x108, written whole by the
// CPU under the ring lock, only read by the GPU) are buffer objects of
// bufobj's class, their copy-destination bind notwithstanding. Every other
// ring member is not taken. A buffer is taken where the layer registers its
// resource, inside the title's creation (wcheap_creating at its entry,
// wcheap_registering from shadow_register), so no copy or view of it is made
// before. Its initial data, and the whole buffer at the close of each write
// lock on it (wcheap_unlocking), go up from title memory to the copy ahead of
// the next submission (shadow_owned_sends). Its release (wcheap_released)
// gives the range back and lets the copy go.
//
// The registry of the heap's buffers (bind, initial data, write locks, ring
// membership, creation chain) is kept in diagnostics builds (askwhy reads
// it). In diagnostics builds the taken ring members' title bytes are hashed at
// their creation and at each write lock's close and again each frame where no
// lock is open (the check): a difference is a CPU write with no event.
#include "gpu/mirror/shadow.h"

#include <map>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::wcheap";
constexpr auto RELAXED = std::memory_order_relaxed;

// bufobj's Heap, Out and Leave (by value).
constexpr uint8_t OUT_GPU_WRITE = 0;
constexpr uint8_t OUT_OVER = 3;
constexpr uint8_t OUT_API = 4;
constexpr uint8_t OUT_READBACK_OBJECT = 5;
constexpr uint8_t LEAVE_READ_LOCK = 1;
// bufobj's seen verdicts: registered (heap), out (why), a texture, undecided.
constexpr uint32_t VERDICT_REGISTERED = 0, VERDICT_OUT = 1, VERDICT_TEXTURE = 2, VERDICT_UNDECIDED = 3;
// finals' Class and Ended (by value).
constexpr uint8_t CLASS_WC_HEAP = 1;
constexpr uint8_t ENDED_LOCK_OPENED = 5;
constexpr uint8_t ENDED_BUFFER_RELEASED = 6;
constexpr uint8_t ENDED_ALLOCATED = 7;

// The class's rule of bufobj for a creation: in the class (ok, the heap) or
// left out (the why).
struct Decided {
    bool ok = false;
    uint8_t value = 0;
};

Decided decide(uint16_t bind, uint16_t mem_flags, size_t start, size_t len) {
    uint8_t value = 0;
    bool ok = vicious_gpu_bufobj_decide(bind, mem_flags, start, len, &value) != 0;
    return {ok, value};
}

ObjectRef new_object(size_t start, size_t len, uint16_t bind, uint16_t mem_flags, uint8_t heap, bool by_api,
                     bool borrowed) {
    return ObjectRef(vicious_gpu_bufobj_new(start, len, bind, mem_flags, heap, by_api, borrowed), true);
}

// What the title's creation of a buffer under way on this thread says
// (wcheap_creating), and what was taken inside it.
struct Creating {
    uint16_t bind = 0;
    uint16_t mem_flags = 0;
    // The creation allocates the memory (from the heap for cpu_kind 0/1).
    bool allocates = false;
    bool initial_data = false;
    // Inside gbuf_ring_fill: a ring member.
    bool ring = false;
    // Inside the creation of rings whose members are taken.
    bool taken_ring = false;
    // Inside the creation of rings whose members are buffer objects.
    bool object_ring = false;
    // The resource the layer registered inside it: start, bytes, and whether
    // it was taken.
    struct Reg {
        size_t start = 0, len = 0;
        bool taken = false;
    };
    std::optional<Reg> registered;
    // Taken as a readback object (readbacks.cpp).
    bool readback = false;
    // The class's rule for it (bufobj), once its memory is known.
    std::optional<Decided> decided;
};

thread_local std::optional<Creating> creating_;
// The buffer object of bufobj the layer registered inside the creation under
// way on this thread.
thread_local ObjectRef object_;
// gbuf_ring_fill calls open on this thread.
thread_local uint32_t ring_depth_ = 0;
// Calls open on this thread of the functions that make the rings whose
// members are taken.
thread_local uint32_t taken_ring_depth_ = 0;
// Calls open on this thread of the functions that make the rings whose
// members are buffer objects.
thread_local uint32_t object_ring_depth_ = 0;

void depth(uint32_t& d, bool entering) {
    if (entering) d++;
    else if (d > 0) d--;
}

// The bind flags the take is for: unordered access, or a copy destination.
bool take_bind(uint16_t bind) { return (bind & 0x80) != 0 || bind == 0x104 || bind == 0x108; }

// The bind the class's rule is asked with for the creation c: a member of a
// ring made inside the object rings' functions is asked without its
// copy-destination bit (0x100), which no GPU write of the title's uses on it.
uint16_t class_bind(const Creating& c) {
    return (c.object_ring && (c.bind & 0x80) == 0) ? uint16_t(c.bind & ~0x100) : c.bind;
}

// Why a candidate of the creation under way is not taken (diagnostics).
enum class Left : uint8_t {
    // A ring member of a ring whose members are not taken.
    Ring,
    // A readback ring.
    Readback,
    // Its range is the GPU's in part already.
    Overlap,
};
[[maybe_unused]] constexpr size_t LEFTS = 3;

// Why an unlock in the heap made nothing final (diagnostics).
enum class NotFinal : uint8_t {
    // No lock was seen open at its pointer (a lock that failed).
    NoLock,
    // Another lock on the range is still open.
    StillOpen,
    // Not a write lock (mode other than 2).
    NotWrite,
    // A texture.
    Texture,
    // Not memory the buffer owns from this heap, or the range lies outside
    // the buffer or the heap.
    NotOwned,
};
[[maybe_unused]] constexpr size_t NOT_FINALS = 5;

// What a byte of the heap a refresh asked about lies in (diagnostics), by
// the registry of the heap's buffers.
enum class Holder : uint8_t {
    // A ring member with a GPU-write bind (left to title memory: the taken
    // ones are never refreshed).
    GpuWriteRing = 0,
    // Another ring member.
    Ring = 1,
    // A buffer that is no ring member.
    Buffer = 2,
    // No buffer the creation hook saw.
    Nothing = 3,
};
[[maybe_unused]] constexpr size_t HOLDERS = 4;

// The frame counts (diagnostics).
namespace counts {
constexpr size_t LOCKS = 0;
constexpr size_t UNLOCK_FINAL = 1;
constexpr size_t UNLOCK_FINAL_BYTES = 2;
// By NotFinal.
constexpr size_t NOT_FINAL = 3;
constexpr size_t CREATE_FINAL = NOT_FINAL + NOT_FINALS;
constexpr size_t CREATE_FINAL_BYTES = CREATE_FINAL + 1;
constexpr size_t CREATE_PLAIN = CREATE_FINAL_BYTES + 1;
constexpr size_t RELEASES = CREATE_PLAIN + 1;
// Refreshes over the heap, and their bytes by class (five: final and held,
// final and not held, inside an open lock, ended by a write of ours, never
// had an event).
constexpr size_t REFRESHES = RELEASES + 1;
constexpr size_t REFRESH_BYTES = REFRESHES + 1;
// Refreshes all of whose bytes were final and held; with bytes inside an
// open lock; all of whose bytes never had an event.
constexpr size_t REFRESHES_HELD = REFRESH_BYTES + 5;
constexpr size_t REFRESHES_OPEN = REFRESHES_HELD + 1;
constexpr size_t REFRESHES_NEVER = REFRESHES_OPEN + 1;
// Taken buffers by class (unordered-access bind without initial data, with;
// copy-destination bind without, with): count, then bytes.
constexpr size_t TAKEN = REFRESHES_NEVER + 1;
constexpr size_t TAKEN_BYTES = TAKEN + 4;
// Candidates left to the CPU's side, by Left.
constexpr size_t LEFT = TAKEN_BYTES + 4;
// Takes given back: the creation failed.
constexpr size_t FAILED = LEFT + LEFTS;
// Candidates the layer registered no resource for.
constexpr size_t UNREGISTERED = FAILED + 1;
// Registrations of other buffers over a buffer being taken, let go; those of
// them with a host copy made.
constexpr size_t STALE_ENTRIES = UNREGISTERED + 1;
constexpr size_t STALE_COPIES = STALE_ENTRIES + 1;
// Write locks opened on taken buffers; closed, sending the buffer up (now, or
// when its copy is made); closed with no taken buffer registered (nothing
// sent).
constexpr size_t TAKEN_LOCKS = STALE_COPIES + 1;
constexpr size_t TAKEN_UNLOCKS = TAKEN_LOCKS + 1;
constexpr size_t TAKEN_UNLOCKS_LOST = TAKEN_UNLOCKS + 1;
// Taken buffers released.
constexpr size_t TAKEN_RELEASED = TAKEN_UNLOCKS_LOST + 1;
// The asked bytes of the refreshes (inside an open lock, ended by a write of
// ours, never had an event) by the buffer they lie in (Holder, HOLDERS x 3),
// and the refreshes with asked bytes in each.
constexpr size_t HOLDER_BYTES = TAKEN_RELEASED + 1;
constexpr size_t HOLDER_REFRESHES = HOLDER_BYTES + 3 * HOLDERS;
constexpr size_t N = HOLDER_REFRESHES + HOLDERS;

std::atomic<uint64_t> frame[N];

[[maybe_unused]] void add(size_t what, uint64_t n) { frame[what].fetch_add(n, RELAXED); }
}  // namespace counts

// Read locks on taken buffers since the start (must be 0).
std::atomic<uint64_t> read_locks_taken_{0};
// Ring members taken since the start, and their bytes (diagnostics).
[[maybe_unused]] std::atomic<uint64_t> taken_rings_{0};
[[maybe_unused]] std::atomic<uint64_t> taken_ring_bytes_{0};
// Creations over a taken buffer whose release was not seen, since the start
// (must be 0): wcheap_created gives the old one back.
std::atomic<uint64_t> stale_takes_{0};
// Whether the releases of buffers on borrowed memory are seen
// (wcheap_buffer_releasing): without them none is registered.
std::atomic<bool> borrowed_releases_{false};

// ---- the registry of the heap's buffers

// A buffer the creation hook saw in the heap (read by the diagnostics).
struct Buf {
    size_t len = 0;
    uint16_t bind = 0;
    bool initial_data = false;
    // Write locks opened on it.
    uint64_t write_locks = 0;
    // The GPU's from its creation.
    bool taken = false;
    // Of a taken buffer: write locks closed, each sending it up whole.
    uint64_t lock_uploads = 0;
    // Made inside gbuf_ring_fill: a ring member.
    bool ring = false;
#ifdef VICIOUS_DIAGNOSTICS
    uint64_t chain[WRITERS_DEPTH] = {};
    // The check's hash of a taken ring member's title bytes and the events
    // (write locks opened and closed) it was taken at; none inside when its
    // bytes could not be read.
    std::optional<std::pair<uint64_t, std::optional<uint64_t>>> check;
#endif
};

// By memory; they do not overlap.
std::mutex registry_lock_;
std::map<size_t, Buf> registry_;
// Whether any creation was seen.
std::atomic<bool> any_buffer_{false};

// Whether the registry is kept: in diagnostics builds. Nothing but the
// diagnostics reads it.
constexpr bool registry_on() {
#ifdef VICIOUS_DIAGNOSTICS
    return true;
#else
    return false;
#endif
}

// The buffers of map sharing a byte with [from, to), by memory.
template <class F>
void meeting(std::map<size_t, Buf>& map, size_t from, size_t to, F&& f) {
    auto it = map.lower_bound(from);
    if (it != map.begin()) {
        auto before = std::prev(it);
        if (before->first + before->second.len > from) f(before->first, before->second);
    }
    for (; it != map.end() && it->first < to; ++it) f(it->first, it->second);
}

// ---- the title's objects

// A buffer of the title's (wcheap_resource): a texture's mem_flags & 0x1F80
// (format << 7) is 0x980; tex_lock and tex_unlock dispatch on it.
bool texture(const vicious_gpu_wcheap_resource& r) { return (r.mem_flags & 0x1F80) == 0x980; }

// Memory gbuf_create_resource allocated (bit 2), from the write-combined heap
// (cpu_kind 0 or 1).
bool owned_here(const vicious_gpu_wcheap_resource& r) { return (r.mem_flags & 4) != 0 && (r.mem_flags & 3) <= 1; }

// Whether resource is a taken buffer (its range is the GPU's).
bool is_taken(const vicious_gpu_wcheap_resource& r) {
    return r.len > 0 && regions_touches_taken(r.memory, r.len) && regions_in_taken(r.memory, r.len);
}

// A write lock seen open, by its pointer.
struct Open {
    size_t end = 0;
    // Locks opened on the range and not yet unlocked.
    uint32_t openers = 0;
};

std::mutex open_lock_;
std::map<size_t, Open> open_;

// Diagnostics: the heap's final ranges a write of ours ended, by start: (end,
// the buffer's memory), until an event or a lock over them.
[[maybe_unused]] std::mutex ended_lock_;
[[maybe_unused]] std::map<size_t, std::pair<size_t, size_t>> ended_;

// Diagnostics: the bytes of [from, to) inside the ranges of map (by start,
// apart; end_of gives each one's end).
template <class V, class E>
size_t inside(const std::map<size_t, V>& map, size_t from, size_t to, E&& end_of) {
    size_t n = 0;
    auto it = map.lower_bound(to);
    while (it != map.begin()) {
        --it;
        size_t end = end_of(it->second);
        if (end <= from) break;
        n += std::min(end, to) - std::max(it->first, from);
    }
    return n;
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: notes of ended ranges sharing a byte with [from, to) are gone
// (an event or a lock there).
void forget_ended(size_t from, size_t to) {
    std::lock_guard g(ended_lock_);
    auto it = ended_.lower_bound(to);
    while (it != ended_.begin()) {
        auto at = std::prev(it);
        if (at->second.first <= from) break;
        it = ended_.erase(at);
    }
}

// Diagnostics: [from, to) split by what its bytes lie in.
std::vector<std::tuple<size_t, size_t, Holder>> holders(size_t from, size_t to) {
    std::lock_guard g(registry_lock_);
    std::vector<std::tuple<size_t, size_t, Holder>> out;
    size_t at = from;
    meeting(registry_, from, to, [&](size_t m, const Buf& b) {
        size_t x = std::max(m, from), y = std::min(m + b.len, to);
        if (at < x) out.emplace_back(at, x, Holder::Nothing);
        Holder h = b.ring ? (take_bind(b.bind) ? Holder::GpuWriteRing : Holder::Ring) : Holder::Buffer;
        out.emplace_back(x, y, h);
        at = y;
    });
    if (at < to) out.emplace_back(at, to, Holder::Nothing);
    return out;
}

// The final ranges meeting [from, to): sink(start, end, class, held bytes of
// held over the part inside [from, to), for the write-combined heap's).
template <class F>
void finals_meeting(const void* held, size_t from, size_t to, F&& f) {
    vicious_gpu_finals_meeting(
        held, from, to,
        [](void* ctx, size_t start, size_t end, uint8_t cls, size_t held_bytes) {
            (*static_cast<F*>(ctx))(start, end, cls, held_bytes);
        },
        &f);
}
#endif

// ---- the check (diagnostics)

#ifdef VICIOUS_DIAGNOSTICS
namespace check {

std::atomic<uint64_t> checks{0};
std::atomic<uint64_t> check_bytes{0};
std::atomic<uint64_t> changed_n{0};
std::atomic<uint64_t> unreadable{0};

// The hash of [memory, memory + len) of title memory now; none if a page of
// it cannot be read.
std::optional<uint64_t> read(size_t memory, size_t len) {
    std::vector<uint8_t> bytes(len);
    if (!read_title(reinterpret_cast<const uint8_t*>(memory), bytes.data(), len)) return std::nullopt;
    check_bytes.fetch_add(len, RELAXED);
    return vicious_gpu_bufobj_check_hash(bytes.data(), bytes.size());
}

// Whether a write lock open now shares a byte with [memory, memory + len).
bool locked(size_t memory, size_t len) {
    std::lock_guard g(open_lock_);
    return inside(open_, memory, memory + len, [](const Open& o) { return o.end; }) > 0;
}

// The taken ring member at memory holds the bytes of its last event: hashed
// now.
void now(size_t memory) {
    size_t len = 0;
    uint64_t events = 0;
    {
        std::lock_guard g(registry_lock_);
        auto it = registry_.find(memory);
        if (it == registry_.end() || !it->second.taken || !it->second.ring) return;
        len = it->second.len;
        events = it->second.write_locks + it->second.lock_uploads;
    }
    auto sum = read(memory, len);
    if (!sum) unreadable.fetch_add(1, RELAXED);
    std::lock_guard g(registry_lock_);
    if (auto it = registry_.find(memory); it != registry_.end()) it->second.check = std::make_pair(events, sum);
}

// The taken ring member at memory changed with no event: counted, said once
// per creation chain, and hashed again.
void changed(size_t memory) {
    changed_n.fetch_add(1, RELAXED);
    size_t len = 0;
    uint16_t bind = 0;
    std::array<uint64_t, WRITERS_DEPTH> chain{};
    {
        std::lock_guard g(registry_lock_);
        auto it = registry_.find(memory);
        if (it == registry_.end()) return;
        len = it->second.len;
        bind = it->second.bind;
        std::copy(std::begin(it->second.chain), std::end(it->second.chain), chain.begin());
    }
    now(memory);
    static std::mutex said_lock;
    static std::vector<std::array<uint64_t, WRITERS_DEPTH>> said;
    bool first = false;
    {
        std::lock_guard g(said_lock);
        first = std::find(said.begin(), said.end(), chain) == said.end();
        if (first) said.push_back(chain);
    }
    if (first)
        logf(Level::Warn, TARGET,
             "write-combined heap: a ring member the GPU owns changed in title memory with no event of the title's (a "
             "CPU write with no lock; said once per creation chain; counted) address={:#x} size={} bind={:#x} "
             "created_by={}",
             memory, len, bind, writers_chain_text(chain.data()));
}

// Once a frame (bufobj's check sweep): each taken ring member with no write
// lock open is hashed again and held against the hash of its last event. A
// lock or an event while hashing leaves it unjudged.
void sweep() {
    struct Todo {
        size_t memory, len;
        uint64_t events, kept;
    };
    std::vector<Todo> todo;
    {
        std::lock_guard g(registry_lock_);
        for (const auto& [m, b] : registry_)
            if (b.taken && b.ring && b.check && b.check->second) todo.push_back({m, b.len, b.check->first, *b.check->second});
    }
    for (const Todo& t : todo) {
        if (locked(t.memory, t.len)) continue;
        auto sum = read(t.memory, t.len);
        checks.fetch_add(1, RELAXED);
        bool same = false;
        {
            std::lock_guard g(registry_lock_);
            auto it = registry_.find(t.memory);
            same = it != registry_.end() && it->second.write_locks + it->second.lock_uploads == t.events;
        }
        if (!same || locked(t.memory, t.len)) continue;
        if (sum && *sum != t.kept) changed(t.memory);
    }
}

// The check's line (with the taken buffers' lines).
void report(double frames) {
    logf(Level::Debug, TARGET,
         "  write-combined heap, taken ring members checked per frame: {:.1f} hashed again ({:.2f} MB read for hashes "
         "in all); since the start {} whose title bytes changed with no event (expected 0), {} hashes not taken "
         "(bytes not readable)",
         double(checks.exchange(0, RELAXED)) / frames, double(check_bytes.exchange(0, RELAXED)) / 1e6 / frames,
         changed_n.load(RELAXED), unreadable.load(RELAXED));
}

}  // namespace check
#endif

// ---- object creations

// At the return of a creation that allocated resource's memory: the object of
// bufobj's class, if the creation made one, goes into its registry at the
// start its registration gave (registered now, with count x stride, if no
// resource of the API was), and objects still registered over its memory
// whose release was not seen are let go. Whether it is of the class and at
// the buffer's memory.
bool object_created(const vicious_gpu_wcheap_resource& resource) {
    if (!creating_) return false;
    Creating& c = *creating_;
    ObjectRef object = std::exchange(object_, ObjectRef());
    if (object) {
        if (object.start() != resource.memory) {
            static std::once_flag said;
            std::call_once(said, [&] {
                logf(Level::Warn, TARGET,
                     "buffer objects: the resource registered inside a creation is not at the buffer's memory (said "
                     "once) registered={:#x} memory={:#x}",
                     object.start(), resource.memory);
            });
        }
    } else if (!c.registered && resource.memory != 0 && resource.len > 0 && !texture(resource)) {
        Decided d = decide(class_bind(c), c.mem_flags, resource.memory, resource.len);
        c.decided = d;
        if (d.ok) {
            object = new_object(resource.memory, resource.len, c.bind, c.mem_flags, d.value, false, false);
            shadow_register_object(object);
        }
    }
#ifdef VICIOUS_DIAGNOSTICS
    // The creation, with what became of it.
    if (regions_in_wc_heap(resource.memory, 0) || regions_in_coherent(resource.memory, 0)) {
        uint32_t kind = VERDICT_UNDECIDED;
        uint64_t arg = 0;
        if (c.decided) {
            kind = c.decided->ok ? VERDICT_REGISTERED : VERDICT_OUT;
            arg = c.decided->value;
        } else if (texture(resource)) {
            kind = VERDICT_TEXTURE;
        }
        vicious_gpu_bufobj_seen(resource.memory, resource.len, 0, kind, arg, object.get());
    }
#endif
    std::vector<ObjectRef> stale;
    auto sink = [](void* ctx, const void* gone) {
        static_cast<std::vector<ObjectRef>*>(ctx)->emplace_back(gone, true);
    };
    if (object) vicious_gpu_bufobj_created(object.get(), sink, &stale);
    else vicious_gpu_bufobj_allocated_over(resource.memory, resource.len, sink, &stale);
    for (const ObjectRef& gone : stale) shadow_let_go_object(gone);
    return object && object.start() == resource.memory;
}

// At the return of a creation that allocated resource's memory (mem_flags bit
// 2: gbuf_create_resource sets it only when it allocates), in either heap:
// the take this creation made, if any (wcheap_registering), returned. Takes
// exist only in the write-combined heap (taken buffers, readback objects) and
// the coherent heap (readback objects), and the title allocates a buffer's
// memory only from memory no live buffer holds; so another take still
// standing over memory just allocated is one whose release was not seen: the
// title has handed its memory out again, and it is given back (counted; must
// not happen). A creation that did not allocate may lie over a take rightly
// (its memory is the caller's), and is left alone.
std::optional<size_t> stale_takes(const vicious_gpu_wcheap_resource& resource) {
    std::optional<size_t> mine;
    if (creating_ && creating_->registered && creating_->registered->taken) mine = creating_->registered->start;
    if (resource.memory == 0 || resource.len == 0 || (resource.mem_flags & 4) == 0) return mine;
    for (size_t start : regions_taken_meeting(resource.memory, resource.len)) {
        if (mine && start == *mine) continue;
        // A readback object's entry goes with its take, as at its release.
        readbacks_released(start);
        regions_untake(start);
        shadow_let_go_taken(start);
        if (stale_takes_.fetch_add(1, RELAXED) == 0)
            logf(Level::Warn, TARGET,
                 "a buffer was created over a buffer the GPU owns whose release was not seen: the old one is given back "
                 "(said once; counted) taken={:#x} memory={:#x} len={} bind={:#x}",
                 start, resource.memory, resource.len, resource.bind);
    }
    return mine;
}

// The buffer object of bufobj's class that lock is on: the object at the
// lock's resource's memory, else the one holding its pointer.
ObjectRef lock_object(const vicious_gpu_wcheap_lock& lock) {
    ObjectRef object;
    if (lock.has_resource) object = ObjectRef(vicious_gpu_bufobj_at(lock.resource.memory), true);
    if (!object) object = ObjectRef(vicious_gpu_bufobj_holding(lock.ptr), true);
    if (object && object.in_class()) return object;
    return ObjectRef();
}

// The buffer object a lock is on, in the class or out of it.
ObjectRef lock_object_any(const vicious_gpu_wcheap_lock& lock) {
    ObjectRef object;
    if (lock.has_resource) object = ObjectRef(vicious_gpu_bufobj_at(lock.resource.memory), true);
    if (!object) object = ObjectRef(vicious_gpu_bufobj_holding(lock.ptr), true);
    return object;
}

// The open write locks are kept even: a read lock's close takes none off, a
// close with no resource takes its own off, and an object that left the class
// with a write lock open has it closed. VICIOUS_WC_LOCK_BALANCE=0: as before.
bool lock_balance() {
    static const bool on = [] {
        const std::string v = env("VICIOUS_WC_LOCK_BALANCE");
        return v.empty() || v[0] != '0';
    }();
    return on;
}

#ifdef VICIOUS_DIAGNOSTICS
// The lines of the buffers the GPU writes.
void report_taken(double frames, const std::array<uint64_t, counts::N>& w) {
    using namespace counts;
    auto wper = [&](size_t i) { return double(w[i]) / frames; };
    auto wmb = [&](size_t i) { return double(w[i]) / 1e6 / frames; };
    uint64_t taken = 0, taken_bytes = 0;
    for (size_t i = 0; i < 4; i++) {
        taken += w[TAKEN + i];
        taken_bytes += w[TAKEN_BYTES + i];
    }
    // The uploads since the start; per frame against the last report.
    static std::mutex last_lock;
    static std::array<uint64_t, 5> last{};
    std::array<uint64_t, 5> ups = shadow_owned_uploads();
    std::array<uint64_t, 5> up{};
    {
        std::lock_guard g(last_lock);
        for (size_t i = 0; i < 5; i++) up[i] = ups[i] - last[i];
        last = ups;
    }
    auto [copies, copy_bytes] = shadow_taken_copies();
    auto [ranges, range_bytes] = regions_taken_now();
    size_t live_rings = 0;
    {
        std::lock_guard g(registry_lock_);
        for (const auto& [m, b] : registry_)
            if (b.taken && b.ring) live_rings++;
    }
    logf(Level::Debug, TARGET,
         "  write-combined heap, buffers the GPU writes per frame: taken {:.1f} ({:.2f} MB): unordered-access bind "
         "without initial data {:.1f} ({:.2f} MB), with {:.1f} ({:.2f} MB), copy-destination bind without {:.1f} "
         "({:.2f} MB), with {:.1f} ({:.2f} MB); left to title memory: ring members {:.1f}, readback rings {:.1f}, over "
         "a range the GPU owns already {:.1f}; takes given back (creation failed) {:.1f}; candidates with no resource "
         "registered {:.1f}; found at the take: other buffers' registrations over it {:.1f}, with a host copy made "
         "{:.1f}; uploads from title memory to the copies: first (initial data, or a write before the copy) {:.1f} "
         "({:.2f} MB), at a write lock's close {:.1f} ({:.2f} MB), with no upload buffer {:.1f}; write locks on taken "
         "buffers opened {:.1f}, closed {:.1f}, closed with no buffer registered {:.1f}; released {:.1f}; read locks "
         "on taken buffers since the start {} (expected 0); creations over a taken buffer whose release was not seen "
         "since the start {} (expected 0); now {} taken ranges ({:.1f} MB), {} copies holding {:.1f} MB of the card's "
         "memory (the first uploads, the taken ranges and the copies include the readback objects of both heaps); "
         "ring members of the rings whose members are taken (the shallow-water rings, the ray-tracing instance rings, "
         "ring 14AB1A5A8+0x10, the per-view record writer's ring, ring 1498FB580) taken since the start {} ({:.2f} "
         "MB), now {} live",
         double(taken) / frames, double(taken_bytes) / 1e6 / frames, wper(TAKEN), wmb(TAKEN_BYTES), wper(TAKEN + 1),
         wmb(TAKEN_BYTES + 1), wper(TAKEN + 2), wmb(TAKEN_BYTES + 2), wper(TAKEN + 3), wmb(TAKEN_BYTES + 3),
         wper(LEFT + size_t(Left::Ring)), wper(LEFT + size_t(Left::Readback)), wper(LEFT + size_t(Left::Overlap)),
         wper(FAILED), wper(UNREGISTERED), wper(STALE_ENTRIES), wper(STALE_COPIES), double(up[0]) / frames,
         double(up[1]) / 1e6 / frames, double(up[2]) / frames, double(up[3]) / 1e6 / frames, double(up[4]) / frames,
         wper(TAKEN_LOCKS), wper(TAKEN_UNLOCKS), wper(TAKEN_UNLOCKS_LOST), wper(TAKEN_RELEASED),
         read_locks_taken_.load(RELAXED), stale_takes_.load(RELAXED), ranges, double(range_bytes) / 1e6, copies,
         double(copy_bytes) / 1e6, taken_rings_.load(RELAXED), double(taken_ring_bytes_.load(RELAXED)) / 1e6,
         live_rings);
    check::report(frames);
    // The live taken buffers sent up most at write locks' close.
    struct Top {
        size_t memory, len;
        uint16_t bind;
        uint64_t n;
        std::string chain;
    };
    std::vector<Top> top;
    {
        std::lock_guard g(registry_lock_);
        for (const auto& [m, b] : registry_)
            if (b.taken && b.lock_uploads > 0) top.push_back({m, b.len, b.bind, b.lock_uploads, writers_chain_text(b.chain)});
    }
    if (!top.empty()) {
        std::sort(top.begin(), top.end(), [](const Top& a, const Top& b) { return a.n > b.n; });
        size_t total = top.size();
        if (top.size() > 10) top.resize(10);
        std::string rows;
        for (const Top& t : top) {
            if (!rows.empty()) rows += "; ";
            rows += std::format("{:#x} {} bytes bind {:#x}: {}, created by {}", t.memory, t.len, t.bind, t.n, t.chain);
        }
        logf(Level::Debug, TARGET,
             "  write-combined heap, taken buffers now live sent up whole at write locks' close since their creation "
             "({} buffers; the 10 most): {}",
             total, rows);
    }
}
#endif

}  // namespace

// ---- what the hooks say

// gbuf_ring_fill begins (entering) or ends on this thread: the buffers made
// between are ring members.
void wcheap_ring_filling(bool entering) { depth(ring_depth_, entering); }

// A function that makes rings whose members are taken (the shallow-water
// rings, the ray-tracing instance rings, the rings of
// gbuf_ring_create_rw_uav3_q) begins (entering) or ends on this thread: the
// ring members with a GPU-write bind made between are taken as the GPU's.
void wcheap_taken_rings_making(bool entering) { depth(taken_ring_depth_, entering); }

// A function that makes rings whose members are buffer objects of bufobj's
// class despite their copy-destination bind (the rec64 ring) begins
// (entering) or ends on this thread: the ring members made between are in
// the class if its other rules hold. The title's code gives no member of such
// a ring to a copy or an unordered view; were one to write it, the object
// leaves the class as any other does.
void wcheap_object_rings_making(bool entering) { depth(object_ring_depth_, entering); }

// gbuf_create_resource is about to run for a buffer with these bind flags and
// mem_flags; allocates: its init has no memory, so it allocates;
// initial_data: it copies initial data in.
void wcheap_creating(uint16_t bind, uint16_t mem_flags, bool allocates, bool initial_data) {
    bool ring = ring_depth_ > 0;
    Creating c;
    c.bind = bind;
    c.mem_flags = mem_flags;
    c.allocates = allocates;
    c.initial_data = initial_data;
    c.ring = ring;
    c.taken_ring = ring && taken_ring_depth_ > 0;
    c.object_ring = ring && object_ring_depth_ > 0;
    creating_ = c;
    object_ = ObjectRef();
}

#ifdef VICIOUS_DIAGNOSTICS
// The creation under way on this thread: bind flags, mem_flags, a ring
// member.
std::optional<std::tuple<uint16_t, uint16_t, bool>> wcheap_creation_under_way() {
    if (!creating_) return std::nullopt;
    return std::make_tuple(creating_->bind, creating_->mem_flags, creating_->ring);
}
#endif

// The layer registers a buffer resource over [start, start + len)
// (shadow_register): if it is the buffer the title is creating on this thread
// and the take's rule holds, the range is the GPU's from now on (taken, with
// whether it has initial data); else, with the class's rule of bufobj
// holding, it is that object's registration.
Registered wcheap_registering(size_t start, size_t len) {
    Registered out;
    if (!creating_) return out;
    Creating& c = *creating_;
    if (c.registered) return out;
    // A readback object (readbacks.cpp), in either heap: the readback mark and
    // a GPU-write bind, memory the creation allocated. The GPU's from now on;
    // title memory gets what the lists declare written, copied back behind
    // their submissions. Its title bytes go up once when its copy is made.
    if (c.allocates && (c.bind & 0x80) != 0 && ((c.mem_flags >> 3) & 2) != 0 && (c.mem_flags & 0x1F80) != 0x980 &&
        len > 0) {
        bool coherent = regions_in_coherent(start, len);
        if ((coherent || regions_in_wc_heap(start, len)) && regions_take(start, len)) {
            c.registered = Creating::Reg{start, len, true};
            c.readback = true;
            c.decided = Decided{false, OUT_READBACK_OBJECT};
            readbacks_created(start, len, coherent);
            out.kind = Registered::Taken;
            out.data = true;
            return out;
        }
    }
    bool candidate = c.allocates && take_bind(class_bind(c)) && (c.mem_flags & 3) <= 1 &&
                     (c.mem_flags & 0x1F80) != 0x980 && regions_in_wc_heap(start, len);
    std::optional<Left> left;
    if (candidate) {
        if (c.ring && !c.taken_ring) left = Left::Ring;
        else if (((c.mem_flags >> 3) & 2) != 0) left = Left::Readback;
        else if (!regions_take(start, len)) left = Left::Overlap;
    }
    bool taken = candidate && !left;
    c.registered = Creating::Reg{start, len, taken};
    // A buffer object of bufobj (the API's creation is its registration). A
    // taken buffer is left out of that class for its GPU-write bind.
    ObjectRef object;
    if (taken) {
        c.decided = Decided{false, OUT_GPU_WRITE};
    } else if (c.allocates && len > 0 && (c.mem_flags & 0x1F80) != 0x980) {
        Decided d = decide(class_bind(c), c.mem_flags, start, len);
        c.decided = d;
        if (d.ok) object = new_object(start, len, c.bind, c.mem_flags, d.value, true, false);
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (left) counts::add(counts::LEFT + size_t(*left), 1);
#endif
    if (object) {
        object_ = object;
        out.kind = Registered::Uploaded;
        out.object = std::move(object);
        return out;
    }
    if (taken) {
        out.kind = Registered::Taken;
        out.data = c.initial_data;
    }
    return out;
}

// gbuf_create_resource returned (ok: it succeeded) on this thread: a take
// inside a creation that failed is given back.
void wcheap_create_ended(bool ok) {
    // An object registered inside a creation that failed: its resource's
    // release takes its entry out.
    object_ = ObjectRef();
    std::optional<Creating> taken = std::exchange(creating_, std::nullopt);
    if (!taken) return;
    const Creating& c = *taken;
    if (ok && c.decided && !c.decided->ok) vicious_gpu_bufobj_left_out(c.decided->value);
    if (c.registered && c.registered->taken) {
        size_t start = c.registered->start;
        [[maybe_unused]] size_t len = c.registered->len;
        if (c.readback) {
            // Counted as readback objects, not as taken buffers.
            if (!ok) {
                readbacks_released(start);
                regions_untake(start);
                shadow_let_go_taken(start);
            }
        } else if (ok) {
#ifdef VICIOUS_DIAGNOSTICS
            size_t cls = size_t((c.bind & 0x80) == 0) * 2 + size_t(c.initial_data);
            counts::add(counts::TAKEN + cls, 1);
            counts::add(counts::TAKEN_BYTES + cls, len);
            if (c.ring) {
                taken_rings_.fetch_add(1, RELAXED);
                taken_ring_bytes_.fetch_add(len, RELAXED);
            }
#endif
        } else {
            regions_untake(start);
            shadow_let_go_taken(start);
#ifdef VICIOUS_DIAGNOSTICS
            counts::add(counts::FAILED, 1);
#endif
        }
    } else if (ok && !c.registered && c.allocates && take_bind(class_bind(c)) && (c.mem_flags & 3) <= 1) {
        // A candidate the layer registered no resource for.
#ifdef VICIOUS_DIAGNOSTICS
        counts::add(counts::UNREGISTERED, 1);
#endif
    }
}

// gbuf_create_resource returned true for resource without allocating: its
// memory is the caller's (the init's memory field). With the memory starting
// in one of the two heaps, it is a candidate of bufobj's class by the same
// rule as one that allocated (bufobj's decide: no GPU-write bind, no readback
// mark, all of it in one heap), and two more: no resource of the API was
// registered inside the creation (it stays a mirrored buffer, as before), and
// no registered buffer or object holds a byte of it (an alias over a live
// owner, whose events say when the bytes change; nothing is let go). In the
// class it is registered at the return with count x stride, and its release
// is seen at gbuf_release (wcheap_buffer_releasing).
void wcheap_created_borrowed(const vicious_gpu_wcheap_resource& resource) {
    if (!borrowed_releases_.load(RELAXED) || resource.memory == 0 || resource.len == 0 || texture(resource)) return;
    size_t start = resource.memory, len = resource.len;
    if (!regions_in_wc_heap(start, 0) && !regions_in_coherent(start, 0)) return;
    if (!creating_) return;
    const Creating c = *creating_;
    Decided decided;
    if (c.registered) {
        decided = Decided{false, OUT_API};
    } else {
        decided = decide(class_bind(c), c.mem_flags, start, len);
        if (decided.ok && (shadow_meets_registered(start, len) || vicious_gpu_bufobj_meets(start, len)))
            decided = Decided{false, OUT_OVER};
    }
    ObjectRef object;
    if (decided.ok) object = new_object(start, len, c.bind, c.mem_flags, decided.value, false, true);
    if (object) {
        if (vicious_gpu_bufobj_created_borrowed(object.get())) shadow_register_object(object);
        else decided = Decided{false, OUT_OVER};
    }
    if (!decided.ok) vicious_gpu_bufobj_borrowed_out(decided.value);
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_bufobj_seen(start, len, 1, decided.ok ? VERDICT_REGISTERED : VERDICT_OUT, decided.value,
                                 decided.ok ? object.get() : nullptr);
#endif
}

// The hook that tells wcheap_buffer_releasing is placed.
void wcheap_borrowed_releases_seen() { borrowed_releases_.store(true, RELAXED); }

// gbuf_release(buffer) is about to run for resource: if its memory is
// borrowed (the creation did not allocate it, so gbuf_release_parts is not
// told it), the object of bufobj on it, if any, goes.
void wcheap_buffer_releasing(const vicious_gpu_wcheap_resource& resource) {
    if (resource.memory == 0 || (resource.mem_flags & 4) != 0) return;
    if (ObjectRef object(vicious_gpu_bufobj_released_borrowed(resource.memory), true); object)
        shadow_let_go_object(object);
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_bufobj_seen_gone(resource.memory, 1);
#endif
}

// Another title buffer was still registered over a buffer being taken, and
// was let go (shadow_register); copy: it had a host copy.
void wcheap_stale_entry([[maybe_unused]] bool copy) {
#ifdef VICIOUS_DIAGNOSTICS
    counts::add(counts::STALE_ENTRIES, 1);
    counts::add(counts::STALE_COPIES, copy ? 1 : 0);
#endif
}

// tex_lock returned true for lock: a lock that may write (any mode but read)
// over the heap ends what is final there before the title has its pointer,
// and is noted open.
void wcheap_locked(const vicious_gpu_wcheap_lock& lock) {
    if (lock.ptr == 0 || lock.size == 0) return;
    // A readback object: a read lock finds the newest copy landed, counted by
    // what that is (readbacks.cpp).
    if (lock.has_resource)
        if (auto rb = readbacks_at(lock.resource.memory)) {
            readbacks_locked(*rb, lock.mode == 1);
            return;
        }
    // A buffer object of bufobj: a read lock takes it out of the class (the
    // CPU reads GPU output there); a write lock is noted open on it. Nothing
    // is final in it.
    if (ObjectRef object = lock_object(lock)) {
        if (lock.mode == 1) vicious_gpu_bufobj_leave(object.get(), LEAVE_READ_LOCK);
        else vicious_gpu_bufobj_lock_opened(object.get());
        return;
    }
    // A read lock on a buffer the GPU owns: the title reads GPU output there,
    // which title memory does not hold (must be 0).
    if (lock.mode == 1) {
        if (lock.has_resource && is_taken(lock.resource) && read_locks_taken_.fetch_add(1, RELAXED) == 0)
            logf(Level::Warn, TARGET,
                 "a read lock on a buffer the GPU owns: the title reads GPU output that title memory does not hold "
                 "(said once; counted) memory={:#x} len={} bind={:#x}",
                 lock.resource.memory, lock.resource.len, lock.resource.bind);
        return;
    }
    if (lock.ptr > SIZE_MAX - lock.size) return;
    size_t end = lock.ptr + lock.size;
    if (!regions_meets_wc_heap(lock.ptr, lock.size)) return;
    vicious_gpu_finals_end(lock.ptr, end, ENDED_LOCK_OPENED);
#ifdef VICIOUS_DIAGNOSTICS
    counts::add(counts::LOCKS, 1);
    forget_ended(lock.ptr, end);
#endif
    if (registry_on() && lock.has_resource) {
        std::lock_guard g(registry_lock_);
        if (auto it = registry_.find(lock.resource.memory); it != registry_.end()) {
            it->second.write_locks++;
#ifdef VICIOUS_DIAGNOSTICS
            if (it->second.taken) counts::add(counts::TAKEN_LOCKS, 1);
#endif
        }
    }
    std::lock_guard g(open_lock_);
    Open& entry = open_.try_emplace(lock.ptr, Open{end, 0}).first->second;
    entry.end = std::max(entry.end, end);
    entry.openers++;
}

// tex_unlock(lock) is about to run: the end of a write window. The locked
// part of the buffer becomes final with a new generation if nothing says
// otherwise (NotFinal).
void wcheap_unlocking(const vicious_gpu_wcheap_lock& lock) {
    if (lock.ptr == 0 || lock.size == 0) return;
    // A readback object: a CPU write found at the close goes up whole.
    if (lock.has_resource)
        if (auto rb = readbacks_at(lock.resource.memory)) {
            readbacks_closing(*rb);
            return;
        }
    // A read lock opens no entry (wcheap_locked): its close must not take one
    // off a write lock open at the same pointer.
    const bool balance = lock_balance();
    if (balance && lock.mode == 1) return;
    // A buffer object of bufobj: the whole object goes up from title memory,
    // whether the lock's opening was seen or not; before its first use nothing
    // does.
    if (lock.mode != 1) {
        if (ObjectRef object = lock_object(lock)) {
            vicious_gpu_bufobj_lock_closing(object.get());
            bool sent = shadow_object_written(object);
            vicious_gpu_bufobj_closed(object.get(), sent ? 0 : 1);
            return;
        }
        // One that left the class while this write lock was open: the lock is
        // closed on it, so it is not seen open from then on.
        if (balance)
            if (ObjectRef left = lock_object_any(lock); left && left.lock_open()) {
                vicious_gpu_bufobj_lock_closing(left.get());
                return;
            }
    }
    if (!balance && !lock.has_resource) return;
    if (!regions_meets_wc_heap(lock.ptr, lock.size)) return;
    // (taken off before the resource is asked for: wcheap_locked notes a lock
    // open with no resource too)
    std::optional<bool> seen;
    {
        std::lock_guard g(open_lock_);
        if (auto it = open_.find(lock.ptr); it != open_.end()) {
            it->second.openers--;
            bool last = it->second.openers == 0;
            if (last) open_.erase(it);
            seen = last;
        }
    }
    if (!lock.has_resource) return;
    const vicious_gpu_wcheap_resource& resource = lock.resource;
    // A taken buffer: no final range; the whole buffer goes up from title
    // memory to its copy ahead of the next submission.
    if (seen && lock.mode != 1 && is_taken(resource)) {
        [[maybe_unused]] auto now = shadow_taken_written(resource.memory);
        if (registry_on()) {
            std::lock_guard g(registry_lock_);
            if (auto it = registry_.find(resource.memory); it != registry_.end()) it->second.lock_uploads++;
        }
#ifdef VICIOUS_DIAGNOSTICS
        // The member's bytes as the close leaves them.
        check::now(resource.memory);
        counts::add(now ? counts::TAKEN_UNLOCKS : counts::TAKEN_UNLOCKS_LOST, 1);
#endif
        return;
    }
    size_t start = std::max(lock.ptr, resource.memory);
    size_t lock_end = lock.ptr > SIZE_MAX - lock.size ? SIZE_MAX : lock.ptr + lock.size;
    size_t res_end = resource.memory > SIZE_MAX - resource.len ? SIZE_MAX : resource.memory + resource.len;
    size_t end = std::min(lock_end, res_end);
    std::optional<NotFinal> why;
    if (!seen) why = NotFinal::NoLock;
    else if (!*seen) why = NotFinal::StillOpen;
    else if (lock.mode != 2) why = NotFinal::NotWrite;
    else if (texture(resource)) why = NotFinal::Texture;
    else if (!owned_here(resource) || start >= end || !regions_in_wc_heap(start, end - start)) why = NotFinal::NotOwned;
    if (why) {
#ifdef VICIOUS_DIAGNOSTICS
        counts::add(counts::NOT_FINAL + size_t(*why), 1);
#endif
        return;
    }
    static constexpr std::string_view WHAT = "an unlock";
    vicious_gpu_finals_make(CLASS_WC_HEAP, start, end, resource.memory, reinterpret_cast<const uint8_t*>(WHAT.data()),
                                 WHAT.size());
#ifdef VICIOUS_DIAGNOSTICS
    counts::add(counts::UNLOCK_FINAL, 1);
    counts::add(counts::UNLOCK_FINAL_BYTES, end - start);
    forget_ended(start, end);
#endif
}

// gbuf_create_resource returned true for resource, having allocated its
// memory; initial_data: it copied initial data in. With it the buffer is
// final with a new generation; without, what is final there ends (a fresh
// allocation: a final range there was another buffer's, which
// wcheap_released should have ended).
void wcheap_created(const vicious_gpu_wcheap_resource& resource, bool initial_data) {
    // A buffer object of bufobj: no final range is made for it.
    bool uploaded = object_created(resource);
    std::optional<size_t> mine = stale_takes(resource);
    if (resource.memory == 0 || resource.len == 0 || !owned_here(resource)) return;
    if (resource.memory > SIZE_MAX - resource.len) return;
    size_t end = resource.memory + resource.len;
    if (!regions_in_wc_heap(resource.memory, resource.len)) return;
#ifdef VICIOUS_DIAGNOSTICS
    forget_ended(resource.memory, end);
#endif
    bool taken = mine && regions_in_taken(resource.memory, resource.len);
    bool ring = creating_ && creating_->ring;
    if (registry_on()) {
        std::lock_guard g(registry_lock_);
        std::vector<size_t> gone;
        meeting(registry_, resource.memory, end, [&](size_t m, const Buf&) { gone.push_back(m); });
        for (size_t m : gone) registry_.erase(m);
        Buf b;
        b.len = resource.len;
        b.bind = resource.bind;
        b.initial_data = initial_data;
        b.taken = taken;
        b.ring = ring;
#ifdef VICIOUS_DIAGNOSTICS
        writers_title_chain(b.chain, 16);
#endif
        registry_[resource.memory] = std::move(b);
        any_buffer_.store(true, RELAXED);
    }
#ifdef VICIOUS_DIAGNOSTICS
    // A taken ring member's bytes as its creation leaves them.
    if (taken && ring) check::now(resource.memory);
#endif
    // A taken buffer and a buffer object have no final range: nothing
    // refreshes their copies.
    if (taken || uploaded) {
        vicious_gpu_finals_end(resource.memory, end, ENDED_ALLOCATED);
        return;
    }
    if (initial_data) {
        static constexpr std::string_view WHAT = "a creation with initial data";
        vicious_gpu_finals_make(CLASS_WC_HEAP, resource.memory, end, resource.memory,
                                     reinterpret_cast<const uint8_t*>(WHAT.data()), WHAT.size());
#ifdef VICIOUS_DIAGNOSTICS
        counts::add(counts::CREATE_FINAL, 1);
        counts::add(counts::CREATE_FINAL_BYTES, resource.len);
#endif
    } else {
        vicious_gpu_finals_end(resource.memory, end, ENDED_ALLOCATED);
#ifdef VICIOUS_DIAGNOSTICS
        counts::add(counts::CREATE_PLAIN, 1);
#endif
    }
}

// gbuf_release_parts is about to give the buffer memory at memory (cpu_kind
// cpu_kind) back to its heap: the buffer's final ranges end.
void wcheap_released(size_t memory, uint8_t cpu_kind) {
    if (memory == 0) return;
    // A buffer object of bufobj (either heap, in the class or not): its entry
    // goes, however it was registered.
    if (ObjectRef object(vicious_gpu_bufobj_released(memory), true); object) shadow_let_go_object(object);
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_bufobj_seen_gone(memory, 0);
#endif
    // A readback object (either heap): no longer the GPU's.
    if (readbacks_released(memory)) {
        regions_untake(memory);
        shadow_let_go_taken(memory);
        if (registry_on()) {
            std::lock_guard g(registry_lock_);
            registry_.erase(memory);
        }
        return;
    }
    if (cpu_kind > 1) return;
    if (regions_untake(memory)) {
        shadow_let_go_taken(memory);
#ifdef VICIOUS_DIAGNOSTICS
        counts::add(counts::TAKEN_RELEASED, 1);
#endif
    }
    if (registry_on()) {
        std::lock_guard g(registry_lock_);
        registry_.erase(memory);
    }
#ifdef VICIOUS_DIAGNOSTICS
    counts::add(counts::RELEASES, 1);
    {
        std::lock_guard g(ended_lock_);
        for (auto it = ended_.lower_bound(memory); it != ended_.end() && it->second.second == memory;)
            it = ended_.erase(it);
    }
#endif
    vicious_gpu_finals_end_origin(CLASS_WC_HEAP, memory, ENDED_BUFFER_RELEASED);
}

// ---- the diagnostics' questions

#ifdef VICIOUS_DIAGNOSTICS
// Whether the creation hook saw any buffer.
bool wcheap_any_buffer() { return any_buffer_.load(RELAXED); }

// A write of ours ended the final range [start, end) of the buffer at origin
// (finals).
void wcheap_ended_by_us(size_t start, size_t end, size_t origin) {
    std::lock_guard g(ended_lock_);
    ended_[start] = {end, origin};
}

// Per piece of pieces (in order, apart, in the heap), its bytes in final
// ranges of the heap, inside an open lock, and ended by a write of ours since
// their event. Each lock is taken once for all of them.
std::vector<std::array<size_t, 3>> wcheap_states(const std::pair<size_t, size_t>* pieces, size_t n) {
    std::vector<std::array<size_t, 3>> out;
    if (n == 0) return out;
    size_t from = pieces[0].first, to = pieces[n - 1].second;
    std::map<size_t, size_t> finals;
    finals_meeting(nullptr, from, to, [&](size_t start, size_t end, uint8_t cls, size_t) {
        if (cls == CLASS_WC_HEAP) finals[start] = end;
    });
    std::lock_guard go(open_lock_);
    std::lock_guard ge(ended_lock_);
    out.reserve(n);
    for (size_t i = 0; i < n; i++) {
        auto [a, b] = pieces[i];
        out.push_back({inside(finals, a, b, [](size_t e) { return e; }),
                       inside(open_, a, b, [](const Open& o) { return o.end; }),
                       inside(ended_, a, b, [](const std::pair<size_t, size_t>& v) { return v.first; })});
    }
    return out;
}

// A refresh of a host copy over gaps (where no shader writes, in order): its
// bytes in the heap are counted by class (final and held by the copy, final
// and not held, inside an open lock, ended by a write of ours since their
// event, never had an event).
void wcheap_refresh(const HeldRef& held, const std::vector<Range>& gaps) {
    using namespace counts;
    std::array<size_t, 5> bytes{};
    std::array<std::array<size_t, 3>, HOLDERS> by_holder{};
    bool met = false;
    for (auto [from, to] : gaps) {
        for (auto [a, b] : regions_wc_heap_parts(from, to)) {
            met = true;
            size_t at = a;
            std::vector<Range> plain;
            finals_meeting(held.get(), a, b, [&](size_t start, size_t end, uint8_t cls, size_t held_bytes) {
                size_t x = std::max(start, a), y = std::min(end, b);
                if (at < x) plain.emplace_back(at, x);
                if (cls == CLASS_WC_HEAP) {
                    bytes[0] += held_bytes;
                    bytes[1] += (y - x) - held_bytes;
                } else {
                    plain.emplace_back(x, y);
                }
                at = y;
            });
            if (at < b) plain.emplace_back(at, b);
            std::vector<std::tuple<size_t, size_t, Holder>> parts;
            for (auto [x, y] : plain)
                for (auto& p : holders(x, y)) parts.push_back(p);
            std::lock_guard go(open_lock_);
            std::lock_guard ge(ended_lock_);
            for (auto [x, y, holder] : parts) {
                size_t o = inside(open_, x, y, [](const Open& v) { return v.end; });
                size_t e = inside(ended_, x, y, [](const std::pair<size_t, size_t>& v) { return v.first; });
                size_t len = y - x;
                size_t nn = len > o + e ? len - (o + e) : 0;
                bytes[2] += o;
                bytes[3] += e;
                bytes[4] += nn;
                by_holder[size_t(holder)][0] += o;
                by_holder[size_t(holder)][1] += e;
                by_holder[size_t(holder)][2] += nn;
            }
        }
    }
    if (!met) return;
    add(REFRESHES, 1);
    for (size_t i = 0; i < 5; i++) add(REFRESH_BYTES + i, bytes[i]);
    size_t total = bytes[0] + bytes[1] + bytes[2] + bytes[3] + bytes[4];
    if (total > 0 && bytes[0] == total) add(REFRESHES_HELD, 1);
    if (bytes[2] > 0) add(REFRESHES_OPEN, 1);
    if (total > 0 && bytes[4] == total) add(REFRESHES_NEVER, 1);
    for (size_t h = 0; h < HOLDERS; h++) {
        bool any = false;
        for (size_t i = 0; i < 3; i++) {
            add(HOLDER_BYTES + 3 * h + i, by_holder[h][i]);
            any = any || by_holder[h][i] > 0;
        }
        if (any) add(HOLDER_REFRESHES + h, 1);
    }
}

// The registry's buffers sharing a byte with [from, to), by memory.
std::vector<vicious_gpu_wcheap_buf> wcheap_meeting(size_t from, size_t to) {
    std::vector<vicious_gpu_wcheap_buf> out;
    std::lock_guard g(registry_lock_);
    meeting(registry_, from, to, [&](size_t m, const Buf& b) {
        vicious_gpu_wcheap_buf d{};
        d.memory = m;
        d.len = b.len;
        d.bind = b.bind;
        d.initial_data = b.initial_data;
        d.write_locks = b.write_locks;
        d.taken = b.taken;
        d.lock_uploads = b.lock_uploads;
        d.ring = b.ring;
        std::copy(std::begin(b.chain), std::end(b.chain), d.chain);
        out.push_back(d);
    });
    return out;
}

void wcheap_check_sweep() { check::sweep(); }

// The frame lines (finals' report).
void wcheap_report(double frames) {
    vicious_gpu_finals_figures c{};
    vicious_gpu_finals_class_figures(CLASS_WC_HEAP, &c);
    std::array<uint64_t, counts::N> w{};
    for (size_t i = 0; i < counts::N; i++) w[i] = counts::frame[i].exchange(0, RELAXED);
    auto wper = [&](size_t i) { return double(w[i]) / frames; };
    auto wmb = [&](size_t i) { return double(w[i]) / 1e6 / frames; };
    auto per = [&](uint64_t v) { return double(v) / frames; };
    auto mb = [&](uint64_t v) { return double(v) / 1e6 / frames; };
    size_t open = 0;
    {
        std::lock_guard g(open_lock_);
        open = open_.size();
    }
    using namespace counts;
    logf(Level::Debug, TARGET,
         "  write-combined heap: now {} final ranges, {:.1f} MB, {} write locks open; per frame made final: by an "
         "unlock {:.1f} ({:.2f} MB), by a creation with initial data {:.1f} ({:.2f} MB); {:.1f} write locks opened; "
         "unlocks made nothing final: no lock seen {:.1f}, another lock still open {:.1f}, not a write lock {:.1f}, a "
         "texture {:.1f}, not a buffer owned in the heap {:.1f}; {:.1f} creations without initial data, {:.1f} "
         "releases",
         c.now, double(c.now_bytes) / 1e6, open, wper(UNLOCK_FINAL), wmb(UNLOCK_FINAL_BYTES), wper(CREATE_FINAL),
         wmb(CREATE_FINAL_BYTES), wper(LOCKS), wper(NOT_FINAL + size_t(NotFinal::NoLock)),
         wper(NOT_FINAL + size_t(NotFinal::StillOpen)), wper(NOT_FINAL + size_t(NotFinal::NotWrite)),
         wper(NOT_FINAL + size_t(NotFinal::Texture)), wper(NOT_FINAL + size_t(NotFinal::NotOwned)), wper(CREATE_PLAIN),
         wper(RELEASES));
    logf(Level::Debug, TARGET,
         "  write-combined heap per frame, final ranges ended by: an event over them {:.1f}, a write lock opened "
         "{:.1f}, the buffer's release {:.1f}, a fresh allocation over them {:.2f} (expected 0), a copy-back of shader "
         "writes {:.2f}, another write of ours {:.2f}; {:.2f} remaps of the runtime's over final ranges (nothing "
         "ended); since the start {} ranges ended by copy-backs (final ranges the GPU wrote)",
         per(c.ended[0]), per(c.ended[ENDED_LOCK_OPENED]), per(c.ended[ENDED_BUFFER_RELEASED]),
         per(c.ended[ENDED_ALLOCATED]), per(c.ended[3]), per(c.ended[4]), per(c.remaps), c.ever_copied_back);
    logf(Level::Debug, TARGET,
         "  write-combined heap per frame, refreshes of host copies over it: {:.0f}, their bytes (where no shader "
         "writes) by class: final and held, passed over {:.2f} MB; final, copied once {:.2f} MB; inside an open lock "
         "{:.2f} MB; ended by a write of ours since their event {:.2f} MB; never had an event {:.2f} MB; refreshes all "
         "final and held {:.0f}, with bytes inside an open lock {:.0f}, all never had an event {:.0f}; not asked and "
         "not copied because final: buffer refreshes {:.0f} pieces {:.2f} MB ({:.0f} refreshes with nothing else to "
         "do), root views by size {:.0f} pieces {:.2f} MB; copied once: buffer refreshes {:.0f} ({:.2f} MB), root "
         "views by size {:.0f} ({:.2f} MB); read from title memory inside final ranges: buffer refreshes and root "
         "views by size {:.2f} MB, once per generation {:.2f} MB, by the check {:.2f} MB",
         wper(REFRESHES), wmb(REFRESH_BYTES), wmb(REFRESH_BYTES + 1), wmb(REFRESH_BYTES + 2), wmb(REFRESH_BYTES + 3),
         wmb(REFRESH_BYTES + 4), wper(REFRESHES_HELD), wper(REFRESHES_OPEN), wper(REFRESHES_NEVER), per(c.skips[0]),
         mb(c.skip_bytes[0]), per(c.skipped_whole[0]), per(c.skips[1]), mb(c.skip_bytes[1]), per(c.uploads[0]),
         mb(c.upload_bytes[0]), per(c.uploads[1]), mb(c.upload_bytes[1]),
         mb(c.read_inside[1]) + mb(c.read_inside[2]), mb(c.read_inside[3]), mb(c.read_inside[4]));
    auto holder = [&](Holder h) {
        size_t at = HOLDER_BYTES + 3 * size_t(h);
        return std::format("{:.0f} refreshes, {:.2f} / {:.2f} / {:.2f} MB", wper(HOLDER_REFRESHES + size_t(h)), wmb(at),
                           wmb(at + 1), wmb(at + 2));
    };
    logf(Level::Debug, TARGET,
         "  write-combined heap per frame, the bytes those refreshes asked about (inside an open lock / ended by a "
         "write of ours since their event / never had an event) by what they lie in: ring members with a GPU-write "
         "bind left to title memory {}; other ring members {}; buffers that are no ring member {}; no buffer the "
         "creation hook saw {}",
         holder(Holder::GpuWriteRing), holder(Holder::Ring), holder(Holder::Buffer), holder(Holder::Nothing));
    if (c.check_on)
        logf(Level::Debug, TARGET,
             "  write-combined heap checked (VICIOUS_WCHEAP_FINAL_CHECK) per frame: {:.0f} ranges checksummed again "
             "({:.1f} MB read for checksums in all); since the start {} ranges whose title bytes changed while final "
             "with no lock open (expected 0), {} whose bytes could not be read at their first copy (not checked)",
             per(c.checks), mb(c.check_bytes), c.ever_changed, c.ever_unreadable);
    report_taken(frames, w);
    vicious_gpu_bufobj_report(frames);
}
#endif

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// The game's hooks.
void vicious_gpu_wcheap_ring_filling(int32_t entering) { wcheap_ring_filling(entering != 0); }
void vicious_gpu_wcheap_taken_rings_making(int32_t entering) { wcheap_taken_rings_making(entering != 0); }
void vicious_gpu_wcheap_object_rings_making(int32_t entering) { wcheap_object_rings_making(entering != 0); }
void vicious_gpu_wcheap_creating(uint16_t bind, uint16_t mem_flags, int32_t allocates, int32_t initial_data) {
    wcheap_creating(bind, mem_flags, allocates != 0, initial_data != 0);
}
void vicious_gpu_wcheap_create_ended(int32_t ok) { wcheap_create_ended(ok != 0); }
void vicious_gpu_wcheap_created_borrowed(const vicious_gpu_wcheap_resource* r) { wcheap_created_borrowed(*r); }
void vicious_gpu_wcheap_borrowed_releases_seen(void) { wcheap_borrowed_releases_seen(); }
void vicious_gpu_wcheap_buffer_releasing(const vicious_gpu_wcheap_resource* r) { wcheap_buffer_releasing(*r); }
void vicious_gpu_wcheap_locked(const vicious_gpu_wcheap_lock* lock) { wcheap_locked(*lock); }
void vicious_gpu_wcheap_unlocking(const vicious_gpu_wcheap_lock* lock) { wcheap_unlocking(*lock); }
void vicious_gpu_wcheap_created(const vicious_gpu_wcheap_resource* r, int32_t initial_data) {
    wcheap_created(*r, initial_data != 0);
}
void vicious_gpu_wcheap_released(size_t memory, uint8_t cpu_kind) { wcheap_released(memory, cpu_kind); }

#ifdef VICIOUS_DIAGNOSTICS

// finals': a write of ours ended a final range; the frame lines.
void vicious_gpu_wcheap_ended_by_us(size_t start, size_t end, size_t origin) { wcheap_ended_by_us(start, end, origin); }
void vicious_gpu_wcheap_report(double frames) { wcheap_report(frames); }
#endif

}  // extern "C"
