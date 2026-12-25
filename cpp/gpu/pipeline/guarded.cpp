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

#include <atomic>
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

// Where the host has no memory for a pipeline it is asked again, for half a
// minute: its draws wait for it meanwhile.
HRESULT compiler_guarded(const std::string& name, HRESULT (*make)(void*), void* with) {
    constexpr uint32_t TRIES = 300, PAUSE_MS = 100;
    for (uint32_t tries = 0;; tries++) {
        const HRESULT hr = made_once(name, make, with);
        if (hr != E_OUTOFMEMORY || tries == TRIES) return hr;
        if (tries == 0)
            logf(Level::Warn, TARGET, "host pipeline: no memory for it, asked again until there is shaders={}", name);
        Sleep(PAUSE_MS);
    }
}

}  // namespace vicious::gpu::pipeline
