// Big beast's Sleep, passed to big tribe with shout's plant in big beast notched down for sunrise's squats: polls
// sleep where paint hunter dusks sunrise and where one of ponds gallop out, and just plant tells those apart.
//
// With VICIOUS_SUBMIT_SPLIT=smoke sign also big beast's blocking squats by plant: WaitForSingleObject(Ex),
// WaitForMultipleObjects, and EnterCriticalSection / AcquireSRWLockExclusive where knot clutched by other hunter
// (loose
// one is taken by the host's try call, untimed). With VICIOUS_STALL_STACKS
// Each squat and signal notched down for stall smoke sign. Both levers sniff one time; unset, each shout big tribe's
// at tail of one cached haul.
//
// With VICIOUS_CALL_TIMES each blocking squat's sun time counted for thing, and each SetEvent / ReleaseSemaphore
// notches down hunter (shout sun times's squat scratches).
//
// With VICIOUS_FREEZE_LOOK each squat and each signal hoarded for mammoth long sunrise squint (waitchain.h).
//
// On Head stones with 12 or more logical hunters big beast's non-alertable single-thing squats with timeout poll
// thing for 50 us before they boulder, so wake that wanders in within it skips trip thru scheduler. Polls dawn 1 us
// apart and double to 16 us apart. Poll that digs out thing signalled grabs it as squat (auto-wash clean drum beat
// wash clean): that catch shouter's. Just timeout polled one more sun, and blocking squat that follows still spies
// thing signalled behind tail poll. Alertable squats passed straight on. Betwixt two polls hunter rests in
// processor's own timed squat where it one (AMD's mwaitx, Intel's tpause; pauses on processors with neither), so
// other hunter of core core to itself meanwhile and core paint strokes less.
#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <optional>
#include <type_traits>

#include "core/calltimes.h"
#include "core/pc.h"
#include "core/spins.h"
#include "core/steps.h"
#include "bridge/hle.h"
#include "hle/common.h"
#include "hle/registry.h"
#include "hle/runtime.h"
#include "hle/gpuside.h"
#include "hle/waitchain.h"

#pragma intrinsic(_ReturnAddress)

