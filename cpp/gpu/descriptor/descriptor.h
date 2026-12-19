// Descriptor heaps: zeroed memory, with handles that are plain addresses
// (CPU and GPU alike, as on the console); the title's view records; the
// host heaps behind the shader-visible heaps (host.h); the staged views of
// the binds (stage.h); and the small modules around them: the tables the
// title fills (`tablefill`), the slots its material tables name
// (`tableslots`), the freed slots held back from its pool (`slotfree`), the
// ring names of per-frame views (`setnames`) and the bound of the placed
// views' entries (`bound`).
//
// Descriptor sizes: views 32 bytes and samplers 16, the size of RDNA 2's
// image and sampler descriptors, so a title that copies descriptors itself
// moves whole ones. Render target and depth views are ours alone; 128 bytes
// leaves room for whatever stride a title assumes.
//
// The other modules reach this through the C exports (bridge/gpudescriptor.h):
// the view crosses as `vicious_gpu_descriptor_view` (the layout of `View`),
// the heaps as their heads, which the draw state reads with no call.
#pragma once

#include <windows.h>

#include <d3d12.h>
#include <emmintrin.h>
#include <intrin.h>

#include <array>
#include <atomic>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <span>
#include <vector>

#include "bridge/gpudescriptor.h"
#include "gpu/common.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::descriptor {

class HostHeap;

// ---- the view a record names ----

// A shader view or sampler as the title described it (descriptions in the
// host's layout, kept as words), for the host to build its own from. The
// kinds in their order (the order views compare in).
enum class ViewKind : uint32_t {
    None = 0,
    // Constant buffer: GPU address (`a`) and size (`b`).
    Constant = 1,
    // Shader resource: resource (`a`), description (`words[0..10]` when
    // `flags & 1`; none: the resource's own).
    Shader = 2,
    // Unordered access: resource (`a`), counter resource (`b`), description
    // (as a shader view's).
    Unordered = 3,
    // `words[0..13]`.
    Sampler = 4,
    // The console's own sampler description: flags, filters per axis,
    // addressing, LOD and anisotropy settings, border color, then
    // console-only tuning words (`words[0..27]`).
    ConsoleSampler = 5,
    // A view of memory without a resource object: whether it is unordered
    // access (`flags & 1`), the resource description (`words[0..14]`), then
    // the view's (`words[14..30]`: the plain one followed by the memory
    // address and console fields).
    Placed = 6,
};

// Every word the kind does not use is zero, so views compare and hash by
// their bytes. The layout is `vicious_gpu_descriptor_view`'s.
struct View {
    ViewKind kind = ViewKind::None;
    uint32_t flags = 0;
    uint64_t a = 0;
    uint64_t b = 0;
    std::array<uint32_t, 30> words{};

    static View constant(uint64_t address, uint32_t size) {
        View v;
        v.kind = ViewKind::Constant;
        v.a = address;
        v.b = size;
        return v;
    }
    // `desc`: ten words or null.
    static View shader(size_t resource, const uint32_t* desc) {
        View v;
        v.kind = ViewKind::Shader;
        v.a = resource;
        if (desc) {
            v.flags = 1;
            std::memcpy(v.words.data(), desc, 40);
        }
        return v;
    }
    static View unordered(size_t resource, size_t counter, const uint32_t* desc) {
        View v;
        v.kind = ViewKind::Unordered;
        v.a = resource;
        v.b = counter;
        if (desc) {
            v.flags = 1;
            std::memcpy(v.words.data(), desc, 40);
        }
        return v;
    }
    static View sampler(const uint32_t* w13) {
        View v;
        v.kind = ViewKind::Sampler;
        std::memcpy(v.words.data(), w13, 13 * 4);
        return v;
    }
    static View console_sampler(const uint32_t* w27) {
        View v;
        v.kind = ViewKind::ConsoleSampler;
        std::memcpy(v.words.data(), w27, 27 * 4);
        return v;
    }
    static View placed(bool unordered_access, const uint32_t* resource14, const uint32_t* desc16) {
        View v;
        v.kind = ViewKind::Placed;
        v.flags = unordered_access ? 1 : 0;
        std::memcpy(v.words.data(), resource14, 14 * 4);
        std::memcpy(v.words.data() + 14, desc16, 16 * 4);
        return v;
    }

    bool none() const { return kind == ViewKind::None; }
    // Shader and unordered views: whether the title gave a description.
    bool has_desc() const { return (flags & 1) != 0; }
    const uint32_t* desc() const { return has_desc() ? words.data() : nullptr; }
    bool placed_unordered() const { return (flags & 1) != 0; }
    const uint32_t* placed_resource() const { return words.data(); }
    const uint32_t* placed_desc() const { return words.data() + 14; }
    uint64_t placed_address() const { return uint64_t(words[24]) | uint64_t(words[25]) << 32; }
    uint32_t constant_size() const { return uint32_t(b); }

    // Whether the view reads buffer memory (constant buffers, buffer views
    // of resources or of memory): such views get host slots only for
    // draws. So does an unordered-access view of a texture the title
    // placed, which gets no host view on any path (`host_make`).
    bool is_buffer() const;
    // The resource objects the view names.
    std::array<size_t, 2> resources() const {
        switch (kind) {
            case ViewKind::Shader:
                return {size_t(a), 0};
            case ViewKind::Unordered:
                return {size_t(a), size_t(b)};
            default:
                return {0, 0};
        }
    }
    // The texture object the view is of, if that texture has no host copy
    // yet (`resource_host_waits`): a slot written with such a view is left
    // null until the texture is first used.
    std::optional<size_t> waiting_texture() const;

