// What is in view. World's stuff lies in heaps; each heap asked which of its things each eye draws; what any eye sees
// becomes line in list. All that on job hunters, each frame.
//
// `lines`: what becomes of those lines. Big beast walks them two times: once for marks (four locked bites at one stone
// for each thing) and how far, once more for how hungry each is and what has to be fetched. Here one walk; marks of one
// stone bitten in together, and only where not there yet.
//
// `grid_bounds`, `grid_touched`: grass and pebbles lie on grids, pebble for each field that has any. Grid that lies
// wholly in view needs no field looked at: its own pebbles say it. Else big beast looks himself.
#include "app/titlesums.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <limits>

#include "app/lanes.h"

namespace vicious::app::titlesums::seen {
namespace {

using namespace lanes;

uintptr_t g_base = 0;

template <class T>
__forceinline T at(uintptr_t where) {
    T t;
    memcpy(&t, reinterpret_cast<const void*>(where), sizeof t);
    return t;
}
template <class T>
__forceinline void put(uintptr_t where, T t) {
    memcpy(reinterpret_cast<void*>(where), &t, sizeof t);
}
template <class T>
__forceinline T own(uintptr_t rva) {
    return at<T>(g_base + rva);
}
template <class F>
__forceinline F title(uintptr_t rva) {
    return reinterpret_cast<F>(g_base + rva);
}

// ---- lines ----

// Who sees: eyes by kind, pebble each.
constexpr uintptr_t MAIN_A = 0x8fdc4e0, MAIN_B = 0x98e6410, LIT_A = 0x98e6418, LIT_B = 0x98e6420, FAR_OFF = 0x98e6428,
                    SUNS = 0x8fdc4e8, LOADER_EYES = 0x765f610, LOADER_A = 0x76d558c, LOADER_B = 0x76d5590;
// Heaps things lie in, by clan, and marks of each heap.
constexpr uintptr_t HEAPS = 0xabbe7c0, MARKS = 0xab75fb0;
constexpr uintptr_t CAMERA = 0xa210d10, CAMERAS = 0xa94bbb0, CAMERA_SIZE = 0x730, REACH = 0x68b9d64;
constexpr uintptr_t PARTS = 0xabbf3b0, PART_SIZE = 0x238;
constexpr uintptr_t VIEWER = 0x9f36120, LEAST = 0x9f36104, TALE = 0x76d5420, SOUGHT = 0x98d781d, WATCHED = 0x98d7814;
// Lists many hunters add to: how long allowed, how long now.
constexpr uintptr_t ASKS_MOST = 0x9f160c0, ASKS = 0x9f160c4, ASKED = 0x9f160c8, MAKES_MOST = 0x9f160f0,
                    MAKES = 0x9f160f4, MADE = 0x9f160f8;
// Big beast's own tricks, for what is rare.
constexpr uintptr_t HUNGER = 0x4e7cd20, AHEAD_OF = 0x4e7d1b0, OPTIONS = 0x4f2b4a0, OUT_OF_REACH = 0x4f2b550,
                    STANDS_FOR = 0x25e64f0, EYE = 0x4f2b0e0, NEAR_EYE = 0x4f2b390, HOLD = 0x4f2b340, BOX = 0x4f2b110,
                    BOX_OF_MODEL = 0x4f2b260, BOX_OF_PART = 0x4f2b280;

constexpr uint32_t LIVES = 1;
constexpr uint64_t PLACED = 1, LOADS = 1 << 2, SETTLED = 1 << 2 | 1 << 8, HELD = 1ull << 37, URGENT = 1ull << 40,
                   STOOD_FOR = 1ull << 46;
constexpr uint32_t WEIGHED = 0x101E, STREAMED = 0x759E;  // Clans, pebble each.
constexpr size_t BITE = 128, SNIFF = 6;

struct Line {
    uintptr_t object;
    float distance;
    uint32_t flags;
    uint64_t eyes;  // Low eight: how faded.
    uint64_t kind;

