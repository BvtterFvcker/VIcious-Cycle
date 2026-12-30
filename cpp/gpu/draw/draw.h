// Draws on the host GPU (decision 0007, step 3). A list keeps the state the
// title sets for its draws (pipeline, descriptor heaps, root arguments,
// vertex and index buffers, targets); each draw then brings the host list up
// to date: the host pipeline and our root signature, the user data the
// translated shaders read, the host copies of the buffers and descriptors
// they read, and the states of the textures involved. State the host keeps
// across draws (viewports, scissors, blend factor, stencil reference,
// topology, targets) is set on the host list as the title sets it.
//
// draw.cpp: the state, its setters, the targets and the input buffers;
// drawbind.cpp: a bind (pipeline, roots, the heap's buffer views);
// drawcmds.cpp: draws, dispatches and indirect executions;
// drawtables.cpp: the descriptor tables' lists; drawtext.cpp: the
// diagnostics' text and captures.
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

// A root argument as the title set it: a descriptor table's first descriptor
// (an address in a heap, `a`), constants (`words`), or a root view's GPU
// address (`a`) and the size the engine's setter stored for it right before
// the bind (`b`; rootsize; 0: none).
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

// What a depth view does with its texture (`depth_state`): writes it or only
// tests it, as the legacy state of each (`HostList::uses`).
inline constexpr uint32_t DEPTH_WRITE = 0x10;
inline constexpr uint32_t DEPTH_READ = 0x20;

// The title's topologies the host does not have (primitive).
inline constexpr uint32_t TRIANGLE_FAN = 6;
inline constexpr uint32_t RECTANGLES = 17;
inline constexpr uint32_t LINE_LOOP = 18;
inline constexpr uint32_t QUADS = 19;
inline constexpr uint32_t QUAD_STRIP = 20;

// What the quad sample mask does to a draw (`State::quad_class`): every pixel
// of the quad as the pipeline's own sample mask has it (drawn with the
// pipeline), or bit `(x & 1) | (y & 1) << 1` set where the pixel at window
// position (x, y) has a sample enabled, and whether a pixel has some of its
// samples but not all (drawn as if all were: the variant kills whole pixels).
struct Quad {
    bool whole = true;
    uint32_t pixels = 0;
    bool partial = false;
};

// Who asks the bind path for a host copy by address, for the counts
// (`drawstat::FINDS` + this, but for the last).
enum class Asker : uint8_t { Vertex, Index, RootCbv, ViewBias, Constants, Indirect, TableView, RootSrv };
const char* asker_words(Asker asker);

// The state's place in the order of lists (descriptor::stage::Live):
// live from its first bind of tables through lists until the list has run or
// is reset.
struct Live {
    uint64_t at = 0;
    // Its serial, given now if it is not live.
    uint64_t begin() {
        if (at == 0) at = vicious_gpu_stage_live_begin();
        return at;
    }
    // Its serial, 0 if it is not live.
    uint64_t serial() const { return at; }
    // It is live no more: what ended and waited only for it is given back.
    void end() {
        if (at != 0) vicious_gpu_stage_live_end(std::exchange(at, 0));
    }
    Live() = default;
    Live(const Live&) = delete;
    Live& operator=(const Live&) = delete;
    ~Live() { end(); }
};

// The host copies `shadow_find` gave a list's draws, by (address, length),
// one per slot by a hash of the two (a later answer takes the slot); bytes of
// the fed heap are answered ahead of it (`Memo::find`). An answer stands
// while no change was told (`stage_seq`: every change of what a find answers
// for an address is told), in the frame it was given in. Emptied when the
// count moves or the frame changes (at the next ask), and when the list's
// tables are done or its state cleared: it holds copies no longer than the
// list's own refreshes do, and never keeps a window of memory outside
// buffers from being let go once its list has run.
struct Memo {
    static constexpr size_t SLOTS = 64;
    struct Slot {
        uint64_t address = 0;
        uint64_t len = 0;
        mirror::ShadowRef shadow;
    };
    std::vector<Slot> slots;
    // Slots that hold an answer.
    size_t filled = 0;
    // The count of changes and the frame the answers were given at.
    uint64_t seq = 0;
    uint64_t frame = 0;

