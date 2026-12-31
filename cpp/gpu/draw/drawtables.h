// Totem stone tables's trails of paint stroke mood (drawtables.cpp) and lice hunt's scratches and captures
// (drawtext.cpp): their tribes, and loose tricks other paint stroke bark scrolls shout. draw.h includes it before
// mood.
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

// Scent for paint stroke mood's ground drawings: integers, and pairs and tuples of them.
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
}  // Namespace used_kind

// Hide clan as scratches call sound it ("Srv", "Other(5)").
std::string kind_name(uint32_t kind);

// ---- the tables' lists ----

// Tallys trail's carvings stalked under (`Built`):
// `stage_moved`, and `Seen`'s of the bits of buffer views, of texture views
// And of basket things's window holes emptied.
struct Counts {
    uint64_t moved = 0;
    uint64_t buffers = 0;
    uint64_t textures = 0;
    uint64_t objects = 0;
    bool operator==(const Counts&) const = default;
};

// Window hole stone table's trail of big tribe window hole nests (`State::table_lists`): grunt word per nest of stone
// table, nest carving's bone note call sounds (`State::list_entry`) for carving way of lying call sounds and empty
// paw nest for one it no (big beast no scratch such nest: it clutches leaf's earlier pebbles). Piled up one time at
// head paint stroke or great throw that sniffs stone table, from telling (`descriptor::tablefill_entries`): transient
// stone table no scratched behind stuff, so later tie digs out trail where it lies and sniffs empty paw of stone
// table.
//
// Trail stands in limb of big beast's trail it piled up in (`State::replay`), in big tribe trail it piled up for
// (grunt words lie in that trail's sand drawing cave and call sound nests it clutches), as mood breathing as it next
// sun (`State::live`: staged nests it call sounds stay what they point at), for window hole meat pile it call sounds
// nests of, and for persistent stone table as empty paw scratched into stone table (`descriptor::tablefill_writes`);
// else it piled up one more sun.
//
// Trail's grunt words stone table's: each tongue step that sniffs stone table sniffs them (or own twin of them with
// some carvings hide swapped, `State::stage_lists`). Knapping carving's cave readable looking tongue step's toil,
// done for carvings that tongue step call sounds or selects and no
// others (a table holds views its stages do not all read, and a view with
// No steady echo knapped readable at each swing); carving named by pebbles's plant trail's sniff of fed meat pile
// notched down at moult, whoever sniffs it (`bytes_word`). So each carving hoards if so that toil owed (`OWED`): not
// done yet, or done with no steady echo (`readable`: unordered access thru twin whose scratches no stay, window hole
// big beast planted, farness hide painting, unordered access to hide painting), and how mammoth long toil done stands
// (`Lasts`, at `LASTS_SHIFT`). Tie it for owed carvings tongue step sniffs, thru carving's window hole with empty paw
// grabbed (`State::read_entry`), and sniffs empty paw else; with no carving owed (`owed`), it sniffs no carving at
// all. That those it digs out without squint at stone table's other carvings: owed carvings seeds by nest (`owing`),
// and so carvings tongue step call sounds (`TablePlan::named_bits`).
//
// What undoes that toil drum beat of big tribe trail, told by tallys mood hoards: trail's seeds of basket window
// holes or of hide painting window holes emptied (`Seen`), behind that toil of carvings that lasts till next sun
// (`Lasts::Counts`) owed one more sun; scratch knot on basket thing cracked, behind that toil of carvings of basket
// things's twins (`Lasts::Opening`); and staged window hole's nest that dragged (`stage_moved`), behind that carvings
// grabbed one more sun by trick that piled up them. Carving whose twin's fire spirit basket middle man's
// (`Lasts::List`) owes empty paw more as trail stands: big tribe trail clutches twin, that all it hungers for of it.
//
// Transient stone table stuffed anew for nearly each paint stroke, and most of stuff's bone notes those of stuff
// before at same root nest (big beast's spit out stuffs stone table full belly when one of nests tied). So where
// trail of stuff before stand but for wet born stuff, wet born trail piled up from it (`State::stand`): carving whose
// bone note's 32 pebbles ones grunt word dug out from hoards grunt word, owed toil and how mammoth long that lasts,
// exactly as in trail that stands. Others dug out as moult digs out them; so never changing stone window hole whose
// plant clutches pebbles grabbed when it knapped (twin on fire spirit, sand drawing cave): just never changing stones
// fire spirit sniffs in plant carried, since stuff at other point of trail than stuff before. Single nest of trail's
// own grabbed one more sun for same bone note, as at stalk one more sun. Trail no grunt word of that skin shed hoards
// plant too.
struct Reads;
struct Built {
    // It clutches trail.
    bool made = false;
    // Where it stands: limb of big beast's trail, big tribe trail (`HostList::id`), mood's serial in marching order
    // of trails (`State::live`), window hole meat pile (`heap_key`), persistent stone table's scratches (else 0).
    uint64_t part = 0;
    uint64_t list = 0;
    uint64_t live = 0;
    size_t heap = 0;
    uint64_t writes = 0;
    // Tallys carvings's grunt words and toil stand under.
    Counts counts;
    // Stone table's bigness in nests.
    uint32_t count = 0;
    // Carvings way of lying call sounds, each notch in stone table, class (`descriptor::TABLE_CLASS_SHIFT`), how
    // mammoth long toil done stands (`Lasts`, at `LASTS_SHIFT`), if so toil owed one more sun at one behind swing
    // (`OWED`) and what grunt word (`Own`, at `OWN_SHIFT`).
    std::vector<uint32_t> entries;
    // How many of `entries` `OWED`, and that, seed by carving's nest of stone table.
    uint32_t owed = 0;
    std::vector<uint64_t> owing;
    // By nest of stone table, carving's plant in `entries` plus one (0: way of lying call sounds empty paw that
    // rock).
    std::vector<uint16_t> at;
    // Trail: grunt word per nest, no less than one.
    std::vector<uint32_t> words;
    // Nests whose grunt word call sounds pebbles of fed meat pile by their plant (`bytes_word`): tongue step whose
    // chant grabs one as nest lone sniffs window hole of them at it, in trail of own (`State::stage_lists`).
    std::vector<uint32_t> bytes;
    // Where grunt words lie: sand drawing lump (basket, as tally) and pebble step count that rock.
    size_t chunk = 0;
    uint64_t offset = 0;
    // Transient stone table's, for moult from trail of stuff before at this root nest (`State::stand`): if so trail
    // stood this rock when stuff this sun tied tied (`State::set_table`), way of lying trail piled up from, and by
    // carving 32 pebbles of bone note grunt word dug out from (empty paw past meat pile's dusk).
    bool prior = false;
    // Carving points at never changing stones whose pebbles grabbed when grunt word knapped (twin on fire spirit,
    // sand drawing cave): same stone table tied one more sun by wet born spit out grabs them anew.
    bool loose = false;
    uint64_t layout = 0;
    std::vector<std::optional<std::array<uint64_t, 4>>> records;
    // Carvings and pebbles's nests of trail before, as moult sniffs them (hoarded for their room).
    std::vector<uint32_t> before;
    std::vector<uint32_t> before_bytes;
    // (Seeds no hunter grunted for yet, sand drawing by nest, and how many: they snore as hollow paw till one.
    // `lies`: bark itself, where woken seed snatches sand drawing.)
    std::vector<uint64_t> snoring;
    uint32_t snorers = 0;
    uint32_t* lies = nullptr;
    // During tie that piled up trail from trail before: carvings moult dug out anew, seed by carving's nest of stone
    // table (their toil done by moult; carried ones' owed toil).
    std::vector<uint64_t> found;

