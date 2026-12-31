// Trail through four points: how long one stretch, which spot of it nearest hunter, what lies so far down it. And same
// nearest spot on trail that three or four points only pull at.
//
// Big beast walks trail bone by bone: next one waits on last. Here eight bones snapped in one bite, axis to paw. What
// he sums from bone to bone is summed from bone to bone here too, one behind other, so last pebble of it same.
//
// Steps of trail are same for every trail snapped in as many bones, so those scratched in cave wall one time.
#include "app/titlesums.h"

#include <array>
#include <cfloat>

#include "app/lanes.h"

namespace vicious::app::titlesums::curves {
namespace {

using namespace lanes;

enum Kind { THROUGH = 0, THREE = 3, FOUR = 4 };

// THROUGH: twice spot at t is ((a t + b) t + c) t + d. Others: four points themselves.
template <Kind K, class V>
struct Bend {
    V a, b, c, d;

    __forceinline V at(V t) const {
        const V rest = sub(all<V>(1.0f), t);
        if constexpr (K == FOUR) {
            const V tail = plus(t, d, mul(mul(rest, all<V>(3.0f)), c));
            const V head = plus(mul(t, all<V>(3.0f)), b, mul(rest, a));
            return plus(mul(t, t), tail, mul(mul(rest, rest), head));
        } else if constexpr (K == THREE) {
            const V tail = plus(mul(rest, all<V>(2.0f)), b, mul(t, c));
            return plus(t, tail, mul(mul(rest, rest), a));
        } else {
            return mul(plus(t, plus(t, plus(t, a, b), c), d), all<V>(0.5f));
        }
    }
};

template <Kind K>
using Trail = Bend<K, __m128>;

Trail<THROUGH> through(__m128 p0, __m128 p1, __m128 p2, __m128 p3) {
    const __m128 three = _mm_set1_ps(-3.0f);
    const __m128 tail = from(p2, _mm_set1_ps(4.0f), p3);
    return {from(p1, three, sub(plus(p2, three, p3), p0)),
            plus(p0, _mm_set1_ps(2.0f), less(p1, _mm_set1_ps(-5.0f), tail)), sub(p2, p0), add(p1, p1)};
}

// One trail, eight bones in one bite: paw for each axis.
struct Wide {
    __m256 x, y, z;
};
__forceinline Wide wide(__m128 v) { return {spread_wide<0>(v), spread_wide<1>(v), spread_wide<2>(v)}; }
template <Kind K>
struct WideTrail {
    Bend<K, __m256> x, y, z;
    explicit WideTrail(const Trail<K>& t)
        : x{spread_wide<0>(t.a), spread_wide<0>(t.b), spread_wide<0>(t.c), spread_wide<0>(t.d)},
          y{spread_wide<1>(t.a), spread_wide<1>(t.b), spread_wide<1>(t.c), spread_wide<1>(t.d)},
          z{spread_wide<2>(t.a), spread_wide<2>(t.b), spread_wide<2>(t.c), spread_wide<2>(t.d)} {}
    __forceinline Wide at(__m256 t) const { return {x.at(t), y.at(t), z.at(t)}; }
};
__forceinline Wide apart(const Wide& a, const Wide& b) { return {sub(a.x, b.x), sub(a.y, b.y), sub(a.z, b.z)}; }
// (x x + y y) + z z, in that order.
__forceinline __m256 dot(const Wide& a, const Wide& b) {
    return add(add(mul(a.x, b.x), mul(a.y, b.y)), mul(a.z, b.z));
}
__forceinline __m128 dot(__m128 a, __m128 b) {
    const __m128 by = _mm_blend_ps(mul(a, b), _mm_setzero_ps(), 8);
    const __m128 half = _mm_hadd_ps(by, by);
    return _mm_hadd_ps(half, half);
}

// Spot before each: `now` one paw on, with last of bite before in head paw. `last` then holds `now` turned, whose head
// paw next bite begins at.
__forceinline __m256 before(__m256 now, __m256& last) {
    const __m256 turned = _mm256_permutevar8x32_ps(now, _mm256_setr_epi32(7, 0, 1, 2, 3, 4, 5, 6));
    const __m256 out = _mm256_blend_ps(turned, last, 1);
    last = turned;
    return out;
}
__forceinline Wide before(const Wide& now, Wide& last) {
    return {before(now.x, last.x), before(now.y, last.y), before(now.z, last.z)};
}

// Root of square; none where square too small to have one over it.
template <class V>
__forceinline V root(V square) {
    const V some = all<V>(FLT_MIN);
    if constexpr (sizeof(V) == 32) return both(_mm256_cmp_ps(some, square, _CMP_LE_OS), mul(over_root(square), square));
    else return both(_mm_cmp_ps(some, square, _CMP_LE_OS), mul(over_root(square), square));
}

// `t` with step on it one time, two times, up to eight, one behind other.
__forceinline void climb(float (&t)[8], float at, float step) {
    for (float& one : t) one = at += step;
}

// Steps of trails of up to KNOWN bones, from none on: scratched when cave wakes.
constexpr int32_t KNOWN = 32;
struct Steps {
    alignas(32) std::array<std::array<float, KNOWN>, KNOWN + 1> t{};
    std::array<float, KNOWN + 1> one{};
    Steps() {
        for (int32_t n = 1; n <= KNOWN; ++n) {
            one[size_t(n)] = 1.0f / float(n);
            float at = 0.0f;
            for (float& t_ : t[size_t(n)]) t_ = at += one[size_t(n)];
        }
    }
};
const Steps STEPS;

// Eight steps in one bite, off wall or climbed.
struct Climb {
    const float* wall = nullptr;
    float step, at = 0.0f;
    alignas(32) float own[8];
    explicit Climb(int32_t pieces) {
        if (pieces <= KNOWN) {
            wall = STEPS.t[size_t(pieces)].data();
            step = STEPS.one[size_t(pieces)];
        } else {
            step = 1.0f / float(pieces);
        }
    }
    __forceinline const float* eight() {
        if (wall) {
            const float* const got = wall;
            wall += 8;
            return got;
        }
        climb(own, at, step);
        at = own[7];
        return own;
    }
};

struct Bone {
    int32_t number;
    float t, part;
};

// Bone nearest `place`, last of those as near. number -1: none was.
template <Kind K>
Bone nearest_bone(const Trail<K>& trail, __m128 start, int32_t pieces, __m128 place) {
    const WideTrail<K> eight(trail);
    const Wide places = wide(place);
    Wide last = wide(start);
    Climb climbs(pieces);
    const __m256 zero = _mm256_setzero_ps(), one = all<__m256>(1.0f), step = all<__m256>(climbs.step);
    const __m256i count = _mm256_set1_epi32(pieces);
    __m256i numbers = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);
    __m256 best = all<__m256>(FLT_MAX), best_t = zero, best_part = zero, last_t = zero;
    __m256i best_number = _mm256_set1_epi32(-1);
    for (int32_t left = pieces;;) {
        const __m256 t = _mm256_loadu_ps(climbs.eight());
        const __m256 t_from = before(t, last_t);
        const Wide here = eight.at(t);
        const Wide head = before(here, last);
        const Wide way = apart(here, head);
        const __m256 square = dot(way, way);
        __m256 part = low(high(mul(over(square), dot(way, apart(places, head))), zero), one);
        part = both(_mm256_cmp_ps(all<__m256>(1e-12f), square, _CMP_LT_OS), part);
        const Wide off = {sub(plus(way.x, part, head.x), places.x), sub(plus(way.y, part, head.y), places.y),
                          sub(plus(way.z, part, head.z), places.z)};
        const __m256 far_off = dot(off, off);
        const __m256 nearer = both(_mm256_cmp_ps(far_off, best, _CMP_LE_OS),
                                   _mm256_castsi256_ps(_mm256_cmpgt_epi32(count, numbers)));
        // (THROUGH: on from bone's head. Others: back from its tail.)
        const __m256 on = K == THROUGH ? plus(part, step, t_from) : from(sub(one, part), step, t);
        best = _mm256_blendv_ps(best, far_off, nearer);
        best_t = _mm256_blendv_ps(best_t, on, nearer);
        best_part = _mm256_blendv_ps(best_part, part, nearer);
        best_number = _mm256_castps_si256(
            _mm256_blendv_ps(_mm256_castsi256_ps(best_number), _mm256_castsi256_ps(numbers), nearer));
        if ((left -= 8) <= 0) break;
        numbers = _mm256_add_epi32(numbers, _mm256_set1_epi32(8));
    }
    // Nearest of eight paws, and of those as near one with largest number.
    __m128 least = low(_mm256_castps256_ps128(best), _mm256_extractf128_ps(best, 1));
    least = low(least, _mm_movehl_ps(least, least));
    least = _mm_min_ss(least, _mm_movehdup_ps(least));
    const __m256i other = _mm256_castps_si256(_mm256_cmp_ps(best, _mm256_broadcastss_ps(least), _CMP_NEQ_UQ));
    const __m256i named = _mm256_or_si256(best_number, other);
    __m128i most = _mm_max_epi32(_mm256_castsi256_si128(named), _mm256_extracti128_si256(named, 1));
    most = _mm_max_epi32(most, _mm_unpackhi_epi64(most, most));
    most = _mm_max_epi32(most, _mm_shuffle_epi32(most, 1));
    const int32_t number = _mm_cvtsi128_si32(most);
    if (number < 0) return {-1, 0.0f, 0.0f};
    const __m256i paw = _mm256_castsi128_si256(_mm_cvtsi32_si128(number & 7));
    return {number, _mm256_cvtss_f32(_mm256_permutevar8x32_ps(best_t, paw)),
            _mm256_cvtss_f32(_mm256_permutevar8x32_ps(best_part, paw))};
}

template <Kind K>
void nearest_on(__m128* out, const Trail<K>& trail, __m128 start, int32_t pieces, const __m128* place, __m128* where) {
    float t = 0.0f;
    if (pieces > 0) {
        const Bone bone = nearest_bone(trail, start, pieces, *place);
        t = bone.t;
        if (where && bone.number >= 0) {
            const float step = 1.0f / float(pieces);
            float at = 0.0f;
            for (int32_t i = 0; i < bone.number; ++i) at += step;
            const __m128 head = bone.number > 0 ? trail.at(_mm_set1_ps(at)) : start;
            const __m128 way = sub(trail.at(_mm_set1_ps(at + step)), head);
            *where = plus(way, _mm_set1_ps(bone.part), head);
        }
    }
    *out = low(high(_mm_set1_ps(t), _mm_setzero_ps()), _mm_set1_ps(1.0f));
}

// One number in head three paws.
bool one_number(__m128 v) {
    const __m128i i = _mm_castps_si128(v);
    return (_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(i, _mm_shuffle_epi32(i, 0)))) & 7) == 7;
}

}  // Namespace

