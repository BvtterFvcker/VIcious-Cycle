// Descriptor heaps, the title's view records and the table of the views
// they name (descriptor.h says how the parts fit).
#include <algorithm>
#include <bit>
#include <charconv>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <unordered_set>

#include <windows.h>

#include "bridge/gpudescriptor.h"
#include "bridge/gpumips.h"
#include "bridge/gpumirror.h"
#include "bridge/gpumem.h"
#include "bridge/hle.h"
#include "gpu/descriptor/descriptor.h"
#include "gpu/descriptor/host.h"
#include "gpu/descriptor/stage.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/texevents.h"

// Where the runtime is not linked (a test that links the GPU side alone)
// the title's image is not known; where it is (the game), the linker takes
// the runtime's own.
extern "C" uintptr_t vicious_gpu_descriptor_main_image_none(void) { return 0; }
#pragma comment(linker, "/alternatename:vicious_hle_main_image=vicious_gpu_descriptor_main_image_none")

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
        heap->pending.push_back(index);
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
// `VICIOUS_OWNERLESS_VIEWS=<n>` keeps `n` (0: all).
size_t ownerless_cap() {
    static const size_t cap = [] {
        std::string v = env("VICIOUS_OWNERLESS_VIEWS");
        size_t a = v.find_first_not_of(" \t\r\n");
        size_t b = v.find_last_not_of(" \t\r\n");
        size_t n = 0;
        if (a != std::string::npos) {
            auto [end, ec] = std::from_chars(v.data() + a, v.data() + b + 1, n);
            if (ec == std::errc() && end == v.data() + b + 1) return n;
        }
        return size_t(1) << 20;
    }();
    return cap;
}

