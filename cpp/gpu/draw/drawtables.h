// The descriptor tables' lists of a draw state (drawtables.cpp) and the
// diagnostics' text and captures (drawtext.cpp): their types, and the free
// functions the other draw files call. draw.h includes it before the state.
#pragma once

#include <windows.h>
#include <d3d12.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "bridge/gpudrawtables.h"
#include "bridge/gputitlelist.h"
#include "gpu/commands/commands.h"
#include "gpu/common.h"
#include "gpu/descriptor/descriptor.h"
#include "gpu/descriptor/host.h"
#include "gpu/descriptor/stage.h"
#include "gpu/draw/drawlist.h"
#include "gpu/mirror/shadow.h"
#include "gpu/pipeline/shared.h"

namespace vicious::gpu::draw {

using commands::HostList;
using descriptor::View;
using descriptor::ViewKind;
using resource::Com;

struct Memo;

// A hash for the draw state's maps: integers, and pairs and tuples of them.
struct KeyHash {
    static size_t mix(uint64_t x) {
        x ^= x >> 33;
        x *= 0xff51afd7ed558ccdull;
        x ^= x >> 33;
        x *= 0xc4ceb9fe1a85ec53ull;
        x ^= x >> 33;
        return size_t(x);
    }
    static size_t combine(size_t a, size_t b) { return mix(uint64_t(a) * 0x9e3779b97f4a7c15ull ^ uint64_t(b)); }
    template <typename T>
        requires std::is_integral_v<T> || std::is_enum_v<T>
    size_t operator()(T v) const {
        return mix(uint64_t(v));
    }
    template <typename A, typename B>
    size_t operator()(const std::pair<A, B>& p) const {
        return combine((*this)(p.first), (*this)(p.second));
    }
    template <typename... T>
    size_t operator()(const std::tuple<T...>& t) const {
        size_t h = 0;
        std::apply([&](const auto&... v) { ((h = combine(h, (*this)(v))), ...); }, t);
        return h;
    }
};

// `UsedResource::kind`'s values (the translator's `ResourceType`; 4 + n:
// `Other(n)`).
namespace used_kind {
inline constexpr uint32_t SRV = 0;
inline constexpr uint32_t SAMPLER = 1;
inline constexpr uint32_t CBV = 2;
inline constexpr uint32_t UAV = 3;
}  // namespace used_kind

// A resource kind as the lines name it ("Srv", "Other(5)").
std::string kind_name(uint32_t kind);

// ---- the tables' lists ----

// The counts a list's entries were walked under (`Built`):
// `stage_moved`, and `Seen`'s of the bits of buffer views, of texture views
// and of buffer objects' views emptied.
struct Counts {
    uint64_t moved = 0;
    uint64_t buffers = 0;
    uint64_t textures = 0;
    uint64_t objects = 0;
    bool operator==(const Counts&) const = default;
};

// A view table's list of host view slots (`State::table_lists`): a word per
// slot of the table, the slot its entry's record names (`State::list_entry`)
// for an entry its layout names and the null slot for one it does not (the
// title does not write such a slot: it holds the page's earlier bytes).
// Built once at the first draw or dispatch that reads the table, from its
// description (`descriptor::tablefill_entries`): a transient table is not
// written after its fill, so a later bind finds the list where it lies and
// reads nothing of the table.
//
// The list stands in the part of the title's list it was built in
// (`State::replay`), in the host list it was built for (its words lie in
// that list's scratch memory and name the slots it holds), while the state
// is live as it was then (`State::live`: the staged slots it names stay
// what they show), for the view heap it names slots of, and for a
// persistent table while nothing wrote into the table
// (`descriptor::tablefill_writes`); otherwise it is built again.
//
// The list's words are the table's: every stage that reads the table reads
// them (or its own copy of them with some entries replaced,
// `State::stage_lists`). Making an entry's memory readable is the reading
// stage's work, done for the entries that stage names or selects and no
// others (a table holds views its stages do not all read, and a view with
// no steady answer is made readable at every use); an entry named by its
// bytes' place has the list's read of the fed heap noted at the build,
// whoever reads it (`bytes_word`). So each entry keeps whether that work is
// owed (`OWED`): not done yet, or done with no steady answer (`readable`:
// unordered access through a copy whose writes do not stay, a view the
// title placed, a depth texture, unordered access to a texture), and how
// long the work done stands (`Lasts`, at `LASTS_SHIFT`). A bind does it for
// the owed entries its stage reads, through the entry's view with nothing
// taken (`State::read_entry`), and reads nothing else; with no entry owed
// (`owed`), it reads no entry at all. Which those are it finds without a
// look at the table's other entries: the owed entries are bits by slot
// (`owing`), and so are the entries a stage names
// (`TablePlan::named_bits`).
//
// What undoes that work is an event of the host list, told by the counts
// the state keeps: the list's bits of buffer views or of texture views
// emptied (`Seen`), after which the work of the entries that lasts until
// then (`Lasts::Counts`) is owed again; a write lock on a buffer object
// opened, after which the work of the entries of buffer objects' copies is
// (`Lasts::Opening`); and a staged view's slot that may have moved
// (`stage_moved`), after which the entries are taken again by the function
// that built them. An entry whose copy's card buffer is the layer's
// (`Lasts::List`) owes nothing more while the list stands: the host list
// holds the copy, which is all it needs of it.
//
// A transient table is filled anew for nearly every draw, and most of a
// fill's records are those of the fill before at the same root slot (the
// title's flush fills a table whole when one of its slots was bound). So
// where the list of the fill before would stand but for the new fill, the
// new list is built from it (`State::stand`): an entry whose record's 32
// bytes are the ones its word was found from keeps its word, its owed work
// and how long that lasts, exactly as in a list that stands. The others are
// found as a build finds them; so is a constant view whose place holds
// bytes taken when it was made (a copy on the card, scratch memory): only
// constants the card reads in place are carried, since a fill is at another
// point of the list than the fill before. A single slot of the list's own
// is taken again for the same record, as at a walk again. A list no word of
// which changed keeps its place too.
struct Built {
    // It holds a list.
    bool made = false;
    // Where it stands: the part of the title's list, the host list
    // (`HostList::id`), the state's serial in the order of lists
    // (`State::live`), the view heap (`heap_key`), the persistent table's
    // writes (else 0).
    uint64_t part = 0;
    uint64_t list = 0;
    uint64_t live = 0;
    size_t heap = 0;
    uint64_t writes = 0;
    // The counts its entries' words and work stand under.
    Counts counts;
    // The table's size in slots.
    uint32_t count = 0;
    // The entries its layout names, each its index in the table, its class
    // (`descriptor::TABLE_CLASS_SHIFT`), how long its work done stands
    // (`Lasts`, at `LASTS_SHIFT`), whether its work is owed again at its next
    // use (`OWED`) and what its word is (`Own`, at `OWN_SHIFT`).
    std::vector<uint32_t> entries;
    // How many of `entries` are `OWED`, and which, a bit by the entry's slot
    // of the table.
    uint32_t owed = 0;
    std::vector<uint64_t> owing;
    // By slot of the table, its entry's place in `entries` plus one (0: the
    // layout names none there).
    std::vector<uint16_t> at;
    // The list: a word per slot, at least one.
    std::vector<uint32_t> words;
    // The slots whose word names bytes of the fed heap by their place
    // (`bytes_word`): a stage whose program takes one as a slot alone reads
    // a view of them at it, in a list of its own (`State::stage_lists`).
    std::vector<uint32_t> bytes;
    // Where its words lie: the scratch chunk (its buffer, as a number) and
    // the byte offset there.
    size_t chunk = 0;
    uint64_t offset = 0;
    // A transient table's, for a build from the list of the fill before at
    // this root slot (`State::stand`): whether a list stood here when the
    // fill now bound was bound (`State::set_table`), the layout the list was
    // built from, and by entry the 32 bytes of the record its word was found
    // from (none past the heap's end).
    bool prior = false;
    // An entry shows constants whose bytes were taken when its word was made
    // (a copy on the card, scratch memory): the same table bound again by a
    // new flush takes them anew.
    bool loose = false;
    uint64_t layout = 0;
    std::vector<std::optional<std::array<uint64_t, 4>>> records;
    // The entries and the bytes' slots of the list before, while a build
    // reads them (kept for their room).
    std::vector<uint32_t> before;
    std::vector<uint32_t> before_bytes;
    // During the bind that built the list from the list before: the entries
    // the build found anew, a bit by the entry's slot of the table (their
    // work was done by the build; the carried ones' is owed work).
    std::vector<uint64_t> found;

