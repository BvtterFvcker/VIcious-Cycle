// The title's functions that make its CPU's view of a texture the card
// writes, replaced whole at their boundary, the title's lines in the title's
// order, with the texture's readback buffer of the layer's where the title
// took the texture's own memory (cpp\gpu\mirror\copyback, whose comment says
// what a buffer is, when it is filled and released).
//
// On the console the card and the CPU share the texture's memory, and the
// title's readers read it in place two frames or more after the card wrote
// it. Here the card writes a host texture: what reaches the CPU is a copy
// into a readback buffer, so where the title asked for the texture's memory
// (`tex_cpu_address_of_q`) the functions below ask for the buffer, and the
// readers stand as they are:
// - `tex_rtgt_cpu_view_init_q`: an ocean region map's CPU view;
// - `tex_water_query_cpu_views_setup_q`: the query's views of the region maps
//   (its fallbacks when a view has no address);
// - `tex_water_uav_target_create_cpu_view_q`: a water set A or B target's CPU
//   pointer;
// - `tex_water_targets_a_clear_cpu_q`: set A's ten targets zeroed through
//   their pointers; replaced by nothing, a buffer is zeros until its first
//   copy;
// - `tex_water_query_item_create`: a water query item, whose target has its
//   buffer from its making (the step below reads it two calls after the
//   first dispatch into it);
// - the query step's one call of `tex_cpu_address_of_q`
//   (`tex_water_query_readback_step_q`, state 3), retargeted.
//
// A readback item over a texture the card writes gets a block of the layer's
// (the hooks' `readback_dest`), which these replace around:
// - `gctx_copy_from_texture_memory_q`: the copy into the item's block is
//   recorded in the title's list where the title records its copy;
// - `tex_readback_item_free_copy_dest_q`: the block is given back.
//
// A buffer the layer cannot make is said and stops the process: there is no
// memory of the title's behind these addresses to fall back on. In
// diagnostics builds the water's samplers and the query step judge the
// buffers they read (the copy back's check); in a release build no reader
// is detoured.
#include "app/copyback.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#include "app/title.h"
#include "bridge/game.h"
#include "bridge/gpumirror.h"
#include "bridge/loader.h"
#include "hle/common.h"

namespace vicious::app::copyback {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_copyback";

// Which reader a texture's buffer is for (the layer's own numbering).
enum class Case : uint8_t { RegionMap = 0, QueryTarget = 1, WaterTarget = 2, Item = 3, ReadMap = 4 };

const char* case_name(Case c) {
    switch (c) {
        case Case::RegionMap:
            return "RegionMap";
        case Case::QueryTarget:
            return "QueryTarget";
        case Case::WaterTarget:
            return "WaterTarget";
        case Case::Item:
            return "Item";
        default:
            return "ReadMap";
    }
}

// The table of the build and where the image is.
struct At {
    const vicious_game_hooks_copy_back* c = nullptr;
    size_t base = 0;

