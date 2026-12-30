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
//
// The mix goes to Windows through a ring of 4 blocks of 256 samples (its size
// at the device's object + 0xe10, set at title+0x1e7f5bd; everything that
// follows takes it from there). Windows asks for a device's step at once: 480
// samples on most, 960 and more on some headsets and televisions, for which the
// ring never holds enough: the sound stands, and the game waits for it. The
// ring gets two blocks more than a step fills, 4 at least, and as many as
// VICIOUS_SOUND_BLOCKS says (8: 43 ms in place of 21). A block that the ring
// holds to the last sample is taken: both of the title's loops passed it over.
//
// The output's loop (title+0x43adc40, or the mix's own at title+0x43ae310)
// waits 100 ms at a time for Windows to ask for samples. Is it asked later
// than that, as after a long frame, the title opens the output again: up to a
// second of silence. Here it does so only once nothing has been asked for 2 s;
// an output that went away is told to the title by Windows itself.
//
// With no output at all the title goes silent, and an output that comes back
// ends that only where the game had started without one. The end of its
// opening (title+0x1da87c0) ends it here in every case.
//
// The threads of the mix and of the output rest 1 to 10 ms between two looks
// (title+0x1e951b6, +0x43ae2a8, +0x43adde6). They join Windows' class for
// sound, so that they wake in time on a busy PC, and rest on a timer that ends
// to a tenth of a millisecond: Windows' plain sleep ends most of one late, and a
// block of the mix lasts 5.3 ms.
#include "app/soundpatch.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstring>
#include <format>
#include <string>
#include <vector>

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>

#include "app/place.h"
#include "app/soundout.h"
#include "bridge/gpupresent.h"
#include "core/looks.h"
#include "core/tally.h"
#include "hle/audio/audio.h"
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

// The ring's blocks for the title's `device`, written at `size`.
void ring_sized(uint32_t* size, IMMDevice* device) {
    constexpr uint32_t MOST = 16, BLOCK = 256, RATE = 48'000;
    static const uint32_t LEAST = [] {
        const std::string asked = hle::env_trimmed("VICIOUS_SOUND_BLOCKS").value_or("");
        return asked == "8" ? 8u : 4u;
    }();
    uint32_t blocks = LEAST;
    IAudioClient* client = nullptr;
    REFERENCE_TIME step = 0, least = 0;  // of 100 ns
    if (device && SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) &&
        client) {
        if (SUCCEEDED(client->GetDevicePeriod(&step, &least)) && step > 0)
            blocks = uint32_t(std::clamp<uint64_t>(uint64_t(step) * RATE / 10'000'000 / BLOCK + 2, LEAST, MOST));
        client->Release();
    }
    *size = blocks;
    hle::log(Level::Info, TARGET,
             "sound: the device takes " + std::to_string(step / 10'000) + " ms at once: a ring of " +
                 std::to_string(blocks) + " blocks");
}

