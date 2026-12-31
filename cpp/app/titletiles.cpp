// What stands before what. Big beast paints rough shapes of big stones with his own paws, and asks that painting later
// what they hide. Painting is twelve hides, four across, three down, each 32 by 24.
//
// Shape's triangles are turned to screen and each is notched in heap of every hide it touches. Big beast takes one,
// finds it looks away, takes next. Here eight are looked at in one bite; those that look at hunter are packed
// together, and when eight of them lie there those are worked in one bite too.
//
// Painting those heaps stays his: he asks all spots of a patch in one bite already.
#include "app/titlesums.h"

#include <bit>
#include <cstring>

#include "app/lanes.h"

namespace vicious::app::titlesums::tiles {
namespace {

using namespace lanes;

constexpr uint32_t TILES = 12, ACROSS = 4, DOWN = 3, HEAP = 0x700;
constexpr float WIDE = 32.0f, TALL = 24.0f;
constexpr uintptr_t CUT = 0x4dea190;  // Shape that reaches behind hunter: big beast cuts that himself.

uintptr_t g_base = 0;

// Edge at spot is c + a y - b x; spot inside where all three over ground. Fourth: how near it is there.
struct Triangle {
    __m128 c, a, b;
    __m128 bounds;  // Left, right, top, bottom.
};
static_assert(sizeof(Triangle) == 64);

struct Picture {
    int32_t large[TILES];  // Heap's head on.
    int32_t small[TILES];  // Heap's tail back.
    __m128 turn[4];
    float more[11];
    float nearness;
    float other[8];
    float too_far;
    uint32_t leave_out;  // Tiny ones: 1 too far off, 2 all corners on one spot, 4 no spot inside.
    int32_t count;
    uint16_t heaps[TILES][HEAP];
    uint8_t between[4];
    Triangle triangles[HEAP];
};
static_assert(offsetof(Picture, turn) == 0x60 && offsetof(Picture, nearness) == 0xCC);
static_assert(offsetof(Picture, too_far) == 0xF0 && offsetof(Picture, count) == 0xF8);
static_assert(offsetof(Picture, heaps) == 0xFC && offsetof(Picture, triangles) == 0xA900);

__forceinline __m256 twice(__m128 v) { return _mm256_set_m128(v, v); }
__forceinline uint32_t pebbles(__m256 v) { return uint32_t(_mm256_movemask_ps(v)); }
__forceinline __m256 below(__m256 a, __m256 b) { return _mm256_cmp_ps(a, b, _CMP_LT_OS); }
// One over, guess chewed two times.
__forceinline __m256 over_twice(__m256 v) {
    const __m256 one = all<__m256>(1.0f), once = over(v);
    return from(less(v, once, one), once, once);
}

// Eight corners to screen: across and down by one over their depth, nearness by its own number.
struct Turn {
    __m256 x, y, z, w, nearness;
    explicit Turn(const Picture& p)
        : x(twice(p.turn[0])), y(twice(p.turn[1])), z(twice(p.turn[2])), w(twice(p.turn[3])),
          nearness(all<__m256>(p.nearness)) {}
    __forceinline __m256 pair(const __m128* at) const {
        const __m256 v = _mm256_loadu_ps(reinterpret_cast<const float*>(at));
        return plus(_mm256_permute_ps(v, 0xAA), z,
                    plus(_mm256_permute_ps(v, 0x55), y, plus(_mm256_permute_ps(v, 0x00), x, w)));
    }
    __forceinline void put(__m128* to, __m256 v, __m256 by) const {
        _mm256_storeu_ps(reinterpret_cast<float*>(to), _mm256_blend_ps(mul(by, v), mul(v, nearness), 0x44));
    }
    __forceinline void eight(const __m128* at, __m128* to) const {
        const __m256 a = pair(at), b = pair(at + 2), c = pair(at + 4), d = pair(at + 6);
        const __m256 by = over_twice(_mm256_shuffle_ps(_mm256_shuffle_ps(a, b, 0xFF), _mm256_shuffle_ps(c, d, 0xFF), 0x88));
        put(to, a, _mm256_permute_ps(by, 0x00));
        put(to + 2, b, _mm256_permute_ps(by, 0x55));
        put(to + 4, c, _mm256_permute_ps(by, 0xAA));
        put(to + 6, d, _mm256_permute_ps(by, 0xFF));
    }
};

struct Corner {
    __m256 x, y, z;
};
__forceinline Corner corners_of(const __m128* at, const uint8_t* names) {
    const auto pair = [&](int i) { return _mm256_set_m128(at[names[i + 4]], at[names[i]]); };
    const __m256 a = pair(0), b = pair(1), c = pair(2), d = pair(3);
    const __m256 ab = _mm256_unpacklo_ps(a, b), cd = _mm256_unpacklo_ps(c, d);
    return {_mm256_shuffle_ps(ab, cd, 0x44), _mm256_shuffle_ps(ab, cd, 0xEE),
            _mm256_shuffle_ps(_mm256_unpackhi_ps(a, b), _mm256_unpackhi_ps(c, d), 0x44)};
}

// Eight triangles, how near aside.
struct Flat {
    __m256 dx[3], dy[3];  // Corner to next, back way.
    __m256 area;          // Over ground: looks at hunter.
    __m256 left, right, top, bottom;
    __forceinline explicit Flat(const Corner (&v)[3]) {
        for (int i = 0; i < 3; ++i) {
            const int n = i == 2 ? 0 : i + 1;
            dx[i] = sub(v[i].x, v[n].x);
            dy[i] = sub(v[i].y, v[n].y);
        }
        area = less(dx[0], dy[2], mul(dy[0], dx[2]));
        left = _mm256_floor_ps(low(low(v[0].x, v[1].x), v[2].x));
        top = _mm256_floor_ps(low(low(v[0].y, v[1].y), v[2].y));
        right = high(high(v[0].x, v[1].x), v[2].x);
        bottom = high(high(v[0].y, v[1].y), v[2].y);
    }
    // Those that look at hunter and lie on painting.
    __forceinline uint32_t seen() const {
        const __m256 none = _mm256_setzero_ps();
        const __m256 across = both(below(none, right), below(left, all<__m256>(WIDE * ACROSS)));
        const __m256 down = both(below(none, bottom), below(top, all<__m256>(TALL * DOWN)));
        return pebbles(both(both(across, down), below(none, area)));
    }
};

// Rows into columns, eight by eight.
__forceinline void turn_over(__m256 (&r)[8]) {
    __m256 p[8], f[8];
    for (int i = 0; i < 8; i += 2) p[i] = _mm256_unpacklo_ps(r[i], r[i + 1]), p[i + 1] = _mm256_unpackhi_ps(r[i], r[i + 1]);
    for (int i = 0; i < 8; i += 4)
        for (int n = 0; n < 2; ++n) {
            f[i + 2 * n] = _mm256_shuffle_ps(p[i + n], p[i + n + 2], 0x44);
            f[i + 2 * n + 1] = _mm256_shuffle_ps(p[i + n], p[i + n + 2], 0xEE);
        }
    for (int i = 0; i < 4; ++i) {
        r[i] = _mm256_permute2f128_ps(f[i], f[i + 4], 0x20);
        r[i + 4] = _mm256_permute2f128_ps(f[i], f[i + 4], 0x31);
    }
}

// Whether tiny one has any spot inside: two patches across, four rows, from its head on. Wider ones always.
bool any_spot(const Triangle& t) {
    // (What is taken from what: as big beast takes it.)
    const __m128 size = sub(_mm_shuffle_ps(t.bounds, t.bounds, 0xFE), t.bounds);
    if ((_mm_movemask_ps(_mm_cmp_ps(size, _mm_set1_ps(2.0f), _CMP_LE_OS)) & 3) != 3) return true;
    const __m128 sign = _mm_set1_ps(-0.0f);
    const __m128 begin = from(t.b, spread<0>(t.bounds), plus(spread<2>(t.bounds), t.a, t.c));
    const __m256 at = plus(twice(_mm_xor_ps(t.b, sign)), _mm256_setr_ps(0, 0, 0, 0, 1, 1, 1, 1), twice(begin));
    const __m256 limit[3] = {_mm256_permute_ps(at, 0x00), _mm256_permute_ps(at, 0x55), _mm256_permute_ps(at, 0xAA)};
    const __m128 a[3] = {spread<0>(t.a), spread<1>(t.a), spread<2>(t.a)};
    const __m128 b[3] = {spread<0>(t.b), spread<1>(t.b), spread<2>(t.b)};
    const __m128 across = _mm_setr_ps(0, 0.5f, 0, 0.5f), down = _mm_setr_ps(0, 0, 0.5f, 0.5f);
    __m256 row[3], step[3];
    for (int i = 0; i < 3; ++i) {
        row[i] = twice(_mm_xor_ps(from(across, b[i], mul(a[i], down)), sign));
        step[i] = twice(_mm_xor_ps(a[i], sign));
    }
    for (int n = 0;; ++n) {
        const __m256 in = both(both(below(row[0], limit[0]), below(row[1], limit[1])), below(row[2], limit[2]));
        if (pebbles(in)) return true;
        if (n == 3) return false;
        for (int i = 0; i < 3; ++i) row[i] = add(row[i], step[i]);
    }
}

// Names of those seen, until eight lie together; and which paw goes where to pack them.
struct Waiting {
    alignas(16) uint8_t names[3][16]{};
    uint32_t many = 0;
};
struct PackedNames {
    alignas(16) uint8_t paws[256][8];
};
constexpr PackedNames PACKED = [] {
    PackedNames p{};
    for (uint32_t bits = 0; bits < 256; ++bits) {
        uint32_t n = 0;
        for (uint8_t paw = 0; paw < 8; ++paw)
            if (bits >> paw & 1) p.paws[bits][n++] = paw;
        while (n < 8) p.paws[bits][n++] = 0x80;
    }
    return p;
}();

// First `many` of eight, all of them seen, into heaps of hides they touch.
__declspec(noinline) void put_seen(Picture& p, const __m128* corners, const Waiting& w, uint32_t many) {
    const Corner v[3] = {corners_of(corners, w.names[0]), corners_of(corners, w.names[1]), corners_of(corners, w.names[2])};
    const Flat t(v);
    const __m256 none = _mm256_setzero_ps();
    uint32_t left = (1u << many) - 1;
    const __m256 size = high(sub(t.right, t.left), sub(t.bottom, t.top));
    const uint32_t small = pebbles(_mm256_cmp_ps(size, all<__m256>(4.0f), _CMP_LE_OS));
    const uint32_t tiny = pebbles(_mm256_cmp_ps(size, all<__m256>(2.0f), _CMP_LE_OS));
    if (tiny & left) {
        if (p.leave_out & 1) {
            const __m256 far_ = all<__m256>(p.too_far);
            left &= ~(tiny & pebbles(both(both(below(far_, v[0].z), below(far_, v[1].z)), below(far_, v[2].z))));
        }
        if (p.leave_out & 2) {
            const auto spot = [](__m256 f) {
                return _mm256_round_ps(add(f, all<__m256>(0.5f)), _MM_FROUND_TO_ZERO | _MM_FROUND_NO_EXC);
            };
            const auto one = [&](__m256 a, __m256 b, __m256 c) {
                const __m256 mid = spot(b);
                return both(_mm256_cmp_ps(spot(a), mid, _CMP_EQ_OQ), _mm256_cmp_ps(spot(c), mid, _CMP_EQ_OQ));
            };
            left &= ~(tiny & pebbles(both(one(v[0].x, v[1].x, v[2].x), one(v[0].y, v[1].y, v[2].y))));
        }
        if (!left) return;
    }

    // Three edges, and each hide's corner that lies deepest inside: hide wholly outside one edge is not touched.
    const __m256 wide = all<__m256>(WIDE), tall = all<__m256>(TALL);
    __m256 edge[3], corner[3], drop[3], against[ACROSS][3];
    for (int i = 0; i < 3; ++i) {
        edge[i] = from(v[i].y, t.dx[i], mul(t.dy[i], v[i].x));
        corner[i] = less(t.dy[i], both(below(t.dy[i], none), wide),
                         mul(t.dx[i], both(_mm256_cmp_ps(t.dx[i], none, _CMP_NLT_US), tall)));
        drop[i] = mul(t.dx[i], tall);
        for (uint32_t n = 0; n < ACROSS; ++n) against[n][i] = from(all<__m256>(float(n) * WIDE), t.dy[i], edge[i]);
    }
    uint32_t columns[ACROSS], touched[TILES] = {}, hit = 0;
    for (uint32_t n = 0; n < ACROSS; ++n) {
        const __m256 begin = all<__m256>(float(n) * WIDE);
        columns[n] = left & pebbles(both(below(begin, t.right), below(t.left, add(begin, wide))));
    }
    for (uint32_t row = 0; row < DOWN; ++row) {
        if (row)
            for (int i = 0; i < 3; ++i) corner[i] = sub(corner[i], drop[i]);
        const __m256 begin = all<__m256>(float(row) * TALL);
        const uint32_t rows = pebbles(both(below(begin, t.bottom), below(t.top, add(begin, tall))));
        // (Nobody in this row: no edge asked.)
        if (!(rows & left)) continue;
        for (uint32_t n = 0; n < ACROSS; ++n) {
            const __m256 in = both(both(below(corner[0], against[n][0]), below(corner[1], against[n][1])),
                                   below(corner[2], against[n][2]));
            hit |= touched[row * ACROSS + n] = rows & columns[n] & pebbles(in);
        }
    }
    if (!hit) return;

    // How near, and how that bends across and down.
    const __m256 near0 = over_twice(v[0].z), near1 = over_twice(v[1].z), near2 = over_twice(v[2].z);
    const __m256 d0 = sub(near0, near1), d2 = sub(near2, near0), by = over_twice(t.area);
    const __m256 across = mul(by, less(t.dy[0], d2, mul(t.dy[2], d0)));
    const __m256 down = mul(by, less(t.dx[2], d0, mul(d2, t.dx[0])));
    __m256 head[8] = {edge[0], edge[1], edge[2], plus(down, v[0].y, plus(across, v[0].x, near0)),
                      t.dx[0], t.dx[1], t.dx[2], _mm256_xor_ps(down, all<__m256>(-0.0f))};
    __m256 tail[8] = {t.dy[0], t.dy[1], t.dy[2], across, t.left, t.right, t.top, t.bottom};
    turn_over(head);
    turn_over(tail);

    uint16_t number[8];
    uint32_t in = 0;
    for (; hit && p.count < int32_t(HEAP); hit &= hit - 1) {
        const uint32_t paw = uint32_t(std::countr_zero(hit));
        Triangle& to = p.triangles[p.count];
        _mm256_storeu_ps(reinterpret_cast<float*>(&to), head[paw]);
        _mm256_storeu_ps(reinterpret_cast<float*>(&to) + 8, tail[paw]);
        if ((p.leave_out & 4) && (tiny >> paw & 1) && !any_spot(to)) continue;
        number[paw] = uint16_t(p.count++);
        in |= 1u << paw;
    }
    for (uint32_t tile = 0; tile < TILES; ++tile)
        for (uint32_t m = touched[tile] & in; m; m &= m - 1) {
            const uint32_t paw = uint32_t(std::countr_zero(m));
            const int32_t at = small >> paw & 1 ? p.small[tile]-- : p.large[tile]++;
            if (uint32_t(at) < HEAP) p.heaps[tile][at] = number[paw];
        }
}

// Eight triangles' names, three corners each side by side, into heap for each corner.
__forceinline void part(const uint8_t* which, __m128i (&names)[3]) {
    const __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(which));
    const __m128i b = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(which + 16));
    constexpr char _ = -1;
    names[0] = _mm_or_si128(_mm_shuffle_epi8(a, _mm_setr_epi8(0, 3, 6, 9, 12, 15, _, _, _, _, _, _, _, _, _, _)),
                            _mm_shuffle_epi8(b, _mm_setr_epi8(_, _, _, _, _, _, 2, 5, _, _, _, _, _, _, _, _)));
    names[1] = _mm_or_si128(_mm_shuffle_epi8(a, _mm_setr_epi8(1, 4, 7, 10, 13, _, _, _, _, _, _, _, _, _, _, _)),
                            _mm_shuffle_epi8(b, _mm_setr_epi8(_, _, _, _, _, 0, 3, 6, _, _, _, _, _, _, _, _)));
    names[2] = _mm_or_si128(_mm_shuffle_epi8(a, _mm_setr_epi8(2, 5, 8, 11, 14, _, _, _, _, _, _, _, _, _, _, _)),
                            _mm_shuffle_epi8(b, _mm_setr_epi8(_, _, _, _, _, 1, 4, 7, _, _, _, _, _, _, _, _)));
}

