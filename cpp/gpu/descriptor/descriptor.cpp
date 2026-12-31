// Descriptor heaps, the title's view records and the table of the views
// they name (descriptor.h says how the parts fit).
#include <algorithm>
#include <bit>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <unordered_set>

#include <windows.h>

#include "bridge/gpudescriptor.h"
#include "bridge/gpumips.h"
#include "bridge/gpumem.h"
#include "core/looks.h"
#include "gpu/descriptor/descriptor.h"
#include "gpu/descriptor/host.h"
#include "gpu/descriptor/stage.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/texevents.h"
#include "gpu/share.h"

extern "C" {
// The stripes over the layer's record writes (descriptor.h), one line of
// memory each: the draw state reads a record by them with no call.
alignas(128) uint8_t vicious_gpu_descriptor_stripes[VICIOUS_GPU_DESCRIPTOR_STRIPES *
                                                     VICIOUS_GPU_DESCRIPTOR_STRIPE_BYTES] = {};
// How many table entries releases have ended so far (`descriptor_ended_count`).
alignas(8) uint64_t vicious_gpu_descriptor_ended = 0;
}

namespace vicious::gpu::descriptor {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::descriptor";

// The object kind of a descriptor heap (the layer's object module numbers
// them).
constexpr size_t DESCRIPTOR_HEAP_KIND = 11;

constexpr Iid HEAP_IIDS[4] = {
    guid(0x8efb471d, 0x616c, 0x4f49, {0x90, 0xf7, 0x12, 0x7b, 0xb7, 0x63, 0xfa, 0x51}),
    PAGEABLE_IIDS[0],
    PAGEABLE_IIDS[1],
    PAGEABLE_IIDS[2],
};

// Newer titles (the title) pass the description followed by memory of
// their own for the descriptors: an address and its size in bytes, or a
// null address to have the heap allocate (inferred from the title's call
// sites; older titles pass the plain description).
struct Placement {
    uint64_t address;
    uint64_t size;
};

std::atomic_ref<uint64_t> ended_count_ref() { return std::atomic_ref<uint64_t>(vicious_gpu_descriptor_ended); }

// ---- the shader-visible heaps ----

struct ShaderHeap {
    uint64_t start;
    uint64_t end;
    Heap* heap;
};

// Shader-visible heaps by address range, for mirroring descriptor writes:
// start, end, heap. Changed when a heap is made or dropped, and held by
// `descriptor_release_dynamic` over its use of one.
std::shared_mutex g_shader_heaps_lock;
std::vector<ShaderHeap> g_shader_heaps;

// The list as of its last change, for `descriptor_shader_slot`: every
// recording thread asks at every descriptor the title writes, and a lock's
// count, even one only read, is a line of memory they pass between them. A
// list is published whole and stays for the run (a reader may be in it):
// one for each heap made or dropped, a few a run. A reader in an older list
// may find a heap dropped since, where the lock had the drop wait for it:
// only for a descriptor the title writes into a heap it is releasing, whose
// callers used the heap past the lock as well.
std::atomic<const std::vector<ShaderHeap>*> g_shader_heaps_read{nullptr};

// Changes the list by `f` and publishes it.
template <typename F>
void shader_heaps_change(F&& f) {
    std::unique_lock g(g_shader_heaps_lock);
    f(g_shader_heaps);
    auto* read = new std::vector<ShaderHeap>(g_shader_heaps);
    g_shader_heaps_read.store(read, std::memory_order_release);
}

// Makes the host descriptor for what the title wrote at `handle`, if it is
// in a shader-visible heap.
void mirror(uint64_t handle, By by) {
    auto slot = descriptor_shader_slot(handle);
    if (!slot) return;
    auto [heap, index] = *slot;
    // The host heap is there (it is published once, after the writes that
    // waited were replayed, `Heap::host`): nothing waits, and the lock over
    // the waiting writes is not taken.
    uint32_t state = heap->host_state.load(std::memory_order_acquire);
    if (state != 0) {
        if (state == 1) heap->host_heap.load(std::memory_order_relaxed)->mirror_by(index, handle, by);
        return;
    }
    std::unique_lock pending(heap->pending_lock);
    state = heap->host_state.load(std::memory_order_acquire);
    if (state == 0) {
        heap->wait_with(index);
        return;
    }
    pending.unlock();
    if (state == 1) heap->host_heap.load(std::memory_order_relaxed)->mirror_by(index, handle, by);
}

// ---- the views table ----

// How many table entries of views without a resource are kept
// (`Views::ownerless`). Kept for the run they grow by some 15,000 a second
// once the placed-view shapes are full (8.7 GB of table after 45 minutes,
// and the index besides); a descriptor names the view it was written with
// for a frame or a few, so the oldest of a million are long out of use.
constexpr size_t OWNERLESS_MOST = size_t(1) << 20;

// (Shared by the threads that only read a record's view: every slot made and
// every table read asks for one.)
std::shared_mutex g_views_lock;
Views g_views;

// The shapes by number, in pages made as the numbers reach them. A shape is
// written once, under the views' lock, before any record names its number,
// and stays: a record's shape is read with no lock (`shape_at`).
struct ShapeSlot {
    Shape shape;
    std::atomic<uint8_t> set{0};
};
std::atomic<ShapeSlot*> g_shape_pages[SHAPES / SHAPE_PAGE];

// The shape numbered `n`.
const Shape* shape_at(size_t n) {
    if (n / SHAPE_PAGE >= SHAPES / SHAPE_PAGE) return nullptr;
    ShapeSlot* page = g_shape_pages[n / SHAPE_PAGE].load(std::memory_order_acquire);
    if (!page) return nullptr;
    ShapeSlot& s = page[n % SHAPE_PAGE];
    return s.set.load(std::memory_order_acquire) ? &s.shape : nullptr;
}

// The shapes' numbers by their words' hash (`shape_hash`), read with no
// lock: at the place a hash begins and the places after it, a shape's
// number and one; 0 ends the search. A place is stored once, under the
// views' lock, after its shape is in its page. Twice as many places as
// shapes, so a search ends. (The shapes are as many as the title has sizes
// of buffers bound by address, hundreds of thousands in a session, and a
// thread's own list holds few of them: what it does not hold is found here,
// without the lock every recording thread would wait for.)
constexpr size_t SHAPE_PLACES = SHAPES * 2;
static_assert((SHAPE_PLACES & (SHAPE_PLACES - 1)) == 0);
std::atomic<uint32_t> g_shape_index[SHAPE_PLACES];

// A shape's hash: its low bits place it in a thread's own list, its high
// bits in the index. Two words in a multiplication, in two chains of seven.
uint64_t shape_hash(const Shape& shape) {
    static_assert(sizeof shape.resource == 56 && sizeof shape.rest == 56);
    uint64_t w[14];
    std::memcpy(w, shape.resource.data(), 56);
    std::memcpy(w + 7, shape.rest.data(), 56);
    uint64_t a = shape.unordered ? 0x243F6A8885A308D3ull : 0x13198A2E03707344ull, b = 0xA4093822299F31D0ull;
    for (size_t k = 0; k < 14; k += 2) {
        a = (a ^ w[k]) * 0x9E3779B97F4A7C15ull;
        b = (b ^ w[k + 1]) * 0xD6E8FEB86659FD93ull;
        a ^= a >> 32;
        b ^= b >> 32;
    }
    const uint64_t h = (a ^ (b << 27 | b >> 37)) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 29);
}

// The number of `shape`, whose hash is `h`, from the index; the place for
// its number if it has none.
std::pair<std::optional<uint32_t>, size_t> shape_indexed(const Shape& shape, uint64_t h) {
    size_t at = size_t(h >> (64 - std::countr_zero(SHAPE_PLACES)));
    for (;;) {
        uint32_t n = g_shape_index[at].load(std::memory_order_acquire);
        if (n == 0) return {std::nullopt, at};
        const Shape* s = shape_at(size_t(n) - 1);
        if (s && *s == shape) return {n - 1, at};
        at = (at + 1) % SHAPE_PLACES;
    }
}

// Places of a thread's own list of shape numbers.
constexpr size_t SHAPE_NUMBERS_KEPT = 1 << 9;

#ifdef VICIOUS_DIAGNOSTICS
// Shapes numbered, by where the number was had: the thread's own list, the
// index, under the views' lock.
std::atomic<uint64_t> g_shapes_numbered[3];
// Views named whole in their records since the start: constant buffer
// views, views of placed memory (for the memory line; the title's recording
// threads name tens of thousands a frame, and a count all of them write is
// a line of memory they pass between them).
std::atomic<uint64_t> g_named_whole[2];
#endif

// The numbers of the shapes the thread named last, each at the place its
// words hash to: a shape's number never changes, so the title's creates of
// placed views mostly find it here, with no lock.
thread_local std::vector<std::optional<std::pair<Shape, uint32_t>>> t_shape_numbers;

