// NVIDIA Streamline (sl.interposer.dll and its plugins): DLSS frame
// generation, generated, presented and paced by Streamline itself, with
// Reflex through Streamline as DLSS-G requires. It is how the layer does
// DLSS frame generation (dlssfg); pacing generated frames is what Streamline
// is for, and the layer has no pacing of its own for them.
//
// Set up at the start of every run whose folder has the files, on a card and
// driver that support DLSS frame generation: Streamline has to be there
// before the swap chain is made, which is then made through Streamline's
// factory and is Streamline's proxy (Present, GetBuffer, ResizeBuffers and
// GetCurrentBackBufferIndex go through it), with frame generation on or off.
// The integration is Streamline's "manual hooking": the device and queues
// stay the system's; only the factory, and through it the swap chain, are
// Streamline's. Where it is not set up (no files, another card, an old
// driver) the swap chain is the system's, Reflex is the driver's own (reflex)
// and DLSS frame generation is not offered.
//
// The files are looked for in VICIOUS_STREAMLINE_DIR, else in the folder
// `streamline` beside the program: sl.interposer.dll (its signature is
// checked before it is loaded; it checks its plugins' itself), sl.common,
// sl.dlss_g, sl.reflex, sl.pcl and the model nvngx_dlssg.dll. Streamline sets
// NVIDIA's NGX up in the process with its plugin folders as NGX's model
// folders, and the layer's own NGX set-up for DLSS upscaling (dlss) then
// finds its model only there: with Streamline up and nvngx_dlss.dll in
// VICIOUS_DLSS_PATH alone, NGX answers "feature not found" (0xBAD00004). So
// VICIOUS_DLSS_PATH is Streamline's second plugin folder, after its own.
//
// Per frame of the title, at its present (dlssfg): its camera as Streamline's
// constants, its depth and motion vectors (the layer's copies of them) and,
// where the title lays its interface over its picture as planes of their own,
// its picture without them as the HUD-less colour, tagged on a list of ours
// that runs before the present; then the present, which Streamline turns into
// the title's frame and the generated ones, each shown at its time. The
// frame's number is the one Reflex's markers carry (reflex), so the constants
// and the present match.
//
// The structures are the SDK's (Streamline 2.14.16), laid out as its headers
// give them; their sizes are checked below.
#include <windows.h>

#include <d3d12.h>
#include <dxgi1_4.h>
#include <process.h>
#include <softpub.h>
#include <wintrust.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "core/paths.h"
#include "core/steps.h"
#include "core/text.h"
#include "gpu/common.h"
#include "gpu/resource/resource.h"

// (the interposer's signature: WinVerifyTrust)
#pragma comment(lib, "wintrust.lib")

