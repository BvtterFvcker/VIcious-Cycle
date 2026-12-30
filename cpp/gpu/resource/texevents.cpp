// Texture events (`vicious_gpu::texevents`): the registry of placed views,
// its host textures, their uploads and the slots that show them. See
// texevents.h.
#include "gpu/resource/texevents.h"

#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <exception>
#include <format>
#include <set>
#include <system_error>
#include <thread>
#include <tuple>

#include "bridge/gpumem.h"
#include "bridge/gpumips.h"
#include "gpu/mirror/shared.h"
#include "gpu/share.h"
#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::resource {

std::array<std::atomic<uint64_t>, AT_COUNTS> g_texevents_frame{};

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

// The most upload bytes that wait for a submission; past it an event's
// bytes are read and detiled at the drain instead.
constexpr uint64_t UPLOAD_BOUND = uint64_t(256) << 20;
// After the host had no upload memory it is not asked for that long.
constexpr int64_t REFUSED_REST_MS = 100;
// Upload memory is cut from buffers of this size; a request over
// OWN_UPLOAD gets a buffer of its own.
constexpr uint64_t ARENA_BYTES = uint64_t(32) << 20;
constexpr uint64_t OWN_UPLOAD = uint64_t(8) << 20;
// The most full arenas kept to be cut from again.
constexpr size_t KEPT_ARENAS = 2;
// `D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT`.
constexpr uint64_t PLACEMENT = 512;
// The host's shader-read state for textures.
constexpr int32_t SHADER_READ =
    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
// The host memory pool upload memory comes from (hostmem's `Pool::Upload`).
constexpr size_t UPLOAD_POOL = 9;
// Frames between looks at the memory of textures that lack levels.
constexpr uint64_t WATCH_FRAMES = 8;
// Textures looked at in one pass, at most.
constexpr size_t WATCH_EACH = 256;
// The same while more than twice that many wait.
constexpr size_t WATCH_MOST = 1024;
// The longest one pass of it takes.
constexpr auto WATCH_TIME = std::chrono::microseconds(500);
// Frames a slot keeps a released texture: the title's own wait between a
// range's last view and its free (`g_frame_render_counter + 2`).
constexpr uint64_t LINGER_FRAMES = 2;

uint64_t round_up(uint64_t v, uint64_t m) { return (v + m - 1) / m * m; }
uint64_t sat_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }
uint64_t frame_now() { return mirror::frame_current(); }
uint64_t started_now() { return vicious_gpu_started(); }
uint64_t finished_now() { return vicious_gpu_finished(); }

// The address a placed view's description names (words 10 and 11).
uint64_t view_address(const uint32_t* desc) { return uint64_t(desc[10]) | uint64_t(desc[11]) << 32; }

// A shader view of a texture placed in memory (`View::Placed(false, ..)`).
bool placed_shader(const vicious_gpu_view_words& v) {
    return v.kind == VICIOUS_GPU_VIEW_PLACED && v.unordered == 0 && v.resource && v.desc;
}

bool is_handle(uint64_t address) { return (address & VICIOUS_GPU_MIPS_HANDLE) != 0; }

// The entry at `address` is another's, or none, from now on: a staged view
// of it (`descriptor::stage`) is made again at its next use.
void told(uint64_t address) { vicious_gpu_stage_texture_changed(address, address + 1); }

// ---------------------------------------------------------------- shapes

// The console layout of a placed texture of description `key` (14 words),
// plane 0; none for a buffer or one the layout library does not know.
std::optional<TexLayout> placed_layout(const uint32_t* key) {
    vicious_tex_texture_desc_t d{};
    if (!resource_placed_layout_desc(key, d)) return std::nullopt;
    auto t = std::make_shared<vicious_tex_texture_t>();
    if (vicious_tex_texture_new(&d, t.get()) != VICIOUS_TEX_OK || t->planes < 1) return std::nullopt;
    return TexLayout{std::move(t)};
}

// Whether the host takes block-compressed textures whose top level is no
// multiple of the block.
bool unaligned_blocks() {
    static const bool on = [] {
        ID3D12Device* device = host_device();
        if (!device) return false;
        D3D12_FEATURE_DATA_D3D12_OPTIONS8 o{};
        const HRESULT asked = device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS8, &o, sizeof o);
        const bool yes = SUCCEEDED(asked) && o.UnalignedBlockTexturesSupported;
        logf(Level::Debug, TEXEVENTS_TARGET,
             "texture events: block-compressed host textures that start at a level smaller than the block{} "
             "unaligned_blocks={}",
             yes ? " are made with that level on top" : " keep the title's top level", yes);
        return yes;
    }();
    return on;
}

// The shape of a texture of description `key` whose view shows the levels
// from `first` on. A placed texture holds them where the layout puts them
// at the start of its memory (else all levels); a mip handle's texture
// (`handle`) holds them always, of every slice: its levels come from the
// handle's reads and card copies, not from title memory. `layout`: the
// description's, where another shape of it has it.
std::unique_ptr<TexShape> make_shape(const Words& key, uint32_t first, bool handle, std::optional<TexLayout> layout) {
    if (!layout) layout = placed_layout(key.data());
    if (!layout) return nullptr;
    const vicious_tex_layout_t& l = layout->l();
    const uint32_t mips = l.desc.mips;
    if (layout->xor_swizzle() || mips == 0) return nullptr;
    const bool shown = first > 0 && first < mips;
    const uint32_t held = shown && (layout->bytes_from(first) < l.size || handle) ? first : 0;
    const uint32_t block = std::max(l.desc.block, 1u);
    auto top = [&](uint32_t n) { return std::max(n >> held, 1u); };
    const bool unaligned = block > 1 && (top(l.desc.width) % block != 0 || top(l.desc.height) % block != 0);
    const uint32_t base = held > 0 && unaligned && !unaligned_blocks() ? 0 : held;
    const uint64_t size = layout->bytes_from(held);
    auto s = std::make_unique<TexShape>();
    s->base = base;
    s->held = held;
    s->levels = mips - base;
    s->size = size_t(size);
    s->runs = {TexRun{0, size}};
    s->len = resource_placed_bytes_from(key.data(), first).value_or(size);
    s->desc = resource_placed_desc_from(key.data(), base, mips);
    s->key = key;
    s->layout = std::move(*layout);
    return s;
}

// Shapes by description key, first level shown and whether the texture is
// a mip handle's (`mips`); null: the layout library does not know
// the description. Kept for good: entries, uploads and handles point at
// them. As many as the title has kinds of textures, each about a kilobyte: a
// layout, over 6 KB, is one for all shapes of a description. Said should they
// ever pass SHAPES_MANY.
constexpr size_t SHAPES_MANY = 16'384;
std::mutex g_shapes_lock;
std::map<std::tuple<Words, uint32_t, bool>, std::unique_ptr<TexShape>> g_shapes;

const TexShape* shape_of(const uint32_t* key, uint32_t first, bool handle) {
    Words k;
    std::copy(key, key + 14, k.begin());
    auto at = std::make_tuple(k, first, handle);
    std::optional<TexLayout> layout;
    {
        std::lock_guard g(g_shapes_lock);
        if (auto it = g_shapes.find(at); it != g_shapes.end()) return it->second.get();
        // The description's other shapes lie beside each other.
        for (auto it = g_shapes.lower_bound(std::make_tuple(k, 0u, false));
             it != g_shapes.end() && std::get<0>(it->first) == k && !layout; ++it)
            if (it->second) layout = it->second->layout;
    }
    std::unique_ptr<TexShape> made = make_shape(k, first, handle, std::move(layout));
    std::lock_guard g(g_shapes_lock);
    // (Another thread's, made meanwhile, stays: it may be held already.)
    auto [it, fresh] = g_shapes.try_emplace(at, std::move(made));
    if (fresh && g_shapes.size() == SHAPES_MANY)
        logf(Level::Warn, TEXEVENTS_TARGET, "texture events: {} shapes of textures kept (said once)", SHAPES_MANY);
    return it->second.get();
}

// ---------------------------------------------------------------- host textures' counts

// Host textures of the registry alive, and their bytes; made and retired by
// event kind (and those of mip handles), since the start.
std::array<std::atomic<uint64_t>, 2> g_alive{};
// The same by what a texture takes of its heap: up to each of
// TEXEVENTS_SIZES, then more; the count and the bytes.
std::array<std::array<std::atomic<uint64_t>, 2>, TEXEVENTS_SIZES.size() + 1> g_alive_by{};
std::array<std::atomic<uint64_t>, 4> g_made{};
std::array<std::atomic<uint64_t>, 4> g_retired{};
// Host textures of the registry made, by who needed them first
// (`TexMaker`), and those the host had no memory for; those made with
// another description than the one their footprints were worked out from
// (must be 0).
std::array<std::atomic<uint64_t>, 3> g_made_by{};
std::atomic<uint64_t> g_not_made{0};
std::atomic<uint64_t> g_made_unlike{0};

// A D3D12 resource description as a log field shows it.
std::string desc_text(const D3D12_RESOURCE_DESC& d) {
    return std::format(
        "D3D12_RESOURCE_DESC {{ Dimension: D3D12_RESOURCE_DIMENSION({}), Alignment: {}, Width: {}, Height: {}, "
        "DepthOrArraySize: {}, MipLevels: {}, Format: DXGI_FORMAT({}), SampleDesc: DXGI_SAMPLE_DESC {{ Count: {}, "
        "Quality: {} }}, Layout: D3D12_TEXTURE_LAYOUT({}), Flags: D3D12_RESOURCE_FLAGS({}) }}",
        int32_t(d.Dimension), d.Alignment, d.Width, d.Height, d.DepthOrArraySize, d.MipLevels, int32_t(d.Format),
        d.SampleDesc.Count, d.SampleDesc.Quality, int32_t(d.Layout), int32_t(d.Flags));
}

}  // namespace

// ---------------------------------------------------------------- TexShape

const TexFootprints* TexShape::footprints(const D3D12_RESOURCE_DESC& host) const {
    std::call_once(footprints_once_, [&] {
        footprints_ = texevents_footprints(host, held - base, base);
        footprints_done_.store(true, std::memory_order_release);
    });
    return footprints_ ? &*footprints_ : nullptr;
}

const TexFootprints* TexShape::footprints_made() const {
    if (!footprints_done_.load(std::memory_order_acquire)) return nullptr;
    return footprints_ ? &*footprints_ : nullptr;
}

bool TexShape::meets(uint64_t start, uint64_t from, uint64_t to) const {
    if (runs.size() > 1) {
        for (auto [at, l] : runs)
            if (start + at < to && start + at + l > from) return true;
        return false;
    }
    return start < to && start + std::max(len, uint64_t(1)) > from;
}

std::optional<TexFootprints> texevents_footprints(const D3D12_RESOURCE_DESC& d, uint32_t first, uint32_t base) {
    ID3D12Device* device = host_device();
    if (!device) return std::nullopt;
    const uint32_t mips = std::max<uint32_t>(d.MipLevels, 1);
    const bool three_d = d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    const uint32_t slices = three_d ? 1 : std::max<uint32_t>(d.DepthOrArraySize, 1);
    const uint32_t subresources = mips * slices;
    // The ranges of subresources copied, each (first, count).
    std::vector<std::pair<uint32_t, uint32_t>> ranges;
    if (first == 0 || slices == 1) {
        const uint32_t f = std::min(first, subresources - 1);
        ranges.emplace_back(f, subresources - f);
    } else {
        const uint32_t f = std::min(first, mips - 1);
        for (uint32_t s = 0; s < slices; s++) ranges.emplace_back(s * mips + f, mips - f);
    }
    TexFootprints out;
    out.parts.reserve(subresources);
    out.subresources.reserve(subresources);
    for (auto [start, count] : ranges) {
        // (A next range starts on the placement alignment; the first at 0.)
        out.total = round_up(out.total, PLACEMENT);
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(count);
        std::vector<UINT> rows(count);
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&d, start, count, 0, footprints.data(), rows.data(), nullptr, &bytes);
        for (uint32_t i = 0; i < count; i++) {
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = footprints[i];
            footprint.Offset += out.total;
            const uint32_t sub = start + i;
            const uint32_t mip = three_d ? sub : sub % mips;
            const uint32_t slice = three_d ? 0 : sub / mips;
            out.parts.push_back(TexturePart{base + mip, slice, footprint, rows[i]});
            out.subresources.push_back(sub);
        }
        out.total += bytes;
    }
    return out;
}

// The pieces of a texture's memory laid out as `layout` that hold its
// levels from `first` on, (offset, length), smallest level first in each
// slice: one run from 0 for one slice (`bytes_from`), one run per slice for
// several (slice s at s times the slice's size, its levels from `first` a
// prefix of it: `tex_mip_commit_levels_q` 0x1443C4850 reads and maps them
// so per slice). None where the layout's slices are not the title's (3D,
// thick blocks, several samples) and `first` is not 0.
std::optional<std::vector<TexRun>> texevents_runs(const TexLayout& layout, uint32_t first) {
    const vicious_tex_layout_t& l = layout.l();
    const vicious_tex_desc_t& d = l.desc;
    if (first == 0 || first >= d.mips) return std::vector<TexRun>{TexRun{0, l.size}};
    if (l.slices == 1) return std::vector<TexRun>{TexRun{0, layout.bytes_from(first)}};
    if (l.thick || d.dimension == VICIOUS_TEX_3D || d.samples != 1) return std::nullopt;
    std::optional<uint64_t> most;
    for (uint32_t i = first; i < l.mip_count; i++) {
        const vicious_tex_mip_t& m = l.mips[i];
        const uint64_t end =
            m.tail ? l.alignment : m.offset + uint64_t(m.pitch) * uint64_t(m.rows) * uint64_t(d.element_bytes);
        most = std::max(most.value_or(0), end);
    }
    const uint64_t end = std::min(most.value_or(l.slice_size), l.slice_size);
    std::vector<TexRun> out;
    out.reserve(l.slices);
    for (uint64_t s = 0; s < l.slices; s++) out.emplace_back(s * l.slice_size, end);
    return out;
}

std::array<uint8_t, 32> texevents_hash_runs(const uint8_t* bytes, std::span<const TexRun> runs) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    for (auto [at, len] : runs) blake3_hasher_update(&h, bytes + at, size_t(len));
    std::array<uint8_t, 32> out{};
    blake3_hasher_finalize(&h, out.data(), out.size());
    return out;
}

// ---------------------------------------------------------------- TexHosted

TexHosted* TexHosted::make(const TexShape& shape, size_t kind, bool loaded) {
    if (!host_device()) return nullptr;
    std::optional<D3D12_RESOURCE_DESC> desc = resource_placed_host_desc(shape.desc.data());
    if (!desc) return nullptr;
    TexHosted* h = new TexHosted();
    h->desc = *desc;
    h->title = shape.desc;
    h->kind = kind;
    h->rest = loaded ? SHADER_READ | D3D12_RESOURCE_STATE_COPY_SOURCE : SHADER_READ;
    return h;
}

