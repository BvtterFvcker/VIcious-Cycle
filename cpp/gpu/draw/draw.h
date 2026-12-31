// Paint strokes on big tribe GPU (decision 0007, step 3). Trail hoards mood big beast lays for paint strokes (spell
// road, totem meat piles, root gifts,
// vertex and index buffers, targets); each draw then brings the host list up
// To date: big tribe spell road and our root hand print, man data tongue turned spells sniff, big tribe twins of
// baskets and totems they sniff, and moods of hide paintings involved. Mood big tribe hoards
// across draws (viewports, scissors, blend factor, stencil reference,
// Topology, throw marks) lay on big tribe trail as big beast lays it.
//
// draw.cpp: mood, setters, throw marks and input baskets;
// drawbind.cpp: a bind (pipeline, roots, the heap's buffer views);
// drawcmds.cpp: paint strokes, great throws and indirect executions; drawtables.cpp: totem stone tables's trails;
// drawtext.cpp: lice hunt's scratches and captures.
#pragma once

#include <windows.h>
#include <d3d12.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "bridge/gpudraw.h"
#include "gpu/common.h"
#include "gpu/descriptor/descriptor.h"
#include "gpu/descriptor/host.h"
#include "gpu/descriptor/stage.h"
#include "gpu/draw/drawlist.h"
#include "gpu/draw/drawtables.h"
#include "gpu/pipeline/shared.h"
#include "shader/emit/shader.h"
#include "shader/emit/sites.h"

namespace vicious::gpu::draw {

using pipeline::HostPipeline;
using pipeline::UsedResource;

inline constexpr const char* TARGET = "vicious_gpu::draw";

// Root gift as big beast lay it: totem stone table's head totem (footpath in meat pile, `a`), never changing stones
// (`words`), or root window hole's GPU footpath (`a`) and bigness engine's setter stored for it good paw before tie
// (`b`; rootsize; 0: empty paw).
struct Root {
    enum class Kind : uint8_t { None, Table, Constants, View };
    Kind kind = Kind::None;
    uint64_t a = 0;
    uint64_t b = 0;
    std::vector<uint32_t> words;
};

#pragma pack(push, 1)
struct VertexView {
    uint64_t address = 0;
    uint32_t size = 0;
    uint32_t stride = 0;
};
struct IndexView {
    uint64_t address = 0;
    uint32_t size = 0;
    uint32_t format = 0;
};
#pragma pack(pop)
static_assert(sizeof(VertexView) == 16 && sizeof(IndexView) == 16);

// What farness window hole with hide painting (`depth_state`): scratches it or just trials it, as legacy mood of each
// (`HostList::uses`).
inline constexpr uint32_t DEPTH_WRITE = 0x10;
inline constexpr uint32_t DEPTH_READ = 0x20;

// Big beast's topologies big tribe no (primitive).
inline constexpr uint32_t TRIANGLE_FAN = 6;
inline constexpr uint32_t RECTANGLES = 17;
inline constexpr uint32_t LINE_LOOP = 18;
inline constexpr uint32_t QUADS = 19;
inline constexpr uint32_t QUAD_STRIP = 20;

// What four pack taste paw print to paint stroke (`State::quad_class`): each dot of four pack as spell road's own
// taste paw print it (smeared with spell road), or seed `(x & 1) | (y & 1) << 1` lay where dot at hole standing place
// (x, y) taste enabled, and if so dot some of tastes but not all (smeared as if all: variant kills full belly dots).
struct Quad {
    bool whole = true;
    uint32_t pixels = 0;
    bool partial = false;
};

// Who grunts for tie deer path for big tribe twin by footpath, for tallys (`drawstat::FINDS` + this, but for tail).
enum class Asker : uint8_t { Vertex, Index, RootCbv, ViewBias, Constants, Indirect, TableView, RootSrv };
const char* asker_words(Asker asker);

// Mood's plant in marching order of trails (descriptor::stage::Live): breathing from head tie of stone tables thru
// trails till trail gallop or wash clean.
struct Live {
    uint64_t at = 0;
    // Serial, tossed this sun if it no breathing.
    uint64_t begin() {
        if (at == 0) at = vicious_gpu_stage_live_begin();
        return at;
    }
    // Serial, 0 if it no breathing.
    uint64_t serial() const { return at; }
    // It breathing no more: what lain down and squatted just for it tossed home.
    void end() {
        if (at != 0) vicious_gpu_stage_live_end(std::exchange(at, 0));
    }
    Live() = default;
    Live(const Live&) = delete;
    Live& operator=(const Live&) = delete;
    ~Live() { end(); }
};

// Big tribe twins `shadow_find` tossed trail's paint strokes, by (footpath, length), one per nest by scent of two
// (later echo grabs nest); pebbles of fed meat pile grunted back up trail of it (`Memo::find`). Echo stands as no
// shed skin told (`stage_seq`: each shed skin of what dig out echos for footpath told), in sunrise it tossed in.
// Emptied when tally drags or sunrise sheds skin (at one behind grunt for), and when trail's stone tables done or
// mood swept: it clutches twins no longer than trail's own refreshes, and no moon hoards hole of cave out of cave
// baskets from wave on trot one time trail gallop.
struct Memo {
    static constexpr size_t SLOTS = 64;
    struct Slot {
        uint64_t address = 0;
        uint64_t len = 0;
        mirror::ShadowRef shadow;
    };
    std::vector<Slot> slots;
    // Nests that clutch echo.
    size_t filled = 0;
    // Tally of sheds skin and sunrise echos tossed at.
    uint64_t seq = 0;
    uint64_t frame = 0;