    void clear();
    // The copy `shadow_find(address, len)` gives now: kept, or found and kept.
    mirror::ShadowRef find(uint64_t address, uint64_t len, Asker asker);
};

// The temporaries of a bind, kept with the list's state so that a bind
// allocates none. Each is emptied where it is filled; what one holds between
// binds is never read.
struct Scratch {
    // A stage's user-data dwords (`State::bind`).
    std::vector<uint32_t> values;
    // The tables' user-data dwords of a stage that reads its tables through
    // lists, by root parameter (`State::table_lists`).
    std::vector<std::pair<uint8_t, uint32_t>> made;
    // `State::memory_ready`: the root views' addresses and the root constants.
    std::vector<uint64_t> addresses;
    std::vector<uint32_t> constants;
    // `State::set_targets`: the host's render target views.
    std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> rtvs;
    // `State::table_lists`: the words of the stage's own lists, where the
    // stage reads each table's list, and of one table the entries it selects
    // and those it reads through a view of their bytes (entry, class).
    std::vector<uint32_t> words;
    std::vector<Placed> starts;
    std::vector<uint32_t> selected;
    std::vector<std::pair<uint32_t, uint32_t>> viewed;

    void clear();
};

// Memory the list handed out for the CPU to write and the GPU to read at the
// same address, the list's until its reset: ours, not title memory. A root
// view bound inside it shows the block's bytes as they are when the list is
// submitted, in the host list's upload memory.
struct UploadBlock {
    uint64_t start = 0;
    uint64_t len = 0;
    // The block's bytes in the host list's upload memory: the buffer, the
    // offset there and the host GPU address. Made at the first bind, and
    // again after a cut (the part before keeps its own memory).
    struct Copy {
        Com<ID3D12Resource> buffer;
        uint64_t offset = 0;
        uint64_t gpu = 0;
    };
    std::optional<Copy> copy;
};

// A kind of root argument a bind sends a host list (`Sent`).
enum class Arg : uint8_t { Srv = 1, Cbv, Uav, Table, Constants };

// One root parameter's argument as the host list has it: 0 while not known,
// else the `Arg`; a view's address or a table's handle; a block of constants.
struct Had {
    uint8_t kind = 0;
    uint64_t value = 0;
    // For a view read at its address: commands::barriers_recorded then.
    uint64_t recorded = 0;
    std::vector<uint32_t> words;
};

// The root arguments the host list has, by bind point (graphics, compute) and
// root parameter, as the binds sent them under the root signature set there
// (`State::host_roots`): a bind sends an argument only if it is another than
// the list has. Known from the root signature's set on (`Sent::begin`).
// Whatever else sets root arguments on the list, a pass of the layer's, sets
// its own root signature for them, after which the next bind sets the
// pipeline's again. A dword written alone into a block of constants leaves
// the block not known (`Sent::forget`).
struct Sent {
    std::array<std::vector<Had>, 2> had;

    void begin(bool compute);
    void forget(bool compute, uint32_t param);
    Had& at(bool compute, uint32_t param);
    // Sets the view at address `value`, or the table at handle `value`, at
    // root parameter `param`, unless the list has it there.
    void set(const HostList& list, bool compute, uint32_t param, Arg kind, uint64_t value);
    // Sets the constants `values` (`n` of them), the whole of root parameter
    // `param`: those from the first to the last the list has not there.
    void constants(const HostList& list, bool compute, uint32_t param, const uint32_t* values, size_t n);
};

#ifdef VICIOUS_DIAGNOSTICS
// An unordered access view a command binds, as `State::note_views` tells them
// apart: title memory `[start, end)`, or a texture by the title's resource (a
// placed one by its memory's address).
struct ViewKey {
    bool range = true;
    uint64_t a = 0;
    uint64_t b = 0;
    bool operator==(const ViewKey&) const = default;
    // Whether the two name memory in common.
    bool meets(const ViewKey& o) const {
        if (range && o.range) return a < o.b && o.a < b;
        if (!range && !o.range) return a == o.a;
        return false;
    }
};

