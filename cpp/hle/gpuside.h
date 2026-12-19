// The graphics layer as the console services ask it: its C names
// (cpp\bridge\gpu*.h) and the small rules kept around them (a switch read
// once, a title wait noted or timed while it runs, a memory-map call timed).
#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <source_location>
#include <string_view>

#include "bridge/gpu.h"
#include "bridge/gpuhost.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupresent.h"
#include "bridge/gpustall.h"
#include "bridge/gpuviews.h"
#include "bridge/hle.h"
#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

namespace vicious::hle::gpu {

// Whether this is a diagnostics build (read once).
inline bool diagnostics_build() {
    static const bool on = vicious_hle_diagnostics() != 0;
    return on;
}

// Frames begun, the layer's count.
inline uint64_t frame() { return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed); }

// Whether the title runs as a Series S (else a Series X).
inline bool series_s() { return vicious_gpu_console_current() != 0; }

// The title memory the console gives, GPU-optimal and standard bytes.
inline void title_memory(size_t* gpu_optimal, size_t* standard) {
    vicious_gpu_console_title_memory(series_s() ? 1 : 0, gpu_optimal, standard);
}

// ---- the stall watcher (VICIOUS_STALL_STACKS) and the frame waits (VICIOUS_SUBMIT_SPLIT) ----

// VICIOUS_STALL_STACKS, read once.
inline bool stalls_on() {
    static const bool on = vicious_gpu_stallstacks_on() != 0;
    return on;
}

// `call(context)` with the stall watcher noting the title thread's wait
// while it runs: `kind` 1 one object, 2 several, 3 a critical section, 4 an
// SRW lock, 6 a file read, any other a sleep.
inline void stall_wait(uint32_t kind, uintptr_t object, uint64_t arg, uintptr_t caller, void (*call)(void* context),
                       void* context) {
    if (!stalls_on()) {
        call(context);
        return;
    }
    const uint32_t noted = (kind >= 1 && kind <= 4) || kind == 6 ? kind : 5;
    uint32_t before = 0;
    const size_t slot = vicious_gpu_stallstacks_title_wait(noted, object, arg, caller, &before);
    call(context);
    if (slot != 0) vicious_gpu_stallstacks_title_wait_end(slot, before);
}

// The last signaller of each object, for the stall report.
inline void signalled(uintptr_t object, uintptr_t caller) {
    if (stalls_on()) vicious_gpu_stallstacks_signalled(object, caller);
}

// A file read into title memory failed with `error`.
inline void read_failed(uint32_t error) {
    if (stalls_on()) vicious_gpu_stallstacks_read_failed(error);
}

// The title's Sleep from `place` (its offset in the title's image), timed
// by the frame waits: `call(context)` sleeps `ms`.
inline void title_sleep(uintptr_t place, uint32_t ms, void (*call)(void* context), void* context) {
    vicious_gpu_split_title_thread_seen();
    const uint64_t token = vicious_gpu_framewaits_sleep_begin(place);
    call(context);
    vicious_gpu_framewaits_sleep_end(token, ms);
}

// A title wait from `place`, timed by the frame waits: `kind` 0
// WaitForSingleObject, 1 its Ex, 2 WaitForMultipleObjects, 3
// EnterCriticalSection, 4 and up AcquireSRWLockExclusive.
inline void title_wait(uintptr_t place, uint32_t kind, void (*call)(void* context), void* context) {
    const uint64_t began = vicious_gpu_split_title_wait_begin();
    call(context);
    vicious_gpu_split_title_wait_end(place, kind < 4 ? kind : 4, began);
}

// A memory query timed to its return: the title's (`site` 0, with the
// region it found) or the xmem fault handler's (any other site).
inline int32_t title_vq(uint32_t site, int32_t (*call)(void* context, uint64_t* base, uint64_t* size), void* context) {
    uint64_t base = 0, size = 0;
    const uint32_t timed = site == 0 ? 0 : 6;
    const uint64_t began = vicious_gpu_split_vq_begin(timed);
    const int32_t r = call(context, &base, &size);
    if (timed == 0 && r != 0)
        vicious_gpu_split_vq_end(timed, began, base, size);
    else
        vicious_gpu_split_vq_end(timed, began, 0, 0);
    return r;
}

