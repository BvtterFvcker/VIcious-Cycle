// The field of view (the settings' `field_of_view` row; VICIOUS_FIELD_OF_VIEW
// at the launch, a factor such as 1.2).
//
// The title sets every perspective view through one function (title+0x51D15D0):
// (view, vertical field of view in degrees, aspect, near, far, flag). It keeps
// the four values in the view, the record the upscaler and frame generation
// read, and builds the projection from them, so a field of view widened on
// the way in is the one the whole frame draws, culls and generates frames
// with. Only the game camera's two calls of it are widened, told apart by
// where they return to; the phone camera, menus, mirrors and the rest keep
// their own. At 1 (the default) every call goes through as it came.
//
// The widest it makes is 75 degrees high (about 107 across at 16:9): wider, a
// flat picture stretches toward its edges until it seems to warp as the
// camera turns. A view the game makes wider by itself is left as it is.
// The upscaler is handed the field of view drawn (cpp\gpu\present\dlss.cpp).
//
// VICIOUS_FIELD_OF_VIEW_HOOK=0: nothing is placed (the row then does nothing).
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>

#include "bridge/gpupresent.h"
#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/guards/guards.h"

namespace vicious::hle::guards {
namespace {

constexpr std::string_view kTarget = "fov";

// Build b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93: the
// setter and its first instructions (push rsi; sub rsp, 30h), and where the
// game camera's two calls of it return (its view's two paths; they carry the
// camera's own field of view as it follows aiming, driving and cutscenes).
constexpr uintptr_t SETTER = 0x51D15D0;
constexpr uint8_t ENTRY[5] = {0x56, 0x48, 0x83, 0xEC, 0x30};
constexpr uintptr_t CAMERA_CALLS[2] = {0x875B69, 0x875592};
constexpr float WIDEST = 75.0f;

uintptr_t base_at = 0;
uintptr_t original = 0;
std::atomic<float> factor{1.0f};

using Setter = void (*)(uintptr_t, float, float, float, float, uint64_t);

// The game's field of view `fov` times `k`, 5 degrees at least and at most
// WIDEST (or the game's own, where that is wider).
float widened(float fov, float k) { return k == 1.0f ? fov : std::clamp(fov * k, 5.0f, std::max(fov, WIDEST)); }

// In place of the setter: the detour jumps here, so the return address is
// the title's call site.
void setter(uintptr_t view, float fov, float aspect, float near_plane, float far_plane, uint64_t flag) {
    const uintptr_t site = reinterpret_cast<uintptr_t>(_ReturnAddress()) - base_at;
    float used = fov;
    if (site == CAMERA_CALLS[0] || site == CAMERA_CALLS[1]) {
        used = widened(fov, factor.load(std::memory_order_relaxed));
        vicious_gpu_dlss_fov_widened(fov, used);
    }
    reinterpret_cast<Setter>(original)(view, used, aspect, near_plane, far_plane, flag);
}

}  // namespace

void field_of_view_set(double k) {
    factor.store(std::isfinite(k) ? float(std::clamp(k, 0.5, 2.0)) : 1.0f, std::memory_order_relaxed);
}

void field_of_view_install(uintptr_t base, size_t size, bool known_build) {
    const auto raw = env_raw("VICIOUS_FIELD_OF_VIEW_HOOK");
    if (raw && trimmed_copy(*raw) == "0") {
        log(Level::Info, kTarget, "field of view (VICIOUS_FIELD_OF_VIEW_HOOK=0): off; the field of view row does nothing");
        return;
    }
    if (!known_build || size < SETTER + sizeof ENTRY ||
        std::memcmp(reinterpret_cast<const void*>(base + SETTER), ENTRY, sizeof ENTRY) != 0) {
        log(Level::Warn, kTarget,
            "field of view: not a build the hook knows; nothing placed, the field of view row does nothing");
        return;
    }
    base_at = base;
    uintptr_t value = 0;
    const int32_t code = vicious_loader_detour(base + SETTER, ENTRY, sizeof ENTRY, nullptr, 0,
                                               reinterpret_cast<uintptr_t>(&setter), &original, &value);
    if (code != 0) {
        log(Level::Warn, kTarget, "field of view: the view setter at title+" + hex(SETTER) +
                                      " not detoured: " + detour_error_text(code, value));
        return;
    }
    log(Level::Info, kTarget,
        "field of view: the game camera's view setter detoured; " +
            std::to_string(int(std::lround(factor.load() * 100))) +
            "% of its own (the settings' row; at once, at most " + std::to_string(int(WIDEST)) + " degrees high)");
}

}  // namespace vicious::hle::guards
