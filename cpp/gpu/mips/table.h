// The handle table's own parts, shared by the mips files: the records,
// their changes and transient buffers, the kept store, the queue of ops,
// the premises and the counts. Everything here lives under the one lock of
// the table (`with_mips`) unless it says otherwise.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "bridge/formats.h"
#include "bridge/gpu.h"
#include "core/text.h"
#include "gpu/common.h"
#include "gpu/mips/mips.h"
#include "gpu/share.h"

namespace vicious::gpu::mips {

using resource::TexShape;
using resource::Words;

constexpr auto RELAXED = std::memory_order_relaxed;

// Frames begun so far.
inline uint64_t frame_now() { return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(RELAXED); }

// ---- handles ----

// Bits of a handle's index, and of its generation above it; the bits a
// view's record carries.
constexpr uint32_t INDEX_BITS = 24;
constexpr uint32_t GENERATION_BITS = 16;
constexpr uint32_t RECORD_BITS = INDEX_BITS + GENERATION_BITS;
constexpr uint64_t RECORD_MASK = (uint64_t(1) << RECORD_BITS) - 1;

inline uint64_t handle_of(uint32_t index, uint16_t generation) {
    return HANDLE | uint64_t(generation) << INDEX_BITS | uint64_t(index);
}

// The index and generation of `value`, if it has a handle's shape.
inline std::optional<std::pair<uint32_t, uint16_t>> parts(uint64_t value) {
    if (!is_handle(value) || (value & ~(HANDLE | RECORD_MASK)) != 0) return std::nullopt;
    return std::pair{uint32_t(value & ((uint64_t(1) << INDEX_BITS) - 1)), uint16_t(value >> INDEX_BITS)};
}

// What a handle stands for: a level set read whole into a range of its
// own (the levels from `first` on, laid out from offset 0), or a texture's
// in-place memory (every level at its place in the full layout, per slice,
// of which the levels from `first` on are resident).
enum class Kind : uint32_t { Whole = VICIOUS_GPU_MIPS_WHOLE, InPlace = VICIOUS_GPU_MIPS_IN_PLACE };
inline const char* kind_name(Kind k) { return k == Kind::Whole ? "Whole" : "InPlace"; }

// A mip texture's content but its first level: the hash of its mip file's
// path and the texinfo's index in that file.
struct Content {
    uint32_t path = 0;
    uint32_t index = 0;
};

// A range the title asks for (the front end's description of it).
struct Range {
    Kind kind = Kind::Whole;
    size_t texinfo = 0;
    uint64_t class_key = 0;
    Words desc{};
    uint32_t first = 0;
    uint64_t size = 0;
    bool cpu_read = false;
    bool shifted = false;
    std::optional<Content> content;
};

// What names a mip handle's texture: its content and the first title level
// it holds. Not the file's index or the texinfo's address (reused after an
// unregister), not the texture's key alone (two files may hold it). It has
// no kind: the texels of a level are the same whichever read brought them.
struct Name {
    uint32_t path = 0;
    uint32_t index = 0;
    uint32_t first = 0;
    bool operator==(const Name&) const = default;
};
struct NameHash {
    size_t operator()(const Name& n) const {
        uint64_t h = (uint64_t(n.path) << 32 | n.index) * 0x9E3779B97F4A7C15ull;
        return size_t(h ^ (uint64_t(n.first) * 0xC2B2AE3D27D4EB4Full));
    }
};
// The name as the lines show it.
std::string name_text(const Name& n);
// 14 or 16 words as the lines show them: hexadecimal, in brackets.
std::string words_text(const uint32_t* words, size_t n);

// A piece of a texture: (level, slice).
using Piece = std::pair<uint32_t, uint32_t>;
// With the check (`kept_check`): a hash of the detiled bytes of a piece,
// with the kind and `shifted` of the handle whose read brought it.
struct PieceHash {
    uint64_t hash = 0;
    Kind kind = Kind::Whole;
    bool shifted = false;
};
using Hashes = std::map<Piece, PieceHash>;
using HashesRef = std::shared_ptr<const Hashes>;

// A layout of the layout library as its holder has it now (a relocated or
// shifted one has its levels moved), with the patterns it walks by.
struct MipLayout {
    vicious_tex_layout_t l{};
    std::shared_ptr<const vicious_tex_texture_t> keep;

