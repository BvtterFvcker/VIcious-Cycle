// NVIDIA DLSS in place of the title's own upscaler, when asked for
// (VICIOUS_UPSCALER=dlss; without it the title keeps its own).
//
// The title calls FidelityFX through four imports of
// amd_fidelityfx_loader_xbox.dll; apps\vicious puts
// vicious_gpu_dlss_create_context, _destroy_context, _query and _dispatch in
// their slots, so the console's FidelityFX code never runs. The descriptions
// are FidelityFX's public API (ffx_api.h, ffx_upscale.h): a context is an
// object of ours, made for DLSS when the title makes it. The jitter queries
// are answered as the title's FSR answers them, and a dispatch is a DLSS
// evaluation recorded into the title's host list where the dispatch stands.
// The title picks the FidelityFX path only on a Series S; apps\vicious
// detours its pick, after vicious_gpu_dlss_prepare said DLSS is ready.
//
// Whether DLSS or the title's own upscaler answers, and at what part of the
// output size the title renders for DLSS, is asked for at any time
// (ask_upscaler, ask_scale: the layer's settings) and taken up where the
// title takes up its own settings: at its start and at its frame reset,
// which makes the render-size targets, the upscaler and its context again
// from sizes it asks for anew: every reset destroys the title's FidelityFX
// context and makes it again (its callback 18, "FidelityFX upscaler (FSR)"),
// so what a reset takes up starts on a new context. The reset's callback that
// sets those sizes is detoured (resetting) and what is asked is taken there,
// so every size the reset reads is the new one and none read before it is;
// outside a reset the title is answered as it was at the last. A change asks
// the title for the reset by the request its own settings raise, on the
// title's render thread as it begins a frame (render_frame_begins). The
// thread matters: the render thread tests the request twice at a frame's
// end, before and after it lets the update thread go on. A reset found at
// the first test runs while the update thread waits; one found only at the
// second runs while the update thread builds the next frame, which is then
// recorded with pointers the reset freed (the cascade shadows' shader
// instance, for one). Raised on the render thread at its frame's begin, the
// request is there at the first test.
//
// NGX is called by function pointer from the driver's core library
// (_nvngx.dll), not linked: nothing of NVIDIA's is part of this program. Its
// parameter maps are a C++ interface, called through its table of virtual
// functions, whose layout is checked at start (Layout).
//
// DLSS's history starts anew (its Reset) when the context's last dispatch did
// not reach an evaluation, or its last good evaluation is over 1 s old (a
// pause, a loading screen): the title's own reset flag only says so for its
// camera cuts.
#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bridge/gpu.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpudraw.h"
#include "bridge/gpuhost.h"
#include "bridge/gpulist.h"
#include "bridge/gpumem.h"
#include "bridge/gpumips.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "core/text.h"
#include "bridge/gputitlelist.h"
#include "gpu/common.h"
#include "gpu/host/frametiming.h"
#include "gpu/host/sidecar.h"
#include "gpu/present/dlssinputs.h"
#include "gpu/present/dlssparts.h"
#include "gpu/present/floattext.h"
#include "gpu/present/neural.h"
#include "gpu/present/ngx.h"

#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

// RegGetValueW (the registry's folders of NGX's core).
#pragma comment(lib, "advapi32.lib")