uint32_t TexHosted::read_for_copy(uint64_t address, const TexShape& shape, uint64_t missing) {
    const uint32_t now = missing == 0 ? shape.held : texevents_complete_from(address, shape);
    return present.exchange(now, RELAXED);
}

void TexHosted::make_now(TexMaker by, bool room_only) {
    VICIOUS_GPU_ZONE("texture events: a host texture for the placement");
    if (!host_device()) {
        made_state_.store(2, std::memory_order_release);
        return;
    }
    std::optional<Com<ID3D12Resource>> t;
    {
        // (A loaded handle's texture, which rests as a copy source too, never
        // moves.)
        struct Placing {
            bool fits, stays;
            Placing(bool room_only, bool loaded) : fits(room_only), stays(loaded) {
                if (fits) vicious_gpu_texheap_fits_only(1);
                if (stays) vicious_gpu_texheap_stays(1);
            }
            ~Placing() {
                if (fits) vicious_gpu_texheap_fits_only(0);
                if (stays) vicious_gpu_texheap_stays(0);
            }
        } const placing(room_only, rest != SHADER_READ);
        t = resource_placed_host_texture(title.data());
    }
    if (!t || !*t) {
        if (room_only) return;
        g_not_made.fetch_add(1, RELAXED);
        made_state_.store(2, std::memory_order_release);
        return;
    }
    Com<ID3D12Resource> made = std::move(*t);
    const D3D12_RESOURCE_DESC m = made->GetDesc();
    uint64_t room[2];
    vicious_gpu_host_room(&m, nullptr, 0, room);
    const uint64_t bytes = room[0];
    // What the footprints go by (`texevents_footprints`).
    const D3D12_RESOURCE_DESC& d = desc;
    const bool unlike = m.Dimension != d.Dimension || m.Width != d.Width || m.Height != d.Height ||
                        m.DepthOrArraySize != d.DepthOrArraySize || m.MipLevels != d.MipLevels || m.Format != d.Format ||
                        m.SampleDesc.Count != d.SampleDesc.Count;
    if (unlike && g_made_unlike.fetch_add(1, RELAXED) == 0)
        logf(Level::Error, TEXEVENTS_TARGET,
             "texture events: a host texture was made with another description than the one its levels' "
             "footprints were worked out from (said once; counted) made={} described={}",
             desc_text(m), desc_text(d));
    g_alive[0].fetch_add(1, RELAXED);
    g_alive[1].fetch_add(bytes, RELAXED);
    auto& sized = g_alive_by[texevents_size_class(bytes)];
    sized[0].fetch_add(1, RELAXED);
    sized[1].fetch_add(bytes, RELAXED);
    g_made[kind].fetch_add(1, RELAXED);
    g_made_by[size_t(by)].fetch_add(1, RELAXED);
    made_texture_ = std::move(made);
    made_bytes_ = bytes;
    made_state_.store(1, std::memory_order_release);
}

namespace {
// Lets go of a lock taken, however the block is left.
struct SrwHeld {
    SRWLOCK& lock;
    ~SrwHeld() { ReleaseSRWLockExclusive(&lock); }
};
}  // namespace

ID3D12Resource* TexHosted::texture(TexMaker by) {
    if (not_made_yet()) {
        AcquireSRWLockExclusive(&making_);
        const SrwHeld held{making_};
        if (not_made_yet()) make_now(by, false);
    }
    return made();
}

ID3D12Resource* TexHosted::texture_if_room(TexMaker by) {
    if (not_made_yet() && TryAcquireSRWLockExclusive(&making_)) {
        const SrwHeld held{making_};
        if (not_made_yet()) make_now(by, true);
    }
    return made();
}

ID3D12Resource* TexHosted::made() const {
    return made_state_.load(std::memory_order_acquire) == 1 ? made_texture_.get() : nullptr;
}

std::optional<uint64_t> TexHosted::bytes() const {
    if (made_state_.load(std::memory_order_acquire) != 1) return std::nullopt;
    return made_bytes_;
}

void TexHosted::enter() {
    entries.fetch_add(1, RELAXED);
    left.store(false, RELAXED);
}

void TexHosted::leave() {
    if (entries.fetch_sub(1, RELAXED) <= 1) {
        entries.store(0, RELAXED);
        left.store(true, RELAXED);
    }
}

void TexHosted::set_sent(uint64_t number) {
    uint64_t none = 0;
    sent.compare_exchange_strong(none, number, RELAXED, RELAXED);
    ready_.store(true, RELAXED);
}

bool TexHosted::copied_before_any_reader() const {
    const uint64_t s = sent.load(RELAXED);
    return s != 0 && finished_now() + 1 >= s;
}

TexHosted::~TexHosted() {
    // (One that left before any needed it was never made.)
    if (made_state_.load(std::memory_order_acquire) != 1) return;
    const uint64_t b = made_bytes_;
    g_alive[0].fetch_sub(1, RELAXED);
    g_alive[1].fetch_sub(b, RELAXED);
    auto& by = g_alive_by[texevents_size_class(b)];
    by[0].fetch_sub(1, RELAXED);
    by[1].fetch_sub(b, RELAXED);
    g_retired[kind].fetch_add(1, RELAXED);
    // A running submission may still read it, and a list not yet run name it
    // (a piece of a heap of placed textures).
    vicious_gpu_retire_resource_as(b, made_texture_.detach());
}

TexHostedCounts texevents_hosted_counts() {
    TexHostedCounts out;
    out.alive = g_alive[0].load(RELAXED);
    out.alive_bytes = g_alive[1].load(RELAXED);
    for (size_t i = 0; i < g_alive_by.size(); i++)
        out.by_size[i] = {g_alive_by[i][0].load(RELAXED), g_alive_by[i][1].load(RELAXED)};
    for (size_t i = 0; i < 4; i++) {
        out.made[i] = g_made[i].load(RELAXED);
        out.retired[i] = g_retired[i].load(RELAXED);
    }
    for (size_t i = 0; i < 3; i++) out.made_by[i] = g_made_by[i].load(RELAXED);
    out.not_made = g_not_made.load(RELAXED);
    out.made_unlike = g_made_unlike.load(RELAXED);
    return out;
}

int32_t texevents_shader_read() { return SHADER_READ; }

}  // namespace vicious::gpu::resource

// ======================================================================== the registry, the queue, the reads

