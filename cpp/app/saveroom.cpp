// The title's saves get the memory they ask for.
//
// To build a save, or to take one in, the title asks its streaming for the
// memory, as for a piece of the world, and gives it up ("could not save")
// when none has come after 100 of its frames: 3.3 s at a console's 30 a
// second, under one at 120. With the streamed pool full the request stands
// among all that is refused for that long. So each request may wait WAIT_S
// at the rate the title runs at, and the pool is told of it, which lets it
// past the budget (cpp\gpu\memory\pager.cpp).
//
// The error a save ends with, which the title shows with no cause, is said in
// the log.
#include "app/saveroom.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <string>
#include <thread>
#include <utility>

#include "app/place.h"
#include "bridge/gpumem.h"

namespace vicious::app::saveroom {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_saveroom";

// The title's request (`request` lets go what it held before), its count of
// frames, and the error of its last save or load.
constexpr uintptr_t REQUEST = 0x142'0e90, FRAMES = 0xabb'ef44, ERROR_OF_LAST = 0x692'cf10;
constexpr uint32_t NO_ERROR_YET = 3;
// The calls that wait 100 frames: a kept picture's and a save's three.
constexpr std::array<uintptr_t, 4> CALLS = {0x262'7dab, 0x289'9580, 0x289'b61d, 0x289'cb49};

constexpr uint32_t WAIT_S = 15, LEAST_RATE = 30, MOST_RATE = 240;

uintptr_t g_base = 0;
// The most frames a second of the last ten seconds.
std::atomic<uint32_t> g_rate{60};

uint32_t word(uintptr_t rva) { return *reinterpret_cast<const volatile uint32_t*>(g_base + rva); }

// (`kind` and `flags`: the registers as the title left them.)
using Request = void (*)(void* request, uint64_t bytes, uint32_t kind, uint32_t flags, uint32_t frames);
void asked(void* request, uint64_t bytes, uint32_t kind, uint32_t flags, uint32_t frames) {
    vicious_gpu_pager_save_asked(bytes);
    reinterpret_cast<Request>(g_base + REQUEST)(request, bytes, kind, flags,
                                                std::max(frames, WAIT_S * g_rate.load(std::memory_order_relaxed)));
}

const char* meaning(uint32_t error) {
    switch (error) {
        case 9: return "its bytes could not be packed or written";
        case 10: return "no memory for the packed bytes";
        case 20: return "its memory did not come in time";
        case 21: return "its bytes could not be put together";
        case 22: return "the player's sign-in changed";
        default: return "a cause of the title's own";
    }
}

void look() {
    SetThreadDescription(GetCurrentThread(), L"vicious saves");
    std::array<uint32_t, 10> rates{};
    uint32_t frames = word(FRAMES), error = word(ERROR_OF_LAST);
    uint64_t at = GetTickCount64();
    for (size_t turn = 0;; turn++) {
        Sleep(1'000);
        const uint64_t now = GetTickCount64();
        const uint32_t count = word(FRAMES);
        rates[turn % rates.size()] = uint32_t(uint64_t(count - frames) * 1'000 / std::max<uint64_t>(now - at, 1));
        frames = count;
        at = now;
        g_rate.store(std::clamp(*std::ranges::max_element(rates), LEAST_RATE, MOST_RATE), std::memory_order_relaxed);
        const uint32_t ended = word(ERROR_OF_LAST);
        if (ended != std::exchange(error, ended) && ended != NO_ERROR_YET && ended != 0)
            hle::log(Level::Warn, TARGET, std::format("saves: the title ended a save or a load with error {}: {}", ended, meaning(ended)));
    }
}

}  // namespace

void install(std::string_view hash, uintptr_t base) {
    if (!place::known_build(hash)) return;
    g_base = base;
    size_t placed = 0;
    for (const uintptr_t rva : CALLS) {
        const uint32_t to = uint32_t(REQUEST - (rva + 5));
        const uint8_t old[5] = {0xe8, uint8_t(to), uint8_t(to >> 8), uint8_t(to >> 16), uint8_t(to >> 24)};
        if (const std::string why = place::call(base + rva, old, &asked); why.empty())
            placed++;
        else
            hle::log(Level::Warn, TARGET, std::format("saves: the request at title+{:#x} keeps its 100 frames: {}", rva, why));
    }
    if (placed == 0) return;
    hle::log(Level::Info, TARGET,
             std::format("saves: {} of {} requests for a save's memory wait up to {} s, not 100 frames, and are let past a full "
                         "streamed pool",
                         placed, CALLS.size(), WAIT_S));
    std::thread(look).detach();
}

}  // namespace vicious::app::saveroom