    size_t f(size_t rva) const { return base + rva; }
    size_t g(size_t rva) const { return base + rva; }
    uint64_t call0(size_t rva) const { return reinterpret_cast<uint64_t (*)()>(f(rva))(); }
    uint64_t call1(size_t rva, uint64_t a) const { return reinterpret_cast<uint64_t (*)(uint64_t)>(f(rva))(a); }
    // `d3dx_format_bits_per_element_q(format) -> bits`.
    uint32_t bits(uint8_t format) const { return uint32_t(call1(c->calls.bits_per_element, format)); }
    // The calling thread's id as the title keeps it in its thread-local block
    // (+0x1438, set when +0x1440 is 1), made at the first ask as the title
    // makes it: the flag set, then `sub_1400063F0` (the thread id).
    uint64_t thread_id() const {
        const auto& g = c->globals;
        const size_t block = title_tls_block();
        if (get<uint8_t>(block + g.tls_thread_id_set) != 1) {
            put<uint8_t>(block + g.tls_thread_id_set, 1);
            const uint64_t id = call0(c->calls.thread_id);
            put<uint64_t>(block + g.tls_thread_id, id);
        }
        return get<uint64_t>(block + g.tls_thread_id);
    }
};

At AT;
std::atomic<bool> AT_SET{false};

const At& at() {
    if (!AT_SET.load(std::memory_order_acquire)) std::abort();  // set before the replacements are placed
    return AT;
}

// The layer could not give a texture or an item what the title reads: said,
// then the process stops.
[[noreturn]] void stop(const std::string& what, const char* why) {
    hle::log(Level::Error, TARGET, "copies back: " + what + ": " + (why ? why : "refused") + "; stopping");
    std::abort();
}

// The readback buffer of the texture whose resource object is `resource`,
// where the title asked `tex_cpu_address_of_q` for the texture's memory.
uint64_t buffer_of(size_t resource, Case c) {
    size_t out = 0;
    const char* why = nullptr;
    if (vicious_gpu_copyback_texture_buffer(resource, uint8_t(c), &out, &why) != 0) return out;
    stop(std::string("no readback buffer for a texture the CPU reads by address (") + case_name(c) + ")", why);
}

// In place of `tex_rtgt_cpu_view_init_q(view, rtgt, _)` 0x141FE2E30: the view
// of an ocean region map (rtgt +8 the texture, +0x12 its level << 1) is +0
// the rtgt, +8 the texture's readback buffer, +0x10 bytes per texel, +0x14
// and +0x18 the level's width and height. Only caller
// `tex_water_region_map_create_q`.
uint64_t view_init(size_t view, size_t rtgt, uint64_t) {
    const At& t = at();
    const uint64_t id = t.thread_id();
    if (rtgt == 0 || id == UINT64_MAX) return id;
    // The title's view, rtgt and texture, as the title reads them.
    const size_t texture = get<size_t>(rtgt + 8);
    put<uint64_t>(view, rtgt);
    put<uint32_t>(view + 0x10, t.bits(get<uint8_t>(texture + 0x3F)) >> 3);
    const uint32_t level = (get<uint8_t>(rtgt + 0x12) >> 1) & 0xF;
    put<uint32_t>(view + 0x14, std::max<uint32_t>(uint32_t(get<uint16_t>(texture + 0x38)) >> level, 1));
    put<uint32_t>(view + 0x18, std::max<uint32_t>(uint32_t(get<uint16_t>(texture + 0x3A)) >> level, 1));
    const uint64_t address = buffer_of(get<size_t>(texture + 0x20), Case::RegionMap);
    put<uint64_t>(view + 8, address);
    return address;
}

// In place of `tex_water_query_cpu_views_setup_q(query, slots, a, b, c)`
// 0x144F41850: the three sampler views filled, then for each of the query's
// three views the current (slots +0x50) and previous (+0x68) region map
// views' addresses, sizes and layout, while every view has an address. A
// view with no address takes its texture's readback buffer, where the title
// took the texture's memory. Its one caller
// (`tex_water_query_cpu_views_pick_slots`) drops the result.
uint64_t views_setup(size_t query, size_t slots, float a, float b, float c) {
    const At& t = at();
    const auto& calls = t.c->calls;
    const auto& g = t.c->globals;
    // The title's functions of no argument, its globals, query and slot
    // views, as the title reads and writes them.
    t.call0(calls.fill_watersystemheightmap);
    const bool first = get<uint64_t>(t.g(g.views[0])) != 0;
    t.call0(calls.fill_heightmap_bc7);
    const bool both = get<uint64_t>(t.g(g.views[1])) != 0 && first;
    t.call0(calls.fill_rgba8_256x128);
    put<uint32_t>(query + 0xC, 3);
    bool ok = get<uint64_t>(t.g(g.views[2])) != 0 && both;
    size_t k = 0;
    for (;;) {
        if (!ok || get<uint32_t>(slots + 8 + 16 * k) == 0) return 0;
        const size_t previous = get<size_t>(slots + 0x68 + 8 * k);
        const size_t current = get<size_t>(slots + 0x50 + 8 * k);
        if (current == 0 || previous == 0) return 0;
        const size_t q = query + 32 * k;
        size_t texture = get<size_t>(get<size_t>(current + 0x10) + 8);
        if (texture != 0) {
            put<uint64_t>(q + 0x28, get<uint64_t>(t.g(g.region_map_layout)));
            put<uint64_t>(q + 0x20, uint64_t(get<uint16_t>(texture + 0x3A)) << 32 | get<uint16_t>(texture + 0x38));
            uint64_t address = get<uint64_t>(current + 0x18);
            if (address == 0) address = buffer_of(get<size_t>(texture + 0x20), Case::RegionMap);
            put<uint64_t>(q + 0x18, address);
        }
        texture = get<size_t>(get<size_t>(previous + 0x10) + 8);
        uint64_t address = 0;
        if (texture == 0) {
            address = get<uint64_t>(q + 0x78);
        } else {
            put<uint64_t>(q + 0x88, get<uint64_t>(t.g(g.region_map_layout)));
            put<uint64_t>(q + 0x80, uint64_t(get<uint16_t>(texture + 0x3A)) << 32 | get<uint16_t>(texture + 0x38));
            address = get<uint64_t>(previous + 0x18);
            if (address == 0) address = buffer_of(get<size_t>(texture + 0x20), Case::RegionMap);
            put<uint64_t>(q + 0x78, address);
        }
        ok = address != 0 && get<uint64_t>(q + 0x18) != 0;
        k++;
        if (k >= size_t(get<uint32_t>(query + 0xC))) break;
    }
    if (ok) {
        put<float>(query + 4, a);
        put<float>(query + 8, b);
        put<float>(query, c);
        put<uint64_t>(query + 0xD0, t.g(g.query_sampler));
        put<float>(query + 0xD8, get<float>(t.g(g.query_scale)));
    }
    return ok ? 1 : 0;
}

// In place of `tex_water_uav_target_create_cpu_view_q(object, format, width,
// height, cpu)` 0x142913410: the target made
// (`tex_water_uav_target_create_q(object, format, width, height, 0, cpu,
// 0)`), then, unless it has one, its CPU pointer (+0x10) is the texture's
// readback buffer. Callers `tex_water_targets_a_create_q` (set A) and
// `tex_water_targets_b_create_q` (set B); the result is dropped.
uint64_t target_create(size_t object, uint64_t format, uint64_t width, uint64_t height, uint64_t cpu) {
    const At& t = at();
    // The title's function of seven arguments, the arguments as the title
    // passes them on (the fifth a qword 0, the sixth the byte, the seventh a
    // dword 0).
    using Create = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    reinterpret_cast<Create>(t.f(t.c->calls.uav_target_create))(object, format, width, height, 0, cpu & 0xFF, 0);
    // The title's object and its texture, as the title reads them.
    if (get<uint64_t>(object + 0x10) != 0) return 0;
    if (t.thread_id() == UINT64_MAX) return 0;
    const size_t texture = get<size_t>(get<size_t>(object) + 8);
    put<uint64_t>(object + 0x10, buffer_of(get<size_t>(texture + 0x20), Case::WaterTarget));
    return 0;
}

// In place of `tex_water_targets_a_clear_cpu_q()` 0x145EBEA10: nothing. The
// title zeroes set A's ten targets through their CPU pointers once, when it
// has made them; those pointers are readback buffers, zeros until their
// first copy. Its one caller tail-jumps to it.
uint64_t targets_a_clear() { return 0; }

// In place of `tex_water_query_item_create(item, layout)` 0x1429260E0: the
// item's two fields and two plain buffers (+0, +0x18), its target
// (`tex_water_uav_target_create_square_q(item + 0x278, 0x32, 64, 0, 0)`) and
// the target's texture at +0x288, as the title makes them; and the texture's
// readback buffer, made here so that every dispatch into the target is
// followed by its copy: made at the step's first read, the buffer would hold
// zeros for that read, the dispatch it reads sent before the ask. Only
// caller `tex_water_query_items_init_q` (32 items).
uint64_t query_item_create(size_t item, uint64_t layout) {
    const At& t = at();
    // The title's item in its making; its functions of two and of five
    // arguments (the fifth a dword 0).
    put<uint32_t>(item + 0x38, 0);
    put<uint32_t>(item + 0x30, 2);
    const auto buffer = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t)>(t.f(t.c->calls.query_item_buffer));
    buffer(item, layout);
    buffer(item + 0x18, layout);
    using Square = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    reinterpret_cast<Square>(t.f(t.c->calls.uav_target_create_square))(item + 0x278, 0x32, 0x40, 0, 0);
    const size_t texture = get<size_t>(get<size_t>(item + 0x278) + 8);
    put<uint64_t>(item + 0x288, texture);
    buffer_of(get<size_t>(texture + 0x20), Case::QueryTarget);
    return texture;
}

