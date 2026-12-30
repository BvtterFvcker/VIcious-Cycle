// How full the title's memory for draw constants gets.
//
// The constants of every instance it draws come out of one 18 MiB heap, in
// units of 16 bytes with a bit each in a map (1: free). With no room left for
// an ask its allocator (title+0xf9f00) still answers: the place 16 bytes before
// the heap, and the title then marks the map far past its end. Here such an
// answer is counted where it is given, and the map is read four times a second
// for the least that was ever free and for the shortest longest piece: a line
// each time one of the two has halved.
#include "app/constantheap.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>

#include <windows.h>

#include "app/place.h"
#include "hle/common.h"

namespace vicious::app::constantheap {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::constantheap";
// In the image's data: the heap's address, the map, its words, the units.
constexpr uintptr_t HEAP = 0x760'E158, MAP = 0x760'E170, WORDS = 0x760'E178, UNITS = 0x760'E17C;
// The allocator's first read of the units, and its answer's making:
// movsxd rax, r8d (the unit, below 0 with none); shl rax, 4.
constexpr uintptr_t UNITS_READ = 0xF'9F0A, ANSWER = 0xF'A08C;
constexpr uint8_t UNITS_READ_CODE[7] = {0x44, 0x8B, 0x0D, 0x6B, 0x42, 0x51, 0x07};
constexpr uint8_t ANSWER_CODE[7] = {0x49, 0x63, 0xC0, 0x48, 0xC1, 0xE0, 0x04};

std::atomic<uint64_t> g_refused{0};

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
            const Room now = read_map(map, words);
            if (told_free == 0) {
                least_free = told_free = units;
                least_long = told_long = units;
            }
            least_free = std::min(least_free, now.free);
            least_long = std::min(least_long, now.longest);
            const uint64_t refused = g_refused.load(std::memory_order_relaxed);
            const bool more = refused > told_refused * 2;
            if (least_free > told_free / 2 && least_long > told_long / 2 && !more) continue;
            hle::log(more ? Level::Warn : Level::Info, TARGET,
                     "draw constants: of " + kib(units) + " at least " + kib(least_free) +
                         " were free so far, the longest piece " + kib(least_long) + " at least; " +
                         std::to_string(refused) + " asks found no room");
            if (least_free <= told_free / 2) told_free = std::max(least_free, 1u);
            if (least_long <= told_long / 2) told_long = std::max(least_long, 1u);
            told_refused = refused;
        }
    }).detach();
}

}  // namespace

void install(uintptr_t base) {
    std::string error = place::same(base + UNITS_READ, UNITS_READ_CODE) ? "" : "its allocator differs";
    if (error.empty()) {
        uint8_t code[] = {
            0x49, 0x63, 0xC0,                    // movsxd rax, r8d
            0x45, 0x85, 0xC0,                    // test r8d, r8d
            0x79, 0x10,                          // jns over
            0x52,                                // push rdx
            0x48, 0xBA, 0, 0, 0, 0, 0, 0, 0, 0,  // mov rdx, g_refused
            0xF0, 0x48, 0xFF, 0x02,              // lock inc qword [rdx]
            0x5A,                                // pop rdx
            0x48, 0xC1, 0xE0, 0x04,              // over: shl rax, 4
            0xC3,                                // ret
        };
        const uint64_t at = reinterpret_cast<uintptr_t>(&g_refused);
        std::memcpy(code + 11, &at, sizeof at);
        error = place::stub(base + ANSWER, ANSWER_CODE, code);
    }
    if (!error.empty()) {
        hle::log(Level::Warn, TARGET, "draw constants: how full their memory gets is not known (" + error + ")");
        return;
    }
    watch(base);
}

}  // namespace vicious::app::constantheap
