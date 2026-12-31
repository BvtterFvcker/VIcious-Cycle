// (Man who carries far land in stands behind all others at fire, as beast wants it. On mountain with few fires those
// in front never go, he walks one round in many beats, and land ahead stays bare. So on mountain with fewer than 24 good
// fires, once round lasts longer than two beats, he stands with everybody else, till he sits down of his own will. And
// on any mountain: round that lasts five beats, and he had hardly any fire in it, is starved: short while in front of
// all, then twice as long in his place again. Watchman who sees to it stands beside all fires and only looks.)
#include "app/worldloader.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <format>
#include <mutex>
#include <string>
#include <thread>

#include "app/place.h"
#include "bridge/hle.h"
#include "core/pc.h"

namespace vicious::app::worldloader {
namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_worldloader";
constexpr uintptr_t ROUND = 0x1b'2b00, ROUND_AT = 0x259'324f, SIT = 0x221'9570, SIT_AT = 0x259'33d5;
constexpr unsigned MANY_FIRES = 24;
// (Thousandths of a blink.)
constexpr int64_t LATE_US = 33'000, STARVED_US = 80'000, BURST_US = 12'000, REST_US = 24'000, LOOK_US = 8'000, STEP_US = 2'000;
constexpr uint64_t RAN_PERCENT = 30;
constexpr int IN_FRONT = THREAD_PRIORITY_HIGHEST;

uintptr_t g_base = 0;

int64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Carrier {
    std::mutex lock;
    HANDLE man = nullptr;
    int own = 0, stands = 0;
    // (`few`: mountain with few fires. `front`: in front of all this while.)
    bool few = false, late = false, front = false;
    // Head of this round (0: he sits), one watchman saw last, when he went in front, and till when he is left alone.
    int64_t began = 0, seen = 0, since = 0, rested = 0;
    // Fire he had, and sun sticks of mountain, at tail count.
    uint64_t fire = 0, sticks = 0;
    uint32_t raised = 0, starved = 0;
    // (Not 0: he has ground's knot in hand.)
    const int32_t* holds = nullptr;

    bool put(int to) {
        if (!SetThreadPriority(man, to)) return false;
        stands = to;
        return true;
    }
    void count() {
        QueryThreadCycleTime(man, &fire);
        sticks = __rdtsc();
    }
    bool had_enough() const {
        uint64_t is = 0;
        if (!QueryThreadCycleTime(man, &is)) return true;
        return (is - fire) * 100 >= (__rdtsc() - sticks) * RAN_PERCENT;
    }
};
Carrier& carrier() {
    static Carrier& c = *new Carrier;
    return c;
}
bool power_of_two(uint32_t n) { return (n & (n - 1)) == 0; }

// One look at him, under his knot: till when watchman may lie down. (Rank above what we gave: xmem.cpp holds him higher
// while he draws ground, nobody touches him then.)
int64_t look(Carrier& c, int64_t now) {
    const bool next = c.began != c.seen;
    c.seen = c.began;
    if (c.began == 0) return LOOK_US;
    if (next) c.count();
    const int is = GetThreadPriority(c.man);
    if (is == THREAD_PRIORITY_ERROR_RETURN) return LOOK_US;
    if (now - c.began > LATE_US) c.late = true;
    const int base = c.late && c.few ? std::max(c.own, THREAD_PRIORITY_NORMAL) : c.own;
    if (c.front) {
        const int64_t left = BURST_US - (now - c.since);
        if (!next && left > 0) return std::min(left, STEP_US);
        if (!next && c.holds && std::atomic_ref(const_cast<int32_t&>(*c.holds)).load() != 0) return STEP_US;
        if (is == IN_FRONT) c.put(base);
        c.front = false;
        c.rested = now + REST_US;
        c.count();
        return LOOK_US;
    }
    if (is > base) return STEP_US;
    if (is < base && base > c.own && c.put(base) && power_of_two(++c.raised))
        hle::log(Level::Info, TARGET, std::format("world loader: late, it stands with the other threads (time {} of the run)", c.raised));
    if (base >= IN_FRONT || now < std::max(c.began + STARVED_US, c.rested)) return LOOK_US;
    if (c.had_enough()) {
        c.rested = now + REST_US;
        c.count();
        return LOOK_US;
    }
    if (!c.put(IN_FRONT)) return LOOK_US;
    c.front = true;
    c.since = now;
    if (power_of_two(++c.starved))
        hle::log(Level::Info, TARGET, std::format("world loader: a round of {} ms and hardly any processor time, 12 ms ahead of the others (time {} of the run)",
                                                  (now - c.began) / 1000, c.starved));
    return STEP_US;
}

void watch() {
    SetThreadDescription(GetCurrentThread(), L"vicious-loader-watch");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE);
    Carrier& c = carrier();
    for (int64_t rest = LOOK_US;;) {
        LARGE_INTEGER due;
        due.QuadPart = -rest * 10;
        if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 100);
        else Sleep(DWORD(rest / 1000));
        // (Knot in his own hand: he runs, all is well.)
        std::unique_lock on(c.lock, std::try_to_lock);
        rest = on ? look(c, now_us()) : STEP_US;
    }
}