namespace vicious::gpu::present {
namespace {

using vicious::gpu::Level;

constexpr std::string_view TARGET = "vicious_gpu::streamline";

// Streamline 2.14.16, the SDK these structures are from.
constexpr uint64_t SDK_VERSION = (uint64_t(2) << 48) | (uint64_t(14) << 32) | (uint64_t(16) << 16) | 0xfedc;

constexpr uint32_t FEATURE_REFLEX = 3;
constexpr uint32_t FEATURE_PCL = 4;
constexpr uint32_t FEATURE_DLSS_G = 1000;

// PreferenceFlags.
constexpr uint64_t DISABLE_CL_STATE_TRACKING = uint64_t(1) << 0;
constexpr uint64_t USE_MANUAL_HOOKING = uint64_t(1) << 2;
// Needed for slSetTagForFrame (tags by frame token); without it every tag is refused.
constexpr uint64_t USE_FRAME_BASED_RESOURCE_TAGGING = uint64_t(1) << 7;

constexpr uint32_t BUFFER_DEPTH = 0;
constexpr uint32_t BUFFER_MOTION_VECTORS = 1;
constexpr uint32_t BUFFER_HUDLESS = 2;
constexpr uint32_t BUFFER_INTERFACE = 23;
// The window's own buffer: tagged without a texture, for the part of it frames are generated in.
constexpr uint32_t BUFFER_WINDOW = 53;

// ResourceLifecycle::eOnlyValidNow: Streamline copies the resource on the
// list it is tagged with.
constexpr uint32_t ONLY_VALID_NOW = 0;

// DLSSGFlags::eRetainResourcesWhenOff.
constexpr uint32_t RETAIN_RESOURCES_WHEN_OFF = 1u << 3;

constexpr float INVALID_FLOAT = std::numeric_limits<float>::max();

struct Guid {
    uint32_t a;
    uint16_t b, c;
    uint8_t d[8];
};

// sl::BaseStructure.
struct Base {
    void* next = nullptr;
    Guid kind;
    size_t version;
};

constexpr Base base(Guid kind, size_t version) { return Base{nullptr, kind, version}; }

struct Preferences {
    Base base;
    bool show_console;
    uint32_t log_level;
    const wchar_t* const* paths_to_plugins;
    uint32_t num_paths_to_plugins;
    const wchar_t* path_to_logs_and_data;
    const void* allocate_callback;
    const void* release_callback;
    void (*log_message_callback)(uint32_t, const char*);
    uint64_t flags;
    const uint32_t* features_to_load;
    uint32_t num_features_to_load;
    uint32_t application_id;
    uint32_t engine;
    const char* engine_version;
    const char* project_id;
    uint32_t render_api;
};

// sl::AdapterInfo.
struct AdapterInfo {
    Base base;
    uint8_t* device_luid;
    uint32_t device_luid_size_in_bytes;
    void* vk_physical_device;
};

struct Viewport {
    Base base;
    uint32_t value;
};

struct Extent {
    uint32_t top, left, width, height;
};

struct Resource {
    Base base;
    uint8_t kind;
    void* native;
    void* memory;
    void* view;
    uint32_t state;
    uint32_t width;
    uint32_t height;
    uint32_t native_format;
    uint32_t mip_levels;
    uint32_t array_layers;
    uint64_t gpu_virtual_address;
    uint32_t flags;
    uint32_t usage;
    uint16_t internal_flags;
    uint16_t reserved;
};

struct ResourceTag {
    Base base;
    Resource* resource;
    uint32_t kind;
    uint32_t lifecycle;
    Extent extent;
};

// sl::Constants (version 2). Matrices are row-major, without jitter.
struct Constants {
    Base base;
    float view_to_clip[4][4];
    float clip_to_view[4][4];
    float clip_to_lens_clip[4][4];
    float clip_to_prev_clip[4][4];
    float prev_clip_to_clip[4][4];
    float jitter[2];  // in render pixels
    float mvec_scale[2];
    float pinhole_offset[2];
    float position[3];
    float up[3];
    float right[3];
    float forward[3];
    float near_plane;
    float far_plane;
    float fov;  // vertical, radians
    float aspect;
    float motion_vectors_invalid_value;
    uint8_t depth_inverted;
    uint8_t camera_motion_included;
    uint8_t motion_vectors_3d;
    uint8_t reset;
    uint8_t orthographic;
    uint8_t motion_vectors_dilated;
    uint8_t motion_vectors_jittered;
    float min_relative_linear_depth_object_separation;
};

// sl::DLSSGOptions (version 5).
struct DlssgOptions {
    Base base;
    uint32_t mode;
    uint32_t num_frames_to_generate;
    uint32_t flags;
    uint32_t dynamic_res_width;
    uint32_t dynamic_res_height;
    uint32_t num_back_buffers;
    uint32_t mvec_depth_width;
    uint32_t mvec_depth_height;
    uint32_t color_width;
    uint32_t color_height;
    uint32_t color_buffer_format;
    uint32_t mvec_buffer_format;
    uint32_t depth_buffer_format;
    uint32_t hudless_buffer_format;
    uint32_t ui_buffer_format;
    const void* on_error_callback;
    uint8_t reserved15;
    uint32_t queue_parallelism_mode;
    uint8_t enable_user_interface_recomposition;
    float dynamic_target_frame_rate;
};

// sl::DLSSGState (version 4).
struct DlssgState {
    Base base;
    uint64_t estimated_vram_usage_in_bytes;
    uint32_t status;
    uint32_t min_width_or_height;
    uint32_t num_frames_actually_presented;
    uint32_t num_frames_to_generate_max;
    uint8_t reserved4;
    uint8_t is_vsync_support_available;
    void* inputs_processing_completion_fence;
    uint64_t last_present_inputs_processing_completion_fence_value;
    uint8_t is_dynamic_mfg_supported;
};

// sl::ReflexOptions.
struct ReflexOptions {
    Base base;
    uint32_t mode;
    uint32_t frame_limit_us;
    bool use_markers_to_optimize;
    uint16_t virtual_key;
    uint32_t id_thread;
};

// sl::ReflexReport (one frame of the driver's latency report; times in the
// driver's microseconds).
struct ReflexReport {
    Base base;
    uint64_t frame_id;
    uint64_t input_sample_time;
    // sim start, sim end, render submit start, render submit end, present
    // start, present end, driver start, driver end, OS render queue start, OS
    // render queue end, GPU render start, GPU render end.
    uint64_t times[12];
    uint32_t gpu_active_render_time_us;
    uint32_t gpu_frame_time_us;
};

// sl::ReflexReport2.
struct ReflexReport2 {
    Base base;
    uint64_t camera_constructed_time;
    uint32_t cross_adapter_copy_time_us;
};

// sl::ReflexState (version 2). The flags are C++ bools, read as bytes.
struct ReflexState {
    Base base;
    uint8_t low_latency_available;
    uint8_t latency_report_available;
    uint32_t stats_window_message;
    ReflexReport frame_report[64];
    uint8_t flash_indicator_driver_controlled;
    ReflexReport2 frame_report2[64];
};

static_assert(sizeof(ReflexReport) == 152);
static_assert(sizeof(ReflexReport2) == 48);
static_assert(sizeof(ReflexState) == 12848);
static_assert(sizeof(Base) == 32);
static_assert(sizeof(Preferences) == 144);
static_assert(sizeof(Viewport) == 40);
static_assert(sizeof(AdapterInfo) == 56);
static_assert(sizeof(Resource) == 112);
static_assert(sizeof(ResourceTag) == 64);
static_assert(sizeof(Constants) == 456);
static_assert(sizeof(DlssgOptions) == 120);
static_assert(sizeof(DlssgState) == 88);
static_assert(sizeof(ReflexOptions) == 48);

constexpr Guid CONSTANTS_KIND = {0xdcd35ad7, 0x4e4a, 0x4bad, {0xa9, 0x0c, 0xe0, 0xc4, 0x9e, 0xb2, 0x3a, 0xfe}};

using Token = const void*;

using UpgradeInterface = int32_t (*)(void**);
using NewFrameToken = int32_t (*)(Token*, const uint32_t*);
using SetConstants = int32_t (*)(const Constants*, Token, const Viewport*);
using SetTagForFrame = int32_t (*)(Token, const Viewport*, const ResourceTag*, uint32_t, void*);
using DlssgSetOptions = int32_t (*)(const Viewport*, const DlssgOptions*);
using DlssgGetState = int32_t (*)(const Viewport*, DlssgState*, const DlssgOptions*);
using ReflexSetOptions = int32_t (*)(const ReflexOptions*);
using ReflexSleep = int32_t (*)(Token);
using PclSetMarker = int32_t (*)(uint32_t, Token);
using FeatureFunction = int32_t (*)(uint32_t, const char*, void**);
using ReflexGetState = int32_t (*)(ReflexState*);

struct Api {
    UpgradeInterface upgrade_interface;
    NewFrameToken new_frame_token;
    SetConstants set_constants;
    SetTagForFrame set_tag_for_frame;
    DlssgSetOptions dlssg_set_options;
    DlssgGetState dlssg_get_state;
    ReflexSetOptions reflex_set_options;
    ReflexSleep reflex_sleep;
    PclSetMarker pcl_set_marker;
    // slGetFeatureFunction, kept for lookups made only when a switch asks
    // (slReflexGetState, reflex_report); set-up never depends on them.
    FeatureFunction feature_function;
};

// The set-up's outcome: 0 not made yet, 1 Streamline is up (API), 2 it is
// not (WHY). Written once, under the set-up's once flag.
std::once_flag SET_UP;
std::atomic<int> STATE{0};
Api API{};
std::string WHY;

// (Lay-up eats five breaths, and first who needs it is hide on wall long after. So it walks beside dawn on legs of its
// own; whoever asks for it before it is home squats for it.)
std::atomic<bool> AWAY{false};
thread_local bool t_carries_it = false;
void till_home() {
    if (t_carries_it || !AWAY.load(std::memory_order_acquire)) return;
    const uint64_t from = GetTickCount64();
    while (AWAY.load(std::memory_order_acquire)) AWAY.wait(true, std::memory_order_acquire);
    if (const uint64_t ms = GetTickCount64() - from; ms > 1) vicious::gpu::logf(Level::Info, TARGET, "Streamline: the end of its start waited for, {} ms", ms);
}

const Api* api() {
    till_home();
    return STATE.load(std::memory_order_acquire) == 1 ? &API : nullptr;
}

std::string shown(const std::filesystem::path& path) { return core::utf8(path.native()); }

// The program's own path, or nothing.
std::optional<std::filesystem::path> program_path() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD got = GetModuleFileNameW(nullptr, buffer.data(), DWORD(buffer.size()));
        if (got == 0) return std::nullopt;
        if (got < buffer.size()) {
            buffer.resize(got);
            return std::filesystem::path(buffer);
        }
        if (buffer.size() >= 32768) return std::nullopt;
        buffer.resize(buffer.size() * 2);
    }
}

