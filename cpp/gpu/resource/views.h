// The resource layer's view modules (roadmap 6.6): buffer objects
// of the two CPU-written heaps (bufobj.cpp, with its creations seen, its
// watched rings and its check), the view table's hold switches
// (viewhold.cpp), placed texture and buffer views read as null
// (nullviews.cpp), buffer views by byte offset (byteviews.cpp), the title's
// views of its physical pages (titleviews.cpp) and buffer views a program
// moves 16-bit halves through (halves.cpp).
//
// Names: free functions are <module>_<function>; the types carry their
// module's name (BufObject, SeenDesc, ViewHoldSite ...) so they sit beside
// resource.h's in the same namespace.
#pragma once

#include <windows.h>

#include <d3d12.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "bridge/gpuviews.h"
#include "gpu/common.h"

namespace vicious::gpu::resource {

// writers.cpp DEPTH: the frames of a creation chain kept.
constexpr size_t VIEWS_CHAIN_DEPTH = VICIOUS_GPU_WRITERS_DEPTH;
using Chain = std::array<uint64_t, VIEWS_CHAIN_DEPTH>;

// A text as the log prints a string field (`field="..."`): quoted, with
// its escapes.
std::string views_quoted(std::string_view text);

// =====================================================================
// bufobj: buffer objects of the write-combined and coherent heaps that the
// CPU writes and the GPU only reads ("uploaded"). The class's rules, what is
// done with an object and how it leaves the class are said at the top of
// bufobj.cpp.
// =====================================================================

// The heap an object of the class lies in.
enum class BufHeap : uint8_t { WcHeap = 0, Coherent = 1 };

// Why a candidate (a creation that allocated its memory, or one on borrowed
// memory in the two heaps) is not in the class.
enum class BufOut : uint8_t {
    // A GPU-write bind (0x80, 0x104, 0x108).
    GpuWrite = 0,
    // Marked "the CPU reads this" (a readback ring).
    Readback = 1,
    // Memory outside the two heaps, or partly outside.
    Elsewhere = 2,
    // Borrowed memory another registered buffer or object holds (an alias:
    // the bytes are that one's, its events say when they change).
    Over = 3,
    // Borrowed memory the API made a resource for inside the creation
    // (registered as a mirrored buffer, as before).
    Api = 4,
    // A readback object (copyback's readbacks): the readback mark and a
    // GPU-write bind, the GPU's from its creation.
    ReadbackObject = 5,
};
constexpr size_t BUF_OUTS = 6;
// The reasons in words (the report's and the creations' words).
inline constexpr std::array<std::string_view, BUF_OUTS> BUF_OUT_WORDS = {
    "a GPU-write bind",
    "the readback mark",
    "memory partly outside the two heaps",
    "over memory another registered buffer holds",
    "an API resource made for it",
    "a readback object (the GPU's, copied back behind its writers)",
};

// Why an object left the class.
enum class BufLeave : uint8_t {
    // A read lock on it (the CPU reads GPU output there).
    ReadLock = 1,
    // A list declares shader writes to its copy.
    ShaderWrites = 2,
    // A copy of the title's (buffer copy, read back) names it as the
    // destination, or a bottom-of-pipe write lands in it.
    CopyDest = 3,
    // A write of the layer's into its title memory (a copy-back of a
    // mirrored copy over it, a title copy done in title memory).
    LayerWrite = 4,
};
constexpr size_t BUF_LEAVES = 4;

// What a close of a write lock did with the object's bytes.
enum class BufClosed : uint8_t {
    // They went up to its copy.
    Sent,
    // No copy yet: its first use reads title memory.
    BeforeUse,
};

// Why an object's bytes went up.
enum class BufSent : uint8_t {
    // Its first use.
    First,
    // A write lock closed.
    Close,
};

// What an address the miss count found is.
enum class BufMiss : uint8_t {
    // Begun inside a registered buffer and ending beyond it.
    Crossing = 0,
    // Nothing known.
    Unknown = 1,
};
constexpr size_t BUF_MISSES = 2;

// A buffer object of the class (or one that left it), counted: the mirror's
// C++ and the handles each hold counts (retain / release); the last
// release frees it.
class BufObject {
public:
    BufObject(size_t start, size_t len, uint16_t bind, uint16_t mem_flags, BufHeap heap, bool by_api, bool borrowed);
    BufObject(const BufObject&) = delete;
    BufObject& operator=(const BufObject&) = delete;