    // Empties the built list and drops oversized per-vector capacities so
    // idle command lists do not retain megabytes of descriptor-table scratch.
    void reuse();
    // The bytes its vectors hold.
    size_t room() const;
    // Sets `owed` and `owing` by the entries that are `OWED`, and `loose`.
    void owe();
    // Whether the entry at slot `k` of the table is owed.
    bool owes(uint32_t k) const;
};

// The entries of a table a stage reads: those it names (`TablePlan::named`,
// by entry, and as bits) and those a bind selects beside them (by a root
// constant, or moved halves through), in order.
struct Reads {
    std::span<const uint32_t> named;
    std::span<const uint64_t> bits;
    std::span<const uint32_t> picks;

    bool names(uint32_t k) const { return k < named.size() && named[k] != pipeline::NO_KIND; }
    bool has(uint32_t k) const;
};

// The view table a root parameter has, as the title last bound it there:
// its address, what describes it, and its list if it is a transient table
// (a persistent table's is the state's, `State::persistent`).
struct SlotTable {
    uint64_t table = 0;
    descriptor::Described described;
    // Of a table of the views bound: which one (`State::bound`), its size in
    // slots and its count of changes as it was bound here.
    uint8_t of = 0;
    uint32_t count = 0;
    uint64_t changes = 0;
    std::unique_ptr<Built> built = std::make_unique<Built>();