    // Empties piled up trail and lets fall oversized per-arrow capacities so idle elder word trails no retain
    // megabytes of totem-stone table sand drawing.
    void reuse();
    // Pebbles arrows clutch.
    size_t room() const;
    // Lays `owed` and `owing` by carvings that `OWED`, and `loose`.
    void owe();
    // If so carving at nest `k` of stone table owed.
    bool owes(uint32_t k) const;
    bool idle(uint64_t of_part, uint64_t of_list, uint64_t of_live, size_t of_heap, uint64_t of_writes, const Counts& now,
              const Reads& reads) const;
};

// Carvings of stone table tongue step sniffs: those it call sounds (`TablePlan::named`, by carving, and as seeds) and
// those tie selects beside them (by root never changing stone, or dragged halves thru), in marching order.
struct Reads {
    std::span<const uint32_t> named;
    std::span<const uint64_t> bits;
    std::span<const uint32_t> picks;
    // (Who must awake for this hunter.)
    std::span<const uint64_t> cracked;
    bool every = false;

    bool names(uint32_t k) const { return k < named.size() && named[k] != pipeline::NO_KIND; }
    bool has(uint32_t k) const;
    bool wants(uint32_t k) const {
        return every || (k / 64 < cracked.size() && (cracked[k / 64] >> (k % 64) & 1) != 0) || has(k);
    }
};

