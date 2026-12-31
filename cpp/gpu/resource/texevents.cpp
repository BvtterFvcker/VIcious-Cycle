// Texture events (`vicious_gpu::texevents`): the registry of placed views,
// Big tribe hide paintings, their carry ups and nests that point at them. Spy texevents.h.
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
#include "core/steps.h"
#include "gpu/host/sidecar.h"
#include "gpu/resource/texspares.h"
#include "gpu/mirror/shared.h"
#include "gpu/share.h"
#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::resource {

std::array<std::atomic<uint64_t>, AT_COUNTS> g_texevents_frame{};

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

// Most carry up pebbles that squat for offering; past it drum beat's pebbles sniff and detiled at drink dry in stead.
constexpr uint64_t UPLOAD_BOUND = uint64_t(256) << 20;
// Behind big tribe no carry up cave it no grunted for for that mammoth long.
constexpr int64_t REFUSED_REST_MS = 100;
// Carry up cave hack from baskets of this bigness; begging over OWN_UPLOAD snatches basket of own.
constexpr uint64_t ARENA_BYTES = uint64_t(32) << 20;
constexpr uint64_t OWN_UPLOAD = uint64_t(8) << 20;
// Most fat arenas hoarded to hack from one more sun.
constexpr size_t KEPT_ARENAS = 2;
// `D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT`.
constexpr uint64_t PLACEMENT = 512;
// Big tribe's spell-sniff mood for hide paintings.
constexpr int32_t SHADER_READ =
    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
// Big tribe cave pond carry up cave wanders in from (hostmem's `Pool::Upload`).
constexpr size_t UPLOAD_POOL = 9;
// Sunrises betwixt squints at cave of hide paintings that lack heights.
constexpr uint64_t WATCH_FRAMES = 8;
// Hide paintings squinted at in one dance, no more than.
constexpr size_t WATCH_EACH = 256;
// same as more than two times that many squat.
constexpr size_t WATCH_MOST = 1024;
// Longest one dance of it grabs.
constexpr auto WATCH_TIME = std::chrono::microseconds(500);
// Sunrises nest hoards released hide painting: big-beast own squat betwixt stretch's tail window hole and loose
// (`g_frame_render_counter + 2`), and one more, for trails walked down before and hurled after.
uint64_t linger_frames() {
    static const uint64_t frames = core::step_on("F5") ? 3 : 2;
    return frames;
}

uint64_t round_up(uint64_t v, uint64_t m) { return (v + m - 1) / m * m; }
uint64_t sat_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }
uint64_t frame_now() { return mirror::frame_current(); }
uint64_t started_now() { return vicious_gpu_started(); }
uint64_t finished_now() { return vicious_gpu_finished(); }

// Footpath planted window hole's telling call sounds (grunt words 10 and 11).
uint64_t view_address(const uint32_t* desc) { return uint64_t(desc[10]) | uint64_t(desc[11]) << 32; }

// Spell window hole of hide painting planted in cave (`View::Placed(false, ..)`).
bool placed_shader(const vicious_gpu_view_words& v) {
    return v.kind == VICIOUS_GPU_VIEW_PLACED && v.unordered == 0 && v.resource && v.desc;
}

bool is_handle(uint64_t address) { return (address & VICIOUS_GPU_MIPS_HANDLE) != 0; }

// Carving at `address` other's, or empty paw, from this sun on: staged window hole of it (`descriptor::stage`)
// knapped one more sun at one behind swing.
void told(uint64_t address) { vicious_gpu_stage_texture_changed(address, address + 1); }

// ---------------------------------------------------------------- shapes

// Old cave way of lying of planted hide painting of telling `key` (14 grunt words), flat ground 0; empty paw for
// basket or one way of lying library no know.
std::optional<TexLayout> placed_layout(const uint32_t* key) {
    vicious_tex_texture_desc_t d{};
    if (!resource_placed_layout_desc(key, d)) return std::nullopt;
    auto t = std::make_shared<vicious_tex_texture_t>();
    if (vicious_tex_texture_new(&d, t.get()) != VICIOUS_TEX_OK || t->planes < 1) return std::nullopt;
    return TexLayout{std::move(t)};
}

// If so big tribe grabs boulder-compressed hide paintings whose top height no multiple of boulder.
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

// Shape of hide painting of telling `key` whose window hole points at heights from `first` on. Planted hide painting
// clutches them where way of lying drops them at dawn of cave (else all heights); mip grip's hide painting (`handle`)
// clutches them each moon, of each slice: heights wander in from grip's sniffs and fire spirit twins, not from big
// beast cave. `layout`: telling's, where other shape of it it.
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

// Shapes by telling bone key, head height pointed at and if so hide painting mip grip's (`mips`); empty paw: way of
// lying library no know telling. Hoarded till bones white: carvings, carry ups and grips point at them. As many as
// big beast clans of hide paintings, each about kilobyte: way of lying, over 6 KB, one for all shapes of telling.
// Howled out they ever dance SHAPES_MANY.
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
        // Telling's other shapes lie beside each other.
        for (auto it = g_shapes.lower_bound(std::make_tuple(k, 0u, false));
             it != g_shapes.end() && std::get<0>(it->first) == k && !layout; ++it)
            if (it->second) layout = it->second->layout;
    }
    std::unique_ptr<TexShape> made = make_shape(k, first, handle, std::move(layout));
    std::lock_guard g(g_shapes_lock);
    // (Other hunter's, knapped meanwhile, stays: it clutched old news.)
    auto [it, fresh] = g_shapes.try_emplace(at, std::move(made));
    if (fresh && g_shapes.size() == SHAPES_MANY)
        logf(Level::Warn, TEXEVENTS_TARGET, "texture events: {} shapes of textures kept (said once)", SHAPES_MANY);
    return it->second.get();
}

// ---------------------------------------------------------------- host textures' counts

// Big tribe hide paintings of book of names breathing, and their pebbles; knapped and buried by drum beat clan (and
// those of mip grips), since dawn.
std::array<std::atomic<uint64_t>, 2> g_alive{};
// same by what hide painting grabs of meat pile: up to each of TEXEVENTS_SIZES, next sun more; tally and pebbles.
std::array<std::array<std::atomic<uint64_t>, 2>, TEXEVENTS_SIZES.size() + 1> g_alive_by{};
std::array<std::atomic<uint64_t>, 4> g_made{};
std::array<std::atomic<uint64_t>, 4> g_retired{};
// Big tribe hide paintings of book of names knapped, by who hungered for them head (`TexMaker`), and those big tribe
// no cave for; those knapped with other telling than one their footprints toiled out from (must 0).
std::array<std::atomic<uint64_t>, 3> g_made_by{};
std::atomic<uint64_t> g_not_made{0};
std::atomic<uint64_t> g_made_unlike{0};

}  // Namespace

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
    return start < to && start + std::max(len, uint64_t(1)) > from;
}

