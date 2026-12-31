// (Beast's hunter of streams walks one round trail. Head of round: he asks pot for food of all mouths that wait; then
// all other errands; at tail he sleeps by his own drum, till somebody beats it. But while one mouth still waits for
// food he does not sleep. On box beast was baked for that is a round or two. With a small pot mouths wait for many
// suns, and hunter runs his trail as fast as legs go, asks pot thousand times a breath, hears no thousand times, and
// eats a whole fire of brain for it.
// Now: round before was told no, and pot stands as it stood: he sits at head of round, till his drum is beaten, or
// somebody tosses food back in pot, or one small blink is over. Then round goes as ever: nobody gets less, nobody waits
// more than that blink.
// He holds no knot there that he would not hold in his own sleep. A beat of his drum that he hears while he sits is
// heard for round that follows; two marks alone are read before he sits (trail ends, somebody waits for end of round):
// if one of them stands, drum is beaten again for his own sleep.)
#include "app/loaderrest.h"

#include <intrin.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <format>
#include <iterator>
#include <string>
#include <utility>

#include "app/place.h"
#include "app/worldloader.h"
#include "bridge/gpumem.h"
#include "core/steps.h"
#include "hle/common.h"

namespace vicious::app::loaderrest {
namespace {

using hle::Level;
using Clock = std::chrono::steady_clock;

constexpr std::string_view TARGET = "app_loaderrest";

// Head of round, shout there, and tail with his own sleep.
constexpr uintptr_t HEAD = 0x259'2ce3, ASKS = 0x259'2cfc, ASK = 0x259'0e60, TAIL = 0x259'33b3;
constexpr uint8_t HEAD_IS[] = {0x31, 0xc0, 0x41, 0x86, 0x85, 0xe8, 0xbb, 0x00, 0x00, 0x48, 0x8b, 0x8c, 0x24,
                               0x80, 0x00, 0x00, 0x00, 0x48, 0x89, 0x84, 0x24, 0x88, 0x00, 0x00, 0x00};
constexpr uint8_t ASKS_IS[5] = {0xe8, 0x5f, 0xe1, 0xff, 0xff};
constexpr uint8_t TAIL_IS[] = {0x49, 0x83, 0xbd, 0x78, 0x02, 0x00, 0x00, 0x00, 0x75, 0x1d, 0x49, 0x83, 0xbd, 0xf0, 0x02,
                               0x00, 0x00, 0x00, 0x75, 0x13, 0x49, 0x83, 0xbd, 0x98, 0x03, 0x00, 0x00, 0x00, 0x75, 0x09,
                               0x49, 0x8b, 0x4d, 0x00};
// Where he shouts for all bags of one hungry one, and who hears it. From bags: who eats just before them, and place in
// row, that stays till he has eaten.
constexpr uintptr_t MEAL = 0x259'131f, SERVES = 0x501'41e0, IN_ROW = 0x90;
constexpr uint8_t MEAL_IS[5] = {0xe8, 0xbc, 0x2e, 0xa8, 0x02};
constexpr uint8_t SERVES_IS[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x28};
// (Between both: shout of sitting down, that worldloader.cpp has made its own on small mountains.)
constexpr uintptr_t PAST_SIT = 0x259'33da;
constexpr uint8_t PAST_SIT_IS[] = {0x41, 0x8a, 0x45, 0x10, 0x84};
// How much eaten from pot, and rim.
constexpr uintptr_t EATEN = 0x98d'26d8, RIM = 0x9c3'e060;
// Of hunter: drum first, trail ends, mouths he asks for, somebody waits for end of round. On his floor: that last one,
// taken at head of round.
constexpr size_t ENDS = 0x10, MOUTHS = 0xb0, WAITED_FOR = 0xbbe8, FLOOR_WAITED_FOR = 0x88;
// Two pots of his: food handed out that next round finishes, and how many times anybody asked or gave back. And end of
// ring where hide paintings are asked for: one that only sheds skins leaves pot as it was.
constexpr size_t HANDED[] = {0xa0, 0x138}, ASKED[] = {0xa8, 0x140};
constexpr uintptr_t PAINTINGS = 0x9c3'e1ac;

constexpr int64_t BLINK = -10'000;  // (Of a tenth of a millionth of a breath: one thousandth.)
constexpr DWORD NEVER_PAST_MS = 20;
constexpr std::chrono::milliseconds RUNS{20};
constexpr std::chrono::seconds A_LINE{10};

uintptr_t g_base = 0;
HANDLE g_tossed = nullptr, g_blink = nullptr;
std::atomic<DWORD> g_hunter{0};
std::atomic<bool> g_sits{false};

// (Eaten, rim, who asked of both, paintings asked for.)
using Pot = std::array<uint64_t, 5>;
// (All of it hunter's own.)
struct Round {
    Pot pot{};
    Clock::time_point at{}, said{};
    uint32_t told_no = 0;
    bool never_again = false;
    uint64_t rounds = 0, sat = 0, drum = 0, tossed = 0;
    Clock::duration in_all{}, longest{};
};
Round g_round;

Pot pot(const uint8_t* hunter) {
    const auto read = [](uintptr_t rva) { return *reinterpret_cast<const volatile uint64_t*>(g_base + rva); };
    const auto asked = [hunter](size_t at) { return *reinterpret_cast<const volatile uint64_t*>(hunter + at); };
    return {read(EATEN), read(RIM), asked(ASKED[0]), asked(ASKED[1]), *reinterpret_cast<const volatile uint32_t*>(g_base + PAINTINGS)};
}

void tell(Round& r, Clock::time_point now) {
    if (now - r.said < A_LINE) return;
    const auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    hle::log(Level::Info, TARGET,
             std::format("streamed memory: the pool is full, the title's loader rested {} times in {} turns, {:.0f} ms in all, the longest {:.2f} ms; "
                         "{} ended by its own event, {} by memory given back",
                         r.sat, r.rounds, ms(r.in_all), ms(r.longest), r.drum, r.tossed));
    r.rounds = r.sat = r.drum = r.tossed = 0;
    r.in_all = r.longest = {};
    r.said = now;
}

void sit(uint8_t* hunter, bool waited_for) {
    const DWORD me = GetCurrentThreadId();
    DWORD who = 0;
    if (!g_hunter.compare_exchange_strong(who, me, std::memory_order_relaxed) && who != me) return;
    Round& r = g_round;
    const Pot now = pot(hunter);
    const Clock::time_point from = Clock::now();
    const bool in_vain = std::exchange(r.told_no, 0) != 0 && r.pot == now && from - r.at < RUNS;
    r.pot = now;
    r.at = from;
    r.rounds += 1;
    const auto marked = [hunter] {
        const auto stands = [hunter](size_t at) { return *const_cast<const volatile uint8_t*>(hunter + at) != 0; };
        return stands(ENDS) || stands(WAITED_FOR);
    };
    if (!in_vain || waited_for || r.never_again || marked()) return;
    // (Something was handed out: next round brings it home, no sitting.)
    if (*reinterpret_cast<const volatile uint64_t*>(hunter + HANDED[0]) != 0 ||
        *reinterpret_cast<const volatile uint64_t*>(hunter + HANDED[1]) != 0)
        return;
    const HANDLE drum = *reinterpret_cast<const HANDLE*>(hunter);
    LARGE_INTEGER blink;
    blink.QuadPart = BLINK;
    if (!SetWaitableTimer(g_blink, &blink, 0, nullptr, nullptr, FALSE)) return;
    // (Said before pot is looked at once more; who tosses writes pot first and looks here after. One sees the other.)
    g_sits.store(true, std::memory_order_seq_cst);
    DWORD woke = WAIT_OBJECT_0 + 1;
    const bool stood = pot(hunter) == now;
    if (stood) {
        const HANDLE all[] = {drum, g_tossed, g_blink};
        woke = WaitForMultipleObjects(DWORD(std::size(all)), all, FALSE, NEVER_PAST_MS);
    }
    g_sits.store(false, std::memory_order_seq_cst);
    if (woke == WAIT_FAILED) {
        r.never_again = true;
        hle::log(Level::Warn, TARGET, std::format("streamed memory: the title's loader cannot rest (error {}); it asks without a pause", GetLastError()));
        return;
    }
    if (woke == WAIT_OBJECT_0) {
        r.drum += 1;
        // (Whichever kind of drum it is.)
        if (marked() && !SetEvent(drum)) ReleaseSemaphore(drum, 1, nullptr);
    }
    r.tossed += woke == WAIT_OBJECT_0 + 1;
    if (stood) worldloader::sat();
    const Clock::time_point to = Clock::now();
    r.at = to;
    r.sat += 1;
    r.in_all += to - from;
    r.longest = std::max(r.longest, to - from);
    tell(r, to);
}

// (Floor of who shouts wakes good paw at tail of where he wants us to wander in home to.)
__declspec(noinline) uint64_t asks(uint8_t* mouths) {
    vicious_gpu_pager_turn_begins();
    const auto* floor = reinterpret_cast<const uint8_t*>(_AddressOfReturnAddress()) + 8;
    sit(mouths - MOUTHS, floor[FLOOR_WAITED_FOR] != 0);
    return reinterpret_cast<uint64_t (*)(uint8_t*)>(g_base + ASK)(mouths);
}

bool meal(uint8_t* pots, uint8_t* bags, uint8_t* mark) {
    uint32_t who;
    uint64_t in_row;
    std::memcpy(&who, bags - 8, sizeof who);
    std::memcpy(&in_row, bags + IN_ROW, sizeof in_row);
    vicious_gpu_pager_load_begins(bags, who, in_row);
    const bool got = reinterpret_cast<bool (*)(uint8_t*, uint8_t*, uint8_t*)>(g_base + SERVES)(pots, bags, mark);
    vicious_gpu_pager_load_ends(bags, got);
    return got;
}

}  // Namespace

void refused() {
    if (g_hunter.load(std::memory_order_relaxed) == GetCurrentThreadId()) g_round.told_no += 1;
}

void freed() {
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (g_sits.load(std::memory_order_seq_cst)) SetEvent(g_tossed);
}

void install(std::string_view hash, uintptr_t base) {
    if (!place::known_build(hash)) return;
    g_base = base;
    if (core::step_on("C3")) {
        std::string why = place::same(base + SERVES, SERVES_IS) ? "" : "other code where it asks";
        if (why.empty()) why = place::call(base + MEAL, MEAL_IS, &meal);
        if (why.empty()) hle::log(Level::Info, TARGET, "streamed memory: a load of several chunks is asked for as one");
        else hle::log(Level::Warn, TARGET, "streamed memory: a load of several chunks is asked for chunk by chunk: " + why);
    }
    if (!core::step_on("C4") || hle::env_trimmed("VICIOUS_LOADER_REST") == "0") return;
    const auto left = [](const std::string& why) {
        hle::log(Level::Warn, TARGET, "streamed memory: the title's loader asks a full pool without a pause: " + why);
    };
    if (!place::same(base + HEAD, HEAD_IS) || !place::same(base + TAIL, TAIL_IS) || !place::same(base + PAST_SIT, PAST_SIT_IS)) return left("other code at its loop");
    g_tossed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_blink = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE);
    if (!g_tossed || !g_blink) return left("no event or no timer");
    if (const std::string why = place::call(base + ASKS, ASKS_IS, &asks); !why.empty()) return left(why);
    hle::log(Level::Info, TARGET, "streamed memory: the title's loader rests when a full pool gives it nothing");
}

}  // Namespace vicious::app::loaderrest