void length(const Curve* curve, __m128* out, const __m128* from_, const __m128* to) {
    const __m128 begin = *from_, end = *to;
    const int32_t pieces = curve->pieces;
    float sum = 0.0f;
    if (pieces > 0) {
        const Trail<THROUGH> trail = through(curve->points[0], curve->points[1], curve->points[2], curve->points[3]);
        const __m128 count = _mm_set1_ps(float(pieces)), near_it = rough_over(count);
        const __m128 step = mul(less(less(near_it, count, _mm_set1_ps(1.0f)), near_it, near_it), sub(begin, end));
        __m128 last = trail.at(begin);
        if (one_number(begin) && one_number(end)) {
            const WideTrail<THROUGH> eight(trail);
            Wide lasts = wide(last);
            alignas(32) float t[8], bones[8];
            float at = _mm_cvtss_f32(begin);
            const float one = _mm_cvtss_f32(step);
            for (int32_t left = pieces; left > 0; left -= 8) {
                climb(t, at, one);
                at = t[7];
                const Wide here = eight.at(_mm256_load_ps(t));
                const Wide way = apart(before(here, lasts), here);
                _mm256_store_ps(bones, root(dot(way, way)));
                for (int32_t i = 0; i < (left < 8 ? left : 8); ++i) sum += bones[i];
            }
        } else {
            __m128 t = begin;
            for (int32_t i = 0; i < pieces; ++i) {
                t = add(t, step);
                const __m128 here = trail.at(t), way = sub(last, here);
                sum += _mm_cvtss_f32(root(dot(way, way)));
                last = here;
            }
        }
    }
    *out = _mm_set1_ps(sum);
}

