// What the player's vehicle does, for hands: how it moves is read as the title
// takes in the driver's controls, and made into pushes of a pad's trigger
// motors, or of a wheel's.
//
// VICIOUS_CAR_TRIGGERS=<strength, 0.25 to 2>: the triggers of a pad that has
// motors in them. The left one hums under the brake and pulses while a hard
// stop slides; the right one pushes back while the car pulls away hard or
// slides; both knock at a hit or a landing.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::hle::input::car {
namespace {

constexpr const char* kTarget = "vicious_hle::modules::gameinput::car";

// The title's update of a driver's controls: (state, controls, gas, brake),
// the driver at state +0x08.
constexpr uintptr_t DRIVES = 0x381FD30;
constexpr uint8_t DRIVES_BEGINS[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x88, 0x00, 0x00, 0x00};
// The vehicle by its number; the body of an entity by its handle; how fast a
// body moves, in the world.
constexpr uintptr_t VEHICLE = 0x830A50, BODY = 0x50BB780, MOVES = 0x4E40A00;
constexpr uint8_t BODY_BEGINS[] = {0xB8, 0x11, 0x05, 0x00, 0x00, 0x48, 0x8D, 0x15};
constexpr uint8_t MOVES_BEGINS[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0xF8};

uintptr_t g_base = 0;
std::atomic<bool> g_in{false};

// One writer (the title's thread), readers that may see two updates mixed:
// they are a frame apart at most.
struct Shared {
    std::atomic<float> side{0}, forward{0}, up{0}, turn{0};
    std::atomic<int64_t> at{0};
} g_now;

int64_t clock_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void drives(vicious_loader_regs_t* regs) {
    const auto at = [](uint64_t from, auto& to) { std::memcpy(&to, reinterpret_cast<const void*>(from), sizeof to); };
    uint64_t driver = 0, id = 0;
    uint8_t player = 0;
    uint32_t handle = 0;
    at(regs->rcx + 8, driver);
    if (driver == 0) return;
    at(driver + 0x14D, player);
    if (player != 1) return;
    at(driver + 8, id);
    const uint64_t car = reinterpret_cast<uint64_t (*)(uint64_t)>(g_base + VEHICLE)(id);
    if (car == 0) return;
    at(car + 0x9C, handle);
    const uint64_t body = reinterpret_cast<uint64_t (*)(uint32_t)>(g_base + BODY)(handle);
    if (body == 0) return;
    alignas(16) float v[4] = {}, rows[12] = {};
    reinterpret_cast<void (*)(uint64_t, float*)>(g_base + MOVES)(body, v);
    at(car + 0x40, rows);
    const auto along = [&](int row) { return v[0] * rows[row * 4] + v[1] * rows[row * 4 + 1] + v[2] * rows[row * 4 + 2]; };
    const float side = along(0), forward = along(1);
    if (!std::isfinite(side) || !std::isfinite(forward) || !std::isfinite(v[2])) return;
    g_now.side.store(side, std::memory_order_relaxed);
    g_now.forward.store(forward, std::memory_order_relaxed);
    g_now.up.store(v[2], std::memory_order_relaxed);
    // (Which way it points, for how fast it turns.)
    g_now.turn.store(std::atan2(rows[4], rows[5]), std::memory_order_relaxed);
    g_now.at.store(clock_us(), std::memory_order_release);
}

float part(float v, float from, float to) { return std::clamp((v - from) / (to - from), 0.0f, 1.0f); }
float toward(float now, float to, float dt, float up, float down) { return now + (to - now) * (1.0f - std::exp(-dt / (to > now ? up : down))); }

}  // namespace

