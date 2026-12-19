// Hooks in the title's own code, placed before it runs: constant uploads,
// capacities, streaming, the pager, render phases, Reflex (part 1, step
// 7.1d); the write-combined heap, the upscaler and frame generation's camera,
// host ray tracing's structure memory, freed view slots, texture detail,
// settings, the rain height range, mip counts, video planes and speech lines
// (part 2, step 7.1e). The table for the build is the game tables'
// (bridge/game.h), the detours are the loader's, and what a hook learns goes
// to the graphics side.
//
// Our part of every hook below runs inside hle::guards::guard (VICIOUS_HOOK_CATCH): a
// failure there is caught, named and counted, and the hook falls back to the
// title's own behaviour. The calls into the title's functions stay outside
// it.
#include "app/hooks.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <immintrin.h>

#include "app/copyback.h"
#include "app/pieces.h"
#include "app/simsample.h"
#include "app/title.h"
#include "bridge/game.h"
#include "bridge/gpu.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpurt.h"
#include "bridge/gputexevents.h"
#include "bridge/gpuviews.h"
#include "bridge/hle.h"
#include "bridge/loader.h"
#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif
#include "core/calltimes.h"
#include "hle/common.h"
#include "hle/guards/guards.h"

namespace vicious::app::hooks {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_hooks";

void warn(const std::string& text) { hle::log(Level::Warn, TARGET, text); }
void debug(const std::string& text) { hle::log(Level::Debug, TARGET, text); }
void info(const std::string& text) { hle::log(Level::Info, TARGET, text); }

// Writes `now` over the bytes `old` at `at`; empty, or why not.
std::string patch(uintptr_t at, const uint8_t* old, const uint8_t* now, size_t len) {
    uintptr_t value = 0;
    const int32_t code = vicious_loader_patch(at, old, len, now, len, &value);
    return code == 0 ? std::string() : hle::detour_error_text(code, value);
}

// A detour of the table's function `f` to `hook`, the function as it was in
// `original`; empty, or why not.
std::string detour(uintptr_t base, const vicious_game_hooks_function& f, uintptr_t hook,
                   std::atomic<uintptr_t>& original) {
    uintptr_t value = 0;
    const int32_t code = vicious_loader_detour(base + f.rva, f.entry.ptr, f.entry.len, f.rip_relative.ptr,
                                               f.rip_relative.len, hook, reinterpret_cast<uintptr_t*>(&original),
                                               &value);
    return code == 0 ? std::string() : hle::detour_error_text(code, value);
}

// Whether the image's bytes at `base + f.rva` are the entry the table names.
bool entry_matches(uintptr_t base, const vicious_game_hooks_function& f) {
    return std::memcmp(reinterpret_cast<const void*>(base + f.rva), f.entry.ptr, f.entry.len) == 0;
}

// ---- capacities ----

// The write-combined heap's size given to the title in place of the
// console's: the most its allocator's u32 offsets hold, on the heap's 2 MiB
// pages.
constexpr uint64_t WC_HEAP = 0xF0000000;
// The alias pool's pages given to the title in place of the console's
// (2 GiB): the title turns the count into bytes in 32 bits.
constexpr uint32_t ALIAS_PAGES = 0x8000;

// `xmem_extheap_alloc_vfn` and `xmem_extheap_free_vfn` as they were.
std::atomic<uintptr_t> WC_HEAP_ALLOC{0};
std::atomic<uintptr_t> WC_HEAP_FREE{0};

// In place of `xmem_extheap_alloc_vfn(allocator, size, align)`: the function
// as it was, then the pages of what it handed out are committed if the
// allocator is the write-combined heap's (wcdemand).
uint64_t wc_heap_alloc(uint64_t allocator, uint64_t size, uint64_t align) {
    auto original = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t)>(WC_HEAP_ALLOC.load(std::memory_order_acquire));
    const uint64_t at = original(allocator, size, align);
    hle::guards::guard("xmem_extheap_alloc_vfn",
               [&] { vicious_gpu_wcdemand_allocated(size_t(allocator), size_t(at), size_t(size)); });
    return at;
}

// In place of `xmem_extheap_free_vfn(allocator, address)`: the pages only
// this allocation holds are given back, then the function as it was.
uint64_t wc_heap_free(uint64_t allocator, uint64_t at) {
    hle::guards::guard("xmem_extheap_free_vfn", [&] { vicious_gpu_wcdemand_freeing(size_t(allocator), size_t(at)); });
    auto original = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t)>(WC_HEAP_FREE.load(std::memory_order_acquire));
    return original(allocator, at);
}

// The back-buffer block's sites and the image's base, for the settings'
// output callback (a plain function).
std::array<vicious_game_usize_u8_u32, 2> BUDGET_SITES{};
std::atomic<uintptr_t> BUDGET_BASE{0};

// The budget for a `w` x `h` output, or 0 at 4K (the stock).
uint32_t backbuffer_budget_for(uint32_t w, uint32_t h) {
    if ((w == 3840 && h == 2160) || w == 0 || h == 0) return 0;
    auto surface = [](uint32_t w, uint32_t h) {
        return uint64_t((w + 127) / 128) * uint64_t((h + 127) / 128) * 0x10000;
    };
    uint32_t ui[2] = {};
    vicious_hle_options_ui_plane(w, h, ui);
    const uint64_t use = 2 * surface(ui[0], ui[1]) + 2 * surface(w, h);
    const uint64_t rounded = (use + 0x1FFFFF) / 0x200000 * 0x200000;
    return rounded > UINT32_MAX ? 0 : uint32_t(rounded);
}

// The back-buffer block's budget patched for a `w` x `h` output, once a run.
void patch_backbuffer_budget(uint32_t w, uint32_t h) {
    static std::atomic<bool> done{false};
    const uint32_t size = backbuffer_budget_for(w, h);
    if (size == 0 || done.exchange(true, std::memory_order_acq_rel)) return;
    const uintptr_t base = BUDGET_BASE.load(std::memory_order_acquire);
    int patched = 0;
    for (const vicious_game_usize_u8_u32& site : BUDGET_SITES) {
        auto code = [&](uint32_t n) {
            std::array<uint8_t, 5> c{};
            c.fill(site.v1);
            std::memcpy(c.data() + 1, &n, 4);
            return c;
        };
        // The table is for this exact image, mapped at `base`; the stock bytes
        // are compared before the write; the back buffers' creation, the only
        // code that runs these, has not run yet.
        const auto old = code(site.v2), now = code(size);
        const std::string e = patch(base + site.v0, old.data(), now.data(), 5);
        if (e.empty())
            patched += 1;
        else
            warn("hook: back-buffer budget at title+" + hex(site.v0) + " not patched: " + e);
    }
    uint32_t ui[2] = {};
    vicious_hle_options_ui_plane(w, h, ui);
    info("hook: back-buffer block of " + hex(size) + " bytes for a " + std::to_string(w) + "x" + std::to_string(h) +
         " output (the UI plane at " + std::to_string(ui[0]) + "x" + std::to_string(ui[1]) + "), " +
         std::to_string(patched) + " of 2 budgets patched");
}

// The budget of the block the title's back buffers are carved from, sized
// for this run's output where it is not 4K. `tex_backbuffers_create_q`
// (title+0x247AD10; once, from the render thread's device init) hands a
// budget by console class to an allocation hook, which takes one block of
// that size and carves every back buffer from it; the title then breaks
// unless under 2 MiB of the block is left. So the budget is the use rounded
// up to 2 MiB, not a most, and the stock Series X one (two 4K buffers)
// starts at no other output.
//
// The use here: two back buffers of the output's size and two of the UI
// plane's, which the settings' ui_layout turns on for every output but 4K
// (a 4K plane: ui_plane_for); each is this layer's own footprint of an RGBA8
// target (64 KiB tiles of 128x128): 1920x1080 0x5200000, 2560x1440
// 0x5E00000, 1664x936 0x4E00000, 1280x720 0x4800000. Patched now where the run's size is known
// (the environment), else at the title's first settings apply, which names it
// and comes before the device is made.
// shortcut: two buffers a set (the title makes three with triple buffering
// on) of four bytes a pixel, at the size asked for (the title takes the
// nearest of its listed modes).
void backbuffer_budget(const vicious_game_hooks_capacities& c, uintptr_t base) {
    BUDGET_SITES = {c.backbuffer_budget[0], c.backbuffer_budget[1]};
    BUDGET_BASE.store(base, std::memory_order_release);
    uint32_t w = 0, h = 0;
    if (vicious_hle_options_output_size(&w, &h) != 0) patch_backbuffer_budget(w, h);
    vicious_hle_options_on_output(patch_backbuffer_budget);
}

}  // namespace

// Patches the title's constant buffer uploads in the image at `base` to
// allocate on 256 bytes of the transient pool, if it is a build we have them
// for: a table's constant view in the fed graphics heap is then on 256 bytes
// of its card buffer, and bound where it is with no copy where no heap view
// reads it (the draw's table constants). Without them such a view is copied
// into the list's scratch memory there, as any view off 256 bytes is. Call
// before the title runs.
void constant_uploads(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || hooks->constant_alignments.len == 0) {
        warn("hook: none for this build (constant buffer uploads): tables' constant views are copied");
        return;
    }
    size_t placed = 0;
    for (size_t i = 0; i < hooks->constant_alignments.len; ++i) {
        const size_t rva = hooks->constant_alignments.ptr[i];
        // The table is for this exact image (its hash), mapped at `base`, and
        // no title code runs yet; `mov r8d, 10h` becomes `mov r8d, 100h`.
        static constexpr uint8_t OLD[6] = {0x41, 0xB8, 0x10, 0, 0, 0};
        static constexpr uint8_t NOW[6] = {0x41, 0xB8, 0, 1, 0, 0};
        const std::string e = patch(base + rva, OLD, NOW, 6);
        if (e.empty())
            placed += 1;
        else
            warn("hook: constant alignment at title+" + hex(rva) + " not patched: " + e);
    }
    debug("hook: " + std::to_string(placed) + " of " + std::to_string(hooks->constant_alignments.len) +
          " constant buffer uploads allocate on 256 bytes of the transient pool (bound in place)");
}

// Gives the title's write-combined heap and its alias pool room past the
// console's, in the image at `base`, if it is a build we have them for. Both
// are sized for the console's memory, by the model the title sees, and the
// title stops at a break when its render targets do not fit: at the render
// sizes and quality options this host is given they do not (the pool's
// placer wanted 811 and 1293 MiB of its 710; the heap had no range for a
// target of the output's size). Here neither size is memory: the heap is a
// reservation committed as the title allocates from it (wcdemand), and the
// pool's pages are a section never committed, its targets and buffers on the
// card only (regions).
//
// The pool's page numbers lie in a table in the image with room for 1 GiB of
// pages, so the table moves to memory of ours near the image and the four
// instructions that address it are aimed there; without that the pool keeps
// the console's size. Call before the title runs.
void capacities(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->capacities.some) {
        warn("hook: none for this build (capacities): the write-combined heap and the alias pool are the console's");
        return;
    }
    const vicious_game_hooks_capacities& c = hooks->capacities.value;
    vicious_gpu_hostmem_title_wc_heap(base + c.wc_heap_allocator);
    backbuffer_budget(c, base);
    // The heap committed as it is used: both entries hooked, or the heap stays
    // the title's own commit (at the size patched below).
    struct Entry {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
        std::atomic<uintptr_t>* original;
    };
    const Entry entries[2] = {
        {"xmem_extheap_alloc_vfn", &c.wc_heap_alloc, reinterpret_cast<uintptr_t>(&wc_heap_alloc), &WC_HEAP_ALLOC},
        {"xmem_extheap_free_vfn", &c.wc_heap_free, reinterpret_cast<uintptr_t>(&wc_heap_free), &WC_HEAP_FREE},
    };
    const Entry* differs = nullptr;
    for (const Entry& e : entries)
        if (!differs && !entry_matches(base, *e.f)) differs = &e;
    if (differs) {
        warn(std::string("hook: ") + differs->name + " at title+" + hex(differs->f->rva) +
             " is not the code the table names");
    } else {
        // The table is for this exact image (its hash), mapped at `base`, its
        // entries compared above, and no title code runs yet. The alloc's
        // detour goes first: alone it commits pages that are committed
        // already.
        bool placed = true;
        for (const Entry& e : entries) {
            const std::string why = detour(base, *e.f, e.hook, *e.original);
            if (!why.empty()) {
                warn(std::string("hook: ") + e.name + " at title+" + hex(e.f->rva) + " not placed: " + why);
                placed = false;
                break;
            }
        }
        if (placed) {
            vicious_gpu_wcdemand_arm(base + c.wc_heap_allocator);
            debug("hook: write-combined heap reserved, committed as the title allocates from it");
        }
    }
    // Every patch below: the table is for this exact image (its hash), mapped
    // at `base`; each patch replaces bytes it compares first with as many, and
    // no title code runs yet.
    size_t heap = 0;
    for (const vicious_game_usize_u64& row : c.wc_heap) {
        const uint64_t now = WC_HEAP;
        const std::string e = patch(base + row.v0, reinterpret_cast<const uint8_t*>(&row.v1),
                                    reinterpret_cast<const uint8_t*>(&now), 8);
        if (e.empty())
            heap += 1;
        else
            warn("hook: write-combined heap size at title+" + hex(row.v0) + " not patched: " + e);
    }
    debug("hook: write-combined heap of " + hex(WC_HEAP) + " bytes in " + std::to_string(heap) + " of 2 rows of the "
          "title's sizes");
    const uintptr_t image = base + c.alias_page_table;
    const uintptr_t table = vicious_loader_near_block(image, 0, size_t(ALIAS_PAGES) * 8);
    if (table == 0) {
        warn("hook: alias pool not enlarged: " + hle::detour_error_text(VICIOUS_LOADER_DETOUR_NO_ROOM, image));
        return;
    }
    // An instruction that addresses the table, aimed at `to`; false when out
    // of reach.
    auto lea = [&](size_t rva, const uint8_t head[3], uintptr_t to, std::array<uint8_t, 7>& code) {
        const int64_t disp = int64_t(to) - int64_t(base + rva + 7);
        if (disp < INT32_MIN || disp > INT32_MAX) return false;
        const int32_t d = int32_t(disp);
        std::memcpy(code.data(), head, 3);
        std::memcpy(code.data() + 3, &d, 4);
        return true;
    };
    size_t moved = 0;
    constexpr size_t USES = sizeof(c.alias_page_table_uses) / sizeof(c.alias_page_table_uses[0]);
    for (const vicious_game_usize_u8x3& use : c.alias_page_table_uses) {
        std::array<uint8_t, 7> old{}, now{};
        std::string e;
        if (lea(use.v0, use.v1, image, old) && lea(use.v0, use.v1, table, now))
            e = patch(base + use.v0, old.data(), now.data(), 7);
        else
            e = "the table of ours is out of reach";
        if (!e.empty()) {
            warn("hook: alias pool not enlarged: its page table's use at title+" + hex(use.v0) + ": " + e);
            break;
        }
        moved += 1;
    }
    if (moved < USES) {
        // All four or none: the page allocation fills the table the placer
        // reads.
        for (size_t i = 0; i < moved; ++i) {
            const vicious_game_usize_u8x3& use = c.alias_page_table_uses[i];
            std::array<uint8_t, 7> old{}, now{};
            // As above; the bytes written a moment ago.
            if (lea(use.v0, use.v1, image, old) && lea(use.v0, use.v1, table, now))
                (void)patch(base + use.v0, now.data(), old.data(), 7);
        }
        return;
    }
    size_t pages = 0;
    for (const vicious_game_usize_u8_u32& row : c.alias_pages) {
        auto code = [&](uint32_t n) {
            std::array<uint8_t, 5> b{};
            b.fill(row.v1);
            std::memcpy(b.data() + 1, &n, 4);
            return b;
        };
        const auto old = code(row.v2), now = code(ALIAS_PAGES);
        const std::string e = patch(base + row.v0, old.data(), now.data(), 5);
        if (e.empty())
            pages += 1;
        else
            warn("hook: alias pool page count at title+" + hex(row.v0) + " not patched: " + e);
    }
    if (pages > 0) vicious_hle_xmem_alias_pool_pages(ALIAS_PAGES);
    debug("hook: alias pool of " + hex(ALIAS_PAGES) + " pages (" + std::to_string(ALIAS_PAGES >> 4) + " MiB) in " +
          std::to_string(pages) + " of 2 console models' counts, its page table moved to " + hex(table));
}