    void forget();
};

// The records of a view table the title did not fill: its state flush hands
// over the records of the views bound (`vicious_gpu_list_flush`), kept here
// by slot of the table, zeros at the slots its layout does not name. Its
// address is that of the first record.
struct BoundTable {
    using Record = std::array<uint64_t, 4>;
    uint64_t layout = 0;
    // The table's size in slots.
    uint32_t count = 0;
    // Moved by every flush that changed a record or what the layout names.
    uint64_t changes = 0;
    // As `descriptor::tablefill_entries` gives them.
    std::vector<uint32_t> entries;
    // The records are in the last block, of `room` slots; a root parameter
    // may name an earlier one until the state is cleared.
    std::vector<std::unique_ptr<Record[]>> blocks;
    size_t room = 0;

    uint64_t address() const { return blocks.empty() ? 0 : reinterpret_cast<uintptr_t>(blocks.back().get()); }
    void take(const vicious_gpu_flush_table& flushed);
    void forget();
    size_t bytes() const { return (blocks.empty() ? 0 : room * sizeof(Record)) + entries.capacity() * 4; }
};

// Where a table's records lie: 32 bytes each from `table` on, for its slots
// below `count`; the others are past the heap's end or the table's.
struct Records {
    uint64_t table = 0;
    uint32_t count = 0;

