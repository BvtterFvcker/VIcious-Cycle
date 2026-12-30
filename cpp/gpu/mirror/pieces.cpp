// Buffers of streamed memory on the card: pieces of the layer's own buffers,
// named by addresses of the layer's.
//
// What the title does. A buffer object (rage_gpu_buffer) holds its CPU memory
// at +0x18 and the address the GPU reads at +0x38 (for bind & 4 a
// constant-view record made from it). The title's gbuf_create_resource is the
// one writer of both for the buffers it creates and those placed in a
// streamed resource; on the console the two are the same bytes. The
// streaming allocator's arena (pager) holds the system copy of every streamed
// buffer: the bytes the loader read, final from the place to the release
// (streamed), and a vertex copy's bytes, written at each of its fills.
//
// What is done with it. The front end replaces gbuf_create_resource
// (cpp\app\pieces.cpp): a buffer whose memory lies in the arena gets a
// piece here (pieces_make), its +0x18 stays the system copy and its +0x38 is
// the piece's address, and the title's readers of +0x38 as a GPU address (the
// root view setters, the ray-tracing geometry, its views and resource
// objects, made from it by the title's own callers) name the piece. Its
// readers of +0x18 as one are rewritten to read +0x38.
//
// - The address. A range the front end reserves beside the arena at start-up,
//   by the same call, and never backs with memory (pieces_open): a piece's
//   address is a number under the title's 40 bits, held wherever the title
//   and the layer hold a title address (views, records, the raw-view
//   directory), told apart by a range test (pieces_holds), and a CPU access
//   through one faults at once. Each LARGE bytes of the range is a slot: a
//   large buffer's, or one of an own buffer's.
// - The buffers. Large buffers: buffers on the card of LARGE bytes (one
//   raw-view section, memory), which shaders may write (the compute graph's
//   constants are written by programs), made as they are needed; pieces take
//   their first LARGE - TAIL bytes, so a read rounded up past a piece at the
//   end (a constant view's size to 256, the packed indices' estimate) stays
//   inside the buffer. A piece over half of one gets a committed buffer of
//   its own, of its size and the tail.
// - A large buffer's memory is where its pieces lie. The buffer is a reserved
//   one (sparse, class Geometry), its memory mapped in chunks (chunk()): a
//   piece holds the chunks it lies on from its making until its space is free
//   again, and a chunk no piece holds is unmapped after the reserved buffers'
//   idle time. So the card holds the pieces' bytes on chunks, not LARGE bytes
//   a buffer: a drive as a Series S had 611 MB of pieces in four large
//   buffers, 1,024 MB. Pieces are placed first fit, which keeps them low and
//   the chunks few. Where the host cannot do it (sparse has from which tier
//   and why) the buffer is committed whole.
// - A piece is a range of one: on 256 bytes (a constant view's alignment),
//   its length the buffer's count times stride rounded up to 256. Free space
//   per large buffer: a first-fit list in 256-byte units.
// - Bytes up. At the making the system copy's bytes are read into upload
//   memory on the making thread (a placed buffer's are final then); a vertex
//   copy's go up again at each fill (pieces_filled). The copies go to the
//   copy queue ahead of the next host submission, which runs behind them
//   (Host::pieces_send, pieces_take). Upload bytes waiting are bounded
//   (MOST): a making past the bound waits for a submission to take them, at
//   most a second.
// - The table's lock protects the table only. Under it a piece's place is
//   taken (units of a large buffer, or slots); the buffer, the memory of the
//   chunks and upload memory are driver calls and made with it let go, and
//   put in the table under it afterwards (room, new_buffer, upload). What
//   settles is let go after it (Gone), a buffer on the host's own thread.
// - A piece lives as long as its buffer object. It is made where the title
//   makes the object's resource (gbuf_create_resource) and released where the
//   title ends it: gbuf_release, which every buffer class's destructor
//   reaches while the object has memory or a resource, and which the title
//   also calls on an object it will make again (pieces_ended, told by the
//   front end's detour). Some placed objects the title never ends: their
//   headers are file data in a chunk, gone when the chunk is used again.
//   Those are released with the system copy: every piece whose system range
//   meets memory the streaming allocator takes back, a block or a small
//   page's slots (pager, pieces_released), whatever the memory was handed out
//   for. A released piece's space, and an own buffer's slots, are free again
//   once every list recorded by then has run (LastUse): the title releases
//   memory and waits for no GPU work, and nothing of its ties a release to the
//   lists that name the buffer.
// - Several buffer objects over the same bytes. The title makes more than one
//   buffer object over one range, or over a part of another's (a geometry's
//   vertex buffer and its meshlet descriptors' buffers; the instance lists of
//   map data, each a part of the data another object holds). Each object has
//   a piece of its own, with the bytes as they are at its making: nothing is
//   concluded from two objects' addresses meeting, as nothing tells whether
//   the earlier one is still the title's. The title's CPU code writes no
//   placed buffer's bytes after the load, so the copies are equal; a
//   program's write through one object is not seen through another (the
//   compute graph's constants, the one place the title does that, name their
//   source's piece: pieces_alias_source). The makings over bytes a live piece
//   has are counted, with those bytes.
// - Found by address (a bind; the layer's reads, pieces_system), by system
//   range (the release, the fills) and by buffer object (the compute graph's
//   constants, pieces_alias_source).
//
// A bind. Each large or own buffer has one host copy object (Shadow::pieces),
// owned (the card's memory is the only holder) and never refreshed; shadow's
// found answers an address in the range with it (pieces_answer) before
// anything else, so every path that reaches the card through a title address
// serves pieces with no change. Shader writes declared into one mark the
// piece (pieces_gpu_written): it is the GPU's from then on, and nothing is
// copied back.
//
// Where the layer itself reads or writes memory at an address it was given, a
// piece's address is not memory. A read goes to the piece's system copy
// (pieces_readable), counted when a program was declared to write the piece;
// a write is refused and counted (pieces_refused); none is expected. A copy
// to or from a piece is made on the card (list copy_owned).
//
// Diagnostics builds count it in the frame lines (pieces_report), with the
// title's premises the design rests on.
#include "gpu/mirror/shadow.h"

#include <algorithm>
#include <array>
#include <condition_variable>
#include <deque>
#include <map>
#include <shared_mutex>
#include <unordered_map>
#include <variant>

#include "core/readerslock.h"

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::pieces";
constexpr auto RELAXED = std::memory_order_relaxed;

// A large buffer's bytes, and a slot of the address range: PIECES_LARGE.
constexpr uint64_t LARGE = PIECES_LARGE;
// The bytes at the end of every buffer no piece takes.
constexpr uint64_t TAIL = 1 << 20;
// A piece's alignment and unit.
constexpr uint64_t UNIT = 256;
// The units of a large buffer pieces may take.
constexpr uint32_t UNITS = uint32_t((LARGE - TAIL) / UNIT);
// A piece over this many bytes gets a buffer of its own.
constexpr uint64_t OWN = LARGE / 2;
// The bytes of a large buffer that get their memory together: large enough
// that the pieces made and released each frame map and unmap few of them (a
// mapping is an operation on the graphics queue), small against what a buffer
// holds.
constexpr uint64_t CHUNK = 4 << 20;

// The chunk a large buffer's memory is mapped in: 256 KiB where Windows gives this program under
// 10 GiB of the card and 1 MiB on larger ones. A chunk is held while any piece
// lies on it, so smaller chunks hold less memory beyond the pieces alive (one
// drive's pieces lay on 968 MB in chunks of 4 MiB, 866 MB of 1 MiB, 776 MB of
// 256 KiB), at the cost of more tile mappings. CHUNK is the largest. Said once.
uint64_t chunk() {
    static const uint64_t chosen = [] {
        constexpr uint64_t SMALL_CARD = 10ull << 30;
        vicious_gpu_figures f{};
        const bool known = vicious_gpu_cardmem_figures(&f) != 0 && f.budget != 0;
        const uint64_t kb = known && f.budget < SMALL_CARD ? 256 : 1024;
        const uint64_t c = std::min<uint64_t>(kb << 10, CHUNK);
        logf(Level::Info, TARGET,
             "pieces: large geometry buffers get their card memory in chunks of {} KB", c >> 10);
        return c;
    }();
    return chosen;
}
// Upload memory is cut from buffers of this size; a request over OWN_UPLOAD
// gets a buffer of its own.
constexpr uint64_t UPLOAD = 32 << 20;
constexpr uint64_t OWN_UPLOAD = 8 << 20;
// The most full upload buffers kept to be cut from
// again.
constexpr size_t KEPT_UPLOADS = 2;
// The most upload bytes that wait for a submission before a making waits.
constexpr uint64_t MOST = 256 << 20;
// The arena's bytes one entry of the index by system copy stands for.
constexpr size_t REACH = 1 << 16;

// hostmem's pools (memory/shared.h Pool), and sparse's class of geometry.
constexpr size_t POOL_GEOMETRY = 4, POOL_UPLOAD = 9;
constexpr size_t SPARSE_GEOMETRY = 2;
constexpr int32_t STATE_COMMON = 0;

