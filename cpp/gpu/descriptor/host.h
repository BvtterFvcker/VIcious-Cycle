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
#include <atomic>
#include <bit>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <tuple>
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

// Buffer views left null because the host would refuse them, since the start
// (the frame-rate line reads it).
inline std::atomic_ref<uint64_t> host_refused_views() {
    return std::atomic_ref<uint64_t>(vicious_gpu_host_refused_views);
}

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
    // Notches of strips yet to trot up (keptup.cpp); empty paw where spells sniff what is carved here.
    void* marks = nullptr;
    // The shift each dword holds (0, 4, 8 or 12: `raw_window`), or
    // SHOWS_STRUCTURE.
    std::unique_ptr<std::atomic<uint8_t>[]> held;
    // Same shifts packed for who lays lists: two seeds a nest (shift / 4), sixteen nests a grunt word, so whole tribe's
    // lies in one quick pouch.
    std::unique_ptr<std::atomic<uint32_t>[]> packed;
    Shifts(Com<ID3D12Resource> b, uint32_t* c, void* m);
    ~Shifts();
    Shifts(const Shifts&) = delete;
    Shifts& operator=(const Shifts&) = delete;
};
// Host slot `index` of the heap whose table is `shifts` (null: no table)
// holds a view that begins `shift` bytes early. By the slot's one maker at
// a time: the thread a staging slot is with, a list's own slot, the
// title's writer of a slot of its heap.
void host_write_shift(Shifts* shifts, uint32_t index, uint32_t shift);
void host_lay_words(const Shifts* shifts, uint32_t* to, const uint32_t* from, size_t n);
// In that table, a slot that shows a structure to trace: the programs that pick
// one from the heap trace no other (shaders/replace/trace_shadow_rays.hlsli, and
// the translator's constant of the same name).
constexpr uint32_t SHOWS_STRUCTURE = 0x80;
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
    // Of a buffer view: the host copy it was made on.
    mirror::ShadowRef copy{};
};

// Makes the host descriptor for `view` at `at`; none if it cannot.
std::optional<HostMade> host_make(const View& view, D3D12_CPU_DESCRIPTOR_HANDLE at);
// The view of a registry texture `found` gives (`texevents_hold`'s), at `at`;
// none if there is none to show (the slot is left as it is).
std::optional<HostMade> host_make_event_found(D3D12_CPU_DESCRIPTOR_HANDLE at, resource::TexFound found);
// For a texture shader view (1D, 2D, 3D, cube,
// their arrays) of a colour format, of texture object `texture` that waits
// for its host copy, the grey stand-in's view at `at` (true); false for any
// other view.
bool host_grey_standin(const View& view, size_t texture, D3D12_CPU_DESCRIPTOR_HANDLE at);
// The resource `host_make` would make `view` on, fetched by the same calls
// (each makes it on first use) with no descriptor written and nothing
// counted, held while this is.
struct HostFetched {
    mirror::ShadowRef shadow;
    resource::HostRef copy;
    Com<ID3D12Resource> texture;
};
std::optional<HostFetched> host_fetch_resource(const View& view);
// The title buffer range `host_make` fetches the copy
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
bool host_in_texture(const D3D12_RESOURCE_DESC& d, const uint32_t* words, size_t at, bool unordered);

// The title memory a buffer shader or unordered access view reads (address,
// length).
std::optional<std::pair<uint64_t, uint64_t>> host_buffer_range(const View& view);
// Shift raw window hole of `view` has once its basket stands: big beast's own pebble tells it, twin or no twin. Lists
// written while nest points at nothing yet stay true when it is dug (host_lay_words).
uint32_t host_shift_meant(const View& view);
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
// `made_on`: the copy `host_make` just made the view on, if it did (taken).
std::optional<CopyBy> host_buffer_copy_by(const View& view, mirror::ShadowRef* made_on = nullptr);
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