    void clear();
    // Twin `shadow_find(address, len)` tosses this sun: hoarded, or dug out and hoarded.
    mirror::ShadowRef find(uint64_t address, uint64_t len, Asker asker);
};

// Temporaries of tie, hoarded with trail's mood so that tie digs empty paw. Each emptied where it stuffed; what one
// clutches betwixt ties no moon sniff.
struct Scratch {
    // Tongue step's man-data four pebbles (`State::bind`).
    std::vector<uint32_t> values;
    // Stone tables's man-data four pebbles of tongue step that sniffs stone tables thru trails, by root gift
    // (`State::table_lists`).
    std::vector<std::pair<uint8_t, uint32_t>> made;
    // `State::memory_ready`: root window holes's footpaths and root never changing stones.
    std::vector<uint64_t> addresses;
    std::vector<uint32_t> constants;
    // `State::set_targets`: big tribe's paint throw mark window holes.
    std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> rtvs;
    // `State::table_lists`: grunt words of tongue step's own trails, where tongue step sniffs each stone table's
    // trail, and of one stone table carvings it selects and those it sniffs thru window hole of their pebbles
    // (carving, class).
    std::vector<uint32_t> words;
    std::vector<Placed> starts;
    std::vector<uint32_t> selected;
    std::vector<std::pair<uint32_t, uint32_t>> viewed;

    void clear();
};

// Cave trail handed out for CPU to scratch and GPU to sniff at same footpath, trail's till wash clean: ours, not big
// beast cave. Root window hole tied in belly it points at boulder's pebbles as they when trail offered, in big tribe
// trail's carry up cave.
struct UploadBlock {
    uint64_t start = 0;
    uint64_t len = 0;
    // Boulder's pebbles in big tribe trail's carry up cave: basket, step count that rock and big tribe GPU footpath.
    // Knapped at head tie, and one more sun behind hack (limb before hoards own cave).
    struct Copy {
        Com<ID3D12Resource> buffer;
        uint64_t offset = 0;
        uint64_t gpu = 0;
    };
    std::optional<Copy> copy;
};

// Clan of root gift tie hurls big tribe trail (`Sent`).
enum class Arg : uint8_t { Srv = 1, Cbv, Uav, Table, Constants };

// One root gift's gift as big tribe trail it: 0 as not smelled, else `Arg`; window hole's footpath or stone table's
// grip; boulder of never changing stones.
struct Had {
    uint8_t kind = 0;
    uint64_t value = 0;
    // For window hole sniff at footpath: commands::barriers_recorded next sun.
    uint64_t recorded = 0;
    std::vector<uint32_t> words;
};

// Root gifts big tribe trail, by tie point (picture magic, counting magic) and root gift, as ties hurled them under
// root hand print lay that rock (`State::host_roots`): tie hurls gift just if it other than trail. Smelled from root
// hand print's lay on (`Sent::begin`). Whatever else lays root gifts on trail, dance of middle man's, lays own root
// hand print for them, behind that one behind tie lays spell road's one more sun. Four pebble scratched lone into
// boulder of never changing stones walks off boulder not smelled (`Sent::forget`).
struct Sent {
    std::array<std::vector<Had>, 2> had;

