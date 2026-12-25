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
#include "app/refllists.h"

#include <atomic>
#include <cstring>
#include <string>

#include "app/place.h"
#include "bridge/hle.h"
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

// The settings' hook: the flag for the global illumination level given.
void gi_given(double level) {
    uint8_t* flag = g_flag.load(std::memory_order_acquire);
    if (!flag) return;
    const uint8_t v = level >= 3.0 ? 0 : 1;
    *reinterpret_cast<volatile uint8_t*>(flag) = v;
    if (g_written.exchange(v, std::memory_order_relaxed) != v)
        hle::log(Level::Info, TARGET,
                 "reflections: global illumination level " + std::to_string(int(level)) + ": " +
                     (v == 0 ? "the direct resolve (the upscale step off)" : "the title's upscale step") +
                     " (VICIOUS_REFL_DIRECT)");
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
    g_flag.store(flag, std::memory_order_release);
    vicious_hle_options_on_gi(&gi_given);
    hle::log(Level::Info, TARGET,
             "reflections: the direct resolve while global illumination is ultra, the title's upscale step below "
             "(VICIOUS_REFL_DIRECT)");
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
    install_direct(base);
    BASE = base;
    if (const std::string error = place::detour(base + TEARDOWN, TEARDOWN_ENTRY, &teardown, ORIGINAL); !error.empty())
        hle::log(Level::Warn, TARGET, "reflections: the tile lists' teardown left as it is (" + error + ")");
    else
        hle::log(Level::Info, TARGET, "reflections: lent tile-list layers freed once at the teardown");
}

}  // namespace vicious::app::refllists
