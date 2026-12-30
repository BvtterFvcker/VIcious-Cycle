// The translator's switches from the process environment (env.h).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "shader/emit/env.h"

namespace vicious::shader::emit {

// The exe and the parts set their switches with SetEnvironmentVariableW once
// running; getenv reads the C runtime's copy, made at startup, which never
// sees them.
std::optional<std::wstring> env_wide(const wchar_t* name) {
    std::wstring value(64, L'\0');
    for (;;) {
        SetLastError(ERROR_SUCCESS);
        const DWORD got = GetEnvironmentVariableW(name, value.data(), DWORD(value.size()));
        if (got == 0) {
            if (GetLastError() == ERROR_ENVVAR_NOT_FOUND) return std::nullopt;
            return std::wstring();
        }
        if (got < value.size()) {
            value.resize(got);
            return value;
        }
        value.resize(got);  // (got counts the terminating zero)
    }
}

std::optional<std::string> env_var(const char* name) {
    const std::wstring wide_name(name, name + std::char_traits<char>::length(name));
    const auto value = env_wide(wide_name.c_str());
    if (!value) return std::nullopt;
    if (value->empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, value->data(), int(value->size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, value->data(), int(value->size()), out.data(), n, nullptr, nullptr);
    return out;
}

// ---- the switches (env.h)

uint32_t mirror_level() {
    static const uint32_t level = [] {
        const auto v = env_var("VICIOUS_MIRROR_LEVEL");
        return v && v->size() == 1 && (*v)[0] >= '0' && (*v)[0] <= '3' ? uint32_t((*v)[0] - '0') : 2u;
    }();
    return level;
}

bool cascades_unpaired_on() {
    static const bool on = switch_on("VICIOUS_CASCADES_UNPAIRED");
    return on;
}

bool ordered_zeros_on() {
    static const bool on = switch_on("VICIOUS_ORDERED_ZEROS");
    return on;
}

bool half_sum_partial_on() {
    static const bool on = switch_on("VICIOUS_HALF_SUM_PARTIAL");
    return on;
}

bool long_noise_on() {
    static const bool on = switch_set("VICIOUS_LONG_NOISE");
    return on;
}

}  // namespace vicious::shader::emit
