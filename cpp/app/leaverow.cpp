// The title's own "Exit Game" row in its pause menu, shown (VICIOUS_LEAVE_ROW=1,
// the player's choice). The menu has the row and shows it on a PC alone: as the
// menu opens it hands the row a yes or no that says which platform this is; here
// it is always handed yes. Chosen, the row sends a script event, which the title
// answers on a PC only; that event is taken here and the game ends as with its
// window's close button (hle\lifecycle.cpp: the saves are on disk first). Every
// other event goes to the title's function. All or nothing, each byte compared
// first.
#include "app/leaverow.h"

#include <cstring>
#include <string>

#include "app/place.h"
#include "hle/common.h"
#include "hle/lifecycle.h"

namespace vicious::app::leaverow {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_leaverow";

// mov edx, r14d; call the row's setter: with mov dl, 1; nop in place of the first.
constexpr uintptr_t SHOWN = 0x235'6CC2;
constexpr uint8_t SHOWN_BY_PLATFORM[8] = {0x44, 0x89, 0xF2, 0xE8, 0xB6, 0x66, 0x05, 0x00};
constexpr uint8_t SHOWN_ALWAYS[8] = {0xB2, 0x01, 0x90, 0xE8, 0xB6, 0x66, 0x05, 0x00};
// The setter called there: add rcx, 0Ch; its tail call.
constexpr uintptr_t SETTER = 0x23A'D380;
constexpr uint8_t SETTER_CODE[15] = {0x48, 0x83, 0xC1, 0x0C, 0x41, 0xB8, 0xD2, 0x6A, 0xC4, 0x01, 0xE9, 0xB1, 0xFE, 0xFF, 0xFF};
// The script event's function and the one place of the table that holds it.
constexpr uintptr_t EVENT = 0x27D'D320, EVENT_PLACE = 0x62F'1010;
constexpr uint8_t EVENT_CODE[11] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x38, 0x48, 0x8D, 0x7C, 0x24, 0x20};
constexpr size_t EVENT_NAME = 0x20;               // the event's name in its state, hashed
constexpr uint32_t EXIT_GAME = 0xF352'993A;

uintptr_t BASE = 0;

void event(uint8_t* state) {
    uint32_t name;
    std::memcpy(&name, state + EVENT_NAME, sizeof name);
    if (name == EXIT_GAME) {
        hle::log(Level::Info, TARGET, "leave row: chosen in the pause menu; the game ends");
        return hle::end_title("Exit Game in the pause menu", [] {});
    }
    reinterpret_cast<void (*)(uint8_t*)>(BASE + EVENT)(state);
}

}  // namespace

void install(uintptr_t base) {
    if (hle::env_trimmed("VICIOUS_LEAVE_ROW").value_or("") != "1") return;
    const auto is = [&](uintptr_t rva, const auto& code) {
        return std::memcmp(reinterpret_cast<const void*>(base + rva), code, sizeof code) == 0;
    };
    const auto bytes_of = [](uintptr_t v, uint8_t (&out)[8]) { std::memcpy(out, &v, 8); };
    uint8_t theirs[8], ours[8];
    bytes_of(base + EVENT, theirs);
    bytes_of(reinterpret_cast<uintptr_t>(&event), ours);
    std::string why;
    if (!is(SHOWN, SHOWN_BY_PLATFORM) || !is(SETTER, SETTER_CODE) || !is(EVENT, EVENT_CODE) || !is(EVENT_PLACE, theirs)) {
        why = "the title's code is not the known one";
    } else {
        BASE = base;
        why = place::patch(base + EVENT_PLACE, theirs, ours);
        // (The row alone, without its answer, would do nothing.)
        if (why.empty()) why = place::patch(base + SHOWN, SHOWN_BY_PLATFORM, SHOWN_ALWAYS);
    }
    hle::log(why.empty() ? Level::Info : Level::Warn, TARGET,
             why.empty() ? std::string("leave row: Exit Game stands in the pause menu (VICIOUS_LEAVE_ROW=1)")
                         : "leave row: not placed: " + why);
}

}  // namespace vicious::app::leaverow
