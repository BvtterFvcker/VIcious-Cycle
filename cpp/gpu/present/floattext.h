// Floats as the log lines write them: with a fixed count of decimals, signed
// or not (NaN never signed, "inf"); the shortest digits that read back, never
// an exponent; a log line's float field; and the total order of floats.
#pragma once

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>

namespace vicious::gpu::present {

// `v` with `precision` decimals; with `plus`, a '+' on a positive number.
inline std::string float_fixed(double v, int precision, bool plus = false) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-inf" : (plus ? "+inf" : "inf");
    return plus ? std::format("{:+.{}f}", v, precision) : std::format("{:.{}f}", v, precision);
}

// An f32 as the shortest digits that read back, never an exponent.
inline std::string float_display(float v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-inf" : "inf";
    char buf[128];
    const auto r = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed);
    return std::string(buf, r.ptr);
}

// An f64 as a log line writes a float field (an f32 field is
// written as the f64 it widens to): the shortest digits that read back, ".0"
// on a whole number, an exponent below 1e-4 and from 1e16 ("1e-5",
// "1.5e16").
inline std::string float_field(double v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-inf" : "inf";
    char buf[128];
    const double a = std::fabs(v);
    if (a != 0.0 && (a < 1e-4 || a >= 1e16)) {
        const auto r = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::scientific);
        std::string s(buf, r.ptr);
        const size_t e = s.find('e');
        std::string mantissa = s.substr(0, e), exponent = s.substr(e + 1);
        bool negative = false;
        if (!exponent.empty() && (exponent[0] == '+' || exponent[0] == '-')) {
            negative = exponent[0] == '-';
            exponent.erase(0, 1);
        }
        while (exponent.size() > 1 && exponent[0] == '0') exponent.erase(0, 1);
        return mantissa + "e" + (negative ? "-" : "") + exponent;
    }
    const auto r = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed);
    std::string s(buf, r.ptr);
    if (s.find('.') == std::string::npos) s += ".0";
    return s;
}

// Whether `a` comes before `b` in the total order of floats (negative NaN
// first, then -inf to inf, NaN last).
inline bool float_total_less(float a, float b) {
    int32_t x, y;
    std::memcpy(&x, &a, 4);
    std::memcpy(&y, &b, 4);
    x ^= int32_t(uint32_t(x >> 31) >> 1);
    y ^= int32_t(uint32_t(y >> 31) >> 1);
    return x < y;
}

}  // namespace vicious::gpu::present