uint64_t round_up(uint64_t v, uint64_t m) { return (v + m - 1) / m * m; }

// The reserved range: start and length (0 before pieces_open).
std::atomic<uint64_t> range_[2];

// The classes of buffer objects a piece is counted by: the vtables of a
// buffer placed in a streamed resource (gbuf_place_from_resource) and of a
// vertex buffer (gbuf_vertex_buffer_create; in the arena, a vertex copy's).
// Set by the front end before the title runs.
std::atomic<size_t> classes_[2];

// A piece's kind, by its buffer object's class; for the report only. The
// class of placed buffers is also that of the title's plain buffer objects
// whose bind has no vertex, index or constant bit.
enum class Kind : uint8_t { Placed = 0, VertexCopy = 1, Other = 2 };
#ifdef VICIOUS_DIAGNOSTICS
constexpr const char* KINDS[3] = {"placed", "vertex copy", "other"};
const char* kind_debug(Kind k) {
    switch (k) {
    case Kind::Placed: return "Placed";
    case Kind::VertexCopy: return "VertexCopy";
    case Kind::Other: return "Other";
    }
    return "?";
}
#endif

Kind kind_of(size_t vtable) {
    if (vtable != 0 && vtable == classes_[0].load(RELAXED)) return Kind::Placed;
    if (vtable != 0 && vtable == classes_[1].load(RELAXED)) return Kind::VertexCopy;
    return Kind::Other;
}

// ---- reserved buffers (sparse.cpp's C API)

// A reserved buffer: let go, its chunks go (the unmapped now, the mapped at
// the next submission).
struct Sparse {
    uint64_t id = 0;
    Com<ID3D12Resource> resource;
    ~Sparse() { vicious_gpu_sparse_drop(id); }
};

// A reserved buffer of size bytes on chunk() in the common state, with
// unordered access; none below the tier its class needs or where it cannot be
// made (the caller makes the buffer whole).
std::shared_ptr<Sparse> sparse_new(uint64_t size) {
    uint64_t id = 0, width = 0;
    void* resource = nullptr;
    if (!vicious_gpu_sparse_new(size, chunk(), STATE_COMMON, SPARSE_GEOMETRY, &id, &resource, &width) || !resource)
        return nullptr;
    auto s = std::make_shared<Sparse>();
    s->id = id;
    s->resource = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(resource));
    return s;
}

// Chunks first to last of a reserved buffer in use: mapped from the next
// submission on, and not unmapped while held.
class Span {
public:
    Span() = default;
    Span(std::shared_ptr<Sparse> sparse, uint32_t first, uint32_t last)
        : sparse_(std::move(sparse)), first_(first), last_(last) {}
    Span(Span&& o) noexcept : sparse_(std::move(o.sparse_)), first_(o.first_), last_(o.last_) {}
    Span& operator=(Span&& o) noexcept {
        if (this != &o) {
            reset();
            sparse_ = std::move(o.sparse_);
            first_ = o.first_;
            last_ = o.last_;
        }
        return *this;
    }
    Span(const Span&) = delete;
    Span& operator=(const Span&) = delete;
    ~Span() { reset(); }
    explicit operator bool() const { return bool(sparse_); }
    // The card has run the mappings of its chunks.
    bool settled() const { return !sparse_ || vicious_gpu_sparse_settled(sparse_->id, first_, last_) != 0; }

private:
    void reset() {
        if (sparse_) vicious_gpu_sparse_release(sparse_->id, first_, last_);
        sparse_.reset();
    }
    std::shared_ptr<Sparse> sparse_;
    uint32_t first_ = 0, last_ = 0;
};

// A span of the len bytes at at; none (counted, said once by sparse) where a
// piece of a heap cannot be had, or past its end.
std::optional<Span> sparse_span(const std::shared_ptr<Sparse>& s, uint64_t at, uint64_t len) {
    uint32_t first = 0, last = 0;
    if (!vicious_gpu_sparse_span(s->id, at, len, &first, &last)) return std::nullopt;
    return Span(s, first, last);
}

// ---- counts

constexpr size_t MADE = 0;  // by kind, 3
constexpr size_t MADE_BYTES = 3;
constexpr size_t MADE_US = 4;
constexpr size_t OVER_LIVE = 5;
constexpr size_t REFUSED = 6;
constexpr size_t NO_SLOT = 7;
constexpr size_t NO_BUFFER = 8;
constexpr size_t LARGE_MADE = 9;
constexpr size_t OWN_MADE = 10;
constexpr size_t RELEASED = 11;
constexpr size_t SETTLED = 12;
constexpr size_t FILLS = 13;
constexpr size_t FILL_BYTES = 14;
constexpr size_t FILLS_NO_PIECE = 15;
constexpr size_t FILLED_BOUND = 16;
constexpr size_t NO_UPLOAD = 17;
constexpr size_t UNREADABLE = 18;
constexpr size_t WAITS = 19;
constexpr size_t WAIT_TIMEOUTS = 20;
constexpr size_t READS = 21;  // by reader, 6
constexpr size_t READS_WRITTEN = 27;  // by reader, 6
constexpr size_t READ_NO_PIECE = 33;
constexpr size_t WRITES = 34;  // by kind, 3
constexpr size_t WRITE_BYTES = 37;
constexpr size_t WRITES_NO_PIECE = 38;
constexpr size_t REFUSED_WRITES = 39;  // by kind, 3
constexpr size_t OURS = 42;  // by kind, 2
constexpr size_t ALIAS_NO_PIECE = 44;
constexpr size_t ALIAS_PAST_END = 45;
constexpr size_t HEADER_OUTSIDE = 46;
constexpr size_t VERTEX_CONSTANT = 47;
constexpr size_t UPLOADED = 48;
constexpr size_t UPLOADED_BYTES = 49;
constexpr size_t REMADE = 50;
constexpr size_t OVER_BYTES = 51;
constexpr size_t ENDED = 52;
constexpr size_t ENDED_NO_PIECE = 53;
constexpr size_t RECTS_GONE = 54;
constexpr size_t COUNTS = 55;

[[maybe_unused]] std::atomic<uint64_t> frame_[COUNTS];

inline void add([[maybe_unused]] size_t i, [[maybe_unused]] uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    frame_[i].fetch_add(n, RELAXED);
#endif
}

#ifdef VICIOUS_DIAGNOSTICS
// Counts by where in our code they were asked (file and line): a thread
// finds its places in a small cache of its own, with no lock; a place is
// named under the lock the first time a thread meets it.
class Askers {
public:
    void note(std::string_view file, uint32_t line, uint64_t n) {
        struct Cached {
            const Askers* owner;
            const char* file;
            uint32_t line;
            size_t index;
        };
        thread_local std::array<Cached, 8> cache{};
        thread_local size_t next = 0;
        for (const Cached& c : cache) {
            if (c.owner == this && c.file == file.data() && c.line == line) {
                if (c.index < SLOTS) slots_[c.index].n.fetch_add(n, RELAXED);
                return;
            }
        }
        size_t i = index(file, line);
        cache[next++ % cache.size()] = Cached{this, file.data(), line, i};
        if (i < SLOTS) slots_[i].n.fetch_add(n, RELAXED);
    }

    // The counts since the last take, largest first, as "where n".
    std::pair<double, std::string> take(double frames) {
        std::vector<std::pair<std::string, uint64_t>> v;
        size_t used = used_.load(std::memory_order_acquire);
        for (size_t i = 0; i < used; i++) {
            uint64_t n = slots_[i].n.exchange(0, RELAXED);
            if (n > 0) v.emplace_back(slots_[i].where, n);
        }
        std::sort(v.begin(), v.end(), [](const auto& x, const auto& y) { return x.second > y.second; });
        uint64_t all = 0;
        for (const auto& a : v) all += a.second;
        std::string named;
        for (size_t i = 0; i < v.size() && i < 8; i++) {
            if (i > 0) named += ", ";
            named += std::format("{} {:.1f}", v[i].first, double(v[i].second) / frames);
        }
        return {double(all) / frames, named};
    }

private:
    static constexpr size_t SLOTS = 32;
    struct Slot {
        std::string where;
        std::atomic<uint64_t> n{0};
    };

    // The place's slot (SLOTS: all taken).
    size_t index(std::string_view file, uint32_t line) {
        std::string key = std::format("{}:{}", file, line);
        std::lock_guard g(lock_);
        size_t used = used_.load(RELAXED);
        for (size_t i = 0; i < used; i++)
            if (slots_[i].where == key) return i;
        if (used == SLOTS) return SLOTS;
        slots_[used].where = std::move(key);
        used_.store(used + 1, std::memory_order_release);
        return used;
    }

    std::mutex lock_;
    std::array<Slot, SLOTS> slots_;
    std::atomic<size_t> used_{0};
};

