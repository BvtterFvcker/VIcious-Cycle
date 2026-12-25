// BCPack: lossless packing of BC1-BC7 block streams, as the console's
// DirectStorage hardware unpacks them. Decode only; BC2 is left out (no
// title data uses it).
//
// A packed stream has no header. It is 12 or 16 interleaved rANS lanes; each
// lane is a run of fragments (header byte, length, payload) coded with one
// of 128 static models, and a fixed schedule decides which lane takes the
// next input byte. The lanes' symbols form one record per block: two back
// references (to one of the last 256 blocks, or to a per-format dictionary
// that stands in for blocks -1 to -255) and the residuals of the endpoints
// and indices against them. The models, the index rank tables, the BC7
// control codes and the dictionaries are constants of the format, kept in
// bcpack-tables.bin beside this file.
#include "bridge/formats.h"

#include <immintrin.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

namespace {

constexpr size_t kModels = 128;
constexpr size_t kBuckets = 9;
constexpr size_t kHistory = 256;
constexpr size_t kDictionary = 255;
// rANS: decode while the state is above this, read while below.
constexpr uint32_t kLow = 1u << 24;
// Input bytes per schedule round.
constexpr uint32_t kRoundBytes = 8;

constexpr size_t kTablesSize = kModels * kBuckets * 2 + 256 + 64 + 256 + 64 + 64 + 512 * 2 +
                               kDictionary * (6 + 16 + 8 + 32 + 2 + 16 + 4 + 32 + 25 + 33 + 50 + 66);

// Endpoints and indices of BC1, BC3, BC4 and BC5: small unsigned values,
// summed per element modulo the element's width.
struct Plain {
    uint8_t ep[8] = {};
    uint8_t ix[32] = {};
};

struct Bc6Ep {
    // Endpoint 0 R G B, then endpoints 1-3, left-aligned and biased.
    uint16_t e[4][3] = {};
};
struct Bc6Ix {
    uint8_t mode = 0;
    int16_t ix[16] = {};
};
struct Bc6 {
    Bc6Ep ep;
    Bc6Ix ix;
};

struct Bc7Ep {
    uint16_t ctrl = 0;
    // Per subset: R0 R1 G0 G1 B0 B1 A0 A1, left-aligned.
    uint16_t rows[3][8] = {};
};
struct Bc7Ix {
    uint8_t bits[2] = {};
    int16_t ix[2][16] = {};
};
struct Bc7 {
    Bc7Ep ep;
    Bc7Ix ix;
};

// The same as the fast blocks keep them (bc7_fast): 16 indices of 4 bits a set,
// each at the top of its field.
struct alignas(16) Bc7Fast {
    uint16_t rows[3][8] = {};
    uint64_t ix[2] = {};
    size_t subsets = 0;
};

// What one BC7 control code settles for a block.
struct Bc7Code {
    alignas(16) uint16_t scale[8] = {}, mask[8] = {};  // the endpoints' residuals to the top of 16 bits; live bits
    uint64_t ends[4] = {};      // each channel's stored bits, of two subsets, in the order written
    uint64_t pbits = 0;         // and red's p-bits
    uint64_t live[2] = {};      // each index set's live bits,
    uint64_t kept[2] = {};      // and those written: an anchor's top bit is not
    uint32_t head = 0;          // mode, partition, rotation, index choice
    uint8_t head_bits = 0, subsets = 0, mode = 0;
    uint8_t channel[4] = {};
    uint8_t shift[2] = {};      // an index's place in its 4 bits
    uint8_t first_set = 0, sets = 1;
};

// One model's decode tables together, for the AVX2 lanes: the bucket of each
// 256-slot window's first slot (bit 7 set where a later bucket starts inside
// the window, so the search goes on), each bucket's first slot, frequency,
// first symbol and reciprocal, and the buckets' starts. Bucket 0 has its
// unused slot 0 folded in (first slot 1, frequency less one), so a symbol
// needs no branch for it.
struct Model {
    struct Bucket {
        uint32_t start = 0, freq = 0, base = 0;
        uint64_t recip = 0;
    };
    uint8_t window[256] = {};
    Bucket buckets[kBuckets];
    uint32_t start[kBuckets + 1] = {};
};

}  // namespace

struct vicious_bcpack_tables {
    uint32_t freq[kModels][kBuckets];
    // Each bucket's first slot; 65536 past the model's last, and one more
    // 65536 at the end so a bucket always has a next start.
    uint32_t start[kModels][kBuckets + 1];
    // Per model, the bucket of the first slot of each 256-slot window: the
    // search for a slot's bucket starts there and seldom moves on.
    uint8_t bucket[kModels][256];
    // ceil(2^32 / freq): exact division for the offsets inside a bucket.
    uint64_t recip[kModels][kBuckets];
    // The same per model, as the AVX2 lanes read them.
    Model models[kModels];
    uint8_t rank1[256], rank3a[64], rank3c[256], rank4[64], rank5[64];
    uint16_t ctrl7[512];
    Plain bc1[kDictionary], bc3[kDictionary], bc4[kDictionary], bc5[kDictionary];
    Bc6 bc6[kDictionary];
    Bc7 bc7[kDictionary];
    Bc7Fast bc7_fast[kDictionary];
    Bc7Code bc7_code[512];
    // Per BC7 dictionary entry: whether the two readings of its indices differ.
    bool bc7_differs[kDictionary];
};

namespace {

using Tables = vicious_bcpack_tables;

struct Reader {
    const uint8_t* p;
    uint8_t u8() { return *p++; }
    uint16_t u16() {
        const uint16_t v = uint16_t(p[0] | p[1] << 8);
        p += 2;
        return v;
    }
    void bytes(uint8_t* out, size_t n) {
        std::memcpy(out, p, n);
        p += n;
    }
};

void bc7_ready(Tables& t);

int parse(const uint8_t* bytes, size_t len, bool fixed, Tables& t) {
    if (len != kTablesSize) return VICIOUS_BCPACK_WRONG_SIZE;
    Reader r{bytes};
    for (size_t m = 0; m < kModels; ++m) {
        for (uint32_t& f : t.freq[m]) f = r.u16();
        // Model 16 g + shape has g + 2 buckets; bucket b > 0 holds 2^(b-1) symbols.
        const size_t used = m / 16 + 2;
        uint32_t at = 0;
        for (size_t b = 0; b < used; ++b) {
            if (t.freq[m][b] == 0) return VICIOUS_BCPACK_EMPTY_BUCKET;
            t.start[m][b] = at;
            t.recip[m][b] = ((uint64_t(1) << 32) + t.freq[m][b] - 1) / t.freq[m][b];
            at += t.freq[m][b] << (b ? b - 1 : 0);
        }
        if (at != 1u << 16) return VICIOUS_BCPACK_NOT_TILED;
        for (size_t b = used; b <= kBuckets; ++b) t.start[m][b] = 1u << 16;
        for (size_t b = used; b < kBuckets; ++b) t.recip[m][b] = 0;
        for (uint32_t window = 0; window < 256; ++window) {
            const uint32_t first = window << 8;
            uint8_t n = 0;
            for (size_t b = 1; b <= kBuckets; ++b) n += t.start[m][b] <= first;
            t.bucket[m][window] = n;
        }
        Model& md = t.models[m];
        md = Model{};
        for (size_t b = 0; b < used; ++b)
            md.buckets[b] = b == 0 ? Model::Bucket{1, t.freq[m][0] - 1, 0, 0}
                                   : Model::Bucket{t.start[m][b], t.freq[m][b], 1u << (b - 1), t.recip[m][b]};
        std::memcpy(md.start, t.start[m], sizeof md.start);
        for (uint32_t window = 0; window < 256; ++window) {
            const uint8_t b = t.bucket[m][window];
            md.window[window] = uint8_t(b | (t.start[m][b + 1] <= (window << 8) + 255 ? 0x80 : 0));
        }
    }
    r.bytes(t.rank1, 256);
    r.bytes(t.rank3a, 64);
    r.bytes(t.rank3c, 256);
    r.bytes(t.rank4, 64);
    r.bytes(t.rank5, 64);
    for (uint16_t& c : t.ctrl7) c = r.u16();
    auto plain = [&](Plain* out, size_t ep, size_t ix) {
        for (size_t k = 0; k < kDictionary; ++k) {
            out[k] = Plain{};
            r.bytes(out[k].ep, ep);
            r.bytes(out[k].ix, ix);
        }
    };
    plain(t.bc1, 6, 16);
    plain(t.bc3, 8, 32);
    plain(t.bc4, 2, 16);
    plain(t.bc5, 4, 32);
    for (Bc6& e : t.bc6) {
        e = Bc6{};
        // The endpoint entry's mode byte plays no part in decoding.
        r.u8();
        for (auto& row : e.ep.e)
            for (uint16_t& v : row) v = r.u16();
        e.ix.mode = r.u8();
        for (int16_t& v : e.ix.ix) v = int16_t(r.u16());
    }
    for (size_t k = 0; k < kDictionary; ++k) {
        Bc7& e = t.bc7[k];
        e = Bc7{};
        e.ep.ctrl = r.u16();
        for (auto& row : e.ep.rows)
            for (uint16_t& v : row) v = r.u16();
        e.ix.bits[0] = r.u8();
        e.ix.bits[1] = r.u8();
        // The 32 words after the widths. Read as before (the default): the
        // first is the widths again in all entries but the first, skipped,
        // then 31 indices (only 15 slots for set 1, which no entry uses: 0
        // bits). The console's decoder takes the first word as pixel 0's
        // index (all 32): read the old way, the stored indices land one pixel
        // early (VICIOUS_BCPACK_FIX).
        int16_t words[32], old[32] = {};
        for (int16_t& v : words) v = int16_t(r.u16());
        std::memcpy(old, words + 1, 31 * sizeof(int16_t));
        t.bc7_differs[k] = std::memcmp(old, words, sizeof words) != 0;
        std::memcpy(e.ix.ix, fixed ? words : old, sizeof words);
    }
    bc7_ready(t);
    return VICIOUS_BCPACK_OK;
}

// ---- lanes ------------------------------------------------------------------------------

// The packer starts a run's state at 2^24, so a run read right ends there; one
// or two zero bytes left out at its end leave it at 2^16 or 2^8.
inline bool ends_well(uint32_t x) { return x == kLow || x == kLow >> 8 || x == kLow >> 16; }

struct Lane {
    uint8_t width = 0;  // symbol bits - 1 at the full alphabet
    uint8_t phase = 0;  // 0 header, 1 length (low byte), 2 length high byte, 3 payload
    bool long_ = false, reset = false;
    uint8_t model = 0;
    bool need = false;
    bool has_latch = false, has_out = false;
    uint8_t latch = 0, out = 0;
    bool stalled = false, ends_wrong = false;
    uint32_t x = 0, left = 0;

