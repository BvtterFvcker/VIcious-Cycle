// The title's screen effects that can be left out: the vignette, the film
// grain, the lens flares and the chromatic aberration (the settings'
// `vignette`, `film_grain`, `lens_flare` and `chromatic_aberration` rows;
// VICIOUS_VIGNETTE, VICIOUS_FILM_GRAIN, VICIOUS_LENS_FLARE and
// VICIOUS_CHROMATIC_ABERRATION at the launch, 0 or off to leave one out).
//
// Once a frame the title builds its post-processing settings from the
// frame's time-of-day values (one f32 a variable, by the variable's index,
// at title+0xab48d40) and the vignettes asked for that frame (aiming,
// moving fast). The one call that builds them (title+0x162dda4, a call to
// title+0x162ddb0) goes through a thunk: with an effect off, its values are
// set to the ones that do nothing before the call, and put back when the
// call returns, so nothing else the title does with them changes. No shader
// is touched: a change shows at the next frame.
//
// Made to do nothing:
// - the vignette: postfx_vignette_intensity 0, the four entries of both
//   tables of asked-for vignettes not enabled and of strength 0, and the
//   screen gradient (the darkened top, bottom and sides) white, its default;
// - the film grain: postfx_noise 0, its default where no time of day gives
//   it one;
// - the lens flares: postfx_lens_flares_intensity 0;
// - the chromatic aberration: chrom_aberration_coeff and
//   chrom_aberration_coeff2 0, the colour fringes' two strengths (the lens
//   distortion beside them, lens_dist_coeff and lens_dist_cube_coeff, is
//   left as it is). Their places, 0x336 and 0x337, are their entries in the
//   title's table of variable names (one 0x18-byte entry each, by the name's
//   hash), the same table that puts postfx_noise at 0x28f.
#include <algorithm>
#include <atomic>
#include <cstring>
#include <iterator>
#include <string>

#include "hle/guards/guards.h"

