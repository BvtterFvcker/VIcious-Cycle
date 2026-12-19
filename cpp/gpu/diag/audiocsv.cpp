// `VICIOUS_AUDIO_REPORT=gaps` (the hle's audio gaps, cpp/hle/audio/gaps.cpp):
// its columns at the end of each frames.csv row (the header, after every
// other column). The audio adds into the counters as gaps close; the
// present that takes the row empties them, so each row holds the gaps that
// closed during that frame. Off (no columns, nothing counted) unless the
// variable is `gaps`.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

#include "gpu/common.h"

namespace {

// The columns, in this order: device dry-outs (the speaker's buffer ran
// empty) and their summed ms; voice rings left empty long enough to be heard
// (5.3 ms or more) and the longest; the longest silence of the title's
// WASAPI feeder; the least device padding seen (ms of audio queued at the
// speaker; empty when not seen); the most XMA blocks the decoder owed at a
// pass; samples of an audio thread found waiting on a page.
constexpr const char* HEADER =
    ",aud_dry_n,aud_dry_ms,aud_voice_gap_n,aud_voice_gap_long_ms,aud_feed_silent_ms,aud_pad_min_ms,aud_xma_owed,"
    "aud_page_waits";
constexpr size_t COLUMNS = 8;
constexpr size_t PAD_MIN_US = 5;
// Columns kept in microseconds (written as ms).
constexpr bool IN_US[COLUMNS] = {false, true, false, true, true, true, false, false};

std::atomic<uint64_t> V[COLUMNS];
std::atomic<uint64_t> PAD_MIN{UINT64_MAX};

bool on() {
    static const bool v = [] {
        std::string s = vicious::gpu::env("VICIOUS_AUDIO_REPORT");
        s.erase(0, s.find_first_not_of(" \t\r\n"));
        s.erase(s.find_last_not_of(" \t\r\n") + 1);
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return s == "gaps";
    }();
    return v;
}

}  // namespace

extern "C" {

int32_t vicious_gpu_audiocsv_on(void) { return on() ? 1 : 0; }
const char* vicious_gpu_audiocsv_header(void) { return HEADER; }

void vicious_gpu_audiocsv_add(size_t column, uint64_t by) {
    if (column < COLUMNS) V[column].fetch_add(by, std::memory_order_relaxed);
}

void vicious_gpu_audiocsv_max(size_t column, uint64_t value) {
    if (column >= COLUMNS) return;
    uint64_t was = V[column].load(std::memory_order_relaxed);
    while (was < value && !V[column].compare_exchange_weak(was, value, std::memory_order_relaxed)) {
    }
}

// Only the padding column keeps a least value.
void vicious_gpu_audiocsv_min(size_t column, uint64_t value) {
    if (column != PAD_MIN_US) return;
    uint64_t was = PAD_MIN.load(std::memory_order_relaxed);
    while (was > value && !PAD_MIN.compare_exchange_weak(was, value, std::memory_order_relaxed)) {
    }
}

// The columns since the last present, emptied, into `out` (room for `n`):
// 1; 0 with the switch off. NaN (an empty field) for a padding not seen.
int32_t vicious_gpu_audiocsv_columns(float* out, size_t n) {
    if (!on()) return 0;
    for (size_t i = 0; i < COLUMNS && i < n; ++i) {
        if (i == PAD_MIN_US) {
            const uint64_t us = PAD_MIN.exchange(UINT64_MAX, std::memory_order_relaxed);
            out[i] = us == UINT64_MAX ? std::numeric_limits<float>::quiet_NaN() : float(us) / 1000.0f;
            continue;
        }
        const uint64_t v = V[i].exchange(0, std::memory_order_relaxed);
        out[i] = IN_US[i] ? float(v) / 1000.0f : float(v);
    }
    return 1;
}

}  // extern "C"