    bool operator==(const View& o) const { return std::memcmp(this, &o, sizeof(View)) == 0; }
    // As the views' order: by kind, then by their fields in order (a view
    // without a description before one with).
    std::strong_ordering operator<=>(const View& o) const {
        if (auto c = kind <=> o.kind; c != 0) return c;
        if (auto c = a <=> o.a; c != 0) return c;
        if (auto c = b <=> o.b; c != 0) return c;
        if (auto c = flags <=> o.flags; c != 0) return c;
        for (size_t i = 0; i < words.size(); ++i)
            if (auto c = words[i] <=> o.words[i]; c != 0) return c;
        return std::strong_ordering::equal;
    }
};
static_assert(sizeof(View) == sizeof(vicious_gpu_descriptor_view));
static_assert(offsetof(View, a) == offsetof(vicious_gpu_descriptor_view, a));
static_assert(offsetof(View, words) == offsetof(vicious_gpu_descriptor_view, words));

struct ViewHash {
    size_t operator()(const View& v) const {
        uint64_t parts[sizeof(View) / 8];
        std::memcpy(parts, &v, sizeof(View));
        uint64_t h = 0;
        for (uint64_t p : parts) {
            h = (h ^ p) * 0x9E3779B97F4A7C15ull;
            h ^= h >> 29;
        }
        return size_t(h);
    }
};

inline const View& view_of(const vicious_gpu_descriptor_view& v) { return reinterpret_cast<const View&>(v); }
inline const vicious_gpu_descriptor_view& c_view(const View& v) {
    return reinterpret_cast<const vicious_gpu_descriptor_view&>(v);
}

// The view as the texture events take it (bridge/gpuviews.h): a shader,
// unordered or placed view with its words; any other as `other`.
vicious_gpu_view_words view_words_of(const View& v);
// The view as the log lines print one (`View { ... }`).
std::string view_debug(const View& v);
std::string view_option_debug(const std::optional<View>& v);
// Ten words as the log lines print an array.
std::string words_debug(const uint32_t* w, size_t n);

// The title address of the top level a structure view (a shader view of
// dimension 11, `D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE`)
// names: description words 4 and 5.
std::optional<uint64_t> descriptor_structure_address(const View& view);

// ---- records ----

constexpr uint32_t VIEW_TAG = uint32_t('v') | uint32_t('V') << 8 | uint32_t('I') << 16 | uint32_t('E') << 24;
constexpr uint32_t RTV_TAG = uint32_t('v') | uint32_t('R') << 8 | uint32_t('T') << 16 | uint32_t('V') << 24;
constexpr uint32_t DSV_TAG = uint32_t('v') | uint32_t('D') << 8 | uint32_t('S') << 16 | uint32_t('V') << 24;

// A record is the tag and two words, `i` and `generation` (the host keeps
// them as one 64-bit key per slot). The top two bits of `generation` say
// what the other 62 bits are: 0, entry `i` of the table at that
// generation; CONSTANT, a constant buffer view, whole; PLACED, a view of
// placed memory: its address and the number of its shape; MIP, a view of a
// mip handle: the handle's generation and index (MIP_RECORD_BITS, in the
// place of the address) and the number of its shape.
constexpr uint32_t KIND_SHIFT = 30;
// Table generations stay below the kind bits (and above 0).
constexpr uint32_t GENERATIONS = (1u << KIND_SHIFT) - 1;
constexpr uint32_t RECORD_CONSTANT = 1;
constexpr uint32_t RECORD_PLACED = 2;
constexpr uint32_t RECORD_MIP = 3;
// Bits of a constant buffer view's address in its record: any address a
// program can have. The 15 bits above them are its size.
constexpr uint32_t CONSTANT_ADDRESS_BITS = 47;
// Bits of a placed view's address in its record: placed memory is title
// memory, which lies below 1 TiB. The 22 bits above them number its shape.
constexpr uint32_t PLACED_ADDRESS_BITS = 40;
constexpr size_t SHAPES = size_t(1) << (62 - PLACED_ADDRESS_BITS);
constexpr size_t SHAPE_PAGE = 1 << 10;

// A mip handle (`mips`): the bit every handle has set and no address
// has, and the bits of a handle a view's record carries (its index, 24 bits,
// and generation, 16, above them).
constexpr uint64_t MIP_HANDLE = uint64_t(1) << 62;
constexpr uint32_t MIP_INDEX_BITS = 24;
constexpr uint32_t MIP_RECORD_BITS = 40;
static_assert(MIP_RECORD_BITS == PLACED_ADDRESS_BITS);
inline bool mip_is_handle(uint64_t value) { return (value & MIP_HANDLE) != 0; }
inline uint64_t mip_to_record(uint64_t value) {
    constexpr uint64_t mask = (uint64_t(1) << MIP_RECORD_BITS) - 1;
    bool shaped = mip_is_handle(value) && (value & ~(MIP_HANDLE | mask)) == 0;
    return shaped ? value & mask : value & ((uint64_t(1) << MIP_INDEX_BITS) - 1);
}
inline uint64_t mip_from_record(uint64_t bits) {
    return MIP_HANDLE | (bits & ((uint64_t(1) << MIP_RECORD_BITS) - 1));
}

