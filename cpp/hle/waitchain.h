// The title's waits and who ended each, kept while the long frame look
// (VICIOUS_FREEZE_LOOK, cpp\app\simsample.cpp) is on: from the end of a long
// frame the way back through the threads that kept it is followed, each
// wait's last signaller next. Off, a call is one look at a flag.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

namespace vicious::hle::waitchain {

// Addresses in the title's code found on a stack, nearest first (0: none).
using Places = std::array<uintptr_t, 8>;

struct Wait {
    double began = 0, ended = 0;  // ms of the performance counter
    Places at{};                  // where it waited
    uint32_t by = 0;              // the thread that signalled the object last (0: none known)
    double signalled = 0;
    Places from{};                // where that thread signalled it
};

extern std::atomic<bool> g_on;
inline bool on() { return g_on.load(std::memory_order_relaxed); }

// Starts keeping them; [lo, hi) is the title's code.
void start(uintptr_t lo, uintptr_t hi);
double now_ms();
// The calling thread is about to signal `object`.
void signalled(uintptr_t object);
// The calling thread waited for `object` from `began` until now; `got`: the
// object ended it (not the timeout).
void waited(uintptr_t object, double began, bool got);
// The last wait of `thread` that ended after `after` and at `before` or sooner.
std::optional<Wait> last_of(uint32_t thread, double after, double before);

}  // namespace vicious::hle::waitchain