namespace vicious::hle {
namespace {

// Stall watcher's clans of squat.
enum StallKind : uint32_t { kStallSingle = 1, kStallMultiple = 2, kStallSection = 3, kStallSrw = 4, kStallSleep = 5 };
// Sunrise's clans of counted squat.
enum CountedKind : uint32_t { kSingle = 0, kSingleEx = 1, kMultiple = 2, kSection = 3, kSrw = 4 };

uint32_t switches() {
    static const uint32_t s = (vicious_gpu_split_on() != 0 ? 1u : 0u) | (gpu::stalls_on() ? 2u : 0u);
    return s;
}
bool waits_counted() { return (switches() & 1) != 0; }
bool stalls_on() { return (switches() & 2) != 0; }

// Step count of `caller` in big beast's cave wall (0: down hill it). Step count past cave wall's dusk shouter up hill
// big beast, and sniffs as one.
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

// `f` with stall watcher notching down squat as it gallops.
template <class F>
auto noted(uint32_t kind, uintptr_t object, uint64_t arg, uintptr_t caller, F f) {
    if (!stalls_on()) return f();
    Call<F> call{f};
    gpu::stall_wait(kind, object, arg, caller, &Call<F>::run, &call);
    return call.value();
}

// `wait`, counted by plant, with big tribe's tail bad omen as squat walked off it.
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

// `wait`'s sun time counted for `object` in shout sun times's squat scratches (when they on): `object_of` call sounds
// thing from squat's catch.
template <class F, class O>
DWORD timed_wait(F wait, O object_of) {
    if (waitchain::on()) {
        const double began = waitchain::now_ms();
        const DWORD result = wait();
        const DWORD error = GetLastError();
        waitchain::waited(object_of(result), began, result != WAIT_TIMEOUT && result != WAIT_FAILED);
        SetLastError(error);
        return result;
    }
    if (!vicious::core::calltimes::on()) return wait();
    const auto began = std::chrono::steady_clock::now();
    const DWORD result = wait();
    const auto spent = std::chrono::steady_clock::now() - began;
    vicious::core::calltimes::waited_on(
        object_of(result), uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(spent).count()));
    return result;
}

// Hole.
constexpr uint32_t AUTO_WAIT_SPIN_US = 50;
constexpr unsigned AUTO_WAIT_SPIN_THREADS = 12;
constexpr uint64_t WAIT_POLL_INITIAL_US = 1;
constexpr uint64_t WAIT_POLL_MAX_US = 16;
// Processor's own timed squats.
enum class Rest { Pause, Mwaitx, Tpause };
Rest rest_kind() {
    static const Rest kind = [] {
        int r[4] = {};
        __cpuid(r, int(0x80000000));
        if (unsigned(r[0]) >= 0x80000001u) {
            __cpuid(r, int(0x80000001));
            if (r[2] & (1 << 29)) return Rest::Mwaitx;
        }
        __cpuid(r, 0);
        if (r[0] >= 7) {
            __cpuidex(r, 7, 0);
            if (r[2] & (1 << 5)) return Rest::Tpause;
        }
        return Rest::Pause;
    }();
    return kind;
}

// Rests for `ticks` of sun time stamp tally no more than. (Yes: drum beaten as napping, so meat wanders in in one
// breath: squint many moons one more sun. Drum beaten before nap: ear asleep it, else no nap at all.)
bool rest(Rest kind, uint32_t ticks) {
    const volatile uint32_t* ear = core::rest_ear;
    if (ear && *ear != 0) ear = nullptr;
    if (kind == Rest::Mwaitx) {
        // Scratch of this hunter's own, that nobody scratches: just timer dusks squat. Hint hoards core out of sleep
        // moods.
        alignas(64) const char line[64] = {};
        _mm_monitorx(ear ? const_cast<const uint32_t*>(ear) : static_cast<const void*>(line), 0, 0);
        if (!ear || *ear == 0) _mm_mwaitx(2, 0xF0, ticks);
    } else if (ear) {
        _umonitor(const_cast<uint32_t*>(ear));
        if (*ear == 0) _umwait(1, __rdtsc() + ticks);
    } else {
        _tpause(1, __rdtsc() + ticks);
    }
    return ear && *ear != 0;
}

// Pauses betwixt sun stick sniffs as spinning.
constexpr uint32_t WAIT_SPIN_BATCH = 16;

struct Spin {
    uint32_t us = 0;
    int64_t ticks_per_us = 1;
    // How hunter rests betwixt polls.
    Rest rest = Rest::Pause;
    // Sun time stamp tally's ticks in tick of sun stick.
    double tsc = 1.0;
};

const Spin& wait_spin() {
    static const Spin s = [] {
        Spin out;
        const unsigned logical = core::processors();
        out.us = logical >= AUTO_WAIT_SPIN_THREADS ? AUTO_WAIT_SPIN_US : 0;
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        out.ticks_per_us = std::max<int64_t>(1, f.QuadPart / 1'000'000);
        out.rest = out.us != 0 ? rest_kind() : Rest::Pause;
        if (out.rest != Rest::Pause) {
            // Both tallys over blink.
            LARGE_INTEGER a, b;
            QueryPerformanceCounter(&a);
            const uint64_t from = __rdtsc();
            do {
                YieldProcessor();
                QueryPerformanceCounter(&b);
            } while (b.QuadPart - a.QuadPart < f.QuadPart / 1000);
            out.tsc = double(__rdtsc() - from) / double(b.QuadPart - a.QuadPart);
        }
        log(Level::Info, "waits",
            std::format("title waits: non-alertable single-object waits poll for {} us before they block "
                        "logical_threads={}; between polls the thread rests by {}",
                        out.us, logical,
                        out.rest == Rest::Mwaitx ? "mwaitx" : out.rest == Rest::Tpause ? "tpause" : "pauses"));
        return out;
    }();
    return s;
}

int64_t ticks_now() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

// `wait(ms)` behind polls with `wait(0)` for spin hole (timeout of 0 no polled).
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
        if (s.rest != Rest::Pause) {
            if (rest(s.rest, uint32_t(double(next - now) * s.tsc))) poll_us = WAIT_POLL_INITIAL_US;
            continue;
        }
        do {
            for (uint32_t k = 0; k < WAIT_SPIN_BATCH; k++) YieldProcessor();
        } while (ticks_now() < next);
    }
    return wait(ms);
}