namespace vicious::gpu::present {
namespace {

// The game camera's last fields of view as the title gave them and as the
// field of view setting widened them (degrees, as two floats' bits), the
// newest at FOV_NEXT - 1; equal while they are the title's own. (A dispatch is
// a frame or two behind the camera, whose view changes as it aims.)
constexpr uint32_t FOVS = 8;
std::atomic<uint64_t> FOV_WIDENED[FOVS];
std::atomic<uint32_t> FOV_NEXT{0};

// The dispatch's field of view `given` (radians): the widened one where it is
// the camera's own the setting widened, for the frame was drawn with that.
float fov_drawn(float given) {
    constexpr float RADIANS = 3.14159265f / 180.0f;
    const uint32_t next = FOV_NEXT.load(std::memory_order_acquire);
    for (uint32_t back = 1; back <= FOVS; back++) {
        const uint64_t both = FOV_WIDENED[(next - back) % FOVS].load(std::memory_order_relaxed);
        const uint32_t lo = uint32_t(both), hi = uint32_t(both >> 32);
        float own, used;
        std::memcpy(&own, &lo, 4);
        std::memcpy(&used, &hi, 4);
        if (both == 0) return given;
        if (std::abs(given - own * RADIANS) <= 1e-3f * std::abs(given)) return own == used ? given : used * RADIANS;
    }
    return given;
}

using vicious::gpu::Level;
using dlss::GRID;

constexpr std::string_view TARGET = "vicious_gpu::dlss";

// A text set once, the first setting kept.
class OnceText {
public:
    void set(std::string text) {
        auto* made = new std::string(std::move(text));
        const std::string* none = nullptr;
        if (!at_.compare_exchange_strong(none, made, std::memory_order_acq_rel)) delete made;
    }
    const std::string* get() const { return at_.load(std::memory_order_acquire); }

private:
    std::atomic<const std::string*> at_{nullptr};
};

// Whether DLSS is to answer the title's upscaler, where the host has it
// (checked when the title loads): VICIOUS_UPSCALER=dlss (any case, spaces
// around). Without it the title's own stays, unhooked.
bool wanted() {
    static const bool on = [] {
        std::string v = vicious::gpu::env("VICIOUS_UPSCALER");
        std::erase_if(v, [](char c) { return std::strchr(" \t\r\n\v\f", c) != nullptr; });
        for (char& c : v) c = char(c | 0x20);
        return v == "dlss";
    }();
    return on;
}

// Ray Reconstruction (VICIOUS_RAY_RECONSTRUCTION=1, or raw: with the title's
// reflections unsmoothed, app/refllists.cpp): DLSS's other model, which
// takes the noise out of traced light while it makes the picture large. It is
// told of the title's surfaces and camera (draw/rayguides.cpp); a picture
// whose surfaces are not known is made by the ordinary model. THERE: the
// library has it for this card; GIVEN_UP: it was refused, for the whole run.
bool rays_asked() {
    static const bool on = [] {
        const std::string v = vicious::gpu::env("VICIOUS_RAY_RECONSTRUCTION");
        return v == "1" || v == "raw";
    }();
    return on;
}
std::atomic<bool> RAYS_THERE{false}, RAYS_GIVEN_UP{false};
std::atomic<uint64_t> RAYS_MADE_AT{0};  // steady ns
bool rays_on() {
    return rays_asked() && RAYS_THERE.load(std::memory_order_relaxed) && !RAYS_GIVEN_UP.load(std::memory_order_relaxed);
}

// The upscalers: the title's own (TAA2), DLSS.
constexpr uint32_t OWN = 0;
constexpr uint32_t DLSS = 1;

// What is asked for: the upscaler, and the render size as a part of the
// output size (an f32's bits); two thirds (DLSS Quality) until a pick asks.
std::atomic<uint32_t> ASKED_UPSCALER{OWN};
std::atomic<uint32_t> ASKED_SCALE{0x3F2A'AAAB};

// What the title is answered with: the scale's bits, the upscaler above them
// (UPSCALER_SHIFT); nothing until the title first asks.
constexpr uint64_t NOT_TAKEN = UINT64_MAX;
constexpr uint32_t UPSCALER_SHIFT = 32;
std::atomic<uint64_t> TAKEN{NOT_TAKEN};

// Why DLSS cannot answer in this run.
OnceText MISSING;

// The title's request for its frame reset (g_frame_reset_request, a byte),
// as an address; 0 where the reset is not hooked, and what is asked later
// than the start is then for the next start.
std::atomic<size_t> RESET_REQUEST{0};

// The title's render thread tells its frames' begins (render_frame_begins);
// without them the request is not raised.
std::atomic<bool> RENDER_THREAD{false};

// Why DLSS does not answer in this run, where it cannot.
OnceText NOT_USED;

float f32_of(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

uint32_t bits_of(float f) {
    uint32_t bits;
    std::memcpy(&bits, &f, 4);
    return bits;
}

// A float to i32: NaN 0, out of range the nearest end.
int32_t sat_i32(double v) {
    if (std::isnan(v)) return 0;
    if (v >= 2147483647.0) return INT32_MAX;
    if (v <= -2147483648.0) return INT32_MIN;
    return int32_t(v);
}

// ---- NGX (nvsdk_ngx_defs.h, nvsdk_ngx.h; its functions and maps: ngx.h)

using namespace nvngx;

// The core's exports (__cdecl, the Win64 convention).
struct CommonInfo;
using InitProjectId = uint32_t (*)(const char* project, int32_t engine, const char* engine_version,
                                   const wchar_t* data_path, void* device, uint32_t version, const CommonInfo* info);
using LogCallback = void (*)(const char* message, uint32_t level, int32_t feature);

// NVSDK_NGX_FeatureCommonInfo.
struct CommonInfo {
    const wchar_t* const* paths;
    uint32_t path_count;
    void* internal;
    LogCallback log;
    uint32_t log_level;
    bool other_sinks_off;
};

constexpr uint32_t NGX_VERSION_API = 0x15;
constexpr int32_t NGX_ENGINE_CUSTOM = 0;
constexpr int32_t NGX_FEATURE_SUPER_SAMPLING = 1;
constexpr int32_t NGX_FEATURE_RAY_RECONSTRUCTION = 13;
constexpr int32_t DLSS_IS_HDR = 1 << 0;
constexpr int32_t DLSS_MV_LOW_RES = 1 << 1;
constexpr int32_t DLSS_MV_JITTERED = 1 << 2;
constexpr int32_t DLSS_DEPTH_INVERTED = 1 << 3;
constexpr int32_t DLSS_AUTO_EXPOSURE = 1 << 6;
// NVSDK_NGX_DLSS_Hint_Render_Preset_M: the transformer model's default for
// DLAA, Quality and Balanced.
constexpr uint32_t PRESET_K = 11;

constexpr Layout LAYOUTS[2] = {
    {4, 3, 6, 1, 12, 11, 14, "overloads in reverse order"},
    {3, 4, 1, 6, 11, 12, 9, "overloads in declared order"},
};

// Set once by prepare; never freed.
std::atomic<const Ngx*> NGX{nullptr};

const Ngx* ngx() { return NGX.load(std::memory_order_acquire); }

// NGX's calls are not thread-safe: every one goes under this.
std::mutex LOCK;

// Whether `upscaler` can answer in this run.
bool ready(uint32_t upscaler) { return upscaler == DLSS ? ngx() != nullptr : true; }

const char* name(uint32_t upscaler) { return upscaler == DLSS ? "DLSS" : "the title's own"; }

// The upscaler of what is asked or taken.
uint32_t upscaler_of(uint64_t taken) { return uint32_t(taken >> UPSCALER_SHIFT); }

// The upscaler asked for, as it can answer: DLSS asked and not ready leaves
// the title's own (status says why).
uint32_t asked_upscaler() {
    const uint32_t u = ASKED_UPSCALER.load(std::memory_order_relaxed);
    return ready(u) ? u : OWN;
}

// The scale asked for: the settings', or lower where dynamic resolution holds
// the render lower (cpp\gpu\memory\dynres.cpp).
uint64_t asked_for() {
    uint32_t scale = ASKED_SCALE.load(std::memory_order_relaxed);
    const float held = vicious_gpu_dynres_held();
    if (held < f32_of(scale)) scale = bits_of(held);
    return uint64_t(scale) | uint64_t(asked_upscaler()) << UPSCALER_SHIFT;
}

// What is asked for is taken while the title runs.
bool live() {
    return NOT_USED.get() == nullptr && RESET_REQUEST.load(std::memory_order_relaxed) != 0 &&
           RENDER_THREAD.load(std::memory_order_relaxed);
}

// For the settings menu: how the upscaler stands against what was asked for:
// whether DLSS answers, why it is not there, or when what is asked is taken;
// empty with nothing to say.
std::string status() {
    if (const std::string* why = NOT_USED.get()) return std::format("Not there: {}.", *why);
    std::vector<std::string> said;
    const uint32_t asked = ASKED_UPSCALER.load(std::memory_order_relaxed);
    if (asked == DLSS && !ready(asked)) {
        const std::string* missing = MISSING.get();
        said.push_back(std::format("{} not there: {}.", name(asked), missing ? *missing : std::string("not readied")));
    }
    const uint64_t taken = TAKEN.load(std::memory_order_relaxed);
    if (taken != NOT_TAKEN && taken != asked_for()) {
        said.emplace_back(live() ? "Waits for the title's frame reset." : "Taken at the next start.");
    } else if (upscaler_of(taken == NOT_TAKEN ? asked_for() : taken) == DLSS) {
        said.emplace_back("DLSS answers.");
    }
    if (std::string neural = neural_status(); !neural.empty()) said.push_back(std::move(neural));
    std::string out;
    for (size_t i = 0; i < said.size(); i++) {
        if (i) out += ' ';
        out += said[i];
    }
    return out;
}

// What the title is answered with: at its first question what is asked, from
// then on what its last frame reset took (resetting).
uint64_t taken() {
    const uint64_t asked = asked_for();
    uint64_t held = NOT_TAKEN;
    if (TAKEN.compare_exchange_strong(held, asked, std::memory_order_relaxed, std::memory_order_relaxed)) return asked;
    return held;
}

// The upscaler that answers as the title was last told, or as asked before
// it was told anything (for the settings menu): OWN or DLSS.
uint32_t upscaler() {
    const uint64_t t = TAKEN.load(std::memory_order_relaxed);
    return upscaler_of(t == NOT_TAKEN ? asked_for() : t);
}

// The render size on the path DLSS answers for an output of `width` x
// `height`: each side the scale taken of the output's, to the nearest line
// of the title's grid (GRID) that is not past the output's.
std::pair<int32_t, int32_t> render_size(int32_t width, int32_t height) {
    const double scale = double(f32_of(uint32_t(taken())));
    // (At the whole size every line: 1,080 is no multiple of the grid.)
    if (scale >= 1.0) return {std::max(width, 1), std::max(height, 1)};
    const auto side = [&](int32_t output) {
        const int32_t lines = sat_i32(std::floor(double(output) * scale / double(GRID) + 0.5));
        return std::max(std::min(lines, output / GRID), 1) * GRID;
    };
    return {side(width), side(height)};
}

// ---- loading NGX

using core::utf16;

// A text value under HKEY_LOCAL_MACHINE.
std::optional<std::string> registry_text(const wchar_t* key, const wchar_t* value) {
    std::vector<wchar_t> buffer(1024, L'\0');
    DWORD bytes = DWORD(buffer.size() * 2);
    // Terminated strings and a buffer of `bytes` bytes.
    const LSTATUS status = RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ, nullptr, buffer.data(), &bytes);
    if (status != 0) return std::nullopt;
    const size_t len = size_t(std::find(buffer.begin(), buffer.end(), L'\0') - buffer.begin());
    return core::utf8({buffer.data(), len});
}

// The folders the registry names for NGX's core, in the order NVIDIA's own
// loader reads them (nvsdk_ngx_loader.h): the driver's keys (a driver
// installed into the driver store), then the older location, which is the
// one Wine and Proton set. The loader's first source, a query of the adapter
// for the same path, is not made.
std::vector<std::string> core_folders() {
    constexpr std::pair<const wchar_t*, const wchar_t*> KEYS[3] = {
        {L"SYSTEM\\CurrentControlSet\\Services\\nvlddmkm\\Parameters\\NGXCore", L"NGXPath"},
        {L"SYSTEM\\CurrentControlSet\\Services\\nvlddmkm\\NGXCore", L"NGXPath"},
        {L"SOFTWARE\\NVIDIA Corporation\\Global\\NGXCore", L"FullPath"},
    };
    std::vector<std::string> out;
    for (const auto& [key, value] : KEYS)
        if (auto text = registry_text(key, value)) out.push_back(std::move(*text));
    return out;
}

struct Loaded {
    HMODULE module;
    std::string path;
};

// Loads NGX's core: from the registry's folders, else by name. Its error:
// why not.
std::optional<Loaded> load_core(std::string& error) {
    std::vector<std::string> paths;
    for (std::string folder : core_folders()) {
        while (!folder.empty() && folder.back() == '\\') folder.pop_back();
        paths.push_back(folder + "\\_nvngx.dll");
    }
    paths.emplace_back("_nvngx.dll");
    paths.emplace_back("nvngx.dll");
    std::string tried;
    for (const std::string& path : paths) {
        const std::wstring w = utf16(path);
        // A terminated path.
        if (HMODULE module = LoadLibraryW(w.c_str())) return Loaded{module, path};
        if (!tried.empty()) tried += ", ";
        tried += path;
    }
    error = std::format("no NGX core ({})", tried);
    return std::nullopt;
}

// An export of the core, or why not into `error`.
FARPROC export_of(HMODULE module, const char* name, std::string& error) {
    // A loaded module and a terminated name.
    FARPROC f = GetProcAddress(module, name);
    if (!f) error = std::format("the NGX core has no {}", name);
    return f;
}

// NGX's own log lines (VICIOUS_DLSS_LOG=1).
void ngx_log(const char* message, uint32_t, int32_t) {
    if (!message) return;
    // NGX passes a terminated string, valid for the call.
    std::string_view text(message);
    while (!text.empty() && std::strchr(" \t\r\n\v\f", text.back())) text.remove_suffix(1);
    vicious::gpu::logf(Level::Debug, TARGET, "NGX: the library says: {}", text);
}

// Which layout the core's parameter maps have: an integer and a float set
// and read back on a map of its own. None if neither layout reads them.
std::optional<Layout> probe(GetParams allocate, DestroyParams destroy) {
    for (const Layout& layout : LAYOUTS) {
        Params* params = nullptr;
        // The core's export; it writes the map's pointer.
        if (!succeeded(allocate(&params)) || !params) return std::nullopt;
        const Map map{params, layout};
        map.set_u32("vicious.probe.u32", 0x1234'5678);
        map.set_f32("vicious.probe.f32", 2.5f);
        const auto f = map.get(layout.get_f32, "vicious.probe.f32");
        const bool whole = map.get_u32("vicious.probe.u32") == std::optional<uint32_t>(0x1234'5678) && f &&
                           uint32_t(*f) == bits_of(2.5f);
        // A map from `allocate`.
        destroy(params);
        if (whole) return layout;
    }
    return std::nullopt;
}

// A u32: an optional '+', digits only, no overflow.
std::optional<uint32_t> parse_u32(std::string_view v) {
    if (!v.empty() && v.front() == '+') v.remove_prefix(1);
    if (v.empty()) return std::nullopt;
    uint64_t n = 0;
    for (char c : v) {
        if (c < '0' || c > '9') return std::nullopt;
        n = n * 10 + uint64_t(c - '0');
        if (n > UINT32_MAX) return std::nullopt;
    }
    return uint32_t(n);
}

// The preset asked (VICIOUS_DLSS_PRESET: a letter or the number), else K.
uint32_t preset() {
    std::string v = vicious::gpu::env("VICIOUS_DLSS_PRESET");
    std::string_view t = v;
    while (!t.empty() && std::strchr(" \t\r\n\v\f", t.front())) t.remove_prefix(1);
    while (!t.empty() && std::strchr(" \t\r\n\v\f", t.back())) t.remove_suffix(1);
    if (auto n = parse_u32(t)) return *n;
    if (t.size() == 1) {
        const char c = char(t[0] >= 'a' && t[0] <= 'z' ? t[0] - 'a' + 'A' : t[0]);
        if (c >= 'A' && c <= 'O') return uint32_t(c - 'A') + 1;
    }
    return PRESET_K;
}

// Ray Reconstruction's model (VICIOUS_RAY_MODEL: d, e or f), or 0: the library's own.
uint32_t ray_model() {
    static const uint32_t model = [] {
        const std::string v = vicious::gpu::env("VICIOUS_RAY_MODEL");
        return v.size() == 1 && (v[0] | 0x20) >= 'd' && (v[0] | 0x20) <= 'f' ? uint32_t((v[0] | 0x20) - 'a') + 1 : 0;
    }();
    return model;
}

std::string preset_name(uint32_t preset) {
    if (preset >= 1 && preset <= 15) return std::string(1, char('A' + (preset - 1)));
    return std::to_string(preset);
}

std::string debug_option(const std::optional<int32_t>& v) { return v ? std::format("Some({})", *v) : "None"; }

// The process's folder for temporary files (the newer call where Windows
// has it).
std::wstring temp_dir() {
    using TempPath2 = DWORD(WINAPI*)(DWORD, LPWSTR);
    static const TempPath2 two = [] {
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        return kernel ? reinterpret_cast<TempPath2>(GetProcAddress(kernel, "GetTempPath2W")) : nullptr;
    }();
    wchar_t buffer[MAX_PATH + 2] = {};
    const DWORD n = two ? two(MAX_PATH + 1, buffer) : GetTempPathW(MAX_PATH + 1, buffer);
    return std::wstring(buffer, std::min<DWORD>(n, MAX_PATH + 1));
}

// Makes NGX ready on the host device, before the title runs: loads the core,
// initialises it with a project identifier, asks whether DLSS is there and
// checks the parameter maps' layout. True: `out` the line to print; false:
// why DLSS is not used.
bool prepare(std::string& out) {
    VICIOUS_GPU_ZONE("upscaler: prepare");
    void* device = vicious_gpu_host_device();
    if (!device) {
        out = "no host D3D12 device";
        return false;
    }
    const std::optional<Loaded> loaded = load_core(out);
    if (!loaded) return false;
    const HMODULE module = loaded->module;
    const std::string& core = loaded->path;
    FARPROC init_at = export_of(module, "NVSDK_NGX_D3D12_Init_ProjectID", out);
    if (!init_at) return false;
    FARPROC capability_at = export_of(module, "NVSDK_NGX_D3D12_GetCapabilityParameters", out);
    if (!capability_at) return false;
    FARPROC allocate_at = export_of(module, "NVSDK_NGX_D3D12_AllocateParameters", out);
    if (!allocate_at) return false;
    FARPROC destroy_at = export_of(module, "NVSDK_NGX_D3D12_DestroyParameters", out);
    if (!destroy_at) return false;
    FARPROC create_at = export_of(module, "NVSDK_NGX_D3D12_CreateFeature", out);
    if (!create_at) return false;
    FARPROC evaluate_at = export_of(module, "NVSDK_NGX_D3D12_EvaluateFeature", out);
    if (!evaluate_at) return false;
    FARPROC release_at = export_of(module, "NVSDK_NGX_D3D12_ReleaseFeature", out);
    if (!release_at) return false;
    // The core's exports, of these signatures (nvsdk_ngx.h).
    const auto init = reinterpret_cast<InitProjectId>(init_at);
    const auto get_capability = reinterpret_cast<GetParams>(capability_at);
    const auto allocate = reinterpret_cast<GetParams>(allocate_at);
    const auto destroy = reinterpret_cast<DestroyParams>(destroy_at);
    const auto create = reinterpret_cast<CreateFeature>(create_at);
    const auto evaluate = reinterpret_cast<EvaluateFeature>(evaluate_at);
    const auto release = reinterpret_cast<ReleaseFeature>(release_at);
    // The model's folder, searched after the program's own.
    std::optional<std::string> model;
    {
        std::string v = vicious::gpu::env("VICIOUS_DLSS_PATH");
        if (v.find_first_not_of(" \t\r\n\v\f") != std::string::npos) model = std::move(v);
    }
    // Kept for the run: NGX may look in the folder after init returns.
    const wchar_t* const* paths = nullptr;
    uint32_t path_count = 0;
    // Behind it the folder of the player's own DLSS 5 file, where it is asked
    // for (neural.cpp).
    const std::string& neural = neural_folder();
    if (model || !neural.empty()) {
        auto** list = new const wchar_t* [2] {};
        if (model) list[path_count++] = (new std::wstring(utf16(*model)))->c_str();
        if (!neural.empty()) list[path_count++] = (new std::wstring(utf16(neural)))->c_str();
        paths = list;
    }
    const bool log = vicious::gpu::env("VICIOUS_DLSS_LOG") == "1";
    auto* info = new CommonInfo{paths, path_count, nullptr, log ? &ngx_log : nullptr, log ? 1u : 0u, false};
    // NGX writes its own files (logs) under this folder.
    const std::wstring data = temp_dir();
    // A project identifier of ours (GUID form), engine "custom".
    constexpr const char* PROJECT = "6e0c1f52-5b0a-4c1e-9d63-2f1a7c9b4d10";
    // The export, with terminated strings, the live host device and an
    // information block that outlives the call.
    uint32_t result = init(PROJECT, NGX_ENGINE_CUSTOM, "1.0", data.c_str(), device, NGX_VERSION_API, info);
    if (!succeeded(result)) {
        out = std::format("NGX init refused ({:#x}; core {})", result, core);
        return false;
    }
    const std::optional<Layout> layout = probe(allocate, destroy);
    if (!layout) {
        out = "NGX's parameter maps have neither known layout";
        return false;
    }
    Params* caps = nullptr;
    // The export; it writes the map's pointer.
    result = get_capability(&caps);
    if (!succeeded(result) || !caps) {
        out = std::format("NGX gave no capability parameters ({:#x})", result);
        return false;
    }
    const Map map{caps, *layout};
    const std::optional<int32_t> available = map.get_i32("SuperSampling.Available");
    const std::optional<int32_t> old_driver = map.get_i32("SuperSampling.NeedsUpdatedDriver");
    const std::optional<int32_t> init_result = map.get_i32("SuperSampling.FeatureInitResult");
    if (rays_asked()) {
        const std::optional<int32_t> there = map.get_i32("SuperSamplingDenoising.Available");
        const std::optional<int32_t> driver = map.get_i32("SuperSamplingDenoising.NeedsUpdatedDriver");
        RAYS_THERE.store(there == std::optional<int32_t>(1), std::memory_order_relaxed);
        if (there == std::optional<int32_t>(1))
            vicious::gpu::logf(Level::Info, TARGET, "Ray Reconstruction: to be had");
        else
            vicious::gpu::logf(Level::Warn, TARGET, "Ray Reconstruction: not to be had, DLSS goes on without it "
                               "(available {}, newer driver wanted {}, result {})", debug_option(there),
                               debug_option(driver), debug_option(map.get_i32("SuperSamplingDenoising.FeatureInitResult")));
    }
    // A map from `get_capability`, which the caller destroys.
    destroy(caps);
    if (old_driver && *old_driver != 0) {
        out = "DLSS needs a newer driver";
        return false;
    }
    if (available != std::optional<int32_t>(1)) {
        out = std::format(
            "DLSS is not available (SuperSampling.Available {}, FeatureInitResult {}; model folder {})",
            debug_option(available), debug_option(init_result), model ? *model : "none: VICIOUS_DLSS_PATH unset");
        return false;
    }
    const uint32_t p = preset();
    const Ngx* made = new Ngx{allocate, destroy, create, evaluate, release, *layout, p};
    const Ngx* none = nullptr;
    if (!NGX.compare_exchange_strong(none, made, std::memory_order_acq_rel)) delete made;
    out = std::format("NGX core {}, model folder {}, preset {}, parameter maps with {}", core,
                      model ? *model : "none (the program's own)", preset_name(p), layout->name);
    return true;
}

// ---- contexts and features

// Since the start: features made and released, the detour's answers that
// were not the title's.
std::atomic<uint64_t> CREATED{0};
std::atomic<uint64_t> RELEASED{0};
std::atomic<uint64_t> FORCED{0};
// Since the last report: evaluations, failed evaluations or creations,
// resets asked, dispatches with nothing recorded (no host list or resource),
// dispatches without an exposure texture, queries by type (phase count,
// jitter, memory, other), and evaluations whose history this layer started
// anew (a missed dispatch before, or 1 s since the last good one).
std::atomic<uint64_t> EVALUATED{0};
std::atomic<uint64_t> FAILED{0};
std::atomic<uint64_t> RESETS{0};
std::atomic<uint64_t> SKIPPED{0};
std::atomic<uint64_t> NO_EXPOSURE{0};
// Dispatches with a scalar input that was not a finite number (made one).
std::atomic<uint64_t> NOT_FINITE{0};
std::atomic<uint64_t> QUERIES[4] = {};
std::atomic<uint64_t> FRESH{0};
#ifdef VICIOUS_DIAGNOSTICS
// The last dispatch's render and output size.
std::atomic<uint32_t> SIZES[4] = {};
// The jitter passed since the last report: x and y, least and most.
std::mutex JITTER_LOCK;
std::optional<std::array<float, 4>> JITTER;
// Diagnostics: the pre-exposure passed since the last report, least and
// most, and how many were not finite.
struct PreExposure {
    float least;
    float most;
    uint64_t bad;
};
std::mutex PRE_EXPOSURE_LOCK;
std::optional<PreExposure> PRE_EXPOSURE;
#endif

// A DLSS feature and the parameter map it is evaluated with. Released when
// the last share goes: the context's, and each host list's that evaluated
// it, let go once it has run.
struct Feature {
    void* handle;
    Params* params;
    // Render and output size it was made for.
    std::array<uint32_t, 2> render;
    std::array<uint32_t, 2> output;
    // Made to find the exposure itself (the context's flag, or a dispatch
    // without an exposure texture).
    bool auto_exposure;
    // Made in the mode that stretches nothing.
    bool one_to_one;

    Feature(void* h, Params* p, std::array<uint32_t, 2> r, std::array<uint32_t, 2> o, bool a, bool one)
        : handle(h), params(p), render(r), output(o), auto_exposure(a), one_to_one(one) {}
    Feature(const Feature&) = delete;
    Feature& operator=(const Feature&) = delete;
    ~Feature() {
        const Ngx* n = ngx();
        if (!n) return;
        // On a lost card its driver half is gone: asked to clean up it can fail
        // a second time and hide the first.
        auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
        if (device && FAILED(device->GetDeviceRemovedReason())) return;
        std::lock_guard held(LOCK);
        // A handle and a map from the core, used by nothing that is still to
        // run (every list that evaluated it held a share).
        const uint32_t result = n->release(handle);
        if (!succeeded(result))
            vicious::gpu::logf(Level::Warn, TARGET, "DLSS: a feature could not be released result={:#x}", result);
        n->destroy(params);
        RELEASED.fetch_add(1, std::memory_order_relaxed);
    }
};

// What a feature that could not be made was asked for: render and output
// size, auto exposure.
struct FeatureAsked {
    std::array<uint32_t, 2> render;
    std::array<uint32_t, 2> output;
    bool auto_exposure;
    bool operator==(const FeatureAsked&) const = default;
};

// A context the title made.
struct Context {
    uint32_t flags = 0;
    std::array<uint32_t, 2> max_render{};
    std::array<uint32_t, 2> max_upscale{};
    std::mutex feature_lock;
    std::shared_ptr<Feature> feature;
    // What the last feature that could not be made was asked for: not tried
    // again as long as the title asks the same.
    std::mutex refused_lock;
    std::optional<FeatureAsked> refused;
    // Ray Reconstruction's beside it, and which of the two (0 DLSS, 1 this)
    // made the last picture (2: none yet). The one not in use holds a part of
    // the card's memory and goes after a while, unless it was wanted again
    // soon after: then both stay. Under `feature_lock`; times in steady ns.
    std::shared_ptr<Feature> rays;
    uint32_t last_kind = 2;
    std::array<uint64_t, 2> used{}, let_go{};
    bool both_stay = false;
    // DLSS's history: whether a dispatch since the last good evaluation did
    // not reach one, and when that was (steady ns; 0: none yet).
    std::atomic<bool> missed{false};
    std::atomic<uint64_t> last_good{0};
};

// How long the feature not in use stays: DLSS beside Ray Reconstruction, and the
// other way round; wanted again within SOON of going, both stay.
constexpr std::array<uint64_t, 2> IDLE_NS = {3'000'000'000, 60'000'000'000};
constexpr uint64_t SOON_NS = 15'000'000'000;

// How old the last good evaluation may be before the history starts anew.
constexpr uint64_t HISTORY_STALE_NS = 1'000'000'000;

uint64_t steady_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: what a dispatch asks, as far as it stays the same from frame
// to frame: the five resources (colour, depth, motion vectors, exposure,
// output), the render and output sizes, a reset, and whether the
// pre-exposure and the frame's time are finite and above 0.
struct Asked {
    std::array<uintptr_t, 5> resources;
    std::array<uint32_t, 4> sizes;
    bool reset;
    std::array<bool, 2> sound;
    bool operator==(const Asked&) const = default;
};

// Diagnostics: a line at each dispatch that asks something other than the one
// before it (Asked), the first 200: the log then has the frame at which the
// title changed a resource, asked a reset or passed a value no evaluation
// can use (a picture that goes black and stays so after a change of scene is
// one of these, or is not the upscaler's).
void asked(const Asked& now, float pre_exposure, float frame_ms) {
    static std::mutex last_lock;
    static std::optional<Asked> last;
    static std::atomic<uint64_t> said{0};
    {
        std::lock_guard one(PRE_EXPOSURE_LOCK);
        if (!PRE_EXPOSURE) PRE_EXPOSURE = PreExposure{FLT_MAX, -FLT_MAX, 0};
        if (std::isfinite(pre_exposure)) {
            PRE_EXPOSURE->least = std::fmin(PRE_EXPOSURE->least, pre_exposure);
            PRE_EXPOSURE->most = std::fmax(PRE_EXPOSURE->most, pre_exposure);
        } else {
            PRE_EXPOSURE->bad += 1;
        }
    }
    bool first;
    {
        std::lock_guard one(last_lock);
        if (last == now) return;
        first = !last.has_value();
        last = now;
    }
    if (first || said.fetch_add(1, std::memory_order_relaxed) >= 200) return;
    const uint64_t frame = std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed);
    vicious::gpu::logf(Level::Debug, TARGET,
                       "upscaler: a dispatch asks other than the one before it frame={} colour={:#x} depth={:#x} "
                       "motion_vectors={:#x} exposure={:#x} output={:#x} render={}x{} upscale={}x{} reset={} "
                       "pre_exposure={} frame_ms={}",
                       frame, now.resources[0], now.resources[1], now.resources[2], now.resources[3], now.resources[4],
                       now.sizes[0], now.sizes[1], now.sizes[2], now.sizes[3], now.reset, float_field(pre_exposure),
                       float_field(frame_ms));
}
#endif

template <typename T>
T rd(const uint8_t* desc, size_t offset) {
    // A field of the description the title passed, by the layout of
    // ffx_upscale.h.
    T v;
    std::memcpy(&v, desc + offset, sizeof(T));
    return v;
}

// The description's type, first.
uint64_t header_type(const uint8_t* desc) { return rd<uint64_t>(desc, 0); }

// FidelityFX API constants (ffx_api.h, ffx_upscale.h).
constexpr uint32_t FFX_OK = 0;
constexpr uint32_t FFX_ERROR = 1;
constexpr uint32_t FFX_UNKNOWN_DESCTYPE = 2;
constexpr uint32_t FFX_PARAMETER = 6;
constexpr uint64_t CREATE_UPSCALE = 0x0001'0000;
constexpr uint64_t DISPATCH_UPSCALE = 0x0001'0001;
constexpr uint64_t QUERY_PHASE_COUNT = 0x0001'0004;
constexpr uint64_t QUERY_JITTER_OFFSET = 0x0001'0005;
constexpr uint64_t QUERY_GPU_MEMORY = 0x0001'0008;
// FFX_UPSCALE_ENABLE_* create flags.
constexpr uint32_t FFX_HDR = 1 << 0;
constexpr uint32_t FFX_DISPLAY_RESOLUTION_MV = 1 << 1;
constexpr uint32_t FFX_MV_JITTERED = 1 << 2;
constexpr uint32_t FFX_DEPTH_INVERTED = 1 << 3;
constexpr uint32_t FFX_AUTO_EXPOSURE = 1 << 5;

void once_unknown(const char* call, uint64_t kind) {
    static std::atomic<bool> said{false};
    if (!said.exchange(true, std::memory_order_relaxed))
        vicious::gpu::logf(Level::Warn, TARGET,
                           "DLSS: a FidelityFX description of a kind not answered (said once) call={} kind={:#x}",
                           vicious::gpu::host::debug_str(call), kind);
}

void once_failed(const char* what, uint32_t result) {
    FAILED.fetch_add(1, std::memory_order_relaxed);
    static std::atomic<bool> said{false};
    if (!said.exchange(true, std::memory_order_relaxed))
        vicious::gpu::logf(Level::Error, TARGET,
                           "DLSS: a call failed; the title's upscaled picture is not written (said once; counted) "
                           "what={} result={:#x}",
                           vicious::gpu::host::debug_str(what), result);
}

// FSR's Halton number (ffx_fsr3upscaler.cpp halton).
float halton(int32_t index, int32_t base) {
    float f = 1.0f, result = 0.0f;
    int32_t current = index;
    while (current > 0) {
        f /= float(base);
        result += f * float(current % base);
        current = sat_i32(std::floor(float(current) / float(base)));
    }
    return result;
}

// The perf-quality value for a render size and an output size, by the side
// that is stretched most. A size on the title's grid (GRID) lies a little to
// either side of its mode's ratio. The one-to-one mode stretches nothing: only
// where both sides are equal, else its last lines stay unwritten.
constexpr int32_t ONE_TO_ONE = 5;  // DLAA
int32_t perf_quality(const std::array<uint32_t, 2>& render, const std::array<uint32_t, 2>& output) {
    if (render == output) return ONE_TO_ONE;
    const float ratio = std::min(float(render[0]) / float(std::max<uint32_t>(output[0], 1)),
                                 float(render[1]) / float(std::max<uint32_t>(output[1], 1)));
    if (ratio >= 0.65f) return 2;  // MaxQuality (0.667)
    if (ratio >= 0.57f) return 1;  // Balanced (0.58)
    if (ratio >= 0.49f) return 0;  // MaxPerf (0.5)
    return 3;                      // UltraPerformance (0.333)
}

// The system's figures of the card's memory, under `when`.
void video_memory(std::string_view when) {
    if (vicious_gpu_host_device())
        vicious_gpu_log_video_memory_at(reinterpret_cast<const uint8_t*>(when.data()), when.size());
}

// DLSS's own textures and buffers (its history and the network's weights),
// made for it here instead of by it: at the rank of our picture targets, since
// one evaluation reads all of them, and in the memory account. A network whose
// weights lie in the PC's memory takes many times as long.
std::atomic<uint64_t> OWN_MADE{0}, OWN_BYTES{0};

void own_made(D3D12_RESOURCE_DESC* desc, int state, D3D12_HEAP_PROPERTIES* heap, ID3D12Resource** out) {
    if (!out) return;
    *out = nullptr;
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    if (!device || !desc || !heap) return;
    ID3D12Resource* made = nullptr;
    const uint64_t bytes = device->GetResourceAllocationInfo(0, 1, desc).SizeInBytes;
    const HRESULT hr = vicious_gpu_card_asked(bytes, [&] {
        return device->CreateCommittedResource(heap, D3D12_HEAP_FLAG_NONE, desc, D3D12_RESOURCE_STATES(state), nullptr,
                                               IID_PPV_ARGS(&made));
    });
    if (FAILED(hr) || !made) {
        once_failed("making memory of DLSS's own", uint32_t(hr));
        return;
    }
    constexpr size_t POOL_PICTURES = 8;
    vicious_gpu_hostmem_committed(POOL_PICTURES, heap, made);
    if (heap->Type == D3D12_HEAP_TYPE_DEFAULT) vicious_gpu_card_rank(made, VICIOUS_GPU_CARD_DRAWN);
    OWN_MADE.fetch_add(1, std::memory_order_relaxed);
    OWN_BYTES.fetch_add(bytes, std::memory_order_relaxed);
    *out = made;
}

void own_let_go(IUnknown* made) {
    if (made) made->Release();
}

// Makes a feature on `list` for a render size up to `render` and an output
// of `output`, its mode named from `now`, the size in use (null: not made).
// Under LOCK.
std::shared_ptr<Feature> make_feature(const Ngx& n, const Context& ctx, void* list, std::array<uint32_t, 2> render,
                                      std::array<uint32_t, 2> now, std::array<uint32_t, 2> output,
                                      bool auto_exposure, bool rays = false) {
    VICIOUS_GPU_ZONE("upscaler: make the feature");
    Params* params = nullptr;
    // The export; it writes the map's pointer.
    uint32_t result = n.allocate(&params);
    if (!succeeded(result) || !params) {
        once_failed("allocating a parameter map", result);
        return nullptr;
    }
    const Map map{params, n.layout};
    const int32_t quality = perf_quality(now, output);
    int32_t flags = 0;
    if (ctx.flags & FFX_HDR) flags |= DLSS_IS_HDR;
    if (!(ctx.flags & FFX_DISPLAY_RESOLUTION_MV)) flags |= DLSS_MV_LOW_RES;
    if (ctx.flags & FFX_MV_JITTERED) flags |= DLSS_MV_JITTERED;
    if (ctx.flags & FFX_DEPTH_INVERTED) flags |= DLSS_DEPTH_INVERTED;
    if (auto_exposure && !rays) flags |= DLSS_AUTO_EXPOSURE;
    map.set_u32("CreationNodeMask", 1);
    map.set_u32("VisibilityNodeMask", 1);
    map.set_u32("Width", render[0]);
    map.set_u32("Height", render[1]);
    map.set_u32("OutWidth", output[0]);
    map.set_u32("OutHeight", output[1]);
    map.set_i32("PerfQualityValue", quality);
    map.set_i32("DLSS.Feature.Create.Flags", flags);
    map.set_i32("DLSS.Enable.Output.Subrects", 0);
    map.set_i32("FreeMemOnReleaseFeature", 1);
    // (The standard model once one the driver does not take was refused.)
    static uint32_t standard = 0;
    uint32_t preset = standard != 0 ? standard : n.preset;
    const auto name_model = [&] {
        for (const char* hint : {"DLSS.Hint.Render.Preset.DLAA", "DLSS.Hint.Render.Preset.Quality",
                                 "DLSS.Hint.Render.Preset.Balanced", "DLSS.Hint.Render.Preset.Performance",
                                 "DLSS.Hint.Render.Preset.UltraPerformance", "DLSS.Hint.Render.Preset.UltraQuality"})
            map.set_u32(hint, preset);
    };
    // (Refused once: the library's own from there on.)
    static bool ray_model_refused = false;
    uint32_t rays_by = rays && !ray_model_refused ? ray_model() : 0;
    const auto name_ray_model = [&] {
        for (const char* hint : {"RayReconstruction.Hint.Render.Preset.DLAA", "RayReconstruction.Hint.Render.Preset.Quality",
                                 "RayReconstruction.Hint.Render.Preset.Balanced", "RayReconstruction.Hint.Render.Preset.Performance",
                                 "RayReconstruction.Hint.Render.Preset.UltraPerformance", "RayReconstruction.Hint.Render.Preset.UltraQuality"})
            map.set_u32(hint, rays_by);
    };
    if (rays) {
        if (rays_by != 0) name_ray_model();
        // One model for all of it, roughness beside the way surfaces face, depth as the card has it.
        map.set_i32("DLSS.Denoise.Mode", 1);
        map.set_u32("DLSS.Roughness.Mode", 1);
        map.set_u32("DLSS.Use.HW.Depth", 1);
    } else {
        name_model();
    }
    const int32_t kind = rays ? NGX_FEATURE_RAY_RECONSTRUCTION : NGX_FEATURE_SUPER_SAMPLING;
    map.set_pointer("ResourceAllocCallback", reinterpret_cast<void*>(&own_made));
    map.set_pointer("ResourceReleaseCallback", reinterpret_cast<void*>(&own_let_go));
    void* handle = nullptr;
    video_memory("right before the DLSS feature is made");
    // An open host list, a map of the core's and its out pointer.
    result = n.create(list, kind, params, &handle);
    if ((!succeeded(result) || !handle) && preset != PRESET_K && !rays) {
        vicious::gpu::logf(Level::Warn, TARGET, "DLSS: the model {} is refused ({:#x}); the standard one, {}, is taken",
                           preset_name(preset), result, preset_name(PRESET_K));
        preset = PRESET_K;
        name_model();
        handle = nullptr;
        result = n.create(list, NGX_FEATURE_SUPER_SAMPLING, params, &handle);
        if (succeeded(result) && handle) standard = PRESET_K;
    }
    if ((!succeeded(result) || !handle) && rays_by != 0) {
        vicious::gpu::logf(Level::Warn, TARGET, "Ray Reconstruction: the model {} is refused ({:#x}); the library's own is taken",
                           preset_name(rays_by), result);
        ray_model_refused = true;
        rays_by = 0;
        name_ray_model();
        handle = nullptr;
        result = n.create(list, NGX_FEATURE_RAY_RECONSTRUCTION, params, &handle);
    }
    video_memory("right after the DLSS feature is made");
    vicious::gpu::logf(Level::Info, TARGET, "DLSS: {} pieces of its own memory made so far, {} MB, ranked with our targets",
                       OWN_MADE.load(std::memory_order_relaxed), OWN_BYTES.load(std::memory_order_relaxed) >> 20);
    if (!succeeded(result) || !handle) {
        // A map from `allocate`.
        n.destroy(params);
        once_failed("creating the feature", result);
        return nullptr;
    }
    CREATED.fetch_add(1, std::memory_order_relaxed);
    vicious::gpu::logf(Level::Info, TARGET,
                       "{}: feature made render={}x{} output={}x{} perf_quality={} preset={} flags={:#x}",
                       rays ? "Ray Reconstruction" : "DLSS", render[0], render[1], output[0], output[1], quality,
                       vicious::gpu::host::debug_str(!rays ? preset_name(preset) : rays_by != 0 ? preset_name(rays_by) : std::string("the library's own")), flags);
    return std::make_shared<Feature>(handle, params, render, output, auto_exposure, quality == ONE_TO_ONE);
}

// A list the dispatch records into: the host list (a C++ host list of the
// bridge's, borrowed) and its parts.
struct On {
    const void* host;
    vicious_gpu_host_list parts;
};

// A title resource's host copy, made readable as a draw's shader view is
// (draw.cpp readable): the title hands its upscaler inputs in a layout
// shaders read them in. Null: none.
void* input(const On& on, const void* resource) {
    constexpr uint32_t NON_PIXEL_SHADER_RESOURCE = 0x40;
    if (!resource) return nullptr;
    const void* source = vicious_gpu_resource_alias_of(resource);
    const bool aliased = source && vicious_gpu_texture_alias(on.host, on.parts.list, resource, source) != 0;
#ifdef VICIOUS_DIAGNOSTICS
    if (!aliased) {
        void* const* slot = vicious_gpu_resource_host_resource(resource);
        if (slot && *slot && vicious_gpu_texture_title_written(*slot) != 0) vicious_gpu_texture_used(resource);
    }
#else
    (void)aliased;
#endif
    vicious_gpu_list_uses(&on.parts, resource, NON_PIXEL_SHADER_RESOURCE);
    void* const* slot = vicious_gpu_resource_host_resource(resource);
    return slot ? *slot : nullptr;
}

// The output's host copy: the title hands its upscaler an output in the
// unordered access layout.
void* output(const On& on, const void* resource) {
    constexpr uint32_t UNORDERED_ACCESS = 0x8;
    if (!resource) return nullptr;
    vicious_gpu_list_uses(&on.parts, resource, UNORDERED_ACCESS);
    void* const* slot = vicious_gpu_resource_host_resource(resource);
    return slot ? *slot : nullptr;
}

// The pictures DLSS reads, made ready (dlssinputs.cpp): the colour and the
// motion vectors clean, and the mask (`given` with all but the masks). A mask
// still in the layout its maker wrote it in is taken to the shaders' and back
// around our read.
dlssinputs::Pictures pictures_for(const On& on, const void* const (&masks)[2], const uint32_t (&states)[2],
                                  dlssinputs::Given given) {
    constexpr uint32_t STATE_COMMON = 1, STATE_UNORDERED = 2, STATE_READ = 4 | 8;
    constexpr uint32_t LAYOUT_UNORDERED_ACCESS = 3, ACCESS_SHADER_RESOURCE = 0x80;
    constexpr uint32_t FIRST[6] = {0, 1, 0, 1, 0, 1};
    {
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            vicious::gpu::logf(Level::Info, TARGET,
                               "DLSS: the title's masks (said once) reactive={} state={:#x} transparent={} state={:#x}",
                               masks[0] != nullptr, states[0], masks[1] != nullptr, states[1]);
    }
    D3D12_TEXTURE_BARRIER around[2][2]{};
    bool moved[2] = {};
    for (size_t i = 0; i < 2 && dlssinputs::mask_on(); i++) {
        if (!masks[i] || (i == 1 && masks[1] == masks[0])) continue;
        const bool readable = (states[i] & (STATE_COMMON | STATE_READ)) != 0;
        if (!readable && states[i] != STATE_UNORDERED) continue;
        const bool copied = vicious_gpu_resource_alias_of(masks[i]) != nullptr;
        given.masks[i] = input(on, masks[i]);
        if (!given.masks[i] || readable || copied) continue;
        vicious_gpu_barriers_around(given.masks[i], FIRST, LAYOUT_UNORDERED_ACCESS, ACCESS_SHADER_RESOURCE, around[i]);
        moved[i] = true;
        vicious_gpu_barriers_record_textures(on.parts.list, &around[i][0], 1);
    }
    const dlssinputs::Pictures made = dlssinputs::ready(on.host, given);
    for (size_t i = 0; i < 2; i++)
        if (moved[i]) vicious_gpu_barriers_record_textures(on.parts.list, &around[i][1], 1);
    return made;
}

// VICIOUS_CARD_TIMES=all: the work recorded from here is the layer's own, of
// the kind `name` (the name's address is the key).
void own_all(const On& on, std::string_view name) {
    if (vicious_gpu_cardzones_all_kinds() == 0 || vicious_gpu_cardzones_on() == 0) return;
    void* zones = vicious_gpu_hostlist_zones(on.host);
    const uint64_t key = vicious_gpu_cardzones_mark_key(zones, uint64_t(reinterpret_cast<uintptr_t>(name.data())));
    if (key != 0) vicious_gpu_cardzones_marked(on.parts.list, zones, key, name.data(), name.size(), 1);
}

// What a dispatch hands its recording (inside the title list's draw state).
struct Dispatch {
    Context* ctx;
    const Ngx* n;
    const uint8_t* desc;
    const void* title_list;
    const void* color;
    const void* depth;
    const void* vectors;
    const void* exposure;
    const void* out;
    // The title's reactive mask and its mask of transparent things, with the
    // state it says each is in.
    const void* masks[2];
    uint32_t mask_states[2];
    std::array<float, 2> jitter;
    std::array<float, 2> scale;
    std::array<uint32_t, 2> render;
    std::array<uint32_t, 2> upscale;
    // (Whole hide, edge scraps too.)
    std::array<uint32_t, 2> title_render{};
    float frame_ms;
    float pre_exposure;
    bool reset;
    bool ran = false;
    uint32_t code = FFX_ERROR;
};

void drop_feature(void* held) { delete static_cast<std::shared_ptr<Feature>*>(held); }

// The rendered picture stretched over the output, where DLSS refused: a plain
// picture that moves, not the last one kept. Whether it was recorded.
bool plain_picture(const On& on, const Dispatch& d, void* color, void* out) {
    const uint32_t render[2] = {d.render[0], d.render[1]}, size[2] = {d.upscale[0], d.upscale[1]};
    const bool done = dlssinputs::stretched(on.host, color, render, out, size);
    static std::atomic<bool> said{false};
    if (!said.exchange(true, std::memory_order_relaxed))
        vicious::gpu::logf(Level::Warn, TARGET, "DLSS refused: the picture is {} (said once)",
                           done ? "stretched plainly for as long as it does" : "left as it was, it could not be stretched");
    return done;
}

// Told whether each frame's upscaling was refused: after REFUSED_LONG of them in a row the player reads
// on the screen what to do, once a run.
constexpr uint32_t REFUSED_LONG = 60;
void refused_said(bool refused_now) {
    static std::atomic<uint32_t> run{0};
    if (!refused_now) {
        run.store(0, std::memory_order_relaxed);
        return;
    }
    if (run.fetch_add(1, std::memory_order_relaxed) + 1 != REFUSED_LONG) return;
    static std::atomic<bool> said{false};
    if (said.exchange(true, std::memory_order_relaxed)) return;
    vicious::gpu::logf(Level::Warn, TARGET, "DLSS: refused for {} frames in a row; a note on the screen says so", REFUSED_LONG);
    vicious_gpu_note_warning("DLSS is refused by the graphics driver",
                             "The picture is only stretched now. Take back any DLSS override for this game in the NVIDIA "
                             "app, or pick the game's own upscaler in the launcher.");
}

// The guides of a picture, let go once the list that reads them has run.
struct Guides {
    vicious_gpu_ray_guides told{};
    Guides() = default;
    Guides(const Guides&) = delete;
    Guides& operator=(const Guides&) = delete;
    ~Guides() {
        for (void* g : told.guides)
            if (g) static_cast<IUnknown*>(g)->Release();
    }
};
void drop_guides(void* held) { delete static_cast<Guides*>(held); }

// The guides for this picture where Ray Reconstruction is to make it; null:
// the ordinary model makes it.
std::unique_ptr<Guides> guides_for(const Context& ctx, const Dispatch& d) {
    if (!rays_on() || (ctx.flags & FFX_HDR) == 0 || (ctx.flags & FFX_DISPLAY_RESOLUTION_MV) != 0) return nullptr;
    auto g = std::make_unique<Guides>();
    if (vicious_gpu_ray_guides_get(d.title_render.data(), d.jitter.data(), &g->told) != 0 && g->told.age <= 2) return g;
    static std::atomic<uint32_t> without{0};
    if (without.fetch_add(1, std::memory_order_relaxed) == 600)
        vicious::gpu::logf(Level::Warn, TARGET,
                           "Ray Reconstruction: 600 pictures had no guides of their size, the ordinary model made them (said once) "
                           "size={}x{}",
                           d.title_render[0], d.title_render[1]);
    return nullptr;
}

// The evaluation recorded into the host list `host` with the title list's
// draw state `state` locked.
void record(Dispatch& d, const void* host, void* state) {
    d.ran = true;
    On on{host, {}};
    vicious_gpu_hostlist_parts(host, &on.parts);
    Context& ctx = *d.ctx;
    void* const found[4] = {input(on, d.color), input(on, d.depth), input(on, d.vectors), output(on, d.out)};
    if (!found[0] || !found[1] || !found[2] || !found[3]) {
        SKIPPED.fetch_add(1, std::memory_order_relaxed);
        ctx.missed.store(true, std::memory_order_relaxed);
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            vicious::gpu::logf(Level::Warn, TARGET,
                               "DLSS: a dispatch recorded nothing; a resource the title named has no host copy (false), "
                               "and the output keeps what it had (said once; counted) colour={} depth={} "
                               "motion_vectors={} output={}",
                               found[0] != nullptr, found[1] != nullptr, found[2] != nullptr, found[3] != nullptr);
        return;
    }
    void* color = found[0];
    void* depth = found[1];
    void* vectors = found[2];
    void* out = found[3];
    void* exposure = input(on, d.exposure);
    if (!exposure) NO_EXPOSURE.fetch_add(1, std::memory_order_relaxed);
    void* raw = on.parts.list;
    const std::array<uint32_t, 2> wanted_render = {std::max(ctx.max_render[0], d.render[0]),
                                                   std::max(ctx.max_render[1], d.render[1])};
    // The feature for these sizes, made on this list if it is not yet. NGX's
    // creation records into the list (make_feature), failed or not: the
    // list's state is NGX's from then on.
    bool made_here = false, kind_new = false;
    std::unique_ptr<Guides> guides = guides_for(ctx, d);
    std::shared_ptr<Feature> feature, old, idle;
    const uint64_t asked_at = steady_ns();
    const auto take = [&](bool rays) {
        std::lock_guard slot(ctx.feature_lock);
        std::shared_ptr<Feature>& held_one = rays ? ctx.rays : ctx.feature;
        // With no exposure texture the feature finds the exposure.
        const bool auto_exposure = !rays && ((ctx.flags & FFX_AUTO_EXPOSURE) != 0 || !exposure);
        const Feature* f = held_one.get();
        const bool fits = f && f->output == d.upscale && d.render[0] <= f->render[0] &&
                          d.render[1] <= f->render[1] && (f->auto_exposure || !auto_exposure) &&
                          f->one_to_one == (d.render == d.upscale);
        const FeatureAsked asked{wanted_render, d.upscale, auto_exposure};
        std::lock_guard refused(ctx.refused_lock);
        if (fits) {
            feature = held_one;
        } else if (!rays && ctx.refused == asked) {
            old = std::move(held_one);
            held_one.reset();
        } else {
            made_here = true;
            if (ctx.let_go[rays] != 0 && asked_at - ctx.let_go[rays] < SOON_NS) ctx.both_stay = true;
            std::shared_ptr<Feature> made;
            {
                std::lock_guard held(LOCK);
                made = make_feature(*d.n, ctx, raw, wanted_render, d.render, d.upscale, auto_exposure, rays);
            }
            if (rays) {
                if (!made) {
                    RAYS_GIVEN_UP.store(true, std::memory_order_relaxed);
                    vicious::gpu::logf(Level::Warn, TARGET, "Ray Reconstruction: refused, DLSS makes the pictures of this run");
                }
            } else if (made) {
                ctx.refused.reset();
            } else {
                ctx.refused = asked;
            }
            feature = made;
            old = std::exchange(held_one, made);
        }
        if (!feature) return;
        ctx.used[rays] = asked_at;
        kind_new = ctx.last_kind != (rays ? 1u : 0u);
        ctx.last_kind = rays ? 1 : 0;
        std::shared_ptr<Feature>& other = rays ? ctx.feature : ctx.rays;
        if (other && !ctx.both_stay) {
            // (Made ahead and never used yet: counted from now.)
            if (ctx.used[!rays] == 0) ctx.used[!rays] = asked_at;
            if (asked_at - ctx.used[!rays] > IDLE_NS[!rays]) {
                idle = std::exchange(other, nullptr);
                ctx.let_go[!rays] = asked_at;
            }
        }
    };
    if (guides) {
        take(true);
        if (!feature) guides.reset();
    }
    if (!guides) take(false);
    // The context's share of a feature replaced or no longer in use goes outside the lock.
    old.reset();
    if (idle) vicious::gpu::logf(Level::Info, TARGET, "DLSS: the feature not in use is let go ({})", guides ? "DLSS" : "Ray Reconstruction");
    idle.reset();
    refused_said(!feature);
    if (!feature) {
        ctx.missed.store(true, std::memory_order_relaxed);
        // A failed creation may have set heaps, a root signature or a
        // pipeline of NGX's: the title's next draw sets its own.
        if (plain_picture(on, d, color, out) || made_here) vicious_gpu_draw_after_foreign(state, &on.parts);
        return;
    }
    own_all(on, "layer: upscaler evaluate (DLSS)");  // VICIOUS_CARD_TIMES=all
    // DLSS's history starts anew after a dispatch that did not reach an
    // evaluation, or 1 s and more since the last good one.
    const uint64_t now = steady_ns();
    const uint64_t last_good = ctx.last_good.load(std::memory_order_relaxed);
    const bool fresh = !d.reset &&
                       (kind_new || ctx.missed.load(std::memory_order_relaxed) ||
                        (last_good != 0 && now - last_good > HISTORY_STALE_NS));
    if (fresh) {
        FRESH.fetch_add(1, std::memory_order_relaxed);
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            vicious::gpu::logf(Level::Info, TARGET,
                               "DLSS: history started anew: the last dispatch did not reach DLSS or its last good "
                               "evaluation is over 1 s old (said once; counted) ms_since={}",
                               last_good == 0 ? std::string("none") : float_fixed(double(now - last_good) / 1e6, 1));
    }
    const std::array<float, 2> scale = {d.scale[0] == 0.0f ? 1.0f : d.scale[0], d.scale[1] == 0.0f ? 1.0f : d.scale[1]};
    const dlssinputs::Pictures read =
        pictures_for(on, d.masks, d.mask_states,
                     {color, vectors, (ctx.flags & FFX_DEPTH_INVERTED) != 0 ? depth : nullptr, {}, {scale[0], scale[1]},
                      d.reset || fresh, guides != nullptr});
    color = read.colour;
    vectors = read.vectors;
    // With sharpening on DLSS writes the texture the sharpening reads; neural
    // rendering works on the output itself.
    const int32_t linear = (ctx.flags & FFX_HDR) != 0 ? 1 : 0;
    void* const unsharpened =
        neural_folder().empty() ? vicious_gpu_sharpen_take(host, out, d.upscale.data(), linear) : nullptr;
    const Map map{feature->params, d.n->layout};
    uint32_t result;
    {
        std::lock_guard held(LOCK);
        map.set_resource("Color", color);
        map.set_resource("Output", unsharpened ? unsharpened : out);
        map.set_resource("Depth", depth);
        map.set_resource("MotionVectors", vectors);
        map.set_resource("ExposureTexture", exposure);
        map.set_resource("DLSS.Input.Bias.Current.Color.Mask", read.mask);
        map.set_f32("Jitter.Offset.X", d.jitter[0]);
        map.set_f32("Jitter.Offset.Y", d.jitter[1]);
        map.set_f32("MV.Scale.X", scale[0]);
        map.set_f32("MV.Scale.Y", scale[1]);
        map.set_i32("Reset", d.reset || fresh ? 1 : 0);
        map.set_f32("Sharpness", 0.0f);
        map.set_u32("DLSS.Render.Subrect.Dimensions.Width", d.render[0]);
        map.set_u32("DLSS.Render.Subrect.Dimensions.Height", d.render[1]);
        map.set_f32("DLSS.Pre.Exposure", d.pre_exposure == 0.0f ? 1.0f : d.pre_exposure);
        map.set_f32("DLSS.Exposure.Scale", 1.0f);
        map.set_f32("FrameTimeDeltaInMsec", d.frame_ms);
        if (guides) {
            static constexpr const char* NAMES[4] = {"DLSS.Input.DiffuseAlbedo", "DLSS.Input.SpecularAlbedo",
                                                     "GBuffer.Normals", "DLSSD.SpecularHitDistance"};
            for (size_t i = 0; i < 4; ++i) map.set_resource(NAMES[i], guides->told.guides[i]);
            // (The roughness is the normals' fourth channel.)
            map.set_resource("GBuffer.Roughness", nullptr);
            map.set_resource("GBuffer.SpecularMvec", nullptr);
            map.set_pointer("WorldToViewMatrix", guides->told.world_to_view);
            map.set_pointer("ViewToClipMatrix", guides->told.view_to_picture);
        }
        // VICIOUS_FRAME_TIMING: the card's timestamps right before and after
        // the call, on the caller's list.
        auto* timed = static_cast<ID3D12GraphicsCommandList*>(raw);
        const std::optional<uint32_t> stamped = host::frametiming::upscale_begin(timed);
        // An open host list, a live feature and its map.
        result = d.n->evaluate(raw, feature->handle, map.params, nullptr);
        if (stamped) host::frametiming::upscale_end(timed, *stamped);
    }
    // NGX left the list in a state of its own.
    vicious_gpu_draw_after_foreign(state, &on.parts);
    if (guides) {
        if (succeeded(result)) {
            RAYS_MADE_AT.store(now, std::memory_order_relaxed);
            static std::atomic<bool> said{false};
            if (!said.exchange(true, std::memory_order_relaxed))
                vicious::gpu::logf(Level::Info, TARGET, "Ray Reconstruction: makes the pictures now render={}x{} camera of this picture={}",
                                   d.render[0], d.render[1], guides->told.exact != 0);
            // (Whether its cameras are those of its pictures: once, over the first thousand.)
            static std::atomic<uint32_t> made{0}, exact{0};
            exact.fetch_add(guides->told.exact != 0 ? 1 : 0, std::memory_order_relaxed);
            if (made.fetch_add(1, std::memory_order_relaxed) + 1 == 1000)
                vicious::gpu::logf(Level::Info, TARGET, "Ray Reconstruction: 1000 pictures made, {} with the camera of that picture",
                                   exact.load(std::memory_order_relaxed));
        } else if (!RAYS_GIVEN_UP.exchange(true, std::memory_order_relaxed)) {
            vicious::gpu::logf(Level::Warn, TARGET, "Ray Reconstruction: a picture was refused ({:#x}), DLSS makes the rest of this run", result);
        }
        vicious_gpu_hostlist_hold_with(host, &drop_guides, guides.release());
    }
    // The list's run needs the feature: released only after it.
    vicious_gpu_hostlist_hold_with(host, &drop_feature, new std::shared_ptr<Feature>(feature));
    if (succeeded(result)) {
        EVALUATED.fetch_add(1, std::memory_order_relaxed);
        RESETS.fetch_add(d.reset ? 1 : 0, std::memory_order_relaxed);
        ctx.missed.store(false, std::memory_order_relaxed);
        ctx.last_good.store(now, std::memory_order_relaxed);
        d.code = FFX_OK;
        // DLSS 5 over DLSS's picture, only with the player's own file.
        const NeuralInputs neural{out, depth, vectors, d.upscale, d.render,
                                  (ctx.flags & FFX_DISPLAY_RESOLUTION_MV) != 0 ? d.upscale : d.render, d.scale,
                                  (ctx.flags & FFX_DEPTH_INVERTED) != 0, (ctx.flags & FFX_HDR) != 0,
                                  d.reset || fresh};
        if (neural_record(*d.n, LOCK, host, raw, neural)) vicious_gpu_draw_after_foreign(state, &on.parts);
        // A live host list and the output's host texture, borrowed for the
        // call.
        if (vicious_gpu_sharpen_record(host, out, linear) != 0)
            // The sharpening left the list in a state of its own.
            vicious_gpu_draw_after_foreign(state, &on.parts);
        // The frame's depth, motion vectors and camera, for the frame
        // generated at its present.
        vicious_gpu_dlss_dispatched_t given{};
        given.depth = d.depth;
        given.vectors = d.vectors;
        given.render[0] = d.render[0];
        given.render[1] = d.render[1];
        given.upscale[0] = d.upscale[0];
        given.upscale[1] = d.upscale[1];
        given.vectors_scale[0] = d.scale[0];
        given.vectors_scale[1] = d.scale[1];
        given.jitter[0] = d.jitter[0];
        given.jitter[1] = d.jitter[1];
        given.planes[0] = rd<float>(d.desc, 0x19C);
        given.planes[1] = rd<float>(d.desc, 0x1A0);
        given.fov = fov_drawn(rd<float>(d.desc, 0x1A4));
        given.reset = d.reset ? 1 : 0;
        given.depth_inverted = (ctx.flags & FFX_DEPTH_INVERTED) != 0 ? 1 : 0;
        given.vectors_jittered = (ctx.flags & FFX_MV_JITTERED) != 0 ? 1 : 0;
        given.vectors_at_output = (ctx.flags & FFX_DISPLAY_RESOLUTION_MV) != 0 ? 1 : 0;
        vicious_gpu_dlssfg_dispatched(host, &on.parts, d.title_list, &given);
    } else {
        vicious_gpu_sharpen_back();
        ctx.missed.store(true, std::memory_order_relaxed);
        once_failed("evaluating", result);
        if (plain_picture(on, d, found[0], out)) vicious_gpu_draw_after_foreign(state, &on.parts);
    }
}

}  // namespace
}  // namespace vicious::gpu::present

// ---------------------------------------------------------------- the C calls

using namespace vicious::gpu::present;

extern "C" int32_t vicious_gpu_dlss_wanted(void) { return wanted() ? 1 : 0; }
extern "C" int32_t vicious_gpu_dlss_rays_wanted(void) { return rays_on() ? 1 : 0; }
extern "C" uint64_t vicious_gpu_dlss_rays_age_ms(void) {
    const uint64_t made = RAYS_MADE_AT.load(std::memory_order_relaxed), now = steady_ns();
    return made == 0 ? UINT64_MAX : now > made ? (now - made) / 1'000'000 : 0;
}

// An upscaler asked for: DLSS, or with any other number the title's own. From any
// thread, taken at the title's frame reset (the comment at the top).
extern "C" void vicious_gpu_dlss_ask_upscaler(uint32_t which) {
    ASKED_UPSCALER.store(which == DLSS ? DLSS : OWN, std::memory_order_relaxed);
}

// DLSS cannot answer in this run: why, for the status.
extern "C" void vicious_gpu_dlss_missing(const uint8_t* why, size_t len) {
    MISSING.set(std::string(reinterpret_cast<const char*>(why), len));
}

// A render size of `scale` of the output size asked for (to the title's
// grid: render_size); from any thread, taken at the title's frame reset.
// The render scale asked for, guarded: a third of the output's side at the
// least (DLSS's ultra performance; a scale far below it left the title's
// jitter phase count at 0, which it divides by), the whole side at the most,
// two thirds (DLSS Quality) where it is not a number.
extern "C" void vicious_gpu_dlss_ask_scale(double scale) {
    const double kept = std::isfinite(scale) ? std::clamp(scale, 1.0 / 3.0, 1.0) : 2.0 / 3.0;
    if (kept != scale)
        vicious::gpu::logf(Level::Warn, TARGET, "upscaler: render scale {} asked; {} taken (a third to one)",
                           float_fixed(scale, 3), float_fixed(kept, 3));
    ASKED_SCALE.store(bits_of(float(kept)), std::memory_order_relaxed);
}

// The title's frame reset is hooked (vicious_gpu_dlss_resetting is called
// from it) and its request is the byte at `request`.
extern "C" void vicious_gpu_dlss_reset_hooked(size_t request) {
    RESET_REQUEST.store(request, std::memory_order_relaxed);
}

// The begin of the render thread's frames is hooked
// (vicious_gpu_dlss_render_frame_begins is called from it).
extern "C" void vicious_gpu_dlss_render_thread_hooked(void) { RENDER_THREAD.store(true, std::memory_order_relaxed); }

// DLSS cannot answer in this run and the title is left as it is: why, for
// the status.
extern "C" void vicious_gpu_dlss_not_used(const uint8_t* why, size_t len) {
    NOT_USED.set(std::string(reinterpret_cast<const char*>(why), len));
}

extern "C" int32_t vicious_gpu_dlss_unused(void) { return NOT_USED.get() != nullptr ? 1 : 0; }

extern "C" void vicious_gpu_dlss_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx) {
    const std::string text = status();
    sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

// The title's render thread begins a frame: while what is asked is not what
// the title was answered with, its request for the frame reset is raised,
// here and on this thread so that the frame's end finds it at its first test
// (the comment at the top), and at every frame until the reset has taken it.
extern "C" void vicious_gpu_dlss_render_frame_begins(void) {
    // Dynamic resolution steps only while DLSS answers and a reset can take
    // its step.
    vicious_gpu_dynres_state(live() && upscaler() == DLSS ? 1 : 0, f32_of(ASKED_SCALE.load(std::memory_order_relaxed)));
    const size_t request = RESET_REQUEST.load(std::memory_order_relaxed);
    const uint64_t t = TAKEN.load(std::memory_order_relaxed);
    if (request != 0 && t != NOT_TAKEN && t != asked_for())
        // The title's global in its mapped image, a byte its own code sets to
        // 1 (frame_reset_request) and reads on its update and render threads.
        *reinterpret_cast<volatile uint8_t*>(request) = 1;
}

extern "C" uint32_t vicious_gpu_dlss_upscaler(void) { return upscaler(); }

// DLSS answers as the title was last told, or as asked before it was told
// anything (for the settings menu and frame generation).
extern "C" int32_t vicious_gpu_dlss_on(void) { return upscaler() != OWN ? 1 : 0; }

// The title's frame reset is about to set its output and render size, the
// first thing it makes again: what is asked is taken from here on.
extern "C" void vicious_gpu_dlss_resetting(void) {
    vicious_gpu_slotfree_frame_reset();
    vicious_gpu_hostmem_frame_reset();
    vicious_gpu_poolheap_reset_line();
    const uint64_t asked = asked_for();
    const uint64_t was = TAKEN.exchange(asked, std::memory_order_relaxed);
    // The picture targets of another size are made next: where they may find
    // no room, what stands unused goes first.
    constexpr uint64_t TARGETS_ROOM = 512ull << 20;
    if (vicious_gpu_figures f{}; was != asked && vicious_gpu_cardmem_figures(&f) != 0 &&
                                 f.used + TARGETS_ROOM > vicious_gpu_cardmem_target(&f)) {
        vicious_gpu_card_warned();
        vicious_gpu_mips_make_room();
    }
    if (was != asked)
        vicious::gpu::logf(Level::Info, TARGET,
                           "upscaler: what is asked (the settings, or dynamic resolution's hold) taken at the title's frame "
                           "reset upscaler={} scale={}",
                           vicious::gpu::host::debug_str(name(upscaler_of(asked))),
                           float_field(f32_of(uint32_t(asked))));
}

// DLSS answers in place of the title's own upscaler (for the detour of its
// pick): the layer answers the title's FidelityFX path.
extern "C" int32_t vicious_gpu_dlss_answers(void) { return upscaler_of(taken()) != OWN ? 1 : 0; }

extern "C" void vicious_gpu_dlss_render_size(int32_t width, int32_t height, int32_t out[2]) {
    const auto [w, h] = render_size(width, height);
    out[0] = w;
    out[1] = h;
}

extern "C" int32_t vicious_gpu_dlss_prepare(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx) {
    std::string text;
    const bool ok = prepare(text);
    sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
    return ok ? 1 : 0;
}

// The title's mode pick went through the detour: `picked` is what the
// title's function gave, `answered` what the title is told.
extern "C" void vicious_gpu_dlss_mode_picked(uint32_t picked, uint32_t answered) {
    static std::atomic<bool> said{false};
    if (picked != answered && !said.exchange(true, std::memory_order_relaxed))
        vicious::gpu::logf(Level::Debug, TARGET,
                           "upscaler: the title's mode pick answered with FidelityFX in place of its own, run by DLSS "
                           "picked={} answered={}",
                           picked, answered);
    FORCED.fetch_add(picked != answered ? 1 : 0, std::memory_order_relaxed);
}

// DLSS's feature made when the title makes its context, for the context's
// largest render and output sizes: on a list of ours run on the graphics
// queue and waited for (at most 2 s), during the load. At the first dispatch
// its making took some 250 ms on the title's recording thread in the first
// frames in the world. A dispatch it does not fit makes its own.
// (Basket of tribe still out hunting. Never burned: fire at world's end would wake them.)
struct Hunting {
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence;
    std::shared_ptr<Feature> made, rays;
};
static void make_ahead(Context& ctx) {
    static std::mutex& hunting_lock = *new std::mutex();
    static std::vector<Hunting>& hunting = *new std::vector<Hunting>();
    // (Back home: basket opened outside cave, hands of basket want cave's door too.)
    std::vector<Hunting> home;
    {
        std::lock_guard hold(hunting_lock);
        for (size_t i = hunting.size(); i-- > 0;)
            if (vicious::gpu::card_passed(hunting[i].fence.Get(), 1)) {
                home.push_back(std::move(hunting[i]));
                hunting.erase(hunting.begin() + ptrdiff_t(i));
            }
    }
    home.clear();
    const Ngx* n = ngx();
    if (!n || ctx.max_render[0] == 0 || ctx.max_render[1] == 0 || ctx.max_upscale[0] == 0 || ctx.max_upscale[1] == 0)
        return;
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    if (!device) return;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence;
    HRESULT hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator));
    if (SUCCEEDED(hr))
        hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list));
    if (SUCCEEDED(hr)) hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
    if (FAILED(hr)) {
        vicious::gpu::logf(Level::Warn, TARGET, "DLSS: no list to make the feature ahead; made at the first dispatch "
                                                "error={:#x}",
                           uint32_t(hr));
        return;
    }
    const uint64_t started = steady_ns();
    std::shared_ptr<Feature> made, rays;
    {
        std::lock_guard held(LOCK);
        // An open list of ours.
        made = make_feature(*n, ctx, list.Get(), ctx.max_render, ctx.max_render, ctx.max_upscale,
                            (ctx.flags & FFX_AUTO_EXPOSURE) != 0);
        if (made && rays_on())
            rays = make_feature(*n, ctx, list.Get(), ctx.max_render, ctx.max_render, ctx.max_upscale, false, true);
    }
    hr = list->Close();
    // (No spear made: nobody walks.)
    if (!made) return;
    if (SUCCEEDED(hr)) hr = HRESULT(vicious_gpu_hostdev_run_own(list.Get(), fence.Get(), 1));
    if (FAILED(hr)) {
        vicious::gpu::logf(Level::Warn, TARGET,
                           "DLSS: the feature made ahead did not run; made at the first dispatch error={:#x}",
                           uint32_t(hr));
        return;
    }
    // Bounded: a removed device never signals.
    const uint64_t until = steady_ns() + 2'000'000'000;
    while (fence->GetCompletedValue() < 1 && steady_ns() < until) Sleep(1);
    if (!vicious::gpu::card_passed(fence.Get(), 1)) {
        vicious::gpu::logf(Level::Warn, TARGET,
                           "DLSS: the feature made ahead had not run after 2 s; made at the first dispatch");
        std::lock_guard hold(hunting_lock);
        hunting.push_back(Hunting{std::move(allocator), std::move(list), std::move(fence), std::move(made), std::move(rays)});
        return;
    }
    {
        std::lock_guard slot(ctx.feature_lock);
        ctx.feature = std::move(made);
        if (rays) ctx.rays = std::move(rays);
    }
    vicious::gpu::logf(Level::Info, TARGET,
                       "DLSS: feature made ahead, at the title's context, in {} ms",
                       float_fixed(double(steady_ns() - started) / 1e6, 1));
}

