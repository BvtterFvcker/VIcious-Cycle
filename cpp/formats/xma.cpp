// XMA2, the console's hardware audio codec: mono or stereo WMA Pro frames of
// 512 samples per channel, packed into 2048-byte packets.
//
// A packet starts with a 32-bit header (MSB first): the number of frames that
// begin in it (6 bits), the number of bits that finish the previous frame
// before the first new one (15), metadata (3) and how many packets of other
// streams follow before this stream's next packet (8). Every frame starts with
// its length in bits (15) and ends with a "more frames" bit.
//
// The frame decoder follows FFmpeg's wmaprodec.c (LGPL-2.1-or-later, used
// under GPL-3.0-or-later) restricted to what XMA needs: at most two
// channels, four subframe sizes (512 down to 128), no LFE channel.
#include "bridge/formats.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <new>
#include <vector>

#include "formats/xma_tables.h"

namespace {

using namespace xma_tables;

constexpr size_t kPacketBytes = VICIOUS_XMA_PACKET_BYTES;
constexpr size_t kPacketBits = kPacketBytes * 8;
constexpr size_t kHeaderBits = 32;
constexpr size_t kFrame = VICIOUS_XMA_FRAME_SAMPLES;
constexpr uint32_t kLengthBits = 15;
constexpr size_t kMinSubframe = VICIOUS_XMA_SUBFRAME_SAMPLES;  // 512 >> 2
constexpr size_t kBlockSizes = 3;
constexpr size_t kMaxBands = 29;
constexpr size_t kMaxSubframes = 32;
constexpr double kPi = 3.14159265358979323846;

// ---- packets -------------------------------------------------------------------------------

bool packet(const uint8_t* data, size_t len, size_t index, vicious_xma_packet_t& out) {
    if (index > SIZE_MAX / kPacketBytes) return false;
    const size_t start = index * kPacketBytes;
    if (start > len || len - start < 4) return false;
    const uint8_t* b = data + start;
    const uint32_t h = uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 | uint32_t(b[2]) << 8 | b[3];
    out = {h >> 26, (h >> 11) & 0x7fff, h & 0xff};
    return true;
}

// Bit positions in a buffer of packets, skipping each packet's header and
// the packets of other streams.
struct Cursor {
    const uint8_t* data;
    size_t len;
    size_t pos;

    bool bit(uint32_t& out) {
        if (pos % kPacketBits == 0) {
            // Leaving a packet: jump over the other streams' packets.
            const size_t previous = pos / kPacketBits;
            if (previous > 0) {
                vicious_xma_packet_t p;
                if (!packet(data, len, previous - 1, p)) return false;
                pos = (previous + p.skip) * kPacketBits;
            }
            pos += kHeaderBits;
        }
        if (pos / 8 >= len) return false;
        out = (data[pos / 8] >> (7 - pos % 8)) & 1;
        ++pos;
        return true;
    }

    bool bits(uint32_t n, uint32_t& out) {
        uint32_t v = 0;
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t b;
            if (!bit(b)) return false;
            v = v << 1 | b;
        }
        out = v;
        return true;
    }
};

// Where the frame after the one at start..end begins: right after it, unless
// it was the last frame to begin in its packet and the rest of that packet is
// padding.
bool next_frame(const uint8_t* data, size_t len, size_t start, size_t end, size_t& out) {
    const size_t index = start / kPacketBits;
    vicious_xma_packet_t header;
    if (!packet(data, len, index, header)) return false;
    size_t at = index * kPacketBits + kHeaderBits + header.first_frame_bit;
    uint32_t number = 0;
    while (at < start) {
        Cursor cursor{data, len, at};
        uint32_t bits;
        if (!cursor.bits(kLengthBits, bits)) return false;
        // A length that does not cover its own field is not a frame (a zero
        // length would never move `at`).
        if (bits <= kLengthBits) return false;
        at += bits;
        ++number;
    }
    const bool last = number + 1 >= header.frames;
    if (end % kPacketBits == 0 || (last && end / kPacketBits == index)) {
        // The next frame begins in the next packet of this stream.
        vicious_xma_packet_t here;
        if (!packet(data, len, (end - 1) / kPacketBits, here)) return false;
        const size_t next = (end - 1) / kPacketBits + 1 + here.skip;
        vicious_xma_packet_t h;
        if (!packet(data, len, next, h)) return false;
        end = next * kPacketBits + kHeaderBits + h.first_frame_bit;
    }
    if (end / 8 >= len) return false;
    out = end;
    return true;
}

// ---- bitstream inside a frame ------------------------------------------------------------

struct Bits {
    const uint8_t* data;
    size_t len;
    size_t pos, end;