struct FedBytes {
    bool ok = false;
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

// A set of slots, a bit each, changed and read by any thread with no lock.
class SlotBits {
public:
    void room(size_t slots) {
        words_ = (slots + 63) / 64;
        bits_ = std::make_unique<std::atomic<uint64_t>[]>(words_);
    }
    // Slot `i` put in the set; false: past its end.
    bool insert(uint32_t i) {
        if (i / 64 >= words_) return false;
        std::atomic<uint64_t>& w = bits_[i / 64];
        if ((w.load(std::memory_order_acquire) & bit(i)) == 0) w.fetch_or(bit(i), std::memory_order_acq_rel);
        return true;
    }
    // The same, always written: the thread that takes the set next sees all
    // that was done before (a bit already there may be being taken now).
    void mark(uint32_t i) {
        if (i / 64 < words_) bits_[i / 64].fetch_or(bit(i), std::memory_order_acq_rel);
    }
    // Slot `i` taken out of the set; whether it was in it.
    bool erase(uint32_t i) {
        if (!contains(i)) return false;
        return (bits_[i / 64].fetch_and(~bit(i), std::memory_order_acq_rel) & bit(i)) != 0;
    }
    bool contains(uint32_t i) const {
        return i / 64 < words_ && (bits_[i / 64].load(std::memory_order_acquire) & bit(i)) != 0;
    }
    // The set in order from slot `from` on, `most` at most.
    std::vector<uint32_t> list(uint32_t from = 0, size_t most = SIZE_MAX) const {
        std::vector<uint32_t> out;
        for (size_t w = from / 64; w < words_ && out.size() < most; w++) {
            uint64_t left = bits_[w].load(std::memory_order_acquire);
            if (w == from / 64) left &= ~uint64_t(0) << (from % 64);
            for (; left != 0 && out.size() < most; left &= left - 1)
                out.push_back(uint32_t(w * 64) + uint32_t(std::countr_zero(left)));
        }
        return out;
    }
    // The set in order, left empty.
    std::vector<uint32_t> take() {
        std::vector<uint32_t> out;
        for (size_t w = 0; w < words_; w++) {
            if (bits_[w].load(std::memory_order_relaxed) == 0) continue;
            for (uint64_t left = bits_[w].exchange(0, std::memory_order_acq_rel); left != 0; left &= left - 1)
                out.push_back(uint32_t(w * 64) + uint32_t(std::countr_zero(left)));
        }
        return out;
    }
    size_t size() const {
        size_t n = 0;
        for (size_t w = 0; w < words_; w++) n += size_t(std::popcount(bits_[w].load(std::memory_order_relaxed)));
        return n;
    }

private:
    static constexpr uint64_t bit(uint32_t i) { return uint64_t(1) << (i % 64); }
    std::unique_ptr<std::atomic<uint64_t>[]> bits_;
    size_t words_ = 0;
};

// Dynamic slots a list took: the title heap's address, the first, how many.
using DynamicRun = std::tuple<size_t, uint32_t, uint32_t>;

class HostHeap : public vicious_gpu_host_heap_head {
public:
    // A host heap of the kind (`samplers`) for a title heap of `count`
    // descriptors; null if the host makes none.
    static HostHeap* make(bool samplers, uint32_t count);
    ~HostHeap();
    HostHeap(const HostHeap&) = delete;
    HostHeap& operator=(const HostHeap&) = delete;

    // `n` consecutive free dynamic slots (view heaps only; at most 64, or whole
    // 64s), taken until `release`: the first's index.
    std::optional<uint32_t> take_dynamic(uint32_t n);
    // Where the `size` bytes at title address `address` lie in the heap
    // view, in units of 16 bytes, if they lie in it on 16 bytes.
    std::optional<uint32_t> heap_view(uint64_t address, uint32_t size);
    // The card's address of the heap view's first byte and its length; zeros
    // before it is made.
    std::pair<uint64_t, uint64_t> heap_view_place() const {
        const uint64_t len = heap_view_len_.load(std::memory_order_acquire);
        return {heap_view_gpu_.load(std::memory_order_relaxed), len};
    }
    // The null slot that ends the title's slots in a view heap.
    uint32_t title_null() const { return dynamic_base - 1; }
    bool samplers() const { return sampler != 0; }
    ID3D12DescriptorHeap* descriptor_heap() const { return heap_.get(); }
    ID3D12Resource* strides_resource() const { return strides_buffer_.get(); }
    ID3D12Resource* shifts_resource() const { return shifts_ ? shifts_->buffer.get() : nullptr; }
    // Host slot `index` now holds a view that begins `shift` bytes before
    // the console's view it was made from.
    void set_shift(uint32_t index, uint32_t shift) { host_write_shift(shifts_.get(), index, shift); }
    // Grunt words `from` as chants read them in list at `to`: with shift beside nest (shader::emit::shifts_in_lists).
    void lay_words(uint32_t* to, const uint32_t* from, size_t n) const { host_lay_words(shifts_.get(), to, from, n); }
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
    // holds over its read of the record and its judgement (none for a slot
    // past the heap's title slots, which nothing makes).
    template <typename F>
    void apart(uint32_t index, F&& f) {
        if (index >= count) return f();
        Making held(slots_[index]);
        f();
    }
    // The title slots that hold buffer views.
    std::vector<uint32_t> buffer_slots();
    // The title slots whose buffer view was written, or went, since the last
    // call.
    std::vector<uint32_t> buffer_changes();
    // (New scratches since last man scratched: `make` gets them, each once. One man at a time; next man waits,
    // finds all done. Done is said after making, never before.)
    template <typename F>
    void make_new_buffers(F&& make) {
        if (new_done_.load(std::memory_order_acquire) >= change_count_.load(std::memory_order_acquire)) return;
        std::lock_guard one(new_lock_);
        const uint64_t upto = change_count_.load(std::memory_order_acquire);
        if (new_done_.load(std::memory_order_relaxed) >= upto) return;
        make(new_.take());
        new_done_.store(upto, std::memory_order_release);
    }
    // Title slot `index`, which the title freed, goes back to its view pool:
    // a buffer view it held is looked at in the next pass.
    void buffer_slot_returning(uint32_t index);
    // Gives back dynamic slots taken.
    void release(std::span<const DynamicRun> runs);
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
    // A slot of the heap, all of it in half a line of memory. A title slot has
    // the record (view index and generation) it was last made from, behind
    // the lock every making holds from its read of the record to the end of
    // its judgement; a holder takes no other slot's `making`. Every slot has
    // the host resource it views, held while it does, behind a lock of its
    // own: shaders index heaps directly, so a slot the title has not
    // rewritten since it released the resource may still be read, and a freed
    // host resource read there is a GPU page fault.
    struct alignas(32) Slot {
        SRWLOCK making = SRWLOCK_INIT;
        std::atomic<uint64_t> key{0};
        SRWLOCK lock = SRWLOCK_INIT;
        ID3D12Resource* resource = nullptr;
    };
    // A slot's `making` held, and the key under it.
    class Making {
    public:
        explicit Making(Slot& slot) : slot_(slot) { AcquireSRWLockExclusive(&slot.making); }
        ~Making() { ReleaseSRWLockExclusive(&slot_.making); }
        Making(const Making&) = delete;
        Making& operator=(const Making&) = delete;
        uint64_t key() const { return slot_.key.load(std::memory_order_relaxed); }
        void set(uint64_t key) { slot_.key.store(key, std::memory_order_relaxed); }