bool latest(Motion& m) {
    if (!g_in.load(std::memory_order_acquire)) return false;
    m.at = g_now.at.load(std::memory_order_acquire);
    // (No update for a while: out of the car, a menu, a load.)
    if (m.at == 0 || clock_us() - m.at > 250'000) return false;
    m.side = g_now.side.load(std::memory_order_relaxed);
    m.forward = g_now.forward.load(std::memory_order_relaxed);
    m.up = g_now.up.load(std::memory_order_relaxed);
    m.turn = g_now.turn.load(std::memory_order_relaxed);
    return true;
}

Pushes Feel::next(const Motion* m, float gas, float brake, int64_t now) {
    if (!m) {
        *this = Feel{};
        return {};
    }
    const float dt = std::clamp(float(now - now_) / 1e6f, 0.0005f, 0.05f);
    const bool first = now_ == 0;
    now_ = now;
    if (first) last_ = *m;
    if (m->at != last_.at) {
        const float step = std::clamp(float(m->at - last_.at) / 1e6f, 0.004f, 0.1f);
        const float pull = std::clamp((m->forward - last_.forward) / step, -60.0f, 60.0f);
        pull_ += (pull - pull_) * 0.25f;
        const float rise = (m->up - last_.up) / step;
        // Nothing carries it: it gathers speed downwards as a stone does.
        fall_ = rise < -6.5f ? fall_ + step : fall_;
        const float hit = std::hypot(m->forward - last_.forward, m->side - last_.side);
        if (hit > 4.0f && rise > -6.5f) knock_ = std::max(knock_, 0.6f * std::clamp(hit / 20.0f, 0.3f, 1.0f));
        if (rise >= -6.5f) {
            if (fall_ > 0.15f && m->up - last_.up > 1.0f) knock_ = std::max(knock_, 0.55f * std::clamp(-last_.up / 12.0f, 0.2f, 1.0f));
            fall_ = 0.0f;
        }
        bump_ = std::max(bump_, part(std::abs(rise), 4.0f, 30.0f));
        last_ = *m;
    }
    const bool flies = fall_ > 0.15f;
    const float speed = std::hypot(m->side, m->forward), slide = std::atan2(std::abs(m->side), std::max(std::abs(m->forward), 2.5f)) * 57.29578f;
    knock_ = toward(knock_, 0.0f, dt, 0.1f, 0.09f);
    bump_ = toward(bump_, 0.0f, dt, 0.05f, 0.06f);
    const float stop = flies || speed < 3.0f ? 0.0f : part(brake, 0.5f, 0.9f) * std::max(part(-pull_, 4.0f, 9.0f), part(slide, 6.0f, 20.0f));
    skids_ = toward(skids_, stop, dt, 0.05f, 0.1f);
    float loose = 0.0f;
    if (!flies) {
        loose = 0.45f * part(gas, 0.7f, 1.0f) * part(pull_, 2.0f, 7.0f) * part(speed, 0.5f, 2.0f) * (1.0f - part(speed, 14.0f, 24.0f));
        if (speed > 8.0f) loose = std::max(loose, 0.55f * part(slide, 8.0f, 35.0f) * part(speed, 5.0f, 15.0f));
    }
    loose_ = toward(loose_, loose, dt, 0.12f, 0.22f);
    beat_ = std::fmod(beat_ + dt * 15.0f, 1.0f);
    Pushes p;
    const float hum = !flies && brake > 0.15f && speed > 3.0f ? 0.13f * brake : 0.0f;
    p.left = std::max({hum, skids_ * 0.35f * (0.5f + 0.5f * std::sin(beat_ * 6.2831853f)), knock_});
    p.right = std::max(loose_, knock_);
    // The motors do not move under a twelfth.
    for (float* v : {&p.left, &p.right}) *v = *v < 0.01f ? 0.0f : 0.08f + 0.92f * std::min(*v, 1.0f);
    // A wheel: toward the middle, harder the faster it goes; while it slides
    // toward where it is going; the road under it.
    const float grip = flies ? 0.1f : 1.0f;
    p.middle = grip * (0.12f + 0.5f * part(speed, 1.0f, 40.0f)) * (1.0f - 0.6f * part(slide, 10.0f, 35.0f));
    p.turn = grip * 0.6f * part(slide, 2.0f, 25.0f) * part(speed, 3.0f, 12.0f) * (m->side < 0.0f ? -1.0f : 1.0f);
    p.shake = std::max(flies ? 0.0f : 0.35f * bump_ * part(speed, 1.0f, 6.0f), knock_);
    return p;
}

float triggers() {
    static const float strength = [] {
        const auto v = env_trimmed("VICIOUS_CAR_TRIGGERS");
        const float s = v ? parse_f32(*v).value_or(0.0f) : 0.0f;
        return s >= 0.25f && s <= 2.0f ? s : 0.0f;
    }();
    return strength;
}

int64_t clock() { return clock_us(); }

void install(uintptr_t base) {
    if (triggers() == 0.0f && !wheel::wanted()) return;
    const bool same = std::memcmp(reinterpret_cast<const void*>(base + BODY), BODY_BEGINS, sizeof BODY_BEGINS) == 0 &&
                      std::memcmp(reinterpret_cast<const void*>(base + MOVES), MOVES_BEGINS, sizeof MOVES_BEGINS) == 0;
    g_base = base;
    vicious_loader_error_t e{};
    if (!same || vicious_loader_hook_entry(base + DRIVES, DRIVES_BEGINS, sizeof DRIVES_BEGINS, uintptr_t(&drives), &e) != 0) {
        log(Level::Warn, kTarget, "car feel: not in: " + (same ? std::string(e.text, e.len) : std::string("the title's code is another")));
        return;
    }
    g_in.store(true, std::memory_order_release);
    log(Level::Info, kTarget, "car feel: how the player's vehicle moves is read, for the triggers or a wheel");
}

}  // namespace vicious::hle::input::car
