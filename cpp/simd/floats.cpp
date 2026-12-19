// The audio convolution's float loops, eight lanes at a time. Spectra are
// separate real and imaginary arrays, so eight bins are one register with
// no shuffling. Every lane does the plain loop's multiplies, adds and
// subtracts in its order (nothing fused, nothing reassociated), so results
// match it to the bit, NaN and infinity included; the fused kernel alone
// rounds once per multiply-add.
#include "bridge/simd.h"

#include <immintrin.h>

namespace {

constexpr size_t kLanes = 8;

void mac_plain(float* yr, float* yi, const float* xr, const float* xi, const float* hr, const float* hi, size_t n) {
    for (size_t k = 0; k < n; ++k) {
        yr[k] += xr[k] * hr[k] - xi[k] * hi[k];
        yi[k] += xr[k] * hi[k] + xi[k] * hr[k];
    }
}

void mac_wide(float* yr, float* yi, const float* xr, const float* xi, const float* hr, const float* hi, size_t n,
              bool fused) {
    const size_t whole = n / kLanes * kLanes;
    for (size_t k = 0; k < whole; k += kLanes) {
        const __m256 vxr = _mm256_loadu_ps(xr + k), vxi = _mm256_loadu_ps(xi + k);
        const __m256 vhr = _mm256_loadu_ps(hr + k), vhi = _mm256_loadu_ps(hi + k);
        __m256 re, im;
        if (fused) {
            re = _mm256_fmsub_ps(vxr, vhr, _mm256_mul_ps(vxi, vhi));
            im = _mm256_fmadd_ps(vxr, vhi, _mm256_mul_ps(vxi, vhr));
        } else {
            re = _mm256_sub_ps(_mm256_mul_ps(vxr, vhr), _mm256_mul_ps(vxi, vhi));
            im = _mm256_add_ps(_mm256_mul_ps(vxr, vhi), _mm256_mul_ps(vxi, vhr));
        }
        _mm256_storeu_ps(yr + k, _mm256_add_ps(_mm256_loadu_ps(yr + k), re));
        _mm256_storeu_ps(yi + k, _mm256_add_ps(_mm256_loadu_ps(yi + k), im));
    }
    mac_plain(yr + whole, yi + whole, xr + whole, xi + whole, hr + whole, hi + whole, n - whole);
}

void fly_plain(float* ar, float* ai, float* br, float* bi, const float* wr, const float* wi, size_t n) {
    for (size_t k = 0; k < n; ++k) {
        const float tr = br[k] * wr[k] - bi[k] * wi[k];
        const float ti = br[k] * wi[k] + bi[k] * wr[k];
        br[k] = ar[k] - tr;
        bi[k] = ai[k] - ti;
        ar[k] += tr;
        ai[k] += ti;
    }
}

void fly_wide(float* ar, float* ai, float* br, float* bi, const float* wr, const float* wi, size_t n) {
    const size_t whole = n / kLanes * kLanes;
    for (size_t k = 0; k < whole; k += kLanes) {
        const __m256 vbr = _mm256_loadu_ps(br + k), vbi = _mm256_loadu_ps(bi + k);
        const __m256 vwr = _mm256_loadu_ps(wr + k), vwi = _mm256_loadu_ps(wi + k);
        const __m256 tr = _mm256_sub_ps(_mm256_mul_ps(vbr, vwr), _mm256_mul_ps(vbi, vwi));
        const __m256 ti = _mm256_add_ps(_mm256_mul_ps(vbr, vwi), _mm256_mul_ps(vbi, vwr));
        const __m256 var = _mm256_loadu_ps(ar + k), vai = _mm256_loadu_ps(ai + k);
        _mm256_storeu_ps(br + k, _mm256_sub_ps(var, tr));
        _mm256_storeu_ps(bi + k, _mm256_sub_ps(vai, ti));
        _mm256_storeu_ps(ar + k, _mm256_add_ps(var, tr));
        _mm256_storeu_ps(ai + k, _mm256_add_ps(vai, ti));
    }
    fly_plain(ar + whole, ai + whole, br + whole, bi + whole, wr + whole, wi + whole, n - whole);
}

void scale_plain(float* out, const float* in, float factor, size_t n) {
    for (size_t k = 0; k < n; ++k) out[k] = in[k] * factor;
}

void scale_wide(float* out, const float* in, float factor, size_t n) {
    const size_t whole = n / kLanes * kLanes;
    const __m256 f = _mm256_set1_ps(factor);
    for (size_t k = 0; k < whole; k += kLanes) _mm256_storeu_ps(out + k, _mm256_mul_ps(_mm256_loadu_ps(in + k), f));
    scale_plain(out + whole, in + whole, factor, n - whole);
}

}  // namespace

extern "C" void vicious_simd_complex_mac(float* yr, float* yi, const float* xr, const float* xi, const float* hr,
                                         const float* hi, size_t n, int kind) {
    if (kind == 0) {
        mac_plain(yr, yi, xr, xi, hr, hi, n);
    } else {
        mac_wide(yr, yi, xr, xi, hr, hi, n, kind == 2);
    }
}

extern "C" void vicious_simd_butterflies(float* ar, float* ai, float* br, float* bi, const float* wr, const float* wi,
                                         size_t n, int kind) {
    if (kind == 0) {
        fly_plain(ar, ai, br, bi, wr, wi, n);
    } else {
        fly_wide(ar, ai, br, bi, wr, wi, n);
    }
}

extern "C" void vicious_simd_scale(float* out, const float* in, float factor, size_t n, int kind) {
    if (kind == 0) {
        scale_plain(out, in, factor, n);
    } else {
        scale_wide(out, in, factor, n);
    }
}