// ---- streamed chunks ----

namespace {

// The title's functions as they were, for the detours below, and where its
// globals for the pager's windows are.
std::atomic<uintptr_t> RELEASE{0};
std::atomic<uintptr_t> RELEASE_MAP{0};
std::array<std::atomic<uintptr_t>, 3> VERTEX_FILLS{};
std::array<std::atomic<uintptr_t>, 3> WINDOW_GLOBALS{};

// The pager's windows as the title's globals hold them now.
vicious_gpu_streamed_windows pager_windows_now() {
    // The title's globals, eight bytes each, in its mapped image (their
    // addresses were stored before any detour could run).
    auto read = [](size_t i) {
        return *reinterpret_cast<const volatile size_t*>(WINDOW_GLOBALS[i].load(std::memory_order_relaxed));
    };
    return vicious_gpu_streamed_windows{read(0), read(1), read(2)};
}

// The physical chunks of a resource map as the title lays it out: counts of
// virtual and physical chunks at +0 and +1, chunks of 24 bytes {source,
// destination, size} from +16, the physical ones after the virtual ones;
// (destination, size) of each, flat. `map` is a resource map the title passed
// to one of its functions, alive for the call.
std::vector<size_t> physical_chunks(const uint8_t* map) {
    const size_t virtuals = map[0], physicals = map[1];
    std::vector<size_t> out;
    out.reserve(physicals * 2);
    for (size_t i = virtuals; i < virtuals + physicals; ++i) {
        const size_t chunk = size_t(map) + 16 + 24 * i;
        out.push_back(size_t(get<uint64_t>(chunk + 8)));
        out.push_back(size_t(get<uint64_t>(chunk + 16)));
    }
    return out;
}

// In place of `xmem_pager_writeback_ranges_if_unaliased_q(map)`, with the
// layer's allocator in the pager's place (the pager): the map's physical
// chunks are final. The title's function does nothing else on a console with
// a GPU, and with the pager's windows one it writes the chunks' cache lines
// back, which is the console's concern and not the host's. It has no result
// (what it leaves in the register is the window's address or its loop's
// counter).
void chunks_placed(const uint8_t* map) {
    // The title's own function does nothing on the host: on a failure, nothing
    // is made final.
    hle::guards::guard("xmem_pager_writeback_ranges_if_unaliased_q", [&] {
        const std::vector<size_t> chunks = physical_chunks(map);
        const vicious_gpu_streamed_windows w = pager_windows_now();
        vicious_gpu_streamed_placed(&w, chunks.data(), chunks.size() / 2);
    });
}

// In place of `xmem_stream_free_single_chunk_q(address, size, is_physical)`:
// a physical chunk stops being final, then the function gives it back (from
// then on it can be handed out again).
uint64_t chunk_released(uint64_t address, uint64_t size, uint64_t is_physical) {
    auto original = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t)>(RELEASE.load(std::memory_order_acquire));
    // A byte, in the low byte of its register.
    if ((is_physical & 0xff) != 0) {
        hle::guards::guard("xmem_stream_free_single_chunk_q", [&] {
            const vicious_gpu_streamed_windows w = pager_windows_now();
            vicious_gpu_streamed_released(&w, size_t(address), size_t(size), 0);
        });
    }
    return original(address, size, is_physical);
}

// In place of `xmem_resource_map_release_q(manager, map)`: the map's physical
// chunks that go back other than through `xmem_stream_free_single_chunk_q`
// (under 0x801 bytes, to the tiny slab; all of a map with a page count at +2)
// stop being final, then the function releases the map.
uint64_t map_released(size_t manager, const uint8_t* map) {
    auto original = reinterpret_cast<uint64_t (*)(size_t, const uint8_t*)>(RELEASE_MAP.load(std::memory_order_acquire));
    hle::guards::guard("xmem_resource_map_release_q", [&] {
        const bool whole = get<uint16_t>(size_t(map) + 2) != 0;
        const std::vector<size_t> chunks = physical_chunks(map);
        const vicious_gpu_streamed_windows w = pager_windows_now();
        for (size_t i = 0; i + 1 < chunks.size(); i += 2) {
            const size_t address = chunks[i], size = chunks[i + 1];
            if (address != 0 && (whole || size < 0x801)) vicious_gpu_streamed_released(&w, address, size, 1);
        }
    });
    return original(manager, map);
}

// In place of one of the three functions that write the vertices of a
// vertex-buffer editor copy (`fn(owner, ...)`): the function itself, then the
// bytes of the vertex buffer of the copy the owner now shows are final
// (streamed filled). The buffer has no resource of the API (bind 9:
// `gbuf_wants_d3d_resource` is false), so its range is read from the title's
// buffer object.
template <size_t N>
uint64_t vertex_copy_filled(uint64_t owner, uint64_t b, uint64_t c, uint64_t d) {
    // The function as it was; it takes at most four integer arguments and its
    // `rax` is passed back as it comes.
    auto original =
        reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(VERTEX_FILLS[N].load(std::memory_order_acquire));
    const uint64_t result = original(owner, b, c, d);
    hle::guards::guard("gbuf_vertex_copy_fill", [&] {
        // The owner the title passed, alive for this call: its current copy at
        // +32 (null if none was made), the copy's vertex buffer object at +32
        // (null if its creation failed), which the copy keeps alive. The
        // buffer's memory at +0x18, its length the count at +8 times the stride
        // at +0xC (low 12 bits).
        size_t memory = 0, len = 0;
        const size_t copy = get<size_t>(size_t(owner) + 32);
        const size_t buffer = copy == 0 ? 0 : get<size_t>(copy + 32);
        if (buffer != 0) {
            memory = size_t(get<uint64_t>(buffer + 0x18));
            len = size_t(get<uint32_t>(buffer + 8)) * size_t(get<uint16_t>(buffer + 0xC) & 0xFFF);
        }
        const vicious_gpu_streamed_windows w = pager_windows_now();
        vicious_gpu_streamed_filled(&w, memory, len);
    });
    return result;
}

}  // namespace

// Detours the streaming pager's placement and releases of chunks in the image
// at `base`, if it is a build we have them for: what they say makes physical
// chunks final for the host copies (streamed). Call before the title runs.
void streamed_final(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->streamed.some) {
        warn("hook: none for this build (streamed chunks): no streamed chunk is final");
        return;
    }
    const vicious_game_hooks_streamed_chunks& chunks = hooks->streamed.value;
    const size_t windows[3] = {chunks.window_a, chunks.window_size, chunks.window_b};
    for (size_t i = 0; i < 3; ++i) WINDOW_GLOBALS[i].store(base + windows[i], std::memory_order_relaxed);
    // The vertex copies' fills: without them a vertex copy's piece keeps the
    // bytes it had when it was made (pieces filled).
    const std::pair<const char*, uintptr_t> fills[3] = {
        {"gbuf_vertex_copy_fill_q", reinterpret_cast<uintptr_t>(&vertex_copy_filled<0>)},
        {"gbuf_vertex_copy_fill_from_editor_q", reinterpret_cast<uintptr_t>(&vertex_copy_filled<1>)},
        {"gbuf_vertex_copy_fill_b_q", reinterpret_cast<uintptr_t>(&vertex_copy_filled<2>)},
    };
    for (size_t i = 0; i < 3; ++i) {
        const vicious_game_hooks_function& f = chunks.vertex_copy_fills[i];
        // The table is for this exact image (its hash), mapped at `base`, and
        // no title code runs yet.
        const std::string e = detour(base, f, fills[i].second, VERTEX_FILLS[i]);
        if (e.empty())
            debug(std::string("hook: ") + fills[i].first + " at title+" + hex(f.rva) + " (streamed chunks)");
        else
            warn(std::string("hook: ") + fills[i].first + " at title+" + hex(f.rva) + " not placed: " + e +
                 "; vertex copies it fills keep the bytes they were made with (streamed chunks)");
    }
    // The releases first: a placement detoured without them would leave ranges
    // final after their release.
    struct Release {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
        std::atomic<uintptr_t>* original;
    };
    const Release releases[2] = {
        {"xmem_stream_free_single_chunk_q", &chunks.release, reinterpret_cast<uintptr_t>(&chunk_released), &RELEASE},
        {"xmem_resource_map_release_q", &chunks.release_map, reinterpret_cast<uintptr_t>(&map_released), &RELEASE_MAP},
    };
    for (const Release& r : releases) {
        const std::string e = detour(base, *r.f, r.hook, *r.original);
        if (!e.empty()) {
            warn(std::string("hook: ") + r.name + " at title+" + hex(r.f->rva) + " not placed: " + e +
                 "; no streamed chunk is final (streamed chunks)");
            return;
        }
        debug(std::string("hook: ") + r.name + " at title+" + hex(r.f->rva) + " (streamed chunks)");
    }
    const vicious_game_hooks_function& f = chunks.place;
    // As above; the function is replaced for good (its entry is compared
    // first).
    uintptr_t value = 0;
    const int32_t code = vicious_loader_replace(base + f.rva, f.entry.ptr, f.entry.len,
                                                reinterpret_cast<uintptr_t>(&chunks_placed), &value);
    if (code != 0) {
        warn("hook: xmem_pager_writeback_ranges_if_unaliased_q at title+" + hex(f.rva) + " not replaced: " +
             hle::detour_error_text(code, value) + "; no streamed chunk is final (streamed chunks)");
        return;
    }
    debug("hook: xmem_pager_writeback_ranges_if_unaliased_q at title+" + hex(f.rva) + " replaced (streamed chunks)");
}

// ---- the stream pager ----

namespace {

// Where the title keeps what the replacements of its pager read: the windows'
// bases and size, the prereserved window and its size (offsets resolved to
// addresses), and the functions the readback's destination calls.
struct PagerGlobals {
    size_t window_a, window_size, window_b, prereserved, prereserved_size;
    vicious_game_hooks_readback_calls readback;
    size_t base;
};
PagerGlobals PAGER{};
std::atomic<bool> PAGER_SET{false};

// Set before the replacements are placed (stream_pager), so never null where
// they run; null is said once and the caller answers as the title's failure
// would.
const PagerGlobals* pager_globals() {
    if (PAGER_SET.load(std::memory_order_acquire)) return &PAGER;
    static std::atomic<bool> said{false};
    if (!said.exchange(true, std::memory_order_relaxed))
        hle::log(Level::Error, TARGET, "hook: the pager's replacements ran before their globals were set (stream pager)");
    return nullptr;
}

// A function replaced whole: no title behaviour to fall back to, so a caught
// failure goes on (hle::caught answers false for it).
template <class R, class F>
R guard_replaced(const char* name, F&& f) {
    try {
        return f();
    } catch (const std::exception& e) {
        hle::guards::caught(name, e.what(), false);
        throw;
    } catch (...) {
        hle::guards::caught(name, "(not a text)", false);
        throw;
    }
}

uint64_t pager_init_body(uint64_t window_size) {
    const PagerGlobals* g = pager_globals();
    if (!g) return 0;
    // The title's globals, eight bytes each, in its mapped image.
    auto read = [](size_t at) { return *reinterpret_cast<const volatile uint64_t*>(at); };
    if (read(g->window_a) != 0) return 0;
    const uint64_t pre = read(g->prereserved), pre_size = read(g->prereserved_size);
    const size_t size = size_t(pre != 0 && pre_size != 0 ? pre_size : window_size);
    constexpr uint32_t MEM_RESERVE = 0x2000;
    constexpr uint32_t PAGE_READWRITE = 4;
    void* arena = vicious_hle_xmem_virtual_alloc(nullptr, size, MEM_RESERVE, 0x21, PAGE_READWRITE);
    if (!arena) {
        vicious_gpu_pager_not_reserved(size);
        return 0;
    }
    vicious_gpu_pager_open(size_t(arena), size);
    void* pieces = vicious_hle_xmem_virtual_alloc(nullptr, size, MEM_RESERVE, 0x21, PAGE_READWRITE);
    if (!pieces)
        vicious_gpu_pieces_not_reserved(size);
    else
        vicious_gpu_pieces_open(size_t(pieces), size);
    // The title's globals, as above; no title thread reads them before the
    // init returns.
    *reinterpret_cast<volatile uint64_t*>(g->window_size) = uint64_t(size);
    *reinterpret_cast<volatile uint64_t*>(g->window_b) = uint64_t(size_t(arena));
    *reinterpret_cast<volatile uint64_t*>(g->window_a) = uint64_t(size_t(arena));
    return 1;
}

// In place of `xmem_pager_init(window_size, pool_size)`: the arena of the
// layer's allocator, of the window's size (the prereserved window's, which
// overrides the argument as in the title's code), in the title's window's
// address range (XMem flags 0x21: from 4 GiB to 2^40), published as both
// windows; no pool, no pool view, no queue. Beside it, by the same call, the
// range of the pieces' addresses (pieces), of the same size: reserved, never
// backed. 0 if the windows are set already, or the arena cannot be reserved
// (said).
uint64_t pager_init(uint64_t window_size, uint64_t) {
    return guard_replaced<uint64_t>("xmem_pager_init", [&] { return pager_init_body(window_size); });
}

// In place of `xmem_pager_alloc_resource_map(cmds, map)`.
uint64_t pager_alloc_map(size_t, uint8_t* map) {
    return guard_replaced<uint64_t>("xmem_pager_alloc_resource_map",
                                    [&] { return uint64_t(vicious_gpu_pager_alloc_map(map) != 0); });
}

// In place of `xmem_pager_free_resource_map(cmds, map)`.
void pager_free_map(size_t, uint8_t* map) {
    guard_replaced<void>("xmem_pager_free_resource_map", [&] { vicious_gpu_pager_free_map(map); });
}

// In place of `xmem_pager_span_encode(address, size)`: no span of pool pages,
// so every read names its destination by address.
uint64_t pager_span_encode(uint64_t, uint64_t) { return 0; }

// In place of `xmem_readback_item_alloc_dest_q(item)` (0x1409799E0, read in
// its disassembly): it sizes the item and says where the CPU reads the
// texture, as the title's does with three differences. The copy into a block
// of the general heap is made whenever `tex_readback_copy_wanted_q` says so
// (the title's test that window A is not window B is gone: the card's memory
// is apart from the processor's here, always); the texture's address is
// taken as it is (the title moves one in window B into window A; the
// allocator's arena is both windows); and an item over a texture the card
// writes reads a block of the layer's (below).
//
// The item (`rage_tex_readback_item`): +8 its descriptor (width +8, height
// +0xA, depth +0xC, dimension +0xE, format +0xF), +0x18 the CPU's source,
// +0x24 the size, +0x30 the texture, +0x38 the getter, +0x40 the mip (eight
// bytes copied), +0x48 the kind, +0x50 the copy's destination, +0x58 the row
// pitch. The texture (`rage_gpu_resource`): +8 the count, +0xC the stride
// (low 12 bits), +0xE the bind flags, +0x10 the memory flags, +0x18 the
// memory, +0x20 the resource, +0x30 the attribute list, +0x38 its
// descriptor, whose byte +0xC (+0x44) holds the flags.
// Not wrapped as a whole: it calls the title's functions between its own
// steps; only the layer's own calls in it are (copyback).
uint64_t readback_dest(uint8_t* item) {
    const PagerGlobals* g = pager_globals();
    if (!g) return 0;
    const vicious_game_hooks_readback_calls& calls = g->readback;
    // The title's functions at their offsets in this build, with the
    // signatures read in their disassembly.
    auto at = [&](size_t rva) { return g->base + rva; };
    auto substitute = reinterpret_cast<uint32_t (*)(uint32_t)>(at(calls.substitute));
    auto blocks = reinterpret_cast<uint32_t (*)(uint32_t, uint32_t, uint32_t)>(at(calls.blocks));
    auto bits = reinterpret_cast<uint32_t (*)(uint32_t)>(at(calls.bits));
    auto getter = reinterpret_cast<size_t (*)(uint8_t*)>(at(calls.getter));
    auto set_getter = reinterpret_cast<void (*)(uint8_t*, size_t)>(at(calls.set_getter));
    auto copy_wanted = reinterpret_cast<uint64_t (*)(size_t, uint8_t)>(at(calls.copy_wanted));
    auto new16 = reinterpret_cast<uint64_t (*)(uint64_t)>(at(calls.new16));
    auto plain_size = reinterpret_cast<uint32_t (*)(uint8_t*)>(at(calls.plain_size));
    const size_t it = size_t(item);
    // The item the title passed and its texture, alive for the call, at the
    // offsets above.
    uint32_t format = item[0xF];
    if ((format <= 0x37 && ((0x0080010000100000ull >> format) & 1) != 0) || format == 0x76) {
        format = substitute(format);
        item[0xF] = uint8_t(format);
    }
    uint8_t* texture = get<uint8_t*>(it + 0x30);
    const size_t tx = size_t(texture);
    // Block-compressed formats (BC1 to BC5, BC6H and BC7, and 121 to 124): a
    // row of blocks is four rows of pixels.
    const bool bc = uint8_t(format - 0x46) < 0xF || uint8_t(format - 0x5E) < 6 || uint8_t(format - 0x79) < 4;
    const uint32_t shift = bc ? 2 : 0;
    const uint32_t width = blocks(get<uint16_t>(it + 8), format, 0);
    const uint32_t height = blocks(get<uint16_t>(it + 0xA), format, 0);
    // Bits times width, in bytes (per row of blocks for a compressed format),
    // on 256 bytes, at least 256.
    const uint32_t row = (((bits(format) * width) >> ((shift ^ 3) & 31)) + 0xFF) & 0xFFFFFF00u;
    const uint32_t pitch = row >= 0x101 ? row : 0x100;
    put<uint32_t>(it + 0x58, pitch);
    const uint32_t depth = item[0xE] == 3 ? uint32_t(get<uint16_t>(it + 0xC)) : 1;
    put<uint32_t>(it + 0x24, depth * height * (pitch >> shift));
    put<uint64_t>(it + 0x50, 0);
    // A texture the card writes: the console's reader read its memory in
    // place, through a layout of the texture's. Here the item reads a block of
    // the layer's holding the item's level, rows in order at the item's pitch
    // (copyback item_block), through the layout of the item's description (its
    // level the first) in the plain layout: swizzle mode (byte 8) 0 and flags
    // byte 0xC without 0x10, which would force a tiled mode
    // (`tex_desc_to_d3d_desc`).
    const size_t resource = get<size_t>(tx + 0x20);
    // A failure in the test: the title's own path below.
    if (hle::guards::guard<bool>("xmem_readback_item_alloc_dest_q (card-written test)",
                         [&] { return vicious_gpu_copyback_card_written(resource) != 0; })) {
        uint64_t block[4] = {};
        uint8_t* b = reinterpret_cast<uint8_t*>(block);
        std::memcpy(b, item + 8, 14);
        b[8] = 0;
        b[0xC] = uint8_t(b[0xC] & ~0x10);
        b[0xE] = uint8_t(texture[0x10] & 3);
        put<uint32_t>(size_t(b) + 0x18, uint32_t(get<uint16_t>(tx + 0xE)));
        b[0x1C] = item[0x48];
        const size_t layout = getter(b);
        set_getter(item, layout);
        return guard_replaced<uint64_t>("xmem_readback_item_alloc_dest_q (the layer's block)",
                                        [&] { return vicious_app_copyback_item_block(it, resource, layout); });
    }
    // The getter's block: the texture's descriptor (its first 14 bytes), the
    // memory flags' low two bits, the item's mip (eight bytes), the bind
    // flags, the kind. The title leaves byte 15 and the last three as its
    // stack held them; here they are 0.
    uint64_t block[4] = {};
    uint8_t* b = reinterpret_cast<uint8_t*>(block);
    put<uint64_t>(size_t(b), get<uint64_t>(tx + 0x38));
    put<uint64_t>(size_t(b) + 6, get<uint64_t>(tx + 0x3E));
    b[0xE] = uint8_t(texture[0x10] & 3);
    put<uint64_t>(size_t(b) + 0x10, get<uint64_t>(it + 0x40));
    put<uint32_t>(size_t(b) + 0x18, uint32_t(get<uint16_t>(tx + 0xE)));
    b[0x1C] = item[0x48];
    set_getter(item, getter(b));
    uint64_t memory = get<uint64_t>(tx + 0x18);
    if (memory == 0) {
        // The resource's GPU address (its vtable's +88).
        size_t* object = get<size_t*>(tx + 0x20);
        const size_t* vtable = reinterpret_cast<const size_t*>(*object);
        auto gpu_address = reinterpret_cast<uint64_t (*)(size_t*)>(vtable[11]);
        memory = gpu_address(object);
    }
    const uint32_t bytes = uint32_t(get<uint16_t>(tx + 0xC) & 0xFFF) * get<uint32_t>(tx + 8);
    if (copy_wanted(get<size_t>(tx + 0x30), texture[0x44]) != 0) {
        memory = new16(uint64_t(bytes));
        put<uint64_t>(it + 0x50, memory);
    }
    put<uint64_t>(it + 0x18, memory);
    const uint32_t size = bytes != 0 ? bytes : plain_size(item + 8);
    put<uint32_t>(it + 0x24, size);
    return uint64_t(size);
}

}  // namespace