void nearest(__m128* out, const __m128* p0, const __m128* p1, const __m128* p2, const __m128* p3, int32_t pieces,
             const __m128* place, __m128* where) {
    nearest_on(out, through(*p0, *p1, *p2, *p3), *p1, pieces, place, where);
}

void nearest_drawn(__m128* out, const __m128* points, int32_t kind, int32_t pieces, const __m128* place,
                   __m128* where) {
    const __m128 none = _mm_setzero_ps();
    if (kind == FOUR) {
        const Trail<FOUR> trail{points[0], points[1], points[2], points[3]};
        nearest_on(out, trail, trail.at(none), pieces, place, where);
    } else if (kind == THREE) {
        const Trail<THREE> trail{points[0], points[1], points[2], none};
        nearest_on(out, trail, trail.at(none), pieces, place, where);
    } else {
        // (Any other kind: all of it heaped on middle of world, as big beast heaps it.)
        nearest_on(out, Trail<THREE>{none, none, none, none}, none, pieces, place, where);
    }
}

uint32_t along(const Curve* curve, const __m128* far_off, __m128* out, __m128* t) {
    const int32_t pieces = curve->pieces;
    const __m128 end = curve->points[2];
    if (pieces > 0) {
        const __m128 start = curve->points[1], far_ = *far_off;
        const Trail<THROUGH> trail = through(curve->points[0], start, end, curve->points[3]);
        const WideTrail<THROUGH> eight(trail);
        Wide last = wide(start);
        Climb climbs(pieces);
        // All four paws have to be reached, and what no number is never is.
        const bool never = _mm_movemask_ps(_mm_cmp_ps(far_, far_, _CMP_UNORD_Q)) != 0;
        __m128 most = high(far_, _mm_movehl_ps(far_, far_));
        most = _mm_max_ss(most, _mm_movehdup_ps(most));
        const float wanted = _mm_cvtss_f32(most);
        alignas(32) float bones[8];
        float sum = 0.0f, t_from = 0.0f;
        for (int32_t number = 0; number < pieces && !never; number += 8) {
            const float* const ts = climbs.eight();
            const Wide here = eight.at(_mm256_loadu_ps(ts));
            const Wide way = apart(before(here, last), here);
            _mm256_store_ps(bones, root(dot(way, way)));
            const int32_t many = pieces - number < 8 ? pieces - number : 8;
            for (int32_t i = 0; i < many; ++i) {
                const float so_far = sum + bones[i];
                if (!(wanted <= so_far)) {
                    sum = so_far;
                    t_from = ts[i];
                    continue;
                }
                const __m128 zero = _mm_setzero_ps(), one = _mm_set1_ps(1.0f);
                const __m128 head = number + i > 0 ? trail.at(_mm_set1_ps(t_from)) : start;
                const __m128 bone = sub(trail.at(_mm_set1_ps(ts[i])), head);
                const __m128 more = sub(far_, _mm_set1_ps(sum)), square = dot(bone, bone);
                const __m128 ahead = both(_mm_cmp_ps(_mm_set1_ps(1e-5f), square, _CMP_LT_OS),
                                          mul(over_root(square), bone));
                *out = plus(ahead, more, head);
                if (t) {
                    __m128 at = _mm_set1_ps(t_from);
                    if (bones[i] != 0.0f) {
                        const __m128 way_on = mul(more, _mm_set1_ps(climbs.step));
                        at = low(high(plus(way_on, over(_mm_set1_ps(bones[i])), at), zero), one);
                    }
                    *t = at;
                }
                return 1;
            }
        }
    }
    *out = end;
    if (t) *t = _mm_set1_ps(1.0f);
    return 0;
}

}  // Namespace vicious::app::titlesums::curves
