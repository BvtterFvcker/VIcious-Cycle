/* The shared vector kernels (cpp/simd), called by our C++.
   Plain C: nothing thrown crosses it. Every kernel has a plain reference
   (kind 0); the vector ones give its answer to the bit (kind 1), except
   the fused multiply-accumulate (kind 2), which rounds once per term. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The extensions the processor has and the system saves the state of. */
typedef struct {
    uint8_t avx, avx2, fma, bmi1, bmi2, popcnt, erms;
} vicious_simd_cpu_t;

void vicious_simd_cpu(vicious_simd_cpu_t* out);

/* VICIOUS_SIMD as asked: 0 auto, 1 baseline, 2 avx2. */
typedef struct {
    uint8_t asked, vector, memory, audio, fma, verify;
} vicious_simd_config_t;

enum {
    VICIOUS_SIMD_REFUSED_UNKNOWN_MODE = 1,
    VICIOUS_SIMD_REFUSED_NO_AVX2 = 2,
    VICIOUS_SIMD_REFUSED_NO_FMA = 4,
};

/* The configuration from the five switches' values, in the order
   VICIOUS_SIMD, _MEMORY, _AUDIO, _FMA, _VERIFY (`values[i]` NULL when
   unset; `lens[i]` bytes, no terminator needed). Returns the refusals'
   bits, in the order they apply. */
uint32_t vicious_simd_read(const vicious_simd_cpu_t* cpu, const char* const values[5], const size_t lens[5],
                           vicious_simd_config_t* out);

/* The process's configuration: this processor and the switches as the
   process has them, read once (the refusals warned of, the choice logged
   at info; cpp\simd\config.cpp). */
const vicious_simd_config_t* vicious_simd_config(void);

/* How many bytes from the start `a` and `b` (both `n` long) have equal, or all different. */
size_t vicious_simd_common_prefix(const uint8_t* a, const uint8_t* b, size_t n, int kind);
size_t vicious_simd_differing_prefix(const uint8_t* a, const uint8_t* b, size_t n, int kind);

/* How many bytes up to the end `a` and `b` (both `n` long) have equal. */
size_t vicious_simd_common_suffix(const uint8_t* a, const uint8_t* b, size_t n, int kind);

/* The runs of bytes that differ between `now` and `was` (both `n` long):
   (start, length) pairs into `runs`, which holds n / 2 + 1 of them.
   Returns how many. */
size_t vicious_simd_changed_runs(const uint8_t* now, const uint8_t* was, size_t n, int kind, size_t* runs);

/* y += x * h over complex numbers held as real and imaginary arrays, `n` each. */
void vicious_simd_complex_mac(float* yr, float* yi, const float* xr, const float* xi, const float* hr, const float* hi,
                              size_t n, int kind);

/* One group's radix-2 butterflies, `n` each: with b' = b * w, a, b <- a + b', a - b'. */
void vicious_simd_butterflies(float* ar, float* ai, float* br, float* bi, const float* wr, const float* wi, size_t n,
                              int kind);

/* out = in * factor, `n` each. */
void vicious_simd_scale(float* out, const float* in, float factor, size_t n, int kind);

#ifdef __cplusplus
}
#endif