    // The record of slot `k`; 0 for none.
    uint64_t at(uint32_t k) const { return k < count ? table + uint64_t(k) * 32 : 0; }
};

// Max capacity kept per vector inside a `Built` across list resets.
inline constexpr size_t BUILT_KEEP_BYTES = 4 << 10;
// Max recycled `Built` boxes kept per idle `State`.
inline constexpr size_t BUILT_POOL_MOST = 8;

template <typename T>
void reuse_built_vec(std::vector<T>& v) {
    if (v.capacity() > BUILT_KEEP_BYTES / sizeof(T)) {
        std::vector<T>().swap(v);
    } else {
        v.clear();
    }
}

// What an entry's word in a list is, for a walk again of the list
// (`State::list_entry`): a staged view's slot or the null slot, found again
// at every walk; or the list's own, which stands: a single slot with a view
// of the entry's record made in it, a single slot with the null view made
// for a view staging refused, the place of a constant view's constants or of
// a view's bytes (`bytes_word`).
enum class Own : uint32_t {
    None = 0,
    View = 1,
    Refused = 2,
    Place = 3,
};

inline constexpr uint32_t OWN_SHIFT = 30;
// In an entry of `Built::entries`: making its memory readable is owed at its
// next read by a stage (`Built`).
inline constexpr uint32_t OWED = 1u << 29;
// In an entry of `Built::entries`: where its `Lasts` is (two bits).
inline constexpr uint32_t LASTS_SHIFT = 27;

// How long the work of making an entry's memory readable stands in its list
// (`Built`, `Seen`): until the list's bits of the view's kind are emptied (a
// mirrored copy, a texture); until a write lock on a buffer object opens (a
// buffer object's copy, whose read under an open lock the list must note,
// `resource::bufobj_opened`); while the list stands (a copy whose card
// buffer is the layer's, held by the list; a constant view's place; the
// null slot).
enum class Lasts : uint32_t {
    Counts = 0,
    Opening = 1,
    List = 2,
};

// `Lasts` of an entry of `Built::entries`.
inline Lasts lasts_in(uint32_t entry) {
    switch (entry >> LASTS_SHIFT & 3) {
        case 1:
            return Lasts::Opening;
        case 2:
            return Lasts::List;
        default:
            return Lasts::Counts;
    }
}

// `Own` of an entry of `Built::entries`.
inline Own own_in(uint32_t entry) {
    switch (entry >> OWN_SHIFT) {
        case 1:
            return Own::View;
        case 2:
            return Own::Refused;
        case 3:
            return Own::Place;
        default:
            return Own::None;
    }
}

// An entry of a list (`State::list_entry`): its word, whether its memory's
// work is owed again at its next use, how long the work done stands, and
// what the word is.
struct Entry {
    uint32_t word = 0;
    bool owed = false;
    Lasts lasts = Lasts::Counts;
    Own own = Own::None;
};

// The entries `State::stand` resolved
// anew, by their 32-byte record and class, found again for another slot or
// fill of the same list with the same record. Only the words a list carries
// by record from the list before at the same slot are kept (a staged view's
// slot or the null slot, bytes' place, constants read in place); they stand
// for the same host list, list part, live serial, view heap, staged-here and
// moved count, so any change of those forgets them all. Readiness is checked
// again by the counts, as a carried entry's.
struct EntryCache {
    static constexpr size_t SETS = 256;
    // One cache line.
    struct alignas(64) Slot {
        std::array<uint64_t, 4> record{};
        uint64_t buffers = 0, textures = 0, objects = 0;
        uint32_t word = 0;
        // The epoch (24 bits), then the class, for how long its work lasts and
        // whose the word is (2 bits each), whether the word is bytes' place
        // and whether its work was owed.
        uint32_t tag = 0;
    };
    static constexpr uint32_t NAMED = 0xffffff03, LASTS_AT = 2, OWN_AT = 4, PLACE = 1u << 6, WAS_OWED = 1u << 7;
    struct Key {
        uint64_t list = 0, part = 0, live = 0;
        size_t heap = 0;
        uint64_t moved = 0;
        bool staged = false;
        bool operator==(const Key&) const = default;
    };
    Key key;
    uint32_t epoch = 0;
    uint8_t next_way = 0;
    std::unique_ptr<std::array<Slot, SETS * 2>> slots;

    static size_t set_of(const std::array<uint64_t, 4>& record, uint8_t kind);
    void forget();
    // Forgets everything unless `k` is the key its entries were found under.
    void under(const Key& k);
    // The entry found for `record` of class `kind`: none if not kept, or if
    // the stage reads it (`read`) and its work no longer stands by the counts
    // `now`. Whether its word is bytes' place.
    // (`set`: `set_of` them.)
    std::optional<std::pair<Entry, bool>> find(size_t set, const std::array<uint64_t, 4>& record, uint8_t kind,
                                               const Counts& now, bool read) const;
    void keep(size_t set, const std::array<uint64_t, 4>& record, uint8_t kind, const Entry& entry, bool bytes, const Counts& now);
};
void entry_cache_counted(uint64_t resolved, uint64_t found, uint64_t carried);

// The slots of a host list's own that show bytes, found again by what they
// show, as long as the list holds them: by the title record, those
// `State::view_entry` made (bytes of the heap view, which lie there for the
// run); by buffer, offset and size, the raw views of constants. One place for
// each hash: what lost its place is made again when it comes back.
struct SlotViews {
    static constexpr size_t PLACES = 256;
    struct Slot {
        std::array<uint64_t, 4> record{};
        size_t heap = 0;
        uint32_t epoch = 0;
        uint32_t index = 0;
    };
    uint32_t epoch = 1;
    std::unique_ptr<std::array<Slot, PLACES>> slots;

