// The reflections' tile lists at the renderer's teardown.
//
// The title keeps two tile lists for its ray-traced reflections, A and B,
// each two arrays of three layers (an object pointer per layer). When its
// setup finds both the same size (at GI ultra, in all three layers) A is
// given B's objects, and the teardown (title+0x358d170, in the renderer's
// shutdown, which also runs when settings make the renderer again) frees A's
// and then B's: the lent objects twice. At the teardown's entry a layer of A
// that holds exactly B's pair (and not two nulls) is cleared first, so those
// objects are freed once, as B's. A layer A owns is left as it is.
//
// The reflections' direct resolve at global illumination ultra
// (VICIOUS_REFL_DIRECT, on unless 0 or off). The title's reflection grid
// (four rows, low to ultra, 0x100 apart from title+0x6b4d780) starts each row
// with the ray pixels' shifts against the render size: 1 (half size) for low
// to high, 0 for ultra, which traces at the render's size. Its upscale flag
// (a byte at title+0x6b4df58, 1 in the image; the reflections' frame setup
// reads it) stays 1 at ultra too, so the upscale step made for half-size rays
// still runs over full-size ones: flat, smeared reflections that trail in
// motion, ghost dashes over lettering and chrome. The title's only store to
// the flag (the tunables update's seta at title+0x15eb674, from a tunable
// whose default is the flag itself) becomes a 7-byte no-op, and the flag is
// written at every global illumination level the title is given (the settings
// apply, a live change): 0 at ultra (the direct resolve), the title's own
// value at every other level, so low to high, the consoles' levels, run as
// shipped. Placed only over the grid and flag this build ships; every byte
// compared first.
//
// The size the reflections are traced at, apart from the global illumination
// (VICIOUS_REFLECTION_SIZE: half or full; nothing: the title's own, by its
// level). Half writes the shifts of the lower rows into the ultra row, full
// the ultra row's into the lower ones, before the title reads its table; the
// upscale flag then is that size's at every level.
//
// The light probes' picture at global illumination ultra (VICIOUS_GI_ATLAS_16,
// off unless 1): the same table's ultra row asks for a picture of 32 a side
// (title+0x6b4db50) where the others have 16, and mirrors indoors blow out in
// pink and blue with it elsewhere; 16 is written there before the title reads
// the row for the first time. The other rows are not touched.
//
// The reflections' smoothing and reach, the player's (VICIOUS_REFLECTION_SMOOTHING:
// off, or 1 to 3 passes where the title makes 4; VICIOUS_REFLECTION_REACH: 50
// to 300 percent of its distances). Both stand as values in the image: whether
// the rays are smoothed at all (title+0x6b4df28), the passes over the picture
// (title+0x6b4e030), four distances (title+0x6b4e010: 75, 150, 75, 75 m). The
// title's own copy of the first two out of its frame's settings
// (title+0x1eed732, 0x1eed73e) becomes no-ops; the distances are only ever
// blended from what stands there. Written before the title reads them, each
// place compared first; nothing asked, nothing touched.
//
// How long earlier frames count in reflections and bounced light
// (VICIOUS_LIGHT_TRAILS=short; nothing: the title's own): of the reflections
// the least share a new frame has (title+0x6b4df40) and how fast it falls
// there (+0x6b4df48), of the bounced light four shares the old keeps
// (+0x6b4dc98, +0x6b4dd94, +0x6b4dd9c, +0x6b4de28). Compared first, all or none.
//
// Raw reflections for Ray Reconstruction (VICIOUS_RAY_RECONSTRUCTION=raw): while
// it makes the pictures, the title's rays go to it as they are. Neither smoothed
// (the two values above at nothing) nor mixed with those of earlier frames
// (title+0x22af09 takes every frame for one after a cut), and none of them taken
// from the picture instead of the world (title+0x3592879). At half size, where
// four points share a ray, the mix with earlier frames stays. All four change
// together where a tick begins, and are the title's again a second after the
// last picture Ray Reconstruction made: menus and what it refuses stay smoothed.
//
// Glass drawn after the water (always): the title draws glass that stands in
// water, and glass seen from under it, a second time after the water, and
// leaves its empty texture where the picture of the scene behind it belongs,
// so it goes black from under water. The picture is there, at a quarter of the
// size, but only in a frame whose view asks for it (title+0x25d3330 makes it);
// in any other frame its memory holds what other passes left, hard squares
// behind the glass of a car in water. So the test that chooses the picture
// (title+0x205046: the pass is 0x0b or 0x2b) sends the late glass to that
// picture only where it was made in this very frame, and leaves the title's
// own choice everywhere else.
#include "app/refllists.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>

