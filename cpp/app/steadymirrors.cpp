// (Ice and wet ground show men and carts. Beast holds up a finger: who is smaller than so much of it is not worth a drawing
// in the ice, whole of him gone from one beat to next, though he still stands there for all eyes. Watcher breathes, his
// head sways, far cart grows and shrinks a little, over the finger, under the finger: ice shows it, shows it not. Now who
// was in the ice a few beats ago stays till he is smaller than 85 parts of 100 of the finger. To come in he must be as big
// as beast wants, so none is in the ice sooner or from farther than beast has it. Men and carts only; huts and trees are
// too many. Who is left out for any other reason stays out.)
#include "app/steadymirrors.h"

#include <intrin.h>

#include <array>
#include <atomic>
#include <cmath>
#include <format>
#include <iterator>
#include <optional>
#include <vector>

#include "app/place.h"

namespace vicious::app::steadymirrors {
namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_steadymirrors";

// Where finger is held up (dance, heap, how far each is, how many fours), who calls for it: eye to eye, and through holes
// of a hut. And where beast counts its beats.
constexpr uintptr_t TEST = 0x55a'b4f0, BEATS = 0x77a'e494;
struct Call {
    uintptr_t rva;
    uint8_t bytes[5];
};
constexpr Call CALLS[2] = {
    {0xa'8ae7, {0xe8, 0x04, 0x2a, 0x50, 0x05}},
    {0xa'8b7c, {0xe8, 0x6f, 0x29, 0x50, 0x05}},
};

// On floor of the caller: heap it was given (one held up is packed out of it) and its errand.
constexpr size_t FLOOR_GIVEN = 0x78, FLOOR_ERRAND = 0xa8;
// Of a dance: which tooth on the stick is its own, how big a finger for each clan.
constexpr size_t DANCE_TOOTH = 0x718, DANCE_FINGERS = 0x7a0;
// Of the packed heap, a row for each: clan, how wide, teeth of dances that leave him out, which of given heap he is.
constexpr size_t HEAP_CLANS = 0x28, HEAP_WIDE = 0x68, HEAP_OUT = 0xb0, HEAP_PLACES = 0xc0;
// Of the given heap: which of the pen each is, counted from first of the errand.
constexpr size_t HEAP_NUMBERS = 0xb8;
// Of an errand: pen, how many, which is first. Of a pen: how it is built, and where its beasts stand in either way.
constexpr size_t ERRAND_PEN = 0x1e0, ERRAND_MANY = 0x1e8, ERRAND_FIRST = 0x1ec;
constexpr size_t PEN_FORM = 0x28, PEN_ROW = 0x50, PEN_STALLS = 0x08, STALL = 0x50;

constexpr uint32_t CLAN_TOOTH = 12, CLANS = 0x7ff'f000;
constexpr uint32_t OURS[] = {1, 4};  // men, carts
constexpr float STAY = 0.85f;
constexpr uint64_t A_FEW_BEATS = 8;

struct Bytes {
    uintptr_t rva;
    std::vector<uint8_t> code;
};
// All of the above as beast reads it: other words anywhere, and all stays as beast has it.
const Bytes READ_SO[] = {
    {0x55ab4f0, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xec, 0x78, 0x01,
                 0x00, 0x00}},
    {0x55ab5bf, {0x8a, 0x80, 0x18, 0x07, 0x00, 0x00}},
    {0x55ab600, {0x48, 0x8b, 0x87, 0xb0, 0x00, 0x00, 0x00}},
    {0x55ab61f, {0x4c, 0x8b, 0x47, 0x28}},
    {0x55ab73b, {0xc5, 0x7a, 0x10, 0xa4, 0x8a, 0xa0, 0x07, 0x00, 0x00, 0x48, 0x8b, 0x4f, 0x68, 0x48, 0x8b, 0x97, 0xc0,
                 0x00, 0x00, 0x00, 0xc5, 0xfa, 0x10, 0x34, 0x81, 0x48, 0x8b, 0x44, 0x24, 0x48, 0x48, 0x8b, 0x4c, 0x24,
                 0x38, 0x8b, 0x04, 0x82, 0xc5, 0xfa, 0x10, 0x0c, 0x81}},
    {0x975f9, {0x49, 0x8b, 0x74, 0x24, 0x68}},
    {0x976b0, {0x49, 0x8b, 0xbc, 0x24, 0xc0, 0x00, 0x00, 0x00}},
    {0xa5dd8, {0x4d, 0x8b, 0x85, 0x90, 0x00, 0x00, 0x00}},
    {0x96fe9, {0x48, 0x89, 0x8c, 0x24, 0xa8, 0x00, 0x00, 0x00}},
    {0x96ff4, {0x4c, 0x89, 0x6c, 0x24, 0x78}},
    {0xa8ad1, {0x48, 0x8b, 0x8c, 0x24, 0x30, 0x13, 0x00, 0x00}},
    {0xa8b1f, {0x48, 0x8b, 0xbc, 0x24, 0x30, 0x13, 0x00, 0x00}},
    {0x4f2b9be, {0x44, 0x8b, 0x87, 0xe8, 0x01, 0x00, 0x00}},
    {0x4f2c0d5, {0x4c, 0x8b, 0x87, 0xe0, 0x01, 0x00, 0x00}},
    {0x4f2c834, {0xf6, 0x41, 0x28, 0x01}},
    {0x4f2c83a, {0x44, 0x8b, 0x87, 0xec, 0x01, 0x00, 0x00}},
    {0x4f2c849, {0x48, 0x83, 0xc1, 0x50}},
    {0x4f2e340, {0x89, 0xd0, 0x48, 0x8b, 0x04, 0xc1, 0xc3}},
    {0x4f2c885, {0x8b, 0x87, 0xec, 0x01, 0x00, 0x00}},
    {0x4f2c896, {0x48, 0x8d, 0x04, 0x80, 0x48, 0xc1, 0xe0, 0x04, 0x48, 0x03, 0x41, 0x08}},
    {0x4f2ea40, {0x89, 0xd0, 0x48, 0x8d, 0x04, 0x80, 0x48, 0xc1, 0xe0, 0x04, 0x48, 0x8b, 0x04, 0x01, 0xc3}},
    {0x4f2dcbd, {0x49, 0x8b, 0x86, 0xb8, 0x00, 0x00, 0x00}},
    {0x4f2e67a, {0x48, 0x8b, 0x83, 0xb8, 0x00, 0x00, 0x00}},
    {0x26786c9, {0xff, 0x05, 0xc5, 0x5d, 0x13, 0x05}},
    {0xb4a348, {0x66, 0xc7, 0x81, 0x9a, 0x00, 0x00, 0x00, 0x01, 0x00}},
    {0xf3df05, {0x66, 0xc7, 0x86, 0x9a, 0x00, 0x00, 0x00, 0x04, 0x00}},
    {0xa1eeb5, {0x80, 0x8e, 0x0d, 0x07, 0x00, 0x00, 0x10}},
    {0xa1ef43, {0xc5, 0xfa, 0x10, 0x57, 0x10, 0xc5, 0xea, 0x59, 0x15, 0xf0, 0x9f, 0x12, 0x0a}},
    {0xa1ef5d, {0xc5, 0xfa, 0x11, 0x96, 0xb0, 0x07, 0x00, 0x00}},
};

// (Who was in the ice, and in which beat last. Many hunters scratch here at once, each about his own men; two at one
// place, and one of them is forgotten for a beat: then beast's finger alone counts for him.)
constexpr size_t SETS = 1024, WAYS = 4;
constexpr uint32_t BEAT_BITS = 14;
constexpr uint64_t BEAT_MASK = (1u << BEAT_BITS) - 1;
std::array<std::atomic<uint64_t>, SETS * WAYS> g_seen{};
uintptr_t g_base = 0;
std::atomic<uint64_t> g_held{0};

// One of them, for one dance, from one caller.
uint64_t who(uint64_t thing, uint64_t call, uint32_t tooth) { return ((thing >> 4) << 7 | (call & 1) << 6 | (tooth & 63)) << BEAT_BITS; }
std::atomic<uint64_t>* ways(uint64_t one) {
    uint64_t m = one ^ one >> 33;
    m *= 0xff51'afd7'ed55'8ccdull;
    m ^= m >> 33;
    m *= 0xc4ce'b9fe'1a85'ec53ull;
    return &g_seen[size_t((m ^ m >> 33) % SETS) * WAYS];
}
uint64_t age(uint64_t scratch, uint64_t now) { return (now - scratch) & BEAT_MASK; }
constexpr auto RELAXED = std::memory_order_relaxed;

bool was_there(uint64_t one, uint64_t now) {
    const auto* w = ways(one);
    for (size_t k = 0; k < WAYS; ++k)
        if (const uint64_t s = w[k].load(RELAXED); (s & ~BEAT_MASK) == one && age(s, now) <= A_FEW_BEATS) return true;
    return false;
}
void forget(uint64_t one) {
    auto* w = ways(one);
    for (size_t k = 0; k < WAYS; ++k)
        if (uint64_t s = w[k].load(RELAXED); (s & ~BEAT_MASK) == one) w[k].compare_exchange_strong(s, 0, RELAXED);
}
void is_there(uint64_t one, uint64_t now) {
    auto* w = ways(one);
    const uint64_t fresh = one | (now & BEAT_MASK);
    std::atomic<uint64_t>* oldest = nullptr;
    uint64_t was = 0;
    for (size_t k = 0; k < WAYS; ++k) {
        const uint64_t s = w[k].load(RELAXED);
        if ((s & ~BEAT_MASK) == one) return w[k].store(fresh, RELAXED);
        if (!oldest || (was != 0 && (s == 0 || age(s, now) > age(was, now)))) oldest = &w[k], was = s;
    }
    oldest->compare_exchange_strong(was, fresh, RELAXED);
}

template <class T>
T at(uint64_t of, size_t field = 0) {
    return *reinterpret_cast<const T*>(of + field);
}

struct Rows {
    size_t many = 0;
    uint32_t tooth = 0;
    const float* fingers = nullptr;
    const uint32_t* clans = nullptr;
    const float* wide = nullptr;
    uint64_t* out = nullptr;
    const uint32_t* places = nullptr;
    const float* far_off = nullptr;
    const uint32_t* numbers = nullptr;
    size_t of_errand = 0;
    uint64_t first = 0, apart = 0;

    bool is_out(size_t i) const { return (out[i] >> tooth & 1) != 0; }
    // Clan and name of a man or cart this dance has.
    std::optional<std::pair<uint32_t, uint64_t>> ours(size_t i, uint64_t call) const {
        if (is_out(i)) return std::nullopt;
        const uint32_t clan = clans[i] & CLANS;
        for (const uint32_t k : OURS) {
            if (clan != 1u << (CLAN_TOOTH + k)) continue;
            const uint32_t place = places[i];
            if (place >= of_errand) return std::nullopt;
            const uint32_t number = numbers[place];
            if (number >= of_errand) return std::nullopt;
            const uint64_t thing = at<uint64_t>(first + number * apart);
            if (thing == 0) return std::nullopt;
            return std::pair{k, who(thing, call, tooth)};
        }
        return std::nullopt;
    }
    bool big_enough(size_t i, uint32_t clan) const {
        constexpr float DEGREES = 57.295'779'5f;
        return wide[i] > 0 && std::atan2(wide[i], far_off[places[i]]) * DEGREES >= fingers[clan] * STAY;
    }
};

// Nothing where any of it is missing: then beast's finger is all there is.
std::optional<Rows> rows(uint64_t floor, uint64_t dance, uint64_t heap, const float* far_off, int32_t fours) {
    if (fours <= 0 || !dance || !heap || !far_off) return std::nullopt;
    const uint64_t given = at<uint64_t>(floor, FLOOR_GIVEN), errand = at<uint64_t>(floor, FLOOR_ERRAND);
    if (!given || !errand) return std::nullopt;
    const uint64_t pen = at<uint64_t>(errand, ERRAND_PEN);
    if (!pen) return std::nullopt;
    const bool in_row = (at<uint8_t>(pen, PEN_FORM) & 1) != 0;
    const uint64_t things = at<uint64_t>(pen, in_row ? PEN_ROW : PEN_STALLS);
    Rows r;
    r.many = size_t(fours) * 4;
    r.tooth = at<uint8_t>(dance, DANCE_TOOTH) & 63u;
    r.fingers = reinterpret_cast<const float*>(dance + DANCE_FINGERS);
    r.clans = at<const uint32_t*>(heap, HEAP_CLANS);
    r.wide = at<const float*>(heap, HEAP_WIDE);
    r.out = at<uint64_t*>(heap, HEAP_OUT);
    r.places = at<const uint32_t*>(heap, HEAP_PLACES);
    r.far_off = far_off;
    r.numbers = at<const uint32_t*>(given, HEAP_NUMBERS);
    if (!things || !r.clans || !r.wide || !r.out || !r.places || !r.numbers) return std::nullopt;
    r.of_errand = at<uint32_t>(errand, ERRAND_MANY);
    r.apart = in_row ? sizeof(uint64_t) : STALL;
    r.first = things + at<uint32_t>(errand, ERRAND_FIRST) * r.apart;
    return r;
}

using Test = void (*)(uint64_t dance, uint64_t heap, const float* far_off, int32_t fours);

void hold_up(uint64_t call, uint64_t floor, uint64_t dance, uint64_t heap, const float* far_off, int32_t fours) {
    const auto beasts = reinterpret_cast<Test>(g_base + TEST);
    const auto r = rows(floor, dance, heap, far_off, fours);
    if (!r) return beasts(dance, heap, far_off, fours);
    const uint64_t now = *reinterpret_cast<const volatile uint32_t*>(g_base + BEATS);
    // (More than this near the finger in one heap: beast may have the others.)
    size_t stay[64], n = 0;
    for (size_t i = 0; i < r->many; ++i) {
        const auto one = r->ours(i, call);
        if (!one) continue;
        if (!r->big_enough(i, one->first)) forget(one->second);
        else if (n < std::size(stay) && was_there(one->second, now)) stay[n++] = i;
    }
    beasts(dance, heap, far_off, fours);
    for (size_t k = 0; k < n; ++k) {
        if (!r->is_out(stay[k])) continue;
        r->out[stay[k]] &= ~(1ull << r->tooth);
        const uint64_t held = g_held.fetch_add(1, RELAXED) + 1;
        if ((held & (held - 1)) == 0)
            hle::log(Level::Info, TARGET, std::format("reflections: a person or car at their size limit stays in them (the {}. time)", held));
    }
    for (size_t i = 0; i < r->many; ++i)
        if (const auto one = r->ours(i, call)) is_there(one->second, now);
}

// (Floor of the caller begins right behind where he wants us to come back to.)
__declspec(noinline) void eye_to_eye(uint64_t dance, uint64_t heap, const float* far_off, int32_t fours) {
    hold_up(0, uint64_t(_AddressOfReturnAddress()) + 8, dance, heap, far_off, fours);
}
__declspec(noinline) void through_holes(uint64_t dance, uint64_t heap, const float* far_off, int32_t fours) {
    hold_up(1, uint64_t(_AddressOfReturnAddress()) + 8, dance, heap, far_off, fours);
}

}  // namespace

void install(uintptr_t base) {
    g_base = base;
    const auto left = [](uintptr_t rva) {
        hle::log(Level::Warn, TARGET, std::format("reflections: people and cars at their size limit come and go, other code at title+{:#x}", rva));
    };
    for (const Bytes& b : READ_SO)
        if (!place::same(base + b.rva, b.code)) return left(b.rva);
    for (const Call& c : CALLS)
        if (!place::same(base + c.rva, c.bytes)) return left(c.rva);
    for (size_t k = 0; k < std::size(CALLS); ++k) {
        const std::string why = place::call(base, CALLS[k], k == 0 ? place::Hook(&eye_to_eye) : place::Hook(&through_holes));
        if (!why.empty())
            hle::log(Level::Warn, TARGET, std::format("reflections: people and cars at their size limit come and go: {}", why));
    }
}

}  // namespace vicious::app::steadymirrors