// ffxCreateContext(context, description, allocator): a DLSS context, also
// where the title's own is taken (the title took the FidelityFX path
// itself). A context is written whatever is answered: the title does not
// test the result (gctx_ffx_fsr_create_context_q).
extern "C" uint32_t vicious_gpu_dlss_create_context(void** context, const uint8_t* desc, const void*) {
    VICIOUS_GPU_ZONE("upscaler: create context");
    if (!context || !desc) return FFX_PARAMETER;
    if (header_type(desc) != CREATE_UPSCALE) {
        once_unknown("create", header_type(desc));
        return FFX_UNKNOWN_DESCTYPE;
    }
    auto* ctx = new Context;
    ctx->flags = rd<uint32_t>(desc, 0x10);
    ctx->max_render = {rd<uint32_t>(desc, 0x14), rd<uint32_t>(desc, 0x18)};
    ctx->max_upscale = {rd<uint32_t>(desc, 0x1C), rd<uint32_t>(desc, 0x20)};
    vicious::gpu::logf(Level::Info, TARGET,
                       "upscaler: the title made its FidelityFX context upscaler={} flags={:#x} hdr={} "
                       "depth_inverted={} auto_exposure={} max_render={}x{} max_upscale={}x{}",
                       vicious::gpu::host::debug_str(name(DLSS)), ctx->flags, (ctx->flags & FFX_HDR) != 0,
                       (ctx->flags & FFX_DEPTH_INVERTED) != 0, (ctx->flags & FFX_AUTO_EXPOSURE) != 0,
                       ctx->max_render[0], ctx->max_render[1], ctx->max_upscale[0], ctx->max_upscale[1]);
    make_ahead(*ctx);
    // The title's slot for the context.
    *context = ctx;
    return FFX_OK;
}