    __forceinline uintptr_t thing() const { return flags & LIVES ? object : 0; }
    __forceinline uint32_t clan() const { return uint32_t(kind >> 33) & 15; }
    __forceinline uint32_t step() const { return uint32_t(kind >> 30) & 7; }
};
static_assert(sizeof(Line) == 0x20);

// Not loaded: asked for. Loaded, not made: made.
struct Ask {
    uintptr_t object;
    uint32_t name;
    float hunger;
    uint8_t main, more[7];
};
struct Make {
    uintptr_t object;
    float hunger;
    uint32_t more;
};
static_assert(sizeof(Ask) == 0x18 && sizeof(Make) == 0x10);

// So many of `wanted` as list has room for, and where.
uint32_t reserve(uintptr_t most_at, uintptr_t now_at, uint32_t wanted, uint32_t& first) {
    std::atomic_ref used(*title<uint32_t*>(now_at));
    const uint32_t most = own<uint32_t>(most_at);
    uint32_t now = used.load(std::memory_order_relaxed), room;
    do {
        room = std::min(most - now, wanted);
        if (room == 0) return 0;
    } while (!used.compare_exchange_weak(now, now + room));
    first = now;
    return room;
}

// Heap of one clan: number of thing in it, one split of numbers for whole walk.
struct ClanHeap {
    uintptr_t first = 0;
    uint64_t over = 0;
    uint32_t size = 0;
    uint32_t* marks = nullptr;
    __forceinline void look(uint32_t clan) {
        const uintptr_t heap = own<uintptr_t>(HEAPS + clan * 8);
        first = at<uintptr_t>(heap);
        size = at<uint32_t>(heap + 8);
        over = size > 1 ? ~0ull / size + 1 : 0;
        marks = own<uint32_t*>(MARKS + clan * 16);
    }
    __forceinline uint32_t number(uintptr_t thing) const {
        const uint64_t n = thing - first;
        // (Exact for every n of 32 pebbles.)
        return over && !(n >> 32) ? uint32_t(__umulh(n, over)) : uint32_t(n / size);
    }
};

// Marks of one stone, four pebbles a thing, till marks of other stone come.
struct Marks {
    uint32_t* stone = nullptr;
    uint32_t pebbles = 0;
    __forceinline void add(uint32_t* marks, uint32_t number, uint32_t four) {
        uint32_t* const to = marks + (number >> 3);
        if (to != stone) {
            drop();
            stone = to;
        }
        pebbles |= four << (number & 7) * 4;
    }
    __forceinline void drop() {
        if (!pebbles) return;
        std::atomic_ref to(*stone);
        if ((to.load(std::memory_order_relaxed) & pebbles) != pebbles) to.fetch_or(pebbles);
        pebbles = 0;
    }
};

// Who looks, as big beast keeps it for hunger.
struct Viewer {
    uint32_t flags, place, room;
    alignas(16) __m128 eye, toward;
    float lens;
    bool tale, sought, watched;

    Viewer()
        : flags(own<uint32_t>(VIEWER + 4)), place(own<uint32_t>(VIEWER + 8)), room(own<uint32_t>(VIEWER + 0xC)),
          eye(own<__m128>(VIEWER + 0x10)), toward(own<__m128>(VIEWER + 0x20)), lens(own<float>(VIEWER + 0x30)),
          tale(own<uint64_t>(TALE) != 0), sought(own<uint8_t>(SOUGHT) == 1), watched(own<uint8_t>(WATCHED) & 1) {}