// A mapping of title memory timed to its return, the table's wait included.
inline void title_vm(void (*call)(void* context), void* context) {
    const uint64_t began = vicious_gpu_split_vm_begin();
    call(context);
    vicious_gpu_split_vm_end(began);
}

// ---- our memory-map calls, timed with the layer's own (diagnostics) ----

// One of our memory-map calls: `kind` 0 maps a view, 1 takes one away, 2
// splits or joins placeholders (a result of 0: it failed, counted apart).
// The call is timed into the layer's counts in a diagnostics build, and is a
// zone of the profiler's in the profiling build.
inline uintptr_t mapping_call(uint32_t kind, uintptr_t (*call)(void* context), void* context) {
#ifdef VICIOUS_TRACY
    static const vicious_tracy_location_t places[3] = {
        {"title memory: map a view", "mapping_call", __FILE__, __LINE__, 0},
        {"title memory: unmap a view", "mapping_call", __FILE__, __LINE__, 0},
        {"title memory: split a placeholder", "mapping_call", __FILE__, __LINE__, 0},
    };
    const bool zoned = vicious_tracy_connected() != 0;
    vicious_tracy_zone_t zone{};
    if (zoned) zone = vicious_tracy_zone_begin(&places[kind < 2 ? kind : 2]);
#endif
    uintptr_t r = 0;
    if (diagnostics_build()) {
        // vmcalls' kinds: 6 a map, 7 an unmap, 8 a split, 9 one that failed.
        const auto started = std::chrono::steady_clock::now();
        r = call(context);
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started);
        const uint32_t counted = kind == 0 ? 6 : kind == 1 ? 7 : r != 0 ? 8 : 9;
        vicious_gpu_vmcalls_count(counted, uint64_t(us.count() > 0 ? us.count() : 0));
    } else {
        r = call(context);
    }
#ifdef VICIOUS_TRACY
    if (zoned) vicious_tracy_zone_end(zone);
#endif
    return r;
}

// ---- title memory as the layer watches it ----

// `call(context)` changes the mapping of `[at, at + len)`: the layer's reads
// of title memory in place keep out of it meanwhile.
inline void title_memory_remapping(uintptr_t at, size_t len, void (*call)(void* context), void* context) {
    uint64_t id = 0;
    int64_t since = 0;
    vicious_gpu_watch_remapping_begin(at, len, &id, &since);
    call(context);
    vicious_gpu_watch_remapping_end(id, since);
}

// `call(context)` has the kernel read into `[at, at + len)`: no change of
// mapping takes a view under those bytes away meanwhile.
inline void title_memory_reading(uintptr_t at, size_t len, void (*call)(void* context), void* context) {
    const uint64_t id = vicious_gpu_watch_reading_begin(at, len);
    call(context);
    vicious_gpu_watch_reading_end(id);
}

// A view of title memory ended short `n` times (or pages) for `why`: 0 the
// next page is of another section, 1 of the same section not at the next
// place, 2 placeholders that could not be joined, 3 not short (a
// neighbouring view taken away and mapped again as part of this one).
inline void view_short(uint32_t why, size_t n) { vicious_gpu_watch_view_short(why < 3 ? why : 3, n); }

// Before the runtime writes title memory `[at, at + len)` (a file read into
// it, a storage read and its decode): the guarded blocks are opened, and
// `kernel_wrote` follows once the bytes are in. The caller's file and line
// go with it (VICIOUS_TITLE_WRITES counts a caller in a dstorage file as a
// storage read, any other as a file read). The file goes as its path in the
// source tree (from `hle`).
inline void kernel_write_begins(uintptr_t at, size_t len, std::source_location from = std::source_location::current()) {
    std::string_view file = from.file_name();
    for (const std::string_view root : {std::string_view("cpp\\"), std::string_view("cpp/")}) {
        if (const size_t found = file.rfind(root); found != std::string_view::npos) {
            file.remove_prefix(found + root.size());
            break;
        }
    }
    vicious_gpu_watch_kernel_write_begins(at, len, reinterpret_cast<const uint8_t*>(file.data()), file.size(),
                                          from.line());
}

}  // namespace vicious::hle::gpu
