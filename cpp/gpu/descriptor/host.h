// Host descriptor heaps behind the title's shader-visible heaps (decision
// 0007, step 3). A view heap holds the title's slots in the title's order
// (slot `i` made from what the title wrote at slot `i`, when it writes it:
// view creation and descriptor copies), for the indices shaders compute
// into the heap; then the slots of the lists a draw's view tables are read
// through (`draw`, `table_lists`): a null slot, the single slots
// lists and root views take, and the staged views (stage.cpp). A sampler
// heap holds the title's samplers in the title's order, made again when a
// draw reads one through a table and finds the slot changed.
//
// host.cpp: the heaps (their slots, locks and tables); host_views.cpp: the
// host views made from the title's (buffer, texture, null views); drawstat.cpp
// (diagnostics): what recording a draw's table entries costs.
#pragma once

#include <array>
#include <set>
#include <span>
#include <unordered_map>
#include <unordered_set>

#include "gpu/descriptor/descriptor.h"
#include "gpu/mirror/shadow.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/texevents.h"
#include "shader/emit/shader.h"

namespace vicious::gpu::descriptor {

using resource::Com;

constexpr std::string_view HOST_TARGET = "vicious_gpu::descriptor::host";

// The dynamic slots of a view heap: single slots a list takes for a
// constant view or a view that is not staged, the views of the scratch
// chunks that hold lists, the root UAVs' one-view tables and the runs of
// title memory's copies (`memory`). A list holds the slots it took
// until its submissions have run, or it is reset or released.
constexpr uint32_t SINGLES = VICIOUS_GPU_HOST_SINGLES;
static_assert(SINGLES == 1u << 17);
// The slots of the view heap made first that hold the staged views
// (stage.cpp), past the single slots.
constexpr uint32_t STAGED = VICIOUS_GPU_HOST_STAGED;
static_assert(STAGED == 1u << 18);
// The translator's table sizes (`translator::emit`): dwords of the
// tables of strides and shifts by heap slot; the bytes a raw view of
// constants reaches.
constexpr uint32_t SLOT_STRIDES_COUNT = ::vicious::shader::emit::SLOT_STRIDES_COUNT;
constexpr uint64_t CONSTANTS_REACH = 0x7fff0000;

// Where the title's slots end in a host view heap of `size` slots whose
// last one is null. The slot there is null too, what an index a shader
// computes into the heap past the title's reads
// (`vicious_translator_set_view_title_limit`); the single slots and the
// staged views follow it.
inline uint32_t host_title_end(uint32_t size) {
    uint64_t less = uint64_t(2) + SINGLES + STAGED;
    return size > less ? uint32_t(size - less) : 0;
}

// Counts since the start the frame-rate line reads (`vicious_gpu_host_counts`):
// buffer views left null because the host would refuse them; writes of
// title view-heap slots with a placed texture view, with a view of a texture
// object; slots of a view heap the title gave back to its pool, and of them
// those that held a buffer view (the last two since the last line).
constexpr size_t HOST_REFUSED_VIEWS = 0, HOST_PLACED_TEXTURE_SLOTS = 1, HOST_OBJECT_TEXTURE_SLOTS = 2,
                 HOST_FREED_SLOTS = 3, HOST_FREED_BUFFER_SLOTS = 4;
inline std::atomic_ref<uint64_t> host_count(size_t i) { return std::atomic_ref<uint64_t>(vicious_gpu_host_counts[i]); }

#ifdef VICIOUS_DIAGNOSTICS
// The highest title slot a device call wrote (plus one; 0: none), and the
// writes at or past the host's title slots.
extern std::atomic<uint64_t> DEVICE_WRITES[2];
#endif

// ---- the raw view shifts ----

// A view heap's table of raw view shifts (`HostHeap::set_shift`): the
// dwords shaders read, mapped, and what each of them holds, in memory of
// ours.
//
// The mapping is write-combined (the card's memory over the bus, or an
// upload buffer). A store to it stays in the processor's write-combining
// buffer, and the next locked instruction waits until that buffer has gone
// out: the unlock of the lock its maker holds, at every view made. So a
// dword is stored only when its slot's shift changes, and the table is
// never read back.
struct Shifts {
    // The buffer (held: the mapping stands while the table does).
    Com<ID3D12Resource> buffer;
    uint32_t* card = nullptr;
    // The shift each dword holds (0, 4, 8 or 12: `raw_window`).
    std::unique_ptr<std::atomic<uint8_t>[]> held;
    Shifts(Com<ID3D12Resource> b, uint32_t* c);
};
// Host slot `index` of the heap whose table is `shifts` (null: no table)
// holds a view that begins `shift` bytes early. By the slot's one maker at
// a time: the thread a staging slot is with, a list's own slot, the
// title's writer of a slot of its heap.
void host_write_shift(Shifts* shifts, uint32_t index, uint32_t shift);
#ifdef VICIOUS_DIAGNOSTICS
void host_shifts_line(double frames);
#endif

// ---- the views made ----

// What `host_make` made: the host resource the slot views (none for a view
// of nothing of the host's), and for a raw buffer view the bytes by which
// it begins before the title's view (0 for any other view).
struct HostMade {
    Com<ID3D12Resource> resource;
    uint32_t shift = 0;
};

// Makes the host descriptor for `view` at `at`; none if it cannot.
std::optional<HostMade> host_make(const View& view, D3D12_CPU_DESCRIPTOR_HANDLE at);
// The view of a registry texture `found` gives (`texevents_hold`'s), at `at`;
// none if there is none to show (the slot is left as it is).
std::optional<HostMade> host_make_event_found(D3D12_CPU_DESCRIPTOR_HANDLE at, resource::TexFound found);
// `VICIOUS_GREY_STANDIN` (on): for a texture shader view (1D, 2D, 3D, cube,
// their arrays) of a colour format, of texture object `texture` that waits
// for its host copy, the grey stand-in's view at `at` (true); false for any
// other view, or with the switch off.
bool host_grey_standin(const View& view, size_t texture, D3D12_CPU_DESCRIPTOR_HANDLE at);
// The resource `host_make` would make `view` on, fetched by the same calls
// (each makes it on first use) with no descriptor written and nothing
// counted, held while this is; with its identity (`viewhold_fetched`).
struct HostFetched {
    mirror::ShadowRef shadow;
    resource::HostRef copy;
    Com<ID3D12Resource> texture;
    size_t id = 0;
};
std::optional<HostFetched> host_fetch_resource(const View& view);
// `VICIOUS_BUFFER_AHEAD`: the title buffer range `host_make` fetches the copy
// of for a buffer view.
std::optional<std::pair<uint64_t, uint64_t>> host_ahead_range(const View& view);
// A null view of the kind `view` is at `at`.
void host_null_for(const View& view, D3D12_CPU_DESCRIPTOR_HANDLE at);
// A plain null shader view at `at`.
void host_null_view(D3D12_CPU_DESCRIPTOR_HANDLE at);
// A raw buffer view that reads zeros at `at`.
void host_null_buffer_view(D3D12_CPU_DESCRIPTOR_HANDLE at);
// A plain point sampler at `at`.
void host_null_sampler(D3D12_CPU_DESCRIPTOR_HANDLE at);
// Whether `view` is of a texture the title may fill itself: a texture it
// placed in memory, or a texture object.
bool host_is_texture_view(const View& view);
// Bytes per element of a buffer view as the console's descriptor holds
// them for indexed reads; none if `view` is not a buffer view.
std::optional<uint32_t> host_view_stride(const View& view);
// The view words of a host view description (40 bytes, the format back to
// the title's as the description has it).
std::array<uint32_t, 10> host_view_words(const void* desc, size_t bytes);
// Whether a texture view (`words`, a shader view's when !unordered) at
// texture `texture` reads mips and slices the texture has (`at`: the
// title's slot, for the warning).
bool host_in_texture(ID3D12Resource* texture, const uint32_t* words, size_t at, bool unordered);

// The title memory a buffer shader or unordered access view reads (address,
// length).
std::optional<std::pair<uint64_t, uint64_t>> host_buffer_range(const View& view);
// The title memory the host slot of buffer view `view` is made on: the
// whole buffer the view is of, which is what `host_make` finds the host copy
// by.
std::optional<std::pair<uint64_t, uint64_t>> host_buffer_extent(const View& view);
// The host copy buffer view `view` reads: the copy, the title range it
// reads there (`at`, `len`), and the title range it was found by (the
// whole buffer, or the range the view reads).
struct CopyBy {
    mirror::ShadowRef copy;
    uint64_t at = 0, len = 0;
    uint64_t by_at = 0, by_len = 0;
};
std::optional<CopyBy> host_buffer_copy_by(const View& view);
// What `host_buffer_copy_by` asks, laid out for the draw state: the ranges
// (none for another view or an empty range: false) and the title memory
// `[watch_start, watch_end)` whose host copies decide the answer. The copy
// itself is asked by the caller (`found_at`, `found_len`).
struct CopyAsk {
    uint64_t at = 0, len = 0;
    std::optional<std::pair<uint64_t, uint64_t>> extent;
    uint64_t watch_start = 0, watch_end = 0;
};
std::optional<CopyAsk> host_copy_ask(const View& view);

// Why a placed buffer view's bytes are not read in the fed heap.
enum class NotFed : uint32_t { Typed = 0, Outside = 1 };
struct FedBytes {
    bool ok = false;
    NotFed why = NotFed::Outside;
    uint64_t at = 0;
    uint32_t len = 0;
};
// A placed buffer view (`resource` 14 words, `desc` 16) that reads bytes of
// the graphics heap fed in the card's memory: where they lie and how many.
FedBytes host_fed_bytes(const uint32_t* resource, const uint32_t* desc);

// ---- texture views as a use finds them ----

// A placed texture view as the view of the texture made for its memory or
// cast over it; none for any other view.
std::optional<View> host_placed_texture(const View& view);

// A texture view's host side, as a use asks for it: a view the title placed
// in another format that is a view of the texture the host writes there;
// the texture's host copy; of an unordered view of a depth texture, its
// colour twin; of a shader view of a texture made for a placed view, the
// texture the host writes in the same memory.
struct TextureSide {
    bool cast = false;
    resource::HostRef copy;
    resource::TwinRef twin;
    std::optional<size_t> alias;
    // Of `view`, a view as `host_placed_texture` leaves it (`placed`: one it
    // gave), found as a use finds it: the host copy is made if it is not
    // yet. Empty for a view of neither kind.
    static TextureSide of(const View& view, bool placed);
};

// What a use of a texture view finds it to be: the view a placed one stands
// for, and its host side; with the handles of the copy and twin once
// lent (`lend`: a staged view keeps them for the draw state to borrow while
// it stands).
struct TextureUse {
    std::optional<View> placed;
    TextureSide side;
    const void* copy_arc = nullptr;
    const void* twin_arc = nullptr;

