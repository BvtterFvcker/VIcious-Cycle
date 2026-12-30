// The NVIDIA driver's shader heap setting for this program, written by the
// program itself.
//
// NVIDIA's Windows driver keeps settings per application in profiles (its
// driver settings database, by the program's file name) and applies a
// process's profile to it. Setting SETTING is not in NVAPI's header; with bit
// BIT the driver's heap for shaders is larger, and without it the title under
// the layer is reported to crash on that driver. Until now each user set it
// by hand with NVIDIA Profile Inspector (a profile, the setting, the program
// added to it). Those steps are made here through NVAPI's driver settings
// calls, before the host device is made:
//
// - The profile is the one the driver has for this program's path
//   (NvAPI_DRS_FindApplicationByName): one a user made by hand is kept and
//   used. With none, the program's file name is put into a profile of our own
//   (PROFILE), made if it is not there, so a renamed program gets its own
//   entry in the same profile.
// - The bit is added to the value the profile has, and the database is saved
//   only when the profile or the value changed: every start after the first
//   reads and writes nothing more.
// - The change is the user's driver configuration: it stays when the program
//   is gone, and is undone by deleting the profile (Profile Inspector, or the
//   driver's own settings program).
//
// - Writing the database needs administrator rights: NVAPI refuses
//   NvAPI_DRS_SetSetting to a user without them with
//   NVAPI_INVALID_USER_PRIVILEGE (-137, nvapi_lite_common.h), and the game is
//   not started as administrator. So the steps are also the command
//   `vicious nvprofile` (vicious_gpu_nvprofile_command), whose exit code says
//   whether it needs those rights; the launcher (launch\launcher.ps1) asks
//   once, the first time it opens on an NVIDIA card, whether to run it as
//   administrator (one prompt of Windows'), and its NVIDIA settings button
//   runs it any time. At each start the game takes
//   the same steps (vicious_gpu_nvprofile_apply): with the setting there they
//   read and write nothing.
//
// - Where Windows itself shows the processor only a small part of the card's
//   memory, the command also switches Resizable BAR on for this program
//   (BAR_ON, BAR_HOW, BAR_LIMIT; VICIOUS_NVPROFILE_BAR=0 leaves it): the
//   driver's own heaps (cpp\gpu\host\cardheap.cpp) need it. A value already
//   there and high enough stays. It counts from the next start on.
//
// VICIOUS_NVPROFILE (ours) gates only the steps at each start: 1 or unset, as
// above; report, the reads only and a line of what would be written; 0,
// nothing read or written (a warning says so). The command `vicious
// nvprofile` is asked for by name and is not gated.
//
// Not known: whether a write takes effect in the process that made it (the
// driver may have read the profile already), so the line of a write says
// that the next start has it for certain. Nothing is done under Wine, whose
// driver has no such database, nor where the driver is not NVIDIA's.
#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include "bridge/gpuhost.h"
#include "bridge/gpupresent.h"
#include "core/text.h"
#include "gpu/common.h"

