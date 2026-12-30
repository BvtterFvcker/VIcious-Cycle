// Rectangle lists as triangles (primitive.h).
#include "gpu/commands/primitive.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <optional>

#include "bridge/gpucommands.h"

namespace vicious::gpu::commands {

namespace {

enum class Kind { F32, F16, Unorm8, Unorm16 };

struct Components {
    size_t n;
    Kind kind;
};

// Component count and kind of the vertex formats rectangles use.
std::optional<Components> components(uint32_t format) {
    switch (format) {
    case 2: return Components{4, Kind::F32};
    case 6: return Components{3, Kind::F32};
    case 16: return Components{2, Kind::F32};
    case 41: return Components{1, Kind::F32};
    case 10: return Components{4, Kind::F16};
    case 34: return Components{2, Kind::F16};
    case 54: return Components{1, Kind::F16};
    case 11: return Components{4, Kind::Unorm16};
    case 35: return Components{2, Kind::Unorm16};
    case 28:
    case 29:
    case 87:
    case 91: return Components{4, Kind::Unorm8};
    default: return std::nullopt;
    }
}

size_t bytes_of(Kind k) {
    switch (k) {
    case Kind::F32: return 4;
    case Kind::F16:
    case Kind::Unorm16: return 2;
    case Kind::Unorm8: return 1;
    }
    return 1;
}

float read(Kind k, const uint8_t* at, size_t c) {
    const uint8_t* b = at + c * bytes_of(k);
    switch (k) {
    case Kind::F32: {
        uint32_t u;
        std::memcpy(&u, b, 4);
        return std::bit_cast<float>(u);
    }
    case Kind::F16: return primitive_half_to_float(uint16_t(b[0] | (b[1] << 8)));
    case Kind::Unorm16: return float(uint16_t(b[0] | (b[1] << 8))) / 65535.0f;
    case Kind::Unorm8: return float(b[0]) / 255.0f;
    }
    return 0.0f;
}

// A unorm value: clamped to [0, 1] and rounded (NaN reads as 0).
template <typename T>
T unorm(float v, float most) {
    if (std::isnan(v)) return 0;
    return T(std::round(std::clamp(v, 0.0f, 1.0f) * most));
}

void write(Kind k, uint8_t* at, size_t c, float v) {
    uint8_t* b = at + c * bytes_of(k);
    switch (k) {
    case Kind::F32: {
        const uint32_t u = std::bit_cast<uint32_t>(v);
        std::memcpy(b, &u, 4);
        return;
    }
    case Kind::F16: {
        const uint16_t h = primitive_float_to_half(v);
        b[0] = uint8_t(h);
        b[1] = uint8_t(h >> 8);
        return;
    }
    case Kind::Unorm16: {
        const uint16_t u = unorm<uint16_t>(v, 65535.0f);
        b[0] = uint8_t(u);
        b[1] = uint8_t(u >> 8);
        return;
    }
    case Kind::Unorm8: b[0] = unorm<uint8_t>(v, 255.0f); return;
    }
}

}  // namespace

float primitive_half_to_float(uint16_t h) {
    const uint32_t sign = uint32_t(h >> 15) << 31;
    const uint32_t exp = (h >> 10) & 0x1f;
    const uint32_t man = h & 0x3ff;
    uint32_t bits;
    if (exp == 0 && man == 0) {
        bits = sign;
    } else if (exp == 0) {
        // Subnormal: scale the mantissa.
        const float v = float(man) * std::ldexp(1.0f, -24);
        return sign != 0 ? -v : v;
    } else if (exp == 31) {
        bits = sign | 0x7f800000u | man << 13;
    } else {
        bits = sign | (exp + 112) << 23 | man << 13;
    }
    return std::bit_cast<float>(bits);
}

uint16_t primitive_float_to_half(float v) {
    const uint32_t bits = std::bit_cast<uint32_t>(v);
    const uint16_t sign = uint16_t((bits >> 16) & 0x8000);
    const int32_t exp = int32_t((bits >> 23) & 0xff) - 127 + 15;
    const uint32_t man = bits & 0x7fffff;
    // No number stays none (its first bit set, so it is not taken for endless).
    if ((bits & 0x7fffffff) > 0x7f800000) return uint16_t(sign | 0x7e00 | (man >> 13));
    if (exp >= 31) return uint16_t(sign | 0x7c00);  // too large: infinity
    if (exp <= 0) {
        if (exp < -10) return sign;  // below half the smallest subnormal: zero
        // Half subnormals are `m * 2^-24`. A float in this range is still
        // normal (exponent field >= 1), so its significand has the implicit
        // leading 1; shift it into the half mantissa, rounding to even.
        const uint32_t sig = (1u << 23) | man;
        const uint32_t shift = uint32_t(14 - exp);
        const uint32_t halfway = 1u << (shift - 1);
        const uint32_t q = sig >> shift;
        const uint32_t r = sig & ((1u << shift) - 1);
        const uint32_t m = q + ((r > halfway || (r == halfway && (q & 1) != 0)) ? 1u : 0u);
        return uint16_t(sign | uint16_t(m));
    }
    // Rounded to nearest, an exact half to the even one: a carry out of the mantissa is added into the
    // exponent (`2 - 2^-12` is 2.0); at most it reaches infinity, 0x7c00.
    const uint32_t half = uint32_t(exp) << 10;
    return uint16_t(sign | uint16_t(half + ((man + 0xfff + ((man >> 13) & 1)) >> 13)));
}

void primitive_expand_rects(const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len, size_t stride,
                            const PrimitiveElement* elements, size_t n) {
    if (stride == 0 || !src || !dst) return;
    const size_t rects = std::min(src_len / (3 * stride), dst_len / (6 * stride));
    for (size_t r = 0; r < rects; ++r) {
        const uint8_t* rect = src + r * 3 * stride;
        uint8_t* out = dst + r * 6 * stride;
        const auto v = [&](size_t i) { return rect + i * stride; };
        constexpr size_t ORDER[5] = {0, 1, 2, 0, 2};
        for (size_t slot = 0; slot < 5; ++slot) std::memcpy(out + slot * stride, v(ORDER[slot]), stride);
        uint8_t* fourth = out + 5 * stride;
        std::memcpy(fourth, v(0), stride);
        for (size_t e = 0; e < n; ++e) {
            const size_t at = elements[e].offset;
            const auto comp = components(elements[e].format);
            if (!comp) continue;
            // Only the components inside the vertex: the rest belong to the
            // next one.
            const size_t inside = (stride > at ? stride - at : 0) / bytes_of(comp->kind);
            const size_t count = std::min(comp->n, inside);
            for (size_t c = 0; c < count; ++c) {
                const float value =
                    read(comp->kind, v(0) + at, c) + read(comp->kind, v(2) + at, c) - read(comp->kind, v(1) + at, c);
                write(comp->kind, fourth + at, c, value);
            }
        }
    }
}

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