// A view bound in a host list: the title's barrier calls ordering
// execute-indirect recorded into the list before its last bind, and the
// barrier calls of any kind before its last bind by a command that may store,
// if one did (`barriers_epochs`).
struct BoundView {
    ViewKey key;
    uint64_t ordering = 0;
    std::optional<uint64_t> stored;
};

// The unordered access views bound in one host list (its number,
// `HostList::id`), whether an indirect execution of the title's record was
// recorded into it, and the keys of the command in hand.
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
// beside the title's own set calls: the list and its refreshes
// (`HostList::refresh_key`), the count of changes and the frame they were
// found at (as `Memo` keeps its answers).
struct InputKey {
    std::pair<uint64_t, uint64_t> list;
    uint64_t seq = 0;
    uint64_t frame = 0;
    bool operator==(const InputKey&) const = default;
};

// The host copy of a vertex or index buffer (none for an empty one), the
// address and the bytes asked.
struct InputCopy {
    mirror::ShadowRef shadow;
    uint64_t address = 0;
    uint64_t len = 0;
};

// (Paths to the springs that one pipeline walks from one standing list. Same list, same places, no stone moved, same
// day: walk the old path, only nod to each spring. Any of these new: find path anew.)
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

// A root SRV's dynamic slot in a list, and the host copy it shows.
using RootSlot = std::pair<uint32_t, mirror::ShadowRef>;

// A heap table found last: the host list, the bound title heaps and the
// table's GPU address (0: none).
struct FastTable {
    uint64_t id = 0;
    std::array<size_t, 2> heaps{};
    uint64_t gpu = 0;
    bool answers(uint64_t list, const std::array<size_t, 2>& bound) const {
        return gpu != 0 && id == list && heaps == bound;
    }
};

// A root view inside a block the list handed out (`State::upload_view`): the
// buffer of the list's upload memory that holds the block's bytes, the offset
// of the address there, its host GPU address and the bytes from there on.
struct UploadView {
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    uint64_t gpu = 0;
    uint64_t left = 0;
};

// What `memory_ready` gives a shader that reads title memory by address
// (memory): its directory, fault notes and base dword.
struct Ready {
    uint64_t directory = 0;
    uint64_t faults = 0;
    uint32_t base = 0;
};