// A view's record as `write_words` wrote it into its 32-byte slot: the
// words `i` and `generation`, and the five after them. Those carry the
// staging slot of the host view of a view of per-frame memory, made when
// the title made the view, or the address and length of the bytes of the
// fed heap such a view reads (no host view made), or the entry of a shader
// view of a placed texture or a mip handle (`stage_carry`), for a bind to
// name without a lookup; zero for any other view. The title's table fill
// copies a slot's 32 bytes whole (`descriptor_table_fill`) and its device
// calls copy slots whole (`descriptor_copy_simple`); bytes 12 to 32 are the
// layer's alone.
struct Record {
    uint32_t i = 0;
    uint32_t generation = 0;
    std::array<uint32_t, 5> carried{};
};

// What our render target views hold: the resource and the view
// description, turned into a host view when a command uses them.
struct RtvRecord {
    uint32_t tag = 0;
    uint32_t described = 0;
    const void* resource = nullptr;
    std::array<uint32_t, 6> desc{};

    // The view description in the host's type (the same layout).
    std::optional<D3D12_RENDER_TARGET_VIEW_DESC> target_desc() const;
    // The depth view description in the host's type (the same layout).
    std::optional<D3D12_DEPTH_STENCIL_VIEW_DESC> depth_desc() const;
};
static_assert(sizeof(RtvRecord) <= 112);

// ---- the stripes over record writes ----

// A slot's record is read by threads other than the one that writes it:
// the title writes records on its threads (view creation, descriptor
// copies) while recording threads make host slots from them at binds and
// the submitting thread at its drain (`read_record`). A record is several
// words, and a read that met a write half done would take the index of one
// record with the generation of another: a lookup that misses, or names
// another view.
//
// So every write of a record the layer makes is counted in a stripe of
// record addresses (`Writing`): the low bits of the stripe's word count the
// writes under way, the bits above (STRIPE_DONE) the writes done. A reader
// reads the stripe's word, the record, and the word again, and keeps what
// it read only if no write was under way and none finished meanwhile; else
// it reads again. The reader pays two loads and takes no lock; writers in a
// stripe count with no lock either, and the stripes are a line of memory
// each, so writers of slots apart do not share one (slots in a row lie in
// stripes in a row).
//
// The title's own stores into records are not counted: the pool's push of
// a freed slot (`slotfree`) stores one word, the free list's link, over the
// tag, and the transient tables' fill (`descriptor_table_fill`) copies each
// record as one 32-byte store. A reader reads a record's first 16 bytes,
// which hold the tag, index and generation, as one aligned 16-byte load
// (`read_words`), which the processors with AVX the title needs carry out
// whole; against those stores it reads the record before or after, never a
// mix. The stripes are the C side's `vicious_gpu_descriptor_stripes`: the
// draw state's reads of a record follow the same rule with no call.
constexpr size_t STRIPES = VICIOUS_GPU_DESCRIPTOR_STRIPES;
constexpr size_t STRIPE_BYTES = VICIOUS_GPU_DESCRIPTOR_STRIPE_BYTES;
// A stripe's word: the writes under way below this, the writes done in
// units of it.
constexpr uint64_t STRIPE_DONE = uint64_t(1) << 16;

inline std::atomic_ref<uint64_t> stripe_of(uint64_t handle) {
    return std::atomic_ref<uint64_t>(
        *reinterpret_cast<uint64_t*>(vicious_gpu_descriptor_stripes + ((handle >> 5) % STRIPES) * STRIPE_BYTES));
}

// A write of the record at a handle under way: the layer is about to write
// the record at `handle` (its stores follow, and end when the guard goes):
// readers of the stripe read again until it is done. Holds no lock; nothing
// is to be waited for while a guard is held.
class Writing {
public:
    explicit Writing(uint64_t handle) : handle_(handle) {
        stripe_of(handle_).fetch_add(1, std::memory_order_relaxed);
        // The count is seen before any of the record's words.
        std::atomic_thread_fence(std::memory_order_release);
    }
    ~Writing() {
        // The record's words are stored before the write counts done.
        stripe_of(handle_).fetch_add(STRIPE_DONE - 1, std::memory_order_release);
    }
    Writing(const Writing&) = delete;
    Writing& operator=(const Writing&) = delete;

private:
    uint64_t handle_;
};

#ifdef VICIOUS_DIAGNOSTICS
// Per frame: record reads that read again for a write of the layer's under
// way in their stripe (`read_record`); records of texture events written
// (`event_record`), and of them those that waited for a making of their
// slot; ends of a linger refused at the null because the slot was held,
// shown or made again since (`HostHeap::unmake_shown`); slots made again
// whatever their record (`descriptor_remake`), and of them those kept on
// what they showed (`HostHeap::remake`).
extern std::atomic<uint64_t> RECORDS[6];
constexpr size_t READS_RETRIED = 0;
constexpr size_t EVENT_WRITES = 1;
constexpr size_t EVENT_WRITES_WAITED = 2;
constexpr size_t LINGER_REFUSED = 3;
constexpr size_t REMADE = 4;
constexpr size_t REMADE_KEPT = 5;
#endif

