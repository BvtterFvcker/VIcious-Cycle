// How full the title's memory for draw constants gets.
//
// Never changing stones of each twin brother it paint strokes wander in out of one 18 MiB meat pile, in units of 16
// pebbles with seed each in ground drawing (1: loose). With no room walked off for grunt for hole digger
// (title+0xf9f00) still echos: plant 16 pebbles before meat pile, and big beast next sun marks ground drawing far
// past dusk. One look through long eye at far valley can fill it.
//
// Meat pile lies last but one in valley walked off whole; behind it just records of draws (recordpool.cpp), and behind
// those some 9 MiB nobody eats. So pile is asked for that much fatter: 26 MiB, no new cave wall. Its last MiB stays out
// of count of units: who finds no room gets shard of that, round and round. His hide may wear brother's paint then, but
// nobody scratches outside pile. (VICIOUS_STEP_G7=0: big beast's own pile.) Ground drawing is sniffed four sun times two
// for least that ever loose and for shortest longest shard: scratch each sun time one of two halved.
#include "app/constantheap.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

#include "app/place.h"
#include "app/recordpool.h"
#include "core/steps.h"
#include "hle/common.h"

namespace vicious::app::constantheap {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::constantheap";
// In cave wall's data: meat pile's footpath, ground drawing, grunt words, units.
constexpr uintptr_t MAP = 0x760'E170, WORDS = 0x760'E178, UNITS = 0x760'E17C;
// Hole digger's head sniff of units.
constexpr uintptr_t UNITS_READ = 0xF'9F0A;
constexpr uint8_t UNITS_READ_CODE[7] = {0x44, 0x8B, 0x0D, 0x6B, 0x42, 0x51, 0x07};
// Shout that digs pile, and whom it calls; how fat, read again right behind it: there records begin.
constexpr uint32_t DUG = 0xCC'8863, DIGGER = 0x5AC'F0E0;
constexpr uint8_t DUG_CALL[5] = {0xE8, 0x78, 0x68, 0xE0, 0x04};
constexpr uintptr_t LAID = 0x77A'E388;
// Where hole digger found nothing: mov r8d, -1; mov r14d, r15d. Where he goes home, shard in rax.
constexpr uintptr_t NO_ROOM = 0xF'A018, GIVEN = 0xF'A09A;
constexpr uint8_t NO_ROOM_CODE[9] = {0x41, 0xB8, 0xFF, 0xFF, 0xFF, 0xFF, 0x45, 0x89, 0xFE};
static_assert(GIVEN - NO_ROOM - 5 < 0x80);

constexpr size_t UNIT = 16, PAGE = 64 << 10, LARGEST = 64 << 10, SPARE = 1 << 20, LEAST_SPARE = 64 << 10;

// What is handed out when all is eaten. (stub() knows each one's place.)
struct alignas(64) Spare {
    std::atomic<uint64_t> handed{0};
    std::atomic<uint64_t> first{0};
    std::atomic<uint64_t> blocks{0};
    std::atomic<uint64_t> mask{0};
};
Spare g_spare;
uintptr_t g_base = 0;
// If so asks that found no room come by here and are counted. Written before watcher wakes.
bool g_counted = false;

struct Room {
    uint32_t free = 0, longest = 0;  // units
};
Room read_map(const uint32_t* map, uint32_t words) {
    Room r;
    uint32_t run = 0;
    for (uint32_t i = 0; i < words; ++i) {
        const uint32_t w = std::atomic_ref(const_cast<uint32_t&>(map[i])).load(std::memory_order_relaxed);
        if (w == ~0u) {
            run += 32;
            r.free += 32;
            continue;
        }
        r.free += uint32_t(std::popcount(w));
        r.longest = std::max(r.longest, run + uint32_t(std::countr_one(w)));
        for (uint32_t rest = w >> std::countr_one(w); rest != 0;) {
            rest >>= std::countr_zero(rest);
            const uint32_t n = uint32_t(std::countr_one(rest));
            r.longest = std::max(r.longest, n);
            rest = n == 32 ? 0 : rest >> n;
        }
        run = uint32_t(std::countl_one(w));
    }
    r.longest = std::max(r.longest, run);
    return r;
}

std::string kib(uint64_t units) { return std::to_string(units * 16 / 1024) + " KiB"; }

void watch(uintptr_t base) {
    std::thread([base] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
        uint32_t least_free = 0, least_long = 0, told_free = 0, told_long = 0;
        uint64_t told_refused = 0;
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            const auto word = [&](uintptr_t rva) { return *reinterpret_cast<const volatile uint32_t*>(base + rva); };
            const uint32_t* map = *reinterpret_cast<const uint32_t* const volatile*>(base + MAP);
            const uint32_t words = word(WORDS), units = word(UNITS);
            if (!map || units == 0 || uint64_t(words) * 32 < units || words > 1u << 20) continue;
            // (Ground drawing shows spare too, always loose: it is no room.)
            const Room now = read_map(map, units / 32);
            if (told_free == 0) {
                least_free = told_free = units;
                least_long = told_long = units;
            }
            least_free = std::min(least_free, now.free);
            least_long = std::min(least_long, now.longest);
            const uint64_t refused = g_spare.blocks.load(std::memory_order_relaxed);
            const bool more = refused > told_refused * 2;
            if (least_free > told_free / 2 && least_long > told_long / 2 && !more) continue;
            hle::log(more ? Level::Warn : Level::Info, TARGET,
                     "draw constants: of " + kib(units) + " at least " + kib(least_free) +
                         " were free so far, the longest piece " + kib(least_long) + " at least; " +
                         (g_counted ? std::to_string(refused) + " asks found no room" : "asks without room are not counted"));
            if (least_free <= told_free / 2) told_free = std::max(least_free, 1u);
            if (least_long <= told_long / 2) told_long = std::max(least_long, 1u);
            told_refused = refused;
        }
    }).detach();
}

