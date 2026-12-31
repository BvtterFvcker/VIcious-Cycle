// Mip streaming's tricks that call sound cave, hide swapped full belly.
//
// Big beast hoarded footpath of stretch of cave where hide painting's heights lived: in hide painting's cave patch
// (+0x18) and in chore carving's cave patch (+8); it sniff heights's pebbles into stretch, knapped
// views at the address, mapped and unmapped the range's pages and gave it
// Home to hole digger. Tricks that so hide swapped full belly this rock (vicious_loader_replace, no original hoarded,
// no pebble edited): each big beast's trick transcribed path fork for path fork from decompilation and disassembly,
// nest, carving and hide painting scratches and shouts as big beast's, and just scratches that named cave skin shed.
// Where big beast grunted for hole digger for stretch, middle man hands out grip (cpp\gpu\mips\); sniff's far camp
// middle man's basket for grip's crack shed skin, and no sniff knapped for shed skin middle man grunted back from
// hide painting it on fire spirit (hoarded hide paintings: grip's stretch call sounds content, At::content); ground
// drawing elder word shed skin of grip's height lay or empty paw; loose grip's letting go; window hole at grip middle
// man's window hole. Tricks gallop where big beast's:
// mip functions on the stream tick's thread under `g_tex_mip_lock`, the
// Footpath getter and window hole carvers on whatever hunter knaps or window holes hide painting, looker where big
// beast shouts it.
//
// Tally of river pond (`xmem_stream_pool_release`) big beast's, except that pup stretch (one whose rounded bigness no
// multiple of 64 KiB: big-beast own trial at letting go) counted at bigness where old cave counted bucket boulders
// stretch lay in: heaped on to residency fresh news's tally when it handed out, grabbed from it (or released) when it
// tossed home.
//
// Hauled hide painting (hide's, planted by `tex_init_loaded_q`) clutched under three clan of grip
// (vicious_gpu_mips_hand_out_loaded), handed out with hide painting's pebbles at plant. Hide swapped full belly for
// it: `tex_init_loaded_q`, that hands out grip where big beast passed hide painting's cave to
// `tex_create_d3d_resource` and tells middle man if so
// the memory field names it once that call has returned; `tex_release`, for
// Each hide painting, that tells middle man patch no longer call sounds hauled grip; big beast's CPU lookers of
// hauled texels: eight CPU taster window hole stuffs (`tex_cpu_view_fill_*_q`), that toss their window hole plain
// cave wall of hide painting's height, hoarded for big body's life, and way of lying thing
// of this module's (plain_layout) whose vtable answers for a plain image;
// And wind's two (`tex_bc_readback_sync_level0_q`, `tex_wind_entry_level_readbacks_create_q`), that knap their carry
// back items as big beast with no twin out and toss each plain cave wall of height in big-beast own dug hole, as big
// beast's twin out, so that item owns it and lets loose it with itself. Cave walls wander in from middle man
// (level_image), on looker's hunter, that squats for fire spirit if it must. Looker's hide painting with no grip
// (big-beast own fallback hide paintings) trots big beast's way. Paint ramp's taster (`tex_colour_ramp_sample_cpu_q`)
// stands, and two shouts in it that call sound
// texture memory call this module (ramp_address, ramp_layout). One reader
// Grabs no plain cave wall: `tex_rows_u32_read_from_memory_q` sniffs hide painting's cave itself, linearly, and
// tossed cave's dawn as it planted, rebuilt by middle man (rows_from_memory). Window hole of any hide painting whose
// footpath grip middle man's window hole of grip, with hide thing or without one (placed_view).
//
// Notation: `cur` heights carving clutches this sun (qword 0 seeds 0-2), `w` heights it wants (seeds 61-63), `n`
// class's tally of heights that reload full belly (class four pebble +4 seeds 24-26), `E` class's height carvings
// (four pebble +4 seeds 0-2, one more when class bone key 0x10000000 or up hill); tally of `k` heights dawns at
// carving `E - k`. Path fork labels big beast's footpaths.
#include "app/mips.h"

#include <windows.h>


#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "app/loaderrest.h"
#include "app/place.h"
#include "app/title.h"
#include "bridge/game.h"
#include "bridge/gpu.h"
#include "bridge/gpuhost.h"
#include "bridge/gpumips.h"
#include "bridge/gputexevents.h"
#include "core/steps.h"
#include "hle/common.h"

namespace vicious::app::mips {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_mips";

// VICIOUS_PHASE_TIMES=1 (measuring gallops): what paint hunter's streaming step (title+0x4fd22d0) spent on each clan
// of toil, scratch for step of 4 blinks or more and one of sums minute. Limb in belly other tallys in both. Many
// hands drop fruit in one basket at river. This one tallys whose hand snail.
enum Part : size_t { P_STEP, P_JOBS, P_DROPS, P_HANDLES, P_READS, P_TEXTURES, P_LEVELS, P_ISSUED, P_READY, P_SWAPS, P_VIEWS, P_REWRITES, PARTS };
constexpr const char* PART_NAMES[PARTS] = {"whole step", "jobs begun",    "levels dropped", "handles", "reads asked",
                                           "textures",   "levels set",    "changes issued", "ready asked", "swaps",
                                           "views",      "views rewritten"};
struct Spent {
    uint64_t ticks[PARTS] = {};
    uint32_t n[PARTS] = {};
};
thread_local Spent* t_spent = nullptr;

class Took {
public:
    explicit Took(Part p) : part_(p), from_(t_spent ? ticks() : 0) {}
    ~Took() {
        if (!from_ || !t_spent) return;
        t_spent->ticks[part_] += ticks() - from_;
        t_spent->n[part_]++;
    }
    Took(const Took&) = delete;
    static uint64_t ticks() {
        LARGE_INTEGER t{};
        QueryPerformanceCounter(&t);
        return uint64_t(t.QuadPart);
    }

private:
    Part part_;
    uint64_t from_;
};

std::string spent_text(const Spent& s) {
    static const double each = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return 1000.0 / double(f.QuadPart);
    }();
    std::string out;
    for (size_t i = 0; i < PARTS; i++)
        if (s.n[i]) out += std::format("{}{} {:.1f} ms ({})", out.empty() ? "" : ", ", PART_NAMES[i], double(s.ticks[i]) * each, s.n[i]);
    return out;
}

std::atomic<uintptr_t> g_step{0};

// Gallops `f` with tally of what it grabbed on this hunter.
template <typename F>
uint64_t timed(F&& f) {
    static thread_local Spent all, slow;
    static thread_local uint64_t said = GetTickCount64();
    Spent s;
    t_spent = &s;
    const uint64_t from = Took::ticks();
    const uint64_t result = f();
    s.ticks[P_STEP] = Took::ticks() - from;
    s.n[P_STEP] = 1;
    t_spent = nullptr;
    LARGE_INTEGER second{};
    QueryPerformanceFrequency(&second);
    const bool long_one = s.ticks[P_STEP] * 250 >= uint64_t(second.QuadPart);
    if (long_one) hle::log(Level::Info, TARGET, "streaming step of 4 ms or more: " + spent_text(s));
    for (size_t i = 0; i < PARTS; i++) {
        all.ticks[i] += s.ticks[i], all.n[i] += s.n[i];
        if (long_one) slow.ticks[i] += s.ticks[i], slow.n[i] += s.n[i];
    }
    if (const uint64_t now = GetTickCount64(); now - said >= 60'000) {
        said = now;
        hle::log(Level::Info, TARGET, "streaming steps, the last minute: " + spent_text(all) + "; of them those of 4 ms or more: " + spent_text(slow));
        all = {}, slow = {};
    }
    return result;
}

uint64_t step(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    return timed([&] { return reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(g_step.load())(a, b, c, d); });
}

// ---- the layer (cpp\gpu\mips\) ----

namespace layer {

bool is_handle(uint64_t value) { return (value & VICIOUS_GPU_MIPS_HANDLE) != 0; }

// Plain cave wall of hide painting's height (cpu_image: height 0; level_image: height grunted for for): tight rows
// (of boulders for boulder-compressed weave), slices in marching order.
struct CpuImage {
    std::shared_ptr<const std::vector<uint8_t>> bytes;
    // Height's width and height in texels, and farness (volume's) or slices.
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t depth = 0;
    // Pebbles of one row (of boulders) in `bytes`, and rows of slice.
    uint32_t row_bytes = 0;
    uint32_t rows = 0;
};

void take_image(void* ctx, const vicious_gpu_mips_image* i) {
    auto bytes = std::make_shared<std::vector<uint8_t>>();
    if (i->bytes) bytes->assign(i->bytes, i->bytes + i->len);
    *static_cast<std::optional<CpuImage>*>(ctx) =
        CpuImage{std::move(bytes), i->width, i->height, i->depth, i->row_bytes, i->rows};
}

std::optional<CpuImage> cpu_image(uint64_t handle) {
    std::optional<CpuImage> out;
    vicious_gpu_mips_cpu_image(handle, take_image, &out);
    return out;
}

std::optional<CpuImage> level_image(uint64_t handle, uint32_t level) {
    std::optional<CpuImage> out;
    vicious_gpu_mips_level_image(handle, level, take_image, &out);
    return out;
}

void take_bytes(void* ctx, const uint8_t* bytes, size_t len) {
    auto& out = *static_cast<std::optional<std::vector<uint8_t>>*>(ctx);
    out.emplace();
    if (bytes) out->assign(bytes, bytes + len);
}

std::optional<std::vector<uint8_t>> memory_start(uint64_t handle, size_t len) {
    std::optional<std::vector<uint8_t>> out;
    vicious_gpu_mips_memory_start(handle, len, take_bytes, &out);
    return out;
}

// Mip hide painting's content but head height: scent of mip bark scroll's deer path (bark scroll bone note's +36) and
// texinfo's notch in that bark scroll.
struct Content {
    uint32_t path;
    uint32_t index;
};

}  // Namespace middle man

// Stone table of moult and where cave wall.
struct At {
    const vicious_game_mips_mips* m = nullptr;
    size_t base = 0;

    size_t f(size_t rva) const { return base + rva; }

    // Big beast's shouts. Each gift trots as fat pocket or stone stack nest.
    uint64_t call0(size_t rva) const { return reinterpret_cast<uint64_t (*)()>(f(rva))(); }
    uint64_t call1(size_t rva, uint64_t a) const { return reinterpret_cast<uint64_t (*)(uint64_t)>(f(rva))(a); }
    uint64_t call2(size_t rva, uint64_t a, uint64_t b) const {
        return reinterpret_cast<uint64_t (*)(uint64_t, uint64_t)>(f(rva))(a, b);
    }
    uint64_t call3(size_t rva, uint64_t a, uint64_t b, uint64_t c) const {
        return reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t)>(f(rva))(a, b, c);
    }
    uint64_t call4(size_t rva, uint64_t a, uint64_t b, uint64_t c, uint64_t d) const {
        return reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(f(rva))(a, b, c, d);
    }

    void pool_release(int64_t bytes) const;
    uint32_t round_size(uint32_t bytes) const;
    uint64_t name_hash(size_t texinfo) const;
    void read(size_t texinfo, uint32_t entry, uint32_t extra, uint8_t* destination, uint32_t size) const;
    void read_for(uint64_t handle, bool wants, size_t texinfo, uint32_t entry, uint32_t extra, uint32_t offset,
                  uint32_t size) const;
    void take_storage(uint64_t texture, uint64_t from) const;
    void release_ref(uint64_t texture) const;
    void set_min_mip(uint64_t texture, uint32_t first) const;
    void slot_set_min_mip(size_t texinfo, uint32_t first) const;
    bool tracked(size_t texture) const;
    std::optional<layer::Content> content(size_t texinfo) const;
};

At AT;

// (Lay before replacements planted.)
const At& at() { return AT; }

// Chore carving's texinfo seeds.
constexpr uint64_t TEXINFO = 0x1FFF'FFFF'FFFF'FFF8;

// Boulder handed to big beast code by footpath, as big-beast own stone stack boulders: 16-pebble aligned, zeroed.
template <size_t N>
struct alignas(16) Block {
    // Rounded up to straight footing: tail zeroed pebbles of boulder.
    uint8_t b[(N + 15) / 16 * 16] = {};

    size_t at() const { return reinterpret_cast<size_t>(b); }
    // Footpath for big beast code that scratches boulder.
    size_t at_mut() { return reinterpret_cast<size_t>(b); }
    void u32(size_t offset, uint32_t value) { std::memcpy(b + offset, &value, 4); }
    void u64(size_t offset, uint64_t value) { std::memcpy(b + offset, &value, 8); }
    void f32(size_t offset, float value) { std::memcpy(b + offset, &value, 4); }
    uint32_t get32(size_t offset) const {
        uint32_t v;
        std::memcpy(&v, b + offset, 4);
        return v;
    }
    uint16_t get_u16(size_t offset) const {
        uint16_t v;
        std::memcpy(&v, b + offset, 2);
        return v;
    }
    void u16(size_t offset, uint16_t value) { std::memcpy(b + offset, &value, 2); }
    uint64_t get64(size_t offset) const {
        uint64_t v;
        std::memcpy(&v, b + offset, 8);
        return v;
    }
    // 16 pebbles from big beast cave at `from`.
    void copy16(size_t offset, size_t from) { std::memcpy(b + offset, reinterpret_cast<const void*>(from), 16); }
};

// Class stone table carving (56 pebbles).
struct Class {
    size_t a;

