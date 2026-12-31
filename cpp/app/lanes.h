// Four paws or eight, one grunt for both: same sum scratched one time, hide of four or hide of eight sniffs which.
//
// No grunt here folds two into one by itself: where big beast rubs twice and rounds twice, so do these.
#pragma once

#include <immintrin.h>

namespace vicious::app::lanes {

template <class V>
__forceinline V all(float f) {
    if constexpr (sizeof(V) == 32) return _mm256_set1_ps(f);
    else return _mm_set1_ps(f);
}

__forceinline __m128 add(__m128 a, __m128 b) { return _mm_add_ps(a, b); }
__forceinline __m256 add(__m256 a, __m256 b) { return _mm256_add_ps(a, b); }
__forceinline __m128 sub(__m128 a, __m128 b) { return _mm_sub_ps(a, b); }
__forceinline __m256 sub(__m256 a, __m256 b) { return _mm256_sub_ps(a, b); }
__forceinline __m128 mul(__m128 a, __m128 b) { return _mm_mul_ps(a, b); }
__forceinline __m256 mul(__m256 a, __m256 b) { return _mm256_mul_ps(a, b); }
__forceinline __m128 both(__m128 a, __m128 b) { return _mm_and_ps(a, b); }
__forceinline __m256 both(__m256 a, __m256 b) { return _mm256_and_ps(a, b); }
__forceinline __m128 low(__m128 a, __m128 b) { return _mm_min_ps(a, b); }
__forceinline __m256 low(__m256 a, __m256 b) { return _mm256_min_ps(a, b); }
__forceinline __m128 high(__m128 a, __m128 b) { return _mm_max_ps(a, b); }
__forceinline __m256 high(__m256 a, __m256 b) { return _mm256_max_ps(a, b); }
// a b + c, a b - c, c - a b: rounded one time.
__forceinline __m128 plus(__m128 a, __m128 b, __m128 c) { return _mm_fmadd_ps(a, b, c); }
__forceinline __m256 plus(__m256 a, __m256 b, __m256 c) { return _mm256_fmadd_ps(a, b, c); }
__forceinline __m128 less(__m128 a, __m128 b, __m128 c) { return _mm_fmsub_ps(a, b, c); }
__forceinline __m256 less(__m256 a, __m256 b, __m256 c) { return _mm256_fmsub_ps(a, b, c); }
__forceinline __m128 from(__m128 a, __m128 b, __m128 c) { return _mm_fnmadd_ps(a, b, c); }
__forceinline __m256 from(__m256 a, __m256 b, __m256 c) { return _mm256_fnmadd_ps(a, b, c); }
// Rough guesses of hide's own, that every sum here begins at.
__forceinline __m128 rough_over(__m128 a) { return _mm_rcp_ps(a); }
__forceinline __m256 rough_over(__m256 a) { return _mm256_rcp_ps(a); }
__forceinline __m128 rough_root(__m128 a) { return _mm_rsqrt_ps(a); }
__forceinline __m256 rough_root(__m256 a) { return _mm256_rsqrt_ps(a); }

template <int Lane>
__forceinline __m128 spread(__m128 v) {
    return _mm_permute_ps(v, Lane * 0x55);
}
template <int Lane>
__forceinline __m256 spread_wide(__m128 v) {
    return _mm256_broadcastss_ps(spread<Lane>(v));
}

// One over: guess, chewed one time more.
template <class V>
__forceinline V over(V v) {
    const V near_it = rough_over(v);
    return from(less(v, near_it, all<V>(1.0f)), near_it, near_it);
}
// One over root, guess chewed one time more.
template <class V>
__forceinline V over_root(V square) {
    const V half = all<V>(-0.5f), near_it = rough_root(square);
    return plus(less(half, mul(mul(near_it, near_it), square), half), near_it, near_it);
}

}  // Namespace vicious::app::lanes