    vicious_tex_view_t view() const {
        const vicious_tex_pattern_t& p = keep->pattern[0];
        return vicious_tex_view_t{&l, {p.x, p.y, p.z}, {p.len[0], p.len[1], p.len[2]}};
    }
    // The levels it describes (at most the library's).
    uint32_t levels() const { return std::min<uint32_t>(l.mip_count, VICIOUS_TEX_MAX_MIPS); }
};
// A shape's own layout.
inline MipLayout layout_of(const TexShape& shape) { return MipLayout{shape.layout.l(), shape.layout.t}; }

// ---- changes and records ----

// The (level, slice) pieces a change's reads brought: a 16-bit mask of
// levels for each slice (a layout has at most 16 levels), so marking and
// asking for a piece allocate nothing per piece.
struct PieceMask {
    std::vector<uint16_t> slices;
    void insert(const Piece& p) {
        if (p.first >= 16) return;
        if (p.second >= slices.size()) slices.resize(size_t(p.second) + 1, 0);
        slices[p.second] = uint16_t(slices[p.second] | (1u << p.first));
    }
    template <typename It>
    void insert(It from, It to) {
        for (; from != to; ++from) insert(*from);
    }
    bool contains(const Piece& p) const {
        return p.first < 16 && p.second < slices.size() && ((slices[p.second] >> p.first) & 1u) != 0;
    }
};

// A change of a handle's level set (a hand-out's, or one `set_levels`
// opens).
struct Change {
    // Its number in the handle's changes.
    uint64_t id = 0;
    // The first title level the handle holds once it is complete.
    uint32_t first = 0;
    // The title levels it brings, [from, to): those the handle did not hold
    // before it (none for a drop).
    std::pair<uint32_t, uint32_t> brings{0, 0};
    // The texture of its levels; none where the layout library does not
    // know the description, or the host makes no such texture.
    const TexShape* shape = nullptr;
    MipTextureRef hosted;
    // Its buffers not yet landed and detiled.
    uint32_t open = 0;
    bool issued = false;
    // The new levels' pieces detiled from its buffers.
    PieceMask done;
    // The name of its texture, if the handle's content has one.
    std::optional<Name> name;
    // Its texture was found in the store: the change is one of its users
    // and reads nothing (but with the check); with the texture's hashes.
    bool found = false;
    HashesRef found_hashes;
    // With the check: the hashes of the pieces its reads brought.
    Hashes hashes;
};

// A plain image of a texture's level: tight rows (of blocks), slices in
// order.
struct CpuImage {
    std::shared_ptr<const std::vector<uint8_t>> bytes;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t depth = 0;
    uint32_t row_bytes = 0;
    uint32_t rows = 0;
};

// A loaded handle's upload memory, kept until its upload is on the queue:
// the buffer (which keeps the mapping), the mapping's start (the
// footprints' offsets are from there), the footprints.
struct Unsent {
    Com<ID3D12Resource> buffer;
    const uint8_t* base = nullptr;
    std::vector<std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> copies;
};

// A loaded handle's own part of its record.
struct Loading {
    // The texture's memory field names the handle, and whether the front
    // end has said so once (before that the handle lives whatever names
    // it: the title is creating its resource).
    bool field = false;
    bool told = false;
    // The layer's resource objects at the handle that live.
    uint32_t objects = 0;
    // Its upload while the drain has not sent it; whether the drain has
    // sent its upload and exchange.
    std::optional<Unsent> unsent;
    bool sent = false;
};

// The texture a handle shows: its first title level, shape and texture.
struct Shown {
    uint32_t first = 0;
    const TexShape* shape = nullptr;
    MipTextureRef hosted;
};

// A handle's record.
struct Record {
    Range range;
    // `range.desc` as the views' descriptions are compared.
    Words key{};
    // The texture the handle shows (the registry's entry at the handle);
    // none before the first change is complete.
    std::optional<Shown> shown;
    // The name under which the store has the texture shown, if it is the
    // store's; whether it holds every piece of its levels; with the check,
    // its pieces' hashes.
    std::optional<Name> shown_name;
    bool shown_whole = false;
    HashesRef shown_hashes;
    // The first level of the last change opened.
    uint32_t target = 0;
    // Changes not complete, oldest first.
    std::deque<Change> changes;
    uint64_t next_change = 0;
    // With `range.cpu_read`: level 0's slices detiled so far, and the image
    // once they all are.
    std::map<uint32_t, std::vector<uint8_t>> cpu_slices;
    std::optional<CpuImage> cpu_image;
    // A loaded handle's own; none for a mip handle. A loaded handle's range
    // is its texture as one load (no class, whole from level 0, its bytes'
    // size); it has no changes and shows its one texture from its hand-out.
    std::unique_ptr<Loading> loaded;
};

// ---- transient buffers ----

// A transient buffer's bytes, a block of the pool (handles.cpp) that goes
// back to it with the last reference to them: the table's, and one per
// storage request that names memory in them, from the request's enqueue to
// its end. They start as the block's last read left them.
struct Memory {
    std::unique_ptr<uint8_t[]> at;
    size_t len = 0;
    explicit Memory(size_t bytes);
    ~Memory();
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;
};
// The idle blocks of the pool let go: those idle for a while, or all of them
// while the PC is short of memory (`submission`, once a frame).
void blocks_trim();
// The bytes of the idle blocks.
uint64_t blocks_idle();
using MemoryRef = std::shared_ptr<Memory>;

// What a storage request whose destination lies in a transient buffer
// holds from its enqueue to its end: the buffer's memory, and the bytes of
// it the request writes, [from, from + len) from its start.
struct Hold {
    MemoryRef memory;
    size_t from = 0;
    size_t len = 0;
};

// A read made only for the check: the found texture and what filled it,
// and what the read brings had the change not been found.
struct Check {
    Name name;
    Words key{};
    Kind kind = Kind::Whole;
    bool shifted = false;
    uint32_t first = 0;
    std::pair<uint32_t, uint32_t> brings{0, 0};
    const TexShape* shape = nullptr;
    MipTextureRef hosted;
    HashesRef expected;
};

// A transient buffer: the destination of one read of a handle.
struct Buffer {
    uint64_t handle = 0;
    // The change it was asked for; none: its bytes are dropped.
    std::optional<uint64_t> change;
    // Its place in the range's image (from the value of the memory field).
    uint64_t offset = 0;
    // Its bytes: the table's reference, given up when every byte landed.
    MemoryRef memory;
    // The pieces said landed: disjoint ranges from its start, start to end,
    // those that meet or touch joined; the bytes they cover; whether a
    // request into it failed.
    std::map<size_t, size_t> landed;
    size_t covered = 0;
    bool failed = false;
    // With the check, a read of a change answered from the store.
    std::unique_ptr<Check> check;
    // What its detiling needs of its handle and its change, as they were when
    // it was asked for (they do not change while the change is open), so the
    // storage worker that brings the last bytes detiles with no look at the
    // table. None: it asks the table then.
    struct Plan {
        const TexShape* shape = nullptr;
        MipTextureRef hosted;
        std::pair<uint32_t, uint32_t> brings{0, 0};
        Kind kind = Kind::Whole;
        bool cpu = false;
        bool shifted = false;
        uint32_t first = 0;
        Words key{};
    };
    std::optional<Plan> plan;
};

// An index of handles: its next handle's generation and its record.
struct Slot {
    uint16_t generation = 1;
    std::optional<Record> record;
};

// ---- the kept store ----

// A texture of the store.
struct Stored {
    MipTextureRef hosted;
    // The description it is of: a name found with another is not taken.
    Words key{};
    // The handles that show it and the open changes that took it; none:
    // kept, at `since` in `Store::kept`, of `bytes`.
    uint32_t users = 0;
    uint64_t since = 0;
    uint64_t bytes = 0;
    // When it was kept, in ms of the steady clock and in
    // frames, and whether its name was dropped by age before and made again.
    uint64_t kept_ms = 0;
    uint64_t kept_frame = 0;
    bool back = false;
    // Taken back from the kept side at least once.
    bool taken_back = false;
    // With the check: its pieces' hashes.
    HashesRef hashes;
};

// A drop whose bytes the system may count still: submissions started and
// the frame at the drop, the bytes.
struct Going {
    uint64_t started = 0;
    uint64_t frame = 0;
    uint64_t bytes = 0;
};

// The age passes' state: the card's tier of use (0 under 70 % of the
// budget, 1 from 70 %, 2 from 80 %, 3 from 88 %, 4 over it), when the next
// pass may run, the back-off's stretch, the names it dropped and when, and
// the per-second counts of drops and of dropped names made again soon.
struct AgeTrim {
    uint8_t tier = 0;
    uint64_t next_ms = 0;
    uint64_t stretch = 1;
    std::unordered_map<Name, uint64_t, NameHash> dropped;
    uint64_t second_ms = 0;
    uint64_t second[2] = {0, 0};
    std::deque<std::array<uint64_t, 2>> window;
    uint64_t quiet_s = 0;
    // For the minute's line: drops, their bytes, names made again soon.
    uint64_t minute_ms = 0;
    uint64_t minute[3] = {0, 0, 0};
};

// Every complete mip texture on the card by its name.
struct Store {
    std::unordered_map<Name, Stored, NameHash> by_name;
    // The kept side, least recently kept first: by when, the name.
    std::map<uint64_t, Name> kept;
    // Those of them over SMALL_BYTES, by when: [1] the ones a handle took back
    // before. There are tens of thousands kept, most of them small.
    std::set<uint64_t> larger[2];
    uint64_t tick = 0;
    uint64_t kept_bytes = 0;
    std::deque<Going> going;
    // The frame of the last look at the card's memory.
    uint64_t looked = 0;
    // Free bytes of the heaps not counted as room, and when that last changed.
    uint64_t room_off = 0;
    uint64_t room_ms = 0;
    AgeTrim age;