namespace vicious::gpu::resource {

namespace {

// Events numbered in their order: an entry carries its last event's
// number, so a doubt about an entry is settled by a later event at its
// address (a new number there), whatever texture that event made.
std::atomic<uint64_t> g_serial{1};

std::mutex g_registry_lock;
TexRegistry g_registry;

// One event at a time: its registry decision, host texture and upload.
std::mutex g_event_lock;

// A queued upload's bytes. The title leaves the memory a view names as it
// is from the view's write to the memory's release (on the console the GPU
// reads it there at every draw), so the bytes need not be read inside the
// title's call: the texture thread reads and detiles them (`read_late`),
// or the drain that reaches the upload first. A release of the memory
// marks the upload (`release`, before the memory goes): a read that ends
// after the mark is thrown away, and none starts.
enum class LateBytes : uint8_t {
    // Not read yet.
    Waiting,
    // One thread is reading them.
    Reading,
    // In upload memory (the buffer and the offset in it; none: they could
    // not be detiled, no copy), with the bytes counted against the bound.
    Read,
    // The drain found no upload memory for them: they wait for the next one.
    Refused,
    // Their memory was released first: no copy, only the move to the
    // shader-read state.
    Dropped,
};

// An upload whose bytes are read after the event (`LateBytes`).
struct Late {
    TexHostedRef hosted;
    const TexShape* shape = nullptr;
    uint64_t address = 0;
    std::mutex lock;
    LateBytes state = LateBytes::Waiting;
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    uint64_t counted = 0;
    // Told when a read ends or the upload is dropped (a drain waits for a
    // read the texture thread is in).
    std::condition_variable settled;
};
using LateRef = std::shared_ptr<Late>;

LateRef late_new(TexHostedRef hosted, const TexShape* shape, uint64_t address) {
    auto late = std::make_shared<Late>();
    late->hosted = std::move(hosted);
    late->shape = shape;
    late->address = address;
    return late;
}

// An upload waiting for a drain, and the frame its event came in.
struct Pending {
    LateRef late;
    uint64_t frame = 0;
};

// Upload memory the registry's copies are cut from, so that an event does
// not make a buffer of its own: a buffer of ARENA_BYTES, its mapping, and
// the bytes cut from it. A drain's copies are recorded before the arena's
// next cut, and the list holds the buffer until it has run.
struct UploadArena {
    Com<ID3D12Resource> buffer;
    uint8_t* data = nullptr;
    uint64_t used = 0;
};

// Upload memory a cut lacks (`cut`): a buffer of its own of that many
// bytes, or a new arena.
struct Want {
    bool arena = false;
    uint64_t len = 0;
};

// Upload memory made for a `Want`, with no lock held (`make_upload`).
struct UploadMade {
    bool arena = false;
    Com<ID3D12Resource> buffer;
    uint8_t* data = nullptr;
};

// Uploads in event order, the slots the events wrote, and slots to make
// null; drained at each submission.
struct UploadQueue {
    std::vector<Pending> uploads;
    // Title slots the events wrote, to make at the drain.
    std::vector<uint64_t> mirrors;
    // Title slots showing a texture whose levels with bytes changed, made
    // again at the drain after its copy (`filled_read`).
    std::vector<uint64_t> remakes;
    // Title slots to make null at the drain if their host slot still shows
    // that texture (its memory was released).
    std::vector<std::pair<uint64_t, TexHostedRef>> unbind;
    // Upload bytes waiting.
    uint64_t bytes = 0;
    std::optional<UploadArena> arena;
    // Full arenas kept to be cut from again once
    // nothing holds a piece of them (at most KEPT_ARENAS).
    std::vector<UploadArena> kept;
    // Uploads into title texture objects' host copies (the video planes),
    // in event order, their bytes taken at the event (`texevents_take_objects`).
    std::vector<TexObjectUpload> objects;
};

std::mutex g_queue_lock;
UploadQueue g_queue;
// Whether `objects` holds any (written under the lock): each submission asks,
// and only the video planes put any there.
std::atomic<bool> g_objects_wait{false};

template <typename F>
auto with_queue(F&& f) {
    std::lock_guard g(g_queue_lock);
    return f(g_queue);
}

// The upload memory `want` asks for. Called with no lock held: a creation
// is a driver call.
std::optional<UploadMade> make_upload(const Want& want) {
    if (!host_device()) return std::nullopt;
    // After a refusal the host is left alone for a moment: what the card has
    // read comes back by itself (`kept_free`).
    static std::atomic<int64_t> refused{0};
    const auto now_ms = [] {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
    };
    if (const int64_t at = refused.load(RELAXED); at != 0 && now_ms() - at < REFUSED_REST_MS) return std::nullopt;
    void* buffer = nullptr;
    uint8_t* data = nullptr;
    const uint64_t len = want.arena ? ARENA_BYTES : want.len;
    if (vicious_gpu_upload_buffer(UPLOAD_POOL, len, &buffer, &data) == 0 || !buffer) {
        refused.store(now_ms(), RELAXED);
        return std::nullopt;
    }
    UploadMade made{want.arena, Com<ID3D12Resource>(static_cast<ID3D12Resource*>(buffer)), data};
    if (want.arena) name_host(made.buffer.get(), [] { return std::string("texture events' upload memory"); });
    return made;
}

// What a cut gave: the cut and the memory not used any more; or the memory
// it lacks (`want`, with no cut).
struct CutOut {
    std::optional<TexCut> cut;
    std::optional<UploadMade> spare;
    Want want;
};

// A kept arena that nothing holds a piece of any
// more, taken out of the kept ones to be cut from again from its start. A
// piece holds its arena until the copy out of it has run (the submission
// that sends it retires it) or it is dropped, so an arena held by the queue
// alone is one the card no longer reads.
std::optional<UploadArena> kept_free(UploadQueue& q) {
    for (size_t i = 0; i < q.kept.size(); i++) {
        if (vicious_gpu_upload_unshared(q.kept[i].buffer.get()) == 0) continue;
        UploadArena a = std::move(q.kept[i]);
        q.kept.erase(q.kept.begin() + ptrdiff_t(i));
        a.used = 0;
        return a;
    }
    return std::nullopt;
}

// `len` bytes of upload memory on PLACEMENT, cut from the arena, or what
// must be made first. `made`, memory made for an earlier `Want` of the same
// `len`: a buffer of its own is taken; an arena replaces the current one
// only if that still lacks room. What is not used any more (the made
// arena, or the one it replaced) is handed back, to be let go after the
// lock. A full arena is kept instead (while
// fewer than KEPT_ARENAS are), and a kept one nothing holds any more is cut
// from again before a new one is asked for.
CutOut cut(UploadQueue& q, uint64_t len, std::optional<UploadMade> made) {
    CutOut out;
    if (len > OWN_UPLOAD) {
        if (made && !made->arena) {
            out.cut = TexCut{std::move(made->buffer), 0, made->data};
            return out;
        }
        out.spare = std::move(made);
        out.want = Want{false, len};
        return out;
    }
    len = round_up(len, PLACEMENT);
    if (!q.arena || q.arena->used + len > ARENA_BYTES) {
        std::optional<UploadArena> again;
        if (!made) again = kept_free(q);
        if (!again && (!made || !made->arena)) {
            out.spare = std::move(made);
            out.want = Want{true, 0};
            return out;
        }
        if (q.arena) {
            if (q.kept.size() < KEPT_ARENAS) {
                q.kept.push_back(std::move(*q.arena));
            } else {
                out.spare = UploadMade{true, std::move(q.arena->buffer), q.arena->data};
            }
        }
        if (again) {
            q.arena = std::move(*again);
            vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_TEXTURE_AGAIN, 1);
        } else {
            q.arena = UploadArena{std::move(made->buffer), made->data, 0};
            vicious_gpu_upload_queue_count(VICIOUS_GPU_UPLOAD_TEXTURE_NEW, 1);
        }
    } else {
        out.spare = std::move(made);
    }
    UploadArena& a = *q.arena;
    const uint64_t at = a.used;
    a.used += len;
    out.cut = TexCut{a.buffer, at, a.data + at};
    return out;
}

// `len` bytes of upload memory cut under the queue's lock, and `then` run
// on the queue with the cut in the same lock section. `may` decides under
// the lock whether to cut at all (none if not).
//
// The lock protects the queue only: memory to be made (a new arena, or a
// buffer of its own over OWN_UPLOAD) is made with the lock let go
// (`make_upload`), so that the drains are not held up by a creation; then
// the lock is taken again, `may` decided again, and the cut made with the
// new memory, which replaces the arena only if it still lacks room
// (another cut may have made one meanwhile; the spare is let go after the
// lock).
template <typename May, typename Then>
auto upload_then(uint64_t len, May&& may, Then&& then)
    -> std::optional<std::invoke_result_t<Then&, UploadQueue&, TexCut>> {
    Want want;
    {
        std::lock_guard g(g_queue_lock);
        if (!may(g_queue)) return std::nullopt;
        CutOut c = cut(g_queue, len, std::nullopt);
        if (c.cut) return then(g_queue, std::move(*c.cut));
        want = c.want;
    }
    std::optional<UploadMade> made = make_upload(want);
    if (!made) return std::nullopt;
    std::optional<UploadMade> spare;
    std::optional<std::invoke_result_t<Then&, UploadQueue&, TexCut>> r;
    {
        std::lock_guard g(g_queue_lock);
        if (!may(g_queue)) {
            spare = std::move(made);
        } else {
            CutOut c = cut(g_queue, len, std::move(made));
            spare = std::move(c.spare);
            if (c.cut) r = then(g_queue, std::move(*c.cut));
        }
    }
    return r;
}

// The reads of title memory (`texevents_read_runs`).
thread_local std::vector<uint8_t> t_read;

// The starts of the entries whose last read lacked levels (`filled_watch`).
std::mutex g_lacking_lock;
std::set<uint64_t> g_lacking;
// The last of them looked at: a pass goes on after it, so that every one has its turn.
uint64_t g_looked = 0;
// Since the start: reads that lacked levels, slots made again for a change
// of the first level with bytes, reads again for levels come since.
std::array<std::atomic<uint64_t>, 3> g_filled{};

void send_late(const LateRef& late);

// After `late`'s read (`read_late`), whose texture noted `before` as its
// first level with bytes at the read before: one that lacks levels is
// watched, and if the level its views start at changed, the slots showing
// it are made again at the drain that sends this copy (the view's kept
// copies end, `descriptor::stage::left`).
void filled_read(const Late& late, uint32_t before) {
    const uint32_t held = late.shape->held, end = late.shape->base + late.shape->levels;
    const uint32_t now = late.hosted->present.load(RELAXED);
    if (now != held) {
        {
            std::lock_guard g(g_lacking_lock);
            g_lacking.insert(late.address);
        }
        const uint64_t n = g_filled[0].fetch_add(1, RELAXED) + 1;
        if (std::has_single_bit(n))
            logf(Level::Info, TEXEVENTS_TARGET,
                 "textures: a read found levels without bytes; its views start at the first level with bytes"
                 "                  (said at powers of two) reads={} remade={} read_again={} "
                 "address={:#x} held={} first_with_bytes={}",
                 n, g_filled[1].load(RELAXED), g_filled[2].load(RELAXED), late.address, held, now);
    }
    if (texevents_shown_from_levels(held, before, end) == texevents_shown_from_levels(held, now, end)) return;
    std::vector<uint64_t> slots = texevents_slots_showing(late.address);
    vicious_gpu_stage_left(late.address, late.address + 1);
    g_filled[1].fetch_add(slots.size(), RELAXED);
    with_queue([&](UploadQueue& q) { q.remakes.insert(q.remakes.end(), slots.begin(), slots.end()); });
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: the levels an entry shows were not all there at its read
// (`missing` bytes of them, read as zeros): counted, and followed until a
// later event at the address or the entry's release (DOUBT_NOT_THERE), so
// the report says how long such zeros were shown. Called with the
// registry's lock held.
void not_there(const TexRegistry& r, std::pair<uint64_t, uint64_t> entry, const TexShape& shape, uint64_t missing,
               bool at_drain, uint64_t frame) {
    if (missing == 0) return;
    texevents_add(AT_MISSING_READS, 1);
    texevents_add(AT_MISSING_BYTES, missing);
    uint64_t shown = 0;
    for (const TexRun& run : shape.runs) shown += run.second;
    std::string seen = std::format("{:#x} of the {:#x} bytes of its shown levels not there at its {} read", missing,
                                   shown, at_drain ? "drain's" : "event's");
    static std::atomic<uint64_t> said{0};
    if (said.fetch_add(1, RELAXED) < 16)
        logf(Level::Warn, TEXEVENTS_TARGET,
             "texture events: the levels an entry shows were not all there at its read (zeros shown until a later "
             "event at its address or its release; followed) entry={} seen={}",
             texevents_described(r, entry.first, frame), seen);
    texevents_follow(DOUBT_NOT_THERE, entry, std::nullopt, frame, std::move(seen));
}
#endif

// Reads and detiles `late`'s bytes unless that is done, being done by the
// other reader (a drain then waits for it) or of no use any more.
// `by_drain`: a drain reads what the texture thread has not reached; the
// texture thread leaves an upload over the upload bound to the drain.
void read_late(Late& late, bool by_drain) {
    {
        std::unique_lock g(late.lock);
        while (by_drain && late.state == LateBytes::Reading) late.settled.wait(g);
        if (late.state != LateBytes::Waiting) return;
        late.state = LateBytes::Reading;
    }
    VICIOUS_GPU_ZONE("texture events: detile");
    [[maybe_unused]] const auto began = std::chrono::steady_clock::now();
    // A read that ends by an exception is given back: the drain's turn, then the
    // next drain's, and those that wait for it go on. What it was counted with
    // goes out of the bound again.
    struct Claim {
        Late& late;
        const bool by_drain;
        uint64_t charged = 0;
        // Until it is settled: after that another reader can have it.
        bool held = true;
        ~Claim() {
            if (!held) return;
            {
                std::lock_guard g(late.lock);
                if (late.state == LateBytes::Reading) late.state = by_drain ? LateBytes::Refused : LateBytes::Waiting;
            }
            late.settled.notify_all();
            if (charged != 0) with_queue([&](UploadQueue& q) { q.bytes = sat_sub(q.bytes, charged); });
        }
    } claim{late, by_drain};
    // No lock is held over the read: a release marks the upload and goes on.
    auto settle = [&](LateBytes to, Com<ID3D12Resource> buffer, uint64_t offset, uint64_t counted) {
        bool kept;
        {
            std::lock_guard g(late.lock);
            kept = late.state == LateBytes::Reading;
            if (kept) {
                late.state = to;
                late.buffer = std::move(buffer);
                late.offset = offset;
                late.counted = counted;
            }
            claim.held = false;
        }
        late.settled.notify_all();
        return kept;
    };
    // The host texture, if no slot needed it yet: here, on the texture
    // thread, for nearly every one. One the host has no memory for has no
    // copy, and its entry leaves: its views read null.
    if (!late.hosted->texture(by_drain ? TexMaker::Drain : TexMaker::Thread)) {
        if (settle(LateBytes::Read, Com<ID3D12Resource>(), 0, 0)) {
            texevents_add(AT_REFUSED, 1);
            bool gone;
            {
                TexRegistryLock r;
                auto it = r->entries.find(late.address);
                gone = it != r->entries.end() && it->second.hosted.get() == late.hosted.get();
                if (gone) r->unplace(late.address);
            }
            if (gone) told(late.address);
        }
        return;
    }
    const TexFootprints* f = late.shape->footprints(late.hosted->desc);
    std::optional<TexCut> memory;
    if (f)
        memory = upload_then(
            f->total,
            [&](const UploadQueue& q) { return by_drain || q.bytes == 0 || q.bytes + f->total <= UPLOAD_BOUND; },
            [&](UploadQueue& q, TexCut c) {
                if (!by_drain) q.bytes += f->total;
                return c;
            });
    if (!f || !memory) {
        // No upload memory: the drain's turn, then the next drain's.
        settle(!by_drain ? LateBytes::Waiting : f ? LateBytes::Refused : LateBytes::Read, Com<ID3D12Resource>(), 0, 0);
        return;
    }
    if (!by_drain) claim.charged = f->total;
    uint64_t missing = 0;
    const uint8_t* tiled = texevents_read_runs(late.address, late.shape->size, late.shape->runs,
                                               by_drain ? TexReader::Drain : TexReader::Thread, &missing);
#ifdef VICIOUS_DIAGNOSTICS
    const std::array<uint8_t, 32> hash = texevents_hash_runs(tiled, late.shape->runs);
#endif
    const vicious_tex_view_t v = late.shape->layout.view();
    const bool detiled =
        texture_detile_into(&v, tiled, late.shape->size, memory->data, f->parts.data(), f->parts.size());
    const uint64_t counted = by_drain ? 0 : f->total;
    if (!settle(LateBytes::Read, detiled ? std::move(memory->buffer) : Com<ID3D12Resource>(), memory->offset,
                counted)) {
        // Released while it was read: the bytes may be anything.
        texevents_add(AT_READ_RELEASED, 1);
        return;
    }
#ifdef VICIOUS_DIAGNOSTICS
    texevents_add(by_drain ? AT_DRAIN_READ_US : AT_LATE_US,
                  uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() -
                                                                                 began)
                               .count()));
#endif
    if (!detiled) {
        texevents_add(AT_NOT_DETILED, 1);
        return;
    }
    texevents_add(by_drain ? AT_BYTES_AT_DRAIN : AT_BYTES_AT_EVENT, f->total);
    if (by_drain) texevents_add(AT_DEFERRED, 1);
    const uint32_t before = late.hosted->read_for_copy(late.address, *late.shape, missing);
    filled_read(late, before);
#ifdef VICIOUS_DIAGNOSTICS
    TexRegistryLock r;
    auto it = r->entries.find(late.address);
    if (it != r->entries.end() && it->second.hosted.get() == late.hosted.get()) {
        it->second.hash = hash;
        not_there(*r, {late.address, it->second.serial}, *late.shape, missing, by_drain, frame_now());
    }
#endif
}

// `read_late`, where a read that fails (no memory for it) is left to the next
// one that asks for it, and said.
void read_or_leave(Late& late, bool by_drain) {
    try {
        read_late(late, by_drain);
    } catch (const std::exception& e) {
        static std::atomic<uint64_t> times{0};
        const uint64_t n = times.fetch_add(1, RELAXED) + 1;
        if (std::has_single_bit(n))
            logf(Level::Warn, TEXEVENTS_TARGET,
                 "texture events: a texture's bytes could not be read ({}), read again at the next drain: {} so far", e.what(), n);
    }
}

// The texture thread's hand-over: uploads in the order sent.
struct LateChannel {
    std::mutex lock;
    std::condition_variable wake;
    std::deque<LateRef> items;
};

// Hands `late` to the texture thread, started at the first one. Without
// the thread the drain reads it.
void send_late(const LateRef& late) {
    static LateChannel* const channel = []() -> LateChannel* {
        auto* c = new LateChannel();
        try {
            std::thread([c] {
                SetThreadDescription(GetCurrentThread(), L"vicious-textures");
                vicious_gpu_layer_thread_starts();
                for (;;) {
                    LateRef next;
                    {
                        std::unique_lock g(c->lock);
                        c->wake.wait(g, [&] { return !c->items.empty(); });
                        next = std::move(c->items.front());
                        c->items.pop_front();
                    }
                    read_or_leave(*next, false);
                }
            }).detach();
            return c;
        } catch (const std::system_error& e) {
            logf(Level::Warn, TEXEVENTS_TARGET,
                 "texture events: no texture thread, the drains read the textures' bytes: {}", e.what());
            delete c;
            return nullptr;
        }
    }();
    if (!channel) return;
    {
        std::lock_guard g(channel->lock);
        channel->items.push_back(late);
    }
    channel->wake.notify_one();
}

// Every WATCH_FRAMES frames (at a drain): the entries whose last read
// lacked levels are looked at again, WATCH_EACH at a time and round all of
// them, and one with more levels there now is read again, as an event of the
// same view would (`texevents_placed`).
void filled_watch() {
    static std::atomic<uint64_t> last{0};
    const uint64_t frame = frame_now();
    uint64_t was = last.load(RELAXED);
    if (frame < was + WATCH_FRAMES || !last.compare_exchange_strong(was, frame, RELAXED, RELAXED)) return;
    std::vector<uint64_t> addresses;
    {
        std::lock_guard g(g_lacking_lock);
        const size_t each = std::min(g_lacking.size(), g_lacking.size() > 2 * WATCH_EACH ? WATCH_MOST : WATCH_EACH);
        addresses.reserve(each);
        for (auto it = g_lacking.upper_bound(g_looked); addresses.size() < each; ++it) {
            if (it == g_lacking.end()) it = g_lacking.begin();
            addresses.push_back(*it);
        }
    }
    if (addresses.empty()) return;
    const auto began = std::chrono::steady_clock::now();
    uint64_t looked = 0;
    size_t n = 0;
    std::vector<uint64_t> done;
    for (uint64_t address : addresses) {
        if (++n % 32 == 0 && std::chrono::steady_clock::now() - began >= WATCH_TIME) break;
        looked = address;
        const TexShape* shape = nullptr;
        TexHostedRef hosted;
        {
            TexRegistryLock r;
            if (auto it = r->entries.find(address); it != r->entries.end()) {
                shape = it->second.shape;
                hosted = it->second.hosted;
            }
        }
        if (!hosted) {
            done.push_back(address);
            continue;
        }
        const uint32_t present = hosted->present.load(RELAXED);
        if (present == shape->held) {
            done.push_back(address);
            continue;
        }
        // (Not read yet, or a read queued: that read notes the levels.)
        if (present == TEXEVENTS_NEVER_READ || hosted->queued.load(RELAXED) > 0) continue;
        if (texevents_complete_from(address, *shape) >= present) continue;
        std::lock_guard one(g_event_lock);
        TexRegistryLock r;
        auto it = r->entries.find(address);
        if (it == r->entries.end() || it->second.hosted.get() != hosted.get()) continue;
        g_filled[2].fetch_add(1, RELAXED);
        hosted->queued.fetch_add(1, RELAXED);
        LateRef late = late_new(hosted, shape, address);
        with_queue([&](UploadQueue& q) { q.uploads.push_back(Pending{late, frame}); });
        send_late(late);
    }
    std::lock_guard g(g_lacking_lock);
    g_looked = looked;
    for (uint64_t a : done) g_lacking.erase(a);
}

// Slots noted at most (TexRegistry::note_creation); past it the notes start
// again.
constexpr size_t CREATION_MOST = size_t(1) << 16;
// Slots noted, made again, and times the notes started again, since the
// start.
std::atomic<uint64_t> g_creation[3];

}  // namespace

// ---------------------------------------------------------------- the registry