namespace vicious::gpu::present {
namespace {

using vicious::gpu::Level;

constexpr std::string_view TARGET = "vicious_gpu::nvprofile";

// NVAPI's driver settings functions, by their numbers for
// nvapi_QueryInterface (nvapi_interface.h).
constexpr uint32_t CREATE_SESSION = 0x0694'D52E;
constexpr uint32_t DESTROY_SESSION = 0xDAD9'CFF8;
constexpr uint32_t LOAD_SETTINGS = 0x375D'BD6B;
constexpr uint32_t SAVE_SETTINGS = 0xFCBC'7E14;
constexpr uint32_t CREATE_PROFILE = 0xCC17'6068;
constexpr uint32_t FIND_PROFILE_BY_NAME = 0x7E4A'9A0B;
constexpr uint32_t CREATE_APPLICATION = 0x4347'A9DE;
constexpr uint32_t FIND_APPLICATION_BY_NAME = 0xEEE5'66B2;
constexpr uint32_t SET_SETTING = 0x577D'D202;
constexpr uint32_t GET_SETTING = 0x73BF'8338;
constexpr uint32_t GET_CURRENT_GLOBAL_PROFILE = 0x617B'FF9F;

// The setting and the bit of its value that is set.
constexpr uint32_t SETTING = 0x001A'BC0F;
constexpr uint32_t BIT = 0x4000'0000;

// The driver's shader disk cache size for this program (PS_SHADERDISKCACHE_MAX_SIZE, in MiB):
// unlimited, so the compiled shaders of the game's some 117,000 pipelines stay on disk and are not
// compiled again. Set in the same profile and the same write; VICIOUS_NVPROFILE_CACHE=0 leaves it.
constexpr uint32_t CACHE_SIZE = 0x00AC'8497;
constexpr uint32_t CACHE_UNLIMITED = 0xFFFF'FFFF;

// (Window into the card's cave: open it, how to open it, how wide at most. The width is eight bytes in a skin bag, not
// a plain number.)
constexpr uint32_t BAR_ON = 0x000F'00BA;
constexpr uint32_t BAR_HOW = 0x000F'00BB;
constexpr uint32_t BAR_LIMIT = 0x000F'00FF;
constexpr uint64_t BAR_WIDE = 1ull << 30;
constexpr uint32_t KIND_BYTES = 1;

// Ray tracing for this program (1, the default) or hidden from it (0). Read only.
constexpr uint32_t RAY_TRACING = 0x00DE'429A;

// The profile a program with none is put into.
constexpr std::wstring_view PROFILE = L"vicious";
constexpr std::string_view PROFILE_TEXT = "vicious";

// NvAPI_Status values with a meaning here.
constexpr int32_t SETTING_NOT_FOUND = -160;
constexpr int32_t PROFILE_NOT_FOUND = -163;
constexpr int32_t EXECUTABLE_NOT_FOUND = -166;
constexpr int32_t INVALID_USER_PRIVILEGE = -137;

// NvAPI_UnicodeString.
using Text = uint16_t[2048];

// NVDRS_PROFILE_V1.
struct Profile {
    uint32_t version;
    Text name;
    uint32_t gpu_support;
    uint32_t is_predefined;
    uint32_t applications;
    uint32_t settings;
};

// NVDRS_APPLICATION_V1.
struct Application {
    uint32_t version;
    uint32_t is_predefined;
    Text name;
    Text friendly_name;
    Text launcher;
};

// A value of NVDRS_SETTING_V1: a union whose largest member is the binary
// one (a length and 4096 bytes), packed to 4; a DWORD is its first four bytes.
struct Value {
    uint32_t dword;
    uint8_t rest[4096];
};

// NVDRS_SETTING_V1 (packed to 4, which these fields are without it).
struct Setting {
    uint32_t version;
    Text name;
    uint32_t id;
    // NVDRS_SETTING_TYPE: 0 is a DWORD.
    uint32_t kind;
    uint32_t location;
    uint32_t is_current_predefined;
    uint32_t is_predefined_valid;
    Value predefined;
    Value current;
};

static_assert(sizeof(Profile) == 4116 && sizeof(Application) == 12296 && sizeof(Setting) == 12320);

// A structure's version as NVAPI's MAKE_NVAPI_VERSION has it: its size and
// version 1.
template <typename T>
constexpr uint32_t version() {
    return uint32_t(sizeof(T)) | 1u << 16;
}

using Handle = void*;
using Query = void* (*)(uint32_t);

// The functions, each with its signature from NVAPI's header.
struct Api {
    int32_t (*create_session)(Handle*);
    int32_t (*destroy_session)(Handle);
    int32_t (*load_settings)(Handle);
    int32_t (*save_settings)(Handle);
    int32_t (*create_profile)(Handle, Profile*, Handle*);
    int32_t (*find_profile_by_name)(Handle, uint16_t*, Handle*);
    int32_t (*create_application)(Handle, Handle, Application*);
    int32_t (*find_application_by_name)(Handle, uint16_t*, Handle*, Application*);
    int32_t (*set_setting)(Handle, Handle, Setting*);
    int32_t (*get_setting)(Handle, Handle, uint32_t, Setting*);
    // (May be missing: only read for a program in no profile.)
    int32_t (*get_current_global_profile)(Handle, Handle*);
};

// A session of the settings database, ended when it goes.
struct Session {
    const Api& api;
    Handle handle = nullptr;
    Session(const Api& a, Handle h) : api(a), handle(h) {}
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session() { api.destroy_session(handle); }
};

// Resizable BAR for this program: not asked for, there already, written, refused by the driver.
enum class Bar { Left, There, Written, Refused };

// What write found or did (with `dry`: found, and would do).
struct Done {
    // The program was in no profile and was put into PROFILE.
    bool added = false;
    // PROFILE was not there and was made (dry: would be).
    bool made_profile = false;
    // The setting was in the profile before.
    bool present = false;
    // The setting's value in the profile before, and now.
    uint32_t before = 0;
    uint32_t now = 0;
    // The shader disk cache size before (UINT32_MAX also when not set) and now; left as it was
    // with VICIOUS_NVPROFILE_CACHE=0.
    bool cache_present = false;
    uint32_t cache_before = 0;
    uint32_t cache_now = 0;
    Bar bar = Bar::Left;
};

// Why write did not finish: the step, and NVAPI's status where a call
// refused (0 otherwise).
struct Refused {
    std::string why;
    int32_t status = 0;
};

// What VICIOUS_NVPROFILE asks of the steps at start: 1 or unset, the write;
// report, read and say what would be written, write nothing; 0, nothing.
enum class Mode { Write, Report, Skip };

// A field's text as the log gives a string field's: in quotes, escaped.
std::string quoted(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\0': out += "\\0"; break;
            default: out += c;
        }
    }
    return out + "\"";
}

