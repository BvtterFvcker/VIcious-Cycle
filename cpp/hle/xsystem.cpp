// The console's identity and sandbox, and how analytics describe the
// device: fixed values for one offline retail console of the model the
// player chose. Also the device type, which is no runtime call: code linked
// into the title reads ConsoleMode from the OEM registry key and takes a
// missing value for a PC.
#include <windows.h>

#include "hle/common.h"
#include "hle/registry.h"
#include "hle/xgameruntime.h"
#include "hle/gpuside.h"

namespace vicious::hle {
namespace {

constexpr Guid kProvider{0xe349bd1a, 0xfc20, 0x4e40, {0xb9, 0x9c, 0x41, 0x78, 0xcc, 0x6b, 0x40, 0x9f}};
// The table an older title (2022) asks for; it ended before the device id.
constexpr Guid kIid{0x6fd71f09, 0x7513, 0x49f0, {0x89, 0xbc, 0xbf, 0xaf, 0x5d, 0xf6, 0xf8, 0x52}};
// The table our title asks for: the same three slots, the same arguments.
constexpr Guid kIid2026{0x1861cf2e, 0xe18b, 0x4834, {0xa9, 0xf5, 0xb4, 0xa4, 0xe6, 0xef, 0xb4, 0xcf}};
// Analytics; its interface id is its provider's.
constexpr Guid kAnalytics{0xb884675d, 0xb738, 0x4a9c, {0x81, 0x5d, 0x9a, 0x9a, 0x1e, 0x0c, 0x6c, 0x9b}};

// 38 characters.
constexpr std::string_view kConsoleId = "00000000000000000000000000000000000001";
constexpr std::string_view kSandbox = "RETAIL";
// 32 bytes in base64: 44 characters.
constexpr std::string_view kDeviceId = "VkljdG9yeSBvZmZsaW5lIGRldmljZSBpZGVudGl0eSE=";

bool series_s() { return gpu::series_s(); }
const char* console_name() { return series_s() ? "Xbox Series S" : "Xbox Series X"; }

HRESULT WINAPI console_id(const Object*, size_t size, char* buffer, size_t* used) {
    return put_string(kConsoleId, size, buffer, used);
}
HRESULT WINAPI sandbox_id(const Object*, size_t size, char* buffer, size_t* used) {
    return put_string(kSandbox, size, buffer, used);
}
// The device id this title sees; each title sees its own.
HRESULT WINAPI device_id(const Object*, size_t size, char* buffer, size_t* used) {
    return put_string(kDeviceId, size, buffer, used);
}

struct Version {
    uint16_t major, minor, build, revision;
};
struct AnalyticsInfo {
    Version os, hosting_os;
    char family[64];  // NUL-terminated
    char form[64];
};

// A struct this size is returned through the caller's buffer, whose address
// is also the return value.
AnalyticsInfo* WINAPI analytics_info(const Object*, AnalyticsInfo* out) {
    AnalyticsInfo info{};
    info.os = info.hosting_os = Version{10, 0, 22000, 0};
    std::memcpy(info.family, "Xbox", 5);
    std::memcpy(info.form, console_name(), std::strlen(console_name()) + 1);
    *out = info;
    return out;
}

const void* const kSystemMethods[] = {
    reinterpret_cast<const void*>(&missing_at<0>),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&console_id),  // 0x18, the older table's; no title seen calls it
    reinterpret_cast<const void*>(&sandbox_id),  // 0x20
    reinterpret_cast<const void*>(&device_id),   // 0x28
};
const void* const kAnalyticsMethods[] = {
    reinterpret_cast<const void*>(&missing_at<0>),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&analytics_info),  // 0x18
};
const Object kSystem{kSystemMethods, "system"};
const Object kAnalyticsObject{kAnalyticsMethods, "analytics"};

// ---- The device type --------------------------------------------------