// The folder of Streamline's files.
std::optional<std::filesystem::path> folder() {
    const std::string dir = vicious::gpu::env("VICIOUS_STREAMLINE_DIR");
    if (!dir.empty()) return std::filesystem::path(core::utf16(dir));
    const auto exe = program_path();
    if (!exe || !exe->has_parent_path()) return std::nullopt;
    return exe->parent_path() / L"streamline";
}

void log_message(uint32_t kind, const char* message) {
    if (!message) return;
    std::string_view text(message);
    while (!text.empty() && std::strchr(" \t\r\n\v\f", text.back())) text.remove_suffix(1);
    switch (kind) {
    case 2: vicious::gpu::logf(Level::Error, TARGET, "Streamline: {}", text); break;
    case 1: vicious::gpu::logf(Level::Warn, TARGET, "Streamline: {}", text); break;
    default: vicious::gpu::logf(Level::Debug, TARGET, "Streamline: {}", text); break;
    }
}

// Checks the Authenticode signature of `path` (WinVerifyTrust, no prompt,
// no revocation lookup); why not, if it is not valid.
std::optional<std::string> verify_signature(const std::filesystem::path& path) {
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO file{};
    file.cbStruct = sizeof file;
    file.pcwszFilePath = path.c_str();
    WINTRUST_DATA data{};
    data.cbStruct = sizeof data;
    data.dwUIChoice = WTD_UI_NONE;
    data.fdwRevocationChecks = WTD_REVOKE_NONE;
    data.dwUnionChoice = WTD_CHOICE_FILE;
    data.pFile = &file;
    data.dwStateAction = WTD_STATEACTION_VERIFY;
    data.dwProvFlags = WTD_REVOCATION_CHECK_NONE;
    // The state is closed again.
    const LONG status = WinVerifyTrust(nullptr, &action, &data);
    data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &action, &data);
    if (status != 0)
        return std::format("{} is not validly signed (WinVerifyTrust {:#010x})", shown(path), uint32_t(status));
    return std::nullopt;
}

// The folder of downloaded plug-ins Streamline looks into at its start,
// downloads or not, where Windows refuses this account a look into it:
// Streamline stops the game over one. (One that is not there is as usual.)
std::optional<std::string> refused_folder() {
    std::filesystem::path at;
    wchar_t text[1024];
    DWORD size = sizeof text;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\NVIDIA Corporation\Global\NGXCore)", L"OTACachePath", RRF_RT_REG_SZ,
                     nullptr, text, &size) == ERROR_SUCCESS && text[0]) {
        at = text;
    } else if (const DWORD n = GetEnvironmentVariableW(L"ProgramData", text, DWORD(std::size(text))); n > 0 && n < std::size(text)) {
        at = std::filesystem::path(text) / L"NVIDIA" / L"NGX" / L"models";
    } else {
        return std::nullopt;
    }
    // The nearest folder above that is there.
    for (;; at = at.parent_path()) {
        std::error_code ec;
        (void)std::filesystem::canonical(at, ec);
        if (ec.value() == ERROR_ACCESS_DENIED)
            return std::format("Windows does not let this account look into {}, which Streamline does at its start", shown(at));
        if (!ec || !at.has_relative_path()) return std::nullopt;
    }
}

