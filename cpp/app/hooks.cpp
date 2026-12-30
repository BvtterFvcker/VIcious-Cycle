// Hooks in the title's own code, placed before it runs: constant uploads,
// capacities, streaming, the pager, render phases, Reflex (part 1, step
// 7.1d); the write-combined heap, the upscaler and frame generation's camera,
// host ray tracing's structure memory, freed view slots, texture detail,
// settings, the rain height range, mip counts and video planes
// (part 2, step 7.1e). The table for the build is the game tables'
// (bridge/game.h), the detours are the loader's, and what a hook learns goes
// to the graphics side.
//
// Our part of every hook below runs inside hle::guards::guard: a
// failure there is caught, named and counted, and the hook falls back to the
// title's own behaviour. The calls into the title's functions stay outside
// it.
#include "app/hooks.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include <immintrin.h>

#include "app/copyback.h"
#include "app/pieces.h"
#include "app/place.h"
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
#include "core/steps.h"
#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif
#include "core/calltimes.h"
#include "core/spins.h"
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

// The table's function `f` detoured to `ours`, said in the log (place::hooked).
bool hooked(uintptr_t base, const char* name, const vicious_game_hooks_function& f, place::Hook ours,
            std::atomic<uintptr_t>& original, std::string_view purpose, std::string_view without = {}) {
    return place::hooked(TARGET, base, name, f, ours, original, purpose, without);
}

// Five bytes of an instruction with a 32-bit operand: `op`, then `n`.
std::array<uint8_t, 5> with_u32(uint8_t op, uint32_t n) {
    std::array<uint8_t, 5> code{op};
    std::memcpy(code.data() + 1, &n, 4);
    return code;
}

// ---- capacities ----

// The write-combined heap's size given to the title in place of the
// console's: the most its allocator's u32 offsets hold, on the heap's 2 MiB
// pages.
constexpr uint64_t WC_HEAP = 0xF0000000;
// The alias pool's pages given to the title in place of the console's
// (2 GiB): the title turns the count into bytes in 32 bits.
constexpr uint32_t ALIAS_PAGES = 0x8000;
// The most pages the title's count holds: its page allocation turns the count
// into bytes with a 32-bit shift by 16 (4 GiB less one page). The pages are a
// reserved section never committed, so the count costs addresses, not memory.
// 2 GiB is not enough at 3840x2160 native with every quality option at ultra:
// the placer (title+0x2473e20) wants 0x975d0000 bytes and breaks at
// title+0x2473e88 at every start. Taken with VICIOUS_ALIAS_POOL_FULL=1, which
// a start with the Ultra preset sets.
constexpr uint32_t ALIAS_PAGES_FULL = 0xFFFF;
static_assert((uint64_t(ALIAS_PAGES_FULL) << 16) >= 0x975D0000 && (uint64_t(ALIAS_PAGES) << 16) < 0x975D0000);
static_assert((uint64_t(ALIAS_PAGES_FULL) << 16) <= 0xFFFFFFFF);

// The alias pool's pages: ALIAS_PAGES_FULL under VICIOUS_ALIAS_POOL_FULL=1,
// else ALIAS_PAGES.
uint32_t alias_pages() {
    const auto v = hle::env_trimmed("VICIOUS_ALIAS_POOL_FULL");
    return v && *v == "1" ? ALIAS_PAGES_FULL : ALIAS_PAGES;
}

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

// The budget for a `w` x `h` output, 0: not known.
uint32_t backbuffer_budget_for(uint32_t w, uint32_t h) {
    if (w == 0 || h == 0) return 0;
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
        // The table is for this exact image, mapped at `base`; the stock bytes
        // are compared before the write; the back buffers' creation, the only
        // code that runs these, has not run yet.
        const std::string e = place::patch(base + site.v0, with_u32(site.v1, site.v2), with_u32(site.v1, size));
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
// for this run's output. `tex_backbuffers_create_q`
// (title+0x247AD10; once, from the render thread's device init) hands a
// budget by console class to an allocation hook, which takes one block of
// that size and carves every back buffer from it; the title then breaks
// unless under 2 MiB of the block is left. So the budget is the use rounded
// up to 2 MiB, not a most: the stock Series X one (two 4K buffers) starts
// at no other output, and the stock Series S one (two of 1920x1080 and two
// of a 4K UI plane) breaks at 4K without the plane, 18 MiB left over.
//
// The use here: two back buffers of the output's size and two of the UI
// plane's, which the settings' ui_layout turns on for every output but 4K
// (a 4K plane: ui_plane_for); each is this layer's own footprint of an RGBA8
// target (64 KiB tiles of 128x128): 1920x1080 0x5200000, 2560x1440
// 0x5E00000, 1664x936 0x4E00000, 1280x720 0x4800000, 3840x2160 0x4000000.
// Patched now where the run's size is known (the environment), else at the
// title's first settings apply, which names it and comes before the device is
// made.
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
        const std::string e = place::patch(base + rva, OLD, NOW);
        if (e.empty())
            placed += 1;
        else
            warn("hook: constant alignment at title+" + hex(rva) + " not patched: " + e);
    }
    debug("hook: " + std::to_string(placed) + " of " + std::to_string(hooks->constant_alignments.len) +
          " constant buffer uploads allocate on 256 bytes of the transient pool (bound in place)");
}

