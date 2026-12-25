// The title's pools of the objects its worker threads take.
//
// At its start the title makes three pools, of objects of 192, 544 and 224
// bytes, each from a size its configuration gives: it asks a lookup
// (title+0x50cef40) for the size kept under the hash of the pool's name. A
// worker that finds a pool's free list empty (its head the empty mark
// 0x1FFFE) stops the title at its own assertion (title+0x5248f91), several
// workers at once; on another build of this layer a session ended so after
// 27 minutes. The three calls of the lookup are aimed at sized(), which asks
// the lookup and answers twice its size, at most what the pools' 17-bit free
// lists can number and never less than asked.
//
// The title's other reader of these sizes (title+0x5ca7ea0) only adds them
// into a total nothing reads by address, so it is left as it is.
//
// Every byte relied on is compared first: the lookup's entry, each call and
// the `mov r8d, <hash>` naming its pool before it. On a difference nothing is
// placed and the pools are the title's.
#include "app/workerpools.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>

#include "app/place.h"
#include "hle/common.h"

namespace vicious::app::workerpools {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::workerpools";

// The lookup of a size by the hash of a pool's name: (buckets, count, hash,
// the size where none is set) -> size.
constexpr uintptr_t LOOKUP = 0x50C'EF40;
constexpr uint8_t LOOKUP_START[6] = {0x85, 0xD2, 0x74, 0x2A, 0x41, 0x89};
// The most objects a pool's free list can number: 17-bit indices, 0x1FFFE the
// empty mark.
constexpr uint32_t MOST = 0x1'FFF0;
constexpr uint32_t TIMES = 2;

struct Pool {
    uintptr_t call;   // the call of the lookup asking its size
    uintptr_t names;  // the mov r8d, <hash> before it
    uint32_t hash;
    uintptr_t global; // where the title keeps the pool once made
    uint32_t bytes;   // each object's size
};

constexpr std::array<Pool, 3> POOLS = {{
    {0x5AB'B940, 0x5AB'B92D, 0x1EFC'75E3, 0x98F'14D0, 0xC0},
    {0x5AB'BA40, 0x5AB'BA2D, 0xDA79'3F18, 0x98F'14D8, 0x220},
    {0x5AB'BE40, 0x5AB'BE2D, 0x89FD'A7D2, 0x98F'14E0, 0xE0},
}};

using Lookup = uint32_t (*)(uintptr_t, uint32_t, uint32_t, uint32_t);

std::atomic<uintptr_t> LOOKUP_AT{0};

// The room for a pool its configuration gives `asked` objects: twice as
// many, at most MOST, never fewer than asked.
constexpr uint32_t grown(uint32_t asked) {
    const uint64_t wanted = uint64_t(asked) * TIMES;
    const uint32_t most = std::max(asked, MOST);
    return uint32_t(std::min<uint64_t>(wanted, most));
}
static_assert(grown(0) == 0 && grown(1) == 2 && grown(20'000) == 40'000);
static_assert(grown(MOST / 2 + 1) == MOST && grown(MOST) == MOST && grown(MOST + 5) == MOST + 5);

// In place of the lookup at the three calls: its answer, grown for the three
// pools.
uint32_t sized(uintptr_t buckets, uint32_t count, uint32_t hash, uint32_t fallback) {
    const auto lookup = reinterpret_cast<Lookup>(LOOKUP_AT.load(std::memory_order_acquire));
    const uint32_t asked = lookup(buckets, count, hash, fallback);
    for (size_t i = 0; i < POOLS.size(); ++i) {
        if (POOLS[i].hash != hash) continue;
        const uint32_t room = grown(asked);
        hle::log(Level::Info, TARGET,
                 "worker pools: a pool of " + std::to_string(POOLS[i].bytes) + "-byte objects made larger than its "
                 "configuration asks asked=" + std::to_string(asked) + " room=" + std::to_string(room));
        return room;
    }
    return asked;
}

#ifdef VICIOUS_DIAGNOSTICS
// A pool's room (objects) and its objects in use.
constexpr uintptr_t ROOM_AT = 0xC, USED_AT = 0x10;

// N bytes of this process at `at`, false where they cannot be read.
template <class T>
bool read(uintptr_t at, T& out) {
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), &out, sizeof out, &got) != 0 &&
           got == sizeof out;
}

// One pool as used/most/room, `-` before the title made it.
std::string told(uintptr_t base, size_t i) {
    uint64_t made = 0;
    if (!read(base + POOLS[i].global, made) || made < 0x1'0000) return "-";
    uint32_t used = 0, room = 0;
    if (!read(uintptr_t(made) + USED_AT, used) || !read(uintptr_t(made) + ROOM_AT, room)) return "-";
    static std::array<uint32_t, 3> peak{};  // (one thread asks)
    peak[i] = std::max(peak[i], used);
    return std::to_string(used) + "/" + std::to_string(peak[i]) + "/" + std::to_string(room);
}

void line_thread(uintptr_t base) {
    std::thread([base] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(30));
            hle::log(Level::Info, TARGET,
                     "worker pools: in use / most since the start / room objects_192=" + told(base, 0) +
                         " objects_544=" + told(base, 1) + " objects_224=" + told(base, 2));
        }
    }).detach();
}
#endif

}  // namespace

void install(uintptr_t base) {
    bool same = place::same(base + LOOKUP, LOOKUP_START);
    for (const Pool& p : POOLS) {
        uint8_t names[6] = {0x41, 0xB8};
        std::memcpy(names + 2, &p.hash, 4);
        same = same && place::same(base + p.names, names);
    }
    if (!same) {
        hle::log(Level::Warn, TARGET, "worker pools: the title's pool-size code differs; pools as the title makes them");
        return;
    }
    LOOKUP_AT.store(base + LOOKUP, std::memory_order_release);
    int placed = 0;
    for (const Pool& p : POOLS) {
        const int64_t rel = int64_t(base + LOOKUP) - int64_t(base + p.call + 5);
        uint8_t old[5] = {0xE8};
        const int32_t rel32 = int32_t(rel);
        std::memcpy(old + 1, &rel32, 4);
        if (const std::string error = place::call(base + p.call, old, &sized); !error.empty())
            hle::log(Level::Warn, TARGET,
                     "worker pools: a pool's size call not taken (" + error + "); it keeps the size asked");
        else
            ++placed;
    }
    hle::log(Level::Info, TARGET, "worker pools: " + std::to_string(placed) + " of 3 made twice the size asked");
#ifdef VICIOUS_DIAGNOSTICS
    line_thread(base);
#endif
}

}  // namespace vicious::app::workerpools