// ffxDestroyContext(context, allocator).
extern "C" uint32_t vicious_gpu_dlss_destroy_context(void** context, const void*) {
    if (!context) return FFX_PARAMETER;
    // The title's slot, holding what create_context wrote.
    auto* ctx = static_cast<Context*>(*context);
    if (!ctx) return FFX_PARAMETER;
    // Made by create_context; the title destroys it once.
    delete ctx;
    *context = nullptr;
    vicious::gpu::log(Level::Debug, TARGET, "upscaler: the title destroyed its FidelityFX context");
    return FFX_OK;
}

// ffxQuery(context, description): answered here, as the title's FSR answers.
extern "C" uint32_t vicious_gpu_dlss_query(void**, uint8_t* desc_in) {
    if (!desc_in) return FFX_PARAMETER;
    const uint8_t* desc = desc_in;
    const uint64_t kind = header_type(desc);
    if (kind == QUERY_PHASE_COUNT) {
        QUERIES[0].fetch_add(1, std::memory_order_relaxed);
        const auto render = rd<uint32_t>(desc, 0x10);
        const auto display = rd<uint32_t>(desc, 0x14);
        auto* out = rd<int32_t*>(desc, 0x18);
        if (render == 0 || !out) return FFX_PARAMETER;
        // 8 times the ratio of pixel areas, whole steps only, and 16 at the
        // least: at the full size 8 leave each pixel's edge unseen.
        const int32_t count =
            std::max(sat_i32(std::ceil(8.0f * std::pow(float(display) / float(render), 2.0f) - 0.01f)), rays_on() ? 32 : 16);
        // The title's out pointer.
        *out = count;
        return FFX_OK;
    }
    if (kind == QUERY_JITTER_OFFSET) {
        QUERIES[1].fetch_add(1, std::memory_order_relaxed);
        const auto index = rd<int32_t>(desc, 0x10);
        const auto count = rd<int32_t>(desc, 0x14);
        auto* x = rd<float*>(desc, 0x18);
        auto* y = rd<float*>(desc, 0x20);
        if (count <= 0 || !x || !y) return FFX_PARAMETER;
        const int32_t i = (index % count + count) % count + 1;
        // The title's out pointers.
        *x = halton(i, 2) - 0.5f;
        *y = halton(i, 3) - 0.5f;
        return FFX_OK;
    }
    if (kind == QUERY_GPU_MEMORY) {
        QUERIES[2].fetch_add(1, std::memory_order_relaxed);
        auto* out = rd<uint8_t*>(desc, 0x10);
        if (!out) return FFX_PARAMETER;
        // FfxApiEffectMemoryUsage: total, aliasable.
        std::memset(out, 0, 16);
        return FFX_OK;
    }
    QUERIES[3].fetch_add(1, std::memory_order_relaxed);
    once_unknown("query", kind);
    return FFX_UNKNOWN_DESCTYPE;
}