    __declspec(noinline) float ask(const Line& line, uintptr_t thing, bool main, uint32_t how, uint8_t* skip) const {
        using Hunger = float (*)(const Line*, uintptr_t, const uint64_t*, uint8_t, uint32_t, uint32_t, const __m128*,
                                 const __m128*, float, uint32_t, uint8_t, uint8_t*);
        const __m128 e = eye, t = toward;
        return title<Hunger>(HUNGER)(&line, thing, &line.eyes, main, place, room, &e, &t, lens, how, 0, skip);
    }
    __forceinline float hunger(const Line& line, uintptr_t thing, bool main, uint32_t how, uint8_t* skip) const {
        if (tale || (line.kind & PLACED)) return ask(line, thing, main, how, skip);
        const float close = 1.0f / (line.distance + 1e-6f), closest = 0.95f > close ? close : 0.95f;
        if (main) {
            if (how & 1) return ask(line, thing, main, how, skip);
            if (how & 2) return closest + 7.0f;
            using Ahead = bool (*)(uintptr_t, const __m128*, const __m128*, float);
            const __m128 e = eye, t = toward;
            return closest + (title<Ahead>(AHEAD_OF)(thing, &e, &t, lens) ? 7.0f : 6.0f);
        }
        if (sought || (watched && line.step() == 5)) return ask(line, thing, main, how, skip);
        if ((line.kind & SETTLED) == SETTLED) {
            const uint32_t state = at<uint8_t>(thing + 0x96) & 15;
            if (state != 0 && state != 5) return closest + 5.0f;
        }
        return closest + 1.0f;
    }
};

// Part of thing `name` in big beast's heaps, or none.
uintptr_t part(uint32_t name) {
    const uintptr_t parts = g_base + PARTS + uintptr_t(name >> 17 & 31) * PART_SIZE;
    const uint32_t wide = at<uint32_t>(parts + 0x14), kind = at<uint8_t>(parts + 0x4A);
    if (wide == 0 || kind == 0xFF) return 0;
    const uint32_t row = wide * (name & 0x1FFFF) + kind, number = at<uint16_t>(at<uintptr_t>(parts + 0x20) + uintptr_t(row) * 2);
    if (number == 0xFFFF) return 0;
    const uintptr_t list = at<uintptr_t>(parts + 0x30) + uintptr_t(kind) * 16;
    return uintptr_t(number) * at<uint64_t>(list + 8) + at<uintptr_t>(list);
}

// Box around thing.
void box(uintptr_t thing, __m128 (&out)[2]) {
    using Trick = void (*)(uintptr_t, __m128*);
    const uintptr_t tricks = at<uintptr_t>(thing), whole = at<uintptr_t>(tricks + 0x238), raw = at<uintptr_t>(tricks + 0x230);
    if (whole != g_base + BOX) return reinterpret_cast<Trick>(whole)(thing, out);
    uintptr_t from_ = 0;
    if (raw == g_base + BOX_OF_PART) {
        if (const uintptr_t p = part(at<uint32_t>(thing + 0x9C))) from_ = p + 0x20;
    } else if (raw != g_base + BOX_OF_MODEL) {
        reinterpret_cast<Trick>(raw)(thing, out);
        from_ = reinterpret_cast<uintptr_t>(out);
    }
    if (!from_) from_ = at<uintptr_t>(thing + 0x20) + 0x30;
    const __m128 least = at<__m128>(from_), most = at<__m128>(from_ + 0x10), half = _mm_set1_ps(0.5f);
    const __m128 middle = mul(add(most, least), half), size = mul(sub(most, least), half);
    const __m128 x = at<__m128>(thing + 0x40), y = at<__m128>(thing + 0x50), z = at<__m128>(thing + 0x60);
    // Where it stands counts from its field's corner; fields 32 wide, their numbers in last paw.
    const __m128 stands = at<__m128>(thing + 0x70);
    __m128i field = _mm_castps_si128(stands);
    field = _mm_srai_epi32(_mm_unpackhi_epi16(field, field), 16);
    __m128 fields = _mm_cvtepi32_ps(field);
    fields = _mm_shuffle_ps(fields, fields, _MM_SHUFFLE(3, 2, 3, 2));
    __m128 spot = plus(fields, _mm_setr_ps(32.0f, 32.0f, 0.0f, 0.0f), stands);
    spot = plus(spread<0>(middle), x, spot);
    spot = plus(y, spread<1>(middle), spot);
    spot = plus(z, spread<2>(middle), spot);
    const __m128 no_sign = _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF));
    __m128 wide = mul(spread<0>(size), both(x, no_sign));
    wide = plus(spread<1>(size), both(y, no_sign), wide);
    wide = plus(spread<2>(size), both(z, no_sign), wide);
    out[0] = sub(spot, wide);
    out[1] = add(spot, wide);
}

// Eyes that see only what is far off: what is near leaves them.
struct FarOff {
    uint64_t eyes, loaders, main;
    __m128 eye[2];  // Last paw: how far.
    float reach;