// Streamline loaded and set up for `device`, or why not.
std::pair<std::optional<Api>, std::string> load(ID3D12Device* device) {
    const auto dir = folder();
    if (!dir) return {std::nullopt, "no folder for its files"};
    const std::filesystem::path interposer = *dir / L"sl.interposer.dll";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(interposer, ec)) return {std::nullopt, std::format("no {}", shown(interposer))};
    if (auto bad = verify_signature(interposer)) return {std::nullopt, std::move(*bad)};
    if (auto refused = refused_folder()) return {std::nullopt, std::move(*refused)};
    // Load the enabled unlocker before Streamline probes DLSS-G support.
    vicious_gpu_mfg_unlocker_ensure_started();
    HMODULE module = LoadLibraryW(interposer.c_str());
    if (!module) return {std::nullopt, std::format("{} would not load", shown(interposer))};
    std::string missing;
    const auto export_of = [&](const char* name) -> void* {
        void* f = reinterpret_cast<void*>(GetProcAddress(module, name));
        if (!f && missing.empty()) missing = std::format("sl.interposer.dll has no {}", name);
        return f;
    };
    using Init = int32_t (*)(const Preferences*, uint64_t);
    using SetDevice = int32_t (*)(void*);
    using FeatureSupported = int32_t (*)(uint32_t, const AdapterInfo*);
    using Shutdown = int32_t (*)();
    // Each export is Streamline's function of that name, with its signature
    // from the SDK's sl_core_api.h.
    const auto sl_init = reinterpret_cast<Init>(export_of("slInit"));
    const auto shutdown = reinterpret_cast<Shutdown>(export_of("slShutdown"));
    const auto supported = reinterpret_cast<FeatureSupported>(export_of("slIsFeatureSupported"));
    const auto set_device = reinterpret_cast<SetDevice>(export_of("slSetD3DDevice"));
    const auto feature_function = reinterpret_cast<FeatureFunction>(export_of("slGetFeatureFunction"));
    const auto upgrade_interface = reinterpret_cast<UpgradeInterface>(export_of("slUpgradeInterface"));
    const auto new_frame_token = reinterpret_cast<NewFrameToken>(export_of("slGetNewFrameToken"));
    const auto set_constants = reinterpret_cast<SetConstants>(export_of("slSetConstants"));
    const auto set_tag_for_frame = reinterpret_cast<SetTagForFrame>(export_of("slSetTagForFrame"));
    if (!missing.empty()) return {std::nullopt, std::move(missing)};
    // Kept for the run: Streamline may read the preferences' strings later.
    // Its own folder first, then DLSS's (the comment at the top).
    static std::vector<std::wstring> path_texts;
    static std::vector<const wchar_t*> paths;
    path_texts.push_back(dir->native());
    const std::string dlss = vicious::gpu::env("VICIOUS_DLSS_PATH");
    if (!dlss.empty()) path_texts.push_back(core::utf16(dlss));
    // The player's own DLSS 5 file's, where it is asked for (neural.cpp).
    const std::string neural = vicious::gpu::env("VICIOUS_DLSS5_DIR");
    if (!neural.empty()) path_texts.push_back(core::utf16(neural));
    for (const std::wstring& p : path_texts) paths.push_back(p.c_str());
    static constexpr uint32_t FEATURES[3] = {FEATURE_DLSS_G, FEATURE_REFLEX, FEATURE_PCL};
    Preferences preferences{};
    preferences.base = base({0x1ca10965, 0xbf8e, 0x432b, {0x8d, 0xa1, 0x67, 0x16, 0xd8, 0x79, 0xfb, 0x14}}, 1);
    preferences.show_console = false;
    preferences.log_level = 1;
    preferences.paths_to_plugins = paths.data();
    preferences.num_paths_to_plugins = uint32_t(paths.size());
    preferences.log_message_callback = log_message;
    // No over-the-air updates: only the signed files in the folder.
    preferences.flags = USE_MANUAL_HOOKING | DISABLE_CL_STATE_TRACKING | USE_FRAME_BASED_RESOURCE_TAGGING;
    preferences.features_to_load = FEATURES;
    preferences.num_features_to_load = 3;
    preferences.engine_version = "1.0";
    preferences.project_id = "6f1a7c9e-2b54-4d3f-9a1e-7c2d5b8e4f31";
    preferences.render_api = 1;
    const int32_t result = sl_init(&preferences, SDK_VERSION);
    if (result != 0) return {std::nullopt, std::format("slInit: result {} (sl_result.h)", result)};
    vicious_gpu_infront_streamline();
    // From here Streamline is initialised: all of it is there, or it is shut
    // down again and the run goes on without it.
    const auto set_up = [&]() -> std::pair<std::optional<Api>, std::string> {
        // Frame generation on this card, system and driver, before anything
        // is made for it: the card the host device is on.
        LUID luid = device->GetAdapterLuid();
        AdapterInfo adapter{};
        adapter.base = base({0x0677315f, 0xa746, 0x4492, {0x9f, 0x42, 0xcb, 0x61, 0x42, 0xc9, 0xc3, 0xd4}}, 1);
        adapter.device_luid = reinterpret_cast<uint8_t*>(&luid);
        adapter.device_luid_size_in_bytes = uint32_t(sizeof luid);
        const int32_t result = supported(FEATURE_DLSS_G, &adapter);
        if (result != 0) {
            const char* cause = result == 2   ? "the graphics driver is too old"
                                : result == 3 ? "Windows is too old"
                                : result == 4 ? "hardware-accelerated GPU scheduling is off (Windows: Display, Graphics)"
                                : result == 6 || result == 7 ? "this card does not have it"
                                              : "another cause (sl_result.h)";
            return {std::nullopt, std::format("DLSS frame generation does not open: {} (slIsFeatureSupported result {})",
                                              cause, result)};
        }
        // Streamline's maximum is cached by the plug-in start below: lifted
        // first where the unlock is on (mfgunlock.cpp).
        vicious_gpu_mfg_unlock_before_streamline_start();
        // The host device, which lives as long as the process.
        const int32_t set = set_device(device);
        if (set != 0) return {std::nullopt, std::format("slSetD3DDevice: result {}", set)};
        vicious_gpu_mfg_unlock_after_streamline_start();
        std::string why;
        const auto function = [&](uint32_t feature, const char* name) -> void* {
            void* f = nullptr;
            const int32_t result = feature_function(feature, name, &f);
            if ((result != 0 || !f) && why.empty())
                why = std::format("{}: result {} (is its plugin in the folder?)", name, result);
            return result == 0 ? f : nullptr;
        };
        // Each is the feature's function of that name, with its signature from
        // the SDK's sl_dlss_g.h, sl_reflex.h and sl_pcl.h; looked up in turn,
        // the first missing one said.
        Api api{};
        api.upgrade_interface = upgrade_interface;
        api.new_frame_token = new_frame_token;
        api.set_constants = set_constants;
        api.set_tag_for_frame = set_tag_for_frame;
        api.feature_function = feature_function;
        if (why.empty()) api.dlssg_set_options = reinterpret_cast<DlssgSetOptions>(function(FEATURE_DLSS_G, "slDLSSGSetOptions"));
        if (why.empty()) api.dlssg_get_state = reinterpret_cast<DlssgGetState>(function(FEATURE_DLSS_G, "slDLSSGGetState"));
        if (why.empty()) api.reflex_set_options = reinterpret_cast<ReflexSetOptions>(function(FEATURE_REFLEX, "slReflexSetOptions"));
        if (why.empty()) api.reflex_sleep = reinterpret_cast<ReflexSleep>(function(FEATURE_REFLEX, "slReflexSleep"));
        if (why.empty()) api.pcl_set_marker = reinterpret_cast<PclSetMarker>(function(FEATURE_PCL, "slPCLSetMarker"));
        if (!why.empty()) return {std::nullopt, std::move(why)};
        return {api, {}};
    };
    auto made = set_up();
    // Streamline's own shutdown, after its init; nothing of ours holds anything of it.
    if (!made.first) shutdown();
    return made;
}