    uint32_t peek32() const {
        uint64_t v = 0;
        const size_t byte = pos / 8;
        for (size_t i = 0; i < 5; ++i) v = v << 8 | (byte + i < len ? data[byte + i] : 0);
        return uint32_t(v << (24 + pos % 8) >> 32);
    }
    uint32_t read(uint32_t n) {
        if (n == 0) return 0;
        const uint32_t v = peek32() >> (32 - n);
        pos += n;
        return v;
    }
    bool bit() { return read(1) != 0; }
    int32_t sign(uint32_t n) { return int32_t(read(n) << (32 - n)) >> (32 - n); }
    bool overread() const { return pos > end; }
};

// A prefix code built like FFmpeg's ff_vlc_init_from_lengths: codes are handed
// out in table order, each the next free one of its length.
struct Vlc {
    struct Code {
        uint32_t code;
        uint8_t len;
        int32_t symbol;
    };
    std::vector<Code> codes;

    void add(int32_t symbol, uint8_t len, uint64_t& code) {
        codes.push_back({uint32_t(code), len, symbol});
        code += uint64_t(1) << (32 - len);
    }
    int32_t read(Bits& b) const {
        const uint32_t v = b.peek32();
        // The last code at or below v.
        const auto it = std::upper_bound(codes.begin(), codes.end(), v, [](uint32_t x, const Code& c) { return x < c.code; });
        const Code& c = *(it - 1);
        b.pos += c.len;
        return c.symbol;
    }
};

struct Codes {
    Vlc scale, scale_rl, coef[2], vec4, vec2, vec1;
};

const Codes& codes() {
    static const Codes c = [] {
        Codes k;
        auto pairs = [](Vlc& v, const Pair* t, size_t n, int32_t offset) {
            uint64_t code = 0;
            for (size_t i = 0; i < n; ++i) v.add(int32_t(t[i].symbol) + offset, t[i].len, code);
        };
        pairs(k.scale, SCALE, std::size(SCALE), -60);
        pairs(k.scale_rl, SCALE_RL, std::size(SCALE_RL), 0);
        uint64_t code = 0;
        for (size_t i = 0; i < std::size(COEF0_SYMS); ++i) k.coef[0].add(COEF0_SYMS[i], COEF0_LENS[i], code);
        pairs(k.coef[1], COEF1, std::size(COEF1), 0);
        code = 0;
        for (size_t i = 0; i < std::size(VEC4_SYMS); ++i) k.vec4.add(int32_t(VEC4_SYMS[i]) - 1, VEC4_LENS[i], code);
        pairs(k.vec2, VEC2, std::size(VEC2), -1);
        pairs(k.vec1, VEC1, std::size(VEC1), 0);
        return k;
    }();
    return c;
}

// ff_wma_get_large_val.
uint32_t large_value(Bits& b) {
    uint32_t n = 8;
    if (b.bit()) {
        n += 8;
        if (b.bit()) {
            n += 8;
            if (b.bit()) n += 7;
        }
    }
    return b.read(n);
}

uint32_t log2(size_t v) {
    v = std::max<size_t>(v, 1);
    uint32_t r = 0;
    while (v >>= 1) ++r;
    return r;
}

// ---- the inverse transform -----------------------------------------------------------------

// In-place radix-2 forward DFT (exp(-2 pi i nk/N)).
void fft(double* re, double* im, size_t n) {
    size_t j = 0;
    for (size_t i = 1; i < n; ++i) {
        size_t bit = n >> 1;
        while (j & bit) {
            j ^= bit;
            bit >>= 1;
        }
        j |= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double angle = -2.0 * kPi / double(len);
        const double ws = std::sin(angle), wc = std::cos(angle);
        for (size_t start = 0; start < n; start += len) {
            double cr = 1.0, ci = 0.0;
            for (size_t k = 0; k < len / 2; ++k) {
                const size_t a = start + k, b = start + k + len / 2;
                const double tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] = re[a] + tr;
                im[a] = im[a] + ti;
                const double nr = cr * wc - ci * ws, ni = cr * ws + ci * wc;
                cr = nr;
                ci = ni;
            }
        }
    }
}

// Half-length inverse MDCT as FFmpeg defines it (av_tx MDCT, inverse): n
// coefficients to the middle n samples of the 2n-sample window, negated and
// scaled by `scale`. Computed as a DCT-IV through an n/2-point complex FFT.
// (imdct_half below: the same through tables, for the decoder's sizes.)
void imdct_half_direct(const float* input, size_t n, float* out, float scale) {
    const size_t m = n / 2;
    double re[kFrame / 2], im[kFrame / 2];
    for (size_t k = 0; k < m; ++k) {
        const double a = input[2 * k], b = input[n - 1 - 2 * k];
        const double angle = -kPi * double(k) / double(n);
        const double s = std::sin(angle), c = std::cos(angle);
        re[k] = a * c - b * s;
        im[k] = a * s + b * c;
    }
    fft(re, im, m);
    for (size_t k = 0; k < m; ++k) {
        const double angle = -kPi * double(4 * k + 1) / double(4 * n);
        const double s = std::sin(angle), c = std::cos(angle);
        const double wr = re[k] * c - im[k] * s, wi = re[k] * s + im[k] * c;
        // DCT-IV: c[2k] = Re, c[n-1-2k] = -Im; output j is c[n-1-j].
        out[n - 1 - 2 * k] = float(wr) * scale;
        out[2 * k] = -float(wi) * scale;
    }
}

