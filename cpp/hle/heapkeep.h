// VICIOUS_HEAPL_KEEP: the title's small-block CPU heap ("heap L") left
// mapped between frames, or only watched (heapkeep.cpp). xmem calls in here
// at every reservation and every change of physical-page mapping.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>

namespace vicious::hle::heapkeep {

// Any value but unset or 0.
bool on();

// XMemVirtualAlloc reserved [at, at + size) with these arguments.
void reserved(uintptr_t at, size_t size, uint32_t kind, uint64_t flags, uint32_t protect);

// Times one XMemMapPhysicalPages call from its making to its end, by the
// calling thread's class; does nothing when the switch is off.
class Timed {
public:
    Timed(uintptr_t base, size_t n, bool unmap);
    ~Timed();
    Timed(const Timed&) = delete;
    Timed& operator=(const Timed&) = delete;
    bool active() const { return active_; }

private:
    bool active_ = false;
    int kind_ = 0;
    uint64_t pages_ = 0;
    std::chrono::steady_clock::time_point started_{};
};

// A change of heap L's mapping about to be made, under xmem's table:
// `n` pages at `base`, `pages` null to clear them; `shown` whether a view
// shows `base` now.
void change(uintptr_t base, size_t n, const uintptr_t* pages, bool shown);
// A heap-L map just made (not a clear).
void mapped(uintptr_t base, size_t n);

}  // namespace vicious::hle::heapkeep