// The first `N` words at `handle`: at a 16-byte boundary (a slot of the
// title's heaps) by 16-byte loads, each one access.
template <size_t N>
std::array<uint32_t, N> read_words(uint64_t handle) {
    std::array<uint32_t, N> words{};
    if (handle % 16 == 0) {
        for (size_t k = 0; k * 4 < N; ++k) {
            // Inside the slot (16 bytes at least, 32 for a view's whole
            // record), aligned; one aligned load of the 16 bytes (movdqa).
            __m128i four = _mm_load_si128(reinterpret_cast<const __m128i*>(uintptr_t(handle + 16 * k)));
            uint32_t w[4];
            _mm_storeu_si128(reinterpret_cast<__m128i*>(w), four);
            for (size_t j = 0; j < 4 && k * 4 + j < N; ++j) words[k * 4 + j] = w[j];
        }
        return words;
    }
    // The handle is a descriptor slot the title passes back.
    std::memcpy(words.data(), reinterpret_cast<const void*>(uintptr_t(handle)), N * 4);
    return words;
}

// The first `N` words of the record at `handle` (3: tag, index,
// generation; 8: a view's whole record), never parts of two writes (the
// stripes).
template <size_t N>
std::array<uint32_t, N> read_record(uint64_t handle) {
    auto stripe = stripe_of(handle);
#ifdef VICIOUS_DIAGNOSTICS
    bool again = false;
#endif
    for (;;) {
        uint64_t before = stripe.load(std::memory_order_acquire);
        if (before % STRIPE_DONE == 0) {
            auto words = read_words<N>(handle);
            // The words are read before the stripe is read again.
            std::atomic_thread_fence(std::memory_order_acquire);
            if (stripe.load(std::memory_order_relaxed) == before) {
#ifdef VICIOUS_DIAGNOSTICS
                if (again) RECORDS[READS_RETRIED].fetch_add(1, std::memory_order_relaxed);
#endif
                return words;
            }
        }
#ifdef VICIOUS_DIAGNOSTICS
        again = true;
#endif
        _mm_pause();
    }
}

// ---- the title's heaps ----

constexpr uint32_t VIEWS_KIND = 0;
constexpr uint32_t SAMPLERS_KIND = 1;
constexpr uint32_t SHADER_VISIBLE = 1;

struct HeapDesc {
    uint32_t kind = 0;
    uint32_t count = 0;
    uint32_t flags = 0;
    uint32_t nodes = 0;
};

// Bytes per descriptor, by heap type (views, samplers, render targets,
// depth).
inline std::optional<uint32_t> increment(uint32_t kind) {
    constexpr uint32_t steps[4] = {32, 16, 128, 128};
    if (kind >= 4) return std::nullopt;
    return steps[kind];
}

// A title heap's head: what the draw state reads with no call: the object header, the description, the first descriptor, the
// host heap once made and the step.
struct HeapHead {
    Object object;
    HeapDesc desc;
    // The first descriptor: in `memory`, or in the title's own memory.
    uint64_t start = 0;
    // Shader-visible view and sampler heaps get a host heap with the same
    // descriptor order when a draw first uses them (decision 0007, step 3);
    // slots written before wait in `pending`. Published once made
    // (`host_state` 1), or none (2); 0 not asked yet.
    std::atomic<HostHeap*> host_heap{nullptr};
    std::atomic<uint32_t> host_state{0};
    // Bytes per descriptor (0: a kind with none).
    uint32_t step = 0;
};
static_assert(offsetof(HeapHead, desc) == offsetof(vicious_gpu_descriptor_heap_head, kind));
static_assert(offsetof(HeapHead, start) == offsetof(vicious_gpu_descriptor_heap_head, start));
static_assert(offsetof(HeapHead, host_heap) == offsetof(vicious_gpu_descriptor_heap_head, host));
static_assert(offsetof(HeapHead, host_state) == offsetof(vicious_gpu_descriptor_heap_head, host_state));
static_assert(offsetof(HeapHead, step) == offsetof(vicious_gpu_descriptor_heap_head, step));
static_assert(sizeof(HeapHead) == sizeof(vicious_gpu_descriptor_heap_head));

// A title heap: its head, its memory and the writes that wait for its host
// heap.
struct Heap : HeapHead {
    std::unique_ptr<resource::Memory> memory;
    std::mutex pending_lock;
    std::vector<uint32_t> pending;

    ~Heap();
    // Whether this is a sampler heap.
    bool samplers() const { return desc.kind == SAMPLERS_KIND; }
    // The host heap, made on first use from what the title wrote so far.
    // Made late because a host view heap the size of the title's costs over
    // 100 MB of commit, which its boot needs for its page pool.
    HostHeap* host();
    // The host heap if it is made (no making).
    HostHeap* made_host() const {
        return host_state.load(std::memory_order_acquire) == 1 ? host_heap.load(std::memory_order_relaxed) : nullptr;
    }
    // The handle of descriptor `index` of this heap.
    std::optional<uint64_t> handle(uint32_t index) const {
        if (step == 0 || index >= desc.count) return std::nullopt;
        return start + uint64_t(index) * step;
    }
    // The descriptor index of `handle` in this heap, if it lies in it.
    std::optional<uint32_t> index(uint64_t handle) const {
        if (step == 0 || handle < start) return std::nullopt;
        uint64_t i = (handle - start) / step;
        if (i >= desc.count) return std::nullopt;
        return uint32_t(i);
    }
    // The handle past this heap's last descriptor (its start for a kind
    // with no step, where `index` finds none). A handle at or past the start
    // lies in the heap exactly when it is below this: for integers,
    // floor((handle - start) / step) < count is handle - start < step *
    // count. A run of handles from one that lies in the heap is so tested
    // with no division.
    uint64_t end() const { return start + uint64_t(step) * desc.count; }
};
inline Heap& descriptor_heap(const void* self) { return *static_cast<Heap*>(const_cast<void*>(self)); }