// Replaces the streaming pager's entry points in the image at `base` with the
// layer's allocator (the pager). All or none: every entry is compared before
// the first is written. The layer serves streamed memory only through the
// allocator, so a build with no table, or an image whose entries are not the
// code the table names, is an error that stops the run. Call before the title
// runs, and before streamed_final, which follows it. `budget`: the pool
// budget the launch asked for in the title's place, in bytes, 0 for none
// (the pager's lower_budget). Empty, or the error's text.
std::string stream_pager(std::string_view blake3_hex, uintptr_t base, uint64_t budget) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->stream_pager.some)
        return "no table of the streaming pager's entry points for this build (stream pager): the layer serves "
               "streamed memory only through its allocator in the pager's place";
    const vicious_game_hooks_stream_pager& p = hooks->stream_pager.value;
    struct Replacement {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
    };
    const Replacement replacements[5] = {
        {"xmem_pager_init", &p.init, reinterpret_cast<uintptr_t>(&pager_init)},
        {"xmem_pager_alloc_resource_map", &p.alloc_map, reinterpret_cast<uintptr_t>(&pager_alloc_map)},
        {"xmem_pager_free_resource_map", &p.free_map, reinterpret_cast<uintptr_t>(&pager_free_map)},
        {"xmem_pager_span_encode", &p.span_encode, reinterpret_cast<uintptr_t>(&pager_span_encode)},
        {"xmem_readback_item_alloc_dest_q", &p.readback_dest, reinterpret_cast<uintptr_t>(&readback_dest)},
    };
    for (const Replacement& r : replacements)
        if (!entry_matches(base, *r.f))
            return std::string(r.name) + " at title+" + hex(r.f->rva) +
                   " is not the code the table names (stream pager): the layer serves streamed memory only "
                   "through its allocator in the pager's place";
    if (!PAGER_SET.load(std::memory_order_acquire)) {
        PAGER = PagerGlobals{base + p.window_a,    base + p.window_size,      base + p.window_b,
                             base + p.prereserved, base + p.prereserved_size, p.readback_calls, base};
        PAGER_SET.store(true, std::memory_order_release);
    }
    const vicious_gpu_pager_title title{base + p.lock,   base + p.lock_fn, base + p.unlock_fn,
                                        base + p.used,   base + p.budget,  base + p.starved,
                                        base + p.peak,   base + p.categories,
                                        p.pause != 0 ? base + p.pause : 0};
    vicious_gpu_pager_install(&title, vicious_hle_dstorage_destination_in_flight, budget);
    for (const Replacement& r : replacements) {
        // The table is for this exact image (its hash), mapped at `base`, its
        // entries compared above, and no title code runs yet.
        uintptr_t value = 0;
        const int32_t code = vicious_loader_replace(base + r.f->rva, r.f->entry.ptr, r.f->entry.len, r.hook, &value);
        if (code != 0) {
            // With some replaced and not all, hand-outs and releases would go
            // to two allocators: an error that stops the run before the title
            // starts.
            const std::string text = std::string(r.name) + " at title+" + hex(r.f->rva) +
                                     " not replaced after its entry was compared: " +
                                     hle::detour_error_text(code, value) +
                                     "; the pager would be half replaced (stream pager)";
            hle::log(Level::Error, TARGET, "hook: " + text);
            return text;
        }
        debug(std::string("hook: ") + r.name + " at title+" + hex(r.f->rva) + " replaced (stream pager)");
    }
    return std::string();
}

// ---- render phases ----

namespace {

// The title's function that calls a render phase, as it was; the offset of
// the phase's number in its record; and for each number the names of its
// zone on the card's rows and of its zone on the recording thread.
std::atomic<uintptr_t> PHASE_INVOKE{0};
std::atomic<size_t> PHASE_ID{0};
struct PhaseName {
    std::string card, recorded;
};
std::vector<PhaseName>* PHASE_NAMES = nullptr;

#ifdef VICIOUS_TRACY
// In place of the title's call of a render phase: the same call, with the
// phase named to the layer for as long as it records (cardzones
// title_records), and a zone on this thread.
uint64_t phase_invoke(size_t phase) {
    auto original = reinterpret_cast<uint64_t (*)(size_t)>(PHASE_INVOKE.load(std::memory_order_acquire));
    struct Named {
        vicious_tracy_zone_t zone{};
        bool open = false;
        const char* was = nullptr;
        size_t was_len = 0;
    };
    const Named named = hle::guards::guard<Named>("frame_render_phase_invoke", [&] {
        Named n;
        simsample::record_tick();
        // The title's record of the phase, which it is about to read.
        const uint32_t id = get<uint32_t>(phase + PHASE_ID.load(std::memory_order_relaxed));
        const PhaseName* name = PHASE_NAMES && id < PHASE_NAMES->size() ? &(*PHASE_NAMES)[id] : nullptr;
        const std::string_view zone = name ? std::string_view(name->recorded) : "title records a phase";
        if (vicious_tracy_connected() != 0) {
            n.zone = vicious_tracy_zone_begin_named(zone.data(), zone.size());
            n.open = true;
        }
        vicious_gpu_cardzones_title_records(name ? name->card.data() : nullptr, name ? name->card.size() : 0, &n.was,
                                            &n.was_len);
        return n;
    });
    const uint64_t result = original(phase);
    hle::guards::guard("frame_render_phase_invoke", [&] {
        const char* ignored = nullptr;
        size_t ignored_len = 0;
        vicious_gpu_cardzones_title_records(named.was, named.was_len, &ignored, &ignored_len);
        if (named.open) vicious_tracy_zone_end(named.zone);
    });
    return result;
}
#endif

}  // namespace

// In a build that is a profiler's client: detours the title's call of a
// render phase in the image at `base`, if it is a build we have it for, so the
// zones of the card's time are grouped by the phase whose work they are. Call
// before the title runs.
void render_phases(std::string_view blake3_hex, uintptr_t base) {
#ifdef VICIOUS_TRACY
    const char* without = "the zones of the card's time are not grouped by the title's phases";
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->render_phases.some) {
        warn(std::string("hook: none for this build (render phases): ") + without);
        return;
    }
    const vicious_game_hooks_render_phases& phases = hooks->render_phases.value;
    PHASE_ID.store(phases.id, std::memory_order_relaxed);
    if (!PHASE_NAMES) {
        // Kept for the run: the card's rows hold the names as they are.
        auto* names = new std::vector<PhaseName>(256);
        for (uint32_t id = 0; id < 256; ++id) {
            std::string text = "phase " + std::to_string(id);
            for (size_t i = 0; i < phases.names.len; ++i)
                if (phases.names.ptr[i].v0 == id) {
                    text += ": " + std::string(phases.names.ptr[i].v1.ptr, phases.names.ptr[i].v1.len);
                    break;
                }
            (*names)[id] = PhaseName{text, "title records " + text};
        }
        PHASE_NAMES = names;
    }
    const vicious_game_hooks_function& f = phases.invoke;
    // The table is for this exact image (its hash), mapped at `base`, and no
    // title code runs yet.
    const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&phase_invoke), PHASE_INVOKE);
    if (e.empty())
        debug("hook: frame_render_phase_invoke at title+" + hex(f.rva) + " (render phases)");
    else
        warn("hook: frame_render_phase_invoke at title+" + hex(f.rva) + " not placed: " + e + "; " + without +
             " (render phases)");
#else
    (void)blake3_hex;
    (void)base;
#endif
}

namespace {

// `frame_render_phases_create` as it was.
std::atomic<uintptr_t> PHASES_CREATE{0};

// In place of `frame_render_phases_create()`: the function, which ends with
// the title's own wait for all its pipeline jobs, then the layer's note that
// the phases are built (the pipeline's render_phases_built); the title is not
// held for host pipelines.
uint64_t phases_created() {
    auto original = reinterpret_cast<uint64_t (*)()>(PHASES_CREATE.load(std::memory_order_acquire));
    const uint64_t result = original();
    hle::guards::guard("frame_render_phases_create", [] { vicious_gpu_pipeline_render_phases_built(); });
    return result;
}

}  // namespace

// Detours the routine that builds the title's render phases in the image at
// `base`, if it is a build we have it for: the title then waits there for the
// host pipelines too, and its world does not start before they are made.
// Call before the title runs.
void render_phases_create(std::string_view blake3_hex, uintptr_t base) {
    const char* without = "a first run's world starts while its pipelines are still being made";
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->render_phases_create.some) {
        warn(std::string("hook: none for this build (frame_render_phases_create): ") + without);
        return;
    }
    const vicious_game_hooks_function& f = hooks->render_phases_create.value;
    // The table is for this exact image (its hash), mapped at `base`, and no
    // title code runs yet.
    const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&phases_created), PHASES_CREATE);
    if (e.empty())
        debug("hook: frame_render_phases_create at title+" + hex(f.rva) + " (held until every pipeline is made)");
    else
        warn("hook: frame_render_phases_create at title+" + hex(f.rva) + " not placed: " + e + "; " + without);
}

// ---- Reflex and frame ahead ----

