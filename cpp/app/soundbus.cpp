// (Song river has 36 beds, in each may lie one stone that bends song: one makes it come back from far wall, one takes low
// growl out. Some lie for good, some come and go, some are lifted and laid back. Orders for it were made for slow drum. With
// fast drum order "grind stone to dust" may come before order that still wants to lay it: then dust lies in river, or stone
// that was for good is gone and far wall never answers again. So stones are remembered: one for good is lifted but never
// ground, and one that was ground is not laid again, bed stays bare.)
#include "app/soundbus.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <mutex>
#include <string>
#include <vector>

#include "app/place.h"

namespace vicious::app::soundbus {
namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_soundbus";
constexpr uintptr_t LIFT = 0x7'acd0, LAY = 0x7'baa0, LAY_FOR_GOOD = 0x196'b920;
constexpr int32_t BEDS = 36;
constexpr size_t FIRST_BED = 0x508;

std::atomic<uintptr_t> LIFTS{0}, LAYS{0}, LAYS_FOR_GOOD{0};
std::atomic<uint32_t> g_kept{0}, g_left_out{0};

// (Few stones ever: short row is walked faster than any hut with doors.)
struct Row {
    std::vector<uintptr_t> stones;
    bool has(uintptr_t s) const { return std::find(stones.begin(), stones.end(), s) != stones.end(); }
    void put(uintptr_t s) {
        if (!has(s)) stones.push_back(s);
    }
    bool take(uintptr_t s) {
        const auto it = std::find(stones.begin(), stones.end(), s);
        if (it == stones.end()) return false;
        *it = stones.back();
        stones.pop_back();
        return true;
    }
};
std::mutex g_lock;
Row g_for_good, g_aside;
// (Which bed of which river is home of stone that lies for good.)
struct Home {
    uintptr_t river;
    int32_t bed;
    uintptr_t stone;
};
std::vector<Home> g_homes;
constexpr size_t FLOWS = 0x7cc;

void word(std::atomic<uint32_t>& times, const char* what) {
    const uint32_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
    if ((n & (n - 1)) == 0) hle::log(Level::Info, TARGET, std::format("sound effects: {} (time {} of the run)", what, n));
}

void lift(uintptr_t river, int32_t bed, uint8_t grind) {
    const uintptr_t stone =
        bed >= 0 && bed < BEDS ? *reinterpret_cast<const volatile uintptr_t*>(river + FIRST_BED + 8 * size_t(bed)) : 0;
    bool kept = false;
    if (stone != 0) {
        std::lock_guard on(g_lock);
        const bool for_good = g_for_good.has(stone);
        kept = for_good && grind != 0;
        if (!for_good && grind == 0) g_aside.put(stone);
    }
    if (kept) word(g_kept, "one that stays was to be freed, and was kept");
    reinterpret_cast<void (*)(uintptr_t, int32_t, uint8_t)>(LIFTS.load(std::memory_order_acquire))(river, bed,
                                                                                                  kept ? 0 : grind);
}

void lay(uintptr_t river, int32_t bed, uintptr_t stone, uintptr_t streams, uint8_t fresh) {
    bool there = true;
    std::array<uintptr_t, BEDS> home{};
    if (stone != 0) {
        std::lock_guard on(g_lock);
        const bool aside = g_aside.take(stone);
        there = fresh != 0 || aside || g_for_good.has(stone);
        if (!there)
            for (const Home& h : g_homes)
                if (h.river == river) home[size_t(h.bed)] = h.stone;
    }
    const auto title = reinterpret_cast<void (*)(uintptr_t, int32_t, uintptr_t, uintptr_t, uint8_t)>(LAYS.load(std::memory_order_acquire));
    if (there) return title(river, bed, stone, streams, fresh);
    // (Beast remembered dust where stone for good had lain, and lifted all beds: each bare bed gets its own stone home.)
    word(g_left_out, "one that was freed was to be put back, and the ones that stay were put there instead");
    for (int32_t b = 0; b < BEDS; b++)
        if (home[size_t(b)] != 0 && *reinterpret_cast<const volatile uintptr_t*>(river + FIRST_BED + 8 * size_t(b)) == 0)
            title(river, b, home[size_t(b)], streams, 0);
}

void lay_for_good(uintptr_t river, int32_t bed, uintptr_t stone, uint32_t streams) {
    if (stone != 0) {
        std::lock_guard on(g_lock);
        g_for_good.put(stone);
        // (Beast lays it only while river stands still.)
        if (bed >= 0 && bed < BEDS && *reinterpret_cast<const volatile int32_t*>(river + FLOWS) == 0) {
            const auto it = std::find_if(g_homes.begin(), g_homes.end(), [&](const Home& h) { return h.river == river && h.bed == bed; });
            if (it != g_homes.end()) it->stone = stone;
            else g_homes.push_back({river, bed, stone});
        }
    }
    reinterpret_cast<void (*)(uintptr_t, int32_t, uintptr_t, uint32_t)>(LAYS_FOR_GOOD.load(std::memory_order_acquire))(
        river, bed, stone, streams);
}

std::string put(uintptr_t base) {
    constexpr uint8_t LIFT_OLD[] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x83, 0xfa, 0x23, 0x7f, 0x79};
    constexpr uint8_t LAY_OLD[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x28, 0x83, 0xfa, 0x23, 0x7f, 0x6a};
    constexpr uint8_t GOOD_OLD[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x38, 0x83, 0xb9, 0xcc, 0x07};
    if (!place::same(base + LIFT, LIFT_OLD) || !place::same(base + LAY, LAY_OLD) || !place::same(base + LAY_FOR_GOOD, GOOD_OLD))
        return "not the code this is for";
    // (Who lies for good is known before anybody can grind it, and lifting is seen before laying back.)
    if (std::string why = place::detour(base + LAY_FOR_GOOD, place::Code(GOOD_OLD, 8), &lay_for_good, LAYS_FOR_GOOD); !why.empty())
        return why;
    if (std::string why = place::detour(base + LIFT, place::Code(LIFT_OLD, 6), &lift, LIFTS); !why.empty()) return why;
    return place::detour(base + LAY, place::Code(LAY_OLD, 5), &lay, LAYS);
}

}  // namespace

void install(uintptr_t base) {
    const std::string why = put(base);
    hle::log(why.empty() ? Level::Info : Level::Warn, TARGET,
             why.empty() ? std::string("sound effects: one that stays is never freed, one that was freed is not put back")
                         : std::format("sound effects: left as the title has them, not placed: {}", why));
}

}  // namespace vicious::app::soundbus