    FarOff() : eyes(own<uint64_t>(FAR_OFF)), loaders(own<uint64_t>(LOADER_EYES)), main(own<uint64_t>(MAIN_B)), reach(own<float>(REACH)) {
        const __m128 e = at<__m128>(g_base + CAMERAS + 0xF0 + uintptr_t(int64_t(own<int32_t>(CAMERA)) * int64_t(CAMERA_SIZE)));
        const uintptr_t options = title<uintptr_t (*)()>(OPTIONS)();
        eye[0] = _mm_insert_ps(e, _mm_set_ss(at<float>(options + 0xE4)), 0x30);
        eye[1] = _mm_insert_ps(e, _mm_set_ss(at<float>(options + 0x11C)), 0x30);
    }
    bool leaves(const Line& line, uintptr_t thing) const {
        const uint32_t clan = line.clan();
        if (clan == 3 &&
            title<bool (*)(uintptr_t, bool, float)>(OUT_OF_REACH)(thing, (line.eyes >> 8 & main) != 0, reach))
            return true;
        if (line.step() != 4 || clan == 4 || (clan == 12 && (at<uint8_t>(thing + 0x95) & 0x20)) ||
            (at<uint8_t>(thing + 0xB3) & 2))
            return false;
        __m128 b[2];
        box(thing, b);
        const __m128 e = eye[at<uint8_t>(thing + 0x94) & 1], half = _mm_set1_ps(0.5f), none = _mm_setzero_ps();
        const __m128 no_sign = _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF));
        __m128 off = both(no_sign, from(add(b[1], b[0]), half, e));
        off = high(none, plus(half, sub(b[0], b[1]), off));
        off = _mm_blend_ps(mul(off, off), none, 8);
        off = _mm_hadd_ps(off, off);
        off = _mm_hadd_ps(off, off);
        return _mm_comigt_ss(off, spread<3>(mul(e, e))) || _mm_ucomineq_ss(off, off);
    }
    __forceinline void look(Line& line, uintptr_t thing) const {
        if (!(line.eyes >> 8 & eyes) || !leaves(line, thing)) return;
        line.eyes &= ~(eyes << 8);
        if (!(line.eyes >> 8 & ~loaders)) line.kind |= LOADS;
    }
};

struct Eyes {
    uint64_t main = own<uint64_t>(MAIN_A) | own<uint64_t>(MAIN_B), lit = own<uint64_t>(LIT_A) | own<uint64_t>(LIT_B);
    FarOff far_off;
    uint64_t rest = far_off.eyes | own<uint64_t>(SUNS);
    uint64_t loader = 1ull << (own<uint8_t>(LOADER_A) & 63) | 1ull << (own<uint8_t>(LOADER_B) & 63);
};

// Keeps thing that shows, or lies near.
__declspec(noinline) void hold(const Line& line, uintptr_t thing, bool shows) {
    if (!shows) {
        __m128 eye;
        title<void (*)(__m128*)>(EYE)(&eye);
        if (!title<bool (*)(const __m128*, uintptr_t, uint32_t)>(NEAR_EYE)(&eye, line.object, line.flags)) return;
    }
    if (thing) title<void (*)(uint32_t, uintptr_t)>(HOLD)(line.clan(), thing);
}