std::optional<uint32_t> own_number(const Shape& shape, size_t at) {
    if (at >= t_shape_numbers.size()) return std::nullopt;
    const auto& kept = t_shape_numbers[at];
    if (kept && kept->first == shape) return kept->second;
    return std::nullopt;
}

// `n`, the number of `shape`, into the thread's own list.
uint32_t own_number_put(const Shape& shape, size_t at, uint32_t n) {
    if (t_shape_numbers.empty()) t_shape_numbers.resize(SHAPE_NUMBERS_KEPT);
    t_shape_numbers[at] = std::make_pair(shape, n);
    return n;
}

#ifdef VICIOUS_DIAGNOSTICS
void numbered_by(size_t by) { g_shapes_numbered[by].fetch_add(1, std::memory_order_relaxed); }
#else
void numbered_by(size_t) {}
#endif

// The number of `shape`, whose hash is `h`, if it has one: from the
// thread's own list or the index, with no lock and none numbered.
std::optional<uint32_t> shape_known(const Shape& shape, uint64_t h) {
    const size_t at = size_t(h % SHAPE_NUMBERS_KEPT);
    if (auto known = own_number(shape, at)) {
        numbered_by(0);
        return known;
    }
    if (auto indexed = shape_indexed(shape, h).first) {
        numbered_by(1);
        return own_number_put(shape, at, *indexed);
    }
    return std::nullopt;
}

// The number of `shape`, which has none by `shape_known`: given now, under
// the views' lock; none when the shapes are full.
std::optional<uint32_t> shape_given(const Shape& shape, uint64_t h) {
    numbered_by(2);
    std::optional<uint32_t> n;
    {
        std::lock_guard g(g_views_lock);
        n = g_views.shape(shape, h);
    }
    if (n) own_number_put(shape, size_t(h % SHAPE_NUMBERS_KEPT), *n);
    return n;
}

// The two record words of the 62 bits `payload` of kind `kind`.
std::array<uint32_t, 2> kind_words(uint32_t kind, uint64_t payload) {
    return {uint32_t(payload), kind << KIND_SHIFT | uint32_t(payload >> 32)};
}

// The 62 bits two record words carry beside their kind.
uint64_t payload_of(uint32_t i, uint32_t generation) {
    return uint64_t(generation & GENERATIONS) << 32 | uint64_t(i);
}

// The record words that name the constant buffer view of `size` bytes at
// `address` whole; none if they cannot: an address past 47 bits, or a size
// of 16 KiB or more that is no multiple of 256 or reaches 4 MiB (the size
// has 15 bits: bytes below 16 KiB, else units of 256 bytes). Such a view is
// a table entry.
std::optional<std::array<uint32_t, 2>> constant_words(uint64_t address, uint32_t size) {
    if (address >> CONSTANT_ADDRESS_BITS != 0) return std::nullopt;
    uint64_t code = 0;
    if (size < (1u << 14)) {
        code = size;
    } else if (size % 256 == 0 && (size >> 8) < (1u << 14)) {
        code = uint64_t(1) << 14 | uint64_t(size >> 8);
    } else {
        return std::nullopt;
    }
    return kind_words(RECORD_CONSTANT, code << CONSTANT_ADDRESS_BITS | address);
}

// The constant buffer view `constant_words` named.
View constant_of(uint32_t i, uint32_t generation) {
    uint64_t payload = payload_of(i, generation);
    uint32_t code = uint32_t(payload >> CONSTANT_ADDRESS_BITS);
    uint32_t size = code >> 14 == 0 ? code : (code & 0x3fff) << 8;
    return View::constant(payload & ((uint64_t(1) << CONSTANT_ADDRESS_BITS) - 1), size);
}

// Zeroes struct padding and unused union tail words in a placed view
// description so uninitialized stack bytes from the title do not create
// distinct shapes for identical views.
std::array<uint32_t, 16> normalize_placed_desc(bool unordered, const uint32_t* desc) {
    std::array<uint32_t, 16> out{};
    size_t used = 10;
    if (unordered) {
        switch (desc[1]) {
            case 1: used = 9; break;  // Buffer (words 0..9; word 9 is tail padding)
            case 2: used = 3; break;  // Texture1D
            case 3: used = 5; break;  // Texture1DArray
            case 4: used = 4; break;  // Texture2D
            case 5: used = 6; break;  // Texture2DArray
            case 8: used = 5; break;  // Texture3D
            default: used = 10; break;  // Unknown dimension: keep all 10 view words
        }
    } else {
        switch (desc[1]) {
            case 1: used = 9; break;   // Buffer (word 3 padding, words 4..9 fields, word 9 tail padding)
            case 2: used = 7; break;   // Texture1D
            case 3: used = 9; break;   // Texture1DArray
            case 4: used = 8; break;   // Texture2D
            case 5: used = 10; break;  // Texture2DArray
            case 6: used = 4; break;   // Texture2DMS
            case 7: used = 6; break;   // Texture2DMSArray
            case 8: used = 7; break;   // Texture3D
            case 9: used = 7; break;   // TextureCube
            case 10: used = 9; break;  // TextureCubeArray
            case 11: used = 6; break;  // RaytracingAccelerationStructure
            default: used = 10; break;  // Unknown dimension: keep all 10 view words
        }
    }
    std::copy(desc, desc + used, out.begin());
    // Alignment padding between Shader4ComponentMapping (offset 8) and the
    // 8-byte-aligned union (offset 16).
    if (!unordered) out[3] = 0;
    out[10] = desc[10];
    out[11] = desc[11];
    // Words 12..16 are console-only trailing fields never read by the host
    // layer.
    return out;
}

// A placed view as the title describes it, without the words that say
// nothing.
View placed_view(bool unordered, const uint32_t* resource14, const uint32_t* desc16) {
    return View::placed(unordered, resource::resource_placed_desc_key(resource14).data(),
                        normalize_placed_desc(unordered, desc16).data());
}

// The shape of a placed view (`placed_view`'s).
Shape shape_of(const View& view) {
    Shape shape;
    shape.unordered = view.placed_unordered();
    std::copy_n(view.placed_resource(), 14, shape.resource.begin());
    std::copy_n(view.placed_desc(), 10, shape.rest.begin());
    std::copy_n(view.placed_desc() + 12, 4, shape.rest.begin() + 10);
    return shape;
}

// The record words that name the view of placed memory at `address` with
// shape number `shape`.
std::array<uint32_t, 2> placed_words(uint32_t shape, uint64_t address) {
    return kind_words(RECORD_PLACED, uint64_t(shape) << PLACED_ADDRESS_BITS | address);
}

// The record words that name the view of the mip handle `handle` with shape
// number `shape`: the handle's MIP_RECORD_BITS bits where a placed view has
// its address.
std::array<uint32_t, 2> mip_words(uint32_t shape, uint64_t handle) {
    return kind_words(RECORD_MIP, uint64_t(shape) << PLACED_ADDRESS_BITS | mip_to_record(handle));
}

// Whether the record words `i`, `generation` name a view by the ring
// (`setnames`).
bool ring_named(uint32_t i, uint32_t generation) {
    return generation >> KIND_SHIFT == RECORD_PLACED &&
           uint32_t(payload_of(i, generation) >> PLACED_ADDRESS_BITS) == FRAMED_SHAPE;
}

// The view of placed memory `placed_words` named, or of a mip handle
// `mip_words` named.
std::optional<View> placed_of(uint32_t i, uint32_t generation) {
    uint64_t payload = payload_of(i, generation);
    uint64_t bits = payload & ((uint64_t(1) << PLACED_ADDRESS_BITS) - 1);
    if (ring_named(i, generation)) return setnames_view(bits);
    uint64_t address = generation >> KIND_SHIFT == RECORD_MIP ? mip_from_record(bits) : bits;
    const Shape* s = shape_at(size_t(payload >> PLACED_ADDRESS_BITS));
    if (!s) return std::nullopt;
    uint32_t desc[16] = {};
    std::copy(s->rest.begin(), s->rest.begin() + 10, desc);
    desc[10] = uint32_t(address);
    desc[11] = uint32_t(address >> 32);
    std::copy(s->rest.begin() + 10, s->rest.end(), desc + 12);
    return View::placed(s->unordered, s->resource.data(), desc);
}

// The two words that name `view` in a record: the view itself where its
// kind allows (`Views`), else its table entry.
std::array<uint32_t, 2> words_for(const View& view) {
    if (view.kind == ViewKind::Constant) {
        if (auto words = constant_words(view.a, view.constant_size())) {
#ifdef VICIOUS_DIAGNOSTICS
            g_named_whole[0].fetch_add(1, std::memory_order_relaxed);
#endif
            return *words;
        }
    } else if (view.kind == ViewKind::Placed) {
        const Shape shape = shape_of(view);
        const uint64_t address = view.placed_address();
        const bool mip = mip_is_handle(address);
        if (mip || address >> PLACED_ADDRESS_BITS == 0) {
            const uint64_t h = shape_hash(shape);
            auto n = shape_known(shape, h);
            // A buffer view of per-frame memory whose shape has no number and
            // was not seen in enough earlier frames: named by the ring.
            if (!n && !mip && view.placed_resource()[0] == 1 && stage_per_frame(view) && !setnames_recurring(h)) {
                if (auto name = setnames_name(view)) return placed_words(FRAMED_SHAPE, *name);
            }
            if (!n) n = shape_given(shape, h);
            if (n) {
#ifdef VICIOUS_DIAGNOSTICS
                if (!mip) g_named_whole[1].fetch_add(1, std::memory_order_relaxed);
#endif
                return mip ? mip_words(*n, address) : placed_words(*n, address);
            }
        }
    }
    std::lock_guard g(g_views_lock);
    return g_views.entry(view);
}

