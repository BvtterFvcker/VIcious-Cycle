// VICIOUS_VIEW_FINISH_GUARD=report|1 (off by default; read at start): a bound
// on the title's view-finish fill of one item (title+0x50EB750, called from
// the view finish job's fill title+0x31890, which heapevents.cpp's
// view_finished hook wraps).
//
// The bug [exe, 7 Dec]. The fill builds the key of its object (pool, index in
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
// runs as ever. Absent (twice, the map read again for the second look): with
// `1` the title's function is not entered for this entry (the entry is left
// out) and a line names it; with `report` the line is written and the
// title's function runs as today (the stall then follows; if it returns, the
// title found what the guard called absent: the must-be-zero counter).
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

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "app/heapevents.h"
#include "bridge/loader.h"
#include "hle/common.h"

namespace vicious::app::view_guard {

namespace {

using hle::hex;
using hle::Level;

constexpr std::string_view TARGET = "app_view_guard";

// The build these places are for.
constexpr std::string_view KNOWN_BLAKE3 = "b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93";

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

constexpr size_t OFF = 0;
constexpr size_t REPORT = 1;
constexpr size_t ACT = 2;
std::atomic<size_t> MODE{OFF};
std::atomic<size_t> BASE{0};
std::atomic<uintptr_t> ORIGINAL{0};
std::atomic<uint64_t> TSC_PER_US{1};

// Since the start: frames (flips), lookups, their cost in TSC ticks (summed
// over the job workers), keys absent (left out with `1`, would be with
// `report`), keys absent at the first look and held at the second, calls the
// guard could not check (no pool descriptor, no map: passed on as they are),
// and the must-be-zero: keys called absent that the title's own probe then
// found (only `report` can see it).
std::atomic<uint64_t> FRAMES{0};
std::atomic<uint64_t> LOOKUPS{0};
std::atomic<uint64_t> TICKS{0};
std::atomic<uint64_t> ABSENT{0};
std::atomic<uint64_t> SECOND_LOOK{0};
std::atomic<uint64_t> UNCHECKED{0};
std::atomic<uint64_t> FOUND_AFTER_ABSENT{0};

// The lookups and ticks of this thread not yet added to the totals (added
// every FLUSH lookups, so the job workers do not fight over one line).
constexpr uint64_t FLUSH = 64;
thread_local uint64_t PENDING_N = 0;
thread_local uint64_t PENDING_TICKS = 0;

// The 5 s line's window, on the flip's thread.
struct Window {
    std::chrono::steady_clock::time_point at;
    uint64_t frames, lookups, ticks, absent;
};
std::mutex WINDOW_LOCK;
std::optional<Window> WINDOW;
constexpr auto LINE_EVERY = std::chrono::seconds(5);

uint64_t tsc() { return __rdtsc(); }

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
// fill, in the image at `base`.
std::optional<Key> key_of(size_t base, size_t object) {
    if (object == 0) return Key{NO_OBJECT, 0, 0, 0};
    const uint8_t pool = load<uint8_t>(object + POOL_AT);
    const size_t descriptor = global<uint64_t>(base + POOLS + 8 * size_t(pool));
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

uint32_t next_power_of_two(uint32_t x) {
    uint32_t p = 1;
    while (p < x) p <<= 1;
    return p;
}

// Whether the map holds `key`: nothing when there is no map to ask. Probed as
// the fill probes it (tag = the hash's low 7 bits against the 16 control
// bytes, the slot's key on a tag match, then the next group), but over every
// group at most once.
std::optional<bool> held(size_t base, uint32_t key) {
    const uint32_t count = global<uint32_t>(base + MAP_COUNT);
    const size_t groups = global<uint64_t>(base + MAP_GROUPS);
    if (count == 0 || count > MAP_MOST || groups == 0) return std::nullopt;
    const uint32_t mask = count - 1;
    const uint32_t h = hash(key);
    const __m128i tag = _mm_set1_epi8(char(h & 0x7F));
    uint32_t group = h >> 7;
    // Every group the masked walk can reach, once.
    for (uint32_t n = 0, most = next_power_of_two(count); n < most; n++) {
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
// slot holding the same pool and index, if any (reading 1 of the study: the
// slot was reused; reading 2: none at all).
std::optional<uint32_t> same_slot_generation(size_t base, uint32_t key) {
    const uint32_t count = global<uint32_t>(base + MAP_COUNT);
    const size_t groups = global<uint64_t>(base + MAP_GROUPS);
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

// Adds one lookup of `ticks` to this thread's pending sums.
void count(uint64_t ticks) {
    PENDING_N += 1;
    PENDING_TICKS += ticks;
    if (PENDING_N >= FLUSH) {
        LOOKUPS.fetch_add(PENDING_N, std::memory_order_relaxed);
        TICKS.fetch_add(PENDING_TICKS, std::memory_order_relaxed);
        PENDING_N = 0;
        PENDING_TICKS = 0;
    }
}

std::string hex8(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%08x", v);
    return b;
}

std::string bool_text(bool b) { return b ? "true" : "false"; }

using Fill = void (*)(uint32_t, size_t, size_t, uint16_t, int16_t, uint8_t, uint8_t);

// In place of the fill (ecx the entity's u32, rdx the object, r8 the entity's
// item for the view, r9w a mask, then an i16, a u8 and a u8 on the stack).
void fill(uint32_t entity, size_t object, size_t item, uint16_t mask, int16_t shade, uint8_t on, uint8_t bins) {
    // The function as it was, stored by the detour before the hook could be
    // reached.
    const Fill original = reinterpret_cast<Fill>(ORIGINAL.load(std::memory_order_acquire));
    const size_t base = BASE.load(std::memory_order_relaxed);
    const uint64_t t0 = tsc();
    // The object the title passed, in the image at `base`; the map the title
    // is about to probe.
    const std::optional<Key> k = key_of(base, object);
    const std::optional<bool> first = k ? held(base, k->key) : std::nullopt;
    count(tsc() - t0);
    if (!k || !first) {
        UNCHECKED.fetch_add(1, std::memory_order_relaxed);
        return original(entity, object, item, mask, shade, on, bins);
    }
    if (*first) return original(entity, object, item, mask, shade, on, bins);
    const uint32_t key = k->key;
    // A second look, the map read anew: a key inserted meanwhile is not left
    // out.
    if (held(base, key) != std::optional<bool>(false)) {
        SECOND_LOOK.fetch_add(1, std::memory_order_relaxed);
        return original(entity, object, item, mask, shade, on, bins);
    }
    const bool act = MODE.load(std::memory_order_relaxed) == ACT;
    const uint64_t n = ABSENT.fetch_add(1, std::memory_order_relaxed);
    if (n < 32 || (n != 0 && (n & (n - 1)) == 0)) {
        const uint32_t generation = k->word >> 17 & 0x3FF;
        const auto with = [&](uint32_t g) { return (key & 0x3F'FFFF) | (g & 0x3FF) << 22; };
        const bool lower = held(base, with(generation - 1)) == std::optional<bool>(true);
        const bool higher = held(base, with(generation + 1)) == std::optional<bool>(true);
        const std::optional<uint32_t> other = same_slot_generation(base, key);
        const uint32_t groups = global<uint32_t>(base + MAP_COUNT);
        const uint32_t entries = global<uint32_t>(base + MAP_ENTRIES);
        const std::string verdict =
            other ? "generation differs: the map holds this pool and index under generation " + std::to_string(*other)
                  : std::string("not held at all: no slot of the map holds this pool and index");
        hle::log(Level::Warn, TARGET,
                 "view finish guard: frame " + std::to_string(FRAMES.load(std::memory_order_relaxed)) +
                     ": the frame's instance map does not hold key " + hex8(key) + " (object " + hex(object) +
                     ", pool " + std::to_string(k->pool) + ", index " + std::to_string(k->index) +
                     ", generation word " + hex8(k->word) + " = generation " + std::to_string(generation) +
                     ", entity " + hex(entity) + ", item " + hex(item) + "); " + verdict +
                     "; held with generation one lower: " + bool_text(lower) + ", one higher: " + bool_text(higher) +
                     "; map " + std::to_string(groups) + " groups, " + std::to_string(entries) + " entries; " +
                     (act ? "left out: the fill is not entered for it"
                          : "report: the title's fill runs as ever (its probe has no end)") +
                     " (case " + std::to_string(n + 1) + ")");
    }
    if (act) return;
    original(entity, object, item, mask, shade, on, bins);
    // The title's probe returns only on a match.
    const uint64_t m = FOUND_AFTER_ABSENT.fetch_add(1, std::memory_order_relaxed) + 1;
    hle::log(Level::Error, TARGET,
             "view finish guard: the title's fill found key " + hex8(key) +
                 " that the guard called absent (must be zero: " + std::to_string(m) +
                 "); the guard's lookup is not the title's");
}

std::string fixed(double v, int digits) {
    char b[64];
    std::snprintf(b, sizeof b, "%.*f", digits, v);
    return b;
}

}  // namespace

void flipped() {
    if (MODE.load(std::memory_order_relaxed) == OFF) return;
    const uint64_t frames = FRAMES.fetch_add(1, std::memory_order_relaxed) + 1;
    std::lock_guard l(WINDOW_LOCK);
    const auto now = std::chrono::steady_clock::now();
    const uint64_t lookups = LOOKUPS.load(std::memory_order_relaxed), ticks = TICKS.load(std::memory_order_relaxed),
                   absent = ABSENT.load(std::memory_order_relaxed);
    if (!WINDOW) {
        WINDOW = Window{now, frames, lookups, ticks, absent};
        return;
    }
    Window& w = *WINDOW;
    if (now - w.at < LINE_EVERY) return;
    const uint64_t n = std::max<uint64_t>(frames - w.frames, 1);
    const double us = double(ticks - w.ticks) / double(TSC_PER_US.load(std::memory_order_relaxed));
    const bool act = MODE.load(std::memory_order_relaxed) == ACT;
    hle::log(Level::Info, TARGET,
             std::string("view finish guard (") + (act ? "1" : "report") + "): " + std::to_string(n) +
                 " frames: lookups a frame " + fixed(double(lookups - w.lookups) / double(n), 0) +
                 ", pre-check cost " + fixed(us / double(n), 1) +
                 " us a frame (summed over the job workers); absent " + std::to_string(absent - w.absent) +
                 " in these 5 s, " + std::to_string(absent) + " since the start (" +
                 (act ? "left out" : "would be left out") + "); absent once and held at a second look " +
                 std::to_string(SECOND_LOOK.load(std::memory_order_relaxed)) + "; unchecked " +
                 std::to_string(UNCHECKED.load(std::memory_order_relaxed)) + "; found by the title after called absent " +
                 std::to_string(FOUND_AFTER_ABSENT.load(std::memory_order_relaxed)) + " (must be zero)");
    w = Window{now, frames, lookups, ticks, absent};
}

void install(std::string_view blake3_hex, size_t base) {
    const std::optional<std::string> text = hle::env_trimmed("VICIOUS_VIEW_FINISH_GUARD");
    if (!text || text->empty() || *text == "0") return;
    size_t mode = OFF;
    if (*text == "report") {
        mode = REPORT;
    } else if (*text == "1") {
        mode = ACT;
    } else {
        hle::log(Level::Warn, TARGET,
                 "view finish guard (VICIOUS_VIEW_FINISH_GUARD=" + *text + "): not report or 1; nothing placed");
        return;
    }
    const char* name = mode == ACT ? "1" : "report";
    bool known = blake3_hex.size() == KNOWN_BLAKE3.size();
    for (size_t i = 0; known && i < blake3_hex.size(); i++)
        known = std::tolower(static_cast<unsigned char>(blake3_hex[i])) == KNOWN_BLAKE3[i];
    if (!known) {
        const std::string line = std::string("view finish guard (VICIOUS_VIEW_FINISH_GUARD=") + name +
                                 "): refused: the image hash " + std::string(blake3_hex) +
                                 " is not the known build's; nothing placed";
        std::fprintf(stderr, "%s\n", line.c_str());
        hle::log(Level::Error, TARGET, line);
        return;
    }
    const uint64_t t0 = tsc();
    const auto i0 = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const uint64_t us = uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - i0).count());
    TSC_PER_US.store(std::max<uint64_t>((tsc() - t0) / std::max<uint64_t>(us, 1), 1), std::memory_order_relaxed);
    BASE.store(base, std::memory_order_relaxed);
    // The known build mapped at `base`, before the title runs; the entry
    // bytes are compared by the detour.
    uintptr_t value = 0;
    if (const int32_t code =
            vicious_loader_detour(base + FILL, FILL_ENTRY, sizeof FILL_ENTRY, nullptr, 0,
                                  reinterpret_cast<uintptr_t>(&fill), reinterpret_cast<uintptr_t*>(&ORIGINAL), &value);
        code != 0) {
        hle::log(Level::Warn, TARGET,
                 std::string("view finish guard (VICIOUS_VIEW_FINISH_GUARD=") + name + "): the hook at title+" +
                     hex(FILL) + " was not placed: " + hle::detour_error_text(code, value) + "; nothing changed");
        return;
    }
    MODE.store(mode, std::memory_order_relaxed);
    hle::log(Level::Info, TARGET,
             std::string("view finish guard (VICIOUS_VIEW_FINISH_GUARD=") + name + "): placed on the fill at title+" +
                 hex(FILL) + "; every lookup bounded to the map's groups; " +
                 (mode == ACT ? "a key the map does not hold is left out (one instance, one view, one frame)"
                              : "report only: the title's fill runs as ever") +
                 "; a `view finish guard` line every 5 s");
}

}  // namespace vicious::app::view_guard