// (Good fires only: slow ones are none for those who draw.)
bool few_fires() {
    size_t mask = 0;
    if (vicious_hle_placement_bound_to(&mask) != 0 && mask != 0) return unsigned(std::popcount(mask)) < MANY_FIRES;
    unsigned fires = core::processors();
    if (vicious_hle_placement_slow_cores(&mask) != 0) fires -= std::min(fires, unsigned(std::popcount(mask)));
    return fires < MANY_FIRES;
}

void round_begins() {
    const DWORD error = GetLastError();
    {
        Carrier& c = carrier();
        std::lock_guard on(c.lock);
        const int64_t now = now_us();
        if (!c.man) {
            HANDLE me = nullptr;
            if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &me, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
                c.man = me;
                c.own = c.stands = GetThreadPriority(GetCurrentThread());
                c.few = few_fires();
                c.holds = vicious_hle_xmem_holding();
                try {
                    std::thread(watch).detach();
                } catch (...) {
                    hle::log(Level::Warn, TARGET, "world loader: no thread to watch it, it stays as the title has it");
                }
            }
        } else if (c.began != 0 && now - c.began > LATE_US) {
            c.late = true;
        }
        if (c.man) c.began = now;
    }
    SetLastError(error);
    reinterpret_cast<void (*)()>(g_base + ROUND)();
}

// He sits: nobody counts, and he stands where beast put him.
void rests() {
    const DWORD error = GetLastError();
    Carrier& c = carrier();
    {
        std::lock_guard on(c.lock);
        c.began = 0;
        c.late = c.front = false;
        if (c.man && c.stands != c.own) {
            if (GetThreadPriority(c.man) == c.stands) SetThreadPriority(c.man, c.own);
            c.stands = c.own;
        }
    }
    SetLastError(error);
}
// He is up: all from here on is his round, not just from where beast calls it one.
void wakes() {
    const DWORD error = GetLastError();
    Carrier& c = carrier();
    {
        std::lock_guard on(c.lock);
        if (c.man) {
            c.own = c.stands = GetThreadPriority(c.man);
            c.began = now_us();
        }
    }
    SetLastError(error);
}

uintptr_t sits_down(uintptr_t shout) {
    rests();
    const uintptr_t r = reinterpret_cast<uintptr_t (*)(uintptr_t)>(g_base + SIT)(shout);
    wakes();
    return r;
}

}  // Namespace

void sat() {
    if (g_base == 0) return;
    rests();
    wakes();
}

void install(uintptr_t base) {
    g_base = base;
    std::string why = place::call(base + SIT_AT, {0xe8, 0x96, 0x61, 0xc8, 0xff}, &sits_down);
    if (why.empty()) why = place::call(base + ROUND_AT, {0xe8, 0xac, 0xf8, 0xc1, 0xfd}, &round_begins);
    hle::log(why.empty() ? Level::Info : Level::Warn, TARGET,
             why.empty() ? std::string("world loader: gets a turn when it is late")
                         : std::format("world loader: left as the title has it, not placed: {}", why));
}

}  // namespace vicious::app::worldloader
