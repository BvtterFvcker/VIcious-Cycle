// (Man picks other looks while beast runs. Three things go wrong then, all of beast's own making.
//
// Glow store: baskets for old glow are woven anew, with whatever lay in the reeds, and beast raises a stick "sweep them
// out". But who makes ready next beat lays that stick anew before anybody looks, he only cares if a waiting wall just
// went. So stick is raised one place on, where he looks for that wall: he finds one gone, and raises the right stick on
// his own.
//
// Glow of land: what no torch and no sun hits lives of glow gathered over a breath or two in rows of pots round the eye.
// Other stretcher picked, all painters start again, pots too are baked new and empty, though nothing they are baked by
// has changed: dark places go black till they fill. Pots that stand as they would be baked are left to stand.
//
// Trees: far tree gives way to a flat hide with a tree painted on it, at once, one and a half, twice as far, by how fine
// trees are wished. End of true tree does not move with it: with fine and finest it is gone before hide begins. No old
// cave goes that fine. Hide begins where tree ends, for all.
//
// Two wishes more, both asleep till asked. Tree and its hide blend over ten steps, not five (VICIOUS_LONG_TREES=1). And:
// how fine skins are fetched goes by how big a thing is on the small wall it is painted on; stretcher makes the wall
// bigger and eyes look for finer ones that nobody fetched. Beast has a number for that and then takes one in its place
// (VICIOUS_STREAM_SHARP=1: its number, two at most: that is one fineness more, four times the hides).)
#include "app/afterwish.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <string>

#include "app/place.h"
#include "core/steps.h"

namespace vicious::app::afterwish {
namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_afterwish";

uintptr_t g_base = 0;

template <class T>
T peek(uintptr_t rva) {
    return *reinterpret_cast<const volatile T*>(g_base + rva);
}

// Pots: who bakes them (fineness), what he reads of the row for it, how many in a list written once, how many rows of
// pots (read while baking, laid only after), first and last shelf.
constexpr uintptr_t BAKE = 0xcd'3b40, READS = 0xcd'3b72, FINENESS = 0x6b4'd760, LISTED = 0x842'0a54, POT_ROWS = 0x6b4'dd78;
constexpr uintptr_t SHELVES[] = {0x876'c7b0, 0x876'c6c0};
constexpr uintptr_t ROW = 0x100, GRAINS = 0xf0, DEEP = 0xf4, HOW_MANY = 0xf8;

struct Baked {
    int32_t fineness;
    uint32_t grains, rows, listed;
    uint8_t deep;
    bool operator==(const Baked&) const = default;
};

std::atomic<uintptr_t> BAKES{0};
std::mutex g_lock;
std::optional<Baked> g_stands;

void bake(int32_t fineness) {
    const auto beasts = reinterpret_cast<void (*)(int32_t)>(BAKES.load(std::memory_order_acquire));
    const int32_t at = std::clamp(fineness, 0, 3);
    const uintptr_t row = FINENESS + uintptr_t(at) * ROW;
    std::lock_guard on(g_lock);
    const Baked wished{at, peek<uint32_t>(row + GRAINS), peek<uint32_t>(row + HOW_MANY), peek<uint32_t>(LISTED),
                       peek<uint8_t>(row + DEEP)};
    if (g_stands == wished && peek<uint64_t>(SHELVES[0]) != 0 && peek<uint64_t>(SHELVES[1]) != 0) {
        hle::log(Level::Info, TARGET, "indirect light: the world's is kept, the change of settings did not concern it");
        return;
    }
    const uint32_t baked_by = peek<uint32_t>(POT_ROWS);
    beasts(fineness);
    // (Baked by old count of rows: next time they would come out other, so they do not count as standing.)
    g_stands = baked_by == wished.rows ? std::optional(wished) : std::nullopt;
}

// What eyes lean by under the stretcher, as beast has it (0 where wall is painted in full).
constexpr uintptr_t LEAN = 0x75b'3120;
float how_fine() { return std::clamp(std::exp2(-peek<float>(LEAN)), 1.0f, 2.0f); }

bool asked(const char* name) {
    const auto v = hle::env_trimmed(name);
    return v && *v == "1";
}

void said(std::string_view what, const std::string& why) {
    if (why.empty()) hle::log(Level::Info, TARGET, std::string(what));
    else hle::log(Level::Warn, TARGET, std::format("{}: left as the title has it, not placed: {}", what, why));
}

}  // namespace