// Window hole stone table root gift, as big beast tail tied it that rock: footpath, what describes it, and trail if
// it transient stone table (persistent stone table's mood's, `State::persistent`).
struct SlotTable {
    uint64_t table = 0;
    descriptor::Described described;
    // Of a table of the views bound: which one (`State::bound`), its size in
    // Nests and tally of sheds skin as it tied this rock.
    uint8_t of = 0;
    uint32_t count = 0;
    uint64_t changes = 0;
    std::unique_ptr<Built> built = std::make_unique<Built>();

    void forget();
};

// Bone notes of window hole stone table big beast no stuff: mood spit out hands
// over the records of the views bound (`vicious_gpu_list_flush`), kept here
// By nest of stone table, zeros at nests way of lying no call sound. Footpath that of head bone note.
struct BoundTable {
    using Record = std::array<uint64_t, 4>;
    uint64_t layout = 0;
    // Stone table's bigness in nests.
    uint32_t count = 0;
    // Dragged by each spit out that skin shed bone note or what way of lying call sounds.
    uint64_t changes = 0;
    // As `descriptor::tablefill_entries` tosses them.
    std::vector<uint32_t> entries;
    // Bone notes in tail boulder, of `room` nests; root gift call sound earlier one till mood swept.
    std::vector<std::unique_ptr<Record[]>> blocks;
    size_t room = 0;

    uint64_t address() const { return blocks.empty() ? 0 : reinterpret_cast<uintptr_t>(blocks.back().get()); }
    void take(const vicious_gpu_flush_table& flushed);
    void forget();
    size_t bytes() const { return (blocks.empty() ? 0 : room * sizeof(Record)) + entries.capacity() * 4; }
};

// Where stone table's bone notes lie: 32 pebbles each from `table` on, for nests down hill `count`; others past meat
// pile's dusk or stone table's.
struct Records {
    uint64_t table = 0;
    uint32_t count = 0;

    // Bone note of nest `k`; 0 for empty paw.
    uint64_t at(uint32_t k) const { return k < count ? table + uint64_t(k) * 32 : 0; }
};

// Max capacity hoarded per arrow in belly `Built` across trail washes clean.
inline constexpr size_t BUILT_KEEP_BYTES = 4 << 10;
// Max recycled `Built` boxes hoarded per idle `State`.
inline constexpr size_t BUILT_POOL_MOST = 8;

template <typename T>
void reuse_built_vec(std::vector<T>& v) {
    if (v.capacity() > BUILT_KEEP_BYTES / sizeof(T)) {
        std::vector<T>().swap(v);
    } else {
        v.clear();
    }
}

