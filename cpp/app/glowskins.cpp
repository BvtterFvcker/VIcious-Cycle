// (Things that glow, a cart looked at with the eye that knows, path of a thrown stone, are painted into two skins as small
// as the hunting ground is painted; last hand over the big wall looks at two others as big as wall. Small cave with beast's
// own stretcher: stretcher makes the two big ones itself, but whoever ties skins for it asks "is wall bigger than ground?",
// hears yes and ties two small scraps in their place. So big ones hold what lay there before, and stretcher paints far over
// the rim of the scraps.
//
// Now, for that one tying, answer is no: stretcher paints into the big ones. After it, where small ones are kept for next
// beat, scraps are filled as they were meant to be, kept, and the big ones handed on as things to look at. Big cave paints
// ground and wall alike and has none of this.)
#include "app/glowskins.h"

#include <atomic>
#include <cstddef>
#include <format>
#include <string>

#include "app/place.h"

namespace vicious::app::glowskins {
namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_glowskins";

struct Code {
    uintptr_t rva;
    uint8_t bytes[12];
    size_t n;
};
// Who ties, is wall bigger, who keeps for next beat, his helper, who sends hunters (kind, across, down), is it small cave.
constexpr Code TIES = {0x1275c30, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x30}, 11};
constexpr Code BIGGER = {0x575a620, {0x8b, 0x05, 0xd2, 0x46, 0x2a, 0x04, 0x8b, 0x0d, 0x30, 0x1f, 0x88, 0x03}, 12};
constexpr Code KEEPS = {0x28f1360, {0x48, 0x83, 0xec, 0x28, 0x80, 0x79, 0x3e, 0x00}, 8};
constexpr Code HELPS = {0x28f13a0, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x38}, 9};
constexpr Code SENDS = {0x28f1790, {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x28, 0x89, 0xd3}, 10};
constexpr Code SMALL_CAVE = {0x75140, {0x48, 0x83, 0xec, 0x28, 0x8b, 0x0d, 0xe2, 0x39, 0xd9, 0x06}, 10};
struct Call {
    uintptr_t rva;
    uint8_t bytes[5];
};
// Stretcher has skins tied; in there the asking; stretcher has them kept; helper's asking.
constexpr Call TIED = {0x28f356b, {0xe8, 0xc0, 0x26, 0x98, 0xfe}};
constexpr Call TIED_ASKS = {0x12762b8, {0xe8, 0x63, 0x43, 0x4e, 0x04}};
constexpr Call KEPT = {0x28f3b30, {0xe8, 0x2b, 0xd8, 0xff, 0xff}};
constexpr Call HELPER_ASKS = {0x28f13e0, {0xe8, 0x3b, 0x92, 0xe6, 0x02}};
// How ground is painted across and down, and two skins kept from last beat.
constexpr uintptr_t ACROSS = 0x7b993b4, DOWN = 0x7b993b8, KEPT_SKINS[] = {0x7b993f0, 0x7b99400};
// In what stretcher is given: starts anew, something glows, and the big skins in their four ways.
constexpr size_t ANEW = 0x3e, GLOWS = 0x60, BIG[] = {0x70, 0x78, 0x88, 0x90};
constexpr uint32_t GLOW_HUNTERS = 3;

uintptr_t g_base = 0;
thread_local bool t_say_no = false, t_tied_big = false;
std::atomic<bool> g_filled{false}, g_lacks{false};

// Echo no while this lives.
struct SayNo {
    SayNo() { t_say_no = true; }
    ~SayNo() { t_say_no = false; }
};

template <class R, class... A>
R beasts(const Code& what, A... a) {
    return reinterpret_cast<R (*)(A...)>(g_base + what.rva)(a...);
}
template <class T>
T peek(uintptr_t at) {
    return *reinterpret_cast<const volatile T*>(at);
}

uint8_t is_bigger() { return t_say_no ? 0 : beasts<uint8_t>(BIGGER); }

bool all_there(uintptr_t given) {
    for (const size_t k : BIG)
        if (peek<uint64_t>(given + k) == 0) return false;
    for (const uintptr_t k : KEPT_SKINS)
        if (peek<uint64_t>(g_base + k) == 0) return false;
    return peek<uint32_t>(g_base + ACROSS) != 0 && peek<uint32_t>(g_base + DOWN) != 0;
}

void tie(uintptr_t given) {
    const bool wanted = given != 0 && beasts<uint8_t>(SMALL_CAVE) != 0 && beasts<uint8_t>(BIGGER) != 0;
    t_tied_big = wanted && all_there(given);
    if (t_tied_big) {
        const SayNo no;
        return beasts<void>(TIES, given);
    }
    if (wanted && !g_lacks.exchange(true)) hle::log(Level::Info, TARGET, "highlight masks: a target is missing in this frame; it stays as the title has it");
    beasts<void>(TIES, given);
}

void keep(uintptr_t given) {
    if (!t_tied_big) return beasts<void>(KEEPS, given);
    t_tied_big = false;
    if (peek<uint8_t>(given + ANEW) == 0 && peek<uint8_t>(given + GLOWS) == 1) {
        beasts<void>(TIES, given);  // small ones this time
        beasts<void>(SENDS, GLOW_HUNTERS, peek<uint32_t>(g_base + ACROSS), peek<uint32_t>(g_base + DOWN));
        beasts<void>(KEEPS, given);
        if (!g_filled.load(std::memory_order_relaxed) && !g_filled.exchange(true))
            hle::log(Level::Info, TARGET, "highlight masks: the first one is written at the shown size");
    }
    const SayNo no;
    beasts<void>(HELPS, given);
}

}  // namespace

void install(uintptr_t base) {
    g_base = base;
    std::string why;
    for (const Code* c : {&TIES, &BIGGER, &KEEPS, &HELPS, &SENDS, &SMALL_CAVE})
        if (!place::same(base + c->rva, place::Code(c->bytes, c->n))) why = std::format("other code at title+{:#x}", c->rva);
    for (const Call* c : {&TIED, &TIED_ASKS, &KEPT, &HELPER_ASKS})
        if (!place::same(base + c->rva, c->bytes)) why = std::format("other code at title+{:#x}", c->rva);
    if (why.empty()) why = place::call(base, TIED_ASKS, &is_bigger);
    if (why.empty()) why = place::call(base, HELPER_ASKS, &is_bigger);
    if (why.empty()) why = place::call(base, KEPT, &keep);
    if (why.empty()) why = place::call(base, TIED, &tie);
    hle::log(why.empty() ? Level::Info : Level::Warn, TARGET,
             why.empty() ? std::string("highlight masks: placed; under the game's own upscaler they are written at the shown size")
                         : std::format("highlight masks: as the title has them under its own upscaler, not placed: {}", why));
}

}  // namespace vicious::app::glowskins