    void begin(bool compute);
    void forget(bool compute, uint32_t param);
    Had& at(bool compute, uint32_t param);
    // Sets the view at address `value`, or the table at handle `value`, at
    // Root gift `param`, if no trail it that rock.
    void set(const HostList& list, bool compute, uint32_t param, Arg kind, uint64_t value);
    // Sets the constants `values` (`n` of them), the whole of root parameter
    // `param`: those from head to tail trail no have that rock.
    void constants(const HostList& list, bool compute, uint32_t param, const uint32_t* values, size_t n);
};

#ifdef VICIOUS_DIAGNOSTICS
// Unordered access window hole elder word ties, as `State::note_views` tells them apart: big beast cave `[start,
// end)`, or hide painting by big beast's hide (planted one by cave's footpath).
struct ViewKey {
    bool range = true;
    uint64_t a = 0;
    uint64_t b = 0;
    bool operator==(const ViewKey&) const = default;
    // If so two call sound cave in common.
    bool meets(const ViewKey& o) const {
        if (range && o.range) return a < o.b && o.a < b;
        if (!range && !o.range) return a == o.a;
        return false;
    }
};

// Window hole tied in big tribe trail: big beast's thorn fence shouts ordering execute-indirect bone noted into trail
// before tail tie, and thorn fence shouts of any clan before tail tie by elder word that put away, if one
// (`barriers_epochs`).
struct BoundView {
    ViewKey key;
    uint64_t ordering = 0;
    std::optional<uint64_t> stored;
};

// The unordered access views bound in one host list (its number,
// `HostList::id`), if so indirect execution of big beast's bone note bone noted into it, and bone keys of elder word
// in hand.
struct Views {
    uint64_t list = 0;
    std::vector<BoundView> bound;
    bool indirect = false;
    std::vector<ViewKey> keys;
    void reuse() {
        list = 0;
        bound.clear();
        indirect = false;
        keys.clear();
    }
};
#endif

// What the host copies found for vertex buffers or the index buffer rest on,
// Beside big-beast own lay shouts: trail and refreshes (`HostList::refresh_key`), tally of sheds skin and sunrise
// they dug out at (as `Memo` hoards echos).
struct InputKey {
    std::pair<uint64_t, uint64_t> list;
    uint64_t seq = 0;
    uint64_t frame = 0;
    bool operator==(const InputKey&) const = default;
};

// The host copy of a vertex or index buffer (none for an empty one), the
// Footpath and pebbles grunted for.
struct InputCopy {
    mirror::ShadowRef shadow;
    uint64_t address = 0;
    uint64_t len = 0;
};

// (Deer paths to springs that one spell road stalks from one standing trail. Same trail, same plants, no stone
// dragged, same day: stalk grey deer path, just nod to each spring. Any of these wet born: dig out deer path anew.)
struct SpringPaths {
    struct Key {
        size_t plan = 0, chunk = 0, heap = 0;
        uint64_t offset = 0, part = 0, list = 0, live = 0, writes = 0;
        Counts counts;
        InputKey when;
        bool operator==(const Key&) const = default;
    };
    struct Path {
        uint32_t reg = 0, words = 0;
        uint64_t gpu = 0;
        InputCopy copy;
    };
    struct Place {
        Key key;
        bool whole = false;
        std::vector<Path> paths;
    };
    static constexpr size_t PLACES = 64;
    std::unique_ptr<std::array<Place, PLACES>> places;
    uint64_t used = 0;

