// Host copies of title buffers and of windows of title memory outside
// buffers (decision 0007, step 3 and "Copies of title memory"): the copy
// object and what the copies' files share. shadow_copy.cpp holds what one
// copy does, shadow_table.cpp the tables that find and keep the copies,
// shadow_exports.cpp the handles other modules hold and the exports.
#pragma once

#include "gpu/mirror/shared.h"

#include <functional>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace vicious::gpu::mirror {

// The unit shader writes are looked for and put back in.
constexpr size_t PIECE = 64 << 10;
// The page of the write watch's journal (64 KiB).
constexpr size_t SHADOW_PAGE = WATCH_PAGE;

// The host copies of big title buffers are in the card's own memory (since
// one run showed it holds: the structure builder's skinning list went from
// 50.5 to 4.5 ms on the card).
//
// Every host copy was a buffer in the PC's memory that the card reads and
// writes over the bus, so that our code can fill it and compare it. The
// title's shaders read almost all their buffer data from a few big title
// buffers (in the gameplay frame of one run, 190-330 MB of distinct ranges
// of the 174 MB heap per list against 0-13 MB elsewhere), and a skinning
// dispatch of ONE group of 32 threads took 1.8 ms on the card: the time of
// some 170 loads one after the other, not of the arithmetic.
//
// A title buffer of CARD_LEAST bytes or more has two sides. Shaders see
// Shadow::buffer, in the card's memory. The CPU's side (Card::staging, what
// Shadow::data maps) takes title memory as before, and the ranges that
// changed in it are copied to the card's side before each submission (the
// host's card_before). What shaders wrote is found on the card: after the
// submission's lists a compute pass of ours compares each declared range, by
// 64 KiB piece, with the card side's bytes from before (Card::before), and
// only the pieces that differ are fetched and merged into title memory, byte
// by byte as Shadow::copy_back_with does (the host's card_back,
// Shadow::card_merge). No snapshot is taken and nothing is compared on the
// CPU for such a copy.
//
// What it assumes: shaders write a copy only in ranges declared as written.
// A write outside them is seen by later shaders, as before, and goes back to
// the title the next time a declared range holds its piece (before: never).
//
// From 1 MiB up and 1,024 MB in all (it was 16 and 512): the shader writes
// of the smaller buffers are then found by the card's hashes too, and with
// that the first room's walls were drawn in every run.
constexpr uint64_t CARD_LEAST = 1 << 20;
// The most bytes of copies in the card's memory (their "before" twins not
// counted: a copy shaders write takes its size twice).
constexpr uint64_t CARD_MOST = uint64_t(1024) << 20;
// The most bytes of windows outside buffers whose copies are buffers in the
// card's memory that the CPU maps (shadow_copy.cpp says why).
constexpr uint64_t WINDOW_MAPPED_MOST = uint64_t(4096) << 20;
// A copy's memory is not write-watched.
constexpr uint8_t NOT_WATCHED = 2;

using Range = std::pair<size_t, size_t>;

struct RangeHash {
    size_t operator()(const Range& r) const noexcept {
        return std::hash<size_t>()(r.first) ^ (std::hash<size_t>()(r.second) * 0x9E3779B97F4A7C15ull);
    }
};

// Who asked for a copy (askwhy's Who, in its order): VICIOUS_PLACE_LINE
// classes the copies left in the PC's memory by it in every build.
enum class Who : uint32_t {
    RootSrvSized,
    RootSrv,
    RootCbv,
    RootUav,
    Vertex,
    Index,
    TableSrv,
    TableUav,
    TableCbv,
    TableOther,
    HeapViews,
    Indirect,
    CopySource,
    CopyDest,
    Fill,
    RtRange,
    RtWhole,
};
constexpr size_t WHOS = 17;
const char* who_words(Who who);

// The bytes a copy asked for move over the bus (busacct::asked): its class
// by who asked (vertices and indices 0, constants 1, copies and fills not
// counted, the rest 2).
inline void busacct_asked(uint64_t id, uint64_t len, uint8_t place, Who who) {
    if (!busacct_on()) return;
    int32_t cls = 2;
    switch (who) {
        case Who::Vertex:
        case Who::Index: cls = 0; break;
        case Who::RootCbv:
        case Who::TableCbv: cls = 1; break;
        case Who::CopySource:
        case Who::CopyDest:
        case Who::Fill: return;
        default: break;
    }
    vicious_gpu_busacct_asked(id, len, place, cls);
}

// What a refresh was asked for: who, and the bytes from its address the
// title's call declares (UINT64_MAX: none known).
struct Ask {
    Who who = Who::Fill;
    uint64_t declared = UINT64_MAX;
};

// A declared range of a copy in the card's memory, as the compare on the
// card takes it: its offsets in the copy, its first 64 KiB piece (pieces are
// cut at multiples of 64 KiB of title memory; piece 0 holds offset 0), how
// many pieces hold it, and where the copy starts in piece 0 (the host
// records it).
struct CardSpan {
    uint32_t from = 0, to = 0, first = 0, pieces = 0, skew = 0;
    bool operator==(const CardSpan&) const = default;
};

// A copy's ranges shaders may be writing (Shadow::writing), in the order
// declared, with a set of them: whether a range is there already is asked at
// every declaration (6,900 a frame in one run), and a list of the ranges of
// every flight in the air was searched from the start each time.
//
// closed holds the ranges declared only by Shadow::closing: closed to
// refreshes and with no snapshot (nothing of them is put back).
struct Pending {
    std::vector<Range> list;
    std::unordered_set<Range, RangeHash> set;
    std::unordered_set<Range, RangeHash> closed;

    bool contains(const Range& r) const { return set.contains(r); }
    void push(Range r) {
        if (set.insert(r).second) list.push_back(r);
    }
    template <typename F>
    void retain(F&& keep) {
        std::erase_if(list, [&](const Range& r) {
            if (keep(r)) return false;
            set.erase(r);
            closed.erase(r);
            return true;
        });
    }
    // Whether range is declared only as closed (Shadow::closing).
    bool only_closed(const Range& r) const { return !closed.empty() && closed.contains(r); }
    bool empty() const { return list.empty(); }
    size_t size() const { return list.size(); }
    auto begin() const { return list.begin(); }
    auto end() const { return list.end(); }
};

// How many submissions that are not copied back yet declared each range
// shaders may be writing: (count, the last submission that declared it).
//
// Without it a range declared by two flights was one entry, and the end of
// the first flight's copy-back removed it while the second was still
// writing: the next refresh would have put title bytes over what the second
// flight's shaders were writing.
struct Flights {
    std::unordered_map<Range, std::pair<uint32_t, uint64_t>, RangeHash> map;