// imdct_half_direct's values for one size n, computed once: the twiddles
// before and after the FFT from the same expressions, the FFT's swaps from
// the same bit-reversal loop, and each FFT stage's twiddles from the same
// recurrence (from 1, 0, the same for every block of a stage). The same
// doubles meet in the same order, so the output is bit for bit the same.
struct Imdct {
    size_t n = 0;
    std::vector<double> pre_c, pre_s, post_c, post_s;
    std::vector<std::pair<uint16_t, uint16_t>> swaps;
    // Stage by stage (len 2, 4, ..., n/2), len/2 values each.
    std::vector<double> twiddle_r, twiddle_i;
};

Imdct imdct_for(size_t n) {
    Imdct t;
    t.n = n;
    const size_t m = n / 2;
    for (size_t k = 0; k < m; ++k) {
        const double angle = -kPi * double(k) / double(n);
        t.pre_s.push_back(std::sin(angle));
        t.pre_c.push_back(std::cos(angle));
    }
    for (size_t k = 0; k < m; ++k) {
        const double angle = -kPi * double(4 * k + 1) / double(4 * n);
        t.post_s.push_back(std::sin(angle));
        t.post_c.push_back(std::cos(angle));
    }
    size_t j = 0;
    for (size_t i = 1; i < m; ++i) {
        size_t bit = m >> 1;
        while (j & bit) {
            j ^= bit;
            bit >>= 1;
        }
        j |= bit;
        if (i < j) t.swaps.emplace_back(uint16_t(i), uint16_t(j));
    }
    for (size_t len = 2; len <= m; len <<= 1) {
        const double angle = -2.0 * kPi / double(len);
        const double ws = std::sin(angle), wc = std::cos(angle);
        double cr = 1.0, ci = 0.0;
        for (size_t k = 0; k < len / 2; ++k) {
            t.twiddle_r.push_back(cr);
            t.twiddle_i.push_back(ci);
            const double nr = cr * wc - ci * ws, ni = cr * ws + ci * wc;
            cr = nr;
            ci = ni;
        }
    }
    return t;
}

// The tables of n, for the decoder's subframe sizes; null for any other.
const Imdct* imdct_tables(size_t n) {
    static const Imdct sizes[kBlockSizes] = {imdct_for(kMinSubframe), imdct_for(kMinSubframe * 2),
                                             imdct_for(kMinSubframe * 4)};
    for (const Imdct& t : sizes)
        if (t.n == n) return &t;
    return nullptr;
}

void imdct_half(const float* input, size_t n, float* out, float scale) {
    const Imdct* t = imdct_tables(n);
    if (!t) {
        imdct_half_direct(input, n, out, scale);
        return;
    }
    const size_t m = n / 2;
    double re[kFrame / 2], im[kFrame / 2];
    for (size_t k = 0; k < m; ++k) {
        const double a = input[2 * k], b = input[n - 1 - 2 * k];
        const double s = t->pre_s[k], c = t->pre_c[k];
        re[k] = a * c - b * s;
        im[k] = a * s + b * c;
    }
    for (const auto& [i, j] : t->swaps) {
        std::swap(re[i], re[j]);
        std::swap(im[i], im[j]);
    }
    const double* wr = t->twiddle_r.data();
    const double* wi = t->twiddle_i.data();
    for (size_t len = 2; len <= m; len <<= 1) {
        const size_t half = len / 2;
        for (size_t start = 0; start < m; start += len) {
            for (size_t k = 0; k < half; ++k) {
                const size_t a = start + k, b = start + k + half;
                const double cr = wr[k], ci = wi[k];
                const double tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] = re[a] + tr;
                im[a] = im[a] + ti;
            }
        }
        wr += half;
        wi += half;
    }
    for (size_t k = 0; k < m; ++k) {
        const double s = t->post_s[k], c = t->post_c[k];
        const double wr_k = re[k] * c - im[k] * s, wi_k = re[k] * s + im[k] * c;
        // DCT-IV: c[2k] = Re, c[n-1-2k] = -Im; output j is c[n-1-j].
        out[n - 1 - 2 * k] = float(wr_k) * scale;
        out[2 * k] = -float(wi_k) * scale;
    }
}

// ff_sine_windows: the rising half of a sine window of length n.
struct Windows {
    std::vector<float> w[3];
};
const Windows& windows() {
    static const Windows w = [] {
        Windows k;
        for (size_t i = 0; i < 3; ++i) {
            const size_t n = size_t(128) << i;
            k.w[i].resize(n);
            for (size_t j = 0; j < n; ++j) k.w[i][j] = float(std::sin((double(j) + 0.5) * kPi / (2.0 * double(n))));
        }
        return k;
    }();
    return w;
}

