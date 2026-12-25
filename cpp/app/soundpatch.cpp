// The title's sound code: the mix's lock, and the reverb's memory.
//
// The mix (title+0x5267720) takes the sound device's lock, and leaves at once
// where the device has no output (its word at 0x52C is 0). That way out
// (title+0x5267cfb) pops the registers and returns with the lock still taken:
// the next thread that wants the device waits for good, and the game with it.
// The function's other way out (title+0x5267c7f) does the same pops and ends
// in the lock's leave. The patch sends
// the early jump there. The jump and the way out it goes to are compared first.
// The title notes in one place (title+0x5a65430) that the output went or came
// back; each change is a line in the log, so a stop of the sound can be told
// from one of ours.
//
// The reverb's impulse responses live in a block of their own, made at
// title+0x5b52510: 10 MiB and 24 seconds of response on Series S, 30 MiB and
// 30 seconds on Series X. Series S gets the Series X's here (20 MiB
// more RAM).
#include "app/soundpatch.h"

#include <atomic>
#include <bit>
#include <cstring>
#include <string>

#include "app/place.h"
#include "hle/common.h"

namespace vicious::app::soundpatch {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::soundpatch";

constexpr uintptr_t EARLY_JUMP = 0x526'7747;
constexpr uint8_t EARLY_JUMP_CODE[6] = {0x0F, 0x84, 0xAE, 0x05, 0x00, 0x00};  // je title+5267cfb
constexpr uint8_t EARLY_JUMP_NOW[6] = {0x0F, 0x84, 0x32, 0x05, 0x00, 0x00};   // je title+5267c7f
// mov rcx,rdi; add rsp,468h; pops; vzeroupper; jmp the lock's leave
constexpr uintptr_t WAY_OUT = 0x526'7C7F;
constexpr uint8_t WAY_OUT_CODE[30] = {0x48, 0x89, 0xF9, 0x48, 0x81, 0xC4, 0x68, 0x04, 0x00, 0x00, 0x5B, 0x5D, 0x5F, 0x5E, 0x41,
                                      0x5C, 0x41, 0x5D, 0x41, 0x5E, 0x41, 0x5F, 0xC5, 0xF8, 0x77, 0xE9, 0x13, 0x5E, 0xB3, 0xFF};

constexpr uintptr_t OUTPUT_NOTED = 0x5A6'5430;
constexpr uint8_t OUTPUT_NOTED_ENTRY[7] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20};  // push rsi, rdi, rbx; sub rsp,20h

// test al,al (Series S); the seconds 18h or 1Eh, the bytes A00000h or
// 1E00000h, each by a cmovne.
constexpr uintptr_t REVERB_SIZES = 0x5B5'2524;
constexpr uint8_t REVERB_SIZES_CODE[28] = {0x84, 0xC0, 0xB8, 0x18, 0x00, 0x00, 0x00, 0xB9, 0x1E, 0x00, 0x00, 0x00, 0xBA, 0x00,
                                           0x00, 0xE0, 0x01, 0x0F, 0x45, 0xC8, 0xB8, 0x00, 0x00, 0xA0, 0x00, 0x0F, 0x45, 0xD0};
constexpr size_t SECONDS_MOVE = 17, BYTES_MOVE = 25;
constexpr uint8_t NOTHING[3] = {0x0F, 0x1F, 0x00};  // nop

using Noted = uint64_t (*)(uint64_t, uint64_t);
uintptr_t ORIGINAL_NOTED = 0;

// The title notes whether its sound has an output (`none` 1: it has not).
uint64_t output_noted(uint64_t device, uint64_t none) {
    static std::atomic<int> last{-1};
    static std::atomic<uint32_t> changes{0};
    const int now = uint8_t(none) != 0 ? 1 : 0;
    if (last.exchange(now, std::memory_order_relaxed) != now) {
        const uint32_t n = changes.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n <= 20 || std::has_single_bit(n))
            hle::log(now != 0 ? Level::Warn : Level::Info, TARGET,
                     std::string("sound: the game notes that its output ") + (now != 0 ? "is gone" : "is there") + " (" +
                         std::to_string(n) + " changes this run)");
    }
    return reinterpret_cast<Noted>(ORIGINAL_NOTED)(device, none);
}

void mix_lock(uintptr_t base) {
    if (const std::string error = place::detour(base + OUTPUT_NOTED, OUTPUT_NOTED_ENTRY, &output_noted, ORIGINAL_NOTED); !error.empty())
        hle::log(Level::Warn, TARGET, "sound: a lost output is not said in the log (" + error + ")");
    if (!place::same(base + WAY_OUT, WAY_OUT_CODE)) {
        hle::log(Level::Warn, TARGET, "sound: the mix's code differs; its early way out is left as it is");
        return;
    }
    if (const std::string error = place::patch(base + EARLY_JUMP, EARLY_JUMP_CODE, EARLY_JUMP_NOW); !error.empty())
        hle::log(Level::Warn, TARGET, "sound: the mix's early way out left as it is (" + error + ")");
    else
        hle::log(Level::Info, TARGET, "sound: the mix lets go of its lock where it leaves early");
}

void reverb_memory(uintptr_t base) {
    uint8_t now[sizeof REVERB_SIZES_CODE];
    std::memcpy(now, REVERB_SIZES_CODE, sizeof now);
    std::memcpy(now + SECONDS_MOVE, NOTHING, sizeof NOTHING);
    std::memcpy(now + BYTES_MOVE, NOTHING, sizeof NOTHING);
    if (const std::string error = place::patch(base + REVERB_SIZES, REVERB_SIZES_CODE, now); !error.empty())
        hle::log(Level::Warn, TARGET, "sound: the reverb's memory left as it is (" + error + ")");
    else
        hle::log(Level::Info, TARGET,
                 "sound: the reverb has Series X's memory on either console: 30 MiB, 30 s");
}

}  // namespace

void install(uintptr_t base) {
    mix_lock(base);
    reverb_memory(base);
}

}  // namespace vicious::app::soundpatch