// VICIOUS_TIME_STEP (measured; `title`: as the title has it): the world's
// step per frame is the time the frame took. The title steps each frame by at
// least one frame at its own frame rate setting (its time sets, +0x2226040,
// and its frame timer, +0x22264d0: max(nominal, min(1/15 s, measured)) times
// the time scale), so every frame shorter than that steps the whole of it and
// the world, its animations and its dialogue run ahead of real time. Both
// loads of `nominal` read the timer's own least step instead (1/3000 s once it
// is set up); a frame still steps 1/15 s at most. Call before the title runs.
void time_step(std::string_view blake3_hex, uintptr_t base) {
    if (const auto v = hle::env_trimmed("VICIOUS_TIME_STEP"); v == "title" || v == "0") {
        info("time step: the title's own, one frame at its frame rate setting at least (VICIOUS_TIME_STEP=title)");
        return;
    }
    if (!hooks_for(blake3_hex)) {
        warn("time step: none for this build: the title's own");
        return;
    }
    constexpr size_t LEAST = 0x6847660;  // the frame timer's least step (f32)
    struct Site {
        size_t rva;
        uint8_t old[8];
    };
    // `vmovss xmm4, [nominal]` in the time sets and `vmovss xmm1, [nominal]` in
    // the frame timer: nominal, f32 at +0x6849844.
    static constexpr Site SITES[2] = {
        {0x222605a, {0xC5, 0xFA, 0x10, 0x25, 0xE2, 0x37, 0x62, 0x04}},
        {0x2226854, {0xC5, 0xFA, 0x10, 0x0D, 0xE8, 0x2F, 0x62, 0x04}},
    };
    for (size_t n = 0; n < 2; ++n) {
        const Site& s = SITES[n];
        uint8_t now[8];
        std::memcpy(now, s.old, 8);
        const int32_t disp = int32_t(int64_t(LEAST) - int64_t(s.rva + 8));
        std::memcpy(now + 4, &disp, 4);
        const std::string e = place::patch(base + s.rva, s.old, now);
        if (e.empty()) continue;
        warn("time step: title+" + hex(s.rva) + " not patched, the title's own step stays: " + e);
        // Both or neither: the first goes back.
        if (n == 1) {
            uint8_t first[8];
            std::memcpy(first, SITES[0].old, 8);
            const int32_t d = int32_t(int64_t(LEAST) - int64_t(SITES[0].rva + 8));
            std::memcpy(first + 4, &d, 4);
            (void)place::patch(base + SITES[0].rva, first, SITES[0].old);
        }
        return;
    }
    info("time step: the time each frame took, so the world keeps real time at every frame rate (VICIOUS_TIME_STEP)");
}

// How many textures one streaming job of the title may start that it does not
// hold yet (+0x3bdd9b0 sets the job's three limits: 128 of these, 512 entries,
// 1,024 pages; the last two stay). Around a fast car many times that many wait,
// and what is refused shows a coarse level until a later job. Here twice as
// many a job; what a job reads stays under its page limit. Call before the
// title runs.
void fresh_textures(std::string_view blake3_hex, uintptr_t base) {
    if (!hooks_for(blake3_hex)) return;
    constexpr size_t AT = 0x3bdd9c3;  // mov r8d, 128
    constexpr uint32_t TITLE = 128, OURS = 256;
    uint8_t old[6] = {0x41, 0xB8}, now[6] = {0x41, 0xB8};
    std::memcpy(old + 2, &TITLE, 4);
    std::memcpy(now + 2, &OURS, 4);
    if (const std::string e = place::patch(base + AT, old, now); !e.empty())
        warn("texture streaming: title+" + hex(AT) + " not patched, 128 new textures a job as the title has it: " + e);
}

// What a drawable moved since the last frame goes into it as one word at
// +0x8fbd8 (three signed parts of nine bits, their exponent in the top five).
// One that was in no place then, new or at another detail level, gets its
// whole place on the map for a speed, and what is smoothed over frames, the
// sun's shadows first, starts over with hard dots there. So the word is 0
// where the old place (rsi, +0x30) is 0, 0, 0, and from the exponent 22 on:
// 64 m and more in one frame, faster than anything goes. Call before the title
// runs.
void first_speeds(std::string_view blake3_hex, uintptr_t base) {
    if (!hooks_for(blake3_hex)) return;
    constexpr size_t AT = 0x8fbd8;
    constexpr uint8_t OLD[] = {0x89, 0x87, 0xF4, 0x00, 0x00, 0x00};  // mov [rdi+0xf4], eax
    // (what follows loads rax, rcx and the flags anew)
    constexpr uint8_t STUB[] = {
        0x8B, 0x4E, 0x30,                    // mov ecx, [rsi+0x30]
        0x0B, 0x4E, 0x34,                    // or ecx, [rsi+0x34]
        0x0B, 0x4E, 0x38,                    // or ecx, [rsi+0x38]
        0x74, 0x07,                          // jz none
        0x3D, 0x00, 0x00, 0x00, 0xB0,        // cmp eax, 22 << 27
        0x72, 0x02,                          // jb keep
        0x31, 0xC0,                          // none: xor eax, eax
        0x89, 0x87, 0xF4, 0x00, 0x00, 0x00,  // keep: mov [rdi+0xf4], eax
        0xC3,                                // ret
    };
    if (const std::string e = place::stub(base + AT, OLD, STUB); !e.empty())
        warn("first speeds: title+" + hex(AT) + " not placed, a new thing's first speed is its whole place: " + e);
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
    const place::Function entries[] = {
        {"xmem_extheap_alloc_vfn", &c.wc_heap_alloc, &wc_heap_alloc},
        {"xmem_extheap_free_vfn", &c.wc_heap_free, &wc_heap_free},
    };
    if (const place::Function* f = place::other_code(base, entries)) {
        warn("hook: " + place::at_text(f->name, f->title->rva) + " is not the code the table names");
    } else {
        // The alloc's detour goes first: alone it commits pages that are
        // committed already.
        constexpr std::string_view HEAP = "write-combined heap";
        const bool placed = hooked(base, entries[0].name, c.wc_heap_alloc, entries[0].hook, WC_HEAP_ALLOC, HEAP) &&
                            hooked(base, entries[1].name, c.wc_heap_free, entries[1].hook, WC_HEAP_FREE, HEAP);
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
        const std::string e = place::patch(base + row.v0, {reinterpret_cast<const uint8_t*>(&row.v1), 8},
                                           {reinterpret_cast<const uint8_t*>(&now), 8});
        if (e.empty())
            heap += 1;
        else
            warn("hook: write-combined heap size at title+" + hex(row.v0) + " not patched: " + e);
    }
    debug("hook: write-combined heap of " + hex(WC_HEAP) + " bytes in " + std::to_string(heap) + " of 2 rows of the "
          "title's sizes");
    const uint32_t alias = alias_pages();
    const uintptr_t image = base + c.alias_page_table;
    const uintptr_t table = vicious_loader_near_block(image, 0, size_t(alias) * 8);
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
            e = place::patch(base + use.v0, old, now);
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
                (void)place::patch(base + use.v0, now, old);
        }
        return;
    }
    size_t pages = 0;
    for (const vicious_game_usize_u8_u32& row : c.alias_pages) {
        const std::string e = place::patch(base + row.v0, with_u32(row.v1, row.v2), with_u32(row.v1, alias));
        if (e.empty())
            pages += 1;
        else
            warn("hook: alias pool page count at title+" + hex(row.v0) + " not patched: " + e);
    }
    if (pages > 0) vicious_hle_xmem_alias_pool_pages(alias);
    debug("hook: alias pool of " + hex(alias) + " pages (" + std::to_string(alias >> 4) + " MiB" +
          (alias == ALIAS_PAGES_FULL ? std::string(", VICIOUS_ALIAS_POOL_FULL") : std::string()) + ") in " +
          std::to_string(pages) + " of 2 console models' counts, its page table moved to " + hex(table));
}

