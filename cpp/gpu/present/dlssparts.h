// DLSS's plain parts (dlss.cpp), header only so the tests check them without
// a library (tests\gpu\test_dlssparts.cpp): the title's render grid and the
// render size taken without the grid's padding past the output's aspect.
#pragma once

#include <array>
#include <cstdint>

namespace vicious::gpu::present::dlss {

// Both sides of the title's render size are multiples of this: it makes
// targets of a half, a quarter and a sixteenth of the size rounding down and
// counts the 16-pixel tiles they hold rounding up.
inline constexpr int32_t GRID = 16;

// The part of a `render` size that holds the picture for an output of
// `output`. Rounding a side to the grid (GRID) can leave up to 16 lines past
// the output's aspect (960x544 for 1920x1080) that the title never draws:
// the size at the output's exact aspect, where that is a whole number of
// pixels at most 16 short of the side, else `render` as it is.
inline std::array<uint32_t, 2> crop_grid_padding(std::array<uint32_t, 2> render, std::array<uint32_t, 2> output) {
    const uint64_t rw = render[0], rh = render[1], ow = output[0], oh = output[1];
    if (rw == 0 || rh == 0 || ow == 0 || oh == 0) return render;
    // The side at the exact aspect, if it fits (0: not).
    const auto exact = [](uint64_t side, uint64_t product, uint64_t of) -> uint64_t {
        const bool fits = product % of == 0 && product / of > 0 && side > product / of &&
                          side - product / of <= uint64_t(GRID);
        return fits ? product / of : 0;
    };
    if (const uint64_t height = exact(rh, rw * oh, ow)) return {render[0], uint32_t(height)};
    if (const uint64_t width = exact(rw, rh * ow, oh)) return {uint32_t(width), render[1]};
    return render;
}

// Whether the card has room for DLSS 5's network, stepped once an evaluation with the card's bytes
// `used`, those at which it is `full` and what the network's `pictures` take: out after OVER_LOOKS in
// a row OVER past full, or one FAR_OVER past it; in again once its pictures and SPARE fit under that
// for `wait` in a row, twice as many each time it had to go.
struct Room {
    static constexpr uint64_t OVER = 64ull << 20, FAR_OVER = 256ull << 20, SPARE = 256ull << 20;
    static constexpr uint32_t OVER_LOOKS = 12, WAIT = 120, WAIT_MOST = 7200;
    bool out = false;
    uint32_t looks = 0, wait = WAIT;

    bool step(uint64_t used, uint64_t full, uint64_t pictures) {
        if (!out) {
            looks = used > full + OVER ? looks + 1 : 0;
            if (looks < OVER_LOOKS && used <= full + FAR_OVER) return true;
            out = true;
            looks = 0;
            return false;
        }
        looks = used + pictures + SPARE <= full ? looks + 1 : 0;
        if (looks < wait) return false;
        out = false;
        looks = 0;
        wait = wait * 2 < WAIT_MOST ? wait * 2 : WAIT_MOST;
        return true;
    }
};

}  // namespace vicious::gpu::present::dlss