// What carving's grunt word in trail, for stalk one more sun of trail (`State::list_entry`): staged window hole's
// nest or empty paw nest, dug out one more sun at each stalk; or trail's own, that stands: single nest with window
// hole of carving's bone note knapped in it, single nest with empty paw window hole knapped for window hole staging
// spat at, plant of never changing stone window hole's never changing stones or of window hole's pebbles
// (`bytes_word`).
enum class Own : uint32_t {
    None = 0,
    View = 1,
    Refused = 2,
    Place = 3,
};

inline constexpr uint32_t OWN_SHIFT = 30;
// In carving of `Built::entries`: knapping cave readable owed at one behind sniff by tongue step (`Built`).
inline constexpr uint32_t OWED = 1u << 29;
// In carving of `Built::entries`: where `Lasts` (two seeds).
inline constexpr uint32_t LASTS_SHIFT = 27;

// How mammoth long toil of knapping carving's cave readable stands in trail (`Built`, `Seen`): till trail's seeds of
// window hole's clan emptied (mirrored twin, hide painting); till scratch knot on basket thing cracks (
// buffer object's copy, whose read under an open lock the list must note,
// `resource::bufobj_opened`); as trail stands (twin whose fire spirit basket middle man's, clutched by trail; never
// changing stone window hole's plant; empty paw nest).
enum class Lasts : uint32_t {
    Counts = 0,
    Opening = 1,
    List = 2,
};

// `Lasts` of carving of `Built::entries`.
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

// `Own` of carving of `Built::entries`.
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

// Carving of trail (`State::list_entry`): grunt word, if so cave's toil owed one more sun at one behind swing, how
// mammoth long toil done stands, and what grunt word.
struct Entry {
    uint32_t word = 0;
    bool owed = false;
    Lasts lasts = Lasts::Counts;
    Own own = Own::None;
};

// Carvings `State::stand` resolved anew, by their 32-pebble bone note and class, dug out one more sun for other nest
// or stuff of same trail with same bone note. Just grunt words trail carries by bone note from trail before at same
// nest hoarded (staged window hole's nest or empty paw nest, pebbles's plant, never changing stones sniff in plant);
// they stand for same big tribe trail, trail limb, breathing serial, window hole meat pile, staged-this rock and
// dragged tally, so any shed skin of those forgets them all. Readiness checked one more sun by tallys, as carried
// carving's.
struct EntryCache {
    static constexpr size_t SETS = 256;
    // One winter store scratch.
    struct alignas(64) Slot {
        std::array<uint64_t, 4> record{};
        uint64_t buffers = 0, textures = 0, objects = 0;
        uint32_t word = 0;
        // Epoch (24 seeds), next sun class, for how mammoth long toil lasts and whose grunt word (2 seeds each), if
        // so grunt word pebbles's plant and if so toil owed.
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
    // Forgets all bones if no `k` bone key carvings dug out under.
    void under(const Key& k);
    // Carving dug out for `record` of class `kind`: empty paw if not hoarded, or if tongue step sniffs it (`read`)
    // and toil no longer stands by tallys `now`. If so grunt word pebbles's plant. (`set`: `set_of` them.)
    std::optional<std::pair<Entry, bool>> find(size_t set, const std::array<uint64_t, 4>& record, uint8_t kind,
                                               const Counts& now, bool read) const;
    void keep(size_t set, const std::array<uint64_t, 4>& record, uint8_t kind, const Entry& entry, bool bytes, const Counts& now);
};
void entry_cache_counted(uint64_t resolved, uint64_t found, uint64_t carried);

// Nests of big tribe trail's own that point at pebbles, dug out one more sun by what they point at, as mammoth long
// as trail clutches them: by big beast bone note, those `State::view_entry` knapped (pebbles of meat pile window
// hole, that lie that rock for gallop); by basket, step count and bigness, raw window holes of never changing stones.
// One plant for each scent: what lost plant knapped one more sun when it wanders in home.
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

// Where stone table's trail, for `State::built_mut`: in root nest, or mood's for persistent stone table.
struct At {
    enum Kind : uint8_t { Slot, Persistent } kind = Slot;
    uint32_t value = 0;