// sl_result.h's eWarnOutOfVRAM: the call did what it was asked (DLSS-G's
// options set, its state written) on a card near the end of its memory.
constexpr int32_t WARN_OUT_OF_VRAM = 39;

// A call's result taken as success: none, or the out-of-memory warning.
bool ok(int32_t result) { return result == 0 || result == WARN_OUT_OF_VRAM; }

Token token(const Api& api, uint64_t frame) {
    const uint32_t index = uint32_t(frame);
    Token token = nullptr;
    const int32_t result = api.new_frame_token(&token, &index);
    return ok(result) ? token : nullptr;
}

Viewport viewport() {
    return Viewport{base({0x171b6435, 0x9b3c, 0x4fc8, {0x99, 0x94, 0xfb, 0xe5, 0x25, 0x69, 0xaa, 0xa4}}, 1), 0};
}

// Results other than success, said once each per call. The memory warning has
// what stands unused on the card given back too.
void said(std::string_view call, int32_t result) {
    if (result == 0) return;
    if (result == WARN_OUT_OF_VRAM) vicious_gpu_card_warned();
    static std::mutex lock;
    static std::vector<std::pair<std::string_view, int32_t>> seen;
    std::lock_guard one(lock);
    for (const auto& [c, r] : seen)
        if (c == call && r == result) return;
    seen.emplace_back(call, result);
    if (result == WARN_OUT_OF_VRAM)
        vicious::gpu::logf(Level::Info, TARGET,
                           "Streamline: {} warned the card's memory is nearly full (eWarnOutOfVRAM, 39); taken as "
                           "success, as the call did its work (said once per call)",
                           call);
    else
        vicious::gpu::logf(Level::Warn, TARGET,
                           "Streamline: {} did not succeed (sl_result.h; said once per result) result={}", call, result);
}

// The DLSS-G options last given: 0 for none yet, else 1 + mode * 8 + frames
// generated.
std::atomic<uint32_t> GIVEN{0};

// (Bark on which each start is cut before it goes and healed when it is home: `<scent> <how often it never came home>`.
// Scent: fire spirit, its tamer, and bark scrolls of lay-up. Strange scent, or two that never came home: dawn waits for
// it as it always did.)
struct Notches {
    std::filesystem::path at;
    std::string scent;

    explicit Notches(ID3D12Device* device) {
        const auto cave = core::cache_folder();
        const auto dir = folder();
        if (!cave || !dir) return;
        std::string all = shown(*dir);
        resource::Com<IDXGIFactory4> factory;
        resource::Com<IDXGIAdapter1> adapter;
        DXGI_ADAPTER_DESC1 d{};
        LARGE_INTEGER v{};
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put()))) || FAILED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(adapter.put()))) ||
            FAILED(adapter->GetDesc1(&d)) || FAILED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v)))
            return;
        all += std::format("|{:x}:{:x}|{:x}", d.VendorId, d.DeviceId, uint64_t(v.QuadPart));
        std::vector<std::string> scrolls;
        std::error_code ec;
        for (std::filesystem::directory_iterator it(*dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code none;
            const auto size = it->file_size(none);
            const auto time = it->last_write_time(none);
            scrolls.push_back(std::format("|{} {} {}", core::utf8(it->path().filename().native()), uint64_t(size), int64_t(time.time_since_epoch().count())));
        }
        std::sort(scrolls.begin(), scrolls.end());
        for (const std::string& s : scrolls) all += s;
        uint64_t h = 0xcbf29ce484222325ull;
        for (const char c : all) h = (h ^ uint8_t(c)) * 0x100000001b3ull;
        scent = std::format("{:016x}", h);
        at = *cave / L"streamline-start.txt";
    }
    std::vector<std::string> lines() const {
        std::vector<std::string> out;
        std::ifstream in(at);
        for (std::string l; std::getline(in, l);)
            if (l.size() > 17 && l[16] == ' ') out.push_back(l);
        return out;
    }
    std::optional<uint32_t> lost() const {
        if (scent.empty()) return std::nullopt;
        for (const std::string& l : lines())
            if (l.starts_with(scent)) return uint32_t(std::strtoul(l.c_str() + 17, nullptr, 10));
        return std::nullopt;
    }
    bool cut(std::optional<uint32_t> n) const {
        if (scent.empty()) return false;
        if (n == lost()) return true;
        std::vector<std::string> all = lines();
        std::erase_if(all, [&](const std::string& l) { return l.starts_with(scent); });
        if (n) all.push_back(scent + " " + std::to_string(*n));
        if (all.size() > 8) all.erase(all.begin(), all.end() - 8);
        std::filesystem::path wet = at;
        wet += L".new";
        {
            std::ofstream out(wet, std::ios::trunc);
            for (const std::string& l : all) out << l << '\n';
            if (!out.flush()) return false;
        }
        return MoveFileExW(wet.c_str(), at.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    }
};