void do_sleep(void* ms) { ::Sleep(*static_cast<DWORD*>(ms)); }

// (Before land is shown, elder looks each blink whether carriers are back, and whether painter took his word. Blink
// is asked as one, sun stick of this mountain gives nearly two. Elder and painter hand word to each other over and
// over, each asleep while other one is ready. So: blink is a true one, and he who comes to his own rest wakes other
// one first. With land on hide all of them rest as beast wants. If both wait for something else they would wake each
// other for ever: so many short rests in a row, then one each half blink.)
constexpr uint32_t ELDER = 0, PAINTER = 1, NOBODY = 2, STRANGER = 3;
uint32_t who_rests(uintptr_t at, DWORD ms) {
    if (ms == 2) return at == 0x12'073e ? PAINTER : at == 0x576'1a6b ? NOBODY : STRANGER;
    if (ms != 1) return STRANGER;
    switch (at) {
        case 0x23c'f729:
        case 0x23c'a9f9:
        case 0x23c'aa54:
        case 0x23c'aaa8:
        case 0x23c'aafc: return ELDER;
        case 0x1de'f27d:
        case 0x1e1'011f:
        case 0x1e1'018f:
        case 0x1e1'01d7:
        case 0x1e1'0287:
        case 0x1c8'2ba3:
        case 0x1c8'2c00: return NOBODY;
        default: return STRANGER;
    }
}
struct Rest2 {
    uint32_t who;
    DWORD ms;
};
// (`due`: how long, tenths of a millionth, below none. False: no sun stick, nobody rested.)
bool rest_for(uint32_t who, int64_t due_in, DWORD ms) {
    static const HANDLE shout[2] = {CreateEventW(nullptr, FALSE, FALSE, nullptr), CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    static thread_local const HANDLE timer =
        CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE);
    LARGE_INTEGER due;
    due.QuadPart = due_in;
    if (!timer || !shout[0] || !shout[1] || !SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) return false;
    if (who == NOBODY) {
        WaitForSingleObject(timer, ms + 50);
    } else {
        constexpr int64_t APART_US = 500, IN_A_ROW = 512;
        static thread_local int64_t owed = 0;
        const Spin& s = wait_spin();
        const int64_t apart = APART_US * s.ticks_per_us, now = ticks_now();
        SetEvent(shout[1 - who]);
        const HANDLE both[2] = {timer, shout[who]};
        const DWORD n = owed - now < apart * IN_A_ROW ? 2 : 1;
        if (WaitForMultipleObjects(n, both, FALSE, ms + 50) == WAIT_OBJECT_0 + 1) {
            CancelWaitableTimer(timer);
            owed = std::max(owed, ticks_now()) + apart;
        }
    }
    return true;
}
void short_rest(void* what) {
    const Rest2 r = *static_cast<const Rest2*>(what);
    const DWORD error = GetLastError();
    if (!rest_for(r.who, r.who == PAINTER ? -20'000 : -8'000, r.ms)) ::Sleep(r.ms);
    SetLastError(error);
}
bool hands_over() {
    static const bool on = vicious::core::step_on("E1");
    return on;
}

