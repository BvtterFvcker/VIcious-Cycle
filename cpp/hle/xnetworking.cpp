// XNetworking as an offline console answers it: the network stack is up
// (titles wait for that before anything else) but reaches nothing, the
// connectivity hint never changes, and the title's security allow list,
// which comes from the service, cannot be fetched.
#include <windows.h>

#include <string>
#include <vector>

#include "hle/common.h"
#include "hle/registry.h"
#include "hle/xasync.h"
#include "hle/xgameruntime.h"

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "xnetworking";

constexpr Guid kProvider{0x37e56907, 0x2f10, 0x41e8, {0xb7, 0x2f, 0x36, 0xed, 0xb1, 0x85, 0x33, 0x1a}};
// As the title (2026) asks for it; the slots it calls (0x18-0x88) take the
// same arguments as under the provider's own id (older titles).
constexpr Guid kIid2026{0xbf2346b2, 0x39af, 0x4658, {0xb5, 0xea, 0x44, 0x71, 0x3c, 0x7e, 0x83, 0xb3}};

// HRESULT_FROM_WIN32(ERROR_NETWORK_UNREACHABLE): what needs the service.
constexpr HRESULT kUnreachable = int32_t(0x800704CFu);

// The documented default for the preferred local UDP multiplayer port.
constexpr uint16_t kUdpPort = 3074;

// XNetworkingConnectivityHint: level, cost, interface type, then four flags.
struct ConnectivityHint {
    uint32_t level;
    uint32_t cost;
    uint32_t interface_type;
    bool initialized;
    bool approaching_data_limit;
    bool over_data_limit;
    bool roaming;
};
static_assert(sizeof(ConnectivityHint) == 16);

// Initialized, no connectivity (level 1), cost unknown (0).
constexpr ConnectivityHint kOffline{1, 0, 0, true, false, false, false};

HRESULT WINAPI udp_port(const Object*, uint16_t* out) { return put(out, kUdpPort); }

// Tells our calls apart from other calls on the same block.
const uint8_t kPort = 0;
const uint8_t kSecurity = 0;

HRESULT WINAPI udp_port_async(const Object*, void* block) {
    return xasync::finished(block, &kPort, kOk, &kUdpPort, sizeof kUdpPort);
}
HRESULT WINAPI udp_port_result(const Object*, void* block, uint16_t* out) { return xasync::result(block, &kPort, out); }

// The allow list comes from the service: unreachable offline.
HRESULT WINAPI security_info_async(const Object*, const char* url, void* block) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget, "security information: offline url=" + as_quoted(text(url).value_or("")));
    return xasync::finished(block, &kSecurity, kUnreachable);
}
HRESULT WINAPI security_info_size(const Object*, xasync::AsyncBlock* block, size_t* out) {
    return xasync::get_result_size(block, out);
}
HRESULT WINAPI security_info_result(const Object*, void* block, size_t size, size_t* used, uint8_t* buffer,
                                    const void**) {
    return xasync::get_result(block, &kSecurity, size, buffer, used);
}

// No security information can exist offline, so no certificate passes.
HRESULT WINAPI verify_certificate(const Object*, void*, const void*) { return kUnreachable; }

HRESULT WINAPI connectivity_hint(const Object*, ConnectivityHint* out) { return put(out, kOffline); }

// The hint never changes offline, so the callback never runs.
HRESULT WINAPI register_callback(const Object*, const void*, void*, const void*, uint64_t* out) {
    return put(out, token());
}
bool WINAPI unregister_callback(const Object*, uint64_t, bool) { return true; }

template <class F>
const void* m(F* f) {
    return reinterpret_cast<const void*>(f);
}

const void* const kMethods[] = {
    m(&missing_at<0>),
    m(&add_ref),
    m(&add_ref),
    m(&udp_port),              // 0x18
    m(&udp_port_async),        // 0x20
    m(&udp_port_result),       // 0x28
    m(&missing_at<6>),         // 0x30 port changed
    m(&missing_at<7>),         // 0x38
    m(&security_info_async),   // 0x40
    m(&security_info_size),    // 0x48
    m(&security_info_result),  // 0x50
    m(&missing_at<11>),        // 0x58 the same for UTF-16 URLs
    m(&missing_at<12>),        // 0x60
    m(&missing_at<13>),        // 0x68
    m(&verify_certificate),    // 0x70
    m(&connectivity_hint),     // 0x78
    m(&register_callback),     // 0x80 hint changed (never)
    m(&unregister_callback),   // 0x88
};
static_assert(sizeof kMethods / sizeof *kMethods == 18);
const Object kObject{kMethods, "networking"};

}  // namespace

std::vector<vicious_hle_interface> xnetworking_interfaces() {
    return {{kProvider, kProvider, &kObject}, {kProvider, kIid2026, &kObject}};
}

}  // namespace vicious::hle