namespace {

// `frame_game_state_ingame_tick_q` and `frame_post_frame_token` as they were.
std::atomic<uintptr_t> INGAME_TICK{0};
std::atomic<uintptr_t> POST_FRAME_TOKEN{0};

// In place of `frame_game_state_ingame_tick_q(state)`: the function, between
// the driver's sleep with the start of a frame's simulation and that
// simulation's end (cpp\gpu\present\reflex.cpp).
size_t ingame_ticking(size_t state) {
    auto original = reinterpret_cast<size_t (*)(size_t)>(INGAME_TICK.load(std::memory_order_acquire));
    hle::guards::guard("frame_game_state_ingame_tick_q", [] { vicious_gpu_reflex_tick_begin(); });
    // The thread the update-thread sampler looks at (cpp\app\simsample.cpp).
    simsample::tick();
    // The call times' game tick (VICIOUS_CALL_TIMES).
    core::calltimes::tick(true);
    const size_t result = original(state);
    core::calltimes::tick(false);
    hle::guards::guard("frame_game_state_ingame_tick_q", [] { vicious_gpu_reflex_tick_end(); });
    return result;
}

// In place of `frame_post_frame_token(token)`, which the render thread calls
// as it begins a frame: the frame takes its number (cpp\gpu\present\reflex.cpp),
// a change of upscaler not yet taken asks for the title's frame reset
// (cpp\gpu\present\dlss.cpp), then the function, which posts the item the
// submit thread runs.
uint64_t frame_token_posting(uint64_t token) {
    auto original = reinterpret_cast<uint64_t (*)(uint64_t)>(POST_FRAME_TOKEN.load(std::memory_order_acquire));
    hle::guards::guard("frame_post_frame_token", [&] {
        vicious_gpu_reflex_frame_posted(token);
        vicious_gpu_dlss_render_frame_begins();
    });
    return original(token);
}

// VICIOUS_FRAME_AHEAD (the queue's ahead): the render thread's frame-end wait.
// Offsets in the image of the one build the bytes below are checked against;
// nothing is placed unless the switch is set, the build is known and every
// byte matches.
//
// The loop around the wait's call in `Frame_WaitPrevFrameFence`
// (0x142474740), from 0x142474799, ending in the call itself.
constexpr size_t AHEAD_LOOP = 0x02474799;
constexpr uint8_t AHEAD_LOOP_BYTES[22] = {
    0x89, 0xf8,                    // mov eax, edi
    0x83, 0xe0, 0x01,              // and eax, 1
    0x48, 0x8b, 0x0c, 0xc3,        // mov rcx, [rbx+rax*8]
    0x48, 0x83, 0xf9, 0xff,        // cmp rcx, -1
    0x74, 0x07,                    // jz +7
    0xb2, 0x01,                    // mov dl, 1
    0xe8, 0xa1, 0xc2, 0xb3, 0x02,  // call Gfx_FenceWaitTagged
};
// `call Gfx_FenceWaitTagged` (0x144fb0a50) at 0x1424747aa.
constexpr size_t AHEAD_WAIT_CALL = 0x024747aa;
constexpr uint8_t AHEAD_WAIT_CALL_BYTES[5] = {0xe8, 0xa1, 0xc2, 0xb3, 0x02};
constexpr size_t AHEAD_WAIT = 0x04fb0a50;
// `Gfx_FenceWaitTagged`'s entry: `mov rax, rcx; mov r8d, edx`.
constexpr uint8_t AHEAD_WAIT_PROLOGUE[6] = {0x48, 0x89, 0xc8, 0x41, 0x89, 0xd0};
// `Frame_RenderEndOfFrame`'s call of `Frame_WaitPrevFrameFence`: `mov rcx,
// [rsi]; call 0x142474740; mov r15d, 1`, from 0x1424848bd.
constexpr size_t AHEAD_ARM_FROM = 0x024848bd;
constexpr uint8_t AHEAD_ARM_BYTES[14] = {0x48, 0x8B, 0x0E, 0xE8, 0x7B, 0xFE, 0xFE,
                                         0xFF, 0x41, 0xBF, 0x01, 0x00, 0x00, 0x00};
constexpr size_t AHEAD_FRAME_WAIT = 0x02474740;
// `Gfx_FenceIsComplete` (0x144dad000), the title's fence polls: `mov rax,
// rcx; mov rdx, rcx`.
constexpr size_t AHEAD_POLL = 0x04dad000;
constexpr uint8_t AHEAD_POLL_PROLOGUE[6] = {0x48, 0x89, 0xc8, 0x48, 0x89, 0xca};

// The image the frame-ahead hooks are in.
std::atomic<uintptr_t> AHEAD_BASE{0};

// In place of the call of `Gfx_FenceWaitTagged(value, 1)` in the frame-end
// loop: met early (`1` at the release point), else the title's wait.
uint64_t ahead_frame_end_wait(uint64_t value, uint32_t flag) {
    const bool early = hle::guards::guard<bool>("Frame_WaitPrevFrameFence (VICIOUS_FRAME_AHEAD)",
                                        [&] { return vicious_gpu_ahead_frame_end(value) != 0; });
    uint64_t result = 0;
    if (!early) {
        // The title's function at the address its call named (bytes checked at
        // the install), called as the title called it.
        auto original = reinterpret_cast<uint64_t (*)(uint64_t, uint32_t)>(AHEAD_BASE.load(std::memory_order_acquire) +
                                                                          AHEAD_WAIT);
        vicious_gpu_ahead_our_wait(1);
        result = original(value, flag);
        vicious_gpu_ahead_our_wait(0);
    }
    hle::guards::guard("Frame_WaitPrevFrameFence (VICIOUS_FRAME_AHEAD)",
               [&] { vicious_gpu_ahead_frame_end_returned(value, early ? 1 : 0); });
    return result;
}

// Before `Frame_RenderEndOfFrame` calls `Frame_WaitPrevFrameFence(rcx)`: the
// frame end that may be met early.
void ahead_armed(vicious_loader_regs_t* regs) {
    const uint64_t param = regs->rcx;
    hle::guards::guard("Frame_RenderEndOfFrame (VICIOUS_FRAME_AHEAD)", [&] { vicious_gpu_ahead_armed(param); });
}

// At `Gfx_FenceWaitTagged`'s entry: a wait other than the frame end's.
void ahead_other_wait(vicious_loader_regs_t* regs) {
    const uint64_t tagged = regs->rcx;
    hle::guards::guard("Gfx_FenceWaitTagged (VICIOUS_FRAME_AHEAD)", [&] { vicious_gpu_ahead_other_read(0, tagged); });
}

// At `Gfx_FenceIsComplete`'s entry: a poll of a fence value.
void ahead_other_poll(vicious_loader_regs_t* regs) {
    const uint64_t tagged = regs->rcx;
    hle::guards::guard("Gfx_FenceIsComplete (VICIOUS_FRAME_AHEAD)", [&] { vicious_gpu_ahead_other_read(1, tagged); });
}

std::string loader_error(const vicious_loader_error_t& e) {
    return hle::loader_error_text(e.text, e.len, e.os_error);
}

// With VICIOUS_FRAME_AHEAD set: hooks the render thread's frame-end wait (its
// call replaced, its one caller from the frame end armed) and, to count the
// title's other reads of its present fence, the entries of the fence wait and
// the fence poll. Each place's bytes are checked first; the frame-end pair
// goes in together or `1` releases nothing. Call before the title runs.
void frame_ahead(std::string_view blake3_hex, uintptr_t base) {
    if (vicious_gpu_ahead_mode() == 0) return;
    if (!hooks_for(blake3_hex)) {
        warn("frame ahead (VICIOUS_FRAME_AHEAD): not a build known here; nothing placed");
        vicious_gpu_ahead_frame_end_hooked(0);
        return;
    }
    // The known build's image, mapped at `base` (its hash checked), read
    // before any title code runs.
    auto holds = [&](size_t at, const uint8_t* expected, size_t len) {
        return std::memcmp(reinterpret_cast<const void*>(base + at), expected, len) == 0;
    };
    AHEAD_BASE.store(base, std::memory_order_release);
    vicious_gpu_ahead_image(base);
    // The two counting hooks first: the frame end's own call of the wait then
    // goes through the wait's entry too (told apart by our_wait).
    struct Counting {
        const char* name;
        size_t at;
        const uint8_t* prologue;
        void (*routine)(vicious_loader_regs_t*);
    };
    const Counting counting[2] = {
        {"Gfx_FenceWaitTagged", AHEAD_WAIT, AHEAD_WAIT_PROLOGUE, &ahead_other_wait},
        {"Gfx_FenceIsComplete", AHEAD_POLL, AHEAD_POLL_PROLOGUE, &ahead_other_poll},
    };
    for (const Counting& c : counting) {
        // As above; the prologue is checked there.
        vicious_loader_error_t error{};
        if (vicious_loader_hook_entry(base + c.at, c.prologue, 6, reinterpret_cast<uintptr_t>(c.routine), &error) == 0)
            debug(std::string("hook: ") + c.name + " at title+" + hex(c.at) +
                  " (VICIOUS_FRAME_AHEAD: the title's other fence reads counted)");
        else
            warn(std::string("hook: ") + c.name + " at title+" + hex(c.at) + " not placed: " + loader_error(error) +
                 "; its present-fence reads are not counted (VICIOUS_FRAME_AHEAD)");
    }
    bool frame_end = false;
    if (holds(AHEAD_LOOP, AHEAD_LOOP_BYTES, sizeof AHEAD_LOOP_BYTES) &&
        holds(AHEAD_ARM_FROM, AHEAD_ARM_BYTES, sizeof AHEAD_ARM_BYTES)) {
        // As above; the five bytes are checked there.
        uintptr_t value = 0;
        const int32_t code = vicious_loader_call_site(base + AHEAD_WAIT_CALL, AHEAD_WAIT_CALL_BYTES,
                                                      reinterpret_cast<uintptr_t>(&ahead_frame_end_wait), &value);
        if (code == 0) {
            // As above; the call is checked there.
            vicious_loader_error_t error{};
            if (vicious_loader_redirect_call(base + AHEAD_ARM_FROM + 3, base + AHEAD_FRAME_WAIT,
                                             reinterpret_cast<uintptr_t>(&ahead_armed), &error) == 0)
                frame_end = true;
            else
                // The wait is replaced and never armed: every wait is the title's.
                warn("frame ahead (VICIOUS_FRAME_AHEAD): the frame end's call of its wait not hooked: " +
                     loader_error(error) + "; nothing is measured or released");
        } else {
            warn("frame ahead (VICIOUS_FRAME_AHEAD): the frame-end wait's call not replaced: " +
                 hle::detour_error_text(code, value) + "; nothing is measured or released");
        }
    } else {
        warn("frame ahead (VICIOUS_FRAME_AHEAD): the frame-end wait's bytes are not those known; nothing placed there");
    }
    vicious_gpu_ahead_frame_end_hooked(frame_end ? 1 : 0);
    info(std::string("frame ahead (VICIOUS_FRAME_AHEAD): the render thread's frame-end wait ") +
         (frame_end ? "hooked" : "not hooked") + " frame_end=" + (frame_end ? "true" : "false"));
}

}  // namespace

// ---- the title's fence wait (VICIOUS_FENCE_WAIT) ----

namespace {

std::atomic<uintptr_t> FENCE_WAIT{0};
uintptr_t FENCE_DEFAULT_COMPARE = 0;
std::atomic<uint64_t> FENCE_COUNTS[6];  // at once, spun, woken, timed out then reached, timeouts, the title's own

struct FenceDesc {
    uintptr_t context;
    uintptr_t compare;
};

// A missed wake costs at most this (each fence move wakes its waiters).
constexpr uint32_t FENCE_WAIT_TIMEOUT_MS = 25;

// The title's comparison: reached unless the difference's bit 55 is set.
bool fence_reached(uint64_t observed, uint64_t expected) { return ((observed - expected) & 0x0080000000000000ull) == 0; }

void fence_wait_counted(size_t i) {
    const uint64_t n = FENCE_COUNTS[i].fetch_add(1, std::memory_order_relaxed) + 1;
    if (i == 2 || i == 3) {
        if (n == 1 || (n >= 64 && (n & (n - 1)) == 0))
            info("hook: the title's fence wait (VICIOUS_FENCE_WAIT) at_once=" +
                 std::to_string(FENCE_COUNTS[0].load(std::memory_order_relaxed)) +
                 " spun=" + std::to_string(FENCE_COUNTS[1].load(std::memory_order_relaxed)) +
                 " woken=" + std::to_string(FENCE_COUNTS[2].load(std::memory_order_relaxed)) +
                 " after_timeout=" + std::to_string(FENCE_COUNTS[3].load(std::memory_order_relaxed)) +
                 " timeouts=" + std::to_string(FENCE_COUNTS[4].load(std::memory_order_relaxed)) +
                 " the_titles_own=" + std::to_string(FENCE_COUNTS[5].load(std::memory_order_relaxed)));
    }
}

// In place of the title's fence wait, which spins on the fence's value: the
// value is read at once, then spun on 64 times, then waited for on its
// address (woken by each move of the fence, 25 ms at most a wait). A call
// with another compare function, a context, or a fence whose value is not
// an aligned address of ours runs the title's own.
void fence_waiting(const void* obj, uint64_t expected, const FenceDesc* desc, uint8_t mode) {
    auto title_own = [&] {
        fence_wait_counted(5);
        using Original = void (*)(const void*, uint64_t, const FenceDesc*, uint8_t);
        reinterpret_cast<Original>(FENCE_WAIT.load(std::memory_order_acquire))(obj, expected, desc, mode);
    };
    if (!obj || !desc || desc->context != 0 || desc->compare != FENCE_DEFAULT_COMPARE) return title_own();
    // The fence's address method, slot 12 (0x60).
    using Address = uint64_t (*)(const void*);
    const auto* vtable = *static_cast<const uintptr_t* const*>(obj);
    const uint64_t addr = reinterpret_cast<Address>(vtable[12])(obj);
    if (addr == 0 || (addr & 7) != 0) return title_own();
    const auto* value = reinterpret_cast<const std::atomic<uint64_t>*>(uintptr_t(addr));
    uint64_t observed = value->load(std::memory_order_acquire);
    if (observed == UINT64_MAX) return title_own();
    if (fence_reached(observed, expected)) return fence_wait_counted(0);
    for (int i = 0; i < 64; i++) {
        _mm_pause();
        observed = value->load(std::memory_order_acquire);
        if (observed == UINT64_MAX) return title_own();
        if (fence_reached(observed, expected)) return fence_wait_counted(1);
    }
    for (;;) {
        const int32_t waited = vicious_gpu_fence_wait_address(value, observed, FENCE_WAIT_TIMEOUT_MS);
        if (waited < 0) return title_own();
        const bool woken = waited != 0;
        observed = value->load(std::memory_order_acquire);
        if (observed == UINT64_MAX) return title_own();
        if (fence_reached(observed, expected)) return fence_wait_counted(woken ? 2 : 3);
        if (!woken) FENCE_COUNTS[4].fetch_add(1, std::memory_order_relaxed);
    }
}

// VICIOUS_FENCE_WAIT (on unless `0`): the title's fence wait detoured to
// `fence_waiting`, in a build we have it for.
void fence_wait_hook(std::string_view blake3_hex, uintptr_t base) {
    const auto v = hle::env_trimmed("VICIOUS_FENCE_WAIT");
    const bool on = !v || *v != "0";
    info(std::string("hook: the title's fence wait waits on the fence value's address, not by spinning "
                     "(VICIOUS_FENCE_WAIT) on=") +
         (on ? "true" : "false"));
    if (!on) return;
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->fence_wait.some || !hooks->fence_default_compare.some ||
        !vicious_gpu_fence_address_waits()) {
        warn("hook: none for this build (the title's fence wait): it spins as before");
        return;
    }
    FENCE_DEFAULT_COMPARE = base + hooks->fence_default_compare.value;
    const vicious_game_hooks_function& f = hooks->fence_wait.value;
    const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&fence_waiting), FENCE_WAIT);
    if (e.empty()) {
        info("hook: the title's fence wait at title+" + hex(f.rva) + " (VICIOUS_FENCE_WAIT)");
    } else {
        warn("hook: the title's fence wait at title+" + hex(f.rva) + " not placed: " + e + "; it spins as before");
    }
}

}  // namespace