// ---- textures that wait for their host copy ----

// Title slots (their handles) written with a view of a texture object that
// had no host copy then, by texture. A title texture gets its host copy on
// first use, and the title writes each texture's views into its view heap
// when it creates the texture: making those host slots would make every
// host copy at once. They are made when the texture is: translated shaders
// index the heap directly, so a slot is not always made again by the draw
// that reads it. A texture the title fills gets its copy for them when it
// has both a statement of the title's and a slot here, whichever comes
// second: at the view's write if the statement stands
// (`HostHeap::mirror_by`), at the statement if slots wait (the texture
// events' feed). With no statement its slots stay null, which read the
// zeros its copy would hold.
std::mutex g_waiting_lock;
std::map<size_t, std::vector<uint64_t>> g_waiting;

// Textures given their host copy since `descriptor_make_waiting` last ran.
std::mutex g_made_late_lock;
std::vector<size_t> g_made_late;

// Textures the title fills and has stated written whose view a slot made
// inside a submission's drain was found to hold, with no host copy
// (`descriptor_stated_late`): the next submission makes their copies.
std::mutex g_stated_late_lock;
std::vector<size_t> g_stated_late;

// ---- the records ----

// Writes the record words of view entry `i` of `generation` at `handle`
// (not 0); in a view's slot (32 bytes) with the five words `carried` after
// them (`Record::carried`).
void write_words(uint64_t handle, uint32_t i, uint32_t generation, const std::array<uint32_t, 5>* carried) {
    Writing writing(handle);
    if (carried) {
        // The handle is a view's descriptor slot, 32 bytes.
        uint32_t w[8] = {VIEW_TAG, i, generation, (*carried)[0], (*carried)[1], (*carried)[2], (*carried)[3],
                         (*carried)[4]};
        std::memcpy(reinterpret_cast<void*>(uintptr_t(handle)), w, sizeof w);
    } else {
        // The handle is a descriptor slot, at least 16 bytes.
        uint32_t w[3] = {VIEW_TAG, i, generation};
        std::memcpy(reinterpret_cast<void*>(uintptr_t(handle)), w, sizeof w);
    }
}

// Counted: a slot that shows a texture is written with a view of nothing, and
// within BLINK_MS with a view of the same texture again. A draw that reads the
// slot in between shows nothing there, on the console too; how often it
// happens and for how long tells whether it can be what blinks. The slots
// last written with nothing over a texture, by their place (0: none).
constexpr uint64_t BLINK_MS = 150;
struct Emptied {
    std::atomic<uint64_t> handle{0}, shown{0}, ms{0};
};
Emptied g_emptied[1024];

// What texture `view` shows: the object, or the placed memory; 0 for none.
uint64_t texture_of(const View& view) {
    if (view.kind == ViewKind::Placed) return view.is_buffer() ? 0 : view.placed_address();
    return view.kind == ViewKind::Shader && !view.is_buffer() ? view.a : 0;
}

void slot_written(uint64_t handle, const View& view) {
    if (view.kind != ViewKind::Shader && view.kind != ViewKind::Placed) return;
    Emptied& e = g_emptied[(handle >> 5) % std::size(g_emptied)];
    if (view.kind == ViewKind::Shader && view.a == 0) {
        const auto shown = descriptor_view(handle);
        const uint64_t texture = shown ? texture_of(*shown) : 0;
        if (texture == 0) return;
        e.handle.store(0, std::memory_order_relaxed);
        e.shown.store(texture, std::memory_order_relaxed);
        e.ms.store(GetTickCount64(), std::memory_order_relaxed);
        e.handle.store(handle, std::memory_order_relaxed);
        return;
    }
    if (e.handle.load(std::memory_order_relaxed) != handle) return;
    const uint64_t shown = e.shown.load(std::memory_order_relaxed);
    const uint64_t ms = GetTickCount64() - e.ms.load(std::memory_order_relaxed);
    e.handle.store(0, std::memory_order_relaxed);
    if (ms > BLINK_MS || texture_of(view) != shown) return;
    static core::Look BLINKS;
    BLINKS.seen(TARGET, "a view of nothing stood between two views of one texture",
                [&] { return std::format(" (for {} ms)", ms); });
}

// Writes `view`'s record at `handle` without making the host slot. False
// for no slot.
bool write_record(uint64_t handle, const View& view) {
    if (handle == 0) return false;
    // A sampler's slot is 16 bytes; a view's 32, whose words past the
    // record carry nothing.
    bool sampler = view.kind == ViewKind::Sampler || view.kind == ViewKind::ConsoleSampler;
    std::array<uint32_t, 5> zero{};
    slot_written(handle, view);
    auto [i, generation] = words_for(view);
    write_words(handle, i, generation, sampler ? nullptr : &zero);
    return true;
}

void record(uint64_t handle, const View& view) {
    if (write_record(handle, view)) mirror(handle, By::Write);
}

// Table entries whose view a release ended (`descriptor_forget`): the last
// ENDED_LOG of them, the one that made the ended count `n` at place
// `n % ENDED_LOG`, and in the ended count how many there were. For what
// keeps, from one frame to the next, what a slot's view reads without a draw
// naming the slot (the draw state's pass over the buffer views shaders pick
// by index): it hears of a release here (after more than ENDED_LOG between
// two asks, that the log does not have them all). A table's entry hears of
// it at once (`stage_forgot`).
constexpr size_t ENDED_LOG = 1 << 15;
std::mutex g_ended_lock;
uint32_t g_ended[ENDED_LOG];
uint64_t g_ended_last = 0;

// A description of `n` words, if the title passes one.
template <size_t N>
std::optional<std::array<uint32_t, N>> words_of(const uint32_t* desc) {
    if (!desc) return std::nullopt;
    std::array<uint32_t, N> w;
    std::memcpy(w.data(), desc, N * 4);
    return w;
}

// The record of `view`, a placed view of a texture of the texture events
// (`descriptor_create_placed_srv`) or a view of a mip handle
// (`descriptor_write_mip_view`), written at the title slot `handle`, its
// slot made at the next drain after the texture's copies.
//
// The record is the slot's own (`texevents_slot_writing`): a making judges
// a record of the registry by whether it is the slot's own or copied into
// it (`texevents_hold`), and so the record it reads and the slot's own
// record it compares with must be of one time. Every making holds its host
// heap's lock over the slot's records (`HostHeap::mirror_by`) from its read
// of the record to the end of its judgement; the record and its note as the
// slot's own are written under that lock (`apart_from_makings`), so a
// making reads both before the write or both after it.
template <typename F>
void apart_from_makings(uint64_t handle, F&& f);

// `record` of a view of placed memory: a view of per-frame memory has its
// host view made now, by the calling thread, and its record carries the
// slot, or it reads bytes of the fed heap and its record carries their
// place (`Record::carried`, `stage_carry`).
void placed_record(uint64_t handle, const View& view) {
    if (handle == 0) return;
    auto [i, generation] = words_for(view);
    auto carried = stage_carry(view, i, generation);
    write_words(handle, i, generation, &carried);
    mirror(handle, By::Write);
}

// Runs `f`, a write at `handle`, while no making of the slot's host slot
// runs: under its host heap's lock over the slots' records
// (`HostHeap::apart`), or, before the host heap is made, under the lock its
// making replays the slots written by then under (`Heap::host`). `f` may
// take the texture registry's lock (after those, as every making does) and
// no lock of this file's.
template <typename F>
void apart_from_makings(uint64_t handle, F&& f) {
    auto slot = descriptor_shader_slot(handle);
    if (!slot) return f();
    auto [heap, index] = *slot;
    uint32_t state = heap->host_state.load(std::memory_order_acquire);
    if (state != 0) {
        if (state == 1) return heap->host_heap.load(std::memory_order_relaxed)->apart(index, f);
        return f();
    }
    std::unique_lock pending(heap->pending_lock);
    if (heap->host_state.load(std::memory_order_acquire) == 1) {
        pending.unlock();
        return heap->host_heap.load(std::memory_order_relaxed)->apart(index, f);
    }
    f();
}

// The record at `handle` as a whole RtvRecord, if its tag is `tag`.
std::optional<RtvRecord> tagged_record(uint64_t handle, uint32_t tag) {
    if (handle == 0) return std::nullopt;
    // The handle is a descriptor slot the title passes back.
    RtvRecord record;
    std::memcpy(&record, reinterpret_cast<const void*>(uintptr_t(handle)), sizeof record);
    if (record.tag != tag) return std::nullopt;
    return record;
}