    // The bucket holding `slot` (below 65536): the last whose start is at or below it.
    static size_t bucket_of(const Tables& t, uint8_t model, uint32_t slot) {
        const uint32_t* start = t.start[model];
        size_t b = t.bucket[model][slot >> 8];
        while (start[b + 1] <= slot) ++b;
        return b;
    }

    // One step: take the latched byte (header, length or payload) and decode at most one symbol.
    void step(const Tables& t) {
        if (phase != 3) {
            if (!has_latch) return;
            const uint8_t b = latch;
            has_latch = false;
            need = true;
            if (phase == 0) {
                // The top two bits shrink the alphabet; width >= 3.
                const uint8_t group = uint8_t(width - (b >> 6));
                model = uint8_t(group * 16 + (b & 15));
                reset = (b & 0x10) != 0;
                long_ = (b & 0x20) != 0;
                left = 0;
                phase = 1;
            } else if (phase == 1 && long_) {
                left = b;
                phase = 2;
            } else if (phase == 1) {
                left = uint32_t(b) + 1;
                phase = 3;
            } else {
                left = ((uint32_t(b) << 8) | left) + 257;
                phase = 3;
            }
            return;
        }
        uint32_t v = x;
        bool read = false;
        if (v < kLow && has_latch) {
            has_latch = false;
            read = true;
            --left;
            v = v << 8 | latch;
        }
        need = left != 0 && !has_latch;
        if (v > kLow) {
            const uint32_t* freq = t.freq[model];
            const uint32_t* start = t.start[model];
            const uint32_t slot = v & 0xffff;
            const size_t b = bucket_of(t, model, slot);
            // Bucket 0 holds symbol 0, which owns slots 1 .. f[0] - 1 (slot 0
            // is never used). Bucket b > 0 holds 2^(b-1) symbols of frequency
            // f[b] from start[b] on; offset and frequency are below 2^16,
            // where the reciprocal divides exactly.
            uint32_t sym, f, rem;
            if (b == 0) {
                sym = 0;
                f = freq[0] - 1;
                rem = slot - 1;
            } else {
                const uint32_t offset = slot - start[b];
                const uint32_t q = uint32_t((uint64_t(offset) * t.recip[model][b]) >> 32);
                sym = (1u << (b - 1)) + q;
                f = freq[b];
                rem = offset - q * freq[b];
            }
            x = (v >> 16) * f + rem;
            out = uint8_t(sym);
            has_out = true;
        } else if (left != 0 || (read && v < kLow)) {
            // At exactly 2^24 the lane neither reads nor decodes again; only a
            // lane that has delivered its symbols may end up there. A run whose
            // last byte came in this step ends in the next one: a header asked
            // for now would be another lane's byte.
            x = v;
        } else {
            phase = 0;
            need = !has_latch;
            if (reset) {
                ends_wrong |= !ends_well(v);
                x = 0;
            }
        }
    }