// ---- descriptor.cpp ----

// Who makes a title slot's host slot (`HostHeap::mirror_by`).
enum class By : uint32_t {
    // The title's write of the slot's record (a device call that makes or
    // copies a view), on the thread that writes.
    Write = 0,
    // A draw that reads the slot through a table, or a pass for one.
    Draw = 1,
    // A submission's drain, after the fills it sends ahead of its lists
    // (`descriptor_mirror_now`).
    Drain = 2,
};

// The shader-visible heap holding `handle`, and the descriptor's index.
std::optional<std::pair<Heap*, uint32_t>> descriptor_shader_slot(uint64_t handle);
void descriptor_mirror_now(uint64_t handle);
void descriptor_view_slot_freeing(uint64_t handle);
void descriptor_view_slot_freed(uint64_t handle);
void descriptor_view_slot_returning(uint64_t handle);
void descriptor_remake(uint64_t handle, By by);
std::optional<uint64_t> descriptor_structure_view_at(uint64_t handle);
bool descriptor_unmake_shown(uint64_t handle, ID3D12Resource* texture);
void descriptor_release_dynamic(size_t heap, uint32_t first, uint32_t n);
// VICIOUS_ALIAS_LET_GO: the view slots that show a resource placed in one of
// `heaps` (of alias pool layouts the title replaced), and their let-go: how
// many let go of a resource in each heap.
std::vector<std::pair<Heap*, uint32_t>> descriptor_slots_placed_in(std::span<void* const> heaps);
// VICIOUS_RELEASED_SLOTS: the title released a texture whose host copy is
// `texture`; the host slots that still show it are made null a few seconds
// later on a thread of their own.
void descriptor_released(ID3D12Resource* texture);
std::vector<uint64_t> descriptor_remake_placed_in(std::span<const std::pair<Heap*, uint32_t>> slots,
                                                  std::span<void* const> heaps);
// Whether slots wait for the host copy of texture `resource`.
bool descriptor_waits(size_t resource);
void descriptor_stated_late(size_t resource);
void descriptor_texture_made(size_t resource);
void descriptor_make_waiting();
// The slot at `handle` was written with a view of texture `resource`, which
// has no host copy: it waits for one.
void descriptor_wait_for(size_t resource, uint64_t handle);
// The record of a texture event's `view` written at the title slot `handle`.
void descriptor_event_record(uint64_t handle, const View& view);
uint64_t descriptor_ended_count();
std::optional<std::vector<uint32_t>> descriptor_ended_in(uint64_t after, uint64_t upto);
std::optional<uint32_t> descriptor_entry_at(uint64_t handle);
void descriptor_forget(size_t resource);
// The view the record words `i` and `generation` name: the one they hold
// whole, or the view of entry `i` if `generation` is still its own.
std::optional<View> descriptor_view_at(uint32_t i, uint32_t generation);
std::optional<View> descriptor_view(uint64_t handle);
std::optional<uint64_t> descriptor_placed_address(uint32_t i, uint32_t generation);
std::optional<Record> descriptor_staged_record(uint64_t handle);
bool descriptor_is_ring_named(uint32_t i, uint32_t generation);
void descriptor_write_mip_view(uint64_t handle, const View& view);
std::optional<RtvRecord> descriptor_rtv_record(uint64_t handle);
std::optional<RtvRecord> descriptor_dsv_record(uint64_t handle);

#ifdef VICIOUS_DIAGNOSTICS
// What the record at a handle names (`descriptor_named`).
struct Named {
    enum Kind {
        // The handle is no slot of a shader-visible view heap.
        Outside,
        // No record of ours: the record's first word (0 from the title's
        // free of the slot until its pool has it back, `slotfree`).
        None,
        // A record of a view that has ended (its resource was released).
        Ended,
        Shows,
    } kind = Outside;
    uint32_t word = 0;
    View view;
};
Named descriptor_named(uint64_t handle);
std::array<uint64_t, 8> descriptor_views_kept();
void descriptor_shapes_line(double frames);
void descriptor_records_line(double frames);
void descriptor_makings_line();
// What the title's statements made since the start (`descriptor_makings_line`).
extern std::atomic<uint64_t> MAKINGS[5];
constexpr size_t PLACED_AT_WRITE = 0;
constexpr size_t PLACED_AT_WRITE_NULL = 1;
constexpr size_t COPY_AT_WRITE = 2;
constexpr size_t COPY_LEFT_BY_DRAIN = 3;
constexpr size_t COPY_AT_STATEMENT = 4;
#endif

// The device's methods (device.cpp's table).
uint32_t descriptor_increment_size(const void* self, uint32_t kind);
HRESULT descriptor_create_heap(const void* self, const HeapDesc* desc, const uint8_t* iid, const void** out);
void descriptor_create_cbv(const void* self, const uint32_t* desc, uint64_t handle);
void descriptor_create_srv(const void* self, const void* resource, const uint32_t* desc, uint64_t handle);
void descriptor_create_uav(const void* self, const void* resource, const void* counter, const uint32_t* desc,
                           uint64_t handle);
