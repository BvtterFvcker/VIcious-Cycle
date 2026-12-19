// The title's Sleep, passed to the host with the call's place in the title
// noted for the frame's waits: its polls sleep where its render thread ends
// a frame and where one of its pools has run out, and only the place tells
// those apart.
//
// With VICIOUS_SUBMIT_SPLIT=report also the title's blocking waits by place:
// WaitForSingleObject(Ex), WaitForMultipleObjects, and EnterCriticalSection /
// AcquireSRWLockExclusive where the lock is held by another thread (a free
// one is taken by the host's try call, untimed). With VICIOUS_STALL_STACKS
// each wait and signal is noted for the stall report. Both switches are
// read once; unset, each call is the host's behind one cached load.
//
// With VICIOUS_CALL_TIMES each blocking wait's time is counted for its
// object, and each SetEvent / ReleaseSemaphore notes its thread (the call
// times' wait lines).
//
// VICIOUS_WAIT_SPIN_US=<us> (0 to 200; unset: 50 on CPUs with 12 or more
// logical threads, 0 below): the title's non-alertable single-object waits
// with a timeout poll the object for that long before they block, so a wake
// that comes within it skips the trip through the scheduler. Polls start 1 us
// apart and double to 16 us apart. A poll that finds the object signalled
// takes it as the wait would (an auto-reset event is reset): that result is
// the caller's. Only a timeout is polled again, and the blocking wait that
// follows still sees an object signalled after the last poll. Alertable waits
// are passed straight on.
#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <optional>
#include <string>
#include <thread>
#include <type_traits>

#include "core/calltimes.h"
#include "hle/common.h"
#include "hle/registry.h"
#include "hle/runtime.h"
#include "hle/gpuside.h"

#pragma intrinsic(_ReturnAddress)