// What one title list has set, and what its host list was last given.
struct State {
    size_t pipeline = 0;
    // Whether that pipeline reads ray-tracing structures (`traces_structures`):
    // not known yet, no, yes. Set back with the pipeline.
    mutable uint8_t traces_known = 0;
    // The pipeline sets left in which a lit screen is the phone's, and whether the
    // pipeline set now is one (`note_phone`; only with pipeline::PHONE_SCREENS).
    uint8_t phone_near = 0;
    bool phone_screen = false;
    // View heap, sampler heap.
    std::array<size_t, 2> heaps{};
    std::vector<Root> graphics;
    std::vector<Root> compute;
    std::array<VertexView, 32> vertex{};
    IndexView index{};
    // Bound render target and depth resources, for their host states.
    std::vector<size_t> targets;
    size_t depth = 0;
    // The bound targets as one number, for the zones of the card's time.
    uint64_t targets_key = 0;
    // What the bound depth view needs of its texture (`depth_state`).
    uint32_t depth_state = 0;
    // The host list's last uses of its textures (`HostList::uses_key`) and
    // the depth view's use when the targets were last noted as used.
    std::optional<std::pair<std::pair<uint64_t, uint64_t>, uint32_t>> targets_noted;
    // The title's primitive topology (the host's may differ).
    uint32_t topology = 0;
    // What the title set that goes straight onto the host list, kept for the
    // host list that continues this one after a cut (`State::replay`).
    bool topology_set = false;
    std::vector<uint64_t> target_handles;
    uint64_t depth_handle = 0;
    bool targets_set = false;
    // The views those handles named when the title set the targets.
    std::vector<descriptor::RtvRecord> target_views;
    std::optional<descriptor::RtvRecord> depth_view;
    std::vector<D3D12_VIEWPORT> viewports;
    std::vector<D3D12_RECT> scissors;
    std::optional<std::array<float, 4>> blend;
    std::optional<uint32_t> stencil;
    std::optional<std::array<float, 2>> depth_bounds;
    // What of the fixed state above is set on the host list `sent_list` as
    // the fields say: a set with the same values is
    // not sent to it again. A pass of ours that sets any of it clears its
    // bit (or calls set_again).
    static constexpr uint8_t SENT_TOPOLOGY = 1, SENT_VIEWPORTS = 2, SENT_SCISSORS = 4, SENT_BLEND = 8,
                             SENT_STENCIL = 16, SENT_DEPTH_BOUNDS = 32;
    mutable const void* sent_list = nullptr;
    mutable uint8_t sent_known = 0;
    // Whether `bit`'s state, `same` as the title's last, is already on
    // `list` (so not sent again); else it is noted as sent.
    bool fixed_kept(const HostList& list, uint8_t bit, bool same) const;
    // The quad sample mask the title set since it last set a pipeline.
    std::optional<uint64_t> quad_mask;
    // What the mask does to a draw with the host pipeline at this address.
    std::optional<std::pair<size_t, Quad>> quad_classed;
    // The pixels of the quad the draw being bound enables (USER_QUAD_MASK).
    uint32_t quad_bits = 0;
#ifdef VICIOUS_DIAGNOSTICS
    // A quad sample mask not all enabled was set and no draw has used it yet.
    bool quad_unused = false;
    // The unordered access views bound in the host list (`note_views`).
    Views views;
#endif
    // What the host list has: pipeline, root signature (graphics, compute),
    // root arguments, heaps.
    size_t host_pipeline = 0;
    // The depth offset set on it after the pipeline (setting one puts its own back: none).
    pipeline::DepthOffset host_offset;
    std::array<size_t, 2> host_roots{};
    Sent sent;
    // Hydrogen phase 8.7i: the part the bound host pipeline plays for the
    // mirror's indirect light (pipeline::MIRROR_*), or HAIR_RESOLVE, set at its bind.
    uint8_t mirror_role = 0;
    std::array<size_t, 2> host_heaps{};
    // The host list (`HostList::id`) and the view heap's table that
    // `heap_buffers` and `view_shifts` last asked the list about.
    std::array<std::pair<uint64_t, uint64_t>, 2> heap_tables{};
    // The same two tables by the host list and the bound title heaps, for the
    // next draw to have with no heap looked up; dropped when heaps are set.
    std::array<FastTable, 2> fast_tables{};
    // The dynamic slots the list holds: title heap, first, count.
    std::vector<std::tuple<size_t, uint32_t, uint32_t>> dynamic;
    // The host resources of the views made at single slots of the list's own
    // that its tables' lists name: held until the list has run.
    std::vector<Com<ID3D12Resource>> held;
    // The state's place in the order of lists.
    Live live;
    // The staged slots the host list's tables named and made readable.
    Seen seen;
    // Root UAVs bound as one-view tables in this list: (title heap, title
    // address) → dynamic slot, and the host copy the slot shows.
    std::unordered_map<std::pair<size_t, uint64_t>, RootSlot, KeyHash> root_uav_slots;
    // Graphics, compute: by root parameter, the view table the title bound
    // there last, what describes it, and the list of a transient one.
    std::array<std::vector<SlotTable>, 2> table_slots;
    // Graphics, compute: the tables of the views bound, by their place of the
    // four a title's context has.
    std::array<std::array<BoundTable, 4>, 2> bound;
    // The lists of the title's persistent tables, by the table's index.
    std::unordered_map<uint32_t, std::unique_ptr<Built>, KeyHash> persistent;
    // Recycled `Built` allocations for `persistent`, capped.
    std::vector<std::unique_ptr<Built>> built_pool;
    // What stands in a list's place while `stand` has it.
    std::unique_ptr<Built> lent;
    // Single dynamic slots the list took and has not used yet, and the title
    // heap they are of.
    std::pair<size_t, std::vector<uint32_t>> singles;
    // The raw view of each scratch chunk that holds lists, by the title heap
    // and the chunk's buffer: its dynamic slot.
    std::unordered_map<std::pair<size_t, size_t>, uint32_t, KeyHash> list_views;
    // What is left of the block of scratch memory the lists of words are cut
    // from (`place`), its chunk's view for `heap_key` among `list_views`.
    struct WordRoom {
        size_t heap_key = 0;
        size_t chunk = 0;
        uint64_t offset = 0;
        uint32_t* to = nullptr;
        size_t left = 0;
    };
    WordRoom word_room;
    // Where the constants shown at the list's single slots lie: by slot, the
    // card's address of their first byte, on 256, the bytes the slot's raw view
    // shows, and whether they are the list's scratch memory.
    struct ConstantSlot {
        uint64_t gpu = 0;
        uint64_t bytes = 0;
        bool scratch = false;
    };
    std::unordered_map<uint32_t, ConstantSlot> constant_slots;
#ifdef VICIOUS_DIAGNOSTICS
    // For the line "what a bind could keep": hashes of the table lists put
    // down for this list and of its own views; how often anything but root
    // constants was set, and that count and the pipeline at the last bind.
    std::unordered_set<uint64_t> seen_kept;
    uint64_t sets_other = 1, bound_sets = 0;
    const void* bound_as = nullptr;
    void count_seen(size_t what, uint64_t hash);
#endif
    // What the bind in hand sets its stage's root CBVs of tables' constants and
    // root SRVs of tables' buffers to (`direct_constants`, `direct_buffers`), by
    // register, and their words: the rows of the first, the bytes of the others.
    std::array<uint64_t, shader::emit::TABLE_CBVS> direct_cbv{};
    std::array<uint64_t, shader::emit::TABLE_SRVS> direct_srv{};
    std::array<uint32_t, 1 + shader::emit::TABLE_SRVS> direct_words{};
    // The host list they are of, and the lists
    // of their own that stages with one table had made in it, by the title
    // heap, the table copy's chunk and offset and the program's table plan:
    // the chunk, offset and words of the list made.
    uint64_t own_cache_list = 0;
    std::unordered_map<OwnTableKey, std::tuple<size_t, uint64_t, size_t>, KeyHash> own_tables;
    // The list ran and its dynamic slots were given back.
    bool tables_gone = false;
    // The blocks the list handed out to the title since its reset.
    std::vector<UploadBlock> upload_blocks;
    // The host lists the recording was continued on (cuts at waits).
    uint64_t part = 0;
    // Vectors a bind fills and empties again.
    Scratch scratch;
    // Host copies the list's draws found by address.
    Memo memo;
    // The vertex buffers: what their host copies were found at, the slots
    // found at it that the title has not set to another since, and their
    // copies; then the views the host list has, by slot, and the slots where
    // that is known. A draw looks up what is not found and sets what the list
    // does not have.
    std::optional<InputKey> vertex_key;
    uint32_t vertex_found = 0;
    std::array<InputCopy, 32> vertex_copies;
    std::array<D3D12_VERTEX_BUFFER_VIEW, 32> vertex_views{};
    uint32_t vertex_known = 0;
    // The index buffer, the same way.
    std::optional<InputKey> index_key;
    InputCopy index_copy;
    std::optional<D3D12_INDEX_BUFFER_VIEW> index_view;
    // Entries `stand` resolved, by record.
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
    // Nothing was set since clear() (a state comes back to a list cleared).
    bool clean = false;

