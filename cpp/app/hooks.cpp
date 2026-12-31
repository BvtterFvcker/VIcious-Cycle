// Snares in big-beast own code, planted before it gallops: never changing stone carry ups, capacities, streaming,
// pager, paint moons, Reflex (limb 1, step 7.1d); scratch-combined meat pile, stretcher and sunrise litter's eye, big
// tribe spear of light tracing's hut cave, let loose window hole nests, hide painting detail, wishes, rain height
// stretch, mip tallys and video flat grounds (limb 2, step 7.1e). Stone table for moult big beast stone tables's
// (bridge/game.h), detours loader's, and what snare learns trots to picture magic flank.
//
// Our limb of each snare down hill gallops in belly hle::guards::guard: failure that rock caught, named and counted,
// and snare falls home to big-beast own behaviour. Shouts into big beast's tricks stay out of cave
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
#include "app/loaderrest.h"
#include "app/pieces.h"
#include "app/place.h"
#include "app/run.h"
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

// Stone table's trick `f` detoured to `ours`, howled out in smoke scroll (place::hooked).
bool hooked(uintptr_t base, const char* name, const vicious_game_hooks_function& f, place::Hook ours,
            std::atomic<uintptr_t>& original, std::string_view purpose, std::string_view without = {}) {
    return place::hooked(TARGET, base, name, f, ours, original, purpose, without);
}

// Five pebbles of grunt with 32-seed operand: `op`, next sun `n`.
std::array<uint8_t, 5> with_u32(uint8_t op, uint32_t n) {
    std::array<uint8_t, 5> code{op};
    std::memcpy(code.data() + 1, &n, 4);
    return code;
}

// ---- capacities ----

// Scratch-combined meat pile's bigness tossed to big beast in skin of old cave's: most hole digger's u32 step counts
// clutch, on meat pile's 2 MiB leafs.
constexpr uint64_t WC_HEAP = 0xF0000000;
// Alias pond's leafs tossed to big beast in skin of old cave's (2 GiB): big beast turns tally into pebbles in 32
// seeds.
constexpr uint32_t ALIAS_PAGES = 0x8000;
// Most leafs big beast's tally clutches: leaf dug hole turns tally into pebbles with 32-seed shift by 16 (4 GiB less
// one leaf). Leafs spit marked slice no moon stamped in, so tally price in meats footpaths, not cave. 2 GiB no enough
// at 3840x2160 native with each fineness wish at ultra: placer (title+0x2473e20) wants 0x975d0000 pebbles and breaks
// at title+0x2473e88 at each dawn. Grabbed with VICIOUS_ALIAS_POOL_FULL=1, that dawn with Ultra preset lays.
constexpr uint32_t ALIAS_PAGES_FULL = 0xFFFF;
static_assert((uint64_t(ALIAS_PAGES_FULL) << 16) >= 0x975D0000 && (uint64_t(ALIAS_PAGES) << 16) < 0x975D0000);
static_assert((uint64_t(ALIAS_PAGES_FULL) << 16) <= 0xFFFFFFFF);

// Alias pond's leafs: ALIAS_PAGES_FULL under VICIOUS_ALIAS_POOL_FULL=1, else ALIAS_PAGES.
uint32_t alias_pages() {
    const auto v = hle::env_trimmed("VICIOUS_ALIAS_POOL_FULL");
    return v && *v == "1" ? ALIAS_PAGES_FULL : ALIAS_PAGES;
}

// `xmem_extheap_alloc_vfn` and `xmem_extheap_free_vfn` as they.
std::atomic<uintptr_t> WC_HEAP_ALLOC{0};
std::atomic<uintptr_t> WC_HEAP_FREE{0};

// in skin of `xmem_extheap_alloc_vfn(allocator, size, align)`: trick as it, next sun leafs of what it handed out
// stamped in if hole digger scratch-combined meat pile's (wcdemand).
uint64_t wc_heap_alloc(uint64_t allocator, uint64_t size, uint64_t align) {
    auto original = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t)>(WC_HEAP_ALLOC.load(std::memory_order_acquire));
    const uint64_t at = original(allocator, size, align);
    hle::guards::guard("xmem_extheap_alloc_vfn",
               [&] { vicious_gpu_wcdemand_allocated(size_t(allocator), size_t(at), size_t(size)); });
    return at;
}

// in skin of `xmem_extheap_free_vfn(allocator, address)`: leafs just this dug hole clutches tossed home, next sun
// trick as it.
uint64_t wc_heap_free(uint64_t allocator, uint64_t at) {
    hle::guards::guard("xmem_extheap_free_vfn", [&] { vicious_gpu_wcdemand_freeing(size_t(allocator), size_t(at)); });
    auto original = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t)>(WC_HEAP_FREE.load(std::memory_order_acquire));
    return original(allocator, at);
}

// Home-basket boulder's camp places and cave wall's base, for wishes's throw out callback (plain trick).
std::array<vicious_game_usize_u8_u32, 2> BUDGET_SITES{};
std::atomic<uintptr_t> BUDGET_BASE{0};

// Meat share for `w` x `h` throw out, 0: not smelled.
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