void descriptor_create_rtv(const void* self, const void* resource, const uint32_t* desc, uint64_t handle);
void descriptor_create_dsv(const void* self, const void* resource, const uint32_t* desc, uint64_t handle);
void descriptor_create_sampler(const void* self, const uint32_t* desc, uint64_t handle);
void descriptor_create_sampler_x(const void* self, const uint32_t* desc, uint64_t handle);
void descriptor_create_placed_srv(const void* self, const uint32_t* resource, const uint32_t* desc, uint64_t handle);
void descriptor_create_placed_uav(const void* self, const uint32_t* resource, const uint32_t* desc, uint64_t handle);
void descriptor_copy_simple(const void* self, uint32_t count, uint64_t dst, uint64_t src, uint32_t kind);
void descriptor_copy(const void* self, uint32_t dst_ranges, const uint64_t* dst_starts, const uint32_t* dst_sizes,
                     uint32_t src_ranges, const uint64_t* src_starts, const uint32_t* src_sizes, uint32_t kind);

// ---- the views table (descriptor.cpp; in the header for its test) ----

// A view of placed memory without its address: whether it is unordered
// access, the resource description, and the view's words but the two that
// hold the address (10 and 11).
struct Shape {
    bool unordered = false;
    std::array<uint32_t, 14> resource{};
    std::array<uint32_t, 14> rest{};
    bool operator==(const Shape&) const = default;
};

// Every distinct view in use; a descriptor holds a tag, an index into it
// and the entry's generation, which survive titles copying descriptors as
// bytes. A view of a resource lives as long as the resource: when the
// title releases it, its entries are freed for reuse under a new
// generation, so descriptors (and host slots made from them) naming the old
// one go stale instead of naming whatever is made at the same address next.
//
// Views without a resource object have nothing that releases them, and a
// title copies descriptors as bytes, so nothing says when the last
// descriptor naming an entry is gone: such entries were kept for the run.
// The title writes some 14,000 constant buffer views a frame, each at the
// address its constants have that frame: 2,450,139 entries after four
// minutes of play, 1,047 MB with the index, and 11,000 more every second. So
// the two kinds that carry an address are not entries any more: their
// records name them whole (`constant_words`, `placed_words`), and the table
// holds only what is bounded: views of resource objects (freed with the
// resource), samplers (as many as there are sampler states), and the shapes
// of placed views (their descriptions without the address: as many as the
// title has kinds of textures and sizes of buffers, however often it moves
// them).
struct Views {
    // Each entry's view and generation.
    std::vector<std::pair<View, uint32_t>> list;
    std::unordered_map<View, uint32_t, ViewHash> index;
    // Entries naming each resource.
    std::map<size_t, std::vector<uint32_t>> by_resource;
    std::vector<uint32_t> free;
    // How many shapes of views of placed memory there are.
    size_t shapes = 0;
    // Entries of views that no resource releases (constant buffer views and
    // views of placed memory that did not fit a record), oldest first, with
    // the generation each was made at: past `ownerless_cap` the oldest is
    // freed, so they cannot grow for the whole run.
    std::deque<std::pair<uint32_t, uint32_t>> ownerless;
    // (`VICIOUS_CAP_GUARD`, `bound`) Placed views' entries in the order
    // made, with their generation.
    std::deque<std::pair<uint32_t, uint32_t>> placed_queue;
    size_t placed_live = 0;
    std::vector<uint64_t> used;
    size_t placed_all = 0;
    struct Buried {
        uint32_t i;
        uint32_t generation;
        uint64_t at;
        View view;
    };
    std::deque<Buried> grave;
    uint64_t grave_base = 0;
    std::optional<std::unordered_map<uint64_t, uint64_t>> grave_index;
    std::deque<uint32_t> placed_free;
    std::vector<uint64_t> made;
    size_t placed_kept = 0;
    std::optional<std::unordered_map<uint64_t, View>> pinned;

