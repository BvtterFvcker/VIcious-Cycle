// (When it rains, somebody looks at land from above and scratches how far down it is. Later somebody else makes hills of
// that: roof and floor of the look are needed to know what "far" is. Look itself is handed on with its beat, roof and floor
// are not: he reads them where next beat may stand already, all hills are wrong for one beat, mist on ground jumps. So roof
// and floor are taken along with the look, and he reads those. Before first look there is nothing to take: then as beast
// has it.)
#include "app/rainheights.h"

#include <atomic>
#include <cstring>
#include <format>
#include <iterator>
#include <string>

#include "app/place.h"
#include "bridge/hle.h"

namespace vicious::app::rainheights {
namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_rainheights";
// Look taken over, in it copy of the look; who has roof and floor (one behind other), and two who ask him.
constexpr uintptr_t LOOK = 0x200'e050, COPIES = 0x200'e0bb, KEEPER = 0x11a'9430;
constexpr size_t ROOF = 0xf50;
constexpr uint8_t LOOK_OLD[] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x38};
constexpr uint8_t COPIES_OLD[] = {0x48, 0x81, 0xc6, 0xc0, 0x07, 0x00, 0x00, 0x41, 0xb8, 0x30, 0x07, 0x00, 0x00};
struct Asks {
    uintptr_t rva;
    uint8_t bytes[5];
    uint8_t then[8];
};
constexpr Asks ASKS[] = {
    {0x359'defd, {0xe8, 0x2e, 0xb5, 0xc0, 0xfd}, {0xc5, 0xfa, 0x10, 0x80, 0x50, 0x0f, 0x00, 0x00}},
    {0x359'df10, {0xe8, 0x1b, 0xb5, 0xc0, 0xfd}, {0xc5, 0xfa, 0x10, 0x80, 0x54, 0x0f, 0x00, 0x00}},
};

uintptr_t g_base = 0;
std::atomic<uintptr_t> LOOKS{0};
// Both in one word: never one of this beat and other of next.
std::atomic<uint64_t> g_roof_floor{0};
std::atomic<bool> g_taken{false};

uint64_t look(uint8_t* keeper) {
    const uint64_t done = reinterpret_cast<uint64_t (*)(uint8_t*)>(LOOKS.load(std::memory_order_acquire))(keeper);
    if (keeper) {
        uint64_t both;
        std::memcpy(&both, keeper + ROOF, sizeof both);
        g_roof_floor.store(both, std::memory_order_relaxed);
        g_taken.store(true, std::memory_order_release);
    }
    return done;
}

// (He reads at ROOF behind what he is given.)
uintptr_t keeper() {
    if (g_taken.load(std::memory_order_acquire)) return reinterpret_cast<uintptr_t>(&g_roof_floor) - ROOF;
    return reinterpret_cast<uintptr_t (*)()>(g_base + KEEPER)();
}

}  // namespace

void install(uintptr_t base) {
    g_base = base;
    std::string why = place::same(base + COPIES, COPIES_OLD) ? "" : "not the code this is for";
    for (const Asks& a : ASKS)
        if (!place::same(base + a.rva + sizeof a.bytes, a.then) || !place::same(base + a.rva, a.bytes)) why = "not the code this is for";
    if (why.empty()) why = place::detour(base + LOOK, LOOK_OLD, &look, LOOKS);
    for (size_t k = 0; k < std::size(ASKS) && why.empty(); ++k) why = place::call(base, ASKS[k], &keeper);
    hle::log(why.empty() ? Level::Info : Level::Warn, TARGET,
             why.empty() ? std::string("rain: the map of heights is read with its own frame's top and bottom")
                         : std::format("rain: the map of heights may be read with the next frame's top and bottom, not placed: {}", why));
}

}  // namespace vicious::app::rainheights