    uint16_t word(size_t offset) const { return get<uint16_t>(a + offset); }
    uint32_t key() const { return get<uint32_t>(a); }
    uint32_t d1() const { return get<uint32_t>(a + 4); }
    uint32_t n() const { return (d1() >> 24) & 7; }
    // Telling feather 0x8000000: window hole of full belly swap drags at letting go, not at swap-in.
    bool late_view() const { return (d1() & 0x800'0000) != 0; }
    // `E`: class's height carvings.
    uint32_t entries() const { return (d1() & 7) + (key() >= 0x1000'0000 ? 1u : 0u); }
    // Carving where tally of `k` heights dawns.
    uint32_t first(uint32_t k) const { return entries() - k; }
    // Height carving's step count and leafs in fat way of lying (4 KiB units).
    uint16_t offset(uint32_t entry) const { return word(24 + 2 * size_t(entry)); }
    uint16_t pages(uint32_t entry) const { return word(32 + 2 * size_t(entry)); }
    uint16_t slices() const { return word(40); }
    uint16_t stride() const { return word(42); }
    // Fat hide painting's pebbles (+44) and in-plant base (+48).
    uint32_t size() const { return get<uint32_t>(a + 44); }
    uint16_t base() const { return word(48); }
    size_t desc() const { return a + 8; }
};

// Mip nest (16 pebbles): +0 hide painting, +8 four pebble, +11 hauls pending, +12 heights requested, +14 heights
// resident.
struct Slot {
    size_t a;

    uint64_t texture() const { return get<uint64_t>(a); }
    void set_texture(uint64_t texture) const { put(a, texture); }
    uint32_t dword8() const { return get<uint32_t>(a + 8); }
    // Big beast's pebble, that it sheds skin with locked grunts.
    std::atomic_ref<uint8_t> pending() const { return std::atomic_ref<uint8_t>(*reinterpret_cast<uint8_t*>(a + 11)); }
    uint8_t requested() const { return get<uint8_t>(a + 12); }
    void set_requested(uint32_t levels) const { put(a + 12, uint8_t(levels)); }
    uint8_t resident() const { return get<uint8_t>(a + 14); }
    void set_resident(uint32_t levels) const { put(a + 14, uint8_t(levels)); }
    // Head height window hole points at: of min(requested, resident) heights, 15 (coarsest just) for empty paw.
    uint32_t shown(Class c) const {
        const uint8_t levels = std::min(requested(), resident());
        return levels != 0 ? c.first(levels) : 15;
    }
};

// Chore carving (16 pebbles): heights and texinfo, next sun cave.
struct Entry {
    size_t a;

    uint64_t levels() const { return get<uint64_t>(a); }
    size_t texinfo() const { return size_t(levels() & TEXINFO); }
    uint32_t cur() const { return uint32_t(levels() & 7); }
    uint32_t wanted() const { return uint32_t(levels() >> 61); }
    uint64_t memory() const { return get<uint64_t>(a + 8); }
    void set_memory(uint64_t memory) const { put(a + 8, memory); }
};

// Hide painting's cave patch.
uint64_t memory(uint64_t texture) { return get<uint64_t>(size_t(texture) + 0x18); }
void set_memory(uint64_t texture, uint64_t value) { put(size_t(texture) + 0x18, value); }

// (Pebbles thrown back in pond can be fewer than pebbles handed out: tally falls below none, and chief falls on it. What
// is missing is owed now, next throwers pay.)
static uint64_t owed_paid(int64_t gives) {
    static std::atomic<int64_t> owed{0};
    int64_t debt = owed.load(std::memory_order_relaxed);
    while (!owed.compare_exchange_weak(debt, std::max<int64_t>(debt - gives, 0), std::memory_order_relaxed)) {}
    static std::atomic<bool> said{false};
    if (gives < 0 && !said.exchange(true, std::memory_order_relaxed))
        hle::log(Level::Info, TARGET,
                 std::format("mips: a streaming job gave out {} bytes more than it had set aside; the next ones given back pay for them (said once)", -gives));
    return uint64_t(std::max<int64_t>(gives - debt, 0));
}

void At::pool_release(int64_t bytes) const {
    // `xmem_stream_pool_release(bytes)`.
    static const bool owes = core::step_on("A7");
    if (!owes) return void(call1(m->calls.pool_release, uint64_t(bytes)));
    if (const uint64_t now = owed_paid(bytes)) {
        call1(m->calls.pool_release, now);
        loaderrest::freed();
    }
}

uint32_t At::round_size(uint32_t bytes) const {
    // `xmem_mip_round_alloc_size(bytes) -> bytes`.
    return uint32_t(call1(m->calls.round_size, bytes));
}

uint64_t At::name_hash(size_t texinfo) const {
    // `tex_mip_texinfo_name_hash(texinfo)`.
    return call1(m->calls.name_hash, texinfo);
}

// `xmem_stream_read_to_address_q` of height carving `entry` (from `extra` pebbles into it) of texinfo's bark scroll
// into `destination`.
void At::read(size_t texinfo, uint32_t entry, uint32_t extra, uint8_t* destination, uint32_t size) const {
    const auto& c = m->calls;
    // `tex_mip_file_offset_q(texinfo, entry)`, `tex_mip_file_object_q(file index)` (pebble +4), next sun sniff of
    // (bark scroll, step count, far camp, far camp step count, bigness).
    const uint64_t offset = call2(c.file_offset, texinfo, entry) + extra;
    const uint64_t file = call1(c.file_object, get<uint8_t>(texinfo + 4));
    using Read = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    reinterpret_cast<Read>(f(c.read))(file, offset, reinterpret_cast<uint64_t>(destination), 0, size);
}

// At::read of height carving `entry` (from `extra` pebbles into it) into `handle`'s crack shed skin at `offset` of
// stretch, `size` pebbles; when `wants` no (middle man grunted back shed skin from hide painting on fire spirit,
// vicious_gpu_mips_wants_reads) no sniff knapped, and that counted.
void At::read_for(uint64_t handle, bool wants, size_t texinfo, uint32_t entry, uint32_t extra, uint32_t offset,
                  uint32_t size) const {
    const Took took(P_READS);
    if (wants)
        read(texinfo, entry, extra, vicious_gpu_mips_read_into(handle, offset, size), size);
    else
        vicious_gpu_mips_not_read(size);
}

void At::take_storage(uint64_t texture, uint64_t from) const {
    // `tex_take_storage_or_release_deferred_q(texture, from)`.
    call2(m->calls.take_storage, texture, from);
}

void At::release_ref(uint64_t texture) const {
    // `tex_release_ref(texture)`.
    call1(m->calls.release_ref, texture);
}

void At::set_min_mip(uint64_t texture, uint32_t first) const {
    // `desc_texture_srv_set_min_mip(texture, 2, first)`.
    call3(m->calls.set_min_mip, texture, 2, first);
}

void At::slot_set_min_mip(size_t texinfo, uint32_t first) const {
    // `tex_mip_slot_srv_set_min_mip(slot index, first)`.
    call2(m->calls.slot_set_min_mip, get<uint16_t>(texinfo + 6), first);
}

bool At::tracked(size_t texture) const {
    return uint16_t(get<uint16_t>(texture + 0x12) - 1) < get<uint16_t>(f(m->globals.tracked));
}

Class class_of(const At& t, size_t texinfo) {
    const uint32_t key = get<uint32_t>(texinfo);
    return Class{t.f(t.m->globals.classes) + 56 * (size_t(key) & 0xFFF)};
}

// What call sounds texinfo's content but head height: scent of bark scroll's deer path (bark scroll bone note's +36)
// and notch in bark scroll's texinfos, as `tex_mip_texinfo_name_hash` 0x1450E2130 counting magics it. Empty paw with
// no bone note, or texinfo before bone note's texinfos.
std::optional<layer::Content> At::content(size_t texinfo) const {
    const size_t file = get<size_t>(f(m->globals.files) + 8 * size_t(get<uint8_t>(texinfo + 4)));
    if (file == 0) return std::nullopt;
    const size_t first = get<size_t>(file);
    if (texinfo < first) return std::nullopt;
    const size_t index = (texinfo - first) & 0x7'FFFF'FFF8;
    return layer::Content{get<uint32_t>(file + 36), uint32_t(index / 8)};
}

Slot slot_of(const At& t, size_t texinfo) {
    // Big beast's nest row of stones (pointing stick to it) and texinfo.
    return Slot{get<size_t>(t.f(t.m->globals.slots)) + 16 * size_t(get<uint16_t>(texinfo + 6))};
}

// `tex_create_thunk(owner, desc, cpu 1, mapping 2, placement, bind 8, gpu 0, clear, packed 0, existing 0)`, planted
// at `address` with window hole of `view_size` pebbles, as both mip camp places moult it.
uint64_t create_texture(const At& t, uint64_t owner, Class c, uint64_t address, uint64_t view_size) {
    const Took took(P_TEXTURES);
    Block<48> placement;
    placement.u64(0x10, address);
    placement.u64(0x18, view_size);
    const Block<16> clear;
    using Create = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t);
    return reinterpret_cast<Create>(t.f(t.m->calls.create_texture))(owner, c.desc(), 1, 2, placement.at(), 8, 0,
                                                                     clear.at(), 0, 0);
}

// `tex_desc_to_d3d_desc_thunk(out, desc, bind, 1)`.
void d3d_desc(const At& t, Block<56>& out, size_t desc, uint16_t bind) {
    t.call4(t.m->calls.d3d_desc, out.at_mut(), desc, bind, 1);
}

// What premise of these replacements that turns out bad paw squints like; each howled out one time (letting go moult
// prints them).
enum class Warn : size_t {
    // Hide painting with telling feather 0x40 released with cave.
    FlaggedRelease,
    // A value the title gives back, or asks about, as a handle is not one.
    NotHandle,
    // `tex_get_gpu_address` grunted for of hide painting whose cave mip grip.
    AddressOfHandle,
    // Window hole at grip thru alias-weave deer path.
    ViewOfHandle,
    // CPU looker's hide painting: empty paw, cave no grip, or grip not handed out for CPU looker.
    Reader,
    // Looker's plain cave wall no fit item.
    ReaderImage,
    // Hauled hide painting planted with no cave, or with grip old news in cave patch: no grip handed out for it.
    LoadedMemory,
    // Height's plain cave wall from middle man no measures of way of lying it laid out by.
    LoadedImage,
    // Carry back item of hauled hide painting with GPU twin far camp (+0x50): big beast bone noted twin from grip.
    LoadedCopy,
    // CPU taster window hole's way of lying from big beast (`g_tex_cpu_view_layouts_q`) missing, or for other
    // measures than hide painting's height.
    ViewLayout,
    // Paint ramp's hide painting no hauled grip's, or no plain cave wall (hide thing).
    RampTexture,
};

std::atomic<bool> WARNED[size_t(Warn::RampTexture) + 1] = {};

template <typename F>
void warn(Warn kind, F what) {
    if (!WARNED[size_t(kind)].exchange(true, std::memory_order_relaxed))
        hle::log(Level::Warn, TARGET, "mips: " + what());
}

// Path fork of big beast's trick that no transcribed (each named where it stands): one shouters no can paw at, or one
// where big beast itself freezes at breakpoint. Howled out, next sun big body freezes.
[[noreturn]] void unreached(uint64_t address, std::string_view what) {
    hle::log(Level::Error, TARGET,
             "mips: the title's branch at " + hex(address) + " was reached (" + std::string(what) +
                 "), which is not transcribed; stopping");
    std::abort();
}

// Big beast's trial at letting go: rounded bigness that no multiple of 64 KiB pup stretch (`(u16)size != 0`).
bool small(uint32_t size) { return uint16_t(size) != 0; }

// Grip for class's hide painting at `texinfo`: `kind`, from height carving `first`, of `size` pebbles grunted for;
// `hash` texinfo's call sound scent.
uint64_t hand_out(const At& t, uint32_t kind, size_t texinfo, Class c, uint32_t first, uint32_t size, uint64_t hash) {
    const Took took(P_HANDLES);
    Block<56> desc;
    d3d_desc(t, desc, c.desc(), 8);
    const bool cpu_read = hash == t.m->globals.readback_hash;
    // Big beast's window hole of cube in full belly stretch call sounds height 0 of telling shifted to stretch's head
    // height (`desc_rewrite_texture_srv_mip_range` 0x144ECC67F, 0x144ECC6C6): stretch's pebbles that cave wall.
    // Telling's row of stones bigness (+4), clan (+6, 2 cube), heights (+0xA) and feathers (+0xC, +0xD), as window
    // hole carver sniffs them from hide painting's twin.
    const size_t d = c.desc();
    const uint16_t array = get<uint16_t>(d + 4);
    const uint8_t dim = get<uint8_t>(d + 6);
    const uint8_t levels = get<uint8_t>(d + 0xA);
    const uint8_t flags12 = get<uint8_t>(d + 0xC);
    const int8_t flags13 = get<int8_t>(d + 0xD);
    const bool shifted = kind == VICIOUS_GPU_MIPS_WHOLE && dim == 2 && array < 7 && flags13 >= 0 &&
                         (flags12 & 0x10) == 0 && first != uint32_t(levels) - 1;
    vicious_gpu_mips_range range{};
    range.texinfo = texinfo;
    range.class_key = get<uint64_t>(c.a);
    range.size = size;
    for (size_t i = 0; i < 14; i++) range.desc[i] = desc.get32(4 * i);
    range.kind = kind;
    range.first = first;
    const std::optional<layer::Content> content = t.content(texinfo);
    range.content_path = content ? content->path : 0;
    range.content_index = content ? content->index : 0;
    range.cpu_read = cpu_read ? 1 : 0;
    range.shifted = shifted ? 1 : 0;
    range.has_content = content ? 1 : 0;
    return vicious_gpu_mips_hand_out(&range);
}

// Full belly grip of `size` (rounded) pebbles, counted: pup one at bigness into `counter`.
uint64_t hand_out_whole(const At& t, size_t texinfo, Class c, uint32_t first, uint32_t size, uint64_t hash,
                        int32_t& counter) {
    const uint64_t handle = hand_out(t, VICIOUS_GPU_MIPS_WHOLE, texinfo, c, first, size, hash);
    if (small(size)) counter = int32_t(uint32_t(counter) + size);
    return handle;
}

// Hunter shouted across camp behind each basket: "all asked!". Each shout, full belly market freezes. This sun he
// hoards pebbles in hand, sixteen, throws them in one trot, and at dusk of chore whatever walked off. Basket tossed
// home or skin shed one more sun: pebble head, else pebble marks bad paw shed skin.
struct Pebbles {
    uint64_t handles[16];
    uint32_t n = 0;
    bool keeps = false;

    void add(uint64_t handle) {
        handles[n++] = handle;
        if (!keeps || n == std::size(handles)) out();
    }
    void out() {
        if (n == 0) return;
        const Took took(P_ISSUED);
        vicious_gpu_mips_issued(handles, std::exchange(n, 0));
    }
    void before(uint64_t handle) {
        if (std::find(handles, handles + n, handle) != handles + n) out();
    }
};
thread_local Pebbles t_pebbles;

struct OneJob {
    OneJob() { t_pebbles.keeps = true; }
    ~OneJob() {
        t_pebbles.out();
        t_pebbles.keeps = false;
    }
    OneJob(const OneJob&) = delete;
};

void change_issued(uint64_t handle) { t_pebbles.add(handle); }

// Letting gos `handle`, full belly stretch big beast tosses home at `size` (rounded) pebbles: those pebbles if it pup
// (it counted at them), empty paw if not.
std::optional<uint32_t> release_whole(uint64_t handle, uint32_t size) {
    if (!layer::is_handle(handle)) {
        warn(Warn::NotHandle, [&] { return "a whole range given back is no handle (" + hex(handle) + ")"; });
        return std::nullopt;
    }
    t_pebbles.before(handle);
    vicious_gpu_mips_release(handle);
    return small(size) ? std::optional(size) : std::nullopt;
}

// Letting gos in-plant grip.
void release_in_place(uint64_t handle) {
    if (!layer::is_handle(handle)) {
        warn(Warn::NotHandle, [&] { return "an in-place range given back is no handle (" + hex(handle) + ")"; });
        return;
    }
    t_pebbles.before(handle);
    vicious_gpu_mips_release(handle);
}

// In-plant grip `handle` clutches heights from carving `first` on.
void set_levels(uint64_t handle, uint32_t first) {
    const Took took(P_LEVELS);
    t_pebbles.before(handle);
    if (layer::is_handle(handle))
        vicious_gpu_mips_set_levels(handle, first);
    else
        warn(Warn::NotHandle, [&] { return "an in-place texture's memory is no handle (" + hex(handle) + ")"; });
}

void drop_levels(const At& t, size_t texinfo, Entry entry, int32_t& counter);
void commit_levels(const At& t, size_t texinfo, Entry entry);
uint64_t fresh_range(const At& t, size_t texinfo, uint32_t first, uint32_t size, uint32_t view, int32_t& counter);

// Big hunt brings home many mammoths same sun. Cut all of them before supper: whole tribe waits, long nose. So: at least
// one bite each sun, and after three small moments of cutting rest hangs in cold cave till next sun (chore's own "not
// before sun" mark, +0x88). One mammoth can be fat like ten: then he is cleft where knife stands, back half hangs too
// (`cleave`). Heap that grows eight suns in a row is cut longer each sun, twice, four times, eight times, never all in one
// breath. When tribe looks at no valley (black cave wall, waiting) all is cut at once, and big beast's own "all, now!"
// walks past mark. Step cut beside paint hunter lets knife rest too when he stands there and stamps his foot.
// (Step cut beside paint hunter goes by sun it was handed at: big beast's own counter turns while it still cuts.)
thread_local const uint32_t* t_sun = nullptr;
// Paint hunter stands there till step is over.
std::atomic<bool> g_stamps{false};
bool stamps() { return t_sun && g_stamps.load(std::memory_order_relaxed); }

struct Suns {
    static constexpr uint64_t MOMENTS_US = 3'000;
    static constexpr uint32_t ROW = 8;
    uint32_t now = 0, sun = 0, row = 0, hung = 0;
    uint64_t cut = 0, all_hung = 0, all_cleft = 0;
    bool knows = false;

    // Sun counter of big beast, where its own step looks (0x4FD2321: mov ecx, [sun]; cmp ecx, [chore+0x88]).
    static const uint32_t* counter(size_t base) {
        static const uint32_t* const at = [&]() -> const uint32_t* {
            static constexpr uint8_t LOOK[] = {0x8B, 0x0D, 0x85, 0x14, 0x97, 0x05, 0x3B, 0x88, 0x88, 0x00, 0x00, 0x00};
            if (!place::same(base + 0x4FD2321, LOOK)) return nullptr;
            hle::log(Level::Info, TARGET,
                     "streaming step: a job is cut where 3 ms are over while the world shows, the rest goes on next frame");
            return reinterpret_cast<const uint32_t*>(base + 0x4FD2327 + 0x5971485);
        }();
        return at;
    }
    // All of these under big beast's knot. Chore is begun:
    void begin(size_t base) {
        const uint32_t* at = counter(base);
        now = t_sun ? *t_sun : at ? *at : UINT32_MAX;
        knows = at && now != UINT32_MAX;
        if (!knows || now == sun) return;
        row = hung == sun && now == sun + 1 ? row + 1 : 0;
        sun = now;
        cut = 0;
    }
    // Chore in hand ate `us`: enough for this sun?
    bool fed(uint64_t us) const {
        if (!knows || vicious_gpu_hostdev_world_shown() == 0) return false;
        return cut + us >= MOMENTS_US << std::min(row / ROW, 3u) || (row < ROW && stamps());
    }
    void hang(size_t job) {
        put<uint32_t>(job + 0x88, now + 1);
        hung = now;
        if (++all_hung % 1024 == 1)
            hle::log(Level::Info, TARGET, std::format("streaming step: jobs left for the next frame so far {}, {} of them cut in two",
                                                      all_hung, all_cleft));
    }
    // Chore of `us` is done and `next` lies on top of heap.
    void done(uint64_t us, size_t next) {
        const bool full = next != 0 && fed(us);
        cut += us;
        if (full && get<uint32_t>(next + 0x88) <= now) hang(next);
    }
};
Suns g_suns;

// Chore cleft at carving `at` of its ring: front half stays in `job`, back half goes behind it in waiting row as chore of its
// own, with all that was not done yet: pond's tally that front half did not eat, falls that were not told. Big beast lets
// carvings loose chore by chore, so two halves end where one did. No: heap of free chores is (nearly) bare.
bool cleave(const At& t, size_t job, uint32_t at, int32_t counter) {
    constexpr size_t FREE_ONES = 0x9C3'E110, WAITING_TAIL = 0x9C3'D810, LONG = 0x94;
    const size_t half = get<size_t>(t.f(FREE_ONES));
    if (half == 0 || get<size_t>(half) == 0) return false;
    put<size_t>(t.f(FREE_ONES), get<size_t>(half));
    std::memcpy(reinterpret_cast<void*>(half), reinterpret_cast<const void*>(job), LONG);
    const int32_t eaten = counter / 0x1'0000;
    put<uint32_t>(half + 0x68, at);
    put<int32_t>(half + 0x78, get<int32_t>(job + 0x78) - eaten);
    put<uint32_t>(job + 0x6C, at);
    put<int32_t>(job + 0x78, eaten);
    put<int32_t>(job + 0x7C, 0);
    put<size_t>(job, half);
    if (get<size_t>(half) == 0) put<size_t>(t.f(WAITING_TAIL), half);
    g_suns.all_cleft++;
    g_suns.hang(half);
    return true;
}

// in skin of `tex_mip_residency_update_q(job) -> issued seq` 0x140122CE0, with `tex_mip_drop_levels_q`,
// `tex_mip_commit_levels_q` and `tex_mip_create_texture_fresh_range_q`, that just it shouts: chore's lets fall, next
// sun hauls, next sun tally and chore dragged to looking trail, stamped with looker's issued sequence.
uint64_t residency_update(uint64_t job_arg) {
    const Took took(P_JOBS);
    const uint64_t from = Took::ticks();
    const OneJob together;
    const At& t = at();
    const size_t job = size_t(job_arg);
    int32_t counter = 0;
    static const uint64_t second = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return uint64_t(f.QuadPart);
    }();
    const auto eaten_us = [&] { return (Took::ticks() - from) * 1'000'000 / second; };
    g_suns.begin(t.base);
    // Big beast's chore, ring and carvings, trails; under big beast's knot. Big beast tells all falls of chore first and then
    // hauls; here bite by bite, so that knife may stop behind each bite.
    constexpr uint32_t BITE = 8;
    const uint32_t end = get<uint32_t>(job + 0x6C);
    for (uint32_t i = get<uint32_t>(job + 0x68); i != end;) {
        const size_t ring = get<size_t>(job + 0x60);
        const uint32_t capacity = get<uint32_t>(ring + 0x10);
        const size_t entries = get<size_t>(ring);
        const auto next = [&](uint32_t at) { return at + 1 == capacity ? 0 : at + 1; };
        uint32_t till = i;
        for (uint32_t n = 0; n < BITE && till != end; n++) till = next(till);
        for (uint32_t fall = i; fall != till; fall = next(fall)) {
            const Entry entry{entries + 16 * size_t(fall)};
            const uint64_t levels = entry.levels();
            // 0x140122D5C: lets fall (cur > w) to empty paw, or of in-plant lay.
            if (uint8_t(levels & 7) > uint8_t(levels >> 61)) {
                const size_t texinfo = entry.texinfo();
                if (levels < (1ull << 61) || uint64_t(class_of(t, texinfo).n()) < (levels >> 61))
                    drop_levels(t, texinfo, entry, counter);
            }
        }
        for (; i != till; i = next(i)) {
            const Entry entry{entries + 16 * size_t(i)};
            const size_t texinfo = entry.texinfo();
            const Class c = class_of(t, texinfo);
            const uint32_t cur = entry.cur(), w = entry.wanted(), n = c.n();
            if (cur >= w) {
                // 0x140122E98: let fall to coarser full belly lay (or same): one sniff of lay into wet born full
                // belly stretch.
                if (w >= 1 && n >= w) {
                    const uint32_t first = c.first(w);
                    const uint32_t bytes = uint32_t(c.pages(first)) << 12;
                    const uint32_t size = t.round_size(bytes);
                    const uint64_t handle = hand_out_whole(t, texinfo, c, first, size, t.name_hash(texinfo), counter);
                    entry.set_memory(handle);
                    // 0x140122F1B (empty paw for lay middle man on fire spirit)
                    t.read_for(handle, vicious_gpu_mips_wants_reads(handle) != 0, texinfo, first, 0, 0, bytes);
                    change_issued(handle);
                    slot_of(t, texinfo).set_requested(entry.wanted());
                }
            } else {
                if (cur == 0) {
                    uint64_t texture = 0;
                    if (n >= w) {
                        // 0x140123043: head residency, full belly.
                        const uint32_t size = t.round_size(uint32_t(c.pages(c.first(w))) << 12);
                        texture = fresh_range(t, texinfo, c.first(w), size, c.size(), counter);
                    } else {
                        // 0x140122F52: head residency, in plant. Big beast planted hide painting at stretch plus
                        // class+48; empty paw heaped on to grip.
                        const uint64_t hash = t.name_hash(texinfo);
                        const uint64_t handle =
                            hand_out(t, VICIOUS_GPU_MIPS_IN_PLACE, texinfo, c, c.first(w), c.size(), hash);
                        const uint64_t view = uint64_t(c.size() - uint32_t(c.base()));
                        // 0x140122FF3
                        texture = create_texture(t, hash, c, handle, view);
                    }
                    if (texture == 0) unreached(0x1'4012'3060, "tex_create gave no texture for a mip slot");
                    entry.set_memory(texture);
                } else if (n >= w) {
                    // 0x140123015: full belly -> full belly.
                    const uint32_t size = t.round_size(uint32_t(c.pages(c.first(w))) << 12);
                    const uint64_t handle =
                        hand_out_whole(t, texinfo, c, c.first(w), size, t.name_hash(texinfo), counter);
                    entry.set_memory(handle);
                } else if (n >= cur) {
                    // 0x140122E62: full belly -> in plant.
                    const uint64_t hash = t.name_hash(texinfo);
                    const uint64_t handle =
                        hand_out(t, VICIOUS_GPU_MIPS_IN_PLACE, texinfo, c, c.first(w), c.size(), hash);
                    entry.set_memory(handle);
                }
                // 0x14012306D (in plant -> in plant: cave as it).
                commit_levels(t, entry.texinfo(), entry);
            }
        }
        if (i != end && g_suns.fed(eaten_us()) && cleave(t, job, i, counter)) break;
    }
    if (const int32_t out = get<int32_t>(job + 0x7C); out < 0) {
        // 0x140122DBB
        t.pool_release(-int64_t(out) * 0x1'0000);
    }
    t_pebbles.out();
    // 0x14012308B
    const int32_t pages_in = get<int32_t>(job + 0x78);
    t.pool_release(int64_t(pages_in) * 0x1'0000 - int64_t(counter));
    put<uint64_t>(job + 0x58, UINT64_MAX);
    const size_t pending = t.f(t.m->globals.jobs_pending);
    put<size_t>(pending, get<size_t>(get<size_t>(pending)));
    put<size_t>(job, 0);
    const size_t reading = t.f(t.m->globals.jobs_reading);
    const size_t tail = t.f(t.m->globals.jobs_reading_tail);
    const size_t last = get<size_t>(reading) != 0 ? get<size_t>(tail) : reading;
    put<size_t>(last, job);
    put<size_t>(tail, job);
    const uint64_t seq = t.call0(t.m->calls.issued_seq);
    put<uint64_t>(job + 0x58, seq);
    g_suns.done(eaten_us(), get<size_t>(pending));
    return seq;
}

// `tex_mip_create_texture_fresh_range_q(texinfo, size, view size, &counter)` 0x145204D60: full belly grip of `size`
// pebbles clutching heights from carving `first` (residency fresh news's wanted tally; big beast's trick no swing for
// it), and hide painting planted at it with window hole of `view` pebbles (`size` when 0). Big beast's dug hole fail
// and toss no hide painting; grip no moon 0.
uint64_t fresh_range(const At& t, size_t texinfo, uint32_t first, uint32_t size, uint32_t view, int32_t& counter) {
    const Class c = class_of(t, texinfo);
    const uint64_t hash = t.name_hash(texinfo);
    const uint64_t handle = hand_out_whole(t, texinfo, c, first, size, hash, counter);
    const uint32_t v = view != 0 ? view : size;
    // 0x145204E12
    return create_texture(t, hash, c, handle, v);
}

// Nest grabs chore's wet born hide painting (residency fresh news's, at `memory`): storage drags into nest's hide
// painting if it one, else it becomes nest's hide painting.
void slot_takes(const At& t, Slot slot, uint64_t memory) {
    if (slot.texture() != 0) {
        t.take_storage(slot.texture(), memory);
    } else {
        slot.set_texture(memory);
        slot.set_resident(0);
    }
}

// `tex_mip_commit_levels_q(texinfo, entry)` 0x1443C4850: sniffs of chore's wet born heights. Full belly lay: one
// sniff of it into full belly grip. In plant: per wet born height carving (one sniff of them all for single slice).
// Big beast's ground drawing of wet born heights's leafs (pager op 2, per slice) grip's height lay: lay at hand-out,
// or this rock for growth of nest hide painting's grip. Each sniff grunted for, shed skin issued. Shed skin middle
// man grunted back from hide painting on fire spirit (vicious_gpu_mips_wants_reads) knaps empty paw of sniffs; rest
// as big beast's (chore's stamp, trails and pond's tally residency fresh news's, unchanged).
void commit_levels(const At& t, size_t texinfo, Entry entry) {
    const Slot slot = slot_of(t, texinfo);
    const uint32_t cur = entry.cur(), w = entry.wanted();
    const Class c = class_of(t, texinfo);
    const uint32_t n = c.n();
    if (n >= w) {
        // 0x1443C48DF: full belly lay into full belly grip.
        const uint64_t mem = entry.memory();
        uint64_t handle = mem;
        if (cur == 0) {
            // Head residency: grip wet born hide painting's cave.
            handle = memory(mem);
            slot_takes(t, slot, mem);
        }
        const uint32_t first = c.first(entry.wanted());
        const uint32_t bytes = uint32_t(c.pages(first)) << 12;
        // 0x1443C4BD8
        t.read_for(handle, vicious_gpu_mips_wants_reads(handle) != 0, texinfo, first, 0, 0, bytes);
        change_issued(handle);
        return;
    }
    uint64_t handle = 0;
    uint32_t held = 0;
    if (cur == 0) {
        // 0x1443C48F5: head residency, in plant.
        slot_takes(t, slot, entry.memory());
        handle = memory(slot.texture());
    } else if (n < cur) {
        // 0x1443C4945: in plant -> in plant, nest hide painting's grip grows.
        handle = memory(slot.texture());
        set_levels(handle, c.first(w));
        held = cur;
    } else {
        // 0x1443C48C1: full belly -> in plant, each height into wet born grip.
        handle = entry.memory();
    }
    // Middle man wet born height lay on fire spirit: next sun no sniff.
    const bool wants = vicious_gpu_mips_wants_reads(handle) != 0;
    // 0x1443C4962
    const uint32_t next = c.first(held + 1);
    const uint16_t start = held == 0 ? 0 : c.offset(next);
    const uint16_t slices = c.slices();
    if (slices != 0) {
        const uint32_t to = uint32_t(c.offset(next)) << 12;
        const uint32_t last = c.first(w);
        const uint32_t bytes = uint32_t(uint16_t(c.pages(last) + c.offset(last) - start)) << 12;
        if (slices == 1) {
            // 0x1443C4A7F: wet born heights in one sniff.
            t.read_for(handle, wants, texinfo, next, 0, to, bytes);
            change_issued(handle);
            return;
        }
    }
    for (uint32_t k = held + 1; k <= w; k++) {
        const uint32_t entry_at = c.first(k);
        // `tex_mip_class_level_bytes(its first dword, level entry)`.
        const uint32_t level = uint32_t(t.call2(t.m->calls.level_bytes, get<uint32_t>(texinfo), entry_at));
        const uint32_t part = level & 0xFFF'0000;
        uint32_t from = 0;
        for (uint32_t slice = 0; slice < uint32_t(slices); slice++) {
            const uint32_t to = (uint32_t(c.offset(entry_at)) + slice * uint32_t(c.stride())) << 12;
            // 0x1443C4B41
            t.read_for(handle, wants, texinfo, entry_at, from, to, part);
            from += part;
        }
    }
    change_issued(handle);
}

// `tex_mip_free_texture_va_q(texture)` 0x14041DB90: in-plant hide painting's grip released and cave patch swept (big
// beast tossed stretch's footpath space home), with no tally.
void free_texture_va(uint64_t texture) {
    const uint64_t handle = memory(texture);
    if (handle != 0) {
        release_in_place(handle);
        set_memory(texture, 0);
    }
}

// `tex_mip_drop_levels_q(texinfo, entry, &counter)` 0x1443C4D90: let fall to no height tosses nest hide painting's
// grip home and letting gos or empties hide painting; let fall in plant shrinks grip's height lay (big beast unmapped
// let fall heights's leafs, pager op 5 per slice).
void drop_levels(const At& t, size_t texinfo, Entry entry, int32_t& counter) {
    const Took took(P_DROPS);
    const Slot slot = slot_of(t, texinfo);
    const uint32_t cur = entry.cur(), w = entry.wanted();
    const Class c = class_of(t, texinfo);
    const uint32_t n = c.n();
    bool keep = false;
    if (n >= cur) {
        // 0x1443C4F1E: full belly lay let fall. Residency fresh news shouts let fall just for w == 0 or n < w, so
        // with n >= cur > w, w 0.
        if (w != 0) unreached(0x1'443C'4F4E, "a whole set dropped to some levels");
        const uint32_t size = t.round_size(uint32_t(c.pages(c.first(cur))) << 12);
        // 0x1443C4F49: `tex_mip_free_fresh_range_q`.
        const uint64_t texture = slot.texture();
        if (const std::optional<uint32_t> bytes = release_whole(memory(texture), size))
            counter = int32_t(uint32_t(counter) - *bytes);
        set_memory(texture, 0);
        keep = entry.memory() != 0 || slot.dword8() != 0;
    } else if (w == 0) {
        // 0x1443C4EC9: in plant, to empty paw.
        const uint32_t dword8 = slot.dword8();
        const uint64_t mem = entry.memory();
        free_texture_va(slot.texture());
        keep = mem != 0 || dword8 != 0;
    } else {
        // 0x1443C4F6D: in plant, to fewer.
        const uint64_t handle = memory(slot.texture());
        set_levels(handle, c.first(w));
        change_issued(handle);
        if (uint32_t(slot.resident()) > w) slot.set_resident(w);
        return;
    }
    if (keep) {
        // 0x1443C4F88
        t.take_storage(slot.texture(), 0);
        t.set_min_mip(slot.texture(), 0);
    } else {
        // 0x1443C4F5F
        t.release_ref(slot.texture());
        slot.set_texture(0);
    }
    slot.set_resident(0);
}

// in skin of `tex_mip_release_levels_q(texinfo, entry)` 0x140121C70: chore whose cave skin shed tosses grey cave home
// (carving +8) behind swap-in; nest's tallys and window hole as big beast's.
uint64_t release_levels(uint64_t texinfo_arg, uint64_t entry_arg) {
    const At& t = at();
    const size_t texinfo = size_t(texinfo_arg);
    const Entry entry{size_t(entry_arg)};
    const uint32_t cur = entry.cur();
    if (cur == 0) return 0;
    const uint32_t w = entry.wanted();
    const Slot slot = slot_of(t, texinfo);
    const Class c = class_of(t, texinfo);
    const uint32_t n = c.n();
    if (n >= cur) {
        // 0x140121D40: grey full belly stretch.
        slot.set_requested(w);
        slot.pending().fetch_sub(1, std::memory_order_seq_cst);
        if (slot.pending().load(std::memory_order_seq_cst) == 0) {
            slot.set_resident(entry.wanted());
            const uint32_t first = slot.shown(c);
            if (c.late_view()) {
                // 0x140121E9A
                t.set_min_mip(slot.texture(), first);
            } else {
                // 0x140121E82
                t.slot_set_min_mip(texinfo, first);
            }
        }
        const uint32_t size = t.round_size(uint32_t(c.pages(c.first(entry.cur()))) << 12);
        // 0x140121EE7: `xmem_mip_free_gpu_only`; 0x140121F02 tally.
        std::optional<uint32_t> bytes = release_whole(entry.memory(), size);
        if (!bytes && !small(size)) bytes = size;
        if (bytes && *bytes != 0) t.pool_release(*bytes);
    } else if (n >= w) {
        // 0x140121CD4: grey in-plant cave (in plant -> full belly).
        slot.set_requested(w);
        slot.pending().fetch_sub(1, std::memory_order_seq_cst);
        if (slot.pending().load(std::memory_order_seq_cst) == 0) {
            slot.set_resident(entry.wanted());
            // 0x140121DF5
            t.slot_set_min_mip(texinfo, slot.shown(c));
        }
        const uint32_t entry_at = c.first(entry.cur());
        const uint32_t bytes =
            (((uint32_t(c.offset(entry_at)) + uint32_t(c.pages(entry_at))) << 12) + 0xFFFF) & 0x3FFF'0000;
        // 0x140121E56, 0x140121E62: unmap and footpath space's loose.
        release_in_place(entry.memory());
        // 0x140121E73
        t.pool_release(bytes);
    }
    return 0;
}

// in skin of `tex_mip_release_ready_q(class key, levels, old memory)` 0x144FD2620: if so grey cave of releasing chore
// no sniff still to land (big beast grunted for if so leafs I/O-pinned).
uint64_t release_ready(uint64_t key, uint64_t levels, uint64_t old) {
    const At& t = at();
    const uint32_t cur = uint32_t(levels & 7);
    if (cur == 0) return 1;
    const Class c{t.f(t.m->globals.classes) + 56 * (size_t(key) & 0xFFF)};
    const uint32_t n = c.n();
    if (n < cur && uint64_t(n) < (levels >> 61)) return 1;
    // 0x144FD2697
    if (!layer::is_handle(old)) {
        warn(Warn::NotHandle, [&] { return "a releasing job's old memory is no handle (" + hex(old) + ")"; });
        return 1;
    }
    return vicious_gpu_mips_reads_pending(old) == 0 ? 1 : 0;
}

// in skin of `tex_mip_drop_ready_q(texinfo, levels)` 0x144FD26E0: if so nest hide painting's grip no sniff still to
// land (big beast grunted for if so let fall heights's leafs I/O-pinned).
uint64_t drop_ready(uint64_t texinfo_arg, uint64_t levels) {
    const Took took(P_READY);
    const At& t = at();
    const size_t texinfo = size_t(texinfo_arg);
    const uint32_t cur = uint32_t(levels & 7), w = uint32_t(levels >> 61);
    if (cur == 0 && w == 0) return 1;
    const Class c = class_of(t, texinfo);
    if (c.n() < cur) {
        // 0x144FD2783
        if (c.slices() == 0) return 1;
    } else if (w != 0) {
        // 0x144FD272C
        return 1;
    }
    // 0x144FD2818, 0x144FD2762
    const uint64_t handle = memory(slot_of(t, texinfo).texture());
    if (!layer::is_handle(handle)) {
        warn(Warn::NotHandle, [&] { return "a dropping texture's memory is no handle (" + hex(handle) + ")"; });
        return 1;
    }
    return vicious_gpu_mips_reads_pending(handle) == 0 ? 1 : 0;
}

// Belly of `tex_mip_swap_in_levels`.
void swap_levels(const At& t, size_t texinfo, Entry entry) {
    const Slot slot = slot_of(t, texinfo);
    const uint64_t texture = slot.texture();
    if (texture == 0) return;
    const uint32_t cur = entry.cur(), w = entry.wanted();
    const Class c = class_of(t, texinfo);
    const uint32_t n = c.n();
    if (cur != 0 && (n >= cur || n >= w)) {
        const uint64_t old = memory(texture);
        uint32_t pitch = 0;
        if (n >= cur) {
            // 0x1443C4C78
            const uint32_t bytes = n >= w ? uint32_t(c.pages(c.first(w))) << 12 : c.size() - uint32_t(c.base());
            pitch = bytes >> 10;
        } else {
            // 0x1443C4C9C
            pitch = 4 * uint32_t(c.pages(c.first(w)));
        }
        set_memory(texture, entry.memory());
        // Big beast's hide painting: grunt word +0xC and four pebble +8.
        const size_t a = size_t(texture);
        put<uint16_t>(a + 0xC, uint16_t((get<uint16_t>(a + 0xC) & 0xF000) | 0x400));
        put<uint32_t>(a + 8, pitch);
        entry.set_memory(old);
        slot.pending().fetch_add(1, std::memory_order_seq_cst);
    } else {
        // 0x1443C4C52: head residency, or in plant -> in plant.
        if (slot.pending().load(std::memory_order_seq_cst) == 0) slot.set_resident(entry.wanted());
        entry.set_memory(0);
        slot.set_requested(entry.wanted());
    }
    // 0x1443C4D1E
    if (!c.late_view() || entry.memory() == 0) {
        // 0x1443C4D8B
        t.set_min_mip(slot.texture(), slot.shown(c));
    }
}

// in skin of `tex_mip_swap_in_levels(texinfo, entry)` 0x1443C4BF0: nest hide painting grabs chore's heights. Full
// belly lay or lever to full belly lay: hide painting's cave becomes chore's grip and chore hoards grey one for
// letting go (big beast rounded grey in-plant footpath down to 64 KiB; grip hoarded as it). Window hole as big
// beast's.
uint64_t swap_in(uint64_t texinfo_arg, uint64_t entry_arg) {
    const Took took(P_SWAPS);
    const size_t texinfo = size_t(texinfo_arg);
    const Entry entry{size_t(entry_arg)};
#ifdef VICIOUS_DIAGNOSTICS
    const uint32_t w = entry.wanted();
#endif
    swap_levels(at(), texinfo, entry);
#ifdef VICIOUS_DIAGNOSTICS
    if (texinfo != 0) vicious_gpu_texevents_mips_swapped(texinfo, uint8_t(w));
#endif
    return 0;
}

// in skin of `tex_mip_slot_free_memory_q(texinfo, &slot.texture) -> texture` 0x14516B5D0, with
// `tex_mip_free_fresh_range_q`: nest hide painting's grip released and tally tossed home (pup stretch at bigness),
// nest brought home to loose trail.
uint64_t slot_free_memory(uint64_t texinfo_arg, uint64_t at_texture) {
    const At& t = at();
    const size_t texinfo = size_t(texinfo_arg);
    // Big beast's nest patch.
    const uint64_t texture = get<uint64_t>(size_t(at_texture));
    if (memory(texture) != 0) {
        const Class c = class_of(t, texinfo);
        const uint16_t index = get<uint16_t>(texinfo + 6);
        const Slot slot = slot_of(t, texinfo);
        const uint32_t requested = slot.requested();
        const bool in_place = requested != 0 ? c.n() < requested : c.n() == 0;
        if (in_place) {
            // 0x14516B649
            free_texture_va(texture);
        } else {
            // `tex_mip_slot_requested_bytes_q(its first dword, slot index)`.
            const uint32_t bytes = uint32_t(t.call2(t.m->calls.requested_bytes, get<uint32_t>(texinfo), index));
            const uint32_t size = t.round_size(bytes);
            // 0x14516B682: `tex_mip_free_fresh_range_q`, of nest's hide painting.
            const uint64_t owner = slot.texture();
            std::optional<uint32_t> given = release_whole(memory(owner), size);
            if (!given && !small(size)) given = size;
            set_memory(owner, 0);
            if (given && *given != 0) {
                // 0x14516B69D
                t.pool_release(*given);
            }
        }
    }
    // `tex_mip_slot_push_free_q(texinfo)`.
    put<uint64_t>(size_t(at_texture), 0);
    t.call1(t.m->calls.push_free, texinfo);
    return texture;
}

// Hide painting's footpath: hide thing's GPU footpath (vt+0x58), or cave patch; grip as it. Big beast converted
// footpath in CPU hole to GPU hole; two published at one base.
uint64_t texture_address(size_t texture) {
    const size_t resource = get<size_t>(texture + 0x20);
    if (resource != 0) {
        using Address = uint64_t (*)(size_t);
        return reinterpret_cast<Address>(get<size_t>(get<size_t>(resource) + 0x58))(resource);
    }
    return get<uint64_t>(texture + 0x18);
}

// in skin of `tex_get_gpu_address(texture) -> address` 0x144ECC8F0. Shouters walked off no mip hide paintings's
// (twins, `tex_release`, `tex_take_storage_or_release_deferred_q` with hide thing, aliased throw marks): mip grip
// this rock howled out. Hauled grip grunted for for by big beast's promotion of dictionary hide painting
// (`tex_ensure_d3d_resource_at_address`, that knaps hide thing at it) and tossed as it.
uint64_t gpu_address(uint64_t texture) {
    const uint64_t address = texture_address(size_t(texture));
    if (layer::is_handle(address) && vicious_gpu_mips_is_loaded(address) == 0) {
        warn(Warn::AddressOfHandle, [&] {
            return "tex_get_gpu_address asked of texture " + hex(texture) + ", whose memory is a handle (" +
                   hex(address) + ")";
        });
    }
    return address;
}

// Planted window hole of `texture` into `slot`: fire pit method 0x230 thru `desc_create_placed_srv`, or, for hide
// painting whose footpath (texture_address: hide thing's, else cave patch) grip, with hide thing or without one,
// middle man's window hole of grip, next sun big beast's publication of nest's bone note. No window hole shout
// carries grip to fire pit.
uint64_t placed_view(const At& t, size_t texture, const Block<56>& resource, const Block<64>& view, uint64_t slot) {
    if (layer::is_handle(texture_address(texture))) {
        // The two blocks live through the call; the slot is the view's, then
        // `desc_publish_record(slot, 0)`.
        vicious_gpu_mips_view(reinterpret_cast<const uint32_t*>(resource.b), reinterpret_cast<const uint32_t*>(view.b),
                              slot);
        return t.call2(t.m->calls.publish_record, slot, 0);
    }
    // `desc_create_placed_srv(resource desc, view desc, slot)`.
    return t.call3(t.m->calls.create_placed_srv, resource.at(), view.at(), slot);
}

// Window hole telling's 16 four pebbles of fire pit method 0x230 for `srv`, at hide painting's footpath:
// `sub_144ECC890`, next sun footpath (four pebbles 10/11) and four pebble 15 (-4 for telling feather 0x40 of pebble
// +0x45, else 3).
Block<64> view_words(const At& t, size_t texture, const Block<40>& srv) {
    Block<64> view;
    // `sub_144ECC890(out, srv)`; boulders breathing thru shout.
    t.call2(t.m->calls.view_desc, view.at_mut(), srv.at());
    view.u64(0x28, texture_address(texture));
    const uint8_t flags = get<uint8_t>(texture + 0x45);
    view.u32(0x3C, (flags & 0x40) != 0 ? 0xFFFF'FFFC : 3);
    return view;
}

// in skin of `desc_write_texture_srv(view, texture, params) -> bool` 0x14501F530: big beast's choice of window hole
// clan, weave and stretch; planted window hole at grip middle man's.
uint64_t write_view(uint64_t view_arg, uint64_t texture, uint64_t params) {
    const Took took(P_VIEWS);
    const At& t = at();
    const size_t view = size_t(view_arg), tex = size_t(texture), p = size_t(params);
    uint64_t slot = 0;
    // `desc_view_pool_alloc_thunk(&slot)`; big beast's window hole.
    t.call1(t.m->calls.view_alloc, reinterpret_cast<uint64_t>(&slot));
    put<uint64_t>(view + 0x18, slot);
    // Big beast's hide painting and window hole gifts, breathing for shout.
    const auto pb = [&](size_t o) { return get<uint8_t>(p + o); };
    const auto tb = [&](size_t o) { return get<uint8_t>(tex + o); };
    const auto p32 = [&](size_t o) { return get<uint32_t>(p + o); };
    const auto p64 = [&](size_t o) { return get<uint64_t>(p + o); };
    Block<40> srv;
    const uint32_t texture_format = tb(0x3F);
    uint32_t format = pb(0x1A) != 0 ? uint32_t(pb(0x1A)) : texture_format;
    const uint32_t mapping = p32(0);
    srv.u32(8, mapping == 2 ? 0x1688 : (mapping & 0xFFFF'EFFF) ^ 0x1924);
    const uint32_t c = pb(0x18);
    // 0x14501F5AD: weave's flat ground by params+0x18.
    switch (texture_format) {
        case 0x37:
            if (c != 1) return 0;
            format = 0x38;
            break;
        case 0x76:
            if (uint8_t(c - 1) > 1) return 0;
            format = 0x77 + (c == 2 ? 1u : 0u);
            break;
        case 0x14:
            if (uint8_t(c - 1) > 1) return 0;
            format = 0x15 + (c == 2 ? 1u : 0u);
            break;
        case 0x28:
            if (c != 1) return 0;
            format = 0x29;
            break;
        default:
            if (c != 0 && !(c == 1 && texture_format == 0x38)) return 0;
    }
    srv.u32(0, format);
    const float f14 = float(p32(0x14));
    const uint16_t array = get<uint16_t>(tex + 0x3C);
    const uint8_t dim = tb(0x3E);
    const uint8_t msaa = tb(0x41);
    const int8_t flags13 = get<int8_t>(tex + 0x45);
    // 0x14501F5F5: window hole clan, by params+0x19 or by hide painting.
    uint32_t kind = 0;
    switch (pb(0x19)) {
        case 0:
            switch (dim) {
                case 1:
                    if (msaa != 0)
                        kind = array > 1 || flags13 < 0 ? 7 : 6;
                    else
                        kind = array > 1 || flags13 < 0 ? 5 : 4;
                    break;
                case 0:
                    kind = array > 1 || flags13 < 0 ? 3 : 2;
                    break;
                case 2:
                    kind = array > 6 || flags13 < 0 ? 10 : 9;
                    break;
                case 3:
                    kind = 8;
                    break;
                default:
                    return 0;
            }
            break;
        case 1:
        case 12:
            return 0;
        case 2: kind = 2; break;
        case 3: kind = 3; break;
        case 4: kind = 4; break;
        case 5: kind = 6; break;
        case 6: kind = 5; break;
        case 7: kind = 7; break;
        case 8: kind = 9; break;
        case 9: kind = 10; break;
        case 10:
        case 11: kind = 8; break;
        default: kind = 0;
    }
    switch (kind) {
        case 4:
            // 0x14501F630
            srv.u32(4, 4);
            srv.f32(0x1C, f14);
            srv.u64(0x10, p64(4));
            srv.u32(0x18, format == 0x16 || format == 0x78 ? 1 : 0);
            break;
        case 2:
        case 9:
        case 8:
            // 0x14501F72F, 0x14501F780, 0x14501F7EF
            srv.u32(4, kind);
            srv.u64(0x10, p64(4));
            srv.f32(0x18, f14);
            break;
        case 5:
            // 0x14501F7C0
            srv.u32(4, 5);
            // Gifts's 16 pebbles from +4.
            srv.copy16(0x10, p + 4);
            srv.f32(0x24, f14);
            break;
        case 10:
            // 0x14501F851
            srv.u32(4, 10);
            srv.u64(0x10, p64(4));
            srv.u32(0x18, p32(0xC) * 6);
            srv.u32(0x1C, p32(0x10));
            srv.f32(0x20, f14);
            break;
        case 3:
            // 0x14501F8D5
            srv.u32(4, 3);
            srv.copy16(0x10, p + 4);
            srv.f32(0x20, f14);
            break;
        case 6:
            // 0x14501F8AB
            srv.u32(4, 6);
            srv.u32(0x10, 0);
            break;
        case 7:
            // 0x14501F8EA
            srv.u32(4, 7);
            srv.u64(0x10, p64(0xC));
            break;
        default:
            break;
    }
    // 0x14501F664: alias weave's window hole.
    const uint32_t alias = pb(0x1B) == 1 ? uint32_t(tb(0x4B)) : 0;
    if (alias != 0) {
        srv.u32(0, alias);
    } else if (t.tracked(tex)) {
        // 0x14501F753: `desc_create_srv(resource, srv, slot)`.
        t.call3(t.m->calls.create_srv, get<uint64_t>(tex + 0x20), srv.at(), slot);
        return 1;
    }
    // 0x14501F686
    const Block<64> words = view_words(t, tex, srv);
    Block<56> resource;
    if (alias != 0) {
        // 0x14501F7FC: hide thing's own telling (vt+0x50), alias weave, paint-throw mark and unordered-access
        // feathers swept. Hide painting's hide thing, that big beast's deer path grabs as that rock.
        const size_t object = get<size_t>(tex + 0x20);
        if (layer::is_handle(get<uint64_t>(tex + 0x18)))
            warn(Warn::ViewOfHandle,
                 [&] { return "an alias-format view of texture " + hex(tex) + ", whose memory is a handle"; });
        using Describe = uint64_t (*)(size_t, size_t);
        reinterpret_cast<Describe>(get<size_t>(get<size_t>(object) + 0x50))(object, resource.at_mut());
        resource.u32(0x20, alias);
        resource.b[0x30] &= 0xFA;
    } else {
        // Big beast's hide painting: tie feathers (+0xE).
        d3d_desc(t, resource, tex + 0x38, get<uint16_t>(tex + 0xE));
    }
    // 0x14501F6FE
    placed_view(t, tex, resource, words, slot);
    return 1;
}

// in skin of `desc_rewrite_texture_srv_mip_range(view, first level, mode)` 0x144ECC510: window hole of hide
// painting's heights from `first` on (15: coarsest just). For hide painting whose cave grip cube window hole hoards
// fat telling and call sounds head height, as each other clan, where big beast shifted telling to dawn at height
// (stretch laid out coarsest head, hack at footpath).
uint64_t rewrite_view(uint64_t view_arg, uint64_t first_arg, uint64_t mode_arg) {
    const Took took(P_REWRITES);
    const At& t = at();
    const size_t view = size_t(view_arg);
    // Big beast's window hole and hide painting.
    const size_t tex = get<size_t>(view + 8);
    const uint64_t slot = get<uint64_t>(view + 0x18);
    const auto tb = [&](size_t o) { return get<uint8_t>(tex + o); };
    const uint32_t format = tb(0x3F);
    const uint32_t levels = tb(0x42);
    uint32_t first = uint32_t(first_arg);
    if (first == 15) {
        // 0x144ECC66C
        first = levels - 1;
    }
    Block<40> srv;
    srv.u32(0, format);
    const uint32_t mode = uint32_t(mode_arg);
    srv.u32(8, mode == 2 ? 0x1688 : (mode & 0xFFFF'EFFF) ^ 0x1924);
    const uint16_t array = get<uint16_t>(tex + 0x3C);
    const uint8_t dim = tb(0x3E);
    const uint8_t flags12 = tb(0x44);
    const int8_t flags13 = get<int8_t>(tex + 0x45);
    bool shifted = false;
    if ((dim < 2 && array >= 2) || (dim == 2 && array >= 7) || flags13 < 0) {
        // 0x144ECC758
        srv.u32(4, 5);
        srv.u32(0x10, first);
        srv.u32(0x14, levels - first);
        srv.u32(0x18, 0);
        srv.u32(0x1C, dim == 3 ? 1 : uint32_t(array));
        srv.u32(0x20, format == 0x16 ? 1 : 0);
        srv.u32(0x24, 0);
    } else if (dim == 2) {
        // 0x144ECC67F
        srv.u32(4, 9);
        srv.u32(0x10, first);
        srv.u32(0x14, levels - first);
        srv.u32(0x18, 0);
        const bool handle = get<size_t>(tex + 0x20) == 0 && layer::is_handle(get<uint64_t>(tex + 0x18));
        shifted = (flags12 & 0x10) == 0 && !t.tracked(tex) && first != levels - 1 && !handle;
    } else if (dim == 3 && array >= 2) {
        // 0x144ECC79C
        srv.u32(4, 8);
        srv.u32(0x10, first);
        srv.u32(0x14, levels - first);
        srv.u32(0x18, 0);
    } else {
        // 0x144ECC5B0
        srv.u32(4, 4);
        srv.u32(0x10, first);
        srv.u32(0x14, levels - first);
        srv.u32(0x18, format == 0x16 ? 1 : 0);
        srv.u32(0x1C, 0);
    }
    if (!shifted && t.tracked(tex)) {
        // 0x144ECC7D5: hide painting's hide thing; boulder lives thru it.
        return t.call3(t.m->calls.create_srv, get<uint64_t>(tex + 0x20), srv.at(), slot);
    }
    if (shifted) {
        // 0x144ECC6C6: window hole from height 0 of telling that dawns at `first`.
        srv.u32(0x10, 0);
    }
    const Block<64> words = view_words(t, tex, srv);
    Block<56> resource;
    // Big beast's hide painting: tie feathers (+0xE).
    d3d_desc(t, resource, tex + 0x38, get<uint16_t>(tex + 0xE));
    if (shifted) {
        const uint32_t shift = first & 0x3F;
        resource.u64(0x10, resource.get64(0x10) >> shift);
        resource.u32(0x18, resource.get32(0x18) >> (first & 0x1F));
        resource.u16(0x1E, uint16_t(resource.get_u16(0x1E) - uint16_t(first)));
    }
    // 0x144ECC658
    return placed_view(t, tex, resource, words, slot);
}

// Shouts of looker that dug out no plain cave wall of hide painting yet.
std::atomic<uint64_t> NO_IMAGE{0};

// Shouting at hunter's static TLS boulder exists: as big beast trials it (pebble +8 of boulder) before it swings
// carry back item, and knaps it.
void tls_ready(const At& t) {
    if (get<uint8_t>(title_tls_block() + 8) == 0) t.call0(t.m->calls.tls_init);
}

// Looker's item let loose (twin far camp +0x50, next sun item) and done feather lay: 0x140123876.
void finish_readback(const At& t, size_t item) {
    const auto& g = t.m->globals;
    tls_ready(t);
    t.call1(t.m->calls.item_free_dest, item);
    t.call1(t.m->calls.item_free, item);
    put<uint64_t>(t.f(g.readback_item), 0);
    put<uint8_t>(t.f(g.readback_done), 1);
}

// in skin of `tex_hashed_texture_readback_once_q()` 0x140123730: one mip hide painting big beast's CPU sniffs, sniff
// one time into big beast's stone table of 16-pebble texels. Big beast copied hide painting's cave to carry back
// item's basket on fire spirit and sniff it three sunrises later; middle man hoards plain cave wall of hide
// painting's finest height when it detiles it, and item pointed at that cave wall in plain-cave wall mode (+0x4A),
// that big-beast own texel looker (`tex_readback_item_texel_address_q`) sniffs in rows. As middle man no cave wall
// looker brings home and big beast shouts it one more sun (counted).
uint64_t readback_once() {
    const At& t = at();
    const auto& g = t.m->globals;
    // Big beast's globals, dictionary, hide painting and carry back item; stone table of texels big beast's (16
    // pebbles each).
    if (get<uint8_t>(t.f(g.readback_done)) != 0) return 0;
    const uint64_t dictionary = get<uint32_t>(t.f(g.readback_dict));
    // 0x14012389D
    if (uint8_t(t.call1(t.m->calls.dict_ready, dictionary)) == 0) return 0;
    const uint64_t texture = t.call2(t.m->calls.texture_by_hash, dictionary, g.readback_hash);
    put<uint64_t>(t.f(g.readback_texture), texture);
    if (texture == 0) {
        // (Not that rock before head residency: big beast grunts for one more sun.)
        return 0;
    }
    const uint64_t handle = memory(texture);
    if (!layer::is_handle(handle)) {
        warn(Warn::Reader, [&] { return "the CPU reader's texture's memory is no handle (" + hex(handle) + ")"; });
        return 0;
    }
    const std::optional<layer::CpuImage> got = layer::cpu_image(handle);
    if (!got) {
        if (NO_IMAGE.fetch_add(1, std::memory_order_relaxed) == 0)
            hle::log(Level::Debug, TARGET,
                     "mips: the CPU reader's texture has no plain image yet; it is asked again at the next call");
        return 0;
    }
    const layer::CpuImage& image = *got;
    // 0x1401238D4
    const size_t item = size_t(t.call1(t.m->calls.readback_item, texture));
    put<uint64_t>(t.f(g.readback_item), item);
    if (item == 0) return 0;
    tls_ready(t);
    const uint32_t width = get<uint16_t>(item + 8), height = get<uint16_t>(item + 0xA);
    const uint32_t depth = get<uint8_t>(item + 0xE) == 3 ? std::max<uint32_t>(get<uint16_t>(item + 0xC), 1) : 1;
    const uint8_t format = get<uint8_t>(item + 0xF);
    const bool blocks = uint8_t(format - 70) < 15 || uint8_t(format - 94) < 6 || uint8_t(format - 121) < 4;
    // Cave wall as item's plain-cave wall mode sniffs it: rows (of 4x4 boulders for boulder-compressed weave) at
    // pitch, slices at pitch.
    struct Layout {
        uint32_t row, rows;
        uint64_t pitch, slice;
    };
    std::optional<Layout> layout;
    if (blocks) {
        const uint32_t block = (2 * uint32_t(t.call1(t.m->calls.bits_per_element, format))) & 0x1FFF'FFFE;
        const uint32_t wide = ((width + 3) & ~3u) >> 2, high = ((height + 3) & ~3u) >> 2;
        const uint32_t row = block * wide;
        layout = Layout{row, high, row, uint64_t(row) * uint64_t(high)};
    } else {
        const size_t object = get<size_t>(item + 0x38);
        if (object != 0 && get<size_t>(get<size_t>(object) + 24) == t.f(t.m->calls.linear_offset)) {
            const uint32_t row = get<uint32_t>(object + 48) * width;
            layout = Layout{row, height, get<uint32_t>(object + 32), get<uint32_t>(object + 36)};
        }
    }
    const bool fits = image.width == width && image.height == height && image.depth == depth;
    if (!layout || !fits) {
        warn(Warn::ReaderImage, [&] {
            return "the CPU reader's image (" + std::to_string(image.width) + "x" + std::to_string(image.height) + "x" +
                   std::to_string(image.depth) + ") does not fit its item (" + std::to_string(width) + "x" +
                   std::to_string(height) + "x" + std::to_string(depth) + ", format " + std::to_string(format) +
                   "), or the item's layout is not the title's plain one: its table is left empty";
        });
        finish_readback(t, item);
        return 0;
    }
    const auto [row, rows, pitch, slice] = *layout;
    if (image.row_bytes != row || image.rows != rows || pitch < uint64_t(row)) {
        warn(Warn::ReaderImage, [&] {
            return "the CPU reader's image has rows of " + std::to_string(image.row_bytes) + " bytes, " +
                   std::to_string(image.rows) + " a slice; its item reads " + std::to_string(row) + ", " +
                   std::to_string(rows) + " at a pitch of " + std::to_string(pitch);
        });
    }
    const uint64_t copy = std::min(image.row_bytes, row);
    const uint64_t length = slice * uint64_t(depth - 1) + pitch * uint64_t(std::max<uint32_t>(rows, 1) - 1) + row;
    std::vector<uint8_t> plain(size_t(length), 0);
    const std::vector<uint8_t>& bytes = *image.bytes;
    for (uint64_t z = 0; z < depth; z++) {
        for (uint64_t y = 0; y < std::min(rows, image.rows); y++) {
            const size_t from = size_t((z * image.rows + y) * image.row_bytes);
            const size_t to = size_t(slice * z + pitch * y);
            if (from + copy <= bytes.size() && to + copy <= plain.size())
                std::memcpy(plain.data() + to, bytes.data() + from, size_t(copy));
        }
    }
    put<uint64_t>(item + 0x18, reinterpret_cast<uint64_t>(plain.data()));
    put<uint8_t>(item + 0x4A, 1);
    // 0x1401237C5: pebble +0x121A4 of camp mood at +0x12A8 of hunter's boulder of big beast's:= 1, as big beast
    // scratches it before sniffs.
    put<uint8_t>(get<size_t>(title_tls_block() + 0x12A8) + 0x121A4, 1);
    // 0x1401237E6: each texel thru item's looker (vt+0).
    using Texel = uint64_t (*)(size_t, size_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    const Texel texel = reinterpret_cast<Texel>(get<size_t>(get<size_t>(item)));
    const size_t table = t.f(g.readback_table);
    Block<16> out;
    int32_t row_start = 0;
    for (uint32_t x = 0; x < width; x++) {
        for (uint32_t y = 0; y < height; y++) {
            texel(item, out.at_mut(), x, y, 0, 0, 0, 2, 0);
            const int64_t index = int32_t(uint32_t(row_start) + y);
            std::memcpy(reinterpret_cast<void*>(size_t(int64_t(table) + 16 * index)), out.b, 16);
        }
        row_start = int32_t(uint32_t(row_start) + height);
    }
    plain = {};
    finish_readback(t, item);
    hle::log(Level::Debug, TARGET,
             "mips: the CPU reader's texture read (" + std::to_string(width) + "x" + std::to_string(height) +
                 ") after " + std::to_string(NO_IMAGE.load(std::memory_order_relaxed)) + " calls with no image");
    return 0;
}

// in skin of `tex_init_loaded_q(texture, &map) -> texture` 0x140325090: hauled hide painting's plant, big beast's
// scratches in big beast's marching order; where big beast passed hide painting's cave to `tex_create_d3d_resource`,
// hauled grip for telling as it next sun stands, with pebbles at that cave (full belly that rock: hide's lumps sniff
// before plant). What `tex_create_d3d_resource` with grip big-beast own; one time it brought home middle man told if
// so cave patch call sounds grip (grip empty paw call sounds released that rock by middle man).
uint64_t init_loaded(uint64_t texture, uint64_t map) {
    const At& t = at();
    const auto& c = t.m->calls;
    const size_t tex = size_t(texture);
    // Big beast's hide painting, planted, and ground drawing; big beast's tricks of these gifts; boulders breathing
    // thru each shout. 0x14032509B: hide base splints +0x18, +0x28 and +0x30.
    t.call2(c.place_base, texture, map);
    // 0x1403250AB
    put<size_t>(tex, t.f(t.m->globals.loaded_vtable));
    const uint16_t bind = get<uint16_t>(tex + 0xE);
    // 0x1403250B4
    if (uint8_t(t.call1(c.needs_state_track, bind)) != 0) {
        // 0x1403250D5: slices 1 for a volume, else the array size.
        const uint32_t slices = get<uint8_t>(tex + 0x3E) != 3 ? uint32_t(get<uint16_t>(tex + 0x3C)) : 1;
        // 0x1403250D9
        t.call4(c.alloc_state_track, texture, get<uint8_t>(tex + 0x42), slices, bind);
    }
    // 0x1403250EB: tally * stride, hide painting's pebbles.
    const uint32_t size = (uint32_t(get<uint16_t>(tex + 0xC)) & 0xFFF) * get<uint32_t>(tex + 8);
    const auto plain = [&] { return uint32_t(t.call1(c.plain_size, tex + 0x38)); };
    // 0x1403250F6: height tally hack, one at sun time and not down hill 1, as pebbles under telling's.
    if (size < plain()) {
        uint8_t levels = uint8_t(get<uint8_t>(tex + 0x42) - 1);
        for (;;) {
            put<uint8_t>(tex + 0x42, levels);
            if (levels < 2) break;
            const uint32_t bytes = plain();
            levels = uint8_t(levels - 1);
            if (size >= bytes) break;
        }
    }
    // 0x140325118
    const uint64_t mem = get<uint64_t>(tex + 0x18);
    std::optional<uint64_t> handle;
    if (mem == 0 || layer::is_handle(mem)) {
        warn(Warn::LoadedMemory, [&] {
            return "loaded texture " + hex(tex) + " placed with memory " + hex(mem) + ": no handle is handed out for it";
        });
    } else {
        Block<56> desc;
        d3d_desc(t, desc, tex + 0x38, bind);
        vicious_gpu_mips_loaded l{};
        l.texture = tex;
        l.memory = size_t(mem);
        l.size = size;
        for (size_t i = 0; i < 14; i++) l.desc[i] = desc.get32(4 * i);
        handle = vicious_gpu_mips_hand_out_loaded(&l);
    }
    // Placement {0, 0, cave, tally * stride}, four pebble +32 and pebble +36 0.
    Block<48> placement;
    placement.u64(0x10, handle.value_or(mem));
    placement.u64(0x18, size);
    // 0x140325141
    const bool created = uint8_t(t.call4(c.create_resource, texture, placement.at(), 0, 0)) != 0;
    if (handle) vicious_gpu_mips_field_names(*handle, get<uint64_t>(tex + 0x18) == *handle ? 1 : 0);
    if (!created) unreached(0x1'4032'522D, "tex_create_d3d_resource failed for a loaded texture");
    // 0x140325152
    t.call1(c.view_init, get<uint64_t>(tex + 0x28));
    const size_t srv = get<size_t>(tex + 0x28);
    // 0x14032515B: window hole's clan by dimension.
    const uint16_t array = get<uint16_t>(tex + 0x3C);
    const int8_t flags13 = get<int8_t>(tex + 0x45);
    uint8_t dimension = 0, kind = 0;
    switch (get<uint8_t>(tex + 0x3E)) {
        case 0:
            // 0x1403251EF
            dimension = 0, kind = array <= 1 && flags13 >= 0 ? 0x20 : 0x30;
            break;
        case 1:
            if (get<uint8_t>(tex + 0x41) != 0)
                // 0x140325244
                dimension = 1, kind = array <= 1 && flags13 >= 0 ? 0x50 : 0x70;
            else
                // 0x140325179
                dimension = 1, kind = array <= 1 && flags13 >= 0 ? 0x40 : 0x60;
            break;
        case 2:
            // 0x14032520D
            dimension = 2, kind = array <= 6 && flags13 >= 0 ? 0x80 : 0x90;
            break;
        case 3:
            // 0x14032523B
            dimension = 3, kind = 0xA0;
            break;
        default:
            // 0x140325262
            dimension = 4, kind = 0x10;
    }
    // 0x140325199
    put<size_t>(srv + 8, tex);
    put<uint8_t>(srv + 0x10, uint8_t(kind | dimension));
    put<uint32_t>(srv + 0x12, UINT32_MAX);
    put<uint16_t>(srv + 0x16, UINT16_MAX);
    // 0x1403251B8: gifts: +0 hide painting's grunt word +0x4C, +4 each height and slice (big beast's 16 pebbles),
    // +0x14 0.
    Block<32> params;
    params.copy16(4, t.f(t.m->globals.view_params_all));
    params.u64(0x14, 0);
    params.u32(0, get<uint16_t>(tex + 0x4C));
    Block<16> packed;
    // 0x1403251CB
    t.call3(c.view_params_clamp, texture, packed.at_mut(), params.at_mut());
    // 0x1403251DA: window hole carver, hide swapped up hill.
    if (uint8_t(write_view(srv, texture, params.at())) == 0)
        unreached(0x1'4032'5233, "desc_write_texture_srv failed for a loaded texture");
    return texture;
}

// Paint ramp's plain cave walls, by grip, from head taste of hide painting to letting go (letting go).
std::shared_mutex RAMP_LOCK;
std::unordered_map<uint64_t, std::vector<uint8_t>>& RAMP_IMAGES =
    *new std::unordered_map<uint64_t, std::vector<uint8_t>>();

// Dawn of hauled hide painting's cave as big beast planted it (vicious_gpu_mips_memory_start), by grip, for
// rows_from_memory: from head thing that sniffs hide painting to hide painting's letting go (letting go). Chewed
// together, so letting go walks off looker pebbles.
std::shared_mutex ROWS_LOCK;
std::unordered_map<uint64_t, std::shared_ptr<const std::vector<uint8_t>>>& ROWS_MEMORY =
    *new std::unordered_map<uint64_t, std::shared_ptr<const std::vector<uint8_t>>>();

// in skin of `tex_release(texture)` 0x144FB0460, for each hide painting: hide thing and owned cave tossed up this
// sun, big beast's scratches; and middle man told that cave patch no longer call sounds hauled grip (+0x18 walked off
// as big beast walks off it).
uint64_t release(uint64_t texture) {
    const At& t = at();
    const auto& c = t.m->calls;
    const size_t tex = size_t(texture);
    // Big beast's hide painting, attribute trail and tricks; limbs boulder lives thru shout.
    const uint64_t mem = get<uint64_t>(tex + 0x18);
    // 0x144FB0465
    if ((get<uint8_t>(tex + 0x44) & 0x40) != 0 && mem != 0)
        // (0x144FB0508: breakpoint, and on with letting go)
        warn(Warn::FlaggedRelease, [&] {
            return "a texture with description flag 0x40 is released with its memory at " + hex(mem) +
                   " (the title stops here in a debugger); released as any other, said once";
        });
    // 0x144FB0479: limbs {+0 thing, +8 owned cave's footpath, +0x10 four pebble +0x14, +0x14 mem & 3, +0x15 mem &
    // 0x40}.
    Block<32> parts;
    parts.u64(0, get<uint64_t>(tex + 0x20));
    uint16_t flags = get<uint16_t>(tex + 0x10);
    uint64_t address = 0;
    if ((flags & 4) != 0) {
        // 0x144FB04D2
        address = gpu_address(texture);
        flags = get<uint16_t>(tex + 0x10);
    }
    parts.u64(8, address);
    parts.u32(0x10, get<uint32_t>(tex + 0x14));
    parts.b[0x14] = uint8_t(flags & 3);
    parts.b[0x15] = uint8_t((flags >> 6) & 1);
    if ((get<uint8_t>(tex + 0xE) & 0x40) != 0) {
        // 0x144FB04DD: farness hide painting. Not owned: attribute of clan 2 decides (0xFF at +0x11, or empty paw:
        // private reservation).
        bool priv = (flags & 4) != 0;
        if (!priv) {
            // 0x144FB050E
            uint64_t node = get<uint64_t>(tex + 0x30);
            priv = true;
            while (node != 0) {
                const uint64_t word = get<uint64_t>(size_t(node));
                if ((word & 7) == 2) {
                    priv = get<uint8_t>(size_t(node) + 0x11) == 0xFF;
                    break;
                }
                node = word & ~uint64_t(7);
            }
        }
        // 0x144FB04E2
        if (priv && (get<uint8_t>(tex + 0x45) & 4) != 0) {
            // 0x144FB04F0, 0x144FB0500: VirtualFree(footpath, 0, MEM_RELEASE) thru big beast's import.
            const uint64_t at_cpu = t.call2(c.cpu_address_of, mem, get<uint64_t>(tex + 0x20));
            using Free = int32_t (*)(uint64_t, uint64_t, uint32_t);
            reinterpret_cast<Free>(get<size_t>(t.f(t.m->globals.virtual_free)))(at_cpu, 0, 0x8000);
        }
    }
    // 0x144FB04BC
    t.call1(c.release_parts, parts.at());
    put<uint64_t>(tex + 0x20, 0);
    if (vicious_gpu_mips_is_loaded(mem) != 0) {
        vicious_gpu_mips_field_names(mem, 0);
        {
            std::unique_lock l(RAMP_LOCK);
            RAMP_IMAGES.erase(mem);
        }
        {
            std::unique_lock l(ROWS_LOCK);
            ROWS_MEMORY.erase(mem);
        }
    }
    return 0;
}

// Hide painting's hauled grip: footpath (texture_address) when that one.
std::optional<uint64_t> loaded_handle(size_t texture) {
    if (texture == 0) return std::nullopt;
    const uint64_t address = texture_address(texture);
    if (vicious_gpu_mips_is_loaded(address) == 0) return std::nullopt;
    return address;
}

// Boulder weaves, as big beast trials weave pebble (70..84, 94..99,
// 121..124).
bool block_format(uint8_t format) {
    return uint8_t(format - 70) < 15 || uint8_t(format - 94) < 6 || uint8_t(format - 121) < 4;
}

// Plain cave wall of hide painting's height, as big beast lays one out (`tex_cpu_detile_copy_q`): rows of `row`
// pebbles (of boulders for boulder weave) at pitch of `row`, `rows` of them, `depth` slices at pitch of `slice`.
struct Measures {
    uint32_t row;
    uint32_t slice;
    uint32_t rows;
    uint32_t depth;
};

// Twins `image` into `len` pebbles at `to` laid out by `m`; `what` call sounds looker. Measures that differ from cave
// wall's howled out; what lies in both copied.
void lay_out(const layer::CpuImage& image, Measures m, uint8_t* to, size_t len, std::string_view what) {
    const std::vector<uint8_t>& bytes = *image.bytes;
    const size_t slice = size_t(image.row_bytes) * size_t(image.rows);
    const size_t slices = slice != 0 ? bytes.size() / slice : 0;
    if (image.row_bytes != m.row || image.rows != m.rows || slices < size_t(m.depth)) {
        warn(Warn::LoadedImage, [&] {
            return std::string(what) + ": the level's image has rows of " + std::to_string(image.row_bytes) +
                   " bytes, " + std::to_string(image.rows) + " a slice, " + std::to_string(slices) +
                   " slices; its layout " + std::to_string(m.row) + " bytes, " + std::to_string(m.rows) + " rows, " +
                   std::to_string(m.depth) + " slices";
        });
    }
    const size_t copy = std::min(image.row_bytes, m.row);
    for (size_t z = 0; z < std::min<size_t>(m.depth, slices); z++) {
        for (size_t y = 0; y < std::min(m.rows, image.rows); y++) {
            const size_t from = z * slice + y * size_t(image.row_bytes);
            const size_t at_ = z * size_t(m.slice) + y * size_t(m.row);
            if (at_ + copy <= len && from + copy <= bytes.size()) std::memcpy(to + at_, bytes.data() + from, copy);
        }
    }
}

struct LayoutVtable;

// Way of lying thing of this hut part's: 72 pebbles in shape of big beast's XG way of lying thing
// (`tex_xg_layout_create_q`, `tex_xg_layout_init_q`; vtable `off_1461ECEF0`), patches what big beast's clutch for
// plain cave wall of height, and vtable whose eight carvings echo for that plain cave wall. No XG hide painting
// computer (+8 0): big beast's lookers shout vtable's carvings, or devirtualise texel step count just when nest
// big-beast own trick, that this vtable's no.
struct PlainLayout {
    const LayoutVtable* vtable;
    // +8: big beast's XG hide painting computer; empty paw.
    uint64_t computer;
    // +16: row pitch of height's tiled cave wall; this rock plain one.
    uint32_t tiled_row;
    // +20 height, +24 subresource (height + slice * heights), +28 big beast's slice for texel step count (0:
    // shouter's z).
    uint32_t level;
    uint32_t subresource;
    uint32_t own_slice;
    // +32 row pitch, +36 slice pitch, +40 rows (of boulders), +44 slices, as Measures.
    uint32_t row;
    uint32_t slice;
    uint32_t rows;
    uint32_t depth;
    // +48: weave's seeds per element / 8, as big beast's.
    uint32_t bytes_per_element;
    uint32_t pad;
    // +56 tiled cave wall's pebbles, +64 tiled slice's: this rock plain cave wall's.
    uint64_t size;
    uint64_t slice_size;
    // Middle man's, past big beast's 72 pebbles: pebbles of element, of boulder for boulder weave (lookers of boulder
    // weave dance boulder coordinates).
    uint32_t element;

    Measures measures() const { return Measures{row, slice, rows, depth}; }
};

static_assert(offsetof(PlainLayout, row) == 32);
static_assert(offsetof(PlainLayout, bytes_per_element) == 48);
static_assert(offsetof(PlainLayout, slice_size) == 64);
static_assert(offsetof(PlainLayout, element) == 72);

// Big beast's eight way of lying carvings, in marching order.
struct LayoutVtable {
    // +0 (thing, delete) -> thing.
    PlainLayout* (*destroy)(PlainLayout*, uint32_t);
    // +8 -> +48.
    uint32_t (*bytes_per_element)(const PlainLayout*);
    // +16 (thing, x, y, z, taste) -> element's step count.
    uint64_t (*texel_offset)(const PlainLayout*, uint32_t, uint32_t, uint32_t, uint32_t);
    // +24 (thing, x, y, z) -> +48 * x + +32 * y + +36 * z.
    uint32_t (*linear_offset)(const PlainLayout*, uint32_t, uint32_t, uint32_t);
    // +32 (thing, to cave wall, from plain cave wall) -> bool: rows in.
    uint8_t (*tile_copy)(const PlainLayout*, uint8_t*, const uint8_t*);
    // +40 (thing, to plain cave wall, from cave wall) -> bool: rows out.
    uint8_t (*detile_copy)(const PlainLayout*, uint8_t*, const uint8_t*);
    // +48 -> +64.
    uint64_t (*slice_size)(const PlainLayout*);
    // +56 -> +36 * +44: plain cave wall's pebbles.
    uint32_t (*plain_size)(const PlainLayout*);
};

// Middle man's way of lying things breathing for big body: one grunted for to destroyed walked off as it.
PlainLayout* layout_destroy(PlainLayout* layout, uint32_t) { return layout; }

uint32_t layout_bytes_per_element(const PlainLayout* layout) { return layout->bytes_per_element; }

// Step count of element (x, y, z) in plain cave wall: boulders for boulder
// format, as the views' readers pass them (`tex_cpu_view_bc1_fetch_vfn_q`,
// `tex_cpu_view_bc7_fetch_vfn_q`: x >> 2, y >> 2).
uint64_t layout_texel_offset(const PlainLayout* l, uint32_t x, uint32_t y, uint32_t z, uint32_t) {
    return uint64_t(x) * l->element + uint64_t(y) * l->row + uint64_t(z) * l->slice;
}

uint32_t layout_linear_offset(const PlainLayout* l, uint32_t x, uint32_t y, uint32_t z) {
    return l->bytes_per_element * x + l->row * y + l->slice * z;
}

// Rows in or out: cave wall and plain cave wall laid out alike.
uint8_t layout_copy(const PlainLayout* layout, uint8_t* to, const uint8_t* from) {
    // Big beast's shouter dances cave walls of plain bigness.
    const size_t bytes = size_t(layout->slice) * size_t(layout->depth);
    if (to != from && bytes != 0) std::memcpy(to, from, bytes);
    return 1;
}

uint64_t layout_slice_size(const PlainLayout* layout) { return layout->slice_size; }

uint32_t layout_plain_size(const PlainLayout* layout) { return layout->slice * layout->depth; }

const LayoutVtable LAYOUT_VTABLE = {
    layout_destroy, layout_bytes_per_element, layout_texel_offset, layout_linear_offset,
    layout_copy,    layout_copy,              layout_slice_size,   layout_plain_size,
};

// Way of lying thing of middle man's for plain cave wall, from telling boulder of clan big beast's
// `tex_xg_layout_create_q` grabs: +0 hide painting's `rage_tex_desc` (+0 width, +2 height, +4 farness or row of
// stones, +6 dimension, +7 weave, +0xA heights), +16 height, +20 slice (+24 tie and +28 clan, that plain cave wall no
// hunger for). Measures big beast's for height's plain cave wall (`tex_xg_layout_init_q`: big-beast own row, slice,
// extent and farness tricks), so cave wall laid out by them what big beast's detile scratched. Thing lives for big
// body; footpath no moon 0. For looker that, like `tex_colour_ramp_sample_cpu_q`, knaps own way of lying thing and
// sniffs plain cave wall of hauled hide painting's height (level_image) thru it.
size_t plain_layout(size_t block) {
    const At& t = at();
    const auto& c = t.m->calls;
    const uint8_t format = get<uint8_t>(block + 7);
    const uint32_t level = get<uint32_t>(block + 16);
    const uint32_t slice_index = get<uint32_t>(block + 20);
    const uint32_t shift = block_format(format) ? 2 : 0;
    const uint32_t bits = uint32_t(t.call1(c.bits_per_element, format));
    // 0x140979D0C, 0x140979D22, 0x140979D34, 0x140979D4B
    const uint32_t row = uint32_t(t.call3(c.row_pitch, get<uint16_t>(block), format, level)) << shift;
    const uint32_t slice = uint32_t(t.call2(c.slice_pitch, block, level));
    const uint32_t rows = uint32_t(t.call3(c.level_extent, get<uint16_t>(block + 2), format, level)) >> shift;
    const uint32_t depth = uint32_t(t.call3(c.level_depth, get<uint16_t>(block + 4), get<uint8_t>(block + 6), level));
    auto* layout = new PlainLayout{};
    layout->vtable = &LAYOUT_VTABLE;
    layout->computer = 0;
    layout->tiled_row = row;
    layout->level = level;
    layout->subresource = level + slice_index * uint32_t(get<uint8_t>(block + 0xA));
    layout->own_slice = 0;
    layout->row = row;
    layout->slice = slice;
    layout->rows = rows;
    layout->depth = depth;
    layout->bytes_per_element = bits >> 3;
    layout->pad = 0;
    layout->size = uint64_t(slice) * uint64_t(depth);
    layout->slice_size = slice;
    layout->element = shift != 0 ? (2 * bits) & 0x1FFF'FFFE : bits >> 3;
    return reinterpret_cast<size_t>(layout);
}

// The plain images given to the views, kept for the process's life (as the
// Big beast hoards footpath it drop in window hole; stuff behind big beast's teardown swept window hole heaps on
// one).
std::mutex VIEW_IMAGES_LOCK;
std::vector<std::unique_ptr<uint8_t[]>>& VIEW_IMAGES = *new std::vector<std::unique_ptr<uint8_t[]>>();

// Window hole's way of lying thing and texels for hauled hide painting: height big beast's way of lying call sounds
// (+20; big beast knaps them all for height 0), middle man's way of lying of hide painting's own telling at that
// height, and height's plain cave wall laid out by it.
std::pair<size_t, uint64_t> loaded_view(size_t texture, uint64_t handle, size_t title_layout, uint64_t function) {
    uint32_t level = 0;
    if (title_layout != 0) {
        level = get<uint32_t>(title_layout + 20);
    } else {
        warn(Warn::ViewLayout,
             [&] { return "the view filled at " + hex(function) + " has no layout of the title's: level 0 is read"; });
    }
    // Telling boulder as `xmem_readback_item_alloc_dest_q` knaps one: 14 pebbles of telling, CPU clan, height, slice
    // 0, tie.
    Block<32> block;
    std::memcpy(block.b, reinterpret_cast<const void*>(texture + 0x38), 14);
    block.b[14] = uint8_t(get<uint16_t>(texture + 0x10) & 3);
    block.u32(16, level);
    block.u32(24, get<uint16_t>(texture + 0xE));
    const size_t layout = plain_layout(block.at());
    const PlainLayout& l = *reinterpret_cast<const PlainLayout*>(layout);
    const uint32_t title_row = title_layout != 0 ? get<uint32_t>(title_layout + 32) : l.row;
    const uint32_t title_rows = title_layout != 0 ? get<uint32_t>(title_layout + 40) : l.rows;
    if (title_row != l.row || title_rows != l.rows) {
        const uint32_t row = l.row, rows = l.rows;
        warn(Warn::ViewLayout, [&] {
            return "the view filled at " + hex(function) + ": the title's layout is for rows of " +
                   std::to_string(title_row) + " bytes, " + std::to_string(title_rows) + " rows; its texture's level " +
                   std::to_string(level) + " has " + std::to_string(row) + ", " + std::to_string(rows);
        });
    }
    const std::optional<layer::CpuImage> image = layer::level_image(handle, level);
    if (!image)
        unreached(function, "a CPU sampler view's texture has no plain image (the layer's premise line says why)");
    auto plain = std::make_unique<uint8_t[]>(size_t(l.size));
    lay_out(*image, l.measures(), plain.get(), size_t(l.size), "a CPU sampler view");
    const uint64_t texels = reinterpret_cast<uint64_t>(plain.get());
    {
        std::lock_guard g(VIEW_IMAGES_LOCK);
        VIEW_IMAGES.push_back(std::move(plain));
    }
    return {layout, texels};
}

// Stuff of window hole `index` (stone table's `fills`), big beast's scratches: one time (window hole's footpath 0
// till next sun), hide painting dug out as stuff digs out it, next sun way of lying (+24), bigness (+16) and texels'
// footpath (+8, tail). Hide painting whose footpath hauled grip snatches plain cave wall of height big beast's way of
// lying call sounds and way of lying thing of middle man's for it; other (big beast's fallback hide paintings) big
// beast's way of lying and cave's footpath.
void fill(size_t index) {
    const At& t = at();
    const vicious_game_mips_view_fill& f = t.m->fills[index];
    const size_t view = t.f(f.view);
    const uint64_t function = 0x1'4000'0000 + uint64_t(f.function.rva);
    // Big beast's window hole, globals, getters and hide painting.
    if (get<uint64_t>(view + 8) != 0) return;
    size_t texture = 0, swizzle_of = 0;
    if (f.texture.tag == VICIOUS_GAME_MIPS_VIEW_TEXTURE_GLOBAL) {
        texture = get<size_t>(t.f(f.texture.global));
        if (texture == 0) return;
        swizzle_of = texture;
    } else if (f.texture.getter_thrice) {
        if (t.call0(f.texture.getter_call) == 0) return;
        texture = size_t(t.call0(f.texture.getter_call));
        const size_t other = size_t(t.call0(f.texture.getter_call));
        if (texture == 0) return;
        swizzle_of = other;
    } else {
        texture = size_t(t.call0(f.texture.getter_call));
        if (texture == 0) return;
        swizzle_of = texture;
    }
    // Way of lying's carving: 10 more for swizzle mode 9 (+0x40).
    const size_t swizzled = get<uint8_t>(swizzle_of + 0x40) == 9 ? 1 : 0;
    const uint16_t width = get<uint16_t>(texture + 0x38), height = get<uint16_t>(texture + 0x3A);
    size_t entry = 0;
    uint16_t high = height;
    if (f.layout.tag == VICIOUS_GAME_MIPS_VIEW_LAYOUT_FIXED) {
        entry = f.layout.fixed;
    } else if (height == f.layout.by_height_height) {
        entry = f.layout.by_height_at;
        high = f.layout.by_height_height;
    } else {
        entry = f.layout.by_height_otherwise;
    }
    const size_t title_layout = get<size_t>(t.f(t.m->globals.view_layouts) + 8 * (entry + 10 * swizzled));
    const uint64_t size = uint64_t(high) << 32 | uint64_t(width);
    size_t layout = 0;
    uint64_t texels = 0;
    if (const std::optional<uint64_t> handle = loaded_handle(texture)) {
        std::tie(layout, texels) = loaded_view(texture, *handle, title_layout, function);
    } else {
        layout = title_layout;
        texels = t.call2(t.m->calls.cpu_address_of, get<uint64_t>(texture + 0x18), get<uint64_t>(texture + 0x20));
    }
    put<size_t>(view + 24, layout);
    put<uint64_t>(view + 16, size);
    put<uint64_t>(view + 8, texels);
}

// Weave paint ramp sniffs (it walks off any other lone, 0x14077A770): four pebbles texel.
constexpr uint64_t RAMP_FORMAT = 0x1C;

// At the call of `tex_cpu_address_of_q(memory, resource)` in
// `tex_colour_ramp_sample_cpu_q` (0x14077A75D), each taste: footpath ramp heaps on way of lying's step counts to. For
// hauled grip, height 0's plain cave wall at big beast's row pitch for weave ramp sniffs, hoarded till hide
// painting's letting go; 0 (ramp skips taste, 0x14077A76A) when middle man empty paw. Ramp's way of lying things all
// ramp_layout's, hoarded by hide painting's bigness, so hide painting with no grip, sniff at cave thru one of them,
// howled out.
uint64_t ramp_address(uint64_t mem, uint64_t resource) {
    const At& t = at();
    uint64_t handle = mem;
    if (resource != 0) {
        // Big beast's hide thing; footpath method (vt+0x58).
        using Address = uint64_t (*)(uint64_t);
        handle = reinterpret_cast<Address>(get<size_t>(get<size_t>(size_t(resource)) + 0x58))(resource);
    }
    if (vicious_gpu_mips_is_loaded(handle) == 0) {
        warn(Warn::RampTexture, [&] {
            return "the colour ramp's texture (memory " + hex(mem) + ", resource " + hex(resource) +
                   ") has no loaded handle: read at its memory through a plain layout";
        });
        // `tex_cpu_address_of_q(memory, resource)`.
        return t.call2(t.m->calls.cpu_address_of, mem, resource);
    }
    {
        std::shared_lock l(RAMP_LOCK);
        if (auto e = RAMP_IMAGES.find(handle); e != RAMP_IMAGES.end())
            return reinterpret_cast<uint64_t>(e->second.data());
    }
    const std::optional<layer::CpuImage> image = layer::level_image(handle, 0);
    if (!image) {
        warn(Warn::RampTexture,
             [&] { return "the colour ramp's texture at handle " + hex(handle) + " has no plain image: not sampled"; });
        return 0;
    }
    // `tex_level_row_pitch_q(width, format, level)`.
    const uint32_t row = uint32_t(t.call3(t.m->calls.row_pitch, image->width, RAMP_FORMAT, 0));
    const Measures m{row, row * image->rows, image->rows, 1};
    std::vector<uint8_t> plain(size_t(m.slice), 0);
    lay_out(*image, m, plain.data(), plain.size(), "the colour ramp");
    std::unique_lock l(RAMP_LOCK);
    return reinterpret_cast<uint64_t>(RAMP_IMAGES.try_emplace(handle, std::move(plain)).first->second.data());
}

// At shout of `tex_xg_layout_create_q(description block)` in `tex_colour_ramp_sample_cpu_q` (0x14077A876), one time
// per hide painting bigness: way of lying thing for plain cave wall.
uint64_t ramp_layout(uint64_t block) {
    // Ramp's telling boulder (0x14077A7FE to 0x14077A873).
    return plain_layout(size_t(block));
}

// The value that ends a row before its length (0x14404D959).
constexpr uint32_t ROW_END = 0xFFFF'BBFF;

// Head `len` pebbles of hauled grip `handle`'s cave as planted, hoarded (ROWS_MEMORY). Hide painting middle man no
// can toss them for (one with hide thing, whose content big beast's trails skin shed) howled out by middle man and
// big beast frozen this rock.
std::shared_ptr<const std::vector<uint8_t>> rows_memory(uint64_t handle, size_t len) {
    {
        std::shared_lock l(ROWS_LOCK);
        if (auto e = ROWS_MEMORY.find(handle); e != ROWS_MEMORY.end() && e->second->size() >= len) return e->second;
    }
    std::optional<std::vector<uint8_t>> bytes = layer::memory_start(handle, len);
    if (!bytes) unreached(0x1'4404'D956, "the rows' loaded texture has no memory the layer can rebuild");
    auto shared = std::make_shared<const std::vector<uint8_t>>(std::move(*bytes));
    std::unique_lock l(ROWS_LOCK);
    ROWS_MEMORY.insert_or_assign(handle, shared);
    return shared;
}

// in skin of `tex_rows_u32_read_from_memory_q(object)` 0x14404D770: rows of four pebbles archetype extension thing
// hoards ({+0x20 capacity, +0x24
// count, +0x28 rows of {count, count, values}}), read once per object from
// Head hide painting of archetype's drawable that cave and window hole of own. Big beast sniffs them at footpath in
// hide painting's cave patch (+0x18), linearly, with no way of lying thing: `width >> (8 - (width & 7))` rows of
// `0x100 >> (width & 7)` four pebbles, each up to head ROW_END. Hauled hide painting's patch clutches grip, and
// pebbles middle man's rebuilding of cave's dawn as it planted (vicious_gpu_mips_memory_start, hoarded by grip); any
// other hide painting sniff where cave, as big beast. (tracked hide painting's patch 0 on old cave too, and big beast
// dances over it.)
void rows_from_memory(uint64_t object) {
    const At& t = at();
    const auto& c = t.m->calls;
    const size_t o = size_t(object);
    // Big beast's thing, drawable, hide painting trail and hide paintings, as trick sniffs them; hole digger's cave.
    // 0x14404D78E
    const uint64_t archetype = get<uint64_t>(o + 8);
    if (archetype == 0) return;
    const size_t drawable = size_t(t.call1(c.archetype_drawable, archetype));
    if (drawable == 0) return;
    // 0x14404D7B1: drawable's hide paintings, trail lain down by 0.
    size_t list = size_t(get<uint64_t>(get<size_t>(drawable + 0x10) + 0x30) & ~uint64_t(7));
    // 0x14404D7BD: rows thing trot.
    const size_t had = get<uint32_t>(o + 0x24);
    const size_t had_at = get<size_t>(o + 0x28);
    for (size_t i = 0; i < had; i++) {
        const size_t e = had_at + 16 * i;
        put<uint32_t>(e + 4, 0);
        const uint64_t values = get<uint64_t>(e + 8);
        if (values != 0) t.call1(c.free, values);
        put<uint32_t>(e, 0);
        put<uint64_t>(e + 8, 0);
    }
    put<uint32_t>(o + 0x24, 0);
    if (list == 0) return;
    // 0x14404D81C: head hide painting with window hole other than old habit hide painting's, cave, and width that
    // tosses row.
    const uint64_t default_view = get<uint64_t>(t.f(t.m->globals.default_view));
    size_t tex = 0;
    uint32_t width = 0;
    for (;;) {
        tex = get<size_t>(list);
        if (tex == 0) return;
        list += 8;
        if (get<uint64_t>(tex + 0x28) != default_view && get<uint64_t>(tex + 0x18) != 0) {
            width = get<uint16_t>(tex + 0x38);
            if ((width >> (8 - (width & 7))) != 0) break;
        }
    }
    // 0x14404D87B
    const uint32_t rows = width >> (8 - (width & 7));
    const uint32_t row_len = 0x100u >> (width & 7);
    if (get<uint32_t>(o + 0x20) < rows) {
        // 0x14404D89A: room for rows.
        const uint64_t room = t.call2(c.alloc_aligned, 8, uint64_t(rows << 4));
        if (get<uint32_t>(o + 0x24) != 0) unreached(0x1'4404'DA28, "the object has rows after they were cleared");
        const uint64_t old = get<uint64_t>(o + 0x28);
        if (old != 0) t.call1(c.free, old);
        put<uint64_t>(o + 0x28, room);
        put<uint32_t>(o + 0x20, rows);
    }
    // 0x14404D8ED
    const size_t rows_at = get<size_t>(o + 0x28);
    if (rows_at == 0) unreached(0x1'4404'D8FF, "no memory for the object's rows");
    std::memset(reinterpret_cast<void*>(rows_at), 0, 16 * size_t(rows));
    put<uint32_t>(o + 0x24, rows);
    // Pebbles rows sniff from: hauled hide painting's from middle man, by grip.
    const uint64_t mem = get<uint64_t>(tex + 0x18);
    std::shared_ptr<const std::vector<uint8_t>> placed;
    if (vicious_gpu_mips_is_loaded(mem) != 0)
        placed = rows_memory(mem, 4 * size_t(rows) * size_t(row_len));
    else if (layer::is_handle(mem))
        unreached(0x1'4404'D956, "the rows' texture is a mip texture, whose memory is a handle");
    std::vector<uint32_t> values;
    values.reserve(row_len);
    for (uint32_t row = 0; row < rows; row++) {
        // 0x14404D934: row's plant, by hide painting's patches one more sun.
        const size_t at_ = size_t(uint64_t((0x100u >> (get<uint8_t>(tex + 0x38) & 7)) * row) << 2);
        values.clear();
        for (size_t i = 0; i < size_t(row_len); i++) {
            uint32_t value = 0;
            if (placed) {
                if (at_ + 4 * i + 4 > placed->size())
                    unreached(0x1'4404'D956, "a row read past the end of its loaded texture's memory");
                std::memcpy(&value, placed->data() + at_ + 4 * i, 4);
            } else {
                value = get<uint32_t>(get<size_t>(tex + 0x18) + at_ + 4 * i);
            }
            if (value == ROW_END) break;
            values.push_back(value);
        }
        // 0x14404D975
        const uint32_t count = uint32_t(values.size());
        uint64_t kept = 0;
        if (count != 0) {
            // 0x14404D97D
            kept = t.call2(c.alloc_aligned, 4, uint64_t(count) << 2);
            if (kept == 0) unreached(0x1'4404'DA0A, "no memory for a row's values");
            std::memcpy(reinterpret_cast<void*>(kept), values.data(), size_t(count) * 4);
        }
        // 0x14404D9B4
        const size_t e = get<size_t>(o + 0x28) + 16 * size_t(row);
        put<uint32_t>(e + 4, 0);
        const uint64_t old = get<uint64_t>(e + 8);
        if (old != 0) t.call1(c.free, old);
        put<uint32_t>(e, count);
        put<uint32_t>(e + 4, count);
        put<uint64_t>(e + 8, kept);
    }
}

uint64_t fill0() { return fill(0), 0; }
uint64_t fill1() { return fill(1), 0; }
uint64_t fill2() { return fill(2), 0; }
uint64_t fill3() { return fill(3), 0; }
uint64_t fill4() { return fill(4), 0; }
uint64_t fill5() { return fill(5), 0; }
uint64_t fill6() { return fill(6), 0; }
uint64_t fill7() { return fill(7), 0; }

// Stuffs in stone table's marching order, and big beast's call sounds for them.
constexpr std::pair<const char*, uint64_t (*)()> FILLS[8] = {
    {"tex_cpu_view_fill_rgba8_256x128_q", fill0},
    {"tex_cpu_view_fill_heightmap_bc7_q", fill1},
    {"tex_cpu_view_fill_watersystemheightmap_q", fill2},
    {"tex_cpu_view_fill_efc05bbf_q", fill3},
    {"tex_cpu_view_fill_9eaefcc6_q", fill4},
    {"tex_cpu_view_fill_98d5b7cd_q", fill5},
    {"tex_cpu_view_fill_f8abfe2d_q", fill6},
    {"tex_cpu_view_fill_230beef4_q", fill7},
};

// `gctx_texture_readback_sync_level_q(texture, level, copy out) -> item`: item knapped, fire spirit's toil offered
// and squatted for.
size_t readback_item(const At& t, uint64_t texture, uint32_t level, bool copy_out) {
    return size_t(t.call3(t.m->calls.readback_sync_level, texture, level, copy_out ? 1 : 0));
}

// What big beast's twin out (`tex_readback_item_copy_out_q` 0x1456E1930, `tex_readback_item_copy_to_q` 0x140979D80)
// walks off in `item`, with middle man's plain cave wall of item's height (+0x40) of hauled `handle` in skin of big
// beast's detile of hide painting's cave: cave wall in big beast's dug hole laid out by item's way of lying thing
// (row and slice pitches, as `tex_cpu_detile_copy_q` scratches them), +0x18 cave wall, +0x24 bigness, +0x4A (plain
// cave wall) and +0x49 (copied out: item lets loose cave wall with itself) lay. `site` call sounds looker.
void give_image(const At& t, size_t item, uint64_t handle, uint64_t site) {
    const auto& c = t.m->calls;
    // Big beast's way of lying thing and tricks.
    if (get<uint64_t>(item + 0x50) != 0)
        warn(Warn::LoadedCopy, [&] {
            return "readback item " + hex(item) + " of loaded handle " + hex(handle) + " has a GPU copy destination";
        });
    const size_t layout = get<size_t>(item + 0x38);
    if (layout == 0 || get<size_t>(layout) != t.f(t.m->globals.layout_vtable))
        unreached(site, "a loaded texture's readback item has no layout object of the title's");
    // 0x1456E1941: plain cave wall's bigness, way of lying vt+56.
    using PlainSize = uint32_t (*)(size_t);
    const uint32_t size = reinterpret_cast<PlainSize>(get<size_t>(get<size_t>(layout) + 56))(layout);
    put<uint32_t>(item + 0x24, size);
    // 0x1456E195A
    const size_t to = size_t(t.call1(c.new16, size));
    if (to == 0) unreached(site, "xmem_new16 gave no memory for a readback item's image");
    // 0x140979D80: in skin of way of lying's detile (vt+40), middle man's cave wall of height.
    const uint32_t level = get<uint32_t>(item + 0x40);
    const std::optional<layer::CpuImage> image = layer::level_image(handle, level);
    if (!image) unreached(site, "a wind readback's texture has no plain image (the layer's premise line says why)");
    const Measures measures{get<uint32_t>(layout + 32), get<uint32_t>(layout + 36), get<uint32_t>(layout + 40),
                            get<uint32_t>(layout + 44)};
    lay_out(*image, measures, reinterpret_cast<uint8_t*>(to), size_t(size), "a wind readback item");
    // 0x140979DB7
    t.call1(c.item_free_source, item);
    put<uint64_t>(item + 0x18, to);
    uint32_t bytes = get<uint32_t>(item + 0x24);
    if (bytes == 0) {
        // 0x140979DE0
        bytes = uint32_t(t.call1(c.plain_size, item + 8));
    }
    put<uint32_t>(item + 0x24, bytes);
    put<uint8_t>(item + 0x4A, 1);
    // 0x1456E1966
    put<uint8_t>(item + 0x49, 1);
}

// in skin of `tex_bc_readback_sync_level0_q(texture) -> cache` 0x1456E1990: wind's boulder winter store over height 0
// of boulder-weave hide painting. Hauled hide painting's item knapped with no twin out and tossed middle man's cave
// wall of height 0 (give_image); other's as big beast knaps it, copied out.
uint64_t bc_level0(uint64_t texture) {
    const At& t = at();
    const size_t tex = size_t(texture);
    // Big beast's hide painting and dug hole of winter store.
    // 0x1456E199E
    const size_t cache = size_t(t.call1(t.m->calls.new16, 0x4508));
    const std::optional<uint64_t> handle = loaded_handle(tex);
    // 0x1456E19AE
    const size_t item = readback_item(t, texture, 0, !handle);
    if (handle && item != 0) give_image(t, item, *handle, 0x1'456E'19AE);
    put<uint64_t>(cache, item);
    // 0x1456E19B6
    if (!block_format(get<uint8_t>(tex + 0x3F)))
        unreached(0x1'456E'1A3C, "the wind's level 0 readback of a texture of no block format");
    // 0x1456E19DE: tags, next sun knots.
    std::memset(reinterpret_cast<void*>(cache + 0x4008), 0xFF, 0x400);
    std::memset(reinterpret_cast<void*>(cache + 0x4408), 0, 0x100);
    return cache;
}

// in skin of `tex_wind_entry_level_readbacks_create_q(entry)` 0x1409782F0: carving's height winter stores (each
// height for carving +0xB9 == 1, else height 0), each with carry back item. Hauled hide painting's items knapped with
// no twin out and tossed middle man's cave wall of their height (give_image), where big beast's sniff hide painting's
// cave in plant; other's as big beast knaps them.
uint64_t wind_levels(uint64_t entry) {
    const At& t = at();
    const auto& c = t.m->calls;
    const size_t e = size_t(entry);
    // Big beast's carving, row of stones {+0xD8 capacity, +0xDC tally, +0xE0 items} and hide painting.
    const uint64_t texture = get<uint64_t>(e + 0xD0);
    if (texture == 0 || get<uint32_t>(e + 0xDC) != 0) return texture;
    // 0x14097831C
    uint32_t levels = 1;
    if (get<uint8_t>(e + 0xB9) == 1) {
        // 0x1409783FB
        levels = get<uint8_t>(size_t(texture) + 0x42);
        if (levels == 0) {
            put<uint32_t>(e + 0xDC, 0);
            return texture;
        }
    }
    // 0x140978331
    uint32_t count = 0;
    if (get<uint32_t>(e + 0xD8) < levels) {
        // 0x140978342
        t.call2(c.array_reserve, e + 0xD8, levels);
        count = get<uint32_t>(e + 0xDC);
    }
    if (count != levels) {
        // 0x140978371
        const size_t items = get<size_t>(e + 0xE0);
        std::memset(reinterpret_cast<void*>(items + 8 * size_t(count)), 0, 8 * size_t(levels - count));
    }
    put<uint32_t>(e + 0xDC, levels);
    const std::optional<uint64_t> handle = loaded_handle(size_t(texture));
    for (uint32_t level = 0; level < levels; level++) {
        // 0x140978391
        const size_t cache = size_t(t.call1(c.new16, 0x1010));
        if (cache != 0) {
            // 0x1409783AA
            const size_t item = readback_item(t, get<uint64_t>(e + 0xD0), level, false);
            if (handle && item != 0) give_image(t, item, *handle, 0x1'4097'83AA);
            // 0x1409783B1: 256 tags {-1, 0xDEADBEEFDEADBEEF, 0}.
            for (size_t i = 0; i < 0x1000; i += 16) {
                put<uint32_t>(cache + i, UINT32_MAX);
                put<uint16_t>(cache + i + 12, 0);
                put<uint64_t>(cache + i + 4, 0xDEAD'BEEF'DEAD'BEEF);
            }
            put<uint64_t>(cache + 0x1008, item);
            put<uint32_t>(cache + 0x1000, 0x100);
        }
        // 0x1409783E9
        put<size_t>(get<size_t>(e + 0xE0) + 8 * size_t(level), cache);
    }
    return get<uint64_t>(e + 0xE0);
}

// ---- streaming step beside paint hunter ----

// Tail of sun's last moon jumps to streaming step (0x4FD22D0): shed skins that landed swapped in, new ones cut, worn
// caves given back. Paint hunter cuts them all himself while sun's trails wait to be hurled. Here one hunter more cuts
// them, and paint hunter goes on; before he bone notes first moon of next sun he stops till step is done, so each trail
// points at same heights as before; while he stands there hunter ends bite in hand and leaves rest for next sun. Big beast's knot of lists held all step long, as big beast holds it: its other
// shouts of step stand behind it.
namespace beside {

constexpr size_t MOON_END = 0x11'FDC3, STEP = 0x4FD'22D0, KNOT = 0x4B40, UNKNOT = 0x4D9'DAB0, GUARD_TIE = 0x5'4DF0,
                 GUARD_LOOSE = 0x504'98A0, FINISHED = 0x4DA'86D0;
constexpr size_t LISTS = 0x9C3'E040, GIVING = 0x9C3'D828, GIVING_TAIL = 0x9C3'D830, FREE = 0x9C3'E110, NEST_KNOTS = 0x9C3'D840;
constexpr size_t SUN = 0xA94'37AC, MAKER = 0xAAD'45B0, OWN_MAKER = 0x13A8;

// Big beast's guard for `count` nests and `bytes`; untied also when it was no taken, as big beast does.
struct Guard {
    const At& t;
    Block<16> block;
    Guard(const At& on, uint32_t count, uint64_t bytes) : t(on) {
        using Tie = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
        reinterpret_cast<Tie>(t.f(GUARD_TIE))(block.at_mut(), count, bytes, 0, 0);
    }
    ~Guard() { t.call1(GUARD_LOOSE, block.at_mut()); }
    Guard(const Guard&) = delete;
    bool taken() const { return block.b[4] != 0; }
};

// Carvings of `job`, first to last of its ring; no when `f` grunted no.
template <typename F>
bool each(size_t job, F&& f) {
    uint32_t i = get<uint32_t>(job + 0x68);
    const uint32_t end = get<uint32_t>(job + 0x6C);
    if (i == end) return true;
    const size_t ring = get<size_t>(job + 0x60);
    const size_t list = get<size_t>(ring);
    const uint32_t capacity = get<uint32_t>(ring + 0x10);
    while (i != end) {
        if (!f(Entry{list + 16 * size_t(i)})) return false;
        if (++i == capacity) i = 0;
    }
    return true;
}

// Chore's row of ring let loose, chore laid on heap of free ones.
void laid_by(const At& t, size_t job) {
    put<uint32_t>(get<size_t>(job + 0x60) + 8, get<uint32_t>(job + 0x6C));
    put<size_t>(job + 0x60, 0);
    put<size_t>(job, get<size_t>(t.f(FREE)));
    put<size_t>(t.f(FREE), job);
}

// 0x121F20: chores whose sniffs landed, heights swapped in, nests nobody wants let go.
void landed(const At& t, uint32_t sun) {
    const size_t reading = t.f(t.m->globals.jobs_reading), giving = t.f(GIVING);
    if (get<size_t>(reading) == 0) return;
    const Guard guard(t, 0, 0);
    if (!guard.taken()) return;
    for (size_t job; (job = get<size_t>(reading)) != 0;) {
        if (t.call0(FINISHED) < get<uint64_t>(job + 0x58)) return;
        put<size_t>(reading, get<size_t>(job));
        bool kept = false;
        each(job, [&](Entry e) {
            const uint32_t cur = e.cur(), w = e.wanted();
            const size_t nest = slot_of(t, e.texinfo()).a;
            if (cur != w) std::atomic_ref<uint8_t>(*reinterpret_cast<uint8_t*>(nest + (cur > w ? 11 : 10))).fetch_sub(1);
            if (w != 0) {
                swap_in(e.texinfo(), e.a);
                kept |= e.memory() != 0;
                return true;
            }
            const uint64_t knot = t.f(NEST_KNOTS) + 4 * (e.levels() & 0x1F8);
            t.call1(KNOT, knot);
            // (Read one more sun under knot.)
            const size_t texinfo = e.texinfo();
            uint64_t texture = 0;
            if (get<uint16_t>(texinfo + 6) != 0 && e.wanted() == 0)
                if (const Slot slot = slot_of(t, texinfo); slot.dword8() == 0) texture = slot_free_memory(texinfo, slot.a);
            t.call1(UNKNOT, knot);
            if (texture != 0) t.release_ref(texture);
            return true;
        });
        if (!kept && get<size_t>(giving) == 0) {
            laid_by(t, job);
            continue;
        }
        put<size_t>(job, 0);
        put<size_t>(get<size_t>(giving) == 0 ? giving : get<size_t>(t.f(GIVING_TAIL)), job);
        put<size_t>(t.f(GIVING_TAIL), job);
        put<uint32_t>(job + 0x88, kept ? sun + 2 : 0);
        if (stamps()) return;
    }
}

// 0x4FD22D0 for "not all", at `sun`.
void cut(const At& t, uint32_t sun) {
    const size_t waiting = t.f(t.m->globals.jobs_pending), giving = t.f(GIVING);
    t.call1(KNOT, t.f(LISTS));
    for (size_t job; (job = get<size_t>(waiting)) != 0;) {
        if (sun < get<uint32_t>(job + 0x88)) break;
        const bool ready = each(job, [&](Entry e) {
            const uint32_t w = e.wanted();
            const bool drops = e.cur() > w && (w == 0 || class_of(t, e.texinfo()).n() < w);
            return !drops || uint8_t(drop_ready(e.texinfo(), e.levels())) != 0;
        });
        if (!ready) break;
        const Guard guard(t, get<uint32_t>(job + 0x8C), get<uint64_t>(job + 0x80));
        if (!guard.taken()) break;
        residency_update(get<size_t>(waiting));
    }
    landed(t, sun);
    for (size_t job; (job = get<size_t>(giving)) != 0;) {
        const uint32_t due = get<uint32_t>(job + 0x88);
        if (sun < due) break;
        if (due != 0) {
            uint32_t ranges = 0;
            const bool ready = each(job, [&](Entry e) {
                if (e.memory() == 0) return true;
                const uint32_t n = class_of(t, e.texinfo()).n();
                if (e.cur() != 0 && (n >= e.cur() || n >= e.wanted())) ranges++;
                return uint8_t(release_ready(get<uint32_t>(e.texinfo()), e.levels(), e.memory())) != 0;
            });
            if (!ready) break;
            if (ranges != 0) {
                const Guard guard(t, ranges, 0);
                if (!guard.taken()) break;
                each(job, [&](Entry e) {
                    if (e.memory() != 0) release_levels(e.texinfo(), e.a);
                    return true;
                });
            }
        }
        put<size_t>(giving, get<size_t>(get<size_t>(giving)));
        laid_by(t, job);
        if (stamps()) break;
    }
    t.call1(UNKNOT, t.f(LISTS));
}

struct Hand {
    std::mutex lock;
    std::condition_variable asked, over;
    bool full = false;
    uint32_t sun = 0;
    // Since tail line: steps, their ticks, longest; stops of paint hunter for one, same.
    uint32_t steps = 0, stops = 0;
    uint64_t step_ticks = 0, step_most = 0, stop_ticks = 0, stop_most = 0;
};
// (Hunter outlives main's own bones: this one no moon buried.)
Hand& hand() {
    static auto* const h = new Hand;
    return *h;
}
// Paint hunter came by since tail step, so he will stop for next one too; hunter dawned; jump planted.
std::atomic<bool> g_came_by{false}, g_dawned{false};
bool PLANTED = false;

void told(Hand& h) {
    if (h.steps < 1024) return;
    LARGE_INTEGER second{};
    QueryPerformanceFrequency(&second);
    const auto ms = [&](uint64_t ticks) { return double(ticks) * 1000.0 / double(second.QuadPart); };
    hle::log(Level::Info, TARGET,
             std::format("streaming step on its own thread: {} steps, {:.2f} ms each, the longest {:.1f} ms; the render "
                         "thread waited for {} of them, {:.2f} ms each, the longest {:.1f} ms",
                         h.steps, ms(h.step_ticks) / h.steps, ms(h.step_most), h.stops,
                         h.stops ? ms(h.stop_ticks) / h.stops : 0.0, ms(h.stop_most)));
    h.steps = h.stops = 0;
    h.step_ticks = h.step_most = h.stop_ticks = h.stop_most = 0;
}

// (No bad omen may walk out: paint hunter would stop for ever.)
void serve() noexcept {
    SetThreadDescription(GetCurrentThread(), L"vicious-streaming");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    vicious_gpu_frame_cores();
    static const bool times = hle::env_trimmed("VICIOUS_PHASE_TIMES").value_or("") == "1";
    const At& t = at();
    Hand& h = hand();
    std::unique_lock g(h.lock);
    for (;;) {
        h.asked.wait(g, [&] { return h.full; });
        const uint32_t sun = h.sun;
        g.unlock();
        tls_ready(t);
        t_sun = &sun;
        const uint64_t from = Took::ticks();
        if (times)
            timed([&] {
                cut(t, sun);
                return uint64_t(0);
            });
        else
            cut(t, sun);
        const uint64_t took = Took::ticks() - from;
        t_sun = nullptr;
        g.lock();
        h.full = false;
        h.steps++;
        h.step_ticks += took;
        h.step_most = std::max(h.step_most, took);
        told(h);
        h.over.notify_all();
    }
}

bool dawned() {
    static const bool on = [] {
        try {
            std::thread(serve).detach();
        } catch (const std::system_error&) {
            hle::log(Level::Warn, TARGET, "streaming step: no thread of its own, the title does it in its place");
            return false;
        }
        g_dawned = true;
        return true;
    }();
    return on;
}

// in skin of last moon's tail jump to step (`all` 0 there).
uint64_t moon_ended(uint64_t all) {
    const At& t = at();
    if (uint8_t(all) != 0 || !g_came_by.exchange(false, std::memory_order_relaxed)) return t.call1(STEP, all);
    // (Hide paintings knapped with hunter's own maker: big beast's where he was given none. Other one: cut here.)
    const uint64_t own = get<uint64_t>(title_tls_block() + OWN_MAKER);
    if ((own != 0 && own != get<uint64_t>(t.f(MAKER))) || !dawned()) return t.call1(STEP, all);
    Hand& h = hand();
    {
        std::lock_guard g(h.lock);
        h.sun = get<uint32_t>(t.f(SUN));
        h.full = true;
    }
    h.asked.notify_one();
    return 1;
}

}  // Namespace beside

}  // Namespace

void step_over() {
    if (!beside::PLANTED) return;
    beside::g_came_by.store(true, std::memory_order_relaxed);
    if (!beside::g_dawned.load(std::memory_order_relaxed)) return;
    beside::Hand& h = beside::hand();
    std::unique_lock g(h.lock);
    if (!h.full) return;
    const uint64_t from = Took::ticks();
    g_stamps.store(true, std::memory_order_relaxed);
    h.over.wait(g, [&] { return !h.full; });
    g_stamps.store(false, std::memory_order_relaxed);
    const uint64_t took = Took::ticks() - from;
    h.stops++;
    h.stop_ticks += took;
    h.stop_most = std::max(h.stop_most, took);
}

// Swaps hide streamed hide paintings's tricks that call sound cave (mip streaming's and hauled hide paintings's) in
// cave wall at `base` (big beast's mip stone table). All or empty paw: each carving sniffed side by side before head
// scratched. Middle man serves mip heights and hauled hide paintings just under grips, so moult with no stone table,
// or cave wall whose carvings no code stone table call sounds, bad omen that freezes gallop. Shout before big beast
// gallops, behind river pager's snares.
std::string install(std::string_view blake3_hex, size_t base) {
    size_t rows = 0;
    const vicious_game_mips_mips* table = vicious_game_mips_table(&rows);
    const vicious_game_mips_mips* m = nullptr;
    for (size_t i = 0; i < rows && !m; i++)
        if (same_hash(table[i].blake3, blake3_hex)) m = &table[i];
    if (!m)
        return std::string(
            "no table of mip streaming's functions for this build (mips): the layer serves mip levels only under "
            "handles, through their replacements");
    std::vector<place::Function> replacements = {
        {"tex_mip_residency_update_q", &m->residency_update, &residency_update},
        {"tex_mip_release_levels_q", &m->release_levels, &release_levels},
        {"tex_mip_release_ready_q", &m->release_ready, &release_ready},
        {"tex_mip_drop_ready_q", &m->drop_ready, &drop_ready},
        {"tex_mip_swap_in_levels", &m->swap_in, &swap_in},
        {"tex_mip_slot_free_memory_q", &m->slot_free_memory, &slot_free_memory},
        {"tex_get_gpu_address", &m->gpu_address, &gpu_address},
        {"desc_write_texture_srv", &m->write_view, &write_view},
        {"desc_rewrite_texture_srv_mip_range", &m->rewrite_view, &rewrite_view},
        {"tex_hashed_texture_readback_once_q", &m->readback_once, &readback_once},
        {"tex_init_loaded_q", &m->init_loaded, &init_loaded},
        {"tex_release", &m->release, &release},
        {"tex_bc_readback_sync_level0_q", &m->bc_level0, &bc_level0},
        {"tex_wind_entry_level_readbacks_create_q", &m->wind_levels, &wind_levels},
        {"tex_rows_u32_read_from_memory_q", &m->rows_from_memory, &rows_from_memory},
    };
    for (size_t i = 0; i < 8; i++) replacements.push_back({FILLS[i].first, &m->fills[i].function, FILLS[i].second});
    constexpr const char* WHY =
        " is not the code the table names (mips): the layer serves mip levels only under handles, through their "
        "replacements";
    if (const place::Function* f = place::other_code(base, replacements))
        return place::at_text(f->name, f->title->rva) + WHY;
    const struct {
        const char* name;
        const vicious_game_mips_call_site* site;
        place::Hook hook;
    } sites[] = {
        {"the colour ramp's call of tex_cpu_address_of_q", &m->ramp_address, &ramp_address},
        {"the colour ramp's call of tex_xg_layout_create_q", &m->ramp_layout, &ramp_layout},
    };
    for (const auto& s : sites)
        if (!place::same(base + s.site->rva, s.site->bytes)) return place::at_text(s.name, s.site->rva) + WHY;
    AT.m = m;
    AT.base = base;
    for (const auto& s : sites) {
        const std::string call = place::at_text(s.name, s.site->rva);
        if (const std::string error = place::call(base, *s.site, s.hook); !error.empty())
            return call + " not changed after it was compared: " + error;
        hle::log(Level::Debug, TARGET, "hook: " + call + " calls the layer (mips)");
    }
    // With some hide swapped and not all, grip paw at big beast code that grabs it for footpath.
    if (const std::string error = place::replace_all(base, replacements, TARGET, "mips"); !error.empty())
        return error + "; mip streaming would be half replaced";
    if (hle::env_trimmed("VICIOUS_PHASE_TIMES").value_or("") == "1") {
        static constexpr uint8_t ENTRY[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38};
        const std::string why = place::known_build(blake3_hex) ? place::detour(base + 0x4fd22d0, ENTRY, &step, g_step) : std::string("another build");
        hle::log(Level::Info, TARGET, "streaming step timed (VICIOUS_PHASE_TIMES) on=" + std::string(why.empty() ? "true" : "false " + why));
    }
    if (core::step_on("F6") && place::known_build(blake3_hex)) {
        static constexpr uint8_t JUMP[] = {0xE9, 0x08, 0x25, 0xEB, 0x04};
        const std::string why = place::replace(base, {.rva = beside::MOON_END, .entry = {JUMP, sizeof JUMP}, .rip_relative = {}}, &beside::moon_ended);
        beside::PLANTED = why.empty();
        hle::log(Level::Info, TARGET, "streaming step on a thread of its own on=" + std::string(why.empty() ? "true" : "false " + why));
    }
    return {};
}

}  // Namespace vicious::app::mips
