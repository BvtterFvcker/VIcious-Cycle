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
// The factor is the one on an ordinary view of 50 degrees; the others widen by
// the same part of their picture's height (the tangent of the half angle), so
// that aiming and zooming keep their proportion to it. A view of 20 degrees
// and less, a scope's, keeps its own, and one up to 30 a part of the way. A
// vehicle's view may have a factor of its own (VICIOUS_FIELD_OF_VIEW_DRIVING);
// a cutscene keeps the game's framing. From one to another it goes in 0.15 s,
// at once where the camera cuts.
//
// First person may have one too (VICIOUS_FIRST_PERSON_VIEW, degrees from side
// to side): the title's is 54 degrees high on foot, 84 across, and narrower
// seated; both widen by the same ratio.
//
// The widest it makes is 75 degrees high (about 107 across at 16:9): wider, a
// flat picture stretches toward its edges until it seems to warp as the
// camera turns. A view the game makes wider by itself is left as it is.
// The upscaler is handed the field of view drawn (cpp\gpu\present\dlss.cpp).
//
// An output narrower than 16:9 (16:10; app\screenshape.cpp) shows as much from
// side to side as 16:9 does and more above and below: the title keeps the
// height, so the game camera's grows by what the shape is taller.
#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

#include "bridge/gpupresent.h"
#include "bridge/hle.h"
#include "bridge/loader.h"
#include "game/settings.h"
#include "hle/common.h"
#include "hle/guards/guards.h"
#include "hle/input/input.h"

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
std::atomic<float> factor{1.0f}, driving{0.0f};
std::atomic<bool> first_person{false};

using Setter = void (*)(uintptr_t, float, float, float, float, uint64_t);

constexpr float HALF_RADIANS = 3.14159265f / 360.0f;  // half an angle in degrees, as radians

// How much taller a view of 50 degrees is at factor `k`: the tangents' ratio.
float taller(float k) { return std::tan(50.0f * k * HALF_RADIANS) / std::tan(50.0f * HALF_RADIANS); }

// The game's field of view `fov` that much taller, at most WIDEST (or the
// game's own, where that is wider).
float widened(float fov, float by) {
    by = 1.0f + (by - 1.0f) * std::clamp((fov - 20.0f) / 10.0f, 0.0f, 1.0f);
    if (by == 1.0f) return fov;
    return std::min(std::atan(std::tan(fov * HALF_RADIANS) * by) / HALF_RADIANS, std::max(fov, WIDEST));
}

// The way from one factor to another. (The game camera's calls come from one
// thread.)
struct Ease {
    float now = 1.0f, last_fov = 0.0f;
    uint64_t at = 0;
    // At `ms`, toward `goal`, with the title's view at `fov`.
    float step(uint64_t ms, float goal, float fov) {
        const bool cut = at == 0 || ms - at > 250 || std::abs(fov - last_fov) > 5.0f;
        const float left = cut ? 0.0f : std::exp(-float(ms - at) / 50.0f);
        now = goal + (now - goal) * left;
        if (std::abs(now - goal) < 1e-3f) now = goal;
        at = ms;
        last_fov = fov;
        return now;
    }
} ease;

float goal() {
    const float foot = factor.load(std::memory_order_relaxed), wheel = driving.load(std::memory_order_relaxed);
    if (first_person.load(std::memory_order_relaxed)) {
        // How much taller than the title's own on foot the one asked for is; 0: the title's.
        static const float own = [] {
            const float across = float(std::atof(env_trimmed("VICIOUS_FIRST_PERSON_VIEW").value_or("").c_str()));
            return across >= 60.0f && across <= 120.0f ? std::tan(across * HALF_RADIANS) * 9.0f / 16.0f / std::tan(54.0f * HALF_RADIANS) : 0.0f;
        }();
        if (own != 0.0f) return input::skipgate::cutscene() ? 1.0f : own;
    }
    if (foot == 1.0f && (wheel == 0.0f || wheel == 1.0f)) return 1.0f;
    if (input::skipgate::cutscene()) return 1.0f;
    const bool seated = wheel != 0.0f && wheel != foot && input::look::seat_at(base_at) != input::look::Seat::None;
    return taller(seated ? wheel : foot);
}

// The game camera's field of view `fov` in a picture of shape `aspect`, in an
// output that is not 16:9.
float in_shape(float fov, float aspect) {
    static const bool own = [] {
        uint32_t w = 0, h = 0;
        return vicious_hle_options_output_size(&w, &h) != 0 && game::settings::own_shape(w, h);
    }();
    if (!own) return fov;
    static float said = 0.0f;
    if (std::abs(aspect - said) > 0.005f) {
        said = aspect;
        log(Level::Info, kTarget, "screen shape: the game camera draws " + std::to_string(aspect) + " wide to 1 high");
    }
    constexpr float WIDE = 16.0f / 9.0f;
    if (!(aspect > 0.5f) || aspect >= WIDE) return fov;
    return std::atan(std::tan(fov * HALF_RADIANS) * WIDE / aspect) / HALF_RADIANS;
}

// In place of the setter: the detour jumps here, so the return address is
// the title's call site.
void setter(uintptr_t view, float fov, float aspect, float near_plane, float far_plane, uint64_t flag) {
    const uintptr_t site = reinterpret_cast<uintptr_t>(_ReturnAddress()) - base_at;
    float used = fov;
    if (site == CAMERA_CALLS[0] || site == CAMERA_CALLS[1]) {
        used = in_shape(widened(fov, ease.step(GetTickCount64(), goal(), fov)), aspect);
        vicious_gpu_dlss_fov_widened(fov, used);
        scene_detail_frame(base_at);
    }
    reinterpret_cast<Setter>(original)(view, used, aspect, near_plane, far_plane, flag);
}

}  // namespace

void field_of_view_set(double k) {
    factor.store(std::isfinite(k) ? float(std::clamp(k, 0.5, 2.0)) : 1.0f, std::memory_order_relaxed);
}

void field_of_view_driving_set(double k) {
    driving.store(std::isfinite(k) && k != 0.0 ? float(std::clamp(k, 0.5, 2.0)) : 0.0f, std::memory_order_relaxed);
}

void field_of_view_install(uintptr_t base, size_t size, bool known_build) {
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

extern "C" void vicious_hle_first_person(int32_t on) { vicious::hle::guards::first_person.store(on != 0, std::memory_order_relaxed); }