    // The step of a lane that has delivered its last symbol: the rest of its run
    // is read, nothing is decoded and no header asked for.
    void close() {
        if (phase == 3 && x < kLow && has_latch) {
            has_latch = false;
            --left;
            x = x << 8 | latch;
        }
        need = phase == 3 && left != 0 && !has_latch;
    }
    bool closed() const { return phase == 3 && left == 0 && ends_well(x); }
};

// Where a stream's lanes stand between two rounds.
struct Lanes {
    Lane lanes[16];
    size_t next = 0, pos = 0;  // the next input byte, the position being filled
    uint32_t done = 0, idle = 0;
};

// Decodes `per` symbols per block on every lane into `records` (one record
// of `widths * per` symbols per block), taking input bytes in the order of
// the schedule: each round the lanes step in order and take at most 8 bytes
// between them. From where `s` stands to the stream's end.
int finish(const Tables& t, Lanes& s, size_t nwidths, size_t per, size_t blocks, const uint8_t* src, size_t src_len,
           uint8_t* records) {
    Lane* const lanes = s.lanes;
    size_t next = s.next, pos = s.pos;
    uint32_t done = s.done, idle = s.idle;
    const size_t stride = nwidths * per;
    const uint32_t full = (1u << nwidths) - 1;
    const size_t positions = blocks * per;
    size_t at = pos / per * stride + pos % per;
    const auto reading = [&] {
        return std::any_of(lanes, lanes + nwidths, [](const Lane& l) { return l.phase == 3 && l.left != 0; });
    };
    // Past the last position the lanes read what is left of their runs.
    while (pos < positions || reading()) {
        const bool last = pos + 1 >= positions;
        uint32_t taken = 0;
        bool moved = false;
        for (size_t j = 0; j < nwidths; ++j) {
            Lane& lane = lanes[j];
            const uint32_t bit = 1u << j;
            const uint32_t before = taken;
            if (last && (pos == positions || (done & bit) != 0)) lane.close();
            else if (!lane.stalled) lane.step(t);
            const bool waiting = lane.has_out && (done & bit) != 0;
            // Past the end nothing arrives; in a valid stream only finished lanes ask there.
            if (lane.need && !waiting && taken < kRoundBytes && next < src_len) {
                lane.latch = src[next++];
                lane.has_latch = true;
                ++taken;
            }
            lane.stalled = (lane.need && before >= kRoundBytes) || waiting;
            if (!lane.stalled && lane.has_out) {
                lane.has_out = false;
                records[at + j * per] = lane.out;
                done |= bit;
                moved = true;
            }
        }
        if (done == full) {
            ++pos;
            at += pos % per == 0 ? stride - per + 1 : 1;
            done = 0;
            moved = true;
        }
        // Nothing read and nothing delivered for a few rounds: no lane can go on.
        idle = taken > 0 || moved ? 0 : idle + 1;
        if (idle > 3) return pos < positions ? VICIOUS_BCPACK_ENDS_EARLY : VICIOUS_BCPACK_ENDS_WRONG;
    }
    for (size_t j = 0; j < nwidths; ++j)
        if (lanes[j].ends_wrong || !lanes[j].closed()) return VICIOUS_BCPACK_ENDS_WRONG;
    return VICIOUS_BCPACK_OK;
}

int lanes(const Tables& t, const uint8_t* widths, size_t nwidths, size_t per, size_t blocks, const uint8_t* src,
          size_t src_len, uint8_t* records) {
    Lanes s;
    for (size_t j = 0; j < nwidths; ++j) {
        s.lanes[j].width = widths[j];
        s.lanes[j].need = true;
    }
    return finish(t, s, nwidths, per, blocks, src, src_len, records);
}

// ---- lanes on AVX2 ------------------------------------------------------------------------
//
// The same schedule as `lanes`, its output and its errors byte for byte
// (formats_bcpack runs both on every stream), up to the last position, which
// `finish` does. The lanes' flags are bit
// masks; while every lane is inside a fragment's payload with more than one
// byte left, rounds skip the header and end checks; a round's input bytes
// reach their lanes with one shuffle, and its symbols reach the records with
// one blend. Off with VICIOUS_BCPACK_SCALAR=1, and where the CPU lacks AVX2.

// The CPU has AVX2 and the system saves its registers.
bool cpu_avx2() {
    int r[4];
    __cpuid(r, 0);
    if (r[0] < 7) return false;
    __cpuid(r, 1);
    const bool osxsave = (r[2] >> 27) & 1, avx = (r[2] >> 28) & 1;
    if (!osxsave || !avx || (_xgetbv(0) & 6) != 6) return false;
    __cpuidex(r, 7, 0);
    return ((r[1] >> 5) & 1) != 0;
}

std::atomic<bool>& avx2_lanes() {
    static std::atomic<bool> on = [] {
        char* v = nullptr;
        size_t n = 0;
        const bool scalar = _dupenv_s(&v, &n, "VICIOUS_BCPACK_SCALAR") == 0 && v && std::strcmp(v, "1") == 0;
        std::free(v);
        return !scalar && cpu_avx2();
    }();
    return on;
}

// For each 8-bit mask, the shuffle that sends the first bytes of a run, in
// order, to the mask's set bits (0x80, a zero byte, to the others).
const auto kScatter = [] {
    std::array<std::array<uint8_t, 8>, 256> t{};
    for (size_t m = 0; m < 256; ++m) {
        uint8_t at = 0;
        for (size_t bit = 0; bit < 8; ++bit) t[m][bit] = (m >> bit) & 1 ? at++ : uint8_t(0x80);
    }
    return t;
}();

// For k = 0..8 and an 8-bit mask, the mask's k lowest set bits.
const auto kLowest = [] {
    std::array<std::array<uint8_t, 256>, kRoundBytes + 1> t{};
    for (size_t k = 0; k <= kRoundBytes; ++k)
        for (size_t m = 0; m < 256; ++m) {
            uint32_t rest = uint32_t(m), keep = 0;
            for (size_t i = 0; i < k && rest; ++i) {
                const uint32_t low = rest & (0u - rest);
                keep |= low;
                rest ^= low;
            }
            t[k][m] = uint8_t(keep);
        }
    return t;
}();

// A 16-bit lane mask as 16 bytes, 0xff where the lane's bit is set.
inline __m128i lane_bytes(uint32_t m) {
    const __m128i spread = _mm_shuffle_epi8(_mm_cvtsi32_si128(int(m)),
                                            _mm_setr_epi8(0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1));
    const __m128i bits = _mm_setr_epi8(1, 2, 4, 8, 16, 32, 64, -128, 1, 2, 4, 8, 16, 32, 64, -128);
    return _mm_cmpeq_epi8(_mm_and_si128(spread, bits), bits);
}

// One rANS symbol of `m` from the state `x`, which becomes the next state
// (the step's decode in Lane::step, through the model's own tables).
inline uint8_t symbol(const Model& m, uint32_t& x) {
    const uint32_t slot = x & 0xffff;
    const uint8_t entry = m.window[slot >> 8];
    size_t b = entry & 0x7f;
    if (entry & 0x80)
        while (m.start[b + 1] <= slot) ++b;
    const Model::Bucket& k = m.buckets[b];
    const uint32_t offset = slot - k.start;
    const uint32_t q = uint32_t((uint64_t(offset) * k.recip) >> 32);
    x = ((x >> 16) - q) * k.freq + offset;
    return uint8_t(k.base + q);
}

template <size_t N, size_t PER>
int lanes_avx2(const Tables& t, const uint8_t* widths, size_t blocks, const uint8_t* src, size_t src_len,
               uint8_t* records) {
    constexpr size_t stride = N * PER;
    constexpr uint32_t full = (1u << N) - 1;
    const size_t positions = blocks * PER, records_len = blocks * stride;
    alignas(16) uint32_t xs[16] = {}, lefts[16] = {};
    alignas(16) uint8_t latches[16] = {}, outs[16] = {}, phases[16] = {};
    // Per lane: bit 0 a long fragment (two length bytes), bit 1 a state reset at its end.
    uint8_t kinds[16] = {};
    const Model* model[16];
    for (const Model*& m : model) m = &t.models[0];
    uint32_t need = full, latched = 0, out = 0, stalled = 0, fast = 0, safe_rounds = 0, done = 0, idle = 0, wrong = 0;
    size_t next = 0, pos = 0;
    auto drop_ending = [&] {
        for (size_t j = 0; j < N; ++j)
            if (lefts[j] <= 1) fast &= ~(1u << j);
    };
    while (pos + 1 < positions) {
        const uint32_t active = full & ~stalled;
        if (fast == full) {
            // Every lane is in a payload with more than one byte left: for the
            // next (fewest left - 1) rounds none can reach its end.
            if (safe_rounds == 0) {
                uint32_t least = UINT32_MAX;
                for (size_t j = 0; j < N; ++j) least = std::min(least, lefts[j]);
                safe_rounds = least - 1;
            }
            if (safe_rounds == 0) {
                drop_ending();
                continue;
            }
            --safe_rounds;
            uint32_t refilled = 0, decoded = 0;
            for (uint32_t a = active; a; a &= a - 1) {
                const unsigned j = unsigned(std::countr_zero(a));
                const uint32_t bit = 1u << j;
                uint32_t x = xs[j];
                if (x < kLow && (latched & bit)) {
                    --lefts[j];
                    x = x << 8 | latches[j];
                    refilled |= bit;
                }
                if (x > kLow) {
                    outs[j] = symbol(*model[j], x);
                    decoded |= bit;
                }
                xs[j] = x;
            }
            latched &= ~refilled;
            out |= decoded;
            need = (need & stalled) | (active & ~latched);
            if (safe_rounds == 0) drop_ending();
        } else {
            safe_rounds = 0;
            for (uint32_t a = active; a; a &= a - 1) {
                const unsigned j = unsigned(std::countr_zero(a));
                const uint32_t bit = 1u << j;
                if (phases[j] != 3) {
                    if (!(latched & bit)) continue;
                    const uint8_t b = latches[j];
                    latched &= ~bit;
                    need |= bit;
                    if (phases[j] == 0) {
                        const uint8_t group = uint8_t(widths[j] - (b >> 6));
                        model[j] = &t.models[uint8_t(group * 16 + (b & 15))];
                        kinds[j] = uint8_t(((b & 0x20) ? 1 : 0) | ((b & 0x10) ? 2 : 0));
                        lefts[j] = 0;
                        phases[j] = 1;
                    } else if (phases[j] == 1 && (kinds[j] & 1)) {
                        lefts[j] = b;
                        phases[j] = 2;
                    } else if (phases[j] == 1) {
                        lefts[j] = uint32_t(b) + 1;
                        phases[j] = 3;
                        if (lefts[j] > 1) fast |= bit;
                    } else {
                        lefts[j] = ((uint32_t(b) << 8) | lefts[j]) + 257;
                        phases[j] = 3;
                        fast |= bit;
                    }
                    continue;
                }
                uint32_t x = xs[j];
                bool read = false;
                if (x < kLow && (latched & bit)) {
                    --lefts[j];
                    x = x << 8 | latches[j];
                    latched &= ~bit;
                    read = true;
                }
                if (lefts[j] != 0 && !(latched & bit)) {
                    need |= bit;
                } else {
                    need &= ~bit;
                }
                if (x > kLow) {
                    outs[j] = symbol(*model[j], x);
                    xs[j] = x;
                    out |= bit;
                    fast = lefts[j] > 1 ? fast | bit : fast & ~bit;
                } else if (lefts[j] != 0 || (read && x < kLow)) {
                    xs[j] = x;
                    fast = lefts[j] > 1 ? fast | bit : fast & ~bit;
                } else {
                    phases[j] = 0;
                    fast &= ~bit;
                    need = (latched & bit) ? need & ~bit : need | bit;
                    if (kinds[j] & 2) {
                        if (!ends_well(x)) wrong |= bit;
                        xs[j] = 0;
                    }
                }
            }
        }

        // The round's input: up to 8 bytes, to the lanes that want one, in lane order.
        const uint32_t waiting = out & done;
        const uint32_t want = need & ~waiting;
        const size_t avail = src_len - next;
        size_t took = 0;
        if (want == 0 || avail == 0) {
            stalled = waiting;
        } else if (avail >= kRoundBytes) {
            const uint32_t lo = want & 0xff;
            const size_t lo_n = size_t(std::popcount(lo));
            const uint32_t hi = kLowest[kRoundBytes - lo_n][(want >> 8) & 0xff];
            took = lo_n + size_t(std::popcount(hi));
            const uint32_t taken = lo | hi << 8;
            uint64_t bytes;
            std::memcpy(&bytes, src + next, sizeof bytes);
            next += took;
            const __m128i to_lo = _mm_shuffle_epi8(
                _mm_cvtsi64_si128(int64_t(bytes)), _mm_loadl_epi64(reinterpret_cast<const __m128i*>(kScatter[lo].data())));
            const __m128i rest = lo_n < 8 ? _mm_cvtsi64_si128(int64_t(bytes >> (lo_n * 8))) : _mm_setzero_si128();
            const __m128i to_hi =
                _mm_shuffle_epi8(rest, _mm_loadl_epi64(reinterpret_cast<const __m128i*>(kScatter[hi].data())));
            const __m128i old = _mm_load_si128(reinterpret_cast<const __m128i*>(latches));
            _mm_store_si128(reinterpret_cast<__m128i*>(latches),
                            _mm_blendv_epi8(old, _mm_unpacklo_epi64(to_lo, to_hi), lane_bytes(taken)));
            latched |= taken;
            stalled = waiting | (took == kRoundBytes ? want & ~taken : 0);
        } else {
            uint32_t w = want;
            took = std::min({size_t(std::popcount(w)), size_t(kRoundBytes), avail});
            uint32_t taken = 0;
            for (size_t k = 0; k < took; ++k) {
                const unsigned j = unsigned(std::countr_zero(w));
                w &= w - 1;
                taken |= 1u << j;
                latches[j] = src[next + k];
            }
            next += took;
            latched |= taken;
            stalled = waiting | (took == kRoundBytes ? w : 0);
        }

        // The symbols of lanes that are not held back, into the current position.
        const uint32_t emit = out & ~stalled;
        if (emit) {
            const size_t base = (pos / PER) * stride, sub = pos % PER;
            const __m128i symbols = _mm_load_si128(reinterpret_cast<const __m128i*>(outs));
            if constexpr (PER == 1) {
                if (base + 16 <= records_len) {
                    auto* p = reinterpret_cast<__m128i*>(records + base);
                    _mm_storeu_si128(p, _mm_blendv_epi8(_mm_loadu_si128(p), symbols, lane_bytes(emit)));
                } else {
                    for (uint32_t e = emit; e; e &= e - 1) records[base + size_t(std::countr_zero(e))] = outs[std::countr_zero(e)];
                }
            } else {
                if (base + 32 <= records_len) {
                    auto* p = reinterpret_cast<__m256i*>(records + base);
                    __m256i values = _mm256_cvtepu8_epi16(symbols);
                    __m256i select = _mm256_cvtepu8_epi16(lane_bytes(emit));
                    if (sub != 0) {
                        values = _mm256_slli_epi16(values, 8);
                        select = _mm256_slli_epi16(select, 8);
                    }
                    _mm256_storeu_si256(p, _mm256_blendv_epi8(_mm256_loadu_si256(p), values, select));
                } else {
                    for (uint32_t e = emit; e; e &= e - 1) {
                        const size_t j = size_t(std::countr_zero(e));
                        records[base + j * PER + sub] = outs[j];
                    }
                }
            }
            out &= ~emit;
            done |= emit;
        }

        bool moved = emit != 0;
        if (done == full) {
            ++pos;
            done = 0;
            moved = true;
        }
        // Nothing read and nothing delivered for a few rounds: no lane can go on.
        idle = took > 0 || moved ? 0 : idle + 1;
        if (idle > 3) return VICIOUS_BCPACK_ENDS_EARLY;
    }
    Lanes s;
    for (size_t j = 0; j < N; ++j) {
        Lane& l = s.lanes[j];
        const auto has = [&](uint32_t mask) { return ((mask >> j) & 1) != 0; };
        l.width = widths[j];
        l.phase = phases[j];
        l.long_ = (kinds[j] & 1) != 0;
        l.reset = (kinds[j] & 2) != 0;
        l.model = uint8_t(model[j] - &t.models[0]);
        l.need = has(need);
        l.has_latch = has(latched);
        l.has_out = has(out);
        l.latch = latches[j];
        l.out = outs[j];
        l.stalled = has(stalled);
        l.ends_wrong = has(wrong);
        l.x = xs[j];
        l.left = lefts[j];
    }
    s.next = next;
    s.pos = pos;
    s.done = done;
    s.idle = idle;
    return finish(t, s, N, PER, blocks, src, src_len, records);
}

// The lanes of a stream: on AVX2 where that is on, for the formats' three layouts.
int lanes_any(const Tables& t, const uint8_t* widths, size_t nwidths, size_t per, size_t blocks, const uint8_t* src,
              size_t src_len, uint8_t* records) {
    if (avx2_lanes().load(std::memory_order_relaxed)) {
        if (nwidths == 12 && per == 1) return lanes_avx2<12, 1>(t, widths, blocks, src, src_len, records);
        if (nwidths == 12 && per == 2) return lanes_avx2<12, 2>(t, widths, blocks, src, src_len, records);
        if (nwidths == 16 && per == 2) return lanes_avx2<16, 2>(t, widths, blocks, src, src_len, records);
    }
    return lanes(t, widths, nwidths, per, blocks, src, src_len, records);
}

// ---- blocks -------------------------------------------------------------------------------

// Two 4-bit symbols, the first on the even bits.
uint8_t interleave(uint8_t a, uint8_t b) {
    auto spread = [](uint8_t v) {
        uint8_t acc = 0;
        for (int k = 0; k < 4; ++k) acc |= uint8_t(((v >> k) & 1) << (2 * k));
        return acc;
    };
    return uint8_t(spread(a) | spread(b) << 1);
}

// The record's endpoint and index references.
void references(const uint8_t* s, bool paired, size_t& ep_ref, size_t& ix_ref) {
    uint8_t d, ix;
    if (paired) {
        d = interleave(s[0], s[1]);
        ix = interleave(s[2], s[3]);
    } else {
        d = s[0];
        ix = s[1];
    }
    const uint8_t delta = uint8_t((d >> 1) ^ uint8_t(-(d & 1)));
    ep_ref = uint8_t(ix + delta);
    ix_ref = ix;
}

// Block `i`'s reference `r`: 0 none, else `r` blocks back, before the first block into the dictionary.
template <typename T>
const T& pick(size_t i, size_t r, const T* history, const T* dictionary, const T& zero) {
    if (r == 0) return zero;
    if (r <= i) return history[(i - r) % kHistory];
    return dictionary[r - i - 1];
}

// Zigzag residual (0, -1, 1, -2, ...) modulo 2^bits.
uint8_t zz(uint8_t v, uint32_t bits) {
    const uint8_t mask = uint8_t((1u << bits) - 1);
    return uint8_t(((v >> 1) ^ ((v & 1) ? mask : 0)) & mask);
}

// Element widths of the plain formats' endpoints and indices.
struct Widths {
    uint8_t ep[8];
    uint8_t ix[32];
    bool paired;
};

constexpr Widths widths(std::initializer_list<uint8_t> ep, size_t ix3, size_t ix2, bool paired) {
    Widths w{};
    size_t k = 0;
    for (uint8_t v : ep) w.ep[k++] = v;
    for (k = 0; k < ix3 + ix2; ++k) w.ix[k] = k < ix3 ? 3 : 2;
    w.paired = paired;
    return w;
}

constexpr Widths kBc1 = widths({5, 6, 5, 5, 6, 5, 0, 0}, 0, 16, false);
constexpr Widths kBc3 = widths({5, 6, 5, 5, 6, 5, 8, 8}, 16, 16, true);
constexpr Widths kBc4 = widths({8, 8, 0, 0, 0, 0, 0, 0}, 16, 0, false);
constexpr Widths kBc5 = widths({8, 8, 8, 8, 0, 0, 0, 0}, 32, 0, true);

// 2-bit index residuals: one symbol per 2x2 quad.
void quads(const uint8_t* rank, const uint8_t* s, size_t n, uint8_t* ix) {
    static constexpr size_t kPos[4] = {0, 1, 4, 5};
    for (size_t q = 0; q < n; ++q) {
        const uint8_t v = rank[s[q]];
        const size_t base = (q >> 1) * 8 + (q & 1) * 2;
        for (size_t k = 0; k < 4; ++k) ix[base + kPos[k]] = (v >> (2 * k)) & 3;
    }
}

// 3-bit index residuals: one symbol per two pixels in raster order.
void pairs(const uint8_t* rank, const uint8_t* s, size_t n, uint8_t* ix) {
    for (size_t k = 0; k < n; ++k) {
        const uint8_t v = rank[s[k] & 63];
        ix[2 * k] = v & 7;
        ix[2 * k + 1] = (v >> 4) & 7;
    }
}

Plain bc1_residual(const Tables& t, const uint8_t* s) {
    Plain v;
    static constexpr uint32_t kBits[6] = {5, 6, 5, 5, 6, 5};
    for (size_t k = 0; k < 6; ++k) v.ep[k] = zz(s[2 + k], kBits[k]);
    quads(t.rank1, s + 8, 4, v.ix);
    return v;
}

Plain bc3_residual(const Tables& t, const uint8_t* s) {
    // Colour lanes carry each channel's two endpoints together.
    Plain v;
    const uint8_t ep[8] = {zz(s[14], 5), zz(s[16], 6), zz(s[18], 5), zz(s[15], 5),
                           zz(s[17], 6), zz(s[19], 5), zz(s[4], 8),  zz(s[5], 8)};
    std::memcpy(v.ep, ep, 8);
    pairs(t.rank3a, s + 6, 8, v.ix);
    quads(t.rank3c, s + 20, 4, v.ix + 16);
    return v;
}

Plain bc4_residual(const Tables& t, const uint8_t* s) {
    Plain v;
    v.ep[0] = zz(s[2], 8);
    v.ep[1] = zz(s[3], 8);
    pairs(t.rank4, s + 4, 8, v.ix);
    return v;
}

Plain bc5_residual(const Tables& t, const uint8_t* s) {
    Plain v;
    for (size_t k = 0; k < 4; ++k) v.ep[k] = zz(s[4 + k], 8);
    pairs(t.rank5, s + 8, 16, v.ix);
    return v;
}

// Indices along the endpoint line -> BC1 and BC4 codes.
constexpr uint32_t kBc1Code[4] = {0, 2, 3, 1};
constexpr uint64_t kBc4Code[8] = {0, 2, 3, 4, 5, 6, 7, 1};

void bc1_color(const uint8_t* ep, const uint8_t* ix, uint8_t* out) {
    const uint16_t c0 = uint16_t(ep[0] << 11 | ep[1] << 5 | ep[2]);
    const uint16_t c1 = uint16_t(ep[3] << 11 | ep[4] << 5 | ep[5]);
    uint32_t bits = 0;
    for (uint32_t p = 0; p < 16; ++p) bits |= kBc1Code[ix[p] & 3] << (2 * p);
    std::memcpy(out, &c0, 2);
    std::memcpy(out + 2, &c1, 2);
    std::memcpy(out + 4, &bits, 4);
}

// BC4 half: endpoints are kept 128 below their stored value.
void bc4_alpha(uint8_t e0, uint8_t e1, const uint8_t* ix, uint8_t* out) {
    uint64_t bits = 0;
    for (uint32_t p = 0; p < 16; ++p) bits |= kBc4Code[ix[p] & 7] << (16 + 3 * p);
    const uint64_t v = uint64_t(e0 ^ 0x80) | uint64_t(e1 ^ 0x80) << 8 | bits;
    std::memcpy(out, &v, 8);
}

void bc1_pack(const Plain& v, uint8_t* out) { bc1_color(v.ep, v.ix, out); }
void bc3_pack(const Plain& v, uint8_t* out) {
    bc4_alpha(v.ep[6], v.ep[7], v.ix, out);
    bc1_color(v.ep, v.ix + 16, out + 8);
}
void bc4_pack(const Plain& v, uint8_t* out) { bc4_alpha(v.ep[0], v.ep[1], v.ix, out); }
void bc5_pack(const Plain& v, uint8_t* out) {
    bc4_alpha(v.ep[0], v.ep[1], v.ix, out);
    bc4_alpha(v.ep[2], v.ep[3], v.ix + 16, out + 8);
}

template <typename Residual, typename Pack>
void plain(const uint8_t* records, size_t stride, uint8_t* out, size_t block, size_t blocks, const Plain* dictionary,
           const Widths& w, Residual residual, Pack pack) {
    std::vector<Plain> history(kHistory);
    const Plain zero;
    for (size_t i = 0; i < blocks; ++i) {
        const uint8_t* s = records + i * stride;
        size_t ep_ref, ix_ref;
        references(s, w.paired, ep_ref, ix_ref);
        const uint8_t* er = pick(i, ep_ref, history.data(), dictionary, zero).ep;
        const uint8_t* xr = pick(i, ix_ref, history.data(), dictionary, zero).ix;
        Plain v = residual(s);
        for (size_t k = 0; k < 8; ++k) v.ep[k] = uint8_t((v.ep[k] + er[k]) & ((1u << w.ep[k]) - 1));
        for (size_t k = 0; k < 32; ++k) v.ix[k] = uint8_t((v.ix[k] + xr[k]) & ((1u << w.ix[k]) - 1));
        history[i % kHistory] = v;
        pack(v, out + i * block);
    }
}

// A byte's even and odd bits as two zigzag-coded 4-bit residuals, for every byte.
struct NibblePair {
    int16_t even = 0, odd = 0;
};
constexpr std::array<NibblePair, 256> kNibbles = [] {
    auto half = [](uint8_t v) {
        uint8_t acc = 0;
        for (int k = 0; k < 4; ++k) acc |= uint8_t(((v >> (2 * k)) & 1) << k);
        return acc;
    };
    auto z = [](uint8_t u) { return int16_t(int16_t(u >> 1) ^ int16_t(-int16_t(u & 1))); };
    std::array<NibblePair, 256> t{};
    for (size_t b = 0; b < 256; ++b) {
        t[b].even = z(half(uint8_t(b)));
        t[b].odd = z(half(uint8_t(b >> 1)));
    }
    return t;
}();

void nibbles(uint8_t b, bool odd_first, int16_t out[2]) {
    const NibblePair& n = kNibbles[b];
    out[0] = odd_first ? n.odd : n.even;
    out[1] = odd_first ? n.even : n.odd;
}

// Index residual plus reference, both left-aligned to 16 bits at their own
// widths, back to `bits` bits (signed).
int16_t add_index(int16_t cur, uint8_t bits, int16_t refv, uint8_t ref_bits) {
    auto up = [](int16_t v, uint8_t b) -> uint16_t {
        return b == 0 || b > 16 ? 0 : uint16_t(uint16_t(v) << (16 - b));
    };
    const int16_t sum = int16_t(uint16_t(up(cur, bits) + up(refv, ref_bits)));
    return bits == 0 ? 0 : int16_t(sum >> (16 - bits));
}

// Little-endian bit writer for one 128-bit block.
struct Bits {
    uint64_t lo = 0, hi = 0;
    uint32_t at = 0;
    void put(uint64_t value, uint32_t n) {
        if (n > 0 && at < 128) {
            const uint64_t v = n >= 64 ? value : value & ((uint64_t(1) << n) - 1);
            if (at < 64) {
                lo |= v << at;
                if (at > 0 && n > 64 - at) hi |= v >> (64 - at);
            } else {
                hi |= v << (at - 64);
            }
        }
        at += n;
    }
    void write(uint8_t* out) const {
        std::memcpy(out, &lo, 8);
        std::memcpy(out + 8, &hi, 8);
    }
};

// ---- BC7 --------------------------------------------------------------------------------

// Public BC7 anchor indices: second subset of two; second and third of three.
constexpr uint8_t kAnchor2[64] = {15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15,
                                  15, 2,  8,  2,  2,  8,  8,  15, 2,  8,  2,  2,  8,  8,  2,  2,
                                  15, 15, 6,  8,  2,  8,  15, 15, 2,  8,  2,  2,  2,  15, 15, 6,
                                  6,  2,  6,  8,  15, 15, 2,  2,  15, 15, 15, 15, 15, 2,  2,  15};
constexpr uint8_t kAnchor3a[64] = {3,  3,  15, 15, 8,  3,  15, 15, 8,  8,  6,  6,  6,  5,  3,  3,
                                   3,  3,  8,  15, 3,  3,  6,  10, 5,  8,  8,  6,  8,  5,  15, 15,
                                   8,  15, 3,  5,  6,  10, 8,  15, 15, 3,  15, 5,  15, 15, 15, 15,
                                   3,  15, 5,  5,  5,  8,  5,  10, 5,  10, 8,  13, 15, 12, 3,  3};
constexpr uint8_t kAnchor3b[64] = {15, 8,  8,  3,  15, 15, 3,  8,  15, 15, 15, 15, 15, 15, 15, 8,
                                   15, 8,  15, 3,  15, 8,  15, 8,  3,  15, 6,  10, 15, 15, 10, 8,
                                   15, 3,  15, 10, 10, 8,  9,  10, 6,  15, 8,  15, 3,  6,  6,  8,
                                   15, 3,  15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 3,  15, 15, 8};

// Endpoint bits of R G B A per mode (public), before p-bits and rotation.
constexpr uint8_t kBc7Bits[8][4] = {{4, 4, 4, 0}, {6, 6, 6, 0}, {5, 5, 5, 0}, {7, 7, 7, 0},
                                    {5, 5, 5, 6}, {7, 7, 7, 8}, {7, 7, 7, 7}, {5, 5, 5, 5}};
// Index bits of the primary and secondary sets per mode.
constexpr uint8_t kBc7Index[8][2] = {{3, 0}, {3, 0}, {2, 0}, {2, 0}, {3, 2}, {2, 2}, {4, 0}, {2, 0}};

bool pbits(uint32_t mode) { return mode == 0 || mode == 1 || mode == 3 || mode == 6 || mode == 7; }

// Channel precisions: the p-bit is red's lowest bit; rotation swaps alpha with the rotated channel.
void bc7_precision(uint16_t ctrl, uint8_t p[4]) {
    const uint32_t mode = ctrl & 7, rot = (ctrl >> 3) & 3;
    std::memcpy(p, kBc7Bits[mode], 4);
    if (rot != 0) {
        std::swap(p[3], p[rot - 1]);
    } else if (pbits(mode)) {
        p[0] += 1;
    }
}

void bc7_pack(const Bc7Ep& ep, const Bc7Ix& ix, const uint8_t prec[4], uint8_t* out) {
    const uint16_t ctrl = ep.ctrl;
    const uint32_t mode = ctrl & 7;
    const size_t subsets = (ctrl & 0xff) >> 6;
    const size_t part = (ctrl >> 8) & 63;
    const size_t rot = (ctrl >> 3) & 3;
    Bits w;
    w.put(uint64_t(1) << mode, mode + 1);
    switch (mode) {
        case 0: w.put(part, 4); break;
        case 1: case 2: case 3: case 7: w.put(part, 6); break;
        case 4:
            w.put(rot, 2);
            w.put((ctrl >> 5) & 1, 1);
            break;
        case 5: w.put(rot, 2); break;
        default: break;
    }
    const size_t ends = 2 * subsets;
    auto field = [&](size_t row, size_t col, uint8_t p) { return uint64_t(ep.rows[row][col] >> (16 - p)); };
    size_t order[4] = {0, 1, 2, 3};
    if (rot != 0) std::swap(order[3], order[rot - 1]);
    for (size_t ch : order) {
        const uint8_t p = prec[ch];
        if (p == 0) continue;
        const uint32_t drop = ch == 0 && pbits(mode);
        for (size_t e = 0; e < ends; ++e) w.put(field(e / 2, 2 * ch + e % 2, p) >> drop, p - drop);
    }
    if (mode == 1) {
        for (size_t row = 0; row < subsets; ++row) w.put(field(row, 0, prec[0]) & 1, 1);
    } else if (pbits(mode)) {
        for (size_t e = 0; e < ends; ++e) w.put(field(e / 2, e % 2, prec[0]) & 1, 1);
    }
    // Bit p set where index p is an anchor (one bit shorter): index 0, and each further subset's.
    uint32_t anchors = 1;
    if (subsets == 2) {
        anchors |= 1u << kAnchor2[part];
    } else if (subsets == 3) {
        anchors |= 1u << kAnchor3a[part] | 1u << kAnchor3b[part];
    }
    auto indices = [&](size_t set) {
        const uint32_t bits = ix.bits[set];
        for (size_t p = 0; p < 16; ++p) w.put(uint16_t(ix.ix[set][p]), bits - ((anchors >> p) & 1));
    };
    if (mode == 4) {
        indices(1);
        indices(0);
    } else if (mode == 5) {
        indices(0);
        indices(1);
    } else {
        indices(0);
    }
    w.write(out);
}

int bc7(const uint8_t* records, size_t stride, uint8_t* out, size_t blocks, const Tables& t, uint64_t* counts_out) {
    std::vector<Bc7> history(kHistory);
    const Bc7 zero;
    // VICIOUS_BCPACK_FIX (report or 1): blocks, on a dictionary entry, on one
    // the readings differ in; added once at the end (a stream that fails
    // part-way adds none of its blocks).
    uint64_t counts[3] = {};
    for (size_t i = 0; i < blocks; ++i) {
        const uint8_t* s = records + i * stride;
        size_t ep_ref, ix_ref;
        references(s, true, ep_ref, ix_ref);
        if (counts_out) {
            ++counts[0];
            if (ix_ref > i) {
                ++counts[1];
                const size_t k = ix_ref - i - 1;
                if (k < kDictionary && t.bc7_differs[k]) ++counts[2];
            }
        }
        const uint16_t ctrl = t.ctrl7[size_t(s[31] & 15) << 5 | size_t(s[30] & 31)];
        if (ctrl == 0) return VICIOUS_BCPACK_BC7_CONTROL;
        const uint32_t mode = ctrl & 7;
        const size_t subsets = (ctrl & 0xff) >> 6;
        uint8_t prec[4];
        bc7_precision(ctrl, prec);
        const bool three = subsets == 3;
        auto or0 = [&](uint8_t v) -> uint8_t { return three ? 0 : v; };
        auto if3 = [&](uint8_t v) -> uint8_t { return three ? v : 0; };
        const uint8_t stored[3][8] = {
            {s[4], s[5], s[6], s[7], s[8], s[9], or0(s[10]), or0(s[11])},
            {s[12], s[13], s[14], s[15], s[16], s[17], or0(s[18]), or0(s[19])},
            {s[20], s[21], if3(s[10]), if3(s[11]), if3(s[18]), if3(s[19]), 0, 0},
        };
        const Bc7Ep& r = pick(i, ep_ref, history.data(), t.bc7, zero).ep;
        Bc7 cur;
        cur.ep.ctrl = ctrl;
        // Rows the reference lacks build on its first row.
        const size_t common = std::min(subsets, size_t((r.ctrl & 0xff) >> 6));
        const size_t columns = prec[3] > 0 ? 8 : 6;
        for (size_t c = 0; c < columns; ++c) {
            const uint8_t p = prec[c / 2];
            if (p == 0) continue;
            const uint16_t mask = uint16_t(0xffffu << (16 - p));
            for (size_t row = 0; row < subsets && row < 3; ++row) {
                const uint8_t v = stored[row][c];
                const uint16_t residual = uint16_t(uint16_t((v >> 1) ^ ((v & 1) ? 0xffffu : 0u)) << (16 - p));
                const uint16_t base = r.rows[row < common ? row : 0][c] & mask;
                cur.ep.rows[row][c] = uint16_t(base + residual);
            }
        }
        const uint8_t* bits = kBc7Index[mode];
        const Bc7Ix& rx = pick(i, ix_ref, history.data(), t.bc7, zero).ix;
        cur.ix.bits[0] = bits[0];
        cur.ix.bits[1] = bits[1];
        static constexpr size_t kOffsets[2][4] = {{22, 24, 26, 28}, {12, 14, 16, 20}};
        for (size_t set = 0; set < 2; ++set) {
            if (bits[set] == 0) continue;
            for (size_t k = 0; k < 4; ++k) {
                const size_t o = kOffsets[set][k];
                for (size_t b = 0; b < 2; ++b) {
                    int16_t pair[2];
                    nibbles(s[o + b], k < 3, pair);
                    for (size_t h = 0; h < 2; ++h) {
                        const size_t p = 4 * k + 2 * b + h;
                        cur.ix.ix[set][p] = add_index(pair[h], bits[set], rx.ix[set][p], rx.bits[set]);
                    }
                }
            }
        }
        history[i % kHistory] = cur;
        bc7_pack(cur.ep, cur.ix, prec, out + i * 16);
    }
    if (counts_out) {
        for (int k = 0; k < 3; ++k) counts_out[k] += counts[k];
    }
    return VICIOUS_BCPACK_OK;
}

// ---- BC7, the fast blocks ------------------------------------------------------------------
//
// The same blocks as `bc7` gives, byte for byte (formats_bcpack runs both): a
// block's 16 indices in one sum, an endpoint row in one, and each run of the
// block's fields gathered at once. Where the CPU has BMI2 with a quick PEXT.

constexpr uint64_t every4(uint64_t v) { return v * 0x1111111111111111ull; }
constexpr uint64_t every16(uint64_t v) { return v * 0x0001000100010001ull; }

void bc7_ready(Tables& t) {
    for (size_t k = 0; k < 512; ++k) {
        const uint16_t ctrl = t.ctrl7[k];
        Bc7Code& c = t.bc7_code[k];
        c = Bc7Code{};
        if (ctrl == 0) continue;
        const uint32_t mode = ctrl & 7, part = (ctrl >> 8) & 63, rot = (ctrl >> 3) & 3;
        c.mode = uint8_t(mode);
        c.subsets = uint8_t((ctrl & 0xff) >> 6);
        uint8_t prec[4];
        bc7_precision(ctrl, prec);
        for (size_t i = 0; i < 8; ++i) {
            const uint8_t p = prec[i / 2];
            c.scale[i] = p ? uint16_t(1u << (16 - p)) : 0;
            c.mask[i] = p ? uint16_t(0xffffu << (16 - p)) : 0;
        }
        Bits head;
        head.put(uint64_t(1) << mode, mode + 1);
        if (mode == 0) head.put(part, 4);
        else if (mode <= 3 || mode == 7) head.put(part, 6);
        else if (mode <= 5) head.put(rot, 2);
        if (mode == 4) head.put((ctrl >> 5) & 1, 1);
        c.head = uint32_t(head.lo);
        c.head_bits = uint8_t(head.at);
        for (uint8_t ch = 0; ch < 4; ++ch) c.channel[ch] = ch;
        if (rot != 0) std::swap(c.channel[3], c.channel[rot - 1]);
        for (size_t ch = 0; ch < 4; ++ch) {
            const uint32_t p = prec[ch], lowest = p ? 1u << (16 - p) : 0;
            const bool p_bit = ch == 0 && pbits(mode);
            c.ends[ch] = every16(c.mask[2 * ch] & ~(p_bit ? lowest : 0u));
            // (one a subset in mode 1, else one an endpoint)
            if (p_bit) c.pbits = mode == 1 ? uint64_t(lowest) * 0x0000000100000001ull : every16(lowest);
        }
        uint32_t anchors = 1;
        if (c.subsets == 2) anchors |= 1u << kAnchor2[part];
        if (c.subsets == 3) anchors |= 1u << kAnchor3a[part] | 1u << kAnchor3b[part];
        for (size_t set = 0; set < 2; ++set) {
            const uint32_t bits = kBc7Index[mode][set];
            c.shift[set] = uint8_t(4 - bits);
            if (bits == 0) continue;
            c.live[set] = every4((0xfu << (4 - bits)) & 0xf);
            c.kept[set] = c.live[set];
            for (size_t p = 0; p < 16; ++p)
                if ((anchors >> p) & 1) c.kept[set] &= ~(uint64_t(8) << (4 * p));
        }
        c.first_set = mode == 4 ? 1 : 0;
        c.sets = mode == 4 || mode == 5 ? 2 : 1;
    }
    for (size_t k = 0; k < kDictionary; ++k) {
        const Bc7& e = t.bc7[k];
        Bc7Fast& f = t.bc7_fast[k];
        f = Bc7Fast{};
        std::memcpy(f.rows, e.ep.rows, sizeof f.rows);
        f.subsets = (e.ep.ctrl & 0xff) >> 6;
        for (size_t set = 0; set < 2; ++set) {
            const uint32_t bits = e.ix.bits[set];
            if (bits == 0 || bits > 16) continue;
            for (size_t p = 0; p < 16; ++p)
                f.ix[set] |= uint64_t(uint16_t(uint16_t(e.ix.ix[set][p]) << (16 - bits)) >> 12) << (4 * p);
        }
    }
}

// The CPU has BMI2, and not the AMD kind before family 25, whose PEXT takes
// hundreds of cycles.
bool cpu_quick_pext() {
    static const bool quick = [] {
        int r[4];
        __cpuid(r, 0);
        if (r[0] < 7) return false;
        const bool amd = r[1] == 0x68747541;  // "Auth"
        __cpuid(r, 1);
        const int family = ((r[0] >> 8) & 15) + ((r[0] >> 20) & 255);
        __cpuidex(r, 7, 0);
        return ((r[1] >> 8) & 1) != 0 && (!amd || family >= 25);
    }();
    return quick;
}

// Eight bytes of residuals, each the two 4-bit symbols of two neighbours, one
// on the even bits and one on the odd: 16 signed residuals of 4 bits. The first
// six bytes have the odd bits' symbol first, the last two the even bits'.
inline uint64_t bc7_residuals(uint64_t w) {
    constexpr uint64_t EVEN = 0x5555555555555555ull, LOW = 0x0f0f0f0f0f0f0f0full;
    const uint64_t e = _pdep_u64(_pext_u64(w, EVEN), LOW), o = _pdep_u64(_pext_u64(w, ~EVEN), LOW);
    constexpr uint64_t SIX = 0x0000ffffffffffffull;
    const uint64_t v = ((o | e << 4) & SIX) | ((e | o << 4) & ~SIX);
    return ((v >> 1) & every4(7)) ^ (v & every4(1)) * 15;
}

int bc7_fast(const uint8_t* records, size_t stride, uint8_t* out, size_t blocks, const Tables& t) {
    std::vector<Bc7Fast> history(kHistory);
    const Bc7Fast zero;
    const __m128i one = _mm_set1_epi16(1);
    for (size_t i = 0; i < blocks; ++i) {
        const uint8_t* s = records + i * stride;
        const size_t code = size_t(s[31] & 15) << 5 | size_t(s[30] & 31);
        const Bc7Code& c = t.bc7_code[code];
        if (c.head_bits == 0) return VICIOUS_BCPACK_BC7_CONTROL;
        size_t ep_ref, ix_ref;
        references(s, true, ep_ref, ix_ref);
        const Bc7Fast& r = pick(i, ep_ref, history.data(), t.bc7_fast, zero);
        const Bc7Fast& rx = pick(i, ix_ref, history.data(), t.bc7_fast, zero);
        Bc7Fast cur;
        cur.subsets = c.subsets;
        // Rows the reference lacks build on its first row.
        const size_t common = std::min<size_t>(c.subsets, r.subsets);
        const __m128i scale = _mm_load_si128(reinterpret_cast<const __m128i*>(c.scale));
        const __m128i mask = _mm_load_si128(reinterpret_cast<const __m128i*>(c.mask));
        __m128i rows[3] = {};
        const auto row = [&](size_t k, __m128i stored) {
            const __m128i v = _mm_cvtepu8_epi16(stored);
            const __m128i sign = _mm_sub_epi16(_mm_setzero_si128(), _mm_and_si128(v, one));
            const __m128i residual = _mm_mullo_epi16(_mm_xor_si128(_mm_srli_epi16(v, 1), sign), scale);
            const __m128i base = _mm_load_si128(reinterpret_cast<const __m128i*>(r.rows[k < common ? k : 0]));
            rows[k] = _mm_add_epi16(_mm_and_si128(base, mask), residual);
            _mm_store_si128(reinterpret_cast<__m128i*>(cur.rows[k]), rows[k]);
        };
        row(0, _mm_loadl_epi64(reinterpret_cast<const __m128i*>(s + 4)));
        if (c.subsets > 1) row(1, _mm_loadl_epi64(reinterpret_cast<const __m128i*>(s + 12)));
        if (c.subsets > 2) {
            const uint8_t third[8] = {s[20], s[21], s[10], s[11], s[18], s[19], 0, 0};
            row(2, _mm_loadl_epi64(reinterpret_cast<const __m128i*>(third)));
        }
        uint64_t w[2] = {};
        std::memcpy(&w[0], s + 22, 8);
        if (c.sets == 2) {
            std::memcpy(&w[1], s + 12, 6);
            std::memcpy(reinterpret_cast<uint8_t*>(&w[1]) + 6, s + 20, 2);
        }
        for (size_t set = 0; set < c.sets; ++set) {
            constexpr uint64_t TOP = every4(8);
            const uint64_t a = rx.ix[set], b = (bc7_residuals(w[set]) << c.shift[set]) & c.live[set];
            cur.ix[set] = (((a & ~TOP) + (b & ~TOP)) ^ ((a ^ b) & TOP)) & c.live[set];
        }

        uint64_t lo = c.head, hi = 0;
        uint32_t at = c.head_bits;
        const auto put = [&](uint64_t v, uint64_t of) {
            if (at < 64) {
                lo |= v << at;
                hi |= v >> 1 >> (63 - at);
            } else if (at < 128) {
                hi |= v << (at - 64);
            }
            at += uint32_t(std::popcount(of));
        };
        // Per channel, both ends of the first two subsets.
        alignas(16) uint64_t ends[4];
        _mm_store_si128(reinterpret_cast<__m128i*>(ends), _mm_unpacklo_epi32(rows[0], rows[1]));
        _mm_store_si128(reinterpret_cast<__m128i*>(ends + 2), _mm_unpackhi_epi32(rows[0], rows[1]));
        const uint64_t two = c.subsets > 1 ? ~uint64_t(0) : 0xffffffffull;
        for (const uint8_t ch : c.channel) {
            const uint64_t of = c.ends[ch] & two;
            put(_pext_u64(ends[ch], of), of);
            if (c.subsets > 2) {
                uint32_t third;
                std::memcpy(&third, cur.rows[2] + 2 * ch, 4);
                put(_pext_u64(third, uint32_t(of)), uint32_t(of));
            }
        }
        if (c.pbits) {
            put(_pext_u64(ends[0], c.pbits & two), c.pbits & two);
            if (c.subsets > 2) {
                uint32_t third;
                std::memcpy(&third, cur.rows[2], 4);
                put(_pext_u64(third, uint32_t(c.pbits)), uint32_t(c.pbits));
            }
        }
        for (size_t k = 0; k < c.sets; ++k) {
            const size_t set = c.first_set ^ k;
            put(_pext_u64(cur.ix[set], c.kept[set]), c.kept[set]);
        }
        history[i % kHistory] = cur;
        std::memcpy(out + i * 16, &lo, 8);
        std::memcpy(out + i * 16 + 8, &hi, 8);
    }
    return VICIOUS_BCPACK_OK;
}

// ---- BC6H ---------------------------------------------------------------------------------

// Bits of endpoint 0, then of the other endpoints' R, G, B, per mode 1-14.
constexpr uint8_t kBc6Bits[15][4] = {{0, 0, 0, 0}, {10, 5, 5, 5}, {7, 6, 6, 6},   {11, 5, 4, 4},
                                     {11, 4, 5, 4}, {11, 4, 4, 5}, {9, 5, 5, 5},   {8, 6, 5, 5},
                                     {8, 5, 6, 5}, {8, 5, 5, 6},   {6, 6, 6, 6},   {10, 10, 10, 10},
                                     {11, 9, 9, 9}, {12, 8, 8, 8}, {16, 4, 4, 4}};
// Mode code and its width, modes 1-14.
constexpr struct {
    uint64_t code;
    uint32_t n;
} kBc6Code[15] = {{0, 0},  {0, 2},  {1, 2},  {2, 5},  {6, 5},  {10, 5}, {14, 5}, {18, 5},
                  {22, 5}, {26, 5}, {30, 5}, {3, 5},  {7, 5},  {11, 5}, {15, 5}};

// A run of the public BC6H layout: `len` bits of channel `ch` (0-2; 3 is
// the partition) of endpoint `ep`, from bit `first` up.
struct Run {
    uint8_t ch, ep, first, len;
};
constexpr uint8_t R = 0, G = 1, B = 2;
constexpr Run D = {3, 0, 0, 5};

// The header after the mode bits, per mode 1-14. Modes 13 and 14 write the
// high base bits in ascending order (what the console's packer does).
constexpr Run kL1[] = {{G, 2, 4, 1}, {B, 2, 4, 1}, {B, 3, 4, 1}, {R, 0, 0, 10}, {G, 0, 0, 10}, {B, 0, 0, 10},
                       {R, 1, 0, 5}, {G, 3, 4, 1}, {G, 2, 0, 4}, {G, 1, 0, 5},  {B, 3, 0, 1},  {G, 3, 0, 4},
                       {B, 1, 0, 5}, {B, 3, 1, 1}, {B, 2, 0, 4}, {R, 2, 0, 5},  {B, 3, 2, 1},  {R, 3, 0, 5},
                       {B, 3, 3, 1}, D};
constexpr Run kL2[] = {{G, 2, 5, 1}, {G, 3, 4, 1}, {G, 3, 5, 1}, {R, 0, 0, 7}, {B, 3, 0, 1}, {B, 3, 1, 1},
                       {B, 2, 4, 1}, {G, 0, 0, 7}, {B, 2, 5, 1}, {B, 3, 2, 1}, {G, 2, 4, 1}, {B, 0, 0, 7},
                       {B, 3, 3, 1}, {B, 3, 5, 1}, {B, 3, 4, 1}, {R, 1, 0, 6}, {G, 2, 0, 4}, {G, 1, 0, 6},
                       {G, 3, 0, 4}, {B, 1, 0, 6}, {B, 2, 0, 4}, {R, 2, 0, 6}, {R, 3, 0, 6}, D};
constexpr Run kL3[] = {{R, 0, 0, 10}, {G, 0, 0, 10}, {B, 0, 0, 10}, {R, 1, 0, 5},  {R, 0, 10, 1}, {G, 2, 0, 4},
                       {G, 1, 0, 4},  {G, 0, 10, 1}, {B, 3, 0, 1},  {G, 3, 0, 4},  {B, 1, 0, 4},  {B, 0, 10, 1},
                       {B, 3, 1, 1},  {B, 2, 0, 4},  {R, 2, 0, 5},  {B, 3, 2, 1},  {R, 3, 0, 5},  {B, 3, 3, 1},
                       D};
constexpr Run kL4[] = {{R, 0, 0, 10}, {G, 0, 0, 10}, {B, 0, 0, 10}, {R, 1, 0, 4},  {R, 0, 10, 1}, {G, 3, 4, 1},
                       {G, 2, 0, 4},  {G, 1, 0, 5},  {G, 0, 10, 1}, {G, 3, 0, 4},  {B, 1, 0, 4},  {B, 0, 10, 1},
                       {B, 3, 1, 1},  {B, 2, 0, 4},  {R, 2, 0, 4},  {B, 3, 0, 1},  {B, 3, 2, 1},  {R, 3, 0, 4},
                       {G, 2, 4, 1},  {B, 3, 3, 1},  D};
constexpr Run kL5[] = {{R, 0, 0, 10}, {G, 0, 0, 10}, {B, 0, 0, 10}, {R, 1, 0, 4},  {R, 0, 10, 1}, {B, 2, 4, 1},
                       {G, 2, 0, 4},  {G, 1, 0, 4},  {G, 0, 10, 1}, {B, 3, 0, 1},  {G, 3, 0, 4},  {B, 1, 0, 5},
                       {B, 0, 10, 1}, {B, 2, 0, 4},  {R, 2, 0, 4},  {B, 3, 1, 1},  {B, 3, 2, 1},  {R, 3, 0, 4},
                       {B, 3, 4, 1},  {B, 3, 3, 1},  D};
constexpr Run kL6[] = {{R, 0, 0, 9}, {B, 2, 4, 1}, {G, 0, 0, 9}, {G, 2, 4, 1}, {B, 0, 0, 9}, {B, 3, 4, 1},
                       {R, 1, 0, 5}, {G, 3, 4, 1}, {G, 2, 0, 4}, {G, 1, 0, 5}, {B, 3, 0, 1}, {G, 3, 0, 4},
                       {B, 1, 0, 5}, {B, 3, 1, 1}, {B, 2, 0, 4}, {R, 2, 0, 5}, {B, 3, 2, 1}, {R, 3, 0, 5},
                       {B, 3, 3, 1}, D};
constexpr Run kL7[] = {{R, 0, 0, 8}, {G, 3, 4, 1}, {B, 2, 4, 1}, {G, 0, 0, 8}, {B, 3, 2, 1}, {G, 2, 4, 1},
                       {B, 0, 0, 8}, {B, 3, 3, 1}, {B, 3, 4, 1}, {R, 1, 0, 6}, {G, 2, 0, 4}, {G, 1, 0, 5},
                       {B, 3, 0, 1}, {G, 3, 0, 4}, {B, 1, 0, 5}, {B, 3, 1, 1}, {B, 2, 0, 4}, {R, 2, 0, 6},
                       {R, 3, 0, 6}, D};
constexpr Run kL8[] = {{R, 0, 0, 8}, {B, 3, 0, 1}, {B, 2, 4, 1}, {G, 0, 0, 8}, {G, 2, 5, 1}, {G, 2, 4, 1},
                       {B, 0, 0, 8}, {G, 3, 5, 1}, {B, 3, 4, 1}, {R, 1, 0, 5}, {G, 3, 4, 1}, {G, 2, 0, 4},
                       {G, 1, 0, 6}, {G, 3, 0, 4}, {B, 1, 0, 5}, {B, 3, 1, 1}, {B, 2, 0, 4}, {R, 2, 0, 5},
                       {B, 3, 2, 1}, {R, 3, 0, 5}, {B, 3, 3, 1}, D};
constexpr Run kL9[] = {{R, 0, 0, 8}, {B, 3, 1, 1}, {B, 2, 4, 1}, {G, 0, 0, 8}, {B, 2, 5, 1}, {G, 2, 4, 1},
                       {B, 0, 0, 8}, {B, 3, 5, 1}, {B, 3, 4, 1}, {R, 1, 0, 5}, {G, 3, 4, 1}, {G, 2, 0, 4},
                       {G, 1, 0, 5}, {B, 3, 0, 1}, {G, 3, 0, 4}, {B, 1, 0, 6}, {B, 2, 0, 4}, {R, 2, 0, 5},
                       {B, 3, 2, 1}, {R, 3, 0, 5}, {B, 3, 3, 1}, D};
constexpr Run kL10[] = {{R, 0, 0, 6}, {G, 3, 4, 1}, {B, 3, 0, 1}, {B, 3, 1, 1}, {B, 2, 4, 1}, {G, 0, 0, 6},
                        {G, 2, 5, 1}, {B, 2, 5, 1}, {B, 3, 2, 1}, {G, 2, 4, 1}, {B, 0, 0, 6}, {G, 3, 5, 1},
                        {B, 3, 3, 1}, {B, 3, 5, 1}, {B, 3, 4, 1}, {R, 1, 0, 6}, {G, 2, 0, 4}, {G, 1, 0, 6},
                        {G, 3, 0, 4}, {B, 1, 0, 6}, {B, 2, 0, 4}, {R, 2, 0, 6}, {R, 3, 0, 6}, D};
constexpr Run kL11[] = {{R, 0, 0, 10}, {G, 0, 0, 10}, {B, 0, 0, 10}, {R, 1, 0, 10}, {G, 1, 0, 10}, {B, 1, 0, 10}};
constexpr Run kL12[] = {{R, 0, 0, 10}, {G, 0, 0, 10}, {B, 0, 0, 10}, {R, 1, 0, 9}, {R, 0, 10, 1},
                        {G, 1, 0, 9},  {G, 0, 10, 1}, {B, 1, 0, 9},  {B, 0, 10, 1}};
constexpr Run kL13[] = {{R, 0, 0, 10}, {G, 0, 0, 10}, {B, 0, 0, 10}, {R, 1, 0, 8}, {R, 0, 10, 2},
                        {G, 1, 0, 8},  {G, 0, 10, 2}, {B, 1, 0, 8},  {B, 0, 10, 2}};
constexpr Run kL14[] = {{R, 0, 0, 10}, {G, 0, 0, 10}, {B, 0, 0, 10}, {R, 1, 0, 4}, {R, 0, 10, 6},
                        {G, 1, 0, 4},  {G, 0, 10, 6}, {B, 1, 0, 4},  {B, 0, 10, 6}};

struct Layout {
    const Run* runs;
    size_t n;
};
template <size_t N>
constexpr Layout L(const Run (&r)[N]) {
    return {r, N};
}
constexpr Layout kBc6Layout[15] = {{nullptr, 0}, L(kL1), L(kL2),  L(kL3),  L(kL4),  L(kL5),  L(kL6), L(kL7),
                                   L(kL8),       L(kL9), L(kL10), L(kL11), L(kL12), L(kL13), L(kL14)};

uint8_t bc6_index_bits(uint8_t mode) { return mode >= 1 && mode <= 10 ? 3 : mode >= 11 && mode <= 14 ? 4 : 0; }

int bc6(const uint8_t* records, size_t stride, uint8_t* out, size_t blocks, const Bc6* dictionary) {
    std::vector<Bc6> history(kHistory);
    Bc6 zero;
    zero.ix.mode = 11;
    auto z = [](uint16_t v) { return uint16_t((v >> 1) ^ uint16_t(-(v & 1))); };
    auto wide = [](uint8_t a, uint8_t b) {
        uint16_t acc = 0;
        for (int k = 0; k < 8; ++k) acc |= uint16_t(((a >> k) & 1) << (2 * k) | ((b >> k) & 1) << (2 * k + 1));
        return acc;
    };
    for (size_t i = 0; i < blocks; ++i) {
        const uint8_t* s = records + i * stride;
        size_t ep_ref, ix_ref;
        references(s, true, ep_ref, ix_ref);
        const uint8_t mode = uint8_t(s[30] + 1);
        if (mode < 1 || mode > 14) return VICIOUS_BCPACK_BC6_MODE;
        const bool two = mode < 11;
        uint32_t shift[4];
        for (int k = 0; k < 4; ++k) shift[k] = 16 - kBc6Bits[mode][k];
        uint16_t res[4][3];  // e0, e1, e2, e3
        for (int c = 0; c < 3; ++c) {
            res[0][c] = z(wide(s[4 + 2 * c], s[5 + 2 * c]));
            res[1][c] = z(wide(s[10 + 2 * c], s[11 + 2 * c]));
        }
        for (int c = 0; c < 3; ++c) {
            res[2][c] = two ? z(s[16 + 2 * c]) : res[0][c];
            res[3][c] = two ? z(s[17 + 2 * c]) : res[1][c];
        }
        const Bc6Ep& r = pick(i, ep_ref, history.data(), dictionary, zero).ep;
        Bc6 cur;
        // Endpoint 0 at the base precision, the others per channel; the
        // reference is cut by the mask after the sum.
        auto mask = [](uint32_t sh) { return uint16_t(0xffffu << sh); };
        for (int c = 0; c < 3; ++c) {
            cur.ep.e[0][c] = uint16_t(r.e[0][c] + uint16_t(res[0][c] << shift[0])) & mask(shift[0]);
        }
        for (int k = 0; k < (two ? 3 : 1); ++k) {
            for (int c = 0; c < 3; ++c) {
                cur.ep.e[k + 1][c] =
                    uint16_t(r.e[k + 1][c] + uint16_t(res[k + 1][c] << shift[1 + c])) & mask(shift[1 + c]);
            }
        }
        if (!two) {
            for (int c = 0; c < 3; ++c) cur.ep.e[2][c] = uint16_t((cur.ep.e[0][c] >> shift[0]) << shift[1]);
            std::memcpy(cur.ep.e[3], cur.ep.e[1], sizeof cur.ep.e[1]);
        }
        const Bc6Ix& rx = pick(i, ix_ref, history.data(), dictionary, zero).ix;
        const uint8_t bits = bc6_index_bits(mode);
        cur.ix.mode = mode;
        for (int k = 0; k < 8; ++k) {
            int16_t pair[2];
            nibbles(s[22 + k], k < 6, pair);
            for (int h = 0; h < 2; ++h) {
                const int p = 2 * k + h;
                cur.ix.ix[p] = add_index(pair[h], bits, rx.ix[p], bc6_index_bits(rx.mode));
            }
        }
        history[i % kHistory] = cur;
        // Fields: the working value has its top bit flipped.
        auto field = [&](size_t k, size_t c) {
            const uint32_t sh = k == 0 ? shift[0] : shift[1 + c];
            return uint64_t(uint16_t(cur.ep.e[k][c] ^ 0x8000) >> sh);
        };
        Bits w;
        w.put(kBc6Code[mode].code, kBc6Code[mode].n);
        const uint8_t part = s[31] & 31;
        const Layout& layout = kBc6Layout[mode];
        for (size_t k = 0; k < layout.n; ++k) {
            const Run& run = layout.runs[k];
            if (run.ch == 3) {
                w.put(part, 5);
            } else {
                w.put(field(run.ep, run.ch) >> run.first, run.len);
            }
        }
        const uint8_t anchor = two ? kAnchor2[part] : 0;
        for (size_t p = 0; p < 16; ++p) {
            const bool shrt = p == 0 || p == anchor;
            const uint16_t v = uint16_t(uint16_t(cur.ix.ix[p]) + (1u << (bits - 1)));
            w.put(v, uint32_t(bits) - shrt);
        }
        w.write(out + i * 16);
    }
    return VICIOUS_BCPACK_OK;
}

int decode(uint8_t bc, const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len, const Tables& t,
           uint64_t* counts) {
    size_t block;
    switch (bc) {
        case 1: case 4: block = 8; break;
        case 3: case 5: case 6: case 7: block = 16; break;
        default: return VICIOUS_BCPACK_UNSUPPORTED;
    }
    if (dst_len == 0 || dst_len % block != 0) return VICIOUS_BCPACK_NOT_WHOLE;
    const size_t blocks = dst_len / block;
    static constexpr uint8_t k1[] = {7, 7, 4, 5, 4, 4, 5, 4, 7, 7, 7, 7};
    static constexpr uint8_t k3[] = {3, 3, 7, 5, 5, 5, 5, 4, 5, 4, 7, 7};
    static constexpr uint8_t k4[] = {7, 7, 7, 7, 5, 5, 5, 5, 5, 5, 5, 5};
    static constexpr uint8_t k5[] = {3, 3, 7, 7, 5, 5, 5, 5, 5, 5, 5, 5};
    static constexpr uint8_t k6[] = {3, 3, 7, 7, 7, 4, 4, 4, 5, 5, 5, 7, 7, 7, 7, 4};
    static constexpr uint8_t k7[] = {3, 3, 7, 7, 7, 7, 7, 6, 6, 4, 5, 7, 7, 7, 7, 4};
    const uint8_t* widths;
    size_t n, per;
    switch (bc) {
        case 1: widths = k1, n = 12, per = 1; break;
        case 3: widths = k3, n = 12, per = 2; break;
        case 4: widths = k4, n = 12, per = 1; break;
        case 5: widths = k5, n = 12, per = 2; break;
        case 6: widths = k6, n = 16, per = 2; break;
        default: widths = k7, n = 16, per = 2; break;
    }
    const size_t stride = n * per;
    std::vector<uint8_t> records(blocks * stride);
    if (int r = lanes_any(t, widths, n, per, blocks, src, src_len, records.data())) return r;
    const uint8_t* rec = records.data();
    switch (bc) {
        case 1:
            plain(rec, stride, dst, block, blocks, t.bc1, kBc1, [&](const uint8_t* s) { return bc1_residual(t, s); },
                  bc1_pack);
            return VICIOUS_BCPACK_OK;
        case 3:
            plain(rec, stride, dst, block, blocks, t.bc3, kBc3, [&](const uint8_t* s) { return bc3_residual(t, s); },
                  bc3_pack);
            return VICIOUS_BCPACK_OK;
        case 4:
            plain(rec, stride, dst, block, blocks, t.bc4, kBc4, [&](const uint8_t* s) { return bc4_residual(t, s); },
                  bc4_pack);
            return VICIOUS_BCPACK_OK;
        case 5:
            plain(rec, stride, dst, block, blocks, t.bc5, kBc5, [&](const uint8_t* s) { return bc5_residual(t, s); },
                  bc5_pack);
            return VICIOUS_BCPACK_OK;
        case 6:
            return bc6(rec, stride, dst, blocks, t.bc6);
        default:
            if (!counts && avx2_lanes().load(std::memory_order_relaxed) && cpu_quick_pext())
                return bc7_fast(rec, stride, dst, blocks, t);
            return bc7(rec, stride, dst, blocks, t, counts);
    }
}

}  // namespace

