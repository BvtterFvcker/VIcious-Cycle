// Which pipelines no run has drawn yet a draw is likeliest to ask for next.
// (make.cpp)
#pragma once

#include <cstdint>
#include <unordered_set>

namespace vicious::gpu::pipeline {

// A graphics pipeline's programs as numbers: all of them, those before the
// pixel stage, and the pixel program (0: none).
struct ProgramSet {
    uint64_t full = 0, geometry = 0, pixel = 0;
};

// What earlier runs drew with, and how near another pipeline is to it.
struct DrawnPrograms {
    static constexpr uint8_t RANKS = 6;
    static constexpr uint8_t UNLIKELY = UINT8_MAX;

    std::unordered_set<uint64_t> full, geometry, pixel;

    void add(const ProgramSet& s) {
        full.insert(s.full);
        geometry.insert(s.geometry);
        if (s.pixel != 0) pixel.insert(s.pixel);
    }

    // 0 the likeliest: the quad mask variant of a drawn pipeline; 1 the same
    // programs with another state; 2 a drawn pixel program with drawn
    // geometry; 3 a drawn pixel program; 4 drawn geometry; 5 the variant of
    // one with drawn programs. UNLIKELY: nothing drawn is like it.
    uint8_t rank(const ProgramSet& s, bool variant, bool base_drawn) const {
        const bool same = full.contains(s.full);
        if (variant) return base_drawn ? 0 : same ? 5 : UNLIKELY;
        if (same) return 1;
        const bool drawn_pixel = s.pixel != 0 && pixel.contains(s.pixel);
        const bool drawn_geometry = geometry.contains(s.geometry);
        if (drawn_pixel) return drawn_geometry ? 2 : 3;
        return drawn_geometry ? 4 : UNLIKELY;
    }
};

}  // namespace vicious::gpu::pipeline