// Detours the title's in-game tick and its render thread's posting of a
// frame's token item in the image at `base`, if it is a build we have them
// for: the driver's low latency mode then decides when a frame's simulation
// starts, the frame's number goes with it to its present, and the render
// thread's frame begin is where the upscaler asks for a frame reset (the
// third place, the frame heaps' flip, is a heap event's hook). Call before the
// title runs.
void reflex(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    struct Place {
        const char* name;
        const vicious_game_opt_hooks_function* function;
        uintptr_t replacement;
        std::atomic<uintptr_t>* original;
        const char* without;
    };
    const Place places[2] = {
        {"frame_game_state_ingame_tick_q", hooks ? &hooks->ingame_tick : nullptr,
         reinterpret_cast<uintptr_t>(&ingame_ticking), &INGAME_TICK,
         "Reflex's markers have no simulation and its sleep is not called"},
        {"frame_post_frame_token", hooks ? &hooks->post_frame_token : nullptr,
         reinterpret_cast<uintptr_t>(&frame_token_posting), &POST_FRAME_TOKEN,
         "no present carries its tick's frame number, and a change of upscaler waits for the next start"},
    };
    for (const Place& p : places) {
        if (!p.function || !p.function->some) {
            warn(std::string("hook: none for this build (") + p.name + "): " + p.without);
            continue;
        }
        const vicious_game_hooks_function& f = p.function->value;
        // The table is for this exact image (its hash), mapped at `base`, and
        // no title code runs yet.
        const std::string e = detour(base, f, p.replacement, *p.original);
        if (e.empty()) {
            debug(std::string("hook: ") + p.name + " at title+" + hex(f.rva) + " (Reflex)");
            if (p.original == &POST_FRAME_TOKEN) vicious_gpu_dlss_render_thread_hooked();
        } else {
            warn(std::string("hook: ") + p.name + " at title+" + hex(f.rva) + " not placed: " + e + "; " + p.without);
        }
    }
    frame_ahead(blake3_hex, base);
    fence_wait_hook(blake3_hex, base);
}

// ---- part 2: the write-combined heap ----

namespace {

// A failure caught in our part of hook `name`: `fallback` stands for it when
// the hook may fall back to the title's behaviour.
template <class R, class F>
R guard_or(const char* name, R fallback, F&& f) {
    try {
        return f();
    } catch (const std::exception& e) {
        if (!hle::guards::caught(name, e.what(), true)) throw;
    } catch (...) {
        if (!hle::guards::caught(name, "(not a text)", true)) throw;
    }
    return fallback;
}

// The title's functions as they were, for the write-combined heap's detours
// below.
#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uintptr_t> RING_LOCK{0};
#endif
std::atomic<uintptr_t> TEX_UNLOCK{0};
std::atomic<uintptr_t> RELEASE_PARTS{0};
std::atomic<uintptr_t> RING_FILL{0};
std::atomic<uintptr_t> BUFFER_RELEASE{0};
// The functions that make rings whose members are taken, as they were.
std::array<std::atomic<uintptr_t>, 4> TAKEN_RINGS{};
// The functions that make rings whose members are buffer objects, as they
// were.
std::array<std::atomic<uintptr_t>, 1> OBJECT_RINGS{};
#ifdef VICIOUS_DIAGNOSTICS
// The open-lock diagnostic's rings: where their globals are, and their
// offsets in the image (their names).
std::array<std::atomic<uintptr_t>, 2> WATCHED_GLOBALS{};
std::array<std::atomic<uintptr_t>, 2> WATCHED_NAMES{};
#endif

// A title buffer's fields the write-combined heap's events need, as the
// table's WcHeapWrites lays them out, and its bind flags (+0xE, two bytes)
// for the diagnostics. `resource` is a resource object the title passed to
// one of its functions, alive for the call.
vicious_gpu_wcheap_resource resource_at(size_t resource) {
    const size_t count = get<uint32_t>(resource + 8);
    const size_t stride = get<uint16_t>(resource + 0xC) & 0xFFF;
    vicious_gpu_wcheap_resource r{};
    r.mem_flags = get<uint16_t>(resource + 0x10);
    r.bind = get<uint16_t>(resource + 0xE);
    r.memory = size_t(get<uint64_t>(resource + 0x18));
    r.len = count * stride;
    return r;
}

// A title lock as it is now (`rage_tex_lock`). `lock` is a lock the title
// passed to one of its functions, alive for the call; its resource, if not
// null, is alive too.
vicious_gpu_wcheap_lock lock_at(size_t lock) {
    const size_t resource = size_t(get<uint64_t>(lock + 0x30));
    vicious_gpu_wcheap_lock l{};
    l.ptr = size_t(get<uint64_t>(lock));
    l.size = get<uint32_t>(lock + 0x18);
    l.mode = get<uint8_t>(lock + 0x3C);
    l.has_resource = resource != 0 ? 1 : 0;
    if (resource != 0) l.resource = resource_at(resource);
    return l;
}

#ifdef VICIOUS_DIAGNOSTICS
// A ring lock that succeeded, if the ring is one the open-lock diagnostic
// watches: its member locked, its members and its counter.
void watched_ring_locked(size_t ring, size_t lock) {
    for (size_t w = 0; w < WATCHED_GLOBALS.size(); ++w) {
        const size_t global = WATCHED_GLOBALS[w].load(std::memory_order_relaxed);
        // The title's global, eight bytes in its mapped image.
        if (global == 0 || *reinterpret_cast<const volatile size_t*>(global) != ring) continue;
        // The ring the title locked and the lock it passed, alive for this
        // call (`rage_gpu_buffer_ring`: members +0, flags +0x18, counter
        // +0x20; the lock's resource +0x30; a member's memory +0x18).
        const uint8_t count = (get<uint32_t>(ring + 0x18) & 2) != 0 ? 3 : 2;
        const size_t resource = get<size_t>(lock + 0x30);
        size_t members[3] = {};
        int32_t member = -1;
        for (size_t i = 0; i < count; ++i) {
            const size_t buffer = get<size_t>(ring + 8 * i);
            if (buffer != 0) members[i] = get<size_t>(buffer + 0x18);
            if (buffer == resource) member = int32_t(i);
        }
        const uint64_t counter = get<uint64_t>(ring + 0x20);
        vicious_gpu_bufobj_rings_opened(WATCHED_NAMES[w].load(std::memory_order_relaxed), ring, member, members, count,
                                        counter);
        return;
    }
}

// In place of `gbuf_ring_lock_write(ring, lock) -> bool` (diagnostics
// builds): the function (which ends in `tex_lock`, told there), then a lock
// of a watched ring is told to the open-lock diagnostic.
uint64_t ring_locked(size_t ring, uint8_t* lock) {
    auto original = reinterpret_cast<uint64_t (*)(size_t, uint8_t*)>(RING_LOCK.load(std::memory_order_acquire));
    const uint64_t result = original(ring, lock);
    if ((result & 0xff) != 0) hle::guards::guard("gbuf_ring_lock_write", [&] { watched_ring_locked(ring, size_t(lock)); });
    return result;
}
#endif

// In place of `tex_unlock(lock)`: the end of the write window is told, then
// the function runs with the lock's mode left for the Unmap it makes (the
// texture events take it there: `tex_lock` never passes the mode to the
// API), and the mode is taken back after it.
uint64_t tex_unlocking(uint8_t* lock) {
    auto original = reinterpret_cast<uint64_t (*)(uint8_t*)>(TEX_UNLOCK.load(std::memory_order_acquire));
    hle::guards::guard("tex_unlock", [&] {
        const vicious_gpu_wcheap_lock l = lock_at(size_t(lock));
        vicious_gpu_wcheap_unlocking(&l);
        vicious_gpu_texevents_unlocking(l.mode);
    });
    const uint64_t result = original(lock);
    hle::guards::guard("tex_unlock", [] { vicious_gpu_texevents_unlocking(0); });
    return result;
}

// In place of `gbuf_release(buffer)`: a buffer on borrowed memory is told
// released (one that owns its memory is told by `gbuf_release_parts`, which
// this calls) and a buffer over streamed memory ended, its piece with it
// (pieces: this is where the title ends a buffer object's resource, from
// every class's destructor and for an object it makes again); then the
// function runs.
uint64_t buffer_released(const uint8_t* buffer) {
    auto original = reinterpret_cast<uint64_t (*)(const uint8_t*)>(BUFFER_RELEASE.load(std::memory_order_acquire));
    hle::guards::guard("gbuf_release", [&] {
        const vicious_gpu_wcheap_resource r = resource_at(size_t(buffer));
        vicious_gpu_pieces_ended(size_t(buffer), r.memory);
        vicious_gpu_wcheap_buffer_releasing(&r);
    });
    return original(buffer);
}

// In place of `gbuf_ring_fill(ring, flags, factory) -> bool`: the buffers
// created while it runs on this thread are ring members.
uint64_t ring_filled(uint8_t* ring, uint32_t flags, const uint8_t* factory) {
    auto original =
        reinterpret_cast<uint64_t (*)(uint8_t*, uint32_t, const uint8_t*)>(RING_FILL.load(std::memory_order_acquire));
    hle::guards::guard("gbuf_ring_fill", [] { vicious_gpu_wcheap_ring_filling(1); });
    const uint64_t result = original(ring, flags, factory);
    hle::guards::guard("gbuf_ring_fill", [] { vicious_gpu_wcheap_ring_filling(0); });
    return result;
}

// In place of function `N` of those that make rings whose members are taken
// (at most three arguments; the four argument registers are passed as
// found): the ring members made while it runs on this thread are the GPU's.
template <size_t N>
uint64_t taken_rings_made(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    auto original =
        reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(TAKEN_RINGS[N].load(std::memory_order_acquire));
    hle::guards::guard("a creation of taken rings", [] { vicious_gpu_wcheap_taken_rings_making(1); });
    const uint64_t result = original(a, b, c, d);
    hle::guards::guard("a creation of taken rings", [] { vicious_gpu_wcheap_taken_rings_making(0); });
    return result;
}

// In place of function `N` of those that make rings whose members are buffer
// objects despite their bind (at most three arguments; the four argument
// registers are passed as found): the ring members made while it runs on
// this thread are in the CPU-written class.
template <size_t N>
uint64_t object_rings_made(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    auto original =
        reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(OBJECT_RINGS[N].load(std::memory_order_acquire));
    hle::guards::guard("a creation of object rings", [] { vicious_gpu_wcheap_object_rings_making(1); });
    const uint64_t result = original(a, b, c, d);
    hle::guards::guard("a creation of object rings", [] { vicious_gpu_wcheap_object_rings_making(0); });
    return result;
}

// In place of `gbuf_release_parts(parts)`: the buffer's memory is told
// released, then the function gives it back.
uint64_t buffer_parts_released(const uint8_t* parts) {
    auto original = reinterpret_cast<uint64_t (*)(const uint8_t*)>(RELEASE_PARTS.load(std::memory_order_acquire));
    hle::guards::guard("gbuf_release_parts", [&] {
        // The parts record the title passed, alive for this call.
        vicious_gpu_wcheap_released(size_t(get<uint64_t>(size_t(parts) + 0x18)), parts[0x10]);
    });
    return original(parts);
}

}  // namespace

// Detours the write-combined heap's write windows (`gbuf_ring_lock_write`,
// `tex_unlock`) and its buffers' release in the image at `base`, if it is a
// build we have them for, and has the replacements of `tex_lock` and
// `gbuf_create_resource` tell their events (pieces): what they say makes
// buffers there final for the host copies (wcheap). Call before the title
// runs.
void wcheap_final(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->wcheap.some) {
        warn("hook: none for this build (write-combined heap): nothing in the write-combined heap is final");
        return;
    }
    const vicious_game_hooks_wc_heap_writes& writes = hooks->wcheap.value;
    // The ends first: the release (without it a range would stay final over
    // memory handed to another owner), the unlock, then the lock's event and
    // the ring fill, then the creation's event. A failure leaves the rest
    // unplaced, and what is placed makes nothing final without what follows
    // it. The ring fill goes before the creation's event: without it a ring
    // member could not be told apart from a buffer the GPU is given, and no
    // creation is seen.
    struct Detour {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
        std::atomic<uintptr_t>* original;
    };
    const Detour detours[3] = {
        {"gbuf_release_parts", &writes.release, reinterpret_cast<uintptr_t>(&buffer_parts_released), &RELEASE_PARTS},
        {"tex_unlock", &writes.unlock, reinterpret_cast<uintptr_t>(&tex_unlocking), &TEX_UNLOCK},
        {"gbuf_ring_fill", &writes.ring_fill, reinterpret_cast<uintptr_t>(&ring_filled), &RING_FILL},
    };
    for (size_t i = 0; i < 3; ++i) {
        const Detour& d = detours[i];
        // The table is for this exact image (its hash), mapped at `base`, and
        // no title code runs yet.
        const std::string e = detour(base, *d.f, d.hook, *d.original);
        if (!e.empty()) {
            warn(std::string("hook: ") + d.name + " at title+" + hex(d.f->rva) + " not placed: " + e +
                 "; the hooks after it are not placed (write-combined heap)");
            if (i == 2) vicious_app_pieces_wcheap_hooked(0);
            return;
        }
        debug(std::string("hook: ") + d.name + " at title+" + hex(d.f->rva) + " (write-combined heap)");
    }
    vicious_app_pieces_wcheap_hooked(1);
    // The rings whose members are taken: without a hook its rings' members
    // are mirrored ring members, as every other ring's.
    const uintptr_t taken[4] = {
        reinterpret_cast<uintptr_t>(&taken_rings_made<0>), reinterpret_cast<uintptr_t>(&taken_rings_made<1>),
        reinterpret_cast<uintptr_t>(&taken_rings_made<2>), reinterpret_cast<uintptr_t>(&taken_rings_made<3>)};
    for (size_t i = 0; i < 4; ++i) {
        const vicious_game_hooks_function& f = writes.taken_rings[i];
        const std::string e = detour(base, f, taken[i], TAKEN_RINGS[i]);
        if (e.empty())
            debug("hook: a creation of taken rings at title+" + hex(f.rva) + " (write-combined heap)");
        else
            warn("hook: a creation of taken rings at title+" + hex(f.rva) + " not placed: " + e +
                 "; its rings' members are mirrored (write-combined heap)");
    }
    // The rings whose members are buffer objects: without a hook its rings'
    // members are mirrored ring members, as every other ring's with a
    // copy-destination bind.
    {
        const vicious_game_hooks_function& f = writes.object_rings[0];
        const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&object_rings_made<0>), OBJECT_RINGS[0]);
        if (e.empty())
            debug("hook: a creation of object rings at title+" + hex(f.rva) + " (write-combined heap)");
        else
            warn("hook: a creation of object rings at title+" + hex(f.rva) + " not placed: " + e +
                 "; its rings' members are mirrored (write-combined heap)");
    }
#ifdef VICIOUS_DIAGNOSTICS
    // The open-lock diagnostic's rings and its detour of the ring lock.
    {
        const vicious_game_hooks_watched_rings& watched = writes.watched_rings;
        for (size_t i = 0; i < WATCHED_GLOBALS.size() && i < watched.rings.len; ++i) {
            WATCHED_GLOBALS[i].store(base + watched.rings.ptr[i], std::memory_order_relaxed);
            WATCHED_NAMES[i].store(watched.rings.ptr[i], std::memory_order_relaxed);
        }
        const uint32_t index = vicious_loader_title_tls_index();
        vicious_gpu_ring_watch watch{};
        watch.has_tls = index != UINT32_MAX ? 1 : 0;
        watch.tls_index = index != UINT32_MAX ? index : 0;
        watch.flags_at = watched.thread_flags;
        watch.flags_mask = watched.thread_mask;
        watch.live_counter = base + watched.live_counter;
        watch.snapshot_counter = base + watched.snapshot_counter;
        vicious_gpu_bufobj_rings_watch(&watch);
        const vicious_game_hooks_function& f = writes.ring_lock;
        const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&ring_locked), RING_LOCK);
        if (e.empty())
            debug("hook: gbuf_ring_lock_write at title+" + hex(f.rva) + " (write-combined heap, diagnostics)");
        else
            debug("hook: gbuf_ring_lock_write at title+" + hex(f.rva) + " not placed: " + e +
                  "; the watched rings' line is empty (write-combined heap, diagnostics)");
    }
#endif
    // The release of a buffer on borrowed memory: without it no such buffer
    // is registered (wcheap created_borrowed), and a piece ends only when its
    // object is made again or the allocator takes its memory back (so too
    // where a failure above left this unplaced).
    const vicious_game_hooks_function& f = writes.buffer_release;
    const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&buffer_released), BUFFER_RELEASE);
    if (e.empty()) {
        vicious_gpu_wcheap_borrowed_releases_seen();
        debug("hook: gbuf_release at title+" + hex(f.rva) + " (write-combined heap; a piece's end)");
    } else {
        warn("hook: gbuf_release at title+" + hex(f.rva) + " not placed: " + e +
             "; no buffer on borrowed memory is registered (write-combined heap), and no piece ends with its "
             "buffer object");
    }
}

