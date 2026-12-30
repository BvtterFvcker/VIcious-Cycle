// The title's start screen passed over (VICIOUS_SKIP_START=1, the player's
// choice): it waits for a button before it loads anything, and gets that one
// press by itself.
//
// The screen stands when no file is asked for any more after the boot's own
// loading and no world is there. The press is answered by loading or by the
// saves being read, and nothing is pressed after that, nor once the player has
// pressed anything, nor while a message box is open (its answer is the player's).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <string>

#include "hle/common.h"
#include "hle/input/input.h"
#include "hle/storage.h"

namespace vicious::hle::input::startpress {

namespace {

constexpr std::string_view TARGET = "start_press";
constexpr int32_t LOADING = 32;  // requests under way while the world loads
constexpr uint64_t BOOT_US = 2'000'000, QUIET_US = 1'000'000, AGAIN_US = 2'500'000, PRESS_US = 150'000;
constexpr uint32_t MOST = 10;

std::atomic<bool> g_on{false};

}  // namespace

// What the poll sees.
struct Seen {
    bool world = false, box = false, player = false;
    int32_t requests = 0;
    uint64_t saves = 0;
};

struct Start {
    bool over = false;
    uint32_t presses = 0;
    uint64_t began = 0, quiet = 0, last = 0, saves = 0;

    // One poll at `now` (microseconds): whether the button is down in it.
    bool step(uint64_t now, const Seen& s) {
        if (over) return false;
        if (began == 0) began = now;
        if (s.world || s.box || s.player || (presses != 0 && (s.saves != saves || s.requests >= LOADING))) {
            over = true;
            return false;
        }
        if (presses != 0 && now - last < PRESS_US) return true;
        if (s.requests > 0) quiet = 0;
        else if (quiet == 0) quiet = now;
        if (now - began < BOOT_US || quiet == 0 || now - quiet < QUIET_US || (presses != 0 && now - last < AGAIN_US)) return false;
        if (presses == MOST) {
            over = true;
            return false;
        }
        presses++;
        last = now;
        saves = s.saves;
        return true;
    }
};

void install() { g_on.store(env_trimmed("VICIOUS_SKIP_START").value_or("") == "1", std::memory_order_relaxed); }

// The pad on its way to the title (under the hub's poll lock); `requests`: the
// title's file requests under way.
void pass(PadState& pad, const PadState& typed, const Keys& keys, int32_t requests) {
    if (!g_on.load(std::memory_order_relaxed)) return;
    static Start start;
    if (start.over) return;
    Seen s;
    const char* const why = look::menu_or_paused();
    s.world = why == nullptr;
    // (Ask box itself: gate man says "no player" first, never gets to box.)
    s.box = look::modal_open();
    s.player = pad.buttons != 0 || typed.buttons != 0 || !keys.empty();
    s.requests = requests;
    s.saves = saves_read();
    const uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                      std::chrono::steady_clock::now().time_since_epoch())
                                      .count());
    if (start.step(now, s)) pad.buttons |= A;
    if (start.over)
        log(Level::Info, TARGET, "start screen: " + std::to_string(start.presses) + " presses given" +
                                     (s.player ? ", then the player's" : s.box ? ", a message box is the player's" : ""));
}

// For the test: empty when right.
std::string test() {
    Start a;
    Seen s;
    uint64_t t = 1;
    const auto run = [&](uint64_t us) {
        bool any = false;
        for (const uint64_t end = t + us; t < end; t += 10'000) any |= a.step(t, s);
        return any;
    };
    s.requests = 50;
    if (run(10'000'000)) return "pressed while the boot loads";
    s.requests = 0;
    if (run(900'000)) return "pressed before it was quiet";
    if (!run(300'000) || a.presses != 1) return "not pressed on the start screen";
    if (run(PRESS_US + 100'000) && a.step(t, s)) return "held too long";
    if (!run(3'000'000) || a.presses != 2) return "not pressed again without an answer";
    s.saves = 1;
    if (run(30'000'000) || !a.over) return "pressed after the saves were read";
    a = {};
    s = {};
    s.box = true;
    if (run(30'000'000) || !a.over) return "answered a message box";
    a = {};
    s = {};
    if (!run(60'000'000) || a.presses != MOST || !a.over) return "pressed on for good";
    a = {};
    s = {};
    s.player = true;
    if (run(30'000'000)) return "pressed beside the player";
    return "";
}

}  // namespace vicious::hle::input::startpress