struct Start {
    ID3D12Device* device;
    Notches notches;
    uint32_t lost;
};
unsigned __stdcall carried(void* what) {
    const std::unique_ptr<Start> start(static_cast<Start*>(what));
    t_carries_it = true;
    const uint64_t from = GetTickCount64();
    vicious_gpu_streamline_init(start->device);
    start->device->Release();
    start->notches.cut(start->lost);  // (a tidy no is home too)
    vicious::gpu::logf(Level::Info, TARGET, "Streamline: started beside the title's own start, {} ms (VICIOUS_STEP_E2=0: the title waits for it)",
                       GetTickCount64() - from);
    t_carries_it = false;
    AWAY.store(false, std::memory_order_release);
    AWAY.notify_all();
    return 0;
}

void say(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx, std::string_view text) {
    if (sink) sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;
using vicious::gpu::Level;

extern "C" void vicious_gpu_streamline_init(void* device) {
    if (!device) return;
    std::call_once(SET_UP, [&] {
        auto [api, why] = load(static_cast<ID3D12Device*>(device));
        if (api) {
            API = *api;
            STATE.store(1, std::memory_order_release);
        } else {
            WHY = std::move(why);
            STATE.store(2, std::memory_order_release);
        }
    });
    if (STATE.load(std::memory_order_acquire) == 1)
        vicious::gpu::log(Level::Info, TARGET,
                          "Streamline: on; DLSS frame generation and Reflex go through it, the swap chain is its proxy");
    else
        vicious::gpu::logf(Level::Info, TARGET,
                           "Streamline: not set up ({}); no DLSS frame generation, Reflex is the driver's own, the swap "
                           "chain the system's",
                           WHY);
}

extern "C" void vicious_gpu_streamline_start(void* device) {
    if (!device || STATE.load(std::memory_order_acquire) != 0) return;
    auto* const d = static_cast<ID3D12Device*>(device);
    if (!vicious::core::step_on("E2")) return vicious_gpu_streamline_init(device);
    auto start = std::make_unique<Start>(d, Notches(d), 0u);
    const std::optional<uint32_t> lost = start->notches.lost();
    // (With unlocker its paws are in lay-up's own belly: dawn waits.)
    if (lost && *lost < 2 && vicious::gpu::env("VICIOUS_MFG_UNLOCKER") != "on" && start->notches.cut(*lost + 1)) {
        start->lost = *lost;
        // (Else somebody turning options over wakes unlocker in middle of it.)
        vicious_gpu_mfg_unlocker_ensure_started();
        d->AddRef();
        AWAY.store(true, std::memory_order_release);
        if (const uintptr_t t = _beginthreadex(nullptr, 8u << 20, &carried, start.get(), STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)) {
            (void)start.release();
            SetThreadDescription(reinterpret_cast<HANDLE>(t), L"vicious-streamline-start");
            CloseHandle(reinterpret_cast<HANDLE>(t));
            return;
        }
        AWAY.store(false, std::memory_order_release);
        d->Release();
    }
    vicious_gpu_streamline_init(device);
    start->notches.cut(lost.value_or(0));
    if (lost && *lost >= 2)
        vicious::gpu::logf(Level::Info, TARGET, "Streamline: {} starts of the program were cut short while it was starting; the title waits for it, "
                           "until the driver or its files change (cache\\streamline-start.txt)", *lost);
}

extern "C" void* vicious_gpu_streamline_upgrade_factory(void* factory) {
    const Api* a = api();
    if (!a || !factory) return nullptr;
    // The proxy takes over this reference.
    auto* given = static_cast<IDXGIFactory2*>(factory);
    given->AddRef();
    void* raw = given;
    const int32_t result = a->upgrade_interface(&raw);
    // On success the proxy, else the factory, each with that reference.
    if (result != 0) {
        if (raw) static_cast<IUnknown*>(raw)->Release();
        vicious::gpu::logf(Level::Error, TARGET,
                           "Streamline: slUpgradeInterface refused the factory; the swap chain is the system's and DLSS "
                           "frame generation shows no frames of its own result={}",
                           result);
        return nullptr;
    }
    return raw;
}

extern "C" int32_t vicious_gpu_streamline_active(void) { return api() ? 1 : 0; }
extern "C" int32_t vicious_gpu_streamline_home(void) { return AWAY.load(std::memory_order_acquire) ? 0 : 1; }

extern "C" int32_t vicious_gpu_streamline_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx) {
    till_home();
    if (STATE.load(std::memory_order_acquire) != 2) return 0;
    say(sink, ctx, WHY);
    return 1;
}

extern "C" int32_t vicious_gpu_streamline_reflex_mode(uint32_t mode, int32_t markers) {
    const Api* a = api();
    if (!a) return 0;
    ReflexOptions options{};
    options.base = base({0xf03af81a, 0x6d0b, 0x4902, {0xa6, 0x51, 0xc4, 0x96, 0x5e, 0x21, 0x54, 0x34}}, 1);
    options.mode = mode;
    options.use_markers_to_optimize = markers != 0;
    const int32_t result = a->reflex_set_options(&options);
    said("slReflexSetOptions", result);
    return ok(result) ? 1 : 0;
}