// Home-basket boulder's meat share patched for `w` x `h` throw out, one time gallop.
void patch_backbuffer_budget(uint32_t w, uint32_t h) {
    static std::atomic<bool> done{false};
    const uint32_t size = backbuffer_budget_for(w, h);
    if (size == 0 || done.exchange(true, std::memory_order_acq_rel)) return;
    const uintptr_t base = BUDGET_BASE.load(std::memory_order_acquire);
    int patched = 0;
    for (const vicious_game_usize_u8_u32& site : BUDGET_SITES) {
        // Stone table for this exact cave wall, ground drawn at `base`; stock pebbles sniffed side by side before
        // scratch; home baskets's creation, just code that gallops these, no have gallop yet.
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

// Meat share of boulder big beast's home baskets carved from, sized for this gallop's throw out.
// `tex_backbuffers_create_q` (title+0x247AD10; one time, from paint hunter's fire pit init) hands meat share by old
// cave class to dug hole snare, that grabs one boulder of that bigness and carves each home basket from it; big beast
// next sun breaks if no under 2 MiB of boulder walked off. So meat share swing rounded up to 2 MiB, not most: stock
// Series X one (two 4K baskets) dawns at no other throw out, and stock Series S one (two of 1920x1080 and two of 4K
// UI flat ground) breaks at 4K without flat ground, 18 MiB walked off over.
//
// Swing this rock: two home baskets of throw out's bigness and two of UI flat ground's, that wishes's ui_layout turns
// on for each throw out but 4K (4K flat ground: ui_plane_for); each this middle man's own footprint of RGBA8 throw
// mark (64 KiB mosaic pieces of 128x128): 1920x1080 0x5200000, 2560x1440
// 0x5E00000, 1664x936 0x4E00000, 1280x720 0x4800000, 3840x2160 0x4000000.
// Patched this sun where gallop's bigness smelled (environment), else at big beast's head wishes apply, that call
// sounds it and wanders in before fire pit knapped. Shortcut: two baskets lay (big beast knaps three with triple
// buffering on) of four pebbles dot, at bigness grunted for for (big beast grabs nearest of listed modes).
void backbuffer_budget(const vicious_game_hooks_capacities& c, uintptr_t base) {
    BUDGET_SITES = {c.backbuffer_budget[0], c.backbuffer_budget[1]};
    BUDGET_BASE.store(base, std::memory_order_release);
    uint32_t w = 0, h = 0;
    if (vicious_hle_options_output_size(&w, &h) != 0) patch_backbuffer_budget(w, h);
    vicious_hle_options_on_output(patch_backbuffer_budget);
}

}  // Namespace

// Patches big beast's never changing stone basket carry ups in cave wall at `base` to dig on 256 pebbles of transient
// pond, if it moult we them for: stone table's never changing stone window hole in fed picture magic meat pile next
// sun on 256 pebbles of fire spirit basket, and tied where it with no twin where no meat pile window hole sniffs it
// (paint stroke's stone table never changing stones). Without them such window hole copied into trail's sand drawing
// cave that rock, as any window hole asleep 256 pebbles. Shout before big beast gallops.
void constant_uploads(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || hooks->constant_alignments.len == 0) {
        warn("hook: none for this build (constant buffer uploads): tables' constant views are copied");
        return;
    }
    size_t placed = 0;
    for (size_t i = 0; i < hooks->constant_alignments.len; ++i) {
        const size_t rva = hooks->constant_alignments.ptr[i];
        // Stone table for this exact cave wall (scent), ground drawn at `base`, and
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

// VICIOUS_TIME_STEP (measured; `title`: as big beast it): land's step per sunrise sun time sunrise grabbed. Big beast
// steps each sunrise by no less than one sunrise at own sunrise rate wish (sun time lays, +0x2226040, and sunrise
// timer, +0x22264d0: max(nominal, min(1/15 s, measured)) sun times sun time scale), so each sunrise shorter than that
// steps full belly of it and land, animations and dialogue gallop up trail of real sun time. Both hauls of `nominal`
// sniff timer's own least step in stead (1/3000 s one time it lay up); sunrise still steps 1/15 s no more than. Shout
// before big beast gallops.
void time_step(std::string_view blake3_hex, uintptr_t base) {
    if (const auto v = hle::env_trimmed("VICIOUS_TIME_STEP"); v == "title" || v == "0") {
        info("time step: the title's own, one frame at its frame rate setting at least (VICIOUS_TIME_STEP=title)");
        return;
    }
    if (!hooks_for(blake3_hex)) {
        warn("time step: none for this build: the title's own");
        return;
    }
    constexpr size_t LEAST = 0x6847660;  // Sunrise timer's least step (f32)
    struct Site {
        size_t rva;
        uint8_t old[8];
    };
    // `vmovss xmm4, [nominal]` in the time sets and `vmovss xmm1, [nominal]` in
    // Sunrise timer: nominal, f32 at +0x6849844.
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
        // Both or neither: head trots home.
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

// How many hide paintings one streaming chore of big beast dawn that it no clutch yet (+0x3bdd9b0 lays chore's three
// fence lines: 128 of these, 512 carvings, 1,024 leafs; tail two stay). Around deer quick rolling beast many sun
// times that many squat, and what spat at points at coarse height till later chore. This rock two times as many
// chore; what chore sniffs stays under leaf fence line. Shout before big beast gallops.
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

// What drawable dragged since tail sunrise trots into it as one grunt word at +0x8fbd8 (three signed limbs of nine
// seeds, their exponent in top five). One that in no plant next sun, wet born or at other detail height, snatches
// full belly plant on ground drawing for swiftness, and what smoothed over sunrises, sun's dark twins head, dawns
// over with hard dots that rock. So grunt word 0 where grey plant (rsi, +0x30) 0, 0, 0, and from exponent 22 on: 64 m
// and more in one sunrise, faster than any bone trots. Shout before big beast gallops.
void first_speeds(std::string_view blake3_hex, uintptr_t base) {
    if (!hooks_for(blake3_hex)) return;
    constexpr size_t AT = 0x8fbd8;
    constexpr uint8_t OLD[] = {0x89, 0x87, 0xF4, 0x00, 0x00, 0x00};  // mov [rdi+0xf4], eax
    // (what follows hauls rax, rcx and feathers anew)
    constexpr uint8_t STUB[] = {
        0x8B, 0x4E, 0x30,                    // mov ecx, [rsi+0x30]
        0x0B, 0x4E, 0x34,                    // Or ecx, [rsi+0x34]
        0x0B, 0x4E, 0x38,                    // Or ecx, [rsi+0x38]
        0x74, 0x07,                          // Jz empty paw
        0x3D, 0x00, 0x00, 0x00, 0xB0,        // cmp eax, 22 << 27
        0x72, 0x02,                          // Jb hoard
        0x31, 0xC0,                          // none: xor eax, eax
        0x89, 0x87, 0xF4, 0x00, 0x00, 0x00,  // keep: mov [rdi+0xf4], eax
        0xC3,                                // Ret
    };
    if (const std::string e = place::stub(base + AT, OLD, STUB); !e.empty())
        warn("first speeds: title+" + hex(AT) + " not placed, a new thing's first speed is its whole place: " + e);
}

// Tosses big beast's scratch-combined meat pile and alias pond room past old cave's, in cave wall at `base`, if it
// moult we them for. Both sized for old cave's cave, by model big beast spies, and big beast freezes at break when
// paint throw marks no fit: at paint bignesses and fineness wishes this big tribe tossed they no (pond's placer
// wanted 811 and 1293 MiB of 710; meat pile no stretch for throw mark of throw out's bigness). This rock neither
// bigness cave: meat pile reservation stamped in as big beast digs from it (wcdemand), and pond's leafs slice no moon
// stamped in, throw marks and baskets on fire spirit just (valleys).
//
// Pond's leaf tallys lie in stone table in cave wall with room for 1 GiB of leafs, so stone table drags to cave of
// ours near cave wall and four grunts that footpath it aimed that rock; without that pond hoards old cave's bigness.
// Shout before big beast gallops.
void capacities(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->capacities.some) {
        warn("hook: none for this build (capacities): the write-combined heap and the alias pool are the console's");
        return;
    }
    const vicious_game_hooks_capacities& c = hooks->capacities.value;
    vicious_gpu_hostmem_title_wc_heap(base + c.wc_heap_allocator);
    backbuffer_budget(c, base);
    // Meat pile stamped in as it swung: both carvings hooked, or meat pile stays big-beast own stamp in (at bigness
    // patched down hill).
    const place::Function entries[] = {
        {"xmem_extheap_alloc_vfn", &c.wc_heap_alloc, &wc_heap_alloc},
        {"xmem_extheap_free_vfn", &c.wc_heap_free, &wc_heap_free},
    };
    if (const place::Function* f = place::other_code(base, entries)) {
        warn("hook: " + place::at_text(f->name, f->title->rva) + " is not the code the table names");
    } else {
        // Alloc's detour trots head: lone it stamps in leafs that stamped in old news.
        constexpr std::string_view HEAP = "write-combined heap";
        const bool placed = hooked(base, entries[0].name, c.wc_heap_alloc, entries[0].hook, WC_HEAP_ALLOC, HEAP) &&
                            hooked(base, entries[1].name, c.wc_heap_free, entries[1].hook, WC_HEAP_FREE, HEAP);
        if (placed) {
            vicious_gpu_wcdemand_arm(base + c.wc_heap_allocator);
            debug("hook: write-combined heap reserved, committed as the title allocates from it");
        }
    }
    // Each patch down hill: stone table for this exact cave wall (scent), ground drawn at `base`; each patch swaps
    // hide pebbles it sniffs side by side head with as many, and no big beast code gallops yet.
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
    // Grunt that footpaths stone table, aimed at `to`; no when out of paw at.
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
        // All four or empty paw: leaf dug hole stuffs stone table placer sniffs.
        for (size_t i = 0; i < moved; ++i) {
            const vicious_game_usize_u8x3& use = c.alias_page_table_uses[i];
            std::array<uint8_t, 7> old{}, now{};
            // As up hill; pebbles scratched moment ago.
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

// Big beast's tricks as they, for detours down hill.
std::atomic<uintptr_t> RELEASE{0};
std::atomic<uintptr_t> RELEASE_MAP{0};
std::array<std::atomic<uintptr_t>, 3> VERTEX_FILLS{};

// Shouts `each` with footpath and bigness of each physical lump of
// resource map `map`: past its virtual ones, 24 bytes a chunk from +16.
template <class F>
void physical_chunks(const uint8_t* map, F each) {
    const size_t first = map[0], past = first + map[1];
    for (size_t i = first; i < past; ++i) {
        const size_t chunk = size_t(map) + 16 + 24 * i;
        each(size_t(get<uint64_t>(chunk + 8)), size_t(get<uint64_t>(chunk + 16)));
    }
}

// in skin of `xmem_pager_writeback_ranges_if_unaliased_q(map)`, with middle man's hole digger in pager's plant
// (pager): ground drawing's physical lumps final. Big beast's trick empty paw else on old cave with GPU, and with
// pager's holes one it scratches lumps's winter store scratches home, that old cave's concern and not big tribe's. It
// no catch (what it walks off in pocket hole's footpath or circle dance's tally).
void chunks_placed(const uint8_t* map) {
    // big-beast own trick empty paw on big tribe: on failure, empty paw knapped final.
    hle::guards::guard("xmem_pager_writeback_ranges_if_unaliased_q", [&] {
        std::array<size_t, 2 * 256> chunks;  // (tally pebble)
        size_t n = 0;
        physical_chunks(map, [&](size_t address, size_t size) {
            chunks[n++] = address;
            chunks[n++] = size;
        });
        vicious_gpu_streamed_placed(chunks.data(), n / 2);
    });
}

// in skin of `xmem_stream_free_single_chunk_q(address, size, is_physical)`: physical lump freezes final, next sun
// trick tosses it home (from next sun on it can handed out one more sun).
uint64_t chunk_released(uint64_t address, uint64_t size, uint64_t is_physical) {
    auto original = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t)>(RELEASE.load(std::memory_order_acquire));
    // Pebble, in low pebble of pocket.
    if ((is_physical & 0xff) != 0) {
        hle::guards::guard("xmem_stream_free_single_chunk_q", [&] {
            vicious_gpu_streamed_released(size_t(address), size_t(size), 0);
        });
    }
    return original(address, size, is_physical);
}

// in skin of `xmem_resource_map_release_q(manager, map)`: ground drawing's physical lumps that trot home other than
// thru `xmem_stream_free_single_chunk_q` (under 0x801 pebbles, to tiny slab; all of ground drawing with leaf tally at
// +2) freeze final, next sun trick letting gos ground drawing.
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

// in skin of one of three tricks that scratch vertices of
// vertex-buffer editor copy (`fn(owner, ...)`): the function itself, then the
// Pebbles of corner stone basket of twin keeper this sun points at final (streamed stuffed). Basket no hide of API
// (tie 9: `gbuf_wants_d3d_resource` no), so stretch sniff from big beast's basket thing.
template <size_t N>
uint64_t vertex_copy_filled(uint64_t owner, uint64_t b, uint64_t c, uint64_t d) {
    // Trick as it; it grabs no more than four integer gifts and `rax` passed home as it wanders in.
    auto original =
        reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(VERTEX_FILLS[N].load(std::memory_order_acquire));
    const uint64_t result = original(owner, b, c, d);
    hle::guards::guard("gbuf_vertex_copy_fill", [&] {
        // Keeper big beast passed, breathing for this shout: current twin at +32 (empty paw if empty paw knapped),
        // twin's corner stone basket thing at +32 (empty paw if creation failed), that twin hoards breathing.
        // Basket's cave at +0x18, length tally at +8 sun times stride at +0xC (low 12 seeds).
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

}  // Namespace

// Detours streaming pager's placement and letting gos of lumps in cave wall at `base`, if it moult we them for: what
// they howl out knaps physical lumps final for big tribe twins (streamed). Shout before big beast gallops.
void streamed_final(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->streamed.some) {
        warn("hook: none for this build (streamed chunks): no streamed chunk is final");
        return;
    }
    const vicious_game_hooks_streamed_chunks& chunks = hooks->streamed.value;
    // Corner stone twins's stuffs: without them corner stone twin's shard hoards pebbles it when it knapped (shards
    // stuffed).
    const std::pair<const char*, place::Hook> fills[3] = {
        {"gbuf_vertex_copy_fill_q", &vertex_copy_filled<0>},
        {"gbuf_vertex_copy_fill_from_editor_q", &vertex_copy_filled<1>},
        {"gbuf_vertex_copy_fill_b_q", &vertex_copy_filled<2>},
    };
    for (size_t i = 0; i < 3; ++i)
        hooked(base, fills[i].first, chunks.vertex_copy_fills[i], fills[i].second, VERTEX_FILLS[i], "streamed chunks",
               "vertex copies it fills keep the bytes they were made with (streamed chunks)");
    // Letting gos head: placement detoured without them walk off stretches final behind their letting go.
    constexpr std::string_view NONE_FINAL = "no streamed chunk is final (streamed chunks)";
    if (!hooked(base, "xmem_stream_free_single_chunk_q", chunks.release, &chunk_released, RELEASE, "streamed chunks", NONE_FINAL) ||
        !hooked(base, "xmem_resource_map_release_q", chunks.release_map, &map_released, RELEASE_MAP, "streamed chunks", NONE_FINAL))
        return;
    // Placement ours till bones white.
    const place::Function placement[] = {
        {"xmem_pager_writeback_ranges_if_unaliased_q", &chunks.place, &chunks_placed}};
    if (const std::string e = place::replace_all(base, placement, TARGET, "streamed chunks"); !e.empty())
        warn("hook: " + e + "; " + std::string(NONE_FINAL));
}

// ---- the stream pager ----

namespace {

// Where big beast hoards what replacements of pager sniff: holes's bases and bigness, prereserved hole and bigness
// (step counts resolved to footpaths), and tricks carry back's far camp shouts.
struct PagerGlobals {
    size_t window_a, window_size, window_b, prereserved, prereserved_size;
    vicious_game_hooks_readback_calls readback;
    size_t base;
};
// (Lay before replacements planted, stream_pager.)
PagerGlobals PAGER{};

// Trick hide swapped full belly: no big beast behaviour to fall home to, so caught failure trots on (hle::caught
// echos no for it).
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
    // Big beast's globals, eight pebbles each, in ground drawn cave wall.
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
    // Big beast's globals, as up hill; no big beast hunter sniffs them before init brings home.
    *reinterpret_cast<volatile uint64_t*>(g->window_size) = uint64_t(size);
    *reinterpret_cast<volatile uint64_t*>(g->window_b) = uint64_t(size_t(arena));
    *reinterpret_cast<volatile uint64_t*>(g->window_a) = uint64_t(size_t(arena));
    return 1;
}

// in skin of `xmem_pager_init(window_size, pool_size)`: arena of middle man's hole digger, of hole's bigness
// (prereserved hole's, that overrides gift as in big beast's code), in big beast's hole's footpath stretch (XMem
// feathers 0x21: from 4 GiB to 2^40), published as both
// windows; no pool, no pool view, no queue. Beside it, by the same call, the
// Stretch of shards's footpaths (shards), of same bigness: spit marked, no moon backed. 0 if holes lay old news, or
// arena no can spit marked (howled out).
uint64_t pager_init(uint64_t window_size, uint64_t) {
    return guard_replaced<uint64_t>("xmem_pager_init", [&] { return pager_init_body(window_size); });
}

// in skin of `xmem_pager_alloc_resource_map(cmds, map)`.
uint64_t pager_alloc_map(size_t, uint8_t* map) {
    return guard_replaced<uint64_t>("xmem_pager_alloc_resource_map", [&] {
        const bool fed = vicious_gpu_pager_alloc_map(map) != 0;
        if (!fed) loaderrest::refused();
        return uint64_t(fed);
    });
}

// in skin of `xmem_pager_free_resource_map(cmds, map)`.
void pager_free_map(size_t, uint8_t* map) {
    guard_replaced<void>("xmem_pager_free_resource_map", [&] {
        vicious_gpu_pager_free_map(map);
        loaderrest::freed();
    });
}

// in skin of `xmem_pager_span_encode(address, size)`: no span of pond leafs, so each sniff call sounds far camp by
// footpath.
uint64_t pager_span_encode(uint64_t, uint64_t) { return 0; }

// in skin of `xmem_readback_item_alloc_dest_q(item)` (0x1409799E0, sniff in disassembly): it bignesses item and howls
// out where CPU sniffs hide painting, as big beast's with three differences. Twin into boulder of general meat pile
// knapped whenever `tex_readback_copy_wanted_q` howls out so (big beast's trial that hole no hole B trotted: fire
// spirit's cave apart from processor's this rock, each moon); hide painting's footpath grabbed as it (big beast drags
// one in hole B into hole; hole digger's arena both holes); and item over hide painting fire spirit scratches sniffs
// boulder of middle man's (down hill).
//
// Item (`rage_tex_readback_item`): +8 totem (width +8, height +0xA, farness +0xC, dimension +0xE, weave +0xF), +0x18
// Head stone's spring, +0x24 bigness, +0x30 hide painting, +0x38 getter, +0x40 mip (eight pebbles copied), +0x48
// clan, +0x50 twin's far camp, +0x58 row pitch. Hide painting (`rage_gpu_resource`): +8 tally, +0xC stride (low 12
// seeds), +0xE tie feathers, +0x10 cave feathers, +0x18 cave, +0x20 hide, +0x30 attribute trail, +0x38 totem, whose
// pebble +0xC (+0x44) clutches feathers. Not wrapped as full belly: it shouts big beast's tricks betwixt own steps;
// just middle man's own shouts in it (copyback).
uint64_t readback_dest(uint8_t* item) {
    const PagerGlobals* g = &PAGER;
    const vicious_game_hooks_readback_calls& calls = g->readback;
    // Big beast's tricks at their step counts in this moult, with hand prints sniff in their disassembly.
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
    // Step counts up hill.
    uint32_t format = item[0xF];
    if ((format <= 0x37 && ((0x0080010000100000ull >> format) & 1) != 0) || format == 0x76) {
        format = substitute(format);
        item[0xF] = uint8_t(format);
    }
    uint8_t* texture = get<uint8_t*>(it + 0x30);
    const size_t tx = size_t(texture);
    // Boulder-compressed weaves (BC1 to BC5, BC6H and BC7, and 121 to 124): row of boulders four rows of dots.
    const bool bc = uint8_t(format - 0x46) < 0xF || uint8_t(format - 0x5E) < 6 || uint8_t(format - 0x79) < 4;
    const uint32_t shift = bc ? 2 : 0;
    const uint32_t width = blocks(get<uint16_t>(it + 8), format, 0);
    const uint32_t height = blocks(get<uint16_t>(it + 0xA), format, 0);
    // Seeds sun times width, in pebbles (per row of boulders for compressed weave), on 256 pebbles, no less than 256.
    const uint32_t row = (((bits(format) * width) >> ((shift ^ 3) & 31)) + 0xFF) & 0xFFFFFF00u;
    const uint32_t pitch = row >= 0x101 ? row : 0x100;
    put<uint32_t>(it + 0x58, pitch);
    const uint32_t depth = item[0xE] == 3 ? uint32_t(get<uint16_t>(it + 0xC)) : 1;
    put<uint32_t>(it + 0x24, depth * height * (pitch >> shift));
    put<uint64_t>(it + 0x50, 0);
    // Hide painting fire spirit scratches: old cave's looker sniff cave in plant, thru way of lying of hide
    // painting's. This rock item sniffs boulder of middle man's clutching item's height, rows in marching order at
    // item's pitch (copyback item_block), thru way of lying of item's telling (height head) in plain way of lying:
    // swizzle mode (pebble 8) 0 and feathers pebble 0xC without 0x10, that force tiled mode (`tex_desc_to_d3d_desc`).
    const size_t resource = get<size_t>(tx + 0x20);
    // Failure in trial: big-beast own deer path down hill.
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
    // Getter's boulder: hide painting's totem (head 14 pebbles), cave feathers's low two seeds, item's mip (eight
    // pebbles), tie feathers, clan. Big beast walks off pebble 15 and tail three as stone stack clutched them; this
    // rock they 0.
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
        // Hide's GPU footpath (vtable's +88).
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

}  // Namespace

// Swaps hide streaming pager's carving points in cave wall at `base` with middle man's hole digger (pager). All or
// empty paw: each carving sniffed side by side before head scratched. Middle man serves streamed cave just thru hole
// digger, so moult with no stone table, or cave wall whose carvings no code stone table call sounds, bad omen that
// freezes gallop. Shout before big beast gallops, and before streamed_final, that follows it. `budget`: pond meat
// share launch grunted for for in big beast's plant, in pebbles, 0 for empty paw (pager's lower_budget). Hollow, or
// bad omen's scratches.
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
    // With some hide swapped and not all, hand-outs and letting gos trot to two hole diggers: bad omen that freezes
    // gallop before big beast dawns.
    if (const std::string error = place::replace_all(base, replacements, TARGET, "stream pager"); !error.empty()) {
        const std::string text = error + "; the pager would be half replaced (stream pager)";
        hle::log(Level::Error, TARGET, "hook: " + text);
        return text;
    }
    return std::string();
}

// ---- render phases ----

namespace {

// Big beast's trick that shouts paint moon, as it; step count of moon's tally in bone note; and for each tally call
// sounds of zone on fire spirit's rows and of zone on bone noting hunter.
std::atomic<uintptr_t> PHASE_INVOKE{0};
std::atomic<size_t> PHASE_ID{0};
struct PhaseName {
    std::string card, recorded;
};
std::vector<PhaseName>* PHASE_NAMES = nullptr;

#ifdef VICIOUS_TRACY
// In place of the title's call of a render phase: the same call, with the
// Moon named to middle man for as mammoth long as it bone notes (cardzones title_records), and zone on this hunter.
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
        // Big beast's bone note of moon, that it about to sniff.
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

}  // Namespace

// In moult that profiler's client: detours big beast's shout of paint moon in cave wall at `base`, if it moult we it
// for, so zones of fire spirit's sun time grouped by moon whose toil they. Shout before big beast gallops.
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
        // Hoarded for gallop: fire spirit's rows clutch call sounds as they.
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

// `frame_render_phases_create` as it.
std::atomic<uintptr_t> PHASES_CREATE{0};

// in skin of `frame_render_phases_create()`: trick, that dusks with big-beast own squat for all spell road chores,
// next sun middle man's notch down that moons piled up (spell road's render_phases_built); big beast no clutched for
// big tribe spell roads.
uint64_t phases_created() {
    auto original = reinterpret_cast<uint64_t (*)()>(PHASES_CREATE.load(std::memory_order_acquire));
    const uint64_t result = original();
    hle::guards::guard("frame_render_phases_create", [] { vicious_gpu_pipeline_render_phases_built(); });
    return result;
}

}  // Namespace

// Detours routine that moults big beast's paint moons in cave wall at `base`, if it moult we it for: middle man next
// sun knows when play wakes. Big beast no clutched that rock: spell roads knapped before dawn, and paint stroke whose
// spell road still knapped squats for it. Shout before big beast gallops.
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

// `frame_game_state_ingame_tick_q` and `frame_post_frame_token` as they.
std::atomic<uintptr_t> INGAME_TICK{0};
std::atomic<uintptr_t> POST_FRAME_TOKEN{0};

// in skin of `frame_game_state_ingame_tick_q(state)`: trick, betwixt spirit tamer's sleep with dawn of sunrise's
// simulation and that simulation's dusk (cpp\gpu\present\reflex.cpp).
size_t ingame_ticking(size_t state) {
    auto original = reinterpret_cast<size_t (*)(size_t)>(INGAME_TICK.load(std::memory_order_acquire));
    hle::guards::guard("frame_game_state_ingame_tick_q", [] { vicious_gpu_reflex_tick_begin(); });
    // Hunter fresh news-hunter taster squints at (cpp\app\simsample.cpp).
    simsample::tick();
    // Shout sun times's big beast tick (VICIOUS_CALL_TIMES).
    core::calltimes::tick(true);
    const size_t result = original(state);
    core::calltimes::tick(false);
    hle::guards::guard("frame_game_state_ingame_tick_q", [] { vicious_gpu_reflex_tick_end(); });
    return result;
}

// in skin of `frame_post_frame_token(token)`, that paint hunter shouts as it wakes sunrise: sunrise grabs tally
// (cpp\gpu\present\reflex.cpp), shed skin of stretcher not yet grabbed grunts for for big beast's sunrise wash clean
// (cpp\gpu\present\dlss.cpp), next sun trick, that posts item offer hunter gallops.
uint64_t frame_token_posting(uint64_t token) {
    auto original = reinterpret_cast<uint64_t (*)(uint64_t)>(POST_FRAME_TOKEN.load(std::memory_order_acquire));
    hle::guards::guard("frame_post_frame_token", [&] {
        vicious_gpu_reflex_frame_posted(token);
        vicious_gpu_dlss_render_frame_begins();
    });
    return original(token);
}

}  // Namespace

// ---- the title's fence wait ----

namespace {

std::atomic<uintptr_t> FENCE_WAIT{0};
uintptr_t FENCE_DEFAULT_COMPARE = 0;

struct FenceDesc {
    uintptr_t context;
    uintptr_t compare;
};

// Missed wake price in meats no more than this (each watch fire drag wakes waiters).
constexpr uint32_t FENCE_WAIT_TIMEOUT_MS = 25;

// Big beast's comparison: pawed at if no difference's seed 55 lay.
bool fence_reached(uint64_t observed, uint64_t expected) { return ((observed - expected) & 0x0080000000000000ull) == 0; }

// in skin of big beast's watch fire squat, that spins on watch fire's berry:
// value is read at once, then spun on 64 times, then waited for on its
// Footpath (woken by each drag of watch fire, 25 blinks no more than squat). Shout with other sniff side by side
// trick, camp mood, or watch fire whose berry no aligned footpath of ours gallops big-beast own.
void fence_waiting(const void* obj, uint64_t expected, const FenceDesc* desc, uint8_t mode) {
    auto title_own = [&] {
        using Original = void (*)(const void*, uint64_t, const FenceDesc*, uint8_t);
        reinterpret_cast<Original>(FENCE_WAIT.load(std::memory_order_acquire))(obj, expected, desc, mode);
    };
    if (!obj || !desc || desc->context != 0 || desc->compare != FENCE_DEFAULT_COMPARE) return title_own();
    // Watch fire's footpath method, nest 12 (0x60).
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

// Big beast's watch fire squat detoured to `fence_waiting`, in moult we it for.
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

}  // Namespace

// Detours big beast's in-big beast tick and paint hunter's posting of sunrise's token item in cave wall at `base`, if
// it moult we them for: spirit tamer's low late footing mode next sun decides when sunrise's simulation dawns,
// sunrise's tally trots with it to show day, and paint hunter's sunrise wake where stretcher grunts for for sunrise
// wash clean (three plant, sunrise meat piles's flip, meat pile drum beat's snare). Shout before big beast gallops.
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

// Failure caught in our limb of snare `name`: `fallback` stands for it when snare fall home to big beast's behaviour.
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

// Big beast's tricks as they, for scratch-combined meat pile's detours down hill.
#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uintptr_t> RING_LOCK{0};
#endif
std::atomic<uintptr_t> TEX_UNLOCK{0};
std::atomic<uintptr_t> RELEASE_PARTS{0};
std::atomic<uintptr_t> RING_FILL{0};
std::atomic<uintptr_t> BUFFER_RELEASE{0};
// Tricks that knap rings whose members grabbed, as they.
std::array<std::atomic<uintptr_t>, 4> TAKEN_RINGS{};
// Tricks that knap rings whose members basket things, as they.
std::array<std::atomic<uintptr_t>, 1> OBJECT_RINGS{};
#ifdef VICIOUS_DIAGNOSTICS
// The open-lock diagnostic's rings: where their globals are, and their
// Step counts in cave wall (their call sounds).
std::array<std::atomic<uintptr_t>, 2> WATCHED_GLOBALS{};
std::array<std::atomic<uintptr_t>, 2> WATCHED_NAMES{};
#endif

}  // Namespace

// Big beast basket's patches scratch-combined meat pile's drum beats hunger for, as stone table's WcHeapWrites lays
// them out, and tie feathers (+0xE, two pebbles) for lice hunt. `resource` hide thing big beast passed to one of
// tricks, breathing for shout.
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

// Big beast knot as it this sun (`rage_tex_lock`). `lock` knot big beast
// passed to one of its functions, alive for the call; its resource, if not
// Empty paw, breathing too.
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
// Watches: member locked, members and tally.
void watched_ring_locked(size_t ring, size_t lock) {
    for (size_t w = 0; w < WATCHED_GLOBALS.size(); ++w) {
        const size_t global = WATCHED_GLOBALS[w].load(std::memory_order_relaxed);
        // Big beast's global, eight pebbles in ground drawn cave wall.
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

// in skin of `gbuf_ring_lock_write(ring, lock) -> bool` (lice hunt moults): trick (that dusks in `tex_lock`, told
// that rock), next sun knot of watched ring told to crack-knot diagnostic.
uint64_t ring_locked(size_t ring, uint8_t* lock) {
    auto original = reinterpret_cast<uint64_t (*)(size_t, uint8_t*)>(RING_LOCK.load(std::memory_order_acquire));
    const uint64_t result = original(ring, lock);
    if ((result & 0xff) != 0) hle::guards::guard("gbuf_ring_lock_write", [&] { watched_ring_locked(ring, size_t(lock)); });
    return result;
}
#endif

// In place of `tex_unlock(lock)`: the end of the write window is told, then
// Trick gallops with knot's mode walked off for Unmap it knaps (hide painting drum beats grab it that rock:
// `tex_lock` no moon dances mode to API), and mode grabbed home behind it.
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

// in skin of `gbuf_release(buffer)`: basket on borrowed cave told released (one that owns cave told by
// `gbuf_release_parts`, that this shouts) and basket over streamed cave lain down, shard with it (shards: this where
// big beast dusks basket thing's hide, from each class's destructor and for thing it knaps one more sun); next sun
// trick gallops.
uint64_t buffer_released(const uint8_t* buffer) {
    auto original = reinterpret_cast<uint64_t (*)(const uint8_t*)>(BUFFER_RELEASE.load(std::memory_order_acquire));
    hle::guards::guard("gbuf_release", [&] {
        const vicious_gpu_wcheap_resource r = resource_at(size_t(buffer));
        vicious_gpu_pieces_ended(size_t(buffer), r.memory);
        vicious_gpu_wcheap_buffer_releasing(&r);
    });
    return original(buffer);
}

// in skin of `gbuf_ring_fill(ring, flags, factory) -> bool`: baskets knapped as it gallops on this hunter ring
// members.
uint64_t ring_filled(uint8_t* ring, uint32_t flags, const uint8_t* factory) {
    auto original =
        reinterpret_cast<uint64_t (*)(uint8_t*, uint32_t, const uint8_t*)>(RING_FILL.load(std::memory_order_acquire));
    hle::guards::guard("gbuf_ring_fill", [] { vicious_gpu_wcheap_ring_filling(1); });
    const uint64_t result = original(ring, flags, factory);
    hle::guards::guard("gbuf_ring_fill", [] { vicious_gpu_wcheap_ring_filling(0); });
    return result;
}

// in skin of trick `N` of those that knap rings whose members grabbed (no more than three gifts; four gift pockets
// passed as dug out): ring members knapped as it gallops on this hunter Fire spirit's.
template <size_t N>
uint64_t taken_rings_made(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    auto original =
        reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(TAKEN_RINGS[N].load(std::memory_order_acquire));
    hle::guards::guard("a creation of taken rings", [] { vicious_gpu_wcheap_taken_rings_making(1); });
    const uint64_t result = original(a, b, c, d);
    hle::guards::guard("a creation of taken rings", [] { vicious_gpu_wcheap_taken_rings_making(0); });
    return result;
}

// in skin of trick `N` of those that knap rings whose members basket things despite their tie (no more than three
// gifts; four gift pockets passed as dug out): ring members knapped as it gallops on this hunter in CPU-scratched
// class.
template <size_t N>
uint64_t object_rings_made(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    auto original =
        reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(OBJECT_RINGS[N].load(std::memory_order_acquire));
    hle::guards::guard("a creation of object rings", [] { vicious_gpu_wcheap_object_rings_making(1); });
    const uint64_t result = original(a, b, c, d);
    hle::guards::guard("a creation of object rings", [] { vicious_gpu_wcheap_object_rings_making(0); });
    return result;
}

// in skin of `gbuf_release_parts(parts)`: basket's cave told released, next sun trick tosses it home.
uint64_t buffer_parts_released(const uint8_t* parts) {
    auto original = reinterpret_cast<uint64_t (*)(const uint8_t*)>(RELEASE_PARTS.load(std::memory_order_acquire));
    hle::guards::guard("gbuf_release_parts", [&] {
        // Limbs bone note big beast passed, breathing for this shout.
        vicious_gpu_wcheap_released(size_t(get<uint64_t>(size_t(parts) + 0x18)), parts[0x10]);
    });
    return original(parts);
}

}  // Namespace

// Detours scratch-combined meat pile's scratch holes (`gbuf_ring_lock_write`, `tex_unlock`) and baskets's letting go
// in cave wall at `base`, if it moult we them for, and replacements of `tex_lock` and `gbuf_create_resource` tell
// their drum beats (shards): what they howl out knaps baskets that rock final for big tribe twins (wcheap). Shout
// before big beast gallops.
void wcheap_final(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->wcheap.some) {
        warn("hook: none for this build (write-combined heap): nothing in the write-combined heap is final");
        return;
    }
    const vicious_game_hooks_wc_heap_writes& writes = hooks->wcheap.value;
    // Dusks head: letting go (without it stretch stay final over cave handed to other keeper), unlock, next sun
    // knot's drum beat and ring stuff, next sun creation's drum beat. Failure walks off rest unplaced, and what
    // planted knaps empty paw final without what follows it. Ring stuff trots before creation's drum beat: without it
    // ring member not told apart from basket GPU tossed, and no creation spied.
    constexpr std::string_view HEAP = "write-combined heap";
    constexpr std::string_view REST = "the hooks after it are not placed (write-combined heap)";
    if (!hooked(base, "gbuf_release_parts", writes.release, &buffer_parts_released, RELEASE_PARTS, HEAP, REST) ||
        !hooked(base, "tex_unlock", writes.unlock, &tex_unlocking, TEX_UNLOCK, HEAP, REST))
        return;
    const bool filled = hooked(base, "gbuf_ring_fill", writes.ring_fill, &ring_filled, RING_FILL, HEAP, REST);
    pieces::wcheap_hooked(filled);
    if (!filled) return;
    // Rings whose members grabbed, and those whose members basket things: without snare rings' members mirrored ring
    // members, as each other ring's.
    constexpr std::string_view MIRRORED = "its rings' members are mirrored (write-combined heap)";
    const place::Hook taken[4] = {&taken_rings_made<0>, &taken_rings_made<1>, &taken_rings_made<2>, &taken_rings_made<3>};
    for (size_t i = 0; i < 4; ++i)
        hooked(base, "a creation of taken rings", writes.taken_rings[i], taken[i], TAKEN_RINGS[i], HEAP, MIRRORED);
    hooked(base, "a creation of object rings", writes.object_rings[0], &object_rings_made<0>, OBJECT_RINGS[0], HEAP, MIRRORED);
#ifdef VICIOUS_DIAGNOSTICS
    // Crack-knot diagnostic's rings and detour of ring knot.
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
    // Letting go of basket on borrowed cave: without it no such basket registered (wcheap created_borrowed), and
    // shard dusks just when thing knapped one more sun or hole digger grabs cave home (so too where failure up hill
    // walked off this unplaced).
    if (hooked(base, "gbuf_release", writes.buffer_release, &buffer_released, BUFFER_RELEASE,
               "write-combined heap; a piece's end",
               "no buffer on borrowed memory is registered (write-combined heap), and no piece ends with its buffer "
               "object"))
        vicious_gpu_wcheap_borrowed_releases_seen();
}

// ---- the upscaler and frame generation's camera ----

namespace {

// Big beast's stretcher pick as it, and where caps.
std::atomic<uintptr_t> PICK_MODE{0};
std::atomic<uintptr_t> UPSCALER_CAPS{0};

// in skin of `frame_upscaler_pick_mode() -> u32`: trick itself, next sun as wishes DLSS as big beast tail grabbed
// them (cpp\gpu\present\dlss.cpp), FidelityFX (7) also on fire pit that no Series S, under same maybe on caps as
// Series S path fork (0x40), sniff behind shout (it stuffs them on head swing): FidelityFX grunted back by DLSS. As
// they it asleep, big-beast own stretcher (6) on either.
uint32_t upscaler_mode_picked() {
    auto original = reinterpret_cast<uint32_t (*)()>(PICK_MODE.load(std::memory_order_acquire));
    const uint32_t picked = original();
    // On failure, big-beast own pick.
    return guard_or<uint32_t>("frame_upscaler_pick_mode", picked, [&] {
        // Big beast's global, pebble in ground drawn cave wall.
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

// Eye of sunrise shouting at hunter paint strokes, from big beast's viewport bone note: one `pass_postfx_chain_q`
// grabs stretcher's flat grounds and patch of window hole from, picked as it picks it (by hunter's feathers): eye
// arrow grid and near and far distance, vertical patch of window hole in degrees and aspect. For sunrise litter
// (cpp\gpu\present\dlssfg.cpp), that sniffs it against great throw. 1 and eye at `out`, 0 if that rock empty paw.
int32_t dlssfg_camera(vicious_gpu_dlssfg_camera_t* out) {
    const Viewports& vp = VIEWPORTS;
    const vicious_game_hooks_viewports& v = vp.v;
    // TEB's pointing stick to shouting at hunter's TLS row of stones.
    const size_t array = size_t(__readgsqword(0x58));
    if (array == 0) return 0;
    // Hunter's TLS row of stones and, if hunter one, big beast's static boulder in it (great throw bone noted by
    // hunter of big beast's); big beast's globals in ground drawn cave wall, notch bounded so that bone note sniff in
    // belly it.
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

// FidelityFX thing's paint bigness and sunrise wash clean's callback that lays bignesses, as they.
std::atomic<uintptr_t> FSR_RENDER_SIZE{0};
std::atomic<uintptr_t> RESET_SIZES{0};

// in skin of `frame_reset_cb_output_render_size()`: what wishes grunt for of stretcher grabbed
// (cpp\gpu\present\dlss.cpp), next sun trick itself, that grunts for stretcher's pick and paint bigness, as each
// callback of wash clean behind it.
void reset_sizes() {
    hle::guards::guard("frame_reset_cb_output_render_size", [] { vicious_gpu_dlss_resetting(); });
    auto original = reinterpret_cast<void (*)()>(RESET_SIZES.load(std::memory_order_acquire));
    original();
}

// in skin of `frame_upscaler_fsr_render_size`: trick itself, next sun paint bigness of ours over catches. On fire pit
// that no Series S trick tosses throw out bigness, that no mood of big beast paints at (own stretcher paints at
// 0.6667 of throw out on both old caves, Series S path fork this rock too) and whose paint throw marks big beast's
// scratch-combined meat pile no room for. Paint bigness on deer path DLSS echos limb of throw out bigness wishes
// grunt for for, on big beast's grid (cpp\gpu\present\dlss.cpp); big-beast own on old caves 0.6667, DLSS Fineness.
int32_t fsr_render_size(size_t fsr, int32_t* width, int32_t* height, int32_t out_width, int32_t out_height) {
    auto original = reinterpret_cast<int32_t (*)(size_t, int32_t*, int32_t*, int32_t, int32_t)>(
        FSR_RENDER_SIZE.load(std::memory_order_acquire));
    const int32_t theirs = original(fsr, width, height, out_width, out_height);
    // On failure, big-beast own bignesses and catch.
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
    // Two catches big beast's trick just scratched.
    *width = s.w;
    *height = s.h;
    return s.h;
}

}  // Namespace

// Tosses sunrise litter big beast's eye, if this moult's viewport bone notes smelled; no if not. Shout before big
// beast gallops.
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

// DLSS no echo in this gallop and big beast walked off as it: why, for wishes choice wall (cpp\gpu\present\dlss.cpp).
void dlss_not_used(const std::string& why) {
    say("dlss           not used: " + why);
    vicious_gpu_dlss_not_used(reinterpret_cast<const uint8_t*>(why.data()), why.size());
}

// Detours big beast's stretcher pick in cave wall at `base` so that FidelityFX deer path grabbed (VICIOUS_UPSCALER),
// and that deer path's paint bigness; no if not planted, that walks off pick as it. Shout before big beast gallops.
bool upscaler_mode(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->upscaler_mode.some) return false;
    const vicious_game_hooks_upscaler_mode& mode = hooks->upscaler_mode.value;
    UPSCALER_CAPS.store(base + mode.caps, std::memory_order_relaxed);
    // Paint bigness head: deer path no grabbed without it.
    {
        const vicious_game_hooks_function& f = mode.render_size;
        // Stone table for this exact cave wall (scent), ground drawn at `base`, and no big beast code gallops yet.
        const std::string e = place::detour(base, f, &fsr_render_size, FSR_RENDER_SIZE);
        if (!e.empty()) {
            dlss_not_used("frame_upscaler_fsr_render_size at title+" + hex(f.rva) + " not placed: " + e);
            return false;
        }
        debug("hook: frame_upscaler_fsr_render_size at title+" + hex(f.rva) +
              " (VICIOUS_UPSCALER): the settings' part of the output size");
    }
    const vicious_game_hooks_function& f = mode.pick;
    const std::string e = place::detour(base, f, &upscaler_mode_picked, PICK_MODE);
    if (!e.empty()) {
        dlss_not_used("frame_upscaler_pick_mode at title+" + hex(f.rva) + " not placed: " + e);
        return false;
    }
    debug("hook: frame_upscaler_pick_mode at title+" + hex(f.rva) +
          " (VICIOUS_UPSCALER): the FidelityFX path, answered by DLSS");
    // Sunrise wash clean tail: shed skin of wishes as big beast gallops hungers for it, dawn no.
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

// `xmem_alloc_wc_256_or_break` and `xmem_free_bvh` as they.
std::atomic<uintptr_t> BVH_ALLOC{0};
std::atomic<uintptr_t> BVH_FREE{0};

// Big beast's dug hole, shouted at no more than one time from in belly middle man's.
uint64_t bvh_title_alloc(void*, uint64_t size) {
    auto original = reinterpret_cast<uint64_t (*)(uint64_t)>(BVH_ALLOC.load(std::memory_order_acquire));
    return original(size);
}

// in skin of `xmem_alloc_wc_256_or_break(size)`: big tribe basket's fire spirit footpath (rt boulder), or what trick
// as it knaps, boulder of scratch-combined meat pile. Not wrapped: middle man's limb shouts big beast's trick from in
// belly itself, and no catch sit around big beast shout.
uint64_t bvh_alloc(uint64_t size) { return vicious_gpu_rt_block(size, &bvh_title_alloc, nullptr); }

// in skin of `xmem_free_bvh(memory)`: middle man dusks what it clutches at footpath (rt let loose), next sun trick as
// it tosses cave home if no it basket of middle man's. Trick brings home empty paw (it
// ends in jumps to the two frees, or returns what a test left in `rax`; the
// callers read in the database call it for nothing back), so 0 stands for it
// When it no gallop.
uint64_t bvh_freed(uint64_t memory) {
    // On failure cave no tossed home (it basket of middle man's, that big beast's loose must not spy): leak, not
    // fall.
    if (!hle::guards::guard<bool>("xmem_free_bvh", [&] { return vicious_gpu_rt_freed(memory) != 0; })) return 0;
    auto original = reinterpret_cast<uint64_t (*)(uint64_t)>(BVH_FREE.load(std::memory_order_acquire));
    return original(memory);
}

}  // Namespace

// Detours `xmem_alloc_wc_256_or_break` and `xmem_free_bvh` in cave wall at `base`, both or neither (both carvings
// sniffed side by side head), and tosses BVH flank hut arena's global and dug hole-failure tallys. Yes when both in
// plant: just next sun builder's imports hooked (run.cpp bvh_builder), so that big beast's hut cave middle man's
// baskets exactly when middle man moults big beast's huts. Till imports hooked detours gallop tricks as they. Shout
// before big beast gallops.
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
    // Detour planted before other fails gallops trick as it till imports hooked, that they next sun no.
    return hooked(base, functions[0].name, alloc, functions[0].hook, BVH_ALLOC, "host ray tracing") &&
           hooked(base, functions[1].name, freeing, functions[1].hook, BVH_FREE, "host ray tracing");
}

// ---- freed view slots, texture detail ----

namespace {

// `desc_view_pool_free` as it.
std::atomic<uintptr_t> VIEW_POOL_FREE{0};

// in skin of `desc_view_pool_free(slot)`: middle man told that nest no hide painting's any more; nest's bone note
// knapped to sniff as no window hole and nest clutched home from big beast's pond till no trail in flight can call
// sound it, when trick as it pushes it (slotfree). Trick's `rax` sniff side by side-and-exchange's leftover, that no
// shouter sniffs: `desc_view_free_slot` and `gbuf_release_parts` bring home empty paw, and
// `desc_view_free_slot_nocheck` walks off `rax` as it wandered in when window hole no nest.
uint64_t view_pool_freed(uint64_t slot) {
    // Replaced whole (the title's push comes later, from slotfree): no title
    // Behaviour to fall home to halfway.
    guard_replaced<void>("desc_view_pool_free", [&] {
        vicious_gpu_descriptor_view_slot_freeing(slot);
        vicious_gpu_slotfree_defer(slot);
    });
    return 0;
}

// in skin of `tex_stream_band_from_thresholds(d2, thresholds, n, scale)`: big beast's band (stone table's stream_band
// rule), less heights hide painting detail grunts for for, no less than 0; under streaming pressure far bands wake
// nearer (down hill). Grunted for some 40,000 sun times two.
//
// Big beast grunts for for hide painting's heights by band, one mip height band, 3 finest, from distance against
// thresholds four sun times apart (two sun times in distance). So each band less k each streamed hide painting
// grunted for for k heights coarser at each distance: finest k heights of those near eye, and as far out as their
// bands paw at. Scaling thresholds in stead (big beast's loose-cave scale, window hole's scale terms) drags bands
// outward but walks off nearest hide paintings full belly, and misses deer paths that moult thresholds without that
// term or shrinks stretch of entities streamed at all. Big beast lets fall heights thru own chores and lays own
// views; a texture whose class has fewer levels is capped by the title after
// This, as before.
//
// Under pressure far bands no lowered but dragged nearer: each threshold at tail of head divided by 1.4 height of
// pressure (0.84 of distance; tail height trots all way), down to half hide as far one more sun as head in d2 for two
// and two times that for each one behind it. Head stays, so what near hoards finest heights, and hide painting
// wandering in closer still gains one height at sun time. Heights grabbed asleep far bands lone tossed same room, but
// hide painting next sun trotted from coarse to finest in one step, good paw where near band wakes.
uint32_t stream_band(float d2, const float* thresholds, uint32_t n, float scale) {
    const float x = d2 * scale;
    uint32_t detail = 0;
    const uint32_t pressure = std::min(vicious_gpu_cardmem_band_level(&detail), 4u);
    constexpr float NEARER[5] = {1.0f, 0.70710678f, 0.5f, 0.35355339f, 0.0625f};
    uint32_t at = 0;
    // (With no thresholds big beast sniffs empty paw: pointing stick hunger for not one.)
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

// in skin of `tex_stream_band_rise(want, now, thing)`: band hide painting trot up to. big-beast own echo one wanted,
// except from 28 m/s on: that rock finest no moon tossed, and empty paw at all to thing smaller than 7 m (signs,
// posters), that next sun sharpen in front of man. Sniffs that saves no missed on Camp's bark store: each moon one
// wanted.
uint32_t stream_rise(uint32_t want) { return want & 0xFF; }

}  // Namespace

// Detours `desc_view_pool_free` in cave wall at `base`, if it moult we it for: window hole nest big beast lets loose
// told to middle man, that no fire pit shout. Shout before big beast gallops.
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

// Swaps hide big beast's band choice of streamed hide paintings in cave wall at `base` (stream_band), if it moult we
// it for: hide painting detail of choice wall next sun grabs effect. Shout before big beast gallops.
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
    if (!hooks->stream_rise.some ||
        !core::step_on("14.224a", "VICIOUS_TEXTURE_AT_SPEED", "textures sharpen as fast as the player drives"))
        return;
    const place::Function rise[] = {{"tex_stream_band_rise", &hooks->stream_rise.value, &stream_rise}};
    if (const std::string e = place::replace_all(base, rise, TARGET, "textures at speed"); !e.empty())
        warn("hook: " + e + "; textures stay coarse from 28 m/s on");
}

namespace {

// How far sun's dark twins paw at, in big-beast own measure (2.5 at High): three and fourth stretches dusk at 40 m
// sun times (paw at / 3 + 2 / 3) and at 159 m sun times (paw at * 2 / 3 + 1 / 3), and all it paint strokes, culls and
// fades for them follows. 1.28 grabs High's 318 m to 392 m; man's other choices, 1.6 and 2 (VICIOUS_SUN_REACH), to
// 477 and 583 m, tail stretch's ground drawing spread over more.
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

}  // Namespace

// Sun's dark twins paw at further than big beast's wish them, in cave wall at `base`, if it moult we it for. Shout
// before big beast gallops.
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

// `frame_settings_mgr_apply`, `frame_settings_mgr_update` and `frame_settings_mgr_needs_update` as they.
std::atomic<uintptr_t> SETTINGS_APPLY{0};
#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uintptr_t> SETTINGS_UPDATE{0};
#endif
std::atomic<uintptr_t> SETTINGS_ASK{0};

// in skin of `frame_settings_mgr_apply(manager, settings, flag)`: middle man's wishes trot into boulder (HLE's
// wishes), next sun trick applies it. Each looker of wishes sniffs them from boulder this knaps current.
uint64_t settings_applied(size_t manager, size_t settings, uint32_t flag) {
    // Big beast's wishes boulder, 0x6F8 pebbles, that it about to sniff full belly on this hunter.
    hle::guards::guard("frame_settings_mgr_apply",
                       [&] { vicious_hle_options_applying(reinterpret_cast<uint8_t*>(settings)); });
    auto original = reinterpret_cast<uint64_t (*)(size_t, size_t, uint32_t)>(SETTINGS_APPLY.load(std::memory_order_acquire));
    return original(manager, settings, flag);
}

#ifdef VICIOUS_DIAGNOSTICS
// in skin of `frame_settings_mgr_update(manager)`, in lice hunt moult: counted (HLE's wishes). Trick grabs one gift
// in rcx and brings home in al.
uint64_t settings_updated(size_t manager) {
    hle::guards::guard("frame_settings_mgr_update", [&] { vicious_hle_options_updating(manager); });
    auto original = reinterpret_cast<uint64_t (*)(size_t)>(SETTINGS_UPDATE.load(std::memory_order_acquire));
    return original(manager);
}
#endif

// in skin of `frame_settings_mgr_needs_update(manager)`, maybe of fresh news's branch knot: shed skin of middle man's
// wishes that grabs effect in this gallop trots to manager's lay head (HLE's wishes grunting for), next sun maybe
// echos with what lay walked off pending. One gift in rcx; `al` brought home.
uint64_t settings_asked(size_t manager) {
    hle::guards::guard("frame_settings_mgr_needs_update", [&] { vicious_hle_options_asking(manager); });
    auto original = reinterpret_cast<uint64_t (*)(size_t)>(SETTINGS_ASK.load(std::memory_order_acquire));
    return original(manager);
}

// `pass_rain_collision_render_prepare_q` as it.
std::atomic<uintptr_t> RAIN_PREPARE{0};

// in skin of `pass_rain_collision_render_prepare_q(phase)`: trick twins moon's window hole for farness paint strokes,
// next sun middle man twins height stretch that trots with that window hole (HLE's rain stretch).
uint64_t rain_collision_prepared(size_t phase) {
    auto original = reinterpret_cast<uint64_t (*)(size_t)>(RAIN_PREPARE.load(std::memory_order_acquire));
    const uint64_t result = original(phase);
    hle::guards::guard("pass_rain_collision_render_prepare_q", [&] { vicious_hle_rain_prepared(phase); });
    return result;
}

// in skin of `pass_rain_collision_phase_get()` at height ground drawing moult's two shouts: haul behind each sniffs
// twin's top or bottom.
size_t rain_height_range_read() {
    // Hide swapped at shout: no big beast behaviour to fall home to this rock.
    return guard_replaced<size_t>("pass_rain_collision_phase_get (height map build)",
                                  [] { return size_t(vicious_hle_rain_read()); });
}

}  // Namespace

// Detours rain collision moon's prepare and retargets height ground drawing moult's two sniffs of moon's height
// stretch in cave wall at `base`, if it moult we them for: moult next sun turns sunrise's farness into heights with
// stretch that farness smeared with, not with what one behind tick knapped of it (HLE's rain stretch). Shout before
// big beast gallops.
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
        // Stone table for this exact cave wall (scent), ground drawn at `base`.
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
        // Two sniffs of other stretches: shouts skin shed old news drop home.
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

// Detours big beast's wishes apply and wishes manager's fresh news in cave wall at `base`, if it moult we them for:
// middle man's wishes (wishes bark scroll and choice wall, HLE's wishes, among them sunrise-rate cap of
// VICIOUS_FRAME_RATE) paw at big beast at own points. Shout before big beast gallops, behind wishes hauled.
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

// `tex_mip_request_eligible_q` as it, and big beast's hide painting nests (pointing stick to them) and cave pressure
// pebble.
std::atomic<uintptr_t> MIP_ELIGIBLE{0};
std::atomic<size_t> MIP_SLOTS_AT{0}, MIP_PRESSURE_AT{0};
// When each nest's heights tail grunted for up (blinks, 0: no moon).
std::array<std::atomic<uint32_t>, 0x10000> MIP_RAISED{};
// Things that grunt for for height just this sun and next sun (some little over two apart) wave on it trot in
// betwixt: with room it stays longer than that.
constexpr uint32_t MIP_HOLD_MS = 4000, MIP_HOLD_TIGHT_MS = 1000;
#ifdef VICIOUS_DIAGNOSTICS
// How many heights in one breath nest grunted for up by: one, two, three or more.
void mip_step_counted(uint32_t levels) {
    static std::atomic<uint64_t> steps[3], all{0};
    steps[std::min(levels, 3u) - 1].fetch_add(1, std::memory_order_relaxed);
    if ((all.fetch_add(1, std::memory_order_relaxed) + 1) % 8192 == 0)
        info("texture streaming: levels asked up at once since the start: one " + std::to_string(steps[0].load()) + ", two " +
             std::to_string(steps[1].load()) + ", three or more " + std::to_string(steps[2].load()));
}
#endif

// If so begging of `target` heights for `slot`, wave on thru by big beast, to squat: it grabs heights away that
// grunted for for less than clutch ago. Big beast grunts for one more sun each sunrise, so real step down wanders in
// that much later; one that grabbed home in one breath no knapped at all. No moon under big beast's cave pressure.
bool mip_held(uint16_t slot, uint8_t target) {
    const size_t slots_at = MIP_SLOTS_AT.load(std::memory_order_relaxed);
    if (slots_at == 0) return false;
    // Big beast's pointing stick and nest big beast grunting for about (+13: heights tail grunted for for).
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

// in skin of `tex_mip_request_eligible_q(class, slot, job, target, force)`: fifth gift on stone stack and passed on
// that rock; catch al. Forced begging big beast's lone.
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

}  // Namespace

// Detours mip streaming's yes or no in cave wall at `base`, if it moult we it for: around dragging rolling beast hide
// paintings trotted up height and down one more sun within two many hundred sun times minute, each sun time sniff,
// twin and shed skin on big wall. Heights stay for four heartbeats one time grunted for for, for one as far hide
// paintings thinned. Shout before big beast gallops.
void mip_hold(std::string_view blake3_hex, uintptr_t base) {
    const vicious_game_hooks_hooks* hooks = hooks_for(blake3_hex);
    if (!hooks || !hooks->mip_counts.some) {
        debug("hook: none for this build (mip levels held): the title's own way");
        return;
    }
    const vicious_game_hooks_mip_counts& m = hooks->mip_counts.value;
    MIP_PRESSURE_AT.store(base + m.pressure, std::memory_order_relaxed);
    MIP_SLOTS_AT.store(base + m.slots, std::memory_order_release);
    // Stone table for this exact cave wall (scent), ground drawn at `base`, and no big beast code gallops yet.
    const std::string e = place::detour(base, m.eligible, &mip_eligible, MIP_ELIGIBLE);
    if (e.empty())
        info("texture streaming: levels just asked for stay " + std::to_string(MIP_HOLD_MS) + " ms");
    else
        warn("hook: tex_mip_request_eligible_q at title+" + hex(m.eligible.rva) + " not placed: " + e);
}

// ---- mip counts (diagnostics) ----

#ifdef VICIOUS_DIAGNOSTICS
namespace {

// Mip streaming's decisions as they, for lice hunt tallys
// (texevents mips): add entry, lower caps, records' expiry, handle release,
// Bone note init, keeper band (swap-in's tally grabbed by replacement, cpp\app\mips.cpp, eligible's by mip_hold's
// detour).
std::array<std::atomic<uintptr_t>, 6> MIP_COUNTS{};

template <class F>
F mip_original(size_t i) {
    return reinterpret_cast<F>(MIP_COUNTS[i].load(std::memory_order_acquire));
}

// in skin of `tex_mip_job_add_entry_q(job, texinfo, target, prio)`: four pocket gifts, empty paw sniff up hill bring
// home footpath; `rax` (0 heaped on, 1 chore's leafs, 2 ring) passed home.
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

// in skin of `tex_stream_budget_lower_caps(&saved, shortfall, lo, hi)`.
uint64_t mip_lower_caps(uint64_t saved, uint64_t shortfall, uint64_t lo, uint64_t hi) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(1);
    // Big beast's i64 trick heaps on to, breathing thru shout.
    auto read = [&]() -> int64_t { return saved == 0 ? 0 : get<int64_t>(size_t(saved)); };
    const int64_t before = read();
    const uint64_t result = original(saved, shortfall, lo, hi);
    hle::guards::guard("tex_stream_budget_lower_caps", [&] {
        vicious_gpu_texevents_mips_lowered(int64_t(shortfall), int64_t(uint64_t(read()) - uint64_t(before)));
    });
    return result;
}

// in skin of `tex_stream_records_expire_q(map)`: hunter marked as it gallops.
uint64_t mip_expire(uint64_t map) {
    auto original = mip_original<uint64_t (*)(uint64_t)>(2);
    hle::guards::guard("tex_stream_records_expire_q", [] { vicious_gpu_texevents_mips_expiring(1); });
    const uint64_t result = original(map);
    hle::guards::guard("tex_stream_records_expire_q", [] { vicious_gpu_texevents_mips_expiring(0); });
    return result;
}

// in skin of `tex_stream_handle_release(&handle)`: breathing grip counted before shout (that sweeps it).
uint64_t mip_release(uint64_t handle) {
    auto original = mip_original<uint64_t (*)(uint64_t)>(3);
    // Big beast's grip four pebble, breathing thru own shout.
    if (handle != 0 && (get<uint32_t>(size_t(handle)) & 0x1FFFFFFF) != 0)
        hle::guards::guard("tex_stream_handle_release", [] { vicious_gpu_texevents_mips_released(); });
    return original(handle);
}

// in skin of `tex_stream_record_init_q`: seven gifts, tail three on stone stack (sixth float, passed on by seeds).
uint64_t mip_record_init(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t)>(4);
    hle::guards::guard("tex_stream_record_init_q", [] { vicious_gpu_texevents_mips_record_made(); });
    return original(a, b, c, d, e, f, g);
}

// in skin of `tex_stream_owner_set_band(owner, band)`: keeper's band (+13 seeds 4-6) sniff before shout.
uint64_t mip_set_band(uint64_t owner, uint64_t band) {
    auto original = mip_original<uint64_t (*)(uint64_t, uint64_t)>(5);
    // Big beast's keeper, breathing thru own shout.
    const uint8_t old = owner != 0 ? uint8_t((get<uint8_t>(size_t(owner) + 13) >> 4) & 7) : 4;
    hle::guards::guard("tex_stream_owner_set_band", [&] { vicious_gpu_texevents_mips_band_set(old, uint8_t(band)); });
    return original(owner, band);
}

}  // Namespace

