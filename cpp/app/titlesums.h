// Big beast's own sums, scratched shorter: same pebbles in, same pebbles out, each rounding where he rounds.
//
// Clan of sums, one switch each, all lit: VICIOUS_SHORT_CURVES (trail through points: how long, where nearest, what
// so far along), _TILES (what stands before what), _WAITS (hunters that wait on hunters), _BALLS (stones that hold
// one spot), _KEYS (what bends with sun), _STAGES (who wakes when hunt over), _LINES (what is in view), _GRIDS (small stuff on
// ground). 0 leaves clan to big beast; so does strange moult, and hide without wide paws.
#pragma once

#include <cstdint>
#include <immintrin.h>
#include <string_view>

namespace vicious::app::titlesums {

// Four points, and how many short bones trail between second and third is snapped in.
struct Curve {
    __m128 points[4];
    __m128 other;
    int32_t pieces;
};
static_assert(offsetof(Curve, pieces) == 0x50);

namespace curves {
void length(const Curve* curve, __m128* out, const __m128* from, const __m128* to);
void nearest(__m128* out, const __m128* p0, const __m128* p1, const __m128* p2, const __m128* p3, int32_t pieces,
             const __m128* place, __m128* where);
void nearest_drawn(__m128* out, const __m128* points, int32_t kind, int32_t pieces, const __m128* place,
                   __m128* where);
uint32_t along(const Curve* curve, const __m128* far_off, __m128* out, __m128* t);
}  // Namespace curves

namespace keys {
// `count` tracks at `part` of way from notch `key` to next. `names`: which of `places`, and which of four there.
void at_time(int32_t count, const uint32_t* track, const uint16_t* names, uint32_t key, float part, float* out,
             const uint16_t* places, int32_t keys, int32_t leave_out);
}  // Namespace keys

namespace balls {
struct Balls {
    int32_t count;
    const float *x, *y, *z, *size;  // Size: rubbed with itself.
};
// Of balls in eights `first` to `end`, those that hold `place`: names and how far, squared. How many there are then.
uint32_t holding(uint32_t* numbers, float* far_off, uint32_t have, const Balls* balls, uint32_t first, uint32_t end,
                 const float* place);
}  // Namespace balls

namespace waits {
// One off each hunt that waited on `hunt`.
void done(uint8_t* hunts, int16_t hunt);
// One more on each hunt that waits on `hunt`, which begins; and row of all that are held (`out`, behind it who is held
// for other reason).
void begin(uint8_t* hunts, uint32_t hunt);
void join(uint8_t* out, const uint8_t* held);
}  // Namespace waits

namespace world {
// All things of world table back to heap of loose ones. Trail that leads nowhere: all are loose anew.
void* give_all_back(uint8_t* owner);
}  // Namespace world

namespace tiles {
// Shape's triangles into heaps of hides they touch: `which` names three of `corners` for each.
void put(void* picture, const __m128* from, const uint8_t* which, uint32_t names, int32_t corners, uint8_t behind);
void begin(uintptr_t base);
}  // Namespace tiles

namespace stages {
// Who waited in ring at `slot` waits on one less; ready ones in `lists`, and `any` says there are some.
void release(const uint8_t* web, uint32_t* slot, uint8_t* lists, uint8_t* any);
// `count` pieces `which` of stage over.
void done(const uint8_t* web, uint32_t stage_no, const uint16_t* which, int32_t count);
void begin(uintptr_t base);
}  // Namespace stages

namespace seen {
// Lines of heap once all there: marks, what is far off, what has to be fetched and how much.
void lines(void* first, uint32_t count);
// From where to where goes what grid has in `view`.
void grid_bounds(uintptr_t grid, __m128* out, uintptr_t view);
// Whether anything grid has lies in ball.
bool grid_touched(uintptr_t grid, const __m128* ball);
void begin(uintptr_t base);
}  // Namespace seen

// Swaps every clan big beast's moult fits. Before any of his code gallops.
void install(std::string_view blake3_hex, uintptr_t base);

}  // Namespace vicious::app::titlesums
