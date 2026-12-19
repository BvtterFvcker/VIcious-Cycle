// NVIDIA's Aftermath on Windows (`VICIOUS_AFTERMATH=<folder>`): the card
// driver's own record of a fault, taken by the program itself.
//
// For a device that asked, the driver keeps what the card was at when it
// stopped: the kind of fault, the faulting address and the resource it lay
// in (alive or destroyed, by the name the layer gave it, `names_on`), and
// the shaders that ran. NVIDIA's library (`GFSDK_Aftermath_Lib.x64.dll` of
// the Aftermath SDK, whose headers are the source of every declaration
// here: API version 2.27) asks for that and is handed the record as a dump.
// Without the library the record goes only to Nsight Graphics' crash-dump
// monitor, which must be installed and running, with the driver's setting
// changed for the whole machine.
//
// The folder then holds, for a fault:
// - `vicious-<pid>-<date>_<time>.nv-gpudmp`: the dump, as Nsight Graphics
//   opens it;
// - the same name with `.json`: the dump decoded by the library, without
//   the shaders' lines (that needs each shader's code by the driver's hash
//   of it, which is not kept);
// - `shader-<id>.nvdbg`: the driver's line tables of the shaders in the
//   dump, which Nsight Graphics reads beside it.
//
// Called only in builds with the aftermath feature (VICIOUS_AFTERMATH). The
// library is looked for in `VICIOUS_AFTERMATH_PATH`, else beside the
// program. Nothing is loaded without the switch. Not under Wine, where
// D3D12 is vkd3d-proton and not NVIDIA's driver: the library loads there
// and refuses to enable crash dumps.
//
// The driver's features asked for: resource tracking and the shaders' debug
// information. Not its shader error reporting, with which the card stops at
// reads it otherwise lets pass; not event markers, which the layer does not
// set; not call stacks.
#include <windows.h>
#include <d3d12.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "bridge/gpuhost.h"
#include "gpu/common.h"
#include "gpu/host/host.h"

