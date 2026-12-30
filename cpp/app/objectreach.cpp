// The object distance the settings ask for, kept over a load.
//
// The title takes the distance (how far objects keep their detailed models)
// out of its settings when they are applied (title+0x2243612) and then sets up
// its detail levels at each load (title+0x1df5040), which puts 1.0 back in its
// place: a preset's or a player's own distance was gone before the world stood.
// Right after that set-up the asked one is written again, only over the exact
// 1.0 the title left there; the 0.0 of a world being taken down stays.
#include "app/objectreach.h"

#include <cstring>
#include <string>

#include "app/place.h"
#include "bridge/hle.h"
#include "hle/common.h"

namespace vicious::app::objectreach {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_objectreach";

constexpr uintptr_t SET_UP = 0x1DF'5040, DISTANCE = 0xA15'E200;
constexpr uintptr_t CALLED_AT = 0x5BF'D96A;
constexpr uint8_t CALL[5] = {0xE8, 0xD1, 0x76, 0x1F, 0xFC};
// sub rsp, 28h; vbroadcastss xmm0, 1.0; vmovups [the distance], xmm0.
constexpr uint8_t SET_UP_CODE[21] = {0x48, 0x83, 0xEC, 0x28, 0xC4, 0xE2, 0x79, 0x18, 0x05, 0x8B, 0x1E,
                                     0x1D, 0x04, 0xC5, 0xF8, 0x11, 0x05, 0xAB, 0x91, 0x36, 0x08};
static_assert(SET_UP + 21 + 0x083691AB == DISTANCE);

uintptr_t BASE = 0;

void set_up() {
    reinterpret_cast<void (*)()>(BASE + SET_UP)();
    const float asked = vicious_hle_options_object_distance();
    volatile float& now = *reinterpret_cast<volatile float*>(BASE + DISTANCE);
    if (now != 1.0f || asked == 1.0f || !(asked > 0.0f && asked <= 4.0f)) return;
    now = asked;
    char text[96];
    std::snprintf(text, sizeof text, "object distance: %.2f of the title's own, written again after its set-up", asked);
    hle::log(Level::Info, TARGET, text);
}

}  // namespace

void install(uintptr_t base) {
    BASE = base;
    std::string why;
    if (std::memcmp(reinterpret_cast<const void*>(base + SET_UP), SET_UP_CODE, sizeof SET_UP_CODE) != 0)
        why = "the title's code is not the known one";
    else
        why = place::call(base + CALLED_AT, CALL, &set_up);
    if (!why.empty()) hle::log(Level::Warn, TARGET, "object distance: a load puts the title's own back: " + why);
}

}  // namespace vicious::app::objectreach