// FFmpeg's vector_fmul_window in place: the first half of `block` holds the
// previous block's tail, the second half the current block's head.
void window_overlap(float* block, size_t size, const float* window) {
    const size_t len = size / 2;
    for (size_t k = 0; k < len; ++k) {
        const size_t i = k, j = 2 * len - 1 - k;
        const float s0 = block[i], s1 = block[2 * len - 1 - k];
        const float wi = window[i], wj = window[j];
        block[i] = s0 * wj - s1 * wi;
        block[j] = s0 * wi + s1 * wj;
    }
}

// The clamped value to i16, NaN as 0.
int16_t to_i16(float v) {
    const float r = std::round(v * 32768.0f);
    if (std::isnan(r)) return 0;
    return int16_t(std::clamp(r, -32768.0f, 32767.0f));
}

int32_t wrap_add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t wrap_sub(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
int32_t wrap_mul(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }

// ---- the frame decoder ---------------------------------------------------------------------

struct Channel {
    size_t prev_block_len = kFrame;
    bool transmit_coefs = false;
    size_t num_subframes = 0;
    size_t subframe_len[kMaxSubframes] = {};
    size_t cur_subframe = 0;
    size_t decoded_samples = 0;
    int32_t quant_step = 0;
    bool reuse_sf = false;
    int32_t scale_factor_step = 1;
    int32_t max_scale_factor = 0;
    int32_t saved_scale_factors[2][kMaxBands] = {};
    size_t scale_factor_idx = 0;
    size_t scale_factors = 0;  // which of the two saved sets this subframe uses
    size_t table_idx = 0;
    size_t num_vec_coeffs = 0;
    float coeffs[kFrame] = {};
    // The frame's output, then half a frame of overlap for the next one.
    float out[kFrame + kFrame / 2] = {};
};

}  // namespace

struct vicious_xma_decoder {
    size_t channels;
    size_t num_sfb[kBlockSizes];
    size_t sfb_offsets[kBlockSizes][kMaxBands + 1];
    size_t sf_offsets[kBlockSizes][kBlockSizes][kMaxBands];
    Channel ch[2];
    // Per subframe.
    size_t subframe_len = kFrame;
    size_t channels_for_cur_subframe = 0;
    size_t channel_indexes[2] = {0, 1};
    size_t num_bands = 0;
    size_t table_idx = 0;
    uint32_t esc_len = 0;
    bool transmit_num_vec_coeffs = false;
    bool transform = false;
    bool transform_band[kMaxBands] = {};
    bool parsed_all_subframes = false;

    vicious_xma_decoder(size_t ch_count, uint32_t sample_rate) {
        channels = std::clamp<size_t>(ch_count, 1, 2);
        const size_t rate = sample_rate > 44100 ? 48000 : sample_rate > 32000 ? 44100 : sample_rate > 24000 ? 32000 : 24000;
        std::memset(sfb_offsets, 0, sizeof sfb_offsets);
        std::memset(num_sfb, 0, sizeof num_sfb);
        for (size_t i = 0; i < kBlockSizes; ++i) {
            const size_t len = kFrame >> i;
            size_t* offsets = sfb_offsets[i];
            size_t band = 1;
            for (size_t f = 0; f < std::min<size_t>(std::size(CRITICAL_FREQ), kMaxBands - 1); ++f) {
                if (offsets[band - 1] >= len) break;
                const size_t offset = ((len * 2 * CRITICAL_FREQ[f]) / rate + 2) & ~size_t(3);
                if (offset > offsets[band - 1]) {
                    offsets[band] = offset;
                    ++band;
                }
                if (offset >= len) break;
            }
            offsets[band - 1] = len;
            num_sfb[i] = band - 1;
        }
        std::memset(sf_offsets, 0, sizeof sf_offsets);
        for (size_t i = 0; i < kBlockSizes; ++i) {
            for (size_t b = 0; b < num_sfb[i]; ++b) {
                const size_t offset = ((sfb_offsets[i][b] + sfb_offsets[i][b + 1] - 1) << i) >> 1;
                for (size_t x = 0; x < kBlockSizes; ++x) {
                    size_t v = 0;
                    while (v + 1 < kMaxBands && (sfb_offsets[x][v + 1] << x) < offset) ++v;
                    sf_offsets[i][x][b] = v;
                }
            }
        }
    }

    void reset() {
        ch[0] = Channel{};
        ch[1] = Channel{};
    }

    int decode(const uint8_t* data, size_t len, size_t bits, int16_t* out) {
        Bits b{data, len, 0, bits};
        const size_t frame_len = b.read(kLengthBits);
        const int result = frame(b, frame_len);
        if (result != VICIOUS_XMA_OK) {
            // Whatever the frame held is lost; keep the stream's timing.
            for (size_t c = 0; c < channels; ++c) std::fill(std::begin(ch[c].out), std::end(ch[c].out), 0.0f);
        }
        size_t k = 0;
        for (size_t i = 0; i < kFrame; ++i) {
            for (size_t c = 0; c < channels; ++c) out[k++] = to_i16(ch[c].out[i]);
        }
        for (size_t c = 0; c < channels; ++c) std::memmove(ch[c].out, ch[c].out + kFrame, sizeof(float) * (kFrame / 2));
        return result;
    }