std::mutex g_views_lock;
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
// bits in the index.
uint64_t shape_hash(const Shape& shape) {
    uint64_t h = shape.unordered ? 1 : 0;
    auto mix = [&](uint32_t word) {
        h = (h ^ uint64_t(word)) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 29;
    };
    for (uint32_t w : shape.resource) mix(w);
    for (uint32_t w : shape.rest) mix(w);
    return h;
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

// The number of `shape`, whose hash is `h`, if it has one: from the
// thread's own list or the index, with no lock and none numbered.
std::optional<uint32_t> shape_known(const Shape& shape, uint64_t h) {
    if (auto n = own_number(shape, size_t(h % SHAPE_NUMBERS_KEPT))) return n;
    return shape_indexed(shape, h).first;
}

// The number of `shape` (`Views::shape`): from the thread's own list where
// it is there, else from the index, and under the views' lock only for a
// shape that has none yet.
std::optional<uint32_t> shape_number(const Shape& shape, uint64_t address) {
#ifdef VICIOUS_DIAGNOSTICS
    auto had = [](size_t by) { g_shapes_numbered[by].fetch_add(1, std::memory_order_relaxed); };
#endif
    uint64_t h = shape_hash(shape);
    size_t at = size_t(h % SHAPE_NUMBERS_KEPT);
    if (auto known = own_number(shape, at)) {
#ifdef VICIOUS_DIAGNOSTICS
        had(0);
#endif
        return known;
    }
    uint32_t n = 0;
    if (auto indexed = shape_indexed(shape, h).first) {
#ifdef VICIOUS_DIAGNOSTICS
        had(1);
#endif
        n = *indexed;
    } else {
#ifdef VICIOUS_DIAGNOSTICS
        had(2);
#endif
        std::optional<std::pair<uint32_t, bool>> numbered;
        {
            std::lock_guard g(g_views_lock);
            numbered = g_views.shape(shape, h);
        }
        if (!numbered) {
            // (Full: counted as the shape it would have been.)
            bound_would_shape(shape, h, address);
            return std::nullopt;
        }
        if (numbered->second) bound_new_shape(shape, address);
        n = numbered->first;
    }
    if (t_shape_numbers.empty()) t_shape_numbers.resize(SHAPE_NUMBERS_KEPT);
    t_shape_numbers[at] = std::make_pair(shape, n);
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

// A placed view's shape and its address.
std::pair<Shape, uint64_t> shape_of(bool unordered, const uint32_t* resource14, const uint32_t* desc16) {
    Shape shape;
    shape.unordered = unordered;
    shape.resource = resource::resource_placed_desc_key(resource14);
    auto desc = normalize_placed_desc(unordered, desc16);
    std::copy(desc.begin(), desc.begin() + 10, shape.rest.begin());
    std::copy(desc.begin() + 12, desc.end(), shape.rest.begin() + 10);
    return {shape, uint64_t(desc[10]) | uint64_t(desc[11]) << 32};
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

// The view of placed memory `placed_words` named, or of a mip handle
// `mip_words` named.
std::optional<View> placed_of(uint32_t i, uint32_t generation) {
    uint64_t payload = payload_of(i, generation);
    uint64_t bits = payload & ((uint64_t(1) << PLACED_ADDRESS_BITS) - 1);
    if (descriptor_is_ring_named(i, generation)) return setnames_view(bits);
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

// (`VICIOUS_VIEW_SHAPES`, `setnames`) The record words of `view`, a placed
// buffer view at `address` (below PLACED_ADDRESS_BITS) of shape `shape`: a
// ring name for a view of per-frame memory whose shape has no number and
// was not seen in an earlier frame (`1`), else the shape's number and the
// address as today (`verify` also gives the ring name beside them, for its
// binds to check).
std::optional<std::array<uint32_t, 2>> named_words(const View& view, const Shape& shape, uint64_t address,
                                                   NamesMode mode) {
    uint64_t h = shape_hash(shape);
    auto known = shape_known(shape, h);
    auto numbered = [&](std::optional<uint32_t> n) -> std::optional<std::array<uint32_t, 2>> {
        if (!n) return std::nullopt;
        return placed_words(*n, address);
    };
    // A number of its own (not one `verify` gave only to keep the record as
    // today): as today.
    if (known && !(mode == NamesMode::Verify && setnames_shadow_only(*known)))
        return numbered(shape_number(shape, address));
    if (!stage_per_frame(view)) {
        auto n = shape_number(shape, address);
        if (!n) return std::nullopt;
        if (mode == NamesMode::Verify) setnames_set_shadow_only(*n, false);
        return placed_words(*n, address);
    }
    if (setnames_recurring(h)) {
        bound_add(BoundCount::NamePromoted);
        auto n = shape_number(shape, address);
        if (!n) return std::nullopt;
        if (mode == NamesMode::Verify) setnames_set_shadow_only(*n, false);
        return placed_words(*n, address);
    }
    switch (mode) {
        case NamesMode::On: {
            if (auto name = setnames_name(view, 0)) {
                bound_add(BoundCount::NameMade);
                return placed_words(FRAMED_SHAPE, *name);
            }
            return numbered(shape_number(shape, address));
        }
        case NamesMode::Verify: {
            auto n = shape_number(shape, address);
            if (!n) return std::nullopt;
            auto words = placed_words(*n, address);
            if (!known) setnames_set_shadow_only(*n, true);
            uint64_t old = uint64_t(words[1]) << 32 | uint64_t(words[0]);
            if (auto name = setnames_name(view, old)) {
                bound_add(BoundCount::NameMade);
                setnames_map(old, *name);
            }
            return words;
        }
        case NamesMode::Report:
        case NamesMode::Off:
            bound_add(BoundCount::NameWould);
            return numbered(shape_number(shape, address));
    }
    return std::nullopt;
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
        auto [shape, address] = shape_of(view.placed_unordered(), view.placed_resource(), view.placed_desc());
        if (mip_is_handle(address)) {
            if (auto n = shape_number(shape, address)) return mip_words(*n, address);
        }
        NamesMode mode = setnames_mode();
        if (mode != NamesMode::Off && address >> PLACED_ADDRESS_BITS == 0 && view.placed_resource()[0] == 1) {
            if (auto words = named_words(view, shape, address, mode)) return *words;
        }
        if (address >> PLACED_ADDRESS_BITS == 0) {
            if (auto n = shape_number(shape, address)) {
#ifdef VICIOUS_DIAGNOSTICS
                g_named_whole[1].fetch_add(1, std::memory_order_relaxed);
#endif
                return placed_words(*n, address);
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
    mirror::titlewatch_note(mirror::TitleSite::Descriptor, size_t(handle), carried ? 32 : 12);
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

// Writes `view`'s record at `handle` without making the host slot. False
// for no slot.
bool write_record(uint64_t handle, const View& view) {
    if (handle == 0) return false;
    // A sampler's slot is 16 bytes; a view's 32, whose words past the
    // record carry nothing.
    bool sampler = view.kind == ViewKind::Sampler || view.kind == ViewKind::ConsoleSampler;
    std::array<uint32_t, 5> zero{};
    auto [i, generation] = words_for(view);
    write_words(handle, i, generation, sampler ? nullptr : &zero);
    return true;
}

void record(uint64_t handle, const View& view) {
    if (write_record(handle, view)) mirror(handle, By::Write);
}

// Table entries whose view a release ended (`descriptor_forget`): the last
// ENDED_LOG of them as (count after it, entry), and in the ended count how
// many there were. For what keeps, from one frame to the next, what a
// slot's view reads without a draw naming the slot (the draw state's pass
// over the buffer views shaders pick by index): it hears of a release here.
// A table's entry hears of it at once (`stage_forgot`).
std::mutex g_ended_lock;
std::deque<std::pair<uint64_t, uint32_t>> g_ended;
// Entries the log keeps: after more releases than this between two asks,
// the asker is told that it does not have them all.
constexpr size_t ENDED_LOG = 1 << 15;

// An entry ended: into the log, with its count (given under the log's
// lock: the log's are in order).
void ended_push(uint32_t i) {
    std::lock_guard g(g_ended_lock);
    if (g_ended.size() == ENDED_LOG) g_ended.pop_front();
    g_ended.emplace_back(ended_count_ref().fetch_add(1, std::memory_order_seq_cst) + 1, i);
}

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
// Without one, a typeless host copy gets a 2D view (`dimension`) in the
// title's format, which the host needs spelled out.
template <typename T>
std::optional<T> host_desc(const RtvRecord& r, uint32_t dimension) {
    static_assert(sizeof(T) <= sizeof(r.desc));
    std::array<uint32_t, 6> words = r.desc;
    if (r.described == 0) {
        auto format = resource::resource_view_format(static_cast<const Object*>(r.resource));
        if (!format) return std::nullopt;
        words = {*format, dimension, 0, 0, 0, 0};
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
std::atomic<uint64_t> RECORDS[6];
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

std::string view_option_debug(const std::optional<View>& v) {
    return v ? "Some(" + view_debug(*v) + ")" : std::string("None");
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

HostHeap* Heap::host() {
    uint32_t state = host_state.load(std::memory_order_acquire);
    if (state == 1) return host_heap.load(std::memory_order_relaxed);
    if (state == 2) return nullptr;
    if ((desc.flags & SHADER_VISIBLE) == 0 || !(desc.kind == VIEWS_KIND || desc.kind == SAMPLERS_KIND)) return nullptr;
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
    host_heap.store(h, std::memory_order_relaxed);
    host_state.store(h ? 1 : 2, std::memory_order_release);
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

// The title gave the view slot at `handle` back to its pool of single views
// (`desc_view_pool_free`), with no device call, and the first word of the
// slot's record, where our tag is, was cleared for it (`slotfree`, which
// holds the slot back from the pool and lets the title's function store
// the free list's link there later). The record names no view from there
// on (`descriptor_view`), and this is the only word of it: what keeps, from
// pass to pass, what a slot holding a buffer view reads (the draw state's
// pass over the buffer views shaders pick by index) is told the slot
// changed.
void descriptor_view_slot_freed(uint64_t handle) {
    auto slot = descriptor_shader_slot(handle);
    if (!slot) return;
    if (HostHeap* host = slot->first->made_host()) host->buffer_slot_freed(slot->second);
}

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
    // (VICIOUS_SLOT_HOLD_BUFFERS: a buffer view slot held since its free is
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

// Makes null the host slots of every shader heap that show one of `gone`:
// how many.
uint32_t let_go_released(const std::vector<Com<ID3D12Resource>>& gone) {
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
    return n[0];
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

// Gives back dynamic slots of the host heap behind the title heap at
// `heap`, if that heap still exists.
void descriptor_release_dynamic(size_t heap, uint32_t first, uint32_t n) {
    std::shared_lock g(g_shader_heaps_lock);
    bool registered = std::any_of(g_shader_heaps.begin(), g_shader_heaps.end(),
                                  [&](const ShaderHeap& s) { return size_t(s.heap) == heap; });
    if (!registered) return;
    // Registered heaps are live (removed when dropped).
    if (HostHeap* host = reinterpret_cast<Heap*>(heap)->made_host()) host->release(first, n);
}

// ---- the views table ----

std::optional<std::pair<uint32_t, bool>> Views::shape(const Shape& s, uint64_t h) {
    // (Another thread may have numbered it since the caller looked.)
    auto [n, place] = shape_indexed(s, h);
    if (n) return std::make_pair(*n, false);
    if (shapes >= bound_cap()) return std::nullopt;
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
    bound_shapes_reached(shapes);
    return std::make_pair(uint32_t(at), true);
}

std::array<uint32_t, 2> Views::entry(const View& view) { return entry_kept(view, ownerless_cap()); }

std::array<uint32_t, 2> Views::entry_kept(const View& view, size_t cap) {
    return entry_kept_by(view, cap, [this](const View& v) { return entry_made(v); });
}

std::array<uint32_t, 2> Views::entry_made(const View& view) {
    uint32_t guard = bound_guard();
    if (guard == GUARD_OFF || view.kind != ViewKind::Placed) return entry_plain(view);
    // A placed view under the guard: reused from its own free entries, and
    // told to the bound.
    uint32_t i = 0;
    auto it = index.find(view);
    if (it != index.end()) {
        i = it->second;
        placed_used(i, guard);
    } else {
        std::optional<uint32_t> freed;
        if (!placed_free.empty()) {
            freed = placed_free.front();
            placed_free.pop_front();
        }
        i = entry_add(view, freed);
        placed_made(i);
    }
    std::array<uint32_t, 2> words{i, list[i].second};
    bound_placed(guard);
    return words;
}

// (`VICIOUS_CAP_GUARD`) Entry `i`, of a placed view, is made: it stands and
// waits in the queue the bound looks through.
void Views::placed_made(uint32_t i) {
    uint32_t generation = list[i].second;
    if (used.size() < list.size()) used.resize(list.size(), 0);
    if (made.size() < list.size()) made.resize(list.size(), 0);
    used[i] = mirror::frame_current() + 1;
    made[i] = mirror::frame_current() + 1;
    placed_queue.emplace_back(i, generation);
    placed_live += 1;
    placed_all += 1;
}

// (`VICIOUS_CAP_GUARD`) Entry `i`, of a placed view, is written or read now.
// One the bound marked (`verify`) stands again.
void Views::placed_used(uint32_t i, uint32_t guard) {
    if (i < used.size()) used[i] = mirror::frame_current() + 1;
    if (guard == GUARD_VERIFY && bound_marked(i).first == list[i].second) {
        bound_mark(i, 0);
        placed_queue.emplace_back(i, list[i].second);
        placed_live += 1;
    }
}

// (`1`) The view entry `i` had at `generation` when the bound ended it, if
// the grave has it still. A view found in the grave (not pinned yet) is
// pinned: its record lives on. With the frames since its end (0 if pinned
// before).
std::optional<std::pair<View, uint64_t>> Views::grave_view(uint32_t i, uint32_t generation) {
    uint64_t key = uint64_t(generation) << 32 | uint64_t(i);
    if (pinned) {
        auto p = pinned->find(key);
        if (p != pinned->end()) return std::make_pair(p->second, uint64_t(0));
    }
    if (!grave_index) return std::nullopt;
    auto g = grave_index->find(key);
    if (g == grave_index->end()) return std::nullopt;
    uint64_t seq = g->second;
    if (seq < grave_base || seq - grave_base >= grave.size()) return std::nullopt;
    const Buried& b = grave[size_t(seq - grave_base)];
    if (b.i != i || b.generation != generation) return std::nullopt;
    uint64_t now = mirror::frame_current() + 1;
    uint64_t age = now > b.at ? now - b.at : 0;
    View view = b.view;
    if (!pinned) pinned.emplace();
    pinned->insert_or_assign(key, view);
    bound_add_now(BoundCount::GravePinned);
    return std::make_pair(view, std::max<uint64_t>(age, 1));
}

// Entry `i`'s view of `generation`, ended by the bound in frame `now`, into
// the grave; the oldest there leave once kept long enough.
void Views::bury(uint32_t i, uint32_t generation, const View& view, uint64_t now) {
    if (!grave_index) grave_index.emplace();
    auto& gi = *grave_index;
    uint64_t seq = grave_base + grave.size();
    grave.push_back(Buried{i, generation, now, view});
    gi.insert_or_assign(uint64_t(generation) << 32 | uint64_t(i), seq);
    while (grave.size() > GRAVE_MIN) {
        const Buried& front = grave.front();
        if (front.at + GRAVE_FRAMES > now && grave.size() <= GRAVE) break;
        uint64_t key = uint64_t(front.generation) << 32 | uint64_t(front.i);
        auto found = gi.find(key);
        if (found != gi.end() && found->second == grave_base) gi.erase(found);
        grave.pop_front();
        grave_base += 1;
        bound_add(BoundCount::GraveLeft);
    }
}

// (`VICIOUS_CAP_GUARD`) Past BOUND entries of placed views, looks at a few
// of the oldest: one used in the last BOUND_AGE frames (a write, a read of
// its view, a bind of its kept view) goes to the back (so the bound is
// exceeded only by entries in use); any other ends as a released resource's
// views do (its generation moved, its kept view told, `stage_forgot`), its
// view kept in the grave for a record that still names it
// (`Views::grave_view`, by the record's words; after the grave let it go a
// record names no view, never another). `verify`: marked only.
void Views::bound_placed(uint32_t guard) {
    uint64_t now = mirror::frame_current() + 1;
    int looked = 0;
    while (placed_live > BOUND && looked < 16) {
        if (placed_queue.empty()) break;
        auto [i, generation] = placed_queue.front();
        placed_queue.pop_front();
        looked += 1;
        if (i >= list.size()) continue;
        const View& view = list[i].first;
        if (list[i].second != generation || view.kind != ViewKind::Placed) continue;
        uint64_t last = std::max({i < used.size() ? used[i] : uint64_t(0), stage_entry_used(i), bound_last_bind(i)});
        // Used past its first frames: no view of one frame's memory, its
        // records may be bound again long after (a level's views at each
        // lap): kept for good, as a resource's view, out of the queue.
        uint64_t made_at = i < made.size() ? made[i] : 0;
        if (made_at != 0 && last > made_at + SPAN) {
            placed_live -= 1;
            placed_kept += 1;
            bound_add(BoundCount::BoundLongLived);
            continue;
        }
        if (last + BOUND_AGE > now) {
            placed_queue.emplace_back(i, generation);
            bound_add(BoundCount::BoundKept);
            continue;
        }
        placed_live -= 1;
        bound_mark(i, generation);
        bound_add_now(BoundCount::BoundEnded);
        if (guard != GUARD_ON) continue;
        View ended = view;
        index.erase(ended);
        placed_all = placed_all > 0 ? placed_all - 1 : 0;
        bury(i, generation, ended, now);
        list[i].second = std::max<uint32_t>((generation + 1) & GENERATIONS, 1);
        placed_free.push_back(i);
        ended_push(i);
        stage_forgot(i, generation);
    }
}

std::optional<ViewsFigures> descriptor_views_figures(bool exit) {
    std::unique_lock g(g_views_lock, std::defer_lock);
    // (At exit a thread ended in it may hold the lock: then no line.)
    if (exit) {
        if (!g.try_lock()) return std::nullopt;
    } else {
        g.lock();
    }
    const Views& v = g_views;
    constexpr uint64_t each = sizeof(std::pair<View, uint32_t>);
    ViewsFigures f{};
    f.shapes = v.shapes;
    f.list = v.list.size();
    f.index = v.index.size();
    f.free = v.free.size();
    f.placed = v.placed_live;
    f.queued = v.placed_queue.size();
    f.list_bytes = uint64_t(v.list.capacity()) * each + uint64_t(v.index.size()) * each * 3 / 2 +
                   uint64_t(v.used.capacity()) * 8 + uint64_t(v.grave.size()) * sizeof(Views::Buried) +
                   (v.grave_index ? uint64_t(v.grave_index->bucket_count()) * 24 : 0);
    f.placed_all = v.placed_all;
    f.grave = v.grave.size();
    f.kept_good = v.placed_kept;
    f.pinned = v.pinned ? v.pinned->size() : 0;
    f.placed_free = v.placed_free.size();
    return f;
}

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
    double c[6];
    for (size_t i = 0; i < 6; ++i) c[i] = double(RECORDS[i].exchange(0, std::memory_order_relaxed)) / frames;
    logf(Level::Debug, TARGET,
         "  view records per frame: {:.2f} reads read again for a write under way; {:.1f} written by texture events, "
         "{:.2f} of them after a making of their slot; {:.2f} ends of a linger refused at the null (the slot held, shown "
         "or made again since); {:.1f} slots made again whatever their record, {:.2f} of them kept on what they showed",
         c[0], c[1], c[2], c[3], c[4], c[5]);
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
    for (size_t resource : made) {
        std::vector<uint64_t> handles;
        {
            std::lock_guard g(g_waiting_lock);
            auto it = g_waiting.find(resource);
            if (it != g_waiting.end()) {
                handles = std::move(it->second);
                g_waiting.erase(it);
            }
        }
        for (uint64_t handle : handles) {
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
    }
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
    if (g_ended.empty() || g_ended.front().first > after + 1) return std::nullopt;
    std::vector<uint32_t> out;
    for (auto it = g_ended.rbegin(); it != g_ended.rend(); ++it) {
        if (it->first > upto) continue;
        if (it->first <= after) break;
        out.push_back(it->second);
    }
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
        if (g_ended.size() == ENDED_LOG) g_ended.pop_front();
        // (The count is given under the log's lock: the log's are in order.)
        g_ended.emplace_back(ended_count_ref().fetch_add(1, std::memory_order_seq_cst) + 1, i);
        // Under the lock: a staged view made of the entry after this asks
        // for its generation and finds the new one.
        stage_forgot(i, generation);
    }
}

std::optional<View> descriptor_view_at(uint32_t i, uint32_t generation) {
    switch (generation >> KIND_SHIFT) {
        case 0: {
            std::lock_guard g(g_views_lock);
            Views& views = g_views;
            if (i >= views.list.size()) return std::nullopt;
            const auto& [view, current] = views.list[i];
            if (current != generation) {
                // A record of an entry of a placed view the bound ended: its
                // view from the grave while it has it (`bound`).
                if (bound_guard() == GUARD_ON && bound_marked(i).first != 0) {
                    if (auto grave = views.grave_view(i, generation)) {
                        bound_add_now(BoundCount::BoundRecovered);
                        if (grave->second != 0) bound_age(Ages::GraveHit, grave->second);
                        return grave->first;
                    }
                    bound_add_now(BoundCount::BoundRead);
                }
                return std::nullopt;
            }
            uint32_t guard = bound_guard();
            View out = view;
            if (guard != GUARD_OFF && out.kind == ViewKind::Placed) views.placed_used(i, guard);
            return out;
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

// Whether the record words `i`, `generation` name a view by the ring of
// `VICIOUS_VIEW_SHAPES` (`setnames`).
bool descriptor_is_ring_named(uint32_t i, uint32_t generation) {
    return generation >> KIND_SHIFT == RECORD_PLACED &&
           uint32_t(payload_of(i, generation) >> PLACED_ADDRESS_BITS) == FRAMED_SHAPE &&
           setnames_mode() == NamesMode::On;
}

// The address in the record words `i` and `generation`, if they name a
// view of placed memory whole (`placed_words`).
std::optional<uint64_t> descriptor_placed_address(uint32_t i, uint32_t generation) {
    if (descriptor_is_ring_named(i, generation)) {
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
    // (The handle is a view's descriptor slot the title passes back, 32
    // bytes.)
    auto w = read_record<8>(handle);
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
void descriptor_write_mip_view(uint64_t handle, const View& view) { descriptor_event_record(handle, view); }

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
    mirror::titlewatch_note(mirror::TitleSite::Descriptor, size_t(handle), sizeof(RtvRecord));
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

namespace {

// The title's constant buffer views of no address or no bytes (they read
// zeros), by where it made them: the first two return addresses on the
// stack past the layer's exe, as offsets in the title's image. The first
// EMPTY_SITES sites, each with its count, the first description it passed,
// and about how many views with bytes the same site made (one view with
// bytes in EMPTY_SAMPLE has its stack read). A line at a site's first view
// and at every tenfold count of all. Only the first EMPTY_CHAINS stacks of
// either kind are read; after that views are only counted.
constexpr size_t EMPTY_SITES = 16;
constexpr uint64_t EMPTY_CHAINS = 4096;
constexpr uint64_t EMPTY_SAMPLE = 64;

struct EmptySite {
    uint64_t at = 0, caller = 0;
    uint64_t empty = 0, with_bytes = 0;
    std::array<uint32_t, 4> desc{};
};

std::mutex g_empty_lock;
std::array<EmptySite, EMPTY_SITES> g_empty_sites;
std::atomic<size_t> g_empty_site_count{0};
std::atomic<uint64_t> g_empty_views{0};
std::atomic<uint64_t> g_empty_chains{0};
std::atomic<uint64_t> g_bytes_views{0};
std::atomic<uint64_t> g_empty_said_at{1};

// The layer's exe: its base and end.
std::pair<uintptr_t, uintptr_t> exe_range() {
    static const auto range = [] {
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + uintptr_t(dos->e_lfanew));
        return std::pair<uintptr_t, uintptr_t>(base, base + nt->OptionalHeader.SizeOfImage);
    }();
    return range;
}

// The first two return addresses on this thread's stack past the layer's
// exe, as offsets from the title's image base when above it (0: none).
std::pair<uint64_t, uint64_t> title_callers() {
    const auto [lo, hi] = exe_range();
    const uintptr_t title = vicious_hle_main_image();
    void* frames[16] = {};
    const USHORT n = RtlCaptureStackBackTrace(1, 16, frames, nullptr);
    uint64_t out[2] = {};
    size_t k = 0;
    for (USHORT i = 0; i < n && k < 2; i++) {
        const auto f = reinterpret_cast<uintptr_t>(frames[i]);
        if (f == 0 || (lo <= f && f < hi)) continue;
        out[k++] = title != 0 && f >= title ? uint64_t(f - title) : uint64_t(f);
    }
    return {out[0], out[1]};
}

std::string site_text(const EmptySite& s) {
    return std::format("title+{:#x} < title+{:#x}: {} empty, about {} with bytes", s.at, s.caller, s.empty,
                       s.with_bytes * EMPTY_SAMPLE);
}

void cbv_site_note(const std::array<uint32_t, 4>& desc, bool empty) {
    if (empty) {
        const uint64_t n = g_empty_views.fetch_add(1, std::memory_order_relaxed) + 1;
        std::string first_text;
        if (g_empty_chains.fetch_add(1, std::memory_order_relaxed) < EMPTY_CHAINS) {
            const auto [at, caller] = title_callers();
            std::lock_guard g(g_empty_lock);
            EmptySite* site = nullptr;
            const size_t count = g_empty_site_count.load(std::memory_order_relaxed);
            for (size_t i = 0; i < count; i++)
                if (g_empty_sites[i].at == at && g_empty_sites[i].caller == caller) site = &g_empty_sites[i];
            if (!site && count < EMPTY_SITES) {
                site = &g_empty_sites[count];
                g_empty_site_count.store(count + 1, std::memory_order_relaxed);
                site->at = at;
                site->caller = caller;
                site->desc = desc;
                first_text = std::format("title+{:#x} < title+{:#x}, description {:08x} {:08x} {:08x} {:08x}", at,
                                         caller, desc[0], desc[1], desc[2], desc[3]);
            }
            if (site) site->empty++;
        }
        if (!first_text.empty())
            logf(Level::Info, TARGET, "title constant view of no address or no bytes made at a new site: {}",
                 first_text);
        uint64_t said = g_empty_said_at.load(std::memory_order_relaxed);
        if (n < said || !g_empty_said_at.compare_exchange_strong(said, said * 10, std::memory_order_relaxed)) return;
        std::string sites;
        {
            std::lock_guard g(g_empty_lock);
            const size_t count = g_empty_site_count.load(std::memory_order_relaxed);
            for (size_t i = 0; i < count; i++) sites += (i ? "; " : "") + site_text(g_empty_sites[i]);
        }
        logf(Level::Info, TARGET,
             "title constant views of no address or no bytes made: {} so far (sites of the first {}): {}", n,
             EMPTY_CHAINS, sites);
        return;
    }
    // A view with bytes: one in EMPTY_SAMPLE has its stack read, counted
    // for its site when that site has made an empty one.
    if (g_empty_site_count.load(std::memory_order_relaxed) == 0) return;
    const uint64_t m = g_bytes_views.fetch_add(1, std::memory_order_relaxed);
    if (m % EMPTY_SAMPLE != 0 || m / EMPTY_SAMPLE >= EMPTY_CHAINS) return;
    const auto [at, caller] = title_callers();
    std::lock_guard g(g_empty_lock);
    const size_t count = g_empty_site_count.load(std::memory_order_relaxed);
    for (size_t i = 0; i < count; i++)
        if (g_empty_sites[i].at == at && g_empty_sites[i].caller == caller) g_empty_sites[i].with_bytes++;
}

}  // namespace

void descriptor_create_cbv(const void*, const uint32_t* desc, uint64_t handle) {
    VICIOUS_GPU_ZONE_FINE("views: the title creates a view");
    if (auto w = words_of<4>(desc)) {
        uint64_t address = uint64_t((*w)[0]) | uint64_t((*w)[1]) << 32;
        cbv_site_note(*w, address == 0 || (*w)[2] == 0);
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
    auto res = resource::resource_placed_desc_key(resource_words);
    auto desc = normalize_placed_desc(false, desc_words);
    // A mip handle where the address was: the view of the handle's texture
    // (cpp\gpu\mips; the title's view writers call it directly).
    if (mip_is_handle(uint64_t(desc[10]) | uint64_t(desc[11]) << 32)) {
        vicious_gpu_mips_view_of(res.data(), desc.data(), handle, 1);
        return;
    }
    View view = View::placed(false, res.data(), desc.data());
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
    auto res = resource::resource_placed_desc_key(resource_words);
    auto desc = normalize_placed_desc(true, desc_words);
    placed_record(handle, View::placed(true, res.data(), desc.data()));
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
    // Slot by slot, each write counted in its stripe (`Writing`); from the
    // last slot back where the destination overlaps the source past its
    // start, as a copy of the whole range would.
    bool back = dst > src && dst < src + len;
    for (uint64_t k = 0; k < count; ++k) {
        uint64_t at = (back ? uint64_t(count) - 1 - k : k) * step;
        Writing writing(dst + at);
        // Both ranges are descriptor slots the title owns.
        std::memmove(reinterpret_cast<void*>(uintptr_t(dst + at)), reinterpret_cast<const void*>(uintptr_t(src + at)),
                     size_t(step));
    }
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
