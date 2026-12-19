// Mip streaming's functions that name memory, replaced whole.
//
// The title kept the address of a range of its memory where a texture's
// levels lived: in the texture's memory field (+0x18) and in a job entry's
// memory field (+8); it read the levels' bytes into the range, made its
// views at the address, mapped and unmapped the range's pages and gave it
// back to its allocator. The functions that did so are replaced whole here
// (vicious_loader_replace, no original kept, no byte edited): each is the
// title's function transcribed branch for branch from its decompilation and
// its disassembly, its slot, entry and texture writes and its calls as the
// title's, and only the lines that named memory changed. Where the title
// asked its allocator for a range, the layer hands out a handle
// (cpp\gpu\mips\); a read's destination is the layer's buffer for the
// handle's open change, and no read is made for a change the layer answered
// from a texture it has on the card (the kept textures: the handle's range
// names its content, At::content); a mapping command is a change of the
// handle's level set or nothing; a free is the handle's release; a view at a
// handle is the layer's view. The functions run where the title's did: the
// mip functions on the stream tick's thread under `g_tex_mip_lock`, the
// address getter and the view writers on whatever thread makes or views a
// texture, the reader where the title calls it.
//
// The count of the stream pool (`xmem_stream_pool_release`) is the title's,
// except that a small range (one whose rounded size is not a multiple of
// 64 KiB: the title's own test at its release) is counted at its size where
// the console counted the bucket blocks the range lay in: added to the
// residency update's counter when it is handed out, taken from it (or
// released) when it is given back. The size each small handle was counted
// at is kept until its release.
//
// A loaded texture (a resource's, placed by `tex_init_loaded_q`) is held
// under the third kind of handle (vicious_gpu_mips_hand_out_loaded), handed
// out with the texture's bytes at its place. Replaced whole for it:
// `tex_init_loaded_q`, which hands out the handle where the title passed the
// texture's memory to `tex_create_d3d_resource` and tells the layer whether
// the memory field names it once that call has returned; `tex_release`, for
// every texture, which tells the layer the field no longer names a loaded
// handle; the title's CPU readers of loaded texels: the eight CPU sampler
// view fills (`tex_cpu_view_fill_*_q`), which give their view a plain image
// of the texture's level, kept for the process's life, and a layout object
// of this module's (plain_layout) whose vtable answers for a plain image;
// and the wind's two (`tex_bc_readback_sync_level0_q`,
// `tex_wind_entry_level_readbacks_create_q`), which make their readback
// items as the title does with no copy out and give each a plain image of
// its level in the title's own allocation, as the title's copy out does, so
// that the item owns it and frees it with itself. The images come from the
// layer (level_image), on the reader's thread, which waits for the card if
// it must. A reader's texture with no handle (the title's own fallback
// textures) goes the title's way. The colour ramp's sampler
// (`tex_colour_ramp_sample_cpu_q`) stands, and the two calls in it that name
// texture memory call this module (ramp_address, ramp_layout). One reader
// takes no plain image: `tex_rows_u32_read_from_memory_q` reads the
// texture's memory itself, linearly, and is given the memory's start as it
// was placed, rebuilt by the layer (rows_from_memory). A view of any texture
// whose address is a handle is the layer's view of the handle, with a
// resource object or without one (placed_view).
//
// Notation: `cur` the levels an entry holds now (qword 0 bits 0-2), `w` the
// levels it wants (bits 61-63), `n` the class's count of levels that reload
// whole (class dword +4 bits 24-26), `E` the class's level entries (dword +4
// bits 0-2, one more when the class key is 0x10000000 or above); a count of
// `k` levels starts at entry `E - k`. Branch labels are the title's addresses.
#include "app/mips.h"

#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "bridge/game.h"
#include "bridge/gpumips.h"
#include "bridge/gputexevents.h"
#include "bridge/loader.h"
#include "hle/common.h"

namespace vicious::app::mips {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_mips";

// ---- the layer (cpp\gpu\mips\) ----

namespace layer {

bool is_handle(uint64_t value) { return (value & VICIOUS_GPU_MIPS_HANDLE) != 0; }

// A plain image of a texture's level (cpu_image: level 0; level_image: the
// level asked for): tight rows (of blocks for a block-compressed format),
// slices in order.
struct CpuImage {
    std::shared_ptr<const std::vector<uint8_t>> bytes;
    // The level's width and height in texels, and its depth (a volume's) or
    // slices.
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t depth = 0;
    // The bytes of one row (of blocks) in `bytes`, and the rows of a slice.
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

// A mip texture's content but its first level: the hash of its mip file's
// path (the file record's +36) and the texinfo's index in that file.
struct Content {
    uint32_t path;
    uint32_t index;
};

}  // namespace layer

// The table of the build and where the image is.
struct At {
    const vicious_game_mips_mips* m = nullptr;
    size_t base = 0;

    size_t f(size_t rva) const { return base + rva; }
    size_t g(size_t rva) const { return base + rva; }

    // The title's calls. Every argument goes as a full register or stack slot.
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

    void pool_release(uint64_t bytes) const;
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
std::atomic<bool> AT_SET{false};

const At& at() {
    if (!AT_SET.load(std::memory_order_acquire)) std::abort();  // set before the replacements are placed
    return AT;
}

// The job entry's texinfo bits.
constexpr uint64_t TEXINFO = 0x1FFF'FFFF'FFFF'FFF8;

// A value of `T` at `at` (title memory, any alignment).
template <typename T>
T get(size_t at) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(at), sizeof(T));
    return v;
}

template <typename T>
void put(size_t at, T value) {
    std::memcpy(reinterpret_cast<void*>(at), &value, sizeof(T));
}

// A block handed to title code by address, as the title's own stack
// blocks: 16-byte aligned, zeroed.
template <size_t N>
struct alignas(16) Block {
    // Rounded up to the alignment: the tail is zeroed bytes of the block.
    uint8_t b[(N + 15) / 16 * 16] = {};

    size_t at() const { return reinterpret_cast<size_t>(b); }
    // The address for title code that writes the block.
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
    // 16 bytes from title memory at `from`.
    void copy16(size_t offset, size_t from) { std::memcpy(b + offset, reinterpret_cast<const void*>(from), 16); }
};

// A class table entry (56 bytes).
struct Class {
    size_t a;