using Key = HKEY;
const Key kLocalMachine = reinterpret_cast<Key>(uintptr_t(0xffffffff80000002ull));
constexpr std::string_view kKey = "Software\\Microsoft\\Windows NT\\CurrentVersion\\OEM";
constexpr std::string_view kValue = "ConsoleMode";
constexpr LONG kSuccess = 0, kFileNotFound = 2, kInvalidParameter = 87, kMoreData = 234;
constexpr DWORD kDword = 4;

// Stands for our key; never a host handle value.
const uint8_t g_oem = 0;
Key oem() { return reinterpret_cast<Key>(const_cast<uint8_t*>(&g_oem)); }

// The title's model as its code maps it to a device type.
uint32_t console_mode() { return series_s() ? 0x60 : 0x64; }

bool is(const wchar_t* text, std::string_view expected) {
    return text && equal_ignoring_ascii_case(wide(text), expected);
}

// Opens our key for its path; it has no subkeys. None: not ours, the host's.
std::optional<LONG> open(Key root, const wchar_t* sub, Key* out) {
    if (root == oem()) return kFileNotFound;
    if (root == kLocalMachine && is(sub, kKey) && out) {
        *out = oem();
        return kSuccess;
    }
    return std::nullopt;
}

// The titles import only these registry functions, so no other call can
// hand the host our key.
LONG WINAPI reg_open_key(Key root, const wchar_t* sub, Key* out) {
    if (const auto r = open(root, sub, out)) return *r;
    static const auto f = host<LONG(WINAPI*)(Key, const wchar_t*, Key*)>("advapi32.dll", "RegOpenKeyW");
    return f(root, sub, out);
}

LONG WINAPI reg_open_key_ex(Key root, const wchar_t* sub, DWORD options, REGSAM access, Key* out) {
    if (const auto r = open(root, sub, out)) return *r;
    static const auto f =
        host<LONG(WINAPI*)(Key, const wchar_t*, DWORD, REGSAM, Key*)>("advapi32.dll", "RegOpenKeyExW");
    return f(root, sub, options, access, out);
}

LONG WINAPI reg_query_value_ex(Key key, const wchar_t* name, DWORD* reserved, DWORD* kind, BYTE* data,
                               DWORD* size) {
    if (key != oem()) {
        static const auto f = host<LONG(WINAPI*)(Key, const wchar_t*, DWORD*, DWORD*, BYTE*, DWORD*)>(
            "advapi32.dll", "RegQueryValueExW");
        return f(key, name, reserved, kind, data, size);
    }
    if (!is(name, kValue)) return kFileNotFound;
    if (data && !size) return kInvalidParameter;
    if (kind) *kind = kDword;
    if (!size) return kSuccess;
    const DWORD room = *size;
    *size = 4;
    if (!data) return kSuccess;
    if (room < 4) return kMoreData;
    const uint32_t mode = console_mode();
    std::memcpy(data, &mode, 4);
    if (enabled(Level::Debug, "device_type"))
        log(Level::Debug, "device_type", std::string("device type: read console=") + as_quoted(console_name()));
    return kSuccess;
}

LONG WINAPI reg_close_key(Key key) {
    if (key == oem()) return kSuccess;
    static const auto f = host<LONG(WINAPI*)(Key)>("advapi32.dll", "RegCloseKey");
    return f(key);
}

}  // namespace

std::vector<vicious_hle_interface> xsystem_interfaces() {
    return {
        {kProvider, kIid, &kSystem},
        {kProvider, kIid2026, &kSystem},
        {kAnalytics, kAnalytics, &kAnalyticsObject},
    };
}

const Module& device_type_module() {
    static const Module m{
        "device type",
        {"advapi32.dll", "api-ms-win-core-registry-*"},
        {
            exported("RegOpenKeyW", reg_open_key),
            exported("RegOpenKeyExW", reg_open_key_ex),
            exported("RegQueryValueExW", reg_query_value_ex),
            exported("RegCloseKey", reg_close_key),
        },
    };
    return m;
}

}  // namespace vicious::hle
