// Media Foundation is the host's (mfplat.dll passes through), except for the
// source resolver: the host's would fetch http, rtsp and other URLs over the
// network, past the net module. Titles get a proxy that opens local files
// only, with paths on our virtual drives rewritten to their host folders,
// and forwards everything else to the host's resolver.
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <variant>

#include "hle/common.h"
#include "hle/files.h"
#include "hle/registry.h"

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "media";

constexpr int32_t E_NOINTERFACE_ = int32_t(0x80004002u);
constexpr int32_t E_POINTER_ = int32_t(0x80004003u);
// What Media Foundation answers for a URL scheme it has no handler for.
constexpr int32_t kUnsupportedScheme = int32_t(0xC00D36C3u);

constexpr GUID kIidUnknown = {0x00000000, 0x0000, 0x0000, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};
constexpr GUID kIidResolver = {0xFBE5A32D, 0xA497, 0x4B61, {0xBB, 0x85, 0x97, 0xB1, 0xA8, 0x48, 0xA6, 0xE3}};

// ---- The URL rule ----

bool is_drive(std::string_view s) {
    return s.size() >= 2 && ((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z')) && s[1] == ':';
}

// Up to the first slash or backslash.
std::string host_of(std::string_view rest) {
    const size_t at = rest.find_first_of("/\\");
    return std::string(rest.substr(0, at));
}

std::wstring with_nul(std::wstring_view s) { return std::wstring(s) + L'\0'; }

std::string percent_decode(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    const auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < s.size();) {
        // Two hex digits, or '+' and one (a radix parse takes a sign).
        if (s[i] == '%' && i + 3 <= s.size()) {
            const int h = s[i + 1] == '+' ? 0 : digit(s[i + 1]), l = digit(s[i + 2]);
            if (h >= 0 && l >= 0) {
                out += char(h * 16 + l);
                i += 3;
                continue;
            }
        }
        out += s[i++];
    }
    // Invalid UTF-8 becomes U+FFFD, as a lossy read makes it.
    return narrow(out.c_str());
}

using Refusal = std::pair<std::string, std::string>;  // scheme, host

// Where a resolver may read `url` from: the NUL-terminated string to hand to
// the host, or the scheme and host of anything that is not a local file.
std::variant<std::wstring, Refusal> local(std::wstring_view url) {
    const std::string text = utf8(url);
    std::string path;
    if (text.starts_with("\\\\?\\")) {
        std::string_view rest = std::string_view(text).substr(4);
        if (!is_drive(rest)) {
            while (rest.starts_with("UNC\\")) rest.remove_prefix(4);
            return Refusal{"unc", host_of(rest)};
        }
        path = text;
    } else if (text.starts_with("\\\\") || text.starts_with("//")) {
        return Refusal{"unc", host_of(std::string_view(text).substr(2))};
    } else if (is_drive(text)) {
        path = text;
    } else {
        const size_t colon = text.find(':');
        bool scheme_ok = colon != std::string::npos && colon > 1;
        for (size_t i = 0; scheme_ok && i < colon; ++i) {
            const char c = text[i];
            scheme_ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '+' ||
                        c == '-' || c == '.';
        }
        if (!scheme_ok) return with_nul(url);  // a relative path
        const std::string scheme = core::lower(std::string_view(text).substr(0, colon));
        const std::string_view rest = std::string_view(text).substr(colon + 1);
        const bool has_authority = rest.starts_with("//");
        const std::string_view authority = has_authority ? rest.substr(2) : std::string_view();
        if (scheme != "file") return Refusal{scheme, has_authority ? host_of(authority) : std::string()};
        std::string_view p = rest;
        if (has_authority) {
            const std::string host = host_of(authority);
            if (!host.empty() && !equal_ignoring_ascii_case(host, "localhost")) return Refusal{scheme, host};
            p = authority.substr(host.size());
        }
        while (!p.empty() && (p.front() == '/' || p.front() == '\\')) p.remove_prefix(1);
        path = percent_decode(p);
        for (char& c : path)
            if (c == '/') c = '\\';
        // A local file without a drive: the host resolves it as is.
        if (!is_drive(path)) return with_nul(url);
    }
    const std::wstring wide = utf16(path);
    if (auto host = files::translate(wide)) return std::move(*host);
    return with_nul(wide);
}

// The URL to give the host, or the refusal (logged once per scheme and
// host).
std::variant<std::wstring, int32_t> checked(const wchar_t* url) {
    if (!url) return E_POINTER_;
    auto r = local(std::wstring_view(url));
    if (auto* ok = std::get_if<std::wstring>(&r)) return std::move(*ok);
    const Refusal& refusal = std::get<Refusal>(r);
    static std::mutex lock;
    static std::set<Refusal> refused;
    bool first;
    {
        std::lock_guard g(lock);
        first = refused.insert(refusal).second;
    }
    if (first)
        log(Level::Warn, kTarget,
            "media: refused a URL that is not a local file scheme=" + as_quoted(refusal.first) +
                " host=" + as_quoted(refusal.second));
    return kUnsupportedScheme;
}

// ---- The proxy resolver ----

using Unknown = void*;

// The host's resolver, called through its method table.
struct Host {
    const uintptr_t* vtable;
};

// Method `n` of the host object, typed by the caller.
template <class F>
F method(Host* h, size_t n) {
    return reinterpret_cast<F>(h->vtable[n]);
}

struct Resolver {
    const void* const* vtable;
    Host* host;
    std::atomic<uint32_t> refs;
};

uint32_t WINAPI add_ref(Resolver* self) { return self->refs.fetch_add(1, std::memory_order_relaxed) + 1; }

uint32_t WINAPI release(Resolver* self) {
    const uint32_t left = self->refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (left == 0) {
        // This was the last reference, to the proxy and to the host object
        // it holds.
        Host* host = self->host;
        delete self;
        method<uint32_t(WINAPI*)(Host*)>(host, 2)(host);  // Release
    }
    return left;
}

// Only the resolver's own interfaces: anything else could hand out the host
// object unguarded.
int32_t WINAPI query_interface(Resolver* self, const GUID* iid, void** out) {
    if (!iid || !out) return E_POINTER_;
    const bool found = !std::memcmp(iid, &kIidUnknown, sizeof(GUID)) || !std::memcmp(iid, &kIidResolver, sizeof(GUID));
    *out = found ? self : nullptr;
    if (!found) return E_NOINTERFACE_;
    add_ref(self);
    return 0;
}

int32_t WINAPI create_from_url(Resolver* self, const wchar_t* url, uint32_t flags, Unknown props, uint32_t* kind,
                               Unknown* object) {
    auto r = checked(url);
    if (auto* error = std::get_if<int32_t>(&r)) {
        if (object) *object = nullptr;
        return *error;
    }
    using F = int32_t(WINAPI*)(Host*, const wchar_t*, uint32_t, Unknown, uint32_t*, Unknown*);
    return method<F>(self->host, 3)(self->host, std::get<std::wstring>(r).c_str(), flags, props, kind, object);
}

int32_t WINAPI create_from_stream(Resolver* self, Unknown stream, const wchar_t* url, uint32_t flags, Unknown props,
                                  uint32_t* kind, Unknown* object) {
    // The URL is only a hint for picking a handler.
    using F = int32_t(WINAPI*)(Host*, Unknown, const wchar_t*, uint32_t, Unknown, uint32_t*, Unknown*);
    return method<F>(self->host, 4)(self->host, stream, url, flags, props, kind, object);
}

int32_t WINAPI begin_from_url(Resolver* self, const wchar_t* url, uint32_t flags, Unknown props, Unknown* cookie,
                              Unknown callback, Unknown state) {
    auto r = checked(url);
    if (auto* error = std::get_if<int32_t>(&r)) return *error;
    using F = int32_t(WINAPI*)(Host*, const wchar_t*, uint32_t, Unknown, Unknown*, Unknown, Unknown);
    return method<F>(self->host, 5)(self->host, std::get<std::wstring>(r).c_str(), flags, props, cookie, callback, state);
}

int32_t WINAPI end_from_url(Resolver* self, Unknown result, uint32_t* kind, Unknown* object) {
    using F = int32_t(WINAPI*)(Host*, Unknown, uint32_t*, Unknown*);
    return method<F>(self->host, 6)(self->host, result, kind, object);
}

int32_t WINAPI begin_from_stream(Resolver* self, Unknown stream, const wchar_t* url, uint32_t flags, Unknown props,
                                 Unknown* cookie, Unknown callback, Unknown state) {
    using F = int32_t(WINAPI*)(Host*, Unknown, const wchar_t*, uint32_t, Unknown, Unknown*, Unknown, Unknown);
    return method<F>(self->host, 7)(self->host, stream, url, flags, props, cookie, callback, state);
}

int32_t WINAPI end_from_stream(Resolver* self, Unknown result, uint32_t* kind, Unknown* object) {
    using F = int32_t(WINAPI*)(Host*, Unknown, uint32_t*, Unknown*);
    return method<F>(self->host, 8)(self->host, result, kind, object);
}

int32_t WINAPI cancel(Resolver* self, Unknown cookie) {
    using F = int32_t(WINAPI*)(Host*, Unknown);
    return method<F>(self->host, 9)(self->host, cookie);
}

const void* const kMethods[10] = {
    reinterpret_cast<const void*>(query_interface),    reinterpret_cast<const void*>(add_ref),
    reinterpret_cast<const void*>(release),            reinterpret_cast<const void*>(create_from_url),
    reinterpret_cast<const void*>(create_from_stream), reinterpret_cast<const void*>(begin_from_url),
    reinterpret_cast<const void*>(end_from_url),       reinterpret_cast<const void*>(begin_from_stream),
    reinterpret_cast<const void*>(end_from_stream),    reinterpret_cast<const void*>(cancel),
};

// The host's resolver behind our proxy.
int32_t WINAPI MFCreateSourceResolver(Resolver** out) {
    if (!out) return E_POINTER_;
    using Create = int32_t(WINAPI*)(Host**);
    static const Create create = reinterpret_cast<Create>(
        vicious_hle_host_function("mfplat.dll", 10, "MFCreateSourceResolver", 22, 0));
    if (!create) return kUnsupportedScheme;
    Host* host = nullptr;
    const int32_t hr = create(&host);
    if (hr < 0 || !host) return hr;
    *out = new Resolver{kMethods, host, {1}};
    return 0;
}

}  // namespace

// For the test: the URL a resolver hands the host (NUL-terminated), or the
// refusal's HRESULT.
std::variant<std::wstring, int32_t> media_checked_url(const wchar_t* url) { return checked(url); }

const Module& media_module() {
    static const Module m{"media", {"mfplat.dll"}, {exported("MFCreateSourceResolver", MFCreateSourceResolver)}};
    return m;
}

}  // namespace vicious::hle