    Place& at(const Key& k) {
        if (!places) places = std::make_unique<std::array<Place, PLACES>>();
        const size_t i = size_t((k.plan ^ (k.chunk << 7) ^ k.offset) * 0x9E3779B97F4A7C15ull >> 58);
        used |= uint64_t(1) << i;
        return (*places)[i];
    }
    void forget() {
        for (; used != 0; used &= used - 1) {
            Place& p = (*places)[size_t(std::countr_zero(used))];
            p.whole = false;
            p.paths.clear();
        }
    }
};

// Root SRV's dynamic nest in trail, and big tribe twin it points at.
using RootSlot = std::pair<uint32_t, mirror::ShadowRef>;

// Meat pile stone table dug out tail: big tribe trail, tied big beast meat piles and stone table's GPU footpath (0:
// empty paw).
struct FastTable {
    uint64_t id = 0;
    std::array<size_t, 2> heaps{};
    uint64_t gpu = 0;
    bool answers(uint64_t list, const std::array<size_t, 2>& bound) const {
        return gpu != 0 && id == list && heaps == bound;
    }
};

// Root window hole in belly boulder trail handed out (`State::upload_view`): basket of trail's carry up cave that
// clutches boulder's pebbles, step count of footpath that rock, big tribe GPU footpath and pebbles from that rock on.
struct UploadView {
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    uint64_t gpu = 0;
    uint64_t left = 0;
};

// What `memory_ready` tosses spell that sniffs big beast cave by footpath (cave): bundle, stumble notches down and
// base four pebble.
struct Ready {
    uint64_t directory = 0;
    uint64_t faults = 0;
    uint32_t base = 0;
};

// What one big beast trail lay, and what big tribe trail tail tossed.
struct State {
    size_t pipeline = 0;
    // If so that spell road sniffs spear of light-tracing huts (`traces_structures`): not smelled yet, no, yes. Lay
    // home with spell road.
    mutable uint8_t traces_known = 0;
    // Spell road lays walked off in that lit big wall phone's, and if so spell road lay this sun one (`note_phone`;
    // just with pipeline::PHONE_SCREENS).
    uint8_t phone_near = 0;
    bool phone_screen = false;
    // Window hole meat pile, taster meat pile.
    std::array<size_t, 2> heaps{};
    std::vector<Root> graphics;
    std::vector<Root> compute;
    std::array<VertexView, 32> vertex{};
    IndexView index{};
    // Tied paint throw mark and farness hides, for their big tribe moods.
    std::vector<size_t> targets;
    size_t depth = 0;
    // Tied throw marks as one tally, for zones of fire spirit's sun time.
    uint64_t targets_key = 0;
    // What tied farness window hole hungers for of hide painting (`depth_state`).
    uint32_t depth_state = 0;
    // Big tribe trail's tail swings of hide paintings (`HostList::uses_key`) and farness window hole's swing when
    // throw marks tail notched down as swung.
    std::optional<std::pair<std::pair<uint64_t, uint64_t>, uint32_t>> targets_noted;
    // Big beast's primitive topology (big tribe's differ).
    uint32_t topology = 0;
    // What big beast lay that trots straight onto big tribe trail, hoarded for big tribe trail that continues this
    // one behind hack (`State::replay`).
    bool topology_set = false;
    std::vector<uint64_t> target_handles;
    uint64_t depth_handle = 0;
    bool targets_set = false;
    // Window holes those grips named when big beast lay throw marks.
    std::vector<descriptor::RtvRecord> target_views;
    std::optional<descriptor::RtvRecord> depth_view;
    std::vector<D3D12_VIEWPORT> viewports;
    std::vector<D3D12_RECT> scissors;
    std::optional<std::array<float, 4>> blend;
    std::optional<uint32_t> stencil;
    std::optional<std::array<float, 2>> depth_bounds;
    // What of fixed mood up hill lay on big tribe trail `sent_list` as patches howl out: lay with same berrys no
    // hurled to it one more sun. Dance of ours that lays any of it sweeps seed (or shouts set_again).
    static constexpr uint8_t SENT_TOPOLOGY = 1, SENT_VIEWPORTS = 2, SENT_SCISSORS = 4, SENT_BLEND = 8,
                             SENT_STENCIL = 16, SENT_DEPTH_BOUNDS = 32;
    mutable const void* sent_list = nullptr;
    mutable uint8_t sent_known = 0;
    // If so `bit`'s mood, `same` as big beast's tail, old news on `list` (so not hurled one more sun); else it
    // notched down as hurled.
    bool fixed_kept(const HostList& list, uint8_t bit, bool same) const;
    // Four pack taste paw print big beast lay since it tail lay spell road.
    std::optional<uint64_t> quad_mask;
    // What paw print to paint stroke with big tribe spell road at this footpath.
    std::optional<std::pair<size_t, Quad>> quad_classed;
    // Dots of four pack paint stroke tied enables (USER_QUAD_MASK).
    uint32_t quad_bits = 0;
#ifdef VICIOUS_DIAGNOSTICS
    // Four pack taste paw print not all enabled lay and no paint stroke swung it yet.
    bool quad_unused = false;
    // Unordered access window holes tied in big tribe trail (`note_views`).
    Views views;
#endif
    // What big tribe trail: spell road, root hand print (picture magic, counting magic), root gifts, meat piles.
    size_t host_pipeline = 0;
    // Farness step count lay on it behind spell road (wish one drops own home: empty paw).
    pipeline::DepthOffset host_offset;
    std::array<size_t, 2> host_roots{};
    Sent sent;
    // Hydrogen moon 8.7i: limb tied big tribe spell road plays for mirror's indirect glow (pipeline::MIRROR_*), or
    // HAIR_RESOLVE, lay at tie.
    uint8_t mirror_role = 0;
    std::array<size_t, 2> host_heaps{};
    // Big tribe trail (`HostList::id`) and window hole meat pile's stone table that `heap_buffers` and `view_shifts`
    // tail grunted for trail about.
    std::array<std::pair<uint64_t, uint64_t>, 2> heap_tables{};
    // same two stone tables by big tribe trail and tied big beast meat piles, for one behind paint stroke to with no
    // meat pile squinted up; let fall when meat piles lay.
    std::array<FastTable, 2> fast_tables{};
    // Dynamic nests trail clutches: big beast meat pile, head, tally.
    std::vector<std::tuple<size_t, uint32_t, uint32_t>> dynamic;
    // Big tribe hides of window holes knapped at single nests of trail's own that stone tables's trails call sound:
    // clutched till trail gallop.
    std::vector<Com<ID3D12Resource>> held;
    // Mood's plant in marching order of trails.
    Live live;
    // Staged nests big tribe trail's stone tables named and knapped readable.
    Seen seen;
    // Root UAVs tied as one-window hole stone tables in this trail: (big beast meat pile, big beast footpath) →
    // dynamic nest, and big tribe twin nest points at.
    std::unordered_map<std::pair<size_t, uint64_t>, RootSlot, KeyHash> root_uav_slots;
    // Picture magic, counting magic: by root gift, window hole stone table big beast tied that rock tail, what
    // describes it, and trail of transient one.
    std::array<std::vector<SlotTable>, 2> table_slots;
    // Graphics, compute: the tables of the views bound, by their place of the
    // Four big beast's camp mood.
    std::array<std::array<BoundTable, 4>, 2> bound;
    // Trails of big beast's persistent stone tables, by stone table's notch (few over hundred that rock).
    std::vector<std::unique_ptr<Built>> persistent;
    // Recycled `Built` dug holes for `persistent`, capped.
    std::vector<std::unique_ptr<Built>> built_pool;
    // What stands in trail's plant as `stand` it.
    std::unique_ptr<Built> lent;
    // Single dynamic nests trail grabbed and no have swung yet, and big beast meat pile they of.
    std::pair<size_t, std::vector<uint32_t>> singles;
    // Raw window hole of each sand drawing lump that clutches trails, by big beast meat pile and lump's basket:
    // dynamic nest.
    std::unordered_map<std::pair<size_t, size_t>, uint32_t, KeyHash> list_views;
    // What walked off of boulder of sand drawing cave trails of grunt words hack from (`place`), lump's window hole
    // for `heap_key` among `list_views`.
    struct WordRoom {
        size_t heap_key = 0;
        size_t chunk = 0;
        uint64_t offset = 0;
        uint32_t* to = nullptr;
        size_t left = 0;
    };
    WordRoom word_room;
    // Where never changing stones pointed at at trail's single nests lie: by nest, fire spirit's footpath of their
    // head pebble, on 256, pebbles nest's raw window hole points at, and if so they trail's sand drawing cave.
    struct ConstantSlot {
        uint64_t gpu = 0;
        uint64_t bytes = 0;
        bool scratch = false;
    };
    std::unordered_map<uint32_t, ConstantSlot> constant_slots;
#ifdef VICIOUS_DIAGNOSTICS
    // For scratch "what a bind could keep": scents of stone table trails drop
    // down for this list and of its own views; how often anything but root
    // Never changing stones lay, and that tally and spell road at tail tie.
    std::unordered_set<uint64_t> seen_kept;
    uint64_t sets_other = 1, bound_sets = 0;
    const void* bound_as = nullptr;
    void count_seen(size_t what, uint64_t hash);
#endif
    // What tie in hand lays tongue step's root CBVs of stone tables's never changing stones and root SRVs of stone
    // tables's baskets to (`direct_constants`, `direct_buffers`), by pocket, and their grunt words: rows of head,
    // pebbles of others.
    std::array<uint64_t, shader::emit::TABLE_CBVS> direct_cbv{};
    std::array<uint64_t, shader::emit::TABLE_SRVS> direct_srv{};
    std::array<uint32_t, 1 + shader::emit::TABLE_SRVS> direct_words{};
    // Big tribe trail they of, and trails of their own that tongue steps with one stone table knapped in it, by big
    // beast meat pile, stone table twin's lump and step count and chant's stone table plan: lump, step count and
    // grunt words of trail knapped.
    uint64_t own_cache_list = 0;
    std::unordered_map<OwnTableKey, std::tuple<size_t, uint64_t, size_t>, KeyHash> own_tables;
    // Trail galloped and dynamic nests tossed home.
    bool tables_gone = false;
    // Boulders trail handed out to big beast since wash clean.
    std::vector<UploadBlock> upload_blocks;
    // Big tribe trails bone noting continued on (hacks at squats).
    uint64_t part = 0;
    // Arrows tie stuffs and empties one more sun.
    Scratch scratch;
    // Big tribe twins trail's paint strokes dug out by footpath.
    Memo memo;
    // The vertex buffers: what their host copies were found at, the slots
    // Dug out at it that big beast no have lay to other since, and their
    // copies; then the views the host list has, by slot, and the slots where
    // That smelled. Paint stroke squints up what no dug out and lays what trail no.
    std::optional<InputKey> vertex_key;
    uint32_t vertex_found = 0;
    std::array<InputCopy, 32> vertex_copies;
    std::array<D3D12_VERTEX_BUFFER_VIEW, 32> vertex_views{};
    uint32_t vertex_known = 0;
    // Notch basket, same way.
    std::optional<InputKey> index_key;
    InputCopy index_copy;
    std::optional<D3D12_INDEX_BUFFER_VIEW> index_view;
    // Carvings `stand` resolved, by bone note.
    EntryCache entry_cache;
    // Of `own_cache_list` too.
    SlotViews slot_views;
    FilledBlocks filled_blocks;
    SpringPaths spring_paths;