// DLSS's scalar inputs kept finite numbers (and frame generation's, which
// takes them from here): a NaN or an infinity in the jitter, the motion
// vectors' scale, the pre-exposure or the frame time reaches DLSS's history
// and spreads through it (blobs that stay for frames). Jitter 0, scale 1,
// pre-exposure 1, frame time 0 (not given) in their place; counted, the first
// said.
void finite_inputs(Dispatch& d) {
    bool fixed = false;
    std::string what;
    const auto keep = [&](float& v, float instead, const char* name, bool ok) {
        if (ok) return;
        what += std::format("{}{}={}", what.empty() ? "" : " ", name, float_field(v));
        v = instead;
        fixed = true;
    };
    keep(d.jitter[0], 0.0f, "jitter_x", std::isfinite(d.jitter[0]));
    keep(d.jitter[1], 0.0f, "jitter_y", std::isfinite(d.jitter[1]));
    keep(d.scale[0], 1.0f, "motion_scale_x", std::isfinite(d.scale[0]));
    keep(d.scale[1], 1.0f, "motion_scale_y", std::isfinite(d.scale[1]));
    keep(d.pre_exposure, 1.0f, "pre_exposure", std::isfinite(d.pre_exposure) && d.pre_exposure >= 0.0f);
    keep(d.frame_ms, 0.0f, "frame_ms", std::isfinite(d.frame_ms) && d.frame_ms >= 0.0f);
    if (!fixed) return;
    NOT_FINITE.fetch_add(1, std::memory_order_relaxed);
    static std::atomic<bool> said{false};
    if (!said.exchange(true, std::memory_order_relaxed))
        vicious::gpu::logf(Level::Warn, TARGET,
                           "DLSS: a dispatch gave inputs that are not finite numbers; made safe before DLSS and frame "
                           "generation see them (said once; counted) {}",
                           what);
}