// Up to BITE lines, and what they ask for at tail.
void bite(Line* lines, size_t many, const Eyes& eyes, const Viewer& viewer, ClanHeap (&heaps)[16]) {
    Ask asks[BITE];
    Make makes[BITE];
    uint32_t asked = 0, made = 0;
    Marks marks;
    for (size_t i = 0; i < many; ++i) {
        if (i + SNIFF < many)
            if (const uintptr_t next = lines[i + SNIFF].thing())
                for (const uintptr_t where : {0x20, 0x90, 0xC8})
                    _mm_prefetch(reinterpret_cast<const char*>(next + where), _MM_HINT_T0);
        Line& line = lines[i];
        const uintptr_t thing = line.thing();
        eyes.far_off.look(line, thing);
        const uint64_t shown = line.eyes >> 8;
        const bool main = (shown & eyes.main) != 0, lit = (shown & eyes.lit) != 0;
        if (thing && (line.kind & LOADS)) {
            // (Written only where it says other: stone stays with whoever holds it.)
            const uint8_t faded = uint8_t(line.eyes), state = at<uint8_t>(thing + 0x94);
            if (at<uint8_t>(thing + 0x90) != faded) put(thing + 0x90, faded);
            if (state & 0x40) put(thing + 0x94, uint8_t(state & 0xBF));
        }
        if (main && (line.kind & STOOD_FOR)) {
            if (thing)
                if (const uintptr_t other = title<uintptr_t (*)(uint32_t)>(STANDS_FOR)(at<uint32_t>(thing + 0x9C)))
                    put(other + 0x2C, uint8_t(at<uint8_t>(other + 0x2C) | 4));
            line.flags &= ~LIVES;
            continue;
        }
        const uint32_t clan = line.clan();
        if (thing) {
            ClanHeap& heap = heaps[clan];
            if (!heap.first) heap.look(clan);
            marks.add(heap.marks, heap.number(thing), 8u | uint32_t(main) | uint32_t(lit) << 1 | uint32_t((shown & eyes.rest) != 0) << 2);
        }
        if (line.kind & HELD) hold(line, thing, main || lit);
        if (!thing || !(STREAMED >> clan & 1)) continue;
        if (at<uint64_t>(thing + 0x28)) {  // There already: only how hungry.
            if (WEIGHED >> clan & 1) put(thing + 0xC8, viewer.hunger(line, thing, main, viewer.flags, nullptr));
            continue;
        }
        const uintptr_t model = at<uintptr_t>(thing + 0x20);
        if (!model || (clan == 2 && (at<uint32_t>(thing + 0xB4) & 0x3E) != 0x18)) continue;
        const uint8_t state = at<uint8_t>(model + 0x84);
        const bool ready = state & 8;
        if (!ready && (state & 0x40)) continue;
        uint8_t skip = 0;
        const uint32_t how = !ready && (line.kind & URGENT) ? viewer.flags | 2 : viewer.flags;
        float hunger = viewer.hunger(line, thing, main, how, &skip);
        hunger = hunger > 0.0f ? hunger : 0.0f;
        if (own<float>(LEAST + (at<uint8_t>(thing + 0x96) & 15) * 4) > hunger || skip) continue;
        if (ready) {
            makes[made++] = {thing, hunger, 0};
            continue;
        }
        const uint32_t owner = at<uint8_t>(thing + 0x30);
        const uintptr_t heap = own<uintptr_t>(HEAPS + owner * 8);
        const uint32_t number = uint32_t((thing - at<uintptr_t>(heap)) / at<uint32_t>(heap + 8)) & 0x1FFFF;
        const uint32_t turn = at<uint32_t>(at<uintptr_t>(heap + 0x28) + uintptr_t(number) * 4) << 5;
        asks[asked++] = {thing, (owner & 31) << 17 | number | (turn & 0xFFC00000), hunger,
                         uint8_t((shown & eyes.loader) != 0), {}};
    }
    marks.drop();
    uint32_t first = 0;
    if (asked)
        if (const uint32_t room = reserve(ASKS_MOST, ASKS, asked, first))
            memcpy(own<Ask*>(ASKED) + first, asks, size_t(room) * sizeof(Ask));
    if (made)
        if (const uint32_t room = reserve(MAKES_MOST, MAKES, made, first))
            memcpy(title<Make*>(MADE) + first, makes, size_t(room) * sizeof(Make));
}

// ---- grids ----

constexpr uintptr_t GRID_BOUNDS = 0x4efde00, GRID_TOUCHED = 0x4e9a620;
// Grid: 16 words of pebbles, then where it begins, how wide field is, how many across and down, how many pebbles a row.
constexpr size_t BEGINS = 0x80, FIELD = 0x90, ACROSS = 0xA0, DOWN = 0xA1, ROW = 0xA2, TOP = 0xA8;
// View's shape: edges left and right, spans across and down.
constexpr size_t LEFTS = 0x10, LEFTS_MANY = 0x90, RIGHTS = 0xA0, RIGHTS_MANY = 0x120, EDGE = 0x20;
constexpr size_t ACROSS_LOW = 0x130, ACROSS_HIGH = 0x190, DOWN_LOW = 0x1F0, DOWN_HIGH = 0x250, SPANS_MANY = 0x50;

// Fields that have any: left, top, one past right, one past bottom.
struct Fields {
    uint32_t left, top, right, bottom;
};
enum class Found { None, Some, Unsure };