    void forget();
    Slot& at(const std::array<uint64_t, 4>& record);
    bool holds(const Slot& s, const std::array<uint64_t, 4>& record, size_t heap) const {
        return s.epoch == epoch && s.heap == heap && s.record == record;
    }
};

// Where a table's list is, for `State::built_mut`: in the root slot, or the
// state's for a persistent table.
struct At {
    enum Kind : uint8_t { Slot, Persistent } kind = Slot;
    uint32_t value = 0;

    static At slot(uint8_t s) { return At{Slot, s}; }
    static At persistent(uint32_t i) { return At{Persistent, i}; }
};

// Where a stage's bind reads a table's list's words: the table's, or from
// this word of `Scratch::words` on (`Own`).
struct Source {
    enum Kind : uint8_t { Table, Own } kind = Table;
    At at;
    size_t start = 0;

    static Source table(At a) { return Source{Table, a, 0}; }
    static Source own(size_t s) { return Source{Own, At{}, s}; }
};

// Where a stage's bind reads a table's list (`State::table_lists`): the root
// parameter, the list's words (the table's, or the stage's own: the table's
// with unsigned twins in place, or longer than the table), and where they
// lie.
// The key of a stage's own list in `State::own_tables`: the title heap, the
// table copy's chunk and offset, the program's table plan.
using OwnTableKey = std::tuple<size_t, size_t, uint64_t, size_t>;

struct Placed {
    uint8_t slot = 0;
    Source source;
    size_t len = 0;
    size_t chunk = 0;
    uint64_t offset = 0;
};

// Bits by number, grown as set; emptied by the words set since.
struct Bits {
    std::vector<uint64_t> words;
    std::vector<uint32_t> set_words;

    bool test(size_t n) const { return n / 64 < words.size() && (words[n / 64] & 1ull << (n % 64)) != 0; }
    void set(size_t n);
    void clear();
};

// What a later use of a view made readable needs in the same list
// (`readable`'s answer): nothing until the list's refreshes are emptied, for
// a read (`Read`) or any use (`Any`: a view of nothing); nothing while the
// list stands, for a read or (`writes`: the fed heap's) any use (`Held`: a
// copy whose card buffer is the layer's, which the list holds); nothing
// until a write lock on a buffer object opens, for a read (`Object`);
// nothing until a texture of the list is written, for a read (`Texture`).
struct Steady {
    enum Kind : uint8_t { Read, Any, Held, Object, Texture } kind = Read;
    bool writes = false;

    static Steady of(Kind k) { return Steady{k, false}; }
    static Steady held(bool writes) { return Steady{Held, writes}; }
    Lasts lasts() const;
};

// The staged slots (`descriptor::stage_numbered`) a draw state's tables
// named in its host list, a bit each: named (the state's lists named the
// slot since it was made live, `State::live`), and made readable with
// nothing left to do at a later use in the list (`Steady`). A slot named is
// the same view, of the same copy, while the state stays live, so the bits
// are emptied when it is made live again (a new serial); the made-readable
// bits also at another host list (a reset, a cut). Within the list: the bits
// of a copy whose card buffer is the layer's (`owned_read`, `owned_write`)
// stand, as the list holds the copy; those of a buffer object's copy
// (`object_read`) are emptied when a write lock on an object has opened
// since (`resource::bufobj_opened`, looked at before a bind's first entry);
// those of the other buffer views when the list's refreshes are emptied (a
// title copy, `HostList::refresh_key`); the textures' when a texture of the
// list goes from another use to one that writes it
// (`HostList::texture_writes`).
struct Seen {
    // The state's serial in the order of lists the bits stand under.
    uint64_t live = 0;
    uint64_t list = 0;
    uint64_t refresh = 0;
    uint64_t textures = 0;
    // `resource::bufobj_opened` as last looked at.
    uint64_t opened = 0;
    Bits named;
    // Buffer views ready for a read, for unordered access; texture views
    // ready for a read.
    Bits read;
    Bits write;
    Bits texture;
    // Buffer views of a copy whose card buffer is the layer's, held by the
    // list: ready for a read, for any use (the fed heap's, whose shader
    // writes stay in it); a texture view with nothing to note at a read.
    Bits owned_read;
    Bits owned_write;
    // Buffer views of a buffer object's copy ready for a read.
    Bits object_read;
    // How often the buffer views' bits (`read`, `write`), the texture views'
    // (`texture`) and the buffer objects' (`object_read`) were emptied, each
    // with `named` too: while one stands, every bit of its kind set since
    // stays set (`Counts`).
    uint64_t buffers_emptied = 0;
    uint64_t textures_emptied = 0;
    uint64_t objects_emptied = 0;