// ffxDispatch(context, description): DLSS evaluated where the title's list
// stands.
extern "C" uint32_t vicious_gpu_dlss_dispatch(void** context, const uint8_t* desc) {
    VICIOUS_GPU_ZONE("upscaler: evaluate");
    if (!context || !desc) return FFX_PARAMETER;
    if (header_type(desc) != DISPATCH_UPSCALE) {
        once_unknown("dispatch", header_type(desc));
        return FFX_UNKNOWN_DESCTYPE;
    }
    // The title's slot, holding what create_context wrote; alive until the
    // title destroys it.
    auto* ctx = static_cast<Context*>(*context);
    if (!ctx) return FFX_PARAMETER;
    vicious_gpu_perf_camera();
    Dispatch d{};
    d.ctx = ctx;
    d.desc = desc;
    d.title_list = rd<const void*>(desc, 0x10);
    // FfxApiResource: the resource first, 0x30 bytes each.
    d.color = rd<const void*>(desc, 0x18);
    d.depth = rd<const void*>(desc, 0x48);
    d.vectors = rd<const void*>(desc, 0x78);
    d.exposure = rd<const void*>(desc, 0xA8);
    d.out = rd<const void*>(desc, 0x138);
    for (size_t i = 0; i < 2; i++) {
        const size_t at = i == 0 ? 0xD8 : 0x108;
        d.masks[i] = rd<const void*>(desc, at);
        d.mask_states[i] = rd<uint32_t>(desc, at + 0x28);
    }
    d.jitter = {rd<float>(desc, 0x168), rd<float>(desc, 0x16C)};
    d.scale = {rd<float>(desc, 0x170), rd<float>(desc, 0x174)};
    const std::array<uint32_t, 2> title_render = {rd<uint32_t>(desc, 0x178), rd<uint32_t>(desc, 0x17C)};
    d.upscale = {rd<uint32_t>(desc, 0x180), rd<uint32_t>(desc, 0x184)};
    d.frame_ms = rd<float>(desc, 0x190);
    d.pre_exposure = rd<float>(desc, 0x194);
    d.reset = rd<uint8_t>(desc, 0x198) != 0;
    const auto dispatch_flags = rd<uint32_t>(desc, 0x1AC);
    if (dispatch_flags != 0) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            vicious::gpu::logf(Level::Warn, TARGET,
                               "DLSS: a dispatch has FidelityFX flags DLSS has no input for (said once) flags={:#x}",
                               dispatch_flags);
    }