Askers answered_;
Askers arena_askers_;
Askers writers_;
// The first 64 KiB blocks of the arena asked for with no piece since the last
// line.
std::mutex first_arena_lock_;
std::vector<uint64_t> first_arena_;
// Pieces made by bind bit, since the last line.
std::atomic<uint64_t> bind_bits_[16];
// Shader writes declared by the piece's bind, since the last line.
std::mutex write_binds_lock_;
std::map<uint16_t, uint64_t> write_binds_;
// The classes of the pieces of kind "other" seen, each named once.
std::mutex other_classes_lock_;
std::vector<size_t> other_classes_;
// Since the start: buffer objects made over bytes of a live piece, by whether
// the bytes are the first object's exactly or only meet them, and by whether
// the first object's header is still as it was made.
std::atomic<uint64_t> over_[4];
// The first of them, named.
std::mutex over_named_lock_;
std::vector<std::string> over_named_;
#endif

#define VICIOUS_SAID_ONCE(text)                                              \
    do {                                                                     \
        static std::once_flag once_;                                         \
        std::call_once(once_, [] { logf(Level::Warn, TARGET, text); });      \
    } while (0)

// ---- the table

struct Piece {
    // Which making this is (a copy queued for an older one is dropped).
    uint64_t id = 0;
    // The slot of its buffer, its offset there and its bytes (on 256).
    uint32_t slot = 0;
    uint64_t offset = 0, len = 0;
    // The system copy: the buffer object's memory, and the bytes it uses
    // (count x stride).
    size_t system = 0, used = 0;
    size_t object = 0;
    uint16_t bind = 0;
    Kind kind = Kind::Other;
    // A program was declared to write it.
    bool written = false;
    // The chunks of its buffer it lies on, where the buffer is a reserved
    // one: they keep their memory while this is held.
    std::optional<Span> span;
    // A bind was answered from it (diagnostics).
    bool bound = false;

    bool meets(size_t a, size_t b) const { return system < b && a < system + std::max<size_t>(used, 1); }
};

// The free runs of a large buffer's units, the lowest that is long enough given
// first. The runs are kept by their first unit; over each stretch of UNITS_LOOK
// units stands a length no run beginning in it exceeds, so a stretch without a
// run long enough is passed with one compare.
// Hunter look for sleeping place. Before: crawl in every hole of the hill, whole tribe wait at the path. Now: stone at
// each slope tells how big the biggest hole was. Stone may lie big, never small.
class Runs {
public:
    explicit Runs(uint32_t n) { put(0, n); }

    // n units from the first free run that has them.
    std::optional<uint32_t> take(uint32_t n) {
        for (size_t k = 0; k < most_.size(); k++) {
            if (most_[k] < n) continue;
            const uint32_t end = uint32_t(k + 1) * UNITS_LOOK;
            uint32_t longest = 0;
            for (auto it = at_.lower_bound(uint32_t(k) * UNITS_LOOK); it != at_.end() && it->first < end; ++it) {
                if (it->second < n) {
                    longest = std::max(longest, it->second);
                    continue;
                }
                const uint32_t first = it->first, len = it->second;
                at_.erase(it);
                if (len > n) put(first + n, len - n);
                return first;
            }
            most_[k] = longest;
        }
        return std::nullopt;
    }

    // Units [first, first + n) free again, joined with their neighbours.
    void give(uint32_t first, uint32_t n) {
        auto before = at_.lower_bound(first);
        if (before != at_.begin()) {
            --before;
            if (before->first + before->second == first) {
                first = before->first;
                n += before->second;
                at_.erase(before);
            }
        }
        auto after = at_.find(first + n);
        if (after != at_.end()) {
            n += after->second;
            at_.erase(after);
        }
        put(first, n);
    }

private:
    static constexpr uint32_t UNITS_LOOK = 1024;

    void put(uint32_t first, uint32_t n) {
        at_[first] = n;
        uint32_t& m = most_[first / UNITS_LOOK];
        m = std::max(m, n);
    }

    std::map<uint32_t, uint32_t> at_;
    std::array<uint32_t, UNITS / UNITS_LOOK + 1> most_{};
};

// A buffer of pieces: a large one (its free units) or one of its own.
struct Buffer {
    Com<ID3D12Resource> resource;
    // Its host copy object, over its slots' addresses.
    ShadowRef shadow;
    // The slots it takes.
    uint32_t slots = 0;
    // A large buffer's free units.
    std::optional<Runs> free;
    // A large buffer that is a reserved one: its memory follows its pieces'
    // spans.
    std::shared_ptr<Sparse> sparse;
};

// What waits for the submissions started at a release to finish: units of a
// large buffer, with the chunks the piece held (a list started before the
// release may still read them), or an own buffer's slots.
struct Rest {
    LastUse use;
    bool own = false;
    uint32_t slot = 0, first = 0, n = 0;
    std::optional<Span> span;
};

// What settled (State::settle), let go where this ends: after the table's
// lock. Lists not yet run that still hold a buffer's host copy keep the buffer.
struct Gone {
    std::vector<Span> spans;
    std::vector<Buffer> buffers;
    Gone() = default;
    Gone(const Gone&) = delete;
    Gone& operator=(const Gone&) = delete;
    ~Gone() {
        for (Buffer& b : buffers) {
            b.shadow = ShadowRef();
            vicious_gpu_retire_resource(b.resource.detach());
        }
    }
};

struct Upload {
    Com<ID3D12Resource> buffer;
    uint8_t* data = nullptr;
    uint64_t used = 0;
};

// A copy waiting for the next submission.
struct CopyUp {
    Com<ID3D12Resource> to, from;
    uint64_t offset = 0, at = 0, len = 0;
    // A new piece's bytes, into memory mapped by now: no list the card has yet
    // to run names it, so they may go up beside those lists.
    bool fresh = false;
    // The first bytes of its piece (not a filling again).
    bool made = false;
};

// A cut of upload memory: the buffer, the offset in it, where the CPU writes
// the bytes.
struct Cut {
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    uint8_t* data = nullptr;
};

// Upload memory a cut lacks (State::cut): a buffer of its own of that many
// bytes (own), or a new upload buffer.
struct Want {
    bool own = false;
    uint64_t len = 0;
};

// Upload memory made for a Want, with no lock held (make_upload).
struct Made {
    bool own = false;
    Upload upload;
};

core::ReadersLock shadows_lock_;
// The host copy object of each slot (an own buffer's in each of its slots),
// read at every bind without the state's lock.
std::vector<ShadowRef> shadows_;

uint32_t slot_of(uint64_t address) { return uint32_t((address - range_[0].load(RELAXED)) / LARGE); }
uint64_t slot_address(uint32_t slot) { return range_[0].load(RELAXED) + uint64_t(slot) * LARGE; }

struct State {
    // By first slot.
    std::map<uint32_t, Buffer> buffers;
    // Slots taken, by any buffer.
    std::vector<bool> taken;
    // By address.
    std::map<uint64_t, Piece> pieces;
    // By each REACH bytes of the arena its system copy meets (pieces' system
    // ranges may meet each other's).
    std::unordered_map<size_t, std::vector<uint64_t>> by_system;
    // A buffer object's piece.
    std::unordered_map<size_t, uint64_t> by_object;
    std::deque<Rest> resting;
    std::optional<Upload> upload;
    // Full upload buffers kept to be cut from again
    // once nothing holds a piece of them (at most KEPT_UPLOADS).
    std::vector<Upload> kept;
    uint64_t next_id = 0;

    // The piece holding address.
    const std::pair<const uint64_t, Piece>* at(uint64_t address) const {
        auto it = pieces.upper_bound(address);
        if (it == pieces.begin()) return nullptr;
        --it;
        return address < it->first + std::max(it->second.len, UNIT) ? &*it : nullptr;
    }
    Piece* at_mut(uint64_t address) {
        auto* p = at(address);
        return p ? &pieces.find(p->first)->second : nullptr;
    }

    // Live pieces whose system range meets [a, b), by address.
    std::vector<uint64_t> meeting(size_t a, size_t b) const {
        std::vector<uint64_t> found;
        size_t last = (std::max(b, a + 1) - 1) / REACH;
        for (size_t part = a / REACH; part <= last; part++) {
            auto there = by_system.find(part);
            if (there == by_system.end()) continue;
            for (uint64_t address : there->second) {
                auto p = pieces.find(address);
                if (p != pieces.end() && p->second.meets(a, b)) found.push_back(address);
            }
        }
        std::sort(found.begin(), found.end());
        found.erase(std::unique(found.begin(), found.end()), found.end());
        return found;
    }

    // What waited for lists that have now run is free again; what held it goes
    // to gone.
    void settle(Gone& gone) {
        if (resting.empty()) return;
        const Progress at = Progress::now();
        // (each takes its next step now; the first is the oldest)
        for (Rest& r : resting) {
            if (at.frame < r.use.frame() + LastUse::FRAMES) break;
            r.use.over(at);
        }
        while (!resting.empty() && resting.front().use.over(at)) {
            Rest rest = std::move(resting.front());
            resting.pop_front();
            add(SETTLED, 1);
            if (!rest.own) {
                auto b = buffers.find(rest.slot);
                if (b != buffers.end() && b->second.free) b->second.free->give(rest.first, rest.n);
                if (rest.span) gone.spans.push_back(std::move(*rest.span));
                continue;
            }
            auto b = buffers.find(rest.slot);
            if (b == buffers.end()) continue;
            const uint32_t slots = b->second.slots;
            answer(rest.slot, slots, ShadowRef());
            give_slots(rest.slot, slots);
            gone.buffers.push_back(std::move(b->second));
            buffers.erase(b);
        }
    }