// The description words as a host type, the format as the host has it.
// A typeless host copy needs the title's format spelled out: where the title
// gave no description (then a view of the texture's own shape, `two` being this
// kind of view's Texture2D, its array, multisampled and multisampled array
// forms the three after it: the first level, every slice), and where the one it
// gave leaves the format at 0, the texture's own.
template <typename T>
std::optional<T> host_desc(const RtvRecord& r, uint32_t two) {
    static_assert(sizeof(T) <= sizeof(r.desc));
    std::array<uint32_t, 6> words = r.desc;
    const auto* const title = static_cast<const Object*>(r.resource);
    if (r.described == 0) {
        auto format = resource::resource_view_format(title);
        if (!format) return std::nullopt;
        // (a format was found, so the host texture is there)
        const D3D12_RESOURCE_DESC of = (*resource::resource_host_resource(title))->GetDesc();
        const bool many = of.SampleDesc.Count > 1;
        const uint32_t slices = of.DepthOrArraySize;
        // Where the kind's own words begin (a depth view has flags before them).
        constexpr size_t at = std::is_same_v<T, D3D12_DEPTH_STENCIL_VIEW_DESC> ? 3 : 2;
        words = {*format, two, 0, 0, 0, 0};
        if (of.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D) {
            // (a render target's only: its level, first slice and all behind it)
            words[1] = two + 4;
            words[at + 2] = UINT32_MAX;
        } else if (many) {
            words[1] = slices > 1 ? two + 3 : two + 2;
            if (slices > 1) words[at + 1] = slices;
        } else if (slices > 1) {
            words[1] = two + 1;
            words[at + 2] = slices;
        }
    } else if (words[0] == 0) {
        if (auto format = resource::resource_view_format(title)) words[0] = *format;
    }
    // A target or depth view: of a target, in its stand-in format.
    words[0] = resource::resource_target_format(resource::resource_pc_format(words[0]));
    // Both host view descriptions are 24 bytes in this layout.
    T out;
    std::memcpy(&out, words.data(), sizeof out);
    return out;
}

// ---- the heap object's methods ----

HRESULT heap_query(const void* self, const uint8_t* iid, const void** out) {
    const void* found = is(iid, HEAP_IIDS) ? self : nullptr;
    return answer(DESCRIPTOR_HEAP_KIND, iid, found, out);
}
uint32_t heap_release(const void* self) { return release_boxed<Heap>(self); }
void heap_desc(const void* self, HeapDesc* out) {
    // The title passes room for a description.
    if (out) *out = descriptor_heap(self).desc;
}
// The same address for the CPU and the GPU start.
uint64_t heap_start(const void* self) { return descriptor_heap(self).start; }

// IUnknown 3, object 4, device child 1, heap 3.
const void* const* heap_functions() {
    static const Table<24> table = [] {
        Table<24> t(DESCRIPTOR_HEAP_KIND, true);
        t.set(0, &heap_query);
        t.set(2, &heap_release);
        t.set(8, &heap_desc);    // 0x40
        t.set(9, &heap_start);   // 0x48 CPU
        t.set(10, &heap_start);  // 0x50 GPU
        return t;
    }();
    return table.slots;
}

}  // namespace

#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> RECORDS[5];
std::atomic<uint64_t> MAKINGS[5];
#endif

// ---- the view's helpers ----

bool View::is_buffer() const {
    constexpr uint32_t BUFFER = 1;
    switch (kind) {
        // A shader view of a texture the title placed has its host texture
        // whenever its record is there: the registry's (the texture
        // events), or the texture of the object at its memory
        // (`host_placed_texture`), whose bytes come at that object's
        // statements or from the card. Its slot is made at the write.
        case ViewKind::Placed:
            return placed_unordered() || placed_resource()[0] == BUFFER;
        case ViewKind::Constant:
            return true;
        case ViewKind::Shader:
        case ViewKind::Unordered:
            return resource::resource_buffer_bytes(reinterpret_cast<const Object*>(uintptr_t(a))).has_value();
        default:
            return false;
    }
}

std::optional<size_t> View::waiting_texture() const {
    if ((kind == ViewKind::Shader || kind == ViewKind::Unordered) &&
        resource::resource_host_waits(reinterpret_cast<const Object*>(uintptr_t(a))))
        return size_t(a);
    return std::nullopt;
}

vicious_gpu_view_words view_words_of(const View& v) {
    switch (v.kind) {
        case ViewKind::Shader:
            return {VICIOUS_GPU_VIEW_SHADER, 0, nullptr, v.desc()};
        case ViewKind::Unordered:
            return {VICIOUS_GPU_VIEW_UNORDERED, 0, nullptr, v.desc()};
        case ViewKind::Placed:
            return {VICIOUS_GPU_VIEW_PLACED, v.placed_unordered() ? 1 : 0, v.placed_resource(), v.placed_desc()};
        default:
            return {VICIOUS_GPU_VIEW_OTHER, 0, nullptr, nullptr};
    }
}

std::string words_debug(const uint32_t* w, size_t n) {
    std::string s = "[";
    for (size_t i = 0; i < n; ++i) {
        if (i) s += ", ";
        s += std::to_string(w[i]);
    }
    return s + "]";
}

std::string view_debug(const View& v) {
    auto desc = [&] { return v.has_desc() ? "Some(" + words_debug(v.words.data(), 10) + ")" : std::string("None"); };
    switch (v.kind) {
        case ViewKind::Constant:
            return std::format("Constant({}, {})", v.a, v.constant_size());
        case ViewKind::Shader:
            return std::format("Shader({}, {})", v.a, desc());
        case ViewKind::Unordered:
            return std::format("Unordered({}, {}, {})", v.a, v.b, desc());
        case ViewKind::Sampler:
            return "Sampler(" + words_debug(v.words.data(), 13) + ")";
        case ViewKind::ConsoleSampler:
            return "ConsoleSampler(" + words_debug(v.words.data(), 27) + ")";
        case ViewKind::Placed:
            return std::format("Placed({}, {}, {})", v.placed_unordered(), words_debug(v.placed_resource(), 14),
                               words_debug(v.placed_desc(), 16));
        default:
            return "None";
    }
}

std::optional<uint64_t> descriptor_structure_address(const View& view) {
    if (view.kind == ViewKind::Shader && view.has_desc() && view.words[1] == 11)
        return uint64_t(view.words[4]) | uint64_t(view.words[5]) << 32;
    return std::nullopt;
}

std::optional<D3D12_RENDER_TARGET_VIEW_DESC> RtvRecord::target_desc() const {
    constexpr uint32_t TEXTURE_2D = 4;
    return host_desc<D3D12_RENDER_TARGET_VIEW_DESC>(*this, TEXTURE_2D);
}

std::optional<D3D12_DEPTH_STENCIL_VIEW_DESC> RtvRecord::depth_desc() const {
    constexpr uint32_t TEXTURE_2D = 3;
    return host_desc<D3D12_DEPTH_STENCIL_VIEW_DESC>(*this, TEXTURE_2D);
}

// ---- the heap ----

// A slot written before there is a host heap (`pending_lock` held): once each
// as soon as they are more than the heap has.
void Heap::wait_with(uint32_t index) {
    pending.push_back(index);
    if (pending.size() < size_t(desc.count) * 2 + 1024) return;
    std::sort(pending.begin(), pending.end());
    pending.erase(std::unique(pending.begin(), pending.end()), pending.end());
}

HostHeap* Heap::host() {
    uint32_t state = host_state.load(std::memory_order_acquire);
    if (state == 1) return host_heap.load(std::memory_order_relaxed);
    if (state == 2) return nullptr;
    if ((desc.flags & SHADER_VISIBLE) == 0 || !(desc.kind == VIEWS_KIND || desc.kind == SAMPLERS_KIND)) return nullptr;
    // (One the card refused is asked for again a second later; what is written
    // meanwhile waits with the rest.)
    constexpr uint64_t AGAIN_MS = 1000;
    const uint64_t refused = refused_at.load(std::memory_order_relaxed);
    if (refused != 0 && GetTickCount64() - refused < AGAIN_MS) return nullptr;
    std::lock_guard g(pending_lock);
    // A recorder can take the fast path as soon as the state is published:
    // publish only after replaying the queued writes.
    state = host_state.load(std::memory_order_acquire);
    if (state != 0) return state == 1 ? host_heap.load(std::memory_order_relaxed) : nullptr;
    HostHeap* h = nullptr;
    if (auto s = increment(desc.kind)) {
        h = HostHeap::make(samplers(), desc.count);
        if (h) {
            for (uint32_t i : pending) h->mirror(i, start + uint64_t(i) * *s, false);
            pending.clear();
        }
    }
    if (!h) {
        refused_at.store(std::max<uint64_t>(GetTickCount64(), 1), std::memory_order_relaxed);
        return nullptr;
    }
    host_heap.store(h, std::memory_order_relaxed);
    host_state.store(1, std::memory_order_release);
    return h;
}