    TextureUse() = default;
    TextureUse(TextureUse&& o) noexcept;
    TextureUse& operator=(TextureUse&& o) noexcept;
    TextureUse(const TextureUse&) = delete;
    TextureUse& operator=(const TextureUse&) = delete;
    ~TextureUse();
    // The handles made, for a borrow that does not count.
    void lend();
};
// Of a texture view, what a use of it finds it to be; none for a view of
// no texture.
std::optional<TextureUse> host_texture_use(const View& view);

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics builds: at every use of a staged view's kept texture use (its
// placed view, or null, and its side as the draw state has it), it is
// compared with the one a use finds now (`host_texture_use`); differences
// counted (drawstat), the first 16 said.
void host_texture_check(const View& view, const View* kept_placed, const vicious_gpu_texture_side& kept);
// A texture `slot` shows was let go (`host::shown_after_let_go`).
void host_shown_after_let_go(ID3D12Resource* texture, uint32_t slot, std::string_view by);
#endif

// ---- the heaps ----

// Where the GPU addresses of the host heaps lie (device-removed reports).
std::string host_near_heaps(uint64_t va);
// The host device's removed reason, the first time it is asked after.
std::optional<std::string> host_device_removed();
// Picks, once, the null slot at the end of every host view heap and tells
// the translator.
void host_probe_view_limit();

class Striped;
class Mirror;

class HostHeap;

// `VICIOUS_RENDER_LOCKS`'s sites of the view lock.
enum class LockSite : uint32_t { MakeDraw = 0, MakeOther = 1, Unmake = 2, Apart = 3 };

// The lock over a slot's record key held: the whole vector's, or with
// `VICIOUS_VIEW_STRIPES` the stripe of the one slot. A holder reads and
// writes only that slot's key, and takes no other slot's lock of the same
// heap.
class MadeLock {
public:
    // The whole vector's lock, taken (`lock`).
    MadeLock(HostHeap& heap, std::unique_lock<std::mutex> lock);
    // The stripe of slot `index`, taken at `site`.
    MadeLock(HostHeap& heap, Striped& striped, uint32_t index, LockSite site);
    ~MadeLock();
    MadeLock(const MadeLock&) = delete;
    MadeLock& operator=(const MadeLock&) = delete;
    // Slot `i`'s key (the caller keeps `i` below the slots).
    uint64_t get(size_t i) const;
    void set(size_t i, uint64_t key);
    // The key, the slot left 0 (none out of range).
    std::optional<uint64_t> take(size_t i);

private:
    void check(size_t i) const;
    HostHeap& heap_;
    std::unique_lock<std::mutex> lock_;
    Striped* striped_ = nullptr;
    uint32_t index_ = 0;
    uintptr_t before_ = 0;
};

class HostHeap : public vicious_gpu_host_heap_head {
public:
    // A host heap of the kind (`samplers`) for a title heap of `count`
    // descriptors; null if the host makes none.
    static HostHeap* make(bool samplers, uint32_t count);
    ~HostHeap();
    HostHeap(const HostHeap&) = delete;
    HostHeap& operator=(const HostHeap&) = delete;