Found fields_of(uintptr_t grid, Fields& f) {
    const __m256i none = _mm256_setzero_si256();
    __m256i words[4], any = none;
    uint32_t used = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        words[i] = at<__m256i>(grid + i * 32);
        any = _mm256_or_si256(any, words[i]);
        used |= (uint32_t(_mm256_movemask_pd(_mm256_castsi256_pd(_mm256_cmpeq_epi64(words[i], none)))) ^ 15u) << i * 4;
    }
    if (!used) return Found::None;
    __m128i half = _mm_or_si128(_mm256_castsi256_si128(any), _mm256_extracti128_si256(any, 1));
    uint64_t row = uint64_t(_mm_cvtsi128_si64(_mm_or_si128(half, _mm_unpackhi_epi64(half, half))));
    const uint32_t wide = at<uint8_t>(grid + ROW);
    if (wide != 16 && wide != 32 && wide != 64) return Found::Unsure;
    if (wide <= 32) row = uint32_t(row | row >> 32);
    if (wide == 16) row = uint16_t(row | row >> 16);
    const uint32_t shift = uint32_t(std::countr_zero(wide)), rows = 64u >> shift;
    const uint32_t first = uint32_t(std::countr_zero(used)), last = 31u - uint32_t(std::countl_zero(used));
    f.left = uint32_t(std::countr_zero(row));
    f.right = 64u - uint32_t(std::countl_zero(row));
    f.top = first * rows + (uint32_t(std::countr_zero(at<uint64_t>(grid + first * 8))) >> shift);
    f.bottom = (last + 1) * rows - (uint32_t(std::countl_zero(at<uint64_t>(grid + last * 8))) >> shift);
    return f.right <= at<uint8_t>(grid + ACROSS) && f.bottom <= at<uint8_t>(grid + DOWN) ? Found::Some : Found::Unsure;
}

// How far down (`most` no) or up (yes) four spans of view reach, between ground and top of grid.
float reaches(uintptr_t grid, uintptr_t spans, bool most) {
    const __m128 begin = at<__m128>(spans), first = at<__m128>(spans + 0x10), last = at<__m128>(spans + 0x20),
                 slope = at<__m128>(spans + 0x30);
    const __m128 ground = _mm_set1_ps(at<float>(grid + BEGINS + 8)), top = _mm_set1_ps(at<float>(grid + TOP));
    const __m128 there = both(both(_mm_cmple_ps(ground, last), _mm_cmple_ps(first, top)), at<__m128>(spans + 0x40));
    const auto spot = [&](__m128 z) { return plus(slope, sub(low(high(z, ground), top), first), begin); };
    const __m128 a = spot(first), b = spot(last);
    constexpr float NEVER = std::numeric_limits<float>::infinity();
    if (most) {
        __m128 m = _mm_blendv_ps(_mm_set1_ps(-NEVER), high(a, b), there);
        m = high(m, _mm_movehl_ps(m, m));
        return _mm_cvtss_f32(_mm_max_ss(m, _mm_movehdup_ps(m)));
    }
    __m128 m = _mm_blendv_ps(_mm_set1_ps(NEVER), low(a, b), there);
    m = low(m, _mm_movehl_ps(m, m));
    return _mm_cvtss_f32(_mm_min_ss(m, _mm_movehdup_ps(m)));
}