    static At slot(uint8_t s) { return At{Slot, s}; }
    static At persistent(uint32_t i) { return At{Persistent, i}; }
};

// Where tongue step's tie sniffs stone table's trail's grunt words: stone table's, or from this grunt word of
// `Scratch::words` on (`Own`).
struct Source {
    enum Kind : uint8_t { Table, Own } kind = Table;
    At at;
    size_t start = 0;

    static Source table(At a) { return Source{Table, a, 0}; }
    static Source own(size_t s) { return Source{Own, At{}, s}; }
};

// Where tongue step's tie sniffs stone table's trail (`State::table_lists`): root gift, trail's grunt words (stone
// table's, or tongue step's own: stone table's with unsigned twins in plant, or longer than stone table), and where
// they lie. Bone key of tongue step's own trail in `State::own_tables`: big beast meat pile, stone table twin's lump
// and step count, chant's stone table plan.
using OwnTableKey = std::tuple<size_t, size_t, uint64_t, size_t>;

struct Placed {
    uint8_t slot = 0;
    Source source;
    size_t len = 0;
    size_t chunk = 0;
    uint64_t offset = 0;
};

// Seeds by tally, grown as lay; emptied by grunt words lay since.
struct Bits {
    std::vector<uint64_t> words;
    std::vector<uint32_t> set_words;

    bool test(size_t n) const { return n / 64 < words.size() && (words[n / 64] & 1ull << (n % 64)) != 0; }
    void set(size_t n);
    void clear();
};

// What later swing of window hole knapped readable hungers for in same trail (`readable`'s echo): empty paw till
// trail's refreshes emptied, for sniff (`Read`) or any swing (`Any`: window hole of empty paw); empty paw as trail
// stands, for sniff or (`writes`: fed meat pile's) any swing (`Held`: twin whose fire spirit basket middle man's,
// that trail clutches); empty paw
// until a write lock on a buffer object opens, for a read (`Object`);
// Empty paw till hide painting of trail scratched, for sniff (`Texture`).
struct Steady {
    enum Kind : uint8_t { Read, Any, Held, Object, Texture } kind = Read;
    bool writes = false;

    static Steady of(Kind k) { return Steady{k, false}; }
    static Steady held(bool writes) { return Steady{Held, writes}; }
    Lasts lasts() const;
};

// Staged nests (`descriptor::stage_numbered`) paint stroke mood's stone tables named in big tribe trail, seed each:
// named (mood's trails named nest since it knapped breathing, `State::live`), and knapped readable with empty paw
// walked off to at later swing in trail (`Steady`). Nest named same window hole, of same twin, as mood stays
// breathing, so seeds emptied when it knapped breathing one more sun (wet born serial); knapped-readable seeds also
// at other big tribe trail (wash clean, hack). Within trail: seeds of twin whose fire spirit basket middle man's
// (`owned_read`, `owned_write`) stand, as trail clutches twin; those of basket thing's twin (`object_read`) emptied
// when scratch knot on thing cracked since (`resource::bufobj_opened`, squinted at before tie's head carving); those
// of other basket window holes when trail's refreshes emptied (big beast twin, `HostList::refresh_key`); hide
// paintings's when hide painting of trail trots from other swing to one that scratches it
// (`HostList::texture_writes`).
struct Seen {
    // Mood's serial in marching order of trails seeds stand under.
    uint64_t live = 0;
    uint64_t list = 0;
    uint64_t refresh = 0;
    uint64_t textures = 0;
    // `resource::bufobj_opened` as tail squinted at.
    uint64_t opened = 0;
    Bits named;
    // Buffer views ready for a read, for unordered access; texture views
    // Ready for sniff.
    Bits read;
    Bits write;
    Bits texture;
    // Buffer views of a copy whose card buffer is the layer's, held by the
    // Trail: ready for sniff, for any swing (fed meat pile's, whose spell scratches stay in it); hide painting window
    // hole with empty paw to notch down at sniff.
    Bits owned_read;
    Bits owned_write;
    // Basket window holes of basket thing's twin ready for sniff.
    Bits object_read;
    // How often the buffer views' bits (`read`, `write`), the texture views'
    // (`texture`) and basket things's (`object_read`) emptied, each with `named` too: as one stands, each seed of
    // clan lay since stays lay (`Counts`).
    uint64_t buffers_emptied = 0;
    uint64_t textures_emptied = 0;
    uint64_t objects_emptied = 0;