    // The host copy the addresses of n slots answer with; views staged there
    // answer no more.
    static void answer(uint32_t slot, uint32_t n, const ShadowRef& shadow) {
        std::unique_lock g(shadows_lock_);
        for (uint32_t s = slot; s < slot + n && s < shadows_.size(); s++) shadows_[s] = shadow;
        const uint64_t start = slot_address(slot);
        vicious_gpu_stage_changed(start, start + uint64_t(n) * LARGE);
    }

    // The first run of n free slots, taken.
    std::optional<uint32_t> take_slots(uint32_t n) {
        if (taken.empty()) taken.assign(size_t(range_[1].load(RELAXED) / LARGE), false);
        uint32_t run = 0;
        for (size_t i = 0; i < taken.size(); i++) {
            run = taken[i] ? 0 : run + 1;
            if (run < n) continue;
            const uint32_t slot = uint32_t(i + 1 - n);
            std::fill_n(taken.begin() + ptrdiff_t(slot), n, true);
            return slot;
        }
        return std::nullopt;
    }
    void give_slots(uint32_t slot, uint32_t n) { std::fill_n(taken.begin() + ptrdiff_t(slot), n, false); }

    // n units of the first large buffer that has them: its slot and the first.
    std::optional<std::pair<uint32_t, uint32_t>> take_room(uint32_t n) {
        for (auto& [slot, b] : buffers) {
            if (!b.free) continue;
            if (auto first = b.free->take(n)) return std::pair{slot, *first};
        }
        return std::nullopt;
    }

    // The piece at address is released: its space rests until the
    // submissions started now have finished, and the staged views' entries of
    // the views the title made of it end (descriptor stage's left).
    void release(uint64_t address) {
        auto it = pieces.find(address);
        if (it == pieces.end()) return;
        Piece p = std::move(it->second);
        pieces.erase(it);
        vicious_gpu_stage_left(address, address + std::max<uint64_t>(p.len, 1));
        size_t last = (p.system + std::max<size_t>(p.used, 1) - 1) / REACH;
        for (size_t part = p.system / REACH; part <= last; part++) {
            auto there = by_system.find(part);
            if (there == by_system.end()) continue;
            std::erase(there->second, address);
            if (there->second.empty()) by_system.erase(there);
        }
        auto o = by_object.find(p.object);
        if (o != by_object.end() && o->second == address) by_object.erase(o);
        auto b = buffers.find(p.slot);
        bool own = b != buffers.end() && !b->second.free;
        Rest rest{LastUse(frame_current())};
        rest.own = own;
        rest.slot = p.slot;
        if (!own) {
            rest.first = uint32_t(p.offset / UNIT);
            rest.n = uint32_t(p.len / UNIT);
            rest.span = std::move(p.span);
        }
        resting.push_back(std::move(rest));
    }

    // A kept upload buffer that nothing holds a piece
    // of any more, taken out of the kept ones to be cut from again from its
    // start. A piece holds its buffer until the copy out of it has run (the
    // submission that sends it retires it) or it is dropped, so a buffer held
    // here alone is one the card no longer reads.
    std::optional<Upload> kept_free() {
        for (size_t i = 0; i < kept.size(); i++) {
            if (vicious_gpu_upload_unshared(kept[i].buffer.get()) == 0) continue;
            Upload u = std::move(kept[i]);
            kept.erase(kept.begin() + ptrdiff_t(i));
            u.used = 0;
            return u;
        }
        return std::nullopt;
    }

    // len bytes of upload memory, cut from the current upload buffer, or what
    // must be made first. made, memory made for an earlier Want of the same
    // len: a buffer of its own is taken; an upload buffer replaces the current
    // one only if that still lacks room. What is not used any more (the made
    // buffer, or the one it replaced) goes to spare, to be let go after the
    // lock. A full upload buffer is kept instead
    // (while fewer than KEPT_UPLOADS are), and a kept one nothing holds any
    // more is cut from again before a new one is asked for.
    std::variant<Cut, Want> cut(uint64_t len, std::optional<Made> made, std::optional<Upload>& spare) {
        if (len > OWN_UPLOAD) {
            if (made && made->own) return Cut{std::move(made->upload.buffer), 0, made->upload.data};
            return Want{true, len};
        }
        uint64_t len16 = round_up(len, 16);
        if (!upload || upload->used + len16 > UPLOAD) {
            std::optional<Upload> again;
            if (!made) again = kept_free();
            if (!again && (!made || made->own)) return Want{false, 0};
            std::optional<Upload> full = std::exchange(upload, std::nullopt);
            if (full) {
                if (kept.size() < KEPT_UPLOADS) {
                    kept.push_back(std::move(*full));
                } else {
                    spare = std::move(full);
                }
            }
            if (again) {
                upload = std::move(again);
                vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_PIECES_AGAIN, 1);
            } else {
                upload = std::move(made->upload);
                vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_PIECES_NEW, 1);
            }
        } else if (made) {
            spare = std::move(made->upload);
        }
        Upload& a = *upload;
        uint64_t at = a.used;
        a.used += len16;
        // Inside the upload buffer's mapping (UPLOAD bytes).
        return Cut{Com<ID3D12Resource>(a.buffer.get(), true), at, a.data + at};
    }
};

std::mutex state_lock_;
State state_;
// The copies waiting for the next submission, and their bytes, under a lock of
// their own, which is only taken after state_lock_, never before it: a
// submission takes them however long the table is held.
struct Waiting {
    std::mutex lock;
    std::vector<CopyUp> copies;
    // The bytes counted against MOST: those of the copies, and those still
    // being written for one (wait_for_room).
    uint64_t bytes = 0;
    // Signalled when bytes went down.
    std::condition_variable drained;
} waiting_;

// One thread at a time makes a large buffer (under state_lock_); the others
// short of room wait for it.
bool making_large_ = false;
std::condition_variable large_made_;

// The buffer for the slots from slot, of size bytes, and its host copy over
// their addresses; large, with all its units free. Called with no lock held:
// a creation is a driver call.
std::optional<Buffer> make_buffer(uint32_t slot, uint32_t slots, uint64_t size, bool large) {
    if (!host_device()) return std::nullopt;
    Buffer b;
    b.slots = slots;
    // A large buffer is a reserved one where the host can (the top of
    // this file): in the common state, as a committed one is.
    if (large) {
        b.free = Runs(UNITS);
        b.sparse = sparse_new(size);
        if (!b.sparse) vicious_gpu_sparse_whole(SPARSE_GEOMETRY);
    }
    if (b.sparse) {
        static const char NOTE[] = "streamed geometry's pieces, reserved";
        vicious_gpu_host_note_buffer(NOTE, sizeof NOTE - 1, b.sparse->resource.get(), size);
        b.resource = Com<ID3D12Resource>(b.sparse->resource.get(), true);
    } else {
        b.resource = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer(POOL_GEOMETRY, size)));
    }
    if (!b.resource) {
        add(NO_BUFFER, 1);
        VICIOUS_SAID_ONCE(
            "pieces: no buffer on the card for more pieces; buffers made from now on are served from title memory "
            "(said once; counted)");
        return std::nullopt;
    }
    const uint64_t start = slot_address(slot);
    const std::string name = std::format("pieces {:#x}+{:#x}, {}", start, size, large ? "large" : "a piece's own");
    vicious_gpu_name(b.resource.get(), name.data(), name.size());
    b.shadow = shadow_pieces(b.resource.get(), start, size);
    return b;
}

// A new buffer of slots slots, size bytes, in the table: its slot. g holds
// state_lock_, let go while the buffer is made.
std::optional<uint32_t> new_buffer(uint32_t slots, uint64_t size, bool large, std::unique_lock<std::mutex>& g) {
    const std::optional<uint32_t> slot = state_.take_slots(slots);
    if (!slot) {
        add(NO_SLOT, 1);
        VICIOUS_SAID_ONCE(
            "pieces: their address range is full; buffers made from now on are served from title memory (said "
            "once; counted)");
        return std::nullopt;
    }
    g.unlock();
    std::optional<Buffer> made = make_buffer(*slot, slots, size, large);
    g.lock();
    if (!made) {
        state_.give_slots(*slot, slots);
        return std::nullopt;
    }
    State::answer(*slot, slots, made->shadow);
    state_.buffers.emplace(*slot, std::move(*made));
    add(large ? LARGE_MADE : OWN_MADE, 1);
    return slot;
}