// ---- streamed chunks ----

namespace {

// The title's functions as they were, for the detours below.
std::atomic<uintptr_t> RELEASE{0};
std::atomic<uintptr_t> RELEASE_MAP{0};
std::array<std::atomic<uintptr_t>, 3> VERTEX_FILLS{};

// Calls `each` with the address and the size of every physical chunk of the
// resource map `map`: past its virtual ones, 24 bytes a chunk from +16.
template <class F>
void physical_chunks(const uint8_t* map, F each) {
    const size_t first = map[0], past = first + map[1];
    for (size_t i = first; i < past; ++i) {
        const size_t chunk = size_t(map) + 16 + 24 * i;
        each(size_t(get<uint64_t>(chunk + 8)), size_t(get<uint64_t>(chunk + 16)));
    }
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
        std::array<size_t, 2 * 256> chunks;  // (the count is a byte)
        size_t n = 0;
        physical_chunks(map, [&](size_t address, size_t size) {
            chunks[n++] = address;
            chunks[n++] = size;
        });
        vicious_gpu_streamed_placed(chunks.data(), n / 2);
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
            vicious_gpu_streamed_released(size_t(address), size_t(size), 0);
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
        physical_chunks(map, [&](size_t address, size_t size) {
            if (address != 0 && (whole || size < 0x801)) vicious_gpu_streamed_released(address, size, 1);
        });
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
        vicious_gpu_streamed_filled(memory, len);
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
    // The vertex copies' fills: without them a vertex copy's piece keeps the
    // bytes it had when it was made (pieces filled).
    const std::pair<const char*, place::Hook> fills[3] = {
        {"gbuf_vertex_copy_fill_q", &vertex_copy_filled<0>},
        {"gbuf_vertex_copy_fill_from_editor_q", &vertex_copy_filled<1>},
        {"gbuf_vertex_copy_fill_b_q", &vertex_copy_filled<2>},
    };
    for (size_t i = 0; i < 3; ++i)
        hooked(base, fills[i].first, chunks.vertex_copy_fills[i], fills[i].second, VERTEX_FILLS[i], "streamed chunks",
               "vertex copies it fills keep the bytes they were made with (streamed chunks)");
    // The releases first: a placement detoured without them would leave ranges
    // final after their release.
    constexpr std::string_view NONE_FINAL = "no streamed chunk is final (streamed chunks)";
    if (!hooked(base, "xmem_stream_free_single_chunk_q", chunks.release, &chunk_released, RELEASE, "streamed chunks", NONE_FINAL) ||
        !hooked(base, "xmem_resource_map_release_q", chunks.release_map, &map_released, RELEASE_MAP, "streamed chunks", NONE_FINAL))
        return;
    // The placement is ours for good.
    const place::Function placement[] = {
        {"xmem_pager_writeback_ranges_if_unaliased_q", &chunks.place, &chunks_placed}};
    if (const std::string e = place::replace_all(base, placement, TARGET, "streamed chunks"); !e.empty())
        warn("hook: " + e + "; " + std::string(NONE_FINAL));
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
// (Set before the replacements are placed, stream_pager.)
PagerGlobals PAGER{};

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
    const PagerGlobals* g = &PAGER;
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
    const PagerGlobals* g = &PAGER;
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
                                        [&] { return copyback::item_block(it, resource, layout); });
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
    const place::Function replacements[] = {
        {"xmem_pager_init", &p.init, &pager_init},
        {"xmem_pager_alloc_resource_map", &p.alloc_map, &pager_alloc_map},
        {"xmem_pager_free_resource_map", &p.free_map, &pager_free_map},
        {"xmem_pager_span_encode", &p.span_encode, &pager_span_encode},
        {"xmem_readback_item_alloc_dest_q", &p.readback_dest, &readback_dest},
    };
    if (const place::Function* f = place::other_code(base, replacements))
        return place::at_text(f->name, f->title->rva) +
               " is not the code the table names (stream pager): the layer serves streamed memory only through its "
               "allocator in the pager's place";
    PAGER = PagerGlobals{base + p.window_a,    base + p.window_size,      base + p.window_b,
                         base + p.prereserved, base + p.prereserved_size, p.readback_calls, base};
    const vicious_gpu_pager_title title{base + p.lock,   base + p.lock_fn, base + p.unlock_fn,
                                        base + p.used,   base + p.budget,  base + p.starved,
                                        base + p.peak,   base + p.categories,
                                        p.pause != 0 ? base + p.pause : 0,
                                        p.menu != 0 ? base + p.menu : 0};
    vicious_gpu_pager_install(&title, vicious_hle_dstorage_destination_in_flight, budget);
    // With some replaced and not all, hand-outs and releases would go to two
    // allocators: an error that stops the run before the title starts.
    if (const std::string error = place::replace_all(base, replacements, TARGET, "stream pager"); !error.empty()) {
        const std::string text = error + "; the pager would be half replaced (stream pager)";
        hle::log(Level::Error, TARGET, "hook: " + text);
        return text;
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
    hooked(base, "frame_render_phase_invoke", phases.invoke, &phase_invoke, PHASE_INVOKE, "render phases", without);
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
// `base`, if it is a build we have it for: the layer then knows when play
// begins. The title is not held there: its pipelines are made before the start,
// and a draw whose pipeline is still being made waits for it. Call before the
// title runs.
void render_phases_create(std::string_view blake3_hex, uintptr_t base) {
    const char* without = "the pipelines' lines do not tell play from the start";
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->render_phases_create.some) {
        warn(std::string("hook: none for this build (frame_render_phases_create): ") + without);
        return;
    }
    hooked(base, "frame_render_phases_create", hooks->render_phases_create.value, &phases_created, PHASES_CREATE,
           "play begins after it", without);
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

}  // namespace

// ---- the title's fence wait ----

namespace {

std::atomic<uintptr_t> FENCE_WAIT{0};
uintptr_t FENCE_DEFAULT_COMPARE = 0;

struct FenceDesc {
    uintptr_t context;
    uintptr_t compare;
};

// A missed wake costs at most this (each fence move wakes its waiters).
constexpr uint32_t FENCE_WAIT_TIMEOUT_MS = 25;

// The title's comparison: reached unless the difference's bit 55 is set.
bool fence_reached(uint64_t observed, uint64_t expected) { return ((observed - expected) & 0x0080000000000000ull) == 0; }

// In place of the title's fence wait, which spins on the fence's value: the
// value is read at once, then spun on 64 times, then waited for on its
// address (woken by each move of the fence, 25 ms at most a wait). A call
// with another compare function, a context, or a fence whose value is not
// an aligned address of ours runs the title's own.
void fence_waiting(const void* obj, uint64_t expected, const FenceDesc* desc, uint8_t mode) {
    auto title_own = [&] {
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
    if (fence_reached(observed, expected)) return;
    static const uint32_t looks = core::spins(64);
    for (uint32_t i = 0; i < looks; i++) {
        _mm_pause();
        observed = value->load(std::memory_order_acquire);
        if (observed == UINT64_MAX) return title_own();
        if (fence_reached(observed, expected)) return;
    }
    for (;;) {
        if (vicious_gpu_fence_wait_address(value, observed, FENCE_WAIT_TIMEOUT_MS) < 0) return title_own();
        observed = value->load(std::memory_order_acquire);
        if (observed == UINT64_MAX) return title_own();
        if (fence_reached(observed, expected)) return;
    }
}

// The title's fence wait detoured to
// `fence_waiting`, in a build we have it for.
void fence_wait_hook(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->fence_wait.some || !hooks->fence_default_compare.some ||
        !vicious_gpu_fence_address_waits()) {
        warn("hook: none for this build (the title's fence wait): it spins as before");
        return;
    }
    FENCE_DEFAULT_COMPARE = base + hooks->fence_default_compare.value;
    const vicious_game_hooks_function& f = hooks->fence_wait.value;
    const std::string e = place::detour(base, f, &fence_waiting, FENCE_WAIT);
    if (e.empty()) {
        info("hook: the title's fence wait at title+" + hex(f.rva) + " waits on the fence value's address, not by spinning");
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
        place::Hook replacement;
        std::atomic<uintptr_t>* original;
        const char* without;
    };
    const Place places[2] = {
        {"frame_game_state_ingame_tick_q", hooks ? &hooks->ingame_tick : nullptr,
         &ingame_ticking, &INGAME_TICK,
         "Reflex's markers have no simulation and its sleep is not called"},
        {"frame_post_frame_token", hooks ? &hooks->post_frame_token : nullptr,
         &frame_token_posting, &POST_FRAME_TOKEN,
         "no present carries its tick's frame number, and a change of upscaler waits for the next start"},
    };
    for (const Place& p : places) {
        if (!p.function || !p.function->some) {
            warn(std::string("hook: none for this build (") + p.name + "): " + p.without);
            continue;
        }
        if (hooked(base, p.name, p.function->value, p.replacement, *p.original, "Reflex", p.without) &&
            p.original == &POST_FRAME_TOKEN)
            vicious_gpu_dlss_render_thread_hooked();
    }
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

}  // namespace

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

namespace {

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
    constexpr std::string_view HEAP = "write-combined heap";
    constexpr std::string_view REST = "the hooks after it are not placed (write-combined heap)";
    if (!hooked(base, "gbuf_release_parts", writes.release, &buffer_parts_released, RELEASE_PARTS, HEAP, REST) ||
        !hooked(base, "tex_unlock", writes.unlock, &tex_unlocking, TEX_UNLOCK, HEAP, REST))
        return;
    const bool filled = hooked(base, "gbuf_ring_fill", writes.ring_fill, &ring_filled, RING_FILL, HEAP, REST);
    pieces::wcheap_hooked(filled);
    if (!filled) return;
    // The rings whose members are taken, and those whose members are buffer
    // objects: without a hook its rings' members are mirrored ring members, as
    // every other ring's.
    constexpr std::string_view MIRRORED = "its rings' members are mirrored (write-combined heap)";
    const place::Hook taken[4] = {&taken_rings_made<0>, &taken_rings_made<1>, &taken_rings_made<2>, &taken_rings_made<3>};
    for (size_t i = 0; i < 4; ++i)
        hooked(base, "a creation of taken rings", writes.taken_rings[i], taken[i], TAKEN_RINGS[i], HEAP, MIRRORED);
    hooked(base, "a creation of object rings", writes.object_rings[0], &object_rings_made<0>, OBJECT_RINGS[0], HEAP, MIRRORED);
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
        place::hooked(TARGET, base, "gbuf_ring_lock_write", writes.ring_lock, &ring_locked, RING_LOCK,
                      "write-combined heap, diagnostics",
                      "the watched rings' line is empty (write-combined heap, diagnostics)", Level::Debug);
    }
#endif
    // The release of a buffer on borrowed memory: without it no such buffer
    // is registered (wcheap created_borrowed), and a piece ends only when its
    // object is made again or the allocator takes its memory back (so too
    // where a failure above left this unplaced).
    if (hooked(base, "gbuf_release", writes.buffer_release, &buffer_released, BUFFER_RELEASE,
               "write-combined heap; a piece's end",
               "no buffer on borrowed memory is registered (write-combined heap), and no piece ends with its buffer "
               "object"))
        vicious_gpu_wcheap_borrowed_releases_seen();
}

// ---- the upscaler and frame generation's camera ----

namespace {

// The title's upscaler pick as it was, and where its caps are.
std::atomic<uintptr_t> PICK_MODE{0};
std::atomic<uintptr_t> UPSCALER_CAPS{0};

// In place of `frame_upscaler_pick_mode() -> u32`: the function itself, then
// while the settings have DLSS as the title last took them
// (cpp\gpu\present\dlss.cpp), FidelityFX (7) also on a device that is not a
// Series S, under the same condition on the caps as its Series S branch
// (0x40), read after the call (it fills them on first use): FidelityFX is
// answered by DLSS. While they have it off, the title's own upscaler (6) on
// either.
uint32_t upscaler_mode_picked() {
    auto original = reinterpret_cast<uint32_t (*)()>(PICK_MODE.load(std::memory_order_acquire));
    const uint32_t picked = original();
    // On a failure, the title's own pick.
    return guard_or<uint32_t>("frame_upscaler_pick_mode", picked, [&] {
        // The title's global, a byte in its mapped image.
        const uint8_t caps = *reinterpret_cast<const volatile uint8_t*>(UPSCALER_CAPS.load(std::memory_order_relaxed));
        uint32_t answered = picked;
        if (vicious_gpu_dlss_answers() == 0) {
            if (picked == 7) answered = 6;
        } else if (picked == 6 && (caps & 0x40) != 0) {
            answered = 7;
        }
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

// The camera of the frame the calling thread draws, from the title's
// viewport record: the one `pass_postfx_chain_q` takes its upscaler's planes
// and field of view from, picked as it picks it (by the thread's flags): its
// camera matrix and its near and far distance, vertical field of view in
// degrees and aspect. For frame generation (cpp\gpu\present\dlssfg.cpp),
// which checks it against the dispatch. 1 and the camera at `out`, 0 if
// there is none.
int32_t dlssfg_camera(vicious_gpu_dlssfg_camera_t* out) {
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
    VIEWPORTS = Viewports{hooks->viewports.value, base, tls_index};
    vicious_gpu_dlssfg_set_camera_source(&dlssfg_camera);
    vicious_gpu_perf_set_camera_source(&dlssfg_camera);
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
bool upscaler_mode(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->upscaler_mode.some) return false;
    const vicious_game_hooks_upscaler_mode& mode = hooks->upscaler_mode.value;
    UPSCALER_CAPS.store(base + mode.caps, std::memory_order_relaxed);
    // The render size first: the path is not taken without it.
    {
        const vicious_game_hooks_function& f = mode.render_size;
        // The table is for this exact image (its hash), mapped at `base`, and
        // no title code runs yet.
        const std::string e = place::detour(base, f, &fsr_render_size, FSR_RENDER_SIZE);
        if (!e.empty()) {
            say_dlss_not_used("frame_upscaler_fsr_render_size at title+" + hex(f.rva) + " not placed: " + e);
            dlss_not_used("a hook of the title's upscaler was not placed");
            return false;
        }
        debug("hook: frame_upscaler_fsr_render_size at title+" + hex(f.rva) +
              " (VICIOUS_UPSCALER): the settings' part of the output size");
    }
    const vicious_game_hooks_function& f = mode.pick;
    const std::string e = place::detour(base, f, &upscaler_mode_picked, PICK_MODE);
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
    const std::string re = place::detour(base, r, &reset_sizes, RESET_SIZES);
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
// write-combined heap. Not wrapped: the layer's part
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
    const place::Function functions[] = {{"xmem_alloc_wc_256_or_break", &alloc, &bvh_alloc},
                                         {"xmem_free_bvh", &freeing, &bvh_freed}};
    if (const place::Function* f = place::other_code(base, functions)) {
        warn("hook: " + place::at_text(f->name, f->title->rva) + " is not the code the table names");
        return false;
    }
    vicious_gpu_bvh_arena_at(base + hooks->bvh_arena.value,
                             hooks->bvh_alloc_fail.some ? base + hooks->bvh_alloc_fail.value : 0);
    // A detour placed before the other fails runs the function as it was until
    // the imports are hooked, which they then are not.
    return hooked(base, functions[0].name, alloc, functions[0].hook, BVH_ALLOC, "host ray tracing") &&
           hooked(base, functions[1].name, freeing, functions[1].hook, BVH_FREE, "host ray tracing");
}

// ---- freed view slots, texture detail ----

namespace {

// `desc_view_pool_free` as it was.
std::atomic<uintptr_t> VIEW_POOL_FREE{0};

// In place of `desc_view_pool_free(slot)`: the layer is told that the slot is
// no texture's any more; the slot's record is made to read as no view and the
// slot is held back from the title's pool until no list in flight can name
// it, when the function as it was pushes it (slotfree). The function's `rax` was its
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
    });
    return 0;
}

// In place of `tex_stream_band_from_thresholds(d2, thresholds, n, scale)`:
// the title's band (the table's stream_band has its rule), less the levels
// the texture detail asks for, at least 0; under streaming pressure the far
// bands begin nearer (below). Asked some 40,000 times a second.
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
//
// Under pressure the far bands are not lowered but moved nearer: each threshold behind the first is divided by 1.4
// a level of pressure (0.84 of the distance; the last level goes all the way),
// down to half as far again as the first in d2 for the second and twice that
// for each one after it. The first
// stays, so what is near keeps its finest levels, and a texture coming closer
// still gains one level at a time. Levels taken off the far bands alone gave
// the same room, but a texture then went from coarse to finest in one step,
// right where the near band begins.
uint32_t stream_band(float d2, const float* thresholds, uint32_t n, float scale) {
    const float x = d2 * scale;
    uint32_t detail = 0;
    const uint32_t pressure = std::min(vicious_gpu_cardmem_band_level(&detail), 4u);
    constexpr float NEARER[5] = {1.0f, 0.70710678f, 0.5f, 0.35355339f, 0.0625f};
    uint32_t at = 0;
    // (With no thresholds the title reads nothing: the pointer need not be one.)
    if (n == 0 || pressure == 0) {
        while (at < n && !(thresholds[at] > x)) ++at;
    } else if (!(thresholds[0] > x)) {
        float least = thresholds[0] * 1.5f;
        for (at = 1; at < n; ++at, least *= 2.0f) {
            const float t = thresholds[at];
            if (std::min(t, std::max(t * NEARER[pressure], least)) > x) break;
        }
    }
    const uint32_t band = at >= 3 ? 0 : 3 - at;
    return band > detail ? band - detail : 0;
}

// In place of `tex_stream_band_rise(want, now, thing)`: the band a texture may
// go up to. The title's own answer is the one wanted, except from 28 m/s on:
// there the finest is never given, and none at all to a thing smaller than 7 m
// (signs, posters), which then sharpen in front of the player. The reads that
// saves are not missed on a PC's disk: always the one wanted.
uint32_t stream_rise(uint32_t want) { return want & 0xFF; }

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
    if (hooked(base, "desc_view_pool_free", hooks->view_pool_free.value, &view_pool_freed, VIEW_POOL_FREE,
               "freed view slots, held back from the pool", without))
        vicious_gpu_slotfree_placed(VIEW_POOL_FREE.load(std::memory_order_acquire));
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
    const place::Function band[] = {{"tex_stream_band_from_thresholds", &hooks->stream_band.value, &stream_band}};
    if (const std::string e = place::replace_all(base, band, TARGET, "texture detail"); !e.empty()) {
        warn("hook: " + e + "; " + without);
        return;
    }
    vicious_gpu_cardmem_texture_drop_placed();
    if (!hooks->stream_rise.some ||
        !core::step_on("14.224a", "VICIOUS_TEXTURE_AT_SPEED", "textures sharpen as fast as the player drives"))
        return;
    const place::Function rise[] = {{"tex_stream_band_rise", &hooks->stream_rise.value, &stream_rise}};
    if (const std::string e = place::replace_all(base, rise, TARGET, "textures at speed"); !e.empty())
        warn("hook: " + e + "; textures stay coarse from 28 m/s on");
}

namespace {

// How far the sun's shadows reach, in the title's own measure (2.5 at High): its third and fourth
// ranges end at 40 m times (reach / 3 + 2 / 3) and at 159 m times (reach * 2 / 3 + 1 / 3), and all
// it draws, culls and fades for them follows. 1.28 takes High's 318 m to 392 m; the player's other
// choices, 1.6 and 2 (VICIOUS_SUN_REACH), to 477 and 583 m, the last range's map spread over more.
constexpr size_t SUN_REACH_AT = 0x1C;
float g_sun_reach = 1.28f;

std::atomic<uintptr_t> SUN_SHADOW_QUALITY{0};

void sun_shadow_quality(const uint8_t* settings, uint8_t* out) {
    reinterpret_cast<void (*)(const uint8_t*, uint8_t*)>(SUN_SHADOW_QUALITY.load(std::memory_order_acquire))(settings, out);
    float reach;
    std::memcpy(&reach, out + SUN_REACH_AT, sizeof reach);
    if (!(reach > 0.0f)) return;
    reach *= g_sun_reach;
    std::memcpy(out + SUN_REACH_AT, &reach, sizeof reach);
}

}  // namespace

// The sun's shadows reach further than the title's setting has them, in the image at `base`, if it is
// a build we have it for. Call before the title runs.
void sun_shadow_reach(std::string_view blake3_hex, uintptr_t base) {
    const char* without = "the sun's shadows end where the title has them end";
    if (!core::step_on("14.225", "VICIOUS_SUN_REACH", "the sun's shadows reach further out")) return;
    if (const auto v = hle::env_trimmed("VICIOUS_SUN_REACH")) {
        if (*v == "1.6") g_sun_reach = 1.6f;
        if (*v == "2") g_sun_reach = 2.0f;
    }
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->sun_shadow_quality.some) {
        warn(std::string("hook: none for this build (sun_shadow_quality): ") + without);
        return;
    }
    hooked(base, "sun_shadow_quality", hooks->sun_shadow_quality.value, &sun_shadow_quality, SUN_SHADOW_QUALITY, "sun shadow reach", without);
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
        if (!place::same(base + site.rva, site.bytes)) {
            warn("hook: the height map build's call at title+" + hex(site.rva) +
                 " is not the code the table names: " + without);
            return;
        }
    }
    vicious_hle_rain_hooked(r.range_at);
    if (!hooked(base, "pass_rain_collision_render_prepare_q", r.prepare, &rain_collision_prepared, RAIN_PREPARE,
                "the height range copied with the view", without))
        return;
    constexpr const char* CALL = "the height map build's call";
    for (const vicious_game_mips_call_site& site : r.reads) {
        const std::string e = place::call(base, site, &rain_height_range_read);
        if (e.empty()) {
            debug("hook: " + place::at_text(CALL, site.rva) + " reads the copied height range");
            continue;
        }
        // Its two reads would be of different ranges: the calls changed
        // already are put back.
        hle::log(Level::Error, TARGET,
                 "hook: " + place::at_text(CALL, site.rva) + " not changed after it was compared: " + e +
                     "; the calls changed before it are put back: " + without);
        for (const vicious_game_mips_call_site* s = std::begin(r.reads); s != &site; ++s) {
            uint8_t now[5];
            std::memcpy(now, reinterpret_cast<const void*>(base + s->rva), 5);
            if (const std::string back = place::patch(base + s->rva, now, s->bytes); !back.empty())
                hle::log(Level::Error, TARGET, "hook: " + place::at_text(CALL, s->rva) + " not put back: " + back);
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
    if (!hooked(base, "frame_settings_mgr_apply", m.apply, &settings_applied, SETTINGS_APPLY, "settings",
                "the title's settings are not changed"))
        return;
    const bool live = hooked(base, "frame_settings_mgr_needs_update", m.needs_update, &settings_asked, SETTINGS_ASK,
                             "settings changed while the title runs", "every change waits for the next start");
#ifdef VICIOUS_DIAGNOSTICS
    place::hooked(TARGET, base, "frame_settings_mgr_update", m.update, &settings_updated, SETTINGS_UPDATE, "counted",
                  "its calls are not counted", Level::Debug);
#endif
    vicious_hle_options_hooked(m.current_at, m.pending_flag_at, m.restart_flag_at, m.set_slot, live ? 1 : 0);
}

// ---- a texture just sharpened keeps its levels a moment ----

namespace {

// `tex_mip_request_eligible_q` as it was, and the title's texture slots (a
// pointer to them) and its memory pressure byte.
std::atomic<uintptr_t> MIP_ELIGIBLE{0};
std::atomic<size_t> MIP_SLOTS_AT{0}, MIP_PRESSURE_AT{0};
// When each slot's levels were last asked up (milliseconds, 0: never).
std::array<std::atomic<uint32_t>, 0x10000> MIP_RAISED{};
// Things that ask for a level only now and then (some a little over a second
// apart) let it go in between: with room it stays longer than that.
constexpr uint32_t MIP_HOLD_MS = 4000, MIP_HOLD_TIGHT_MS = 1000;
#ifdef VICIOUS_DIAGNOSTICS
// How many levels at once a slot was asked up by: one, two, three or more.
void mip_step_counted(uint32_t levels) {
    static std::atomic<uint64_t> steps[3], all{0};
    steps[std::min(levels, 3u) - 1].fetch_add(1, std::memory_order_relaxed);
    if ((all.fetch_add(1, std::memory_order_relaxed) + 1) % 8192 == 0)
        info("texture streaming: levels asked up at once since the start: one " + std::to_string(steps[0].load()) + ", two " +
             std::to_string(steps[1].load()) + ", three or more " + std::to_string(steps[2].load()));
}
#endif

// Whether a request of `target` levels for `slot`, let through by the title, is
// to wait: it takes levels away that were asked for less than the hold ago. The
// title asks again each frame, so a real step down comes that much later; one
// that would be taken back at once is not made at all. Never under the title's
// memory pressure.
bool mip_held(uint16_t slot, uint8_t target) {
    const size_t slots_at = MIP_SLOTS_AT.load(std::memory_order_relaxed);
    if (slots_at == 0) return false;
    // The title's pointer and the slot the title is asking about (+13: the
    // levels last asked for).
    const size_t slots = get<size_t>(slots_at);
    if (slots == 0) return false;
    const uint8_t asked = get<uint8_t>(slots + 16 * size_t(slot) + 13);
    if (target == asked) return false;
    using std::chrono::milliseconds;
    const uint32_t now =
        uint32_t(std::chrono::duration_cast<milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()) | 1;
    if (target > asked) {
#ifdef VICIOUS_DIAGNOSTICS
        mip_step_counted(uint32_t(target) - asked);
#endif
        MIP_RAISED[slot].store(now, std::memory_order_relaxed);
        return false;
    }
    const uint32_t raised = MIP_RAISED[slot].load(std::memory_order_relaxed);
    if (raised == 0 || now - raised >= MIP_HOLD_MS) return false;
    uint32_t drop = 0;
    if (now - raised >= MIP_HOLD_TIGHT_MS && vicious_gpu_cardmem_band_level(&drop) != 0) return false;
    return get<uint8_t>(MIP_PRESSURE_AT.load(std::memory_order_relaxed)) == 0;
}

// In place of `tex_mip_request_eligible_q(class, slot, job, target, force)`:
// the fifth argument is on the stack and is passed on there; the result is
// al. A forced request is the title's alone.
uint64_t mip_eligible(uint64_t cls, uint64_t slot, uint64_t job, uint64_t target, uint64_t force) {
    auto original = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t)>(
        MIP_ELIGIBLE.load(std::memory_order_acquire));
    const uint64_t result = original(cls, slot, job, target, force);
#ifdef VICIOUS_DIAGNOSTICS
    hle::guards::guard("tex_mip_request_eligible_q", [&] {
        vicious_gpu_texevents_mips_eligible(uint32_t(cls), uint16_t(slot), size_t(job), uint8_t(target),
                                            uint8_t(force) != 0 ? 1 : 0, uint8_t(result) != 0 ? 1 : 0);
    });
#endif
    if (uint8_t(result) != 0 && uint8_t(force) == 0 && mip_held(uint16_t(slot), uint8_t(target))) return 0;
    return result;
}

}  // namespace

// Detours mip streaming's yes or no in the image at `base`, if it is a build we
// have it for: around a moving car textures went up a level and down again
// within a second many hundred times a minute, each time a read, a copy and a
// change on the screen. Levels stay for four seconds once asked for, for one
// while far textures are thinned.
// Call before the title runs.
void mip_hold(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->mip_counts.some) {
        debug("hook: none for this build (mip levels held): the title's own way");
        return;
    }
    const vicious_game_hooks_mip_counts& m = hooks->mip_counts.value;
    MIP_PRESSURE_AT.store(base + m.pressure, std::memory_order_relaxed);
    MIP_SLOTS_AT.store(base + m.slots, std::memory_order_release);
    // The table is for this exact image (its hash), mapped at `base`, and no
    // title code runs yet.
    const std::string e = place::detour(base, m.eligible, &mip_eligible, MIP_ELIGIBLE);
    if (e.empty())
        info("texture streaming: levels just asked for stay " + std::to_string(MIP_HOLD_MS) + " ms");
    else
        warn("hook: tex_mip_request_eligible_q at title+" + hex(m.eligible.rva) + " not placed: " + e);
}