#ifdef VICIOUS_DIAGNOSTICS
    SIZES[0].store(title_render[0], std::memory_order_relaxed);
    SIZES[1].store(title_render[1], std::memory_order_relaxed);
    SIZES[2].store(d.upscale[0], std::memory_order_relaxed);
    SIZES[3].store(d.upscale[1], std::memory_order_relaxed);
    {
        std::lock_guard one(JITTER_LOCK);
        if (!JITTER) JITTER = std::array<float, 4>{FLT_MAX, -FLT_MAX, FLT_MAX, -FLT_MAX};
        auto& j = *JITTER;
        j = {std::fmin(j[0], d.jitter[0]), std::fmax(j[1], d.jitter[0]), std::fmin(j[2], d.jitter[1]),
             std::fmax(j[3], d.jitter[1])};
    }
#endif
    {
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            vicious::gpu::logf(Level::Debug, TARGET,
                               "upscaler: the title's first upscaler dispatch render={}x{} upscale={}x{} jitter={} {} "
                               "motion_scale={} {} frame_ms={} pre_exposure={} reset={} exposure_given={} upscaler={}",
                               title_render[0], title_render[1], d.upscale[0], d.upscale[1], float_display(d.jitter[0]),
                               float_display(d.jitter[1]), float_display(d.scale[0]), float_display(d.scale[1]),
                               float_field(d.frame_ms), float_field(d.pre_exposure), d.reset, d.exposure != nullptr,
                               vicious::gpu::host::debug_str("DLSS"));
    }