void ring(uintptr_t base) {
    constexpr uint8_t SET[10] = {0xC7, 0x81, 0x10, 0x0E, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00};  // mov [rcx + 0xe10], 4
    std::vector<uint8_t> code = {
        0x50, 0x52, 0x51,                          // push rax; push rdx; push rcx
        0x48, 0x81, 0xC1, 0x10, 0x0E, 0x00, 0x00,  // add rcx, 0xe10
        0x4C, 0x89, 0xF2,                          // mov rdx, r14  (the device)
        0x48, 0x83, 0xEC, 0x20,                    // sub rsp, 0x20
        0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,        // mov rax, ring_sized
        0xFF, 0xD0,                                // call rax
        0x48, 0x83, 0xC4, 0x20,                    // add rsp, 0x20
        0x59, 0x5A, 0x58, 0xC3,                    // pop rcx; pop rdx; pop rax; ret
    };
    const uint64_t at = reinterpret_cast<uintptr_t>(&ring_sized);
    std::memcpy(code.data() + 19, &at, sizeof at);
    if (const std::string error = place::stub(base + 0x1E7'F5BD, SET, code); !error.empty())
        hle::log(Level::Warn, TARGET, "sound: the ring keeps the title's 4 blocks (" + error + ")");
    // cmp rcx, rax; jae: what is needed against what is there.
    constexpr uint8_t PASSED[5] = {0x48, 0x39, 0xC1, 0x73, 0x14}, TAKEN[5] = {0x48, 0x39, 0xC1, 0x77, 0x14};
    for (const uintptr_t rva : {uintptr_t(0x43A'E053), uintptr_t(0x43A'E4A5)})
        if (const std::string error = place::patch(base + rva, PASSED, TAKEN); !error.empty())
            hle::log(Level::Warn, TARGET, "sound: a ring with exactly enough is passed over (" + error + ")");
}

uintptr_t BASE = 0;

template <class T>
T& title(uintptr_t rva) {
    return *reinterpret_cast<T*>(BASE + rva);
}

// The title's question whether its output is lost, asked where Windows was
// more than 100 ms late: 1 opens it again, and so does a fourth time in a row
// whatever the answer.
uint8_t output_lost(uintptr_t device) {
    constexpr uintptr_t ASK = 0x43A'E1A0, CLOCK_MS = 0x4E4'BA80, SERVED_MS = 0x9AE'A538, LATE = 0x9AE'A940;
    constexpr uint32_t PATIENCE_MS = 2'000;
    static core::Look waited, opened;
    const uint32_t late = reinterpret_cast<uint32_t (*)()>(BASE + CLOCK_MS)() - title<volatile uint32_t>(SERVED_MS);
    if (late < PATIENCE_MS) {
        title<volatile uint32_t>(LATE) = 1;
        waited.seen("app_soundpatch", "Windows asked late for sound, the output kept", [&] { return std::format(" ({} ms)", late); });
        return 0;
    }
    opened.seen("app_soundpatch", "the output not asked for 2 s, the title's own check", [&] { return std::format(" ({} ms)", late); });
    return reinterpret_cast<uint8_t (*)(uintptr_t)>(BASE + ASK)(device);
}

// The end of the title's opening of an output, where it lets go of the
// output's lock.
void output_opened(uintptr_t lock) {
    constexpr uintptr_t LET_GO = 0x4D9'DAB0, STARTED_WITHOUT = 0x9AE'A330;
    constexpr size_t LOCK = 0x3'CEF0, SILENT = 0x3'CDF9, OUTPUTS = 0x3'DD80;
    reinterpret_cast<void (*)(uintptr_t)>(BASE + LET_GO)(lock);
    const uintptr_t device = lock - LOCK;
    if (*reinterpret_cast<volatile uint8_t*>(device + SILENT) == 0 || *reinterpret_cast<volatile uint32_t*>(device + OUTPUTS) == 0 ||
        title<volatile uint8_t>(STARTED_WITHOUT) == 1)
        return;
    hle::log(Level::Info, TARGET, "sound: an output is there again; the game's silence ends");
    reinterpret_cast<Noted>(BASE + OUTPUT_NOTED)(device, 0);
}

// The longest the picture stood while a cutscene played, seen from the mix.
void picture_look() {
    constexpr uintptr_t CUTSCENE = 0x745'0E00;  // the length of its list's state, 0 with none
    static uint64_t shown = 0, since = 0, most = 0;
    static core::Look stood;
    const uint64_t now = GetTickCount64(), frames = vicious_gpu_perf_frames();
    if (frames != shown || title<volatile uint16_t>(CUTSCENE) == 0) {
        const uint64_t ms = now - since;
        if (frames != shown && shown != 0 && since != 0 && ms >= 250 && title<volatile uint16_t>(CUTSCENE) != 0) {
            most = std::max(most, ms);
            stood.seen("app_soundpatch", "the picture stood 250 ms or more in a cutscene",
                       [&] { return std::format(" ({} ms, the longest {} ms)", ms, most); });
        }
        shown = frames;
        since = now;
    }
}

// `ms` milliseconds on this thread's own timer; false where Windows has none.
bool rest_exactly(uint32_t ms) {
    thread_local const HANDLE timer =
        CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    LARGE_INTEGER due;
    due.QuadPart = -int64_t(ms) * 10'000;
    return timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) && WaitForSingleObject(timer, INFINITE) == WAIT_OBJECT_0;
}

// The rest between two looks of the title's sound threads.
void rest(uint32_t ms, bool mix) {
    thread_local bool raised = false;
    if (!raised) {
        raised = true;
        hle::log(Level::Info, TARGET, std::format("sound: the thread of the {}: {}", mix ? "mix" : "output", hle::audio::raise_this_thread()));
    }
    static core::Tally late[2];
    if (mix) picture_look();
    const auto due = core::Tally::Clock::now() + std::chrono::milliseconds(ms);
    const bool counted = ms >= 1 && ms <= 10;
    if (!counted || !rest_exactly(ms)) reinterpret_cast<void (*)(uint32_t)>(BASE + 0x92'ECA0)(ms);
    // (Only what came later than asked.)
    if (counted)
        late[mix].done("app_soundpatch", mix ? "the mix's rests, how late they ended" : "the output's rests, how late they ended",
                       std::min(due, core::Tally::Clock::now()));
}
void rest_of_mix(uint32_t ms) { rest(ms, true); }
void rest_of_output(uint32_t ms) { rest(ms, false); }

// The update's wait for one of the two places its sound orders go in.
void orders_wait(uint32_t client) {
    static core::Tally waits;
    const auto from = core::Tally::Clock::now();
    reinterpret_cast<void (*)(uint32_t)>(BASE + 0x3A'80B0)(client);
    waits.done("app_soundpatch", "the update's waits for a free place for its sound orders", from);
}

void threads(uintptr_t base) {
    BASE = base;
    struct Site {
        uintptr_t rva;
        uint8_t code[5];
        place::Hook hook;
        const char* what;
    };
    const Site sites[] = {
        {0x43A'DF07, {0xE8, 0x94, 0x02, 0x00, 0x00}, &output_lost, "a late output is opened again at once"},
        {0x43A'E52A, {0xE8, 0x71, 0xFC, 0xFF, 0xFF}, &output_lost, "a late output is opened again at once"},
        {0x1DA'87C0, {0xE8, 0xEB, 0x52, 0xFF, 0x02}, &output_opened, "an output that comes back may stay silent"},
        {0x1E9'51B6, {0xE8, 0xE5, 0x9A, 0xA9, 0xFE}, &rest_of_mix, "the mix's thread stays as the title made it"},
        {0x43A'E2A8, {0xE8, 0xF3, 0x09, 0x58, 0xFC}, &rest_of_mix, "the mix's thread stays as the title made it"},
        {0x43A'DDE6, {0xE8, 0xB5, 0x0E, 0x58, 0xFC}, &rest_of_output, "the output's thread stays as the title made it"},
    };
    for (const Site& s : sites)
        if (const std::string error = place::call(base + s.rva, s.code, s.hook); !error.empty())
            hle::log(Level::Warn, TARGET, std::string("sound: ") + s.what + " (" + error + ")");
    // A jump at a function's end, as a call before its return.
    constexpr uint8_t JUMP[5] = {0xE9, 0x0B, 0x00, 0x00, 0x00};
    std::vector<uint8_t> code = {0x48, 0x83, 0xEC, 0x20, 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20, 0xC3};
    const uint64_t at = reinterpret_cast<uintptr_t>(&orders_wait);
    std::memcpy(code.data() + 6, &at, sizeof at);
    if (const std::string error = place::stub(base + 0x3A'80A0, JUMP, code); !error.empty())
        hle::log(Level::Warn, TARGET, "sound: the waits for the sound orders are not counted (" + error + ")");
}

}  // namespace

void install(uintptr_t base) {
    ring(base);
    mix_lock(base);
    reverb_memory(base);
    threads(base);
    soundout::install(base);
}

}  // namespace vicious::app::soundpatch