namespace {

using namespace vicious::gpu;
namespace fs = std::filesystem;

constexpr std::string_view TARGET = "vicious_gpu::aftermath";

// `GFSDK_Aftermath_Version_API`: the library refuses another.
constexpr uint32_t API = 0x21B;
constexpr const wchar_t* DLL = L"GFSDK_Aftermath_Lib.x64.dll";

// `GFSDK_Aftermath_GpuCrashDumpWatchedApiFlags_DX`.
constexpr uint32_t WATCH_DX = 0x1;
// `GFSDK_Aftermath_GpuCrashDumpFeatureFlags_DeferDebugInfoCallbacks`: the
// library keeps the shaders' debug information and hands over, at a dump,
// only that of the shaders in it (else one call for every shader the driver
// compiles).
constexpr uint32_t DEFER_DEBUG_INFO = 0x1;
// `GFSDK_Aftermath_FeatureFlags_EnableResourceTracking` and
// `_GenerateShaderDebugInfo`.
constexpr uint32_t FEATURES = 0x2 | 0x8;
// `GFSDK_Aftermath_GpuCrashDumpDecoderFlags_ALL_INFO` without
// `_SHADER_MAPPING_INFO`.
constexpr uint32_t DECODE = 0x3FFF & ~0x100u;
// `GFSDK_Aftermath_GpuCrashDumpDescriptionKey_ApplicationName`.
constexpr uint32_t KEY_APPLICATION = 0x1;

// `GFSDK_Aftermath_CrashDump_Status`.
constexpr uint32_t NOT_STARTED = 0;
constexpr uint32_t COLLECTING_FAILED = 2;
constexpr uint32_t FINISHED = 4;
constexpr uint32_t UNKNOWN = 5;

// How long after a dump the run is ended if nothing else ended it.
constexpr uint64_t END_S = 15;

// `GFSDK_Aftermath_GpuCrashDumpCb` and `_ShaderDebugInfoCb`: the data, its
// size, the user pointer.
using DataCb = void (*)(const void*, uint32_t, void*);
// `PFN_GFSDK_Aftermath_AddGpuCrashDumpDescription`.
using AddDescription = void (*)(uint32_t, const char*);
// `GFSDK_Aftermath_GpuCrashDumpDescriptionCb`.
using DescriptionCb = void (*)(AddDescription, void*);
using Enable = uint32_t (*)(uint32_t, uint32_t, uint32_t, DataCb, DataCb, DescriptionCb, const void*, void*);

// The library with crash dumps enabled, and the dumps' folder.
struct Lib {
    fs::path folder;
    // `GFSDK_Aftermath_DX12_Initialize(version, flags, device)`.
    uint32_t (*initialize)(uint32_t, uint32_t, void*) = nullptr;
    // `GFSDK_Aftermath_GetCrashDumpStatus(out status)`.
    uint32_t (*status)(uint32_t*) = nullptr;
    // `GFSDK_Aftermath_GetShaderDebugInfoIdentifier(version, data, size, out id)`.
    uint32_t (*identifier)(uint32_t, const void*, uint32_t, uint64_t*) = nullptr;
    // `GFSDK_Aftermath_GpuCrashDump_CreateDecoder(version, dump, size, out decoder)`.
    uint32_t (*create_decoder)(uint32_t, const void*, uint32_t, void**) = nullptr;
    // `GFSDK_Aftermath_GpuCrashDump_DestroyDecoder(decoder)`.
    uint32_t (*destroy_decoder)(void*) = nullptr;
    // `GFSDK_Aftermath_GpuCrashDump_GenerateJSON(decoder, decoder flags,
    // format flags, three lookup callbacks, user pointer, out size)`.
    uint32_t (*generate_json)(void*, uint32_t, uint32_t, const void*, const void*, const void*, void*,
                              uint32_t*) = nullptr;
    // `GFSDK_Aftermath_GpuCrashDump_GetJSON(decoder, buffer size, buffer)`.
    uint32_t (*get_json)(void*, uint32_t, char*) = nullptr;
};

// Set once, before any callback can come (none comes before a device has
// faulted).
std::atomic<const Lib*> LIB{nullptr};

// The dumps' folder, if the switch is set and this is Windows itself.
const std::optional<fs::path>& folder() {
    static const std::optional<fs::path> f = []() -> std::optional<fs::path> {
        if (!env_set("VICIOUS_AFTERMATH")) return std::nullopt;
        if (vicious_gpu_hostdev_on_wine() != 0) {
            log(Level::Warn, TARGET, "Aftermath (VICIOUS_AFTERMATH): not under Wine; off");
            return std::nullopt;
        }
        return fs::path(env("VICIOUS_AFTERMATH"));
    }();
    return f;
}

// `GFSDK_Aftermath_SUCCEED`.
bool ok(uint32_t result) { return (result & 0xFFF00000u) != 0xBAD00000u; }

// A `GFSDK_Aftermath_Result` for the log: the failures of enabling and of
// the device's initialisation by name.
std::string said(uint32_t result) {
    const char* name = "";
    switch (result) {
        case 0xBAD00001: name = "the library is of another API version"; break;
        case 0xBAD00003: name = "not an NVIDIA card"; break;
        case 0xBAD00007: name = "the driver's NvAPI is too old"; break;
        case 0xBAD00009: name = "already initialised"; break;
        case 0xBAD0000B: name = "the driver failed to initialise it"; break;
        case 0xBAD0000C: name = "the driver is too old"; break;
        case 0xBAD00014: name = "this D3D12 runtime is not supported"; break;
        case 0xBAD00015: name = "a tool that intercepts D3D12 is in the process (PIX)"; break;
        case 0xBAD00016:
            name = "forced off for this user (registry, NVIDIA Corporation\\Nsight Aftermath\\ForceOff)";
            break;
        default: break;
    }
    return *name ? std::format("{} (result {:#x})", name, result) : std::format("result {:#x}", result);
}

// The local time as `<date>_<time>`, as the crash-dump monitor names its
// dumps.
std::string stamp() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    return std::format("{:04}{:02}{:02}_{:02}{:02}{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
}

bool write_file(const fs::path& path, const void* data, size_t size) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(static_cast<const char*>(data), std::streamsize(size));
    return bool(out);
}

