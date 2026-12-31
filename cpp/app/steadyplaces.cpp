// (Land is carried in round few places: where eye is, and where tellers of tales point. Pointing holds for one beat. One
// teller points at his place, far off, every fourth part of a breath and for one beat only: so each time a dozen carts there
// are carried in whole and thrown out again, 50 baskets, and in that beat next hide is late. So place that comes back within
// one breath is pointed at by us in beats he leaves out, till one breath after he pointed last. Place named once, place
// named each beat, place that walks: as beast has it. Two beds stay free for eyes of beast itself.)
#include "app/steadyplaces.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <format>
#include <mutex>
#include <string>
#include <vector>

#include "app/place.h"

namespace vicious::app::steadyplaces {
namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_steadyplaces";
constexpr uintptr_t TAKE = 0x275'ffe0, POINT = 0x276'0050;
// (How many beds are full, how many were pointed at since last beat, and first of those.)
constexpr uintptr_t BEDS_FULL = 0xab5'6fa4, POINTED = 0xab5'9dd4, FIRST = 0xab5'9de0;
constexpr size_t STEP = 0x7b0, MANY = 256;
constexpr uint32_t BEDS = 6, FREE_BEDS = 2;
constexpr uint64_t BREATH_MS = 1'000;
constexpr float SAME = 0.1f;

struct alignas(16) Spot {
    float v[4];
};
struct Known {
    Spot spot;
    uint32_t number;
    uint64_t last;
    bool missed, returns;
    bool is(const Spot& s, uint32_t n) const {
        return n == number && std::fabs(spot.v[0] - s.v[0]) < SAME && std::fabs(spot.v[1] - s.v[1]) < SAME &&
               std::fabs(spot.v[2] - s.v[2]) < SAME;
    }
};

uintptr_t g_base = 0;
std::atomic<uintptr_t> TAKES{0};
std::mutex g_lock;
std::vector<Known> g_known;
uint32_t g_kept = 0;

template <class T>
T peek(uintptr_t rva) {
    return *reinterpret_cast<const volatile T*>(g_base + rva);
}

struct Pointed {
    Spot spot;
    uint32_t number;
};

// (One beat goes by. What is to be pointed at besides goes into `also`.)
void beat(const Pointed* named, size_t n, std::vector<Pointed>& also) {
    const uint64_t now = GetTickCount64();
    std::erase_if(g_known, [&](const Known& k) { return now - k.last > BREATH_MS; });
    for (Known& k : g_known) {
        const Pointed* const found = std::find_if(named, named + n, [&](const Pointed& p) { return k.is(p.spot, p.number); });
        if (found == named + n) {
            k.missed = true;
            continue;
        }
        if (k.missed && !k.returns) {
            k.returns = true;
            if ((++g_kept & (g_kept - 1)) == 0)
                hle::log(Level::Info, TARGET, std::format("places the scripts name now and then: one came back after {} ms, it stays "
                                                          "named in between (the {}. of the run)", now - k.last, g_kept));
        }
        k.spot = found->spot;
        k.last = now;
        k.missed = false;
    }
    for (const Pointed* p = named; p != named + n; ++p) {
        if (std::any_of(g_known.begin(), g_known.end(), [&](const Known& k) { return k.is(p->spot, p->number); })) continue;
        if (g_known.size() == MANY)
            g_known.erase(std::min_element(g_known.begin(), g_known.end(), [](const Known& a, const Known& b) {
                return a.returns != b.returns ? b.returns : a.last < b.last;
            }));
        g_known.push_back({p->spot, p->number, now, false, false});
    }
    for (const Known& k : g_known)
        if (k.returns && k.missed) also.push_back({k.spot, k.number});
}

void take() {
    Pointed named[BEDS];
    const uint32_t n = std::min(peek<uint32_t>(POINTED), BEDS);
    for (uint32_t i = 0; i < n; i++) {
        const uintptr_t at = FIRST + i * STEP;
        for (size_t k = 0; k < 4; k++) named[i].spot.v[k] = peek<float>(at + 4 * k);
        named[i].number = peek<uint32_t>(at + 16);
    }
    reinterpret_cast<void (*)()>(TAKES.load(std::memory_order_acquire))();
    std::lock_guard on(g_lock);
    if (n == 0 && g_known.empty()) return;
    static std::vector<Pointed> also;
    also.clear();
    beat(named, n, also);
    for (const Pointed& p : also) {
        if (peek<uint32_t>(BEDS_FULL) >= BEDS - FREE_BEDS) break;
        reinterpret_cast<void (*)(const Spot*, uint32_t)>(g_base + POINT)(&p.spot, p.number);
    }
}

}  // namespace

void install(uintptr_t base) {
    constexpr uint8_t TAKE_OLD[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x38};
    constexpr uint8_t POINT_OLD[] = {0x56, 0x48, 0x81, 0xec, 0xd0, 0x07, 0x00, 0x00};
    g_base = base;
    const std::string why = place::same(base + POINT, POINT_OLD) ? place::detour(base + TAKE, TAKE_OLD, &take, TAKES)
                                                                 : std::string("not the code this is for");
    hle::log(why.empty() ? Level::Info : Level::Warn, TARGET,
             why.empty() ? std::string("places the scripts name now and then stay named in between")
                         : std::format("places the scripts name now and then: left as the title has them, not placed: {}", why));
}

}  // namespace vicious::app::steadyplaces