#ifdef VICIOUS_DIAGNOSTICS
    asked(Asked{{uintptr_t(d.color), uintptr_t(d.depth), uintptr_t(d.vectors), uintptr_t(d.exposure),
                 uintptr_t(d.out)},
                {title_render[0], title_render[1], d.upscale[0], d.upscale[1]},
                d.reset,
                {std::isfinite(d.pre_exposure) && d.pre_exposure > 0.0f, std::isfinite(d.frame_ms) && d.frame_ms > 0.0f}},
          d.pre_exposure, d.frame_ms);
#endif
    finite_inputs(d);
    d.n = ngx();
    if (!d.n) return FFX_ERROR;
    // The feature and its subrect see only the lines the title draws: the
    // render size without the grid's padding past the output's aspect.
    d.render = dlss::crop_grid_padding(title_render, d.upscale);
    d.title_render = {title_render[0], title_render[1]};
    if (d.render != title_render) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            vicious::gpu::logf(Level::Info, TARGET,
                               "DLSS: the render size taken without the grid's padding past the output's aspect (said "
                               "once) title={}x{} render={}x{} output={}x{}",
                               title_render[0], title_render[1], d.render[0], d.render[1], d.upscale[0], d.upscale[1]);
    }
    vicious_gpu_list_with_state(
        d.title_list,
        [](void* at, const void* host, void* state) {
            if (host) record(*static_cast<Dispatch*>(at), host, state);
        },
        &d);
    if (!d.ran) {
        SKIPPED.fetch_add(1, std::memory_order_relaxed);
        ctx->missed.store(true, std::memory_order_relaxed);
        static std::atomic<bool> said{false};
        if (!said.exchange(true, std::memory_order_relaxed))
            vicious::gpu::logf(Level::Warn, TARGET,
                               "DLSS: a dispatch recorded nothing; the list the title named has no host list, and the "
                               "output keeps what it had (said once; counted) list={:#x}",
                               uintptr_t(d.title_list));
    }
    return d.code;
}

#ifdef VICIOUS_DIAGNOSTICS
// The report's line (diagnostics builds): what was counted since the last.
extern "C" void vicious_gpu_dlss_report(double frames) {
    if (!ngx()) return;
    const auto per = [&](std::atomic<uint64_t>& v) { return double(v.exchange(0, std::memory_order_relaxed)) / frames; };
    std::optional<std::array<float, 4>> jitter;
    {
        std::lock_guard one(JITTER_LOCK);
        jitter = std::exchange(JITTER, std::nullopt);
    }
    const std::string jitter_text =
        jitter ? std::format("x {}..{}, y {}..{}", float_fixed((*jitter)[0], 3), float_fixed((*jitter)[1], 3),
                             float_fixed((*jitter)[2], 3), float_fixed((*jitter)[3], 3))
               : std::string("none");
    uint32_t s[4];
    for (size_t i = 0; i < 4; i++) s[i] = SIZES[i].load(std::memory_order_relaxed);
    std::optional<PreExposure> pre;
    {
        std::lock_guard one(PRE_EXPOSURE_LOCK);
        pre = std::exchange(PRE_EXPOSURE, std::nullopt);
    }
    const std::string pre_text =
        pre ? std::format("{}..{}, {} not finite", float_display(pre->least), float_display(pre->most), pre->bad)
            : std::string("none");
    const auto two = [&](std::atomic<uint64_t>& v) { return float_fixed(per(v), 2); };
    const std::string evaluated = two(EVALUATED), failed = two(FAILED), resets = two(RESETS), skipped = two(SKIPPED),
                      no_exposure = two(NO_EXPOSURE), not_finite = two(NOT_FINITE), q0 = two(QUERIES[0]),
                      q1 = two(QUERIES[1]),
                      q2 = two(QUERIES[2]), q3 = two(QUERIES[3]), fresh = two(FRESH);
    vicious::gpu::logf(
        Level::Debug, TARGET,
        "  upscaler (VICIOUS_UPSCALER) per frame: DLSS {} evaluated, {} failed, {} resets, {} dispatches with "
        "nothing recorded (no host list or resource), {} without an exposure texture, {} with inputs made finite; "
        "queries {} phase counts, {} "
        "jitters, {} memory, {} other; jitter passed {}; pre-exposure passed {}; last render {}x{}, output {}x{}; "
        "since the start {} DLSS features made, {} released, {} mode picks answered with FidelityFX; {} evaluations "
        "with their history started anew (a missed dispatch before, or 1 s since the last good one)",
        evaluated, failed, resets, skipped, no_exposure, not_finite, q0, q1, q2, q3, jitter_text, pre_text, s[0], s[1], s[2], s[3],
        CREATED.load(std::memory_order_relaxed), RELEASED.load(std::memory_order_relaxed),
        FORCED.load(std::memory_order_relaxed), fresh);
}
#endif

extern "C" void vicious_gpu_dlss_fov_widened(float given, float used) {
    uint32_t lo, hi;
    std::memcpy(&lo, &given, 4);
    std::memcpy(&hi, &used, 4);
    const uint64_t both = uint64_t(hi) << 32 | lo;
    const uint32_t next = FOV_NEXT.load(std::memory_order_relaxed);
    if (FOV_WIDENED[(next - 1) % FOVS].load(std::memory_order_relaxed) == both) return;
    FOV_WIDENED[next % FOVS].store(both, std::memory_order_relaxed);
    FOV_NEXT.store(next + 1, std::memory_order_release);
}