    // The number of `shape`, a new one if it is not there yet, and whether
    // it is new; none when the shapes are full (`bound_cap`; the view is
    // then a table entry).
    std::optional<std::pair<uint32_t, bool>> shape(const Shape& shape, uint64_t h);
    // The record words of `view` as a table entry: its entry (a new or a
    // freed one if the view is not there yet) and that entry's generation.
    std::array<uint32_t, 2> entry(const View& view);
    // `entry`, keeping at most `cap` entries of views without a resource
    // (0: all).
    std::array<uint32_t, 2> entry_kept(const View& view, size_t cap);
    // `entry_kept` with `make` giving the entry (`entry_made`; the checks
    // give `entry_plain`, the table with no bound).
    template <class Make>
    std::array<uint32_t, 2> entry_kept_by(const View& view, size_t cap, Make&& make) {
        auto r = view.resources();
        bool no_owner =
            r[0] == 0 && r[1] == 0 && (view.kind == ViewKind::Constant || view.kind == ViewKind::Placed);
        bool fresh = no_owner && !index.contains(view);
        auto words = make(view);
        if (fresh) {
            this->ownerless.emplace_back(words[0], words[1]);
            while (cap != 0 && this->ownerless.size() > cap) {
                auto [i, generation] = this->ownerless.front();
                this->ownerless.pop_front();
                free_ownerless(i, generation);
            }
        }
        return words;
    }
    // Frees entry `i` if it still holds the view it had at `generation` (it
    // may have been freed and made again for another view since).
    void free_ownerless(uint32_t i, uint32_t generation) {
        if (i >= list.size()) return;
        auto it = index.find(list[i].first);
        if (list[i].second != generation || it == index.end() || it->second != i) return;
        index.erase(it);
        uint32_t next = (generation + 1) & GENERATIONS;
        list[i].second = next != 0 ? next : 1;
        free.push_back(i);
    }
    // The entry of `view` and its generation: with the bound on
    // (`VICIOUS_CAP_GUARD`) a placed view's entry is the bound's to keep or
    // end; any other is `entry_plain`.
    std::array<uint32_t, 2> entry_made(const View& view);
    // The table's own entry of `view`: its entry if it is there, else a
    // freed one or a new one.
    std::array<uint32_t, 2> entry_plain(const View& view) {
        uint32_t i = 0;
        if (auto it = index.find(view); it != index.end()) {
            i = it->second;
        } else {
            std::optional<uint32_t> freed;
            if (!free.empty()) {
                freed = free.back();
                free.pop_back();
            }
            i = entry_add(view, freed);
        }
        return {i, list[i].second};
    }
    // Puts `view` at the entry `freed` (or a new one) and names it by its
    // resources and in the index; the entry.
    uint32_t entry_add(const View& view, std::optional<uint32_t> freed) {
        uint32_t i = 0;
        if (freed) {
            i = *freed;
            list[i].first = view;
        } else {
            list.emplace_back(view, 1);
            i = uint32_t(list.size() - 1);
        }
        for (size_t r : view.resources())
            if (r != 0) by_resource[r].push_back(i);
        index.emplace(view, i);
        return i;
    }
    void placed_made(uint32_t i);
    void placed_used(uint32_t i, uint32_t guard);
    std::optional<std::pair<View, uint64_t>> grave_view(uint32_t i, uint32_t generation);
    void bury(uint32_t i, uint32_t generation, const View& view, uint64_t now);
    void bound_placed(uint32_t guard);
};

// The views table's figures for the bound's line (`bound_line`): none at
// exit when another thread holds its lock.
struct ViewsFigures {
    uint64_t shapes, list, index, free, placed, queued, list_bytes, placed_all, grave, kept_good, pinned, placed_free;
};
std::optional<ViewsFigures> descriptor_views_figures(bool exit);

// ---- setnames.cpp: `VICIOUS_VIEW_SHAPES` ----

enum class NamesMode : uint32_t { Off, Report, Verify, On };
const char* names_mode_debug(NamesMode m);
NamesMode setnames_mode();
// The shape number reserved for records named by the ring.
constexpr uint32_t FRAMED_SHAPE = uint32_t(SHAPES - 1);
constexpr uint64_t SETNAMES_AGE = 300;
std::optional<uint64_t> setnames_name(const View& view, uint64_t old);
std::optional<View> setnames_view(uint64_t name);
size_t setnames_limit();
uint64_t setnames_given();
bool setnames_recurring(uint64_t h);
bool setnames_shadow_only(uint32_t n);
void setnames_set_shadow_only(uint32_t n, bool on);
void setnames_map(uint64_t old, uint64_t name);
void setnames_check(uint64_t old, const std::function<std::optional<View>()>& current);

// ---- bound.cpp: `VICIOUS_HEAP_BOUND`, `VICIOUS_CAP_GUARD`, `VICIOUS_SHAPE_CAP` ----

// The view table's entries of placed views kept before the bound ends the
// idle ones (about 112 MB of entries and index).
constexpr size_t BOUND = size_t(1) << 19;
// Frames an entry of a placed view must be unused before the bound may end
// it (10 s at 30 frames a second; a view of per-frame memory is dead after
// one frame).
constexpr uint64_t BOUND_AGE = 300;
// Views of entries the bound ended kept for the records that still name
// them (`Views::grave`, `1`), by the records' words: each kept GRAVE_FRAMES
// frames after its end, at least GRAVE_MIN of them (~37 MB) and at most this
// many (~290 MB, only at an end rate far past the route's). `verify` judges
// whether one would be there by this count.
constexpr size_t GRAVE = size_t(1) << 21;
constexpr size_t GRAVE_MIN = size_t(1) << 18;
// Two minutes at 30 frames a second.
constexpr uint64_t GRAVE_FRAMES = 3600;
// An entry of a placed view used more than this many frames after the frame
// it was made in is no view of one frame's memory: the bound keeps it for
// good (`Views::bound_placed`).
constexpr uint64_t SPAN = 4;

// The guard's switch: off, verify, on.
constexpr uint32_t GUARD_OFF = 0, GUARD_VERIFY = 1, GUARD_ON = 2;
const char* guard_debug(uint32_t g);

enum class Ages : uint32_t { Lost = 0, GraveHit = 1 };

// What is counted (bound.cpp says what each holds).
enum class BoundCount : uint32_t {
    CarryFramed,
    CarryBytes,
    CarryPieces,
    CarryNamed,
    CarryLost,
    CarryNone,
    NewFramed,
    NewBytes,
    NewPieces,
    NewNamed,
    NewLost,
    NewNone,
    GuardFramed,
    GuardBytes,
    GuardBytesWould,
    TakeCarried,
    TakeTable,
    TakeEntry,
    TakeFallback,
    MadeTable,
    MadeTablePlaced,
    MadeEntry,
    MadeFallback,
    TakeDirect,
    TakeRefused,
    TakeGone,
    TakeOther,
    TakeTablePlaced,
    TicksAll,
    TicksMade,
    TicksMadePlaced,
    GuardServed,
    GuardChecked,
    Differ0,
    Differ1,
    Differ2,
    Differ3,
    Differ4,
    Differ5,
    Differ6,
    Differ7,
    Differ8,
    DifferNone,
    BoundEnded,
    BoundKept,
    GuardDiffer,
    BoundUsed,
    BoundRead,
    BoundRecovered,
    BoundWouldRecover,
    GraveLeft,
    BoundLongLived,
    GravePinned,
    WouldShape,
    NameMade,
    NameWould,
    NamePromoted,
    NameRingFull,
    NameRingGrown,
    NameChecked,
    NameDiffer,
    NameGoneVerify,
    NameGone,
    End,
};

