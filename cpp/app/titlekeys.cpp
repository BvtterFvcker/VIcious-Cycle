// What bends with sun: bone tracks packed tight, asked at one breath between two of their notches. And stones that
// hold one spot; and hunters that wait on hunters, one crossed off each when his hunt over.
//
// Track's notches lie in heaps of 64. Heap says its first, then for each eight notches how many pebbles wide, for each
// of eight, change of step is. So notch is heap of heaps. Big beast stacks every step of eight, each eight, and heaps
// those. Nobody asks for steps. How often one change lies in last heap is known before looking: so changes heaped raw
// here, weighed one time, at tail.
#include "app/titlesums.h"

#include <atomic>
#include <bit>
#include <cstring>
#include <format>

#include "app/lanes.h"
#include "hle/common.h"

namespace vicious::app::titlesums {

namespace keys {
namespace {

// Pebbles before what heaps have.
constexpr uint32_t HEAD = 0x80;

struct Track {
    uint32_t words;             // From here to next track.
    uint8_t begin_bits;         // Wide: where heap's notches begin.
    uint8_t first_bits;         // Wide: heap's first.
    uint16_t rows;              // Rows of eight words at its tail: notches.
    float scale, low;
};
static_assert(sizeof(Track) == 0x10);

// Two words from word of pebble `at` on, with that pebble lowest.
__forceinline uint32_t pebbles(const uint32_t* words, uint32_t at) {
    uint64_t two;
    memcpy(&two, words + (at >> 5), 8);
    return uint32_t(two >> (at & 31));
}
__forceinline uint32_t pebbles(const uint32_t* words, uint32_t at, uint32_t wide) {
    return _bzhi_u32(pebbles(words, at), wide);
}

__forceinline int32_t heap(__m256i v) {
    __m128i four = _mm_add_epi32(_mm256_castsi256_si128(v), _mm256_extracti128_si256(v, 1));
    four = _mm_add_epi32(four, _mm_unpackhi_epi64(four, four));
    return _mm_cvtsi128_si32(_mm_add_epi32(four, _mm_shuffle_epi32(four, 1)));
}

}  // Namespace

void at_time(int32_t count, const uint32_t* track, const uint16_t* names, uint32_t key, float part, float* out,
             const uint16_t* places, int32_t keys, int32_t leave_out) {
    if (count == 0) return;
    const __m256i zero = _mm256_setzero_si256(), one = _mm256_set1_epi32(1), ones = _mm256_set1_epi32(-1);
    const __m256i paws = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);
    const uint32_t heap_no = key >> 6, eights = (key & 63) >> 3, heaps = (uint32_t(keys) + 63) >> 6;
    const int32_t within = int32_t(key & 7);
    // How often each change of last eight lies in notch asked for, and each of eights before it.
    const __m256i often_last = _mm256_max_epi32(_mm256_sub_epi32(_mm256_set1_epi32(within), paws), zero);
    const __m256i often = _mm256_sub_epi32(_mm256_set1_epi32(8 + within), paws);
    const __m256i in_step = _mm256_cmpgt_epi32(_mm256_set1_epi32(within + 1), paws);
    const uint32_t left_out = uint32_t(leave_out) - 16;
    const uint16_t* const names_end = names + uint32_t(count);
    do {
        Track t;
        memcpy(&t, track, sizeof t);
        const uint32_t name = *names, place = places[name >> 2];
        if (place != left_out) {
            const uint32_t begin_at = HEAD + t.begin_bits * heap_no;
            const uint32_t begin = pebbles(track, begin_at, t.begin_bits);
            const uint32_t end = pebbles(track, begin_at + t.begin_bits, t.begin_bits);
            uint32_t value = pebbles(track, HEAD + t.begin_bits * heaps + t.first_bits * heap_no, t.first_bits);
            uint32_t step = 0;
            if (end != begin || heap_no == heaps - 1) {
                const uint32_t* const rows = track + t.words - size_t(t.rows) * 8;
                uint32_t at = begin, wide_at = HEAD + (t.begin_bits + t.first_bits) * heaps + heap_no * 8 + begin;
                // Changes of eights gone by, and what that heap was before each eight, heaped.
                __m256i all = zero, before = zero, change;
                for (uint32_t left = eights;; --left) {
                    // As many hollows as change is wide, then one pebble.
                    const uint32_t wide = _tzcnt_u32(pebbles(track, wide_at));
                    wide_at += wide + 1;
                    const uint32_t shift = at & 31;
                    const auto* const row = reinterpret_cast<const __m256i*>(rows + (at >> 5) * 8);
                    at += wide;
                    __m256i packed = _mm256_or_si256(
                        _mm256_srl_epi32(_mm256_loadu_si256(row), _mm_cvtsi32_si128(int(shift))),
                        _mm256_sll_epi32(_mm256_loadu_si256(row + 1), _mm_cvtsi32_si128(int(32 - shift))));
                    packed = _mm256_and_si256(packed, _mm256_srl_epi32(ones, _mm_cvtsi32_si128(int(32 - wide))));
                    // (Lowest pebble: below ground.)
                    change = _mm256_xor_si256(_mm256_srli_epi32(packed, 1),
                                              _mm256_sub_epi32(zero, _mm256_and_si256(packed, one)));
                    if (left == 0) break;
                    before = _mm256_add_epi32(before, all);
                    all = _mm256_add_epi32(all, change);
                }
                const __m256i weighed = _mm256_add_epi32(
                    _mm256_add_epi32(_mm256_slli_epi32(before, 3), _mm256_mullo_epi32(all, often)),
                    _mm256_mullo_epi32(change, often_last));
                value += uint32_t(heap(weighed));
                step = uint32_t(heap(_mm256_add_epi32(all, _mm256_and_si256(change, in_step))));
            }
            const __m128 here = _mm_cvtsi32_ss(_mm_setzero_ps(), int32_t(value));
            const __m128 next = _mm_cvtsi32_ss(_mm_setzero_ps(), int32_t(value + step));
            const __m128 between = _mm_fmadd_ss(_mm_sub_ss(next, here), _mm_set_ss(part), here);
            _mm_store_ss(out + place + (name & 3), _mm_fmadd_ss(between, _mm_set_ss(t.scale), _mm_set_ss(t.low)));
        }
        track += t.words;
    } while (++names != names_end);
}

}  // Namespace keys