// How many of the registry's notes by slot (`by_handle`, `lingering`,
// `creation_of`) there are now for the slots of a place (slots that share one
// are told apart by the registry): counted with the registry locked, up before
// a note goes in and down after it is out. A slot whose place has none is in
// no map, and the threads that say it shows no texture need no turn at the
// registry.
constexpr size_t SLOT_PLACES = size_t(1) << 20;
std::array<std::atomic<uint8_t>, SLOT_PLACES> g_slot_notes{};
// The same of the slots freed and held (`g_freed`).
constexpr size_t FREED_PLACES = size_t(1) << 14;
std::array<std::atomic<uint16_t>, FREED_PLACES> g_freed_notes{};

static uint64_t slot_mixed(uint64_t handle) { return (handle >> 5) * 0x9E37'79B9'7F4A'7C15ull; }
static std::atomic<uint8_t>& slot_notes(uint64_t handle) { return g_slot_notes[size_t(slot_mixed(handle) >> 44)]; }
static std::atomic<uint16_t>& freed_notes(uint64_t handle) { return g_freed_notes[size_t(slot_mixed(handle) >> 50)]; }

static void slot_known(uint64_t handle) { slot_notes(handle).fetch_add(1, std::memory_order_release); }
static void slot_left(uint64_t handle, size_t notes) {
    if (notes != 0) slot_notes(handle).fetch_sub(uint8_t(notes), std::memory_order_release);
}
static bool slot_unknown(uint64_t handle) { return slot_notes(handle).load(std::memory_order_acquire) == 0; }

TexRegistryLock::TexRegistryLock() : g_(lock_soon(g_registry_lock)), r_(&g_registry) {}

void TexRegistry::show(uint64_t handle, const vicious_gpu_view_words& view, const TexFound& found, TexHostedRef& gone) {
    forget_creation(handle);
    if (!found.hosted || found.miss >= 0 || view.kind != VICIOUS_GPU_VIEW_PLACED || !view.resource || !view.desc) {
        forget_slot(handle);
        note_creation(handle, view, found);
        return;
    }
    const uint64_t at = view_address(view.desc);
    // The slot shows a texture at the same address (its levels came or went):
    // its notes stay where they are.
    if (auto it = by_handle.find(handle); it != by_handle.end() && it->second.address == at)
        if (auto slots = by_address.find(at); slots != by_address.end())
            for (auto& [h, hosted] : slots->second)
                if (h == handle) {
                    slot_left(handle, lingering.erase(handle));
                    TexShown& s = it->second;
                    s.key = resource_placed_desc_key(view.resource);
                    std::copy(view.desc, view.desc + 10, s.view.begin());
                    s.on = found.hosted.get();
                    gone = std::exchange(hosted, found.hosted);
                    return;
                }
    forget_slot(handle);
    TexShown s;
    s.address = at;
    s.key = resource_placed_desc_key(view.resource);
    std::copy(view.desc, view.desc + 10, s.view.begin());
    s.on = found.hosted.get();
    slot_known(handle);
    if (!by_handle.insert_or_assign(handle, s).second) slot_left(handle, 1);
    by_address[at].emplace_back(handle, found.hosted);
}

void TexRegistry::forget_slot(uint64_t handle) {
    slot_left(handle, lingering.erase(handle));
    auto it = by_handle.find(handle);
    if (it == by_handle.end()) return;
    const uint64_t at = it->second.address;
    by_handle.erase(it);
    slot_left(handle, 1);
    if (auto slots = by_address.find(at); slots != by_address.end()) {
        auto& v = slots->second;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const auto& p) { return p.first == handle; }), v.end());
        if (v.empty()) by_address.erase(slots);
    }
}

// The console's slot names the handle's memory and shows the levels once
// they are loaded, written again or not; ours read null until the title's
// next write of the slot, a copy or a bind, and a program that picks its
// textures by index has no bind. So the slot is noted under the handle, and
// the drain that sends the handle's first texture makes it again with the
// slots that show the handle (`texevents_slots_showing`, Host::mips_send),
// under `texevents_hold` as they are. A slot written since is noted anew or
// not at all (`show`).
void TexRegistry::note_creation(uint64_t handle, const vicious_gpu_view_words& view, const TexFound& found) {
    if (found.miss != TEX_MISS_CREATION || !placed_shader(view)) return;
    // Handles that never got a texture leave their notes behind: bounded.
    if (creation_of.size() >= CREATION_MOST) {
        creation.clear();
        for (const auto& noted : creation_of) slot_left(noted.first, 1);
        creation_of.clear();
        g_creation[2].fetch_add(1, RELAXED);
    }
    const uint64_t at = view_address(view.desc);
    creation[at].push_back(handle);
    slot_known(handle);
    if (!creation_of.insert_or_assign(handle, at).second) slot_left(handle, 1);
    g_creation[0].fetch_add(1, RELAXED);
}

void TexRegistry::forget_creation(uint64_t handle) {
    auto it = creation_of.find(handle);
    if (it == creation_of.end()) return;
    const uint64_t at = it->second;
    creation_of.erase(it);
    slot_left(handle, 1);
    if (auto slots = creation.find(at); slots != creation.end()) {
        auto& v = slots->second;
        v.erase(std::remove(v.begin(), v.end(), handle), v.end());
        if (v.empty()) creation.erase(slots);
    }
}

void TexRegistry::forget_creation_range(uint64_t start, uint64_t end) {
    if (creation.empty()) return;
    for (auto it = creation.lower_bound(start); it != creation.end() && it->first < end;) {
        for (uint64_t slot : it->second) slot_left(slot, creation_of.erase(slot));
        it = creation.erase(it);
    }
}

std::vector<uint64_t> TexRegistry::take_creation(uint64_t address) {
    auto node = creation.extract(address);
    if (node.empty()) return {};
    for (uint64_t slot : node.mapped()) slot_left(slot, creation_of.erase(slot));
    return std::move(node.mapped());
}

void TexRegistry::unplace(uint64_t address) {
    remove_entry(address);
    vicious_gpu_stage_left(address, address + 1);
}

void TexRegistry::remove_entry(uint64_t address) {
    if (auto it = entries.find(address); it != entries.end()) {
        TexHostedRef hosted = std::move(it->second.hosted);
        entries.erase(it);
        hosted->leave();
    }
    if (!waiting.empty())
        if (auto w = waiting.find(address); w != waiting.end()) {
            std::vector<TexEntry> gone = std::move(w->second);
            waiting.erase(w);
            for (TexEntry& e : gone) e.hosted->leave();
        }
}

std::vector<uint64_t> TexRegistry::meeting(uint64_t start, uint64_t end) const {
    std::vector<uint64_t> out;
    auto it = entries.lower_bound(start);
    if (it != entries.begin()) {
        auto before = std::prev(it);
        if (before->second.shape->meets(before->first, start, end)) out.push_back(before->first);
    }
    for (; it != entries.end() && it->first < end; ++it) out.push_back(it->first);
    return out;
}

// ---------------------------------------------------------------- reads of title memory

const uint8_t* texevents_read_runs(uint64_t address, size_t size, std::span<const TexRun> runs, TexReader reader,
                                   uint64_t* missing) {
    if (t_read.size() < size) t_read.resize(size, 0);
    uint8_t* bytes = t_read.data();
    uint64_t lacking = 0;
    for (const TexRun& run : runs) {
        const uint64_t at = run.first, len = run.second;
        if (at > size || len > size - at) continue;
        uint8_t* piece = bytes + at;
        const auto* from = reinterpret_cast<const uint8_t*>(uintptr_t(address + at));
        if (!mirror::read_title(from, piece, size_t(len))) {
            texevents_add(AT_UNREADABLE + size_t(reader), 1);
            lacking += sat_sub(len, texture_mapped_bytes(from, size_t(len)));
            // The piecewise copy skips what is not there: zeros first, not
            // the bytes of an earlier read of this thread's.
            std::memset(piece, 0, size_t(len));
            mirror::copy_mapped(piece, from, size_t(len), false, __FILE__, __LINE__);
        }
    }
    if (missing) *missing = lacking;
    return bytes;
}

uint32_t texevents_complete_from(uint64_t address, const TexShape& shape) {
    auto there = [&](std::span<const TexRun> pieces) {
        for (const TexRun& p : pieces)
            if (texture_mapped_bytes(reinterpret_cast<const uint8_t*>(uintptr_t(address + p.first)),
                                     size_t(p.second)) < p.second)
                return false;
        return true;
    };
    const uint32_t end = std::max(shape.layout.l().desc.mips, shape.held + 1);
    for (uint32_t level = shape.held; level < end; level++) {
        std::optional<std::vector<TexRun>> pieces = texevents_runs(shape.layout, level);
        const bool all = pieces ? there(*pieces) : level == shape.held && there(shape.runs);
        if (all) return level;
    }
    return TEXEVENTS_NONE_THERE;
}

// A placed texture whose read found pages of its finer levels not there
// (zeros, black) is shown from the first level whose bytes were all there
// (`find`, `texevents_shown_from_levels`); its slots are made again when that
// level changes (`filled_read`), and its memory is looked at again every
// WATCH_FRAMES frames until all its levels are there, read again once more of
// them are (`filled_watch`).

std::optional<TexCut> texevents_upload_memory(uint64_t len) {
    return upload_then(len, [](const UploadQueue&) { return true; }, [](UploadQueue&, TexCut c) { return c; });
}

void texevents_queue_object(TexObjectUpload upload) {
    with_queue([&](UploadQueue& q) {
        q.objects.push_back(std::move(upload));
        g_objects_wait.store(true, std::memory_order_release);
    });
}

std::pair<size_t, uint64_t> texevents_queue_waiting() {
    return with_queue([](UploadQueue& q) { return std::pair<size_t, uint64_t>{q.uploads.size(), q.bytes}; });
}

std::vector<TexObjectUpload> texevents_take_objects() {
    if (!g_objects_wait.load(std::memory_order_acquire)) return {};
    return with_queue([](UploadQueue& q) {
        g_objects_wait.store(false, std::memory_order_relaxed);
        return std::exchange(q.objects, {});
    });
}

// ---------------------------------------------------------------- events

bool texevents_takes(const vicious_gpu_view_words& view) {
    if (!placed_shader(view) || view.resource[0] == BUFFER) return false;
    const uint64_t a = view_address(view.desc);
    return is_handle(a) || !resource_object_at(a).has_value();
}

void texevents_placed(const vicious_gpu_view_words& view) {
    if (!placed_shader(view)) return;
    const uint32_t* resource = view.resource;
    const uint32_t* desc = view.desc;
    // (Thousands a second while the title streams: the profile's long
    // frames are runs of these.)
    VICIOUS_GPU_ZONE("texture events: a view placed");
    std::lock_guard one(g_event_lock);
    [[maybe_unused]] const auto began = std::chrono::steady_clock::now();
    const uint64_t address = view_address(desc);
    // A mip slot's texture object before its first levels: no memory
    // (`tex_mip_slot_texture_create_unplaced` 0x14501F1A0 views GPU
    // address 0, with 15 levels and 4095 slices, unclamped). The title
    // reads it only after the swap-in gave it a handle and wrote the view
    // again; until then its slot is null.
    if (address == 0) {
        texevents_add(AT_NO_MEMORY, 1);
        return;
    }
    // (A handle's views are `mips::view`'s.)
    if (is_handle(address)) return;
    // A loaded texture of a resource's chunks is at a handle: a view in a
    // resource's chunk is counted (`mips::arena_texture`, must be 0),
    // and served as before.
    if (vicious_gpu_pager_in_arena(size_t(address), 1) != 0)
        vicious_gpu_mips_arena_texture(address, 1, resource);
    const Words key = resource_placed_desc_key(resource);
    const uint32_t first = resource_first_mip(desc, 16);
    const uint64_t serial = g_serial.fetch_add(1, RELAXED);
    const TexShape* shape = shape_of(key.data(), first, false);
    auto refused = [&](size_t count) {
        texevents_add(count, 1);
        {
            TexRegistryLock r;
            r->unplace(address);
        }
        told(address);
    };
    if (!shape) {
        refused(AT_NO_LAYOUT);
        return;
    }
    size_t kind = TEX_NEW;
#ifdef VICIOUS_DIAGNOSTICS
    std::vector<std::pair<uint64_t, uint64_t>> others;
#endif
    {
        TexRegistryLock r;
        if (auto it = r->entries.find(address); it != r->entries.end()) {
            if (it->second.key != key) kind = TEX_OTHER;
            else kind = it->second.first == first ? TEX_AGAIN : TEX_LEVELS;
        }
#ifdef VICIOUS_DIAGNOSTICS
        // Other entries this event's range meets, with their events.
        for (uint64_t a : r->meeting(address, address + std::max(shape->len, uint64_t(1)))) {
            if (a == address) continue;
            if (auto e = r->entries.find(a); e != r->entries.end()) others.emplace_back(a, e->second.serial);
        }
        if (!others.empty()) texevents_add(AT_OVERLAPS, 1);
#endif
    }
    texevents_add(AT_EVENTS + kind, 1);
    // Described here; made by the first that needs it (`TexHosted`). An event
    // at the address, layout and levels of the entry there (a refill) gets a
    // new one too: filled for the first time, its uploads go up on the copy
    // queue beside the card's work (Host::texture_send's first fills), and the
    // views showing the entry are made again on it (`told`); the old one
    // leaves once nothing holds it.
    TexHostedRef hosted(TexHosted::make(*shape, kind));
    if (!hosted || !shape->footprints(hosted->desc)) {
        refused(AT_REFUSED);
        return;
    }
    // (Its bytes are read after this call: `Late`.)
    const uint64_t frame = frame_now();
#ifdef VICIOUS_DIAGNOSTICS
    std::array<uint64_t, VICIOUS_GPU_WRITERS_DEPTH> chain{};
    mirror::writers_title_chain(chain.data(), 16);
#endif
    // (At the big stone: swap, and into the row. All else before or after: whole tribe waits at that stone.)
    const LateRef late = late_new(hosted, shape, address);
    TexHostedRef old;
    {
        TexRegistryLock r;
        hosted->enter();
        TexEntry e;
        e.key = key;
        e.first = first;
        e.serial = serial;
        e.kind = kind;
        e.shape = shape;
        e.hosted = hosted;
#ifdef VICIOUS_DIAGNOSTICS
        e.frame = frame;
        e.chain = chain;
#endif
        if (auto it = r->entries.find(address); it != r->entries.end()) {
            old = std::move(it->second.hosted);
            it->second = std::move(e);
            old->leave();
        } else {
            r->entries.emplace(address, std::move(e));
        }
        // Each overlap is followed until one of the two entries has a later
        // event or leaves; so are shown levels not there at the read.
#ifdef VICIOUS_DIAGNOSTICS
        for (const auto& other : others)
            texevents_follow(DOUBT_OVERLAP, other, std::pair{address, serial}, frame, std::string());
#endif
        // Under the registry's lock: the queue's order is the registry's.
        hosted->queued.fetch_add(1, RELAXED);
        with_queue([&](UploadQueue& q) { q.uploads.push_back(Pending{late, frame}); });
    }
    told(address);
    {
        // (Row was cleared meanwhile: reader sees "dropped", walks on.)
        VICIOUS_GPU_ZONE("texture events: the placement handed to the reader");
        send_late(late);
    }
#ifdef VICIOUS_DIAGNOSTICS
    texevents_add(AT_EVENT_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                            std::chrono::steady_clock::now() - began)
                                            .count()));