namespace vicious::hle {
namespace {

// The stall watcher's kinds of wait.
enum StallKind : uint32_t { kStallSingle = 1, kStallMultiple = 2, kStallSection = 3, kStallSrw = 4, kStallSleep = 5 };
// The frame's kinds of counted wait.
enum CountedKind : uint32_t { kSingle = 0, kSingleEx = 1, kMultiple = 2, kSection = 3, kSrw = 4 };

uint32_t switches() {
    static const uint32_t s = (vicious_gpu_split_on() != 0 ? 1u : 0u) | (gpu::stalls_on() ? 2u : 0u);
    return s;
}
bool waits_counted() { return (switches() & 1) != 0; }
bool stalls_on() { return (switches() & 2) != 0; }

// The offset of `caller` in the title's image (0: below it). An offset past
// the image's end is a caller above the title, and reads as one.
uintptr_t place(uintptr_t caller) {
    const auto base = main_image();
    if (!base || caller < *base) return 0;
    return caller - *base;
}

template <class F>
struct Call {
    F& f;
    std::conditional_t<std::is_void_v<std::invoke_result_t<F&>>, int, std::optional<std::invoke_result_t<F&>>> result{};
    static void run(void* context) {
        auto* self = static_cast<Call*>(context);
        if constexpr (std::is_void_v<std::invoke_result_t<F&>>) self->f();
        else self->result = self->f();
    }
    auto value() {
        if constexpr (!std::is_void_v<std::invoke_result_t<F&>>) return *result;
    }
};

// `f` with the stall watcher noting the wait while it runs.
template <class F>
auto noted(uint32_t kind, uintptr_t object, uint64_t arg, uintptr_t caller, F f) {
    if (!stalls_on()) return f();
    Call<F> call{f};
    gpu::stall_wait(kind, object, arg, caller, &Call<F>::run, &call);
    return call.value();
}

// `wait`, counted by its place, with the host's last error as the wait
// left it.
template <class F>
auto counted(uintptr_t caller, uint32_t kind, F wait) {
    DWORD error = 0;
    auto timed = [&] {
        if constexpr (std::is_void_v<std::invoke_result_t<F&>>) {
            wait();
            error = GetLastError();
        } else {
            auto result = wait();
            error = GetLastError();
            return result;
        }
    };
    Call<decltype(timed)> call{timed};
    gpu::title_wait(place(caller), kind, &Call<decltype(timed)>::run, &call);
    SetLastError(error);
    return call.value();
}

// `wait`'s time counted for `object` in the call times' wait lines (when
// they are on): `object_of` names the object from the wait's result.
template <class F, class O>
DWORD timed_wait(F wait, O object_of) {
    if (!vicious::core::calltimes::on()) return wait();
    const auto began = std::chrono::steady_clock::now();
    const DWORD result = wait();
    const auto spent = std::chrono::steady_clock::now() - began;
    vicious::core::calltimes::waited_on(
        object_of(result), uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(spent).count()));
    return result;
}

// VICIOUS_WAIT_SPIN_US: the window, read once.
constexpr uint32_t MAX_WAIT_SPIN_US = 200;
constexpr uint32_t AUTO_WAIT_SPIN_US = 50;
constexpr unsigned AUTO_WAIT_SPIN_THREADS = 12;
constexpr uint64_t WAIT_POLL_INITIAL_US = 1;
constexpr uint64_t WAIT_POLL_MAX_US = 16;
// Pauses between clock reads while spinning.
constexpr uint32_t WAIT_SPIN_BATCH = 16;

struct Spin {
    uint32_t us = 0;
    int64_t ticks_per_us = 1;
};

const Spin& wait_spin() {
    static const Spin s = [] {
        Spin out;
        const unsigned logical = std::thread::hardware_concurrency();
        const uint32_t dflt = logical >= AUTO_WAIT_SPIN_THREADS ? AUTO_WAIT_SPIN_US : 0;
        const auto raw = env_trimmed("VICIOUS_WAIT_SPIN_US");
        if (!raw || raw->empty()) {
            out.us = dflt;
        } else if (const auto v = parse_unsigned(*raw)) {
            out.us = uint32_t(std::min<uint64_t>(*v, MAX_WAIT_SPIN_US));
            if (*v > MAX_WAIT_SPIN_US)
                log(Level::Warn, "waits", "VICIOUS_WAIT_SPIN_US=" + *raw + " is over 200; 200 used");
        } else {
            log(Level::Warn, "waits", "VICIOUS_WAIT_SPIN_US=" + *raw + " is not a number; waits not polled");
        }
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        out.ticks_per_us = std::max<int64_t>(1, f.QuadPart / 1'000'000);
        log(Level::Info, "waits",
            std::format("title waits: non-alertable single-object waits poll for {} us before they block "
                        "(VICIOUS_WAIT_SPIN_US; 0 turns it off) logical_threads={} auto={}",
                        out.us, logical, !raw || raw->empty()));
        return out;
    }();
    return s;
}

int64_t ticks_now() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

// `wait(ms)` after polls with `wait(0)` for the spin window (a timeout of 0
// is not polled).
template <class W>
DWORD wait_with_spin(DWORD ms, W wait) {
    const Spin& s = wait_spin();
    if (ms == 0 || s.us == 0) return wait(ms);
    const int64_t deadline = ticks_now() + int64_t(s.us) * s.ticks_per_us;
    uint64_t poll_us = WAIT_POLL_INITIAL_US;
    bool first = true;
    for (;;) {
        if (!first && ticks_now() >= deadline) break;
        first = false;
        const DWORD result = wait(0);
        if (result != WAIT_TIMEOUT) return result;
        const int64_t now = ticks_now();
        if (now >= deadline) break;
        const int64_t next = std::min(deadline, now + int64_t(poll_us) * s.ticks_per_us);
        poll_us = std::min(poll_us << 1, WAIT_POLL_MAX_US);
        do {
            for (uint32_t k = 0; k < WAIT_SPIN_BATCH; k++) YieldProcessor();
        } while (ticks_now() < next);
    }
    return wait(ms);
}

void do_sleep(void* ms) { ::Sleep(*static_cast<DWORD*>(ms)); }

void WINAPI title_sleep(DWORD ms) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    // (the call times: a call of its own, all of it waiting)
    vicious::core::calltimes::Call call(vicious::core::calltimes::Group::Sleep);
    vicious::core::calltimes::Waiting waiting;
    noted(kStallSleep, 0, ms, caller, [&] { gpu::title_sleep(place(caller), ms, do_sleep, &ms); });
}

DWORD WINAPI wait_for_single_object(HANDLE handle, DWORD ms) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const auto object = reinterpret_cast<uintptr_t>(handle);
    return timed_wait(
        [&] {
            return noted(kStallSingle, object, ms, caller, [&] {
                auto wait = [&] {
                    return wait_with_spin(ms, [&](DWORD t) { return WaitForSingleObject(handle, t); });
                };
                if (!waits_counted()) return wait();
                return counted(caller, kSingle, wait);
            });
        },
        [&](DWORD) { return object; });
}