    void clear();
    // Every made-readable bit, at another host list or serial.
    void empty_list_bits();
    // Before a bind of `list`'s tables, the state live with serial `live`.
    void begin(const HostList& list, uint64_t live);
    // Whether slot `n`'s view was made readable for a use of `kind` in
    // `list`, with nothing left to do now, and how long that stands;
    // `texture`: it views a texture.
    std::optional<Lasts> ready(const HostList& list, size_t n, uint32_t kind, bool texture);
    // Slot `n`'s view was made readable in `list`, `steady` so.
    void made_ready(const HostList& list, size_t n, Steady steady);
    void refreshes_now(const HostList& list);
    void textures_now(const HostList& list);
    // Before a bind's first entry (and only then: an ask of a buffer
    // object's copy at that bind saw every lock this count includes).
    void objects_now();
};

// A staged entry of a list, for the report's counts (diagnostics builds):
// its slot answered by the kept views' table, by the slot its record
// carried, by the fallback (the binding thread's views of per-frame memory,
// the views of placed memory kept by address), made now; the list's first
// sight of the slot, a later one.
enum class Sight : uint32_t {
    Table,
    Carried,
    Fallback,
    Made,
    First,
    Repeat,
};

void count_view(Sight sight);

// Single dynamic slots a list takes at a time (`State::single`).
inline constexpr uint32_t SINGLES_AT_ONCE = 16;

// The most entries a table's list has: a selected entry past it (an index
// from a root constant) is not written.
inline constexpr uint32_t LIST_MOST = 1u << 14;

// How many of the entries of `table`, a handle that lies in `heap`
// (`descriptor::Heap::index`), lie in the heap: the first so many. Entry k,
// at `table` + 32·k, is at or past the heap's start as `table` is, so it
// lies in the heap exactly when it is below the heap's end
// (`descriptor::Heap::end`): when k < ceil((end − table) / 32). Found once
// for a table, so that no entry's test divides; past these, an entry has no
// record (`State::list_entry` names the null slot).
uint32_t entries_in(const descriptor::Heap& heap, uint64_t table);

// Where a draw reads the constants of a table's constant view
// (`table_constants`).
struct Constants {
    enum Kind : uint8_t {
        // In the heap view (`HostHeap::heap_view`), at this offset in units
        // of 16 bytes: the card reads the fed heap's bytes where they are.
        InHeap,
        // (`Constants::At`) At this byte of a buffer of the host's, on 256
        // bytes with room for the view: a raw view is made of them at a slot
        // of the list's own.
        InBuffer,
    } kind = InHeap;
    uint32_t units = 0;
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    // In the list's scratch memory, filled from title memory.
    bool scratch = false;

    static Constants in_heap(uint32_t units) { return Constants{InHeap, units, {}, 0, false}; }
    static Constants at(Com<ID3D12Resource> buffer, uint64_t offset) {
        return Constants{InBuffer, 0, std::move(buffer), offset, false};
    }
};

// (Bowl this list filled from that spring already. Same spring, no step moved water since: drink from same bowl.
// Bowl is the list's until its reset, and the list's number is never given twice.)
struct FilledBlocks {
    static constexpr size_t PLACES = 256;
    struct Block {
        std::pair<uint64_t, uint64_t> list{};
        uint64_t address = 0, offset = 0;
        uint32_t size = 0;
        ID3D12Resource* buffer = nullptr;
    };
    std::unique_ptr<std::array<Block, PLACES>> blocks;