Heap::~Heap() {
    if (desc.flags & SHADER_VISIBLE && (desc.kind == VIEWS_KIND || desc.kind == SAMPLERS_KIND)) {
        shader_heaps_change([&](std::vector<ShaderHeap>& heaps) {
            std::erase_if(heaps, [&](const ShaderHeap& s) { return s.heap == this; });
        });
    }
    delete host_heap.exchange(nullptr, std::memory_order_acq_rel);
}

std::optional<std::pair<Heap*, uint32_t>> descriptor_shader_slot(uint64_t handle) {
    // Null, or a list published for the run.
    const std::vector<ShaderHeap>* heaps = g_shader_heaps_read.load(std::memory_order_acquire);
    if (!heaps) return std::nullopt;
    for (const ShaderHeap& s : *heaps) {
        if (handle >= s.start && handle < s.end) {
            // A heap is in the list until it is dropped, and the title
            // writes no descriptor into a heap it is releasing.
            auto index = s.heap->index(handle);
            if (!index) return std::nullopt;
            return std::make_pair(s.heap, *index);
        }
    }
    return std::nullopt;
}

// Makes the host slot for the record at `handle` now, inside a
// submission's drain (the texture events: after the copy of what it shows
// is submitted, or once a slot held on what it showed may show it, or its
// hold ended), or, on the thread that does it, as `slotfree` gives a freed
// slot back to the title's pool (`texevents_slot_returning`: its record
// names no view, and the slot is made null).
void descriptor_mirror_now(uint64_t handle) { mirror(handle, By::Drain); }

// The title is about to give the view slot at `handle` back to its pool of
// single views (`desc_view_pool_free`), which has not run yet: what the
// slot showed of the texture registry is over (`texevents_slot_freed`),
// told before the free because the pool gives the slot to the next view
// made on any thread.
void descriptor_view_slot_freeing(uint64_t handle) { resource::texevents_slot_freed(handle); }

// `slotfree` is about to give the view slot at `handle` back to the title's
// pool: a host slot that still holds a host resource is made from its
// record, which names no view (null), and lets the resource go. The lists
// that could pick the slot by an index have run by then, which is all the
// slot held the resource for, and no view is written in it until the pool
// has it again. A slot that showed a texture of the texture registry was
// made so just before (`texevents_slot_returning`); this is for every
// other: without it a slot that showed a texture object held it until the
// pool handed the slot out again. The title releases every render-size
// target at a change of its settings and makes the new ones while the old
// slots still wait here, so in other slots, and the old targets' memory
// stayed.
void descriptor_view_slot_returning(uint64_t handle) {
    auto slot = descriptor_shader_slot(handle);
    if (!slot) return;
    HostHeap* host = slot->first->made_host();
    if (host && host->keeps(slot->second)) descriptor_mirror_now(handle);
    // (A buffer view slot held since its free is
    // made from its record at the next pass.)
    if (host) host->buffer_slot_returning(slot->second);
}

// Makes the host slot for the record at `handle` again, whatever it was
// made from (ray tracing: a structure view whose top level was built since;
// a submission's drain: a slot that shows a loaded handle whose levels it
// sent), as `by` makes it.
void descriptor_remake(uint64_t handle, By by) {
    auto slot = descriptor_shader_slot(handle);
    if (!slot) return;
    if (HostHeap* host = slot->first->made_host()) host->remake(slot->second, handle, by);
}

// The title address of the top level that the structure view at `handle`
// names, if a shader-visible heap holds one there.
std::optional<uint64_t> descriptor_structure_view_at(uint64_t handle) {
    if (!descriptor_shader_slot(handle)) return std::nullopt;
    auto view = descriptor_view(handle);
    if (!view) return std::nullopt;
    return descriptor_structure_address(*view);
}

// Makes the host slot behind `handle` null if it shows `texture`, a texture
// whose memory the title released, at the end of the slot's linger
// (`texevents_lingered`), and the linger is still over
// (`HostHeap::unmake_shown`). True if it did.
bool descriptor_unmake_shown(uint64_t handle, ID3D12Resource* texture) {
    auto slot = descriptor_shader_slot(handle);
    if (!slot) return false;
    HostHeap* host = slot->first->made_host();
    return host && host->unmake_shown(slot->second, handle, texture);
}

// VICIOUS_ALIAS_LET_GO: the view slots, as (title heap, index), whose host
// slot shows a resource placed in one of `heaps`, the heaps of alias pool
// layouts the title replaced (commands' poolheap). The title releases the
// resources before it places the pool again and writes its views into other
// slots; a slot it neither frees nor writes goes on showing one.
std::vector<std::pair<Heap*, uint32_t>> descriptor_slots_placed_in(std::span<void* const> heaps) {
    std::vector<std::pair<Heap*, uint32_t>> slots;
    std::shared_lock g(g_shader_heaps_lock);
    for (const ShaderHeap& s : g_shader_heaps) {
        if (s.heap->samplers()) continue;
        HostHeap* host = s.heap->made_host();
        if (!host) continue;
        for (uint32_t index : host->slots_placed_in(heaps)) slots.emplace_back(s.heap, index);
    }
    return slots;
}

// ---- VICIOUS_RELEASED_SLOTS: slots that show textures the title released ----

namespace {

// The host copies of title textures the title released, until the host
// slots that still show them are made null: held here so no new resource
// takes their address before that.
std::mutex g_released_lock;
std::vector<Com<ID3D12Resource>> g_released;

bool released_slots_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_RELEASED_SLOTS") != "0";
        logf(Level::Info, TARGET,
             "descriptors: slots that show textures the title released made null after 2 s "
             "(VICIOUS_RELEASED_SLOTS) on={}",
             v);
        return v;
    }();
    return on;
}

// Knaps empty paw big tribe nests of each spell meat pile that point at one of `gone`.
void let_go_released(const std::vector<Com<ID3D12Resource>>& gone) {
    static std::atomic<uint64_t> said{0};
    std::unordered_set<ID3D12Resource*> ptrs;
    ptrs.reserve(gone.size());
    for (const auto& t : gone) ptrs.insert(t.get());
    std::array<uint32_t, 2> n{0, 0};
    {
        std::shared_lock g(g_shader_heaps_lock);
        for (const ShaderHeap& s : g_shader_heaps) {
            if (s.heap->samplers()) continue;
            HostHeap* host = s.heap->made_host();
            if (!host) continue;
            const auto [made, unmade] = host->unmake_released(ptrs);
            n[0] += made;
            n[1] += unmade;
        }
    }
    // (A frame reset lets go of a hundred or so: said for the first few.)
    if (n[0] >= 16 && said.fetch_add(1, std::memory_order_relaxed) < 8)
        logf(Level::Info, TARGET,
             "descriptors: host slots that showed textures the title released made null slots={} "
             "not_counted_made={} textures={}",
             n[0], n[1], gone.size());
}

}  // namespace

void descriptor_released(ID3D12Resource* texture) {
    if (!texture || !released_slots_on()) return;
    static std::once_flag started;
    {
        std::lock_guard g(g_released_lock);
        g_released.push_back(Com<ID3D12Resource>::share(texture));
    }
    std::call_once(started, [] {
        std::thread([] {
            SetThreadDescription(GetCurrentThread(), L"vicious released slots");
            for (;;) {
                Sleep(2000);
                std::vector<Com<ID3D12Resource>> gone;
                {
                    std::lock_guard g(g_released_lock);
                    gone.swap(g_released);
                }
                if (gone.empty()) continue;
                let_go_released(gone);
                // A submission recorded before a slot was made null may
                // still read the texture through it.
                for (auto& t : gone) vicious_gpu_retire_resource(t.detach());
            }
        }).detach();
    });
}

// Has each of `slots` (descriptor_slots_placed_in) let go of what it shows
// in `heaps` (HostHeap::let_go_placed): how many let go of a resource in
// each heap. No submission in flight may read the slots.
std::vector<uint64_t> descriptor_remake_placed_in(std::span<const std::pair<Heap*, uint32_t>> slots,
                                                  std::span<void* const> heaps) {
    std::vector<uint64_t> let_go(heaps.size(), 0);
    std::shared_lock g(g_shader_heaps_lock);
    for (const auto& [heap, index] : slots) {
        // (A heap the title dropped since is not looked at.)
        if (std::none_of(g_shader_heaps.begin(), g_shader_heaps.end(),
                         [&](const ShaderHeap& s) { return s.heap == heap; }))
            continue;
        HostHeap* host = heap->made_host();
        const std::optional<uint64_t> handle = heap->handle(index);
        if (!host || !handle) continue;
        if (const std::optional<size_t> which = host->let_go_placed(index, *handle, heaps)) let_go[*which]++;
    }
    return let_go;
}