    void flush(int16_t* out) {
        size_t k = 0;
        for (size_t i = 0; i < kFrame / 2; ++i) {
            for (size_t c = 0; c < channels; ++c) out[k++] = to_i16(ch[c].out[i]);
        }
        reset();
    }

    int frame(Bits& b, size_t len) {
        if (int r = tile_header(b)) return r;
        // Post-processing transform.
        if (channels > 1 && b.bit() && b.bit()) b.read(uint32_t(channels * channels * 4));
        // Dynamic range compression gain, unused.
        b.read(8);
        if (b.bit()) {
            // Trim at start and end, which only WMA Pro files apply.
            if (b.bit()) b.read(log2(kFrame * 2));
            if (b.bit()) b.read(log2(kFrame * 2));
        }
        parsed_all_subframes = false;
        for (size_t c = 0; c < channels; ++c) {
            ch[c].decoded_samples = 0;
            ch[c].cur_subframe = 0;
            ch[c].reuse_sf = false;
        }
        while (!parsed_all_subframes) {
            if (int r = subframe(b)) return r;
        }
        // FFmpeg flags len != consumed + 2 but keeps the samples; so do we.
        if (b.overread() || b.pos > len) return VICIOUS_XMA_FRAME_OVERREAD;
        return VICIOUS_XMA_OK;
    }

    int subframe_length(Bits& b, size_t offset, size_t& out) {
        if (offset == kFrame - kMinSubframe) {
            out = kMinSubframe;
            return VICIOUS_XMA_OK;
        }
        // Four subframe sizes: a 1-bit "not maximal", then 1 bit of shift.
        uint32_t shift = 0;
        if (b.bit()) shift = 1 + b.read(1);
        const size_t len = kFrame >> shift;
        if (len < kMinSubframe) return VICIOUS_XMA_SUBFRAME_LENGTH;
        out = len;
        return VICIOUS_XMA_OK;
    }

    int tile_header(Bits& b) {
        size_t num_samples[2] = {0, 0};
        bool contains[2] = {false, false};
        size_t channels_for_cur = channels;
        size_t min_channel_len = 0;
        for (size_t c = 0; c < channels; ++c) ch[c].num_subframes = 0;
        const bool fixed = b.bit();
        for (;;) {
            for (size_t c = 0; c < channels; ++c) {
                contains[c] = num_samples[c] == min_channel_len &&
                              (fixed || channels_for_cur == 1 || min_channel_len == kFrame - kMinSubframe || b.bit());
            }
            size_t len;
            if (int r = subframe_length(b, min_channel_len, len)) return r;
            min_channel_len += len;
            for (size_t c = 0; c < channels; ++c) {
                Channel& k = ch[c];
                if (contains[c]) {
                    if (k.num_subframes >= kMaxSubframes) return VICIOUS_XMA_TOO_MANY_SUBFRAMES;
                    k.subframe_len[k.num_subframes] = len;
                    num_samples[c] += len;
                    ++k.num_subframes;
                    if (num_samples[c] > kFrame) return VICIOUS_XMA_CHANNEL_TOO_LONG;
                } else if (num_samples[c] <= min_channel_len) {
                    if (num_samples[c] < min_channel_len) {
                        channels_for_cur = 0;
                        min_channel_len = num_samples[c];
                    }
                    ++channels_for_cur;
                }
            }
            if (min_channel_len >= kFrame || b.overread()) break;
        }
        if (b.overread()) return VICIOUS_XMA_TILE_HEADER;
        return VICIOUS_XMA_OK;
    }

    int channel_transform(Bits& b) {
        transform = false;
        if (channels == 1) return VICIOUS_XMA_OK;
        if (b.bit()) return VICIOUS_XMA_TRANSFORM_BIT;
        // One group holding every channel of the subframe.
        if (channels_for_cur_subframe == 2) {
            if (b.bit()) {
                if (b.bit()) return VICIOUS_XMA_TRANSFORM_TYPE;
            } else {
                transform = true;
            }
        }
        if (transform) {
            if (!b.bit()) {
                for (size_t i = 0; i < num_bands; ++i) transform_band[i] = b.bit();
            } else {
                std::fill(std::begin(transform_band), std::end(transform_band), true);
            }
        }
        return VICIOUS_XMA_OK;
    }