#endif
}

// Noted with the record written under the lock every making holds over its
// read of the record and its judgement (`descriptor`
// `event_record`), so a making that reads the record finds it noted, and
// one that reads the record before finds the note before.
void texevents_slot_writing(uint64_t handle, uint64_t key) {
    TexRegistryLock r;
    r->written[handle] = key;
}

void texevents_slot_written(uint64_t handle) {
    with_queue([&](UploadQueue& q) { q.mirrors.push_back(handle); });
}

void texevents_left(const vicious_gpu_view_words& view) {
    if (!placed_shader(view) || view.resource[0] == BUFFER) return;
    const std::optional<ObjectAt> at = resource_object_at(view_address(view.desc));
    if (!at) return;
    if (*at == ObjectAt::HostWritten) texevents_add(AT_LEFT_HOST_WRITTEN, 1);
    if (*at == ObjectAt::Created) texevents_add(AT_LEFT_CREATED, 1);
}

// The textures the title placed in `[base, base + len)`, for the line of
// the allocator whose arena that is (the textures of resources' chunks: a
// mip texture is at a handle, not an address).
std::array<uint64_t, 3> texevents_placed_in(uint64_t base, uint64_t len) {
    auto pages = [](std::pair<uint64_t, uint64_t> run) {
        return sat_sub(run.second & ~uint64_t(0xFFF), (run.first + 0xFFF) & ~uint64_t(0xFFF));
    };
    TexRegistryLock r;
    uint64_t textures = 0, bytes = 0, whole = 0;
    std::optional<std::pair<uint64_t, uint64_t>> run;
    const uint64_t end = base + len < base ? UINT64_MAX : base + len;
    for (auto it = r->entries.lower_bound(base); it != r->entries.end() && it->first < end; ++it) {
        const uint64_t at = it->first;
        const uint64_t to = at + it->second.shape->size;
        textures += 1;
        bytes += it->second.shape->size;
        if (run && at <= run->second) {
            run->second = std::max(run->second, to);
        } else {
            if (run) whole += pages(*run);
            run = std::pair{at, to};
        }
    }
    if (run) whole += pages(*run);
    return {textures, bytes, whole};
}

const TexShape* texevents_handle_shape(const uint32_t* key, uint32_t first) { return shape_of(key, first, true); }

}  // namespace vicious::gpu::resource

// ======================================================================== records, holds, lingers, releases

