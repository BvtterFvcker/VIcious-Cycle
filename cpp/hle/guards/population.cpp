// Crowd and traffic density (wishes's `crowd_density` and `traffic_density` rows; VICIOUS_CROWD_DENSITY and
// VICIOUS_TRAFFIC_DENSITY at launch, chew together such as 0.5), and how far off rolling beasts are born and kept
// (`traffic_distance` row, VICIOUS_TRAFFIC_DISTANCE at launch).
//
// The title asks five small functions how many people and vehicles to keep
// around the player, each a multiplier it returns in xmm0: the people it
// wants at most in its pool, the people walking about, the people at
// scenario spots (benches, shops, stalls), the vehicles on the roads and the
// parked ones. Each is detoured to a stub (population.asm) that calls the
// title's own function and multiplies what it returns by the share asked
// for, so the title spawns fewer (or more) of them as it goes: fewer people
// and cars to think for, animate and draw is CPU time the title's simulation
// saves each frame. A change shows as the title spawns and removes them
// (seconds to a minute); nothing already there is taken away at once.
//
// The people's pool cap is never raised past the title's own (its pool has
// no room for more); 100% leaves every function's answer as the title gives
// it. A group (people, or vehicles) whose functions were not all placed
// stays at 100%.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>

#include "bridge/loader.h"
#include "core/steps.h"
#include "hle/common.h"
#include "hle/guards/guards.h"

// The title's functions as the detours leave them (their relays), and the
// shares the stubs multiply by: the people's pool cap, the people, the
// vehicles (population.asm reads both).
extern "C" {
uintptr_t vicious_population_original[5] = {};
float vicious_population_scale[3] = {1.0f, 1.0f, 1.0f};
void vicious_population_cap_stub(void);
void vicious_population_people_stub(void);
void vicious_population_scenario_stub(void);
void vicious_population_roads_stub(void);
void vicious_population_parked_stub(void);
}

