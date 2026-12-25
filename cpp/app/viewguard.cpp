// A bound on the title's view-finish fill of one item (title+0x50EB750, called
// from the view finish job's fill title+0x31890, which heapevents.cpp's
// view_finished hook wraps).
//
// The fault. The fill builds the key of its object (pool, index in
// the pool, the slot's generation), hashes it and probes the frame's
// instance map (u32 group count at +0x876FC48, groups at the pointer
// +0x876FC50, 0x90 bytes a group: 16 control bytes, then 16 slots of 8
// bytes, key u32 first). A match goes on to the draw-bin appends; no match
// goes to the next group, with no test for an empty byte and no bound: a key
// the map does not hold keeps the job worker turning for ever, everything
// else waits behind it and the title's watchdog ends the game at 30 s (twice
// in 19 flights).
//
// The guard. A detour on the fill itself: before the title's probe, the same
// key is looked up in the same map, the same way, but over at most every
// group once (so "absent" here means the title's probe would never end, as
// long as the map does not change meanwhile). Held: the title's function
// runs as ever. Absent (twice, the map read again for the second look): the
// title's function is not entered for this entry, and a line names it.
//
// What leaving out does to the picture. The fill only appends this one
// instance (one object of one entity) to the draw bins of that entity's item
// for this one view (main view, a shadow cascade, a reflection: whichever
// view the finish job is for), for this one frame; the title itself skips
// the appends when the item's bin is not there. The map is rebuilt every
// frame; nothing is counted, held or released inside the fill (the job's
// counts and events are released after the whole fill returns, by
// title+0x317F0). An object the map does not hold has no slot in this
// frame's instance data, so there is nothing right it could have drawn. So:
// one instance missing from one view for one frame.
//
// Only for the one build whose hash is known; refused with a line for any
// other.
#include <windows.h>

#include <emmintrin.h>
#include <intrin.h>

#include <atomic>
#include <bit>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>

#include "app/heapevents.h"
#include "app/place.h"
#include "hle/common.h"

namespace vicious::app::view_guard {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_view_guard";

// The fill of one view item, and its first instructions (push r15, r14, r13;
// nothing RIP-relative).
constexpr size_t FILL = 0x50E'B750;
constexpr uint8_t FILL_ENTRY[6] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55};

// The frame's instance map: the u32 count of groups (a power of two, used as
// `count - 1` mask), the u32 after it (its entries, per the newer tree; only
// logged), the groups' address.
constexpr size_t MAP_COUNT = 0x876'FC48;
constexpr size_t MAP_ENTRIES = 0x876'FC4C;
constexpr size_t MAP_GROUPS = 0x876'FC50;
constexpr size_t GROUP = 0x90;
// A count the title could not have built; the guard does not check then.
constexpr uint32_t MAP_MOST = 1u << 20;

// The pools' descriptors (u64 each, by the object's pool byte), the pool byte
// in the object, a descriptor's stride (u32) and its generation words (u64
// address).
constexpr size_t POOLS = 0xABB'E7C0;
constexpr size_t POOL_AT = 0x30;
constexpr size_t STRIDE_AT = 8;
constexpr size_t GENERATIONS_AT = 0x28;
// The key of no object.
constexpr uint32_t NO_OBJECT = 0x1FFFF;

size_t BASE = 0;  // set before the detour is placed
std::atomic<uintptr_t> ORIGINAL{0};
// Entries left out since the start.
std::atomic<uint64_t> ABSENT{0};

// `address` is readable for a T.
template <class T>
T load(size_t address) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(address), sizeof v);
    return v;
}

// A title global, which other threads may store meanwhile.
template <class T>
T global(size_t address) {
    return *reinterpret_cast<const volatile T*>(address);
}

struct Key {
    uint32_t key;
    uint8_t pool;
    uint32_t index, word;
};