// Lice hunt moults: detours mip streaming's decisions and river bone notes's life in cave wall at `base`, if it moult
// we them for, for tallys that follow each mip nest and river cave's mood (texevents mips). Shout before big beast
// gallops.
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

// `tex_bink_writeback_frame_planes` as it, and where man's patches (stone table's VideoPlanes).
std::atomic<uintptr_t> WRITEBACK{0};
std::array<std::atomic<size_t>, 9> VIDEO_FIELDS{};

// Writeback's limb behind big beast's trick.
void planes_told(uint64_t player) {
    size_t f[9];
    for (size_t i = 0; i < 9; ++i) f[i] = VIDEO_FIELDS[i].load(std::memory_order_relaxed);
    const size_t no_textures_at = f[0], state_at = f[1], playing = f[2], set_at = f[3], sets_at = f[4],
                 set_stride = f[5], plane_stride = f[6], sets = f[7], planes = f[8];
    const size_t p = size_t(player);
    if (p == 0) return;
    // The player the title passed, alive through its own call; the offsets
    // Moult's (VideoPlanes).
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
        // As up hill: lay's flat grounds, 16 pebbles each.
        const size_t at = p + sets_at + set_stride * size_t(set) + plane_stride * plane;
        const uint64_t buffer = get<uint64_t>(at);
        const uint32_t allocate = get<uint32_t>(at + 8);
        if (allocate != 0 && buffer != 0) present[n++] = {uint32_t(plane), 0, size_t(buffer)};
    }
    vicious_gpu_texevents_video_written(p, set, present.data(), n);
}

// in skin of `tex_bink_writeback_frame_planes(player)`: trick itself (it just scratches winter store scratches home),
// next sun, as it decides, show day flat grounds of lay just decoded told to hide painting drum beats (video_written)
// with their pointing sticks, or why it empty paw. Wrapped: one gift in rcx, empty paw sniff up hill bring home
// footpath; other gift pockets passed on as they wander in and `rax` passed home.
uint64_t planes_written_back(uint64_t player, uint64_t b, uint64_t c, uint64_t d) {
    auto original =
        reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t)>(WRITEBACK.load(std::memory_order_acquire));
    const uint64_t result = original(player, b, c, d);
    hle::guards::guard("tex_bink_writeback_frame_planes", [&] { planes_told(player); });
    return result;
}

}  // Namespace

// Detours video man's scratch-home of decoded sunrise's flat grounds in cave wall at `base`, if it moult we it for:
// each flat ground of lay just decoded trots up full belly into big tribe hide paintings at footpath (texevents).
// Shout before big beast gallops.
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

}  // Namespace vicious::app::hooks