    uint16_t word(size_t offset) const { return get<uint16_t>(a + offset); }
    uint32_t key() const { return get<uint32_t>(a); }
    uint32_t d1() const { return get<uint32_t>(a + 4); }
    uint32_t n() const { return (d1() >> 24) & 7; }
    // Description flag 0x8000000: the view of a whole swap moves at the
    // release, not at the swap-in.
    bool late_view() const { return (d1() & 0x800'0000) != 0; }
    // `E`: the class's level entries.
    uint32_t entries() const { return (d1() & 7) + (key() >= 0x1000'0000 ? 1u : 0u); }
    // The entry where a count of `k` levels starts.
    uint32_t first(uint32_t k) const { return entries() - k; }
    // The level entry's offset and pages in the full layout (4 KiB units).
    uint16_t offset(uint32_t entry) const { return word(24 + 2 * size_t(entry)); }
    uint16_t pages(uint32_t entry) const { return word(32 + 2 * size_t(entry)); }
    uint16_t slices() const { return word(40); }
    uint16_t stride() const { return word(42); }
    // The full texture's bytes (+44) and the in-place base (+48).
    uint32_t size() const { return get<uint32_t>(a + 44); }
    uint16_t base() const { return word(48); }
    size_t desc() const { return a + 8; }
};

// A mip slot (16 bytes): +0 the texture, +8 a dword, +11 the loads pending,
// +12 the levels requested, +14 the levels resident.
struct Slot {
    size_t a;

    uint64_t texture() const { return get<uint64_t>(a); }
    void set_texture(uint64_t texture) const { put(a, texture); }
    uint32_t dword8() const { return get<uint32_t>(a + 8); }
    // The title's byte, which it changes with locked instructions.
    std::atomic_ref<uint8_t> pending() const { return std::atomic_ref<uint8_t>(*reinterpret_cast<uint8_t*>(a + 11)); }
    uint8_t requested() const { return get<uint8_t>(a + 12); }
    void set_requested(uint32_t levels) const { put(a + 12, uint8_t(levels)); }
    uint8_t resident() const { return get<uint8_t>(a + 14); }
    void set_resident(uint32_t levels) const { put(a + 14, uint8_t(levels)); }
    // The first level the view shows: of min(requested, resident) levels, 15
    // (the coarsest only) for none.
    uint32_t shown(Class c) const {
        const uint8_t levels = std::min(requested(), resident());
        return levels != 0 ? c.first(levels) : 15;
    }
};

// A job entry (16 bytes): the levels and the texinfo, then the memory.
struct Entry {
    size_t a;

    uint64_t levels() const { return get<uint64_t>(a); }
    size_t texinfo() const { return size_t(levels() & TEXINFO); }
    uint32_t cur() const { return uint32_t(levels() & 7); }
    uint32_t wanted() const { return uint32_t(levels() >> 61); }
    uint64_t memory() const { return get<uint64_t>(a + 8); }
    void set_memory(uint64_t memory) const { put(a + 8, memory); }
};

// A texture's memory field.
uint64_t memory(uint64_t texture) { return get<uint64_t>(size_t(texture) + 0x18); }
void set_memory(uint64_t texture, uint64_t value) { put(size_t(texture) + 0x18, value); }

void At::pool_release(uint64_t bytes) const {
    // `xmem_stream_pool_release(bytes)`.
    call1(m->calls.pool_release, bytes);
}

uint32_t At::round_size(uint32_t bytes) const {
    // `xmem_mip_round_alloc_size(bytes) -> bytes`.
    return uint32_t(call1(m->calls.round_size, bytes));
}

uint64_t At::name_hash(size_t texinfo) const {
    // `tex_mip_texinfo_name_hash(texinfo)`.
    return call1(m->calls.name_hash, texinfo);
}

// `xmem_stream_read_to_address_q` of level entry `entry` (from `extra` bytes
// into it) of the texinfo's file into `destination`.
void At::read(size_t texinfo, uint32_t entry, uint32_t extra, uint8_t* destination, uint32_t size) const {
    const auto& c = m->calls;
    // `tex_mip_file_offset_q(texinfo, entry)`, `tex_mip_file_object_q(file
    // index)` (byte +4), then the read of (file, offset, destination,
    // destination offset, size).
    const uint64_t offset = call2(c.file_offset, texinfo, entry) + extra;
    const uint64_t file = call1(c.file_object, get<uint8_t>(texinfo + 4));
    using Read = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    reinterpret_cast<Read>(f(c.read))(file, offset, reinterpret_cast<uint64_t>(destination), 0, size);
}

// At::read of level entry `entry` (from `extra` bytes into it) into
// `handle`'s open change at `offset` of its range, `size` bytes; when `wants`
// is false (the layer answered the change from a texture on the card,
// vicious_gpu_mips_wants_reads) no read is made, and that is counted.
void At::read_for(uint64_t handle, bool wants, size_t texinfo, uint32_t entry, uint32_t extra, uint32_t offset,
                  uint32_t size) const {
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
    return uint16_t(get<uint16_t>(texture + 0x12) - 1) < get<uint16_t>(g(m->globals.tracked));
}

Class class_of(const At& t, size_t texinfo) {
    const uint32_t key = get<uint32_t>(texinfo);
    return Class{t.g(t.m->globals.classes) + 56 * (size_t(key) & 0xFFF)};
}

// What names the texinfo's content but its first level: the hash of its
// file's path (the file record's +36) and its index in the file's texinfos,
// as `tex_mip_texinfo_name_hash` 0x1450E2130 computes it. None with no
// record, or a texinfo before the record's texinfos.
std::optional<layer::Content> At::content(size_t texinfo) const {
    const size_t file = get<size_t>(g(m->globals.files) + 8 * size_t(get<uint8_t>(texinfo + 4)));
    if (file == 0) return std::nullopt;
    const size_t first = get<size_t>(file);
    if (texinfo < first) return std::nullopt;
    const size_t index = (texinfo - first) & 0x7'FFFF'FFF8;
    return layer::Content{get<uint32_t>(file + 36), uint32_t(index / 8)};
}

Slot slot_of(const At& t, size_t texinfo) {
    // The title's slot array (a pointer to it) and texinfo.
    return Slot{get<size_t>(t.g(t.m->globals.slots)) + 16 * size_t(get<uint16_t>(texinfo + 6))};
}

// `tex_create_thunk(owner, desc, cpu 1, mapping 2, placement, bind 8, gpu 0,
// clear, packed 0, existing 0)`, placed at `address` with a view of
// `view_size` bytes, as both mip sites build it.
uint64_t create_texture(const At& t, uint64_t owner, Class c, uint64_t address, uint64_t view_size) {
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

// What a premise of these replacements that turns out wrong looks like;
// each said once (a release build prints them).
enum class Warn : size_t {
    // A value the title gives back, or asks about, as a handle is not one.
    NotHandle,
    // A small handle given back with no size counted for it, or at another
    // size than it was counted at.
    SmallCount,
    // `tex_get_gpu_address` asked of a texture whose memory is a mip handle.
    AddressOfHandle,
    // A view at a handle through the alias-format path.
    ViewOfHandle,
    // The CPU reader's texture: none, its memory no handle, or a handle not
    // handed out for a CPU reader.
    Reader,
    // The reader's plain image does not fit the item.
    ReaderImage,
    // A loaded texture placed with no memory, or with a handle already in
    // its memory field: no handle is handed out for it.
    LoadedMemory,
    // A level's plain image from the layer does not have the measures of the
    // layout it is laid out by.
    LoadedImage,
    // A readback item of a loaded texture with a GPU copy destination
    // (+0x50): the title recorded a copy from the handle.
    LoadedCopy,
    // A CPU sampler view's layout from the title (`g_tex_cpu_view_layouts_q`)
    // missing, or for other measures than its texture's level.
    ViewLayout,
    // The colour ramp's texture is no loaded handle's, or has no plain image
    // (a resource object).
    RampTexture,
};

std::atomic<bool> WARNED[11] = {};

template <typename F>
void warn(Warn kind, F what) {
    if (!WARNED[size_t(kind)].exchange(true, std::memory_order_relaxed))
        hle::log(Level::Warn, TARGET, "mips: " + what());
}

// A branch of the title's function that is not transcribed (each named
// where it stands): one its callers cannot reach, or one where the title
// itself stops at a breakpoint. Said, then the process stops.
[[noreturn]] void unreached(uint64_t address, std::string_view what) {
    hle::log(Level::Error, TARGET,
             "mips: the title's branch at " + hex(address) + " was reached (" + std::string(what) +
                 "), which is not transcribed; stopping");
    std::abort();
}

// The size each small whole handle was counted at.
std::mutex SMALL_LOCK;
std::unordered_map<uint64_t, uint32_t>& SMALL = *new std::unordered_map<uint64_t, uint32_t>();

// The handles handed out for the title's CPU reader.
std::mutex CPU_READ_LOCK;
std::unordered_set<uint64_t>& CPU_READ = *new std::unordered_set<uint64_t>();

// The title's test at a release: a rounded size that is not a multiple of
// 64 KiB is a small range (`(u16)size != 0`).
bool small(uint32_t size) { return uint16_t(size) != 0; }

// A handle for the class's texture at `texinfo`: `kind`, from level entry
// `first`, of `size` bytes asked; `hash` the texinfo's name hash.
uint64_t hand_out(const At& t, uint32_t kind, size_t texinfo, Class c, uint32_t first, uint32_t size, uint64_t hash) {
    Block<56> desc;
    d3d_desc(t, desc, c.desc(), 8);
    const bool cpu_read = hash == t.m->globals.readback_hash;
    // The title's view of a cube in a whole range names level 0 of the
    // description shifted to the range's first level
    // (`desc_rewrite_texture_srv_mip_range` 0x144ECC67F, 0x144ECC6C6): the
    // range's bytes are that image. The description's array size (+4), kind
    // (+6, 2 a cube), levels (+0xA) and flags (+0xC, +0xD), as the view
    // writer reads them from the texture's copy.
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
    // The texinfo's mip slot, for the kept store's order (VICIOUS_KEPT_ORDER).
    range.slot_entries = c.entries();
    range.slot_index = get<uint16_t>(texinfo + 6);
    range.cpu_read = cpu_read ? 1 : 0;
    range.shifted = shifted ? 1 : 0;
    range.has_content = content ? 1 : 0;
    range.has_slot = 1;
    const uint64_t handle = vicious_gpu_mips_hand_out(&range);
    if (cpu_read) {
        std::lock_guard g(CPU_READ_LOCK);
        CPU_READ.insert(handle);
    }
    return handle;
}

// A whole handle of `size` (rounded) bytes, counted: a small one at its size
// into `counter`.
uint64_t hand_out_whole(const At& t, size_t texinfo, Class c, uint32_t first, uint32_t size, uint64_t hash,
                        int32_t& counter) {
    const uint64_t handle = hand_out(t, VICIOUS_GPU_MIPS_WHOLE, texinfo, c, first, size, hash);
    if (small(size)) {
        {
            std::lock_guard g(SMALL_LOCK);
            SMALL.insert_or_assign(handle, size);
        }
        counter = int32_t(uint32_t(counter) + size);
    }
    return handle;
}

// Releases `handle`, a whole range the title gives back at `size` (rounded)
// bytes: the bytes it was counted at if it is small, none if not.
std::optional<uint32_t> release_whole(uint64_t handle, uint32_t size) {
    if (!layer::is_handle(handle)) {
        warn(Warn::NotHandle, [&] { return "a whole range given back is no handle (" + hex(handle) + ")"; });
        return std::nullopt;
    }
    std::optional<uint32_t> counted;
    {
        std::lock_guard g(SMALL_LOCK);
        if (auto e = SMALL.find(handle); e != SMALL.end()) {
            counted = e->second;
            SMALL.erase(e);
        }
    }
    {
        std::lock_guard g(CPU_READ_LOCK);
        CPU_READ.erase(handle);
    }
    vicious_gpu_mips_release(handle);
    if (counted) {
        if (*counted != size) {
            const uint32_t bytes = *counted;
            warn(Warn::SmallCount, [&] {
                return "a small handle given back at " + hex(size) + " bytes was counted at " + hex(bytes);
            });
        }
        return counted;
    }
    if (small(size)) {
        warn(Warn::SmallCount, [&] { return "a small handle given back at " + hex(size) + " bytes was not counted"; });
        return size;
    }
    return std::nullopt;
}

// Releases an in-place handle.
void release_in_place(uint64_t handle) {
    if (!layer::is_handle(handle)) {
        warn(Warn::NotHandle, [&] { return "an in-place range given back is no handle (" + hex(handle) + ")"; });
        return;
    }
    {
        std::lock_guard g(CPU_READ_LOCK);
        CPU_READ.erase(handle);
    }
    vicious_gpu_mips_release(handle);
}

// The in-place handle `handle` holds the levels from entry `first` on.
void set_levels(uint64_t handle, uint32_t first) {
    if (layer::is_handle(handle))
        vicious_gpu_mips_set_levels(handle, first);
    else
        warn(Warn::NotHandle, [&] { return "an in-place texture's memory is no handle (" + hex(handle) + ")"; });
}

void drop_levels(const At& t, size_t texinfo, Entry entry, int32_t& counter);
void commit_levels(const At& t, size_t texinfo, Entry entry);
uint64_t fresh_range(const At& t, size_t texinfo, uint32_t first, uint32_t size, uint32_t view, int32_t& counter);

// In place of `tex_mip_residency_update_q(job) -> issued seq` 0x140122CE0,
// with `tex_mip_drop_levels_q`, `tex_mip_commit_levels_q` and
// `tex_mip_create_texture_fresh_range_q`, which only it calls: the job's
// drops, then its loads, then the count and the job moved to the reading
// list, stamped with the reader's issued sequence.
uint64_t residency_update(uint64_t job_arg) {
    const At& t = at();
    const size_t job = size_t(job_arg);
    int32_t counter = 0;
    // The title's job, its ring and entries, its lists; under the title's
    // lock.
    {
        const uint32_t read_at = get<uint32_t>(job + 0x68);
        const uint32_t write_at = get<uint32_t>(job + 0x6C);
        if (write_at != read_at) {
            const size_t ring = get<size_t>(job + 0x60);
            const uint32_t capacity = get<uint32_t>(ring + 0x10);
            const size_t entries = get<size_t>(ring);
            uint32_t i = read_at;
            for (;;) {
                const Entry entry{entries + 16 * size_t(i)};
                const uint64_t levels = entry.levels();
                // 0x140122D5C: drops (cur > w) to none, or of an in-place set.
                if (uint8_t(levels & 7) > uint8_t(levels >> 61)) {
                    const size_t texinfo = entry.texinfo();
                    if (levels < (1ull << 61) || uint64_t(class_of(t, texinfo).n()) < (levels >> 61))
                        drop_levels(t, texinfo, entry, counter);
                }
                i += 1;
                if (i == capacity) i = 0;
                if (write_at == i) break;
            }
        }
    }
    const int32_t out = get<int32_t>(job + 0x7C);
    if (out < 0) {
        // 0x140122DBB
        t.pool_release(uint64_t(int64_t(int32_t(uint32_t(out) * uint32_t(-65536)))));
    }
    uint32_t i = get<uint32_t>(job + 0x68);
    const uint32_t write_at = get<uint32_t>(job + 0x6C);
    if (write_at != i) {
        const size_t ring = get<size_t>(job + 0x60);
        const uint32_t capacity = get<uint32_t>(ring + 0x10);
        const size_t entries = get<size_t>(ring);
        for (;;) {
            const Entry entry{entries + 16 * size_t(i)};
            const size_t texinfo = entry.texinfo();
            const Class c = class_of(t, texinfo);
            const uint32_t cur = entry.cur(), w = entry.wanted(), n = c.n();
            if (cur >= w) {
                // 0x140122E98: a drop to a coarser whole set (or the same):
                // one read of the set into a new whole range.
                if (w >= 1 && n >= w) {
                    const uint32_t first = c.first(w);
                    const uint32_t bytes = uint32_t(c.pages(first)) << 12;
                    const uint32_t size = t.round_size(bytes);
                    const uint64_t handle = hand_out_whole(t, texinfo, c, first, size, t.name_hash(texinfo), counter);
                    entry.set_memory(handle);
                    // 0x140122F1B (none for a set the layer has on the card)
                    t.read_for(handle, vicious_gpu_mips_wants_reads(handle) != 0, texinfo, first, 0, 0, bytes);
                    vicious_gpu_mips_issued(handle);
                    slot_of(t, texinfo).set_requested(entry.wanted());
                }
            } else {
                if (cur == 0) {
                    uint64_t texture = 0;
                    if (n >= w) {
                        // 0x140123043: the first residency, whole.
                        const uint32_t size = t.round_size(uint32_t(c.pages(c.first(w))) << 12);
                        texture = fresh_range(t, texinfo, c.first(w), size, c.size(), counter);
                    } else {
                        // 0x140122F52: the first residency, in place. The
                        // title placed the texture at its range plus
                        // class+48; nothing is added to a handle.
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
                    // 0x140123015: whole -> whole.
                    const uint32_t size = t.round_size(uint32_t(c.pages(c.first(w))) << 12);
                    const uint64_t handle =
                        hand_out_whole(t, texinfo, c, c.first(w), size, t.name_hash(texinfo), counter);
                    entry.set_memory(handle);
                } else if (n >= cur) {
                    // 0x140122E62: whole -> in place.
                    const uint64_t hash = t.name_hash(texinfo);
                    const uint64_t handle =
                        hand_out(t, VICIOUS_GPU_MIPS_IN_PLACE, texinfo, c, c.first(w), c.size(), hash);
                    entry.set_memory(handle);
                }
                // 0x14012306D (in place -> in place: the memory as it is).
                commit_levels(t, entry.texinfo(), entry);
            }
            i += 1;
            if (i == capacity) i = 0;
            if (write_at == i) break;
        }
    }
    // 0x14012308B
    const int32_t pages_in = get<int32_t>(job + 0x78);
    t.pool_release(uint64_t(int64_t(int32_t(uint32_t(pages_in) << 16)) - int64_t(counter)));
    put<uint64_t>(job + 0x58, UINT64_MAX);
    const size_t pending = t.g(t.m->globals.jobs_pending);
    put<size_t>(pending, get<size_t>(get<size_t>(pending)));
    put<size_t>(job, 0);
    const size_t reading = t.g(t.m->globals.jobs_reading);
    const size_t tail = t.g(t.m->globals.jobs_reading_tail);
    const size_t last = get<size_t>(reading) != 0 ? get<size_t>(tail) : reading;
    put<size_t>(last, job);
    put<size_t>(tail, job);
    const uint64_t seq = t.call0(t.m->calls.issued_seq);
    put<uint64_t>(job + 0x58, seq);
    return seq;
}

// `tex_mip_create_texture_fresh_range_q(texinfo, size, view size,
// &counter)` 0x145204D60: a whole handle of `size` bytes holding the levels
// from entry `first` (the residency update's wanted count; the title's
// function had no use for it), and the texture placed at it with a view of
// `view` bytes (`size` when 0). The title's allocation could fail and give no
// texture; a handle is never 0.
uint64_t fresh_range(const At& t, size_t texinfo, uint32_t first, uint32_t size, uint32_t view, int32_t& counter) {
    const Class c = class_of(t, texinfo);
    const uint64_t hash = t.name_hash(texinfo);
    const uint64_t handle = hand_out_whole(t, texinfo, c, first, size, hash, counter);
    const uint32_t v = view != 0 ? view : size;
    // 0x145204E12
    return create_texture(t, hash, c, handle, v);
}

// The slot takes the job's new texture (the residency update's, at
// `memory`): its storage moves into the slot's texture if it has one, else
// it becomes the slot's texture.
void slot_takes(const At& t, Slot slot, uint64_t memory) {
    if (slot.texture() != 0) {
        t.take_storage(slot.texture(), memory);
    } else {
        slot.set_texture(memory);
        slot.set_resident(0);
    }
}

// `tex_mip_commit_levels_q(texinfo, entry)` 0x1443C4850: the reads of the
// job's new levels. A whole set: one read of it into the whole handle. In
// place: per new level entry (one read of them all for a single slice). The
// title's mapping of the new levels' pages (pager op 2, per slice) is the
// handle's level set: set at its hand-out, or here for a growth of the slot
// texture's handle. Every read asked, the change is issued. A change the
// layer answered from a texture on the card (vicious_gpu_mips_wants_reads)
// makes none of the reads; the rest is as the title's (the job's stamp,
// lists and the pool's count are the residency update's, unchanged).
void commit_levels(const At& t, size_t texinfo, Entry entry) {
    const Slot slot = slot_of(t, texinfo);
    const uint32_t cur = entry.cur(), w = entry.wanted();
    if (cur == 0 && w == 0) {
        // 0x1443C48CF
        slot.set_texture(entry.memory());
        slot.set_resident(0);
        return;
    }
    const Class c = class_of(t, texinfo);
    const uint32_t n = c.n();
    if (n >= w) {
        // 0x1443C48DF: the whole set into the whole handle.
        const uint64_t mem = entry.memory();
        uint64_t handle = 0;
        if (mem == 0) {
            // 0x1443C490B
            handle = memory(slot.texture());
        } else if (cur != 0) {
            handle = mem;
        } else {
            // The first residency: the handle is the new texture's memory.
            handle = memory(mem);
            slot_takes(t, slot, mem);
        }
        const uint32_t first = c.first(entry.wanted());
        const uint32_t bytes = uint32_t(c.pages(first)) << 12;
        // 0x1443C4BD8
        t.read_for(handle, vicious_gpu_mips_wants_reads(handle) != 0, texinfo, first, 0, 0, bytes);
        vicious_gpu_mips_issued(handle);
        return;
    }
    uint64_t handle = 0;
    uint32_t held = 0;
    if (cur == 0) {
        // 0x1443C48F5: the first residency, in place.
        slot_takes(t, slot, entry.memory());
        handle = memory(slot.texture());
        held = 0;
    } else if (n < cur) {
        // 0x1443C4945: in place -> in place, the slot texture's handle grows.
        handle = memory(slot.texture());
        set_levels(handle, c.first(w));
        held = cur;
    } else {
        // 0x1443C48C1: whole -> in place, every level into the new handle.
        handle = entry.memory();
        held = 0;
    }
    // The layer may have the new level set on the card: then no read.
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
            // 0x1443C4A7F: the new levels in one read.
            t.read_for(handle, wants, texinfo, next, 0, to, bytes);
            vicious_gpu_mips_issued(handle);
            return;
        }
    }
    if (uint8_t(held) < uint8_t(w)) {
        uint32_t k = held;
        for (;;) {
            k += 1;
            const uint32_t entry_at = c.first(k);
            // `tex_mip_class_level_bytes(its first dword, level entry)`.
            const uint32_t level = uint32_t(t.call2(t.m->calls.level_bytes, get<uint32_t>(texinfo), entry_at));
            if (slices != 0) {
                const uint32_t part = level & 0xFFF'0000;
                uint32_t from = 0;
                for (uint32_t slice = 0; slice < uint32_t(slices); slice++) {
                    const uint32_t to = (uint32_t(c.offset(entry_at)) + slice * uint32_t(c.stride())) << 12;
                    // 0x1443C4B41
                    t.read_for(handle, wants, texinfo, entry_at, from, to, part);
                    from += part;
                }
            }
            if (k == w) break;
        }
    }
    vicious_gpu_mips_issued(handle);
}

// `tex_mip_free_texture_va_q(texture)` 0x14041DB90: an in-place texture's
// handle released and its memory field cleared (the title gave the range's
// address space back), with no count.
void free_texture_va(uint64_t texture) {
    const uint64_t handle = memory(texture);
    if (handle != 0) {
        release_in_place(handle);
        set_memory(texture, 0);
    }
}

// `tex_mip_drop_levels_q(texinfo, entry, &counter)` 0x1443C4D90: a drop to
// no level gives the slot texture's handle back and releases or empties the
// texture; a drop in place shrinks the handle's level set (the title
// unmapped the dropped levels' pages, pager op 5 per slice).
void drop_levels(const At& t, size_t texinfo, Entry entry, int32_t& counter) {
    const Slot slot = slot_of(t, texinfo);
    const uint32_t cur = entry.cur(), w = entry.wanted();
    if (cur == 0 && w == 0) {
        // 0x1443C4F03
        if (slot.dword8() == 0 && slot.texture() != 0) {
            t.release_ref(slot.texture());
            slot.set_texture(0);
            slot.set_resident(0);
        }
        return;
    }
    const Class c = class_of(t, texinfo);
    const uint32_t n = c.n();
    bool keep = false;
    if (n >= cur) {
        // 0x1443C4F1E: a whole set dropped. The residency update calls the
        // drop only for w == 0 or n < w, so with n >= cur > w, w is 0.
        if (w != 0) unreached(0x1'443C'4F4E, "a whole set dropped to some levels");
        const uint32_t size = t.round_size(uint32_t(c.pages(c.first(cur))) << 12);
        // 0x1443C4F49: `tex_mip_free_fresh_range_q`.
        const uint64_t texture = slot.texture();
        if (const std::optional<uint32_t> bytes = release_whole(memory(texture), size))
            counter = int32_t(uint32_t(counter) - *bytes);
        set_memory(texture, 0);
        keep = entry.memory() != 0 || slot.dword8() != 0;
    } else if (w == 0) {
        // 0x1443C4EC9: in place, to none.
        const uint32_t dword8 = slot.dword8();
        const uint64_t mem = entry.memory();
        free_texture_va(slot.texture());
        keep = mem != 0 || dword8 != 0;
    } else {
        // 0x1443C4F6D: in place, to fewer.
        const uint64_t handle = memory(slot.texture());
        set_levels(handle, c.first(w));
        vicious_gpu_mips_issued(handle);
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

// In place of `tex_mip_release_levels_q(texinfo, entry)` 0x140121C70: a job
// whose memory changed gives the old memory back (entry +8) after its
// swap-in; the slot's counters and view as the title's.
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
        // 0x140121D40: the old whole range.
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
        // 0x140121EE7: `xmem_mip_free_gpu_only`; 0x140121F02 the count.
        std::optional<uint32_t> bytes = release_whole(entry.memory(), size);
        if (!bytes && !small(size)) bytes = size;
        if (bytes && *bytes != 0) t.pool_release(*bytes);
    } else if (n >= w) {
        // 0x140121CD4: the old in-place memory (in place -> whole).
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
        // 0x140121E56, 0x140121E62: the unmap and the address space's free.
        release_in_place(entry.memory());
        // 0x140121E73
        t.pool_release(bytes);
    }
    return 0;
}

// In place of `tex_mip_release_ready_q(class key, levels, old memory)`
// 0x144FD2620: whether the old memory of a releasing job has no read still
// to land (the title asked whether its pages were I/O-pinned).
uint64_t release_ready(uint64_t key, uint64_t levels, uint64_t old) {
    const At& t = at();
    const uint32_t cur = uint32_t(levels & 7);
    if (cur == 0) return 1;
    const Class c{t.g(t.m->globals.classes) + 56 * (size_t(key) & 0xFFF)};
    const uint32_t n = c.n();
    if (n < cur && uint64_t(n) < (levels >> 61)) return 1;
    // 0x144FD2697
    if (!layer::is_handle(old)) {
        warn(Warn::NotHandle, [&] { return "a releasing job's old memory is no handle (" + hex(old) + ")"; });
        return 1;
    }
    return vicious_gpu_mips_reads_pending(old) == 0 ? 1 : 0;
}

// In place of `tex_mip_drop_ready_q(texinfo, levels)` 0x144FD26E0: whether
// the slot texture's handle has no read still to land (the title asked
// whether the dropped levels' pages were I/O-pinned).
uint64_t drop_ready(uint64_t texinfo_arg, uint64_t levels) {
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

// The body of `tex_mip_swap_in_levels`.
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
        // The title's texture: the word +0xC and the dword +8.
        const size_t a = size_t(texture);
        put<uint16_t>(a + 0xC, uint16_t((get<uint16_t>(a + 0xC) & 0xF000) | 0x400));
        put<uint32_t>(a + 8, pitch);
        entry.set_memory(old);
        slot.pending().fetch_add(1, std::memory_order_seq_cst);
    } else {
        // 0x1443C4C52: the first residency, or in place -> in place.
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

// In place of `tex_mip_swap_in_levels(texinfo, entry)` 0x1443C4BF0: the
// slot texture takes the job's levels. A whole set or a switch to a whole
// set: the texture's memory becomes the job's handle and the job keeps the
// old one for its release (the title rounded an old in-place address down to
// 64 KiB; a handle is kept as it is). The view as the title's.
uint64_t swap_in(uint64_t texinfo_arg, uint64_t entry_arg) {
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

// In place of `tex_mip_slot_free_memory_q(texinfo, &slot.texture) ->
// texture` 0x14516B5D0, with `tex_mip_free_fresh_range_q`: the slot
// texture's handle released and the count given back (a small range at its
// size), the slot returned to the free list.
uint64_t slot_free_memory(uint64_t texinfo_arg, uint64_t at_texture) {
    const At& t = at();
    const size_t texinfo = size_t(texinfo_arg);
    // The title's slot field.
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
            // 0x14516B682: `tex_mip_free_fresh_range_q`, of the slot's texture.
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

// A texture's address: its resource object's GPU address (vt+0x58), or its
// memory field; a handle as it is. The title converted an address in its CPU
// window to the GPU window; the two are published at one base.
uint64_t texture_address(size_t texture) {
    const size_t resource = get<size_t>(texture + 0x20);
    if (resource != 0) {
        using Address = uint64_t (*)(size_t);
        return reinterpret_cast<Address>(get<size_t>(get<size_t>(resource) + 0x58))(resource);
    }
    return get<uint64_t>(texture + 0x18);
}

// In place of `tex_get_gpu_address(texture) -> address` 0x144ECC8F0. Its
// callers left are not mip textures' (the copies, `tex_release`,
// `tex_take_storage_or_release_deferred_q` with a resource object, the
// aliased targets): a mip handle here is said. A loaded handle is asked for
// by the title's promotion of a dictionary texture
// (`tex_ensure_d3d_resource_at_address`, which makes a resource object at
// it) and is given as it is.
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

// The placed view of `texture` into `slot`: device method 0x230 through
// `desc_create_placed_srv`, or, for a texture whose address
// (texture_address: its resource object's, else its memory field) is a
// handle, with a resource object or without one, the layer's view of the
// handle, then the title's publication of the slot's record. No view call
// carries a handle to the device.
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

// The view description's 16 dwords of device method 0x230 for `srv`, at the
// texture's address: `sub_144ECC890`, then the address (dwords 10/11) and
// dword 15 (-4 for description flag 0x40 of byte +0x45, else 3).
Block<64> view_words(const At& t, size_t texture, const Block<40>& srv) {
    Block<64> view;
    // `sub_144ECC890(out, srv)`; the blocks live through the call.
    t.call2(t.m->calls.view_desc, view.at_mut(), srv.at());
    view.u64(0x28, texture_address(texture));
    const uint8_t flags = get<uint8_t>(texture + 0x45);
    view.u32(0x3C, (flags & 0x40) != 0 ? 0xFFFF'FFFC : 3);
    return view;
}

// In place of `desc_write_texture_srv(view, texture, params) -> bool`
// 0x14501F530: the title's choice of view kind, format and range; the placed
// view at a handle is the layer's.
uint64_t write_view(uint64_t view_arg, uint64_t texture, uint64_t params) {
    const At& t = at();
    const size_t view = size_t(view_arg), tex = size_t(texture), p = size_t(params);
    uint64_t slot = 0;
    // `desc_view_pool_alloc_thunk(&slot)`; the title's view.
    t.call1(t.m->calls.view_alloc, reinterpret_cast<uint64_t>(&slot));
    put<uint64_t>(view + 0x18, slot);
    // The title's texture and view parameters, alive for the call.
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
    // 0x14501F5AD: the format's plane by params+0x18.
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
    // 0x14501F5F5: the view kind, by params+0x19 or by the texture.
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
            // The parameters' 16 bytes from +4.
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
    // 0x14501F664: the alias format's view.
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
        // 0x14501F7FC: the resource object's own description (vt+0x50), the
        // alias format, the render-target and unordered-access flags
        // cleared. The texture's resource object, which the title's path
        // takes as there.
        const size_t object = get<size_t>(tex + 0x20);
        if (layer::is_handle(get<uint64_t>(tex + 0x18)))
            warn(Warn::ViewOfHandle,
                 [&] { return "an alias-format view of texture " + hex(tex) + ", whose memory is a handle"; });
        using Describe = uint64_t (*)(size_t, size_t);
        reinterpret_cast<Describe>(get<size_t>(get<size_t>(object) + 0x50))(object, resource.at_mut());
        resource.u32(0x20, alias);
        resource.b[0x30] &= 0xFA;
    } else {
        // The title's texture: its bind flags (+0xE).
        d3d_desc(t, resource, tex + 0x38, get<uint16_t>(tex + 0xE));
    }
    // 0x14501F6FE
    placed_view(t, tex, resource, words, slot);
    return 1;
}

// In place of `desc_rewrite_texture_srv_mip_range(view, first level, mode)`
// 0x144ECC510: the view of the texture's levels from `first` on (15: its
// coarsest only). For a texture whose memory is a handle the cube view keeps
// the full description and names its first level, as every other kind, where
// the title shifted the description to start at the level (a range laid out
// coarsest first, cut at its address).
uint64_t rewrite_view(uint64_t view_arg, uint64_t first_arg, uint64_t mode_arg) {
    const At& t = at();
    const size_t view = size_t(view_arg);
    // The title's view and its texture.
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
        // 0x144ECC7D5: the texture's resource object; the block lives
        // through it.
        return t.call3(t.m->calls.create_srv, get<uint64_t>(tex + 0x20), srv.at(), slot);
    }
    if (shifted) {
        // 0x144ECC6C6: the view from level 0 of a description that starts at
        // `first`.
        srv.u32(0x10, 0);
    }
    const Block<64> words = view_words(t, tex, srv);
    Block<56> resource;
    // The title's texture: its bind flags (+0xE).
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

// Calls of the reader that found no plain image of its texture yet.
std::atomic<uint64_t> NO_IMAGE{0};

// The calling thread's TLS array (the TEB's pointer).
size_t tls_array() { return size_t(__readgsqword(0x58)); }

// The calling thread's block of the title's static TLS: the title's code
// takes it from slot `_tls_index` of the thread's TLS array, which the loader
// may have moved off 0 (vicious_loader_title_tls_index), so code of ours that
// does what a title function does takes the block from that index.
size_t title_tls_block() {
    const uint32_t index = vicious_loader_title_tls_index();
    return get<size_t>(tls_array() + size_t(index == UINT32_MAX ? 0 : index) * 8);
}

// The calling thread's static TLS block exists: as the title tests it (byte
// +8 of the block) before it uses a readback item, and makes it.
void tls_ready(const At& t) {
    // The thread's TLS array and the title's slot in it; the title's
    // `TlsIndex`.
    const size_t block = get<size_t>(tls_array() + 8 * size_t(get<uint32_t>(t.g(t.m->globals.tls_index))));
    if (get<uint8_t>(block + 8) == 0) t.call0(t.m->calls.tls_init);
}

// The reader's item freed (its copy destination +0x50, then the item) and the
// done flag set: 0x140123876.
void finish_readback(const At& t, size_t item) {
    const auto& g = t.m->globals;
    tls_ready(t);
    t.call1(t.m->calls.item_free_dest, item);
    t.call1(t.m->calls.item_free, item);
    put<uint64_t>(t.g(g.readback_item), 0);
    put<uint8_t>(t.g(g.readback_done), 1);
}

// In place of `tex_hashed_texture_readback_once_q()` 0x140123730: the one mip
// texture the title's CPU reads, read once into the title's table of 16-byte
// texels. The title copied the texture's memory to the readback item's
// buffer on the card and read it three frames later; the layer keeps a plain
// image of the texture's finest level when it detiles it, and the item is
// pointed at that image in its plain-image mode (+0x4A), which the title's
// own texel reader (`tex_readback_item_texel_address_q`) reads in rows. While
// the layer has no image the reader returns and the title calls it again
// (counted).
uint64_t readback_once() {
    const At& t = at();
    const auto& g = t.m->globals;
    // The title's globals, dictionary, texture and readback item; the table
    // of texels is the title's (16 bytes each).
    if (get<uint8_t>(t.g(g.readback_done)) != 0) return 0;
    const uint64_t dictionary = get<uint32_t>(t.g(g.readback_dict));
    // 0x14012389D
    if (uint8_t(t.call1(t.m->calls.dict_ready, dictionary)) == 0) return 0;
    const uint64_t texture = t.call2(t.m->calls.texture_by_hash, dictionary, g.readback_hash);
    put<uint64_t>(t.g(g.readback_texture), texture);
    if (texture == 0) {
        // (Not there before its first residency: the title asks again.)
        return 0;
    }
    const uint64_t handle = memory(texture);
    if (!layer::is_handle(handle)) {
        warn(Warn::Reader, [&] { return "the CPU reader's texture's memory is no handle (" + hex(handle) + ")"; });
        return 0;
    }
    bool known = false;
    {
        std::lock_guard l(CPU_READ_LOCK);
        known = CPU_READ.contains(handle);
    }
    if (!known)
        warn(Warn::Reader,
             [&] { return "the CPU reader's texture's handle " + hex(handle) + " was not handed out for it"; });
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
    put<uint64_t>(t.g(g.readback_item), item);
    if (item == 0) return 0;
    tls_ready(t);
    const uint32_t width = get<uint16_t>(item + 8), height = get<uint16_t>(item + 0xA);
    const uint32_t depth = get<uint8_t>(item + 0xE) == 3 ? std::max<uint32_t>(get<uint16_t>(item + 0xC), 1) : 1;
    const uint8_t format = get<uint8_t>(item + 0xF);
    const bool blocks = uint8_t(format - 70) < 15 || uint8_t(format - 94) < 6 || uint8_t(format - 121) < 4;
    // The image as the item's plain-image mode reads it: rows (of 4x4 blocks
    // for a block-compressed format) at a pitch, slices at a pitch.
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
    // 0x1401237C5: byte +0x121A4 of the context at +0x12A8 of the thread's
    // block of the title's := 1, as the title writes it before its reads.
    put<uint8_t>(get<size_t>(title_tls_block() + 0x12A8) + 0x121A4, 1);
    // 0x1401237E6: every texel through the item's reader (vt+0).
    using Texel = uint64_t (*)(size_t, size_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    const Texel texel = reinterpret_cast<Texel>(get<size_t>(get<size_t>(item)));
    const size_t table = t.g(g.readback_table);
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

// In place of `tex_init_loaded_q(texture, &map) -> texture` 0x140325090: a
// loaded texture's place, the title's lines in the title's order; where the
// title passed the texture's memory to `tex_create_d3d_resource`, a loaded
// handle for the description as it then stands, with the bytes at that
// memory (whole there: a resource's chunks are read before its place). What
// `tex_create_d3d_resource` does with the handle is the title's own; once it
// has returned the layer is told whether the memory field names the handle
// (a handle nothing names is released there by the layer).
uint64_t init_loaded(uint64_t texture, uint64_t map) {
    const At& t = at();
    const auto& c = t.m->calls;
    const size_t tex = size_t(texture);
    // The title's texture, being placed, and its map; the title's functions
    // of these arguments; the blocks live through each call.
    // 0x14032509B: the resource base fixes +0x18, +0x28 and +0x30.
    t.call2(c.place_base, texture, map);
    // 0x1403250AB
    put<size_t>(tex, t.g(t.m->globals.loaded_vtable));
    const uint16_t bind = get<uint16_t>(tex + 0xE);
    // 0x1403250B4
    if (uint8_t(t.call1(c.needs_state_track, bind)) != 0) {
        // 0x1403250D5: slices 1 for a volume, else the array size.
        const uint32_t slices = get<uint8_t>(tex + 0x3E) != 3 ? uint32_t(get<uint16_t>(tex + 0x3C)) : 1;
        // 0x1403250D9
        t.call4(c.alloc_state_track, texture, get<uint8_t>(tex + 0x42), slices, bind);
    }
    // 0x1403250EB: count * stride, the texture's bytes.
    const uint32_t size = (uint32_t(get<uint16_t>(tex + 0xC)) & 0xFFF) * get<uint32_t>(tex + 8);
    const auto plain = [&] { return uint32_t(t.call1(c.plain_size, tex + 0x38)); };
    // 0x1403250F6: the level count cut, one at a time and not below 1, while
    // the bytes are under the description's.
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
    // placement {0, 0, memory, count * stride}, dword +32 and byte +36 0.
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
    // 0x14032515B: the view's kind by dimension.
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
    // 0x1403251B8: the parameters: +0 the texture's word +0x4C, +4 every
    // level and slice (the title's 16 bytes), +0x14 0.
    Block<32> params;
    params.copy16(4, t.g(t.m->globals.view_params_all));
    params.u64(0x14, 0);
    params.u32(0, get<uint16_t>(tex + 0x4C));
    Block<16> packed;
    // 0x1403251CB
    t.call3(c.view_params_clamp, texture, packed.at_mut(), params.at_mut());
    // 0x1403251DA: the view writer, replaced above.
    if (uint8_t(write_view(srv, texture, params.at())) == 0)
        unreached(0x1'4032'5233, "desc_write_texture_srv failed for a loaded texture");
    return texture;
}

// The colour ramp's plain images, by handle, from the first sample of a
// texture to its release (release).
std::shared_mutex RAMP_LOCK;
std::unordered_map<uint64_t, std::vector<uint8_t>>& RAMP_IMAGES =
    *new std::unordered_map<uint64_t, std::vector<uint8_t>>();

// The start of a loaded texture's memory as the title placed it
// (vicious_gpu_mips_memory_start), by handle, for rows_from_memory: from the
// first object that reads the texture to the texture's release (release).
// Shared, so a release leaves a reader its bytes.
std::shared_mutex ROWS_LOCK;
std::unordered_map<uint64_t, std::shared_ptr<const std::vector<uint8_t>>>& ROWS_MEMORY =
    *new std::unordered_map<uint64_t, std::shared_ptr<const std::vector<uint8_t>>>();

// In place of `tex_release(texture)` 0x144FB0460, for every texture: its
// resource object and owned memory given up now, the title's lines; and the
// layer told that the memory field no longer names a loaded handle (+0x18 is
// left as the title leaves it).
uint64_t release(uint64_t texture) {
    const At& t = at();
    const auto& c = t.m->calls;
    const size_t tex = size_t(texture);
    // The title's texture, its attribute list and functions; the parts block
    // lives through the call.
    const uint64_t mem = get<uint64_t>(tex + 0x18);
    // 0x144FB0465
    if ((get<uint8_t>(tex + 0x44) & 0x40) != 0 && mem != 0)
        unreached(0x1'44FB'0508, "tex_release of a texture with description flag 0x40 and memory");
    // 0x144FB0479: the parts {+0 the object, +8 the owned memory's address,
    // +0x10 dword +0x14, +0x14 mem & 3, +0x15 mem & 0x40}.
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
        // 0x144FB04DD: a depth texture. Not owned: its attribute of kind 2
        // decides (0xFF at +0x11, or none: a private reservation).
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
            // 0x144FB04F0, 0x144FB0500: VirtualFree(address, 0, MEM_RELEASE)
            // through the title's import.
            const uint64_t at_cpu = t.call2(c.cpu_address_of, mem, get<uint64_t>(tex + 0x20));
            using Free = int32_t (*)(uint64_t, uint64_t, uint32_t);
            reinterpret_cast<Free>(get<size_t>(t.g(t.m->globals.virtual_free)))(at_cpu, 0, 0x8000);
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

// The texture's loaded handle: its address (texture_address) when that is
// one.
std::optional<uint64_t> loaded_handle(size_t texture) {
    if (texture == 0) return std::nullopt;
    const uint64_t address = texture_address(texture);
    if (vicious_gpu_mips_is_loaded(address) == 0) return std::nullopt;
    return address;
}

// The block formats, as the title tests a format byte (70..84, 94..99,
// 121..124).
bool block_format(uint8_t format) {
    return uint8_t(format - 70) < 15 || uint8_t(format - 94) < 6 || uint8_t(format - 121) < 4;
}

// The plain image of a texture's level, as the title lays one out
// (`tex_cpu_detile_copy_q`): rows of `row` bytes (of blocks for a block
// format) at a pitch of `row`, `rows` of them, `depth` slices at a pitch of
// `slice`.
struct Measures {
    uint32_t row;
    uint32_t slice;
    uint32_t rows;
    uint32_t depth;
};

// Copies `image` into `len` bytes at `to` laid out by `m`; `what` names the
// reader. Measures that differ from the image's are said; what lies in both
// is copied.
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

// A layout object of this module's: 72 bytes in the shape of the title's XG
// layout object (`tex_xg_layout_create_q`, `tex_xg_layout_init_q`; vtable
// `off_1461ECEF0`), its fields what the title's would hold for a plain image
// of the level, and a vtable whose eight entries answer for that plain image.
// No XG texture computer (+8 is 0): the title's readers call the vtable's
// entries, or devirtualise the texel offset only when the slot is the title's
// own function, which this vtable's is not.
struct PlainLayout {
    const LayoutVtable* vtable;
    // +8: the title's XG texture computer; none.
    uint64_t computer;
    // +16: the row pitch of the level's tiled image; here the plain one.
    uint32_t tiled_row;
    // +20 the level, +24 the subresource (level + slice * levels), +28 the
    // slice the texel offset takes in place of the caller's z (0: none).
    uint32_t level;
    uint32_t subresource;
    uint32_t slice_index;
    // +32 the row pitch, +36 the slice pitch, +40 the rows (of blocks), +44
    // the slices, as Measures.
    uint32_t row;
    uint32_t slice;
    uint32_t rows;
    uint32_t depth;
    // +48: the format's bits per element / 8, as the title's.
    uint32_t bytes_per_element;
    uint32_t pad;
    // +56 the tiled image's bytes, +64 a tiled slice's: here the plain
    // image's.
    uint64_t size;
    uint64_t slice_size;
    // The layer's, past the title's 72 bytes: the bytes of an element, of a
    // block for a block format (the readers of a block format pass block
    // coordinates).
    uint32_t element;

    Measures measures() const { return Measures{row, slice, rows, depth}; }
};

static_assert(offsetof(PlainLayout, row) == 32);
static_assert(offsetof(PlainLayout, bytes_per_element) == 48);
static_assert(offsetof(PlainLayout, slice_size) == 64);
static_assert(offsetof(PlainLayout, element) == 72);

// The title's eight layout entries, in its order.
struct LayoutVtable {
    // +0 (object, delete) -> object.
    PlainLayout* (*destroy)(PlainLayout*, uint32_t);
    // +8 -> +48.
    uint32_t (*bytes_per_element)(const PlainLayout*);
    // +16 (object, x, y, z, sample) -> the element's offset.
    uint64_t (*texel_offset)(const PlainLayout*, uint32_t, uint32_t, uint32_t, uint32_t);
    // +24 (object, x, y, z) -> +48 * x + +32 * y + +36 * z.
    uint32_t (*linear_offset)(const PlainLayout*, uint32_t, uint32_t, uint32_t);
    // +32 (object, to the image, from a plain image) -> bool: rows in.
    uint8_t (*tile_copy)(const PlainLayout*, uint8_t*, const uint8_t*);
    // +40 (object, to a plain image, from the image) -> bool: rows out.
    uint8_t (*detile_copy)(const PlainLayout*, uint8_t*, const uint8_t*);
    // +48 -> +64.
    uint64_t (*slice_size)(const PlainLayout*);
    // +56 -> +36 * +44: the plain image's bytes.
    uint32_t (*plain_size)(const PlainLayout*);
};

// The layer's layout objects live for the process: one asked to be destroyed
// is left as it is.
PlainLayout* layout_destroy(PlainLayout* layout, uint32_t) { return layout; }

uint32_t layout_bytes_per_element(const PlainLayout* layout) { return layout->bytes_per_element; }

// The offset of element (x, y, z) in the plain image: blocks for a block
// format, as the views' readers pass them (`tex_cpu_view_bc1_fetch_vfn_q`,
// `tex_cpu_view_bc7_fetch_vfn_q`: x >> 2, y >> 2). z is +28 when that is set,
// as the title's `tex_xg_layout_texel_offset_vfn_q` takes it.
uint64_t layout_texel_offset(const PlainLayout* l, uint32_t x, uint32_t y, uint32_t z, uint32_t) {
    const uint32_t zz = l->slice_index != 0 ? l->slice_index : z;
    return uint64_t(x) * l->element + uint64_t(y) * l->row + uint64_t(zz) * l->slice;
}

uint32_t layout_linear_offset(const PlainLayout* l, uint32_t x, uint32_t y, uint32_t z) {
    return l->bytes_per_element * x + l->row * y + l->slice * z;
}

// Rows in or out: the image and the plain image are laid out alike.
uint8_t layout_copy(const PlainLayout* layout, uint8_t* to, const uint8_t* from) {
    // The title's caller passes images of the plain size.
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

}  // namespace

// A layout object of the layer's for a plain image, from a description block
// of the kind the title's `tex_xg_layout_create_q` takes: +0 the texture's
// `rage_tex_desc` (+0 width, +2 height, +4 depth or array, +6 dimension, +7
// format, +0xA levels), +16 the level, +20 the slice (+24 the bind and +28
// the kind, which a plain image does not need). Its measures are the title's
// for the level's plain image (`tex_xg_layout_init_q`: the title's own row,
// slice, extent and depth functions), so an image laid out by them is what
// the title's detile would have written. The object lives for the process;
// its address is never 0. For a reader that, like
// `tex_colour_ramp_sample_cpu_q`, makes its own layout object and reads a
// plain image of a loaded texture's level (level_image) through it.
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
    layout->slice_index = 0;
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

namespace {

// The plain images given to the views, kept for the process's life (as the
// title keeps the address it put in a view; a fill after the title's
// teardown cleared a view adds one).
std::mutex VIEW_IMAGES_LOCK;
std::vector<std::unique_ptr<uint8_t[]>>& VIEW_IMAGES = *new std::vector<std::unique_ptr<uint8_t[]>>();

// A view's layout object and texels for a loaded texture: the level the
// title's layout names (+20; the title makes them all for level 0), the
// layer's layout of the texture's own description at that level, and the
// level's plain image laid out by it.
std::pair<size_t, uint64_t> loaded_view(size_t texture, uint64_t handle, size_t title_layout, uint64_t function) {
    uint32_t level = 0;
    if (title_layout != 0) {
        level = get<uint32_t>(title_layout + 20);
    } else {
        warn(Warn::ViewLayout,
             [&] { return "the view filled at " + hex(function) + " has no layout of the title's: level 0 is read"; });
    }
    // The description block as `xmem_readback_item_alloc_dest_q` makes one:
    // 14 bytes of the description, the CPU kind, level, slice 0, the bind.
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

// The fill of view `index` (the table's `fills`), the title's lines: once
// (the view's address 0 until then), the texture found as the fill finds it,
// then the layout (+24), the size (+16) and the texels' address (+8, last). A
// texture whose address is a loaded handle gets a plain image of the level
// the title's layout names and a layout object of the layer's for it;
// another (the title's fallback textures) the title's layout and its
// memory's address.
void fill(size_t index) {
    const At& t = at();
    const vicious_game_mips_view_fill& f = t.m->fills[index];
    const size_t view = t.g(f.view);
    const uint64_t function = 0x1'4000'0000 + uint64_t(f.function.rva);
    // The title's view, globals, getters and texture.
    if (get<uint64_t>(view + 8) != 0) return;
    size_t texture = 0, swizzle_of = 0;
    if (f.texture.tag == VICIOUS_GAME_MIPS_VIEW_TEXTURE_GLOBAL) {
        texture = get<size_t>(t.g(f.texture.global));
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
    // The layout's entry: 10 more for swizzle mode 9 (+0x40).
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
    const size_t title_layout = get<size_t>(t.g(t.m->globals.view_layouts) + 8 * (entry + 10 * swizzled));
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

// The format the colour ramp reads (it leaves any other alone, 0x14077A770):
// four bytes a texel.
constexpr uint64_t RAMP_FORMAT = 0x1C;

// At the call of `tex_cpu_address_of_q(memory, resource)` in
// `tex_colour_ramp_sample_cpu_q` (0x14077A75D), every sample: the address the
// ramp adds its layout's offsets to. For a loaded handle, level 0's plain
// image at the title's row pitch for the format the ramp reads, kept until
// the texture's release; 0 (the ramp skips the sample, 0x14077A76A) when the
// layer has none. The ramp's layout objects are all ramp_layout's, kept by
// the texture's size, so a texture with no handle, read at its memory
// through one of them, is said.
uint64_t ramp_address(uint64_t mem, uint64_t resource) {
    const At& t = at();
    uint64_t handle = mem;
    if (resource != 0) {
        // The title's resource object; its address method (vt+0x58).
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

// At the call of `tex_xg_layout_create_q(description block)` in
// `tex_colour_ramp_sample_cpu_q` (0x14077A876), once per texture size: a
// layout object for a plain image.
uint64_t ramp_layout(uint64_t block) {
    // The ramp's description block (0x14077A7FE to 0x14077A873).
    return plain_layout(size_t(block));
}

// The value that ends a row before its length (0x14404D959).
constexpr uint32_t ROW_END = 0xFFFF'BBFF;

// The first `len` bytes of loaded handle `handle`'s memory as placed, kept
// (ROWS_MEMORY). A texture the layer cannot give them for (one with a
// resource object, whose content the title's lists may have changed) is said
// by the layer and the title is stopped here.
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

// In place of `tex_rows_u32_read_from_memory_q(object)` 0x14404D770: the rows
// of dwords an archetype extension object keeps ({+0x20 capacity, +0x24
// count, +0x28 rows of {count, count, values}}), read once per object from
// the first texture of its archetype's drawable that has memory and a view of
// its own. The title reads them at the address in the texture's memory field
// (+0x18), linearly, with no layout object: `width >> (8 - (width & 7))` rows
// of `0x100 >> (width & 7)` dwords, each up to the first ROW_END. A loaded
// texture's field holds a handle, and the bytes are the layer's rebuilding of
// the memory's start as it was placed (vicious_gpu_mips_memory_start, kept
// by handle); any other texture is read where its memory is, as the title
// does. (A tracked texture's field is 0 on the console too, and the title
// passes over it.)
void rows_from_memory(uint64_t object) {
    const At& t = at();
    const auto& c = t.m->calls;
    const size_t o = size_t(object);
    // The title's object, drawable, texture list and textures, as its
    // function reads them; its allocator's memory.
    // 0x14404D78E
    const uint64_t archetype = get<uint64_t>(o + 8);
    if (archetype == 0) return;
    const size_t drawable = size_t(t.call1(c.archetype_drawable, archetype));
    if (drawable == 0) return;
    // 0x14404D7B1: the drawable's textures, a list ended by 0.
    size_t list = size_t(get<uint64_t>(get<size_t>(drawable + 0x10) + 0x30) & ~uint64_t(7));
    // 0x14404D7BD: the rows the object has go.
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
    // 0x14404D81C: the first texture with a view other than the default
    // texture's, memory, and a width that gives a row.
    const uint64_t default_view = get<uint64_t>(t.g(t.m->globals.default_view));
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
        // 0x14404D89A: room for the rows.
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
    // The bytes the rows are read from: a loaded texture's from the layer, by
    // its handle.
    const uint64_t mem = get<uint64_t>(tex + 0x18);
    std::shared_ptr<const std::vector<uint8_t>> placed;
    if (vicious_gpu_mips_is_loaded(mem) != 0)
        placed = rows_memory(mem, 4 * size_t(rows) * size_t(row_len));
    else if (layer::is_handle(mem))
        unreached(0x1'4404'D956, "the rows' texture is a mip texture, whose memory is a handle");
    std::vector<uint32_t> values;
    values.reserve(row_len);
    for (uint32_t row = 0; row < rows; row++) {
        // 0x14404D934: the row's place, by the texture's fields again.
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

// The fills in the table's order, and the title's names for them.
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

// `gctx_texture_readback_sync_level_q(texture, level, copy out) -> item`: the
// item made, the card's work submitted and waited for.
size_t readback_item(const At& t, uint64_t texture, uint32_t level, bool copy_out) {
    return size_t(t.call3(t.m->calls.readback_sync_level, texture, level, copy_out ? 1 : 0));
}

// What the title's copy out (`tex_readback_item_copy_out_q` 0x1456E1930,
// `tex_readback_item_copy_to_q` 0x140979D80) leaves in `item`, with the
// layer's plain image of the item's level (+0x40) of loaded `handle` in place
// of the title's detile of the texture's memory: the image in the title's
// allocation laid out by the item's layout object (its row and slice
// pitches, as `tex_cpu_detile_copy_q` writes them), +0x18 the image, +0x24
// its size, +0x4A (plain image) and +0x49 (copied out: the item frees the
// image with itself) set. `site` names the reader.
void give_image(const At& t, size_t item, uint64_t handle, uint64_t site) {
    const auto& c = t.m->calls;
    // The title's layout object and functions.
    if (get<uint64_t>(item + 0x50) != 0)
        warn(Warn::LoadedCopy, [&] {
            return "readback item " + hex(item) + " of loaded handle " + hex(handle) + " has a GPU copy destination";
        });
    const size_t layout = get<size_t>(item + 0x38);
    if (layout == 0 || get<size_t>(layout) != t.g(t.m->globals.layout_vtable))
        unreached(site, "a loaded texture's readback item has no layout object of the title's");
    // 0x1456E1941: the plain image's size, layout vt+56.
    using PlainSize = uint32_t (*)(size_t);
    const uint32_t size = reinterpret_cast<PlainSize>(get<size_t>(get<size_t>(layout) + 56))(layout);
    put<uint32_t>(item + 0x24, size);
    // 0x1456E195A
    const size_t to = size_t(t.call1(c.new16, size));
    if (to == 0) unreached(site, "xmem_new16 gave no memory for a readback item's image");
    // 0x140979D80: in place of the layout's detile (vt+40), the layer's image
    // of the level.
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

// In place of `tex_bc_readback_sync_level0_q(texture) -> cache` 0x1456E1990:
// the wind's block cache over level 0 of a block-format texture. A loaded
// texture's item is made with no copy out and given the layer's image of
// level 0 (give_image); another's as the title makes it, copied out.
uint64_t bc_level0(uint64_t texture) {
    const At& t = at();
    const size_t tex = size_t(texture);
    // The title's texture and its allocation of the cache.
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
    // 0x1456E19DE: the tags, then the locks.
    std::memset(reinterpret_cast<void*>(cache + 0x4008), 0xFF, 0x400);
    std::memset(reinterpret_cast<void*>(cache + 0x4408), 0, 0x100);
    return cache;
}

// In place of `tex_wind_entry_level_readbacks_create_q(entry)` 0x1409782F0:
// an entry's level caches (every level for entry +0xB9 == 1, else level 0),
// each with its readback item. A loaded texture's items are made with no
// copy out and given the layer's image of their level (give_image), where
// the title's read the texture's memory in place; another's as the title
// makes them.
uint64_t wind_levels(uint64_t entry) {
    const At& t = at();
    const auto& c = t.m->calls;
    const size_t e = size_t(entry);
    // The title's entry, its array {+0xD8 capacity, +0xDC count, +0xE0 items}
    // and texture.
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

// The table's text, case ignored (the hash's hex digits).
bool equal_ci(vicious_game_str a, std::string_view b) {
    if (a.len != b.size()) return false;
    for (size_t i = 0; i < a.len; i++)
        if (std::tolower(static_cast<unsigned char>(a.ptr[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

}  // namespace

// Replaces streamed textures' functions that name memory (mip streaming's and
// loaded textures') in the image at `base` (the game's mip table). All or
// none: every entry is compared before the first is written. The layer
// serves mip levels and loaded textures only under handles, so a build with
// no table, or an image whose entries are not the code the table names, is
// an error that stops the run. Call before the title runs, after the stream
// pager's hooks.
std::optional<std::string> install(std::string_view blake3_hex, size_t base) {
    size_t rows = 0;
    const vicious_game_mips_mips* table = vicious_game_mips_table(&rows);
    const vicious_game_mips_mips* m = nullptr;
    for (size_t i = 0; i < rows && !m; i++)
        if (equal_ci(table[i].blake3, blake3_hex)) m = &table[i];
    if (!m)
        return std::string(
            "no table of mip streaming's functions for this build (mips): the layer serves mip levels only under "
            "handles, through their replacements");
    struct Replacement {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
    };
    const auto hook = [](auto fn) { return reinterpret_cast<uintptr_t>(fn); };
    std::vector<Replacement> replacements = {
        {"tex_mip_residency_update_q", &m->residency_update, hook(&residency_update)},
        {"tex_mip_release_levels_q", &m->release_levels, hook(&release_levels)},
        {"tex_mip_release_ready_q", &m->release_ready, hook(&release_ready)},
        {"tex_mip_drop_ready_q", &m->drop_ready, hook(&drop_ready)},
        {"tex_mip_swap_in_levels", &m->swap_in, hook(&swap_in)},
        {"tex_mip_slot_free_memory_q", &m->slot_free_memory, hook(&slot_free_memory)},
        {"tex_get_gpu_address", &m->gpu_address, hook(&gpu_address)},
        {"desc_write_texture_srv", &m->write_view, hook(&write_view)},
        {"desc_rewrite_texture_srv_mip_range", &m->rewrite_view, hook(&rewrite_view)},
        {"tex_hashed_texture_readback_once_q", &m->readback_once, hook(&readback_once)},
        {"tex_init_loaded_q", &m->init_loaded, hook(&init_loaded)},
        {"tex_release", &m->release, hook(&release)},
        {"tex_bc_readback_sync_level0_q", &m->bc_level0, hook(&bc_level0)},
        {"tex_wind_entry_level_readbacks_create_q", &m->wind_levels, hook(&wind_levels)},
        {"tex_rows_u32_read_from_memory_q", &m->rows_from_memory, hook(&rows_from_memory)},
    };
    for (size_t i = 0; i < 8; i++)
        replacements.push_back({FILLS[i].first, &m->fills[i].function, hook(FILLS[i].second)});
    // The image is mapped at `base`; each entry's bytes are read.
    for (const Replacement& r : replacements) {
        if (std::memcmp(reinterpret_cast<const void*>(base + r.f->rva), r.f->entry.ptr, r.f->entry.len) != 0)
            return std::string(r.name) + " at title+" + hex(r.f->rva) +
                   " is not the code the table names (mips): the layer serves mip levels only under handles, through "
                   "their replacements";
    }
    struct Site {
        const char* name;
        const vicious_game_mips_call_site* site;
        uintptr_t hook;
    };
    const Site sites[2] = {
        {"tex_cpu_address_of_q", &m->ramp_address, hook(&ramp_address)},
        {"tex_xg_layout_create_q", &m->ramp_layout, hook(&ramp_layout)},
    };
    for (const Site& s : sites) {
        if (std::memcmp(reinterpret_cast<const void*>(base + s.site->rva), s.site->bytes, 5) != 0)
            return std::string("the colour ramp's call of ") + s.name + " at title+" + hex(s.site->rva) +
                   " is not the code the table names (mips): the layer serves mip levels only under handles, "
                   "through their replacements";
    }
    if (!AT_SET.load(std::memory_order_acquire)) {
        AT.m = m;
        AT.base = base;
        AT_SET.store(true, std::memory_order_release);
    }
    // VICIOUS_KEPT_ORDER (off: nothing): the mip slot pointer by this table,
    // and the hook table's for the same image hash, which must agree.
    size_t hook_rows = 0;
    const vicious_game_hooks_hooks* hooks = vicious_game_hooks_table(&hook_rows);
    const vicious_game_hooks_mip_counts* counts = nullptr;
    for (size_t i = 0; i < hook_rows; i++) {
        if (equal_ci(hooks[i].blake3, blake3_hex)) {
            if (hooks[i].mip_counts.some) counts = &hooks[i].mip_counts.value;
            break;
        }
    }
    vicious_gpu_mips_order_signals(base, m->globals.slots, counts ? 1 : 0, counts ? counts->slots : 0,
                                   counts ? counts->starved : 0, counts ? counts->pressure : 0);
    for (const Site& s : sites) {
        // A direct call of this exact image, compared above; the hook has the
        // called function's signature; no title code runs yet.
        uintptr_t value = 0;
        if (const int32_t code = vicious_loader_call_site(base + s.site->rva, s.site->bytes, s.hook, &value);
            code != 0)
            return std::string("the colour ramp's call of ") + s.name + " at title+" + hex(s.site->rva) +
                   " not changed after it was compared: " + hle::detour_error_text(code, value);
        hle::log(Level::Debug, TARGET,
                 std::string("hook: the colour ramp's call of ") + s.name + " at title+" + hex(s.site->rva) +
                     " calls the layer (mips)");
    }
    for (const Replacement& r : replacements) {
        // The table is for this exact image (its hash), mapped at `base`, its
        // entries compared above, and no title code runs yet.
        uintptr_t value = 0;
        if (const int32_t code =
                vicious_loader_replace(base + r.f->rva, r.f->entry.ptr, r.f->entry.len, r.hook, &value);
            code != 0) {
            // With some replaced and not all, a handle would reach title code
            // that takes it for an address.
            return std::string(r.name) + " at title+" + hex(r.f->rva) + " not replaced after its entry was compared: " +
                   hle::detour_error_text(code, value) + "; mip streaming would be half replaced";
        }
        hle::log(Level::Debug, TARGET,
                 std::string("hook: ") + r.name + " at title+" + hex(r.f->rva) + " replaced (mips)");
    }
    return std::nullopt;
}

}  // namespace vicious::app::mips

// The install for the run (cpp\app\run.cpp): null when done,
// else the error's text (`*len` bytes, kept for the process).
extern "C" const char* vicious_app_mips_install(const char* blake3_hex, size_t hex_len, size_t base, size_t* len) {
    static std::string error;
    std::optional<std::string> e = vicious::app::mips::install(std::string_view(blake3_hex, hex_len), base);
    if (!e) {
        *len = 0;
        return nullptr;
    }
    error = std::move(*e);
    *len = error.size();
    return error.data();
}
