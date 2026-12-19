// Which kernels run in this process: the processor's answer and the
// switches (VICIOUS_SIMD, VICIOUS_SIMD_MEMORY, VICIOUS_SIMD_AUDIO,
// VICIOUS_SIMD_FMA, VICIOUS_SIMD_VERIFY; cpu.cpp's vicious_simd_read), read
// once. What could not be had as asked is warned of; the choice is logged.
#include <windows.h>

#include <format>
#include <string>
#include <string_view>

#include "bridge/simd.h"
#include "core/log.h"

namespace {

constexpr std::string_view TARGET = "vicious_simd::dispatch";

// A switch's value as the process has it (UTF-8); false when unset.
bool env(const wchar_t* name, std::string& out) {
    out.clear();
    SetLastError(ERROR_SUCCESS);
    DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (n == 0) return GetLastError() != ERROR_ENVVAR_NOT_FOUND;
    std::wstring w(n, L'\0');
    n = GetEnvironmentVariableW(name, w.data(), n);
    w.resize(n);
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    if (bytes > 0) {
        out.assign(size_t(bytes), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), out.data(), bytes, nullptr, nullptr);
    }
    return true;
}

std::string_view trimmed(std::string_view s) {
    const auto ws = " \t\n\r\f\v";
    const size_t first = s.find_first_not_of(ws);
    if (first == std::string_view::npos) return {};
    return s.substr(first, s.find_last_not_of(ws) - first + 1);
}

// The extensions present, by name ("none" without any).
std::string names(const vicious_simd_cpu_t& c) {
    const std::pair<std::string_view, uint8_t> all[] = {
        {"avx", c.avx},   {"avx2", c.avx2},     {"fma", c.fma},   {"bmi1", c.bmi1},
        {"bmi2", c.bmi2}, {"popcnt", c.popcnt}, {"erms", c.erms},
    };
    std::string out;
    for (const auto& [name, on] : all) {
        if (!on) continue;
        if (!out.empty()) out += ' ';
        out += name;
    }
    return out.empty() ? std::string("none") : out;
}

std::string_view mode_name(uint8_t asked) {
    switch (asked) {
        case 1: return "Baseline";
        case 2: return "Avx2";
        default: return "Auto";
    }
}

std::string_view yes(uint8_t v) { return v ? "true" : "false"; }

void line(int32_t level, std::string_view text) {
    vicious::core::log_line(vicious::core::Area::Full, level, TARGET, text);
}

vicious_simd_config_t read_once() {
    vicious_simd_cpu_t cpu{};
    vicious_simd_cpu(&cpu);
    static const wchar_t* const NAMES[5] = {L"VICIOUS_SIMD", L"VICIOUS_SIMD_MEMORY", L"VICIOUS_SIMD_AUDIO",
                                            L"VICIOUS_SIMD_FMA", L"VICIOUS_SIMD_VERIFY"};
    std::string values[5];
    const char* ptrs[5] = {};
    size_t lens[5] = {};
    for (int i = 0; i < 5; i++) {
        if (!env(NAMES[i], values[i])) continue;
        ptrs[i] = values[i].c_str();
        lens[i] = values[i].size();
    }
    vicious_simd_config_t config{};
    const uint32_t refused = vicious_simd_read(&cpu, ptrs, lens, &config);
    if (refused & VICIOUS_SIMD_REFUSED_UNKNOWN_MODE)
        line(2, std::format("VICIOUS_SIMD is auto, baseline or avx2; running auto mode={}", trimmed(values[0])));
    if (refused & VICIOUS_SIMD_REFUSED_NO_AVX2)
        line(2, "VICIOUS_SIMD=avx2, but the processor has no AVX2; running the baseline");
    if (refused & VICIOUS_SIMD_REFUSED_NO_FMA) line(2, "VICIOUS_SIMD_FMA=1, but the processor has no FMA; not fusing");
    line(3, std::format("SIMD kernels cpu={} mode={} vector={} memory={} audio={} fma={} verify={}", names(cpu),
                        mode_name(config.asked), yes(config.vector), yes(config.memory), yes(config.audio),
                        yes(config.fma), yes(config.verify)));
    return config;
}

}  // namespace

extern "C" const vicious_simd_config_t* vicious_simd_config(void) {
    static const vicious_simd_config_t config = read_once();
    return &config;
}