    int coefficients(Bits& b, size_t c) {
        const Codes& k = codes();
        const size_t table = b.bit() ? 1 : 0;
        const uint16_t* run = table == 1 ? COEF1_RUN : COEF0_RUN;
        const float* level = table == 1 ? COEF1_LEVEL : COEF0_LEVEL;
        Channel& h = ch[c];
        bool rl_mode = false;
        size_t cur = 0, num_zeros = 0;
        while ((transmit_num_vec_coeffs || !rl_mode) && cur + 3 < h.num_vec_coeffs) {
            uint32_t vals[4] = {0, 0, 0, 0};
            const int32_t idx = k.vec4.read(b);
            if (idx < 0) {
                for (size_t i = 0; i < 4; i += 2) {
                    const int32_t idx2 = k.vec2.read(b);
                    if (idx2 < 0) {
                        for (size_t v = i; v < i + 2; ++v) {
                            uint32_t x = uint32_t(k.vec1.read(b));
                            if (x == std::size(VEC1) - 1) x += large_value(b);
                            vals[v] = x;
                        }
                    } else {
                        vals[i] = uint32_t(idx2 >> 4);
                        vals[i + 1] = uint32_t(idx2 & 0xf);
                    }
                }
            } else {
                vals[0] = uint32_t(idx >> 12);
                vals[1] = uint32_t((idx >> 8) & 0xf);
                vals[2] = uint32_t((idx >> 4) & 0xf);
                vals[3] = uint32_t(idx & 0xf);
            }
            for (uint32_t v : vals) {
                if (v != 0) {
                    const bool negative = !b.bit();
                    h.coeffs[cur] = negative ? -float(v) : float(v);
                    num_zeros = 0;
                } else {
                    h.coeffs[cur] = 0.0f;
                    ++num_zeros;
                    rl_mode |= num_zeros > (subframe_len >> 8);
                }
                ++cur;
            }
            if (b.overread()) return VICIOUS_XMA_VECTOR_COEFFICIENTS;
        }
        if (cur < subframe_len) {
            std::fill(h.coeffs + cur, h.coeffs + subframe_len, 0.0f);
            // ff_wma_run_level_decode, version 1.
            const size_t mask = subframe_len - 1;
            size_t offset = cur;
            while (offset < subframe_len) {
                const int32_t code = k.coef[table].read(b);
                if (code > 1) {
                    offset += run[code];
                    const bool negative = !b.bit();
                    const float v = level[code];
                    h.coeffs[offset & mask] = negative ? -v : v;
                } else if (code == 1) {
                    break;
                } else {
                    const int32_t value = int32_t(large_value(b));
                    if (b.bit()) {
                        if (b.bit()) {
                            // A broken escape ends the channel's coefficients, as in FFmpeg.
                            if (b.bit()) break;
                            offset += size_t(b.read(esc_len)) + 4;
                        } else {
                            offset += size_t(b.read(2)) + 1;
                        }
                    }
                    const bool negative = !b.bit();
                    h.coeffs[offset & mask] = float(negative ? wrap_sub(0, value) : value);
                }
                if (b.overread()) return VICIOUS_XMA_RUN_LEVEL;
                ++offset;
            }
        }
        return VICIOUS_XMA_OK;
    }

    int scale_factors_read(Bits& b) {
        const Codes& k = codes();
        for (size_t i = 0; i < channels_for_cur_subframe; ++i) {
            const size_t c = channel_indexes[i];
            size_t offsets[kMaxBands];
            std::memcpy(offsets, sf_offsets[table_idx][ch[c].table_idx], sizeof offsets);
            Channel& h = ch[c];
            const size_t target = 1 - h.scale_factor_idx;
            h.scale_factors = target;
            if (h.reuse_sf) {
                int32_t from[kMaxBands];
                std::memcpy(from, h.saved_scale_factors[h.scale_factor_idx], sizeof from);
                for (size_t band = 0; band < num_bands && band < kMaxBands; ++band) {
                    h.saved_scale_factors[target][band] = from[offsets[band]];
                }
            }
            if (h.cur_subframe == 0 || b.bit()) {
                if (!h.reuse_sf) {
                    h.scale_factor_step = int32_t(b.read(2)) + 1;
                    int32_t val = 45 / h.scale_factor_step;
                    for (size_t band = 0; band < num_bands; ++band) {
                        val = wrap_add(val, k.scale.read(b));
                        h.saved_scale_factors[target][band] = val;
                    }
                } else {
                    size_t band = 0;
                    while (band < num_bands) {
                        const int32_t idx = k.scale_rl.read(b);
                        uint32_t skip;
                        int32_t val;
                        bool negative;
                        if (idx == 0) {
                            const uint32_t code = b.read(14);
                            skip = (code & 0x3f) >> 1;
                            val = int32_t(code >> 6);
                            negative = (code & 1) == 0;
                        } else if (idx == 1) {
                            break;
                        } else {
                            skip = SCALE_RL_RUN[idx];
                            val = SCALE_RL_LEVEL[idx];
                            negative = !b.bit();
                        }
                        band += skip;
                        if (band >= num_bands) return VICIOUS_XMA_SCALE_FACTOR_RUN;
                        int32_t& sf = h.saved_scale_factors[target][band];
                        sf = negative ? wrap_sub(sf, val) : wrap_add(sf, val);
                        ++band;
                    }
                }
                h.scale_factor_idx = target;
                h.table_idx = table_idx;
                h.reuse_sf = true;
            }
            const int32_t* sf = h.saved_scale_factors[h.scale_factors];
            h.max_scale_factor = num_bands ? *std::max_element(sf, sf + num_bands) : 0;
        }
        return VICIOUS_XMA_OK;
    }