// Room for a piece of len bytes: its slot and offset, and the chunks it
// holds of a reserved buffer. None too (counted with no buffer) where the
// card has no memory for a chunk it needs. g holds state_lock_, let go while
// a buffer or a chunk's memory is made: the room is the caller's by then.
struct Room {
    uint32_t slot;
    uint64_t offset;
    std::optional<Span> span;
};
std::optional<Room> room(uint64_t len, std::unique_lock<std::mutex>& g) {
    if (len > OWN) {
        const uint64_t size = round_up(len + TAIL, 1 << 16);
        const std::optional<uint32_t> slot = new_buffer(uint32_t((size + LARGE - 1) / LARGE), size, false, g);
        if (!slot) return std::nullopt;
        return Room{*slot, 0, std::nullopt};
    }
    const uint32_t n = uint32_t(len / UNIT);
    std::optional<std::pair<uint32_t, uint32_t>> found;
    while (!(found = state_.take_room(n))) {
        if (making_large_) {
            large_made_.wait(g, [] { return !making_large_; });
            continue;
        }
        making_large_ = true;
        // (Also where the making throws, which happens with g let go: the
        // others would wait for good.)
        struct Made {
            std::unique_lock<std::mutex>& g;
            ~Made() {
                if (!g.owns_lock()) g.lock();
                making_large_ = false;
                large_made_.notify_all();
            }
        };
        const bool made = [&] {
            const Made over{g};
            return new_buffer(1, LARGE, true, g).has_value();
        }();
        if (!made) return std::nullopt;
    }
    const auto [slot, first] = *found;
    const uint64_t offset = uint64_t(first) * UNIT;
    // (A large buffer stays in the table for good.)
    Buffer& b = state_.buffers.find(slot)->second;
    std::optional<Span> span;
    if (b.sparse) {
        g.unlock();
        span = sparse_span(b.sparse, offset, len);
        g.lock();
        if (!span) {
            b.free->give(first, n);
            add(NO_BUFFER, 1);
            return std::nullopt;
        }
    }
    return Room{slot, offset, std::move(span)};
}

// The upload memory want asks for. Called with no lock held: a creation is a
// driver call.
std::optional<Made> make_upload(const Want& want) {
    uint8_t* data = nullptr;
    uint64_t size = want.own ? want.len : UPLOAD;
    Com<ID3D12Resource> buffer(static_cast<ID3D12Resource*>(vicious_gpu_host_upload_buffer(POOL_UPLOAD, size, &data)));
    if (!buffer || !data) return std::nullopt;
    if (!want.own) {
        static const char NAME[] = "the pieces' upload memory";
        vicious_gpu_name(buffer.get(), NAME, sizeof NAME - 1);
    }
    return Made{want.own, Upload{std::move(buffer), data, 0}};
}

// len bytes of upload memory: the buffer, the offset in it, where the CPU
// writes them. state_lock_ protects the table only: memory to be made (a new
// upload buffer, or a buffer of its own over OWN_UPLOAD) is made with the
// lock let go (make_upload), so that nobody is held up by a creation; then the lock is taken again and the cut made with the new
// memory, which replaces the current buffer only if that still lacks room
// (another cut may have made one meanwhile; the spare is let go after the
// lock).
std::optional<Cut> upload(uint64_t len) {
    Want want;
    {
        std::lock_guard g(state_lock_);
        std::optional<Upload> spare;
        auto r = state_.cut(len, std::nullopt, spare);
        if (auto* c = std::get_if<Cut>(&r)) return std::move(*c);
        want = std::get<Want>(r);
    }
    std::optional<Made> made = make_upload(want);
    if (!made) return std::nullopt;
    std::optional<Upload> spare;
    std::optional<Cut> out;
    {
        std::lock_guard g(state_lock_);
        auto r = state_.cut(len, std::move(made), spare);
        if (auto* c = std::get_if<Cut>(&r)) out = std::move(*c);
    }
    spare.reset();
    return out;
}

// Waits, if upload bytes over the bound wait for a submission, until one took
// them (at most a second, counted); then counts len with them.
void wait_for_room(uint64_t len) {
    std::unique_lock g(waiting_.lock);
    auto busy = [&] { return waiting_.bytes > 0 && waiting_.bytes + len > MOST; };
    if (busy()) {
        add(WAITS, 1);
        auto until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        while (busy()) {
            if (waiting_.drained.wait_until(g, until) == std::cv_status::timeout && busy()) {
                add(WAIT_TIMEOUTS, 1);
                break;
            }
        }
    }
    waiting_.bytes += len;
}

// len bytes counted by wait_for_room wait no more: taken, or never queued.
void release_room(uint64_t len) {
    {
        std::lock_guard g(waiting_.lock);
        waiting_.bytes -= len;
    }
    waiting_.drained.notify_all();
}

// len bytes of the system copy at system go up to at bytes into the piece id
// at address, queued for the next submission; dropped if the piece is gone by
// then. made: the piece's first bytes.
void go_up(uint64_t address, uint64_t id, size_t system, size_t len, uint64_t at, bool made) {
    if (len == 0) return;
    wait_for_room(len);
    std::optional<Cut> cut = upload(len);
    if (!cut) {
        add(NO_UPLOAD, 1);
        VICIOUS_SAID_ONCE("pieces: no upload memory; a piece's bytes did not go up (said once; counted)");
        release_room(len);
        return;
    }
    // The upload memory cut for these len bytes.
    // Bytes that cannot be read go up as zeros, not as what lay there before.
    if (!read_title(reinterpret_cast<const uint8_t*>(system), cut->data, len)) {
        std::memset(cut->data, 0, len);
        add(UNREADABLE, 1);
    }
    std::lock_guard g(state_lock_);
    auto p = state_.pieces.find(address);
    auto b = p != state_.pieces.end() && p->second.id == id ? state_.buffers.find(p->second.slot) : state_.buffers.end();
    if (b == state_.buffers.end()) return release_room(len);
    CopyUp up{Com<ID3D12Resource>(b->second.resource.get(), true), std::move(cut->buffer), cut->offset,
              p->second.offset + at, uint64_t(len), made && (!p->second.span || p->second.span->settled()), made};
    std::lock_guard w(waiting_.lock);
    waiting_.copies.push_back(std::move(up));
}

#ifdef VICIOUS_DIAGNOSTICS
// A 64-bit word of title memory at at, if readable.
std::optional<uint64_t> word_at(size_t at) {
    uint64_t v = 0;
    if (!read_title(reinterpret_cast<const uint8_t*>(at), reinterpret_cast<uint8_t*>(&v), 8)) return std::nullopt;
    return v;
}

// Buffer object object is made over bytes of the live piece old at address:
// counted by what the two are, the first 24 named with the title's chain at
// the second making. A live piece's object was not ended by the title
// (pieces_ended); whether it is still there is read from its header: its
// memory (+0x18) the piece's system copy and, unless it is a constant buffer
// (whose +0x38 is a view record), its +0x38 the piece's address. A header
// that changed is a placed object whose chunk was used again with no end.
void made_over(uint64_t address, const Piece& old, uint64_t made, size_t object, size_t vtable, size_t system,
               size_t len, uint16_t bind) {
    bool as_made = word_at(old.object + 0x18) == std::optional<uint64_t>(old.system) &&
                   ((old.bind & 4) != 0 || word_at(old.object + 0x38) == std::optional<uint64_t>(address));
    bool same_bytes = old.system == system && old.used == len;
    size_t c = (same_bytes ? 0 : 2) + (as_made ? 0 : 1);
    over_[c].fetch_add(1, RELAXED);
    static std::atomic<uint64_t> named{0};
    if (named.fetch_add(1, RELAXED) >= 24) return;
    uint64_t chain[WRITERS_DEPTH] = {};
    writers_title_chain(chain, 16);
    std::string line = std::format(
        "first: object {:#x} {} bind {:#x} memory {:#x}+{:#x} made {} makings ago, its header {}; second: object "
        "{:#x} {} bind {:#x} memory {:#x}+{:#x}; by {}",
        old.object, kind_debug(old.kind), old.bind, old.system, old.used, made > old.id ? made - old.id : 0,
        as_made ? "as it was made" : "changed", object, kind_debug(kind_of(vtable)), bind, system, len,
        writers_chain_text(chain));
    std::lock_guard g(over_named_lock_);
    over_named_.push_back(std::move(line));
}

// A piece made with bind bind: counted by bit; one with a vertex or index bit
// and the constant-buffer bit (its +0x38 a record, which the rewritten loads
// would bind as an address) is named once; a class of kind "other" is named
// once.
void made_bind(uint16_t bind, Kind kind, size_t vtable) {
    for (size_t bit = 0; bit < 16; bit++)
        if ((bind >> bit) & 1) bind_bits_[bit].fetch_add(1, RELAXED);
    if ((bind & 3) != 0 && (bind & 4) != 0) {
        add(VERTEX_CONSTANT, 1);
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET,
                 "pieces: a buffer with a vertex or index bind and the constant-buffer bit has a piece; its +0x38 is a "
                 "view record, which the root view loads take for an address (said once; counted) bind={:#x} "
                 "vtable={:#x}",
                 bind, vtable);
        });
    }
    if (kind == Kind::Other) {
        std::lock_guard g(other_classes_lock_);
        if (std::find(other_classes_.begin(), other_classes_.end(), vtable) == other_classes_.end()) {
            other_classes_.push_back(vtable);
            logf(Level::Debug, TARGET,
                 "pieces: a piece of a buffer object of another class than placed buffers and vertex buffers (said "
                 "once per class) vtable={:#x} bind={:#x}",
                 vtable, bind);
        }
    }
}
#endif

}  // namespace