// ---- the upscaler and frame generation's camera ----

namespace {

// The title's upscaler pick as it was, and where its caps are.
std::atomic<uintptr_t> PICK_MODE{0};
std::atomic<uintptr_t> UPSCALER_CAPS{0};

// In place of `frame_upscaler_pick_mode() -> u32`: the function itself, then
// where it picked the title's own upscaler (6) on a device that is not a
// Series S, FidelityFX (7) under the same condition on the caps as its
// Series S branch (0x40), read after the call (it fills them on first use),
// while the settings have DLSS as the title last took them
// (cpp\gpu\present\dlss.cpp). FidelityFX is then answered by DLSS.
uint32_t upscaler_mode_picked() {
    auto original = reinterpret_cast<uint32_t (*)()>(PICK_MODE.load(std::memory_order_acquire));
    const uint32_t picked = original();
    // On a failure, the title's own pick.
    return guard_or<uint32_t>("frame_upscaler_pick_mode", picked, [&] {
        // The title's global, a byte in its mapped image.
        const uint8_t caps = *reinterpret_cast<const volatile uint8_t*>(UPSCALER_CAPS.load(std::memory_order_relaxed));
        const uint32_t answered = picked == 6 && (caps & 0x40) != 0 && vicious_gpu_dlss_answers() != 0 ? 7 : picked;
        vicious_gpu_dlss_mode_picked(picked, answered);
        return answered;
    });
}

// The title's viewport records, as addresses (camera_source).
struct Viewports {
    vicious_game_hooks_viewports v;
    size_t base;
    uint32_t tls_index;
};
Viewports VIEWPORTS{};
std::atomic<bool> VIEWPORTS_SET{false};

// The camera of the frame the calling thread draws, from the title's
// viewport record: the one `pass_postfx_chain_q` takes its upscaler's planes
// and field of view from, picked as it picks it (by the thread's flags): its
// camera matrix and its near and far distance, vertical field of view in
// degrees and aspect. For frame generation (cpp\gpu\present\dlssfg.cpp),
// which checks it against the dispatch. 1 and the camera at `out`, 0 if
// there is none.
int32_t dlssfg_camera(vicious_gpu_dlssfg_camera_t* out) {
    if (!VIEWPORTS_SET.load(std::memory_order_acquire)) return 0;
    const Viewports& vp = VIEWPORTS;
    const vicious_game_hooks_viewports& v = vp.v;
    // The TEB's pointer to the calling thread's TLS array.
    const size_t array = size_t(__readgsqword(0x58));
    if (array == 0) return 0;
    // The thread's TLS array and, if the thread has one, the title's static
    // block in it (the dispatch is recorded by a thread of the title's); the
    // title's globals in its mapped image, the index bounded so that the
    // record read is inside it.
    const size_t block = *reinterpret_cast<const size_t*>(array + 8 * size_t(vp.tls_index));
    if (block == 0) return 0;
    const uint32_t flags = get<uint32_t>(block + v.thread_flags);
    const int32_t index =
        *reinterpret_cast<const volatile int32_t*>(vp.base + v.index[(flags & v.thread_mask) != 0 ? 1 : 0]);
    if (index < 0 || index >= 16) return 0;
    const size_t record = vp.base + v.table + size_t(index) * v.record;
    float all[20];
    std::memcpy(all, reinterpret_cast<const void*>(record + v.camera), 64);
    std::memcpy(all + 16, reinterpret_cast<const void*>(record + v.perspective), 16);
    std::memcpy(out->matrix, all, 64);
    out->near_plane = all[16];
    out->far_plane = all[17];
    out->fov_degrees = all[18];
    out->aspect = all[19];
    return 1;
}

// The FidelityFX object's render size and the frame reset's callback that
// sets the sizes, as they were.
std::atomic<uintptr_t> FSR_RENDER_SIZE{0};
std::atomic<uintptr_t> RESET_SIZES{0};

// In place of `frame_reset_cb_output_render_size()`: what the settings ask of
// the upscaler is taken (cpp\gpu\present\dlss.cpp), then the function itself,
// which asks the upscaler's pick and render size, as does every callback of
// the reset after it.
void reset_sizes() {
    hle::guards::guard("frame_reset_cb_output_render_size", [] { vicious_gpu_dlss_resetting(); });
    auto original = reinterpret_cast<void (*)()>(RESET_SIZES.load(std::memory_order_acquire));
    original();
}

// In place of `frame_upscaler_fsr_render_size`: the function itself, then a
// render size of ours over its results. On a device that is not a Series S
// the function gives the output size, which no state of the title renders at
// (its own upscaler renders at 0.6667 of the output on both consoles, its
// Series S branch here too) and whose render targets the title's
// write-combined heap has no room for. The render size on the path DLSS
// answers is the part of the output size the settings ask for, on the
// title's grid (cpp\gpu\present\dlss.cpp); the title's own on its consoles is
// 0.6667, DLSS Quality.
int32_t fsr_render_size(size_t fsr, int32_t* width, int32_t* height, int32_t out_width, int32_t out_height) {
    auto original = reinterpret_cast<int32_t (*)(size_t, int32_t*, int32_t*, int32_t, int32_t)>(
        FSR_RENDER_SIZE.load(std::memory_order_acquire));
    const int32_t theirs = original(fsr, width, height, out_width, out_height);
    // On a failure, the title's own sizes and result.
    struct Size {
        int32_t w = 0, h = 0;
        bool ok = false;
    };
    const Size s = hle::guards::guard<Size>("frame_upscaler_fsr_render_size", [&] {
        int32_t out[2] = {0, 0};
        vicious_gpu_dlss_render_size(out_width, out_height, out);
        return Size{out[0], out[1], true};
    });
    if (!s.ok) return theirs;
    // The two results the title's function has just written.
    *width = s.w;
    *height = s.h;
    return s.h;
}

void say_dlss_not_used(const std::string& line) {
    std::printf("dlss           not used: %s\n", line.c_str());
    std::fflush(stdout);
}

}  // namespace

// Gives frame generation the title's camera, if this build's viewport records
// are known; false if not. Call before the title runs.
bool camera_source(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->viewports.some) return false;
    const uint32_t tls_index = vicious_loader_title_tls_index();
    if (tls_index == UINT32_MAX) return false;
    if (!VIEWPORTS_SET.load(std::memory_order_acquire)) {
        VIEWPORTS = Viewports{hooks->viewports.value, base, tls_index};
        VIEWPORTS_SET.store(true, std::memory_order_release);
    }
    vicious_gpu_dlssfg_set_camera_source(&dlssfg_camera);
    return true;
}

// DLSS does not answer in this run and the title is left as it is: why, for
// the settings menu (cpp\gpu\present\dlss.cpp).
void dlss_not_used(std::string_view why) {
    vicious_gpu_dlss_not_used(reinterpret_cast<const uint8_t*>(why.data()), why.size());
}

// Detours the title's upscaler pick in the image at `base` so that the
// FidelityFX path is taken (VICIOUS_UPSCALER), and that path's render size;
// false if not placed, which leaves the pick as it was. Call before the
// title runs.
bool upscaler_mode(uintptr_t base, const vicious_game_hooks_upscaler_mode& mode) {
    UPSCALER_CAPS.store(base + mode.caps, std::memory_order_relaxed);
    // The render size first: the path is not taken without it.
    {
        const vicious_game_hooks_function& f = mode.render_size;
        // The table is for this exact image (its hash), mapped at `base`, and
        // no title code runs yet.
        const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&fsr_render_size), FSR_RENDER_SIZE);
        if (!e.empty()) {
            say_dlss_not_used("frame_upscaler_fsr_render_size at title+" + hex(f.rva) + " not placed: " + e);
            dlss_not_used("a hook of the title's upscaler was not placed");
            return false;
        }
        debug("hook: frame_upscaler_fsr_render_size at title+" + hex(f.rva) +
              " (VICIOUS_UPSCALER): the settings' part of the output size");
    }
    const vicious_game_hooks_function& f = mode.pick;
    const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&upscaler_mode_picked), PICK_MODE);
    if (!e.empty()) {
        say_dlss_not_used("frame_upscaler_pick_mode at title+" + hex(f.rva) + " not placed: " + e);
        dlss_not_used("a hook of the title's upscaler was not placed");
        return false;
    }
    debug("hook: frame_upscaler_pick_mode at title+" + hex(f.rva) +
          " (VICIOUS_UPSCALER): the FidelityFX path, answered by DLSS");
    // The frame reset last: a change of the settings while the title runs
    // needs it, the start does not.
    const vicious_game_hooks_function& r = mode.reset_sizes;
    const std::string re = detour(base, r, reinterpret_cast<uintptr_t>(&reset_sizes), RESET_SIZES);
    if (re.empty()) {
        vicious_gpu_dlss_reset_hooked(base + mode.reset_request);
        debug("hook: frame_reset_cb_output_render_size at title+" + hex(r.rva) +
              " (VICIOUS_UPSCALER): the settings' upscaler and render size taken at the title's frame reset");
    } else {
        warn("upscaler: frame_reset_cb_output_render_size at title+" + hex(r.rva) + " not placed: " + re +
             "; a change of upscaler or its render size waits for the next start");
    }
    return true;
}

// ---- host ray tracing's structure memory ----

namespace {

// `xmem_alloc_wc_256_or_break` and `xmem_free_bvh` as they were.
std::atomic<uintptr_t> BVH_ALLOC{0};
std::atomic<uintptr_t> BVH_FREE{0};

// The title's allocation, called at most once from inside the layer's.
uint64_t bvh_title_alloc(void*, uint64_t size) {
    auto original = reinterpret_cast<uint64_t (*)(uint64_t)>(BVH_ALLOC.load(std::memory_order_acquire));
    return original(size);
}

// In place of `xmem_alloc_wc_256_or_break(size)`: a host buffer's card
// address (rt block), or what the function as it was makes, a block of the
// write-combined heap. Not wrapped (VICIOUS_HOOK_CATCH): the layer's part
// calls the title's function from inside itself, and no catch may sit around
// a title call.
uint64_t bvh_alloc(uint64_t size) { return vicious_gpu_rt_block(size, &bvh_title_alloc, nullptr); }

// In place of `xmem_free_bvh(memory)`: the layer ends what it holds at the
// address (rt freed), then the function as it was gives the memory back
// unless it was a buffer of the layer's. The function returns nothing (it
// ends in jumps to the two frees, or returns what a test left in `rax`; the
// callers read in the database call it for nothing back), so 0 stands for it
// when it does not run.
uint64_t bvh_freed(uint64_t memory) {
    // On a failure the memory is not given back (it may be a buffer of the
    // layer's, which the title's free must not see): a leak, not a crash.
    if (!hle::guards::guard<bool>("xmem_free_bvh", [&] { return vicious_gpu_rt_freed(memory) != 0; })) return 0;
    auto original = reinterpret_cast<uint64_t (*)(uint64_t)>(BVH_FREE.load(std::memory_order_acquire));
    return original(memory);
}

}  // namespace

// Detours `xmem_alloc_wc_256_or_break` and `xmem_free_bvh` in the image at
// `base`, both or neither (both entries compared first), and gives the BVH
// side the structure arena's global and the allocation-failure counts. True
// when both are in place: only then may the builder's imports be hooked
// (run.cpp bvh_builder), so that the title's structure memory is the layer's
// buffers exactly when the layer builds the title's structures. Until the
// imports are hooked the detours run the functions as they were. Call before
// the title runs.
bool bvh_memory(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->bvh_alloc.some || !hooks->bvh_free.some || !hooks->bvh_arena.some) {
        warn("hook: none for this build (xmem_alloc_wc_256_or_break, xmem_free_bvh, g_mem_bvh_arena_q)");
        return false;
    }
    const vicious_game_hooks_function& alloc = hooks->bvh_alloc.value;
    const vicious_game_hooks_function& freeing = hooks->bvh_free.value;
    if (!entry_matches(base, alloc)) {
        warn("hook: xmem_alloc_wc_256_or_break at title+" + hex(alloc.rva) + " is not the code the table names");
        return false;
    }
    if (!entry_matches(base, freeing)) {
        warn("hook: xmem_free_bvh at title+" + hex(freeing.rva) + " is not the code the table names");
        return false;
    }
    vicious_gpu_bvh_arena_at(base + hooks->bvh_arena.value,
                             hooks->bvh_alloc_fail.some ? base + hooks->bvh_alloc_fail.value : 0);
    struct Placed {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
        std::atomic<uintptr_t>* original;
    };
    const Placed placed[2] = {
        {"xmem_alloc_wc_256_or_break", &alloc, reinterpret_cast<uintptr_t>(&bvh_alloc), &BVH_ALLOC},
        {"xmem_free_bvh", &freeing, reinterpret_cast<uintptr_t>(&bvh_freed), &BVH_FREE},
    };
    for (const Placed& p : placed) {
        // The table is for this exact image (its hash), mapped at `base`, its
        // entry compared above, and no title code runs yet. A detour placed
        // before the other fails runs the function as it was until the
        // imports are hooked, which they then are not.
        const std::string e = detour(base, *p.f, p.hook, *p.original);
        if (!e.empty()) {
            warn(std::string("hook: ") + p.name + " at title+" + hex(p.f->rva) + " not placed: " + e);
            return false;
        }
        debug(std::string("hook: ") + p.name + " at title+" + hex(p.f->rva) + " (host ray tracing)");
    }
    return true;
}

// ---- freed view slots, texture detail ----

namespace {

// `desc_view_pool_free` as it was.
std::atomic<uintptr_t> VIEW_POOL_FREE{0};

// In place of `desc_view_pool_free(slot)`: the layer is told that the slot is
// no texture's any more; the slot's record is made to read as no view and the
// slot is held back from the title's pool until no list in flight can name
// it, when the function as it was pushes it (slotfree); then the layer is
// told that the slot holds no view (descriptor). The function's `rax` was its
// compare-and-exchange's leftover, which no caller reads:
// `desc_view_free_slot` and `gbuf_release_parts` return nothing, and
// `desc_view_free_slot_nocheck` leaves `rax` as it came when the view has no
// slot.
uint64_t view_pool_freed(uint64_t slot) {
    // Replaced whole (the title's push comes later, from slotfree): no title
    // behaviour to fall back to halfway.
    guard_replaced<void>("desc_view_pool_free", [&] {
        vicious_gpu_descriptor_view_slot_freeing(slot);
        vicious_gpu_slotfree_defer(slot);
        vicious_gpu_descriptor_view_slot_freed(slot);
    });
    return 0;
}

// In place of `tex_stream_band_from_thresholds(d2, thresholds, n, scale)`:
// the title's band (the table's stream_band has its rule), less the levels
// the texture detail asks for, or the streaming pressure where that asks
// for more (cardmem band_drop), at least 0.
//
// The title asks for a texture's levels by band, one mip level a band, 3 the
// finest, from its distance against thresholds four times apart (two times
// in distance). So every band less k is every streamed texture asked for k
// levels coarser at every distance: the finest k levels of those near the
// camera, and as far out as their bands reach. Scaling the thresholds instead
// (the title's free-memory scale, the view's scale terms) moves the bands
// outward but leaves the nearest textures whole, and misses paths that build
// thresholds without that term or shrinks the range of entities streamed at
// all. The title drops the levels through its own jobs and sets its own
// views; a texture whose class has fewer levels is capped by the title after
// this, as before.
uint32_t stream_band(float d2, const float* thresholds, uint32_t n, float scale) {
    const float x = d2 * scale;
    // With none the title reads nothing (the pointer need not be one).
    uint32_t i = 0;
    if (n != 0) {
        i = n;
        for (uint32_t k = 0; k < n; ++k)
            if (thresholds[k] > x) {
                i = k;
                break;
            }
    }
    const uint32_t band = i >= 3 ? 0 : 3 - i;
    // On a failure, the title's band (no levels dropped).
    const uint32_t drop = hle::guards::guard<uint32_t>(
        "tex_stream_band_from_thresholds", [band] { return vicious_gpu_cardmem_band_drop(band); });
    return band > drop ? band - drop : 0;
}

}  // namespace