    int subframe(Bits& b) {
        size_t offset = kFrame, len = kFrame;
        size_t total_samples = kFrame * channels;
        for (size_t c = 0; c < channels; ++c) {
            const Channel& h = ch[c];
            if (offset > h.decoded_samples) {
                offset = h.decoded_samples;
                len = h.subframe_len[std::min(h.cur_subframe, kMaxSubframes - 1)];
            }
        }
        channels_for_cur_subframe = 0;
        for (size_t c = 0; c < channels; ++c) {
            Channel& h = ch[c];
            total_samples -= h.decoded_samples;
            if (offset == h.decoded_samples && h.cur_subframe < h.num_subframes && len == h.subframe_len[h.cur_subframe]) {
                total_samples -= len;
                h.decoded_samples += len;
                channel_indexes[channels_for_cur_subframe++] = c;
            }
        }
        if (channels_for_cur_subframe == 0) return VICIOUS_XMA_NO_CHANNEL;
        if (total_samples == 0) parsed_all_subframes = true;
        table_idx = log2(kFrame / len);
        num_bands = num_sfb[table_idx];
        subframe_len = len;
        esc_len = log2(len - 1) + 1;

        // Extended header: fill bits.
        if (b.bit()) {
            size_t fill = b.read(2);
            if (fill == 0) {
                const uint32_t n = b.read(4);
                fill = size_t(b.read(n)) + 1;
            }
            b.pos += fill;
        }
        if (b.bit()) return VICIOUS_XMA_RESERVED_BIT;
        if (int r = channel_transform(b)) return r;

        bool transmit_coeffs = false;
        for (size_t i = 0; i < channels_for_cur_subframe; ++i) {
            const size_t c = channel_indexes[i];
            ch[c].transmit_coefs = b.bit();
            transmit_coeffs |= ch[c].transmit_coefs;
        }
        if (transmit_coeffs) {
            transmit_num_vec_coeffs = b.bit();
            if (transmit_num_vec_coeffs) {
                const uint32_t num_bits = log2((len + 3) / 4) + 1;
                for (size_t i = 0; i < channels_for_cur_subframe; ++i) {
                    const size_t c = channel_indexes[i];
                    const size_t n = size_t(b.read(num_bits) << 2);
                    if (n > len) return VICIOUS_XMA_VECTOR_COUNT;
                    ch[c].num_vec_coeffs = n;
                }
            } else {
                for (size_t i = 0; i < channels_for_cur_subframe; ++i) ch[channel_indexes[i]].num_vec_coeffs = len;
            }
            // Quantisation step (16-bit samples: 90 * 16 >> 4).
            int32_t quant_step = 90;
            int32_t step = b.sign(6);
            quant_step += step;
            if (step == -32 || step == 31) {
                const bool negative = step == -32;
                int32_t quant = 0;
                while (b.pos + 5 < b.end) {
                    step = int32_t(b.read(5));
                    if (step != 31) break;
                    quant = wrap_add(quant, 31);
                }
                const int32_t q = wrap_add(quant, step);
                quant_step = negative ? wrap_sub(quant_step, q) : wrap_add(quant_step, q);
            }
            if (channels_for_cur_subframe == 1) {
                ch[channel_indexes[0]].quant_step = quant_step;
            } else {
                const uint32_t modifier_len = b.read(3);
                for (size_t i = 0; i < channels_for_cur_subframe; ++i) {
                    const size_t c = channel_indexes[i];
                    ch[c].quant_step = quant_step;
                    if (b.bit()) {
                        ch[c].quant_step =
                            wrap_add(ch[c].quant_step, modifier_len > 0 ? int32_t(b.read(modifier_len)) + 1 : 1);
                    }
                }
            }
            if (int r = scale_factors_read(b)) return r;
        }

        for (size_t i = 0; i < channels_for_cur_subframe; ++i) {
            const size_t c = channel_indexes[i];
            if (ch[c].transmit_coefs && b.pos < b.end) {
                if (int r = coefficients(b, c)) return r;
            } else {
                std::fill(ch[c].coeffs, ch[c].coeffs + len, 0.0f);
            }
        }

        // Where this subframe's samples go in the channel output.
        const size_t at = offset + kFrame / 2;
        if (transmit_coeffs) {
            inverse_channel_transform();
            // Output in [-1, 1] for 16-bit streams.
            const float scale = 2.0f / float(len) / 32768.0f;
            const size_t* sfb = sfb_offsets[table_idx];
            float tmp[kFrame] = {};
            for (size_t i = 0; i < channels_for_cur_subframe; ++i) {
                Channel& h = ch[channel_indexes[i]];
                const int32_t* sf = h.saved_scale_factors[h.scale_factors];
                for (size_t band = 0; band < num_bands; ++band) {
                    const size_t end = std::min(sfb[band + 1], len);
                    const int32_t exp =
                        wrap_sub(h.quant_step, wrap_mul(wrap_sub(h.max_scale_factor, sf[band]), h.scale_factor_step));
                    const float quant = std::pow(10.0f, float(exp) / 20.0f);
                    for (size_t y = sfb[band]; y < end; ++y) tmp[y] = h.coeffs[y] * quant;
                }
                imdct_half(tmp, len, h.out + at, scale);
            }
        } else {
            for (size_t i = 0; i < channels_for_cur_subframe; ++i) {
                float* o = ch[channel_indexes[i]].out + at;
                std::fill(o, o + len, 0.0f);
            }
        }

        // Window and overlap-add with the previous block.
        for (size_t i = 0; i < channels_for_cur_subframe; ++i) {
            Channel& h = ch[channel_indexes[i]];
            size_t winlen = h.prev_block_len;
            size_t start = at - winlen / 2;
            if (len < winlen) {
                start += (winlen - len) / 2;
                winlen = len;
            }
            window_overlap(h.out + start, winlen, windows().w[log2(winlen) - 7].data());
            h.prev_block_len = len;
        }

        for (size_t i = 0; i < channels_for_cur_subframe; ++i) {
            Channel& h = ch[channel_indexes[i]];
            if (h.cur_subframe >= h.num_subframes) return VICIOUS_XMA_SUBFRAME_OVERRUN;
            ++h.cur_subframe;
        }
        if (b.overread()) return VICIOUS_XMA_SUBFRAME_OVERREAD;
        return VICIOUS_XMA_OK;
    }