    std::optional<std::pair<MipTextureRef, HashesRef>> find(const Name& name, const Words& key, size_t texinfo);
    bool enter(const Name& name, const Words& key, const MipTextureRef& hosted, HashesRef hashes);
    void release(const Name& name, const MipTextureRef& hosted);
    void trim();
    void age_trim(uint64_t frame, uint64_t used, uint64_t budget, uint64_t target);
    template <typename F>
    void drop_until(uint64_t frame, F&& enough);
    std::optional<uint64_t> drop_at(uint64_t since, uint64_t frame);
    // Off the kept side: a handle shows it again, or it goes.
    void unkeep(uint64_t since, uint64_t bytes);
    const Stored* kept_at(uint64_t since) const;
};

// ---- the table ----

struct Mips {
    std::vector<Slot> slots;
    std::deque<uint32_t> free;
    Store store;
};

// The buffers reads go into, by the address of their bytes, under a lock of
// their own: it is never held with the table's.
struct Buffers {
    std::mutex lock;
    std::map<uintptr_t, Buffer> by_address;
};
Buffers& buffers();

// The table's lock and the table (made at the first call, under the lock);
// the table if a call made it, else null (under the lock).
std::mutex& mips_lock();
Mips& mips_table();
Mips* mips_made();

// What a call under the lock lets go of: dropped once the lock is given back,
// by a thread of the team (share.h), as the last hold of a texture gives its
// memory back: the other threads that ask the table would stand behind that,
// and the title's render thread, whose call it mostly is, is waited for.
struct AfterLock {
    std::vector<MipTextureRef> textures;
    std::vector<Record> records;
    ~AfterLock() {
        if (!textures.empty() || !records.empty()) drop();
    }
    void drop();
};
extern thread_local AfterLock* t_after_lock;

// The table's lock for the title's callers, the render thread most of all,
// which the frame waits for: they go before the storage workers that wait for
// it, and spin for a while before they sleep.
std::unique_lock<std::mutex> lock_mips_first();
// ... and for a storage worker's landed read: it lets those go first. In a
// burst of streaming every worker comes here twice a read, and the render
// thread slept behind them.
std::unique_lock<std::mutex> lock_mips_behind();

template <typename F>
decltype(auto) with_mips(F&& f, bool behind = false) {
    // (Declared before the lock: it goes after it.)
    AfterLock after;
    struct Scope {
        AfterLock* before;
        explicit Scope(AfterLock* now) : before(std::exchange(t_after_lock, now)) {}
        ~Scope() { t_after_lock = before; }
    } scope(&after);
    const auto g = behind ? lock_mips_behind() : lock_mips_first();
    return f(mips_table());
}

// (Door shut: knock few times, go away, false. For work that keeps till next pass.)
std::unique_lock<std::mutex> lock_mips_if_free();

template <typename F>
bool with_mips_if_free(F&& f) {
    AfterLock after;
    struct Scope {
        AfterLock* before;
        explicit Scope(AfterLock* now) : before(std::exchange(t_after_lock, now)) {}
        ~Scope() { t_after_lock = before; }
    } scope(&after);
    const auto g = lock_mips_if_free();
    if (!g.owns_lock()) return false;
    f(mips_table());
    return true;
}

// What the title's threads ask of a handle over and over (whether reads of it
// are still to land, whether it is a loaded texture's), told without the
// table's lock: a word a handle, written under the lock. A read that landed
// is taken off only once the change it completes is, copies queued and all.
class Told {
public:
    struct Word {
        uint64_t bits = 0;
        bool lives() const { return bits >> 63 != 0; }
        bool loaded() const { return (bits >> 62 & 1) != 0; }
        uint16_t generation() const { return uint16_t(bits >> 32); }
        uint32_t reads() const { return uint32_t(bits); }
    };
    Word of(uint32_t index) const {
        const std::atomic<uint64_t>* part = parts_[index >> PART_BITS].load(std::memory_order_acquire);
        return part ? Word{part[index & (PART - 1)].load(std::memory_order_acquire)} : Word{};
    }
    // Under the table's lock: a handle handed out, let go, and a read of it
    // asked for (1) or landed (-1).
    void made(uint32_t index, uint16_t generation, bool loaded) {
        auto& slot = parts_[index >> PART_BITS];
        if (!slot.load(std::memory_order_relaxed)) slot.store(new std::atomic<uint64_t>[PART](), std::memory_order_release);
        word(index).store(uint64_t(1) << 63 | uint64_t(loaded) << 62 | uint64_t(generation) << 32, std::memory_order_release);
    }
    void gone(uint32_t index) { word(index).store(0, std::memory_order_release); }
    void reads(uint32_t index, int32_t more) { word(index).fetch_add(uint64_t(int64_t(more)), std::memory_order_acq_rel); }

private:
    static constexpr uint32_t PART_BITS = 12, PART = 1u << PART_BITS;
    std::atomic<uint64_t>& word(uint32_t index) {
        return parts_[index >> PART_BITS].load(std::memory_order_relaxed)[index & (PART - 1)];
    }
    // (Made as the handles come, never freed.)
    std::array<std::atomic<std::atomic<uint64_t>*>, size_t(1) << (INDEX_BITS - PART_BITS)> parts_{};
};
extern Told g_told;
// The word of `handle` if it is one that lives; else none, with the premise
// its use breaks in `why` (as `record`).
std::optional<Told::Word> told(uint64_t handle, size_t& why);

// Buffers registered and not landed: with none, a request's destination is
// title memory, with no look at the table.
extern std::atomic<uint64_t> g_buffers;

// An op as the table queues it (mips.h's Op, with the table's holds of its
// textures).
struct QueuedOp {
    OpKind kind = OpKind::Upload;
    MipTextureRef into;
    MipTextureRef from;
    Com<ID3D12Resource> buffer;
    std::vector<std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> copies;
    std::vector<std::pair<uint32_t, uint32_t>> subresources;
    uint64_t handle = 0;
    // An exchange: the handle shows an older texture until it is sent.
    bool older = false;
    // Since when it waits for a later drain (GetTickCount64; 0: it does not),
    // and whether the worker has its texture to make.
    uint64_t waits_since = 0;
    bool asked = false;
    // Shed skin to coarser heights: its meat wanted back, share no holds it.
    bool back = false;
    // Suns it squatted.
    uint32_t suns = 0;
};

// The ops queue's lock (taken under the table's, never the reverse) and the
// queue.
std::mutex& ops_lock();
std::vector<QueuedOp>& ops_queue();

// The record of `handle` in the handles' slots, or null with the premise
// its use breaks in `why`: not of a handle's shape or never handed out
// (UNKNOWN), released (STALE).
Record* record_in(std::vector<Slot>& slots, uint64_t handle, size_t& why);
inline Record* record(Mips& m, uint64_t handle, size_t& why) { return record_in(m.slots, handle, why); }
// A mip handle's record, or null with the premise (`record`'s, or
// OTHER_KIND for a loaded handle).
Record* mip_record(Mips& m, uint64_t handle, size_t& why);
// `record` under a handle of its own: HANDLE (no record's) when every index
// is in use.
uint64_t insert(Mips& m, Record record);
// `handle`'s record goes and its index is free.
void free_handle(Mips& m, uint64_t handle);
// The store's textures `r` uses are let go.
void let_go(Store& store, const Record& r);
// `hosted` (of `shape`, from big beast height `first`) `handle`'s hide painting from this sun on, behind `ops`; `finer`:
// grip pointed at coarser heights or none till now.
void exchange(uint64_t handle, const Record& r, uint32_t first, const TexShape* shape, const MipTextureRef& hosted,
              std::vector<QueuedOp> ops, bool finer);
// Completes `r`'s sheds skin that complete, oldest head.
void advance(Store& store, uint64_t handle, Record& r);

// ---- the move out of the emptiest texture heap (move.cpp) ----

// Once a frame (`submission`), without the table's lock:
// wakes the thread that does the moving when its next look is due.
void move_step(uint64_t frame);

// ---- the detiling (detile.cpp) ----

// D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT.
constexpr uint64_t PLACEMENT = 512;

// What a buffer's detiling made: the upload (none: no copy); the upload
// memory's mapping from the start of its buffer (null with no upload); the
// pieces detiled; whether a level it brings lies partly in the buffer, or
// none whole; level 0's slices as plain images; asked for, a hash of each
// piece detiled.
struct Detiled {
    std::optional<QueuedOp> upload;
    const uint8_t* base = nullptr;
    std::vector<Piece> done;
    bool misplaced = false;
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> cpu;
    std::vector<std::pair<Piece, uint64_t>> hashes;
};

// A subresource's footprint, its rows, the bytes of a row with no padding,
// and its bytes.
struct Footprint {
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT f{};
    uint32_t rows = 0;
    uint64_t row_bytes = 0;
    uint64_t bytes = 0;
};

// The layout of a placed texture of description `key`, plane 0; none for
// one the layout library does not know.
std::optional<MipLayout> placed_layout(const Words& key);
// The layout of `key` shifted to start at level `first`, as the title
// shifts it.
std::optional<MipLayout> shifted_layout(const Words& key, uint32_t first);
// Where the layout puts level `level` of slice `slice`: [start, end).
std::pair<uint64_t, uint64_t> place(const MipLayout& layout, uint32_t level, uint32_t slice);
// The subresource of `hosted` (of `shape`) that holds title level `level`
// of slice `slice`, if it holds it.
std::optional<uint32_t> subresource(const TexShape& shape, const MipTexture& hosted, uint32_t level, uint32_t slice);
std::optional<Footprint> footprint(const D3D12_RESOURCE_DESC& d, uint32_t sub);
// Detiles the levels `brings` whose bytes lie whole in a buffer holding the
// range's image from `offset` into upload memory, as uploads into `hosted`.
// `image`: the layout the range's bytes are in and the title level its
// level 0 is, where that is not the texture's own. Bytes detiled are
// counted in `count`; with `hashes` each piece is hashed.
Detiled detile(const TexShape& shape, const MipTextureRef& hosted, std::pair<uint32_t, uint32_t> brings,
               uint64_t offset, const uint8_t* bytes, size_t len, bool cpu,
               const std::pair<MipLayout, uint32_t>* image, size_t count, bool hashes);
// The plain image of level 0 of `r`, once each of its slices was detiled.
std::optional<CpuImage> cpu_image_of(Record& r, const TexShape& shape);

// ---- the kept textures (kept.cpp) ----

// Frames after a drop when its bytes are taken to be free space of the
// heaps by the allocator's own count.
constexpr uint64_t GOING_FRAMES = 3;

// Diagnostics builds with `VICIOUS_KEPT_CHECK=1`: a change answered from the
// store is still read and detiled, and each piece compared.
bool kept_check();
// The pieces a read for the check detiled against what filled the found
// texture.
void compare(const Check& check, uint64_t handle, const std::vector<std::pair<Piece, uint64_t>>& hashes);

// ---- the loaded handles (loaded.cpp) ----

std::optional<CpuImage> level_image(uint64_t handle, uint32_t level);

// ---- premises and counts (premises.cpp) ----

// The premises of the design that could be wrong (premises.cpp names
// them).
constexpr size_t UNKNOWN = 0, STALE = 1, OTHER_DESC = 2, OUTSIDE = 3, UNLANDED = 4, PLACE = 5, NO_CHANGE = 6,
                 OTHER_KIND = 7, LAYOUT = 8, MAPPED = 9, ARENA = 10, READ_OBJECT = 11, NOT_READ = 12, NOT_GIVEN = 13,
                 KEPT_UNNAMED = 14, KEPT_OTHER_DESC = 15, KEPT_READ = 16, KEPT_DIFFERENT = 17, KEPT_NO_BUDGET = 18,
                 PREMISES = 19;
// Since the start, in every build.
extern std::array<std::atomic<uint64_t>, PREMISES> g_wrong;
// A premise found wrong: counted, said once per kind (with `what`).
void premise_said(size_t kind, const std::string& what);
template <typename F>
void premise(size_t kind, F&& what) {
    if (g_wrong[kind].fetch_add(1, RELAXED) == 0) premise_said(kind, what());
}

// Per-frame counts (diagnostics builds).
constexpr size_t HANDED_WHOLE = 0, HANDED_IN_PLACE = 1, GROWN = 2, SHRUNK = 3, RELEASED = 4, READS = 5,
                 READ_BYTES = 6, DETILED_BYTES = 7, CARD_COPIES = 8, CARD_BYTES = 9, VIEWS_DEVICE = 10, EXCHANGED = 11,
                 SLOTS_REMADE = 12, OBJECTS_ASKED = 13, NO_UPLOAD = 14, NOT_DETILED = 15, LOADED_HANDED = 16,
                 LOADED_RELEASED = 17, LOADED_BYTES = 18, UNNAMED = 19, OBJECTS_MADE = 20, IMAGES_UPLOAD = 21,
                 IMAGES_CARD = 22, WAIT_US = 23, DISCARDED_BYTES = 24, RESET_BYTES = 25, SHARED_BYTES = 26,
                 OUTSIDE_ARENA = 27, OUTSIDE_BYTES = 28, NOTES_UNUSED = 29, FROM_SHOWN = 30, FROM_KEPT = 31,
                 NOT_FOUND = 32, READS_SAVED = 33, READ_BYTES_SAVED = 34, KEPT_ENTERED = 35, DROPPED = 36,
                 DROPPED_BYTES = 37, SUPERSEDED = 38, NOT_INDEXED = 39, CHECK_COMPARED = 40, CHECK_DIFFERENT = 41,
                 CHECK_UNCOMPARED = 42, BLOCKS_MADE = 43, COUNTS = 44;
extern std::array<std::atomic<uint64_t>, COUNTS> g_frame;
inline void add(size_t i, uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    g_frame[i].fetch_add(n, RELAXED);
#else
    (void)i;
    (void)n;
#endif
}

// ---- the front end's calls (handles.cpp, loaded.cpp) ----

uint64_t hand_out(const Range& range);
void set_levels(uint64_t handle, uint32_t first);
bool wants_reads(uint64_t handle);
void not_read(uint64_t len);
uint8_t* read_into(uint64_t handle, uint64_t offset, uint64_t len);
void issued(std::span<const uint64_t> handles);
bool reads_pending(uint64_t handle);
void release(uint64_t handle);
std::optional<CpuImage> cpu_image(uint64_t handle);
// Where a storage request's destination lies: in title memory, inside a
// transient buffer (the hold), or refused.
enum class Into { Title, Buffer, Refused };
Into destination(size_t at, size_t len, std::optional<Hold>& hold);
void landed(Hold hold, bool ok);

// A loaded texture at its place.
struct Loaded {
    size_t texture = 0;
    Words desc{};
    size_t memory = 0;
    uint64_t size = 0;
};
uint64_t hand_out_loaded(const Loaded& l);
bool is_loaded(uint64_t handle);
void field_names(uint64_t handle, bool names);
std::optional<std::vector<uint8_t>> memory_start(uint64_t handle, size_t len);
std::vector<std::pair<size_t, size_t>> placed_pages(const std::vector<std::pair<size_t, size_t>>& chunks);
void placed_arena_textures(const std::vector<std::pair<size_t, size_t>>& chunks);
void given_up(uint64_t discarded, uint64_t reset, uint64_t refused);
uint64_t given_up_bytes();
uint64_t kept_bytes();
std::optional<uint64_t> kept_bytes_now();
void make_room();

}  // namespace vicious::gpu::mips
