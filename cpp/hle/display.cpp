// The display and what the system shell does for a title: HDR mode, screen
// timeout deferrals, launching URIs, screenshots.
#include <windows.h>

#include <atomic>
#include <cstring>
#include <string>
#include <vector>

#include "bridge/gpupresent.h"
#include "hle/common.h"
#include "hle/registry.h"
#include "hle/xgameruntime.h"

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "display";

// HDR mode; asked for with this interface id since 2020.
constexpr Guid kHdrProvider{0x03f0fe74, 0xfdd9, 0x4e5c, {0xb6, 0x30, 0xf9, 0x33, 0x9c, 0x47, 0xac, 0xc5}};
constexpr Guid kHdrIid{0x35f07670, 0x706e, 0x4bfb, {0x94, 0x76, 0x09, 0x07, 0x98, 0xc5, 0xeb, 0xf3}};
// Launching URIs and screen timeout deferrals; the interface id is the
// provider's.
constexpr Guid kShell{0x1b339674, 0x328d, 0x4283, {0xa2, 0x00, 0x31, 0x71, 0xf1, 0x8d, 0x36, 0x39}};
// Screenshots and clips.
constexpr Guid kCaptureProvider{0xa4f1aee2, 0x4bf1, 0x4485, {0xb0, 0x08, 0xa7, 0xc2, 0x6d, 0x52, 0xac, 0x27}};
// As the title (2026) asks for it; it calls 0x28 (take a screenshot) with
// the public API's arguments.
constexpr Guid kCaptureIid2026{0x22e672d7, 0xb4e3, 0x406c, {0xbd, 0x50, 0x8f, 0x0d, 0x25, 0x23, 0x6f, 0x9e}};

// 1: enabled, with the screen's luminance for the title's tone mapping in
// `info` (XDisplayHdrModeInfo: least, most and whole-screen most, nits),
// where the `hdr` setting asks for it and a screen is in HDR mode in Windows
// (cpp\gpu\present\hdr.cpp); else 2: disabled, and the title renders SDR.
uint32_t WINAPI try_enable_hdr(const Object*, uint32_t preference, void* info) {
    float nits[3] = {};
    if (vicious_gpu_hdr_display(nits) != 0) {
        if (info) std::memcpy(info, nits, sizeof nits);
        log(Level::Info, kTarget, "HDR mode: enabled (HDR10) preference=" + std::to_string(preference));
        return 1;
    }
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget, "HDR mode: disabled (SDR presentation) preference=" + std::to_string(preference));
    return 2;
}

// Nothing launches URIs for the title: no store, browser or console app
// exists here, and the console's are online services.
HRESULT WINAPI launch_uri(const Object*, const void*, const char* uri) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget, "URI: not launched uri=" + as_quoted(text(uri).value_or("")));
    return kNotSupported;
}

HRESULT last_error() { return HRESULT(0x80070000u | (GetLastError() & 0xffff)); }

// A deferral keeps the host display on, as on the console, through a power
// request; the handle is that request.
HRESULT WINAPI acquire_deferral(const Object*, HANDLE* out) {
    if (!out) return kInvalidArg;
    wchar_t reason[] = L"Title display deferral";
    REASON_CONTEXT context{};
    context.Version = POWER_REQUEST_CONTEXT_VERSION;
    context.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
    context.Reason.SimpleReasonString = reason;
    HANDLE request = PowerCreateRequest(&context);
    if (request == INVALID_HANDLE_VALUE) return last_error();
    if (!PowerSetRequest(request, PowerRequestDisplayRequired)) {
        const HRESULT hr = last_error();
        CloseHandle(request);  // not handed out
        return hr;
    }
    return put(out, request);
}

void WINAPI close_deferral(const Object*, HANDLE handle) {
    if (!handle) return;
    PowerClearRequest(handle, PowerRequestDisplayRequired);
    CloseHandle(handle);
}

// The photo mode's picture: the next frame shown goes into the screenshots
// folder (cpp\gpu\present\shot.cpp). The answer: the picture's id (250 bytes
// of text) and the kinds there are of it (1: SDR).
HRESULT WINAPI take_screenshot(const Object*, const void*, void* out) {
    if (!out) return kInvalidArg;
    vicious_gpu_shot_ask();
    static std::atomic<uint32_t> taken{0};
    const std::string id = "screenshot-" + std::to_string(taken.fetch_add(1) + 1);
    char text[250] = {};
    std::memcpy(text, id.data(), id.size());
    const uint16_t sdr = 1;
    std::memcpy(out, text, sizeof text);
    std::memcpy(static_cast<char*>(out) + sizeof text, &sdr, sizeof sdr);
    log(Level::Info, kTarget, "screenshot: asked for by the game");
    return S_OK;
}

template <class F>
const void* m(F* f) {
    return reinterpret_cast<const void*>(f);
}

const void* const kHdrMethods[] = {
    m(&missing_at<0>), m(&add_ref), m(&add_ref), m(&missing_at<3>),
    m(&try_enable_hdr),  // 0x20
};

const void* const kShellMethods[] = {
    m(&missing_at<0>),     m(&add_ref), m(&add_ref),
    m(&launch_uri),        // 0x18
    m(&acquire_deferral),  // 0x20
    m(&close_deferral),    // 0x28
};

const void* const kCaptureMethods[] = {
    m(&missing_at<0>),    m(&add_ref), m(&add_ref),
    m(&missing_at<3>),    // 0x18 diagnostic screenshot
    m(&missing_at<4>),    // 0x20 diagnostic clip
    m(&take_screenshot),  // 0x28
};

const Object kHdrObject{kHdrMethods, "hdr"};
const Object kShellObject{kShellMethods, "shell"};
const Object kCaptureObject{kCaptureMethods, "capture"};

}  // namespace

std::vector<vicious_hle_interface> display_interfaces() {
    return {
        {kHdrProvider, kHdrIid, &kHdrObject},
        {kShell, kShell, &kShellObject},
        {kCaptureProvider, kCaptureIid2026, &kCaptureObject},
    };
}

}  // namespace vicious::hle