    State() = default;
    State(const State&) = delete;
    State& operator=(const State&) = delete;
    ~State();

    // ---- draw.cpp
    // Empty paw lay since clear() (mood wanders in home to trail swept).
    bool clean = false;

    void reset(size_t pipeline);
    void clear();
    // About pebbles swept mood clutches: itself and containers' room.
    size_t kept_bytes() const;
    void upload_block(uint64_t at, uint64_t len);
    bool in_upload_block(uint64_t address) const;
    std::optional<UploadView> upload_view(const HostList& list, uint64_t address);
    void set_topology(const HostList& list, uint32_t topology);
    // VICIOUS_RT_BUILD_QUEUE (gpu/rt/buildq.cpp): if so spell road lay this sun tongue step that sniffs big tribe
    // spear of light-tracing huts. Each trail shout grunts for: tongue steps trotted thru one time for each spell
    // road lay.
    bool traces_structures() const { return traces_known != 0 ? traces_known == 2 : look_traces(); }
    bool look_traces() const;
    void set_pipeline(size_t pipeline);
    void note_phone(size_t pipeline);
    void set_quad_mask(uint64_t mask);
    Quad quad_class(const HostPipeline& p);
    static Quad quad_class_of(uint64_t mask, const HostPipeline& p);
    bool masked_out();
    const HostPipeline& quad_pipeline(const HostPipeline& p);
#ifdef VICIOUS_DIAGNOSTICS
    void quad_used();
#endif
    void set_heaps(const size_t* heaps, size_t n);
    std::vector<Root>& roots(bool on_compute) { return on_compute ? compute : graphics; }
    const std::vector<Root>& roots_ref(bool on_compute) const { return on_compute ? compute : graphics; }
    void set_table(bool compute, uint32_t slot, uint64_t handle);
    void bind_table(bool compute, const vicious_gpu_flush_table& flushed);
    // Window hole big beast bone noted at four pebble `dword` of stone table at root gift `slot`, if one that rock.
    std::optional<descriptor::View> table_view(bool compute, size_t slot, uint32_t dword) const;
    void set_view(bool compute, uint32_t slot, uint64_t address, uint64_t size);
    void set_constants(bool compute, uint32_t slot, const uint32_t* values, size_t n, uint32_t offset);
    void set_vertex_buffer(size_t slot, const VertexView& view);
    void set_vertex_buffers(uint32_t start, const VertexView* given, size_t n);
    void clear_vertex_buffers(uint32_t start, uint32_t count);
    void set_index_buffer(const IndexView* view);
    void vertex_lost();
    void inputs_lost();
    void inputs_drop();
    void set_targets(const HostList& list, const uint64_t* handles, size_t n, uint64_t depth);
    void targets_viewed(const HostList& list);
    std::string targets_name() const;
    void set_viewports(const HostList& list, const D3D12_VIEWPORT* viewports, size_t n);
    void set_scissors(const HostList& list, const D3D12_RECT* rects, size_t n);
    void set_blend_factor(const HostList& list, const float* factor);
    void set_stencil_ref(const HostList& list, uint32_t reference);
    void set_depth_bounds(const HostList& list, float min, float max);
    void host_compute_lost();
    void replay(const HostList& list);
    void after_foreign(const HostList& list);
    void set_again(const HostList& list);
    uint32_t user_value(bool compute, uint8_t slot, uint32_t root, uint32_t dword) const;
    std::optional<uint64_t> structure_view_address(bool compute, uint8_t slot, uint32_t dword) const;
    uint32_t host_word(bool compute, uint32_t kind, uint8_t slot, uint32_t dword, const Ready* memory) const;
    std::optional<Ready> memory_ready(const HostList& list, bool compute, bool writes);
    descriptor::Heap* heap_of(uint64_t handle) const;
    bool prepare(const HostList& list, bool indexed);
    bool prepare_for(const HostList& list, bool indexed, bool mesh);
    bool input_buffers(const HostList& list, uint32_t slots, bool indexed);
    void targets_used(const HostList& list);
#ifdef VICIOUS_DIAGNOSTICS
    void check_targets(const HostList& list, uint32_t target_state, uint32_t depth_state) const;
#endif