namespace balls {
namespace {

// For each eight pebbles, paws of those that lie there, in order.
struct Packed {
    alignas(32) uint32_t paws[256][8];
};
constexpr Packed PACKED = [] {
    Packed p{};
    for (uint32_t bits = 0; bits < 256; ++bits) {
        uint32_t n = 0;
        for (uint32_t paw = 0; paw < 8; ++paw)
            if (bits >> paw & 1) p.paws[bits][n++] = paw;
    }
    return p;
}();

}  // Namespace

// (What lies behind last one that holds is nobody's; big beast packs even where none holds, here those skipped.)
uint32_t holding(uint32_t* numbers, float* far_off, uint32_t have, const Balls* balls, uint32_t first, uint32_t end,
                 const float* place) {
    if (first >= end) return have;
    const Balls b = *balls;
    const __m256 x = _mm256_broadcast_ss(place), y = _mm256_broadcast_ss(place + 1), z = _mm256_broadcast_ss(place + 2);
    const __m256i count = _mm256_set1_epi32(b.count), eight = _mm256_set1_epi32(8);
    __m256i names = _mm256_or_si256(_mm256_set1_epi32(int32_t(first * 8)), _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7));
    for (size_t at = size_t(first) * 8, last = size_t(end) * 8; at < last; at += 8) {
        const __m256 dx = lanes::sub(_mm256_loadu_ps(b.x + at), x), dy = lanes::sub(_mm256_loadu_ps(b.y + at), y),
                     dz = lanes::sub(_mm256_loadu_ps(b.z + at), z);
        const __m256 off = lanes::plus(dz, dz, lanes::plus(dy, dy, lanes::mul(dx, dx)));
        const __m256 in = lanes::both(_mm256_cmp_ps(off, _mm256_loadu_ps(b.size + at), _CMP_LE_OS),
                                      _mm256_castsi256_ps(_mm256_cmpgt_epi32(count, names)));
        if (const uint32_t which = uint32_t(_mm256_movemask_ps(in))) {
            const __m256i order = _mm256_load_si256(reinterpret_cast<const __m256i*>(PACKED.paws[which]));
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(numbers + have), _mm256_permutevar8x32_epi32(names, order));
            _mm256_storeu_ps(far_off + have, _mm256_permutevar8x32_ps(off, order));
            have += uint32_t(std::popcount(which));
        }
        names = _mm256_add_epi32(names, eight);
    }
    return have;
}

}  // Namespace balls

