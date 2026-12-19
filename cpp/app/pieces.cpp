// The title's functions that give a buffer object its GPU address or read
// one, replaced whole at their boundary, the title's lines in the title's
// order, with a piece of the layer's buffers where the title had the
// buffer's memory (cpp\gpu\mirror\pieces.cpp, whose comment says what a
// piece is, when it is made, filled and released).
//
// On the console a buffer's memory is the GPU's too, and the title gives the
// GPU a buffer's memory address moved from its CPU window to its GPU window.
// Here a buffer whose memory lies in the streaming arena is read by the card
// in a piece, at the piece's address:
// - `gbuf_create_resource` (the one writer of +0x18 and +0x38 for created and
//   placed buffers): +0x38 is the piece's address for memory in the arena,
//   the memory's own otherwise; given a piece's address as the memory (the
//   compute graph's constants, below), +0x18 is the piece's system copy. The
//   resource object, a constant-view record (bind & 4) and every view the
//   title's callers make are made from +0x38. The write-combined heap's
//   events of a creation (cpp\gpu\mirror\wcheap.cpp) are told inside, as its
//   detour told them.
// - `gctx_set_root_srv`, `cctx_set_root_srv`: the address stored as given (no
//   window move), and passed on with its size (vicious_gpu_rootsize_learned).
// - The thirteen loads of +0x18 that feed the two setters read +0x38 (the
//   table's loads): each is followed by a compare with the context's stored
//   address through the same register, and the size the site passes is the
//   buffer's count x stride.
// - `xmem_bvh_title_geometry_from_drawable_q`: the vertex buffer, index buffer
//   and packed index object are taken from +0x38.
// - `gbuf_uav_alias_slot_create_q`: the new buffer's memory is the source
//   object's piece (found by object), in place of its +0x18.
// - `tex_lock`: a buffer with no resource object is pointed at +0x18 (with the
//   offset the title adds), not at +0x38 moved back. Its texture and
//   format-44 paths keep the title's window tests; the write-combined heap's
//   event of a lock that succeeded is told inside.
//
// The table's entries are compared first, and any that differs stops the run
// before anything is written: half of these would bind a piece's address
// where the title reads memory, or memory where a piece is.
#include "app/pieces.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

#include "app/title.h"
#include "bridge/game.h"
#include "bridge/gpu.h"
#include "bridge/gpumirror.h"
#include "bridge/loader.h"
#include "hle/common.h"

namespace vicious::app::pieces {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_pieces";

// The table of the build and where the image is.
struct At {
    const vicious_game_hooks_pieces* p = nullptr;
    size_t base = 0;