    // `n` consecutive free dynamic slots (view heaps only), taken until
    // `release`: the first's index.
    std::optional<uint32_t> take_dynamic(uint32_t n);
    // Where the `size` bytes at title address `address` lie in the heap
    // view, in units of 16 bytes, if they lie in it on 16 bytes.
    std::optional<uint32_t> heap_view(uint64_t address, uint32_t size);
    // The null slot that ends the title's slots in a view heap.
    uint32_t title_null() const { return dynamic_base - 1; }
    bool samplers() const { return sampler != 0; }
    ID3D12DescriptorHeap* descriptor_heap() const { return heap_.get(); }
    ID3D12Resource* strides_resource() const { return strides_buffer_.get(); }
    ID3D12Resource* shifts_resource() const { return shifts_ ? shifts_->buffer.get() : nullptr; }
    // Host slot `index` now holds a view that begins `shift` bytes before
    // the console's view it was made from.
    void set_shift(uint32_t index, uint32_t shift) { host_write_shift(shifts_.get(), index, shift); }
    // Makes host slot `index` (title slot `handle`) null again if it shows
    // `texture`, at the end of its linger. True if it did.
    bool unmake_shown(uint32_t index, uint64_t handle, ID3D12Resource* texture);
    // Whether title slot `index` holds a host resource for what it shows.
    bool keeps(uint32_t index);
    // VICIOUS_ALIAS_LET_GO: the title slots that show a resource placed in
    // one of `heaps` (of alias pool layouts the title replaced), and the
    // let-go of one of them (which of `heaps` it let go of).
    std::vector<uint32_t> slots_placed_in(std::span<void* const> heaps);
    // VICIOUS_RELEASED_SLOTS: makes null every title slot that shows one of
    // `gone` (host copies of textures the title released): how many, and how
    // many of them were not counted made.
    std::array<uint32_t, 2> unmake_released(const std::unordered_set<ID3D12Resource*>& gone);
    std::optional<size_t> let_go_placed(uint32_t index, uint64_t handle, std::span<void* const> heaps);
    // Runs `f`, a write of a slot's record, under the lock every making
    // holds over its read of the record and its judgement.
    template <typename F>
    void apart(uint32_t index, F&& f) {
        Apart held(*this, index);
        f();
    }
    // The title slots that hold buffer views.
    std::vector<uint32_t> buffer_slots();
    // The title slots whose buffer view was written, or went, since the last
    // call.
    std::vector<uint32_t> buffer_changes();
    // The title gave title slot `index` back to its view pool; the slot goes
    // back to the pool (VICIOUS_SLOT_HOLD_BUFFERS: a buffer view slot keeps
    // its view and stride until then).
    void buffer_slot_freed(uint32_t index);
    void buffer_slot_returning(uint32_t index);
    // Gives back `n` dynamic slots from `first`.
    void release(uint32_t first, uint32_t n);
    // Makes slot `index` read nothing: a null view, or a plain sampler.
    void make_null(uint32_t index);
    // Makes slot `index` (a single slot of a list) from `view`, a null view
    // if the host cannot: the host resource it shows, for the list to hold.
    Com<ID3D12Resource> make_held(uint32_t index, const View& view);
    // Makes slot `index` a null view of the kind `view` is.
    void make_null_for(uint32_t index, const View& view);
    // Raw buffer views at dynamic slot `index`: of `len` bytes of `buffer`
    // from byte `offset`, and one that reads zeros; the same as unordered
    // access views.
    void raw_at(uint32_t index, ID3D12Resource* buffer, uint64_t offset, uint64_t len);
    void null_raw_at(uint32_t index);
    void raw_uav_at(uint32_t index, ID3D12Resource* buffer, uint64_t offset, uint64_t len);
    void null_raw_uav_at(uint32_t index);
    uint64_t gpu_handle(uint32_t index) const { return gpu + uint64_t(index) * step; }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu_at(uint32_t index) const {
        return D3D12_CPU_DESCRIPTOR_HANDLE{size_t(cpu) + size_t(index) * step};
    }
    // Makes host slot `index` from the record at `handle` again, changed or
    // not, as `by` makes it.
    void remake(uint32_t index, uint64_t handle, By by);
    // `mirror_by` for a draw (`for_draw`), else as at the title's write.
    std::optional<View> mirror(uint32_t index, uint64_t handle, bool for_draw) {
        return mirror_by(index, handle, for_draw ? By::Draw : By::Write);
    }
    // Makes host slot `index` from the record the title has at `handle` if it
    // changed since, and returns the view recorded there.
    std::optional<View> mirror_by(uint32_t index, uint64_t handle, By by) {
        return make_from(index, handle, by, false);
    }
#ifdef VICIOUS_DIAGNOSTICS
    std::vector<uint32_t> buffer_slots_from(uint32_t from, size_t most);
    size_t buffer_slot_count();
    bool buffer_changed(uint32_t index);
    uint8_t null_why(uint32_t index) const;
    void set_null_why(uint32_t index, uint8_t why);
    std::optional<bool> shows(uint32_t index, ID3D12Resource* buffer);
    std::optional<std::string> describe_slot(uint32_t index);
    std::tuple<uint64_t, size_t, uint64_t, uint8_t> pick_key(uint32_t index, std::optional<uint64_t> handle);
    std::string describe_pick(uint32_t index, std::optional<uint64_t> handle);
#endif

private:
    friend class MadeLock;
    // A slot's kept host resource behind its own lock.
    struct Kept {
        SRWLOCK lock = SRWLOCK_INIT;
        ID3D12Resource* resource = nullptr;
    };
    // The lock `apart` holds.
    class Apart {
    public:
        Apart(HostHeap& heap, uint32_t index);
        ~Apart();
        Apart(const Apart&) = delete;
        Apart& operator=(const Apart&) = delete;