std::optional<TexFootprints> texevents_footprints(const D3D12_RESOURCE_DESC& d, uint32_t first, uint32_t base) {
    ID3D12Device* device = host_device();
    if (!device) return std::nullopt;
    const uint32_t mips = std::max<uint32_t>(d.MipLevels, 1);
    const bool three_d = d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    const uint32_t slices = three_d ? 1 : std::max<uint32_t>(d.DepthOrArraySize, 1);
    const uint32_t subresources = mips * slices;
    // Stretches of subresources copied, each (head, tally).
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
        // (one behind stretch dawns on placement straight footing; head at 0.)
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

// Shards of hide painting's cave laid out as `layout` that clutch heights from `first` on, (step count, length),
// smallest height head in each slice: one gallop from 0 for one slice (`bytes_from`), one gallop per slice for
// several (slice s at s sun times slice's bigness, heights from `first` prefix of it: `tex_mip_commit_levels_q`
// 0x1443C4850 sniffs and ground drawings them so per slice). Empty paw where way of lying's slices no big beast's
// (3D, thick boulders, several tastes) and `first` no 0.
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
    // (Mip grip's skin, painted whole by that same drink dry: skin of same shape does, if one lies there.)
    const bool same_does = kind == TEX_MIP_HANDLE && rest == SHADER_READ && texspares_fits(desc, 0);
    if (std::optional<TexSpare> spare = same_does ? texspares_take(desc) : std::nullopt) {
        stands = spare->mood;
        count_made(by, spare->bytes);
        made_texture_ = std::move(spare->skin);
        made_state_.store(1, std::memory_order_release);
        return;
    }
    std::optional<Com<ID3D12Resource>> t;
    {
        // (hauled grip's hide painting, that rests as twin spring too, no moon drags.)
        struct Placing {
            bool fits;
            int32_t stays;
            Placing(bool room_only, int32_t how) : fits(room_only), stays(how) {
                if (fits) vicious_gpu_texheap_fits_only(1);
                if (stays) vicious_gpu_texheap_stays(stays);
            }
            ~Placing() {
                if (fits) vicious_gpu_texheap_fits_only(0);
                if (stays) vicious_gpu_texheap_stays(0);
            }
        } const placing(room_only, rest != SHADER_READ || still ? 1 : 0);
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
    // What footprints trot by (`texevents_footprints`).
    const D3D12_RESOURCE_DESC& d = desc;
    const bool unlike = m.Dimension != d.Dimension || m.Width != d.Width || m.Height != d.Height ||
                        m.DepthOrArraySize != d.DepthOrArraySize || m.MipLevels != d.MipLevels || m.Format != d.Format ||
                        m.SampleDesc.Count != d.SampleDesc.Count;
    if (unlike && g_made_unlike.fetch_add(1, RELAXED) == 0)
        logf(Level::Error, TEXEVENTS_TARGET,
             "texture events: a host texture was made with another description than the one its levels' "
             "footprints were worked out from (said once; counted) made={} described={}",
             host::desc_text(m), host::desc_text(d));
    count_made(by, bytes);
    made_texture_ = std::move(made);
    made_state_.store(1, std::memory_order_release);
}

void TexHosted::count_made(TexMaker by, uint64_t bytes) {
    g_alive[0].fetch_add(1, RELAXED);
    g_alive[1].fetch_add(bytes, RELAXED);
    auto& sized = g_alive_by[texevents_size_class(bytes)];
    sized[0].fetch_add(1, RELAXED);
    sized[1].fetch_add(bytes, RELAXED);
    g_made[kind].fetch_add(1, RELAXED);
    g_made_by[size_t(by)].fetch_add(1, RELAXED);
    made_bytes_ = bytes;
}

namespace {
// Lets go of a lock taken, however the block is left.
struct SrwHeld {
    SRWLOCK& lock;
    ~SrwHeld() { ReleaseSRWLockExclusive(&lock); }
};
}  // Namespace

ID3D12Resource* TexHosted::texture(TexMaker by) {
    if (not_made_yet()) {
        AcquireSRWLockExclusive(&making_);
        const SrwHeld held{making_};
        if (not_made_yet()) make_now(by, false);
    }
    return made();
}

void TexHosted::texture_if_room(TexMaker by) {
    if (not_made_yet() && TryAcquireSRWLockExclusive(&making_)) {
        const SrwHeld held{making_};
        if (not_made_yet()) make_now(by, true);
    }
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
    // (One that walked off before any hungered for it no moon knapped.)
    if (made_state_.load(std::memory_order_acquire) != 1) return;
    const uint64_t b = made_bytes_;
    g_alive[0].fetch_sub(1, RELAXED);
    g_alive[1].fetch_sub(b, RELAXED);
    auto& by = g_alive_by[texevents_size_class(b)];
    by[0].fetch_sub(1, RELAXED);
    by[1].fetch_sub(b, RELAXED);
    g_retired[kind].fetch_add(1, RELAXED);
    // Galloping offering still sniff it, and trail not yet gallop call sound it (shard of meat pile of planted hide
    // paintings).
    if (kind == TEX_MIP_HANDLE && rest == SHADER_READ && texspares_fits(desc, b))
        texspares_toss(desc, b, ready() ? rest : stands, std::move(made_texture_));
    else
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

}  // Namespace vicious::gpu::resource

// ======================================================================== the registry, the queue, the reads

namespace vicious::gpu::resource {

namespace {

// Drum beats numbered in their marching order: carving carries tail drum beat's tally, so doubt about carving settled
// by later drum beat at footpath (wet born tally that rock), whatever hide painting that drum beat knapped.
std::atomic<uint64_t> g_serial{1};

std::mutex g_registry_lock;
TexRegistry g_registry;

// One drum beat at sun time: book of names decision, big tribe hide painting and carry up.
std::mutex g_event_lock;

// Queued carry up's pebbles. Big beast walks off cave window hole call sounds as it from window hole's scratch to
// cave's letting go (on old cave GPU sniffs it that rock at each paint stroke), so pebbles hunger for not sniff in
// belly
// title's call: the texture thread reads and detiles them (`read_late`),
// Or drink dry that paws at carry up head. Letting go of cave marks carry up (`release`, before cave trots): sniff
// that dusks behind mark thrown away, and empty paw dawns.
enum class LateBytes : uint8_t {
    // Not sniff yet.
    Waiting,
    // One hunter looking them.
    Reading,
    // In carry up cave (basket and step count in it; empty paw: they not detiled, no twin), with pebbles counted
    // against tied.
    Read,
    // Drink dry dug out no carry up cave for them: they squat for one behind one.
    Refused,
    // Their cave released head: no twin, just drag to spell-sniff mood.
    Dropped,
};

// Carry up whose pebbles sniff behind drum beat (`LateBytes`).
struct Late {
    TexHostedRef hosted;
    const TexShape* shape = nullptr;
    uint64_t address = 0;
    std::mutex lock;
    LateBytes state = LateBytes::Waiting;
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    uint64_t counted = 0;
    // Told when sniff dusks or carry up let fall (drink dry squats for sniff hide painting hunter in).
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

// Carry up squatting for drink dry, and sunrise drum beat wandered in in.
struct Pending {
    LateRef late;
    uint64_t frame = 0;
};

// Carry up cave book of names's twins hack from, so that drum beat no knap basket of own: basket of ARENA_BYTES,
// ground drawing, and pebbles hack from it. Drink dry's twins bone noted before arena's one behind hack, and trail
// clutches basket till it gallop.
struct UploadArena {
    Com<ID3D12Resource> buffer;
    uint8_t* data = nullptr;
    uint64_t used = 0;
};

// Carry up cave hack lacks (`cut`): basket of own of that many pebbles, or wet born arena.
struct Want {
    bool arena = false;
    uint64_t len = 0;
};

// Carry up cave knapped for `Want`, with no knot clutched (`make_upload`).
struct UploadMade {
    bool arena = false;
    Com<ID3D12Resource> buffer;
    uint8_t* data = nullptr;
};

// Carry ups in drum beat marching order, nests drum beats scratched, and nests to knap empty paw; drunk dry at each
// offering.
struct UploadQueue {
    std::vector<Pending> uploads;
    // Big beast nests drum beats scratched, to knap at drink dry.
    std::vector<uint64_t> mirrors;
    // Big beast nests pointing at hide painting whose heights with pebbles skin shed, knapped one more sun at drink
    // dry behind twin (`filled_read`).
    std::vector<uint64_t> remakes;
    // Big beast nests to knap empty paw at drink dry if their big tribe nest still points at that hide painting (cave
    // released).
    std::vector<std::pair<uint64_t, TexHostedRef>> unbind;
    // Carry up pebbles squatting.
    uint64_t bytes = 0;
    std::optional<UploadArena> arena;
    // Fat arenas hoarded to hack from one more sun one time empty paw clutches shard of them (no more than
    // KEPT_ARENAS).
    std::vector<UploadArena> kept;
    // Uploads into title texture objects' host copies (the video planes),
    // In drum beat marching order, their pebbles grabbed at drum beat (`texevents_take_objects`).
    std::vector<TexObjectUpload> objects;
};

std::mutex g_queue_lock;
UploadQueue g_queue;
// Whether `objects` holds any (written under the lock): each submission asks,
// And just video flat grounds drop any that rock.
std::atomic<bool> g_objects_wait{false};

template <typename F>
auto with_queue(F&& f) {
    std::lock_guard g(g_queue_lock);
    return f(g_queue);
}

// Carry up cave `want` grunts for for. Shouted at with no knot clutched: creation spirit tamer shout.
std::optional<UploadMade> make_upload(const Want& want) {
    if (!host_device()) return std::nullopt;
    // Behind refusal big tribe walked off lone for moment: what fire spirit sniff wanders in home on own feet
    // (`kept_free`).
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

// What hack tossed: hack and cave not swung any more; or cave it lacks (`want`, with no hack).
struct CutOut {
    std::optional<TexCut> cut;
    std::optional<UploadMade> spare;
    Want want;
};

// Hoarded arena that empty paw clutches shard of any more, grabbed out of hoarded ones to hack from one more sun from
// dawn. Shard clutches arena till twin out of it gallop (offering that hurls it buries it) or it let fall, so arena
// clutched by waiting row lone one fire spirit no longer sniffs.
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

// `len` pebbles of carry up cave on PLACEMENT, hack from arena, or what must knapped head. `made`, cave knapped for
// earlier `Want` of same `len`: basket of own grabbed; arena swaps hide current one just if that still lacks room.
// What no swung any more (knapped arena, or one it hide swapped) handed home, to wave on trot behind knot. Fat arena
// hoarded in stead (as fewer than KEPT_ARENAS), and hoarded one empty paw clutches any more hack from one more sun
// before wet born one grunted for for.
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
// On waiting row with hack in same knot slice. `may` decides under knot if so to hack at all (empty paw if not).
//
// The lock protects the queue only: memory to be made (a new arena, or a
// Basket of own over OWN_UPLOAD) knapped with knot wave on trot (`make_upload`), so that drinks dry no clutched up by
// creation; next sun
// the lock is taken again, `may` decided again, and the cut made with the
// Wet born cave, that swaps hide arena just if it still lacks room (other hack knapped one meanwhile; spare wave on
// trot behind knot).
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

// Sniffs of big beast cave (`texevents_read_runs`).
thread_local std::vector<uint8_t> t_read;

// Dawns of carvings whose tail sniff lacked heights (`filled_watch`).
std::mutex g_lacking_lock;
std::set<uint64_t> g_lacking;
// Tail of them squinted at: dance trots on behind it, so that each one turn.
uint64_t g_looked = 0;
// Since dawn: sniffs that lacked heights, nests knapped one more sun for shed skin of head height with pebbles,
// sniffs one more sun for heights wander in since.
std::array<std::atomic<uint64_t>, 3> g_filled{};

void send_late(const LateRef& late);

// Behind `late`'s sniff (`read_late`), whose hide painting notched down `before` as head height with pebbles at sniff
// before: one that lacks heights
// watched, and if the level its views start at changed, the slots showing
// It knapped one more sun at drink dry that hurls this twin (window hole's hoarded twins dusk,
// `descriptor::stage::left`).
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
// Lice hunt: heights carving points at no all that rock at sniff (`missing` pebbles of them, sniff as zeros):
// counted, and followed till later drum beat at footpath or carving's letting go (DOUBT_NOT_THERE), so smoke sign
// howls out how mammoth long such zeros pointed at. Shouted at with book of names's knot clutched.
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

// Sniffs and detiles `late`'s pebbles if no that done, done by other looker (drink dry next sun squats for it) or of
// no swing any more. `by_drain`: drink dry sniffs what hide painting hunter no have pawed at; hide painting hunter
// walks off carry up over carry up tied to drink dry.
void read_late(Late& late, bool by_drain) {
    {
        std::unique_lock g(late.lock);
        while (by_drain && late.state == LateBytes::Reading) late.settled.wait(g);
        if (late.state != LateBytes::Waiting) return;
        late.state = LateBytes::Reading;
    }
    VICIOUS_GPU_ZONE("texture events: detile");
#ifdef VICIOUS_DIAGNOSTICS
    const auto began = std::chrono::steady_clock::now();
#endif
    // Sniff that dusks by spirit anger tossed home: drink dry's turn, next sun one behind drink dry's, and those that
    // squat for it trot on. What it counted with trots out of tied one more sun.
    struct Claim {
        Late& late;
        const bool by_drain;
        uint64_t charged = 0;
        // Till it settled: behind that other looker can it.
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
    // No knot clutched over sniff: letting go marks carry up and trots on.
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
    // Big tribe hide painting, if no nest hungered for it yet: this rock, on hide painting hunter, for nearly each
    // one. One big tribe no cave for no twin, and carving walks off: window holes sniff empty paw.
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
        // No carry up cave: drink dry's turn, next sun one behind drink dry's.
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
        // Released as it sniff: pebbles any bone.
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

// `read_late`, where sniff that fails (no cave for it) walked off to one behind one that grunts for for it, and
// howled out.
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

// Hide painting hunter's hand-over: carry ups in marching order hurled.
struct LateChannel {
    std::mutex lock;
    std::condition_variable wake;
    std::deque<LateRef> items;
};

// Hands `late` to hide painting hunter, woken at head one. Without hunter drink dry sniffs it.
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

// Each WATCH_FRAMES sunrises (at drink dry): carvings whose tail sniff lacked heights squinted at one more sun,
// WATCH_EACH at sun time and round all of them, and one with more heights that rock this sun sniff one more sun, as
// drum beat of same window hole (`texevents_placed`).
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
        // (Not sniff yet, or sniff queued: that sniff notches down heights.)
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

// Nests notched down no more than (TexRegistry::note_creation); past it notches down dawn one more sun.
constexpr size_t CREATION_MOST = size_t(1) << 16;
// Nests notched down, knapped one more sun, and sun times notches down woken one more sun, since dawn.
std::atomic<uint64_t> g_creation[3];

}  // Namespace

// ---------------------------------------------------------------- the registry

// How many of book of names's notches down by nest (`by_handle`, `lingering`, `creation_of`) that rock this sun for
// nests of plant (nests that chew together one told apart by book of names): counted with book of names locked, up
// before notch down trots in and down behind it out. Nest whose plant empty paw in no ground drawing, and hunters
// that howl out it points at no hide painting hunger for no turn at book of names.
constexpr size_t SLOT_PLACES = size_t(1) << 20;
std::array<std::atomic<uint8_t>, SLOT_PLACES> g_slot_notes{};
// same of nests let loose and clutched (`g_freed`).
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
    // Nest points at hide painting at same footpath (heights wandered in or trotted): notches down stay where they.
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
    by_handle.insert_or_assign(handle, s);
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

// Old cave's nest call sounds grip's cave and points at heights one time they hauled, scratched one more sun or not;
// ours sniff empty paw till big beast's one behind scratch of nest, twin or tie, and chant that picks hide paintings
// by notch no tie. So nest notched down under grip, and drink dry that hurls grip's head hide painting knaps it one
// more sun with nests that point at grip (`texevents_slots_showing`, Host::mips_send), under `texevents_hold` as
// they. Nest scratched since notched down anew or not at all (`show`).
void TexRegistry::note_creation(uint64_t handle, const vicious_gpu_view_words& view, const TexFound& found) {
    if (found.miss != TEX_MISS_CREATION || !placed_shader(view)) return;
    // Grips that no moon snatched hide painting walk off their notches down at tail of: bounded.
    if (creation_of.size() >= CREATION_MOST) {
        creation.clear();
        for (const auto& noted : creation_of) slot_left(noted.first, 1);
        creation_of.clear();
        g_creation[2].fetch_add(1, RELAXED);
    }
    const uint64_t at = view_address(view.desc);
    creation[at].push_back(handle);
    slot_known(handle);
    creation_of.insert_or_assign(handle, at);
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
            // Piecewise twin skips what no that rock: zeros head, not pebbles of earlier sniff of this hunter's.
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

// Planted hide painting whose sniff dug out leafs of finer heights not that rock (zeros, black) pointed at from head
// height whose pebbles all that rock (`find`, `texevents_shown_from_levels`); nests knapped one more sun when that
// height sheds skin (`filled_read`), and cave squinted at one more sun each WATCH_FRAMES sunrises till all heights
// that rock, sniff one more sun one time more of them (`filled_watch`).

// (Flat rocks beside fire: four, twelve where fire pit is wide. Stones put down there need no walk from river when
// fire wants them. All rocks dragged there at first stone, while tribe still sleeps: dragging one in hunt makes hunt
// stumble. Rock swept only when no hand holds a stone of it. All rocks busy, tribe has no fire spirit of that kind, or
// other hunter stands there: river, as ever.)
std::optional<TexCut> near_cut(uint64_t len) {
    constexpr uint64_t LEAST = uint64_t(64) << 10, ROCK = uint64_t(8) << 20;
    constexpr size_t FEW = 4, MANY = 12;
    constexpr uint64_t WIDE = uint64_t(10) << 30;
    static const bool on = core::step_on("H4");
    len = round_up(len, PLACEMENT);
    if (!on || len < LEAST || len > ROCK) return std::nullopt;
    static std::mutex lock;
    static std::array<UploadArena, MANY> rocks;
    static size_t have = 0, now = 0;
    static bool asked = false;
    std::unique_lock g(lock, std::try_to_lock);
    if (!g) return std::nullopt;
    const auto take = [&](UploadArena& a) {
        const uint64_t at = std::exchange(a.used, a.used + len);
        return TexCut{a.buffer, at, a.data + at};
    };
    if (!asked) {
        asked = true;
        vicious_gpu_figures card{};
        const size_t most = vicious_gpu_cardmem_figures(&card) != 0 && card.budget >= WIDE ? MANY : FEW;
        while (have < most) {
            uint8_t* data = nullptr;
            Com<ID3D12Resource> buffer(
                static_cast<ID3D12Resource*>(vicious_gpu_host_card_mapped_buffer(UPLOAD_POOL, ROCK, 0, &data)));
            if (!buffer || !data) break;
            name_host(buffer.get(), [] { return std::string("texture uploads' memory on the card"); });
            rocks[have++] = UploadArena{std::move(buffer), data, 0};
        }
        logf(Level::Info, TEXEVENTS_TARGET, "texture uploads of {} KB to {} MB go through {} MB of the card's memory",
             LEAST >> 10, ROCK >> 20, (have * ROCK) >> 20);
    }
    if (have != 0 && rocks[now].used + len <= ROCK) return take(rocks[now]);
    for (size_t i = 1; i <= have; i++) {
        const size_t next = (now + i) % have;
        if (vicious_gpu_upload_unshared(rocks[next].buffer.get()) == 0) continue;
        rocks[next].used = 0;
        now = next;
        return take(rocks[now]);
    }
    return std::nullopt;
}

std::optional<TexCut> texevents_upload_memory(uint64_t len, bool beside) {
    if (beside)
        if (auto c = near_cut(len)) return c;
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
    // (Thousands two as big beast rivers: profile's mammoth long sunrises gallops of these.)
    VICIOUS_GPU_ZONE("texture events: a view placed");
    std::lock_guard one(g_event_lock);
#ifdef VICIOUS_DIAGNOSTICS
    const auto began = std::chrono::steady_clock::now();
#endif
    const uint64_t address = view_address(desc);
    // Mip nest's hide painting thing before head heights: no cave (`tex_mip_slot_texture_create_unplaced` 0x14501F1A0
    // window holes GPU footpath 0, with 15 heights and 4095 slices, unclamped). Big beast sniffs it just behind
    // swap-in tossed it grip and scratched window hole one more sun; till next sun nest empty paw.
    if (address == 0) {
        texevents_add(AT_NO_MEMORY, 1);
        return;
    }
    // (grip's window holes `mips::view`'s.)
    if (is_handle(address)) return;
    // Hauled hide painting of hide's lumps at grip: window hole in hide's lump counted (`mips::arena_texture`, must
    // 0), and served as before.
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
    {
        TexRegistryLock r;
        if (auto it = r->entries.find(address); it != r->entries.end()) {
            if (it->second.key != key) kind = TEX_OTHER;
            else kind = it->second.first == first ? TEX_AGAIN : TEX_LEVELS;
        }
        // Other carvings this drum beat's stretch meets, with their drum beats.
        for (uint64_t a : r->meeting(address, address + std::max(shape->len, uint64_t(1)))) {
            if (a == address) continue;
            if (auto e = r->entries.find(a); e != r->entries.end()) others.emplace_back(a, e->second.serial);
        }
        if (!others.empty()) texevents_add(AT_OVERLAPS, 1);
    }
#endif
    texevents_add(AT_EVENTS + kind, 1);
    // Described this rock; knapped by head that hungers for it (`TexHosted`). Drum beat at footpath, way of lying and
    // heights of carving that rock (refill) snatches wet born one too: stuffed for head sun time, carry ups trot up
    // on twin waiting row beside fire spirit's toil (Host::texture_send's head stuffs), and
    // views showing the entry are made again on it (`told`); the old one
    // Walks off one time empty paw clutches it.
    // (Its number is mip grip's too, and mip grip's skin comes off rock in mood of its own: this one is raw, so new.)
    TexHostedRef hosted(TexHosted::make(*shape, kind == TEX_AGAIN ? TEX_NEW : kind));
    static const bool apart = core::step_on("C5");
    if (hosted) hosted->still = apart;
    if (!hosted || !shape->footprints(hosted->desc)) {
        refused(AT_REFUSED);
        return;
    }
    // (pebbles sniff behind this shout: `Late`.)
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
        // Each overlap followed till one of two carvings later drum beat or walks off; so pointed at heights not that
        // rock at sniff.
#ifdef VICIOUS_DIAGNOSTICS
        for (const auto& other : others)
            texevents_follow(DOUBT_OVERLAP, other, std::pair{address, serial}, frame, std::string());
#endif
        // Under book of names's knot: waiting row's marching order book of names's.
        hosted->queued.fetch_add(1, RELAXED);
        with_queue([&](UploadQueue& q) { q.uploads.push_back(Pending{late, frame}); });
    }
    told(address);
    {
        // (Row swept meanwhile: looker spies "dropped", stalks on.)
        VICIOUS_GPU_ZONE("texture events: the placement handed to the reader");
        send_late(late);
    }
#ifdef VICIOUS_DIAGNOSTICS
    texevents_add(AT_EVENT_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                            std::chrono::steady_clock::now() - began)
                                            .count()));
#endif
}

// Notched down with bone note scratched under knot each knapping clutches over sniff of bone note and judgement
// (`descriptor` `event_record`), so knapping that sniffs bone note digs out it notched down, and one that sniffs bone
// note before digs out notch down before.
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

// Hide paintings big beast planted in `[base, base + len)`, for scratch of hole digger whose arena that (hide
// paintings of hides's lumps: mip hide painting at grip, not footpath).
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

}  // Namespace vicious::gpu::resource

// ======================================================================== records, holds, lingers, releases

namespace vicious::gpu::resource {

namespace {

#ifdef VICIOUS_DIAGNOSTICS
// Lice hunt, since tail scratch: twins drunk dry by sunrises from their drum beat (0, 1, 2, 3-4, 5-8, more), of
// carving's head twin and of later one; most sunrises; tongue step ties's picks of book of names hide painting with
// twin queued and not drunk dry (head, later one), and picks in all.
std::array<std::array<std::atomic<uint64_t>, 6>, 2> g_waits{};
std::atomic<uint64_t> g_wait_most{0};
std::array<std::atomic<uint64_t>, 3> g_picks{};

// Lice hunt, `draw` `readable`: tongue step ties `desc` (planted window hole of book of names's): heights against
// those big tribe hide painting pebbles of (texlevels).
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

// `texevents_lookup`, in book of names as it stands under knot. `at`: carving at window hole's footpath with telling,
// if that rock one.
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
    // (window hole with no heights, multisampled, walked off as it where it clutched all.)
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

// Big beast nest whose big tribe nest hoards pointing at hide painting it showed (`texevents_hold`).
struct SlotHeld {
    // Bone note it clutched from (bone key `descriptor::host`'s `made` for it) and hide painting that bone note
    // points at.
    uint64_t key = 0;
    TexHostedRef hosted;
    // Offerings woken and sunrise when clutch woke.
    uint64_t started = 0;
    uint64_t frame = 0;
    // Drink dry knapping it this sun (`texevents_due`).
    bool due = false;
    // It showed empty paw when clutch woke: knapping one time twin gallops head flip, as others'.
    bool nothing = false;
};

std::mutex g_held_lock;
std::map<uint64_t, SlotHeld> g_held;
// How many `g_held` has: with none, a making does not take its lock.
std::atomic<uint64_t> g_holding{0};
// Lowest offering that nest clutched and not due yet stands behind, as watcher counted them tail.
std::atomic<uint64_t> g_next_due{UINT64_MAX};
std::atomic<bool> g_watched{false};
#ifdef VICIOUS_DIAGNOSTICS
// Lice hunt, since tail scratch: most offerings and sunrises nest clutched for.
std::array<std::atomic<uint64_t>, 2> g_held_most{};
#endif

// Counted as flip.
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

// Clutch of nest at `handle`, grabbed out (under `g_held_lock`).
std::optional<SlotHeld> held_remove(uint64_t handle) {
    auto it = g_held.find(handle);
    if (it == g_held.end()) return std::nullopt;
    SlotHeld h = std::move(it->second);
    g_held.erase(it);
    g_holding.fetch_sub(1, RELAXED);
    return h;
}

// If so scratch that points at `fresh` in nest this sun wanders in before each trail that can sniff nest ordered
// behind twin: empty paw if not; else if so empty paw gallops on fire spirit (twin not hurled yet, each offering
// woken finished).
std::optional<bool> exposure(const TexHosted& fresh) {
    if (fresh.copied_before_any_reader()) return std::nullopt;
    return finished_now() >= started_now();
}

// Tallys scratch that wandered in as trail gallop before twin (knapping or clutch woken), apart when empty paw
// galloped.
void exposed(size_t cls, std::optional<bool> early) {
    if (!early) return;
    texevents_add(*early ? AT_IDLE + cls : AT_EXPOSED + cls, 1);
}

#ifdef VICIOUS_DIAGNOSTICS
// Lice hunt: head offering whose trails `fresh`'s twin trots up trail of: drink dry's, or one behind one if it no
// have drunk dry.
uint64_t copy_before(const TexHosted& fresh) {
    const uint64_t sent = fresh.sent.load(RELAXED);
    return sent == 0 ? started_now() + 1 : sent;
}
#endif

// Nests that point at hide painting whose cave big beast released: offering whose trails tail hurled when drink dry
// heard of it, sunrise next sun, nest and hide painting.
struct Lingering {
    uint64_t number = 0;
    uint64_t frame = 0;
    uint64_t handle = 0;
    TexHostedRef hosted;
    // Offering whose landing lets it go, known once its sunrises trotted by (0: no yet).
    uint64_t stamp = 0;
};
std::mutex g_linger_lock;
std::vector<Lingering> g_linger;
std::atomic<uint64_t> g_lingering{0};

// Big beast nest big beast let loose (`texevents_slot_freed`) as it showed hide painting of book of names or released
// one: big tribe nest hoards pointing at that hide painting (`texevents_freed_held`) till `slotfree` tosses nest home
// to big beast's pond (`texevents_slot_returning`).
struct SlotFreed {
    // Offerings woken and sunrise at loose.
    uint64_t began = 0;
    uint64_t frame = 0;
    // Hide painting nest points at, hoarded breathing as it.
    TexHostedRef showed;
};
// By title slot. Lock order: the registry's lock, and `g_held_lock` and
// `g_linger_lock`, before this one; none of the layer's is taken under it.
std::mutex g_freed_lock;
std::map<uint64_t, SlotFreed> g_freed;
// How many `g_freed` has: with none, a making does not take its lock.
std::atomic<uint64_t> g_freed_count{0};
#ifdef VICIOUS_DIAGNOSTICS
// Lice hunt, since tail scratch: most offerings and sunrises let loose nest clutched for.
std::array<std::atomic<uint64_t>, 2> g_freed_most{};
#endif

// Cave `[start, start + len)` clutches no hide painting any more: carvings waking that rock walk off book of names,
// their queued carry ups let fall, and nests pointing at hide paintings of stretch point at released hide paintings
// from this rock on (`texevents_linger`, from one behind drink dry). Carvings removed.
void release(uint64_t start, uint64_t len, size_t why) {
    if (len == 0) return;
    texevents_add(why, 1);
    const uint64_t end = start + len < start ? UINT64_MAX : start + len;
    // The staged views' entries of every view written of the range end,
    // If so or not book of names carving that rock.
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
                    // (notch down stays one: out of one ground drawing, into other.)
                    r->lingering.insert_or_assign(handle, std::pair<TexShown, TexHostedRef>{s->second, hosted});
                    r->by_handle.erase(s);
                }
                unbind.emplace_back(handle, hosted);
            }
        }
        with_queue([&](UploadQueue& q) {
            // Before cave trots: sniff of it that no have lain down thrown away (`read_late`), and empty paw dawns.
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
    // (Call sounds shouted away from mammoth stone.)
    for (uint64_t a : gone) told(a);
}

}  // Namespace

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

// Big beast nest at `handle`, notched down by `texevents_hold` as pointing at hide painting it judged, no knapped of
// it (big tribe no cave for it, or window hole no fit it): it sniffs empty paw and points at no hide painting of book
// of names.
void texevents_unshown(uint64_t handle) {
    TexRegistryLock r;
    r->forget_slot(handle);
}

// Big beast nest at `handle` points at no hide painting of book of names any more.
void texevents_not_shown(uint64_t handle) {
    if (!slot_unknown(handle)) {
        TexRegistryLock r;
        r->forget_slot(handle);
        r->forget_creation(handle);
    }
    texevents_not_held(handle);
}

// Bone note at `handle` call sounds window hole that no book of names's, or empty paw: clutch of nest for book of
// names hide painting over.
void texevents_not_held(uint64_t handle) {
    if (g_holding.load(RELAXED) == 0) return;
    std::lock_guard g(g_held_lock);
    if (held_remove(handle)) given_up(GAVE_UP_OTHER_VIEW);
}

// ---------------------------------------------------------------- holds
//
// Big tribe scratches nest from CPU, and root hand prints declare their stone tables's totems volatile: trail sniffs
// nest when it gallops. Trail of offering hurled before twin into wet born hide painting can gallop behind scratch
// and before twin: it sniff wet born hide painting unfilled and in twin mood. Such scratch squats as nest points at
// same hide painting at other heights, or at same heights at other footpath or in big tribe hide painting knapped
// since (big-beast own nest rewritten by mip swap-in or let fall, fresh stretch's swap-in, let fall and haul home,
// `texevents_same_but_place`), that each trail can sniff: nest clutched on it till wet born hide painting's twin on
// waiting row and each offering hurled before it finished (`TexHosted`'s `sent`); next sun drink dry knaps it
// (`texevents_due`). Nest that showed empty paw clutched as it in same way: big beast's trails hurled before scratch
// no tie it, but chant that picks hide paintings by notch sniffs whatever nest data call sounds, and no trail's ties
// point at that. Wet born hide painting shard of meat pile that stays (texheap) and clutches what hide painting
// before it clutched, so sniff before twin it points at that hide painting's texels: spied as hide paintings flashing
// garbage where they haul in, in driven gallop with empty paw hoarded and meat piles not growing (cardmem), 1.8 such
// makings sunrise, and not with them clutched. Nest that showed other hide painting, or bone note copied into it,
// knapped in one breath, as old cave's scratch: nest of other hide painting big beast's to reuse one time no trail
// sniffs it, and each trail hurled behind scratch ordered behind twin.
//
// Bone note at mip grip nest points at (`mips`) no such scratch, whoever scratched it: grip call sounds one hide
// painting, so nest points at that hide painting at other residency, and it clutched as big-beast own nest. Middle
// man knaps each nest pointing at grip one more sun when grip's hide painting exchanged (`Host::mips_send`), copied
// carvings of big beast's stone tables among them (`descriptor` `copy_simple`), from bone notes big beast no scratch
// next sun: trails hurled before sniff those nests, and knapped in one breath they sniff wet born hide painting
// before twin of heights it hoards.
//
// What nest points at includes hide painting whose cave big beast released since (`texevents_linger`): old cave's
// nest call sounds that cave till this scratch. Bone note with no hide painting yet (creation window hole's) walks
// off such nest as it. Nest big beast let loose since points at empty paw (`texevents_slot_freed`): bone note
// scratched that rock one behind other window hole's, and knapped as from empty paw. (Till big beast's pond nest home
// big tribe nest hoards what it showed at loose: `texevents_freed_held`, grunted for before this.)
//
// Nest knapped of hide painting judged this rock (`TexHold`'s `found`), sniff under same knot: mip grip's hide
// painting exchanged by storage digger (`mips` `complete`) or knapped carving by drink dry (`texevents_handle_sent`),
// and two looking behind decision dig out one behind one with no clutch. Mip grip's hide painting that no drink dry
// hurled squats at tail of carving and no dug out this rock (`texevents_handle_shows`).
//
// Nest knapped notched down under that hide painting in same step (by grip and by footpath, `TexRegistry`'s
// `by_handle`), or as pointing at empty paw of book of names when that rock empty paw. So shed skin of book of names
// wanders in either before judgement, that spies it, or behind notch down, and digs out nest: exchange of mip grip's
// hide painting (`texevents_handle_shows`, `texevents_handle_sent`) knaps it one more sun
// (`texevents_slots_showing`), and letting go waves on it linger on hide painting (`release`), both under knot over
// knapped bone keys (`descriptor::host` `HostHeap::remake`, `HostHeap::unmake_shown`), that knapping clutches till
// nest scratched. Knapping that digs out hide painting no can pointed at grabs notch down home (`texevents_unshown`).
TexHold texevents_hold(uint64_t handle, uint64_t key, const vicious_gpu_view_words& view, bool for_draw) {
    TexHold out;
    if (!placed_shader(view)) {
        out.found = found_none(TEX_MISS_OTHER, -1);
        return out;
    }
    bool his_turn = false;
    if (g_holding.load(RELAXED) > 0) {
        std::lock_guard g(g_held_lock);
        auto it = g_held.find(handle);
        if (it != g_held.end() && it->second.key == key) {
            if (!it->second.due) {
                if (for_draw) texevents_add(AT_HELD_BINDS, 1);
                out.keep = true;
                return out;
            }
            his_turn = true;
        }
    }
    const uint32_t* desc = view.desc;
    const uint64_t address = view_address(desc);
    const Words new_key = resource_placed_desc_key(view.resource);
    const uint32_t new_first = resource_first_mip(desc, 16);
    TexFound texture;
    // No hide painting to point at (and if so nest points at released one), or hide painting with what nest showed.
    bool none = false, released = false;
    TexHostedRef fresh;
    size_t cls = SHOWED_NOTHING;
    std::optional<bool> early;
    bool keep = false;
    TexMaking diag{};
    diag.early = -1;
    diag.moved = -1;
    TexHostedRef let_go;  // Let fall behind knot
    {
        TexRegistryLock r;
        // What nest knapped of if it knapped: sniff under knot decision grabbed under.
        const TexEntry* e = nullptr;
        texture = find(*r, view, &e);
        // What nest points at: hide painting of book of names, or one whose cave big beast released since
        // (`release`), that nest points at till it knapped one more sun or trails finished.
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
            released = lingers;
            // (Hoarded on released hide painting; else knapped empty paw.)
            if (!released) r->show(handle, view, texture, let_go);
            none = true;
        } else {
            fresh = e->hosted;
            auto w = r->written.find(handle);
            const bool own = w != r->written.end() && w->second == key;
            // Bone note call sounds mip grip nest points at: same hide painting by call sound, nest's own bone note
            // or not.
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
                // (At same footpath too: hide painting's heights let fall and hauled one more sun, or cave released
                // and tossed out one more sun for same window hole, since nest knapped. Bone note call sounds window
                // hole nest points at, of big tribe hide painting knapped since and not stuffed yet.)
                cls = moved_or_in_place(*shown);
            } else {
                cls = SHOWED_OTHER;
            }
            const bool same_one = cls == SHOWED_IN_PLACE || cls == SHOWED_MOVED;
            if (lingers) texevents_add(AT_LINGER_MADE + (same_one ? 1 : 0), 1);
#ifdef VICIOUS_DIAGNOSTICS
            // Judged on carving's hide painting as newer one of grip squats for drink dry that hurls it
            // (`texevents_handle_shows`).
            if (!r->waiting.empty() && r->waiting.count(address) != 0) texevents_add(AT_HANDLE_MADE_WAITING, 1);
#endif
            // same hide painting at two residencies, volume's (`texevents_same_texture`).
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
            // (texlevels: nest's own bone note, or one copied into it.)
            diag.before = own ? 0 : 1;
            diag.address = address;
            diag.first = new_first;
            std::copy(new_key.begin(), new_key.end(), diag.key);
            diag.has_old = shown ? 1 : 0;
            diag.old_address = shown ? shown->address : 0;
#endif
            // Clutched on what it points at (down hill), or knapped of `texture` and notched down
            // so.
            early = cls == SHOWED_SAME ? std::nullopt : exposure(*fresh);
            // (Only shed skin to other heights: nest shows its worn hide well enough, and turning thousand nests in one
            // breath is toil for watcher, not for him who stands here.)
            const bool for_watcher = !his_turn && same_one && g_watched.load(RELAXED);
            keep = (early.has_value() && (same_one || cls == SHOWED_NOTHING)) || for_watcher;
            if (!keep) r->show(handle, view, texture, let_go);
        }
    }
    std::unique_lock<std::mutex> held_guard;
    if (g_holding.load(RELAXED) > 0) held_guard = std::unique_lock(g_held_lock);
    if (none) {
        // No hide painting to point at: knapping sniffs empty paw (and tallys why), if no nest points at released
        // hide painting: next sun it hoards it, as old cave's nest call sounds cave with empty paw hauled yet, till
        // trails finished (`texevents_linger`) or bone note with hide painting wanders in.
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
        // (Watcher counted before this one lay down.)
        if (const uint64_t behind = fresh->sent.load(RELAXED); behind != 0 && behind < g_next_due.load(RELAXED))
            g_next_due.store(behind, std::memory_order_release);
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
                // (same hide painting: later bone note call sounds what it squatted for.)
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

// Knapping `texevents_hold` wave on thru knapped nest from hide painting of book of names (`descriptor::host`
// `HostHeap::mirror`): counted, one time.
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

// Clutched nests whose hide painting's twin this sun gallops before each trail that can sniff them, or whose hide
// painting walked off book of names, marked due: drink dry knaps each one more sun (`Host::texture_send`, at each
// offering), and `texevents_hold` decides it from bone note.
bool texevents_slots_wait() { return g_holding.load(RELAXED) != 0 || g_lingering.load(RELAXED) != 0; }

void texevents_watched() { g_watched.store(true, RELAXED); }

bool texevents_slots_due(uint64_t finished) {
    return g_holding.load(RELAXED) != 0 && finished + 1 >= g_next_due.load(std::memory_order_acquire);
}

std::vector<uint64_t> texevents_due(Due which) {
    std::vector<uint64_t> due;
    if (g_holding.load(RELAXED) == 0) return due;
    std::lock_guard g(g_held_lock);
    uint64_t next = UINT64_MAX;
    for (auto& [handle, h] : g_held) {
        if (which != Due::All && h.nothing != (which == Due::Bare)) continue;
        if (h.hosted->left.load(RELAXED) || h.hosted->copied_before_any_reader()) {
            h.due = true;
            due.push_back(handle);
        } else if (const uint64_t behind = h.hosted->sent.load(RELAXED); behind != 0) {
            next = std::min(next, behind);
        }
    }
    if (which == Due::Shown) g_next_due.store(next, std::memory_order_release);
    return due;
}

// ---------------------------------------------------------------- lingers

// Nest at `handle` points at `hosted`, whose cave big beast released (drink dry up trail of offering `number`,
// `Host::texture_drain`). Old cave's nest trots on naming that cave till big beast scratches nest one more sun, and
// trail that picks nest by notch sniffs grey hide painting till next sun. So big tribe nest hoards hide painting
// (middle man's own twin): till it knapped from bone note (`texevents_hold` grabs released hide painting for what
// nest points at, and bone note of same hide painting clutched on it till twin gallops before each looker), or else
// till linger_frames() sunrises trotted by and then each offering begun by that time, and next one, finished
// (`texevents_lingered`).
void texevents_linger(uint64_t handle, TexHostedRef hosted, uint64_t number) {
    texevents_add(AT_LINGER_BEGUN, 1);
    {
        std::lock_guard g(g_linger_lock);
        g_linger.push_back(Lingering{number, frame_now(), handle, std::move(hosted)});
    }
    g_lingering.fetch_add(1, RELAXED);
}

// Nests of `texevents_linger` whose sun time over (`finished`: tail offering finished), with hide painting each
// showed: drink dry knaps each empty paw if it still points at it and linger still over next sun
// (`texevents_linger_over`). One clutched on released hide painting stays till clutch dusks (flip knaps it), and so
// one big beast let loose till `slotfree` tosses it home (`texevents_slot_returning` knaps it); one knapped from bone
// note since no among them.
std::vector<std::pair<uint64_t, TexHostedRef>> texevents_lingered(uint64_t finished) {
    std::vector<std::pair<uint64_t, TexHostedRef>> over;
    if (g_lingering.load(RELAXED) == 0) return over;
    const uint64_t frame = frame_now(), started = started_now();
    static const bool stamped = core::step_on("F5");
    // Sunrises over: trails walked down by then lie in offerings begun, or in next one.
    const auto stepped = [&](Lingering& l) {
        if (l.stamp != 0) return l.stamp <= finished;
        if (l.frame + linger_frames() > frame) return false;
        if (!stamped) return l.number <= finished;
        l.stamp = std::max(started + 1, l.number);
        return false;
    };
    {
        std::unique_lock<std::mutex> holding;
        if (g_holding.load(RELAXED) > 0) holding = std::unique_lock(g_held_lock);
        std::lock_guard all_lock(g_linger_lock);
        // Let loose nest clutched on it stays till clutch dusks (`texevents_freed_held`).
        std::unique_lock<std::mutex> freed_holding;
        if (g_freed_count.load(RELAXED) > 0) freed_holding = std::unique_lock(g_freed_lock);
        auto is_held = [&](uint64_t handle) { return holding.owns_lock() && g_held.count(handle) != 0; };
        auto is_freed = [&](uint64_t handle) { return freed_holding.owns_lock() && g_freed.count(handle) != 0; };
        size_t i = 0;
        while (i < g_linger.size()) {
            Lingering& l = g_linger[i];
            if (stepped(l) && !is_held(l.handle) && !is_freed(l.handle)) {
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
        // One knapped one more sun since points at what book of names bone notes for it: other hide painting, or this
        // one one more sun (nest let loose and tossed to other window hole of hide painting still hauled,
        // `texevents_slot_freed`).
        return r->by_handle.count(o.first) != 0;
    });
    return over;
}

// If so linger of nest at `handle`, over by `texevents_lingered`, still over: nest no clutched (`texevents_hold`),
// not clutched as let loose (`texevents_freed_held`), and points at no hide painting of book of names.
// `texevents_lingered` decides with no knapping hoarded out, and drink dry knaps nest empty paw later; grunted for
// one more sun by that empty paw under knot each knapping clutches over judgement (`descriptor::host`
// `HostHeap::unmake_shown`), so clutch woken or knapping of book of names hide painting betwixt two hoards nest. Knot
// marching order: book of names's, next sun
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

// Knapping of nest at `handle` asleep tie dug out bone note as nest knapped (`descriptor::host` `HostHeap::mirror`):
// big beast scratched home window hole nest points at, and clutch of nest for other bone note over.
void texevents_record_as_made(uint64_t handle) {
    if (g_holding.load(RELAXED) == 0) return;
    std::lock_guard g(g_held_lock);
    if (held_remove(handle)) given_up(GAVE_UP_REVERTED);
}

// Behind drink dry knapped due nest at `handle` one more sun: one still due no knapped (no spell-visible meat pile
// grip: each other knapping dusks clutch), and clutch tossed up.
void texevents_tried(uint64_t handle) {
    std::lock_guard g(g_held_lock);
    auto it = g_held.find(handle);
    if (it == g_held.end() || !it->second.due) return;
    held_remove(handle);
    given_up(GAVE_UP_NOT_MADE);
}

// Lice hunt: drink dry's makings of due nests grabbed `us`.
void texevents_flips_took(uint64_t us) { texevents_add(AT_FLIP_US, us); }

// ---------------------------------------------------------------- releases

// Big beast tossed planted lump `[start, start + len)` (hole-B footpath) home to pager (`streamed::released`).
void texevents_released(size_t start, size_t len) { release(start, len, AT_RELEASES); }

// GPU cave `[at, at + len)` of streaming hole digger's arena trotted home (pager: letting go of GPU lumps, or mip
// code's unmap). Shouted at with hole digger's knot clutched: this grabs knot of staged window holes's carvings, next
// sun two knots of own, and shouts empty paw else.
void texevents_unmapped(size_t at, size_t len) { release(at, len, AT_UNMAPS); }

// Big beast tossing window hole nest at `handle` home to pond of single
// views (`descriptor` `view_slot_freeing`, before the free): it is
// No hide painting's nest from this rock on. Pond tosses out nest let loose tail, with no sunrise tally, so bone note
// scratched that rock one behind as rule other hide painting's, and as big beast rivers many moons one of same
// telling: sniffed side by side with what nest showed (`texevents_same_texture`, `texevents_same_but_place`) it dance
// for that hide painting at other residency. So nest points at empty paw of book of names from this rock on, bone
// note no longer own, and clutch of it (`texevents_hold`) over.
//
// Big beast squats for no GPU toil at loose itself: streamed hide's nests trot one time streamer's hoard-breathing
// gallop out, sunrises that smeared it finished; skin's gift shed skin and mip record3 letting go loose one with
// sunrises in flight, whose trails pick nest by notch in their data, some of them bone noted behind loose. Old cave's
// nest call sounds grey cave for them till it scratched one more sun. So nest that showed hide painting of book of
// names, or released one, hoards pointing at it (`texevents_freed_held`) as `slotfree` hoards nest from big beast's
// pond, that it till those trails gallop; it dusks clutch just before it tosses nest home
// (`texevents_slot_returning`). Where `desc_view_pool_free` no detoured this no moon shouted at.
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
        // (One released before with drink dry or lingers old news.)
        if (shows) with_queue([&](UploadQueue& q) { q.unbind.emplace_back(handle, shows); });
        TexHostedRef shown = shows ? shows : lingering;
        // Under book of names's knot: knapping judges nest under it too.
        std::lock_guard g(g_freed_lock);
        if (g_freed.count(handle) != 0) {
            // Let loose one more sun as clutched home from pond: big beast let loose it two times (must 0).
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

// `slotfree` about to toss nest at `handle` home to big beast's pond: trails that pick it by notch from before loose
// gallop. Clutch of it (`texevents_slot_freed`) dusks, and big tribe nest knapped from bone note, that call sounds no
// window hole (empty paw), before hide painting it showed wave on trot. Behind push pond toss nest to window hole on
// any hunter, whose knapping digs out no clutch and knapped as from empty paw.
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

// If so big tribe nest of big beast nest at `handle` hoards pointing at what it showed when big beast let loose nest
// (`texevents_slot_freed`), not knapped from bone note that rock this sun, naming `view` (empty paw: no window hole,
// as behind loose). Grunted for by each knapping that shed skin nest, before any bone else judged.
//
// As clutch stands `slotfree` hoards nest from big beast's pond, so bone note call sounds no window hole and nest
// hoarded: trails that pick it by notch from before loose still gallop, and old cave's nest call sounds grey cave for
// them. Window hole that rock big beast's scratch into nest it let loose (counted, must 0): clutch dusks and nest
// knapped from it, as old cave's nest points at it from scratch on.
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

// Mip grip `handle` released (`mips::release`): carving walks off, and nests pointing at hide painting point at
// released hide painting from this rock on (`texevents_linger`).
void texevents_handle_released(uint64_t handle) { release(handle, 1, AT_HANDLE_RELEASES); }

// Mip grip `handle` (`mips`) points at `hosted`, of `shape`, of telling `key` from big beast height `first` on, from
// this sun on (exchange, queued at tail of hide painting's twins under ops waiting row's knot). `hosted` carving of
// other grips old news, or one that walked off book of names and hoarded (`mips`, hoarded hide paintings): it in book
// of names one more sun.
//
// What knapping digs out at grip (`find`, `texevents_hold`) carving's hide painting. Storage digger exchanges at any
// sun time, drink dry's among them: behind drink dry grabbed queued ops (`Host::mips_send`) wet born hide painting's
// twins trot up trail of one behind offering's trails, not this one's, and nest this drink dry knapped of it (bone
// note drum beats scratched, nest knapped one more sun, due flip) sniff by this offering's trails unfilled and in
// twin mood, with no clutch if it showed empty paw or other hide painting. So hide painting no drink dry hurled
// (`TexHosted::set_sent`) no swap hide carving: it squats at tail of it (`TexRegistry`'s `waiting`), and makings trot
// on pointing at carving's hide painting, whose twins up trail of each trail hurled from this rock on, till drink dry
// that hurls wet born hide painting's twins knaps it carving (`texevents_handle_sent`) and next sun nests that point
// at grip one more sun (`texevents_slots_showing`) under `texevents_hold`, that hoards each on grey hide painting
// till wet born one's twin gallops before each trail that can sniff it. Knapping on tie or twin points at older hide
// painting too: nest it scratches sniff by each trail that call sounds it, those of offering in drink dry among them.
//
// Hide painting old news hurled (hoarded one drunk dry before) swaps hide carving in one breath, and those squatting
// before it passed over; so any hide painting at grip with no carving yet (head: no older hide painting to point at;
// bone notes scratched before it creation window hole, empty paw). Either way staged window hole of grip knapped one
// more sun at one behind swing.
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

// Drink dry hurled `hosted`'s twins up trail of offering's trails (`Host::mips_send`, behind `TexHosted::set_sent`
// and before it knaps nests pointing at `handle` one more sun): if it squats at tail of grip's carving
// (`texevents_handle_shows`), it carving from this sun on, and those that squatted before it, exchanged earlier and
// no moon pointed at, passed over. One that squats at tail of it stays, for drink dry that hurls it.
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
        // (grip's carving walks off just at letting go, that grabs those squatting with it.)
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

// Big beast nests whose big tribe nest points at hide painting of carving at `address` (mip grip's, `mips`), and
// nests knapped empty paw from grip's creation window hole (TexRegistry::note_creation), that point at empty paw yet:
// shouter knaps them one more sun with others, and they notched down no more.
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
    // Howled out no more than each 30 s: if so big beast walks off such nests.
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

// Scratch of middle man's own into big beast cave `[at, at + len)` (`watch::writing`): carving whose stretch it meets
// counted and uploaded one more sun at one behind drink dry.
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
            // Followed till carving later drum beat or walks off.
#ifdef VICIOUS_DIAGNOSTICS
            texevents_follow(DOUBT_OWN_WRITE, {a, e->second.serial}, std::nullopt, frame_now(),
                             std::format("write {:#x}+{:#x}", start, end - start));
#endif
            e->second.hosted->queued.fetch_add(1, RELAXED);
            // (Sniff at drink dry, behind scratch.)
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

// Lice hunt: tongue step tie sniffs `view` (`draw` `readable`): if it book of names hide painting with twin queued
// and not drunk dry, counted (twin trots up trail of offering tie's trail in, so paint stroke sniffs it; what tally
// points at how many moons paint stroke bone noted betwixt drum beat and drink dry).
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

// Lice hunt: if so book of names's carving for `view` (at footpath, of telling) head twin drunk dry; empty paw: no
// such carving. Tallys empty paw, unlike `texevents_lookup`.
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

}  // Namespace vicious::gpu::resource

// ======================================================================== the drain

namespace vicious::gpu::resource {

// What squats for offering about to dawn (`Host::texture_send`): carry ups in drum beat marching order, those that
// squatted without pebbles sniff and detiled this sun. Empty paw if empty paw squats.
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
#ifdef VICIOUS_DIAGNOSTICS
    const auto began = std::chrono::steady_clock::now();
#endif
    // Each carry up that squats pebbles before it walks off waiting row, where letting go of cave still digs out it:
    // drink dry sniffs those hide painting hunter no have pawed at, and squats for one it in.
    filled_watch();
    auto waiting = [](const Pending& p) {
        std::lock_guard g(p.late->lock);
        return p.late->state == LateBytes::Waiting || p.late->state == LateBytes::Reading;
    };
    // One whose pebbles dug out no carry up cave squats for one behind drink dry.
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
        // 0: some still squat; 1: empty paw squats at all; 2: grabbed.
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
    // Hide painting no moon stuffed pointed at by no nest till pebbles hurled.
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
            // Carry up basket, and per subresource of big tribe hide painting footprint of pebbles in it.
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

// Nest pointing at released hide painting knapped empty paw (`Host::texture_send`).
void texevents_nulled() { texevents_add(AT_NULLED, 1); }

#ifdef VICIOUS_DIAGNOSTICS
// Lice hunt: nest pointing at released hide painting knapped empty paw at dusk of linger, bone note naming `view`
// (empty paw: empty paw; `descriptor::host` `HostHeap::unmake_shown`); counted if that window hole of mip grip book
// of names hide painting of telling for. Must empty paw: knapping notches down nest under grip's hide painting as it
// judges it (`texevents_hold`), so nest lingers just behind grip's letting go, and released grip's notch wanders in
// home under other litter (`mips`).
void texevents_nulled_naming(const vicious_gpu_view_words* view) {
    if (view && placed_shader(*view) && is_handle(view_address(view->desc)) && texevents_peek_ready(*view))
        texevents_add(AT_NULLED_NAMING, 1);
}
#endif

}  // Namespace vicious::gpu::resource