#include <windows.h>

#include "app/place.h"
#include "bridge/gpudraw.h"
#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "bridge/hle.h"
#include "core/looks.h"
#include "hle/common.h"

namespace vicious::app::refllists {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::refllists";

constexpr uintptr_t TEARDOWN = 0x358'D170;
constexpr uint8_t TEARDOWN_ENTRY[6] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55};  // push r15; push r14; push r13
// [A's two arrays], [B's two arrays], three u64 each.
constexpr uintptr_t LISTS[2][2] = {{0x876'E640, 0x876'E660}, {0x876'E680, 0x876'E6A0}};

uintptr_t BASE = 0;
uintptr_t ORIGINAL = 0;

constexpr uintptr_t GRID = 0x6B4'D780;  // four rows, 0x100 apart
constexpr uintptr_t GRID_ROW = 0x100;
constexpr uintptr_t UPSCALE_FLAG = 0x6B4'DF58;
constexpr uintptr_t FLAG_STORE = 0x15E'B674;
// seta byte [rip+0x55628dd] (the flag), and the 7-byte no-op for it.
constexpr uint8_t FLAG_STORE_CODE[7] = {0x0F, 0x97, 0x05, 0xDD, 0x28, 0x56, 0x05};
constexpr uint8_t FLAG_STORE_NONE[7] = {0x0F, 0x1F, 0x80, 0x00, 0x00, 0x00, 0x00};
static_assert(FLAG_STORE + 7 + 0x055628DD == UPSCALE_FLAG);
constexpr uint32_t GRID_SHIPPED[4][3] = {{1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {0, 0, 0}};

std::atomic<uint8_t*> g_flag{nullptr};
std::atomic<int> g_written{-1};
// The flag at every level, where the reflections have a size of their own; else -1.
int g_sized = -1;

// The settings' hook: the flag for the global illumination level given.
void gi_given(double level) {
    uint8_t* flag = g_flag.load(std::memory_order_acquire);
    if (!flag) return;
    const uint8_t v = g_sized >= 0 ? uint8_t(g_sized) : level >= 3.0 ? 0 : 1;
    *reinterpret_cast<volatile uint8_t*>(flag) = v;
    if (g_written.exchange(v, std::memory_order_relaxed) != v)
        hle::log(Level::Info, TARGET,
                 "reflections: global illumination level " + std::to_string(int(level)) + ": " +
                     (v == 0 ? "the direct resolve (the upscale step off)" : "the title's upscale step") +
                     " (VICIOUS_REFL_DIRECT)");
}

// The size asked for, once the grid is known to be this build's and the flag ours.
void size_asked(uintptr_t base) {
    const auto v = hle::env_trimmed("VICIOUS_REFLECTION_SIZE");
    if (!v || (*v != "half" && *v != "full")) return;
    const uint32_t shift = *v == "half" ? 1 : 0;
    for (uintptr_t row = shift ? 3 : 0; row < (shift ? 4 : 3); ++row)
        for (uintptr_t i = 0; i < 3; ++i)
            *reinterpret_cast<volatile uint32_t*>(base + GRID + row * GRID_ROW + i * sizeof(uint32_t)) = shift;
    g_sized = int(shift);
    hle::log(Level::Info, TARGET,
             "reflections: traced at " + *v + " size at every global illumination level (VICIOUS_REFLECTION_SIZE)");
}

void install_direct(uintptr_t base) {
    const auto v = hle::env_trimmed("VICIOUS_REFL_DIRECT");
    if (v && (*v == "0" || *v == "off")) {
        hle::log(Level::Info, TARGET,
                 "reflections: the title's upscale step at every global illumination level (VICIOUS_REFL_DIRECT=0)");
        return;
    }
    for (uintptr_t row = 0; row < 4; ++row) {
        uint32_t shifts[3];
        std::memcpy(shifts, reinterpret_cast<const void*>(base + GRID + row * GRID_ROW), sizeof shifts);
        if (std::memcmp(shifts, GRID_SHIPPED[row], sizeof shifts) != 0) {
            hle::log(Level::Warn, TARGET,
                     "reflections: row " + std::to_string(row) +
                         " of the grid is not this build's; the title's upscale step stays (VICIOUS_REFL_DIRECT)");
            return;
        }
    }
    uint8_t* flag = reinterpret_cast<uint8_t*>(base + UPSCALE_FLAG);
    if (*flag != 1) {
        hle::log(Level::Warn, TARGET,
                 "reflections: the upscale flag is " + std::to_string(*flag) +
                     ", not this build's 1; the title's upscale step stays (VICIOUS_REFL_DIRECT)");
        return;
    }
    if (const std::string error = place::patch(base + FLAG_STORE, FLAG_STORE_CODE, FLAG_STORE_NONE); !error.empty()) {
        hle::log(Level::Warn, TARGET,
                 "reflections: the flag's store left as it is (" + error +
                     "); the title's upscale step stays (VICIOUS_REFL_DIRECT)");
        return;
    }
    size_asked(base);
    g_flag.store(flag, std::memory_order_release);
    vicious_hle_options_on_gi(&gi_given);
    hle::log(Level::Info, TARGET,
             "reflections: the direct resolve while global illumination is ultra, the title's upscale step below "
             "(VICIOUS_REFL_DIRECT)");
}

constexpr uintptr_t ATLAS = 0x6B4'D850;  // the lowest row's; GRID_ROW apart
void install_atlas(uintptr_t base) {
    const auto v = hle::env_trimmed("VICIOUS_GI_ATLAS_16");
    if (!v || *v != "1") return;
    constexpr uint32_t SHIPPED[4] = {16, 16, 16, 32};
    for (uintptr_t row = 0; row < 4; ++row) {
        if (*reinterpret_cast<const uint32_t*>(base + ATLAS + row * GRID_ROW) != SHIPPED[row])
            return hle::log(Level::Warn, TARGET, "light probes: row " + std::to_string(row) +
                                                     "'s picture is not this build's; left as it is (VICIOUS_GI_ATLAS_16)");
    }
    *reinterpret_cast<volatile uint32_t*>(base + ATLAS + 3 * GRID_ROW) = 16;
    hle::log(Level::Info, TARGET, "light probes: a picture of 16 a side at global illumination ultra (VICIOUS_GI_ATLAS_16)");
}

constexpr uintptr_t SMOOTHED = 0x6B4'DF28, PASSES = 0x6B4'E030, REACH = 0x6B4'E010;
constexpr uintptr_t SMOOTHED_STORE = 0x1EE'D732, PASSES_STORE = 0x1EE'D73E;
// mov byte [rip+..], bl; mov dword [rip+..], ecx; the 6-byte no-op for them.
constexpr uint8_t SMOOTHED_STORE_CODE[6] = {0x88, 0x1D, 0xF0, 0x07, 0xC6, 0x04};
constexpr uint8_t PASSES_STORE_CODE[6] = {0x89, 0x0D, 0xEC, 0x08, 0xC6, 0x04};
constexpr uint8_t STORE_NONE[6] = {0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00};
static_assert(SMOOTHED_STORE + 6 + 0x04C607F0 == SMOOTHED && PASSES_STORE + 6 + 0x04C608EC == PASSES);

void smoothing_asked(uintptr_t base) {
    const auto v = hle::env_trimmed("VICIOUS_REFLECTION_SMOOTHING");
    if (!v || (*v != "off" && *v != "1" && *v != "2" && *v != "3")) return;
    auto* smoothed = reinterpret_cast<volatile uint8_t*>(base + SMOOTHED);
    auto* passes = reinterpret_cast<volatile int32_t*>(base + PASSES);
    std::string why = *smoothed == 1 && *passes == 4 ? "" : "the values are not this build's";
    if (why.empty()) why = place::patch(base + SMOOTHED_STORE, SMOOTHED_STORE_CODE, STORE_NONE);
    if (why.empty()) why = place::patch(base + PASSES_STORE, PASSES_STORE_CODE, STORE_NONE);
    if (!why.empty())
        return hle::log(Level::Warn, TARGET, "reflections: smoothed as the title has it (" + why + ") (VICIOUS_REFLECTION_SMOOTHING)");
    const int32_t n = *v == "off" ? 0 : (*v)[0] - '0';
    *smoothed = n != 0;
    *passes = n;
    hle::log(Level::Info, TARGET, n ? "reflections: smoothed by " + *v + " passes, not 4 (VICIOUS_REFLECTION_SMOOTHING)"
                                    : "reflections: not smoothed (VICIOUS_REFLECTION_SMOOTHING=off)");
}

// One instruction of the title's and what stands in its place while the rays are
// raw, both inside eight bytes on their own size: written at once, so a thread
// that runs there reads one or the other.
struct Swap {
    uintptr_t at;
    size_t length;
    uint8_t title[6], raw[6];
};
constexpr Swap SWAPS[] = {
    {0x22'AF09, 6, {0x0F, 0x84, 0x03, 0x01, 0x00, 0x00}, {0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00}},  // je; nop
    {0x359'2879, 3, {0x0F, 0x93, 0xC0}, {0x48, 0x31, 0xC0}},                                     // setae al; xor rax, rax
};
static_assert(0x22'AF09 % 8 + 6 <= 8 && 0x359'2879 % 8 + 3 <= 8);

bool swap_at(const Swap& s, bool raw) {
    const uintptr_t at = BASE + s.at, whole = at & ~uintptr_t(7);
    uint64_t now = *reinterpret_cast<const volatile uint64_t*>(whole);
    if (std::memcmp(reinterpret_cast<const uint8_t*>(&now) + (at - whole), raw ? s.title : s.raw, s.length) != 0) return false;
    std::memcpy(reinterpret_cast<uint8_t*>(&now) + (at - whole), raw ? s.raw : s.title, s.length);
    DWORD before = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(whole), 8, PAGE_EXECUTE_READWRITE, &before)) return false;
    InterlockedExchange64(reinterpret_cast<volatile LONG64*>(whole), LONG64(now));
    VirtualProtect(reinterpret_cast<void*>(whole), 8, before, &before);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<const void*>(whole), 8);
    return true;
}