// What a record's carry was, at the title's write.
enum class Carry : uint32_t { Framed, Bytes, Pieces, Named, Lost, None };

void bound_age(Ages which, uint64_t frames);
uint64_t bound_since_end(uint32_t i);
void bound_mark(uint32_t i, uint32_t generation);
void bound_touch(uint32_t i);
uint64_t bound_last_bind(uint32_t i);
std::pair<uint32_t, bool> bound_marked(uint32_t i);
bool bound_counting();
uint32_t bound_guard();
size_t bound_cap();
void bound_add(BoundCount c);
void bound_add_n(BoundCount c, uint64_t n);
void bound_add_now(BoundCount c);
inline uint64_t bound_ticks() { return __rdtsc(); }
void bound_new_shape(const Shape& shape, uint64_t address);
void bound_would_shape(const Shape& shape, uint64_t h, uint64_t address);
void bound_carried(Carry c);
void bound_shapes_reached(size_t shapes);
void bound_tick();

// ---- tablefill.cpp ----

// What describes a table bound by address.
struct Described {
    enum Kind : uint32_t {
        // Nothing: not the table of the thread's last fill, not a
        // persistent table.
        None = 0,
        // The table of a fill, with the layout the fill was given (title
        // data, `rage_desc_table_layout`): `value`.
        Transient = 1,
        // Persistent table `value` of the title's array.
        Persistent = 2,
    } kind = None;
    uint64_t value = 0;
    bool operator==(const Described&) const = default;
};

// An entry's class in a layout: its run of words (shader resource views,
// unordered access views, constant buffer views), in the order the title
// lays them out. An entry of `tablefill_entries` is its index in the table
// with the class at TABLE_CLASS_SHIFT.
constexpr uint32_t TABLE_SRV = 0;
constexpr uint32_t TABLE_UAV = 1;
constexpr uint32_t TABLE_CBV = 2;
constexpr uint32_t TABLE_CLASS_SHIFT = 16;
// The entry's index in the table.
constexpr uint32_t TABLE_INDEX = 0xFFFF;

// What is counted of tables' lists, since the start (tablefill.cpp).
enum class FillCount : size_t {
    Fills,
    BuiltTransient,
    BuiltPersistent,
    Entries,
    Bytes,
    ByteViews,
    ByteViewsEvery,
    Found,
    Skipped,
    Worked,
    WorkedEntries,
    Retaken,
    Emptied,
    Opened,
    Copied,
    Carries,
    Carried,
    CarriesInPlace,
#ifdef VICIOUS_DIAGNOSTICS
    CarryCompared,
    CarryDifferent,
    CarrySetEnded,
#endif
    RootTables,
    RootTablesSame,
    RootViews,
    RootViewsSame,
    RootConstants,
    RootConstantsSame,
    Dropped,
    OddLayouts,
};
constexpr size_t FILL_COUNTS = size_t(FillCount::OddLayouts) + 1;
#ifdef VICIOUS_DIAGNOSTICS
static_assert(FILL_COUNTS == 29);
#else
static_assert(FILL_COUNTS == 26);
#endif

void tablefill_filled(uint64_t table, uint64_t layout);
std::optional<uint64_t> tablefill_noted(uint64_t table);
Described tablefill_unfilled(uint64_t table);
std::optional<uint32_t> tablefill_entries(Described described, std::vector<uint32_t>& out);
void tablefill_persistent_tables(size_t array, size_t count, size_t made, size_t layout_at, size_t table_at);
uint64_t tablefill_writes(uint32_t i);
void tablefill_written(uint64_t dst, uint64_t len);
void tablefill_add(FillCount n, uint64_t by);
void tablefill_add_many(const uint64_t* counts, size_t n);
#ifdef VICIOUS_DIAGNOSTICS
void tablefill_line(double frames);
#endif
void tablefill_report(double frames);

// ---- tableslots.cpp (diagnostics builds) ----

constexpr size_t TABLESLOTS_BIND = 0;
constexpr size_t TABLESLOTS_HIT = 1;
#ifdef VICIOUS_DIAGNOSTICS
void tableslots_table(size_t place, size_t material, size_t table, uint64_t base, const uint32_t* slots, size_t n);
void tableslots_line(double frames);
#endif

// ---- slotfree.cpp ----

#ifdef VICIOUS_DIAGNOSTICS
bool slotfree_waits(uint64_t slot);
#endif
void slotfree_placed(size_t push);
void slotfree_defer(uint64_t slot);
void slotfree_send();
std::optional<std::string> slotfree_nulled(uint64_t handle, bool buffer, const std::function<std::string()>& what,
                                           const std::function<std::string()>& how);
void slotfree_frame_reset();
void slotfree_line(double frames);

}  // namespace vicious::gpu::descriptor