    // ---- drawbind.cpp
    bool bind(const HostList& list, const HostPipeline& p, bool compute);
    // `bind` with very spell road it to (tryout.cpp other).
    bool bind_as(const HostList& list, const HostPipeline& p, bool compute);
    // Hydrogen moon 8.7i (mirrorlight.cpp): behind paint stroke of mirror's pond face, behind great throw that hoards
    // glow surfaces hurl out.
    void mirror_after_draw(const HostList& list);
    void radiance_after_dispatch(const HostList& list, const HostPipeline& p);
    // Dots of dragging sun dark twins (softshadow.cpp).
    void note_motion();
    bool soften_shadows(const HostList& list);
    // Fog without pattern of four (fogeven.cpp).
    void even_fog(const HostList& list, uint32_t further);
    // Glow wet mirrors, gathered from spear of lights around (calmwater.cpp).
    void calm_water(const HostList& list);
    // Surfaces Spear of light Reconstruction told of: notched down where their throw marks tied, knapped into guides
    // at tail of chant that joins mirrored spear of lights (rayguides.cpp).
    void note_surfaces();
    void ray_guides(const HostList& list);
    void ray_guides_before(const HostList& list, bool water);
    // (Before fur painted, or `thick` before it told how thick: that little skins, for hair_skin.)
    void name_hair_skins(bool thick) const;
    bool root_uav(const HostList& list, std::optional<uint64_t> address, uint32_t param, bool compute, bool writes);
    vicious_gpu_targets targets_shape() const;
    std::optional<uint64_t> root_srv(const HostList& list, uint64_t address, uint64_t size, bool biased);
    std::optional<uint64_t> view_shifts(const HostList& list);
    std::optional<uint64_t> heap_buffers(const HostList& list);
#ifdef VICIOUS_DIAGNOSTICS
    void list_dropped_roots(std::array<uint32_t, 3> groups) const;
    void note_views(const HostList& list, bool compute, std::optional<std::optional<std::pair<uint64_t, uint64_t>>> indirect);
    bool view_keys(bool compute, std::vector<ViewKey>& keys) const;
#endif

