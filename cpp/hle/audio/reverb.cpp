// The console's audio DSP (chad.dll): streams that convolve blocks of float
// samples with an impulse response (reverb), or run other block transforms,
// on a coprocessor.
//
// A title connects once with a memory block for the DSP, activates streams,
// and submits one command per block (gains, an input and an output buffer).
// Activation hands back a status block whose second word is the ticket of
// the last completed command and whose fourth is its result; the title
// checks it one block later and treats a late command as an overrun.
// Commands complete when submitted here.
//
// Mono convolutions of 1024-frame blocks are computed on the CPU
// (Convolver): the only streams the title activates (one wet-only
// convolution on each channel of its two reverb submixes; four 256-frame
// mixer blocks make one command, gains 1 and 1, input and output apart). The
// impulse response is the title's wave asset as stored, in the coprocessor's
// own layout: 2048-float partitions of interleaved complex bins (a last
// partition starting with the word 0xFFFFACE1 is a marker, not response),
// convolved with a ring of the input blocks' spectra. The title's code
// computes no transform, so the layout is read off the assets, not off the
// code.
// shortcut: stereo and 512-frame convolutions, and the other block
// transforms, are not computed (the title activates none); their outputs are
// zeros. A command is computed where it is submitted, on the title's mixer
// thread.
#include "hle/audio/reverb.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <numbers>
#include <string>
#include <vector>

#include "bridge/simd.h"
#include "hle/audio/audio.h"
#include "hle/common.h"