DWORD WINAPI wait_for_single_object_ex(HANDLE handle, DWORD ms, BOOL alertable) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const auto object = reinterpret_cast<uintptr_t>(handle);
    return timed_wait(
        [&] {
            return noted(kStallSingle, object, ms, caller, [&] {
                auto wait = [&] {
                    if (alertable) return WaitForSingleObjectEx(handle, ms, alertable);
                    return wait_with_spin(ms, [&](DWORD t) { return WaitForSingleObjectEx(handle, t, FALSE); });
                };
                if (!waits_counted()) return wait();
                return counted(caller, kSingleEx, wait);
            });
        },
        [&](DWORD) { return object; });
}

DWORD WINAPI wait_for_multiple_objects(DWORD count, const HANDLE* handles, BOOL all, DWORD ms) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const uint64_t arg = uint64_t(count) | uint64_t(all != 0) << 32;
    return timed_wait(
        [&] {
            return noted(kStallMultiple, reinterpret_cast<uintptr_t>(handles), arg, caller, [&] {
                auto wait = [&] { return WaitForMultipleObjects(count, handles, all, ms); };
                if (!waits_counted()) return wait();
                return counted(caller, kMultiple, wait);
            });
        },
        // The object that ended a wait for any one, else the first.
        [&](DWORD result) -> uintptr_t {
            if (!handles || count == 0) return 0;
            const DWORD k = result - WAIT_OBJECT_0;
            return reinterpret_cast<uintptr_t>(handles[!all && k < count ? k : 0]);
        });
}

void WINAPI enter_critical_section(CRITICAL_SECTION* section) {
    if (!waits_counted() && !stalls_on()) return EnterCriticalSection(section);
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    // A free section is taken at once, untimed.
    if (TryEnterCriticalSection(section)) return;
    noted(kStallSection, reinterpret_cast<uintptr_t>(section), 0, caller, [&] {
        auto enter = [&] { EnterCriticalSection(section); };
        if (!waits_counted()) return enter();
        counted(caller, kSection, enter);
    });
}

void WINAPI acquire_srw_lock_exclusive(SRWLOCK* lock) {
    if (!waits_counted() && !stalls_on()) return AcquireSRWLockExclusive(lock);
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    // A free lock is taken at once, untimed.
    if (TryAcquireSRWLockExclusive(lock)) return;
    noted(kStallSrw, reinterpret_cast<uintptr_t>(lock), 0, caller, [&] {
        auto acquire = [&] { AcquireSRWLockExclusive(lock); };
        if (!waits_counted()) return acquire();
        counted(caller, kSrw, acquire);
    });
}

// With VICIOUS_STALL_STACKS the last signaller of each object is kept for
// the stall report.
BOOL WINAPI set_event(HANDLE handle) {
    if (stalls_on()) gpu::signalled(reinterpret_cast<uintptr_t>(handle), reinterpret_cast<uintptr_t>(_ReturnAddress()));
    vicious::core::calltimes::signalled(reinterpret_cast<uintptr_t>(handle), vicious::core::calltimes::Signal::TitleSet);
    return SetEvent(handle);
}

BOOL WINAPI release_semaphore(HANDLE handle, LONG count, LONG* previous) {
    if (stalls_on()) gpu::signalled(reinterpret_cast<uintptr_t>(handle), reinterpret_cast<uintptr_t>(_ReturnAddress()));
    vicious::core::calltimes::signalled(reinterpret_cast<uintptr_t>(handle),
                                        vicious::core::calltimes::Signal::TitleRelease);
    return ReleaseSemaphore(handle, count, previous);
}

}  // namespace

const Module& waits_module() {
    static const Module m{
        "waits",
        {"kernel32.dll", "kernelbase.dll", "api-ms-win-core-synch-*"},
        {
            exported("Sleep", title_sleep),
            exported("WaitForSingleObject", wait_for_single_object),
            exported("WaitForSingleObjectEx", wait_for_single_object_ex),
            exported("WaitForMultipleObjects", wait_for_multiple_objects),
            exported("EnterCriticalSection", enter_critical_section),
            exported("AcquireSRWLockExclusive", acquire_srw_lock_exclusive),
            exported("SetEvent", set_event),
            exported("ReleaseSemaphore", release_semaphore),
        },
    };
    return m;
}

}  // namespace vicious::hle