    private:
        Slot& slot_;
    };

    HostHeap() = default;
    bool held_by_lists(uint32_t index) const { return index >= count; }
    void keep(uint32_t index, Com<ID3D12Resource> resource);
    void keep_shown(uint32_t index, ID3D12Resource* resource);
    void unmake(Making& made, uint32_t index);
    void note_buffer(uint32_t index, const View* view, By by);
    void null_sampler_at(uint32_t index) { host_null_sampler(cpu_at(index)); }
    HRESULT fill_null(D3D12_DESCRIPTOR_HEAP_TYPE kind, uint32_t total);
    std::optional<View> make_from(uint32_t index, uint64_t handle, By by, bool again);
    ID3D12Resource* kept_resource(uint32_t index);
#ifdef VICIOUS_DIAGNOSTICS
    std::optional<uint64_t> made_key(uint32_t index);
#endif

    Com<ID3D12DescriptorHeap> heap_;
    // The heap view's making tried (under its lock).
    std::mutex heap_view_lock_;
    bool heap_view_tried_ = false;
    std::atomic<uint64_t> heap_view_gpu_{0}, heap_view_len_{0};
    std::unique_ptr<Slot[]> slots_;
    uint32_t slots_end_ = 0;
    // Where the search for free dynamic slots starts, and which are free, a
    // bit each.
    std::mutex next_lock_;
    uint32_t next_ = 0;
    std::vector<uint64_t> free_bits_;
    // How many dynamic slots are free (changed under `next_lock_`).
    std::atomic<uint32_t> free_{0};
    // The shortest run that found no free slots since slots were last given
    // back (UINT32_MAX: none).
    std::atomic<uint32_t> too_long_{UINT32_MAX};
    // View heaps: the bytes per element of the buffer view at each title
    // slot (`SLOT_STRIDES` of the translator), mapped.
    Com<ID3D12Resource> strides_buffer_;
    uint32_t* strides_data_ = nullptr;
    void* strides_marks_ = nullptr;
    // What the table holds (a slot's word under the slot's lock): a stride
    // that stays is not written again into the card's memory.
    std::unique_ptr<uint32_t[]> strides_held_;
    // View heaps: the raw view shifts by host slot.
    std::shared_ptr<Shifts> shifts_;
    // Title slots holding buffer views, and of those and of the slots that
    // left the set the ones written since `buffer_changes` last took them.
    // (Bits, so the threads that make slots never wait for each other here;
    // a slot's changes come one at a time, under the slot's own lock.)
    SlotBits buffers_;
    SlotBits changed_;
    std::atomic<uint64_t> change_count_{0};
    // (Same scratches again, for man in a hurry. Never take this lock with a hole's own lock in hand.)
    SlotBits new_;
    std::mutex new_lock_;
    std::atomic<uint64_t> new_done_{0};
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
                 OWNED_OBJECT = 73, UNORDERED_DECLARED = 74, RESOLVED_FED = 75, TEXTURE_KEPT = 76, BINDS = 77, ROOTS_CHANGED = 78, ONLY_CONSTANTS = 79,
                 LISTS_PUT = 80, LISTS_PUT_AGAIN = 81, OWN_CONSTANTS = 82, OWN_CONSTANTS_AGAIN = 83, OWN_VIEWS = 84,
                 OWN_VIEWS_AGAIN = 85, TEXTURES_TOLD = 86, TEXTURES_TOLD_T = 87, N = 88;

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