// Whether those fields, and one more on each side, lie wholly in view.
bool wholly(uintptr_t grid, uintptr_t view, const Fields& f) {
    const float field = at<float>(grid + FIELD), x = at<float>(grid + BEGINS), y = at<float>(grid + BEGINS + 4);
    const float left = std::fma(float(f.left) - 1.0f, field, x), right = std::fma(float(f.right) + 1.0f, field, x);
    const float top = std::fma(float(f.top) - 1.0f, field, y), bottom = std::fma(float(f.bottom) + 1.0f, field, y);
    if (!(at<float>(view + 4) <= top && at<float>(view + 0xC) >= bottom)) return false;
    const auto many = [&](size_t a, size_t b) { return at<int32_t>(view + a + SPANS_MANY) + at<int32_t>(view + b + SPANS_MANY); };
    if (many(ACROSS_LOW, ACROSS_HIGH) > 0 && many(DOWN_LOW, DOWN_HIGH) > 0) {
        if (!(reaches(grid, view + ACROSS_LOW, false) <= left && reaches(grid, view + ACROSS_HIGH, true) >= right &&
              reaches(grid, view + DOWN_LOW, false) <= top && reaches(grid, view + DOWN_HIGH, true) >= bottom))
            return false;
    }
    // Straight edges: where they cross top and bottom.
    const auto edges = [&](size_t head, size_t many_at, auto fits) {
        const uint32_t n = at<uint32_t>(view + many_at);
        for (uint32_t i = 0; i < n; ++i) {
            const uintptr_t e = view + head + i * EDGE;
            const float start = at<float>(e), from_ = at<float>(e + 4), slope = at<float>(e + 0x10);
            if (!fits(std::fma(slope, top - from_, start)) || !fits(std::fma(slope, bottom - from_, start))) return false;
        }
        return true;
    };
    return edges(LEFTS, LEFTS_MANY, [&](float at_) { return at_ <= left; }) &&
           edges(RIGHTS, RIGHTS_MANY, [&](float at_) { return at_ >= right; });
}

// Whether ball holds grid's farthest corner and grid has any.
bool holds(uintptr_t grid, __m128 ball) {
    const float field = at<float>(grid + FIELD), across = float(at<uint8_t>(grid + ACROSS)), down = float(at<uint8_t>(grid + DOWN));
    const float reach = _mm_cvtss_f32(spread<3>(ball));
    if (!(reach > 0.0f) || 2.0f * reach < across * field) return false;
    const __m128 begin = at<__m128>(grid + BEGINS);
    const __m128 end = _mm_insert_ps(add(begin, _mm_setr_ps(across * field, down * field, 0, 0)), _mm_load_ss(reinterpret_cast<const float*>(grid + TOP)), 0x20);
    const __m128 no_sign = _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF));
    __m128 off = high(both(sub(begin, ball), no_sign), both(sub(end, ball), no_sign));
    off = add(off, _mm_setr_ps(2.0f * field, 2.0f * field, 0, 0));  // (Two fields more, for what rounds.)
    if (!(_mm_cvtss_f32(_mm_dp_ps(off, off, 0x71)) <= reach * reach * 0.99f)) return false;
    const uint32_t wide = at<uint8_t>(grid + ROW);
    if (wide != 16 && wide != 32 && wide != 64) return false;
    for (uint32_t i = 0; i < 16; ++i)
        if (const uint64_t word = at<uint64_t>(grid + i * 8)) {
            const uint32_t pebble = i * 64 + uint32_t(std::countr_zero(word));
            return float(pebble & (wide - 1)) < across && float(pebble / wide) < down;
        }
    return false;
}

}  // Namespace

void begin(uintptr_t base) { g_base = base; }

void lines(void* first, uint32_t count) {
    if (!count) return;
    const Eyes eyes;
    const Viewer viewer;
    ClanHeap heaps[16];
    for (auto* l = static_cast<Line*>(first); count;) {
        const uint32_t many = count < BITE ? count : uint32_t(BITE);
        bite(l, many, eyes, viewer, heaps);
        l += many;
        count -= many;
    }
}

void grid_bounds(uintptr_t grid, __m128* out, uintptr_t view) {
    Fields f;
    const Found found = fields_of(grid, f);
    if (found == Found::None) {
        out[0] = _mm_set1_ps(FLT_MAX);
        out[1] = _mm_set1_ps(-FLT_MAX);
        return;
    }
    if (found == Found::Unsure || !wholly(grid, view, f))
        return title<void (*)(uintptr_t, __m128*, uintptr_t)>(GRID_BOUNDS)(grid, out, view);
    const __m128 field = at<__m128>(grid + FIELD), begin_ = at<__m128>(grid + BEGINS);
    out[0] = plus(_mm_setr_ps(float(f.left), float(f.top), 0.0f, float(f.left)), field, begin_);
    out[1] = plus(_mm_setr_ps(float(f.right), float(f.bottom), 1.0f, float(f.right)), field, begin_);
}

bool grid_touched(uintptr_t grid, const __m128* ball) {
    return holds(grid, *ball) || title<bool (*)(uintptr_t, const __m128*)>(GRID_TOUCHED)(grid, ball);
}

}  // Namespace vicious::app::titlesums::seen