    void reset(size_t pipeline);
    void clear();
    // About the bytes a cleared state holds: itself and its containers' room.
    size_t kept_bytes() const;
    void upload_block(uint64_t at, uint64_t len);
    bool in_upload_block(uint64_t address) const;
    std::optional<UploadView> upload_view(const HostList& list, uint64_t address);
    void set_topology(const HostList& list, uint32_t topology);
    // VICIOUS_RT_BUILD_QUEUE (gpu/rt/buildq.cpp): whether the pipeline set now
    // has a stage that reads host ray-tracing structures. Every list call asks:
    // the stages are gone through once for each pipeline set.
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
    // The view the title recorded at dword `dword` of the table at root
    // parameter `slot`, if one is there.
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
    // `bind` with the very pipeline it is to be (tryout.cpp may have another).
    bool bind_as(const HostList& list, const HostPipeline& p, bool compute);
    // Hydrogen phase 8.7i (mirrorlight.cpp): after a draw of the mirror's
    // reflection, after the dispatch that keeps the light surfaces send out.
    void mirror_after_draw(const HostList& list);
    void radiance_after_dispatch(const HostList& list, const HostPipeline& p);
    // The dots of moving sun shadows (softshadow.cpp).
    void note_motion();
    bool soften_shadows(const HostList& list);
    // The fog without the pattern of four (fogeven.cpp).
    void even_fog(const HostList& list, uint32_t further);
    // The light water mirrors, gathered from the rays around (calmwater.cpp).
    void calm_water(const HostList& list);
    // The surfaces Ray Reconstruction is told of: noted where their targets are bound, made into its guides behind the
    // program that joins the mirrored rays (rayguides.cpp).
    void note_surfaces();
    void ray_guides(const HostList& list);
    void ray_guides_before(const HostList& list, bool water);
    // Before a dispatch that resolves the hair: its two colour textures, for hair_colours.
    void name_hair_colours() const;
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

// Draws, dispatches recorded on the host so far; draws, mesh dispatches and
// dispatches dropped (no host pipeline) since the last take.
uint64_t drawn();
uint64_t dispatched();
uint64_t take_dropped();
uint64_t dropped_now();
void count_drawn();
void count_dispatched();
void count_dropped();
#ifdef VICIOUS_DIAGNOSTICS
// Marks the last traced draw as not run on the host.
void dropped(size_t pipeline);
// The draws traced since the last present (with debug logging for this
// module): logged when the frame comes out black.
void trace_frame(std::string line);
std::vector<std::string> take_frame();
#endif

// The heap pass's counters (host's frame line reads them, under their
// C names in gpudraw.h).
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
// Diagnostics: every kept answer used is compared with the one found now.
void resolved_check(const char* asker, const char* cache, uint64_t address, uint64_t len, uint64_t stamp,
                    std::optional<std::pair<uint64_t, uint64_t>> range, const mirror::Shadow* kept, uint64_t kept_at,
                    uint64_t kept_len, const mirror::Shadow* fresh, uint64_t fresh_at, uint64_t fresh_len);
std::string program_of(size_t pipeline, const pipeline::Translated* t);
#endif

// ---- thread-locals of a bind

// While a stage's tables are walked (`State::bind`): whether that stage's
// shader can store to buffers (`Translated::stores`).
extern thread_local bool STORES;
#ifdef VICIOUS_DIAGNOSTICS
// The grid of pixels last read after a draw on this thread
// (`State::cells_after`): the host list, the target and the grid's first
// slot. The next draw there takes it as its "before".
struct CellsRead {
    size_t list = 0;
    size_t target = 0;
    uint64_t slot = 0;
};
extern thread_local CellsRead CELLS_READ;
#endif

// While a draw or dispatch is prepared (`State::bind`): the title textures
// its views move to unordered access, and those it reads through a view in
// another format that is a view of the texture itself (formatviews).
struct CastUse {
    std::vector<size_t> written;
#ifdef VICIOUS_DIAGNOSTICS
    std::vector<size_t> read;
    bool both = false;
#endif
    void clear();
    // A texture read through a view in another format: whether the same
    // command writes it.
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

// Root views and their biases (draw.cpp).
std::optional<uint64_t> root_view(const HostList& list, Memo& memo, uint64_t address, uint64_t size);
uint32_t view_bias(const std::vector<Root>& roots, const std::vector<UploadBlock>& blocks, uint8_t slot,
                   Memo* memo);
void refresh_root_srv(const HostList& list, mirror::Shadow* shadow, uint64_t address, uint64_t size, uint64_t len);
bool root_srv_at(Sent& sent, const HostList& list, std::optional<uint64_t> gpu, uint32_t param, bool compute);

// A view as a line of the listings says it (null: no view).
std::string describe(const descriptor::View* view);

// The title address of the ray-tracing structure a view names, while the
// ray-tracing calls are hooked (gpu/rt/bvh.cpp).
std::optional<uint64_t> structure_view(const descriptor::View& view);

// A root's type as the diagnostics' lines name it.
std::string root_name(uint32_t root);

}  // namespace vicious::gpu::draw
