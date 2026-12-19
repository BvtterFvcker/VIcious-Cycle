// Byte scans of buffers the caller holds still: how far two stay equal,
// then how far they stay different. The vector scans compare 32 bytes an
// instruction (128 a test while the buffers match), find the byte that
// ends a stretch from the comparison mask, never load past `n`, and give
// the plain scan's answer to the byte.
#include "bridge/simd.h"

#include <immintrin.h>

namespace {

size_t same_plain(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t i = 0;
    while (i < n && a[i] == b[i]) ++i;
    return i;
}

size_t differ_plain(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t i = 0;
    while (i < n && a[i] != b[i]) ++i;
    return i;
}

inline uint32_t equal_mask(const uint8_t* a, const uint8_t* b, size_t at) {
    const __m256i x = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + at));
    const __m256i y = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + at));
    return uint32_t(_mm256_movemask_epi8(_mm256_cmpeq_epi8(x, y)));
}

size_t same_wide(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t at = 0;
    while (at + 128 <= n) {
        __m256i all = _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + at)),
                                        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + at)));
        for (size_t k = 32; k < 128; k += 32) {
            all = _mm256_and_si256(all, _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + at + k)),
                                                          _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + at + k))));
        }
        if (uint32_t(_mm256_movemask_epi8(all)) != 0xFFFFFFFFu) break;
        at += 128;
    }
    while (at + 32 <= n) {
        const uint32_t same = equal_mask(a, b, at);
        if (same != 0xFFFFFFFFu) return at + _tzcnt_u32(~same);
        at += 32;
    }
    return at + same_plain(a + at, b + at, n - at);
}

size_t differ_wide(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t at = 0;
    while (at + 32 <= n) {
        const uint32_t same = equal_mask(a, b, at);
        if (same != 0) return at + _tzcnt_u32(same);
        at += 32;
    }
    return at + differ_plain(a + at, b + at, n - at);
}

}  // namespace

extern "C" size_t vicious_simd_common_prefix(const uint8_t* a, const uint8_t* b, size_t n, int kind) {
    return kind ? same_wide(a, b, n) : same_plain(a, b, n);
}

extern "C" size_t vicious_simd_differing_prefix(const uint8_t* a, const uint8_t* b, size_t n, int kind) {
    return kind ? differ_wide(a, b, n) : differ_plain(a, b, n);
}

extern "C" size_t vicious_simd_changed_runs(const uint8_t* now, const uint8_t* was, size_t n, int kind, size_t* runs) {
    auto same = kind ? same_wide : same_plain;
    auto differ = kind ? differ_wide : differ_plain;
    size_t count = 0, i = 0;
    while (i < n) {
        i += same(now + i, was + i, n - i);
        if (i >= n) break;
        const size_t first = i;
        i += differ(now + i, was + i, n - i);
        runs[2 * count] = first;
        runs[2 * count + 1] = i - first;
        ++count;
    }
    return count;
}