// The object's key as the fill forms it, with what it is made of: pool byte,
// index, generation word. Nothing where the title's own code would fault (no
// descriptor, a stride of 0, no generation words): the guard passes such a
// call on unchecked. `object` is 0 or the object the title passed to the
// fill.
std::optional<Key> key_of(size_t object) {
    if (object == 0) return Key{NO_OBJECT, 0, 0, 0};
    const uint8_t pool = load<uint8_t>(object + POOL_AT);
    const size_t descriptor = global<uint64_t>(BASE + POOLS + 8 * size_t(pool));
    if (descriptor == 0) return std::nullopt;
    const size_t first = load<uint64_t>(descriptor);
    const uint64_t stride = load<uint32_t>(descriptor + STRIDE_AT);
    const size_t generations = load<uint64_t>(descriptor + GENERATIONS_AT);
    if (stride == 0 || generations == 0) return std::nullopt;
    const uint32_t index = uint32_t(uint64_t(object - first) / stride) & 0x1FFFF;
    const uint32_t word = load<uint32_t>(generations + 4 * size_t(index));
    return Key{index | (uint32_t(pool) & 0x1F) << 17 | (word & 0x7FE'0000) << 5, pool, index, word};
}

// The map's hash of a key.
uint32_t hash(uint32_t key) {
    uint32_t h = (key ^ key >> 16) * 0x85EB'CA6Bu;
    h = (h ^ h >> 13) * 0xC2B2'AE35u;
    return h ^ h >> 16;
}

// Whether the map holds `key`: nothing when there is no map to ask. Probed as
// the fill probes it (tag = the hash's low 7 bits against the 16 control
// bytes, the slot's key on a tag match, then the next group), but over every
// group at most once.
std::optional<bool> held(uint32_t key) {
    const uint32_t count = global<uint32_t>(BASE + MAP_COUNT);
    const size_t groups = global<uint64_t>(BASE + MAP_GROUPS);
    if (count == 0 || count > MAP_MOST || groups == 0) return std::nullopt;
    const uint32_t mask = count - 1;
    const uint32_t h = hash(key);
    const __m128i tag = _mm_set1_epi8(char(h & 0x7F));
    uint32_t group = h >> 7;
    // Every group the masked walk can reach, once.
    for (uint32_t n = 0, most = std::bit_ceil(count); n < most; n++) {
        group &= mask;
        const size_t at = groups + GROUP * size_t(group);
        uint32_t hits = uint32_t(
            _mm_movemask_epi8(_mm_cmpeq_epi8(tag, _mm_loadu_si128(reinterpret_cast<const __m128i*>(at)))));
        while (hits != 0) {
            unsigned long i = 0;
            _BitScanForward(&i, hits);
            if (load<uint32_t>(at + 0x10 + 8 * size_t(i)) == key) return true;
            hits &= hits - 1;
        }
        group += 1;
    }
    return false;
}

// For the line of an absent key: the generation (10 bits) of the first live
// slot holding the same pool and index, if any (the slot was reused).
std::optional<uint32_t> same_slot_generation(uint32_t key) {
    const uint32_t count = global<uint32_t>(BASE + MAP_COUNT);
    const size_t groups = global<uint64_t>(BASE + MAP_GROUPS);
    if (count == 0 || count > MAP_MOST || groups == 0) return std::nullopt;
    for (size_t group = 0; group < count; group++) {
        const size_t at = groups + GROUP * group;
        for (size_t i = 0; i < 16; i++) {
            if ((load<uint8_t>(at + i) & 0x80) == 0) {
                const uint32_t other = load<uint32_t>(at + 0x10 + 8 * i);
                if ((other & 0x3F'FFFF) == (key & 0x3F'FFFF) && other != key) return other >> 22;
            }
        }
    }
    return std::nullopt;
}

using Fill = void (*)(uint32_t, size_t, size_t, uint16_t, int16_t, uint8_t, uint8_t);

// The line of an entry left out: the first 32, then every doubling.
void say_left_out(uint32_t entity, size_t object, size_t item, const Key& k) {
    const uint64_t n = ABSENT.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n > 32 && !std::has_single_bit(n)) return;
    const uint32_t generation = k.word >> 17 & 0x3FF;
    const auto also = [&](uint32_t g) { return held((k.key & 0x3F'FFFF) | (g & 0x3FF) << 22) == true; };
    const std::optional<uint32_t> other = same_slot_generation(k.key);
    hle::log(Level::Warn, TARGET,
             std::format("view finish guard: the frame's instance map does not hold key {:#010x} (object {:#x}, pool "
                         "{}, index {}, generation {}, entity {:#x}, item {:#x}); {}; held with generation one lower: "
                         "{}, one higher: {}; map {} groups, {} entries; the entry is left out (case {})",
                         k.key, object, k.pool, k.index, generation, entity, item,
                         other ? std::format("the map holds this pool and index under generation {}", *other)
                               : "no slot of the map holds this pool and index",
                         also(generation - 1), also(generation + 1), global<uint32_t>(BASE + MAP_COUNT),
                         global<uint32_t>(BASE + MAP_ENTRIES), n));
}

// In place of the fill (ecx the entity's u32, rdx the object, r8 the entity's
// item for the view, r9w a mask, then an i16, a u8 and a u8 on the stack).
void fill(uint32_t entity, size_t object, size_t item, uint16_t mask, int16_t shade, uint8_t on, uint8_t bins) {
    // The object the title passed; the map the title is about to probe. A key
    // that cannot be made or asked for is the title's to deal with.
    if (const std::optional<Key> k = key_of(object); k && held(k->key) == false && held(k->key) == false)
        return say_left_out(entity, object, item, *k);
    reinterpret_cast<Fill>(ORIGINAL.load(std::memory_order_relaxed))(entity, object, item, mask, shade, on, bins);
}

}  // namespace

void install(std::string_view blake3_hex, size_t base) {
    if (!place::known_build(blake3_hex)) return;
    BASE = base;
    if (const std::string error = place::detour(base + FILL, FILL_ENTRY, &fill, ORIGINAL); !error.empty())
        hle::log(Level::Warn, TARGET,
                 "view finish guard: the hook at title+" + hex(FILL) + " was not placed: " + error);
}

}  // namespace vicious::app::view_guard