    // Submission number declares range: counted once for it, however often
    // it declares it.
    void declare(Range range, uint64_t number) {
        auto& f = map[range];
        if (f.first == 0 || f.second != number) {
            f.first++;
            f.second = number;
        }
    }
    // One submission that declared ranges (each once) is copied back: the
    // ranges no other submission still holds.
    std::vector<Range> done(std::span<const Range> ranges) {
        std::vector<Range> free;
        for (const Range& r : ranges) {
            auto it = map.find(r);
            if (it == map.end()) {
                // Not counted (declared before anything counted): free.
                free.push_back(r);
                continue;
            }
            if (it->second.first > 0) it->second.first--;
            if (it->second.first == 0) {
                map.erase(it);
                free.push_back(r);
            }
        }
        return free;
    }
};

// A COM pointer held with one reference.
template <typename T>
class Com {
public:
    Com() = default;
    // add_ref: take a reference of our own (else the caller's is taken over).
    explicit Com(T* p, bool add_ref = false) : p_(p) {
        if (p_ && add_ref) p_->AddRef();
    }
    Com(const Com& o) : p_(o.p_) {
        if (p_) p_->AddRef();
    }
    Com(Com&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    Com& operator=(Com o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~Com() {
        if (p_) p_->Release();
    }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    T* detach() { return std::exchange(p_, nullptr); }

private:
    T* p_ = nullptr;
};

// The references a COM object has now (a reference taken and let go: the
// release returns the count).
inline uint32_t com_references(IUnknown* object) {
    object->AddRef();
    return uint32_t(object->Release());
}

// A buffer object of bufobj, held with one count of it.
class ObjectRef {
public:
    ObjectRef() = default;
    // adopt: take over a count the caller holds (else take one).
    explicit ObjectRef(const void* p, bool adopt = true);
    ObjectRef(const ObjectRef& o);
    ObjectRef(ObjectRef&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    ObjectRef& operator=(ObjectRef o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~ObjectRef();
    const void* get() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    bool same(const ObjectRef& o) const { return p_ == o.p_; }
    // Gives the count up with the pointer.
    const void* release() { return std::exchange(p_, nullptr); }
    // The object's questions (bufobj's).
    bool in_class() const;
    bool lock_open() const;
    size_t start() const;
    size_t len() const;

private:
    const void* p_ = nullptr;
};

// finals' record of what a copy holds of final ranges, one per copy.
class HeldRef {
public:
    HeldRef();
    HeldRef(const HeldRef&) = delete;
    HeldRef& operator=(const HeldRef&) = delete;
    ~HeldRef();
    const void* get() const { return p_; }

private:
    const void* p_ = nullptr;
};

// Upload memory made for a want (staging.cpp), dropped where it is let go.
struct StagingMade {
    void* at = nullptr;
    StagingMade() = default;
    StagingMade(const StagingMade&) = delete;
    StagingMade& operator=(const StagingMade&) = delete;
    ~StagingMade() { reset(); }
    void reset() {
        if (at) vicious_gpu_staging_made_drop(std::exchange(at, nullptr));
    }
};

// A piece of staging st cut from made where there is some and it holds it,
// else from the arenas: true, or false with want filled (length, own). What
// of made is not used stays in it, for the caller to drop with its lock let
// go.
inline bool staging_cut_from(void* st, uint64_t len, StagingMade& made, vicious_gpu_piece& out, uint64_t want[2]) {
    out = vicious_gpu_piece{nullptr, 0, nullptr, -1};
    if (made.at && vicious_gpu_staging_cut_with(st, len, &made.at, &out)) return true;
    return vicious_gpu_staging_cut(st, len, &out, want) != 0;
}

// What a copy in the card's memory has beside the buffer shaders see.
struct Card {
    // The CPU's side, in the PC's memory: what Shadow::data maps. Title
    // memory is copied into it as into any copy, and what changed in it goes
    // to the card's side before the next submission.
    Com<ID3D12Resource> staging;
    // The card side's bytes as they were when the submission's shaders
    // started, in the card's memory too: made when shader writes are first
    // declared for the copy, and compared with the card's side, on the card,
    // after each submission that declares some.
    std::mutex before_lock;
    Com<ID3D12Resource> before;
    // Offsets of the copy whose bytes changed on the CPU's side and have not
    // gone to the card's side yet.
    std::mutex dirty_lock;
    std::vector<Range> dirty;
    // The offsets that went from dirty to the card's side, each with the
    // number of the send that took it (shadow_card_dirty), kept until a
    // fetch sent after it has been merged. Locked inside dirty's lock.
    std::mutex sent_lock;
    std::vector<std::tuple<size_t, size_t, uint64_t>> sent;
    // The buffers' bytes (the title buffer's, rounded up to 64 KiB).
    uint64_t size = 0;
    // Hydrogen phase 8.7i: one bit per page of title memory (SHADOW_PAGE,
    // from the page the copy starts in) set once shaders are declared to
    // write any of it. A refresh of such a page sends the card only the
    // bytes the title changed (VICIOUS_CARD_WRITTEN_PAGES): the card's side
    // may hold bytes shaders wrote that no declared range covered, and a
    // whole-page copy from the CPU's side would put older bytes over them.
    std::unique_ptr<std::atomic<uint64_t>[]> written_pages;
    size_t written_words = 0;
};

// The host heap a copy's buffer is placed over, whole, and the buffers
// placed in it from a later 64 KiB line on (Shadow::on_element).
struct Lines {
    Com<ID3D12Heap> heap;
    // The copy's buffer's bytes: the heap's after its lead.
    uint64_t bytes = 0;
    // The heap's bytes ahead of the copy's buffer (VICIOUS_FED_LEAD_LINES:
    // two 64 KiB lines, else none).
    uint64_t lead = 0;
    // VICIOUS_REBAR_HEAP: the copy's buffer's first byte for the CPU, where
    // its heap is a GPU upload heap (the feed writes there); else null.
    uint8_t* mapped = nullptr;
    // By the heap byte it begins at: the buffer from there to the heap's
    // end. Made at the first view that needs it and kept while the copy
    // stands.
    std::mutex made_lock;
    std::vector<std::pair<uint64_t, Com<ID3D12Resource>>> made;
};

// VICIOUS_PLACE_LINE: a copy's mark: whether it was refused card placement,
// and what asked for it since (placeline.cpp). All zero for every copy with
// the switch off.
class PlaceMark {
public:
    PlaceMark() = default;
    PlaceMark(const PlaceMark&) = delete;
    PlaceMark& operator=(const PlaceMark&) = delete;
    ~PlaceMark();
    // The copy of bytes was refused card placement for why (0: none).
    void refused(uint8_t why, uint64_t bytes);
    // Whether the copy is marked as refused.
    bool marked() const { return why_.load(std::memory_order_relaxed) != 0; }
    uint8_t why() const { return why_.load(std::memory_order_relaxed); }
    uint8_t cls() const { return class_.load(std::memory_order_relaxed); }
    // An ask by who for the copy.
    void asked(Who who) {
        if (why_.load(std::memory_order_relaxed) != 0) asked_marked(who);
    }
    // A shader write was declared for the copy.
    void wrote() {
        if (why_.load(std::memory_order_relaxed) != 0) written_.store(true, std::memory_order_relaxed);
    }
    uint64_t bytes() const { return bytes_.load(std::memory_order_relaxed); }
    uint64_t frame() const { return frame_.load(std::memory_order_relaxed); }
    bool written() const { return written_.load(std::memory_order_relaxed); }
    // Whether the copy stands in the mover's list of refused copies
    // (placeline_note; set under its lock, ~Shadow takes it out).
    bool listed() const { return listed_.load(std::memory_order_relaxed); }
    void set_listed() { listed_.store(true, std::memory_order_relaxed); }

private:
    void asked_marked(Who who);
    std::atomic<uint8_t> why_{0};
    std::atomic<uint8_t> class_{5};
    std::atomic<uint64_t> bytes_{0};
    // The frame it was last asked in, plus one (0: never).
    std::atomic<uint64_t> frame_{0};
    // A shader write was declared for it: never moved.
    std::atomic<bool> written_{false};
    std::atomic<bool> listed_{false};
};

// Why a copy is in the PC's memory (placeline).
constexpr uint8_t PLACE_WHY_LINE = 1;
constexpr uint8_t PLACE_WHY_CAP = 2;
constexpr uint8_t PLACE_WHY_RUNTIME = 3;

// A snapshot buffer: room for cap bytes, not zeroed (only the declared
// ranges' bytes are set, and read).
struct SnapBuf {
    std::unique_ptr<uint8_t[]> bytes;
    size_t cap = 0;
    SnapBuf() = default;
    explicit SnapBuf(size_t n);
};

class Slab;       // copyslab.cpp
struct Readback;  // readbacks.cpp

class Shadow;

// askwhy.cpp (diagnostics): a unit of `shadow` over [from, to) ended, its
// members the refresh steps it merged, in order (`exact`: the by-size path;
// else what askwhy_begin opened on this thread closes).
void askwhy_end(const Shadow& shadow, size_t from, size_t to,
                const std::vector<std::tuple<size_t, size_t, Ask>>& members, bool exact);

// A copy made ahead of its draw leaves bufahead's account (~Shadow).
void bufahead_forget(Shadow* s);
void shadow_retain(Shadow* s);
// A reference taken only if the copy is not being let go (its count above 0).
bool shadow_try_retain(Shadow* s);
void shadow_release(Shadow* s);

// A counted reference to a copy (a handle alive holds one too).
class ShadowRef {
public:
    ShadowRef() = default;
    // adopt: take over a reference the caller holds (else take one).
    explicit ShadowRef(Shadow* s, bool adopt = false) : p_(s) {
        if (p_ && !adopt) shadow_retain(p_);
    }
    ShadowRef(const ShadowRef& o) : p_(o.p_) {
        if (p_) shadow_retain(p_);
    }
    ShadowRef(ShadowRef&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    ShadowRef& operator=(ShadowRef o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~ShadowRef() {
        if (p_) shadow_release(p_);
    }
    Shadow* get() const { return p_; }
    Shadow* operator->() const { return p_; }
    Shadow& operator*() const { return *p_; }
    explicit operator bool() const { return p_ != nullptr; }
    bool operator==(const ShadowRef& o) const { return p_ == o.p_; }
    // Gives the reference up without letting it go.
    Shadow* release() { return std::exchange(p_, nullptr); }

private:
    Shadow* p_ = nullptr;
};

// A title buffer's host copy, or a window of title memory outside buffers.
class Shadow {
public:
    // ---- what never changes after the making (the handle mirrors it)
    Com<ID3D12Resource> buffer;
    // The persistent mapping (null for a copy no CPU maps), written only on
    // the submitting thread.
    uint8_t* data = nullptr;
    uint64_t gpu_base = 0;
    // Where the title buffer starts and how long it is.
    uint64_t start = 0;
    uint64_t len = 0;
    // A number no other copy has had. Its address is no name for a copy: one
    // let go and another made may share it.
    uint64_t id = 0;
    // A window of title memory outside buffers, not a title buffer's copy.
    bool window = false;
    // buffer is in the card's memory and data maps it there (write-combined,
    // over the bus): the CPU writes it and must not read it.
    bool mapped = false;
    // The copy's card buffer is the layer's own: memory the GPU owns
    // (owned_only), a buffer of pieces, a buffer object's copy, the fed heap.
    // buffer is in the card's memory; data is null and nothing is copied
    // either way.
    bool owned = false;
    // Of such a copy: a buffer of the write-combined heap the GPU owns from
    // its creation to its release (wcheap), not the alias pool.
    bool taken = false;
    // Of such a copy: a buffer of pieces (pieces.cpp), over the pieces'
    // addresses of its slots, not a title buffer's.
    bool pieces = false;
    // Of such a copy: the title's graphics heap fed in the card's memory
    // (heapfeed, shadow_fed_copy). Shaped as the copy of memory the GPU
    // owns, but its truth is title memory, whose bytes go up to it at its
    // making and at each range the title announces written; what shaders
    // write stays in it.
    bool fed = false;
    // Title memory itself (nativeplace.cpp, VICIOUS_NATIVE_PLACE): buffer is
    // placed in the section the title's pages live in, opened as a host heap,
    // so the card reads and writes the title's own bytes. Shaped as the copy
    // of memory the GPU owns: nothing is copied either way, nothing is
    // watched or compared.
    bool in_place = false;
    // Of such a copy: the title showed other pages at its addresses since
    // (nativeplace_remapped); it is made again at its next ask.
    std::atomic<bool> place_gone{false};
    // Of such a copy: what keeps its section's heap open.
    std::shared_ptr<void> place_hold;
    // VICIOUS_COPY_SLABS: a small committed card copy a card slab would
    // serve, counted alive (copyslab's card_made).
    bool card_small = false;

    // With cards, for a big title buffer: buffer is in the card's own
    // memory, and this is the rest of the copy.
    std::unique_ptr<Card> card;
    // Of the fed heap: the host heap buffer is placed over, for buffers of
    // the same bytes on another element grid (Shadow::on_element).
    std::unique_ptr<Lines> lines;
    // Of such a copy: a buffer object the CPU writes and the GPU only reads
    // (bufobj). Shaped as the copy of memory the GPU owns, but its truth is
    // title memory, whose bytes go up to it at its first use and at each
    // close of a write lock on it.
    ObjectRef uploaded;
    // Of a taken buffer's copy: a readback object (readbacks.cpp), whose
    // ranges the lists declare written are copied back into title memory
    // behind their submission.
    std::shared_ptr<Readback> readback;
    // What the copy holds of final ranges (streamed chunks, the
    // write-combined heap's buffers), and at which generation.
    HeldRef held;
    // VICIOUS_COPY_SLABS: the standing piece buffer is (given back to the
    // stock when the copy goes, copyslab); none as today.
    std::unique_ptr<Slab> slab;
    // VICIOUS_OWNED_SLABS: the copy's place in a shared heap (ownedslab),
    // which counts its bytes alive and its heap kept until it goes.
    std::shared_ptr<void> owned_place;
    // Of a copy of memory the GPU owns placed on pages (ownedslab_grain):
    // its buffer's bytes, not len on 64 KiB; 0 otherwise.
    uint64_t page_width = 0;

    // ---- what changes
    // buffer's bytes and creation flags, asked of the host once.
    std::once_flag host_shape_once;
    uint64_t host_width = 0;
    D3D12_RESOURCE_FLAGS host_flags = D3D12_RESOURCE_FLAG_NONE;
    // Per page of title memory from start's on: the write-watch asking after
    // which it was last copied (0: never).
    std::mutex copied_lock;
    std::vector<uint64_t> copied;
    // Whether the memory is write-watched: unknown, yes, no.
    std::atomic<uint8_t> watched{0};
    // Ranges shaders of a submission not yet copied back may be writing:
    // title memory there is older than the copy.
    std::mutex pending_lock;
    Pending pending;
    // How many submissions not yet copied back declared each range of
    // pending (Flights). Locked inside pending's lock.
    std::mutex flights_lock;
    Flights flights;
    // The copy's bytes before the submission ran, for the ranges its shaders
    // write (pending), each at its offset in the copy: what the GPU wrote
    // differs. Room for the whole copy; only those ranges' bytes are set
    // (and read). For a copy in the card's memory the lock also guards the
    // CPU's side, which such a copy has no other use for.
    std::mutex before_lock;
    std::optional<SnapBuf> before;
    // When the copy was last asked for (host moment): a window outside
    // buffers nothing asked for in a while, and nothing holds, is let go
    // (shadow_let_go_idle).
    std::atomic<uint64_t> used{0};
    // The lowest and highest title address asked for in the copy (a window
    // is 4 MiB whatever was asked: measured for the memory line).
    std::atomic<uint64_t> asked[2] = {UINT64_MAX, 0};
    // Asks for the copy that gave no length (root views: they read from
    // their address to the copy's end, whatever lies there).
    std::atomic<uint64_t> unsized_asks{0};
    // The frame a title buffer's copy was last asked for in (for the count
    // of small copies asked for per frame).
    std::atomic<uint64_t> seen{UINT64_MAX};
    // VICIOUS_PLACE_LINE: whether the copy was refused card placement, and
    // what asked for it since (placeline).
    PlaceMark place;
    // Whether the copy stands in the list of copies in the card's memory.
    bool in_carded = false;
    // Made ahead of its draw and not drawn yet (bufahead.cpp): its destructor
    // takes it out of that account.
    std::atomic<bool> in_ahead{false};
    // The references (ShadowRef, and one for a live handle).
    std::atomic<size_t> refs{0};

    // Made by shadow_new (counted alive there, taken back by the destructor).
    Shadow() = default;
    Shadow(const Shadow&) = delete;
    Shadow& operator=(const Shadow&) = delete;
    ~Shadow();

    // ---- plain questions
    // The host GPU address of a title address inside the buffer.
    uint64_t gpu(uint64_t address) const { return gpu_base + (address - start); }
    // The offset of a title address in the copy, if it lies in it.
    std::optional<uint64_t> offset_in(uint64_t address) const {
        if (address >= start && address - start < len) return address - start;
        return std::nullopt;
    }
    // Bytes from a title address to the buffer's end.
    uint64_t left(uint64_t address) const { return start + len > address ? start + len - address : 0; }
    // Bytes from a title address to the end of the host buffer: a copy in
    // the card's memory is made on 64 KiB, so a view the host wants on 256
    // bytes has room past the title's last byte.
    uint64_t room(uint64_t address) const {
        uint64_t width = owned ? (len + 0xFFFF) & ~uint64_t(0xFFFF) : len;
        return start + width > address ? start + width - address : 0;
    }
    // Whether the memory behind the copy turned out not to be write-watched:
    // every refresh then copies its whole range.
    bool unwatched() const { return watched.load(std::memory_order_relaxed) == NOT_WATCHED; }
    // Whether the memory is the GPU's: the copy is the only holder of its
    // bytes, in the card's memory. Not a buffer object's copy nor the fed
    // heap: they have that shape, but title memory holds their bytes too, and
    // the layer's readers read them there.
    // (Not title memory in place: its truth is the title's, as a mirrored
    // copy's is.)
    bool owned_only() const { return owned && !uploaded && !fed && !in_place; }
    // VICIOUS_BUS_ACCOUNT: where the card finds the copy: in its own memory
    // (0), in its memory the CPU maps (1), a title buffer's copy in the PC's
    // memory (2), a window in the PC's memory (3).
    uint8_t bus_place() const {
        if (pieces || uploaded || fed || owned || card) return 0;
        if (mapped) return 1;
        return window ? 3 : 2;
    }
    // Diagnostics: where shaders find the copy, in a word: "card" (a card
    // side), "mapped" (the card's memory the CPU maps), "fed" (the graphics
    // heap fed in the card's memory), "pcw" and "pcb" (a window, a title
    // buffer's copy, in the PC's memory).
    const char* placement() const {
        if (pieces) return "pieces";
        if (uploaded) return "uploaded";
        if (fed) return "fed";
        if (in_place) return "in place";
        if (owned) return "owned";
        if (card) return "card";
        if (mapped) return "mapped";
        return window ? "pcw" : "pcb";
    }
    // The references now (the tables', the lists', a handle's).
    size_t holders() const { return refs.load(std::memory_order_acquire); }

    // ---- what one copy does (shadow_copy.cpp)
    std::pair<uint64_t, D3D12_RESOURCE_FLAGS> host_shape();
    void used_again();
    // A host buffer showing the copy's bytes in which address lies a whole
    // number of elements from its first byte: (buffer, borrowed; offset;
    // bytes).
    std::optional<std::tuple<ID3D12Resource*, uint64_t, uint64_t>> on_element(uint64_t address, uint64_t element);
    std::optional<uint64_t> slab_fill() const;
    Range inside(size_t address, size_t len) const;
    void closing(size_t address, size_t len);
    void writing(size_t address, size_t len);
    size_t copy_back_with(size_t address, size_t len, std::vector<Range> found);
    void compared(size_t from, size_t to);
    void relay_compared(size_t address, size_t len);
    size_t relay_merge(size_t at, size_t n, std::vector<uint8_t>& now, std::vector<uint8_t>& title);
    void copy_back_done(std::span<const Range> ranges);
    bool holds(Range range);
    bool writes_pending();
    std::optional<size_t> stale_why(size_t address, size_t len);
    bool merge_under_writes(size_t address, size_t len, size_t& runs_left);
    size_t update(size_t address, size_t len);
    std::tuple<size_t, size_t, size_t> take_exact(std::span<const Range> ranges);
    void card_changed(size_t from, size_t to);
    // The CPU side (borrowed), the "before" twin if made (a reference of the
    // caller's) and the size; false for a copy not in the card's memory.
    bool card_sides(ID3D12Resource*& staging, ID3D12Resource*& before, uint64_t& size);
    bool card_make_before(const std::function<ID3D12Resource*(uint64_t)>& make);
    std::optional<CardSpan> card_span(size_t address, size_t end) const;
    CardSpan card_run(size_t from, size_t to) const;
    Range card_piece(const CardSpan& span, uint32_t i) const;
    void opening(std::span<const Range> pieces);
    size_t card_merge(size_t at, const uint8_t* gpu, size_t n, std::vector<uint8_t>& title);
    size_t card_merge_relay(size_t at, const uint8_t* gpu, size_t n, uint64_t fetched_after,
                            std::vector<uint8_t>& title);

private:
    void slab_compare(size_t address, size_t len);
    size_t update_body(size_t address, size_t len);
    std::optional<size_t> update_final(std::span<const Range> gaps);
    size_t update_pieces(std::span<const std::tuple<size_t, size_t, Range>> pieces);
    size_t copy_stale_pieces(std::span<const Range> pieces, Range span, uint64_t now,
                             const std::vector<std::pair<size_t, uint64_t>>& written);
    size_t update_free(size_t from, size_t to);
    size_t copy_stale(size_t from, size_t to, uint64_t now, const std::vector<std::pair<size_t, uint64_t>>& written);
    size_t copy(size_t from, size_t to);
    size_t copy_changed(size_t from, size_t to);
    void card_note_written(size_t address, size_t len);
    bool card_page_written(size_t page) const;
    bool card_any_written(size_t from, size_t to) const;
    std::vector<Range> cut(std::span<const Range> ranges) const;
    std::vector<Range> busy(size_t from, size_t to);
};

// ---- the making of copies (shadow_copy.cpp)

// A new copy over buffer (its reference taken over): counted alive, its
// pages none copied. The reference returned is the caller's.
Shadow* shadow_new(ID3D12Resource* buffer, uint8_t* data, uint64_t gpu, uint64_t start, uint64_t len);
// The host copy object of a buffer of pieces (pieces.cpp): buffer (taken
// over) holds the pieces at addresses [start, start + len) (start on 64 KiB),
// and the copy is memory the GPU owns, with no page of it noted and not
// counted with the copies.
ShadowRef shadow_pieces(ID3D12Resource* buffer, uint64_t start, uint64_t len);
ShadowRef shadow_owned_copy(uint64_t start, uint64_t len, bool window);
ShadowRef shadow_fed_copy(uint64_t start, uint64_t len, bool mapped = false);
ShadowRef shadow_uploaded_copy(const ObjectRef& object);
ShadowRef shadow_mirrored(uint64_t start, uint64_t len);
// A window's copy: mapped in the card's memory with room (WINDOW_MAPPED_MOST),
// else in the PC's memory.
ShadowRef shadow_window_copy(uint64_t start, uint64_t len);

// ---- shared between the copies' files

// Counts one of the kinds of risk to shader-written bytes and, the first
// eight times of each, says it with what.
void shadow_race(size_t kind, const std::function<std::string()>& what);
// Counts bytes read by the CPU from a mapped copy, for caller.
void shadow_mapped_read(size_t caller, size_t bytes);
// Ranges in order, those that overlap or touch as one.
std::vector<Range> shadow_joined(std::vector<Range> ranges);
// [from, to) without the ranges of skip, in order.
std::vector<Range> shadow_outside(size_t from, size_t to, std::vector<Range> skip);
// The runs of bytes where now differs from was (of one length), as (offset,
// bytes) in order: every differing byte is in a run and no equal byte is.
void shadow_changed_runs(const uint8_t* now, const uint8_t* was, size_t n, std::vector<Range>& out);
// The kept threads: runs jobs on them and on the calling thread, and returns
// when all are done. The jobs copy and compare memory.
using WideJob = std::function<void()>;
void shadow_wide(std::vector<WideJob> jobs);
// The calling thread's calls of shadow_wide are counted apart (the thread
// that lands flights).
void shadow_wide_behind();
// The submission being prepared.
void shadow_preparing(uint64_t number);
// A fetch sent after send number is the oldest one that may still be merged.
void shadow_relay_fetched(uint64_t number);
// Takes the snapshots Shadow::writing noted (before a submission's lists go
// to the card).
void shadow_take_snapshots();
// For each (copy, address, end): the 64 KiB pieces that differ from the
// snapshot, as Shadow::copy_back_with takes them; found on several threads.
std::vector<std::vector<Range>> shadow_find_all(std::span<const std::tuple<Shadow*, size_t, size_t>> work);
// The copies in the card's memory whose CPU side changed since they were last
// asked, each with the changed offsets (taken), noted as sent with sent_as.
std::vector<std::pair<ShadowRef, std::vector<Range>>> shadow_card_dirty(uint64_t sent_as);
// The copies in the card's memory: one is added (made by shadow_mirrored with
// a card side), and how many stand.
void shadow_carded_push(Shadow* s);
size_t shadow_carded_alive();
// The snapshot pool's buffers and bytes; VICIOUS_RAM_TRIM=1: its buffers
// given back to the system (the bytes).
std::pair<uint64_t, uint64_t> shadow_pool_figures();
uint64_t shadow_pool_trim();
// Where a and b (n each) first and last differ.
std::optional<size_t> shadow_first_difference(const uint8_t* a, const uint8_t* b, size_t n);
std::optional<size_t> shadow_last_difference(const uint8_t* a, const uint8_t* b, size_t n);
// The frame line's figures.
std::array<uint64_t, 10> shadow_card_stats();
std::array<uint64_t, 7> shadow_wide_stats();
std::array<uint64_t, 2> shadow_gaps_stats();
std::array<uint64_t, 13> shadow_snap_stats();
std::array<uint64_t, 3> shadow_merged_stats();
std::array<uint64_t, 2> shadow_taken_copies();
std::array<uint64_t, 2> shadow_uploaded_copies();
void shadow_back_line(double frames);

// The bytes of the hashes kept on the card for a copy of size bytes: 16 for
// each 64 KiB piece (a copy that does not start on a piece boundary has one
// piece more).
inline uint64_t shadow_card_hash_bytes(uint64_t size) { return (size / PIECE + 2) * 16; }

// Counters shared by the files (shadow_copy.cpp holds them; each comment
// there says what its slots count).
extern std::atomic<uint64_t> shadow_live_[2];
extern std::atomic<uint64_t> shadow_small_[3];
extern std::atomic<uint64_t> shadow_mapped_[4];
extern std::atomic<uint64_t> shadow_mapped_read_[5];
extern std::atomic<uint64_t> shadow_race_[8];
extern std::atomic<uint64_t> shadow_card_bytes_[2];
extern std::atomic<uint64_t> shadow_card_stats_[7];
extern std::atomic<uint64_t> shadow_merge_settles_[4];
extern std::atomic<uint64_t> shadow_owned_live_[3];
extern std::atomic<uint64_t> shadow_taken_live_[2];
extern std::atomic<uint64_t> shadow_uploaded_live_[2];
extern std::atomic<uint64_t> shadow_let_go_[2];

// ---- the tables (shadow_table.cpp)

// How the layer registers a title buffer (wcheap's registering).
struct Registered {
    enum Kind { Mirrored, Taken, Uploaded } kind = Mirrored;
    // Taken: whether it has bytes the CPU wrote (initial data).
    bool data = false;
    // Uploaded: the buffer object.
    ObjectRef object;
};

// The copy of the innermost title buffer holding [address, address + len),
// made on first use (len 0 or 1: an ask without a length).
ShadowRef shadow_find(uint64_t address, uint64_t len, std::string_view file = {}, uint32_t line = 0);
// The title buffer holding address, as (start, length), without making its
// copy.
std::optional<std::pair<uint64_t, uint64_t>> shadow_extent(uint64_t address);
void shadow_register(size_t resource, uint64_t start, uint64_t len);
void shadow_register_object(const ObjectRef& object);
bool shadow_meets_registered(size_t start, size_t len);
void shadow_unregister(size_t resource, uint64_t start);
void shadow_let_go_object(const ObjectRef& object);
// 1 sent now, 0 before its first use.
bool shadow_object_written(const ObjectRef& object);
// true: went up now, false: waits for the copy, nullopt: no taken buffer
// there.
std::optional<bool> shadow_taken_written(uint64_t start);
bool shadow_readback_written(uint64_t start);
bool shadow_let_go_taken(uint64_t start);
void shadow_let_go_idle();
void shadow_memory_line();
bool shadow_in_null_page(uint64_t address);
std::optional<uint64_t> shadow_zeros();
uint64_t shadow_view_extent(uint64_t base, uint64_t width, uint64_t read_end);
std::string shadow_near(uint64_t va);
// Uploads of taken buffers' bytes since the start: count and bytes for the
// first uploads and for the closes, then those that found no upload buffer.
std::array<uint64_t, 5> shadow_owned_uploads();
#ifdef VICIOUS_DIAGNOSTICS
// The diagnostics lines' figures (shadow_table.cpp says what each holds).
void shadow_kept_report(double frames);
void shadow_padded_report(double frames);
std::array<uint64_t, 3> shadow_windows();
std::array<uint64_t, 7> shadow_window_use();
std::array<uint64_t, 6> shadow_memory();
uint64_t shadow_window_cover();
#endif
// The copies of memory the GPU owns that start in [from, to) and are not
// taken buffers', each once: (start, length, a window).
std::vector<std::tuple<uint64_t, uint64_t, bool>> shadow_owned_in(uint64_t from, uint64_t to);
std::array<uint64_t, 3> shadow_owned_copies();
std::array<uint64_t, 10> shadow_ram_figures();
uint64_t shadow_ram_trim_pool();
bool shadow_place_can_move(Shadow* copy, uint64_t bytes);
bool shadow_place_move(Shadow* copy);
ShadowRef shadow_place_peek(Shadow* old);
std::optional<std::pair<uint64_t, uint64_t>> shadow_place_compare(Shadow* old, Shadow* fresh);

// ---- placeline.cpp: the placement line of the copies, and (with
// VICIOUS_PLACE_LINE) what it leaves in the PC's memory.
bool placeline_on();
uint64_t placeline_line_for(uint64_t budget);
void placeline_drawn();
void placeline_runtime_refused();
void placeline_looked(uint64_t budget, uint64_t used);
void placeline_note(Shadow* copy);
void placeline_forget(Shadow* copy);
void placeline_mover();
bool placeline_columns(float out[4]);

// ---- wcheap.cpp: the title's write-combined heap (the hooks' events).
void wcheap_ring_filling(bool entering);
void wcheap_taken_rings_making(bool entering);
void wcheap_object_rings_making(bool entering);
void wcheap_creating(uint16_t bind, uint16_t mem_flags, bool allocates, bool initial_data);
Registered wcheap_registering(size_t start, size_t len);
void wcheap_create_ended(bool ok);
void wcheap_created_borrowed(const vicious_gpu_wcheap_resource& resource);
void wcheap_borrowed_releases_seen();
void wcheap_buffer_releasing(const vicious_gpu_wcheap_resource& resource);
void wcheap_stale_entry(bool copy);
void wcheap_locked(const vicious_gpu_wcheap_lock& lock);
void wcheap_unlocking(const vicious_gpu_wcheap_lock& lock);
void wcheap_created(const vicious_gpu_wcheap_resource& resource, bool initial_data);
void wcheap_released(size_t memory, uint8_t cpu_kind);
#ifdef VICIOUS_DIAGNOSTICS
std::optional<std::tuple<uint16_t, uint16_t, bool>> wcheap_creation_under_way();
bool wcheap_any_buffer();
void wcheap_ended_by_us(size_t start, size_t end, size_t origin);
std::vector<std::array<size_t, 3>> wcheap_states(const std::pair<size_t, size_t>* pieces, size_t n);
void wcheap_refresh(const HeldRef& held, const std::vector<Range>& gaps);
std::vector<vicious_gpu_wcheap_buf> wcheap_meeting(size_t from, size_t to);
void wcheap_check_sweep();
void wcheap_report(double frames);
#endif

// ---- heapfeed.cpp: the title's graphics heap fed to one card buffer.
void heapfeed_hooked();
bool heapfeed_on();
void heapfeed_refused(uint64_t start, uint64_t len, const char* why);
bool heapfeed_made();
bool heapfeed_feeding(uint64_t start, uint64_t len);
void heapfeed_beside(uint64_t start, uint64_t len);
void heapfeed_transient_pool(size_t from, size_t to);
bool heapfeed_fill(const ShadowRef& shadow);
// The heap's copy is title memory in place: registered, nothing fed from now
// on (false if another copy came first).
bool heapfeed_placed(const ShadowRef& shadow);
// VICIOUS_REBAR_HEAP (on unless 0, Hydrogen phase 8.1b.4b): whether the heap
// goes into a GPU upload heap; false where the device has none (said once).
bool heapfeed_rebar_wanted();
// The GPU upload heap could not be made or filled: as without one (said once).
void heapfeed_rebar_failed();
bool heapfeed_holds(uint64_t at, uint64_t len);
ShadowRef heapfeed_holding(uint64_t start, uint64_t len);
Shadow* heapfeed_copy_holding(uint64_t at, uint64_t len);
void heapfeed_written(size_t address, size_t len, uint8_t event);
void heapfeed_layer_wrote(size_t at, size_t len);
void heapfeed_cards_own(std::span<const std::pair<size_t, size_t>> ranges);
void heapfeed_regions(std::span<const vicious_gpu_heapfeed_region> named);
void heapfeed_flipped();
bool heapfeed_card_buffer(ID3D12Resource*& buffer, uint64_t& start, uint64_t& len);
void heapfeed_line(double frames);
bool heapfeed_queued();
void heapfeed_send(uint64_t number);
#ifdef VICIOUS_DIAGNOSTICS
bool heapfeed_check_on();
void heapfeed_report(double frames);
#endif

// ---- readbacks.cpp (6.5): readback objects, the GPU's from their creation.
void readbacks_created(size_t start, size_t len, bool coherent);
bool readbacks_released(size_t start);
std::shared_ptr<Readback> readbacks_at(size_t start);
void readbacks_locked(Readback& rb, bool read);
void readbacks_closing(Readback& rb);
void readbacks_copy_made(Readback& rb, const ShadowRef& copy);
void readbacks_sent_up(Readback& rb, const uint8_t* bytes, size_t len);
std::shared_ptr<Readback> readbacks_of(size_t start, size_t len);

// ---- pieces.cpp (buffers of streamed memory on the card)
// Who reads at a piece's address (pieces_readable).
enum class PieceReader : uint8_t { Fill = 0, Constants = 1, Rects = 2, Header = 3, PackedIndices = 4, Map = 5 };
// A write the layer would make itself at a piece's address.
enum class PieceRefused : uint8_t { PostBuild = 0, ListWrite = 1, TitleCopy = 2 };
// A write of ours into title memory the layer makes for the card's work.
enum class PieceOurs : uint8_t { BottomOfPipe = 0, TitleCopy = 1 };
void pieces_open(size_t base, size_t len);
void pieces_not_reserved(size_t len);
bool pieces_holds(uint64_t at, uint64_t len);
void pieces_classes(size_t placed, size_t vertex);
std::optional<uint64_t> pieces_make(size_t object, size_t vtable, size_t system, size_t len, uint16_t bind);
void pieces_unmade(uint64_t address);
void pieces_ended(size_t object, size_t system);
void pieces_take(void (*sink)(void*, const vicious_gpu_copy_up*, size_t), void* ctx);
void pieces_filled(size_t system, size_t len);
void pieces_released(size_t system, size_t len);
ShadowRef pieces_answer(uint64_t address, std::string_view file = {}, uint32_t line = 0);
void pieces_arena_asked(uint64_t address, std::string_view file, uint32_t line);  // diagnostics
std::optional<uint64_t> pieces_system(uint64_t address);
uint64_t pieces_readable(uint64_t at, uint64_t len, PieceReader reader);
std::optional<uint64_t> pieces_readable_unwritten(uint64_t at, uint64_t len, PieceReader reader);
void pieces_gpu_written(uint64_t address, uint64_t len, std::source_location where = std::source_location::current());
void pieces_refused(PieceRefused what, uint64_t at, uint64_t len);
void pieces_ours(size_t at, size_t len, PieceOurs kind);
std::optional<uint64_t> pieces_alias_source(size_t object, uint64_t size);
void pieces_header(uint64_t header, uint64_t vb);
void pieces_copies_waited();
void pieces_rects_gone();
void pieces_sent(uint64_t n, uint64_t bytes);
void pieces_report(double frames);  // diagnostics

// ---- copyback.cpp (textures the card writes and the CPU reads)
bool copyback_writes(uint32_t state);
void copyback_report(double frames);  // diagnostics

// ---- copyslab.cpp (VICIOUS_COPY_SLABS, VICIOUS_ONE_MAKER)
// A slab a copy holds (Shadow::slab): a standing placed buffer of its size
// class, handed back to the stock when the copy goes (copyslab_give_back).
class Slab {
public:
    Slab(void* piece, size_t cls, bool card, bool on_card, bool compare);
    ~Slab();
    Slab(const Slab&) = delete;
    Slab& operator=(const Slab&) = delete;
    ID3D12Resource* resource() const;
    uint8_t* data() const;
    // In the card's memory (VICIOUS_COPY_SLABS_MEM=card).
    bool card() const { return card_; }
    // A card-kind piece that holds what its last copy left: the copy's first
    // upload must fill it whole (bytes()).
    bool needs_fill() const;
    // The piece's width.
    uint64_t bytes() const;

private:
    friend void copyslab_give_back(std::unique_ptr<Slab> slab);
    friend bool copyslab_wants_compare(const Slab& slab);
    void* piece_;
    size_t cls_;
    bool card_, on_card_;
    // verify: this copy's bytes are compared after its first update.
    mutable std::atomic<bool> compare_;
};

// A making registered (VICIOUS_ONE_MAKER=1): ended when it goes.
class SlabMaker {
public:
    SlabMaker(uint64_t start, uint64_t end, size_t object, bool in_class)
        : start_(start), end_(end), object_(object), in_class_(in_class), held_(true) {}
    SlabMaker(SlabMaker&& o) noexcept
        : start_(o.start_), end_(o.end_), object_(o.object_), in_class_(o.in_class_),
          held_(std::exchange(o.held_, false)) {}
    SlabMaker(const SlabMaker&) = delete;
    SlabMaker& operator=(const SlabMaker&) = delete;
    SlabMaker& operator=(SlabMaker&&) = delete;
    ~SlabMaker();

private:
    uint64_t start_, end_;
    size_t object_;
    bool in_class_;
    bool held_;
};

// The committed card copies counted by copyslab_card_made.
enum class CardKind : uint8_t {
    // A buffer object's copy (first upload of its bytes).
    Uploaded = 0,
    // Memory the GPU owns (made zeroed, nothing goes up).
    Owned = 1,
    // A taken buffer's (memory the GPU owns, first upload when the CPU wrote it).
    Taken = 2,
};

// VICIOUS_OWNED_SLABS: a host copy of memory the GPU owns placed in a heap
// shared by many (ownedslab): the heap (a reference), the offset, and the
// place the copy keeps.
// A reused range (heap_id not 0) has no place: ownedslab_bind ties it to the
// buffer made there (its range goes back when the buffer is destroyed), or
// ownedslab_unplace gives it back when no buffer was made.
struct OwnedPlace {
    Com<ID3D12Heap> heap;
    uint64_t offset = 0;
    std::shared_ptr<void> place;
    uint64_t heap_id = 0;
    uint64_t bytes = 0;
    bool needs_zero = false;
    // Placed on pages: the buffer is made with tight alignment.
    bool pages = false;
};
// The bytes of the buffer for a copy of `len` placed in a shared heap: on
// pages (len and 4 KiB more, on 4 KiB) where the device places small buffers
// so and that is under 64 KiB, else len on 64 KiB.
uint64_t ownedslab_grain(uint64_t len);
std::optional<OwnedPlace> ownedslab_place(uint64_t size);
bool ownedslab_bind(OwnedPlace& placed, ID3D12Resource* buffer);
void ownedslab_unplace(OwnedPlace& placed);
// Reused ranges' zero fills for the next submission (copies from `source`).
bool ownedslab_zeros_waiting();
std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> ownedslab_take_zeros(ID3D12Resource** source);
void ownedslab_line();

std::unique_ptr<Slab> copyslab_take(uint64_t size);
std::unique_ptr<Slab> copyslab_take_card(uint64_t size);
void copyslab_card_filled(std::optional<uint64_t> bytes);
void copyslab_give_back(std::unique_ptr<Slab> slab);
void copyslab_alive(uint64_t size, bool up);
bool copyslab_wants_compare(const Slab& slab);
void copyslab_compared(const std::vector<uint8_t>& copy, const uint8_t* first, const uint8_t* again, bool busy);
bool copyslab_card_counting();
bool copyslab_card_made(CardKind kind, uint64_t size, uint64_t ns);
void copyslab_card_gone(uint64_t size);
void copyslab_card_not_served(bool window);
bool copyslab_turn(uint64_t start, uint64_t end, size_t object, bool in_class, std::optional<SlabMaker>& maker);
void copyslab_after_wait(bool made, bool holds);
void copyslab_copy_lost(bool beaten);
void copyslab_frame();
void copyslab_report();
void readbacks_copy_gone(Readback& rb, Shadow* copy);
bool readbacks_ranges_kept();
size_t readbacks_insert_range(std::pair<size_t, size_t>* ranges, size_t n, size_t from, size_t to);

// ---- byaddress.cpp: title memory by address.
std::array<uint64_t, 6> byaddr_held();
bool byaddr_ready(const void* list, const void* heap, std::span<const uint64_t> addresses,
                  std::span<const uint32_t> constants, bool writes, vicious_gpu_byaddr_ready_out& out);
// A number is given back only if nothing named its copy for this many
// frames: lists recorded since have run by then.
constexpr uint64_t byaddr_idle_frames() { return 8; }
// Whether a numbered copy with holders references, named in frame used, goes
// in frame now: only the table holds it and nothing named it for
// byaddr_idle_frames() frames (also tests/gpu/test_gpu.cpp).
constexpr bool byaddr_orphaned(size_t holders, uint64_t used, uint64_t now) {
    return holders == 1 && used + byaddr_idle_frames() <= now;
}
#ifdef VICIOUS_DIAGNOSTICS
std::optional<bool> byaddr_directory_in_pc();
std::string byaddr_where_text();
std::tuple<size_t, size_t, uint32_t, uint64_t, uint64_t> byaddr_numbered();
void byaddr_report(double frames);
#endif

// An upload of title memory to a copy in the card's memory, waiting for the
// next submission: the caller copies len bytes from offset in upload to the
// start of copy ahead of the submission's lists.
struct OwnedSend {
    ShadowRef copy;
    Com<ID3D12Resource> upload;
    uint64_t offset = 0;
    uint64_t len = 0;
    // The upload arena it was cut from; -1 for a buffer of its own, which the
    // caller retires once it is on the queue.
    int64_t arena = -1;
};
bool shadow_owned_sends_waiting();
std::vector<OwnedSend> shadow_owned_sends(uint64_t number);

// ---- the copies' handles (shadow_exports.cpp)

// The copy's handle: the copy itself with a reference of the taker's, which
// it hands on or lets go with `shadow_arc_drop`.
const void* shadow_arc(Shadow* s);
void shadow_arc_drop(const void* arc);
// host::retire for a copy (its reference is taken over).
void shadow_retire(ShadowRef s);

// ---- nativeplace.cpp: title memory in place (VICIOUS_NATIVE_PLACE) ----
// The title buffer [start, start + len) as title memory itself, placed in its
// section's heap; none where it cannot be (then a copy is made as before).
ShadowRef nativeplace_copy(uint64_t start, uint64_t len);
// The title's graphics heap [start, start + len) as title memory itself, one
// buffer over the heap, its element lines in the same opened section
// (Shadow::lines, the lead its offset there); none where it cannot be (then
// it is fed as before).
ShadowRef nativeplace_fed(uint64_t start, uint64_t len);
// A buffer of `size` bytes at `offset` of the section a copy in place is
// placed in (Shadow::on_element), or null.
ID3D12Resource* nativeplace_place(const Shadow* s, uint64_t offset, uint64_t size);
// The title shows other pages over [at, at + len) from now on: the buffers in
// place there are made again at their next ask.
void nativeplace_remapped(size_t at, size_t len);
// A copy in place is let go (~Shadow).
void nativeplace_forget(Shadow* s);
// The memory line's companion: the copies in place and why others were not.
void nativeplace_line();
// Whether a copy is title memory in place that is still shown where it was.
inline bool shadow_place_stale(const Shadow* s) {
    return s->in_place && s->place_gone.load(std::memory_order_acquire);
}

}  // namespace vicious::gpu::mirror