// ---- mip counts (diagnostics) ----

#ifdef VICIOUS_DIAGNOSTICS
namespace {

// Mip streaming's decisions as they were, for the diagnostics counts
// (texevents mips): add entry, lower caps, records' expiry, handle release,
// record init, owner band (the swap-in's count is taken by its replacement,
// cpp\app\mips.cpp, eligible's by mip_hold's detour).
std::array<std::atomic<uintptr_t>, 6> MIP_COUNTS{};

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

// In place of `tex_stream_budget_lower_caps(&saved, shortfall, lo, hi)`.
uint64_t mip_lower_caps(uint64_t saved, uint64_t shortfall, uint64_t lo, uint64_t hi) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(1);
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
    auto original = mip_original<uint64_t (*)(uint64_t)>(2);
    hle::guards::guard("tex_stream_records_expire_q", [] { vicious_gpu_texevents_mips_expiring(1); });
    const uint64_t result = original(map);
    hle::guards::guard("tex_stream_records_expire_q", [] { vicious_gpu_texevents_mips_expiring(0); });
    return result;
}

// In place of `tex_stream_handle_release(&handle)`: a live handle counted
// before the call (which clears it).
uint64_t mip_release(uint64_t handle) {
    auto original = mip_original<uint64_t (*)(uint64_t)>(3);
    // The title's handle dword, alive through its own call.
    if (handle != 0 && (get<uint32_t>(size_t(handle)) & 0x1FFFFFFF) != 0)
        hle::guards::guard("tex_stream_handle_release", [] { vicious_gpu_texevents_mips_released(); });
    return original(handle);
}