// Detours `desc_view_pool_free` in the image at `base`, if it is a build we
// have it for: a view slot the title frees is told to the layer, which no
// device call does. Call before the title runs.
void view_pool_free(std::string_view blake3_hex, uintptr_t base) {
    const char* without = "a freed view slot is found by the sweep of the buffer views picked by index";
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->view_pool_free.some) {
        warn(std::string("hook: none for this build (desc_view_pool_free): ") + without);
        return;
    }
    const vicious_game_hooks_function& f = hooks->view_pool_free.value;
    // The table is for this exact image (its hash), mapped at `base`, and no
    // title code runs yet.
    const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&view_pool_freed), VIEW_POOL_FREE);
    if (e.empty()) {
        vicious_gpu_slotfree_placed(VIEW_POOL_FREE.load(std::memory_order_acquire));
        debug("hook: desc_view_pool_free at title+" + hex(f.rva) + " (freed view slots, held back from the pool)");
    } else {
        warn("hook: desc_view_pool_free at title+" + hex(f.rva) + " not placed: " + e + "; " + without);
    }
}

// Replaces the title's band choice of streamed textures in the image at
// `base` (stream_band), if it is a build we have it for: the texture detail of
// the menu then takes effect. Call before the title runs.
void stream_band_choice(std::string_view blake3_hex, uintptr_t base) {
    const char* without = "the texture detail option does nothing";
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->stream_band.some) {
        warn(std::string("hook: none for this build (tex_stream_band_from_thresholds): ") + without);
        return;
    }
    const vicious_game_hooks_function& f = hooks->stream_band.value;
    // The table is for this exact image (its hash), mapped at `base`, its
    // entry compared by the call; the replacement has the function's
    // signature and no title code runs yet.
    uintptr_t value = 0;
    const int32_t code =
        vicious_loader_replace(base + f.rva, f.entry.ptr, f.entry.len, reinterpret_cast<uintptr_t>(&stream_band), &value);
    if (code == 0) {
        vicious_gpu_cardmem_texture_drop_placed();
        debug("hook: tex_stream_band_from_thresholds at title+" + hex(f.rva) + " replaced (texture detail)");
    } else {
        warn("hook: tex_stream_band_from_thresholds at title+" + hex(f.rva) + " not replaced: " +
             hle::detour_error_text(code, value) + "; " + without);
    }
}

// ---- settings, rain height range ----

namespace {

// `frame_settings_mgr_apply`, `frame_settings_mgr_update` and
// `frame_settings_mgr_needs_update` as they were.
std::atomic<uintptr_t> SETTINGS_APPLY{0};
#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uintptr_t> SETTINGS_UPDATE{0};
#endif
std::atomic<uintptr_t> SETTINGS_ASK{0};

// In place of `frame_settings_mgr_apply(manager, settings, flag)`: the
// layer's settings go into the block (the HLE's options), then the function
// applies it. Every reader of the settings reads them from the block this
// makes current.
uint64_t settings_applied(size_t manager, size_t settings, uint32_t flag) {
    // The title's settings block, 0x6F8 bytes, which it is about to read
    // whole on this thread.
    hle::guards::guard("frame_settings_mgr_apply",
                       [&] { vicious_hle_options_applying(reinterpret_cast<uint8_t*>(settings)); });
    auto original = reinterpret_cast<uint64_t (*)(size_t, size_t, uint32_t)>(SETTINGS_APPLY.load(std::memory_order_acquire));
    return original(manager, settings, flag);
}

#ifdef VICIOUS_DIAGNOSTICS
// In place of `frame_settings_mgr_update(manager)`, in a diagnostics build:
// counted (the HLE's options). The function takes its one argument in rcx and
// returns in al.
uint64_t settings_updated(size_t manager) {
    hle::guards::guard("frame_settings_mgr_update", [&] { vicious_hle_options_updating(manager); });
    auto original = reinterpret_cast<uint64_t (*)(size_t)>(SETTINGS_UPDATE.load(std::memory_order_acquire));
    return original(manager);
}
#endif

// In place of `frame_settings_mgr_needs_update(manager)`, the condition of
// the update's node: a change of the layer's settings that takes effect in
// this run goes to the manager's set first (the HLE's options asking), then
// the condition answers with what the set left pending. One argument in rcx;
// `al` returned.
uint64_t settings_asked(size_t manager) {
    hle::guards::guard("frame_settings_mgr_needs_update", [&] { vicious_hle_options_asking(manager); });
    auto original = reinterpret_cast<uint64_t (*)(size_t)>(SETTINGS_ASK.load(std::memory_order_acquire));
    return original(manager);
}

// `pass_rain_collision_render_prepare_q` as it was.
std::atomic<uintptr_t> RAIN_PREPARE{0};

// In place of `pass_rain_collision_render_prepare_q(phase)`: the function
// copies the phase's view for its depth draws, then the layer copies the
// height range that goes with that view (the HLE's rain range).
uint64_t rain_collision_prepared(size_t phase) {
    auto original = reinterpret_cast<uint64_t (*)(size_t)>(RAIN_PREPARE.load(std::memory_order_acquire));
    const uint64_t result = original(phase);
    hle::guards::guard("pass_rain_collision_render_prepare_q", [&] { vicious_hle_rain_prepared(phase); });
    return result;
}

// In place of `pass_rain_collision_phase_get()` at the height map build's two
// calls: the load after each reads the copy's top or bottom.
size_t rain_height_range_read() {
    // Replaced at its call: no title behaviour to fall back to here.
    return guard_replaced<size_t>("pass_rain_collision_phase_get (height map build)",
                                  [] { return size_t(vicious_hle_rain_read()); });
}

}  // namespace

// Detours the rain collision phase's prepare and retargets the height map
// build's two reads of the phase's height range in the image at `base`, if it
// is a build we have them for: the build then turns a frame's depth into
// heights with the range that depth was drawn with, not with what the next
// tick has made of it (the HLE's rain range). Call before the title runs.
void rain_height_range(std::string_view blake3_hex, uintptr_t base) {
    const char* without =
        "the height map's build reads the range as the tick leaves it (heights off for a frame when it changes)";
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->rain_height_range.some) {
        warn(std::string("hook: none for this build (rain height range): ") + without);
        return;
    }
    const vicious_game_hooks_rain_height_range& r = hooks->rain_height_range.value;
    for (const vicious_game_mips_call_site& site : r.reads) {
        // The table is for this exact image (its hash), mapped at `base`.
        if (std::memcmp(reinterpret_cast<const void*>(base + site.rva), site.bytes, 5) != 0) {
            warn("hook: the height map build's call at title+" + hex(site.rva) +
                 " is not the code the table names: " + without);
            return;
        }
    }
    vicious_hle_rain_hooked(r.range_at);
    const vicious_game_hooks_function& f = r.prepare;
    // The table is for this exact image (its hash), mapped at `base`, and no
    // title code runs yet.
    const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&rain_collision_prepared), RAIN_PREPARE);
    if (!e.empty()) {
        warn("hook: pass_rain_collision_render_prepare_q at title+" + hex(f.rva) + " not placed: " + e + "; " + without);
        return;
    }
    debug("hook: pass_rain_collision_render_prepare_q at title+" + hex(f.rva) +
          " (the height range copied with the view)");
    std::vector<size_t> changed;
    for (const vicious_game_mips_call_site& site : r.reads) {
        // A direct call of this exact image, compared above; the hook has the
        // called function's signature; no title code runs yet.
        uintptr_t value = 0;
        const int32_t code = vicious_loader_call_site(base + site.rva, site.bytes,
                                                      reinterpret_cast<uintptr_t>(&rain_height_range_read), &value);
        if (code == 0) {
            changed.push_back(site.rva);
            debug("hook: the height map build's call at title+" + hex(site.rva) + " reads the copied height range");
            continue;
        }
        // Its two reads would be of different ranges: the calls changed
        // already are put back.
        hle::log(Level::Error, TARGET,
                 "hook: the height map build's call at title+" + hex(site.rva) + " not changed after it was compared: " +
                     hle::detour_error_text(code, value) + "; the calls changed before it are put back: " + without);
        for (const vicious_game_mips_call_site& s : r.reads) {
            if (std::find(changed.begin(), changed.end(), s.rva) == changed.end()) continue;
            // The 5 bytes this loop wrote a moment ago at a call of this image,
            // put back as they were; no title code runs yet.
            uint8_t now[5];
            std::memcpy(now, reinterpret_cast<const void*>(base + s.rva), 5);
            const std::string pe = patch(base + s.rva, now, s.bytes, 5);
            if (!pe.empty())
                hle::log(Level::Error, TARGET,
                         "hook: the height map build's call at title+" + hex(s.rva) + " not put back: " + pe);
        }
        return;
    }
}

// Detours the title's settings apply and its settings manager's update in the
// image at `base`, if it is a build we have them for: the layer's settings
// (the settings file and the menu, the HLE's options, among them the
// frame-rate cap of VICIOUS_FRAME_RATE) reach the title at its own points.
// Call before the title runs, after the settings are loaded.
void settings(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->settings.some) {
        warn("hook: none for this build (frame_settings_mgr_apply): the title's settings are not changed");
        return;
    }
    const vicious_game_hooks_settings_manager& m = hooks->settings.value;
    {
        const vicious_game_hooks_function& f = m.apply;
        // The table is for this exact image (its hash), mapped at `base`, and
        // no title code runs yet.
        const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&settings_applied), SETTINGS_APPLY);
        if (!e.empty()) {
            warn("settings: frame_settings_mgr_apply at title+" + hex(f.rva) + " not placed: " + e +
                 "; the title's settings are not changed");
            return;
        }
        debug("hook: frame_settings_mgr_apply at title+" + hex(f.rva) + " (settings)");
    }
    bool live = false;
    {
        const vicious_game_hooks_function& f = m.needs_update;
        const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&settings_asked), SETTINGS_ASK);
        if (e.empty()) {
            debug("hook: frame_settings_mgr_needs_update at title+" + hex(f.rva) +
                  " (settings changed while the title runs)");
            live = true;
        } else {
            warn("settings: frame_settings_mgr_needs_update at title+" + hex(f.rva) + " not placed: " + e +
                 "; every change waits for the next start");
        }
    }
#ifdef VICIOUS_DIAGNOSTICS
    {
        const vicious_game_hooks_function& f = m.update;
        const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&settings_updated), SETTINGS_UPDATE);
        if (e.empty())
            debug("hook: frame_settings_mgr_update at title+" + hex(f.rva) + " (counted)");
        else
            debug("settings: frame_settings_mgr_update at title+" + hex(f.rva) + " not placed: " + e +
                  "; its calls are not counted");
    }
#endif
    vicious_hle_options_hooked(m.current_at, m.pending_flag_at, m.restart_flag_at, m.set_slot, live ? 1 : 0);
}

// ---- mip counts (diagnostics) ----

#ifdef VICIOUS_DIAGNOSTICS
namespace {

// Mip streaming's decisions as they were, for the diagnostics counts
// (texevents mips): add entry, eligible, lower caps, records' expiry, handle
// release, record init, owner band (the swap-in's count is taken by its
// replacement, cpp\app\mips.cpp).
std::array<std::atomic<uintptr_t>, 7> MIP_COUNTS{};

template <class F>
F mip_original(size_t i) {
    return reinterpret_cast<F>(MIP_COUNTS[i].load(std::memory_order_acquire));
}

// In place of `tex_mip_job_add_entry_q(job, texinfo, target, prio)`: four
// register arguments, nothing read above its return address; `rax` (0 added,
// 1 the job's pages, 2 its ring) passed back.
uint64_t mip_add_entry(uint64_t job, uint64_t texinfo, uint64_t target, uint64_t prio) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(0);
    const uint8_t queued = hle::guards::guard<uint8_t>("tex_mip_job_add_entry_q",
                                                       [&] { return vicious_gpu_texevents_mips_queued(size_t(texinfo)); });
    const uint64_t outcome = original(job, texinfo, target, prio);
    hle::guards::guard("tex_mip_job_add_entry_q", [&] {
        vicious_gpu_texevents_mips_asked(size_t(texinfo), uint8_t(target), queued, uint32_t(outcome));
    });
    return outcome;
}

// In place of `tex_mip_request_eligible_q(class, slot, job, target, force)`:
// the fifth argument is on the stack and is passed on there; the result is
// al.
uint64_t mip_eligible(uint64_t cls, uint64_t slot, uint64_t job, uint64_t target, uint64_t force) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t)>(1);
    const uint64_t result = original(cls, slot, job, target, force);
    hle::guards::guard("tex_mip_request_eligible_q", [&] {
        vicious_gpu_texevents_mips_eligible(uint32_t(cls), uint16_t(slot), size_t(job), uint8_t(target),
                                            uint8_t(force) != 0 ? 1 : 0, uint8_t(result) != 0 ? 1 : 0);
    });
    return result;
}

// In place of `tex_stream_budget_lower_caps(&saved, shortfall, lo, hi)`.
uint64_t mip_lower_caps(uint64_t saved, uint64_t shortfall, uint64_t lo, uint64_t hi) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(2);
    // The title's i64 the function adds to, alive through its call.
    auto read = [&]() -> int64_t { return saved == 0 ? 0 : get<int64_t>(size_t(saved)); };
    const int64_t before = read();
    const uint64_t result = original(saved, shortfall, lo, hi);
    hle::guards::guard("tex_stream_budget_lower_caps", [&] {
        vicious_gpu_texevents_mips_lowered(int64_t(shortfall), int64_t(uint64_t(read()) - uint64_t(before)));
    });
    return result;
}

// In place of `tex_stream_records_expire_q(map)`: the thread marked while it
// runs.
uint64_t mip_expire(uint64_t map) {
    auto original = mip_original<uint64_t (*)(uint64_t)>(3);
    hle::guards::guard("tex_stream_records_expire_q", [] { vicious_gpu_texevents_mips_expiring(1); });
    const uint64_t result = original(map);
    hle::guards::guard("tex_stream_records_expire_q", [] { vicious_gpu_texevents_mips_expiring(0); });
    return result;
}

// In place of `tex_stream_handle_release(&handle)`: a live handle counted
// before the call (which clears it).
uint64_t mip_release(uint64_t handle) {
    auto original = mip_original<uint64_t (*)(uint64_t)>(4);
    // The title's handle dword, alive through its own call.
    if (handle != 0 && (get<uint32_t>(size_t(handle)) & 0x1FFFFFFF) != 0)
        hle::guards::guard("tex_stream_handle_release", [] { vicious_gpu_texevents_mips_released(); });
    return original(handle);
}

// In place of `tex_stream_record_init_q`: seven arguments, the last three on
// the stack (the sixth a float, passed on by its bits).
uint64_t mip_record_init(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t)>(5);
    hle::guards::guard("tex_stream_record_init_q", [] { vicious_gpu_texevents_mips_record_made(); });
    return original(a, b, c, d, e, f, g);
}

// In place of `tex_stream_owner_set_band(owner, band)`: the owner's band (+13
// bits 4-6) read before the call.
uint64_t mip_set_band(uint64_t owner, uint64_t band) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t)>(6);
    // The title's owner, alive through its own call.
    const uint8_t old = owner != 0 ? uint8_t((get<uint8_t>(size_t(owner) + 13) >> 4) & 7) : 4;
    hle::guards::guard("tex_stream_owner_set_band", [&] { vicious_gpu_texevents_mips_band_set(old, uint8_t(band)); });
    return original(owner, band);
}

}  // namespace