using core::trimmed;
using core::utf8;

Mode mode() {
    const std::string v = trimmed(vicious::gpu::env("VICIOUS_NVPROFILE"));
    if (v.empty() || v == "1") return Mode::Write;
    if (v == "report") return Mode::Report;
    if (v == "0") return Mode::Skip;
    vicious::gpu::log(Level::Warn, TARGET,
                      std::format("NVIDIA driver profile: VICIOUS_NVPROFILE is none of 1, report and 0; 1 (write) is "
                                  "used value={}",
                                  quoted(v)));
    return Mode::Write;
}

bool cache_wanted() { return trimmed(vicious::gpu::env("VICIOUS_NVPROFILE_CACHE")) != "0"; }

// Whether the driver has to open the window: a card of NVIDIA's into whose memory Windows lets the processor write
// nowhere. Not known (no such card, no device): no.
bool bar_wanted() {
    if (trimmed(vicious::gpu::env("VICIOUS_NVPROFILE_BAR")) == "0") return false;
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
    for (UINT i = 0;; i++) {
        ComPtr<IDXGIAdapter1> card;
        if (FAILED(factory->EnumAdapters1(i, &card))) return false;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(card->GetDesc1(&desc)) || desc.VendorId != 0x10DE) continue;
        ComPtr<ID3D12Device> device;
        D3D12_FEATURE_DATA_D3D12_OPTIONS16 has{};
        if (FAILED(D3D12CreateDevice(card.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))) return false;
        return FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &has, sizeof has)) ||
               !has.GPUUploadHeapSupported;
    }
}

// `text` as NVAPI takes a string; none if it does not fit (one unit at least
// stays the terminator).
std::unique_ptr<uint16_t[]> text_of(std::wstring_view text) {
    if (text.size() >= 2048) return nullptr;
    auto out = std::make_unique<uint16_t[]>(2048);
    for (size_t i = 0; i < text.size(); ++i) out[i] = uint16_t(text[i]);
    return out;
}

