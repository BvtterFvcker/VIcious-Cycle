// The handle table's own parts, shared by the mips files: the records,
// their changes and transient buffers, the kept store, the queue of ops,
// the premises and the counts. Everything here lives under the one lock of
// the table (`with_mips`) unless it says otherwise.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "bridge/formats.h"
#include "bridge/gpu.h"
#include "gpu/common.h"
#include "gpu/mips/mips.h"

namespace vicious::gpu::mips {

using resource::TexShape;
using resource::Words;

constexpr auto RELAXED = std::memory_order_relaxed;

// Frames begun so far.
inline uint64_t frame_now() { return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(RELAXED); }

// Switch text: trimmed (ASCII white space), and lowercased; a number as a
// u64 (an optional '+', decimal digits, no overflow).
std::string trim_ws(std::string_view text);
std::string trimmed_lower(std::string_view text);
std::optional<uint64_t> parse_u64(std::string_view text);
// A text as the lines quote one (quoted, with its escapes).
std::string debug_str(std::string_view text);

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

// A texinfo's mip slot in the title's array: its index (the u16 at
// texinfo+6) and the class's level entries (a level count `k` starts at
// entry `entries - k`).
struct TitleSlot {
    uint16_t index = 0;
    uint32_t entries = 0;
};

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
    std::optional<TitleSlot> slot;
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
    std::set<Piece> done;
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

// A transient buffer's bytes (zeroed), freed with the last reference to
// them: the table's, and one per storage request that names memory in
// them, from the request's enqueue to its end.
struct Memory {
    std::unique_ptr<uint8_t[]> at;
    size_t len = 0;
};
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
    // With the check: its pieces' hashes.
    HashesRef hashes;
    // The title's mip slot of the range that made it (the eviction order).
    std::optional<TitleSlot> slot;
};

// A drop whose bytes the system may count still: submissions started and
// the frame at the drop, the bytes.
struct Going {
    uint64_t started = 0;
    uint64_t frame = 0;
    uint64_t bytes = 0;
};

// Every complete mip texture on the card by its name.
struct Store {
    std::unordered_map<Name, Stored, NameHash> by_name;
    // The kept side, least recently kept first: by when, the name.
    std::map<uint64_t, Name> kept;
    uint64_t tick = 0;
    uint64_t kept_bytes = 0;
    std::deque<Going> going;
    // The frame of the last look at the card's memory.
    uint64_t looked = 0;

    std::optional<std::pair<MipTextureRef, HashesRef>> find(const Name& name, const Words& key, size_t texinfo);
    bool enter(const Name& name, const Words& key, const MipTextureRef& hosted, HashesRef hashes,
               std::optional<TitleSlot> slot);
    void release(const Name& name, const MipTextureRef& hosted);
    void trim();
    std::pair<uint64_t, uint64_t> drop_for(uint64_t need, uint64_t frame);
    std::optional<uint64_t> drop_oldest(uint64_t frame);
    std::optional<uint64_t> drop_at(uint64_t since, uint64_t frame, std::optional<uint8_t> tier);
};

// ---- the table ----

struct Mips {
    std::vector<Slot> slots;
    std::deque<uint32_t> free;
    // By the address of their bytes.
    std::map<uintptr_t, Buffer> buffers;
    Store store;
};

// The table's lock and the table (made at the first call, under the lock);
// the table if a call made it, else null (under the lock).
std::mutex& mips_lock();
Mips& mips_table();
Mips* mips_made();

template <typename F>
decltype(auto) with_mips(F&& f) {
    std::lock_guard g(mips_lock());
    return f(mips_table());
}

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
// `hosted` (of `shape`, from title level `first`) is `handle`'s texture
// from now on, after `ops`.
void exchange(uint64_t handle, const Record& r, uint32_t first, const TexShape* shape, const MipTextureRef& hosted,
              std::vector<QueuedOp> ops);
// Completes `r`'s changes that are complete, oldest first.
void advance(Store& store, uint64_t handle, Record& r);

// ---- the move out of the emptiest texture heap (move.cpp) ----

// VICIOUS_CARD_MOVE: once a frame, under the table's lock (`submission`).
void move_step(Mips& m);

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

// `VICIOUS_KEPT_CAP_MB`: off (none), report only, or a cap in bytes.
struct KeptCap {
    bool report = false;
    uint64_t cap = 0;
};
const std::optional<KeptCap>& kept_cap();