// In place of `tex_stream_record_init_q`: seven arguments, the last three on
// the stack (the sixth a float, passed on by its bits).
uint64_t mip_record_init(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t)>(4);
    hle::guards::guard("tex_stream_record_init_q", [] { vicious_gpu_texevents_mips_record_made(); });
    return original(a, b, c, d, e, f, g);
}

// In place of `tex_stream_owner_set_band(owner, band)`: the owner's band (+13
// bits 4-6) read before the call.
uint64_t mip_set_band(uint64_t owner, uint64_t band) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t)>(5);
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
    const place::Function detours[] = {
        {"tex_mip_job_add_entry_q", &m.add_entry, &mip_add_entry},
        {"tex_stream_budget_lower_caps", &m.lower_caps, &mip_lower_caps},
        {"tex_stream_records_expire_q", &m.expire, &mip_expire},
        {"tex_stream_handle_release", &m.release, &mip_release},
        {"tex_stream_record_init_q", &m.record_init, &mip_record_init},
        {"tex_stream_owner_set_band", &m.set_band, &mip_set_band},
    };
    for (size_t i = 0; i < std::size(detours); ++i)
        place::hooked(TARGET, base, detours[i].name, *detours[i].title, detours[i].hook, MIP_COUNTS[i], "mip counts", {},
                      Level::Debug);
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
    std::array<vicious_gpu_texevents_plane, 8> present;
    size_t n = 0;
    for (size_t plane = 0; plane < std::min(planes, present.size()); ++plane) {
        // As above: the set's planes, 16 bytes each.
        const size_t at = p + sets_at + set_stride * size_t(set) + plane_stride * plane;
        const uint64_t buffer = get<uint64_t>(at);
        const uint32_t allocate = get<uint32_t>(at + 8);
        if (allocate != 0 && buffer != 0) present[n++] = {uint32_t(plane), 0, size_t(buffer)};
    }
    vicious_gpu_texevents_video_written(p, set, present.data(), n);
}

// In place of `tex_bink_writeback_frame_planes(player)`: the function itself
// (it only writes cache lines back), then, as it decides, the present planes
// of the set just decoded are told to the texture events (video_written) with
// their pointers, or why it did nothing. Wrapped: one argument in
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
// image at `base`, if it is a build we have it for: each plane of the set just
// decoded goes up whole into the host textures at its address (texevents).
// Call before the title runs.
void video_planes(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->video_planes.some) {
        warn("hook: none for this build (video planes): video planes get no statement of their write-back (texture "
             "events)");
        return;
    }
    const vicious_game_hooks_video_planes& v = hooks->video_planes.value;
    const size_t fields[9] = {v.no_textures_at, v.state_at,     size_t(v.playing), v.set_at,        v.sets_at,
                              v.set_stride,     v.plane_stride, size_t(v.sets),    size_t(v.planes)};
    for (size_t i = 0; i < 9; ++i) VIDEO_FIELDS[i].store(fields[i], std::memory_order_relaxed);
    hooked(base, "tex_bink_writeback_frame_planes", v.writeback, &planes_written_back, WRITEBACK, "texture events",
           "video planes get no statement of their write-back (texture events)");
}

}  // namespace vicious::app::hooks