void put_all(Picture& p, const __m128* corners, const uint8_t* which, uint32_t triangles) {
    Waiting w;
    for (uint32_t first = 0; first < triangles; first += 8, which += 24) {
        const uint32_t here = triangles - first < 8 ? triangles - first : 8;
        __m128i lanes[3];
        if (here == 8) {
            part(which, lanes);
        } else {
            uint8_t last[24]{};
            memcpy(last, which, size_t(here) * 3);
            part(last, lanes);
        }
        alignas(16) uint8_t names[3][16];
        for (int i = 0; i < 3; ++i) _mm_store_si128(reinterpret_cast<__m128i*>(names[i]), lanes[i]);
        const Flat t({corners_of(corners, names[0]), corners_of(corners, names[1]), corners_of(corners, names[2])});
        const uint32_t seen = t.seen() & ((1u << here) - 1);
        if (!seen) continue;
        const __m128i order = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(PACKED.paws[seen]));
        for (int i = 0; i < 3; ++i)
            _mm_storel_epi64(reinterpret_cast<__m128i*>(w.names[i] + w.many), _mm_shuffle_epi8(lanes[i], order));
        w.many += uint32_t(std::popcount(seen));
        if (w.many < 8) continue;
        put_seen(p, corners, w, 8);
        if (p.count >= int32_t(HEAP)) return;
        w.many -= 8;
        for (auto& n : w.names) memcpy(n, n + 8, 8);
    }
    if (w.many) put_seen(p, corners, w, w.many);
}

}  // Namespace

