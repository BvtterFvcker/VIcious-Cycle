// How the pad's vibration track is handed to the pad's sound device: when a
// sound starts, how much of it at once, what goes in while the title is late,
// and the tones the pad cannot play taken out. Sums only, no device, so that
// the test can run them.
#pragma once

#include <immintrin.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace vicious::hle::input::track {

// (Drum song. Hunter waits for three beats in the bag, then plays without holes. Bag empty long: song is over.)
class Pace {
public:
    // In frames at 48 kHz. A sound begins with this many waiting (or 16 ms
    // after its first), so that the title's steps of 256 always come in time.
    static constexpr uint32_t START = 768;
    // So many at most lie in the device.
    static constexpr uint32_t AHEAD = 1152;
    // Nothing waits and the device holds less than LOW: silence up to BRIDGE.
    static constexpr uint32_t LOW = 144, BRIDGE = 240;
    // So much silence on end: the sound is over, nothing more is written.
    static constexpr uint32_t OVER = 2400;
    // More than this in all is too late: back to START, once.
    static constexpr uint32_t MOST = 2880;

    // What the device takes at a time.
    explicit Pace(uint32_t period) : period_(period) {}

    struct Next {
        // Of the title's frames waiting: left out, then written; and frames of
        // silence written (the motors' hum lies over them as over the others).
        uint32_t skip = 0, track = 0, silence = 0;
        // The sound ended here.
        bool over = false;
    };

    Next next(uint32_t queued, uint32_t waiting, bool hum, uint64_t now_ms) {
        Next to;
        if (waiting != 0) last_ms_ = now_ms;
        if (!running_) {
            if (waiting == 0 && !hum) {
                first_ = false;
                return to;
            }
            if (!hum) {
                if (!first_) first_ = true, first_ms_ = now_ms;
                if (waiting < START && now_ms - first_ms_ < 16) return to;
            }
            running_ = true;
            silent_ = pending_ = 0;
            ++sounds_;
        }
        if (queued + waiting > MOST) {
            to.skip = std::min(waiting, queued + waiting - START);
            waiting -= to.skip;
        }
        to.track = std::min(queued < AHEAD ? AHEAD - queued : 0, waiting);
        if (to.track != 0) {
            holes_ += pending_;
            silent_ = pending_ = 0;
        }
        if (waiting != 0) return to;
        // The hum alone: nothing else fills the device, so all it takes at a
        // time lies there.
        const bool alone = hum && now_ms - last_ms_ >= 12;
        if (queued >= (alone ? period_ + LOW : LOW)) return to;
        to.silence = (alone ? period_ + BRIDGE : BRIDGE) - queued;
        if (hum) {
            silent_ = 0;
        } else if ((silent_ += to.silence) > OVER) {
            running_ = first_ = false;
            to.silence = 0;
            to.over = true;
            return to;
        }
        if (!alone) pending_ += to.silence;
        return to;
    }

    // Sounds begun, and frames of silence that lay between two parts of one.
    uint64_t sounds() const { return sounds_; }
    uint64_t holes() const { return holes_; }

private:
    uint32_t period_;
    bool running_ = false, first_ = false;
    uint64_t first_ms_ = 0, last_ms_ = 0;
    uint32_t silent_ = 0, pending_ = 0;
    uint64_t sounds_ = 0, holes_ = 0;
};

// The pad's actuators follow nothing above about 1.5 kHz: a higher tone comes
// out as another one, a rattle. This lets through what lies below 1.3 kHz of
// one channel at 48 kHz and nothing from 1.6 kHz on; 4 ms late.
// (Bat squeak goes in, bone hears stone clatter. So: catch bats at the cave door.)
class Low {
public:
    static constexpr size_t TAPS = 385;

    void clear() { last_.fill(0.0f), at_ = 0; }

    float next(float x) {
        push(x);
        return now();
    }

    void push(float x) {
        // The last TAPS samples lie there twice, so that they are always one
        // straight run from at_ on (the weights read the same both ways).
        last_[at_] = last_[at_ + TAPS] = x;
        at_ = at_ + 1 == TAPS ? 0 : at_ + 1;
    }

    float now() const {
        const float* s = last_.data() + at_;
        const float* w = weights().data();
        __m256 a = _mm256_setzero_ps(), b = a;
        for (size_t i = 0; i + 16 <= TAPS; i += 16) {
            a = _mm256_fmadd_ps(_mm256_loadu_ps(s + i), _mm256_loadu_ps(w + i), a);
            b = _mm256_fmadd_ps(_mm256_loadu_ps(s + i + 8), _mm256_loadu_ps(w + i + 8), b);
        }
        a = _mm256_add_ps(a, b);
        __m128 q = _mm_add_ps(_mm256_castps256_ps128(a), _mm256_extractf128_ps(a, 1));
        q = _mm_add_ps(q, _mm_movehl_ps(q, q));
        q = _mm_add_ss(q, _mm_shuffle_ps(q, q, 1));
        return _mm_cvtss_f32(q) + s[TAPS - 1] * w[TAPS - 1];
    }

private:
    // A sine over its angle, cut at 1,300 Hz, under a Kaiser window (5), all
    // of it adding up to 1.
    static const std::array<float, TAPS>& weights() {
        static const std::array<float, TAPS> all = [] {
            const auto bessel = [](double x) {
                double sum = 1.0, part = 1.0;
                for (int k = 1; k < 40; ++k) part *= (x / (2.0 * k)) * (x / (2.0 * k)), sum += part;
                return sum;
            };
            constexpr double PI = 3.14159265358979323846, CUT = 1300.0 / 48000.0;
            std::array<double, TAPS> w{};
            double sum = 0.0;
            for (size_t i = 0; i < TAPS; ++i) {
                const double from = double(i) - double(TAPS - 1) / 2.0, side = from / (double(TAPS - 1) / 2.0);
                const double wave = from == 0.0 ? 2.0 * CUT : std::sin(2.0 * PI * CUT * from) / (PI * from);
                sum += w[i] = wave * bessel(5.0 * std::sqrt(std::max(0.0, 1.0 - side * side)));
            }
            std::array<float, TAPS> out{};
            for (size_t i = 0; i < TAPS; ++i) out[i] = float(w[i] / sum);
            return out;
        }();
        return all;
    }