namespace vicious::gpu::resource {

namespace {

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics, since the last line: copies drained by the frames from
// their event (0, 1, 2, 3-4, 5-8, more), of an entry's first copy and of a
// later one; the most frames; stage binds' picks of a registry texture with
// a copy queued and not drained (its first, a later one), and picks in all.
std::array<std::array<std::atomic<uint64_t>, 6>, 2> g_waits{};
std::atomic<uint64_t> g_wait_most{0};
std::array<std::atomic<uint64_t>, 3> g_picks{};

// Diagnostics, `draw` `readable`: a stage binds `desc` (a placed
// view of the registry's): its levels against those its host texture has
// bytes of (texlevels).
void drawn(const uint32_t* desc, const TexEntry& e) {
    const uint32_t mips = e.shape->layout.l().desc.mips;
    const uint32_t first = resource_first_mip(desc, 16);
    const uint32_t end = desc[5] == UINT32_MAX
                             ? mips
                             : uint32_t(std::min<uint64_t>(uint64_t(first) + desc[5], uint64_t(mips)));
    const uint32_t held = e.shape->held;
    const uint32_t shown = std::max(first, held);
    const uint32_t present = e.hosted->present.load(RELAXED);
    size_t kind;
    if (present == TEXEVENTS_NEVER_READ)
        kind = e.hosted->ready() ? TEXLEVELS_NEVER : TEXLEVELS_NOT_DRAINED;
    else if (present > shown)
        kind = TEXLEVELS_MISSING;
    else if (e.hosted->ready())
        kind = TEXLEVELS_FULL;
    else
        kind = TEXLEVELS_NOT_DRAINED;
    if (!texlevels_bound(kind, first < held)) return;
    const ResourceDesc d = desc_of_words(e.key.data());
    vicious_gpu_texlevels_tex tex{};
    tex.address = view_address(desc);
    tex.bytes = e.shape->len;
    tex.width = d.width;
    tex.height = d.height;
    tex.slices = d.depth_or_array_size;
    tex.mips = d.mip_levels;
    tex.format = d.format;
    tex.registry = 1;
    texlevels_row(kind, first < held, tex, first, end, held, present);
}
#endif

TexFound found_none(int32_t miss, int32_t count) {
    TexFound f;
    f.miss = miss;
    f.count = count;
    return f;
}

// `texevents_lookup`, in the registry as it stands under its lock.
// `at`: the entry at the view's address with its description, if there is one.
TexFound find(const TexRegistry& r, const vicious_gpu_view_words& view, const TexEntry** at = nullptr) {
    if (!placed_shader(view)) return found_none(TEX_MISS_OTHER, -1);
    const uint32_t* desc = view.desc;
    const uint64_t address = view_address(desc);
    if (address == 0) return found_none(TEX_MISS_NO_MEMORY, -1);
    const Words key = resource_placed_desc_key(view.resource);
    auto it = r.entries.find(address);
    if (it == r.entries.end()) {
        if (is_handle(address)) return found_none(TEX_MISS_CREATION, int32_t(AT_CREATION_NULL));
        return found_none(TEX_MISS_NO_ENTRY, int32_t(AT_NO_TEXTURE_NONE));
    }
    const TexEntry& e = it->second;
    if (e.key != key) return found_none(TEX_MISS_OTHER, int32_t(AT_NO_TEXTURE_OTHER));
    if (at) *at = &e;
    const bool clamped = e.first != resource_first_mip(desc, 16);
    std::array<uint32_t, 10> words;
    std::copy(desc, desc + 10, words.begin());
    const uint32_t held = texevents_shown_from_levels(e.shape->held, e.hosted->present.load(RELAXED), e.shape->base + e.shape->levels);
    // (A view with no levels, multisampled, is left as it was where it held all.)
    if (held > 0 && !texevents_from_level(words.data(), e.shape->base, held, e.shape->levels) && e.shape->held > 0) {
        TexFound f = found_none(TEX_MISS_OTHER, int32_t(AT_NO_TEXTURE_OTHER));
        f.clamped = clamped;
        return f;
    }
    TexFound f;
    f.hosted = e.hosted;
    f.words = words;
    f.clamped = clamped;
    return f;
}

// A title slot whose host slot keeps showing the texture it showed
// (`texevents_hold`).
struct SlotHeld {
    // The record it is held from (the key `descriptor::host`'s
    // `made` has for it) and the texture that record shows.
    uint64_t key = 0;
    TexHostedRef hosted;
    // Submissions started and the frame when the hold began.
    uint64_t started = 0;
    uint64_t frame = 0;
    // The drain is making it now (`texevents_due`).
    bool due = false;
    // It showed nothing when the hold began: its making once the copy runs
    // first is its flip, as the others' is.
    bool nothing = false;
};

std::mutex g_held_lock;
std::map<uint64_t, SlotHeld> g_held;
// How many `g_held` has: with none, a making does not take its lock.
std::atomic<uint64_t> g_holding{0};
#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics, since the last line: the most submissions and frames a slot
// was held for.
std::array<std::atomic<uint64_t>, 2> g_held_most{};
#endif

// Counted as a flip.
void flipped([[maybe_unused]] const SlotHeld& h) {
    texevents_add(AT_FLIPS, 1);
#ifdef VICIOUS_DIAGNOSTICS
    const uint64_t subs = sat_sub(started_now(), h.started);
    const uint64_t frames = sat_sub(frame_now(), h.frame);
    texevents_add(AT_HELD_SUBMISSIONS, subs);
    texevents_add(AT_HELD_FRAMES, frames);
    uint64_t was = g_held_most[0].load(RELAXED);
    while (was < subs && !g_held_most[0].compare_exchange_weak(was, subs, RELAXED)) {
    }
    was = g_held_most[1].load(RELAXED);
    while (was < frames && !g_held_most[1].compare_exchange_weak(was, frames, RELAXED)) {
    }
#endif
}

void given_up(size_t why) { texevents_add(AT_GIVEN_UP + why, 1); }

// The hold of the slot at `handle`, taken out (under `g_held_lock`).
std::optional<SlotHeld> held_remove(uint64_t handle) {
    auto it = g_held.find(handle);
    if (it == g_held.end()) return std::nullopt;
    SlotHeld h = std::move(it->second);
    g_held.erase(it);
    g_holding.fetch_sub(1, RELAXED);
    return h;
}

// Whether a write that shows `fresh` in a slot now comes before every list
// that can read the slot is ordered after its copy: none if not; else
// whether nothing runs on the card (the copy not sent yet, every
// submission started has finished).
std::optional<bool> exposure(const TexHosted& fresh) {
    if (fresh.copied_before_any_reader()) return std::nullopt;
    return finished_now() >= started_now();
}

// Counts a write that came while a list could run before the copy (a
// making or a hold begun), apart when nothing ran.
void exposed(size_t cls, std::optional<bool> early) {
    if (!early) return;
    texevents_add(*early ? AT_IDLE + cls : AT_EXPOSED + cls, 1);
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: the first submission whose lists `fresh`'s copy goes ahead
// of: its drain's, or the next one if it has not been drained.
uint64_t copy_before(const TexHosted& fresh) {
    const uint64_t sent = fresh.sent.load(RELAXED);
    return sent == 0 ? started_now() + 1 : sent;
}
#endif

// Slots that show a texture whose memory the title released: the
// submission whose lists were the last sent when the drain heard of it,
// the frame then, the slot and the texture.
struct Lingering {
    uint64_t number = 0;
    uint64_t frame = 0;
    uint64_t handle = 0;
    TexHostedRef hosted;
};
std::mutex g_linger_lock;
std::vector<Lingering> g_linger;
std::atomic<uint64_t> g_lingering{0};

// A title slot the title freed (`texevents_slot_freed`) while it showed a
// texture of the registry or a released one: its host slot keeps showing
// that texture (`texevents_freed_held`) until `slotfree` gives the
// slot back to the title's pool (`texevents_slot_returning`).
struct SlotFreed {
    // Submissions started and the frame at the free.
    uint64_t began = 0;
    uint64_t frame = 0;
    // The texture the slot shows, kept alive while it does.
    TexHostedRef showed;
};
// By title slot. Lock order: the registry's lock, and `g_held_lock` and
// `g_linger_lock`, before this one; none of the layer's is taken under it.
std::mutex g_freed_lock;
std::map<uint64_t, SlotFreed> g_freed;
// How many `g_freed` has: with none, a making does not take its lock.
std::atomic<uint64_t> g_freed_count{0};
#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics, since the last line: the most submissions and frames a
// freed slot was held for.
std::array<std::atomic<uint64_t>, 2> g_freed_most{};
#endif

// The memory `[start, start + len)` holds no texture any more: the entries
// starting there leave the registry, their queued uploads are dropped, and
// the slots showing textures of the range show released textures from here
// on (`texevents_linger`, from the next drain). The entries removed.
uint64_t release(uint64_t start, uint64_t len, size_t why) {
    if (len == 0) return 0;
    texevents_add(why, 1);
    const uint64_t end = start + len < start ? UINT64_MAX : start + len;
    // The staged views' entries of every view written of the range end,
    // whether or not the registry has an entry there.
    vicious_gpu_stage_left(start, end);
    std::vector<uint64_t> gone;
    {
        TexRegistryLock r;
        for (auto it = r->entries.lower_bound(start); it != r->entries.end() && it->first < end; ++it)
            gone.push_back(it->first);
        for (uint64_t a : gone) r->remove_entry(a);
        texevents_add(AT_REMOVED, gone.size());
        r->forget_creation_range(start, end);
        if (auto it = r->entries.lower_bound(start); it != r->entries.begin()) {
            auto before = std::prev(it);
            if (before->second.shape->meets(before->first, start, end)) texevents_add(AT_OVERLAP_LEFT, 1);
        }
        std::vector<uint64_t> addresses;
        for (auto it = r->by_address.lower_bound(start); it != r->by_address.end() && it->first < end; ++it)
            addresses.push_back(it->first);
        std::vector<std::pair<uint64_t, TexHostedRef>> unbind;
        for (uint64_t a : addresses) {
            auto node = r->by_address.extract(a);
            if (node.empty()) continue;
            for (auto& [handle, hosted] : node.mapped()) {
                if (auto s = r->by_handle.find(handle); s != r->by_handle.end()) {
                    // (The note stays one: out of the one map, into the other.)
                    if (!r->lingering.insert_or_assign(handle, std::pair<TexShown, TexHostedRef>{s->second, hosted}).second)
                        slot_left(handle, 1);
                    r->by_handle.erase(s);
                }
                unbind.emplace_back(handle, hosted);
            }
        }
        with_queue([&](UploadQueue& q) {
            // Before the memory goes: a read of it that has not ended is thrown
            // away (`read_late`), and none starts.
            uint64_t freed = 0;
            for (Pending& p : q.uploads) {
                if (p.late->address < start || p.late->address >= end) continue;
                LateBytes was;
                {
                    std::lock_guard g(p.late->lock);
                    was = std::exchange(p.late->state, LateBytes::Dropped);
                    if (was == LateBytes::Read) {
                        freed += p.late->counted;
                        p.late->buffer = Com<ID3D12Resource>();
                    }
                }
                if (was == LateBytes::Dropped) continue;
                p.late->settled.notify_all();
                texevents_add(AT_DROPPED, 1);
            }
            q.bytes = sat_sub(q.bytes, freed);
            for (auto& u : unbind) q.unbind.push_back(std::move(u));
        });
    }
    // (Names shouted away from the big stone.)
    for (uint64_t a : gone) told(a);
    return gone.size();
}

}  // namespace

// ---------------------------------------------------------------- records

void texevents_found_take(int32_t count, bool clamped) {
    if (clamped) texevents_add(AT_CLAMPED, 1);
    if (count >= 0) texevents_add(size_t(count), 1);
}

TexFound texevents_lookup(const vicious_gpu_view_words& view) {
    TexFound f;
    {
        TexRegistryLock r;
        f = find(*r, view);
    }
    texevents_found_take(f.count, f.clamped);
    return f;
}

// The title slot at `handle`, noted by `texevents_hold` as showing the
// texture it judged, was not made of it (the host had no memory for it, or
// the view does not fit it): it reads null and shows no texture of the
// registry.
void texevents_unshown(uint64_t handle) {
    TexRegistryLock r;
    r->forget_slot(handle);
}

// The title slot at `handle` shows no texture of the registry any more.
void texevents_not_shown(uint64_t handle) {
    if (!slot_unknown(handle)) {
        TexRegistryLock r;
        r->forget_slot(handle);
        r->forget_creation(handle);
    }
    texevents_not_held(handle);
}

// The record at `handle` names a view that is not the registry's, or none:
// a hold of the slot for a registry texture is over.
void texevents_not_held(uint64_t handle) {
    if (g_holding.load(RELAXED) == 0) return;
    std::lock_guard g(g_held_lock);
    if (held_remove(handle)) given_up(GAVE_UP_OTHER_VIEW);
}

// ---------------------------------------------------------------- holds
//
// The host writes a slot from the CPU, and the root signatures declare
// their tables' descriptors volatile: a list reads the slot when it runs. A
// list of a submission sent before the copy into the new texture can run
// after the write and before the copy: it would read the new texture
// unfilled and in the copy state. Such a write waits while the slot shows
// the same texture at other levels, or at the same levels at another
// address or in a host texture made since (the title's own slot rewritten
// by a mip swap-in or drop, a fresh range's swap-in, a drop and a load
// back, `texevents_same_but_place`), which every list can read: the slot is
// held on it until the new texture's copy is on the queue and every
// submission sent before it has finished (`TexHosted`'s `sent`); then the
// drain makes it (`texevents_due`). A slot that showed nothing is held as
// it is in the same way: the title's lists sent before the write do not
// bind it, but a program that picks its textures by index reads whatever
// slot its data names, and no list's binds show which. The new texture is a
// piece of a heap that stays (texheap) and holds what the texture before it
// held, so read before its copy it shows that texture's texels: seen as
// textures flashing garbage where they load in, in a driven run with
// nothing kept and the heaps not growing (cardmem), 1.8 such makings a
// frame, and not with them held. A slot that showed another texture, or a
// record copied into it, is made at once, as the console's write is: a slot
// of another texture is the title's to reuse once no list reads it, and
// every list sent after the write is ordered after the copy.
//
// A record at the mip handle the slot shows (`mips`) is not such a
// write, whoever wrote it: a handle names one texture, so the slot shows
// that texture at another residency, and it is held as the title's own
// slot is. The layer makes every slot showing a handle again when the
// handle's texture is exchanged (`Host::mips_send`), the copied entries of
// the title's tables among them (`descriptor` `copy_simple`), from
// records the title did not write then: lists sent before read those slots,
// and made at once they read the new texture before the copy of the levels
// it keeps.
//
// What a slot shows includes a texture whose memory the title released
// since (`texevents_linger`): the console's slot names that memory until
// this write. A record with no texture yet (a creation view's) leaves such a
// slot as it is. A slot the title freed since shows nothing
// (`texevents_slot_freed`): the record written there next is another
// view's, and is made as from nothing. (Until the title's pool has the slot
// back its host slot keeps what it showed at the free:
// `texevents_freed_held`, asked before this.)
//
// The slot is made of the texture judged here (`TexHold`'s `found`), read
// under the same lock: a mip handle's texture is exchanged by a storage
// worker (`mips` `complete`) or made the entry by a drain
// (`texevents_handle_sent`), and a second reading after the decision could
// find the next one with no hold. A mip handle's texture that no drain has
// sent waits behind its entry and is not found here
// (`texevents_handle_shows`).
//
// A slot made is noted under that texture in the same step (by handle and
// by address, `TexRegistry`'s `by_handle`), or as showing nothing of the
// registry when there is none. So a change of the registry comes either
// before the judgement, which sees it, or after the note, and finds the
// slot: an exchange of a mip handle's texture (`texevents_handle_shows`,
// `texevents_handle_sent`) makes it again (`texevents_slots_showing`), and
// a release lets it linger on the texture (`release`), both under the lock
// over the made keys (`descriptor::host` `HostHeap::remake`,
// `HostHeap::unmake_shown`), which the making holds until the slot is
// written. A making that finds the texture cannot be shown takes the note
// back (`texevents_unshown`).
TexHold texevents_hold(uint64_t handle, uint64_t key, const vicious_gpu_view_words& view, bool for_draw) {
    TexHold out;
    if (!placed_shader(view)) {
        out.found = found_none(TEX_MISS_OTHER, -1);
        return out;
    }
    if (g_holding.load(RELAXED) > 0) {
        std::lock_guard g(g_held_lock);
        auto it = g_held.find(handle);
        if (it != g_held.end() && it->second.key == key && !it->second.due) {
            if (for_draw) texevents_add(AT_HELD_BINDS, 1);
            out.keep = true;
            return out;
        }
    }
    const uint32_t* desc = view.desc;
    const uint64_t address = view_address(desc);
    const Words new_key = resource_placed_desc_key(view.resource);
    const uint32_t new_first = resource_first_mip(desc, 16);
    TexFound texture;
    // No texture to show (and whether the slot shows a released one), or
    // the texture with what the slot showed.
    bool none = false, released = false;
    TexHostedRef fresh;
    size_t cls = SHOWED_NOTHING;
    std::optional<bool> early;
    bool keep = false;
    TexMaking diag{};
    diag.early = -1;
    diag.moved = -1;
    TexHostedRef let_go;  // dropped after the lock
    {
        TexRegistryLock r;
        // What the slot is made of if it is made: read under the lock the
        // decision is taken under.
        const TexEntry* e = nullptr;
        texture = find(*r, view, &e);
        // What the slot shows: a texture of the registry, or one whose
        // memory the title released since (`release`), which the slot shows
        // until it is made again or its lists have finished.
        const TexShown* shown = nullptr;
        const TexHosted* old = nullptr;
        bool lingers = false;
        if (auto s = r->by_handle.find(handle); s != r->by_handle.end()) {
            shown = &s->second;
            old = shown->on;
        } else if (auto l = r->lingering.find(handle); l != r->lingering.end()) {
            shown = &l->second.first;
            old = l->second.second.get();
            lingers = true;
        }
        if (!e) {
            released = lingers && shown;
            // (Kept on the released texture; else made null.)
            if (!released) r->show(handle, view, texture, let_go);
            none = true;
        } else {
            fresh = e->hosted;
            auto w = r->written.find(handle);
            const bool own = w != r->written.end() && w->second == key;
            // The record names the mip handle the slot shows: the same
            // texture by its name, the slot's own record or not.
            auto same_mip_handle = [&](const TexShown& s) { return s.address == address && is_handle(address); };
            auto moved_or_in_place = [&](const TexShown& s) {
                return s.address == address ? SHOWED_IN_PLACE : SHOWED_MOVED;
            };
            if (!shown) {
                cls = SHOWED_NOTHING;
            } else if (old == fresh.get()) {
                cls = SHOWED_SAME;
            } else if (!own && !same_mip_handle(*shown)) {
                cls = SHOWED_COPIED;
            } else if (texevents_same_texture(shown->key.data(), shown->view.data(), new_key.data(), desc,
                                              resource_first_mip(shown->view.data(), 10), new_first)) {
                cls = moved_or_in_place(*shown);
            } else if (texevents_same_but_place(shown->key.data(), shown->view.data(), new_key.data(), desc,
                                                resource_first_mip(shown->view.data(), 10), new_first)) {
                // (At the same address too: the texture's levels dropped
                // and loaded again, or its memory released and given out
                // again for the same view, since the slot was made. The
                // record names the view the slot shows, of a host texture
                // made since and not filled yet.)
                cls = moved_or_in_place(*shown);
            } else {
                cls = SHOWED_OTHER;
            }
            const bool same_one = cls == SHOWED_IN_PLACE || cls == SHOWED_MOVED;
            if (lingers && shown) texevents_add(AT_LINGER_MADE + (same_one ? 1 : 0), 1);
#ifdef VICIOUS_DIAGNOSTICS
            // Judged on the entry's texture while a newer one of the handle
            // waits for the drain that sends it (`texevents_handle_shows`).
            if (!r->waiting.empty() && r->waiting.count(address) != 0) texevents_add(AT_HANDLE_MADE_WAITING, 1);
#endif
            // The same texture at two residencies, a volume's
            // (`texevents_same_texture`).
            if (desc[1] == 8 && same_one) texevents_add(AT_VOLUME_SAME, 1);
#ifdef VICIOUS_DIAGNOSTICS
            diag.handle = handle;
            diag.before_sub = copy_before(*fresh);
            if ((cls == SHOWED_OTHER || cls == SHOWED_MOVED) && shown && shown->address != address &&
                texevents_same_but_place(shown->key.data(), shown->view.data(), new_key.data(), desc,
                                         resource_first_mip(shown->view.data(), 10), new_first)) {
                auto o = r->entries.find(shown->address);
                diag.moved = o != r->entries.end() && old == o->second.hosted.get() ? 1 : 0;
            }
            // (texlevels: the slot's own record, or one copied into it.)
            diag.before = own ? 0 : 1;
            diag.address = address;
            diag.first = new_first;
            std::copy(new_key.begin(), new_key.end(), diag.key);
            diag.has_old = shown ? 1 : 0;
            diag.old_address = shown ? shown->address : 0;
#endif
            // Held on what it shows (below), or made of `texture` and noted
            // so.
            early = cls == SHOWED_SAME ? std::nullopt : exposure(*fresh);
            keep = early.has_value() && (same_one || cls == SHOWED_NOTHING);
            if (!keep) r->show(handle, view, texture, let_go);
        }
    }
    std::unique_lock<std::mutex> held_guard;
    if (g_holding.load(RELAXED) > 0) held_guard = std::unique_lock(g_held_lock);
    if (none) {
        // No texture to show: the making reads null (and counts why),
        // unless the slot shows a released texture: then it keeps it, as
        // the console's slot names memory with nothing loaded yet, until
        // its lists have finished (`texevents_linger`) or a record with a
        // texture comes.
        if (held_guard.owns_lock() && held_remove(handle)) given_up(GAVE_UP_NO_TEXTURE);
        if (released) {
            texevents_add(AT_LINGER_KEPT, 1);
            out.keep = true;
            return out;
        }
        out.found = std::move(texture);
        return out;
    }
    if (keep) {
        if (!held_guard.owns_lock()) held_guard = std::unique_lock(g_held_lock);
        if (auto it = g_held.find(handle); it != g_held.end()) {
            SlotHeld& h = it->second;
            if (h.hosted.get() != fresh.get()) texevents_add(AT_HELD_NEWER, 1);
            h.key = key;
            h.hosted = fresh;
            h.due = false;
            h.nothing = h.nothing && cls == SHOWED_NOTHING;
        } else {
            SlotHeld h;
            h.key = key;
            h.hosted = fresh;
            h.started = started_now();
            h.frame = frame_now();
            h.nothing = cls == SHOWED_NOTHING;
            g_held.emplace(handle, std::move(h));
            g_holding.fetch_add(1, RELAXED);
            exposed(cls, early);
#ifdef VICIOUS_DIAGNOSTICS
            if (early == false) {
                const bool in_flight = texlevels_in_flight(handle, diag.before_sub);
                if (texlevels_exposed(cls, true, diag.moved, 0, in_flight)) texlevels_named(cls, std::string_view());
            }
#endif
        }
        if (for_draw) texevents_add(AT_HELD_BINDS, 1);
        out.keep = true;
        return out;
    }
    if (held_guard.owns_lock())
        if (std::optional<SlotHeld> h = held_remove(handle)) {
            switch (cls) {
                case SHOWED_IN_PLACE:
                case SHOWED_MOVED: flipped(*h); break;
                case SHOWED_NOTHING:
                    if (h->nothing)
                        flipped(*h);
                    else
                        given_up(GAVE_UP_NOTHING);
                    break;
                // (The same texture: a later record names what it waited for.)
                case SHOWED_SAME: flipped(*h); break;
                default: given_up(GAVE_UP_OTHER); break;
            }
        }
    diag.showed = uint32_t(cls);
    diag.early = early ? int32_t(*early) : -1;
    out.making = diag;
    out.found = std::move(texture);
    return out;
}

// A making `texevents_hold` let through made the slot from a texture of
// the registry (`descriptor::host` `HostHeap::mirror`): counted,
// once.
void texevents_slot_made(const TexMaking& m) {
    const size_t cls = m.showed;
    const std::optional<bool> early = m.early < 0 ? std::nullopt : std::optional<bool>(m.early != 0);
    texevents_add(AT_SLOT_MADE + cls, 1);
    exposed(cls, early);
#ifdef VICIOUS_DIAGNOSTICS
    if (early == false && cls != SHOWED_SAME) {
        const bool in_flight = texlevels_in_flight(m.handle, m.before_sub);
        if (texlevels_exposed(cls, false, m.moved, m.before, in_flight)) {
            const ResourceDesc d = desc_of_words(m.key);
            const std::string name = std::format(
                "{:#x} first level {} of {}x{}x{} format {} levels {}; the slot showed {}", m.address, m.first,
                d.width, d.height, d.depth_or_array_size, d.format, d.mip_levels,
                m.has_old ? std::format("a texture at {:#x}", m.old_address) : std::string("nothing of the registry"));
            texlevels_named(cls, name);
        }
    }
#endif
}

// The held slots whose texture's copy now runs before every list that can
// read them, or whose texture left the registry, marked due: the drain
// makes each again (`Host::texture_send`, at every submission), and
// `texevents_hold` decides it from its record.
std::vector<uint64_t> texevents_due() {
    std::vector<uint64_t> due;
    if (g_holding.load(RELAXED) == 0) return due;
    std::lock_guard g(g_held_lock);
    for (auto& [handle, h] : g_held)
        if (h.hosted->left.load(RELAXED) || h.hosted->copied_before_any_reader()) {
            h.due = true;
            due.push_back(handle);
        }
    return due;
}

// ---------------------------------------------------------------- lingers

// The slot at `handle` shows `hosted`, whose memory the title released
// (the drain ahead of submission `number`, `Host::texture_drain`). The
// console's slot goes on naming that memory until the title writes the
// slot again, and a list that picks the slot by index reads the old
// texture till then. So the host slot keeps the texture (the layer's own
// copy): until it is made from a record (`texevents_hold` takes the
// released texture for what the slot shows, and a record of the same
// texture is held on it until its copy runs before every reader), or else
// until submission `number` and every one before it have finished and
// LINGER_FRAMES frames have gone by (`texevents_lingered`).
void texevents_linger(uint64_t handle, TexHostedRef hosted, uint64_t number) {
    texevents_add(AT_LINGER_BEGUN, 1);
    {
        std::lock_guard g(g_linger_lock);
        g_linger.push_back(Lingering{number, frame_now(), handle, std::move(hosted)});
    }
    g_lingering.fetch_add(1, RELAXED);
}

// The slots of `texevents_linger` whose time is over (`finished`: the last
// submission finished), with the texture each showed: the drain makes each
// null if it still shows it and its linger is still over then
// (`texevents_linger_over`). One held on its released texture stays until
// its hold ends (the flip makes it), and so does one the title freed until
// `slotfree` gives it back (`texevents_slot_returning` makes it);
// one made from a record since is not among them.
std::vector<std::pair<uint64_t, TexHostedRef>> texevents_lingered(uint64_t finished) {
    std::vector<std::pair<uint64_t, TexHostedRef>> over;
    if (g_lingering.load(RELAXED) == 0) return over;
    const uint64_t frame = frame_now();
    {
        std::unique_lock<std::mutex> holding;
        if (g_holding.load(RELAXED) > 0) holding = std::unique_lock(g_held_lock);
        std::lock_guard all_lock(g_linger_lock);
        // A freed slot held on it stays until its hold ends
        // (`texevents_freed_held`).
        std::unique_lock<std::mutex> freed_holding;
        if (g_freed_count.load(RELAXED) > 0) freed_holding = std::unique_lock(g_freed_lock);
        auto is_held = [&](uint64_t handle) { return holding.owns_lock() && g_held.count(handle) != 0; };
        auto is_freed = [&](uint64_t handle) { return freed_holding.owns_lock() && g_freed.count(handle) != 0; };
        size_t i = 0;
        while (i < g_linger.size()) {
            const Lingering& l = g_linger[i];
            if (l.number <= finished && l.frame + LINGER_FRAMES <= frame && !is_held(l.handle) &&
                !is_freed(l.handle)) {
                over.emplace_back(l.handle, std::move(g_linger[i].hosted));
                g_linger[i] = std::move(g_linger.back());
                g_linger.pop_back();
            } else {
                i++;
            }
        }
    }
    if (over.empty()) return over;
    g_lingering.fetch_sub(over.size(), RELAXED);
    TexRegistryLock r;
    std::erase_if(over, [&](const std::pair<uint64_t, TexHostedRef>& o) {
        if (auto l = r->lingering.find(o.first); l != r->lingering.end() && l->second.second.get() == o.second.get()) {
            r->lingering.erase(l);
            slot_left(o.first, 1);
        }
        // One made again since shows what the registry records for it:
        // another texture, or this one again (a slot freed and given to
        // another view of a texture still loaded, `texevents_slot_freed`).
        return r->by_handle.count(o.first) != 0;
    });
    return over;
}

// Whether the linger of the slot at `handle`, over by `texevents_lingered`,
// is still over: the slot is not held (`texevents_hold`), not held as freed
// (`texevents_freed_held`), and shows no texture of the registry.
// `texevents_lingered` decides with no making kept out, and the drain makes
// the slot null later; asked again by that null under the lock every making
// holds over its judgement (`descriptor::host`
// `HostHeap::unmake_shown`), so a hold begun or a making of a registry
// texture between the two keeps the slot. Lock order: the registry's, then
// `g_held_lock`, then `g_freed_lock`.
bool texevents_linger_over(uint64_t handle) {
    TexRegistryLock r;
    if (r->by_handle.count(handle) != 0) return false;
    if (g_holding.load(RELAXED) > 0) {
        std::lock_guard g(g_held_lock);
        if (g_held.count(handle) != 0) return false;
    }
    if (g_freed_count.load(RELAXED) > 0) {
        std::lock_guard g(g_freed_lock);
        if (g_freed.count(handle) != 0) return false;
    }
    return true;
}

// A making of the slot at `handle` off a bind found its record as the slot
// was made (`descriptor::host` `HostHeap::mirror`): the title wrote
// back the view the slot shows, and a hold of the slot for another record
// is over.
void texevents_record_as_made(uint64_t handle) {
    if (g_holding.load(RELAXED) == 0) return;
    std::lock_guard g(g_held_lock);
    if (held_remove(handle)) given_up(GAVE_UP_REVERTED);
}

// After the drain made the due slot at `handle` again: one still due was
// not made (no shader-visible heap has the handle: every other making ends
// the hold), and the hold is given up.
void texevents_tried(uint64_t handle) {
    std::lock_guard g(g_held_lock);
    auto it = g_held.find(handle);
    if (it == g_held.end() || !it->second.due) return;
    if (held_remove(handle)) given_up(GAVE_UP_NOT_MADE);
}

// Diagnostics: the drain's makings of due slots took `us`.
void texevents_flips_took(uint64_t us) { texevents_add(AT_FLIP_US, us); }

// ---------------------------------------------------------------- releases

// The title gave the placed chunk `[start, start + len)` (window-B address)
// back to the pager (`streamed::released`).
void texevents_released(size_t start, size_t len) { (void)release(start, len, AT_RELEASES); }

// GPU memory `[at, at + len)` of the streaming allocator's arena went back
// (the pager: a release of GPU chunks, or the mip code's unmap). Called
// with the allocator's lock held: this takes the lock of the staged views'
// entries, then two locks of its own, and calls nothing else.
void texevents_unmapped(size_t at, size_t len) { (void)release(at, len, AT_UNMAPS); }

// The title is giving the view slot at `handle` back to its pool of single
// views (`descriptor` `view_slot_freeing`, before the free): it is
// no texture's slot from here on. The pool gives out the slot freed last,
// with no frame count, so the record written there next is as a rule
// another texture's, and while the title streams often one of the same
// description: compared with what the slot showed
// (`texevents_same_texture`, `texevents_same_but_place`) it would pass for
// that texture at another residency. So the slot shows nothing of the
// registry from here on, its record is no longer its own, and a hold of it
// (`texevents_hold`) is over.
//
// The title waits for no GPU work at the free itself: a streamed
// resource's slots go once the streamer's keep-alive has run out, the
// frames that drew it finished; a material's parameter change and the mip
// record3 release free one with frames in flight, whose lists pick the slot
// by an index in their data, some of them recorded after the free. The
// console's slot names the old memory for them until it is written again.
// So a slot that showed a texture of the registry, or a released one, keeps
// showing it (`texevents_freed_held`) while `slotfree` keeps the
// slot from the title's pool, which it does until those lists have run; it
// ends the hold just before it gives the slot back
// (`texevents_slot_returning`). Where `desc_view_pool_free` is not detoured
// this is never called.
void texevents_slot_freed(uint64_t handle) {
    const uint64_t began = started_now();
    const uint64_t frame = frame_now();
    bool showed;
    {
        TexRegistryLock r;
        r->written.erase(handle);
        TexHostedRef lingering;
        if (auto l = r->lingering.find(handle); l != r->lingering.end()) lingering = l->second.second;
        TexHostedRef shows;
        if (auto s = r->by_handle.find(handle); s != r->by_handle.end())
            if (auto v = r->by_address.find(s->second.address); v != r->by_address.end())
                for (const auto& [h, hosted] : v->second)
                    if (h == handle) {
                        shows = hosted;
                        break;
                    }
        r->forget_slot(handle);
        r->forget_creation(handle);
        // (One released before is with the drain or lingers already.)
        if (shows) with_queue([&](UploadQueue& q) { q.unbind.emplace_back(handle, shows); });
        TexHostedRef shown = shows ? shows : lingering;
        // Under the registry's lock: a making judges the slot under it too.
        std::lock_guard g(g_freed_lock);
        if (g_freed.count(handle) != 0) {
            // Freed again while held back from the pool: the title freed it
            // twice (must be 0).
            texevents_add(AT_FREED_RENEWED, 1);
        } else if (shown) {
            freed_notes(handle).fetch_add(1, std::memory_order_release);
            g_freed.emplace(handle, SlotFreed{began, frame, shown});
            g_freed_count.fetch_add(1, RELAXED);
            texevents_add(AT_FREED_BEGUN, 1);
        }
        showed = bool(shown);
    }
    if (showed) texevents_add(AT_FREED_SHOWING, 1);
    if (g_holding.load(RELAXED) > 0) {
        std::lock_guard g(g_held_lock);
        if (held_remove(handle)) {
            given_up(GAVE_UP_OTHER_VIEW);
            texevents_add(AT_FREED_HELD, 1);
        }
    }
}

// `slotfree` is about to give the slot at `handle` back to the
// title's pool: the lists that may pick it by an index from before the free
// have run. A hold of it (`texevents_slot_freed`) ends, and its host slot is
// made from its record, which names no view (null), before the texture it
// showed is let go. After the push the pool may give the slot to a view on
// any thread, whose making finds no hold and is made as from nothing.
void texevents_slot_returning(uint64_t handle) {
    if (freed_notes(handle).load(std::memory_order_acquire) == 0) return;
    std::optional<SlotFreed> f;
    {
        std::lock_guard g(g_freed_lock);
        auto it = g_freed.find(handle);
        if (it == g_freed.end()) return;
        f = std::move(it->second);
        g_freed.erase(it);
        freed_notes(handle).fetch_sub(1, std::memory_order_release);
    }
    g_freed_count.fetch_sub(1, RELAXED);
    texevents_add(AT_FREED_ENDED, 1);
#ifdef VICIOUS_DIAGNOSTICS
    const uint64_t subs = sat_sub(started_now(), f->began);
    const uint64_t frames = sat_sub(frame_now(), f->frame);
    texevents_add(AT_FREED_SUBMISSIONS, subs);
    texevents_add(AT_FREED_FRAMES, frames);
    uint64_t was = g_freed_most[0].load(RELAXED);
    while (was < subs && !g_freed_most[0].compare_exchange_weak(was, subs, RELAXED)) {
    }
    was = g_freed_most[1].load(RELAXED);
    while (was < frames && !g_freed_most[1].compare_exchange_weak(was, frames, RELAXED)) {
    }
#endif
    vicious_gpu_descriptor_mirror_now(handle);
    f.reset();
}

// Whether the host slot of the title slot at `handle` keeps showing what it
// showed when the title freed the slot (`texevents_slot_freed`), instead of
// being made from the record there now, naming `view` (null: no view, as
// after the free). Asked by every making that would change the slot, before
// anything else is judged.
//
// While the hold stands `slotfree` keeps the slot from the title's
// pool, so the record names no view and the slot is kept: lists that pick
// it by an index from before the free may still run, and the console's
// slot names the old memory for them. A view there would be the title's
// write into a slot it freed (counted, must be 0): the hold ends and the
// slot is made from it, as the console's slot shows it from the write on.
bool texevents_freed_held(uint64_t handle, const vicious_gpu_view_words* view, bool for_draw) {
    if (freed_notes(handle).load(std::memory_order_acquire) == 0) return false;
    std::lock_guard g(g_freed_lock);
    auto it = g_freed.find(handle);
    if (it == g_freed.end()) return false;
    if (view) {
        g_freed.erase(it);
        freed_notes(handle).fetch_sub(1, std::memory_order_release);
        g_freed_count.fetch_sub(1, RELAXED);
        texevents_add(AT_FREED_WRITTEN, 1);
        return false;
    }
    if (for_draw) texevents_add(AT_FREED_BINDS, 1);
    return true;
}

// ---------------------------------------------------------------- mip handles

// The mip handle `handle` was released (`mips::release`): its entry
// leaves, and the slots showing its texture show a released texture from
// here on (`texevents_linger`).
void texevents_handle_released(uint64_t handle) { (void)release(handle, 1, AT_HANDLE_RELEASES); }

// The mip handle `handle` (`mips`) shows `hosted`, of `shape`, of
// description `key` from title level `first` on, from now on (its
// exchange, queued behind the texture's copies under the ops queue's lock).
// `hosted` may be the entry of other handles already, or one that left the
// registry and is kept (`mips`, the kept textures): it is in the
// registry again.
//
// What a making finds at the handle (`find`, `texevents_hold`) is the
// entry's texture. A storage worker exchanges at any time, a drain's among
// them: after the drain took the queued ops (`Host::mips_send`) the new
// texture's copies go ahead of the next submission's lists, not this
// one's, and a slot this drain made of it (a record the events wrote, a
// slot made again, a due flip) would be read by this submission's lists
// unfilled and in the copy state, with no hold if it showed nothing or
// another texture. So a texture no drain has sent (`TexHosted::set_sent`)
// does not replace the entry: it waits behind it (`TexRegistry`'s
// `waiting`), and makings go on showing the entry's texture, whose copies
// are ahead of every list sent from here on, until the drain that sends
// the new texture's copies makes it the entry (`texevents_handle_sent`)
// and then the slots that show the handle again
// (`texevents_slots_showing`) under `texevents_hold`, which keeps each on
// the old texture until the new one's copy runs before every list that can
// read it. A making on a bind or a copy shows the older texture too: the
// slot it writes is read by every list that names it, those of a
// submission in its drain among them.
//
// A texture already sent (a kept one drained before) replaces the entry at
// once, and those waiting before it are passed over; so does any texture
// at a handle with no entry yet (its first: no older texture to show; the
// records written before it are its creation view, null). Either way a
// staged view of the handle is made again at its next use.
bool texevents_handle_shows(uint64_t handle, const uint32_t* key, uint32_t first, const TexShape* shape,
                            TexHostedRef hosted) {
    const uint64_t serial = g_serial.fetch_add(1, RELAXED);
    bool replaced;
    {
        TexRegistryLock r;
        const bool waits = hosted->sent.load(RELAXED) == 0 && r->entries.count(handle) != 0;
        hosted->enter();
        TexEntry entry;
        std::copy(key, key + 14, entry.key.begin());
        entry.first = first;
        entry.serial = serial;
        entry.kind = TEX_LEVELS;
        entry.shape = shape;
        entry.hosted = std::move(hosted);
#ifdef VICIOUS_DIAGNOSTICS
        entry.frame = frame_now();
#endif
        if (waits) {
            r->waiting[handle].push_back(std::move(entry));
            texevents_add(AT_HANDLE_WAITED, 1);
            replaced = false;
        } else {
            if (auto it = r->entries.find(handle); it != r->entries.end()) {
                TexHostedRef old = std::move(it->second.hosted);
                it->second = std::move(entry);
                old->leave();
            } else {
                r->entries.emplace(handle, std::move(entry));
            }
            if (auto w = r->waiting.find(handle); w != r->waiting.end()) {
                std::vector<TexEntry> passed = std::move(w->second);
                r->waiting.erase(w);
                texevents_add(AT_HANDLE_PASSED, passed.size());
                for (TexEntry& p : passed) p.hosted->leave();
            }
            replaced = true;
        }
    }
    if (replaced) told(handle);
    return !replaced;
}

// A drain sent `hosted`'s copies ahead of its submission's lists
// (`Host::mips_send`, after `TexHosted::set_sent` and before it makes the
// slots showing `handle` again): if it waits behind the handle's entry
// (`texevents_handle_shows`), it is the entry from now on, and those that
// waited before it, exchanged earlier and never shown, are passed over. One
// that waits behind it stays, for the drain that sends it.
bool texevents_handle_sent(uint64_t handle, TexHosted* hosted) {
    bool made = false;
    {
        TexRegistryLock r;
        auto w = r->waiting.find(handle);
        if (w == r->waiting.end()) return false;
        std::vector<TexEntry>& waiting = w->second;
        auto at = std::find_if(waiting.begin(), waiting.end(),
                               [&](const TexEntry& e) { return e.hosted.get() == hosted; });
        if (at == waiting.end()) return false;
        std::vector<TexEntry> ahead(std::make_move_iterator(waiting.begin()), std::make_move_iterator(at + 1));
        waiting.erase(waiting.begin(), at + 1);
        if (waiting.empty()) r->waiting.erase(w);
        TexEntry entry = std::move(ahead.back());
        ahead.pop_back();
        texevents_add(AT_HANDLE_PASSED, ahead.size());
        for (TexEntry& e : ahead) e.hosted->leave();
        // (The handle's entry leaves only at its release, which takes those
        // waiting with it.)
        auto shown = r->entries.find(handle);
        if (shown == r->entries.end()) {
            entry.hosted->leave();
        } else {
            TexHostedRef old = std::move(shown->second.hosted);
            shown->second = std::move(entry);
            old->leave();
            texevents_add(AT_HANDLE_SENT, 1);
            made = true;
        }
    }
    return made;
}

// The title slots whose host slot shows a texture of the entry at
// `address` (a mip handle's, `mips`), and the slots made null from
// the handle's creation view (TexRegistry::note_creation), which show
// nothing yet: the caller makes them again with the others, and they are
// noted no more.
std::vector<uint64_t> texevents_slots_showing(uint64_t address) {
    std::vector<uint64_t> out, noted;
    {
        TexRegistryLock r;
        if (auto it = r->by_address.find(address); it != r->by_address.end())
            for (const auto& [handle, hosted] : it->second) out.push_back(handle);
        noted = r->take_creation(address);
    }
    if (noted.empty()) return out;
    const uint64_t remade = g_creation[1].fetch_add(noted.size(), RELAXED) + noted.size();
    out.insert(out.end(), noted.begin(), noted.end());
    // Said at most every 30 s: whether the title leaves such slots.
    static std::mutex last_lock;
    static std::optional<std::chrono::steady_clock::time_point> last;
    std::lock_guard g(last_lock);
    const auto now = std::chrono::steady_clock::now();
    if (!last || now - *last >= std::chrono::seconds(30)) {
        last = now;
        logf(Level::Info, TEXEVENTS_TARGET,
             "textures: slots written before their mip handle's texture was there, made again when it came "
             "since the start remade={} noted={} notes_started_again={}",
             remade, g_creation[0].load(RELAXED), g_creation[2].load(RELAXED));
    }
    return out;
}

// A write of the layer's own into title memory `[at, at + len)`
// (`watch::writing`): an entry whose range it meets is counted and
// uploaded again at the next drain.
void texevents_ours(size_t at, size_t len) {
    if (len == 0) return;
    const uint64_t start = at;
    const uint64_t end = start + len < start ? UINT64_MAX : start + len;
    TexRegistryLock r;
    const std::vector<uint64_t> hit = r->meeting(start, end);
    if (hit.empty()) return;
    with_queue([&](UploadQueue& q) {
        for (uint64_t a : hit) {
            auto e = r->entries.find(a);
            if (e == r->entries.end()) continue;
            texevents_add(AT_OWN_WRITES, 1);
            // Followed until the entry has a later event or leaves.
#ifdef VICIOUS_DIAGNOSTICS
            texevents_follow(DOUBT_OWN_WRITE, {a, e->second.serial}, std::nullopt, frame_now(),
                             std::format("write {:#x}+{:#x}", start, end - start));
#endif
            e->second.hosted->queued.fetch_add(1, RELAXED);
            // (Read at the drain, after the write.)
            q.uploads.push_back(Pending{late_new(e->second.hosted, e->second.shape, a), frame_now()});
        }
    });
}

// ---------------------------------------------------------------- the report's counts

uint64_t texevents_holding() { return g_holding.load(RELAXED); }
uint64_t texevents_lingering() { return g_lingering.load(RELAXED); }
size_t texevents_freed_now() { return size_t(g_freed_count.load(RELAXED)); }

#ifdef VICIOUS_DIAGNOSTICS
std::array<uint64_t, 2> texevents_held_most_take() {
    return {g_held_most[0].exchange(0, RELAXED), g_held_most[1].exchange(0, RELAXED)};
}

std::array<uint64_t, 2> texevents_freed_most_take() {
    return {g_freed_most[0].exchange(0, RELAXED), g_freed_most[1].exchange(0, RELAXED)};
}

void texevents_waited(uint64_t frames, bool later) {
    g_waits[later ? 1 : 0][texevents_wait_bucket(frames)].fetch_add(1, RELAXED);
    uint64_t was = g_wait_most.load(RELAXED);
    while (was < frames && !g_wait_most.compare_exchange_weak(was, frames, RELAXED)) {
    }
}

// Diagnostics: a stage bind reads `view` (`draw` `readable`): if it
// is a registry texture with a copy queued and not drained, counted (the
// copy goes ahead of the submission the bind's list is in, so the draw
// reads it; what the count shows is how often a draw is recorded between
// an event and its drain).
void texevents_picked(const vicious_gpu_view_words& view) {
    if (!placed_shader(view) || view.resource[0] == BUFFER) return;
    const Words key = resource_placed_desc_key(view.resource);
    bool found = false, ready = false;
    uint32_t queued = 0;
    {
        TexRegistryLock r;
        auto it = r->entries.find(view_address(view.desc));
        if (it != r->entries.end() && it->second.key == key) {
            drawn(view.desc, it->second);
            found = true;
            ready = it->second.hosted->ready();
            queued = it->second.hosted->queued.load(RELAXED);
        }
    }
    if (!found) return;
    g_picks[2].fetch_add(1, RELAXED);
    if (queued > 0) g_picks[ready ? 1 : 0].fetch_add(1, RELAXED);
}

void texevents_waits_report(double frames) {
    std::array<std::array<double, 6>, 2> w{};
    for (size_t k = 0; k < 2; k++)
        for (size_t b = 0; b < 6; b++) w[k][b] = double(g_waits[k][b].exchange(0, RELAXED)) / frames;
    const uint64_t most = g_wait_most.exchange(0, RELAXED);
    std::array<double, 3> picks{};
    for (size_t i = 0; i < 3; i++) picks[i] = double(g_picks[i].exchange(0, RELAXED)) / frames;
    auto row = [](const std::array<double, 6>& k) {
        return std::format("{:.1f}/{:.1f}/{:.1f}/{:.1f}/{:.1f}/{:.1f}", k[0], k[1], k[2], k[3], k[4], k[5]);
    };
    logf(Level::Debug, TEXEVENTS_TARGET,
         "  texture events' copies per frame by frames from the event to the drain (0/1/2/3-4/5-8/more): an entry's "
         "first {}, a later one {}; the most {} frames; stage binds' picks of a registry texture {:.1f}, of them "
         "with a copy queued and not drained: its first {:.1f}, a later one {:.1f}",
         row(w[0]), row(w[1]), most, picks[2], picks[0], picks[1]);
}

// Diagnostics: whether the registry's entry for `view` (at its address, of
// its description) has had its first copy drained; none: no such entry.
// Counts nothing, unlike `texevents_lookup`.
std::optional<bool> texevents_peek_ready(const vicious_gpu_view_words& view) {
    if (!placed_shader(view)) return std::nullopt;
    const Words key = resource_placed_desc_key(view.resource);
    TexRegistryLock r;
    auto it = r->entries.find(view_address(view.desc));
    if (it == r->entries.end() || it->second.key != key) return std::nullopt;
    return it->second.hosted->ready();
}

std::array<size_t, 3> texevents_registry_counts() {
    TexRegistryLock r;
    size_t waiting = 0;
    for (const auto& [handle, v] : r->waiting) waiting += v.size();
    return {r->entries.size(), r->by_handle.size(), waiting};
}
#endif

}  // namespace vicious::gpu::resource

// ======================================================================== the drain

namespace vicious::gpu::resource {

// What waits for the submission about to start (`Host::texture_send`): the
// uploads in event order, those that waited without bytes read and detiled
// now. None if nothing waits.
std::optional<TexDrained> texevents_take() {
    VICIOUS_GPU_ZONE("texture events: take for a submission");
#ifdef VICIOUS_DIAGNOSTICS
    {
        static std::atomic<uint64_t> last{UINT64_MAX};
        const uint64_t frame = frame_now();
        if (last.exchange(frame, RELAXED) != frame) {
            texevents_settle(frame);
            texevents_check(frame);
            texevents_mips_frame();
        }
    }
#endif
    [[maybe_unused]] const auto began = std::chrono::steady_clock::now();
    // Every upload that waits has its bytes before it leaves the queue,
    // where a release of its memory still finds it: the drain reads those
    // the texture thread has not reached, and waits for the one it is in.
    filled_watch();
    auto waiting = [](const Pending& p) {
        std::lock_guard g(p.late->lock);
        return p.late->state == LateBytes::Waiting || p.late->state == LateBytes::Reading;
    };
    // One whose bytes found no upload memory waits for the next drain.
    auto refused = [](const Pending& p) {
        std::lock_guard g(p.late->lock);
        if (p.late->state != LateBytes::Refused) return false;
        p.late->state = LateBytes::Waiting;
        return true;
    };
    std::vector<Pending> pending;
    std::vector<LateRef> starved;
    TexDrained drained;
    for (;;) {
        std::vector<LateRef> unread = with_queue([&](UploadQueue& q) {
            std::vector<LateRef> out;
            for (const Pending& p : q.uploads)
                if (waiting(p)) out.push_back(p.late);
            return out;
        });
        for (const LateRef& late : unread) read_or_leave(*late, true);
        // 0: some still wait; 1: nothing waits at all; 2: taken.
        const int taken = with_queue([&](UploadQueue& q) {
            for (const Pending& p : q.uploads)
                if (waiting(p)) return 0;
            if (q.uploads.empty() && q.mirrors.empty() && q.unbind.empty() && q.remakes.empty()) return 1;
            q.bytes = 0;
            for (Pending& p : std::exchange(q.uploads, {})) {
                const bool stays = refused(p);
                if (stays) starved.push_back(p.late);
                (stays ? q.uploads : pending).push_back(std::move(p));
            }
            drained.mirrors = std::exchange(q.mirrors, {});
            drained.unbind = std::exchange(q.unbind, {});
            drained.remakes = std::exchange(q.remakes, {});
            return 2;
        });
        if (taken == 1) return std::nullopt;
        if (taken == 2) break;
    }
    texevents_add(AT_DRAINS, 1);
    // A texture never filled is shown by no slot until its bytes are sent.
    auto starve = [&](const Late& late) {
        if (late.hosted->ready() || late.hosted->unfed.exchange(true, RELAXED)) return;
        const std::vector<uint64_t> showing = texevents_slots_showing(late.address);
        vicious_gpu_stage_left(late.address, late.address + 1);
        drained.again.insert(drained.again.end(), showing.begin(), showing.end());
    };
    for (const LateRef& late : starved) starve(*late);
    if (!starved.empty()) {
        static std::atomic<uint32_t> said{0};
        if (said.fetch_add(1, RELAXED) < 8)
            logf(Level::Warn, TEXEVENTS_TARGET, "textures: no upload memory for the bytes of {}, asked again at the "
                 "next submissions", starved.size());
    }
    drained.uploads.reserve(pending.size());
#ifdef VICIOUS_DIAGNOSTICS
    const uint64_t now = frame_now();
#endif
    for (Pending& p : pending) {
        Late& late = *p.late;
        late.hosted->queued.fetch_sub(1, RELAXED);
#ifdef VICIOUS_DIAGNOSTICS
        texevents_waited(sat_sub(now, p.frame), late.hosted->ready());
#endif
        TexUpload upload;
        upload.hosted = late.hosted;
        LateBytes was;
        Com<ID3D12Resource> buffer;
        uint64_t offset = 0;
        {
            std::lock_guard g(late.lock);
            was = std::exchange(late.state, LateBytes::Dropped);
            buffer = std::move(late.buffer);
            offset = late.offset;
        }
        if (was == LateBytes::Read && buffer) {
            // The upload buffer, and per subresource of the host texture the
            // footprint of its bytes in it.
            if (const TexFootprints* f = late.shape->footprints_made()) {
                texevents_add(AT_COPIES, f->parts.size());
                upload.copies.reserve(f->parts.size());
                for (size_t i = 0; i < f->parts.size(); i++) {
                    const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& fp = f->parts[i].footprint;
                    vicious_gpu_texevents_copy c{};
                    c.subresource = f->subresources[i];
                    c.offset = fp.Offset + offset;
                    c.format = uint32_t(fp.Footprint.Format);
                    c.width = fp.Footprint.Width;
                    c.height = fp.Footprint.Height;
                    c.depth = fp.Footprint.Depth;
                    c.row_pitch = fp.Footprint.RowPitch;
                    upload.copies.push_back(c);
                }
            }
            upload.buffer = std::move(buffer);
            if (late.hosted->unfed.exchange(false, RELAXED)) upload.unfed_at = late.address;
        } else if (was == LateBytes::Read) {
            starve(late);
        }
        drained.uploads.push_back(std::move(upload));
    }
#ifdef VICIOUS_DIAGNOSTICS
    texevents_add(AT_DRAIN_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                            std::chrono::steady_clock::now() - began)
                                            .count()));
#endif
    return drained;
}

// A slot showing a released texture was made null (`Host::texture_send`).
void texevents_nulled() { texevents_add(AT_NULLED, 1); }

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: a slot showing a released texture is made null at the end
// of its linger, its record naming `view` (null: none;
// `descriptor::host` `HostHeap::unmake_shown`); counted if that is a
// view of a mip handle the registry has a texture of its description for.
// Must be none: a making notes the slot under the handle's texture as it
// judges it (`texevents_hold`), so the slot lingers only after the handle's
// release, and a released handle's index comes back under another
// generation (`mips`).
void texevents_nulled_naming(const vicious_gpu_view_words* view) {
    if (view && placed_shader(*view) && is_handle(view_address(view->desc)) && texevents_peek_ready(*view))
        texevents_add(AT_NULLED_NAMING, 1);
}
#endif

}  // namespace vicious::gpu::resource