// What the two values are while the rays are not raw.
uint8_t g_smoothed = 1;
int32_t g_passes = 4;
constexpr uint64_t RAW_LASTS_MS = 1000;

void raw_tick() {
    static bool raw = false, half = false;
    const bool wanted = vicious_gpu_dlss_rays_age_ms() < RAW_LASTS_MS;
    // (The step that brings half size up to the whole: on at half size only.)
    const bool halved = *reinterpret_cast<const volatile uint8_t*>(BASE + UPSCALE_FLAG) != 0;
    if (wanted == raw && (!raw || halved == half)) return;
    raw = wanted;
    half = halved;
    *reinterpret_cast<volatile uint8_t*>(BASE + SMOOTHED) = raw ? 0 : g_smoothed;
    *reinterpret_cast<volatile int32_t*>(BASE + PASSES) = raw ? 0 : g_passes;
    bool all = true;
    // At half size four points share a ray: without the frames before them
    // they stay blocks, so there the mix (the first of the two) goes on.
    // (One torch for four hunters: keep last night's light too.)
    static bool mixed = true;
    const bool mix = !raw || half;
    if (mix != mixed) all &= swap_at(SWAPS[0], !mix), mixed = mix;
    static bool from_picture = true;
    if (from_picture == raw) all &= swap_at(SWAPS[1], raw), from_picture = !raw;
    vicious_gpu_ray_guides_raw(raw && all ? 1 : 0);
    static int said = 0;
    if (said++ < 20)
        hle::log(all ? Level::Info : Level::Warn, TARGET,
                 raw ? !all  ? "reflections: not smoothed, but still mixed with earlier frames"
                       : mix ? "reflections: raw at half size, for Ray Reconstruction, still mixed with earlier frames"
                             : "reflections: raw, for Ray Reconstruction"
                     : "reflections: smoothed by the title again, Ray Reconstruction makes no pictures now");
}

