// xgameruntime.dll, the console game runtime. Titles rarely import it: a
// stub linked into the title loads it (a pseudo handle, see kernel.cpp),
// finds the *ApiImpl functions and XErrorReport by name, and initialises.
// Every runtime call then asks QueryApiImpl for its area's object (provider
// and interface ids), calls one method on it and releases it. An area we
// lack fails its query, and the call returns that failure untouched. The
// interface id changes whenever an area's method table does, so each object
// answers only the ids whose slots we know.
#include "hle/xgameruntime.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <vector>

#include "hle/common.h"
#include "hle/registry.h"

namespace vicious::hle {

std::string guid_text(const Guid& g) {
    char s[40];
    std::snprintf(s, sizeof s, "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", unsigned(g.data1),
                  unsigned(g.data2), unsigned(g.data3), g.data4[0], g.data4[1], g.data4[2], g.data4[3], g.data4[4],
                  g.data4[5], g.data4[6], g.data4[7]);
    return s;
}

uint32_t __stdcall add_ref(const Object*) { return 1; }

HRESULT missing(const Object* self, size_t slot) {
    log(Level::Warn, "xgameruntime",
        "runtime: method not implemented area=" + as_quoted(self->area) + " slot=" + hex(slot * 8));
    return kNotImpl;
}

HRESULT put_string(std::string_view text, size_t size, char* buffer, size_t* used) {
    const size_t len = text.size() + 1;
    if (!buffer || size < len) return kNotSufficientBuffer;
    std::memcpy(buffer, text.data(), text.size());
    buffer[text.size()] = 0;
    if (used) *used = len;
    return kOk;
}

std::optional<std::string> text(const char* s) {
    if (!s) return std::nullopt;
    return narrow(s);
}

uint64_t token() {
    static std::atomic<uint64_t> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}

namespace {

constexpr std::string_view kTarget = "xgameruntime";

// A pointer as the log writes one: 0x and its hex digits.
std::string pointer(const void* p) { return hex(reinterpret_cast<uintptr_t>(p)); }

HRESULT WINAPI runtime_initialize() {
    log(Level::Debug, kTarget, "XGameRuntimeInitialize: called");
    return kOk;
}

void WINAPI runtime_uninitialize() { log(Level::Debug, kTarget, "XGameRuntimeUninitialize: called"); }

// The arguments name the title's build of the stub; nothing checks them.
HRESULT WINAPI initialize_api(uint64_t version, uint64_t build) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget,
            "InitializeApiImpl: called version=" + std::to_string(version) + " build=" + std::to_string(build));
    return kOk;
}

HRESULT WINAPI initialize_api_ex(uint64_t version, uint64_t build, uint64_t flags) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget,
            "InitializeApiImplEx: called version=" + std::to_string(version) + " build=" + std::to_string(build) +
                " flags=" + std::to_string(flags));
    return kOk;
}

// The stub takes this one when it exists: the same three values and the
// title's initialisation options, null unless the title initialises with
// options (ours does not).
HRESULT WINAPI initialize_api_ex2(uint64_t version, uint64_t build, uint64_t flags, const void* options) {
    if (enabled(Level::Debug, kTarget))
        log(Level::Debug, kTarget,
            "InitializeApiImplEx2: called version=" + std::to_string(version) + " build=" + std::to_string(build) +
                " flags=" + std::to_string(flags) + " options=" + pointer(options));
    return kOk;
}

void WINAPI uninitialize_api() { log(Level::Debug, kTarget, "UninitializeApiImpl: called"); }

// Each call site once, with the debug lines of a diagnostics build: which
// of the title's code uses which area, and when.
void note_call_site(const Guid& provider, const Guid& iid) {
    if (!vicious_hle_debug_call_sites()) return;
    static std::mutex lock;
    static std::vector<std::string> seen;
    std::string from = callers();
    std::lock_guard guard(lock);
    for (const auto& s : seen)
        if (s == from) return;
    log(Level::Debug, kTarget,
        "runtime: QueryApiImpl from a new call site provider=" + guid_text(provider) + " iid=" + guid_text(iid) +
            " from=" + from);
    seen.push_back(std::move(from));
}

// Our object for a (provider, interface id) we serve; any other pair fails,
// logged once.
HRESULT WINAPI query_api(const Guid* provider, const Guid* iid, void** out) {
    if (!provider || !iid) return kNotSupported;
    note_call_site(*provider, *iid);
    for (const auto& area : areas())
        for (const auto& row : area)
            if (row.provider == *provider && row.iid == *iid && out) {
                *out = const_cast<void*>(row.object);
                return kOk;
            }
    static std::mutex lock;
    static std::vector<std::pair<Guid, Guid>> queried;
    std::lock_guard guard(lock);
    for (const auto& [p, i] : queried)
        if (p == *provider && i == *iid) return kNotSupported;
    queried.emplace_back(*provider, *iid);
    log(Level::Warn, kTarget,
        "runtime: API area not implemented provider=" + guid_text(*provider) + " iid=" + guid_text(*iid));
    return kNotSupported;
}

void WINAPI error_report(HRESULT hr, const char* message) {
    log(Level::Warn, kTarget,
        "XErrorReport: the title reports an error hr=" + hex_padded(uint32_t(hr), 8) +
            " message=" + (message ? narrow(message) : std::string()));
}

}  // namespace

const Module& xgameruntime_module() {
    static const Module m{
        "xgameruntime",
        {"xgameruntime.dll"},
        {
            exported("XGameRuntimeInitialize", runtime_initialize),
            exported("XGameRuntimeUninitialize", runtime_uninitialize),
            exported("InitializeApiImpl", initialize_api),
            exported("InitializeApiImplEx", initialize_api_ex),
            exported("InitializeApiImplEx2", initialize_api_ex2),
            exported("UninitializeApiImpl", uninitialize_api),
            exported("QueryApiImpl", query_api),
            exported("XErrorReport", error_report),
        },
    };
    return m;
}

}  // namespace vicious::hle