// ---- the range

// The address range [base, base + len) was reserved for pieces (by the front
// end, beside the arena, before the title runs).
void pieces_open(size_t base, size_t len) {
    uint64_t slots = uint64_t(len) / LARGE;
    range_[0].store(base, RELAXED);
    range_[1].store(slots * LARGE, RELAXED);
    {
        std::unique_lock g(shadows_lock_);
        shadows_.assign(size_t(slots), ShadowRef());
    }
    logf(Level::Debug, TARGET, "pieces: buffers of streamed memory are named by addresses in this range base={:#x} "
         "len={:#x} slots={}", base, slots * LARGE, slots);
}

// The address range could not be reserved: no buffer gets a piece (said).
void pieces_not_reserved(size_t len) {
    logf(Level::Warn, TARGET,
         "pieces: their address range could not be reserved; streamed buffers are served from title memory len={:#x}",
         len);
}

// Whether [at, at + len) starts in the range of pieces' addresses.
bool pieces_holds(uint64_t at) { return at - range_[0].load(RELAXED) < range_[1].load(RELAXED); }

void pieces_classes(size_t placed, size_t vertex) {
    classes_[0].store(placed, RELAXED);
    classes_[1].store(vertex, RELAXED);
}

// ---- making and ending

// The title creates buffer object object (its vtable vtable, bind bind) over
// len bytes of memory at system (gbuf_create_resource, replaced by the front
// end). Memory in the arena gets a piece: its address, which the object's
// +0x38 holds from now on, its bytes as they are now on their way up. None
// for memory outside the arena, and (counted) when the card or the range has
// no room: the buffer is then served from title memory as any other.
std::optional<uint64_t> pieces_make(size_t object, size_t vtable, size_t system, size_t len, uint16_t bind) {
    if (range_[1].load(RELAXED) == 0) return std::nullopt;
    if (!vicious_gpu_pager_in_arena(system, std::max<size_t>(len, 1))) {
        // The object was made before, over memory in the arena, and not ended
        // since: that piece is not its any more.
        std::lock_guard g(state_lock_);
        auto old = state_.by_object.find(object);
        if (old != state_.by_object.end()) {
            state_.release(old->second);
            add(REMADE, 1);
        }
        return std::nullopt;
    }
    VICIOUS_GPU_ZONE("pieces: made");
#ifdef VICIOUS_DIAGNOSTICS
    auto began = std::chrono::steady_clock::now();
#endif
    Kind kind = kind_of(vtable);
    uint64_t plen = round_up(std::max<uint64_t>(len, 1), UNIT);
    uint64_t address = 0, id = 0;
    {
        Gone gone;
        std::unique_lock g(state_lock_);
        State& s = state_;
        s.settle(gone);
        // The same object made again with no end between: its piece is not
        // the title's any more.
        auto old = s.by_object.find(object);
        if (old != s.by_object.end()) {
            s.release(old->second);
            add(REMADE, 1);
        }
#ifdef VICIOUS_DIAGNOSTICS
        std::vector<uint64_t> meeting = s.meeting(system, system + std::max<size_t>(len, 1));
        if (!meeting.empty()) {
            add(OVER_LIVE, 1);
            size_t twice = 0;
            for (uint64_t a : meeting) {
                auto p = s.pieces.find(a);
                if (p == s.pieces.end()) continue;
                size_t top = std::min(system + len, p->second.system + p->second.used);
                size_t low = std::max(system, p->second.system);
                twice = std::max(twice, top > low ? top - low : size_t(0));
            }
            add(OVER_BYTES, twice);
            for (uint64_t a : meeting) {
                auto p = s.pieces.find(a);
                if (p != s.pieces.end()) made_over(a, p->second, s.next_id, object, vtable, system, len, bind);
            }
        }
#endif
        std::optional<Room> at = room(plen, g);
        if (!at) {
            add(REFUSED, 1);
            return std::nullopt;
        }
        // (In the table from here: the lock is held since the room was had.)
        address = slot_address(at->slot) + at->offset;
        id = ++s.next_id;
        Piece p;
        p.id = id;
        p.slot = at->slot;
        p.offset = at->offset;
        p.len = plen;
        p.system = system;
        p.used = len;
        p.object = object;
        p.bind = bind;
        p.kind = kind;
        p.span = std::move(at->span);
        s.pieces.insert_or_assign(address, std::move(p));
        size_t last = (system + std::max<size_t>(len, 1) - 1) / REACH;
        for (size_t part = system / REACH; part <= last; part++) s.by_system[part].push_back(address);
        s.by_object[object] = address;
    }
    add(MADE + size_t(kind), 1);
#ifdef VICIOUS_DIAGNOSTICS
    made_bind(bind, kind, vtable);
#endif
    go_up(address, id, system, len, 0, true);
    add(MADE_BYTES, len);
#ifdef VICIOUS_DIAGNOSTICS
    add(MADE_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began)
                              .count()));
#endif
    return address;
}

// The piece made at address was not used after all (the title's creation
// failed after it): released at once.
void pieces_unmade(uint64_t address) {
    std::lock_guard g(state_lock_);
    state_.release(address);
}

// The title ends buffer object object, whose memory is at system
// (gbuf_release, before it runs): its piece is released. An object in the
// arena with no piece is counted (one refused a piece, or one over a piece's
// address: the compute graph's).
void pieces_ended(size_t object, size_t system) {
    if (range_[1].load(RELAXED) == 0) return;
    std::lock_guard g(state_lock_);
    auto it = state_.by_object.find(object);
    if (it != state_.by_object.end()) {
        state_.release(it->second);
        add(ENDED, 1);
    } else if (vicious_gpu_pager_in_arena(system, 1)) {
        add(ENDED_NO_PIECE, 1);
    }
}

// ---- the copies

// The copies waiting for the submission about to start (Host::pieces_send,
// ahead of its lists), handed to sink with their references, which are the
// sink's from then on. True where one of them writes bytes of a piece again:
// none is said to be fresh then, so that they keep their order.
bool pieces_take(void (*sink)(void*, const vicious_gpu_copy_up*, size_t), void* ctx) {
    std::vector<CopyUp> copies;
    // What is free again waits for the next submission where the table is held.
    {
        Gone gone;
        if (std::unique_lock g(state_lock_, std::try_to_lock); g) state_.settle(gone);
    }
    {
        std::lock_guard g(waiting_.lock);
        copies.swap(waiting_.copies);
    }
    // The bytes of copies still being written stay counted.
    uint64_t taken = 0;
    for (const CopyUp& c : copies) taken += c.len;
    if (taken != 0) release_room(taken);
    std::vector<vicious_gpu_copy_up> out;
    out.reserve(copies.size());
    constexpr uint8_t PIECES = 3;
    const bool again = std::any_of(copies.begin(), copies.end(), [](const CopyUp& c) { return !c.made; });
    for (CopyUp& c : copies)
        out.push_back(vicious_gpu_copy_up{c.fresh && !again ? PIECES_FRESH : PIECES, c.to.detach(), c.from.detach(), c.offset, c.at, c.len});
    sink(ctx, out.data(), out.size());
    return again;
}

// The title finished writing a vertex copy whose vertex buffer uses len bytes
// at system (streamed_filled): those bytes of its pieces go up again.
void pieces_filled(size_t system, size_t len) {
    if (range_[1].load(RELAXED) == 0 || len == 0) return;
    struct Found {
        uint64_t address, id;
        size_t from, n;
        uint64_t at;
    };
    std::vector<Found> found;
    {
        std::lock_guard g(state_lock_);
        size_t a = system, b = system + len;
        for (uint64_t address : state_.meeting(a, b)) {
            auto it = state_.pieces.find(address);
            if (it == state_.pieces.end()) continue;
            Piece& p = it->second;
#ifdef VICIOUS_DIAGNOSTICS
            if (p.bound) {
                add(FILLED_BOUND, 1);
                p.bound = false;
            }
#endif
            size_t from = std::max(a, p.system);
            size_t to = std::min(b, p.system + p.used);
            if (to > from) found.push_back(Found{address, p.id, from, to - from, uint64_t(from - p.system)});
        }
    }
    if (found.empty()) add(FILLS_NO_PIECE, 1);
    for (const Found& f : found) {
        go_up(f.address, f.id, f.from, f.n, f.at, false);
        add(FILLS, 1);
        add(FILL_BYTES, f.n);
    }
}

// The streaming allocator takes the memory [system, system + len) back
// (pager): the pieces whose system copies meet it are released.
void pieces_released(size_t system, size_t len) {
    if (range_[1].load(RELAXED) == 0) return;
    std::lock_guard g(state_lock_);
    for (uint64_t address : state_.meeting(system, system + std::max<size_t>(len, 1))) {
        state_.release(address);
        add(RELEASED, 1);
    }
}

// ---- finding

