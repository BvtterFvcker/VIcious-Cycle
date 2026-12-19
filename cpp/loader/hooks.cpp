// Per-build addresses in known title builds (cpp\bridge\loader.h).
//
// Only per-build offsets live here (nothing of the title itself). Every
// lookup checks the build's hash first.
#include <cstring>

#include "bridge/loader.h"

namespace {

// The first 8 bytes (16 hex digits) of the BLAKE3 of the Series X 1.0.2.1
// executable.
constexpr uint8_t kBuild_1_0_2_1[8] = {0xb9, 0x9f, 0x87, 0x6b, 0x74, 0xd4, 0xa7, 0x7f};

// The watchdog's heartbeat (title+0x71b6338): a time three of the title's
// functions store there as it advances. The watchdog thread looks at it
// once a second and ends the process when it has not changed for 30 looks
// in a row, or when a section the title marked as GPU work has been open
// for 300 s (the loop's first form only). The handler it calls decodes
// "GPU Loc Sig" and writes 0x4d8bd421 to address 0: the kill the crash
// reports show. Only the watchdog reads the heartbeat, and only to see
// whether it changed, so a value written to it from outside counts as the
// title advancing.
constexpr uintptr_t kHeartbeat = 0x71b6338;

}  // namespace

extern "C" uintptr_t vicious_loader_watchdog_heartbeat(uintptr_t base, const uint8_t hash[32]) {
    return std::memcmp(hash, kBuild_1_0_2_1, sizeof kBuild_1_0_2_1) == 0 ? base + kHeartbeat : 0;
}