extern "C" int32_t vicious_gpu_streamline_reflex_sleep(uint64_t frame) {
    const Api* a = api();
    if (!a) return 0;
    const Token t = token(*a, frame);
    if (!t) return 0;
    const int32_t result = a->reflex_sleep(t);
    said("slReflexSleep", result);
    return ok(result) ? 1 : 0;
}

extern "C" int32_t vicious_gpu_streamline_marker(uint32_t kind, uint64_t frame) {
    const Api* a = api();
    if (!a) return 0;
    const Token t = token(*a, frame);
    if (!t) return 0;
    const int32_t result = a->pcl_set_marker(kind, t);
    said("slPCLSetMarker", result);
    return ok(result) ? 1 : 0;
}

extern "C" void vicious_gpu_streamline_camera_default(vicious_gpu_streamline_camera_t* out) {
    if (!out) return;
    *out = {};
    for (auto* m : {out->view_to_clip, out->clip_to_view, out->clip_to_lens_clip, out->clip_to_prev_clip,
                    out->prev_clip_to_clip})
        for (int i = 0; i < 4; i++) m[i][i] = 1.0f;
    out->mvec_scale[0] = out->mvec_scale[1] = 1.0f;
    out->up[1] = 1.0f;
    out->right[0] = 1.0f;
    out->forward[2] = 1.0f;
    out->near_plane = out->far_plane = out->fov = out->aspect = INVALID_FLOAT;
    out->camera_motion_included = 1;
}

extern "C" int32_t vicious_gpu_streamline_set_constants(uint64_t frame, const vicious_gpu_streamline_camera_t* camera) {
    const Api* a = api();
    if (!a || !camera) return 0;
    const Token t = token(*a, frame);
    if (!t) return 0;
    Constants c{};
    c.base = base(CONSTANTS_KIND, 2);
    std::memcpy(c.view_to_clip, camera->view_to_clip, sizeof c.view_to_clip);
    std::memcpy(c.clip_to_view, camera->clip_to_view, sizeof c.clip_to_view);
    std::memcpy(c.clip_to_lens_clip, camera->clip_to_lens_clip, sizeof c.clip_to_lens_clip);
    std::memcpy(c.clip_to_prev_clip, camera->clip_to_prev_clip, sizeof c.clip_to_prev_clip);
    std::memcpy(c.prev_clip_to_clip, camera->prev_clip_to_clip, sizeof c.prev_clip_to_clip);
    std::memcpy(c.jitter, camera->jitter, sizeof c.jitter);
    std::memcpy(c.mvec_scale, camera->mvec_scale, sizeof c.mvec_scale);
    std::memcpy(c.pinhole_offset, camera->pinhole_offset, sizeof c.pinhole_offset);
    std::memcpy(c.position, camera->position, sizeof c.position);
    std::memcpy(c.up, camera->up, sizeof c.up);
    std::memcpy(c.right, camera->right, sizeof c.right);
    std::memcpy(c.forward, camera->forward, sizeof c.forward);
    c.near_plane = camera->near_plane;
    c.far_plane = camera->far_plane;
    c.fov = camera->fov;
    c.aspect = camera->aspect;
    c.motion_vectors_invalid_value = INVALID_FLOAT;
    c.depth_inverted = camera->depth_inverted;
    c.camera_motion_included = camera->camera_motion_included;
    c.motion_vectors_3d = camera->motion_vectors_3d;
    c.reset = camera->reset;
    c.orthographic = camera->orthographic;
    c.motion_vectors_dilated = camera->motion_vectors_dilated;
    c.motion_vectors_jittered = camera->motion_vectors_jittered;
    c.min_relative_linear_depth_object_separation = 40.0f;
    const Viewport v = viewport();
    const int32_t result = a->set_constants(&c, t, &v);
    said("slSetConstants", result);
    return ok(result) ? 1 : 0;
}

extern "C" int32_t vicious_gpu_streamline_tag(uint64_t frame, void* list, const vicious_gpu_streamline_tag_t* depth,
                                              const vicious_gpu_streamline_tag_t* vectors,
                                              const vicious_gpu_streamline_tag_t* hudless,
                                              const vicious_gpu_streamline_tag_t* interface_alone,
                                              const uint32_t* part) {
    const Api* a = api();
    if (!a || !list || !depth || !vectors) return 0;
    const Token t = token(*a, frame);
    if (!t) return 0;
    const auto resource = [](const vicious_gpu_streamline_tag_t& tag) {
        // A live texture of the caller's.
        auto* texture = static_cast<ID3D12Resource*>(tag.texture);
        const D3D12_RESOURCE_DESC desc = texture->GetDesc();
        Resource r{};
        r.base = base({0x3a9d70cf, 0x2418, 0x4b72, {0x83, 0x91, 0x13, 0xf8, 0x72, 0x1c, 0x72, 0x61}}, 1);
        r.native = texture;
        r.state = tag.state;
        r.width = uint32_t(desc.Width);
        r.height = desc.Height;
        r.native_format = uint32_t(desc.Format);
        r.mip_levels = desc.MipLevels;
        r.array_layers = desc.DepthOrArraySize;
        r.flags = uint32_t(desc.Flags);
        return r;
    };
    Resource resources[4];
    constexpr uint32_t KINDS[4] = {BUFFER_DEPTH, BUFFER_MOTION_VECTORS, BUFFER_HUDLESS, BUFFER_INTERFACE};
    const vicious_gpu_streamline_tag_t* given[4] = {depth, vectors, hudless, interface_alone};
    uint32_t count = 0;
    ResourceTag tags[5];
    const Base kind = base({0x4c6a5aad, 0xb445, 0x496c, {0x87, 0xff, 0x1a, 0xf3, 0x84, 0x5b, 0xe6, 0x53}}, 1);
    for (uint32_t i = 0; i < 4; i++) {
        if (!given[i]) continue;
        resources[i] = resource(*given[i]);
        tags[count++] = ResourceTag{kind, &resources[i], KINDS[i], ONLY_VALID_NOW,
                                    Extent{given[i]->top, given[i]->left, given[i]->width, given[i]->height}};
    }
    if (part) tags[count++] = ResourceTag{kind, nullptr, BUFFER_WINDOW, ONLY_VALID_NOW, Extent{part[1], part[0], part[2], part[3]}};
    const Viewport v = viewport();
    // Tags of the SDK's layout over resources alive for the call; an open
    // list of the caller's.
    const int32_t result = a->set_tag_for_frame(t, &v, tags, count, list);
    said("slSetTagForFrame", result);
    return ok(result) ? 1 : 0;
}