namespace vicious::hle::guards {
namespace {

constexpr std::string_view kTarget = "population";

struct Getter {
    const char* name;
    uintptr_t rva;
    uint8_t entry[10];
    size_t entry_len;
    size_t rip_relative;  // the offset of a RIP-relative displacement in the entry, 0 for none
    void (*stub)(void);
};

// Build b99f876b74d4a77f03af5f878223b27bd647b5c35a79d5decd9f716504239e93.
// The pool cap's entry: sub rsp, 48h; vmovaps [rsp+30h], xmm7. The others
// are leaves: vmovss xmm0, [rip+disp32].
const Getter GETTERS[5] = {
    {"the people's pool cap", 0x40580, {0x48, 0x83, 0xEC, 0x48, 0xC5, 0xF8, 0x29, 0x7C, 0x24, 0x30}, 10, 0,
     &vicious_population_cap_stub},
    {"the people", 0x4ED4F00, {0xC5, 0xFA, 0x10, 0x05, 0x78, 0x09, 0xF0, 0x01}, 8, 4, &vicious_population_people_stub},
    {"the people at scenario spots", 0xE9F40, {0xC5, 0xFA, 0x10, 0x05, 0x3C, 0xB9, 0xCE, 0x06}, 8, 4,
     &vicious_population_scenario_stub},
    {"the vehicles on the roads", 0x513F300, {0xC5, 0xFA, 0x10, 0x05, 0x0C, 0x8A, 0x36, 0x05}, 8, 4,
     &vicious_population_roads_stub},
    {"the parked vehicles", 0x4F566A0, {0xC5, 0xFA, 0x10, 0x05, 0x78, 0x16, 0x55, 0x05}, 8, 4,
     &vicious_population_parked_stub},
};

// The shares asked for (the settings), and whether each group's functions
// are all detoured.
std::atomic<float> people_share{1.0f};
std::atomic<float> vehicle_share{1.0f};
std::atomic<bool> people_placed{false};
std::atomic<bool> vehicles_placed{false};

void give() {
    const float p = people_placed.load(std::memory_order_acquire) ? people_share.load(std::memory_order_relaxed) : 1.0f;
    const float v = vehicles_placed.load(std::memory_order_acquire) ? vehicle_share.load(std::memory_order_relaxed) : 1.0f;
    std::atomic_ref<float>(vicious_population_scale[0]).store(std::min(p, 1.0f), std::memory_order_release);
    std::atomic_ref<float>(vicious_population_scale[1]).store(p, std::memory_order_release);
    std::atomic_ref<float>(vicious_population_scale[2]).store(v, std::memory_order_release);
}

float share_of(double v) {
    if (!std::isfinite(v)) return 1.0f;
    return float(std::clamp(v, 0.0, 1.5));
}

bool place(uintptr_t base, size_t i) {
    const Getter& g = GETTERS[i];
    const size_t rip[1] = {g.rip_relative};
    uintptr_t value = 0;
    const int32_t code = vicious_loader_detour(base + g.rva, g.entry, g.entry_len, rip, g.rip_relative ? 1 : 0,
                                               reinterpret_cast<uintptr_t>(g.stub), &vicious_population_original[i],
                                               &value);
    if (code != 0) {
        log(Level::Warn, kTarget,
            std::string("population: the function of ") + g.name + " at title+" + hex(g.rva) +
                " not detoured: " + detour_error_text(code, value));
        return false;
    }
    return true;
}

// Big beast works out one factor each sun for all farness of rolling beasts (title+0x3107360): ring they are born in, look
// along roads, and two squints at 200 paces. Where he lays it down (vmovss [title+0x6AB4CD8], xmm6) ours chews it first.
std::atomic<float> farness{1.0f};
static_assert(sizeof farness == 4);
constexpr uintptr_t FARNESS_LAID = 0x310741E, FARNESS = 0x6AB4CD8;
constexpr uint8_t FARNESS_OLD[8] = {0xC5, 0xFA, 0x11, 0x35, 0xB2, 0xD8, 0x9A, 0x03};

void place_farness(uintptr_t base) {
    if (!core::step_on("G5")) return;
    // mov rax, &farness; vmulss xmm1, xmm6, [rax]; mov rax, &factor; vmovss [rax], xmm1; ret
    uint8_t code[] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xC5, 0xCA, 0x59, 0x08,
                      0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xC5, 0xFA, 0x11, 0x08, 0xC3};
    const uint64_t chew = reinterpret_cast<uintptr_t>(&farness), factor = base + FARNESS;
    std::memcpy(code + 2, &chew, 8);
    std::memcpy(code + 16, &factor, 8);
    uintptr_t value = 0;
    if (const int32_t e = vicious_loader_call_stub(base + FARNESS_LAID, FARNESS_OLD, 8, code, sizeof code, &value); e != 0)
        log(Level::Warn, kTarget, "population: the car distances at title+" + hex(FARNESS_LAID) + " not taken: " +
                                      detour_error_text(e, value) + "; the traffic distance row does nothing");
}

}  // namespace

void traffic_distance_set(double share) {
    farness.store(std::isfinite(share) ? float(std::clamp(share, 0.5, 1.0)) : 1.0f, std::memory_order_relaxed);
}

void density_set(Density which, double share) {
    (which == Density::People ? people_share : vehicle_share).store(share_of(share), std::memory_order_relaxed);
    give();
}

void population_install(uintptr_t base, size_t size, bool known_build) {
    if (!known_build || size < 0x5140000) {
        log(Level::Warn, kTarget,
            "population: not a build the hook tables know; nothing placed, the crowd and traffic "
            "density rows do nothing");
        return;
    }
    bool people = true, vehicles = true;
    for (size_t i = 0; i < 3 && people; ++i) people = place(base, i);
    for (size_t i = 3; i < 5 && vehicles; ++i) vehicles = place(base, i);
    people_placed.store(people, std::memory_order_release);
    vehicles_placed.store(vehicles, std::memory_order_release);
    give();
    place_farness(base);
    log(Level::Info, kTarget,
        std::string("population: the title's density functions detoured: people ") +
            (people ? "yes" : "no (stays at 100%)") + ", vehicles " + (vehicles ? "yes" : "no (stays at 100%)") +
            "; crowd " + std::to_string(int(std::lround(people_share.load() * 100))) + "%, traffic " +
            std::to_string(int(std::lround(vehicle_share.load() * 100))) + "% (the settings' rows; at once)");
}

}  // namespace vicious::hle::guards
