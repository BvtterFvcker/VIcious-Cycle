// A cutscene is not skipped while its scenes are still being loaded.
//
// The title streams a cutscene by a list; a skip that reaches a scene before
// it is in memory reads through nothing and ends the game, at the opening above
// all, whose list loads for seconds. So from a new list of a cutscene (its name
// begins with "int_") until the streamer has had few requests open for a
// second, 45 s at most, the skip's button (A; Enter and Space on the keyboard)
// is kept from the title. A press made meanwhile is given once when the wait
// ends. A button still down then is kept back until it is let go: the title
// must not see a hold from its middle. A press belongs to its own list: it goes
// where that list ends first.
//
// Only reads the title's memory; the places are the ones its own code names,
// whose bytes are compared first.
#include <algorithm>
#include <cstring>

#include "hle/common.h"
#include "hle/input/input.h"

namespace vicious::hle::input::skipgate {

namespace {

constexpr std::string_view TARGET = "skip_gate";
constexpr uintptr_t STATE = 0x745'0E00, STATE_TIME = 0x745'0DF8, NAME = 0x745'0D70, REQUESTS = 0x7BD'24F8;
constexpr int32_t QUIET = 32;
constexpr uint64_t QUIET_US = 1'000'000, MOST_US = 45'000'000, HELD_MOST_US = 10'000'000, PRESS_US = 150'000;
constexpr uint8_t ENTER = 0x0D, SPACE = 0x20;

std::atomic<uintptr_t> g_base{0};

}  // namespace

// What the title says of its list now.
struct Seen {
    bool cutscene = false;
    uint64_t name = 0;  // which list
    uint64_t set = 0;   // when its state was set
    int32_t requests = 0;
};

struct Gate {
    bool waiting = false, pressed = false, stale = false;
    bool settled = false, gone = false;  // over but for the button's release; its list ended
    uint64_t name = 0, set = 0, began = 0, quiet = 0, settled_at = 0, press_until = 0;

    enum Answer { Pass, Keep, Press };
    // One poll at `now` (microseconds) with the button `down`.
    Answer step(uint64_t now, const Seen& s, bool down) {
        if (!s.cutscene) {
            name = set = press_until = 0;
            if (waiting) {
                pressed = false;
                if (!settled) settle(now);
                gone = true;
            }
        } else if (s.set != set || s.name != name) {
            if (!waiting || s.name != name) {
                began = now;
                pressed = false;
                stale = down;
            }
            name = s.name;
            set = s.set;
            waiting = true;
            settled = gone = false;
            quiet = press_until = 0;
        } else if (waiting && !settled) {
            if (s.requests >= QUIET)
                quiet = 0;
            else if (quiet == 0)
                quiet = now;
            if ((quiet != 0 && now - quiet >= QUIET_US) || now - began >= MOST_US) settle(now);
        }
        if (waiting && settled && (!down || now - settled_at >= HELD_MOST_US)) {
            waiting = settled = false;
            if (pressed && !down && !gone) press_until = now + PRESS_US;
            pressed = gone = false;
        }
        if (!down) stale = false;
        if (waiting) {
            pressed |= down && !stale && !gone;
            return Keep;
        }
        if (now < press_until) return Press;
        press_until = 0;
        return Pass;
    }

private:
    void settle(uint64_t now) {
        settled = true;
        settled_at = now;
    }
};

// Before the title runs, at its image's base.
void install(uintptr_t base) {
    const struct {
        uintptr_t rva;
        uint8_t bytes[8];
        size_t len;
    } names[] = {
        {0x5B3'A2AD, {0x48, 0x8D, 0x0D, 0x44, 0x6B, 0x91, 0x01}, 7},        // lea rcx, [state time]
        {0x5B3'A321, {0x66, 0x83, 0x3D, 0x47, 0x6A, 0x91, 0x01, 0x00}, 8},  // cmp word [name], 0
        {0x222'A3A7, {0x8B, 0x05, 0x53, 0x6A, 0x22, 0x05}, 6},              // mov eax, [state]
        {0x544'20AA, {0x89, 0x05, 0x48, 0x04, 0x79, 0x02}, 6},              // mov [requests], eax
    };
    for (const auto& n : names)
        if (std::memcmp(reinterpret_cast<const void*>(base + n.rva), n.bytes, n.len) != 0) {
            log(Level::Warn, TARGET, "a cutscene can be skipped while it loads: this build's list is not known");
            return;
        }
    g_base.store(base, std::memory_order_release);
}

bool cutscene() {
    const uintptr_t base = g_base.load(std::memory_order_acquire);
    if (base == 0) return false;
    const auto length = [&](uintptr_t rva) { return *reinterpret_cast<const volatile uint16_t*>(base + rva); };
    return length(STATE) != 0 && length(NAME) >= 4 && std::memcmp(reinterpret_cast<const void*>(base + NAME + 2), "int_", 4) == 0;
}

int32_t requests() {
    const uintptr_t base = g_base.load(std::memory_order_acquire);
    return base == 0 ? 0 : *reinterpret_cast<const volatile int32_t*>(base + REQUESTS);
}

// Nub on way to big beast (under hub's poll knot). If so A was held back.
bool pass(PadState& pad, PadState& typed, Keys& keys) {
    const uintptr_t base = g_base.load(std::memory_order_acquire);
    if (base == 0) return false;
    const auto read = [&]<class T>(uintptr_t rva, T) {
        T v;
        std::memcpy(&v, reinterpret_cast<const void*>(base + rva), sizeof v);
        return v;
    };
    Seen s;
    // (A text: its length, then its letters.)
    if (cutscene()) {
        s.cutscene = true;
        char name[64] = {};
        std::memcpy(name, reinterpret_cast<const void*>(base + NAME + 2),
                    std::min<size_t>(read(NAME, uint16_t()), sizeof name));
        s.name = 0xCBF2'9CE4'8422'2325ull;
        for (const char c : name) s.name = (s.name ^ uint8_t(c)) * 0x100'0000'01B3ull;
        s.set = read(STATE_TIME, uint64_t());
        s.requests = read(REQUESTS, int32_t());
    }
    static Gate gate;
    if (!s.cutscene && !gate.waiting && gate.press_until == 0 && gate.name == 0) return false;
    const auto a_key = [](const KeyState& k) { return k.virtual_key == ENTER || k.virtual_key == SPACE; };
    const bool down = ((pad.buttons | typed.buttons) & A) != 0 || std::any_of(keys.begin(), keys.end(), a_key);
    const bool was = gate.waiting;
    const uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                      std::chrono::steady_clock::now().time_since_epoch())
                                      .count());
    const Gate::Answer answer = gate.step(now, s, down);
    static uint64_t began = 0;
    if (gate.waiting && !was) {
        began = now;
        log(Level::Info, TARGET, "a cutscene loads: its skip waits until it is there");
    } else if (was && !gate.waiting) {
        log(Level::Info, TARGET, "a cutscene is loaded after " + std::to_string((now - began) / 1000) + " ms" +
                                     (answer == Gate::Press ? ": the skip pressed meanwhile is given now" : ""));
    }
    if (answer == Gate::Keep) {
        pad.buttons &= ~A;
        typed.buttons &= ~A;
        std::erase_if(keys, a_key);
    } else if (answer == Gate::Press) {
        pad.buttons |= A;
    }
    return answer == Gate::Keep;
}

}  // namespace vicious::hle::input::skipgate