// Gives back a list's dynamic slots, those of a heap that still exists.
void descriptor_release_dynamic(std::span<const DynamicRun> runs) {
    if (runs.empty()) return;
    std::shared_lock g(g_shader_heaps_lock);
    while (!runs.empty()) {
        const size_t heap = std::get<0>(runs.front());
        const auto other = std::ranges::find_if(runs, [&](const DynamicRun& r) { return std::get<0>(r) != heap; });
        const auto same = runs.first(size_t(other - runs.begin()));
        runs = runs.subspan(same.size());
        const bool registered = std::ranges::any_of(g_shader_heaps, [&](const ShaderHeap& s) { return size_t(s.heap) == heap; });
        if (!registered) continue;
        // Registered heaps are live (removed when dropped).
        if (HostHeap* host = reinterpret_cast<Heap*>(heap)->made_host()) host->release(same);
    }
}

// ---- the views table ----

// Says once each how full the shapes are, at a half, three quarters, nine
// tenths and full: from there new shapes are table entries, kept for the run.
void shapes_reached(size_t shapes) {
    constexpr size_t CAP = FRAMED_SHAPE;
    constexpr size_t PERCENTS[] = {50, 75, 90, 100};
    for (const size_t percent : PERCENTS)
        if (shapes == (percent == 100 ? CAP : CAP / 100 * percent))
            logf(Level::Warn, TARGET, "placed views' shapes {} % of the most kept shapes={} most={} frame={}", percent,
                 shapes, CAP, mirror::frame_current());
}

std::optional<uint32_t> Views::shape(const Shape& s, uint64_t h) {
    // (Another thread may have numbered it since the caller looked.)
    auto [n, place] = shape_indexed(s, h);
    if (n) return n;
    if (shapes >= FRAMED_SHAPE) return std::nullopt;
    size_t at = shapes;
    std::atomic<ShapeSlot*>& page_ref = g_shape_pages[at / SHAPE_PAGE];
    ShapeSlot* page = page_ref.load(std::memory_order_acquire);
    if (!page) {
        page = new ShapeSlot[SHAPE_PAGE];
        page_ref.store(page, std::memory_order_release);
    }
    ShapeSlot& slot = page[at % SHAPE_PAGE];
    if (!slot.set.load(std::memory_order_relaxed)) {
        slot.shape = s;
        slot.set.store(1, std::memory_order_release);
    }
    shapes += 1;
    g_shape_index[place].store(uint32_t(at) + 1, std::memory_order_release);
    shapes_reached(shapes);
    return uint32_t(at);
}

std::array<uint32_t, 2> Views::entry(const View& view) { return entry_kept(view, OWNERLESS_MOST); }

#ifdef VICIOUS_DIAGNOSTICS
// The report's line of the shapes numbered.
void descriptor_shapes_line(double frames) {
    double own = double(g_shapes_numbered[0].exchange(0, std::memory_order_relaxed)) / frames;
    double indexed = double(g_shapes_numbered[1].exchange(0, std::memory_order_relaxed)) / frames;
    double locked = double(g_shapes_numbered[2].exchange(0, std::memory_order_relaxed)) / frames;
    logf(Level::Debug, TARGET,
         "  placed views' shapes numbered per frame: {:.0f} from the thread's own list, {:.0f} from the index, {:.1f} "
         "under the views' lock",
         own, indexed, locked);
}

// For the memory line: the distinct views kept (`Views`), those of them
// free for reuse, and the bytes the table and its index hold for them (an
// estimate: an entry of the table, and one of the index with its share of a
// bucket; the shapes, and the pages of their index); then the entries that
// are constant buffer views and views of placed memory (those that did not
// fit a record), the shapes of placed views kept, and the views named whole
// in their records since the start: constant buffer views, views of placed
// memory.
std::array<uint64_t, 8> descriptor_views_kept() {
    std::lock_guard g(g_views_lock);
    const Views& views = g_views;
    constexpr uint64_t each = sizeof(std::pair<View, uint32_t>);
    constexpr uint64_t shape = sizeof(ShapeSlot);
    uint64_t constants = 0, placed = 0;
    for (const auto& [view, generation] : views.list) {
        if (view.kind == ViewKind::Constant) constants += 1;
        if (view.kind == ViewKind::Placed) placed += 1;
    }
    uint64_t shapes_rounded = (uint64_t(views.shapes) + SHAPE_PAGE - 1) / SHAPE_PAGE * SHAPE_PAGE;
    return {
        uint64_t(views.list.size()),
        uint64_t(views.free.size()),
        uint64_t(views.list.capacity()) * each + uint64_t(views.index.size()) * each * 3 / 2 + shapes_rounded * shape
            // (The index: a page for each shape until all its pages are
            // touched.)
            + std::min<uint64_t>(uint64_t(views.shapes) * 4096, uint64_t(SHAPES) * 8),
        constants,
        placed,
        uint64_t(views.shapes),
        g_named_whole[0].load(std::memory_order_relaxed),
        g_named_whole[1].load(std::memory_order_relaxed),
    };
}

// The report's line of what the title's statements made.
void descriptor_makings_line() {
    uint64_t m[5];
    for (size_t i = 0; i < 5; ++i) m[i] = MAKINGS[i].load(std::memory_order_relaxed);
    logf(Level::Debug, TARGET,
         "texture views made at the title's statements since the start: {} slots made at the write of a view placed at "
         "an object's memory ({} of them null: the host made no view); host copies of textures the title fills made "
         "because the title had stated them written: {} at a view's write ({} more found by a slot made inside a drain "
         "and left to the next submission), {} at the statement for slots that waited",
         m[0], m[1], m[2], m[3], m[4]);
}

// The report's line of RECORDS.
void descriptor_records_line(double frames) {
    double c[5];
    for (size_t i = 0; i < 5; ++i) c[i] = double(RECORDS[i].exchange(0, std::memory_order_relaxed)) / frames;
    logf(Level::Debug, TARGET,
         "  view records per frame: {:.2f} reads read again for a write under way; {:.1f} written by texture events; "
         "{:.2f} ends of a linger refused at the null (the slot held, shown "
         "or made again since); {:.1f} slots made again whatever their record, {:.2f} of them kept on what they showed",
         c[0], c[1], c[2], c[3], c[4]);
}

// What the record at `handle` names, for a reader of slot numbers the title
// wrote into data (`tableslots`).
Named descriptor_named(uint64_t handle) {
    auto slot = descriptor_shader_slot(handle);
    if (!slot || slot->first->samplers()) return Named{};
    auto [tag, i, generation] = read_record<3>(handle);
    Named n;
    if (tag != VIEW_TAG) {
        n.kind = Named::None;
        n.word = tag;
        return n;
    }
    auto view = descriptor_view_at(i, generation);
    if (!view) {
        n.kind = Named::Ended;
        return n;
    }
    n.kind = Named::Shows;
    n.view = *view;
    return n;
}
#endif

// ---- textures that wait for their host copy ----

// A slot made inside a submission's drain holds a view of `resource`, a
// texture the title fills and has stated written, which has no host copy.
// Made there, the copy's fill (the texture events' `object_made`) would be
// sent with the next submission, behind the lists this one sends: the slot
// waits (`descriptor_wait_for`) and the next submission makes the copy,
// then the slot, then sends the fill (`descriptor_make_waiting`, the host's
// object send). So does a slot whose write found no statement and whose
// texture was stated written before the slot was waiting: that statement
// found no slot (`HostHeap::mirror_by`).
void descriptor_stated_late(size_t resource) {
    std::lock_guard g(g_stated_late_lock);
    g_stated_late.push_back(resource);
}

bool descriptor_waits(size_t resource) {
    std::lock_guard g(g_waiting_lock);
    auto it = g_waiting.find(resource);
    return it != g_waiting.end() && !it->second.empty();
}

// Title texture `resource` was given its host copy (called under that
// texture's own lock: nothing else is locked here).
void descriptor_texture_made(size_t resource) {
    std::lock_guard g(g_made_late_lock);
    g_made_late.push_back(resource);
}

// The slot at `handle` was written with a view of texture `resource`, which
// has no host copy: it waits for one.
void descriptor_wait_for(size_t resource, uint64_t handle) {
    // A texture with more slots waiting than this is in use for all we know
    // (its views are being copied about): its host copy is made.
    constexpr size_t MOST = 64;
    bool many = false;
    {
        std::lock_guard g(g_waiting_lock);
        auto& slots = g_waiting[resource];
        if (std::find(slots.begin(), slots.end(), handle) == slots.end()) slots.push_back(handle);
        many = slots.size() > MOST;
    }
    const Object* object = reinterpret_cast<const Object*>(uintptr_t(resource));
    if (many) {
        // Makes it, and notes it made.
        (void)resource::resource_host_copy(object);
    } else if (!resource::resource_host_waits(object)) {
        // Made by another thread since the slot was looked at: that making
        // may have been taken by `descriptor_make_waiting` before this slot
        // was noted.
        descriptor_texture_made(resource);
    }
}