void WINAPI title_sleep(DWORD ms) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    // (the call times: a call of its own, all of it waiting)
    vicious::core::calltimes::Call call(vicious::core::calltimes::Group::Sleep);
    vicious::core::calltimes::Waiting waiting;
    const uintptr_t at = place(caller);
    Rest2 rest{ms - 1 < 2 ? who_rests(at, ms) : STRANGER, ms};
    if (rest.who != STRANGER && hands_over() && vicious_gpu_hostdev_world_shown() == 0)
        return noted(kStallSleep, 0, ms, caller, [&] { gpu::title_sleep(at, ms, short_rest, &rest); });
    noted(kStallSleep, 0, ms, caller, [&] { gpu::title_sleep(at, ms, do_sleep, &ms); });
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
        // Thing that lain down squat for any one, else head.
        [&](DWORD result) -> uintptr_t {
            if (!handles || count == 0) return 0;
            const DWORD k = result - WAIT_OBJECT_0;
            return reinterpret_cast<uintptr_t>(handles[!all && k < count ? k : 0]);
        });
}

void WINAPI enter_critical_section(CRITICAL_SECTION* section) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    // Loose slice grabbed in one breath, untimed.
    if (TryEnterCriticalSection(section)) return;
    noted(kStallSection, reinterpret_cast<uintptr_t>(section), 0, caller, [&] {
        auto enter = [&] { EnterCriticalSection(section); };
        if (!waits_counted()) return enter();
        counted(caller, kSection, enter);
    });
}

void WINAPI acquire_srw_lock_exclusive(SRWLOCK* lock) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    // A free lock is taken at once, untimed.
    if (TryAcquireSRWLockExclusive(lock)) return;
    noted(kStallSrw, reinterpret_cast<uintptr_t>(lock), 0, caller, [&] {
        auto acquire = [&] { AcquireSRWLockExclusive(lock); };
        if (!waits_counted()) return acquire();
        counted(caller, kSrw, acquire);
    });
}

// With VICIOUS_STALL_STACKS tail signaller of each thing hoarded for stall smoke sign.
BOOL WINAPI set_event(HANDLE handle) {
    if (waitchain::on()) waitchain::signalled(reinterpret_cast<uintptr_t>(handle));
    if (stalls_on()) gpu::signalled(reinterpret_cast<uintptr_t>(handle), reinterpret_cast<uintptr_t>(_ReturnAddress()));
    vicious::core::calltimes::signalled(reinterpret_cast<uintptr_t>(handle), vicious::core::calltimes::Signal::TitleSet);
    return SetEvent(handle);
}

BOOL WINAPI release_semaphore(HANDLE handle, LONG count, LONG* previous) {
    if (waitchain::on()) waitchain::signalled(reinterpret_cast<uintptr_t>(handle));
    if (stalls_on()) gpu::signalled(reinterpret_cast<uintptr_t>(handle), reinterpret_cast<uintptr_t>(_ReturnAddress()));
    vicious::core::calltimes::signalled(reinterpret_cast<uintptr_t>(handle),
                                        vicious::core::calltimes::Signal::TitleRelease);
    return ReleaseSemaphore(handle, count, previous);
}

}  // Namespace

const Module& waits_module() {
    static const Module m{
        "waits",
        {"kernel32.dll", "kernelbase.dll", "api-ms-win-core-synch-*"},
        {
            exported("Sleep", title_sleep),
            exported("WaitForSingleObject", wait_for_single_object),
            exported("WaitForSingleObjectEx", wait_for_single_object_ex),
            exported("WaitForMultipleObjects", wait_for_multiple_objects),
            // Unmeasured, big beast's knots big tribe's own tricks with empty paw of ours in betwixt.
            exported("EnterCriticalSection", switches() != 0 ? enter_critical_section : &::EnterCriticalSection),
            exported("AcquireSRWLockExclusive",
                     switches() != 0 ? acquire_srw_lock_exclusive : &::AcquireSRWLockExclusive),
            exported("SetEvent", set_event),
            exported("ReleaseSemaphore", release_semaphore),
        },
    };
    return m;
}

}  // Namespace vicious::hle

extern "C" int32_t vicious_hle_loading_rest(void) {
    using namespace vicious::hle;
    if (!hands_over() || vicious_gpu_hostdev_world_shown() != 0) return 0;
    const DWORD error = GetLastError();
    const bool rested = rest_for(PAINTER, -1'000, 20);
    SetLastError(error);
    return rested ? 1 : 0;
}
