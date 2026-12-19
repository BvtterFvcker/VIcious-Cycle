// What the console services ask of the build: whether it is the diagnostics
// build, whether QueryApiImpl logs its call sites, and the float kernels the
// DSP's convolutions run (cpp\bridge\hle.h). The three are alone in this
// file: the hle test stands in for them with its own.
#include <cstdint>

#include "bridge/hle.h"
#include "bridge/simd.h"
#include "core/log.h"

extern "C" int32_t vicious_hle_diagnostics(void) {
#ifdef VICIOUS_DIAGNOSTICS
    return 1;
#else
    return 0;
#endif
}

// The diagnostics build with xgameruntime's debug lines on (VICIOUS_LOG);
// the filter is asked at each call, as each line is.
extern "C" int32_t vicious_hle_debug_call_sites(void) {
#ifdef VICIOUS_DIAGNOSTICS
    return vicious::core::log_on(vicious::core::Area::Hle, 4, "xgameruntime") ? 1 : 0;
#else
    return 0;
#endif
}

// As VICIOUS_SIMD, VICIOUS_SIMD_AUDIO, VICIOUS_SIMD_FMA and VICIOUS_SIMD_VERIFY
// chose them for the process (cpp\simd\config.cpp): bit 0 the vector kernels,
// bit 1 the fused multiply-add one, bit 2 each checked against the reference.
extern "C" uint32_t vicious_hle_float_kernels(void) {
    const vicious_simd_config_t& config = *vicious_simd_config();
    const bool vector = config.audio != 0;
    return uint32_t(vector) | uint32_t(vector && config.fma != 0) << 1 | uint32_t(vector && config.verify != 0) << 2;
}
