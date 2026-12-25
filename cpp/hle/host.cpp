// Pass-through to the host's own implementation of shared APIs.
//
// Console titles link mostly against Windows API sets that behave the same
// on PC; passing those through lets bring-up focus on what differs.
// Anything whose meaning differs on console (memory, files, threads) is
// overridden by a module of the table, which always wins over the host.
#include <windows.h>

#include <mutex>
#include <string>
#include <unordered_map>

#include "hle/common.h"

namespace vicious::hle {
namespace {

constexpr const char* kDefaultAllow[] = {
    "api-ms-win-core-*",
    "api-ms-win-eventing-*",
    "api-ms-win-security-*",
    "api-ms-win-crt-*",
    "kernel32.dll",
    "kernelbase.dll",
    "ntdll.dll",
    "ucrtbase.dll",
    "vcruntime140*",
    "msvcp140*",
    // Off-machine traffic is refused by the network module.
    "ws2_32.dll",
    "bcrypt.dll",
    "crypt32.dll",
    "ncrypt.dll",
    "winhttp.dll",
    "sspicli.dll",
    "cabinet.dll",
    "avrt.dll",
    // Window, message and shell APIs: the host's desktop window stands in
    // for the console's single core window.
    "ext-ms-win-rtcore-ntuser-*",
    "api-ms-win-shcore-*",
    "msvcp_win.dll",
    "ole32.dll",
    "advapi32.dll",
    "iphlpapi.dll",
    // The title's crash handler writes minidumps with it (loaded by name).
    "dbghelp.dll",
    // The same APIs as the console's (XAudio2 ordinal 1 is XAudio2Create on
    // both); Media Foundation reads local media files.
    "xaudio2_9.dll",
    "mfplat.dll",
    "mfreadwrite.dll",
};

// Module handles by lower-case DLL name.
std::mutex g_lock;
std::unordered_map<std::string, HMODULE>& modules() {
    static std::unordered_map<std::string, HMODULE> m;
    return m;
}

HMODULE module(std::string_view dll) {
    const std::string key = core::lower(dll);
    std::lock_guard lock(g_lock);
    if (auto it = modules().find(key); it != modules().end()) return it->second;
    if (key.find('\0') != std::string::npos) return nullptr;
    // System32 only: never a same-named DLL from the current folder or PATH.
    HMODULE handle = LoadLibraryExA(key.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!handle) return nullptr;
    return modules().emplace(key, handle).first->second;
}

}  // namespace

bool default_allows(std::string_view dll) {
    const std::string lower = core::lower(dll);
    for (const char* p : kDefaultAllow)
        if (matches(p, lower)) return true;
    return false;
}

}  // namespace vicious::hle

using namespace vicious::hle;

extern "C" {

int32_t vicious_hle_host_allows(const char* const* patterns, const size_t* lens, size_t count, const char* dll,
                                size_t dll_len) {
    const std::string lower = vicious::core::lower({dll, dll_len});
    if (!patterns) return default_allows(lower) ? 1 : 0;
    for (size_t i = 0; i < count; ++i)
        if (matches({patterns[i], lens[i]}, lower)) return 1;
    return 0;
}

size_t vicious_hle_host_default(const char** out, size_t* lens, size_t room) {
    constexpr size_t n = sizeof kDefaultAllow / sizeof kDefaultAllow[0];
    for (size_t i = 0; i < n && i < room; ++i) {
        out[i] = kDefaultAllow[i];
        lens[i] = std::char_traits<char>::length(kDefaultAllow[i]);
    }
    return n;
}

uintptr_t vicious_hle_host_function(const char* dll, size_t dll_len, const char* name, size_t name_len,
                                    uint16_t ordinal) {
    HMODULE m = module({dll, dll_len});
    if (!m) return 0;
    FARPROC proc;
    if (name) {
        const std::string n(name, name_len);
        if (n.find('\0') != std::string::npos) return 0;
        proc = GetProcAddress(m, n.c_str());
    } else {
        proc = GetProcAddress(m, MAKEINTRESOURCEA(ordinal));
    }
    return reinterpret_cast<uintptr_t>(proc);
}

}  // extern "C"