namespace vicious::hle::guards {
namespace {

constexpr std::string_view kTarget = "screenfx";

constexpr size_t CALL_SITE = 0x162dda4;  // call title+0x162ddb0
constexpr size_t BUILDER = 0x162ddb0;
// The frame's values, one f32 a variable, by the variable's index.
constexpr size_t VALUES = 0xab48d40;
// The vignettes asked for: two tables, each of four entries of 0x40 bytes
// from +0x10; an entry's +0x18 (u64) says whether it is enabled, its +0x30
// (f32) is its strength.
constexpr size_t VIGNETTE_TABLES[2] = {0x7659a80, 0x7659b90};
constexpr size_t VIGNETTE_TABLE_BYTES = 0x110;

// Variables as the first index, how many, the value that does nothing.
struct Neutral {
    size_t first;
    size_t count;
    float to;
};

constexpr Neutral VIGNETTE[] = {
    {0x2e5, 1, 0.0f},  // postfx_vignette_intensity
    {0x2af, 9, 1.0f},  // the gradient from top to bottom: its colours,
    {0x2bb, 6, 1.0f},  // and their factors
    {0x2c5, 9, 1.0f},  // the gradient from side to side: its colours,
    {0x2d1, 6, 1.0f},  // and their factors
};
constexpr Neutral FILM_GRAIN[] = {{0x28f, 1, 0.0f}};   // postfx_noise
constexpr Neutral LENS_FLARE[] = {{0x33c, 1, 0.0f}};   // postfx_lens_flares_intensity
constexpr Neutral CHROMATIC[] = {{0x336, 2, 0.0f}};    // chrom_aberration_coeff, chrom_aberration_coeff2
// The highest index any of them writes, plus one.
constexpr size_t VALUE_COUNT = 0x33d;
// Every value they write at once: 31 + 1 + 1 + 2.
constexpr size_t MOST_SAVED = 35;
constexpr size_t EFFECTS = 4;

constexpr const char* NAMES[EFFECTS] = {"vignette", "film grain", "lens flare", "chromatic aberration"};

std::atomic<bool> off[EFFECTS] = {false, false, false, false};
std::atomic<uintptr_t> image_base{0};
std::atomic<uintptr_t> return_stub{0};
std::atomic<bool> said_first{false};

// While the builder runs on this thread: what to put back when it returns.
struct UnderWay {
    bool active;
    uint64_t back;
    size_t saved_n;
    size_t saved_index[MOST_SAVED];
    float saved_value[MOST_SAVED];
    bool vignettes;
    uint64_t enabled_were[2][4];
    float strength_were[2][4];
};
thread_local UnderWay under_way{};

void neutralise(float* values, const Neutral* list, size_t n, UnderWay& u) {
    for (size_t k = 0; k < n; ++k)
        for (size_t i = list[k].first; i < list[k].first + list[k].count && u.saved_n < MOST_SAVED; ++i) {
            u.saved_index[u.saved_n] = i;
            u.saved_value[u.saved_n] = values[i];
            ++u.saved_n;
            values[i] = list[k].to;
        }
}

void drop_vignettes(uintptr_t base, UnderWay& u) {
    for (size_t t = 0; t < 2; ++t)
        for (size_t n = 0; n < 4; ++n) {
            auto* entry = reinterpret_cast<uint8_t*>(base + VIGNETTE_TABLES[t] + 0x10 + n * 0x40);
            std::memcpy(&u.enabled_were[t][n], entry + 0x18, 8);
            std::memcpy(&u.strength_were[t][n], entry + 0x30, 4);
            const uint64_t none = 0;
            const float zero = 0.0f;
            std::memcpy(entry + 0x18, &none, 8);
            std::memcpy(entry + 0x30, &zero, 4);
        }
    u.vignettes = true;
}

void restore_vignettes(uintptr_t base, UnderWay& u) {
    for (size_t t = 0; t < 2; ++t)
        for (size_t n = 0; n < 4; ++n) {
            auto* entry = reinterpret_cast<uint8_t*>(base + VIGNETTE_TABLES[t] + 0x10 + n * 0x40);
            std::memcpy(entry + 0x18, &u.enabled_were[t][n], 8);
            std::memcpy(entry + 0x30, &u.strength_were[t][n], 4);
        }
    u.vignettes = false;
}

std::string which_off() {
    std::string s;
    for (size_t i = 0; i < EFFECTS; ++i)
        if (off[i].load(std::memory_order_relaxed)) s += (s.empty() ? "" : ", ") + std::string(NAMES[i]);
    return s.empty() ? std::string("none") : s;
}

// The builder returned: the title's values back, and on to its caller.
void built(uint64_t /*rax*/, uint64_t* back_to) {
    UnderWay& u = under_way;
    const uintptr_t base = image_base.load(std::memory_order_acquire);
    auto* values = reinterpret_cast<float*>(base + VALUES);
    while (u.saved_n > 0) {
        --u.saved_n;
        values[u.saved_index[u.saved_n]] = u.saved_value[u.saved_n];
    }
    if (u.vignettes) restore_vignettes(base, u);
    *back_to = u.back;
    u.active = false;
}

// Before the builder: each effect that is off made to do nothing.
void building(Regs* regs) {
    const bool v = off[0].load(std::memory_order_acquire);
    const bool g = off[1].load(std::memory_order_acquire);
    const bool l = off[2].load(std::memory_order_acquire);
    const bool c = off[3].load(std::memory_order_acquire);
    if (!v && !g && !l && !c) return;
    const uintptr_t base = image_base.load(std::memory_order_acquire);
    const uintptr_t stub = return_stub.load(std::memory_order_acquire);
    UnderWay& u = under_way;
    if (base == 0 || stub == 0 || u.active) return;
    u.saved_n = 0;
    u.vignettes = false;
    auto* values = reinterpret_cast<float*>(base + VALUES);
    if (v) neutralise(values, VIGNETTE, std::size(VIGNETTE), u);
    if (g) neutralise(values, FILM_GRAIN, std::size(FILM_GRAIN), u);
    if (l) neutralise(values, LENS_FLARE, std::size(LENS_FLARE), u);
    if (c) neutralise(values, CHROMATIC, std::size(CHROMATIC), u);
    if (v) drop_vignettes(base, u);
    u.back = regs->ret;
    regs->ret = stub;
    u.active = true;
    if (said_first.exchange(true, std::memory_order_relaxed)) return;
    try {
        log(Level::Info, kTarget,
            "screen effects: the first frame built without " + which_off() + " (frame " + std::to_string(frames_begun()) +
                ")");
    } catch (...) {
    }
}

}  // namespace

void screen_effect_set(ScreenEffect effect, bool now_off) {
    const auto i = size_t(effect);
    if (i >= EFFECTS) return;
    const bool was = off[i].exchange(now_off, std::memory_order_acq_rel);
    if (was == now_off) return;
    try {
        log(Level::Info, kTarget,
            std::string("screen effects: ") + NAMES[i] + (now_off ? " left out" : " kept") + " from the next frame");
    } catch (...) {
    }
}

void screen_effects_install(uintptr_t base, size_t size, bool known_build) {
    if (!known_build) {
        log(Level::Warn, kTarget,
            "screen effects: not a build the hook tables know; nothing placed, the vignette, "
            "film grain, lens flare and chromatic aberration rows do nothing");
        return;
    }
    if (VALUES + 4 * VALUE_COUNT > size || VIGNETTE_TABLES[1] + VIGNETTE_TABLE_BYTES > size || CALL_SITE + 5 > size) {
        log(Level::Warn, kTarget, "screen effects: the image is too small; nothing placed");
        return;
    }
    vicious_loader_error_t e{};
    uintptr_t stub = 0;
    if (vicious_loader_hook_after_stub(uintptr_t(&built), &stub, &e) != 0) {
        log(Level::Warn, kTarget,
            "screen effects: no return stub; nothing placed error=" +
                loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error));
        return;
    }
    image_base.store(base, std::memory_order_release);
    return_stub.store(stub, std::memory_order_release);
    e = {};
    if (vicious_loader_redirect_call(base + CALL_SITE, base + BUILDER, uintptr_t(&building), &e) != 0) {
        log(Level::Warn, kTarget,
            "screen effects: the call was not redirected; nothing placed error=" +
                loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error));
        return;
    }
    log(Level::Info, kTarget,
        "screen effects: the call at 0x14162dda4 that builds the frame's post-processing "
        "settings goes through a thunk; left out now: " +
            which_off() + " (the settings' vignette, film grain, lens flare and chromatic aberration rows; at once)");
}

}  // namespace vicious::hle::guards