constexpr size_t C_FROM_KEPT = 0, C_FROM_KEPT_BYTES = 1, C_FROM_SHOWN = 2, C_NOT_FOUND = 3, C_READS_SAVED = 4,
                 C_READ_BYTES_SAVED = 5, C_ENTERED = 6, C_ENTERED_BYTES = 7, C_DROPPED_BUDGET = 8,
                 C_DROPPED_BUDGET_BYTES = 9, C_DROPPED_CAP = 10, C_DROPPED_CAP_BYTES = 11, C_SUPERSEDED = 12,
                 C_COUNTS = 13;
extern std::array<std::atomic<uint64_t>, C_COUNTS> g_cap;
extern std::atomic<uint64_t> g_cap_peak_bytes;
extern std::atomic<uint64_t> g_cap_peak_count;
inline void cap_add(size_t i, uint64_t n) {
    if (kept_cap()) g_cap[i].fetch_add(n, RELAXED);
}

// Diagnostics builds with `VICIOUS_KEPT_CHECK=1`: a change answered from the
// store is still read and detiled, and each piece compared.
bool kept_check();
// The pieces a read for the check detiled against what filled the found
// texture.
void compare(const Check& check, uint64_t handle, const std::vector<std::pair<Piece, uint64_t>>& hashes);

// ---- the eviction order (keptorder.cpp) ----

namespace order {

// Tiers, evicted lowest first: far, unknown, near, requested now.
constexpr uint8_t TIER_FAR = 0, TIER_UNKNOWN = 1, TIER_NEAR = 2, TIER_REQUESTED = 3;

// A kept texture as a decision scans it: since, bytes, slot, first level.
struct Candidate {
    uint64_t since = 0;
    uint64_t bytes = 0;
    std::optional<TitleSlot> slot;
    uint32_t first = 0;
};

using Clock = std::chrono::steady_clock;

// The start of a decision that may drop: none with the switch off.
std::optional<Clock::time_point> begin();
void decided(std::optional<Clock::time_point> from, uint64_t n, uint64_t ordered, uint64_t fell_back,
             uint64_t requested, uint64_t kept);
// The slot base for a decision in the title's order, if it is to be used.
std::optional<size_t> use_base();
// The kept textures to drop for `need` bytes in the title's order, from the
// kept side oldest first (`next` gives each, false at the end; asked only as
// far as the scan goes): (tier, since) in drop order. The caller drops past
// the list least recently kept first.
std::vector<std::pair<uint8_t, uint64_t>> victims(size_t base, const std::function<bool(Candidate&)>& next,
                                                  uint64_t need);
void frame_sample(uint64_t frame);
void kept(const Name& name, uint64_t bytes, std::optional<TitleSlot> slot, uint64_t kept_bytes);
void asked(const Name& name, bool hit, uint64_t bytes);
void gone(const Name& name);
void dropped(const Name& name, uint64_t bytes, std::optional<TitleSlot> slot, std::optional<uint8_t> tier);
void signals(size_t base, size_t slots_rva, std::optional<std::array<size_t, 3>> hooks);

}  // namespace order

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
                 READ_BYTES = 6, DETILED_BYTES = 7, CARD_COPIES = 8, CARD_BYTES = 9, VIEWS = 10, VIEWS_DEVICE = 11,
                 EXCHANGED = 12, SLOTS_REMADE = 13, OBJECTS_ASKED = 14, NO_UPLOAD = 15, NOT_DETILED = 16,
                 LOADED_HANDED = 17, LOADED_RELEASED = 18, LOADED_BYTES = 19, UNNAMED = 20, OBJECTS_MADE = 21,
                 IMAGES_UPLOAD = 22, IMAGES_CARD = 23, WAIT_US = 24, DISCARDED_BYTES = 25, RESET_BYTES = 26,
                 SHARED_BYTES = 27, OUTSIDE_ARENA = 28, OUTSIDE_BYTES = 29, NOTES_UNUSED = 30, FROM_SHOWN = 31,
                 FROM_KEPT = 32, NOT_FOUND = 33, READS_SAVED = 34, READ_BYTES_SAVED = 35, KEPT_ENTERED = 36,
                 DROPPED = 37, DROPPED_BYTES = 38, SUPERSEDED = 39, NOT_INDEXED = 40, CHECK_COMPARED = 41,
                 CHECK_DIFFERENT = 42, CHECK_UNCOMPARED = 43, COUNTS = 44;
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
void issued(uint64_t handle);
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

}  // namespace vicious::gpu::mips