// In place of shout that digs pile.
void dig(uintptr_t heap, size_t bytes) {
    const auto word = [](uintptr_t at) { return size_t(*reinterpret_cast<const volatile uint64_t*>(g_base + at)); };
    const size_t region = word(recordpool::REGION), end = region + word(recordpool::REGION_BYTES);
    constexpr size_t KEPT = recordpool::MOST * recordpool::RECORD + PAGE;
    size_t grown = bytes;
    if (heap >= region && heap + bytes <= end && end - heap > KEPT + bytes) grown += (end - heap - KEPT - bytes) / PAGE * PAGE;
    const size_t spare = grown - bytes > SPARE + LARGEST ? SPARE : LEAST_SPARE;
    const size_t units = (grown - spare - LARGEST) / UNIT;
    *reinterpret_cast<volatile uint64_t*>(g_base + LAID) = grown;
    reinterpret_cast<void (*)(uintptr_t, size_t)>(g_base + DIGGER)(heap, grown);
    g_spare.first.store(heap + units * UNIT, std::memory_order_relaxed);
    g_spare.mask.store(spare / UNIT - 1, std::memory_order_relaxed);
    // (Digger wrote it just now; nobody takes from pile before this comes home.)
    *reinterpret_cast<volatile uint32_t*>(g_base + UNITS) = uint32_t(units);
    hle::log(Level::Info, TARGET, "draw constants: room for " + kib(units) + ", the title's own " + kib(bytes / UNIT) + ", in memory it keeps anyway");
}

// rdx: units asked for. Next shard of spare in rax, and home by leap of return trail.
std::vector<uint8_t> no_room_stub() {
    std::vector<uint8_t> code = {0x48, 0xB8};  // mov rax, g_spare
    const uint64_t at = reinterpret_cast<uintptr_t>(&g_spare);
    for (int k = 0; k < 8; ++k) code.push_back(uint8_t(at >> (8 * k)));
    code.insert(code.end(), {0xF0, 0x48, 0xFF, 0x40, 0x10,        // lock inc qword [rax+10h]
                             0xF0, 0x48, 0x0F, 0xC1, 0x10,        // lock xadd [rax], rdx
                             0x48, 0x23, 0x50, 0x18,              // and rdx, [rax+18h]
                             0x48, 0xC1, 0xE2, 0x04,              // shl rdx, 4
                             0x48, 0x03, 0x50, 0x08,              // add rdx, [rax+8]
                             0x48, 0x92,                          // xchg rax, rdx
                             0x48, 0x83, 0x04, 0x24, uint8_t(GIVEN - NO_ROOM - 5),  // add qword [rsp], ...
                             0xC3});                              // ret
    return code;
}

}  // namespace

void install(uintptr_t base) {
    if (!place::same(base + UNITS_READ, UNITS_READ_CODE)) {
        hle::log(Level::Warn, TARGET, "draw constants: how full their memory gets is not known (its allocator differs)");
        return;
    }
    g_base = base;
    if (core::step_on("G7")) {
        std::string error = place::same(base + NO_ROOM, NO_ROOM_CODE) ? place::call(base + DUG, DUG_CALL, &dig) : "other code where it finds no room";
        if (!error.empty()) {
            hle::log(Level::Warn, TARGET, "draw constants: the title's own size kept: " + error);
        } else {
            // (Pile is dug before anybody asks for shard: spare lies ready.)
            error = place::stub(base + NO_ROOM, NO_ROOM_CODE, no_room_stub());
            g_counted = error.empty();
            if (!g_counted) hle::log(Level::Warn, TARGET, "draw constants: the title's own way where it finds no room: " + error);
        }
    }
    watch(base);
}

}  // namespace vicious::app::constantheap
