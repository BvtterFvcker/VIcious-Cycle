// What the processor offers, and which kernels the switches let run.
#include "bridge/simd.h"

#include <immintrin.h>
#include <intrin.h>

#include <string_view>

namespace {

bool bit(int reg, int n) { return (unsigned(reg) >> n) & 1u; }

}  // namespace

// Each extension is asked on its own: having AVX2 says nothing of FMA,
// BMI or ERMS on every part. The vector ones also need the system to save
// the wide registers (XCR0 bits 1 and 2), which the bare CPUID bit does not say.
extern "C" void vicious_simd_cpu(vicious_simd_cpu_t* out) {
    *out = {};
    int r[4];
    __cpuid(r, 0);
    const int max = r[0];
    __cpuid(r, 1);
    const int ecx1 = r[2];
    const bool wide = bit(ecx1, 27) && bit(ecx1, 28) && (_xgetbv(0) & 6) == 6;
    int ebx7 = 0;
    if (max >= 7) {
        __cpuidex(r, 7, 0);
        ebx7 = r[1];
    }
    out->avx = wide;
    out->avx2 = wide && bit(ebx7, 5);
    out->fma = wide && bit(ecx1, 12);
    out->bmi1 = bit(ebx7, 3);
    out->bmi2 = bit(ebx7, 8);
    out->popcnt = bit(ecx1, 23);
    out->erms = bit(ebx7, 9);
}

extern "C" uint32_t vicious_simd_read(const vicious_simd_cpu_t* cpu, const char* const values[5], const size_t lens[5],
                                      vicious_simd_config_t* out) {
    auto value = [&](int i) { return std::string_view(values[i], values[i] ? lens[i] : 0); };
    auto set = [&](int i) { return values[i] != nullptr; };
    // A subsystem is on unless its switch is exactly "0"; an extra is on only when exactly "1".
    auto toggled = [&](int i) { return !set(i) || value(i) != "0"; };
    auto asked_for = [&](int i) { return set(i) && value(i) == "1"; };

    uint32_t refused = 0;
    uint8_t asked = 0;
    if (set(0)) {
        std::string_view mode = value(0);
        const auto ws = " \t\n\r\f\v";
        const size_t first = mode.find_first_not_of(ws);
        mode = first == std::string_view::npos ? std::string_view() : mode.substr(first, mode.find_last_not_of(ws) - first + 1);
        if (mode.empty() || mode == "auto") {
            asked = 0;
        } else if (mode == "baseline") {
            asked = 1;
        } else if (mode == "avx2") {
            asked = 2;
        } else {
            refused |= VICIOUS_SIMD_REFUSED_UNKNOWN_MODE;
        }
    }
    bool vector = false;
    if (asked == 0) {
        vector = cpu->avx2;
    } else if (asked == 2) {
        if (!cpu->avx2) refused |= VICIOUS_SIMD_REFUSED_NO_AVX2;
        vector = cpu->avx2;
    }
    const bool fma = vector && asked_for(3);
    if (fma && !cpu->fma) refused |= VICIOUS_SIMD_REFUSED_NO_FMA;
    out->asked = asked;
    out->vector = vector;
    out->memory = vector && toggled(1);
    out->audio = vector && toggled(2);
    out->fma = fma && cpu->fma;
    out->verify = vector && asked_for(4);
    return refused;
}