    private:
        std::optional<MadeLock> made_;
        vicious_gpu_viewhold_guard held_{};
        bool holding_ = false;
    };

    HostHeap() = default;
    bool held_by_lists(uint32_t index) const { return index >= count; }
    void keep(uint32_t index, Com<ID3D12Resource> resource);
    void keep_shown(uint32_t index, ID3D12Resource* resource);
    void unmake(MadeLock& made, uint32_t index);
    void note_buffer(uint32_t index, const View* view);
    void null_sampler_at(uint32_t index) { host_null_sampler(cpu_at(index)); }
    HRESULT fill_null(D3D12_DESCRIPTOR_HEAP_TYPE kind, uint32_t total);
    std::optional<View> make_from(uint32_t index, uint64_t handle, By by, bool again);
    void make_ahead(uint32_t index, uint64_t handle, bool again);
    ID3D12Resource* kept_resource(uint32_t index);
#ifdef VICIOUS_DIAGNOSTICS
    std::optional<uint64_t> made_key(uint32_t index);
#endif

    Com<ID3D12DescriptorHeap> heap_;
    // The heap view's making tried (under its lock).
    std::mutex heap_view_lock_;
    bool heap_view_tried_ = false;
    // The record (view index and generation) each slot was last made from.
    // Its lock is held by every making from the read of the record to the
    // end of its judgement.
    std::mutex made_lock_;
    std::vector<uint64_t> made_;
    // `VICIOUS_VIEW_STRIPES`: the keys behind a lock per stripe of slots
    // instead (`made_` is then empty and never locked).
    std::unique_ptr<Striped> striped_;
    // `VICIOUS_OPT_VIEW_MIRROR`: the stride table's RAM copy and the buffer
    // slots' bitmap.
    std::unique_ptr<Mirror> mirror_;
    // The host resource each slot views, held while the slot does: shaders
    // index heaps directly, so a slot the title has not rewritten since it
    // released the resource may still be read, and a freed host resource
    // read there is a GPU page fault.
    std::unique_ptr<Kept[]> kept_;
    uint32_t slots_end_ = 0;
    // Where the search for free dynamic slots starts, and which are taken.
    std::mutex next_lock_;
    uint32_t next_ = 0;
    std::vector<bool> taken_;
    // How many dynamic slots are free (changed under `next_lock_`).
    std::atomic<uint32_t> free_{0};
    // The shortest run that found no free slots since slots were last given
    // back (UINT32_MAX: none).
    std::atomic<uint32_t> too_long_{UINT32_MAX};
    // View heaps: the bytes per element of the buffer view at each title
    // slot (`SLOT_STRIDES` of the translator), mapped.
    Com<ID3D12Resource> strides_buffer_;
    uint32_t* strides_data_ = nullptr;
    // View heaps: the raw view shifts by host slot.
    std::shared_ptr<Shifts> shifts_;
    // Title slots holding buffer views, and of those and of the slots that
    // left the set the ones written since `buffer_changes` last took them.
    std::mutex buffers_lock_;
    std::set<uint32_t> buffers_;
    std::mutex changed_lock_;
    std::unordered_set<uint32_t> changed_;
#ifdef VICIOUS_DIAGNOSTICS
    // Per slot why the placed texture view it was last made from reads
    // nothing (0: it reads its texture, or is no such view).
    std::unique_ptr<std::atomic<uint8_t>[]> null_why_;
    uint32_t null_whys_ = 0;
#endif
};
static_assert(std::is_standard_layout_v<vicious_gpu_host_heap_head>);

// ---- diagnostics: what recording a draw's table entries costs ----

#ifdef VICIOUS_DIAGNOSTICS
namespace drawstat {
// The counts, as the draw state numbers them.
constexpr size_t TABLES = 0, TABLES_T = 1, LOOKED = 2, MADE = 3, MADE_BUFFERS = 4, MADE_T = 5, LOCK_WAITS = 6,
                 LOCK_T = 7, READABLE = 8, READABLE_T = 9, BUFFER_OWNED = 10, BUFFER_REFRESH = 11, BUFFER_NONE = 12,
                 TEXTURE = 13, TEXTURE_UNORDERED = 15, OTHER = 16, FIND_ROOT_SRV = 17, SLOTS_ROOT_UAVS = 18,
                 LIST_BINDS = 19, LIST_T = 20, LIST_NONE = 21, LIST_DROPPED = 22, LIST_TABLES = 23, LIST_STAGED = 24,
                 LIST_CONSTANT = 25, LIST_SINGLE = 26, LIST_NULL = 27, LIST_ELSEWHERE = 28, LIST_SINGLES = 29,
                 FINDS = 30, FIND_KINDS = 8, RESOLVED_STAGED = 38, RESOLVED_MEMO = 39, CHECK_COMPARED = 40,
                 CHECK_DIFFERENT = 41, CHECK_DIFFERENT_TOLD = 42, TEXTURE_RESOLVED = 43, TEXTURE_CHECK_COMPARED = 44,
                 TEXTURE_CHECK_DIFFERENT = 45, TARGETS_NOTED = 46, TARGETS_SKIPPED = 47, TARGETS_COMPARED = 48,
                 TARGETS_DIFFERENT = 49, REFRESHES = 53, COPIES_HELD = 54, COPIES_HELD_AGAIN = 55,
                 REPEAT_COMPARED = 56, REPEAT_DIFFERENT = 57, SIGHTS = 58, CONSTANTS_OFF_256 = 64,
                 CONSTANTS_NOT_VIEWED = 65, CONSTANTS_FILLED = 66, CONSTANTS_MADE = 67, CONSTANTS_OTHER_RECORD = 68,
                 CONSTANTS_OTHER_KIND = 69, CONSTANTS_NULL = 70, OWNED_FIRST = 71, OWNED_AGAIN = 72,
                 OWNED_OBJECT = 73, UNORDERED_DECLARED = 74, RESOLVED_FED = 75, TEXTURE_KEPT = 76, N = 77;

inline uint64_t ticks() { return __rdtsc(); }
// Counted on this thread (added to the totals every 256 counts).
void add(size_t what, uint64_t n);
// `free` dynamic slots are left after some were taken.
void free_left(uint32_t free);
// This thread's counts into the totals.
void flush();
// The lines, per frame.
void line(double frames);
// Whether this check is run (Hydrogen phase 8.4a): the checks that redo an
// answer to compare it (the bind path's "check:" counts, the texture events'
// picks) run once in every VICIOUS_DIAG_EVERY asks on each thread (unset:
// 64; 1: every one, as before). Redoing every answer took the shared locks
// the answers spare, and the frame's recording with them; the counts beside
// the checks stay whole.
bool sampled();

// A span of the thread's time: counted once and its ticks added at its end.
class Span {
public:
    Span(size_t count, size_t time) : count_(count), time_(time), began_(ticks()) {}
    ~Span() {
        add(count_, 1);
        add(time_, ticks() - began_);
    }
    Span(const Span&) = delete;
    Span& operator=(const Span&) = delete;

private:
    size_t count_, time_;
    uint64_t began_;
};
}  // namespace drawstat
#endif

}  // namespace vicious::gpu::descriptor