// In place of the call of `tex_cpu_address_of_q(memory, resource)` at
// 0x141491356 in `tex_water_query_readback_step_q` (state 3): the query
// target's readback buffer, which the step reads right after.
uint64_t query_target(uint64_t, uint64_t resource) {
    const uint64_t address = buffer_of(size_t(resource), Case::QueryTarget);
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_copyback_check_read_buffer(size_t(address));
#endif
    return address;
}

// In place of `gctx_copy_from_texture_memory_q(context, item)` 0x140979650:
// nothing when the item has no copy destination (+0x50); else the context's
// list (begun if it has none), and in it the copy into the destination. A
// block of the layer's (an item over a texture the card writes) gets the
// copy of the item's level, rows in order at the item's pitch
// (vicious_gpu_copyback_item_copy); any other destination, the title's copy
// of the texture's memory (`CopyMemoryToMemoryX`, list vt+0x1F0, of the
// texture's GPU address, item+0x24 bytes).
uint64_t copy_from_texture(size_t context, size_t item) {
    const At& t = at();
    const auto& g = t.c->globals;
    // The title's context, item and list, as the title reads them; its
    // functions of one argument and the list's method of five.
    const uint64_t destination = get<uint64_t>(item + 0x50);
    if (destination == 0) return 0;
    size_t list = get<size_t>(context + g.context_list);
    if (list == 0) {
        t.call1(t.c->calls.cmdlist_begin, context + g.context_begin);
        list = get<size_t>(context + g.context_list);
    }
    if (vicious_gpu_copyback_item_copy(list, size_t(destination)) != 0) return 0;
    const uint64_t size = get<uint32_t>(item + 0x24);
    const uint64_t source = t.call1(t.c->calls.gpu_address, get<uint64_t>(item + 0x30));
    const uint64_t to = get<uint64_t>(item + 0x50);
    using Method = uint64_t (*)(size_t, uint64_t, uint64_t, uint64_t, uint32_t);
    reinterpret_cast<Method>(get<size_t>(get<size_t>(list) + 0x1F0))(list, to, source, size, 0);
    return 0;
}