    Block& at(uint64_t address, uint32_t size) {
        if (!blocks) blocks = std::make_unique<std::array<Block, PLACES>>();
        return (*blocks)[size_t(((address >> 4) ^ (uint64_t(size) << 40)) * 0x9E3779B97F4A7C15ull >> 56)];
    }
};

// A table's constant view of `size` bytes at `address` inside a piece
// (mirror::pieces), not on 256 bytes of its buffer: where no program was
// declared to write the piece, its bytes are its system copy's, read into
// the list's scratch memory now, and the view reads them there. A piece's
// system copy is final while the piece lives (a placed buffer's from its
// place to its release; a vertex copy is not filled again after a bind).
// None where a program was declared to write it (the card's bytes are not
// the system copy's) or with no scratch memory: the copy on the card is
// kept.
std::optional<Constants> piece_constants(const HostList& list, uint64_t address, uint32_t size);

// Where a table's constant view of `size` bytes at `address` reads its
// constants for a draw of `list`: in the heap view of `host`, the title's
// graphics heap fed in the card's memory; the copy on the card where flights
// write them; the host copy of memory the GPU owns (inside a piece, off 256
// bytes: the list's scratch memory, filled now from the piece's system
// copy); else the list's scratch memory, filled when it is submitted (none
// without scratch memory).
std::optional<Constants> table_constants(const HostList& list, descriptor::HostHeap& host, Memo& memo,
                                         FilledBlocks& filled, uint64_t address, uint32_t size);

// For the table of `records`, the entries among the shader's half places
// there (`halves`, their dwords, `HostShader::half_views`) whose view has an
// unsigned twin (resource::halves_looked): (entry, view, twin). Each half
// place's view is counted by its format. `live`: the state's serial in the
// order of lists.
std::vector<std::tuple<uint32_t, View, View>> half_twins(uint64_t live, Records records,
                                                         std::span<const uint32_t> halves);

// The kind a list's entry is made readable as: its class in the table's
// layout (`Built::entries`).
uint32_t entry_kind(uint32_t entry);

// The word of the table entry at `handle` if its record carries bytes of the
// fed heap (`descriptor::stage_carried_bytes`): their place in the heap view
// (the translator's BYTES_IN_HEAP), and the list's read of them noted, as for
// a table's constants (`table_constants`): they are complete before the list
// is closed, and its submission goes behind their copies. No view is made
// and nothing is held; the word stands while the list does. None for any
// other record, and for bytes the heap view does not show on 16 bytes (or
// with no heap view): that entry is a view like any other.
struct Staged;
std::optional<uint32_t> bytes_word(const HostList& list, descriptor::HostHeap& host, const std::optional<Staged>& r);

// A list's entry (its index and class) with what a walk found: what its word
// is (`Own`), whether its work is owed again (`OWED`) and how long the work
// done stands (`Lasts`).
uint32_t walked(uint32_t entry, const Entry& found);

// How long the work of `readable`'s answer stands; with none, it is owed at
// every read.
Lasts lasts_of(std::optional<Steady> steady);

// What a depth view does with its texture: `DEPTH_READ` if the view writes
// no plane the format has (the title's read-only flags, with which the host
// view is made), else `DEPTH_WRITE` (`State::targets_used` notes each).
// `desc` null: the view has no description.
uint32_t depth_state(ID3D12Resource* texture, const D3D12_DEPTH_STENCIL_VIEW_DESC* desc);

// The memory of `view`, a view of a table entry a stage reads as `kind`,
// made readable for a draw of `list`. `staged`: the staged view the list
// took for `view`. What its making resolved is used in place of resolving
// the view again: a buffer view's copy (`Taken::resolved`), and what a use
// of a texture view finds it to be (`descriptor::TextureUse`: the view a
// placed one stands for, the host copy, a cast, an alias). What is left here
// is the list's and the command's: the note of the use, an alias's copy, the
// cast's read or write, the twin's hold. Returns what a later use of the view
// in the same list needs (`Steady`); none: all of this again.
//
// A buffer view's copy whose card buffer is the layer's (`Shadow::owned`:
// the fed heap, pieces, memory the GPU owns, a buffer object's copy) needs
// of the list only that it hold the copy (`shadow_owned_use`), so the answer
// stands while the list does; of a buffer object's copy, until a write lock
// on an object opens (the use under an open lock is noted,
// `resource::bufobj_opened`). Any other copy gets its refresh step, which
// stands until the list's refreshes are emptied. Shaders' writes through a
// copy whose writes do not stay are declared at every use.
std::optional<Steady> readable(const HostList& list, uint32_t kind, const View& view, const descriptor::Taken* staged);

// A table entry's record (`descriptor_staged_record`) with what the draw
// state reads of it at once: its slot found with no lookup (`stage_quick`, the
// guard's note left to `quick`) and the bytes of the fed heap it carries
// (`stage_carried_bytes`).
struct Staged {
    descriptor::Record record;
    std::optional<descriptor::Quick> quick;
    std::optional<std::pair<uint64_t, uint32_t>> bytes;
};
std::optional<Staged> staged_record(uint64_t handle);

// ---- helpers of both files

// A title resource object by its address.
inline const Object* object_at(size_t resource) { return reinterpret_cast<const Object*>(uintptr_t(resource)); }
// The host resource made for title resource `resource` (null: none;
// `resource_host_made`).
ID3D12Resource* host_made_of(size_t resource);
// `host::flights_write`: flights in the air may write title memory
// `[from, to)`.
bool flights_write(uint64_t from, uint64_t to);
// `host::flights_write_only`: what flights in the air may write of
// `[from, to)` is all written through the host copy `copy`.
bool flights_write_only(mirror::Shadow* copy, uint64_t from, uint64_t to);
// Texts as the lines print a list of them: `["a", "b"]`.
std::string debug_strings(const std::vector<std::string>& texts);

#ifdef VICIOUS_DIAGNOSTICS
// ---- the diagnostics' text and captures (drawtext.cpp) ----

// A view in a few words.
std::string describe(const View* view);

// A view `capture::draw_bytes` is to read: its name and kind (`s1+8 srv`),
// the title address and the bytes to read there (at most `BYTES_SLOT`), what
// else to say of it, and where the host holds the bytes: why that is not
// read (`refused`), else the buffer (borrowed), the offset there, what the
// buffer is and the bytes of the view's memory it holds from there. `keep`:
// a reference that holds `buffer` until the read (none: the caller's).
struct ByteView {
    std::string label;
    uint64_t address = 0;
    uint64_t len = 0;
    std::string note;
    std::optional<std::string> refused;
    ID3D12Resource* buffer = nullptr;
    uint64_t at = 0;
    std::string copy;
    uint64_t host_len = 0;
    Com<ID3D12Resource> keep;
};

// Bytes read of a view, at most (capture.cpp `BYTES_SLOT`).
inline constexpr uint64_t BYTES_SLOT = 2048;
// The most bytes one follow reads, over all its elements (capture.cpp
// `FOLLOW_MOST`).
inline constexpr uint64_t FOLLOW_MOST = 1ull << 20;

// The heap pick of a `Follow`: the user data's index, the mask that gives
// the heap slot, and the shift and mask that give the element.
struct Pick {
    uint32_t user = 0;
    uint64_t slot_mask = 0;
    uint32_t shift = 0;
    uint64_t element_mask = 0;
};

// A follow of `VICIOUS_DUMP_DRAW_BYTES` (capture.cpp `Follow`): `len` bytes of
// view `target` from byte `((value >> shift) & mask) * scale`, `value` the
// 32-bit word number `word` of view `source`; `count` elements `stride`
// bytes apart; or a heap pick.
struct Follow {
    std::string target;
    std::string source;
    uint64_t word = 0;
    uint32_t shift = 0;
    uint64_t mask = 0;
    uint64_t scale = 0;
    uint64_t len = 0;
    uint64_t count = 0;
    uint64_t stride = 0;
    std::optional<Pick> pick;
};

// A view a table of the bound pipeline names, for the pass recorder: the
// stage, root parameter, entry and the title's record.
struct PassNamed {
    const char* stage = "";
    uint8_t slot = 0;
    uint32_t entry = 0;
    View view;
};
#endif

}  // namespace vicious::gpu::draw