// This program's path; none with why.
std::variant<std::wstring, std::string> program_path() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD got = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
        if (got == 0) return std::format("the program's path: error {}", GetLastError());
        if (got < path.size()) {
            path.resize(got);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

// The functions; why not where NVAPI or its driver is not there.
std::variant<Api, std::string> load() {
    std::string why;
    void* q = vicious_gpu_reflex_interface(
        [](void* ctx, const uint8_t* text, size_t len) {
            static_cast<std::string*>(ctx)->assign(reinterpret_cast<const char*>(text), len);
        },
        &why);
    if (!q) return why;
    const Query query = reinterpret_cast<Query>(q);
    Api api{};
    // Each is NVAPI's function of that number, with its signature from
    // NVAPI's header.
    const auto find = [&](auto& slot, uint32_t id, std::string_view name) -> std::optional<std::string> {
        void* f = query(id);
        if (!f) return std::format("NVAPI has no {}", name);
        slot = reinterpret_cast<std::remove_reference_t<decltype(slot)>>(f);
        return std::nullopt;
    };
    for (const auto& missing : {
             find(api.create_session, CREATE_SESSION, "NvAPI_DRS_CreateSession"),
             find(api.destroy_session, DESTROY_SESSION, "NvAPI_DRS_DestroySession"),
             find(api.load_settings, LOAD_SETTINGS, "NvAPI_DRS_LoadSettings"),
             find(api.save_settings, SAVE_SETTINGS, "NvAPI_DRS_SaveSettings"),
             find(api.create_profile, CREATE_PROFILE, "NvAPI_DRS_CreateProfile"),
             find(api.find_profile_by_name, FIND_PROFILE_BY_NAME, "NvAPI_DRS_FindProfileByName"),
             find(api.create_application, CREATE_APPLICATION, "NvAPI_DRS_CreateApplication"),
             find(api.find_application_by_name, FIND_APPLICATION_BY_NAME, "NvAPI_DRS_FindApplicationByName"),
             find(api.set_setting, SET_SETTING, "NvAPI_DRS_SetSetting"),
             find(api.get_setting, GET_SETTING, "NvAPI_DRS_GetSetting"),
         }) {
        if (missing) return *missing;
    }
    (void)find(api.get_current_global_profile, GET_CURRENT_GLOBAL_PROFILE, "NvAPI_DRS_GetCurrentGlobalProfile");
    return api;
}

// none for status 0, else the call and its status.
std::optional<Refused> ok(int32_t status, std::string_view call) {
    if (status == 0) return std::nullopt;
    return Refused{std::format("{}: status {}", call, status), status};
}

// The three settings of the window into the card's memory, each written only where it is missing or lower.
Bar write_bar(const Api& api, Handle session, Handle profile) {
    bool wrote = false, refused = false;
    const auto one = [&](uint32_t id, uint64_t wanted, uint32_t kind) {
        auto at = std::make_unique<Setting>();
        at->version = version<Setting>();
        const int32_t status = api.get_setting(session, profile, id, at.get());
        uint64_t there = 0;
        if (status == 0 && at->kind == kind) {
            if (kind == 0) there = at->current.dword;
            else if (at->current.dword >= sizeof there) std::memcpy(&there, at->current.rest, sizeof there);
        } else if (status != SETTING_NOT_FOUND) {
            refused = true;  // (another kind of setting than known: hands off)
            return;
        }
        if (there >= wanted) return;
        auto set = std::make_unique<Setting>();
        set->version = version<Setting>();
        set->id = id;
        set->kind = kind;
        set->current.dword = kind == 0 ? uint32_t(wanted) : uint32_t(sizeof wanted);
        if (kind != 0) std::memcpy(set->current.rest, &wanted, sizeof wanted);
        (api.set_setting(session, profile, set.get()) == 0 ? wrote : refused) = true;
    };
    one(BAR_ON, 1, 0);
    one(BAR_HOW, 1, 0);
    one(BAR_LIMIT, BAR_WIDE, KIND_BYTES);
    return refused ? Bar::Refused : wrote ? Bar::Written : Bar::There;
}

// Has the bit in the setting of this program's profile (the module's
// comment), through `api`. With `dry` (VICIOUS_NVPROFILE=report) only the
// reads are made: no profile or application is created, no setting set and
// the database not saved; what would be done is returned.
// With `bar` the window into the card's memory is opened too.
std::variant<Done, Refused> write(const Api& api, bool dry, bool bar) {
    const auto path = program_path();
    if (const auto* why = std::get_if<std::string>(&path)) return Refused{*why, 0};
    const std::wstring& full_path = std::get<std::wstring>(path);
    const size_t slash = full_path.find_last_of(L"\\/");
    const std::wstring_view file =
        slash == std::wstring::npos ? std::wstring_view(full_path) : std::wstring_view(full_path).substr(slash + 1);
    if (file.empty()) return Refused{"the program's file name is not text", 0};
    auto full = text_of(full_path);
    if (!full) return Refused{"the program's path does not fit an NVAPI string", 0};
    auto name = text_of(file);
    if (!name) return Refused{"the program's file name does not fit an NVAPI string", 0};

    Handle handle = nullptr;
    if (auto r = ok(api.create_session(&handle), "NvAPI_DRS_CreateSession")) return *r;
    const Session session(api, handle);
    if (auto r = ok(api.load_settings(session.handle), "NvAPI_DRS_LoadSettings")) return *r;

    // The profile the driver has for this program, else ours with the
    // program put into it.
    Handle profile = nullptr;
    auto application = std::make_unique<Application>();
    application->version = version<Application>();
    const int32_t found = api.find_application_by_name(session.handle, full.get(), &profile, application.get());
    const bool added = found == EXECUTABLE_NOT_FOUND;
    bool made_profile = false;
    if (added) {
        auto ours = text_of(PROFILE);
        const int32_t status = api.find_profile_by_name(session.handle, ours.get(), &profile);
        made_profile = status == PROFILE_NOT_FOUND;
        if (dry) {
            // Nothing to read: a profile made now would hold no value.
            if (made_profile)
                return Done{added, made_profile, false, 0, BIT, false, 0, cache_wanted() ? CACHE_UNLIMITED : 0};
            if (auto r = ok(status, "NvAPI_DRS_FindProfileByName")) return *r;
        } else if (status == PROFILE_NOT_FOUND) {
            auto made = std::make_unique<Profile>();
            made->version = version<Profile>();
            std::memcpy(made->name, ours.get(), sizeof(Text));
            if (auto r = ok(api.create_profile(session.handle, made.get(), &profile), "NvAPI_DRS_CreateProfile")) return *r;
        } else {
            if (auto r = ok(status, "NvAPI_DRS_FindProfileByName")) return *r;
        }
        if (!dry) {
            auto app = std::make_unique<Application>();
            app->version = version<Application>();
            std::memcpy(app->name, name.get(), sizeof(Text));
            if (auto r = ok(api.create_application(session.handle, profile, app.get()), "NvAPI_DRS_CreateApplication"))
                return *r;
        }
    } else {
        if (auto r = ok(found, "NvAPI_DRS_FindApplicationByName")) return *r;
    }

    auto setting = std::make_unique<Setting>();
    setting->version = version<Setting>();
    const int32_t status = api.get_setting(session.handle, profile, SETTING, setting.get());
    bool present = false;
    uint32_t before = 0;
    if (status == 0 && setting->kind == 0) {
        present = true;
        before = setting->current.dword;
    } else if (status == 0) {
        return Refused{std::format("the setting is of type {}, not a DWORD", setting->kind), 0};
    } else if (status != SETTING_NOT_FOUND) {
        return Refused{std::format("NvAPI_DRS_GetSetting: status {}", status), status};
    }
    const uint32_t now = before | BIT;
    // The shader disk cache size, as the profile gives it (its own value or one it takes from the
    // driver's global profile).
    auto cache = std::make_unique<Setting>();
    cache->version = version<Setting>();
    const int32_t cache_status = api.get_setting(session.handle, profile, CACHE_SIZE, cache.get());
    bool cache_present = false;
    uint32_t cache_before = 0;
    if (cache_status == 0 && cache->kind == 0) {
        cache_present = true;
        cache_before = cache->current.dword;
    } else if (cache_status == 0) {
        return Refused{std::format("the shader cache size setting is of type {}, not a DWORD", cache->kind), 0};
    } else if (cache_status != SETTING_NOT_FOUND) {
        return Refused{std::format("NvAPI_DRS_GetSetting (shader cache size): status {}", cache_status), cache_status};
    }
    const uint32_t cache_now = cache_wanted() ? CACHE_UNLIMITED : cache_before;
    const bool cache_write = cache_wanted() && (!cache_present || cache_before != CACHE_UNLIMITED);
    if (dry) return Done{added, made_profile, present, before, now, cache_present, cache_before, cache_now};
    if (now != before) {
        auto set = std::make_unique<Setting>();
        set->version = version<Setting>();
        set->id = SETTING;
        set->current.dword = now;
        if (auto r = ok(api.set_setting(session.handle, profile, set.get()), "NvAPI_DRS_SetSetting")) return *r;
    }
    if (cache_write) {
        auto set = std::make_unique<Setting>();
        set->version = version<Setting>();
        set->id = CACHE_SIZE;
        set->current.dword = CACHE_UNLIMITED;
        if (auto r = ok(api.set_setting(session.handle, profile, set.get()), "NvAPI_DRS_SetSetting (shader cache size)"))
            return *r;
    }
    const Bar window = bar ? write_bar(api, session.handle, profile) : Bar::Left;
    if (added || now != before || cache_write || window == Bar::Written || window == Bar::Refused)
        if (auto r = ok(api.save_settings(session.handle), "NvAPI_DRS_SaveSettings")) return *r;
    return Done{added, made_profile, present, before, now, cache_present, cache_before, cache_now, window};
}

// Whether the profile this program runs under, its own or the driver's global
// one, hides ray tracing from it (RAY_TRACING at 0; tuning tools write it).
// Read only; none where the driver does not say.
std::optional<bool> ray_tracing_allowed() {
    if (vicious_gpu_hostdev_on_wine() != 0) return std::nullopt;
    const auto loaded = load();
    const auto* api = std::get_if<Api>(&loaded);
    const auto path = program_path();
    const auto* full_path = std::get_if<std::wstring>(&path);
    if (!api || !full_path) return std::nullopt;
    const auto full = text_of(*full_path);
    Handle handle = nullptr;
    if (!full || api->create_session(&handle) != 0) return std::nullopt;
    const Session session(*api, handle);
    if (api->load_settings(session.handle) != 0) return std::nullopt;
    Handle profile = nullptr;
    auto application = std::make_unique<Application>();
    application->version = version<Application>();
    if (api->find_application_by_name(session.handle, full.get(), &profile, application.get()) != 0 &&
        (!api->get_current_global_profile || api->get_current_global_profile(session.handle, &profile) != 0))
        return std::nullopt;
    auto setting = std::make_unique<Setting>();
    setting->version = version<Setting>();
    const int32_t status = api->get_setting(session.handle, profile, RAY_TRACING, setting.get());
    if (status == SETTING_NOT_FOUND) return true;
    if (status != 0 || setting->kind != 0) return std::nullopt;
    return setting->current.dword != 0;
}

// What ensure found or did.
struct NotHere {
    // No NVAPI driver settings here (Wine, another card's driver): why.
    std::string why;
};
struct Set {
    // The bit was in the profile already: the setting's value.
    uint32_t now;
    Bar bar;
};
struct Written {
    // The bit was written.
    Done done;
};
struct Failed {
    // A step failed: why, and whether it was refused for want of
    // administrator rights.
    std::string why;
    bool needs_administrator;
};
using Outcome = std::variant<NotHere, Set, Written, Failed>;

// Has the bit in this program's profile (the module's comment), saying what
// was found or done. `bar`: the command's, asked for by name.
Outcome ensure(bool bar) {
    if (vicious_gpu_hostdev_on_wine() != 0) return NotHere{"under Wine, whose driver has no settings database"};
    const auto loaded = load();
    if (const auto* why = std::get_if<std::string>(&loaded)) return NotHere{*why};
    const auto done = write(std::get<Api>(loaded), false, bar && bar_wanted());
    if (const auto* d = std::get_if<Done>(&done)) {
        if (!d->added && d->before == d->now && d->bar != Bar::Written &&
            (!cache_wanted() || (d->cache_present && d->cache_before == d->cache_now)))
            return Set{d->now, d->bar};
        return Written{*d};
    }
    const Refused& r = std::get<Refused>(done);
    return Failed{r.why, r.status == INVALID_USER_PRIVILEGE};
}

// The room NVIDIA's driver has for the code of pipelines in use; 0: no such
// driver here, or not known.
std::atomic<uint64_t> code_room{0};

std::string hex(uint32_t v) { return std::format("{:#010x}", v); }

// VICIOUS_NVPROFILE=report at start: the reads of write only, and one line
// of what a write would do.
void report() {
    if (vicious_gpu_hostdev_on_wine() != 0) return;
    const auto loaded = load();
    if (const auto* why = std::get_if<std::string>(&loaded)) {
        vicious::gpu::log(Level::Debug, TARGET,
                          std::format("NVIDIA driver profile: nothing set, no NVAPI driver settings here why={}", quoted(*why)));
        return;
    }
    const auto done = write(std::get<Api>(loaded), true, false);
    if (const auto* d = std::get_if<Done>(&done)) {
        vicious::gpu::log(
            Level::Info, TARGET,
            std::format("NVIDIA driver profile (VICIOUS_NVPROFILE=report): nothing written; this is what a write would do "
                        "setting={} bit={} profile={} value_there_now={} value_that_would_be_written={} "
                        "would_make_profile={} would_add_program_to_profile={} would_save_database={} "
                        "cache_size_there_now={} cache_size_that_would_be_written={}",
                        hex(SETTING), hex(BIT),
                        quoted(d->added ? PROFILE_TEXT : std::string_view("the driver's profile for this program's path")),
                        d->present ? hex(d->before) : std::string("absent"),
                        d->now != d->before || !d->present ? hex(d->now) : std::string("none (already set)"),
                        d->made_profile, d->added,
                        d->added || d->now != d->before || (d->cache_present ? d->cache_before : 0) != d->cache_now,
                        d->cache_present ? hex(d->cache_before) : std::string("absent"),
                        d->cache_present && d->cache_before == d->cache_now ? std::string("none (already set)")
                                                                            : hex(d->cache_now)));
    } else {
        vicious::gpu::log(Level::Warn, TARGET,
                          std::format("NVIDIA driver profile (VICIOUS_NVPROFILE=report): nothing written; the profile "
                                      "could not be read setting={} why={}",
                                      hex(SETTING), quoted(std::get<Refused>(done).why)));
    }
}

// A line on standard output, as the console takes it.
void say(const std::string& line) {
    const std::string text = line + "\n";
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!out || out == INVALID_HANDLE_VALUE) return;
    DWORD console_mode = 0;
    if (GetConsoleMode(out, &console_mode)) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
        std::wstring wide(size_t(n > 0 ? n : 0), L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), n);
        DWORD wrote = 0;
        WriteConsoleW(out, wide.data(), DWORD(wide.size()), &wrote, nullptr);
    } else {
        DWORD wrote = 0;
        WriteFile(out, text.data(), DWORD(text.size()), &wrote, nullptr);
    }
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;