// In place of `tex_readback_item_free_copy_dest_q(item)` 0x141F79130: the
// item's copy destination (+0x50), if any, freed and cleared; a block of the
// layer's goes back to it (vicious_gpu_copyback_item_free), any other to the
// title's allocator (`j_j_xmem_free_any_allocator_0`).
uint64_t free_copy_dest(size_t item) {
    const At& t = at();
    const uint64_t destination = get<uint64_t>(item + 0x50);
    if (destination != 0) {
        if (vicious_gpu_copyback_item_free(size_t(destination)) == 0) t.call1(t.c->calls.free, destination);
        put<uint64_t>(item + 0x50, 0);
    }
    return 0;
}

// Whether an item of a card-written texture was said.
std::atomic<bool> ITEM_SAID{false};

// ----- The check's read points (diagnostics) -----

#ifdef VICIOUS_DIAGNOSTICS
// The read points as they were.
std::atomic<uintptr_t> REGION_SAMPLE{0};
std::atomic<uintptr_t> SET_B_SAMPLE{0};
std::atomic<uintptr_t> SET_A_SAMPLE{0};

using Four = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t);

// In place of `tex_water_region_map_sample_q(query, out, xy)`: the check
// judges the read of the views' buffers.
uint64_t region_sampled(uint64_t query, uint64_t out, uint64_t xy, uint64_t d) {
    vicious_gpu_copyback_check_read_views(size_t(query));
    // The function as it was; the fourth register is passed as found.
    return reinterpret_cast<Four>(REGION_SAMPLE.load(std::memory_order_acquire))(query, out, xy, d);
}