void begin(uintptr_t base) { g_base = base; }

void put(void* picture, const __m128* from_, const uint8_t* which, uint32_t names, int32_t corners, uint8_t behind) {
    Picture& p = *static_cast<Picture*>(picture);
    const int32_t before = p.count;
    if (before > int32_t(HEAP) - 3) return;
    if (behind) {
        using Cut = int32_t (*)(void*, const __m128*, const uint8_t*, uint32_t, int32_t, Triangle*, int32_t);
        const int32_t more = reinterpret_cast<Cut>(g_base + CUT)(picture, from_, which, names, corners,
                                                                 p.triangles + before, before);
        p.count += more;
        return;
    }
    if (int32_t(names) < 1) return;
    // (Shape has no more corners than one pebble-heap of eight names.)
    __m128 on_screen[256 + 8];
    const uint32_t many = corners < 0 ? 0 : corners > 256 ? 256 : uint32_t(corners);
    const Turn turn(p);
    uint32_t at = 0;
    for (; at + 8 <= many; at += 8) turn.eight(from_ + at, on_screen + at);
    if (at < many) {
        __m128 last[8]{};
        memcpy(last, from_ + at, size_t(many - at) * sizeof(__m128));
        turn.eight(last, on_screen + at);
    }
    put_all(p, on_screen, which, (names + 2) / 3);
}

}  // Namespace vicious::app::titlesums::tiles
