// What the layer keeps spare between frames, and when it stops: the host's
// command allocators (allocators.cpp) and the draw states of lists that have
// run (list/list.cpp). Both grow to what the largest frame, a loading one,
// asks for at once, and that memory stayed for the whole run.
#pragma once

#include <cstddef>
#include <cstdint>

namespace vicious::gpu::memory {

// The driver keeps an allocator's memory at the size of the most it ever
// recorded, its reset included. One goes instead of back to the free ones
// when it recorded more than `lists` lists since its reset, when `free` of
// its kind lie free, or when it is old (`resets`, and up to 127 more by its
// number, so the ones made together do not go together) with `spare` others
// free, so none has to be made for it at once. Limits much tighter than
// these make and end allocators in every frame, each a call into the driver.
struct AllocatorCap {
    size_t free = 96;
    uint32_t lists = 512;
    uint32_t resets = 1024;
    size_t spare = 16;
};

enum class AllocatorEnd : uint32_t { Kept, Grown, Many, Old, Unneeded };

inline AllocatorEnd allocator_end(const AllocatorCap& cap, uint64_t number, uint32_t lists, uint32_t resets,
                                  size_t free) {
    if (lists > cap.lists) return AllocatorEnd::Grown;
    if (free >= cap.free) return AllocatorEnd::Many;
    if (resets >= cap.resets + number % 128 && free >= cap.spare) return AllocatorEnd::Old;
    return AllocatorEnd::Kept;
}

// How many of a kind's free allocators go, of the `low` that were free all
// through the last while: none of them was needed in it (the last one given
// back is taken first, so the same ones lie at the bottom). `spare` stay.
inline size_t allocators_unneeded(const AllocatorCap& cap, size_t low) {
    return low > cap.spare ? low - cap.spare : 0;
}

// Whether a spare draw state of `bytes` is kept beside `count` others of
// `held` bytes: under `most_count`, and within SPARE_STATES_BYTES once there
// are SPARE_STATES_LEAST, about what the lists in flight take.
constexpr size_t SPARE_STATES_LEAST = 128;
constexpr uint64_t SPARE_STATES_BYTES = 64ull << 20;

inline bool spare_state_kept(size_t count, uint64_t held, uint64_t bytes, size_t most_count) {
    if (count >= most_count) return false;
    return count < SPARE_STATES_LEAST || held + bytes <= SPARE_STATES_BYTES;
}

// How many spare draw states go, of the `low` that lay spare all through the
// last while (the last one given back is taken first here too).
inline size_t spare_states_unneeded(size_t low) {
    return low > SPARE_STATES_LEAST ? low - SPARE_STATES_LEAST : 0;
}

}  // namespace vicious::gpu::memory
