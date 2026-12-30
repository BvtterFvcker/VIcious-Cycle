// A pipeline's creation where the driver's shader compiler may fault.
//
// AMD's compiler (amdxc64.dll) reads through a null pointer for some programs,
// which ends the process. A fault on the thread that asked for the pipeline,
// in any module but our own (the compiler, the driver's other parts, the
// system's shader parser, the library they call; faults.h), is made a refused
// creation: it is named in the log, and the program goes on without that one
// pipeline. NVIDIA's compiler is watched the same way; no program is known to
// make it fault. A fault of ours is nobody's to take here. On any other card
// the creation is only called.
//
// VICIOUS_COMPILER_GUARD=amd: watched on AMD cards alone; =0: on none.
#include "gpu/pipeline/faults.h"
#include "gpu/pipeline/shared.h"

#include <psapi.h>

#include <atomic>
#include <bit>
#include <chrono>
#include <cwchar>

#include "bridge/translator.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::pipeline";

// A module's name, plain letters only.
std::string narrow(const wchar_t* name) {
    std::string out;
    for (; *name; ++name) out += char(*name);
    return out;
}

// The watched module, null for none.
const wchar_t* guarded_module() {
    static const wchar_t* const name = [] {
        const wchar_t* const module = compiler_module(vicious_translator_host_vendor(), env("VICIOUS_COMPILER_GUARD"));
        logf(Level::Info, TARGET,
             "host pipelines: a fault inside the driver's shader compiler refuses that one pipeline, the run goes on "
             "(VICIOUS_COMPILER_GUARD) watching={}",
             module ? narrow(module) : "none");
        return module;
    }();
    return name;
}

// A module's file name; "?" where it cannot be asked.
std::string module_name(HMODULE module) {
    wchar_t path[MAX_PATH] = {};
    if (GetModuleFileNameW(module, path, MAX_PATH) == 0) return "?";
    const wchar_t* const name = std::wcsrchr(path, L'\\');
    return narrow(name ? name + 1 : path);
}

HRESULT made_once(const std::string& name, HRESULT (*make)(void*), void* with) {
    if (!guarded_module()) return make(with);
    static const HMODULE own = GetModuleHandleW(nullptr);
    Fault fault{};
    const HRESULT hr = fault_guarded(make, with, own, &fault);
    if (fault.code != 0) {
        logf(Level::Error, TARGET,
             "host pipeline: the driver faulted while it made it kind={:#x} at={}+{:#x} address={:#x} shaders={}: "
             "refused, the run goes on without it (VICIOUS_COMPILER_GUARD)",
             fault.code, module_name(fault.in), fault.at - reinterpret_cast<uintptr_t>(fault.in), fault.with, name);
        // (The driver may have held a lock of its own when it faulted.)
        static std::atomic<uint32_t> faults{0};
        if (faults.fetch_add(1, std::memory_order_relaxed) + 1 == 3)
            logf(Level::Error, TARGET,
                 "host pipeline: the driver's third fault in this run; if the game stands still from here on, start "
                 "it again");
    }
    return hr;
}

}  // namespace

bool no_memory(HRESULT hr) {
    return hr == E_OUTOFMEMORY || hr == HRESULT_FROM_WIN32(ERROR_NOT_ENOUGH_MEMORY) ||
           hr == HRESULT_FROM_WIN32(ERROR_COMMITMENT_LIMIT);
}

bool ask_again(uint32_t tries, const std::string& name) {
    constexpr uint32_t PREPARE_TRIES = 300;
    if (prepare_only() && tries >= PREPARE_TRIES) return false;
    ID3D12Device* const device = resource::host_device();
    if (device && FAILED(device->GetDeviceRemovedReason())) return false;
    if (std::has_single_bit(tries + 1))
        logf(Level::Warn, TARGET, "host pipeline: no memory for it, asked again until there is tries={} shaders={}",
             tries + 1, name);
    Sleep(tries < 10 ? 10 : 100);
    return true;
}

// Where the host has no memory for a pipeline it is asked again: its draws
// wait for it meanwhile.
#ifdef VICIOUS_DIAGNOSTICS
namespace {

// A pipeline that took over 100 ms while the game plays, with what its thread
// worked in that time and the pages the process fetched: little work and many
// pages is a slow disk or no memory, much work the driver's compiler.
class SlowLine {
public:
    explicit SlowLine(const std::string& name) : name_(name) {
        if (!(in_play_ = pipeline_in_play())) return;
        worked_ = worked();
        pages_ = pages();
        from_ = std::chrono::steady_clock::now();
    }
    ~SlowLine() {
        if (!in_play_) return;
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from_).count();
        if (ms < 100.0) return;
        logf(Level::Warn, TARGET, "host pipeline: slow, {:.0f} ms: its thread worked {:.0f} ms of them, the process fetched {} pages; {}", ms,
             double(worked() - worked_) / 1e4, pages() - pages_, name_);
    }
    SlowLine(const SlowLine&) = delete;
    SlowLine& operator=(const SlowLine&) = delete;

private:
    // In 100 ns.
    static uint64_t worked() {
        FILETIME made, ended, kernel, user;
        if (!GetThreadTimes(GetCurrentThread(), &made, &ended, &kernel, &user)) return 0;
        const auto whole = [](FILETIME t) { return uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime; };
        return whole(kernel) + whole(user);
    }
    static uint32_t pages() {
        PROCESS_MEMORY_COUNTERS c{sizeof c};
        return K32GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c) ? c.PageFaultCount : 0;
    }

    const std::string& name_;
    bool in_play_ = false;
    uint64_t worked_ = 0;
    uint32_t pages_ = 0;
    std::chrono::steady_clock::time_point from_{};
};

}  // namespace
#endif

HRESULT compiler_guarded(const std::string& name, HRESULT (*make)(void*), void* with) {
#ifdef VICIOUS_DIAGNOSTICS
    const SlowLine slow(name);
#endif
    for (uint32_t tries = 0;; tries++) {
        const HRESULT hr = made_once(name, make, with);
        if (!no_memory(hr) || !ask_again(tries, name)) return hr;
    }
}

}  // namespace vicious::gpu::pipeline
