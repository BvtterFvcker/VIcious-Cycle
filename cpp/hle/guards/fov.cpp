// Patch of window hole (wishes's `field_of_view` row; VICIOUS_FIELD_OF_VIEW at launch, factor such as 1.2).
//
// (Shaman who holds the eye picks one eye for the breath, all alone at his fire, then hands it round once: to
// painter, to him who hides what is behind rocks, to him who fetches far things, to stretcher. Eye used to be opened
// wider only at painter's, for two of thirty-two who ask: others counted with narrow one, and rims of all things
// shook. Now it is opened wider in shaman's own hand, just before he hands it round. Nobody hands it back to him, so
// it grows no wider by itself. Eyes of small talking stone, of still walls, of water skins are not in that hand and
// stay.) At 1 (the default) every eye goes through as it came.
//
// Factor one on ordinary window hole of 50 degrees; others widen by same limb of their painting's height (tangent of
// half hide angle), so that aiming and zooming hoard their proportion to it. Window hole of 20 degrees and less,
// scope's, hoards own, and one up to 30 limb of way.
// vehicle's view may have a factor of its own (VICIOUS_FIELD_OF_VIEW_DRIVING);
// Cutscene hoards big beast's framing. From one to other it trots in 0.15 s, in one breath where eye hacks.
//
// Head tribesman one too (VICIOUS_FIRST_PERSON_VIEW, degrees from flank to flank): big beast's 54 degrees high on
// foot, 84 across, and narrower seated; both widen by same ratio.
//
// Widest it knaps 75 degrees high (about 107 across at 16:9): wider, flat painting stretches toward cliffs till it
// seems to warp as eye turns. Window hole big beast knaps wider on own feet walked off as it. Stretcher handed patch
// of window hole smeared (cpp\gpu\present\dlss.cpp).
//
// Throw out narrower than 16:9 (16:10; app\screenshape.cpp) points at as much from flank to flank as 16:9 and more up
// hill and down hill: big beast hoards height, so big beast eye's grows by what shape taller.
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
#include "core/steps.h"
#include "game/settings.h"
#include "hle/common.h"
#include "hle/guards/guards.h"
#include "hle/input/input.h"