// Makes the host slots that waited for a texture's host copy, for the
// textures made since the last call. Called before a submission runs, by
// the thread that submits: a slot is read when a list runs.
void descriptor_make_waiting() {
    // The textures the card had no room for, those whose rest is over.
    resource::resource_ask_refused();
    // The copies a drain left to this submission (`descriptor_stated_late`),
    // first: each making notes its texture made, for the slots below.
    std::vector<size_t> stated;
    {
        std::lock_guard g(g_stated_late_lock);
        stated.swap(g_stated_late);
    }
    for (size_t resource : stated) resource::resource_host_copy_stated(reinterpret_cast<const Object*>(resource));
    std::vector<size_t> made;
    {
        std::lock_guard g(g_made_late_lock);
        made.swap(g_made_late);
    }
    // Each slot that waited, with the texture it waited for.
    std::vector<std::pair<uint64_t, size_t>> waited;
    if (!made.empty()) {
        std::lock_guard g(g_waiting_lock);
        for (size_t resource : made) {
            auto it = g_waiting.find(resource);
            if (it == g_waiting.end()) continue;
            for (uint64_t handle : it->second) waited.emplace_back(handle, resource);
            g_waiting.erase(it);
        }
    }
    // (Many are shared out over the team's threads, share.h: each is made
    // under its own lock, in any order.)
    constexpr size_t PIECE = 8;
    share_out(waited.size(), waited.size() < 4 * PIECE ? waited.size() : PIECE, [&](size_t from, size_t to) {
        for (size_t i = from; i < to; i++) {
            const auto [handle, resource] = waited[i];
            // Only if the slot still holds a view of that texture: the title
            // may have written it since (and a view of another texture
            // without a host copy must go on waiting). (Looked up first: the
            // handle is read only while its heap is there.)
            auto slot = descriptor_shader_slot(handle);
            if (!slot) continue;
            auto view = descriptor_view(handle);
            bool same = view && (view->kind == ViewKind::Shader || view->kind == ViewKind::Unordered) &&
                        size_t(view->a) == resource;
            if (!same) continue;
            if (HostHeap* host = slot->first->made_host()) host->mirror(slot->second, handle, true);
        }
    });
}

// ---- the records ----

// How many table entries releases have ended so far. A record read after
// this count names a view a later release ends only with a later count.
uint64_t descriptor_ended_count() { return ended_count_ref().load(std::memory_order_seq_cst); }

// The table entries whose views releases ended with counts in
// `(after, upto]`; none if the log no longer has them all.
std::optional<std::vector<uint32_t>> descriptor_ended_in(uint64_t after, uint64_t upto) {
    if (upto <= after) return std::vector<uint32_t>{};
    std::lock_guard g(g_ended_lock);
    if (g_ended_last > after && g_ended_last - after > ENDED_LOG) return std::nullopt;
    std::vector<uint32_t> out;
    for (uint64_t n = std::min(upto, g_ended_last); n > after; --n) out.push_back(g_ended[n % ENDED_LOG]);
    return out;
}

// The table entry the record at `handle` names, if it names one: a view of
// a resource object, which that resource's release ends
// (`descriptor_forget`). A view its record holds whole is of no resource
// object.
std::optional<uint32_t> descriptor_entry_at(uint64_t handle) {
    if (handle == 0) return std::nullopt;
    auto [tag, i, generation] = read_record<3>(handle);
    if (tag == VIEW_TAG && generation >> KIND_SHIFT == 0) return i;
    return std::nullopt;
}

// The title released `resource`: the views naming it go stale.
void descriptor_forget(size_t resource) {
    {
        std::lock_guard g(g_waiting_lock);
        g_waiting.erase(resource);
    }
    std::lock_guard views_guard(g_views_lock);
    Views& views = g_views;
    auto found = views.by_resource.find(resource);
    if (found == views.by_resource.end()) return;
    std::vector<uint32_t> entries = std::move(found->second);
    views.by_resource.erase(found);
    // Under the views' lock, after the generation is changed: a record read
    // after a count names no view this release ended at or before it.
    std::lock_guard ended_guard(g_ended_lock);
    for (uint32_t i : entries) {
        View view = views.list[i].first;
        uint32_t generation = views.list[i].second;
        // Entries freed through a view's other resource may hold another
        // view by now.
        auto it = views.index.find(view);
        auto r = view.resources();
        if (it == views.index.end() || it->second != i || (r[0] != resource && r[1] != resource)) continue;
        views.index.erase(it);
        // (Below the bits that say a record is no table entry.)
        views.list[i].second = std::max<uint32_t>((generation + 1) & GENERATIONS, 1);
        // The view's other resource (a counter) keeps a stale entry, which
        // `descriptor_forget` of that resource skips.
        views.free.push_back(i);
        // (The count is raised under the log's lock alone, in order, and once
        // the entry is in the log.)
        g_ended[(g_ended_last + 1) % ENDED_LOG] = i;
        g_ended_last = ended_count_ref().fetch_add(1, std::memory_order_seq_cst) + 1;
        // Under the lock: a staged view made of the entry after this asks
        // for its generation and finds the new one.
        stage_forgot(i, generation);
    }
}

std::optional<View> descriptor_view_at(uint32_t i, uint32_t generation) {
    switch (generation >> KIND_SHIFT) {
        case 0: {
            std::shared_lock g(g_views_lock);
            const Views& views = g_views;
            if (i >= views.list.size() || views.list[i].second != generation) return std::nullopt;
            return views.list[i].first;
        }
        case RECORD_CONSTANT:
            return constant_of(i, generation);
        case RECORD_PLACED:
        case RECORD_MIP:
            return placed_of(i, generation);
        default:
            return std::nullopt;
    }
}

// The view recorded at `handle`, if one is (and its resource is alive).
std::optional<View> descriptor_view(uint64_t handle) {
    if (handle == 0) return std::nullopt;
    auto [tag, i, generation] = read_record<3>(handle);
    if (tag != VIEW_TAG) return std::nullopt;
    return descriptor_view_at(i, generation);
}

// The address in the record words `i` and `generation`, if they name a
// view of placed memory whole (`placed_words`).
std::optional<uint64_t> descriptor_placed_address(uint32_t i, uint32_t generation) {
    if (ring_named(i, generation)) {
        // (The ring's view holds it: none once its slot is taken again.)
        auto view = placed_of(i, generation);
        if (!view || view->kind != ViewKind::Placed) return std::nullopt;
        return view->placed_address();
    }
    if (generation >> KIND_SHIFT != RECORD_PLACED) return std::nullopt;
    return payload_of(i, generation) & ((uint64_t(1) << PLACED_ADDRESS_BITS) - 1);
}

// The record at `handle` (a slot of a view heap), if it names a view that
// is no constant buffer view (those name host memory of the draw's own):
// what a staged view is found by (`stage`).
std::optional<Record> descriptor_staged_record(uint64_t handle) {
    // (grip window hole's totem nest big beast dances home, 32 pebbles.)
    return descriptor_record_of(std::bit_cast<std::array<uint64_t, 4>>(read_record<8>(handle)));
}

// Same of stone sniffed old news.
std::optional<Record> descriptor_record_of(const std::array<uint64_t, 4>& stone) {
    const auto w = std::bit_cast<std::array<uint32_t, 8>>(stone);
    if (w[0] != VIEW_TAG || w[2] >> KIND_SHIFT == RECORD_CONSTANT) return std::nullopt;
    return Record{w[1], w[2], {w[3], w[4], w[5], w[6], w[7]}};
}

// The record of a texture event's `view` written at the title slot
// `handle` (`apart_from_makings` says why under the host heap's lock).
void descriptor_event_record(uint64_t handle, const View& view) {
    auto [i, generation] = words_for(view);
    auto carried = stage_carry(view, i, generation);
#ifdef VICIOUS_DIAGNOSTICS
    RECORDS[EVENT_WRITES].fetch_add(1, std::memory_order_relaxed);
#endif
    apart_from_makings(handle, [&] {
        resource::texevents_slot_writing(handle, uint64_t(generation) << 32 | uint64_t(i));
        write_words(handle, i, generation, &carried);
    });
    resource::texevents_slot_written(handle);
}

// The record of `view`, a view of a mip handle, written at the title slot
// `handle`, as a texture event's (`descriptor_event_record`).
void descriptor_write_mip_view(uint64_t handle, const View& view) {
    descriptor_event_record(handle, placed_view(view.placed_unordered(), view.placed_resource(), view.placed_desc()));
}

// The view recorded at `handle`, if one is.
std::optional<RtvRecord> descriptor_rtv_record(uint64_t handle) { return tagged_record(handle, RTV_TAG); }

// The depth view recorded at `handle`, if one is.
std::optional<RtvRecord> descriptor_dsv_record(uint64_t handle) { return tagged_record(handle, DSV_TAG); }

// ---- the device's methods ----

uint32_t descriptor_increment_size(const void*, uint32_t kind) { return increment(kind).value_or(0); }

// Records the view at `handle` (descriptor memory).
void descriptor_create_rtv(const void*, const void* resource, const uint32_t* desc, uint64_t handle) {
    if (handle == 0) return;
    RtvRecord record;
    record.tag = RTV_TAG;
    record.described = desc ? 1 : 0;
    record.resource = resource;
    if (desc) std::memcpy(record.desc.data(), desc, sizeof record.desc);
    // The handle is a descriptor slot, at least 112 bytes.
    std::memcpy(reinterpret_cast<void*>(uintptr_t(handle)), &record, sizeof record);
}

