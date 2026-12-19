// The stall reports (stall.cpp, stallstacks.cpp, hoststall.cpp,
// renderlocks.cpp): what they share among themselves. Nothing here is
// called from outside the four; the other modules call the C exports of bridge/gpustall.h and hoststall.h.
#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bridge/gpumirror.h"

namespace vicious::gpu::commands {

// ---- stall.cpp ----

// What a thread is doing, as noted in its slot (the numbers the mirror's
// StallNote and the C exports use).
enum class Doing : uint32_t {
    Nothing = 0,
    Idle,
    GuardsLock,
    JournalLock,
    ReadingWait,
    ChangeWait,
    Handler,
    CardWait,
    LineWait,
    WideWait,
    PipelineWait,
    PipelineMake,
};
constexpr size_t DOINGS = 12;

// Adds `f` to the end-of-run summaries (stall's list, in the order asked).
void stall_on_exit(void (*f)());
// Milliseconds on the stall report's clock (since its first read).
uint64_t stall_now_ms();
// What `thread`'s slot notes now (not nothing), and for how long.
std::optional<std::string> stall_noted(uint32_t thread);
// Every slot noting a wait now (not nothing, not idle), short.
std::string stall_noted_all();
// Whether a thread of ours is in one of the layer's own waits now.
bool stall_wait_open();
// The name a thread was given (SetThreadDescription), "" for none.
std::string thread_name(uint32_t thread);
// Appends `lines` to stalls.log in VICIOUS_DATA_DIR (when it is set).
void to_stalls_log(const std::vector<std::string>& lines);
// host::submitting_now: where the submitting thread is.
std::string host_submitting_now();
// The frames begun so far.
uint64_t frame_now();

// Raises `a` to `v` when `v` is larger.
inline void raise_to(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (was < v && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}

// A text a sink is given, as a string.
template <typename F>
std::string sunk_text(F&& f) {
    std::string out;
    vicious_gpu_text_sink sink = [](void* ctx, const uint8_t* text, size_t len) {
        if (text) static_cast<std::string*>(ctx)->append(reinterpret_cast<const char*>(text), len);
    };
    f(sink, static_cast<void*>(&out));
    return out;
}

// ---- stallstacks.cpp ----

// Whether VICIOUS_STALL_STACKS is on (report or selftest).
bool stallstacks_on();
// Whether the stall watcher has work in stallstacks (either of its switches on).
bool stallstacks_watching();
// The thread that begins frames (stall's start runs on it at each frame).
void stallstacks_frame_thread(uint32_t thread);
// The stall watcher's tick (every 100 ms; `stalled`: since the last frame
// began, zero when one just did).
void stallstacks_tick(uint64_t frame, std::chrono::nanoseconds stalled);

// A civil date (proleptic Gregorian) of the days since 1970-01-01.
struct Civil {
    int64_t year;
    uint32_t month;
    uint32_t day;
};
constexpr Civil civil_from_days(int64_t days) {
    const int64_t z = days + 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    const int64_t d = doy - (153 * mp + 2) / 5 + 1;
    const int64_t m = mp < 10 ? mp + 3 : mp - 9;
    return Civil{yoe + era * 400 + (m <= 2 ? 1 : 0), uint32_t(m), uint32_t(d)};
}

// A signalled object's place among the last signals, by its handle's hash.
constexpr size_t STALL_SIGNALS = 4096;
constexpr size_t signal_index(size_t object) {
    return size_t(((uint64_t(object) >> 2) * 0x9E3779B97F4A7C15ull) >> 52) & (STALL_SIGNALS - 1);
}

}  // namespace vicious::gpu::commands
