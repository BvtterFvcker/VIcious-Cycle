// The shared helpers of the graphics layer's C++ modules.
#include "gpu/common.h"
#include "gpu/clock.h"
#include "gpu/screens.h"

#include <cstdlib>
#include <cwchar>

namespace vicious::gpu {

// The switches as the process has them now: the exe and the launcher set
// theirs with SetEnvironmentVariableW once running, and getenv reads the C
// runtime's copy made at startup, which never sees them.
std::string env(const char* name) {
    const std::wstring wide(name, name + std::strlen(name));
    std::wstring value(64, L'\0');
    for (;;) {
        const DWORD got = GetEnvironmentVariableW(wide.c_str(), value.data(), DWORD(value.size()));
        if (got == 0) return std::string();  // unset, or set to nothing
        if (got < value.size()) {
            value.resize(got);
            break;
        }
        value.resize(got);  // (got counts the terminating zero)
    }
    const int n = WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), out.data(), n, nullptr, nullptr);
    // Spaces and tabs around a value are not part of it: `set X=0 && ...`
    // in a command prompt keeps the space before `&&` ("0 "), which would
    // otherwise read as neither 0 nor 1.
    const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    size_t a = 0, b = out.size();
    while (a < b && blank(out[a])) a++;
    while (b > a && blank(out[b - 1])) b--;
    if (a != 0 || b != out.size()) out = out.substr(a, b - a);
    return out;
}

bool env_set(const char* name) {
    const std::wstring wide(name, name + std::strlen(name));
    wchar_t probe[2];
    SetLastError(ERROR_SUCCESS);
    return GetEnvironmentVariableW(wide.c_str(), probe, 2) != 0 || GetLastError() != ERROR_ENVVAR_NOT_FOUND;
}

bool says_zero(std::string_view v) { return v == "0"; }

bool env_wanted(const char* name) { return env_set(name) && !says_zero(env(name)); }

void precise_sleep(uint64_t ns) {
    // One timer a thread, made the first time (Windows 10 1803 and later).
    thread_local HANDLE timer =
        CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (ns > 0 && timer) {
        LARGE_INTEGER due;
        // Relative, in 100 ns units, rounded up.
        due.QuadPart = -int64_t((ns + 99) / 100);
        if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) &&
            WaitForSingleObject(timer, INFINITE) == WAIT_OBJECT_0)
            return;
    }
    // Milliseconds, rounded up, as the standard library's fallback.
    uint64_t ms = ns / 1000000 + (ns % 1000000 != 0 ? 1 : 0);
    Sleep(DWORD(ms >= 0xFFFFFFFEull ? 0xFFFFFFFEull : ms));
}

void sleep_until(std::chrono::steady_clock::time_point at) {
    using Clock = std::chrono::steady_clock;
    constexpr auto AWAKE = std::chrono::microseconds(800);
    if (const auto left = at - Clock::now(); left > AWAKE)
        precise_sleep(uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(left - AWAKE).count()));
    while (Clock::now() < at) YieldProcessor();
}

std::vector<DISPLAYCONFIG_PATH_INFO> screen_paths() {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    // (there may be more of them than a moment ago: asked again)
    for (int i = 0; i < 4; i++) {
        UINT32 path_count = 0, mode_count = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS) return {};
        paths.resize(path_count);
        modes.resize(mode_count);
        const LONG got = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr);
        if (got == ERROR_SUCCESS) {
            paths.resize(path_count);
            return paths;
        }
        if (got != ERROR_INSUFFICIENT_BUFFER) break;
    }
    return {};
}

bool screen_shows(const DISPLAYCONFIG_PATH_INFO& path, const wchar_t* device) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
    source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof source, path.sourceInfo.adapterId, path.sourceInfo.id};
    return DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS && std::wcscmp(source.viewGdiDeviceName, device) == 0;
}

#ifdef VICIOUS_TRACY
bool tracy_fine() {
    static const bool on = env("VICIOUS_TRACY_FINE") == "1";
    return on;
}
#endif

}  // namespace vicious::gpu
