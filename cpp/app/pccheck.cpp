#include "app/pccheck.h"

#include <windows.h>
#include <dxgi1_6.h>
#include <powrprof.h>
#include <winternl.h>

#include <cstdio>
#include <format>
#include <optional>

#include "bridge/gpupresent.h"
#include "game/settings.h"
#include "hle/common.h"

namespace vicious::app {

namespace {

// ---- hardware scheduling: what the graphics kernel runs, not only what is set ----

struct OpenFromLuid {
    LUID luid;
    UINT adapter;
};
struct Query {
    UINT adapter;
    UINT type;
    void* data;
    UINT bytes;
};
struct Close {
    UINT adapter;
};
// KMTQAITYPE_WDDM_2_7_CAPS: bit 0 the card can, bit 1 it runs, bit 2 it does by default.
constexpr UINT kCaps27 = 70;

enum class Scheduling { Unknown, Running, RestartNeeded, Off };

std::optional<uint32_t> caps_27(const LUID& luid) {
    const HMODULE gdi = LoadLibraryExW(L"gdi32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!gdi) return std::nullopt;
    const auto open = reinterpret_cast<LONG(WINAPI*)(OpenFromLuid*)>(GetProcAddress(gdi, "D3DKMTOpenAdapterFromLuid"));
    const auto query = reinterpret_cast<LONG(WINAPI*)(const Query*)>(GetProcAddress(gdi, "D3DKMTQueryAdapterInfo"));
    const auto close = reinterpret_cast<LONG(WINAPI*)(const Close*)>(GetProcAddress(gdi, "D3DKMTCloseAdapter"));
    if (!open || !query || !close) return std::nullopt;
    OpenFromLuid from{luid, 0};
    if (open(&from) != 0) return std::nullopt;
    uint32_t caps = 0;
    const Query q{from.adapter, kCaps27, &caps, sizeof caps};
    const bool read = query(&q) == 0;
    const Close c{from.adapter};
    close(&c);
    return read ? std::optional(caps) : std::nullopt;
}

std::optional<uint32_t> registry_dword(const wchar_t* key, const wchar_t* name) {
    DWORD value = 0, bytes = sizeof value;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_DWORD, nullptr, &value, &bytes) != ERROR_SUCCESS) return std::nullopt;
    return value;
}

// The card the game takes.
std::optional<DXGI_ADAPTER_DESC1> card() {
    IDXGIFactory6* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return std::nullopt;
    IDXGIAdapter1* adapter = nullptr;
    DXGI_ADAPTER_DESC1 d{};
    const bool got = SUCCEEDED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter))) &&
                     SUCCEEDED(adapter->GetDesc1(&d));
    if (adapter) adapter->Release();
    factory->Release();
    return got ? std::optional(d) : std::nullopt;
}

Scheduling scheduling(const std::optional<DXGI_ADAPTER_DESC1>& on) {
    const std::optional<uint32_t> set = registry_dword(L"SYSTEM\\CurrentControlSet\\Control\\GraphicsDrivers", L"HwSchMode");
    const std::optional<uint32_t> caps = on ? caps_27(on->AdapterLuid) : std::nullopt;
    if (caps) {
        if ((*caps & 1) == 0) return Scheduling::Unknown;
        if ((*caps & 2) != 0) return Scheduling::Running;
        return set == 2u ? Scheduling::RestartNeeded : Scheduling::Off;
    }
    return !set ? Scheduling::Unknown : *set == 2 ? Scheduling::Running : Scheduling::Off;
}

// ---- power ----

constexpr GUID kPowerSaver = {0xa1841308, 0x3541, 0x4fab, {0xbc, 0x81, 0xf7, 0x15, 0x56, 0xf2, 0x0b, 0x4a}};
// The "best power efficiency" end of Windows 11's power mode, laid over the plan.
constexpr GUID kEfficiency = {0x961cc777, 0x2547, 0x4f9d, {0x81, 0x74, 0x7d, 0x86, 0x18, 0x1b, 0x8a, 0x7a}};