// The dump decoded as JSON text; empty with `why` set if not.
std::optional<std::vector<char>> json(const Lib& lib, const void* dump, uint32_t size, std::string& why) {
    void* decoder = nullptr;
    uint32_t result = lib.create_decoder(API, dump, size, &decoder);
    if (!ok(result)) {
        why = said(result);
        return std::nullopt;
    }
    uint32_t length = 0;
    // The lookup callbacks are optional and serve the mapping left out of
    // DECODE.
    result = lib.generate_json(decoder, DECODE, 0, nullptr, nullptr, nullptr, nullptr, &length);
    std::vector<char> text(length);
    if (ok(result) && length > 0) result = lib.get_json(decoder, length, text.data());
    lib.destroy_decoder(decoder);
    if (!ok(result)) {
        why = said(result);
        return std::nullopt;
    }
    // The text ends in a zero.
    while (!text.empty() && text.back() == 0) text.pop_back();
    return text;
}

// The driver's dump of a fault, on a thread of the driver's: written to the
// folder, and decoded beside it. The card has stopped, and a thread of ours
// that waits on it may wait for good: the run is ended from here END_S
// seconds on, if the thread that finds the device removed has not ended it
// by then (`host::fail`, which waits for the dump).
void on_dump(const void* dump, uint32_t size, void*) {
    const Lib* lib = LIB.load(std::memory_order_acquire);
    if (!lib || !dump) return;
    const fs::path path = lib->folder / std::format("vicious-{}-{}.nv-gpudmp", GetCurrentProcessId(), stamp());
    if (write_file(path, dump, size))
        logf(Level::Error, TARGET, "Aftermath: the card driver's dump of a fault path={} bytes={}", path.string(), size);
    else
        logf(Level::Error, TARGET, "Aftermath: the dump could not be written path={}", path.string());
    std::string why;
    if (std::optional<std::vector<char>> text = json(*lib, dump, size, why)) {
        fs::path decoded = path;
        decoded.replace_extension(".json");
        if (write_file(decoded, text->data(), text->size()))
            logf(Level::Error, TARGET, "Aftermath: the dump decoded path={}", decoded.string());
        else
            logf(Level::Error, TARGET, "Aftermath: the decoded dump could not be written path={}", decoded.string());
    } else {
        logf(Level::Error, TARGET, "Aftermath: the dump was not decoded: {}", why);
    }
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(END_S));
        host::fail(std::format("the card driver wrote a fault's dump (Aftermath) {} s ago and the run did not end",
                               END_S));
    }).detach();
}

// The driver's line tables of one shader in a dump (before on_dump):
// written to the folder under the name NVIDIA's sample gives them, the
// identifier the dump refers to them by.
void on_debug_info(const void* data, uint32_t size, void*) {
    const Lib* lib = LIB.load(std::memory_order_acquire);
    if (!lib || !data) return;
    uint64_t id[2] = {};
    const uint32_t result = lib->identifier(API, data, size, id);
    if (!ok(result)) {
        logf(Level::Error, TARGET, "Aftermath: a shader's debug information has no identifier: {}", said(result));
        return;
    }
    const fs::path path = lib->folder / std::format("shader-{:016x}-{:016x}.nvdbg", id[0], id[1]);
    if (!write_file(path, data, size))
        logf(Level::Error, TARGET, "Aftermath: a shader's debug information could not be written path={}",
             path.string());
}

// What the dump says of the program that made it.
void on_description(AddDescription add, void*) { add(KEY_APPLICATION, "vicious"); }

}  // namespace

