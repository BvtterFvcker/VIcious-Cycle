// AMD's low latency mode, Anti-Lag 2 (VICIOUS_ANTILAG=1, off): the driver holds
// the title's update thread at the start of a game tick, just before the tick
// reads the pads, so that no frame waits in the queue behind another. The
// driver's own interface (amdxc64.dll, which the device loads on an AMD card);
// one call a tick, always from the update thread.
//
// Off while DLSS frame generation runs or is asked for: both pace the queue.
// Without the driver's interface (another make's card, an older driver) it is
// said once and nothing is called.

#include <windows.h>
#include <unknwn.h>

#include <atomic>
#include <cstdint>
#include <format>
#include <string>

#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "core/text.h"
#include "gpu/common.h"

namespace {

using vicious::gpu::Level;
constexpr char TARGET[] = "vicious_gpu::antilag";

constexpr GUID INTERFACE_ID = {0x44085fbe, 0xe839, 0x40c5, {0xbf, 0x38, 0x0e, 0xbc, 0x5a, 0xb4, 0xd0, 0xa6}};
constexpr uint32_t ON = 1, OFF = 2;

// What the driver's call takes.
struct Update {
    uint32_t size = 32;
    uint32_t version = 1;
    uint32_t mode;
    const uint8_t* control = nullptr;
    uint32_t control_len = 0;
    uint32_t max_fps = 0;
};
static_assert(sizeof(Update) == 32);

struct Driver : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE update(Update* what) = 0;
};

// The driver's interface; null with the reason in `why` where there is none.
Driver* made(std::string& why) {
    void* device = vicious_gpu_host_device();
    if (!device) return why = "no host device", nullptr;
    const HMODULE module = GetModuleHandleW(L"amdxc64.dll");
    if (!module) return why = "no AMD driver in this process", nullptr;
    using Make = HRESULT(STDMETHODCALLTYPE*)(void* outer, const GUID& id, void** out);
    const auto make = reinterpret_cast<Make>(reinterpret_cast<void*>(GetProcAddress(module, "AmdExtD3DCreateInterface")));
    if (!make) return why = "the driver has no extensions to give", nullptr;
    void* out = nullptr;
    const HRESULT got = make(device, INTERFACE_ID, &out);
    if (FAILED(got) || !out) return why = std::format("the driver does not have it ({:#x})", uint32_t(got)), nullptr;
    return static_cast<Driver*>(out);
}

}  // namespace

// The start of a game tick, on the title's update thread.
extern "C" void vicious_gpu_antilag_tick(void) {
    static const bool asked = vicious::core::trimmed_lower(vicious::gpu::env("VICIOUS_ANTILAG")) == "1";
    if (!asked) return;
    // (The update thread alone comes here.)
    static bool looked = false;
    static Driver* driver = nullptr;
    static uint32_t given = OFF;
    const uint32_t mode = vicious_gpu_dlssfg_needs_reflex() ? OFF : ON;
    if (mode == OFF && given == OFF) return;
    if (!looked) {
        looked = true;
        std::string why;
        driver = made(why);
        if (!driver) vicious::gpu::log(Level::Info, TARGET, "Anti-Lag 2: not on: " + why);
    }
    if (!driver) return;
    Update what{.mode = mode};
    if (const HRESULT got = driver->update(&what); FAILED(got)) {
        vicious::gpu::logf(Level::Warn, TARGET, "Anti-Lag 2: the driver refused a tick ({:#x}): no more calls in this run",
                           uint32_t(got));
        // (Not released: the driver may still hold what it was given.)
        driver = nullptr;
        return;
    }
    if (mode != given)
        vicious::gpu::log(Level::Info, TARGET, mode == ON ? "Anti-Lag 2: on" : "Anti-Lag 2: off while frames are generated");
    given = mode;
}
