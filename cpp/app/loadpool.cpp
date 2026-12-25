// The world load's pool phase, one worker at a time.
//
// The function at title+0x5247960 fills the pools a loading world needs. Up to
// eight of the title's workers run it at once, over the same pools, bit sets
// and hash tables, and take no lock: one can free what another still reads (a
// crash while loading). Here a worker waits for the one before it. A thread
// that comes in again from inside goes on: the lock is one a thread may take
// again. It takes no other lock of ours.
#include "app/loadpool.h"

#include <windows.h>

#include <atomic>

#include "app/place.h"
#include "hle/common.h"

namespace vicious::app::loadpool {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::loadpool";

constexpr uintptr_t POOL_PHASE = 0x524'7960;
constexpr uint8_t POOL_PHASE_ENTRY[16] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,   // push r15..r12
                                          0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x48};  // push rsi..rbx; sub rsp,48h

using PoolPhase = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t);

uintptr_t ORIGINAL = 0;
CRITICAL_SECTION ONE;

uint64_t pool_phase(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    if (!TryEnterCriticalSection(&ONE)) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            hle::log(Level::Info, TARGET, "world load: two workers met in the pool phase; the second waits");
        EnterCriticalSection(&ONE);
    }
    const uint64_t r = reinterpret_cast<PoolPhase>(ORIGINAL)(a, b, c, d);
    LeaveCriticalSection(&ONE);
    return r;
}

}  // namespace

void install(uintptr_t base) {
    // (never deleted: a worker may be inside when the process ends)
    InitializeCriticalSectionAndSpinCount(&ONE, 4000);
    if (const std::string error = place::detour(base + POOL_PHASE, POOL_PHASE_ENTRY, &pool_phase, ORIGINAL); !error.empty())
        hle::log(Level::Warn, TARGET, "world load: its pool phase left as it is (" + error + ")");
    else
        hle::log(Level::Info, TARGET, "world load: its pool phase is run by one worker at a time");
}

}  // namespace vicious::app::loadpool