extern "C" {

// Loads the library and enables crash dumps, if the switch is set; says why
// not. Before the host device is made: the library takes no device made
// earlier.
void vicious_gpu_aftermath_enable(void) {
    const std::optional<fs::path>& dir = folder();
    if (!dir) return;
    std::error_code e;
    fs::create_directories(*dir, e);
    if (e) {
        logf(Level::Warn, TARGET, "Aftermath: the dumps' folder cannot be made; off folder={} error={}", dir->string(),
             e.message());
        return;
    }
    const fs::path path = env_set("VICIOUS_AFTERMATH_PATH") ? fs::path(env("VICIOUS_AFTERMATH_PATH")) / DLL : fs::path(DLL);
    HMODULE module = LoadLibraryW(path.c_str());
    if (!module) {
        logf(Level::Warn, TARGET,
             "Aftermath: the library did not load (VICIOUS_AFTERMATH_PATH names its folder, else it lies beside the "
             "program); off path={} error={}",
             path.string(), std::system_category().message(int(GetLastError())));
        return;
    }
    auto* lib = new Lib{};
    lib->folder = *dir;
    bool all = true;
    // An export of the library as the function its header declares.
    auto take = [&](auto& to, const char* name) {
        FARPROC p = GetProcAddress(module, name);
        if (!p) {
            if (all) logf(Level::Warn, TARGET, "Aftermath: the library has no {}; off path={}", name, path.string());
            all = false;
            return;
        }
        to = reinterpret_cast<std::remove_reference_t<decltype(to)>>(reinterpret_cast<void*>(p));
    };
    Enable enable = nullptr;
    take(enable, "GFSDK_Aftermath_EnableGpuCrashDumps");
    take(lib->initialize, "GFSDK_Aftermath_DX12_Initialize");
    take(lib->status, "GFSDK_Aftermath_GetCrashDumpStatus");
    take(lib->identifier, "GFSDK_Aftermath_GetShaderDebugInfoIdentifier");
    take(lib->create_decoder, "GFSDK_Aftermath_GpuCrashDump_CreateDecoder");
    take(lib->destroy_decoder, "GFSDK_Aftermath_GpuCrashDump_DestroyDecoder");
    take(lib->generate_json, "GFSDK_Aftermath_GpuCrashDump_GenerateJSON");
    take(lib->get_json, "GFSDK_Aftermath_GpuCrashDump_GetJSON");
    if (!all) {
        delete lib;
        return;
    }
    // Published before the call: none of the callbacks comes before a device
    // has faulted, and each checks it.
    LIB.store(lib, std::memory_order_release);
    const uint32_t result =
        enable(API, WATCH_DX, DEFER_DEBUG_INFO, on_dump, on_debug_info, on_description, nullptr, nullptr);
    if (!ok(result)) {
        LIB.store(nullptr, std::memory_order_release);
        logf(Level::Warn, TARGET, "Aftermath: crash dumps were not enabled: {}; off", said(result));
        // (kept: a callback may still hold it)
    }
}

// Asks the driver for its features on the host device, just made (the
// driver tracks the resources made after this).
void vicious_gpu_aftermath_initialize(void* device) {
    const Lib* lib = LIB.load(std::memory_order_acquire);
    if (!lib || !device) return;
    const uint32_t result = lib->initialize(API, FEATURES, device);
    if (ok(result))
        logf(Level::Debug, TARGET,
             "Aftermath: on; the driver tracks resources and keeps the shaders' debug information, and a fault's dump "
             "goes to the folder folder={}",
             lib->folder.string());
    else
        logf(Level::Warn, TARGET, "Aftermath: the device did not take it: {}; a dump, if one comes, has the fault alone",
             said(result));
}

// After the host device was found removed: waits until the driver has
// handed its dump over and on_dump has written it, so that the process does
// not end under it. 10 s for the driver to say it saw a fault of the card (a
// device removed for another reason has none), then 30 s for the dump.
void vicious_gpu_aftermath_wait_dump(void) {
    const Lib* lib = LIB.load(std::memory_order_acquire);
    if (!lib) return;
    const auto began = std::chrono::steady_clock::now();
    uint32_t status = UNKNOWN;
    for (;;) {
        const uint32_t result = lib->status(&status);
        if (!ok(result)) {
            logf(Level::Error, TARGET, "Aftermath: the dump's state was not said: {}", said(result));
            return;
        }
        const int limit = status == NOT_STARTED || status == UNKNOWN ? 10 : 30;
        if (status == FINISHED || status == COLLECTING_FAILED ||
            std::chrono::steady_clock::now() - began > std::chrono::seconds(limit))
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    switch (status) {
        case FINISHED: break;  // said by on_dump
        case COLLECTING_FAILED: log(Level::Error, TARGET, "Aftermath: the driver could not collect its dump"); break;
        case NOT_STARTED:
        case UNKNOWN:
            log(Level::Error, TARGET, "Aftermath: no dump, the driver named no fault of the card in 10 s");
            break;
        default: logf(Level::Error, TARGET, "Aftermath: the dump was not whole after 30 s (state {})", status); break;
    }
}

// Whether Aftermath is asked for: host objects are then named.
int32_t vicious_gpu_aftermath_wanted(void) { return folder() ? 1 : 0; }

}  // extern "C"