// A depth view, recorded as render target views are.
void descriptor_create_dsv(const void* self, const void* resource, const uint32_t* desc, uint64_t handle) {
    descriptor_create_rtv(self, resource, desc, handle);
    if (handle != 0) {
        // Just written by `descriptor_create_rtv`.
        uint32_t tag = DSV_TAG;
        std::memcpy(reinterpret_cast<void*>(uintptr_t(handle)), &tag, sizeof tag);
    }
}

void descriptor_create_cbv(const void*, const uint32_t* desc, uint64_t handle) {
    VICIOUS_GPU_ZONE_FINE("views: the title creates a view");
    if (auto w = words_of<4>(desc)) {
        uint64_t address = uint64_t((*w)[0]) | uint64_t((*w)[1]) << 32;
        record(handle, View::constant(address, (*w)[2]));
    }
}

void descriptor_create_srv(const void*, const void* resource, const uint32_t* desc, uint64_t handle) {
    VICIOUS_GPU_ZONE_FINE("views: the title creates a view");
    record(handle, View::shader(size_t(resource), desc));
}

void descriptor_create_uav(const void*, const void* resource, const void* counter, const uint32_t* desc,
                           uint64_t handle) {
    VICIOUS_GPU_ZONE_FINE("views: the title creates a view");
    record(handle, View::unordered(size_t(resource), size_t(counter), desc));
}

// Device methods 0x230 and 0x238: shader resource and unordered access
// views of memory the title placed itself, `(resource desc, view desc,
// handle)`.
void descriptor_create_placed_srv(const void*, const uint32_t* resource_words, const uint32_t* desc_words,
                                  uint64_t handle) {
    VICIOUS_GPU_ZONE_FINE("views: the title creates a view");
    if (!resource_words || !desc_words) return;
    const View view = placed_view(false, resource_words, desc_words);
    // A mip handle where the address was: the view of the handle's texture
    // (cpp\gpu\mips; the title's view writers call it directly).
    if (mip_is_handle(view.placed_address())) {
        vicious_gpu_mips_view_of(view.placed_resource(), view.placed_desc(), handle);
        return;
    }
    // A texture of the texture events: its levels go up now, and the slot
    // is made after their copy, at the next submission.
    vicious_gpu_view_words words = view_words_of(view);
    if (resource::texevents_takes(words)) {
        resource::texevents_placed(words);
        if (handle != 0) descriptor_event_record(handle, view);
        return;
    }
    resource::texevents_left(words);
    placed_record(handle, view);
}

void descriptor_create_placed_uav(const void*, const uint32_t* resource_words, const uint32_t* desc_words,
                                  uint64_t handle) {
    VICIOUS_GPU_ZONE_FINE("views: the title creates a view");
    if (!resource_words || !desc_words) return;
    placed_record(handle, placed_view(true, resource_words, desc_words));
}

void descriptor_create_sampler(const void*, const uint32_t* desc, uint64_t handle) {
    if (desc) record(handle, View::sampler(desc));
}

// Device method 0x1e8.
void descriptor_create_sampler_x(const void*, const uint32_t* desc, uint64_t handle) {
    if (desc) record(handle, View::console_sampler(desc));
}

// `count` descriptors of `kind` from `src` to `dst`.
void descriptor_copy_simple(const void*, uint32_t count, uint64_t dst, uint64_t src, uint32_t kind) {
    VICIOUS_GPU_ZONE_FINE("views: the title copies views");
    uint64_t step = increment(kind).value_or(0);
    uint64_t len = uint64_t(count) * step;
    if (dst == 0 || src == 0) return;
    // Slot by slot, the writes of a group counted as one in its stripe
    // (`Writing`); from the last slot back where the destination overlaps the
    // source past its start, as a copy of the whole range would.
    bool back = dst > src && dst < src + len;
    std::optional<Writing> writing;
    uint64_t group = UINT64_MAX;
    for (uint64_t k = 0; k < count; ++k) {
        uint64_t at = (back ? uint64_t(count) - 1 - k : k) * step;
        if (const uint64_t g = stripe_group(dst + at); g != group) {
            writing.reset();
            writing.emplace(dst + at);
            group = g;
        }
        // Both ranges are descriptor slots the title owns (a view's in one
        // store).
        auto* to = reinterpret_cast<uint8_t*>(uintptr_t(dst + at));
        const auto* from = reinterpret_cast<const uint8_t*>(uintptr_t(src + at));
        if (step == 32)
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(to),
                                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(from)));
        else
            std::memmove(to, from, size_t(step));
    }
    writing.reset();
    // Most copies go to the title's own tables, no heap shaders see: asked
    // once for them all.
    const std::vector<ShaderHeap>* heaps = g_shader_heaps_read.load(std::memory_order_acquire);
    if (heaps && std::ranges::any_of(*heaps, [&](const ShaderHeap& s) { return dst < s.end && s.start < dst + len; }))
        for (uint64_t i = 0; i < count; ++i) mirror(dst + i * step, By::Write);
    // The only writes into the title's persistent tables.
    if (kind == VIEWS_KIND) tablefill_written(dst, len);
}

// Ranges of descriptors (start and count each) gathered from the sources
// and scattered to the destinations, in order.
void descriptor_copy(const void*, uint32_t dst_ranges, const uint64_t* dst_starts, const uint32_t* dst_sizes,
                     uint32_t src_ranges, const uint64_t* src_starts, const uint32_t* src_sizes, uint32_t kind) {
    VICIOUS_GPU_ZONE_FINE("views: the title copies views");
    auto step = increment(kind);
    if (!step) return;
    if (!dst_starts || !src_starts) return;
    // Each range as (start, count); a null size array means one descriptor
    // per range.
    auto size_at = [](const uint32_t* sizes, uint32_t i) { return sizes ? sizes[i] : 1u; };
    uint32_t d = 0;
    uint64_t to = 0;
    uint32_t room = 0;
    if (d < dst_ranges) {
        to = dst_starts[d];
        room = size_at(dst_sizes, d);
        ++d;
    }
    for (uint32_t s = 0; s < src_ranges; ++s) {
        uint64_t from = src_starts[s];
        uint32_t left = size_at(src_sizes, s);
        while (left > 0) {
            while (room == 0) {
                if (d >= dst_ranges) return;
                to = dst_starts[d];
                room = size_at(dst_sizes, d);
                ++d;
            }
            uint32_t n = std::min(left, room);
            descriptor_copy_simple(nullptr, n, to, from, kind);
            uint64_t bytes = uint64_t(n) * *step;
            to += bytes;
            from += bytes;
            room -= n;
            left -= n;
        }
    }
}

HRESULT descriptor_create_heap(const void*, const HeapDesc* desc_ptr, const uint8_t* iid, const void** out) {
    // The title passes a description (null is tolerated).
    if (!desc_ptr) return E_INVALIDARG;
    HeapDesc desc = *desc_ptr;
    auto step = increment(desc.kind);
    if (!step) return E_INVALIDARG;
    uint64_t size = uint64_t(*step) * std::max<uint32_t>(desc.count, 1);
    // Read only as a hint: a title that passes the plain description has its
    // own stack or data after it.
    Placement placement;
    std::memcpy(&placement, desc_ptr + 1, sizeof placement);
    // shortcut: a placement is recognised by its size matching the count,
    // since the plain and extended descriptions share the slot and the
    // interface version; find the flag that tells them apart if a title
    // trips over this.
    bool placed = placement.address != 0 && placement.size == size;
    logf(Level::Debug, TARGET,
         "descriptor heap: created desc=HeapDesc {{ kind: {}, count: {}, flags: {}, nodes: {} }} placed={}", desc.kind,
         desc.count, desc.flags, desc.nodes, placed);
    auto* heap = new Heap();
    if (placed) {
        heap->start = placement.address;
    } else {
        HRESULT hr = resource::Memory::zeroed(size, 64, heap->memory);
        if (FAILED(hr)) {
            delete heap;
            return hr;
        }
        heap->start = heap->memory->address();
    }
    heap->object.functions = heap_functions();
    heap->desc = desc;
    heap->step = *step;
    bool visible = (desc.flags & SHADER_VISIBLE) != 0 && (desc.kind == VIEWS_KIND || desc.kind == SAMPLERS_KIND);
    // A heap no draw reads through has no host heap, ever.
    if (!visible) heap->host_state.store(2, std::memory_order_relaxed);
    if (visible) {
        uint64_t start = heap->start;
        shader_heaps_change([&](std::vector<ShaderHeap>& heaps) { heaps.push_back(ShaderHeap{start, start + size, heap}); });
    }
    return hand_out(DESCRIPTOR_HEAP_KIND, heap, iid, HEAP_IIDS, out);
}

}  // namespace vicious::gpu::descriptor