struct Power {
    bool saver = false, efficiency = false, battery = false;
};
Power power() {
    Power p;
    if (const HMODULE lib = LoadLibraryExW(L"powrprof.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        GUID* plan = nullptr;
        if (const auto active = reinterpret_cast<DWORD(WINAPI*)(HKEY, GUID**)>(GetProcAddress(lib, "PowerGetActiveScheme"));
            active && active(nullptr, &plan) == ERROR_SUCCESS && plan) {
            p.saver = IsEqualGUID(*plan, kPowerSaver) != 0;
            LocalFree(plan);
        }
        GUID over{};
        if (const auto overlay = reinterpret_cast<DWORD(WINAPI*)(GUID*)>(GetProcAddress(lib, "PowerGetEffectiveOverlayScheme"));
            overlay && overlay(&over) == ERROR_SUCCESS)
            p.efficiency = IsEqualGUID(over, kEfficiency) != 0;
    }
    SYSTEM_POWER_STATUS s{};
    p.battery = GetSystemPowerStatus(&s) != 0 && s.ACLineStatus == 0;
    return p;
}

bool elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION e{};
    DWORD bytes = 0;
    const bool yes = GetTokenInformation(token, TokenElevation, &e, sizeof e, &bytes) && e.TokenIsElevated != 0;
    CloseHandle(token);
    return yes;
}

uint32_t windows_build() {
    const auto version = reinterpret_cast<LONG(WINAPI*)(OSVERSIONINFOW*)>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW v{sizeof v};
    return version && version(&v) == 0 ? v.dwBuildNumber : 0;
}

}  // namespace

std::vector<PcFinding> pc_findings(uint32_t launcher) {
    std::vector<PcFinding> out;
    if (launcher != 0 && launcher != kLauncher)
        out.push_back({"mixed versions", "The launcher and the game are from different versions: copy the whole new folder over the old one."});
    if (elevated())
        out.push_back({"run as administrator", "Started as administrator: the graphics driver then keeps its shaders in another place and compiles "
                                               "them all again. Start it the normal way."});
    const auto on = card();
    switch (scheduling(on)) {
        case Scheduling::RestartNeeded:
            out.push_back({"restart Windows", "Hardware-accelerated GPU scheduling is turned on but not running yet: restart Windows. DLSS frame "
                                              "generation needs it."});
            break;
        case Scheduling::Off:
            out.push_back({"GPU scheduling off", "Hardware-accelerated GPU scheduling is off: DLSS frame generation needs it (Settings, System, "
                                                 "Display, Graphics)."});
            break;
        default: break;
    }
    const Power p = power();
    if (p.battery)
        out.push_back({"on battery", "This PC runs on its battery: the graphics card and the processor are held far below their speed. Plug it in."});
    if (p.saver || p.efficiency)
        out.push_back({"power saver", std::string("Windows is set to save power") + (p.saver ? " (the Power saver plan)" : " (power mode: Best power efficiency)") +
                                          ": the processor runs slower and frame times get uneven. Pick Balanced or better (Settings, System, Power)."});
    if (vicious_gpu_nvprofile_ray_tracing() == 0)
        out.push_back({"ray tracing off in the driver", "Ray tracing is switched off for this program in the NVIDIA driver's settings (often by a tuning "
                                                        "tool): the game then has no ray-traced light and no mirrors. Set it back to its default there."});
    return out;
}

void pc_check(uint32_t launcher) {
    for (const PcFinding& f : pc_findings(launcher)) std::printf("%s\t%s\n", f.name.c_str(), f.text.c_str());
    DISPLAY_DEVICEW screen{.cb = sizeof screen};
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &screen, 0); ++i) {
        DEVMODEW mode{};
        mode.dmSize = sizeof mode;
        if (!(screen.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) || !EnumDisplaySettingsW(screen.DeviceName, ENUM_CURRENT_SETTINGS, &mode)) continue;
        if (game::settings::own_shape(mode.dmPelsWidth, mode.dmPelsHeight))
            std::printf("screen shape\t%lux%lu\n", mode.dmPelsWidth, mode.dmPelsHeight);
    }
}

void pc_facts_said() {
    const Power p = power();
    const char* const names[] = {"not known", "running", "set, not running yet", "off"};
    const auto integrity =
        registry_dword(L"SYSTEM\\CurrentControlSet\\Control\\DeviceGuard\\Scenarios\\HypervisorEnforcedCodeIntegrity", L"Enabled");
    hle::log(hle::Level::Info, "app_pccheck",
             std::format("this PC: Windows build {}, hardware scheduling {}, power {}{}, memory integrity {}{}", windows_build(),
                         names[size_t(scheduling(card()))],
                         p.saver        ? "saver plan"
                         : p.efficiency ? "best efficiency"
                                        : "as usual",
                         p.battery ? ", on battery" : "", integrity.value_or(0) != 0 ? "on" : "off", elevated() ? ", as administrator" : ""));
}

}  // namespace vicious::app