namespace waits {
namespace {

// 4,352 hunts at most. Row of pebbles for each: which others wait on it. On how many one still waits is number of
// seven pebbles, each pebble in row of its own: one bite takes one off (or lays one on) as many hunts as paw is wide.
// What is borrowed or carried goes from row to row. Eighth row: who still waits at all, seven heaped together.
constexpr size_t ROW = 0x220, ROWS = 7, NUMBERS = 0x310, CHANGED = 0x1850, WAITING = 0x1AA0, WEBS = 64;
constexpr uint32_t LOOK_EVERY = 1024;

struct alignas(64) Seen {
    std::atomic<uint64_t> key{0};
    std::atomic<uint32_t> turn{0};
};
Seen seen_webs[WEBS];
std::atomic<bool> whole{false};

bool in_step(const uint8_t* numbers) {
    for (size_t at = 0; at < ROW; at += 32) {
        __m256i any = _mm256_setzero_si256();
        for (size_t bit = 0; bit < ROWS; ++bit)
            any = _mm256_or_si256(any, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(numbers + bit * ROW + at)));
        const __m256i held = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(numbers + ROWS * ROW + at));
        if (uint32_t(_mm256_movemask_epi8(_mm256_cmpeq_epi8(any, held))) != ~0u) return false;
    }
    return true;
}

// If so only bites where hunt's row has pebbles are scratched, for rest stays as it lies. Not head time web is met (nor
// when its rows were dug anew), and never more once eighth row was found out of step with seven.
bool only_used(const uint8_t* hunts) {
    if (whole.load(std::memory_order_relaxed)) return false;
    uint64_t rows;
    memcpy(&rows, hunts + WAITING, 8);
    const uint64_t key = ((uint64_t(uintptr_t(hunts)) ^ std::rotl(rows, 32)) * 0x9E37'79B9'7F4A'7C15) | 1;
    Seen& seen = seen_webs[key >> 58];
    if (seen.key.load(std::memory_order_relaxed) != key) {
        seen.key.store(key, std::memory_order_relaxed);
        return false;
    }
    const uint32_t turn = seen.turn.load(std::memory_order_relaxed);
    seen.turn.store(turn + 1, std::memory_order_relaxed);
    if (turn % LOOK_EVERY || in_step(hunts + NUMBERS)) return true;
    if (!whole.exchange(true))
        hle::log(hle::Level::Warn, "app_titlesums", "short sums: the counts of waiting jobs are not what starts and ends made them: every block is written from now on");
    return false;
}

template <bool Lay, bool Used>
__forceinline void turn(uint8_t* hunts, size_t hunt) {
    const uint8_t* row;
    memcpy(&row, hunts + WAITING, 8);
    row += hunt * ROW;
    uint8_t* const numbers = hunts + NUMBERS;
    for (size_t at = 0; at < ROW; at += 32) {
        __m256i goes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(row + at)), any = _mm256_setzero_si256();
        if constexpr (Used)
            if (_mm256_testz_si256(goes, goes)) continue;
        for (size_t bit = 0; bit < ROWS; ++bit) {
            auto* const to = reinterpret_cast<__m256i*>(numbers + bit * ROW + at);
            const __m256i had = _mm256_loadu_si256(to), has = _mm256_xor_si256(had, goes);
            goes = Lay ? _mm256_and_si256(had, goes) : _mm256_andnot_si256(had, goes);
            any = _mm256_or_si256(any, has);
            _mm256_storeu_si256(to, has);
        }
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(numbers + ROWS * ROW + at), any);
    }
}

}  // Namespace

void done(uint8_t* hunts, int16_t hunt) {
    const size_t at = uint32_t(int32_t(hunt));
    if (only_used(hunts)) turn<false, true>(hunts, at);
    else turn<false, false>(hunts, at);
    hunts[CHANGED] = 1;
}

// (Big beast sets CHANGED himself, right behind loop.)
void begin(uint8_t* hunts, uint32_t hunt) {
    if (only_used(hunts)) turn<true, true>(hunts, hunt);
    else turn<true, false>(hunts, hunt);
}