// The host copy object of the buffer that holds address, a piece's address
// (shadow's found, before anything else); none outside the range or in a
// slot with no buffer. file and line: the asker (diagnostics).
ShadowRef pieces_answer(uint64_t address, [[maybe_unused]] std::string_view file, [[maybe_unused]] uint32_t line) {
    if (!pieces_holds(address)) return {};
    ShadowRef shadow;
    {
        std::shared_lock g(shadows_lock_);
        size_t slot = slot_of(address);
        if (slot >= shadows_.size()) return {};
        shadow = shadows_[slot];
    }
#ifdef VICIOUS_DIAGNOSTICS
    answered_.note(file, line, 1);
    std::lock_guard g(state_lock_);
    if (Piece* p = state_.at_mut(address)) p->bound = true;
#endif
    return shadow;
}

#ifdef VICIOUS_DIAGNOSTICS
// An address of the arena reached the card with no piece behind it (shadow's
// found): answered as any title memory, and counted with its asker.
void pieces_arena_asked(uint64_t address, std::string_view file, uint32_t line) {
    arena_askers_.note(file, line, 1);
    std::lock_guard g(first_arena_lock_);
    if (first_arena_.size() < 8 &&
        std::find(first_arena_.begin(), first_arena_.end(), address >> 16) == first_arena_.end())
        first_arena_.push_back(address >> 16);
}
#endif

// The system copy of piece address address: where the CPU finds the bytes the
// piece was made from. None for an address with no live piece.
std::optional<uint64_t> pieces_system(uint64_t address) {
    if (!pieces_holds(address)) return std::nullopt;
    std::lock_guard g(state_lock_);
    auto* e = state_.at(address);
    if (!e) return std::nullopt;
    return uint64_t(e->second.system) + (address - e->first);
}

// Where the layer reads the bytes at `at` (an address it was given): a piece's
// system copy for a piece's address (counted by reader, and apart where a
// program was declared to write the piece: its bytes on the card are not the
// system copy's), else at.
uint64_t pieces_readable(uint64_t at, PieceReader reader) {
    if (!pieces_holds(at)) return at;
    std::lock_guard g(state_lock_);
    auto* e = state_.at(at);
    if (!e) {
        add(READ_NO_PIECE, 1);
        return at;
    }
    add(READS + size_t(reader), 1);
    if (e->second.written) add(READS_WRITTEN + size_t(reader), 1);
    return uint64_t(e->second.system) + (at - e->first);
}

// pieces_readable for a piece no program was declared to write: none for the
// address of one that was (its bytes on the card are not the system copy's).
std::optional<uint64_t> pieces_readable_unwritten(uint64_t at, PieceReader reader) {
    if (!pieces_holds(at)) return at;
    std::lock_guard g(state_lock_);
    auto* e = state_.at(at);
    if (!e) {
        add(READ_NO_PIECE, 1);
        return at;
    }
    if (e->second.written) return std::nullopt;
    add(READS + size_t(reader), 1);
    return uint64_t(e->second.system) + (at - e->first);
}

// Shaders were declared to write [address, address + len), piece addresses
// (Shadow::gpu_writes): the piece is the GPU's from now on. Counted by asker,
// kind and bind.
void pieces_gpu_written(uint64_t address, [[maybe_unused]] uint64_t len, [[maybe_unused]] std::source_location where) {
    std::unique_lock g(state_lock_);
    Piece* p = state_.at_mut(address);
    if (!p) {
        add(WRITES_NO_PIECE, 1);
        return;
    }
    p->written = true;
#ifdef VICIOUS_DIAGNOSTICS
    writers_.note(where.file_name(), where.line(), 1);
    add(WRITES + size_t(p->kind), 1);
    add(WRITE_BYTES, len);
    uint16_t bind = p->bind;
    g.unlock();
    std::lock_guard b(write_binds_lock_);
    write_binds_[bind]++;
#endif
}

// A write at a piece's address is refused: counted, the first of each kind
// said.
void pieces_refused(PieceRefused what, uint64_t at, uint64_t len) {
    static constexpr const char* REFUSALS[3] = {"post-build sizes", "list writes", "title copies in memory"};
    size_t i = std::min<size_t>(size_t(what), 2);
    add(REFUSED_WRITES + i, 1);
    static std::once_flag said[3];
    std::call_once(said[i], [&] {
        logf(Level::Warn, TARGET,
             "pieces: a write of the layer's own at a piece's address is refused ({}; said once per kind, counted) "
             "at={:#x} len={}",
             REFUSALS[i], at, len);
    });
}

// A write of ours into [at, at + len) that meets a live piece's system copy
// is counted (none expected: the piece does not see it). Diagnostics only.
void pieces_ours([[maybe_unused]] size_t at, [[maybe_unused]] size_t len, [[maybe_unused]] PieceOurs kind) {
#ifdef VICIOUS_DIAGNOSTICS
    if (range_[1].load(RELAXED) == 0 || !vicious_gpu_pager_in_arena(at, std::max<size_t>(len, 1))) return;
    bool meets = false;
    {
        std::lock_guard g(state_lock_);
        meets = !state_.meeting(at, at + std::max<size_t>(len, 1)).empty();
    }
    if (meets) add(OURS + std::min<size_t>(size_t(kind), 1), 1);
#endif
}

// The compute graph's source object object (gbuf_uav_alias_slot_create_q,
// replaced by the front end) asks for size bytes over its buffer: its piece's
// address, the memory the title's new buffer is made at. None (counted) for a
// source with no piece; a size past the piece's end is counted and the
// piece's address given.
std::optional<uint64_t> pieces_alias_source(size_t object, uint64_t size) {
    if (range_[1].load(RELAXED) == 0) return std::nullopt;
    std::lock_guard g(state_lock_);
    auto it = state_.by_object.find(object);
    if (it == state_.by_object.end()) {
        add(ALIAS_NO_PIECE, 1);
        return std::nullopt;
    }
    uint64_t address = it->second;
    if (auto* e = state_.at(address); e && address - e->first + size > e->second.len) add(ALIAS_PAST_END, 1);
    return address;
}

// The ray-tracing input reads the 32 bytes before the vertex buffer at vb
// from header (rt): counted when vb is a piece's and the header lies outside
// that piece (the format's header is shorter than the input reads).
void pieces_header([[maybe_unused]] uint64_t header, [[maybe_unused]] uint64_t vb) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!pieces_holds(vb)) return;
    std::lock_guard g(state_lock_);
    auto* a = state_.at(header);
    auto* b = state_.at(vb);
    if (!(a && b && a->first == b->first)) add(HEADER_OUTSIDE, 1);
#endif
}

// The rectangle expansion found a piece's system copy gone at submission
// (draw): its vertices were zeroed.
void pieces_rects_gone() { add(RECTS_GONE, 1); }

// The copies a submission sent up (Host::pieces_send): their count and bytes.
void pieces_sent(uint64_t n, uint64_t bytes) {
    add(UPLOADED, n);
    add(UPLOADED_BYTES, bytes);
}

