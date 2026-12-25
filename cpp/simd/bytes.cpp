// Byte scans of buffers the caller holds still: how far two stay equal,
// then how far they stay different; and how far they are equal up to the
// end. The vector scans compare 32 bytes an instruction (128 a test while
// the buffers match), find the byte that ends a stretch from the comparison
// mask, never load outside the `n` bytes, and give the plain scan's answer
// to the byte.
#include "bridge/simd.h"

#include <immintrin.h>

#include <bit>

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

size_t same_end_plain(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t left = n;
    while (left > 0 && a[left - 1] == b[left - 1]) --left;
    return n - left;
}

inline uint32_t equal_mask(const uint8_t* a, const uint8_t* b, size_t at) {
    const __m256i x = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + at));
    const __m256i y = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + at));
    return uint32_t(_mm256_movemask_epi8(_mm256_cmpeq_epi8(x, y)));
}

// How many bytes from the start are equal, counted in whole blocks of 128.
inline size_t same_blocks(const uint8_t* a, const uint8_t* b, size_t n) {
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
    return at;
}

size_t same_wide(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t at = same_blocks(a, b, n);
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

size_t same_end_wide(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t left = n;
    while (left >= 128) {
        const uint8_t* x = a + left - 128;
        const uint8_t* y = b + left - 128;
        __m256i all = _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(x)),
                                        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(y)));
        for (size_t k = 32; k < 128; k += 32) {
            all = _mm256_and_si256(all, _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(x + k)),
                                                          _mm256_loadu_si256(reinterpret_cast<const __m256i*>(y + k))));
        }
        if (uint32_t(_mm256_movemask_epi8(all)) != 0xFFFFFFFFu) break;
        left -= 128;
    }
    while (left >= 32) {
        const uint32_t same = equal_mask(a, b, left - 32);
        if (same != 0xFFFFFFFFu) return n - left + size_t(std::countl_zero(~same));
        left -= 32;
    }
    return n - left + same_end_plain(a, b, left);
}

// The stretches that differ, in one pass: 128 bytes a test where nothing
// changed, else the edges of each 32-byte comparison mask.
size_t changed_wide(const uint8_t* now, const uint8_t* was, size_t n, size_t* runs) {
    size_t count = 0, at = 0, first = 0;
    bool open = false;
    while (at + 32 <= n) {
        if (!open) {
            at += same_blocks(now + at, was + at, n - at);
            if (at + 32 > n) break;
        }
        const uint32_t differs = ~equal_mask(now, was, at);
        uint32_t edges = differs ^ ((differs << 1) | uint32_t(open));
        for (; edges != 0; edges = _blsr_u32(edges)) {
            const size_t here = at + _tzcnt_u32(edges);
            if (open) {
                runs[2 * count] = first;
                runs[2 * count + 1] = here - first;
                ++count;
            } else {
                first = here;
            }
            open = !open;
        }
        at += 32;
    }
    for (; at < n; ++at) {
        if ((now[at] != was[at]) == open) continue;
        if (open) {
            runs[2 * count] = first;
            runs[2 * count + 1] = at - first;
            ++count;
        } else {
            first = at;
        }
        open = !open;
    }
    if (open) {
        runs[2 * count] = first;
        runs[2 * count + 1] = n - first;
        ++count;
    }
    return count;
}

}  // namespace

extern "C" size_t vicious_simd_common_prefix(const uint8_t* a, const uint8_t* b, size_t n, int kind) {
    return kind ? same_wide(a, b, n) : same_plain(a, b, n);
}

extern "C" size_t vicious_simd_differing_prefix(const uint8_t* a, const uint8_t* b, size_t n, int kind) {
    return kind ? differ_wide(a, b, n) : differ_plain(a, b, n);
}

extern "C" size_t vicious_simd_common_suffix(const uint8_t* a, const uint8_t* b, size_t n, int kind) {
    return kind ? same_end_wide(a, b, n) : same_end_plain(a, b, n);
}

extern "C" size_t vicious_simd_changed_runs(const uint8_t* now, const uint8_t* was, size_t n, int kind, size_t* runs) {
    if (kind) return changed_wide(now, was, n, runs);
    size_t count = 0, i = 0;
    while (i < n) {
        i += same_plain(now + i, was + i, n - i);
        if (i >= n) break;
        const size_t first = i;
        i += differ_plain(now + i, was + i, n - i);
        runs[2 * count] = first;
        runs[2 * count + 1] = i - first;
        ++count;
    }
    return count;
}