    void inverse_channel_transform() {
        if (!transform || channels_for_cur_subframe != 2) return;
        const size_t* sfb = sfb_offsets[table_idx];
        Channel& a = ch[0];
        Channel& b = ch[1];
        for (size_t band = 0; band < num_bands; ++band) {
            const size_t end = std::min(sfb[band + 1], subframe_len);
            if (transform_band[band]) {
                for (size_t y = sfb[band]; y < end; ++y) {
                    const float l = a.coeffs[y], r = b.coeffs[y];
                    a.coeffs[y] = l - r;
                    b.coeffs[y] = l + r;
                }
            } else {
                for (size_t y = sfb[band]; y < end; ++y) {
                    a.coeffs[y] *= 181.0f / 128.0f;
                    b.coeffs[y] *= 181.0f / 128.0f;
                }
            }
        }
    }
};

extern "C" int vicious_xma_packet(const uint8_t* data, size_t len, size_t index, vicious_xma_packet_t* out) {
    return packet(data, len, index, *out);
}

extern "C" int vicious_xma_read_frame(const uint8_t* data, size_t len, size_t start, vicious_xma_frame_t* out,
                                      vicious_formats_blob_t* bytes) {
    *bytes = {};
    Cursor cursor{data, len, start};
    uint32_t bits;
    if (!cursor.bits(kLengthBits, bits)) return 0;
    if (bits <= kLengthBits || bits == 0x7fff) return 0;
    const size_t n = (size_t(bits) + 7) / 8;
    uint8_t* o = static_cast<uint8_t*>(std::calloc(n, 1));
    if (!o) return 0;
    cursor = {data, len, start};
    for (size_t i = 0; i < bits; ++i) {
        uint32_t b;
        if (!cursor.bit(b)) {
            std::free(o);
            return 0;
        }
        o[i / 8] |= uint8_t(b << (7 - i % 8));
    }
    size_t next = 0;
    const bool has_next = next_frame(data, len, start, cursor.pos, next);
    *out = {bits, start, next, has_next ? 1u : 0u};
    *bytes = {o, n};
    return 1;
}

extern "C" vicious_xma_decoder_t* vicious_xma_decoder_new(size_t channels, uint32_t sample_rate) {
    return new (std::nothrow) vicious_xma_decoder(channels, sample_rate);
}

extern "C" void vicious_xma_decoder_free(vicious_xma_decoder_t* d) { delete d; }

extern "C" size_t vicious_xma_decoder_channels(const vicious_xma_decoder_t* d) { return d->channels; }

extern "C" void vicious_xma_decoder_reset(vicious_xma_decoder_t* d) { d->reset(); }

extern "C" int vicious_xma_decode(vicious_xma_decoder_t* d, const uint8_t* data, size_t len, size_t bits, int16_t* out) {
    return d->decode(data, len, bits, out);
}

extern "C" void vicious_xma_flush(vicious_xma_decoder_t* d, int16_t* out) { d->flush(out); }