// In place of `tex_water_set_b_sample_cpu(kind, cells, count, out)`: the
// check judges the ring slot it reads, `(slot + 1) % 3`, as the function
// picks it (kind 1, both records of the slot; a kind past 1 reads as 2).
uint64_t set_b_sampled(uint64_t kind, uint64_t cells, uint64_t count, uint64_t out) {
    const At& t = at();
    const vicious_game_hooks_water_set_b& b = t.c->set_b;
    // The title's globals in its mapped image; the records' pointers are
    // 8-byte fields.
    const size_t slot = (size_t(get<uint32_t>(t.g(b.slot))) + 1) % 3;
    const vicious_game_usize_usize_usize& k = b.kinds[std::min<uint32_t>(uint32_t(kind), 2)];
    for (size_t r = 0; r < k.v2; r++) {
        const size_t record = t.g(k.v0) + slot * k.v1 + r * b.record;
        const size_t cpus[2] = {get<size_t>(record + b.pointers[0]), get<size_t>(record + b.pointers[1])};
        vicious_gpu_copyback_check_read_water(1, cpus, 2, get<uint32_t>(record + b.written) == 1 ? 1 : 0);
    }
    // The function as it was, which takes the four arguments.
    return reinterpret_cast<Four>(SET_B_SAMPLE.load(std::memory_order_acquire))(kind, cells, count, out);
}

// In place of `tex_water_query_sample_set_a_q(entry, xy, out, out)`: the
// check judges the set A targets whose CPU pointers the entry holds.
uint64_t set_a_sampled(uint64_t entry, uint64_t xy, uint64_t a, uint64_t b) {
    const vicious_game_slice_usize pointers = at().c->set_a_pointers;
    if (entry != 0) {
        size_t cpus[8] = {};
        const size_t n = std::min<size_t>(pointers.len, 8);
        // The title's query entry, which the function reads.
        for (size_t i = 0; i < n; i++) cpus[i] = get<size_t>(size_t(entry) + pointers.ptr[i]);
        vicious_gpu_copyback_check_read_water(0, cpus, n, -1);
    }
    // As above.
    return reinterpret_cast<Four>(SET_A_SAMPLE.load(std::memory_order_acquire))(entry, xy, a, b);
}
#endif

}  // namespace