    size_t f(size_t rva) const { return base + rva; }
    // A title global's value.
    uint64_t global(size_t rva) const { return get<uint64_t>(base + rva); }
    // `x` moved from window B to window A where it lies in B, as the title's
    // texture paths of `tex_lock` move it.
    uint64_t b_to_a(uint64_t x) const {
        const auto& g = p->globals;
        const uint64_t a = global(g.window_a), size = global(g.window_size), b = global(g.window_b);
        return x >= b && x < b + size ? x - b + a : x;
    }
    // `rdev_check_hresult_fatal_q(hr)`.
    void check(int32_t hr) const {
        reinterpret_cast<uint64_t (*)(uint64_t)>(f(p->calls.check_hresult))(uint64_t(uint32_t(hr)));
    }
};

At AT;
std::atomic<bool> AT_SET{false};

const At& at() {
    if (!AT_SET.load(std::memory_order_acquire)) std::abort();  // set before the replacements are placed
    return AT;
}

// Whether the write-combined heap's events of a lock and of a creation are
// told (the hooks' wcheap_final placed the detours they go with).
std::atomic<bool> WCHEAP_LOCKS{false};
std::atomic<bool> WCHEAP_CREATES{false};

// A title resource object as it is now (`rage_gpu_buffer` header).
vicious_gpu_wcheap_resource resource_at(size_t r) {
    vicious_gpu_wcheap_resource out{};
    out.mem_flags = get<uint16_t>(r + 0x10);
    out.bind = get<uint16_t>(r + 0xE);
    out.memory = get<size_t>(r + 0x18);
    out.len = size_t(get<uint32_t>(r + 8)) * size_t(get<uint16_t>(r + 0xC) & 0xFFF);
    return out;
}

// A title lock as it is now (`rage_tex_lock`).
vicious_gpu_wcheap_lock lock_at(size_t lock) {
    vicious_gpu_wcheap_lock out{};
    const size_t resource = get<size_t>(lock + 0x30);
    out.ptr = get<size_t>(lock);
    out.size = get<uint32_t>(lock + 0x18);
    out.mode = get<uint8_t>(lock + 0x3C);
    out.has_resource = resource != 0 ? 1 : 0;
    if (resource != 0) out.resource = resource_at(resource);
    return out;
}

// The title's `gbuf_create_resource`, with the GPU address taken from where
// it is (a piece's for memory in the arena). `buf` is a live buffer object;
// `init` null or its initial data.
bool create_buffer(size_t buf, size_t init) {
    const At& a = at();
    const auto& c = a.p->calls;
    const uint16_t bind = get<uint16_t>(buf + 0xE);
    const uint32_t size = get<uint32_t>(buf + 8) * uint32_t(get<uint16_t>(buf + 0xC) & 0xFFF);
    const uint32_t rounded = (bind & 4) != 0 || (bind & 3) != 0 ? (size + 15) & ~15u : size;
    // The description (64 bytes, as the title lays it out): a buffer of
    // `rounded` bytes, one high, deep and mip; the format, samples and layout
    // from the title's qword (twice); its flags from the bind (0x80 unordered
    // access, 0x10 the console's 0x20000).
    alignas(16) uint8_t desc[64] = {};
    put<uint32_t>(size_t(desc), 1);
    put<uint64_t>(size_t(desc) + 16, rounded);
    put<uint64_t>(size_t(desc) + 24, 0x1'0001'0000'0001ull);
    const uint64_t shape = a.global(a.p->globals.buffer_desc);
    put<uint64_t>(size_t(desc) + 32, shape);
    put<uint64_t>(size_t(desc) + 40, shape);
    const uint32_t flags = ((uint32_t(bind) >> 5) | (uint32_t(bind) << 13)) & 0x20004;
    put<uint32_t>(size_t(desc) + 48, flags);
    uint64_t memory = 0;
    if (init == 0 || get<uint64_t>(init + 0x10) == 0) {
        const uint8_t mem_flags = get<uint8_t>(buf + 0x10);
        // The title's allocator, four integer arguments.
        using Alloc = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t);
        memory = reinterpret_cast<Alloc>(a.f(c.alloc_gpu_memory))((mem_flags >> 3) & 3, mem_flags & 3, size, 16);
        if (memory == 0) return false;
        put<uint8_t>(buf + 0x10, uint8_t(get<uint8_t>(buf + 0x10) | 4));
        if (init != 0 && get<uint64_t>(init) != 0)
            std::memcpy(reinterpret_cast<void*>(memory), reinterpret_cast<const void*>(get<uint64_t>(init)),
                        size_t(get<uint64_t>(init + 8)));
    } else {
        memory = get<uint64_t>(init + 0x10);
    }
    // Where the GPU reads the bytes, and where the CPU has them.
    bool has_piece = false;
    uint64_t piece = 0, gpu = 0, system = 0;
    if (vicious_gpu_pieces_holds(memory, 1) != 0) {
        uint64_t copy = 0;
        gpu = memory;
        system = vicious_gpu_pieces_system(memory, &copy) != 0 ? copy : memory;
    } else {
        has_piece = vicious_gpu_pieces_make(buf, get<size_t>(buf), size_t(memory), size, bind, &piece) != 0;
        gpu = has_piece ? piece : memory;
        system = memory;
    }
    // The title's test, one argument.
    if ((reinterpret_cast<uint64_t (*)(size_t)>(a.f(c.wants_d3d_resource))(buf) & 0xff) != 0) {
        const size_t device = size_t(a.global(a.p->globals.device));
        // The title's device object; its method +0x428 makes a resource at an
        // address (device, address, description, layout, clear value,
        // interface, out).
        using Make = int32_t (*)(size_t, uint64_t, const uint8_t*, uint32_t, size_t, size_t, size_t);
        const int32_t hr = reinterpret_cast<Make>(get<size_t>(get<size_t>(device) + 0x428))(
            device, gpu, desc, UINT32_MAX, 0, a.f(a.p->globals.resource_iid), buf + 0x20);
        a.check(hr);
        if (hr < 0) {
            const uint16_t mem_flags = get<uint16_t>(buf + 0x10);
            if ((mem_flags & 4) != 0) {
                // The title's free, two arguments.
                reinterpret_cast<uint64_t (*)(uint64_t, uint64_t)>(a.f(c.free_gpu_memory))(mem_flags & 3, memory);
            }
            if (has_piece) vicious_gpu_pieces_unmade(piece);
            return false;
        }
    } else {
        put<uint64_t>(buf + 0x20, 0);
    }
    put<uint64_t>(buf + 0x18, system);
    put<uint64_t>(buf + 0x38, gpu);
    if ((bind & 4) != 0) {
        uint64_t slot[7] = {};
        // The title's pool, one argument (room for its result).
        reinterpret_cast<uint64_t (*)(uint64_t*)>(a.f(c.view_pool_alloc))(slot);
        const uint64_t record = slot[0];
        put<uint64_t>(buf + 0x38, record);
        const size_t main = size_t(a.global(a.p->globals.device_main));
        if (get<uint8_t>(main + 0x18) != 0) {
            const uint64_t view[2] = {gpu, rounded};
            // The title's main device; its method +0x88 writes a constant
            // view of {address, size} into the record.
            using Write = uint64_t (*)(size_t, const uint64_t*, uint64_t);
            reinterpret_cast<Write>(get<size_t>(get<size_t>(main) + 0x88))(main, view, record);
        } else {
            put<uint64_t>(size_t(record), gpu + (1ull << 52));
            put<uint64_t>(size_t(record) + 8, ((uint64_t(rounded) + 15) >> 4) | 0x2'403C'0000'0000ull);
        }
    }
    return true;
}

// In place of `gbuf_create_resource(buf, init) -> byte`.
//
// The buffer (`rage_gpu_buffer`): +8 the count (dword), +0xC the stride (low
// 12 bits), +0xE the bind, +0x10 mem_flags (cpu_kind bits 0-1, owned bit 2,
// gpu_kind bits 3-4), +0x18 the memory, +0x20 the resource object, +0x38 the
// GPU address or record. `init` (`rage_buffer_init_data`): +0 a source, +8
// its bytes, +0x10 memory to make the buffer at.
uint64_t create(size_t buf, size_t init) {
    const bool wcheap = WCHEAP_CREATES.load(std::memory_order_relaxed);
    const bool allocates = init == 0 || get<uint64_t>(init + 0x10) == 0;
    const bool data = init != 0 && get<uint64_t>(init) != 0;
    if (wcheap) {
        // Its bind and mem_flags are set before the call.
        const vicious_gpu_wcheap_resource before = resource_at(buf);
        vicious_gpu_wcheap_creating(before.bind, before.mem_flags, allocates ? 1 : 0, data ? 1 : 0);
    }
    const bool ok = create_buffer(buf, init);
    if (wcheap) {
        if (ok) {
            const vicious_gpu_wcheap_resource resource = resource_at(buf);
            if (allocates)
                vicious_gpu_wcheap_created(&resource, data ? 1 : 0);
            else
                vicious_gpu_wcheap_created_borrowed(&resource);
        }
        vicious_gpu_wcheap_create_ended(ok ? 1 : 0);
    }
    return ok ? 1 : 0;
}

// In place of `gctx_set_root_srv(context, address, size) -> size`: the
// context's transient page reference let go, then the address stored as
// given and its size (a dword), the view marked dirty.
uint64_t graphics_root_view(size_t context, uint64_t address, uint64_t size_arg) {
    const At& a = at();
    const vicious_game_hooks_pieces& p = *a.p;
    const uint64_t page = get<uint64_t>(context + p.graphics_page_at);
    put<uint64_t>(context + p.graphics_page_at, 0);
    if (page != 0) {
        // The title's function, two arguments.
        reinterpret_cast<uint64_t (*)(size_t, uint64_t)>(a.f(p.calls.transient_page_release))(context, page);
    }
    const uint64_t size = uint32_t(size_arg);
    put<uint64_t>(context + p.graphics_address_at, address);
    put<uint64_t>(context + p.graphics_size_at, size);
    put<uint8_t>(context + p.graphics_dirty_at, uint8_t(get<uint8_t>(context + p.graphics_dirty_at) | 0x10));
    vicious_gpu_rootsize_learned(0, address, size);
    return size;
}

// In place of `cctx_set_root_srv(context, address, size) -> size`.
uint64_t compute_root_view(size_t context, uint64_t address, uint64_t size_arg) {
    const vicious_game_hooks_pieces& p = *at().p;
    const uint64_t size = uint32_t(size_arg);
    put<uint64_t>(context + p.compute_address_at, address);
    put<uint64_t>(context + p.compute_size_at, size);
    put<uint8_t>(context + p.compute_dirty_at, uint8_t(get<uint8_t>(context + p.compute_dirty_at) | 0x10));
    vicious_gpu_rootsize_learned(1, address, size);
    return size;
}

// In place of `xmem_bvh_title_geometry_from_drawable_q(out, geometry, opaque,
// own_format)`: the 48-byte geometry `out` from the drawable's `geometry` (+8
// the vertex buffer, whose +0x40 is its format; +0x10 the index buffer; +0x40
// the packed index object, if any, whose +0 is a buffer and +0xA its dword
// index count in the low 23 bits, in triangles).
uint64_t bvh_geometry(size_t out, size_t geometry, uint64_t opaque, uint64_t own_format) {
    const size_t packed = get<size_t>(geometry + 0x40);
    const size_t vb = get<size_t>(geometry + 8);
    const size_t ib = get<size_t>(geometry + 0x10);
    const uint32_t indices = packed != 0 ? (get<uint32_t>(packed + 0xA) & 0x7F'FFFF) * 3 : get<uint32_t>(ib + 8);
    const size_t format = get<size_t>(vb + 0x40);
    const uint8_t flags = uint8_t(uint8_t(uint8_t(opaque) + uint8_t(opaque)) | (get<uint8_t>(out) & 0xF8)) + 1;
    put<uint8_t>(out, flags);
    put<uint64_t>(out + 8, get<uint64_t>(vb + 0x38));
    put<uint8_t>(out + 0x18, 6);
    put<uint16_t>(out + 0x1A, 12);
    put<uint32_t>(out + 0x24, get<uint32_t>(format));
    put<uint32_t>(out + 0x1C, get<uint32_t>(format + 0x138) >> 10);
    put<uint32_t>(out + 0x20, indices);
    if (packed != 0 || ib == 0) {
        put<uint64_t>(out + 0x10, 0);
        put<uint8_t>(out + 0x19, 0x39);
    } else {
        put<uint64_t>(out + 0x10, get<uint64_t>(ib + 0x38));
        put<uint8_t>(out + 0x19, (get<uint16_t>(ib + 0xC) & 0xFFF) == 2 ? 0x39 : 0x2A);
    }
    put<uint64_t>(out + 0x28, 0);
    if (uint8_t(own_format) != 0) {
        put<uint8_t>(out + 0x18, get<uint8_t>(format + 0x104));
        put<uint16_t>(out + 0x1A, get<uint8_t>(format + 0xD0));
    }
    if (packed != 0) {
        put<uint64_t>(out + 0x10, get<uint64_t>(get<size_t>(packed) + 0x38));
        put<uint8_t>(out + 0x19, 0x35);
    }
    put<uint64_t>(out + 0x28, 0);
    return 0;
}

// In place of `gbuf_uav_alias_slot_create_q(slot, key, source) -> byte`: an
// unordered-access buffer of `source+0x28` bytes (format 57, two bytes an
// element, bind 0x88) over the source's buffer (`source+0x10`), at its
// piece's address, or over a copy of `source+0x18`; its two views in the slot
// (+0x18, +0x20), the slot keyed (+0) and counted (+8) on success.
uint64_t uav_alias(size_t slot, uint64_t key, size_t source) {
    const At& a = at();
    const auto& c = a.p->calls;
    const uint32_t size = get<uint32_t>(source + 0x28);
    const size_t buffer = get<size_t>(source + 0x10);
    alignas(16) uint8_t init[0x28] = {};
    if (buffer != 0) {
        uint64_t memory = 0;
        if (vicious_gpu_pieces_alias_source(buffer, size, &memory) == 0) memory = get<uint64_t>(buffer + 0x18);
        put<uint64_t>(size_t(init) + 0x10, memory);
        put<uint64_t>(size_t(init) + 0x18, size);
    } else {
        const uint64_t from = get<uint64_t>(source + 0x18);
        if (from == 0) return 0;
        put<uint64_t>(size_t(init), from);
        put<uint64_t>(size_t(init) + 8, size);
    }
    const uint32_t stride = uint32_t(reinterpret_cast<uint64_t (*)(uint64_t)>(a.f(c.bits_per_element))(0x39)) >> 3;
    using NewRw = size_t (*)(uint64_t, uint64_t, uint64_t, const uint8_t*, uint64_t, uint64_t, uint64_t, uint64_t,
                             uint64_t);
    const size_t made = reinterpret_cast<NewRw>(a.f(c.new_rw))(size >> 1, stride, 0, init, 0x88, 0, 0xFF, 0x39, 0);
    put<size_t>(slot + 0x10, made);
    const auto views_release = reinterpret_cast<uint64_t (*)(size_t)>(a.f(c.alias_views_release));
    auto& counted = *reinterpret_cast<std::atomic<uint32_t>*>(slot + 8);
    if (made == 0) {
        put<uint64_t>(slot, 0);
        counted.exchange(0, std::memory_order_seq_cst);
        views_release(slot + 0x18);
        put<size_t>(slot + 0x10, 0);
        return 0;
    }
    reinterpret_cast<uint64_t (*)(size_t, size_t)>(a.f(c.alias_make_views))(slot + 0x18, made);
    if (get<uint64_t>(slot + 0x18) == 0 || get<uint64_t>(slot + 0x20) == 0) {
        views_release(slot + 0x18);
        reinterpret_cast<uint64_t (*)(size_t)>(a.f(c.buffer_release))(get<size_t>(slot + 0x10));
        put<uint64_t>(slot, 0);
        counted.exchange(0, std::memory_order_seq_cst);
        put<size_t>(slot + 0x10, 0);
        return 0;
    }
    put<uint64_t>(slot, key);
    counted.exchange(1, std::memory_order_seq_cst);
    return 1;
}

// A resource's map method (vt+0x40): (resource, subresource, range, out).
using Map = int32_t (*)(size_t, uint32_t, const uint64_t*, size_t);

// The title's `tex_lock`. `lock` is a live lock whose resource (+0x30) is
// live.
bool lock_resource(size_t lock) {
    const At& a = at();
    const size_t r = get<size_t>(lock + 0x30);
    const uint16_t mem_flags = get<uint16_t>(r + 0x10);
    const uint16_t kind = mem_flags & 0x1F80;
    const uint32_t bytes = get<uint32_t>(r + 8) * uint32_t(get<uint16_t>(r + 0xC) & 0xFFF);
    const uint64_t added = (mem_flags & 0x2040) != 0 ? uint64_t(get<uint32_t>(r + 0x14)) : 0;
    // A texture: the subresource's range of its plane's layout, mapped.
    if (kind == 0x980) {
        const uint32_t sub = get<uint32_t>(lock + 0x38);
        const uint32_t mips = get<uint8_t>(r + 0x42);
        const size_t resource = get<size_t>(r + 0x20);
        const uint32_t mip = sub % mips;
        const uint8_t format = get<uint8_t>(r + 0x3F);
        const uint32_t planes = format == 0x14 || format == 0x76 ? 2 : 1;
        const uint32_t slice = sub / mips / planes;
        const uint32_t arrays = get<uint8_t>(r + 0x3E) != 3 ? uint32_t(get<uint16_t>(r + 0x3C)) : 1;
        const uint32_t plane = sub / (arrays * mips);
        const uint32_t swizzle = (mem_flags & 0xFF00) | (((mem_flags & 0xFF) >> 3) & 3);
        static_assert(0x6D0 % 8 == 0);
        uint64_t layout[0x6D0 / 8] = {};
        using PlaneLayout = uint64_t (*)(uint64_t*, size_t, uint64_t, uint64_t, uint64_t);
        reinterpret_cast<PlaneLayout>(a.f(a.p->calls.plane_layout))(layout, r + 0x38, get<uint16_t>(r + 0xE), swizzle,
                                                                     plane);
        const size_t l = reinterpret_cast<size_t>(layout);
        const size_t level = 0x38 + 0x70 * size_t(mip);
        const uint64_t offset = uint64_t(slice) * get<uint64_t>(l + 0x10) + get<uint64_t>(l + level + 8);
        const uint64_t size = get<uint64_t>(l + level);
        const uint32_t pitch = get<uint32_t>(l + level + 0x1C);
        const uint32_t slice_pitch = uint32_t(get<uint64_t>(l + level + 0x10));
        const uint64_t range[2] = {uint32_t(offset), uint32_t(uint32_t(size) + uint32_t(offset))};
        const int32_t hr = reinterpret_cast<Map>(get<size_t>(get<size_t>(resource) + 0x40))(resource, 0, range, lock);
        a.check(hr);
        if (hr < 0) return false;
        put<uint32_t>(lock + 8, pitch);
        put<uint32_t>(lock + 0xC, slice_pitch);
        put<uint32_t>(lock + 0x18, uint32_t(size));
        put<size_t>(lock + 0x10, resource);
        put<uint64_t>(lock, a.b_to_a(uint64_t(uint32_t(offset)) + get<uint64_t>(lock)));
        return true;
    }
    // Format 44 with memory: its memory and the subresource's offset.
    if (kind == 0x1600 && get<uint64_t>(r + 0x18) != 0) {
        const uint64_t memory = a.b_to_a(get<uint64_t>(r + 0x18));
        put<uint64_t>(lock, memory + get<uint32_t>(lock + 0x38));
        put<uint64_t>(lock + 8, 0);
        put<uint32_t>(lock + 0x18, bytes);
        put<uint64_t>(lock + 0x10, 0);
        return true;
    }
    const size_t resource = get<size_t>(r + 0x20);
    // No resource object: its memory, where the CPU has the bytes.
    if (resource == 0) {
        put<uint64_t>(lock, get<uint64_t>(r + 0x18) + added);
        put<uint64_t>(lock + 8, 0);
        put<uint32_t>(lock + 0x18, bytes);
        put<uint64_t>(lock + 0x10, 0);
        return true;
    }
    // A resource object: the whole buffer mapped.
    const uint64_t range[2] = {0, bytes};
    const int32_t hr =
        reinterpret_cast<Map>(get<size_t>(get<size_t>(resource) + 0x40))(resource, get<uint32_t>(lock + 0x38), range, lock);
    a.check(hr);
    if (hr < 0) return false;
    put<uint64_t>(lock + 8, 0);
    put<uint32_t>(lock + 0x18, bytes);
    put<size_t>(lock + 0x10, resource);
    put<uint64_t>(lock, get<uint64_t>(lock) + added);
    return true;
}

// In place of `tex_lock(lock) -> byte`: the title's four paths (a texture, a
// format-44 buffer with memory, a buffer with no resource object, a buffer
// with one), the third pointed at +0x18; a lock that succeeded is told to
// the write-combined heap.
uint64_t lock(size_t lock) {
    const bool ok = lock_resource(lock);
    if (ok && WCHEAP_LOCKS.load(std::memory_order_relaxed)) {
        const vicious_gpu_wcheap_lock l = lock_at(lock);
        vicious_gpu_wcheap_locked(&l);
    }
    return ok ? 1 : 0;
}

}  // namespace

void wcheap_hooked(bool creates) {
    WCHEAP_LOCKS.store(true, std::memory_order_relaxed);
    WCHEAP_CREATES.store(creates, std::memory_order_relaxed);
}

// Reserves nothing (the range is reserved with the arena, the hooks'
// pager_init). Call before the title runs.
std::optional<std::string> install(std::string_view blake3_hex, size_t base) {
    const vicious_game_hooks_hooks* h = hooks_for(blake3_hex);
    if (!h || !h->pieces.some)
        return std::string("no table of the pieces' functions for this build (pieces): streamed buffers cannot be bound");
    const vicious_game_hooks_pieces& p = h->pieces.value;
    struct Replacement {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
    };
    const Replacement replacements[6] = {
        {"gbuf_create_resource", &p.create, reinterpret_cast<uintptr_t>(&create)},
        {"tex_lock", &p.lock, reinterpret_cast<uintptr_t>(&lock)},
        {"gctx_set_root_srv", &p.graphics_root_view, reinterpret_cast<uintptr_t>(&graphics_root_view)},
        {"cctx_set_root_srv", &p.compute_root_view, reinterpret_cast<uintptr_t>(&compute_root_view)},
        {"xmem_bvh_title_geometry_from_drawable_q", &p.bvh_geometry, reinterpret_cast<uintptr_t>(&bvh_geometry)},
        {"gbuf_uav_alias_slot_create_q", &p.uav_alias, reinterpret_cast<uintptr_t>(&uav_alias)},
    };
    // The image is mapped at `base`; each entry's bytes are read.
    const auto same = [&](size_t rva, const uint8_t* bytes, size_t n) {
        return std::memcmp(reinterpret_cast<const void*>(base + rva), bytes, n) == 0;
    };
    for (const Replacement& r : replacements)
        if (!same(r.f->rva, r.f->entry.ptr, r.f->entry.len))
            return std::string(r.name) + " at title+" + hex(r.f->rva) + " is not the code the table names (pieces)";
    for (size_t i = 0; i < p.loads.len; i++) {
        const vicious_game_hooks_load& l = p.loads.ptr[i];
        if (!same(l.rva, l.old.ptr, l.old.len) || l.new_.len != l.old.len)
            return "the load at title+" + hex(l.rva) + " is not the code the table names (pieces)";
    }
    if (!AT_SET.load(std::memory_order_acquire)) {
        AT.p = &p;
        AT.base = base;
        AT_SET.store(true, std::memory_order_release);
    }
    vicious_gpu_pieces_classes(base + p.globals.placed_vtable, base + p.globals.vertex_vtable);
    for (size_t i = 0; i < p.loads.len; i++) {
        const vicious_game_hooks_load& l = p.loads.ptr[i];
        // The table is for this exact image (its hash), mapped at `base`, the
        // bytes compared above, the same length; no title code runs yet.
        uintptr_t value = 0;
        if (const int32_t code = vicious_loader_patch(base + l.rva, l.old.ptr, l.old.len, l.new_.ptr, l.new_.len, &value);
            code != 0)
            return "the load at title+" + hex(l.rva) + " not rewritten after it was compared: " +
                   hle::detour_error_text(code, value);
    }
    hle::log(Level::Debug, TARGET,
             "hook: " + std::to_string(p.loads.len) +
                 " loads of a buffer's memory as a root view's address read +0x38 (pieces)");
    for (const Replacement& r : replacements) {
        // As above, the entries compared above.
        uintptr_t value = 0;
        if (const int32_t code = vicious_loader_replace(base + r.f->rva, r.f->entry.ptr, r.f->entry.len, r.hook, &value);
            code != 0)
            return std::string(r.name) + " at title+" + hex(r.f->rva) + " not replaced after its entry was compared: " +
                   hle::detour_error_text(code, value) + "; the pieces would be half placed";
        hle::log(Level::Debug, TARGET, std::string("hook: ") + r.name + " at title+" + hex(r.f->rva) + " replaced (pieces)");
    }
    vicious_gpu_rootsize_hooked();
    return std::nullopt;
}

}  // namespace vicious::app::pieces

extern "C" const char* vicious_app_pieces_install(const char* blake3_hex, size_t hex_len, size_t base, size_t* len) {
    static std::string error;
    std::optional<std::string> e = vicious::app::pieces::install(std::string_view(blake3_hex, hex_len), base);
    if (!e) {
        *len = 0;
        return nullptr;
    }
    error = std::move(*e);
    *len = error.size();
    return error.data();
}

extern "C" void vicious_app_pieces_wcheap_hooked(int32_t creates) { vicious::app::pieces::wcheap_hooked(creates != 0); }