extern "C" int vicious_bcpack_tables_new(const uint8_t* bytes, size_t len, int fixed, vicious_bcpack_tables_t** out) {
    *out = nullptr;
    auto* t = new (std::nothrow) Tables;
    if (!t) return VICIOUS_BCPACK_WRONG_SIZE;
    if (int r = parse(bytes, len, fixed != 0, *t)) {
        delete t;
        return r;
    }
    *out = t;
    return VICIOUS_BCPACK_OK;
}

extern "C" void vicious_bcpack_tables_free(vicious_bcpack_tables_t* t) { delete t; }

extern "C" void vicious_bcpack_bc7_differing(const vicious_bcpack_tables_t* t, size_t* differing, size_t* all) {
    *differing = size_t(std::count(t->bc7_differs, t->bc7_differs + kDictionary, true));
    *all = kDictionary;
}

extern "C" int vicious_bcpack_avx2(int on) {
    if (on >= 0) avx2_lanes().store(on != 0 && cpu_avx2(), std::memory_order_relaxed);
    return avx2_lanes().load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" int vicious_bcpack_decode(uint8_t bc, const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len,
                                     const vicious_bcpack_tables_t* t, uint64_t counts[3]) {
    return decode(bc, src, src_len, dst, dst_len, *t, counts);
}