void join(uint8_t* out, const uint8_t* held) {
    for (size_t at = 0; at < ROW; at += 32)
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(out + at),
                            _mm256_or_si256(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(held + at)),
                                            _mm256_loadu_si256(reinterpret_cast<const __m256i*>(out + ROW + at))));
}

}  // Namespace waits

namespace world {
namespace {

constexpr size_t TABLE = 0xf0010, ROOM = 0xf001c, NESTS = 0x08, USED = 0x10, FIRST = 0x20, LOOSE = 0x28, MANY = 0x30;
constexpr size_t NEXT = 0x20, THING = 0x28;

template <class T>
__forceinline T get(const void* at) {
    T v;
    memcpy(&v, at, sizeof v);
    return v;
}

// Where things of table lie, all in one row: no other ever gets in.
struct Row {
    uint8_t* first;
    uint64_t many;
    __forceinline bool holds(const uint8_t* e) const {
        const uint64_t off = uint64_t(e) - uint64_t(first);
        return off < many * THING && off % THING == 0;
    }
};

__declspec(noinline) void no_thing(const uint8_t* e) {
    static std::atomic<uint64_t> times{0};
    const uint64_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
    if (std::has_single_bit(n))
        hle::log(hle::Level::Warn, "app_titlesums", std::format("a chain of the world table goes on at {:#x}, where no entry can be: the table is made anew, all its entries free ({} times). The title's own code stops the game at title+0x55ae14c", uint64_t(uintptr_t(e)), n));
}

// Trail of one nest back to heap of loose ones; no, where it leads to no thing or is longer than all that is in table.
__forceinline bool give_back(uint8_t** nest, const Row& row, uint8_t*& loose, uint32_t& left) {
    for (uint8_t* e = *nest; e;) {
        if (!left || !row.holds(e)) {
            no_thing(e);
            return false;
        }
        uint8_t* const next = get<uint8_t*>(e + NEXT);
        memcpy(e, &loose, 8);
        loose = e;
        --left;
        e = next;
    }
    *nest = nullptr;
    return true;
}

// Trail is broken, and what lay behind break no one finds by walking. Emptied table has all things loose, so row is laid as
// it was at birth (title+0x554d5e0): each thing points at one behind it, last at empty paw.
__declspec(noinline) uint8_t* lay_anew(uint8_t** nest, size_t nests, const Row& row) {
    memset(nest, 0, nests * sizeof *nest);
    for (uint64_t i = 0; i < row.many; ++i) {
        uint8_t* const e = row.first + i * THING;
        uint8_t* const next = i + 1 < row.many ? e + THING : nullptr;
        memcpy(e, &next, 8);
    }
    return row.first;
}

}  // Namespace

void* give_all_back(uint8_t* owner) {
    uint8_t* const table = get<uint8_t*>(owner + TABLE);
    uint32_t left = get<uint32_t>(table + USED);
    const size_t nests = get<uint32_t>(table + NESTS);
    if (left && nests) {
        uint8_t** const nest = get<uint8_t**>(table);
        const Row row{get<uint8_t*>(table + FIRST), get<uint32_t>(table + MANY)};
        uint8_t* loose = get<uint8_t*>(table + LOOSE);
        bool whole = true;
        size_t at = 0;
        for (; whole && left && nests - at >= 16; at += 16) {
            uint32_t full = 0;
            for (size_t j = 0; j < 16; j += 4) {
                const __m256i four = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(nest + at + j));
                const __m256i hollow = _mm256_cmpeq_epi64(four, _mm256_setzero_si256());
                full |= (~uint32_t(_mm256_movemask_pd(_mm256_castsi256_pd(hollow))) & 15) << j;
            }
            for (; whole && full && left; full &= full - 1) whole = give_back(nest + at + std::countr_zero(full), row, loose, left);
        }
        for (; whole && left && at < nests; ++at)
            if (nest[at]) whole = give_back(nest + at, row, loose, left);
        if (!whole) loose = lay_anew(nest, nests, row);
        memcpy(table + LOOSE, &loose, 8);
    }
    const uint32_t none = 0, room = 0x3000;
    memcpy(table + USED, &none, 4);
    memcpy(owner + ROOM, &room, 4);
    return table;
}

}  // Namespace world

}  // Namespace vicious::app::titlesums