void raw_asked(uintptr_t base) {
    const auto v = hle::env_trimmed("VICIOUS_RAY_RECONSTRUCTION");
    if (!v || *v != "raw") return;
    std::string why;
    for (const Swap& s : SWAPS)
        if (std::memcmp(reinterpret_cast<const void*>(base + s.at), s.title, s.length) != 0) why = "other instructions there";
    // (The two stores are gone already where the player set the smoothing.)
    if (why.empty() && !place::same(base + SMOOTHED_STORE, STORE_NONE)) {
        if (*reinterpret_cast<const uint8_t*>(base + SMOOTHED) != 1 || *reinterpret_cast<const int32_t*>(base + PASSES) != 4)
            why = "the values are not this build's";
        if (why.empty()) why = place::patch(base + SMOOTHED_STORE, SMOOTHED_STORE_CODE, STORE_NONE);
        if (why.empty()) why = place::patch(base + PASSES_STORE, PASSES_STORE_CODE, STORE_NONE);
    }
    if (!why.empty())
        return hle::log(Level::Warn, TARGET, "reflections: Ray Reconstruction gets them smoothed (" + why + ")");
    g_smoothed = *reinterpret_cast<const uint8_t*>(base + SMOOTHED);
    g_passes = *reinterpret_cast<const int32_t*>(base + PASSES);
    vicious_gpu_framecap_watch(&raw_tick);
}