#ifdef VICIOUS_DIAGNOSTICS
// The frame lines, with the range open (copystat's).
void pieces_report(double frames) {
    if (range_[1].load(RELAXED) == 0) return;
    std::array<uint64_t, COUNTS> c{};
    for (size_t i = 0; i < COUNTS; i++) c[i] = frame_[i].exchange(0, RELAXED);
    auto per = [&](size_t i) { return double(c[i]) / frames; };
    auto mb = [&](size_t i) { return double(c[i]) / 1e6 / frames; };
    size_t live = 0, large = 0, own = 0, resting = 0;
    uint64_t live_bytes = 0, waiting = 0;
    // What the live pieces would hold with memory in steps of each size: the
    // steps any piece lies on (the pieces are in address order).
    constexpr uint64_t STEPS[4] = {64 << 10, 256 << 10, 1 << 20, 4 << 20};
    std::array<uint64_t, 4> on_steps{};
    {
        std::lock_guard g(state_lock_);
        live = state_.pieces.size();
        for (const auto& [a, p] : state_.pieces) live_bytes += p.len;
        for (const auto& [slot, b] : state_.buffers) (b.free ? large : own)++;
        resting = state_.resting.size();
        {
            std::lock_guard w(waiting_.lock);
            waiting = waiting_.bytes;
        }
        std::array<uint64_t, 4> next{};
        for (const auto& [address, p] : state_.pieces) {
            for (size_t i = 0; i < 4; i++) {
                uint64_t step = STEPS[i];
                uint64_t first = std::max(address / step, next[i]);
                uint64_t end = (address + p.len + step - 1) / step;
                if (end > first) {
                    on_steps[i] += (end - first) * step;
                    next[i] = end;
                }
            }
        }
    }
    logf(Level::Debug, TARGET,
         "  pieces per frame: made {:.2f} placed, {:.2f} vertex copies, {:.2f} other ({:.2f} MB, {:.2f} ms on the "
         "making threads); vertex copies' fills {:.2f} ({:.3f} MB), fills with no piece {:.2f}; copies sent up {:.2f} "
         "({:.2f} MB); released by the allocator {:.2f}, at their object's end {:.2f} (ends of objects in the arena "
         "with no piece {:.2f}), at their object's making again {:.2f}; spaces free again once the submissions started "
         "at their release finished {:.2f}; buffer objects made over bytes a live piece has {:.2f} ({:.3f} MB of such "
         "bytes); large buffers made {:.3f}, own buffers made {:.3f}; now {} pieces ({} MB), {} large buffers, {} own "
         "buffers, {} spaces waiting, {:.1f} MB up waiting; refused (served from title memory) {}: no slot {}, no "
         "buffer {}; upload memory refused {}, reads not all there {}, waits for upload memory {:.2f} ({:.2f} gave up "
         "after 1 s)",
         per(MADE), per(MADE + 1), per(MADE + 2), mb(MADE_BYTES), double(c[MADE_US]) / 1e3 / frames, per(FILLS),
         mb(FILL_BYTES), per(FILLS_NO_PIECE), per(UPLOADED), mb(UPLOADED_BYTES), per(RELEASED), per(ENDED),
         per(ENDED_NO_PIECE), per(REMADE), per(SETTLED), per(OVER_LIVE), mb(OVER_BYTES), per(LARGE_MADE),
         per(OWN_MADE), live, live_bytes >> 20, large, own, resting, double(waiting) / 1e6, c[REFUSED], c[NO_SLOT],
         c[NO_BUFFER], c[NO_UPLOAD], c[UNREADABLE], per(WAITS), per(WAIT_TIMEOUTS));
    // tier, buffers, reserved, held, mapped, whole, refused, maps, unmaps.
    uint64_t n[9] = {};
    vicious_gpu_sparse_counts(SPARSE_GEOMETRY, n);
    auto mib = [](uint64_t b) { return double(b) / double(1 << 20); };
    logf(Level::Debug, TARGET,
         "  pieces, the large buffers as reserved buffers with memory where pieces lie (tiled resources tier {}; from "
         "tier 2): {} alive ({:.0f} MB reserved, {:.1f} MB with memory in {} chunks mapped); per frame: chunks mapped "
         "{:.2f}, unmapped {:.2f}; since the start: pieces refused for "
         "want of a chunk's memory {} (expected 0), large buffers made whole instead {}; the live pieces lie on {:.0f} "
         "MB in steps of 64 KiB, {:.0f} of 256 KiB, {:.0f} of 1 MiB, {:.0f} of 4 MiB (own buffers with them)",
         n[0], n[1], mib(n[2]), mib(n[3]), n[4], double(n[7]) / frames, double(n[8]) / frames, n[6],
         n[5], mib(on_steps[0]), mib(on_steps[1]), mib(on_steps[2]), mib(on_steps[3]));
    auto [answered, answerers] = answered_.take(frames);
    auto [arena, arena_askers] = arena_askers_.take(frames);
    std::vector<uint64_t> first;
    {
        std::lock_guard g(first_arena_lock_);
        first.swap(first_arena_);
    }
    std::string blocks;
    for (size_t i = 0; i < first.size(); i++) blocks += std::format("{}{:#x}", i ? ", " : "", first[i] << 16);
    logf(Level::Debug, TARGET,
         "  pieces per frame, lookups answered from pieces {:.0f} ({}; a bind kept by a draw's memo or a staged view "
         "asks once); arena addresses with no piece answered as title memory {:.1f} ({}; the first blocks: {})",
         answered, answerers, arena, arena_askers, blocks);
    auto [writes, writers] = writers_.take(frames);
    std::map<uint16_t, uint64_t> binds;
    {
        std::lock_guard g(write_binds_lock_);
        binds.swap(write_binds_);
    }
    std::string by_kind, by_bind;
    for (size_t i = 0; i < 3; i++) by_kind += std::format("{}{} {:.2f}", i ? ", " : "", KINDS[i], per(WRITES + i));
    for (const auto& [b, k] : binds) by_bind += std::format("{}{:#x} {:.2f}", by_bind.empty() ? "" : ", ", b, double(k) / frames);
    logf(Level::Debug, TARGET,
         "  pieces per frame, shader writes declared into pieces {:.2f} ({}; {:.2f} MB), by kind {}, by bind {}; into "
         "the range with no piece {:.2f}",
         writes, writers, mb(WRITE_BYTES), by_kind, by_bind, per(WRITES_NO_PIECE));
    static constexpr const char* READERS[6] = {"fills",         "constant views", "rectangles",
                                               "vertex headers", "packed indices", "maps"};
    static constexpr const char* REFUSALS[3] = {"post-build sizes", "list writes", "title copies in memory"};
    std::string reads, reads_written, refusals;
    for (size_t i = 0; i < 6; i++) {
        reads += std::format("{}{} {:.2f}", i ? ", " : "", READERS[i], per(READS + i));
        reads_written += std::format("{}{} {:.2f}", i ? ", " : "", READERS[i], per(READS_WRITTEN + i));
    }
    for (size_t i = 0; i < 3; i++) refusals += std::format("{}{} {:.2f}", i ? ", " : "", REFUSALS[i], per(REFUSED_WRITES + i));
    logf(Level::Debug, TARGET,
         "  pieces per frame, the layer's reads at a piece's address, from its system copy: {}; of pieces a program was "
         "declared to write (the card's bytes differ): {}; at an address of the range with no piece {:.2f}; rectangles "
         "whose system copy was gone at submission (not drawn) {:.2f}; writes of ours refused (expected 0): {}; writes "
         "of ours into a live piece's system copy (expected 0): bottom-of-pipe {:.2f}, title copies {:.2f}",
         reads, reads_written, per(READ_NO_PIECE), per(RECTS_GONE), refusals, per(OURS), per(OURS + 1));
    std::string bits;
    for (size_t bit = 0; bit < 16; bit++) {
        uint64_t k = bind_bits_[bit].exchange(0, RELAXED);
        if (k > 0) bits += std::format("{}{:#x} {:.2f}", bits.empty() ? "" : ", ", 1u << bit, double(k) / frames);
    }
    logf(Level::Debug, TARGET,
         "  pieces per frame, the title's premises: pieces made by bind bit {}; with a vertex or index bit and the "
         "constant-buffer bit {:.2f} (expected 0); vertex copies filled again after a lookup answered from them {:.2f} "
         "(expected 0); ray-tracing vertex headers outside the vertex buffer's piece {:.2f}; compute graph sources with "
         "no piece {:.2f}, asking past their piece's end {:.2f}",
         bits.empty() ? std::string("none") : bits, per(VERTEX_CONSTANT), per(FILLED_BOUND), per(HEADER_OUTSIDE),
         per(ALIAS_NO_PIECE), per(ALIAS_PAST_END));
    std::array<uint64_t, 4> over{};
    for (size_t i = 0; i < 4; i++) over[i] = over_[i].load(RELAXED);
    if (over[0] || over[1] || over[2] || over[3]) {
        logf(Level::Debug, TARGET,
             "  pieces, buffer objects made over bytes of a live piece since the start: over the same bytes, the first "
             "object's header as it was made {}, changed {}; over other bytes that meet them, as it was made {}, "
             "changed {}",
             over[0], over[1], over[2], over[3]);
        std::vector<std::string> named;
        {
            std::lock_guard g(over_named_lock_);
            named.swap(over_named_);
        }
        for (const std::string& line : named)
            logf(Level::Debug, TARGET, "  pieces, a buffer object made over bytes of a live piece: {}", line);
    }
}
#endif

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// The front end's, the host's and the other modules' calls.
void vicious_gpu_pieces_open(size_t base, size_t len) { pieces_open(base, len); }
void vicious_gpu_pieces_not_reserved(size_t len) { pieces_not_reserved(len); }
int32_t vicious_gpu_pieces_holds(uint64_t at) { return pieces_holds(at) ? 1 : 0; }
void vicious_gpu_pieces_classes(size_t placed, size_t vertex) { pieces_classes(placed, vertex); }
// 1 with the piece's address in *out; 0 none.
int32_t vicious_gpu_pieces_make(size_t object, size_t vtable, size_t system, size_t len, uint16_t bind, uint64_t* out) {
    auto r = pieces_make(object, vtable, system, len, bind);
    if (!r) return 0;
    *out = *r;
    return 1;
}
void vicious_gpu_pieces_unmade(uint64_t address) { pieces_unmade(address); }
void vicious_gpu_pieces_ended(size_t object, size_t system) { pieces_ended(object, system); }
void vicious_gpu_pieces_released(size_t system, size_t len) { pieces_released(system, len); }
int32_t vicious_gpu_pieces_system(uint64_t address, uint64_t* out) {
    auto r = pieces_system(address);
    if (!r) return 0;
    *out = *r;
    return 1;
}
uint64_t vicious_gpu_pieces_readable(uint64_t at, uint8_t reader) {
    return pieces_readable(at, PieceReader(reader));
}
void vicious_gpu_pieces_ours(size_t at, size_t len, uint8_t kind) { pieces_ours(at, len, PieceOurs(kind)); }
int32_t vicious_gpu_pieces_alias_source(size_t object, uint64_t size, uint64_t* out) {
    auto r = pieces_alias_source(object, size);
    if (!r) return 0;
    *out = *r;
    return 1;
}

}  // extern "C"