// Diagnostics builds: detours mip streaming's decisions and the stream
// records' life in the image at `base`, if it is a build we have them for,
// for the counts that follow each mip slot and the stream memory's state
// (texevents mips). Call before the title runs.
void mip_counts(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->mip_counts.some) {
        debug("hook: none for this build (mip counts): mip slots are not followed");
        return;
    }
    const vicious_game_hooks_mip_counts& m = hooks->mip_counts.value;
    const vicious_gpu_texevents_mip_globals globals{
        base + m.slots,   base + m.classes, base + m.limits, base + m.starved, base + m.pressure,
        base + m.reserve, base + m.used,    base + m.budget, base + m.step,    base + m.view,
        base + m.scales,  base + m.mip_bias, base + m.motion};
    vicious_gpu_texevents_mips_hooked(&globals);
    struct Detour {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
    };
    const Detour detours[7] = {
        {"tex_mip_job_add_entry_q", &m.add_entry, reinterpret_cast<uintptr_t>(&mip_add_entry)},
        {"tex_mip_request_eligible_q", &m.eligible, reinterpret_cast<uintptr_t>(&mip_eligible)},
        {"tex_stream_budget_lower_caps", &m.lower_caps, reinterpret_cast<uintptr_t>(&mip_lower_caps)},
        {"tex_stream_records_expire_q", &m.expire, reinterpret_cast<uintptr_t>(&mip_expire)},
        {"tex_stream_handle_release", &m.release, reinterpret_cast<uintptr_t>(&mip_release)},
        {"tex_stream_record_init_q", &m.record_init, reinterpret_cast<uintptr_t>(&mip_record_init)},
        {"tex_stream_owner_set_band", &m.set_band, reinterpret_cast<uintptr_t>(&mip_set_band)},
    };
    for (size_t i = 0; i < 7; ++i) {
        const Detour& d = detours[i];
        // The table is for this exact image (its hash), mapped at `base`, and
        // no title code runs yet.
        const std::string e = detour(base, *d.f, d.hook, MIP_COUNTS[i]);
        if (e.empty())
            debug(std::string("hook: ") + d.name + " at title+" + hex(d.f->rva) + " (mip counts)");
        else
            debug(std::string("hook: ") + d.name + " at title+" + hex(d.f->rva) + " not placed: " + e + " (mip counts)");
    }
}
#endif

// ---- video planes ----

namespace {

// `tex_bink_writeback_frame_planes` as it was, and where its player's fields
// are (the table's VideoPlanes).
std::atomic<uintptr_t> WRITEBACK{0};
std::array<std::atomic<size_t>, 9> VIDEO_FIELDS{};

// The writeback's part after the title's function.
void planes_told(uint64_t player) {
    size_t f[9];
    for (size_t i = 0; i < 9; ++i) f[i] = VIDEO_FIELDS[i].load(std::memory_order_relaxed);
    const size_t no_textures_at = f[0], state_at = f[1], playing = f[2], set_at = f[3], sets_at = f[4],
                 set_stride = f[5], plane_stride = f[6], sets = f[7], planes = f[8];
    const size_t p = size_t(player);
    if (p == 0) return;
    // The player the title passed, alive through its own call; the offsets
    // are the build's (VideoPlanes).
    if (get<uint8_t>(p + no_textures_at) != 0) {
        vicious_gpu_texevents_video_skipped(0);
        return;
    }
    if (size_t(get<uint8_t>(p + state_at)) != playing) {
        vicious_gpu_texevents_video_skipped(1);
        return;
    }
    const uint32_t set = get<uint32_t>(p + set_at);
    if (size_t(set) >= sets) {
        vicious_gpu_texevents_video_skipped(2);
        return;
    }
    std::vector<vicious_gpu_texevents_plane> present;
    present.reserve(planes);
    for (size_t plane = 0; plane < planes; ++plane) {
        // As above: the set's planes, 16 bytes each.
        const size_t at = p + sets_at + set_stride * size_t(set) + plane_stride * plane;
        const uint64_t buffer = get<uint64_t>(at);
        const uint32_t allocate = get<uint32_t>(at + 8);
        if (allocate != 0 && buffer != 0) present.push_back(vicious_gpu_texevents_plane{uint32_t(plane), 0, size_t(buffer)});
    }
    vicious_gpu_streamed_windows w{};
    pager_windows(&w);
    vicious_gpu_texevents_video_written(&w, p, set, present.data(), present.size());
}

// In place of `tex_bink_writeback_frame_planes(player)`: the function itself
// (it only writes cache lines back), then, as it decides, the present planes
// of the set just decoded are told to the texture events (video_written) with
// their window-A pointers, or why it did nothing. Wrapped: one argument in
// rcx, nothing read above its return address; the other argument registers
// are passed on as they come and `rax` is passed back.
uint64_t planes_written_back(uint64_t player, uint64_t b, uint64_t c, uint64_t d) {
    auto original =
        reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(WRITEBACK.load(std::memory_order_acquire));
    const uint64_t result = original(player, b, c, d);
    hle::guards::guard("tex_bink_writeback_frame_planes", [&] { planes_told(player); });
    return result;
}

}  // namespace

// Detours the video player's write-back of a decoded frame's planes in the
// image at `base`, if it is a build we have it for and the pager's windows are
// known (streamed_final placed its detours: the plane pointers are window-A
// addresses): each plane of the set just decoded goes up whole into the host
// textures at its window-B address (texevents). Call after streamed_final,
// before the title runs.
void video_planes(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->video_planes.some) {
        warn("hook: none for this build (video planes): video planes get no statement of their write-back (texture "
             "events)");
        return;
    }
    vicious_gpu_streamed_windows w{};
    if (!pager_windows(&w)) {
        warn("hook: tex_bink_writeback_frame_planes not placed: the pager's windows are not known; video planes get no "
             "statement of their write-back (texture events)");
        return;
    }
    const vicious_game_hooks_video_planes& v = hooks->video_planes.value;
    const size_t fields[9] = {v.no_textures_at, v.state_at,     size_t(v.playing), v.set_at,        v.sets_at,
                              v.set_stride,     v.plane_stride, size_t(v.sets),    size_t(v.planes)};
    for (size_t i = 0; i < 9; ++i) VIDEO_FIELDS[i].store(fields[i], std::memory_order_relaxed);
    const vicious_game_hooks_function& f = v.writeback;
    // The table is for this exact image (its hash), mapped at `base`, and no
    // title code runs yet.
    const std::string e = detour(base, f, reinterpret_cast<uintptr_t>(&planes_written_back), WRITEBACK);
    if (e.empty())
        debug("hook: tex_bink_writeback_frame_planes at title+" + hex(f.rva) + " (texture events)");
    else
        warn("hook: tex_bink_writeback_frame_planes at title+" + hex(f.rva) + " not placed: " + e +
             "; video planes get no statement of their write-back (texture events)");
}

// ---- speech lines (diagnostics) ----

#ifdef VICIOUS_DIAGNOSTICS
namespace {

// TEMPORARY (phone audio): `aud_speech_line_play_q` and the two speech
// prepares as they were.
std::atomic<uintptr_t> LINE_PLAY{0};
std::atomic<uintptr_t> PREPARE_SOUND{0};
std::atomic<uintptr_t> PREPARE_WITH_DSP{0};

// A title string of at most 96 bytes, or `-` for a null pointer.
std::string title_str(size_t at) {
    if (at == 0) return "-";
    // A string the title reads in the same function.
    std::string s;
    for (size_t i = 0; i < 96; ++i) {
        const char c = *reinterpret_cast<const char*>(at + i);
        if (c == 0) break;
        s.push_back(c);
    }
    return s;
}

// In place of `aud_speech_line_play_q(line, params)`: the function, and a line
// naming the line, its volume type and route, the player index the route
// set, the result and the speech sound and owner it made, which the prepare
// lines name.
uint64_t speech_line_play(size_t line, size_t params) {
    auto original = reinterpret_cast<uint64_t (*)(size_t, size_t)>(LINE_PLAY.load(std::memory_order_acquire));
    // The title's line and its sound parameters, which the function reads.
    std::string context = "-", other = "-";
    uint32_t kind = UINT32_MAX;
    const size_t desc = get<size_t>(line + 48);
    if (desc != 0) {
        context = title_str(get<size_t>(desc));
        other = title_str(get<size_t>(desc + 8));
        kind = get<uint32_t>(desc + 16);
    }
    const uint32_t route = get<uint32_t>(params + 96);
    const uint8_t player = get<uint8_t>(params + 404);
    const uint64_t result = original(line, params);
    hle::guards::guard("aud_speech_line_play_q", [&] {
        // As above; the sound the function stored, live unless its state is 6.
        const size_t sound = get<size_t>(line + 24);
        const bool live = sound != 0 && get<uint32_t>(sound + 532) != 6;
        const size_t owner = live ? get<size_t>(sound + 456) : 0;
        char route_text[16];
        std::snprintf(route_text, sizeof route_text, "0x%08x", route);
        debug("speech line context=" + context + " other=" + other + " volume_type=" + std::to_string(kind) +
              " route=" + route_text + " player=" + std::to_string(player) +
              " played=" + std::to_string(unsigned(uint8_t(result))) + " sound=" + hex(sound) + " owner=" + hex(owner));
    });
    return result;
}

// The last result each speech owner's prepare gave, by function.
void speech_prepared(const char* which, size_t owner, size_t slot, uint32_t result) {
    static std::mutex lock;
    static std::map<std::pair<const char*, size_t>, uint32_t> last;
    std::optional<uint32_t> before;
    {
        std::lock_guard<std::mutex> g(lock);
        auto [it, fresh] = last.try_emplace({which, owner}, result);
        if (!fresh) {
            before = it->second;
            it->second = result;
        }
    }
    if (before != result) {
        debug("speech " + std::string(which) + ": result changed (0 ready, 1 pending, 2 failed) owner=" + hex(owner) +
              " slot=" + hex(slot) + " before=" + (before ? "Some(" + std::to_string(*before) + ")" : "None") +
              " result=" + std::to_string(result));
    }
}

uint64_t speech_prepare_sound(size_t owner, size_t slot, size_t a3) {
    auto original = reinterpret_cast<uint64_t (*)(size_t, size_t, size_t)>(PREPARE_SOUND.load(std::memory_order_acquire));
    const uint64_t result = original(owner, slot, a3);
    hle::guards::guard("aud_speech_prepare_sound_q", [&] { speech_prepared("prepare", owner, slot, uint32_t(result)); });
    return result;
}

uint64_t speech_prepare_with_dsp(size_t owner, size_t slot, size_t a3) {
    auto original = reinterpret_cast<uint64_t (*)(size_t, size_t, size_t)>(PREPARE_WITH_DSP.load(std::memory_order_acquire));
    const uint64_t result = original(owner, slot, a3);
    hle::guards::guard("aud_speech_prepare_with_dsp_q",
                       [&] { speech_prepared("prepare with DSP presets", owner, slot, uint32_t(result)); });
    return result;
}

}  // namespace

// TEMPORARY (phone audio): detours the title's speech line play and its
// speech prepares, in a diagnostics build, to log what each line does. Call
// before the title runs.
void speech(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->speech.some) {
        warn("hook: none for this build (speech): no speech lines are logged");
        return;
    }
    const vicious_game_hooks_speech& s = hooks->speech.value;
    struct Detour {
        const char* name;
        const vicious_game_hooks_function* f;
        uintptr_t hook;
        std::atomic<uintptr_t>* original;
    };
    const Detour detours[3] = {
        {"aud_speech_line_play_q", &s.line_play, reinterpret_cast<uintptr_t>(&speech_line_play), &LINE_PLAY},
        {"aud_speech_prepare_sound_q", &s.prepare_sound, reinterpret_cast<uintptr_t>(&speech_prepare_sound),
         &PREPARE_SOUND},
        {"aud_speech_prepare_with_dsp_q", &s.prepare_with_dsp, reinterpret_cast<uintptr_t>(&speech_prepare_with_dsp),
         &PREPARE_WITH_DSP},
    };
    for (const Detour& d : detours) {
        // The table is for this exact image (its hash), mapped at `base`, and
        // no title code runs yet.
        const std::string e = detour(base, *d.f, d.hook, *d.original);
        if (e.empty())
            debug(std::string("hook: ") + d.name + " at title+" + hex(d.f->rva) + " (speech lines)");
        else
            warn(std::string("hook: ") + d.name + " at title+" + hex(d.f->rva) + " not placed: " + e + " (speech lines)");
    }
}
#endif

bool pager_windows(vicious_gpu_streamed_windows* out) {
    if (WINDOW_GLOBALS[0].load(std::memory_order_relaxed) == 0) {
        *out = vicious_gpu_streamed_windows{0, 0, 0};
        return false;
    }
    *out = pager_windows_now();
    return true;
}

}  // namespace vicious::app::hooks

namespace {

std::string_view hash_of(const char* blake3_hex, size_t hex_len) { return std::string_view(blake3_hex, hex_len); }

}  // namespace

extern "C" {

void vicious_app_hooks_constant_uploads(const char* blake3_hex, size_t hex_len, size_t base) {
    vicious::app::hooks::constant_uploads(hash_of(blake3_hex, hex_len), base);
}

void vicious_app_hooks_capacities(const char* blake3_hex, size_t hex_len, size_t base) {
    vicious::app::hooks::capacities(hash_of(blake3_hex, hex_len), base);
}

const char* vicious_app_hooks_stream_pager(const char* blake3_hex, size_t hex_len, size_t base, uint64_t budget,
                                           size_t* len) {
    // Once a run, before the title starts: the text stays for the run.
    static std::string error;
    error = vicious::app::hooks::stream_pager(hash_of(blake3_hex, hex_len), base, budget);
    *len = error.size();
    return error.empty() ? nullptr : error.data();
}

void vicious_app_hooks_streamed_final(const char* blake3_hex, size_t hex_len, size_t base) {
    vicious::app::hooks::streamed_final(hash_of(blake3_hex, hex_len), base);
}

void vicious_app_hooks_render_phases(const char* blake3_hex, size_t hex_len, size_t base) {
    vicious::app::hooks::render_phases(hash_of(blake3_hex, hex_len), base);
}

void vicious_app_hooks_render_phases_create(const char* blake3_hex, size_t hex_len, size_t base) {
    vicious::app::hooks::render_phases_create(hash_of(blake3_hex, hex_len), base);
}

void vicious_app_hooks_reflex(const char* blake3_hex, size_t hex_len, size_t base) {
    vicious::app::hooks::reflex(hash_of(blake3_hex, hex_len), base);
}

#define VICIOUS_APP_HOOK(name)                                                         \
    void vicious_app_hooks_##name(const char* blake3_hex, size_t hex_len, size_t base) { \
        vicious::app::hooks::name(hash_of(blake3_hex, hex_len), base);                    \
    }
VICIOUS_APP_HOOK(wcheap_final)
VICIOUS_APP_HOOK(view_pool_free)
VICIOUS_APP_HOOK(stream_band_choice)
VICIOUS_APP_HOOK(settings)
VICIOUS_APP_HOOK(rain_height_range)
VICIOUS_APP_HOOK(video_planes)
#ifdef VICIOUS_DIAGNOSTICS
VICIOUS_APP_HOOK(mip_counts)
VICIOUS_APP_HOOK(speech)
#endif
#undef VICIOUS_APP_HOOK

int32_t vicious_app_hooks_bvh_memory(const char* blake3_hex, size_t hex_len, size_t base) {
    return vicious::app::hooks::bvh_memory(hash_of(blake3_hex, hex_len), base) ? 1 : 0;
}

int32_t vicious_app_hooks_upscaler_mode(const char* blake3_hex, size_t hex_len, size_t base) {
    const vicious_game_hooks_hooks* hooks = vicious::app::hooks_for(hash_of(blake3_hex, hex_len));
    if (!hooks || !hooks->upscaler_mode.some) return 0;
    return vicious::app::hooks::upscaler_mode(base, hooks->upscaler_mode.value) ? 1 : 0;
}

int32_t vicious_app_hooks_camera_source(const char* blake3_hex, size_t hex_len, size_t base) {
    return vicious::app::hooks::camera_source(hash_of(blake3_hex, hex_len), base) ? 1 : 0;
}

}  // extern "C"