namespace vicious::hle::guards {
namespace {

constexpr std::string_view kTarget = "fov";

// Who hands eye round (eye in head hand), how he wakes, and in eye: how wide, how it told, 0x50 on.
constexpr uintptr_t HANDS_ROUND = 0xF51CB0;
constexpr uint8_t ENTRY[9] = {0x56, 0x57, 0x48, 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00};
constexpr uintptr_t HOW_WIDE = 0x50;
// Painter who is told how wide (push rsi; sub rsp, 30h), and where the two calls for big beast's eye come back to.
constexpr uintptr_t SETTER = 0x51D15D0;
constexpr uint8_t SETTER_ENTRY[5] = {0x56, 0x48, 0x83, 0xEC, 0x30};
constexpr uintptr_t CAMERA_CALLS[2] = {0x875B69, 0x875592};
constexpr float WIDEST = 75.0f;

uintptr_t base_at = 0;
uintptr_t original = 0;
std::atomic<float> factor{1.0f}, driving{0.0f};
std::atomic<bool> first_person{false};

constexpr float HALF_RADIANS = 3.14159265f / 360.0f;  // Half hide angle in degrees, as radians

// How much taller window hole of 50 degrees at factor `k`: tangents' ratio.
float taller(float k) { return std::tan(50.0f * k * HALF_RADIANS) / std::tan(50.0f * HALF_RADIANS); }

// Big beast's patch of window hole `fov` that much taller, no more than WIDEST (or big beast's own, where that
// wider).
float widened(float fov, float by) {
    by = 1.0f + (by - 1.0f) * std::clamp((fov - 20.0f) / 10.0f, 0.0f, 1.0f);
    if (by == 1.0f) return fov;
    return std::min(std::atan(std::tan(fov * HALF_RADIANS) * by) / HALF_RADIANS, std::max(fov, WIDEST));
}

// Way from one factor to other. (big beast eye's shouts wander in from one hunter.)
struct Ease {
    float now = 1.0f, last_fov = 0.0f;
    uint64_t at = 0;
    // At `ms`, toward `goal`, with big beast's window hole at `fov`.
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
        // How much taller than big-beast own on foot one grunted for for; 0: big beast's.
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

// (Wall not as mammoth long as sixteen to nine: eye cracks up and down till it spies as far to both flanks as on that
// one.)
float in_shape(float fov) {
    constexpr float WIDE = 16.0f / 9.0f;
    static const float shape = [] {
        uint32_t w = 0, h = 0;
        if (vicious_hle_options_output_size(&w, &h) == 0 || h == 0 || !game::settings::own_shape(w, h)) return WIDE;
        const float own = float(w) / float(h);
        log(Level::Info, kTarget, "screen shape: the game camera draws " + std::to_string(own) + " wide to 1 high");
        return own;
    }();
    if (!(shape > 0.5f) || shape >= WIDE) return fov;
    return std::atan(std::tan(fov * HALF_RADIANS) * WIDE / shape) / HALF_RADIANS;
}

// In shaman's plant.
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

// (At painter's: trail leaps here, so cave it comes back to is big beast's own.)
using Setter = void (*)(uintptr_t, float, float, float, float, uint64_t);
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

// VICIOUS_STEP_L1=1: in shaman's own hand, before he hands it round.
uint64_t hand_round(uintptr_t eye) {
    float& wide = *reinterpret_cast<float*>(eye + HOW_WIDE);
    const float own = wide;
    wide = in_shape(widened(own, ease.step(GetTickCount64(), goal(), own)));
    vicious_gpu_dlss_fov_widened(own, wide);
    static bool said = false;
    if (wide != own && !said) {
        said = true;
        log(Level::Info, kTarget, "field of view: " + std::to_string(own) + " degrees high handed on as " + std::to_string(wide));
    }
    scene_detail_frame(base_at);
    return reinterpret_cast<uint64_t (*)(uintptr_t)>(original)(eye);
}

}  // Namespace

void field_of_view_set(double k) {
    factor.store(std::isfinite(k) ? float(std::clamp(k, 0.5, 2.0)) : 1.0f, std::memory_order_relaxed);
}

void field_of_view_driving_set(double k) {
    driving.store(std::isfinite(k) && k != 0.0 ? float(std::clamp(k, 0.5, 2.0)) : 0.0f, std::memory_order_relaxed);
}

void field_of_view_install(uintptr_t base, size_t size, bool known_build) {
    const bool in_hand = core::step_asked("L1");
    const uintptr_t place = in_hand ? HANDS_ROUND : SETTER;
    const uint8_t* const entry = in_hand ? ENTRY : SETTER_ENTRY;
    const size_t entry_size = in_hand ? sizeof ENTRY : sizeof SETTER_ENTRY;
    if (!known_build || size < place + entry_size || std::memcmp(reinterpret_cast<const void*>(base + place), entry, entry_size) != 0) {
        log(Level::Warn, kTarget,
            "field of view: not a build the hook knows; nothing placed, the field of view row does nothing");
        return;
    }
    base_at = base;
    uintptr_t value = 0;
    const int32_t code = vicious_loader_detour(base + place, entry, entry_size, nullptr, 0,
                                               in_hand ? reinterpret_cast<uintptr_t>(&hand_round) : reinterpret_cast<uintptr_t>(&setter),
                                               &original, &value);
    if (code != 0) {
        log(Level::Warn, kTarget, "field of view: the camera's place at title+" + hex(place) +
                                      " not detoured: " + detour_error_text(code, value));
        return;
    }
    log(Level::Info, kTarget,
        std::string("field of view: the game camera's ") + (in_hand ? "hand-over" : "view setter") + " detoured; " +
            std::to_string(int(std::lround(factor.load() * 100))) +
            "% of its own (the settings' row; at once, at most " + std::to_string(int(WIDEST)) + " degrees high)");
}

}  // Namespace vicious::hle::guards

extern "C" void vicious_hle_first_person(int32_t on) { vicious::hle::guards::first_person.store(on != 0, std::memory_order_relaxed); }