void reach_asked(uintptr_t base) {
    const auto v = hle::env_trimmed("VICIOUS_REFLECTION_REACH");
    if (!v) return;
    const int percent = std::atoi(v->c_str());
    if (percent < 50 || percent > 300 || percent == 100) return;
    constexpr float SHIPPED[4] = {75.0f, 150.0f, 75.0f, 75.0f};
    if (std::memcmp(reinterpret_cast<const void*>(base + REACH), SHIPPED, sizeof SHIPPED) != 0)
        return hle::log(Level::Warn, TARGET, "reflections: the reach is not this build's; left as it is (VICIOUS_REFLECTION_REACH)");
    float now[4];
    for (int i = 0; i < 4; ++i) now[i] = SHIPPED[i] * float(percent) / 100.0f;
    std::memcpy(reinterpret_cast<void*>(base + REACH), now, sizeof now);
    hle::log(Level::Info, TARGET, "reflections: rays reach " + std::to_string(percent) + "% of the title's distance (VICIOUS_REFLECTION_REACH)");
}

void trails_asked(uintptr_t base) {
    const auto v = hle::env_trimmed("VICIOUS_LIGHT_TRAILS");
    if (!v || *v != "short") return;
    struct Number {
        uintptr_t at;
        float shipped, quicker;
    };
    // (Old footprints in snow: wind blows sooner, new ones seen sooner.)
    constexpr Number NUMBERS[] = {{0x6B4'DF40, 0.05f, 0.15f},  {0x6B4'DF48, 8.0f, 3.0f},   {0x6B4'DC98, 0.995f, 0.94f},
                                  {0x6B4'DD94, 0.995f, 0.94f}, {0x6B4'DD9C, 0.95f, 0.90f}, {0x6B4'DE28, 0.95f, 0.90f}};
    for (const Number& n : NUMBERS)
        if (std::memcmp(reinterpret_cast<const void*>(base + n.at), &n.shipped, sizeof n.shipped) != 0)
            return hle::log(Level::Warn, TARGET, "reflections: how long earlier frames count is not this build's; left as it is (VICIOUS_LIGHT_TRAILS)");
    for (const Number& n : NUMBERS) *reinterpret_cast<volatile float*>(base + n.at) = n.quicker;
    hle::log(Level::Info, TARGET, "reflections and bounced light: earlier frames count for less (VICIOUS_LIGHT_TRAILS=short)");
}

// Whether this frame's water step has made the quarter-size picture the late
// glass looks through. Set and read inside that step (title+0x1304de0), which
// draws the late glass at its end.
std::atomic<uint8_t> g_behind_made{0};

// The water step's first call (title+0x1304df8): nothing is made yet.
uint64_t water_begins(uint64_t view, uint64_t what) {
    g_behind_made.store(0, std::memory_order_release);
    return reinterpret_cast<uint64_t (*)(uint64_t, uint64_t)>(BASE + 0x2E'6E70)(view, what);
}

// The step that makes the picture (title+0x13053f5): it does so if the view
// asks, the title's switch for it is on and the picture is there.
uint64_t behind_making(uint64_t asked) {
    const uint64_t done = reinterpret_cast<uint64_t (*)(uint64_t)>(BASE + 0x25D'3330)(asked);
    const bool made = uint8_t(asked) != 0 && *reinterpret_cast<const uint8_t*>(BASE + 0x68B'6CC0) == 1 &&
                      *reinterpret_cast<const uint64_t*>(BASE + 0x765'0470) != 0;
    g_behind_made.store(made ? 1 : 0, std::memory_order_release);
    static core::Look with, without;
    if (made) with.seen(TARGET, "a water step that made the picture behind late glass");
    else without.seen(TARGET, "a water step that made no picture behind late glass");
    return done;
}

void install_wet_glass(uintptr_t base) {
    constexpr uintptr_t TEST = 0x20'5046, BEGINS = 0x130'4DF8, MAKING = 0x130'53F5;
    // mov eax, esi; or eax, 0x20; cmp eax, 0x2b
    constexpr uint8_t OLD[8] = {0x89, 0xF0, 0x83, 0xC8, 0x20, 0x83, 0xF8, 0x2B};
    // The jump that reads it: je, over the empty texture.
    constexpr uint8_t JUMP[6] = {0x0F, 0x84, 0xEA, 0x02, 0x00, 0x00};
    constexpr uint8_t BEGINS_CALL[5] = {0xE8, 0x73, 0x20, 0xFE, 0xFE};
    constexpr uint8_t MAKING_CALL[5] = {0xE8, 0x36, 0xDF, 0x2C, 0x01};
    // The title's test; then, for the late glass alone (dil), "equal" only
    // where the picture was not made.
    uint8_t code[] = {
        0x89, 0xF0,                          // mov eax, esi
        0x83, 0xC8, 0x20,                    // or eax, 0x20
        0x83, 0xF8, 0x2B,                    // cmp eax, 0x2b
        0x75, 0x12,                          // jne done
        0x40, 0x84, 0xFF,                    // test dil, dil
        0x74, 0x0D,                          // je done
        0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,  // mov rax, g_behind_made
        0x80, 0x38, 0x00,                    // cmp byte [rax], 0
        0xC3,                                // done: ret
    };
    const uint64_t at = reinterpret_cast<uintptr_t>(&g_behind_made);
    std::memcpy(code + 17, &at, sizeof at);
    std::string why = std::memcmp(reinterpret_cast<const void*>(base + TEST + 8), JUMP, sizeof JUMP) == 0
                          ? std::string()
                          : std::string("other bytes behind it");
    // The two calls first: without them the test stays the title's.
    if (why.empty()) why = place::call(base + BEGINS, BEGINS_CALL, &water_begins);
    if (why.empty()) why = place::call(base + MAKING, MAKING_CALL, &behind_making);
    if (why.empty()) why = place::stub(base + TEST, OLD, code);
    if (why.empty()) hle::log(Level::Info, TARGET, "glass drawn after the water looks through the picture made for it");
    else hle::log(Level::Warn, TARGET, "glass drawn after the water: left as it is: " + why);
}

uint64_t* at(int list, int array, int layer) {
    return reinterpret_cast<uint64_t*>(BASE + LISTS[list][array]) + layer;
}

// In place of the teardown: A's lent layers cleared, then the title's own.
// The four argument registers go on as they came.
uint64_t teardown(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    int cleared = 0;
    for (int layer = 0; layer < 3; ++layer) {
        const uint64_t b0 = *at(1, 0, layer), b1 = *at(1, 1, layer);
        if (*at(0, 0, layer) == b0 && *at(0, 1, layer) == b1 && (b0 | b1) != 0) {
            *at(0, 0, layer) = 0;
            *at(0, 1, layer) = 0;
            ++cleared;
        }
    }
    hle::log(Level::Info, TARGET,
             "reflections: tile-list teardown: " + std::to_string(cleared) +
                 " of 3 layers lent from the second list, cleared first");
    using Fn = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t);
    return reinterpret_cast<Fn>(ORIGINAL)(a, b, c, d);
}

}  // namespace

void install(uintptr_t base) {
    BASE = base;
    install_direct(base);
    install_atlas(base);
    smoothing_asked(base);
    raw_asked(base);
    reach_asked(base);
    trails_asked(base);
    install_wet_glass(base);
    if (const std::string error = place::detour(base + TEARDOWN, TEARDOWN_ENTRY, &teardown, ORIGINAL); !error.empty())
        hle::log(Level::Warn, TARGET, "reflections: the tile lists' teardown left as it is (" + error + ")");
    else
        hle::log(Level::Info, TARGET, "reflections: lent tile-list layers freed once at the teardown");
}

}  // namespace vicious::app::refllists