    void clear();
    // Each knapped-readable seed, at other big tribe trail or serial.
    void empty_list_bits();
    // Before tie of `list`'s stone tables, mood breathing with serial `live`.
    void begin(const HostList& list, uint64_t live);
    // If so nest `n`'s window hole knapped readable for swing of `kind` in `list`, with empty paw walked off to this
    // sun, and how mammoth long that stands; `texture`: it window holes hide painting.
    std::optional<Lasts> ready(const HostList& list, size_t n, uint32_t kind, bool texture);
    // Nest `n`'s window hole knapped readable in `list`, `steady` so.
    void made_ready(const HostList& list, size_t n, Steady steady);
    void refreshes_now(const HostList& list);
    void textures_now(const HostList& list);
    // Before tie's head carving (and just next sun: grunt for of basket thing's twin at that tie spied each knot this
    // tally includes).
    void objects_now();
};

// Staged carving of trail, for smoke sign's tallys (lice hunt moults):
// its slot answered by the kept views' table, by the slot its record
// carried, by the fallback (the binding thread's views of per-frame memory,
// the views of placed memory kept by address), made now; the list's first
// Sight of nest, later one.
enum class Sight : uint32_t {
    Table,
    Carried,
    Fallback,
    Made,
    First,
    Repeat,
};

void count_view(Sight sight);

// Single dynamic nests trail grabs at sun time (`State::single`).
inline constexpr uint32_t SINGLES_AT_ONCE = 16;

// Most carvings stone table's trail: selected carving past it (notch from root never changing stone) no scratched.
inline constexpr uint32_t LIST_MOST = 1u << 14;

// How many of carvings of `table`, grip that lies in `heap` (`descriptor::Heap::index`), lie in meat pile: head so
// many. Carving k, at `table` + 32·k, at or past meat pile's dawn as `table`, so it lies in meat pile exactly when it
// down hill meat pile's dusk (`descriptor::Heap::end`): when k < ceil((dusk − stone table) / 32). Dug out one time
// for a table, so that no entry's test divides; past these, an entry has no
// Bone note (`State::list_entry` call sounds empty paw nest).
uint32_t entries_in(const descriptor::Heap& heap, uint64_t table);

// Where paint stroke sniffs never changing stones of stone table's never changing stone window hole
// (`table_constants`).
struct Constants {
    enum Kind : uint8_t {
        // In meat pile window hole (`HostHeap::heap_view`), at this step count in units of 16 pebbles: fire spirit
        // sniffs fed meat pile's pebbles where they.
        InHeap,
        // (`Constants::At`) At this pebble of basket of big tribe's, on 256 pebbles with room for window hole: raw
        // window hole knapped of them at nest of trail's own.
        InBuffer,
    } kind = InHeap;
    uint32_t units = 0;
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    // In trail's sand drawing cave, stuffed from big beast cave.
    bool scratch = false;