    // Says to waiting far-map baskets what next spell does (depthhands.cpp).
    void depth_hands(const HostList& list, std::string_view hash, const std::array<uint32_t, 3>& groups) const;

    // ---- drawcmds.cpp
    void dispatch(const HostList& list, uint32_t x, uint32_t y, uint32_t z, bool threads);
    void dispatch_mesh(const HostList& list, uint32_t x, uint32_t y, uint32_t z);
    void draw(const HostList& list, uint32_t vertices, uint32_t instances, uint32_t first, uint32_t first_instance);
    void queried(const HostList& list, bool ran) const;
    bool completes_rects() const;
    bool six_rects() const;
    bool rectangles(const HostList& list, uint32_t count, uint32_t first);
    void draw_indexed(const HostList& list, uint32_t indices, uint32_t instances, uint32_t first, int32_t base,
                      uint32_t first_instance);
    bool execute_indirect(const HostList& list, uint32_t kind, uint32_t stride, uint32_t max, uint64_t address,
                          uint64_t counter);

    // ---- drawtables.cpp, drawtext.cpp
#include "gpu/draw/drawtables_members.inc"
};

// ---- the module's counters and lines (draw.cpp)

// Paint strokes, great throws bone noted on big tribe so far; paint strokes, net great throws and great throws let
// fall (no big tribe spell road) since tail grab.
uint64_t drawn();
uint64_t dispatched();
uint64_t take_dropped();
uint64_t dropped_now();
void count_drawn();
void count_dispatched();
void count_dropped();
#ifdef VICIOUS_DIAGNOSTICS
// Marks tail traced paint stroke as not gallop on big tribe.
void dropped(size_t pipeline);
// Paint strokes traced since tail show day (with lice hunt logging for this hut part): logged when sunrise wanders in
// out black.
void trace_frame(std::string line);
std::vector<std::string> take_frame();
#endif

// Meat pile dance's tallys (big tribe's sunrise scratch sniffs them, under their C call sounds in gpudraw.h).
inline std::atomic<uint64_t>& HEAP_BUFFER_PASSES = vicious_gpu_draw_heap_buffer_passes;
inline std::atomic<uint64_t>& HEAP_BUFFER_MICROS = vicious_gpu_draw_heap_buffer_micros;
inline std::atomic<uint64_t> (&HEAP_PASS_VIEWS)[2] = vicious_gpu_draw_heap_pass_views;
inline std::atomic<uint64_t> (&HEAP_PASS_WHY)[5] = vicious_gpu_draw_heap_pass_why;
#ifdef VICIOUS_DIAGNOSTICS
inline std::atomic<uint64_t> (&HEAP_SWEEP_FOUND)[5] = vicious_gpu_draw_heap_sweep_found;
inline std::atomic<uint64_t>& HEAP_VIEWS_ELSEWHERE = vicious_gpu_draw_heap_views_elsewhere;
extern std::atomic<uint64_t> UPLOAD_VIEWS[2];
extern std::atomic<uint64_t> INPUT_SETS[2];
void quad_variant_translated(bool first, bool stores);
void quad_variant_made(bool stage);
void quad_report(double frames);
void window_report(double frames);
void input_report(double frames);
void split_report(double frames);
void repeat_differs(const char* what, uint64_t at, uint64_t note);
// Lice hunt: each hoarded echo swung sniffed side by side with one dug out this sun.
void resolved_check(const char* asker, const char* cache, uint64_t address, uint64_t len, uint64_t stamp,
                    std::optional<std::pair<uint64_t, uint64_t>> range, const mirror::Shadow* kept, uint64_t kept_at,
                    uint64_t kept_len, const mirror::Shadow* fresh, uint64_t fresh_at, uint64_t fresh_len);
std::string program_of(size_t pipeline, const pipeline::Translated* t);
#endif

// ---- thread-locals of a bind

// As tongue step's stone tables stalked (`State::bind`): if so that tongue step's spell can put away to baskets
// (`Translated::stores`).
extern thread_local bool STORES;
#ifdef VICIOUS_DIAGNOSTICS
// Grid of dots tail sniff behind paint stroke on this hunter (`State::cells_after`): big tribe trail, throw mark and
// grid's head nest. One behind paint stroke that rock grabs it as "before".
struct CellsRead {
    size_t list = 0;
    size_t target = 0;
    uint64_t slot = 0;
};
extern thread_local CellsRead CELLS_READ;
#endif

// As paint stroke or great throw prepared (`State::bind`): big beast hide paintings
// its views move to unordered access, and those it reads through a view in
// Other weave that window hole of hide painting itself (formatviews).
struct CastUse {
    std::vector<size_t> written;
#ifdef VICIOUS_DIAGNOSTICS
    std::vector<size_t> read;
    bool both = false;
#endif
    void clear();
    // Hide painting sniff thru window hole in other weave: if so same elder word scratches it.
    bool read_of(size_t texture);
    void wrote(size_t texture);
};
extern thread_local CastUse CAST_USE;

// ---- free functions of the host list's fixed state (draw.cpp)

void viewports(const HostList& list, const D3D12_VIEWPORT* viewports, size_t n);
void scissors(const HostList& list, const D3D12_RECT* rects, size_t n);
void blend_factor(const HostList& list, const float* factor);
void stencil_ref(const HostList& list, uint32_t reference);
void depth_bounds(const HostList& list, float min, float max);

// Root window holes and their biases (draw.cpp).
std::optional<uint64_t> root_view(const HostList& list, Memo& memo, uint64_t address, uint64_t size);
uint32_t view_bias(const std::vector<Root>& roots, const std::vector<UploadBlock>& blocks, uint8_t slot,
                   Memo* memo);
void refresh_root_srv(const HostList& list, mirror::Shadow* shadow, uint64_t address, uint64_t size, uint64_t len);
bool root_srv_at(Sent& sent, const HostList& list, std::optional<uint64_t> gpu, uint32_t param, bool compute);

// Window hole as scratch of listings howls out it (empty paw: no window hole).
std::string describe(const descriptor::View* view);

// Big beast footpath of spear of light-tracing hut window hole call sounds, as spear of light-tracing shouts hooked
// (gpu/rt/bvh.cpp).
std::optional<uint64_t> structure_view(const descriptor::View& view);

// Root's tribe as lice hunt's scratches call sound it.
std::string root_name(uint32_t root);

}  // Namespace vicious::gpu::draw
