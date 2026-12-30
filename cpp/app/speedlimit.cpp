// The title's speed limiter for driving. All of it is in the title: with the
// flag SPEED_KEPT on a car's controls the limit of the road is worked out, the
// gas goes no higher than it needs and the brake comes in over it. Only nothing
// turns the flag on for a pedal held part of the way. Here it goes on while the
// gas is held below FULL_PRESS with no brake; a full press or the brake turns it
// off at once, and it comes back when the title's own time since then is over
// (1.75 s, the stamp in the driver's state).
#include "app/speedlimit.h"

#include <atomic>
#include <cstring>
#include <format>
#include <string>

#include "app/place.h"
#include "core/looks.h"
#include "hle/common.h"

extern "C" void vicious_speedlimit_gate();

namespace vicious::app::speedlimit {
namespace {

constexpr std::string_view TARGET = "app_speedlimit";
constexpr uint32_t SPEED_KEPT = 0x20;
constexpr float FULL_PRESS = 0.88f;

using Flag = void (*)(void* controls, uint32_t flag, bool on);
using Entity = const uint8_t* (*)(uint64_t id);
using Part = const uint8_t* (*)(uint32_t id);

uintptr_t g_base = 0;
// The controls whose flag is on because of the gate (one player drives one car).
std::atomic<void*> g_kept{nullptr};

template <class T>
T at(const void* from, size_t offset) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(from) + offset, sizeof v);
    return v;
}

// The car this driver sits in takes a limiter: it has the part the title keeps
// for it, without the mark that rules it out.
bool car_takes_it(const uint8_t* driver) {
    const auto* car = reinterpret_cast<Entity>(g_base + 0x830A50)(at<uint64_t>(driver, 8));
    if (!car) return false;
    const auto* part = reinterpret_cast<Part>(g_base + 0x50572A0)(at<uint32_t>(car, 0x9C));
    return part && (part[0x12] & 0x10) == 0;
}

}  // namespace

// Where the title goes on: the stamp of the last full press and the limiter's
// work, or the work alone.
extern "C" uintptr_t vicious_app_speedlimit_gate(const uint8_t* state, uint8_t* controls, float gas, float brake) {
    const uintptr_t stamp = g_base + 0x381FEEB, work = g_base + 0x381FEF4;
    const auto flag = reinterpret_cast<Flag>(g_base + 0x1A7B4D0);
    const bool on = (at<uint32_t>(controls, 0x204) & SPEED_KEPT) != 0;
    const bool mine = g_kept.load(std::memory_order_relaxed) == controls;
    // (Turned on by the title itself, for a moment of its own: nothing is changed.)
    if (on && !mine) return stamp;
    const auto* driver = at<const uint8_t*>(state, 8);
    const bool held = driver && driver[0x14D] == 1 && brake == 0.0f && gas > 0.0f && gas < FULL_PRESS && state[0x28] == 0 && car_takes_it(driver);
    if (!held) {
        if (on) flag(controls, SPEED_KEPT, false);
        g_kept.store(nullptr, std::memory_order_relaxed);
        return stamp;
    }
    if (at<uint32_t>(state, 0x114) != 0) return work;
    if (!on) {
        flag(controls, SPEED_KEPT, true);
        g_kept.store(controls, std::memory_order_relaxed);
        static core::Look held_now;
        held_now.seen(TARGET, "the road's speed limit kept", [&] { return std::format(" (gas {:.2f})", gas); });
    }
    return work;
}

void install(uintptr_t base) {
    if (hle::env_trimmed("VICIOUS_SPEED_LIMIT") != "1") return;
    g_base = base;
    constexpr uint8_t lookup[5] = {0xE8, 0xA5, 0x75, 0x78, 0x01};
    const std::string why = place::call(base + 0x381FEE6, lookup, vicious_speedlimit_gate);
    hle::log(why.empty() ? hle::Level::Info : hle::Level::Warn, TARGET,
             why.empty() ? std::string("speed limiter: with the gas held part of the way the car keeps the road's limit")
                         : "speed limiter: off, " + why);
}

}  // namespace vicious::app::speedlimit
