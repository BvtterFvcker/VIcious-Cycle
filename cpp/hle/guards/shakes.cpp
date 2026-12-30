// The camera's shakes, as strong as asked (the settings' `camera_shake` row,
// VICIOUS_CAMERA_SHAKE at the launch: a part of the game's own, 0 for none).
//
// (All earth-shakes walk one narrow path to eye. Stand there, make small. Two old posts gone: some shakes
// went round them. Pad's growl on same path gets small too. Cutscene: hands off.)
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>

#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/guards/guards.h"
#include "hle/input/input.h"

namespace vicious::hle::guards {
namespace {

constexpr std::string_view kTarget = "shakes";

// (Narrow path: shake, frame, how much.)
constexpr uintptr_t APPLY = 0x73'7ED0;
constexpr uint8_t APPLY_ENTRY[5] = {0x41, 0x56, 0x56, 0x57, 0x55};

std::atomic<float> part{1.0f};
uintptr_t original = 0;

float of(float strength) {
    const float k = part.load(std::memory_order_relaxed);
    return k == 1.0f || input::skipgate::cutscene() ? strength : strength * k;
}

using Apply = void (*)(uintptr_t, uintptr_t, float);

// (Hands off shake after: done ones are eaten inside.)
void apply(uintptr_t shake, uintptr_t frame, float much) { reinterpret_cast<Apply>(original)(shake, frame, of(much)); }

}  // namespace

void camera_shake_set(double k) {
    part.store(std::isfinite(k) ? float(std::clamp(k, 0.0, 1.0)) : 1.0f, std::memory_order_relaxed);
}

void camera_shake_install(uintptr_t base, size_t size, bool known_build) {
    if (!known_build || size < APPLY + sizeof APPLY_ENTRY ||
        std::memcmp(reinterpret_cast<const void*>(base + APPLY), APPLY_ENTRY, sizeof APPLY_ENTRY) != 0) {
        log(Level::Warn, kTarget, "camera shake: not a build the hook knows; nothing placed, the camera shake row does nothing");
        return;
    }
    uintptr_t value = 0;
    if (const int32_t code = vicious_loader_detour(base + APPLY, APPLY_ENTRY, sizeof APPLY_ENTRY, nullptr, 0,
                                                   reinterpret_cast<uintptr_t>(&apply), &original, &value);
        code != 0) {
        log(Level::Warn, kTarget, "camera shake: not hooked: " + detour_error_text(code, value));
        return;
    }
    log(Level::Info, kTarget, "camera shake: hooked; " + std::to_string(int(std::lround(part.load() * 100))) + "% of the game's own (the settings' row, for each shake from then on)");
}

}  // namespace vicious::hle::guards