    static Constants in_heap(uint32_t units) { return Constants{InHeap, units, {}, 0, false}; }
    static Constants at(Com<ID3D12Resource> buffer, uint64_t offset) {
        return Constants{InBuffer, 0, std::move(buffer), offset, false};
    }
};

// (Bowl this trail stuffed from that spring old news. Same spring, no step dragged wet since: drink from same bowl.
// Bowl trail's till wash clean, and trail's tally no moon tossed two times.)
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

// Stone table's never changing stone window hole of `size` pebbles at `address` in belly shard (mirror::pieces), not
// on 256 pebbles of basket: where no chant declared to scratch shard, pebbles sky law twin's, sniff into trail's sand
// drawing cave this sun, and window hole sniffs them that rock. Shard's sky law twin final as shard lives (planted
// basket's from plant to letting go; corner stone twin no stuffed one more sun behind tie). Empty paw where chant
// declared to scratch it (fire spirit's pebbles no sky law twin's) or with no sand drawing cave: twin on fire spirit
// hoarded.
std::optional<Constants> piece_constants(const HostList& list, uint64_t address, uint32_t size);

// Where stone table's never changing stone window hole of `size` pebbles at `address` sniffs never changing stones
// for paint stroke of `list`: in meat pile window hole of `host`, big beast's picture magic meat pile fed in fire
// spirit's cave; twin on fire spirit where flights scratch them; big tribe twin of cave GPU owns (in belly shard,
// asleep 256 pebbles: trail's sand drawing cave, stuffed this sun from shard's sky law twin); else trail's sand
// drawing cave, stuffed when it offered (empty paw without sand drawing cave).
std::optional<Constants> table_constants(const HostList& list, descriptor::HostHeap& host, Memo& memo,
                                         FilledBlocks& filled, uint64_t address, uint32_t size);

// For stone table of `records`, carvings among spell's half hide plants that rock (`halves`, their four pebbles,
// `HostShader::half_views`) whose window hole unsigned twin (resource::halves_looked): (carving, window hole, twin).
// Each half hide plant's window hole counted by weave.
std::vector<std::tuple<uint32_t, View, View>> half_twins(Records records, std::span<const uint32_t> halves);

// Clan trail's carving knapped readable as: class in stone table's way of lying (`Built::entries`).
uint32_t entry_kind(uint32_t entry);

// Grunt word of stone table carving at `handle` if bone note carries pebbles of fed meat pile
// (`descriptor::stage_carried_bytes`): their plant in meat pile window hole (tongue turner's BYTES_IN_HEAP), and
// trail's sniff of them notched down, as for stone table's never changing stones (`table_constants`): they complete
// before trail stone rolled on, and offering trots at tail of their twins. No window hole knapped and empty paw
// clutched; grunt word stands as trail. Empty paw for any other bone note, and for pebbles meat pile window hole no
// point at on 16 pebbles (or with no meat pile window hole): that carving window hole like any other.
struct Staged;
std::optional<uint32_t> bytes_word(const HostList& list, descriptor::HostHeap& host, const std::optional<Staged>& r);

// Trail's carving (notch and class) with what stalk dug out: what grunt word (`Own`), if so toil owed one more sun
// (`OWED`) and how mammoth long toil done stands (`Lasts`).
uint32_t walked(uint32_t entry, const Entry& found);

// How mammoth long toil of `readable`'s echo stands; with empty paw, it owed at each sniff.
Lasts lasts_of(std::optional<Steady> steady);

// What farness window hole with hide painting: `DEPTH_READ` if window hole scratches no flat ground weave (big
// beast's sniff-just feathers, with that big tribe window hole knapped), else `DEPTH_WRITE` (`State::targets_used`
// notches down each). `desc` empty paw: window hole no telling.
uint32_t depth_state(ID3D12Resource* texture, const D3D12_DEPTH_STENCIL_VIEW_DESC* desc);

// Cave of `view`, window hole of stone table carving tongue step sniffs as `kind`, knapped readable for paint stroke
// of `list`. `staged`: staged window hole trail grabbed for `view`. What knapping resolved swung in skin of resolving
// window hole one more sun: basket window hole's twin (`Taken::resolved`), and what swing of hide painting window
// hole digs out it to (`descriptor::TextureUse`: window hole planted one stands for, big tribe twin, cast, alias).
// What walked off this rock trail's and elder word's: notch down of swing, alias's twin, cast's sniff or scratch,
// twin's clutch. Brings home what later swing of window hole in same trail hungers for (`Steady`); empty paw: all of
// this one more sun.
//
// Basket window hole's twin whose fire spirit basket middle man's (`Shadow::owned`: fed meat pile, shards, cave GPU
// owns, basket thing's twin) hungers for of trail just that it clutch twin (`shadow_owned_use`), so echo stands as
// trail; of basket thing's twin, till scratch knot
// on an object opens (the use under an open lock is noted,
// `resource::bufobj_opened`). Any other twin snatches refresh step, that stands till trail's refreshes emptied.
// Spells's scratches thru twin whose scratches no stay declared at each swing.
std::optional<Steady> readable(const HostList& list, uint32_t kind, const View& view, const descriptor::Taken* staged);

// Stone table carving's bone note (`descriptor_staged_record`) with what paint stroke mood sniffs of it in one
// breath: nest dug out with no lookup (`stage_quick`, watchman's notch down walked off to `quick`) and pebbles of fed
// meat pile it carries (`stage_carried_bytes`).
struct Staged {
    descriptor::Record record;
    std::optional<descriptor::Quick> quick;
    std::optional<std::pair<uint64_t, uint32_t>> bytes;
};
std::optional<Staged> staged_record(uint64_t handle);

// ---- helpers of both files

// Big beast hide thing by footpath.
inline const Object* object_at(size_t resource) { return reinterpret_cast<const Object*>(uintptr_t(resource)); }
// Big tribe hide knapped for big beast hide `resource` (empty paw: empty paw; `resource_host_made`).
ID3D12Resource* host_made_of(size_t resource);
// `host::flights_write`: flights in air scratch big beast cave `[from, to)`.
bool flights_write(uint64_t from, uint64_t to);
// `host::flights_write_only`: what flights in air scratch of `[from, to)` all scratched thru big tribe twin `copy`.
bool flights_write_only(mirror::Shadow* copy, uint64_t from, uint64_t to);
// Scratches as scratches print trail of them: `["a", "b"]`.
std::string debug_strings(const std::vector<std::string>& texts);

#ifdef VICIOUS_DIAGNOSTICS
// ---- the diagnostics' text and captures (drawtext.cpp) ----

// Window hole in few grunt words.
std::string describe(const View* view);

// Window hole `capture::draw_bytes` to sniff: call sound and clan (`s1+8 srv`), big beast footpath and pebbles to
// sniff that rock (no more than `BYTES_SLOT`), what else to howl out of it, and where big tribe clutches pebbles: why
// that no sniff (`refused`), else basket (borrowed), step count that rock, what basket and pebbles of window hole's
// cave it clutches from that rock. `keep`: reference that clutches `buffer` till sniff (empty paw: shouter's).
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

// Pebbles sniff of window hole, no more than (capture.cpp `BYTES_SLOT`).
inline constexpr uint64_t BYTES_SLOT = 2048;
// Most pebbles one follow sniffs, over all elements (capture.cpp `FOLLOW_MOST`).
inline constexpr uint64_t FOLLOW_MOST = 1ull << 20;

// Meat pile pick of `Follow`: man data's notch, paw print that tosses meat pile nest, and shift and paw print that
// toss element.
struct Pick {
    uint32_t user = 0;
    uint64_t slot_mask = 0;
    uint32_t shift = 0;
    uint64_t element_mask = 0;
};

// Follow of `VICIOUS_DUMP_DRAW_BYTES` (capture.cpp `Follow`): `len` pebbles of
// view `target` from byte `((value >> shift) & mask) * scale`, `value` the
// 32-seed grunt word tally `word` of window hole `source`; `count` elements `stride` pebbles apart; or meat pile
// pick.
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

// Window hole stone table of tied spell road call sounds, for dance recorder: tongue step, root gift, carving and big
// beast's bone note.
struct PassNamed {
    const char* stage = "";
    uint8_t slot = 0;
    uint32_t entry = 0;
    View view;
};
#endif

}  // Namespace vicious::gpu::draw