namespace vicious::hle::audio {

// ---- The float kernels ------------------------------------------------------------------------
//
// Spectra are kept as separate real and imaginary arrays, so the shared
// float kernels (cpp\simd) take eight bins at a time: the sum of X*H over
// the partitions, each FFT stage's butterflies, the output's scale. Without
// VICIOUS_SIMD_FMA every lane does the same multiplies, adds and subtracts in
// the same order as one bin at a time, so the samples are the same to the
// bit either way. One partition is added at a time: measured on a Zen 4
// core, two or four at once are slower (the arrays a loop reads grow with
// them, past what the first cache holds) and fused adds no faster.

namespace {

constexpr std::string_view kTarget = "dsp";

constexpr int kPlain = 0, kVector = 1, kFused = 2;

struct Kinds {
    int mac = kPlain, flies = kPlain, scale = kPlain;
    bool vector = false;
    bool verify = false;
};

// The kinds VICIOUS_SIMD, VICIOUS_SIMD_AUDIO, VICIOUS_SIMD_FMA and
// VICIOUS_SIMD_VERIFY choose (read once for the process, cpp\simd\config.cpp).
const Kinds& kinds() {
    static const Kinds k = [] {
        const uint32_t bits = vicious_hle_float_kernels();
        Kinds out;
        if ((bits & 1) == 0) return out;
        out.vector = true;
        out.mac = (bits & 2) != 0 ? kFused : kVector;
        out.flies = kVector;
        out.scale = kVector;
        out.verify = (bits & 4) != 0;
        return out;
    }();
    return k;
}

bool same_bits(const float* a, const float* b, size_t n) { return std::memcmp(a, b, n * sizeof(float)) == 0; }

// VICIOUS_SIMD_VERIFY: a vector kernel's result differs from its reference
// (said once).
void differs(const char* kernel, bool differ) {
    static std::atomic<bool> warned{false};
    if (differ && !warned.exchange(true))
        log(Level::Warn, kTarget,
            std::string("VICIOUS_SIMD_VERIFY: the vector kernel differs from the reference kernel=") + kernel);
}

void complex_mac(float* yr, float* yi, const float* xr, const float* xi, const float* hr, const float* hi, size_t n) {
    const Kinds& k = kinds();
    if (!k.verify) return vicious_simd_complex_mac(yr, yi, xr, xi, hr, hi, n, k.mac);
    std::vector<float> wr(yr, yr + n), wi(yi, yi + n);
    vicious_simd_complex_mac(wr.data(), wi.data(), xr, xi, hr, hi, n, kPlain);
    vicious_simd_complex_mac(yr, yi, xr, xi, hr, hi, n, k.mac);
    if (k.mac == kFused) {
        // Fused results differ in the last bits; only a gross difference is one.
        const auto close_enough = [n](const float* a, const float* b) {
            for (size_t i = 0; i < n; ++i) {
                uint32_t ab, bb;
                std::memcpy(&ab, &a[i], 4);
                std::memcpy(&bb, &b[i], 4);
                if (ab == bb) continue;
                const float scale = std::max({std::fabs(a[i]), std::fabs(b[i]), 1.0f});
                if (!(std::fabs(a[i] - b[i]) <= 1e-4f * scale)) return false;
            }
            return true;
        };
        differs("complex_mac (fma)", !(close_enough(yr, wr.data()) && close_enough(yi, wi.data())));
    } else {
        differs("complex_mac", !same_bits(yr, wr.data(), n) || !same_bits(yi, wi.data(), n));
    }
}

void butterflies(float* ar, float* ai, float* br, float* bi, const float* wr, const float* wi, size_t n) {
    const Kinds& k = kinds();
    if (!k.verify) return vicious_simd_butterflies(ar, ai, br, bi, wr, wi, n, k.flies);
    std::vector<float> war(ar, ar + n), wai(ai, ai + n), wbr(br, br + n), wbi(bi, bi + n);
    vicious_simd_butterflies(war.data(), wai.data(), wbr.data(), wbi.data(), wr, wi, n, kPlain);
    vicious_simd_butterflies(ar, ai, br, bi, wr, wi, n, k.flies);
    differs("butterflies", !same_bits(ar, war.data(), n) || !same_bits(ai, wai.data(), n) ||
                               !same_bits(br, wbr.data(), n) || !same_bits(bi, wbi.data(), n));
}

void scale(float* out, const float* in, float factor, size_t n) {
    const Kinds& k = kinds();
    if (!k.verify) return vicious_simd_scale(out, in, factor, n, k.scale);
    std::vector<float> want(out, out + n);
    vicious_simd_scale(want.data(), in, factor, n, kPlain);
    vicious_simd_scale(out, in, factor, n, k.scale);
    differs("scale", !same_bits(out, want.data(), n));
}

// The transform's size, and the floats in one impulse response partition
// (bins 0..1024, interleaved re/im).
constexpr size_t kN = 2 * Convolver::kBlock;
// The first word of a trailing partition that is not response.
constexpr uint32_t kMarker = 0xFFFF'ACE1;

struct Stage {
    std::vector<float> wr, wi_forward, wi_inverse;
};

// Each stage's twiddles (stage s combines groups of 2 << s): (cos, -sin) of
// 2*pi*j/len for the forward transform, the real parts shared, the
// imaginary ones for forward and inverse.
struct Fft {
    std::vector<Stage> stages;
    std::vector<uint32_t> reversed;