    alignas(32) std::array<float, 2 * TAPS> last_{};
    size_t at_ = 0;
};

// Strong peaks bent over from 70 % on instead of cut: a cut one clicks.
inline float bent(float v) {
    const float a = std::abs(v);
    return a <= 0.7f ? v : std::copysign(0.7f + 0.3f * std::tanh((a - 0.7f) / 0.3f), v);
}

// A sample of the track as the pad gets it, but for the motors' hum: no number
// is silence, louder, bent, and then without the tones the pad cannot play (the
// bending makes new ones).
inline float louder(float v, float gain) { return bent((std::isfinite(v) ? v : 0.0f) * gain); }
inline float for_pad(Low& low, float v, float gain) { return low.next(louder(v, gain)); }

// Without a cable the pad takes the track in reports, one every 32/3 ms: two of
// the mixer's steps, of each channel every 16th sample as eight bits.
constexpr uint32_t REPORT_FRAMES = 512, REPORT_EVERY = 16;
constexpr size_t REPORT_BYTES = 142;

// When a sound starts and ends there, and what goes into the next report.
class Steps {
public:
    struct Next {
        // Of the title's frames waiting: left out, then sent (the rest of the
        // report is silence under the hum).
        uint32_t skip = 0, track = 0;
        // A report goes out; the sound's last one, all of it silent.
        bool send = false, over = false;
    };

    Next next(uint32_t waiting, bool hum, uint64_t now_ms) {
        Next to;
        if (!running_) {
            if (waiting == 0 && !hum) {
                first_ = false;
                return to;
            }
            if (!hum) {
                if (!first_) first_ = true, first_ms_ = now_ms;
                if (waiting < Pace::START && now_ms - first_ms_ < 16) return to;
            }
            running_ = true;
            silent_ = pending_ = 0;
            ++sounds_;
        }
        to.send = true;
        // (The pad holds a step of its own.)
        if (waiting + 256 > Pace::MOST) to.skip = waiting - Pace::START, waiting = Pace::START;
        to.track = std::min(REPORT_FRAMES, waiting);
        if (to.track != 0) holes_ += pending_, silent_ = pending_ = 0;
        const uint32_t empty = REPORT_FRAMES - to.track;
        pending_ += empty;
        if (hum) silent_ = 0;
        else if ((silent_ += empty) > Pace::OVER) running_ = first_ = false, to.over = true;
        return to;
    }

    bool running() const { return running_; }
    uint64_t sounds() const { return sounds_; }
    uint64_t holes() const { return holes_; }

private:
    bool running_ = false, first_ = false;
    uint64_t first_ms_ = 0;
    uint32_t silent_ = 0, pending_ = 0;
    uint64_t sounds_ = 0, holes_ = 0;
};

// One channel's sample for a report: what is below 20 Hz taken out (a held
// push is nothing the actuators can do), as eight bits.
class Small {
public:
    void clear() { x_ = y_ = 0.0f; }
    uint8_t next(float x) {
        y_ = 0.9795f * (x - x_) + 0.959f * y_;
        x_ = x;
        const float v = std::isfinite(y_) ? std::clamp(y_ * 127.0f, -127.0f, 127.0f) : 0.0f;
        return uint8_t(int8_t(std::lround(v)));
    }

private:
    float x_ = 0.0f, y_ = 0.0f;
};

// The report of `samples` (left and right in turn), numbered twice, with its
// checksum over the kind of report (A2) and all before it.
inline std::array<uint8_t, REPORT_BYTES> report(uint8_t number, uint8_t packet, const std::array<uint8_t, 64>& samples,
                                                uint32_t (*crc32)(uint32_t, const uint8_t*, size_t)) {
    std::array<uint8_t, REPORT_BYTES> to{0x32, uint8_t((number & 15) << 4), 0x91, 0x07, 0xFE, 0x10, 0x10, 0x10, 0x10, 0x10, packet, 0x92, 0x40};
    std::copy(samples.begin(), samples.end(), to.begin() + 13);
    const uint8_t kind = 0xA2;
    const uint32_t sum = crc32(crc32(0, &kind, 1), to.data(), REPORT_BYTES - 4);
    for (size_t i = 0; i < 4; ++i) to[REPORT_BYTES - 4 + i] = uint8_t(sum >> (8 * i));
    return to;
}

}  // namespace vicious::hle::input::track