extern "C" {

uint64_t vicious_gpu_nvprofile_code_room(void) { return code_room.load(std::memory_order_relaxed); }

int32_t vicious_gpu_nvprofile_ray_tracing(void) {
    static const std::optional<bool> allowed = ray_tracing_allowed();
    return allowed ? int32_t(*allowed) : -1;
}

void vicious_gpu_nvprofile_apply(void) {
    switch (mode()) {
        case Mode::Write: break;
        case Mode::Skip:
            vicious::gpu::log(
                vicious::gpu::Level::Warn, TARGET,
                std::format("NVIDIA driver profile: VICIOUS_NVPROFILE=0, nothing read or written; without this bit in the "
                            "program's profile (set by hand, by `vicious nvprofile`, or by an earlier start) the title is "
                            "reported to crash on that driver setting={} bit={}",
                            hex(SETTING), hex(BIT)));
            return;
        case Mode::Report: report(); return;
    }
    const Outcome outcome = ensure(false);
    // (A write counts from the next start on, for certain.)
    const auto* there = std::get_if<Set>(&outcome);
    if (!std::holds_alternative<NotHere>(outcome))
        code_room.store(there && (there->now & BIT) != 0 ? 1ull << 30 : 512ull << 20, std::memory_order_relaxed);
    if (const auto* o = std::get_if<NotHere>(&outcome)) {
        vicious::gpu::log(vicious::gpu::Level::Debug, TARGET,
                          std::format("NVIDIA driver profile: nothing set, no NVAPI driver settings here why={}", quoted(o->why)));
    } else if (const auto* set = std::get_if<Set>(&outcome)) {
        vicious::gpu::log(vicious::gpu::Level::Info, TARGET,
                          std::format("NVIDIA driver profile: the shader heap setting is set setting={} value={}", hex(SETTING),
                                      hex(set->now)));
    } else if (const auto* w = std::get_if<Written>(&outcome)) {
        std::string text = std::format(
            "NVIDIA driver profile: the shader heap setting (and the shader cache size, unlimited, VICIOUS_NVPROFILE_CACHE) "
            "was written for this program; the driver may have read the profile before this, the next start has it for "
            "certain setting={} before={} now={} cache_size_before={} cache_size_now={}",
            hex(SETTING), hex(w->done.before), hex(w->done.now),
            w->done.cache_present ? hex(w->done.cache_before) : std::string("not set"), hex(w->done.cache_now));
        if (w->done.added) text += " program_added_to_profile=" + quoted(PROFILE_TEXT);
        vicious::gpu::log(vicious::gpu::Level::Info, TARGET, text);
    } else if (const auto* f = std::get_if<Failed>(&outcome)) {
        if (f->needs_administrator)
            vicious::gpu::log(
                vicious::gpu::Level::Warn, TARGET,
                std::format("NVIDIA driver profile: the shader heap setting is not set, and writing it needs administrator "
                            "rights: run `vicious nvprofile` as administrator once (the launcher asks the first time, and its "
                            "NVIDIA settings button does it), or set it by hand in this program's profile (NVIDIA Profile Inspector) setting={} "
                            "bit={} why={}",
                            hex(SETTING), hex(BIT), quoted(f->why)));
        else
            vicious::gpu::log(vicious::gpu::Level::Warn, TARGET,
                              std::format("NVIDIA driver profile: the shader heap setting could not be written; set it by "
                                          "hand in this program's profile (NVIDIA Profile Inspector) setting={} bit={} why={}",
                                          hex(SETTING), hex(BIT), quoted(f->why)));
    }
}

int32_t vicious_gpu_nvprofile_command(void) {
    const auto path_or = program_path();
    const std::string path =
        std::holds_alternative<std::wstring>(path_or) ? utf8(std::get<std::wstring>(path_or)) : std::string("this program");
    const Outcome outcome = ensure(true);
    const Bar bar = std::holds_alternative<Set>(outcome)       ? std::get<Set>(outcome).bar
                    : std::holds_alternative<Written>(outcome) ? std::get<Written>(outcome).done.bar
                                                               : Bar::Left;
    if (bar == Bar::There) say("Resizable BAR: on in this program's profile already");
    if (bar == Bar::Written) say("Resizable BAR: switched on in this program's profile, counts from the next start");
    if (bar == Bar::Refused) say("Resizable BAR: the driver refused a part of it");
    if (const auto* o = std::get_if<NotHere>(&outcome)) {
        say(std::format("NVIDIA driver profile: nothing to set here ({})", o->why));
        return 3;
    }
    if (const auto* o = std::get_if<Set>(&outcome)) {
        say(std::format("NVIDIA driver profile: the shader heap setting and the shader cache size are set for {} ({} = {})",
                        path, hex(SETTING), hex(o->now)));
        return 0;
    }
    if (const auto* o = std::get_if<Written>(&outcome)) {
        const std::string profile =
            o->done.added ? std::format(" in profile \"{}\", the program added to it", PROFILE_TEXT) : std::string();
        say(std::format("NVIDIA driver profile: the shader heap setting and the shader cache size written for {}{} ({}: {} "
                        "-> {}; shader cache size {} -> {})",
                        path, profile, hex(SETTING), hex(o->done.before), hex(o->done.now),
                        o->done.cache_present ? hex(o->done.cache_before) : std::string("not set"), hex(o->done.cache_now)));
        return 0;
    }
    const Failed& f = std::get<Failed>(outcome);
    if (f.needs_administrator) {
        say(std::format("NVIDIA driver profile: writing the shader heap setting needs administrator rights ({})", f.why));
        return 2;
    }
    say(std::format("NVIDIA driver profile: the shader heap setting could not be written ({})", f.why));
    return 1;
}

}  // extern "C"
