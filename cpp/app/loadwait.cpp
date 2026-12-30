// The title's wait for a load to end, told to the streamed pool.
//
// Every load of the title's streaming holds a record until it is done. A
// thread that must have one while all are taken (title+0x9db960) wakes the
// loader, sleeps a millisecond and looks again, with no end. With the pool
// full the loads that hold the records are refused their memory, so the wait,
// the update thread's among them, lasts until something else gives some back.
// The call of that sleep comes here: the pool is told, and lends to the loads
// (cpp\gpu\memory\pager.cpp). A thread that gets its record at once never
// comes by.
#include "app/loadwait.h"

#include <intrin.h>

#include <atomic>
#include <string>

#include "app/place.h"
#include "bridge/gpumem.h"
#include "hle/input/input.h"

namespace vicious::app::loadwait {

namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_loadwait";

// The sleep, and its call in the wait.
constexpr uintptr_t SLEEP = 0x92'eca0, SLEEP_CALL = 0x9d'bac7;
constexpr uint8_t SLEEP_CALL_BYTES[5] = {0xe8, 0xd4, 0x31, 0xf5, 0xff};

uintptr_t g_base = 0;

// (Somebody tells tribe to sit. Remember whose mouth it was.)
constexpr uintptr_t SIT = 0x222'69B0;
constexpr uint8_t SIT_IS[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x89, 0xCB};
std::atomic<uintptr_t> g_sit{0};
void* sit(uint32_t kind) {
    hle::input::unpause::asked(kind & 0xFF, reinterpret_cast<uintptr_t>(_ReturnAddress()) - g_base);
    return reinterpret_cast<void* (*)(uint32_t)>(g_sit.load(std::memory_order_relaxed))(kind);
}

void waits(uint32_t ms) {
    vicious_gpu_pager_load_waits();
    reinterpret_cast<void (*)(uint32_t)>(g_base + SLEEP)(ms);
}

}  // namespace

void install(std::string_view hash, uintptr_t base) {
    if (!place::known_build(hash)) return;
    g_base = base;
    if (const std::string why = place::call(base + SLEEP_CALL, SLEEP_CALL_BYTES, &waits); !why.empty())
        hle::log(Level::Warn, TARGET, "loads: the title's wait for one to end is not seen: " + why);
    if (const std::string why = place::detour(base + SIT, SIT_IS, &sit, g_sit); !why.empty())
        hle::log(Level::Warn, TARGET, "loads: who holds the world is not seen: " + why);
}

}  // namespace vicious::app::loadwait