extern "C" int32_t vicious_gpu_streamline_dlssg(int32_t on, uint32_t count) {
    // More than one generated only once the model is unlocked, where that is
    // asked (mfgunlock.cpp).
    if (on) count = vicious_gpu_mfg_unlock_allowed(count);
    const Api* a = api();
    if (!a) return 0;
    // (Off with a count and off without are two states: a pause, and the end.)
    const uint32_t key = 1 + uint32_t(on != 0) * 8 + count;
    if (GIVEN.load(std::memory_order_relaxed) == key) return 1;
    DlssgOptions options{};
    options.base = base({0xfac5f1cb, 0x2dfd, 0x4f36, {0xa1, 0xe6, 0x3a, 0x9e, 0x86, 0x52, 0x56, 0xc5}}, 5);
    options.mode = uint32_t(on != 0);
    options.num_frames_to_generate = count > 1 ? count : 1;
    options.flags = on || count != 0 ? RETAIN_RESOURCES_WHEN_OFF : 0;
    options.reserved15 = 2;
    const Viewport v = viewport();
    vicious_gpu_reflex_changed();
    const int32_t result = a->dlssg_set_options(&v, &options);
    said("slDLSSGSetOptions", result);
    if (ok(result)) {
        GIVEN.store(key, std::memory_order_relaxed);
        vicious::gpu::logf(Level::Debug, TARGET, "Streamline: DLSS-G options given on={} count={}", on != 0, count);
    }
    return ok(result) ? 1 : 0;
}

extern "C" int32_t vicious_gpu_streamline_dlssg_state(uint32_t* out) {
    const Api* a = api();
    if (!a) return 0;
    DlssgState state{};
    state.base = base({0xcc8ac8e1, 0xa179, 0x44f5, {0x97, 0xfa, 0xe7, 0x41, 0x12, 0xf9, 0xbc, 0x61}}, 4);
    const Viewport v = viewport();
    // A state of the SDK's layout for it to write; no options.
    const int32_t result = a->dlssg_get_state(&v, &state, nullptr);
    said("slDLSSGGetState", result);
    if (!ok(result)) return 0;
    if (out) {
        out[0] = state.status;
        out[1] = state.num_frames_actually_presented;
        out[2] = state.num_frames_to_generate_max;
        out[3] = state.is_vsync_support_available;
    }
    return 1;
}

extern "C" int32_t vicious_gpu_streamline_reflex_report(vicious_gpu_streamline_report_t* out) {
    const Api* a = api();
    if (!a || !out) return 0;
    // Looked up at the first ask, said once.
    static const ReflexGetState get_state = [a]() -> ReflexGetState {
        void* f = nullptr;
        const int32_t result = a->feature_function(FEATURE_REFLEX, "slReflexGetState", &f);
        if (result != 0 || !f) {
            vicious::gpu::logf(Level::Warn, TARGET,
                               "VICIOUS_REFLEX_LATENCY: Streamline's Reflex plugin has no slReflexGetState; the "
                               "driver's own call only result={}",
                               result);
            return nullptr;
        }
        // The plugin's function of that name, signature from sl_reflex.h.
        return reinterpret_cast<ReflexGetState>(f);
    }();
    if (!get_state) return 0;
    constexpr Guid REPORT = {0x0d569b37, 0xa1c8, 0x4453, {0xbe, 0x4d, 0x40, 0xf4, 0xde, 0x57, 0x95, 0x2b}};
    constexpr Guid REPORT2 = {0x68bb0632, 0x5e1c, 0x402b, {0x89, 0x9d, 0xb4, 0x9f, 0x63, 0x3c, 0x56, 0xc2}};
    auto state = std::make_unique<ReflexState>();
    state->base = base({0xf0bb5985, 0xdaf9, 0x4728, {0xb2, 0xfd, 0xae, 0x80, 0xa2, 0xbd, 0x79, 0x89}}, 2);
    for (ReflexReport& r : state->frame_report) r.base = base(REPORT, 1);
    for (ReflexReport2& r : state->frame_report2) r.base = base(REPORT2, 1);
    // A state of the SDK's layout (version 2) for it to write.
    const int32_t result = get_state(state.get());
    said("slReflexGetState", result);
    out->result = ok(result) ? 0 : result;
    out->count = 0;
    if (!ok(result)) return 2;
    out->low_latency_available = state->low_latency_available != 0;
    out->report_available = state->latency_report_available != 0;
    for (const ReflexReport& r : state->frame_report) {
        if (r.frame_id == 0) continue;
        vicious_gpu_streamline_report_frame_t& f = out->frames[out->count++];
        f.id = r.frame_id;
        std::memcpy(f.times, r.times, sizeof f.times);
        f.gpu_active_us = r.gpu_active_render_time_us;
        f.gpu_frame_us = r.gpu_frame_time_us;
    }
    return 1;
}