// An item over a texture the card writes (its resource object `resource`),
// the title's `layout` object (the getter) made for the item's description
// in the plain layout. Its block (vicious_gpu_copyback_item_block) of the
// item's level at the item's row pitch (+0x58), as large as the layout says
// the item is (layout vt+56, what `tex_readback_item_copy_out_q` reads), is
// the copy's destination (+0x50) and the CPU's source (+0x18); +0x24 the
// layout's size. The layout's offset of the element at (0, 1, 0) (vt+16,
// what `tex_readback_item_texel_address_q` asks) must be the pitch: said once
// if not. `item` is the title's readback item in its making, `layout` the
// getter just made for it.
uint64_t item_block(size_t item, size_t resource, size_t layout) {
    if (layout == 0)
        stop("no block for a readback item of a texture the card writes", "the title made no layout for its description");
    // The item's fields and the layout's methods.
    const size_t methods = get<size_t>(layout);
    const auto size = reinterpret_cast<uint64_t (*)(size_t)>(get<size_t>(methods + 56));
    const auto offset = reinterpret_cast<uint64_t (*)(size_t, uint32_t, uint32_t, uint32_t, uint32_t)>(
        get<size_t>(methods + 16));
    const uint32_t pitch = get<uint32_t>(item + 0x58);
    const uint64_t layout_size = size(layout) & 0xFFFF'FFFF;
    const uint64_t row = offset(layout, 0, 1, 0, 0);
    if (row != pitch) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            hle::log(Level::Warn, TARGET,
                     "copies back: a readback item's plain layout has rows " + std::to_string(row) +
                         " bytes apart, its pitch is " + std::to_string(pitch) +
                         "; its reader finds texels where the block does not hold them");
    }
    const uint32_t level = get<uint32_t>(item + 0x40);
    const uint32_t slice = get<uint32_t>(item + 0x44);
    const uint64_t rows = get<uint32_t>(item + 0x24);
    const uint32_t want = uint32_t(std::max(layout_size, rows));
    size_t block = 0;
    const char* why = nullptr;
    if (vicious_gpu_copyback_item_block(resource, level, slice, pitch, want, &block, &why) == 0)
        stop("no block for a readback item of a texture the card writes", why);
    put<uint64_t>(item + 0x50, block);
    put<uint64_t>(item + 0x18, block);
    put<uint32_t>(item + 0x24, uint32_t(layout_size));
    if (!ITEM_SAID.exchange(true, std::memory_order_relaxed))
        hle::log(Level::Debug, TARGET,
                 "copies back: the first readback item of a texture the card writes: " +
                     std::to_string(get<uint16_t>(item + 8)) + "x" + std::to_string(get<uint16_t>(item + 0xA)) +
                     " format " + hex(get<uint8_t>(item + 0xF)) + " level " + std::to_string(level) + ", pitch " +
                     std::to_string(pitch) + ", " + std::to_string(layout_size) + " bytes, in a block of the layer's");
    return layout_size;
}