    void retain() const { refs_.fetch_add(1, std::memory_order_relaxed); }
    void release() const;

    // Whether it is in the class still.
    bool in_class() const { return left.load(std::memory_order_relaxed) == 0; }
    // Whether a write lock on it is open now.
    bool lock_open() const { return open.load(std::memory_order_relaxed) > 0; }
    // It leaves the class for `why` (the first reason only): counted, said
    // once per reason and creation chain, and the staged views over it are
    // made again at their next use (the descriptor stage), whose lookup
    // gives them its mirrored copy.
    void leave(BufLeave why) const;
    // Diagnostics: why it left the class, in words (empty: in it).
    std::string_view left_words() const;
    // Its copy is made: the first use.
    void first_use() const { used.store(true, std::memory_order_relaxed); }

    const size_t start;
    const size_t len;
    const uint16_t bind;
    const uint16_t mem_flags;
    const BufHeap heap;
    // Registered by the API's creation inside the title's call.
    const bool by_api;
    // Its memory is the caller's (the creation's memory field), not
    // allocated by the creation: its release is seen at gbuf_release, which
    // names it, not at gbuf_release_parts.
    const bool borrowed;
    // 0 while in the class, else the BufLeave it left by.
    mutable std::atomic<uint8_t> left{0};
    // Write locks open on it now.
    mutable std::atomic<uint32_t> open{0};
    // Lock openings, closes and uploads so far (the check's generation).
    mutable std::atomic<uint64_t> events{0};
    // Its copy was made (its first use).
    mutable std::atomic<bool> used{false};
#ifdef VICIOUS_DIAGNOSTICS
    // The title's frames above the creation.
    Chain chain{};
    // The check's hash of its title bytes and the events it was taken at;
    // none inside when its bytes could not be read.
    mutable std::mutex check_lock;
    mutable std::optional<std::pair<uint64_t, std::optional<uint64_t>>> check;
#endif

private:
    mutable std::atomic<uint32_t> refs_{1};
};

// One count of a BufObject.
class BufRef {
public:
    BufRef() = default;
    // adopt: take over a count the caller holds (else take one).
    explicit BufRef(const BufObject* p, bool adopt = true) : p_(p) {
        if (p_ && !adopt) p_->retain();
    }
    BufRef(const BufRef& o) : p_(o.p_) {
        if (p_) p_->retain();
    }
    BufRef(BufRef&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    BufRef& operator=(BufRef o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~BufRef() {
        if (p_) p_->release();
    }
    const BufObject* get() const { return p_; }
    const BufObject* operator->() const { return p_; }
    const BufObject& operator*() const { return *p_; }
    explicit operator bool() const { return p_ != nullptr; }
    // Gives the count up with the pointer.
    const BufObject* take() { return std::exchange(p_, nullptr); }

private:
    const BufObject* p_ = nullptr;
};

// A new object over [start, start + len) of `heap`, with the creator's bind
// and mem_flags; by_api: the API's creation inside the title's call
// registers it; borrowed: its memory is the caller's.
BufRef bufobj_new(size_t start, size_t len, uint16_t bind, uint16_t mem_flags, BufHeap heap, bool by_api,
                  bool borrowed);
// Whether any object was registered.
bool bufobj_any();
// Another title buffer is registered over [start, start + len), which an
// object of the class's entry covers: two entries answer for its bytes
// (counted, must be 0; said once).
void bufobj_registered_over(size_t start, size_t len);
// The class's rule for a creation that allocated [start, start + len) with
// these bind flags and mem_flags: the heap it lies in, or why it is left out.
struct BufDecided {
    bool ok = false;
    BufHeap heap = BufHeap::WcHeap;
    BufOut out = BufOut::GpuWrite;
};
BufDecided bufobj_decide(uint16_t bind, uint16_t mem_flags, size_t start, size_t len);
// The part of the rule the flags decide alone: why they leave it out, if
// they do.
inline std::optional<BufOut> bufobj_flags_out(uint16_t bind, uint16_t mem_flags) {
    if ((bind & 0x80) != 0 || bind == 0x104 || bind == 0x108) return BufOut::GpuWrite;
    if (((mem_flags >> 3) & 2) != 0) return BufOut::Readback;
    return std::nullopt;
}
// A candidate of the class was left out for `why` (counted).
void bufobj_left_out(BufOut why);
// The title's creation of `object` returned true: it is in the registry from
// now on, in place of any other object over its bytes (one whose release was
// not seen: counted, must be 0), which are returned for the caller to let
// their entries go. The check takes its first hash.
std::vector<BufRef> bufobj_created(const BufRef& object);
// Another creation that allocated [start, start + len) and is not of the
// class: objects still registered over it (releases not seen) are taken out
// (counted with bufobj_created's) and returned.
std::vector<BufRef> bufobj_allocated_over(size_t start, size_t len);
// Whether a registered object, in the class or not, shares a byte with
// [start, start + len).
bool bufobj_meets(size_t start, size_t len);
// The title's creation of `object` on borrowed memory returned true: it is
// in the registry from now on, unless another object holds a byte of its
// memory (false: nothing is let go, the memory has a live owner). The check
// takes its first hash.
bool bufobj_created_borrowed(const BufRef& object);
// A creation on borrowed memory in the two heaps was left out for `why`
// (counted).
void bufobj_borrowed_out(BufOut why);
// The release of the object at `start` (gbuf_release_parts, memory the
// buffer owned): out of the registry (returned). An object on borrowed
// memory there stays (its own release is bufobj_released_borrowed).
BufRef bufobj_released(size_t start);
// The release of a buffer on borrowed memory at `start` (gbuf_release): the
// object on borrowed memory there, if any, out of the registry (returned).
BufRef bufobj_released_borrowed(size_t start);
// The object at `start`, in the class or not.
BufRef bufobj_at(size_t start);
// The object holding `address`, in the class or not.
BufRef bufobj_holding(size_t address);
// Whether all of [at, at + len) lies in one object of the class.
bool bufobj_in_one(size_t at, size_t len);
// The objects of the class sharing a byte with [at, at + len) leave it for
// `why`.
void bufobj_leave_over(size_t at, size_t len, BufLeave why);
// The layer is about to write title memory [at, at + len) (a copy-back, a
// title copy carried out in title memory): the objects of the class there
// leave it.
void bufobj_layer_writes(size_t at, size_t len);
// A list of the title's names [at, at + len) as a copy's destination, or a
// bottom-of-pipe write lands there: the objects of the class there leave it
// before the copy is recorded, so the copy finds their mirrored copies.
void bufobj_destination(size_t at, size_t len);
// A write lock (any mode but read) was opened on `object` (tex_lock returned
// true).
void bufobj_lock_opened(const BufObject& object);
// Write locks opened on objects so far. Read before an object's lock_open:
// that shows every lock this count includes. While it stands, no lock on any
// object opened, so one open now was open since the count was read: a list's
// ask of an object's copy since then saw it open and noted the use (the
// host list's note_open_use). This is how a table's entry of an object's
// copy is asked once per list and again only after a lock opens (draw's
// Seen).
uint64_t bufobj_opened();
// A write lock on `object` closes (tex_unlock at entry): whether one was
// seen open.
bool bufobj_lock_closing(const BufObject& object);
// A close of a write lock on `object` was handled.
void bufobj_closed(const BufObject& object, BufClosed how);
// `object`'s bytes, `bytes` (read from title memory now), go up to its copy
// for `why` (counted; the check takes their hash).
void bufobj_sent(const BufObject& object, BufSent why, std::span<const uint8_t> bytes);
// A list of a program that stores by address declared every copy in the
// by-address directory written, and one is an object's (memory): not acted
// on, counted.
void bufobj_directory_declared();
// An upload of `object` at a submission is an event of its bytes (the
// check's generation moves with it).
void bufobj_lock_event(const BufObject& object);
// An object's bytes went up at the submission of a list that used it under
// an open write lock (counted).
void bufobj_sent_at_submission(uint64_t bytes);
// An upload of an object's bytes found no upload memory (counted).
void bufobj_no_upload();
// An upload arena was made (the shadow's upload memory), or an upload over
// an arena's piece got a buffer of its own (counted).
void bufobj_upload_memory(bool arena, uint64_t bytes);
#ifdef VICIOUS_DIAGNOSTICS
// Whether [address, address + len) is an ask the miss count takes: the
// address in one of the two heaps.
bool bufobj_counts_miss(size_t address);
// An ask for [address, address + len) made at `file:line` found no
// registered object; `what` the address is. Counted; the first of each pair
// said with its address. `file` is static (a source_location's).
void bufobj_missed(size_t address, size_t len, std::string_view file, uint32_t line, BufMiss what);
// A list used `object` while a write lock on it was open (once per list and
// object: the host list's note_open_use).
void bufobj_used_open(const BufObject& object);
// A list that used `objects` under open locks is being submitted: those
// whose lock is open still are counted (must be 0).
void bufobj_submitting(std::span<const BufObject* const> objects);
// The check: the first 8 bytes of the BLAKE3 hash of `bytes`, little-endian.
uint64_t bufobj_check_hash(std::span<const uint8_t> bytes);
// `object`'s title bytes are as its last event left them: hashed now.
void bufobj_check_now(const BufObject& object);
// `bytes`, read from `object`'s title memory just now, went up.
void bufobj_check_sent(const BufObject& object, std::span<const uint8_t> bytes);
// The same, once a frame, from a submission: on the check's own thread when
// VICIOUS_BUFOBJ_CHECK_THREAD is on (unless 0), else here.
void bufobj_check_frame();
// The frame lines (wcheap's report).
void bufobj_report(double frames);

// ---- bufobj::seen: every creation seen in the two heaps (diagnostics) ----

// What became of a creation: kind 0 an object of the class in heap `arg`,
// 1 left out for BufOut `arg`, 2 no class (a texture), 3 no class (not
// decided).
struct SeenVerdict {
    uint8_t kind = 3;
    uint8_t arg = 0;
    static SeenVerdict registered(BufHeap heap) { return {0, uint8_t(heap)}; }
    static SeenVerdict out(BufOut why) { return {1, uint8_t(why)}; }
    static SeenVerdict texture() { return {2, 0}; }
    static SeenVerdict undecided() { return {3, 0}; }
    auto operator<=>(const SeenVerdict&) const = default;
};
std::string seen_verdict_words(SeenVerdict verdict, bool borrowed);

// A creation seen in the two heaps, as the finders (askwhy, writers) name it.
struct SeenDesc {
    size_t start = 0;
    size_t len = 0;
    bool borrowed = false;
    SeenVerdict verdict;
    // Bind flags, mem_flags, a ring member (none: not read).
    std::optional<std::tuple<uint16_t, uint16_t, bool>> flags;
    Chain chain{};
    bool operator==(const SeenDesc&) const = default;
};
// Its bind, mem_flags with the GPU's kind and the readback mark, a ring
// member, what became of it, its creator: everything but start and size.
std::string seen_kind_words(const SeenDesc& d);
// As seen_kind_words, with its start and size first.
std::string seen_words(const SeenDesc& d);
// A creation of [start, start + len) in the two heaps returned true;
// `object`: the object of the class it made (its chain is taken from it).
void seen_seen(size_t start, size_t len, bool borrowed, SeenVerdict verdict, const BufObject* object);
// The innermost creation holding `address` (the smallest), if any.
std::optional<SeenDesc> seen_holding(size_t address);
// The creations sharing a byte with [from, to), by start (at most `most`;
// the count of all of them).
std::pair<std::vector<SeenDesc>, size_t> seen_meeting(size_t from, size_t to, size_t most);
// Bytes of [from, to) by the innermost creation holding each (none: in
// none), in address order.
std::vector<std::tuple<size_t, size_t, std::optional<SeenDesc>>> seen_pieces(size_t from, size_t to);
// The buffer at `start` was released (borrowed: its memory was the
// caller's): its records go.
void seen_gone(size_t start, bool borrowed);
// An ask for [address, end) in the two heaps found no registered object:
// counted by the creation it falls in.
void seen_missed(size_t address, size_t end);
void seen_report();

// ---- bufobj::rings: the two rings locked across the render frame ----

struct RingWatch {
    std::optional<uint32_t> tls_index;
    size_t flags_at = 0;
    uint8_t flags_mask = 0;
    size_t live_counter = 0;
    size_t snapshot_counter = 0;
};
// Where the thread state is (wcheap's watch_rings).
void rings_watch(const RingWatch& watch);
// Whether `frame` lies in the title's image (none: not known).
std::optional<bool> rings_in_title(uint64_t frame);
// A chain as the lines print it.
std::string rings_chain_words(const Chain& chain);
// A write lock on the watched ring whose global is at image offset `name`
// opened on this thread.
void rings_opened(size_t name, size_t ring, std::optional<uint8_t> member, const std::array<size_t, 3>& members,
                  uint8_t count, uint64_t counter);
// A list's first use of `object` under an open write lock: an ask for `asked`
// bytes at `address` (`kept` of them inside the object's copy), made by
// `who`.
void rings_used(const BufObject& object, uint64_t address, uint64_t asked, uint64_t kept, std::string_view who);
void rings_report();
#endif

// =====================================================================
// viewhold: switches over the view table's record-key lock
// (VICIOUS_VIEW_HOLD, VICIOUS_VIEW_OUTSIDE_LOCK, VICIOUS_TEX_BEFORE_LOCK);
// what each does is said at the top of viewhold.cpp.
// =====================================================================

// Where the lock is held.
enum class ViewHoldSite : uint32_t {
    // make_from for a draw.
    MakeDraw = 0,
    // make_from at the title's write of a record (or another write).
    MakeWrite = 1,
    // make_from from a submission's drain.
    MakeDrain = 2,
    // unmake_shown.
    Unmake = 3,
    // apart (a write of a slot's record).
    Apart = 4,
};

// The parts of a hold inside make_from (viewhold_mark).
enum class ViewHoldPart : uint32_t {
    Record = 0,
    Freed = 1,
    Registry = 2,
    Buffers = 3,
    Waiting = 4,
    Texture = 5,
    View = 6,
    Keep = 7,
    Null = 8,
    Fetch = 9,
    Device = 10,
};

// Parts of a buffer copy's fetch (mirror::ViewHold, in its order).
enum class ViewHoldFetchPart : uint32_t {
    TableRead = 0,
    TableWrite = 1,
    Create = 2,
    Card = 3,
    UploadAlloc = 4,
    Copy = 5,
    WindowsLock = 6,
    FedLock = 7,
};
constexpr size_t VIEWHOLD_NS_SUB = 8;

// The view a making made, for the detail of a long hold.
using ViewMade = vicious_gpu_view_made;
constexpr uint8_t VIEWHOLD_VK_CBV = 1, VIEWHOLD_VK_SRV_BUFFER = 2, VIEWHOLD_VK_SRV_TEXTURE = 3,
                  VIEWHOLD_VK_UAV_BUFFER = 4, VIEWHOLD_VK_UAV_TEXTURE = 5, VIEWHOLD_VK_SAMPLER = 6;
constexpr uint8_t VIEWHOLD_SRC_BUFFER_COPY = 1, VIEWHOLD_SRC_TEXTURE_COPY = 2, VIEWHOLD_SRC_HOST_RESOURCE = 3,
                  VIEWHOLD_SRC_TWIN = 4, VIEWHOLD_SRC_GRID = 5, VIEWHOLD_SRC_PLACED = 6;

// VICIOUS_VIEW_HOLD set (report or cpu).
bool viewhold_hold_on();
// VICIOUS_VIEW_OUTSIDE_LOCK: 0 off, 1 report, 2 verify, 3 on (1).
uint8_t viewhold_outside_mode();
// VICIOUS_VIEW_OUTSIDE_LOCK=verify|1: fetch ahead of the lock.
bool viewhold_outside_ahead();
// VICIOUS_TEX_BEFORE_LOCK: 0 off, 1 report, 2 on (1).
uint8_t viewhold_before_mode();
// VICIOUS_TEX_BEFORE_LOCK=1: make ahead of the lock.
bool viewhold_before_lock();
// Any switch of this module is on (the sites keep a hold guard).
bool viewhold_any();

// The lock of a heap: its slot's stripe with stripes, else the whole one.
inline uint32_t viewhold_lock_of(bool striped, uint32_t index) { return striped ? (index & 63) : 64; }
// The slot of a record key in a thread's seen cache (1024 slots).
inline size_t viewhold_seen_slot(uint64_t key) {
    return size_t(((key ^ (key >> 29)) * 0x9E3779B97F4A7C15ull) >> (64 - 10));
}

// VICIOUS_VIEW_HOLD: the time just before a take of the view lock (ns past
// the base plus one; 0 off).
uint64_t viewhold_asking();
// The view lock (`lock`, viewhold_lock_of) is had at `site` (call right
// after the take; `asked` from viewhold_asking before it). False with every
// switch off; true with `out` filled, to end with viewhold_held_end.
bool viewhold_held(ViewHoldSite site, uint32_t lock, uint64_t asked, vicious_gpu_viewhold_guard* out);
void viewhold_held_end(const vicious_gpu_viewhold_guard& held);
// VICIOUS_VIEW_HOLD: the part of the hold now that ends here.
void viewhold_mark(ViewHoldPart part);
// Whether make should note the view it makes.
bool viewhold_wants_view();
void viewhold_view_made(const ViewMade& view);
void viewhold_view_source(uint8_t source);

// A fetch part under way, timed if this thread's sub-timers are on (the
// mirror's ViewHoldSub calls the C names below).
std::pair<uint64_t, uint64_t> viewhold_sub_kept(ViewHoldFetchPart part);
void viewhold_sub_kept_end(ViewHoldFetchPart part, uint64_t began, uint64_t cycles);
void viewhold_subs_on(bool on);
std::array<uint64_t, VIEWHOLD_NS_SUB> viewhold_subs_take();
// Whether this thread holds a view lock (with a guard).
bool viewhold_holding();
// Whether the copy table's takes are timed (VICIOUS_VIEW_HOLD).
bool viewhold_table_timed();
// A take of the copy table at `file:line` (`write`), held `ns`, is let go.
// `file` is static (a source_location's).
void viewhold_table_let_go(std::string_view file, uint32_t line, bool write, uint64_t ns);
// One fetch of a view making's resource, timed by part until ended.
bool viewhold_fetch_timer(vicious_gpu_viewhold_fetch* out);
void viewhold_fetch_end(const vicious_gpu_viewhold_fetch& fetch);

void viewhold_outside_skipped();
bool viewhold_ahead_seen(uint64_t key);
void viewhold_outside_fetched(uint64_t key, size_t id, uint64_t ns);
void viewhold_record_read(uint64_t key);
void viewhold_fetched(size_t id);
void viewhold_outside_clear();
// Inside texevents' with_registry, until ended.
bool viewhold_in_registry();
void viewhold_in_registry_end();
bool viewhold_time_make(bool unmade);
void viewhold_under_make(uint64_t ns, bool here, const D3D12_RESOURCE_DESC& desc, std::optional<uint64_t> bytes);
void viewhold_peeked(bool found);
void viewhold_ahead(size_t hosted, uint64_t ns, bool here);
void viewhold_used(size_t hosted);
void viewhold_kept(uint8_t why);
bool viewhold_ahead_check();
void viewhold_ahead_check_end();

// =====================================================================
// nullviews (diagnostics): placed texture views and buffer views stages read
// as null, and buffer views made, by how.
// =====================================================================

constexpr uint8_t NULLVIEWS_NO_ENTRY = 1, NULLVIEWS_OTHER_DESC = 2, NULLVIEWS_NO_MEMORY = 3, NULLVIEWS_REFUSED = 4,
                  NULLVIEWS_NOT_FILLED = 5, NULLVIEWS_OLD_NO_RESOURCE = 6, NULLVIEWS_OLD_NO_HOST = 7,
                  NULLVIEWS_OLD_REFUSED = 8, NULLVIEWS_CREATION = 9;
// Buffer views' whys from here on (descriptor host's buffer_null::NO_COPY).
constexpr uint8_t NULLVIEWS_BUF_FIRST = 10;
// descriptor host's buffer_null::STRUCTURED_OFF_16.
constexpr uint8_t NULLVIEWS_MISMATCH = 19;
constexpr size_t NULLVIEWS_REASONS = 21;
constexpr uint8_t NULLVIEWS_PATH_WRITTEN = 0, NULLVIEWS_PATH_DRAW = 1, NULLVIEWS_PATH_LIST = 2,
                  NULLVIEWS_PATH_ROOT = 3;
constexpr size_t NULLVIEWS_MADE_ON_GRID = 0, NULLVIEWS_MADE_ON_GRID_12 = 1, NULLVIEWS_MADE_AS_FLOAT = 2;
constexpr size_t NULLVIEWS_HOW_STRUCTURED_RAW = 0, NULLVIEWS_HOW_RAW = 4, NULLVIEWS_HOW_STRUCTURED_OFF_16 = 8,
                 NULLVIEWS_HOW_STRUCTURED_OTHER = 9, NULLVIEWS_HOW_TYPED = 10, NULLVIEWS_HOWS = 11;

// `why` if it is a buffer view's (NULLVIEWS_BUF_FIRST and after), else 0.
inline uint8_t nullviews_buffer_why(uint8_t why) { return why >= NULLVIEWS_BUF_FIRST ? why : 0; }
#ifdef VICIOUS_DIAGNOSTICS
void nullviews_made(uint8_t why);
void nullviews_made_null(uint8_t why);
void nullviews_path(uint8_t path);
void nullviews_clear();
uint8_t nullviews_last();
std::string_view nullviews_name(uint8_t why);
void nullviews_begin();
void nullviews_note(uint8_t why, uint8_t slot, uint32_t offset, const vicious_gpu_view_words& view);
void nullviews_root_made(std::string_view stage, std::string_view hash);
void nullviews_end(std::string_view stage, std::string_view hash);
void nullviews_line(double frames);
// BUFFER_HOW[unordered][how] and BUFFER_MADE[i] added `n` (the value before).
uint64_t nullviews_buffer_how(bool unordered, size_t how, uint64_t n);
uint64_t nullviews_buffer_made(size_t i, uint64_t n);
#endif

// =====================================================================
// byteviews: buffer shader resource views by byte offset.
// =====================================================================

// The buffer view `desc` (dimension BUFFER) of `buffer` into the slot `at`:
// by byte offset where the device has it, else by element. `element` is the
// bytes of one of its elements (4 for a raw view, the stride of a structured
// one, the format's size of a typed one). A view the runtime refuses by byte
// offset leaves the slot as it was, said once.
void byteviews_srv(ID3D12Device* device, ID3D12Resource* buffer, const D3D12_SHADER_RESOURCE_VIEW_DESC& desc,
                   uint64_t element, D3D12_CPU_DESCRIPTOR_HANDLE at);

// =====================================================================
// titleviews: the title's views of its physical pages.
// =====================================================================

// The other addresses (block starts) whose views show the same section bytes
// as the block at `block` (a block start), if a view holds it.
std::vector<size_t> titleviews_aliases_of_block(size_t block);
// The runtime mapped [at, at + len) as a view of `section` from `offset` on.
void titleviews_title_memory_view(size_t at, size_t len, size_t section, uint64_t offset);
// What [at, at + len) showed is gone: the views that touch it are forgotten.
void titleviews_views_gone(size_t at, size_t len);
// Whether views the runtime mapped show every byte of [at, at + len) now.
bool titleviews_shown(size_t at, size_t len);

// =====================================================================
// halves: buffer views a translated program moves 16-bit halves through as
// unsigned integers.
// =====================================================================

// Counts: since the start unless said.
enum class HalvesN : uint32_t {
    // Programs translated that name half places, their places, their
    // accesses lowered as unsigned integers.
    Programs = 0,
    Places = 1,
    Accesses = 2,
    // Per frame: stage binds of such programs, half places looked at,
    // unsigned twins made, lists made afresh for them.
    Binds = 3,
    Looked = 4,
    Twins = 5,
    Fresh = 6,
    // Half places whose view no integer handle serves exactly.
    Unhandled = 7,
};
constexpr size_t HALVES_COUNTS = 8;

// The unsigned integer format with the layout of a 16-bit float or signed
// integer format of one, two or four channels (0: none).
inline uint32_t halves_unsigned_twin(uint32_t format) {
    switch (format) {
    // R16G16B16A16_FLOAT and _SINT: R16G16B16A16_UINT.
    case 10:
    case 14:
        return 12;
    // R16G16_FLOAT and _SINT: R16G16_UINT.
    case 34:
    case 38:
        return 36;
    // R16_FLOAT and _SINT: R16_UINT.
    case 54:
    case 59:
        return 57;
    default:
        return 0;
    }
}
// The format of `view` if it is a typed buffer view (0: it is not).
inline uint32_t halves_buffer_format(const vicious_gpu_view_words& view) {
    constexpr uint32_t BUFFER_KIND = 1;
    uint32_t f = 0;
    if ((view.kind == VICIOUS_GPU_VIEW_SHADER || view.kind == VICIOUS_GPU_VIEW_UNORDERED) && view.desc &&
        view.desc[1] == BUFFER_KIND)
        f = view.desc[0];
    else if (view.kind == VICIOUS_GPU_VIEW_PLACED && view.resource && view.desc && view.resource[0] == BUFFER_KIND &&
             view.desc[1] == BUFFER_KIND)
        f = view.desc[0];
    return f;
}
void halves_add(HalvesN n, uint64_t by);
// What a half place's view is, counted: the unsigned twin's format to show
// it as (0: none, the view is used as it is). `view` null: none at the place.
uint32_t halves_looked(const vicious_gpu_view_words* view);
// A translation that moves halves through table places: said once per
// program, and counted. half_views: (root parameter, dword) of each place.
void halves_translated(std::string_view hash, std::string_view stage,
                       std::span<const std::pair<uint8_t, uint32_t>> half_views, uint32_t half_accesses);
#ifdef VICIOUS_DIAGNOSTICS
// The diagnostics report's line.
void halves_report(double frames);
#endif

}  // namespace vicious::gpu::resource