void install(uintptr_t base) {
    constexpr uint8_t STICK_OLD[] = {0xc6, 0x05, 0x00, 0x47, 0x44, 0x01, 0x01};
    constexpr uint8_t STICK_NOW[] = {0xc6, 0x05, 0x01, 0x47, 0x44, 0x01, 0x01};
    constexpr uint8_t WALL_GONE[] = {0x38, 0x1d, 0xf5, 0x11, 0x92, 0x06};
    constexpr uint8_t BAKE_OLD[] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55};
    constexpr uint8_t READS_OLD[] = {0x8b, 0x90, 0xf0, 0x00, 0x00, 0x00, 0x8a, 0x88, 0xf4,
                                     0x00, 0x00, 0x00, 0x8b, 0x80, 0xf8, 0x00, 0x00, 0x00};
    // One, one, one and a half, two: all to one.
    constexpr uint8_t HIDES_OLD[] = {0, 0, 0x80, 0x3f, 0, 0, 0x80, 0x3f, 0, 0, 0xc0, 0x3f, 0, 0, 0, 0x40};
    constexpr uint8_t HIDES_NOW[] = {0, 0, 0x80, 0x3f, 0, 0, 0x80, 0x3f, 0, 0, 0x80, 0x3f, 0, 0, 0x80, 0x3f};
    g_base = base;
    const std::string other = "not the code this is for";
    if (core::step_asked("K6"))
        said("the light cache is cleared after a change of settings",
             place::same(base + 0x22'ccde, WALL_GONE) ? place::patch(base + 0x570'97d1, STICK_OLD, STICK_NOW) : other);
    if (core::step_asked("K7"))
        said("the world's indirect light stays through a change of settings that does not concern it",
             place::same(base + READS, READS_OLD) ? place::detour(base + BAKE, BAKE_OLD, &bake, BAKES) : other);
    if (core::step_asked("K5"))
        said("trees stay until their flat stand-ins are there, at every tree quality",
             place::patch(base + 0x620'34b8, HIDES_OLD, HIDES_NOW));
    if (asked("VICIOUS_LONG_TREES")) {
        constexpr uint8_t FIVE[] = {0xc4, 0xc1, 0x7a, 0x10, 0x87, 0x34, 0x03, 0x00, 0x00};
        constexpr uint8_t TEN[] = {0xc5, 0xfa, 0x10, 0x05, 0xf0, 0x5a, 0xbb, 0x02, 0x90};
        said("trees change from flat to full over 10 m (VICIOUS_LONG_TREES)", place::patch(base + 0x35a'40d8, FIVE, TEN));
    }
    if (asked("VICIOUS_STREAM_SHARP")) {
        constexpr uint8_t ONE[] = {0xc5, 0xfa, 0x10, 0x05, 0x44, 0xdf, 0x4a, 0x05};
        constexpr uint8_t LEANS[] = {0xc5, 0xfa, 0x10, 0x05, 0x38, 0xd1, 0x13, 0x05};
        // Put where to go in rax, go there; it comes back behind these eight by itself.
        std::array<uint8_t, 12> there{0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
        const auto at = reinterpret_cast<uint64_t>(&how_fine);
        std::memcpy(there.data() + 2, &at, sizeof at);
        said("streamed textures are as fine as the shown size asks for (VICIOUS_STREAM_SHARP)",
             place::same(base + 0x247'5fe0, LEANS) ? place::stub(base + 0xb1'8f8c, ONE, there) : other);
    }
}

}  // namespace vicious::app::afterwish
