// Ctrl+F8 writes a numbered mark into the log, with a beep, so a moment worth
// a look (a hitch, the start of a drive) can be found among the periodic lines
// afterwards. In builds with diagnostics only (run.cpp starts it there), on
// by default; VICIOUS_LOG_MARK=0 turns it off. A thread of its
// own reads the keys' state 20 times a second and does nothing else; the
// title still gets the keys.
#include "app/logmark.h"

#include <windows.h>

#include <string>
#include <thread>

#include "hle/common.h"

namespace vicious::app::logmark {

using hle::Level;

namespace {

constexpr std::string_view TARGET = "app_logmark";

bool down(int key) { return (uint16_t(GetAsyncKeyState(key)) & 0x8000) != 0; }

void watch() {
    SetThreadDescription(GetCurrentThread(), L"vicious-logmark");
    bool held = false;
    uint32_t n = 0;
    for (;;) {
        Sleep(50);
        const bool pressed = down(VK_CONTROL) && down(VK_F8);
        if (pressed && !held) {
            n += 1;
            hle::log(Level::Info, TARGET, "log mark: MARK " + std::to_string(n));
            MessageBeep(MB_OK);
        }
        held = pressed;
    }
}

}  // namespace

void start() {
    if (const auto v = hle::env_trimmed("VICIOUS_LOG_MARK"); v && *v == "0") return;
    try {
        std::thread(watch).detach();
    } catch (...) {
        hle::log(Level::Warn, TARGET, "log mark: its thread was not made");
        return;
    }
    hle::log(Level::Info, TARGET, "log mark: Ctrl+F8 writes a numbered mark into the log (VICIOUS_LOG_MARK=0 turns it off)");
}

}  // namespace vicious::app::logmark