    // In place over `re` and `im`, unnormalized: forward with e^(-2 pi i kn/N),
    // inverse with e^(+2 pi i kn/N).
    void run(float* re, float* im, bool inverse) const {
        for (size_t i = 0; i < kN; ++i) {
            const size_t j = reversed[i];
            if (i < j) {
                std::swap(re[i], re[j]);
                std::swap(im[i], im[j]);
            }
        }
        size_t len = 2;
        for (const Stage& stage : stages) {
            const size_t half = len / 2;
            const float* wi = inverse ? stage.wi_inverse.data() : stage.wi_forward.data();
            for (size_t start = 0; start < kN; start += len) {
                float *ar = re + start, *br = re + start + half;
                float *ai = im + start, *bi = im + start + half;
                if (half >= 8) {
                    butterflies(ar, ai, br, bi, stage.wr.data(), wi, half);
                } else {
                    for (size_t j = 0; j < half; ++j) {
                        const float wrj = stage.wr[j], wij = wi[j];
                        const float t0 = br[j] * wrj - bi[j] * wij, t1 = br[j] * wij + bi[j] * wrj;
                        br[j] = ar[j] - t0;
                        bi[j] = ai[j] - t1;
                        ar[j] += t0;
                        ai[j] += t1;
                    }
                }
            }
            len *= 2;
        }
    }
};

const Fft& fft() {
    static const Fft f = [] {
        Fft out;
        uint32_t bits = 0;
        while ((size_t(1) << bits) < kN) ++bits;
        std::vector<std::pair<float, float>> twiddles(kN / 2);
        for (size_t k = 0; k < kN / 2; ++k) {
            const double a = 2.0 * std::numbers::pi * double(k) / double(kN);
            twiddles[k] = {float(std::cos(a)), float(std::sin(a))};
        }
        for (size_t len = 2; len <= kN; len *= 2) {
            const size_t half = len / 2, step = kN / len;
            Stage s;
            for (size_t j = 0; j < half; ++j) {
                const auto [c, sn] = twiddles[j * step];
                s.wr.push_back(c);
                s.wi_forward.push_back(-sn);
                s.wi_inverse.push_back(sn);
            }
            out.stages.push_back(std::move(s));
        }
        out.reversed.resize(kN);
        for (uint32_t i = 0; i < uint32_t(kN); ++i) {
            uint32_t r = 0;
            for (uint32_t b = 0; b < bits; ++b) r |= ((i >> b) & 1u) << (bits - 1 - b);
            out.reversed[i] = r;
        }
        return out;
    }();
    return f;
}

// VICIOUS_REVERB_LEVEL: how many times the convolution comes out. 1 (the
// default) is the convolution itself: the transforms here are the plain ones,
// so the way back divides by their size. 2 is twice that (6 dB louder).
float reverb_level() {
    static const float level = [] {
        const auto v = env_trimmed("VICIOUS_REVERB_LEVEL");
        const bool twice = v && *v == "2";
        log(Level::Info, kTarget,
            std::string("reverb: the convolution comes out ") + (twice ? "twice as loud" : "as it is") +
                " (VICIOUS_REVERB_LEVEL)");
        return twice ? 2.0f : 1.0f;
    }();
    return level;
}

// Whether all of [v, v + n) is zero.
bool silent(const float* v, size_t n) {
    for (size_t i = 0; i < n; ++i)
        if (v[i] != 0.0f) return false;
    return true;
}

}  // namespace

std::unique_ptr<Convolver> Convolver::make(const float* ir, size_t len, float level) {
    size_t partitions = len / kN;
    if (partitions > 0) {
        uint32_t first;
        std::memcpy(&first, &ir[(partitions - 1) * kN], 4);
        if (first == kMarker) --partitions;
    }
    if (partitions == 0) return nullptr;
    auto c = std::unique_ptr<Convolver>(new Convolver());
    // An infinity or NaN in the response would reach every block it touches:
    // such a value is left out, the rest of the response stays.
    size_t left_out = 0;
    const auto number = [&left_out](float v) {
        if (std::isfinite(v)) return v;
        ++left_out;
        return 0.0f;
    };
    c->partitions_ = partitions;
    c->level_ = level > 0.0f ? level : reverb_level();
    c->ir_re_.resize(partitions * kBlock);
    c->ir_im_.resize(partitions * kBlock);
    for (size_t i = 0; i < partitions * kBlock; ++i) {
        c->ir_re_[i] = number(ir[2 * i]);
        c->ir_im_[i] = number(ir[2 * i + 1]);
    }
    if (left_out > 0)
        log(Level::Warn, kTarget,
            "reverb: values of an impulse response that are no numbers, left out values=" + std::to_string(left_out) +
                " of=" + std::to_string(partitions * kN));
    c->ir_silent_.resize(partitions);
    for (size_t p = 0; p < partitions; ++p)
        c->ir_silent_[p] = silent(&c->ir_re_[p * kBlock], kBlock) && silent(&c->ir_im_[p * kBlock], kBlock);
    c->ring_silent_.assign(partitions, 1);
    c->ring_re_.assign(partitions * kBlock, 0.0f);
    c->ring_im_.assign(partitions * kBlock, 0.0f);
    c->work_re_.assign(kN, 0.0f);
    c->work_im_.assign(kN, 0.0f);
    c->acc_re_.assign(kBlock, 0.0f);
    c->acc_im_.assign(kBlock, 0.0f);
    c->out_.assign(kBlock, 0.0f);
    c->spill_.assign(kBlock, 0.0f);
    c->half_ = c->half_of_response();
    // How loud the response is by itself: noise that is alike at every pitch
    // comes out this many times as loud (the square root of the response's
    // energy, which the spectra give: a bin and its mirror, bin 0 once).
    static std::atomic<uint32_t> taken{0};
    if (const uint32_t n = taken.fetch_add(1, std::memory_order_relaxed) + 1; n <= 40 || (n & (n - 1)) == 0) {
        double energy = 0;
        for (size_t i = 0; i < partitions * kBlock; ++i) {
            const double re = c->ir_re_[i], im = i % kBlock == 0 ? 0.0 : c->ir_im_[i];
            energy += (i % kBlock == 0 ? 1.0 : 2.0) * (re * re + im * im);
        }
        log(Level::Info, kTarget,
            "reverb: an impulse response taken seconds=" + fixed(double(partitions * kBlock) / 48'000.0, 2) +
                " noise_gain=" + fixed(std::sqrt(energy / double(kN)) * c->level_, 3) + " level=" +
                fixed(c->level_, 0) + " count=" + std::to_string(n));
    }
    static std::once_flag said;
    std::call_once(said, [&] {
        log(Level::Info, kTarget,
            std::string("reverb: each block adds what the last one's convolution left for it (the response sits in ") +
                (c->half_ == Half::Late ? "the second half)" : c->half_ == Half::Early ? "the first half)" : "neither half: off)"));
    });
    return c;
}

// Read off the response itself: the energy of each half over the first
// partitions (the rest decay alike). A half needs 90 % of it.
Convolver::Half Convolver::half_of_response() const {
    const Fft& f = fft();
    std::vector<float> re(kN), im(kN);
    double first = 0, second = 0;
    for (size_t p = 0; p < std::min<size_t>(partitions_, 4); ++p) {
        const float *hr = &ir_re_[p * kBlock], *hi = &ir_im_[p * kBlock];
        // Bin 0's second word may carry the last bin; both are left out here.
        re[0] = hr[0];
        im[0] = re[kBlock] = im[kBlock] = 0.0f;
        for (size_t b = 1; b < kBlock; ++b) {
            re[b] = re[kN - b] = hr[b];
            im[b] = hi[b];
            im[kN - b] = -hi[b];
        }
        f.run(re.data(), im.data(), true);
        for (size_t i = 0; i < kBlock; ++i) {
            first += double(re[i]) * re[i];
            second += double(re[kBlock + i]) * re[kBlock + i];
        }
    }
    const double share = first + second > 0 ? second / (first + second) : 0.5;
    return share >= 0.9 ? Half::Late : share <= 0.1 ? Half::Early : Half::Neither;
}

// One block: `output` is this block's 1024 samples of the convolution, with
// what the block before left for it, scaled by the gain ramping from gains[0]
// to gains[1]. A silent block of input, or of the response, adds nothing but
// zeros: its products are left out, and with none left the way back too.
void Convolver::process(const float* input, const float gains[2], float* output) {
    const Fft& f = fft();
    float *wr = work_re_.data(), *wi = work_im_.data();
    // An input sample that is no number is silence: it would stay in the ring
    // for as many blocks as there are partitions.
    for (size_t i = 0; i < kBlock; ++i) wr[i] = std::isfinite(input[i]) ? input[i] : 0.0f;
    ring_silent_[pos_] = silent(wr, kBlock);
    if (!ring_silent_[pos_]) {
        std::fill(wr + kBlock, wr + kN, 0.0f);
        std::fill(wi, wi + kN, 0.0f);
        f.run(wr, wi, false);
        std::memcpy(&ring_re_[pos_ * kBlock], wr, kBlock * sizeof(float));
        std::memcpy(&ring_im_[pos_ * kBlock], wi, kBlock * sizeof(float));
    }

    std::fill(acc_re_.begin(), acc_re_.end(), 0.0f);
    std::fill(acc_im_.begin(), acc_im_.end(), 0.0f);
    bool any = false;
    for (size_t p = 0; p < partitions_; ++p) {
        const size_t t = (pos_ + partitions_ - p) % partitions_;
        if (ring_silent_[t] || ir_silent_[p]) continue;
        any = true;
        complex_mac(acc_re_.data(), acc_im_.data(), &ring_re_[t * kBlock], &ring_im_[t * kBlock], &ir_re_[p * kBlock],
                    &ir_im_[p * kBlock], kBlock);
    }

    if (any) {
        std::memcpy(wr, acc_re_.data(), kBlock * sizeof(float));
        std::memcpy(wi, acc_im_.data(), kBlock * sizeof(float));
        wr[kBlock] = 0.0f;
        wi[kBlock] = 0.0f;
        for (size_t b = 1; b < kBlock; ++b) {
            wr[kN - b] = acc_re_[b];
            wi[kN - b] = -acc_im_[b];
        }
        f.run(wr, wi, true);
    } else {
        std::fill(wr, wr + kN, 0.0f);
    }

    const float factor = level_ / float(kN);
    const size_t own = half_ == Half::Early ? 0 : kBlock;
    if (half_ != Half::Neither) {
        const float* next = wr + (kBlock - own);
        for (size_t i = 0; i < kBlock; ++i) {
            wr[own + i] += spill_[i];
            spill_[i] = next[i];
        }
    }
    scale(out_.data(), wr + own, factor, kBlock);
    const float g0 = gains[0], g1 = gains[1];
    for (size_t i = 0; i < kBlock; ++i) {
        const float g = g0 + (g1 - g0) * float(i) / float(kBlock);
        const float v = out_[i] * g;
        // (an input or a gain too large for a float's range: silence, not a
        // value that stays in the title's mixer)
        output[i] = std::isfinite(v) ? v : 0.0f;
    }
    pos_ = (pos_ + 1) % partitions_;
}

namespace {

constexpr int32_t S_OK_ = 0;
constexpr int32_t kInvalidArg = int32_t(0x80070057u);
constexpr int32_t kPointer = int32_t(0x80004003u);
constexpr int32_t kOutOfMemory = int32_t(0x8007000Eu);

constexpr uint32_t kConvolution = 1;
// Option bits that need a stereo stream, and one convolution refuses.
constexpr uint32_t kStereoOptions = 2 | 8;
constexpr uint32_t kNotForConvolution = 4;

struct Dsp {
    uint32_t max_streams;
    std::mutex lock;
    uint32_t active = 0;
};

#pragma pack(push, 1)
// What activation describes.
struct StreamDesc {
    uint32_t kind;
    uint32_t options;
    uint32_t frames;
    uint32_t channels;
    uint32_t ir_floats;
    const float* ir;
};
#pragma pack(pop)

// The status block a stream's owner polls.
struct Status {
    uint32_t submitted;
    uint32_t completed;
    uint32_t reserved;
    int32_t result;
};

struct Stream {
    Dsp* dsp;
    uint32_t frames;
    uint32_t channels;
    std::unique_ptr<Status> status;
    // A mono convolution of 1024-frame blocks, computed here; none for every
    // other stream, whose output is silence.
    std::unique_ptr<Convolver> conv;
};

// One block of work.
struct Command {
    float gains[2];
    const float* input;
    float* output;
    uint64_t reserved;
};

int32_t WINAPI XDspConnectWithMaximumStreamLimit(void* base, uint32_t base_length, uint32_t ir_seconds,
                                                 uint32_t max_streams, uint32_t max_channels, Dsp** out) {
    if (!base || base_length < 0x1'0000 || base_length > 0x1F40'0000 || ir_seconds > 0x80 || max_streams > 0x100 ||
        max_channels > 2)
        return kInvalidArg;
    if (!out) return kPointer;
    log(Level::Debug, kTarget,
        "audio DSP: connected base_length=" + std::to_string(base_length) + " ir_seconds=" + std::to_string(ir_seconds) +
            " max_streams=" + std::to_string(max_streams) + " max_channels=" + std::to_string(max_channels));
    auto* dsp = new Dsp{max_streams};
    *out = dsp;
    return S_OK_;
}

int32_t WINAPI XDspDisconnect(Dsp* dsp) {
    if (!dsp) return kInvalidArg;
    delete dsp;
    return S_OK_;
}

bool valid(const StreamDesc& desc) {
    const uint32_t kind = desc.kind, options = desc.options, frames = desc.frames, channels = desc.channels;
    const bool shape = kind == kConvolution
                           ? (channels >= 1 && channels <= 2) && (frames == 0x200 || frames == 0x400) &&
                                 (options & kNotForConvolution) == 0
                           : channels == 1 && (frames == 0x200 || frames == 0x400 || frames == 0x800);
    return shape && ((options & kStereoOptions) == 0 || channels == 2);
}

int32_t WINAPI XDspActivate(Dsp* dsp, const StreamDesc* desc, const Status** status, Stream** stream) {
    if (!status || !stream) return kPointer;
    if (!dsp || !desc) return kInvalidArg;
    StreamDesc d;
    std::memcpy(&d, desc, sizeof d);
    if (!valid(d)) return kInvalidArg;
    if (enabled(Level::Trace, kTarget))
        log(Level::Trace, kTarget,
            "audio DSP stream: activated kind=" + std::to_string(d.kind) + " options=" + std::to_string(d.options) +
                " frames=" + std::to_string(d.frames) + " channels=" + std::to_string(d.channels));
    {
        std::lock_guard g(dsp->lock);
        if (dsp->active >= dsp->max_streams) return kOutOfMemory;
        dsp->active += 1;
    }
    std::unique_ptr<Convolver> conv;
    // The title's impulse response, ir_floats floats, read (copied) here at
    // activation as the hardware takes it.
    if (d.kind == kConvolution && d.channels == 1 && d.frames == Convolver::kBlock && d.ir && d.ir_floats != 0)
        conv = Convolver::make(d.ir, d.ir_floats);
    auto* s = new Stream{dsp, d.frames, d.channels, std::make_unique<Status>(Status{0, 0, 0, S_OK_}), std::move(conv)};
    *status = s->status.get();
    *stream = s;
    return S_OK_;
}

int32_t WINAPI XDspDeactivate(Stream* stream) {
    if (!stream) return kInvalidArg;
    // The connection outlives its streams.
    {
        std::lock_guard g(stream->dsp->lock);
        stream->dsp->active -= 1;
    }
    delete stream;
    return S_OK_;
}

// Completes the command at once: a mono 1024-frame convolution's output is
// computed; any other stream's is silence.
int32_t WINAPI XDspSubmitCommand(Stream* stream, const Command* command, uint32_t* ticket) {
    if (!stream || !command) return kInvalidArg;
    if (command->output) {
        if (stream->conv && command->input) {
            // The title's input and output buffers each hold one block of the
            // stream (1024 mono frames) and are apart.
            stream->conv->process(command->input, command->gains, command->output);
        } else {
            std::memset(command->output, 0, size_t(stream->frames) * stream->channels * sizeof(float));
        }
    }
    // The output is written before the status says the command completed.
    std::atomic_thread_fence(std::memory_order_release);
    volatile Status* status = stream->status.get();
    const uint32_t next = status->submitted + 1;
    status->submitted = next;
    status->result = S_OK_;
    status->completed = next;
    if (ticket) *ticket = next;
    return S_OK_;
}

}  // namespace

const Module& reverb_module() {
    static const Module m{"dsp",
                          {"chad.dll"},
                          {exported("XDspConnectWithMaximumStreamLimit", XDspConnectWithMaximumStreamLimit),
                           exported("XDspDisconnect", XDspDisconnect), exported("XDspActivate", XDspActivate),
                           exported("XDspDeactivate", XDspDeactivate), exported("XDspSubmitCommand", XDspSubmitCommand)}};
    return m;
}

}  // namespace vicious::hle::audio