// Replaces the functions above in the image at `base`. All or none: every
// entry and the call site are compared before the first is written. The
// textures the card writes and the CPU reads by address are served only
// through their readback buffers, so a build with no table, or an image
// whose entries are not the code the table names, is an error that stops the
// run. In diagnostics builds the check's read points are detoured. Call
// before the title runs, after the mips' install.
std::optional<std::string> install(std::string_view blake3_hex, size_t base) {
    const vicious_game_hooks_hooks* h = hooks_for(blake3_hex);
    if (!h || !h->copy_back.some)
        return std::string(
            "no table of the copies back's functions for this build (copies back): the textures the card writes and "
            "the CPU reads by address are served only through their readback buffers");
    const vicious_game_hooks_copy_back& c = h->copy_back.value;
    struct Replacement {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
    };
    const Replacement replacements[7] = {
        {"tex_water_query_item_create", &c.query_item_create, reinterpret_cast<uintptr_t>(&query_item_create)},
        {"tex_rtgt_cpu_view_init_q", &c.view_init, reinterpret_cast<uintptr_t>(&view_init)},
        {"tex_water_query_cpu_views_setup_q", &c.views_setup, reinterpret_cast<uintptr_t>(&views_setup)},
        {"tex_water_uav_target_create_cpu_view_q", &c.target_create, reinterpret_cast<uintptr_t>(&target_create)},
        {"tex_water_targets_a_clear_cpu_q", &c.targets_a_clear, reinterpret_cast<uintptr_t>(&targets_a_clear)},
        {"gctx_copy_from_texture_memory_q", &c.copy_from_texture, reinterpret_cast<uintptr_t>(&copy_from_texture)},
        {"tex_readback_item_free_copy_dest_q", &c.free_copy_dest, reinterpret_cast<uintptr_t>(&free_copy_dest)},
    };
    // The image is mapped at `base`; each entry's bytes are read.
    for (const Replacement& r : replacements)
        if (std::memcmp(reinterpret_cast<const void*>(base + r.f->rva), r.f->entry.ptr, r.f->entry.len) != 0)
            return std::string(r.name) + " at title+" + hex(r.f->rva) +
                   " is not the code the table names (copies back): the textures the card writes and the CPU reads "
                   "by address are served only through their readback buffers";
    const vicious_game_mips_call_site& site = c.query_read;
    if (std::memcmp(reinterpret_cast<const void*>(base + site.rva), site.bytes, 5) != 0)
        return "the water query step's call of tex_cpu_address_of_q at title+" + hex(site.rva) +
               " is not the code the table names (copies back)";
    if (!AT_SET.load(std::memory_order_acquire)) {
        AT.c = &c;
        AT.base = base;
        AT_SET.store(true, std::memory_order_release);
    }
    // A direct call of this exact image, compared above; the hook has the
    // called function's signature; no title code runs yet.
    uintptr_t value = 0;
    if (const int32_t code =
            vicious_loader_call_site(base + site.rva, site.bytes, reinterpret_cast<uintptr_t>(&query_target), &value);
        code != 0)
        return "the water query step's call at title+" + hex(site.rva) + " not changed after it was compared: " +
               hle::detour_error_text(code, value);
    hle::log(Level::Debug, TARGET,
             "hook: the water query step's call of tex_cpu_address_of_q at title+" + hex(site.rva) +
                 " calls the layer (copies back)");
    for (const Replacement& r : replacements) {
        // The table is for this exact image (its hash), mapped at `base`, its
        // entries compared above, and no title code runs yet.
        if (const int32_t code = vicious_loader_replace(base + r.f->rva, r.f->entry.ptr, r.f->entry.len, r.hook, &value);
            code != 0)
            return std::string(r.name) + " at title+" + hex(r.f->rva) + " not replaced after its entry was compared: " +
                   hle::detour_error_text(code, value) + "; the copies back would be half replaced";
        hle::log(Level::Debug, TARGET,
                 std::string("hook: ") + r.name + " at title+" + hex(r.f->rva) + " replaced (copies back)");
    }
#ifdef VICIOUS_DIAGNOSTICS
    // Diagnostics builds: the check's read points.
    struct Detour {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
        std::atomic<uintptr_t>* original;
    };
    const Detour detours[3] = {
        {"tex_water_region_map_sample_q", &c.region_sample, reinterpret_cast<uintptr_t>(&region_sampled), &REGION_SAMPLE},
        {"tex_water_set_b_sample_cpu", &c.set_b_sample, reinterpret_cast<uintptr_t>(&set_b_sampled), &SET_B_SAMPLE},
        {"tex_water_query_sample_set_a_q", &c.set_a_sample, reinterpret_cast<uintptr_t>(&set_a_sampled), &SET_A_SAMPLE},
    };
    for (const Detour& d : detours) {
        // As above.
        if (const int32_t code = vicious_loader_detour(base + d.f->rva, d.f->entry.ptr, d.f->entry.len,
                                                       d.f->rip_relative.ptr, d.f->rip_relative.len, d.hook,
                                                       reinterpret_cast<uintptr_t*>(d.original), &value);
            code != 0)
            hle::log(Level::Debug, TARGET,
                     std::string("hook: ") + d.name + " at title+" + hex(d.f->rva) + " not placed: " +
                         hle::detour_error_text(code, value) + " (copies back checked)");
        else
            hle::log(Level::Debug, TARGET,
                     std::string("hook: ") + d.name + " at title+" + hex(d.f->rva) + " (copies back checked)");
    }
#endif
    return std::nullopt;
}

}  // namespace vicious::app::copyback

extern "C" const char* vicious_app_copyback_install(const char* blake3_hex, size_t hex_len, size_t base, size_t* len) {
    static std::string error;
    std::optional<std::string> e = vicious::app::copyback::install(std::string_view(blake3_hex, hex_len), base);
    if (!e) {
        *len = 0;
        return nullptr;
    }
    error = std::move(*e);
    *len = error.size();
    return error.data();
}

extern "C" uint64_t vicious_app_copyback_item_block(size_t item, size_t resource, size_t layout) {
    return vicious::app::copyback::item_block(item, resource, layout);
}
